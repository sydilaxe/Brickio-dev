/* appupdate and https against tools/app/fake_github.py (tests/test_appupdate.sh starts it), and packages damaged in
 * every way that can be tried: none may crash it, or change the folder it was to go into */
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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

/* (in place of the C library's: a server that takes no more, which a blocking socket says with EAGAIN after its timeout) */
static volatile int stuck;
ssize_t send(int fd, const void *b, size_t n, int flags)
{
    return stuck ? errno = EAGAIN, -1 : sendto(fd, b, n, flags, NULL, 0);
}

/* a server that gives each caller the next of these, whole or cut short, and hangs up */
static const char *const answers[] = {
    "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n0123456789",
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\n0123\r\n6\r\n456789\r\n0\r\n\r\n",
    "HTTP/1.0 200 OK\r\n\r\n0123456789",
    "HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n\r\n0123456789",
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n40\r\n0123456789",
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\na\r\n0123456789\r\n",
};
enum { ANSWERS = sizeof answers / sizeof *answers, WHOLE = 3 };
static int listener;
static void *serve(void *arg)
{
    (void)arg;
    char b[2000];
    for (int i = 0; i < 2 * ANSWERS; i++) {
        int s = accept(listener, NULL, NULL);
        assert(recv(s, b, sizeof b, 0) > 0);
        sendto(s, answers[i / 2], strlen(answers[i / 2]), MSG_NOSIGNAL, NULL, 0);
        close(s);
    }
    return NULL;
}
static void *serve_station(void *arg)
{
    (void)arg;
    char b[2000], a[] = "HTTP/1.0 200 OK\r\nContent-Length: 0\r\n\r\n0123456789";
    for (int i = 0; i < 2; i++) {
        int s = accept(listener, NULL, NULL);
        assert(recv(s, b, sizeof b, 0) > 0);
        sendto(s, a, strlen(a), MSG_NOSIGNAL, NULL, 0);
        close(s);
    }
    return NULL;
}
static int cut_short(void)
{
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t l = sizeof a;
    pthread_t t;
    char url[64], err[200], *body;
    listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(!bind(listener, (void *)&a, sizeof a) && !listen(listener, 8) && !getsockname(listener, (void *)&a, &l));
    assert(!pthread_create(&t, NULL, serve, NULL));
    snprintf(url, sizeof url, "http://127.0.0.1:%d/", ntohs(a.sin_port));
    for (int i = 0; i < 2 * ANSWERS; i++) { /* each strictly, then leniently: a station's list is taken as far as it came */
        HttpOpt opt = {.lenient = i % 2};
        long n = http_fetch(url, &opt, &body, 1 << 20, err, sizeof err);
        long want = i / 2 < WHOLE || opt.lenient ? 10 : -1;
        if (n != want || (n > 0 && strcmp(body, "0123456789")) || (n < 0 && body))
            return printf("appupdate: answer %d%s gave %ld, not %ld\n", i / 2, opt.lenient ? " (lenient)" : "", n, want), 1;
        free(body);
    }
    pthread_join(t, NULL);
    /* a station that gives a length and plays on */
    HttpOpt st = {.lenient = 1};
    assert(!pthread_create(&t, NULL, serve_station, NULL));
    assert(http_fetch(url, &st, &body, 1 << 20, err, sizeof err) == 0 && !*body); /* (a list is as long as it says) */
    free(body);
    HttpConn *c = calloc(1, sizeof *c);
    char b[32];
    int got = 0, r;
    c->opt = st;
    assert(!http_open(c, url, err, sizeof err));
    while ((r = http_read(c, b + got, (int)sizeof b - got)) > 0) got += r;
    assert(r == 0 && got == 10);
    http_close(c), free(c);
    pthread_join(t, NULL);
    stuck = 1;
    alarm(10);
    HttpOpt opt = {.lenient = 1};
    snprintf(url, sizeof url, "https://127.0.0.1:%d/", ntohs(a.sin_port));
    assert(http_fetch(url, &opt, &body, 100, err, sizeof err) == -1);
    puts("appupdate: an answer cut short is an error, a server that takes nothing is given up");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--cut")) return cut_short();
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
