/* SPDX-License-Identifier: GPL-3.0-or-later */
/* perflog's dropout count against made-up callback times (built with fake_clock.h): no false
 * dropouts in a steady session, with a device clock a little slow or fast, or with callbacks in
 * bursts (as through PipeWire); a real stall still counted. The apps' copies count the same way. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

#include "../src/perflog.h"

unsigned long long fake_us = 1000000;
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* callbacks of 512 frames at 48 kHz for secs; the device's clock off by ppm; callbacks in bursts of
 * `burst`; one stall of stall_ms halfway. The dropouts counted */
static unsigned run(double ppm, int burst, double stall_ms, double secs)
{
    perf_audio_open(48000, 512, "test");
    double buf = 512e6 / 48000 * (1.0 + ppm * 1e-6), t = (double)fake_us + 1e5;
    long n = (long)(secs * 1e6 / buf);
    unsigned d0 = perf_dropouts();
    for (long i = 0; i < n; i++) {
        if (i == n / 2) t += stall_ms * 1000;
        fake_us = (unsigned long long)(t + (double)(i - i % burst) * buf + (i % burst) * 20.0);
        perf_audio_end(perf_audio_begin(512));
    }
    return perf_dropouts() - d0;
}

/* a tone, and at `cut` another that starts elsewhere: the jumps found. dip: the app fades out over the 512 frames before
 * and in over those after, and says so */
static unsigned cuts(int dip)
{
    static int16_t s[2 * 64];
    const unsigned j0 = perf_jumps();
    for (int b = 0; b < 750; b++) {
        const int at = b * 64, cut = 480 * 50;
        for (int i = 0; i < 64; i++) {
            const int n = at + i;
            const double edge = n < 4800 ? n / 4800. : n > 48000 - 4800 ? (48000 - n) / 4800. : 1.; /* (no cut from one call to the next) */
            s[2 * i] = s[2 * i + 1] = (int16_t)(edge * (n < cut ? 12000 * sin(n * 0.02) : 12000 * cos(n * 0.02) + 9000));
        }
        if (dip && at >= cut - 512 && at < cut + 512) {
            const float g0 = (float)abs(cut - at) / 512.f, g1 = (float)abs(cut - at - 64) / 512.f;
            perf_audio_gain(g0 > 1.f ? 1.f : g0, g1 > 1.f ? 1.f : g1, 64);
        }
        perf_audio_output(s, 64);
    }
    return perf_jumps() - j0;
}

int main(void)
{
    perf_init("TEST", NULL);
    unsigned d;
    CHECK((d = run(0, 1, 0, 600)) == 0, "steady, 10 minutes: %u", d);
    CHECK((d = run(50, 1, 0, 600)) == 0, "a device clock 50 ppm slow: %u", d);
    CHECK((d = run(300, 1, 0, 600)) == 0, "300 ppm slow: %u", d);
    CHECK((d = run(-50, 1, 0, 600)) == 0, "50 ppm fast: %u", d);
    CHECK((d = run(0, 2, 0, 600)) == 0, "bursts of 2: %u", d);
    CHECK((d = run(0, 4, 0, 600)) == 0, "bursts of 4: %u", d);
    CHECK((d = run(50, 4, 0, 600)) == 0, "bursts of 4, 50 ppm slow: %u", d);
    CHECK((d = run(0, 1, 60, 60)) == 1, "a 60 ms stall: %u (want 1)", d);
    CHECK((d = run(0, 2, 60, 60)) == 1, "a 60 ms stall in bursts: %u (want 1)", d);
    /* the device starting: a stop in the first half second isn't a dropout, one after it is */
    perf_audio_open(48000, 512, "test");
    unsigned d0 = perf_dropouts();
    fake_us += 100000, perf_audio_end(perf_audio_begin(512));
    fake_us += 200000, perf_audio_end(perf_audio_begin(512));
    CHECK(perf_dropouts() == d0, "0.2 s while the device starts: %u", perf_dropouts() - d0);
    for (int i = 0; i < 100; i++) fake_us += 10667, perf_audio_end(perf_audio_begin(512));
    fake_us += 200000, perf_audio_end(perf_audio_begin(512));
    CHECK(perf_dropouts() == d0 + 1, "the same a second later: %u (want 1)", perf_dropouts() - d0);
    CHECK((d = cuts(0)) == 1, "a cut in the sound: %u jumps (want 1)", d);
    CHECK((d = cuts(1)) == 0, "the same in the silence of a fade: %u (want 0)", d);
    CHECK((d = cuts(0)) == 1, "a cut once the fade is over: %u (want 1)", d);
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
