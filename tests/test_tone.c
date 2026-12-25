/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The sound and the sums of the Probe's tools (probe/pr_tone.h): each test signal's level, output and edges; the
 * loopback check on made-up patches; the clock check against slips and clicks put in; the WAV head; MIDI in words. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../probe/pr_tone.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define PI 3.141592653589793

static uint32_t rs = 1;
static double rnd(void) { rs = rs * 1664525u + 1013904223u; return (double)(int32_t)rs / 2147483648.0; }

/* the generator for secs: the peak and rms of each output, the largest step between two samples */
static float pk[8], step_[8];
static double rms[8];
static void play(PtGen *g, PtCtl c, double secs)
{
    static float b[256 * 8], last[8];
    long n = 0;
    memset(pk, 0, sizeof pk), memset(step_, 0, sizeof step_), memset(rms, 0, sizeof rms), memset(last, 0, sizeof last);
    for (; n < secs * g->rate; n += 256) {
        pt_gen_block(g, &c, b, 256);
        for (int i = 0; i < 256; i++)
            for (int k = 0; k < g->ch; k++) {
                const float v = b[i * g->ch + k], d = fabsf(v - last[k]);
                if (fabsf(v) > pk[k]) pk[k] = fabsf(v);
                if ((n || i) && d > step_[k]) step_[k] = d;
                rms[k] += (double)v * v, last[k] = v;
            }
    }
    for (int k = 0; k < g->ch; k++) rms[k] = sqrt(rms[k] / (double)n);
}

static void signals(void)
{
    PtGen g;
    for (int rate = 44100; rate <= 192000; rate = rate == 44100 ? 48000 : rate * 2) {
        pt_gen_init(&g, rate, 8);
        play(&g, (PtCtl){.on = 0, .sig = PT_SIG_SINE, .where = 3, .hz = 1000, .level = -20}, 0.5);
        for (int k = 0; k < 8; k++) CHECK(pk[k] == 0, "off is silent");
        play(&g, (PtCtl){.on = 1, .sig = PT_SIG_SINE, .where = 3, .hz = 1000, .level = -20}, 1);
        for (int k = 0; k < 8; k++) CHECK(k == 2 ? fabs(pt_db(pk[k]) + 20) < 0.05 : pk[k] == 0, "%d Hz: a sine at -20 dB on output 3 alone (%d: %.2f)", rate, k + 1, pt_db(pk[k]));
        CHECK(step_[2] < 0.1 * 2 * PI * 1000 / rate * 1.1, "and no click as it starts");
        play(&g, (PtCtl){.on = 0}, 0.5);
        CHECK(step_[2] < 0.1 * 2 * PI * 1000 / rate * 1.2, "nor as it stops (%f)", step_[2]);
        play(&g, (PtCtl){.on = 1, .sig = PT_SIG_PINK, .where = PT_ALL, .level = -20}, 5);
        for (int k = 0; k < 8; k++) CHECK(fabs(pt_db(rms[k]) + 23) < 1.5, "pink noise on all, as loud as the sine (%.1f)", pt_db(rms[k]));
        pt_gen_init(&g, rate, 8);
        play(&g, (PtCtl){.on = 1, .sig = PT_SIG_SWEEP, .where = 1, .level = -20}, 11);
        CHECK(fabs(pt_db(pk[0]) + 20) < 0.1 && pk[1] == 0, "the sweep (%.2f)", pt_db(pk[0]));
    }
    /* loudest and out of range */
    pt_gen_init(&g, 48000, 2);
    play(&g, (PtCtl){.on = 1, .sig = PT_SIG_SINE, .where = 9, .hz = 440, .level = 20}, 1);
    CHECK(pt_db(pk[1]) < -5.9 && pk[0] == 0, "never louder than -6 dB, never past the last output (%.1f)", pt_db(pk[1]));
    pt_gen_init(&g, 48000, 2);
    play(&g, (PtCtl){.on = 1, .sig = PT_SIG_PINK, .where = 1, .level = -6}, 20);
    CHECK(pk[0] <= 1, "loud noise within full scale");
    /* each in turn: every output once, in order, never two */
    for (int sig = PT_SIG_ID; sig <= PT_SIG_SINE; sig++) {
        pt_gen_init(&g, 48000, 6);
        PtCtl c = {.on = 1, .sig = sig, .where = PT_WALK, .hz = 440, .level = -40};
        static float b[128 * 6];
        int order[64], n = 0;
        for (int i = 0; i < 48000 * 14 / 128; i++) {
            const int o = pt_gen_block(&g, &c, b, 128);
            for (int k = 0; k < 6; k++) for (int f = 0; f < 128; f++) if (b[f * 6 + k] != 0 && o > 0) CHECK(k + 1 == o || (k + 1) % 6 + 1 == o, "output %d while it says %d", k + 1, o);
            if (o > 0 && n < 64 && (!n || order[n - 1] != o)) order[n++] = o;
        }
        CHECK(n >= 6, "walked over %d", n);
        for (int i = 0; i < n; i++) CHECK(order[i] == i % 6 + 1, "in order (%d: %d)", i, order[i]);
    }
    /* the number in beeps: count them */
    for (int ch = 1; ch <= 32; ch++) {
        int lo = 0, hi = 0, was = 0;
        double from = 0;
        for (double t = 0; t < pt_id_secs(ch); t += 0.0005) {
            double a = 0;
            for (int k = 0; k < 10; k++) a = fmax(a, fabs(pt_id_at(ch, t + k * 0.0003)));
            if (a > 0.05 && !was) was = 1, from = t;
            else if (a <= 0.05 && was) was = 0, t - from > 0.2 ? lo++ : hi++;
        }
        CHECK(lo == ch / 10 && hi == ch % 10, "channel %d: %d low, %d high", ch, lo, hi);
    }
}

/* output o through a patch: gain (sign: polarity), delay in frames, noise; into input i of 4 */
typedef struct { int in; double gain; int delay; } Wire;
static float *turn(int rate, float amp, const Wire *w, int nw, double noise)
{
    const int n = pt_slot_frames(rate);
    float *r = calloc((size_t)n * 4, sizeof *r);
    for (int i = 0; i < n * 4; i++) r[i] = (float)(noise * rnd() + 0.001 * (i % 4 == 2)); /* (some DC on the third) */
    for (int k = 0; k < nw; k++)
        for (int i = w[k].delay; i < n && amp > 0; i++) r[i * 4 + w[k].in] += (float)(w[k].gain * pt_slot_at(rate, i - w[k].delay, amp));
    return r;
}

static void patches(void)
{
    static const int R[] = {44100, 48000, 96000, 192000};
    for (int k = 0; k < 4; k++) {
        const int rate = R[k];
        for (int level = -40; level <= -10; level += 10) {
            const float amp = powf(10, (float)level / 20);
            float qt[4], qr[4];
            PtLink l[4];
            float *q = turn(rate, 0, NULL, 0, 1e-5);
            pt_patch_quiet(q, 4, rate, qt, qr);
            CHECK(pt_db(qr[0]) < -100 && pt_db(qr[2]) < -100, "a quiet input, DC or not (%.0f %.0f)", pt_db(qr[0]), pt_db(qr[2]));
            const Wire w[] = {{0, 1, rate / 100}, {2, -0.25, rate / 5}, {3, 0.001, 50}};
            float *r = turn(rate, amp, w, 3, 1e-5);
            const int n = pt_patch_look(r, 4, rate, amp, qt, l);
            CHECK(n == 2 && l[0].on && !l[1].on && l[2].on && !l[3].on, "%d Hz %d dB: on 1 and 3, not the one 60 dB down (%d)", rate, level, n);
            CHECK(fabsf(l[0].gain) < 0.1 && fabsf(l[2].gain + 12.04f) < 0.1, "gains %.2f %.2f", l[0].gain, l[2].gain);
            CHECK(l[0].pol == 1 && l[2].pol == -1, "one the right way up, one not");
            CHECK(fabsf(l[0].ms - 10) < 0.05 && fabsf(l[2].ms - 200) < 0.05, "10 and 200 ms (%.2f %.2f)", l[0].ms, l[2].ms);
            const double nd = pt_db(1e-5 / sqrt(3)) - pt_db(amp / sqrt(2));
            CHECK(fabs(l[0].nd - nd) < 1, "noise %.1f, %.1f put in", l[0].nd, nd);
            CHECK(!l[0].clip, "not clipping");
            free(q), free(r);
        }
        /* clipped on the way in, hum on an input with nothing patched, and nothing at all */
        const Wire hot[] = {{1, 4, 480}};
        float *r = turn(rate, 0.5f, hot, 1, 0), qt[4] = {0}, qr[4];
        for (int i = 0; i < pt_slot_frames(rate) * 4; i++) r[i] = r[i] > 1 ? 1 : r[i] < -1 ? -1 : r[i];
        PtLink l[4];
        pt_patch_look(r, 4, rate, 0.5f, qt, l);
        CHECK(l[1].on && l[1].clip && l[1].nd > -20, "clipping is seen (%.0f)", l[1].nd);
        free(r);
        r = turn(rate, 0, NULL, 0, 0.001);
        for (int i = 0; i < pt_slot_frames(rate); i++) r[i * 4] += (float)(0.05 * sin(2 * PI * 1000 * i / rate));
        pt_patch_quiet(r, 4, rate, qt, qr);
        CHECK(pt_patch_look(r, 4, rate, 0.1f, qt, l) == 0, "1 kHz that's there anyway, and noise, are no cable");
        free(r);
    }
}

/* the clock check: the tone back on input 1 of 2, delayed, with things done to it */
static int nf;
static PtFault f[64];
static PtWatch w;
static void watch(int rate, float amp, double secs, double noise, double ppm, double slip_at, int slip, double click_at)
{
    static float out[256 * 2], in[256 * 2];
    float *line = calloc((size_t)(secs * rate) + 4096, sizeof *line);
    pt_watch_init(&w, rate, 2, amp);
    nf = 0;
    const long all = (long)(secs * rate);
    int off = 700;
    for (long n = 0; n + 256 <= all; n += 256) {
        pt_watch_out(&w, out, 2, 256);
        for (int i = 0; i < 256; i++) {
            line[n + i] = out[i * 2];
            if (n + i == (long)(slip_at * rate)) off -= slip;
            const double at = (double)(n + i) * (1 + ppm / 1e6) - off;
            const long a = (long)floor(at);
            double v = 0;
            if (a > 2 && a < n + i) { /* (its clock a little off: between two samples, as a sine through the four nearest) */
                const double x = at - (double)a, m1 = line[a - 1], p0 = line[a], p1 = line[a + 1], p2 = a + 2 <= n + i ? line[a + 2] : p1;
                v = ppm == 0 ? p0 : p0 + 0.5 * x * (p1 - m1 + x * (2 * m1 - 5 * p0 + 4 * p1 - p2 + x * (3 * (p0 - p1) + p2 - m1)));
            }
            if (n + i == (long)(click_at * rate)) v += amp * 0.1;
            in[i * 2] = (float)(v + noise * rnd()), in[i * 2 + 1] = (float)(noise * rnd());
        }
        nf += pt_watch_in(&w, in, 256, f + nf, 64 - nf);
    }
    free(line);
}

static void clocks(void)
{
    for (int rate = 44100; rate <= 96000; rate = rate == 44100 ? 48000 : rate * 2) {
        for (float amp = 0.01f; amp < 0.2f; amp *= 10) {
            watch(rate, amp, 30, amp * 0.003, 0, 1e9, 0, 1e9);
            CHECK(nf == 0 && w.c[0].state && !w.c[1].state, "%d Hz: 30 s of clean tone, no fault (%d), and none heard on the other input", rate, nf);
            CHECK(fabs(w.c[0].ppm) < 0.1, "at its pitch (%.3f ppm)", w.c[0].ppm);
            for (int k = 0; k < 8; k++) { /* wherever in the wave it falls */
                const double at = 5 + k * 0.000125 + 0.05 * k;
                for (int s = -1; s <= 1; s += 2) {
                    watch(rate, amp, 8, amp * 0.003, 0, at, s, 1e9);
                    CHECK(nf == 1 && f[0].kind == 's' && f[0].ch == 0 && fabsf(f[0].val - (float)s) < 0.3f, "a slip of %d found once (%d: %c %.2f)", s, nf, nf ? f[0].kind : '-', nf ? f[0].val : 0);
                }
                watch(rate, amp, 8, amp * 0.003, 0, 1e9, 0, at);
                CHECK(nf == 1 && f[0].kind == 'c', "a click found once (%d)", nf);
            }
        }
        watch(rate, 0.1f, 30, 0.0001, 40, 1e9, 0, 1e9);
        CHECK(nf == 0 && fabs(w.c[0].ppm - 40) < 1, "a clock 40 ppm off is no fault, and is told (%d, %.1f)", nf, w.c[0].ppm);
    }
    PtRate r = {0};
    for (int i = 0; i < 6000; i++) pt_rate_add(&r, 1e5 + i * 256 / 44101.5 + 0.001 * rnd(), 1e6 + i * 256.0);
    CHECK(fabs(pt_rate_hz(&r, 5) - 44101.5) < 0.2, "the rate through a millisecond's jitter (%.3f)", pt_rate_hz(&r, 5));
    CHECK(pt_rate_hz(&r, 100) == 0, "not before it has been long enough");
}

static void rest(void)
{
    PtMeter m;
    PtLevel l[2] = {{0}};
    float in[200];
    for (int i = 0; i < 100; i++) in[i * 2] = i == 50 ? -1.f : 0.5f, in[i * 2 + 1] = 0;
    pt_meter_init(&m, 2);
    CHECK(!pt_meter_block(&m, in, 100, 200, l) && pt_meter_block(&m, in, 100, 200, l), "a window every 200 frames");
    CHECK(l[0].peak == 1 && l[0].hold == 1 && l[0].clips == 2 && l[1].peak == 0 && l[1].clips == 0, "peak, hold, clips");
    CHECK(fabsf(l[0].dc - 0.485f) < 1e-3f, "DC %.3f", l[0].dc);

    uint8_t h[PT_WAV_HEAD], s[9];
    pt_wav_head(h, 8, 48000, 240);
    CHECK(!memcmp(h, "RIFF", 4) && !memcmp(h + 60, "data", 4) && h[22] == 8 && h[32] == 24 && h[34] == 24 && h[64] == 240 && h[4] == 44 && h[5] == 1, "the WAV head");
    pt_wav_24((const float[]){1, -1, 0.5f}, s, 3);
    CHECK(!memcmp(s, "\xff\xff\x7f\x00\x00\x80\x00\x00\x40", 9), "24-bit, full scale held");

    PtMidi p;
    memset(&p, 0, sizeof p);
    static const struct { const char *b; int n; const char *want; } T[] = {
        {"\x90\x3c\x64", 3, "ch 1   note on   C4   (60)  velocity 100"}, {"\x3c\x00", 2, "ch 1   note off  C4   (60)"},
        {"\x9f\x3d\xf8\x01", 4, "ch 16  note on   C#4  (61)  velocity 1"}, {"\xb2\x07\x7f", 3, "ch 3   CC 7      127"},
        {"\xc0\x00", 2, "ch 1   program   1"}, {"\xe0\x00\x40", 3, "ch 1   bend      +0"}, {"\xf2\x10\x00", 3, "song position  16"},
        {"\x10\x20\xfa", 3, "start"}, {"\xf0\x7e\x01\xf7", 4, "SysEx, 4 bytes"}, {"\xfc", 1, "stop"}};
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        char got[100] = "", x[100];
        int n = 0;
        for (int k = 0; k < T[i].n; k++) if (pt_midi_byte(&p, (uint8_t)T[i].b[k], 1, x, sizeof x)) n++, memcpy(got, x, sizeof got);
        CHECK(n == 1 && !strcmp(got, T[i].want), "MIDI %zu: %d '%s'", i, n, got);
    }
    memset(&p, 0, sizeof p);
    char x[100];
    for (int i = 0; i < 2000; i++) pt_midi_byte(&p, 0xF8, 1000000000ull + (uint64_t)(i * 60e9 / 24 / 93.5), x, sizeof x);
    CHECK(fabs(p.bpm - 93.5) < 0.01, "93.5 BPM (%.2f)", p.bpm);
}

int main(void)
{
    signals(), patches(), clocks(), rest();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
