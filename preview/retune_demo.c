/*
 * retune_demo: live retuning on the desktop, the way the iPod app does it.
 *
 *   retune_demo [-o DIR] [SLUG...]
 *
 * Runs nal_player at 22050 Hz like the device: audio pulled in 250 ms
 * chunks, prepare work done in small steps between them. A script changes
 * the tune every 10 s (brightness, movement, root, chord, noise and width,
 * then back to the preset). Writes DIR/<slug>-retune.wav (70 s) and reports
 * how long each change took to start sounding, and the largest sample step
 * at each crossfade edge next to the largest anywhere, as a click check.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nal_player.h"
#include "nal_presets.h"
#include "nal_tune.h"
#include "nal_wav.h"

#define RATE    22050u
#define CHUNK   5512u           /* the device backend's pull size */
#define TICKS   7               /* UI ticks per chunk, roughly */
#define BUDGET  1024u           /* measuring frames per work call */
#define SECONDS 70u

static nal_drone_t g_a, g_b;
static nal_player_t g_pl;

typedef struct { const char *what; void (*edit)(nal_tune_t *, const nal_tune_t *); } event_t;
static void e_bright(nal_tune_t *t, const nal_tune_t *b) { (void)b; t->bright = 80; }
static void e_move(nal_tune_t *t, const nal_tune_t *b) { (void)b; t->move = 85; }
static void e_root(nal_tune_t *t, const nal_tune_t *b) { t->root = b->root + 5; }
static void e_chord(nal_tune_t *t, const nal_tune_t *b) { (void)b; t->chord = 3; }
static void e_noise(nal_tune_t *t, const nal_tune_t *b) { (void)b; t->noise = 60; t->width = 100; }
static void e_reset(nal_tune_t *t, const nal_tune_t *b) { *t = *b; }
static const event_t g_events[] = {
    { "brightness 80", e_bright }, { "movement 85", e_move },
    { "root +5", e_root },         { "chord Minor", e_chord },
    { "noise 60, width 100", e_noise }, { "back to preset", e_reset },
};
#define NEV (int)(sizeof g_events / sizeof g_events[0])

static int write_wav(const char *path, const int16_t *pcm, uint32_t frames)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return -1; }
    uint8_t hdr[NAL_WAV_HEADER_BYTES];
    nal_wav_header(hdr, RATE, 2, frames);
    fwrite(hdr, 1, sizeof hdr, f);
    for (uint32_t i = 0; i < frames * 2; i++) {
        uint8_t b[2] = { (uint8_t)pcm[i], (uint8_t)((uint16_t)pcm[i] >> 8) };
        fwrite(b, 1, 2, f);
    }
    return fclose(f);
}

static int max_step(const int16_t *x, uint32_t from, uint32_t to)
{
    int m = 0;
    for (uint32_t i = from + 1; i < to; i++)
        for (int c = 0; c < 2; c++) {
            int d = abs(x[2 * i + c] - x[2 * (i - 1) + c]);
            if (d > m) m = d;
        }
    return m;
}

static int run(int idx, const char *dir)
{
    const nal_drone_params_t *base = &nal_presets[idx];
    nal_tune_t b, t;
    nal_tune_from_preset(&b, base);
    t = b;

    uint32_t total = SECONDS * RATE;
    int16_t *pcm = malloc((size_t)total * 4);
    if (!pcm) return -1;

    nal_player_init(&g_pl, &g_a, &g_b, RATE, RATE);
    nal_player_set(&g_pl, base);
    int calls = 0;
    while (nal_player_work(&g_pl, BUDGET)) calls++;
    printf("%s: start took %d work calls\n", base->name, calls + 1);

    uint32_t fade_start[NEV], asked[NEV];
    int next_ev = 0, waiting = -1;
    uint32_t seen = g_pl.changes;
    for (uint32_t at = 0; at < total; at += CHUNK) {
        if (next_ev < NEV && at >= (uint32_t)(next_ev + 1) * 10 * RATE) {
            g_events[next_ev].edit(&t, &b);
            nal_drone_params_t p;
            nal_tune_apply(&t, base, &p);
            nal_player_set(&g_pl, &p);
            asked[next_ev] = at;
            waiting = next_ev++;
        }
        for (int k = 0; k < TICKS; k++) nal_player_work(&g_pl, BUDGET);
        if (waiting >= 0 && g_pl.changes != seen) {
            /* Built: the fade starts with this pull. */
            fade_start[waiting] = at;
            seen = g_pl.changes;
            waiting = -1;
        }
        uint32_t n = total - at < CHUNK ? total - at : CHUNK;
        nal_player_pull(&g_pl, pcm + (size_t)at * 2, n);
    }

    int overall = max_step(pcm, 0, total);
    printf("  largest sample step anywhere: %d\n", overall);
    int bad = 0;
    for (int e = 0; e < next_ev; e++) {
        uint32_t s = fade_start[e], w = RATE / 20;
        int edge = max_step(pcm, s - w, s + w);
        int end = max_step(pcm, s + RATE - w, s + RATE + w);
        printf("  %-20s sounding after %4.0f ms   step at fade start %5d, at fade end %5d\n",
               g_events[e].what, 1000.0 * (s - asked[e]) / RATE, edge, end);
        if (edge > overall || end > overall) bad = 1;
    }

    char path[1024];
    snprintf(path, sizeof path, "%s/%s-retune.wav", dir, nal_preset_slugs[idx]);
    int rc = write_wav(path, pcm, total);
    free(pcm);
    return rc || bad;
}

int main(int argc, char **argv)
{
    const char *dir = "out";
    int i = 1;
    if (i + 1 < argc && !strcmp(argv[i], "-o")) { dir = argv[i + 1]; i += 2; }
    int fails = 0;
    for (int k = 0; k < NAL_PRESET_COUNT; k++) {
        int want = i == argc;
        for (int j = i; j < argc; j++) want |= !strcmp(argv[j], nal_preset_slugs[k]);
        if (want) fails += run(k, dir) != 0;
    }
    return fails ? 1 : 0;
}
