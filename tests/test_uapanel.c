/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The audio pop-up: MENU's hold and tap, the rows for a synth and an effect, the app's rows, every button, and
 * the box drawn inside its area at the TrimUI apps' two sizes, on a stand-in usbaudio */
#include "../src/uapanel.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/usbaudio.h"

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

/* ---- the stand-in usbaudio */
static int no_input = 1, out_ch = 2, in_ch = 2, tune_now = 1, tune_next = 1, drv_now = 1, drv_next = 1, wifi = -1, lt;
static int cyc_dev[2], cyc_pair[2], cyc_buf, lt_runs;
void ua_status(UaStatus *s)
{
    memset(s, 0, sizeof *s);
    snprintf(s->out_name, sizeof s->out_name, "USB Audio Interface With A Rather Long Name Indeed");
    s->out_auto = 1, s->out_ch = out_ch, s->in_ch = in_ch, s->buffer = 64, s->buffer_auto = 1, s->rate = 48000;
    s->duplex = 1, s->have_input = !no_input, s->latency_ms = 2.7f, s->rt = 1, s->native = 1;
    snprintf(s->hw_out, sizeof s->hw_out, "S24_3LE 48000 Hz 2 ch, period 64");
    if (!no_input) snprintf(s->in_name, sizeof s->in_name, "USB Audio");
}
int ua_no_input(void) { return no_input; }
void ua_cycle_device(int c, int d) { cyc_dev[c] += d; }
void ua_cycle_pair(int c, int d) { cyc_pair[c] += d; }
static int kept;
void ua_cycle_buffer(int d) { cyc_buf += d; }
void ua_keep_buffer(void) { kept++; }
void ua_latency_test(void) { lt_runs++, lt = 1; }
int ua_latency_result(float *ms) { if (lt == 2) *ms = 4.2f; return lt; }
int ua_tune_state(void) { return tune_now; }
int ua_tune_next(void) { return tune_next; }
int ua_tune_forced(void) { return 0; }
void ua_set_tune(int on) { tune_next = on; if (!on) tune_now = 0; }
int ua_driver_state(void) { return drv_now; }
int ua_driver_next(void) { return drv_next; }
int ua_driver_forced(void) { return 0; }
int ua_driver_blocked(void) { return 0; }
void ua_set_driver(int on) { drv_next = on; }
int ua_wifi_state(void) { return wifi; }
void ua_wifi(int on) { if (wifi >= 0) wifi = on; }
static int clocks, clock_cur, clock_valid = 1;
int ua_clock(char *name, int n, int *valid)
{
    if (name && n) snprintf(name, (size_t)n, "%s", clock_cur ? "ADAT" : "Internal");
    if (valid) *valid = clock_valid;
    return clocks;
}
void ua_cycle_clock(int d) { clock_cur = (clock_cur + (d < 0 ? 1 : d)) % 2; }
static int usb_midi = -1;
int ua_usb_midi(void) { return usb_midi; }
void ua_set_usb_midi(int on) { if (usb_midi >= 0) usb_midi = on ? 1 : 0; }
static int ipad = -1, ipad_port;
int ua_ipad(void) { return ipad; }
static int ipad_ch = 2;
int ua_ipad_channels(void) { return ipad > 0 ? ipad_ch : 2; }
int ua_ipad_port(void) { return ipad > 0 ? ipad_port : 0; }
void ua_set_ipad(int m) { if (ipad >= 0) ipad = m; }
static int brick = -1, brick_n, brick_hz;
int ua_brick(void) { return brick; }
void ua_cycle_brick(int d) { if (brick >= 0) brick = ((brick + (d > 0 ? 1 : -1)) % 3 + 3) % 3; }
int ua_brick_peers(char *name, int n, int *rate) { snprintf(name, (size_t)n, "%s", brick_n ? "TrimFX" : ""); *rate = brick_hz; return brick_n; }
void ua_cycle_ipad(int d) { if (ipad >= 0) ipad = ((ipad + (d > 0 ? 1 : -1)) % 3 + 3) % 3; }

static int outn[3] = {-1, -1, -1};
int ua_outn(int n) { return outn[n - 2]; }
void ua_cycle_outn(int n, int d) { if (outn[n - 2] >= 0) outn[n - 2] = d > 0 ? 2 : 0; }
int ua_outn_channels(int n, char *name, int len, int *first) { snprintf(name, (size_t)len, "SP-1FX"), *first = 2 * n - 1; return outn[n - 2] == 2 ? 2 : 0; }

static int inn[3] = {-1, -1, -1};
int ua_inn(int n) { return inn[n - 2]; }
void ua_cycle_inn(int n, int d) { if (inn[n - 2] >= 0) inn[n - 2] = d > 0 ? 2 : 0; }
int ua_inn_channels(int n, char *name, int len, int *first) { snprintf(name, (size_t)len, "SP-1FX"), *first = 2 * n - 1; return inn[n - 2] == 2 ? 2 : 0; }

/* ---- the drawing, checked against the area */
static int ax, ay, aw, ah, outside, texts, longest;
static int at_next;
static char at[64]; /* the label of the row picked */
static void fill(int x, int y, int w, int h, unsigned rgb, void *ud)
{
    (void)ud;
    if (x < ax || y < ay || x + w > ax + aw || y + h > ay + ah) outside++;
    if (rgb == 0x304030 && h > 1) at_next = 1; /* the row picked: its label comes next */
}
static int cw = 8;
static char seen[8192]; /* every text drawn, '|' after each */
static void text(int x, int y, const char *s, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    int n = (int)strlen(s);
    texts++;
    if (at_next) snprintf(at, sizeof at, "%s", s), at_next = 0;
    if (strlen(seen) + (size_t)n + 2 < sizeof seen) strcat(seen, s), strcat(seen, "|");
    if (n > longest) longest = n;
    if (x < ax || y < ay || x + n * cw > ax + aw || y + 16 > ay + ah) outside++;
}

/* ---- the app's own rows */
static int gain, hum_presses;
static void gain_v(char *b, int n, void *ud) { (void)ud; snprintf(b, (size_t)n, "%+d dB", gain); }
static void gain_a(int d, void *ud) { (void)ud; gain += 3 * d; }
static void hum_p(void *ud) { (void)ud; hum_presses++; }
static void hum_v(char *b, int n, void *ud) { (void)ud; snprintf(b, (size_t)n, "OFF"); }
static const UapRow app_rows[] = {{"In Gain", gain_v, gain_a, NULL, NULL}, {"Hum Filter", hum_v, NULL, hum_p, NULL}};

/* a fold row with presets, and its detail rows */
static int mc_on, mc_dest[3];
static void mc_set(int on, int d)
{
    mc_on = on;
    for (int i = 0; i < 3; i++) mc_dest[i] = d;
}
static void p_off(void *ud) { (void)ud; mc_set(0, 0); }
static void p_stems(void *ud) { (void)ud; mc_set(1, 1); }
static void p_mix(void *ud) { (void)ud; mc_set(1, 0); }
static int p_which(void *ud)
{
    (void)ud;
    if (mc_dest[0] != mc_dest[1] || mc_dest[1] != mc_dest[2]) return -1;
    return !mc_on ? (mc_dest[0] ? -1 : 0) : mc_dest[0] == 1 ? 1 : mc_dest[0] == 0 ? 2 : -1;
}
static const UapPreset p_list[] = {{"OFF", p_off}, {"STEMS", p_stems}, {"MIX ONLY", p_mix}};
static const UapPresets presets = {p_list, 3, p_which, NULL};
static void dest_v(char *b, int n, void *ud) { snprintf(b, (size_t)n, "%d", mc_dest[(int)(intptr_t)ud]); }
static void dest_a(int d, void *ud) { mc_dest[(int)(intptr_t)ud] += d; }
static const UapRow fold_rows[] = {
    {"MULTICHANNEL", uap_preset_value, uap_preset_adjust, NULL, (void *)&presets, UAP_ROW_FOLD},
    {"BREAK 1", dest_v, dest_a, NULL, (void *)(intptr_t)0, UAP_ROW_DETAIL},
    {"BREAK 2", dest_v, dest_a, NULL, (void *)(intptr_t)1, UAP_ROW_DETAIL},
    {"BREAK 3", dest_v, dest_a, NULL, (void *)(intptr_t)2, UAP_ROW_DETAIL},
    {"In Gain", gain_v, gain_a, NULL, NULL, 0},
};

static void draw_at(int w, int h, int c, int lh)
{
    UapDraw d = {fill, text, c, lh, 0x101010, 0x202020, 0x808080, 0xffffff, 0xe0e0e0, 0x808080, 0x304030, 0x80ff80, 0xff4040, NULL};
    ax = 0, ay = 0, aw = w, ah = h, outside = 0, texts = 0, longest = 0, cw = c, seen[0] = 0;
    uap_draw(&d, 0, 0, w, h);
}

/* down to the row called this, on the page shown; 0 when it isn't there */
static int go(const char *label)
{
    for (int i = 0; i < 40; i++) {
        draw_at(1024, 768, 12, 24);
        if (!strcmp(at, label)) return 1;
        uap_button(UAP_DOWN);
    }
    printf("FAIL no row %s: %s\n", label, seen);
    fails++;
    return 0;
}
static int go_more(const char *label) /* on MORE's page */
{
    if (!go("MORE")) return 0;
    uap_button(UAP_A);
    return go(label);
}

int main(void)
{
    /* MENU: a tap quits on release; a hold opens once, and its release doesn't quit; a combo is neither */
    CHECK(uap_menu_press(1000) == UAP_MENU_NONE && uap_menu_tick(1200) == UAP_MENU_NONE, "early");
    CHECK(uap_menu_release(1300) == UAP_MENU_QUIT && !uap_is_open(), "a tap quits");
    uap_menu_press(2000);
    CHECK(uap_menu_tick(2499) == UAP_MENU_NONE && uap_menu_tick(2500) == UAP_MENU_OPEN && uap_is_open(), "a hold opens");
    CHECK(uap_menu_tick(2600) == UAP_MENU_NONE, "opens once");
    CHECK(uap_menu_release(2700) == UAP_MENU_NONE && uap_is_open(), "the hold's release doesn't quit");
    CHECK(uap_menu_press(3000) == UAP_MENU_NONE && !uap_is_open(), "MENU closes it");
    CHECK(uap_menu_release(3100) == UAP_MENU_NONE, "... and isn't a tap");
    uap_menu_press(4000);
    uap_menu_combo();
    CHECK(uap_menu_tick(5000) == UAP_MENU_NONE && uap_menu_release(5100) == UAP_MENU_NONE && !uap_is_open(), "a combo");
    CHECK(!uap_button(UAP_A), "closed: buttons are the app's");
    uap_toggle();
    CHECK(uap_is_open(), "the app's own combo opens it");
    uap_toggle();
    CHECK(!uap_is_open(), "... and closes it");

    /* a synth (no input, two channels, Wi-Fi kept): output, buffer, audio mode, driver */
    uap_open(1);
    for (int i = 0; i < 3; i++) uap_button(UAP_DOWN); /* output, buffer, MORE: round to the top */
    uap_button(UAP_RIGHT);
    CHECK(cyc_dev[0] == 1, "the output cycled (%d)", cyc_dev[0]);
    uap_button(UAP_DOWN), uap_button(UAP_Y);
    CHECK(cyc_buf == -1, "the buffer (%d)", cyc_buf);
    uap_button(UAP_A);
    CHECK(kept == 1 && cyc_buf == -1, "A keeps the buffer running now");
    go_more("AUDIO MODE"), uap_button(UAP_A);
    CHECK(tune_next == 0 && tune_now == 0, "the audio mode off now");
    uap_button(UAP_RIGHT);
    CHECK(tune_next == 1 && tune_now == 0, "on from the next start");
    uap_button(UAP_DOWN), uap_button(UAP_LEFT);
    CHECK(drv_next == 0 && drv_now == 1, "the built-in driver from the next start");
    CHECK(uap_button(UAP_B) && uap_is_open(), "B on MORE's page: back");
    draw_at(1024, 768, 12, 24);
    CHECK(!strcmp(at, "MORE") && !strstr(seen, "|DRIVER|") && strstr(seen, "|OK   2.7 ms out   48 kHz   0 dropouts|"), "on the MORE row, one line of status: %s", seen);
    uap_button(UAP_RIGHT), draw_at(1024, 768, 12, 24);
    CHECK(!strcmp(at, "MORE"), "left / right don't open it");
    uap_button(UAP_A), uap_button(UAP_MENU);
    CHECK(!uap_is_open(), "MENU closes it from MORE's page");
    uap_open(1), draw_at(1024, 768, 12, 24);
    CHECK(!strcmp(at, "OUTPUT"), "and it opens at the top again (%s)", at);
    for (int s = 0; s < 3; s++) {
        static const int sz[3][4] = {{640, 480, 8, 16}, {1024, 768, 12, 24}, {640, 480, 8, 18}};
        draw_at(sz[s][0], sz[s][1], sz[s][2], sz[s][3]);
        CHECK(texts > 8 && !outside, "%dx%d: %d texts, %d outside", sz[s][0], sz[s][1], texts, outside);
    }

    /* an effect with a four-channel interface, Wi-Fi the audio mode's, the app's rows */
    no_input = 0, out_ch = 4, wifi = 1;
    uap_set_rows("LIVE INPUT", app_rows, 2);
    uap_set_title("RadioScan");
    uap_open(1);
    /* rows: out, in, outpair, buffer, gain, hum, MORE (in 2 ch: no in pair) */
    go_more("WI-FI"), uap_button(UAP_A);
    CHECK(wifi == 0, "Wi-Fi off (%d)", wifi);
    uap_button(UAP_B), go("In Gain"), uap_button(UAP_X), uap_button(UAP_A);
    CHECK(gain == 6, "the app's row adjusted (%d)", gain);
    uap_button(UAP_DOWN), uap_button(UAP_A);
    CHECK(hum_presses == 1, "the app's row pressed");
    uap_button(UAP_DOWN), uap_button(UAP_DOWN); /* MORE, and round */
    uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_RIGHT);
    CHECK(cyc_pair[0] == 1, "the output pair (%d)", cyc_pair[0]);
    go_more("LATENCY"), uap_button(UAP_A);
    CHECK(lt_runs == 1, "the latency test");
    uap_button(UAP_B);
    lt = 2;
    for (int s = 0; s < 2; s++) {
        draw_at(s ? 1024 : 640, s ? 768 : 480, s ? 12 : 8, s ? 24 : 16);
        CHECK(texts > 12 && !outside, "with the app's rows: %d outside", outside);
    }
    draw_at(640, 240, 8, 16); /* a short area: scrolled, still inside */
    CHECK(!outside, "a short area: %d outside", outside);
    CHECK(uap_button(UAP_B) && !uap_is_open(), "B closes");
    /* an interface with two clock sources (the MCHStreamer): the CLOCK row, after the pairs */
    clocks = 2, clock_cur = 0, clock_valid = 0;
    uap_open(1);
    uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_RIGHT);
    CHECK(clock_cur == 1, "the clock source cycled (%d)", clock_cur);
    for (int s = 0; s < 2; s++) {
        draw_at(s ? 1024 : 640, s ? 768 : 480, s ? 12 : 8, s ? 24 : 16);
        CHECK(!outside, "with the CLOCK row: %d outside", outside);
    }
    uap_open(0);
    /* 0.7.5: an interface with its own USB MIDI (the bluebox): the USB MIDI row, last of brickio's */
    clocks = 0, usb_midi = 1;
    uap_open(1);
    go_more("USB MIDI");
    uap_button(UAP_A);
    CHECK(usb_midi == 0, "USB MIDI off (%d)", usb_midi);
    uap_button(UAP_RIGHT);
    CHECK(usb_midi == 1, "and on again (%d)", usb_midi);
    draw_at(640, 480, 8, 16);
    CHECK(!outside, "with the USB MIDI row: %d outside", outside);
    usb_midi = -1;
    uap_open(0);
    /* 0.7.5: the iPad's row (the app ships the gadget modules), last of brickio's */
    ipad = 0;
    uap_open(1);
    go_more("IPAD USB");
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|IPAD USB|") && strstr(seen, "|OFF|"), "the IPAD USB row, off: %s", seen);
    uap_button(UAP_RIGHT);
    CHECK(ipad == 1, "RECORD (%d)", ipad);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|RECORD  plug in the iPad|") != NULL, "RECORD, waiting: %s", seen);
    ipad_port = 2;
    uap_button(UAP_A);
    CHECK(ipad == 2, "A: SAMPLE (%d)", ipad);
    draw_at(640, 480, 8, 16);
    CHECK(!outside, "with the IPAD USB row: %d outside", outside);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|SAMPLE  iPad connected|") != NULL, "SAMPLE, connected: %s", seen);
    ipad_ch = 8;
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|SAMPLE 8 CH  iPad connected|") != NULL, "SAMPLE with 8 channels: %s", seen);
    ipad = 1;
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|RECORD 8 CH  iPad connected|") != NULL, "RECORD with 8 channels: %s", seen);
    ipad = 2, ipad_ch = 2;
    uap_button(UAP_LEFT), uap_button(UAP_LEFT);
    CHECK(ipad == 0, "back to OFF (%d)", ipad);
    ipad = -1;
    uap_open(0);
    /* 0.9.1: another Brick's row, last of brickio's */
    draw_at(1024, 768, 12, 24);
    CHECK(!strstr(seen, "|BRICK AUDIO|"), "no BRICK AUDIO row in an app without it");
    brick = 0;
    uap_open(1);
    go_more("BRICK AUDIO");
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|BRICK AUDIO|") && strstr(seen, "|OFF|"), "the BRICK AUDIO row, off: %s", seen);
    uap_button(UAP_RIGHT);
    draw_at(1024, 768, 12, 24);
    CHECK(brick == 1 && strstr(seen, "|SEND  link a Brick|"), "SEND, nobody there: %s", seen);
    brick_n = 2;
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|SEND  TrimFX and 1 more|") != NULL, "SEND, two there: %s", seen);
    uap_button(UAP_A), brick_n = 1;
    draw_at(1024, 768, 12, 24);
    CHECK(brick == 2 && strstr(seen, "|LISTEN  TrimFX|"), "LISTEN: %s", seen);
    brick_hz = 44100;
    draw_at(640, 480, 8, 16);
    CHECK(!outside, "with the BRICK AUDIO row: %d outside", outside);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "is at 44100 Hz") != NULL, "another rate is said: %s", seen);
    brick = -1, brick_n = brick_hz = 0;
    uap_open(0);

    /* 0.11.0: a second output, first on MORE's page */
    draw_at(1024, 768, 12, 24);
    CHECK(!strstr(seen, "A: outputs"), "no OUTPUT 2 without another interface");
    outn[0] = 0, uap_open(1);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|A: outputs, latency,") != NULL, "MORE names it: %s", seen);
    go_more("OUTPUT 2");
    CHECK(strstr(seen, "|OUTPUT 2|OFF|") != NULL, "off: %s", seen);
    uap_button(UAP_RIGHT), draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|OUTPUT 2|OUT 3-4  SP-1FX|") != NULL, "on 3-4: %s", seen);
    CHECK(!strstr(seen, "OUTPUT 3"), "no third yet: %s", seen);
    outn[1] = outn[2] = 0, uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_RIGHT), draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|OUTPUT 3|OFF|") && strstr(seen, "|OUTPUT 4|OUT 7-8  SP-1FX|"), "each row its own (0.12.0): %s", seen);
    outn[1] = outn[2] = -1, inn[0] = 0;
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|INPUT 2|OFF|") && !strstr(seen, "INPUT 3"), "an input's row (0.13.0): %s", seen);
    uap_open(1), go_more("INPUT 2"), uap_button(UAP_RIGHT), draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|INPUT 2|IN 3-4  SP-1FX|") != NULL, "on 3-4: %s", seen);
    inn[0] = -1, uap_open(1), go_more("OUTPUT 2");
    outn[0] = 1, draw_at(640, 480, 8, 16);
    CHECK(!outside && strstr(seen, "|SP-1FX  not playing|"), "not there: %s", seen);
    outn[0] = -1, uap_open(0);

    /* 0.7.3: a fold row with a preset, its detail rows hidden until A; a plain row after them always shown */
    clocks = 0, no_input = 1, out_ch = 2, wifi = -1; /* rows: out, buffer, then the app's */
    uap_set_rows("OUTS", fold_rows, 5);
    uap_open(1);
    go("MULTICHANNEL");
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|OFF  (A: show 3)|") && !strstr(seen, "BREAK"), "the fold row folded: %s", seen);
    uap_button(UAP_DOWN); /* folded: the plain row after the details */
    uap_button(UAP_RIGHT);
    CHECK(gain == 9, "the row after the fold (%d)", gain);
    uap_button(UAP_UP), uap_button(UAP_RIGHT);
    CHECK(mc_dest[0] == 1 && mc_dest[1] == 1 && mc_dest[2] == 1, "one press: STEMS");
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|STEMS  (A: show 3)|") != NULL, "STEMS shown: %s", seen);
    uap_button(UAP_A);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|STEMS  (A: hide)|") && strstr(seen, "|BREAK 3|"), "opened: %s", seen);
    uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_RIGHT); /* the second detail row */
    CHECK(mc_dest[1] == 2, "a detail row (%d)", mc_dest[1]);
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|CUSTOM  (A: hide)|") != NULL, "CUSTOM: %s", seen);
    for (int s = 0; s < 2; s++) {
        draw_at(s ? 1024 : 640, s ? 768 : 480, s ? 12 : 8, s ? 24 : 16);
        CHECK(!outside, "opened: %d outside", outside);
    }
    uap_button(UAP_UP), uap_button(UAP_UP), uap_button(UAP_LEFT); /* CUSTOM, left: the last preset */
    CHECK(mc_dest[0] == 0 && mc_dest[1] == 0 && mc_dest[2] == 0 && mc_on, "left from CUSTOM: MIX ONLY");
    uap_button(UAP_LEFT), uap_button(UAP_LEFT);
    CHECK(!mc_on, "left twice more: OFF");
    uap_set_rows("OUTS", fold_rows, 5); /* the same rows again: still open */
    draw_at(1024, 768, 12, 24);
    CHECK(strstr(seen, "|OFF  (A: hide)|") != NULL, "the same rows keep it open: %s", seen);
    uap_button(UAP_A);
    uap_button(UAP_DOWN), uap_button(UAP_RIGHT);
    CHECK(gain == 12, "folded again: the next row is the plain one (%d)", gain);
    uap_open(0);

    /* 0.9.11: everything that can show, on HI5's 640 x 480 with its font (22 high): all on the first page */
    static const UapRow many[] = {
        {"SUB", hum_v, NULL, NULL, NULL, 0}, {"KICK", hum_v, NULL, NULL, NULL, 0}, {"SNARE", hum_v, NULL, NULL, NULL, 0},
        {"PERC", hum_v, NULL, NULL, NULL, 0}, {"INPUT GAIN", gain_v, gain_a, NULL, NULL, 0},
        {"ROUTING", hum_v, NULL, NULL, NULL, UAP_ROW_GAP}, {"RECORD", hum_v, NULL, NULL, NULL, 0}};
    no_input = 0, out_ch = 8, in_ch = 8, clocks = 2, wifi = 1, usb_midi = 1, ipad = 0, brick = 0, outn[0] = outn[1] = outn[2] = inn[0] = inn[1] = inn[2] = 2;
    uap_set_title("HI5"), uap_set_rows("HI5", many, 7);
    uap_open(1);
    draw_at(624, 464, 9, 26);
    CHECK(!outside && strstr(seen, "|OUTPUT|") && strstr(seen, "|IN CH|") && strstr(seen, "|CLOCK|") && strstr(seen, "|SUB|") &&
          strstr(seen, "|RECORD|") && strstr(seen, "|MORE|A: outputs, inputs, latency, driver") &&
          !strstr(seen, "|v|") && !strstr(seen, "|HI5|"), "all on one page (%d outside): %s", outside, seen);
    go_more("BRICK AUDIO");
    draw_at(624, 464, 9, 26);
    CHECK(!outside && strstr(seen, "|OUTPUT 4|") && strstr(seen, "|INPUT 4|") && strstr(seen, "|LATENCY|") && !strstr(seen, "|v|") && strstr(seen, "S24_3LE"), "MORE on one page: %s", seen);
    uap_open(0);

    printf("test_uapanel: %s\n", fails ? "FAILED" : "all good");
    return fails != 0;
}
