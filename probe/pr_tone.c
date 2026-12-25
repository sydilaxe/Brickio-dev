/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pr_tone.h"

#define TAU 6.283185307179586

double pt_db(double v) { return v > 1e-7 ? 20 * log10(v) : -140; }

/* ---------------------------------------------------------------- the channel's number, in beeps */
#define ID_LOW 0.35
#define ID_HIGH 0.12
#define ID_GAP 0.14
#define ID_END 0.8

double pt_id_secs(int n) { return n / 10 * (ID_LOW + ID_GAP) + n % 10 * (ID_HIGH + ID_GAP) + ID_END; }

static double beep(double t, double len, double hz)
{
    const double f = 0.008, e = t < f ? t / f : len - t < f ? (len - t) / f : 1;
    return e * sin(TAU * hz * t);
}

double pt_id_at(int n, double t)
{
    const int tens = n / 10, ones = n % 10;
    const double lo = ID_LOW + ID_GAP, hi = ID_HIGH + ID_GAP;
    if (t < 0) return 0;
    if (t < tens * lo) { t = fmod(t, lo); return t < ID_LOW ? beep(t, ID_LOW, 500) : 0; }
    t -= tens * lo;
    if (t < ones * hi) { t = fmod(t, hi); return t < ID_HIGH ? beep(t, ID_HIGH, 1000) : 0; }
    return 0;
}

/* ---------------------------------------------------------------- the generator */
void pt_gen_init(PtGen *g, int rate, int ch)
{
    memset(g, 0, sizeof *g);
    g->rate = rate, g->ch = ch, g->rnd = 0x12345678u;
}

static double white(PtGen *g)
{
    g->rnd ^= g->rnd << 13, g->rnd ^= g->rnd >> 17, g->rnd ^= g->rnd << 5;
    return (double)(int32_t)g->rnd / 2147483648.0;
}

/* pink (Paul Kellet's filter), as loud as a sine of peak 1 (0.707 rms) */
static double pink(PtGen *g)
{
    const double w = white(g);
    double *b = g->pk;
    b[0] = 0.99886 * b[0] + w * 0.0555179, b[1] = 0.99332 * b[1] + w * 0.0750759, b[2] = 0.96900 * b[2] + w * 0.1538520;
    b[3] = 0.86650 * b[3] + w * 0.3104856, b[4] = 0.55000 * b[4] + w * 0.5329522, b[5] = -0.7616 * b[5] - w * 0.0168980;
    const double v = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362;
    b[6] = w * 0.115926;
    return v * 0.40;
}

#define SWEEP_S 10.0
#define WALK_S 2.0

int pt_gen_block(PtGen *g, const PtCtl *c, float *out, int frames)
{
    const float up = 1.f / (0.010f * (float)g->rate);
    PtCtl want = *c;
    if (want.where > g->ch) want.where = g->ch;
    if (want.sig == PT_SIG_ID && want.where == PT_ALL) want.where = PT_WALK; /* (every number at once says nothing) */
    const int lv = want.level < PT_LEVEL_MIN ? PT_LEVEL_MIN : want.level > PT_LEVEL_MAX ? PT_LEVEL_MAX : want.level;
    const float amp = powf(10.f, (float)lv / 20.f);
    const double top = g->rate * 0.45 < 20000 ? g->rate * 0.45 : 20000;
    memset(out, 0, sizeof(float) * (size_t)frames * (size_t)g->ch);
    for (int i = 0; i < frames; i++, out += g->ch) {
        const int id = g->now.sig == PT_SIG_ID, n = g->now.where > 0 ? g->now.where : g->walk + 1;
        const double t = (double)g->pos / g->rate;
        const int over = (id || g->now.where == PT_WALK) && t >= (id ? pt_id_secs(n) : WALK_S);
        const int same = want.on == g->now.on && want.sig == g->now.sig && want.where == g->now.where && want.hz == g->now.hz;
        if (!same || over || !g->now.on) {
            g->env -= up;
            if (g->env <= 0) { /* silent: the change, or the next output */
                g->env = 0;
                if (!same) {
                    if (want.where != g->now.where || !g->now.on) g->walk = 0;
                    g->now = want;
                } else if (over && g->now.where == PT_WALK) g->walk = (g->walk + 1) % g->ch;
                g->pos = 0, g->ph = 0, g->amp = amp;
            }
            if (g->env <= 0) continue;
        } else {
            g->env += up;
            if (g->env > 1) g->env = 1;
        }
        if (same) g->amp += (amp - g->amp) * up; /* (not while it fades out: what comes next may be louder) */
        double v;
        switch (g->now.sig) {
        case PT_SIG_SINE:
            v = sin(TAU * g->ph), g->ph += g->now.hz / (double)g->rate, g->ph -= floor(g->ph);
            break;
        case PT_SIG_PINK: v = pink(g); break;
        case PT_SIG_SWEEP: {
            const double at = fmod(t, SWEEP_S) / SWEEP_S, f = 20 * pow(top / 20, at);
            v = sin(TAU * g->ph), g->ph += f / g->rate, g->ph -= floor(g->ph);
            if (at < 0.002) v *= at / 0.002; /* (its two ends) */
            if (at > 0.998) v *= (1 - at) / 0.002;
            break;
        }
        default: v = pt_id_at(n, t);
        }
        v *= g->amp * g->env;
        const float s = v > 1 ? 1.f : v < -1 ? -1.f : (float)v;
        if (g->now.where == PT_ALL) for (int k = 0; k < g->ch; k++) out[k] = s;
        else out[n - 1] = s;
        g->pos++;
    }
    if (!g->now.on || g->env <= 0) return -2;
    return g->now.where == PT_ALL ? PT_ALL : g->now.where > 0 ? g->now.where : g->walk + 1;
}

/* ---------------------------------------------------------------- the meters */
void pt_meter_init(PtMeter *m, int ch)
{
    memset(m, 0, sizeof *m);
    m->ch = ch > PT_MAXCH ? PT_MAXCH : ch;
}

int pt_meter_block(PtMeter *m, const float *in, int frames, int want, PtLevel *l)
{
    for (int c = 0; c < m->ch; c++) {
        float pk = m->pk[c];
        double sq = 0, sum = 0;
        unsigned clips = 0;
        for (int i = 0; i < frames; i++) {
            const float v = in[i * m->ch + c], a = fabsf(v);
            if (a > pk) pk = a;
            clips += a >= 0.99996f; /* (16-bit's highest is 0.99997) */
            sq += (double)v * v, sum += v;
        }
        m->pk[c] = pk, m->sq[c] += sq, m->sum[c] += sum;
        l[c].clips += clips;
    }
    m->n += frames;
    if (m->n < want) return 0;
    for (int c = 0; c < m->ch; c++) {
        l[c].peak = m->pk[c], l[c].rms = (float)sqrt(m->sq[c] / m->n), l[c].dc = (float)(m->sum[c] / m->n);
        if (m->pk[c] > l[c].hold) l[c].hold = m->pk[c];
        m->pk[c] = 0, m->sq[c] = m->sum[c] = 0;
    }
    m->n = 0;
    return 1;
}

/* ---------------------------------------------------------------- the patch check
 * An output's turn, in ms: the chirp 0-10, looked for up to 250 later; the tone 280-880; the tone looked at in
 * 540-840, where it's there whatever the round trip up to 250; quiet to 1200, so nothing runs into the next */
#define CHIRP_S 0.010
#define LAG_S 0.250
#define TONE_A 0.280
#define TONE_B 0.880
#define LOOK_S 0.540
#define LOOK_N 0.300
#define SLOT_S 1.200

int pt_slot_frames(int rate) { return (int)(SLOT_S * rate); }

static double chirp(double t)
{
    if (t < 0 || t >= CHIRP_S) return 0;
    return (0.5 - 0.5 * cos(TAU * t / CHIRP_S)) * sin(TAU * (400 * t + (8000 - 400) * t * t / (2 * CHIRP_S)));
}

float pt_slot_at(int rate, int64_t pos, float amp)
{
    const double t = (double)pos / rate;
    if (t < CHIRP_S) return amp * (float)chirp(t);
    if (t < TONE_A || t >= TONE_B) return 0;
    const double f = 0.005, a = t - TONE_A, b = TONE_B - t, e = a < f ? a / f : b < f ? b / f : 1;
    return amp * (float)(e * sin(TAU * 1000 * a));
}

/* channel c at 1 kHz over the tone's stretch (300 whole cycles): its peak level; *rest: what else is there, rms */
static double tone_of(const float *rec, int ch, int c, int rate, double *rest, float *peak)
{
    const int a = (int)(LOOK_S * rate), n = (int)(LOOK_N * rate + 0.5);
    double si = 0, co = 0, sum = 0, sq = 0;
    float pk = 0;
    for (int i = 0; i < n; i++) {
        const double v = rec[(size_t)(a + i) * (size_t)ch + (size_t)c], w = TAU * 1000 * i / rate;
        si += v * sin(w), co += v * cos(w), sum += v, sq += v * v;
        if (fabs(v) > pk) pk = (float)fabs(v);
    }
    const double amp = 2 * sqrt(si * si + co * co) / n, dc = sum / n, r = sq / n - dc * dc - amp * amp / 2;
    if (rest) *rest = r > 0 ? sqrt(r) : 0;
    if (peak) *peak = pk;
    return amp;
}

void pt_patch_quiet(const float *rec, int ch, int rate, float *tone, float *rms)
{
    for (int c = 0; c < ch; c++) {
        double rest;
        const double a = tone_of(rec, ch, c, rate, &rest, NULL);
        tone[c] = (float)a, rms[c] = (float)sqrt(rest * rest + a * a / 2);
    }
}

/* where the chirp is in channel c: the lag, frames, and which way up; -1 not clear */
static int chirp_at(const float *rec, int ch, int c, int rate, int *pol)
{
    enum { MAXN = 1921 }; /* (10 ms at 192 kHz) */
    static float ref[MAXN];
    int n = (int)(CHIRP_S * rate), lags = (int)(LAG_S * rate), best = -1;
    if (n > MAXN) n = MAXN;
    double er = 0, bv = 0, e = 0;
    for (int i = 0; i < n; i++) ref[i] = (float)chirp((double)i / rate), er += (double)ref[i] * ref[i];
    for (int i = 0; i < n; i++) { const double v = rec[(size_t)i * (size_t)ch + (size_t)c]; e += v * v; }
    double be = 0;
    for (int lag = 0; lag < lags; lag++) {
        float s = 0;
        const float *p = rec + (size_t)lag * (size_t)ch + (size_t)c;
        for (int i = 0; i < n; i++) s += ref[i] * p[(size_t)i * (size_t)ch];
        if (fabs(s) > fabs(bv)) bv = s, best = lag, be = e;
        const double o = p[0], w = p[(size_t)n * (size_t)ch];
        e += w * w - o * o;
    }
    *pol = 0;
    if (best < 0 || be <= 0 || fabs(bv) < 0.6 * sqrt(be * er)) return -1; /* (it doesn't look like the chirp) */
    *pol = bv > 0 ? 1 : -1;
    return best;
}

int pt_patch_look(const float *rec, int ch, int rate, float amp, const float *quiet_tone, PtLink *l)
{
    int n = 0;
    for (int c = 0; c < ch; c++) {
        double rest;
        float pk;
        const double a = tone_of(rec, ch, c, rate, &rest, &pk);
        PtLink *k = l + c;
        memset(k, 0, sizeof *k);
        k->gain = (float)(pt_db(a) - pt_db(amp)), k->ms = -1;
        k->nd = (float)(pt_db(rest) - pt_db(a / sqrt(2)));
        k->clip = pk >= 0.99996f;
        /* 50 dB down is crosstalk, not a cable; and more than the input has at 1 kHz by itself */
        if (k->gain < -50 || a < 4 * (double)quiet_tone[c] || a < 1e-5) continue;
        k->on = 1, n++;
        const int lag = chirp_at(rec, ch, c, rate, &k->pol);
        if (lag >= 0) k->ms = (float)(lag * 1000.0 / rate);
    }
    return n;
}

/* ---------------------------------------------------------------- the clock check */
void pt_watch_init(PtWatch *w, int rate, int ch, float amp)
{
    memset(w, 0, sizeof *w);
    w->rate = rate, w->ch = ch > PT_MAXCH ? PT_MAXCH : ch, w->amp = amp, w->block = rate / 10;
    w->w = TAU * 1000 / rate, w->k = 2 * cos(w->w);
}

/* the tone at frame p: the angle kept small, so an hour in it's as clean as at the start */
static double angle(const PtWatch *w, int64_t p) { return w->w * (double)(p % w->rate); }

void pt_watch_out(PtWatch *w, float *out, int ch_out, int frames)
{
    for (int i = 0; i < frames; i++, out += ch_out) {
        const int64_t p = w->pos + i;
        const double up = (double)p / (0.02 * w->rate);
        const float v = w->amp * (float)((up < 1 ? up : 1) * sin(angle(w, p)));
        for (int c = 0; c < ch_out; c++) out[c] = v;
    }
    if (!w->ch) w->pos += frames; /* (no input: pt_watch_in won't) */
}

void pt_watch_skip(PtWatch *w) { w->quiet = 5; }

static double wrap(double a) { return a - TAU * floor(a / TAU + 0.5); }

/* channel c's tenth of a second is over */
static int watch_block(PtWatch *w, PtWatchCh *c, int ch, PtFault *f)
{
    const double amp = 2 * sqrt(c->si * c->si + c->co * c->co) / w->block, ph = atan2(c->co, c->si);
    const double step = wrap(ph - c->ph), was = c->amp;
    int n = 0;
    c->si = c->co = 0, c->ph = ph, c->amp = amp;
    const int spike = c->spike;
    c->spike = 0;
    if (amp < w->amp * 0.00316 || amp < 1e-5) { /* 50 dB down: not here */
        if (c->state && !w->quiet) *f = (PtFault){ch, 'l', 0}, n = 1;
        c->state = 0, c->warm = 0, c->rr = 0;
        return n;
    }
    if (!c->state) { c->state = 1, c->warm = 10, c->hush = 0, c->dph = 0; return 0; }
    if (w->quiet) { c->hush = 2; return 0; }
    if (c->warm > 0) { /* the first second: how it usually goes */
        if (c->warm == 5) c->dph = step;
        else if (c->warm < 5) c->dph += (step - c->dph) / 3;
        c->warm--;
        return 0;
    }
    const double off = wrap(step - c->dph);
    if (c->hush > 0) {
        c->slip0 += off;
        if (--c->hush == 0) { /* it's over: how far did the tone jump, all told */
            const double fr = c->slip0 / w->w;
            if (fabs(fr) > 0.6) c->slips++, *f = (PtFault){ch, 's', (float)fr}, n = 1;
            else c->clicks++, *f = (PtFault){ch, 'c', 0}, n = 1;
        }
        return n;
    }
    if (spike || fabs(off) > 0.25 * w->w || amp < was * 0.7) { c->slip0 = off, c->hush = 2; return 0; }
    c->dph += off * 0.02;
    c->pp_sum += step, c->pp_n++;
    c->ppm = c->pp_sum / c->pp_n / (TAU * 100) * 1e6;
    return 0;
}

int pt_watch_in(PtWatch *w, const float *in, int frames, PtFault *f, int max)
{
    int nf = 0;
    for (int i = 0; i < frames; i++, in += w->ch) {
        const double a = angle(w, w->pos), s = sin(a), co = cos(a);
        for (int k = 0; k < w->ch; k++) {
            PtWatchCh *c = w->c + k;
            const double x = in[k], r = x - w->k * c->x1 + c->x2, rq = r * r;
            c->x2 = c->x1, c->x1 = x;
            c->si += x * s, c->co += x * co;
            if (!c->state) { c->rr = 0; continue; }
            if (c->warm > 0) { /* (its size learnt, the start left out) */
                if (c->warm <= 8) c->rr += (rq - c->rr) * 0.001;
                continue;
            }
            const double lim = 144 * c->rr + 1e-12;
            if (rq > lim) c->spike = 1;
            else c->rr += (rq - c->rr) * 0.0001;
        }
        w->pos++;
        if (++w->n < w->block) continue;
        w->n = 0;
        for (int k = 0; k < w->ch; k++) {
            PtFault one;
            if (watch_block(w, w->c + k, k, &one) && nf < max) f[nf++] = one;
        }
        if (w->quiet > 0) w->quiet--;
    }
    return nf;
}

void pt_rate_add(PtRate *r, double t, double frames)
{
    if (r->n == 0) r->t0 = t, r->f0 = frames;
    t -= r->t0, frames -= r->f0;
    r->n++;
    const double dt = t - r->mt;
    r->mt += dt / r->n, r->mf += (frames - r->mf) / r->n;
    r->ctt += dt * (t - r->mt), r->ctf += dt * (frames - r->mf);
}

double pt_rate_hz(const PtRate *r, double min_s)
{
    return r->n > 20 && r->mt * 2 >= min_s && r->ctt > 0 ? r->ctf / r->ctt : 0;
}

/* ---------------------------------------------------------------- WAV */
static void le(uint8_t *p, uint32_t v, int n) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> 8 * i); }

void pt_wav_head(uint8_t *h, int ch, int rate, uint32_t bytes)
{
    static const uint8_t PCM[16] = {1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
    memcpy(h, "RIFF", 4), le(h + 4, bytes + (bytes & 1) + PT_WAV_HEAD - 8, 4), memcpy(h + 8, "WAVEfmt ", 8), le(h + 16, 40, 4);
    le(h + 20, 0xFFFE, 2), le(h + 22, (uint32_t)ch, 2), le(h + 24, (uint32_t)rate, 4), le(h + 28, (uint32_t)(rate * ch * 3), 4);
    le(h + 32, (uint32_t)(ch * 3), 2), le(h + 34, 24, 2), le(h + 36, 22, 2), le(h + 38, 24, 2);
    le(h + 40, ch == 1 ? 4 : ch == 2 ? 3 : 0, 4); /* (which speakers: said for mono and stereo only) */
    memcpy(h + 44, PCM, 16), memcpy(h + 60, "data", 4), le(h + 64, bytes, 4);
}

void pt_wav_24(const float *in, uint8_t *out, int samples)
{
    for (int i = 0; i < samples; i++, out += 3) {
        const double v = in[i] * 8388608.0;
        const int32_t s = v >= 8388607 ? 8388607 : v <= -8388608 ? -8388608 : (int32_t)lrint(v);
        le(out, (uint32_t)s, 3);
    }
}

/* ---------------------------------------------------------------- MIDI */
static const char *note_name(int n, char *b)
{
    static const char *N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    sprintf(b, "%s%d", N[n % 12], n / 12 - 1);
    return b;
}

int pt_midi_byte(PtMidi *m, uint8_t b, uint64_t t, char *line, int n)
{
    const size_t z = (size_t)n;
    if (b >= 0xF8) { /* real time: anywhere, even inside another message */
        if (b == 0xF8) {
            if (m->last && t - m->last > 500000000ull) m->clocks = 0; /* (stopped, and on again) */
            if (!m->clocks++) m->first = t;
            m->last = t;
            if (m->clocks > 24 && t > m->first) m->bpm = (m->clocks - 1) * 60e9 / 24 / (double)(t - m->first);
            if (m->clocks > 480) m->clocks = 1, m->first = t; /* (every 20 beats afresh: the tempo now) */
            return 0;
        }
        if (b == 0xFE) return 0; /* (active sensing: three a second) */
        m->msgs++;
        snprintf(line, z, "%s", b == 0xFA ? "start" : b == 0xFB ? "continue" : b == 0xFC ? "stop" : b == 0xFF ? "reset" : "(undefined)");
        return 1;
    }
    if (b & 0x80) {
        const int sx = m->sysex;
        m->sysex = 0, m->nd = 0, m->st = b;
        if (b == 0xF0) { m->sysex = 1; return 0; }
        if (b == 0xF7) {
            m->st = 0;
            if (!sx) return 0;
            m->msgs++;
            snprintf(line, z, "SysEx, %d bytes", sx + 1);
            return 1;
        }
        if (b == 0xF6) { m->st = 0, m->msgs++; snprintf(line, z, "tune request"); return 1; }
        if (b == 0xF4 || b == 0xF5) m->st = 0;
        return 0;
    }
    if (m->sysex) { m->sysex++; return 0; }
    if (!m->st) return 0;
    m->d[m->nd++] = b;
    const int k = m->st & 0xF0, c = (m->st & 0x0F) + 1;
    const int need = m->st == 0xF2 ? 2 : k == 0xF0 ? 1 : k == 0xC0 || k == 0xD0 ? 1 : 2;
    if (m->nd < need) return 0;
    m->nd = 0, m->msgs++;
    const int d0 = m->d[0], d1 = m->d[1];
    char nb[8];
    if (k == 0x90 && d1) snprintf(line, z, "ch %-2d  note on   %-4s (%d)  velocity %d", c, note_name(d0, nb), d0, d1);
    else if (k == 0x80 || k == 0x90) snprintf(line, z, "ch %-2d  note off  %-4s (%d)", c, note_name(d0, nb), d0);
    else if (k == 0xA0) snprintf(line, z, "ch %-2d  pressure  %-4s (%d)  %d", c, note_name(d0, nb), d0, d1);
    else if (k == 0xB0) snprintf(line, z, "ch %-2d  CC %-3d    %d", c, d0, d1);
    else if (k == 0xC0) snprintf(line, z, "ch %-2d  program   %d", c, d0 + 1);
    else if (k == 0xD0) snprintf(line, z, "ch %-2d  pressure  %d", c, d0);
    else if (k == 0xE0) snprintf(line, z, "ch %-2d  bend      %+d", c, (d1 << 7 | d0) - 8192);
    else {
        if (m->st == 0xF2) snprintf(line, z, "song position  %d", d1 << 7 | d0);
        else if (m->st == 0xF3) snprintf(line, z, "song select  %d", d0 + 1);
        else snprintf(line, z, "time code");
        m->st = 0; /* (no running status for these) */
    }
    return 1;
}
