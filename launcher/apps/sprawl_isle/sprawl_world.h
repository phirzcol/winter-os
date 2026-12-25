/*
 * sprawl_world.h — Sprawl Isle (stretched west + ocean only), Harbor Inn (4 beds),
 * and 3x3 Mash-Up Mission Generator (Forest / Cave / Castle x Easy / Normal / Hard).
 */
#pragma once

#include "sprawl_types.h"

void sp_world_load_island(sp_game_t *g, float spawn_x, float spawn_z);
void sp_world_load_inn(sp_game_t *g);
void sp_world_load_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed);
void sp_world_rebuild_terrain(sp_game_t *g);
void sp_world_recolor_lod(sp_game_t *g);
void sp_world_spawn_enemy(sp_game_t *g, sp_enemy_kind_t k, float wx, float wz, bool is_boss, bool is_wild, int diff_lvl);
void sp_world_free_meshes(sp_game_t *g);
bool sp_world_save_game(const sp_game_t *g);
bool sp_world_load_save(sp_game_t *g);
bool sp_world_save_name(const sp_game_t *g);
bool sp_world_load_name(sp_game_t *g);

float sp_world_height_at(const sp_game_t *g, float wx, float wz);
bool  sp_world_is_walkable(const sp_game_t *g, float wx, float wz, float radius);
void  sp_world_add_float(sp_game_t *g, float x, float y, float z, const char *txt, uint16_t col);
void  sp_world_toast(sp_game_t *g, const char *msg);
void  sp_world_update_env(sp_game_t *g, float dt);
void  sp_world_sky_row(uint16_t *row, int y, int w, void *ctx);

const char *sp_style_name(sp_mstyle_t s);
const char *sp_diff_name(sp_mdiff_t d);
const char *sp_weather_name(sp_weather_t w);
const char *sp_plaque_text(int plaque_id, const char **out_title);
const char *sp_daily_post_text(int day_count);
