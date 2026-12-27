/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Which input usbaudio.c opens: an interface's, or one chosen by name; never the system's default, which with no
 * interface can be the output's own monitor (PipeWire on MustardOS) and feeds the app back into itself.
 * usbaudio.c itself is in here, on a stand-in for SDL's devices. */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include "../src/usbaudio.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *devs[2][4]; /* [capture] */
static int ndevs[2], refuse_named_in; /* inputs opened by name fail */
static int default_ins, named_ins, is_open[16];
static Uint32 now_ms = 1;

void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID d) { is_open[d] = 0; }
const char *SDLCALL SDL_GetAudioDeviceName(int i, int cap) { return i < ndevs[!!cap] ? devs[!!cap][i] : NULL; }
SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID d) { (void)d; return SDL_AUDIO_STOPPED; }
const char *SDLCALL SDL_GetCurrentAudioDriver(void) { return "stand-in"; }
const char *SDLCALL SDL_GetError(void) { return "refused"; }
int SDLCALL SDL_GetNumAudioDevices(int cap) { return ndevs[!!cap]; }
Uint32 SDLCALL SDL_GetTicks(void) { return now_ms; }
void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d, (void)p; }
SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *g, int ch)
{
    static SDL_AudioDeviceID next = 1;
    (void)ch;
    if (cap && !n) default_ins++;
    if (cap && n) {
        if (refuse_named_in) return 0;
        named_ins++;
    }
    *g = *w;
    next = next % 15 + 1;
    is_open[next] = 1;
    return next;
}

/* the clock link and blinkauto: not used here */
int link_follow_state(void) { return 0; }
void link_follow_stop(void) {}
int link_follow_resume(void) { return 0; }
int link_follow_start(const char *a, void (*f)(const uint8_t *, int, uint64_t, void *), void *u, void (*n)(const char *))
{ (void)a, (void)f, (void)u, (void)n; return 0; }
void link_follow_data(int on) { (void)on; }
int bla_lead_start(const BlConfig *c, const char *s) { (void)c, (void)s; return 0; }
int bla_follow_start(const BlConfig *c) { (void)c; return 0; }
void bla_stop(void) {}
void bla_send(int p, const float *s, int n, double h) { (void)p, (void)s, (void)n, (void)h; }
int bla_pull(int p, float *d, int n, double *h) { (void)p, (void)d, (void)n, (void)h; return 0; }
int bla_peers(BlinkHello *h) { (void)h; return 0; }
int bla_rate(int p) { (void)p; return 0; }

static int got_ich = -1, got_on = -1;
static void app_mc(const float *in, int ich, float *out, int och, int n, int have, void *ud)
{
    (void)in, (void)out, (void)och, (void)n, (void)ud, got_ich = ich, got_on = have;
}

static UaStatus status(void)
{
    UaStatus s;
    ua_status(&s);
    return s;
}

int main(void)
{
    static float mi[MAXFR * MAXCH], mo[MAXFR * MAXCH], play[2 * 256];
    ar_init(&ring);
    rate_hz = 48000, ring.rate = 48000, cfg.app = "TEST", cfg.process_mc = app_mc, mc_in = mi, mc_out = mo;
    pw_keep = 1;

    /* the Brick alone: its own output, and no input */
    devs[0][0] = "audiocodec, ", devs[1][0] = "audiocodec, ", ndevs[0] = ndevs[1] = 1;
    follow(1);
    CHECK(out_dev && !in_dev && !default_ins && !named_ins, "the Brick alone: no input opened (%d default, %d named)", default_ins, named_ins);
    CHECK(!status().have_input && !*status().in_name, "and the app told there is none");
    out_cb(NULL, (Uint8 *)play, sizeof play);
    CHECK(got_on == 0 && got_ich == 0, "the audio thread too (%d, %d ch)", got_on, got_ich);
    follow(0);
    CHECK(!in_dev && !default_ins, "still none when the devices change");

    /* an input that was chosen and isn't there any more */
    snprintf(in_want, sizeof in_want, "Gone, USB Audio");
    follow(1);
    CHECK(!in_dev && !default_ins, "a chosen input that has gone: none in its place");
    in_want[0] = 0;

    /* an interface with an input: opened, by name; pulled out again: none */
    devs[1][1] = "Bluebox, USB Audio", ndevs[1] = 2;
    follow(0);
    CHECK(in_dev && named_ins == 1 && !strcmp(status().in_name, "Bluebox, USB Audio") && status().have_input, "a USB input is opened");
    out_cb(NULL, (Uint8 *)play, sizeof play);
    CHECK(got_ich == 2, "and its channels reach the app (%d)", got_ich);
    ndevs[1] = 1;
    follow(0);
    CHECK(!in_dev && !status().have_input && !default_ins, "pulled out: no input, not the default");

    /* one that can't be opened: none, not the default */
    ndevs[1] = 2, refuse_named_in = 1;
    follow(1);
    CHECK(!in_dev && !status().have_input && !default_ins, "an input that won't open: none in its place");
    refuse_named_in = 0;

    /* the Brick's own, chosen by name on the pop-up: that one, by its name; if it won't open, none */
    ndevs[1] = 1, named_ins = 0;
    snprintf(in_want, sizeof in_want, "audiocodec, ");
    follow(1);
    CHECK(in_dev && named_ins == 1 && !default_ins, "the Brick's own input, chosen: opened by name");
    refuse_named_in = 1;
    follow(1);
    CHECK(!in_dev && !default_ins, "and none when it won't open");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
