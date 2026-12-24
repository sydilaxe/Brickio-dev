/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's reasoning (probe/pr_analyze.c), on the host: a full-speed UAC 1 interface's descriptors
 * decoded (an asynchronous output with its feedback endpoint, the rates it lists, a MIDI jack); a cable
 * loop's round trip found exactly, block by block, at 32 to 256 frames, and nothing found with no loop;
 * the best run and a safer one picked; a frozen run found in the journal; an app's audio.txt rewritten
 * for a card and nothing else touched. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../probe/pr_analyze.h"
#include "../src/pwfree.h"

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
    snprintf(r[3].via, sizeof r[3].via, "hub");
    pr_run_key(r + 3, key, sizeof key);
    CHECK(!strcmp(key, "desktop@hub|new|plughw linked|48000|64x3"), "the key, connected through a hub (%s)", key);
    {
        /* the period ALSA gave: 32 asked, 48 got (the MixPre-6 II) */
        PrRun g = r[4];
        g.frames = 32, g.got_frames = 48;
        CHECK(pr_frames(&g) == 48 && pr_frames(r + 4) == 128, "the period it ran at (%d)", pr_frames(&g));
        /* what A writes: only what the apps take (0.7.3) */
        CHECK(pr_app_frames(&g) == 48, "A writes the period it ran at, when the apps take it");
        g.got_frames = 44;
        CHECK(pr_app_frames(&g) == 32, "the interface gave 44: A writes the 32 asked (%d)", pr_app_frames(&g));
        g.frames = 45, g.got_frames = 0;
        CHECK(pr_app_frames(&g) == 48, "45 asked (a 44.1 kHz packet): A writes 48 (%d)", pr_app_frames(&g));
        g.frames = 32, g.got_frames = 48;
        /* a bluebox's own losses: not clean */
        g.bbm.n = 0;
        CHECK(pr_clean(&g), "clean without the bluebox's counters");
        /* an xrun as the streams start (the MCHStreamer's 48 x 3, 30 s): not counted; one later is */
        g.xruns = 1, g.xruns_start = 1;
        CHECK(pr_clean(&g), "an xrun at the start alone: clean");
        g.xruns = 2;
        CHECK(!pr_clean(&g), "an xrun after the start: not clean");
        g.xruns = 0, g.xruns_start = 0;
        /* a debug run (2 s) and the cable check: never the choice */
        PrRun d[2] = {r[4], r[4]};
        d[0].debug = 1, d[1].phase = PR_PHASE_CABLE;
        CHECK(pr_pick(d, 2, -1, 0, 0, NULL) == -1, "a diagnosis and the cable check aren't choices");
    }
    {
        char via[8], line[240];
        pr_usb_path("1-1.2", "12", "480", "1da0:2188", "USB2.0 Hub", "480", via, sizeof via, line, sizeof line);
        CHECK(!strcmp(via, "hub") && strstr(line, "1da0:2188") && strstr(line, "translator") && strstr(line, "EHCI"), "through a hub: %s", line);
        pr_usb_path("2-1", "12", "12", NULL, NULL, NULL, via, sizeof via, line, sizeof line);
        CHECK(!strcmp(via, "direct") && strstr(line, "OHCI") && !strstr(line, "translator"), "direct: %s", line);
        pr_usb_path("1-1.1.4", "480", "480", "2109:2822", "USB2.0 Hub", "480", via, sizeof via, line, sizeof line);
        CHECK(!strcmp(via, "hub") && strstr(line, "2 hubs") && !strstr(line, "translator"), "two hubs, high speed: %s", line);
        pr_usb_path("usb1", "480", "480", NULL, NULL, NULL, via, sizeof via, line, sizeof line);
        CHECK(!via[0] && !line[0], "not a device: nothing");
    }

    /* ---- the journal */
    const char *j = "start desktop|new|plughw|48000|128x2\nend desktop|new|plughw|48000|128x2 2\nstart desktop|new|hw: linked|48000|32x2\n"
                    "start desktop|new|hw:|48000|64x2\nend desktop|new|hw:|48000|64x2 3\n";
    char keys[8][160];
    int u = pr_journal_unfinished(j, keys, 8);
    CHECK(u == 1 && !strcmp(keys[0], "desktop|new|hw: linked|48000|32x2"), "the run never ended (%d: %s)", u, u ? keys[0] : "");
    {
        const char *jh = "start desktop|new|hw:|48000|128x2\nend desktop|new|hw:|48000|128x2 5\nstart desktop|built-in|hw:|48000|32x2\n";
        char hk[8][160];
        int h = pr_journal_unfinished(jh, hk, 8);
        CHECK(h == 2 && !strcmp(hk[0], "desktop|new|hw:|48000|128x2"), "a run stuck in the kernel counts as a freeze (%d)", h);
        CHECK(pr_froze_driver(hk, h, "desktop", 1) && !pr_froze_driver(hk, h, "desktop", 0) && !pr_froze_driver(hk, h, "other", 1),
              "the newer driver froze with desktop; the built-in only at a risky size");
        char hv[1][160] = {"desktop@direct|new|hw: linked|48000|128x2"};
        CHECK(pr_froze_driver(hv, 1, "desktop", 1) && !pr_froze_driver(hv, 1, "desktop", 0) && !pr_froze_driver(hv, 1, "desk", 1),
              "a key with how it's connected: the same card");
    }
    CHECK(pr_journal_unfinished("", keys, 8) == 0 && pr_journal_unfinished(NULL, keys, 8) == 0, "no journal: nothing");

    /* ---- PipeWire's device list (wpctl status), the interface's id */
    {
        const char *st = "PipeWire 'pipewire-0' [0.3.65]\n"
                         "Audio\n \xe2\x94\x9c\xe2\x94\x80 Devices:\n \xe2\x94\x82      42. audiocodec                          [alsa]\n"
                         " \xe2\x94\x82      44. Foo: Bar 2i2                        [alsa]\n"
                         " \xe2\x94\x82      57. MixPre-6 II                         [alsa]\n \xe2\x94\x82\n"
                         " \xe2\x94\x9c\xe2\x94\x80 Sinks:\n \xe2\x94\x82  *   63. MixPre-6 II Analog Stereo           [vol: 1.00]\n";
        CHECK(pwf_device(st, "MixPre-6 II") == 57 && pwf_device(st, "audiocodec") == 42, "wpctl's device ids (%d)", pwf_device(st, "MixPre-6 II"));
        CHECK(pwf_device(st, "bluebox") == 0 && pwf_device(st, "") == 0 && pwf_device("", "MixPre-6 II") == 0, "not listed: 0 (never a sink's id)");
        int ids[8];
        char seen[200];
        int nd = pwf_device_ids(st, ids, 8, seen, sizeof seen);
        CHECK(nd == 3 && ids[0] == 42 && ids[1] == 44 && ids[2] == 57 && strstr(seen, "57. MixPre-6 II [alsa]"), "every device's id (%d: %s)", nd, seen);
        CHECK(pwf_is_card("  * api.alsa.card = \"1\"\n    api.alsa.card.name = \"MixPre-6 II\"\n", 1) &&
                  !pwf_is_card("    api.alsa.card = \"0\"\n", 1) && pwf_is_card("\"api.alsa.card\": 1,", 1) &&
                  !pwf_is_card("    api.alsa.card = \"12\"\n", 1),
              "a device's ALSA card, from wpctl inspect or pw-dump");
        const char *dump = "[\n  {\n    \"id\": 30,\n    \"type\": \"PipeWire:Interface:Node\",\n    \"info\": { \"props\": { \"api.alsa.card\": 1 } }\n  },\n"
                           "  {\n    \"id\": 57,\n    \"type\": \"PipeWire:Interface:Device\",\n    \"info\": { \"props\": { \"api.alsa.card\": 1 } }\n  }\n]\n";
        CHECK(pwf_dump_device(dump, 1) == 57 && pwf_dump_device(dump, 0) == 0, "pw-dump: the device's id, not a node's");
    }

    /* ---- audio.txt */
    char out[1024];
    const char *a = "in=\nout=\nbuffer=0\nbuffer@desktop=32\nperiods3@desktop=2048\ntune=1\ndriver=new\nauto@other=128\n";
    pr_apply_settings(a, "desktop", NULL, 64, 2, -1, 0, out, sizeof out);
    CHECK(strstr(out, "buffer@desktop=64\n") && strstr(out, "auto@desktop=64\n") && !strstr(out, "periods3@desktop"), "the card's lines set (%s)", out);
    CHECK(strstr(out, "auto@other=128\n") && strstr(out, "tune=1\n") && strstr(out, "driver=new\n") && strstr(out, "buffer=0\n"), "the rest kept");
    char again[1024];
    pr_apply_settings(a, "desktop", NULL, 128, 3, -1, 0, again, sizeof again);
    CHECK(strstr(again, "periods3@desktop=128\n") && strstr(again, "auto@desktop=128\n"), "three periods kept for the card (%s)", again);
    pr_apply_settings("", "desktop", NULL, 64, 2, -1, 0, again, sizeof again);
    CHECK(!strcmp(again, "auto@desktop=64\n"), "an empty file: just the card's AUTO (%s)", again);
    /* by its USB identity (0.7): the card-id lines moved to it, the driver and the configuration for it alone */
    pr_apply_settings(a, "desktop", "2ab6:0001", 128, 3, 0, 0, again, sizeof again);
    CHECK(strstr(again, "auto@2ab6:0001=128\n") && strstr(again, "buffer@2ab6:0001=128\n") && strstr(again, "periods3@2ab6:0001=128\n") &&
              strstr(again, "driver@2ab6:0001=builtin\n") && !strstr(again, "@desktop") && strstr(again, "driver=new\n"),
          "by key: the old lines moved, the driver for it alone, the general one kept (%s)", again);
    char third[1024];
    pr_apply_settings(again, "II", "2ab6:0001", 64, 2, 1, 2, third, sizeof third);
    CHECK(strstr(third, "auto@2ab6:0001=64\n") && !strstr(third, "periods3@2ab6") && strstr(third, "driver@2ab6:0001=new\n") &&
              !strstr(third, "=builtin") && strstr(third, "usbconfig@2ab6:0001=2\n"),
          "again: replaced, not added to (%s)", third);
    char fourth[1024];
    pr_apply_settings(third, "II", "2ab6:0001", 128, 2, -1, 0, fourth, sizeof fourth);
    CHECK(strstr(fourth, "driver@2ab6:0001=new\n") && strstr(fourth, "auto@2ab6:0001=128\n") && !strstr(fourth, "usbconfig@"),
          "a run that didn't compare the drivers: the driver chosen before kept (%s)", fourth);
    char tiny[10];
    pr_apply_settings(a, "desktop", NULL, 64, 2, -1, 0, tiny, sizeof tiny);
    CHECK(strlen(tiny) == 9, "cut at the buffer's end (%zu)", strlen(tiny));
    /* the same in an app's file: saved; no file, none made; a full card and a file too big to take in: left as it was */
    {
        char dir[] = "build/probe-XXXXXX", p[64], tmp[80], got[400] = "";
        CHECK(mkdtemp(dir), "no folder");
        snprintf(p, sizeof p, "%s/audio.txt", dir), snprintf(tmp, sizeof tmp, "%s.tmp", p);
        CHECK(pr_apply_file(p, "desktop", NULL, 64, 2, -1, 0) == 0 && access(p, F_OK), "an audio.txt made for an app with none");
        FILE *f = fopen(p, "w");
        fputs("in=x\nauto@desktop=128\n", f), fclose(f);
        CHECK(!symlink("/dev/full", tmp), "no link");
        CHECK(pr_apply_file(p, "desktop", NULL, 64, 2, -1, 0) == -1 && errno == ENOSPC, "a full card not said");
        f = fopen(p, "r"), got[fread(got, 1, sizeof got - 1, f)] = 0, fclose(f);
        CHECK(!strcmp(got, "in=x\nauto@desktop=128\n") && access(tmp, F_OK), "a full card cost the settings: '%s'", got);
        CHECK(pr_apply_file(p, "desktop", NULL, 64, 2, -1, 0) == 1, "not saved");
        f = fopen(p, "r"), got[fread(got, 1, sizeof got - 1, f)] = 0, fclose(f);
        CHECK(!strcmp(got, "in=x\nauto@desktop=64\n"), "saved: '%s'", got);
        f = fopen(p, "w");
        for (int i = 0; i < 20000; i++) fputc(i % 50 == 49 ? '\n' : 'x', f);
        fclose(f);
        CHECK(pr_apply_file(p, "desktop", NULL, 64, 2, -1, 0) == -1 && errno == EFBIG, "a file too big: part of it kept");
        f = fopen(p, "r"), fseek(f, 0, SEEK_END);
        CHECK(ftell(f) == 20000, "a file too big was cut to %ld", ftell(f));
        fclose(f), unlink(p), rmdir(dir);
    }

    /* the firmware's side: /proc's stream file, usbmon's text, the stalls, the fixed delay */
    {
        const char *st = "x : USB Audio\n\nPlayback:\n  Status: Running\n    Interface = 1\n    Altset = 1\n    Packet Size = 294\n"
                         "    Momentary freq = 48001 Hz (0x30.0040)\n    Feedback Format = 10.14\n  Interface 1\n\nCapture:\n  Status: Running\n"
                         "    Momentary freq = 48000 Hz (0x30.0000)\n";
        char fmt[16];
        double hz = pr_stream_freq(st, 1, fmt, sizeof fmt);
        CHECK(fabs(hz - (48 + 64 / 65536.0) * 1000) < 1e-6 && !strcmp(fmt, "10.14"), "playback's momentary rate %f, format %s", hz, fmt);
        CHECK(pr_stream_freq("Playback:\n  Status: Stop\n\nCapture:\n    Momentary freq = 48000 Hz (0x30.0000)\n", 1, fmt, sizeof fmt) == 0,
              "a stopped playback: no rate (not the capture's)");
        PrUsbmon m;
        memset(&m, 0, sizeof m);
        pr_usbmon_line(&m, "ffff8800 100 C Zo:1:004:1 0:1:500:0 8 0:0:288 0:288:294 0:582:288 0:870:288 0:1158:282 2304 >", "1:004", 288);
        pr_usbmon_line(&m, "ffff8801 200 C Zi:1:004:2 0:1:508:1 8 0:0:288 -18:288:0 0:288:288 0:576:288 0:864:288 2304 = 00000000", "1:004", 288);
        pr_usbmon_line(&m, "ffff8802 300 C Zi:1:004:1 0:16:512:0 1 0:0:3 3 = 00000c", "1:004", 288);
        pr_usbmon_line(&m, "ffff8803 400 C Zi:1:004:1 0:16:528:0 1 0:0:3 3 = 10000c", "1:004", 288);
        pr_usbmon_line(&m, "ffff8804 500 C Zi:1:005:2 0:1:508:0 8 0:0:1 2304 = 00", "1:004", 288);
        pr_usbmon_line(&m, "ffff8805 600 S Zi:1:004:2 -115:1:508 8 -18:0:294 2352 <", "1:004", 288);
        CHECK(m.ok && m.urbs[0] == 1 && m.pkts[0] == 8 && m.len_min[0] == 282 && m.len_max[0] == 294 && m.len_n[0][2] == 1 && m.len_n[0][1] == 3,
              "playback packets: %u urbs, %u packets, %d..%d", m.urbs[0], m.pkts[0], m.len_min[0], m.len_max[0]);
        CHECK(m.urbs[1] == 1 && m.errs[1] == 1 && m.len_min[1] == 0, "capture: an error counted (%u), a short packet (%d)", m.errs[1], m.len_min[1]);
        CHECK(m.fb_n == 2 && fabs(m.fb_min - 48.0) < 1e-9 && fabs(m.fb_max - (48.0 + 16 / 16384.0)) < 1e-9 && m.ep[2] == 1,
              "feedback 10.14: %u values, %f..%f", m.fb_n, m.fb_min, m.fb_max);

        PrRun r;
        memset(&r, 0, sizeof r);
        for (int i = 0; i < 5; i++) r.ev_t[r.nev] = 2.0f + i * 16.0f, r.ev_ms[r.nev] = 60.0f, r.ev_kind[r.nev++] = 'g';
        double per, gap;
        CHECK(pr_events_period(&r, &per, &gap) && fabs(per - 16) < 1e-4 && fabs(gap - 60) < 1e-4, "stalls every 16 s found (%f, %f)", per, gap);
        r.ev_t[2] = 9.0f;
        CHECK(!pr_events_period(&r, &per, &gap), "irregular stalls: no period");

        PrRun rr[3];
        memset(rr, 0, sizeof rr);
        for (int i = 0; i < 3; i++) {
            rr[i].state = PR_DONE, rr[i].loop = 1, rr[i].found = rr[i].sent = 29, rr[i].rate = 48000, rr[i].driver = 0;
            rr[i].held_out = 240 * (i + 1), rr[i].held_in = 0, rr[i].lat_med = 5.0 * (i + 1) + 12.0 + i;
        }
        double md, mn, mx;
        int k = pr_fixed_delay(rr, 3, 0, &md, &mn, &mx);
        CHECK(k == 3 && fabs(md - 13) < 1e-9 && fabs(mn - 12) < 1e-9 && fabs(mx - 14) < 1e-9, "the fixed delay: %d runs, %f (%f..%f)", k, md, mn, mx);
        CHECK(pr_fixed_delay(rr, 3, 1, &md, &mn, &mx) == 0, "none on the other driver");
    }

    /* a bluebox's own counters (the metrics add-on's reply, layout 1) */
    {
        uint32_t w[PB_COUNT], a[PB_COUNT], z[PB_COUNT];
        uint8_t buf[PB_COUNT * 4];
        char why[96];
        memset(a, 0, sizeof a);
        a[PB_MAGIC] = PR_BBM_MAGIC, a[PB_LAYOUT] = 1u | (PB_COUNT * 4u) << 16, a[PB_TICK] = 10000, a[PB_RATE] = 48000, a[PB_FB] = 48000u * 16384 / 1000;
        a[PB_P_WRITE] = 600, a[PB_P_READ] = 0, a[PB_C_WRITE] = 0x8f0, a[PB_C_READ] = 0x10; /* 100 frames; (0x8e0)/6 = 378 */
        a[PB_OUT_DROPS] = 5, a[PB_WIN_OUT_DROPS] = 2, a[PB_BLOCKS] = 1000, a[PB_BUSY_SUM] = 0, a[PB_PERIOD_SUM] = 0;
        a[PB_PMIN] = 9999, a[PB_CAP_MIN] = 0x900, a[PB_CONNECTS] = 1;
        memcpy(buf, a, sizeof buf);
        CHECK(pr_bbm_parse(buf, sizeof buf, w, why, sizeof why) == 0 && w[PB_RATE] == 48000, "a reply read");
        CHECK(pr_bbm_parse(buf, 100, w, why, sizeof why) < 0 && strstr(why, "layout"), "a cut reply refused (%s)", why);
        buf[0] ^= 1;
        CHECK(pr_bbm_parse(buf, sizeof buf, w, why, sizeof why) < 0 && strstr(why, "not a metrics"), "the magic checked");
        memcpy(z, a, sizeof z);
        z[PB_TICK] = 12000, z[PB_P_WRITE] = 300, z[PB_P_READ] = 0;                /* 50 frames */
        z[PB_OUT_DROPS] = 7, z[PB_WIN_OUT_DROPS] = 1;                                /* a window ended: 8 - 7 = 1 */
        z[PB_SILENT] = 3, z[PB_CAP_DROP_BYTES] = 60, z[PB_TRIMS] = 2;
        z[PB_BLOCKS] = 1000 + 3000, z[PB_PERIOD_SUM] = 3000u * 320000, z[PB_BUSY_SUM] = 3000u * 32000; /* 480 MHz, 10 % */
        z[PB_BUSY_MAX] = 48000, z[PB_PERIOD_MAX] = 480000, z[PB_PMIN] = 40, z[PB_PMAX] = 120, z[PB_CAP_MIN] = 60, z[PB_CAP_MAX] = 600;
        PrBbm b;
        memset(&b, 0, sizeof b);
        PrBbmSum s;
        pr_bbm_add(&b, a);
        CHECK(!pr_bbm_sum(&b, &s), "one snapshot: nothing to say");
        pr_bbm_add(&b, z);
        CHECK(pr_bbm_sum(&b, &s) && fabs(s.secs - 2) < 1e-9, "two snapshots, 2 s apart (%f)", s.secs);
        {
            PrRun lr;
            memset(&lr, 0, sizeof lr);
            lr.state = PR_DONE, lr.frames = 128, lr.periods = 2, lr.bbm = b;
            CHECK(!pr_clean(&lr), "the bluebox lost packets: not clean, whatever the Brick saw");
        }
        CHECK(s.out_drops == 1 && s.silent == 3 && s.cap_drop_frames == 10 && s.trims == 2, "losses (%u %u %u %u)", s.out_drops, s.silent, s.cap_drop_frames, s.trims);
        CHECK(fabs(s.mhz - 480) < 1e-6 && fabs(s.load_pct - 10) < 1e-6 && fabs(s.busy_peak_us - 100) < 1e-6 && fabs(s.gap_peak_us - 1000) < 1e-6,
              "the engine: %f MHz, %f %%, %f us, %f us", s.mhz, s.load_pct, s.busy_peak_us, s.gap_peak_us);
        CHECK(s.play_min == 40 && s.play_max == 120 && s.cap_min == 10 && s.cap_max == 100, "the run's low and high (%d %d %d %d)", s.play_min, s.play_max, s.cap_min, s.cap_max);
        CHECK(b.play_lo == 50 && b.play_hi == 100 && b.cap_lo == 378 && fabs(b.fb_lo - 48000) < 1e-6, "sampled fills (%d %d %d, %f)", b.play_lo, b.play_hi, b.cap_lo, b.fb_lo);
        PrBuf t = {0};
        pr_bbm_text(&t, &b);
        CHECK(t.s && strstr(t.s, "load 10.0 %") && strstr(t.s, "dropped (ring full) 1") && strstr(t.s, "~480 MHz"), "the report's lines:\n%s", t.s ? t.s : "");
        pr_free(&t);
        /* 30 s at 400 MHz: the cycle sums wrap (twice), and the silent blocks start again with each 1.6 s window */
        memset(&b, 0, sizeof b);
        uint32_t c[PB_COUNT];
        memcpy(c, a, sizeof c);
        c[PB_SILENT] = 150, c[PB_PERIOD_SUM] = 4000000000u, c[PB_BUSY_SUM] = 4100000000u;
        pr_bbm_add(&b, c);
        for (int i = 0; i < 300; i++) {
            c[PB_TICK] += 100, c[PB_BLOCKS] += 150, c[PB_PERIOD_SUM] += 150u * 266667, c[PB_BUSY_SUM] += 150u * 120000;
            c[PB_SILENT] = (i % 16 == 15) ? 0 : c[PB_SILENT] + (i == 3);
            pr_bbm_add(&b, c);
        }
        CHECK(pr_bbm_sum(&b, &s) && fabs(s.secs - 30) < 1e-9 && fabs(s.mhz - 400) < 0.01 && fabs(s.load_pct - 45) < 0.01,
              "wrapped cycle sums: %f s, %f MHz, %f %%", s.secs, s.mhz, s.load_pct);
        CHECK(s.silent == 1, "a window starting again isn't a loss (%u silent)", s.silent);
        /* the timeline: which came first */
        {
            double rt[100];
            uint64_t lost[100];
            for (int i = 0; i < 100; i++) {
                rt[i] = 0.5 + i * 0.1;
                /* losses grow at 2.0 s (before a dropout at 2.15), and at 5.05 (after one at 4.9) */
                lost[i] = (rt[i] >= 2.0 - 1e-9 ? 10 : 0) + (rt[i] >= 5.05 - 1e-9 ? 20 : 0);
            }
            double st[] = {2.15, 2.25 /* the same dropout's stall */, 4.9, 7.0, 0.2 /* before the reads */};
            int be, af, no;
            int k = pr_bbm_order(rt, lost, 100, st, 5, &be, &af, &no);
            CHECK(k == 3 && be == 1 && af == 1 && no == 1, "dropouts against losses: %d (%d before, %d after, %d none)", k, be, af, no);
            /* and a packet the Brick didn't send at 3.0 s, far from any dropout: a click on its own */
            for (int i = 0; i < 100; i++) lost[i] += rt[i] >= 3.0 - 1e-9 ? 1 : 0;
            uint64_t alone = pr_bbm_alone(rt, lost, 100, st, 5);
            CHECK(alone == 1, "skips away from dropouts: %llu", (unsigned long long)alone);
        }
        memset(&b, 0, sizeof b);
        b.state = -1, snprintf(b.why, sizeof b.why, "none (stalled)");
        pr_bbm_text(&t, &b);
        CHECK(t.s && strstr(t.s, "none (stalled)"), "no add-on: said so");
        pr_free(&t);
    }

    { /* the tuning test's windows (0.7.5) */
        PrTuneWin w[40];
        PrTune t;
        /* a start at 96 frames, held at 144: up 24 a window, past it to 160, back to 144; jitter ±20 around the middle */
        static const int MID[] = {96, 120, 160, 150, 146, 144, 143, 145, 144, 144, 144, 142, 144, 146, 144, 144, 144, 144, 144, 144};
        for (int i = 0; i < 20; i++) {
            w[i].t = 1.6f * (float)(i + 1), w[i].lo = (short)(MID[i] - 20), w[i].hi = (short)(MID[i] + 20);
            w[i].integ = i < 3 ? 10 * i : 20, w[i].fb = 48000.48f;
        }
        pr_tune_analyze(w, 20, &t);
        CHECK(t.nwin == 20 && t.hold == 144, "held at 144 (%d)", t.hold);
        CHECK(t.first_lo == 76 && t.first_hi == 116, "the first window");
        CHECK(t.settle_win == 3 && t.start_dev == -48, "settled after 3 windows (%d), furthest off -48 (%d)", t.settle_win, t.start_dev);
        CHECK(t.overshoot == 16, "overshoot 16 (%d)", t.overshoot);
        CHECK(t.steady_lo == 122 && t.steady_hi == 170 && t.spread == 40 && t.crossings == 0, "steady %d-%d, spread %d", t.steady_lo, t.steady_hi, t.spread);
        CHECK(t.integ_lo == 0 && t.integ_hi == 20 && !t.integ_pinned, "integrator 0-20, not at a limit");
        CHECK(fabs(t.ppm - 10) < 0.5, "10 ppm (%f)", t.ppm);
        /* hunting: never within the tolerance, swinging ±30; the integrator at its limit (40) */
        for (int i = 0; i < 20; i++) w[i].lo = w[i].hi = (short)(144 + (i % 4 < 2 ? 30 : -30)), w[i].integ = 40;
        pr_tune_analyze(w, 20, &t);
        CHECK(t.settle_win == -1 && t.crossings >= 4, "hunting: never settled, crossings %d", t.crossings);
        CHECK(t.integ_pinned == 20, "the integrator at its limit (%d)", t.integ_pinned);
        PrBuf tb = {0};
        pr_tune_text(&tb, &t);
        CHECK(tb.s && strstr(tb.s, "NEVER settled") && strstr(tb.s, "AT ITS LIMIT"), "said so");
        pr_free(&tb);
        pr_tune_analyze(w, 3, &t);
        CHECK(t.nwin == 3 && t.hold == -1, "three windows: too few");
        pr_tune_analyze(w, 0, &t);
        CHECK(t.nwin == 0, "none");
    }

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
