/* SPDX-License-Identifier: GPL-3.0-or-later */
/* kdrv.c on a stand-in for /sys/bus/usb/drivers: what it writes to unbind and bind, that an interface the
 * new driver doesn't take goes back to the built-in one, and the refusals (not loaded, no file). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/kdrv.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char R[128];
#define D "/sys/bus/usb/drivers/"

static void mk(const char *path)
{
    char p[256];
    snprintf(p, sizeof p, "%s%s", R, path);
    for (char *q = p + strlen(R) + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    mkdir(p, 0755);
}

static void put(const char *path, const char *s)
{
    char p[256];
    snprintf(p, sizeof p, "%s%s", R, path);
    FILE *f = fopen(p, "w");
    if (f) fputs(s, f), fclose(f);
}

static const char *get(const char *path)
{
    static char b[2][256];
    static int k;
    char *o = b[k++ & 1], p[256];
    snprintf(p, sizeof p, "%s%s", R, path);
    o[0] = 0;
    FILE *f = fopen(p, "r");
    if (f) { size_t n = fread(o, 1, 255, f); o[n] = 0; fclose(f); }
    return o;
}

static char filter_saw[64];
static int keep_bluebox(const char *key)
{
    snprintf(filter_saw, sizeof filter_saw, "%s", key);
    return strcmp(key, "2ab6:0001") != 0;
}

static void bus(void)
{
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s/sys", R);
    if (system(cmd)) {}
    /* an interface's control and streaming interfaces under the built-in driver */
    mk(D "snd-usb-audio/1-1:1.0");
    mk(D "snd-usb-audio/1-1:1.1");
    put(D "snd-usb-audio/unbind", "");
    put(D "snd-usb-audio/bind", "");
    put(D "snd-usb-audio/uevent", "");
}

int main(void)
{
    snprintf(R, sizeof R, "/tmp/brickio-kdrv-%d", (int)getpid());
    mkdir(R, 0755);
    kd_root(R);

    bus();
    CHECK(!kd_loaded() && kd_take() == -1, "not loaded: nothing moved");
    CHECK(kd_load(NULL) < 0, "a stand-in root loads nothing (%s)", kd_note());

    /* loaded, and taking both: the new driver's folder holds them after bind */
    mk(D "snd-usb-audio-bk");
    put(D "snd-usb-audio-bk/bind", "");
    CHECK(kd_load(NULL) == 0 && strstr(kd_note(), "already"), "loaded already: left as it is (%s)", kd_note());
    mk(D "snd-usb-audio-bk/1-1:1.0"); /* (what the kernel does on bind) */
    mk(D "snd-usb-audio-bk/1-1:1.1");
    int n = kd_take();
    CHECK(n == 2, "both interfaces moved (%d: %s)", n, kd_note());
    const char *u = get(D "snd-usb-audio/unbind");
    CHECK(strstr(u, "1-1:1.0") && strstr(u, "1-1:1.1"), "both unbound from the built-in driver (%s)", u);
    const char *b = get(D "snd-usb-audio-bk/bind");
    CHECK(strstr(b, "1-1:1.0") && strstr(b, "1-1:1.1"), "both bound to the new one (%s)", b);
    CHECK(!strcmp(get(D "snd-usb-audio/bind"), ""), "nothing given back");

    /* the new driver refuses them: back to the built-in one, never left with none */
    bus();
    mk(D "snd-usb-audio-bk");
    put(D "snd-usb-audio-bk/bind", "");
    n = kd_take();
    CHECK(n == 0, "none moved (%d)", n);
    b = get(D "snd-usb-audio/bind");
    CHECK(strstr(b, "1-1:1.0") && strstr(b, "1-1:1.1"), "both given back (%s)", b);
    CHECK(strstr(kd_note(), "given back") != NULL, "the note says so (%s)", kd_note());

    /* per device (0.7): one the filter keeps on the built-in driver isn't touched */
    bus();
    mk(D "snd-usb-audio-bk");
    put(D "snd-usb-audio-bk/bind", "");
    mk("/sys/bus/usb/devices/1-1");
    put("/sys/bus/usb/devices/1-1/idVendor", "2ab6\n");
    put("/sys/bus/usb/devices/1-1/idProduct", "0001\n");
    kd_filter(keep_bluebox);
    n = kd_take();
    CHECK(n == 0 && !strcmp(get(D "snd-usb-audio/unbind"), "") && !strcmp(get(D "snd-usb-audio-bk/bind"), ""),
          "kept on the built-in driver: not unbound (%d: %s)", n, kd_note());
    CHECK(strstr(kd_note(), "kept on the built-in") != NULL && strstr(filter_saw, "2ab6:0001"), "the note says so, by its key (%s; %s)", kd_note(), filter_saw);
    kd_filter(NULL);

    /* nothing under the built-in driver (all moved already): nothing to do */
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s" D "snd-usb-audio/1-1:1.*", R);
    if (system(cmd)) {}
    CHECK(kd_take() == 0, "nothing left to move");

    /* and back (the probe comparing the two): from the new driver to the built-in one */
    put(D "snd-usb-audio/bind", "");
    put(D "snd-usb-audio-bk/unbind", "");
    mk(D "snd-usb-audio-bk/1-1:1.0");
    mk(D "snd-usb-audio/1-1:1.0"); /* (the kernel, on bind) */
    n = kd_give_back();
    CHECK(n == 1 && strstr(get(D "snd-usb-audio-bk/unbind"), "1-1:1.0") && strstr(get(D "snd-usb-audio/bind"), "1-1:1.0"),
          "given back to the built-in driver (%d: %s)", n, kd_note());

    /* given back per device (0.7.5): an app set to the newer driver for some interfaces leaves the others' going
     * back; the one the filter wants on the newer driver stays there */
    snprintf(cmd, sizeof cmd, "rm -rf %s" D "snd-usb-audio/1-1:1.*", R);
    if (system(cmd)) {}
    put(D "snd-usb-audio/bind", "");
    put(D "snd-usb-audio-bk/unbind", "");
    put("/sys/bus/usb/devices/1-1/idProduct", "0002\n"); /* (one the filter wants on the newer driver) */
    kd_filter(keep_bluebox);
    n = kd_give_back();
    CHECK(n == 0 && !strcmp(get(D "snd-usb-audio-bk/unbind"), "") && strstr(kd_note(), "kept on the newer driver"),
          "wanted on the newer driver: not given back (%d: %s)", n, kd_note());
    put("/sys/bus/usb/devices/1-1/idProduct", "0001\n"); /* (one set to the built-in driver) */
    mk(D "snd-usb-audio/1-1:1.0"); /* (the kernel, on bind) */
    n = kd_give_back();
    CHECK(n == 1 && strstr(get(D "snd-usb-audio-bk/unbind"), "1-1:1.0") && strstr(get(D "snd-usb-audio/bind"), "1-1:1.0"),
          "set to the built-in driver: given back (%d: %s)", n, kd_note());
    kd_filter(NULL);

    /* on the Brick, with no module file: refused, nothing changes */
    kd_root(NULL);
    CHECK(kd_load("/nonexistent/snd-usb-audio-bk.ko") < 0 && strstr(kd_note(), "built-in driver stays"),
          "no file: the built-in driver stays (%s)", kd_note());

    /* the safety net, in the working folder (here: the stand-in root) */
    kd_root(R);
    char here[256];
    if (!getcwd(here, sizeof here)) here[0] = 0;
    if (chdir(R)) {}
    mk("/proc/sys/kernel/random");
    put("/proc/sys/kernel/random/boot_id", "boot-1\n");
    CHECK(kd_guard(0) == 1 && access("driver.run", F_OK) == 0, "first run: go ahead, driver.run written");
    kd_guard_clear();
    CHECK(access("driver.run", F_OK) != 0, "a clean end: driver.run gone");
    CHECK(kd_guard(0) == 1, "and the next run goes ahead");
    /* that run never ended cleanly (no kd_guard_clear): the app crashed */
    CHECK(kd_guard(0) == 0 && strstr(kd_note(), "driver-off.txt"), "after a crash: the built-in driver (%s)", kd_note());
    CHECK(access("driver.run", F_OK) != 0, "driver.run gone");
    const char *off = get("/driver-off.txt");
    CHECK(strstr(off, "didn't end cleanly") && strstr(off, "Delete this file"), "driver-off.txt says why (%s)", off);
    CHECK(kd_guard(0) == 0, "and stays off");
    CHECK(kd_guard(1) == 1, "unless the app is told to (<APP>_DRIVER=bk)");
    /* that forced run ended with the Brick restarting (a new boot id) */
    put("/proc/sys/kernel/random/boot_id", "boot-2\n");
    CHECK(kd_guard(0) == 0, "after a restart: off");
    off = get("/driver-off.txt");
    CHECK(strstr(off, "restarting") != NULL, "driver-off.txt says the Brick restarted (%s)", off);
    unlink("driver-off.txt");
    CHECK(kd_guard(0) == 1, "driver-off.txt deleted: on again");
    kd_guard_clear();
    if (*here && chdir(here)) {}

    /* 5.15's low-latency playback: which cards get it, and why not */
    char why[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s/sys", R);
    if (system(cmd)) {}
    snprintf(cmd, sizeof cmd, "rm -rf %s/proc", R);
    if (system(cmd)) {}
    mk(D "snd-usb-audio-bk");
    mk(D "snd-usb-audio");
    mk("/sys/class/sound/card1/device");
    mk("/proc/asound/card1/pcm0p/sub0");
    mk("/sys/module/snd_usb_audio_bk/parameters");
    char lp[512], tg[256];
    snprintf(lp, sizeof lp, "%s/sys/class/sound/card1/device/driver", R);
    CHECK(kd_lowlat(1, why, sizeof why) == -1, "no driver link: not known");
    CHECK(!kd_card_driver(1, why, sizeof why) && !*why && !kd_card_driver(-1, why, sizeof why), "...and no driver's name");
    snprintf(tg, sizeof tg, "../../../../bus/usb/drivers/snd-usb-audio");
    if (symlink(tg, lp)) {}
    CHECK(kd_lowlat(1, why, sizeof why) == 0 && strstr(why, "on snd-usb-audio: no low-latency"), "the built-in driver: off (%s)", why);
    CHECK(kd_card_driver(1, why, sizeof why) && !strcmp(why, "snd-usb-audio"), "a card kept on the built-in driver is named so (%s)", why);
    unlink(lp);
    snprintf(tg, sizeof tg, "../../../../bus/usb/drivers/snd-usb-audio-bk");
    if (symlink(tg, lp)) {}
    put("/proc/asound/card1/pcm0p/sub0/hw_params", "closed\n");
    CHECK(kd_lowlat(1, why, sizeof why) == -1, "the playback closed: not known yet");
    const char *hwp = "access: %s\nformat: S24_3LE\nsubformat: STD\nchannels: 2\nrate: 48000 (48000/1)\nperiod_size: 128\nbuffer_size: 256\n";
    char hb[256];
    snprintf(hb, sizeof hb, hwp, "MMAP_INTERLEAVED");
    put("/proc/asound/card1/pcm0p/sub0/hw_params", hb);
    put("/sys/module/snd_usb_audio_bk/parameters/lowlatency", "Y\n");
    /* an explicit feedback endpoint (0x81) that isn't the capture's data endpoint (0x82) */
    const char *explicit_fb = "1010music bluebox desktop at usb-sunxi-ehci-1.2, full speed : USB Audio\n\nPlayback:\n  Interface 1\n    Altset 1\n"
        "    Format: S24_3LE\n    Channels: 2\n    Endpoint: 0x01 (1 OUT) (ASYNC)\n    Rates: 48000\n    Sync Endpoint: 0x81 (1 IN)\n"
        "\nCapture:\n  Interface 2\n    Altset 1\n    Format: S24_3LE\n    Channels: 2\n    Endpoint: 0x82 (2 IN) (ASYNC)\n    Rates: 48000\n";
    put("/proc/asound/card1/stream0", explicit_fb);
    CHECK(kd_lowlat(1, why, sizeof why) == 0 && strstr(why, "OFF") && strstr(why, "MMAP_INTERLEAVED"), "mmap (plughw converting): off (%s)", why);
    snprintf(hb, sizeof hb, hwp, "RW_INTERLEAVED");
    put("/proc/asound/card1/pcm0p/sub0/hw_params", hb);
    CHECK(kd_lowlat(1, why, sizeof why) == 1 && strstr(why, "ON (written with writei"), "writei: on (%s)", why);
    put("/sys/module/snd_usb_audio_bk/parameters/lowlatency", "N\n");
    CHECK(kd_lowlat(1, why, sizeof why) == 0 && strstr(why, "lowlatency parameter is off"), "lowlatency=0: off (%s)", why);
    put("/sys/module/snd_usb_audio_bk/parameters/lowlatency", "Y\n");
    /* implicit feedback: the playback synced to the capture's own data endpoint */
    const char *implicit = "x : USB Audio\n\nPlayback:\n  Interface 1\n    Endpoint: 0x01 (1 OUT) (ASYNC)\n    Sync Endpoint: 0x82 (2 IN)\n"
        "\nCapture:\n  Interface 2\n    Endpoint: 0x82 (2 IN) (ASYNC)\n";
    put("/proc/asound/card1/stream0", implicit);
    CHECK(kd_lowlat(1, why, sizeof why) == 0 && strstr(why, "implicit feedback"), "implicit feedback: off (%s)", why);

    /* a transfer the newer driver never got back: its interfaces are left where they are (unbinding would wait for it) */
    put("/sys/module/snd_usb_audio_bk/parameters/stuck_urbs", "1\n");
    CHECK(kd_give_back() == -1 && strstr(kd_note(), "Restart the Brick"), "a transfer never back: not moved (%s)", kd_note());
    put("/sys/module/snd_usb_audio_bk/parameters/stuck_urbs", "0\n");
    CHECK(kd_give_back() >= 0, "...none: moved as before (%s)", kd_note());

    snprintf(cmd, sizeof cmd, "rm -rf %s", R);
    if (system(cmd)) {}
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
