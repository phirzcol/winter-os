/*
 * sprawl_audio.h — Smooth, stutter-free 22050 Hz procedural RPG BGM & SFX
 * Keeps ~250ms buffered ahead so audio stays silky-clean even at 10 FPS on P4/S31!
 */
#pragma once

#include "sprawl_types.h"

typedef enum {
    SP_SFX_SWING = 0,
    SP_SFX_PUNCH,
    SP_SFX_HIT,
    SP_SFX_PICK,
    SP_SFX_HEAL,
    SP_SFX_COIN,
    SP_SFX_EMOTE,
} sp_sfx_t;

void sp_audio_init(sp_game_t *g);
void sp_audio_shutdown(void);
void sp_audio_apply_settings(const sp_game_t *g);
void sp_audio_play_sfx(const sp_game_t *g, sp_sfx_t sfx);
void sp_audio_tick(const sp_game_t *g);
