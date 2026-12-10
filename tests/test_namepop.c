/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The name pop-up: names made fit for a file, typing on the keyboard (the cursor, delete, the wide keys), the
 * folders and a new one named, cancel, and the box drawn inside its area at the TrimUI apps' two sizes */
#include "../src/namepop.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

/* the drawing: every rectangle and line of text inside the area */
static int ax, ay, aw, ah, outside, texts;
static char seen[4096];
static void fill(int x, int y, int w, int h, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (x < ax || y < ay || x + w > ax + aw || y + h > ay + ah) outside++;
}
static void text(int x, int y, const char *s, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (x < ax || y < ay || x + (int)strlen(s) * 8 > ax + aw || y + 16 > ay + ah) outside++;
    texts++;
    if (strlen(seen) + strlen(s) + 2 < sizeof seen) strcat(strcat(seen, s), "\n");
}
static void draw(int w, int h)
{
    UapDraw d = {fill, text, 8, 16, 0x101010, 0x202020, 0x404040, 0xffffff, 0xeeeeee, 0x888888, 0x303030, 0xff8800, 0xff0000, NULL};
    ax = 0, ay = 0, aw = w, ah = h, outside = 0, texts = 0, seen[0] = 0;
    np_draw(&d, 0, 0, w, h);
}
static void press(int b, int n) { while (n-- > 0) np_button(b); }

int main(void)
{
    char s[64];
    np_fit(s, sizeof s, "amen flip_2", 24); CHECK(!strcmp(s, "AMEN-FLIP-2"), "fit: %s", s);
    np_fit(s, sizeof s, "--a..b--", 24); CHECK(!strcmp(s, "AB"), "fit, no '-' first or last: %s", s);
    np_fit(s, sizeof s, "a  b", 24); CHECK(!strcmp(s, "A-B"), "fit, one '-' for two: %s", s);
    np_fit(s, sizeof s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 24); CHECK(strlen(s) == 24, "fit, at most 24: %s", s);
    np_fit(s, sizeof s, "/../", 24); CHECK(!*s, "fit, nothing left: '%s'", s);
    CHECK(np_button(NP_A) == NP_NONE, "closed: takes nothing");

    /* REC1 named FLIP, into SETB */
    const char *const f[] = {"BREAKS", "SETA", "SETB"};
    NpOpen o = {"NAME REC1", "rec1", f, 3, 1, 1, "samples3"};
    np_open(&o);
    CHECK(np_is_open(), "open");
    draw(640, 480);
    CHECK(!outside && strstr(seen, "NAME REC1") && strstr(seen, "REC1") && strstr(seen, "< SETA >"), "drawn: %s", seen);
    press(NP_A, 1);                     /* the keyboard, the cursor at the end */
    press(NP_B, 4);                     /* REC1 deleted */
    press(NP_RIGHT, 5), press(NP_A, 1); /* F */
    press(NP_DOWN, 1), press(NP_RIGHT, 1), press(NP_A, 1); /* row 1, col 6: L? (K L ...: col 6 is Q) */
    np_result(s, sizeof s, NULL, NULL, 0);
    CHECK(!strcmp(s, "FQ"), "typed: %s", s);
    press(NP_Y, 1);                     /* back to F */
    press(NP_UP, 1), press(NP_RIGHT, 3), press(NP_A, 1); /* row 0 col 9: J ... */
    np_result(s, sizeof s, NULL, NULL, 0);
    CHECK(!strcmp(s, "FJ"), "typed: %s", s);
    press(NP_L1, 1), press(NP_X, 1);    /* a '-' before the J */
    np_result(s, sizeof s, NULL, NULL, 0);
    CHECK(!strcmp(s, "F-J"), "the cursor: %s", s);
    draw(1024, 768);
    CHECK(!outside && strstr(seen, "DEL") && strstr(seen, "OK") && strstr(seen, "F-|J"), "the keyboard drawn: %s", seen);
    /* DEL is three wide: from J (col 9, row 0) down twice is on DEL; A deletes; down twice more is OK */
    press(NP_DOWN, 2), press(NP_A, 1);
    np_result(s, sizeof s, NULL, NULL, 0);
    CHECK(!strcmp(s, "FJ"), "DEL: %s", s);
    press(NP_RIGHT, 1); /* off DEL, past its three columns, to U (col 0) */
    press(NP_A, 1);
    np_result(s, sizeof s, NULL, NULL, 0);
    CHECK(!strcmp(s, "FUJ"), "over the wide key in one step: %s", s);
    press(NP_DOWN, 2), press(NP_A, 1); /* OK */
    CHECK(np_is_open(), "OK leaves the keyboard, not the pop-up");
    press(NP_DOWN, 1), press(NP_RIGHT, 1); /* FOLDER: SETA -> SETB */
    int fo = 9;
    char nf[32];
    np_result(s, sizeof s, &fo, nf, sizeof nf);
    CHECK(fo == 2 && !*nf, "folder SETB: %d", fo);
    press(NP_DOWN, 1);
    CHECK(np_button(NP_A) == NP_SAVED && !np_is_open(), "SAVE");
    np_result(s, sizeof s, &fo, nf, sizeof nf);
    CHECK(!strcmp(s, "FUJ") && fo == 2, "saved: %s in %d", s, fo);

    /* a new folder, named; left from the first folder wraps to + NEW */
    np_open(&o);
    press(NP_DOWN, 1), press(NP_LEFT, 2); /* SETA -> BREAKS -> + NEW */
    np_result(NULL, 0, &fo, nf, sizeof nf);
    CHECK(fo == -1 && !strcmp(nf, "SAMPLES3"), "+ NEW: %d %s", fo, nf);
    press(NP_A, 1), press(NP_B, 1), press(NP_A, 1); /* SAMPLES3 -> SAMPLES -> SAMPLESA */
    press(NP_START, 1);                             /* done typing */
    CHECK(np_button(NP_START) == NP_SAVED, "START saves");
    np_result(s, sizeof s, &fo, nf, sizeof nf);
    CHECK(fo == -1 && !strcmp(nf, "SAMPLESA") && !strcmp(s, "REC1"), "a new folder: %s %d %s", s, fo, nf);

    /* + NEW FOLDER chosen at first */
    NpOpen o3 = {"NAME REC2", "rec2", f, 3, 3, 1, "samples1"};
    np_open(&o3);
    np_result(NULL, 0, &fo, nf, sizeof nf);
    CHECK(fo == -1 && !strcmp(nf, "SAMPLES1"), "+ NEW at first: %d %s", fo, nf);
    np_close();
    CHECK(!np_is_open(), "np_close");

    /* an emptied name comes back as something; B cancels; no folders: no FOLDER row */
    NpOpen o2 = {"SAVE TAKE", "take", NULL, 0, -1, 0, NULL};
    np_open(&o2);
    press(NP_A, 1), press(NP_B, 5); /* deleted, then B on an empty name: done */
    np_result(s, sizeof s, &fo, NULL, 0);
    CHECK(!strcmp(s, "SAMPLE") && fo == -2, "emptied: %s, no folder row %d", s, fo);
    draw(640, 480);
    CHECK(!outside && !strstr(seen, "FOLDER"), "no FOLDER row: %s", seen);
    press(NP_DOWN, 2); /* NAME -> SAVE -> CANCEL */
    CHECK(np_button(NP_A) == NP_CANCELLED, "CANCEL");
    np_open(&o2);
    CHECK(np_button(NP_B) == NP_CANCELLED && !np_is_open(), "B cancels");

    printf("%s: %d failed\n", fails ? "FAIL" : "ok", fails);
    return fails != 0;
}
