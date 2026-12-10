/*
 * nal_drone.c: see nal_drone.h.
 */

#include "nal_drone.h"
#include "nal_math.h"

#define LN2 0.69314718055994530942
#define MAX_HARMONICS 160

static int32_t q15(double v)
{
    long q = nal_lround(v * 32768.0);
    if (q > 32767) q = 32767;
    if (q < -32768) q = -32768;
    return (int32_t)q;
}

/* Build the voice's wavetables, one per cutoff level, with the prototype's
   additive recipe: harmonic k has amplitude 1 (k = 1) or shape / k, times a
   soft 4th-order rolloff 1 / (1 + (k f / cutoff)^4), up to 0.95 Nyquist.
   Returns the real peak amplitude across all levels, so voices can be
   balanced after each table set is scaled to full int16 range. */
static double build_tables(nal_drone_t *d, int vi, double f, double nyq)
{
    const nal_drone_params_t *p = &d->p;
    int32_t aq[NAL_DRONE_LEVELS];

    for (int j = 0; j < NAL_DRONE_LEVELS; j++)
        for (int i = 0; i < NAL_WT_SIZE; i++) d->scratch[j][i] = 0;

    for (int k = 1; k < MAX_HARMONICS && k * f < nyq; k++) {
        double base = k == 1 ? 1.0 : p->shape / k;
        if (base <= 1e-4) continue;
        for (int j = 0; j < NAL_DRONE_LEVELS; j++) {
            double cut = p->cut_lo_hz + (p->cut_hi_hz - p->cut_lo_hz)
                         * j / (NAL_DRONE_LEVELS - 1);
            double r = k * f / cut;
            double r2 = r * r;
            aq[j] = q15(base / (1.0 + r2 * r2));
        }
        /* Exact table entries, no interpolation: k * i wraps in the table. */
        for (int i = 0; i < NAL_WT_SIZE; i++) {
            int32_t s = nal_sine_table[(k * i) & (NAL_WT_SIZE - 1)];
            for (int j = 0; j < NAL_DRONE_LEVELS; j++)
                d->scratch[j][i] += (aq[j] * s) >> 8;
        }
    }

    int32_t mx = 1;
    for (int j = 0; j < NAL_DRONE_LEVELS; j++)
        for (int i = 0; i < NAL_WT_SIZE; i++) {
            int32_t a = d->scratch[j][i];
            if (a < 0) a = -a;
            if (a > mx) mx = a;
        }

    for (int j = 0; j < NAL_DRONE_LEVELS; j++) {
        int16_t *t = d->table[vi][j];
        for (int i = 0; i < NAL_WT_SIZE; i++)
            t[i] = (int16_t)(((int64_t)d->scratch[j][i] * 32767) / mx);
        t[NAL_WT_SIZE] = t[0];
    }
    /* scratch units: amplitude * 32768 * 32767 / 256 */
    return (double)mx * 256.0 / (32768.0 * 32767.0);
}

static void build_saturation(nal_drone_t *d)
{
    double norm = 0.89 * 32767.0 / nal_tanh(1.2);
    for (int i = 0; i <= NAL_SAT_SIZE; i++)
        d->sat[i] = (int16_t)nal_lround(
            nal_tanh(1.2 * i / NAL_SAT_SIZE) * norm);
    d->sat[NAL_SAT_SIZE + 1] = d->sat[NAL_SAT_SIZE];
}

void nal_drone_rewind(nal_drone_t *d)
{
    for (int i = 0; i < d->voices; i++) {
        nal_lphase_rewind(&d->v[i].osc_a);
        nal_lphase_rewind(&d->v[i].osc_b);
        nal_lphase_rewind(&d->v[i].breathe);
    }
    nal_lphase_rewind(&d->cut_lfo);
    nal_lphase_rewind(&d->swell_l);
    nal_lphase_rewind(&d->swell_r);
    if (d->p.noise > 0.0) {
        nal_bandnoise_rewind(&d->noise_l);
        nal_bandnoise_rewind(&d->noise_r);
    }
}

void nal_drone_tonal_next(nal_drone_t *d, int32_t *lout, int32_t *rout)
{
    /* Cutoff sweep position picks two neighbouring tables and a blend. */
    uint32_t pos = (uint32_t)nal_lfo_q15(nal_lphase_next(&d->cut_lfo))
                   * (NAL_DRONE_LEVELS - 1);
    int j = (int)(pos >> 15);
    int32_t w = (int32_t)(pos & 0x7FFFu);

    int32_t lsum = 0, rsum = 0;
    for (int i = 0; i < d->voices; i++) {
        nal_drone_voice_t *v = &d->v[i];
        const int16_t *t0 = d->table[i][j];
        const int16_t *t1 = d->table[i][j + 1];

        uint32_t pa = nal_lphase_next(&v->osc_a);
        uint32_t pb = nal_lphase_next(&v->osc_b);
        int32_t a0 = nal_table_lookup(t0, pa), a1 = nal_table_lookup(t1, pa);
        int32_t b0 = nal_table_lookup(t0, pb), b1 = nal_table_lookup(t1, pb);
        int32_t a = a0 + (((a1 - a0) * w) >> 15);
        int32_t b = b0 + (((b1 - b0) * w) >> 15);

        /* 0.75 + 0.25 * lfo */
        int32_t br = 24576 + (nal_lfo_q15(nal_lphase_next(&v->breathe)) >> 2);
        int32_t gb = (v->gain_q15 * br) >> 15;

        int32_t l = (a * v->la + b * v->lb) >> 15;
        int32_t r = (a * v->ra + b * v->rb) >> 15;
        lsum += (l * gb) >> 15;
        rsum += (r * gb) >> 15;
    }
    *lout = lsum;
    *rout = rsum;
}

/* Tonal mix plus the noise layer, before normalization. */
static void mix_next(nal_drone_t *d, int32_t *lout, int32_t *rout)
{
    int32_t l, r;
    nal_drone_tonal_next(d, &l, &r);
    if (d->p.noise > 0.0) {
        /* swell: 0.6 + 0.4 * lfo */
        int32_t gl = 19661 + ((nal_lfo_q15(nal_lphase_next(&d->swell_l))
                               * 13107) >> 15);
        int32_t gr = 19661 + ((nal_lfo_q15(nal_lphase_next(&d->swell_r))
                               * 13107) >> 15);
        int64_t nl = ((int64_t)nal_bandnoise_next(&d->noise_l) * gl) >> 15;
        int64_t nr = ((int64_t)nal_bandnoise_next(&d->noise_r) * gr) >> 15;
        l += (int32_t)((nl * d->noise_k_l) >> 16);
        r += (int32_t)((nr * d->noise_k_r) >> 16);
    }
    *lout = l;
    *rout = r;
}

int nal_drone_prepare(nal_drone_t *d, const nal_drone_params_t *p,
                      uint32_t rate)
{
    if (!rate) rate = p->rate;
    if (nal_loop_plan(&d->loop, rate, 0) != 0) return -1;
    if (p->voices < 1 || p->voices > NAL_DRONE_MAX_VOICES) return -1;
    if (p->cut_lo_hz <= 0.0 || p->cut_hi_hz < p->cut_lo_hz) return -1;
    if (p->root_hz <= 0.0) return -1;

    nal_osc_init();
    d->p = *p;
    d->voices = p->voices;

    uint32_t n = d->loop.frames;
    double nyq = 0.95 * rate / 2.0;
    double level[NAL_DRONE_MAX_VOICES];
    double lmax = 0.0;

    for (int i = 0; i < d->voices; i++) {
        nal_drone_voice_t *v = &d->v[i];
        double f  = p->root_hz * nal_exp(p->semis[i] / 12.0 * LN2);
        double ft = f + p->detune_hz * (1.0 + 0.3 * i);
        v->cycles_a = nal_loop_cycles(&d->loop, f);
        v->cycles_b = nal_loop_cycles(&d->loop, ft);
        nal_lphase_init(&v->osc_a, v->cycles_a, n, i * 0.7 / NAL_TWO_PI);
        nal_lphase_init(&v->osc_b, v->cycles_b, n, i * 1.9 / NAL_TWO_PI);
        nal_lphase_init(&v->breathe, (uint32_t)(i + 1), n,
                        i * 1.3 / NAL_TWO_PI);

        /* The twin shares the voice's tables: it is under 1 Hz away. */
        double peak = build_tables(d, i, nal_loop_hz(&d->loop, v->cycles_a),
                                   nyq);
        level[i] = peak / (1.0 + 0.35 * i);
        if (level[i] > lmax) lmax = level[i];

        double pan = p->width * ((i % 2) ? 0.5 : -0.5);
        v->la = q15((1.0 - pan) / 2.0);
        v->lb = q15((1.0 + pan) / 2.0);
        v->ra = v->lb;
        v->rb = v->la;
    }
    for (int i = 0; i < d->voices; i++)
        d->v[i].gain_q15 = q15(level[i] / lmax * (32767.0 / 32768.0));

    nal_lphase_init(&d->cut_lfo, p->cut_cycles ? p->cut_cycles : 1, n,
                    p->seed_phase / NAL_TWO_PI);
    nal_lphase_init(&d->swell_l, 1, n, 0.0);
    nal_lphase_init(&d->swell_r, 1, n, 0.5);
    build_saturation(d);

    int32_t npk_l = 1, npk_r = 1;
    if (p->noise > 0.0) {
        nal_bandnoise_init(&d->noise_l, 0x9E3779B9u, p->noise_lo_hz,
                           p->noise_hi_hz, rate, n);
        nal_bandnoise_init(&d->noise_r, 0x7F4A7C15u, p->noise_lo_hz,
                           p->noise_hi_hz, rate, n);
        npk_l = nal_bandnoise_prime(&d->noise_l);
        npk_r = nal_bandnoise_prime(&d->noise_r);
    }

    /* Measuring pass: tonal peaks per channel, as the prototype scales the
       noise layer against them. */
    nal_drone_rewind(d);
    int32_t pl = 1, pr = 1;
    for (uint32_t k = 0; k < n; k++) {
        int32_t l, r;
        nal_drone_tonal_next(d, &l, &r);
        if (l < 0) l = -l;
        if (r < 0) r = -r;
        if (l > pl) pl = l;
        if (r > pr) pr = r;
    }
    d->tonal_peak_l = pl;
    d->tonal_peak_r = pr;

    double noise = p->noise > 0.0 ? p->noise : 0.0;
    d->noise_k_l = (int32_t)nal_lround(noise * pl / npk_l * 65536.0);
    d->noise_k_r = (int32_t)nal_lround(noise * pr / npk_r * 65536.0);

    /* The prototype normalizes the final mix by its loudest sample. Without
       noise that is the tonal peak. With noise it takes a second pass. */
    int32_t mp = pl > pr ? pl : pr;
    if (p->noise > 0.0) {
        nal_drone_rewind(d);
        mp = 1;
        for (uint32_t k = 0; k < n; k++) {
            int32_t l, r;
            mix_next(d, &l, &r);
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if (l > mp) mp = l;
            if (r > mp) mp = r;
        }
    }
    d->mix_peak = mp;
    /* Saturation table position in Q15: |mix| * NAL_SAT_SIZE / mix_peak. */
    d->sat_scale = ((uint64_t)NAL_SAT_SIZE << 31) / (uint32_t)mp;

    nal_drone_rewind(d);
    return 0;
}

/* y = tanh(1.2 x / peak) / tanh(1.2) * 0.89, from the table. */
static inline int16_t saturate(const nal_drone_t *d, int32_t v)
{
    uint32_t a = (uint32_t)(v < 0 ? -v : v);
    uint32_t pos = (uint32_t)(((uint64_t)a * d->sat_scale) >> 16);
    uint32_t idx = pos >> 15;
    int32_t fr = (int32_t)(pos & 0x7FFFu);
    if (idx >= NAL_SAT_SIZE) { idx = NAL_SAT_SIZE; fr = 0; }
    int32_t y0 = d->sat[idx], y1 = d->sat[idx + 1];
    int32_t y = y0 + (((y1 - y0) * fr) >> 15);
    return (int16_t)(v < 0 ? -y : y);
}

void nal_drone_stream(nal_drone_t *d, int16_t *out, uint32_t frames)
{
    for (uint32_t k = 0; k < frames; k++) {
        int32_t l, r;
        mix_next(d, &l, &r);
        out[2 * k] = saturate(d, l);
        out[2 * k + 1] = saturate(d, r);
    }
}

void nal_drone_render(nal_drone_t *d, int16_t *out, uint32_t frames)
{
    nal_drone_rewind(d);
    nal_drone_stream(d, out, frames);
}

double nal_drone_voice_hz(const nal_drone_t *d, int i, int twin)
{
    if (i < 0 || i >= d->voices) return 0.0;
    return nal_loop_hz(&d->loop, twin ? d->v[i].cycles_b : d->v[i].cycles_a);
}
