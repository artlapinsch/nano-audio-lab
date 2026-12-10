/*
 * seamcheck: is the loop point of a WAV loop audible as a click?
 *
 *   seamcheck FILE.wav...
 *
 * A click is a sudden jump or kink in the waveform. So for each channel this
 * compares the loop point (last frame into first frame) with every other
 * frame-to-frame step in the file:
 *
 *   step  |x[n+1] - x[n]|               a jump
 *   kink  |x[n+1] - 2 x[n] + x[n-1]|    a sudden change of slope
 *
 * It reports where the loop point's kink ranks among all the others. A
 * seamless loop ranks somewhere ordinary. A click ranks at or near the top.
 * FAIL if the loop point's step or kink is bigger than anything inside the
 * loop. Exit status 1 if any file fails.
 *
 * Reads 16-bit PCM WAV, mono or stereo.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static int16_t *load(const char *path, uint32_t *frames, int *channels)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f); free(buf); return NULL;
    }
    fclose(f);

    int16_t *pcm = NULL;
    if (size < 12 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) {
        fprintf(stderr, "%s: not a WAV file\n", path);
        free(buf); return NULL;
    }
    int ch = 0, bits = 0, fmt = 0;
    long pos = 12;
    while (pos + 8 <= size) {
        uint32_t len = rd32(buf + pos + 4);
        const uint8_t *body = buf + pos + 8;
        if (!memcmp(buf + pos, "fmt ", 4) && len >= 16) {
            fmt = rd16(body);
            ch = rd16(body + 2);
            bits = rd16(body + 14);
        } else if (!memcmp(buf + pos, "data", 4)) {
            if (fmt != 1 || bits != 16 || ch < 1 || ch > 2) {
                fprintf(stderr, "%s: need 16-bit PCM, mono or stereo\n", path);
                break;
            }
            if (pos + 8 + (long)len > size) len = (uint32_t)(size - pos - 8);
            uint32_t n = len / (2u * ch);
            pcm = malloc((size_t)n * ch * sizeof *pcm);
            for (uint32_t i = 0; i < n * ch; i++)
                pcm[i] = (int16_t)rd16(body + 2 * i);
            *frames = n;
            *channels = ch;
            break;
        }
        pos += 8 + len + (len & 1);
    }
    free(buf);
    if (!pcm) fprintf(stderr, "%s: no usable data chunk\n", path);
    return pcm;
}

/* Sample of channel c at frame n, wrapping around the loop. */
static int32_t at(const int16_t *x, uint32_t n, int ch, int c, int64_t i)
{
    int64_t k = ((i % n) + n) % n;
    return x[k * ch + c];
}

static int check(const char *path)
{
    uint32_t n;
    int ch;
    int16_t *x = load(path, &n, &ch);
    if (!x) return 1;
    if (n < 16) { fprintf(stderr, "%s: too short\n", path); free(x); return 1; }

    int fail = 0;
    printf("%s  (%u frames, %d ch)\n", path, n, ch);
    for (int c = 0; c < ch; c++) {
        /* Seam values: the step across the loop point, and the kinks centred
           on the last and first frames. */
        int32_t seam_step = abs(at(x, n, ch, c, 0) - at(x, n, ch, c, -1));
        int32_t k_last  = abs(at(x, n, ch, c, 0) - 2 * at(x, n, ch, c, -1) + at(x, n, ch, c, -2));
        int32_t k_first = abs(at(x, n, ch, c, 1) - 2 * at(x, n, ch, c, 0) + at(x, n, ch, c, -1));
        int32_t seam_kink = k_last > k_first ? k_last : k_first;

        int32_t max_step = 0, max_kink = 0;
        uint64_t below = 0, count = 0;
        for (uint32_t i = 1; i + 1 < n; i++) {
            int32_t s = abs(at(x, n, ch, c, i + 1) - at(x, n, ch, c, i));
            int32_t k = abs(at(x, n, ch, c, i + 1) - 2 * at(x, n, ch, c, i) + at(x, n, ch, c, i - 1));
            if (s > max_step) max_step = s;
            if (k > max_kink) max_kink = k;
            below += k < seam_kink;
            count++;
        }
        double rank = 100.0 * (double)below / (double)count;
        int bad = seam_step > max_step || seam_kink > max_kink;
        fail |= bad;
        printf("  ch%d  step %5d (max inside %5d)  kink %5d (max inside %5d, ranks %5.1f%%)  %s\n",
               c, seam_step, max_step, seam_kink, max_kink, rank,
               bad ? "FAIL" : "ok");
    }
    free(x);
    return fail;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s FILE.wav...\n", argv[0]);
        return 2;
    }
    int fails = 0;
    for (int i = 1; i < argc; i++) fails += check(argv[i]);
    return fails ? 1 : 0;
}
