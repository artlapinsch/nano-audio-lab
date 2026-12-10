/*
 * nal_tune.c: see nal_tune.h.
 */

#include "nal_tune.h"
#include "nal_math.h"

#define LN2 0.69314718055994530942

const nal_chord_t nal_chords[NAL_CHORD_COUNT] = {
    { "Preset",   { 0 },                0 },
    { "Fifths",   { 0, 7, 12, 19 },     4 },
    { "Octaves",  { 0, 12, 24 },        3 },
    { "Minor",    { 0, 7, 12, 15, 19 }, 5 },
    { "Major",    { 0, 7, 12, 16, 19 }, 5 },
    { "Sus",      { 0, 7, 12, 14, 19 }, 5 },
    { "Minor 7",  { 0, 7, 10, 15, 19 }, 5 },
    { "Lydian",   { 0, 7, 11, 14, 18 }, 5 },
};

static double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* log2 by halving, enough for picking a MIDI note. */
static double log2_approx(double x)
{
    double e = 0.0;
    while (x >= 2.0) { x *= 0.5; e += 1.0; }
    while (x < 1.0) { x *= 2.0; e -= 1.0; }
    /* x in [1, 2): log2 via a few bisection steps on exp. */
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 30; i++) {
        double mid = 0.5 * (lo + hi);
        if (nal_exp(mid * LN2) < x) lo = mid; else hi = mid;
    }
    return e + 0.5 * (lo + hi);
}

int nal_midi_from_hz(double hz)
{
    if (hz <= 0.0) return 0;
    return (int)nal_lround(69.0 + 12.0 * log2_approx(hz / 440.0));
}

void nal_tune_from_preset(nal_tune_t *t, const nal_drone_params_t *base)
{
    t->root = nal_midi_from_hz(base->root_hz);
    t->chord = 0;
    t->detune = (int)nal_lround(base->detune_hz / 1.2 * 100.0);
    t->bright = 50;
    t->move = 50;
    t->noise = (int)nal_lround(base->noise / 0.8 * 100.0);
    t->width = (int)nal_lround(base->width * 100.0);
    nal_tune_clamp(t);
}

void nal_tune_clamp(nal_tune_t *t)
{
    t->root = clampi(t->root, NAL_ROOT_MIN, NAL_ROOT_MAX);
    t->chord = clampi(t->chord, 0, NAL_CHORD_COUNT - 1);
    t->detune = clampi(t->detune, 0, 100);
    t->bright = clampi(t->bright, 0, 100);
    t->move = clampi(t->move, 0, 100);
    t->noise = clampi(t->noise, 0, 100);
    t->width = clampi(t->width, 0, 100);
}

void nal_tune_apply(const nal_tune_t *t, const nal_drone_params_t *base,
                    nal_drone_params_t *out)
{
    *out = *base;

    /* Keep the preset's exact root when the note is unchanged. */
    if (t->root != nal_midi_from_hz(base->root_hz))
        out->root_hz = 440.0 * nal_exp((t->root - 69) / 12.0 * LN2);

    if (t->chord > 0 && t->chord < NAL_CHORD_COUNT) {
        const nal_chord_t *c = &nal_chords[t->chord];
        for (int i = 0; i < NAL_DRONE_MAX_VOICES; i++)
            out->semis[i] = i < c->voices ? c->semis[i] : 0;
        out->voices = c->voices;
    }

    /* Detune: exact preset value at its own slider position. */
    double det = t->detune / 100.0 * 1.2;
    nal_tune_t ref;
    nal_tune_from_preset(&ref, base);
    out->detune_hz = t->detune == ref.detune ? base->detune_hz : det;

    if (t->bright != 50) {
        double k = nal_exp((t->bright - 50) / 25.0 * LN2);
        out->cut_lo_hz = clampd(base->cut_lo_hz * k, 40.0, 8000.0);
        out->cut_hi_hz = clampd(base->cut_hi_hz * k, out->cut_lo_hz, 10000.0);
    }

    double m = base->move > 0.0 ? base->move : 1.0;
    out->move = t->move == 50 ? m : m * nal_exp((t->move - 50) / 50.0 * 2.585 * LN2);

    out->noise = t->noise == ref.noise ? base->noise : t->noise / 100.0 * 0.8;
    out->width = t->width == ref.width ? base->width : t->width / 100.0;
}

void nal_note_name(int midi, char *buf)
{
    static const char *const names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
    };
    if (midi < 0) midi = 0;
    if (midi > 127) midi = 127;
    const char *n = names[midi % 12];
    int oct = midi / 12 - 1;
    int k = 0;
    while (*n) buf[k++] = *n++;
    if (oct < 0) { buf[k++] = '-'; oct = -oct; }
    buf[k++] = (char)('0' + oct);
    buf[k] = 0;
}

int nal_tune_notes(const nal_drone_params_t *p, char *buf, int size)
{
    int root = nal_midi_from_hz(p->root_hz), k = 0;
    if (size < 1) return 0;
    for (int i = 0; i < p->voices; i++) {
        char name[6];
        nal_note_name(root + p->semis[i], name);
        if (k + 7 >= size) break;
        if (i) buf[k++] = ' ';
        for (char *c = name; *c; c++) buf[k++] = *c;
    }
    buf[k] = 0;
    return k;
}
