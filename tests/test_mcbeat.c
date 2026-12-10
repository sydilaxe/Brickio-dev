/* SPDX-License-Identifier: GPL-3.0-or-later */
/* mcbeat: the beat position an effect gives the musical clock. A leader's clock (USB-like jitter) followed
 * through mclock, the position moved on by 128-frame audio blocks: free before START, on the downbeat at
 * START, locked to the leader's beat (phase, not only tempo), free again after STOP; the tempo handed to
 * the app once; a tempo change taken without losing the beat. The position moves a 128-frame block at a
 * time (2.7 ms), so it is checked to within that staircase. Errors in milliseconds of sound. */
#include <math.h>
#include <stdio.h>

#include "../src/mcbeat.h"
#include "../src/mclock.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SR 48000
#define BLOCK 128
static const double LAT = 0.010;

static unsigned rs = 777;
static double jit_us(double ms) { rs = rs * 1103515245u + 12345u; return (rs >> 8) / 16777216.0 * ms * 1000.0; }

/* a leader at lb BPM from `start` (us) for secs: START, then a tick every 16th / 6 (the first on the downbeat),
 * each arriving 0-1 ms late; audio blocks every BLOCK frames. Over the last `measure` s, the worst gap
 * between the heard position (the block's, less the latency) and the leader's, in ms. lb2: the tempo
 * from a third of the way on */
static double lead(uint64_t *clock_us, double lb, double lb2, double secs, double measure, int *free_before, double *mean)
{
    uint64_t t = *clock_us, start = t + 200000; /* 0.2 s of audio before START */
    double tick_us = 60e6 / (lb * 24.0), sent = (double)start, block_us = BLOCK * 1e6 / SR, next_block = (double)t;
    double worst = 0.0, sum = 0.0;
    /* ticks on their way: sent at sent_t[i], arriving at arr_t[i] */
    double arr = sent + jit_us(1.0);
    long k = 0; /* the next tick to go out marks the 16th k / 6 */
    int started = 0, freeb = 1, n = 0, in_flight = 0;
    for (; t < start + (uint64_t)(secs * 1e6); t += 20) {
        if (!started && t >= start) mclock_realtime(0xfa, t), started = 1;
        if (started && !in_flight && (double)t >= sent) {
            /* tick k goes out: the leader's sound is on its 16th k / 6. Where is the follower's heard sound? */
            if (mcb_running() && k > 0 && t > start + (uint64_t)((secs - measure) * 1e6)) {
                double e = fabs(mcb_host()->position() - LAT * mcb_bpm() / 15.0 - k / 6.0) * 15000.0 / mcb_bpm();
                worst = e > worst ? e : worst, sum += e, n++;
            }
            in_flight = 1;
        }
        if (in_flight && (double)t >= arr) {
            mclock_realtime(0xf8, t);
            in_flight = 0, k++;
            if (t > start + (uint64_t)(secs * 1e6 / 3)) tick_us = 60e6 / (lb2 * 24.0);
            sent += tick_us;
            arr = sent + jit_us(1.0);
        }
        if ((double)t >= next_block) {
            next_block += block_us;
            if (mcb_block(BLOCK, SR) >= 0.0 && !started) freeb = 0;
        }
        mclock_watch(t);
    }
    *clock_us = t;
    if (free_before) *free_before = freeb;
    if (mean) *mean = n ? sum / n : 0.0;
    return worst;
}

int main(void)
{
    uint64_t now = 5000000;
    mcb_init(100.f, (float)LAT);
    mclock_init(mcb_host());
    mclock_set_mode(MCLOCK_FOLLOW);
    mclock_set_latency((float)LAT);

    CHECK(mcb_block(BLOCK, SR) < 0.0, "no clock: free (-1)");

    /* START at 120 BPM: the first block after it is on the downbeat (a latency on, as heard) */
    mclock_realtime(0xfa, now);
    double p0 = mcb_block(BLOCK, SR), want0 = LAT * 100.0 / 15.0;
    printf("START: the position %.4f 16ths (want %.4f: the downbeat, heard %.0f ms later)\n", p0, want0, LAT * 1e3);
    CHECK(fabs(p0 - want0) < 1e-9, "START puts it on the downbeat (%.4f)", p0);
    mclock_realtime(0xfc, now + 1000);
    CHECK(mcb_block(BLOCK, SR) < 0.0, "STOP: free again");
    mclock_reset();

    int freeb;
    double mean, w = lead(&now, 120.0, 120.0, 20.0, 8.0, &freeb, &mean);
    float b;
    int got = mcb_bpm_from_clock(&b);
    printf("clock in at 120 BPM, 1 ms jitter: the tempo %.2f, the beat within %.3f ms of the leader's (mean %.3f)\n", mcb_bpm(), w, mean);
    CHECK(freeb, "free before START");
    CHECK(got && fabs(b - 120.f) < 0.1f, "the tempo handed to the app (%d, %.2f)", got, b);
    CHECK(!mcb_bpm_from_clock(NULL), "only once");
    CHECK(mcb_running(), "running");
    /* the position moves a block (2.7 ms) at a time, so half a block either way is the staircase, not an error */
    CHECK(mean < 1.0 && w < 3.0, "the beat held, not only the tempo: mean %.3f, worst %.3f ms (want under 1 and 3)", mean, w);

    /* a tempo change while playing, 120 -> 108 */
    mclock_realtime(0xfc, now), mclock_reset();
    w = lead(&now, 120.0, 108.0, 24.0, 8.0, NULL, &mean);
    printf("tempo change 120 -> 108 while playing: the tempo %.2f, the beat within %.3f ms (mean %.3f)\n", mcb_bpm(), w, mean);
    CHECK(fabs(mcb_bpm() - 108.f) < 0.15f && mean < 1.0 && w < 3.0, "the change taken, the beat kept (%.2f, mean %.3f ms)", mcb_bpm(), mean);

    /* the clock goes quiet without a STOP: let go after a second, free */
    for (uint64_t t = now; t < now + 1500000; t += 1000) mclock_watch(t);
    CHECK(mcb_block(BLOCK, SR) < 0.0, "a clock gone quiet: free");

    /* the phase helper */
    CHECK(fabs(mcb_phase(4.0, 16.0) - 0.25) < 1e-12 && mcb_phase(16.0, 16.0) == 0.0 && mcb_phase(1.0, 0.0) == 0.0,
          "mcb_phase");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
