#include "rpg.h"
#include "e3d.h"
#include <stdio.h>
#include <string.h>

extern void note(const char *m, float t);
extern void snd_clink(void);
extern void snd_beacon(void);

typedef struct {
    const char *name;
    int level;
    int exp;
    int exp_next;
    int hp;
    int max_hp;
    int mp;
    int max_mp;
    int atk;
    int mag;
    float spd_mult;
    float flame_reach;
    float magnet_dist;
} rpg_hero_t;

static rpg_hero_t s_party[4];
static int s_active = 0;
static int s_quest_idx = 0;
static int s_kills = 0;
static int s_start_gems = 0;
static float s_regen_t = 0.f;

static uint16_t rgb565_u(uint32_t c) {
    return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}

static void hud_txt(uint16_t *px, int w, int h, int x, int y, const char *s, uint32_t col, int sc) {
    int sh = sc > 1 ? sc / 2 + 1 : 1;
    e3d_text(px, w, w, h, x + sh, y + sh, s, 0x0000, sc);
    e3d_text(px, w, w, h, x, y, s, rgb565_u(col), sc);
}

void rpg_on_start(void) {
    s_party[0] = (rpg_hero_t){ "WARRIOR", 1, 0, 60,  4, 4,  5,  5, 8,  2, 1.00f, 5.2f, 3.2f };
    s_party[1] = (rpg_hero_t){ "MAGE",    1, 0, 60,  4, 4, 20, 20, 3, 12, 0.95f, 8.8f, 3.5f };
    s_party[2] = (rpg_hero_t){ "ROGUE",   1, 0, 60,  4, 4, 10, 10, 6,  5, 1.32f, 5.5f, 6.2f };
    s_party[3] = (rpg_hero_t){ "CLERIC",  1, 0, 60,  4, 4, 15, 15, 4,  9, 1.00f, 6.0f, 4.0f };
    s_active = 0;
    s_quest_idx = 0;
    s_kills = 0;
    s_start_gems = 0;
    s_regen_t = 0.f;
    note("RPG MODE: L2/SEL SWITCHES CLASS", 3.5f);
}

void rpg_on_switch_party(float *px, float *py, float *pz, int *hp) {
    (void)px; (void)py; (void)pz;
    s_party[s_active].hp = *hp > 0 ? *hp : 1;
    s_active = (s_active + 1) % 4;
    *hp = s_party[s_active].hp;
    char msg[64];
    snprintf(msg, sizeof(msg), "CLASS: %s (LV %d)", s_party[s_active].name, s_party[s_active].level);
    note(msg, 2.2f);
    snd_clink();
}

void rpg_on_kill(int enemy_type) {
    s_kills++;
    rpg_hero_t *h = &s_party[s_active];
    int gain = (enemy_type == 2) ? 35 : (enemy_type == 1) ? 20 : 15;
    if (s_active == 2) gain += 5; /* Rogue bonus XP */
    h->exp += gain;
    if (h->exp >= h->exp_next) {
        h->level++;
        h->exp -= h->exp_next;
        h->exp_next = (int)(h->exp_next * 1.4f);
        h->atk += 2;
        h->mag += 2;
        h->max_mp += 4;
        h->mp = h->max_mp;
        h->hp = 4;
        char msg[64];
        snprintf(msg, sizeof(msg), "%s LEVEL UP! LV %d", h->name, h->level);
        note(msg, 3.0f);
        snd_beacon();
    }
}

void rpg_on_step(float dt, int gems, int beacons_lit, float *px, float *py, float *pz, int *hp) {
    (void)px; (void)py; (void)pz;
    rpg_hero_t *h = &s_party[s_active];
    h->hp = *hp;

    /* Cleric passive healing */
    if (s_active == 3 && *hp > 0 && *hp < 4) {
        s_regen_t += dt;
        if (s_regen_t >= 8.0f) {
            s_regen_t = 0.f;
            (*hp)++;
            h->hp = *hp;
            note("CLERIC REGEN +1 HEART", 1.8f);
        }
    } else {
        s_regen_t = 0.f;
    }

    /* Sequential RPG Quests */
    if (s_quest_idx == 0 && (gems - s_start_gems) >= 15) {
        s_quest_idx = 1;
        rpg_on_kill(2);
        note("QUEST 1 CLEAR! +35 XP", 3.0f);
    } else if (s_quest_idx == 1 && s_kills >= 3) {
        s_quest_idx = 2;
        rpg_on_kill(2);
        note("QUEST 2 CLEAR! +35 XP", 3.0f);
    } else if (s_quest_idx == 2 && beacons_lit >= 2) {
        s_quest_idx = 3;
        rpg_on_kill(2);
        note("ALL RPG QUESTS COMPLETE!", 3.5f);
    }
}

void rpg_draw_hud(uint16_t *px, int w, int h, int ts) {
    const rpg_hero_t *hero = &s_party[s_active];
    char line1[64], line2[64];
    snprintf(line1, sizeof(line1), "%s LV%d  XP:%d/%d  ATK:%d MAG:%d",
             hero->name, hero->level, hero->exp, hero->exp_next, hero->atk, hero->mag);

    if (s_quest_idx == 0)
        snprintf(line2, sizeof(line2), "QUEST 1: GATHER 15 GEMS");
    else if (s_quest_idx == 1)
        snprintf(line2, sizeof(line2), "QUEST 2: DEFEAT CREATURES (%d/3)", s_kills);
    else if (s_quest_idx == 2)
        snprintf(line2, sizeof(line2), "QUEST 3: LIGHT 2 BEACONS");
    else
        snprintf(line2, sizeof(line2), "QUESTS COMPLETE - OPEN PORTAL!");

    int y0 = ts * 18;
    hud_txt(px, w, h, ts * 6, y0, line1, 0x80FF90, ts);
    hud_txt(px, w, h, ts * 6, y0 + ts * 10, line2, 0x70D8FF, ts);
}

float rpg_speed_mult(void)  { return s_party[s_active].spd_mult; }
float rpg_flame_reach(void) { return s_party[s_active].flame_reach; }
float rpg_magnet_dist(void) { return s_party[s_active].magnet_dist; }
