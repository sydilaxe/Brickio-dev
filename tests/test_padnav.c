/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The shared control scheme: what each button means, the repeats and their pace, L2 fine and its tap, START's
 * tap and combos, the value steps, list moves and the place kept between starts */
#include "../src/padnav.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

static PadNav p;
static unsigned now;
static PnAction a;

static int press(int b) { return pn_button(&p, b, 1, now, &a); }
static int release(int b) { return pn_button(&p, b, 0, now, &a); }

/* run the clock from now to until in 16 ms frames; count the repeats of each kind */
static int run(unsigned until, int *changes, int *coarse, int *fine)
{
    int n = 0;
    PnAction r[8];
    while (now < until) {
        now += 16;
        int k = pn_tick(&p, now, r, 8);
        for (int i = 0; i < k; i++) {
            n++;
            if (r[i].kind == PN_CHANGE) {
                if (changes) (*changes)++;
                if (coarse && r[i].speed == PN_COARSE) (*coarse)++;
                if (fine && r[i].speed == PN_FINE) (*fine)++;
            }
        }
    }
    return n;
}

static void test_meanings(void)
{
    pn_init(&p);
    now = 1000;
    CHECK(press(PN_UP) && a.kind == PN_MOVE && a.dy == -1 && a.dx == 0 && a.repeat == 0, "up moves up");
    release(PN_UP);
    CHECK(press(PN_RIGHT) && a.kind == PN_MOVE && a.dx == 1, "right moves right");
    release(PN_RIGHT);
    CHECK(press(PN_X) && a.kind == PN_CHANGE && a.dir == 1 && a.speed == PN_NORMAL, "X changes up");
    release(PN_X);
    CHECK(press(PN_B) && a.kind == PN_CHANGE && a.dir == -1, "B changes down");
    release(PN_B);
    CHECK(press(PN_A) && a.kind == PN_PRESS, "A presses");
    release(PN_A);
    CHECK(press(PN_Y) && a.kind == PN_DICE, "Y rolls the dice");
    release(PN_Y);
    CHECK(press(PN_R1) && a.kind == PN_BUTTON && a.button == PN_R1, "R1 is the app's");
    CHECK(!release(PN_R1), "R1 is not a tap modifier");
    CHECK(!pn_button(&p, PN_COUNT, 1, now, &a) && !pn_button(&p, -1, 1, now, &a), "out of range ignored");
}

static void test_l2(void)
{
    pn_init(&p);
    now = 5000;
    press(PN_L2);
    CHECK(a.kind == PN_BUTTON && a.button == PN_L2, "L2's press is the app's to see");
    CHECK(press(PN_X) && a.kind == PN_CHANGE && a.speed == PN_FINE && (a.mods & PN_BIT(PN_L2)), "L2 + X: fine");
    release(PN_X);
    CHECK(!release(PN_L2), "L2 used for fine: no tap");
    press(PN_L2);
    now += 400;
    CHECK(release(PN_L2) && a.kind == PN_TAP && a.button == PN_L2, "L2 alone: a tap (however long)");
    press(PN_L2);
    press(PN_UP);
    CHECK(a.kind == PN_MOVE && (a.mods & PN_BIT(PN_L2)), "L2 + up: a move carrying L2");
    release(PN_UP);
    CHECK(!release(PN_L2), "L2 + d-pad: no tap");
    press(PN_L2);
    pn_use(&p, PN_L2);
    CHECK(!release(PN_L2), "pn_use: no tap");

    /* held with L2: fine all the way, never coarse, never the fast pace */
    pn_init(&p);
    now = 10000;
    press(PN_L2);
    press(PN_X);
    int ch = 0, co = 0, fi = 0;
    run(now + 3000, &ch, &co, &fi);
    CHECK(co == 0 && fi == ch && ch > 30 && ch < 45, "L2 + X held 3 s: %d fine steps, %d coarse", ch, co);
}

static void test_start(void)
{
    pn_init(&p);
    now = 20000;
    press(PN_START);
    CHECK(release(PN_START) && a.kind == PN_TAP && a.button == PN_START, "START tapped: a tap");
    press(PN_START);
    CHECK(press(PN_UP) && a.kind == PN_MOVE && (a.mods & PN_BIT(PN_START)) && !(a.mods & PN_BIT(PN_L2)), "START + up");
    release(PN_UP);
    CHECK(!release(PN_START), "START + up: no tap");
    /* a tap modifier pressed under another: both are combos */
    press(PN_START);
    press(PN_L2);
    CHECK(a.kind == PN_BUTTON && (a.mods & PN_BIT(PN_START)), "L2 under START");
    CHECK(release(PN_L2) && a.kind == PN_TAP && (a.mods & PN_BIT(PN_START)), "L2 tapped under START: a tap carrying START");
    CHECK(!release(PN_START), "START + L2: START no tap");
    p.tap_mods = PN_BIT(PN_L2);
    press(PN_START);
    CHECK(!release(PN_START), "START not a tap modifier for this app");
}

static void test_repeats(void)
{
    pn_init(&p);
    now = 30000;
    press(PN_DOWN);
    CHECK(run(now + 300, NULL, NULL, NULL) == 0, "no repeat before the delay");
    int n = run(now + 1100, NULL, NULL, NULL);
    CHECK(n >= 8 && n <= 11, "d-pad: steady pace, %d moves in 1.1 s", n);
    n = run(now + 2000, NULL, NULL, NULL);
    CHECK(n >= 16 && n <= 20, "d-pad does not speed up: %d in 2 s", n);
    release(PN_DOWN);
    CHECK(run(now + 1000, NULL, NULL, NULL) == 0, "let go: no more");

    pn_init(&p);
    now = 40000;
    press(PN_X);
    int ch = 0, co = 0;
    run(now + 1500, &ch, &co, NULL);
    CHECK(ch >= 14 && ch <= 18, "X: %d changes in the first 1.5 s", ch);
    CHECK(co > 0, "then coarse steps (%d)", co);
    int ch2 = 0;
    run(now + 1000, &ch2, NULL, NULL);
    CHECK(ch2 >= 28 && ch2 <= 63, "faster after 1.5 s: %d in 1 s", ch2);
    release(PN_X);

    pn_init(&p);
    now = 50000;
    press(PN_A);
    press(PN_Y);
    CHECK(run(now + 2000, NULL, NULL, NULL) == 0, "A and Y do not repeat");
    release(PN_A);
    release(PN_Y);

    /* a slow frame: one repeat, no burst after */
    pn_init(&p);
    now = 60000;
    press(PN_B);
    PnAction r[16];
    now += 2000;
    CHECK(pn_tick(&p, now, r, 16) == 1, "one repeat after a 2 s frame");
    now += 16;
    CHECK(pn_tick(&p, now, r, 16) == 0, "and none straight after it");
    release(PN_B);

    /* a second down without an up, pn_release_all */
    pn_init(&p);
    press(PN_X);
    CHECK(!press(PN_X), "a second down ignored");
    pn_release_all(&p);
    CHECK(!pn_held(&p, PN_X) && run(now + 1000, NULL, NULL, NULL) == 0, "release_all");
}

static void test_steps(void)
{
    PnAction up = {.kind = PN_CHANGE, .dir = 1}, dn = {.kind = PN_CHANGE, .dir = -1};
    PnAction cup = up, fup = up;
    cup.speed = PN_COARSE, fup.speed = PN_FINE;
    CHECK(pn_step_int(5, &up, 0, 10, 0) == 6, "int up");
    CHECK(pn_step_int(10, &up, 0, 10, 0) == 10, "int clamped");
    CHECK(pn_step_int(10, &up, 0, 10, 1) == 0, "int wraps");
    CHECK(pn_step_int(0, &dn, 0, 10, 1) == 10, "int wraps down");
    CHECK(pn_step_int(64, &cup, 0, 127, 0) == 68, "coarse 0..127: 4");
    CHECK(pn_step_int(125, &cup, 0, 127, 1) == 127, "coarse wrap: to the end first");
    CHECK(pn_step_int(127, &cup, 0, 127, 1) == 0, "then round");
    CHECK(pn_step_int(3, &cup, 0, 10, 0) == 4, "coarse on a short range: 1");
    CHECK(pn_step_int(5, &fup, 0, 10, 0) == 6, "fine int: 1");
    CHECK(fabsf(pn_step_float(0.5f, &up, 0.01f, 0, 1) - 0.51f) < 1e-6f, "float step");
    CHECK(fabsf(pn_step_float(0.5f, &fup, 0.01f, 0, 1) - 0.502f) < 1e-6f, "float fine");
    CHECK(fabsf(pn_step_float(0.5f, &cup, 0.01f, 0, 1) - 0.55f) < 1e-6f, "float coarse");
    CHECK(pn_step_float(0.999f, &cup, 0.01f, 0, 1) == 1.f, "float clamped");
}

static int not_header(int row, void *ud) { (void)ud; return row % 4 != 0; } /* rows 0, 4, 8: headers */
static int none(int row, void *ud) { (void)row, (void)ud; return 0; }

static void test_list(void)
{
    CHECK(pn_list_move(1, 10, 1, NULL, NULL) == 2, "down");
    CHECK(pn_list_move(9, 10, 1, NULL, NULL) == 0, "down wraps");
    CHECK(pn_list_move(0, 10, -1, NULL, NULL) == 9, "up wraps");
    CHECK(pn_list_move(3, 10, 1, not_header, NULL) == 5, "skips a header");
    CHECK(pn_list_move(1, 10, -1, not_header, NULL) == 9, "skips a header round the top");
    CHECK(pn_list_move(2, 10, 1, none, NULL) == 2, "none ok: stays");
    CHECK(pn_list_move(0, 0, 1, NULL, NULL) == 0, "empty list");
    CHECK(pn_list_move(-1, 5, 1, NULL, NULL) == 0, "from nowhere, down: the first");
}

static int rows_on(int page) { return page == 2 ? 3 : 10; }
static int cols_on(int page) { return page == 1 ? 2 : 1; }

static void test_place(void)
{
    PnPlace pl, back;
    pn_place_init(&pl);
    pl.page = 3, pl.row[3] = 5, pl.col[1] = 1, pl.row[23] = 2;
    const char *path = "build/test_padnav_place.txt";
    CHECK(pn_place_save(&pl, path) == 0, "saved");
    pn_place_init(&back);
    CHECK(pn_place_load(&back, path) == 0, "loaded");
    CHECK(!memcmp(&pl, &back, sizeof pl), "the same back");
    CHECK(pn_place_load(&back, "build/no-such-place.txt") == -1, "missing file");

    /* inside an app's own file */
    FILE *f = tmpfile();
    fprintf(f, "volume=3\n");
    pn_place_write(&pl, f);
    fprintf(f, "tempo=120\n");
    rewind(f);
    char line[128];
    int theirs = 0;
    pn_place_init(&back);
    while (fgets(line, sizeof line, f))
        if (!pn_place_line(&back, line)) theirs++;
    fclose(f);
    CHECK(theirs == 2 && !memcmp(&pl, &back, sizeof pl), "app's lines left to it (%d)", theirs);
    CHECK(pn_place_line(&back, "place.row.99=4\n") == 1 && pn_place_line(&back, "place.future=1\n") == 1, "odd ones");

    pl.page = 9, pl.row[2] = 7, pl.col[0] = 3, pl.col[1] = 4, pl.row[3] = -2;
    pn_place_clamp(&pl, 4, rows_on, cols_on);
    CHECK(pl.page == 3 && pl.row[2] == 2 && pl.col[0] == 0 && pl.col[1] == 1 && pl.row[3] == 0, "clamped");
    CHECK(pl.row[23] == 0, "pages past the app's: row 0");
}

int main(void)
{
    test_meanings();
    test_l2();
    test_start();
    test_repeats();
    test_steps();
    test_list();
    test_place();
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("padnav ok\n");
    return 0;
}
