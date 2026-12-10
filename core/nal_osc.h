/*
 * nal_osc.h: loop-exact phase accumulators and table lookup.
 *
 * A loop of N frames is seamless only if every oscillator completes a whole
 * number of cycles in it. A plain 32-bit phase accumulator cannot promise
 * that, because its step is rounded. This one steps by the exact rational
 * cycles * 2^32 / N: an integer part plus a remainder carried Bresenham style.
 * After exactly N frames it is back to its start phase, bit for bit, on any
 * machine. All per-sample work is 32-bit integer.
 */

#ifndef NAL_OSC_H
#define NAL_OSC_H

#include <stdint.h>

/* Shared sine table, int16, one extra entry so interpolation needs no wrap. */
#define NAL_SINE_BITS 10
#define NAL_SINE_SIZE (1 << NAL_SINE_BITS)

extern int16_t nal_sine_table[NAL_SINE_SIZE + 1];

/* Build the sine table. Idempotent. Call once before rendering. */
void nal_osc_init(void);

typedef struct {
    uint32_t phase;     /* current phase, a full turn is 2^32 */
    uint32_t step;      /* floor(cycles * 2^32 / frames) */
    uint32_t rem;       /* remainder accumulator, always < frames */
    uint32_t rem_step;  /* (cycles * 2^32) mod frames */
    uint32_t frames;    /* loop length */
    uint32_t phase0;    /* start phase, for rewind */
    uint32_t cycles;    /* whole cycles per loop */
} nal_lphase_t;

/* `cycles` whole cycles per loop of `frames` frames, starting at
   `offset_turns` of a turn (any real number, only the fraction counts). */
void nal_lphase_init(nal_lphase_t *p, uint32_t cycles, uint32_t frames,
                     double offset_turns);

/* Back to frame 0. */
void nal_lphase_rewind(nal_lphase_t *p);

/* Jump to `frame` (taken modulo the loop). Lands on exactly the state that
   stepping there one frame at a time would reach. Uses 64-bit division, so
   it is for setup work, not per sample. */
void nal_lphase_seek(nal_lphase_t *p, uint32_t frame);

/* The phase at `frame` without moving the accumulator. Same cost as seek. */
uint32_t nal_lphase_at(const nal_lphase_t *p, uint32_t frame);

/* Make next() advance `stride` frames at a time, still exactly. After a
   rewind, the m-th call returns the phase of frame m * stride. Stride 1 is
   normal playback. */
void nal_lphase_stride(nal_lphase_t *p, uint32_t stride);

/* Phase for the current frame, then advance one frame. */
static inline uint32_t nal_lphase_next(nal_lphase_t *p)
{
    uint32_t ph = p->phase;
    p->phase += p->step;
    p->rem += p->rem_step;
    if (p->rem >= p->frames) {
        p->rem -= p->frames;
        p->phase++;
    }
    return ph;
}

/* Linear interpolated lookup in a (2^bits + 1)-entry int16 table.
   Works for any table of NAL_SINE_SIZE + 1 entries. */
static inline int32_t nal_table_lookup(const int16_t *tab, uint32_t phase)
{
    uint32_t idx  = phase >> (32 - NAL_SINE_BITS);
    int32_t  frac = (int32_t)((phase >> (17 - NAL_SINE_BITS)) & 0x7FFFu);
    int32_t  a = tab[idx];
    int32_t  b = tab[idx + 1];
    return a + (((b - a) * frac) >> 15);
}

/* Unipolar LFO value 0..32767 for a phase: 0.5 + 0.5 * sin. */
static inline int32_t nal_lfo_q15(uint32_t phase)
{
    return (nal_table_lookup(nal_sine_table, phase) + 32767) >> 1;
}

#endif /* NAL_OSC_H */
