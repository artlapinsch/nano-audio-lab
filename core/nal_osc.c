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
