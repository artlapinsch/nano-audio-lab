/*
 * nal_tune.h: the parameter page, as plain numbers.
 *
 * A tune is a preset plus the seven controls from the nano-drone spec: root
 * note, chord, detune, brightness, movement, noise and width. Sliders run
 * 0..100. Brightness and movement are relative, 50 = the preset. The others
 * are absolute, and start where the preset puts them.
 */

#ifndef NAL_TUNE_H
#define NAL_TUNE_H

#include "nal_drone.h"

#define NAL_CHORD_COUNT 8       /* 0 is the preset's own chord */
#define NAL_ROOT_MIN    24      /* C1 */
#define NAL_ROOT_MAX    60      /* C4 */

typedef struct {
    const char *name;
    int8_t  semis[NAL_DRONE_MAX_VOICES];
    uint8_t voices;
} nal_chord_t;

/* Entry 0 is a placeholder for "the preset's chord". */
extern const nal_chord_t nal_chords[NAL_CHORD_COUNT];

typedef struct {
    int root;       /* MIDI note */
    int chord;      /* index into nal_chords, 0 = preset */
    int detune;     /* 0..100 -> 0..1.2 Hz */
    int bright;     /* 0..100, 50 = preset, +-2 octaves of cutoff */
    int move;       /* 0..100, 50 = preset, LFOs 1/6x .. 6x */
    int noise;      /* 0..100 -> 0..0.8 */
    int width;      /* 0..100 -> 0..1 */
} nal_tune_t;

/* The tune that reproduces `base` exactly. */
void nal_tune_from_preset(nal_tune_t *t, const nal_drone_params_t *base);

/* Clamp every field to its range. */
void nal_tune_clamp(nal_tune_t *t);

/* Drone parameters for `t` on top of `base`. */
void nal_tune_apply(const nal_tune_t *t, const nal_drone_params_t *base,
                    nal_drone_params_t *out);

/* Note name, like "D2" or "F#4". `buf` needs 5 bytes. */
void nal_note_name(int midi, char *buf);

/* The notes `p` plays, like "D2 A2 D3 A3". Returns the length written. */
int nal_tune_notes(const nal_drone_params_t *p, char *buf, int size);

/* Nearest MIDI note to a frequency. */
int nal_midi_from_hz(double hz);

#endif /* NAL_TUNE_H */
