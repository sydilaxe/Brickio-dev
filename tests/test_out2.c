/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The second output (uaout2.h, the pop-up's OUTPUT 2): two interfaces as one device. Which is which, with two of the same
 * too; the app's channels; the two heard together, on clocks that differ; one pulled out and put back; what's kept.
 * usbaudio.c itself is in here, on a stand-in for SDL's devices (the app's own output, its callback called here in time)
 * and for ALSA (fake_asound.c: the second). */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "../src/usbaudio.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *devs[4];
static int ndevs;
static char opened[128]; /* the output opened last */
static Uint32 skip_ms;   /* SDL's clock moved on by hand */
static Uint32 real_ms(void) { return (Uint32)(mono_ns() / 1000000) + skip_ms; }

void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
const char *SDLCALL SDL_GetAudioDeviceName(int i, int cap) { return !cap && i < ndevs ? devs[i] : NULL; }
SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID d) { (void)d; return SDL_AUDIO_STOPPED; }
const char *SDLCALL SDL_GetCurrentAudioDriver(void) { return "stand-in"; }
const char *SDLCALL SDL_GetError(void) { return "refused"; }
int SDLCALL SDL_GetNumAudioDevices(int cap) { return cap ? 0 : ndevs; }
Uint32 SDLCALL SDL_GetTicks(void) { return real_ms(); }
void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d, (void)p; }
SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *g, int ch)
{
    (void)cap, (void)ch;
    snprintf(opened, sizeof opened, "%s", n ? n : "");
    *g = *w;
    return 2;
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


/* /proc/asound, as two or three interfaces make it */
static void put_file(const char *p, const char *t)
{
    char path[200];
    snprintf(path, sizeof path, "build/out2root/proc/asound/%s", p);
    FILE *f = fopen(path, "w");
    if (f) fputs(t, f), fclose(f);
}
static void card(int n, const char *id, const char *usbid, int ch)
{
    char p[96], t[400];
    snprintf(p, sizeof p, "build/out2root/proc/asound/card%d", n), mkdir(p, 0755);
    snprintf(p, sizeof p, "card%d/id", n), snprintf(t, sizeof t, "%s\n", id), put_file(p, t);
    snprintf(p, sizeof p, "card%d/usbid", n), snprintf(t, sizeof t, "%s\n", usbid), put_file(p, t);
    snprintf(p, sizeof p, "card%d/stream0", n);
    snprintf(t, sizeof t, "X : USB Audio\n\n%s:\n  Status: Stop\n  Interface 1\n    Altset 1\n    Format: S16_LE\n    Channels: %d\n    Rates: 48000\n",
             ch ? "Playback" : "Capture", ch ? ch : 2);
    put_file(p, t);
}

/* the app: an impulse on output 1 and on output 3 (its frame 0 of each half second) */
static int app_och;
static long app_at;
static void app_mc(const float *in, int ich, float *out, int och, int n, int have, void *ud)
{
    (void)in, (void)ich, (void)have, (void)ud, app_och = och;
    for (int i = 0; i < n; i++, app_at++)
        if (app_at % 12000 < 8) {
            out[i * och] = 0.5f;
            if (och > 2) out[i * och + 2] = 0.5f;
        }
}

/* the app's own output running for s seconds in real time, FR frames a callback, two callbacks queued (so a block's first
 * frame is heard one callback after it's asked for); the impulses' moments as heard there */
enum { FR = 256, MAXI = 64 };
static double heard_main[MAXI];
static int nheard;
static double run_t0;
static long run_n;
static void run_for(double s)
{
    static float play[2 * FR];
    if (!run_n) run_t0 = (double)mono_ns() / 1e9;
    static float was;
    for (long k = 0, blocks = (long)(s * 48000 / FR); k < blocks; k++, run_n++) {
        const double at = run_t0 + (double)run_n * FR / 48000.0;
        while ((double)mono_ns() / 1e9 < at) usleep(200);
        out_cb(NULL, (Uint8 *)play, (int)sizeof play);
        for (int i = 0; i < FR; i++) {
            const float v = play[2 * i];
            if (v > 0.25f && was <= 0.25f && nheard < MAXI) heard_main[nheard++] = at + (double)(FR + i) / 48000.0;
            was = v;
        }
        if (!(run_n & 7)) ua_tick();
    }
}

int main(void)
{
    if (!getenv("OUT2_FAKE")) { /* (again, with the stand-in for ALSA found first) */
        setenv("LD_LIBRARY_PATH", "build/fake", 1), setenv("OUT2_FAKE", "1", 1);
        execl("/proc/self/exe", "test_out2", (char *)NULL);
    }
    mkdir("build/out2root", 0755), mkdir("build/out2root/proc", 0755), mkdir("build/out2root/proc/asound", 0755);
    uad_root("build/out2root");
    remove("build/out2.txt");
    char nm[64];
    int first, usb;

    /* which card a name is: two of the same */
    card(1, "SP1FX", "1209:0001", 2), card(2, "SP1FX_1", "1209:0001", 2), card(3, "Mic", "aaaa:0001", 0);
    const char *two = " 0 [audiocodec     ]: audiocodec - audiocodec\n                      audiocodec\n"
                      " 1 [SP1FX          ]: USB-Audio - SP-1FX\n                      x SP-1FX at usb-1.1, full speed\n"
                      " 2 [SP1FX_1        ]: USB-Audio - SP-1FX\n                      x SP-1FX at usb-1.2, full speed\n"
                      " 3 [Mic            ]: USB-Audio - A Mic\n                      x A Mic at usb-1.3, full speed\n";
    put_file("cards", two);
    CHECK(card_of("SP-1FX, USB Audio", &usb) == 1 && usb, "the first");
    CHECK(card_of("SP-1FX, USB Audio (2)", &usb) == 2 && usb, "the second of the same name");
    CHECK(card_of("SP-1FX, USB Audio (3)", &usb) == 2, "one more than there are: the last");
    CHECK(card_of("Nothing (2)", &usb) == -1, "none");

    /* the app starts: no row without process_mc or another output; off until chosen */
    devs[0] = "SP-1FX, USB Audio", devs[1] = "SP-1FX, USB Audio (2)", ndevs = 2;
    UaConfig c = {.app = "TEST", .process_mc = app_mc, .no_input = 1, .settings = "build/out2.txt"};
    setenv("TEST_TUNE", "0", 1), setenv("TEST_DRIVER", "builtin", 1), setenv("TEST_MLOCK", "0", 1), setenv("TEST_NOIDLE", "0", 1);
    setenv("TEST_PIPEWIRE", "keep", 1), setenv("TEST_DUPLEX", "0", 1), setenv("TEST_BUFFER", "256", 1);
    ua_start(&c);
    UaStatus s;
    ua_status(&s);
    CHECK(ua_out2() == 0 && s.out_ch == 2 && out_card == 1, "two of the same: the first is the output, the second there to choose (%d, %d ch, card %d)", ua_out2(), s.out_ch, out_card);
    run_for(0.1);
    CHECK(app_och == 2, "off: the app makes the interface's two (%d)", app_och);

    ua_cycle_out2(1);
    CHECK(o2_card_n == 2, "chosen: the other one (card %d)", o2_card_n);
    run_for(4.0);
    ua_status(&s);
    int ch = ua_out2_channels(nm, sizeof nm, &first);
    CHECK(ua_out2() == 2 && ch == 2 && first == 3 && !strcmp(nm, "SP-1FX"), "playing on 3-4 (%d, %d ch from %d, %s)", ua_out2(), ch, first, nm);
    CHECK(app_och == 4 && s.out_ch == 4 && s.out_dev_ch == 2, "four outputs for the app (%d, %d, %d)", app_och, s.out_ch, s.out_dev_ch);
    CHECK(atomic_load(&o2_hold_main) > 0 && s.out_ms > 2 * 256 / 48.f + 0.5f, "the main one held back (%d frames), and the latency says so (%.1f ms)",
          atomic_load(&o2_hold_main), s.out_ms);

    /* the same impulse on both, as heard */
    double (*t0)(void) = (double (*)(void))dlsym(O2A.lib, "fake_heard_at");
    float *h = dlsym(O2A.lib, "fake_heard");
    volatile int *gone = dlsym(O2A.lib, "fake_gone");
    int pairs = 0;
    double worst = 0;
    for (int i = 0; i < nheard; i++) {
        if (heard_main[i] < run_t0 + 2.6 || heard_main[i] > run_t0 + 3.9) continue; /* (the hold set, and settled) */
        const long at = lrint((heard_main[i] - t0()) * 48000);
        long best = 99999;
        for (long k = at - 3000; k < at + 3000; k++)
            if (k > 0 && k < 48000 * 6 && h[k] > 0.25f && h[k - 1] <= 0.25f && labs(k - at) < labs(best)) best = k - at;
        if (labs(best) < 3000) pairs++;
        if (fabs((double)best) > worst) worst = fabs((double)best);
    }
    printf("the two apart by %.2f ms at most, over %d hits; the main one held back %.1f ms\n", worst / 48, pairs, atomic_load(&o2_hold_main) / 48.0);
    CHECK(pairs >= 4 && worst < 72, "the two heard together, to 1.5 ms (%d hits, %.0f frames)", pairs, worst);

    /* pulled out: the app's own goes on, with its two channels; put back: four again */
    *gone = 1;
    run_for(0.6);
    ua_status(&s);
    CHECK(app_och == 2 && s.out_ch == 2 && ua_out2() == 1, "gone: two channels (%d, %d)", app_och, ua_out2());
    *gone = 0;
    run_for(1.2);
    CHECK(app_och == 4 && ua_out2() == 2, "back: four (%d, %d)", app_och, ua_out2());

    /* the app's own output moved onto the second's interface: they change places */
    ua_cycle_device(0, 1), ua_cycle_device(0, 1);
    CHECK(!strcmp(out_name, "SP-1FX, USB Audio (2)") && out_card == 2 && o2_card_n == 1, "swapped (card %d, second %d)", out_card, o2_card_n);
    ua_cycle_device(0, 1);
    CHECK(out_card == 1 && o2_card_n == 2, "AUTO again (%d, %d)", out_card, o2_card_n);

    /* kept, and read back */
    ua_stop();
    CHECK(o2_card_n == -1, "closed");
    o2_key[0] = 0, load();
    CHECK(!strcmp(o2_key, "1209:0001"), "kept in audio.txt (%s)", o2_key);

    /* two that differ: the one chosen as second isn't taken as the first by AUTO, though it comes first */
    card(1, "Synth", "bbbb:0002", 2), card(2, "SP1FX", "1209:0001", 8);
    put_file("cards", " 1 [Synth          ]: USB-Audio - A Synth\n                      x\n 2 [SP1FX          ]: USB-Audio - SP-1FX\n                      x\n");
    devs[0] = "SP-1FX, USB Audio", devs[1] = "A Synth, USB Audio";
    CHECK(!strcmp(pick(0), devs[1]), "AUTO leaves the second one's interface (%s)", pick(0));
    ndevs = 1;
    CHECK(!strcmp(pick(0), devs[0]), "but takes it when it's alone");
    /* the hold: silence, then the same frames late; the other way with none */
    static float lb[O2_LINE * 2], io[2 * 512];
    O2Line l = {.buf = lb, .xf = O2_XF};
    int bad = 0;
    for (int b = 0; b < 40; b++) {
        for (int i = 0; i < 512; i++) io[2 * i] = (float)(b * 512 + i), io[2 * i + 1] = -io[2 * i];
        o2_line(&l, io, 2, 512, b < 4 ? 0 : 700);
        for (int i = 0; i < 512; i++) {
            const int n = b * 512 + i, want = b < 4 ? n : n - 700;
            if ((b < 4 || b > 5) && (io[2 * i] != (float)want || io[2 * i + 1] != (float)-want)) bad++;
        }
    }
    CHECK(!bad, "held back 700 frames (%d wrong)", bad);

    printf("test_out2: %s: %d checks, %d failed\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
