/* SPDX-License-Identifier: GPL-3.0-or-later */
/* uaclock.h: a clock source chosen by name or word, and the pop-up's short names (no ALSA needed) */
#include "../src/uaclock.h"

static int checks, fails;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) { fails++; printf("FAIL: "), printf(__VA_ARGS__), printf("\n"); }                                    \
    } while (0)

int main(void)
{
    UcClock c = {.n = 2, .cur = 0, .name = {"miniDSP Internal Clock", "miniDSP ADAT Clock"}, .valid = {1, 0}};
    CHECK(uc_match(&c, "miniDSP ADAT Clock") == 1, "the whole name");
    CHECK(uc_match(&c, "adat") == 1 && uc_match(&c, "INTERNAL") == 0, "a word, any case");
    CHECK(uc_match(&c, "2") == 1 && uc_match(&c, "1") == 0 && uc_match(&c, "3") == -1, "by number, from 1");
    CHECK(uc_match(&c, "spdif") == -1 && uc_match(&c, "") == -1 && uc_match(&c, NULL) == -1, "none matches");
    char s[64];
    uc_short(&c, 1, s, sizeof s);
    CHECK(!strcmp(s, "ADAT"), "the short name: the words the sources don't share (%s)", s);
    uc_short(&c, 0, s, sizeof s);
    CHECK(!strcmp(s, "Internal"), "(%s)", s);
    UcClock same = {.n = 2, .name = {"Clock", "Clock"}};
    uc_short(&same, 0, s, sizeof s);
    CHECK(!strcmp(s, "Clock"), "nothing of its own: the whole name (%s)", s);
    uc_short(&c, 5, s, sizeof s);
    CHECK(!strcmp(s, "?"), "no such source");
    UcClock none = {0};
    CHECK(uc_match(&none, "adat") == -1, "no selector: nothing matches");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
