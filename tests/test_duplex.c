/* SPDX-License-Identifier: GPL-3.0-or-later */
/* duplex.c against ALSA's null device (no timing there: the streams run as fast as they can): it
 * opens, configures (float, 48 kHz, the period), runs the period callback with the channels as
 * asked, stops, and starts again. Skipped where there is no libasound. */
#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/duplex.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static volatile int periods, bad_frames, threads;
static void on_thread(void) { threads++; }
static void period(const float *cap, float *play, int frames, void *ud)
{
    (void)ud;
    (void)cap; /* (NULL when playback only) */
    if (frames != 64) bad_frames++;
    for (int i = 0; i < frames * 2; i++) play[i] = 0.f;
    periods++;
}
static void period32(const float *cap, float *play, int frames, void *ud)
{
    (void)ud, (void)cap;
    if (frames != 32) bad_frames++;
    for (int i = 0; i < frames * 2; i++) play[i] = 0.f;
    periods++;
}
static volatile int any_frames;
static void period_any(const float *cap, float *play, int frames, void *ud)
{
    (void)ud, (void)cap;
    any_frames = frames;
    for (int i = 0; i < frames * 2; i++) play[i] = 0.f;
    periods++;
}
static void lg(const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("%s ", tag), vprintf(fmt, ap), printf("\n");
    va_end(ap);
}

int main(void)
{
    /* whole periods across a rate conversion */
    CHECK(dx_whole_period(128, 44100, 48000) == 147, "44.1 on 48 kHz: 128 -> 147 (%lu)", dx_whole_period(128, 44100, 48000));
    CHECK(dx_whole_period(256, 44100, 48000) == 294, "44.1 on 48 kHz: 256 -> 294 (%lu)", dx_whole_period(256, 44100, 48000));
    CHECK(dx_whole_period(147, 44100, 48000) == 147, "147 stays (%lu)", dx_whole_period(147, 44100, 48000));
    {   /* full speed: from /proc/asound/cards, as the Brick's says it (the bluebox and the RK006 full speed) */
        const char *cards = " 0 [audiocodec     ]: audiocodec - audiocodec\n"
                            "                      audiocodec\n"
                            " 1 [desktop        ]: USB-Audio - 1010music bluebox desktop\n"
                            "                      1010music 1010music bluebox desktop at usb-sunxi-ehci-1.2, full speed\n"
                            " 2 [Gen            ]: USB-Audio - Scarlett 2i2\n"
                            "                      Focusrite Scarlett 2i2 at usb-sunxi-ehci-1.3, high speed\n";
        CHECK(dx_full_speed_in(cards, "desktop") == 1, "the bluebox: full speed");
        CHECK(dx_full_speed_in(cards, "Gen") == 0, "a high-speed interface: not");
        CHECK(dx_full_speed_in(cards, "audiocodec") == 0, "the built-in codec: not");
        CHECK(dx_full_speed_in(cards, "desk") == 0, "a card id's prefix is not the card");
        CHECK(dx_full_speed_in(cards, "nothere") == 0 && dx_full_speed_in(NULL, "desktop") == 0, "no such card: not");
        CHECK(dx_packet_frames(48000) == 64 && dx_packet_frames(44100) == 64 && dx_packet_frames(96000) == 128 &&
              dx_packet_frames(32000) == 32, "a packet's frames: 64 at 48 / 44.1 kHz, 128 at 96, 32 at 32");
    }
    CHECK(dx_whole_period(64, 48000, 96000) == 64, "48 on 96 kHz: 64 stays (%lu)", dx_whole_period(64, 48000, 96000));
    CHECK(dx_whole_period(64, 48000, 44100) == 160 && dx_whole_period(256, 48000, 44100) == 320, "48 on 44.1 kHz (the E-4): 160 (147 there), 320 (%lu)",
          dx_whole_period(64, 48000, 44100));
    CHECK(dx_whole_period(128, 48000, 48000) == 128, "the same rate: as asked (%lu)", dx_whole_period(128, 48000, 48000));
    CHECK(dx_whole_period(128, 44100, 44099) == 128, "no whole period near: as asked (%lu)", dx_whole_period(128, 44100, 44099));
    /* an interface like the bluebox (48 kHz only, S24_3LE): ALSA's plug over the null device, from a
     * configuration of our own (HOME/.asoundrc, read at the first open) */
    char home[] = "/tmp/brickio-dx-XXXXXX";
    int have_home = mkdtemp(home) != NULL;
    if (have_home) {
        char rc[96];
        snprintf(rc, sizeof rc, "%s/.asoundrc", home);
        FILE *f = fopen(rc, "w");
        if (f) {
            fputs("pcm.bb48 { type plug; slave { pcm { type null } rate 48000 format S24_3LE channels 2 } }\n", f);
            fclose(f);
            setenv("HOME", home, 1);
        }
    }
    void *l = dlopen("libasound.so.2", RTLD_NOW);
    if (!l) { printf("no libasound here: skipped\n"); return 0; }
    dlclose(l);
    for (int round = 0; round < 2; round++) {
        char err[200] = "";
        periods = 0;
        /* the second round as an app written before 0.1 sets it up (no rate: 48 kHz) */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers" /* on purpose: rate left out */
        DxConfig c = {"pcm:null", 2, 2, 64, 2, on_thread, period, NULL, lg};
#pragma GCC diagnostic pop
        if (!round) c.rate = 48000;
        int r = dx_start(&c, err, sizeof err);
        CHECK(r == 0, "round %d: starts on the null device (%s)", round, err);
        if (r) break;
        struct timespec ts = {0, 100 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(dx_alive(), "round %d: the thread runs", round);
        CHECK(periods > 0, "round %d: periods came through (%d)", round, periods);
        CHECK(dx_frames() == 64 && !bad_frames, "round %d: 64 frames a period (%d)", round, dx_frames());
        dx_stop();
        CHECK(!dx_alive(), "round %d: stopped", round);
    }
    CHECK(threads == 2, "the thread hook ran once a start (%d)", threads);
    /* playback only (a synth): no input opened, the output's own pace; and at 96 kHz */
    {
        char err[200] = "";
        periods = 0, bad_frames = 0;
        DxConfig c = {"pcm:null", 0, 2, 64, 2, NULL, period, NULL, lg, 96000};
        int r = dx_start(&c, err, sizeof err);
        CHECK(r == 0, "playback only, 96 kHz: starts (%s)", err);
        struct timespec ts = {0, 100 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(r || periods > 0, "playback only: periods came through (%d)", periods);
        dx_stop();
    }
    /* 32 frames (0.67 ms at 48 kHz), DUPLEX only */
    {
        char err[200] = "";
        periods = 0, bad_frames = 0;
        DxConfig c = {"pcm:null", 2, 2, 32, 2, NULL, period32, NULL, lg, 48000};
        int r = dx_start(&c, err, sizeof err);
        CHECK(r == 0, "32 frames: starts (%s)", err);
        struct timespec ts = {0, 100 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(r || (periods > 0 && dx_frames() == 32 && !bad_frames), "32 frames a period (%d, %d periods)", dx_frames(), periods);
        dx_stop();
    }
    /* native (hw: in the interface's own format, converted here): the null device takes S32 */
    {
        char err[200] = "";
        periods = 0, bad_frames = 0;
        DxConfig c = {"pcm:null", 2, 2, 64, 2, NULL, period, NULL, lg, 48000, 1, 1};
        int r = dx_start(&c, err, sizeof err);
        CHECK(r == 0 && dx_native(), "native: starts in the interface's own format (%s)", err);
        struct timespec ts = {0, 100 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(r || (periods > 0 && !bad_frames), "native: periods came through (%d)", periods);
        dx_stop();
    }
    /* 44.1 kHz on the 48 kHz-only device: converted, on a whole period (147, not 128) */
    if (have_home) {
        char err[200] = "";
        periods = 0, any_frames = 0;
        DxConfig c = {"pcm:bb48", 2, 2, 128, 3, NULL, period_any, NULL, lg, 44100, 1, 0};
        int r = dx_start(&c, err, sizeof err);
        CHECK(r == 0, "44.1 kHz on a 48 kHz interface: starts (%s)", err);
        struct timespec ts = {0, 100 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(r || (dx_resampling() && dx_frames() == 147 && any_frames == 147), "converted, 147 frames a period (%d, %d)", dx_frames(), any_frames);
        dx_stop();
        /* the same at 48 kHz: no conversion, the period as asked */
        c.rate = 48000;
        r = dx_start(&c, err, sizeof err);
        CHECK(r == 0 && !dx_resampling() && dx_frames() == 128, "48 kHz on it: as asked (%s, %d)", err, dx_frames());
        dx_stop();
    }
    char err[200] = "";
    DxConfig bad = {"no-such-card-xyz", 2, 2, 64, 2, NULL, period, NULL, lg, 48000};
    CHECK(dx_start(&bad, err, sizeof err) < 0 && *err, "a card that isn't there fails cleanly (%s)", err);
    bad.native = 1;
    CHECK(dx_start(&bad, err, sizeof err) < 0 && strstr(err, "hw: ") && strstr(err, "plughw: ") && strstr(err, "plughw not linked: ") && strstr(err, "open"),
          "...and says what each way said (%s)", err);
    if (have_home) {
        char rc[96];
        snprintf(rc, sizeof rc, "%s/.asoundrc", home);
        unlink(rc), rmdir(home);
    }
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
