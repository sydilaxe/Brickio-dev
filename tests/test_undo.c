/* SPDX-License-Identifier: GPL-3.0-or-later */
/* UNDO: back and forth, a control turned as one change, what moved by itself left alone, the ring going round, and a
 * long random run against a plain list of every state */
#include "../src/undo.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

typedef struct {
    int v[8];
    float tempo;
    char name[8];
} State;
static State s;

static void set(int i, int x, int key, int tag, uint32_t ms)
{
    State b = s;
    s.v[i] = x;
    undo_note(&b, &s, key, tag, ms);
}

static uint32_t rnd(void)
{
    static uint32_t x = 1;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return x;
}

int main(void)
{
    /* before there is memory for it, and sizes it can't take: nothing, and no harm */
    set(0, 1, 0, 0, 0);
    CHECK(undo_step(-1, &s) == -1 && s.v[0] == 1, "undone without undo_init");
    CHECK(!undo_init(0, 4) && !undo_init(6, 4) && !undo_init(8, 0), "a size it can't take was taken");
    set(0, 2, 0, 0, 0);
    CHECK(undo_step(-1, &s) == -1 && s.v[0] == 2, "undone after a refused undo_init");

    memset(&s, 0, sizeof s);
    CHECK(undo_init(sizeof s, 4), "no memory");
    CHECK(undo_step(-1, &s) == -1 && undo_step(1, &s) == -1, "something to undo at the start");

    /* one change back and forth, with its tag; what moved by itself stays */
    set(0, 5, 0, 3, 100);
    s.tempo = 99.f;
    CHECK(undo_step(-1, &s) == 3 && s.v[0] == 0 && s.tempo == 99.f, "back: %d, tempo %g", s.v[0], s.tempo);
    s.tempo = 101.f;
    CHECK(undo_step(1, &s) == 3 && s.v[0] == 5 && s.tempo == 101.f, "forth: %d, tempo %g", s.v[0], s.tempo);

    /* a control turned is one change; a pause, another control between, undo_close or key 0 begins another */
    undo_reset();
    for (int i = 1; i <= 5; i++)
        set(1, i, 7, 0, 1000 + (uint32_t)i * 599);
    CHECK(undo_step(-1, &s) == 0 && s.v[1] == 0 && undo_step(-1, &s) == -1, "a turn was more than one change");
    undo_reset(), set(1, 1, 7, 0, 1000), set(1, 2, 7, 0, 1600);
    CHECK(undo_step(-1, &s) == 0 && s.v[1] == 1, "600 ms apart was one change");
    undo_reset(), set(1, 1, 7, 0, 1000), set(1, 1, 8, 0, 1010), set(1, 2, 7, 0, 1020);
    undo_step(-1, &s);
    CHECK(s.v[1] == 1, "another control between was one change");
    undo_reset(), set(1, 4, 7, 0, 1000), undo_close(), set(1, 5, 7, 0, 1010);
    undo_step(-1, &s);
    CHECK(s.v[1] == 4, "undo_close was one change");
    undo_reset(), set(1, 6, 0, 0, 1000), set(1, 7, 0, 0, 1001);
    undo_step(-1, &s);
    CHECK(s.v[1] == 6, "key 0 was one change");
    /* the clock going round its 32 bits in the middle of a turn */
    undo_reset(), s.v[1] = 0, set(1, 1, 7, 0, 0xffffff00u), set(1, 2, 7, 0, 100);
    undo_step(-1, &s);
    CHECK(s.v[1] == 0, "a turn across the clock's end was two changes");

    /* turned back to where it began: no change at all, and the one before it still stands */
    undo_reset(), s.v[2] = 0, set(2, 9, 0, 1, 0), set(3, 1, 7, 2, 10), set(3, 0, 7, 2, 20);
    CHECK(undo_step(-1, &s) == 1 && s.v[2] == 0, "a turn there and back was kept");

    /* a tempo that moves by itself in the middle of a turn stays too, back and forth, and a turn there and back is still
     * no change; a word the turn only reaches later goes back to what it was then */
    undo_reset(), s.v[5] = s.v[6] = 0, s.tempo = 120.f, set(5, 1, 7, 4, 0);
    s.tempo = 124.f, s.v[6] = 50, set(5, 2, 7, 4, 100), set(6, 51, 7, 4, 200);
    s.tempo = 126.f;
    CHECK(undo_step(-1, &s) == 4 && s.v[5] == 0 && s.v[6] == 50 && s.tempo == 126.f, "a moving tempo, back: %d, %d, tempo %g", s.v[5], s.v[6], s.tempo);
    s.tempo = 127.f;
    CHECK(undo_step(1, &s) == 4 && s.v[5] == 2 && s.v[6] == 51 && s.tempo == 127.f, "a moving tempo, forth: %d, %d, tempo %g", s.v[5], s.v[6], s.tempo);
    undo_reset(), set(5, 3, 7, 4, 0), s.tempo = 90.f, set(5, 2, 7, 4, 10);
    CHECK(undo_step(-1, &s) == -1 && s.tempo == 90.f, "a turn there and back, the tempo moving, was kept");

    /* a new change ends what was undone; the ring keeps the last four */
    undo_reset(), s.v[4] = 0;
    for (int i = 1; i <= 6; i++)
        set(4, i, 0, i, 0);
    CHECK(undo_step(-1, &s) == 6 && undo_step(-1, &s) == 5 && s.v[4] == 4, "back twice: %d", s.v[4]);
    set(4, 40, 0, 40, 0);
    CHECK(undo_step(1, &s) == -1, "what was undone came back after a new change");
    CHECK(undo_step(-1, &s) == 40 && undo_step(-1, &s) == 4 && undo_step(-1, &s) == 3 && undo_step(-1, &s) == -1 && s.v[4] == 2,
          "the last four: %d", s.v[4]);

    /* 200000 presses, undos and redos against a list of the states themselves */
    enum { D = 5, LIST = 4096 };
    static State list[LIST];
    CHECK(undo_init(sizeof s, D), "no memory");
    memset(&s, 0, sizeof s);
    int n = 0, lo = 0, hi = 0, bad = 0; /* list[n] is now; undo reaches lo, redo hi */
    list[0] = s;
    for (int k = 0; k < 200000 && !bad; k++) {
        uint32_t r = rnd() % 5;
        if (r < 2) {
            int dir = r ? 1 : -1, can = dir < 0 ? n > lo : n < hi, got = undo_step(dir, &s) >= 0;
            n += can ? dir : 0;
            bad = got != can || memcmp(&s, &list[n], sizeof s) != 0;
        }
        else {
            State b = s;
            s.v[rnd() % 8] += 1 + (int)(rnd() % 9), s.name[rnd() % 8] ^= 1;
            undo_note(&b, &s, 0, (int)(rnd() % 7), 0);
            if (n == LIST - 1) {
                memmove(list, list + n - D, (D + 1) * sizeof *list);
                lo = lo > n - D ? lo - (n - D) : 0, n = D;
            }
            list[++n] = s, hi = n;
            lo = hi - lo > D ? hi - D : lo;
        }
    }
    CHECK(!bad, "the random run went wrong");
    undo_init(sizeof s, 1);
    printf(fails ? "undo: %d FAILED\n" : "undo: ok\n", fails);
    return fails != 0;
}
