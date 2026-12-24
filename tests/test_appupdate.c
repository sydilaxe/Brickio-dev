/* appupdate and https against tools/app/fake_github.py (tests/test_appupdate.sh starts it), and packages damaged in
 * every way that can be tried: none may crash it, or change the folder it was to go into */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/appupdate.h"
#include "../src/https.h"

static int mine(const char *rel, int exists)
{
    return !strcmp(rel, "state.txt") || !strncmp(rel, "rec/", 4) || (exists && !strcmp(rel, "stations.txt"));
}
static const UpdateApp app = {.repo = "owner/name", .version = "0.9.0", .asset = "App.muxapp", .folder = "App/",
                              .binary = "app", .api_env = "APP_UPDATE_API", .mine = mine};

static unsigned char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END), *n = ftell(f), rewind(f);
    unsigned char *b = malloc(*n + 1);
    assert(b && fread(b, 1, *n, f) == (size_t)*n);
    fclose(f);
    return b;
}
static int same(const char *a, const char *b)
{
    char cmd[512];
    snprintf(cmd, sizeof cmd, "diff -r %s %s > /dev/null", a, b);
    return system(cmd) == 0;
}

/* argv: the zip, a folder with an older version in it, its copy */
static int damage(char **argv)
{
    long n;
    char err[200];
    unsigned char *z = slurp(argv[2], &n), *b = malloc(n);
    unsigned r = 1;
    int refused = 0;
    for (int i = 0; i < 1500; i++) {
        r = r * 1103515245u + 12345u;
        long len = n;
        memcpy(b, z, n);
        if (i % 4 == 0) len = (r >> 8) % n;                      /* cut short */
        else if (i % 4 == 1) b[(r >> 8) % n] ^= 1 << (r >> 4 & 7); /* a bit */
        else                                                     /* a few bytes, near the directory at its end */
            for (int k = 0; k < 4; k++) r = r * 1103515245u + 12345u, b[n - 1 - (r >> 8) % (i % 4 == 2 ? 400 : n)] = r >> 20;
        unsigned char *t = malloc(len ? len : 1); /* its own size, so that a read past it is seen */
        memcpy(t, b, len);
        if (update_unzip(t, len, argv[3], err, sizeof err)) refused++;
        else { /* what was hit didn't matter to the app (a date, a file left out): the old version back */
            char cmd[512];
            snprintf(cmd, sizeof cmd, "rm -rf %s && cp -r %s %s", argv[3], argv[4], argv[3]);
            assert(!system(cmd));
        }
        free(t);
        if (i % 100 == 0) assert(same(argv[3], argv[4]));
    }
    assert(same(argv[3], argv[4]));
    if (refused < 1000) return printf("appupdate: only %d of 1500 damaged packages refused\n", refused), 1;
    printf("appupdate: %d damaged packages refused, nothing changed\n", refused);
    free(z), free(b);
    return 0;
}

int main(int argc, char **argv)
{
    update_setup(&app);
    assert(version_newer("v0.10.0", "0.9.9") && !version_newer("1.0", "1.0.0") && version_newer("1.0.1", "v1.0"));
    assert(!version_newer("0.9.0", "0.9.0") && !strcmp(update_asset(), "App.muxapp"));
    if (argc == 5 && !strcmp(argv[1], "--damage")) return damage(argv);
    if (argc == 4 && !strcmp(argv[1], "--get")) { /* a URL, kept open for two goes; "lenient" or "strict" */
        char err[200], *body;
        HttpKeep k;
        http_keep_init(&k);
        for (int i = 0, kept = -1; i < 2; i++) {
            HttpConn *c = calloc(1, sizeof *c);
            c->opt.lenient = !strcmp(argv[3], "lenient");
            if (http_open_keep(c, &k, argv[2], err, sizeof err)) {
                fprintf(stderr, "%s\n", err);
                free(c), http_keep_close(&k);
                return 1;
            }
            int broken;
            assert(http_read_all(c, &body, 1 << 20, &broken) > 0 && !broken && (i == 0 || kept < 0 || c->fd == kept));
            http_done(c, &k);
            kept = k.fd;
            free(body), free(c);
        }
        http_keep_close(&k);
        puts("got it twice");
        return 0;
    }
    return update_main(argc, argv);
}
