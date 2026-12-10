/*
 * nal_osc.c: see nal_osc.h.
 */

#include "nal_osc.h"
#include "nal_math.h"

int16_t nal_sine_table[NAL_SINE_SIZE + 1];
static int s_ready;

void nal_osc_init(void)
{
    if (s_ready) return;
    for (int i = 0; i <= NAL_SINE_SIZE; i++)
        nal_sine_table[i] = (int16_t)nal_lround(
            nal_sin_turns((double)i / NAL_SINE_SIZE) * 32767.0);
    s_ready = 1;
}

void nal_lphase_init(nal_lphase_t *p, uint32_t cycles, uint32_t frames,
                     double offset_turns)
{
    uint64_t whole = (uint64_t)cycles << 32;
    p->frames   = frames ? frames : 1;
    p->cycles   = cycles;
    p->step     = (uint32_t)(whole / p->frames);
    p->rem_step = (uint32_t)(whole % p->frames);

    double f = offset_turns - (double)(long long)offset_turns;
    if (f < 0.0) f += 1.0;
    double ph = f * 4294967296.0;
    p->phase0 = ph >= 4294967295.0 ? 0u : (uint32_t)ph;
    nal_lphase_rewind(p);
}

void nal_lphase_rewind(nal_lphase_t *p)
{
    p->phase = p->phase0;
    p->rem = 0;
}

/* Stepping n frames adds floor(n * cycles * 2^32 / frames) to the phase. With
   q = n * cycles mod frames that is floor(q * 2^32 / frames) modulo 2^32, and
   the Bresenham remainder is (q * 2^32) mod frames. */
void nal_lphase_seek(nal_lphase_t *p, uint32_t frame)
{
    uint64_t q = ((uint64_t)p->cycles * frame) % p->frames;
    uint64_t big = q << 32;
    p->phase = p->phase0 + (uint32_t)(big / p->frames);
    p->rem = (uint32_t)(big % p->frames);
}

uint32_t nal_lphase_at(const nal_lphase_t *p, uint32_t frame)
{
    uint64_t q = ((uint64_t)p->cycles * frame) % p->frames;
    return p->phase0 + (uint32_t)((q << 32) / p->frames);
}

void nal_lphase_stride(nal_lphase_t *p, uint32_t stride)
{
    /* Whole turns per step do not change the phase mod 2^32, so reduce. */
    uint64_t c = ((uint64_t)p->cycles * stride) % p->frames;
    uint64_t whole = c << 32;
    p->step     = (uint32_t)(whole / p->frames);
    p->rem_step = (uint32_t)(whole % p->frames);
}
