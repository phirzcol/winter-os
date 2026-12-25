/*
 * sprawl_custom_map.c — Loads Small/Medium/Large .spmap worlds built in the PC World Builder,
 * wires role-distinct buildings & branching NPCs, and streams linked regions seamlessly!
 */
#include "sprawl_custom_map.h"
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "papp/papp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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
    papp_dirent_t ent;
    while (g->nmap_list < 12 && fs->readdir(d, &ent) > 0) {
        if (ent.is_dir) continue;
        if (ends_with_spmap(ent.name)) {
            snprintf(g->map_list[g->nmap_list], sizeof(g->map_list[0]), "%.47s", ent.name);
            g->nmap_list++;
        }
    }
    fs->closedir(d);
}

bool sp_cmap_load_file(sp_game_t *g, const char *filename, float override_x, float override_z, bool use_override) {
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
        sp_world_toast(g, "Invalid .spmap header!");
        return false;
    }

    int ntiles = (int)hdr.map_w * (int)hdr.map_h;
    if (fread(g->tiles, 1, (size_t)ntiles, f) != (size_t)ntiles ||
        fread(g->heights, sizeof(float), (size_t)ntiles, f) != (size_t)ntiles) {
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
        sp_world_toast(g, "Truncated .spmap terrain data!");
        return false;
    }

    g->zone = ZONE_ISLAND;
    g->zone_banner_t = 30.0f;
    g->is_custom_map = true;
    g->map_theme = (hdr.theme_id < 6) ? hdr.theme_id : 0;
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
            dst->variant = (dst->kind == PROP_BUSH) ? (uint8_t)(((int)(pr.x * 7.0f + pr.z * 11.0f)) & 1) : 0;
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
    for (int i = 0; i < (int)hdr.nspawns; i++) {
        sp_map_spawn_rec_t sr;
        if (fread(&sr, 1, sizeof(sr), f) != sizeof(sr)) break;
        if (sr.kind >= 100 && sr.kind <= 103) {
            if (g->nprops < SP_MAX_PROPS) {
                sp_prop_t *it = &g->props[g->nprops++];
                memset(it, 0, sizeof(*it));
                it->kind = (sr.kind == 100) ? PROP_ITEM_COFFEE :
                           (sr.kind == 101) ? PROP_ITEM_POTION : PROP_ITEM_CHEST;
                it->x = sr.x; it->y = sp_world_height_at(g, sr.x, sr.z); it->z = sr.z;
                it->yaw = sr.yaw; it->radius = 0.0f; it->solid = false;
                it->variant = (uint8_t)(sr.value > 0 ? sr.value : 50);
            }
        } else if (sr.kind <= EN_DREAD_LANCER) {
            sp_world_spawn_enemy(g, (sp_enemy_kind_t)sr.kind, sr.x, sr.z, (sr.flags & 1) != 0, true, 0);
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
    sp_world_rebuild_terrain(g);

    g->px = use_override ? override_x : hdr.spawn_x;
    g->pz = use_override ? override_z : hdr.spawn_z;
    if (g->px < 6.0f) g->px = 6.0f;
    if (g->pz < 6.0f) g->pz = 6.0f;
    if (g->px > (g->map_w - 3) * SP_TILE_SIZE) g->px = (g->map_w - 3) * SP_TILE_SIZE;
    if (g->pz > (g->map_h - 3) * SP_TILE_SIZE) g->pz = (g->map_h - 3) * SP_TILE_SIZE;
    g->py = sp_world_height_at(g, g->px, g->pz);
    sp_followers_warp_to_player(g);

    char msg[88];
    snprintf(msg, sizeof(msg), "Entered %s (%dx%d)!", g->custom_map_name, g->map_w, g->map_h);
    sp_world_toast(g, msg);
    return true;
}

/* ── Seamless Region Border Crossing (Walk to N/S/E/W Edge -> Load Neighbor!) ─ */
void sp_cmap_check_region_edges(sp_game_t *g, float dt) {
    if (!g->is_custom_map || g->zone != ZONE_ISLAND) return;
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

    /* Walk directly through a Perspone Map-Hop Portal arch -> instant warp! */
    for (int i = 0; i < g->nportals; i++) {
        sp_portal_t *pt = &g->portals[i];
        float dx = g->px - pt->x, dz = g->pz - pt->z;
        if (dx * dx + dz * dz < 3.4f) {
            sp_cmap_try_pickup_and_building_act(g);
            return;
        }
    }
}

/* ── Auto-Wire Placed Buildings & World Pickups on Custom Maps! ─────────── */
bool sp_cmap_try_pickup_and_building_act(sp_game_t *g) {
    if (g->zone != ZONE_ISLAND) return false;

    /* 1. Nearby placed Item Pickups (Coffee, Potion, Gold Chest) */
    for (int i = 0; i < g->nprops; i++) {
        sp_prop_t *p = &g->props[i];
        if (p->kind != PROP_ITEM_COFFEE && p->kind != PROP_ITEM_POTION && p->kind != PROP_ITEM_CHEST) continue;
        float dx = g->px - p->x, dz = g->pz - p->z;
        if (dx * dx + dz * dz < 14.0f) {
            if (p->kind == PROP_ITEM_COFFEE) {
                g->coffee++;
                sp_world_toast(g, "Picked up Hot Coffee!");
            } else if (p->kind == PROP_ITEM_POTION) {
                g->potions++;
                sp_world_toast(g, "Picked up Health Potion!");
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

    /* 1b. Perspone Map-Hop / Fast-Travel Portals (works on BOTH custom & base maps!) */
    for (int i = 0; i < g->nportals; i++) {
        sp_portal_t *pt = &g->portals[i];
        float dx = g->px - pt->x, dz = g->pz - pt->z;
        if (dx * dx + dz * dz < 16.0f) {
            bool has_dst = (pt->dst_x > 1.0f || pt->dst_z > 1.0f);
            char lbl[24]; snprintf(lbl, sizeof(lbl), "%.23s", pt->label);
            char tmap[32]; snprintf(tmap, sizeof(tmap), "%.31s", pt->target_map);
            float tx = pt->dst_x, tz = pt->dst_z;

            if (!tmap[0] || (g->is_custom_map && strcmp(tmap, g->custom_map_file) == 0)) {
                /* Same-map Fast Travel hop! */
                if (has_dst) {
                    g->px = tx; g->pz = tz;
                    g->py = sp_world_height_at(g, g->px, g->pz);
                }
                char msg[88]; snprintf(msg, sizeof(msg), "Fast-traveled via %s!", lbl);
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

    /* 2. Auto-wired Functional Buildings placed anywhere on a Custom Map! */
    for (int i = 0; i < g->nprops; i++) {
        const sp_prop_t *p = &g->props[i];
        float dx = g->px - p->x, dz = g->pz - p->z;
        float d2 = dx * dx + dz * dz;
        if (p->kind == PROP_INN_EXT && d2 < 46.0f) {
            g->return_x = g->px; g->return_z = g->pz;
            sp_world_load_inn(g);
            return true;
        }
        if (p->kind == PROP_GEN_SHOP && d2 < 44.0f) {
            g->ui_mode = UI_SHOP; g->ui_cursor = 0;
            return true;
        }
        if ((p->kind == PROP_KIOSK || p->kind == PROP_GUILD_HALL) && d2 < 52.0f) {
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
            return true;
        }
        if (p->kind == PROP_COFFEE_SHOP && d2 < 44.0f) {
            if (g->gold >= 15) { g->gold -= 15; g->coffee++; sp_world_toast(g, "Bought Hot Coffee at the Coffee Shop (-15G)!"); }
            else sp_world_toast(g, "Coffee costs 15G! Fight monsters or open a chest.");
            return true;
        }
    }
    return false;
}
