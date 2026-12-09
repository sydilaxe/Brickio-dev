/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's reasoning (probe/pr_analyze.c), on the host: a full-speed UAC 1 interface's descriptors
 * decoded (an asynchronous output with its feedback endpoint, the rates it lists, a MIDI jack); a cable
 * loop's round trip found exactly, block by block, at 32 to 256 frames, and nothing found with no loop;
 * the best run and a safer one picked; a frozen run found in the journal; an app's audio.txt rewritten
 * for a card and nothing else touched. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../probe/pr_analyze.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* a UAC 1, full-speed interface, as the 1010music bluebox's kind: stereo out and in, 24-bit, 48 kHz; the
 * output asynchronous with a feedback endpoint; one MIDI jack each way */
static size_t blob(uint8_t *d)
{
    size_t n = 0;
#define D(...) do { const uint8_t x_[] = {__VA_ARGS__}; memcpy(d + n, x_, sizeof x_); n += sizeof x_; } while (0)
    D(18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x8e, 0x36, 0x18, 0x00, 0x13, 0x01, 1, 2, 3, 1); /* device: USB 1.10 */
    D(9, 2, 0, 0, 4, 1, 0, 0x80, 50);                                                    /* configuration */
    D(9, 4, 0, 0, 0, 1, 1, 0, 0);                                                        /* audio control */
    D(10, 0x24, 1, 0x00, 0x01, 0x40, 0, 2, 1, 2);                                        /* header UAC 1.00 */
    D(12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0);                                     /* IT 1: USB streaming */
    D(9, 0x24, 3, 2, 0x03, 0x06, 0, 1, 0);                                               /* OT 2: line out, from 1 */
    D(10, 0x24, 6, 5, 1, 1, 0x03, 0, 0, 0);                                              /* FU 5: mute, volume */
    D(9, 4, 1, 0, 0, 1, 2, 0, 0);                                                        /* out, alt 0 */
    D(9, 4, 1, 1, 2, 1, 2, 0, 0);                                                        /* out, alt 1: 2 endpoints */
    D(7, 0x24, 1, 1, 1, 0x01, 0x00);                                                     /* AS general */
    D(11, 0x24, 2, 1, 2, 3, 24, 1, 0x80, 0xbb, 0x00);                                    /* type I, 2 ch, 3 bytes, 24 bits, 48000 */
    D(9, 5, 0x01, 0x05, 0x26, 0x01, 1, 0, 0x81);                                         /* EP 0x01 OUT iso async, sync 0x81 */
    D(7, 0x25, 1, 0x01, 0, 0, 0);
    D(9, 5, 0x81, 0x11, 3, 0, 1, 2, 0);                                                  /* EP 0x81 IN iso feedback */
    D(9, 4, 2, 0, 0, 1, 2, 0, 0);                                                        /* in, alt 0 */
    D(9, 4, 2, 1, 1, 1, 2, 0, 0);                                                        /* in, alt 1 */
    D(7, 0x24, 1, 3, 1, 0x01, 0x00);
    D(11, 0x24, 2, 1, 2, 3, 24, 1, 0x80, 0xbb, 0x00);
    D(9, 5, 0x82, 0x05, 0x26, 0x01, 1, 0, 0);                                            /* EP 0x82 IN iso async data */
    D(9, 4, 3, 0, 2, 1, 3, 0, 0);                                                        /* MIDI streaming */
    D(7, 0x24, 1, 0, 1, 0x41, 0);
    D(6, 0x24, 2, 1, 1, 0);                                                              /* MIDI in jack, embedded */
    D(9, 0x24, 3, 1, 2, 1, 1, 1, 0);                                                     /* MIDI out jack */
#undef D
    return n;
}

/* a loop of delay frames: what goes out comes back in that much later (at -6 dB), run in blocks of f */
static void loop_sim(PrLat *l, int f, int delay, int total, float noise)
{
    float *line = calloc((size_t)total + (size_t)delay + 4096, sizeof(float));
    float in[1024 * 2], out[1024 * 2];
    unsigned seed = 1;
    for (int64_t pos = 0; pos < total; pos += f) {
        for (int i = 0; i < f; i++) {
            seed = seed * 1103515245u + 12345u;
            float n = noise * ((float)(seed >> 16 & 0x7fff) / 16384.f - 1.f);
            float x = pos + i >= delay ? line[pos + i - delay] * 0.5f : 0.f;
            in[2 * i] = x + n, in[2 * i + 1] = n;
        }
        memset(out, 0, sizeof out);
        prl_block(l, in, 2, out, 2, f, pos);
        for (int i = 0; i < f; i++) line[pos + i] = out[2 * i];
    }
    free(line);
}

int main(void)
{
    /* ---- descriptors */
    uint8_t d[512];
    size_t n = blob(d);
    PrBuf t = {0};
    PrUsbSum s;
    int k = pr_usb_desc(d, n, &t, &s);
    CHECK(k == 23, "every descriptor read (%d)", k);
    CHECK(s.usb_bcd == 0x0110 && s.uac == 1, "USB 1.1, UAC 1 (%x, %d)", s.usb_bcd, s.uac);
    CHECK(s.out_sync == 1 && s.out_feedback && !s.out_implicit, "output asynchronous, with feedback (%d %d %d)", s.out_sync, s.out_feedback, s.out_implicit);
    CHECK(s.in_sync == 1 && s.in_ch == 2 && s.in_bits == 24 && s.out_ch == 2, "input asynchronous, 2 ch, 24 bits (%d %d %d)", s.in_sync, s.in_ch, s.in_bits);
    CHECK(s.nrates == 1 && s.rates[0] == 48000, "48 kHz listed (%d: %d)", s.nrates, s.rates[0]);
    CHECK(s.out_maxpacket == 294 && s.alt_settings == 2, "max packet and alternate settings (%d %d)", s.out_maxpacket, s.alt_settings);
    CHECK(s.midi_in_jacks == 1 && s.midi_out_jacks == 1, "MIDI jacks (%d %d)", s.midi_in_jacks, s.midi_out_jacks);
    CHECK(t.s && strstr(t.s, "line connector") && strstr(t.s, "feature unit 5") && strstr(t.s, "mute volume") && strstr(t.s, "rates 48000 Hz"),
          "the text names the terminals, controls and rates");
    pr_free(&t);
    /* cut short, and garbage: no crash, a note */
    k = pr_usb_desc(d, 30, &t, &s);
    CHECK(k >= 1 && strstr(t.s, "cut short"), "a short blob read as far as it goes");
    pr_free(&t);
    uint8_t junk[64];
    for (int i = 0; i < 64; i++) junk[i] = (uint8_t)(i * 37 + 11);
    pr_usb_desc(junk, sizeof junk, NULL, &s);
    CHECK(1, "garbage: no crash");

    /* an implicit-feedback output: the capture endpoint in the playback's alternate setting */
    {
        uint8_t im[128];
        size_t m = 0;
#define D(...) do { const uint8_t x_[] = {__VA_ARGS__}; memcpy(im + m, x_, sizeof x_); m += sizeof x_; } while (0)
        D(9, 4, 0, 0, 0, 1, 1, 0, 0);
        D(9, 0x24, 1, 0x00, 0x02, 0, 0, 0, 0);
        D(9, 4, 1, 1, 2, 1, 2, 0x20, 0);
        D(7, 5, 0x01, 0x05, 0x40, 0x00, 1);
        D(7, 5, 0x82, 0x25, 0x40, 0x00, 1); /* IN, async, implicit feedback data */
#undef D
        pr_usb_desc(im, m, NULL, &s);
        CHECK(s.uac == 2 && s.out_implicit, "implicit feedback seen (UAC %d, %d)", s.uac, s.out_implicit);
    }

    /* ---- the loop's latency, exactly, at each block size */
    static const int F[] = {32, 64, 128, 256};
    for (int i = 0; i < 4; i++) {
        PrLat l;
        prl_init(&l, 48000, 0.02f, 0);
        loop_sim(&l, F[i], 700, 48000 * 4, 0.001f);
        double mn, med, mx;
        int got = prl_stats(&l, &mn, &med, &mx);
        double want = 700 * 1000.0 / 48000;
        CHECK(got >= 6 && l.sent >= 6 && got == l.sent, "%d frames: every click back (%d of %d)", F[i], got, l.sent);
        CHECK(med >= want && med < want + 0.2 && mx - mn < 0.05, "%d frames: the round trip %.3f ms (%.3f-%.3f), want %.3f", F[i], med, mn, mx, want);
    }
    {   /* no loop: nothing found, and quiet: nothing sent */
        PrLat l;
        prl_init(&l, 48000, 0.02f, 0);
        float in[256] = {0}, out[256];
        for (int64_t p = 0; p < 48000 * 3; p += 128) { memset(out, 0, sizeof out); prl_block(&l, in, 2, out, 2, 128, p); }
        CHECK(l.sent >= 4 && l.found == 0, "no loop: clicks sent, none found (%d, %d)", l.sent, l.found);
        prl_init(&l, 48000, 0.02f, 1);
        float peak = 0;
        for (int64_t p = 0; p < 48000 * 3; p += 128) {
            memset(out, 0, sizeof out);
            prl_block(&l, in, 2, out, 2, 128, p);
            for (int i = 0; i < 256; i++) peak = fmaxf(peak, fabsf(out[i]));
        }
        CHECK(l.sent == 0 && peak == 0.f, "quiet: nothing out (%d, %g)", l.sent, peak);
    }
    {   /* a noisy input: the threshold rises with it, the click is still found */
        PrLat l;
        prl_init(&l, 48000, 0.02f, 0);
        loop_sim(&l, 128, 500, 48000 * 3, 0.03f);
        CHECK(l.found >= 4 && l.thr > 0.1f - 1e-6f, "noise 0.03: threshold %.3f, %d found", l.thr, l.found);
    }

    /* ---- picking */
    PrRun r[6];
    memset(r, 0, sizeof r);
    for (int i = 0; i < 6; i++) {
        snprintf(r[i].card, sizeof r[i].card, "desktop");
        r[i].state = PR_DONE, r[i].driver = 1, r[i].way = 2, r[i].rate = 48000, r[i].periods = 2, r[i].loop = 1, r[i].sent = 10, r[i].found = 10;
        r[i].periods_expected = 1000, r[i].periods_done = 1000;
    }
    r[0].frames = 256, r[0].lat_med = 20;
    r[1].frames = 128, r[1].lat_med = 12;
    r[2].frames = 64, r[2].lat_med = 8, r[2].xruns = 3; /* not clean */
    r[3].frames = 64, r[3].periods = 3, r[3].lat_med = 9.5;
    r[4].frames = 128, r[4].periods = 3, r[4].lat_med = 14;
    r[5].frames = 32, r[5].lat_med = 6, r[5].state = PR_FAILED;
    int safer, b = pr_pick(r, 6, 1, 2, 48000, &safer);
    CHECK(b == 3, "the least latency that ran clean: 64 x 3 (%d)", b);
    CHECK(safer == 1, "the safer: 128 x 2 (%d)", safer);
    r[3].rejected = 1;
    b = pr_pick(r, 6, 1, 2, 48000, &safer);
    CHECK(b == 1 && safer == 4, "64 x 3 failed when run long: 128 x 2, safer 128 x 3 (%d, %d)", b, safer);
    CHECK(pr_pick(r, 6, 0, 0, 0, &safer) == -1 && safer == -1, "the other driver: none");
    r[1].periods_done = 900; /* periods missing: not clean */
    CHECK(!pr_clean(r + 1), "a tenth of the periods missing: not clean");
    r[0].found = 2; /* most clicks lost */
    CHECK(!pr_clean(r + 0), "most clicks lost: not clean");
    char key[160];
    pr_run_key(r + 3, key, sizeof key);
    CHECK(!strcmp(key, "desktop|new|plughw linked|48000|64x3"), "the key (%s)", key);

    /* ---- the journal */
    const char *j = "start desktop|new|plughw|48000|128x2\nend desktop|new|plughw|48000|128x2 2\nstart desktop|new|hw: linked|48000|32x2\n"
                    "start desktop|new|hw:|48000|64x2\nend desktop|new|hw:|48000|64x2 3\n";
    char keys[8][160];
    int u = pr_journal_unfinished(j, keys, 8);
    CHECK(u == 1 && !strcmp(keys[0], "desktop|new|hw: linked|48000|32x2"), "the run never ended (%d: %s)", u, u ? keys[0] : "");
    CHECK(pr_journal_unfinished("", keys, 8) == 0 && pr_journal_unfinished(NULL, keys, 8) == 0, "no journal: nothing");

    /* ---- audio.txt */
    char out[1024];
    const char *a = "in=\nout=\nbuffer=0\nbuffer@desktop=32\nperiods3@desktop=2048\ntune=1\ndriver=new\nauto@other=128\n";
    pr_apply_settings(a, "desktop", 64, 2, out, sizeof out);
    CHECK(strstr(out, "buffer@desktop=64\n") && strstr(out, "auto@desktop=64\n") && !strstr(out, "periods3@desktop"), "the card's lines set (%s)", out);
    CHECK(strstr(out, "auto@other=128\n") && strstr(out, "tune=1\n") && strstr(out, "driver=new\n") && strstr(out, "buffer=0\n"), "the rest kept");
    char again[1024];
    pr_apply_settings(a, "desktop", 128, 3, again, sizeof again);
    CHECK(strstr(again, "periods3@desktop=128\n") && strstr(again, "auto@desktop=128\n"), "three periods kept for the card (%s)", again);
    pr_apply_settings("", "desktop", 64, 2, again, sizeof again);
    CHECK(!strcmp(again, "auto@desktop=64\n"), "an empty file: just the card's AUTO (%s)", again);
    char tiny[10];
    pr_apply_settings(a, "desktop", 64, 2, tiny, sizeof tiny);
    CHECK(strlen(tiny) == 9, "cut at the buffer's end (%zu)", strlen(tiny));

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
