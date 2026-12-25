/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The pop-up's BRICK AUDIO row (usbaudio.c's ua_set_brick): what the audio callback sends and takes, the bottom port
 * between the clock link, another Brick and closing, a rate that isn't the app's. usbaudio.c itself is in here, with
 * a link and a blinkauto that only note what they're asked. */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include "../src/usbaudio.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
const char *SDLCALL SDL_GetAudioDeviceName(int i, int cap) { (void)i, (void)cap; return NULL; }
SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID d) { (void)d; return SDL_AUDIO_STOPPED; }
const char *SDLCALL SDL_GetCurrentAudioDriver(void) { return "none"; }
const char *SDLCALL SDL_GetError(void) { return ""; }
int SDLCALL SDL_GetNumAudioDevices(int cap) { (void)cap; return 0; }
Uint32 SDLCALL SDL_GetTicks(void) { return 0; }
SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *g, int ch) { (void)n, (void)cap, (void)w, (void)g, (void)ch; return 0; }
void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d, (void)p; }

/* the clock link: up or not, with the data channel or not */
static int up, data, begun, refuse, with_data;
int link_follow_state(void) { return up; }
void link_follow_stop(void) { up = 0; }
int link_follow_resume(void) { if (up || !begun) return up; with_data = data; return up = !refuse; }
int link_follow_start(const char *a, void (*f)(const uint8_t *, int, uint64_t, void *), void *u, void (*n)(const char *))
{ (void)a, (void)f, (void)u, (void)n; begun = 1, with_data = data; return up = !refuse; }
void link_follow_data(int on) { data = on; }

/* blinkauto: the last block sent, a steady stereo to take */
static int led, followed, stopped, peers, peer_rate, cfg_rate, sent_n;
static float sent[2 * 64];
int bla_lead_start(const BlConfig *c, const char *s) { (void)s; led++, cfg_rate = c->rate; return 0; }
int bla_follow_start(const BlConfig *c) { followed++, cfg_rate = c->rate; return 0; }
void bla_stop(void) { stopped++; }
void bla_send(int p, const float *s, int n, double h) { (void)p, (void)h; sent_n = n; memcpy(sent, s, sizeof(float) * 2 * (size_t)n); }
int bla_pull(int p, float *d, int n, double *h) { (void)p, (void)h; for (int i = 0; i < n; i++) d[2 * i] = 0.25f, d[2 * i + 1] = -0.25f; return 1; }
int bla_peers(BlinkHello *h) { if (peers && h) snprintf(h->name, sizeof h->name, "HI5"); return peers; }
int bla_rate(int p) { (void)p; return peer_rate; }

/* the apps: what they were given, and an output of their own */
static float got_l, got_r;
static int got_on;
static void app(const float *in, float *out, int n, int have, void *ud)
{
    (void)ud, got_l = in[0], got_r = in[1], got_on = have;
    for (int i = 0; i < n; i++) out[2 * i] = 0.5f, out[2 * i + 1] = 0.125f;
}
static float mc_got[8];
static int mc_ich, mc_on;
static void app_mc(const float *in, int ich, float *out, int och, int n, int have, void *ud)
{
    (void)ud, mc_ich = ich, mc_on = have;
    for (int k = 0; k < ich && k < 8; k++) mc_got[k] = in[k];
    for (int i = 0; i < n * och; i++) out[i] = 0.01f * (float)(i % och + 1) + 0.001f * (float)(i / och);
}

int main(void)
{
    enum { N = 64 };
    float cap[8 * N], play[8 * N];
    char nm[32];
    int r;
    for (int i = 0; i < 8 * N; i++) cap[i] = 0.1f * (float)(i % 8);
    cfg.app = "TEST", cfg.process = app, rate_hz = 48000;
    CHECK(ua_brick() == -1, "no row until the app names itself");
    cfg.brick_name = "Test";
    CHECK(ua_brick() == 0, "the row, off");
    setenv("TEST_BRICKAUDIO", "0", 1);
    CHECK(ua_brick() == -1, "TEST_BRICKAUDIO=0: no row");
    unsetenv("TEST_BRICKAUDIO");

    /* off: nothing goes, nothing comes */
    atomic_store(&out_ch, 2), atomic_store(&in_ch, 2);
    dx_period(cap, play, N, NULL);
    CHECK(!sent_n && got_r == cap[1] && got_on, "off: the interface's input, nothing sent");

    /* SEND: the app's output, the clock link as it was */
    up = begun = 1, with_data = 0;
    ua_set_brick(1);
    dx_period(cap, play, N, NULL);
    CHECK(ua_brick() == 1 && led == 1 && up && !with_data, "SEND: leading, the bottom port not touched");
    CHECK(sent_n == N && sent[0] == 0.5f && sent[2 * N - 1] == 0.125f, "the output sent (%d, %f)", sent_n, sent[0]);
    CHECK(play[0] == 0.5f && got_r == cap[1], "and played here, from this input");

    /* LISTEN: the other Brick's sound for the input, the link still up, with the data channel */
    sent_n = 0;
    ua_set_brick(2);
    dx_period(cap, play, N, NULL);
    CHECK(followed == 1 && up && with_data, "LISTEN: the port with both");
    CHECK(got_l == 0.25f && got_r == -0.25f && got_on && !sent_n, "the other Brick is the input (%f %f)", got_l, got_r);
    peers = 1, peer_rate = 48000;
    CHECK(ua_brick_peers(nm, sizeof nm, &r) == 1 && !strcmp(nm, "HI5") && !r, "who's there: %s, %d", nm, r);
    peer_rate = 44100;
    ua_tick(); /* (the pop-up closed) */
    dx_period(cap, play, N, NULL);
    ua_brick_peers(nm, sizeof nm, &r);
    CHECK(r == 44100 && got_l == 0.f && !got_on, "another rate: said, and silent (%d, %f)", r, got_l);
    peer_rate = 48000, ua_tick();
    dx_period(cap, play, N, NULL);
    CHECK(got_l == 0.25f, "and heard once they agree");

    /* the audio at another rate */
    rate_hz = 96000, brick_rate();
    CHECK(followed == 2 && cfg_rate == 96000 && ua_brick() == 2, "the sessions again at the new rate (%d)", cfg_rate);
    rate_hz = 48000, brick_rate();

    ua_set_brick(0);
    CHECK(ua_brick() == 0 && up && !with_data, "off: the clock link alone again");

    /* every channel to the app: only the chosen pair is taken; an app with no input gets two channels */
    cfg.process_mc = app_mc;
    mc_in = calloc((size_t)MAXFR * MAXCH, sizeof(float)), mc_out = calloc((size_t)MAXFR * MAXCH, sizeof(float));
    atomic_store(&in_ch, 8), atomic_store(&out_ch, 8), atomic_store(&in_pair, 1), atomic_store(&out_pair, 2);
    ua_set_brick(2);
    dx_period(cap, play, N, NULL);
    CHECK(mc_ich == 8 && mc_got[1] == cap[1] && mc_got[2] == 0.25f && mc_got[3] == -0.25f && mc_got[4] == cap[4], "pair 3-4 is the Brick's, the rest the interface's");
    atomic_store(&in_ch, 0);
    dx_period(cap, play, N, NULL);
    CHECK(mc_ich == 2 && mc_got[0] == 0.25f && mc_on, "no input: the Brick's two");
    ua_set_brick(1);
    dx_period(cap, play, N, NULL);
    CHECK(fabsf(sent[0] - 0.05f) < 1e-6f && fabsf(sent[1] - 0.06f) < 1e-6f, "SEND: the output's chosen pair (%f %f)", sent[0], sent[1]);
    /* the iPad taking 8 channels of an app on a stereo interface: the Brick still gets its pair whole */
    atomic_store(&out_ch, 2), atomic_store(&out_pair, 0), ar_init(&ui_ring), atomic_store(&ui_ring.ch, 8), atomic_store(&ui_mode_now, UI_RECORD);
    CHECK(ipad_och(2) == 8, "8 made for the iPad (%d)", ipad_och(2));
    dx_period(cap, play, N, NULL);
    CHECK(fabsf(sent[10] - 0.015f) < 1e-6f && fabsf(sent[11] - 0.025f) < 1e-6f && fabsf(play[11] - 0.025f) < 1e-6f,
          "SEND beside the iPad's 8 channels (%f %f)", sent[10], sent[11]);
    atomic_store(&ui_ring.ch, 2), atomic_store(&ui_mode_now, UI_OFF), atomic_store(&out_ch, 8);
    ua_set_brick(0);

    /* no clock link in use: one for this, gone with it */
    up = begun = 0;
    ua_set_brick(2);
    CHECK(ua_brick() == 2 && up && with_data, "LISTEN with no link up: its own");
    ua_set_brick(0);
    CHECK(!up, "and gone again");
    /* a port that can't be had */
    refuse = 1;
    ua_set_brick(2);
    CHECK(ua_brick() == 0 && !up && !data, "the port refused: OFF");
    refuse = 0;

    /* closing, whichever the app stops first: the link stays off */
    up = begun = 1;
    ua_set_brick(2);
    link_follow_stop(), ua_stop();
    CHECK(ua_brick() == 0 && !up, "closing, the link first");
    up = 1;
    ua_set_brick(2);
    int s0 = stopped;
    ua_stop(), link_follow_stop();
    CHECK(ua_brick() == 0 && !up && stopped == s0 + 1, "closing, the audio first");

    /* AUTO's buffer. An interface pulled out and put back (an MCHStreamer): dropouts as it goes, on what stands in for it
     * and as it opens again, spread over 20 s. They aren't the buffer's, and it stays; later ones are, and it grows */
    brick_mode = 0, buf_user = 0, buffer = 64, grow_at = 0;
    Uint32 t = 1000;
#define FOR_S(s) for (const Uint32 end = t + (s) * 1000; t < end; t += 100) auto_grow(t)
#define DROPS(n) atomic_fetch_add(&dropouts, n)
    just_opened = 1;
    FOR_S(30);
    CHECK(buffer == 64, "AUTO, nothing missed: 64 (%d)", buffer);
    DROPS(1), just_opened = 1; FOR_S(1);  /* gone: the output stands in */
    DROPS(2); FOR_S(15);
    DROPS(1), just_opened = 1; FOR_S(1);  /* back */
    DROPS(2); FOR_S(40);
    CHECK(buffer == 64, "AUTO, the interface pulled out and put back: still 64 (%d)", buffer);
    DROPS(2); FOR_S(21);
    CHECK(buffer == 64, "AUTO, two dropouts: still 64 (%d)", buffer);
    DROPS(3); FOR_S(21);
    CHECK(buffer == 256, "AUTO, three dropouts of its own: it grows, to the least on two streams (%d)", buffer);
    buf_user = 256, DROPS(5); FOR_S(30);
    CHECK(buffer == 256, "a buffer that was chosen stays (%d)", buffer);

    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
