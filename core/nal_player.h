/*
 * nal_player.h: plays a drone and retunes it live.
 *
 * Two drones: the one playing and the next one. A change starts preparing
 * the next drone in small steps (nal_player_work), while the current one
 * keeps playing (nal_player_pull). When it is ready, the next pull lines it
 * up with the current one (same position, same noise) and crossfades.
 *
 * Single threaded: call work and pull from the same thread. On the iPod
 * both run in the UI tick, because the audio backend pulls from there.
 */

#ifndef NAL_PLAYER_H
#define NAL_PLAYER_H

#include "nal_drone.h"

#define NAL_PLAYER_TMP_FRAMES 1024

typedef struct {
    nal_drone_t *cur, *next;
    uint32_t rate;
    int playing;                  /* cur is sounding */
    int preparing;                /* next is being built */
    int ready;                    /* next is built, fade starts at next pull */
    int fading;
    uint32_t fade_at, fade_len;
    int has_pending;
    nal_drone_params_t pending;
    uint32_t changes;             /* completed retunes, for the UI */
    int16_t tmp[NAL_PLAYER_TMP_FRAMES * 2];
} nal_player_t;

/* `a` and `b` are the two drones (caller's memory). Fades last
   `fade_frames`. */
void nal_player_init(nal_player_t *pl, nal_drone_t *a, nal_drone_t *b,
                     uint32_t rate, uint32_t fade_frames);

/* Play these parameters: starts if idle, retunes if playing. A change that
   arrives while another is preparing replaces it; during a fade it waits. */
void nal_player_set(nal_player_t *pl, const nal_drone_params_t *p);

/* Do one step of pending work: one voice's tables or `budget` frames of
   measuring. Returns 1 while there is more to do. */
int nal_player_work(nal_player_t *pl, uint32_t budget);

/* The next `frames` frames of audio (silence before the first drone). */
void nal_player_pull(nal_player_t *pl, int16_t *out, uint32_t frames);

/* Stop and forget everything. */
void nal_player_stop(nal_player_t *pl);

/* The parameters you will hear once pending work is done. */
const nal_drone_params_t *nal_player_target(const nal_player_t *pl);

#endif /* NAL_PLAYER_H */
