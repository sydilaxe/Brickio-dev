/* SPDX-License-Identifier: GPL-3.0-or-later */
/* duplex.c when the app is late, on a stand-in for ALSA with a clock (fake_asound.c, in build/fake): a moment of
 * 8 ms is a gap of a few ms with the output running on, the latency after it as before, and one start in all;
 * stopped and restarted (stop_dry, as before 0.9.3) it's the interface starting its streams again, 50 ms. A program
 * that never catches up still gets the restart. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../src/duplex.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static volatile int n, late_ms, every_ms, held_before = -1;
static void ms(double v) { struct timespec t = {(time_t)(v / 1000), (long)((v - 1000.0 * (long)(v / 1000)) * 1e6)}; nanosleep(&t, NULL); }
static void period(const float *cap, float *play, int frames, void *ud)
{
    (void)cap, (void)ud;
    for (int i = 0; i < frames * 2; i++) play[i] = 0.5f; /* (a level: silence is a gap) */
    if (++n == 500 && late_ms) ms(late_ms);
    if (every_ms && n > 500) ms(every_ms);
}
static void lg(const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("%s ", tag), vprintf(fmt, ap), printf("\n");
    va_end(ap);
}

static int drift_ppm, take, queue, pad, burst, periods = 3, size = 64;
typedef struct { unsigned xruns, rides, worst, added; int holes; int starts, before, after; double gap_ms; } Res;
static Res go(int stop_dry, int late, int every, double secs)
{
    Res r = {0};
    char err[200] = "";
    void *l = dlopen("libasound.so.2", RTLD_NOW);
    int *starts = dlsym(l, "fake_starts");
    float *heard = dlsym(l, "fake_heard");
    long *hn = dlsym(l, "fake_heard_n");
    *starts = 0, *hn = 0, memset(heard, 0, 48000 * 6 * sizeof *heard);
    n = 0, late_ms = late, every_ms = every;
    DxConfig c = {.card = "pcm:fake", .ch_in = 2, .ch_out = 2, .frames = size, .periods = periods, .period = period, .log = lg,
                  .rate = 48000, .native = 1, .stop_dry = stop_dry};
    *(volatile int *)dlsym(l, "fake_queue") = queue;
    *(volatile int *)dlsym(l, "fake_pad") = pad;
    *(volatile int *)dlsym(l, "fake_burst") = burst;
    if (queue || pad) setenv("DX_QUEUED", "1", 1);
    else unsetenv("DX_QUEUED");
    int e = dx_start(&c, err, sizeof err);
    CHECK(e == 0 && dx_native() && dx_linked(), "starts, hw: linked (%s)", err);
    CHECK(dx_rides_out() == !stop_dry, "rides out %d", dx_rides_out());
    if (e) return r;
    *(volatile int *)dlsym(l, "fake_ppm") = drift_ppm;
    ms(560); /* (500 periods are 667 ms, after the input's 50) */
    dx_held(&r.before, NULL);
    *(volatile int *)dlsym(l, "fake_take") = take;
    ms(secs * 1000 - 560);
    dx_held(&r.after, NULL);
    r.xruns = dx_xruns(), r.rides = dx_rides(&r.worst), r.added = dx_added();
    CHECK(dx_alive(), "still running");
    dx_stop();
    r.starts = *starts;
    /* the longest silence after the start (the first 200 ms) */
    long run = 0, worst = 0;
    for (long i = 9600; i < *hn; i++) {
        run = heard[i] == 0.f ? run + 1 : 0;
        r.holes += run == 1;
        if (run > worst) worst = run;
    }
    r.gap_ms = (double)worst / 48.0;
    dlclose(l);
    printf("%s, %d ms late: %.1f ms of silence, %d starts, %u missed, %u ridden out (worst %u frames), out holds %d then %d; %d holes, %u frames put in\n",
           stop_dry ? "stopped when dry" : "running on", late, r.gap_ms, r.starts, r.xruns, r.rides, r.worst, r.before, r.after, r.holes, r.added);
    return r;
}

int main(int argc, char **argv)
{
    (void)argc;
    if (!getenv("DXRIDE_FAKE")) { /* again, with the stand-in in libasound's place */
        char dir[400], self[400];
        ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
        if (k <= 0) return 1;
        self[k] = 0;
        snprintf(dir, sizeof dir, "%.*s/fake", (int)(strrchr(self, '/') - self), self);
        setenv("LD_LIBRARY_PATH", dir, 1), setenv("DXRIDE_FAKE", "1", 1);
        execv(self, argv);
        return 1;
    }
    Res on = go(0, 8, 0, 1.6), old = go(1, 8, 0, 1.6);
    CHECK(on.starts == 1, "running on: one start (%d)", on.starts);
    CHECK(on.rides >= 1 && on.xruns >= on.rides && on.worst > 0, "...the moment counted (%u, %u, %u)", on.rides, on.xruns, on.worst);
    CHECK(on.gap_ms > 1 && on.gap_ms < 25, "...a gap about as long as the app was late (%.1f ms)", on.gap_ms);
    CHECK(abs(on.after - on.before) <= 64, "...and the latency as it was (%d, %d)", on.before, on.after);
    CHECK(old.starts >= 2 && old.rides == 0, "stopped when dry: started again (%d)", old.starts);
    CHECK(old.gap_ms > 45, "...the interface's start in the gap (%.1f ms)", old.gap_ms);
    CHECK(on.gap_ms < old.gap_ms / 2, "running on is much the shorter");
    /* 3 ms of work for each 1.33 ms period, from period 500: never caught up */
    Res slow = go(0, 8, 3, 2.2);
    CHECK(slow.starts >= 2, "never catching up: the restart after all (%d)", slow.starts);
    /* an interface that takes more than it sends: 1000 and 3000 ppm, then 150 frames at once (a hold and more) */
    static const struct { int ppm, take; } D[] = {{1000, 0}, {3000, 0}, {0, 150}};
    for (unsigned k = 0; k < 3; k++) {
        drift_ppm = D[k].ppm, take = D[k].take;
        Res d = go(0, 0, 0, 3.5);
        CHECK(d.starts == 1, "%d ppm, %d at once: one start (%d)", D[k].ppm, D[k].take, d.starts);
        CHECK(D[k].take || d.xruns <= 2, "...nothing missed, or the PC itself was late (%u)", d.xruns);
        CHECK(d.gap_ms < (D[k].take ? 8 : 5), "...the longest silence %.2f ms", d.gap_ms);
        CHECK(d.holes <= 2, "...%d holes", d.holes);
        CHECK(D[k].take || d.added >= (unsigned)(D[k].ppm / 1e6 * 48000 * 0.3), "...frames put in (%u)", d.added);
        CHECK(d.after > 60 && d.after < 192 + 48, "...the hold (%d)", d.after);
    }
    /* the same drift on a driver that takes 256 frames ahead, as the newer one does: its buffer is empty before every
     * write, and what it has taken is counted: no gap, and only as much put in as keeps 2.5 ms */
    drift_ppm = 3000, take = 0, queue = 256;
    Res q = go(0, 0, 0, 3.5);
    CHECK(q.starts == 1 && q.xruns <= 2 && q.holes <= 2, "taken ahead: no gap (%d starts, %u missed, %d holes)", q.starts, q.xruns, q.holes);
    CHECK(q.added > 100 && q.after > 100 && q.after < 300, "...%u put in, the hold %d", q.added, q.after);
    drift_ppm = 0;
    Res ql = go(0, 8, 0, 1.6);
    CHECK(ql.added == 0 && ql.starts == 1, "...an app late once adds nothing (%u)", ql.added);
    /* a driver whose count isn't to be trusted: seen at the first gap, then as without it */
    queue = 0, pad = 400, drift_ppm = 3000;
    Res w = go(0, 0, 0, 3.5);
    CHECK(w.starts == 1 && w.holes <= 3 && w.gap_ms < 5 && w.added > 40, "a wrong count: found out at the first gap (%d starts, %d holes, %.1f ms, %u put in)", w.starts, w.holes, w.gap_ms, w.added);
    pad = 0, drift_ppm = 0;
    /* the MCHStreamer on the built-in driver, sped up: a slow drift, and 1 ms of frames (48) taken at once, more than the
     * quarter of a period that was kept. It ran dry when a transfer came just before a write rather than after it */
    drift_ppm = 400, burst = 48;
    Res b = go(0, 0, 0, 5.5);
    CHECK(b.starts == 1 && b.rides == 0 && b.holes == 0, "a slow drift, 1 ms at a time: never dry (%u, the worst %u frames, %d holes)", b.rides, b.worst, b.holes);
    CHECK(b.added > 0 && b.added < 200, "...%u put in", b.added);
    /* the same transfers and no drift: nothing put in, whatever is held, so no more latency than before */
    drift_ppm = 0;
    for (int k = 0; k < 4; k++) {
        size = k & 1 ? 128 : 64, periods = k & 2 ? 3 : 2;
        Res s = go(0, 0, 0, 1.6);
        CHECK(s.added == 0 || periods == 2, "%d x %d, 1 ms at a time: nothing put in (%u)", size, periods, s.added);
    }
    size = 64, periods = 3, burst = 0;
    CHECK(on.added == 0, "an app late once adds nothing (%u)", on.added);
    /* 20 ms late, ten periods and more to catch up with, as an app is while it starts */
    Res far = go(0, 20, 0, 1.6);
    CHECK(far.added == 0 && far.starts == 1 && abs(far.after - far.before) <= 64, "20 ms late: nothing added (%u), the latency as it was (%d, %d)", far.added, far.before, far.after);
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
