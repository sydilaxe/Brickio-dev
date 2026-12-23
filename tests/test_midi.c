/* SPDX-License-Identifier: GPL-3.0-or-later */
/* midi.c, fed through a FIFO standing in for a raw MIDI port: messages come out of midi_poll (running
 * status, real-time bytes in the middle of a message), the raw tap sees every byte as read, and the
 * SysEx hook gets the link's position message whole; a port plugged in later is found at once (the
 * directory watched). Then out through a pseudo-terminal standing in for a slow port: what it can't take
 * at once waits and goes in order, whole messages only, clock bytes ahead of the rest. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "../src/linkpos.h"
#include "../src/midi.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static atomic_int raw_bytes, sysex_ok;
static void raw(int dev, const uint8_t *b, int n, uint64_t t, void *ud) { (void)dev, (void)b, (void)t, (void)ud; atomic_fetch_add(&raw_bytes, n); }
static void sysex(int dev, const uint8_t *m, int n, uint64_t t, void *ud)
{
    (void)dev, (void)t, (void)ud;
    double h, bpm;
    int pl;
    if (linkpos_decode(m, n, &h, &bpm, &pl) && h == 12.5 && bpm > 123.45 && bpm < 123.46 && pl == 1) atomic_store(&sysex_ok, 1);
}
static void nap(int ms) { struct timespec ts = {0, ms * 1000000L}; nanosleep(&ts, NULL); }

int main(void)
{
    char dir[] = "/tmp/brickio-midiXXXXXX", path[64], glob_pat[64], path2[64];
    if (!mkdtemp(dir)) return 1;
    snprintf(path, sizeof path, "%s/midiC9D0", dir);
    snprintf(path2, sizeof path2, "%s/midiC9D1", dir);
    snprintf(glob_pat, sizeof glob_pat, "%s/midiC9D*", dir);
    if (mkfifo(path, 0600)) { printf("no FIFO: skipped\n"); return 0; }
    midi_set_priority(40); /* real time where allowed: the reader works either way */
    midi_set_raw(raw, NULL);
    midi_set_sysex(sysex, NULL);
    midi_start(glob_pat, NULL);
    for (int i = 0; i < 50 && !midi_count(); i++) nap(20);
    CHECK(midi_count() == 1, "the port opened (%d)", midi_count());
    int w = open(path, O_WRONLY | O_NONBLOCK);
    uint8_t pos[LINKPOS_LEN];
    linkpos_encode(pos, sizeof pos, 12.5, 123.456, 1);
    /* note on, a clock tick in the middle of a CC, the CC's second byte, running status, then the position */
    const uint8_t a[] = {0x90, 60, 100, 0xb1, 7, 0xf8, 64, 8, 32};
    if (w < 0 || write(w, a, sizeof a) != (ssize_t)sizeof a || write(w, pos, sizeof pos) != (ssize_t)sizeof pos) { printf("write failed\n"); return 1; }
    MidiEv ev[16];
    int n = 0;
    for (int i = 0; i < 50 && n < 4; i++) { nap(20); n += midi_poll(ev + n, 16 - n); }
    CHECK(n == 4, "four messages (%d)", n);
    if (n == 4) {
        CHECK(ev[0].type == MIDI_NOTE && ev[0].num == 60 && ev[0].val == 100, "note on 60");
        CHECK(ev[1].type == MIDI_CLOCK, "the clock tick, as it came, in the middle of the CC");
        CHECK(ev[2].type == MIDI_CC && ev[2].ch == 1 && ev[2].num == 7 && ev[2].val == 64, "CC 7 = 64 on channel 2");
        CHECK(ev[3].type == MIDI_CC && ev[3].num == 8 && ev[3].val == 32, "running status: CC 8 = 32");
        CHECK(ev[0].t_ns > 0, "stamped with the time");
    }
    /* the audio thread's take (midi_poll_block): only what arrived in the block's stretch, each on its frame */
    {
        const uint8_t on[] = {0x90, 64, 90};
        if (write(w, on, sizeof on) != (ssize_t)sizeof on) printf("write failed\n");
        nap(100);
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec, sec = 1000000000ull;
        MidiEv be[4];
        int at[4];
        const double npf = 1e9 / 1000; /* a block of 1000 frames a second long, to place it coarsely */
        CHECK(midi_poll_block(be, at, 4, now - 3 * sec, npf, 1000) == 0, "a block that ended before it came: nothing");
        int got = midi_poll_block(be, at, 4, now - sec, npf, 1000);
        CHECK(got == 1 && be[0].num == 64, "the block it came in: the note (%d)", got);
        if (got == 1) {
            int want = (int)((be[0].t_ns - (now - sec)) / 1000000);
            CHECK(at[0] == want && at[0] > 800, "on its own frame (%d, %d)", at[0], want);
        }
        CHECK(midi_poll(be, 4) == 0, "and taken: nothing left");
    }
    for (int i = 0; i < 50 && !atomic_load(&sysex_ok); i++) nap(20);
    CHECK(atomic_load(&sysex_ok), "the SysEx hook got the link position whole");
    CHECK(atomic_load(&raw_bytes) == (int)(sizeof a + sizeof pos + 3), "the raw tap saw every byte (%d; the block's note too)", atomic_load(&raw_bytes));
    /* a second port plugged in: found by the watch, well inside the two-second look */
    nap(300); /* (past the first look's own retry) */
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    unsigned gen = midi_ports_gen();
    mkfifo(path2, 0600);
    int found = 0;
    for (int i = 0; i < 100 && !found; i++) { nap(10); found = midi_count() == 2; }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    CHECK(found && ms < 700, "a port plugged in found at once (%.0f ms)", ms);
    CHECK(midi_ports_gen() == gen, "a port added at the end renumbers nothing");
    char pn[48];
    CHECK(midi_port_name(0, pn, sizeof pn) && *pn && !midi_port_name(5, pn, sizeof pn), "port names");
    close(w);
    midi_stop();
    midi_set_raw(NULL, NULL);
    midi_set_sysex(NULL, NULL);
    unlink(path), unlink(path2), rmdir(dir);

    /* ---- out, through a pseudo-terminal: it takes a few KB, then nothing until it is read */
    int m = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (m < 0 || grantpt(m) || unlockpt(m)) { printf("no pty: output skipped\n"); goto done; }
    {
        const char *slave = ptsname(m);
        int sfd = open(slave, O_RDWR | O_NOCTTY);
        struct termios tio;
        tcgetattr(sfd, &tio);
        cfmakeraw(&tio);
        tcsetattr(sfd, TCSANOW, &tio);
        midi_start(slave, NULL);
        for (int i = 0; i < 50 && !midi_count(); i++) nap(20);
        CHECK(midi_count() == 1, "the pty opened as a port");
        /* far more than it can take: notes, a clock byte every 10 */
        int sent_notes = 0, sent_clocks = 0, took_all = 1;
        for (int i = 0; i < 200000 && (took_all || i % 3000); i++) { /* (until it is full, and a little past) */
            uint8_t note[3] = {0x90, (uint8_t)(i % 128), (uint8_t)(1 + i % 127)};
            if (midi_send(note, 3) == 1) sent_notes++;
            else took_all = 0;
            if (i % 10 == 0) { const uint8_t ck = 0xf8; sent_clocks += midi_send(&ck, 1); }
        }
        CHECK(!took_all && midi_dropped() > 0, "a port that takes nothing more drops whole messages (%u dropped)", midi_dropped());
        CHECK(sent_notes > 1000, "what it could take, plus 4 KB waiting (%d notes)", sent_notes);
        /* read it all: what waited goes out as the port frees up (the reader writes it) */
        static uint8_t in[1 << 20];
        int got = 0, quiet = 0;
        while (quiet < 30 && got < (int)sizeof in) {
            ssize_t r = read(m, in + got, sizeof in - (size_t)got);
            if (r > 0) got += (int)r, quiet = 0;
            else nap(10), quiet++;
        }
        /* every note whole, in the order sent; every clock byte there */
        int notes = 0, clocks = 0, broken = 0;
        for (int i = 0; i < got; i++) {
            if (in[i] == 0xf8) { clocks++; continue; }
            if (in[i] != 0x90) { broken++; continue; }
            int a = -1, b = -1, j = i + 1;
            while (j < got && in[j] == 0xf8) clocks++, j++;
            if (j < got) a = in[j++];
            while (j < got && in[j] == 0xf8) clocks++, j++;
            if (j < got) b = in[j];
            if (a < 0 || b < 0 || a >= 0x80 || b >= 0x80) { broken++; continue; }
            notes++, i = j;
        }
        CHECK(!broken, "no message broken (%d)", broken);
        CHECK(notes == sent_notes, "every note taken came out (%d of %d)", notes, sent_notes);
        CHECK(clocks == sent_clocks, "every clock byte taken came out (%d of %d)", clocks, sent_clocks);
        /* the port goes (its far end closed): the others are renumbered, and the count says so */
        unsigned gen = midi_ports_gen();
        close(m);
        for (int i = 0; i < 100 && midi_count(); i++) nap(10);
        CHECK(!midi_count() && midi_ports_gen() != gen, "a port gone moves the port numbering's count on (%d left)", midi_count());
        midi_stop();
        close(sfd);
    }
done:
    /* 0.7.5: an interface's MIDI left alone, and taken again */
    midi_ignore("368e:0018", 1);
    CHECK(midi_ignored("368e:0018") && midi_ignored("368E:0018") && !midi_ignored("2367:000c"), "the bluebox's MIDI left alone");
    midi_ignore("368e:0018", 1);
    midi_ignore("368e:0018", 0);
    CHECK(!midi_ignored("368e:0018"), "and taken again");

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
