/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's own reasoning (part of brickio's probe/), nothing here touches the hardware, so the host
 * tests run all of it (tests/test_probe.c):
 *
 *   - PrBuf: a growing text, for the report
 *   - pr_usb_desc: a USB device's descriptors (sysfs "descriptors": the device's, then its configuration's)
 *     decoded: every interface and endpoint, and USB audio's own (UAC 1 and 2: terminals, units, clocks,
 *     the streams' formats and rates, the endpoints' sync and feedback, MIDI's jacks), with a summary
 *   - PrLat: a cable loop's round trip, measured by a click sent out and found coming back in
 *   - PrRun: one run of the matrix (what was asked, what happened), shared with the run's own process
 *   - pr_score / pr_pick: which run is best (the least latency that ran clean), and a safer one beside it
 *   - pr_journal_*: the journal that survives a freeze: a run started but never ended is known next time
 *   - pr_apply_settings: an app's audio.txt with the probe's choice for a card put in */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------- text */
typedef struct { char *s; size_t n, cap; } PrBuf;
void pr_printf(PrBuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void pr_free(PrBuf *b);

/* ---------------------------------------------------------------- USB descriptors */
typedef struct {
    int usb_bcd;             /* bcdUSB: 0x0110, 0x0200 */
    int uac;                 /* 1 or 2 (0: no audio control interface) */
    int out_ch, in_ch;       /* the widest stream each way */
    int out_bits, in_bits;   /* its bit resolution */
    int out_sync, in_sync;   /* the data endpoint's sync type: 0 none, 1 async, 2 adaptive, 3 sync (-1: none) */
    int out_feedback;        /* the playback has an explicit feedback endpoint */
    int out_implicit;        /* ... or takes its clock from a capture endpoint (implicit feedback) */
    int out_interval, in_interval; /* bInterval of the data endpoints (as written) */
    int out_maxpacket, in_maxpacket;
    int clock_internal, clock_external, clock_sof; /* UAC2 clock sources seen */
    int midi_in_jacks, midi_out_jacks;
    int rates[16], nrates;   /* UAC1: the rates listed (UAC2 asks the device: see ALSA's) */
    int alt_settings;        /* streaming alternate settings with endpoints */
} PrUsbSum;
/* decodes d[0..n), appends the text to out (may be NULL); returns the number of descriptors read */
int pr_usb_desc(const uint8_t *d, size_t n, PrBuf *out, PrUsbSum *sum);
const char *pr_sync_name(int s); /* "asynchronous (the interface's own clock)", ... */

/* ---------------------------------------------------------------- the cable loop's latency */
#define PR_LAT_MAX 256
typedef struct {
    int rate;
    float min_thr;           /* the least threshold (a loop's click comes back louder than this) */
    float noise, thr;        /* the input's level with nothing sent (from 0.1 to 0.4 s), and the threshold */
    int64_t next_emit;       /* when to send the next click (input frame position) */
    int64_t emit_pos;        /* where the pending one was sent (-1: none pending) */
    int click_left;          /* samples of the click still to write (a block shorter than the click) */
    int sent, found;
    int lat[PR_LAT_MAX];     /* each round trip found, in frames */
    float peak;              /* the loudest of the clicks coming back */
    int quiet;               /* 1: send nothing (no loop: no clicks into the user's speakers) */
} PrLat;
#define PR_CLICK 48          /* a millisecond at 48 kHz: one cycle of 1 kHz, windowed, at half scale */
void prl_init(PrLat *l, int rate, float min_thr, int quiet);
/* one block, as the audio thread has it: in (ch_in interleaved, frames) read just now, starting at input
 * position inpos; out (ch_out interleaved) about to be written: the click is added to its first two
 * channels. A click written at out[o] stands for input position inpos + o: what comes back after D frames
 * is a pass-through's round trip, the interface's converters and the cable included */
void prl_block(PrLat *l, const float *in, int ch_in, float *out, int ch_out, int frames, int64_t inpos);
/* the found round trips in ms: min, median, max; 0 if none */
int prl_stats(const PrLat *l, double *mn, double *med, double *mx);

/* ---------------------------------------------------------------- the interface's packets (usbmon) */
/* what a second and a half of usbmon's text says of one device: its isochronous packets each way, the
 * feedback endpoint's values. Kinds: 0 playback data (OUT), 1 capture data (IN), 2 feedback (IN, 4 bytes or
 * fewer a packet) */
typedef struct {
    int ok;                  /* usbmon was there and read */
    char why[80];            /* else why not */
    unsigned urbs[3], pkts[3], errs[3];
    int len_min[3], len_max[3];
    unsigned len_n[3][3];    /* packet sizes, capture/playback: below nominal, nominal, above (nominal set by the caller) */
    unsigned fb_n;
    double fb_min, fb_max;   /* frames a packet (10.14 / 16.16 as read) */
    int ep[3];               /* the endpoint numbers seen */
} PrUsbmon;
/* one line of usbmon's text ("u" format); dev "B:DDD" (bus:device, "1:004") filters; nominal: bytes a packet
 * at the nominal rate (288 for 48 kHz, 2 x 24 bit) */
void pr_usbmon_line(PrUsbmon *m, const char *line, const char *dev, int nominal);

/* ---------------------------------------------------------------- the bluebox's own counters */
/* 1010music's bluebox (368e:0018) with the metrics add-on (firmware 1.5.3u, 1010Bluebox-patching-dev's
 * addons/metrics.json) answers a vendor request (device, IN, bRequest 0xB1; wValue 1 resets its peaks) with a
 * 172-byte snapshot of its counters: its ring fills, packets dropped or missed, its audio engine's load. The
 * layout is that repository's docs/metrics.md (layout 1); host/bbstat.c there reads it the same way */
#define PR_BBM_VID 0x368e
#define PR_BBM_PID 0x0018
#define PR_BBM_REQ 0xB1
#define PR_BBM_MAGIC 0x314D4242u /* "BBM1" */
enum { /* word index in the reply */
    PB_MAGIC, PB_LAYOUT, PB_TICK, PB_RATE, PB_FB, PB_INTEG, PB_TREND, PB_SILENT,
    PB_WIN_OUT_DROPS, PB_WIN_PMIN, PB_WIN_PMAX, PB_WIN_CAP_INC, PB_WIN_FB_INC,
    PB_P_WRITE, PB_P_READ, PB_P_ALT, PB_P_RUN, PB_C_WRITE, PB_C_READ, PB_C_ALT, PB_C_RUN,
    PB_CONNECTS, PB_CAP_DROP_BYTES, PB_CAP_DROP_EVENTS, PB_TRIMS, PB_CAP_MIN, PB_CAP_MAX, PB_OUT_INC,
    PB_OUT_DROPS, PB_CAP_INC, PB_FB_INC, PB_PMIN, PB_PMAX, PB_PMIN_LAST, PB_PMAX_LAST, PB_WINDOWS,
    PB_BLOCKS, PB_BUSY_LAST, PB_BUSY_MAX, PB_BUSY_SUM, PB_PERIOD_LAST, PB_PERIOD_SUM, PB_PERIOD_MAX,
    PB_COUNT
};
/* ---------------------------------------------------------------- the bluebox tuning test (0.7.5) */
/* The bluebox's feedback loop looks at its playback ring once every 1.6 s (a "window") and reports, for the window
 * just finished, the ring's low and high (frames), with its feedback value and integrator. One of those a window is
 * what the tuning test works from: where the loop holds the ring, how a stream start reaches it, how close to empty
 * it runs, and how hard the loop works (pr_tune_analyze). */
#define PR_TUNE_TOL 12       /* frames: a window this close to where the ring is held is "there" (a quarter packet) */
#define PR_TUNE_WIN_S 1.6    /* seconds a window */
typedef struct {
    float t;                 /* s from the run's start, when it was read */
    short lo, hi;            /* the playback ring's low and high through the window, frames */
    int integ;               /* the loop's integrator as the window ended */
    float fb;                /* the feedback it sent, Hz */
} PrTuneWin;
typedef struct {
    int nwin;                /* windows with playback seen */
    int hold;                /* where the loop holds the ring: the mean window middle over the run's second half (-1: too few windows) */
    int first_lo, first_hi;  /* the first window seen */
    int start_dev;           /* the furthest a window's middle got from hold before settling, frames (signed: + above) */
    int settle_win;          /* windows from the first seen until every one after is within PR_TUNE_TOL of hold (-1 never) */
    int overshoot;           /* after the middle first reached hold from the start's side, the furthest past it, frames */
    int steady_lo, steady_hi;/* settled: the lowest low and the highest high (-1: never settled) */
    int spread;              /* settled: the widest window (high - low), frames: how much the host's packets jitter the ring */
    int crossings;           /* settled: the middle crossing hold by more than PR_TUNE_TOL (hunting) */
    int integ_lo, integ_hi;  /* the integrator's range */
    int integ_pinned;        /* windows the integrator sat unmoved at the far end of its range, 3 or more in a row (a limit) */
    double fb_hz, ppm;       /* settled: the mean feedback, Hz, and so its clock against 48 kHz, ppm (0: not known) */
} PrTune;
/* from n windows in order */
void pr_tune_analyze(const PrTuneWin *w, int n, PrTune *t);

typedef struct {
    int state;               /* 0 not asked (not a bluebox), 1 read, -1 asked and not read (why) */
    char why[96];
    int n;                   /* snapshots taken */
    uint32_t first[PB_COUNT], last[PB_COUNT]; /* the first (its peaks reset by it) and the last */
    uint64_t acc[PB_COUNT];  /* each count's growth, added up a read at a time: the cycle sums wrap every ~10 s, and
                              * the silent blocks and the window counts start again every 1.6 s */
    int play_lo, play_hi, cap_lo, cap_hi; /* the rings' fills, frames, as sampled */
    double fb_lo, fb_hi;     /* the feedback it sends, Hz, as sampled */
    /* the dropouts the Brick saw, against when the bluebox lost packets (pr_bbm_order) */
    int drops, lost_before, lost_after, lost_none;
    /* playback packets the Brick didn't send at least 0.3 s from any dropout (pr_bbm_alone): each one ~1 ms of
     * silence, a click in a run that may show no xrun at all */
    long skips_alone;
    char csv[200];           /* every read and every dropout, in time order (the run's timeline), if written */
    PrTune tune;             /* (0.7.5) its 1.6 s windows, analysed (tune.nwin 0: none seen) */
    char wcsv[200];          /* the windows, one a line, if written */
} PrBbm;
/* a raw reply: checked (magic, layout 1, length) and copied into w. 0, or -1 with why */
int pr_bbm_parse(const uint8_t *buf, int n, uint32_t *w, char *why, size_t wn);
/* a snapshot taken during the run */
void pr_bbm_add(PrBbm *b, const uint32_t *w);
/* what the run did to it, first to last snapshot */
typedef struct {
    double secs;             /* between the two */
    unsigned out_drops, out_missed, silent; /* playback packets dropped (ring full), missed; engine blocks played silent */
    unsigned cap_drop_frames, cap_missed, trims, fb_missed;
    int play_min, play_max;  /* its playback ring's low and high, frames (-1: no 1.6 s window ended) */
    int cap_min, cap_max;
    double load_pct;         /* its audio engine's busy time against the time between blocks */
    double busy_peak_us, gap_peak_us, mhz;
    double fb_hz;            /* the feedback it last sent */
} PrBbmSum;
int pr_bbm_sum(const PrBbm *b, PrBbmSum *s); /* 0 if there's nothing (fewer than 2 snapshots) */
/* the packets it lost so far (playback and capture packets missed, capture writes dropped, feedback reads missed):
 * what the timeline compares the dropouts against */
uint64_t pr_bbm_lost(const PrBbm *b);
/* which came first. Reads: n of them, at rt[] (s from the run's start), with the losses so far at each (lost[]).
 * Dropouts the Brick saw: m of them, each from start[] (s); those within 0.3 s of one another are one. Each is:
 * before (the losses grew in the 0.3 s before it began: packets already going missing on the USB, which is
 * nearly always the Brick's driver not sending or collecting one in time; the bluebox's engine never stalls),
 * after (they grew only in the 0.3 s after: the Brick first, the bluebox starved), or none. Returns the
 * dropouts counted. Reads come a 0.1 s apart: what's said is to that */
int pr_bbm_order(const double *rt, const uint64_t *lost, int n, const double *start, int m, int *before, int *after, int *none);
/* how much a count (v[], at each read) grew between reads with no dropout (start[], m) within 0.3 s of them */
uint64_t pr_bbm_alone(const double *rt, const uint64_t *v, int n, const double *start, int m);
/* the report's lines for it (indented 3), nothing if not asked */
void pr_bbm_text(PrBuf *out, const PrBbm *b);
/* a run's windows, for the report (indented 5), nothing if none */
void pr_tune_text(PrBuf *out, const PrTune *t);

/* ---------------------------------------------------------------- /proc/asound/cardN/streamM */
/* the playback side's momentary rate, Hz (from its "Momentary freq" line, exact: the 16.16 frames a packet),
 * and its feedback format; 0 when not running or not there. full_speed: a packet a ms, else 8 */
double pr_stream_freq(const char *text, int full_speed, char *fmt, size_t fn);

/* ---------------------------------------------------------------- a run */
#define PR_PHASE_CABLE 1 /* PrRun.phase of the cable check */
enum { PR_WAIT, PR_RUNNING, PR_DONE, PR_FAILED, PR_TIMEOUT, PR_HUNG, PR_SKIPPED, PR_FROZE_BEFORE };
const char *pr_state_name(int st);
typedef struct {
    /* asked (the parent) */
    char card[32];
    int cardnum, driver;     /* driver: 0 built-in, 1 the newer (snd-usb-audio-bk) */
    int way, rate, frames, periods, secs;
    int ch_in, ch_out;       /* the interface's channels at this rate (0 in: playback only) */
    int pcm_in, pcm_out;     /* the ALSA PCM device each way (0 the first) */
    int risky;               /* below a full-speed interface's packet: run last, only when allowed */
    int loop;                /* 1: a cable loop is there: clicks sent and timed */
    float min_thr;
    int phase;               /* which part of the matrix */
    int prio;                /* the audio thread's real-time priority (as the apps': 80, 90 under the audio mode) */
    int debug;               /* the newer driver's debug messages on during it (a diagnosis of a failed start) */
    int rejected;            /* ran clean, but not when confirmed (run long): no longer a choice */
    char via[8];             /* (0.7.2) how it's connected: "direct", "hub" ("" not known): part of the run's key */
    /* what happened (the run's own process, live) */
    volatile int state;
    char err[240];
    volatile double elapsed;
    double open_ms, stop_ms;
    int got_frames, native, linked, resampling, lowlat;
    char lowlat_why[256];
    volatile unsigned xruns, periods_done;
    unsigned periods_expected;
    double gap_max_ms;
    unsigned late;           /* callbacks more than 1.5 periods after the last */
    int held_out, held_in;
    double est_ms;           /* what the streams hold, plus a period: the round trip less the converters */
    int sent, found;
    double lat_min, lat_med, lat_max;
    float noise, peak;
    char kmsg[1536];         /* the kernel's messages during the run (the parent) */
    int kmsg_lines;
    /* the interface's own side, sampled while it runs (the firmware's figures) */
    int full_speed;          /* (asked) a packet a millisecond, not 8 */
    int deep;                /* (asked) the firmware test: the USB schedule and packets too */
    int fb_n;                /* samples of the playback rate the driver follows (its feedback), /proc's stream0 */
    double fb_min, fb_max, fb_mean, fb_sd; /* Hz */
    char fb_fmt[16];         /* the feedback's format, as the driver read it: "10.14" */
    double ppm;              /* the frames the callbacks got against the Brick's clock: the interface's clock, ppm (0: not known) */
    double ppm_secs;         /* over how long */
    unsigned xruns_start;    /* of xruns, those in the first half second (the streams settling, as for the gaps): the
                              * high-speed interfaces' first start often has one (the MCHStreamer, the MixPre-6 II's
                              * USB 2 mode), and the run goes on as if it hadn't: not counted against it */
    int nev;                 /* dropouts and stalls, in time order (up to PR_EVENTS kept) */
    unsigned nev_all;
    float ev_t[32], ev_ms[32]; /* when (s from the start), and how long the gap was (ms; 0 for an xrun seen by count) */
    char ev_kind[32];        /* 'x' an xrun, 'g' a callback gap over two periods */
    unsigned sd_reads, sd_writes, sd_busy_ms; /* the microSD (mmcblk0) during the run: reads, writes, ms with I/O going; sd_ok 0: not read */
    int sd_ok;
    char sched[1024];        /* the host controller's periodic schedule / bandwidth (debugfs), mid-run */
    PrUsbmon mon;            /* a second and a half of the interface's packets (usbmon), mid-run */
    PrBbm bbm;               /* a bluebox's own counters, read every 100 ms (with its metrics add-on) */
    int tune_part;           /* (0.7.5) the bluebox tuning test's part: 1 a stream start, 2 the long hold, 3 a host buffer size (0 none) */
    /* (0.7.5) MIDI clock beside the audio, on the interface's own MIDI port (PrOptions.midi): what it costs the audio */
    int midi;                /* (asked) bit 0: read what the interface sends (clock counted); bit 1: send clock (120 BPM, START first) */
    char midi_err[96];       /* why not ("" fine) */
    unsigned midi_in_clocks, midi_in_bytes, midi_out_clocks, midi_out_late; /* out late: a clock sent over 2 ms after its time */
    double midi_in_bpm;      /* the tempo of the clock it sent, from the clocks' spacing (0: none) */
    double midi_in_gap_max;  /* the longest gap between two clocks it sent, ms */
    /* (0.7.5) what a stall is, with MIDI clock on: two threads above the audio's priority that wake every ms, one on
     * the audio's core (3), one on the USB interrupt's (hb_core[1]): if they wake on time through an audio gap, the cores were
     * free and the USB transfers came back late; if they stall too, a core was held (an interrupt, the kernel) */
    int hb_on;
    float hb_max[2];         /* [core 3, core 2]: the longest a wake came late, ms */
    int hb_n[2];             /* wakes over 10 ms late */
    float hb_t[2][16], hb_ms[2][16]; /* the first 16: when (s), how late (ms) */
    char stall_trace[200];   /* the USB transfers (usbmon) around each audio gap, if written */
    int stall_dumps;
    char stall_why[64];      /* why there is no trace ("" none asked, or written) */
    int hb_core[2];          /* the cores the wakes ran on: the audio's, and the one the USB interrupt was set to at the start */
    int irq_ncpu;            /* the USB controller's interrupts in the run, per core (irq_ncpu 0: not found) */
    unsigned irq_n[8];
    /* (0.7.5) the newer driver's own record of its transfers (its trace parameter): per endpoint, over the run and
     * around each gap, when each transfer came back */
    char urb_why[64];        /* why there is none ("" there is, or not the newer driver) */
    char urb_file[200];      /* every transfer around each gap, if written */
    unsigned urb_n, urb_lost; /* events read; lost (the driver's record written over before they were read) */
    int urb_neps;
    struct {
        unsigned char ep;
        unsigned back, fails, bad;    /* came back; submits refused; came back with an error status or bad packets */
        float wait_max_ms, wait_at;   /* the longest between two coming back, and when it began (s) */
    } urb_ep[8];
    int urb_ngaps;
    char urb_gap[6][240];    /* the first gaps: each endpoint's silence across it */
} PrRun;
#define PR_EVENTS 32
/* the key the journal knows a run by: "desktop|new|plughw linked|48000|64x2", with how it's connected when known:
 * "desktop@hub|new|..." (a hub and a direct connection are different paths: never compared as one) */
void pr_run_key(const PrRun *r, char *out, size_t n);
/* ran clean: started, no xrun past the first half second, every period in (to 0.2 %), with a loop most clicks found, and (a bluebox with its
 * metrics add-on) nothing lost on the bluebox's side either */
int pr_clean(const PrRun *r);
/* the period it ran at: the one ALSA gave (got_frames) where it differs from the one asked */
int pr_frames(const PrRun *r);
/* the period A writes in the apps' audio.txt (0.7.3): pr_frames where the apps take it (uadev.h: uad_valid_buffer),
 * else the one asked (the Probe asks only for sizes they take), else the least they take above it */
int pr_app_frames(const PrRun *r);
/* the latency it's judged by, ms: the measured round trip with a loop, else the estimate */
double pr_score(const PrRun *r);
/* of runs[0..n) with the given driver (-1 any), way (0 any) and rate (0 any): the best clean one (the least latency; on a
 * tie, fewer late callbacks, then the bigger buffer), and a safer one: the next bigger buffer or a period more
 * that also ran clean (else the best itself). -1 if none ran clean */
int pr_pick(const PrRun *runs, int n, int driver, int way, int rate, int *safer);

/* the dropouts and stalls: regular? 1 if there are 3 or more and their spacing is steady (within 15 %): the period
 * in s; else 0. *mean_gap: the gaps' mean, ms (0 for none) */
int pr_events_period(const PrRun *r, double *period, double *mean_gap);
/* the fixed delay: the measured round trip less what the host's buffers held, over the clean measured runs of
 * runs[0..n) on driver (-1 any): the median and range, ms. The number of runs it's from (0: none) */
int pr_fixed_delay(const PrRun *runs, int n, int driver, double *med, double *mn, double *mx);

/* ---------------------------------------------------------------- how it's connected (0.7.2) */
/* from the USB device's sysfs name ("1-1.2": bus 1, a hub's port 2 on the root port 1), its speed and its root
 * hub's ("12", "480"), and the hub it's on (its "vvvv:pppp" and product, its speed; NULL when on a root port):
 * via "direct" or "hub", and a line saying so ("through the hub 1da0:2188 'USB2.0 Hub' (high speed): its full-speed
 * packets go through the hub's translator, on the high-speed controller") */
void pr_usb_path(const char *devname, const char *speed, const char *root_speed, const char *hub_id, const char *hub_name,
                 const char *hub_speed, char *via, size_t vn, char *line, size_t ln);

/* ---------------------------------------------------------------- the journal */
/* the lines: "start <key>" before a run, "end <key> <state>" after. Given the journal's text, the keys started
 * and never ended (the Brick froze, or the probe was killed, during them), or ended stuck in the kernel (state
 * PR_HUNG: the Brick needed restarting), up to max, each n long */
int pr_journal_unfinished(const char *text, char keys[][160], int max);
/* 1 when one of the journal's unfinished (or stuck) runs is on this card and driver, at a size of at least one
 * USB packet: that driver froze the Brick with the card (a risky size below a packet doesn't count) */
int pr_froze_driver(char keys[][160], int n, const char *card, int driver);

/* ---------------------------------------------------------------- an app's audio.txt */
/* text (an audio.txt, possibly empty) with auto@<card>=frames set (AUTO starts there), a buffer@<card> that
 * is there set to frames too, and periods3@<card>=frames when three periods are needed (else it's removed,
 * for that card). The rest as it was. Returns the length written to out (cut at n-1) */
/* card's lines in an app's audio.txt set to the probe's choice: by key (its USB identity, "0926:0206"; NULL or "":
 * the card id), its older lines by card id moved to it; driver (-1 not said, 0 built-in, 1 newer) and usbcfg (0 not
 * said) for it alone */
size_t pr_apply_settings(const char *text, const char *card, const char *key, int frames, int periods, int driver, int usbcfg, char *out,
                         size_t n);
/* the same on an app's audio.txt, saved whole or not at all: 1 saved, 0 there is none, -1 not saved (errno), the file as
 * it was */
int pr_apply_file(const char *path, const char *card, const char *key, int frames, int periods, int driver, int usbcfg);
