/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The probe's own reasoning: see pr_analyze.h */
#define _GNU_SOURCE
#include "pr_analyze.h"
#include "../src/safefile.h"
#include "../src/uadev.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- text */
void pr_printf(PrBuf *b, const char *fmt, ...)
{
    if (!b) return;
    va_list ap;
    va_start(ap, fmt);
    char tmp[1024];
    int k = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (k < 0) return;
    char *src = tmp, *big = NULL;
    if ((size_t)k >= sizeof tmp) {
        big = malloc((size_t)k + 1);
        if (!big) return;
        va_start(ap, fmt);
        vsnprintf(big, (size_t)k + 1, fmt, ap);
        va_end(ap);
        src = big;
    }
    if (b->n + (size_t)k + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + (size_t)k + 1) c *= 2;
        char *s = realloc(b->s, c);
        if (!s) { free(big); return; }
        b->s = s, b->cap = c;
    }
    memcpy(b->s + b->n, src, (size_t)k + 1);
    b->n += (size_t)k;
    free(big);
}

void pr_free(PrBuf *b)
{
    free(b->s);
    b->s = NULL, b->n = b->cap = 0;
}

/* ---------------------------------------------------------------- USB descriptors */
const char *pr_sync_name(int s)
{
    switch (s) {
    case 0: return "no sync type";
    case 1: return "asynchronous (the interface's own clock)";
    case 2: return "adaptive (follows the Brick's)";
    case 3: return "synchronous (the USB frame clock)";
    default: return "none";
    }
}

static const char *term_name(int t)
{
    switch (t) {
    case 0x0101: return "USB streaming";
    case 0x01ff: return "USB vendor specific";
    case 0x0200: return "input";
    case 0x0201: return "microphone";
    case 0x0202: return "desktop microphone";
    case 0x0204: return "omni microphone";
    case 0x0205: return "microphone array";
    case 0x0300: return "output";
    case 0x0301: return "speaker";
    case 0x0302: return "headphones";
    case 0x0304: return "desktop speaker";
    case 0x0305: return "room speaker";
    case 0x0400: return "bidirectional";
    case 0x0402: return "headset";
    case 0x0600: return "external";
    case 0x0601: return "analog connector";
    case 0x0602: return "digital audio interface";
    case 0x0603: return "line connector";
    case 0x0604: return "legacy audio connector";
    case 0x0605: return "S/PDIF";
    case 0x0606: return "1394 DA stream";
    case 0x0700: return "embedded";
    case 0x0710: return "synthesizer";
    case 0x0712: return "instrument";
    default: return t >> 8 == 2 ? "an input kind" : t >> 8 == 3 ? "an output kind" : t >> 8 == 6 ? "an external kind" : "other";
    }
}

static int le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static long le32(const uint8_t *p) { return (long)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }

static const char *ep_type(int a)
{
    static const char *T[] = {"control", "isochronous", "bulk", "interrupt"};
    return T[a & 3];
}

int pr_usb_desc(const uint8_t *d, size_t n, PrBuf *out, PrUsbSum *sum)
{
    PrUsbSum z;
    if (!sum) sum = &z;
    memset(sum, 0, sizeof *sum);
    sum->out_sync = sum->in_sync = -1;
    int count = 0;
    int cls = -1, sub = -1, alt = 0, eps = 0, iface = -1;
    int as_ch = 0, as_bits = 0, ep_seen_data = 0;
    (void)ep_seen_data;
    int last_data_dir = -1; /* the direction of the data endpoint just seen in this alternate setting */
    for (size_t i = 0; i + 2 <= n;) {
        int len = d[i], type = d[i + 1];
        if (len < 2 || i + (size_t)len > n) {
            pr_printf(out, "  (a descriptor cut short at byte %zu)\n", i);
            break;
        }
        const uint8_t *p = d + i;
        count++;
        switch (type) {
        case 1: /* device */
            if (len >= 18) {
                sum->usb_bcd = le16(p + 2);
                pr_printf(out, "device: USB %x.%02x, class %d/%d, max packet (ep0) %d, id %04x:%04x, release %x.%02x, %d configuration%s\n",
                          sum->usb_bcd >> 8, sum->usb_bcd & 0xff, p[4], p[5], p[7], le16(p + 8), le16(p + 10), le16(p + 12) >> 8,
                          le16(p + 12) & 0xff, p[17], p[17] == 1 ? "" : "s");
            }
            break;
        case 2: /* configuration */
            if (len >= 9)
                pr_printf(out, "configuration %d: %d interface%s, %s%s, up to %d mA\n", p[5], p[4], p[4] == 1 ? "" : "s",
                          p[7] & 0x40 ? "self-powered" : "bus-powered", p[7] & 0x20 ? ", remote wake-up" : "", p[8] * 2);
            break;
        case 11: /* interface association */
            if (len >= 8) pr_printf(out, "  function: interfaces %d-%d, class %d/%d\n", p[2], p[2] + p[3] - 1, p[4], p[5]);
            break;
        case 4: /* interface */
            if (len >= 9) {
                iface = p[2], alt = p[3], eps = p[4], cls = p[5], sub = p[6];
                as_ch = as_bits = 0, ep_seen_data = 0, last_data_dir = -1;
                const char *what = cls == 1 ? (sub == 1 ? "audio control" : sub == 2 ? "audio streaming" : sub == 3 ? "MIDI streaming" : "audio")
                                   : cls == 3 ? "HID" : cls == 0xff ? "vendor specific" : cls == 0xfe ? "application specific" : "other";
                pr_printf(out, "  interface %d alt %d: %s (class %d/%d, protocol %d), %d endpoint%s\n", iface, alt, what, cls, sub, p[7], eps,
                          eps == 1 ? "" : "s");
                if (cls == 1 && sub == 2 && eps > 0) sum->alt_settings++;
            }
            break;
        case 5: /* endpoint */
            if (len >= 7) {
                int addr = p[2], at = p[3], mps = le16(p + 4), iv = p[6];
                int dir_in = addr & 0x80, sync = (at >> 2) & 3, usage = (at >> 4) & 3;
                int extra = (mps >> 11) & 3;
                pr_printf(out, "    endpoint 0x%02x %s %s, %d bytes%s, interval %d", addr, dir_in ? "IN" : "OUT", ep_type(at), mps & 0x7ff,
                          extra ? (extra == 1 ? " x2" : " x3") : "", iv);
                if ((at & 3) == 1) {
                    static const char *U[] = {"data", "feedback", "implicit feedback data", "reserved"};
                    pr_printf(out, ", %s, %s", sync == 0 ? "no sync" : sync == 1 ? "async" : sync == 2 ? "adaptive" : "sync", U[usage]);
                }
                if (len >= 9 && cls == 1 && p[8]) pr_printf(out, ", sync endpoint 0x%02x", p[8]);
                if (len >= 9 && cls == 1 && p[7]) pr_printf(out, ", refresh %d", p[7]);
                pr_printf(out, "\n");
                if (cls == 1 && sub == 2 && (at & 3) == 1) {
                    if (last_data_dir == 0 && dir_in) { /* a second endpoint in a playback setting: where its clock comes from */
                        /* (a 3- or 4-byte endpoint is feedback whatever its usage bits say: UAC 1 devices often leave
                         * them at "data"; implicit feedback is a full audio endpoint) */
                        if (usage == 1 || (mps & 0x7ff) <= 4) sum->out_feedback = 1;
                        else sum->out_implicit = 1;
                    } else if (usage != 1) { /* data */
                        if (dir_in) {
                            sum->in_sync = sync, sum->in_interval = iv, sum->in_maxpacket = mps & 0x7ff;
                            if (as_ch > sum->in_ch) sum->in_ch = as_ch, sum->in_bits = as_bits;
                        } else {
                            sum->out_sync = sync, sum->out_interval = iv, sum->out_maxpacket = mps & 0x7ff;
                            if (as_ch > sum->out_ch) sum->out_ch = as_ch, sum->out_bits = as_bits;
                            if (len >= 9 && p[8]) sum->out_feedback = 1;
                        }
                        if (usage == 2) sum->out_implicit = 1; /* this capture's data clocks a playback */
                        ep_seen_data = 1, last_data_dir = dir_in ? 1 : 0;
                    }
                }
            }
            break;
        case 0x24: /* class-specific interface */
            if (len >= 3 && cls == 1 && sub == 1) { /* audio control */
                int st = p[2];
                if (st == 1 && len >= 5) {
                    int adc = le16(p + 3);
                    sum->uac = adc >= 0x0200 ? 2 : 1;
                    pr_printf(out, "    audio control header: UAC %d (%x.%02x)\n", sum->uac, adc >> 8, adc & 0xff);
                } else if (st == 2 && len >= 8) {
                    int tt = le16(p + 4);
                    int ch = sum->uac == 2 ? (len >= 11 ? p[8] : 0) : (len >= 8 ? p[7] : 0);
                    pr_printf(out, "    input terminal %d: %s (0x%04x), %d channel%s", p[3], term_name(tt), tt, ch, ch == 1 ? "" : "s");
                    if (sum->uac == 2 && len >= 8) pr_printf(out, ", clock %d", p[7]);
                    pr_printf(out, "\n");
                } else if (st == 3 && len >= 9) {
                    int tt = le16(p + 4);
                    pr_printf(out, "    output terminal %d: %s (0x%04x), from %d", p[3], term_name(tt), tt, p[7]);
                    if (sum->uac == 2 && len >= 9) pr_printf(out, ", clock %d", p[8]);
                    pr_printf(out, "\n");
                } else if (st == 4) pr_printf(out, "    mixer unit %d\n", len >= 4 ? p[3] : 0);
                else if (st == 5) pr_printf(out, "    selector unit %d\n", len >= 4 ? p[3] : 0);
                else if (st == 6 && len >= 6) {
                    /* the controls of the master channel: UAC1 a bitmap of bControlSize bytes; UAC2 4 bytes, 2 bits each */
                    long c = sum->uac == 2 ? (len >= 9 ? le32(p + 5) : 0) : (p[5] >= 1 && len >= 7 ? p[6] | (p[5] >= 2 && len >= 8 ? p[7] << 8 : 0) : 0);
                    int mute = sum->uac == 2 ? (c & 3) != 0 : (c & 1) != 0, vol = sum->uac == 2 ? ((c >> 2) & 3) != 0 : (c & 2) != 0;
                    pr_printf(out, "    feature unit %d, from %d: %s%s%s\n", p[3], p[4], mute ? "mute " : "", vol ? "volume " : "",
                              !mute && !vol ? "(per-channel controls only)" : "");
                } else if (sum->uac == 2 && st == 10 && len >= 8) {
                    int a = p[4];
                    static const char *K[] = {"external", "internal, fixed", "internal, variable", "internal, programmable"};
                    pr_printf(out, "    clock source %d: %s%s\n", p[3], K[a & 3], a & 4 ? ", synchronised to USB's start of frame" : "");
                    if ((a & 3) == 0) sum->clock_external = 1;
                    else sum->clock_internal = 1;
                    if (a & 4) sum->clock_sof = 1;
                } else if (sum->uac == 2 && st == 11) pr_printf(out, "    clock selector %d\n", len >= 4 ? p[3] : 0);
                else if (sum->uac == 2 && st == 12) pr_printf(out, "    clock multiplier %d\n", len >= 4 ? p[3] : 0);
                else if (st == 7 || st == 8 || st == 9) pr_printf(out, "    processing / extension unit %d\n", len >= 4 ? p[3] : 0);
                else if (sum->uac == 2 && st == 13) pr_printf(out, "    sample rate converter %d\n", len >= 4 ? p[3] : 0);
            } else if (len >= 3 && cls == 1 && sub == 2) { /* audio streaming */
                int st = p[2];
                if (st == 1) {
                    if (sum->uac == 2 && len >= 16) {
                        as_ch = p[10];
                        pr_printf(out, "    stream: terminal %d, format type %d, formats 0x%08lx, %d channel%s\n", p[3], p[5], le32(p + 6), p[10],
                                  p[10] == 1 ? "" : "s");
                    } else if (len >= 7)
                        pr_printf(out, "    stream: terminal %d, delay %d frame%s, format tag 0x%04x\n", p[3], p[4], p[4] == 1 ? "" : "s", le16(p + 5));
                } else if (st == 2 && len >= 4) {
                    if (sum->uac == 2 && len >= 6) {
                        as_bits = p[5];
                        pr_printf(out, "    format: type %d, %d bytes a sample, %d bits\n", p[3], p[4], p[5]);
                    } else if (len >= 8) {
                        as_ch = p[4], as_bits = p[6];
                        pr_printf(out, "    format: type %d, %d channel%s, %d bytes a sample, %d bits, ", p[3], p[4], p[4] == 1 ? "" : "s", p[5], p[6]);
                        int nf = p[7];
                        if (nf == 0 && len >= 14) pr_printf(out, "rates %ld to %ld Hz\n", (long)(p[8] | p[9] << 8 | p[10] << 16), (long)(p[11] | p[12] << 8 | p[13] << 16));
                        else {
                            pr_printf(out, "rates");
                            for (int k = 0; k < nf && 8 + 3 * k + 3 <= len; k++) {
                                int r = p[8 + 3 * k] | p[9 + 3 * k] << 8 | p[10 + 3 * k] << 16;
                                pr_printf(out, " %d", r);
                                int dup = 0;
                                for (int j = 0; j < sum->nrates; j++) dup |= sum->rates[j] == r;
                                if (!dup && sum->nrates < 16) sum->rates[sum->nrates++] = r;
                            }
                            pr_printf(out, " Hz\n");
                        }
                    }
                }
            } else if (len >= 3 && cls == 1 && sub == 3) { /* MIDI streaming */
                int st = p[2];
                if (st == 2 && len >= 6) {
                    sum->midi_in_jacks++;
                    pr_printf(out, "    MIDI in jack %d (%s)\n", p[4], p[3] == 1 ? "embedded" : "external");
                } else if (st == 3 && len >= 6) {
                    sum->midi_out_jacks++;
                    pr_printf(out, "    MIDI out jack %d (%s)\n", p[4], p[3] == 1 ? "embedded" : "external");
                }
            }
            break;
        case 0x25: /* class-specific endpoint */
            if (cls == 1 && sub == 2 && len >= 3 && p[2] == 1) {
                if (sum->uac == 2 && len >= 8)
                    pr_printf(out, "      (the endpoint: controls 0x%02x, lock delay %d %s)\n", p[4], le16(p + 6),
                              p[5] == 1 ? "ms" : p[5] == 2 ? "samples" : "units");
                else if (len >= 7)
                    pr_printf(out, "      (the endpoint:%s%s lock delay %d %s)\n", p[3] & 1 ? " rate control," : "", p[3] & 2 ? " pitch control," : "",
                              le16(p + 5), p[4] == 1 ? "ms" : p[4] == 2 ? "samples" : "units");
            } else if (cls == 1 && sub == 3 && len >= 4 && p[2] == 1)
                pr_printf(out, "      (MIDI endpoint: %d jack%s)\n", p[3], p[3] == 1 ? "" : "s");
            break;
        default: break;
        }
        i += (size_t)len;
    }
    return count;
}

/* ---------------------------------------------------------------- the cable loop's latency */
void prl_init(PrLat *l, int rate, float min_thr, int quiet)
{
    memset(l, 0, sizeof *l);
    l->rate = rate > 0 ? rate : 48000;
    l->min_thr = min_thr > 0 ? min_thr : 0.02f;
    l->thr = l->min_thr;
    l->next_emit = l->rate / 2; /* the first at half a second: the noise measured before it */
    l->emit_pos = -1;
    l->quiet = quiet;
}

static float click_at(int k)
{
    const double pi = 3.14159265358979323846;
    double w = 0.5 - 0.5 * cos(2 * pi * (k + 0.5) / PR_CLICK);
    return (float)(0.5 * w * sin(2 * pi * (k + 0.5) / PR_CLICK));
}

void prl_block(PrLat *l, const float *in, int ch_in, float *out, int ch_out, int frames, int64_t inpos)
{
    const int64_t noise_from = l->rate / 10, noise_to = l->rate * 4 / 10;
    /* what came in: the noise before any click; a pending click coming back */
    for (int i = 0; i < frames && ch_in > 0 && in; i++) {
        float a = 0.f;
        for (int c = 0; c < ch_in; c++) {
            float x = fabsf(in[i * ch_in + c]);
            if (x > a && x == x) a = x;
        }
        const int64_t pos = inpos + i;
        if (pos >= noise_from && pos < noise_to && a > l->noise) l->noise = a;
        if (l->emit_pos >= 0 && pos >= l->emit_pos) {
            if (a > l->thr) {
                if (l->found < PR_LAT_MAX) l->lat[l->found] = (int)(pos - l->emit_pos);
                l->found++;
                if (a > l->peak) l->peak = a;
                l->emit_pos = -1;
                /* the rest of this click's tail mustn't be taken for the next: the next is sent well after */
            } else if (pos - l->emit_pos > l->rate * 3 / 10) l->emit_pos = -1; /* not back in 300 ms: lost */
        }
    }
    if (inpos + frames >= noise_to) {
        float t = l->noise * 4.f;
        l->thr = t > l->min_thr ? t : l->min_thr;
        if (l->thr > 0.1f) l->thr = 0.1f; /* a noisy input: a click at half scale still stands out */
    }
    /* what goes out: the rest of a click begun in the last block, or a new one when it's time */
    if (l->quiet || !out || ch_out <= 0) return;
    int o = 0;
    if (l->click_left > 0) {
        int k0 = PR_CLICK - l->click_left;
        for (; o < frames && l->click_left > 0; o++, l->click_left--)
            for (int c = 0; c < ch_out && c < 2; c++) out[o * ch_out + c] += click_at(k0 + o);
        return;
    }
    if (l->emit_pos < 0 && inpos >= l->next_emit && inpos >= noise_to) {
        l->emit_pos = inpos; /* out[0]: input position inpos */
        l->sent++;
        l->next_emit = inpos + l->rate / 2;
        l->click_left = PR_CLICK;
        for (o = 0; o < frames && l->click_left > 0; o++, l->click_left--)
            for (int c = 0; c < ch_out && c < 2; c++) out[o * ch_out + c] += click_at(o);
    }
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int prl_stats(const PrLat *l, double *mn, double *med, double *mx)
{
    int n = l->found < PR_LAT_MAX ? l->found : PR_LAT_MAX;
    *mn = *med = *mx = 0;
    if (n <= 0) return 0;
    int v[PR_LAT_MAX];
    memcpy(v, l->lat, sizeof(int) * (size_t)n);
    qsort(v, (size_t)n, sizeof v[0], cmp_int);
    const double k = 1000.0 / l->rate;
    *mn = v[0] * k, *mx = v[n - 1] * k;
    *med = (n & 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0) * k;
    return n;
}

/* ---------------------------------------------------------------- runs */
const char *pr_state_name(int st)
{
    switch (st) {
    case PR_WAIT: return "waiting";
    case PR_RUNNING: return "running";
    case PR_DONE: return "done";
    case PR_FAILED: return "wouldn't start";
    case PR_TIMEOUT: return "stopped answering (killed)";
    case PR_HUNG: return "stuck in the kernel";
    case PR_SKIPPED: return "skipped";
    case PR_FROZE_BEFORE: return "froze the Brick last time: skipped";
    default: return "?";
    }
}

static const char *way_short(int w)
{
    switch (w) {
    case 1: return "hw: linked";
    case 2: return "plughw linked";
    case 3: return "plughw";
    case 4: return "hw:";
    default: return "auto";
    }
}

void pr_run_key(const PrRun *r, char *out, size_t n)
{
    snprintf(out, n, "%s%s%s|%s|%s|%d|%dx%d", r->card, r->via[0] ? "@" : "", r->via, r->driver ? "new" : "built-in", way_short(r->way), r->rate,
             r->frames, r->periods);
}

int pr_frames(const PrRun *r) { return r->got_frames > 0 ? r->got_frames : r->frames; }

int pr_app_frames(const PrRun *r)
{
    if (uad_valid_buffer(pr_frames(r))) return pr_frames(r);
    return uad_valid_buffer(r->frames) ? r->frames : uad_buffer_at_least(r->frames);
}

int pr_clean(const PrRun *r)
{
    if (r->state != PR_DONE || r->xruns > r->xruns_start || r->rejected) return 0;
    if (r->periods_expected && r->periods_done + r->periods_expected / 500 + 1 < r->periods_expected) return 0;
    if (r->loop && r->sent >= 2 && r->found * 2 < r->sent) return 0;
    PrBbmSum b;
    if (pr_bbm_sum(&r->bbm, &b) && b.out_drops + b.out_missed + b.silent + b.cap_drop_frames + b.cap_missed + b.fb_missed) return 0;
    return 1;
}

double pr_score(const PrRun *r)
{
    if (r->loop && r->found > 0) return r->lat_med;
    return r->est_ms > 0 ? r->est_ms : 1e9;
}

static int better(const PrRun *a, const PrRun *b)
{
    double sa = pr_score(a), sb = pr_score(b);
    if (fabs(sa - sb) > 0.05) return sa < sb;
    if (a->late != b->late) return a->late < b->late;
    return pr_frames(a) * a->periods > pr_frames(b) * b->periods;
}

int pr_pick(const PrRun *runs, int n, int driver, int way, int rate, int *safer)
{
    int best = -1;
    for (int i = 0; i < n; i++) {
        const PrRun *r = runs + i;
        if ((driver >= 0 && r->driver != driver) || (way && r->way != way) || (rate && r->rate != rate) || !pr_clean(r)) continue;
        if (r->debug || r->phase == PR_PHASE_CABLE) continue; /* (a 2 s diagnosis, the cable check: no choice) */
        if (best < 0 || better(r, runs + best)) best = i;
    }
    if (safer) *safer = best;
    if (best < 0 || !safer) return best;
    /* a step more: of the clean runs on the same driver, way and rate that hold more (frames x periods) with
     * periods no shorter, the one with the least latency: 64 x 3 -> 128 x 2, 128 x 2 -> 128 x 3 */
    const PrRun *b = runs + best;
    int pick = -1;
    for (int i = 0; i < n; i++) {
        const PrRun *r = runs + i;
        if (i == best || !pr_clean(r) || r->driver != b->driver || r->way != b->way || r->rate != b->rate) continue;
        if (pr_frames(r) < pr_frames(b) || pr_frames(r) * r->periods <= pr_frames(b) * b->periods) continue;
        if (pick < 0 || better(r, runs + pick)) pick = i;
    }
    *safer = pick >= 0 ? pick : best;
    return best;
}

/* ---------------------------------------------------------------- the journal */
int pr_journal_unfinished(const char *text, char keys[][160], int max)
{
    int k = 0;
    if (!text) return 0;
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        char line[256];
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line - 1 ? len : sizeof line - 1), l);
        if (!strncmp(line, "start ", 6)) {
            int dup = 0;
            for (int i = 0; i < k; i++) dup |= !strcmp(keys[i], line + 6);
            if (!dup && k < max) snprintf(keys[k++], 160, "%.159s", line + 6);
        } else if (!strncmp(line, "end ", 4)) {
            /* "end <key> <state>": the key is everything up to the last space */
            char *sp = strrchr(line + 4, ' ');
            if (sp) *sp = 0;
            /* stuck in the kernel (PR_HUNG): the Brick had to be restarted, as after a freeze: kept */
            int hung = sp && atoi(sp + 1) == PR_HUNG;
            for (int i = 0; i < k && !hung; i++)
                if (!strcmp(keys[i], line + 4)) {
                    memmove(keys[i], keys[i + 1], (size_t)(k - i - 1) * 160);
                    k--;
                    break;
                }
        }
        if (!e) break;
        l = e + 1;
    }
    return k;
}

int pr_froze_driver(char keys[][160], int n, const char *card, int driver)
{
    const char *dn = driver ? "new" : "built-in";
    size_t cl = strlen(card), dl = strlen(dn);
    for (int i = 0; i < n; i++) {
        /* "<card>[@<via>]|<driver>|...": the card whichever way it was connected */
        if (strncmp(keys[i], card, cl) || (keys[i][cl] != '|' && keys[i][cl] != '@')) continue;
        const char *d = strchr(keys[i] + cl, '|');
        if (!d || strncmp(d + 1, dn, dl) || d[1 + dl] != '|') continue;
        /* "<card>|<driver>|<way>|<rate>|<frames>x<periods>": a risky size (below one USB packet) doesn't count */
        const char *r = strrchr(keys[i], '|');
        int frames = r ? atoi(r + 1) : 0, rate = 0;
        if (r) {
            const char *q = r - 1;
            while (q > keys[i] && *q != '|') q--;
            rate = atoi(q + 1);
        }
        if (rate > 0 && frames > 0 && frames * 1000 < rate) continue;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- how it's connected */
void pr_usb_path(const char *devname, const char *speed, const char *root_speed, const char *hub_id, const char *hub_name,
                 const char *hub_speed, char *via, size_t vn, char *line, size_t ln)
{
    if (vn) via[0] = 0;
    if (ln) line[0] = 0;
    const char *ports = devname ? strchr(devname, '-') : NULL;
    if (!ports) return;
    int hubs = 0;
    for (const char *q = ports; *q; q++) hubs += *q == '.';
    int full = speed && (!strcmp(speed, "12") || !strcmp(speed, "1.5"));
    const char *ctl = root_speed && !strcmp(root_speed, "480") ? "the high-speed controller (EHCI)"
                      : root_speed && !strcmp(root_speed, "12") ? "the full-speed controller (OHCI)" : "its controller";
    if (!hubs) {
        snprintf(via, vn, "direct");
        snprintf(line, ln, "Connected directly, on %s.", ctl);
        return;
    }
    snprintf(via, vn, "hub");
    int hub_hs = hub_speed && !strcmp(hub_speed, "480");
    char hub[160];
    snprintf(hub, sizeof hub, "%s%s%s%s", hub_id && *hub_id ? hub_id : "?", hub_name && *hub_name ? " '" : "", hub_name && *hub_name ? hub_name : "",
             hub_name && *hub_name ? "'" : "");
    if (hubs > 1) snprintf(line, ln, "Through %d hubs (the last: %s), on %s%s.", hubs, hub, ctl, full && hub_hs ? ": its full-speed packets go through the hub's translator" : "");
    else snprintf(line, ln, "Through the hub %s, on %s%s.", hub, ctl, full && hub_hs ? ": its full-speed packets go through the hub's translator" : "");
}

/* ---------------------------------------------------------------- an app's audio.txt */
size_t pr_apply_settings(const char *text, const char *card, const char *key, int frames, int periods, int driver, int usbcfg, char *out,
                         size_t n)
{
    size_t w = 0;
    if (!n) return 0;
    out[0] = 0;
    if (!key || !*key) key = card;
#define PUT(...) do { if (w < n) { int k_ = snprintf(out + w, n - w, __VA_ARGS__); if (k_ > 0) w += (size_t)k_; if (w >= n) w = n - 1; } } while (0)
    /* the interface's lines, by its key (0.7) or by its ALSA id (before: dropped, written again by key) */
    static const char *const KIND[] = {"auto@", "buffer@", "periods3@", "driver@", "usbconfig@"};
    int had_auto = 0, had_drv = 0;
    for (const char *l = text ? text : ""; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        char line[300];
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line - 1 ? len : sizeof line - 1), l);
        line[strcspn(line, "\r")] = 0;
        int kind = -1;
        for (int k = 0; k < 5 && kind < 0; k++) {
            size_t kl = strlen(KIND[k]);
            if (strncmp(line, KIND[k], kl)) continue;
            const char *who = line + kl, *eq = strchr(who, '=');
            if (eq && (((size_t)(eq - who) == strlen(key) && !strncmp(who, key, strlen(key))) ||
                       ((size_t)(eq - who) == strlen(card) && !strncmp(who, card, strlen(card)))))
                kind = k;
        }
        if (kind == 3 && driver < 0) { /* (a driver chosen before, by this run not compared: kept, by key) */
            const char *v = strchr(line, '=') + 1;
            if (!had_drv) PUT("driver@%s=%s\n", key, v);
            had_drv = 1;
        } else if (kind == 0) {
            if (!had_auto) PUT("auto@%s=%d\n", key, frames);
            had_auto = 1;
        } else if (kind == 1) PUT("buffer@%s=%d\n", key, frames);
        else if (kind < 0 && *line) PUT("%s\n", line); /* (periods3, usbconfig, a driver this run compared: written again below, if wanted) */
        if (!e) break;
        l = e + 1;
    }
    if (!had_auto) PUT("auto@%s=%d\n", key, frames);
    if (periods >= 3) PUT("periods3@%s=%d\n", key, frames);
    if (driver >= 0) PUT("driver@%s=%s\n", key, driver ? "new" : "builtin");
    if (usbcfg > 0) PUT("usbconfig@%s=%d\n", key, usbcfg);
#undef PUT
    return w;
}

int pr_apply_file(const char *path, const char *card, const char *key, int frames, int periods, int driver, int usbcfg)
{
    static char in[16384], out[2 * sizeof in];
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT || errno == ENOTDIR ? 0 : -1;
    errno = 0;
    size_t n = fread(in, 1, sizeof in, f);
    int e = ferror(f) ? errno ? errno : EIO : n == sizeof in ? EFBIG : 0; /* (part of it must not replace all of it) */
    fclose(f);
    if (e) return errno = e, -1;
    in[n] = 0;
    pr_apply_settings(in, card, key, frames, periods, driver, usbcfg, out, sizeof out);
    SafeFile sf;
    if ((f = safe_open(&sf, path))) fputs(out, f);
    return safe_close(&sf, 1) ? 1 : -1;
}

/* ---------------------------------------------------------------- usbmon */
static int kind_of(char dir, int len)
{
    return dir == 'o' ? 0 : len >= 0 && len <= 4 ? 2 : 1;
}

void pr_usbmon_line(PrUsbmon *m, const char *line, const char *dev, int nominal)
{
    /* "<tag> <ts> C Zi:1:004:2 0:1:1234:0 8 0:0:294 0:294:288 ... 2352 = 01020304 ..." */
    char tag[40], ev[4], addr[40], st[40];
    unsigned long long ts;
    int used = 0;
    if (sscanf(line, "%39s %llu %3s %39s %39s %n", tag, &ts, ev, addr, st, &used) < 5 || strcmp(ev, "C")) return;
    if (addr[0] != 'Z' || (addr[1] != 'i' && addr[1] != 'o')) return;
    /* the device: "Zi:B:DDD:E" */
    const char *a = addr + 3, *colon = strrchr(addr, ':');
    if (!colon) return;
    size_t dl = strlen(dev);
    if (strncmp(a, dev, dl) || a[dl] != ':') return;
    int ep = atoi(colon + 1);
    int status = 0, interval = 0, frame = 0, errs = 0;
    if (sscanf(st, "%d:%d:%d:%d", &status, &interval, &frame, &errs) < 4) errs = 0;
    const char *p = line + used;
    int ndesc = 0, k = 0;
    if (sscanf(p, "%d %n", &ndesc, &k) < 1) return;
    p += k;
    int kind = -1;
    unsigned seen = 0;
    int lens[8], nl = 0;
    /* the descriptors usbmon shows (at most 5 of ndesc): status:offset:length */
    for (;;) {
        int ds, off, len;
        if (sscanf(p, "%d:%d:%d %n", &ds, &off, &len, &k) < 3) break;
        p += k;
        (void)ds, (void)off; /* (a packet's error is in the URB's count already) */
        if (nl < 8) lens[nl++] = len;
        seen++;
    }
    if (!seen) return;
    kind = kind_of(addr[1], lens[0]);
    m->ok = 1;
    m->ep[kind] = ep;
    m->urbs[kind]++;
    m->pkts[kind] += (unsigned)(ndesc > 0 ? ndesc : 0);
    m->errs[kind] += (unsigned)(errs > 0 ? errs : 0);
    for (int i = 0; i < nl; i++) {
        int L = lens[i];
        if (m->urbs[kind] == 1 && i == 0) m->len_min[kind] = m->len_max[kind] = L;
        if (L < m->len_min[kind]) m->len_min[kind] = L;
        if (L > m->len_max[kind]) m->len_max[kind] = L;
        if (kind < 2 && nominal > 0) m->len_n[kind][L < nominal ? 0 : L == nominal ? 1 : 2]++;
    }
    if (kind == 2) {
        /* the data: "= 00000c00 ..." (bytes in order); the first packet's value */
        const char *eq = strstr(p, "= ");
        if (!eq) eq = strstr(line, " = ");
        if (eq) {
            eq += eq[0] == '=' ? 2 : 3;
            unsigned b[4] = {0};
            int nb = 0;
            while (*eq && nb < 4) {
                if (*eq == ' ') { eq++; continue; }
                unsigned v;
                if (sscanf(eq, "%2x", &v) != 1) break;
                b[nb++] = v, eq += 2;
            }
            int L = lens[0];
            if (nb >= 3 && L >= 3) {
                double fpp = L >= 4 && nb >= 4 ? (double)(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24) / 65536.0 : (double)(b[0] | b[1] << 8 | b[2] << 16) / 16384.0;
                if (!m->fb_n || fpp < m->fb_min) m->fb_min = fpp;
                if (!m->fb_n || fpp > m->fb_max) m->fb_max = fpp;
                m->fb_n++;
            }
        }
    }
}

/* ---------------------------------------------------------------- /proc's stream file */
double pr_stream_freq(const char *text, int full_speed, char *fmt, size_t fn)
{
    if (fmt && fn) fmt[0] = 0;
    const char *p = text ? strstr(text, "Playback:") : NULL;
    if (!p) return 0;
    const char *end = strstr(p, "Capture:");
    const char *m = strstr(p, "Momentary freq = ");
    if (!m || (end && m > end)) return 0;
    unsigned hz, ip = 0, frac = 0;
    if (sscanf(m, "Momentary freq = %u Hz (%x.%x)", &hz, &ip, &frac) < 1) return 0;
    double v = ip || frac ? (ip + frac / 65536.0) * (full_speed ? 1000.0 : 8000.0) : (double)hz;
    const char *f = strstr(p, "Feedback Format = ");
    if (fmt && fn && f && (!end || f < end)) {
        int a = 0, b = 0;
        if (sscanf(f, "Feedback Format = %d.%d", &a, &b) == 2) snprintf(fmt, fn, "%d.%d", a, b);
    }
    return v;
}

/* ---------------------------------------------------------------- the events, the fixed delay */
int pr_events_period(const PrRun *r, double *period, double *mean_gap)
{
    *period = 0, *mean_gap = 0;
    int n = r->nev < PR_EVENTS ? r->nev : PR_EVENTS, ng = 0;
    double sg = 0;
    for (int i = 0; i < n; i++)
        if (r->ev_ms[i] > 0) sg += r->ev_ms[i], ng++;
    if (ng) *mean_gap = sg / ng;
    if (n < 3) return 0;
    double s = 0, s2 = 0;
    int k = 0;
    for (int i = 1; i < n; i++) {
        double d = r->ev_t[i] - r->ev_t[i - 1];
        s += d, s2 += d * d, k++;
    }
    double mean = s / k, sd = sqrt(s2 / k - mean * mean > 0 ? s2 / k - mean * mean : 0);
    if (mean <= 0.05 || sd > mean * 0.15) return 0;
    *period = mean;
    return 1;
}

static int dcmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

int pr_fixed_delay(const PrRun *runs, int n, int driver, double *med, double *mn, double *mx)
{
    double v[256];
    int k = 0;
    for (int i = 0; i < n && k < 256; i++) {
        const PrRun *r = runs + i;
        if ((driver >= 0 && r->driver != driver) || !pr_clean(r) || !r->loop || r->found <= 0 || r->lat_med <= 0 || r->held_out < 0 || r->rate <= 0) continue;
        v[k++] = r->lat_med - (r->held_out + r->held_in) * 1000.0 / r->rate;
    }
    *med = *mn = *mx = 0;
    if (!k) return 0;
    qsort(v, (size_t)k, sizeof *v, dcmp);
    *mn = v[0], *mx = v[k - 1], *med = k % 2 ? v[k / 2] : (v[k / 2 - 1] + v[k / 2]) / 2;
    return k;
}

/* ---------------------------------------------------------------- the bluebox's own counters */
#define BB_RING 0x900u /* both rings, bytes */
#define BB_FRAME 6u    /* 2 channels, 3 bytes */
static int bb_fill(uint32_t write, uint32_t read) { return (int)(((write - read + BB_RING) % BB_RING) / BB_FRAME); }
static double bb_fb_hz(uint32_t fb) { return fb * 1000.0 / 16384.0; }

int pr_bbm_parse(const uint8_t *buf, int n, uint32_t *w, char *why, size_t wn)
{
    uint32_t h[2];
    if (n < 8) { snprintf(why, wn, "a short reply (%d bytes)", n); return -1; }
    memcpy(h, buf, 8);
    if (h[0] != PR_BBM_MAGIC) { snprintf(why, wn, "not a metrics reply"); return -1; }
    unsigned version = h[1] & 0xffff, len = h[1] >> 16;
    if (version != 1 || len != PB_COUNT * 4 || n < (int)len) {
        snprintf(why, wn, "layout %u, %u bytes (got %d): the probe reads layout 1", version, len, n);
        return -1;
    }
    memcpy(w, buf, len);
    return 0;
}

/* a count the firmware keeps as a total plus the 1.6 s window going (added in when the window ends) */
static uint32_t bb_both(const uint32_t *a, const uint32_t *z, int total, int win)
{
    uint32_t d = (z[total] + z[win]) - (a[total] + a[win]);
    return (int32_t)d < 0 ? 0 : d;
}

/* what each count grew by from one read (a) to the next (z) */
static void bb_step(uint64_t *acc, const uint32_t *a, const uint32_t *z)
{
    static const int plain[] = {PB_TICK, PB_OUT_INC, PB_CAP_DROP_BYTES, PB_CAP_DROP_EVENTS, PB_TRIMS, PB_BLOCKS, PB_BUSY_SUM, PB_PERIOD_SUM, PB_CONNECTS, PB_WINDOWS};
    for (size_t i = 0; i < sizeof plain / sizeof *plain; i++) acc[plain[i]] += (uint32_t)(z[plain[i]] - a[plain[i]]);
    acc[PB_OUT_DROPS] += bb_both(a, z, PB_OUT_DROPS, PB_WIN_OUT_DROPS);
    acc[PB_CAP_INC] += bb_both(a, z, PB_CAP_INC, PB_WIN_CAP_INC);
    acc[PB_FB_INC] += bb_both(a, z, PB_FB_INC, PB_WIN_FB_INC);
    /* the silent blocks: the firmware clears them every 1.6 s (with its window), so a count that went down
     * started again (what it had counted since the read before is lost: at most 100 ms of 1.6 s) */
    acc[PB_SILENT] += z[PB_SILENT] >= a[PB_SILENT] ? z[PB_SILENT] - a[PB_SILENT] : z[PB_SILENT];
}

void pr_bbm_add(PrBbm *b, const uint32_t *w)
{
    if (b->n) bb_step(b->acc, b->last, w);
    int pf = bb_fill(w[PB_P_WRITE], w[PB_P_READ]), cf = bb_fill(w[PB_C_WRITE], w[PB_C_READ]);
    double fb = bb_fb_hz(w[PB_FB]);
    if (!b->n) {
        memcpy(b->first, w, sizeof b->first);
        b->play_lo = b->play_hi = pf, b->cap_lo = b->cap_hi = cf, b->fb_lo = b->fb_hi = fb;
    }
    memcpy(b->last, w, sizeof b->last);
    if (pf < b->play_lo) b->play_lo = pf;
    if (pf > b->play_hi) b->play_hi = pf;
    if (cf < b->cap_lo) b->cap_lo = cf;
    if (cf > b->cap_hi) b->cap_hi = cf;
    if (fb > 0 && (fb < b->fb_lo || b->fb_lo <= 0)) b->fb_lo = fb;
    if (fb > b->fb_hi) b->fb_hi = fb;
    b->n++;
    b->state = 1;
}

int pr_bbm_sum(const PrBbm *b, PrBbmSum *s)
{
    memset(s, 0, sizeof *s);
    if (b->state != 1 || b->n < 2) return 0;
    const uint64_t *d = b->acc;
    const uint32_t *z = b->last;
    s->secs = d[PB_TICK] / 1000.0;
    s->out_drops = (unsigned)d[PB_OUT_DROPS];
    s->out_missed = (unsigned)d[PB_OUT_INC];
    s->silent = (unsigned)d[PB_SILENT];
    s->cap_drop_frames = (unsigned)(d[PB_CAP_DROP_BYTES] / BB_FRAME);
    s->cap_missed = (unsigned)d[PB_CAP_INC];
    s->fb_missed = (unsigned)d[PB_FB_INC];
    s->trims = (unsigned)d[PB_TRIMS];
    /* the peaks were reset by the first snapshot: what's in the last is the run's */
    s->play_min = z[PB_PMIN] >= 9999 ? -1 : (int)z[PB_PMIN];
    s->play_max = z[PB_PMIN] >= 9999 ? -1 : (int)z[PB_PMAX];
    s->cap_min = z[PB_CAP_MIN] >= BB_RING ? -1 : (int)(z[PB_CAP_MIN] / BB_FRAME);
    s->cap_max = z[PB_CAP_MIN] >= BB_RING ? -1 : (int)(z[PB_CAP_MAX] / BB_FRAME);
    uint64_t blocks = d[PB_BLOCKS], per = d[PB_PERIOD_SUM], busy = d[PB_BUSY_SUM];
    if (per) s->load_pct = 100.0 * (double)busy / (double)per;
    /* cycles a microsecond, from the engine's own block period: 32 frames at 48 kHz */
    if (blocks >= 2) s->mhz = (double)per / ((double)blocks * 32.0 / 48000.0) / 1e6;
    if (s->mhz > 0) s->busy_peak_us = z[PB_BUSY_MAX] / s->mhz, s->gap_peak_us = z[PB_PERIOD_MAX] / s->mhz;
    s->fb_hz = bb_fb_hz(z[PB_FB]);
    return 1;
}

uint64_t pr_bbm_lost(const PrBbm *b)
{
    return b->acc[PB_OUT_INC] + b->acc[PB_CAP_INC] + b->acc[PB_FB_INC] + b->acc[PB_CAP_DROP_EVENTS];
}

/* the losses by time t: at the last read at or before it (0 before the first) */
static uint64_t lost_at(const double *rt, const uint64_t *lost, int n, double t)
{
    uint64_t v = 0;
    for (int i = 0; i < n && rt[i] <= t; i++) v = lost[i];
    return v;
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

int pr_bbm_order(const double *rt, const uint64_t *lost, int n, const double *start, int m, int *before, int *after, int *none)
{
    const double win = 0.3;
    *before = *after = *none = 0;
    if (m <= 0 || n < 2) return 0;
    double *s = malloc(sizeof *s * (size_t)m);
    if (!s) return 0;
    memcpy(s, start, sizeof *s * (size_t)m);
    qsort(s, (size_t)m, sizeof *s, cmp_d);
    int drops = 0;
    for (int i = 0; i < m;) {
        double t = s[i];
        int j = i + 1;
        while (j < m && s[j] - s[j - 1] <= win) j++; /* one dropout: an xrun and the stall that came with it */
        i = j;
        /* (not when the reads don't cover it) */
        if (t - win < rt[0] || t + win > rt[n - 1]) continue;
        drops++;
        uint64_t a = lost_at(rt, lost, n, t - win), b = lost_at(rt, lost, n, t), c = lost_at(rt, lost, n, t + win);
        if (b > a) (*before)++;
        else if (c > b) (*after)++;
        else (*none)++;
    }
    free(s);
    return drops;
}

uint64_t pr_bbm_alone(const double *rt, const uint64_t *v, int n, const double *start, int m)
{
    const double win = 0.3;
    uint64_t sum = 0;
    for (int i = 1; i < n; i++) {
        if (v[i] <= v[i - 1]) continue;
        int near = 0;
        for (int j = 0; j < m && !near; j++) near = start[j] >= rt[i - 1] - win && start[j] <= rt[i] + win;
        if (!near) sum += v[i] - v[i - 1];
    }
    return sum;
}

void pr_bbm_text(PrBuf *out, const PrBbm *b)
{
    if (!b->state) return;
    PrBbmSum s;
    if (b->state < 0 || !pr_bbm_sum(b, &s)) {
        pr_printf(out, "   the bluebox's own counters: %s\n", *b->why ? b->why : "not read");
        return;
    }
    pr_printf(out, "   the bluebox's own counters (%d reads over %.1f s; up %.0f s, %u connections):\n", b->n, s.secs, b->last[PB_TICK] / 1000.0, b->last[PB_CONNECTS]);
    pr_printf(out, "     playback ring: %d to %d frames sampled", b->play_lo, b->play_hi);
    if (s.play_min >= 0) pr_printf(out, ", low/high %d/%d", s.play_min, s.play_max);
    pr_printf(out, "; packets dropped (ring full) %u; packets the Brick didn't send %u", s.out_drops, s.out_missed);
    if (b->skips_alone > 0) pr_printf(out, " (%ld away from any dropout: a click each, ~1 ms of silence, that no xrun shows)", b->skips_alone);
    pr_printf(out, "; blocks played silent %u\n", s.silent);
    pr_printf(out, "     capture ring: %d to %d frames sampled", b->cap_lo, b->cap_hi);
    if (s.cap_min >= 0) pr_printf(out, ", low/high %d/%d", s.cap_min, s.cap_max);
    pr_printf(out, "; frames dropped (ring full) %u, packets missed %u, trims %u\n", s.cap_drop_frames, s.cap_missed, s.trims);
    pr_printf(out, "     feedback sent: %.3f to %.3f Hz, reads missed %u\n", b->fb_lo, b->fb_hi, s.fb_missed);
    if (s.mhz > 0)
        pr_printf(out, "     engine: load %.1f %%, busiest block %.0f us, longest gap between blocks %.0f us (of %.0f; ~%.0f MHz)\n", s.load_pct, s.busy_peak_us,
                  s.gap_peak_us, 32e6 / 48000, s.mhz);
    if (b->drops)
        pr_printf(out, "     the Brick's %d dropouts, against the losses: %d with packets already going missing in the 0.3 s before (the Brick's "
                       "driver not sending or collecting in time, or the USB), %d with losses only after (the Brick's audio thread first), %d with no loss\n",
                  b->drops, b->lost_before, b->lost_after, b->lost_none);
    pr_tune_text(out, &b->tune);
    if (*b->csv) pr_printf(out, "     timeline (every 0.1 s read, every dropout): %s\n", b->csv);
    if (*b->wcsv) pr_printf(out, "     its windows (one a line): %s\n", b->wcsv);
}

/* ---------------------------------------------------------------- the bluebox tuning test (0.7.5) */
/* the integrator limits the firmware has had: ±300 (official 1.5.2), ±40 (patch 1.1.4 on) */
static int integ_at_limit(int v) { return v == 40 || v == -40 || v == 300 || v == -300; }

void pr_tune_analyze(const PrTuneWin *w, int n, PrTune *t)
{
    memset(t, 0, sizeof *t);
    t->hold = t->settle_win = t->steady_lo = t->steady_hi = t->first_lo = t->first_hi = -1;
    if (n <= 0) return;
    t->nwin = n;
    t->first_lo = w[0].lo, t->first_hi = w[0].hi;
    t->integ_lo = t->integ_hi = w[0].integ;
    for (int i = 1; i < n; i++) {
        if (w[i].integ < t->integ_lo) t->integ_lo = w[i].integ;
        if (w[i].integ > t->integ_hi) t->integ_hi = w[i].integ;
    }
    /* the integrator held at a limit: 3 or more windows in a row at ±40 or ±300 */
    for (int i = 0; i < n;) {
        int j = i;
        while (j < n && w[j].integ == w[i].integ) j++;
        if (j - i >= 3 && integ_at_limit(w[i].integ)) t->integ_pinned += j - i;
        i = j;
    }
    if (n < 4) return;
    int *mid = malloc(sizeof *mid * (size_t)n);
    if (!mid) return;
    for (int i = 0; i < n; i++) mid[i] = (w[i].lo + w[i].hi) / 2;
    int h0 = n / 2, nh = n - h0;
    long sum = 0;
    for (int i = h0; i < n; i++) sum += mid[i];
    int hold = t->hold = (int)((sum + nh / 2) / nh);
    /* settled: from the first window after which every one is within the tolerance */
    int settle = -1;
    for (int i = n - 1; i >= 0 && abs(mid[i] - hold) <= PR_TUNE_TOL; i--) settle = i;
    t->settle_win = settle;
    int pre = settle >= 0 ? settle : n;
    for (int i = 0; i < pre; i++)
        if (abs(mid[i] - hold) > abs(t->start_dev)) t->start_dev = mid[i] - hold;
    /* overshoot: from the start's side, past hold to the other */
    int side = mid[0] > hold + PR_TUNE_TOL ? 1 : mid[0] < hold - PR_TUNE_TOL ? -1 : 0;
    if (side) {
        int i = 0;
        while (i < n && (mid[i] - hold) * side > 0) i++;
        for (; i < n; i++)
            if (-(mid[i] - hold) * side > t->overshoot) t->overshoot = -(mid[i] - hold) * side;
    }
    /* the steady part: settled, or (never settled) the second half */
    int s0 = settle >= 0 ? settle : h0, last = 0;
    double fs = 0;
    int fn = 0;
    t->steady_lo = w[s0].lo, t->steady_hi = w[s0].hi;
    for (int i = s0; i < n; i++) {
        if (w[i].lo < t->steady_lo) t->steady_lo = w[i].lo;
        if (w[i].hi > t->steady_hi) t->steady_hi = w[i].hi;
        if (w[i].hi - w[i].lo > t->spread) t->spread = w[i].hi - w[i].lo;
        int d = mid[i] - hold, sg = d > PR_TUNE_TOL ? 1 : d < -PR_TUNE_TOL ? -1 : 0;
        if (sg && last && sg != last) t->crossings++;
        if (sg) last = sg;
        if (w[i].fb > 0) fs += w[i].fb, fn++;
    }
    if (fn) t->fb_hz = fs / fn, t->ppm = (t->fb_hz / 48000.0 - 1.0) * 1e6;
    free(mid);
}

void pr_tune_text(PrBuf *out, const PrTune *t)
{
    if (!t->nwin) return;
    pr_printf(out, "     its 1.6 s windows (%d): ", t->nwin);
    if (t->hold < 0) { pr_printf(out, "too few to say where the ring is held\n"); return; }
    pr_printf(out, "ring held at %d frames; first window %d-%d", t->hold, t->first_lo, t->first_hi);
    if (t->settle_win >= 0) pr_printf(out, ", settled after %d (%.1f s)", t->settle_win, t->settle_win * PR_TUNE_WIN_S);
    else pr_printf(out, ", NEVER settled (within %d frames)", PR_TUNE_TOL);
    if (t->start_dev) pr_printf(out, ", furthest off %+d", t->start_dev);
    if (t->overshoot) pr_printf(out, ", overshoot %d", t->overshoot);
    pr_printf(out, "\n       steady: %d to %d frames, widest window %d, crossings %d; integrator %d to %d%s", t->steady_lo, t->steady_hi, t->spread, t->crossings,
              t->integ_lo, t->integ_hi, t->integ_pinned ? "" : "\n");
    if (t->integ_pinned) pr_printf(out, " (AT ITS LIMIT for %d windows)\n", t->integ_pinned);
    if (t->fb_hz > 0) pr_printf(out, "       feedback %.2f Hz: its clock %+.0f ppm against USB's\n", t->fb_hz, t->ppm);
}
