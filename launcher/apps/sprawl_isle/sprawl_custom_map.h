/*
 * sprawl_custom_map.h — Custom .spmap loader, /sd/maps scanner,
 * seamless linked-region border crossing (N/S/E/W), and world pickups.
 */
#pragma once

#include "sprawl_types.h"

#define SP_MAP_MAGIC 0x504D5053u /* "SPMP" */
#define SP_MAP_VER   2           /* Loader accepts v1 and v2 seamlessly! */

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t map_w;
    uint16_t map_h;
    uint8_t  size_preset;     /* 0=Small(64x48), 1=Medium(96x60), 2=Large(128x80) */
    uint8_t  edge_lock_mask;  /* bit0=N, bit1=S, bit2=E, bit3=W */
    uint16_t nprops;
    uint16_t nnpcs;
    uint16_t nspawns;
    uint16_t nportals;        /* 0 in v1 files; optional trailing Perspone Portal table */
    float    spawn_x, spawn_z;
    char     map_name[32];
    char     link_n[32];
    char     link_s[32];
    char     link_e[32];
    char     link_w[32];
    uint8_t  theme_id;        /* 0..5 Architectural Building Theme Skin (0 in legacy maps!) */
    uint8_t  reserved[67];
} sp_map_hdr_t; /* Exactly 256 bytes */

typedef struct __attribute__((packed)) {
    char  label[24];
    char  target_map[32];
    float x, z;
    float dst_x, dst_z;
} sp_map_portal_rec_t; /* Exactly 72 bytes */

typedef struct __attribute__((packed)) {
    uint8_t kind;
    uint8_t variant;
    uint8_t solid;
    uint8_t pad;
    float   x, y, z, yaw, radius;
} sp_map_prop_rec_t; /* Exactly 24 bytes */

typedef struct __attribute__((packed)) {
    char    name[20];
    char    role_title[28];
    uint8_t role_id;
    uint8_t model_id;
    uint8_t personality;
    uint8_t num_nodes;
    float   x, z, yaw;
    sp_dlg_node_t nodes[SP_MAX_DLG_NODES];
    uint8_t pad[4];
} sp_map_npc_rec_t; /* Exactly 992 bytes */

typedef struct __attribute__((packed)) {
    uint8_t  kind;   /* 0..10 enemy, 100=Coffee, 101=Potion, 102=Gold Chest */
    uint8_t  flags;  /* bit0=is_boss */
    uint16_t value;
    float    x, y, z, yaw;
} sp_map_spawn_rec_t; /* Exactly 20 bytes */

void sp_cmap_scan_dir(sp_game_t *g);
bool sp_cmap_load_file(sp_game_t *g, const char *filename, float override_x, float override_z, bool use_override);
void sp_cmap_load_home(sp_game_t *g, float ox, float oz, bool use_override);
void sp_cmap_check_region_edges(sp_game_t *g, float dt);
bool sp_cmap_try_pickup_and_building_act(sp_game_t *g);
const char *sp_cmap_building_name(const sp_prop_t *p, sp_prop_kind_t *out_int_kind);
bool sp_cmap_act_portal(sp_game_t *g, int portal_idx);
bool sp_cmap_act_prop(sp_game_t *g, int prop_idx);
bool sp_ferry_is_portal(const sp_portal_t *pt);
void sp_ferry_update(sp_game_t *g, float dt);
void sp_ferry_skip(sp_game_t *g);
void sp_train_init_for_map(sp_game_t *g, bool from_arrival);
void sp_train_update(sp_game_t *g, float dt);
bool sp_train_try_board(sp_game_t *g);
void sp_rocket_init_for_map(sp_game_t *g, bool start_reassembly);
void sp_rocket_update(sp_game_t *g, float dt);
bool sp_rocket_try_board(sp_game_t *g);
bool sp_rocket_return_from_station(sp_game_t *g);
