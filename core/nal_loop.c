/*
 * nal_loop.c: see nal_loop.h.
 */

#include "nal_loop.h"
#include "nal_math.h"

static int rate_ok(uint32_t rate)
{
    return rate == 11025 || rate == 22050 || rate == 44100;
}

int nal_loop_plan(nal_loop_t *lp, uint32_t rate, uint32_t seconds)
{
    if (!rate_ok(rate)) return -1;
    if (seconds == 0) {
        seconds = 1;
        while ((uint64_t)rate * (seconds * 2) * NAL_BYTES_PER_FRAME
               <= NAL_LOOP_BUDGET_BYTES)
            seconds *= 2;
    }
    if ((uint64_t)rate * seconds * NAL_BYTES_PER_FRAME > NAL_LOOP_BUDGET_BYTES)
        return -1;
    lp->rate = rate;
    lp->seconds = seconds;
    lp->frames = rate * seconds;
    return 0;
}

int nal_loop_plan_stream(nal_loop_t *lp, uint32_t rate, uint32_t seconds)
{
    if (!rate_ok(rate) || seconds == 0 || seconds > 600) return -1;
    lp->rate = rate;
    lp->seconds = seconds;
    lp->frames = rate * seconds;
    return 0;
}

uint32_t nal_loop_cycles(const nal_loop_t *lp, double hz)
{
    long c = nal_lround(hz * (double)lp->seconds);
    return c < 1 ? 1u : (uint32_t)c;
}

double nal_loop_hz(const nal_loop_t *lp, uint32_t cycles)
{
    return (double)cycles / (double)lp->seconds;
}

uint32_t nal_loop_bytes(const nal_loop_t *lp)
{
    return lp->frames * NAL_BYTES_PER_FRAME;
}
