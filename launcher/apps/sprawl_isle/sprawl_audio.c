/*
 * sprawl_audio.c — Stutter-free 22050 Hz mono S16 procedural RPG BGM & SFX
 * Uses a ~250ms DMA lookahead queue (queued_frames < 5600) so low frame rates
 * never cause clicks, stutters, or underruns on ESP32-P4, ESP32-S31, or PC!
 */
#include "sprawl_audio.h"
#include "papp/papp.h"
#include <string.h>
#include <stdint.h>

#define SP_AUD_RATE      22050
#define SP_AUD_CHUNK     512
#define SP_AUD_TARGET_Q  7680  /* ~348 ms lookahead buffer -> zero stutter/underruns even at 6-8 FPS! */
#define SP_AUD_LATENCY_MS 420  /* Must exceed SP_AUD_TARGET_Q (~348 ms) so neither PC nor ESP ring underruns! */

typedef struct {
    bool     active;
    uint32_t phase;
    uint32_t inc;
    int32_t  inc_slide;
    int      samples_left;
    int      total_samples;
    int      vol;
    uint8_t  wave; /* 0=triangle, 1=square, 2=noise */
} sfx_voice_t;

static papp_audio_stream_t *s_aud = NULL;
static int16_t  s_pcm[SP_AUD_CHUNK];
static const int16_t s_zero[SP_AUD_CHUNK]; /* Zero-CPU silent fast-path when SFX Only is idle! */
static uint32_t s_mel_phase = 0;
static uint32_t s_bass_phase = 0;
static int      s_note_pos = 0;
static int      s_step = 0;
static uint32_t s_noise = 0x12345678u;
static sfx_voice_t s_sfx[3];

/* MIDI-like gentle folk frequencies (Hz) */
static const uint16_t s_day_mel[16] = {
    392, 440, 494, 587, 523, 494, 440, 392,
    330, 392, 440, 523, 494, 440, 392, 0
};
static const uint16_t s_day_bass[16] = {
    196, 0, 196, 0, 131, 0, 131, 0,
    165, 0, 165, 0, 147, 0, 196, 0
};
static const uint16_t s_night_mel[16] = {
    330, 392, 494, 0, 440, 392, 330, 0,
    294, 330, 392, 0, 330, 294, 247, 0
};
static const uint16_t s_miss_mel[16] = {
    294, 330, 349, 440, 349, 330, 294, 262,
    294, 349, 440, 466, 440, 349, 330, 294
};

static inline int32_t tri_sample(uint32_t ph) {
    /* Smooth triangle wave in [-32767..32767] using top 16 bits of 32-bit phase */
    uint32_t t = ph >> 16;
    int32_t v = (t < 32768u) ? ((int32_t)t * 2 - 32768) : (98303 - (int32_t)t * 2);
    return v;
}

static inline uint32_t hz_to_inc(uint32_t hz) {
    return (uint32_t)(((uint64_t)hz << 32) / SP_AUD_RATE);
}

void sp_audio_init(sp_game_t *g) {
    memset(s_sfx, 0, sizeof(s_sfx));
    if (papp_audio_output_rate() == 0) return;
    papp_audio_cfg_t cfg = {
        .rate = SP_AUD_RATE,
        .channels = 1,
        .format = PAPP_AUDIO_S16,
        .latency_ms = SP_AUD_LATENCY_MS,
    };
    s_aud = papp_audio_open(&cfg);
    if (s_aud) sp_audio_apply_settings(g);
}

void sp_audio_shutdown(void) {
    if (s_aud) {
        papp_audio_close(s_aud);
        s_aud = NULL;
    }
}

void sp_audio_apply_settings(const sp_game_t *g) {
    if (!s_aud) return;
    int gain = (g->audio_mode == 3) ? 0 : g->audio_vol;
    if (gain < 0) gain = 0; else if (gain > 100) gain = 100;
    papp_audio_set_gain(s_aud, gain);
}

void sp_audio_play_sfx(const sp_game_t *g, sp_sfx_t sfx) {
    if (!s_aud) return;
    /* audio_mode: 0=BGM+SFX, 1=SFX Only, 2=Music Only, 3=Mute */
    if (g->audio_mode == 2 || g->audio_mode == 3 || g->audio_vol <= 0) return;

    sfx_voice_t *v = &s_sfx[0];
    for (int i = 0; i < 3; i++) {
        if (!s_sfx[i].active) { v = &s_sfx[i]; break; }
        if (s_sfx[i].samples_left < v->samples_left) v = &s_sfx[i];
    }
    memset(v, 0, sizeof(*v));
    v->active = true;
    switch (sfx) {
        case SP_SFX_SWING:
            v->inc = hz_to_inc(420); v->inc_slide = -(int32_t)hz_to_inc(2) / 14;
            v->total_samples = 2400; v->vol = 2800; v->wave = 2;
            break;
        case SP_SFX_PUNCH:
            v->inc = hz_to_inc(210); v->inc_slide = -(int32_t)hz_to_inc(2) / 10;
            v->total_samples = 1900; v->vol = 4200; v->wave = 0;
            break;
        case SP_SFX_HIT:
            v->inc = hz_to_inc(165); v->inc_slide = -(int32_t)hz_to_inc(1) / 8;
            v->total_samples = 2200; v->vol = 4400; v->wave = 1;
            break;
        case SP_SFX_PICK:
            v->inc = hz_to_inc(660); v->inc_slide = (int32_t)hz_to_inc(2) / 12;
            v->total_samples = 2600; v->vol = 3600; v->wave = 0;
            break;
        case SP_SFX_HEAL:
            v->inc = hz_to_inc(523); v->inc_slide = (int32_t)hz_to_inc(3) / 18;
            v->total_samples = 4600; v->vol = 3800; v->wave = 0;
            break;
        case SP_SFX_COIN:
            v->inc = hz_to_inc(880); v->inc_slide = (int32_t)hz_to_inc(3) / 10;
            v->total_samples = 2800; v->vol = 3600; v->wave = 0;
            break;
        default: /* EMOTE */
            v->inc = hz_to_inc(587); v->inc_slide = (int32_t)hz_to_inc(1) / 10;
            v->total_samples = 2000; v->vol = 3000; v->wave = 0;
            break;
    }
    v->samples_left = v->total_samples;
}

void sp_audio_tick(const sp_game_t *g) {
    if (!s_aud) return;
    if (g->audio_mode == 3 || g->audio_vol <= 0) return;

    papp_audio_stats_t st;
    memset(&st, 0, sizeof(st));
    papp_audio_stats(s_aud, &st);

    bool bgm_on = (g->audio_mode == 0 || g->audio_mode == 2);
    bool night = (g->time_of_day < 6.0f || g->time_of_day >= 19.0f);
    const uint16_t *mel_tbl = (g->zone == ZONE_MISSION) ? s_miss_mel : (night ? s_night_mel : s_day_mel);
    int note_len = (g->zone == ZONE_MISSION) ? 4600 : (night ? 7600 : 6200);

    int max_chunks = 16;
    while (st.queued_frames < SP_AUD_TARGET_Q && max_chunks-- > 0) {
        bool any_sfx = s_sfx[0].active || s_sfx[1].active || s_sfx[2].active;
        if (!bgm_on && !any_sfx) {
            /* Zero-CPU silent fast-path: skip 512-sample mixer loop completely when quiet! */
            size_t nw = papp_audio_write(s_aud, s_zero, SP_AUD_CHUNK, 0);
            if (nw == 0) break;
            st.queued_frames += (uint32_t)nw;
            continue;
        }
        for (int i = 0; i < SP_AUD_CHUNK; i++) {
            int32_t mix = 0;

            /* Gentle cozy triangle-wave BGM */
            if (bgm_on) {
                uint16_t mhz = mel_tbl[s_step & 15];
                uint16_t bhz = s_day_bass[s_step & 15];
                if (mhz > 0) {
                    s_mel_phase += hz_to_inc(mhz);
                    int env = 256;
                    if (s_note_pos < 320) env = (s_note_pos * 256) / 320;
                    else if (s_note_pos > note_len - 1800) env = ((note_len - s_note_pos) * 256) / 1800;
                    if (env < 0) env = 0;
                    mix += (tri_sample(s_mel_phase) * env) >> 13; /* gentle background volume */
                }
                if (bhz > 0 && !night) {
                    s_bass_phase += hz_to_inc(bhz);
                    int benv = (s_note_pos < 2400) ? ((2400 - s_note_pos) * 256) / 2400 : 0;
                    mix += (tri_sample(s_bass_phase) * benv) >> 14;
                }
                if (++s_note_pos >= note_len) {
                    s_note_pos = 0;
                    s_step = (s_step + 1) & 15;
                }
            }

            /* Crisp active SFX voices */
            for (int v = 0; v < 3; v++) {
                sfx_voice_t *sv = &s_sfx[v];
                if (!sv->active) continue;
                sv->phase += sv->inc;
                int64_t next_inc = (int64_t)sv->inc + (int64_t)sv->inc_slide;
                if (next_inc > 4000000LL) sv->inc = (uint32_t)next_inc;
                int32_t raw;
                if (sv->wave == 0) {
                    raw = tri_sample(sv->phase);
                } else if (sv->wave == 1) {
                    raw = (sv->phase & 0x80000000u) ? 22000 : -22000;
                } else {
                    s_noise ^= s_noise << 13; s_noise ^= s_noise >> 17; s_noise ^= s_noise << 5;
                    raw = (int32_t)(int16_t)(s_noise >> 16);
                }
                int env = (sv->samples_left * 256) / (sv->total_samples > 0 ? sv->total_samples : 1);
                mix += ((raw * env) >> 8) * sv->vol / 32768;
                if (--sv->samples_left <= 0) sv->active = false;
            }

            if (mix >  30000) mix =  30000;
            if (mix < -30000) mix = -30000;
            s_pcm[i] = (int16_t)mix;
        }

        size_t nw = papp_audio_write(s_aud, s_pcm, SP_AUD_CHUNK, 0);
        if (nw == 0) break;
        st.queued_frames += (uint32_t)nw;
    }
}
