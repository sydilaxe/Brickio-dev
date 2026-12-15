/* SPDX-License-Identifier: GPL-3.0-or-later */
/* plat.h on a stand-in for / (a folder): which firmware, its Wi-Fi script, the board and whether it's a Pro */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/plat.h"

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

static void clear(void)
{
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", R, R);
    if (system(cmd)) {}
}

int main(void)
{
    snprintf(R, sizeof R, "/tmp/brickio-plat-%d", (int)getpid());
    unsetenv("IS_NEXT"), unsetenv("DEVICE");
    char b[64];

    clear();
    CHECK(plat_at(R) == PLAT_TRIMUI, "nothing: TrimUI OS");
    CHECK(!strcmp(plat_name(PLAT_TRIMUI), "TrimUI OS"), "its name");
    CHECK(!strcmp(plat_netscript(PLAT_TRIMUI), "/etc/wifi/wifi_init.sh"), "the stock Wi-Fi script");

    put("/opt/muos/device/config/board/name", "tui-brick-pro\n");
    CHECK(plat_at(R) == PLAT_MUSTARDOS, "/opt/muos: MustardOS");
    CHECK(!strcmp(plat_netscript(PLAT_MUSTARDOS), "/opt/muos/script/init/async/S02network.sh"), "MustardOS's network script");
    plat_board_at(R, PLAT_MUSTARDOS, b, sizeof b);
    CHECK(!strcmp(b, "tui-brick-pro"), "MustardOS's board (%s)", b);
    CHECK(plat_is_pro(b) == 1, "a Brick Pro");
    setenv("IS_NEXT", "yes", 1);
    CHECK(plat_at(R) == PLAT_MUSTARDOS, "MustardOS wins over a stray IS_NEXT");

    clear();
    CHECK(plat_at(R) == PLAT_NEXTUI, "IS_NEXT=yes: NextUI");
    CHECK(!strcmp(plat_name(PLAT_NEXTUI), "NextUI"), "its name");
    setenv("DEVICE", "brick", 1);
    plat_board_at(R, PLAT_NEXTUI, b, sizeof b);
    CHECK(!strcmp(b, "brick") && plat_is_pro(b) == 0, "NextUI's DEVICE: a Brick (%s)", b);
    setenv("DEVICE", "brickpro", 1);
    plat_board_at(R, PLAT_NEXTUI, b, sizeof b);
    CHECK(plat_is_pro(b) == 1, "brickpro: a Pro");
    setenv("DEVICE", "smartpro", 1);
    plat_board_at(R, PLAT_NEXTUI, b, sizeof b);
    CHECK(plat_is_pro(b) == 0, "smartpro: not a Brick Pro");
    CHECK(plat_is_pro("tui-smpro-s") == 0 && plat_is_pro("tui-brick") == 0 && plat_is_pro("") == -1, "the others");
    unsetenv("IS_NEXT"), unsetenv("DEVICE");
    plat_board_at(R, PLAT_NEXTUI, b, sizeof b);
    CHECK(!b[0], "no DEVICE: no board");

    put("/mnt/SDCARD/.system/tg5040/paks/MinUI.pak/launch.sh", "#!/bin/sh\n");
    CHECK(plat_at(R) == PLAT_NEXTUI, "NextUI's MinUI.pak on the card, without IS_NEXT: NextUI");

    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", R);
    if (system(cmd)) {}
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
