/*
 * nal_drone.h: the drone synth, rendered as one seamless loop.
 *
 * Sound (ported from experiments/drone-prototype/drone.py):
 *   - one voice per chord tone, each with a detuned twin for slow beating
 *   - wave shape from sine (0) to band-limited saw (1)
 *   - a soft lowpass whose cutoff breathes with a slow LFO
 *   - per-voice amplitude "breathing", stereo spread by panning voice and twin
 *   - optional band-limited noise layer with its own slow swell
 *   - gentle tanh saturation, then normalized to 0.89 full scale
 *
 * How it stays cheap enough for the iPod:
 *   - Each voice gets NAL_DRONE_LEVELS single-cycle wavetables, built once
 *     with the prototype's additive formula at evenly spaced points of the
 *     cutoff sweep. Per sample we crossfade the two nearest tables, instead of
 *     summing up to 160 harmonics.
 *   - Per-sample work is integer only (the device build is soft float).
 *
 * How it stays seamless:
 *   - Every frequency and LFO is a whole number of cycles per loop, stepped by
 *     the exact loop-rational accumulator in nal_osc.h.
 *   - Noise follows nal_noise.h: periodic input, pre-rolled filter state.
 *   - So frame `frames` of a continuous render equals frame 0. The host tests
 *     check this for every preset.
 *
 * Memory: no allocation. The caller owns nal_drone_t (about 150 KB) and the
 * output buffer (frames * 4 bytes, at most 768 KiB).
 */

#ifndef NAL_DRONE_H
#define NAL_DRONE_H

#include <stdint.h>
#include "nal_loop.h"
#include "nal_osc.h"
#include "nal_noise.h"

#define NAL_DRONE_MAX_VOICES 6
#define NAL_DRONE_LEVELS     9
#define NAL_WT_SIZE          NAL_SINE_SIZE        /* 1024, plus one guard */
#define NAL_SAT_SIZE         1024

typedef struct {
    const char *name;
    double  root_hz;
    int8_t  semis[NAL_DRONE_MAX_VOICES];  /* chord, semitones from root */
    uint8_t voices;                       /* how many of semis are used */
    double  shape;                        /* 0 sine .. 1 saw */
    double  cut_lo_hz, cut_hi_hz;         /* lowpass sweep range */
    uint8_t cut_cycles;                   /* sweep LFO cycles per loop */
    double  detune_hz;                    /* twin offset, grows per voice */
    double  width;                        /* stereo spread 0..1 */
    double  noise;                        /* noise level, 0 = off */
    double  noise_lo_hz, noise_hi_hz;     /* noise band */
    double  seed_phase;                   /* radians, varies the LFO start */
    uint32_t rate;                        /* preferred sample rate */
} nal_drone_params_t;

typedef struct {
    nal_lphase_t osc_a, osc_b, breathe;
    uint32_t cycles_a, cycles_b;
    int32_t  gain_q15;                    /* level incl. table scale */
    int32_t  la, lb, ra, rb;              /* pan weights, Q15 */
} nal_drone_voice_t;

typedef struct {
    nal_drone_params_t p;
    nal_loop_t loop;
    int voices;
    nal_drone_voice_t v[NAL_DRONE_MAX_VOICES];
    nal_lphase_t cut_lfo, swell_l, swell_r;
    nal_bandnoise_t noise_l, noise_r;
    int32_t noise_k_l, noise_k_r;         /* noise scale, Q16 */
    int32_t tonal_peak_l, tonal_peak_r;   /* from the measuring pass */
    int32_t mix_peak;                     /* loudest raw mix sample, both ch */
    uint64_t sat_scale;                   /* |mix| -> saturation table pos */
    int16_t table[NAL_DRONE_MAX_VOICES][NAL_DRONE_LEVELS][NAL_WT_SIZE + 1];
    int16_t sat[NAL_SAT_SIZE + 2];        /* tanh curve, 0..1 -> 0..0.89 */
    int32_t scratch[NAL_DRONE_LEVELS][NAL_WT_SIZE];
} nal_drone_t;

/* Set up a drone: plan the loop at `rate` (0 = p->rate) with the default
   length, build tables, prime the noise, measure levels. Takes one silent
   pass over the loop, two when there is noise. Leaves the drone at frame 0,
   ready to stream. Returns 0, or -1 for bad parameters. */
int nal_drone_prepare(nal_drone_t *d, const nal_drone_params_t *p,
                      uint32_t rate);

/* Continue the sound: the next `frames` frames of 16-bit interleaved stereo.
   This is the device path, pulled a chunk at a time by the audio backend. It
   never ends; it repeats every d->loop.frames frames. */
void nal_drone_stream(nal_drone_t *d, int16_t *out, uint32_t frames);

/* Rewind, then stream `frames` frames. Pass d->loop.frames for one loop.
   More than that keeps going, seamlessly, which is what the tests use to
   prove the loop point is clean. */
void nal_drone_render(nal_drone_t *d, int16_t *out, uint32_t frames);

/* Low level, for tests: rewind, then pull the raw tonal mix one frame at a
   time (no noise, no normalization, no saturation). */
void nal_drone_rewind(nal_drone_t *d);
void nal_drone_tonal_next(nal_drone_t *d, int32_t *l, int32_t *r);

/* The frequency voice `i` really plays (twin when `twin` is nonzero). */
double nal_drone_voice_hz(const nal_drone_t *d, int i, int twin);

#endif /* NAL_DRONE_H */
