/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Probe's screens but for the test's own (part of probe.c, which includes it once, after its drawing): the first
 * one, the test's settings, an interface's details and the tools (pr_tools.h). */
#pragma once

enum { HOME, SETUP, RUN, DONE, INFO, TOOL };
/* what the first screen offers. The last two are the bluebox's own */
enum { M_BEST, M_INFO, M_METERS, M_TONE, M_LOOP, M_CLOCK, M_LONG, M_RECORD, M_MIDI, M_BBTUNE, M_BBFW, M_N };
#define BLUEBOX "368e:0018"
#define NLAB 8

typedef struct {
    int screen, sel, scroll, quit;
    int home, what;     /* the first screen's row; the M_ opened */
    unsigned looked;    /* when the interfaces were last looked for */
    char cards[2048];   /* and what was there */
    PrBuf info;
    char note[400];
} Ui;

static void go_home(Ui *u) { u->screen = HOME, u->sel = u->home; }

/* ALSA's cards, as text, to see one come or go. Not the iPad port's own */
static void cards_text(char *o, size_t n)
{
    char l[256];
    size_t w = 0;
    FILE *f = fopen("/proc/asound/cards", "r");
    o[0] = 0;
    while (f && fgets(l, sizeof l, f)) {
        if (!strchr(l, '[') || strstr(l, "[USBHost") || strstr(l, "[Brick ")) continue;
        const int k = snprintf(o + w, n - w, "%s", l);
        if (k < 0 || (size_t)k >= n - w) break;
        w += (size_t)k;
    }
    if (f) fclose(f);
}

static void title(const char *what)
{
    fill(0, 0, W, CH + SC * 2, C_BAR);
    text(1, 0, C_HI, "BrickIO Probe %s", PR_VERSION);
    text(COLS - (int)strlen(what) - 1, 0, C_DIM, "%s", what);
}

static void footer(const char *s)
{
    fill(0, (ROWS - 1) * CH, W, CH + SC * 2, C_BAR);
    text(1, ROWS - 1, C_FG, "%s", s);
}

/* ---------------------------------------------------------------- the first screen */
static int bluebox_here(const PrEngine *e)
{
    int n;
    const PrCard *c = pr_cards(e, &n);
    for (int i = 0; i < n; i++) if (!strcmp(c[i].key, BLUEBOX)) return 1;
    return 0;
}

static int menu(const PrEngine *e, int *m)
{
    int n = 0;
    const int last = bluebox_here(e) ? M_N : M_BBTUNE;
    for (int i = 0; i < last; i++) m[n++] = i;
    return n;
}

static void draw_home(PrEngine *e, const Ui *u)
{
    title("USB audio, tested");
    int row = 2, n, m[M_N];
    const PrCard *c = pr_cards(e, &n);
    const int nm = menu(e, m), foot = ROWS - 5 - nm - (nm > M_BBTUNE ? 2 : 0);
    text(1, row++, C_HI, "Interfaces found");
    if (!n) text(3, row++, C_BAD, "none: plug a USB audio interface in (through a hub in the top port)");
    for (int i = 0; i < n && row < foot; i++) {
        text(3, row++, C_FG, "%s: %d out / %d in, USB %s", *c[i].product ? c[i].product : c[i].name, c[i].ch_out, c[i].ch_in, c[i].full_speed ? "1.1" : "2.0");
        for (int d = 0; d < 2; d++)
            if (c[i].busy[d][0]) text(5, row++, C_BAD, "its %s is in use by %.60s: it can't be tested", d ? "input" : "output", c[i].busy[d]);
        if (c[i].cfg_more && !c[i].cfg_switched) text(5, row++, C_DIM, "it can have %d out / %d in: More channels, in the best settings test", c[i].cfg_more_out, c[i].cfg_more_in);
    }
    char unf[4][160];
    const int nu = pr_unfinished(e, unf, 4);
    if (nu) text(1, ++row, C_BAD, "A test before this one never finished (did the Brick freeze?): see Find the best settings"), row++;
    row++;
    static const char *N[M_N][2] = {
        {"Find the best settings", "the smallest buffer that runs clean"}, {"Interface info", "channels, rates and formats the Brick sees"},
        {"Input meters", "what arrives on every input of every interface"}, {"Test tones", "to one output, each in turn, or all"},
        {"Loopback check", "which output comes back on which input"}, {"Clock check", "clicks, slips and drift over a few minutes"},
        {"Long run", "30 or 60 minutes, each dropout with its time"}, {"Record the inputs", "to a WAV file on the SD card"},
        {"MIDI monitor", "notes, clock, start and stop as they arrive"}, {"Bluebox tuning", "its buffers and clock (needs the metrics add-on)"},
        {"Bluebox firmware test", "the same 8 runs each time, to compare versions"}};
    text(1, row++, C_HI, "What to do");
    for (int i = 0; i < nm; i++) {
        if (m[i] == M_BBTUNE) row++, text(1, row++, C_HI, "For the bluebox");
        if (i == u->sel) fill(0, row * CH, W, CH, C_SEL);
        text(3, row, i == u->sel ? C_HI : C_FG, "%-24s", N[m[i]][0]);
        text(28, row++, C_DIM, "%s", N[m[i]][1]);
    }
    footer("A open   B quit   up/down choose");
}

/* options for something no longer plugged in: off, as their rows have gone */
static void absent_off(const PrEngine *e, PrOptions *o)
{
    int n, midi = 0, more = 0, full = 0;
    const PrCard *c = pr_cards(e, &n);
    for (int i = 0; i < n; i++) midi |= c[i].midi_ports > 0, more |= c[i].cfg_more || c[i].cfg_switched, full |= c[i].full_speed;
    if (!bluebox_here(e)) o->bbtune = o->firmware = 0;
    if (!midi) o->midi = o->midi_urbs = 0;
    if (!more) o->more_channels = 0;
    if (!full) o->risky = 0;
}

/* ---------------------------------------------------------------- the test's settings */
/* the ones that mean something for what's plugged in (indexes of lab, in draw_setup) */
static int setup_rows(const PrEngine *e, const Ui *u, int *row)
{
    int n, k = 0, midi = 0, more = 0, full = 0;
    const PrCard *c = pr_cards(e, &n);
    const int best = u->what == M_BEST;
    for (int i = 0; i < n; i++) midi |= c[i].midi_ports > 0, more |= c[i].cfg_more || c[i].cfg_switched, full |= c[i].full_speed;
    row[k++] = 0;
    if (best) row[k++] = 1;
    if (best && full) row[k++] = 2;
    row[k++] = 3;
    if (best && more) row[k++] = 4;
    if (midi) row[k++] = 5, row[k++] = 6;
    row[k++] = 7;
    return k;
}

static void draw_setup(PrEngine *e, const PrOptions *o, const Ui *u)
{
    title(o->bbtune ? "bluebox tuning" : o->firmware ? "bluebox firmware test" : "find the best settings");
    int row = 2, n, rows[NLAB];
    const PrCard *c = pr_cards(e, &n);
    for (int i = 0; i < n; i++) {
        text(1, row++, C_FG, "%s: %s", c[i].id, c[i].name);
        text(3, row++, C_DIM, "%s, %s driver, %d out / %d in, %s%s", c[i].full_speed ? "USB full speed (1.1)" : "USB high speed", c[i].driver == 1 ? "newer" : "built-in",
             c[i].ch_out, c[i].ch_in, c[i].sum.uac ? (c[i].sum.uac == 2 ? "UAC 2" : "UAC 1") : "",
             c[i].sum.out_sync == 1 ? ", own clock (async)" : c[i].sum.out_sync == 2 ? ", follows the Brick (adaptive)" : "");
        if (c[i].cfg_switched) text(3, row++, C_HI, "in its USB configuration %d, with the most channels, while the Probe runs", c[i].cfg_active);
        else if (c[i].cfg_more)
            text(3, row++, C_HI, "its USB configuration %d has %d out / %d in (UAC %d): More channels tests it", c[i].cfg_more, c[i].cfg_more_out,
                 c[i].cfg_more_in, c[i].cfg_more_uac);
    }
    char unf[4][160];
    int nu = pr_unfinished(e, unf, 4);
    if (nu) {
        row++;
        text(1, row++, C_BAD, "A probe before this one never finished %d run%s (the Brick froze?):", nu, nu == 1 ? "" : "s");
        for (int i = 0; i < nu && i < 3; i++) text(3, row++, C_BAD, "%s", unf[i]);
        text(3, row++, C_DIM, "they're skipped, and a driver they froze isn't tried (Y forgets them)");
    }
    row++;
    text(1, row++, C_HI, "Settings");
    const char *lab[8] = {"Mode", "Compare drivers", "Risky settings", "Clicks", "More channels", "MIDI clock", "MIDI in URBs", "Low latency"};
    char val[8][120];
    snprintf(val[0], 120, "%s", o->bbtune ? (o->quick ? "quick (about 8 minutes)" : "full (about 20 minutes)") :
             o->firmware ? (o->quick ? "quick (30 s a run)" : "full (90 s a run)") : o->quick ? "quick (about 5 minutes)" : "full (about 15 minutes)");
    snprintf(val[1], 120, o->drivers ? "on: the built-in and the newer driver" : "off");
    snprintf(val[2], 120, o->risky ? "ON: 32 frames on full-speed USB too, last (may freeze)" : "off: nothing that may freeze the Brick");
    snprintf(val[3], 120, o->quiet ? "off: latency estimated, nothing sent out" : "on: a cable from output 1 to input 1 measures latency");
    snprintf(val[4], 120, o->more_channels ? "ON: an interface with a USB configuration with more channels uses it" : "off: as the interface starts");
    static const char *MC[] = {"off: nothing on the MIDI port", "READ: the clock the interface sends, counted", "SEND: clock to the interface, 120 BPM",
                               "BOTH: read its clock and send one (synced both ways)"};
    snprintf(val[5], 120, "%s", MC[o->midi & 3]);
    if (o->midi_urbs > 0) snprintf(val[6], 120, "%d: the newer driver queues %d MIDI input transfers (restart the Brick after installing)", o->midi_urbs, o->midi_urbs);
    else snprintf(val[6], 120, "as it is (7, Linux 5.15's)");
    snprintf(val[7], 120, o->lowlat_off ? "OFF: the newer driver on its usual path (a fuller queue, a little more latency)" : "on: the newer driver's low-latency playback");
    const int nr = setup_rows(e, u, rows);
    for (int i = 0; i < nr; i++) {
        if (i == u->sel) fill(0, row * CH, W, CH, C_SEL);
        text(3, row, i == u->sel ? C_HI : C_FG, "%-16s %s", lab[rows[i]], val[rows[i]]);
        row++;
    }
    row++;
    if (o->bbtune) row += wrapped(1, row, COLS - 2, C_DIM, "Name the firmware in firmware.txt; the report says what its prefill, gain, ring target and integrator could be.", 2) + 1;
    if (o->firmware) row += wrapped(1, row, COLS - 2, C_DIM, "Name the firmware in firmware.txt beside the app; the report compares it with the last test.", 2) + 1;
    if (!o->quiet) wrapped(1, row, COLS - 2, C_DIM, "Clicks are sent to outputs 1-2: turn speakers and headphones down. With a cable from output 1 back to input 1, each run measures the real round trip.", 3);
    footer(n ? "A start   B back   up/down choose   left/right change   Y forget past runs" : "no interface: plug one in   B back");
}

/* ---------------------------------------------------------------- an interface's details */
static void draw_info(const Ui *u)
{
    title("interface info");
    /* the text wrapped, from its line u->scroll */
    int row = 2, skip = u->scroll;
    const char *s = u->info.s ? u->info.s : "";
    while (*s && row < ROWS - 1) {
        int len = (int)strcspn(s, "\n"), all = len;
        const int wide = COLS - 2;
        if (len > wide) {
            len = wide;
            while (len > 0 && s[len] != ' ') len--;
            if (!len) len = wide;
            all = len + (s[len] == ' ');
        } else if (s[len] == '\n') all++;
        if (skip > 0) skip--;
        else text(1, row++, !strncmp(s, "==", 2) || !strncmp(s, "--", 2) ? C_HI : C_FG, "%.*s", len, s);
        s += all;
    }
    footer("up/down scroll   left/right a page   B back");
}

static void info_key(Ui *u, int b)
{
    const int page = ROWS - 5;
    if (b == 0 && u->scroll > 0) u->scroll--;
    else if (b == 1) u->scroll++;
    else if (b == 2) u->scroll = u->scroll > page ? u->scroll - page : 0;
    else if (b == 3) u->scroll += page;
    else if (b == 5) u->scroll = 0, go_home(u);
    else if (b == 7) u->quit = 1;
    int lines = 0;
    for (const char *s = u->info.s; s && *s; s++) lines += *s == '\n';
    if (u->scroll > lines - 5) u->scroll = lines > 5 ? lines - 5 : 0;
}

/* ---------------------------------------------------------------- the tools */
enum { R_IFACE, R_CH, R_RATE, R_CLOCK, R_OUT, R_SIG, R_HZ, R_LEVEL, R_SECS, R_BUF, R_IPAD, R_PORT, R_SEND, R_NROWS };
#define TL_MAX (PR_MAXCARDS + 1)
static const int RATE[6] = {44100, 48000, 88200, 96000, 176400, 192000};
static const int HZ[] = {40, 60, 100, 200, 440, 1000, 2000, 5000, 10000, 15000};
static const int BUFS[][2] = {{64, 2}, {64, 3}, {96, 2}, {96, 3}, {128, 2}, {128, 3}, {192, 3}, {256, 2}, {256, 3}, {512, 3}};
static struct {
    PtTool t[TL_MAX];
    int nt, mode;
    int card, ipad_ch, rate, level, sig, where, hz, buf, secs, meter_ipad, port;
    char clock[80], err[260], msg[500];
    float shown[TL_MAX][PT_MAXCH]; /* the meters, falling slowly */
    PrBuf result;
    int saved;
} tl;

static void tl_reset(void)
{
    tl.rate = 48000, tl.level = PT_LEVEL_START, tl.sig = PT_SIG_ID, tl.where = PT_WALK, tl.hz = 5, tl.ipad_ch = 2, tl.port = -1, tl.buf = 8;
}

static void tl_stop(void)
{
    for (int i = 0; i < tl.nt; i++) pt_free(tl.t + i);
    tl.nt = 0;
    pr_free(&tl.result);
    for (int i = 0; i < TL_MAX; i++) for (int k = 0; k < PT_MAXCH; k++) tl.shown[i][k] = -140;
}

static int tl_going(void)
{
    int g = 0;
    for (int i = 0; i < tl.nt; i++) g |= pt_poll(tl.t + i);
    return g;
}

/* the interface chosen; NULL: the iPad (one past the last, where it can be one) */
static const PrCard *tl_card(const PrEngine *e)
{
    int n;
    const PrCard *c = pr_cards(e, &n);
    return tl.card < n ? c + tl.card : NULL;
}

static int tl_ipad_ok(void) { return (tl.mode == PT_TONE || tl.mode == PT_RECORD) && pt_ipad_there(); }

static int rate_runs(const PrCard *c, int rate)
{
    if (!c) return rate <= 96000;
    for (int i = 0; i < 6; i++) if (RATE[i] == rate) return c->rate_ok[i] > 0;
    return 0;
}

/* c's own rate nearest what was asked for */
static int rate_for(const PrCard *c, int want)
{
    if (rate_runs(c, want)) return want;
    if (rate_runs(c, 48000)) return 48000;
    for (int i = 0; i < 6; i++) if (rate_runs(c, RATE[i])) return RATE[i];
    return 48000;
}

static void tl_run(PtShm *w)
{
    if (tl.nt >= TL_MAX) return;
    if (pt_start(tl.t + tl.nt, w) < 0 && !tl.t[tl.nt].s) { snprintf(tl.err, sizeof tl.err, "%s", w->err); return; }
    tl.nt++;
}

static void tl_ipad(PtShm *w, int mode)
{
    w->mode = mode, w->ipad = tl.mode == PT_METERS ? tl.meter_ipad : tl.ipad_ch, w->cardnum = -1;
    w->rate = tl.mode == PT_METERS || tl.rate > 96000 ? 48000 : tl.rate;
    snprintf(w->card, sizeof w->card, "iPad"), snprintf(w->name, sizeof w->name, "iPad, on the bottom port");
}

/* what's chosen, begun */
static void tl_begin(const PrEngine *e, const PrOptions *o, int what)
{
    static PtShm w;
    int n;
    const PrCard *c = pr_cards(e, &n);
    tl_stop();
    tl.err[0] = tl.msg[0] = 0, tl.saved = 0;
    memset(&w, 0, sizeof w);
    if (tl.mode == PT_MIDI) { w.mode = PT_MIDI, w.note_port = tl.port, tl_run(&w); return; }
    if (tl.mode == PT_METERS) {
        for (int i = 0; i < n; i++)
            if (c[i].has_cap) memset(&w, 0, sizeof w), pt_setup(&w, PT_METERS, c + i, rate_for(c + i, tl.rate)), tl_run(&w);
        if (tl.meter_ipad) memset(&w, 0, sizeof w), tl_ipad(&w, PT_METERS), tl_run(&w);
        return;
    }
    const PrCard *k = tl_card(e);
    if (k) pt_setup(&w, tl.mode, k, tl.rate);
    else if (tl_ipad_ok()) tl_ipad(&w, tl.mode);
    else return;
    w.level = tl.level, w.sig = tl.sig, w.where = tl.where, w.hz = HZ[tl.hz], w.secs = tl.secs;
    if (tl.mode == PT_WATCH) {
        w.frames = BUFS[tl.buf][0], w.periods = BUFS[tl.buf][1];
        pt_file(w.file, sizeof w.file, o->dir, "reports", w.card, what == M_LONG ? "longrun" : "clock", "txt");
    }
    if (tl.mode == PT_RECORD) pt_file(w.file, sizeof w.file, o->dir, "recordings", w.card, "in", "wav");
    tl_run(&w);
}

/* the clock, and the rate, for the interface chosen */
static void tl_look(const PrEngine *e)
{
    const PrCard *c = tl_card(e);
    tl.rate = rate_for(c, tl.rate), tl.clock[0] = 0;
    if (c) pt_clock(c, 0, tl.clock, sizeof tl.clock);
    tl.where = tl.where > 0 ? 1 : tl.where;
}

static int tl_rows(const PrEngine *e, int *r)
{
    int n = 0;
    const PrCard *c = tl_card(e);
    if (tl.mode == PT_MIDI) { r[n++] = R_PORT, r[n++] = R_SEND; return n; }
    if (tl.mode == PT_METERS) {
        r[n++] = R_RATE;
        if (pt_ipad_there()) r[n++] = R_IPAD;
        return n;
    }
    r[n++] = R_IFACE;
    if (!c) r[n++] = R_CH;
    r[n++] = R_RATE;
    if (*tl.clock) r[n++] = R_CLOCK;
    if (tl.mode == PT_TONE) {
        r[n++] = R_OUT, r[n++] = R_SIG;
        if (tl.sig == PT_SIG_SINE) r[n++] = R_HZ;
    }
    if (tl.mode == PT_WATCH) r[n++] = R_BUF;
    if (tl.mode == PT_WATCH || tl.mode == PT_RECORD) r[n++] = R_SECS;
    if (tl.mode != PT_RECORD) r[n++] = R_LEVEL;
    return n;
}

static void tl_open(const PrEngine *e, const PrOptions *o, Ui *u)
{
    static const int MODE[M_N] = {[M_METERS] = PT_METERS, [M_TONE] = PT_TONE, [M_LOOP] = PT_PATCH, [M_CLOCK] = PT_WATCH, [M_LONG] = PT_WATCH, [M_RECORD] = PT_RECORD, [M_MIDI] = PT_MIDI};
    int n;
    pr_cards(e, &n);
    tl_stop();
    tl.err[0] = tl.msg[0] = 0;
    tl.mode = MODE[u->what];
    if (tl.card >= n) tl.card = n && !(tl.card == n && tl_ipad_ok()) ? 0 : n;
    tl.level = PT_LEVEL_START; /* (quiet each time) */
    tl.secs = u->what == M_CLOCK ? 180 : u->what == M_LONG ? 1800 : 30;
    if (tl.mode != PT_MIDI && tl.mode != PT_METERS) tl_look(e);
    u->screen = TOOL, u->sel = 0;
    /* those that only listen start at once; the tones too, silent until A, for the meters */
    if (tl.mode == PT_METERS || tl.mode == PT_MIDI || (tl.mode == PT_TONE && tl_card(e))) tl_begin(e, o, u->what);
}

static int step_in(int v, int n, int d) { return (v + d + n) % n; }

static void tool_key(const PrEngine *e, const PrOptions *o, Ui *u, int b)
{
    int r[R_NROWS], nr = tl_rows(e, r), n;
    const int going = tl_going(), d = b == 3 ? 1 : -1;
    PtShm *s = tl.nt ? tl.t[0].s : NULL;
    pr_cards(e, &n);
    if (u->sel >= nr) u->sel = nr - 1;
    if (b == 7) { tl_stop(), u->quit = 1; return; }
    if (b == 5) {
        if (going && (tl.mode == PT_PATCH || tl.mode == PT_WATCH || tl.mode == PT_RECORD)) { s->stop = 1; return; } /* (ends by itself, with its result) */
        tl_stop(), go_home(u);
        return;
    }
    if (b == 0 && u->sel > 0) u->sel--;
    else if (b == 1 && u->sel < nr - 1) u->sel++;
    else if (b == 6) for (int i = 0; i < tl.nt; i++) tl.t[i].s->reset = 1;
    if (b == 4) {
        if (tl.mode == PT_TONE) {
            if (!going) { tl_begin(e, o, u->what); if (tl.nt) tl.t[0].s->on = 1; }
            else s->on = !s->on;
        } else if (tl.mode == PT_MIDI) {
            if (!going) tl_begin(e, o, u->what);
            else if (r[u->sel] == R_SEND) s->clock_out = !s->clock_out;
            else s->note_port = tl.port, s->note_req++;
        } else if (!going) tl_begin(e, o, u->what);
        else if (tl.mode != PT_METERS) s->stop = 1;
        return;
    }
    if (b != 2 && b != 3) return;
    /* these change the stream: the tones' and the meters' starts again with them; the others' stays until it's over */
    const int row = r[u->sel], stream = row == R_IFACE || row == R_CH || row == R_RATE || row == R_CLOCK || row == R_SECS || row == R_BUF || row == R_IPAD;
    if (stream && going && tl.mode != PT_TONE && tl.mode != PT_METERS) return;
    if (stream && (going || tl.mode == PT_PATCH || tl.mode == PT_WATCH || tl.mode == PT_RECORD)) tl_stop();
    switch (row) {
    case R_IFACE: {
        const int all = n + tl_ipad_ok();
        if (all) tl.card = step_in(tl.card, all, d), tl_look(e);
        break;
    }
    case R_CH: tl.ipad_ch = d > 0 ? (tl.ipad_ch == 8 ? 2 : tl.ipad_ch * 2) : tl.ipad_ch == 2 ? 8 : tl.ipad_ch / 2; break;
    case R_RATE: {
        int k = 0;
        const PrCard *c = tl.mode == PT_METERS ? NULL : tl_card(e);
        while (k < 5 && RATE[k] != tl.rate) k++;
        for (int i = 0; i < 6; i++) if (k = step_in(k, 6, d), rate_runs(c, RATE[k])) break;
        tl.rate = RATE[k];
        break;
    }
    case R_CLOCK: if (tl_card(e)) pt_clock(tl_card(e), d, tl.clock, sizeof tl.clock); break;
    case R_OUT: {
        const PrCard *c = tl_card(e);
        const int ch = s && s->ch_out ? s->ch_out : c ? c->ch_out : tl.ipad_ch; /* walk, 1 .. ch, all */
        int k = step_in(tl.where == PT_ALL ? ch + 1 : tl.where, ch + 2, d);
        tl.where = k == ch + 1 ? PT_ALL : k;
        break;
    }
    case R_SIG: tl.sig = step_in(tl.sig, PT_NSIG, d); break;
    case R_HZ: tl.hz = step_in(tl.hz, (int)(sizeof HZ / sizeof *HZ), d); break;
    case R_LEVEL: tl.level += 2 * d, tl.level = tl.level < PT_LEVEL_MIN ? PT_LEVEL_MIN : tl.level > PT_LEVEL_MAX ? PT_LEVEL_MAX : tl.level; break;
    case R_SECS: {
        static const int WS[] = {60, 180, 600, 1800, 3600}, RS[] = {10, 30, 60, 300};
        const int *v = tl.mode == PT_WATCH ? WS : RS, m = tl.mode == PT_WATCH ? 5 : 4;
        int k = 0;
        while (k < m - 1 && v[k] != tl.secs) k++;
        tl.secs = v[step_in(k, m, d)];
        break;
    }
    case R_BUF: tl.buf = step_in(tl.buf, (int)(sizeof BUFS / sizeof *BUFS), d); break;
    case R_IPAD: tl.meter_ipad = d > 0 ? (tl.meter_ipad == 8 ? 0 : tl.meter_ipad ? tl.meter_ipad * 2 : 2) : tl.meter_ipad == 0 ? 8 : tl.meter_ipad == 2 ? 0 : tl.meter_ipad / 2; break;
    case R_PORT: {
        const int np = s ? s->nports : 0;
        tl.port = step_in(tl.port + 1, np + 1, d) - 1;
        break;
    }
    default: if (s) s->clock_out = !s->clock_out;
    }
    if (stream && (tl.mode == PT_METERS || (tl.mode == PT_TONE && tl_card(e)))) tl_begin(e, o, u->what);
    else if (!stream && s && tl.mode == PT_TONE) s->sig = tl.sig, s->where = tl.where, s->hz = HZ[tl.hz], s->level = tl.level;
}

/* ---------------------------------------------------------------- drawing them */
/* the inputs of tool i: a line each, from line *at of a column cols wide, going on in the next when it's full */
static void meters(int i, int top, int bottom, int wide, int *col, int *row, int heading)
{
    const PtShm *s = tl.t[i].s;
    if (heading) {
        if (*row >= bottom - 1) *row = top, *col += wide;
        const int bad = s->hz_now > 0 && (s->hz_now / s->rate > 1.005 || s->hz_now / s->rate < 0.995);
        text(*col, *row, C_HI, "%.*s", wide - 2, s->name);
        ++*row;
        if (s->state == PT_FAILED) { *row += wrapped(*col + 2, *row, wide - 4, C_BAD, s->err, 3) + 1; return; }
        if (s->ipad) text(*col, *row, s->port == 2 ? C_OK : C_DIM, "%s", s->port == 2 ? "connected: play to the \"Brick\" output" : "waiting: plug the iPad into the bottom port");
        else if (bad) text(*col, *row, C_BAD, "RUNS AT %.0f Hz, not %d: check its clock", s->hz_now, s->rate);
        else text(*col, *row, s->locked == 0 ? C_BAD : C_DIM, "%d Hz%s%s%s%s", s->rate, *s->clock ? ", clock " : "", s->clock, s->locked == 0 ? " NOT LOCKED" : s->locked == 1 ? " locked" : "",
                  s->xruns ? ", dropouts" : "");
        ++*row;
    }
    for (int c = 0; c < s->ch_in; c++) {
        if (*row >= bottom) *row = top, *col += wide;
        if (*col >= COLS) return;
        const PtLevel *l = &s->in[c];
        const float db = (float)pt_db(l->peak);
        float *v = &tl.shown[i][c];
        *v = db > *v - 0.7f ? db : *v - 0.7f; /* (falls ~40 dB a second) */
        const int x = *col + 4, bw = wide - 24, bx = x * CW, bh = CH - SC * 2, y = *row * CH + SC;
        const int full = bw * CW, now = *v <= -72 ? 0 : (int)(full * (*v + 72) / 72), g = full * 54 / 72, r = full * 69 / 72;
        text(*col, *row, *v > -60 ? C_OK : C_DIM, "%2d", c + 1);
        fill(bx, y, full, bh, C_BAR);
        fill(bx, y, now < g ? now : g, bh, C_OK);
        if (now > g) fill(bx + g, y, (now < r ? now : r) - g, bh, C_HI);
        if (now > r) fill(bx + r, y, now - r, bh, C_BAD);
        const double h = pt_db(l->hold);
        if (h > -72) fill(bx + (int)(full * (h + 72) / 72) - SC, y, SC, bh, C_FG);
        if (*v > -120) text(x + bw + 1, *row, C_FG, "%5.0f", *v);
        else text(x + bw + 1, *row, C_DIM, "    -");
        if (h > -120) text(x + bw + 7, *row, C_DIM, "%5.0f", h);
        if (l->clips) text(x + bw + 13, *row, C_BAD, "CLIP");
        ++*row;
    }
    if (heading) ++*row;
}

static int rows_of(const PtShm *s) { return (s->state == PT_FAILED ? 5 : s->ch_in + 3); }

static void clock_line(int row, const PtShm *s)
{
    if (s->hz_now <= 0) { text(1, row, C_DIM, "clock: measuring..."); return; }
    const double off = (s->hz_now / s->rate - 1) * 1e6;
    if (fabs(off) > 5000) text(1, row, C_BAD, "THE INTERFACE RUNS AT %.0f Hz, NOT %d: its clock source is at another rate", s->hz_now, s->rate);
    else text(1, row, C_FG, "clock: %.2f Hz, %+.0f ppm against the Brick's%s%s%s", s->hz_now, off, *s->clock ? "; source " : "", s->clock,
              s->locked == 0 ? ", NOT LOCKED" : s->locked == 1 ? ", locked" : "");
}

static int draw_watch(const PtShm *s, int row)
{
    const int left = (int)(s->secs - s->elapsed), over = s->state == PT_ENDED || s->state == PT_FAILED;
    const unsigned all = s->xruns + s->faults + s->unlocks;
    int tones = 0;
    for (int c = 0; c < s->ch_in; c++) tones += s->watch[c].tone;
    const int rate_bad = s->hz_now > 0 && fabs(s->hz_now / s->rate - 1) > 0.005;
    if (over) text(1, row, all || rate_bad || s->state == PT_FAILED ? C_BAD : C_OK, "%s after %d:%02d%s", all || rate_bad || s->state == PT_FAILED ? "NOT CLEAN" : "CLEAN", (int)s->elapsed / 60, (int)s->elapsed % 60,
                   !all && !tones && s->ch_in ? ", but no tone came back: only dropouts and the clock were watched" : "");
    else text(1, row, C_FG, "%d:%02d gone, %d:%02d to go", (int)s->elapsed / 60, (int)s->elapsed % 60, left / 60 < 0 ? 0 : left / 60, left < 0 ? 0 : left % 60);
    row++;
    text(1, row++, s->xruns ? C_BAD : C_OK, "dropouts %u   (%d frames x %d, %s)", s->xruns, s->frames, s->periods, dx_way_name(s->way));
    text(1, row++, s->faults ? C_BAD : tones ? C_OK : C_DIM, "clicks and slips %u", s->faults);
    clock_line(row++, s);
    if (s->hz_hi > 0) text(1, row++, C_DIM, "over 10 s it ran from %.2f to %.2f Hz%s", s->hz_lo, s->hz_hi, s->unlocks ? "; ITS SOURCE LOST ITS LOCK" : "");
    row++;
    if (!tones) row += wrapped(1, row, COLS - 2, C_DIM, "No 1 kHz tone has come back on an input yet. Connect an output to an input (every output sends it) and clicks and slips are found too.", 2);
    else {
        for (int c = 0, k = 0; c < s->ch_in; c++) {
            if (!s->watch[c].tone) continue;
            const int x = 1 + (k & 1) * (COLS / 2);
            text(x, row, s->watch[c].clicks + s->watch[c].slips ? C_BAD : C_OK, "in %-2d %u clicks %u slips %+.1f ppm", c + 1, s->watch[c].clicks, s->watch[c].slips, s->watch[c].ppm);
            row += k & 1, k++;
        }
        row += 2;
    }
    const unsigned nev = s->nev;
    unsigned room = ROWS - 4 > row ? (unsigned)(ROWS - 4 - row) : 0, k = nev < PT_EVS ? nev : PT_EVS;
    if (k > room) k = room;
    for (unsigned i = nev - k; i != nev; i++) text(1, row++, C_BAD, "%s", s->ev[i % PT_EVS]);
    if (over && *s->file) text(1, ROWS - 3, C_DIM, "report: %s", s->file);
    return row;
}

static void draw_tool(const PrEngine *e, const Ui *u)
{
    static const char *T[M_N] = {[M_METERS] = "input meters", [M_TONE] = "test tones", [M_LOOP] = "loopback check", [M_CLOCK] = "clock check",
                                 [M_LONG] = "long run", [M_RECORD] = "record the inputs", [M_MIDI] = "MIDI monitor"};
    title(T[u->what]);
    int r[R_NROWS], row = 2;
    const int nr = tl_rows(e, r), going = tl_going();
    const PrCard *c = tl_card(e);
    const PtShm *s = tl.nt ? tl.t[0].s : NULL;
    for (int i = 0; i < nr; i++, row++) {
        char v[200] = "";
        const char *lab = "";
        switch (r[i]) {
        case R_IFACE:
            lab = "Interface";
            if (c) snprintf(v, sizeof v, "%.80s", *c->product ? c->product : c->name);
            else snprintf(v, sizeof v, "%s", !tl_ipad_ok() ? "none: plug one in" : tl.mode == PT_TONE ? "iPad on the bottom port (it records the Brick)" : "iPad on the bottom port (it plays to the Brick)");
            break;
        case R_CH: lab = "Channels", snprintf(v, sizeof v, "%d", tl.ipad_ch); break;
        case R_RATE: lab = "Rate", snprintf(v, sizeof v, "%d Hz", tl.rate); break;
        case R_CLOCK: lab = "Clock", snprintf(v, sizeof v, "%s", tl.clock); break;
        case R_OUT:
            lab = "Output";
            if (tl.where == PT_ALL && tl.sig != PT_SIG_ID) snprintf(v, sizeof v, "all at once");
            else if (tl.where <= 0) snprintf(v, sizeof v, "each in turn");
            else snprintf(v, sizeof v, "%d", tl.where);
            break;
        case R_SIG: lab = "Signal", snprintf(v, sizeof v, "%s", pt_sig_name(tl.sig)); break;
        case R_HZ: lab = "Frequency", snprintf(v, sizeof v, "%d Hz", HZ[tl.hz]); break;
        case R_LEVEL: lab = "Level", snprintf(v, sizeof v, "%d dB (0 is full scale)", tl.level); break;
        case R_SECS: lab = "Length", snprintf(v, sizeof v, tl.secs < 60 ? "%d seconds" : tl.secs == 60 ? "1 minute" : "%d minutes", tl.secs < 60 ? tl.secs : tl.secs / 60); break;
        case R_BUF: lab = "Buffer", snprintf(v, sizeof v, "%d frames x %d%s", BUFS[tl.buf][0], BUFS[tl.buf][1], tl.buf == 8 ? "" : " (an app's setting, to try it out)"); break;
        case R_IPAD: lab = "iPad"; if (tl.meter_ipad) snprintf(v, sizeof v, "on the bottom port, playing %d channels to the Brick", tl.meter_ipad); else snprintf(v, sizeof v, "off"); break;
        case R_PORT: {
            lab = "Test note to";
            if (tl.port < 0 || !s || tl.port >= s->nports) snprintf(v, sizeof v, "every port");
            else snprintf(v, sizeof v, "%s", s->ports[tl.port]);
            break;
        }
        default: lab = "Clock out", snprintf(v, sizeof v, "%s", s && s->clock_out ? "SENDING, 120 BPM, to every port" : "off");
        }
        if (i == u->sel) fill(0, row * CH, W, CH, C_SEL);
        text(3, row, i == u->sel ? C_HI : C_FG, "%-13s %s", lab, v);
    }
    row++;
    if (*tl.err) row += wrapped(1, row, COLS - 2, C_BAD, tl.err, 3) + 1;
    if (s && tl.mode != PT_METERS && s->state == PT_FAILED) row += wrapped(1, row, COLS - 2, C_BAD, s->err, 4) + 1;
    if (s && *s->note) row += wrapped(1, row, COLS - 2, C_HI, s->note, 3) + 1;
    int col = 1;
    switch (tl.mode) {
    case PT_METERS: {
        int need = 0;
        for (int i = 0; i < tl.nt; i++) need += rows_of(tl.t[i].s);
        if (!tl.nt) text(1, row, C_DIM, "No interface with inputs. Plug one in%s.", pt_ipad_there() ? ", or turn the iPad on above" : "");
        const int cols = (need + ROWS - 2 - row) / (ROWS - 1 - row), top = row;
        for (int i = 0; i < tl.nt; i++) meters(i, top, ROWS - 1, (COLS - 1) / (cols < 1 ? 1 : cols), &col, &row, 1);
        footer("green number: sound arriving   Y clear the peaks   B back");
        break;
    }
    case PT_TONE: {
        const int on = s && s->on && going, now = s ? s->out_now : -2;
        if (on && now == PT_ALL) text(1, row, C_OK, "PLAYING on every output");
        else if (on && now > 0) text(1, row, C_OK, "PLAYING on output %d of %d", now, s->ch_out);
        else text(1, row, C_DIM, on ? "..." : "silent: turn speakers and headphones down before you start");
        row++;
        if (s && s->ipad) text(1, row++, s->port == 2 ? C_OK : C_HI, "%s", s->port == 2 ? "iPad connected: record its \"Brick\" input" : "waiting: plug the iPad into the bottom port");
        if (tl.sig == PT_SIG_ID) text(1, row++, C_DIM, "high beeps count the units, low ones the tens: 12 is one low, two high");
        row++;
        if (s && s->ch_in && s->state == PT_GOING) {
            text(1, row++, C_HI, "Its inputs");
            meters(0, row, ROWS - 1, (COLS - 1) / (s->ch_in > ROWS - 1 - row ? 2 : 1), &col, &row, 0);
        }
        footer(on ? "A silence   B back   left/right change   Y clear the peaks" : "A play   B back   left/right change   Y clear the peaks");
        break;
    }
    case PT_PATCH:
        if (going) text(1, row++, C_OK, "sending on output %d of %d...", s->out_now > 0 ? s->out_now : 0, s->ch_out);
        else if (!s) row += wrapped(1, row, COLS - 2, C_DIM, "Sends a short chirp and a tone to each output in turn and listens on every input. Connect outputs to inputs with cables and turn speakers down. "
                                                             "The level is what each output sends; around -20 gives the best noise figure.", 5);
        if (s && (s->done || !going)) {
            if (!going && tl.saved && !tl.result.s) pt_patch_text(s, &tl.result);
            PrBuf live = {0};
            if (going) pt_patch_text(s, &live);
            for (const char *t = going ? live.s : tl.result.s; t && *t && row < ROWS - 3;) {
                const int len = (int)strcspn(t, "\n");
                if (len) text(1, row, strstr(t, "UPSIDE") && strstr(t, "UPSIDE") < t + len ? C_BAD : !strncmp(t, "SWAPPED", 7) ? C_BAD : strncmp(t, "out ", 4) ? C_HI : C_FG, "%.*s", len, t);
                row++, t += len + (t[len] == '\n');
            }
            pr_free(&live);
        }
        if (*tl.msg) text(1, ROWS - 3, C_DIM, "%s", tl.msg);
        footer(going ? "A or B stop" : "A start   B back   left/right change");
        break;
    case PT_WATCH:
        if (s && s->state != PT_STARTING) draw_watch(s, row);
        else if (!s) {
            row += wrapped(1, row, COLS - 2, C_DIM, u->what == M_LONG
                ? "Runs the interface for a long time and writes each dropout down with its time. Turn off MustardOS's own sleep timer first, and charge the Brick."
                : "Plays a 1 kHz tone on every output and watches it come back: a slip or a click is two clocks that don't agree, or a lost packet.", 3) + 1;
            wrapped(1, row, COLS - 2, C_DIM, "Connect an output to an input. Turn speakers down: the tone plays all the time.", 2);
        }
        footer(going ? "A or B stop (the report is kept)" : "A start   B back   left/right change");
        break;
    case PT_RECORD:
        if (going) text(1, row, C_BAD, "RECORDING  %d:%02d of %d:%02d", (int)s->elapsed / 60, (int)s->elapsed % 60, s->secs / 60, s->secs % 60);
        else if (s && s->state == PT_ENDED && *s->file) text(1, row, C_OK, "saved, %.0f s: %s", s->elapsed, s->file);
        else if (!s) text(1, row, C_DIM, "every input into one 24-bit WAV, in the Probe's recordings folder");
        row += 1;
        if (s && s->ipad && going) text(1, row++, s->port == 2 ? C_OK : C_HI, "%s", s->port == 2 ? "iPad connected: play to its \"Brick\" output" : "waiting: plug the iPad into the bottom port");
        row++;
        if (s && s->ch_in && going) meters(0, row, ROWS - 1, (COLS - 1) / (s->ch_in > ROWS - 1 - row ? 2 : 1), &col, &row, 0);
        footer(going ? "A or B stop (what's recorded is kept)" : "A record   B back   left/right change");
        break;
    default:
        if (!s) break;
        if (!s->nports) text(1, row++, C_DIM, "No MIDI port. Plug one in: it's found by itself.");
        for (int i = 0; i < s->nports && i < 8; i++) {
            if (s->clocks[i] && s->bpm[i] > 0) text(1, row++, C_FG, "%-20s %5u messages, clock %.1f BPM", s->ports[i], s->msgs[i], s->bpm[i]);
            else text(1, row++, C_FG, "%-20s %5u messages%s", s->ports[i], s->msgs[i], s->clocks[i] ? ", clock" : ", no clock");
        }
        row++;
        {
            const unsigned nl = s->nlines, room = ROWS - 1 > row ? (unsigned)(ROWS - 1 - row) : 0;
            unsigned k = nl < PT_LINES ? nl : PT_LINES;
            if (k > room) k = room;
            for (unsigned i = nl - k; i != nl; i++) text(1, row++, strstr(s->line[i % PT_LINES], "<-") ? C_HI : C_FG, "%s", s->line[i % PT_LINES]);
        }
        footer(r[u->sel < nr ? u->sel : 0] == R_SEND ? "A clock out on / off   B back" : "A send a test note   B back   left/right change");
    }
}

/* once a frame: what a tool that ended left to do */
static void tool_tick(const PrOptions *o)
{
    if (tl.mode != PT_PATCH || !tl.nt || tl.saved || tl_going()) return;
    char p[400] = "";
    tl.saved = 1;
    if (!tl.t[0].s->done) return;
    pt_patch_save(tl.t[0].s, o->dir, p, sizeof p);
    snprintf(tl.msg, sizeof tl.msg, *p ? "report: %s" : "THE REPORT COULDN'T BE SAVED%s", p);
}

static void home_key(PrEngine *e, PrOptions *o, Ui *u, int b)
{
    int m[M_N];
    const int n = menu(e, m);
    if (u->sel >= n) u->sel = n - 1;
    if (b == 0 && u->sel > 0) u->sel--;
    else if (b == 1 && u->sel < n - 1) u->sel++;
    else if (b == 5 || b == 7) u->quit = 1;
    u->home = u->sel;
    if (b != 4) return;
    u->what = m[u->sel];
    if (u->what == M_INFO) {
        int nc;
        const PrCard *c = pr_cards(e, &nc);
        pr_free(&u->info);
        for (int i = 0; i < nc; i++) pt_info_text(c + i, &u->info), pr_printf(&u->info, "\n");
        pr_printf(&u->info, "%s", nc ? "-- everything the Brick reads from it\n" : "No USB audio interface found.\n");
        pr_printf(&u->info, "%s", pr_inventory_text(e));
        u->scroll = 0, u->screen = INFO;
    } else if (u->what == M_BEST || u->what >= M_BBTUNE) u->screen = SETUP, u->sel = 0;
    else tl_open(e, o, u);
}
