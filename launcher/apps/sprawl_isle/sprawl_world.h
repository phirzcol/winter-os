/*
 * sprawl_world.h — Sprawl Isle (stretched west + ocean only), Harbor Inn (4 beds),
 * and 3x3 Mash-Up Mission Generator (Forest / Cave / Castle x Easy / Normal / Hard).
 */
#pragma once

#include "sprawl_types.h"

void sp_world_load_island(sp_game_t *g, float spawn_x, float spawn_z);
void sp_world_load_inn(sp_game_t *g);
void sp_world_load_interior(sp_game_t *g, sp_prop_kind_t bldg_kind, const char *title, uint32_t seed);
void sp_world_load_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed);
void sp_world_rebuild_terrain(sp_game_t *g);
void sp_world_stream_chunks(sp_game_t *g);
void sp_world_recolor_lod(sp_game_t *g);
void sp_world_spawn_enemy(sp_game_t *g, sp_enemy_kind_t k, float wx, float wz, bool is_boss, bool is_wild, int diff_lvl);
void sp_world_free_meshes(sp_game_t *g);
bool sp_world_save_game(const sp_game_t *g);
bool sp_world_load_save(sp_game_t *g);
bool sp_world_save_name(const sp_game_t *g);
bool sp_world_load_name(sp_game_t *g);

/* Shared Adaptive Spatial Prop Grid (16x16 on small maps, 32x32 on 1:1 Twin Worlds — O(1) queries!) */
typedef struct {
    int cx0, cx1, cz0, cz1;
    int cx, cz;
    int16_t cur;
} sp_pgrid_it_t;

void sp_pgrid_ensure(const sp_game_t *g);
void sp_pgrid_begin(const sp_game_t *g, float wx, float wz, float rad, sp_pgrid_it_t *it);
int  sp_pgrid_next(sp_pgrid_it_t *it);
bool sp_pgrid_is_big_idx(int idx);
int  sp_pgrid_big_list(const int16_t **out_ptr);
int  sp_pgrid_tree_apts(const int16_t **out_ptr);

float sp_world_height_at(const sp_game_t *g, float wx, float wz);
float sp_world_slope_at(const sp_game_t *g, float wx, float wz);
bool  sp_world_is_walkable(const sp_game_t *g, float wx, float wz, float radius);
bool  sp_world_can_step(const sp_game_t *g, float from_x, float from_z, float to_x, float to_z, float radius);
bool  sp_world_building_door_pos(const sp_prop_t *p, float *out_x, float *out_z);
bool  sp_world_building_door_wall_pos(const sp_prop_t *p, float *out_x, float *out_z);
bool  sp_world_is_door_or_sign_poi(const sp_game_t *g, float wx, float wz, float clearance);
bool  sp_world_is_desert_at(const sp_game_t *g, float wx, float wz);
bool  sp_world_is_merfolk_tile(const sp_game_t *g, float wx, float wz);
void  sp_world_nudge_npcs_clear_of_pois(sp_game_t *g);
void  sp_world_add_float(sp_game_t *g, float x, float y, float z, const char *txt, uint16_t col);
void  sp_world_toast(sp_game_t *g, const char *msg);
void  sp_world_update_env(sp_game_t *g, float dt);
void  sp_world_sky_row(uint16_t *row, int y, int w, void *ctx);

const char *sp_style_name(sp_mstyle_t s);
const char *sp_diff_name(sp_mdiff_t d);
const char *sp_weather_name(sp_weather_t w);
const char *sp_plaque_text(int plaque_id, const char **out_title);
int  sp_plaques_found_count(const sp_game_t *g);
bool sp_world_record_plaque_found(sp_game_t *g, int plaque_id);
const char *sp_daily_post_text(int day_count);
void sp_world_weapon_label(const sp_game_t *g, char *out, size_t sz);
void sp_world_armor_label(const sp_game_t *g, char *out, size_t sz);
void sp_toggle_torch(sp_game_t *g);
