/*
 * drone_preview: render the drone presets to WAV on the desktop, with the same
 * core/ code the iPod will run.
 *
 *   drone_preview [-o DIR] [-r RATE] [-t TAG] [SLUG...]
 *
 * For each preset it writes two files:
 *   DIR/<slug><tag>-loop.wav     one loop, exactly what the device would play
 *   DIR/<slug><tag>-preview.wav  the loop three times with 2 s fades, so you
 *                                hear the loop point twice
 *
 * With no SLUG it renders all presets. RATE defaults to each preset's own.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nal_drone.h"
#include "nal_presets.h"
#include "nal_wav.h"

static nal_drone_t g_drone;   /* about 150 KB, keep it off the stack */

static int write_wav(const char *path, const int16_t *pcm, uint32_t frames,
                     uint32_t rate)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return -1;
    }
    uint8_t hdr[NAL_WAV_HEADER_BYTES];
    nal_wav_header(hdr, rate, 2, frames);
    fwrite(hdr, 1, sizeof hdr, f);
    /* Little-endian bytes, whatever the host. */
    for (uint32_t i = 0; i < frames * 2; i++) {
        uint8_t b[2] = { (uint8_t)pcm[i], (uint8_t)((uint16_t)pcm[i] >> 8) };
        fwrite(b, 1, 2, f);
    }
    return fclose(f);
}

static int render_one(int idx, const char *dir, uint32_t rate, const char *tag)
{
    const nal_drone_params_t *p = &nal_presets[idx];
    clock_t t0 = clock();
    if (nal_drone_prepare(&g_drone, p, rate) != 0) {
        fprintf(stderr, "%s: prepare failed (rate %u)\n", p->name, rate);
        return -1;
    }
    clock_t t1 = clock();
    const nal_loop_t *lp = &g_drone.loop;
    uint32_t n = lp->frames;
    int16_t *loop = malloc((size_t)n * 2 * sizeof *loop);
    if (!loop) return -1;
    nal_drone_render(&g_drone, loop, n);
    clock_t t2 = clock();

    printf("%-11s %5u Hz  %2u s  %6u frames  %6u bytes  prepare %4.0f ms  render %4.0f ms\n",
           p->name, lp->rate, lp->seconds, n, nal_loop_bytes(lp),
           1000.0 * (t1 - t0) / CLOCKS_PER_SEC,
           1000.0 * (t2 - t1) / CLOCKS_PER_SEC);
    for (int i = 0; i < g_drone.voices; i++)
        printf("            voice %d  %8.4f Hz, twin %8.4f Hz\n", i,
               nal_drone_voice_hz(&g_drone, i, 0),
               nal_drone_voice_hz(&g_drone, i, 1));

    char path[1024];
    snprintf(path, sizeof path, "%s/%s%s-loop.wav", dir,
             nal_preset_slugs[idx], tag);
    int rc = write_wav(path, loop, n, lp->rate);

    /* Preview: three loops back to back, 2 s fade in and out. */
    uint32_t reps = 3, total = n * reps, fade = 2 * lp->rate;
    int16_t *pv = malloc((size_t)total * 2 * sizeof *pv);
    if (!pv) {
        free(loop);
        return -1;
    }
    for (uint32_t r = 0; r < reps; r++)
        memcpy(pv + (size_t)r * n * 2, loop, (size_t)n * 2 * sizeof *loop);
    for (uint32_t i = 0; i < fade; i++) {
        double g = (double)i / fade;
        for (int c = 0; c < 2; c++) {
            pv[2 * i + c] = (int16_t)(pv[2 * i + c] * g);
            size_t e = (size_t)(total - 1 - i) * 2 + c;
            pv[e] = (int16_t)(pv[e] * g);
        }
    }
    snprintf(path, sizeof path, "%s/%s%s-preview.wav", dir,
             nal_preset_slugs[idx], tag);
    if (rc == 0) rc = write_wav(path, pv, total, lp->rate);

    free(pv);
    free(loop);
    return rc;
}

int main(int argc, char **argv)
{
    const char *dir = "out";
    const char *tag = "";
    uint32_t rate = 0;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) dir = argv[++i];
        else if (!strcmp(argv[i], "-r") && i + 1 < argc) rate = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-t") && i + 1 < argc) tag = argv[++i];
        else {
            fprintf(stderr, "usage: %s [-o DIR] [-r RATE] [-t TAG] [SLUG...]\n", argv[0]);
            return 2;
        }
    }

    int fails = 0;
    if (i == argc) {
        for (int k = 0; k < NAL_PRESET_COUNT; k++)
            fails += render_one(k, dir, rate, tag) != 0;
    } else {
        for (; i < argc; i++) {
            int found = -1;
            for (int k = 0; k < NAL_PRESET_COUNT; k++)
                if (!strcmp(argv[i], nal_preset_slugs[k])) found = k;
            if (found < 0) {
                fprintf(stderr, "unknown preset: %s\n", argv[i]);
                fails++;
                continue;
            }
            fails += render_one(found, dir, rate, tag) != 0;
        }
    }
    return fails ? 1 : 0;
}
