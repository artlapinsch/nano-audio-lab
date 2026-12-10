/*
 * nal_math.c: see nal_math.h.
 *
 * The quadrant sine series follows the same idea as NanoApps' Entrain
 * (apps/entrain/core/osc.c, MIT, copyright nfzerox, Merquice, Raphmatt).
 */

#include "nal_math.h"

/* sin(x) for x in [0, pi/2]. Seven Taylor terms keep the error under 1e-9. */
static double sin_quadrant(double x)
{
    double x2 = x * x;
    double t = x;
    double sum = t;
    t *= -x2 / (2 * 3);   sum += t;
    t *= -x2 / (4 * 5);   sum += t;
    t *= -x2 / (6 * 7);   sum += t;
    t *= -x2 / (8 * 9);   sum += t;
    t *= -x2 / (10 * 11); sum += t;
    t *= -x2 / (12 * 13); sum += t;
    return sum;
}

double nal_sin_turns(double turns)
{
    double f = turns - (double)(long long)turns;
    if (f < 0.0) f += 1.0;
    if (f <= 0.25) return  sin_quadrant(f * NAL_TWO_PI);
    if (f <= 0.50) return  sin_quadrant((0.5 - f) * NAL_TWO_PI);
    if (f <= 0.75) return -sin_quadrant((f - 0.5) * NAL_TWO_PI);
    return                -sin_quadrant((1.0 - f) * NAL_TWO_PI);
}

double nal_cos_turns(double turns)
{
    return nal_sin_turns(turns + 0.25);
}

double nal_exp(double x)
{
    /* Halve until small, sum the series, then square back up. */
    int halvings = 0;
    while (x > 0.5 || x < -0.5) {
        x *= 0.5;
        halvings++;
    }
    double term = 1.0, sum = 1.0;
    for (int k = 1; k <= 14; k++) {
        term *= x / k;
        sum += term;
    }
    while (halvings-- > 0) sum *= sum;
    return sum;
}

double nal_tanh(double x)
{
    if (x > 20.0) return 1.0;
    if (x < -20.0) return -1.0;
    double e = nal_exp(2.0 * x);
    return (e - 1.0) / (e + 1.0);
}

long nal_lround(double x)
{
    return x < 0.0 ? (long)(x - 0.5) : (long)(x + 0.5);
}

uint32_t nal_isqrt64(uint64_t v)
{
    uint64_t r = 0, bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (uint32_t)r;
}
