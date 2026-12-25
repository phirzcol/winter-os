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

static void add_proj(sp_game_t *g, uint8_t kind, bool from_player, float x, float y, float z,
                     float vx, float vz, float life, float rad, int dmg) {
    for (int i = 0; i < SP_MAX_PROJ; i++) {
        if (!g->projs[i].active) {
            sp_proj_t *p = &g->projs[i];
            p->active = true; p->kind = kind; p->from_player = from_player;
            p->x = x; p->y = y; p->z = z;
            p->vx = vx; p->vz = vz;
            p->yaw = atan2f(vz, vx) * (180.0f / 3.1415926f);
            p->life = life; p->radius = rad; p->dmg = dmg;
            return;
        }
    }
}

void sp_spawn_ally_proj(sp_game_t *g, uint8_t kind, float x, float y, float z, float vx, float vz, int dmg) {
    add_proj(g, kind, true, x, y, z, vx, vz, 1.8f, 0.85f, dmg);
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
    }
    if (!e->is_wild) xp += (int)g->mission_diff * 22;
    if (e->is_boss) xp += 40;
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
            else                               { drop_id = LOOT_BONE_SHARD; gold_drop = 9; }
        } else {
            if (e->kind == EN_DREAD_LANCER)    { drop_id = LOOT_LANCER_EMBLEM; gold_drop = 95; }
            else if (e->kind == EN_MIMIC)      { drop_id = LOOT_MIMIC_RUBY;    gold_drop = 65; }
            else if (g->mission_style == MSTYLE_CASTLE || e->kind >= EN_DK_SWORD) { drop_id = LOOT_DARK_CREST; gold_drop = 32; }
            else if (g->mission_style == MSTYLE_CAVE) { drop_id = LOOT_CAVE_CRYSTAL; gold_drop = 26; }
            else                               { drop_id = LOOT_FOREST_CORE;   gold_drop = 22; }
            gold_drop += (int)g->mission_diff * 15;
        }
        g->loot[drop_id]++;
        g->gold += gold_drop;
        int xp_gain = enemy_xp_reward(g, e);
        sp_net_broadcast_xp(g, xp_gain, gold_drop, e->is_boss ? "Boss" : "Monster");
        sp_grant_shared_xp(g, xp_gain, 0, e->is_boss ? "Boss" : "Monster");

        char ltxt[32];
        snprintf(ltxt, sizeof(ltxt), "+%s", g_loot_defs[drop_id].name);
        sp_world_add_float(g, e->x, e->y + 2.6f, e->z, ltxt, sp_rgb565(120, 248, 168));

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

/* ── Player 360-Degree Attack (Melee Slash + Class Ranged Bolts/Arrows!) ── */
static void do_player_attack(sp_game_t *g) {
    if (g->atk_cd > 0.0f) return;
    bool is_boxer = (g->hero_class == CLASS_BOXER);
    sp_audio_play_sfx(g, is_boxer ? SP_SFX_PUNCH : SP_SFX_SWING);
    g->atk_cd = is_boxer ? 0.22f : 0.34f;   /* Boxer fires rapid hand-to-hand combo punches! */
    g->atk_anim = is_boxer ? 0.18f : 0.24f;

    float rad = g->pyaw * (3.1415926f / 180.0f);
    float fx = cosf(rad), fz = sinf(rad);
    float hx = g->px + fx * (is_boxer ? 1.8f : 2.0f);
    float hz = g->pz + fz * (is_boxer ? 1.8f : 2.0f);
    int dmg = (is_boxer ? 14 : 16) + g->weapon_tier * 10 + (g->level > 1 ? (g->level - 1) * 2 : 0);

    /* Ranged classes (Archmage, Priest, Gadgeteer, Ranger) launch 3D projectiles in all 360 directions! */
    if (g->hero_class == CLASS_ARCHMAGE || g->hero_class == CLASS_PRIEST ||
        g->hero_class == CLASS_GADGETEER || g->hero_class == CLASS_RANGER) {
        uint8_t pk = (g->hero_class == CLASS_RANGER) ? 0 : 2; /* 0 = 3D Arrow, 2 = Arcane/Holy/Gadget Bolt */
        float spd = (g->hero_class == CLASS_RANGER) ? 16.5f : 14.0f;
        add_proj(g, pk, true, g->px + fx * 0.9f, g->py + 1.2f, g->pz + fz * 0.9f,
                 fx * spd, fz * spd, 1.8f, 0.85f, dmg);
        /* Priest heals a little HP on cast! */
        if (g->hero_class == CLASS_PRIEST && g->hp < g->max_hp) {
            g->hp += 4;
            if (g->hp > g->max_hp) g->hp = g->max_hp;
        }
    }

    /* Practice Dummies in Practice Yard (sync hit flash over LAN too!) */
    int dcnt = 0;
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        if (p->kind != PROP_DUMMY) continue;
        if (dist2d(hx, hz, p->x, p->z) < 2.3f) {
            p->hit_flash = 8;
            char txt[24];
            snprintf(txt, sizeof(txt), "-%d!", dmg);
            sp_world_add_float(g, p->x, p->y + 2.1f, p->z, txt, sp_rgb565(255, 224, 96));
            sp_net_send_hit(g, 128 + dcnt, dmg);
        }
        dcnt++;
    }

    /* Close-range 360-degree Melee Hit */
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        float range = e->is_boss ? 3.2f : 2.6f;
        if (dist2d(hx, hz, e->x, e->z) < range || dist2d(g->px, g->pz, e->x, e->z) < 2.1f) {
            hit_enemy(g, e, dmg);
        }
    }
}

/* ── Context Interact (ACT [A]): NPCs, Mission Kiosk, Shops, Inn Door, Beds, Portals ── */
static void do_interact(sp_game_t *g) {
    /* 1. Nearby NPC Chatbot? */
    int npc = sp_npcs_find_nearest(g, 4.4f);
    if (npc >= 0) {
        sp_npc_open_chat(g, npc);
        return;
    }

    /* 1b. World Item Pickups & Auto-Wired Custom Map Buildings */
    if (sp_cmap_try_pickup_and_building_act(g)) return;

    /* 1c. Forage Wild Berries from any nearby Berry Bush (variant == 1)! */
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *pr = &g->props[i];
        if (pr->kind == PROP_BUSH && pr->variant == 1 && dist2d(g->px, g->pz, pr->x, pr->z) < 3.4f) {
            int qty = 1 + (((int)(pr->x + pr->z) + g->day_count) & 1);
            g->loot[LOOT_WILD_BERRIES] += qty;
            pr->variant = 0;      /* Visibly becomes a plain leafy bush until berries regrow! */
            pr->hit_flash = 650;  /* Regrows fresh berries after ~50s */
            char ft[32], msg[96];
            snprintf(ft, sizeof(ft), "+%d Wild Berries!", qty);
            snprintf(msg, sizeof(msg), "Picked +%d Wild Berries! Eat (+25 HP) in MENU [M] or sell (8G) at Bram's Shop.", qty);
            sp_world_add_float(g, pr->x, pr->y + 1.6f, pr->z, ft, sp_rgb565(255, 198, 92));
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, msg);
            return;
        }
        /* Brass Plaque Flavor Text! */
        if (pr->kind == PROP_PLAQUE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.4f) {
            const char *ttl = "Plaque";
            const char *body = sp_plaque_text(pr->variant, &ttl);
            char msg[96];
            snprintf(msg, sizeof(msg), "[%s] %.72s", ttl, body);
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_add_float(g, pr->x, pr->y + 1.8f, pr->z, ttl, sp_rgb565(255, 224, 96));
            sp_world_toast(g, msg);
            return;
        }
        /* Daily Fact / Famous Saying Message Post! */
        if (pr->kind == PROP_MSG_POST && dist2d(g->px, g->pz, pr->x, pr->z) < 3.8f) {
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            sp_world_add_float(g, pr->x, pr->y + 2.4f, pr->z, "Daily Post!", sp_rgb565(255, 236, 140));
            sp_world_toast(g, sp_daily_post_text(g->day_count));
            return;
        }
        /* Cozy Campfire warmth heal! */
        if (pr->kind == PROP_CAMPFIRE && dist2d(g->px, g->pz, pr->x, pr->z) < 3.8f) {
            if (g->hp < g->max_hp) {
                g->hp += 15;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, "+15 HP (Warm!)", sp_rgb565(255, 186, 82));
                sp_world_toast(g, "You warm your hands by the crackling campfire (+15 HP)!");
            } else {
                sp_world_toast(g, "The village campfire crackles warmly. (HP already full!)");
            }
            return;
        }
    }

    if (g->zone == ZONE_ISLAND) {
        /* Mission Kiosk (162, 56) */
        if (dist2d(g->px, g->pz, 162.0f, 56.0f) < 6.5f) {
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0; return;
        }
        /* Coffee Shop "Sprawl Roast" (140, 48) -> Mina or buy coffee */
        if (dist2d(g->px, g->pz, 140.0f, 52.0f) < 6.5f) {
            sp_npc_open_chat(g, 0); return;
        }
        /* General Shop (142, 74) */
        if (dist2d(g->px, g->pz, 142.0f, 70.0f) < 6.5f) {
            g->ui_mode = UI_SHOP; g->ui_cursor = 0; return;
        }
        /* Harbor Inn Front Door (112, 69.5) -> Enter 4-Bed Inn! */
        if (dist2d(g->px, g->pz, 112.0f, 70.0f) < 6.2f) {
            g->return_x = 112.0f; g->return_z = 67.0f;
            sp_world_load_inn(g);
            sp_followers_warp_to_player(g);
            sp_net_sync_world(g);
            return;
        }
    } else if (g->zone == ZONE_INN) {
        /* Any of the 4 Beds? */
        for (int i = 0; i < g->nprops; i++) {
            if (g->props[i].kind == PROP_BED && dist2d(g->px, g->pz, g->props[i].x, g->props[i].z) < 3.4f) {
                g->ui_mode = UI_INN_BED; g->ui_cursor = 0; return;
            }
        }
        /* Exit Inn Door at bottom wall (16, 21) -> face outside door cleanly! */
        if (g->pz > 19.0f && fabsf(g->px - 16.0f) < 4.0f) {
            if (g->is_custom_map && g->custom_map_file[0]) {
                sp_cmap_load_file(g, g->custom_map_file, g->return_x, g->return_z, true);
            } else {
                sp_world_load_island(g, 112.0f, 67.5f);
            }
            g->pyaw = 270.0f;
            g->cam_yaw = 90.0f; /* Camera looks toward the Inn exterior door! */
            sp_followers_warp_to_player(g);
            sp_net_sync_world(g);
            return;
        }
    } else if (g->zone == ZONE_MISSION) {
        for (int i = 0; i < g->nprops; i++) {
            if (g->props[i].kind == PROP_PORTAL && dist2d(g->px, g->pz, g->props[i].x, g->props[i].z) < 3.6f) {
                sp_world_load_island(g, 156.0f, 60.0f);
                g->pyaw = 180.0f;
                g->cam_yaw = 180.0f;
                sp_followers_warp_to_player(g);
                sp_net_sync_world(g);
                sp_world_toast(g, "Returned to Sprawl Isle! Visit Bram to sell your loot!");
                return;
            }
        }
    }

    sp_world_toast(g, "Move closer to an NPC, Kiosk, Shop, Inn Door, Bed, or Portal!");
}

/* ── Enemy AI, 3D Arrows, Bone-Quake & Dread Lancer Joust-Pike Charge ───── */
static void damage_player(sp_game_t *g, int raw_dmg) {
    if (g->invuln_t > 0.0f) return;
    int red = g->armor_tier * 3;
    int dmg = raw_dmg - red;
    if (dmg < 2) dmg = 2;
    g->hp -= dmg;
    g->invuln_t = 0.65f;
    char txt[16]; snprintf(txt, sizeof(txt), "-%d", dmg);
    sp_world_add_float(g, g->px, g->py + 2.2f, g->pz, txt, sp_rgb565(255, 86, 86));

    if (g->hp <= 0) {
        g->hp = g->max_hp;
        sp_world_load_island(g, 112.0f, 67.5f);
        sp_world_toast(g, "Woke up safe outside Four Bunks Inn! Full HP restored.");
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
        float d = sqrtf(dx * dx + dz * dz);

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
            } else if (d < 16.0f && d > 5.0f && e->atk_cd <= 0.0f) {
                e->state = 1; e->state_t = 0.70f;
                sp_world_add_float(g, e->x, e->y + 2.9f, e->z, "PIKE CHARGE!", sp_rgb565(255, 134, 72));
                continue;
            }
        }

        /* Standard Chase / Ranged / Bone-Quake Behavior */
        float aggro = e->is_wild ? 12.0f : 22.0f;
        if (d < aggro && d > 0.01f) {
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
            } else if (!ranged && d < 1.9f && e->atk_cd <= 0.0f) {
                damage_player(g, e->atk);
                e->atk_cd = 1.15f;
            } else if (!ranged || d > 7.5f) {
                float step = e->speed * dt;
                float nx = e->x + (dx / d) * step;
                float nz = e->z + (dz / d) * step;
                /* Keep wild monsters safely on the West Wild Perimeter (x < 81) */
                if (!e->is_wild || nx < 81.0f) {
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
                if (nx < 81.0f && sp_world_is_walkable(g, nx, nz, 0.6f)) {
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
        if (p->kind == 3) {
            /* Expanding 360 Bone-Quake ring */
            p->radius += dt * 7.5f;
            float d = dist2d(p->x, p->z, g->px, g->pz);
            if (fabsf(d - p->radius) < 1.1f) damage_player(g, p->dmg);
        } else {
            p->x += p->vx * dt;
            p->z += p->vz * dt;
            if (!sp_world_is_walkable(g, p->x, p->z, 0.25f)) { p->active = false; continue; }
            if (p->from_player) {
                /* Hit Practice Dummies with ranged spells/arrows! */
                int dcnt = 0;
                for (int k = 0; k < g->nprops; k++) {
                    sp_prop_t *pr = &g->props[k];
                    if (pr->kind == PROP_DUMMY) {
                        if (dist2d(p->x, p->z, pr->x, pr->z) < 1.3f) {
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
                /* Hit Enemies with player's 360-degree spells/arrows! */
                for (int k = 0; k < SP_MAX_ENEMIES; k++) {
                    sp_enemy_t *en = &g->enemies[k];
                    if (!en->active) continue;
                    float rad = en->is_boss ? 1.8f : 1.35f;
                    if (dist2d(p->x, p->z, en->x, en->z) < rad) {
                        hit_enemy(g, en, p->dmg);
                        p->active = false;
                        break;
                    }
                }
            } else if (dist2d(p->x, p->z, g->px, g->pz) < 1.05f) {
                damage_player(g, p->dmg);
                p->active = false;
            }
        }
    }
}

/* ── 3D Scene Rendering (Proper T * R * S Matrix Composition for 360 Rotation!) ── */
static void draw_mesh_at(e3d_t *e, const e3d_mesh *m, float x, float y, float z,
                         float yaw_deg, float sx, float sy, float sz, int32_t color_override, uint32_t flags) {
    if (!m) return;
    e3d_object o;
    e3d_object_init(&o, m);
    e3d_mat mt, mr, ms;
    e3d_move(&mt, x, y, z);
    o.m = mt;
    if (yaw_deg != 0.0f) {
        e3d_rotate(&mr, 0.0f, yaw_deg, 0.0f);
        e3d_mul(&o.m, &mr);
    }
    if (sx != 1.0f || sy != 1.0f || sz != 1.0f) {
        e3d_scale(&ms, sx, sy, sz);
        e3d_mul(&o.m, &ms);
    }
    o.flags = flags;
    o.color = color_override;
    e3d_draw(e, &o);
}

static void render_3d_scene(sp_game_t *g) {
    /* Third-person chase camera behind player */
    float rad = g->cam_yaw * (3.1415926f / 180.0f);
    e3d_camera *cam = e3d_cam(g->e3d);
    cam->pos[0] = g->px - cosf(rad) * g->cam_dist;
    cam->pos[1] = g->py + (g->zone == ZONE_INN ? 5.6f : 7.8f);
    cam->pos[2] = g->pz - sinf(rad) * g->cam_dist;
    cam->heading = g->cam_yaw;
    cam->pitch   = (g->zone == ZONE_INN) ? -25.0f : -27.0f;
    cam->tilt    = 0.0f;

    e3d_begin(g->e3d, g->fb, g->fb_w);

    /* Gentle lantern/crystal halos at night or in caves/castles (warmth 0..7 so NO green blowout!) */
    bool halos_on = e3d_params_get(g->e3d)->dark_halo;
    if (halos_on) {
        e3d_add_halo(g->e3d, g->px, g->py + 1.8f, g->pz, 16.0f, 0);
    }

    /* Camera forward/right basis for fast frustum-cone culling (skips everything behind camera!) */
    float cfx = cosf(rad), cfz = sinf(rad);
    float crx = -cfz, crz = cfx;
    float cam_x = cam->pos[0], cam_z = cam->pos[2];

    /* 3-Tier Preloaded LOD + Wider Player-Centered Trigger Radii (so landmarks pre-draw well before you walk up!) */
    int dd = (g->draw_dist <= 2) ? (int)g->draw_dist : 1;
    static const float near_ch_d[3] = { 34.0f, 48.0f, 70.0f }; /* Tier 0: Full 1:1 textured detail (from PLAYER!) */
    static const float mid_ch_d[3]  = { 62.0f, 80.0f, 104.0f };/* Tier 1: Preloaded 2x2 textured Mid-LOD */
    static const float big_d[3]     = { 42.0f, 56.0f, 74.0f }; /* Buildings & Portals (from PLAYER!) */
    static const float mid_d[3]     = { 32.0f, 42.0f, 56.0f }; /* Trees, Lamps, Campfires (from PLAYER!) */
    static const float sm_d[3]      = { 24.0f, 32.0f, 44.0f }; /* Bushes, Animals, Items (from PLAYER!) */
    static const float ent_d[3]     = { 34.0f, 44.0f, 58.0f }; /* NPCs & Enemies (from PLAYER!) */

    /* Textured Sparkling Ocean + 3-Tier Preloaded Terrain Chunks (Squared-dist -> zero sqrtf in hot loops!) */
    float near_ch_d2 = near_ch_d[dd] * near_ch_d[dd];
    float mid_ch_d2  = mid_ch_d[dd] * mid_ch_d[dd];
    float far_ch_d2  = 135.0f * 135.0f;
    if (g->ocean_mesh) draw_mesh_at(g->e3d, g->ocean_mesh, 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
    for (int i = 0; i < g->nchunks; i++) {
        float vx = g->chunk_cx[i] - cam_x, vz = g->chunk_cz[i] - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -26.0f) continue;
        float side = fabsf(vx * crx + vz * crz);
        if (side > (fwd > 0.0f ? fwd * 1.15f : 0.0f) + 28.0f) continue;

        float pdx = g->chunk_cx[i] - g->px, pdz = g->chunk_cz[i] - g->pz;
        float pd2 = pdx * pdx + pdz * pdz;
        if (pd2 <= near_ch_d2) {
            draw_mesh_at(g->e3d, g->terrain_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        } else if (g->far_lod && g->mid_chunks[i] && pd2 <= mid_ch_d2) {
            draw_mesh_at(g->e3d, g->mid_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        } else if (g->far_lod && g->lod_chunks[i] && pd2 <= far_ch_d2) {
            draw_mesh_at(g->e3d, g->lod_chunks[i], 0, 0, 0, 0, 1, 1, 1, -1, E3D_NO_SHADOW);
        }
    }

    /* Static Props (Player-Centered Pre-Draw Radius, Zero-sqrtf culling, Thin-Client Boost!) */
    int added_halos = 0;
    float sm_scale = (g->lan_role == LAN_CLIENT && dd <= 1) ? 0.85f : 1.0f;
    float big_d2 = big_d[dd] * big_d[dd];
    float mid_d2 = mid_d[dd] * mid_d[dd];
    float sm_d2  = (sm_d[dd] * sm_scale) * (sm_d[dd] * sm_scale);
    float plq_d2 = 22.0f * 22.0f;
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        float vx = p->x - cam_x, vz = p->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -8.0f) continue;
        bool is_big = (p->kind >= PROP_COFFEE_SHOP && p->kind <= PROP_COTTAGE) ||
                      p->kind == PROP_TOWNHOME || p->kind == PROP_GUILD_HALL || p->kind == PROP_PORTAL;
        bool is_small = (p->kind == PROP_BUSH || p->kind >= PROP_ANIMAL_CAT ||
                         (p->kind >= PROP_ITEM_COFFEE && p->kind <= PROP_ITEM_CHEST));
        float pdx = p->x - g->px, pdz = p->z - g->pz;
        float d2 = pdx * pdx + pdz * pdz;
        float max_d2 = (p->kind == PROP_PLAQUE) ? plq_d2 : (is_big ? big_d2 : (is_small ? sm_d2 : mid_d2));
        if (d2 > max_d2) continue;
        float side = fabsf(vx * crx + vz * crz);
        if (side > (fwd > 0.0f ? fwd * 1.05f : 0.0f) + (is_big ? 13.0f : 8.0f)) continue;

        /* Night Light Halos capped to 4 closest lights within 24m (keeps night FPS silky smooth!) */
        if (halos_on && added_halos < 4 && d2 < 24.0f * 24.0f) {
            if (p->kind == PROP_LANTERN) {
                e3d_add_halo(g->e3d, p->x, p->y + 2.8f, p->z, 11.5f, 6);
                added_halos++;
            } else if (p->kind == PROP_CAMPFIRE) {
                float flick = 11.5f + 1.2f * sinf(g->sim_time * 7.0f + p->x);
                e3d_add_halo(g->e3d, p->x, p->y + 1.3f, p->z, flick, 6);
                added_halos++;
            } else if (p->kind == PROP_CRYSTAL_LAMP || p->kind == PROP_CRYSTAL) {
                e3d_add_halo(g->e3d, p->x, p->y + 2.4f, p->z, 10.5f, 0);
                added_halos++;
            } else if (p->kind == PROP_PORTAL) {
                e3d_add_halo(g->e3d, p->x, p->y + 2.4f, p->z, 13.5f, 0);
                added_halos++;
            }
        }

        const e3d_mesh *pm = NULL;
        float bob = 0.0f;
        float yaw = p->yaw;
        int32_t col = -1;
        switch (p->kind) {
            case PROP_TREE:           pm = g_mesh.tree; break;
            case PROP_PINE:           pm = g_mesh.pine; break;
            case PROP_PALM:           pm = g_mesh.palm; break;
            case PROP_CHERRY_TREE:    pm = g_mesh.cherry_tree; break;
            case PROP_WILLOW_TREE:    pm = g_mesh.willow_tree; break;
            case PROP_BUSH:
                if (p->hit_flash > 0 && --p->hit_flash == 0) p->variant = 1; /* Berries regrow! */
                pm = (p->variant == 1) ? g_mesh.bush_berries : g_mesh.bush;
                break;
            case PROP_ROCK:           pm = g_mesh.rock; break;
            case PROP_STALAGMITE:     pm = g_mesh.stalagmite; break;
            case PROP_CRYSTAL:        pm = g_mesh.crystal; break;
            case PROP_PILLAR:         pm = g_mesh.pillar; break;
            case PROP_LANTERN:        pm = g_mesh.lantern; break;
            case PROP_CAMPFIRE:       pm = g_mesh.campfire; break;
            case PROP_CRYSTAL_LAMP:   pm = g_mesh.crystal_lamp; break;
            case PROP_PLAQUE:         pm = g_mesh.plaque; break;
            case PROP_MSG_POST:       pm = g_mesh.msg_post; break;
            case PROP_COFFEE_SHOP:    pm = g_mesh.coffee_shop; break;
            case PROP_GEN_SHOP:       pm = g_mesh.gen_shop; break;
            case PROP_INN_EXT:        pm = g_mesh.inn_ext; break;
            case PROP_BARN:           pm = g_mesh.barn; break;
            case PROP_SHED:           pm = g_mesh.shed; break;
            case PROP_KIOSK:          pm = g_mesh.kiosk; break;
            case PROP_COTTAGE:        pm = g_mesh.cottage; break;
            case PROP_TOWNHOME:       pm = g_mesh.townhome; break;
            case PROP_GUILD_HALL:     pm = g_mesh.guild_hall; break;
            case PROP_ITEM_COFFEE:    pm = g_mesh.item_coffee; bob = 0.16f * sinf(g->sim_time * 3.0f); break;
            case PROP_ITEM_POTION:    pm = g_mesh.item_potion; bob = 0.16f * sinf(g->sim_time * 3.0f); break;
            case PROP_ITEM_CHEST:     pm = g_mesh.mimic_closed; break;
            case PROP_COFFEE_TABLE:   pm = g_mesh.coffee_table; break;
            case PROP_CROP_PLOT:      pm = g_mesh.crop_plot; break;
            case PROP_DUMMY:          pm = g_mesh.dummy; if (p->hit_flash > 0) { col = 0xFFFFFF; p->hit_flash--; } break;
            case PROP_OBSTACLE_BOX:   pm = g_mesh.obstacle_box; break;
            case PROP_BED:            pm = g_mesh.bed; break;
            case PROP_ARCH:           pm = g_mesh.arch; break;
            case PROP_PORTAL:         pm = g_mesh.portal; break;
            case PROP_ANIMAL_CAT:     pm = g_mesh.animal_cat;     bob = 0.04f * fabsf(sinf(g->sim_time * 2.4f + i)); yaw += 14.0f * sinf(g->sim_time * 0.7f + i); break;
            case PROP_ANIMAL_DOG:     pm = g_mesh.animal_dog;     bob = 0.05f * fabsf(sinf(g->sim_time * 3.2f + i)); yaw += 18.0f * sinf(g->sim_time * 0.9f + i); break;
            case PROP_ANIMAL_SHEEP:   pm = g_mesh.animal_sheep;   bob = 0.03f * fabsf(sinf(g->sim_time * 1.5f + i)); yaw += 10.0f * sinf(g->sim_time * 0.4f + i); break;
            case PROP_ANIMAL_CHICKEN: pm = g_mesh.animal_chicken; bob = 0.06f * fabsf(sinf(g->sim_time * 4.5f + i)); yaw += 28.0f * sinf(g->sim_time * 1.4f + i); break;
            case PROP_ANIMAL_DEER:    pm = g_mesh.animal_deer;    bob = 0.03f * fabsf(sinf(g->sim_time * 1.8f + i)); yaw += 12.0f * sinf(g->sim_time * 0.5f + i); break;
        }
        float sx = 1.0f, sy = 1.0f, sz = 1.0f;
        /* Subtle deterministic scale + rotational variety for trees, bushes & boulders (0 extra RAM!) */
        if (p->kind == PROP_TREE || p->kind == PROP_PINE || p->kind == PROP_PALM ||
            p->kind == PROP_CHERRY_TREE || p->kind == PROP_WILLOW_TREE ||
            p->kind == PROP_BUSH || p->kind == PROP_ROCK) {
            uint32_t hv = (uint32_t)((int)(p->x * 13.0f) * 73856093 ^ (int)(p->z * 17.0f) * 19349663);
            sx = 0.88f + (float)(hv & 31u) * (0.24f / 31.0f);
            sy = 0.86f + (float)((hv >> 5) & 31u) * (0.28f / 31.0f);
            sz = 0.88f + (float)((hv >> 10) & 31u) * (0.24f / 31.0f);
        }
        draw_mesh_at(g->e3d, pm, p->x, p->y + bob, p->z, yaw, sx, sy, sz, col, E3D_NO_SHADOW);
    }

    /* Named Island Community NPCs (Frustum Culled; skip static twin while recruited as Follower!) */
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        float vx = n->x - cam_x, vz = n->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -4.0f || dist2d(n->x, n->z, g->px, g->pz) > ent_d[dd]) continue;
        if (fabsf(vx * crx + vz * crz) > fwd * 1.05f + 5.0f) continue;
        float sy = n->sitting ? 0.80f : 1.0f;
        const e3d_mesh *nm = (n->model_id < 6) ? g_mesh.hero_cls[n->model_id] : g_mesh.npc_cls[(n->model_id - 6) % 6];
        draw_mesh_at(g->e3d, nm, n->x, n->y, n->z, n->yaw, 1.0f, sy, 1.0f, -1, E3D_NO_SHADOW);
    }

    /* Local Player Avatar (Fighter / Archmage / Priest / Paladin / Gadgeteer / Ranger!) */
    float psy = (g->sit_timer > 0.0f) ? 0.80f : 1.0f;
    int pcls = ((int)g->hero_class >= 0 && (int)g->hero_class < CLASS_COUNT) ? (int)g->hero_class : 0;
    const e3d_mesh *pmesh = (g->atk_anim > 0.0f) ? g_mesh.hero_swing[pcls] : g_mesh.hero_cls[pcls];
    draw_mesh_at(g->e3d, pmesh, g->px, g->py, g->pz, g->pyaw, 1.0f, psy, 1.0f, -1, E3D_NO_SHADOW);

    /* Active AI Party Followers (Solo or Host-owned companions!) */
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        sp_follower_t *f = &g->followers[i];
        if (!f->active) continue;
        int fcls = ((int)f->hero_class >= 0 && (int)f->hero_class < CLASS_COUNT) ? (int)f->hero_class : 0;
        const e3d_mesh *fm = (f->atk_anim > 0.0f) ? g_mesh.hero_swing[fcls] : g_mesh.hero_cls[fcls];
        float fsy = (f->ko_timer > 0.0f) ? 0.55f : 1.0f;
        int32_t fcol = (f->hit_flash > 0.0f) ? 0xFF8888 : -1;
        draw_mesh_at(g->e3d, fm, f->x, f->y, f->z, f->yaw, 1.0f, fsy, 1.0f, fcol, E3D_NO_SHADOW);
    }

    /* Remote LAN Party Players & Host-Synced Followers (Show their exact Hero Class model!) */
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        sp_peer_t *pr = &g->peers[i];
        if (!pr->active || i == g->my_slot || pr->zone != (uint8_t)g->zone) continue;
        int rcls = (pr->hero_class < CLASS_COUNT) ? pr->hero_class : 0;
        const e3d_mesh *rm = pr->atk_anim ? g_mesh.hero_swing[rcls] : g_mesh.hero_cls[rcls];
        draw_mesh_at(g->e3d, rm, pr->x, pr->y, pr->z, pr->yaw, 1, 1, 1, -1, E3D_NO_SHADOW);
    }

    /* Enemies (Frustum Culled!) */
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active) continue;
        float vx = e->x - cam_x, vz = e->z - cam_z;
        float fwd = vx * cfx + vz * cfz;
        if (fwd < -4.0f || dist2d(e->x, e->z, g->px, g->pz) > ent_d[dd]) continue;
        if (fabsf(vx * crx + vz * crz) > fwd * 1.05f + 5.0f) continue;
        const e3d_mesh *em = g_mesh.slime;
        int32_t col = (e->hit_flash > 0.0f) ? 0xFFFFFF : -1;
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
        }
        draw_mesh_at(g->e3d, em, e->x, e->y, e->z, e->yaw, 1, 1, 1, col, E3D_NO_SHADOW);
    }

    /* Projectiles (3D Arrows, Arcane/Holy/Magic Bolts, Bone-Quake Shockwave) */
    for (int i = 0; i < SP_MAX_PROJ; i++) {
        sp_proj_t *p = &g->projs[i];
        if (!p->active) continue;
        if (p->kind == 0)      draw_mesh_at(g->e3d, g_mesh.arrow_3d, p->x, p->y, p->z, p->yaw, 1, 1, 1, -1, E3D_NO_SHADOW);
        else if (p->kind == 1) draw_mesh_at(g->e3d, g_mesh.magic_bolt, p->x, p->y, p->z, 0, 1, 1, 1, -1, E3D_UNLIT | E3D_NO_SHADOW);
        else if (p->kind == 2) {
            int32_t pcol = (g->hero_class == CLASS_PRIEST) ? 0xFFE670 :
                           (g->hero_class == CLASS_GADGETEER) ? 0xFF9C42 : 0x70E8FF;
            draw_mesh_at(g->e3d, g_mesh.magic_bolt, p->x, p->y, p->z, 0, 0.9f, 0.9f, 0.9f, pcol, E3D_UNLIT | E3D_NO_SHADOW);
        }
        else if (p->kind == 3) draw_mesh_at(g->e3d, g_mesh.shock_ring, p->x, p->y, p->z, 0, p->radius, 1, p->radius, -1, E3D_UNLIT | E3D_NO_SHADOW);
    }

    e3d_end(g->e3d);
}

/* ── Main Entry Point ───────────────────────────────────────────────────── */
int main(int argc, char **argv) {
    (void)argc; (void)argv;
    sp_game_t *g = &g_game;
    memset(g, 0, sizeof(*g));

    papp_disp_info_t dinfo;
    papp_disp_info(&dinfo);
    int disp_w = dinfo.width > 0 ? dinfo.width : 1024;
    int disp_h = dinfo.height > 0 ? dinfo.height : 600;
    /* Anti-flicker + 2x FPS on 1280x720 rotated 5" P4: render exact 16:9 960x540 -> hardware PPA FIT! */
    bool use_fit_hd = (disp_w >= 1200 && disp_h >= 700);
    g->fb_w = use_fit_hd ? 960 : disp_w;
    g->fb_h = use_fit_hd ? 540 : disp_h;

    papp_surface_cfg_t scfg = {
        .width = g->fb_w,
        .height = g->fb_h,
        .format = PAPP_PIXFMT_RGB565,
        .scale = use_fit_hd ? PAPP_SCALE_FIT_ASPECT : PAPP_SCALE_NONE,
        .buffers = 2,
    };
    papp_surface_t *surf = papp_disp_surface_create(&scfg);
    if (!surf) return 1;

    g->e3d = e3d_create(g->fb_w, g->fb_h, 2);
    e3d_set_render_scale(g->e3d, 67);
    e3d_set_background_rows(g->e3d, sp_world_sky_row, g);
    e3d_params *pm = e3d_params_get(g->e3d);
    pm->shadows = false;
    pm->dither = false;
    pm->fog_keep_bg = true;

    sp_meshes_init(g->e3d);

    /* Initial Player & Display Preferences */
    snprintf(g->player_name, sizeof(g->player_name), "Explorer");
    g->max_hp = 100; g->hp = 100;
    g->level = 1; g->xp = 0; g->xp_next = 100; g->monsters_slain = 0;
    g->gold = 45;
    g->coffee = 2; /* Start with 2 Hot Coffees ready to share with island NPCs! */
    g->potions = 2;
    g->cam_dist = 13.5f;
    g->cam_yaw = 270.0f;
    g->pyaw = 270.0f;
    g->time_of_day = 10.5f;
    g->day_count = 1;
    g->weather = WEATHER_CLEAR;
    g->weather_timer = 70.0f;
    g->sit_npc_id = -1;
    g->render_scale = 67;
    g->aa_mode = 0;
    g->draw_dist = 1; /* Mid by default (Near / Mid / Full in MENU [M]) */
    g->fog_mode = 2;  /* Mid by default (OFF / Near / Mid / Full in MENU [M]) */
    g->far_lod = true;/* Preloaded Skyrim-style 4x4 Far-LOD color bleed into fog! */
    g->show_fps = true;
    g->brightness_lvl = 2; /* 100% default (60/80/100/120/145%) */
    g->audio_vol = 75;     /* Crisp 22kHz RPG SFX enabled by default; BGM toggleable in MENU [M]! */
    g->audio_mode = 1;     /* 1=SFX Only (Music OFF by default) */

    sp_audio_init(g);
    sp_npcs_init(g);
    sp_net_init(g);
    if (sp_world_load_save(g)) {
        sp_world_load_name(g); /* Always reuse saved Player Name if set! */
        e3d_set_render_scale(g->e3d, g->render_scale);
        e3d_set_aa(g->e3d, g->aa_mode);
        char wmsg[88];
        snprintf(wmsg, sizeof(wmsg), "Welcome back, %.15s! Woke up right where you left off.", g->player_name);
        sp_world_toast(g, wmsg);
    } else {
        sp_world_load_name(g);
        sp_world_load_island(g, 132.0f, 60.0f); /* Spawn right in Cozy Sprawl Village Square! */
        char wmsg[96];
        snprintf(wmsg, sizeof(wmsg), "Welcome to Sprawl Isle, %.15s! Open MENU [M] to set your name!", g->player_name);
        sp_world_toast(g, wmsg);
    }

    uint64_t prev_us = papp_time_us();
    int fps_frames = 0;
    uint64_t fps_t0 = prev_us;

    while (!papp_exit_requested() && !g->quit_requested) {
        uint64_t now_us = papp_time_us();
        float dt = (float)(now_us - prev_us) * 1e-6f;
        prev_us = now_us;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.08f)  dt = 0.08f;
        g->sim_time += dt;

        fps_frames++;
        if (now_us - fps_t0 >= 500000ULL) {
            g->fps = (float)fps_frames * 1000000.0f / (float)(now_us - fps_t0);
            fps_frames = 0; fps_t0 = now_us;
        }

        /* ── Input Poll (Gamepad + Keyboard + Mouse + Touch) ────────────── */
        papp_gamepad_t gp;
        memset(&gp, 0, sizeof(gp));
        papp_input_gamepad(0, &gp);
        uint32_t btns = gp.buttons;
        uint32_t newly = btns & ~g->prev_btns;
        g->prev_btns = btns;

        /* Poll keyboard events for direct PC typing & hotkeys */
        char typed_ch = 0;
        bool bs_ev = false, enter_ev = false, esc_ev = false;
        bool k_chat = false, k_emote = false, k_lan = false, k_party = false, k_menu = false, k_cls = false;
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
                    if (ev.code == 23) k_chat = true;  /* T */
                    else if (ev.code == 8) k_emote = true; /* E */
                    else if (ev.code == 15) k_lan = true;  /* L */
                    else if (ev.code == 19) k_party = true;/* P = Party & Followers! */
                    else if (ev.code == 6) k_cls = true;   /* C = Cycle Hero Class! */
                    else if (ev.code == 16 || ev.code == 41) k_menu = true; /* M / Esc */
                }
            }
        }
        if (esc_ev) newly |= PAPP_BTN_B;

        /* Touch / Left-click input */
        papp_touch_point_t pt[2];
        int nt = papp_disp_touch(surf, pt, 2);
        bool t_down = (nt > 0);
        bool t_press = t_down && !g->touch_was_down;
        g->touch_was_down = t_down;

        bool ui_consumed = false;
        if (t_down || t_press) {
            ui_consumed = sp_ui_handle_touch(g, pt[0].x, pt[0].y, t_press, t_down);
            /* Check HUD HIT / ACT buttons directly when in gameplay */
            if (!ui_consumed && t_press && g->ui_mode == UI_NONE) {
                int bw = (g->fb_w >= 800) ? 88 : 66;
                int bh = (g->fb_w >= 800) ? 44 : 34;
                int hx0 = g->fb_w - bw - 14, hy0 = g->fb_h - bh - 14;
                int ax0 = g->fb_w - bw * 2 - 24, ay0 = hy0;
                if (pt[0].x >= hx0 && pt[0].x < hx0 + bw && pt[0].y >= hy0 && pt[0].y < hy0 + bh) {
                    do_player_attack(g);
                } else if (pt[0].x >= ax0 && pt[0].x < ax0 + bw && pt[0].y >= ay0 && pt[0].y < ay0 + bh) {
                    do_interact(g);
                }
            }
        } else {
            sp_ui_handle_touch(g, 0, 0, false, false);
        }

        if (g->ui_mode != UI_NONE) {
            sp_ui_handle_buttons(g, newly, typed_ch, bs_ev, enter_ev);
        } else {
            /* Gameplay hotkeys */
            if (k_chat)  sp_ui_open_kb(g, 0, "");
            if (k_emote) { g->ui_mode = UI_EMOTE; g->ui_cursor = 0; }
            if (k_lan)   { g->ui_mode = UI_LAN_LOBBY; g->ui_cursor = 0; sp_net_scan_lan(g); }
            if (k_party) { g->ui_mode = UI_PARTY; g->ui_cursor = 0; }
            if (k_cls) {
                g->hero_class = (sp_class_t)((g->hero_class + 1) % CLASS_COUNT);
                static const char *cnames[CLASS_COUNT] = { "Fighter", "Archmage", "Priestess", "Paladin", "Gadgeteer", "Ranger", "Boxer" };
                char cm[48]; snprintf(cm, sizeof(cm), "Hero Class: %s!", cnames[g->hero_class]);
                sp_world_toast(g, cm);
            }
            if (k_menu || (newly & PAPP_BTN_START)) { g->ui_mode = UI_PAUSE; g->ui_cursor = 0; }
            if (newly & (PAPP_BTN_X | PAPP_BTN_B)) do_player_attack(g);
            if (newly & PAPP_BTN_A) do_interact(g);
            if (newly & PAPP_BTN_Y) { g->ui_mode = UI_EMOTE; g->ui_cursor = 0; }

            /* Analog stick + D-pad + Circle Pad + Camera rotate */
            float mx = (float)gp.lx / 32767.0f;
            float mz = (float)gp.ly / 32767.0f;
            if (fabsf(mx) < 0.18f) mx = 0.0f;
            if (fabsf(mz) < 0.18f) mz = 0.0f;
            if (btns & PAPP_BTN_LEFT)  mx -= 1.0f;
            if (btns & PAPP_BTN_RIGHT) mx += 1.0f;
            if (btns & PAPP_BTN_UP)    mz -= 1.0f;
            if (btns & PAPP_BTN_DOWN)  mz += 1.0f;
            if (g->pad_dragging) { mx += g->pad_jx; mz += g->pad_jy; }

            /* 360-degree Camera rotation (R-stick, L1/R1, <CAM/CAM> touch, Q/R keys, or screen drag!) */
            float rx = (float)gp.rx / 32767.0f;
            bool turned_cam = false;
            if (fabsf(rx) > 0.18f) { g->cam_yaw += rx * 135.0f * dt; turned_cam = true; }
            if ((btns & PAPP_BTN_L1) || g->cam_btn_dir < 0 || papp_input_key_down(20)) { g->cam_yaw -= 120.0f * dt; turned_cam = true; } /* Q = HID 20 */
            if ((btns & PAPP_BTN_R1) || g->cam_btn_dir > 0 || papp_input_key_down(21)) { g->cam_yaw += 120.0f * dt; turned_cam = true; } /* R = HID 21 */
            if (g->cam_dragging) turned_cam = true;
            while (g->cam_yaw < 0.0f) g->cam_yaw += 360.0f;
            while (g->cam_yaw >= 360.0f) g->cam_yaw -= 360.0f;

            float mag = sqrtf(mx * mx + mz * mz);
            if (mag > 0.12f) {
                if (mag > 1.0f) { mx /= mag; mz /= mag; }
                g->sit_timer = 0.0f;
                /* Camera-relative 360-degree horizontal movement & facing */
                float crad = g->cam_yaw * (3.1415926f / 180.0f);
                float fwd_x = cosf(crad), fwd_z = sinf(crad);
                float rgt_x = -fwd_z,     rgt_z = fwd_x;
                float vx = (fwd_x * (-mz) + rgt_x * mx) * 8.2f;
                float vz = (fwd_z * (-mz) + rgt_z * mx) * 8.2f;
                g->pyaw = atan2f(vz, vx) * (180.0f / 3.1415926f);

                float nx = g->px + vx * dt;
                float nz = g->pz + vz * dt;
                if (sp_world_is_walkable(g, nx, g->pz, 0.55f)) g->px = nx;
                if (sp_world_is_walkable(g, g->px, nz, 0.55f)) g->pz = nz;
                g->py = sp_world_height_at(g, g->px, g->pz);
            } else if (turned_cam) {
                /* When aiming the camera while standing still, turn hero to aim & fight in that direction! */
                g->pyaw = g->cam_yaw;
            }
        }

        /* ── Update Timers, Environment, NPCs, Enemies & LAN Cross-Play ── */
        if (g->atk_cd > 0.0f) g->atk_cd -= dt;
        if (g->atk_anim > 0.0f) g->atk_anim -= dt;
        if (g->invuln_t > 0.0f) g->invuln_t -= dt;
        if (g->sit_timer > 0.0f) g->sit_timer -= dt;
        if (g->toast_t > 0.0f) g->toast_t -= dt;
        if (g->zone_banner_t > 0.0f) g->zone_banner_t -= dt;
        if (g->my_balloon_t > 0.0f) g->my_balloon_t -= dt;
        for (int i = 0; i < SP_MAX_FLOATS; i++) {
            if (g->floats[i].active) {
                g->floats[i].y += dt * 1.4f;
                g->floats[i].life -= dt;
                if (g->floats[i].life <= 0.0f) g->floats[i].active = false;
            }
        }

        sp_world_update_env(g, dt);
        sp_npcs_update(g, dt);
        sp_followers_update(g, dt);
        update_enemies_and_projs(g, dt);
        sp_cmap_check_region_edges(g, dt);
        sp_net_tick(g, dt);
        sp_audio_tick(g);

        /* ── Render Frame ───────────────────────────────────────────────── */
        int stride = g->fb_w;
        g->fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (g->fb) {
            render_3d_scene(g);
            sp_ui_draw_hud_and_world_labels(g);
            sp_ui_draw_modals(g);
            papp_disp_present(surf);
        }
    }

    sp_audio_shutdown();
    sp_net_shutdown(g);
    sp_world_free_meshes(g);
    sp_meshes_free();
    e3d_destroy(g->e3d);
    papp_disp_surface_destroy(surf);
    return 0;
}
