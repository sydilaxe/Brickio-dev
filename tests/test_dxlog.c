/* SPDX-License-Identifier: GPL-3.0-or-later */
/* dxlog.h: the record of late moments names where each came from. First dl_cause on periods made up, then DUPLEX
 * itself on the stand-in for ALSA (fake_asound.c, in build/fake) with an app that computes too long, sleeps, waits
 * for a lock another thread has, and an input that stops for a while; and what it costs the audio thread. */
#include "../src/duplex.c"

#include <sys/syscall.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MS(v) ((uint64_t)((v) * 1e6))
/* ten periods of 96 frames (2 ms) with 0.5 ms of work, the ninth as given */
static int made(double wait, int there, double work, double cpu, double out, double *ms)
{
    DlPeriod p[10];
    uint64_t t = MS(1000);
    int k;
    memset(p, 0, sizeof p);
    for (int i = 0; i < 10; i++) {
        const int x = i == 8;
        p[i].t0 = t, p[i].woke = t += MS(x ? wait : 1.4), p[i].waiting = x ? there : 96;
        p[i].work = t, p[i].worked = t += MS(x ? work : 0.5), p[i].cpu_ns = (uint32_t)MS(x ? cpu : 0.45);
        p[i].wrote = t += MS(x ? out : 0.05);
    }
    const int c = dl_cause(p, 10, 96, 48000, ms, &k);
    CHECK(c == DL_SUM || k == 8, "the period it was: %d", k);
    return c;
}

static volatile int count, how;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static volatile int take, holder;
static void ms_(int v) { usleep((useconds_t)v * 1000); }
static void *other(void *a)
{
    (void)a;
    pthread_setname_np(pthread_self(), "holder");
    holder = (int)syscall(SYS_gettid);
    while (take != 2) {
        if (take == 1) pthread_mutex_lock(&mx), take = 0, ms_(9), pthread_mutex_unlock(&mx);
        usleep(50);
    }
    return NULL;
}
static void work(const float *in, float *out, int n, void *ud)
{
    (void)in, (void)ud;
    memset(out, 0, sizeof *out * 2 * (size_t)n);
    dx_mark("first");
    if (++count == 300) {
        if (how == 1) for (uint64_t t = dl_ns(CLOCK_THREAD_CPUTIME_ID); dl_ns(CLOCK_THREAD_CPUTIME_ID) - t < 9000000;) {}
        if (how == 2) ms_(9);
        if (how == 3) {
            take = 1;
            while (take == 1) {}
            if (pthread_mutex_trylock(&mx)) dx_waited(holder, (const void *)work), pthread_mutex_lock(&mx);
            pthread_mutex_unlock(&mx);
        }
        dx_mark("slow");
        if (how == 4) *(volatile int *)dlsym(A.lib, "fake_slip_ms") = 12;
    }
}

static char text[200000];
static const char *run_it(int h, int dry)
{
    char err[200] = "";
    how = h, count = 0;
    DxConfig c = {.card = "pcm:fake", .ch_in = 2, .ch_out = 2, .frames = 64, .periods = 3, .period = work, .rate = 48000, .native = 1,
                  .stop_dry = dry, .late_log = "build/late.txt"};
    if (h > 1) unlink("build/late.txt");
    CHECK(dx_start(&c, err, sizeof err) == 0, "starts (%s)", err);
    ms_(700);
    dx_stop();
    text[0] = 0;
    FILE *f = fopen("build/late.txt", "r");
    if (f) text[fread(text, 1, sizeof text - 1, f)] = 0, fclose(f);
    const char *m = text;
    while ((m = strstr(m, "\n#"))) printf("%.*s\n", (int)strcspn(m + 1, "\n"), m + 1), m++;
    return text;
}
/* a moment with this cause and 5 ms or more */
static int said(const char *cause)
{
    for (const char *m = text; (m = strstr(m, cause)); m++) {
        const char *v = strchr(m, ',');
        if (v && atof(v + 1) >= 5 && strcspn(m, "\n") > (size_t)(v - m)) return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    if (!getenv("DXLOG_FAKE")) { /* again, with the stand-in in libasound's place */
        char dir[400], self[400];
        ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
        if (k <= 0) return 1;
        self[k] = 0;
        snprintf(dir, sizeof dir, "%.*s/fake", (int)(strrchr(self, '/') - self), self);
        setenv("LD_LIBRARY_PATH", dir, 1), setenv("DXLOG_FAKE", "1", 1);
        execv(self, argv);
        return 1;
    }
    double v;
    CHECK(made(9, 96, 0.5, 0.45, 0.05, &v) == DL_INPUT && v > 6.9 && v < 7.1, "input late (%.2f)", v);
    CHECK(made(9, 96 + 360, 0.5, 0.45, 0.05, &v) == DL_WOKEN && v > 6 && v < 8, "woken late (%.2f)", v);
    CHECK(made(1.4, 96, 8, 7.9, 0.05, &v) == DL_APP && v > 6.9 && v < 7.1, "the app's work (%.2f)", v);
    CHECK(made(1.4, 96, 8, 0.4, 0.05, &v) == DL_HELD && v > 6.9 && v < 7.1, "held up (%.2f)", v);
    CHECK(made(1.4, 96, 0.5, 0.45, 9, &v) == DL_OUTPUT, "the output (%.2f)", v);
    CHECK(made(1.4, 96, 1.4, 1.3, 0.05, &v) == DL_SUM, "no one step (%.2f)", v);

    FILE *f = fopen("build/late.txt", "w"); /* (the last run's) */
    if (f) fputs("before\n", f), fclose(f);
    run_it(1, 0);
    CHECK(access("build/late-prev.txt", F_OK) == 0 && !strstr(text, "before"), "the last run's kept beside it");
    CHECK(said("APP"), "computing: the app's work");
    CHECK(strstr(text, "slow 9.") || strstr(text, "slow 1"), "...and the step named");
    run_it(2, 0);
    CHECK(said("HELD UP"), "sleeping: held up");
    run_it(2, 1);
    CHECK(said("HELD UP") && strstr(text, "both streams restarted"), "...and with the restart");
    pthread_t th;
    pthread_create(&th, NULL, other, NULL);
    run_it(3, 0);
    CHECK(said("HELD UP") && strstr(text, "(holder) had, taken at 0x"), "a lock: held up, by whom");
    take = 2, pthread_join(th, NULL);
    run_it(4, 0);
    CHECK(said("INPUT LATE"), "the input stopping: input late");
    CHECK(strstr(text, "== closed: "), "the totals at the end");

    /* the audio thread's share, a period */
    char e[200];
    CHECK(dl_begin("build/late.txt", "none", "cost", 64, 48000) == 0, "opens");
    const uint64_t t = dl_ns(CLOCK_THREAD_CPUTIME_ID);
    for (int i = 0; i < 100000; i++) {
        dl_wait(), dl_woke(64), dl_work();
        for (int k = 0; k < 7; k++) dl_step("x");
        dl_worked(), dl_left(0), dl_wrote();
    }
    const double us = (double)(dl_ns(CLOCK_THREAD_CPUTIME_ID) - t) / 1e3 / 100000;
    dl_end(e, sizeof e);
    printf("%.2f us a period, %zu bytes kept for each\n", us, sizeof(DlPeriod));
    CHECK(us < 50, "cheap (%.2f us)", us);
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
