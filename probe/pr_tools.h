/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Probe's tools for any interface (new in 0.9.7): beside its test, which finds the best setting, these answer
 * "which output is this", "does anything arrive on input 6", "is it patched right", "do the clocks agree".
 *
 *   METERS   every input of every interface at once (each its own process), nothing sent out
 *   TONE     a test signal to one output, each in turn or all, with the same interface's inputs metered
 *   PATCH    the loopback check: each output in turn sent out, looked for on every input: where it's patched, level,
 *            polarity, round trip, noise and distortion
 *   WATCH    the clock check (minutes) and the long run (up to hours): dropouts, clicks and slips with their times, the
 *            clock's rate and whether its source stays locked, written to a report as they happen
 *   RECORD   every input into one WAV file
 *   MIDI     what every MIDI port sends, in words; a test note and a clock out
 *
 * An iPad on the bottom port (src/uaipad.h) is one more interface, one direction at a time as the port allows: TONE (the
 * iPad records the Brick), or METERS and RECORD (the Brick hears the iPad). Never PATCH or WATCH, which need both.
 *
 * As the test's runs, each works in a process of its own (brickio-probe --tool-run <file>): a driver that hangs or a crash
 * takes only that, and a tone can't outlive the Probe. The two share PtShm. */
#pragma once
#include "pr_engine.h"
#include "pr_tone.h"

enum { PT_METERS, PT_TONE, PT_PATCH, PT_WATCH, PT_RECORD, PT_MIDI };
enum { PT_STARTING, PT_GOING, PT_ENDED, PT_FAILED };
#define PT_LINES 64
#define PT_PORTS 16
#define PT_EVS 32

typedef struct {
    /* what to do, set by the Probe before it starts */
    int mode, ipad;             /* ipad: its channels, 0 not the iPad */
    char card[32], name[96], key[24];
    int cardnum, pcm_out, pcm_in, ch_out, ch_in, rate;
    int frames, periods;        /* the buffer (0: a safe one) */
    int secs;                   /* WATCH, RECORD: how long */
    int keep_wifi;              /* 1: Wi-Fi left on (over SSH) */
    char file[400];             /* WATCH: its report; RECORD: the WAV */
    /* the controls, while it goes */
    volatile int stop, reset, on, sig, where, hz, level;
    volatile int note_req, note_port, clock_out;
    /* how it goes */
    volatile int state;
    char err[240], note[160];   /* note: something to know, though it goes */
    volatile int way, native, resampling, out_ok, in_ok;
    volatile int port;          /* the iPad: 0 not set up, 1 waiting for it, 2 connected */
    volatile unsigned xruns;
    volatile double hz_now;     /* the rate its clock really runs at, against the Brick's (0: not known yet) */
    char clock[32];             /* its clock source, where it has more than one */
    volatile int locked;        /* 1, 0 not, -1 not said */
    volatile int out_now;       /* the output playing (pt_gen_block) */
    volatile unsigned seq;      /* the meters' windows so far */
    PtLevel in[PT_MAXCH];
    volatile double elapsed;
    /* WATCH */
    volatile double hz_lo, hz_hi; /* the rate over 10 s, at its lowest and highest */
    volatile unsigned faults, unlocks, added; /* clicks and slips; the clock source lost; frames brickio put in */
    struct { int tone; unsigned clicks, slips; float ppm; } watch[PT_MAXCH];
    volatile unsigned nev;
    char ev[PT_EVS][100];       /* the last ones, in words */
    /* PATCH */
    volatile int done;          /* outputs looked at */
    float quiet[PT_MAXCH];      /* each input with nothing sent, rms */
    PtLink link[PT_MAXCH][PT_MAXCH]; /* [output][input] */
    unsigned char shaky[PT_MAXCH];   /* a dropout in that output's turn, twice */
    /* MIDI */
    volatile int nports;
    char ports[PT_PORTS][40];
    double bpm[PT_PORTS];
    unsigned msgs[PT_PORTS], clocks[PT_PORTS];
    volatile unsigned nlines;
    char line[PT_LINES][100];
} PtShm;

typedef struct {
    PtShm *s; /* NULL: not started */
    int pid;
    char path[96];
} PtTool;

/* c at rate: the channels and PCM devices it has there (as the test's runs use), into s with who it is */
void pt_setup(PtShm *s, int mode, const PrCard *c, int rate);
/* start with what w says (the first part of PtShm). 0, or -1: w->err says why */
int pt_start(PtTool *t, PtShm *w);
/* 1 while it goes; once it has ended, state and err are the last word */
int pt_poll(PtTool *t);
/* end it (up to 3 s, then killed), the iPad's port given back as it was. t->s stays readable until pt_free */
void pt_stop(PtTool *t);
void pt_free(PtTool *t);
/* 1 if this Brick can be a USB device for an iPad (the two modules beside the Probe) */
int pt_ipad_there(void);
/* c's clock source, where it has more than one: how many (0: one clock, nothing to choose), the one in use into o ("ADAT,
 * locked"), moved step sources on first (0: only looked at). With no tool going on it: a clock changed under a stream stops it */
int pt_clock(const PrCard *c, int step, char *o, int n);
/* c in short, for the screen: what it is, its channels at each rate, formats, clocks, MIDI */
void pt_info_text(const PrCard *c, PrBuf *b);
/* a name for a file in dir/sub (made if it isn't there): <card>-<what>-<date>.<ext> */
void pt_file(char *o, int n, const char *dir, const char *sub, const char *card, const char *what, const char *ext);
/* the patch check's result in words, and the same in reports/ (path: the file, "" not saved) */
void pt_patch_text(const PtShm *s, PrBuf *b);
void pt_patch_save(const PtShm *s, const char *dir, char *path, int n);
const char *pt_sig_name(int sig);
int pt_child_main(const char *path);
