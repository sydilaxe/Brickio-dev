/* SPDX-License-Identifier: GPL-3.0-or-later */
/* the newer driver's arithmetic for a playback that runs on past what's written (kmod/.../bkride.h), against the
 * same worked out with pointers that never wrap */
#include <stdio.h>
#include <stdlib.h>
#include "../kmod/snd-usb-audio-bk/src/bkride.h"

int main(void)
{
    int bad = 0, n = 0;
    srand(1);
    for (int k = 0; k < 2000000; k++) {
        const unsigned long period = 32ul << (rand() % 5), size = period * (2 + (unsigned long)(rand() % 3));
        const unsigned long boundary = size * 1024;
        const unsigned long hw = (unsigned long)rand() % (boundary * 3);         /* the core's, unwrapped */
        const unsigned long ahead = (unsigned long)rand() % size;                 /* the driver past it */
        const long want = (long)((unsigned long)rand() % (size * 9)) - (long)(size * 8); /* late by up to 8 rings */
        const long appl = (long)(hw + ahead) + want;
        if (appl < 0) continue;
        const long got = bk_ring_left((unsigned long)appl % boundary, hw % boundary, (hw + ahead) % size, size, boundary);
        n++;
        if (got != want && bad++ < 5) printf("FAIL: want %ld, got %ld (size %lu, hw %lu, ahead %lu)\n", want, got, size, hw, ahead);
    }
    printf("%d checks, %d failed\n", n, bad);
    return bad != 0;
}
