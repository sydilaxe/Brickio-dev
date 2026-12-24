/* SPDX-License-Identifier: GPL-3.0-or-later */
/* uaipad.h on a stand-in for /sys and /proc: when the row shows (the modules shipped, a device controller), what
 * the gadget is made of in each mode, another gadget (a clock link) let go of, the port's state, the card found,
 * the gadget taken away; and the taps: RECORD carries the app's output through the ring, SAMPLE the iPad's in. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/uaipad.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char R[128], KO[160];

static void mk(const char *path)
{
    char p[512];
    snprintf(p, sizeof p, "%s%s", R, path);
    for (char *q = p + strlen(R) + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    mkdir(p, 0755);
}
static void put(const char *path, const char *s)
{
    char p[512];
    snprintf(p, sizeof p, "%s%s", R, path);
    FILE *f = fopen(p, "w");
    if (f) fputs(s, f), fclose(f);
}
static const char *get(const char *path)
{
    static char b[4][256];
    static int k;
    char *o = b[k++ & 3], p[512];
    snprintf(p, sizeof p, "%s%s", R, path);
    o[0] = 0;
    FILE *f = fopen(p, "r");
    if (f) { size_t n = fread(o, 1, 255, f); o[n] = 0; fclose(f); }
    o[strcspn(o, "\n")] = 0;
    return o;
}
static int exists(const char *path)
{
    char p[512];
    struct stat st;
    snprintf(p, sizeof p, "%s%s", R, path);
    return lstat(p, &st) == 0;
}

#define G "/sys/kernel/config/usb_gadget/brickiodev"

int main(void)
{
    snprintf(R, sizeof R, "/tmp/brickio-uaipad-%d", (int)getpid());
    snprintf(KO, sizeof KO, "%s/app", R);
    mkdir(R, 0755);
    ui_root(R);
    char note[200];

    mk("/app");
    CHECK(!ui_available(KO), "nothing there: no row");
    put("/app/usb_f_uac2_bk.ko", "x");
    put("/app/usb_f_midi_bk.ko", "x");
    CHECK(!ui_available(KO), "the modules but no device controller: no row");
    mk("/sys/class/udc/5100000.udc-controller");
    put("/sys/class/udc/5100000.udc-controller/state", "not attached\n");
    mk("/sys/kernel/config/usb_gadget");
    CHECK(ui_available(KO), "the modules, a controller and configfs: the row");
    CHECK(ui_port() == 0, "off: the port not up");
    CHECK(ui_load(KO, note, sizeof note), "a stand-in loads nothing, and says fine");

    /* an app's clock link on the port: let go of */
    mk("/sys/kernel/config/usb_gadget/trimuilink");
    put("/sys/kernel/config/usb_gadget/trimuilink/UDC", "5100000.udc-controller\n");

    CHECK(ui_gadget_up(UI_RECORD, 48000, "Brick Pro", note, sizeof note), "RECORD up (%s)", note);
    CHECK(!*get("/sys/kernel/config/usb_gadget/trimuilink/UDC"), "the clock link let go of the port");
    CHECK(!strcmp(get(G "/UDC"), "5100000.udc-controller"), "bound to the controller");
    CHECK(!strcmp(get(G "/idVendor"), "0x1d6b") && !strcmp(get(G "/idProduct"), "0x0105"), "its identity");
    CHECK(!strcmp(get(G "/bDeviceClass"), "0xEF"), "a composite device (IAD)");
    CHECK(!strcmp(get(G "/strings/0x409/product"), "Brick Pro"), "named for the model");
    CHECK(!strcmp(get(G "/functions/uac2.x/p_chmask"), "3") && !strcmp(get(G "/functions/uac2.x/c_chmask"), "0"),
          "RECORD: to the iPad only");
    CHECK(!strcmp(get(G "/functions/uac2.x/p_srate"), "48000") && !strcmp(get(G "/functions/uac2.x/p_ssize"), "3"), "48 kHz, 24-bit");
    CHECK(!strcmp(get(G "/functions/uac2.x/p_volume_present"), "0"), "no volume control (no interrupt endpoint)");
    CHECK(exists(G "/configs/c.1/uac2.x") && exists(G "/configs/c.1/midi.x"), "audio and MIDI in the configuration");
    CHECK(!strcmp(get(G "/functions/midi.x/id"), "Brick") && !strcmp(get(G "/functions/midi.x/in_ports"), "1"), "the MIDI port");
    CHECK(ui_port() == 1, "up, waiting for the iPad");
    put("/sys/class/udc/5100000.udc-controller/state", "configured\n");
    CHECK(ui_port() == 2, "the iPad has it");

    /* SAMPLE at 44.1 kHz (an app at that rate), then a rate a host can't take: 48 kHz */
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf %s" G, R);
    if (system(cmd)) {}
    CHECK(ui_gadget_up(UI_SAMPLE, 44100, NULL, note, sizeof note), "SAMPLE up (%s)", note);
    CHECK(!strcmp(get(G "/functions/uac2.x/c_chmask"), "3") && !strcmp(get(G "/functions/uac2.x/p_chmask"), "0"), "SAMPLE: from the iPad only");
    CHECK(!strcmp(get(G "/functions/uac2.x/c_sync"), "adaptive"), "adaptive (no feedback endpoint)");
    CHECK(!strcmp(get(G "/functions/uac2.x/c_srate"), "44100"), "at the app's rate");
    CHECK(!strcmp(get(G "/strings/0x409/product"), "Brick"), "no model said: Brick");
    CHECK(ui_rate_for(32000) == 48000 && ui_rate_for(96000) == 96000, "rates a host takes");

    /* SAMPLE with more channels: what fits the port's 1024 bytes a millisecond */
    CHECK(ui_fit(2, 48000) == 3 && ui_fit(4, 48000) == 3 && ui_fit(8, 48000) == 2, "48 kHz: 4 at 24 bits, 8 at 16");
    CHECK(ui_fit(2, 96000) == 3 && ui_fit(4, 96000) == 2 && ui_fit(8, 96000) == 0, "96 kHz: 4 at 16 bits, no 8");
    CHECK(ui_set_channels(8, 96000) == 4 && ui_set_channels(8, 88200) == 4 && ui_set_channels(8, 44100) == 8, "fewer where 8 don't fit");
    static const struct { int ch; const char *mask, *bytes, *bcd; } MC[] = {{4, "15", "3", "0x0142"}, {8, "255", "2", "0x0182"}};
    for (int k = 0; k < 2; k++) {
        if (system(cmd)) {}
        ui_set_channels(MC[k].ch, 48000);
        CHECK(ui_gadget_up(UI_SAMPLE, 48000, NULL, note, sizeof note), "SAMPLE %d up (%s)", MC[k].ch, note);
        CHECK(!strcmp(get(G "/functions/uac2.x/c_chmask"), MC[k].mask) && !strcmp(get(G "/functions/uac2.x/c_ssize"), MC[k].bytes),
              "SAMPLE %d: its channels and bits", MC[k].ch);
        CHECK(!strcmp(get(G "/bcdDevice"), MC[k].bcd), "SAMPLE %d: a version of its own (%s)", MC[k].ch, get(G "/bcdDevice"));
    }
    for (int k = 0; k < 2; k++) {
        if (system(cmd)) {}
        ui_set_channels(MC[k].ch, 48000);
        CHECK(ui_gadget_up(UI_RECORD, 48000, NULL, note, sizeof note), "RECORD %d up (%s)", MC[k].ch, note);
        CHECK(!strcmp(get(G "/functions/uac2.x/p_chmask"), MC[k].mask) && !strcmp(get(G "/functions/uac2.x/p_ssize"), MC[k].bytes) &&
              !strcmp(get(G "/functions/uac2.x/c_chmask"), "0"), "RECORD %d: its channels and bits, one way", MC[k].ch);
        CHECK(!strcmp(get(G "/bcdDevice"), k ? "0x0181" : "0x0141"), "RECORD %d: a version of its own (%s)", MC[k].ch, get(G "/bcdDevice"));
    }
    ui_set_channels(2, 48000);

    /* the card on the Brick's side */
    mk("/proc/asound");
    put("/proc/asound/cards", " 0 [audiocodec     ]: audiocodec - audiocodec\n                      audiocodec\n"
                              " 1 [USBHost        ]: USBHost - USBHost\n                      USBHost 0\n"
                              " 2 [Brick          ]: MIDI Gadget - f_midi\n                      MIDI Gadget\n");
    CHECK(ui_card() == 1, "the USBHost card (%d)", ui_card());

    /* down: the links and function folders go (a stand-in's files keep the folders, so the links only) */
    ui_gadget_down();
    CHECK(!exists(G "/configs/c.1/uac2.x") && !exists(G "/configs/c.1/midi.x"), "taken away");
    CHECK(!*get(G "/UDC"), "unbound");

    /* the taps (no thread with a stand-in root: the ring alone). RECORD: the app's output into the ring */
    CHECK(ui_start(UI_RECORD, 48000), "RECORD tap");
    float out[256 * 2], back[256 * 2], in[256 * 2];
    uint64_t t = 1000000000ull;
    int heard = 0;
    for (int b = 0; b < 400; b++, t += 256ull * 1000000000ull / 48000) {
        for (int i = 0; i < 256; i++) out[2 * i] = out[2 * i + 1] = 0.5f * sinf((float)(b * 256 + i) * 0.05f);
        ui_out(out, 256, t);
        if (ar_pull(&ui_ring, back, 256, 256, t)) {
            float pk = 0;
            for (int i = 0; i < 512; i++) pk = fabsf(back[i]) > pk ? fabsf(back[i]) : pk;
            if (pk > 0.4f) heard++;
        }
    }
    CHECK(heard > 300, "RECORD: the app's output came through the ring (%d of 400 blocks)", heard);
    for (int i = 0; i < 512; i++) in[i] = 0.25f;
    CHECK(ui_in(in, 256, t, 1) == 1 && in[0] == 0.25f, "RECORD leaves the input alone");

    /* SAMPLE: the iPad's thread's pushes come out as the app's input */
    CHECK(ui_start(UI_SAMPLE, 48000), "SAMPLE tap");
    heard = 0;
    for (int b = 0; b < 400; b++, t += 256ull * 1000000000ull / 48000) {
        for (int i = 0; i < 256; i++) back[2 * i] = back[2 * i + 1] = 0.3f;
        ar_push(&ui_ring, back, 256, 2, 0, t);
        atomic_store(&ui_block, 256);
        memset(in, 0, sizeof in);
        if (ui_in(in, 256, t, 0) && fabsf(in[100] - 0.3f) < 0.01f) heard++;
        ui_out(out, 256, t); /* (SAMPLE: the output isn't pushed: the ring has one writer) */
    }
    CHECK(heard > 300, "SAMPLE: the iPad's audio is the app's input (%d of 400 blocks)", heard);
    ui_stop();
    CHECK(ui_in(in, 256, t, 0) == 0, "off: the input as it was");

    snprintf(cmd, sizeof cmd, "rm -rf %s", R);
    if (system(cmd)) {}
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
