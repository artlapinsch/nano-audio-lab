/*
 * nal_loop.h: loop planning. How long a loop is, and which frequencies fit it.
 *
 * Budget: 786,432 bytes (768 KiB) of PCM per loop, as in Entrain. See
 * docs/AUDIO.md. Output is always 16-bit stereo, 4 bytes per frame.
 */

#ifndef NAL_LOOP_H
#define NAL_LOOP_H

#include <stdint.h>

#define NAL_LOOP_BUDGET_BYTES 786432u
#define NAL_BYTES_PER_FRAME   4u

typedef struct {
    uint32_t rate;     /* Hz: 11025, 22050 or 44100 */
    uint32_t seconds;  /* whole seconds */
    uint32_t frames;   /* rate * seconds */
} nal_loop_t;

/* Plan a loop. seconds == 0 picks the default: the largest power of two
   that fits the budget (16 s at 11025 Hz, 8 s at 22050 Hz, 4 s at 44100 Hz).
   Returns 0, or -1 for an unsupported rate or a loop over budget. */
int nal_loop_plan(nal_loop_t *lp, uint32_t rate, uint32_t seconds);

/* Plan a streaming period: no file, so no budget. The sound still repeats
   every `seconds`, which sets how finely frequencies and LFOs can be placed. */
int nal_loop_plan_stream(nal_loop_t *lp, uint32_t rate, uint32_t seconds);

/* Whole cycles per loop closest to `hz`, at least 1. */
uint32_t nal_loop_cycles(const nal_loop_t *lp, double hz);

/* The frequency a cycle count really plays at. */
double nal_loop_hz(const nal_loop_t *lp, uint32_t cycles);

/* PCM bytes for the loop. */
uint32_t nal_loop_bytes(const nal_loop_t *lp);

#endif /* NAL_LOOP_H */
