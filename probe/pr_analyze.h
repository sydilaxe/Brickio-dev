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

/* ---------------------------------------------------------------- /proc/asound/cardN/streamM */
/* the playback side's momentary rate, Hz (from its "Momentary freq" line, exact: the 16.16 frames a packet),
 * and its feedback format; 0 when not running or not there. full_speed: a packet a ms, else 8 */
double pr_stream_freq(const char *text, int full_speed, char *fmt, size_t fn);

/* ---------------------------------------------------------------- a run */
enum { PR_WAIT, PR_RUNNING, PR_DONE, PR_FAILED, PR_TIMEOUT, PR_HUNG, PR_SKIPPED, PR_FROZE_BEFORE };
const char *pr_state_name(int st);
typedef struct {
    /* asked (the parent) */
    char card[32];
    int cardnum, driver;     /* driver: 0 built-in, 1 the newer (snd-usb-audio-bk) */
    int way, rate, frames, periods, secs;
    int ch_in, ch_out;       /* the interface's channels (0 in: playback only) */
    int risky;               /* below a full-speed interface's packet: run last, only when allowed */
    int loop;                /* 1: a cable loop is there: clicks sent and timed */
    float min_thr;
    int phase;               /* which part of the matrix */
    int prio;                /* the audio thread's real-time priority (as the apps': 80, 90 under the audio mode) */
    int debug;               /* the newer driver's debug messages on during it (a diagnosis of a failed start) */
    int rejected;            /* ran clean, but not when confirmed (run long): no longer a choice */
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
    int nev;                 /* dropouts and stalls, in time order (up to PR_EVENTS kept) */
    unsigned nev_all;
    float ev_t[32], ev_ms[32]; /* when (s from the start), and how long the gap was (ms; 0 for an xrun seen by count) */
    char ev_kind[32];        /* 'x' an xrun, 'g' a callback gap over two periods */
    char sched[1024];        /* the host controller's periodic schedule / bandwidth (debugfs), mid-run */
    PrUsbmon mon;            /* a second and a half of the interface's packets (usbmon), mid-run */
} PrRun;
#define PR_EVENTS 32
/* the key the journal knows a run by: "desktop|new|plughw linked|48000|64x2" */
void pr_run_key(const PrRun *r, char *out, size_t n);
/* ran clean: started, no xrun, every period in (to 0.2 %), and with a loop, most clicks found */
int pr_clean(const PrRun *r);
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
size_t pr_apply_settings(const char *text, const char *card, int frames, int periods, char *out, size_t n);
