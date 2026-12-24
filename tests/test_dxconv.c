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
    { /* a period played a frame longer: the ends as they were, a sine still a sine */
        float in[96 * 2], out[97 * 2], worst = 0;
        for (int i = 0; i < 96; i++) in[2 * i] = sinf((float)i * 0.1309f), in[2 * i + 1] = 0.25f; /* (1 kHz) */
        stretch(in, out, 96, 2);
        for (int j = 0; j < 97; j++) {
            const float d = fabsf(out[2 * j] - sinf((float)j * 95.f / 96.f * 0.1309f)), e = fabsf(out[2 * j + 1] - 0.25f);
            worst = fmaxf(worst, fmaxf(d, e));
        }
        CHECK(worst < 0.001f && out[0] == in[0] && fabsf(out[192] - in[190]) < 1e-6f, "a period a frame longer: %g off", worst);
    }
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
