/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The sound and the sums of the Probe's tools (pr_tools.h): the test signals, the meters, the patch check and the
 * MIDI monitor's lines. No device, no thread, no file: tests/test_tone.c runs all of it. */
#pragma once
#include <stdint.h>

#define PT_MAXCH 32

/* ---------------------------------------------------------------- the test signals */
enum { PT_SIG_ID, PT_SIG_SINE, PT_SIG_PINK, PT_SIG_SWEEP, PT_NSIG };
/* where: 1 .. ch one output, or */
enum { PT_ALL = -1, PT_WALK = 0 };
#define PT_LEVEL_MIN (-60)
#define PT_LEVEL_MAX (-6)
#define PT_LEVEL_START (-40) /* quiet: speakers or headphones may be on the outputs */

typedef struct {
    int on, sig, where, hz, level; /* level: the peak, dB below full scale (noise: as loud as the sine) */
} PtCtl;

typedef struct {
    int rate, ch;
    PtCtl now;      /* what's playing: a change fades it out first, so nothing clicks */
    int walk;       /* the output it's on, 0 first */
    float env, amp; /* the fade, and the level */
    int64_t pos;    /* frames since this output (or signal) began */
    double ph;
    uint32_t rnd;
    double pk[7];
} PtGen;

void pt_gen_init(PtGen *g, int rate, int ch);
/* a block of ch interleaved. The output it's on (1 ..), PT_ALL, or -2: nothing (off, or fading) */
int pt_gen_block(PtGen *g, const PtCtl *c, float *out, int frames);
/* the channel number as beeps, low ones for tens and high ones for units: its length, s, and the sound at t */
double pt_id_secs(int n);
double pt_id_at(int n, double t);

/* ---------------------------------------------------------------- the meters */
typedef struct {
    float peak, rms, dc; /* the last window's */
    float hold;          /* the highest since reset */
    unsigned clips;      /* samples at full scale since reset */
} PtLevel;
typedef struct {
    int ch, n;
    float pk[PT_MAXCH];
    double sq[PT_MAXCH], sum[PT_MAXCH];
} PtMeter;
void pt_meter_init(PtMeter *m, int ch);
/* in, added to the window; once it has at least want frames, put in l (ch of them) and a new one begun: 1 then */
int pt_meter_block(PtMeter *m, const float *in, int frames, int want, PtLevel *l);
double pt_db(double v); /* 20 log10, -140 at the least */

/* ---------------------------------------------------------------- the patch check
 * Each output in turn sends a short chirp (when it comes back: the round trip, and which way up), then a second of
 * 1 kHz less its fades (how loud, and how clean); every input is recorded meanwhile, and looked at once it's over */
typedef struct {
    int on;         /* the output comes back here */
    float gain;     /* dB, against what was sent */
    float nd;       /* noise and distortion, dB below the tone */
    float ms;       /* the round trip; -1 not clear */
    int pol;        /* 1 the right way up, -1 upside down, 0 not clear */
    int clip;
} PtLink;
int pt_slot_frames(int rate);                     /* one output's turn */
float pt_slot_at(int rate, int64_t pos, float amp);
/* the first turn, nothing sent: each input's level at 1 kHz (tone) and in all (rms) */
void pt_patch_quiet(const float *rec, int ch, int rate, float *tone, float *rms);
/* an output's turn, amp sent: rec has pt_slot_frames of ch interleaved. How many inputs it's on */
int pt_patch_look(const float *rec, int ch, int rate, float amp, const float *quiet_tone, PtLink *l);

/* ---------------------------------------------------------------- the clock check and the long run
 * A 1 kHz tone goes out on every output for minutes. Each input it comes back on is watched for clicks (a sample the
 * two before it don't lead to) and slips (the tone jumps along by whole samples: a frame lost or played twice, as two
 * clocks that don't agree make), and for the tone's pitch: off, the two ends run on different clocks */
typedef struct {
    int state;           /* 0 no tone here, 1 the tone's back */
    double x1, x2, rr;   /* the last two samples; the usual size (squared) of what they don't foretell */
    double si, co, ph, dph, amp; /* the block going; the last block's phase, its usual step a block, level */
    int warm, hush;      /* blocks until it's judged; after an event, blocks not judged */
    int spike;           /* a click in this block */
    double slip0;
    unsigned clicks, slips;
    double ppm;          /* the tone's pitch against what was sent */
    double pp_sum; unsigned pp_n;
} PtWatchCh;
typedef struct {
    int rate, ch, n, block, quiet;
    float amp;
    double w, k;
    int64_t pos;
    PtWatchCh c[PT_MAXCH];
} PtWatch;
typedef struct { int ch; char kind; float val; } PtFault; /* 'c' click; 's' slip, val samples; 'l' the tone gone */
void pt_watch_init(PtWatch *w, int rate, int ch, float amp);
/* in (NULL: silence sent only) is this block's, out the tone for the same frames, on every output. The faults found,
 * up to max. pt_watch_skip: a dropout, or frames put in by brickio: the next half second isn't judged */
void pt_watch_out(PtWatch *w, float *out, int ch_out, int frames);
int pt_watch_in(PtWatch *w, const float *in, int frames, PtFault *f, int max);
void pt_watch_skip(PtWatch *w);

/* the rate a clock runs at: frames against time, a straight line through them */
typedef struct { double n, mt, mf, ctt, ctf, t0, f0; } PtRate;
void pt_rate_add(PtRate *r, double t, double frames);
double pt_rate_hz(const PtRate *r, double min_s); /* 0 until min_s of it */

/* ---------------------------------------------------------------- a WAV file's head: 24-bit, ch channels, data_bytes
 * of sound (68 bytes, WAVE_FORMAT_EXTENSIBLE: any number of channels) */
#define PT_WAV_HEAD 68
void pt_wav_head(uint8_t *h, int ch, int rate, uint32_t data_bytes);
void pt_wav_24(const float *in, uint8_t *out, int samples);

/* ---------------------------------------------------------------- the MIDI monitor */
typedef struct {
    uint8_t st, d[2];
    int nd, sysex; /* sysex: bytes so far, 0 none */
    unsigned clocks, msgs;
    uint64_t first, last; /* the clock's times, ns */
    double bpm;
} PtMidi;
/* a byte in, at t ns. 1: line has a message in words (the clock isn't one: it's counted) */
int pt_midi_byte(PtMidi *m, uint8_t b, uint64_t t, char *line, int n);
