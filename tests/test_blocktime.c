/* SPDX-License-Identifier: GPL-3.0-or-later */
/* blocktime.h: the stretch of time each audio block stands for, against a simulated audio callback. Steady
 * when the callback wakes with jitter, following an interface's clock that drifts from the processor's,
 * starting again after a stall; and the end to end figure: a MIDI note placed on its frame is heard a fixed
 * time after it arrived, where taking it at the next block's start moves it by up to a block. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../src/blocktime.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double jit(double us) { return ((double)rand() / RAND_MAX * 2 - 1) * us * 1000; } /* +-us, in ns */

int main(void)
{
    srand(7);
    const int F = 64, RATE = 48000;
    const double dur = F * 1e9 / RATE; /* 1.33 ms */
    /* the interface's clock 100 ppm slow; the callback wakes up to 300 us late or early */
    BlockTime b = {0};
    double ideal = 1e12, worst = 0, step_worst = 0;
    uint64_t prev = 0;
    for (int k = 0; k < 20000; k++) {
        ideal += dur * (1 + 100e-6);
        bt_update(&b, (uint64_t)(ideal + jit(300)), F, RATE);
        if (k > 500) {
            worst = fmax(worst, fabs((double)b.t0 + dur - ideal)); /* from the true end of the block */
            step_worst = fmax(step_worst, fabs((double)(b.t0 - prev) - dur));
        }
        prev = b.t0;
    }
    CHECK(worst < 120e3, "steady within 120 us of the interface's own timeline with 300 us of jitter (%.0f us)", worst / 1e3);
    CHECK(step_worst < 60e3, "block to block it moves by a block, +-60 us (%.0f us)", step_worst / 1e3);

    /* a stall (the interface stopped for 50 ms): from where it woke */
    ideal += 50e6;
    bt_update(&b, (uint64_t)ideal, F, RATE);
    CHECK(fabs((double)b.t0 + dur - ideal) < 1e3, "after a stall: from where it woke");
    /* another block size: from where it woke */
    ideal += 2 * dur;
    bt_update(&b, (uint64_t)ideal, 2 * F, RATE);
    CHECK(fabs((double)b.t0 + 2 * dur - ideal) < 1e3 && b.frames == 2 * F, "a new block size: from where it woke");

    /* SDL's bursts: two callbacks back to back, then a gap of two blocks */
    BlockTime s = {0};
    double base = 1e12, sw = 0;
    for (int k = 0; k < 4000; k++) {
        double woke = base + (k + 1) * dur + (k % 2 ? 0.0 : -dur * 0.9);
        bt_update(&s, (uint64_t)woke, F, RATE);
        if (k > 200) sw = fmax(sw, fabs((double)s.t0 + dur - (base + (k + 1) * dur)));
    }
    CHECK(sw < dur * 0.55, "bursts of callbacks: within half a block of the true timeline (%.0f us)", sw / 1e3);

    /* end to end: notes arriving at random times, each placed on its frame, heard at the block's output time
     * plus its frame; the time from arrival to heard should hardly vary. Taking each at the next block's start
     * (its frame 0) varies by up to a block */
    BlockTime m = {0};
    double t = 2e12, lo = 1e18, hi = -1e18, lo0 = 1e18, hi0 = -1e18;
    double pending[64];
    int np = 0;
    for (int k = 0; k < 20000; k++) {
        double woke = t + dur + jit(300);
        t += dur;
        /* notes that arrived since the last wake */
        if (rand() % 3 == 0 && np < 64) pending[np++] = t - (double)rand() / RAND_MAX * dur;
        bt_update(&m, (uint64_t)woke, F, RATE);
        double out = woke + 2 * dur; /* when this block is heard (two blocks queued out) */
        int keep = 0;
        for (int i = 0; i < np; i++) {
            if (pending[i] >= (double)m.t0 + dur) { pending[keep++] = pending[i]; continue; } /* the next block's */
            int f = bt_frame(&m, (uint64_t)pending[i]);
            if (k > 500) {
                double heard = out + f * (1e9 / RATE) - pending[i], heard0 = out - pending[i];
                lo = fmin(lo, heard), hi = fmax(hi, heard), lo0 = fmin(lo0, heard0), hi0 = fmax(hi0, heard0);
            }
        }
        np = keep;
    }
    printf("note to sound: %.2f-%.2f ms on its frame, %.2f-%.2f ms at the block's start\n", lo / 1e6, hi / 1e6, lo0 / 1e6, hi0 / 1e6);
    CHECK(hi - lo < 0.7e6, "on its frame: the delay varies by under 0.7 ms with 0.3 ms of wake jitter (%.2f ms)", (hi - lo) / 1e6);
    CHECK(hi0 - lo0 > dur * 0.9, "at the block's start it varies by about a block (%.2f ms)", (hi0 - lo0) / 1e6);
    CHECK(bt_frame(&m, 0) == 0 && bt_frame(&m, m.t0 + (uint64_t)(10 * dur)) == F - 1, "out of the stretch: the first or the last frame");
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
