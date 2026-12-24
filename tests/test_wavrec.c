/* wavrec: from the bar line to the frame, at once, called off, cut short, never over another file */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/wavrec.h"

/* (in place of the C library's: a card that takes what it is given, then can't keep it) */
static volatile int bad_card;
int fdatasync(int fd)
{
    (void)fd;
    return bad_card ? errno = EIO, -1 : 0;
}

static int16_t pcm[2 * 480];
static long at; /* frames pushed so far */
static double per_frame = 16. / 9600.; /* a bar of 16 steps every 9600 frames */

/* the left channel counts frames, the right is its opposite */
static void push(int blocks, int rate)
{
    for (; blocks > 0; blocks--) {
        for (int i = 0; i < 480; i++, at++) pcm[2 * i] = (int16_t)(at % 30000), pcm[2 * i + 1] = (int16_t) - (at % 30000);
        wr_push(pcm, 480, rate, at * per_frame, per_frame);
    }
}

/* and three tracks, of four lanes: the count, half of it, over full scale (and no number, once) */
static void push_tracks(int blocks)
{
    static float lane[4 * 480];
    for (; blocks > 0; blocks--) {
        for (int i = 0; i < 480; i++, at++) {
            int n = (int)(at % 30000);
            pcm[2 * i] = (int16_t)n, pcm[2 * i + 1] = (int16_t)-n;
            lane[4 * i] = n / 32768.f, lane[4 * i + 1] = -n / 32768.f, lane[4 * i + 2] = at & 1 ? 3.f : -3.f, lane[4 * i + 3] = 0.5f;
        }
        wr_push_tracks(pcm, lane, 4, 480, 48000, at * per_frame, per_frame);
    }
}

static void finish(char *msg, int n)
{
    wr_stop();
    for (int i = 0; i < 500; i++) {
        if (wr_poll(msg, n)) return;
        usleep(10000);
    }
    assert(!"it never ended");
}

static unsigned rd(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

/* the file: its frames, all of them there and in order from `from` */
static long check(const char *path, long from, unsigned rate)
{
    unsigned char h[44];
    int16_t f[2];
    FILE *w = fopen(path, "rb");
    assert(w && fread(h, 1, 44, w) == 44);
    assert(!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVEfmt ", 8) && !memcmp(h + 36, "data", 4));
    assert(rd(h + 24) == rate && rd(h + 4) == rd(h + 40) + 36);
    long n = 0;
    for (; fread(f, 4, 1, w) == 1; n++) assert(f[0] == (from + n) % 30000 && f[1] == -f[0]);
    fclose(w);
    assert(n * 4 == (long)rd(h + 40));
    return n;
}

/* a mono one: frame n of the recording is want(from + n) */
static long count_up(long n) { return n % 30000; }
static long count_down(long n) { return -(n % 30000); }
static long clipped(long n) { return n & 1 ? 32767 : -32768; }
static long silent(long n) { return n * 0; }
static long check_mono(const char *path, long from, long (*is)(long))
{
    unsigned char h[44];
    int16_t f;
    FILE *w = fopen(path, "rb");
    assert(w && fread(h, 1, 44, w) == 44 && !memcmp(h + 8, "WAVEfmt ", 8));
    assert(h[22] == 1 && h[32] == 2 && rd(h + 24) == 48000 && rd(h + 28) == 96000 && rd(h + 4) == rd(h + 40) + 36);
    long n = 0;
    for (; fread(&f, 2, 1, w) == 1; n++) assert(f == is(from + n));
    fclose(w);
    assert(n * 2 == (long)rd(h + 40));
    return n;
}

int main(void)
{
    char dir[] = "build/wavrec-XXXXXX", p[128], msg[256];
    assert(mkdtemp(dir));

    push(3, 48000);
    assert(wr_state() == WR_OFF);
    assert(wr_start(dir, "APP", 16) && wr_state() == WR_ARMED && !wr_start(dir, "APP", 16));
    push(47, 48000); /* the line is at frame 9600: block 20 */
    assert(wr_state() == WR_ON);
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/APP_001.wav", dir);
    assert(check(p, 9600, 48000) == at - 9600 && strstr(msg, "SAVED"));

    /* a line inside a block, and another tempo */
    per_frame = 16. / 7001.;
    assert(wr_start(dir, "APP", 16));
    long line = (long)ceil(at / 7001.) * 7001;
    push(40, 44100);
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/APP_002.wav", dir);
    assert(check(p, line, 44100) == at - line);

    /* no bar: from the first frame, music or not */
    long from = at;
    per_frame = 0.;
    assert(wr_start(dir, "FX", 0));
    push(10, 48000);
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/FX_001.wav", dir);
    assert(check(p, from, 48000) == 4800);

    /* stopped, it waits; called off, there is no file */
    assert(wr_start(dir, "APP", 16));
    push(10, 48000);
    assert(wr_state() == WR_ARMED);
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/APP_003.wav", dir);
    assert(access(p, F_OK) && strstr(msg, "CALLED OFF"));

    /* the rate changes: that is the end of it; closing waits for the file */
    from = at;
    assert(wr_start(dir, "APP", 0));
    push(5, 48000), push(5, 44100);
    wr_close();
    assert(wr_state() == WR_OFF && check(p, from, 48000) == 2400);

    /* the card fails as the file is brought up to date, some seconds in: it ends by itself, and says so */
    bad_card = 1;
    assert(wr_start(dir, "BAD", 0));
    push(40, 48000);
    int ended = 0;
    for (int i = 0; i < 500 && !(ended = wr_poll(msg, sizeof msg)); i++) usleep(10000);
    assert(ended && wr_state() == WR_OFF && strstr(msg, "COULD NOT WRITE"));
    bad_card = 0;

    /* tracks: a file each beside the mix, begun on the same frame and as long; round the ring's end too */
    static const char *const names[] = {"KICK", "SNARE", "HAT"};
    assert(!wr_track_count());
    wr_tracks(names, 3);
    snprintf(p, sizeof p, "%s/TRK_001_SNARE.wav", dir); /* one is there from before: its number isn't used at all */
    FILE *old = fopen(p, "wb");
    assert(old && fputs("old", old) >= 0 && !fclose(old));
    per_frame = 16. / 7001.;
    assert(wr_start(dir, "TRK", 16) && wr_track_count() == 3);
    line = (long)ceil(at / 7001.) * 7001;
    for (int i = 0; i < 70; i++) push_tracks(10), usleep(10000);
    finish(msg, sizeof msg);
    assert(!wr_track_count() && strstr(msg, "TRK_002.wav + 3 TRACKS"));
    long len = at - line;
    assert(len > 1 << 18);
    snprintf(p, sizeof p, "%s/TRK_002.wav", dir), assert(check(p, line, 48000) == len);
    snprintf(p, sizeof p, "%s/TRK_002_KICK.wav", dir), assert(check_mono(p, line, count_up) == len);
    snprintf(p, sizeof p, "%s/TRK_002_SNARE.wav", dir), assert(check_mono(p, line, count_down) == len);
    snprintf(p, sizeof p, "%s/TRK_002_HAT.wav", dir), assert(check_mono(p, line, clipped) == len);
    snprintf(p, sizeof p, "%s/TRK_001.wav", dir), assert(access(p, F_OK));
    snprintf(p, sizeof p, "%s/TRK_001_KICK.wav", dir), assert(access(p, F_OK));
    snprintf(p, sizeof p, "%s/TRK_001_SNARE.wav", dir), assert(!unlink(p));

    /* pushed without them they are silent; changing the list leaves the one under way alone; called off, no files */
    from = at;
    assert(wr_start(dir, "TRK", 0));
    wr_tracks(NULL, 0);
    push(10, 48000);
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/TRK_001_HAT.wav", dir), assert(check_mono(p, from, silent) == 4800);
    wr_tracks(names, 3);
    assert(wr_start(dir, "OFF", 16));
    finish(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/OFF_001.wav", dir), assert(access(p, F_OK));
    snprintf(p, sizeof p, "%s/OFF_001_KICK.wav", dir), assert(access(p, F_OK));
    wr_tracks(NULL, 0);

    /* nowhere to write */
    assert(!wr_start("/proc/none", "APP", 0) && wr_state() == WR_OFF);

    snprintf(p, sizeof p, "rm -rf %s", dir);
    assert(!system(p));
    puts("wavrec: ok");
    return 0;
}
