/*
 * nal_presets.c: values from experiments/drone-prototype/drone.py.
 */

#include "nal_presets.h"

const nal_drone_params_t nal_presets[NAL_PRESET_COUNT] = {
    {
        .name = "Tanpura D", .root_hz = 73.42,
        .semis = { 0, 7, 12, 19 }, .voices = 4,
        .shape = 0.8, .cut_lo_hz = 500, .cut_hi_hz = 2200, .cut_cycles = 1,
        .detune_hz = 0.35, .width = 0.6, .rate = 11025,
    },
    {
        .name = "Dark Sub A", .root_hz = 55.0,
        .semis = { 0, 12, 7 }, .voices = 3,
        .shape = 0.35, .cut_lo_hz = 180, .cut_hi_hz = 700, .cut_cycles = 1,
        .detune_hz = 0.15, .width = 0.4,
        .noise = 0.12, .noise_lo_hz = 60, .noise_hi_hz = 400, .rate = 11025,
    },
    {
        .name = "Glass E", .root_hz = 164.81,
        .semis = { 0, 7, 14, 15, 22 }, .voices = 5,
        .shape = 0.15, .cut_lo_hz = 1500, .cut_hi_hz = 4500, .cut_cycles = 2,
        .detune_hz = 0.6, .width = 0.9, .rate = 11025,
    },
    {
        .name = "Wind F", .root_hz = 87.31,
        .semis = { 0, 7, 10, 17 }, .voices = 4,
        .shape = 0.5, .cut_lo_hz = 300, .cut_hi_hz = 1200, .cut_cycles = 1,
        .detune_hz = 0.25, .width = 0.8,
        .noise = 0.45, .noise_lo_hz = 400, .noise_hi_hz = 3500, .rate = 11025,
    },
};

const char *const nal_preset_slugs[NAL_PRESET_COUNT] = {
    "tanpura-d", "dark-sub-a", "glass-e", "wind-f",
};
