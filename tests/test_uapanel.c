/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The audio pop-up: MENU's hold and tap, the rows for a synth and an effect, the app's rows, every button, and
 * the box drawn inside its area at the TrimUI apps' two sizes, on a stand-in usbaudio */
#include "../src/uapanel.h"

#include <stdio.h>
#include <string.h>

#include "../src/usbaudio.h"

static int fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; }        \
    } while (0)

/* ---- the stand-in usbaudio */
static int no_input = 1, out_ch = 2, tune_now = 1, tune_next = 1, drv_now = 1, drv_next = 1, wifi = -1, lt;
static int cyc_dev[2], cyc_pair[2], cyc_buf, lt_runs;
void ua_status(UaStatus *s)
{
    memset(s, 0, sizeof *s);
    snprintf(s->out_name, sizeof s->out_name, "USB Audio Interface With A Rather Long Name Indeed");
    s->out_auto = 1, s->out_ch = out_ch, s->in_ch = 2, s->buffer = 64, s->buffer_auto = 1, s->rate = 48000;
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

/* ---- the drawing, checked against the area */
static int ax, ay, aw, ah, outside, texts, longest;
static void fill(int x, int y, int w, int h, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    if (x < ax || y < ay || x + w > ax + aw || y + h > ay + ah) outside++;
}
static int cw = 8;
static void text(int x, int y, const char *s, unsigned rgb, void *ud)
{
    (void)rgb, (void)ud;
    int n = (int)strlen(s);
    texts++;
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

static void draw_at(int w, int h, int c, int lh)
{
    UapDraw d = {fill, text, c, lh, 0x101010, 0x202020, 0x808080, 0xffffff, 0xe0e0e0, 0x808080, 0x304030, 0x80ff80, 0xff4040, NULL};
    ax = 0, ay = 0, aw = w, ah = h, outside = 0, texts = 0, longest = 0, cw = c;
    uap_draw(&d, 0, 0, w, h);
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
    for (int i = 0; i < 4; i++) uap_button(UAP_DOWN); /* four rows: round to the top */
    uap_button(UAP_RIGHT);
    CHECK(cyc_dev[0] == 1, "the output cycled (%d)", cyc_dev[0]);
    uap_button(UAP_DOWN), uap_button(UAP_Y);
    CHECK(cyc_buf == -1, "the buffer (%d)", cyc_buf);
    uap_button(UAP_A);
    CHECK(kept == 1 && cyc_buf == -1, "A keeps the buffer running now");
    uap_button(UAP_DOWN), uap_button(UAP_A);
    CHECK(tune_next == 0 && tune_now == 0, "the audio mode off now");
    uap_button(UAP_RIGHT);
    CHECK(tune_next == 1 && tune_now == 0, "on from the next start");
    uap_button(UAP_DOWN), uap_button(UAP_LEFT);
    CHECK(drv_next == 0 && drv_now == 1, "the built-in driver from the next start");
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
    for (int i = 0; i < 3; i++) uap_button(UAP_UP); /* from the top, up: the app's last rows */
    /* rows: out, in, outpair, buffer, latency, mode, driver, wifi, gain, hum (in 2 ch: no in pair) */
    uap_button(UAP_A);
    CHECK(wifi == 0, "Wi-Fi off (%d)", wifi);
    uap_button(UAP_DOWN), uap_button(UAP_X), uap_button(UAP_A);
    CHECK(gain == 6, "the app's row adjusted (%d)", gain);
    uap_button(UAP_DOWN), uap_button(UAP_A);
    CHECK(hum_presses == 1, "the app's row pressed");
    uap_button(UAP_DOWN); /* wraps */
    uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_RIGHT);
    CHECK(cyc_pair[0] == 1, "the output pair (%d)", cyc_pair[0]);
    uap_button(UAP_DOWN), uap_button(UAP_DOWN), uap_button(UAP_A);
    CHECK(lt_runs == 1, "the latency test");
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

    printf("test_uapanel: %s\n", fails ? "FAILED" : "all good");
    return fails != 0;
}
