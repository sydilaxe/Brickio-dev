/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's engine: see pr_engine.h */
#define _GNU_SOURCE
#include "pr_engine.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/duplex.h"
#include "../src/kdrv.h"
#include "../src/rtsys.h"
#include "../src/tune.h"
#include "../src/pwfree.h"
#include "../src/uadev.h"

#ifndef PR_VERSION
#define PR_VERSION "dev"
#endif
#define KO "snd-usb-audio-bk.ko"
#define DYNDBG "/sys/kernel/debug/dynamic_debug/control"

static const int RATES[6] = {44100, 48000, 88200, 96000, 176400, 192000};

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static int read_text(const char *path, char *out, size_t n)
{
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    size_t r = fread(out, 1, n - 1, f);
    fclose(f);
    out[r] = 0;
    return (int)r;
}

static int read_line(const char *path, char *out, size_t n)
{
    if (read_text(path, out, n) < 0) return -1;
    out[strcspn(out, "\r\n")] = 0;
    return 0;
}

/* ---------------------------------------------------------------- libasound: what each direction accepts, the controls */
typedef struct snd_pcm snd_pcm_t;
typedef struct snd_hw snd_pcm_hw_params_t;
typedef struct snd_ctl snd_ctl_t;
typedef struct snd_ctl_elem_list snd_ctl_elem_list_t;
typedef struct snd_ctl_elem_id snd_ctl_elem_id_t;
typedef struct snd_ctl_elem_info snd_ctl_elem_info_t;
typedef struct snd_ctl_elem_value snd_ctl_elem_value_t;
typedef unsigned long uframes;

static struct {
    void *lib;
    int (*open)(snd_pcm_t **, const char *, int, int);
    int (*close)(snd_pcm_t *);
    int (*hw_malloc)(snd_pcm_hw_params_t **);
    void (*hw_free)(snd_pcm_hw_params_t *);
    int (*hw_any)(snd_pcm_t *, snd_pcm_hw_params_t *);
    int (*test_access)(snd_pcm_t *, snd_pcm_hw_params_t *, int);
    int (*test_format)(snd_pcm_t *, snd_pcm_hw_params_t *, int);
    int (*test_rate)(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned, int);
    int (*ch_min)(const snd_pcm_hw_params_t *, unsigned *);
    int (*ch_max)(const snd_pcm_hw_params_t *, unsigned *);
    int (*rate_min)(const snd_pcm_hw_params_t *, unsigned *, int *);
    int (*rate_max)(const snd_pcm_hw_params_t *, unsigned *, int *);
    int (*period_min)(const snd_pcm_hw_params_t *, uframes *, int *);
    int (*period_max)(const snd_pcm_hw_params_t *, uframes *, int *);
    int (*buffer_min)(const snd_pcm_hw_params_t *, uframes *);
    int (*buffer_max)(const snd_pcm_hw_params_t *, uframes *);
    int (*periods_min)(const snd_pcm_hw_params_t *, unsigned *, int *);
    int (*periods_max)(const snd_pcm_hw_params_t *, unsigned *, int *);
    int (*is_batch)(const snd_pcm_hw_params_t *);
    int (*is_block)(const snd_pcm_hw_params_t *);
    int (*is_joint)(const snd_pcm_hw_params_t *);
    int (*can_pause)(const snd_pcm_hw_params_t *);
    int (*can_sync)(const snd_pcm_hw_params_t *);
    const char *(*fmt_name)(int);
    const char *(*strerror)(int);
    int (*ctl_open)(snd_ctl_t **, const char *, int);
    int (*ctl_close)(snd_ctl_t *);
    int (*list_malloc)(snd_ctl_elem_list_t **);
    void (*list_free)(snd_ctl_elem_list_t *);
    int (*elem_list)(snd_ctl_t *, snd_ctl_elem_list_t *);
    int (*list_alloc)(snd_ctl_elem_list_t *, unsigned);
    void (*list_free_space)(snd_ctl_elem_list_t *);
    unsigned (*list_count)(const snd_ctl_elem_list_t *);
    unsigned (*list_used)(const snd_ctl_elem_list_t *);
    void (*list_id)(const snd_ctl_elem_list_t *, unsigned, snd_ctl_elem_id_t *);
    int (*id_malloc)(snd_ctl_elem_id_t **);
    void (*id_free)(snd_ctl_elem_id_t *);
    const char *(*id_name)(const snd_ctl_elem_id_t *);
    unsigned (*id_index)(const snd_ctl_elem_id_t *);
    int (*id_iface)(const snd_ctl_elem_id_t *);
    int (*info_malloc)(snd_ctl_elem_info_t **);
    void (*info_free)(snd_ctl_elem_info_t *);
    void (*info_set_id)(snd_ctl_elem_info_t *, const snd_ctl_elem_id_t *);
    int (*elem_info)(snd_ctl_t *, snd_ctl_elem_info_t *);
    int (*info_type)(const snd_ctl_elem_info_t *);
    unsigned (*info_count)(const snd_ctl_elem_info_t *);
    long (*info_min)(const snd_ctl_elem_info_t *);
    long (*info_max)(const snd_ctl_elem_info_t *);
    unsigned (*info_items)(const snd_ctl_elem_info_t *);
    void (*info_set_item)(snd_ctl_elem_info_t *, unsigned);
    const char *(*info_item_name)(const snd_ctl_elem_info_t *);
    int (*info_readable)(const snd_ctl_elem_info_t *);
    int (*info_writable)(const snd_ctl_elem_info_t *);
    int (*val_malloc)(snd_ctl_elem_value_t **);
    void (*val_free)(snd_ctl_elem_value_t *);
    void (*val_set_id)(snd_ctl_elem_value_t *, const snd_ctl_elem_id_t *);
    int (*elem_read)(snd_ctl_t *, snd_ctl_elem_value_t *);
    long (*val_int)(const snd_ctl_elem_value_t *, unsigned);
    int (*val_bool)(const snd_ctl_elem_value_t *, unsigned);
    unsigned (*val_enum)(const snd_ctl_elem_value_t *, unsigned);
} A;

static int alsa_load(void)
{
    if (A.lib) return 0;
    void *l = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!l) return -1;
#define S(f, n) if (!(*(void **)&A.f = dlsym(l, n))) { dlclose(l); return -1; }
    S(open, "snd_pcm_open") S(close, "snd_pcm_close") S(hw_malloc, "snd_pcm_hw_params_malloc") S(hw_free, "snd_pcm_hw_params_free")
    S(hw_any, "snd_pcm_hw_params_any") S(test_access, "snd_pcm_hw_params_test_access") S(test_format, "snd_pcm_hw_params_test_format")
    S(test_rate, "snd_pcm_hw_params_test_rate") S(ch_min, "snd_pcm_hw_params_get_channels_min") S(ch_max, "snd_pcm_hw_params_get_channels_max")
    S(rate_min, "snd_pcm_hw_params_get_rate_min") S(rate_max, "snd_pcm_hw_params_get_rate_max")
    S(period_min, "snd_pcm_hw_params_get_period_size_min") S(period_max, "snd_pcm_hw_params_get_period_size_max")
    S(buffer_min, "snd_pcm_hw_params_get_buffer_size_min") S(buffer_max, "snd_pcm_hw_params_get_buffer_size_max")
    S(periods_min, "snd_pcm_hw_params_get_periods_min") S(periods_max, "snd_pcm_hw_params_get_periods_max")
    S(is_batch, "snd_pcm_hw_params_is_batch") S(is_block, "snd_pcm_hw_params_is_block_transfer")
    S(is_joint, "snd_pcm_hw_params_is_joint_duplex") S(can_pause, "snd_pcm_hw_params_can_pause")
    S(can_sync, "snd_pcm_hw_params_can_sync_start") S(fmt_name, "snd_pcm_format_name") S(strerror, "snd_strerror")
    S(ctl_open, "snd_ctl_open") S(ctl_close, "snd_ctl_close") S(list_malloc, "snd_ctl_elem_list_malloc") S(list_free, "snd_ctl_elem_list_free")
    S(elem_list, "snd_ctl_elem_list") S(list_alloc, "snd_ctl_elem_list_alloc_space") S(list_free_space, "snd_ctl_elem_list_free_space")
    S(list_count, "snd_ctl_elem_list_get_count") S(list_used, "snd_ctl_elem_list_get_used") S(list_id, "snd_ctl_elem_list_get_id")
    S(id_malloc, "snd_ctl_elem_id_malloc") S(id_free, "snd_ctl_elem_id_free") S(id_name, "snd_ctl_elem_id_get_name")
    S(id_index, "snd_ctl_elem_id_get_index") S(id_iface, "snd_ctl_elem_id_get_interface")
    S(info_malloc, "snd_ctl_elem_info_malloc") S(info_free, "snd_ctl_elem_info_free") S(info_set_id, "snd_ctl_elem_info_set_id")
    S(elem_info, "snd_ctl_elem_info") S(info_type, "snd_ctl_elem_info_get_type") S(info_count, "snd_ctl_elem_info_get_count")
    S(info_min, "snd_ctl_elem_info_get_min") S(info_max, "snd_ctl_elem_info_get_max") S(info_items, "snd_ctl_elem_info_get_items")
    S(info_set_item, "snd_ctl_elem_info_set_item") S(info_item_name, "snd_ctl_elem_info_get_item_name")
    S(info_readable, "snd_ctl_elem_info_is_readable") S(info_writable, "snd_ctl_elem_info_is_writable")
    S(val_malloc, "snd_ctl_elem_value_malloc") S(val_free, "snd_ctl_elem_value_free") S(val_set_id, "snd_ctl_elem_value_set_id")
    S(elem_read, "snd_ctl_elem_read") S(val_int, "snd_ctl_elem_value_get_integer") S(val_bool, "snd_ctl_elem_value_get_boolean")
    S(val_enum, "snd_ctl_elem_value_get_enumerated")
#undef S
    A.lib = l;
    return 0;
}

/* the programs holding /dev/snd/pcmC<num>D0<p|c> open: "pipewire (pid 812)", ...; "" none found */
static void pcm_holders(int num, int capture, char *out, size_t n)
{
    char want[64];
    snprintf(want, sizeof want, "/dev/snd/pcmC%dD0%c", num, capture ? 'c' : 'p');
    out[0] = 0;
    size_t w = 0;
    DIR *d = opendir("/proc");
    struct dirent *de;
    while (d && (de = readdir(d))) {
        int pid = atoi(de->d_name);
        if (pid <= 0 || pid == getpid()) continue;
        char fdd[64];
        snprintf(fdd, sizeof fdd, "/proc/%d/fd", pid);
        DIR *f = opendir(fdd);
        struct dirent *fe;
        int hit = 0;
        while (f && !hit && (fe = readdir(f))) {
            char lp[400], tgt[128];
            snprintf(lp, sizeof lp, "%s/%s", fdd, fe->d_name);
            ssize_t k = readlink(lp, tgt, sizeof tgt - 1);
            if (k > 0) tgt[k] = 0, hit = !strcmp(tgt, want);
        }
        if (f) closedir(f);
        if (!hit) continue;
        char cp[64], comm[64] = "?";
        snprintf(cp, sizeof cp, "/proc/%d/comm", pid);
        read_line(cp, comm, sizeof comm);
        int k = snprintf(out + w, n - w, "%s%s (pid %d)", w ? ", " : "", comm, pid);
        if (k > 0 && (size_t)k < n - w) w += (size_t)k;
    }
    if (d) closedir(d);
}

/* the most channels one way at a rate (uadev.h: every PCM device's every setting), and the PCM device that has them
 * (*pcm, if given); 0 if the stream files don't say (then what ALSA accepts on the first device is used) */
static int uad_ch_at(int card, int capture, int rate, int *pcm)
{
    static UadDir d;
    int dev = 0, ch = uad_read(card, capture, &d) ? uad_channels(&d, rate, &dev) : 0;
    if (pcm && ch > 0) *pcm = dev;
    return ch > 32 ? 32 : ch;
}

/* one direction of hw:CARD=id,DEV=pcm: what ALSA accepts. 1 if it has that direction; -1 if another program has it */
static int pcm_caps(PrBuf *b, const char *id, int pcm, int capture, int *ch, int rate_ok[6])
{
    char dev[64];
    snprintf(dev, sizeof dev, "hw:CARD=%s,DEV=%d", id, pcm);
    snd_pcm_t *p = NULL;
    int e = A.open(&p, dev, capture, 1 /* SND_PCM_NONBLOCK: never wait for a busy device */);
    if (e == -EBUSY) return -1; /* (said by the caller, with who has it) */
    if (e < 0) {
        pr_printf(b, "  %s: %s\n", capture ? "input" : "output", e == -ENOENT ? "none" : A.strerror(e));
        return 0;
    }
    snd_pcm_hw_params_t *hw = NULL;
    if (A.hw_malloc(&hw) < 0 || A.hw_any(p, hw) < 0) {
        pr_printf(b, "  %s: its parameters can't be read\n", capture ? "input" : "output");
        if (hw) A.hw_free(hw);
        A.close(p);
        return 1;
    }
    unsigned cmin = 0, cmax = 0, rmin = 0, rmax = 0, pmin = 0, pmax = 0;
    uframes smin = 0, smax = 0, bmin = 0, bmax = 0;
    int dir = 0;
    A.ch_min(hw, &cmin), A.ch_max(hw, &cmax);
    A.rate_min(hw, &rmin, &dir), A.rate_max(hw, &rmax, &dir);
    A.period_min(hw, &smin, &dir), A.period_max(hw, &smax, &dir);
    A.buffer_min(hw, &bmin), A.buffer_max(hw, &bmax);
    A.periods_min(hw, &pmin, &dir), A.periods_max(hw, &pmax, &dir);
    pr_printf(b, "  %s (%s):\n    channels %u%s", capture ? "input" : "output", dev, cmin, cmin != cmax ? "" : "\n");
    if (cmin != cmax) pr_printf(b, " to %u\n", cmax);
    *ch = (int)(cmin == cmax ? cmin : cmax > 32 ? 32 : cmax);
    pr_printf(b, "    formats:");
    for (int f = 0; f <= 60; f++) {
        const char *nm = A.fmt_name(f);
        if (nm && A.test_format(p, hw, f) == 0) pr_printf(b, " %s", nm);
    }
    pr_printf(b, "\n    access:%s%s%s%s\n", A.test_access(p, hw, 0) == 0 ? " mmap-interleaved" : "", A.test_access(p, hw, 1) == 0 ? " mmap-noninterleaved" : "",
              A.test_access(p, hw, 3) == 0 ? " rw-interleaved" : "", A.test_access(p, hw, 4) == 0 ? " rw-noninterleaved" : "");
    pr_printf(b, "    rates %u to %u Hz; runs:", rmin, rmax);
    for (int i = 0; i < 6; i++) {
        int ok = A.test_rate(p, hw, (unsigned)RATES[i], 0) == 0;
        if (ok) pr_printf(b, " %d", RATES[i]);
        rate_ok[i] = rate_ok[i] < 0 ? ok : rate_ok[i] && ok;
    }
    pr_printf(b, "\n    period %lu to %lu frames, buffer %lu to %lu frames, %u to %u periods\n", smin, smax, bmin, bmax, pmin, pmax);
    pr_printf(b, "    %s%s%s%s%s\n", A.is_batch(hw) ? "batch (the position moves a packet at a time) " : "", A.is_block(hw) ? "block transfer " : "",
              A.is_joint(hw) ? "joint duplex " : "", A.can_pause(hw) ? "can pause " : "", A.can_sync(hw) ? "can start in sync" : "");
    A.hw_free(hw);
    A.close(p);
    return 1;
}

static void controls(PrBuf *b, const char *id)
{
    char dev[64];
    snprintf(dev, sizeof dev, "hw:CARD=%s", id);
    snd_ctl_t *c = NULL;
    if (A.ctl_open(&c, dev, 0) < 0) { pr_printf(b, "  controls: can't be opened\n"); return; }
    snd_ctl_elem_list_t *l = NULL;
    snd_ctl_elem_id_t *eid = NULL;
    snd_ctl_elem_info_t *inf = NULL;
    snd_ctl_elem_value_t *v = NULL;
    if (A.list_malloc(&l) < 0 || A.id_malloc(&eid) < 0 || A.info_malloc(&inf) < 0 || A.val_malloc(&v) < 0) goto out;
    if (A.elem_list(c, l) < 0) goto out;
    unsigned n = A.list_count(l);
    if (A.list_alloc(l, n) < 0 || A.elem_list(c, l) < 0) goto out;
    n = A.list_used(l);
    pr_printf(b, "  controls (%u):\n", n);
    static const char *IF[] = {"card", "hwdep", "mixer", "pcm", "rawmidi", "timer", "sequencer"};
    for (unsigned i = 0; i < n; i++) {
        A.list_id(l, i, eid);
        A.info_set_id(inf, eid);
        if (A.elem_info(c, inf) < 0) continue;
        int t = A.info_type(inf), ifc = A.id_iface(eid);
        unsigned cnt = A.info_count(inf);
        pr_printf(b, "    %s '%s'", ifc >= 0 && ifc <= 6 ? IF[ifc] : "?", A.id_name(eid));
        if (A.id_index(eid)) pr_printf(b, ",%u", A.id_index(eid));
        if (t == 1) pr_printf(b, " switch x%u", cnt);
        else if (t == 2) pr_printf(b, " %ld..%ld x%u", A.info_min(inf), A.info_max(inf), cnt);
        else if (t == 3) {
            unsigned items = A.info_items(inf);
            pr_printf(b, " one of");
            for (unsigned k = 0; k < items && k < 12; k++) {
                A.info_set_item(inf, k);
                if (A.elem_info(c, inf) == 0) pr_printf(b, " '%s'", A.info_item_name(inf));
            }
        } else pr_printf(b, " (type %d) x%u", t, cnt);
        if (A.info_readable(inf) && (t == 1 || t == 2 || t == 3)) {
            A.val_set_id(v, eid);
            if (A.elem_read(c, v) == 0) {
                pr_printf(b, " =");
                for (unsigned k = 0; k < cnt && k < 8; k++)
                    pr_printf(b, " %ld", t == 1 ? (long)A.val_bool(v, k) : t == 2 ? A.val_int(v, k) : (long)A.val_enum(v, k));
            }
        }
        pr_printf(b, "%s\n", A.info_writable(inf) ? "" : " (read-only)");
    }
out:
    if (l) A.list_free_space(l), A.list_free(l);
    if (eid) A.id_free(eid);
    if (inf) A.info_free(inf);
    if (v) A.val_free(v);
    A.ctl_close(c);
}

/* ---------------------------------------------------------------- the engine */
enum { S_INIT, S_CABLE, S_WAYS, S_DIAG, S_SIZES, S_RATES, S_DRV_TO, S_DRV_RUNS, S_DRV_BACK, S_CONFIRM, S_REPORT, S_RISKY, S_CARD_DONE, S_ALL_DONE };
_Static_assert(S_CABLE == PR_PHASE_CABLE, "the cable check's phase");
static const char *PHASE[] = {"getting ready", "cable check", "ways of opening", "why hw: won't start", "buffer sizes", "sample rates",
                              "changing driver", "the other driver", "changing driver back", "confirming the best (a long run)", "writing the report",
                              "risky settings", "done with this interface", "done"};

struct PrEngine;
static const char *phase_name(const struct PrEngine *e, int ph);

struct PrEngine {
    PrOptions o;
    char dir[256], exe[512], ko[512];
    PrCard cards[PR_MAXCARDS];
    int ncards, ci;
    PrBuf inv, sys, summary;
    unsigned long long sd0[3]; /* the microSD's counts as the run started (reads, writes, io ms) */
    int sd0_ok;
    PrBuf notes; /* what the card's runs had to say (a driver skipped, a stuck run...), put in its finding */
    PrRun *runs;
    int nruns, cap, next;
    int stage, stopping, started;
    /* the run going */
    pid_t pid;
    PrRun *shm;
    char shm_path[128];
    int cur;
    uint64_t deadline, killed_at;
    int kfd;
    /* the system */
    int tune, noidle_fd, kmod;
    RtsIrq irq;
    int drv_app, drv_now;
    int loop;
    float loop_thr;
    double loop_ms;
    int app_way[2], base_rate, hung, confirms;
    int long_hw; /* the other driver's best, the way the apps would run it there: its long run asked */
    int drv_switch; /* 1: the choice is on the other driver (it ran clean long, with less latency): A writes driver= */
    char label[96]; /* the firmware's name (firmware.txt), for the firmware test */
    int add_debug; /* the next add(): a run with the driver's debug messages on (a key of its own) */
    int again; /* the next add()s: run even if one with the same key ran (the tuning test's repeated starts) */
    int first; /* this card's first run: the runs before it are another card's */
    int choice; /* index of the confirmed run (-1 none) */
    int safer;
    char unf[32][160];
    int nunf;
    char phase[200], report[512];
};

static void card_line(PrBuf *b, const PrCard *c)
{
    pr_printf(b, "card %d '%s' (%s): %s%s%s%s%s%s, %d out / %d in\n", c->num, c->id, c->name, c->usb ? "USB " : "",
              !c->usb ? "not USB" : c->full_speed ? "full speed (USB 1.1: a packet every millisecond)" : !strcmp(c->speed, "480") ? "high speed (USB 2)" : c->speed,
              c->driver >= 0 ? ", " : "", c->driver == 1 ? "on the newer driver" : c->driver == 0 ? "on the built-in driver" : "", c->has_play ? ", output" : "",
              c->has_cap ? ", input" : "", c->ch_out, c->ch_in);
    if (*c->path) pr_printf(b, "  %s\n", c->path);
}

static const char *phase_name(const PrEngine *e, int ph)
{
    if (e->o.bbtune && ph == S_WAYS) return "the bluebox tuning test";
    if (e->o.firmware && ph == S_WAYS) return "the firmware test, on the driver it was on";
    if (e->o.firmware && ph == S_DRV_RUNS) return "the firmware test, on the other driver";
    return PHASE[ph < S_ALL_DONE ? ph : S_ALL_DONE];
}

static int card_driver(int num)
{
    char p[96], l[256];
    snprintf(p, sizeof p, "/sys/class/sound/card%d/device/driver", num);
    ssize_t k = readlink(p, l, sizeof l - 1);
    if (k <= 0) return -1;
    l[k] = 0;
    const char *d = strrchr(l, '/') ? strrchr(l, '/') + 1 : l;
    return !strcmp(d, "snd-usb-audio-bk") ? 1 : !strcmp(d, "snd-usb-audio") ? 0 : -1;
}

/* the card number of id now (-1: not there) */
static int card_num(const char *id)
{
    char t[4096];
    if (read_text("/proc/asound/cards", t, sizeof t) < 0) return -1;
    for (char *l = t; l && *l;) {
        int num;
        char nid[64];
        if (sscanf(l, " %d [%63[^] ]", &num, nid) == 2 && !strcmp(nid, id)) return num;
        l = strchr(l, '\n');
        if (l) l++;
    }
    return -1;
}

PrEngine *pr_new(const PrOptions *o)
{
    PrEngine *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->o = *o;
    snprintf(e->dir, sizeof e->dir, "%s", o->dir ? o->dir : ".");
    e->o.dir = e->dir;
    ssize_t k = readlink("/proc/self/exe", e->exe, sizeof e->exe - 1);
    if (k > 0) e->exe[k] = 0;
    e->noidle_fd = -1, e->kfd = -1, e->pid = -1, e->cur = -1, e->choice = -1, e->safer = -1;
    e->app_way[0] = e->app_way[1] = 0;
    if (e->o.bbtune) e->o.firmware = 0, e->o.drivers = 0; /* (its own runs, on the driver it's on) */
    if (e->o.firmware) e->o.drivers = 1;
    char lp[400], lt[256];
    snprintf(lp, sizeof lp, "%s/firmware.txt", e->dir);
    if (read_text(lp, lt, sizeof lt) > 0) {
        lt[strcspn(lt, "\r\n")] = 0;
        snprintf(e->label, sizeof e->label, "%.95s", lt);
    }
    /* the journal: what a probe that never finished was doing */
    char jp[400], *jt = malloc(1 << 16);
    snprintf(jp, sizeof jp, "%s/probe-journal.txt", e->dir);
    if (jt && read_text(jp, jt, 1 << 16) >= 0) e->nunf = pr_journal_unfinished(jt, e->unf, 32);
    free(jt);
    char pwp[400];
    snprintf(pwp, sizeof pwp, "%s/pipewire-off.txt", e->dir);
    pwf_init(pwp, NULL, 0); /* (a probe that never ended may have left an interface off in PipeWire: given back) */
    return e;
}

void pr_free_engine(PrEngine *e)
{
    if (!e) return;
    pr_stop(e);
    while (e->pid > 0) { pr_step(e); usleep(20000); }
    if (e->o.lowlat_off && e->started) rts_write_file("/sys/module/snd_usb_audio_bk/parameters/lowlatency", "Y");
    if (e->shm) munmap(e->shm, sizeof(PrRun)), unlink(e->shm_path);
    rts_irq_restore(&e->irq);
    rts_noidle_close(&e->noidle_fd);
    if (e->tune) tune_stop();
    if (e->kfd >= 0) close(e->kfd);
    pwf_give_back();
    pr_free(&e->inv), pr_free(&e->sys), pr_free(&e->summary), pr_free(&e->notes);
    free(e->runs);
    free(e);
}

int pr_unfinished(const PrEngine *e, char keys[][160], int max)
{
    int n = e->nunf < max ? e->nunf : max;
    memcpy(keys, e->unf, (size_t)n * 160);
    return n;
}

void pr_forget(PrEngine *e)
{
    char jp[400];
    snprintf(jp, sizeof jp, "%s/probe-journal.txt", e->dir);
    unlink(jp);
    e->nunf = 0;
}

static void journal(PrEngine *e, const char *what, const PrRun *r)
{
    char jp[400], key[160];
    snprintf(jp, sizeof jp, "%s/probe-journal.txt", e->dir);
    pr_run_key(r, key, sizeof key);
    int fd = open(jp, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return;
    char line[256];
    int k = !strcmp(what, "start") ? snprintf(line, sizeof line, "start %s\n", key) : snprintf(line, sizeof line, "end %s %d\n", key, r->state);
    if (write(fd, line, (size_t)k) != k) {}
    fsync(fd); /* on the card before the run starts: a freeze during it is known next time */
    close(fd);
}

/* ---------------------------------------------------------------- the inventory */
static void system_text(PrBuf *b)
{
    char t[8192];
    struct utsname u;
    pr_printf(b, "== the Brick\n");
    if (uname(&u) == 0) pr_printf(b, "kernel: %s %s %s (%s)\n", u.sysname, u.release, u.version, u.machine);
    static const char *ver[] = {"/opt/muos/config/system/version", "/opt/muos/config/version.txt", "/etc/os-release"};
    for (int i = 0; i < 3; i++)
        if (read_line(ver[i], t, sizeof t) == 0 && *t) { pr_printf(b, "system: %s\n", t); break; }
    if (read_line("/proc/device-tree/model", t, sizeof t) == 0 && *t) pr_printf(b, "model: %s\n", t);
    if (read_line("/sys/devices/system/cpu/online", t, sizeof t) == 0) pr_printf(b, "cores online: %s\n", t);
    char g[64] = "", mn[32] = "", mx[32] = "", cur[32] = "";
    read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", g, sizeof g);
    read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_min_freq", mn, sizeof mn);
    read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq", mx, sizeof mx);
    read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", cur, sizeof cur);
    pr_printf(b, "processor: governor %s, %s-%s kHz, now %s kHz\n", g, mn, mx, cur);
    pr_printf(b, "idle states (core 0):");
    for (int s = 0; s < 8; s++) {
        char p[128], nm[32], lat[32], dis[8] = "0";
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu0/cpuidle/state%d/name", s);
        if (read_line(p, nm, sizeof nm) < 0) break;
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu0/cpuidle/state%d/latency", s);
        read_line(p, lat, sizeof lat);
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu0/cpuidle/state%d/disable", s);
        read_line(p, dis, sizeof dis);
        pr_printf(b, " %s (wakes in %s us%s)", nm, lat, !strcmp(dis, "1") ? ", off" : "");
    }
    pr_printf(b, "\n");
    if (read_text("/proc/meminfo", t, sizeof t) > 0) {
        long tot = 0, av = 0;
        char *m = strstr(t, "MemTotal:"), *a = strstr(t, "MemAvailable:");
        if (m) sscanf(m, "MemTotal: %ld", &tot);
        if (a) sscanf(a, "MemAvailable: %ld", &av);
        pr_printf(b, "memory: %ld MB, %ld MB available\n", tot / 1024, av / 1024);
    }
    struct rlimit rl;
    char rt[32] = "?";
    read_line("/proc/sys/kernel/sched_rt_runtime_us", rt, sizeof rt);
    pr_printf(b, "real time: priority limit %s, sched_rt_runtime_us %s%s, %s\n",
              getrlimit(RLIMIT_RTPRIO, &rl) == 0 ? (rl.rlim_cur == RLIM_INFINITY ? "unlimited" : "set") : "?", rt,
              !strcmp(rt, "-1") ? "" : " (real-time threads are held back for 5 % of every second if they'd use it all)",
              geteuid() == 0 ? "running as root" : "NOT root: no driver changes, no audio mode, no real-time priority");
    /* sound servers */
    int pw = 0, wp = 0, pa = 0;
    DIR *d = opendir("/proc");
    struct dirent *de;
    while (d && (de = readdir(d))) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        char p[300], c[64];
        snprintf(p, sizeof p, "/proc/%s/comm", de->d_name);
        if (read_line(p, c, sizeof c) < 0) continue;
        pw |= !strcmp(c, "pipewire"), wp |= !strcmp(c, "wireplumber"), pa |= !strcmp(c, "pulseaudio");
    }
    if (d) closedir(d);
    pr_printf(b, "sound servers: %s%s%s%s\n", pw ? "PipeWire " : "", wp ? "WirePlumber " : "", pa ? "PulseAudio " : "", !pw && !wp && !pa ? "none" : "");
    if (read_line("/proc/asound/version", t, sizeof t) == 0) pr_printf(b, "ALSA: %s\n", t);
    /* USB controllers' interrupts */
    FILE *f = fopen("/proc/interrupts", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            int irq;
            if (sscanf(line, " %d:", &irq) != 1 || (!strstr(line, "hcd") && !strstr(line, "usb") && !strstr(line, "udc"))) continue;
            line[strcspn(line, "\r\n")] = 0;
            char p[64], aff[32] = "";
            snprintf(p, sizeof p, "/proc/irq/%d/smp_affinity_list", irq);
            read_line(p, aff, sizeof aff);
            char *s = line;
            while (*s == ' ') s++;
            pr_printf(b, "interrupt: %s (cores %s)\n", s, aff);
        }
        fclose(f);
    }
    /* the newer driver */
    if (kd_loaded()) {
        pr_printf(b, "newer driver (snd-usb-audio-bk): loaded;");
        d = opendir("/sys/module/snd_usb_audio_bk/parameters");
        while (d && (de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            char p[320], v[128];
            snprintf(p, sizeof p, "/sys/module/snd_usb_audio_bk/parameters/%s", de->d_name);
            if (read_line(p, v, sizeof v) == 0 && strlen(v) < 40) pr_printf(b, " %s=%s", de->d_name, v);
        }
        if (d) closedir(d);
        pr_printf(b, "\n");
    } else pr_printf(b, "newer driver (snd-usb-audio-bk): not loaded\n");
    /* the USB devices and their interfaces' drivers */
    pr_printf(b, "USB devices:\n");
    d = opendir("/sys/bus/usb/devices");
    while (d && (de = readdir(d))) {
        if (de->d_name[0] == '.' || strchr(de->d_name, ':')) continue;
        char p[400], prod[96] = "", man[96] = "", vid[16] = "", pid[16] = "", spd[16] = "", ver[16] = "", pw2[16] = "";
#define RD(name, v) snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/" name, de->d_name), read_line(p, v, sizeof v)
        RD("product", prod); RD("manufacturer", man); RD("idVendor", vid); RD("idProduct", pid); RD("speed", spd); RD("version", ver); RD("bMaxPower", pw2);
#undef RD
        char *v2 = ver;
        while (*v2 == ' ') v2++;
        pr_printf(b, "  %s: %s:%s %s %s, USB%s, %s Mbit/s, %s\n", de->d_name, vid, pid, man, prod, v2, spd, pw2);
        DIR *d2;
        snprintf(p, sizeof p, "/sys/bus/usb/devices/%s", de->d_name);
        if ((d2 = opendir(p))) {
            struct dirent *f2;
            while ((f2 = readdir(d2))) {
                if (!strchr(f2->d_name, ':')) continue;
                char q[600], l[256] = "", cls[8] = "", sub[8] = "";
                snprintf(q, sizeof q, "/sys/bus/usb/devices/%s/%s/driver", de->d_name, f2->d_name);
                ssize_t k = readlink(q, l, sizeof l - 1);
                if (k > 0) l[k] = 0;
                snprintf(q, sizeof q, "/sys/bus/usb/devices/%s/%s/bInterfaceClass", de->d_name, f2->d_name);
                read_line(q, cls, sizeof cls);
                snprintf(q, sizeof q, "/sys/bus/usb/devices/%s/%s/bInterfaceSubClass", de->d_name, f2->d_name);
                read_line(q, sub, sizeof sub);
                pr_printf(b, "    %s class %s/%s: %s\n", f2->d_name, cls, sub, k > 0 ? (strrchr(l, '/') ? strrchr(l, '/') + 1 : l) : "no driver");
            }
            closedir(d2);
        }
    }
    if (d) closedir(d);
    if (read_text("/proc/asound/cards", t, sizeof t) > 0) pr_printf(b, "/proc/asound/cards:\n%s", t);
}

/* ask PipeWire to let go of the card for the test (pwfree.h; given back when the probe ends): pcm_caps's answer after */
static int pw_release(PrCard *c, PrBuf *caps, int dir, int *ch)
{
    char note[600];
    int r = pwf_release(c->num, c->name, c->product, note, sizeof note);
    if (*note) pr_printf(caps, "  (%s)\n", note);
    if (r <= 0) return -1;
    int has = -1;
    for (int t = 0; t < 10 && (has = pcm_caps(caps, c->id, dir ? c->pcm_in : c->pcm_out, dir, ch, c->rate_ok)) < 0; t++) usleep(300000);
    if (has > 0) c->busy[dir][0] = 0;
    return has;
}

/* ---------------------------------------------------------------- USB configurations (0.7)
 * An interface that starts in a configuration with fewer channels than another it has (the MixPre-6 II: USB Audio
 * 1.0 with 2 / 2, and 2.0 with 8 in / 4 out), moved to the other for the test when asked (PrOptions.more_channels),
 * and put back after (pr_usb_restore). Moving it, the kernel lets its drivers go and binds them again: its card
 * goes and comes back */
static struct { char dir[PATH_MAX], key[24]; int was, now; } usw[4];
static int nusw;

static void usb_wait_cards(int want)
{
    for (int i = 0; i < 40; i++) { /* (up to 4 s: the interface set up again) */
        usleep(100000);
        char t[4096];
        int k = 0;
        if (read_text("/proc/asound/cards", t, sizeof t) >= 0)
            for (char *q = t; (q = strstr(q, "USB-Audio")); q++) k++;
        if (k >= want && i >= 5) break;
    }
}

void pr_usb_restore(void)
{
    int n = 0;
    for (int i = 0; i < nusw; i++)
        if (uad_set_config(usw[i].dir, usw[i].was) == 0) n++;
    nusw = 0;
    if (n) usb_wait_cards(n);
}

static void usb_more(PrEngine *e)
{
    if (!e->o.more_channels) { pr_usb_restore(); return; }
    char t[4096];
    if (read_text("/proc/asound/cards", t, sizeof t) < 0) return;
    int moved = 0, cards = 0;
    for (char *l = t; l && *l;) {
        int num;
        char *nl = strchr(l, '\n');
        if (sscanf(l, " %d [", &num) == 1 && strstr(l, "USB-Audio") && (!nl || strstr(l, "USB-Audio") < nl)) {
            char dir[PATH_MAX];
            UadCfg c[8];
            int act = 0, nc;
            cards++;
            if (uad_usbdir(num, dir, sizeof dir) && (nc = uad_configs(dir, c, 8, &act)) > 1) {
                int to = uad_better_config(c, nc, act), seen = 0;
                for (int i = 0; i < nusw; i++) seen |= !strcmp(usw[i].dir, dir);
                if (to && !seen && nusw < 4 && uad_set_config(dir, to) == 0) {
                    snprintf(usw[nusw].dir, sizeof usw[nusw].dir, "%s", dir);
                    uad_key(num, usw[nusw].key, sizeof usw[nusw].key);
                    usw[nusw].was = act, usw[nusw].now = to, nusw++, moved++;
                }
            }
        }
        l = nl ? nl + 1 : NULL;
    }
    if (moved) usb_wait_cards(cards);
}

/* how the card is connected: directly, or through a hub (and which), on which controller (pr_usb_path) */
static void usb_path(PrCard *c)
{
    const char *dev = strrchr(c->usbdir, '/');
    dev = dev ? dev + 1 : c->usbdir;
    char p[PATH_MAX + 64], rs[16] = "", hid[24] = "", hname[96] = "", hs[16] = "", v[8] = "", pp[8] = "";
    int bus = atoi(dev);
    snprintf(p, sizeof p, "/sys/bus/usb/devices/usb%d/speed", bus);
    read_line(p, rs, sizeof rs);
    const char *dot = strrchr(dev, '.');
    if (dot) {
        char hub[64];
        snprintf(hub, sizeof hub, "%.*s", (int)(dot - dev), dev);
        snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/idVendor", hub), read_line(p, v, sizeof v);
        snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/idProduct", hub), read_line(p, pp, sizeof pp);
        if (*v) snprintf(hid, sizeof hid, "%s:%s", v, pp);
        snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/product", hub), read_line(p, hname, sizeof hname);
        snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/speed", hub), read_line(p, hs, sizeof hs);
    }
    pr_usb_path(dev, c->speed, rs, dot ? hid : NULL, dot ? hname : NULL, dot ? hs : NULL, c->via, sizeof c->via, c->path, sizeof c->path);
}

int pr_inventory(PrEngine *e)
{
    usb_more(e);
    pr_free(&e->inv), pr_free(&e->sys);
    e->ncards = 0;
    system_text(&e->sys);
    int alsa = alsa_load() == 0;
    if (!alsa) pr_printf(&e->inv, "libasound couldn't be loaded: no ALSA details\n");
    char t[4096];
    if (read_text("/proc/asound/cards", t, sizeof t) < 0) t[0] = 0;
    for (char *l = t; l && *l && e->ncards < PR_MAXCARDS;) {
        int num;
        char id[64];
        if (sscanf(l, " %d [%63[^] ]", &num, id) == 2) {
            PrCard *c = e->cards + e->ncards;
            memset(c, 0, sizeof *c);
            c->num = num;
            snprintf(c->id, sizeof c->id, "%.31s", id);
            char *dash = strstr(l, "]: ");
            if (dash) {
                char *nl = strchr(dash, '\n');
                snprintf(c->name, sizeof c->name, "%.*s", nl ? (int)(nl - dash - 3) : 80, dash + 3);
            }
            c->usb = rts_usb_dir(num, c->usbdir, sizeof c->usbdir);
            if (c->usb && (!e->o.card || !strcmp(e->o.card, id))) e->ncards++;
        }
        l = strchr(l, '\n');
        if (l) l++;
    }
    if (e->o.card && !strncmp(e->o.card, "pcm:", 4) && !e->ncards) { /* a stand-in (the host's tests): one card, no USB */
        PrCard *c = e->cards;
        memset(c, 0, sizeof *c);
        snprintf(c->id, sizeof c->id, "%s", e->o.card), snprintf(c->name, sizeof c->name, "a stand-in PCM");
        c->num = -1, c->has_play = 1, c->has_cap = 1, c->ch_out = 2, c->ch_in = 2, c->driver = -1;
        for (int i = 0; i < 6; i++) c->rate_ok[i] = RATES[i] == 48000 || RATES[i] == 44100;
        const char *st = getenv("PROBE_STANDIN"); /* ("8x6 368e:0018": other channels, an identity: tests/test_tools.sh) */
        if (st && sscanf(st, "%dx%d %23s", &c->ch_out, &c->ch_in, c->key) >= 2) c->has_cap = c->ch_in > 0, c->has_play = c->ch_out > 0, c->full_speed = !strcmp(c->key, "368e:0018");
        e->ncards = 1;
    }
    for (int i = 0; i < e->ncards; i++) {
        PrCard *c = e->cards + i;
        if (c->num < 0) { card_line(&e->inv, c); continue; }
        char p[400];
        snprintf(p, sizeof p, "%s/speed", c->usbdir);
        read_line(p, c->speed, sizeof c->speed);
        c->full_speed = !strcmp(c->speed, "12") || !strcmp(c->speed, "1.5");
        snprintf(p, sizeof p, "%s/product", c->usbdir);
        read_line(p, c->product, sizeof c->product);
        usb_path(c);
        c->driver = card_driver(c->num);
        uad_key(c->num, c->key, sizeof c->key);
        {
            UadCfg cf[8];
            int nc = uad_configs(c->usbdir, cf, 8, &c->cfg_active), more = uad_better_config(cf, nc, c->cfg_active);
            for (int k = 0; k < nc; k++)
                if (cf[k].value == more) c->cfg_more = more, c->cfg_more_uac = cf[k].uac, c->cfg_more_in = cf[k].ch_in, c->cfg_more_out = cf[k].ch_out;
            for (int k = 0; k < nusw; k++) c->cfg_switched |= !strcmp(usw[k].key, c->key) && usw[k].now == c->cfg_active;
        }
        for (int k = 0; k < 6; k++) c->rate_ok[k] = -1;
        PrBuf caps = {0};
        c->pcm_out = c->pcm_in = 0; /* (each way, the PCM device with the most channels at 48 kHz: uadev.h) */
        if (c->num >= 0) uad_ch_at(c->num, 0, 48000, &c->pcm_out), uad_ch_at(c->num, 1, 48000, &c->pcm_in);
        if (alsa)
            for (int dir = 0; dir < 2; dir++) {
                int *has = dir ? &c->has_cap : &c->has_play, *ch = dir ? &c->ch_in : &c->ch_out;
                /* in use by another program (a sound server that took it as its output, say): such a server lets an
                 * idle device go after a few seconds, so look again for up to 8 s before giving up on it */
                c->busy[dir][0] = 0;
                for (int t = 0; (*has = pcm_caps(&caps, c->id, dir ? c->pcm_in : c->pcm_out, dir, ch, c->rate_ok)) < 0 && t < 16; t++) {
                    if (!t) pcm_holders(c->num, dir, c->busy[dir], sizeof c->busy[dir]);
                    if (strstr(c->busy[dir], "pipewire") || strstr(c->busy[dir], "wireplumber")) break; /* (it keeps it: asked below) */
                    usleep(500000);
                }
                if (*has < 0 && (strstr(c->busy[dir], "pipewire") || strstr(c->busy[dir], "wireplumber")) && !e->o.keep_pipewire)
                    *has = pw_release(c, &caps, dir, ch);
                if (*has < 0) {
                    *has = 0;
                    if (!c->busy[dir][0]) pcm_holders(c->num, dir, c->busy[dir], sizeof c->busy[dir]);
                    if (!c->busy[dir][0]) snprintf(c->busy[dir], sizeof c->busy[dir], "another program");
                    pr_printf(&caps, "  %s: in use by %s\n", dir ? "input" : "output", c->busy[dir]);
                } else if (c->busy[dir][0]) {
                    pr_printf(&caps, "    (it was in use by %s at first, and let go)\n", c->busy[dir]);
                    c->busy[dir][0] = 0;
                }
            }
        for (int k = 0; k < 6; k++) if (c->rate_ok[k] < 0) c->rate_ok[k] = 0;
        if (!c->has_cap) c->ch_in = 0;
        for (int dir = 0; dir < 2 && c->num >= 0; dir++) { /* the channels at each rate: ADAT carries half as many at 88.2 / 96 kHz */
            int n[6], differ = 0, any = 0;
            for (int k = 0; k < 6; k++) n[k] = c->rate_ok[k] ? uad_ch_at(c->num, dir, RATES[k], NULL) : 0, any |= n[k] > 0;
            for (int k = 0; k < 6; k++) differ |= n[k] > 0 && n[k] != (dir ? c->ch_in : c->ch_out);
            if (!any || !differ) continue;
            pr_printf(&caps, "  %s channels by rate:", dir ? "input" : "output");
            for (int k = 0; k < 6; k++) if (n[k] > 0) pr_printf(&caps, " %d Hz %d", RATES[k], n[k]);
            pr_printf(&caps, " (each run uses the rate's)\n");
        }
        for (int d = 0; d < 8; d++) {
            snprintf(p, sizeof p, "/dev/snd/midiC%dD%d", c->num, d);
            if (access(p, F_OK) == 0) c->midi_ports++;
        }
        pr_printf(&e->inv, "\n== ");
        card_line(&e->inv, c);
        if (*c->key) pr_printf(&e->inv, "its identity in the apps' audio.txt: %s\n", c->key);
        if (c->cfg_switched) pr_printf(&e->inv, "USB configuration %d, the one with the most channels, for this test (the setting More channels; put back after)\n", c->cfg_active);
        else if (c->cfg_more)
            pr_printf(&e->inv, "USB configuration %d in use; configuration %d offers %d in / %d out (USB Audio %d.0): the setting More channels tests it\n",
                      c->cfg_active, c->cfg_more, c->cfg_more_in, c->cfg_more_out, c->cfg_more_uac);
        pr_printf(&e->inv, "USB device %s (%s)\n", strrchr(c->usbdir, '/') ? strrchr(c->usbdir, '/') + 1 : c->usbdir, c->product);
        /* the descriptors, decoded */
        snprintf(p, sizeof p, "%s/descriptors", c->usbdir);
        static uint8_t raw[16384];
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            ssize_t r = read(fd, raw, sizeof raw);
            close(fd);
            if (r > 0) {
                pr_printf(&e->inv, "-- USB descriptors\n");
                pr_usb_desc(raw, (size_t)r, &e->inv, &c->sum);
                pr_printf(&e->inv, "-- in short: UAC %d; output %s%s%s; input %s\n", c->sum.uac, pr_sync_name(c->sum.out_sync),
                          c->sum.out_feedback ? ", with a feedback endpoint" : "", c->sum.out_implicit ? ", clocked by the input (implicit feedback)" : "",
                          pr_sync_name(c->sum.in_sync));
            }
        }
        pr_printf(&e->inv, "-- what ALSA accepts\n%s", caps.s ? caps.s : "");
        pr_free(&caps);
        static const char *F[] = {"stream0", "stream1", "usbid", "usbbus", "midi0", "midi1"};
        for (int k = 0; k < 6; k++) {
            char tx[4096];
            snprintf(p, sizeof p, "/proc/asound/card%d/%s", c->num, F[k]);
            if (read_text(p, tx, sizeof tx) > 0) pr_printf(&e->inv, "-- /proc/asound/card%d/%s\n%s%s", c->num, F[k], tx, tx[strlen(tx) - 1] == '\n' ? "" : "\n");
        }
        if (alsa) {
            pr_printf(&e->inv, "-- mixer\n");
            controls(&e->inv, c->id);
        }
        pr_printf(&e->inv, "-- MIDI ports: %d\n", c->midi_ports);
    }
    return e->ncards;
}

const PrCard *pr_cards(const PrEngine *e, int *n)
{
    *n = e->ncards;
    return e->cards;
}

const char *pr_inventory_text(const PrEngine *e) { return e->inv.s ? e->inv.s : ""; }

/* ---------------------------------------------------------------- the runs */
static PrCard *card(PrEngine *e) { return e->ci < e->ncards ? e->cards + e->ci : NULL; }
static int secs(const PrEngine *e) { return e->o.secs > 0 ? e->o.secs : e->o.quick ? 6 : 15; }

static int known(const PrEngine *e, const PrRun *r)
{
    char k1[160], k2[160];
    pr_run_key(r, k1, sizeof k1);
    for (int i = 0; i < e->nruns; i++) {
        if (e->runs[i].phase == S_CONFIRM || e->runs[i].debug != r->debug) continue;
        if (r->phase == S_RISKY && e->runs[i].state == PR_SKIPPED) continue; /* (a risky run skipped before: its turn now) */
        pr_run_key(e->runs + i, k2, sizeof k2);
        if (!strcmp(k1, k2)) return 1;
    }
    return 0;
}

static PrRun *add(PrEngine *e, int way, int rate, int frames, int periods, int s, int phase)
{
    PrCard *c = card(e);
    if (!c) return NULL;
    if (e->nruns == e->cap) {
        int nc = e->cap ? e->cap * 2 : 64;
        PrRun *n = realloc(e->runs, sizeof *n * (size_t)nc);
        if (!n) return NULL;
        e->runs = n, e->cap = nc;
    }
    PrRun *r = e->runs + e->nruns;
    memset(r, 0, sizeof *r);
    snprintf(r->card, sizeof r->card, "%s", c->id);
    r->cardnum = c->num, r->driver = e->drv_now < 0 ? 0 : e->drv_now;
    snprintf(r->via, sizeof r->via, "%s", c->via);
    r->way = way, r->rate = rate, r->frames = frames, r->periods = periods, r->secs = s, r->phase = phase;
    r->ch_in = c->ch_in, r->ch_out = c->ch_out, r->pcm_in = c->pcm_in, r->pcm_out = c->pcm_out;
    if (c->num >= 0) { /* this rate's own (ADAT: 8 at 48 kHz, 4 at 96), and the PCM device that has them */
        int ch = uad_ch_at(c->num, 0, rate, &r->pcm_out);
        if (ch > 0) r->ch_out = ch;
        if (c->ch_in > 0 && (ch = uad_ch_at(c->num, 1, rate, &r->pcm_in)) > 0) r->ch_in = ch;
    }
    r->risky = c->full_speed && frames < dx_packet_frames((unsigned)rate);
    r->full_speed = c->full_speed, r->deep = e->o.firmware;
    r->loop = phase == S_CABLE ? 1 : e->loop;
    r->min_thr = phase == S_CABLE ? 0.02f : e->loop_thr;
    r->prio = e->tune ? 90 : 80;
    r->midi = c->midi_ports ? e->o.midi : 0;
    r->state = PR_WAIT;
    r->debug = e->add_debug; /* (before known(): a debug re-run is not the run it repeats) */
    if (phase != S_CONFIRM && !e->again && known(e, r)) return NULL; /* run already */
    char key[160];
    pr_run_key(r, key, sizeof key);
    for (int i = 0; i < e->nunf; i++)
        if (!strcmp(e->unf[i], key)) {
            r->state = PR_FROZE_BEFORE;
            snprintf(r->err, sizeof r->err, "a probe before this one froze the Brick on this run (or it got stuck in the kernel, or the Brick was turned off)");
        }
    if (r->risky && phase != S_RISKY && r->state == PR_WAIT) { /* (allowed or not: never before the report) */
        r->state = PR_SKIPPED;
        snprintf(r->err, sizeof r->err, e->o.risky ? "below one USB packet on a full-speed interface: can freeze the Brick (run last, after the report)"
                                                   : "below one USB packet on a full-speed interface: can freeze the Brick (allow risky runs to try)");
    }
    e->nruns++;
    return r;
}

static int ways_started(const PrEngine *e, int driver, int way)
{
    for (int i = e->first; i < e->nruns; i++)
        if (e->runs[i].phase == S_WAYS + (driver != e->drv_app ? S_DRV_RUNS - S_WAYS : 0) && e->runs[i].driver == driver && e->runs[i].way == way &&
            e->runs[i].state == PR_DONE)
            return 1;
    return 0;
}

/* pr_pick over this card's runs only: the index into all the runs (-1 none) */
static int pick(const PrEngine *e, int driver, int way, int rate, int *safer)
{
    int n = e->nruns - e->first, sf = -1, b = pr_pick(e->runs + e->first, n, driver, way, rate, safer ? &sf : NULL);
    if (safer) *safer = sf < 0 ? -1 : e->first + sf;
    return b < 0 ? -1 : e->first + b;
}

/* the way the apps take on this driver: the first that starts of hw: linked, plughw linked, plughw */
static int app_way(const PrEngine *e, int driver)
{
    static const int ORDER[] = {DX_WAY_HW_LINKED, DX_WAY_PLUG_LINKED, DX_WAY_PLUG};
    for (int i = 0; i < 3; i++)
        if (ways_started(e, driver, ORDER[i])) return ORDER[i];
    return 0;
}

static int kmsg_open(void)
{
    int fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) lseek(fd, 0, SEEK_END);
    return fd;
}

static void kmsg_take(int fd, PrRun *r)
{
    char rec[2048];
    size_t w = strlen(r->kmsg);
    for (;;) {
        ssize_t k = read(fd, rec, sizeof rec - 1);
        if (k < 0 && errno == EPIPE) continue; /* (overwritten records: go on) */
        if (k <= 0) break;
        rec[k] = 0;
        char *semi = strchr(rec, ';');
        if (!semi) continue;
        unsigned long long ts = 0;
        int pri;
        unsigned long long seq;
        sscanf(rec, "%d,%llu,%llu", &pri, &seq, &ts);
        char *msg = semi + 1;
        msg[strcspn(msg, "\n")] = 0;
        /* (the Wi-Fi going down as the run starts: not the interface's) */
        static const char *NOISE[] = {"xradio", "XRADIO", "sunxi-mmc", "mmc1:", "wlan0", "[STA_", "[TXRX_", "[WSM_"};
        int noise = 0;
        for (size_t k2 = 0; k2 < sizeof NOISE / sizeof *NOISE; k2++) noise |= strstr(msg, NOISE[k2]) != NULL;
        if (noise && (strstr(msg, "mmc0") || strstr(msg, "sdc0"))) noise = 0; /* (the microSD's, not the Wi-Fi's: kept) */
        if (noise) continue;
        r->kmsg_lines++;
        char line[400];
        int n2 = snprintf(line, sizeof line, "[%llu.%03llu] %s\n", ts / 1000000, (ts / 1000) % 1000, msg);
        if (n2 > 0 && w + (size_t)n2 < sizeof r->kmsg) memcpy(r->kmsg + w, line, (size_t)n2 + 1), w += (size_t)n2; /* (whole lines only) */
    }
}

/* the microSD's counts (/sys/block/mmcblk0/stat): reads and writes done, ms with I/O going. 0 if not there */
static int sd_stat(unsigned long long v[3])
{
    char t[256];
    unsigned long long f[11] = {0};
    if (read_text("/sys/block/mmcblk0/stat", t, sizeof t) <= 0) return 0;
    if (sscanf(t, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", f, f + 1, f + 2, f + 3, f + 4, f + 5, f + 6, f + 7, f + 8, f + 9,
               f + 10) < 10)
        return 0;
    v[0] = f[0], v[1] = f[4], v[2] = f[9];
    return 1;
}

static int dyndbg(int on)
{
    struct stat st;
    if (stat(DYNDBG, &st) != 0) {
        mkdir("/sys/kernel/debug", 0700);
        mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
    }
    return rts_write_file(DYNDBG, on ? "module snd_usb_audio_bk +p" : "module snd_usb_audio_bk -p");
}

static void begin(PrEngine *e, int i)
{
    PrRun *r = e->runs + i;
    if (!e->shm) {
        snprintf(e->shm_path, sizeof e->shm_path, "/tmp/brickio-probe-%d.run", (int)getpid());
        int fd = open(e->shm_path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0 || ftruncate(fd, sizeof(PrRun)) < 0) {
            if (fd >= 0) close(fd);
            r->state = PR_FAILED, snprintf(r->err, sizeof r->err, "no room for the run's file in /tmp");
            return;
        }
        e->shm = mmap(NULL, sizeof(PrRun), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (e->shm == MAP_FAILED) { e->shm = NULL; r->state = PR_FAILED; return; }
    }
    r->state = PR_RUNNING;
    {
        /* where the run writes its bluebox timeline, if it reads one: reports/<card>-timeline-<date>-<n>.csv */
        char rd[400], day[32];
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(day, sizeof day, "%Y%m%d-%H%M%S", &tm);
        snprintf(rd, sizeof rd, "%s/reports", e->dir);
        mkdir(rd, 0755);
        snprintf(r->bbm.csv, sizeof r->bbm.csv, "%.120s/%.24s-timeline-%.15s-%d.csv", rd, r->card, day, (i + 1) % 10000);
        snprintf(r->bbm.wcsv, sizeof r->bbm.wcsv, "%.120s/%.24s-windows-%.15s-%d.csv", rd, r->card, day, (i + 1) % 10000);
        if (r->midi) snprintf(r->stall_trace, sizeof r->stall_trace, "%.120s/%.24s-stalls-%.15s-%d.txt", rd, r->card, day, (i + 1) % 10000);
        if (r->driver == 1) snprintf(r->urb_file, sizeof r->urb_file, "%.120s/%.24s-urbs-%.15s-%d.txt", rd, r->card, day, (i + 1) % 10000);
    }
    memcpy(e->shm, r, sizeof *r);
    journal(e, "start", r);
    e->sd0_ok = sd_stat(e->sd0);
    if (r->debug && dyndbg(1) != 0) snprintf(r->lowlat_why, sizeof r->lowlat_why, "(the driver's debug messages couldn't be turned on)");
    e->kfd = kmsg_open();
    e->cur = i;
    e->deadline = now_ms() + (uint64_t)r->secs * 1000u + 10000u;
    e->killed_at = 0;
    pid_t p = fork();
    if (p == 0) {
        execl(e->exe, "brickio-probe", "--run", e->shm_path, (char *)NULL);
        _exit(127);
    }
    e->pid = p;
    if (p < 0) {
        r->state = PR_FAILED, snprintf(r->err, sizeof r->err, "couldn't start the run (%s)", strerror(errno));
        e->cur = -1;
        journal(e, "end", r);
    }
}

/* the run going: finished, or out of time. 1 while it's still going */
static int poll_run(PrEngine *e)
{
    if (e->pid <= 0) return 0;
    PrRun *r = e->runs + e->cur;
    int st = 0;
    pid_t w = waitpid(e->pid, &st, WNOHANG);
    uint64_t t = now_ms();
    if (w == 0) {
        if (!e->killed_at && t > e->deadline) kill(e->pid, SIGKILL), e->killed_at = t;
        if (e->killed_at && t - e->killed_at > 4000) {
            /* killed and still not gone: stuck in the kernel (a driver waiting forever). The device is held:
             * nothing more on this card */
            PrRun keep = *r;
            memcpy(r, e->shm, sizeof *r);
            memcpy(r->kmsg, keep.kmsg, sizeof r->kmsg);
            r->state = PR_HUNG;
            snprintf(r->err, sizeof r->err, "stuck in the kernel: killed, and still not gone after 4 s (the driver is waiting forever)");
            if (e->kfd >= 0) kmsg_take(e->kfd, r), close(e->kfd), e->kfd = -1;
            journal(e, "end", r);
            e->hung = 1, e->pid = -1, e->cur = -1;
            return 0;
        }
        return 1;
    }
    char kept[sizeof r->kmsg];
    memcpy(kept, r->kmsg, sizeof kept);
    memcpy(r, e->shm, sizeof *r);
    memcpy(r->kmsg, kept, sizeof kept);
    if (e->killed_at) r->state = PR_TIMEOUT, snprintf(r->err, sizeof r->err, "stopped answering after %.0f s: killed", r->elapsed);
    else if (r->state == PR_RUNNING || r->state == PR_WAIT) {
        r->state = PR_FAILED;
        if (WIFSIGNALED(st)) snprintf(r->err, sizeof r->err, "the run's process crashed (signal %d)", WTERMSIG(st));
        else if (!*r->err) snprintf(r->err, sizeof r->err, "the run's process ended early (status %d)", WEXITSTATUS(st));
    }
    if (r->debug) dyndbg(0);
    if (e->kfd >= 0) kmsg_take(e->kfd, r), close(e->kfd), e->kfd = -1;
    unsigned long long sd1[3];
    if (e->sd0_ok && sd_stat(sd1))
        r->sd_ok = 1, r->sd_reads = (unsigned)(sd1[0] - e->sd0[0]), r->sd_writes = (unsigned)(sd1[1] - e->sd0[1]), r->sd_busy_ms = (unsigned)(sd1[2] - e->sd0[2]);
    journal(e, "end", r);
    e->pid = -1, e->cur = -1;
    return 0;
}

/* ---------------------------------------------------------------- the driver */
static int find_ko(PrEngine *e)
{
    if (e->o.ko) { snprintf(e->ko, sizeof e->ko, "%s", e->o.ko); return access(e->ko, R_OK) == 0; }
    static const char *dirs[] = {".", "/mnt/mmc/MUOS/application", "/mnt/sdcard/MUOS/application"};
    if (access(KO, R_OK) == 0) { snprintf(e->ko, sizeof e->ko, "%s", KO); return 1; }
    for (int i = 1; i < 3; i++) {
        DIR *d = opendir(dirs[i]);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            snprintf(e->ko, sizeof e->ko, "%s/%s/%s", dirs[i], de->d_name, KO);
            if (access(e->ko, R_OK) == 0) { closedir(d); return 1; }
        }
        if (d) closedir(d);
    }
    e->ko[0] = 0;
    return 0;
}

/* the card on driver want (1 newer); 1 when it's back under its name */
/* the newer driver's MIDI input transfers, if it is loaded: as asked, or its own 7 when "as it is" (it keeps a value
 * from an earlier probe until it is unloaded) */
static void set_midi_urbs(const PrEngine *e)
{
    char v[16];
    snprintf(v, sizeof v, "%d", e->o.midi_urbs > 0 ? e->o.midi_urbs : 7);
    rts_write_file("/sys/module/snd_usb_audio_bk/parameters/midi_in_urbs", v);
    /* (and its low-latency playback, as asked: back on when the probe ends) */
    rts_write_file("/sys/module/snd_usb_audio_bk/parameters/lowlatency", e->o.lowlat_off ? "N" : "Y");
}

static int set_driver(PrEngine *e, int want)
{
    PrCard *c = card(e);
    if (!c || c->num < 0) return 0;
    set_midi_urbs(e);
    if (card_driver(c->num) == want) { e->drv_now = want; return 1; }
    int moved = want ? kd_take() : kd_give_back();
    set_midi_urbs(e); /* (kd_take may have just loaded it, at its default) */
    if (moved <= 0) return 0;
    for (int k = 0; k < 100; k++) { /* the card goes and comes back: up to 10 s */
        usleep(100000);
        int n = card_num(c->id);
        if (n >= 0 && card_driver(n) == want) {
            usleep(300000); /* (its streams and controls settle) */
            c->num = n, c->driver = want, e->drv_now = want;
            rts_usb_awake(n);
            return 1;
        }
    }
    return 0;
}

static void write_report(PrEngine *e);

/* a hw: way that wouldn't start on the newer driver: once more with the driver's debug messages on, so the
 * report says why. 1 if one was added */
static int diag(PrEngine *e, int ways_phase, int phase)
{
    PrCard *c = card(e);
    if (e->drv_now != 1 || !c) return 0;
    for (int i = e->first, n0 = e->nruns; i < n0; i++) {
        PrRun *r = e->runs + i;
        if (r->phase == ways_phase && r->driver == 1 && (r->way == DX_WAY_HW_LINKED || r->way == DX_WAY_HW) && r->state == PR_FAILED) {
            e->add_debug = 1;
            PrRun *d = add(e, r->way, r->rate, 128, 2, 2, phase);
            e->add_debug = 0;
            return d != NULL;
        }
    }
    return 0;
}

/* the firmware test's runs on the driver it's on: what matters for the interface's firmware, run long. 1 if any
 * were added */
static int fw_runs(PrEngine *e, int phase)
{
    static const int B[][3] = {{DX_WAY_HW_LINKED, 64, 3}, {DX_WAY_HW_LINKED, 64, 2}, {DX_WAY_HW_LINKED, 128, 2}, {DX_WAY_HW, 64, 3}};
    static const int N[][3] = {{DX_WAY_HW, 128, 2}, {DX_WAY_HW, 64, 3}, {DX_WAY_HW_LINKED, 128, 2}, {DX_WAY_HW_LINKED, 64, 3}};
    const int(*L)[3] = e->drv_now == 1 ? N : B;
    int s = e->o.secs > 0 ? e->o.secs : e->o.quick ? 30 : 90, n0 = e->nruns;
    for (int i = 0; i < 4; i++) add(e, L[i][0], e->base_rate, L[i][1], L[i][2], s, phase);
    return e->nruns > n0;
}

/* the bluebox tuning test's runs, on the driver it's on, the way the apps run it there (hw: linked on the built-in
 * driver, hw: on the newer one): 1, six stream starts at 64 x 3, each long enough for the loop to settle and hold;
 * 2, a long hold at 64 x 3; 3, the host's buffer at 64 x 2, 128 x 2 and 256 x 3. 1 if any were added */
static int tune_runs(PrEngine *e)
{
    const int way = e->drv_now == 1 ? DX_WAY_HW : DX_WAY_HW_LINKED, R = e->base_rate, q = e->o.quick;
    /* (--secs n: the hold n s; the starts and sizes as long, up to their own length: a short smoke run) */
    const int S = e->o.secs, hold_s = S > 0 ? S : q ? 180 : 600, start_s = S > 0 && S < 25 ? S : q ? 25 : 40, size_s = S > 0 && S < 45 ? S : q ? 45 : 90;
    static const int SZ[][2] = {{64, 2}, {128, 2}, {256, 3}};
    int n0 = e->nruns;
    PrRun *r;
    e->again = 1;
    for (int i = 0; i < 6; i++)
        if ((r = add(e, way, R, 64, 3, start_s, S_WAYS))) r->tune_part = 1;
    if ((r = add(e, way, R, 64, 3, hold_s, S_WAYS))) r->tune_part = 2;
    for (int i = 0; i < 3; i++)
        if ((r = add(e, way, R, SZ[i][0], SZ[i][1], size_s, S_WAYS))) r->tune_part = 3;
    e->again = 0;
    return e->nruns > n0;
}

/* the firmware test looks at the USB side through debugfs and usbmon: there, if the kernel has them */
static void fw_prep(void)
{
    struct stat st;
    if (stat("/sys/kernel/debug/usb", &st) != 0) {
        mkdir("/sys/kernel/debug", 0700);
        mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
    }
    if (stat("/sys/kernel/debug/usb/usbmon", &st) != 0 && geteuid() == 0) {
        int r = system("modprobe usbmon >/dev/null 2>&1");
        (void)r;
    }
}

/* the period sizes to try, from top down: the powers of two, and a USB packet's frames and two packets' (48 and 96
 * at 48 kHz: a USB interface's position moves a packet at a time, and a period of whole packets ends on one. The
 * MixPre-6 II ran 48 x 2 clean where 64 x 2 didn't). 32 only with risky runs allowed (below a packet: it never
 * started on a high-speed interface, and can freeze the Brick on a full-speed one) */
static int sizes(const PrEngine *e, int R, int top, int *F)
{
    /* (a packet's frames: 48 at 48 kHz. dx_packet_frames is the power of two above, the least a full-speed
     * interface is run at: there, 48 is a risky run, only when allowed) */
    /* (rounded up to a buffer the apps take: at 44.1 kHz a packet is 45 frames, and the apps take 48 and 96, not 45
     * and 90; 0.7.3) */
    int pk = uad_buffer_at_least((R + 999) / 1000), pk2 = uad_buffer_at_least((R + 999) / 1000 * 2), n = 0;
    const PrCard *c = e->ci < e->ncards ? e->cards + e->ci : NULL;
    int fs = c && c->full_speed;
    static const int P2[] = {512, 256, 128, 64};
    for (int i = 0; i < 4; i++) {
        if (P2[i] > top) continue;
        F[n++] = P2[i];
        if (i < 3 && pk2 < P2[i] && pk2 > P2[i + 1] && pk2 <= top) F[n++] = pk2;
    }
    if (pk < 64 && (!fs || e->o.risky)) F[n++] = pk;
    if (e->o.risky && pk > 32) F[n++] = 32;
    return n;
}

/* hw: unlinked, where it starts and the apps' way is another: the low-latency playback candidate on the newer
 * driver (writei, no plug layer), its sizes too */
static void hw_sizes(PrEngine *e, int w, int R, int s, int phase)
{
    if (w == DX_WAY_HW || !ways_started(e, e->drv_now, DX_WAY_HW)) return;
    int F[8], nf = sizes(e, R, 128, F);
    for (int i = 0; i < nf; i++)
        for (int p = 2; p <= 3; p++) add(e, DX_WAY_HW, R, F[i], p, s, phase);
}

/* the other driver's long run, clean and with less latency (half a ms or more) than the apps' driver's choice, or
 * clean where nothing on the apps' driver was: the choice instead */
static void other_choice(PrEngine *e)
{
    PrCard *c = card(e);
    if (!c || e->o.firmware) return;
    int best = -1;
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        if (r->phase != S_CONFIRM || r->driver == e->drv_app || strcmp(r->card, c->id) || !pr_clean(r)) continue;
        if (best < 0 || pr_score(r) < pr_score(e->runs + best)) best = i;
    }
    if (best < 0) return;
    if (e->choice >= 0 && pr_score(e->runs + best) + 0.5 >= pr_score(e->runs + e->choice)) return;
    const PrRun *b = e->runs + best;
    int sf;
    pick(e, b->driver, b->way, b->rate, &sf);
    e->choice = best, e->safer = sf, e->drv_switch = 1;
}

/* ---------------------------------------------------------------- planning: each stage's runs */
static void plan(PrEngine *e)
{
    PrCard *c = card(e);
    const int s = secs(e);
    for (;;) {
        if (e->stopping && e->stage < S_REPORT) e->stage = S_REPORT;
        if (e->hung && e->stage < S_REPORT) e->stage = S_REPORT;
        int st = e->stage++;
        c = card(e);
        const int R = e->base_rate;
        snprintf(e->phase, sizeof e->phase, "%s: %s", c ? c->id : "", phase_name(e, st));
        switch (st) {
        case S_INIT: {
            e->base_rate = c->rate_ok[1] || c->num < 0 ? 48000 : c->rate_ok[0] ? 44100 : 48000;
            e->drv_app = e->drv_now = c->driver < 0 ? 0 : c->driver;
            e->loop = 0, e->loop_thr = 0.02f, e->loop_ms = 0, e->confirms = 0, e->choice = e->safer = -1;
            e->first = e->nruns, e->long_hw = 0, e->drv_switch = 0;
            pr_free(&e->notes);
            if (e->o.firmware) fw_prep();
            if (!c->has_play || !c->has_cap) { /* (a MIDI-only interface, or one way only): no duplex to run */
                if (c->busy[0][0] || c->busy[1][0]) {
                    for (int dir = 0; dir < 2; dir++)
                        if (c->busy[dir][0])
                            pr_printf(&e->notes, "NOTHING RUN: %s's %s is in use by %s, so it can't be tested.\n", c->id, dir ? "input" : "output", c->busy[dir]);
                    if (strstr(c->busy[0], "pipewire") || strstr(c->busy[1], "pipewire") || strstr(c->busy[0], "wireplumber") ||
                        strstr(c->busy[1], "wireplumber"))
                        pr_printf(&e->notes, "PipeWire (the system's sound) has it and couldn't be asked to let go (the report says why).\n");
                    else
                        pr_printf(&e->notes, "Quit that program (or unplug it and plug it in again) and run again.\n");
                } else
                    pr_printf(&e->notes, "%s has %s: what it is, no runs.\n", c->id,
                              c->has_play ? "output only" : c->has_cap ? "input only" : "no audio (MIDI only?)");
                e->stage = S_REPORT;
                continue;
            }
            if (c->num >= 0) {
                char note[200];
                rts_usb_awake_kept(c->num, tune_remember);
                rts_irq_restore(&e->irq);
                if (rts_irq_steer(c->num, 2, &e->irq, note, sizeof note) > 0)
                    for (int i = 0; i < e->irq.n; i++) {
                        char p[64];
                        snprintf(p, sizeof p, "/proc/irq/%d/smp_affinity_list", e->irq.e[i].irq);
                        tune_remember(p, e->irq.e[i].was);
                    }
            }
            continue;
        }
        case S_CABLE:
            if (e->o.quiet || !c->has_cap || !c->has_play) continue;
            if (add(e, DX_WAY_PLUG_LINKED, R, 256, 3, 4, S_CABLE)) return;
            continue;
        case S_WAYS: {
            /* what the cable check found */
            for (int i = 0; i < e->nruns; i++) {
                PrRun *r = e->runs + i;
                if (r->phase != S_CABLE || strcmp(r->card, c->id) || r->state != PR_DONE) continue;
                if (r->sent >= 3 && r->found * 3 >= r->sent * 2 && r->lat_max - r->lat_min < 3.0) {
                    e->loop = 1, e->loop_ms = r->lat_med;
                    float thr = r->peak * 0.3f;
                    e->loop_thr = thr > 0.02f ? thr : 0.02f;
                }
            }
            if (e->o.bbtune) { /* the bluebox tuning test: its own list, on this driver only */
                e->stage = S_CONFIRM;
                if (!strcmp(c->key, "368e:0018") || !strcmp(c->id, "pcm:null")) {
                    if (tune_runs(e)) return;
                } else pr_printf(&e->notes, "The bluebox tuning test is for a 1010music bluebox (368e:0018): %s is %s. Nothing run.\n", c->id, *c->key ? c->key : "not USB");
                continue;
            }
            if (e->o.firmware) { /* the firmware test: its own list, then the other driver's */
                e->stage = S_DRV_TO;
                if (fw_runs(e, S_WAYS)) return;
                continue;
            }
            int n0 = e->nruns;
            add(e, DX_WAY_PLUG_LINKED, R, 128, 2, s, S_WAYS);
            add(e, DX_WAY_PLUG, R, 128, 2, s, S_WAYS);
            add(e, DX_WAY_HW, R, 128, 2, s, S_WAYS);
            add(e, DX_WAY_HW_LINKED, R, 128, 2, s, S_WAYS);
            if (e->nruns > n0) return;
            continue;
        }
        case S_DIAG: {
            int n0 = e->nruns;
            diag(e, S_WAYS, S_DIAG);
            e->app_way[e->drv_now] = app_way(e, e->drv_now);
            if (e->nruns > n0) return;
            continue;
        }
        case S_SIZES: {
            int w = e->app_way[e->drv_now] = app_way(e, e->drv_now);
            if (!w) continue; /* no way starts: the apps use two streams; nothing more to try */
            int F[8], nf = sizes(e, R, e->o.quick ? 256 : 512, F);
            int n0 = e->nruns;
            for (int i = 0; i < nf; i++)
                for (int p = 2; p <= 3; p++) add(e, w, R, F[i], p, s, S_SIZES);
            hw_sizes(e, w, R, s, S_SIZES);
            if (e->nruns > n0) return;
            continue;
        }
        case S_RATES: {
            int w = e->app_way[e->drv_now];
            if (!w || c->num < 0) continue;
            int n0 = e->nruns;
            static const int RR[] = {44100, 96000};
            for (int i = 0; i < 2; i++) {
                int ok = RR[i] == 44100 ? 1 : c->rate_ok[3]; /* 44.1: run converted where the interface can't */
                if (RR[i] == R || !ok) continue;
                add(e, w, RR[i], 128, 2, s, S_RATES);
                if (!e->o.quick) add(e, w, RR[i], 64, 2, s, S_RATES);
            }
            if (e->nruns > n0) return;
            continue;
        }
        case S_DRV_TO: {
            if (!e->o.drivers || c->num < 0 || geteuid() != 0) { e->stage = S_CONFIRM; continue; }
            if (pr_froze_driver(e->unf, e->nunf, c->id, !e->drv_app)) {
                /* a run on it froze the Brick (or got stuck in the kernel) before: not even loaded this time */
                pr_printf(&e->notes, "The %s driver froze the Brick with %s last time: not tried this time (Y on the home screen, or --forget, to try it again).\n",
                          e->drv_app ? "built-in" : "newer", c->id);
                e->stage = S_CONFIRM;
                continue;
            }
            if (!kd_loaded() && (!find_ko(e) || kd_load(e->ko) != 0)) { e->stage = S_CONFIRM; continue; }
            if (!set_driver(e, !e->drv_app)) {
                pr_printf(&e->notes, "Couldn't move %s to the %s driver: compared on one driver only.\n", c->id, e->drv_app ? "built-in" : "newer");
                e->stage = S_CONFIRM;
            }
            continue;
        }
        case S_DRV_RUNS: {
            if (e->o.firmware) {
                if (fw_runs(e, S_DRV_RUNS) || diag(e, S_DRV_RUNS, S_DRV_RUNS)) { e->stage = S_DRV_RUNS; return; }
                continue;
            }
            int n0 = e->nruns;
            add(e, DX_WAY_PLUG_LINKED, R, 128, 2, s, S_DRV_RUNS);
            add(e, DX_WAY_PLUG, R, 128, 2, s, S_DRV_RUNS);
            add(e, DX_WAY_HW, R, 128, 2, s, S_DRV_RUNS);
            add(e, DX_WAY_HW_LINKED, R, 128, 2, s, S_DRV_RUNS);
            if (e->nruns > n0) { e->stage = S_DRV_RUNS; /* again: the sizes once the ways are known */ return; }
            if (diag(e, S_DRV_RUNS, S_DRV_RUNS)) { e->stage = S_DRV_RUNS; return; }
            int w = e->app_way[e->drv_now] = app_way(e, e->drv_now);
            if (w) {
                int F[8], nf = sizes(e, R, e->o.quick ? 128 : 256, F);
                for (int i = 0; i < nf; i++)
                    for (int p = 2; p <= 3; p++) add(e, w, R, F[i], p, s, S_DRV_RUNS);
            }
            hw_sizes(e, w, R, s, S_DRV_RUNS);
            if (e->nruns > n0) { e->stage = S_DRV_RUNS; return; }
            /* the other driver's best, the way the apps would run it there (driver= in their audio.txt), as long as
             * the confirmation: a choice too, if it beats the apps' driver (S_REPORT) */
            if (!e->long_hw) {
                e->long_hw = 1;
                int b = pick(e, e->drv_now, e->app_way[e->drv_now], R, NULL);
                if (b >= 0) {
                    PrRun want = e->runs[b];
                    if (add(e, want.way, want.rate, want.frames, want.periods, e->o.secs > 0 ? e->o.secs * 3 : e->o.quick ? 30 : 90, S_CONFIRM)) {
                        e->stage = S_DRV_RUNS;
                        return;
                    }
                }
            }
            continue;
        }
        case S_DRV_BACK:
            if (!set_driver(e, e->drv_app)) pr_printf(&e->notes, "Couldn't move %s back to its driver: restart the Brick before using it.\n", c->id);
            continue;
        case S_CONFIRM: {
            if (e->hung) continue;
            if (e->o.firmware || e->o.bbtune) { /* its runs are long already: the best clean one of them, either driver */
                int sf;
                e->choice = pick(e, -1, 0, R, &sf), e->safer = sf;
                if (e->choice >= 0) e->drv_switch = e->runs[e->choice].driver != e->drv_app;
                continue;
            }
            if (e->drv_now != e->drv_app) set_driver(e, e->drv_app);
            int w = e->app_way[e->drv_app];
            int sf, b;
            pick(e, e->drv_app, w, R, &sf);
            /* the last confirmation: passed (that's the choice), or failed (that one rejected: try the next) */
            for (int i = e->nruns - 1; i >= 0; i--) {
                PrRun *r = e->runs + i;
                if (r->phase != S_CONFIRM || strcmp(r->card, c->id) || r->driver != e->drv_app) continue; /* (the other driver's long run: not a choice) */
                if (pr_clean(r)) e->choice = i, e->safer = sf;
                else
                    for (int j = 0; j < e->nruns; j++)
                        if (e->runs[j].phase != S_CONFIRM && !strcmp(e->runs[j].card, c->id) && e->runs[j].driver == r->driver &&
                            e->runs[j].way == r->way && e->runs[j].frames == r->frames && e->runs[j].periods == r->periods && e->runs[j].rate == r->rate)
                            e->runs[j].rejected = 1;
                break;
            }
            if (e->choice >= 0 || e->confirms >= 3 || e->stopping) continue;
            b = pick(e, e->drv_app, w, R, &sf);
            if (b < 0) continue;
            PrRun want = e->runs[b];
            e->confirms++;
            e->stage = S_CONFIRM; /* back here once it has run */
            if (add(e, want.way, want.rate, want.frames, want.periods, e->o.secs > 0 ? e->o.secs * 3 : e->o.quick ? 30 : 90, S_CONFIRM)) return;
            continue;
        }
        case S_REPORT:
            other_choice(e);
            /* (stuck: a driver change would wait on the stuck device for ever: left as it is till a restart) */
            if (e->drv_now != e->drv_app && !e->hung) set_driver(e, e->drv_app);
            if (e->hung)
                pr_printf(&e->notes, "A run got stuck in the kernel: nothing more was run. Restart the Brick before using %s%s.\n", c->id,
                          e->drv_now != e->drv_app ? " (it's still on the other driver)" : "");
            write_report(e);
            continue;
        case S_RISKY: {
            if (!e->o.risky || e->hung || e->stopping) continue;
            int n0 = e->nruns;
            for (int i = 0; i < n0; i++) {
                PrRun *r = e->runs + i;
                if (r->state == PR_SKIPPED && r->risky && !strcmp(r->card, c->id) && r->driver == e->drv_now) {
                    PrRun *a = add(e, r->way, r->rate, r->frames, r->periods, r->secs, S_RISKY);
                    (void)a;
                }
            }
            /* (add() sees them run already, by key, unless they were skipped: let them through) */
            if (e->nruns > n0) return;
            continue;
        }
        case S_CARD_DONE:
            if (e->o.risky) write_report(e); /* (again, with the risky runs) */
            if (e->ci + 1 < e->ncards && !e->stopping && !e->hung) {
                e->ci++, e->stage = S_INIT;
                continue;
            }
            e->stage = S_ALL_DONE;
            return;
        default:
            e->stage = S_ALL_DONE;
            return;
        }
    }
}

/* ---------------------------------------------------------------- the report */
static void run_line(PrBuf *b, const PrRun *r)
{
    pr_printf(b, "%-9s %-13s %6d %4dx%d  ", r->driver ? "newer" : "built-in", dx_way_name(r->way), r->rate, r->frames, r->periods);
    if (r->state != PR_DONE) { pr_printf(b, "%s%s%s\n", pr_state_name(r->state), *r->err ? ": " : "", r->err); return; }
    pr_printf(b, "%5.0f ms open  xruns %-3u late %-4u gap %5.1f ms  ", r->open_ms, r->xruns, r->late, r->gap_max_ms);
    if (r->loop && r->found) pr_printf(b, "round trip %5.1f ms (%.1f-%.1f, %d/%d)", r->lat_med, r->lat_min, r->lat_max, r->found, r->sent);
    else if (r->loop) pr_printf(b, "round trip: no click back (%d sent)", r->sent);
    else pr_printf(b, "held ~%5.1f ms", r->est_ms);
    pr_printf(b, "  %s%s%s%s", r->got_frames && r->got_frames != r->frames ? "(ran at other frames) " : "", r->lowlat == 1 ? "low-latency ON " : "",
              r->rejected ? "(failed when run long) " : "", pr_clean(r) ? "clean" : "NOT clean");
    if (r->xruns_start) pr_printf(b, " (%u xrun%s at the start: not counted)", r->xruns_start, r->xruns_start == 1 ? "" : "s");
    pr_printf(b, "\n");
}

/* the interface's own side of a run, for the report: its feedback, its clock, its stalls, its packets */
static void run_firmware(PrBuf *b, const PrRun *r)
{
    if (r->fb_n)
        pr_printf(b, "   its rate, by the feedback the driver follows: %.2f Hz (%.2f to %.2f, sd %.3f Hz, %d samples%s%s)\n", r->fb_mean, r->fb_min, r->fb_max,
                  r->fb_sd, r->fb_n, *r->fb_fmt ? ", format " : "", r->fb_fmt);
    if (r->ppm_secs > 0)
        pr_printf(b, "   its clock against the Brick's: %+.0f ppm (frames over %.0f s%s)\n", r->ppm, r->ppm_secs, r->xruns ? "; with xruns: rough" : "");
    if (r->nev_all) {
        pr_printf(b, "   dropouts and stalls (%u):", r->nev_all);
        for (int i = 0; i < r->nev && i < PR_EVENTS; i++)
            if (r->ev_kind[i] == 'g') pr_printf(b, " %.2fs gap %.0fms;", r->ev_t[i], r->ev_ms[i]);
            else pr_printf(b, " %.1fs xrun;", r->ev_t[i]);
        double per, gap;
        if (pr_events_period(r, &per, &gap)) pr_printf(b, " REGULAR: every %.2f s", per);
        pr_printf(b, "\n");
    }
    if (r->deep && r->state == PR_DONE) {
        const PrUsbmon *m = &r->mon;
        if (m->ok) {
            static const char *K[] = {"playback", "capture", "feedback"};
            pr_printf(b, "   USB packets (usbmon, 1.5 s):\n");
            for (int k = 0; k < 3; k++) {
                if (!m->urbs[k]) continue;
                pr_printf(b, "     %s, endpoint %d: %u URBs, %u packets, %d to %d bytes", K[k], m->ep[k], m->urbs[k], m->pkts[k], m->len_min[k], m->len_max[k]);
                if (k < 2) pr_printf(b, " (shown: %u below nominal, %u at, %u above)", m->len_n[k][0], m->len_n[k][1], m->len_n[k][2]);
                pr_printf(b, ", %u errors\n", m->errs[k]);
            }
            if (m->fb_n) pr_printf(b, "     feedback values: %.5f to %.5f frames a packet (%u read)\n", m->fb_min, m->fb_max, m->fb_n);
        } else pr_printf(b, "   USB packets: %s\n", *m->why ? m->why : "not read");
        if (*r->sched) pr_printf(b, "   the host controller's schedule, mid-run:\n%s", r->sched);
    }
    if (r->midi) {
        pr_printf(b, "   MIDI clock beside it:");
        if (*r->midi_err) pr_printf(b, " %s", r->midi_err);
        if (r->midi & 1)
            pr_printf(b, " in %u clocks (%u bytes)%s", r->midi_in_clocks, r->midi_in_bytes, r->midi_in_clocks ? "" : ": none came (is it sending clock?)");
        if ((r->midi & 1) && r->midi_in_bpm > 0) pr_printf(b, ", %.2f BPM, longest gap %.1f ms", r->midi_in_bpm, r->midi_in_gap_max);
        if (r->midi & 2) pr_printf(b, "%s out %u clocks at 120 BPM, %u sent late", r->midi & 1 ? ";" : "", r->midi_out_clocks, r->midi_out_late);
        pr_printf(b, "\n");
    }
    if (r->hb_on) {
        static const char *C[] = {"the audio's core", "the USB interrupt's core"};
        for (int k = 0; k < 2; k++) {
            pr_printf(b, "   a 1 ms wake on %s (%d): at most %.1f ms late, %d over 10 ms", C[k], r->hb_core[k], r->hb_max[k], r->hb_n[k]);
            for (int i = 0; i < r->hb_n[k] && i < 16; i++) pr_printf(b, "%s%.2fs %.0fms", i ? ", " : ": ", r->hb_t[k][i], r->hb_ms[k][i]);
            pr_printf(b, "\n");
        }
        if (r->nev_all)
            pr_printf(b, "   (the wakes on time through the audio's gaps: the cores were free, the USB transfers came back late; late with them: a core was held)\n");
        if (r->irq_ncpu) {
            pr_printf(b, "   the USB controller's interrupts in the run, by core:");
            for (int i = 0; i < r->irq_ncpu; i++) pr_printf(b, " %d: %u", i, r->irq_n[i]);
            pr_printf(b, "\n");
        }
        if (*r->stall_trace) pr_printf(b, "   the USB transfers around each gap (usbmon, %d gaps): %s\n", r->stall_dumps, r->stall_trace);
        else if (*r->stall_why) pr_printf(b, "   the USB transfers around each gap: none written (%s)\n", r->stall_why);
    }
    if (r->urb_neps) {
        pr_printf(b, "   the driver's transfers (its own record, %u events%s): the longest wait for one to come back:", r->urb_n,
                  r->urb_lost ? ", some lost" : "");
        for (int k = 0; k < r->urb_neps; k++)
            pr_printf(b, "%s 0x%02x %s %.1f ms at %.2f s (%u back%s)", k ? ";" : "", r->urb_ep[k].ep, r->urb_ep[k].ep & 0x80 ? "in" : "out",
                      r->urb_ep[k].wait_max_ms, r->urb_ep[k].wait_at, r->urb_ep[k].back,
                      r->urb_ep[k].fails || r->urb_ep[k].bad ? ", with errors" : "");
        pr_printf(b, "\n");
        for (int g = 0; g < r->urb_ngaps; g++) pr_printf(b, "     %s\n", r->urb_gap[g]);
        if (*r->urb_file) pr_printf(b, "     every transfer around each gap: %s\n", r->urb_file);
    } else if (*r->urb_why)
        pr_printf(b, "   the driver's transfers: no record (%s)\n", r->urb_why);
    pr_bbm_text(b, &r->bbm);
}

static int cmp_int_e(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* the bluebox tuning test's finding: what each part measured, and what each firmware setting it bears on could be.
 * Its runs, one a line, in <card>-tunesum-<date>.csv */
static void tune_summary(PrEngine *e, PrBuf *s, const char *rd, const char *card, const char *day)
{
    const PrRun *hold = NULL;
    int nread = 0;
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        if (!r->tune_part || strcmp(r->card, card)) continue;
        if (r->bbm.state == 1) nread++;
        if (r->tune_part == 2 && r->state == PR_DONE) hold = r;
    }
    pr_printf(s, "\nThe bluebox tuning test%s%s%s:\n", *e->label ? " of \"" : "", e->label, *e->label ? "\"" : "");
    if (!nread) {
        const char *why = "";
        for (int i = e->first; i < e->nruns && !*why; i++)
            if (e->runs[i].tune_part && *e->runs[i].bbm.why) why = e->runs[i].bbm.why;
        pr_printf(s, "Its counters weren't read (%s): the tuning test needs the bluebox's metrics add-on.\n", *why ? why : "no run read them");
        return;
    }
    /* where it holds the ring: the long hold's, else the starts' median */
    int H = hold && hold->bbm.tune.hold >= 0 ? hold->bbm.tune.hold : -1;
    int hs[16], nh = 0;
    /* 1. the starts */
    int ns = 0, never = 0, dev = 0, over = 0, set[16], nset = 0, fmid[16], nf = 0;
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        const PrTune *t = &r->bbm.tune;
        if (r->tune_part != 1 || r->state != PR_DONE || strcmp(r->card, card) || t->hold < 0 || !pr_clean(r)) continue;
        ns++;
        if (nh < 16) hs[nh++] = t->hold;
        if (nf < 16) fmid[nf++] = (t->first_lo + t->first_hi) / 2;
        if (t->settle_win < 0) never++;
        else if (nset < 16) set[nset++] = t->settle_win;
        if (abs(t->start_dev) > abs(dev)) dev = t->start_dev;
        if (t->overshoot > over) over = t->overshoot;
    }
    if (H < 0 && nh) {
        qsort(hs, (size_t)nh, sizeof *hs, cmp_int_e);
        H = hs[nh / 2];
    }
    /* a ring that reads within a packet of its size (384 frames) all through, the feedback at its floor: not a full
     * ring but the read pointer ahead of the write pointer (the engine taking more than USB brings: the ring read
     * twice a block, say). Nothing below means anything then (routing 0.4.2 with USB In on: 383 throughout) */
    double fbmin = 0;
    for (int i = e->first; i < e->nruns; i++)
        if (e->runs[i].tune_part && e->runs[i].bbm.state == 1 && (fbmin <= 0 || e->runs[i].bbm.fb_lo < fbmin)) fbmin = e->runs[i].bbm.fb_lo;
    if (H >= 384 - 48) {
        pr_printf(s, "FAULT: the playback ring reads %d of 384 frames where it's held%s. That isn't a full ring: its read pointer is ahead of its "
                     "write pointer (the engine taking more than USB brings, e.g. the ring read twice a block), so it plays old data, and its loop "
                     "pins the feedback low. A firmware fault: no tuning advice until it's fixed.\n",
                  H, fbmin > 0 && fbmin < 47950 ? " and its feedback sits at its floor" : "");
        H = -1;
    }
    if (H >= 0) pr_printf(s, "HELD: its loop holds the playback ring at %d frames (%.1f ms).\n", H, H / 48.0);
    if (ns && H >= 0) {
        qsort(fmid, (size_t)nf, sizeof *fmid, cmp_int_e);
        int fm = fmid[nf / 2];
        pr_printf(s, "STARTS (%d): the first window's middle at %d frames (median)", ns, fm);
        if (nset) {
            qsort(set, (size_t)nset, sizeof *set, cmp_int_e);
            pr_printf(s, "; settled in %.1f s (median; worst %.1f s)", set[nset / 2] * PR_TUNE_WIN_S, set[nset - 1] * PR_TUNE_WIN_S);
        }
        if (never) pr_printf(s, "; %d never settled", never);
        pr_printf(s, "; furthest off %+d frames, overshoot %d at most.\n", dev, over);
        if (H >= 0 && abs(fm - H) > PR_TUNE_TOL)
            pr_printf(s, "  PREFILL: a stream starts %d frames %s where the ring is held: a prefill of %d frames would start it there, without the swing.\n",
                      abs(fm - H), fm < H ? "below" : "above", H);
        else if (H >= 0) pr_printf(s, "  PREFILL: right: a stream starts where the ring is held (within %d frames).\n", PR_TUNE_TOL);
        int med = nset ? set[nset / 2] : -1;
        if (over > 2 * PR_TUNE_TOL || never * 2 > ns)
            pr_printf(s, "  GAIN: the loop overshoots (%d frames) or doesn't settle: a lower gain (err/4) would calm it.\n", over);
        else if (med > 6 && over <= PR_TUNE_TOL)
            pr_printf(s, "  GAIN: slow (%.1f s) but no overshoot: a higher gain would settle it sooner.\n", med * PR_TUNE_WIN_S);
        else pr_printf(s, "  GAIN: settles without much overshoot: leave it.\n");
    }
    /* 2. the hold, and 3. the host's buffer sizes: how close to empty (and full) the ring ran */
    int lo = -1, lo_f = 0, lo_p = 0, spread = 0, hi = -1, pinned = 0, ilo = 0, ihi = 0, iset = 0;
    unsigned silent = 0, drops = 0, missed = 0, unclean = 0;
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        const PrTune *t = &r->bbm.tune;
        if (!r->tune_part || r->state != PR_DONE || strcmp(r->card, card) || !t->nwin) continue;
        PrBbmSum b;
        if (pr_bbm_sum(&r->bbm, &b)) missed += b.out_missed;
        /* (a run the Brick couldn't keep up with, 64 x 2 say, empties the ring by itself: what it did to the ring is the
         * host's, not the firmware's setting. Left out of the headroom and the integrator, said below) */
        if (!pr_clean(r)) { unclean++; continue; }
        if (pr_bbm_sum(&r->bbm, &b)) silent += b.silent, drops += b.out_drops;
        pinned += t->integ_pinned;
        if (!iset || t->integ_lo < ilo) ilo = t->integ_lo;
        if (!iset || t->integ_hi > ihi) ihi = t->integ_hi;
        iset = 1;
        if (r->tune_part == 1 || t->steady_lo < 0) continue;
        if (lo < 0 || t->steady_lo < lo) lo = t->steady_lo, lo_f = r->frames, lo_p = r->periods;
        if (t->steady_hi > hi) hi = t->steady_hi;
        if (t->spread > spread) spread = t->spread;
    }
    if (lo >= 0 && H >= 0) {
        pr_printf(s, "HEADROOM: once settled the ring ran as low as %d frames (at %d x %d) and as high as %d; the widest 1.6 s window %d frames.\n", lo, lo_f,
                  lo_p, hi, spread);
        int room = lo - 48; /* (a packet's frames kept above empty) */
        if (silent)
            pr_printf(s, "  TARGET: it ran EMPTY (%u blocks played silent): raise where the ring is held%s.\n", silent,
                      H >= 0 ? " by a packet (48 frames) at least" : "");
        else if (room < 0)
            pr_printf(s, "  TARGET: under a packet from empty at its lowest: raise it by %d frames.\n", -room);
        else if (room >= 16 && H >= 0)
            pr_printf(s, "  TARGET: could come down by %d frames (%.1f ms off the playback side), from %d to %d, keeping a packet above empty at the lowest seen.\n",
                      room / 8 * 8, room / 8 * 8 / 48.0, H, H - room / 8 * 8);
        else pr_printf(s, "  TARGET: about right: a packet above empty at its lowest.\n");
        if (hi > 384 - 48) pr_printf(s, "  The ring came within a packet of full (384 frames): %u packets dropped.\n", drops);
    }
    if (unclean) pr_printf(s, "(%u run%s not clean on the Brick's side: left out of the headroom and the integrator; see the sizes below.)\n", unclean, unclean == 1 ? "" : "s");
    if (missed) pr_printf(s, "LOST: %u playback packets never arrived (the Brick or the USB, not the ring's level).\n", missed);
    if (iset)
        pr_printf(s, "INTEGRATOR: %d to %d%s.\n", ilo, ihi,
                  pinned ? "; AT ITS LIMIT (±40 from patch 1.1.4, ±300 official): the clocks differ more than it can follow: a wider limit, or a host-adaptive target"
                         : ", inside its limit");
    if (hold) {
        PrBbmSum b;
        const PrTune *t = &hold->bbm.tune;
        if (t->fb_hz > 0) pr_printf(s, "CLOCK: its feedback %.2f Hz: the bluebox's clock %+.0f ppm against USB's", t->fb_hz, t->ppm);
        if (t->fb_hz > 0 && hold->ppm_secs > 0) pr_printf(s, " (the Brick saw %+.0f ppm)", hold->ppm);
        if (t->fb_hz > 0) pr_printf(s, ".\n");
        if (pr_bbm_sum(&hold->bbm, &b)) {
            if (b.cap_min >= 0)
                pr_printf(s, "CAPTURE: its ring %d to %d frames over the hold, trimmed %u times, %u frames dropped (full)%s.\n", b.cap_min, b.cap_max, b.trims,
                          b.cap_drop_frames, b.trims ? ": the backlog grew past 96 frames, so the capture side runs fuller than its trim level" : "");
            if (b.mhz > 0) {
                double blk = 32e6 / 48000;
                pr_printf(s, "ENGINE: %.1f %% load on average; the busiest block %.0f us of %.0f (%.0f %% left at the worst)%s.\n", b.load_pct, b.busy_peak_us,
                          blk, 100.0 * (1 - b.busy_peak_us / blk), b.gap_peak_us > blk * 1.5 ? "; the engine itself STALLED (a gap between blocks over 1.5 blocks)" : "");
            }
        }
    }
    /* 3. by the host's buffer */
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        const PrTune *t = &r->bbm.tune;
        if (r->tune_part != 3 || strcmp(r->card, card)) continue;
        if (r->state != PR_DONE) { pr_printf(s, "  %d x %d: %s\n", r->frames, r->periods, pr_state_name(r->state)); continue; }
        pr_printf(s, "  %d x %d: ring %d to %d, widest window %d, xruns %u, %s\n", r->frames, r->periods, t->steady_lo, t->steady_hi, t->spread, r->xruns,
                  pr_clean(r) ? "clean" : "NOT clean");
    }
    /* the runs, one a line */
    char p[600];
    snprintf(p, sizeof p, "%s/%s-tunesum-%s.csv", rd, card, day);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "part,driver,way,frames,periods,secs,state,clean,xruns,windows,hold,first_lo,first_hi,settle_s,start_dev,overshoot,steady_lo,steady_hi,spread,"
               "crossings,integ_lo,integ_hi,integ_pinned,fb_hz,ppm,silent,out_drops,out_missed,cap_min,cap_max,trims,load_pct,busy_peak_us,gap_peak_us,midi,midi_in_clocks,midi_in_bpm,midi_out_clocks,firmware\n");
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        const PrTune *t = &r->bbm.tune;
        if (!r->tune_part || strcmp(r->card, card)) continue;
        PrBbmSum b;
        pr_bbm_sum(&r->bbm, &b);
        fprintf(f, "%s,%s,%s,%d,%d,%d,%s,%d,%u,%d,%d,%d,%d,%.1f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.3f,%.1f,%u,%u,%u,%d,%d,%u,%.1f,%.0f,%.0f,%d,%u,%.2f,%u,%s\n",
                r->tune_part == 1 ? "start" : r->tune_part == 2 ? "hold" : "size", r->driver ? "newer" : "built-in", dx_way_name(r->way), r->frames, r->periods,
                r->secs, pr_state_name(r->state), pr_clean(r), r->xruns, t->nwin, t->hold, t->first_lo, t->first_hi,
                t->settle_win >= 0 ? t->settle_win * PR_TUNE_WIN_S : -1.0, t->start_dev, t->overshoot, t->steady_lo, t->steady_hi, t->spread, t->crossings,
                t->integ_lo, t->integ_hi, t->integ_pinned, t->fb_hz, t->ppm, b.silent, b.out_drops, b.out_missed, b.cap_min, b.cap_max, b.trims, b.load_pct,
                b.busy_peak_us, b.gap_peak_us, r->midi, r->midi_in_clocks, r->midi_in_bpm, r->midi_out_clocks, *e->label ? e->label : "-");
    }
    fclose(f);
    pr_printf(s, "Its runs, one a line: %s\n", p);
}

/* the firmware test's own table beside the report, and the last one before it, compared */
static void fw_table(PrEngine *e, PrBuf *s, const char *rd, const char *card, const char *day)
{
    char path[700];
    snprintf(path, sizeof path, "%s/%s-fwsum-%s.csv", rd, card, day);
    /* the last firmware test before this one connected the same way: the newest <card>-fwsum-*.csv with runs of
     * <card>@<via> (a hub and a direct connection are different paths; a test before 0.7.2 has no @: not compared) */
    char prev[512] = "", pre[64], want_card[64];
    const PrCard *pc = NULL;
    for (int i = 0; i < e->ncards; i++)
        if (!strcmp(e->cards[i].id, card)) pc = e->cards + i;
    snprintf(pre, sizeof pre, "%s-fwsum-", card);
    snprintf(want_card, sizeof want_card, "\n%s%s%s|", card, pc && *pc->via ? "@" : "", pc ? pc->via : "");
    static char old[32768];
    old[0] = 0;
    char cand[16][256];
    int nc = 0;
    DIR *d = opendir(rd);
    struct dirent *de;
    while (d && (de = readdir(d))) {
        size_t l = strlen(de->d_name);
        if (strncmp(de->d_name, pre, strlen(pre)) || l < 4 || l >= 256 || strcmp(de->d_name + l - 4, ".csv")) continue;
        if (strcmp(de->d_name, strrchr(path, '/') + 1) >= 0) continue;
        /* (kept: the 16 newest, newest first) */
        int at = nc;
        while (at > 0 && strcmp(de->d_name, cand[at - 1]) > 0) at--;
        if (at >= 16) continue;
        if (nc < 16) nc++;
        memmove(cand[at + 1], cand[at], (size_t)(nc - 1 - at) * sizeof cand[0]);
        snprintf(cand[at], sizeof cand[at], "%s", de->d_name);
    }
    if (d) closedir(d);
    for (int i = 0; i < nc && !*prev; i++) {
        char pp[1000];
        snprintf(pp, sizeof pp, "%.400s/%.255s", rd, cand[i]);
        if (read_text(pp, old, sizeof old) > 0 && strstr(old, want_card)) snprintf(prev, sizeof prev, "%.255s", cand[i]);
        else old[0] = 0;
    }
    char oldlabel[96] = "";
    if (*old) {
        const char *l = strstr(old, "\n");
        if (l && sscanf(l + 1, "%*[^,],%95[^,]", oldlabel) != 1) oldlabel[0] = 0;
    }
    FILE *f = fopen(path, "w");
    if (f) fprintf(f, "key,firmware,state,xruns,gap_max_ms,lat_med,lat_min,lat_max,fb_mean,fb_sd,ppm,stalls,stall_every_s,usb_errors,bb_out_drops,bb_out_missed,bb_silent,bb_cap_drop_frames,bb_cap_missed,bb_fb_missed,bb_play_min,bb_load_pct,bb_busy_peak_us,bb_out_missed_alone\n");
    pr_printf(s, "\nThe firmware test%s%s%s:\n", *e->label ? " of \"" : "", e->label, *e->label ? "\"" : "");
    for (int i = e->first; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        if (r->phase != S_WAYS && r->phase != S_DRV_RUNS) continue;
        char key[160];
        pr_run_key(r, key, sizeof key);
        double per = 0, gap = 0;
        pr_events_period(r, &per, &gap);
        unsigned ue = r->mon.errs[0] + r->mon.errs[1] + r->mon.errs[2];
        PrBbmSum bs;
        int bb = pr_bbm_sum(&r->bbm, &bs);
        if (f) {
            fprintf(f, "%s%s,%s,%s,%u,%.2f,%.2f,%.2f,%.2f,%.3f,%.4f,%.1f,%u,%.2f,%u", key, r->debug ? " debug" : "", *e->label ? e->label : "-", pr_state_name(r->state),
                    r->xruns, r->gap_max_ms, r->lat_med, r->lat_min, r->lat_max, r->fb_mean, r->fb_sd, r->ppm, r->nev_all, per, ue);
            if (bb) fprintf(f, ",%u,%u,%u,%u,%u,%u,%d,%.2f,%.0f,%ld\n", bs.out_drops, bs.out_missed, bs.silent, bs.cap_drop_frames, bs.cap_missed, bs.fb_missed, bs.play_min, bs.load_pct, bs.busy_peak_us, r->bbm.skips_alone);
            else fprintf(f, ",,,,,,,,,,\n");
        }
        pr_printf(s, "  %-8s %-12s %3dx%d: ", r->driver ? "newer" : "built-in", dx_way_name(r->way), r->frames, r->periods);
        if (r->state != PR_DONE) pr_printf(s, "%s", pr_state_name(r->state));
        else {
            pr_printf(s, "%s, %u xruns, gap %.1f ms", pr_clean(r) ? "clean" : "NOT clean", r->xruns, r->gap_max_ms);
            if (r->loop && r->found) pr_printf(s, ", %.1f ms (%.1f-%.1f)", r->lat_med, r->lat_min, r->lat_max);
            if (r->fb_n) pr_printf(s, ", feedback sd %.3f Hz", r->fb_sd);
            if (r->ppm_secs > 0) pr_printf(s, ", clock %+.0f ppm", r->ppm);
            if (r->nev_all) pr_printf(s, ", %u stalls%s", r->nev_all, per > 0 ? " (regular)" : "");
            if (ue) pr_printf(s, ", %u USB errors", ue);
            if (bb) {
                unsigned lost = bs.out_drops + bs.out_missed + bs.silent + bs.cap_drop_frames + bs.cap_missed + bs.fb_missed;
                if (!lost) pr_printf(s, ", bluebox nothing lost");
                else {
                    pr_printf(s, ", bluebox: %u packets the Brick didn't send, %u blocks silent", bs.out_missed, bs.silent);
                    if (r->bbm.skips_alone > 0) pr_printf(s, " (%ld clicks away from any dropout)", r->bbm.skips_alone);
                    if (bs.out_drops + bs.cap_drop_frames + bs.cap_missed + bs.fb_missed)
                        pr_printf(s, "; out %u dropped (ring full), in %u frames dropped %u not collected, feedback %u not collected", bs.out_drops,
                                  bs.cap_drop_frames, bs.cap_missed, bs.fb_missed);
                }
                pr_printf(s, ", load %.0f %%", bs.load_pct);
            }
        }
        /* against the last test */
        const char *o = NULL;
        if (*old) {
            char want[200];
            snprintf(want, sizeof want, "\n%s%s,", key, r->debug ? " debug" : "");
            o = strstr(old, want);
        }
        if (o) {
            char ost[32];
            unsigned ox = 0, ost_n = 0;
            double og = 0, olat = 0, olmn = 0, olmx = 0, ofb = 0, osd = 0, oppm = 0, oper = 0;
            const char *v = strchr(o + 1, ',');
            v = v ? strchr(v + 1, ',') : NULL;
            if (v && sscanf(v + 1, "%31[^,],%u,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%u,%lf", ost, &ox, &og, &olat, &olmn, &olmx, &ofb, &osd, &oppm, &ost_n, &oper) >= 4) {
                pr_printf(s, "\n      before: %s, %u xruns, gap %.1f ms", ost, ox, og);
                if (olat > 0) pr_printf(s, ", %.1f ms", olat);
                if (osd > 0) pr_printf(s, ", feedback sd %.3f Hz", osd);
                if (oppm != 0) pr_printf(s, ", clock %+.0f ppm", oppm);
                if (ost_n) pr_printf(s, ", %u stalls", ost_n);
                if (r->state == PR_DONE && olat > 0 && r->lat_med > 0) pr_printf(s, "  [%+.1f ms]", r->lat_med - olat);
            }
        }
        pr_printf(s, "\n");
    }
    if (f) fclose(f);
    if (*prev) pr_printf(s, "Compared with %s%s%s%s.\n", prev, *oldlabel && strcmp(oldlabel, "-") ? " (firmware \"" : "", strcmp(oldlabel, "-") ? oldlabel : "",
                         *oldlabel && strcmp(oldlabel, "-") ? "\")" : "");
    else pr_printf(s, "No firmware test before this one, connected this way (%s), to compare with: this one is the baseline.\n", pc && *pc->via ? pc->via : "?");
    if (!*e->label) pr_printf(s, "(Name the firmware in firmware.txt beside the app, so the next test can say which it was.)\n");
}

static void write_report(PrEngine *e)
{
    PrCard *c = card(e);
    if (!c) return;
    PrBuf b = {0};
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char stamp[32];
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);
    pr_printf(&b, "brickio probe %s, %s\n%s%s mode%s%s\n", PR_VERSION, stamp, e->o.firmware ? "firmware test, " : e->o.bbtune ? "bluebox tuning test, " : "", e->o.quick ? "quick" : "full",
              e->o.risky ? ", risky runs allowed" : "", e->o.quiet ? ", silent (no clicks)" : "");
    if (e->o.midi_urbs > 0) {
        char v[16] = "";
        if (read_line("/sys/module/snd_usb_audio_bk/parameters/midi_in_urbs", v, sizeof v) != 0 || !*v) snprintf(v, sizeof v, "not loaded yet");
        pr_printf(&b, "the newer driver's MIDI input transfers: %s asked (%d), %s now (midi_in_urbs; the built-in driver keeps 7)\n", e->o.midi_urbs == 7 ? "as it is" : "fewer", e->o.midi_urbs, v);
    }
    if (e->o.lowlat_off) pr_printf(&b, "the newer driver without low-latency playback (its lowlatency off for this probe)\n");
    if (e->o.midi)
        pr_printf(&b, "MIDI clock during each run: %s\n", e->o.midi == 1 ? "read from the interface" : e->o.midi == 2 ? "sent to the interface (120 BPM)" : "both ways (read, and sent at 120 BPM)");
    if (*e->label) pr_printf(&b, "firmware: %s\n", e->label);
    pr_printf(&b, "\n");
    char rd[400], day[32];
    snprintf(rd, sizeof rd, "%s/reports", e->dir);
    mkdir(rd, 0755);
    strftime(day, sizeof day, "%Y%m%d-%H%M%S", &tm);
    /* the finding first */
    pr_free(&e->summary);
    PrBuf *s = &e->summary;
    pr_printf(s, "%s (%s)\n", c->name, c->id);
    if (*c->path) pr_printf(s, "%s\n", c->path);
    if (c->full_speed) pr_printf(s, "Full-speed USB (1.1): the smallest safe buffer is %d frames at %d Hz.\n", dx_packet_frames((unsigned)e->base_rate), e->base_rate);
    if (c->sum.out_implicit) pr_printf(s, "Its output is clocked by its input (implicit feedback).\n");
    if (e->notes.s) pr_printf(s, "%s", e->notes.s);
    int w = e->app_way[e->drv_app];
    if (e->o.firmware || e->o.bbtune) w = -1; /* (no search for the apps' way in the firmware or tuning test) */
    int other_ran = 0; /* (the other driver ran it: this one is what's in the way, not the interface) */
    for (int i = e->first; i < e->nruns; i++)
        other_ran |= !strcmp(e->runs[i].card, c->id) && e->runs[i].driver != e->drv_app && e->runs[i].state == PR_DONE;
    if (!w && c->has_play && other_ran) pr_printf(s, "It didn't start on the %s driver, the one it's on; it ran on the %s one.\n", e->drv_app ? "newer" : "built-in", e->drv_app ? "built-in" : "newer");
    else if (!w && c->has_play) pr_printf(s, "No way of running it as one duplex stream started: the apps use two streams (a cushion more).\n");
    else if (w > 0) pr_printf(s, "The apps run it as %s on the %s driver.\n", dx_way_name(w), e->drv_app ? "newer" : "built-in");
    /* hw: (linked or not) that never started on the newer driver: a failure at one size (32 x 3 below what the
     * interface takes, on either driver) isn't "won't start" */
    for (int wi = 0; wi < 2; wi++) {
        int way = wi ? DX_WAY_HW : DX_WAY_HW_LINKED, failed = 0, started = 0, other = 0;
        char err[240] = "";
        int said = 0; /* lines from the kernel in any of those runs */
        for (int i = e->first; i < e->nruns; i++) {
            const PrRun *r = e->runs + i;
            if (strcmp(r->card, c->id) || r->driver != 1) continue;
            if (r->way == way && r->state == PR_DONE) started = 1;
            if (r->way == way && r->state == PR_FAILED) said += r->kmsg_lines;
            if (r->way == way && r->state == PR_FAILED && !*err) failed = 1, snprintf(err, sizeof err, "%s", r->err);
            if (r->way == (wi ? DX_WAY_HW_LINKED : DX_WAY_HW) && r->state == PR_DONE) other = 1;
        }
        if (failed && !started)
            pr_printf(s, "%s won't start on the newer driver (%s)%s. %s\n", dx_way_name(way), err,
                      other ? (wi ? "; hw: linked runs" : "; hw: unlinked runs") : "",
                      said ? "The kernel's messages are in the report." : "The kernel said nothing (a refusal of the driver's own, not the interface's).");
    }
    if (e->loop) pr_printf(s, "A cable loop was found: latencies are measured.\n");
    else if (!e->o.quiet && c->has_cap) pr_printf(s, "No cable loop found: latencies are estimates. A cable from output 1 to input 1 measures them.\n");
    if (e->choice >= 0) {
        const PrRun *r = e->runs + e->choice, *sf = e->safer >= 0 ? e->runs + e->safer : r;
        pr_printf(s, "BEST: %d frames, %d periods (%s), %s: %.1f ms round trip%s, clean over %d s.", pr_frames(r), r->periods, dx_way_name(r->way),
                  r->driver ? "newer driver" : "built-in driver", pr_score(r), r->loop && r->found ? "" : " (estimated)", r->secs);
        if (pr_frames(r) != r->frames) pr_printf(s, " (%d asked: the interface gave %d)", r->frames, pr_frames(r));
        if (pr_app_frames(r) != pr_frames(r)) pr_printf(s, " A writes %d: the apps don't take %d.", pr_app_frames(r), pr_frames(r));
        pr_printf(s, "\n");
        if (sf != r) pr_printf(s, "SAFER: %d frames, %d periods: %.1f ms.\n", pr_frames(sf), sf->periods, pr_score(sf));
        if (e->drv_switch && !e->o.firmware) {
            int sf2, a = pick(e, e->drv_app, e->app_way[e->drv_app], e->base_rate, &sf2);
            pr_printf(s, "That's on the %s driver, not the one it's on: it ran clean as long", r->driver ? "newer" : "built-in");
            if (a >= 0) pr_printf(s, ", with %.1f ms less than the %s driver's best (%.1f ms)", pr_score(e->runs + a) - pr_score(r), e->drv_app ? "newer" : "built-in",
                                  pr_score(e->runs + a));
            pr_printf(s, ". A sets driver@%s=%s for it in the apps.\n", *c->key ? c->key : c->id, r->driver ? "new" : "builtin");
        }
    } else if (w > 0) pr_printf(s, "No setting ran clean long enough to recommend.\n");
    /* the other driver */
    for (int d = 0; d < 2 && !e->o.firmware; d++) {
        if (e->choice >= 0 ? d == e->runs[e->choice].driver : d == e->drv_app) continue;
        int sf2, bo = pick(e, d, 0, e->base_rate, &sf2);
        if (bo >= 0 && e->choice >= 0) {
            double a = pr_score(e->runs + e->choice), o2 = pr_score(e->runs + bo);
            pr_printf(s, "The %s driver: best %d x %d (%s), %.1f ms%s.\n", d ? "newer" : "built-in", pr_frames(e->runs + bo), e->runs[bo].periods,
                      dx_way_name(e->runs[bo].way), o2, o2 + 0.5 < a ? ": LOWER, but it didn't run clean long (or wasn't run long): not the choice" : "");
        }
    }
    /* the delay that isn't the host's buffers: the drivers' USB queues, the interface's own buffering and converters */
    for (int d = 0; d < 2; d++) {
        double md, mn, mx;
        int k = pr_fixed_delay(e->runs + e->first, e->nruns - e->first, d, &md, &mn, &mx);
        if (k) pr_printf(s, "Fixed delay on the %s driver (round trip less the host's buffers): %.1f ms (%.1f to %.1f, %d runs).\n", d ? "newer" : "built-in", md, mn, mx, k);
    }
    if (e->o.firmware) fw_table(e, s, rd, c->id, day);
    if (e->o.bbtune) tune_summary(e, s, rd, c->id, day);
    for (int i = 0; i < e->nruns; i++)
        if (e->runs[i].state == PR_HUNG || e->runs[i].state == PR_FROZE_BEFORE)
            pr_printf(s, "%s %dx%d %s: %s.\n", dx_way_name(e->runs[i].way), e->runs[i].frames, e->runs[i].periods, e->runs[i].driver ? "newer" : "built-in",
                      pr_state_name(e->runs[i].state));
    pr_printf(&b, "== the finding\n%s\n", s->s ? s->s : "");
    pr_printf(&b, "== the runs (driver, way, rate, frames x periods: how long it took to open, xruns, callbacks late, the longest gap, latency)\n");
    for (int i = 0; i < e->nruns; i++)
        if (!strcmp(e->runs[i].card, c->id)) {
            if (e->runs[i].phase != (i ? e->runs[i - 1].phase : -1)) pr_printf(&b, "-- %s\n", phase_name(e, e->runs[i].phase));
            run_line(&b, e->runs + i);
        }
    pr_printf(&b, "\n== each run in full\n");
    for (int i = 0; i < e->nruns; i++) {
        const PrRun *r = e->runs + i;
        if (strcmp(r->card, c->id)) continue;
        char chs[64];
        snprintf(chs, sizeof chs, ", %d out / %d in", r->ch_out, r->ch_in);
        if (r->pcm_out || r->pcm_in) snprintf(chs + strlen(chs), sizeof chs - strlen(chs), " (PCM %d / %d)", r->pcm_out, r->pcm_in);
        pr_printf(&b, "-- %s, %s driver, %s, %d Hz, %d x %d%s, %d s%s\n", phase_name(e, r->phase), r->driver ? "newer" : "built-in", dx_way_name(r->way), r->rate,
                  r->frames, r->periods, chs, r->secs, r->debug ? ", the driver's debug messages on" : "");
        if (r->tune_part) pr_printf(&b, "   tuning: %s\n", r->tune_part == 1 ? "a stream start" : r->tune_part == 2 ? "the long hold" : "a host buffer size");
        pr_printf(&b, "   %s%s%s\n", pr_state_name(r->state), *r->err ? ": " : "", r->err);
        if (r->state == PR_DONE)
            pr_printf(&b, "   ran %d frames a period%s%s%s; opened in %.0f ms, closed in %.0f ms; %u of %u periods, %u xruns%s, %u late, longest gap %.2f ms\n"
                          "   holds %d out + %d in (%.1f ms with a period); input noise %.4f, click back at %.3f; %s\n",
                      r->got_frames, r->native ? ", the interface's own format" : ", float through ALSA's plug", r->linked ? ", linked" : "",
                      r->resampling ? ", rate converted by ALSA" : "", r->open_ms, r->stop_ms, r->periods_done, r->periods_expected, r->xruns,
                      r->xruns_start ? (r->xruns_start == r->xruns ? " (at the start)" : " (some at the start)") : "", r->late,
                      r->gap_max_ms, r->held_out, r->held_in, r->est_ms, r->noise, r->peak, r->lowlat_why);
        if (r->state == PR_DONE) run_firmware(&b, r);
        if (r->sd_ok)
            pr_printf(&b, "   the microSD meanwhile: %u reads, %u writes, busy %u ms%s\n", r->sd_reads, r->sd_writes, r->sd_busy_ms,
                      r->sd_busy_ms > 50 && r->nev ? " (with stalls in the run: see whether they match)" : "");
        if (r->kmsg_lines) pr_printf(&b, "   the kernel said (%d):\n%s", r->kmsg_lines, r->kmsg);
    }
    pr_printf(&b, "\n%s\n== the interfaces\n%s", e->sys.s ? e->sys.s : "", e->inv.s ? e->inv.s : "");
    if (e->nunf) {
        pr_printf(&b, "\n== runs a probe before this one never ended (skipped this time)\n");
        for (int i = 0; i < e->nunf; i++) pr_printf(&b, "  %s\n", e->unf[i]);
    }
    /* the file: reports/<card>-<date>.txt (<card>-fw-<date> for the firmware test, its summary table in
     * <card>-fwsum-<date>.csv), and a CSV of the runs beside it */
    snprintf(e->report, sizeof e->report, "%s/%s-%s%s.txt", rd, c->id, e->o.firmware ? "fw-" : e->o.bbtune ? "tune-" : "", day);
    FILE *f = fopen(e->report, "w");
    int bad = !f;
    if (f) bad = fwrite(b.s, 1, b.n, f) != b.n, bad |= fclose(f) != 0;
    if (bad) { /* (a full card: said, not a path to half a report or none) */
        const char *why = strerror(errno);
        pr_printf(s, "THE REPORT COULDN'T BE SAVED (%s).\n", why);
        snprintf(e->report, sizeof e->report, "not saved: %s", why);
    }
    char csv[600];
    snprintf(csv, sizeof csv, "%s/%s-%s%s.csv", rd, c->id, e->o.firmware ? "fw-" : e->o.bbtune ? "tune-" : "", day);
    if ((f = fopen(csv, "w"))) {
        fprintf(f, "phase,driver,way,rate,frames,periods,secs,state,open_ms,xruns,late,gap_max_ms,held_out,held_in,est_ms,sent,found,lat_min,lat_med,lat_max,lowlat,clean,"
                   "fb_mean,fb_sd,fb_min,fb_max,ppm,stalls,xruns_start\n");
        for (int i = 0; i < e->nruns; i++) {
            const PrRun *r = e->runs + i;
            if (strcmp(r->card, c->id)) continue;
            fprintf(f, "%s,%s,%s,%d,%d,%d,%d,%s,%.0f,%u,%u,%.2f,%d,%d,%.2f,%d,%d,%.2f,%.2f,%.2f,%d,%d,%.3f,%.4f,%.3f,%.3f,%.1f,%u,%u\n",
                    phase_name(e, r->phase), r->driver ? "newer" : "built-in", dx_way_name(r->way), r->rate, r->frames, r->periods, r->secs,
                    pr_state_name(r->state), r->open_ms, r->xruns, r->late, r->gap_max_ms, r->held_out, r->held_in, r->est_ms, r->sent, r->found,
                    r->lat_min, r->lat_med, r->lat_max, r->lowlat, pr_clean(r), r->fb_mean, r->fb_sd, r->fb_min, r->fb_max, r->ppm, r->nev_all, r->xruns_start);
        }
        fclose(f);
    }
    pr_free(&b);
}

/* ---------------------------------------------------------------- stepping */
void pr_start(PrEngine *e)
{
    if (e->started || !e->ncards) return;
    set_midi_urbs(e); /* (the newer driver's, if loaded; again at each driver change: set_driver) */
    e->started = 1, e->ci = 0, e->stage = S_INIT;
    if (geteuid() == 0) {
        TuneConfig tc = {.keep_off = (1u << 2) | (1u << 3), .keep_wifi = e->o.keep_wifi};
        e->tune = tune_start(&tc) == 0;
        char note[160];
        e->noidle_fd = rts_noidle_open(note, sizeof note);
    }
}

int pr_step(PrEngine *e)
{
    if (!e->started) return 0;
    if (poll_run(e)) return 1;
    if (e->stage == S_ALL_DONE) return 0;
    /* the next run planned */
    for (; e->next < e->nruns; e->next++) {
        PrRun *r = e->runs + e->next;
        if (r->state != PR_WAIT) continue;
        if (e->stopping || e->hung) { r->state = PR_SKIPPED, snprintf(r->err, sizeof r->err, e->hung ? "not run: the interface is stuck" : "not run: stopped"); continue; }
        begin(e, e->next++);
        return 1;
    }
    plan(e);
    if (e->stage == S_ALL_DONE) {
        if (e->tune) tune_stop(), e->tune = 0;
        if (e->o.lowlat_off) rts_write_file("/sys/module/snd_usb_audio_bk/parameters/lowlatency", "Y");
        rts_irq_restore(&e->irq);
        rts_noidle_close(&e->noidle_fd);
        return 0;
    }
    return 1;
}

void pr_stop(PrEngine *e) { e->stopping = 1; }
int pr_running(const PrEngine *e) { return e->started && e->stage != S_ALL_DONE; }
const char *pr_phase(const PrEngine *e) { return e->phase; }
const PrRun *pr_live(const PrEngine *e) { return e->cur >= 0 && e->shm ? e->shm : NULL; }
const PrRun *pr_runs(const PrEngine *e, int *n)
{
    *n = e->nruns;
    return e->runs;
}
const char *pr_summary(const PrEngine *e) { return e->summary.s ? e->summary.s : ""; }
const char *pr_report_path(const PrEngine *e) { return e->report; }

double pr_progress(const PrEngine *e)
{
    if (!e->started) return 0;
    if (e->stage == S_ALL_DONE) return 1;
    double per = 1.0 / (e->ncards ? e->ncards : 1);
    double in = (double)(e->stage > S_RISKY ? S_RISKY : e->stage) / S_RISKY;
    return per * (e->ci + in * 0.98);
}

int pr_choice(const PrEngine *e, char *cardid, int n, int *frames, int *periods, int *driver)
{
    if (e->choice < 0) return -1;
    const PrRun *r = e->runs + e->choice;
    snprintf(cardid, (size_t)n, "%s", r->card);
    *frames = pr_app_frames(r), *periods = r->periods, *driver = r->driver;
    return 0;
}

int pr_apply(const PrEngine *e, const char *const *dirs, int ndirs, char *note, int n)
{
    char id[32];
    int fr, per, drv, changed = 0;
    note[0] = 0;
    if (pr_choice(e, id, sizeof id, &fr, &per, &drv) < 0) { snprintf(note, (size_t)n, "nothing to apply: no setting ran clean"); return 0; }
    /* for this interface alone (0.7): its identity, the driver the probe found better (when it ran on both, or the
     * newer one froze the Brick with it), the USB configuration it ran in (when the probe moved it there) */
    char key[24] = "";
    int ucfg = 0, ran[2] = {0, 0};
    for (int i = 0; i < e->ncards; i++)
        if (!strcmp(e->cards[i].id, id)) {
            snprintf(key, sizeof key, "%s", e->cards[i].key);
            if (e->cards[i].cfg_switched) ucfg = e->cards[i].cfg_active;
        }
    for (int i = 0; i < e->nruns; i++)
        if (!strcmp(e->runs[i].card, id) && e->runs[i].state == PR_DONE && e->runs[i].driver >= 0 && e->runs[i].driver <= 1) ran[e->runs[i].driver] = 1;
    int dsel = ran[0] && ran[1] ? drv : -1;
    if (pr_froze_driver((char (*)[160])e->unf, e->nunf, id, 1)) dsel = 0;
    size_t w = 0;
    char bad[300] = "", why[64] = ""; /* the apps it couldn't be saved for */
    for (int i = 0; i < ndirs; i++) {
        DIR *d = opendir(dirs[i]);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            char p[700];
            snprintf(p, sizeof p, "%s/%s/audio.txt", dirs[i], de->d_name);
            int r = pr_apply_file(p, id, key, fr, per, dsel, ucfg);
            if (r < 0) {
                snprintf(why, sizeof why, "%s", strerror(errno));
                size_t l = strlen(bad);
                snprintf(bad + l, sizeof bad - l, "%s%.40s", l ? ", " : "", de->d_name);
            }
            if (r <= 0) continue;
            changed++;
            if (w < (size_t)n) {
                int k = snprintf(note + w, (size_t)n - w, "%s%s", w ? ", " : "", de->d_name);
                if (k > 0) w += (size_t)k;
            }
        }
        if (d) closedir(d);
    }
    if (*bad && w < (size_t)n) snprintf(note + w, (size_t)n - w, "%sNOT SAVED (%s), its settings as they were: %s", w ? ". " : "", why, bad);
    return changed;
}

/* ---------------------------------------------------------------- the run's own process */
static PrRun *me;
static PrLat lat;
static int64_t inpos;
static uint64_t last_ns, t_start;
static int on_core = -1;
static uint64_t clk_t0, clk_t1; /* the clock: the first callback after the settling, and the last */
static int64_t clk_f0, clk_f1;

/* every dropout's start, for the bluebox timeline (the report keeps the first PR_EVENTS) */
#define ALL_EV 8192
static double all_ev_t[ALL_EV];
static float all_ev_ms[ALL_EV];
static char all_ev_k[ALL_EV];
static volatile int all_ev_n;
static void event(char kind, double t, double ms)
{
    if (all_ev_n < ALL_EV) {
        int k = all_ev_n;
        all_ev_t[k] = t, all_ev_ms[k] = (float)ms, all_ev_k[k] = kind;
        __sync_synchronize();
        all_ev_n = k + 1;
    }
    me->nev_all++;
    if (me->nev >= PR_EVENTS) return;
    int i = me->nev;
    me->ev_t[i] = (float)t, me->ev_ms[i] = (float)ms, me->ev_kind[i] = kind;
    __sync_synchronize();
    me->nev = i + 1;
}

static void child_thread(void)
{
    struct sched_param sp = {.sched_priority = me->prio > 0 ? me->prio : 80};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (sysconf(_SC_NPROCESSORS_ONLN) >= 4) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(3, &set);
        if (pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0) on_core = 3;
    }
}

static void child_period(const float *cap, float *play, int frames, void *ud)
{
    (void)ud;
    uint64_t t = now_ns();
    if (last_ns && t - t_start > 500000000ull) {
        double gap = (double)(t - last_ns) / 1e6, per = frames * 1000.0 / me->rate;
        if (gap > me->gap_max_ms) me->gap_max_ms = gap;
        if (gap > per * 1.5) me->late++;
        if (gap > per * 2 + 2.0) event('g', (double)(t - t_start) / 1e9, gap);
        /* the clock: frames against time, from after the settling */
        if (!clk_t0) clk_t0 = t, clk_f0 = inpos;
        clk_t1 = t, clk_f1 = inpos;
    }
    last_ns = t;
    memset(play, 0, sizeof(float) * (size_t)frames * (size_t)me->ch_out);
    prl_block(&lat, me->ch_in > 0 ? cap : NULL, me->ch_in, play, me->ch_out, frames, inpos);
    inpos += frames;
}

static void child_log(const char *tag, const char *fmt, ...)
{
    (void)tag, (void)fmt;
}

/* the firmware test's look at the USB side: the host controller's schedule (debugfs), and a second and a half
 * of the interface's packets (usbmon), from a thread of the run's own (it reads, nothing more) */
static char mon_dev[16];
static void *usbmon_thread(void *arg)
{
    (void)arg;
    int bus = 0, devn = 0;
    char p[96], t[64];
    snprintf(p, sizeof p, "/proc/asound/card%d/usbbus", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%d/%d", &bus, &devn) != 2) {
        snprintf(me->mon.why, sizeof me->mon.why, "the card's USB bus unknown");
        return NULL;
    }
    snprintf(mon_dev, sizeof mon_dev, "%d:%03d", bus, devn);
    snprintf(p, sizeof p, "/sys/kernel/debug/usb/usbmon/%du", bus);
    int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        snprintf(me->mon.why, sizeof me->mon.why, "no usbmon (%s)", strerror(errno));
        return NULL;
    }
    int nominal = me->rate / (me->full_speed ? 1000 : 8000) * (me->ch_out > 0 ? me->ch_out : 2) * 3;
    static char buf[65536], line[4096];
    size_t ll = 0;
    uint64_t end = now_ns() + 1500000000ull;
    while (now_ns() < end) {
        struct pollfd pf = {.fd = fd, .events = POLLIN};
        if (poll(&pf, 1, 100) <= 0) continue;
        ssize_t k = read(fd, buf, sizeof buf);
        if (k <= 0) continue;
        for (ssize_t i = 0; i < k; i++) {
            if (buf[i] == '\n') {
                line[ll] = 0;
                pr_usbmon_line(&me->mon, line, mon_dev, nominal);
                ll = 0;
            } else if (ll < sizeof line - 1) line[ll++] = buf[i];
        }
    }
    close(fd);
    if (!me->mon.ok) snprintf(me->mon.why, sizeof me->mon.why, "usbmon read, but no packets of device %s", mon_dev);
    return NULL;
}

static void sched_snapshot(void)
{
    static const char *const W[] = {"/sys/kernel/debug/usb/ehci", "/sys/kernel/debug/usb/ohci"};
    static const char *const F[] = {"bandwidth", "periodic"};
    static const char *const NAME[] = {"high-speed (EHCI)", "full-speed (OHCI)"};
    size_t w = 0;
    for (int i = 0; i < 2; i++) {
        DIR *d = opendir(W[i]);
        struct dirent *de;
        size_t w0 = w;
        while (d && (de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            for (int f = 0; f < 2; f++) {
                char p[600], t[2048];
                snprintf(p, sizeof p, "%s/%s/%s", W[i], de->d_name, F[f]);
                if (read_text(p, t, sizeof t) <= 0) continue;
                /* (the periodic file lists every slot: its start says enough) */
                int k = snprintf(me->sched + w, sizeof me->sched - w, "[%s/%s]\n%.*s%s", de->d_name, F[f], f ? 400 : 700, t, t[strlen(t) - 1] == '\n' ? "" : "\n");
                if (k > 0) w += (size_t)k < sizeof me->sched - w ? (size_t)k : sizeof me->sched - w - 1;
            }
        }
        if (d) closedir(d);
        if (w == w0 && w < sizeof me->sched) { /* (the Brick's EHCI has none: say so, so the other's isn't taken for it) */
            int k = snprintf(me->sched + w, sizeof me->sched - w, "(the %s controller's schedule isn't in debugfs)\n", NAME[i]);
            if (k > 0) w += (size_t)k < sizeof me->sched - w ? (size_t)k : sizeof me->sched - w - 1;
        }
    }
}

/* a bluebox with the metrics add-on: its counters, through usbfs (a device request: no interface claimed, the
 * audio driver keeps its own). Opened only for 368e:0018: the request means nothing to anything else. -1 if not one */
static int bbm_open(void)
{
    char p[96], t[64];
    unsigned vid = 0, pid = 0;
    int bus = 0, devn = 0;
    snprintf(p, sizeof p, "/proc/asound/card%d/usbid", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%x:%x", &vid, &pid) != 2 || vid != PR_BBM_VID || pid != PR_BBM_PID) return -1;
    me->bbm.state = -1;
    snprintf(p, sizeof p, "/proc/asound/card%d/usbbus", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%d/%d", &bus, &devn) != 2) {
        snprintf(me->bbm.why, sizeof me->bbm.why, "the card's USB bus unknown");
        return -1;
    }
    snprintf(p, sizeof p, "/dev/bus/usb/%03d/%03d", bus, devn);
    int fd = open(p, O_RDWR | O_CLOEXEC);
    if (fd < 0) snprintf(me->bbm.why, sizeof me->bbm.why, "%.24s: %.60s", p, strerror(errno));
    return fd;
}

/* each read, for the timeline */
typedef struct {
    double t;
    uint64_t lost, out_missed, cap_missed, fb_missed, cap_drop_frames, silent, trims;
    int play, cap;
    double fb;
    uint32_t p_wr, p_rd, p_alt, p_run, win_silent, win_drops; /* (0.7.5) the raw words: the playback ring's pointers, its state, this window's counts */
    int32_t integ;
    unsigned midi_in, midi_out; /* (0.7.5) MIDI clocks so far, each way */
} BbRow;
static BbRow *bb_rows;
static int bb_nrows, bb_cap;
/* its 1.6 s windows (the tuning test's): one each time the count of windows moves on */
static PrTuneWin *bb_wins;
static int bb_nwins, bb_wcap;
static uint32_t bb_wseen;

/* one snapshot (reset: its peaks cleared after it). 0, or -1 with why (and no more asked) */
static int bbm_read(int fd, int reset)
{
    uint8_t buf[256];
    uint32_t w[PB_COUNT];
    struct usbdevfs_ctrltransfer c = {.bRequestType = 0xC0, .bRequest = PR_BBM_REQ, .wValue = reset ? 1 : 0, .wIndex = 0, .wLength = sizeof buf, .timeout = 200, .data = buf};
    int n = ioctl(fd, USBDEVFS_CONTROL, &c);
    if (n < 0) {
        if (!me->bbm.n) {
            me->bbm.state = -1;
            if (errno == EPIPE) snprintf(me->bbm.why, sizeof me->bbm.why, "none (the request stalled: firmware without the metrics add-on)");
            else snprintf(me->bbm.why, sizeof me->bbm.why, "the request failed (%s)", strerror(errno));
        }
        return -1;
    }
    char why[96];
    if (pr_bbm_parse(buf, n, w, why, sizeof why)) {
        if (!me->bbm.n) me->bbm.state = -1, snprintf(me->bbm.why, sizeof me->bbm.why, "%s", why);
        return -1;
    }
    pr_bbm_add(&me->bbm, w);
    /* a window ended since the read before, with playback running through it: its low and high */
    if (me->bbm.n > 1 && w[PB_WINDOWS] != bb_wseen && w[PB_P_RUN] && w[PB_PMIN_LAST] < 9999 && w[PB_PMAX_LAST] >= w[PB_PMIN_LAST] &&
        w[PB_PMAX_LAST] <= 0x900 / 6 && bb_nwins < bb_wcap) {
        PrTuneWin *x = bb_wins + bb_nwins++;
        x->t = (float)((double)(now_ns() - t_start) / 1e9);
        x->lo = (short)w[PB_PMIN_LAST], x->hi = (short)w[PB_PMAX_LAST];
        x->integ = (int32_t)w[PB_INTEG];
        x->fb = (float)(w[PB_FB] * 1000.0 / 16384.0);
    }
    bb_wseen = w[PB_WINDOWS];
    if (bb_nrows < bb_cap) {
        const uint64_t *a = me->bbm.acc;
        BbRow *r = bb_rows + bb_nrows++;
        r->t = (double)(now_ns() - t_start) / 1e9;
        r->lost = pr_bbm_lost(&me->bbm);
        r->out_missed = a[PB_OUT_INC], r->cap_missed = a[PB_CAP_INC], r->fb_missed = a[PB_FB_INC];
        r->cap_drop_frames = a[PB_CAP_DROP_BYTES] / 6, r->silent = a[PB_SILENT], r->trims = a[PB_TRIMS];
        r->play = (int)(((w[PB_P_WRITE] - w[PB_P_READ] + 0x900u) % 0x900u) / 6u);
        r->cap = (int)(((w[PB_C_WRITE] - w[PB_C_READ] + 0x900u) % 0x900u) / 6u);
        r->fb = w[PB_FB] * 1000.0 / 16384.0;
        r->p_wr = w[PB_P_WRITE], r->p_rd = w[PB_P_READ], r->p_alt = w[PB_P_ALT], r->p_run = w[PB_P_RUN];
        r->win_silent = w[PB_SILENT], r->win_drops = w[PB_WIN_OUT_DROPS], r->integ = (int32_t)w[PB_INTEG];
        r->midi_in = me->midi_in_clocks, r->midi_out = me->midi_out_clocks;
    }
    return 0;
}

/* the run's end: which came first, each dropout or the bluebox's losses; and the timeline, in time order */
static void bbm_finish(void)
{
    int n = bb_nrows, m = all_ev_n;
    double *rt = malloc(sizeof *rt * (size_t)(n + 1)), *st = malloc(sizeof *st * (size_t)(m + 1));
    uint64_t *lost = malloc(sizeof *lost * (size_t)(n + 1));
    if (rt && st && lost) {
        for (int i = 0; i < n; i++) rt[i] = bb_rows[i].t, lost[i] = bb_rows[i].lost;
        /* a gap is seen at its end: it began its length before. An xrun is seen at the next 0.1 s look */
        for (int i = 0; i < m; i++) st[i] = all_ev_k[i] == 'g' ? all_ev_t[i] - all_ev_ms[i] / 1000.0 : all_ev_t[i] - 0.1;
        me->bbm.drops = pr_bbm_order(rt, lost, n, st, m, &me->bbm.lost_before, &me->bbm.lost_after, &me->bbm.lost_none);
        /* the playback packets it didn't send, away from any dropout: the clicks no xrun shows */
        for (int i = 0; i < n; i++) lost[i] = bb_rows[i].out_missed;
        me->bbm.skips_alone = (long)pr_bbm_alone(rt, lost, n, st, m);
    }
    FILE *f = n && *me->bbm.csv ? fopen(me->bbm.csv, "w") : NULL;
    if (!f) me->bbm.csv[0] = 0;
    else {
        char key[160];
        pr_run_key(me, key, sizeof key);
        fprintf(f, "t_s,what,gap_ms,play_fill,cap_fill,fb_hz,lost,out_missed,cap_missed,fb_missed,cap_drop_frames,silent,trims,p_wr,p_rd,p_alt,p_run,win_silent,win_out_drops,integ,midi_in_clocks,midi_out_clocks,run=%s\n", key);
        int i = 0, j = 0;
        while (i < n || j < m) {
            double ej = j < m ? (st ? st[j] : all_ev_t[j]) : 1e30;
            if (i < n && bb_rows[i].t <= ej) {
                const BbRow *r = bb_rows + i++;
                fprintf(f, "%.3f,read,,%d,%d,%.3f,%llu,%llu,%llu,%llu,%llu,%llu,%llu,0x%x,0x%x,%u,%u,%u,%u,%d,%u,%u\n", r->t, r->play, r->cap, r->fb, (unsigned long long)r->lost,
                        (unsigned long long)r->out_missed, (unsigned long long)r->cap_missed, (unsigned long long)r->fb_missed,
                        (unsigned long long)r->cap_drop_frames, (unsigned long long)r->silent, (unsigned long long)r->trims, r->p_wr, r->p_rd, r->p_alt,
                        r->p_run, r->win_silent, r->win_drops, r->integ, r->midi_in, r->midi_out);
            } else {
                fprintf(f, "%.3f,%s,%.1f\n", ej, all_ev_k[j] == 'g' ? "gap" : "xrun", all_ev_ms[j]);
                j++;
            }
        }
        fclose(f);
    }
    free(rt), free(st), free(lost);
    /* the windows: analysed, and written one a line */
    pr_tune_analyze(bb_wins, bb_nwins, &me->bbm.tune);
    f = bb_nwins && *me->bbm.wcsv ? fopen(me->bbm.wcsv, "w") : NULL;
    if (!f) me->bbm.wcsv[0] = 0;
    else {
        char key[160];
        pr_run_key(me, key, sizeof key);
        fprintf(f, "window,t_s,play_lo,play_hi,integ,fb_hz,run=%s,part=%d\n", key, me->tune_part);
        for (int i = 0; i < bb_nwins; i++)
            fprintf(f, "%d,%.2f,%d,%d,%d,%.3f\n", i, bb_wins[i].t, bb_wins[i].lo, bb_wins[i].hi, bb_wins[i].integ, bb_wins[i].fb);
        fclose(f);
    }
}

/* ---- what a stall is (PrRun.hb_*, stall_trace): with MIDI clock on */
/* the interrupts of the controller serving the card, per core (n: cores read; 0 none found); aff: the first core of its
 * affinity (-1 unknown) */
static int usb_irq_counts(unsigned *cnt, int max, int *aff)
{
    char p[96], t[64];
    int bus = 0, devn = 0, ncpu = 0, found = 0;
    if (aff) *aff = -1;
    snprintf(p, sizeof p, "/proc/asound/card%d/usbbus", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%d/%d", &bus, &devn) != 2) return 0;
    FILE *f = fopen("/proc/interrupts", "r");
    if (!f) return 0;
    char line[512], want[16];
    snprintf(want, sizeof want, ":usb%d", bus);
    for (int i = 0; i < max; i++) cnt[i] = 0;
    if (fgets(line, sizeof line, f)) for (char *c = line; (c = strstr(c, "CPU")); c += 3) ncpu++;
    if (ncpu > max) ncpu = max;
    while (fgets(line, sizeof line, f)) {
        int irq;
        if (sscanf(line, " %d:", &irq) != 1) continue;
        const char *m = strstr(line, want);
        if (!m || (m[strlen(want)] >= '0' && m[strlen(want)] <= '9')) continue;
        char *s = strchr(line, ':') + 1;
        for (int i = 0; i < ncpu; i++) cnt[i] += (unsigned)strtoul(s, &s, 10);
        if (!found && aff) {
            char a[32] = "";
            snprintf(p, sizeof p, "/proc/irq/%d/smp_affinity_list", irq);
            if (read_line(p, a, sizeof a) == 0 && a[0] >= '0' && a[0] <= '9') *aff = atoi(a);
        }
        found = 1;
    }
    fclose(f);
    return found ? ncpu : 0;
}
static volatile int hb_stop;
static void *hb_thread(void *arg)
{
    int k = (int)(intptr_t)arg, core = me->hb_core[k];
    struct sched_param sp = {.sched_priority = (me->prio > 0 ? me->prio : 80) + 1};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (sysconf(_SC_NPROCESSORS_ONLN) >= 4) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(core, &set);
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    while (!hb_stop) {
        ts.tv_nsec += 1000000;
        if (ts.tv_nsec >= 1000000000) ts.tv_nsec -= 1000000000, ts.tv_sec++;
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        uint64_t want = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec, t = now_ns();
        if (t <= want || t - t_start < 500000000ull) continue;
        float late = (float)((t - want) / 1e6);
        if (late > me->hb_max[k]) me->hb_max[k] = late;
        if (late > 10) {
            if (me->hb_n[k] < 16) me->hb_t[k][me->hb_n[k]] = (float)((t - t_start) / 1e9), me->hb_ms[k][me->hb_n[k]] = late;
            me->hb_n[k]++;
        }
        if (late > 50) clock_gettime(CLOCK_MONOTONIC, &ts); /* (start the timetable again) */
    }
    return NULL;
}

/* the USB transfers of the interface, kept for the last ~0.5 s, written out around each audio gap */
#define TR_N 8192
static struct { uint64_t t; char l[150]; } *tr;
static int tr_w, tr_dumped;
/* the gaps not yet written: the transfers from 0.3 s before each began to its end (all: at the run's end, those just
 * ended too) */
static void trace_dump(FILE **out, int all)
{
    int n = all_ev_n;
    while (tr_dumped < n && me->stall_dumps < 20) {
        int j = tr_dumped;
        if (all_ev_k[j] != 'g') { tr_dumped++; continue; }
        uint64_t end = t_start + (uint64_t)(all_ev_t[j] * 1e9), beg = end - (uint64_t)(all_ev_ms[j] * 1e6) - 300000000ull;
        if (!all && now_ns() < end + 200000000ull) break;
        tr_dumped++;
        if (!*out && !(*out = fopen(me->stall_trace, "w"))) {
            snprintf(me->stall_why, sizeof me->stall_why, "couldn't write it (%s)", strerror(errno));
            break;
        }
        fprintf(*out, "== audio gap %.1f ms ending at %.3f s (usbmon 'u' lines, each with the probe's time in s)\n", all_ev_ms[j], all_ev_t[j]);
        int from = tr_w > TR_N ? tr_w - TR_N : 0;
        for (int i = from; i < tr_w; i++)
            if (tr[i % TR_N].t >= beg && tr[i % TR_N].t <= end + 100000000ull)
                fprintf(*out, "%.4f %s\n", (double)(tr[i % TR_N].t - t_start) / 1e9, tr[i % TR_N].l);
        me->stall_dumps++;
    }
}

static void *trace_thread(void *arg)
{
    (void)arg;
    int bus = 0, devn = 0;
    char p[96], t[64], dev[24];
    snprintf(p, sizeof p, "/proc/asound/card%d/usbbus", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%d/%d", &bus, &devn) != 2) {
        snprintf(me->stall_why, sizeof me->stall_why, "the card's USB bus not found");
        me->stall_trace[0] = 0;
        return NULL;
    }
    snprintf(dev, sizeof dev, ":%d:%03d:", bus, devn);
    snprintf(p, sizeof p, "/sys/kernel/debug/usb/usbmon/%du", bus);
    int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        snprintf(me->stall_why, sizeof me->stall_why, "no usbmon in this kernel (%s)", strerror(errno));
        me->stall_trace[0] = 0;
        return NULL;
    }
    FILE *out = NULL;
    static char buf[65536], line[4096];
    size_t ll = 0;
    while (!hb_stop) {
        struct pollfd pf = {.fd = fd, .events = POLLIN};
        if (poll(&pf, 1, 20) > 0) {
            ssize_t k = read(fd, buf, sizeof buf);
            uint64_t now = now_ns();
            for (ssize_t i = 0; i < k; i++) {
                if (buf[i] != '\n') { if (ll < sizeof line - 1) line[ll++] = buf[i]; continue; }
                line[ll] = 0, ll = 0;
                if (!strstr(line, dev)) continue;
                tr[tr_w % TR_N].t = now;
                snprintf(tr[tr_w % TR_N].l, sizeof tr[0].l, "%.149s", line);
                tr_w++;
            }
        }
        trace_dump(&out, 0);
    }
    trace_dump(&out, 1);
    if (out) fclose(out);
    else {
        if (!*me->stall_why) snprintf(me->stall_why, sizeof me->stall_why, tr_w ? "no gaps to show" : "usbmon showed none of the card's transfers");
        me->stall_trace[0] = 0;
    }
    close(fd);
    return NULL;
}

/* ---- the newer driver's own record of its transfers (PrRun.urb_*): its trace parameter, read from debugfs */
struct bk_ev { /* as the driver's struct bk_trace_ev (kmod/snd-usb-audio-bk/src/bktrace.h) */
    uint64_t t_ns;
    uint32_t seq;
    uint8_t ep, kind, dev, errs;
    int16_t status;
    uint16_t len, frame, npk;
};
_Static_assert(sizeof(struct bk_ev) == 24, "the driver's record: 24 bytes an event");
#define BK_TRACE_PARAM "/sys/module/snd_usb_audio_bk/parameters/trace"
#define BK_TRACE_FILE "/sys/kernel/debug/snd_usb_audio_bk_trace"
#define UR_N 131072 /* the last ~16 s of the interface's transfers */
static struct bk_ev *ur;
static unsigned ur_w;
static int ur_dumped;
static double ur_last[8]; /* per endpoint (urb_ep's order): when one last came back, s (0 none yet) */

static int urb_ep_index(uint8_t ep)
{
    for (int i = 0; i < me->urb_neps; i++)
        if (me->urb_ep[i].ep == ep) return i;
    if (me->urb_neps >= 8) return -1;
    me->urb_ep[me->urb_neps].ep = ep;
    return me->urb_neps++;
}

/* a gap's line: each endpoint's longest wait for a transfer to come back, across the gap (from just before it began
 * to its end), and when that wait began against the gap's start (ms) */
static void urb_gap_line(char *o, size_t n, double gb, double ge, double ms)
{
    double prev[8], best[8], from[8];
    int errs[8], seen[8];
    uint8_t eps[8];
    int ne = 0;
    size_t w = (size_t)snprintf(o, n, "gap %.0f ms at %.2f s:", ms, gb);
    unsigned lo = ur_w > UR_N ? ur_w - UR_N : 0;
    for (unsigned i = lo; i < ur_w; i++) {
        const struct bk_ev *v = &ur[i % UR_N];
        double t = (double)(v->t_ns - t_start) / 1e9;
        if (t < gb - 0.5) continue;
        if (t > ge + 0.3) break;
        int k = 0;
        while (k < ne && eps[k] != v->ep) k++;
        if (k == ne) {
            if (ne >= 8) continue;
            eps[ne] = v->ep, prev[ne] = -1, best[ne] = 0, from[ne] = 0, errs[ne] = 0, seen[ne] = 0, ne++;
        }
        if (v->kind == 'F' || (v->kind == 'C' && (v->status || v->errs)))
            if (t >= gb - 0.05 && t <= ge + 0.05) errs[k]++;
        if (v->kind != 'C') continue;
        if (prev[k] >= 0 && t >= gb - 0.02 && prev[k] <= ge && t - prev[k] > best[k]) best[k] = t - prev[k], from[k] = prev[k];
        prev[k] = t, seen[k] = 1;
    }
    for (int k = 0; k < ne && w < n; k++) {
        if (seen[k] && prev[k] < ge && ge + 0.3 - prev[k] > best[k]) best[k] = ge + 0.3 - prev[k], from[k] = prev[k]; /* (none back after it) */
        w += (size_t)snprintf(o + w, n - w, "%s 0x%02x %s %.0f ms from %+.0f", k ? ";" : "", eps[k], eps[k] & 0x80 ? "in" : "out",
                              best[k] * 1e3, (from[k] - gb) * 1e3);
        if (errs[k] && w < n) w += (size_t)snprintf(o + w, n - w, " (%d errors)", errs[k]);
    }
}

static void urb_dump(FILE **out, int all)
{
    int n = all_ev_n;
    while (ur_dumped < n) {
        int j = ur_dumped;
        if (all_ev_k[j] != 'g') { ur_dumped++; continue; }
        double ge = all_ev_t[j], gb = ge - all_ev_ms[j] / 1e3;
        if (!all && (double)(now_ns() - t_start) / 1e9 < ge + 0.4) break;
        ur_dumped++;
        if (me->urb_ngaps < 6) urb_gap_line(me->urb_gap[me->urb_ngaps++], sizeof me->urb_gap[0], gb, ge, all_ev_ms[j]);
        if (!*me->urb_file || (!*out && !(*out = fopen(me->urb_file, "w")))) continue;
        fprintf(*out, "== audio gap %.1f ms, %.3f to %.3f s (the driver's transfers: time s, S sent / F refused / C back, endpoint, status, bytes, frame, packets, bad packets)\n",
                all_ev_ms[j], gb, ge);
        unsigned lo = ur_w > UR_N ? ur_w - UR_N : 0;
        for (unsigned i = lo; i < ur_w; i++) {
            const struct bk_ev *v = &ur[i % UR_N];
            double t = (double)(v->t_ns - t_start) / 1e9;
            if (t >= gb - 0.3 && t <= ge + 0.1)
                fprintf(*out, "%.4f %c 0x%02x %d %u %u %u %u\n", t, v->kind, v->ep, v->status, v->len, v->frame, v->npk, v->errs);
        }
    }
}

static volatile int ur_stop;
static void *urb_thread(void *arg)
{
    int fd = (int)(intptr_t)arg, bus = 0, devn = 0;
    char p[96], t[64];
    snprintf(p, sizeof p, "/proc/asound/card%d/usbbus", me->cardnum);
    if (read_text(p, t, sizeof t) <= 0 || sscanf(t, "%d/%d", &bus, &devn) != 2) devn = -1;
    static struct bk_ev buf[2048];
    uint64_t seq = 0;
    int first = 1;
    FILE *out = NULL;
    for (int last = 0; !last;) {
        last = ur_stop;
        for (;;) {
            ssize_t k = pread(fd, buf, sizeof buf, (off_t)(seq * sizeof buf[0]));
            if (k <= 0) break;
            int m = (int)(k / (ssize_t)sizeof buf[0]);
            for (int i = 0; i < m; i++) {
                const struct bk_ev *v = &buf[i];
                if (!first && v->seq != (uint32_t)seq) me->urb_lost += (uint32_t)(v->seq - (uint32_t)seq);
                seq = (seq & ~0xffffffffull) + v->seq + 1, first = 0;
                if (v->t_ns < t_start || (devn >= 0 && v->dev != devn)) continue;
                ur[ur_w % UR_N] = *v, ur_w++, me->urb_n++;
                int e = urb_ep_index(v->ep);
                if (e < 0) continue;
                if (v->kind == 'F' || v->kind == 'O') { me->urb_ep[e].fails++; continue; } /* (O: never came back, left to the controller) */
                if (v->kind != 'C') continue;
                me->urb_ep[e].back++;
                if (v->status || v->errs) me->urb_ep[e].bad++;
                double tt = (double)(v->t_ns - t_start) / 1e9;
                if (ur_last[e] > 0 && tt - ur_last[e] > me->urb_ep[e].wait_max_ms / 1e3)
                    me->urb_ep[e].wait_max_ms = (float)((tt - ur_last[e]) * 1e3), me->urb_ep[e].wait_at = (float)ur_last[e];
                ur_last[e] = tt;
            }
            if (m < (int)(sizeof buf / sizeof buf[0])) break;
        }
        urb_dump(&out, last);
        if (!last) usleep(20000);
    }
    if (out) fclose(out);
    else me->urb_file[0] = 0;
    if (!me->urb_n && !*me->urb_why) snprintf(me->urb_why, sizeof me->urb_why, "the driver recorded none of the card's transfers");
    return NULL;
}

/* the record on, and its reader started: 1 if it runs (the newer driver only) */
static int urb_start(pthread_t *th)
{
    me->urb_why[0] = 0;
    if (me->driver != 1 || me->cardnum < 0) { me->urb_file[0] = 0; return 0; }
    fw_prep();
    int fd = -1;
    if (rts_write_file(BK_TRACE_PARAM, "1") != 0)
        snprintf(me->urb_why, sizeof me->urb_why, "this build of the newer driver keeps no record");
    else if ((fd = open(BK_TRACE_FILE, O_RDONLY | O_CLOEXEC)) < 0)
        snprintf(me->urb_why, sizeof me->urb_why, "its record not readable (%s)", strerror(errno));
    else if (!(ur = calloc(UR_N, sizeof *ur)))
        snprintf(me->urb_why, sizeof me->urb_why, "no memory for it");
    else if (pthread_create(th, NULL, urb_thread, (void *)(intptr_t)fd) == 0)
        return 1;
    if (fd >= 0) close(fd);
    me->urb_file[0] = 0;
    return 0;
}

/* MIDI clock beside the audio (PrRun.midi): the interface's first MIDI port, through its raw device (no ALSA library
 * needed). Reads what it sends, counting its clocks and their spacing; sends clock at 120 BPM (24 a beat, every
 * 20.833 ms), START first and STOP last, as a sequencer app would */
static volatile int midi_stop;
static void *midi_thread(void *arg)
{
    (void)arg;
    char p[64];
    snprintf(p, sizeof p, "/dev/snd/midiC%dD0", me->cardnum);
    /* (send only: write-only, so the kernel keeps no MIDI input transfer waiting on the USB: a test of the output alone) */
    int fd = open(p, (me->midi == 3 ? O_RDWR : me->midi == 2 ? O_WRONLY : O_RDONLY) | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { snprintf(me->midi_err, sizeof me->midi_err, "%.40s: %.50s", p, strerror(errno)); return NULL; }
    const uint64_t step = 20833333; /* ns: 120 BPM, 24 a beat */
    uint64_t next = now_ns() + step, last_in = 0, first_in = 0;
    if (me->midi & 2) {
        uint8_t b = 0xFA;
        if (write(fd, &b, 1) != 1) snprintf(me->midi_err, sizeof me->midi_err, "couldn't send (%s)", strerror(errno));
    }
    while (!midi_stop) {
        uint64_t t = now_ns();
        int wait = (me->midi & 2) ? (int)(next > t ? (next - t) / 1000000 : 0) : 20;
        struct pollfd pf = {.fd = fd, .events = (me->midi & 1) ? POLLIN : 0};
        if (poll(&pf, 1, wait) > 0 && (pf.revents & POLLIN)) {
            uint8_t buf[256];
            ssize_t k = read(fd, buf, sizeof buf);
            uint64_t ti = now_ns();
            for (ssize_t i = 0; i < k; i++) {
                me->midi_in_bytes++;
                if (buf[i] != 0xF8) continue;
                if (last_in) {
                    double gap = (double)(ti - last_in) / 1e6;
                    if (gap > me->midi_in_gap_max) me->midi_in_gap_max = gap;
                }
                if (!first_in) first_in = ti;
                last_in = ti;
                if (++me->midi_in_clocks > 24 && ti > first_in) me->midi_in_bpm = (me->midi_in_clocks - 1) * 60e9 / 24.0 / (double)(ti - first_in);
            }
        }
        t = now_ns();
        if ((me->midi & 2) && t >= next) {
            uint8_t b = 0xF8;
            if (write(fd, &b, 1) == 1) me->midi_out_clocks++;
            if (t - next > 2000000) me->midi_out_late++;
            next += step;
            if (t > next + step * 10) next = t + step; /* (stalled a long time: start again) */
        }
    }
    if (me->midi & 2) {
        uint8_t b = 0xFC;
        if (write(fd, &b, 1) != 1) { /* (nothing to do) */ }
    }
    close(fd);
    return NULL;
}

int pr_child_main(const char *path)
{
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) return 2;
    me = mmap(NULL, sizeof(PrRun), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (me == MAP_FAILED) return 2;
    char note[160];
    rts_lock_memory(0, note, sizeof note);
    prl_init(&lat, me->rate, me->min_thr, !me->loop);
    DxConfig c = {.card = me->card, .ch_in = me->ch_in, .ch_out = me->ch_out, .frames = me->frames, .periods = me->periods,
                  .on_thread = child_thread, .period = child_period, .log = child_log, .rate = me->rate, .resample = 1, .native = 1,
                  .way = me->way, .any_period = 1, .dev_out = me->pcm_out, .dev_in = me->pcm_in};
    char err[400];
    uint64_t t0 = now_ns();
    t_start = t0;
    if (dx_start(&c, err, sizeof err) < 0) {
        snprintf(me->err, sizeof me->err, "%.239s", err);
        me->open_ms = (double)(now_ns() - t0) / 1e6;
        __sync_synchronize();
        me->state = PR_FAILED;
        return 0;
    }
    me->open_ms = (double)(now_ns() - t0) / 1e6;
    me->got_frames = dx_frames(), me->native = dx_native(), me->linked = dx_linked(), me->resampling = dx_resampling();
    t_start = now_ns();
    int alive = 1, deep_done = 0;
    unsigned xr_seen = 0;
    double fs = 0, fs2 = 0;
    pthread_t mon_th;
    int mon_on = 0;
    char sp[64];
    snprintf(sp, sizeof sp, "/proc/asound/card%d/stream0", me->cardnum);
    int bbfd = me->cardnum >= 0 ? bbm_open() : -1;
    pthread_t midi_th;
    int midi_on = me->midi && me->cardnum >= 0 && pthread_create(&midi_th, NULL, midi_thread, NULL) == 0;
    pthread_t hb_th[2], tr_th;
    int hb_ok[2] = {0, 0}, tr_ok = 0;
    unsigned irq0[8];
    int irq_nc = 0;
    if (me->midi && me->cardnum >= 0) {
        int aff = -1;
        irq_nc = usb_irq_counts(irq0, 8, &aff);
        me->hb_core[0] = 3, me->hb_core[1] = aff >= 0 && aff != 3 ? aff : 2;
        me->hb_on = 1;
        for (int k = 0; k < 2; k++) hb_ok[k] = pthread_create(&hb_th[k], NULL, hb_thread, (void *)(intptr_t)k) == 0;
        fw_prep();
        tr = calloc(TR_N, sizeof *tr);
        tr_ok = tr && *me->stall_trace && pthread_create(&tr_th, NULL, trace_thread, NULL) == 0;
        if (!tr_ok) me->stall_trace[0] = 0;
    } else me->stall_trace[0] = 0;
    pthread_t ur_th;
    int ur_ok = urb_start(&ur_th);
    if (bbfd >= 0) {
        bb_cap = me->secs * 12 + 200;
        bb_rows = calloc((size_t)bb_cap, sizeof *bb_rows);
        if (!bb_rows) bb_cap = 0;
        bb_wcap = (int)(me->secs / PR_TUNE_WIN_S) + 8;
        bb_wins = calloc((size_t)bb_wcap, sizeof *bb_wins);
        if (!bb_wins) bb_wcap = 0;
    } else me->bbm.csv[0] = me->bbm.wcsv[0] = 0;
    while (alive) {
        usleep(100000);
        double el = (double)(now_ns() - t_start) / 1e9;
        me->elapsed = el;
        me->xruns = dx_xruns(), me->periods_done = dx_periods_done();
        if (me->xruns > xr_seen) {
            if (el <= 0.55) me->xruns_start += me->xruns - xr_seen; /* (read every 100 ms: up to the one at 0.5 s) */
            event('x', el, 0), xr_seen = me->xruns;
        }
        /* the rate the driver follows (the interface's feedback), every 100 ms */
        if (me->cardnum >= 0 && el > 0.5) {
            static char st[4096];
            if (read_text(sp, st, sizeof st) > 0) {
                double hz = pr_stream_freq(st, me->full_speed, me->fb_fmt[0] ? NULL : me->fb_fmt, sizeof me->fb_fmt);
                if (hz > 0) {
                    if (!me->fb_n || hz < me->fb_min) me->fb_min = hz;
                    if (!me->fb_n || hz > me->fb_max) me->fb_max = hz;
                    fs += hz, fs2 += hz * hz, me->fb_n++;
                    me->fb_mean = fs / me->fb_n;
                    double v = fs2 / me->fb_n - me->fb_mean * me->fb_mean;
                    me->fb_sd = v > 0 ? sqrt(v) : 0;
                }
            }
        }
        /* a bluebox's own counters, from the first 0.1 s (the first read clears its peaks; 0.7.5: the stream's start too) */
        if (bbfd >= 0 && el > 0.05 && bbm_read(bbfd, !me->bbm.n) < 0 && me->bbm.n == 0) close(bbfd), bbfd = -1;
        if (me->deep && !deep_done && el >= 1.0 && me->cardnum >= 0) {
            deep_done = 1;
            sched_snapshot();
            mon_on = pthread_create(&mon_th, NULL, usbmon_thread, NULL) == 0;
        }
        me->sent = lat.sent, me->found = lat.found;
        if (!dx_alive()) { alive = 0; snprintf(me->err, sizeof me->err, "the interface stopped (gone, or the driver gave up)"); break; }
        if (el >= me->secs) break;
    }
    if (mon_on) pthread_join(mon_th, NULL);
    if (midi_on) midi_stop = 1, pthread_join(midi_th, NULL);
    hb_stop = 1;
    for (int k = 0; k < 2; k++) if (hb_ok[k]) pthread_join(hb_th[k], NULL);
    if (irq_nc) {
        unsigned irq1[8];
        int nc = usb_irq_counts(irq1, 8, NULL);
        me->irq_ncpu = nc == irq_nc ? nc : 0;
        for (int i = 0; i < me->irq_ncpu; i++) me->irq_n[i] = irq1[i] - irq0[i];
    }
    if (tr_ok) pthread_join(tr_th, NULL);
    if (ur_ok) {
        ur_stop = 1;
        pthread_join(ur_th, NULL);
        rts_write_file(BK_TRACE_PARAM, "0");
    }
    if (bbfd >= 0) close(bbfd), bbm_finish();
    else if (!me->bbm.n) me->bbm.csv[0] = me->bbm.wcsv[0] = 0;
    me->periods_expected = (unsigned)(me->elapsed * me->rate / (me->got_frames > 0 ? me->got_frames : me->frames));
    if (clk_t1 > clk_t0 + 2000000000ull && clk_f1 > clk_f0) {
        double secs = (double)(clk_t1 - clk_t0) / 1e9;
        me->ppm = ((double)(clk_f1 - clk_f0) / secs / me->rate - 1.0) * 1e6, me->ppm_secs = secs;
        if (fabs(me->ppm) > 20000) me->ppm = 0, me->ppm_secs = 0; /* (no real clock: a stand-in device, or the count lost) */
    }
    int ho = -1, hi = -1;
    dx_held(&ho, &hi);
    me->held_out = ho, me->held_in = hi < 0 ? 0 : hi;
    if (ho >= 0) me->est_ms = (ho + (hi > 0 ? hi : 0) + me->got_frames) * 1000.0 / me->rate;
    if (me->cardnum >= 0) me->lowlat = kd_lowlat(me->cardnum, me->lowlat_why, sizeof me->lowlat_why);
    uint64_t t1 = now_ns();
    dx_stop();
    me->stop_ms = (double)(now_ns() - t1) / 1e6;
    me->xruns = dx_xruns();
    me->sent = lat.sent, me->found = lat.found, me->noise = lat.noise, me->peak = lat.peak;
    prl_stats(&lat, &me->lat_min, &me->lat_med, &me->lat_max);
    (void)on_core;
    __sync_synchronize();
    me->state = alive ? PR_DONE : PR_FAILED;
    return 0;
}
