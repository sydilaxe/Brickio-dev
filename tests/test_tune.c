/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tune.c on a stand-in for the Brick's /sys and /proc (a folder): what it changes, that tune_stop
 * puts it all back, and that an app that ends without tune_stop (a crash) has it put back too, by
 * the keeper. Wi-Fi through a stand-in for MustardOS's network script (and NextUI's wifi_init.sh) that notes what
 * it's asked. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/rtsys.h"
#include "../src/tune.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char R[128];

static void put(const char *path, const char *s)
{
    char p[256];
    snprintf(p, sizeof p, "%s%s", R, path);
    for (char *q = p + strlen(R) + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    FILE *f = fopen(p, "w");
    if (f) fputs(s, f), fclose(f);
}

static const char *get(const char *path)
{
    static char b[4][256];
    static int k;
    char *o = b[k++ & 3], p[256];
    snprintf(p, sizeof p, "%s%s", R, path);
    o[0] = 0;
    FILE *f = fopen(p, "r");
    if (f) {
        size_t n = fread(o, 1, 255, f);
        o[n] = 0;
        fclose(f);
    }
    o[strcspn(o, "\n")] = 0;
    return o;
}

/* the keeper runs on its own: wait (up to 3 s) for a file to say what's expected */
static int becomes(const char *path, const char *want)
{
    for (int i = 0; i < 300; i++) {
        if (!strcmp(get(path), want)) return 1;
        struct timespec t = {0, 10 * 1000 * 1000};
        nanosleep(&t, NULL);
    }
    return 0;
}

static void brick(void)
{
    put("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor", "ondemand\n");
    put("/proc/interrupts",
        "           CPU0       CPU1       CPU2       CPU3       \n"
        " 27:       100        100        100        100     GICv2  27 Level     arch_timer\n"
        " 60:       500          0          0          0     GICv2 104 Level     ehci_hcd:usb1\n"
        " 61:         0          0          0          0     GICv2 105 Level     ohci_hcd:usb2\n"
        " 70:         0          0         90          0     GICv2  67 Level     sunxi-mmc\n"
        " 71:        40          0          0          0     GICv2  32 Level     uart0\n"
        " 72:         0          0          0         50     GICv2  33 Level     xr829 wlan\n"
        "IPI0:        10         10         10         10       Rescheduling interrupts\n");
    put("/proc/irq/27/smp_affinity_list", "0-3\n"); /* (on the Brick a per-core timer refuses a write) */
    put("/proc/irq/60/smp_affinity_list", "0-3\n");
    put("/proc/irq/61/smp_affinity_list", "1\n");
    put("/proc/irq/70/smp_affinity_list", "2\n");
    put("/proc/irq/71/smp_affinity_list", "0\n");
    put("/proc/irq/72/smp_affinity_list", "1,3\n");
    put("/proc/irq/default_smp_affinity", "f\n");
    put("/sys/bus/usb/devices/1-1/power/control", "auto\n");
    put("/sys/bus/usb/devices/usb1/power/control", "on\n");
    put("/sys/module/usbcore/parameters/autosuspend", "2\n");
    put("/sys/class/net/wlan0/operstate", "up\n");
    char s[512];
    snprintf(s, sizeof s, "#!/bin/sh\nprintf '%%s ' \"$1\" >> %s/net.log\n", R);
    put("/opt/muos/script/init/async/S02network.sh", s);
    put("/net.log", "");
}

/* as it was: everything */
static void as_before(const char *when)
{
    CHECK(becomes("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor", "ondemand"), "%s: governor back", when);
    CHECK(!strcmp(get("/proc/irq/60/smp_affinity_list"), "0-3"), "%s: USB interrupt back (%s)", when, get("/proc/irq/60/smp_affinity_list"));
    CHECK(!strcmp(get("/proc/irq/61/smp_affinity_list"), "1"), "%s: second USB interrupt back", when);
    CHECK(!strcmp(get("/proc/irq/70/smp_affinity_list"), "2"), "%s: mmc back", when);
    CHECK(!strcmp(get("/proc/irq/72/smp_affinity_list"), "1,3"), "%s: wlan back", when);
    CHECK(!strcmp(get("/proc/irq/default_smp_affinity"), "f"), "%s: default affinity back", when);
    CHECK(!strcmp(get("/sys/bus/usb/devices/1-1/power/control"), "auto"), "%s: autosuspend back", when);
    CHECK(!strcmp(get("/sys/module/usbcore/parameters/autosuspend"), "2"), "%s: usbcore autosuspend back", when);
    CHECK(becomes("/net.log", "stop start "), "%s: Wi-Fi stopped, then started again (%s)", when, get("/net.log"));
}

int main(void)
{
    snprintf(R, sizeof R, "/tmp/brickio-tune-%d", (int)getpid());
    mkdir(R, 0755);
    /* TrimFX's cores: its effects on 3, its input on 2 (rtsys.h puts the USB controller's interrupt there) */
    TuneConfig c = {.keep_off = 1u << 3 | 1u << 2, .keep_wifi = 0, .root = R};

    brick();
    CHECK(tune_start(&c) == 0, "starts: %s", tune_note());
    CHECK(tune_on(), "on");
    printf("note: %s\n", tune_note());
    CHECK(tune_start(&c) < 0, "a second start is refused");
    CHECK(rts_prio(70) == 89 && rts_prio(45) == 89 && rts_prio(0) == 0,
          "under the audio mode, the MIDI and clock threads just above PipeWire, below the audio (%d); off stays off", rts_prio(70));
    CHECK(!strcmp(get("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "performance"), "governor performance");
    CHECK(!strcmp(get("/proc/irq/60/smp_affinity_list"), "0-3"), "USB host left to rtsys (%s)", get("/proc/irq/60/smp_affinity_list"));
    CHECK(!strcmp(get("/proc/irq/61/smp_affinity_list"), "1"), "the other USB host too");
    CHECK(!strcmp(get("/proc/irq/27/smp_affinity_list"), "0-1"), "everything else off cores 2 and 3 (%s)", get("/proc/irq/27/smp_affinity_list"));
    CHECK(!strcmp(get("/proc/irq/70/smp_affinity_list"), "0-1"), "one that was only on an audio core: on the rest (%s)", get("/proc/irq/70/smp_affinity_list"));
    CHECK(!strcmp(get("/proc/irq/71/smp_affinity_list"), "0"), "one already off them: left");
    CHECK(!strcmp(get("/proc/irq/72/smp_affinity_list"), "1"), "one partly on them: the part off them (%s)", get("/proc/irq/72/smp_affinity_list"));
    CHECK(!strcmp(get("/proc/irq/default_smp_affinity"), "3"), "new interrupts on cores 0-1 (%s)", get("/proc/irq/default_smp_affinity"));
    CHECK(!strcmp(get("/sys/bus/usb/devices/1-1/power/control"), "auto"), "USB autosuspend left to rtsys");
    CHECK(becomes("/net.log", "stop "), "Wi-Fi stopped by the keeper (%s)", get("/net.log"));
    tune_stop();
    CHECK(!tune_on(), "off");
    CHECK(rts_prio(70) == 70, "the audio mode off: their own priority (%d)", rts_prio(70));
    as_before("tune_stop");

    /* the app ends without tune_stop (a crash): the keeper puts it back by itself */
    brick();
    fflush(stdout);
    pid_t app = fork();
    if (app == 0) {
        if (tune_start(&c) != 0) _exit(2);
        if (!becomes("/net.log", "stop ")) _exit(3);
        abort();
    }
    int st = 0;
    waitpid(app, &st, 0);
    CHECK(WIFSIGNALED(st), "the app crashed (as it should here: %d)", st);
    as_before("crash");

    /* what the app changes itself after the start (rtsys.h: the USB interrupt and autosuspend), told to the keeper
     * with tune_remember: put back too when the app crashes. The first value told for a path is the one kept */
    brick();
    fflush(stdout);
    app = fork();
    if (app == 0) {
        char irq[256], pm[256];
        snprintf(irq, sizeof irq, "%s/proc/irq/60/smp_affinity_list", R);
        snprintf(pm, sizeof pm, "%s/sys/bus/usb/devices/1-1/power/control", R);
        if (tune_start(&c) != 0) _exit(2);
        tune_remember(irq, "0-3"), put("/proc/irq/60/smp_affinity_list", "2\n");
        tune_remember(pm, "auto"), put("/sys/bus/usb/devices/1-1/power/control", "on\n");
        tune_remember(irq, "2"); /* (a second card's turn: the original stays) */
        if (!becomes("/net.log", "stop ")) _exit(3);
        abort();
    }
    waitpid(app, &st, 0);
    CHECK(WIFSIGNALED(st), "the app crashed again (%d)", st);
    CHECK(becomes("/proc/irq/60/smp_affinity_list", "0-3"), "the USB interrupt the app moved: back after the crash (%s)",
          get("/proc/irq/60/smp_affinity_list"));
    CHECK(becomes("/sys/bus/usb/devices/1-1/power/control", "auto"), "its autosuspend: back after the crash (%s)",
          get("/sys/bus/usb/devices/1-1/power/control"));
    as_before("crash, the app's own changes");

    /* an app that syncs over HI5S keeps Wi-Fi; nothing else changes about it */
    brick();
    c.keep_wifi = 1;
    CHECK(tune_start(&c) == 0 && strstr(tune_note(), "Wi-Fi kept"), "Wi-Fi kept: %s", tune_note());
    tune_stop();
    struct timespec t = {0, 200 * 1000 * 1000};
    nanosleep(&t, NULL);
    CHECK(!strcmp(get("/net.log"), ""), "Wi-Fi untouched (%s)", get("/net.log"));
    CHECK(!strcmp(get("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "ondemand"), "and the rest back");

    /* Wi-Fi later (brickio 0.4's default): on until the app's done with the network, on again if it asks */
    brick();
    c.keep_wifi = 0, c.wifi_later = 1;
    CHECK(tune_start(&c) == 0 && strstr(tune_note(), "once the app's done"), "Wi-Fi later: %s", tune_note());
    nanosleep(&t, NULL);
    CHECK(!strcmp(get("/net.log"), ""), "Wi-Fi still on at the start (%s)", get("/net.log"));
    tune_wifi(0);
    CHECK(becomes("/net.log", "stop "), "off once the app says (%s)", get("/net.log"));
    tune_wifi(0);
    tune_wifi(1);
    CHECK(becomes("/net.log", "stop start "), "on again when asked, a second off ignored (%s)", get("/net.log"));
    tune_wifi(0);
    CHECK(becomes("/net.log", "stop start stop "), "and off again (%s)", get("/net.log"));
    tune_stop();
    CHECK(becomes("/net.log", "stop start stop start "), "on at the end (%s)", get("/net.log"));
    CHECK(!strcmp(get("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "ondemand"), "the rest back too");

    /* ... and an app that never says: Wi-Fi never touched, so nothing to start at the end */
    brick();
    CHECK(tune_start(&c) == 0, "Wi-Fi later, never asked");
    tune_stop();
    nanosleep(&t, NULL);
    CHECK(!strcmp(get("/net.log"), ""), "Wi-Fi untouched (%s)", get("/net.log"));

    /* NextUI (plat.h): no /opt/muos, IS_NEXT=yes from its MinUI.pak; Wi-Fi through the stock firmware's
     * /etc/wifi/wifi_init.sh, as NextUI does itself */
    char cmd[200];
    brick();
    snprintf(cmd, sizeof cmd, "rm -rf %s/opt", R);
    if (system(cmd)) {}
    char ws[512];
    snprintf(ws, sizeof ws, "#!/bin/sh\nprintf '%%s ' \"$1\" >> %s/net.log\n", R);
    put("/etc/wifi/wifi_init.sh", ws);
    setenv("IS_NEXT", "yes", 1);
    c.keep_wifi = 0, c.wifi_later = 0;
    CHECK(tune_start(&c) == 0 && strstr(tune_note(), "Wi-Fi off until the app ends"), "NextUI: %s", tune_note());
    CHECK(becomes("/net.log", "stop "), "NextUI: Wi-Fi stopped through wifi_init.sh (%s)", get("/net.log"));
    tune_stop();
    CHECK(becomes("/net.log", "stop start "), "NextUI: and started again (%s)", get("/net.log"));
    CHECK(!strcmp(get("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "ondemand"), "NextUI: the rest back");
    /* ... and with no Wi-Fi script at all: Wi-Fi left on, said so */
    brick();
    snprintf(cmd, sizeof cmd, "rm -rf %s/opt %s/etc", R, R);
    if (system(cmd)) {}
    CHECK(tune_start(&c) == 0 && strstr(tune_note(), "no /etc/wifi/wifi_init.sh"), "NextUI, no script: %s", tune_note());
    tune_stop();
    unsetenv("IS_NEXT");

    snprintf(cmd, sizeof cmd, "rm -rf %s", R);
    if (system(cmd)) {}
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
