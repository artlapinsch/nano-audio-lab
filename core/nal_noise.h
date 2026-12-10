/*
 * nal_noise.h: band-limited noise that loops seamlessly.
 *
 * White noise from a seeded xorshift goes through a 4th-order Butterworth
 * highpass and a 4th-order Butterworth lowpass (four fixed-point biquads).
 *
 * Seamless looping: the white source is reseeded every `frames` frames, so
 * the input repeats exactly. The filters have memory, so nal_bandnoise_prime()
 * runs them once around the loop first and keeps that state as the start
 * state. After one more loop the state has decayed back onto it, so the end
 * of a loop flows into its start. See docs/AUDIO.md, "Seamless loop rules".
 *
 * Per-sample work is integer only (32x32->64 multiplies).
 */

#ifndef NAL_NOISE_H
#define NAL_NOISE_H

#include <stdint.h>

#define NAL_BIQUAD_FRAC 29           /* coefficients in Q29 */
#define NAL_NOISE_SECTIONS 4

typedef struct {
    int32_t b0, b1, b2, a1, a2;      /* Q29, a0 normalized to 1 */
    int32_t x1, x2, y1, y2;          /* direct form I state */
} nal_biquad_t;

typedef struct {
    nal_biquad_t sec[NAL_NOISE_SECTIONS];
    int32_t start_state[NAL_NOISE_SECTIONS][4];
    uint32_t seed, rng;
    uint32_t frames, pos;
} nal_bandnoise_t;

/* Design the filters for a lo..hi Hz band and reset. `seed` must be nonzero. */
void nal_bandnoise_init(nal_bandnoise_t *n, uint32_t seed, double lo_hz,
                        double hi_hz, uint32_t rate, uint32_t frames);

/* Run one loop to settle the filters, store that as the start state and
   rewind. Then run a second loop and return its peak absolute value, and
   rewind again. */
int32_t nal_bandnoise_prime(nal_bandnoise_t *n);

/* For streaming, where the noise never has to repeat: init with
   frames = NAL_NOISE_FREE. Runs `settle` samples to settle the filters and
   makes that the rewind point. Then measures the RMS over `measure` samples
   and rewinds. Returns the RMS. Much cheaper than prime. */
#define NAL_NOISE_FREE 0xFFFFFFFFu
int32_t nal_bandnoise_warm(nal_bandnoise_t *n, uint32_t settle,
                           uint32_t measure);

/* Back to frame 0 of the loop. */
void nal_bandnoise_rewind(nal_bandnoise_t *n);

/* Next sample. Roughly +-2^20 full scale. */
int32_t nal_bandnoise_next(nal_bandnoise_t *n);

#endif /* NAL_NOISE_H */
