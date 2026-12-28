/*
 * main.c — Sprawl Isle (Public Holiday Release for ESP32-P4 & PC Launcher)
 *
 * Self-contained 3D island RPG sandbox & 4-player LAN cross-play co-op:
 *  - Stretched Sprawl Isle + open ocean only, Day/Night cycle & live weather
 *  - Named community chatbot NPCs (Mina, Bram, Rowan, Tessa, Kael, Gideon)
 *  - Coffee Shop ("Sprawl Roast") + Offer Coffee & Sit Down conversations
 *  - Buy/Sell General Shop, 4-Bed Enterable Inn, Farms & Practice Yard
 *  - Wild West Perimeter (low-tier drops) + Mission Kiosk 3x3 Mash-Up Suite
 *    (Forest / Cave / Castle x Easy / Normal / Hard) with high-tier drops
 *  - 4-Player Local LAN Cross-Play (P4 <-> P4, PC <-> P4, PC <-> PC)
 *  - 50%-transparent speech balloons, On-Screen Keyboard Popup & Emote Window
 */
#include "papp/papp.h"
#include "sprawl_types.h"
#include "sprawl_meshes.h"
#include "sprawl_world.h"
#include "sprawl_npcs.h"
#include "sprawl_net.h"
#include "sprawl_ui.h"
#include "sprawl_custom_map.h"
#include "sprawl_audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

PAPP_MANIFEST(.id = "winter.sprawl_isle", .name = "Sprawl Isle", .version = "1.0.0", .main_stack = 14336);

static sp_game_t g_game;

static float dist2d(float ax, float az, float bx, float bz) {
    float dx = ax - bx, dz = az - bz;
    return sqrtf(dx * dx + dz * dz);
}

static bool same_drop_area(const sp_game_t *g, const sp_drop_t *d) {
    if (!d || !d->active || d->zone != (uint8_t)g->zone) return false;
    if (g->is_custom_map) return strcmp(d->map_file, g->custom_map_file) == 0;
    return d->map_file[0] == '\0';
}

static void spawn_loot_pouch(sp_game_t *g, float x, float y, float z, int gold, int loot_id, int w_pcs, int a_pcs) {
    int slot = -1;
    for (int i = 0; i < SP_MAX_DROPS; i++) {
        if (!g->drops[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0; /* Recycle oldest drop if 32 pouches are already on ground */
    sp_drop_t *d = &g->drops[slot];
    memset(d, 0, sizeof(*d));
    d->active = true;
    d->is_death_pack = false;
    d->x = x; d->y = y; d->z = z;
    d->gold = gold;
    if (loot_id >= 0 && loot_id < LOOT_COUNT) d->loot[loot_id] = 1;
    d->equip_weap_pieces = w_pcs;
    d->equip_armor_pieces = a_pcs;
    d->zone = (uint8_t)g->zone;
    if (g->is_custom_map) snprintf(d->map_file, sizeof(d->map_file), "%s", g->custom_map_file);
}

static void add_proj_ex(sp_game_t *g, uint8_t kind, uint8_t style, bool from_player, float x, float y, float z,
                        float vx, float vy, float vz, float life, float rad, int dmg) {
    for (int i = 0; i < SP_MAX_PROJ; i++) {
        if (!g->projs[i].active) {
            sp_proj_t *p = &g->projs[i];
            p->active = true; p->kind = kind; p->style = style; p->from_player = from_player;
            p->x = x; p->y = y; p->z = z;
            p->vx = vx; p->vy = vy; p->vz = vz;
            float hspd = sqrtf(vx * vx + vz * vz);
            p->yaw   = atan2f(vz, vx) * (180.0f / 3.1415926f);
            p->pitch = (hspd > 0.01f) ? (atan2f(vy, hspd) * (180.0f / 3.1415926f)) : 0.0f;
            p->life = life; p->radius = rad; p->dmg = dmg;
            return;
        }
    }
}

static void add_proj(sp_game_t *g, uint8_t kind, bool from_player, float x, float y, float z,
                     float vx, float vz, float life, float rad, int dmg) {
    float vy = 0.0f;
    if (!from_player && kind != 3 && kind != 5) {
        /* Aim enemy arrows, bolts & venom vertically toward the player's torso on hills/stairs! */
        float hspd = sqrtf(vx * vx + vz * vz);
        float hd = dist2d(x, z, g->px, g->pz);
        if (hspd > 0.5f && hd > 0.5f) {
            float t_flight = hd / hspd;
            vy = ((g->py + 1.12f) - y) / t_flight;
            if (vy >  hspd * 0.9f) vy =  hspd * 0.9f;
            if (vy < -hspd * 0.9f) vy = -hspd * 0.9f;
        }
    }
    add_proj_ex(g, kind, (uint8_t)g->hero_class, from_player, x, y, z, vx, vy, vz, life, rad, dmg);
}

void sp_spawn_ally_proj(sp_game_t *g, uint8_t kind, float x, float y, float z, float vx, float vz, int dmg) {
    add_proj_ex(g, kind, (kind == 0) ? CLASS_RANGER : CLASS_ARCHMAGE, true, x, y, z, vx, 0.0f, vz, 1.8f, 0.85f, dmg);
}

/* ── Shared Party XP Pool & Level-Up Progression ────────────────────────── */
static int enemy_xp_reward(const sp_game_t *g, const sp_enemy_t *e) {
    int xp = 18;
    switch (e->kind) {
        case EN_SLIME_GREEN:  xp = 18; break;
        case EN_SLIME_BLUE:   xp = 24; break;
        case EN_SKEL_SWORD:   xp = 30; break;
        case EN_SKEL_ARCHER:  xp = 32; break;
        case EN_SKEL_MAGE:    xp = 36; break;
        case EN_SKEL_BIG:     xp = 75; break;
        case EN_MIMIC:        xp = 80; break;
        case EN_DK_SWORD:     xp = 48; break;
        case EN_DK_XBOW:      xp = 48; break;
        case EN_DK_CAPTAIN:   xp = 105; break;
        case EN_DREAD_LANCER: xp = 180; break;
        case EN_SPIDER:       xp = 28;  break;
        case EN_SPIDER_MB:    xp = 115; break;
        case EN_SPIDER_BOSS:  xp = 210; break;
        case EN_MERMAN:       xp = 34;  break;
        case EN_MERWOMAN:     xp = 34;  break;
        case EN_MERFOLK_MB:   xp = 125; break;
        case EN_MERFOLK_BOSS: xp = 230; break;
        case EN_VAMPIRE:      xp = 240; break;
        case EN_ZOMBIE:       xp = 45;  break;
        case EN_WEREWOLF:     xp = 64;  break;
        case EN_GOBLIN:       xp = 32;  break;
        case EN_FERAL_ZOMBIE: xp = 42;  break;
        case EN_BIG_BAD:      xp = 500; break;
        case EN_GIANT_WASP:   xp = 38;  break;
        case EN_WOOD_DRYAD:   xp = 56;  break;
        case EN_HORNED_BUNNY: xp = 26;  break;
        case EN_WOLF_KOBOLD:  xp = 52;  break;
        case EN_LAMIA_WILD:   xp = 68;  break;
    }
    if (!e->is_wild) xp += (int)g->mission_diff * 22;
    if (e->is_boss) xp += 110;
    return xp;
}

void sp_grant_shared_xp(sp_game_t *g, int xp_gain, int gold_share, const char *src_name) {
    if (xp_gain <= 0) return;
    if (g->level < 1) g->level = 1;
    if (g->xp_next < 50) g->xp_next = 100 + (g->level - 1) * 45;
    g->xp += xp_gain;
    g->monsters_slain++;
    if (gold_share > 0) g->gold += gold_share;

    char xtxt[36];
    if (gold_share > 0) snprintf(xtxt, sizeof(xtxt), "+%d XP +%dG", xp_gain, gold_share);
    else snprintf(xtxt, sizeof(xtxt), "+%d XP (Shared)", xp_gain);
    sp_world_add_float(g, g->px, g->py + 2.8f, g->pz, xtxt, sp_rgb565(120, 238, 255));

    bool leveled = false;
    while (g->xp >= g->xp_next) {
        g->xp -= g->xp_next;
        g->level++;
        g->xp_next = 100 + (g->level - 1) * 45;
        g->max_hp += 15;
        g->hp = g->max_hp;
        leveled = true;
    }
    if (leveled) {
        sp_audio_play_sfx(g, SP_SFX_COIN);
        char lvmsg[96];
        snprintf(lvmsg, sizeof(lvmsg), "LEVEL UP! Lv.%d! Max HP %d (+2 ATK) [Shared XP]", g->level, g->max_hp);
        sp_world_toast(g, lvmsg);
    } else if (src_name && src_name[0] && gold_share > 0) {
        char sh[88];
        snprintf(sh, sizeof(sh), "Party defeated %s! Shared +%d XP & +%dG!", src_name, xp_gain, gold_share);
        sp_world_toast(g, sh);
    }
}

/* ── Apply Damage & Loot Drop for Any Hit Enemy (Local, Follower, OR Remote LAN!) ── */
static void hit_enemy_impl(sp_game_t *g, int enemy_idx, int dmg, bool from_remote) {
    if (enemy_idx < 0 || enemy_idx >= SP_MAX_ENEMIES) return;
    sp_enemy_t *e = &g->enemies[enemy_idx];
    if (!e->active) return;
    if (!from_remote) sp_net_send_hit(g, enemy_idx, dmg);
    if (e->state == 4) e->state = 0; /* Wake Mimic! */
    int actual = (e->state == 3) ? (dmg * 3) / 2 : dmg;
    e->hp -= actual;
    e->hit_flash = 0.16f;
    char txt[24];
    snprintf(txt, sizeof(txt), "-%d", actual);
    sp_world_add_float(g, e->x, e->y + 2.0f, e->z, txt, sp_rgb565(255, 240, 118));
    if (!from_remote) sp_audio_play_sfx(g, SP_SFX_HIT);

    if (e->hp <= 0) {
        /* On LAN Client, wait a split second for Host's authoritative destruction + Shared XP broadcast! */
        if (g->lan_role == LAN_CLIENT) {
            e->hp = 1;
            return;
        }
        e->active = false;
        e->hp = 0;
        e->respawn_t = 0.0f; /* Cross-world monster permanence: cleared foes stay defeated! */
        sp_net_broadcast_enemy_death(g, enemy_idx);

        int drop_id = LOOT_SLIME_GEL;
        int gold_drop = 6;
        if (e->is_wild) {
            if (e->kind == EN_SLIME_GREEN)     { drop_id = LOOT_SLIME_GEL;  gold_drop = 5; }
            else if (e->kind == EN_SLIME_BLUE) { drop_id = LOOT_MOSS_CLUMP; gold_drop = 7; }
            else if (e->kind == EN_SPIDER)     { drop_id = LOOT_WILD_FANG;  gold_drop = 10; }
            else if (e->kind == EN_SPIDER_MB)  { drop_id = LOOT_CAVE_CRYSTAL; gold_drop = 60; }
            else if (e->kind == EN_SPIDER_BOSS){ drop_id = LOOT_LANCER_EMBLEM; gold_drop = 135; }
            else if (e->kind == EN_MERMAN || e->kind == EN_MERWOMAN) { drop_id = LOOT_CAVE_CRYSTAL; gold_drop = 18; }
            else if (e->kind == EN_MERFOLK_MB) { drop_id = LOOT_MIMIC_RUBY; gold_drop = 75; }
            else if (e->kind == EN_MERFOLK_BOSS){ drop_id = LOOT_LANCER_EMBLEM; gold_drop = 160; }
            else if (e->kind == EN_VAMPIRE)    { drop_id = LOOT_DARK_CREST; gold_drop = 150; }
            else if (e->kind == EN_ZOMBIE)     { drop_id = LOOT_BONE_SHARD; gold_drop = 18; }
            else if (e->kind == EN_WEREWOLF)   { drop_id = LOOT_WILD_FANG;  gold_drop = e->is_boss ? 165 : 28; }
            else if (e->kind == EN_GOBLIN)     { drop_id = LOOT_MOSS_CLUMP; gold_drop = e->is_boss ? 130 : 14; }
            else if (e->kind == EN_FERAL_ZOMBIE){ drop_id = LOOT_BONE_SHARD; gold_drop = e->is_boss ? 140 : 16; }
            else if (e->kind == EN_BIG_BAD)    { drop_id = LOOT_LANCER_EMBLEM; gold_drop = 500; }
            else if (e->kind == EN_GIANT_WASP) { drop_id = LOOT_ANTIDOTE_HERB; gold_drop = e->is_boss ? 120 : 18; }
            else if (e->kind == EN_WOOD_DRYAD) { drop_id = LOOT_FOREST_CORE;   gold_drop = e->is_boss ? 145 : 26; }
            else if (e->kind == EN_HORNED_BUNNY){ drop_id = LOOT_WILD_BERRIES; gold_drop = e->is_boss ? 95  : 12; }
            else if (e->kind == EN_WOLF_KOBOLD){ drop_id = LOOT_WILD_FANG;     gold_drop = e->is_boss ? 140 : 24; }
            else if (e->kind == EN_LAMIA_WILD) { drop_id = LOOT_CAVE_CRYSTAL;  gold_drop = e->is_boss ? 160 : 32; }
            else                               { drop_id = LOOT_BONE_SHARD; gold_drop = e->is_boss ? 120 : 9; }
        } else {
            if (e->kind == EN_DREAD_LANCER)    { drop_id = LOOT_LANCER_EMBLEM; gold_drop = 95; }
            else if (e->kind == EN_MIMIC)      { drop_id = LOOT_MIMIC_RUBY;    gold_drop = 65; }
            else if (g->mission_style == MSTYLE_CASTLE || e->kind >= EN_DK_SWORD) { drop_id = LOOT_DARK_CREST; gold_drop = 32; }
            else if (g->mission_style == MSTYLE_CAVE) { drop_id = LOOT_CAVE_CRYSTAL; gold_drop = 26; }
            else                               { drop_id = LOOT_FOREST_CORE;   gold_drop = 22; }
            gold_drop += (int)g->mission_diff * 15;
        }
        /* Drop physical 3D Loot Pouch on the ground (stays until picked up or area re-entered!) */
        bool is_mb = (e->kind == EN_SPIDER_MB || e->kind == EN_MERFOLK_MB ||
                      e->kind == EN_DK_CAPTAIN || e->kind == EN_SKEL_BIG || e->kind == EN_MIMIC);
        int w_pcs = 0, a_pcs = 0;
        if (e->is_boss) { w_pcs = 2; a_pcs = 1; }
        else if (is_mb) { w_pcs = 1; a_pcs = 1; }
        else if (((enemy_idx + g->monsters_slain) & 1) == 0) w_pcs = 1;
        else a_pcs = 1;
        spawn_loot_pouch(g, e->x, e->y, e->z, gold_drop, drop_id, w_pcs, a_pcs);

        int xp_gain = enemy_xp_reward(g, e);
        sp_net_broadcast_xp(g, xp_gain, 0, e->is_boss ? "Boss" : "Monster");
        sp_grant_shared_xp(g, xp_gain, 0, e->is_boss ? "Boss" : "Monster");

        /* BIG BAD DEFEATED (Malakor, The Hollow Sovereign): Victory + Reset Storyline Cycle! */
        if (e->kind == EN_BIG_BAD) {
            g->big_bad_clears++;
            g->story_stage = 0; /* Must start the storyline quests over to unlock & fight Malakor again! */
            g->active_goal = 0;
            g->gold += 500;
            sp_audio_play_sfx(g, SP_SFX_COIN);
            sp_world_save_game(g);
            char vmsg[96];
            snprintf(vmsg, sizeof(vmsg), "MALAKOR BANISHED! (#%d) +500G! Seals scatter anew — start Storyline over to re-unlock!", (int)g->big_bad_clears);
            sp_world_toast(g, vmsg);
        } else if (e->is_boss && g->is_custom_map && strncmp(g->custom_map_file, "rd_", 3) == 0) {
            /* Remote Themed Radial Dungeon Boss Defeated! */
            static const char *rd_files[6] = {
                "rd_ironspire_vault.spmap", "rd_highkeep_keep.spmap", "rd_silverleaf_den.spmap",
                "rd_yukimi_grotto.spmap",   "rd_khem_tomb.spmap",     "rd_vampire_crypt.spmap"
            };
            for (int ri = 0; ri < 6; ri++) {
                if (strstr(g->custom_map_file, rd_files[ri]) != NULL) {
                    g->radial_done_mask |= (uint8_t)(1u << ri);
                    g->gold += 150;
                    g->equip_weap_pieces++;
                    g->equip_armor_pieces++;
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_save_game(g);
                    sp_world_toast(g, "RADIAL DUNGEON CLEARED! +150G, +2 Equip Pieces! Return outside or press [G] for Goals!");
                    break;
                }
            }
        }

        sp_world_add_float(g, e->x, e->y + 2.6f, e->z, "LOOT POUCH!", sp_rgb565(255, 224, 96));

        if (e->is_boss && g->zone == ZONE_MISSION && !g->mission_cleared) {
            g->mission_cleared = true;
            g->missions_cleared[g->mission_style][g->mission_diff]++;
            int bonus = (g->mission_diff == MDIFF_EASY) ? 100 : (g->mission_diff == MDIFF_NORMAL ? 220 : 400);
            g->gold += bonus;
            if (g->nprops < SP_MAX_PROPS) {
                sp_prop_t *pr = &g->props[g->nprops++];
                pr->kind = PROP_PORTAL; pr->x = e->x; pr->y = e->y; pr->z = e->z;
                pr->yaw = 0.0f; pr->radius = 1.0f; pr->solid = false;
            }
            char win[96];
            snprintf(win, sizeof(win), "MISSION CLEAR! +%dG Bonus! Step on the Portal to return!", bonus);
            sp_world_toast(g, win);
        }
    }
}

void sp_apply_enemy_hit(sp_game_t *g, int enemy_idx, int dmg, bool from_remote) {
    hit_enemy_impl(g, enemy_idx, dmg, from_remote);
}

void sp_apply_dummy_hit(sp_game_t *g, int dummy_idx, int dmg) {
    int dcnt = 0;
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        if (p->kind != PROP_DUMMY) continue;
        if (dcnt == dummy_idx) {
            p->hit_flash = 10;
            char txt[24];
            snprintf(txt, sizeof(txt), "-%d!", dmg > 0 ? dmg : 14);
            sp_world_add_float(g, p->x, p->y + 2.2f, p->z, txt, sp_rgb565(255, 224, 96));
            sp_audio_play_sfx(g, SP_SFX_HIT);
            return;
        }
        dcnt++;
    }
}

static void hit_enemy(sp_game_t *g, sp_enemy_t *e, int dmg) {
    int idx = (int)(e - g->enemies);
    hit_enemy_impl(g, idx, dmg, false);
}

/* ── Player 360-Degree Attack (Auto-Arm + 2.5x Sneak Attack Critical!) ──── */
static void do_player_attack(sp_game_t *g) {
    if (g->atk_cd > 0.0f) return;
    if (!g->weapon_armed) {
        g->weapon_armed = true;
    }
    bool is_katana = (g->has_katana && g->equip_katana);
    bool is_boxer = (!is_katana && g->hero_class == CLASS_BOXER);
    bool sneak_crit = (g->sneaking && g->stealth_state < 2);
    sp_audio_play_sfx(g, is_boxer ? SP_SFX_PUNCH : SP_SFX_SWING);
    g->atk_cd   = is_katana ? 0.34f : (is_boxer ? 0.28f : 0.42f); /* Crisp fast Katana slash! */
    g->atk_anim = is_katana ? 0.34f : (is_boxer ? 0.28f : 0.42f);
    g->atk_combo ^= 1;

    float rad = g->pyaw * (3.1415926f / 180.0f);
    float fx = cosf(rad), fz = sinf(rad);
    float hx = g->px + fx * (is_katana ? 2.35f : (is_boxer ? 1.8f : 2.0f));
    float hz = g->pz + fz * (is_katana ? 2.35f : (is_boxer ? 1.8f : 2.0f));
    bool bare_hands = (!is_katana && g->weapon_tier == 0 && g->weapon_plus == 0 && !g->has_starter_weap);
    int base_dmg = is_katana ? 26 : (bare_hands ? (is_boxer ? 11 : 9) : (is_boxer ? 14 : 16));
    int dmg = base_dmg + g->weapon_tier * 10 + g->weapon_plus * 5 + (g->level > 1 ? (g->level - 1) * 2 : 0);
    if (sneak_crit) {
        dmg = (dmg * 5) / 2; /* 2.5x Sneak Attack Bonus! */
    }

    /* Ranged classes launch bespoke class magic sprites / wind-trailed 3D arrows aimed in TRUE 3D
     * toward the exact point in space under the center reticle (looking down shoots down, up shoots up!). */
    if (!is_katana && (g->hero_class == CLASS_ARCHMAGE || g->hero_class == CLASS_PRIEST ||
        g->hero_class == CLASS_GADGETEER || g->hero_class == CLASS_RANGER || g->hero_class == CLASS_WITCH)) {
        uint8_t pk = (g->hero_class == CLASS_RANGER) ? 0 : 2; /* 0 = 3D Arrow+Wind, 2 = Class Magic Sprite */
        float spd = (g->hero_class == CLASS_RANGER) ? 18.5f : 16.0f;
        float apitch = g->cam_pitch;
        if (g->first_person) {
            if (apitch < -45.0f) apitch = -45.0f;
            if (apitch >  45.0f) apitch =  45.0f;
        } else {
            if (apitch > -8.0f)  apitch = -24.0f;
            if (apitch < -44.0f) apitch = -44.0f;
        }
        float cy_r = g->cam_yaw * (3.1415926f / 180.0f);
        float cp_r = apitch * (3.1415926f / 180.0f);
        float dx3 = cosf(cy_r) * cosf(cp_r);
        float dy3 = sinf(cp_r);
        float dz3 = sinf(cy_r) * cosf(cp_r);
        g->pyaw = g->cam_yaw;

        float sy0 = g->py + (g->first_person ? (g->sneaking ? 1.24f : 1.66f) : (g->sneaking ? 0.94f : 1.32f));
        float sx0 = g->px + dx3 * 0.72f;
        float sy1 = sy0   + dy3 * 0.72f;
        float sz0 = g->pz + dz3 * 0.72f;

        if (g->aim_has_hit) {
            float tx = g->aim_hit_x - sx0;
            float ty = g->aim_hit_y - sy1;
            float tz = g->aim_hit_z - sz0;
            float td = sqrtf(tx * tx + ty * ty + tz * tz);
            if (td > 0.9f) {
                dx3 = tx / td;
                dy3 = ty / td;
                dz3 = tz / td;
            }
        }
        add_proj_ex(g, pk, (uint8_t)g->hero_class, true, sx0, sy1, sz0,
                    dx3 * spd, dy3 * spd, dz3 * spd, 2.2f, 0.85f, dmg);
        /* Priest heals a little HP on cast! */
        if (g->hero_class == CLASS_PRIEST && g->hp < g->max_hp) {
            g->hp += 4;
            if (g->hp > g->max_hp) g->hp = g->max_hp;
        }
        if (sneak_crit) {
            sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "SNEAK 2.5x!", sp_rgb565(255, 232, 96));
        }
    } else if (!g->first_person) {
        /* Third-person only: melee slash visual burst (First-person uses pure 3D shoulder-pivoted weapon swing!) */
        add_proj_ex(g, 5, (uint8_t)g->hero_class, true, g->px + fx * 1.35f, g->py + (g->sneaking ? 0.88f : 1.20f), g->pz + fz * 1.35f,
                    fx * 4.2f, 0.0f, fz * 4.2f, 0.22f, 0.8f, 0);
    }

    /* Practice Dummies & Cuttable Giant Spider Webs! */
    int dcnt = 0;
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        if (p->kind == PROP_SPIDER_WEB) {
            if (dist2d(hx, hz, p->x, p->z) < 4.5f || dist2d(g->px, g->pz, p->x, p->z) < 4.4f) {
                sp_world_add_float(g, p->x, p->y + 1.8f, p->z, "WEB CUT!", sp_rgb565(235, 246, 255));
                sp_world_toast(g, "Sliced through the sticky spider web!");
                g->props[i] = g->props[--g->nprops];
                i--;
            }
            continue;
        }
        if (p->kind != PROP_DUMMY) continue;
        if (dist2d(hx, hz, p->x, p->z) < 2.3f) {
            p->hit_flash = 8;
            char txt[28];
            snprintf(txt, sizeof(txt), sneak_crit ? "SNEAK -%d!" : "-%d!", dmg);
            sp_world_add_float(g, p->x, p->y + 2.1f, p->z, txt, sp_rgb565(255, 224, 96));
            sp_net_send_hit(g, 128 + dcnt, dmg);
        }
        dcnt++;
    }

    /* Close-range 360-degree Melee Hit (also provokes non-hostile Vampire & Zombie NPCs if struck!) */
    sp_npc_provoke_at(g, hx, hz, 2.8f);
    bool hit_any = false;
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        float range = e->is_boss ? 3.2f : 2.6f;
        if (dist2d(hx, hz, e->x, e->z) < range || dist2d(g->px, g->pz, e->x, e->z) < 2.1f) {
            hit_enemy(g, e, dmg);
            hit_any = true;
        }
    }
    if (hit_any && sneak_crit) {
        sp_audio_play_sfx(g, SP_SFX_COIN);
        char sm[64];
        snprintf(sm, sizeof(sm), "SNEAK ATTACK! 2.5x Critical Strike (-%d)!", dmg);
        sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, "SNEAK 2.5x!", sp_rgb565(255, 232, 96));
        sp_world_toast(g, sm);
    }
}

/* ── Outdoor Real-Time Camp Tent (No indoors/dungeons; never skips time; 2m -> Well Rested!) ── */
void sp_toggle_camp_tent(sp_game_t *g) {
    if (g->in_tent) {
        g->in_tent = false;
        g->tent_pitched = false;
        g->tent_rest_t = 0.0f;
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, "Packed up your Camp Tent!");
        return;
    }
    if (g->zone != ZONE_ISLAND || g->is_underground) {
        sp_world_toast(g, "No camping indoors or in dungeons! Pitch your tent outdoors!");
        return;
    }
    float rad = g->cam_yaw * (3.1415926f / 180.0f);
    float tx = g->px + cosf(rad) * 1.4f;
    float tz = g->pz + sinf(rad) * 1.4f;
    if (!sp_world_is_walkable(g, tx, tz, 0.9f)) { tx = g->px; tz = g->pz; }
    g->tent_pitched = true;
    g->tent_x = tx;
    g->tent_z = tz;
    g->tent_y = sp_world_height_at(g, tx, tz);
    g->in_tent = true;
    g->tent_rest_t = 0.0f;
    g->sit_timer = 0.0f;
    g->sneaking = false;
    g->sprinting = false;
    sp_audio_play_sfx(g, SP_SFX_PICK);
    sp_world_toast(g, "Pitched Camp Tent! Resting in real time (2m -> Well Rested) | [B] Pack Up");
}

/* ── Execute a Single Targeted Prop Interaction (Skyrim Reticle-Driven!) ── */
static bool act_on_prop_idx(sp_game_t *g, int idx) {
    if (idx < 0 || idx >= g->nprops) return false;
    sp_prop_t *pr = &g->props[idx];
    if (pr->kind == PROP_ROCKET) {
        return sp_rocket_try_board(g);
    }
    if (pr->kind == PROP_BUSH && pr->variant == 1) {
        int qty = 1 + (((int)(pr->x + pr->z) + g->day_count) & 1);
        g->loot[LOOT_WILD_BERRIES] += qty;
        pr->variant = 0;
        pr->hit_flash = 650;
        char ft[32], msg[96];
        snprintf(ft, sizeof(ft), "+%d Wild Berries!", qty);
        snprintf(msg, sizeof(msg), "Picked +%d Wild Berries! Eat (+25 HP) or sell (8G) at Bram's Shop.", qty);
        sp_world_add_float(g, pr->x, pr->y + 1.6f, pr->z, ft, sp_rgb565(255, 198, 92));
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, msg);
        return true;
    }
    if (pr->kind == PROP_HERB && pr->variant == 1) {
        g->loot[LOOT_ANTIDOTE_HERB]++;
        pr->variant = 0;
        pr->hit_flash = 650;
        char ft[32], msg[96];
        snprintf(ft, sizeof(ft), "+1 Antidote Herb!");
        snprintf(msg, sizeof(msg), "Picked Antidote Herb! (Have %d) Cure Poison [RB/H] or bring 3 to Sage Mira!", g->loot[LOOT_ANTIDOTE_HERB]);
        sp_world_add_float(g, pr->x, pr->y + 1.5f, pr->z, ft, sp_rgb565(132, 248, 255));
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, msg);
        return true;
    }
    if (pr->kind == PROP_PLAQUE) {
        const char *ttl = "Plaque";
        const char *body = sp_plaque_text(pr->variant, &ttl);
        uint8_t prev_tix = g->follower_tickets;
        bool is_new = sp_world_record_plaque_found(g, pr->variant);
        int pcnt = sp_plaques_found_count(g);
        char msg[96];
        if (g->follower_tickets > prev_tix) {
            snprintf(msg, sizeof(msg), "TICKET EARNED! [%s] %.50s (%d/%d)", ttl, body, pcnt, SP_PLAQUE_COUNT);
            sp_world_add_float(g, pr->x, pr->y + 2.1f, pr->z, "+1 FOLLOWER TICKET!", sp_rgb565(126, 255, 168));
        } else if (is_new) {
            snprintf(msg, sizeof(msg), "NEW (%d/%d) [%s] %.54s", pcnt, SP_PLAQUE_COUNT, ttl, body);
            sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, ttl, sp_rgb565(255, 224, 96));
        } else {
            snprintf(msg, sizeof(msg), "[%s] %.72s", ttl, body);
            sp_world_add_float(g, pr->x, pr->y + 1.8f, pr->z, ttl, sp_rgb565(255, 224, 96));
        }
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, msg);
        return true;
    }
    if (pr->kind == PROP_TOMBSTONE) {
        static const char *tomb_epitaphs[16] = {
            "Monique - Loved Child",
            "Sir Tripsalot - Tripped over his own cape during a dramatic exit.",
            "Barnaby Brew - Drank the bubbling green potion anyway.",
            "Crusty Pete - Insisted the werewolf just wanted belly rubs.",
            "Gilda Gold - Buried with her tax forms and a stern frown.",
            "Wobbly Ned - Lost a 3-day staring contest with a gargoyle.",
            "Chef Sizzle - Flambeed a swamp mushroom far too enthusiastically.",
            "Fidgety Fred - Could not resist pressing the big red button.",
            "Misty Mae - Swore the glowing purple toadstool tasted like pie.",
            "Captain Soggy - Proudly launched a solid-brick rowboat.",
            "Bouncing Bob - Tested gravity from the bell tower twice.",
            "Snoring Sam - Slept right through an entire goblin raid.",
            "Polite Percy - Held the dungeon door open for a Mimic.",
            "Lucky Lou - Finally ran out of luck on Friday the 13th.",
            "Barkeep Gus - Asked for five minutes of peace and quiet.",
            "Alchemist Al - Accidentally turned himself into prize turnips."
        };
        const char *ep = tomb_epitaphs[pr->variant % 16];
        bool is_monique = (pr->variant == 0);
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z,
                           is_monique ? "Monique - Loved Child" : "Tombstone",
                           is_monique ? sp_rgb565(255, 240, 224) : sp_rgb565(198, 226, 178));
        sp_world_toast(g, ep);
        return true;
    }
    if (pr->kind == PROP_MSG_POST) {
        sp_audio_play_sfx(g, SP_SFX_EMOTE);
        sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "Daily Post!", sp_rgb565(255, 236, 140));
        sp_world_toast(g, sp_daily_post_text(g->day_count));
        return true;
    }
    if (pr->kind == PROP_BENCH) {
        g->sit_timer = 8.0f;
        sp_world_toast(g, "You take a relaxing seat on the wooden bench.");
        return true;
    }
    if (pr->kind == PROP_ONSEN_POOL) {
        if (g->gold >= 15) {
            g->gold -= 15;
            g->hp = g->max_hp;
            g->stamina = g->max_stamina;
            g->poison_t = 0.0f;
            g->well_rested_t = 600.0f;
            g->sit_timer = 5.0f;
            sp_audio_play_sfx(g, SP_SFX_HEAL);
            sp_world_add_float(g, pr->x, pr->y + 2.2f, pr->z, "ONSEN SOAK! FULL HP+STAM", sp_rgb565(120, 248, 255));
            sp_world_toast(g, "Paid 15G for Yukimi Hot Springs! Warm mineral soak restored Full HP, Stamina & Well Rested!");
        } else {
            sp_world_toast(g, "Yukimi Hot Springs admission is 15G! (Relaxing mineral soak: Full HP, Stamina & Well Rested)");
        }
        return true;
    }
    if (pr->kind == PROP_HORSE) {
        sp_audio_play_sfx(g, SP_SFX_EMOTE);
        sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "*Nicker!*", sp_rgb565(255, 224, 128));
        sp_world_toast(g, "You pat the sturdy medieval warhorse on the neck — it nickers happily!");
        return true;
    }
    if (pr->kind == PROP_MED_WELL) {
        g->hp += 15; if (g->hp > g->max_hp) g->hp = g->max_hp;
        g->stamina = g->max_stamina;
        sp_audio_play_sfx(g, SP_SFX_HEAL);
        sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "+15 HP & STAMINA", sp_rgb565(120, 236, 255));
        sp_world_toast(g, "You drink cool fresh water from the village stone well (+15 HP & Full Stamina)!");
        return true;
    }
    if (pr->kind == PROP_AIRLOCK) {
        return sp_rocket_return_from_station(g);
    }
    if (pr->kind == PROP_CAMPFIRE) {
        if (g->hp < g->max_hp) {
            g->hp += 15;
            if (g->hp > g->max_hp) g->hp = g->max_hp;
            sp_audio_play_sfx(g, SP_SFX_HEAL);
            sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "+15 HP (Warm!)", sp_rgb565(255, 186, 82));
            sp_world_toast(g, "You warm your hands by the crackling campfire (+15 HP)!");
        } else {
            sp_world_toast(g, "The village campfire crackles warmly. (HP already full!)");
        }
        return true;
    }
    if (g->zone == ZONE_INN) {
        if (pr->kind == PROP_GUILD_DESK) { g->ui_mode = UI_GUILD_DESK; g->ui_cursor = 0; return true; }
        if (pr->kind == PROP_QUEST_BOARD) { g->ui_mode = UI_GOALS; g->ui_cursor = 0; return true; }
        if (pr->kind == PROP_ANVIL) { g->ui_mode = UI_FORGE; g->ui_cursor = 0; return true; }
        if (pr->kind == PROP_BARREL_WEAP) {
            g->has_starter_weap = true; g->weapon_armed = true;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, "STARTER WEAP (0G)", sp_rgb565(255, 226, 112));
            sp_world_toast(g, "Took free Starter Weapon (0G value) from the Forge barrel!");
            return true;
        }
        if (pr->kind == PROP_BARREL_ARMOR) {
            g->has_starter_armor = true;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, "STARTER GEAR (0G)", sp_rgb565(132, 248, 255));
            sp_world_toast(g, "Took free Starter Wearable (0G value) from the Forge barrel!");
            return true;
        }
        if (pr->kind == PROP_ITEM_TORCH) {
            g->torches++;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, "Picked up a spare Torch from the workbench! Press [LT/F] to light.");
            g->props[idx] = g->props[--g->nprops];
            return true;
        }
        if (pr->kind == PROP_BED || pr->kind == PROP_DOUBLE_BED) { g->ui_mode = UI_INN_BED; g->ui_cursor = 0; return true; }
        if (pr->kind == PROP_FIREPLACE) {
            if (g->hp < g->max_hp) {
                g->hp += 15; if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "+15 HP (Hearth)", sp_rgb565(255, 198, 92));
                sp_world_toast(g, "You warm up by the crackling stone fireplace (+15 HP)!");
            } else {
                sp_world_toast(g, "The stone fireplace crackles cozily! (HP already full!)");
            }
            return true;
        }
        if (pr->kind == PROP_DINING_TABLE || pr->kind == PROP_COFFEE_TABLE || pr->kind == PROP_SHELF) {
            if (g->interior_kind == PROP_GEN_SHOP) { g->ui_mode = UI_SHOP; g->ui_cursor = 0; return true; }
            if (g->interior_kind == PROP_INN_EXT && strstr(g->interior_title, "Outpost") != NULL) {
                if (pr->kind == PROP_DINING_TABLE) { g->ui_mode = UI_SHOP; g->ui_cursor = 0; return true; }
                if (pr->kind == PROP_COFFEE_TABLE) {
                    if (g->gold >= 15) {
                        g->gold -= 15; g->coffee++;
                        sp_audio_play_sfx(g, SP_SFX_COIN);
                        sp_world_toast(g, "Outpost Coffee Bar: Brewed a fresh Hot Coffee (-15G)!");
                    } else {
                        sp_world_toast(g, "Outpost Coffee Bar: Fresh Hot Coffee is 15G!");
                    }
                    return true;
                }
            }
            if (g->interior_kind == PROP_GUILD_HALL && pr->kind == PROP_DINING_TABLE) { g->ui_mode = UI_KIOSK; g->ui_cursor = 0; return true; }
            if (g->interior_kind == PROP_COFFEE_SHOP && pr->kind != PROP_SHELF) {
                if (g->gold >= 15) {
                    g->gold -= 15; g->coffee++;
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_toast(g, "Bought a fresh Hot Coffee at the counter (-15G)!");
                } else {
                    g->sit_timer = 5.0f;
                    sp_world_toast(g, "You sit by the warm cups & plates. (Hot Coffee is 15G!)");
                }
                return true;
            }
            if (pr->kind == PROP_SHELF) sp_world_toast(g, "Shelves lined with sea charts, recipes, and family journals!");
            else { g->sit_timer = 5.5f; sp_world_toast(g, "The wooden dining table is set with warm plates and cups!"); }
            return true;
        }
        if (pr->kind == PROP_CHAIR) {
            g->sit_timer = 6.0f;
            sp_world_toast(g, "You pull up a wooden chair and take a seat.");
            return true;
        }
    } else if (g->zone == ZONE_MISSION && pr->kind == PROP_PORTAL) {
        float rx = g->return_x > 10.0f ? g->return_x : 174.0f;
        float rz = g->return_z > 10.0f ? g->return_z : 62.5f;
        sp_cmap_load_home(g, rx, rz, true);
        g->pyaw = 180.0f;
        g->cam_yaw = 180.0f;
        sp_followers_warp_to_player(g);
        sp_net_sync_world(g);
        sp_world_toast(g, "Returned to The Sprawl! Visit Bram to sell your loot!");
        return true;
    }
    return sp_cmap_act_prop(g, idx);
}

/* ── Skyrim Look-Based Interact: Executes ONLY What You Are Looking At Under the Reticle! ── */
static bool do_interact(sp_game_t *g) {
    if (g->in_tent) {
        sp_toggle_camp_tent(g);
        return true;
    }
    switch (g->reticle_kind) {
        case RET_NONE:
            return false;
        case RET_TENT:
            if (g->tent_pitched && dist2d(g->px, g->pz, g->tent_x, g->tent_z) < 4.2f) {
                g->in_tent = true;
                g->tent_rest_t = 0.0f;
                g->sneaking = false;
                g->sprinting = false;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_toast(g, "Resting inside your Camp Tent (2m -> Well Rested) | [B] Pack Up");
                return true;
            }
            return false;
        case RET_TRAIN:
            return sp_train_try_board(g);
        case RET_INN_EXIT:
            if (g->zone == ZONE_INN) {
                if (g->door_cd > 0.0f) return true;
                g->door_cd = 0.85f;
                g->reticle_kind = RET_NONE;
                g->reticle_idx = -1;
                float eyaw = g->return_yaw;
                if (g->is_custom_map && g->custom_map_file[0]) {
                    char ret_map[48];
                    snprintf(ret_map, sizeof(ret_map), "%.47s", g->custom_map_file);
                    sp_cmap_load_file(g, ret_map, g->return_x, g->return_z, true);
                } else {
                    sp_world_load_island(g, g->return_x > 10.0f ? g->return_x : 112.0f, g->return_z > 10.0f ? g->return_z : 67.5f);
                }
                g->pyaw = eyaw;
                g->cam_yaw = eyaw;
                sp_followers_warp_to_player(g);
                sp_net_sync_world(g);
                return true;
            }
            return false;
        case RET_ISLAND_KIOSK:
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
            return true;
        case RET_DEATH_PACK:
            if (same_drop_area(g, &g->death_pack)) {
                sp_drop_t *dp = &g->death_pack;
                g->gold    += dp->gold;
                g->coffee  += dp->coffee;
                g->potions += dp->potions;
                g->torches += dp->torches;
                for (int k = 0; k < LOOT_COUNT; k++) g->loot[k] += dp->loot[k];
                g->equip_weap_pieces  += dp->equip_weap_pieces;
                g->equip_armor_pieces += dp->equip_armor_pieces;
                if (dp->weapon_tier > g->weapon_tier || (dp->weapon_tier == g->weapon_tier && dp->weapon_plus > g->weapon_plus)) {
                    g->weapon_tier = dp->weapon_tier; g->weapon_plus = dp->weapon_plus;
                }
                if (dp->armor_tier > g->armor_tier || (dp->armor_tier == g->armor_tier && dp->armor_plus > g->armor_plus)) {
                    g->armor_tier = dp->armor_tier; g->armor_plus = dp->armor_plus;
                }
                g->has_starter_weap = true; g->has_starter_armor = true; g->weapon_armed = true;
                g->max_hp = 100 + (g->level > 1 ? (g->level - 1) * 15 : 0) + g->armor_tier * 25 + g->armor_plus * 15;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                dp->active = false;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, "GEAR RETRIEVED!", sp_rgb565(120, 248, 255));
                sp_world_toast(g, "Retrieved your Death Pack! All lost gold, items & upgraded gear restored!");
                sp_world_save_game(g);
                return true;
            }
            return false;
        case RET_DROP:
            if (g->reticle_idx >= 0 && g->reticle_idx < SP_MAX_DROPS && g->drops[g->reticle_idx].active) {
                sp_drop_t *d = &g->drops[g->reticle_idx];
                g->gold += d->gold;
                int loot_first = -1;
                for (int k = 0; k < LOOT_COUNT; k++) {
                    if (d->loot[k] > 0) { g->loot[k] += d->loot[k]; if (loot_first < 0) loot_first = k; }
                }
                g->equip_weap_pieces  += d->equip_weap_pieces;
                g->equip_armor_pieces += d->equip_armor_pieces;
                int ep = d->equip_weap_pieces + d->equip_armor_pieces;
                int total_ep = g->equip_weap_pieces + g->equip_armor_pieces;
                char msg[96];
                if (loot_first >= 0 && ep > 0)
                    snprintf(msg, sizeof(msg), "Looted +%dG, %s & +%d Equip Pc! (Smith: %d/5)", d->gold, g_loot_defs[loot_first].name, ep, total_ep);
                else if (loot_first >= 0)
                    snprintf(msg, sizeof(msg), "Looted +%dG & %s!", d->gold, g_loot_defs[loot_first].name);
                else
                    snprintf(msg, sizeof(msg), "Looted +%dG & +%d Equip Pc! (Smith: %d/5)", d->gold, ep, total_ep);
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_add_float(g, d->x, d->y + 1.6f, d->z, "+LOOT!", sp_rgb565(255, 226, 98));
                sp_world_toast(g, msg);
                d->active = false;
                return true;
            }
            return false;
        case RET_NPC:
            if (g->reticle_idx >= 0 && g->reticle_idx < g->nnpcs) {
                sp_npc_open_chat(g, g->reticle_idx);
                return true;
            }
            return false;
        case RET_PORTAL: {
            if (g->door_cd > 0.0f) return true;
            int pidx = g->reticle_idx;
            g->door_cd = 0.85f;
            g->reticle_kind = RET_NONE;
            g->reticle_idx = -1;
            return sp_cmap_act_portal(g, pidx);
        }
        case RET_PROP:
            return act_on_prop_idx(g, g->reticle_idx);
    }
    return false;
}

/* Legacy unused block removed cleanly above */
#if 0
static bool do_interact_legacy(sp_game_t *g) {
    if (g->in_tent) {
        sp_toggle_camp_tent(g);
        return true;
    }
    if (g->tent_pitched && dist2d(g->px, g->pz, g->tent_x, g->tent_z) < 3.2f) {
        g->in_tent = true;
        g->tent_rest_t = 0.0f;
        g->sneaking = false;
        g->sprinting = false;
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, "Resting inside your Camp Tent (2m -> Well Rested) | [B] Pack Up");
        return true;
    }
    /* 0. Board the 2-Car Steampunk Steam Train OR Gnomish Gunpowder Rocket! */
    if (sp_train_try_board(g)) return true;
    if (sp_rocket_try_board(g)) return true;

    /* 0a. Inside an Interior: Exit ONLY via Interact when right next to the South Exit Door! */
    if (g->zone == ZONE_INN) {
        if (dist2d(g->px, g->pz, 16.0f, 20.6f) < 2.8f) {
            if (g->is_custom_map && g->custom_map_file[0]) {
                sp_cmap_load_file(g, g->custom_map_file, g->return_x, g->return_z, true);
            } else {
                sp_world_load_island(g, g->return_x > 10.0f ? g->return_x : 112.0f, g->return_z > 10.0f ? g->return_z : 67.5f);
            }
            g->pyaw = 270.0f;
            g->cam_yaw = 90.0f;
            sp_followers_warp_to_player(g);
            sp_net_sync_world(g);
            return true;
        }
    }

    /* 0b. Dark Souls Death Pack Retrieval (returns everything dropped when you fell!) */
    if (same_drop_area(g, &g->death_pack) &&
        dist2d(g->px, g->pz, g->death_pack.x, g->death_pack.z) < 3.4f) {
        sp_drop_t *dp = &g->death_pack;
        g->gold    += dp->gold;
        g->coffee  += dp->coffee;
        g->potions += dp->potions;
        g->torches += dp->torches;
        for (int k = 0; k < LOOT_COUNT; k++) g->loot[k] += dp->loot[k];
        g->equip_weap_pieces  += dp->equip_weap_pieces;
        g->equip_armor_pieces += dp->equip_armor_pieces;
        if (dp->weapon_tier > g->weapon_tier || (dp->weapon_tier == g->weapon_tier && dp->weapon_plus > g->weapon_plus)) {
            g->weapon_tier = dp->weapon_tier;
            g->weapon_plus = dp->weapon_plus;
        }
        if (dp->armor_tier > g->armor_tier || (dp->armor_tier == g->armor_tier && dp->armor_plus > g->armor_plus)) {
            g->armor_tier = dp->armor_tier;
            g->armor_plus = dp->armor_plus;
        }
        g->has_starter_weap = true;
        g->has_starter_armor = true;
        g->weapon_armed = true;
        g->max_hp = 100 + (g->level > 1 ? (g->level - 1) * 15 : 0) + g->armor_tier * 25 + g->armor_plus * 15;
        if (g->hp > g->max_hp) g->hp = g->max_hp;
        dp->active = false;
        sp_audio_play_sfx(g, SP_SFX_COIN);
        sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, "GEAR RETRIEVED!", sp_rgb565(120, 248, 255));
        sp_world_toast(g, "Retrieved your Death Pack! All lost gold, items & upgraded gear restored!");
        sp_world_save_game(g);
        return true;
    }

    /* 0c. Physical Enemy Loot Pouches on the Ground! */
    for (int i = 0; i < SP_MAX_DROPS; i++) {
        sp_drop_t *d = &g->drops[i];
        if (!d->active) continue;
        if (dist2d(g->px, g->pz, d->x, d->z) < 3.2f) {
            g->gold += d->gold;
            int loot_first = -1;
            for (int k = 0; k < LOOT_COUNT; k++) {
                if (d->loot[k] > 0) { g->loot[k] += d->loot[k]; if (loot_first < 0) loot_first = k; }
            }
            g->equip_weap_pieces  += d->equip_weap_pieces;
            g->equip_armor_pieces += d->equip_armor_pieces;
            int ep = d->equip_weap_pieces + d->equip_armor_pieces;
            int total_ep = g->equip_weap_pieces + g->equip_armor_pieces;
            char msg[96];
            if (loot_first >= 0 && ep > 0) {
                snprintf(msg, sizeof(msg), "Looted +%dG, %s & +%d Equip Pc! (Smith: %d/5)",
                         d->gold, g_loot_defs[loot_first].name, ep, total_ep);
            } else if (loot_first >= 0) {
                snprintf(msg, sizeof(msg), "Looted +%dG & %s!", d->gold, g_loot_defs[loot_first].name);
            } else {
                snprintf(msg, sizeof(msg), "Looted +%dG & +%d Equip Pc! (Smith: %d/5)", d->gold, ep, total_ep);
            }
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_add_float(g, d->x, d->y + 1.6f, d->z, "+LOOT!", sp_rgb565(255, 226, 98));
            sp_world_toast(g, msg);
            d->active = false;
            return true;
        }
    }

    /* 1. Nearby Non-Hostile NPC Chatbot (skipped if a hostile enemy is right in melee range closer than the NPC!) */
    int npc = sp_npcs_find_nearest(g, 3.8f);
    if (npc >= 0) {
        float npc_d = dist2d(g->px, g->pz, g->npcs[npc].x, g->npcs[npc].z);
        bool enemy_closer = false;
        for (int i = 0; i < SP_MAX_ENEMIES; i++) {
            if (!g->enemies[i].active) continue;
            float ed = dist2d(g->px, g->pz, g->enemies[i].x, g->enemies[i].z);
            if (ed < 3.4f && ed < npc_d) { enemy_closer = true; break; }
        }
        if (!enemy_closer) {
            sp_npc_open_chat(g, npc);
            return true;
        }
    }

    /* 1b. World Item Pickups, Portals & Custom Map Building Doors (only right next to doorway!) */
    if (sp_cmap_try_pickup_and_building_act(g)) return true;

    /* 1c. Forage Wild Berries, Herbs, Brass Plaques, Message Post & Campfires! */
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *pr = &g->props[i];
        if (pr->kind == PROP_BUSH && pr->variant == 1 && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
            int qty = 1 + (((int)(pr->x + pr->z) + g->day_count) & 1);
            g->loot[LOOT_WILD_BERRIES] += qty;
            pr->variant = 0;
            pr->hit_flash = 650;
            char ft[32], msg[96];
            snprintf(ft, sizeof(ft), "+%d Wild Berries!", qty);
            snprintf(msg, sizeof(msg), "Picked +%d Wild Berries! Eat (+25 HP) or sell (8G) at Bram's Shop.", qty);
            sp_world_add_float(g, pr->x, pr->y + 1.6f, pr->z, ft, sp_rgb565(255, 198, 92));
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, msg);
            return true;
        }
        if (pr->kind == PROP_HERB && pr->variant == 1 && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
            g->loot[LOOT_ANTIDOTE_HERB]++;
            pr->variant = 0;
            pr->hit_flash = 650;
            char ft[32], msg[96];
            snprintf(ft, sizeof(ft), "+1 Antidote Herb!");
            snprintf(msg, sizeof(msg), "Picked Antidote Herb! (Have %d) Cure Poison [RB/H] or bring 3 to Sage Mira!", g->loot[LOOT_ANTIDOTE_HERB]);
            sp_world_add_float(g, pr->x, pr->y + 1.5f, pr->z, ft, sp_rgb565(132, 248, 255));
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, msg);
            return true;
        }
        if (pr->kind == PROP_PLAQUE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.0f) {
            const char *ttl = "Plaque";
            const char *body = sp_plaque_text(pr->variant, &ttl);
            uint8_t prev_tix = g->follower_tickets;
            bool is_new = sp_world_record_plaque_found(g, pr->variant);
            int pcnt = sp_plaques_found_count(g);
            char msg[96];
            if (g->follower_tickets > prev_tix) {
                snprintf(msg, sizeof(msg), "TICKET EARNED! [%s] %.50s (%d/%d)", ttl, body, pcnt, SP_PLAQUE_COUNT);
                sp_world_add_float(g, pr->x, pr->y + 2.1f, pr->z, "+1 FOLLOWER TICKET!", sp_rgb565(126, 255, 168));
            } else if (is_new) {
                snprintf(msg, sizeof(msg), "NEW (%d/%d) [%s] %.54s", pcnt, SP_PLAQUE_COUNT, ttl, body);
                sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, ttl, sp_rgb565(255, 224, 96));
            } else {
                snprintf(msg, sizeof(msg), "[%s] %.72s", ttl, body);
                sp_world_add_float(g, pr->x, pr->y + 1.8f, pr->z, ttl, sp_rgb565(255, 224, 96));
            }
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, msg);
            return true;
        }
        if (pr->kind == PROP_TOMBSTONE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
            static const char *tomb_epitaphs[16] = {
                "Monique - Loved Child",
                "Sir Tripsalot - Tripped over his own cape during a dramatic exit.",
                "Barnaby Brew - Drank the bubbling green potion anyway.",
                "Crusty Pete - Insisted the werewolf just wanted belly rubs.",
                "Gilda Gold - Buried with her tax forms and a stern frown.",
                "Wobbly Ned - Lost a 3-day staring contest with a gargoyle.",
                "Chef Sizzle - Flambeed a swamp mushroom far too enthusiastically.",
                "Fidgety Fred - Could not resist pressing the big red button.",
                "Misty Mae - Swore the glowing purple toadstool tasted like pie.",
                "Captain Soggy - Proudly launched a solid-brick rowboat.",
                "Bouncing Bob - Tested gravity from the bell tower twice.",
                "Snoring Sam - Slept right through an entire goblin raid.",
                "Polite Percy - Held the dungeon door open for a Mimic.",
                "Lucky Lou - Finally ran out of luck on Friday the 13th.",
                "Barkeep Gus - Asked for five minutes of peace and quiet.",
                "Alchemist Al - Accidentally turned himself into prize turnips."
            };
            const char *ep = tomb_epitaphs[pr->variant % 16];
            bool is_monique = (pr->variant == 0);
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z,
                               is_monique ? "Monique - Loved Child" : "Tombstone",
                               is_monique ? sp_rgb565(255, 240, 224) : sp_rgb565(198, 226, 178));
            sp_world_toast(g, ep);
            return true;
        }
        if (pr->kind == PROP_MSG_POST && dist2d(g->px, g->pz, pr->x, pr->z) < 3.4f) {
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "Daily Post!", sp_rgb565(255, 236, 140));
            sp_world_toast(g, sp_daily_post_text(g->day_count));
            return true;
        }
        if (pr->kind == PROP_BENCH && dist2d(g->px, g->pz, pr->x, pr->z) < 2.6f) {
            g->sit_timer = 8.0f;
            sp_world_toast(g, "You take a relaxing seat on the wooden bench.");
            return true;
        }
        if (pr->kind == PROP_ONSEN_POOL && dist2d(g->px, g->pz, pr->x, pr->z) < 4.8f) {
            if (g->gold >= 15) {
                g->gold -= 15;
                g->hp = g->max_hp;
                g->stamina = g->max_stamina;
                g->poison_t = 0.0f;
                g->well_rested_t = 600.0f;
                g->sit_timer = 5.0f;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_add_float(g, pr->x, pr->y + 2.2f, pr->z, "ONSEN SOAK! FULL HP+STAM", sp_rgb565(120, 248, 255));
                sp_world_toast(g, "Paid 15G for Yukimi Hot Springs! Warm mineral soak restored Full HP, Stamina & Well Rested!");
            } else {
                sp_world_toast(g, "Yukimi Hot Springs admission is 15G! (Relaxing mineral soak: Full HP, Stamina & Well Rested)");
            }
            return true;
        }
        if (pr->kind == PROP_HORSE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "*Nicker!*", sp_rgb565(255, 224, 128));
            sp_world_toast(g, "You pat the sturdy medieval warhorse on the neck — it nickers happily!");
            return true;
        }
        if (pr->kind == PROP_MED_WELL && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
            g->hp += 15; if (g->hp > g->max_hp) g->hp = g->max_hp;
            g->stamina = g->max_stamina;
            sp_audio_play_sfx(g, SP_SFX_HEAL);
            sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "+15 HP & STAMINA", sp_rgb565(120, 236, 255));
            sp_world_toast(g, "You drink cool fresh water from the village stone well (+15 HP & Full Stamina)!");
            return true;
        }
        if (pr->kind == PROP_AIRLOCK && dist2d(g->px, g->pz, pr->x, pr->z) < 4.2f) {
            return sp_rocket_return_from_station(g);
        }
        if (pr->kind == PROP_CAMPFIRE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.4f) {
            if (g->hp < g->max_hp) {
                g->hp += 15;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "+15 HP (Warm!)", sp_rgb565(255, 186, 82));
                sp_world_toast(g, "You warm your hands by the crackling campfire (+15 HP)!");
            } else {
                sp_world_toast(g, "The village campfire crackles warmly. (HP already full!)");
            }
            return true;
        }
    }

    if (g->zone == ZONE_ISLAND && !g->is_custom_map) {
        if (dist2d(g->px, g->pz, 162.0f, 56.0f) < 4.2f) {
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0; return true;
        }
        /* Enter built-in island buildings ONLY when standing right next to the front doorway! */
        for (int i = 0; i < g->nprops; i++) {
            const sp_prop_t *bp = &g->props[i];
            float dx = 0.0f, dz = 0.0f;
            if (!sp_world_building_door_pos(bp, &dx, &dz)) continue;
            if (dist2d(g->px, g->pz, dx, dz) < 2.85f) {
                const char *bn = "Cozy Cottage";
                if (bp->kind == PROP_INN_EXT) bn = "Four Bunks Inn";
                else if (bp->kind == PROP_COFFEE_SHOP) bn = "Mina & Leo's Sprawl Roast";
                else if (bp->kind == PROP_GEN_SHOP) bn = "Bram & Elena's Shop";
                else if (bp->kind == PROP_BARN) bn = "Tessa's North Farm Barn";
                else if (bp->kind == PROP_SHED) bn = "Kael's Work & Sparring Shed";
                else if (bp->kind == PROP_TOWNHOME) bn = "Rowan & Sera's Lantern Loft";
                else if (bp->kind == PROP_FORGE) bn = "Torg's Forge & Works";
                else if (bp->x < 108.0f) bn = "Mute's Quiet Grove Cabin";
                else if (bp->z < 55.0f) bn = "Winter's Watchhouse";
                else bn = "Tessa's Harbor Cottage";
                g->return_x = g->px; g->return_z = g->pz;
                sp_world_load_interior(g, bp->kind, bn, (uint32_t)((int)bp->x ^ (int)bp->z));
                sp_followers_warp_to_player(g);
                sp_net_sync_world(g);
                return true;
            }
        }
    } else if (g->zone == ZONE_INN) {
        for (int i = 0; i < g->nprops; i++) {
            sp_prop_t *pr = &g->props[i];
            if (pr->kind == PROP_GUILD_DESK && dist2d(g->px, g->pz, pr->x, pr->z) < 4.4f) {
                g->ui_mode = UI_GUILD_DESK; g->ui_cursor = 0;
                return true;
            }
            if (pr->kind == PROP_QUEST_BOARD && dist2d(g->px, g->pz, pr->x, pr->z) < 4.0f) {
                g->ui_mode = UI_GOALS; g->ui_cursor = 0;
                return true;
            }
            if (pr->kind == PROP_ANVIL && dist2d(g->px, g->pz, pr->x, pr->z) < 3.6f) {
                g->ui_mode = UI_FORGE; g->ui_cursor = 0;
                return true;
            }
            if (pr->kind == PROP_BARREL_WEAP && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
                g->has_starter_weap = true;
                g->weapon_armed = true;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, "STARTER WEAP (0G)", sp_rgb565(255, 226, 112));
                sp_world_toast(g, "Took free Starter Weapon (0G value) from the Forge barrel!");
                return true;
            }
            if (pr->kind == PROP_BARREL_ARMOR && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
                g->has_starter_armor = true;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_add_float(g, pr->x, pr->y + 1.9f, pr->z, "STARTER GEAR (0G)", sp_rgb565(132, 248, 255));
                sp_world_toast(g, "Took free Starter Wearable (0G value) from the Forge barrel!");
                return true;
            }
            if (pr->kind == PROP_ITEM_TORCH && dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
                g->torches++;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_toast(g, "Picked up a spare Torch from the workbench! Press [LT/F] to light.");
                g->props[i] = g->props[--g->nprops];
                return true;
            }
        }
        for (int i = 0; i < g->nprops; i++) {
            if ((g->props[i].kind == PROP_BED || g->props[i].kind == PROP_DOUBLE_BED) &&
                dist2d(g->px, g->pz, g->props[i].x, g->props[i].z) < 3.2f) {
                g->ui_mode = UI_INN_BED; g->ui_cursor = 0; return true;
            }
        }
        for (int i = 0; i < g->nprops; i++) {
            if (g->props[i].kind == PROP_FIREPLACE && dist2d(g->px, g->pz, g->props[i].x, g->props[i].z) < 3.4f) {
                if (g->hp < g->max_hp) {
                    g->hp += 15; if (g->hp > g->max_hp) g->hp = g->max_hp;
                    sp_audio_play_sfx(g, SP_SFX_HEAL);
                    sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "+15 HP (Hearth)", sp_rgb565(255, 198, 92));
                    sp_world_toast(g, "You warm up by the crackling stone fireplace (+15 HP)!");
                } else {
                    sp_world_toast(g, "The stone fireplace crackles cozily! (HP already full!)");
                }
                return true;
            }
        }
        for (int i = 0; i < g->nprops; i++) {
            sp_prop_t *pr = &g->props[i];
            if ((pr->kind == PROP_DINING_TABLE || pr->kind == PROP_COFFEE_TABLE || pr->kind == PROP_SHELF) &&
                dist2d(g->px, g->pz, pr->x, pr->z) < 3.2f) {
                if (g->interior_kind == PROP_GEN_SHOP) { g->ui_mode = UI_SHOP; g->ui_cursor = 0; return true; }
                if (g->interior_kind == PROP_INN_EXT && strstr(g->interior_title, "Outpost") != NULL) {
                    if (pr->kind == PROP_DINING_TABLE) { g->ui_mode = UI_SHOP; g->ui_cursor = 0; return true; }
                    if (pr->kind == PROP_COFFEE_TABLE) {
                        if (g->gold >= 15) {
                            g->gold -= 15; g->coffee++;
                            sp_audio_play_sfx(g, SP_SFX_COIN);
                            sp_world_toast(g, "Outpost Coffee Bar: Brewed a fresh Hot Coffee (-15G)!");
                        } else {
                            sp_world_toast(g, "Outpost Coffee Bar: Fresh Hot Coffee is 15G!");
                        }
                        return true;
                    }
                }
                if (g->interior_kind == PROP_GUILD_HALL && pr->kind == PROP_DINING_TABLE) { g->ui_mode = UI_KIOSK; g->ui_cursor = 0; return true; }
                if (g->interior_kind == PROP_COFFEE_SHOP && pr->kind != PROP_SHELF) {
                    if (g->gold >= 15) {
                        g->gold -= 15; g->coffee++;
                        sp_audio_play_sfx(g, SP_SFX_COIN);
                        sp_world_toast(g, "Bought a fresh Hot Coffee at the counter (-15G)!");
                    } else {
                        g->sit_timer = 5.0f;
                        sp_world_toast(g, "You sit by the warm cups & plates. (Hot Coffee is 15G!)");
                    }
                    return true;
                }
                if (pr->kind == PROP_SHELF) {
                    sp_world_toast(g, "Shelves lined with sea charts, recipes, and family journals!");
                } else {
                    g->sit_timer = 5.5f;
                    sp_world_toast(g, "The wooden dining table is set with warm plates and cups!");
                }
                return true;
            }
            if (pr->kind == PROP_CHAIR && dist2d(g->px, g->pz, pr->x, pr->z) < 2.1f) {
                g->sit_timer = 6.0f;
                sp_world_toast(g, "You pull up a wooden chair and take a seat.");
                return true;
            }
        }
    } else if (g->zone == ZONE_MISSION) {
        for (int i = 0; i < g->nprops; i++) {
            if (g->props[i].kind == PROP_PORTAL && dist2d(g->px, g->pz, g->props[i].x, g->props[i].z) < 3.4f) {
                float rx = g->return_x > 10.0f ? g->return_x : 174.0f;
                float rz = g->return_z > 10.0f ? g->return_z : 62.5f;
                sp_cmap_load_home(g, rx, rz, true);
                g->pyaw = 180.0f;
                g->cam_yaw = 180.0f;
                sp_followers_warp_to_player(g);
                sp_net_sync_world(g);
                sp_world_toast(g, "Returned to The Sprawl! Visit Bram to sell your loot!");
                return true;
            }
        }
    }
    return false;
}
#endif

/* Unified Smart Action Button: Interacts with nearby Door / Non-Hostile NPC / Sign / Item, else Attacks! */
static void do_unified_action(sp_game_t *g) {
    if (do_interact(g)) return;
    if (g->first_person) g->pyaw = g->cam_yaw;
    do_player_attack(g);
}

/* ── Poison Status & Antidote Skill (Learned from Seafoa Herbalist!) ───── */
static void apply_poison(sp_game_t *g, float secs) {
    bool fresh = (g->poison_t <= 0.0f);
    if (secs > g->poison_t) g->poison_t = secs;
    if (fresh) {
        g->poison_tick_t = 2.4f;
        sp_world_add_float(g, g->px, g->py + 2.6f, g->pz, "POISONED!", sp_rgb565(168, 255, 86));
        sp_world_toast(g, g->has_antidote_skill
            ? "POISONED! Press [H] or MENU [M] to cast Antidote!"
            : "POISONED! Chew an Antidote Herb [H] or visit Sage Mira in Seafoa!");
    }
}

void sp_cast_antidote(sp_game_t *g) {
    if (g->has_antidote_skill) {
        if (g->antidote_cd > 0.0f) {
            sp_world_toast(g, "Antidote skill recharging (wait a moment)!");
            return;
        }
        bool was_p = (g->poison_t > 0.0f);
        g->poison_t = 0.0f;
        g->antidote_cd = 6.0f;
        g->hp += 15;
        if (g->hp > g->max_hp) g->hp = g->max_hp;
        sp_audio_play_sfx(g, SP_SFX_HEAL);
        sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, was_p ? "CURED! +15 HP" : "ANTIDOTE +15", sp_rgb565(120, 255, 224));
        sp_world_toast(g, was_p ? "Cast Antidote! Poison purged & +15 HP restored!" : "Cast Antidote! +15 HP restored!");
    } else if (g->loot[LOOT_ANTIDOTE_HERB] > 0) {
        bool was_p = (g->poison_t > 0.0f);
        g->loot[LOOT_ANTIDOTE_HERB]--;
        g->poison_t = 0.0f;
        g->hp += 10;
        if (g->hp > g->max_hp) g->hp = g->max_hp;
        sp_audio_play_sfx(g, SP_SFX_HEAL);
        sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, was_p ? "HERB CURE!" : "+10 HP", sp_rgb565(132, 248, 255));
        sp_world_toast(g, was_p ? "Chewed Antidote Herb! Poison cured! (Bring 3 to Sage Mira to learn skill!)" : "Chewed Antidote Herb! +10 HP!");
    } else {
        sp_world_toast(g, "No Antidote skill or Herbs yet! Look for herbs near the lone Spider on Seafoa!");
    }
}

/* ── Handheld Torch Item Toggle ([F] or MENU [M] — lights caves & nights!) ── */
void sp_toggle_torch(sp_game_t *g) {
    if (g->torch_lit) {
        g->torch_lit = false;
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, "Extinguished handheld Torch (remaining fuel saved!).");
        return;
    }
    if (g->torch_fuel_t <= 0.0f) {
        if (g->torches <= 0) {
            sp_world_toast(g, "No Torches left! Buy Torches (15G) at Bram's Shop or find them near caves!");
            return;
        }
        g->torches--;
        g->torch_fuel_t = 90.0f;
    }
    g->torch_lit = true;
    sp_audio_play_sfx(g, SP_SFX_PICK);
    sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, "TORCH LIT!", sp_rgb565(255, 206, 86));
    char tm[88];
    snprintf(tm, sizeof(tm), "Lit handheld Torch (%ds burn, %d spare)! Press [F] to extinguish.", (int)g->torch_fuel_t, g->torches);
    sp_world_toast(g, tm);
}

/* ── Sneak / Crouch, Arm / Holster, Voice/Audio Toggle & Skyrim Controller Presets ── */
void sp_toggle_sneak(sp_game_t *g) {
    g->sneaking = !g->sneaking;
    if (g->sneaking) g->sprinting = false;
    sp_audio_play_sfx(g, SP_SFX_PICK);
    sp_world_toast(g, g->sneaking
        ? "SNEAK MODE ON - Crouch in shadows for 2.5x Sneak Attack!"
        : "Stood up (Sneak OFF).");
}

void sp_toggle_weapon(sp_game_t *g) {
    g->weapon_armed = !g->weapon_armed;
    sp_audio_play_sfx(g, SP_SFX_PICK);
    sp_world_toast(g, g->weapon_armed
        ? "Weapon DRAWN - Ready in front!"
        : "Weapon SHEATHED - Arms lowered & unarmed.");
}

void sp_toggle_voice_audio(sp_game_t *g) {
    if (g->audio_mode != 3) {
        g->prev_audio_mode = g->audio_mode;
        g->audio_mode = 3;
        sp_audio_apply_settings(g);
        sp_world_toast(g, "Audio / Voice: MUTED (Press D-Up / [N] to Unmute)");
    } else {
        g->audio_mode = (g->prev_audio_mode < 3) ? g->prev_audio_mode : 1;
        sp_audio_apply_settings(g);
        sp_audio_play_sfx(g, SP_SFX_EMOTE);
        sp_world_toast(g, "Audio / Voice: LIVE!");
    }
}

void sp_ctrl_apply_preset(sp_game_t *g, uint8_t preset) {
    g->ctrl_preset = preset;
    g->ctrl_rebinding = -1;
    if (preset == 1) {
        /* Classic Handheld Preset (LB/RB turn camera, A = Attack/Interact, B = Jump, START = All Menus!) */
        g->ctrl_bind[ACT_ACTION]      = PAPP_BTN_A;
        g->ctrl_bind[ACT_JUMP]        = PAPP_BTN_B;
        g->ctrl_bind[ACT_SPRINT]      = PAPP_BTN_L2;
        g->ctrl_bind[ACT_SNEAK]       = PAPP_BTN_L3;
        g->ctrl_bind[ACT_WEAPON]      = PAPP_BTN_X;
        g->ctrl_bind[ACT_POV]         = PAPP_BTN_R3;
        g->ctrl_bind[ACT_TORCH]       = PAPP_BTN_Y;
        g->ctrl_bind[ACT_ANTIDOTE]    = PAPP_BTN_DOWN;
        g->ctrl_bind[ACT_CHAT]        = PAPP_BTN_SELECT;
        g->ctrl_bind[ACT_VOICE_AUDIO] = PAPP_BTN_UP;
        g->ctrl_bind[ACT_QUICK_HEAL]  = PAPP_BTN_R2;
        g->ctrl_bind[ACT_MENU]        = PAPP_BTN_START;
    } else {
        /* Default: Skyrim (Xbox) Layout! Unified Attack/Interact (A / RT), Jump = B, All Menus = START, Chat = VIEW! */
        g->ctrl_bind[ACT_ACTION]      = PAPP_BTN_A;      /* A (+ RT alias) = Attack / Interact / Door */
        g->ctrl_bind[ACT_JUMP]        = PAPP_BTN_B;      /* B  = Jump! */
        g->ctrl_bind[ACT_SPRINT]      = PAPP_BTN_L1;     /* LB = Hold to Sprint / Run */
        g->ctrl_bind[ACT_SNEAK]       = PAPP_BTN_L3;     /* L3 = Sneak / Crouch */
        g->ctrl_bind[ACT_WEAPON]      = PAPP_BTN_X;      /* X  = Draw / Sheathe Weapon */
        g->ctrl_bind[ACT_POV]         = PAPP_BTN_R3;     /* R3 = 1st / 3rd Person POV */
        g->ctrl_bind[ACT_TORCH]       = PAPP_BTN_L2;     /* LT = Off-Hand Torch Light */
        g->ctrl_bind[ACT_ANTIDOTE]    = PAPP_BTN_R1;     /* RB = Antidote / Class Power */
        g->ctrl_bind[ACT_CHAT]        = PAPP_BTN_SELECT; /* VIEW = Dedicated Party Chat */
        g->ctrl_bind[ACT_VOICE_AUDIO] = PAPP_BTN_UP;     /* D-UP = Toggle Voice / Audio Mute */
        g->ctrl_bind[ACT_QUICK_HEAL]  = PAPP_BTN_LEFT;   /* D-LT = Quick Potion / Berry */
        g->ctrl_bind[ACT_MENU]        = PAPP_BTN_START;  /* START = Game Menu (All Menus!) */
    }
}

const char *sp_ctrl_btn_name(uint32_t bit) {
    if (bit & PAPP_BTN_A)      return "A";
    if (bit & PAPP_BTN_B)      return "B";
    if (bit & PAPP_BTN_X)      return "X";
    if (bit & PAPP_BTN_Y)      return "Y";
    if (bit & PAPP_BTN_L1)     return "LB";
    if (bit & PAPP_BTN_R1)     return "RB";
    if (bit & PAPP_BTN_L2)     return "LT";
    if (bit & PAPP_BTN_R2)     return "RT";
    if (bit & PAPP_BTN_L3)     return "L3";
    if (bit & PAPP_BTN_R3)     return "R3";
    if (bit & PAPP_BTN_SELECT) return "VIEW";
    if (bit & PAPP_BTN_START)  return "MENU";
    if (bit & PAPP_BTN_UP)     return "D-UP";
    if (bit & PAPP_BTN_DOWN)   return "D-DN";
    if (bit & PAPP_BTN_LEFT)   return "D-LT";
    if (bit & PAPP_BTN_RIGHT)  return "D-RT";
    return "---";
}

/* ── Shadow/Light Visibility + Enemy FOV Cone & Distance Detection ─────── */
static bool can_enemy_detect_player(const sp_game_t *g, const sp_enemy_t *e, float base_aggro, float d, float dx, float dz) {
    if (d <= 0.01f) return true;
    /* Already wounded / alerted enemy fights back within full aggro! */
    if (e->hp < e->max_hp) return (d < base_aggro * 1.15f);
    /* Close hearing / bump radius even from behind! */
    float hear_r = g->sneaking ? 1.85f : 3.8f;
    if (d < hear_r) return true;
    /* Forward FOV cone check (~115 deg sneaking, ~150 deg upright) */
    float erad = e->yaw * (3.1415926f / 180.0f);
    float efx = cosf(erad), efz = sinf(erad);
    float dot = (dx * efx + dz * efz) / d;
    float min_dot = g->sneaking ? 0.42f : 0.22f;
    if (dot < min_dot) return false;
    /* Light/Shadow exposure scales enemy sight range! */
    float vis_f = (float)g->stealth_vis / 100.0f;
    float sight = base_aggro * (0.28f + 0.76f * vis_f);
    if (!g->sneaking && g->stealth_vis >= 65) sight = base_aggro;
    return (d < sight);
}

static void update_stealth(sp_game_t *g) {
    int vis = 68;
    if (g->is_underground || (g->zone == ZONE_MISSION && g->mission_style == MSTYLE_CAVE)) {
        vis = 18;
    } else if (g->zone == ZONE_MISSION && g->mission_style == MSTYLE_CASTLE) {
        vis = 28;
    } else if (g->zone == ZONE_INN) {
        vis = 26;
    } else {
        float sun = sinf((g->time_of_day - 6.0f) * (3.1415926f / 12.0f));
        if (sun > 0.15f) vis = 76;
        else if (sun > -0.18f) vis = 46;
        else vis = 22;
    }
    if (g->torch_lit) vis += 52;
    if (g->is_moving) vis += 8;

    /* Nearby fire, lanterns, torches, candles illuminate you! (O(1) spatial grid!) */
    int light_add = 0;
    {
        sp_pgrid_it_t it_st;
        sp_pgrid_begin(g, g->px, g->pz, 14.0f, &it_st);
        int i;
        while ((i = sp_pgrid_next(&it_st)) >= 0) {
            const sp_prop_t *p = &g->props[i];
            float lrad = 0.0f;
            int lpow = 0;
            if (p->kind == PROP_CAMPFIRE || p->kind == PROP_FIREPLACE) { lrad = 13.0f; lpow = 42; }
            else if (p->kind == PROP_TORCH || p->kind == PROP_LANTERN || p->kind == PROP_CRYSTAL_LAMP) { lrad = 11.0f; lpow = 34; }
            else if (p->kind == PROP_CANDLE || p->kind == PROP_CRYSTAL) { lrad = 7.5f; lpow = 22; }
            else continue;
            float dx = g->px - p->x, dz = g->pz - p->z;
            float d2 = dx * dx + dz * dz;
            if (d2 < lrad * lrad) {
                float f = 1.0f - sqrtf(d2) / lrad;
                int add = (int)((float)lpow * f);
                if (add > light_add) light_add = add;
            }
        }
    }
    vis += light_add;
    if (g->sneaking) vis = (vis * 52) / 100;
    if (vis < 5) vis = 5;
    if (vis > 100) vis = 100;
    g->stealth_vis = vis;

    uint8_t st = 0; /* 0 = HIDDEN, 1 = CAUTION, 2 = DETECTED */
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        const sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        float dx = g->px - e->x, dz = g->pz - e->z;
        float d2 = dx * dx + dz * dz;
        if (d2 > 80.0f * 80.0f) continue; /* Freeze far-away continent enemies (>80m) -> zero CPU waste! */
        float d = sqrtf(d2);
        float aggro = (e->kind >= EN_SPIDER && e->kind <= EN_SPIDER_BOSS) ? 14.0f :
                      (e->kind >= EN_MERMAN && e->kind <= EN_MERFOLK_BOSS) ? 16.0f :
                      (e->is_wild ? 12.0f : 20.0f);
        if (can_enemy_detect_player(g, e, aggro, d, dx, dz)) {
            st = 2;
            break;
        }
        if (d < aggro * 0.95f && st < 1) {
            st = 1;
        }
    }
    g->stealth_state = st;
}

/* ── Enemy AI, 3D Arrows, Spider Venom Spit/Poison Bite & Bone-Quake ───── */
static void damage_player(sp_game_t *g, int raw_dmg) {
    if (g->invuln_t > 0.0f) return;
    int red = g->armor_tier * 3 + g->armor_plus * 2 + (g->has_starter_armor ? 1 : 0);
    int dmg = raw_dmg - red;
    if (dmg < 2) dmg = 2;
    g->hp -= dmg;
    g->invuln_t = 0.65f;
    char txt[16]; snprintf(txt, sizeof(txt), "-%d", dmg);
    sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, txt, sp_rgb565(255, 86, 86));

    if (g->hp <= 0) {
        /* Dark Souls Death: drop all carried gold, loot, equipment pieces & upgraded gear at exact death spot! */
        bool has_loot = false;
        for (int k = 0; k < LOOT_COUNT; k++) if (g->loot[k] > 0) { has_loot = true; break; }
        bool has_items = has_loot || g->gold > 0 || g->coffee > 0 || g->potions > 0 || g->torches > 0 ||
                         g->equip_weap_pieces > 0 || g->equip_armor_pieces > 0 ||
                         g->weapon_tier > 0 || g->armor_tier > 0 || g->weapon_plus > 0 || g->armor_plus > 0;
        if (has_items || !g->death_pack.active) {
            sp_drop_t *dp = &g->death_pack;
            memset(dp, 0, sizeof(*dp));
            dp->active = true;
            dp->is_death_pack = true;
            dp->x = g->px; dp->y = g->py; dp->z = g->pz;
            dp->gold = g->gold;
            dp->coffee = g->coffee;
            dp->potions = g->potions;
            dp->torches = g->torches;
            memcpy(dp->loot, g->loot, sizeof(dp->loot));
            dp->equip_weap_pieces  = g->equip_weap_pieces;
            dp->equip_armor_pieces = g->equip_armor_pieces;
            dp->weapon_tier = g->weapon_tier;
            dp->armor_tier  = g->armor_tier;
            dp->weapon_plus = g->weapon_plus;
            dp->armor_plus  = g->armor_plus;
            dp->zone = (uint8_t)g->zone;
            if (g->is_custom_map) snprintf(dp->map_file, sizeof(dp->map_file), "%s", g->custom_map_file);
        }
        /* Strip carried gear & items — grab free 0G starter gear at Forge or run back to retrieve Death Pack! */
        g->gold = 0; g->coffee = 0; g->potions = 0; g->torches = 0;
        g->torch_lit = false; g->torch_fuel_t = 0.0f;
        memset(g->loot, 0, sizeof(g->loot));
        g->equip_weap_pieces = 0; g->equip_armor_pieces = 0;
        g->weapon_tier = 0; g->armor_tier = 0;
        g->weapon_plus = 0; g->armor_plus = 0;
        g->has_starter_weap = false; g->has_starter_armor = false;
        g->weapon_armed = false;
        g->max_hp = 100 + (g->level > 1 ? (g->level - 1) * 15 : 0);
        g->hp = g->max_hp;
        g->poison_t = 0.0f;
        sp_cmap_load_home(g, 112.0f, 67.5f, false);
        sp_world_save_game(g);
        sp_world_toast(g, "YOU FELL! Gear dropped at death site! Grab 0G starter gear at Forge or retrieve it!");
    }
}

static void update_enemies_and_projs(sp_game_t *g, float dt) {
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        if (e->hit_flash > 0.0f) e->hit_flash -= dt;
        if (e->atk_cd > 0.0f) e->atk_cd -= dt;
        /* On LAN Client, Host drives authoritative enemy movement & destruction (saves handheld CPU!) */
        if (g->lan_role == LAN_CLIENT) continue;

        float dx = g->px - e->x, dz = g->pz - e->z;
        float d2 = dx * dx + dz * dz;
        if (d2 > 80.0f * 80.0f) continue; /* Freeze far-away continent enemies (>80m) -> zero CPU waste! */
        float d = sqrtf(d2);

        /* Disguised Mimic Chest springs open when player approaches! */
        if (e->kind == EN_MIMIC && e->state == 4) {
            if (d < 5.5f) {
                e->state = 0;
                sp_world_add_float(g, e->x, e->y + 2.0f, e->z, "MIMIC!!", sp_rgb565(255, 112, 86));
            }
            continue;
        }

        /* Dread Lancer Boss: Horizontal Joust-Pike Rushing Crush Charge! */
        if (e->kind == EN_DREAD_LANCER) {
            if (e->state == 1) { /* Telegraph lowering pike */
                e->state_t -= dt;
                e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                if (e->state_t <= 0.0f) {
                    float inv = d > 0.01f ? 1.0f / d : 1.0f;
                    e->charge_vx = dx * inv * 13.5f;
                    e->charge_vz = dz * inv * 13.5f;
                    e->state = 2; e->state_t = 0.85f;
                }
                continue;
            } else if (e->state == 2) { /* High-speed charge */
                e->state_t -= dt;
                float nx = e->x + e->charge_vx * dt;
                float nz = e->z + e->charge_vz * dt;
                if (!sp_world_is_walkable(g, nx, nz, 0.8f)) {
                    /* Wall crash stagger! */
                    e->state = 3; e->state_t = 2.0f;
                    sp_world_add_float(g, e->x, e->y + 2.8f, e->z, "STAGGERED!", sp_rgb565(255, 224, 96));
                } else {
                    e->x = nx; e->z = nz;
                    e->y = sp_world_height_at(g, e->x, e->z);
                    if (d < 2.4f) damage_player(g, e->atk + 8);
                    if (e->state_t <= 0.0f) { e->state = 0; e->atk_cd = 1.6f; }
                }
                continue;
            } else if (e->state == 3) { /* Staggered recovery */
                e->state_t -= dt;
                if (e->state_t <= 0.0f) e->state = 0;
                continue;
            } else if (d < 16.0f && d > 5.0f && e->atk_cd <= 0.0f && can_enemy_detect_player(g, e, 16.0f, d, dx, dz)) {
                e->state = 1; e->state_t = 0.70f;
                sp_world_add_float(g, e->x, e->y + 2.9f, e->z, "PIKE CHARGE!", sp_rgb565(255, 134, 72));
                continue;
            }
        }

        /* Lab Spiders, Giant Brood Spider (MB) & Spider Queen Boss!
         * Regular: Ranged Venom Spit + Arm Swipe (spit can poison!)
         * Mini-Boss: Ranged Venom Spit + Heavy Arm Swipe
         * Boss: Ranged Venom Spit + Heavy Arm Swipe + POISON BITE! */
        if (e->kind >= EN_SPIDER && e->kind <= EN_SPIDER_BOSS) {
            float aggro = (e->kind == EN_SPIDER_BOSS) ? 18.0f : (e->kind == EN_SPIDER_MB ? 15.0f : 12.5f);
            float melee_r = (e->kind == EN_SPIDER_BOSS) ? 2.9f : (e->kind == EN_SPIDER_MB ? 2.5f : 2.15f);
            float spit_max = (e->kind == EN_SPIDER_BOSS) ? 16.5f : (e->kind == EN_SPIDER_MB ? 14.5f : 12.5f);
            if (can_enemy_detect_player(g, e, aggro, d, dx, dz) && d > 0.01f) {
                e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                if (d < melee_r && e->atk_cd <= 0.0f) {
                    if (e->kind == EN_SPIDER_BOSS && ((++e->state) & 1)) {
                        damage_player(g, e->atk + 6);
                        apply_poison(g, 18.0f);
                        sp_world_add_float(g, e->x, e->y + 2.8f, e->z, "POISON BITE!", sp_rgb565(168, 255, 86));
                        e->atk_cd = 1.45f;
                    } else {
                        damage_player(g, e->atk);
                        sp_world_add_float(g, e->x, e->y + 2.0f, e->z,
                                           e->kind == EN_SPIDER ? "ARM SWIPE!" : "GIANT SWIPE!", sp_rgb565(255, 198, 92));
                        e->atk_cd = (e->kind == EN_SPIDER) ? 1.25f : 1.15f;
                    }
                } else if (d >= 4.2f && d < spit_max && e->atk_cd <= 0.0f) {
                    float spd = (e->kind == EN_SPIDER_BOSS) ? 13.0f : 11.2f;
                    add_proj(g, 4, false, e->x, e->y + 0.9f, e->z, (dx / d) * spd, (dz / d) * spd, 2.0f, 0.72f, e->atk - 1);
                    e->atk_cd = (e->kind == EN_SPIDER_BOSS) ? 1.50f : (e->kind == EN_SPIDER_MB ? 1.75f : 2.10f);
                } else if (d > melee_r) {
                    float step = e->speed * dt;
                    float nx = e->x + (dx / d) * step;
                    float nz = e->z + (dz / d) * step;
                    if (dist2d(nx, nz, g->px, g->pz) >= 1.75f) {
                        bool ok_zone = !e->is_wild || (e->home_x < 60.0f ? nx < 53.0f : dist2d(nx, nz, e->home_x, e->home_z) < 15.0f);
                        if (ok_zone && sp_world_is_walkable(g, nx, nz, 0.65f)) {
                            e->x = nx; e->z = nz;
                            e->y = sp_world_height_at(g, e->x, e->z);
                        }
                    }
                }
            } else if (e->is_wild) {
                float ang = g->sim_time * 0.48f + (float)i * 1.9f;
                float tx = e->home_x + cosf(ang) * 3.5f;
                float tz = e->home_z + sinf(ang * 0.85f) * 3.5f;
                float mx = tx - e->x, mz = tz - e->z;
                float md = sqrtf(mx * mx + mz * mz);
                if (md > 0.3f) {
                    float nx = e->x + (mx / md) * 1.2f * dt;
                    float nz = e->z + (mz / md) * 1.2f * dt;
                    if (sp_world_is_walkable(g, nx, nz, 0.65f)) {
                        e->x = nx; e->z = nz;
                        e->y = sp_world_height_at(g, e->x, e->z);
                        e->yaw = atan2f(mz, mx) * (180.0f / 3.1415926f);
                    }
                }
            }
            continue;
        }

        /* BIG BAD: Malakor, The Hollow Sovereign — Multi-Phase Void Bolts + Dark Shockwave + Shadow Cleave! */
        if (e->kind == EN_BIG_BAD) {
            if (can_enemy_detect_player(g, e, 28.0f, d, dx, dz) && d > 0.01f) {
                e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                if (d < 3.4f && e->atk_cd <= 0.0f) {
                    damage_player(g, e->atk);
                    sp_world_add_float(g, e->x, e->y + 3.4f, e->z, "VOID CLEAVE!", sp_rgb565(224, 96, 255));
                    e->atk_cd = 1.35f;
                } else if (d < 7.5f && e->atk_cd <= 0.0f) {
                    add_proj(g, 3, false, e->x, e->y + 0.15f, e->z, 0.0f, 0.0f, 0.78f, 1.2f, e->atk);
                    sp_world_add_float(g, e->x, e->y + 3.6f, e->z, "HOLLOW NOVA!", sp_rgb565(224, 96, 255));
                    e->atk_cd = 2.4f;
                } else if (d < 22.0f && e->atk_cd <= 0.0f) {
                    /* Triple fan of Void Bolts! */
                    float base_a = atan2f(dz, dx);
                    for (int bi = -1; bi <= 1; bi++) {
                        float a = base_a + (float)bi * 0.22f;
                        add_proj(g, 1, false, e->x, e->y + 2.2f, e->z, cosf(a) * 11.5f, sinf(a) * 11.5f, 2.4f, 0.85f, e->atk - 4);
                    }
                    sp_world_add_float(g, e->x, e->y + 3.6f, e->z, "VOID BARRAGE!", sp_rgb565(208, 108, 255));
                    e->atk_cd = 1.85f;
                } else if (d > 3.2f) {
                    float step = e->speed * dt;
                    float nx = e->x + (dx / d) * step, nz = e->z + (dz / d) * step;
                    if (sp_world_is_walkable(g, nx, nz, 0.7f)) { e->x = nx; e->z = nz; e->y = sp_world_height_at(g, nx, nz); }
                }
            }
            continue;
        }

        /* Merfolk / Desert Lamia AI:
         * - In Merfolk Grotto (underground): Merfolk roam freely across BOTH water & cave floor!
         * - Overland coastal: Merfolk stay in water ponds, shore & offshore rocks!
         * - Desert areas: Automatically reskinned to Desert Lamia (Snake People) slithering across dunes! */
        if (e->kind >= EN_MERMAN && e->kind <= EN_MERFOLK_BOSS) {
            bool is_lamia = sp_world_is_desert_at(g, e->x, e->z);
            float aggro = (e->kind == EN_MERFOLK_BOSS) ? 19.0f : (e->kind == EN_MERFOLK_MB ? 16.0f : 15.0f);
            bool ranged = (e->kind == EN_MERWOMAN || e->kind == EN_MERFOLK_MB || e->kind == EN_MERFOLK_BOSS);
            float melee_r = (e->kind == EN_MERFOLK_BOSS) ? 2.8f : (e->kind == EN_MERFOLK_MB ? 2.5f : 2.2f);
            float leash = g->is_underground ? 22.0f : (is_lamia ? 15.0f : 11.0f);
            if (can_enemy_detect_player(g, e, aggro, d, dx, dz) && d > 0.01f) {
                e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                if (e->kind == EN_MERFOLK_BOSS && d < 6.4f && e->atk_cd <= 0.0f) {
                    add_proj(g, 3, false, e->x, e->y + 0.1f, e->z, 0.0f, 0.0f, 0.70f, 1.0f, e->atk);
                    sp_world_add_float(g, e->x, e->y + 2.8f, e->z,
                                       is_lamia ? "SERPENT SURGE!" : "TIDAL SURGE!",
                                       is_lamia ? sp_rgb565(255, 206, 92) : sp_rgb565(96, 232, 255));
                    e->atk_cd = 2.5f;
                } else if (d < melee_r && e->atk_cd <= 0.0f) {
                    damage_player(g, e->atk);
                    if (is_lamia) apply_poison(g, 8.0f);
                    sp_world_add_float(g, e->x, e->y + 2.1f, e->z,
                                       is_lamia ? (e->kind == EN_MERWOMAN ? "COBRA STRIKE!" : "SCIMITAR SLASH!")
                                                : (e->kind == EN_MERWOMAN ? "CORAL STRIKE!" : "TRIDENT LUNGE!"),
                                       is_lamia ? sp_rgb565(255, 208, 92) : sp_rgb565(96, 232, 255));
                    e->atk_cd = 1.25f;
                } else if (ranged && d < 16.0f && d > 3.2f && e->atk_cd <= 0.0f) {
                    uint8_t pk = is_lamia ? ((e->kind == EN_MERWOMAN) ? 0 : 4)
                                          : ((e->kind == EN_MERWOMAN || e->kind == EN_MERFOLK_BOSS) ? 0 : 1);
                    float spd = (pk == 0) ? 13.0f : 10.5f;
                    add_proj(g, pk, false, e->x, e->y + 1.3f, e->z, (dx / d) * spd, (dz / d) * spd, 2.2f, 0.7f, e->atk);
                    e->atk_cd = (e->kind == EN_MERFOLK_BOSS) ? 1.45f : (e->kind == EN_MERWOMAN ? 1.70f : 1.90f);
                } else if ((!ranged && d > melee_r) || (ranged && d > 7.0f)) {
                    float step = e->speed * dt;
                    float nx = e->x + (dx / d) * step;
                    float nz = e->z + (dz / d) * step;
                    if (dist2d(nx, nz, g->px, g->pz) >= 1.85f &&
                        dist2d(nx, nz, e->home_x, e->home_z) < leash &&
                        sp_world_is_merfolk_tile(g, nx, nz)) {
                        e->x = nx; e->z = nz;
                        float gh = sp_world_height_at(g, nx, nz);
                        e->y = (gh < -0.10f) ? -0.10f : gh;
                    }
                }
            } else {
                float ang = g->sim_time * 0.60f + (float)i * 1.7f;
                float tx2 = e->home_x + cosf(ang) * 2.2f;
                float tz2 = e->home_z + sinf(ang) * 2.2f;
                float mx = tx2 - e->x, mz = tz2 - e->z;
                float md = sqrtf(mx * mx + mz * mz);
                if (md > 0.2f) {
                    float nx = e->x + (mx / md) * 1.2f * dt;
                    float nz = e->z + (mz / md) * 1.2f * dt;
                    if (sp_world_is_merfolk_tile(g, nx, nz)) {
                        e->x = nx; e->z = nz;
                        float gh = sp_world_height_at(g, nx, nz);
                        e->y = (gh < -0.10f) ? -0.10f : gh;
                        e->yaw = atan2f(mz, mx) * (180.0f / 3.1415926f);
                    }
                }
            }
            continue;
        }

        /* Vampire Lord (Count Vaelor — provoked): fast lunge + dark crimson bolt + life drain! */
        if (e->kind == EN_VAMPIRE) {
            if (can_enemy_detect_player(g, e, 24.0f, d, dx, dz) && d > 0.01f) {
                e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                if (d < 2.6f && e->atk_cd <= 0.0f) {
                    damage_player(g, e->atk);
                    e->hp += 8; if (e->hp > e->max_hp) e->hp = e->max_hp;
                    sp_world_add_float(g, e->x, e->y + 2.5f, e->z, "BLOOD DRAIN!", sp_rgb565(255, 76, 112));
                    e->atk_cd = 1.15f;
                } else if (d >= 5.0f && d < 17.0f && e->atk_cd <= 0.0f) {
                    add_proj(g, 1, false, e->x, e->y + 1.4f, e->z, (dx / d) * 12.0f, (dz / d) * 12.0f, 2.2f, 0.75f, e->atk - 3);
                    sp_world_add_float(g, e->x, e->y + 2.5f, e->z, "NIGHT BOLT!", sp_rgb565(214, 96, 255));
                    e->atk_cd = 1.85f;
                } else if (d > 2.1f) {
                    float step = e->speed * dt;
                    float nx = e->x + (dx / d) * step;
                    float nz = e->z + (dz / d) * step;
                    if (dist2d(nx, nz, g->px, g->pz) >= 1.85f && sp_world_is_walkable(g, nx, nz, 0.6f)) {
                        e->x = nx; e->z = nz;
                        e->y = sp_world_height_at(g, e->x, e->z);
                    }
                }
            }
            continue;
        }

        /* Standard Chase / Ranged / Bone-Quake Behavior (FOV + Shadow-Aware!) */
        float aggro = e->is_wild ? 12.0f : 22.0f;
        if (can_enemy_detect_player(g, e, aggro, d, dx, dz) && d > 0.01f) {
            e->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
            bool ranged = (e->kind == EN_SKEL_ARCHER || e->kind == EN_SKEL_MAGE || e->kind == EN_DK_XBOW);

            if (ranged && d < 15.0f && e->atk_cd <= 0.0f) {
                float spd = (e->kind == EN_SKEL_MAGE) ? 9.0f : 12.5f;
                uint8_t pk = (e->kind == EN_SKEL_MAGE) ? 1 : 0; /* 0 = 3D Arrow, 1 = Magic Bolt */
                add_proj(g, pk, false, e->x, e->y + 1.2f, e->z, (dx / d) * spd, (dz / d) * spd, 2.2f, 0.7f, e->atk);
                e->atk_cd = (e->kind == EN_DK_XBOW) ? 1.55f : 1.85f;
            } else if (e->kind == EN_SKEL_BIG && d < 5.5f && e->atk_cd <= 0.0f) {
                /* Big Skeleton Bone-Quake 360 Shockwave! */
                add_proj(g, 3, false, e->x, e->y + 0.1f, e->z, 0.0f, 0.0f, 0.65f, 1.0f, e->atk);
                sp_world_add_float(g, e->x, e->y + 2.6f, e->z, "BONE QUAKE!", sp_rgb565(255, 198, 72));
                e->atk_cd = 2.4f;
            } else if (!ranged && d < 2.25f && e->atk_cd <= 0.0f) {
                damage_player(g, e->atk);
                e->atk_cd = 1.15f;
            } else if ((!ranged && d > 1.90f) || (ranged && d > 7.5f)) {
                float step = e->speed * dt;
                float nx = e->x + (dx / d) * step;
                float nz = e->z + (dz / d) * step;
                /* Keep Sprawl wild monsters west of fence, and stop cleanly at sword-fighting distance (never clip into camera!) */
                bool ok_wild = !e->is_wild || (e->home_x < 60.0f ? nx < (g->is_custom_map ? 53.0f : 81.0f) : dist2d(nx, nz, e->home_x, e->home_z) < 14.0f);
                if (ok_wild && dist2d(nx, nz, g->px, g->pz) >= 1.80f) {
                    if (sp_world_is_walkable(g, nx, nz, 0.6f)) {
                        e->x = nx; e->z = nz;
                        e->y = sp_world_height_at(g, e->x, e->z);
                    }
                }
            }
        } else if (e->is_wild) {
            /* Gentle wild wander around home spot */
            float ang = g->sim_time * 0.45f + (float)i * 2.1f;
            float tx = e->home_x + cosf(ang) * 4.0f;
            float tz = e->home_z + sinf(ang * 0.8f) * 4.0f;
            float mx = tx - e->x, mz = tz - e->z;
            float md = sqrtf(mx * mx + mz * mz);
            if (md > 0.3f) {
                float nx = e->x + (mx / md) * 1.3f * dt;
                float nz = e->z + (mz / md) * 1.3f * dt;
                bool ok_wild = (e->home_x < 60.0f ? nx < (g->is_custom_map ? 53.0f : 81.0f) : dist2d(nx, nz, e->home_x, e->home_z) < 8.0f);
                if (ok_wild && sp_world_is_walkable(g, nx, nz, 0.6f)) {
                    e->x = nx; e->z = nz;
                    e->y = sp_world_height_at(g, e->x, e->z);
                    e->yaw = atan2f(mz, mx) * (180.0f / 3.1415926f);
                }
            }
        }
    }

    /* Update Projectiles */
    for (int i = 0; i < SP_MAX_PROJ; i++) {
        sp_proj_t *p = &g->projs[i];
        if (!p->active) continue;
        p->life -= dt;
        if (p->life <= 0.0f) { p->active = false; continue; }
        if (p->kind == 5) {
            /* Short-lived visual melee slash / impact wave sprite */
            p->x += p->vx * dt;
            p->z += p->vz * dt;
            continue;
        }
        if (p->kind == 3) {
            /* Expanding 360 Bone-Quake ring */
            p->radius += dt * 7.5f;
            float d = dist2d(p->x, p->z, g->px, g->pz);
            if (fabsf(d - p->radius) < 1.1f) damage_player(g, p->dmg);
        } else {
            p->x += p->vx * dt;
            p->y += p->vy * dt;
            p->z += p->vz * dt;
            if (p->from_player) {
                /* Player arrows & spells slice through cuttable spider webs! */
                bool cut_web = false;
                for (int k = 0; k < g->nprops; k++) {
                    sp_prop_t *pr = &g->props[k];
                    if (pr->kind == PROP_SPIDER_WEB && dist2d(p->x, p->z, pr->x, pr->z) < 3.4f) {
                        sp_world_add_float(g, pr->x, pr->y + 1.8f, pr->z, "WEB CUT!", sp_rgb565(235, 246, 255));
                        g->props[k] = g->props[--g->nprops];
                        p->active = false;
                        cut_web = true;
                        break;
                    }
                }
                if (cut_web) continue;
            }
            /* True 3D Terrain, Wall & Building Collision (so shots fly cleanly over cliffs, stairs & water!) */
            {
                float max_wx = (float)g->map_w * SP_TILE_SIZE - 1.0f;
                float max_wz = (float)g->map_h * SP_TILE_SIZE - 1.0f;
                if (p->x < 1.0f || p->z < 1.0f || p->x > max_wx || p->z > max_wz) { p->active = false; continue; }
                int tx = (int)(p->x / SP_TILE_SIZE), tz = (int)(p->z / SP_TILE_SIZE);
                if (tx >= 0 && tx < g->map_w && tz >= 0 && tz < g->map_h) {
                    if (g->tiles[tz * g->map_w + tx] >= TILE_WALL_STONE) { p->active = false; continue; }
                }
                float ground_y = sp_world_height_at(g, p->x, p->z);
                if (p->y <= ground_y + 0.06f) { p->active = false; continue; }
                bool hit_solid = false;
                sp_pgrid_it_t pit;
                sp_pgrid_begin(g, p->x, p->z, 5.0f, &pit);
                int pi;
                while ((pi = sp_pgrid_next(&pit)) >= 0) {
                    const sp_prop_t *pr = &g->props[pi];
                    if (!pr->solid || pr->radius < 0.35f || pr->kind == PROP_BRIDGE || pr->kind == PROP_DUMMY) continue;
                    float r = pr->radius * 0.80f;
                    float dx = p->x - pr->x, dz = p->z - pr->z;
                    if (dx * dx + dz * dz < r * r && p->y >= pr->y - 0.5f && p->y <= pr->y + 5.8f) {
                        hit_solid = true; break;
                    }
                }
                if (hit_solid) { p->active = false; continue; }
            }
            if (p->from_player) {
                /* Hit Practice Dummies with ranged spells/arrows! */
                int dcnt = 0;
                for (int k = 0; k < g->nprops; k++) {
                    sp_prop_t *pr = &g->props[k];
                    if (pr->kind == PROP_DUMMY) {
                        if (dist2d(p->x, p->z, pr->x, pr->z) < 1.35f && p->y >= pr->y - 0.3f && p->y <= pr->y + 2.4f) {
                            pr->hit_flash = 8;
                            char txt[24]; snprintf(txt, sizeof(txt), "-%d!", p->dmg);
                            sp_world_add_float(g, pr->x, pr->y + 2.1f, pr->z, txt, sp_rgb565(112, 234, 255));
                            sp_net_send_hit(g, 128 + dcnt, p->dmg);
                            p->active = false; break;
                        }
                        dcnt++;
                    }
                }
                if (!p->active) continue;
                /* Provoke Vampire / Zombie NPCs if struck by player's ranged spells or arrows! */
                sp_npc_provoke_at(g, p->x, p->z, 1.55f);
                /* Hit Enemies in true 3D (checks both XZ radius AND vertical height overlap!) */
                for (int k = 0; k < SP_MAX_ENEMIES; k++) {
                    sp_enemy_t *en = &g->enemies[k];
                    if (!en->active) continue;
                    float rad = en->is_boss ? 1.85f : 1.35f;
                    float eh  = en->is_boss ? 3.60f : 2.35f;
                    if (dist2d(p->x, p->z, en->x, en->z) < rad &&
                        p->y >= en->y - 0.35f && p->y <= en->y + eh) {
                        hit_enemy(g, en, p->dmg);
                        p->active = false;
                        break;
                    }
                }
            } else if (dist2d(p->x, p->z, g->px, g->pz) < 1.05f &&
                       p->y >= g->py - 0.25f && p->y <= g->py + 2.15f) {
                damage_player(g, p->dmg);
                if (p->kind == 4) apply_poison(g, 10.0f); /* Spider Venom Spit inflicts Poison! */
                p->active = false;
            }
        }
    }
}

/* ── Smooth Angular Facing Interpolation (Zero jarring 180-deg snaps!) ─── */
static float lerp_angle_deg(float cur, float target, float max_step) {
    float diff = target - cur;
    while (diff > 180.0f)  diff -= 360.0f;
    while (diff < -180.0f) diff += 360.0f;
    if (diff > max_step)  diff = max_step;
    if (diff < -max_step) diff = -max_step;
    float out = cur + diff;
    while (out < 0.0f)    out += 360.0f;
    while (out >= 360.0f) out -= 360.0f;
    return out;
}

/* ── 3D Scene Rendering (Proper T * R_yaw * R_local * S Matrix Composition!) ── */
static void draw_mesh_rot(e3d_t *e, const e3d_mesh *m, float x, float y, float z,
                          float yaw_deg, float local_rx, float local_ry, float local_rz,
                          float sx, float sy, float sz, int32_t color_override, uint32_t flags) {
    if (!m) return;
    e3d_object o;
    e3d_object_init(&o, m);
    e3d_mat mt, mr, ml, ms;
    e3d_move(&mt, x, y, z);
    o.m = mt;
    if (yaw_deg != 0.0f) {
        e3d_rotate(&mr, 0.0f, yaw_deg, 0.0f);
        e3d_mul(&o.m, &mr);
    }
    if (local_rx != 0.0f || local_ry != 0.0f || local_rz != 0.0f) {
        e3d_rotate(&ml, local_rx, local_ry, local_rz);
        e3d_mul(&o.m, &ml);
    }
    if (sx != 1.0f || sy != 1.0f || sz != 1.0f) {
        e3d_scale(&ms, sx, sy, sz);
        e3d_mul(&o.m, &ms);
    }
    o.flags = flags;
    o.color = color_override;
    e3d_draw(e, &o);
}

static void draw_mesh_at(e3d_t *e, const e3d_mesh *m, float x, float y, float z,
                         float yaw_deg, float sx, float sy, float sz, int32_t color_override, uint32_t flags) {
    draw_mesh_rot(e, m, x, y, z, yaw_deg, 0.0f, 0.0f, 0.0f, sx, sy, sz, color_override, flags);
}

/* 4-Phase Natural Stride Cycle (Left -> Passing Neutral -> Right -> Passing Neutral!) */
static const e3d_mesh *pick_hero_mesh(int cls, float atk_anim, uint8_t atk_combo, bool moving, float walk_phase, bool armed) {
    if (cls < 0 || cls >= CLASS_COUNT) cls = 0;
    if (atk_anim > 0.0f) {
        if (cls == CLASS_BOXER) return (atk_combo & 1) ? g_mesh.hero_swing2[cls] : g_mesh.hero_swing[cls];
        return (atk_anim > 0.24f) ? g_mesh.hero_swing[cls] : g_mesh.hero_swing2[cls];
    }
    if (moving) {
        float s = sinf(walk_phase);
        if (!armed) {
            if (s > 0.35f)  return g_mesh.hero_unarmed_wl[cls];
            if (s < -0.35f) return g_mesh.hero_unarmed_wr[cls];
            return g_mesh.hero_unarmed[cls];
        }
        if (s > 0.35f)  return g_mesh.hero_walk_l[cls];
        if (s < -0.35f) return g_mesh.hero_walk_r[cls];
        return g_mesh.hero_cls[cls];
    }
    return armed ? g_mesh.hero_cls[cls] : g_mesh.hero_unarmed[cls];
}

/* Shared Adaptive Spatial Prop Grid now lives in sprawl_world.c (sp_pgrid_*)! */

typedef struct {
    int16_t idx;
    float   cd2;
    float   pd2;
} sp_vis_item_t;

/* ── Skyrim-Style Center-Reticle Look Resolver + 3D Aim Convergence Ray ── */
static void update_reticle_target(sp_game_t *g, float camx, float camy, float camz,
                                  float f3x, float f3y, float f3z) {
    g->reticle_kind = RET_NONE;
    g->reticle_idx  = -1;
    g->reticle_verb[0] = '\0';
    g->reticle_name[0] = '\0';
    g->reticle_on_enemy = false;
    g->aim_has_hit = false;

    if (g->ui_mode != UI_NONE || g->sailing || g->train_ride_cam != 0 || g->rocket_cam_mode != 0) return;

    float cx = (float)g->fb_w * 0.5f;
    float cy = (float)g->fb_h * 0.5f;

    /* 1. True 3D Center-Reticle Aim Point (Enemy under reticle first, else terrain/air along camera ray!) */
    float best_en_px = 34.0f;
    float best_en_d  = 40.0f;
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        const sp_enemy_t *en = &g->enemies[i];
        if (!en->active) continue;
        float pd = dist2d(g->px, g->pz, en->x, en->z);
        if (pd > 38.0f) continue;
        float sx, sy, depth;
        float ey = en->y + (en->is_boss ? 1.65f : 1.05f);
        if (e3d_project_world(g->e3d, en->x, ey, en->z, &sx, &sy, &depth) && depth > 0.6f && depth < best_en_d) {
            float err = sqrtf((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy));
            float hit_px = en->is_boss ? 42.0f : 28.0f;
            if (err < hit_px && err < best_en_px) {
                best_en_px = err;
                best_en_d  = depth;
                g->reticle_on_enemy = true;
                g->aim_has_hit = true;
                g->aim_hit_x = en->x;
                g->aim_hit_y = ey;
                g->aim_hit_z = en->z;
            }
        }
    }
    if (!g->aim_has_hit) {
        /* Raymarch camera sightline to terrain or 28m ahead so spells/arrows converge dead-center! */
        float t_hit = 28.0f;
        for (float t = 2.0f; t <= 36.0f; t += 1.25f) {
            float rx = camx + f3x * t;
            float ry = camy + f3y * t;
            float rz = camz + f3z * t;
            if (rx < 1.0f || rz < 1.0f || rx >= g->map_w * SP_TILE_SIZE - 1.0f || rz >= g->map_h * SP_TILE_SIZE - 1.0f) {
                t_hit = t; break;
            }
            float gy = sp_world_height_at(g, rx, rz);
            if (ry <= gy + 0.08f) { t_hit = t; break; }
        }
        g->aim_has_hit = true;
        g->aim_hit_x = camx + f3x * t_hit;
        g->aim_hit_y = camy + f3y * t_hit;
        g->aim_hit_z = camz + f3z * t_hit;
    }

    if (g->in_tent) {
        g->reticle_kind = RET_TENT;
        snprintf(g->reticle_verb, sizeof(g->reticle_verb), "Pack Up");
        snprintf(g->reticle_name, sizeof(g->reticle_name), "Camp Tent");
        return;
    }

    /* 2. Skyrim Look-Target Candidate Scorer: pick the interactable closest to screen center within reach! */
    float max_err = (float)g->fb_w * 0.095f;
    if (max_err < 64.0f) max_err = 64.0f;
    if (max_err > 102.0f) max_err = 102.0f;
    float best_score = 1e9f;

    #define TRY_RET(rk, ridx, wx, wy, wz, max_r, verb, name_str) do { \
        float _pd = dist2d(g->px, g->pz, (wx), (wz)); \
        if (_pd <= (max_r)) { \
            float _sx, _sy, _dep; \
            if (e3d_project_world(g->e3d, (wx), (wy), (wz), &_sx, &_sy, &_dep) && _dep > 0.15f && _dep < ((max_r) + 16.0f)) { \
                float _err = sqrtf((_sx - cx) * (_sx - cx) + (_sy - cy) * (_sy - cy)); \
                if (_err <= max_err) { \
                    float _sc = _err + _pd * 2.5f; \
                    if (_sc < best_score) { \
                        best_score = _sc; \
                        g->reticle_kind = (rk); \
                        g->reticle_idx  = (ridx); \
                        snprintf(g->reticle_verb, sizeof(g->reticle_verb), "%.15s", (verb)); \
                        snprintf(g->reticle_name, sizeof(g->reticle_name), "%.39s", (name_str)); \
                    } \
                } \
            } \
        } \
    } while (0)

    /* Camp Tent */
    if (g->tent_pitched) {
        float ty = sp_world_height_at(g, g->tent_x, g->tent_z) + 1.0f;
        TRY_RET(RET_TENT, 0, g->tent_x, ty, g->tent_z, 4.0f, "Rest", "Camp Tent");
    }
    /* Boarding Steam Train */
    if (g->has_train && g->train_state == 2 && !g->player_on_train) {
        TRY_RET(RET_TRAIN, 0, g->train_x - 2.4f, 1.8f, g->train_z, 9.5f, "Board", g->train_dest_name[0] ? g->train_dest_name : "Steam Train");
    }
    /* Interior South Exit Doorway (open doorway sits at x=16, z=22..24 -> project z=23.0f ahead of player!) */
    if (g->zone == ZONE_INN && g->door_cd <= 0.0f) {
        float d_ex = dist2d(g->px, g->pz, 16.0f, 22.0f);
        if (d_ex <= 4.8f) {
            float _sx, _sy, _dep;
            bool aimed_door = (e3d_project_world(g->e3d, 16.0f, 1.45f, 23.0f, &_sx, &_sy, &_dep) && _dep > 0.2f && _dep < 12.0f &&
                               sqrtf((_sx - cx) * (_sx - cx) + (_sy - cy) * (_sy - cy)) <= max_err * 1.85f);
            bool in_doorway = (g->pz >= 20.6f && fabsf(g->px - 16.0f) < 2.6f && sinf(g->cam_yaw * (3.1415926f / 180.0f)) > 0.25f);
            if (aimed_door || in_doorway) {
                best_score = 0.0f;
                g->reticle_kind = RET_INN_EXIT;
                g->reticle_idx  = 0;
                snprintf(g->reticle_verb, sizeof(g->reticle_verb), "Exit");
                snprintf(g->reticle_name, sizeof(g->reticle_name), "Outside");
            }
        }
    }
    /* Built-in Island Mission Kiosk */
    if (g->zone == ZONE_ISLAND && !g->is_custom_map) {
        float ky = sp_world_height_at(g, 162.0f, 56.0f) + 1.4f;
        TRY_RET(RET_ISLAND_KIOSK, 0, 162.0f, ky, 56.0f, 4.8f, "Open", "Mission Kiosk");
    }
    /* Dark Souls Death Pack */
    if (same_drop_area(g, &g->death_pack)) {
        TRY_RET(RET_DEATH_PACK, 0, g->death_pack.x, g->death_pack.y + 0.7f, g->death_pack.z, 4.2f, "Retrieve", "Death Pack");
    }
    /* Ground Loot Drops */
    for (int i = 0; i < SP_MAX_DROPS; i++) {
        if (!g->drops[i].active) continue;
        TRY_RET(RET_DROP, i, g->drops[i].x, g->drops[i].y + 0.55f, g->drops[i].z, 4.0f, "Loot", "Loot Pouch");
    }
    /* Non-Hostile NPCs */
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        const sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        if (n->sched_state == 2 || n->sched_state == 5) continue;
        TRY_RET(RET_NPC, i, n->x, n->y + 1.35f, n->z, 4.6f, "Talk", n->name ? n->name : "Villager");
    }
    /* Overland Portals & Ferry Docks */
    if (g->zone == ZONE_ISLAND) {
        for (int i = 0; i < g->nportals; i++) {
            const sp_portal_t *pt = &g->portals[i];
            bool is_f = sp_ferry_is_portal(pt);
            float py_p = sp_world_height_at(g, pt->x, pt->z) + 1.5f;
            TRY_RET(RET_PORTAL, i, pt->x, py_p, pt->z, is_f ? 8.8f : 4.8f, is_f ? "Sail" : "Enter", pt->label);
        }
    }
    /* Nearby Interactable Props (Doors, Pickables, Signs, POIs, Interior Furniture) via O(1) Spatial Grid! */
    sp_pgrid_it_t it_r;
    sp_pgrid_begin(g, g->px, g->pz, 16.0f, &it_r);
    int pi;
    while ((pi = sp_pgrid_next(&it_r)) >= 0) {
        const sp_prop_t *pr = &g->props[pi];
        float py_c = pr->y + 1.15f;
        if (pr->kind == PROP_BUSH && pr->variant == 1)        { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.85f, pr->z, 3.8f, "Pick", "Wild Berries"); continue; }
        if (pr->kind == PROP_HERB && pr->variant == 1)        { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.65f, pr->z, 3.8f, "Pick", "Antidote Herb"); continue; }
        if (pr->kind == PROP_ITEM_COFFEE)                     { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.65f, pr->z, 4.0f, "Pick", "Hot Coffee"); continue; }
        if (pr->kind == PROP_ITEM_POTION)                     { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.65f, pr->z, 4.0f, "Pick", "Health Potion"); continue; }
        if (pr->kind == PROP_ITEM_TORCH)                      { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.80f, pr->z, 4.0f, "Pick", "Torch"); continue; }
        if (pr->kind == PROP_ITEM_CHEST)                      { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.70f, pr->z, 4.2f, "Open", "Treasure Chest"); continue; }
        if (pr->kind == PROP_PLAQUE)                          { const char *pttl = "Brass Plaque"; sp_plaque_text(pr->variant, &pttl); TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.2f, pr->z, 3.8f, "Read", pttl); continue; }
        if (pr->kind == PROP_TOMBSTONE)                       { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.0f, pr->z, 3.8f, "Read", "Tombstone"); continue; }
        if (pr->kind == PROP_MSG_POST)                        { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.6f, pr->z, 4.2f, "Read", "Daily Message Post"); continue; }
        if (pr->kind == PROP_BENCH)                           { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.75f, pr->z, 3.2f, "Sit", "Wooden Bench"); continue; }
        if (pr->kind == PROP_ONSEN_POOL)                      { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.6f, pr->z, 5.5f, "Soak", "Hot Spring (15G)"); continue; }
        if (pr->kind == PROP_HORSE)                           { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.5f, pr->z, 3.8f, "Pet", "Warhorse"); continue; }
        if (pr->kind == PROP_MED_WELL)                        { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.2f, pr->z, 3.8f, "Drink", "Stone Well"); continue; }
        if (pr->kind == PROP_ROCKET)                          { TRY_RET(RET_PROP, pi, pr->x, pr->y + 3.0f, pr->z, 7.5f, "Launch", "Aether Rocket"); continue; }
        if (pr->kind == PROP_AIRLOCK)                         { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.6f, pr->z, 4.8f, "Board", "Return Escape Pod"); continue; }
        if (pr->kind == PROP_CAMPFIRE)                        { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.65f, pr->z, 4.0f, "Warm", "Campfire"); continue; }
        if (pr->kind == PROP_KIOSK)                           { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.6f, pr->z, 4.6f, "Open", "Guild Kiosk"); continue; }
        if (pr->kind == PROP_STANDING_STONE)                  { TRY_RET(RET_PROP, pi, pr->x, pr->y + 2.0f, pr->z, 5.2f, "Activate", "Standing Stone"); continue; }
        if (pr->kind == PROP_AMBUSH_CART)                     { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.1f, pr->z, 5.0f, "Search", "Ambush Caravan"); continue; }
        if (pr->kind == PROP_LEAF_PUZZLE)                     { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.4f, pr->z, 5.0f, "Solve", "Golden-Leaf Rune"); continue; }
        if (pr->kind == PROP_HACK_NODE)                       { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.5f, pr->z, 5.0f, "Hack", "Steam-Data Relay"); continue; }
        if (pr->kind == PROP_GIANT_CARROT)                    { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.5f, pr->z, 5.0f, "Pick", "Giant Carrot"); continue; }
        if (pr->kind == PROP_LAMIA_NEST)                      { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.1f, pr->z, 5.0f, "Inspect", "Lamia Nest"); continue; }
        if (pr->kind == PROP_WASP_HIVE)                       { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.6f, pr->z, 5.0f, "Inspect", "Giant Wasp Hive"); continue; }
        if (g->zone == ZONE_MISSION && pr->kind == PROP_PORTAL) { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.6f, pr->z, 4.2f, "Enter", "Return Portal"); continue; }
        if (g->zone == ZONE_INN) {
            if (pr->kind == PROP_GUILD_DESK)  { TRY_RET(RET_PROP, pi, pr->x, py_c, pr->z, 4.8f, "Open", "Guild Desk"); continue; }
            if (pr->kind == PROP_QUEST_BOARD) { TRY_RET(RET_PROP, pi, pr->x, py_c + 0.4f, pr->z, 4.6f, "Read", "Quest Board"); continue; }
            if (pr->kind == PROP_ANVIL)       { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.9f, pr->z, 4.2f, "Forge", "Smithing Anvil"); continue; }
            if (pr->kind == PROP_BARREL_WEAP) { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.9f, pr->z, 3.8f, "Take", "Weapon Barrel"); continue; }
            if (pr->kind == PROP_BARREL_ARMOR){ TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.9f, pr->z, 3.8f, "Take", "Armor Barrel"); continue; }
            if (pr->kind == PROP_BED || pr->kind == PROP_DOUBLE_BED) { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.7f, pr->z, 3.8f, "Rest", "Inn Bed"); continue; }
            if (pr->kind == PROP_FIREPLACE)   { TRY_RET(RET_PROP, pi, pr->x, pr->y + 1.1f, pr->z, 4.0f, "Warm", "Fireplace"); continue; }
            if (pr->kind == PROP_CHAIR)       { TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.7f, pr->z, 2.8f, "Sit", "Wooden Chair"); continue; }
            if (pr->kind == PROP_DINING_TABLE || pr->kind == PROP_COFFEE_TABLE || pr->kind == PROP_SHELF) {
                const char *tv = (pr->kind == PROP_SHELF) ? "Read" :
                                 (g->interior_kind == PROP_GEN_SHOP ? "Shop" :
                                 (g->interior_kind == PROP_COFFEE_SHOP ? "Order" : "Use"));
                const char *tn = (pr->kind == PROP_SHELF) ? "Bookshelf" :
                                 (g->interior_kind == PROP_GEN_SHOP ? "Shop Counter" :
                                 (g->interior_kind == PROP_COFFEE_SHOP ? "Coffee Counter" : "Table"));
                TRY_RET(RET_PROP, pi, pr->x, pr->y + 0.95f, pr->z, 3.8f, tv, tn);
                continue;
            }
        }
        /* Building Front Doors: project the ACTUAL DOOR ON THE FRONT WALL (not the doorstep under your feet!) */
        if (g->zone == ZONE_ISLAND && g->door_cd <= 0.0f) {
            float dx_step = 0.0f, dz_step = 0.0f, dx_wall = 0.0f, dz_wall = 0.0f;
            if (sp_world_building_door_pos(pr, &dx_step, &dz_step) &&
                sp_world_building_door_wall_pos(pr, &dx_wall, &dz_wall)) {
                float d_step = dist2d(g->px, g->pz, dx_step, dz_step);
                float d_wall = dist2d(g->px, g->pz, dx_wall, dz_wall);
                if (d_step <= 4.4f || d_wall <= 4.8f) {
                    float _sx, _sy, _dep;
                    if (e3d_project_world(g->e3d, dx_wall, pr->y + 1.48f, dz_wall, &_sx, &_sy, &_dep) && _dep > 0.25f && _dep < 14.0f) {
                        float _err = sqrtf((_sx - cx) * (_sx - cx) + (_sy - cy) * (_sy - cy));
                        if (_err <= max_err * 1.65f) {
                            float _sc = _err * 0.85f + d_step * 2.0f;
                            if (_sc < best_score) {
                                const char *bn = sp_cmap_building_name(pr, NULL);
                                best_score = _sc;
                                g->reticle_kind = RET_PROP;
                                g->reticle_idx  = pi;
                                snprintf(g->reticle_verb, sizeof(g->reticle_verb), "Open");
                                snprintf(g->reticle_name, sizeof(g->reticle_name), "%.39s", bn);
                            }
                        }
                    }
                }
            }
        }
    }
    #undef TRY_RET
}

static void render_3d_scene(sp_game_t *g) {
    sp_pgrid_ensure(g);
    /* First-Person Camera (Default! Full Up/Down Right-Stick Pitch!) OR Third-Person Chase Camera */
    float rad = g->cam_yaw * (3.1415926f / 180.0f);
    float cfx = cosf(rad), cfz = sinf(rad);
    float crx = -cfz, crz = cfx;
    e3d_camera *cam = e3d_cam(g->e3d);
    float active_pitch = g->cam_pitch;
    /* Fixed Cinematic Train Camera OR Gnomish Gunpowder Rocket Launch Camera! */
    if (g->rocket_cam_mode != 0) {
        cam->pos[0] = g->rocket_cam_x;
        cam->pos[1] = g->rocket_cam_y;
        cam->pos[2] = g->rocket_cam_z;
        float tx_look = g->rocket_x;
        float ty_look = g->rocket_y + 4.8f + g->rocket_alt;
        float tz_look = g->rocket_z;
        float ldx = tx_look - cam->pos[0], ldz = tz_look - cam->pos[2];
        float ldy = ty_look - cam->pos[1];
        float lhd = sqrtf(ldx * ldx + ldz * ldz);
        if (lhd < 0.1f) lhd = 0.1f;
        cam->heading = atan2f(ldz, ldx) * (180.0f / 3.1415926f);
        cam->pitch   = atan2f(ldy, lhd) * (180.0f / 3.1415926f);
        cam->tilt    = (g->rocket_state == 1) ? (sinf(g->sim_time * 42.0f) * 1.6f) : 0.0f;
        rad = cam->heading * (3.1415926f / 180.0f);
        cfx = cosf(rad); cfz = sinf(rad);
        crx = -cfz; crz = cfx;
    } else if (g->train_ride_cam != 0) {
        cam->pos[0] = g->train_cam_x;
        cam->pos[1] = g->train_cam_y;
        cam->pos[2] = g->train_cam_z;
        float tx_look = g->train_x - 2.4f;
        float ty_look = 1.45f;
        float tz_look = g->train_z;
        float ldx = tx_look - cam->pos[0], ldz = tz_look - cam->pos[2];
        float ldy = ty_look - cam->pos[1];
        float lhd = sqrtf(ldx * ldx + ldz * ldz);
        if (lhd < 0.1f) lhd = 0.1f;
        cam->heading = atan2f(ldz, ldx) * (180.0f / 3.1415926f);
        cam->pitch   = atan2f(ldy, lhd) * (180.0f / 3.1415926f);
        cam->tilt    = 0.0f;
        rad = cam->heading * (3.1415926f / 180.0f);
        cfx = cosf(rad); cfz = sinf(rad);
        crx = -cfz; crz = cfx;
    } else if (g->first_person) {
        if (active_pitch < -45.0f) active_pitch = -45.0f;
        if (active_pitch >  45.0f) active_pitch =  45.0f;
        float eye_h = g->in_tent ? 0.96f : ((g->sit_timer > 0.0f) ? 1.25f : (g->sneaking ? 1.38f : 1.82f));
        float hbob = 0.0f;
        if (g->is_moving && g->on_ground) {
            float amp = g->sprinting ? 0.075f : (g->sneaking ? 0.022f : 0.045f);
            hbob = amp * fabsf(sinf(g->walk_phase));
        }
        cam->pos[0] = g->px;
        cam->pos[1] = g->py + eye_h + hbob;
        cam->pos[2] = g->pz;
        cam->heading = g->cam_yaw;
        cam->pitch   = active_pitch;
        cam->tilt    = 0.0f;
    } else {
        float tp = active_pitch;
        if (tp > -8.0f) tp = -24.0f;
        if (tp < -44.0f) tp = -44.0f;
        cam->pos[0] = g->px - cfx * g->cam_dist;
        cam->pos[1] = g->py + (g->zone == ZONE_INN ? 5.6f : 7.8f) + (-27.0f - tp) * 0.14f;
        cam->pos[2] = g->pz - cfz * g->cam_dist;
        cam->heading = g->cam_yaw;
        cam->pitch   = tp;
        cam->tilt    = 0.0f;
    }
    /* Full 3D Camera Basis (Forward f3 & Up u3) so First-Person Weapons & Torch follow Up/Down Look! */
    float prad_c = cam->pitch * (3.1415926f / 180.0f);
    float cp_c = cosf(prad_c), sp_c = sinf(prad_c);
    float f3x = cfx * cp_c, f3y = sp_c, f3z = cfz * cp_c;
    float u3x = -cfx * sp_c, u3y = cp_c, u3z = -cfz * sp_c;

    /* Real 3D Point Light + Foreground Ground & Wall Illumination!
     * Lit handheld Torch OR nearest Street Lamp / Crystal Lamp / Standing Torch / Campfire / Fireplace!
     * After villagers go to sleep (lights_out), outdoor village lamps go dark until dawn! */
    e3d_params *pm_r = e3d_params_get(g->e3d);
    e3d_light  *lt_r = e3d_light_get(g->e3d);
    bool halos_on = pm_r->dark_halo;
    bool village_lights_off = g->lights_out && !(g->is_custom_map && strstr(g->custom_map_file, "southern"));
    if (halos_on || g->is_underground || g->zone == ZONE_INN) {
        if (g->torch_lit) {
            float tf = 0.08f * sinf(g->sim_time * 11.0f);
            /* Place real 3D diffuse light right above the lit torch so GROUND (normal +Y) & WALLS both light brightly! */
            lt_r->pos[0] = g->px + cfx * 1.6f;
            lt_r->pos[1] = g->py + 3.2f;
            lt_r->pos[2] = g->pz + cfz * 1.6f;
            lt_r->r = 255; lt_r->g = 212; lt_r->b = 142;
            pm_r->diffuse = 0.92f + tf;
            if (pm_r->ambient < 0.46f) pm_r->ambient += 0.12f;
        } else {
            /* Nearest Street Lamp, Crystal Lamp, Standing Torch, Campfire or Fireplace illuminates ground & walls like a torch! */
            int best_l = -1;
            float best_d2 = 22.0f * 22.0f;
            sp_pgrid_it_t it_lt;
            sp_pgrid_begin(g, g->px, g->pz, 22.0f, &it_lt);
            int i;
            while ((i = sp_pgrid_next(&it_lt)) >= 0) {
                const sp_prop_t *lp = &g->props[i];
                if (village_lights_off && (lp->kind == PROP_LANTERN || lp->kind == PROP_CRYSTAL_LAMP)) continue;
                if (lp->kind != PROP_LANTERN && lp->kind != PROP_CRYSTAL_LAMP &&
                    lp->kind != PROP_TORCH && lp->kind != PROP_CAMPFIRE && lp->kind != PROP_FIREPLACE) continue;
                float ldx = lp->x - g->px, ldz = lp->z - g->pz;
                float ld2 = ldx * ldx + ldz * ldz;
                if (ld2 < best_d2) { best_d2 = ld2; best_l = i; }
            }
            if (best_l >= 0) {
                const sp_prop_t *lp = &g->props[best_l];
                float att = 1.0f - sqrtf(best_d2) / 22.0f;
                /* Steady warm light for Street Lamps / Crystal Lamps; gentle flicker only for open fire/torches */
                float tf = (lp->kind == PROP_LANTERN || lp->kind == PROP_CRYSTAL_LAMP) ? 0.0f : (0.06f * sinf(g->sim_time * 8.5f + lp->x));
                lt_r->pos[0] = lp->x;
                lt_r->pos[1] = lp->y + 3.6f;
                lt_r->pos[2] = lp->z;
                if (lp->kind == PROP_CRYSTAL_LAMP) {
                    lt_r->r = 166; lt_r->g = 236; lt_r->b = 255;
                } else {
                    lt_r->r = 255; lt_r->g = 212; lt_r->b = 142;
                }
                float nd = 0.54f + att * (0.46f + tf);
                if (nd > pm_r->diffuse) pm_r->diffuse = nd;
                if (pm_r->ambient < 0.46f) pm_r->ambient += att * 0.14f;
            }
        }
    }

    e3d_begin(g->e3d, g->fb, g->fb_w);
    update_reticle_target(g, cam->pos[0], cam->pos[1], cam->pos[2], f3x, f3y, f3z);

    /* Torch, Lamp & Ambient Halos:
     * In First-Person, place halos cleanly AHEAD of NEAR (2.5m ground pool + 6.0m forward beam)
     * so prepare_halos NEVER clips them behind the camera and the GROUND right under/ahead of you lights up! */
    int max_prop_halos = 13;
    if (halos_on) {
        if (g->torch_lit) {
            float tflick = 1.2f * sinf(g->sim_time * 9.5f);
            if (g->first_person) {
                /* 1. Ground illumination pool directly ahead of feet (lights floor/grass/cave ground!) */
                e3d_add_halo(g->e3d, g->px + cfx * 2.5f, g->py + 0.15f, g->pz + cfz * 2.5f, 20.0f + tflick, 7);
                /* 2. Mid-range warm torch throw illuminating ground, walls & enemies ahead! */
                e3d_add_halo(g->e3d, g->px + cfx * 6.2f, g->py + 1.10f, g->pz + cfz * 6.2f, 24.5f + tflick, 6);
                max_prop_halos = 12;
            } else {
                e3d_add_halo(g->e3d, g->px + cfx * 1.0f, g->py + 0.65f, g->pz + cfz * 1.0f, 24.0f + tflick, 6);
            }
        } else {
            if (g->first_person) {
                e3d_add_halo(g->e3d, g->px + cfx * 2.8f, g->py + 0.85f, g->pz + cfz * 2.8f, 14.5f, 0);
            } else {
                e3d_add_halo(g->e3d, g->px, g->py + 1.2f, g->pz, 15.5f, 0);
            }
        }

        /* Distance-sorted closest Lamps, Torches, Campfires & Portals get halo priority FIRST!
         * Also prevents a lamp right beside/behind the camera from getting clipped by NEAR! */
        int near_idx[12];
        float near_d2[12];
        int n_near = 0;
        sp_pgrid_it_t it_hl;
        sp_pgrid_begin(g, g->px, g->pz, 38.0f, &it_hl);
        int i;
        while ((i = sp_pgrid_next(&it_hl)) >= 0) {
            const sp_prop_t *lp = &g->props[i];
            if (village_lights_off && (lp->kind == PROP_LANTERN || lp->kind == PROP_CRYSTAL_LAMP)) continue;
            if (lp->kind != PROP_LANTERN && lp->kind != PROP_CRYSTAL_LAMP && lp->kind != PROP_TORCH &&
                lp->kind != PROP_CAMPFIRE && lp->kind != PROP_FIREPLACE && lp->kind != PROP_CANDLE &&
                lp->kind != PROP_CRYSTAL && lp->kind != PROP_PORTAL && lp->kind != PROP_CAVE_ENTRANCE &&
                lp->kind != PROP_FERRY_BOAT && lp->kind != PROP_DOCK &&
                lp->kind != PROP_STEAMPUNK_ENTRY && lp->kind != PROP_TICKET_BOOTH &&
                lp->kind != PROP_SP_CLOCK_TOWER && lp->kind != PROP_SP_STEAM_PIPE) continue;
            float pdx = lp->x - g->px, pdz = lp->z - g->pz;
            float d2 = pdx * pdx + pdz * pdz;
            if (d2 > 38.0f * 38.0f) continue;
            float vx = lp->x - cam->pos[0], vz = lp->z - cam->pos[2];
            float fwd = vx * cfx + vz * cfz;
            /* Keep lights in front of camera OR right next to the player (within 9m) */
            if (fwd < -2.0f && d2 > 9.0f * 9.0f) continue;
            int ins = n_near;
            if (n_near < 12) n_near++;
            else if (d2 >= near_d2[11]) continue;
            else ins = 11;
            while (ins > 0 && d2 < near_d2[ins - 1]) {
                near_idx[ins] = near_idx[ins - 1];
                near_d2[ins] = near_d2[ins - 1];
                ins--;
            }
            near_idx[ins] = i;
            near_d2[ins] = d2;
        }
        int used_h = 0;
        for (int k = 0; k < n_near && used_h < max_prop_halos; k++) {
            const sp_prop_t *lp = &g->props[near_idx[k]];
            float hx = lp->x, hz = lp->z;
            /* If standing right under/beside a lamp in First-Person, bias halo just ahead of NEAR so ground stays lit! */
            float fwd = (hx - cam->pos[0]) * cfx + (hz - cam->pos[2]) * cfz;
            if (fwd < 1.6f && near_d2[k] < 9.0f * 9.0f) {
                hx = cam->pos[0] + cfx * 2.2f;
                hz = cam->pos[2] + cfz * 2.2f;
            }
            if (lp->kind == PROP_LANTERN) {
                /* Torch-grade steady warm illumination pooling across ground & walls around every Street Lamp! */
                e3d_add_halo(g->e3d, hx, lp->y + 0.45f, hz, 22.5f, 7);
                used_h++;
                if (used_h < max_prop_halos && near_d2[k] < 20.0f * 20.0f) {
                    e3d_add_halo(g->e3d, hx, lp->y + 2.65f, hz, 16.5f, 7);
                    used_h++;
                }
            } else if (lp->kind == PROP_CRYSTAL_LAMP) {
                /* Steady bright crystal illumination pooling across ground & walls! */
                e3d_add_halo(g->e3d, hx, lp->y + 0.55f, hz, 21.5f, 0);
                used_h++;
                if (used_h < max_prop_halos && near_d2[k] < 20.0f * 20.0f) {
                    e3d_add_halo(g->e3d, hx, lp->y + 2.35f, hz, 15.5f, 0);
                    used_h++;
                }
            } else if (lp->kind == PROP_TORCH) {
                float flick = 18.5f + 1.1f * sinf(g->sim_time * 8.4f + lp->z);
                e3d_add_halo(g->e3d, hx, lp->y + 0.70f, hz, flick, 6);
                used_h++;
            } else if (lp->kind == PROP_CAMPFIRE || lp->kind == PROP_FIREPLACE) {
                float flick = 19.5f + 1.4f * sinf(g->sim_time * 7.2f + lp->x);
                e3d_add_halo(g->e3d, hx, lp->y + 0.65f, hz, flick, 6);
                used_h++;
            } else if (lp->kind == PROP_CANDLE) {
                float flick = 11.0f + 0.6f * sinf(g->sim_time * 9.2f + lp->x);
                e3d_add_halo(g->e3d, hx, lp->y + 0.55f, hz, flick, 6);
                used_h++;
            } else if (lp->kind == PROP_CRYSTAL) {
                float flick = 13.0f + 0.6f * sinf(g->sim_time * 3.0f + lp->z);
                e3d_add_halo(g->e3d, hx, lp->y + 1.10f, hz, flick, 0);
                used_h++;
            } else if (lp->kind == PROP_PORTAL) {
                e3d_add_halo(g->e3d, hx, lp->y + 1.8f, hz, 14.5f, 0);
                used_h++;
            } else if (lp->kind == PROP_CAVE_ENTRANCE) {
                float flick = 14.0f + 0.9f * sinf(g->sim_time * 7.5f + lp->x);
                e3d_add_halo(g->e3d, hx, lp->y + 2.1f, hz, flick, 6);
                used_h++;
            } else if (lp->kind == PROP_FERRY_BOAT || lp->kind == PROP_DOCK) {
                /* Warm Harbor Beacon Lantern on every Ferry Dock & Boat so it's easy to spot across the bay! */
                e3d_add_halo(g->e3d, hx, lp->y + 2.6f, hz, 20.0f, 7);
                used_h++;
            } else if (lp->kind == PROP_STEAMPUNK_ENTRY || lp->kind == PROP_TICKET_BOOTH ||
                       lp->kind == PROP_SP_CLOCK_TOWER || lp->kind == PROP_SP_STEAM_PIPE) {
                e3d_add_halo(g->e3d, hx, lp->y + 2.6f, hz, 21.0f, 7);
                used_h++;
            }
        }
        /* Moving Steam Train Brass Headlamp illuminating the dark underground tunnel! */
        if (g->has_train && g->train_state != 0 && used_h < max_prop_halos) {
            e3d_add_halo(g->e3d, g->train_x + 4.4f, 1.35f, g->train_z, 24.0f, 7);
            used_h++;
        }
    }

    float cam_x = cam->pos[0], cam_z = cam->pos[2];

    /* 3-Tier Preloaded LOD + Wider Player-Centered Trigger Radii (so landmarks pre-draw well before you walk up!) */
    int dd = (g->draw_dist <= 2) ? (int)g->draw_dist : 1;
    static const float near_ch_d[3] = { 34.0f, 48.0f, 70.0f }; /* Tier 0: Full 1:1 textured detail (from PLAYER!) */
    static const float mid_ch_d[3]  = { 62.0f, 80.0f, 104.0f };/* Tier 1: Preloaded 2x2 textured Mid-LOD */
    static const float big_d[3]     = { 42.0f, 56.0f, 74.0f }; /* Buildings & Portals (from PLAYER!) */
    static const float mid_d[3]     = { 32.0f, 42.0f, 56.0f }; /* Trees, Lamps, Campfires (from PLAYER!) */
    static const float sm_d[3]      = { 24.0f, 32.0f, 44.0f }; /* Bushes, Animals, Items (from PLAYER!) */
    static const float ent_d[3]     = { 34.0f, 44.0f, 58.0f }; /* NPCs & Enemies (from PLAYER!) */

    /* 3-Tier Preloaded Terrain Chunks Sorted FRONT-TO-BACK (nearest first -> maximum early-Z reject!),
     * THEN Under-Island-Culled Ocean! */
    float near_ch_d2 = near_ch_d[dd] * near_ch_d[dd];
    float mid_ch_d2  = mid_ch_d[dd] * mid_ch_d[dd];
    float far_ch_d2  = 135.0f * 135.0f;
    sp_vis_item_t vis_ch[SP_MAX_CHUNKS];
    int n_vis_ch = 0;
    for (int i = 0; i < g->nchunks; i++) {
        float vx = g->chunk_cx[i] - cam_x, vz = g->chunk_cz[i] - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -30.0f) continue;
        float side = fabsf(vx * crx + vz * crz);
        if (side > (fwd > 0.0f ? fwd * 1.45f : 0.0f) + 34.0f) continue;

        float pdx = g->chunk_cx[i] - g->px, pdz = g->chunk_cz[i] - g->pz;
        float pd2 = pdx * pdx + pdz * pdz;
        if (pd2 > far_ch_d2) continue;
        float cd2 = vx * vx + vz * vz;
        int ins = n_vis_ch++;
        while (ins > 0 && cd2 < vis_ch[ins - 1].cd2) {
            vis_ch[ins] = vis_ch[ins - 1];
            ins--;
        }
        vis_ch[ins].idx = (int16_t)i;
        vis_ch[ins].cd2 = cd2;
        vis_ch[ins].pd2 = pd2;
    }
    for (int k = 0; k < n_vis_ch; k++) {
        int i = vis_ch[k].idx;
        float pd2 = vis_ch[k].pd2;
        if (pd2 <= near_ch_d2) {
            draw_mesh_at(g->e3d, g->terrain_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        } else if (g->far_lod && g->mid_chunks[i] && pd2 <= mid_ch_d2) {
            draw_mesh_at(g->e3d, g->mid_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        } else if (g->far_lod && g->lod_chunks[i] && pd2 <= far_ch_d2) {
            draw_mesh_at(g->e3d, g->lod_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        }
    }
    if (g->ocean_mesh && !g->is_space_station) draw_mesh_at(g->e3d, g->ocean_mesh, 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);

    /* Cosmic Terry Pratchett-Style Discworld (Great A'Tuin + 4 Elephants + Flat Disc) & Orbiting Moon! */
    if (g->is_space_station && g->zone == ZONE_ISLAND) {
        float dw_yaw = fmodf(g->sim_time * 3.6f, 360.0f);
        draw_mesh_rot(g->e3d, g_mesh.discworld, 56.0f, -15.0f, -38.0f, dw_yaw, 14.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
        float m_ang = g->sim_time * 0.14f;
        float mx_s = 56.0f + cosf(m_ang) * 44.0f;
        float my_s =  5.5f + sinf(m_ang * 1.3f) * 9.0f;
        float mz_s = -52.0f + sinf(m_ang) * 16.0f;
        draw_mesh_at(g->e3d, g_mesh.space_moon, mx_s, my_s, mz_s, g->sim_time * 6.0f, 1.0f, 1.0f, 1.0f, -1, E3D_UNLIT | E3D_NO_SHADOW);
    }

    /* Static Props: Spatial Grid Cull + Front-to-Back Sort + Smoke Billboard Budget (Max 6 Nearest!) */
    int added_halos = 0;
    int smoke_left = 6;
    float sm_scale = (g->lan_role == LAN_CLIENT && dd <= 1) ? 0.85f : 1.0f;
    float big_d2 = big_d[dd] * big_d[dd];
    float mid_d2 = mid_d[dd] * mid_d[dd];
    float sm_d2  = (sm_d[dd] * sm_scale) * (sm_d[dd] * sm_scale);
    if (sm_d2 > 30.0f * 30.0f && dd <= 1) sm_d2 = 30.0f * 30.0f; /* Cull tiny clutter past 30m! */
    float plq_d2 = 22.0f * 22.0f;

    static sp_vis_item_t vis_pr[320];
    int n_vis_pr = 0;
    /* 1. Visit nearby spatial grid cells overlapping [px - big_d, px + big_d] */
    float qrad = big_d[dd] + 2.0f;
    sp_pgrid_it_t it_pr;
    sp_pgrid_begin(g, g->px, g->pz, qrad, &it_pr);
    int pi_cell;
    while ((pi_cell = sp_pgrid_next(&it_pr)) >= 0) {
        if (sp_pgrid_is_big_idx(pi_cell)) continue; /* Drawn in far landmark pass below! */
        int i = pi_cell;
        const sp_prop_t *p = &g->props[i];
        float vx = p->x - cam_x, vz = p->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -18.0f) continue;
        bool is_big = (p->kind >= PROP_COFFEE_SHOP && p->kind <= PROP_COTTAGE) ||
                      p->kind == PROP_TOWNHOME || p->kind == PROP_GUILD_HALL || p->kind == PROP_PORTAL ||
                      p->kind == PROP_CAVE_ENTRANCE || p->kind == PROP_FORGE || p->kind == PROP_BRIDGE ||
                      p->kind == PROP_HOUSE_COASTAL || p->kind == PROP_HOUSE_CHALET ||
                      p->kind == PROP_FERRY_BOAT || p->kind == PROP_DOCK ||
                      p->kind == PROP_TREE_APT || p->kind == PROP_LAUNCHPAD || p->kind == PROP_ROCKET ||
                      p->kind == PROP_STEAMPUNK_ENTRY || p->kind == PROP_TICKET_BOOTH || p->kind == PROP_RAIL_TRACK ||
                      (p->kind >= PROP_SP_CLOCK_TOWER && p->kind <= PROP_SP_BOILER_TANK);
        bool is_small = (p->kind == PROP_BUSH || p->kind == PROP_HERB || p->kind == PROP_ROCK ||
                         (p->kind >= PROP_ANIMAL_CAT && p->kind <= PROP_ANIMAL_DEER) ||
                         p->kind == PROP_ANIMAL_CRAB || p->kind == PROP_TOMBSTONE ||
                         (p->kind >= PROP_ITEM_COFFEE && p->kind <= PROP_ITEM_CHEST) || p->kind == PROP_ITEM_TORCH);
        float pdx = p->x - g->px, pdz = p->z - g->pz;
        float d2 = pdx * pdx + pdz * pdz;
        float max_d2 = (p->kind == PROP_PLAQUE) ? plq_d2 : (is_big ? big_d2 : (is_small ? sm_d2 : mid_d2));
        if (d2 > max_d2) continue;
        float side = fabsf(vx * crx + vz * crz);
        if (side > (fwd > 0.0f ? fwd * 1.45f : 0.0f) + (is_big ? 26.0f : 14.0f)) continue;
        float cd2 = vx * vx + vz * vz;
        if (n_vis_pr < 320) {
            int ins = n_vis_pr++;
            while (ins > 0 && cd2 < vis_pr[ins - 1].cd2) {
                vis_pr[ins] = vis_pr[ins - 1];
                ins--;
            }
            vis_pr[ins].idx = (int16_t)i;
            vis_pr[ins].cd2 = cd2;
            vis_pr[ins].pd2 = d2;
        }
    }
    /* 2. Always check Castle Walls / Towers / Keep / Clock Tower / Wall Arc landmarks (125m draw range!) */
    const int16_t *big_list = NULL;
    int n_big_list = sp_pgrid_big_list(&big_list);
    for (int bi = 0; bi < n_big_list; bi++) {
        int i = big_list[bi];
        const sp_prop_t *p = &g->props[i];
        float vx = p->x - cam_x, vz = p->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        /* Curved wall arcs, stretched continuous curtain walls & long arched bridges:
         * expand midpoint cull bounds by half-span so their ends NEVER pop out! */
        float span_pad = 0.0f;
        if (p->kind == PROP_CW_WALL_ARC) span_pad = 145.0f;
        else if (p->kind == PROP_CASTLE_WALL && p->variant >= 2) span_pad = 3.1f * (float)p->variant * 0.5f + 4.0f;
        else if (p->kind == PROP_BRIDGE && p->radius > 3.5f) span_pad = p->radius + 6.0f;
        if (fwd < -22.0f - span_pad) continue;
        float pdx = p->x - g->px, pdz = p->z - g->pz;
        float d2 = pdx * pdx + pdz * pdz;
        bool is_sky_imp = (p->kind == PROP_SP_CLOCK_TOWER || p->kind == PROP_SP_BOILER_TANK ||
                           (p->kind == PROP_CASTLE_KEEP && p->variant == 1) ||
                           (p->kind == PROP_GUILD_HALL && p->variant == 1) ||
                           (p->kind == PROP_ROCKET && g->rocket_state == 0));
        float max_ld = (p->kind == PROP_CW_WALL_ARC) ? 210.0f : (is_sky_imp ? 240.0f : (125.0f + span_pad));
        if (d2 > max_ld * max_ld) continue;
        float side = fabsf(vx * crx + vz * crz);
        if (p->kind != PROP_CW_WALL_ARC && side > (fwd > 0.0f ? fwd * 1.45f : 0.0f) + 30.0f + span_pad) continue;
        float cd2 = vx * vx + vz * vz;
        if (n_vis_pr < 320) {
            int ins = n_vis_pr++;
            while (ins > 0 && cd2 < vis_pr[ins - 1].cd2) {
                vis_pr[ins] = vis_pr[ins - 1];
                ins--;
            }
            vis_pr[ins].idx = (int16_t)i;
            vis_pr[ins].cd2 = cd2;
            vis_pr[ins].pd2 = d2;
        }
    }
    /* Foliage-only budget: NEVER hide buildings, walls, gates, bridges or POIs behind nearby trees/bushes!
     * Distant trees (>36m) draw as 1-sprite Krivanek 4-angle impostors, so we can show far denser forests! */
    int max_foliage = (dd == 0) ? 44 : (dd == 1 ? 76 : 124);
    int drawn_foliage = 0;

    /* Greene & Kass-inspired 32x18 Coarse Screen-Space Occluder Grid (2.3 KB in SRAM!):
     * vis_pr[] is already sorted front-to-back, so solid foreground buildings stamp their conservative
     * inner wall core and reject completely hidden props behind them BEFORE e3d_draw() touches pixels! */
    enum { OCC_W = 32, OCC_H = 18 };
    float occ_z[OCC_W * OCC_H];
    for (int oi = 0; oi < OCC_W * OCC_H; oi++) occ_z[oi] = 1e9f;
    float occ_sx = (float)OCC_W / (float)(g->fb_w > 0 ? g->fb_w : 1024);
    float occ_sy = (float)OCC_H / (float)(g->fb_h > 0 ? g->fb_h : 600);
    bool occ_enabled = (g->zone == ZONE_ISLAND && !g->is_underground && g->rocket_cam_mode == 0 && !g->sailing);

    for (int vi = 0; vi < n_vis_pr; vi++) {
        int i = vis_pr[vi].idx;
        float d2 = vis_pr[vi].pd2;
        sp_prop_t *p = &g->props[i];
        bool is_fol = (p->kind == PROP_TREE || p->kind == PROP_PINE || p->kind == PROP_PALM ||
                       p->kind == PROP_CHERRY_TREE || p->kind == PROP_WILLOW_TREE ||
                       p->kind == PROP_BUSH || p->kind == PROP_ROCK);
        if (is_fol) {
            if (drawn_foliage >= max_foliage) continue;
            drawn_foliage++;
        }

        /* Conservative Coarse Occluder Test (outer AABB at nearest depth vs stamped foreground wall cores) */
        if (occ_enabled && d2 > 9.0f * 9.0f &&
            p->kind != PROP_CW_WALL_ARC && p->kind != PROP_BRIDGE && p->kind != PROP_CASTLE_WALL &&
            p->kind != PROP_TREE_APT && p->kind != PROP_PORTAL && p->kind != PROP_ROCKET &&
            p->kind != PROP_SP_CLOCK_TOWER && p->kind != PROP_CASTLE_KEEP) {
            float r_out = (p->radius > 0.5f ? p->radius : 1.2f) + 1.8f;
            float h_out = is_fol ? 6.8f : ((p->kind == PROP_TOWNHOME || p->kind == PROP_INN_EXT || p->kind == PROP_GUILD_HALL) ? 10.5f : 7.5f);
            float ox0, oy0, od0, ox1, oy1, od1, ox2, oy2, od2, ox3, oy3, od3;
            bool p0 = e3d_project_world(g->e3d, p->x - crx * r_out, p->y,         p->z - crz * r_out, &ox0, &oy0, &od0);
            bool p1 = e3d_project_world(g->e3d, p->x + crx * r_out, p->y,         p->z + crz * r_out, &ox1, &oy1, &od1);
            bool p2 = e3d_project_world(g->e3d, p->x - crx * r_out, p->y + h_out, p->z - crz * r_out, &ox2, &oy2, &od2);
            bool p3 = e3d_project_world(g->e3d, p->x + crx * r_out, p->y + h_out, p->z + crz * r_out, &ox3, &oy3, &od3);
            if (p0 && p1 && p2 && p3) {
                float minx = ox0; if (ox1 < minx) minx = ox1; if (ox2 < minx) minx = ox2; if (ox3 < minx) minx = ox3;
                float maxx = ox0; if (ox1 > maxx) maxx = ox1; if (ox2 > maxx) maxx = ox2; if (ox3 > maxx) maxx = ox3;
                float miny = oy0; if (oy1 < miny) miny = oy1; if (oy2 < miny) miny = oy2; if (oy3 < miny) miny = oy3;
                float maxy = oy0; if (oy1 > maxy) maxy = oy1; if (oy2 > maxy) maxy = oy2; if (oy3 > maxy) maxy = oy3;
                float z_near = od0; if (od1 < z_near) z_near = od1; if (od2 < z_near) z_near = od2; if (od3 < z_near) z_near = od3;
                z_near -= r_out + 1.2f;
                int cx0 = (int)floorf(minx * occ_sx), cx1 = (int)floorf(maxx * occ_sx);
                int cy0 = (int)floorf(miny * occ_sy), cy1 = (int)floorf(maxy * occ_sy);
                if (cx0 < 0) cx0 = 0; if (cx1 >= OCC_W) cx1 = OCC_W - 1;
                if (cy0 < 0) cy0 = 0; if (cy1 >= OCC_H) cy1 = OCC_H - 1;
                if (cx0 <= cx1 && cy0 <= cy1) {
                    bool hidden = true;
                    for (int cy = cy0; cy <= cy1 && hidden; cy++) {
                        const float *row = &occ_z[cy * OCC_W];
                        for (int cx = cx0; cx <= cx1; cx++) {
                            if (row[cx] >= z_near) { hidden = false; break; }
                        }
                    }
                    if (hidden) continue; /* 100% occluded behind closer foreground buildings! */
                }
            }
        }

        /* RiLoD / Krivanek 4-Angle Distant Clockwork Skyline Impostors (72m..240m -> 1 billboard call!) */
        if (d2 > 72.0f * 72.0f) {
            int sky_id = -1;
            if (p->kind == PROP_SP_CLOCK_TOWER)                 sky_id = 0;
            else if (p->kind == PROP_CASTLE_KEEP && p->variant == 1) sky_id = 1;
            else if (p->kind == PROP_GUILD_HALL  && p->variant == 1) sky_id = 2;
            else if (p->kind == PROP_SP_BOILER_TANK)            sky_id = 3;
            else if (p->kind == PROP_ROCKET && g->rocket_state == 0) sky_id = 4;
            if (sky_id >= 0 && g_sky_imp[sky_id][0].pixels) {
                float rel = atan2f(cam_z - p->z, cam_x - p->x) * (180.0f / 3.1415926f) - p->yaw;
                int q = ((int)floorf((rel + 45.0f) / 90.0f)) & 3;
                /* e3d_draw_billboard anchors BOTTOM edge at wy -> pass exact sprite base (cy - wh*0.5)! */
                float base_y = p->y + (g_sky_imp_cy[sky_id] - g_sky_imp_wh[sky_id] * 0.5f);
                e3d_draw_billboard(g->e3d, p->x, base_y, p->z,
                                   g_sky_imp_wh[sky_id], &g_sky_imp[sky_id][q], false, 0);
                continue;
            }
        }
        /* Mid-Distance 4-Angle Baked Town-House Impostors (> 46m -> 1 crisp 56x56 sprite instead of 90+ tris!) */
        if (d2 > 46.0f * 46.0f) {
            int hid = -1;
            if (p->variant == 1) {
                if (p->kind == PROP_COTTAGE)            hid = 0;
                else if (p->kind == PROP_TOWNHOME)      hid = 1;
                else if (p->kind == PROP_HOUSE_COASTAL) hid = 2;
                else if (p->kind == PROP_HOUSE_CHALET)  hid = 3;
                else if (p->kind == PROP_INN_EXT)       hid = 4;
                else if (p->kind == PROP_GEN_SHOP)      hid = 5;
                else if (p->kind == PROP_COFFEE_SHOP)   hid = 6;
                else if (p->kind == PROP_FORGE)         hid = 7;
            } else if (p->variant == 0 && p->kind == PROP_COTTAGE) {
                hid = 8;
            } else if (p->variant == 3) {
                if (p->kind == PROP_COTTAGE)            hid = 9;
                else if (p->kind == PROP_INN_EXT)       hid = 10;
                else if (p->kind == PROP_TOWNHOME)      hid = 11;
            }
            if (hid >= 0 && g_house_imp[hid][0].pixels) {
                float rel = atan2f(cam_z - p->z, cam_x - p->x) * (180.0f / 3.1415926f) - p->yaw;
                int q = ((int)floorf((rel + 45.0f) / 90.0f)) & 3;
                float base_y = p->y + (g_house_imp_cy[hid] - g_house_imp_wh[hid] * 0.5f);
                e3d_draw_billboard(g->e3d, p->x, base_y, p->z,
                                   g_house_imp_wh[hid], &g_house_imp[hid][q], false, 0);
                continue;
            }
        }

        /* Dynamic prop halos are now pre-sorted closest-first above so nearby lamps always illuminate first! */

        const e3d_mesh *pm = NULL;
        float bob = 0.0f;
        float yaw = p->yaw;
        int32_t col = -1;
        /* Deterministic per-tree procedural variant (0..3) + Krivanek 4-angle baked impostor (> 36m)! */
        uint32_t fol_hv = (uint32_t)((int)(p->x * 13.0f) * 73856093 ^ (int)(p->z * 17.0f) * 19349663);
        int tv = (int)(fol_hv & (SP_TREE_VARIANTS - 1));
        int imp_sp = -1;
        if (d2 > 36.0f * 36.0f) {
            if (p->kind == PROP_TREE)             imp_sp = 0;
            else if (p->kind == PROP_PINE)        imp_sp = 1;
            else if (p->kind == PROP_PALM)        imp_sp = 2;
            else if (p->kind == PROP_CHERRY_TREE) imp_sp = 3;
            else if (p->kind == PROP_WILLOW_TREE) imp_sp = 4;
        }
        if (imp_sp >= 0 && g_tree_imp[imp_sp][0].pixels) {
            float sy_imp = 0.86f + (float)((fol_hv >> 5) & 31u) * (0.28f / 31.0f);
            float rel = atan2f(cam_z - p->z, cam_x - p->x) * (180.0f / 3.1415926f) - p->yaw;
            int q = ((int)floorf((rel + 45.0f) / 90.0f)) & 3;
            bool flip_x = ((fol_hv >> 15) & 1u) != 0;
            /* e3d_draw_billboard anchors BOTTOM edge at wy -> pass exact sprite base (cy - wh*0.5)! */
            float base_y = p->y + (g_tree_imp_cy[imp_sp] - g_tree_imp_wh[imp_sp] * 0.5f) * sy_imp;
            e3d_draw_billboard(g->e3d, p->x, base_y, p->z,
                               g_tree_imp_wh[imp_sp] * sy_imp, &g_tree_imp[imp_sp][q], flip_x, 0);
            continue;
        }
        bool far_tree = (d2 > 40.0f * 40.0f);
        switch (p->kind) {
            case PROP_TREE:           pm = far_tree ? g_mesh.tree_lod        : g_mesh.tree[tv]; break;
            case PROP_PINE:           pm = far_tree ? g_mesh.pine_lod        : g_mesh.pine[tv]; break;
            case PROP_PALM:           pm = far_tree ? g_mesh.palm_lod        : g_mesh.palm[tv]; break;
            case PROP_CHERRY_TREE:    pm = far_tree ? g_mesh.cherry_tree_lod : g_mesh.cherry_tree[tv]; break;
            case PROP_WILLOW_TREE:    pm = far_tree ? g_mesh.willow_tree_lod : g_mesh.willow_tree[tv]; break;
            case PROP_BUSH:
                if (p->hit_flash > 0 && --p->hit_flash == 0) p->variant = 1; /* Berries regrow! */
                pm = (d2 > 28.0f * 28.0f) ? g_mesh.bush_lod : ((p->variant == 1) ? g_mesh.bush_berries[tv] : g_mesh.bush[tv]);
                break;
            case PROP_HERB:
                if (p->hit_flash > 0 && --p->hit_flash == 0) p->variant = 1; /* Herbs regrow! */
                pm = (p->variant == 1) ? g_mesh.herb_plant : g_mesh.herb_picked;
                break;
            case PROP_ROCK:           pm = g_mesh.rock; break;
            case PROP_STALAGMITE:     pm = g_mesh.stalagmite; break;
            case PROP_CRYSTAL:        pm = g_mesh.crystal; break;
            case PROP_PILLAR:         pm = g_mesh.pillar; break;
            case PROP_LANTERN:        pm = (p->variant == 6) ? g_mesh.sw_lantern       : ((p->variant == 4) ? g_mesh.des_lantern     : ((p->variant == 3) ? g_mesh.med_lantern     : ((p->variant == 2) ? g_mesh.on_lantern : ((p->variant == 1) ? g_mesh.sp_lantern : g_mesh.lantern)))); break;
            case PROP_CAMPFIRE:       pm = g_mesh.campfire; break;
            case PROP_TORCH:          pm = g_mesh.torch; break;
            case PROP_CANDLE:         pm = g_mesh.candle; break;
            case PROP_CRYSTAL_LAMP:   pm = g_mesh.crystal_lamp; break;
            case PROP_PLAQUE:         pm = g_mesh.plaque; break;
            case PROP_MSG_POST:       pm = g_mesh.msg_post; break;
            case PROP_CAVE_ENTRANCE:  pm = g_mesh.cave_entrance; break;
            case PROP_COFFEE_SHOP:    pm = (p->variant == 6) ? g_mesh.sw_coffee_shop   : ((p->variant == 4) ? g_mesh.des_coffee_shop : ((p->variant == 3) ? g_mesh.med_coffee_shop : ((p->variant == 2) ? g_mesh.on_coffee_shop   : ((p->variant == 1) ? g_mesh.sp_coffee_shop : g_mesh.coffee_shop)))); break;
            case PROP_GEN_SHOP:       pm = (p->variant == 6) ? g_mesh.sw_gen_shop      : ((p->variant == 4) ? g_mesh.des_gen_shop    : ((p->variant == 3) ? g_mesh.med_gen_shop    : ((p->variant == 1) ? g_mesh.sp_gen_shop      : g_mesh.gen_shop))); break;
            case PROP_INN_EXT:        pm = (p->variant == 6) ? g_mesh.sw_inn_ext       : ((p->variant == 4) ? g_mesh.des_inn_ext     : ((p->variant == 3) ? g_mesh.med_inn_ext     : ((p->variant == 2) ? g_mesh.on_inn_ext       : ((p->variant == 1) ? g_mesh.sp_inn_ext : g_mesh.inn_ext)))); break;
            case PROP_BARN:           pm = (p->variant == 6) ? g_mesh.sw_barn          : ((p->variant == 3) ? g_mesh.med_barn        : ((p->variant == 1) ? g_mesh.sp_barn          : g_mesh.barn)); break;
            case PROP_SHED:           pm = (p->variant == 3) ? g_mesh.med_shed        : ((p->variant == 1) ? g_mesh.sp_shed          : g_mesh.shed); break;
            case PROP_KIOSK:          pm = (p->variant == 3) ? g_mesh.med_kiosk       : ((p->variant == 1) ? g_mesh.sp_kiosk         : g_mesh.kiosk); break;
            case PROP_COTTAGE:        pm = (p->variant == 6) ? g_mesh.sw_cottage       : ((p->variant == 4) ? g_mesh.des_cottage     : ((p->variant == 3) ? g_mesh.med_cottage     : ((p->variant == 2) ? g_mesh.on_cottage       : ((p->variant == 1) ? g_mesh.sp_cottage : g_mesh.cottage)))); break;
            case PROP_TOWNHOME:       pm = (p->variant == 3) ? g_mesh.med_townhome    : ((p->variant == 1) ? g_mesh.sp_townhome      : g_mesh.townhome); break;
            case PROP_GUILD_HALL:     pm = (p->variant == 3) ? g_mesh.med_guild_hall  : ((p->variant == 1) ? g_mesh.sp_guild_hall    : g_mesh.guild_hall); break;
            case PROP_ITEM_COFFEE:    pm = g_mesh.item_coffee; bob = 0.16f * sinf(g->sim_time * 3.0f); break;
            case PROP_ITEM_POTION:    pm = g_mesh.item_potion; bob = 0.16f * sinf(g->sim_time * 3.0f); break;
            case PROP_ITEM_TORCH:     pm = g_mesh.item_torch;  bob = 0.16f * sinf(g->sim_time * 3.2f); yaw = g->sim_time * 45.0f; break;
            case PROP_ITEM_CHEST:     pm = g_mesh.mimic_closed; break;
            case PROP_COFFEE_TABLE:   pm = g_mesh.coffee_table; break;
            case PROP_CROP_PLOT:      pm = g_mesh.crop_plot; break;
            case PROP_DUMMY:          pm = g_mesh.dummy; if (p->hit_flash > 0) { col = 0xFFFFFF; p->hit_flash--; } break;
            case PROP_OBSTACLE_BOX:   pm = g_mesh.obstacle_box; break;
            case PROP_BED:            pm = g_mesh.bed; break;
            case PROP_DOUBLE_BED:     pm = g_mesh.double_bed; break;
            case PROP_CHAIR:          pm = g_mesh.chair; break;
            case PROP_FIREPLACE:      pm = g_mesh.fireplace; break;
            case PROP_DINING_TABLE:   pm = g_mesh.dining_table; break;
            case PROP_SHELF:          pm = g_mesh.shelf; break;
            case PROP_GUILD_DESK:     pm = g_mesh.guild_desk; break;
            case PROP_QUEST_BOARD:    pm = g_mesh.quest_board; break;
            case PROP_WEAPON_RACK:    pm = g_mesh.weapon_rack; break;
            case PROP_RUG:            pm = g_mesh.rug; break;
            case PROP_GIANT_CARROT:   pm = g_mesh.giant_carrot; break;
            case PROP_STANDING_STONE: pm = g_mesh.standing_stone; break;
            case PROP_AMBUSH_CART:    pm = g_mesh.ambush_cart; break;
            case PROP_LEAF_PUZZLE:    pm = g_mesh.leaf_puzzle; bob = 0.05f * sinf(g->sim_time * 2.4f + i); break;
            case PROP_HACK_NODE:      pm = g_mesh.hack_node; break;
            case PROP_WASP_HIVE:      pm = g_mesh.wasp_hive; break;
            case PROP_LAMIA_NEST:     pm = g_mesh.lamia_nest; break;
            case PROP_CW_WALL_ARC:    pm = g_mesh.cw_wall_arc[p->variant < 3 ? p->variant : 0]; break;
            case PROP_ARCH:           pm = g_mesh.arch; break;
            case PROP_PORTAL:         pm = g_mesh.portal; break;
            case PROP_ANIMAL_CAT:     pm = g_mesh.animal_cat;     bob = 0.04f * fabsf(sinf(g->sim_time * 2.4f + i)); yaw += 14.0f * sinf(g->sim_time * 0.7f + i); break;
            case PROP_ANIMAL_DOG:     pm = g_mesh.animal_dog;     bob = 0.05f * fabsf(sinf(g->sim_time * 3.2f + i)); yaw += 18.0f * sinf(g->sim_time * 0.9f + i); break;
            case PROP_ANIMAL_SHEEP:   pm = g_mesh.animal_sheep;   bob = 0.03f * fabsf(sinf(g->sim_time * 1.5f + i)); yaw += 10.0f * sinf(g->sim_time * 0.4f + i); break;
            case PROP_ANIMAL_CHICKEN: pm = g_mesh.animal_chicken; bob = 0.06f * fabsf(sinf(g->sim_time * 4.5f + i)); yaw += 28.0f * sinf(g->sim_time * 1.4f + i); break;
            case PROP_ANIMAL_DEER:    pm = g_mesh.animal_deer;    bob = 0.03f * fabsf(sinf(g->sim_time * 1.8f + i)); yaw += 12.0f * sinf(g->sim_time * 0.5f + i); break;
            case PROP_SPIDER_WEB:     pm = g_mesh.spider_web; break;
            case PROP_FORGE:          pm = (p->variant == 3) ? g_mesh.med_forge         : ((p->variant == 1) ? g_mesh.sp_forge         : g_mesh.forge); break;
            case PROP_BARREL_WEAP:    pm = g_mesh.barrel_weap; break;
            case PROP_BARREL_ARMOR:   pm = g_mesh.barrel_armor; break;
            case PROP_ANVIL:          pm = g_mesh.anvil; break;
            case PROP_HOUSE_COASTAL:  pm = (p->variant == 6) ? g_mesh.sw_house_coastal : ((p->variant == 4) ? g_mesh.des_house_coastal : ((p->variant == 3) ? g_mesh.med_house_coastal : ((p->variant == 2) ? g_mesh.on_house_coastal : ((p->variant == 1) ? g_mesh.sp_house_coastal : g_mesh.house_coastal)))); break;
            case PROP_HOUSE_CHALET:   pm = (p->variant == 6) ? g_mesh.sw_house_chalet  : ((p->variant == 4) ? g_mesh.des_house_chalet  : ((p->variant == 3) ? g_mesh.med_house_chalet  : ((p->variant == 2) ? g_mesh.on_house_chalet  : ((p->variant == 1) ? g_mesh.sp_house_chalet  : g_mesh.house_chalet)))); break;
            case PROP_TENT:           pm = g_mesh.tent; break;
            case PROP_THRONE:         pm = g_mesh.throne; break;
            case PROP_COFFIN:         pm = g_mesh.coffin; break;
            case PROP_CAGE:           pm = g_mesh.cage; break;
            case PROP_TORTURE_RACK:   pm = g_mesh.torture_rack; break;
            case PROP_STAIRS:         pm = g_mesh.stairs; break;
            case PROP_WOLF:           pm = g_mesh.wolf; bob = 0.04f * fabsf(sinf(g->sim_time * 3.5f + i)); break;
            case PROP_DOCK:           pm = g_mesh.dock; break;
            case PROP_CASTLE_WALL:    pm = g_mesh.castle_wall; break;
            case PROP_CASTLE_TOWER:   pm = g_mesh.castle_tower; break;
            case PROP_CASTLE_KEEP:    pm = (p->variant == 1) ? g_mesh.sp_castle_keep : g_mesh.castle_keep; break;
            case PROP_CASTLE_GATE:    pm = g_mesh.castle_gate; break;
            case PROP_SP_CLOCK_TOWER: pm = g_mesh.sp_clock_tower; break;
            case PROP_SP_GEAR_MONUMENT:
                pm = g_mesh.sp_gear_monument;
                if (smoke_left > 0 && d2 < 32.0f * 32.0f) {
                    smoke_left--;
                    float sph = fmodf(g->sim_time * 0.52f + (float)(i & 3) * 0.25f, 1.0f);
                    int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x, p->y + 5.15f + sph * 1.85f, p->z, 0.65f + sph * 0.45f, &g_smoke_spr[stg], false, 0);
                }
                break;
            case PROP_SP_STEAM_PIPE:
                pm = g_mesh.sp_steam_pipe;
                if (smoke_left > 0 && d2 < 32.0f * 32.0f) {
                    smoke_left--;
                    float sph = fmodf(g->sim_time * 0.55f + (float)(i & 3) * 0.31f, 1.0f);
                    int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x, p->y + 5.75f + sph * 1.75f, p->z, 0.58f + sph * 0.42f, &g_smoke_spr[stg], true, 0);
                }
                break;
            case PROP_SP_BOILER_TANK:
                pm = g_mesh.sp_boiler_tank;
                if (smoke_left > 0 && d2 < 32.0f * 32.0f) {
                    smoke_left--;
                    float sph = fmodf(g->sim_time * 0.46f + (float)(i & 3) * 0.22f, 1.0f);
                    int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x + 1.55f, p->y + 6.35f + sph * 1.95f, p->z, 0.62f + sph * 0.48f, &g_smoke_spr[stg], false, 0);
                }
                break;
            case PROP_ONSEN_POOL:
                pm = g_mesh.onsen_pool;
                if (smoke_left > 0 && d2 < 42.0f * 42.0f) {
                    smoke_left--;
                    /* Soft billowing hot-spring mineral steam rising into the crisp mountain air! */
                    for (int sp = 0; sp < 2; sp++) {
                        float sph = fmodf(g->sim_time * 0.34f + (float)sp * 0.50f + (float)(i & 3) * 0.17f, 1.0f);
                        int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                        float ox = ((sp == 0) ? -1.0f : 1.0f) + sinf(sph * 3.8f + sp) * 0.32f;
                        float oz = (sp == 0) ? -0.4f : 0.4f;
                        e3d_draw_billboard(g->e3d, p->x + ox, p->y + 0.95f + sph * 2.55f, p->z + oz,
                                           0.95f + sph * 0.85f, &g_smoke_spr[stg], (sp & 1) != 0, 0);
                    }
                }
                break;
            case PROP_ONSEN_TORII:    pm = g_mesh.onsen_torii; break;
            case PROP_HORSE:
                pm = g_mesh.horse[p->variant % 3];
                bob = 0.03f * fabsf(sinf(g->sim_time * 1.4f + (float)i));
                yaw += 6.0f * sinf(g->sim_time * 0.45f + (float)i);
                break;
            case PROP_MED_BANNER:     pm = g_mesh.med_banner; break;
            case PROP_MED_WELL:       pm = g_mesh.med_well; break;
            case PROP_TREE_APT:       pm = g_mesh.tree_apt; break;
            case PROP_OBELISK:        pm = g_mesh.obelisk; break;
            case PROP_PYRAMID:        pm = g_mesh.pyramid; break;
            case PROP_LAUNCHPAD:      pm = g_mesh.launchpad; break;
            case PROP_AIRLOCK:        pm = g_mesh.airlock; break;
            case PROP_BRIDGE:         pm = g_mesh.bridge; break;
            case PROP_ANIMAL_BIRD: {
                /* Gently circling / swooping bird overhead (or low flutter) in 3 biome variants! */
                float ang = g->sim_time * (0.45f + (float)(i & 3) * 0.12f) + (float)i * 1.37f;
                float orb = 4.2f + (float)(i & 3) * 1.4f;
                float bx = p->x + cosf(ang) * orb;
                float bz = p->z + sinf(ang) * orb;
                float by = p->y + 4.8f + (float)(i & 3) * 1.1f + 0.55f * sinf(g->sim_time * 3.2f + (float)i);
                float byaw = (ang + 1.5708f) * (180.0f / 3.1415926f);
                float flap = 0.82f + 0.28f * sinf(g->sim_time * 9.5f + (float)i);
                draw_mesh_at(g->e3d, g_mesh.animal_bird[p->variant % 3], bx, by, bz, byaw, 0.95f, flap, 0.95f, -1, E3D_NO_SHADOW);
                pm = NULL;
                break;
            }
            case PROP_ANIMAL_BAT: {
                /* Giant Gothic Vampire Bat swooping eerily in wide dark circles above Vampire Island! */
                float ang = g->sim_time * (0.55f + (float)(i & 3) * 0.10f) + (float)i * 1.91f;
                float orb = 7.5f + (float)(i & 3) * 2.2f;
                float bx = p->x + cosf(ang) * orb;
                float bz = p->z + sinf(ang) * orb;
                float by = p->y + 6.4f + (float)(i & 3) * 1.3f + 0.95f * sinf(g->sim_time * 2.8f + (float)i);
                float byaw = (ang + 1.5708f) * (180.0f / 3.1415926f);
                float flap = 0.72f + 0.42f * sinf(g->sim_time * 7.5f + (float)i);
                draw_mesh_at(g->e3d, g_mesh.animal_bat, bx, by, bz, byaw, 1.0f, flap, 1.0f, -1, E3D_NO_SHADOW);
                pm = NULL;
                break;
            }
            case PROP_TOMBSTONE:
                pm = (p->variant == 0) ? g_mesh.tombstone_loved : g_mesh.tombstone;
                break;
            case PROP_ANIMAL_CRAB: {
                /* Coastal Crab scuttling sideways back and forth along Seafoa & AI Island beaches! */
                float sc = sinf(g->sim_time * 1.6f + (float)i * 1.3f) * 1.15f;
                float yr = p->yaw * (3.1415926f / 180.0f);
                float cx = p->x - sinf(yr) * sc;
                float cz = p->z + cosf(yr) * sc;
                float cbob = 0.04f * fabsf(sinf(g->sim_time * 7.5f + (float)i));
                draw_mesh_at(g->e3d, g_mesh.animal_crab, cx, p->y + cbob, cz, p->yaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
                pm = NULL;
                break;
            }
            case PROP_ANIMAL_SEAGULL: {
                /* Coastal Seagull circling overhead above Seafoa & AI Island beaches & harbors! */
                float ang = g->sim_time * (0.48f + (float)(i & 3) * 0.11f) + (float)i * 1.63f;
                float orb = 5.4f + (float)(i & 3) * 1.8f;
                float gx = p->x + cosf(ang) * orb;
                float gz = p->z + sinf(ang) * orb;
                float gy = p->y + 5.6f + (float)(i & 3) * 1.2f + 0.65f * sinf(g->sim_time * 2.9f + (float)i);
                float gyaw = (ang + 1.5708f) * (180.0f / 3.1415926f);
                float flap = 0.78f + 0.32f * sinf(g->sim_time * 8.2f + (float)i);
                draw_mesh_at(g->e3d, g_mesh.animal_seagull, gx, gy, gz, gyaw, 1.0f, flap, 1.0f, -1, E3D_NO_SHADOW);
                pm = NULL;
                break;
            }
            case PROP_ROCKET: {
                float r_y = p->y + g->rocket_alt;
                float r_j = (g->rocket_state == 1) ? (sinf(g->sim_time * 55.0f) * 0.22f) : 0.0f;
                const e3d_mesh *rm = (g->rocket_state == 3 && g->rocket_timer > 4.5f) ? g_mesh.rocket_parts : g_mesh.rocket_full;
                draw_mesh_at(g->e3d, rm, p->x + r_j, r_y, p->z - r_j * 0.7f, p->yaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
                /* Huge gunpowder flame & smoke plume during Countdown & Aether Blastoff! */
                if (g->rocket_state == 1 || g->rocket_state == 2) {
                    int ff = ((int)(g->anim_frame >> 1)) & 3;
                    draw_mesh_at(g->e3d, g_mesh.flame_sheet[ff], p->x, r_y - 0.6f, p->z, g->sim_time * 180.0f, 2.8f, 3.6f, 2.8f, -1, E3D_DOUBLE_SIDED | E3D_UNLIT | E3D_NO_SHADOW);
                    for (int sp = 0; sp < 4; sp++) {
                        float sph = fmodf(g->sim_time * 1.4f + (float)sp * 0.25f, 1.0f);
                        int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                        float sx_o = cosf((float)sp * 1.57f + g->sim_time) * (1.2f + sph * 3.2f);
                        float sz_o = sinf((float)sp * 1.57f + g->sim_time) * (1.2f + sph * 3.2f);
                        e3d_draw_billboard(g->e3d, p->x + sx_o, r_y - 0.2f - sph * 2.5f + 1.4f, p->z + sz_o, 1.8f + sph * 2.4f, &g_smoke_spr[stg], (sp & 1) != 0, 0);
                    }
                } else if (g->rocket_state == 3) {
                    /* Welding sparks while Gnome Crew bolts the rocket back together! */
                    int ff = ((int)(g->anim_frame >> 2)) & 3;
                    draw_mesh_at(g->e3d, g_mesh.flame_sheet[ff], p->x + 1.3f, p->y + 2.4f, p->z + 1.1f, g->sim_time * 120.0f, 0.55f, 0.55f, 0.55f, -1, E3D_DOUBLE_SIDED | E3D_UNLIT | E3D_NO_SHADOW);
                }
                pm = NULL;
                break;
            }
            case PROP_STEAMPUNK_ENTRY:
                pm = g_mesh.steampunk_entry;
                if (smoke_left > 0 && d2 < 36.0f * 36.0f) {
                    smoke_left--;
                    /* Twin Steampunk Brass Roof Chimneys gently venting white steam puffs! */
                    float sph = fmodf(g->sim_time * 0.48f + (float)(i & 3) * 0.25f, 1.0f);
                    int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x - 2.25f, p->y + 6.85f + sph * 2.2f, p->z - 1.1f, 0.75f + sph * 0.55f, &g_smoke_spr[stg], false, 0);
                    float sph2 = fmodf(sph + 0.5f, 1.0f);
                    int stg2 = (sph2 < 0.36f) ? 0 : (sph2 < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x + 2.25f, p->y + 6.55f + sph2 * 2.1f, p->z - 1.1f, 0.70f + sph2 * 0.50f, &g_smoke_spr[stg2], true, 0);
                }
                break;
            case PROP_TICKET_BOOTH:   pm = g_mesh.ticket_booth; break;
            case PROP_BENCH:          pm = g_mesh.bench; break;
            case PROP_RAIL_TRACK:     pm = g_mesh.rail_track; break;
            case PROP_FERRY_BOAT: {
                /* Skip static moored boat if the live sailing ferry is right next to this dock! */
                if (g->sailing && dist2d(p->x, p->z, g->sail_bx, g->sail_bz) < 10.0f) { pm = NULL; break; }
                float wbob = 0.08f * sinf(g->sim_time * 2.2f + (float)i);
                float wroll = 2.6f * sinf(g->sim_time * 1.9f + (float)i);
                draw_mesh_rot(g->e3d, g_mesh.ferry_boat, p->x, p->y + wbob, p->z, p->yaw, wroll, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
                /* Draw Captain Barnacle (Ferryman) standing at the stern helm inside the moored boat! */
                float brad = p->yaw * (3.1415926f / 180.0f);
                float fx_b = p->x - cosf(brad) * 1.95f;
                float fz_b = p->z - sinf(brad) * 1.95f;
                draw_mesh_at(g->e3d, g_mesh.ferryman, fx_b, p->y + 0.88f + wbob, fz_b, p->yaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
                pm = NULL;
                break;
            }
        }
        float sx = 1.0f, sy = 1.0f, sz = 1.0f;
        /* Stretched single-mesh Continuous Curtain Walls (variant >= 2) & Single Arched '^' Bridges (radius > 3.5m)! */
        if (p->kind == PROP_CASTLE_WALL && p->variant >= 2) {
            sx = (float)p->variant * 0.5f;
        } else if (p->kind == PROP_BRIDGE && p->radius > 3.5f) {
            sx = p->radius / 3.05f;
            sy = 1.0f + ((p->radius > 20.0f) ? 0.65f : p->radius * 0.032f);
            sz = 1.15f;
        } else if (p->kind == PROP_TREE || p->kind == PROP_PINE || p->kind == PROP_PALM ||
            p->kind == PROP_CHERRY_TREE || p->kind == PROP_WILLOW_TREE ||
            p->kind == PROP_BUSH || p->kind == PROP_ROCK) {
            uint32_t hv = (uint32_t)((int)(p->x * 13.0f) * 73856093 ^ (int)(p->z * 17.0f) * 19349663);
            sx = 0.88f + (float)(hv & 31u) * (0.24f / 31.0f);
            sy = 0.86f + (float)((hv >> 5) & 31u) * (0.28f / 31.0f);
            sz = 0.88f + (float)((hv >> 10) & 31u) * (0.24f / 31.0f);
        }
        uint32_t pflags = (p->kind == PROP_SPIDER_WEB) ? (E3D_DOUBLE_SIDED | E3D_NO_SHADOW) :
                          (p->kind == PROP_CRYSTAL_LAMP ? (E3D_UNLIT | E3D_NO_SHADOW) : E3D_NO_SHADOW);
        draw_mesh_at(g->e3d, pm, p->x, p->y + bob, p->z, yaw, sx, sy, sz, col, pflags);

        /* Stamp solid foreground building core into the 32x18 Coarse Occluder Grid (strictly conservative!) */
        if (occ_enabled && pm && d2 < 75.0f * 75.0f) {
            float r_in = 0.0f, h_in = 0.0f;
            if (p->kind == PROP_COTTAGE || p->kind == PROP_HOUSE_COASTAL || p->kind == PROP_HOUSE_CHALET) { r_in = 2.0f; h_in = 2.9f; }
            else if (p->kind == PROP_COFFEE_SHOP || p->kind == PROP_GEN_SHOP || p->kind == PROP_BARN || p->kind == PROP_FORGE) { r_in = 2.4f; h_in = 3.4f; }
            else if (p->kind == PROP_TOWNHOME) { r_in = 2.2f; h_in = 5.2f; }
            else if (p->kind == PROP_INN_EXT)  { r_in = 2.8f; h_in = 5.2f; }
            else if (p->kind == PROP_GUILD_HALL) { r_in = 3.2f; h_in = 4.2f; }
            else if (p->kind == PROP_CASTLE_KEEP) { r_in = 4.5f; h_in = 6.4f; }
            else if (p->kind == PROP_SP_CLOCK_TOWER) { r_in = 1.7f; h_in = 9.8f; }
            else if (p->kind == PROP_SP_BOILER_TANK) { r_in = 1.6f; h_in = 5.4f; }
            else if (p->kind == PROP_CASTLE_WALL) {
                /* Stamp oriented curtain-wall span directly into 32x18 occluder grid! */
                float hl = (p->variant >= 2) ? (3.1f * (float)p->variant * 0.46f) : 2.7f;
                float wr = p->yaw * (3.1415926f / 180.0f);
                float wx_d = cosf(wr) * hl, wz_d = sinf(wr) * hl;
                float sx0, sy0, sd0, sx1, sy1, sd1, sx2, sy2, sd2, sx3, sy3, sd3;
                bool q0 = e3d_project_world(g->e3d, p->x - wx_d, p->y + 0.35f, p->z - wz_d, &sx0, &sy0, &sd0);
                bool q1 = e3d_project_world(g->e3d, p->x + wx_d, p->y + 0.35f, p->z + wz_d, &sx1, &sy1, &sd1);
                bool q2 = e3d_project_world(g->e3d, p->x - wx_d, p->y + 4.20f, p->z - wz_d, &sx2, &sy2, &sd2);
                bool q3 = e3d_project_world(g->e3d, p->x + wx_d, p->y + 4.20f, p->z + wz_d, &sx3, &sy3, &sd3);
                if (q0 && q1 && q2 && q3) {
                    float minx = (sx0 < sx1 ? sx0 : sx1), maxx = (sx0 > sx1 ? sx0 : sx1);
                    float miny = (sy2 > sy3 ? sy2 : sy3), maxy = (sy0 < sy1 ? sy0 : sy1);
                    float z_far = sd0; if (sd1 > z_far) z_far = sd1; if (sd2 > z_far) z_far = sd2; if (sd3 > z_far) z_far = sd3;
                    z_far += 1.4f;
                    int cx0 = (int)ceilf(minx * occ_sx), cx1 = (int)floorf(maxx * occ_sx) - 1;
                    int cy0 = (int)ceilf(miny * occ_sy), cy1 = (int)floorf(maxy * occ_sy) - 1;
                    if (cx0 < 0) cx0 = 0; if (cx1 >= OCC_W) cx1 = OCC_W - 1;
                    if (cy0 < 0) cy0 = 0; if (cy1 >= OCC_H) cy1 = OCC_H - 1;
                    for (int cy = cy0; cy <= cy1; cy++) {
                        float *row = &occ_z[cy * OCC_W];
                        for (int cx = cx0; cx <= cx1; cx++) {
                            if (z_far < row[cx]) row[cx] = z_far;
                        }
                    }
                }
            }
            if (r_in > 0.0f) {
                float sx0, sy0, sd0, sx1, sy1, sd1, sx2, sy2, sd2, sx3, sy3, sd3;
                bool q0 = e3d_project_world(g->e3d, p->x - crx * r_in, p->y + 0.35f, p->z - crz * r_in, &sx0, &sy0, &sd0);
                bool q1 = e3d_project_world(g->e3d, p->x + crx * r_in, p->y + 0.35f, p->z + crz * r_in, &sx1, &sy1, &sd1);
                bool q2 = e3d_project_world(g->e3d, p->x - crx * r_in, p->y + h_in,  p->z - crz * r_in, &sx2, &sy2, &sd2);
                bool q3 = e3d_project_world(g->e3d, p->x + crx * r_in, p->y + h_in,  p->z + crz * r_in, &sx3, &sy3, &sd3);
                if (q0 && q1 && q2 && q3) {
                    float minx = (sx0 > sx2 ? sx0 : sx2), maxx = (sx1 < sx3 ? sx1 : sx3);
                    if (minx > maxx) { float tmp = minx; minx = maxx; maxx = tmp; }
                    float miny = (sy2 > sy3 ? sy2 : sy3), maxy = (sy0 < sy1 ? sy0 : sy1);
                    float z_far = sd0; if (sd1 > z_far) z_far = sd1; if (sd2 > z_far) z_far = sd2; if (sd3 > z_far) z_far = sd3;
                    z_far += r_in + 0.8f;
                    int cx0 = (int)ceilf(minx * occ_sx), cx1 = (int)floorf(maxx * occ_sx) - 1;
                    int cy0 = (int)ceilf(miny * occ_sy), cy1 = (int)floorf(maxy * occ_sy) - 1;
                    if (cx0 < 0) cx0 = 0; if (cx1 >= OCC_W) cx1 = OCC_W - 1;
                    if (cy0 < 0) cy0 = 0; if (cy1 >= OCC_H) cy1 = OCC_H - 1;
                    for (int cy = cy0; cy <= cy1; cy++) {
                        float *row = &occ_z[cy * OCC_W];
                        for (int cx = cx0; cx <= cx1; cx++) {
                            if (z_far < row[cx]) row[cx] = z_far;
                        }
                    }
                }
            }
        }

        /* Lightweight Animated Flames (4-frame crossed vertex sheets swapped every 4 frames!)
         * + Single Camera-Facing Dithered Smoke Puffs (ESP32-P4 Fast Decision Rule!) */
        if (p->kind == PROP_CAMPFIRE || p->kind == PROP_FIREPLACE || p->kind == PROP_TORCH || p->kind == PROP_CANDLE ||
            p->kind == PROP_CAVE_ENTRANCE || p->kind == PROP_LANTERN || p->kind == PROP_ITEM_TORCH) {
            int ff = ((int)(g->anim_frame >> 2) + i) & 3;
            const e3d_mesh *fl = g_mesh.flame_sheet[ff];
            uint32_t fflg = E3D_DOUBLE_SIDED | E3D_UNLIT | E3D_NO_SHADOW;
            if (p->kind == PROP_FIREPLACE) {
                /* Crackling animated firebox flames + subtle smoke inside the stone hearth! */
                draw_mesh_at(g->e3d, fl, p->x, p->y + 0.34f, p->z + 0.14f, (float)((i * 41) % 90), 0.94f, 0.96f, 0.94f, -1, fflg);
                if (smoke_left > 0 && d2 < 24.0f * 24.0f) {
                    smoke_left--;
                    float phase = fmodf(g->sim_time * 0.45f + (float)(i & 7) * 0.13f, 1.0f);
                    int stg = (phase < 0.36f) ? 0 : (phase < 0.72f ? 1 : 2);
                    e3d_draw_billboard(g->e3d, p->x + sinf(phase * 4.0f) * 0.12f, p->y + 1.05f + phase * 1.15f, p->z + 0.16f,
                                       0.48f + phase * 0.25f, &g_smoke_spr[stg], false, 0);
                }
            } else if (p->kind == PROP_LANTERN) {
                /* Open-cage Street Lamp: static glowing flame inside (Steampunk gas-lamp uses its own globe!) */
                if (!village_lights_off && p->variant == 0 && d2 < 36.0f * 36.0f) {
                    draw_mesh_at(g->e3d, g_mesh.flame_sheet[0], p->x, p->y + 2.84f, p->z, (float)((i * 29) % 90), 0.50f, 0.58f, 0.50f, -1, fflg);
                }
            } else if (p->kind == PROP_ITEM_TORCH) {
                /* Glowing mini-spark above bobbing Torch item pickup so it's easy to spot in dark caves! */
                draw_mesh_at(g->e3d, fl, p->x, p->y + bob + 0.90f, p->z, yaw, 0.34f, 0.42f, 0.34f, -1, fflg);
            } else if (p->kind == PROP_CAMPFIRE) {
                draw_mesh_at(g->e3d, fl, p->x, p->y + 0.36f, p->z, (float)((i * 37) % 90), 1.08f, 1.05f, 1.08f, -1, fflg);
                if (smoke_left > 0 && d2 < 26.0f * 26.0f) {
                    smoke_left--;
                    /* 2 Single Camera-Facing Dithered Smoke Puffs rising gently above fire */
                    for (int sp = 0; sp < 2; sp++) {
                        float phase = fmodf(g->sim_time * 0.42f + (float)sp * 0.50f + (float)(i & 7) * 0.13f, 1.0f);
                        int stg = (phase < 0.36f) ? 0 : (phase < 0.72f ? 1 : 2);
                        float sway = sinf(phase * 4.5f + (float)i) * 0.28f;
                        float puff_h = 0.65f + phase * 0.55f;
                        e3d_draw_billboard(g->e3d, p->x + sway, p->y + 1.35f + phase * 2.15f, p->z + sway * 0.6f,
                                           puff_h, &g_smoke_spr[stg], (sp & 1) != 0, 0);
                    }
                }
            } else if (p->kind == PROP_TORCH) {
                draw_mesh_at(g->e3d, fl, p->x, p->y + 2.22f, p->z, (float)((i * 53) % 90), 0.56f, 0.64f, 0.56f, -1, fflg);
                if (smoke_left > 0 && d2 < 20.0f * 20.0f) {
                    smoke_left--;
                    float phase = fmodf(g->sim_time * 0.48f + (float)(i & 7) * 0.17f, 1.0f);
                    int stg = (phase < 0.36f) ? 0 : (phase < 0.72f ? 1 : 2);
                    float sway = sinf(phase * 4.0f + (float)i) * 0.16f;
                    e3d_draw_billboard(g->e3d, p->x + sway, p->y + 2.85f + phase * 1.45f, p->z,
                                       0.44f + phase * 0.35f, &g_smoke_spr[stg], (i & 1) != 0, 0);
                }
            } else if (p->kind == PROP_CANDLE) {
                draw_mesh_at(g->e3d, fl, p->x,         p->y + 0.60f, p->z,         0.0f, 0.20f, 0.26f, 0.20f, -1, fflg);
                draw_mesh_at(g->e3d, fl, p->x - 0.16f, p->y + 0.43f, p->z + 0.10f, 35.0f, 0.17f, 0.22f, 0.17f, -1, fflg);
                draw_mesh_at(g->e3d, fl, p->x + 0.15f, p->y + 0.51f, p->z - 0.09f, 70.0f, 0.18f, 0.24f, 0.18f, -1, fflg);
            } else if (p->kind == PROP_CAVE_ENTRANCE && d2 < 28.0f * 28.0f) {
                /* Animate the left timber-post torch on every Cave Entrance! */
                float cy = cosf(p->yaw * (3.1415926f / 180.0f));
                float sy2 = sinf(p->yaw * (3.1415926f / 180.0f));
                float tx_l = -1.43f, tz_l = 1.53f;
                float wx_t = p->x + tx_l * cy - tz_l * sy2;
                float wz_t = p->z + tx_l * sy2 + tz_l * cy;
                draw_mesh_at(g->e3d, fl, wx_t, p->y + 2.24f, wz_t, 0.0f, 0.48f, 0.55f, 0.48f, -1, fflg);
            }
        }
    }

    /* Elevated Timber & Rope Suspension Bridges connecting adjacent Silverleaf Giant Tree Apartments! */
    const int16_t *tree_apts = NULL;
    int ntree_apts = sp_pgrid_tree_apts(&tree_apts);
    if (ntree_apts >= 2 && g_mesh.tree_bridge) {
        float bmax_d2 = (big_d[dd] + 10.0f) * (big_d[dd] + 10.0f);
        for (int ta = 0; ta < ntree_apts; ta++) {
            const sp_prop_t *pa = &g->props[tree_apts[ta]];
            for (int tb = ta + 1; tb < ntree_apts; tb++) {
                const sp_prop_t *pb = &g->props[tree_apts[tb]];
                float bdx = pb->x - pa->x, bdz = pb->z - pa->z;
                float bd2 = bdx * bdx + bdz * bdz;
                if (bd2 < 10.5f * 10.5f || bd2 > 28.0f * 28.0f) continue;
                float mx = 0.5f * (pa->x + pb->x), mz = 0.5f * (pa->z + pb->z);
                float pdx = mx - g->px, pdz = mz - g->pz;
                if (pdx * pdx + pdz * pdz > bmax_d2) continue;
                float vx = mx - cam_x, vz = mz - cam_z;
                float fwd = vx * cfx + vz * cfz;
                if (fwd < -14.0f) continue;
                float bd = sqrtf(bd2);
                float span = bd - 7.8f;
                if (span < 2.2f) continue;
                float by = 0.5f * (pa->y + pb->y) + 6.95f; /* Links 2nd-story wrap balconies! */
                float byaw = atan2f(bdz, bdx) * (180.0f / 3.1415926f);
                draw_mesh_at(g->e3d, g_mesh.tree_bridge, mx, by, mz, byaw, span, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
            }
        }
    }

    /* Physical Enemy Loot Pouches & Dark Souls Death Corpse Pack! */
    for (int i = 0; i < SP_MAX_DROPS; i++) {
        sp_drop_t *d = &g->drops[i];
        if (!d->active) continue;
        float vx = d->x - cam_x, vz = d->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -4.0f || dist2d(d->x, d->z, g->px, g->pz) > ent_d[dd]) continue;
        float lbob = 0.06f * sinf(g->sim_time * 3.0f + (float)i);
        draw_mesh_at(g->e3d, g_mesh.loot_pouch, d->x, d->y + lbob, d->z, g->sim_time * 28.0f + (float)i * 35.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
    }
    if (same_drop_area(g, &g->death_pack)) {
        sp_drop_t *dp = &g->death_pack;
        if (halos_on && added_halos < max_prop_halos) {
            float pulse = 15.5f + 1.4f * sinf(g->sim_time * 4.5f);
            e3d_add_halo(g->e3d, dp->x, dp->y + 1.2f, dp->z, pulse, 0);
            added_halos++;
        }
        draw_mesh_at(g->e3d, g_mesh.death_pack, dp->x, dp->y, dp->z, g->sim_time * 18.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
    }

    /* Player's Pitched Outdoor Camp Tent */
    if (g->tent_pitched && g->zone == ZONE_ISLAND && !g->is_underground) {
        draw_mesh_at(g->e3d, g_mesh.tent, g->tent_x, g->tent_y, g->tent_z, g->pyaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
    }

    /* Live Sailing Ferry Boat + Captain Barnacle at the Helm (dock-to-dock ocean voyage!) */
    if (g->sailing) {
        float wbob  = 0.09f * sinf(g->sim_time * 3.1f);
        float wroll = 3.4f * sinf(g->sim_time * 2.4f);
        float wpitch = 1.8f * cosf(g->sim_time * 1.9f);
        draw_mesh_rot(g->e3d, g_mesh.ferry_boat, g->sail_bx, -0.04f + wbob, g->sail_bz,
                      g->sail_yaw, wroll, 0.0f, wpitch, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
        float srad = g->sail_yaw * (3.1415926f / 180.0f);
        float cap_x = g->sail_bx - cosf(srad) * 1.95f;
        float cap_z = g->sail_bz - sinf(srad) * 1.95f;
        draw_mesh_at(g->e3d, g_mesh.ferryman, cap_x, 0.84f + wbob, cap_z, g->sail_yaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
    }

    /* 2-Car Open-Top Steampunk Steam Cart Train + Conductor + Seated Passengers (incl. Player!) */
    if (g->has_train && g->train_state != 0) {
        float chug = (g->train_speed > 0.2f) ? (0.035f * sinf(g->sim_time * 18.0f)) : 0.0f;
        /* Car 1: Lead Open-Top Steam-Powered Cart */
        draw_mesh_at(g->e3d, g_mesh.train_loco, g->train_x, chug, g->train_z, 0.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
        /* Car 2: Coupled Open-Top Passenger Bench Cart */
        draw_mesh_at(g->e3d, g_mesh.train_car, g->train_x - 5.65f, chug, g->train_z, 0.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
        /* Brass-Goggled Conductor/Engineer ALWAYS remains aboard Car 1! */
        draw_mesh_at(g->e3d, g_mesh.conductor, g->train_x + 0.32f, 0.60f + chug, g->train_z, 0.0f, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
        /* Rhythmic Steam Puffs billowing from Car 1's Brass Smokestack! */
        float puff_rate = (g->train_speed > 1.0f) ? 1.45f : 0.55f;
        for (int sp = 0; sp < 2; sp++) {
            float sph = fmodf(g->sim_time * puff_rate + (float)sp * 0.50f, 1.0f);
            int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
            float drift = -sph * (0.45f + g->train_speed * 0.22f);
            e3d_draw_billboard(g->e3d, g->train_x + 1.78f + drift, 3.15f + sph * 2.15f, g->train_z,
                               0.62f + sph * 0.65f, &g_smoke_spr[stg], (sp & 1) != 0, 0);
        }
        /* Seated NPC Commuters visible inside the open-top carts! */
        static const float seat_off[4][3] = {
            { -1.35f, -0.78f,  90.0f }, /* Car 1 North bench */
            { -1.35f,  0.78f, 270.0f }, /* Car 1 South bench */
            { -4.60f, -0.78f,  90.0f }, /* Car 2 North bench */
            { -6.55f,  0.78f, 270.0f }, /* Car 2 South bench */
        };
        int pi = 0;
        for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS && pi < 4; i++) {
            sp_npc_t *n = &g->npcs[i];
            if (n->zone != ZONE_ISLAND || n->role_id != 4) continue;
            if (g->train_pass_mask & (1u << pi)) {
                const e3d_mesh *nm = (n->model_id < 6) ? g_mesh.hero_cls[n->model_id] : g_mesh.npc_cls[(n->model_id - 6) % 6];
                draw_mesh_at(g->e3d, nm, g->train_x + seat_off[pi][0], 0.72f + chug, g->train_z + seat_off[pi][1],
                             seat_off[pi][2], 1.0f, 0.80f, 1.0f, -1, E3D_NO_SHADOW);
            }
            pi++;
        }
        /* Seated Local Player Hero clearly visible sitting in open-top Car 2 as the train pulls into the dark tunnel! */
        if (g->player_on_train) {
            int pcls_t = ((int)g->hero_class >= 0 && (int)g->hero_class < CLASS_COUNT) ? (int)g->hero_class : 0;
            draw_mesh_at(g->e3d, g_mesh.hero_unarmed[pcls_t], g->train_x - 4.75f, 0.74f + chug, g->train_z + 0.76f,
                         270.0f, 1.0f, 0.80f, 1.0f, -1, E3D_NO_SHADOW);
        }
    }

    /* Named Island Community NPCs (Daily/Nocturnal Schedules: Walk Home, Sleep Indoors, or Pitch Outdoor Tent!) */
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        if (n->sched_state == 2 || n->sched_state == 5) continue; /* Sleeping indoors / on other floor, or provoked */
        float vx = n->x - cam_x, vz = n->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -4.0f || dist2d(n->x, n->z, g->px, g->pz) > ent_d[dd]) continue;
        if (fabsf(vx * crx + vz * crz) > fwd * 1.05f + 5.0f) continue;
        if (n->sched_state == 3) {
            /* Outdoor traveler pitched a canvas Camp Tent for the night! */
            draw_mesh_at(g->e3d, g_mesh.tent, n->x, n->y, n->z, n->yaw, 1.0f, 1.0f, 1.0f, -1, E3D_NO_SHADOW);
            continue;
        }
        float sy = n->sitting ? 0.80f : 1.0f;
        float nbob = (n->sched_state == 1 || n->sched_state == 4) ? (0.06f * fabsf(sinf(n->walk_phase))) : 0.0f;
        const e3d_mesh *nm = (n->model_id == 12) ? g_mesh.vampire :
                             (n->model_id == 13) ? g_mesh.zombie_npc :
                             (n->model_id == 14) ? g_mesh.geisha :
                             (n->model_id == 15) ? g_mesh.jp_man :
                             (n->model_id == 16) ? g_mesh.baron :
                             (n->model_id == 17) ? g_mesh.knight :
                             (n->model_id == 18) ? g_mesh.elf_girl :
                             (n->model_id == 19) ? g_mesh.elf_boy :
                             (n->model_id == 20) ? g_mesh.fairy_girl :
                             (n->model_id == 21) ? g_mesh.fairy_boy :
                             (n->model_id == 22) ? g_mesh.lamia_woman :
                             (n->model_id == 23) ? g_mesh.lamia_man :
                             (n->model_id == 24) ? g_mesh.gnome :
                             (n->model_id == 25) ? g_mesh.bunny_girl :
                             (n->model_id < 6)   ? g_mesh.hero_cls[n->model_id] :
                                                   g_mesh.npc_cls[(n->model_id - 6) % 6];
        uint32_t nflg = (n->model_id == 25 || n->model_id == 18 || n->model_id == 19 || n->model_id == 22 || n->model_id == 23) ? (E3D_NO_SHADOW | E3D_DOUBLE_SIDED) : E3D_NO_SHADOW;
        draw_mesh_at(g->e3d, nm, n->x, n->y + nbob, n->z, n->yaw, 1.0f, sy, 1.0f, -1, nflg);
    }

    /* Local Player Avatar (Smooth 4-phase stride & bounce in 3rd-Person; Shoulder-Pivoted FP Weapon in 1st-Person!) */
    float psy = (g->sit_timer > 0.0f) ? 0.80f : (g->sneaking ? 0.72f : 1.0f);
    int pcls = ((int)g->hero_class >= 0 && (int)g->hero_class < CLASS_COUNT) ? (int)g->hero_class : 0;
    bool using_katana = (g->has_katana && g->equip_katana);
    if (!g->first_person && !g->player_on_train && g->rocket_cam_mode == 0) {
        const e3d_mesh *pmesh = pick_hero_mesh(pcls, g->atk_anim, g->atk_combo, g->is_moving, g->walk_phase, g->weapon_armed && !using_katana);
        float step_bounce = g->is_moving ? ((g->sprinting ? 0.11f : 0.065f) * fabsf(sinf(g->walk_phase))) : 0.0f;
        float lean = g->is_moving ? (g->sprinting ? -10.0f : (g->sneaking ? -8.0f : -4.0f)) : 0.0f;
        draw_mesh_rot(g->e3d, pmesh, g->px, g->py + step_bounce, g->pz, g->pyaw, 0.0f, 0.0f, lean, 1.0f, psy, 1.0f, -1, (pcls == CLASS_WITCH) ? (E3D_NO_SHADOW | E3D_DOUBLE_SIDED) : E3D_NO_SHADOW);
        if (using_katana && g->weapon_armed) {
            float prad = g->pyaw * (3.1415926f / 180.0f);
            float pfx = cosf(prad), pfz = sinf(prad);
            float prx = -pfz, prz = pfx;
            float sw_deg = (g->atk_anim > 0.0f) ? (88.0f * sinf((1.0f - g->atk_anim / 0.34f) * 3.1415926f)) : 0.0f;
            draw_mesh_rot(g->e3d, g_mesh.katana_3p,
                          g->px + pfx * 0.42f + prx * 0.46f, g->py + 1.02f * psy + step_bounce, g->pz + pfz * 0.42f + prz * 0.46f,
                          g->pyaw, 22.0f + sw_deg * 0.8f, -12.0f - sw_deg * 0.5f, -32.0f - sw_deg * 0.4f,
                          0.95f, 0.95f, 0.95f, -1, E3D_NO_SHADOW);
        }
    } else if (g->first_person && !g->player_on_train && g->train_ride_cam == 0 && g->rocket_cam_mode == 0 && (g->weapon_armed || g->atk_anim > 0.0f)) {
        /* First-Person Shoulder-Pivoted Viewmodels:
         * - Swords, Katana & Staffs poke cleanly up-left diagonally (~25 deg) in right foreground without blocking center!
         * - Smooth shoulder-pivot arc sweeps the actual 3D blade across view (matching swoosh SFX, zero C-swish!)
         * - Martial/Boxer twin fists bob rhythmically in guard and jab/cross smoothly forward! */
        float sway_r = g->is_moving ? (0.032f * cosf(g->walk_phase)) : (0.008f * sinf(g->sim_time * 1.9f));
        float sway_y = g->is_moving ? (0.032f * fabsf(sinf(g->walk_phase))) : (0.014f * sinf(g->sim_time * 2.4f));
        float dur = using_katana ? 0.34f : ((pcls == CLASS_BOXER) ? 0.28f : 0.42f);
        float st = (g->atk_anim > 0.0f) ? (1.0f - g->atk_anim / dur) : 0.0f;
        if (st < 0.0f) st = 0.0f; else if (st > 1.0f) st = 1.0f;

        if (!using_katana && pcls == CLASS_BOXER) {
            /* Twin Bobbing Martial Fists in Foreground Guard -> Smooth Alternating Jab / Cross! */
            float guard_bob = 0.032f * sinf(g->sim_time * 3.6f) + (g->is_moving ? 0.040f * sinf(g->walk_phase) : 0.0f);
            float punch_p = (g->atk_anim > 0.0f) ? sinf(st * 3.1415926f) : 0.0f;
            float l_p = ((g->atk_combo & 1) == 0) ? punch_p : 0.0f;
            float r_p = ((g->atk_combo & 1) == 1) ? punch_p : 0.0f;

            float l_fwd = 0.92f + l_p * 0.52f;
            float l_rgt = -0.34f + l_p * 0.18f + sway_r * 0.5f;
            float l_up  = -0.26f + guard_bob + l_p * 0.10f;
            draw_mesh_rot(g->e3d, g_mesh.fp_weapon[pcls],
                          cam->pos[0] + f3x * l_fwd + crx * l_rgt + u3x * l_up,
                          cam->pos[1] + f3y * l_fwd + u3y * l_up,
                          cam->pos[2] + f3z * l_fwd + crz * l_rgt + u3z * l_up,
                          g->cam_yaw, -12.0f - l_p * 24.0f, 16.0f - l_p * 12.0f, cam->pitch - 10.0f - l_p * 8.0f,
                          0.78f, 0.78f, 0.78f, -1, E3D_NO_SHADOW);

            float r_fwd = 0.92f + r_p * 0.52f;
            float r_rgt =  0.34f - r_p * 0.18f + sway_r * 0.5f;
            float r_up  = -0.26f - guard_bob + r_p * 0.10f;
            draw_mesh_rot(g->e3d, g_mesh.fp_weapon[pcls],
                          cam->pos[0] + f3x * r_fwd + crx * r_rgt + u3x * r_up,
                          cam->pos[1] + f3y * r_fwd + u3y * r_up,
                          cam->pos[2] + f3z * r_fwd + crz * r_rgt + u3z * r_up,
                          g->cam_yaw,  12.0f + r_p * 24.0f, -16.0f + r_p * 12.0f, cam->pitch - 10.0f - r_p * 8.0f,
                          0.78f, 0.78f, 0.78f, -1, E3D_NO_SHADOW);
        } else if (!using_katana && pcls == CLASS_RANGER) {
            /* Curved Recurve Bow + Arrow Tip framed clearly in right foreground -> Draw & Recoil! */
            float draw_k = (g->atk_anim > 0.0f) ? ((st < 0.35f) ? -(st / 0.35f) : (1.0f - (st - 0.35f) / 0.65f)) : 0.0f;
            float fwd = 1.00f + draw_k * 0.08f;
            float rgt = 0.34f + sway_r;
            float up  = -0.22f + sway_y + (draw_k > 0.0f ? draw_k * 0.05f : 0.0f);
            float kick_p = (draw_k > 0.0f) ? draw_k * 16.0f : (draw_k * 8.0f);
            draw_mesh_rot(g->e3d, g_mesh.fp_weapon[pcls],
                          cam->pos[0] + f3x * fwd + crx * rgt + u3x * up,
                          cam->pos[1] + f3y * fwd + u3y * up,
                          cam->pos[2] + f3z * fwd + crz * rgt + u3z * up,
                          g->cam_yaw, 14.0f, -14.0f, cam->pitch + kick_p, 0.72f, 0.72f, 0.72f, -1, E3D_NO_SHADOW);
        } else if (!using_katana && pcls == CLASS_GADGETEER) {
            /* Chunky Brass Wrench-Blaster poking up from bottom-right -> Crisp Recoil Kick! */
            float kick = (g->atk_anim > 0.0f) ? sinf(st * 3.1415926f) : 0.0f;
            float fwd = 0.96f - kick * 0.12f;
            float rgt = 0.38f + sway_r;
            float up  = -0.32f + sway_y + kick * 0.06f;
            draw_mesh_rot(g->e3d, g_mesh.fp_weapon[pcls],
                          cam->pos[0] + f3x * fwd + crx * rgt + u3x * up,
                          cam->pos[1] + f3y * fwd + u3y * up,
                          cam->pos[2] + f3z * fwd + crz * rgt + u3z * up,
                          g->cam_yaw, 18.0f, -18.0f, cam->pitch - 10.0f + kick * 24.0f, 0.78f, 0.78f, 0.78f, -1, E3D_NO_SHADOW);
        } else {
            /* Fighter Greatsword, Curved Katana, Paladin Broadsword, Archmage Staff & Priestess Staff:
             * Tracks Up/Down Look pitch smoothly and sweeps cleanly across the viewport on swing! */
            bool is_staff = (!using_katana && (pcls == CLASS_ARCHMAGE || pcls == CLASS_PRIEST || pcls == CLASS_WITCH));
            float fwd = 1.04f, rgt = 0.46f, wy_off = -0.68f;
            float roll_ax = is_staff ? 18.0f : 20.0f;
            float pitch_az = is_staff ? -14.0f : -16.0f;
            float yaw_ay = -12.0f;

            if (g->atk_anim > 0.0f) {
                if (is_staff) {
                    float cast = sinf(st * 3.1415926f);
                    fwd     += cast * 0.26f;
                    rgt     -= cast * 0.14f;
                    wy_off  += cast * 0.14f;
                    pitch_az -= cast * 38.0f;
                    roll_ax  += cast * 12.0f;
                } else {
                    float slash = 0.0f;
                    if (st < 0.18f) {
                        float u = st / 0.18f;
                        rgt     += u * 0.06f;
                        wy_off  += u * 0.10f;
                        roll_ax -= u * 14.0f;
                        pitch_az += u * 12.0f;
                    } else if (st < 0.68f) {
                        float u = (st - 0.18f) / 0.50f;
                        slash = u * u * (3.0f - 2.0f * u);
                        rgt     = 0.52f - slash * 0.80f;
                        fwd     = 1.04f + sinf(slash * 3.1415926f) * 0.22f;
                        wy_off  = -0.58f - slash * 0.06f;
                        roll_ax = 6.0f + slash * 96.0f;
                        pitch_az = -4.0f - sinf(slash * 3.1415926f) * 44.0f;
                        yaw_ay  = -12.0f - slash * 30.0f;
                    } else {
                        float u = (st - 0.68f) / 0.32f;
                        float rec = u * u * (3.0f - 2.0f * u);
                        rgt     = -0.28f + rec * (0.46f + 0.28f);
                        wy_off  = -0.68f;
                        roll_ax = 102.0f - rec * (102.0f - 20.0f);
                        pitch_az = -4.0f - rec * 12.0f;
                        yaw_ay  = -42.0f + rec * 30.0f;
                    }
                }
            }
            float up = wy_off + sway_y;
            draw_mesh_rot(g->e3d, using_katana ? g_mesh.fp_katana : g_mesh.fp_weapon[pcls],
                          cam->pos[0] + f3x * fwd + crx * (rgt + sway_r) + u3x * up,
                          cam->pos[1] + f3y * fwd + u3y * up,
                          cam->pos[2] + f3z * fwd + crz * (rgt + sway_r) + u3z * up,
                          g->cam_yaw, roll_ax, yaw_ay, cam->pitch + pitch_az, 0.84f, 0.84f, 0.84f, -1, E3D_NO_SHADOW);
            if (!using_katana && pcls == CLASS_PALADIN && !g->torch_lit) {
                float sfwd = 0.94f, srgt = -0.44f + sway_r * 0.4f, sup = -0.36f - sway_y * 0.5f;
                draw_mesh_rot(g->e3d, g_mesh.fp_weapon_act[pcls],
                              cam->pos[0] + f3x * sfwd + crx * srgt + u3x * sup,
                              cam->pos[1] + f3y * sfwd + u3y * sup,
                              cam->pos[2] + f3z * sfwd + crz * srgt + u3z * sup,
                              g->cam_yaw, -10.0f, 34.0f, cam->pitch - 8.0f, 0.75f, 0.75f, 0.75f, -1, E3D_NO_SHADOW);
            }
        }
    }
    /* Handheld Lit Torch in Hero's off-hand (tracks Up/Down pitch in First-Person!) */
    if (g->torch_lit && g->train_ride_cam == 0) {
        float tx, ty, tz, tyaw;
        if (g->first_person) {
            float bob = (g->is_moving && g->on_ground) ? (0.035f * sinf(g->walk_phase * 2.0f + 1.5f)) : 0.0f;
            float tup = -0.82f + bob;
            tx = cam->pos[0] + f3x * 1.10f - crx * 0.50f + u3x * tup;
            ty = cam->pos[1] + f3y * 1.10f + u3y * tup;
            tz = cam->pos[2] + f3z * 1.10f - crz * 0.50f + u3z * tup;
            tyaw = g->cam_yaw;
        } else {
            float prad = g->pyaw * (3.1415926f / 180.0f);
            float pfx = cosf(prad), pfz = sinf(prad);
            float plx = pfz, plz = -pfx; /* left hand side */
            tx = g->px + pfx * 0.42f + plx * 0.56f;
            ty = g->py + 1.08f * psy;
            tz = g->pz + pfz * 0.42f + plz * 0.56f;
            tyaw = g->pyaw;
        }
        int ff = (int)(g->anim_frame >> 2) & 3;
        draw_mesh_at(g->e3d, g_mesh.item_torch, tx, ty, tz, tyaw, 0.90f, 0.90f, 0.90f, -1, E3D_NO_SHADOW);
        draw_mesh_at(g->e3d, g_mesh.flame_sheet[ff], tx, ty + 0.82f, tz, tyaw, 0.42f, 0.50f, 0.42f, -1, E3D_DOUBLE_SIDED | E3D_UNLIT | E3D_NO_SHADOW);
        if (!g->first_person) {
            float sph = fmodf(g->sim_time * 0.55f, 1.0f);
            int stg = (sph < 0.36f) ? 0 : (sph < 0.72f ? 1 : 2);
            e3d_draw_billboard(g->e3d, tx + sinf(sph * 4.0f) * 0.12f, ty + 1.38f + sph * 1.15f, tz, 0.34f + sph * 0.25f, &g_smoke_spr[stg], false, 0);
        }
    }

    /* Active AI Party Followers (Articulated walking legs + 2-stage weapon swings!) */
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        sp_follower_t *f = &g->followers[i];
        if (!f->active) continue;
        float fdx = f->x - f->prev_x, fdz = f->z - f->prev_z;
        float fdist = sqrtf(fdx * fdx + fdz * fdz);
        bool fmov = (fdist > 0.015f);
        if (fmov) f->walk_phase += fdist * 2.6f;
        f->prev_x = f->x; f->prev_z = f->z;
        int fcls = ((int)f->hero_class >= 0 && (int)f->hero_class < CLASS_COUNT) ? (int)f->hero_class : 0;
        const e3d_mesh *fm = pick_hero_mesh(fcls, f->atk_anim, (uint8_t)(g->anim_frame >> 3), fmov, f->walk_phase, true);
        float fsy = (f->ko_timer > 0.0f) ? 0.55f : 1.0f;
        float fbounce = fmov ? (0.06f * fabsf(sinf(f->walk_phase))) : 0.0f;
        int32_t fcol = (f->hit_flash > 0.0f) ? 0xFF8888 : -1;
        draw_mesh_at(g->e3d, fm, f->x, f->y + fbounce, f->z, f->yaw, 1.0f, fsy, 1.0f, fcol, E3D_NO_SHADOW);
    }

    /* Remote LAN Party Players & Host-Synced AI (Pi-Winter walks with 4-phase stride & throws combo punches!) */
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        sp_peer_t *pr = &g->peers[i];
        if (!pr->active || i == g->my_slot || pr->zone != (uint8_t)g->zone) continue;
        if (g->zone == ZONE_ISLAND) pr->y = sp_world_height_at(g, pr->x, pr->z);
        float pdx = pr->x - pr->prev_x, pdz = pr->z - pr->prev_z;
        float pdist = sqrtf(pdx * pdx + pdz * pdz);
        bool pmov = (pdist > 0.012f && pdist < 5.0f);
        if (pmov) pr->walk_phase += pdist * 2.6f;
        pr->prev_x = pr->x; pr->prev_z = pr->z;
        int rcls = (pr->hero_class < CLASS_COUNT) ? pr->hero_class : 0;
        const e3d_mesh *rm = pick_hero_mesh(rcls, pr->atk_anim ? 0.14f : 0.0f, (uint8_t)(g->anim_frame >> 3), pmov, pr->walk_phase, true);
        float rbounce = pmov ? (0.06f * fabsf(sinf(pr->walk_phase))) : 0.0f;
        draw_mesh_at(g->e3d, rm, pr->x, pr->y + rbounce, pr->z, pr->yaw, 1, 1, 1, -1, E3D_NO_SHADOW);
    }

    /* Enemies (Frustum Culled! Animated 8-Legged Spiders + Textured Merfolk + Desert Lamia Reskin!) */
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        float edx = e->x - e->prev_x, edz = e->z - e->prev_z;
        float edist = sqrtf(edx * edx + edz * edz);
        bool emov = (edist > 0.004f && edist < 5.0f);
        if (emov) e->walk_phase += edist * 4.8f;
        e->prev_x = e->x; e->prev_z = e->z;

        float vx = e->x - cam_x, vz = e->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -4.0f || dist2d(e->x, e->z, g->px, g->pz) > ent_d[dd]) continue;
        if (fabsf(vx * crx + vz * crz) > fwd * 1.35f + 6.0f) continue;
        const e3d_mesh *em = g_mesh.slime;
        int32_t col = (e->hit_flash > 0.0f) ? 0xFFFFFF : -1;
        bool is_lamia = (e->kind >= EN_MERMAN && e->kind <= EN_MERFOLK_BOSS) && sp_world_is_desert_at(g, e->x, e->z);
        float ey_bob = 0.0f;
        float eyaw_add = 0.0f;
        switch (e->kind) {
            case EN_SLIME_GREEN:  em = g_mesh.slime; break;
            case EN_SLIME_BLUE:   em = g_mesh.slime; if (col < 0) col = 0x52A8F0; break;
            case EN_SKEL_SWORD:   em = g_mesh.skel_sword; break;
            case EN_SKEL_ARCHER:  em = g_mesh.skel_archer; break;
            case EN_SKEL_MAGE:    em = g_mesh.skel_mage; break;
            case EN_SKEL_BIG:     em = g_mesh.skel_big; break;
            case EN_MIMIC:        em = (e->state == 4) ? g_mesh.mimic_closed : g_mesh.mimic_open; break;
            case EN_DK_SWORD:     em = g_mesh.dk_sword; break;
            case EN_DK_XBOW:      em = g_mesh.dk_xbow; break;
            case EN_DK_CAPTAIN:   em = g_mesh.dk_captain; break;
            case EN_DREAD_LANCER: em = (e->state == 1 || e->state == 2) ? g_mesh.dread_lancer_charge : g_mesh.dread_lancer; break;
            case EN_SPIDER:
            case EN_SPIDER_MB:
            case EN_SPIDER_BOSS: {
                int st = (e->kind == EN_SPIDER_BOSS) ? 2 : (e->kind == EN_SPIDER_MB ? 1 : 0);
                float sp = sinf(e->walk_phase);
                if (emov || e->atk_cd > 0.85f) {
                    if (sp > 0.25f)       em = g_mesh.spider_w1[st];
                    else if (sp < -0.25f) em = g_mesh.spider_w2[st];
                    else                  em = (st == 2) ? g_mesh.spider_boss : (st == 1 ? g_mesh.spider_mb : g_mesh.spider);
                    ey_bob = 0.045f * fabsf(sp);
                } else {
                    em = (st == 2) ? g_mesh.spider_boss : (st == 1 ? g_mesh.spider_mb : g_mesh.spider);
                }
                break;
            }
            case EN_MERMAN:       em = is_lamia ? g_mesh.lamia_m    : g_mesh.merman; break;
            case EN_MERWOMAN:     em = is_lamia ? g_mesh.lamia_f    : g_mesh.merwoman; break;
            case EN_MERFOLK_MB:   em = is_lamia ? g_mesh.lamia_mb   : g_mesh.merfolk_mb; break;
            case EN_MERFOLK_BOSS: em = is_lamia ? g_mesh.lamia_boss : g_mesh.merfolk_boss; break;
            case EN_VAMPIRE:      em = g_mesh.vampire; break;
            case EN_ZOMBIE:       em = g_mesh.zombie_npc; break;
            case EN_WEREWOLF:     em = g_mesh.werewolf; ey_bob = 0.08f * fabsf(sinf(g->sim_time * 6.5f + (float)i)); break;
            case EN_GOBLIN:       em = g_mesh.goblin;   ey_bob = 0.06f * fabsf(sinf(g->sim_time * 7.2f + (float)i)); break;
            case EN_FERAL_ZOMBIE: em = g_mesh.feral_zombie; eyaw_add = 7.0f * sinf(g->sim_time * 2.8f + (float)i); break;
            case EN_BIG_BAD:      em = g_mesh.big_bad; ey_bob = 0.22f * sinf(g->sim_time * 2.4f); break;
            case EN_GIANT_WASP:   em = g_mesh.giant_wasp;   ey_bob = 0.35f + 0.22f * sinf(g->sim_time * 11.0f + (float)i); break;
            case EN_WOOD_DRYAD:   em = g_mesh.wood_dryad;   ey_bob = 0.14f * sinf(g->sim_time * 2.6f + (float)i); break;
            case EN_HORNED_BUNNY: em = g_mesh.horned_bunny; ey_bob = 0.28f * fabsf(sinf(g->sim_time * 7.5f + (float)i)); break;
            case EN_WOLF_KOBOLD:  em = g_mesh.wolf_kobold;  ey_bob = 0.08f * fabsf(sinf(g->sim_time * 6.2f + (float)i)); break;
            case EN_LAMIA_WILD:   em = e->is_boss ? g_mesh.lamia_boss : g_mesh.lamia_f; eyaw_add = 10.0f * sinf(g->sim_time * 4.4f + (float)i); break;
        }
        if (e->kind >= EN_MERMAN && e->kind <= EN_MERFOLK_BOSS) {
            if (is_lamia) {
                eyaw_add = 9.0f * sinf(g->sim_time * 4.2f + (float)i); /* Sinuous serpent slither! */
            } else {
                ey_bob = 0.12f * sinf(g->sim_time * 3.0f + (float)i);
            }
        }
        float ey = (e->kind >= EN_MERMAN && e->kind <= EN_MERFOLK_BOSS && !is_lamia && e->y < -0.10f) ? -0.10f : e->y;
        /* Giant Forest Map Boss scale (1.85x!) for any non-intrinsic boss creature spawned with is_boss=true! */
        float esc = (e->is_boss && e->kind != EN_DREAD_LANCER && e->kind != EN_SPIDER_BOSS &&
                     e->kind != EN_MERFOLK_BOSS && e->kind != EN_VAMPIRE && e->kind != EN_SKEL_BIG && e->kind != EN_BIG_BAD) ? 1.85f : 1.0f;
        draw_mesh_at(g->e3d, em, e->x, ey + ey_bob, e->z, e->yaw + eyaw_add, esc, esc, esc, col, E3D_NO_SHADOW);
    }

    /* Projectiles & Class-Unique 24x24 Animated Magic / Slash Sprites! */
    int mf = (int)(g->anim_frame >> 2) & 1;
    for (int i = 0; i < SP_MAX_PROJ; i++) {
        sp_proj_t *p = &g->projs[i];
        if (!p->active) continue;
        int st = (p->style < CLASS_COUNT) ? (int)p->style : 1;
        if (p->kind == 0) {
            draw_mesh_rot(g->e3d, g_mesh.arrow_3d, p->x, p->y, p->z, p->yaw, 0.0f, 0.0f, p->pitch, 1, 1, 1, -1, E3D_NO_SHADOW);
            if (p->from_player && st == CLASS_RANGER) {
                e3d_draw_billboard(g->e3d, p->x, p->y, p->z, 0.82f, &g_magic_spr[CLASS_RANGER][mf], false, 0);
            }
        }
        else if (p->kind == 1) draw_mesh_at(g->e3d, g_mesh.magic_bolt, p->x, p->y, p->z, 0, 1, 1, 1, -1, E3D_UNLIT | E3D_NO_SHADOW);
        else if (p->kind == 4) draw_mesh_at(g->e3d, g_mesh.venom_spit, p->x, p->y, p->z, 0, 1, 1, 1, -1, E3D_UNLIT | E3D_NO_SHADOW);
        else if (p->kind == 2) {
            /* Bespoke animated RGB565 Class Magic Sprite (Archmage Arcane Star / Priestess Sun-Cross / Gadgeteer Plasma Cog!) */
            e3d_draw_billboard(g->e3d, p->x, p->y, p->z, 1.18f, &g_magic_spr[st][mf], false, 0);
        }
        else if (p->kind == 5) {
            /* Bespoke animated Melee Slash / Aegis Shield / Boxer Sonic Burst Sprite! */
            e3d_draw_billboard(g->e3d, p->x, p->y, p->z, 1.32f, &g_magic_spr[st][mf], false, 0);
        }
        else if (p->kind == 3) draw_mesh_at(g->e3d, g_mesh.shock_ring, p->x, p->y, p->z, 0, p->radius, 1, p->radius, -1, E3D_UNLIT | E3D_NO_SHADOW);
    }

    e3d_end(g->e3d);
}

static void compute_surface_dims(int disp_w, int disp_h, bool perf_surf,
                                 int *out_w, int *out_h, int *out_scale) {
    if (perf_surf) {
        if (disp_w >= 1200 && disp_h >= 700)      { *out_w = 768; *out_h = 432; }
        else if (disp_w >= 960 && disp_h >= 560)  { *out_w = 768; *out_h = 450; }
        else if (disp_w >= 760 && disp_h >= 440)  { *out_w = 640; *out_h = 384; }
        else { *out_w = ((disp_w * 3 / 4) & ~15); *out_h = ((disp_h * 3 / 4) & ~1); }
        if (*out_w < 320) *out_w = 320;
        if (*out_h < 240) *out_h = 240;
        *out_scale = PAPP_SCALE_FIT_ASPECT;
        return;
    }
    bool use_fit_hd = (disp_w >= 1200 && disp_h >= 700);
    *out_w = use_fit_hd ? 960 : disp_w;
    *out_h = use_fit_hd ? 540 : disp_h;
    *out_scale = use_fit_hd ? PAPP_SCALE_FIT_ASPECT : PAPP_SCALE_NONE;
}

static bool recreate_display_and_e3d(sp_game_t *g, papp_surface_t **psurf,
                                     int disp_w, int disp_h, bool bind_tex) {
    int nw = 0, nh = 0, nscale = PAPP_SCALE_NONE;
    compute_surface_dims(disp_w, disp_h, g->perf_surf, &nw, &nh, &nscale);
    if (*psurf && g->e3d && g->fb_w == nw && g->fb_h == nh) return true;
    if (g->e3d) { e3d_destroy(g->e3d); g->e3d = NULL; }
    if (*psurf) { papp_disp_surface_destroy(*psurf); *psurf = NULL; }
    g->fb_w = nw; g->fb_h = nh;
    papp_surface_cfg_t scfg = {
        .width = nw, .height = nh,
        .format = PAPP_PIXFMT_RGB565, .scale = nscale, .buffers = 2,
    };
    *psurf = papp_disp_surface_create(&scfg);
    if (!*psurf) return false;
    g->e3d = e3d_create(nw, nh, 2);
    if (!g->e3d) return false;
    int rs = (g->active_rscale >= 40 && g->active_rscale <= 100) ? g->active_rscale : 67;
    e3d_set_render_scale(g->e3d, rs);
    e3d_set_aa(g->e3d, g->aa_mode);
    e3d_set_background_rows(g->e3d, sp_world_sky_row, g);
    e3d_params *pm = e3d_params_get(g->e3d);
    pm->shadows = false;
    pm->dither = false;
    pm->fog_keep_bg = true;
    if (bind_tex) sp_meshes_bind_textures(g->e3d);
    return true;
}

/* ── Main Entry Point ───────────────────────────────────────────────────── */
int main(int argc, char **argv) {
    (void)argc; (void)argv;
    sp_game_t *g = &g_game;
    memset(g, 0, sizeof(*g));
    g->tiles   = (uint8_t *)calloc((size_t)SP_MAX_MAP_W * SP_MAX_MAP_H, sizeof(uint8_t));
    g->heights = (float *)calloc((size_t)SP_MAX_MAP_W * SP_MAX_MAP_H, sizeof(float));
    if (!g->tiles || !g->heights) return 1;

    papp_disp_info_t dinfo;
    papp_disp_info(&dinfo);
    int disp_w = dinfo.width > 0 ? dinfo.width : 1024;
    int disp_h = dinfo.height > 0 ? dinfo.height : 600;
    papp_surface_t *surf = NULL;
    g->render_scale = 50;
    g->active_rscale = 50;
    if (!recreate_display_and_e3d(g, &surf, disp_w, disp_h, false)) return 1;

    sp_meshes_init(g->e3d);

    /* Initial Player & Display Preferences */
    snprintf(g->player_name, sizeof(g->player_name), "Explorer");
    g->max_hp = 100; g->hp = 100;
    g->max_stamina = 100.0f; g->stamina = 100.0f;
    g->well_rested_t = 0.0f;
    g->cam_pitch = -4.0f;
    g->on_ground = true;
    g->level = 1; g->xp = 0; g->xp_next = 100; g->monsters_slain = 0;
    g->gold = 45;
    g->coffee = 2; /* Start with 2 Hot Coffees ready to share with island NPCs! */
    g->potions = 2;
    g->torches = 3; /* Start with 3 Handheld Torches for caves & night exploring ([F])! */
    g->has_starter_weap = true;
    g->has_starter_armor = true;
    g->cam_dist = 13.5f;
    g->cam_yaw = 270.0f;
    g->pyaw = 270.0f;
    g->time_of_day = 10.5f;
    g->day_count = 1;
    g->weather = WEATHER_CLEAR;
    g->weather_timer = 70.0f;
    g->sit_npc_id = -1;
    g->render_scale = 50;
    g->active_rscale = 50;
    g->dyn_scale = false; /* Keep resolution steady by default (toggleable in Display Settings; 50% uses 1-cycle 2x SIMD!) */
    g->target_fps = 0;    /* 0 = Uncapped Max FPS (20 / 30 / 60 selectable in Display Settings!) */
    g->motion_hold_t = 0.0f;
    g->aa_mode = 0;
    g->draw_dist = 1; /* Mid by default (Near / Mid / Full in MENU [M]) */
    g->fog_mode = 2;  /* Mid by default (OFF / Near / Mid / Full in MENU [M]) */
    g->far_lod = true;/* Preloaded Skyrim-style 4x4 Far-LOD color bleed into fog! */
    g->show_fps = true;
    g->show_party_hud = false; /* Toggled in Settings under Party Info HUD! */
    g->show_touch_hud = false; /* Toggled in Settings under Touch Controls HUD! */
    g->first_person = true; /* First-Person is the default camera view (toggle anytime via R3 / [V])! */
    g->brightness_lvl = 2; /* 100% default (60/80/100/120/145%) */
    g->audio_vol = 75;     /* Crisp 22kHz RPG SFX enabled by default; BGM toggleable in Settings! */
    g->audio_mode = 1;     /* 1=SFX Only (Music OFF by default) */
    g->prev_audio_mode = 1;
    g->weapon_armed = true;
    g->sneaking = false;
    g->sprinting = false;
    g->stealth_vis = 65;
    g->stealth_state = 0;
    sp_ctrl_apply_preset(g, 0); /* Default: Skyrim Xbox Controller Layout! */

    sp_audio_init(g);
    sp_npcs_init(g);
    sp_net_init(g);
    /* Check optional /sd/perspone_launch.cfg written by Perspone-SMO Game Launcher (New Game / Continue / Start City / Server!) */
    bool launch_handled = false;
    char launch_srv[32] = "";
    {
        FILE *lf = fopen("/sd/perspone_launch.cfg", "r");
        if (lf) {
            char mode[16] = "continue";
            char lname[20] = "";
            int lbody = 0, lcls = 0, lcity = 0;
            char line[96];
            while (fgets(line, sizeof(line), lf)) {
                char *nl = strpbrk(line, "\r\n"); if (nl) *nl = '\0';
                if (strncmp(line, "mode=", 5) == 0) snprintf(mode, sizeof(mode), "%.15s", line + 5);
                else if (strncmp(line, "name=", 5) == 0) snprintf(lname, sizeof(lname), "%.14s", line + 5);
                else if (strncmp(line, "body=", 5) == 0) lbody = atoi(line + 5);
                else if (strncmp(line, "class=", 6) == 0) lcls = atoi(line + 6);
                else if (strncmp(line, "city=", 5) == 0) lcity = atoi(line + 5);
                else if (strncmp(line, "server_ip=", 10) == 0) snprintf(launch_srv, sizeof(launch_srv), "%.31s", line + 10);
            }
            fclose(lf);
            static const char *city_maps[8] = {
                "0_archipelago_land.spmap", "0_archipelago_sea.spmap", "0_archipelago_sea.spmap",
                "0_archipelago_land.spmap", "0_archipelago_land.spmap", "0_archipelago_land.spmap",
                "0_archipelago_land.spmap", "0_archipelago_land.spmap"
            };
            static const float city_x[8] = { 724.0f, 632.0f, 520.0f, 724.0f, 530.0f, 1544.0f, 1120.0f, 1152.0f };
            static const float city_z[8] = { 1228.0f, 712.0f, 1084.0f, 1228.0f, 136.0f, 772.0f, 296.0f, 1148.0f };
            static const char *city_nm[8] = {
                "Round Clockwork City (1:1)", "Port Tortuga (1:1 Sea)", "Vampire & Subway Isle (1:1)",
                "Round Clockwork City (1:1)", "Highcrest Citadel (1:1)", "Elven Tree Grove (1:1)",
                "Alpine Hot Springs (1:1)", "Emberhearth Start (1:1)"
            };
            if (strcmp(mode, "new") == 0) {
                if (lname[0]) snprintf(g->player_name, sizeof(g->player_name), "%.14s", lname);
                g->body_type = lbody ? 1 : 0;
                g->hero_class = (lcls >= 0 && lcls < CLASS_COUNT) ? (sp_class_t)lcls : CLASS_FIGHTER;
                g->start_city = (uint8_t)((lcity >= 0 && lcity < 8) ? lcity : 0);
                g->story_stage = 0; g->active_goal = 0; g->radial_done_mask = 0;
                g->level = 1; g->xp = 0; g->xp_next = 100; g->gold = 45;
                sp_cmap_load_file(g, city_maps[g->start_city], city_x[g->start_city], city_z[g->start_city], true);
                sp_world_save_game(g);
                char wmsg[96];
                snprintf(wmsg, sizeof(wmsg), "Welcome to %s, %.14s! Follow your top Compass or press [G] for Story & Goals!", city_nm[g->start_city], g->player_name);
                sp_world_toast(g, wmsg);
                launch_handled = true;
            }
        }
    }
    if (!launch_handled && sp_world_load_save(g)) {
        sp_world_load_name(g); /* Always reuse saved Player Name if set! */
        g->active_rscale = g->render_scale;
        if (g->perf_surf) recreate_display_and_e3d(g, &surf, disp_w, disp_h, true);
        e3d_set_render_scale(g->e3d, g->render_scale);
        e3d_set_aa(g->e3d, g->aa_mode);
        sp_audio_apply_settings(g);
        if (g->is_custom_map && g->custom_map_file[0]) {
            char smap[48]; snprintf(smap, sizeof(smap), "%.47s", g->custom_map_file);
            sp_cmap_load_file(g, smap, g->px, g->pz, true);
        }
        char wmsg[88];
        snprintf(wmsg, sizeof(wmsg), "Welcome back, %.15s! Press [G] for Story & Goals.", g->player_name);
        sp_world_toast(g, wmsg);
    } else if (!launch_handled) {
        sp_world_load_name(g);
        sp_cmap_load_home(g, 96.0f, 67.5f, false); /* Load Western Archipelago (or built-in Sprawl Isle fallback)! */
        char wmsg[96];
        snprintf(wmsg, sizeof(wmsg), "Welcome to Perspone, %.15s! Follow your top Compass or press [G] for Goals!", g->player_name);
        sp_world_toast(g, wmsg);
    }
    if (launch_srv[0]) {
        int a = 127, b = 0, c = 0, d = 1;
        if (sscanf(launch_srv, "%d.%d.%d.%d", &a, &b, &c, &d) == 4) {
            uint8_t sip[4] = { (uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d };
            snprintf(g->join_ip_str, sizeof(g->join_ip_str), "%d.%d.%d.%d", a, b, c, d);
            sp_net_join_ip(g, sip, 41942);
        }
    }

    uint64_t prev_us = papp_time_us();
    int fps_frames = 0;
    uint64_t fps_t0 = prev_us;

    while (!papp_exit_requested() && !g->quit_requested) {
        uint64_t frame_start_us = papp_time_us();
        float dt = (float)(frame_start_us - prev_us) * 1e-6f;
        prev_us = frame_start_us;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.16f)  dt = 0.16f; /* Real wall-clock pacing down to 6.25 FPS -> zero slow-mo speed shifts! */
        g->sim_time += dt;
        g->anim_frame++;
        if (g->door_cd > 0.0f) { g->door_cd -= dt; if (g->door_cd < 0.0f) g->door_cd = 0.0f; }

        fps_frames++;
        if (frame_start_us - fps_t0 >= 500000ULL) {
            g->fps = (float)fps_frames * 1000000.0f / (float)(frame_start_us - fps_t0);
            fps_frames = 0; fps_t0 = frame_start_us;
        }

        /* ── Input Poll (Xbox/USB Gamepad + Analog Triggers + Keyboard + Mouse + Touch) ── */
        papp_gamepad_t gp;
        memset(&gp, 0, sizeof(gp));
        papp_input_gamepad(0, &gp);
        uint32_t raw_btns = gp.buttons;
        if (gp.lt > 16000) raw_btns |= PAPP_BTN_L2;
        if (gp.rt > 16000) raw_btns |= PAPP_BTN_R2;

        /* Keyboard state (kept clean from PC Launcher's emulator key-to-gamepad bridge!) */
        bool kb_up    = papp_input_key_down(26) || papp_input_key_down(82); /* W / Up */
        bool kb_down  = papp_input_key_down(22) || papp_input_key_down(81); /* S / Down */
        bool kb_left  = papp_input_key_down(4)  || papp_input_key_down(80); /* A / Left */
        bool kb_right = papp_input_key_down(7)  || papp_input_key_down(79); /* D / Right */
        bool kb_shift = papp_input_key_down(225) || papp_input_key_down(229); /* L/R Shift = Sprint! */
        bool kb_q     = papp_input_key_down(20);
        bool kb_r     = papp_input_key_down(21);
        bool kb_z     = papp_input_key_down(29);
        bool kb_f     = papp_input_key_down(9);
        bool kb_tab   = papp_input_key_down(43);

        /* Mask synthetic keyboard-mirrored gamepad bits during gameplay so PC keys never double-fire! */
        uint32_t btns = raw_btns;
        if (g->ui_mode == UI_NONE) {
            if (kb_up)    btns &= ~PAPP_BTN_UP;
            if (kb_down)  btns &= ~PAPP_BTN_DOWN;
            if (kb_left)  btns &= ~PAPP_BTN_LEFT;
            if (kb_right) btns &= ~PAPP_BTN_RIGHT;
            if (kb_z)     btns &= ~PAPP_BTN_A;
            if (kb_f)     btns &= ~PAPP_BTN_X;
            if (kb_q)     btns &= ~PAPP_BTN_L1;
            if (kb_r)     btns &= ~PAPP_BTN_R1;
            if (kb_tab)   btns &= ~PAPP_BTN_SELECT;
        }
        uint32_t newly = btns & ~g->prev_btns;
        g->prev_btns = btns;

        /* Smooth Left-Stick menu navigation repeat for real controllers! */
        static float s_stick_cd = 0.0f;
        if (s_stick_cd > 0.0f) s_stick_cd -= dt;
        if (g->ui_mode != UI_NONE && g->ctrl_rebinding < 0 && s_stick_cd <= 0.0f) {
            if (gp.ly < -18000)      { newly |= PAPP_BTN_UP;    s_stick_cd = 0.22f; }
            else if (gp.ly > 18000)  { newly |= PAPP_BTN_DOWN;  s_stick_cd = 0.22f; }
            else if (gp.lx < -18000) { newly |= PAPP_BTN_LEFT;  s_stick_cd = 0.22f; }
            else if (gp.lx > 18000)  { newly |= PAPP_BTN_RIGHT; s_stick_cd = 0.22f; }
        }

        /* Poll keyboard events for direct PC typing & hotkeys */
        char typed_ch = 0;
        bool bs_ev = false, enter_ev = false, esc_ev = false;
        bool k_chat = false, k_menu = false;
        bool k_anti = false, k_torch = false, k_view = false, k_sneak = false, k_arm = false, k_mute = false;
        bool k_action = false, k_force_atk = false, k_jump = false, k_heal = false, k_tent = false, k_goals = false;
        papp_input_event_t ev;
        while (papp_input_poll_event(&ev)) {
            if (ev.type == PAPP_EV_KEY_DOWN) {
                if (ev.code == 42) bs_ev = true;       /* HID Backspace */
                else if (ev.code == 40) enter_ev = true; /* HID Enter */
                else if (ev.code == 41) esc_ev = true;   /* HID Escape */
                else if (g->ui_mode != UI_NONE) {
                    if (ev.code == 82) newly |= PAPP_BTN_UP;
                    else if (ev.code == 81) newly |= PAPP_BTN_DOWN;
                    else if (ev.code == 80) newly |= PAPP_BTN_LEFT;
                    else if (ev.code == 79) newly |= PAPP_BTN_RIGHT;
                }
                if (ev.text >= 32 && ev.text <= 126) typed_ch = (char)ev.text;
                if (g->ui_mode == UI_NONE) {
                    if (ev.code == 23) k_chat = true;       /* T = Dedicated Party Chat */
                    else if (ev.code == 11) k_anti = true;  /* H = Cast Antidote / Chew Herb */
                    else if (ev.code == 9) k_torch = true;  /* F = Toggle Handheld Torch */
                    else if (ev.code == 25) k_view = true;  /* V = Toggle 1st / 3rd Person POV */
                    else if (ev.code == 29) k_sneak = true; /* Z = Toggle Sneak / Crouch */
                    else if (ev.code == 24) k_arm = true;   /* U = Draw / Sheathe Weapon */
                    else if (ev.code == 17) k_mute = true;  /* N = Toggle Audio / Voice Mute */
                    else if (ev.code == 13) k_heal = true;  /* J = Quick Potion / Berry */
                    else if (ev.code == 6)  k_tent = true;  /* C = Pitch / Pack Camp Tent (Outdoors!) */
                    else if (ev.code == 10) k_goals = true; /* G = Open Storyline & Goal Choice Page! */
                    else if (ev.code == 27) k_force_atk = true; /* X = Attack (can also provoke Vampire/Zombie NPCs!) */
                    else if (ev.code == 8 || ev.code == 40) k_action = true; /* E / Enter = Unified Attack/Interact */
                    else if (ev.code == 44) k_jump = true;  /* Space = Jump! */
                    else if (ev.code == 16 || ev.code == 41) k_menu = true; /* M / Esc = Start Menu (All Menus!) */
                }
            }
        }
        if (esc_ev && g->ctrl_rebinding < 0) newly |= PAPP_BTN_B;
        if (g->ui_mode == UI_SET_CONTROLS && g->ctrl_rebinding >= 0) {
            if (esc_ev) {
                g->ctrl_rebinding = -1;
                sp_world_toast(g, "Remap cancelled.");
            } else {
                uint32_t pick = newly & ~(PAPP_BTN_HOME | PAPP_BTN_MISC);
                if (pick != 0) {
                    /* Isolate single lowest pressed bit for crisp 1-button bind! */
                    uint32_t single = pick & (uint32_t)(-(int32_t)pick);
                    g->ctrl_bind[g->ctrl_rebinding] = single;
                    g->ctrl_preset = 2; /* Custom Layout */
                    g->ctrl_rebinding = -1;
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_save_game(g);
                    char rb[64];
                    snprintf(rb, sizeof(rb), "Bound to [%s]! (Custom Layout Saved)", sp_ctrl_btn_name(single));
                    sp_world_toast(g, rb);
                }
            }
            newly = 0; /* Consume input while capturing remap! */
        }

        /* Touch / Left-click input */
        papp_touch_point_t pt[2];
        int nt = papp_disp_touch(surf, pt, 2);
        bool t_down = (nt > 0);
        bool t_press = t_down && !g->touch_was_down;
        g->touch_was_down = t_down;

        bool ui_consumed = false;
        if (t_down || t_press) {
            ui_consumed = sp_ui_handle_touch(g, pt[0].x, pt[0].y, t_press, t_down);
            /* Check HUD Unified Action & Jump buttons directly when Touch Controls are ON */
            if (!ui_consumed && t_press && g->ui_mode == UI_NONE && g->show_touch_hud) {
                int bw = (g->fb_w >= 800) ? 94 : 72;
                int bh = (g->fb_w >= 800) ? 44 : 34;
                int ax0 = g->fb_w - bw - 14, ay0 = g->fb_h - bh - 14;
                int jx0 = g->fb_w - bw * 2 - 24, jy0 = ay0;
                if (pt[0].x >= ax0 && pt[0].x < ax0 + bw && pt[0].y >= ay0 && pt[0].y < ay0 + bh) {
                    do_unified_action(g);
                } else if (pt[0].x >= jx0 && pt[0].x < jx0 + bw && pt[0].y >= jy0 && pt[0].y < jy0 + bh) {
                    if (g->on_ground) { g->jump_vy = 7.6f; g->on_ground = false; g->sneaking = false; sp_audio_play_sfx(g, SP_SFX_SWING); }
                }
            }
        } else {
            sp_ui_handle_touch(g, 0, 0, false, false);
        }

        if (g->ui_mode != UI_NONE) {
            sp_ui_handle_buttons(g, newly, typed_ch, bs_ev, enter_ev);
        } else {
            /* Gameplay Controller (Skyrim / Classic / Custom!) + PC Keyboard:
             * - Unified Attack / Interact (A + RT alias!)
             * - Jump = B (Space on PC!)
             * - ALL Menus through START; ONLY Chat has a dedicated button (VIEW / T)! */
            uint32_t bound_all = 0;
            for (int a = 0; a < ACT_COUNT; a++) bound_all |= g->ctrl_bind[a];
            bool rt_alias     = (g->ctrl_preset != 1 && !(bound_all & PAPP_BTN_R2) && (newly & PAPP_BTN_R2));
            bool act_action   = k_action || ((newly & g->ctrl_bind[ACT_ACTION]) != 0) || rt_alias;
            bool act_jump     = k_jump   || ((newly & g->ctrl_bind[ACT_JUMP]) != 0);
            bool act_sneak    = k_sneak  || ((newly & g->ctrl_bind[ACT_SNEAK]) != 0);
            bool act_weapon   = k_arm    || ((newly & g->ctrl_bind[ACT_WEAPON]) != 0);
            bool act_pov      = k_view   || ((newly & g->ctrl_bind[ACT_POV]) != 0);
            bool act_torch    = k_torch  || ((newly & g->ctrl_bind[ACT_TORCH]) != 0);
            bool act_antidote = k_anti   || ((newly & g->ctrl_bind[ACT_ANTIDOTE]) != 0);
            bool act_chat     = k_chat   || ((newly & g->ctrl_bind[ACT_CHAT]) != 0);
            bool act_voice    = k_mute   || ((newly & g->ctrl_bind[ACT_VOICE_AUDIO]) != 0);
            bool act_qheal    = k_heal   || ((newly & g->ctrl_bind[ACT_QUICK_HEAL]) != 0);
            bool act_menu     = k_menu   || ((newly & g->ctrl_bind[ACT_MENU]) != 0);
            bool sprint_held  = kb_shift || ((btns & g->ctrl_bind[ACT_SPRINT]) != 0);

            if (act_qheal) {
                if (g->potions > 0) {
                    g->potions--; g->hp = g->max_hp;
                    sp_audio_play_sfx(g, SP_SFX_HEAL);
                    sp_world_toast(g, "Quick Potion! Full HP restored.");
                } else if (g->loot[LOOT_WILD_BERRIES] > 0) {
                    g->loot[LOOT_WILD_BERRIES]--; g->hp += 25; if (g->hp > g->max_hp) g->hp = g->max_hp;
                    sp_audio_play_sfx(g, SP_SFX_HEAL);
                    sp_world_toast(g, "Quick Berry! +25 HP.");
                } else {
                    sp_world_toast(g, "No Potions or Berries left!");
                }
            }
            if (act_chat)     sp_ui_open_kb(g, 0, "");
            if (act_voice)    sp_toggle_voice_audio(g);
            if (act_antidote) sp_cast_antidote(g);
            if (act_torch)    sp_toggle_torch(g);
            if (act_pov) {
                g->first_person = !g->first_person;
                g->cam_pitch = g->first_person ? -4.0f : -26.0f;
                sp_world_toast(g, g->first_person ? "Camera View: First-Person (FPS Boost!)" : "Camera View: Third-Person Chase");
            }
            if (act_sneak)  sp_toggle_sneak(g);
            if (act_weapon) sp_toggle_weapon(g);
            if (k_tent)     sp_toggle_camp_tent(g);
            if (act_jump) {
                if (g->sailing) {
                    sp_ferry_skip(g);
                } else if (g->in_tent) {
                    sp_toggle_camp_tent(g);
                } else if (g->on_ground) {
                    g->jump_vy = 7.6f;
                    g->on_ground = false;
                    g->sneaking = false;
                    g->sit_timer = 0.0f;
                    sp_audio_play_sfx(g, SP_SFX_SWING);
                }
            }
            if (act_menu) { g->ui_mode = UI_PAUSE; g->ui_cursor = 0; }
            if (k_goals || (newly & PAPP_BTN_RIGHT)) { g->ui_mode = UI_GOALS; g->ui_cursor = g->active_goal; }
            if (g->ui_mode == UI_NONE) {
                if (k_force_atk || rt_alias) {
                    /* Explicit attack: provokes Vampire/Zombie NPCs if facing one, else normal unified action! */
                    int near_n = sp_npcs_find_nearest(g, 3.8f);
                    if (near_n >= 0 && (g->npcs[near_n].model_id == 12 || g->npcs[near_n].model_id == 13)) {
                        if (g->first_person) g->pyaw = g->cam_yaw;
                        do_player_attack(g);
                    } else {
                        do_unified_action(g);
                    }
                } else if (act_action) {
                    do_unified_action(g);
                }
            }

            /* Analog Left Stick + PC Keyboard WASD/Arrows + Classic D-Pad + Circle Pad */
            float mx = (float)gp.lx / 32767.0f;
            float mz = (float)gp.ly / 32767.0f;
            if (fabsf(mx) < 0.18f) mx = 0.0f;
            if (fabsf(mz) < 0.18f) mz = 0.0f;
            if (kb_left)  mx -= 1.0f;
            if (kb_right) mx += 1.0f;
            if (kb_up)    mz -= 1.0f;
            if (kb_down)  mz += 1.0f;
            if (g->ctrl_preset == 1) {
                if ((btns & PAPP_BTN_LEFT)  && !(bound_all & PAPP_BTN_LEFT))  mx -= 1.0f;
                if ((btns & PAPP_BTN_RIGHT) && !(bound_all & PAPP_BTN_RIGHT)) mx += 1.0f;
                if ((btns & PAPP_BTN_UP)    && !(bound_all & PAPP_BTN_UP))    mz -= 1.0f;
                if ((btns & PAPP_BTN_DOWN)  && !(bound_all & PAPP_BTN_DOWN))  mz += 1.0f;
            }
            if (g->pad_dragging) { mx += g->pad_jx; mz += g->pad_jy; }

            /* 360-degree Yaw + Full Up/Down Pitch Look on Right Stick (RS X/Y, PgUp/PgDn, or Screen Drag!) */
            float rx = (float)gp.rx / 32767.0f;
            float ry = (float)gp.ry / 32767.0f;
            bool turned_cam = false;
            if (fabsf(rx) > 0.18f) { g->cam_yaw += rx * 145.0f * dt; turned_cam = true; }
            if (fabsf(ry) > 0.18f) { g->cam_pitch -= ry * 105.0f * dt; turned_cam = true; }
            if (papp_input_key_down(75)) { g->cam_pitch += 85.0f * dt; turned_cam = true; } /* PgUp look up */
            if (papp_input_key_down(78)) { g->cam_pitch -= 85.0f * dt; turned_cam = true; } /* PgDn look down */
            if (g->cam_btn_dir < 0 || kb_q || (g->ctrl_preset == 1 && (btns & PAPP_BTN_L1))) { g->cam_yaw -= 120.0f * dt; turned_cam = true; }
            if (g->cam_btn_dir > 0 || kb_r || (g->ctrl_preset == 1 && (btns & PAPP_BTN_R1))) { g->cam_yaw += 120.0f * dt; turned_cam = true; }
            if (g->cam_dragging) turned_cam = true;
            while (g->cam_yaw < 0.0f) g->cam_yaw += 360.0f;
            while (g->cam_yaw >= 360.0f) g->cam_yaw -= 360.0f;
            if (g->first_person) {
                if (g->cam_pitch < -45.0f) g->cam_pitch = -45.0f;
                if (g->cam_pitch >  45.0f) g->cam_pitch =  45.0f;
            } else {
                if (g->cam_pitch < -44.0f) g->cam_pitch = -44.0f;
                if (g->cam_pitch >  -8.0f) g->cam_pitch =  -8.0f;
            }

            if (g->in_tent || g->sailing || g->train_ride_cam != 0 || g->rocket_cam_mode != 0) { mx = 0.0f; mz = 0.0f; } /* Resting, sailing, train, or rocket! */
            float mag = sqrtf(mx * mx + mz * mz);
            if (mag > 0.12f || turned_cam) {
                g->motion_hold_t = 0.35f;
            }
            g->is_moving = (mag > 0.12f);
            g->sprinting = (g->is_moving && sprint_held && g->stamina > 1.0f);
            if (g->sprinting) {
                g->stamina -= (g->well_rested_t > 0.0f ? 10.0f : 18.0f) * dt;
                if (g->stamina < 0.0f) { g->stamina = 0.0f; g->sprinting = false; }
            } else {
                float regen = g->in_tent ? 22.0f : (g->well_rested_t > 0.0f ? 26.0f : 14.0f);
                g->stamina += regen * dt;
                if (g->stamina > g->max_stamina) g->stamina = g->max_stamina;
            }
            if (g->sprinting && g->sneaking) g->sneaking = false;
            float old_gh = sp_world_height_at(g, g->px, g->pz);
            if (mag > 0.12f) {
                if (mag > 1.0f) { mx /= mag; mz /= mag; }
                g->sit_timer = 0.0f;
                g->walk_phase += dt * (g->sprinting ? 15.0f : (g->sneaking ? 7.2f : 10.5f));
                float crad = g->cam_yaw * (3.1415926f / 180.0f);
                float fwd_x = cosf(crad), fwd_z = sinf(crad);
                float rgt_x = -fwd_z,     rgt_z = fwd_x;
                float mspd = g->sprinting ? 12.2f : (g->sneaking ? 5.0f : 8.2f);
                float vx = (fwd_x * (-mz) + rgt_x * mx) * mspd;
                float vz = (fwd_z * (-mz) + rgt_z * mx) * mspd;
                if (g->first_person) {
                    g->pyaw = g->cam_yaw;
                } else {
                    float target_yaw = atan2f(vz, vx) * (180.0f / 3.1415926f);
                    g->pyaw = lerp_angle_deg(g->pyaw, target_yaw, 680.0f * dt);
                }

                /* Fixed <=33ms substeps so walking/climbing feels 100% identical at 7 FPS, 20 FPS, or 60 FPS! */
                int nsub = (int)(dt * 30.3f) + 1;
                if (nsub > 5) nsub = 5;
                float sdt = dt / (float)nsub;
                for (int sub = 0; sub < nsub; sub++) {
                    float nx = g->px + vx * sdt;
                    float nz = g->pz + vz * sdt;
                    /* Soft enemy collision so player can't walk through an enemy's head in 1st-person! */
                    bool blk_x = false, blk_z = false;
                    for (int ei = 0; ei < SP_MAX_ENEMIES; ei++) {
                        if (!g->enemies[ei].active) continue;
                        float er = g->enemies[ei].is_boss ? 1.55f : 1.25f;
                        float cur_d = dist2d(g->px, g->pz, g->enemies[ei].x, g->enemies[ei].z);
                        if (dist2d(nx, g->pz, g->enemies[ei].x, g->enemies[ei].z) < er && dist2d(nx, g->pz, g->enemies[ei].x, g->enemies[ei].z) < cur_d) blk_x = true;
                        if (dist2d(g->px, nz, g->enemies[ei].x, g->enemies[ei].z) < er && dist2d(g->px, nz, g->enemies[ei].x, g->enemies[ei].z) < cur_d) blk_z = true;
                    }
                    /* Hard steep-cliff cutoff (sp_world_can_step blocks steep rocky slopes cleanly!) */
                    if (!blk_x && sp_world_can_step(g, g->px, g->pz, nx, g->pz, 0.55f)) g->px = nx;
                    if (!blk_z && sp_world_can_step(g, g->px, g->pz, g->px, nz, 0.55f)) g->pz = nz;
                }
            } else if (turned_cam || g->first_person) {
                g->pyaw = g->cam_yaw;
            }
            /* Smooth Bilinear Ground Tracking + Jump / Ledge Drop Gravity! */
            if (!g->sailing) {
                float new_gh = sp_world_height_at(g, g->px, g->pz);
                if (g->on_ground && new_gh < old_gh - 0.35f) {
                    g->jump_y += (old_gh - new_gh);
                    g->on_ground = false;
                }
                if (!g->on_ground || g->jump_y > 0.0f) {
                    g->jump_y += g->jump_vy * dt;
                    g->jump_vy -= 21.0f * dt;
                    if (g->jump_y <= 0.0f) {
                        g->jump_y = 0.0f;
                        g->jump_vy = 0.0f;
                        g->on_ground = true;
                    }
                }
                g->py = new_gh + g->jump_y;
            }
        }

        /* ── Update Timers, Environment, NPCs, Enemies & LAN Cross-Play ── */
        if (g->atk_cd > 0.0f) g->atk_cd -= dt;
        if (g->atk_anim > 0.0f) g->atk_anim -= dt;
        if (g->invuln_t > 0.0f) g->invuln_t -= dt;
        if (g->antidote_cd > 0.0f) g->antidote_cd -= dt;
        if (g->torch_lit) {
            g->torch_fuel_t -= dt;
            if (g->torch_fuel_t <= 0.0f) {
                if (g->torches > 0) {
                    g->torches--;
                    g->torch_fuel_t = 90.0f;
                    sp_world_toast(g, "Lit a fresh Torch!");
                } else {
                    g->torch_lit = false;
                    g->torch_fuel_t = 0.0f;
                    sp_world_toast(g, "Your handheld Torch burned out! Buy more at Bram's Shop.");
                }
            }
        }
        if (g->poison_t > 0.0f) {
            g->poison_t -= dt;
            g->poison_tick_t -= dt;
            if (g->poison_tick_t <= 0.0f) {
                g->poison_tick_t = 2.4f;
                if (g->hp > 1) {
                    g->hp -= 3;
                    if (g->hp < 1) g->hp = 1; /* Poison wears you down without cheap off-screen instant KO! */
                    sp_world_add_float(g, g->px, g->py + 2.3f, g->pz, "-3 POISON", sp_rgb565(168, 255, 86));
                }
            }
            if (g->poison_t <= 0.0f) {
                g->poison_t = 0.0f;
                sp_world_toast(g, "The spider venom wore off!");
            }
        }
        if (g->sit_timer > 0.0f) g->sit_timer -= dt;
        if (g->well_rested_t > 0.0f) {
            g->well_rested_t -= dt;
            if (g->well_rested_t < 0.0f) g->well_rested_t = 0.0f;
        }
        if (g->in_tent) {
            static float s_tent_hp_acc = 0.0f;
            g->tent_rest_t += dt;
            s_tent_hp_acc += dt * 4.0f;
            if (s_tent_hp_acc >= 1.0f) {
                int add_hp = (int)s_tent_hp_acc;
                s_tent_hp_acc -= (float)add_hp;
                if (g->hp < g->max_hp) {
                    g->hp += add_hp;
                    if (g->hp > g->max_hp) g->hp = g->max_hp;
                }
            }
            if (g->tent_rest_t >= 120.0f && g->well_rested_t < 580.0f) {
                g->well_rested_t = 600.0f;
                g->hp = g->max_hp;
                g->stamina = g->max_stamina;
                g->poison_t = 0.0f;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_add_float(g, g->px, g->py + 2.4f, g->pz, "WELL RESTED!", sp_rgb565(132, 255, 198));
                sp_world_toast(g, "WELL RESTED! Full HP & Stamina + 10m Endurance Boost! [B] Pack Up Tent");
            }
        }
        if (g->toast_t > 0.0f) g->toast_t -= dt;
        if (g->zone_banner_t > 0.0f) g->zone_banner_t -= dt;
        if (g->my_balloon_t > 0.0f) g->my_balloon_t -= dt;
        if (g->motion_hold_t > 0.0f) {
            g->motion_hold_t -= dt;
            if (g->motion_hold_t < 0.0f) g->motion_hold_t = 0.0f;
        }
        /* Adaptive Dynamic Render Scale (50% during active motion/turns -> 44% fewer pixels, crisp full scale on stop!) */
        {
            int want_scale = (g->dyn_scale && g->motion_hold_t > 0.0f && g->render_scale > 50) ? 50 : g->render_scale;
            if (want_scale != g->active_rscale) {
                g->active_rscale = want_scale;
                e3d_set_render_scale(g->e3d, want_scale);
            }
        }
        for (int i = 0; i < SP_MAX_FLOATS; i++) {
            if (g->floats[i].active) {
                g->floats[i].y += dt * 1.4f;
                g->floats[i].life -= dt;
                if (g->floats[i].life <= 0.0f) g->floats[i].active = false;
            }
        }

        sp_world_update_env(g, dt);
        update_stealth(g);
        sp_npcs_update(g, dt);
        sp_followers_update(g, dt);
        update_enemies_and_projs(g, dt);
        sp_ferry_update(g, dt);
        sp_train_update(g, dt);
    sp_rocket_update(g, dt);
        sp_cmap_check_region_edges(g, dt);
        sp_world_stream_chunks(g);
        sp_net_tick(g, dt);
        sp_audio_tick(g); /* Pre-render audio pump -> ring topped up to ~350ms before raster! */

        /* Live Hardware PPA Surface Hot-Swap (Native Sharp UI <-> 768p PPA Perf Surface!) */
        if (g->surf_recreate_req) {
            g->surf_recreate_req = false;
            if (!recreate_display_and_e3d(g, &surf, disp_w, disp_h, true)) break;
        }

        /* ── Render Frame ───────────────────────────────────────────────── */
        int stride = g->fb_w;
        g->fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (g->fb) {
            render_3d_scene(g);
            sp_ui_draw_hud_and_world_labels(g);
            sp_ui_draw_modals(g);
            papp_disp_present(surf);
        }
        sp_audio_tick(g); /* Post-render audio pump -> zero tempo drift or underrun even on heavy frames! */

        /* Optional Selectable FPS Limiter (20 / 30 / 60 FPS for rock-steady frame pacing & cool thermals!) */
        if (g->target_fps > 0) {
            uint64_t target_us = 1000000ULL / (uint64_t)g->target_fps;
            for (;;) {
                uint64_t elapsed = papp_time_us() - frame_start_us;
                if (elapsed >= target_us) break;
                uint64_t rem = target_us - elapsed;
                if (rem > 2500ULL) {
                    uint32_t ms = (uint32_t)((rem - 1200ULL) / 1000ULL);
                    if (ms > 12u) ms = 12u;
                    if (ms > 0u) papp_delay_ms(ms);
                    sp_audio_tick(g);
                } else {
                    break;
                }
            }
        }
    }

    sp_audio_shutdown();
    sp_net_shutdown(g);
    sp_world_free_meshes(g);
    sp_meshes_free();
    free(g->tiles); g->tiles = NULL;
    free(g->heights); g->heights = NULL;
    e3d_destroy(g->e3d);
    papp_disp_surface_destroy(surf);
    return 0;
}
