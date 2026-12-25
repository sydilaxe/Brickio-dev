/* gfx.c: every shape against a plain version that works out every pixel of the screen, on random input, much of it
 * partly or wholly off the screen. The shared code takes shortcuts (rows copied, inked columns, only the pixels
 * near a line); the picture must be the same to the bit, and nothing outside the buffer written. */
#include "../src/gfx.h"
#include "../src/gfx_font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUARD 4096
#define N (SCREEN_W * SCREEN_H)
static uint32_t got_mem[N + 2 * GUARD], *got = got_mem + GUARD, want[N], bg[N];
static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static float rnd(float a, float b) { return a + (b - a) * (float)rand() / (float)RAND_MAX; }
static uint32_t colour(void) { return (uint32_t)rand() & 0xffffff; }

static uint32_t mix(uint32_t d, uint32_t c, int a)
{
    uint32_t r = 0;
    for (int s = 0; s < 24; s += 8)
        r |= ((((c >> s) & 255) * (uint32_t)a + ((d >> s) & 255) * (uint32_t)(255 - a)) >> 8) << s;
    return r;
}
static void put(int x, int y, uint32_t c, int a)
{
    if (x >= 0 && y >= 0 && x < SCREEN_W && y < SCREEN_H)
        want[y * SCREEN_W + x] = mix(want[y * SCREEN_W + x], c, a);
}
static void cover(int x, int y, uint32_t c, float a)
{
    if (a > 0.f)
        put(x, y, c, a >= 1.f ? 255 : (int)(a * 255.f));
}

static void begin(void)
{
    memcpy(got, bg, sizeof bg);
    memcpy(want, bg, sizeof bg);
}
static void same(const char *what, int i)
{
    int bad = 0, first = -1;
    for (int k = 0; k < N; k++)
        if (got[k] != want[k]) {
            bad++;
            if (first < 0) first = k;
        }
    CHECK(!bad, "%s %d: %d pixels differ, the first at %d,%d", what, i, bad, first % SCREEN_W, first / SCREEN_W);
}

static void ref_line(float x0, float y0, float x1, float y1, float t, uint32_t c)
{
    float r = t * 0.5f, dx = x1 - x0, dy = y1 - y0, ll = dx * dx + dy * dy;
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            float px = x + .5f - x0, py = y + .5f - y0, u = ll > 0.f ? (px * dx + py * dy) / ll : 0.f;
            u = u < 0.f ? 0.f : u > 1.f ? 1.f : u;
            float ex = px - u * dx, ey = py - u * dy;
            cover(x, y, c, r + .5f - sqrtf(ex * ex + ey * ey));
        }
}
/* flat ends: each column (row, when steep) the line passes, covered by t across it */
static void ref_stroke(float x0, float y0, float x1, float y1, float t, uint32_t c)
{
    int steep = fabsf(y1 - y0) > fabsf(x1 - x0);
    float a0 = steep ? y0 : x0, b0 = steep ? x0 : y0, a1 = steep ? y1 : x1, b1 = steep ? x1 : y1;
    if (a0 > a1) {
        float s = a0;
        a0 = a1, a1 = s, s = b0, b0 = b1, b1 = s;
    }
    float d = a1 - a0, k = d > 1e-6f ? (b1 - b0) / d : 0.f, half = t * 0.5f * sqrtf(1.f + k * k);
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            int a = steep ? y : x, b = steep ? x : y;
            if (a < (int)floorf(a0) || a > (int)floorf(a1))
                continue;
            float at = fmaxf(a0, fminf(a1, a + .5f)), m = b0 + (at - a0) * k;
            cover(x, y, c, fminf(m + half, b + 1.f) - fmaxf(m - half, (float)b));
        }
}
static void ref_ring(float cx, float cy, float ro, float ri, uint32_t c)
{
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            float dx = x + .5f - cx, dy = y + .5f - cy, d = sqrtf(dx * dx + dy * dy), a = ro + .5f - d;
            if (ri > 0.f && d - (ri - .5f) < a)
                a = d - (ri - .5f);
            cover(x, y, c, a);
        }
}
static void ref_text(int x, int y, const char *s, uint32_t c, int font)
{
    int w = font ? FONT_LARGE_W : FONT_SMALL_W, h = font ? FONT_LARGE_H : FONT_SMALL_H;
    for (; *s; s++, x += w) {
        int ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t *g = font ? font_large_data[ch - 32] : font_small_data[ch - 32];
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++)
                if (g[j * w + i]) put(x + i, y + j, c, g[j * w + i]);
    }
}

int main(void)
{
    srand(1);
    memset(got_mem, 0x5a, sizeof got_mem);
    for (int i = 0; i < N; i++) bg[i] = colour();
    gfx_target(got);

    for (int i = 0; i < 60; i++) { /* fills: the colour itself, not a blend */
        int x = (int)rnd(-200, 700), y = (int)rnd(-200, 540), w = (int)rnd(-5, 400), h = (int)rnd(-5, 300), a = rand() % 256;
        uint32_t c = colour();
        begin();
        gfx_fill(x, y, w, h, c);
        for (int v = y; v < y + h; v++)
            for (int u = x; u < x + w; u++)
                if (u >= 0 && v >= 0 && u < SCREEN_W && v < SCREEN_H) want[v * SCREEN_W + u] = c;
        same("fill", i);
        begin();
        gfx_fill_a(x, y, w, h, c, a);
        for (int v = y; v < y + h; v++)
            for (int u = x; u < x + w; u++) put(u, v, c, a);
        same("fill_a", i);
    }
    for (int i = 0; i < 150; i++) { /* lines: any slope, level, upright, a point, hair-thin and thick */
        float x0 = rnd(-300, 940), y0 = rnd(-300, 780), x1 = rnd(-300, 940), y1 = rnd(-300, 780), t = i % 3 ? rnd(.2f, 6) : rnd(5, 40);
        if (i % 10 == 1) y1 = y0;
        if (i % 10 == 2) x1 = x0;
        if (i % 10 == 3) x1 = x0, y1 = y0;
        if (i % 10 == 4) y1 = y0 + rnd(-.05f, .05f);
        if (i % 10 == 5) x1 = x0 + rnd(-.05f, .05f);
        if (i % 10 == 6) x1 = x0 + rnd(-9, 9), y1 = y0 + rnd(-9, 9);
        uint32_t c = colour();
        begin();
        gfx_line(x0, y0, x1, y1, t, c);
        ref_line(x0, y0, x1, y1, t, c);
        same("line", i);
        begin();
        gfx_stroke(x0, y0, x1, y1, t, c);
        ref_stroke(x0, y0, x1, y1, t, c);
        same("stroke", i);
    }
    /* a bright wire over its glow, in short pieces, upright and level: no piece dims the one before */
    for (int up = 0; up < 2; up++) {
        memset(got, 0, sizeof bg);
        for (float p = 100; p < 200; p += 3.3f)
            for (int wire = 0; wire < 2; wire++)
                gfx_stroke(up ? 300.5f : p, up ? p : 300.5f, up ? 300.5f : p + 3.3f, up ? p + 3.3f : 300.5f, wire ? 1.8f : 5.f, wire ? 0xffffff : 0x303030);
        int low = 255;
        for (int p = 101; p < 199; p++) {
            int g = (int)(got[(up ? p : 300) * SCREEN_W + (up ? 300 : p)] & 255);
            low = g < low ? g : low;
        }
        CHECK(low > 240, "a wire in pieces breaks up: down to %d", low);
    }
    for (int i = 0; i < 100; i++) {
        float x = rnd(-60, 700), y = rnd(-60, 540), r = i % 4 ? rnd(.3f, 60) : rnd(60, 300), t = rnd(.5f, 12);
        uint32_t c = colour();
        begin();
        gfx_disc(x, y, r, c);
        ref_ring(x, y, r, 0.f, c);
        same("disc", i);
        begin();
        gfx_ring(x, y, r, t, c);
        ref_ring(x, y, r + t / 2, r - t / 2, c);
        same("ring", i);
    }
    for (int i = 0; i < 120; i++) { /* text: every character, and some there is none for */
        char s[24];
        int n = 1 + rand() % 22, font = i & 1, x = (int)rnd(-90, 660), y = (int)rnd(-40, 490);
        for (int k = 0; k < n; k++) s[k] = (char)(1 + rand() % 255);
        s[n] = 0;
        uint32_t c = colour();
        begin();
        int end = gfx_text(x, y, s, c, font);
        ref_text(x, y, s, c, font);
        same("text", i);
        CHECK(end == x + gfx_text_w(s, font), "text ends at %d, not %d", end, x + gfx_text_w(s, font));
    }
    for (int i = 0; i < 40; i++) { /* a filled shape: pixels whose middle is inside; a box is gfx_fill's */
        float x = floorf(rnd(-100, 600)), y = floorf(rnd(-100, 440)), w = floorf(rnd(1, 200)), h = floorf(rnd(1, 200));
        float xy[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
        uint32_t c = colour();
        begin();
        gfx_poly(xy, 4, c);
        for (int v = (int)y; v < (int)(y + h); v++)
            for (int u = (int)x; u < (int)(x + w); u++)
                if (u >= 0 && v >= 0 && u < SCREEN_W && v < SCREEN_H) want[v * SCREEN_W + u] = c;
        same("poly", i);
        float q[12];
        for (int k = 0; k < 12; k++) q[k] = rnd(-300, 940);
        gfx_poly_a(q, 6, c, rand() % 256);
        gfx_tri(q[0], q[1], q[2], q[3], q[4], q[5], c);
        gfx_rect((int)q[6], (int)q[7], rand() % 300, rand() % 300, 1 + rand() % 4, c);
    }
    gfx_clear(0x123456);
    int all = 1;
    for (int k = 0; k < N; k++) all &= got[k] == 0x123456;
    CHECK(all, "clear leaves something");
    CHECK(gfx_mix(0, 0xffffff, -1) == 0 && gfx_mix(0x102030, 0xffffff, 2) == mix(0x102030, 0xffffff, 255), "mix past its ends");
    int out = 0;
    for (int k = 0; k < GUARD; k++) out += got_mem[k] != 0x5a5a5a5au || got_mem[GUARD + N + k] != 0x5a5a5a5au;
    CHECK(!out, "%d pixels written outside the buffer", out);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
