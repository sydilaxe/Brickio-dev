/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The step editor: a lane's steps, locks, conditions and text; every button; tapping in and erasing against a clock;
 * and the page drawn inside its area at the TrimUI apps' sizes */
#include "../src/stepedit.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

static unsigned seed = 1;
static float rnd(void *ud) { (void)ud; seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0f; }

static void pct(int v, char *b, int n) { snprintf(b, (size_t)n, "%d%%", 100 + 5 * v); }
static void semi(int v, char *b, int n) { snprintf(b, (size_t)n, "%+d", v); }
static void cond(int v, char *b, int n) { snprintf(b, (size_t)n, "%s", sq_cond_name(v)); }
static const SteLock gate[] = {{"CHANCE", 0, -19, 0, pct}, {"PITCH", 1, -24, 24, semi}, {"WHEN", 5, 0, SQ_NCOND - 1, cond}};
static const SteLane info[6] = {{"A", 0x80ff80, gate, 3},     {"A stutter", 0x80ff80, gate, 1}, {"B", 0xffc040, gate, 3},
                                {"B stutter", 0xffc040, gate, 1}, {"cross", 0xffffff, NULL, 0}, {"cross stutter", 0xffffff, gate, 2}};
static SqLane lane[6];
static double clock_at = -1;
static int last_lane, last_what, changes;
static char said[128];
static void changed(int l, int what, void *ud) { (void)ud; last_lane = l, last_what = what, changes++; }
static double now(int l, void *ud) { (void)l, (void)ud; return clock_at; }
static void note(int l, char *b, int n, void *ud) { (void)l, (void)ud; snprintf(b, (size_t)n, "1/16"); }
static void say(const char *s, void *ud) { (void)ud; snprintf(said, sizeof said, "%s", s); }

static StepEdit ed = {.title = "STEPS", .close = "START+Y", .info = info, .lane = lane, .n = 6, .max_len = 16,
                      .changed = changed, .now = now, .note = note, .say = say, .rnd = rnd};
#define L2 PN_BIT(PN_L2)
static int press(int b) { return ste_button(&ed, b, 0, 0); }
static int press2(int b) { return ste_button(&ed, b, L2, 0); }

static void fresh(void)
{
    memset(lane, 0, sizeof lane);
    for (int i = 0; i < 6; i++) lane[i].len = 16, sq_even(&lane[i], 4);
    ed.lk = 0, ed.step = 0, ed.clip_ok = 0, changes = 0;
    ste_open(&ed, 0);
}

static void test_lane(void)
{
    SqLane l = {.len = 16};
    sq_even(&l, 4);
    CHECK(l.on == 0x1111 && sq_hits(&l) == 4, "4 of 16: %x", (unsigned)l.on);
    CHECK(sq_hit(&l, 4) && sq_hit(&l, 20) && sq_hit(&l, -4) && !sq_hit(&l, 5), "round the lane");
    l.len = 5, sq_even(&l, 3);
    CHECK(sq_hits(&l) == 3, "3 of 5");
    l.len = 32, sq_even(&l, 32);
    CHECK(l.on == 0xffffffffu && sq_hits(&l) == 32, "all 32");
    sq_even(&l, 0);
    CHECK(!l.on, "none");
    /* a step out loses its locks; shorter and longer again keeps what was past the end */
    l.len = 16, sq_set(&l, 15, 1), sq_set(&l, 2, 1), l.lock[2][1] = 7;
    l.len = 8;
    CHECK(sq_hits(&l) == 1, "shorter");
    l.len = 16;
    CHECK(sq_hits(&l) == 2, "longer again");
    sq_turn(&l, 1);
    CHECK(l.on == (1u << 0 | 1u << 3) && l.lock[3][1] == 7 && !l.lock[2][1], "turned with its locks: %x", (unsigned)l.on);
    sq_turn(&l, -1);
    CHECK(l.on == (1u << 15 | 1u << 2) && l.lock[2][1] == 7, "and back");
    sq_set(&l, 2, 0);
    CHECK(!sq_locked(&l, 2), "no locks left on a step taken out");
    for (int k = 0; k < 500; k++) {
        l.len = (uint8_t)(1 + k % 32);
        sq_dice(&l, rnd, NULL);
        CHECK(sq_hits(&l) >= 1 && sq_hits(&l) <= l.len, "dice %d of %d", sq_hits(&l), l.len);
    }
}

static void test_cond(void)
{
    int n[SQ_NCOND] = {0};
    for (int c = 0; c < SQ_NCOND; c++)
        for (long p = 0; p < 12; p++) n[c] += sq_cond(c, p);
    static const int want[SQ_NCOND] = {12, 6, 6, 4, 4, 4, 3, 3, 3, 3, 1, 11};
    for (int c = 0; c < SQ_NCOND; c++) CHECK(n[c] == want[c], "condition %d plays %d of 12", c, n[c]);
    CHECK(sq_cond(SQ_COND_2OF3, 1) && !sq_cond(SQ_COND_2OF3, 0) && sq_cond(SQ_COND_4OF4, 7), "on their pass");
    CHECK(!*sq_cond_name(0) && !*sq_cond_name(99) && !strcmp(sq_cond_name(SQ_COND_1OF2), "1:2"), "names");
}

static void test_text(void)
{
    char t[SQ_TEXT];
    SqLane a = {.len = 16, .own = 1}, b = {.len = 7, .off = 1};
    a.on = 0x80000005u, a.lock[0][0] = -19, a.lock[2][5] = 11, a.lock[31][3] = 127;
    CHECK(sq_write(&a, t, sizeof t) > 0, "written");
    CHECK(sq_read(&b, t) && b.on == a.on && b.own == 1 && !memcmp(a.lock, b.lock, sizeof a.lock), "read back: %s", t);
    CHECK(b.len == 7 && b.off == 1, "its length and off are the app's");
    memset(a.lock, -127, sizeof a.lock), a.on = 0xffffffffu;
    CHECK(sq_write(&a, t, sizeof t) > 0 && sq_read(&b, t) && !memcmp(a.lock, b.lock, sizeof a.lock), "the longest fits");
    CHECK(!sq_write(&a, t, 40), "too short a buffer says so");
    SqLane was = b;
    CHECK(!sq_read(&b, "") && !sq_read(&b, "hello") && !sq_read(&b, "7 1") && !memcmp(&b, &was, sizeof b), "not a lane: left");
    static const char *const odd[] = {"1 ff 99:1,2", "1 ff 3:", "1 ff 3:1,,2", "1 ff 0:4 -3:1", "1 ff 1:9999,-9999,1,1,1,1,1,1", "1 zz", "1 ff 3"};
    for (unsigned i = 0; i < sizeof odd / sizeof *odd; i++) sq_read(&b, odd[i]);
    CHECK(sq_read(&b, "1 ff 1:9999,-9999") && b.lock[0][0] == 127 && b.lock[0][1] == -127, "brought in range");
}

static void test_buttons(void)
{
    fresh();
    ste_close(&ed);
    CHECK(!press(PN_A) && !changes, "closed: nothing");
    fresh();
    /* the first step changed keeps the beat */
    press(PN_RIGHT);
    CHECK(press(PN_A) && lane[0].own && lane[0].on == 0x1113 && last_what == STE_STEP && !last_lane, "a step: %x", (unsigned)lane[0].on);
    ste_button(&ed, PN_A, 0, 1);
    CHECK(lane[0].on == 0x1113, "A held doesn't flicker");
    press(PN_A);
    CHECK(lane[0].on == 0x1111, "off");
    press(PN_LEFT), press(PN_LEFT);
    CHECK(ed.step == 15, "round the end");
    /* locks: X sets the step */
    press(PN_B);
    CHECK(sq_hit(&lane[0], 15) && lane[0].lock[15][0] == -1 && strstr(said, "95%"), "chance 95: %s", said);
    for (int i = 0; i < 40; i++) ste_button(&ed, PN_B, 0, i);
    CHECK(lane[0].lock[15][0] == -19, "to its end");
    press(PN_SELECT), press(PN_X);
    CHECK(lane[0].lock[15][1] == 1 && strstr(said, "PITCH +1"), "%s", said);
    char w[64];
    ste_where(&ed, w, sizeof w);
    CHECK(!strcmp(w, "A, step 16: on, PITCH +1"), "%s", w);
    /* copied, pasted on one, then on every step */
    press2(PN_L1), press(PN_RIGHT), press(PN_RIGHT), press2(PN_R1);
    CHECK(ed.step == 1 && lane[0].lock[1][1] == 1 && !lane[0].lock[4][1], "pasted on one");
    ste_button(&ed, PN_L2, 0, 0);
    press2(PN_R1);
    CHECK(lane[0].lock[0][1] == 1 && lane[0].lock[4][0] == -19 && !lane[0].lock[2][1], "and on all that play");
    press2(PN_Y);
    CHECK(!sq_locked(&lane[0], 1) && sq_hit(&lane[0], 1), "its locks cleared, not the step");
    /* a lane with fewer locks takes only its own */
    press(PN_DOWN), press2(PN_R1);
    CHECK(ed.sel == 1 && lane[1].lock[1][0] == -19 && !lane[1].lock[1][1], "a paste keeps to the lane's locks");
    press(PN_UP), press(PN_UP);
    CHECK(ed.sel == 5, "round the lanes");
    /* length, turn, even */
    fresh();
    press(PN_LEFT), press2(PN_DOWN);
    CHECK(lane[0].len == 15 && last_what == STE_LEN && ed.step == 14 && !lane[0].own, "shorter, still even");
    press2(PN_UP), press2(PN_UP);
    CHECK(lane[0].len == 16, "no longer than max_len");
    press2(PN_RIGHT);
    CHECK(lane[0].own && lane[0].on == 0x2222, "turned");
    changes = 0, press2(PN_A);
    CHECK(!lane[0].own && last_what == STE_EVEN && changes == 1 && sq_hits(&lane[0]) == 4, "even again, as many");
    press2(PN_A);
    CHECK(lane[0].own && lane[0].on == 0x2222, "steps, the same beat");
    /* a lane that's off: A turns it on first */
    lane[0].off = 1, press(PN_A);
    CHECK(!lane[0].off && last_what == STE_ON && lane[0].on == 0x2222, "on, its steps as they were");
    press(PN_Y);
    CHECK(lane[0].own && sq_hits(&lane[0]) >= 1, "dice");
    CHECK(!press(PN_START), "START is the app's");
    /* a lane without locks */
    ed.sel = 4, press(PN_X), press(PN_SELECT);
    CHECK(!lane[4].own, "no locks: X does nothing");
    press2(PN_L1), press2(PN_R1);
}

static void test_play(void)
{
    fresh();
    clock_at = -1, press(PN_R1);
    CHECK(!lane[0].own && strstr(said, "while it plays"), "stopped: %s", said);
    clock_at = 16 + 5.6, press(PN_R1); /* a little early for step 7 */
    CHECK(lane[0].own && sq_hit(&lane[0], 6) && ed.step == 6, "tapped on the nearest");
    clock_at = 15.8, press(PN_R1);
    CHECK(sq_hit(&lane[0], 0) && ed.step == 0 && sq_hits(&lane[0]) == 5, "the end's is the next first step's; never cleared");
    /* erasing: what passes while L1 is held, and only then */
    clock_at = 3.5, press(PN_L1);
    for (; clock_at < 9; clock_at += 0.25) ste_tick(&ed, 1);
    CHECK(lane[0].on == (0x1111u & ~0x110u), "erased 4 and 8 (and 6): %x", (unsigned)lane[0].on);
    ste_tick(&ed, 0), clock_at = 12.5, ste_tick(&ed, 1);
    CHECK(sq_hit(&lane[0], 12), "let go: no more");
    press2(PN_L1), ste_tick(&ed, 1);
    CHECK(sq_hit(&lane[0], 12), "L2 + L1 copies, it doesn't erase");
    clock_at = -1;
}

/* ---- the drawing, inside its area */
static int ax, ay, aw, ah, cw, lh, outside;
static char seen[8192];
static void fill(int x, int y, int w, int h, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (x < ax || y < ay || x + w > ax + aw || y + h > ay + ah || w < 1 || h < 1) outside++;
}
static void text(int x, int y, const char *s, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (strlen(seen) + strlen(s) + 2 < sizeof seen) strcat(seen, s), strcat(seen, "|");
    if (x < ax || y < ay || x + (int)strlen(s) * cw > ax + aw || y + lh > ay + ah) outside++;
}
static void test_draw(void)
{
    static const int size[][4] = {{640, 480, 10, 20}, {640, 480, 8, 18}, {640, 480, 11, 22}, {1024, 768, 12, 24}, {320, 240, 6, 10}};
    for (unsigned k = 0; k < sizeof size / sizeof *size; k++)
        for (int m = 0; m < 4; m++) {
            fresh();
            aw = size[k][0], ah = size[k][1], cw = size[k][2], lh = size[k][3];
            UapDraw d = {fill, text, cw, lh, 0x010101, 0, 0x404040, 0xffffff, 0xe0e0e0, 0x808080, 0x304030, 0x80ff80, 0xff4040, NULL};
            ed.max_len = m == 3 ? 32 : 16;
            if (m == 3) lane[2].len = 32;
            ed.step = 5, press(PN_X), press(PN_SELECT), press(PN_X), clock_at = m ? 4.5 : -1;
            ed.sel = m == 2 ? 4 : m;
            lane[3].off = 1;
            outside = 0, seen[0] = 0;
            ste_draw(&ed, &d, 0, 0, aw, ah, m == 1);
            CHECK(!outside, "%d x %d, font %d x %d, %d: %d outside", aw, ah, cw, lh, m, outside);
            CHECK(strstr(seen, "STEPS|") && strstr(seen, "A stutter|") && strstr(seen, m == 1 ? "turn it" : "START+Y"), "words: %s", seen);
            if (!m && k < 4) CHECK(strstr(seen, "|+1|"), "the lock in its box: %s", seen);
        }
    /* an app's own names for the buttons, in both hints */
    ed.down = "Y", ed.hold = "B", ed.dice = "SEL";
    for (int m = 0; m < 2; m++) {
        seen[0] = 0;
        const UapDraw d = {fill, text, 10, 18, 0x010101, 0, 0x404040, 0xffffff, 0xe0e0e0, 0x808080, 0x304030, 0x80ff80, 0xff4040, NULL};
        ste_draw(&ed, &d, 0, 0, 640, 456, m);
        CHECK(m ? strstr(seen, "SEL dice") != NULL : strstr(seen, "X/Y change") && strstr(seen, "hold B:") && !strstr(seen, "Y dice"), "own names: %s", seen);
    }
    ed.down = ed.hold = ed.dice = NULL;
    clock_at = -1, ed.max_len = 16;
}

int main(void)
{
    test_lane();
    test_cond();
    test_text();
    test_buttons();
    test_play();
    test_draw();
    if (fails) printf("%d failed\n", fails);
    else printf("stepedit: ok\n");
    return fails != 0;
}
