/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The bottom port between the clock link and the iPad (usbaudio.c's ua_set_ipad and ua_stop), on uaipad.h's stand-in
 * for /sys: the link is let go of while the iPad has the port, is back when it's off, and stays off when the app is
 * closing (ua_stop), whichever of the two the app stops first. usbaudio.c itself is in here, with a link that only
 * counts. */
#define _GNU_SOURCE
#include <ftw.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* configfs takes a folder's own files away with it, where a plain folder isn't empty: the stand-in does too */
static char R[128];
static int gone(const char *p, const struct stat *s, int t, struct FTW *f) { (void)s, (void)t, (void)f; return remove(p); }
static int cfg_rmdir(const char *p)
{
    if (!*R || strncmp(p, R, strlen(R))) return rmdir(p); /* (only ever inside the stand-in) */
    return nftw(p, gone, 8, FTW_DEPTH | FTW_PHYS);
}
#define rmdir cfg_rmdir
#include "../src/usbaudio.c"
#undef rmdir

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* no SDL here, and no sound: only what usbaudio.c needs to link */
void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
const char *SDLCALL SDL_GetAudioDeviceName(int i, int cap) { (void)i, (void)cap; return NULL; }
SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID d) { (void)d; return SDL_AUDIO_STOPPED; }
const char *SDLCALL SDL_GetCurrentAudioDriver(void) { return "none"; }
const char *SDLCALL SDL_GetError(void) { return ""; }
int SDLCALL SDL_GetNumAudioDevices(int cap) { (void)cap; return 0; }
Uint32 SDLCALL SDL_GetTicks(void) { return 0; }
SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *g, int ch) { (void)n, (void)cap, (void)w, (void)g, (void)ch; return 0; }
void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d, (void)p; }

/* the app's link: up or not, how often it was set up again, and whether link_follow_start ever ran (as link.c has it) */
static int up, resumed, begun;
int link_follow_state(void) { return up; }
void link_follow_stop(void) { up = 0; }
int link_follow_resume(void) { if (up || !begun) return up; resumed++; return up = 1; }

static void sh(const char *fmt)
{
    char c[1200];
    snprintf(c, sizeof c, fmt, R, R, R, R);
    if (system(c) != 0) printf("FAIL: %s\n", c), fails++;
}
static int gadget(void)
{
    char p[256];
    struct stat st;
    snprintf(p, sizeof p, "%s/sys/kernel/config/usb_gadget/" UI_GADGET "/UDC", R);
    char v[64] = "";
    return stat(p, &st) == 0 && ui_get(p, v, sizeof v);
}

/* an app whose output k is 0.05 (k + 1), and how many it was asked for */
static int asked;
static void mc_lanes(const float *in, int ic, float *out, int oc, int n, int have, void *ud)
{
    (void)in, (void)ic, (void)have, (void)ud;
    asked = oc;
    for (int i = 0; i < n * oc; i++) out[i] = 0.05f * (float)(i % oc + 1);
}
static void mc_none(const float *in, int ic, float *out, int oc, int n, int have, void *ud) { (void)in, (void)ic, (void)out, (void)oc, (void)n, (void)have, (void)ud; }

int main(void)
{
    snprintf(R, sizeof R, "/tmp/brickio-ipadlink-%d", (int)getpid());
    sh("mkdir -p %s/app %s/sys/class/udc/5100000.udc-controller %s/sys/kernel/config/usb_gadget && cd %s/app && "
       "touch usb_f_uac2_bk.ko usb_f_midi_bk.ko");
    char app[160];
    snprintf(app, sizeof app, "%s/app", R);
    if (chdir(app) != 0) return 1; /* (the modules are looked for in the working folder) */
    ui_root(R);

    CHECK(ua_ipad() == 0, "the row is there, off");

    /* on and off again from the pop-up */
    up = begun = 1;
    ua_set_ipad(UI_RECORD);
    CHECK(ua_ipad() == UI_RECORD && gadget() && !up, "RECORD: the iPad has the port, the link let go");
    ua_set_ipad(UI_SAMPLE);
    CHECK(ua_ipad() == UI_SAMPLE && gadget() && !up && !resumed, "SAMPLE next: the link still off");
    ua_set_ipad(UI_OFF);
    CHECK(ua_ipad() == 0 && !gadget() && up && resumed == 1, "off: the link is back on the port");

    /* closing with the iPad on, the link stopped first (Columbia Street, Hi5, Jaffedrone, RadioScan) */
    resumed = 0;
    ua_set_ipad(UI_RECORD);
    link_follow_stop();
    ua_stop();
    CHECK(ua_ipad() == 0 && !gadget(), "closing: the iPad off, the port let go");
    CHECK(!up && !resumed, "closing: the link isn't set up again (up %d, set up again %d times)", up, resumed);

    /* and the audio stopped first */
    up = 1, resumed = 0;
    ua_set_ipad(UI_RECORD);
    ua_stop();
    link_follow_stop();
    CHECK(!gadget() && !up && !resumed, "closing, the audio first: the same");

    /* without the iPad, ua_stop leaves the link to the app */
    up = 1;
    ua_stop();
    CHECK(up && !resumed, "closing, no iPad: the link is the app's to stop");

    /* a link that wasn't up isn't set up by the iPad going */
    up = 0, resumed = 0;
    ua_set_ipad(UI_RECORD);
    ua_set_ipad(UI_OFF);
    CHECK(!up && !resumed, "no link before: none after");

    /* SAMPLE's channels from the pop-up: 4 and 8 only for an app that takes every channel */
    ua_set_ipad(UI_OFF);
    ua_cycle_ipad(1), ua_cycle_ipad(1);
    CHECK(ua_ipad() == UI_SAMPLE && ua_ipad_channels() == 2, "a stereo app: SAMPLE");
    ua_cycle_ipad(1);
    CHECK(ua_ipad() == UI_OFF, "a stereo app: then OFF");
    cfg.process_mc = mc_none;
    in_pair_want = 1;
    atomic_store(&in_ch, 2);
    ua_cycle_ipad(-1);
    UaStatus st;
    ua_status(&st);
    CHECK(ua_ipad() == UI_SAMPLE && ua_ipad_channels() == 8 && gadget(), "left from OFF: SAMPLE 8 CH");
    CHECK(st.in_ch == 8 && st.in_pair == 1 && st.in_name[0], "the app's inputs are the iPad's 8 (%d, pair %d)", st.in_ch, st.in_pair);
    ua_cycle_ipad(-1);
    ua_status(&st);
    CHECK(ua_ipad_channels() == 4 && st.in_ch == 4, "then SAMPLE 4 CH");

    /* the iPad's 4 channels on interfaces of 0, 2 and 6 inputs: each lands on its own, inputs 5-6 stay */
    for (int c = 0; c <= 6; c = c ? c + 4 : 2) {
        ui_start(UI_SAMPLE, 48000);
        float ip[64 * 4], in[64 * 8];
        uint64_t t = 1000000000ull;
        int ok = 0, dry = 0, ich = c, on = 0;
        for (int b = 0; b < 200; b++, t += 64ull * 1000000000ull / 48000) {
            for (int i = 0; i < 256; i++) ip[i] = 0.1f * (float)(i % 4 + 1);
            for (int i = 0; i < 64 * c; i++) in[i] = -0.1f * (float)(i % c + 1);
            if (b) ar_push(&ui_ring, ip, 64, 4, AR_ALL, t), atomic_store(&ui_block, 64); /* (nothing yet at first) */
            ich = c, on = ipad_in_mc(in, &ich, 64, t, c > 0);
            int good = ich == (c > 4 ? c : 4);
            for (int k = 0; k < ich; k++) {
                float want = k < 4 ? 0.1f * (float)(k + 1) : -0.1f * (float)(k + 1);
                good &= fabsf(in[63 * ich + k] - want) < 0.001f;
            }
            ok += good && on;
            if (!b) dry = on;
        }
        CHECK(ok > 150, "%d inputs: the iPad's channels each in place (%d of 200)", c, ok);
        CHECK(dry == (c > 4), "%d inputs, the iPad silent: the others %s", c, c > 4 ? "still live" : "aren't there");
    }
    ua_set_ipad(UI_OFF);
    ua_status(&st);
    CHECK(st.in_ch == 2 && st.in_pair == 0 && !st.in_name[0], "off: the interface's inputs again");

    /* RECORD's channels: the row's seven steps, then the app's outputs through both ways of running the interface */
    static const struct { int m, c; } STEP[] = {{1, 2}, {1, 4}, {1, 8}, {2, 2}, {2, 4}, {2, 8}, {0, 2}};
    for (int k = 0; k < 7; k++) {
        ua_cycle_ipad(1);
        CHECK(ua_ipad() == STEP[k].m && ua_ipad_channels() == STEP[k].c, "step %d: mode %d, %d channels", k, ua_ipad(), ua_ipad_channels());
    }
    mc_in = calloc(MAXFR * MAXCH, sizeof(float)), mc_out = calloc(MAXFR * MAXCH, sizeof(float));
    cfg.process_mc = mc_lanes;
    static const int HW[] = {1, 2, 6, 10};
    for (int dx = 0; dx < 2; dx++)
        for (int h = 0; h < 4; h++)
            for (int n = 4; n <= 8; n += 4) {
                int hc = HW[h], bad = 0, heard = 0;
                atomic_store(&out_ch, hc), atomic_store(&in_ch, 0), atomic_store(&have_in, 0);
                ua_set_ipad(UI_OFF), ua_set_ipad_channels(n), ua_set_ipad(UI_RECORD);
                ua_status(&st);
                CHECK(st.out_dev_ch == hc && st.out_ch == (hc > n ? hc : n), "RECORD %d on %d: the app has %d outputs", n, hc, st.out_ch);
                float play[64 * 10], ip[64 * 8];
                uint64_t t = mono_ns();
                for (int b = 0; b < 100; b++, t += 64ull * 1000000000ull / 48000) {
                    memset(play, 0, sizeof play);
                    if (dx) dx_period(NULL, play, 64, NULL);
                    else out_cb(NULL, (Uint8 *)play, (int)sizeof(float) * 64 * hc);
                    for (int i = 0; i < 64 * hc; i++) bad += fabsf(play[i] - (hc == 1 ? 0.075f : 0.05f * (float)(i % hc + 1))) > 0.001f;
                    if (!ar_pull(&ui_ring, ip, 64, 64, t)) continue;
                    int good = 1;
                    for (int k = 0; k < n; k++) good &= fabsf(ip[63 * n + k] - 0.05f * (float)(k + 1)) < 0.001f;
                    heard += good;
                }
                CHECK(asked == st.out_ch && !bad, "RECORD %d on %d%s: the interface plays its own (%d wrong)", n, hc, dx ? ", duplex" : "", bad);
                CHECK(heard > 60, "RECORD %d on %d%s: the iPad gets each (%d of 100)", n, hc, dx ? ", duplex" : "", heard);
            }
    ua_set_ipad(UI_OFF);
    ua_status(&st);
    CHECK(st.out_ch == 10, "off: the interface's outputs again (%d)", st.out_ch);

    if (chdir("/") == 0) sh("rm -rf %s");
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
