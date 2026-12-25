/* SPDX-License-Identifier: GPL-3.0-or-later */
/* boundcall.h: a call that comes back, one that is late, one that is let go of while it still runs. */
#define _GNU_SOURCE
#include <stdio.h>
#include <unistd.h>

#include "../src/boundcall.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static int ran; /* (atomic by its use: read once the call is done) */
static void quick(void *a) { *(int *)a = 7; }
static void stuck(void *a) { pthread_mutex_lock(&gate); __atomic_fetch_add((int *)a, 1, __ATOMIC_SEQ_CST); pthread_mutex_unlock(&gate); }

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

int main(void)
{
    int v = 0;
    BcCall *c = bc_start(quick, &v);
    CHECK(bc_wait(c, 5000) == 1 && v == 7, "a call that comes back: done");
    CHECK(bc_wait(c, 0) == 1, "and still done when asked again");
    bc_end(c);

    pthread_mutex_lock(&gate);
    c = bc_start(stuck, &ran);
    double t0 = now();
    CHECK(bc_wait(c, 100) == 0, "one that's stuck: not done");
    double d = now() - t0;
    CHECK(d >= 0.099 && d < 3.0, "waited for as long as asked (%.3f s)", d);
    pthread_mutex_unlock(&gate); /* (the interface reset) */
    CHECK(bc_wait(c, 5000) == 1 && ran == 1, "freed: done after all");
    bc_end(c);

    pthread_mutex_lock(&gate);
    c = bc_start(stuck, &ran);
    CHECK(bc_wait(c, 20) == 0, "stuck again");
    bc_end(c); /* let go of: it goes on alone, and frees itself */
    pthread_mutex_unlock(&gate);
    for (int i = 0; i < 500 && __atomic_load_n(&ran, __ATOMIC_SEQ_CST) < 2; i++) usleep(10000);
    CHECK(__atomic_load_n(&ran, __ATOMIC_SEQ_CST) == 2, "let go of: it still ended by itself");
    usleep(20000);
    CHECK(bc_wait(NULL, 0) == 1, "none: done");
    bc_end(NULL);
    printf("test_boundcall: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
