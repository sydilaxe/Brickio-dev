/* SPDX-License-Identifier: GPL-3.0-or-later */
/* duplex.c's own conversions (native: hw: in the interface's format): float to each integer format and
 * back is within a step of that format, full scale and beyond clipped, a NaN silent, the sign kept. */
#include "../src/duplex.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    static const int F[] = {FORMAT_S16_LE, FORMAT_S24_3LE, FORMAT_S24_LE, FORMAT_S32_LE};
    static const char *N[] = {"S16_LE", "S24_3LE", "S24_LE", "S32_LE"};
    static const double STEP[] = {1.0 / 32768, 1.0 / 8388608, 1.0 / 8388608, 1.0 / 2147483648.0};
    float x[9] = {0.f, 0.5f, -0.5f, 0.999f, -0.999f, 1e-6f, -1e-6f, 1.5f, -1.5f}, y[9];
    uint8_t raw[9 * 4];
    for (int f = 0; f < 4; f++) {
        from_float(x, F[f], raw, 9);
        to_float(raw, F[f], y, 9);
        double worst = 0;
        for (int i = 0; i < 7; i++) worst = fmax(worst, fabs((double)y[i] - (double)x[i]));
        CHECK(worst <= STEP[f] * 1.01 + 1e-7, "%s: back within a step (%g)", N[f], worst);
        CHECK(y[7] > 0.999f && y[7] <= 1.f && y[8] < -0.999f && y[8] >= -1.f, "%s: past full scale, clipped (%g, %g)", N[f], y[7], y[8]);
        CHECK(y[2] < 0 && y[1] > 0, "%s: the sign kept", N[f]);
    }
    float nan = NAN;
    from_float(&nan, FORMAT_S24_3LE, raw, 1);
    to_float(raw, FORMAT_S24_3LE, y, 1);
    CHECK(y[0] == -1.f || fabsf(y[0]) <= 1.f, "a NaN makes no noise past full scale");
    /* S24_LE: the top byte is the sign, as the kernel expects */
    float m = -0.25f;
    from_float(&m, FORMAT_S24_LE, raw, 1);
    CHECK(raw[3] == 0xff, "S24_LE: the sign in the top byte");
    { /* pairs of periods played a frame longer: one even sine, a little lower, nothing at the periods' edges */
        enum { P = 96, PAIRS = 50 };
        static float in[2 * PAIRS * P * 2 + 4], out[PAIRS * (2 * P + 1) * 2];
        for (int i = 0; i < 2 * PAIRS * P + 2; i++) in[2 * i] = sinf((float)(2 * M_PI * 1000 / 48000 * (i - 2))), in[2 * i + 1] = 0.5f; /* (two frames before) */
        for (int k = 0; k < PAIRS; k++)
            for (int h = 0; h < 2; h++) {
                const float *at = in + 4 + (size_t)(2 * k + h) * P * 2;
                stretch(at, at - 4, out + (size_t)(k * (2 * P + 1) + h * P) * 2, P, 2, h);
            }
        float worst = 0, level = 0;
        for (int i = 0; i < PAIRS * (2 * P + 1); i++) {
            const float e = fabsf(out[2 * i] - (float)sin(2 * M_PI * 1000 / 48000 * i * 2 * P / (2 * P + 1))), l = fabsf(out[2 * i + 1] - 0.5f);
            worst = e > worst ? e : worst, level = l > level ? l : level;
        }
        CHECK(worst < 0.002f && level < 1e-6f, "two periods a frame longer, over and over: %g off an even sine, %g off a level", worst, level);
    }
    { /* an app that starts late, as Columbia Street did on a Brick Pro (late.txt, 24 ms of input waiting): the hold and
       * the input after each read. None of it is the interface's doing: at no point is the output taken for drained,
       * and nothing is stretched once it has caught up */
        static const int LEFT[] = {-960, -960, -864, -768, -672, -576, -480, -384, -288, -192, -96, 0, 96, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192},
                         IN[] = {1152, 1056, 1008, 912, 816, 720, 624, 528, 432, 336, 240, 192, 144, 112, 112, 112, 112, 112, 112, 112, 112, 112, 112, 112};
        int drained = 0;
        frames = 96, hold_reset();
        for (int i = 0; i < 24; i++) drained += hold_watch(LEFT[i], IN[i] - 96) <= 0;
        CHECK(!drained && !topping, "a late start isn't drift (%d periods taken for it, stretching %d)", drained, topping);
        /* and the drift itself, on a hold that was even, 16 frames always waiting: seen */
        for (int l = 192; l >= 20; l -= 4) hold_watch(l, 16);
        CHECK(topping, "a hold going down is seen before it's gone");
        CHECK(hold_watch(-2, 16) <= 0, "...and gone all at once");
        for (int l = 20; l <= 60; l++) hold_watch(l, 16);
        CHECK(!topping, "...and stops being stretched once it's back");
        /* periods of 64 from packets of 48: 0, 32 or 16 frames waiting after a read, and as much less held. Seen before
         * the least of the three is gone, though the input waiting makes up for it each time */
        const int was = frames;
        frames = 64, hold_reset();
        int dry = 0;
        for (int i = 0, all = 160; all > 0 && !topping; i++, all -= i % 3 == 0) {
            const int more = (i % 3) * 32 % 48;
            dry += all - more <= 0;
            hold_watch(all - more, more);
        }
        CHECK(topping && !dry, "packets that don't fit the period: seen in time (%d periods dry, stretching %d)", dry, topping);
        frames = was, hold_reset();
    }
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
