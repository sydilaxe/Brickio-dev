/* SPDX-License-Identifier: GPL-3.0-or-later */
/* rtsys.h on the host: each step runs or says why not (the host may refuse any of them, a Brick shouldn't),
 * and a card that isn't USB is left alone. What each does to a Brick is checked on one (the audio log). */
#include <stdio.h>

#include "../src/rtsys.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    char note[120] = "";
    int r = rts_lock_memory(0, note, sizeof note);
    printf("lock: %s\n", note);
    CHECK(*note, "the memory lock says what it did (%d)", r);
    munlockall();
    int fd = rts_noidle_open(note, sizeof note);
    printf("idle: %s\n", note);
    CHECK(*note, "the idle request says what it did");
    rts_noidle_close(&fd);
    CHECK(fd == -1, "closed");
    CHECK(rts_usb_awake(-1) == -1 && rts_usb_awake(999) == -1, "no such card: left alone");
    RtsIrq saved = {0};
    CHECK(rts_irq_steer(999, 1, &saved, note, sizeof note) == 0 && saved.n == 0 && *note, "no such card: no interrupt moved (%s)", note);
    rts_irq_restore(&saved);
    CHECK(rts_prio(70) == 70 && rts_prio(0) == 0, "built without tune.c: priorities as asked (%d)", rts_prio(70));
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
