/*
 * nal_presets.h: the four drones from the Python prototype.
 */

#ifndef NAL_PRESETS_H
#define NAL_PRESETS_H

#include "nal_drone.h"

#define NAL_PRESET_COUNT 4

extern const nal_drone_params_t nal_presets[NAL_PRESET_COUNT];

/* Short file-friendly names, same order: "tanpura-d", ... */
extern const char *const nal_preset_slugs[NAL_PRESET_COUNT];

#endif /* NAL_PRESETS_H */
