/*
 * nal_wav.h: canonical 44-byte WAV header, no I/O.
 *
 * The caller writes the bytes with whatever it has: fwrite on the desktop, the
 * NanoApps file API on the iPod. Same approach as Entrain's wavout.
 */

#ifndef NAL_WAV_H
#define NAL_WAV_H

#include <stdint.h>

#define NAL_WAV_HEADER_BYTES 44

/* Fill `out` for `frames` frames of 16-bit PCM. Returns the file size. */
uint32_t nal_wav_header(uint8_t out[NAL_WAV_HEADER_BYTES], uint32_t rate,
                        uint16_t channels, uint32_t frames);

#endif /* NAL_WAV_H */
