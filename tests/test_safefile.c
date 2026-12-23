/* SPDX-License-Identifier: GPL-3.0-or-later */
/* safefile.h: a save that can't be finished leaves the old file as it was. The full card is /dev/full, which the
 * .tmp is a link to: it opens, and every write to it fails with ENOSPC */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../src/safefile.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char got[64];
static const char *text(const char *p)
{
    FILE *f = fopen(p, "r");
    size_t n = f ? fread(got, 1, sizeof got - 1, f) : 0;
    if (f) fclose(f);
    got[n] = 0;
    return f ? got : "(none)";
}
static int there(const char *p) { struct stat s; return lstat(p, &s) == 0; }

static int save(const char *p, const char *s, int flush)
{
    SafeFile sf;
    FILE *f = safe_open(&sf, p);
    if (f) fputs(s, f);
    return safe_close(&sf, flush);
}

int main(void)
{
    char d[] = "/tmp/brickio-sf-XXXXXX", p[64], t[72];
    if (!mkdtemp(d)) return 1;
    snprintf(p, sizeof p, "%s/a.txt", d);
    snprintf(t, sizeof t, "%s.tmp", p);

    CHECK(save(p, "one", 0) && !strcmp(text(p), "one") && !there(t), "a new file: %s", text(p));
    CHECK(save(p, "two", 1) && !strcmp(text(p), "two") && !there(t), "over the old one, flushed: %s", text(p));

    for (int flush = 0; flush < 2; flush++) {
        if (symlink("/dev/full", t)) return 1;
        errno = 0;
        int ok = save(p, "three", flush), e = errno;
        CHECK(!ok && e == ENOSPC, "a full card: %d, %s", ok, strerror(e));
        CHECK(!strcmp(text(p), "two") && !there(t), "a full card: the old file stays: %s", text(p));
    }
    /* more than stdio's buffer: the failure comes in the middle, not at the close */
    {
        SafeFile sf;
        if (symlink("/dev/full", t)) return 1;
        FILE *f = safe_open(&sf, p);
        for (int i = 0; f && i < 20000; i++) fputs("0123456789", f);
        CHECK(!safe_close(&sf, 0) && !strcmp(text(p), "two") && !there(t), "a long one on a full card: %s", text(p));
    }
    /* a leftover .tmp (a crash in a save) is written over */
    FILE *f = fopen(t, "w");
    if (f) fputs("half a longer fi", f), fclose(f);
    CHECK(save(p, "four", 0) && !strcmp(text(p), "four") && !there(t), "a leftover: %s", text(p));

    snprintf(t, sizeof t, "%s/no/a.txt", d);
    errno = 0;
    CHECK(!save(t, "x", 0) && errno == ENOENT, "no folder: %s", strerror(errno));
    char *far = malloc(6000);
    memset(far, 'a', 5999), far[5999] = 0;
    CHECK(!save(far, "x", 0) && errno == ENAMETOOLONG, "a path too long");
    free(far);

    unlink(p), rmdir(d);
    printf("safefile: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
