/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's engine (part of brickio's probe/): what is plugged in, and how well each way of running it
 * works, run by brickio's own audio path (duplex.c) exactly as the apps run it.
 *
 *   1. Inventory: the Brick (kernel, processor, idle states, real-time limits, PipeWire, USB controllers
 *      and their interrupts, the newer driver and its settings) and each USB audio interface: its USB
 *      descriptors decoded (UAC 1 / 2, clocking, sync, feedback, terminals, controls, MIDI jacks), its
 *      speed, the driver each interface is on, ALSA's stream files, what ALSA accepts each way (formats,
 *      channels, rates, period and buffer sizes, flags), its mixer controls and values, MIDI ports
 *   2. A cable check: a click out, looked for coming back in (a cable from output 1 to input 1)
 *   3. The matrix, each run in its own process (a hang or a crash takes only that), timed out, with the
 *      kernel's messages captured around it and a journal written before and after it:
 *        ways      hw: and plughw, linked and not, at 128 frames
 *        sizes     the way the apps take, 512 down to 32 frames, 2 and 3 periods
 *        rates     44.1 / 48 / 96 kHz, as the interface runs them (44.1 converted by ALSA where it can't)
 *        drivers   the same on the other driver (the built-in one, or the newer one)
 *        confirm   the best, run long
 *        risky     below a full-speed interface's packet (32 frames): only when allowed, and last
 *   4. The report: everything above, each run's figures, what was found, and the setting to use
 *
 * The engine is stepped (pr_step) from the app's frame loop or the command line's; it never blocks for
 * long. Root is needed for the driver and the audio mode; without it those parts are passed over. */
#pragma once
#include "pr_analyze.h"

#define PR_MAXCARDS 8
/* (PR_PHASE_CABLE: pr_analyze.h) */

typedef struct {
    char id[32], name[96];
    int num;                 /* ALSA's card number (changes when the driver does) */
    int usb, full_speed;
    char speed[16];          /* "12" (full), "480" (high), from sysfs */
    char usbdir[4096];       /* the USB device's sysfs directory */
    char product[96];
    int has_play, has_cap;
    char busy[2][160];       /* [output, input]: in use by another program when looked at (who, if found); "" free */
    int ch_out, ch_in;
    int rate_ok[6];          /* 44100, 48000, 88200, 96000, 176400, 192000: the hardware runs it */
    int driver;              /* 1: on the newer driver, 0 the built-in one, -1 not USB */
    int midi_ports;
    PrUsbSum sum;
    /* new in 0.7 */
    char key[24];            /* its identity in the apps' audio.txt: USB vendor:product ("0926:0206") */
    int cfg_active;          /* the USB configuration in use (bConfigurationValue; 0 unknown) */
    int cfg_more, cfg_more_uac, cfg_more_in, cfg_more_out; /* one with more channels (0: none), what it offers */
    int cfg_switched;        /* 1: moved to cfg_active by the probe (PrOptions.more_channels), put back at the end */
    int pcm_out, pcm_in;     /* the ALSA PCM device each way with the most channels (uadev.h; 0 the first) */
    /* new in 0.7.2 */
    char via[8];             /* "direct" or "hub": part of each run's key (pr_run_key) */
    char path[240];          /* how it's connected, a line for the report (pr_usb_path) */
} PrCard;

typedef struct {
    int quick;               /* 1: short runs (about 4 minutes); 0: the full matrix (about 12) */
    int risky;               /* 1: run what may freeze the Brick too (last, journal first) */
    int drivers;             /* 1: compare the two drivers (the newer driver must be there) */
    int quiet;               /* 1: no clicks out at all (no cable check, no measured latency) */
    int keep_wifi;           /* 1: Wi-Fi left on (a probe run over SSH) */
    int keep_pipewire;       /* 1: an interface PipeWire holds is left to it (not asked to let go for the test) */
    const char *card;        /* only this card (its ALSA id), or NULL: every USB audio interface */
    const char *dir;         /* where reports and the journal go */
    const char *ko;          /* the newer driver's module, or NULL: looked for */
    int secs;                /* each run's length (0: by quick) */
    int firmware;            /* 1: the firmware test, not the matrix: the settings that matter, longer, on both drivers,
                              * with the interface's feedback, clock, stalls, USB schedule and packets; labelled from
                              * firmware.txt (beside the reports) and compared with the last firmware test */
    int more_channels;       /* 1 (0.7): an interface with a USB configuration offering more channels is moved to it
                              * for the test (the MixPre-6 II: USB Audio 2.0, 8 in / 4 out), and put back after */
    int bbtune;              /* 1 (0.7.5): the bluebox tuning test (a bluebox with the metrics add-on): stream starts, a
                              * long hold and three host buffer sizes, on the driver it's on, read through its 1.6 s
                              * windows; the report says what each firmware setting it measures could be (not the matrix) */
    int midi;                /* (0.7.5) MIDI clock on the interface's MIDI port during each run: 0 none, 1 read what it sends, 2 send
                              * clock at 120 BPM, 3 both (a bluebox synced to the Brick and the Brick to it) */
    int midi_urbs;           /* (0.7.5) the newer driver's MIDI input transfers kept queued (its midi_in_urbs, 1-7; 0: as
                              * it is, 7): fewer, to see whether the stalls with MIDI open go */
    int lowlat_off;          /* (0.7.5) the newer driver without low-latency playback (its lowlatency parameter off for
                              * the probe, back on after): its usual path, a fuller queue of transfers */
} PrOptions;

typedef struct PrEngine PrEngine;
PrEngine *pr_new(const PrOptions *o);
void pr_free_engine(PrEngine *e);
/* the inventory (cards, their capabilities, the system): call first. The number of USB audio cards */
int pr_inventory(PrEngine *e);
/* the interfaces the probe moved to another USB configuration (more_channels), put back as they were: at the end */
void pr_usb_restore(void);
const PrCard *pr_cards(const PrEngine *e, int *n);
const char *pr_inventory_text(const PrEngine *e);
/* the journal's runs from a probe that never ended them (the Brick froze or the probe was killed during
 * them): they're skipped, and the report names them. pr_forget clears the journal */
int pr_unfinished(const PrEngine *e, char keys[][160], int max);
void pr_forget(PrEngine *e);
/* the test: start, then step it (every 20-100 ms) until it returns 0. pr_stop: end after the run going */
void pr_start(PrEngine *e);
int pr_step(PrEngine *e);
void pr_stop(PrEngine *e);
int pr_running(const PrEngine *e);
/* what it's doing, for the screen: the phase, the run (live), how far through */
const char *pr_phase(const PrEngine *e);
const PrRun *pr_live(const PrEngine *e);
const PrRun *pr_runs(const PrEngine *e, int *n);
double pr_progress(const PrEngine *e); /* 0..1 */
/* the finding, once done: lines for the screen, and the report's path */
const char *pr_summary(const PrEngine *e);
const char *pr_report_path(const PrEngine *e);
/* the choice for the card tested (-1: none): its card id, frames, periods, driver (1 new) */
int pr_choice(const PrEngine *e, char *card, int n, int *frames, int *periods, int *driver);
/* writes the choice into every app's audio.txt found (MustardOS's application folders, and dirs): the
 * number of files changed; note says which */
int pr_apply(const PrEngine *e, const char *const *dirs, int ndirs, char *note, int n);

/* the run's own process: brickio-probe --run <file> (the engine starts it) */
int pr_child_main(const char *path);
