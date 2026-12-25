/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "pr_tools.h"
#include "../src/duplex.h"
#include "../src/midi.h"
#include "../src/rtsys.h"
#include "../src/tune.h"
#include "../src/uaclock.h"
#include "../src/uadev.h"
#include "../src/uaipad.h"

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

const char *pt_sig_name(int sig)
{
    static const char *N[PT_NSIG] = {"channel number, in beeps", "sine", "pink noise", "sweep, 20 Hz to 20 kHz"};
    return N[sig >= 0 && sig < PT_NSIG ? sig : 0];
}

/* ================================================================ the Probe's side */
void pt_setup(PtShm *s, int mode, const PrCard *c, int rate)
{
    static UadDir d;
    s->mode = mode, s->ipad = 0, s->rate = rate, s->cardnum = c->num;
    snprintf(s->card, sizeof s->card, "%s", c->id), snprintf(s->name, sizeof s->name, "%.95s", *c->product ? c->product : c->name);
    snprintf(s->key, sizeof s->key, "%s", c->key);
    s->ch_out = c->has_play ? c->ch_out : 0, s->ch_in = c->has_cap ? c->ch_in : 0;
    s->pcm_out = c->pcm_out, s->pcm_in = c->pcm_in;
    int n, dev = 0;
    if (c->num >= 0 && s->ch_out && uad_read(c->num, 0, &d) && (n = uad_channels(&d, rate, &dev)) > 0) s->ch_out = n, s->pcm_out = dev;
    if (c->num >= 0 && s->ch_in && uad_read(c->num, 1, &d) && (n = uad_channels(&d, rate, &dev)) > 0) s->ch_in = n, s->pcm_in = dev;
    if (s->ch_out > PT_MAXCH) s->ch_out = PT_MAXCH;
    if (s->ch_in > PT_MAXCH) s->ch_in = PT_MAXCH;
}

int pt_ipad_there(void) { return ui_available("."); }

/* the bottom port's other gadgets (TrimUI's own, for a computer): put back once the iPad's is gone. An app's clock
 * link isn't taken from it: the app is still running */
static struct { char name[64], udc[64]; } held[4];
static int nheld;

static int port_take(char *err, size_t n)
{
    char base[256], p[640], v[64];
    ui_cfg(base, sizeof base, NULL);
    nheld = 0;
    DIR *d = opendir(base);
    struct dirent *e;
    int ok = 1;
    while (d && ok && (e = readdir(d))) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, UI_GADGET)) continue;
        snprintf(p, sizeof p, "%s/%s/UDC", base, e->d_name);
        if (!ui_get(p, v, sizeof v)) continue;
        if (!strcmp(e->d_name, "trimuilink")) {
            snprintf(err, n, "the bottom port is in use by an app's clock link (Brick to Brick): quit that app first");
            ok = 0;
        } else if (nheld < 4) {
            snprintf(held[nheld].name, sizeof held[0].name, "%.63s", e->d_name);
            snprintf(held[nheld++].udc, sizeof held[0].udc, "%s", v);
        }
    }
    if (d) closedir(d);
    if (!ok) nheld = 0;
    return ok;
}

static void port_give(void)
{
    ui_gadget_down();
    char g[256];
    for (int i = 0; i < nheld; i++) ui_cfg(g, sizeof g, held[i].name), ui_put(g, "UDC", held[i].udc);
    nheld = 0;
}

int pt_start(PtTool *t, PtShm *w)
{
    static int serial;
    memset(t, 0, sizeof *t);
    w->err[0] = w->note[0] = 0;
    if (w->ipad && !port_take(w->err, sizeof w->err)) { w->state = PT_FAILED; return -1; }
    snprintf(t->path, sizeof t->path, "/tmp/brickio-tool-%d-%d", (int)getpid(), ++serial);
    int fd = open(t->path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0 || ftruncate(fd, sizeof *t->s) < 0) {
        snprintf(w->err, sizeof w->err, "no room for the tool's file in /tmp (%s)", strerror(errno));
        if (fd >= 0) close(fd), unlink(t->path);
        w->state = PT_FAILED;
        return -1;
    }
    t->s = mmap(NULL, sizeof *t->s, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (t->s == MAP_FAILED) { t->s = NULL, unlink(t->path), w->state = PT_FAILED, snprintf(w->err, sizeof w->err, "no memory"); return -1; }
    *t->s = *w;
    t->s->state = PT_STARTING, t->s->stop = 0, t->s->locked = -1, t->s->out_now = -2;
    char exe[512];
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[k > 0 ? k : 0] = 0;
    t->pid = fork();
    if (t->pid == 0) {
        execl(exe, "brickio-probe", "--tool-run", t->path, (char *)NULL);
        _exit(127);
    }
    if (t->pid < 0) { t->pid = 0, t->s->state = PT_FAILED, snprintf(t->s->err, sizeof t->s->err, "couldn't start (%s)", strerror(errno)); return -1; }
    return 0;
}

/* its process has gone */
static void ended(PtTool *t, int st)
{
    t->pid = 0;
    if (t->s->state != PT_ENDED && t->s->state != PT_FAILED) {
        t->s->state = PT_FAILED;
        if (!*t->s->err) snprintf(t->s->err, sizeof t->s->err, WIFSIGNALED(st) ? "its process ended (signal %d)" : "its process ended early (status %d)",
                                  WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
    }
    if (t->s->ipad) port_give();
}

int pt_poll(PtTool *t)
{
    int st = 0;
    if (!t->s || t->pid <= 0) return 0;
    if (waitpid(t->pid, &st, WNOHANG) == 0) return 1;
    ended(t, st);
    return 0;
}

void pt_stop(PtTool *t)
{
    int st = 0;
    if (!t->s || t->pid <= 0) return;
    t->s->stop = 1;
    for (int i = 0; i < 400; i++) { /* 3 s to end by itself, then 1 s more once killed */
        if (waitpid(t->pid, &st, WNOHANG) != 0) { ended(t, st); return; }
        if (i == 300) kill(t->pid, SIGKILL);
        usleep(10000);
    }
    t->pid = 0, t->s->state = PT_FAILED;
    snprintf(t->s->err, sizeof t->s->err, "stuck in the kernel: restart the Brick before using this interface again");
    if (t->s->ipad) port_give();
}

void pt_free(PtTool *t)
{
    pt_stop(t);
    if (t->s) munmap(t->s, sizeof *t->s), unlink(t->path);
    memset(t, 0, sizeof *t);
}

void pt_patch_text(const PtShm *s, PrBuf *b)
{
    int to[PT_MAXCH]; /* the input each output is loudest on, -1 none */
    int any = 0;
    for (int o = 0; o < s->done; o++) {
        to[o] = -1;
        for (int i = 0; i < s->ch_in; i++)
            if (s->link[o][i].on && (to[o] < 0 || s->link[o][i].gain > s->link[o][to[o]].gain)) to[o] = i;
        any |= to[o] >= 0;
    }
    if (!any) {
        pr_printf(b, s->done ? "Nothing came back on any input. Connect an output to an input with a cable, and turn the input up.\n" : "Nothing was tested.\n");
        return;
    }
    int straight = 1, found = 0;
    for (int o = 0; o < s->done; o++) {
        if (to[o] < 0) { pr_printf(b, "out %-2d  -> nothing\n", o + 1); continue; }
        found++;
        straight &= to[o] == o;
        for (int i = 0; i < s->ch_in; i++) {
            const PtLink *l = &s->link[o][i];
            if (!l->on) continue;
            pr_printf(b, "out %-2d  -> in %-2d  %+6.1f dB  ", o + 1, i + 1, l->gain);
            if (l->ms >= 0) pr_printf(b, "%5.1f ms  ", l->ms);
            else pr_printf(b, "   ? ms  ");
            pr_printf(b, "noise+dist %4.0f dB%s%s%s\n", l->nd, l->pol < 0 ? "  UPSIDE DOWN" : "", l->clip ? "  CLIPS" : "", s->shaky[o] ? "  (a dropout: not sure)" : "");
        }
    }
    pr_printf(b, "\n");
    for (int o = 0; o < s->done; o++)
        for (int p = o + 1; p < s->done; p++)
            if (to[o] == p && to[p] == o) pr_printf(b, "SWAPPED: %d and %d.\n", o + 1, p + 1);
    for (int o = 0; o < s->done; o++) {
        int n = 0;
        for (int i = 0; i < s->ch_in; i++) n += s->link[o][i].on;
        if (n > 1) pr_printf(b, "Out %d comes back on %d inputs: a mix or a split on the way, or crosstalk.\n", o + 1, n);
    }
    if (straight) pr_printf(b, found == s->done && s->done == s->ch_in ? "Every output is on the input of the same number.\n" : "Those that came back are on the input of the same number.\n");
}

void pt_file(char *o, int n, const char *dir, const char *sub, const char *card, const char *what, const char *ext)
{
    char d[300], day[32];
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm), strftime(day, sizeof day, "%Y%m%d-%H%M%S", &tm);
    snprintf(d, sizeof d, "%.250s/%.30s", dir, sub), mkdir(d, 0755);
    snprintf(o, (size_t)n, "%s/%.31s-%s-%s.%s", d, strncmp(card, "pcm:", 4) ? card : "pcm", what, day, ext);
}

int pt_clock(const PrCard *c, int step, char *o, int n)
{
    UcClock k;
    o[0] = 0;
    if (c->num < 0 || uc_read(c->num, &k) < 2) return 0;
    char sh[40], note[120] = "";
    if (step) {
        const int to = ((k.cur < 0 ? 0 : k.cur) + step + k.n) % k.n;
        if (uc_set(c->num, to, note, sizeof note) < 0) { snprintf(o, (size_t)n, "%s", note); return k.n; }
        usleep(200000); /* (a source just chosen takes a moment to lock) */
        uc_read(c->num, &k);
    }
    uc_short(&k, k.cur, sh, sizeof sh);
    snprintf(o, (size_t)n, "%s%s", sh, k.cur < 0 || k.valid[k.cur] < 0 ? "" : k.valid[k.cur] ? ", locked" : ", NOT LOCKED: nothing usable on that input");
    return k.n;
}

void pt_info_text(const PrCard *c, PrBuf *b)
{
    static const int R[6] = {44100, 48000, 88200, 96000, 176400, 192000};
    static UadDir d[2];
    pr_printf(b, "%s (%s)%s%s\n", *c->product ? c->product : c->name, c->id, *c->key ? ", USB " : "", c->key);
    if (c->usb)
        pr_printf(b, "%s, USB Audio %d.0, on the %s driver, connected %s\n", c->full_speed ? "USB full speed (1.1)" : !strcmp(c->speed, "480") ? "USB high speed (2.0)" : "USB",
                  c->sum.uac, c->driver == 1 ? "newer" : "built-in", !strcmp(c->via, "hub") ? "through a hub" : "directly");
    for (int k = 0; k < 2; k++) { d[k].n = 0; if (c->num >= 0) uad_read(c->num, k, d + k); }
    pr_printf(b, "\nAt         outputs  inputs\n");
    for (int i = 0; i < 6; i++) {
        if (!c->rate_ok[i]) continue;
        int n[2] = {c->has_play ? c->ch_out : 0, c->has_cap ? c->ch_in : 0};
        for (int k = 0; k < 2; k++) if (n[k] && d[k].n) n[k] = uad_rate_ok(d + k, R[i]) ? uad_channels(d + k, R[i], NULL) : 0;
        pr_printf(b, "%6d Hz  %7d  %6d\n", R[i], n[0], n[1]);
    }
    for (int k = 0; k < 2; k++) { /* the formats, each once */
        char f[160] = "";
        for (int i = 0; i < d[k].n; i++) {
            const char *x = d[k].a[i].fmt;
            const size_t l = strlen(f);
            if (*x && !strstr(f, x)) snprintf(f + l, sizeof f - l, "%s%s", l ? ", " : "", x);
        }
        if (*f) pr_printf(b, "%s format: %s\n", k ? "Input" : "Output", f);
    }
    if (c->usb)
        pr_printf(b, "Clock: %s\n", c->sum.out_sync == 2 ? "it follows the Brick (adaptive)" : c->sum.out_sync == 1 ? "its own; the Brick follows it (async)" : "said nowhere");
    UcClock u;
    if (c->num >= 0 && uc_read(c->num, &u) > 1) {
        pr_printf(b, "Clock sources:");
        for (int i = 0; i < u.n; i++) {
            char sh[40];
            uc_short(&u, i, sh, sizeof sh);
            pr_printf(b, "%s %s%s%s", i ? "," : "", sh, i == u.cur ? " (in use)" : "", u.valid[i] == 0 ? " (not locked)" : u.valid[i] == 1 ? " (locked)" : "");
        }
        pr_printf(b, "\n");
    }
    pr_printf(b, "MIDI: %s\n", c->midi_ports ? "yes" : "no");
    if (c->cfg_switched) pr_printf(b, "In its USB configuration %d, with the most channels, while the Probe runs\n", c->cfg_active);
    else if (c->cfg_more) pr_printf(b, "USB configuration %d has %d out / %d in: turn on More channels in Find the best settings\n", c->cfg_more, c->cfg_more_out, c->cfg_more_in);
    /* what the maker's manual says that USB doesn't */
    if (!strcmp(c->key, "2752:0019"))
        pr_printf(b, "\nMCHStreamer: its channels depend on the firmware loaded in it. ADAT carries 8 at 44.1 and 48 kHz and 4 at 88.2 and 96, whatever USB says. "
                     "One box is the clock's master: the converter on its own clock with this one's Clock on ADAT, or this one on Internal with the converter "
                     "set to take its clock from ADAT.\n");
    else if (!strcmp(c->key, "0926:0206"))
        pr_printf(b, "\nMixPre-6 II: which signal is on each USB channel is chosen in the MixPre's own menus, and its inputs take USB 1-4 only where they're set to.\n");
}

void pt_patch_save(const PtShm *s, const char *dir, char *path, int n)
{
    pt_file(path, n, dir, "reports", s->card, "loopback", "txt");
    PrBuf b = {0};
    pr_printf(&b, "BrickIO Probe, loopback check: %s (%s), %d out / %d in at %d Hz, %d dB below full scale%s%s\n\n", s->name, s->card, s->ch_out, s->ch_in,
              s->rate, -s->level, *s->clock ? ", clock " : "", s->clock);
    pt_patch_text(s, &b);
    pr_printf(&b, "\nThe inputs with nothing sent (rms, dB below full scale):");
    for (int i = 0; i < s->ch_in; i++) pr_printf(&b, " %.0f", pt_db(s->quiet[i]));
    pr_printf(&b, "\n");
    FILE *f = b.s ? fopen(path, "w") : NULL;
    int ok = f && fputs(b.s, f) >= 0;
    if (f && fclose(f) != 0) ok = 0;
    if (!ok) path[0] = 0;
    pr_free(&b);
}

/* ================================================================ the tool's own process */
static PtShm *me;
static PtGen gen;
static PtMeter meter;
static PtWatch watch;
static atomic_int going = 1;
static atomic_long frames_in;
/* the rate, on the audio thread; read by the other when it has a new figure */
static PtRate rate_all, rate_10;
static double t0, rate_from;
static unsigned xr_seen, add_seen;

static PtCtl controls(void)
{
    return (PtCtl){.on = me->on, .sig = me->sig, .where = me->where, .hz = me->hz, .level = me->level};
}

/* faults from the audio thread to the one that writes them */
typedef struct { double t; PtFault f; } Ev;
#define EVQ 256
static Ev evq[EVQ];
static atomic_uint ev_w, ev_r;
static void ev_push(double t, PtFault f)
{
    unsigned w = atomic_load(&ev_w);
    if (w - atomic_load(&ev_r) >= EVQ) return;
    evq[w % EVQ] = (Ev){t, f};
    atomic_store(&ev_w, w + 1);
}

static void rate_tick(double t, long n)
{
    if (t - t0 < 1) return; /* (settling) */
    if (rate_from == 0) rate_from = t;
    pt_rate_add(&rate_all, t, (double)n), pt_rate_add(&rate_10, t, (double)n);
    const double hz = pt_rate_hz(&rate_all, 1.5);
    if (hz > 0) me->hz_now = hz;
    if (t - rate_from >= 10) {
        const double h = pt_rate_hz(&rate_10, 5);
        if (h > 0) {
            if (me->hz_lo <= 0 || h < me->hz_lo) me->hz_lo = h;
            if (h > me->hz_hi) me->hz_hi = h;
        }
        memset(&rate_10, 0, sizeof rate_10), rate_from = t;
    }
}

static void rate_again(void) { memset(&rate_all, 0, sizeof rate_all), memset(&rate_10, 0, sizeof rate_10), rate_from = 0; }

static void take_levels(const float *in, int frames)
{
    if (me->reset) {
        me->reset = 0;
        for (int c = 0; c < me->ch_in; c++) me->in[c].hold = 0, me->in[c].clips = 0;
    }
    if (pt_meter_block(&meter, in, frames, me->rate / 20, me->in)) me->seq++;
}

static void rt_thread(void)
{
    struct sched_param sp = {.sched_priority = 80};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); /* (best effort) */
    if (sysconf(_SC_NPROCESSORS_ONLN) >= 4) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(3, &set);
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
    }
}

/* ---------------------------------------------------------------- both ways at once: TONE, PATCH, WATCH (duplex.c) */
/* PATCH: the main thread asks for a turn (slot_out: the output, -1 none sent), the audio thread plays and records it */
enum { SLOT_IDLE, SLOT_GO, SLOT_FULL };
static atomic_int slot = SLOT_IDLE;
static int slot_out, slot_len, slot_pos;
static float slot_amp, *slot_rec;

static void both(const float *cap, float *play, int frames, void *ud)
{
    (void)ud;
    const double t = now_s();
    const long n = atomic_fetch_add(&frames_in, frames);
    const size_t oc = (size_t)me->ch_out, ic = (size_t)me->ch_in;
    const unsigned xr = dx_xruns(), add = dx_added();
    const int broke = xr != xr_seen, fed = add != add_seen;
    if (broke) {
        if (t - t0 > 0.5) ev_push(t - t0, (PtFault){0, 'x', (float)(xr - xr_seen)}), me->xruns += xr - xr_seen;
        rate_again();
    }
    me->added += add - add_seen;
    xr_seen = xr, add_seen = add;
    rate_tick(t, n);
    memset(play, 0, sizeof(float) * (size_t)frames * oc);
    if (ic) take_levels(cap, frames);
    if (me->mode == PT_TONE) {
        const PtCtl c = controls();
        me->out_now = pt_gen_block(&gen, &c, play, frames);
    } else if (me->mode == PT_WATCH) {
        if (broke || fed) pt_watch_skip(&watch);
        pt_watch_out(&watch, play, me->ch_out, frames);
        if (ic) {
            PtFault f[16];
            const int k = pt_watch_in(&watch, cap, frames, f, 16);
            for (int i = 0; i < k; i++) ev_push(t - t0, f[i]);
        }
    } else if (atomic_load(&slot) == SLOT_GO) {
        for (int i = 0; i < frames && slot_pos < slot_len; i++, slot_pos++) {
            memcpy(slot_rec + (size_t)slot_pos * ic, cap + (size_t)i * ic, sizeof(float) * ic);
            if (slot_out >= 0) play[(size_t)i * oc + (size_t)slot_out] = pt_slot_at(me->rate, slot_pos, slot_amp);
        }
        if (slot_pos >= slot_len) atomic_store(&slot, SLOT_FULL);
    }
}

static void hush(const char *tag, const char *fmt, ...) { (void)tag, (void)fmt; }

static int fail(const char *what)
{
    if (what) snprintf(me->err, sizeof me->err, "%.239s", what);
    __sync_synchronize();
    me->state = PT_FAILED;
    return 0;
}

/* what ALSA says, in words that help */
static void explain(char *e, size_t n)
{
    const char *add = strstr(e, "No space left") ? " (not enough USB bandwidth with the other interfaces on the same port: test it alone)"
                      : strstr(e, "busy") ? " (another program has it)" : NULL;
    size_t l = strlen(e);
    if (add && l < n) snprintf(e + l, n - l, "%s", add);
}

/* the interface's clock source and whether it's locked, for the screen */
static void clock_look(void)
{
    UcClock c;
    if (me->cardnum < 0 || me->ipad || uc_read(me->cardnum, &c) < 2 || c.cur < 0) return;
    uc_short(&c, c.cur, me->clock, sizeof me->clock);
    me->locked = c.valid[c.cur];
}

static int slot_run(int out, unsigned *lost)
{
    const unsigned x = me->xruns, a = me->added;
    slot_out = out, slot_pos = 0;
    atomic_store(&slot, SLOT_GO);
    while (atomic_load(&slot) != SLOT_FULL) {
        if (me->stop || !dx_alive()) return 0;
        usleep(10000);
    }
    atomic_store(&slot, SLOT_IDLE);
    *lost = (me->xruns - x) + (me->added - a);
    return 1;
}

static void patch(void)
{
    float tone[PT_MAXCH];
    unsigned lost;
    const size_t bytes = (size_t)slot_len * (size_t)me->ch_in * sizeof(float);
    slot_rec = malloc(bytes);
    if (!slot_rec) { fail("not enough memory"); return; }
    memset(slot_rec, 0, bytes); /* (its pages there before the audio thread writes them) */
    slot_amp = powf(10.f, (float)me->level / 20.f);
    usleep(300000);
    if (slot_run(-1, &lost)) {
        pt_patch_quiet(slot_rec, me->ch_in, me->rate, tone, me->quiet);
        for (int o = 0; o < me->ch_out; o++) {
            me->out_now = o + 1;
            if (!slot_run(o, &lost) || (lost && !slot_run(o, &lost))) break; /* (a dropout in it: once more) */
            me->shaky[o] = lost != 0;
            pt_patch_look(slot_rec, me->ch_in, me->rate, slot_amp, tone, me->link[o]);
            __sync_synchronize();
            me->done = o + 1;
        }
    }
    me->out_now = -2;
}

/* ---------------------------------------------------------------- WATCH's report, written as it goes */
static FILE *rep;
static void at_text(char *o, size_t n, double t)
{
    time_t w = time(NULL);
    struct tm tm;
    localtime_r(&w, &tm);
    const int s = (int)t;
    snprintf(o, n, "%02d:%02d:%02d  %d:%02d:%04.1f in", tm.tm_hour, tm.tm_min, tm.tm_sec, s / 3600, s / 60 % 60, t - s / 60 * 60);
}
static void say(double t, const char *what)
{
    char at[64], l[100];
    at_text(at, sizeof at, t);
    snprintf(l, sizeof l, "%.34s  %.60s", at, what);
    memcpy(me->ev[me->nev % PT_EVS], l, sizeof l);
    __sync_synchronize();
    me->nev++;
    if (rep && me->nev <= 5000) fprintf(rep, "%s\n", l), fflush(rep);
}

static void faults(void)
{
    for (; atomic_load(&ev_r) != atomic_load(&ev_w); atomic_fetch_add(&ev_r, 1)) {
        const Ev e = evq[atomic_load(&ev_r) % EVQ];
        char w[80];
        if (e.f.kind == 'x') snprintf(w, sizeof w, "DROPOUT: the Brick was late, or the interface stalled");
        else if (e.f.kind == 's') me->faults++, snprintf(w, sizeof w, "SLIP on in %d: %.0f sample%s %s", e.f.ch + 1, fabs(e.f.val), fabs(e.f.val) < 1.5 ? "" : "s", e.f.val > 0 ? "lost" : "added");
        else if (e.f.kind == 'c') me->faults++, snprintf(w, sizeof w, "CLICK on in %d", e.f.ch + 1);
        else me->faults++, snprintf(w, sizeof w, "the tone went away on in %d", e.f.ch + 1);
        say(e.t, w);
    }
    for (int c = 0; c < me->ch_in; c++) {
        const PtWatchCh *k = watch.c + c;
        me->watch[c].tone |= k->state && !k->warm;
        me->watch[c].clicks = k->clicks, me->watch[c].slips = k->slips, me->watch[c].ppm = (float)k->ppm;
    }
}

static void watch_loop(void)
{
    if (*me->file && (rep = fopen(me->file, "w"))) {
        fprintf(rep, "BrickIO Probe, %s: %s (%s%s%s)\n%d out / %d in, %d Hz, %d frames x %d, %s; a 1 kHz tone %d dB below full scale on every output; for %d min\n",
                me->secs >= 1800 ? "long run" : "clock check", me->name, me->card, *me->key ? ", " : "", me->key, me->ch_out, me->ch_in, me->rate, me->frames,
                me->periods, dx_way_name(me->way), -me->level, me->secs / 60);
        if (*me->clock) fprintf(rep, "clock source: %s%s\n", me->clock, me->locked == 0 ? ", NOT LOCKED" : me->locked == 1 ? ", locked" : "");
        fprintf(rep, "\n"), fflush(rep);
    }
    int was = me->locked;
    double next = now_s() + 2;
    while (!me->stop && dx_alive() && me->elapsed < me->secs) {
        usleep(100000);
        me->elapsed = now_s() - t0;
        faults();
        if (now_s() < next) continue;
        next += 2;
        clock_look();
        if (me->locked == 0 && was != 0) me->unlocks++, say(me->elapsed, "the clock source LOST ITS LOCK");
        else if (me->locked == 1 && was == 0) say(me->elapsed, "the clock source is locked again");
        was = me->locked;
    }
    faults();
    if (!rep) { if (*me->file) snprintf(me->note, sizeof me->note, "the report couldn't be written (%s)", strerror(errno)); return; }
    fprintf(rep, "\nran %.1f min%s\ndropouts %u, clicks and slips %u, clock source lost %u times, frames brickio put in %u\n", me->elapsed / 60,
            !dx_alive() ? " (THE INTERFACE WENT AWAY)" : me->stop ? " (stopped)" : "", me->xruns, me->faults, me->unlocks, me->added);
    if (me->hz_now > 0)
        fprintf(rep, "the interface's clock: %.2f Hz by the Brick's (%+.0f ppm; both are only as good as their crystals), %.2f to %.2f over 10 s\n", me->hz_now,
                (me->hz_now / me->rate - 1) * 1e6, me->hz_lo, me->hz_hi);
    for (int c = 0; c < me->ch_in; c++) {
        if (!me->watch[c].tone) { fprintf(rep, "in %-2d  no tone came back: not judged\n", c + 1); continue; }
        fprintf(rep, "in %-2d  %u clicks, %u slips, the tone's pitch %+.1f ppm\n", c + 1, me->watch[c].clicks, me->watch[c].slips, me->watch[c].ppm);
    }
    int bad = ferror(rep);
    if (fclose(rep) != 0 || bad) snprintf(me->note, sizeof me->note, "the report couldn't be saved whole: is the SD card full?");
}

/* WATCH: the Brick set for audio as the apps and the test's runs have it, so a dropout here is one they'd have. Put back
 * when this process ends, however it ends (tune.h) */
static int idle_fd = -1;
static void as_an_app(void)
{
    static RtsIrq irq;
    char n[200];
    if (geteuid() != 0 || me->cardnum < 0) return;
    const TuneConfig tc = {.keep_off = (1u << 2) | (1u << 3), .keep_wifi = me->keep_wifi};
    if (tune_start(&tc) != 0) return;
    idle_fd = rts_noidle_open(n, sizeof n);
    rts_usb_awake_kept(me->cardnum, tune_remember);
    if (rts_irq_steer(me->cardnum, 2, &irq, n, sizeof n) > 0)
        for (int i = 0; i < irq.n; i++) snprintf(n, sizeof n, "/proc/irq/%d/smp_affinity_list", irq.e[i].irq), tune_remember(n, irq.e[i].was);
}

static int run_both(void)
{
    if (me->ch_out < 1) return fail("it has no outputs");
    if (me->mode == PT_PATCH && me->ch_in < 1) return fail("it has no inputs: nothing to listen on");
    if (!me->frames) me->frames = 256 * (me->rate > 96000 ? 4 : me->rate > 48000 ? 2 : 1);
    if (!me->periods) me->periods = 3;
    DxConfig c = {.card = me->card, .ch_in = me->ch_in, .ch_out = me->ch_out, .frames = me->frames, .periods = me->periods, .on_thread = rt_thread,
                  .period = both, .log = hush, .rate = me->rate, .resample = 1, .native = 1, .dev_out = me->pcm_out, .dev_in = me->pcm_in};
    char e[200], e2[200];
    pt_gen_init(&gen, me->rate, me->ch_out), pt_meter_init(&meter, me->ch_in);
    pt_watch_init(&watch, me->rate, me->ch_in, powf(10.f, (float)me->level / 20.f));
    slot_len = pt_slot_frames(me->rate);
    if (me->mode == PT_WATCH) as_an_app();
    clock_look();
    t0 = now_s();
    if (dx_start(&c, e, sizeof e) < 0) {
        explain(e, sizeof e);
        if (me->mode == PT_PATCH || !me->ch_in) return fail(e);
        const int in = me->ch_in; /* the output alone: a tone still helps */
        c.ch_in = me->ch_in = watch.ch = 0;
        if (dx_start(&c, e2, sizeof e2) < 0) { me->ch_in = in; return fail(e); }
        snprintf(me->note, sizeof me->note, "its inputs wouldn't start with its outputs: outputs only (%.90s)", e);
    }
    me->frames = dx_frames(), me->way = dx_way(), me->native = dx_native(), me->resampling = dx_resampling();
    me->out_ok = 1, me->in_ok = me->ch_in > 0;
    me->state = PT_GOING;
    if (me->mode == PT_PATCH) patch();
    else if (me->mode == PT_WATCH) watch_loop();
    else
        for (int i = 1; !me->stop && dx_alive(); i++) {
            usleep(50000);
            me->elapsed = now_s() - t0;
            if (i % 40 == 0) clock_look();
        }
    const int gone = !dx_alive() && !me->stop;
    if (me->mode == PT_TONE) me->on = 0, usleep(40000); /* (faded, not cut) */
    dx_stop();
    rts_noidle_close(&idle_fd), tune_stop();
    if (gone) return fail("the interface went away");
    if (me->state != PT_FAILED) me->state = PT_ENDED;
    return 0;
}

/* ---------------------------------------------------------------- one way: METERS, RECORD, and TONE to the iPad. plughw,
 * as uaipad.h's own thread runs it, whose ALSA functions these are */
static float *rec_ring; /* RECORD: 4 s, the audio thread to the one that writes the file */
static long rec_len;
static atomic_long rec_w, rec_r;
static atomic_uint rec_lost;

static int one_open(ui_pcm **p, int out, int ch, char *e, size_t n)
{
    char dev[80];
    if (me->ipad) {
        const int c = ui_card();
        if (c < 0) { snprintf(e, n, "the port's audio card isn't there"); return -1; }
        snprintf(dev, sizeof dev, "plughw:%d", c);
    } else if (!strncmp(me->card, "pcm:", 4)) snprintf(dev, sizeof dev, "%s", me->card + 4);
    else snprintf(dev, sizeof dev, "plughw:CARD=%s,DEV=%d", me->card, out ? me->pcm_out : me->pcm_in);
    int r = UA_.open(p, dev, out ? 0 : 1, 1);
    if (r < 0) { *p = NULL, snprintf(e, n, "open: %s", strerror(-r)); return -1; }
    /* 14 FLOAT_LE, 3 RW_INTERLEAVED; 100 ms */
    if ((r = UA_.set_params(*p, 14, 3, (unsigned)ch, (unsigned)me->rate, 1, 100000)) < 0) {
        UA_.close(*p), *p = NULL, snprintf(e, n, "set up: %s", strerror(-r));
        return -1;
    }
    return 0;
}

static void *one_way(void *arg)
{
    (void)arg;
    enum { N = 256 };
    static float buf[N * PT_MAXCH];
    const int out = me->mode == PT_TONE, ch = out ? me->ch_out : me->ch_in;
    ui_pcm *p = NULL;
    char e[200] = "";
    double tried = now_s();
    rt_thread();
    while (atomic_load(&going)) {
        if (!p) { /* (the iPad's card comes with the port, and may go and come back) */
            if (one_open(&p, out, ch, e, sizeof e) < 0) {
                if (!me->ipad || now_s() - tried > 5) { explain(e, sizeof e), fail(e); return NULL; }
                usleep(200000);
                continue;
            }
            me->out_ok = out, me->in_ok = !out, me->state = PT_GOING;
        }
        long r;
        if (out) {
            const PtCtl c = controls();
            me->out_now = pt_gen_block(&gen, &c, buf, N);
            for (long k = 0; k < N && atomic_load(&going);) {
                r = UA_.writei(p, buf + k * ch, (unsigned long)(N - k));
                if (r > 0) { k += r; continue; }
                if (r == -EAGAIN || r == 0) { usleep(2000); continue; } /* (the iPad isn't recording) */
                me->xruns++;
                if (UA_.recover(p, (int)r, 1) < 0) { UA_.close(p), p = NULL, tried = now_s(); break; }
            }
            continue;
        }
        r = UA_.readi(p, buf, N);
        if (r == -EAGAIN || r == 0) { usleep(2000); continue; }
        if (r < 0) {
            if (now_s() - t0 > 0.5) me->xruns++;
            rate_again();
            if (UA_.recover(p, (int)r, 1) >= 0 && r != -ENODEV) continue;
            UA_.close(p), p = NULL, tried = now_s();
            if (!me->ipad) { fail("the interface went away"); return NULL; }
            continue;
        }
        rate_tick(now_s(), atomic_fetch_add(&frames_in, r) + r);
        take_levels(buf, (int)r);
        if (rec_ring) {
            long w = atomic_load(&rec_w);
            if (w + r - atomic_load(&rec_r) > rec_len) { atomic_fetch_add(&rec_lost, (unsigned)r); continue; }
            for (long i = 0; i < r; i++, w++) memcpy(rec_ring + (w % rec_len) * ch, buf + i * ch, sizeof(float) * (size_t)ch);
            atomic_store(&rec_w, w);
        }
    }
    if (p) UA_.close(p);
    return NULL;
}

/* what's in the ring, into the file. The frames written, -1 it won't take them */
static long rec_flush(FILE *f, long left)
{
    static uint8_t b[512 * PT_MAXCH * 3];
    long done = 0, r = atomic_load(&rec_r), n = atomic_load(&rec_w) - r;
    if (n > left) n = left;
    while (done < n) {
        const long at = (r + done) % rec_len;
        long k = n - done > 512 ? 512 : n - done;
        if (k > rec_len - at) k = rec_len - at;
        pt_wav_24(rec_ring + at * me->ch_in, b, (int)k * me->ch_in);
        if (fwrite(b, (size_t)me->ch_in * 3, (size_t)k, f) != (size_t)k) return -1;
        done += k;
    }
    atomic_store(&rec_r, r + n);
    return n;
}

static int run_one(void)
{
    const int out = me->mode == PT_TONE;
    if (me->ipad) {
        char n[240] = "";
        if (!ui_load(".", n, sizeof n)) return fail(n);
        const int ch = ui_set_channels(me->ipad, me->rate);
        if (out) me->ch_out = ch, me->ch_in = 0;
        else me->ch_in = ch, me->ch_out = 0;
        if (!ui_gadget_up(out ? UI_RECORD : UI_SAMPLE, me->rate, "Brick", n, sizeof n)) return fail(n);
        me->port = 1;
    }
    if (!out && me->ch_in < 1) return fail("it has no inputs");
    if (ui_alsa() < 0) return fail("libasound couldn't be loaded");
    pt_gen_init(&gen, me->rate, me->ch_out), pt_meter_init(&meter, me->ch_in);
    FILE *f = NULL;
    long left = 0, total = 0;
    uint8_t h[PT_WAV_HEAD];
    const long fb = me->ch_in * 3L;
    if (me->mode == PT_RECORD) {
        struct statvfs v;
        left = (long)me->secs * me->rate;
        if ((double)left * (double)fb > 2e9) left = 2000000000L / fb;
        rec_len = me->rate * 4L, rec_ring = calloc((size_t)rec_len * (size_t)me->ch_in, sizeof(float));
        if (!rec_ring) return fail("not enough memory");
        for (long i = 0; i < rec_len * me->ch_in; i += 512) ((volatile float *)rec_ring)[i] = 0;
        f = fopen(me->file, "wb");
        if (!f) { snprintf(me->err, sizeof me->err, "the file couldn't be made: %s", strerror(errno)); return fail(NULL); }
        if (fstatvfs(fileno(f), &v) == 0 && (double)v.f_bavail * (double)v.f_frsize < (double)left * (double)fb + 5e6) {
            fclose(f), unlink(me->file);
            return fail("not enough room on the SD card for that long");
        }
        pt_wav_head(h, me->ch_in, me->rate, 0), fwrite(h, 1, sizeof h, f);
    }
    clock_look();
    t0 = now_s();
    pthread_t th;
    if (pthread_create(&th, NULL, one_way, NULL) != 0) { if (f) fclose(f), unlink(me->file); return fail("no thread"); }
    int bad = 0;
    for (int i = 1; !me->stop && me->state != PT_FAILED && !bad && (!f || total < left); i++) {
        usleep(50000);
        if (me->ipad) me->port = ui_port();
        else if (i % 40 == 0) clock_look();
        if (f) {
            const long k = rec_flush(f, left - total);
            if (k < 0) bad = 1;
            else total += k, me->elapsed = (double)total / me->rate;
        } else me->elapsed = now_s() - t0;
    }
    if (out) me->on = 0, usleep(150000);
    atomic_store(&going, 0);
    pthread_join(th, NULL);
    if (f) {
        const long k = bad ? 0 : rec_flush(f, left - total);
        if (k > 0) total += k;
        else if (k < 0) bad = 1;
        if ((total * fb) & 1) fputc(0, f);
        pt_wav_head(h, me->ch_in, me->rate, (uint32_t)(total * fb));
        if (fseek(f, 0, SEEK_SET) != 0 || fwrite(h, 1, sizeof h, f) != sizeof h) bad = 1;
        if (fflush(f) != 0 || fsync(fileno(f)) != 0) bad = 1;
        if (fclose(f) != 0) bad = 1;
        me->elapsed = (double)total / me->rate;
        const double lost = atomic_load(&rec_lost) / (double)me->rate;
        if (bad) return fail("the SD card stopped taking the recording: is it full?");
        if (!total) unlink(me->file), me->file[0] = 0;
        if (lost > 0) snprintf(me->note, sizeof me->note, "the SD card was too slow: %.1f s missing from it", lost);
    }
    if (me->state != PT_FAILED) me->state = PT_ENDED;
    return 0;
}

/* ---------------------------------------------------------------- MIDI: every port, through midi.c */
static PtMidi mp[PT_PORTS];
static pthread_mutex_t line_m = PTHREAD_MUTEX_INITIALIZER;
static void midi_line(int dev, const char *what)
{
    char at[16], nm[40] = "?", l[100];
    time_t w = time(NULL);
    struct tm tm;
    localtime_r(&w, &tm), strftime(at, sizeof at, "%H:%M:%S", &tm);
    if (dev >= 0) midi_port_name(dev, nm, sizeof nm);
    else snprintf(nm, sizeof nm, "to all");
    snprintf(l, sizeof l, "%s  %-12.20s %.50s", at, nm, what);
    pthread_mutex_lock(&line_m);
    memcpy(me->line[me->nlines % PT_LINES], l, sizeof l);
    __sync_synchronize();
    me->nlines++;
    pthread_mutex_unlock(&line_m);
}

static void midi_in(int dev, const uint8_t *b, int n, uint64_t t, void *ud)
{
    (void)ud;
    if (dev < 0 || dev >= PT_PORTS) return;
    char l[80];
    for (int i = 0; i < n; i++)
        if (pt_midi_byte(mp + dev, b[i], t, l, sizeof l)) midi_line(dev, l);
    me->msgs[dev] = mp[dev].msgs;
    me->clocks[dev] = mp[dev].last ? 1 : 0;
    me->bpm[dev] = mp[dev].bpm;
}

static int run_midi(void)
{
    midi_set_raw(midi_in, NULL);
    if (midi_start(NULL, NULL) < 0) return fail("MIDI couldn't be started");
    me->state = PT_GOING;
    int note = 0, clk = 0;
    unsigned gen_was = midi_ports_gen();
    double off = 0;
    MidiEv ev[64];
    while (!me->stop) {
        usleep(10000);
        while (midi_poll(ev, 64) == 64) { } /* (the lines come from the bytes: the queue is only kept empty) */
        if (midi_ports_gen() != gen_was) gen_was = midi_ports_gen(), memset(mp, 0, sizeof mp); /* (a port went: the numbers moved) */
        int n = 0;
        while (n < PT_PORTS && midi_port_name(n, me->ports[n], sizeof me->ports[n])) n++;
        me->nports = n;
        for (int i = 0; i < n; i++) { /* a clock that has stopped has no tempo */
            const uint64_t t = ui_now_ns();
            if (mp[i].last && t > mp[i].last && t - mp[i].last > 1000000000ull) me->clocks[i] = 0;
        }
        if (me->note_req != note && off == 0) {
            const uint8_t on[3] = {0x90, 60, 100};
            note = me->note_req;
            const int k = me->note_port < 0 ? midi_send(on, 3) : midi_send_to(me->note_port, on, 3);
            midi_line(me->note_port, k > 0 ? "<- SENT: test note C4, ch 1" : "<- the test note wasn't taken");
            off = now_s() + 0.4;
        }
        if (off > 0 && now_s() >= off) {
            const uint8_t o[3] = {0x80, 60, 0};
            midi_send(o, 3), off = 0;
        }
        if (me->clock_out != clk) {
            clk = me->clock_out;
            midi_clock_out(clk ? 120.f : 0.f);
            midi_line(-1, clk ? "<- SENDING: start, clock at 120 BPM" : "<- SENT: stop");
        }
    }
    if (off > 0) { const uint8_t o[3] = {0x80, 60, 0}; midi_send(o, 3); }
    if (clk) midi_clock_out(0);
    usleep(30000);
    midi_stop();
    me->state = PT_ENDED;
    return 0;
}

int pt_child_main(const char *path)
{
    const pid_t up = getppid();
    prctl(PR_SET_PDEATHSIG, SIGKILL); /* the Probe gone: no tone goes on without it */
    if (getppid() != up) return 2;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) return 2;
    me = mmap(NULL, sizeof *me, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (me == MAP_FAILED) return 2;
    if (me->mode == PT_MIDI) return run_midi();
    if (me->ipad || me->mode == PT_METERS || me->mode == PT_RECORD) return run_one();
    return run_both();
}
