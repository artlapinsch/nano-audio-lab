/*
 * nal_wav.c: see nal_wav.h.
 */

#include "nal_wav.h"

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put4cc(uint8_t *p, const char *s)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)s[i];
}

uint32_t nal_wav_header(uint8_t out[NAL_WAV_HEADER_BYTES], uint32_t rate,
                        uint16_t channels, uint32_t frames)
{
    uint32_t block = 2u * channels;
    uint32_t data = frames * block;
    put4cc(out + 0, "RIFF");
    put32(out + 4, 36 + data);
    put4cc(out + 8, "WAVE");
    put4cc(out + 12, "fmt ");
    put32(out + 16, 16);
    put16(out + 20, 1);              /* PCM */
    put16(out + 22, channels);
    put32(out + 24, rate);
    put32(out + 28, rate * block);
    put16(out + 32, (uint16_t)block);
    put16(out + 34, 16);
    put4cc(out + 36, "data");
    put32(out + 40, data);
    return NAL_WAV_HEADER_BYTES + data;
}
