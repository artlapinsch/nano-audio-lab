/*
 * nal_drone.c: see nal_drone.h.
 */

#include "nal_drone.h"
#include "nal_math.h"

#define LN2 0.69314718055994530942
#define MAX_HARMONICS 160
#define HALF (NAL_WT_SIZE / 2)

/* Noise peak over RMS. Stream mode measures only the RMS of a short stretch
   and assumes this ratio, which is what a full 8 s loop shows. */
#define NOISE_CREST 4.6

/* Default noise band when a drone without one gets noise turned up. */
#define NOISE_LO_DEFAULT 200.0
#define NOISE_HI_DEFAULT 2500.0

enum { PASS_SETUP, PASS_TONAL, PASS_MIX, PASS_DONE };

static int32_t q15(double v)
{
    long q = nal_lround(v * 32768.0);
    if (q > 32767) q = 32767;
    if (q < -32768) q = -32768;
    return (int32_t)q;
}

static uint32_t at_least_1(double v)
{
    long c = nal_lround(v);
    return c < 1 ? 1u : (uint32_t)c;
}

/* Build voice vi's wavetables, one per cutoff level, with the prototype's
   additive recipe: harmonic k has amplitude 1 (k = 1) or shape / k, times a
   soft 4th-order rolloff 1 / (1 + (k f / cutoff)^4), up to 0.95 Nyquist.
   Sets the voice's real peak amplitude across all levels, so voices can be
   balanced after each table set is scaled to full int16 range.

   A sum of sines is odd around the half table, so only the first half is
   summed and the second half mirrored. */
static void build_tables(nal_drone_t *d, int vi)
{
    nal_drone_voice_t *v = &d->v[vi];
    const double f = v->tab_hz, nyq = v->tab_nyq;
    int32_t aq[NAL_DRONE_LEVELS];

    for (int i = 0; i < HALF; i++)
        for (int j = 0; j < NAL_DRONE_LEVELS; j++) d->scratch[i][j] = 0;

    for (int k = 1; k < MAX_HARMONICS && k * f < nyq; k++) {
        double base = k == 1 ? 1.0 : v->tab_shape / k;
        if (base <= 1e-4) continue;
        int lo = NAL_DRONE_LEVELS;
        for (int j = NAL_DRONE_LEVELS - 1; j >= 0; j--) {
            double cut = v->tab_lo + (v->tab_hi - v->tab_lo)
                         * j / (NAL_DRONE_LEVELS - 1);
            double r = k * f / cut;
            double r2 = r * r;
            aq[j] = q15(base / (1.0 + r2 * r2));
            if (aq[j]) lo = j;
        }
        /* Amplitudes only fall from here on, at every level. */
        if (lo == NAL_DRONE_LEVELS) break;

        /* Exact table entries, no interpolation: k * i wraps in the table. */
        for (int i = 1; i < HALF; i++) {
            int32_t s = nal_sine_table[(k * i) & (NAL_WT_SIZE - 1)];
            int32_t *row = d->scratch[i];
            for (int j = lo; j < NAL_DRONE_LEVELS; j++)
                row[j] += (aq[j] * s) >> 8;
        }
    }

    int32_t mx = 1;
    for (int i = 1; i < HALF; i++)
        for (int j = 0; j < NAL_DRONE_LEVELS; j++) {
            int32_t a = d->scratch[i][j];
            if (a < 0) a = -a;
            if (a > mx) mx = a;
        }

    /* Scale to full range by one multiply per entry, not a division. */
    int64_t mul = ((int64_t)32767 << 30) / mx;
    for (int j = 0; j < NAL_DRONE_LEVELS; j++) {
        int16_t *t = d->table[vi][j];
        t[0] = 0;
        t[HALF] = 0;
        for (int i = 1; i < HALF; i++) {
            int64_t a = d->scratch[i][j];
            int32_t m = (int32_t)(((a < 0 ? -a : a) * mul) >> 30);
            t[i] = (int16_t)(a < 0 ? -m : m);
            t[NAL_WT_SIZE - i] = (int16_t)(a < 0 ? m : -m);
        }
        t[NAL_WT_SIZE] = t[0];
    }
    /* scratch units: amplitude * 32768 * 32767 / 256 */
    v->tab_peak = (double)mx * 256.0 / (32768.0 * 32767.0);
    v->built = 1;
}

/* y = tanh(1.2 x) / tanh(1.2) * 0.89 for x = |mix| / mix_peak, x up to 1.5.
   Past 1.5 it holds the last value. Stream mode only estimates the peak,
   so the curve has to keep going a little past 1. */
static void build_saturation(nal_drone_t *d)
{
    double norm = 0.89 * 32767.0 / nal_tanh(1.2);
    for (int i = 0; i <= NAL_SAT_SIZE; i++) {
        long y = nal_lround(nal_tanh(1.2 * i / NAL_SAT_ONE) * norm);
        d->sat[i] = (int16_t)(y > 32767 ? 32767 : y);   /* past ~1.45 */
    }
    d->sat[NAL_SAT_SIZE + 1] = d->sat[NAL_SAT_SIZE];
}

static void osc_rewind(nal_drone_t *d)
{
    for (int i = 0; i < d->voices; i++) {
        nal_lphase_rewind(&d->v[i].osc_a);
        nal_lphase_rewind(&d->v[i].osc_b);
        nal_lphase_rewind(&d->v[i].breathe);
    }
    nal_lphase_rewind(&d->cut_lfo);
    nal_lphase_rewind(&d->swell_l);
    nal_lphase_rewind(&d->swell_r);
}

static void osc_stride(nal_drone_t *d, uint32_t stride)
{
    for (int i = 0; i < d->voices; i++) {
        nal_lphase_stride(&d->v[i].osc_a, stride);
        nal_lphase_stride(&d->v[i].osc_b, stride);
        nal_lphase_stride(&d->v[i].breathe, stride);
    }
    nal_lphase_stride(&d->cut_lfo, stride);
    nal_lphase_stride(&d->swell_l, stride);
    nal_lphase_stride(&d->swell_r, stride);
}

void nal_drone_rewind(nal_drone_t *d)
{
    osc_rewind(d);
    if (d->noise_on && d->mode == NAL_DRONE_LOOP) {
        nal_bandnoise_rewind(&d->noise_l);
        nal_bandnoise_rewind(&d->noise_r);
    }
    d->pos = 0;
}

void nal_drone_seek(nal_drone_t *d, uint32_t frame)
{
    frame %= d->loop.frames;
    for (int i = 0; i < d->voices; i++) {
        nal_lphase_seek(&d->v[i].osc_a, frame);
        nal_lphase_seek(&d->v[i].osc_b, frame);
        nal_lphase_seek(&d->v[i].breathe, frame);
    }
    nal_lphase_seek(&d->cut_lfo, frame);
    nal_lphase_seek(&d->swell_l, frame);
    nal_lphase_seek(&d->swell_r, frame);
    d->pos = frame;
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

/* Tonal mix plus the noise layer (from nl / nr), before normalization. */
static void mix_next(nal_drone_t *d, nal_bandnoise_t *nl, nal_bandnoise_t *nr,
                     int32_t *lout, int32_t *rout)
{
    int32_t l, r;
    nal_drone_tonal_next(d, &l, &r);
    if (d->noise_on) {
        /* swell: 0.6 + 0.4 * lfo */
        int32_t gl = 19661 + ((nal_lfo_q15(nal_lphase_next(&d->swell_l))
                               * 13107) >> 15);
        int32_t gr = 19661 + ((nal_lfo_q15(nal_lphase_next(&d->swell_r))
                               * 13107) >> 15);
        int64_t xl = ((int64_t)nal_bandnoise_next(nl) * gl) >> 15;
        int64_t xr = ((int64_t)nal_bandnoise_next(nr) * gr) >> 15;
        l += (int32_t)((xl * d->noise_k_l) >> 16);
        r += (int32_t)((xr * d->noise_k_r) >> 16);
    }
    *lout = l;
    *rout = r;
}

static int same_noise(const nal_drone_t *a, const nal_drone_t *b)
{
    return a->noise_on && b->noise_on && a->loop.rate == b->loop.rate
           && a->noise_lo == b->noise_lo && a->noise_hi == b->noise_hi;
}

static int begin(nal_drone_t *d, const nal_drone_params_t *p, uint32_t rate,
                 int mode, const nal_drone_t *prev)
{
    if (!rate) rate = p->rate;
    if (prev == d) return -1;
    int planned = mode == NAL_DRONE_STREAM
        ? nal_loop_plan_stream(&d->loop, rate, NAL_DRONE_STREAM_SECONDS)
        : nal_loop_plan(&d->loop, rate, 0);
    if (planned != 0) return -1;
    if (p->voices < 1 || p->voices > NAL_DRONE_MAX_VOICES) return -1;
    if (p->cut_lo_hz <= 0.0 || p->cut_hi_hz < p->cut_lo_hz) return -1;
    if (p->root_hz <= 0.0) return -1;

    nal_osc_init();
    d->p = *p;
    d->mode = mode;
    d->voices = p->voices;
    d->pos = 0;

    uint32_t n = d->loop.frames;
    double move = p->move > 0.0 ? p->move : 1.0;
    if (mode == NAL_DRONE_STREAM)
        move *= (double)d->loop.seconds / NAL_DRONE_LFO_SECONDS;
    double nyq = 0.95 * rate / 2.0;

    for (int i = 0; i < d->voices; i++) {
        nal_drone_voice_t *v = &d->v[i];
        double f  = p->root_hz * nal_exp(p->semis[i] / 12.0 * LN2);
        double ft = f + p->detune_hz * (1.0 + 0.3 * i);
        v->cycles_a = nal_loop_cycles(&d->loop, f);
        v->cycles_b = nal_loop_cycles(&d->loop, ft);
        nal_lphase_init(&v->osc_a, v->cycles_a, n, i * 0.7 / NAL_TWO_PI);
        nal_lphase_init(&v->osc_b, v->cycles_b, n, i * 1.9 / NAL_TWO_PI);
        nal_lphase_init(&v->breathe, at_least_1((i + 1) * move), n,
                        i * 1.3 / NAL_TWO_PI);

        double pan = p->width * ((i % 2) ? 0.5 : -0.5);
        v->la = q15((1.0 - pan) / 2.0);
        v->lb = q15((1.0 + pan) / 2.0);
        v->ra = v->lb;
        v->rb = v->la;

        /* The twin shares the voice's tables: it is under 2 Hz away. */
        v->tab_hz = nal_loop_hz(&d->loop, v->cycles_a);
        v->tab_shape = p->shape;
        v->tab_lo = p->cut_lo_hz;
        v->tab_hi = p->cut_hi_hz;
        v->tab_nyq = nyq;
        v->built = 0;
        for (int k = 0; prev && k < prev->voices; k++) {
            const nal_drone_voice_t *o = &prev->v[k];
            if (o->built && o->tab_hz == v->tab_hz
                && o->tab_shape == v->tab_shape && o->tab_lo == v->tab_lo
                && o->tab_hi == v->tab_hi && o->tab_nyq == v->tab_nyq) {
                for (int j = 0; j < NAL_DRONE_LEVELS; j++)
                    for (int x = 0; x <= NAL_WT_SIZE; x++)
                        d->table[i][j][x] = prev->table[k][j][x];
                v->tab_peak = o->tab_peak;
                v->built = 1;
                break;
            }
        }
    }

    double cc = p->cut_cycles ? p->cut_cycles : 1;
    nal_lphase_init(&d->cut_lfo, at_least_1(cc * move), n,
                    p->seed_phase / NAL_TWO_PI);
    nal_lphase_init(&d->swell_l, at_least_1(move), n, 0.0);
    nal_lphase_init(&d->swell_r, at_least_1(move), n, 0.5);
    if (prev) {
        /* The curve is the same for every drone. */
        for (int i = 0; i < NAL_SAT_SIZE + 2; i++) d->sat[i] = prev->sat[i];
    } else {
        build_saturation(d);
    }

    d->noise_on = p->noise > 0.0;
    d->noise_lo = p->noise_lo_hz;
    d->noise_hi = p->noise_hi_hz;
    if (d->noise_hi <= d->noise_lo || d->noise_lo <= 0.0) {
        d->noise_lo = NOISE_LO_DEFAULT;
        d->noise_hi = NOISE_HI_DEFAULT;
    }
    if (d->noise_on) {
        if (mode == NAL_DRONE_LOOP) {
            nal_bandnoise_init(&d->noise_l, 0x9E3779B9u, d->noise_lo,
                               d->noise_hi, rate, n);
            nal_bandnoise_init(&d->noise_r, 0x7F4A7C15u, d->noise_lo,
                               d->noise_hi, rate, n);
            d->noise_pk_l = nal_bandnoise_prime(&d->noise_l);
            d->noise_pk_r = nal_bandnoise_prime(&d->noise_r);
        } else if (prev && same_noise(d, prev)) {
            /* Same band: carry on with the noise that is playing. */
            d->noise_l = prev->noise_l;
            d->noise_r = prev->noise_r;
            d->noise_pk_l = prev->noise_pk_l;
            d->noise_pk_r = prev->noise_pk_r;
        } else {
            nal_bandnoise_init(&d->noise_l, 0x9E3779B9u, d->noise_lo,
                               d->noise_hi, rate, NAL_NOISE_FREE);
            nal_bandnoise_init(&d->noise_r, 0x7F4A7C15u, d->noise_lo,
                               d->noise_hi, rate, NAL_NOISE_FREE);
            int32_t rl = nal_bandnoise_warm(&d->noise_l, rate / 4, rate / 2);
            int32_t rr = nal_bandnoise_warm(&d->noise_r, rate / 4, rate / 2);
            d->noise_pk_l = (int32_t)nal_lround(rl * NOISE_CREST);
            d->noise_pk_r = (int32_t)nal_lround(rr * NOISE_CREST);
        }
    }

    d->stride = mode == NAL_DRONE_STREAM ? NAL_DRONE_STRIDE : 1;
    d->job_voice = 0;
    d->job_pass = PASS_SETUP;
    d->job_k = 0;
    d->job_n = n / d->stride;
    return 0;
}

static void start_pass(nal_drone_t *d, int pass)
{
    d->job_pass = pass;
    d->job_k = 0;
    osc_rewind(d);
    if (pass == PASS_MIX) {
        /* Measure with copies, so the real noise is untouched. */
        d->job_nl = d->noise_l;
        d->job_nr = d->noise_r;
        if (d->mode == NAL_DRONE_LOOP) {
            nal_bandnoise_rewind(&d->job_nl);
            nal_bandnoise_rewind(&d->job_nr);
        }
    }
}

static void set_noise_scale(nal_drone_t *d)
{
    double noise = d->noise_on ? d->p.noise : 0.0;
    d->noise_k_l = (int32_t)nal_lround(
        noise * d->tonal_peak_l / d->noise_pk_l * 65536.0);
    d->noise_k_r = (int32_t)nal_lround(
        noise * d->tonal_peak_r / d->noise_pk_r * 65536.0);
}

int nal_drone_step(nal_drone_t *d, uint32_t budget)
{
    /* One voice's tables per step. */
    while (d->job_voice < d->voices) {
        int i = d->job_voice++;
        if (!d->v[i].built) {
            build_tables(d, i);
            return 0;
        }
    }

    if (d->job_pass == PASS_SETUP) {
        double level[NAL_DRONE_MAX_VOICES], lmax = 0.0;
        for (int i = 0; i < d->voices; i++) {
            level[i] = d->v[i].tab_peak / (1.0 + 0.35 * i);
            if (level[i] > lmax) lmax = level[i];
        }
        for (int i = 0; i < d->voices; i++)
            d->v[i].gain_q15 = q15(level[i] / lmax * (32767.0 / 32768.0));
        osc_stride(d, d->stride);
        d->tonal_peak_l = d->tonal_peak_r = 1;
        d->mix_peak = 1;
        start_pass(d, PASS_TONAL);
    }

    uint32_t end = budget ? d->job_k + budget : d->job_n;
    if (end > d->job_n) end = d->job_n;

    if (d->job_pass == PASS_TONAL) {
        /* Tonal peaks per channel: the prototype scales noise by them. */
        int32_t pl = d->tonal_peak_l, pr = d->tonal_peak_r;
        for (; d->job_k < end; d->job_k++) {
            int32_t l, r;
            nal_drone_tonal_next(d, &l, &r);
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if (l > pl) pl = l;
            if (r > pr) pr = r;
        }
        d->tonal_peak_l = pl;
        d->tonal_peak_r = pr;
        if (d->job_k < d->job_n) return 0;

        set_noise_scale(d);
        d->mix_peak = pl > pr ? pl : pr;
        if (!d->noise_on) {
            d->job_pass = PASS_DONE;
        } else {
            start_pass(d, PASS_MIX);
            return 0;
        }
    }

    if (d->job_pass == PASS_MIX) {
        /* The prototype normalizes the final mix by its loudest sample. */
        int32_t mp = d->job_k ? d->mix_peak : 1;
        for (; d->job_k < end; d->job_k++) {
            int32_t l, r;
            mix_next(d, &d->job_nl, &d->job_nr, &l, &r);
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if (l > mp) mp = l;
            if (r > mp) mp = r;
        }
        d->mix_peak = mp;
        if (d->job_k < d->job_n) return 0;
        d->job_pass = PASS_DONE;
    }

    /* Saturation table position in Q15: |mix| * NAL_SAT_ONE / mix_peak. */
    d->sat_scale = ((uint64_t)NAL_SAT_ONE << 31) / (uint32_t)d->mix_peak;
    osc_stride(d, 1);
    nal_drone_rewind(d);
    return 1;
}

int nal_drone_prepare(nal_drone_t *d, const nal_drone_params_t *p,
                      uint32_t rate)
{
    if (begin(d, p, rate, NAL_DRONE_LOOP, 0) != 0) return -1;
    while (!nal_drone_step(d, 0)) {}
    return 0;
}

int nal_drone_begin_stream(nal_drone_t *d, const nal_drone_params_t *p,
                           uint32_t rate, const nal_drone_t *prev)
{
    return begin(d, p, rate, NAL_DRONE_STREAM, prev);
}

int nal_drone_prepare_stream(nal_drone_t *d, const nal_drone_params_t *p,
                             uint32_t rate, const nal_drone_t *prev)
{
    if (begin(d, p, rate, NAL_DRONE_STREAM, prev) != 0) return -1;
    while (!nal_drone_step(d, 0)) {}
    return 0;
}

/* From the table built by build_saturation. */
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
        mix_next(d, &d->noise_l, &d->noise_r, &l, &r);
        out[2 * k] = saturate(d, l);
        out[2 * k + 1] = saturate(d, r);
    }
    d->pos = (uint32_t)(((uint64_t)d->pos + frames) % d->loop.frames);
}

uint32_t nal_drone_crossfade(nal_drone_t *a, nal_drone_t *b, int16_t *out,
                             uint32_t frames, uint32_t at, uint32_t len,
                             int16_t *tmp, uint32_t tmp_frames)
{
    while (frames) {
        uint32_t m = frames < tmp_frames ? frames : tmp_frames;
        nal_drone_stream(a, tmp, m);
        nal_drone_stream(b, out, m);
        for (uint32_t k = 0; k < m; k++, at++) {
            if (at >= len) continue;
            int32_t g = (int32_t)(((uint64_t)at << 15) / len);   /* b's share */
            for (int c = 0; c < 2; c++) {
                int32_t x = tmp[2 * k + c], y = out[2 * k + c];
                out[2 * k + c] = (int16_t)(x + (((y - x) * g) >> 15));
            }
        }
        out += 2 * m;
        frames -= m;
    }
    return at;
}

void nal_drone_sync(nal_drone_t *to, const nal_drone_t *from)
{
    if (to->loop.frames == from->loop.frames) nal_drone_seek(to, from->pos);
    if (same_noise(to, from)) {
        to->noise_l = from->noise_l;
        to->noise_r = from->noise_r;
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
