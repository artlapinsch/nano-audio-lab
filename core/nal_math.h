/*
 * nal_math.h: the few transcendental functions core/ needs, without libm.
 *
 * These run only while preparing a sound (building tables, designing filters),
 * never per sample. Per-sample code is integer only, because the device build
 * uses soft float and every float operation there is a library call.
 */

#ifndef NAL_MATH_H
#define NAL_MATH_H

#include <stdint.h>

#define NAL_PI     3.14159265358979323846
#define NAL_TWO_PI 6.28318530717958647693

/* sin(2*pi*turns). Accurate to about 1e-9 for any input. */
double nal_sin_turns(double turns);

/* cos(2*pi*turns). */
double nal_cos_turns(double turns);

/* e^x. Accurate to about 1e-12 for |x| <= 20. */
double nal_exp(double x);

/* tanh(x). */
double nal_tanh(double x);

/* Round to nearest, halves away from zero. */
long nal_lround(double x);

/* floor(sqrt(v)), integer only. */
uint32_t nal_isqrt64(uint64_t v);

#endif /* NAL_MATH_H */
