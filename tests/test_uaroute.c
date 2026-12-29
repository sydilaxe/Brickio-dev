/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The routing page: the plan on interfaces of 1 .. 8 channels, the copies, the hand-over and its dip, the presets,
 * the page's rows and buttons, its drawing at the TrimUI apps' sizes, the pop-up's row and the file (TrimFX's
 * first one too) */
#include "../src/uaroute.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

/* the pop-up, stood in */
static int popup_open = 1;
void uap_open(int on) { popup_open = on; }

/* ---- an effect app (TrimFX's four modules) and a synth (five strings) */
static const UarLaneInfo FX[4] = {{"TONE", UAR_LANE_INPUT | UAR_LANE_CHAIN},
                                  {"MOD", UAR_LANE_INPUT | UAR_LANE_CHAIN},
                                  {"DELAY", UAR_LANE_INPUT | UAR_LANE_CHAIN},
                                  {"REVERB", UAR_LANE_INPUT | UAR_LANE_CHAIN}};
static const UarLaneInfo STR[5] = {{"STRING 1", 0}, {"STRING 2", 0}, {"STRING 3", 0}, {"STRING 4", 0}, {"STRING 5", 0}};
static const UarPreset FXP[3] = {{"CHAIN", uar_fill_chain}, {"PER EFFECT", uar_fill_pairs}, {"PARALLEL", uar_fill_parallel}};
static void mix_only(UarRouting *r, int n) { uar_fill_mix(r, n); }
static const UarPreset STP[2] = {{"MIX ONLY", mix_only}, {"STEMS", uar_fill_stems}};

static int changes, ch_in = 8, ch_out = 8, fx_order[4] = {0, 1, 2, 3};
static void on_change(void *ud) { (void)ud; changes++; }
static void chans(UarChannels *c, void *ud) { (void)ud; c->in_ch = ch_in, c->out_ch = ch_out, c->in_pair = 0, c->out_pair = 0; }
static void order(int *o, void *ud) { (void)ud; memcpy(o, fx_order, sizeof fx_order); }

/* ---- the drawing, checked against the area */
static int ax, ay, aw, ah, outside, cw = 8;
static char seen[16384];
static void fill(int x, int y, int w, int h, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (x < ax || y < ay || x + w > ax + aw || y + h > ay + ah) outside++;
}
static void text(int x, int y, const char *s, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    int n = (int)strlen(s);
    if (strlen(seen) + (size_t)n + 2 < sizeof seen) strcat(seen, s), strcat(seen, "|");
    if (x < ax || y < ay || x + n * cw > ax + aw || y + 16 > ay + ah) outside++;
}
static void draw_at(UarPage *p, int w, int h, int c, int lh)
{
    UapDraw d = {fill, text, c, lh, 0x101010, 0x202020, 0x808080, 0xffffff, 0xe0e0e0, 0x808080, 0x304030, 0x80ff80, 0xff4040, NULL};
    ax = 0, ay = 0, aw = w, ah = h, outside = 0, cw = c, seen[0] = 0;
    uar_page_draw(p, &d, 0, 0, w, h);
}

static void ramp(float *in, int ch, int frames)
{
    for (int i = 0; i < frames; i++)
        for (int c = 0; c < ch; c++) in[i * ch + c] = (float)(c + 1) + 0.001f * (float)i;
}

static unsigned out_gone;
unsigned ua_out_missing(void);
unsigned ua_out_missing(void) { return out_gone; } /* (usbaudio.c's) */

int main(void)
{
    UarRouting r;
    UarPlan p;
    memset(&r, 0, sizeof r);

    /* ---- the plan: the chain on 8 channels */
    uar_fill_chain(&r, 4);
    CHECK(uar_is_chain(&r, 4), "chain");
    uar_resolve(&p, &r, 4, NULL, 8, 8, 1, 2);
    CHECK(p.main_in_c == 2 && p.main_in_n == 2 && p.main_out_c == 4 && p.main_out_n == 2, "the pop-up's pairs");
    CHECK(p.l[0].src == UAR_SRC_CH && p.l[0].in_c == 2 && p.l[0].in_n == 2, "the first hears the main input");
    for (int m = 1; m < 4; m++) CHECK(p.l[m].src == UAR_SRC_PREV, "lane %d from the one before", m);
    for (int m = 0; m < 3; m++) CHECK(p.l[m].to_next && !p.l[m].to_mix, "lane %d on to the next", m);
    CHECK(!p.l[3].to_next && p.l[3].to_mix && !p.any_own && !p.any_input, "the last into the mix");
    /* a pop-up pair the interface hasn't (a swap between the readings): 1-2 */
    uar_resolve(&p, &r, 4, NULL, 2, 2, 3, 3);
    CHECK(p.main_in_c == 0 && p.main_out_c == 0 && p.main_out_n == 2, "pairs past the interface: 1-2");
    /* a one-channel interface: the main pair is its one channel; no input at all: silence */
    uar_resolve(&p, &r, 4, NULL, 0, 1, 0, 0);
    CHECK(p.main_out_n == 1 && p.main_in_n == 0 && p.l[0].src == UAR_SRC_SILENT, "mono out, no input");

    /* ---- PER EFFECT on a 6-channel interface: the fourth pair isn't there */
    uar_fill_pairs(&r, 4);
    uar_resolve(&p, &r, 4, NULL, 6, 6, 0, 0);
    for (int m = 0; m < 3; m++)
        CHECK(p.l[m].src == UAR_SRC_CH && p.l[m].in_c == 2 * m && p.l[m].own_c == 2 * m && p.l[m].own_n == 2 && !p.l[m].to_mix,
              "lane %d on its own pair, out of the mix", m);
    CHECK(p.l[3].src == UAR_SRC_SILENT && p.l[3].in_missing, "an input not there: silence");
    CHECK(p.l[3].own_n == 0 && p.l[3].out_missing && p.l[3].to_mix, "an output not there: into the mix");
    CHECK(p.any_own && p.any_input, "lanes apart");
    /* 5 channels: 5-6 is channel 5 alone */
    uar_resolve(&p, &r, 4, NULL, 5, 5, 0, 0);
    CHECK(p.l[2].in_n == 1 && p.l[2].own_n == 1 && p.l[2].own_c == 4, "half a pair: its first channel, mono");

    /* ---- ON TO the next only when the next takes it; a mono input and MISO; the order */
    uar_fill_chain(&r, 4);
    r.l[2].in = UAR_IN_CH + 4, r.l[2].mono = 1; /* DELAY from IN 5, mono out */
    uar_resolve(&p, &r, 4, NULL, 8, 8, 0, 0);
    CHECK(!p.l[1].to_next && p.l[1].to_mix, "MOD: DELAY has its own in, so into the mix");
    CHECK(p.l[2].src == UAR_SRC_CH && p.l[2].in_c == 4 && p.l[2].in_n == 1 && p.l[2].mono, "IN 5, mono");
    CHECK(p.l[3].src == UAR_SRC_PREV, "REVERB still from DELAY");
    r.l[2].in = UAR_IN_PAIR + 2;
    uar_resolve(&p, &r, 4, NULL, 8, 8, 0, 0);
    CHECK(!p.l[2].mono, "mono applies to one channel only");
    int o[4] = {0, 3, 1, 2};
    uar_fill_chain(&r, 4);
    uar_resolve(&p, &r, 4, o, 8, 8, 0, 0);
    CHECK(p.order[1] == 3 && p.l[3].src == UAR_SRC_PREV && p.l[2].to_mix && !p.l[2].to_next && p.l[1].to_next, "the order");
    int bad[4] = {0, 0, 1, 2};
    uar_resolve(&p, &r, 4, bad, 8, 8, 0, 0);
    CHECK(p.order[1] == 1 && p.order[3] == 3, "an order that isn't one: as listed");

    /* ---- stems (a synth, no inputs), kept in the mix; and leaving it */
    memset(&r, 0, sizeof r);
    uar_fill_stems(&r, 5);
    uar_resolve(&p, &r, 5, NULL, 0, 8, 0, 0);
    for (int m = 0; m < 5; m++)
        CHECK(p.l[m].own_c == 2 + m && p.l[m].own_n == 1 && p.l[m].to_mix && p.l[m].src == UAR_SRC_SILENT, "string %d on %d", m, 3 + m);
    r.l[0].keep = 0;
    uar_resolve(&p, &r, 5, NULL, 0, 4, 0, 0);
    CHECK(!p.l[0].to_mix && p.l[0].own_c == 2, "string 1 leaves the mix");
    CHECK(p.l[2].out_missing && p.l[2].to_mix, "string 3 past 4 channels: in the mix");
    /* 0.12.0: an interface pulled out from between others: its channels are there in number only */
    int mc0;
    out_gone = 0x0c;
    CHECK(!uar_out_chans(UAR_OUT_PAIR + 1, 8, &mc0) && !uar_out_chans(UAR_OUT_CH + 3, 8, &mc0), "3-4 pulled out");
    CHECK(uar_out_chans(UAR_OUT_PAIR + 2, 8, &mc0) == 2 && mc0 == 4, "5-6 still there");
    out_gone = 0;

    /* ---- the copies */
    {
        float in[64 * 8], st[64 * 2], out[64 * 3];
        ramp(in, 8, 64);
        CHECK(!uar_take(NULL, 8, 0, 2, st, 64) && !uar_take(in, 8, 8, 1, st, 64) && !uar_take(in, 8, 0, 0, st, 64), "nothing");
        CHECK(uar_take(in, 8, 2, 2, st, 64) && st[0] == 3.f && st[1] == 4.f && st[2 * 63 + 1] == in[63 * 8 + 3], "a pair");
        CHECK(uar_take(in, 8, 4, 1, st, 64) && st[0] == 5.f && st[1] == 5.f, "one channel to both sides");
        CHECK(uar_take(in, 7, 6, 2, st, 64) && st[0] == 7.f && st[1] == 7.f, "half a pair");
        memset(out, 0, sizeof out);
        for (int i = 0; i < 64; i++) st[2 * i] = 1.f, st[2 * i + 1] = 3.f;
        uar_put(out, 3, 0, 2, st, 64);
        uar_put(out, 3, 0, 2, st, 64);
        CHECK(out[0] == 2.f && out[1] == 6.f && out[2] == 0.f, "a pair, added");
        uar_put(out, 3, 2, 2, st, 64);
        CHECK(out[2] == 2.f && out[3 * 63 + 2] == 2.f, "a pair at the end of an odd count: (L + R) / 2");
        uar_put(out, 3, 3, 1, st, 64);
        uar_put(out, 3, 5, 2, st, 64);
        CHECK(out[3 * 63 + 2] == 2.f, "never past out_ch");
        uar_fill_pairs(&r, 4);
        uar_resolve(&p, &r, 4, NULL, 8, 3, 0, 0);
        memset(out, 0, sizeof out);
        CHECK(uar_take_lane(&p, 1, in, 8, st, 64) && st[0] == 3.f, "lane 2's input");
        CHECK(!uar_take_lane(&p, 9, in, 8, st, 64), "no such lane");
        uar_put_lane(&p, 1, out, 3, st, 64);
        CHECK(out[2] == 3.5f, "lane 2 on channel 3 alone");
        CHECK(uar_take_main(&p, in, 8, st, 64) && st[0] == 1.f && st[1] == 2.f, "the main input");
        uar_put_main(&p, out, 3, st, 64);
        CHECK(out[0] == 1.f && out[1] == 2.f, "the main output");
    }

    /* ---- the hand-over */
    {
        static UarBox box;
        static UarFollow fl;
        UarRouting t;
        float g0, g1;
        CHECK(!uar_box_take(&box, &t), "never published");
        uar_follow(&fl, &box, 64, 48000, &g0, &g1);
        CHECK(g0 == 0.f && g1 == 0.f && !fl.have, "silent until the first");
        uar_fill_chain(&r, 4);
        r.l[2].mono = 1, r.l[3].keep = 1, r.l[1].in = UAR_IN_CH + 7, r.l[1].out = UAR_OUT_CH + 7;
        uar_box_publish(&box, &r);
        CHECK(uar_box_take(&box, &t) && !memcmp(&t, &r, sizeof r), "a whole copy");
        uar_follow(&fl, &box, 64, 48000, &g0, &g1);
        CHECK(fl.have && g0 == 1.f && g1 == 1.f && !memcmp(&fl.cur, &r, sizeof r), "the first: at once");
        uar_fill_pairs(&r, 4);
        uar_box_publish(&box, &r);
        int blocks = 0, swapped = -1;
        float last = 1.f, prev_end = 1.f;
        for (; blocks < 40; blocks++) {
            uar_follow(&fl, &box, 64, 48000, &g0, &g1);
            CHECK(fabsf(g0 - prev_end) < 1e-6f, "the ramp is continuous");
            prev_end = g1;
            if (swapped < 0 && !memcmp(&fl.cur, &r, sizeof r)) {
                swapped = blocks;
                CHECK(g0 == 0.f && last == 0.f, "changed while silent");
            }
            last = g1;
            if (swapped >= 0 && g1 == 1.f) break;
        }
        CHECK(swapped >= 7 && swapped <= 9, "out over 10 ms (7.5 blocks of 64): %d", swapped);
        CHECK(blocks - swapped >= 7 && blocks - swapped <= 9, "back in over 10 ms: %d", blocks - swapped);
    }

    /* ---- the page: presets, keeping lanes to what they can do */
    UarRouting fx;
    memset(&fx, 0, sizeof fx);
    UarPage pg = {"ROUTING", "TrimFX", FX, 4, &fx, FXP, 3, order, chans, on_change, NULL, NULL, NULL, 0, 0};
    uar_page_apply(&pg, 0);
    CHECK(uar_page_which(&pg) == 0 && !strcmp(uar_page_preset_name(&pg), "CHAIN") && changes == 1, "CHAIN");
    fx.l[0].mono = 1; /* doesn't apply: still CHAIN */
    CHECK(uar_page_which(&pg) == 0, "what doesn't apply doesn't count");
    fx.l[0].in = UAR_IN_PAIR + 1;
    CHECK(uar_page_which(&pg) < 0 && !strcmp(uar_page_preset_name(&pg), "CUSTOM"), "CUSTOM");
    UarRouting syn;
    memset(&syn, 0, sizeof syn);
    syn.l[0].in = UAR_IN_PREV, syn.l[1].out = UAR_OUT_NEXT, syn.l[2].in = UAR_IN_PAIR;
    UarPage sp = {"ROUTING", NULL, STR, 5, &syn, STP, 2, NULL, chans, on_change, NULL, "a synth's line", NULL, 0, 0};
    uar_page_fix(&sp);
    CHECK(syn.l[0].in == UAR_IN_OFF && syn.l[1].out == UAR_OUT_MAIN && syn.l[2].in == UAR_IN_OFF, "a synth: no inputs, no chain");
    CHECK(uar_page_which(&sp) == 0, "MIX ONLY");
    uar_page_apply(&sp, 1);
    CHECK(uar_page_which(&sp) == 1 && syn.l[4].out == UAR_OUT_CH + 6 && syn.l[4].keep, "STEMS");

    /* ---- the page: rows and buttons */
    CHECK(!uar_page_button(&pg, UAP_A), "closed: buttons are the app's");
    uar_page_apply(&pg, 0);
    uar_page_open(&pg, 1);
    CHECK(uar_page_is_open(&pg) && pg.sel == 0, "open, at PRESET");
    changes = 0;
    uar_page_button(&pg, UAP_RIGHT);
    CHECK(uar_page_which(&pg) == 1 && changes == 1, "PRESET right: PER EFFECT");
    uar_page_button(&pg, UAP_LEFT);
    uar_page_button(&pg, UAP_LEFT);
    CHECK(uar_page_which(&pg) == 2, "left, left: PARALLEL (wraps)");
    uar_page_apply(&pg, 0);
    /* rows: PRESET, then each module IN, OUT */
    uar_page_button(&pg, UAP_DOWN); /* TONE IN */
    uar_page_button(&pg, UAP_RIGHT);
    CHECK(fx.l[0].in == UAR_IN_MAIN, "IN: FROM, then MAIN IN");
    for (int k = 0; k < 5; k++) uar_page_button(&pg, UAP_RIGHT);
    CHECK(fx.l[0].in == UAR_IN_CH + 0, "... the pairs, then IN 1");
    uar_page_button(&pg, UAP_DOWN); /* the MONO IN row now shows */
    uar_page_button(&pg, UAP_A);
    CHECK(fx.l[0].mono == 1, "MONO IN: A toggles it");
    uar_page_button(&pg, UAP_DOWN); /* TONE OUT */
    uar_page_button(&pg, UAP_LEFT);
    CHECK(fx.l[0].out == UAR_OUT_CH + 7, "OUT left from ON TO: wraps to OUT 8");
    uar_page_button(&pg, UAP_DOWN); /* IN MAIN MIX now shows */
    uar_page_button(&pg, UAP_X);
    CHECK(fx.l[0].keep == 1, "IN MAIN MIX");
    uar_page_button(&pg, UAP_UP), uar_page_button(&pg, UAP_UP), uar_page_button(&pg, UAP_UP), uar_page_button(&pg, UAP_UP);
    CHECK(pg.sel == 0, "up to PRESET");
    uar_page_button(&pg, UAP_UP);
    CHECK(pg.sel > 8, "wraps to the last row: %d", pg.sel);
    CHECK(!uar_page_button(&pg, UAP_MENU) && uar_page_is_open(&pg), "MENU: the app's");
    CHECK(uar_page_button(&pg, UAP_B) && !uar_page_is_open(&pg), "B closes it");

    /* ---- drawing: the area at the Brick's size and a smaller one; the values that matter */
    fx_order[1] = 3, fx_order[2] = 1, fx_order[3] = 2;
    uar_page_apply(&pg, 0);
    fx.l[2].in = UAR_IN_PAIR + 3; /* DELAY from 7-8: on 6 channels not there */
    ch_in = ch_out = 6;
    uar_page_open(&pg, 1);
    draw_at(&pg, 1024, 768, 12, 28);
    CHECK(!outside, "1024x768: inside");
    CHECK(strstr(seen, "ROUTING  -  TrimFX") && strstr(seen, "FROM REVERB") && strstr(seen, "ON TO REVERB"), "the order's names: %s", seen);
    CHECK(strstr(seen, "IN 7-8  NOT ON THIS INTERFACE") && strstr(seen, "HAS ITS OWN IN"), "not there, own in");
    CHECK(strstr(seen, "INTERFACE: 6 IN, 6 OUT   MAIN: IN 1-2, OUT 1-2 (hold MENU)|"), "the interface");
    draw_at(&pg, 640, 480, 8, 18);
    CHECK(!outside, "640x480: inside");
    /* scrolled: the last row selected */
    uar_page_button(&pg, UAP_UP);
    draw_at(&pg, 640, 300, 8, 18);
    CHECK(!outside, "scrolled: inside");
    CHECK(strstr(seen, "DELAY") && strstr(seen, "^"), "the last lane in view, and more above: %s", seen);
    uar_page_open(&pg, 0);
    draw_at(&pg, 640, 480, 8, 18);
    CHECK(!seen[0], "closed: nothing drawn");
    /* a synth: one row a lane, its name as the label */
    uar_page_open(&sp, 1);
    draw_at(&sp, 1024, 768, 12, 28);
    CHECK(!outside && strstr(seen, "STRING 5|  OUT|OUT 7  NOT HERE: INTO MAIN|  IN MAIN MIX|YES|") && strstr(seen, "a synth's line"),
          "a synth, STEMS: %s", seen);
    uar_page_apply(&sp, 0);
    draw_at(&sp, 1024, 768, 12, 28);
    CHECK(!outside && strstr(seen, "|STRING 5|MAIN OUT  (1-2)|"), "MIX ONLY: one row a string, its name the label: %s", seen);
    uar_page_open(&sp, 0);
    fx_order[1] = 1, fx_order[2] = 2, fx_order[3] = 3;

    /* ---- the pop-up's row */
    {
        char b[64];
        uar_page_apply(&pg, 1);
        uar_row_value(b, sizeof b, &pg);
        CHECK(!strcmp(b, "PER EFFECT  (A: open)"), "%s", b);
        uar_row_adjust(1, &pg);
        CHECK(uar_page_which(&pg) == 2, "the row steps the presets");
        popup_open = 1;
        uar_row_press(&pg);
        CHECK(!popup_open && uar_page_is_open(&pg), "A: the pop-up closes, the page opens");
        uar_page_open(&pg, 0);
    }

    /* ---- the file */
    {
        const char *path = "build/test_uaroute_routing.txt";
        uar_page_apply(&pg, 0);
        fx.l[1].in = UAR_IN_CH + 4, fx.l[1].mono = 1, fx.l[1].out = UAR_OUT_PAIR + 1, fx.l[1].keep = 1;
        fx.l[3].out = UAR_OUT_MAIN;
        UarRouting was = fx;
        CHECK(uar_save(&pg, path), "saved");
        FILE *f = fopen(path, "r");
        char txt[512] = "";
        size_t got = f ? fread(txt, 1, sizeof txt - 1, f) : 0;
        if (f) fclose(f);
        txt[got] = 0;
        CHECK(strstr(txt, "TONE=in:prev out:next\n") && strstr(txt, "MOD=in:5 out:3-4 mono keep\n") && strstr(txt, "REVERB=in:prev out:main\n"), "%s", txt);
        uar_page_apply(&pg, 1);
        CHECK(uar_load(&pg, path) && !memcmp(&fx, &was, sizeof fx), "read back");
        /* a card that fills up: not saved, and the file that was there stays (/dev/full: every write fails) */
        {
            char tmp[300];
            snprintf(tmp, sizeof tmp, "%s.tmp", path);
            CHECK(!symlink("/dev/full", tmp), "a full card's stand-in");
            fx.l[1].mono = !fx.l[1].mono;
            CHECK(!uar_save(&pg, path), "a full card: said");
            CHECK(uar_load(&pg, path) && !memcmp(&fx, &was, sizeof fx), "a full card: the routing before stays");
        }
        /* TrimFX's first: in (PREV 0, MAIN 1, pairs 2.., channels 6..), out, mono */
        f = fopen(path, "w");
        fputs("TONE=6,0,1\nMOD=0,1,0\nDELAY=3,3,0\nREVERB=99,0,0\nnonsense\n", f);
        fclose(f);
        uar_page_apply(&pg, 0);
        CHECK(uar_load(&pg, path), "TrimFX's");
        CHECK(fx.l[0].in == UAR_IN_CH && fx.l[0].mono && fx.l[0].out == UAR_OUT_NEXT, "TONE: IN 1 mono");
        CHECK(fx.l[1].in == UAR_IN_PREV && fx.l[1].out == UAR_OUT_MAIN, "MOD");
        CHECK(fx.l[2].in == UAR_IN_PAIR + 1 && fx.l[2].out == UAR_OUT_PAIR + 1, "DELAY 3-4");
        CHECK(fx.l[3].in == UAR_IN_PREV, "a value out of range: kept");
        /* a synth's file: an input it can't take is put right */
        f = fopen(path, "w");
        fputs("STRING 1=in:3-4 out:8\nSTRING 2=in:off out:next\nSTRING 3=out:9 in:4-5\n", f);
        fclose(f);
        uar_page_apply(&sp, 0);
        CHECK(uar_load(&sp, path), "a synth's");
        CHECK(syn.l[0].in == UAR_IN_OFF && syn.l[0].out == UAR_OUT_CH + 7, "STRING 1 on 8");
        CHECK(syn.l[1].out == UAR_OUT_MAIN && syn.l[2].out == UAR_OUT_MAIN, "next and nonsense: main");
        CHECK(!uar_load(&sp, "build/no/such/file"), "no file");
        remove(path);
    }

    /* a lane always in the mix: kept, and no IN MAIN MIX row */
    {
        static const UarLaneInfo MX[2] = {{"VOICE A", UAR_LANE_INPUT | UAR_LANE_MIXED}, {"MORPH", UAR_LANE_MIXED}};
        UarRouting mr;
        memset(&mr, 0, sizeof mr);
        mr.l[0] = (UarLane){UAR_IN_MAIN, UAR_OUT_PAIR + 1, 0, 0};
        mr.l[1] = (UarLane){UAR_IN_OFF, UAR_OUT_PAIR + 3, 0, 0};
        UarPage mp = {"ROUTING", NULL, MX, 2, &mr, NULL, 0, NULL, chans, on_change, NULL, NULL, NULL, 0, 0};
        ch_in = ch_out = 8;
        uar_page_fix(&mp);
        CHECK(mr.l[0].keep && mr.l[1].keep, "always in the mix: kept");
        uar_resolve(&p, &mr, 2, NULL, 8, 8, 0, 0);
        CHECK(p.l[0].to_mix && p.l[0].own_n == 2 && p.l[1].to_mix, "in the mix and on its own");
        uar_page_open(&mp, 1);
        draw_at(&mp, 1024, 768, 12, 28);
        CHECK(!outside && !strstr(seen, "IN MAIN MIX") && strstr(seen, "MORPH|OUT 7-8|"), "no IN MAIN MIX row: %s", seen);
        uar_page_open(&mp, 0);
    }

    CHECK(!strcmp(uar_in_name(UAR_IN_PAIR + 3), "IN 7-8") && !strcmp(uar_out_name(UAR_OUT_CH + 2), "OUT 3"), "names");

    if (fails) printf("test_uaroute: %d FAILED\n", fails);
    else printf("test_uaroute: ok\n");
    return fails != 0;
}
