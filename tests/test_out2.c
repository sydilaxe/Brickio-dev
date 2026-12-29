/* SPDX-License-Identifier: GPL-3.0-or-later */
/* More inputs (uain2.h) at the end. More outputs (uaout2.h, the pop-up's OUTPUT 2, 3 and 4): two and four interfaces as one device. Which is which, with all
 * of them the same too; the app's channels; all heard together, each on its clock; one pulled out from between the others
 * and put back; a bus with no room for one but in 16 bits; what's kept.
 * usbaudio.c itself is in here, on a stand-in for SDL's devices (the app's own output, its callback called here in time)
 * and for ALSA (fake_asound.c: the others). */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "../src/usbaudio.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *devs[4];
static int ndevs, nins; /* nins: the inputs, of the same names */
static char opened[128]; /* the output opened last */
static Uint32 skip_ms;   /* SDL's clock moved on by hand */
static Uint32 real_ms(void) { return (Uint32)(mono_ns() / 1000000) + skip_ms; }

void SDLCALL SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
const char *SDLCALL SDL_GetAudioDeviceName(int i, int cap) { return i < (cap ? nins : ndevs) ? devs[i] : NULL; }
SDL_AudioStatus SDLCALL SDL_GetAudioDeviceStatus(SDL_AudioDeviceID d) { (void)d; return SDL_AUDIO_STOPPED; }
const char *SDLCALL SDL_GetCurrentAudioDriver(void) { return "stand-in"; }
const char *SDLCALL SDL_GetError(void) { return "refused"; }
int SDLCALL SDL_GetNumAudioDevices(int cap) { return cap ? nins : ndevs; }
Uint32 SDLCALL SDL_GetTicks(void) { return real_ms(); }
void SDLCALL SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d, (void)p; }
SDL_AudioDeviceID SDLCALL SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *g, int ch)
{
    (void)ch;
    if (!cap) snprintf(opened, sizeof opened, "%s", n ? n : "");
    *g = *w;
    return cap ? 3 : 2;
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
static int both; /* the cards made have an input too */
static void card(int n, const char *id, const char *usbid, int ch)
{
    char p[96], t[400];
    snprintf(p, sizeof p, "build/out2root/proc/asound/card%d", n), mkdir(p, 0755);
    snprintf(p, sizeof p, "card%d/id", n), snprintf(t, sizeof t, "%s\n", id), put_file(p, t);
    snprintf(p, sizeof p, "card%d/usbid", n), snprintf(t, sizeof t, "%s\n", usbid), put_file(p, t);
    snprintf(p, sizeof p, "card%d/stream0", n);
    snprintf(t, sizeof t, "X : USB Audio\n\n%s:\n  Status: Stop\n  Interface 1\n    Altset 1\n    Format: S16_LE\n    Channels: %d\n    Rates: 48000\n",
             ch ? "Playback" : "Capture", ch ? ch : 2);
    if (both) strcat(t, "\nCapture:\n  Status: Stop\n  Interface 2\n    Altset 1\n    Format: S16_LE\n    Channels: 2\n    Rates: 48000\n");
    put_file(p, t);
}

/* the app: an impulse on outputs 1, 3, 5 and 7 (its frame 0 of each half second) */
static volatile int app_och, app_ich, app_have;
static atomic_int listen; /* what came in, channel by channel: its power, its largest step from frame to frame */
static double in_sum[8];
static long in_n[8];
static float in_step[8], in_was[8];
static long app_at;
static void app_mc(const float *in, int ich, float *out, int och, int n, int have, void *ud)
{
    (void)ud, app_och = och, app_ich = ich, app_have = have;
    for (int c = 0; c < 8; c++) {
        double e = 0;
        for (int i = 0; i < n && c < ich; i++) {
            const float v = in[i * ich + c];
            e += v * v;
            if (atomic_load(&listen) && fabsf(v - in_was[c]) > in_step[c]) in_step[c] = fabsf(v - in_was[c]);
            in_was[c] = v;
        }
        if (atomic_load(&listen)) in_sum[c] += e, in_n[c] += n;
    }
    for (int i = 0; i < n; i++, app_at++)
        if (app_at % 12000 < 8) {
            out[i * och] = 0.5f;
            for (int c = 2; c < och; c += 2) out[i * och + c] = 0.5f;
        }
}

/* the app's own output, on a thread of its own from out_go to out_halt, as SDL's is: FR frames a callback, two callbacks
 * queued (so a block's first frame is heard one callback after it's asked for); the impulses' moments as heard there */
enum { FR = 256, MAXI = 64 };
static double heard_main[MAXI];
static atomic_int nheard, going;
static double run_t0;
static pthread_t out_thr;
static void *out_run(void *arg)
{
    static float play[2 * FR];
    float was = 0;
    (void)arg;
    for (long n = 0; atomic_load(&going); n++) {
        const double at = run_t0 + (double)n * FR / 48000.0;
        while ((double)mono_ns() / 1e9 < at) usleep(200);
        if (atomic_load(&have_in)) { /* the app's own input: a steady 0.05 */
            static float cap[2 * FR];
            for (int i = 0; i < 2 * FR; i++) cap[i] = 0.05f;
            in_cb(NULL, (Uint8 *)cap, (int)sizeof cap);
        }
        out_cb(NULL, (Uint8 *)play, (int)sizeof play);
        for (int i = 0; i < FR; i++) {
            const float v = play[2 * i];
            const int k = atomic_load(&nheard);
            if (v > 0.25f && was <= 0.25f && k < MAXI) heard_main[k] = at + (double)(FR + i) / 48000.0, atomic_store(&nheard, k + 1);
            was = v;
        }
    }
    return NULL;
}
static void out_go(void)
{
    app_at = 0, atomic_store(&nheard, 0), atomic_store(&going, 1), run_t0 = (double)mono_ns() / 1e9;
    pthread_create(&out_thr, NULL, out_run, NULL);
}
static void out_halt(void) { atomic_store(&going, 0), pthread_join(out_thr, NULL); }
/* the app's main loop for s seconds */
static void run_for(double s)
{
    for (const double end = (double)mono_ns() / 1e9 + s; (double)mono_ns() / 1e9 < end; usleep(16000)) ua_tick();
}

/* how far card n's impulses are from the main one's, at most, between the seconds a and b of this run; the hits in *hits */
static double apart(int n, double a, double b, int *hits)
{
    double (*t0)(void) = (double (*)(void))dlsym(O2A.lib, "fake_heard_at");
    const float *h = (const float *)dlsym(O2A.lib, "fake_heard_card") + (long)n * 24 * 48000;
    double worst = 0;
    *hits = 0;
    for (int i = 0; i < nheard; i++) {
        if (heard_main[i] < run_t0 + a || heard_main[i] > run_t0 + b) continue;
        const long at = lrint((heard_main[i] - t0()) * 48000);
        long best = 99999;
        for (long k = at - 3000; k < at + 3000; k++)
            if (k > 0 && k < 48000 * 24 && h[k] > 0.25f && h[k - 1] <= 0.25f && labs(k - at) < labs(best)) best = k - at;
        if (labs(best) < 3000) ++*hits;
        if (fabs((double)best) > worst) worst = fabs((double)best);
    }
    return worst;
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
    out_go();
    UaStatus s;
    ua_status(&s);
    CHECK(ua_outn(2) == 0 && s.out_ch == 2 && out_card == 1, "two of the same: the first is the output, the second there to choose (%d, %d ch, card %d)", ua_outn(2), s.out_ch, out_card);
    run_for(0.1);
    CHECK(app_och == 2, "off: the app makes the interface's two (%d)", app_och);

    ua_cycle_outn(2, 1);
    CHECK(o2[0].card == 2, "chosen: the other one (card %d)", o2[0].card);
    run_for(4.0);
    ua_status(&s);
    int ch = ua_outn_channels(2, nm, sizeof nm, &first);
    CHECK(ua_outn(2) == 2 && ch == 2 && first == 3 && !strcmp(nm, "SP-1FX"), "playing on 3-4 (%d, %d ch from %d, %s)", ua_outn(2), ch, first, nm);
    CHECK(app_och == 4 && s.out_ch == 4 && s.out_dev_ch == 2, "four outputs for the app (%d, %d, %d)", app_och, s.out_ch, s.out_dev_ch);
    CHECK(atomic_load(&o2_hold_main) > 0 && s.out_ms > 2 * 256 / 48.f + 0.5f, "the main one held back (%d frames), and the latency says so (%.1f ms)",
          atomic_load(&o2_hold_main), s.out_ms);

    /* the same impulse on both, as heard */
    volatile int *gone = dlsym(O2A.lib, "fake_gone"), *gone1 = dlsym(O2A.lib, "fake_gone_card"), *small = dlsym(O2A.lib, "fake_small");
    int pairs;
    double worst = apart(2, 2.6, 3.9, &pairs); /* (the hold set, and settled) */
    printf("the two apart by %.2f ms at most, over %d hits; the main one held back %.1f ms\n", worst / 48, pairs, atomic_load(&o2_hold_main) / 48.0);
    CHECK(pairs >= 4 && worst < 96, "the two heard together, to 2 ms (%d hits, %.0f frames)", pairs, worst);

    /* pulled out: the app's own goes on, with its two channels; put back: four again */
    *gone = 1;
    run_for(0.6);
    ua_status(&s);
    CHECK(app_och == 2 && s.out_ch == 2 && ua_outn(2) == 1, "gone: two channels (%d, %d)", app_och, ua_outn(2));
    *gone = 0;
    run_for(1.2);
    CHECK(app_och == 4 && ua_outn(2) == 2, "back: four (%d, %d)", app_och, ua_outn(2));

    /* the app's own output moved onto the second's interface: they change places */
    ua_cycle_device(0, 1), ua_cycle_device(0, 1);
    CHECK(!strcmp(out_name, "SP-1FX, USB Audio (2)") && out_card == 2 && o2[0].card == 1, "swapped (card %d, second %d)", out_card, o2[0].card);
    ua_cycle_device(0, 1);
    CHECK(out_card == 1 && o2[0].card == 2, "AUTO again (%d, %d)", out_card, o2[0].card);

    /* kept, and read back */
    out_halt();
    ua_stop();
    CHECK(o2[0].card == -1, "closed");
    o2_key[0][0] = 0, load();
    CHECK(!strcmp(o2_key[0], "1209:0001"), "kept in audio.txt (%s)", o2_key[0]);

    /* two that differ: the one chosen as second isn't taken as the first by AUTO, though it comes first */
    card(1, "Synth", "bbbb:0002", 2), card(2, "SP1FX", "1209:0001", 8);
    put_file("cards", " 1 [Synth          ]: USB-Audio - A Synth\n                      x\n 2 [SP1FX          ]: USB-Audio - SP-1FX\n                      x\n");
    devs[0] = "SP-1FX, USB Audio", devs[1] = "A Synth, USB Audio";
    CHECK(!strcmp(pick(0), devs[1]), "AUTO leaves the second one's interface (%s)", pick(0));
    ndevs = 1;
    CHECK(!strcmp(pick(0), devs[0]), "but takes it when it's alone");
    /* four of the same: three rows, one after the other; the last on a bus with room for 16 bits only */
    const char *four = " 1 [SP1FX          ]: USB-Audio - SP-1FX\n                      x\n 2 [SP1FX_1        ]: USB-Audio - SP-1FX\n                      x\n"
                       " 3 [SP1FX_2        ]: USB-Audio - SP-1FX\n                      x\n 4 [SP1FX_3        ]: USB-Audio - SP-1FX\n                      x\n";
    for (int i = 1; i <= 4; i++) card(i, "SP1FX", "1209:0001", 2);
    put_file("cards", four);
    devs[0] = "SP-1FX, USB Audio", devs[1] = "SP-1FX, USB Audio (2)", devs[2] = "SP-1FX, USB Audio (3)", devs[3] = "SP-1FX, USB Audio (4)", ndevs = 4;
    remove("build/out2.txt");
    memset(o2_key, 0, sizeof o2_key), *small = 1 << 4;
    ua_start(&c);
    out_go();
    CHECK(out_card == 1 && ua_outn(2) == 0 && ua_outn(3) == -1 && ua_outn(4) == -1, "one row at first (%d, %d, %d)", ua_outn(2), ua_outn(3), ua_outn(4));
    ua_cycle_outn(2, 1);
    CHECK(ua_outn(3) == 0 && ua_outn(4) == -1, "then the next (%d, %d)", ua_outn(3), ua_outn(4));
    ua_cycle_outn(3, 1), ua_cycle_outn(4, 1);
    CHECK(o2[0].card == 2 && o2[1].card == 3 && o2[2].card == 4, "each its own (%d, %d, %d)", o2[0].card, o2[1].card, o2[2].card);
    run_for(3.2);
    ua_status(&s);
    ua_outn_channels(4, nm, sizeof nm, &first);
    CHECK(app_och == 8 && s.out_ch == 8 && first == 7 && ua_outn(4) == 2 && !ua_out_missing(), "eight outputs, the last from %d (%d, %d)", first, app_och, s.out_ch);
    CHECK(atomic_load(&o2[2].s16) && !atomic_load(&o2[1].s16), "the last in 16 bits, the others not");
    for (int i = 2; i <= 4; i++) {
        worst = apart(i, 2.2, 3.1, &pairs);
        printf("card %d of four apart from the first by %.2f ms at most, over %d hits\n", i, worst / 48, pairs);
        CHECK(pairs >= 3 && worst < 96, "card %d together with the first, to 2 ms (%d hits, %.0f frames)", i, pairs, worst);
    }
    /* the third pulled out (its card gone from /proc too): its place is kept, the fourth stays 7-8 and plays on */
    *gone1 = 1 << 3, remove("build/out2root/proc/asound/card3/stream0"), ndevs = 3;
    run_for(1.6);
    ua_outn_channels(4, NULL, 0, &first);
    CHECK(ua_out_missing() == 0x30 && app_och == 8 && first == 7 && o2[2].card == 4 && ua_outn(3) == 1 && ua_outn(4) == 2,
          "one between pulled out: only 5-6 not there (%x, %d ch, the last from %d on card %d)", ua_out_missing(), app_och, first, o2[2].card);
    worst = apart(4, 3.9, 4.6, &pairs);
    CHECK(pairs >= 2 && worst < 96, "the last never moved (%d hits, %.0f frames)", pairs, worst);
    CHECK(o2[0].card == 2, "nor the second (card %d)", o2[0].card);
    *gone1 = 0, card(3, "SP1FX_2", "1209:0001", 2), ndevs = 4;
    run_for(1.8);
    CHECK(!ua_out_missing() && o2[1].card == 3 && ua_outn(3) == 2, "put back: all there (%x)", ua_out_missing());
    CHECK(!strcmp(pick(0), devs[0]), "AUTO has one more than the others want: %s", pick(0));
    /* kept, and read back; one turned off leaves its outputs to the ones after it */
    out_halt();
    ua_stop();
    memset(o2_key, 0, sizeof o2_key), load();
    CHECK(*o2_key[0] && *o2_key[1] && *o2_key[2], "all three kept");
    ua_start(&c);
    out_go();
    run_for(0.3);
    CHECK(o2[0].card == 2 && o2[1].card == 3 && o2[2].card == 4 && app_och == 8, "and opened at the start (%d ch)", app_och);
    ua_cycle_outn(3, 1);
    ua_outn_channels(4, NULL, 0, &first);
    CHECK(ua_outn(3) == 0 && first == 5, "OUTPUT 3 off: OUTPUT 4 is 5-6 (%d, from %d)", ua_outn(3), first);
    out_halt();
    ua_stop();

    /* four inputs of the same kind, each on a clock of its own (100, 150 and 200 ppm off): the app has eight channels */
    volatile int *ppm = dlsym(O2A.lib, "fake_in_ppm");
    both = 1, *ppm = 50, *small = 1 << 4, nins = 4;
    for (int i = 1; i <= 4; i++) card(i, "SP1FX", "1209:0001", 2);
    remove("build/out2.txt"), memset(o2_key, 0, sizeof o2_key), memset(i2_key, 0, sizeof i2_key);
    c.no_input = 0;
    ua_start(&c);
    out_go();
    ua_status(&s);
    CHECK(in_card == 1 && s.in_ch == 2 && ua_inn(2) == 0 && ua_inn(3) == -1, "the app's own input, one row (card %d, %d ch, %d, %d)", in_card, s.in_ch, ua_inn(2), ua_inn(3));
    ua_cycle_inn(2, 1), ua_cycle_inn(3, 1), ua_cycle_inn(4, 1);
    run_for(1.6);
    ua_status(&s);
    ch = ua_inn_channels(4, nm, sizeof nm, &first);
    CHECK(app_ich == 8 && app_have && s.in_ch == 8 && ch == 2 && first == 7 && ua_inn(4) == 2, "eight inputs (%d, %d; the last %d from %d)", app_ich, s.in_ch, ch, first);
    CHECK(atomic_load(&i2[2].s16) && !atomic_load(&i2[0].s16), "the last in 16 bits");
    atomic_store(&listen, 1);
    run_for(2.0);
    atomic_store(&listen, 0);
    for (int k = 0; k < 8; k++) {
        const double rms = sqrt(in_sum[k] / (double)(in_n[k] ? in_n[k] : 1)), want = k < 2 ? 0.05 : 0.1 * (k / 2 + 1) / sqrt(2);
        /* (a sine's own largest step: a skip or a gap would be more) */
        const double step = k < 2 ? 0.001 : 0.1 * (k / 2 + 1) * 6.2832 * 440 / 48000 * 1.05;
        CHECK(fabs(rms - want) < 0.01 && in_step[k] <= step, "input %d is its own interface's, unbroken (rms %.3f, want %.3f; step %.4f, at most %.4f)", k + 1, rms, want, in_step[k], step);
    }
    ua_cycle_pair(1, -1);
    ua_status(&s);
    CHECK(s.in_pair == 3, "IN CH reaches the last pair (%d)", s.in_pair);
    /* one between pulled out: silence in its place */
    *gone1 = 1 << 3;
    run_for(0.3);
    memset(in_sum, 0, sizeof in_sum), memset(in_n, 0, sizeof in_n), atomic_store(&listen, 1);
    run_for(0.3);
    atomic_store(&listen, 0);
    CHECK(app_ich == 8 && in_sum[4] == 0 && in_sum[6] > 0 && ua_inn(3) == 1 && ua_inn(4) == 2, "3-4 on: 5-6 silent, 7-8 as it was (%d ch)", app_ich);
    *gone1 = 0;
    run_for(1.0);
    CHECK(ua_inn(3) == 2, "put back");
    out_halt();
    ua_stop();
    memset(i2_key, 0, sizeof i2_key), load();
    CHECK(*i2_key[0] && *i2_key[1] && *i2_key[2] && i2[0].card == -1, "all three kept");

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
