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

    if (chdir("/") == 0) sh("rm -rf %s");
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
