/*
 * test_core: host tests for core/. Uses libm for the reference, core does not.
 *
 * 1. Loop-exact phase: after `frames` steps every accumulator is back home.
 * 2. Loop planning stays inside the 768 KiB budget.
 * 3. Seamless: render two loops in one go. The second must equal the first.
 *    The second loop is what follows the loop point in a continuous render,
 *    so equality proves the loop point is exactly as smooth as the inside.
 * 4. Accuracy: the wavetable voices against the prototype's exact additive
 *    formula, for the tonal mix. Reported as SNR in dB.
 * 5. Level: peak lands at 0.89 full scale, like the prototype.
 * 6. Deterministic: two renders are identical.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nal_drone.h"
#include "nal_math.h"
#include "nal_presets.h"

static int g_fail;
static nal_drone_t g_d;

#define CHECK(cond, ...) do { \
    if (!(cond)) { g_fail++; printf("  FAIL: " __VA_ARGS__); printf("\n"); } \
} while (0)

static void test_lphase(void)
{
    printf("lphase: whole cycles return home\n");
    const uint32_t frames[] = { 176400, 176399, 1000, 7 };
    const uint32_t cycles[] = { 1, 2, 1175, 7039, 9999, 3 };
    for (size_t f = 0; f < sizeof frames / sizeof *frames; f++)
        for (size_t c = 0; c < sizeof cycles / sizeof *cycles; c++) {
            nal_lphase_t p;
            nal_lphase_init(&p, cycles[c], frames[f], 0.37);
            uint32_t start = p.phase;
            for (uint32_t i = 0; i < frames[f]; i++) nal_lphase_next(&p);
            CHECK(p.phase == start && p.rem == 0,
                  "cycles %u frames %u: phase %u vs %u", cycles[c],
                  frames[f], p.phase, start);
        }
}

static void test_plan(void)
{
    printf("loop plan: default lengths and budget\n");
    const uint32_t rates[] = { 11025, 22050, 44100 };
    const uint32_t want[] = { 16, 8, 4 };
    for (int i = 0; i < 3; i++) {
        nal_loop_t lp;
        CHECK(nal_loop_plan(&lp, rates[i], 0) == 0, "plan %u", rates[i]);
        CHECK(lp.seconds == want[i], "rate %u: %u s", rates[i], lp.seconds);
        CHECK(nal_loop_bytes(&lp) <= NAL_LOOP_BUDGET_BYTES, "over budget");
    }
    nal_loop_t lp;
    CHECK(nal_loop_plan(&lp, 11025, 20) != 0, "20 s at 11025 should be over budget");
    CHECK(nal_loop_plan(&lp, 48000, 0) != 0, "48000 is not a supported rate");
}

/* The prototype's tonal left channel, exact, in double. Uses the same
   quantized frequencies and phases as the core, so only the wavetable
   approximation and integer rounding differ. */
static double reference_left(const nal_drone_t *d, uint32_t frame)
{
    const nal_drone_params_t *p = &d->p;
    double L = d->loop.seconds, rate = d->loop.rate;
    double t = frame / rate;
    double nyq = 0.95 * rate / 2.0;
    double cut = p->cut_lo_hz + (p->cut_hi_hz - p->cut_lo_hz)
               * (0.5 + 0.5 * sin(2 * M_PI * p->cut_cycles * t / L + p->seed_phase));
    double sum = 0.0;
    for (int i = 0; i < d->voices; i++) {
        double g = 1.0 / (1.0 + 0.35 * i);
        double br = 0.75 + 0.25 * (0.5 + 0.5 * sin(2 * M_PI * (i + 1) * t / L + 1.3 * i));
        double fa = nal_drone_voice_hz(d, i, 0), fb = nal_drone_voice_hz(d, i, 1);
        double a = 0.0, b = 0.0;
        for (int k = 1; k < 160 && k * fa < nyq; k++) {
            double base = k == 1 ? 1.0 : p->shape / k;
            if (base <= 1e-4) continue;
            double ra = k * fa / cut, rb = k * fb / cut;
            a += base / (1 + ra * ra * ra * ra) * sin(2 * M_PI * k * fa * t + 0.7 * i * k);
            b += base / (1 + rb * rb * rb * rb) * sin(2 * M_PI * k * fb * t + 1.9 * i * k);
        }
        double pan = p->width * ((i % 2) ? 0.5 : -0.5);
        sum += g * br * (a * (1 - pan) + b * (1 + pan)) / 2;
    }
    return sum;
}

static void test_accuracy(int idx, uint32_t rate)
{
    if (nal_drone_prepare(&g_d, &nal_presets[idx], rate) != 0) {
        CHECK(0, "prepare %s", nal_presets[idx].name);
        return;
    }
    /* Three windows: start, a third in, near the end. */
    uint32_t n = g_d.loop.frames, win = 4096;
    uint32_t starts[] = { 0, n / 3, n - win };
    double worst = 1e9;
    for (int w = 0; w < 3; w++) {
        nal_drone_rewind(&g_d);
        for (uint32_t i = 0; i < starts[w]; i++) {
            int32_t l, r;
            nal_drone_tonal_next(&g_d, &l, &r);
        }
        double sxy = 0, sxx = 0, syy = 0;
        static double ref[4096], got[4096];
        for (uint32_t i = 0; i < win; i++) {
            int32_t l, r;
            nal_drone_tonal_next(&g_d, &l, &r);
            got[i] = l;
            ref[i] = reference_left(&g_d, starts[w] + i);
            sxy += ref[i] * got[i];
            sxx += ref[i] * ref[i];
        }
        double gain = sxy / sxx, err = 0;
        for (uint32_t i = 0; i < win; i++) {
            double e = got[i] - gain * ref[i];
            err += e * e;
            syy += got[i] * got[i];
        }
        double snr = 10 * log10(syy / (err + 1e-12));
        if (snr < worst) worst = snr;
    }
    printf("  %-11s %5u Hz  tonal SNR vs exact additive: %5.1f dB\n",
           nal_presets[idx].name, rate, worst);
    CHECK(worst > 40.0, "%s: SNR %.1f dB is too low", nal_presets[idx].name, worst);
}

static void test_seamless(int idx, uint32_t rate)
{
    if (nal_drone_prepare(&g_d, &nal_presets[idx], rate) != 0) {
        CHECK(0, "prepare %s", nal_presets[idx].name);
        return;
    }
    uint32_t n = g_d.loop.frames;
    int16_t *two = malloc((size_t)n * 4 * sizeof *two);
    int16_t *one = malloc((size_t)n * 2 * sizeof *one);
    nal_drone_render(&g_d, two, 2 * n);
    nal_drone_render(&g_d, one, n);

    int maxdiff = 0, peak = 0;
    uint32_t ndiff = 0;
    for (uint32_t i = 0; i < 2 * n; i++) {
        int d = abs(two[i] - two[2 * n + i]);
        if (d > maxdiff) maxdiff = d;
        ndiff += d != 0;
        if (abs(two[i]) > peak) peak = abs(two[i]);
    }
    int same = !memcmp(one, two, (size_t)n * 2 * sizeof *one);

    /* Streaming in the device backend's 250 ms chunks must give the same
       samples as one long render, wherever the chunk edges fall. */
    nal_drone_rewind(&g_d);
    const uint32_t chunk = 5512;
    for (uint32_t at = 0; at < n; at += chunk) {
        uint32_t len = n - at < chunk ? n - at : chunk;
        nal_drone_stream(&g_d, one + (size_t)at * 2, len);
    }
    int chunked = !memcmp(one, two, (size_t)n * 2 * sizeof *one);
    CHECK(chunked, "%s: chunked streaming differs from one render",
          nal_presets[idx].name);
    printf("  %-11s %5u Hz  loop 2 vs loop 1: max diff %d LSB (%u samples differ)  peak %d  repeatable %s\n",
           nal_presets[idx].name, rate, maxdiff, ndiff, peak, same ? "yes" : "no");
    CHECK(maxdiff <= 1, "%s: loop point is not seamless", nal_presets[idx].name);
    CHECK(same, "%s: render is not deterministic", nal_presets[idx].name);
    int target = (int)(0.89 * 32767);
    CHECK(abs(peak - target) <= 40, "%s: peak %d, want about %d",
          nal_presets[idx].name, peak, target);
    free(two);
    free(one);
}

int main(void)
{
    test_lphase();
    test_plan();
    printf("seamless loop point (continuous render vs loop restart):\n");
    for (int i = 0; i < NAL_PRESET_COUNT; i++) {
        test_seamless(i, 11025);
        test_seamless(i, 22050);
    }
    printf("accuracy:\n");
    for (int i = 0; i < NAL_PRESET_COUNT; i++) test_accuracy(i, 11025);
    test_accuracy(2, 22050);

    printf(g_fail ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", g_fail);
    return g_fail ? 1 : 0;
}
