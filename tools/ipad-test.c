/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Brick on an iPad, tested from the Brick alone (no SSH, no screen): run by the SD card's
 * "iPad USB ..." launchers after brick-usb-device.sh has set the bottom port up. It waits for the
 * iPad to take the port, then for SECS seconds:
 *
 *   record   plays a 440 Hz tone with a click each second into the USBHost card (the iPad records it)
 *   sample   records what the iPad plays from the USBHost card into ipad-sample.wav in OUTDIR, which
 *            the iPad's Files app opens
 *   midi     (and with either of the above) sends C, E, G notes to the iPad every 2 seconds on the
 *            Brick MIDI port and logs every MIDI byte the iPad sends
 *
 *   ipad-test record|sample|midi SECS OUTDIR
 *
 * Everything goes to stdout, which the launcher keeps as ipad-test.log beside itself. ALSA through
 * libasound, loaded at run time as brickio's duplex does (the firmware's own copy). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define RATE 48000
#define CH 2

static double t0;
static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&log_lock);
    printf("[%6.1f] ", now_s() - t0);
    vprintf(fmt, ap);
    putchar('\n');
    fflush(stdout);
    fsync(fileno(stdout)); /* on the card at once: a Brick restarted by its power button keeps the log */
    pthread_mutex_unlock(&log_lock);
    va_end(ap);
}

/* ------------------------------------------------------------------ the port */
static int read_line(const char *path, char *out, size_t n)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = fgets(out, (int)n, f) != NULL;
    fclose(f);
    if (ok) out[strcspn(out, "\r\n")] = 0;
    return ok;
}

static void udc_state(char *state, size_t n, char *speed, size_t m)
{
    state[0] = speed[0] = 0;
    DIR *d = opendir("/sys/class/udc");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[256];
        snprintf(p, sizeof p, "/sys/class/udc/%s/state", e->d_name);
        read_line(p, state, n);
        snprintf(p, sizeof p, "/sys/class/udc/%s/current_speed", e->d_name);
        read_line(p, speed, m);
        break;
    }
    if (d) closedir(d);
}

/* until the iPad has configured the port: 1, or 0 after secs */
static int wait_configured(int secs)
{
    char st[64], sp[64], last[64] = "";
    for (double end = now_s() + secs; now_s() < end; usleep(250000)) {
        udc_state(st, sizeof st, sp, sizeof sp);
        if (strcmp(st, last)) say("port: %s%s%s", st[0] ? st : "(no state)", sp[0] ? ", " : "", sp), snprintf(last, sizeof last, "%s", st);
        if (!strcmp(st, "configured")) return 1;
    }
    return 0;
}

/* the ALSA card whose id is name ("[Brick  ]" in /proc/asound/cards), or -1 */
static int card_by_id(const char *name)
{
    FILE *f = fopen("/proc/asound/cards", "r");
    char l[256];
    int card = -1;
    while (f && fgets(l, sizeof l, f)) {
        int c;
        char id[64];
        if (sscanf(l, " %d [%63[^] ]", &c, id) == 2 && !strcmp(id, name)) { card = c; break; }
    }
    if (f) fclose(f);
    return card;
}

/* ------------------------------------------------------------------ MIDI */
static volatile int midi_run = 1;

static void *midi_thread(void *arg)
{
    (void)arg;
    int card = -1;
    for (int i = 0; i < 20 && (card = card_by_id("Brick")) < 0; i++) usleep(250000);
    if (card < 0) { say("MIDI: no Brick card on the Brick's side (is usb_f_midi_bk loaded?)"); return NULL; }
    char path[64];
    snprintf(path, sizeof path, "/dev/snd/midiC%dD0", card);
    int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { say("MIDI: can't open %s: %s", path, strerror(errno)); return NULL; }
    say("MIDI: %s open, sending C E G every 2 s to the iPad, logging what it sends", path);
    static const uint8_t notes[3] = {60, 64, 67};
    double next = now_s() + 1, off_at = 0;
    int k = 0, playing = -1;
    long got = 0, clocks = 0, sent = 0;
    double last_clock_report = now_s();
    while (midi_run) {
        double t = now_s();
        if (playing >= 0 && t >= off_at) {
            uint8_t m[3] = {0x80, (uint8_t)playing, 0};
            if (write(fd, m, 3) != 3) say("MIDI: note off not sent: %s", strerror(errno));
            playing = -1;
        }
        if (t >= next) {
            uint8_t n = notes[k++ % 3], m[3] = {0x90, n, 100};
            if (write(fd, m, 3) == 3) sent++, playing = n, off_at = t + 0.5;
            else say("MIDI: note on not sent: %s (the iPad not listening yet?)", strerror(errno));
            next = t + 2;
        }
        uint8_t b[256];
        ssize_t r = read(fd, b, sizeof b);
        if (r > 0) {
            char hex[3 * 64 + 1] = "";
            int shown = 0;
            for (ssize_t i = 0; i < r; i++) {
                got++;
                if (b[i] == 0xF8) { clocks++; continue; } /* clock: counted, not listed */
                if (shown < 64) snprintf(hex + 3 * shown, 4, "%02x ", b[i]), shown++;
            }
            if (shown) say("MIDI from the iPad: %s", hex);
        }
        if (clocks && t - last_clock_report >= 5) {
            say("MIDI clock from the iPad: %ld ticks in the last %.0f s (%.1f BPM)", clocks, t - last_clock_report, clocks / 24.0 / (t - last_clock_report) * 60);
            clocks = 0, last_clock_report = t;
        }
        usleep(2000);
    }
    if (playing >= 0) { uint8_t m[3] = {0x80, (uint8_t)playing, 0}; ssize_t w = write(fd, m, 3); (void)w; }
    close(fd);
    say("MIDI: %ld notes sent, %ld bytes received", sent, got);
    return NULL;
}

/* ------------------------------------------------------------------ audio (libasound) */
typedef struct snd_pcm snd_pcm_t;
static struct {
    int (*open)(snd_pcm_t **, const char *, int, int);
    int (*set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
    long (*writei)(snd_pcm_t *, const void *, unsigned long);
    long (*readi)(snd_pcm_t *, void *, unsigned long);
    int (*recover)(snd_pcm_t *, int, int);
    int (*drain)(snd_pcm_t *);
    int (*close)(snd_pcm_t *);
    const char *(*strerror)(int);
} A;
enum { PCM_PLAYBACK = 0, PCM_CAPTURE = 1, FMT_S16_LE = 2, ACCESS_RW_INTERLEAVED = 3 };

static int load_alsa(void)
{
    void *l = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!l) { say("audio: no libasound.so.2 (%s)", dlerror()); return -1; }
#define S(f, n) if (!(*(void **)&A.f = dlsym(l, n))) { say("audio: libasound lacks %s", n); return -1; }
    S(open, "snd_pcm_open") S(set_params, "snd_pcm_set_params") S(writei, "snd_pcm_writei")
    S(readi, "snd_pcm_readi") S(recover, "snd_pcm_recover") S(drain, "snd_pcm_drain")
    S(close, "snd_pcm_close") S(strerror, "snd_strerror")
#undef S
    return 0;
}

static snd_pcm_t *open_host(int capture)
{
    int card = -1;
    for (int i = 0; i < 20 && (card = card_by_id("USBHost")) < 0; i++) usleep(250000);
    if (card < 0) { say("audio: no USBHost card on the Brick's side (is usb_f_uac2_bk loaded?)"); return NULL; }
    char dev[32];
    snprintf(dev, sizeof dev, "plughw:%d", card);
    snd_pcm_t *p = NULL;
    int e = A.open(&p, dev, capture ? PCM_CAPTURE : PCM_PLAYBACK, 0);
    if (e < 0) { say("audio: can't open %s: %s", dev, A.strerror(e)); return NULL; }
    e = A.set_params(p, FMT_S16_LE, ACCESS_RW_INTERLEAVED, CH, RATE, 1, 100000);
    if (e < 0) { say("audio: %s won't take 48 kHz stereo: %s", dev, A.strerror(e)); A.close(p); return NULL; }
    say("audio: %s open for %s, 48 kHz stereo", dev, capture ? "capture (from the iPad)" : "playback (to the iPad)");
    return p;
}

static void play_tone(int secs)
{
    snd_pcm_t *p = open_host(0);
    if (!p) return;
    int16_t buf[480 * CH]; /* 10 ms */
    long frame = 0, xruns = 0, total = (long)secs * RATE;
    double ph = 0;
    while (frame < total) {
        for (int i = 0; i < 480; i++, frame++) {
            long in_sec = frame % RATE;
            double s = 0.25 * sin(ph); /* -12 dB */
            ph += 2 * M_PI * 440.0 / RATE;
            if (ph > 2 * M_PI) ph -= 2 * M_PI;
            if (in_sec < 960) s = 0.5 * sin(2 * M_PI * 1000.0 * (double)in_sec / RATE); /* a 20 ms click each second */
            buf[i * CH] = buf[i * CH + 1] = (int16_t)(s * 32767);
        }
        long w = A.writei(p, buf, 480);
        if (w < 0) {
            xruns++;
            if (A.recover(p, (int)w, 1) < 0) { say("audio: playback failed: %s", A.strerror((int)w)); break; }
        }
        if (frame % (RATE * 10) < 480) say("audio: %ld s played to the iPad, %ld underruns", frame / RATE, xruns);
    }
    A.drain(p);
    A.close(p);
    say("audio: tone done, %ld underruns in all", xruns);
}

static void put32(FILE *f, uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; fwrite(b, 1, 4, f); }
static void put16(FILE *f, uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; fwrite(b, 1, 2, f); }

static void record_wav(int secs, const char *dir)
{
    snd_pcm_t *p = open_host(1);
    if (!p) return;
    char path[512];
    snprintf(path, sizeof path, "%s/ipad-sample.wav", dir);
    FILE *f = fopen(path, "wb");
    if (!f) { say("audio: can't write %s: %s", path, strerror(errno)); A.close(p); return; }
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16), put16(f, 1), put16(f, CH), put32(f, RATE), put32(f, RATE * CH * 2), put16(f, CH * 2), put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    int16_t buf[480 * CH];
    long frames = 0, xruns = 0, total = (long)secs * RATE;
    int peak = 0;
    while (frames < total) {
        long r = A.readi(p, buf, 480);
        if (r < 0) {
            xruns++;
            if (A.recover(p, (int)r, 1) < 0) { say("audio: capture failed: %s", A.strerror((int)r)); break; }
            continue;
        }
        fwrite(buf, (size_t)r * CH * 2, 1, f);
        for (long i = 0; i < r * CH; i++) { int a = abs(buf[i]); if (a > peak) peak = a; }
        long before = frames;
        frames += r;
        if (frames / RATE != before / RATE && (frames / RATE) % 5 == 0) {
            say("audio: %ld s from the iPad, peak %.1f dBFS%s, %ld overruns", frames / RATE, peak ? 20 * log10(peak / 32768.0) : -99.0,
                peak ? "" : " (silence: is the iPad playing to Brick?)", xruns);
            peak = 0;
        }
    }
    uint32_t data = (uint32_t)(frames * CH * 2);
    fseek(f, 4, SEEK_SET), put32(f, 36 + data);
    fseek(f, 40, SEEK_SET), put32(f, data);
    fclose(f);
    A.close(p);
    say("audio: %s written (%.1f s), %ld overruns", path, (double)frames / RATE, xruns);
}

int main(int argc, char **argv)
{
    t0 = now_s();
    if (argc < 4) { fprintf(stderr, "ipad-test record|sample|midi SECS OUTDIR\n"); return 2; }
    const char *mode = argv[1], *dir = argv[3];
    int secs = atoi(argv[2]);
    if (secs < 5) secs = 5;
    if (secs > 600) secs = 600;
    int audio = !strcmp(mode, "record") ? 1 : !strcmp(mode, "sample") ? 2 : 0;
    say("ipad-test %s, %d s", mode, secs);
    say("waiting up to 45 s for the iPad to take the port (plug it into this port now if it isn't)");
    if (!wait_configured(45)) {
        say("the iPad never configured the port: try the Brick's other USB-C port, another cable, or the camera adapter with power");
        return 1;
    }
    pthread_t mt;
    int have_midi = pthread_create(&mt, NULL, midi_thread, NULL) == 0;
    if (audio && load_alsa() == 0) {
        if (audio == 1) play_tone(secs);
        else record_wav(secs, dir);
    }
    else
        for (double end = now_s() + secs; now_s() < end;) sleep(1);
    midi_run = 0;
    if (have_midi) pthread_join(mt, NULL);
    char st[64], sp[64];
    udc_state(st, sizeof st, sp, sizeof sp);
    say("done; port %s", st);
    return 0;
}
