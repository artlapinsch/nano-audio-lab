/*
 * nal_player.c: see nal_player.h.
 */

#include "nal_player.h"

void nal_player_init(nal_player_t *pl, nal_drone_t *a, nal_drone_t *b,
                     uint32_t rate, uint32_t fade_frames)
{
    pl->cur = a;
    pl->next = b;
    pl->rate = rate;
    pl->fade_len = fade_frames ? fade_frames : 1;
    pl->changes = 0;
    nal_player_stop(pl);
}

void nal_player_stop(nal_player_t *pl)
{
    pl->playing = 0;
    pl->preparing = 0;
    pl->ready = 0;
    pl->fading = 0;
    pl->fade_at = 0;
    pl->has_pending = 0;
}

void nal_player_set(nal_player_t *pl, const nal_drone_params_t *p)
{
    pl->pending = *p;
    pl->has_pending = 1;
    /* A newer change makes the one being built stale: drop it. A drone
       that is already built or fading in is kept and the change waits. */
    if (pl->preparing) pl->preparing = 0;
}

static void swap(nal_player_t *pl)
{
    nal_drone_t *t = pl->cur;
    pl->cur = pl->next;
    pl->next = t;
}

int nal_player_work(nal_player_t *pl, uint32_t budget)
{
    if (!pl->preparing && !pl->ready && !pl->fading && pl->has_pending) {
        const nal_drone_t *prev = pl->playing ? pl->cur : 0;
        pl->has_pending = 0;
        if (nal_drone_begin_stream(pl->next, &pl->pending, pl->rate, prev) != 0)
            return pl->has_pending;          /* bad parameters: ignore */
        pl->preparing = 1;
        return 1;
    }
    if (pl->preparing) {
        if (!nal_drone_step(pl->next, budget)) return 1;
        pl->preparing = 0;
        if (pl->playing) {
            pl->ready = 1;
        } else {
            swap(pl);
            pl->playing = 1;
        }
        pl->changes++;
    }
    return pl->has_pending || pl->preparing;
}

void nal_player_pull(nal_player_t *pl, int16_t *out, uint32_t frames)
{
    if (!pl->playing) {
        for (uint32_t i = 0; i < 2 * frames; i++) out[i] = 0;
        return;
    }
    if (pl->ready) {
        nal_drone_sync(pl->next, pl->cur);
        pl->ready = 0;
        pl->fading = 1;
        pl->fade_at = 0;
    }
    if (!pl->fading) {
        nal_drone_stream(pl->cur, out, frames);
        return;
    }
    pl->fade_at = nal_drone_crossfade(pl->cur, pl->next, out, frames,
                                      pl->fade_at, pl->fade_len,
                                      pl->tmp, NAL_PLAYER_TMP_FRAMES);
    if (pl->fade_at >= pl->fade_len) {
        swap(pl);
        pl->fading = 0;
    }
}

const nal_drone_params_t *nal_player_target(const nal_player_t *pl)
{
    if (pl->has_pending) return &pl->pending;
    if (pl->preparing || pl->ready || pl->fading) return &pl->next->p;
    return &pl->cur->p;
}
