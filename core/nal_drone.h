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
 * Two ways to run it:
 *   - Loop mode (nal_drone_prepare): a seamless loop with exactly measured
 *     levels. For WAV files, the preview tool and the tests.
 *   - Stream mode (nal_drone_begin_stream): for live playback on the iPod.
 *     Fast enough to retune while the old drone keeps playing.
 *
 * Memory: no allocation. The caller owns nal_drone_t (about 175 KB).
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
#define NAL_SAT_SIZE         1536         /* covers 1.5x the mix peak */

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
    double  move;                         /* LFO speed factor, 0 means 1 */
    uint32_t rate;                        /* preferred sample rate */
} nal_drone_params_t;

typedef struct {
    nal_lphase_t osc_a, osc_b, breathe;
    uint32_t cycles_a, cycles_b;
    int32_t  gain_q15;                    /* level incl. table scale */
    int32_t  la, lb, ra, rb;              /* pan weights, Q15 */
    /* What the tables were built for, so a retune can reuse them. */
    double   tab_hz, tab_shape, tab_lo, tab_hi, tab_nyq;
    double   tab_peak;                    /* real peak amplitude */
    int      built;
} nal_drone_voice_t;

#define NAL_DRONE_LOOP   0   /* seamless loop: exact levels, periodic noise */
#define NAL_DRONE_STREAM 1   /* live: fast estimated levels, free noise */

#define NAL_DRONE_STREAM_SECONDS 60       /* stream period */
#define NAL_DRONE_LFO_SECONDS    20       /* LFO counts are per 20 s, the
                                             prototype's loop, in stream mode */
#define NAL_DRONE_STRIDE         48       /* stream mode measuring stride */
#define NAL_SAT_ONE              1024     /* table index of the mix peak */

typedef struct {
    nal_drone_params_t p;
    nal_loop_t loop;
    int mode;
    int voices;
    uint32_t pos;                         /* frame within the period */
    nal_drone_voice_t v[NAL_DRONE_MAX_VOICES];
    nal_lphase_t cut_lfo, swell_l, swell_r;
    int noise_on;
    double noise_lo, noise_hi;            /* band actually used */
    nal_bandnoise_t noise_l, noise_r;
    int32_t noise_pk_l, noise_pk_r;       /* noise peak, real or estimated */
    int32_t noise_k_l, noise_k_r;         /* noise scale, Q16 */
    int32_t tonal_peak_l, tonal_peak_r;   /* from the measuring pass */
    int32_t mix_peak;                     /* loudest raw mix sample, both ch */
    uint64_t sat_scale;                   /* |mix| -> saturation table pos */
    /* prepare job */
    int job_voice, job_pass;
    uint32_t job_k, job_n, stride;
    nal_bandnoise_t job_nl, job_nr;
    int16_t table[NAL_DRONE_MAX_VOICES][NAL_DRONE_LEVELS][NAL_WT_SIZE + 1];
    int16_t sat[NAL_SAT_SIZE + 2];        /* tanh curve, 0..1.5 peak */
    int32_t scratch[NAL_WT_SIZE / 2][NAL_DRONE_LEVELS];
} nal_drone_t;

/* Set up a drone as a seamless loop: plan the loop at `rate` (0 = p->rate)
   with the default length, build tables, prime the noise, measure levels
   exactly. Takes one silent pass over the loop, two when there is noise.
   Leaves the drone at frame 0, ready to render or stream. Returns 0, or -1
   for bad parameters. For files, the preview tool and the tests. */
int nal_drone_prepare(nal_drone_t *d, const nal_drone_params_t *p,
                      uint32_t rate);

/* Set up a drone for live streaming, cheaply enough to retune while another
   drone plays. The period is NAL_DRONE_STREAM_SECONDS. Levels come from a
   sparse pass (every NAL_DRONE_STRIDE frames), noise runs free and is never
   rewound. `prev` (may be NULL, must not be `d`) is the drone playing now:
   tables for unchanged voices and the noise layer are taken from it.

   Split into steps so the UI stays responsive: begin, then call step until
   it returns 1. Each step builds one voice's tables or measures at most
   `budget` frames (0 = no limit). prepare_stream does it all at once. */
int nal_drone_begin_stream(nal_drone_t *d, const nal_drone_params_t *p,
                           uint32_t rate, const nal_drone_t *prev);
int nal_drone_step(nal_drone_t *d, uint32_t budget);
int nal_drone_prepare_stream(nal_drone_t *d, const nal_drone_params_t *p,
                             uint32_t rate, const nal_drone_t *prev);

/* Continue the sound: the next `frames` frames of 16-bit interleaved stereo.
   This is the device path, pulled a chunk at a time by the audio backend. It
   never ends; it repeats every d->loop.frames frames (loop mode). */
void nal_drone_stream(nal_drone_t *d, int16_t *out, uint32_t frames);

/* Stream `frames` frames that fade linearly from `a` to `b`, both
   advancing. `at` is how far into the fade we are, `len` its length; past
   the end it is all `b`. `tmp` is scratch of `tmp_frames` stereo frames.
   Returns the new `at`. */
uint32_t nal_drone_crossfade(nal_drone_t *a, nal_drone_t *b, int16_t *out,
                             uint32_t frames, uint32_t at, uint32_t len,
                             int16_t *tmp, uint32_t tmp_frames);

/* Get `to` ready to take over from `from` right now: same position in the
   period, and the same noise if the band is unchanged. Call just before
   the crossfade starts. */
void nal_drone_sync(nal_drone_t *to, const nal_drone_t *from);

/* Jump to `frame` of the period. Voices with the same pitch in two drones
   are then in phase, so a crossfade between them does not cancel. Noise is
   not moved. */
void nal_drone_seek(nal_drone_t *d, uint32_t frame);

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
