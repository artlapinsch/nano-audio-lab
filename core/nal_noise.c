/*
 * nal_noise.c: see nal_noise.h.
 */

#include "nal_noise.h"
#include "nal_math.h"

/* Butterworth 4th order as two biquads with these Q values. */
static const double BW4_Q[2] = { 0.54119610, 1.30656296 };

static int32_t to_q29(double v)
{
    return (int32_t)nal_lround(v * (double)(1L << NAL_BIQUAD_FRAC));
}

/* RBJ cookbook lowpass or highpass, normalized by a0. */
static void design(nal_biquad_t *b, int highpass, double f0, double q,
                   uint32_t rate)
{
    double w = f0 / (double)rate;           /* in turns */
    double cs = nal_cos_turns(w);
    double sn = nal_sin_turns(w);
    double alpha = sn / (2.0 * q);
    double a0 = 1.0 + alpha;
    double b0, b1;
    if (highpass) {
        b0 = (1.0 + cs) / 2.0;
        b1 = -(1.0 + cs);
    } else {
        b0 = (1.0 - cs) / 2.0;
        b1 = 1.0 - cs;
    }
    b->b0 = to_q29(b0 / a0);
    b->b1 = to_q29(b1 / a0);
    b->b2 = to_q29(b0 / a0);
    b->a1 = to_q29(-2.0 * cs / a0);
    b->a2 = to_q29((1.0 - alpha) / a0);
    b->x1 = b->x2 = b->y1 = b->y2 = 0;
}

static inline int32_t biquad_run(nal_biquad_t *b, int32_t x)
{
    int64_t acc = (int64_t)b->b0 * x
                + (int64_t)b->b1 * b->x1
                + (int64_t)b->b2 * b->x2
                - (int64_t)b->a1 * b->y1
                - (int64_t)b->a2 * b->y2;
    int32_t y = (int32_t)((acc + (1LL << (NAL_BIQUAD_FRAC - 1)))
                          >> NAL_BIQUAD_FRAC);
    b->x2 = b->x1; b->x1 = x;
    b->y2 = b->y1; b->y1 = y;
    return y;
}

void nal_bandnoise_init(nal_bandnoise_t *n, uint32_t seed, double lo_hz,
                        double hi_hz, uint32_t rate, uint32_t frames)
{
    double top = 0.45 * (double)rate;
    if (hi_hz > top) hi_hz = top;
    if (lo_hz < 10.0) lo_hz = 10.0;
    if (lo_hz > hi_hz * 0.9) lo_hz = hi_hz * 0.9;

    design(&n->sec[0], 1, lo_hz, BW4_Q[0], rate);
    design(&n->sec[1], 1, lo_hz, BW4_Q[1], rate);
    design(&n->sec[2], 0, hi_hz, BW4_Q[0], rate);
    design(&n->sec[3], 0, hi_hz, BW4_Q[1], rate);
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++)
        for (int k = 0; k < 4; k++) n->start_state[s][k] = 0;

    n->seed = seed ? seed : 1u;
    n->frames = frames ? frames : 1u;
    nal_bandnoise_rewind(n);
}

void nal_bandnoise_rewind(nal_bandnoise_t *n)
{
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++) {
        nal_biquad_t *b = &n->sec[s];
        b->x1 = n->start_state[s][0];
        b->x2 = n->start_state[s][1];
        b->y1 = n->start_state[s][2];
        b->y2 = n->start_state[s][3];
    }
    n->rng = n->seed;
    n->pos = 0;
}

int32_t nal_bandnoise_next(nal_bandnoise_t *n)
{
    if (n->pos == n->frames) {          /* loop point: replay the same input */
        n->rng = n->seed;
        n->pos = 0;
    }
    n->pos++;

    uint32_t r = n->rng;                /* xorshift32 */
    r ^= r << 13;
    r ^= r >> 17;
    r ^= r << 5;
    n->rng = r;

    int32_t x = (int32_t)r >> 11;       /* white, +-2^20 */
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++)
        x = biquad_run(&n->sec[s], x);
    return x;
}

int32_t nal_bandnoise_prime(nal_bandnoise_t *n)
{
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++)
        for (int k = 0; k < 4; k++) n->start_state[s][k] = 0;
    nal_bandnoise_rewind(n);

    for (uint32_t i = 0; i < n->frames; i++) nal_bandnoise_next(n);
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++) {
        n->start_state[s][0] = n->sec[s].x1;
        n->start_state[s][1] = n->sec[s].x2;
        n->start_state[s][2] = n->sec[s].y1;
        n->start_state[s][3] = n->sec[s].y2;
    }
    nal_bandnoise_rewind(n);

    int32_t peak = 1;
    for (uint32_t i = 0; i < n->frames; i++) {
        int32_t v = nal_bandnoise_next(n);
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    nal_bandnoise_rewind(n);
    return peak;
}

int32_t nal_bandnoise_warm(nal_bandnoise_t *n, uint32_t settle,
                           uint32_t measure)
{
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++)
        for (int k = 0; k < 4; k++) n->start_state[s][k] = 0;
    nal_bandnoise_rewind(n);
    for (uint32_t i = 0; i < settle; i++) nal_bandnoise_next(n);
    for (int s = 0; s < NAL_NOISE_SECTIONS; s++) {
        n->start_state[s][0] = n->sec[s].x1;
        n->start_state[s][1] = n->sec[s].x2;
        n->start_state[s][2] = n->sec[s].y1;
        n->start_state[s][3] = n->sec[s].y2;
    }
    n->seed = n->rng;

    uint64_t sum = 0;
    for (uint32_t i = 0; i < measure; i++) {
        int64_t v = nal_bandnoise_next(n);
        sum += (uint64_t)(v * v);
    }
    nal_bandnoise_rewind(n);
    uint32_t rms = nal_isqrt64(sum / (measure ? measure : 1));
    return rms ? (int32_t)rms : 1;
}
