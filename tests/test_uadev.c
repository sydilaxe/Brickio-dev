/* SPDX-License-Identifier: GPL-3.0-or-later */
/* uadev.h: an interface's settings read from its stream files (the MixPre-6 II's as the Brick showed them,
 * one running, and made-up ones: a continuous range, fewer channels at 96 kHz, inputs on a second PCM device),
 * the rate an app running the interface's own picks, the identity kept in audio.txt, and the USB
 * configurations in raw descriptors (a UAC1 one with 2 channels, a UAC2 one with more). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../src/uadev.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *MIXPRE =
    "Sound Devices, LLC MixPre-6 II at usb-sunxi-ehci-1.2, high speed : USB Audio\n\n"
    "Playback:\n  Status: Running\n    Interface = 1\n    Altset = 2\n    Packet Size = 582\n    Momentary freq = 48000 Hz (0x6.0000)\n"
    "  Interface 1\n    Altset 1\n    Format: S16_LE\n    Channels: 2\n    Endpoint: 1 OUT (ASYNC)\n    Rates: 44100, 48000, 96000\n"
    "    Data packet interval: 1000 us\n"
    "  Interface 1\n    Altset 2\n    Format: S24_3LE\n    Channels: 2\n    Endpoint: 1 OUT (ASYNC)\n    Rates: 44100, 48000, 96000\n\n"
    "Capture:\n  Status: Stop\n  Interface 2\n    Altset 1\n    Format: S16_LE\n    Channels: 2\n    Endpoint: 2 IN (ASYNC)\n"
    "    Rates: 44100, 48000, 96000\n";

/* an 8-channel interface that runs 4 at 96 kHz (ADAT-style), and only 44.1 / 88.2 on its inputs */
static const char *ODD =
    "Playback:\n  Status: Stop\n  Interface 1\n    Altset 1\n    Format: S32_LE\n    Channels: 8\n    Rates: 44100, 48000\n"
    "  Interface 1\n    Altset 2\n    Format: S32_LE\n    Channels: 4\n    Rates: 88200, 96000\n\n"
    "Capture:\n  Status: Stop\n  Interface 2\n    Altset 1\n    Format: S24_3LE\n    Channels: 6\n    Rates: 44100, 88200\n";

static char R[100];
static void put(const char *path, const char *s)
{
    char p[512];
    snprintf(p, sizeof p, "%s%s", R, path);
    for (char *q = p + strlen(R) + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    FILE *f = fopen(p, "w");
    if (f) fputs(s, f), fclose(f);
}

/* raw descriptors: a device, then configuration 1 (UAC1: 2 out, 2 in) and 2 (UAC2: 4 out, 8 in) */
static size_t descriptors(uint8_t *b)
{
    size_t n = 0;
    static const uint8_t dev[18] = {18, 1, 0, 2, 0xef, 2, 1, 64, 0x26, 0x09, 0x06, 0x02, 0x20, 0x09, 1, 2, 3, 2};
    memcpy(b, dev, 18), n = 18;
    for (int c = 1; c <= 2; c++) {
        size_t start = n;
        uint8_t cfg[9] = {9, 2, 0, 0, 3, (uint8_t)c, 0, 0x80, 250};
        memcpy(b + n, cfg, 9), n += 9;
        uint8_t proto = c == 1 ? 0 : 0x20;
        /* the control interface, then a playback and a capture streaming interface (alt 0, alt 1) */
        uint8_t ac[9] = {9, 4, 0, 0, 0, 1, 1, proto, 0};
        memcpy(b + n, ac, 9), n += 9;
        for (int dir = 0; dir < 2; dir++) {
            uint8_t ch = c == 1 ? 2 : dir ? 8 : 4;
            uint8_t a0[9] = {9, 4, (uint8_t)(1 + dir), 0, 0, 1, 2, proto, 0}, a1[9] = {9, 4, (uint8_t)(1 + dir), 1, dir ? 1 : 2, 1, 2, proto, 0};
            memcpy(b + n, a0, 9), n += 9;
            memcpy(b + n, a1, 9), n += 9;
            if (c == 1) {
                uint8_t gen[7] = {7, 0x24, 1, 1, 1, 1, 0}, fmt[11] = {11, 0x24, 2, 1, ch, 3, 24, 1, 0x80, 0xbb, 0};
                memcpy(b + n, gen, 7), n += 7;
                memcpy(b + n, fmt, 11), n += 11;
            } else {
                uint8_t gen[16] = {16, 0x24, 1, 1, 0, 1, 1, 0, 0, 0, ch, 0, 0, 0, 0, 0}, fmt[6] = {6, 0x24, 2, 1, 3, 24};
                memcpy(b + n, gen, 16), n += 16;
                memcpy(b + n, fmt, 6), n += 6;
            }
            uint8_t ep[7] = {7, 5, (uint8_t)(dir ? 0x82 : 0x01), 5, 0x40, 0x02, 1};
            memcpy(b + n, ep, 7), n += 7;
            if (!dir) { /* the playback's feedback endpoint, after its data endpoint: not counted as an input */
                uint8_t fb[7] = {7, 5, 0x81, 0x11, 4, 0, 4};
                memcpy(b + n, fb, 7), n += 7;
            }
        }
        size_t total = n - start;
        b[start + 2] = (uint8_t)total, b[start + 3] = (uint8_t)(total >> 8);
    }
    return n;
}

int main(void)
{
    UadDir out = {0}, in = {0};
    CHECK(uad_parse(MIXPRE, 0, 0, &out) == 2 && out.n == 2, "the MixPre's two playback settings, not the running one's lines (%d)", out.n);
    CHECK(out.a[1].alt == 2 && out.a[1].iface == 1 && out.a[1].ch == 2 && !strcmp(out.a[1].fmt, "S24_3LE") && out.a[1].nrates == 3 &&
              out.a[1].rates[2] == 96000,
          "its second: interface 1 alt 2, S24_3LE, 2 ch, 3 rates");
    CHECK(uad_parse(MIXPRE, 0, 1, &in) == 1 && in.a[0].ch == 2 && in.a[0].iface == 2, "its capture setting");
    CHECK(uad_rate_ok(&out, 96000) && !uad_rate_ok(&out, 192000) && uad_rate_ok(NULL, 192000), "rates it runs (and none known: any)");
    CHECK(uad_pick_rate(&out, &in, 0) == 48000, "its own rate: 48 kHz, as it runs it");
    char t[128];
    uad_rates_text(&out, t, sizeof t);
    CHECK(!strcmp(t, "44100, 48000, 96000"), "the rates for the log (%s)", t);

    UadDir o2 = {0}, i2 = {0};
    uad_parse(ODD, 0, 0, &o2), uad_parse(ODD, 1, 1, &i2);
    int dev = -1;
    CHECK(uad_channels(&o2, 48000, &dev) == 8 && uad_channels(&o2, 96000, NULL) == 4, "8 channels at 48 kHz, 4 at 96");
    CHECK(uad_channels(&o2, 0, NULL) == 8 && uad_channels(&o2, 192000, NULL) == 8, "any rate, or one it can't run: the most");
    CHECK(uad_channels(&i2, 44100, &dev) == 6 && dev == 1, "the inputs on PCM device 1 (%d)", dev);
    CHECK(uad_pick_rate(&o2, &i2, 0) == 44100, "its own: no 48 kHz both ways, so the nearest both run (44.1)");
    CHECK(uad_pick_rate(&o2, NULL, 0) == 48000 && uad_pick_rate(&o2, &i2, 96000) == 96000, "output only: 48; asked for 96: 96 (converted)");

    UadDir c = {0};
    uad_parse("Playback:\n  Interface 1\n    Altset 1\n    Format: S16_LE\n    Channels: 1\n    Rates: 8000 - 32000 (continuous)\n", 0, 0, &c);
    CHECK(c.n == 1 && c.a[0].rmin == 8000 && c.a[0].rmax == 32000 && uad_rate_ok(&c, 16000) && !uad_rate_ok(&c, 48000), "a continuous range");
    CHECK(uad_pick_rate(&c, NULL, 0) == 32000, "its own: the nearest end to 48 kHz (%d)", uad_pick_rate(&c, NULL, 0));
    uad_rates_text(&c, t, sizeof t);
    CHECK(!strcmp(t, "8000-32000"), "the range for the log (%s)", t);
    UadDir only96 = {0};
    uad_parse("Playback:\n  Interface 1\n    Altset 1\n    Channels: 2\n    Rates: 44100, 96000\n", 0, 0, &only96);
    CHECK(uad_pick_rate(&only96, NULL, 0) == 44100, "44.1 and 96 only: 44.1 is nearer 48 by ratio");

    /* the stream files and the identity, on a stand-in / */
    snprintf(R, sizeof R, "/tmp/test_uadev.%d", (int)getpid());
    mkdir(R, 0755);
    uad_root(R);
    put("/proc/asound/card1/stream0", MIXPRE);
    put("/proc/asound/card1/stream1", ODD);
    put("/proc/asound/card1/usbid", "0926:0206\n");
    put("/proc/asound/card1/id", "II\n");
    put("/proc/asound/card0/id", "audiocodec\n");
    UadDir rd;
    CHECK(uad_read(1, 1, &rd) == 2 && rd.a[1].dev == 1 && uad_channels(&rd, 44100, &dev) == 6 && dev == 1, "every stream file read (%d)", rd.n);
    char key[24];
    CHECK(uad_key(1, key, sizeof key) && !strcmp(key, "0926:0206"), "a USB card's key: vendor:product (%s)", key);
    CHECK(uad_key(0, key, sizeof key) && !strcmp(key, "audiocodec") && !uad_key(5, key, sizeof key), "not USB: its id; no card: none");
    /* packets under a millisecond (0.7.2: such an interface stays on the built-in driver) */
    put("/proc/asound/card2/stream0", "MCHStreamer ADAT at usb-sunxi-ehci-1, high speed : USB Audio\n\nPlayback:\n  Interface 1\n    Altset 1\n"
                                       "    Data packet interval: 125 us\n");
    put("/proc/asound/card3/stream0", "OP-Z at usb-sunxi-ehci-1, high speed : USB Audio\n\nPlayback:\n    Data packet interval: 1000 us\n");
    CHECK(uad_packets_under_ms(2) && !uad_packets_under_ms(3) && !uad_packets_under_ms(1) && !uad_packets_under_ms(7),
          "125 us packets: yes; 1000 us, none said, no card: no");
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf %s", R);
    if (system(cmd)) {}

    /* an output clocked by its input, Roland's way: the E-4's descriptors, as the Probe read them (2026-12-25) */
    static const uint8_t e4[] = {
        18, 1, 0, 2, 255, 0, 0, 64, 0x82, 0x05, 0xa4, 0x02, 0, 1, 1, 2, 0, 1, 9, 2, 106, 0, 4, 1, 0, 0x80, 240,
        9, 4, 0, 0, 0, 255, 255, 0, 0,
        9, 4, 1, 0, 0, 255, 2, 2, 0, 9, 4, 1, 1, 1, 255, 2, 2, 0, 7, 5, 0x0d, 0x05, 64, 0, 1,
        9, 4, 2, 0, 0, 255, 2, 1, 0, 9, 4, 2, 1, 1, 255, 2, 1, 0, 7, 5, 0x8e, 0x25, 64, 0, 1,
        9, 4, 3, 0, 2, 255, 3, 0, 0, 7, 5, 0x03, 0x02, 0, 2, 1, 7, 5, 0x84, 0x02, 0, 2, 0};
    uint8_t plain[sizeof e4];
    memcpy(plain, e4, sizeof e4);
    for (size_t k = 0; k + 1 < sizeof plain; k++) if (plain[k] == 0x8e && plain[k + 1] == 0x25) plain[k + 1] = 0x05;
    CHECK(uad_roland_clock_raw(e4, sizeof e4, 0x0582), "the E-4: its output is clocked by its input");
    CHECK(!uad_roland_clock_raw(plain, sizeof plain, 0x0582), "the same without implicit feedback: not");
    CHECK(!uad_roland_clock_raw(e4, sizeof e4, 0x0926), "another maker's: not said");
    CHECK(!uad_roland_clock_raw(e4, 60, 0x0582) && !uad_roland_clock_raw(NULL, 0, 0x0582), "cut short, or none: not");

    /* USB configurations */
    static uint8_t raw[1024];
    size_t n = descriptors(raw);
    UadCfg cf[4];
    int nc = uad_parse_configs(raw, n, cf, 4);
    CHECK(nc == 2 && cf[0].value == 1 && cf[0].uac == 1 && cf[0].ch_out == 2 && cf[0].ch_in == 2, "configuration 1: UAC1, 2 / 2 (%d: %d %d)", nc,
          cf[0].ch_out, cf[0].ch_in);
    CHECK(cf[1].value == 2 && cf[1].uac == 2 && cf[1].ch_out == 4 && cf[1].ch_in == 8, "configuration 2: UAC2, 4 out / 8 in (%d %d)", cf[1].ch_out,
          cf[1].ch_in);
    CHECK(uad_better_config(cf, nc, 1) == 2 && uad_better_config(cf, nc, 2) == 0, "in configuration 1: 2 is better; in 2: none");
    cf[1].uac = 3;
    CHECK(uad_better_config(cf, nc, 1) == 0, "a USB Audio 3.0 one isn't offered");
    CHECK(uad_parse_configs(raw, 10, cf, 4) == 0 && uad_parse_configs(NULL, 0, cf, 4) == 0, "too short: none");

    /* the buffers the apps take (0.7.2's rule, shared with the Probe in 0.7.3) */
    CHECK(uad_valid_buffer(32) && uad_valid_buffer(48) && uad_valid_buffer(96) && uad_valid_buffer(3072) && uad_valid_buffer(4096),
          "powers of two and whole packets taken");
    CHECK(!uad_valid_buffer(24) && !uad_valid_buffer(45) && !uad_valid_buffer(90) && !uad_valid_buffer(144) && !uad_valid_buffer(6144) &&
              !uad_valid_buffer(0) && !uad_valid_buffer(-64),
          "others not");
    CHECK(uad_buffer_at_least(45) == 48 && uad_buffer_at_least(90) == 96 && uad_buffer_at_least(48) == 48 && uad_buffer_at_least(100) == 128 &&
              uad_buffer_at_least(1) == 32 && uad_buffer_at_least(9000) == 4096,
          "the least taken at or above (45: %d, 90: %d, 100: %d)", uad_buffer_at_least(45), uad_buffer_at_least(90), uad_buffer_at_least(100));
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
