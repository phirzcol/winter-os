/*
 * sprawl_custom_map.c — Loads Small/Medium/Large .spmap worlds built in the PC World Builder,
 * wires role-distinct buildings & branching NPCs, and streams linked regions seamlessly!
 */
#include "sprawl_custom_map.h"
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "sprawl_net.h"
#include "sprawl_audio.h"
#include "papp/papp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

bool sp_ferry_is_portal(const sp_portal_t *pt) {
    if (!pt || !pt->label[0]) return false;
    const char *s = pt->label;
    for (; *s; s++) {
        if (tolower((unsigned char)s[0]) == 'f' &&
            tolower((unsigned char)s[1]) == 'e' &&
            tolower((unsigned char)s[2]) == 'r' &&
            tolower((unsigned char)s[3]) == 'r' &&
            tolower((unsigned char)s[4]) == 'y') return true;
    }
    return false;
}

/* Scan 16 compass rays from a shoreline dock point to find the clearest open-ocean heading! */
static float find_seaward_angle_deg(const sp_game_t *g, float px, float pz) {
    float best_score = -1e9f;
    float best_deg = 90.0f;
    for (int k = 0; k < 16; k++) {
        float deg = (float)k * 22.5f;
        float rad = deg * (3.1415926f / 180.0f);
        float dx = cosf(rad), dz = sinf(rad);
        float score = 0.0f;
        for (int step = 2; step <= 8; step++) {
            float sx = px + dx * ((float)step * 2.4f);
            float sz = pz + dz * ((float)step * 2.4f);
            int tx = (int)floorf(sx / SP_TILE_SIZE);
            int tz = (int)floorf(sz / SP_TILE_SIZE);
            if (tx < 1 || tx >= g->map_w - 1 || tz < 1 || tz >= g->map_h - 1) {
                score += 1.5f;
                continue;
            }
            uint8_t t = g->tiles[tz * g->map_w + tx];
            float h = g->heights[tz * g->map_w + tx];
            if (t == TILE_OCEAN) score += 3.0f - h;
            else score -= (2.0f + h * 1.2f);
        }
        if (score > best_score) {
            best_score = score;
            best_deg = deg;
        }
    }
    return best_deg;
}

static void spawn_ferry_docks_and_boats(sp_game_t *g) {
    if (g->is_underground) return;
    for (int i = 0; i < g->nportals; i++) {
        const sp_portal_t *pt = &g->portals[i];
        if (!sp_ferry_is_portal(pt)) continue;

        /* Remove any generic blue portal arch sitting on top of the ferry shoreline */
        for (int k = 0; k < g->nprops; k++) {
            if (g->props[k].kind == PROP_PORTAL) {
                float dx = g->props[k].x - pt->x, dz = g->props[k].z - pt->z;
                if (dx * dx + dz * dz < 6.0f * 6.0f) {
                    g->props[k] = g->props[--g->nprops];
                    k--;
                }
            }
        }

        float sea_deg = find_seaward_angle_deg(g, pt->x, pt->z);
        float rad = sea_deg * (3.1415926f / 180.0f);
        float ca = cosf(rad), sa = sinf(rad);

        /* 1. Timber Ferry Pier extending straight from shoreline into the surf! */
        if (g->nprops < SP_MAX_PROPS) {
            sp_prop_t *dk = &g->props[g->nprops++];
            memset(dk, 0, sizeof(*dk));
            dk->kind = PROP_DOCK;
            dk->x = pt->x;
            dk->z = pt->z;
            dk->y = 0.0f;
            dk->yaw = sea_deg;
            dk->radius = 0.0f;
            dk->solid = false;
        }
        /* 2. Moored 3D Ferry Sailboat + Captain Barnacle right beside the end of the dock! */
        if (g->nprops < SP_MAX_PROPS) {
            sp_prop_t *bt = &g->props[g->nprops++];
            memset(bt, 0, sizeof(*bt));
            bt->kind = PROP_FERRY_BOAT;
            bt->x = pt->x + ca * 5.6f - sa * 1.8f;
            bt->z = pt->z + sa * 5.6f + ca * 1.8f;
            bt->y = -0.04f;
            bt->yaw = sea_deg;
            bt->radius = 0.0f;
            bt->solid = false;
            bt->variant = (uint8_t)i;
        }
    }

    /* Ensure EVERY non-Ferry overland portal (like Yukimi Onsen Grotto, Pirate Caves, Dungeon Crypts)
     * has a clearly visible 3D entrance or portal arch so there are ZERO invisible portals! */
    for (int i = 0; i < g->nportals; i++) {
        const sp_portal_t *pt = &g->portals[i];
        if (sp_ferry_is_portal(pt)) continue;
        bool has_vis = false;
        for (int k = 0; k < g->nprops; k++) {
            sp_prop_kind_t pk = g->props[k].kind;
            if (pk == PROP_PORTAL || pk == PROP_CAVE_ENTRANCE ||
                pk == PROP_STEAMPUNK_ENTRY || pk == PROP_CASTLE_KEEP || pk == PROP_TREE_APT) {
                float dx = g->props[k].x - pt->x, dz = g->props[k].z - pt->z;
                if (dx * dx + dz * dz < 6.5f * 6.5f) { has_vis = true; break; }
            }
        }
        if (!has_vis && g->nprops < SP_MAX_PROPS) {
            sp_prop_t *vis = &g->props[g->nprops++];
            memset(vis, 0, sizeof(*vis));
            bool is_cave = (strstr(pt->label, "Grotto") != NULL || strstr(pt->label, "Cave") != NULL ||
                            strstr(pt->label, "Vault") != NULL  || strstr(pt->label, "Den") != NULL  ||
                            strstr(pt->label, "Crypt") != NULL  || strstr(pt->label, "Tomb") != NULL ||
                            strstr(pt->label, "Tunnel") != NULL || strstr(pt->label, "Mine") != NULL ||
                            strstr(pt->label, "grotto") != NULL || strstr(pt->label, "cave") != NULL);
            vis->kind = is_cave ? PROP_CAVE_ENTRANCE : PROP_PORTAL;
            vis->x = pt->x;
            vis->z = pt->z;
            vis->y = sp_world_height_at(g, pt->x, pt->z);
            vis->yaw = 0.0f;
            vis->radius = 0.0f;
            vis->solid = false;
        }
    }
}

static void start_ferry_voyage(sp_game_t *g, const sp_portal_t *pt) {
    if (!pt || g->sailing) return;
    bool has_dst = (pt->dst_x > 1.0f || pt->dst_z > 1.0f);
    bool same_map = (!pt->target_map[0] || (g->is_custom_map && strcmp(pt->target_map, g->custom_map_file) == 0));

    float sea_deg = find_seaward_angle_deg(g, pt->x, pt->z);
    float rad = sea_deg * (3.1415926f / 180.0f);
    float ca = cosf(rad), sa = sinf(rad);

    g->sailing = true;
    g->sail_cross_map = !same_map;
    g->sail_swapped = false;
    g->sail_t = 0.0f;
    g->sail_dur = same_map ? 5.6f : 5.8f;
    g->sail_x0 = pt->x + ca * 5.6f;
    g->sail_z0 = pt->z + sa * 5.6f;
    g->sail_dst_x = has_dst ? pt->dst_x : pt->x;
    g->sail_dst_z = has_dst ? pt->dst_z : pt->z;
    snprintf(g->sail_target_map, sizeof(g->sail_target_map), "%.31s", pt->target_map);
    snprintf(g->sail_label, sizeof(g->sail_label), "%.31s", pt->label);

    if (same_map) {
        float arr_sea = find_seaward_angle_deg(g, g->sail_dst_x, g->sail_dst_z);
        float arad = arr_sea * (3.1415926f / 180.0f);
        g->sail_x1 = g->sail_dst_x + cosf(arad) * 5.6f;
        g->sail_z1 = g->sail_dst_z + sinf(arad) * 5.6f;
        g->sail_yaw = atan2f(g->sail_z1 - g->sail_z0, g->sail_x1 - g->sail_x0) * (180.0f / 3.1415926f);
    } else {
        /* Cross-map: sail smoothly straight out into open blue sea, then load destination & glide into its pier! */
        g->sail_x1 = g->sail_x0 + ca * 54.0f;
        g->sail_z1 = g->sail_z0 + sa * 54.0f;
        g->sail_yaw = sea_deg;
    }

    g->sail_bx = g->sail_x0;
    g->sail_bz = g->sail_z0;
    g->px = g->sail_bx;
    g->pz = g->sail_bz;
    g->py = 0.56f;
    g->pyaw = g->sail_yaw;
    g->cam_yaw = g->sail_yaw;
    g->in_tent = false;
    g->tent_pitched = false;
    g->sneaking = false;
    g->sprinting = false;
    sp_audio_play_sfx(g, SP_SFX_EMOTE);

    char msg[96];
    snprintf(msg, sizeof(msg), "All aboard! Captain Barnacle casts off: %s! ([B] Dock Now)", g->sail_label);
    sp_world_toast(g, msg);
}

static void finish_ferry_voyage(sp_game_t *g) {
    if (!g->sailing) return;
    if (g->sail_cross_map && !g->sail_swapped && g->sail_target_map[0]) {
        bool has_dst = (g->sail_dst_x > 1.0f || g->sail_dst_z > 1.0f);
        if (strcmp(g->sail_target_map, "DEFAULT") == 0 || strcmp(g->sail_target_map, "sprawl_isle") == 0) {
            sp_world_load_island(g, has_dst ? g->sail_dst_x : 132.0f, has_dst ? g->sail_dst_z : 60.0f);
        } else {
            sp_cmap_load_file(g, g->sail_target_map, g->sail_dst_x, g->sail_dst_z, has_dst);
        }
    }
    g->sailing = false;
    g->sail_swapped = false;
    g->px = g->sail_dst_x;
    g->pz = g->sail_dst_z;
    if (!sp_world_is_walkable(g, g->px, g->pz, 0.50f)) {
        /* Nudge slightly inland from pier if needed */
        float sea_deg = find_seaward_angle_deg(g, g->px, g->pz);
        float rad = sea_deg * (3.1415926f / 180.0f);
        g->px -= cosf(rad) * 2.5f;
        g->pz -= sinf(rad) * 2.5f;
    }
    g->py = sp_world_height_at(g, g->px, g->pz);
    g->region_cd = 2.8f;
    sp_followers_warp_to_player(g);
    sp_net_sync_world(g);
    sp_audio_play_sfx(g, SP_SFX_COIN);
    char msg[96];
    snprintf(msg, sizeof(msg), "Docked! Captain Barnacle: 'Welcome ashore! (%s)'", g->sail_label);
    sp_world_toast(g, msg);
}

void sp_ferry_skip(sp_game_t *g) {
    finish_ferry_voyage(g);
}

void sp_ferry_update(sp_game_t *g, float dt) {
    if (!g->sailing) return;
    g->sail_t += dt;

    if (g->sail_cross_map) {
        float half = g->sail_dur * 0.52f;
        if (g->sail_t < half) {
            float u = g->sail_t / half;
            float s = u * u * (3.0f - 2.0f * u);
            g->sail_bx = g->sail_x0 + (g->sail_x1 - g->sail_x0) * s;
            g->sail_bz = g->sail_z0 + (g->sail_z1 - g->sail_z0) * s;
        } else {
            if (!g->sail_swapped) {
                /* Mid-ocean seamless handoff to destination island! */
                char tmap[32]; snprintf(tmap, sizeof(tmap), "%.31s", g->sail_target_map);
                char slbl[32]; snprintf(slbl, sizeof(slbl), "%.31s", g->sail_label);
                float dx = g->sail_dst_x, dz = g->sail_dst_z;
                float cur_t = g->sail_t, dur = g->sail_dur;
                bool has_dst = (dx > 1.0f || dz > 1.0f);
                if (strcmp(tmap, "DEFAULT") == 0 || strcmp(tmap, "sprawl_isle") == 0) {
                    sp_world_load_island(g, has_dst ? dx : 132.0f, has_dst ? dz : 60.0f);
                } else {
                    sp_cmap_load_file(g, tmap, dx, dz, has_dst);
                }
                /* Restore active sailing leg gliding smoothly IN toward the arrival dock! */
                g->sailing = true;
                g->sail_cross_map = true;
                g->sail_swapped = true;
                g->sail_t = cur_t;
                g->sail_dur = dur;
                g->sail_dst_x = dx;
                g->sail_dst_z = dz;
                snprintf(g->sail_target_map, sizeof(g->sail_target_map), "%.31s", tmap);
                snprintf(g->sail_label, sizeof(g->sail_label), "%.31s", slbl);

                float arr_sea = find_seaward_angle_deg(g, dx, dz);
                float arad = arr_sea * (3.1415926f / 180.0f);
                g->sail_x1 = dx + cosf(arad) * 5.6f;
                g->sail_z1 = dz + sinf(arad) * 5.6f;
                g->sail_x0 = g->sail_x1 + cosf(arad) * 44.0f;
                g->sail_z0 = g->sail_z1 + sinf(arad) * 44.0f;
                g->sail_yaw = arr_sea + 180.0f;
                if (g->sail_yaw >= 360.0f) g->sail_yaw -= 360.0f;
                g->cam_yaw = g->sail_yaw;
                g->pyaw = g->sail_yaw;
            }
            float rem = g->sail_dur - half;
            float u = (rem > 0.05f) ? ((g->sail_t - half) / rem) : 1.0f;
            if (u > 1.0f) u = 1.0f;
            float s = u * u * (3.0f - 2.0f * u);
            g->sail_bx = g->sail_x0 + (g->sail_x1 - g->sail_x0) * s;
            g->sail_bz = g->sail_z0 + (g->sail_z1 - g->sail_z0) * s;
        }
    } else {
        /* Same-map Dock-to-Dock ocean sailing! */
        float u = (g->sail_dur > 0.05f) ? (g->sail_t / g->sail_dur) : 1.0f;
        if (u > 1.0f) u = 1.0f;
        float s = u * u * (3.0f - 2.0f * u);
        g->sail_bx = g->sail_x0 + (g->sail_x1 - g->sail_x0) * s;
        g->sail_bz = g->sail_z0 + (g->sail_z1 - g->sail_z0) * s;
    }

    /* Ride smoothly on deck just ahead of Captain Barnacle with gentle ocean wave bobbing! */
    float rad = g->sail_yaw * (3.1415926f / 180.0f);
    float bob = 0.09f * sinf(g->sim_time * 3.1f);
    g->px = g->sail_bx - cosf(rad) * 0.35f;
    g->pz = g->sail_bz - sinf(rad) * 0.35f;
    g->py = 0.56f + bob;
    g->on_ground = true;
    g->jump_y = 0.0f;

    if (g->sail_t >= g->sail_dur) {
        finish_ferry_voyage(g);
    }
}

/* ── Steampunk Underground 2-Car Steam Train State Machine & Fixed-Cam Ride! ── */
static bool str_contains_ci(const char *hay, const char *ndl) {
    if (!hay || !ndl || !*ndl) return false;
    size_t nl = strlen(ndl);
    for (const char *p = hay; *p; p++) {
        size_t k = 0;
        while (k < nl && p[k] && tolower((unsigned char)p[k]) == tolower((unsigned char)ndl[k])) k++;
        if (k == nl) return true;
    }
    return false;
}

void sp_train_init_for_map(sp_game_t *g, bool from_arrival) {
    bool is_south = (g->is_custom_map && str_contains_ci(g->custom_map_file, "steam_station_south"));
    bool is_dest  = (g->is_custom_map && str_contains_ci(g->custom_map_file, "steam_station_dest"));
    if (!is_south && !is_dest) {
        g->has_train = false;
        g->player_on_train = false;
        g->train_ride_cam = 0;
        g->train_fading_out = false;
        g->train_fading_in = false;
        g->fade_alpha = 0.0f;
        return;
    }

    g->has_train = true;
    g->train_z = 26.0f;
    if (is_south) {
        snprintf(g->train_dest_map,  sizeof(g->train_dest_map),  "steam_station_dest.spmap");
        snprintf(g->train_dest_name, sizeof(g->train_dest_name), "Clockwork Deep Terminus");
    } else {
        snprintf(g->train_dest_map,  sizeof(g->train_dest_map),  "steam_station_south.spmap");
        snprintf(g->train_dest_name, sizeof(g->train_dest_name), "Vampire Isle Station");
    }

    if (from_arrival) {
        /* Fixed arrival camera on the destination platform watching the SAME 2-car train pull in & stop! */
        g->train_state = 1; /* ARRIVING */
        g->train_x = 14.0f;
        g->train_speed = 11.5f;
        g->train_timer = 0.0f;
        g->player_on_train = true;
        g->train_ride_cam = 2;
        g->train_cam_x = 68.5f;
        g->train_cam_y = 3.65f;
        g->train_cam_z = 38.5f;
        g->train_fading_out = false;
        g->train_fading_in = true;
        g->fade_alpha = 1.0f;
        g->train_pass_mask = 0x0F; /* Passengers arrive seated in the open-top carts with us! */
        /* Hide milling commuters on platform while they're riding in on the train */
        int ci = 0;
        for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
            sp_npc_t *n = &g->npcs[i];
            if (n->zone == ZONE_ISLAND && n->role_id == 4 && ci < 4) {
                n->sched_state = 2; /* Hidden on platform while seated in train */
                ci++;
            }
        }
    } else {
        /* Walked down from the surface: quick 18s first train arrival, then 2-minute intervals! */
        g->train_state = 0; /* AWAY */
        g->train_x = 12.0f;
        g->train_speed = 0.0f;
        g->train_timer = 18.0f;
        g->player_on_train = false;
        g->train_ride_cam = 0;
        g->train_fading_out = false;
        g->train_fading_in = false;
        g->fade_alpha = 0.0f;
        g->train_pass_mask = 0;
    }
}

bool sp_train_try_board(sp_game_t *g) {
    if (!g->has_train || g->train_state != 2 || g->player_on_train) return false;
    float mid_x = g->train_x - 2.8f;
    if (fabsf(g->px - mid_x) > 8.8f || fabsf(g->pz - g->train_z) > 7.2f) return false;

    /* Lock the camera RIGHT WHERE WE WERE STANDING when we boarded the train! */
    g->train_cam_x = g->px;
    g->train_cam_y = g->py + 2.25f;
    g->train_cam_z = (g->pz < 34.0f) ? 34.5f : g->pz;
    g->player_on_train = true;
    g->train_ride_cam = 1;
    g->sneaking = false;
    g->sprinting = false;
    g->in_tent = false;
    g->tent_pitched = false;

    /* Ensure all waiting commuters hop onto the open-top benches with us! */
    int ci = 0;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone == ZONE_ISLAND && n->role_id == 4 && ci < 4) {
            g->train_pass_mask |= (uint8_t)(1u << ci);
            n->sched_state = 2;
            ci++;
        }
    }
    if (g->train_timer > 2.6f) g->train_timer = 2.6f; /* Depart shortly after boarding! */
    sp_audio_play_sfx(g, SP_SFX_PICK);
    char msg[96];
    snprintf(msg, sizeof(msg), "All aboard for %s! Whistle blowing — pulling into the dark tunnel!", g->train_dest_name);
    sp_world_toast(g, msg);
    return true;
}

void sp_train_update(sp_game_t *g, float dt) {
    if (!g->has_train || g->zone != ZONE_ISLAND) return;

    /* Gentle milling stroll for platform commuter NPCs (role_id == 4) when not aboard the train! */
    int ci = 0;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != ZONE_ISLAND || n->role_id != 4 || ci >= 4) continue;
        bool aboard = (g->train_pass_mask & (1u << ci)) != 0;
        if (aboard) {
            n->sched_state = 2;
        } else if (g->train_state == 2) {
            /* Train is BOARDING: commuters walk smoothly toward the open-top carts and hop on! */
            n->sched_state = 4;
            float gx = (ci < 2) ? (g->train_x - 0.8f - (float)ci * 1.1f) : (g->train_x - 4.8f - (float)(ci - 2) * 1.4f);
            float gz = g->train_z + 4.4f;
            float dx = gx - n->x, dz = gz - n->z;
            float d = sqrtf(dx * dx + dz * dz);
            if (d < 1.35f) {
                g->train_pass_mask |= (uint8_t)(1u << ci);
                n->sched_state = 2;
            } else {
                float step = 2.6f * dt;
                if (step > d) step = d;
                n->x += (dx / d) * step;
                n->z += (dz / d) * step;
                n->y = sp_world_height_at(g, n->x, n->z);
                n->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                n->walk_phase += step * 2.8f;
            }
        } else {
            /* Milling gently around the waiting platform & benches! */
            n->sched_state = 0;
            float ang = g->sim_time * (0.34f + 0.08f * (float)ci) + (float)ci * 1.7f;
            float tx = n->home_x + cosf(ang) * 3.8f;
            float tz = n->home_z + sinf(ang * 0.75f) * 2.2f;
            if (tz < 32.5f) tz = 32.5f;
            float dx = tx - n->x, dz = tz - n->z;
            float d = sqrtf(dx * dx + dz * dz);
            if (d > 0.25f) {
                float step = 1.45f * dt;
                if (step > d) step = d;
                float nx = n->x + (dx / d) * step;
                float nz = n->z + (dz / d) * step;
                if (sp_world_is_walkable(g, nx, nz, 0.35f)) {
                    n->x = nx; n->z = nz;
                    n->y = sp_world_height_at(g, n->x, n->z);
                }
                n->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                n->walk_phase += step * 2.6f;
            }
        }
        ci++;
    }

    if (g->train_state == 0) {
        /* TRAIN_AWAY: counting down until next arrival */
        g->train_timer -= dt;
        if (g->train_timer <= 0.0f) {
            g->train_state = 1; /* ARRIVING */
            g->train_x = 14.0f;
            g->train_speed = 11.5f;
            g->train_pass_mask = 0;
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            sp_world_toast(g, "WHOO-WHOO! The 2-Car Steam Train is pulling into the station!");
        }
    } else if (g->train_state == 1) {
        /* TRAIN_ARRIVING: gliding smoothly out of the West dark tunnel to stop at x=64 */
        if (g->train_fading_in) {
            g->fade_alpha -= dt * 0.95f;
            if (g->fade_alpha <= 0.0f) { g->fade_alpha = 0.0f; g->train_fading_in = false; }
        }
        float rem = 64.0f - g->train_x;
        float spd = rem * 0.58f;
        if (spd < 2.2f) spd = 2.2f;
        if (spd > 11.5f) spd = 11.5f;
        g->train_speed = spd;
        g->train_x += spd * dt;
        if (g->train_x >= 64.0f) {
            g->train_x = 64.0f;
            g->train_speed = 0.0f;
            if (g->train_ride_cam == 2) {
                /* Arrived from the other station! Give full control back & disembark passengers! */
                g->player_on_train = false;
                g->train_ride_cam = 0;
                g->fade_alpha = 0.0f;
                g->train_fading_in = false;
                g->px = 59.5f;
                g->pz = 33.2f;
                g->py = sp_world_height_at(g, g->px, g->pz);
                g->pyaw = 270.0f;
                g->cam_yaw = 270.0f;
                g->train_pass_mask = 0;
                /* Step disembarking passengers onto the platform edge so they walk back out to mill! */
                int di = 0;
                for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
                    sp_npc_t *n = &g->npcs[i];
                    if (n->zone == ZONE_ISLAND && n->role_id == 4 && di < 4) {
                        n->x = 57.5f + (float)di * 2.4f;
                        n->z = 32.0f;
                        n->y = sp_world_height_at(g, n->x, n->z);
                        n->sched_state = 0;
                        di++;
                    }
                }
                g->train_state = 4; /* DISEMBARK_WAIT: everyone gets off except Conductor, then train pulls away! */
                g->train_timer = 7.5f;
                sp_followers_warp_to_player(g);
                sp_audio_play_sfx(g, SP_SFX_COIN);
                char msg[96];
                snprintf(msg, sizeof(msg), "Arrived at %s! Passengers disembarking — train departs shortly!", g->custom_map_name);
                sp_world_toast(g, msg);
            } else {
                /* Scheduled pickup arrival: wait at platform for passengers to board! */
                g->train_state = 2; /* BOARDING */
                g->train_timer = 32.0f;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                char msg[96];
                snprintf(msg, sizeof(msg), "ALL ABOARD for %s! Walk to the open Steam Carts & press [A]!", g->train_dest_name);
                sp_world_toast(g, msg);
            }
        }
    } else if (g->train_state == 2) {
        /* TRAIN_BOARDING */
        g->train_timer -= dt;
        if (g->train_timer <= 0.0f) {
            if (g->player_on_train) {
                g->train_state = 3; /* DEPART_PLAYER */
                g->train_speed = 1.6f;
                sp_audio_play_sfx(g, SP_SFX_EMOTE);
                sp_world_toast(g, "WHOO-WHOO! Departing into the dark tunnel...");
            } else {
                g->train_state = 5; /* DEPART_EMPTY (missed train) */
                g->train_speed = 1.6f;
                sp_audio_play_sfx(g, SP_SFX_EMOTE);
                sp_world_toast(g, "Steam Train departing! Next train returns in 2 minutes.");
            }
        }
    } else if (g->train_state == 3) {
        /* TRAIN_DEPART_PLAYER: fixed boarding camera watches us + passengers pull off into the dark tunnel + fade to black! */
        g->train_speed += dt * 4.0f;
        if (g->train_speed > 13.5f) g->train_speed = 13.5f;
        g->train_x += g->train_speed * dt;
        if (g->train_x > 88.0f) {
            g->fade_alpha += dt * 0.72f;
            if (g->fade_alpha > 1.0f) g->fade_alpha = 1.0f;
        }
        if (g->train_x >= 112.0f || g->fade_alpha >= 1.0f) {
            char dst[32];
            snprintf(dst, sizeof(dst), "%.31s", g->train_dest_map);
            if (sp_cmap_load_file(g, dst, 60.0f, 35.0f, true)) {
                sp_train_init_for_map(g, true);
            }
        }
    } else if (g->train_state == 4) {
        /* TRAIN_DISEMBARK_WAIT: everyone has stepped off (except Conductor!), wait briefly then pull away! */
        g->train_timer -= dt;
        if (g->train_timer <= 0.0f) {
            g->train_state = 5; /* DEPART_EMPTY */
            g->train_speed = 1.5f;
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            sp_world_toast(g, "Conductor pulls the empty train out! Next train returns in 2 minutes.");
        }
    } else if (g->train_state == 5) {
        /* TRAIN_DEPART_EMPTY: Conductor drives the train off into the East dark tunnel, then returns in 2 minutes! */
        g->train_speed += dt * 4.0f;
        if (g->train_speed > 13.0f) g->train_speed = 13.0f;
        g->train_x += g->train_speed * dt;
        if (g->train_x >= 114.0f) {
            g->train_state = 0; /* AWAY */
            g->train_speed = 0.0f;
            g->train_timer = 120.0f; /* Returns after 2 minutes & waits for us to board and go back! */
            g->train_pass_mask = 0;
        }
    }
}

static bool ends_with_spmap(const char *s) {
    size_t n = strlen(s);
    if (n < 6) return false;
    const char *e = s + n - 6;
    return (e[0] == '.' && (e[1] == 's' || e[1] == 'S') && (e[2] == 'p' || e[2] == 'P') &&
            (e[3] == 'm' || e[3] == 'M') && (e[4] == 'a' || e[4] == 'A') && (e[5] == 'p' || e[5] == 'P'));
}

void sp_cmap_scan_dir(sp_game_t *g) {
    g->nmap_list = 0;
    const papp_if_fs_t *fs = papp_fs();
    if (!fs || !fs->opendir || !fs->readdir || !fs->closedir) return;
    papp_dir_t *d = fs->opendir("/sd/maps");
    if (!d) return;
    /* Pass 1: Prioritize "0_*.spmap" featured maps at the top even on unsorted FAT32 SD cards! */
    char others[16][48];
    int noth = 0;
    papp_dirent_t ent;
    while (fs->readdir(d, &ent) > 0) {
        if (ent.is_dir || !ends_with_spmap(ent.name)) continue;
        if (ent.name[0] == '0' && ent.name[1] == '_') {
            if (g->nmap_list < 12) {
                snprintf(g->map_list[g->nmap_list], sizeof(g->map_list[0]), "%.47s", ent.name);
                g->nmap_list++;
            }
        } else if (noth < 16) {
            snprintf(others[noth], sizeof(others[0]), "%.47s", ent.name);
            noth++;
        }
    }
    fs->closedir(d);
    for (int i = 0; i < noth && g->nmap_list < 12; i++) {
        snprintf(g->map_list[g->nmap_list], sizeof(g->map_list[0]), "%.47s", others[i]);
        g->nmap_list++;
    }
}

bool sp_cmap_load_file(sp_game_t *g, const char *filename, float override_x, float override_z, bool use_override) {
    /* Main Storyline Gate: Malakor's Sanctum ONLY unlocks once all 7 Crown Seals are gathered! */
    if (filename && strstr(filename, "sovereign_citadel") != NULL && g->story_stage < 7) {
        char smsg[96];
        snprintf(smsg, sizeof(smsg), "Void Rift Sealed by Malakor! Gather all 7 Story Seals first (%d/7). Press [G] for Goals!", (int)g->story_stage);
        sp_world_toast(g, smsg);
        return false;
    }
    if (!filename || !filename[0]) return false;
    char full[96];
    snprintf(full, sizeof(full), "/sd/maps/%.47s", filename);
    FILE *f = fopen(full, "rb");
    if (!f) {
        sp_world_toast(g, "Could not open custom map file!");
        return false;
    }

    sp_map_hdr_t hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        hdr.magic != SP_MAP_MAGIC || (hdr.version != 1 && hdr.version != 2) ||
        hdr.map_w < 16 || hdr.map_w > SP_MAX_MAP_W ||
        hdr.map_h < 16 || hdr.map_h > SP_MAX_MAP_H) {
        fclose(f);
        sp_world_toast(g, "Invalid .spmap header!");
        return false;
    }

    int ntiles = (int)hdr.map_w * (int)hdr.map_h;
    if (fread(g->tiles, 1, (size_t)ntiles, f) != (size_t)ntiles ||
        fread(g->heights, sizeof(float), (size_t)ntiles, f) != (size_t)ntiles) {
        fclose(f);
        sp_world_toast(g, "Truncated .spmap terrain data!");
        return false;
    }

    g->zone = ZONE_ISLAND;
    g->zone_banner_t = 30.0f;
    g->is_custom_map = true;
    int ug_tiles = 0;
    for (int i = 0; i < ntiles; i++) {
        uint8_t tt = g->tiles[i];
        if (tt == TILE_WALL_CAVE || tt == TILE_WALL_CASTLE)
            ug_tiles++;
    }
    g->is_underground = (ug_tiles >= 80);
    g->is_space_station = (strstr(filename, "gnome_station") != NULL);
    if (g->is_space_station) g->is_underground = false; /* Space Station uses starry Aether sky, not cave darkness! */
    g->map_theme = (hdr.theme_id < 7) ? hdr.theme_id : 0;
    sp_meshes_apply_theme(g->e3d, g->map_theme);
    snprintf(g->custom_map_file, sizeof(g->custom_map_file), "%.47s", filename);
    snprintf(g->custom_map_name, sizeof(g->custom_map_name), "%.31s", hdr.map_name[0] ? hdr.map_name : filename);
    snprintf(g->link_n, sizeof(g->link_n), "%.31s", hdr.link_n);
    snprintf(g->link_s, sizeof(g->link_s), "%.31s", hdr.link_s);
    snprintf(g->link_e, sizeof(g->link_e), "%.31s", hdr.link_e);
    snprintf(g->link_w, sizeof(g->link_w), "%.31s", hdr.link_w);
    g->edge_lock_mask = hdr.edge_lock_mask;
    g->map_w = hdr.map_w;
    g->map_h = hdr.map_h;
    g->region_cd = 1.6f;

    /* Read Props & Buildings */
    g->nprops = 0;
    for (int i = 0; i < (int)hdr.nprops; i++) {
        sp_map_prop_rec_t pr;
        if (fread(&pr, 1, sizeof(pr), f) != sizeof(pr)) break;
        if (g->nprops < SP_MAX_PROPS) {
            sp_prop_t *dst = &g->props[g->nprops++];
            memset(dst, 0, sizeof(*dst));
            dst->kind = (sp_prop_kind_t)pr.kind;
            dst->variant = pr.variant;
            dst->solid = pr.solid != 0;
            dst->x = pr.x; dst->y = pr.y; dst->z = pr.z;
            dst->yaw = pr.yaw; dst->radius = pr.radius;
        }
    }

    /* Read Custom NPCs & Branching Dialogues */
    g->nnpcs = 0;
    memset(g->npcs, 0, sizeof(g->npcs));
    for (int i = 0; i < (int)hdr.nnpcs; i++) {
        sp_map_npc_rec_t nr;
        if (fread(&nr, 1, sizeof(nr), f) != sizeof(nr)) break;
        if (g->nnpcs < SP_MAX_NPCS) {
            sp_npc_t *n = &g->npcs[g->nnpcs];
            n->id = g->nnpcs;
            snprintf(n->name_buf, sizeof(n->name_buf), "%.19s", nr.name[0] ? nr.name : "Villager");
            snprintf(n->role_buf, sizeof(n->role_buf), "%.27s", nr.role_title[0] ? nr.role_title : "Resident");
            n->name = n->name_buf;
            n->role = n->role_buf;
            n->role_id = nr.role_id;
            n->model_id = nr.model_id;
            n->personality = nr.personality;
            n->home_x = n->x = nr.x;
            n->home_z = n->z = nr.z;
            n->yaw = nr.yaw;
            n->zone = ZONE_ISLAND;
            n->chatter_cd = 5.0f + (float)i * 3.0f;
            n->has_custom_dlg = (nr.num_nodes > 0);
            n->num_dlg_nodes = (nr.num_nodes > SP_MAX_DLG_NODES) ? SP_MAX_DLG_NODES : nr.num_nodes;
            memcpy(n->dlg_nodes, nr.nodes, sizeof(n->dlg_nodes));
            g->nnpcs++;
        }
    }
    /* Keep Gideon inside the shared Four Bunks Inn interior if player enters any placed Inn! */
    if (g->nnpcs < SP_MAX_NPCS) {
        sp_npc_t *gid = &g->npcs[g->nnpcs];
        gid->id = g->nnpcs;
        snprintf(gid->name_buf, sizeof(gid->name_buf), "Gideon");
        snprintf(gid->role_buf, sizeof(gid->role_buf), "Innkeeper (4 Bunks)");
        gid->name = gid->name_buf; gid->role = gid->role_buf;
        gid->role_id = 3; gid->model_id = 11;
        gid->home_x = gid->x = 16.0f; gid->home_z = gid->z = 10.5f;
        gid->zone = ZONE_INN; gid->chatter_cd = 6.0f;
        g->nnpcs++;
    }

    /* Read Item Pickups & Monster Spawns */
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));
    memset(g->drops, 0, sizeof(g->drops)); /* Uncollected enemy loot clears on area re-entry! */
    for (int i = 0; i < (int)hdr.nspawns; i++) {
        sp_map_spawn_rec_t sr;
        if (fread(&sr, 1, sizeof(sr), f) != sizeof(sr)) break;
        if (sr.kind >= 100 && sr.kind <= 103) {
            if (g->nprops < SP_MAX_PROPS) {
                sp_prop_t *it = &g->props[g->nprops++];
                memset(it, 0, sizeof(*it));
                it->kind = (sr.kind == 100) ? PROP_ITEM_COFFEE :
                           (sr.kind == 101) ? PROP_ITEM_POTION :
                           (sr.kind == 103) ? PROP_ITEM_TORCH  : PROP_ITEM_CHEST;
                it->x = sr.x; it->y = sp_world_height_at(g, sr.x, sr.z); it->z = sr.z;
                it->yaw = sr.yaw; it->radius = 0.0f; it->solid = false;
                it->variant = (uint8_t)(sr.value > 0 ? sr.value : 50);
            }
        } else if (sr.kind <= EN_LAMIA_WILD) {
            bool is_b = ((sr.flags & 1) != 0) || (sr.kind == EN_SPIDER_BOSS) || (sr.kind == EN_DREAD_LANCER) || (sr.kind == EN_MERFOLK_BOSS) || (sr.kind == EN_VAMPIRE) || (sr.kind == EN_BIG_BAD);
            sp_world_spawn_enemy(g, (sp_enemy_kind_t)sr.kind, sr.x, sr.z, is_b, true, 0);
        }
    }

    /* Read Optional Map-Hop Perspone Portals (v2 table) */
    g->nportals = 0;
    for (int i = 0; i < (int)hdr.nportals; i++) {
        sp_map_portal_rec_t ptr;
        if (fread(&ptr, 1, sizeof(ptr), f) != sizeof(ptr)) break;
        if (g->nportals < SP_MAX_PORTALS) {
            sp_portal_t *dst = &g->portals[g->nportals++];
            memset(dst, 0, sizeof(*dst));
            snprintf(dst->label, sizeof(dst->label), "%.23s", ptr.label[0] ? ptr.label : "Perspone Portal");
            snprintf(dst->target_map, sizeof(dst->target_map), "%.31s", ptr.target_map);
            dst->x = ptr.x; dst->z = ptr.z;
            dst->dst_x = ptr.dst_x; dst->dst_z = ptr.dst_z;
        }
    }

    fclose(f);
    g->tent_pitched = false;
    g->in_tent = false;
    g->tent_rest_t = 0.0f;
    spawn_ferry_docks_and_boats(g);
    sp_world_rebuild_terrain(g);
    sp_world_nudge_npcs_clear_of_pois(g);
    sp_npcs_bind_schedules(g);
    sp_train_init_for_map(g, false);
    sp_rocket_init_for_map(g, false);

    g->px = use_override ? override_x : hdr.spawn_x;
    g->pz = use_override ? override_z : hdr.spawn_z;
    if (g->px < 6.0f) g->px = 6.0f;
    if (g->pz < 6.0f) g->pz = 6.0f;
    if (g->px > (g->map_w - 3) * SP_TILE_SIZE) g->px = (g->map_w - 3) * SP_TILE_SIZE;
    if (g->pz > (g->map_h - 3) * SP_TILE_SIZE) g->pz = (g->map_h - 3) * SP_TILE_SIZE;
    if (use_override && !sp_world_is_walkable(g, g->px, g->pz, 0.55f)) {
        g->px = hdr.spawn_x;
        g->pz = hdr.spawn_z;
    }
    g->py = sp_world_height_at(g, g->px, g->pz);
    sp_world_stream_chunks(g);
    sp_followers_warp_to_player(g);

    char msg[88];
    snprintf(msg, sizeof(msg), "Entered %s (%dx%d)!", g->custom_map_name, g->map_w, g->map_h);
    sp_world_toast(g, msg);
    return true;
}

void sp_cmap_load_home(sp_game_t *g, float ox, float oz, bool use_override) {
    if (g->is_custom_map && g->custom_map_file[0]) {
        char keep[48];
        snprintf(keep, sizeof(keep), "%.47s", g->custom_map_file);
        if (sp_cmap_load_file(g, keep, ox, oz, use_override)) return;
    }
    FILE *probe_twin = fopen("/sd/maps/0_archipelago_land.spmap", "rb");
    if (probe_twin) {
        fclose(probe_twin);
        if (sp_cmap_load_file(g, "0_archipelago_land.spmap", ox, oz, use_override)) return;
    }
    sp_npcs_init(g);
    sp_world_load_island(g, use_override ? ox : 132.0f, use_override ? oz : 60.0f);
}

/* ── Seamless Region Border Crossing (Walk to N/S/E/W Edge -> Load Neighbor!) ─ */
void sp_cmap_check_region_edges(sp_game_t *g, float dt) {
    if (!g->is_custom_map || g->zone != ZONE_ISLAND || g->sailing) return;
    if (g->region_cd > 0.0f) { g->region_cd -= dt; return; }

    float max_x = g->map_w * SP_TILE_SIZE;
    float max_z = g->map_h * SP_TILE_SIZE;
    float margin = 3.2f * SP_TILE_SIZE;

    if (g->pz < margin && g->link_n[0]) {
        char next[32]; snprintf(next, sizeof(next), "%.31s", g->link_n);
        sp_cmap_load_file(g, next, g->px, max_z - margin - 2.0f, true);
    } else if (g->pz > max_z - margin && g->link_s[0]) {
        char next[32]; snprintf(next, sizeof(next), "%.31s", g->link_s);
        sp_cmap_load_file(g, next, g->px, margin + 2.0f, true);
    } else if (g->px > max_x - margin && g->link_e[0]) {
        char next[32]; snprintf(next, sizeof(next), "%.31s", g->link_e);
        sp_cmap_load_file(g, next, margin + 2.0f, g->pz, true);
    } else if (g->px < margin && g->link_w[0]) {
        char next[32]; snprintf(next, sizeof(next), "%.31s", g->link_w);
        sp_cmap_load_file(g, next, max_x - margin - 2.0f, g->pz, true);
    }
    /* Portals never silently warp on walk-over — look at the visible portal/cave & press [A] Enter! */
}

const char *sp_cmap_building_name(const sp_prop_t *p, sp_prop_kind_t *out_int_kind) {
    const char *bname = "Cozy Cottage";
    sp_prop_kind_t int_kind = p->kind;
    if (p->kind == PROP_CASTLE_KEEP) {
        bname = (p->variant == 1) ? "Clockwork Citadel Hall" : "Highcrest Keep Grand Hall";
        int_kind = PROP_GUILD_HALL;
    } else if (p->kind == PROP_TREE_APT) {
        if (p->variant == 0)      { bname = "Silverleaf Great-Tree Inn"; int_kind = PROP_INN_EXT; }
        else if (p->variant == 1) { bname = "Gladebark Trunk Market";    int_kind = PROP_GEN_SHOP; }
        else if (p->variant == 2) { bname = "Dewdrop Canopy Kitchen";    int_kind = PROP_COFFEE_SHOP; }
        else if (p->variant == 3) { bname = "Starbow Woodland Guild";    int_kind = PROP_GUILD_HALL; }
        else                      { bname = "4-Story Elf & Fairy Loft";  int_kind = PROP_TOWNHOME; }
    } else if (p->variant == 5) {
        if (p->kind == PROP_INN_EXT) bname = "Crossroads Outpost Inn";
        else if (p->kind == PROP_BARN) bname = "Homestead Farm Barn";
        else bname = "Frontier Homestead";
    } else if (p->variant == 4) {
        if (p->kind == PROP_INN_EXT) bname = "Al-Sands Caravanserai Inn";
        else if (p->kind == PROP_GEN_SHOP) bname = "Sun-Bazaar Spice & Silk";
        else if (p->kind == PROP_COFFEE_SHOP) bname = "Oasis Cardamom & Roast";
        else if (p->kind == PROP_HOUSE_COASTAL) bname = "Golden Dome Oasis Villa";
        else if (p->kind == PROP_HOUSE_CHALET) bname = "Windcatcher Sandstone Home";
        else bname = "Khem-Sands Courtyard Home";
    } else if (p->variant == 3) {
        if (p->kind == PROP_INN_EXT) bname = "The Iron Boar Tavern & Inn";
        else if (p->kind == PROP_GUILD_HALL) bname = "Vanguard Fighter's Guild Hall";
        else if (p->kind == PROP_FORGE) bname = "Alden's Armorer & Smithy";
        else if (p->kind == PROP_GEN_SHOP) bname = "Highkeep Provisions";
        else if (p->kind == PROP_COFFEE_SHOP) bname = "Squire's Hearth & Roast";
        else if (p->kind == PROP_BARN) bname = "Baron's Royal Stables";
        else if (p->kind == PROP_SHED) bname = "Stables Tack & Hay Shed";
        else if (p->kind == PROP_TOWNHOME) bname = "Highkeep Timber Townhome";
        else if (p->kind == PROP_HOUSE_CHALET) bname = "Stonehaven Yeoman House";
        else if (p->kind == PROP_HOUSE_COASTAL) bname = "Knight's Timber Longhouse";
        else bname = "Thatchroof Squire Cottage";
    } else if (p->variant == 2) {
        if (p->kind == PROP_INN_EXT) bname = "Yukimi Onsen Ryokan Inn";
        else if (p->kind == PROP_COFFEE_SHOP) bname = "Yuzu & Steam Coffee Bar";
        else if (p->kind == PROP_COTTAGE) bname = "Hinoki Bathhouse Pavilion";
        else if (p->kind == PROP_HOUSE_COASTAL) bname = "Snow Mist Onsen Villa";
        else if (p->kind == PROP_HOUSE_CHALET) bname = "Cedar Springs Guest House";
        else bname = "Yukimi Onsen Pavilion";
    } else if (p->variant == 1) {
        if (p->kind == PROP_INN_EXT) bname = "The Copper Boiler Inn";
        else if (p->kind == PROP_COFFEE_SHOP) bname = "The Brass Kettle Roastery";
        else if (p->kind == PROP_GEN_SHOP) bname = "Cogsworth & Co. Emporium";
        else if (p->kind == PROP_GUILD_HALL) bname = "Ironspire Inventors' Guild";
        else if (p->kind == PROP_FORGE) bname = "Ironspire Steam Foundry";
        else if (p->kind == PROP_BARN) bname = "Clockwork Stables & Depot";
        else if (p->kind == PROP_SHED) bname = "Brassworks Repair Shed";
        else if (p->kind == PROP_TOWNHOME) bname = "Clockwork Loft Townhome";
        else if (p->kind == PROP_HOUSE_COASTAL) bname = "Copper-Dome Steampunk Manor";
        else if (p->kind == PROP_HOUSE_CHALET) bname = "Brass Workshop Residence";
        else bname = "Ironspire Brick Townhome";
    } else if (p->kind == PROP_INN_EXT) bname = "Four Bunks Inn";
    else if (p->kind == PROP_COFFEE_SHOP) bname = (p->x > 190.0f) ? "Tali's Seafoa Roast" : "Mina & Leo's Sprawl Roast";
    else if (p->kind == PROP_GEN_SHOP) {
        if (p->x < 190.0f) bname = "Bram & Elena's Shop";
        else if (p->x < 250.0f) bname = "Scout Fin's Harbor Trade";
        else bname = "Seafoa General Outfitter";
    } else if (p->kind == PROP_GUILD_HALL) bname = "Maren's Merchants' Guild";
    else if (p->kind == PROP_FORGE) bname = "Torg's Forge & Works";
    else if (p->kind == PROP_BARN) bname = (p->x > 190.0f) ? "Oren & Bria's Barn" : "Tessa's North Farm Barn";
    else if (p->kind == PROP_SHED) bname = "Kael's Work & Sparring Shed";
    else if (p->kind == PROP_TOWNHOME) bname = "Rowan & Sera's Lantern Loft";
    else if (p->kind == PROP_COTTAGE || p->kind == PROP_HOUSE_COASTAL || p->kind == PROP_HOUSE_CHALET) {
        if (p->x < 85.0f) bname = "Mute's Quiet Grove Chalet";
        else if (p->x < 144.0f) bname = "Tessa's Harbor Villa";
        else if (p->x < 190.0f) bname = "Winter's Watchhouse";
        else if (p->x < 228.0f) bname = "Sage Mira's Herbalist Home";
        else if (p->x < 260.0f) bname = "Mayor Aldous & Clara's Villa";
        else bname = "Oren & Bria's Farmhouse Chalet";
    }
    if (out_int_kind) *out_int_kind = int_kind;
    return bname;
}

bool sp_cmap_act_portal(sp_game_t *g, int portal_idx) {
    if (g->zone != ZONE_ISLAND || portal_idx < 0 || portal_idx >= g->nportals) return false;
    sp_portal_t *pt = &g->portals[portal_idx];
    if (sp_ferry_is_portal(pt)) {
        start_ferry_voyage(g, pt);
        return true;
    }
    bool has_dst = (pt->dst_x > 1.0f || pt->dst_z > 1.0f);
    char lbl[24]; snprintf(lbl, sizeof(lbl), "%.23s", pt->label);
    char tmap[32]; snprintf(tmap, sizeof(tmap), "%.31s", pt->target_map);
    float tx = pt->dst_x, tz = pt->dst_z;

    if (!tmap[0] || (g->is_custom_map && strcmp(tmap, g->custom_map_file) == 0)) {
        if (has_dst) {
            g->px = tx; g->pz = tz;
            g->py = sp_world_height_at(g, g->px, g->pz);
            g->region_cd = 2.0f;
            sp_followers_warp_to_player(g);
        }
        char msg[88]; snprintf(msg, sizeof(msg), "Boarded %s!", lbl);
        sp_world_toast(g, msg);
        return true;
    } else if (strcmp(tmap, "DEFAULT") == 0 || strcmp(tmap, "sprawl_isle") == 0) {
        sp_world_load_island(g, has_dst ? tx : 132.0f, has_dst ? tz : 60.0f);
        char msg[88]; snprintf(msg, sizeof(msg), "Warped through %s to Sprawl Isle!", lbl);
        sp_world_toast(g, msg);
        return true;
    } else {
        if (sp_cmap_load_file(g, tmap, tx, tz, has_dst)) {
            char msg[88]; snprintf(msg, sizeof(msg), "Warped through %s!", lbl);
            sp_world_toast(g, msg);
        }
        return true;
    }
}

bool sp_cmap_act_prop(sp_game_t *g, int prop_idx) {
    if (g->zone != ZONE_ISLAND || prop_idx < 0 || prop_idx >= g->nprops) return false;
    sp_prop_t *p = &g->props[prop_idx];
    if (p->kind == PROP_ITEM_COFFEE || p->kind == PROP_ITEM_POTION ||
        p->kind == PROP_ITEM_CHEST || p->kind == PROP_ITEM_TORCH) {
        if (p->kind == PROP_ITEM_COFFEE) {
            g->coffee++;
            sp_world_toast(g, "Picked up Hot Coffee!");
        } else if (p->kind == PROP_ITEM_POTION) {
            g->potions++;
            sp_world_toast(g, "Picked up Health Potion!");
        } else if (p->kind == PROP_ITEM_TORCH) {
            g->torches++;
            char tm[72]; snprintf(tm, sizeof(tm), "Picked up Torch! (Have %d) Press [F] to light!", g->torches);
            sp_world_toast(g, tm);
        } else {
            int amt = p->variant > 0 ? p->variant : 50;
            g->gold += amt;
            char tm[64]; snprintf(tm, sizeof(tm), "Opened Treasure Chest! +%dG!", amt);
            sp_world_toast(g, tm);
        }
        g->props[prop_idx] = g->props[--g->nprops];
        return true;
    }
    if (p->kind == PROP_KIOSK) {
        g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
        return true;
    }
    if (p->kind == PROP_STANDING_STONE) {
        g->hp = g->max_hp;
        sp_audio_play_sfx(g, SP_SFX_HEAL);
        sp_world_add_float(g, p->x, p->y + 3.2f, p->z, "STONE BLESSING!", sp_rgb565(96, 238, 255));
        sp_world_toast(g, "Standing Stone activated! Ancient runes restore Full HP & sharpen your spirit!");
        return true;
    }
    if (p->kind == PROP_AMBUSH_CART) {
        g->gold += 35;
        sp_audio_play_sfx(g, SP_SFX_COIN);
        sp_world_add_float(g, p->x, p->y + 2.2f, p->z, "+35G CARAVAN!", sp_rgb565(255, 224, 96));
        sp_world_toast(g, p->variant == 1
            ? "Dwarf-Elf Caravan Ambush! Found disputed Stone & Root treaty charter! (+35G)"
            : "Cleared Roadside Ambush wagon & recovered merchant supplies! (+35G)");
        return true;
    }
    if (p->kind == PROP_LEAF_PUZZLE) {
        g->gold += 40;
        sp_audio_play_sfx(g, SP_SFX_COIN);
        sp_world_add_float(g, p->x, p->y + 2.8f, p->z, "LEAF PUZZLE +40G!", sp_rgb565(168, 255, 118));
        sp_world_toast(g, "Golden-Leaf Rune Puzzle aligned! Arcane cache opens (+40G)!");
        return true;
    }
    if (p->kind == PROP_HACK_NODE) {
        g->gold += 45;
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_add_float(g, p->x, p->y + 3.0f, p->z, "RELAY HACKED!", sp_rgb565(64, 255, 244));
        sp_world_toast(g, p->variant == 1
            ? "HACKED SUBWAY RELAY! Secret manifest: dead bodies shipped by train to Vampire Lord! (+45G)"
            : "Clockwork Steam-Data Relay hacked! Extracted schematics & cipher (+45G)!");
        return true;
    }
    if (p->kind == PROP_GIANT_CARROT) {
        if (g->hp < g->max_hp) { g->hp += 20; if (g->hp > g->max_hp) g->hp = g->max_hp; }
        sp_audio_play_sfx(g, SP_SFX_PICK);
        sp_world_toast(g, "Volcanic Giant Carrot! Bunny Girls grow these 15ft tall — watch for Horned Bunnies! (+20 HP)");
        return true;
    }
    if (p->kind == PROP_LAMIA_NEST) {
        sp_world_toast(g, "Underground Lamia Nest! Serpentine venom mist rises — clear the Lamias for Guild bounty!");
        return true;
    }
    if (p->kind == PROP_WASP_HIVE) {
        sp_world_toast(g, "Giant Wasp Hive buzzing furiously! Slay the Giant Wasps to claim Royal Jelly bounty!");
        return true;
    }
    float door_x = 0.0f, door_z = 0.0f;
    if (sp_world_building_door_pos(p, &door_x, &door_z)) {
        if (g->door_cd > 0.0f) return true;
        sp_prop_kind_t int_kind = p->kind;
        const char *bname = sp_cmap_building_name(p, &int_kind);
        /* Save a clear outdoor spot slightly outward from the doorstep + outward yaw facing AWAY from the door! */
        float rad = p->yaw * (3.1415926f / 180.0f);
        float out_x = door_x - sinf(rad) * 0.75f;
        float out_z = door_z + cosf(rad) * 0.75f;
        if (sp_world_is_walkable(g, out_x, out_z, 0.55f)) {
            g->return_x = out_x; g->return_z = out_z;
        } else {
            g->return_x = g->px; g->return_z = g->pz;
        }
        float oy = fmodf(p->yaw + 90.0f + 360.0f, 360.0f);
        g->return_yaw = oy;
        g->door_cd = 0.85f;
        g->reticle_kind = RET_NONE;
        g->reticle_idx = -1;
        uint32_t seed = (uint32_t)((int)(p->x * 7.0f) ^ ((int)(p->z * 11.0f) << 3));
        sp_world_load_interior(g, int_kind, bname, seed);
        sp_followers_warp_to_player(g);
        sp_net_sync_world(g);
        return true;
    }
    return false;
}

/* ── Auto-Wire Placed Buildings & World Pickups on Custom Maps! ─────────── */
bool sp_cmap_try_pickup_and_building_act(sp_game_t *g) {
    if (g->zone != ZONE_ISLAND) return false;

    /* 1. Nearby placed Item Pickups (Coffee, Potion, Gold Chest, Torch) */
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        if (p->kind != PROP_ITEM_COFFEE && p->kind != PROP_ITEM_POTION &&
            p->kind != PROP_ITEM_CHEST && p->kind != PROP_ITEM_TORCH) continue;
        float dx = g->px - p->x, dz = g->pz - p->z;
        if (dx * dx + dz * dz < 14.0f) {
            if (p->kind == PROP_ITEM_COFFEE) {
                g->coffee++;
                sp_world_toast(g, "Picked up Hot Coffee!");
            } else if (p->kind == PROP_ITEM_POTION) {
                g->potions++;
                sp_world_toast(g, "Picked up Health Potion!");
            } else if (p->kind == PROP_ITEM_TORCH) {
                g->torches++;
                char tm[72]; snprintf(tm, sizeof(tm), "Picked up Torch! (Have %d) Press [F] to light!", g->torches);
                sp_world_toast(g, tm);
            } else {
                int amt = p->variant > 0 ? p->variant : 50;
                g->gold += amt;
                char tm[64]; snprintf(tm, sizeof(tm), "Opened Treasure Chest! +%dG!", amt);
                sp_world_toast(g, tm);
            }
            /* Remove collected pickup */
            g->props[i] = g->props[--g->nprops];
            return true;
        }
    }

    /* 1b. Ferry Docks (Live Sailboat Voyage!) & Perspone Map-Hop Portals */
    for (int i = 0; i < g->nportals; i++) {
        sp_portal_t *pt = &g->portals[i];
        float dx = g->px - pt->x, dz = g->pz - pt->z;
        float r2 = sp_ferry_is_portal(pt) ? (7.8f * 7.8f) : 16.0f;
        if (dx * dx + dz * dz < r2) {
            if (sp_ferry_is_portal(pt)) {
                start_ferry_voyage(g, pt);
                return true;
            }
            bool has_dst = (pt->dst_x > 1.0f || pt->dst_z > 1.0f);
            char lbl[24]; snprintf(lbl, sizeof(lbl), "%.23s", pt->label);
            char tmap[32]; snprintf(tmap, sizeof(tmap), "%.31s", pt->target_map);
            float tx = pt->dst_x, tz = pt->dst_z;

            if (!tmap[0] || (g->is_custom_map && strcmp(tmap, g->custom_map_file) == 0)) {
                /* Same-map Fast Travel / Free Ferry hop! */
                if (has_dst) {
                    g->px = tx; g->pz = tz;
                    g->py = sp_world_height_at(g, g->px, g->pz);
                    g->region_cd = 2.0f;
                    sp_followers_warp_to_player(g);
                }
                char msg[88]; snprintf(msg, sizeof(msg), "Boarded %s!", lbl);
                sp_world_toast(g, msg);
                return true;
            } else if (strcmp(tmap, "DEFAULT") == 0 || strcmp(tmap, "sprawl_isle") == 0) {
                sp_world_load_island(g, has_dst ? tx : 132.0f, has_dst ? tz : 60.0f);
                char msg[88]; snprintf(msg, sizeof(msg), "Warped through %s to Sprawl Isle!", lbl);
                sp_world_toast(g, msg);
                return true;
            } else {
                if (sp_cmap_load_file(g, tmap, tx, tz, has_dst)) {
                    char msg[88]; snprintf(msg, sizeof(msg), "Warped through %s!", lbl);
                    sp_world_toast(g, msg);
                }
                return true;
            }
        }
    }

    if (!g->is_custom_map) return false;

    /* 2. Auto-wired Functional Buildings: Enter ONLY via Interact right next to the front door! */
    for (int i = 0; i < g->nprops; i++) {
        const sp_prop_t *p = &g->props[i];
        float dx = g->px - p->x, dz = g->pz - p->z;
        float d2 = dx * dx + dz * dz;
        if (p->kind == PROP_KIOSK && d2 < 3.8f * 3.8f) {
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
            return true;
        }
        /* Off-Path Exploration POIs (Standing Stones, Roadside Ambushes, Leaf Puzzles, Clockwork Hack Nodes, Giant Carrots!) */
        if (d2 < 4.5f * 4.5f) {
            if (p->kind == PROP_STANDING_STONE) {
                g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_add_float(g, p->x, p->y + 3.2f, p->z, "STONE BLESSING!", sp_rgb565(96, 238, 255));
                sp_world_toast(g, "Standing Stone activated! Ancient runes restore Full HP & sharpen your spirit!");
                return true;
            }
            if (p->kind == PROP_AMBUSH_CART) {
                g->gold += 35;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_add_float(g, p->x, p->y + 2.2f, p->z, "+35G CARAVAN!", sp_rgb565(255, 224, 96));
                sp_world_toast(g, p->variant == 1
                    ? "Dwarf-Elf Caravan Ambush! Found disputed Stone & Root treaty charter! (+35G)"
                    : "Cleared Roadside Ambush wagon & recovered merchant supplies! (+35G)");
                return true;
            }
            if (p->kind == PROP_LEAF_PUZZLE) {
                g->gold += 40;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_add_float(g, p->x, p->y + 2.8f, p->z, "LEAF PUZZLE +40G!", sp_rgb565(168, 255, 118));
                sp_world_toast(g, "Golden-Leaf Rune Puzzle aligned! Arcane cache opens (+40G)!");
                return true;
            }
            if (p->kind == PROP_HACK_NODE) {
                g->gold += 45;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_add_float(g, p->x, p->y + 3.0f, p->z, "RELAY HACKED!", sp_rgb565(64, 255, 244));
                sp_world_toast(g, p->variant == 1
                    ? "HACKED SUBWAY RELAY! Secret manifest: dead bodies shipped by train to Vampire Lord! (+45G)"
                    : "Clockwork Steam-Data Relay hacked! Extracted schematics & cipher (+45G)!");
                return true;
            }
            if (p->kind == PROP_GIANT_CARROT) {
                if (g->hp < g->max_hp) { g->hp += 20; if (g->hp > g->max_hp) g->hp = g->max_hp; }
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_toast(g, "Volcanic Giant Carrot! Bunny Girls grow these 15ft tall — watch for Horned Bunnies! (+20 HP)");
                return true;
            }
            if (p->kind == PROP_LAMIA_NEST) {
                sp_world_toast(g, "Underground Lamia Nest! Serpentine venom mist rises — clear the Lamias for Guild bounty!");
                return true;
            }
            if (p->kind == PROP_WASP_HIVE) {
                sp_world_toast(g, "Giant Wasp Hive buzzing furiously! Slay the Giant Wasps to claim Royal Jelly bounty!");
                return true;
            }
        }
        float door_x = 0.0f, door_z = 0.0f;
        if (sp_world_building_door_pos(p, &door_x, &door_z)) {
            float ddx = g->px - door_x, ddz = g->pz - door_z;
            if (ddx * ddx + ddz * ddz < 2.85f * 2.85f) {
                const char *bname = "Cozy Cottage";
                sp_prop_kind_t int_kind = p->kind;
                if (p->kind == PROP_CASTLE_KEEP) {
        bname = (p->variant == 1) ? "Clockwork Citadel Hall" : "Highcrest Keep Grand Hall";
        int_kind = PROP_GUILD_HALL;
    } else if (p->kind == PROP_TREE_APT) {
                    if (p->variant == 0)      { bname = "Silverleaf Great-Tree Inn"; int_kind = PROP_INN_EXT; }
                    else if (p->variant == 1) { bname = "Gladebark Trunk Market";    int_kind = PROP_GEN_SHOP; }
                    else if (p->variant == 2) { bname = "Dewdrop Canopy Kitchen";    int_kind = PROP_COFFEE_SHOP; }
                    else if (p->variant == 3) { bname = "Starbow Woodland Guild";    int_kind = PROP_GUILD_HALL; }
                    else                      { bname = "4-Story Elf & Fairy Loft";  int_kind = PROP_TOWNHOME; }
                } else if (p->variant == 5) {
                    if (p->kind == PROP_INN_EXT) bname = "Crossroads Outpost Inn";
                    else if (p->kind == PROP_BARN) bname = "Homestead Farm Barn";
                    else bname = "Frontier Homestead";
                } else if (p->variant == 4) {
                    if (p->kind == PROP_INN_EXT) bname = "Al-Sands Caravanserai Inn";
                    else if (p->kind == PROP_GEN_SHOP) bname = "Sun-Bazaar Spice & Silk";
                    else if (p->kind == PROP_COFFEE_SHOP) bname = "Oasis Cardamom & Roast";
                    else if (p->kind == PROP_HOUSE_COASTAL) bname = "Golden Dome Oasis Villa";
                    else if (p->kind == PROP_HOUSE_CHALET) bname = "Windcatcher Sandstone Home";
                    else bname = "Khem-Sands Courtyard Home";
                } else if (p->variant == 3) {
                    if (p->kind == PROP_INN_EXT) bname = "The Iron Boar Tavern & Inn";
                    else if (p->kind == PROP_GUILD_HALL) bname = "Vanguard Fighter's Guild Hall";
                    else if (p->kind == PROP_FORGE) bname = "Alden's Armorer & Smithy";
                    else if (p->kind == PROP_GEN_SHOP) bname = "Highkeep Provisions";
                    else if (p->kind == PROP_COFFEE_SHOP) bname = "Squire's Hearth & Roast";
                    else if (p->kind == PROP_BARN) bname = "Baron's Royal Stables";
                    else if (p->kind == PROP_SHED) bname = "Stables Tack & Hay Shed";
                    else if (p->kind == PROP_TOWNHOME) bname = "Highkeep Timber Townhome";
                    else if (p->kind == PROP_HOUSE_CHALET) bname = "Stonehaven Yeoman House";
                    else if (p->kind == PROP_HOUSE_COASTAL) bname = "Knight's Timber Longhouse";
                    else bname = "Thatchroof Squire Cottage";
                } else if (p->variant == 2) {
                    if (p->kind == PROP_INN_EXT) bname = "Yukimi Onsen Ryokan Inn";
                    else if (p->kind == PROP_COFFEE_SHOP) bname = "Yuzu & Steam Coffee Bar";
                    else if (p->kind == PROP_COTTAGE) bname = "Hinoki Bathhouse Pavilion";
                    else if (p->kind == PROP_HOUSE_COASTAL) bname = "Snow Mist Onsen Villa";
                    else if (p->kind == PROP_HOUSE_CHALET) bname = "Cedar Springs Guest House";
                    else bname = "Yukimi Onsen Pavilion";
                } else if (p->variant == 1) {
                    if (p->kind == PROP_INN_EXT) bname = "The Copper Boiler Inn";
                    else if (p->kind == PROP_COFFEE_SHOP) bname = "The Brass Kettle Roastery";
                    else if (p->kind == PROP_GEN_SHOP) bname = "Cogsworth & Co. Emporium";
                    else if (p->kind == PROP_GUILD_HALL) bname = "Ironspire Inventors' Guild";
                    else if (p->kind == PROP_FORGE) bname = "Ironspire Steam Foundry";
                    else if (p->kind == PROP_BARN) bname = "Clockwork Stables & Depot";
                    else if (p->kind == PROP_SHED) bname = "Brassworks Repair Shed";
                    else if (p->kind == PROP_TOWNHOME) bname = "Clockwork Loft Townhome";
                    else if (p->kind == PROP_HOUSE_COASTAL) bname = "Copper-Dome Steampunk Manor";
                    else if (p->kind == PROP_HOUSE_CHALET) bname = "Brass Workshop Residence";
                    else bname = "Ironspire Brick Townhome";
                } else if (p->kind == PROP_INN_EXT) bname = "Four Bunks Inn";
                else if (p->kind == PROP_COFFEE_SHOP) bname = (p->x > 190.0f) ? "Tali's Seafoa Roast" : "Mina & Leo's Sprawl Roast";
                else if (p->kind == PROP_GEN_SHOP) {
                    if (p->x < 190.0f) bname = "Bram & Elena's Shop";
                    else if (p->x < 250.0f) bname = "Scout Fin's Harbor Trade";
                    else bname = "Seafoa General Outfitter";
                } else if (p->kind == PROP_GUILD_HALL) bname = "Maren's Merchants' Guild";
                else if (p->kind == PROP_FORGE) bname = "Torg's Forge & Works";
                else if (p->kind == PROP_BARN) bname = (p->x > 190.0f) ? "Oren & Bria's Barn" : "Tessa's North Farm Barn";
                else if (p->kind == PROP_SHED) bname = "Kael's Work & Sparring Shed";
                else if (p->kind == PROP_TOWNHOME) bname = "Rowan & Sera's Lantern Loft";
                else if (p->kind == PROP_COTTAGE || p->kind == PROP_HOUSE_COASTAL || p->kind == PROP_HOUSE_CHALET) {
                    if (p->x < 85.0f) bname = "Mute's Quiet Grove Chalet";
                    else if (p->x < 144.0f) bname = "Tessa's Harbor Villa";
                    else if (p->x < 190.0f) bname = "Winter's Watchhouse";
                    else if (p->x < 228.0f) bname = "Sage Mira's Herbalist Home";
                    else if (p->x < 260.0f) bname = "Mayor Aldous & Clara's Villa";
                    else bname = "Oren & Bria's Farmhouse Chalet";
                }
                g->return_x = g->px; g->return_z = g->pz;
                uint32_t seed = (uint32_t)((int)(p->x * 7.0f) ^ ((int)(p->z * 11.0f) << 3));
                sp_world_load_interior(g, int_kind, bname, seed);
                sp_followers_warp_to_player(g);
                sp_net_sync_world(g);
                return true;
            }
        }
    }
    return false;
}

/* ══════════════════════════════════════════════════════════════════════════
 * GNOMISH GUNPOWDER ROCKET LAUNCHPAD, REASSEMBLY CREW & AETHER FLIGHT!
 * ══════════════════════════════════════════════════════════════════════════ */
void sp_rocket_init_for_map(sp_game_t *g, bool start_reassembly) {
    g->has_rocket_pad = false;
    g->rocket_state = 0;
    g->rocket_timer = 0.0f;
    g->rocket_alt = 0.0f;
    g->rocket_cam_mode = 0;
    for (int i = 0; i < g->nprops; i++) {
        if (g->props[i].kind == PROP_ROCKET) {
            g->has_rocket_pad = true;
            g->rocket_x = g->props[i].x;
            g->rocket_y = g->props[i].y;
            g->rocket_z = g->props[i].z;
            if (start_reassembly) {
                g->rocket_state = 3; /* REASSEMBLING! */
                g->rocket_timer = 14.0f;
            }
            break;
        }
    }
}

bool sp_rocket_try_board(sp_game_t *g) {
    if (!g->has_rocket_pad || g->zone != ZONE_ISLAND || g->rocket_cam_mode != 0) return false;
    float dx = g->px - g->rocket_x, dz = g->pz - g->rocket_z;
    if (dx * dx + dz * dz > 6.5f * 6.5f) return false;

    if (g->rocket_state == 3) {
        char m[96];
        snprintf(m, sizeof(m), "Gnome Crew is still bolting the rocket back together (%ds)! 'Hold your bolts!'", (int)g->rocket_timer + 1);
        sp_world_toast(g, m);
        return true;
    }
    if (g->rocket_state != 0) return true;

    if (!g->has_rocket_ticket) {
        if (g->gold >= 25) {
            g->gold -= 25;
            g->has_rocket_ticket = true;
            sp_audio_play_sfx(g, SP_SFX_COIN);
        } else {
            sp_world_toast(g, "Aether Launch Ticket is 25G! Buy from Bimble Blastwick or bring 25G to board!");
            return true;
        }
    }
    /* Climb into the sketchy riveted metal rocket & start the gunpowder ignition countdown! */
    g->has_rocket_ticket = false;
    g->rocket_state = 1; /* COUNTDOWN */
    g->rocket_timer = 3.6f;
    g->rocket_alt = 0.0f;
    g->rocket_cam_mode = 1;
    g->rocket_cam_x = g->rocket_x + 15.5f;
    g->rocket_cam_y = g->rocket_y + 4.2f;
    g->rocket_cam_z = g->rocket_z + 13.5f;
    g->sneaking = false;
    g->sprinting = false;
    g->in_tent = false;
    g->tent_pitched = false;
    sp_audio_play_sfx(g, SP_SFX_EMOTE);
    sp_world_toast(g, "CLANK! Hatch bolted shut! Lighting the gunpowder fuse — 3... 2... 1... IGNITION!");
    return true;
}

bool sp_rocket_return_from_station(sp_game_t *g) {
    if (!g->is_space_station) return false;
    g->fade_alpha = 0.85f;
    g->train_fading_in = true;
    /* Drop back right beside Clockwork City's Gnomish Launchpad Pier while the Gnome Crew reassembles the next rocket! */
    if (sp_cmap_load_file(g, "0_archipelago_land.spmap", 582.0f, 1232.0f, true)) {
        sp_rocket_init_for_map(g, true);
        sp_audio_play_sfx(g, SP_SFX_COIN);
        sp_world_toast(g, "SPLASH-CLANK! Return pod touched down on Clockwork Pier! Gnome Crew already reassembling!");
        return true;
    }
    return false;
}

void sp_rocket_update(sp_game_t *g, float dt) {
    if (g->is_space_station && g->fade_alpha > 0.0f) {
        g->fade_alpha -= dt * 0.85f;
        if (g->fade_alpha < 0.0f) g->fade_alpha = 0.0f;
    }
    if (!g->has_rocket_pad || g->zone != ZONE_ISLAND) return;
    if (g->fade_alpha > 0.0f && g->rocket_state == 3) {
        g->fade_alpha -= dt * 0.90f;
        if (g->fade_alpha < 0.0f) g->fade_alpha = 0.0f;
    }

    if (g->rocket_state == 1) {
        /* COUNTDOWN: Gunpowder sputtering, sketchy metal shaking wildly! */
        g->rocket_timer -= dt;
        if (g->rocket_timer <= 0.0f) {
            g->rocket_state = 2; /* BLASTOFF! */
            g->rocket_timer = 4.2f;
            sp_audio_play_sfx(g, SP_SFX_SWING);
            sp_world_toast(g, "KABOOOM!! BLASTING OFF INTO THE AETHER ON PURE GUNPOWDER!!");
        }
    } else if (g->rocket_state == 2) {
        /* BLASTOFF: Accelerates skyward into the Aether, then fades into Gnomish Space Station! */
        g->rocket_timer -= dt;
        float t_el = 4.2f - g->rocket_timer;
        g->rocket_alt = t_el * t_el * 11.5f;
        if (g->rocket_timer < 1.35f) {
            g->fade_alpha = 1.0f - (g->rocket_timer / 1.35f);
            if (g->fade_alpha > 1.0f) g->fade_alpha = 1.0f;
        }
        if (g->rocket_timer <= 0.0f) {
            g->rocket_cam_mode = 0;
            g->rocket_state = 0;
            g->rocket_alt = 0.0f;
            if (sp_cmap_load_file(g, "gnome_station.spmap", 0.0f, 0.0f, false)) {
                g->fade_alpha = 1.0f;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_toast(g, "CLANG! Docked at Gnomish Orbital Station #7! Step out the Airlock & check the Discworld Window!");
            } else {
                g->fade_alpha = 0.0f;
            }
        }
    } else if (g->rocket_state == 3) {
        /* REASSEMBLING: Gnome Crew bolts the sketchy patchwork tin rocket back together! */
        g->rocket_timer -= dt;
        /* Keep gnome crew NPCs busy circling & hammering near the pad! */
        for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
            sp_npc_t *n = &g->npcs[i];
            if (n->model_id == 24 && fabsf(n->home_x - g->rocket_x) < 16.0f && fabsf(n->home_z - g->rocket_z) < 16.0f) {
                float ang = g->sim_time * 0.9f + (float)i * 2.1f;
                n->yaw = atan2f(g->rocket_z - n->z, g->rocket_x - n->x) * (180.0f / 3.1415926f);
                n->walk_phase += dt * 7.5f;
                if (n->balloon_timer <= 0.0f && ((int)(g->sim_time * 2.0f) + i) % 9 == 0) {
                    static const char *const puns[4] = {
                        "Pass the duct-brass! It's riveting work!",
                        "Found a spare bolt — must be 'plane' extra!",
                        "Loading gunpowder! This'll be a BLAST!",
                        "Almost bolted! No 'screws' loose here!"
                    };
                    snprintf(n->balloon, sizeof(n->balloon), "%s", puns[(i + (int)g->sim_time) & 3]);
                    n->balloon_timer = 3.5f;
                }
                (void)ang;
            }
        }
        if (g->rocket_timer <= 0.0f) {
            g->rocket_state = 0; /* READY FOR NEXT LAUNCH! */
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, "CLANG! Gnome Crew finished reassembling the Sketchy Metal Rocket! Ready to launch!");
        }
    }
}
