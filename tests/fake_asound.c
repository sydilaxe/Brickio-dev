/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A stand-in for libasound.so.2, for test_dxride: one interface with a clock (the PC's), a ring each way, and what
 * the kernel's ALSA core does with them: the pointers run with the clock, a stream past its stop threshold is
 * stopped with the one it's linked to (-EPIPE until it's prepared), silence filled in behind what's played. It
 * takes 50 ms to start its streams, about what a restart costs on a bluebox; the output's samples, as heard, go to fake_heard. Only
 * what duplex.c and the Probe's tools (pr_tools.c) call. FAKE_WIRES in the environment patches outputs into inputs, 480
 * frames later ("1>2*0.5 2>1*-1": output, input, gain; test_tools), and FAKE_SLIP=<s> loses the inputs a frame there, once.
 * fake_slip_ms holds the input up, for test_dxlog. */
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RATE 48000
#define BOUNDARY (1ul << 40)
#define HEARD (RATE * 6)

typedef struct Pcm {
    int card; /* plughw: its number; -1 another */
    int cap, open, running, xrun, autostart; /* autostart: an output that starts once it's full (set_params) */
    int ch, bytes, fmt;
    unsigned long period, buffer, stop, silence;
    long appl, hw;    /* frames since prepare */
    long clock;       /* what's been heard (hw, and less with fake_queue) */
    double t0;
    struct Pcm *link;
    unsigned char *ring;
} Pcm;
typedef struct { int fmt, ch; unsigned long period, buffer; } Hw;
typedef struct { unsigned long stop, silence; } Sw;

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
#define CARDS 8
static Pcm pcm[2 + 2 * CARDS]; /* the output, the input; those opened as plughw:<card> (uaout2.h, uain2.h), one a card each way */
int fake_starts;                 /* how many times the output was started */
float fake_heard[HEARD];         /* the first channel, from the first start, gaps as silence */
long fake_heard_n;
static double heard_t0;
double fake_heard_at(void) { return heard_t0; } /* the moment fake_heard[0] is heard (CLOCK_MONOTONIC, s) */
volatile int fake_gone;         /* unplugged: nothing opens, and what is open says so */
volatile int fake_gone_card;    /* the same for the cards of these bits (plughw) */
volatile int fake_in_ppm;       /* the plughw inputs' clocks faster by card number times that */
volatile int fake_small;        /* the cards of these bits have no room on the bus but for 16 bits (-ENOSPC) */
float fake_heard_card[CARDS][HEARD * 4]; /* as fake_heard, for each plughw card */
volatile int fake_ppm, fake_take; /* the output's clock faster by that, and frames it takes at once */
volatile int fake_queue;        /* the newer driver's low-latency playback: up to that many frames taken from the buffer ahead of their time */
volatile int fake_burst;        /* both ways move that many frames at once, as USB transfers do: the input's when they are all in, the output's ahead */
volatile int fake_pad;          /* a delay that says that much more than is there */
static long took;
volatile int fake_slip_ms;      /* set: the input stops for that long, once, then goes on */

/* the patch: what the output was given, by frame, for the input to have */
#define LINE 65536
#define LCH 32
static float *line;
static struct { int out, in; float gain; } wire[64];
static int nwire = -1;
static long slip_at = -1;
static void wires(void)
{
    if (nwire >= 0) return;
    nwire = 0;
    const char *w = getenv("FAKE_WIRES"), *sl = getenv("FAKE_SLIP");
    if (sl) slip_at = (long)(atof(sl) * RATE);
    for (int k; w && nwire < 64 && sscanf(w, " %d>%d*%f%n", &wire[nwire].out, &wire[nwire].in, &wire[nwire].gain, &k) == 3; w += k) nwire++;
    if (nwire) line = calloc(LINE * LCH, sizeof *line);
}
static float sample(const unsigned char *b, int fmt) { int v; float f; short h; if (fmt == 2) { memcpy(&h, b, 2); return (float)h / 32768.f; } memcpy(&v, b, 4), memcpy(&f, b, 4); return fmt == 14 ? f : (float)v / 2147483648.f; }
static void put(unsigned char *b, int fmt, float f)
{
    int v = f >= 1 ? 2147483647 : f <= -1 ? -2147483647 - 1 : (int)(f * 2147483648.f);
    short h = (short)(v >> 16);
    if (fmt == 2) memcpy(b, &h, 2);
    else if (fmt == 14) memcpy(b, &f, 4);
    else memcpy(b, &v, 4);
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
#define START_S 0.05

static int bytes_of(int fmt) { return fmt == 2 ? 2 : fmt == 32 ? 3 : 4; }
static void stop_one(Pcm *p) { if (p && p->running) p->running = 0, p->xrun = 1; }

/* the pointers as they are now; what's been played, heard, then made silence */
static void run_one(Pcm *p)
{
    if (!p->running) return;
    if (p->cap && fake_slip_ms) p->t0 += fake_slip_ms / 1000.0, fake_slip_ms = 0;
    double el = now() - p->t0;
    if (!p->cap && el > 0 && fake_take) took += fake_take, fake_take = 0;
    long hw = el <= 0 ? 0 : (long)(el * RATE * (p->cap ? p->card >= 0 ? 1 + p->card * fake_in_ppm / 1e6 : 1 : 1 + fake_ppm / 1e6)) + (p->cap ? 0 : took);
    if (fake_burst && el > 0) hw = p->cap ? hw / fake_burst * fake_burst : (hw / fake_burst + 1) * fake_burst;
    p->clock = hw;
    if (!p->cap && fake_queue) { const long a = p->appl < hw + fake_queue ? p->appl : hw + fake_queue; hw = a > hw ? a : hw; }
    if (p->cap) p->hw = hw > p->hw ? hw : p->hw;
    else {
        for (; p->hw < hw; p->hw++) {
            unsigned char *f = p->ring + (size_t)(p->hw % (long)p->buffer) * (size_t)(p->ch * p->bytes);
            long at = (long)((p->t0 - heard_t0) * RATE + 0.5) + p->hw;
            if (at >= 0 && at < HEARD) { fake_heard[at] = sample(f, p->fmt); if (at >= fake_heard_n) fake_heard_n = at + 1; }
            if (p->card >= 0 && at >= 0 && at < HEARD * 4) fake_heard_card[p->card][at] = sample(f, p->fmt);
            if (p->silence >= BOUNDARY) memset(f, 0, (size_t)(p->ch * p->bytes));
            if ((unsigned long)(p->hw + 1 - p->appl) + p->buffer >= p->stop && p->hw + 1 - p->appl + (long)p->buffer >= 0) { p->hw++; break; }
        }
    }
    long avail = p->cap ? p->hw - p->appl : p->hw + (long)p->buffer - p->appl;
    if (avail >= 0 && (unsigned long)avail >= p->stop) stop_one(p), stop_one(p->link);
}
static int upd(Pcm *p) { run_one(p); if (p->link) run_one(p->link); return p->xrun ? -EPIPE : 0; }
static long avail_of(Pcm *p) { return p->cap ? p->hw - p->appl : p->hw + (long)p->buffer - p->appl; }

int snd_pcm_open(Pcm **o, const char *name, int stream, int mode)
{
    (void)mode;
    int card = -1;
    if (sscanf(name, "plughw:%d", &card) != 1 || card < 0 || card >= CARDS) card = -1;
    if (fake_gone || (card >= 0 && (fake_gone_card >> card & 1))) return -ENODEV;
    Pcm *p = &pcm[card >= 0 ? 2 + stream * CARDS + card : stream];
    if (card >= 0 && p->open) return -EBUSY;
    memset(p, 0, sizeof *p), p->card = card, p->cap = stream, p->open = 1, *o = p;
    return 0;
}
int snd_pcm_close(Pcm *p) { free(p->ring), p->ring = NULL, p->open = 0; return 0; }
int snd_pcm_hw_params_malloc(Hw **h) { return (*h = calloc(1, sizeof **h)) ? 0 : -ENOMEM; }
void snd_pcm_hw_params_free(Hw *h) { free(h); }
int snd_pcm_hw_params_any(Pcm *p, Hw *h) { (void)p, (void)h; return 1; }
int snd_pcm_hw_params_set_access(Pcm *p, Hw *h, int a) { (void)p, (void)h, (void)a; return 0; }
int snd_pcm_hw_params_set_format(Pcm *p, Hw *h, int f) { (void)p; if (f != 10) return -EINVAL; h->fmt = f; return 0; }
int snd_pcm_hw_params_set_channels(Pcm *p, Hw *h, unsigned c) { (void)p, h->ch = (int)c; return 0; }
int snd_pcm_hw_params_set_rate_resample(Pcm *p, Hw *h, unsigned r) { (void)p, (void)h, (void)r; return 0; }
int snd_pcm_hw_params_set_rate_near(Pcm *p, Hw *h, unsigned *r, int *d) { (void)p, (void)h, (void)d, *r = RATE; return 0; }
int snd_pcm_hw_params_set_period_size_near(Pcm *p, Hw *h, unsigned long *n, int *d) { (void)p, (void)d, h->period = *n; return 0; }
int snd_pcm_hw_params_set_buffer_size_near(Pcm *p, Hw *h, unsigned long *n) { (void)p, h->buffer = *n; return 0; }
int snd_pcm_hw_params_set_periods_near(Pcm *p, Hw *h, unsigned *n, int *d) { (void)p, (void)d, h->buffer = h->period * *n; return 0; }
int snd_pcm_hw_params(Pcm *p, Hw *h)
{
    wires();
    p->fmt = h->fmt, p->ch = h->ch, p->bytes = bytes_of(h->fmt), p->period = h->period, p->buffer = p->stop = h->buffer, p->silence = 0;
    free(p->ring);
    return (p->ring = calloc(p->buffer, (size_t)(p->ch * p->bytes))) ? 0 : -ENOMEM;
}
int snd_pcm_hw_params_get_period_size(const Hw *h, unsigned long *n, int *d) { (void)d, *n = h->period; return 0; }
int snd_pcm_hw_params_get_buffer_size(const Hw *h, unsigned long *n) { *n = h->buffer; return 0; }
int snd_pcm_sw_params_malloc(Sw **s) { return (*s = calloc(1, sizeof **s)) ? 0 : -ENOMEM; }
void snd_pcm_sw_params_free(Sw *s) { free(s); }
int snd_pcm_sw_params_current(Pcm *p, Sw *s) { s->stop = p->buffer, s->silence = 0; return 0; }
int snd_pcm_sw_params_set_start_threshold(Pcm *p, Sw *s, unsigned long n) { (void)p, (void)s, (void)n; return 0; }
int snd_pcm_sw_params_set_avail_min(Pcm *p, Sw *s, unsigned long n) { (void)p, (void)s, (void)n; return 0; }
int snd_pcm_sw_params_get_boundary(const Sw *s, unsigned long *n) { (void)s, *n = BOUNDARY; return 0; }
int snd_pcm_sw_params_set_stop_threshold(Pcm *p, Sw *s, unsigned long n) { (void)p, s->stop = n; return 0; }
int snd_pcm_sw_params_set_silence_threshold(Pcm *p, Sw *s, unsigned long n) { (void)p, (void)s, (void)n; return 0; }
int snd_pcm_sw_params_set_silence_size(Pcm *p, Sw *s, unsigned long n) { (void)p, s->silence = n; return 0; }
int snd_pcm_sw_params(Pcm *p, Sw *s) { p->stop = s->stop, p->silence = s->silence; return 0; }

static void prep(Pcm *p) { p->appl = p->hw = p->clock = 0, p->running = p->xrun = 0; memset(p->ring, 0, p->buffer * (size_t)(p->ch * p->bytes)); }
int snd_pcm_prepare(Pcm *p) { pthread_mutex_lock(&m); prep(p); pthread_mutex_unlock(&m); return 0; }
static void go(Pcm *p)
{
    p->running = 1, p->t0 = now() + START_S;
    if (!p->cap) took = 0;
    if (!p->cap && !fake_starts++) heard_t0 = p->t0;
}
int snd_pcm_start(Pcm *p) { pthread_mutex_lock(&m); go(p); if (p->link) go(p->link); pthread_mutex_unlock(&m); return 0; }
int snd_pcm_drop(Pcm *p) { pthread_mutex_lock(&m); p->running = 0; if (p->link) p->link->running = 0; pthread_mutex_unlock(&m); return 0; }
int snd_pcm_link(Pcm *a, Pcm *b) { a->link = b, b->link = a; return 0; }
int snd_pcm_unlink(Pcm *a) { if (a->link) a->link->link = NULL; a->link = NULL; return 0; }
long snd_pcm_avail(Pcm *p)
{
    pthread_mutex_lock(&m);
    long r = upd(p);
    if (!r) r = avail_of(p);
    pthread_mutex_unlock(&m);
    return r;
}
int snd_pcm_delay(Pcm *p, long *d)
{
    pthread_mutex_lock(&m);
    int r = upd(p);
    *d = p->cap ? p->hw - p->appl : p->appl - p->clock + fake_pad;
    pthread_mutex_unlock(&m);
    return r;
}
int snd_pcm_wait(Pcm *p, int ms)
{
    const double until = now() + ms / 1000.0;
    for (;;) {
        long a = snd_pcm_avail(p);
        if (a < 0) return (int)a;
        if (a >= (long)p->period) return 1;
        if (now() >= until) return 0;
        struct timespec t = {0, 100000};
        nanosleep(&t, NULL);
    }
}
static long move(Pcm *p, unsigned char *out, const unsigned char *in, unsigned long n)
{
    pthread_mutex_lock(&m);
    long r = fake_gone || (p->card >= 0 && (fake_gone_card >> p->card & 1)) ? -ENODEV : p->xrun ? -EPIPE : upd(p), a = avail_of(p);
    if (!r && a <= 0) r = -EAGAIN;
    if (!r) {
        r = a < (long)n ? a : (long)n;
        const size_t fb = (size_t)(p->ch * p->bytes);
        for (long i = 0; i < r; i++, p->appl++) {
            unsigned char *f = p->ring + (size_t)(p->appl % (long)p->buffer) * fb;
            if (in) {
                memcpy(f, in + (size_t)i * fb, fb);
                for (int c = 0; line && c < p->ch && c < LCH; c++) line[p->appl % LINE * LCH + c] = sample(f + c * p->bytes, p->fmt);
            } else {
                memset(out + (size_t)i * fb, 0, fb);
                for (int c = 0; p->card >= 0 && c < p->ch; c++) /* a card's input: 440 Hz, a tenth of full scale a card, the second side upside down */
                    put(out + (size_t)i * fb + (size_t)(c * p->bytes), p->fmt, (c & 1 ? -0.1f : 0.1f) * (float)p->card * sinf(6.2831853f * 440.f * (float)(p->appl % (RATE)) / RATE));
                const long at = p->appl - 480 + (slip_at >= 0 && p->appl > slip_at);
                for (int w = 0; line && at >= 0 && w < nwire; w++)
                    if (wire[w].in <= p->ch) {
                        unsigned char *o = out + (size_t)i * fb + (size_t)((wire[w].in - 1) * p->bytes);
                        put(o, p->fmt, sample(o, p->fmt) + wire[w].gain * line[at % LINE * LCH + wire[w].out - 1]);
                    }
            }
        }
    }
    if (p->autostart && !p->running && !p->xrun && p->appl >= (long)(p->buffer / p->period * p->period)) go(p);
    pthread_mutex_unlock(&m);
    return r;
}
long snd_pcm_readi(Pcm *p, void *b, unsigned long n) { return move(p, b, NULL, n); }
long snd_pcm_writei(Pcm *p, const void *b, unsigned long n) { return move(p, NULL, b, n); }
long snd_pcm_forward(Pcm *p, unsigned long n)
{
    pthread_mutex_lock(&m);
    long r = upd(p), a = avail_of(p);
    if (!r) r = a < (long)n ? a : (long)n, p->appl += r;
    pthread_mutex_unlock(&m);
    return r;
}
const char *snd_strerror(int e) { return strerror(-e); }
/* what the tools' one-way thread calls */
int snd_pcm_set_params(Pcm *p, int fmt, int access, unsigned ch, unsigned rate, int resample, unsigned us)
{
    (void)access, (void)resample;
    if (p->card >= 0 && (fake_small >> p->card & 1) && fmt != 2) return -ENOSPC;
    Hw h = {.fmt = fmt, .ch = (int)ch, .buffer = (unsigned long)((double)rate * us / 1e6)};
    h.period = h.buffer >= 1024 ? 256 : h.buffer / 4;
    snd_pcm_hw_params(p, &h);
    p->autostart = !p->cap;
    pthread_mutex_lock(&m), prep(p);
    if (p->cap) go(p);
    pthread_mutex_unlock(&m);
    return 0;
}
int snd_pcm_recover(Pcm *p, int e, int quiet)
{
    (void)e, (void)quiet;
    pthread_mutex_lock(&m), prep(p);
    if (!p->autostart) go(p);
    pthread_mutex_unlock(&m);
    return 0;
}
