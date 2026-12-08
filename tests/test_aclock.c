/* SPDX-License-Identifier: GPL-3.0-or-later */
/* aclock: the heard position follows the device's requests, and a new latency (aclock_set_latency) is
 * taken gradually, the position never jumping or stalling: the clock out it times stays even. Before
 * 0.6.1 an app could only change the latency with aclock_init, which started the loop over each time */
#include <math.h>
#include <stdio.h>

#include "../src/aclock.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    const int rate = 48000, frames = 128;
    const double per_us = frames * 1e6 / rate, spf = 1.0 / 3000.0; /* a 16th every 3000 frames */
    aclock_init(rate, 768);
    double made = 0.0, last = -1.0, worst_step = 0.0, least_step = 1e9;
    uint64_t t = 1000000;
    int calls = 0, have = 0;
    /* 10 s of callbacks with up to 0.3 ms of wake jitter; the latency set to a new figure 12 times a second
     * (the two-stream estimate that jumped by a buffer), as Columbia Street did with aclock_init */
    for (int i = 0; i < (int)(10e6 / per_us); i++) {
        uint64_t now = t + (uint64_t)((i * 7919 % 300));
        aclock_request(now, frames);
        made += frames;
        aclock_made(frames, made * spf, spf);
        if (i % 31 == 0) aclock_set_latency(i % 62 ? 640 : 768);
        t += (uint64_t)per_us;
        calls++;
        /* the heard position, every 2.5 ms (a clock thread looking) */
        double pos;
        if (i > 400 && aclock_position(t, &pos)) {
            if (last >= 0.0) {
                double step = pos - last;
                if (step > worst_step) worst_step = step;
                if (step < least_step) least_step = step;
            }
            last = pos;
            have++;
        }
    }
    double even = per_us * rate / 1e6 * spf; /* the position's step between two looks, ideally */
    CHECK(have > 1000, "the position was there (%d)", have);
    CHECK(least_step > 0.0, "it never stalls or goes back (least step %.5f)", least_step);
    CHECK(worst_step < even * 1.05 && least_step > even * 0.95, "even within 5 %% while the latency moves (%.5f-%.5f, %.5f)", least_step,
          worst_step, even);
    /* settled at the last figure set */
    aclock_set_latency(640);
    for (int i = 0; i < 2000; i++) {
        aclock_request(t, frames);
        made += frames;
        aclock_made(frames, made * spf, spf);
        t += (uint64_t)per_us;
    }
    double p640, p768;
    aclock_position(t, &p640);
    aclock_set_latency(768);
    for (int i = 0; i < 2000; i++) {
        aclock_request(t, frames);
        made += frames;
        aclock_made(frames, made * spf, spf);
        t += (uint64_t)per_us;
    }
    aclock_position(t, &p768);
    double moved = (p768 - p640) - 2000.0 * frames * spf, want = -128.0 * spf;
    CHECK(fabs(moved - want) < 0.02 * spf * 128, "a new latency is reached (%.4f of %.4f steps)", moved, want);
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
