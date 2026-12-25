/*
 * sprawl_meshes.h — Procedural textures & 3D mesh library for Sprawl Isle
 */
#pragma once

#include "e3d.h"

/* Registered texture slots (1..28, max E3D_MAX_TEXTURES = 40) */
enum {
    TEX_GRASS = 1,
    TEX_WILD_GRASS,
    TEX_SAND,
    TEX_OCEAN,
    TEX_PATH,
    TEX_FARM,
    TEX_WOOD_FLOOR,
    TEX_FOREST_FLOOR,
    TEX_CAVE_FLOOR,
    TEX_CASTLE_FLOOR,
    TEX_STONE_WALL,
    TEX_CAVE_WALL,
    TEX_CASTLE_WALL,
    TEX_TIMBER_WALL,
    /* Rich World Prop & Architectural Textures */
    TEX_PLASTER_CREAM,
    TEX_ROOF_RED,
    TEX_ROOF_BLUE,
    TEX_ROOF_GREEN,
    TEX_ROOF_BROWN,
    TEX_BARN_RED,
    TEX_MARBLE_STONE,
    TEX_BARK,
    TEX_LEAVES,
    TEX_PINE_NEEDLES,
    TEX_BLOSSOM,
    TEX_WILLOW_LEAVES,
    TEX_PORTAL_RUNE,
    TEX_WOOL,
    TEX_SLOT_LAST = TEX_WOOL,
};

typedef struct {
    /* Playable Fantasy Hero Classes (Fighter, Archmage, Priestess, Paladin, Gadgeteer, Ranger, Boxer) */
    e3d_mesh *hero_cls[7];
    e3d_mesh *hero_swing[7];
    /* 6 Distinct Named Island Community NPC Models */
    e3d_mesh *npc_cls[6];

    /* Buildings & Village Props */
    e3d_mesh *coffee_shop;
    e3d_mesh *gen_shop;
    e3d_mesh *inn_ext;
    e3d_mesh *barn;
    e3d_mesh *shed;
    e3d_mesh *kiosk;
    e3d_mesh *cottage;
    e3d_mesh *townhome;     /* Tall 2-story residential building */
    e3d_mesh *guild_hall;   /* Wide municipal / guild hall with pillars & banner */
    e3d_mesh *coffee_table;
    e3d_mesh *crop_plot;
    e3d_mesh *dummy;
    e3d_mesh *obstacle_box;
    e3d_mesh *bed;
    e3d_mesh *lantern;
    e3d_mesh *campfire;
    e3d_mesh *crystal_lamp;
    e3d_mesh *arch;
    e3d_mesh *portal;
    e3d_mesh *item_coffee;
    e3d_mesh *item_potion;
    e3d_mesh *plaque;       /* Small faceted brass square plaque */
    e3d_mesh *msg_post;     /* Crossroads Daily Fact / Wisdom Message Post */

    /* Nature, Trees & Dungeon Props */
    e3d_mesh *tree;
    e3d_mesh *pine;
    e3d_mesh *palm;
    e3d_mesh *cherry_tree;
    e3d_mesh *willow_tree;
    e3d_mesh *bush;
    e3d_mesh *bush_berries;
    e3d_mesh *rock;
    e3d_mesh *stalagmite;
    e3d_mesh *crystal;
    e3d_mesh *pillar;

    /* Village & Wild Animals */
    e3d_mesh *animal_cat;
    e3d_mesh *animal_dog;
    e3d_mesh *animal_sheep;
    e3d_mesh *animal_chicken;
    e3d_mesh *animal_deer;

    /* Enemies & Projectiles */
    e3d_mesh *slime;
    e3d_mesh *skel_sword;
    e3d_mesh *skel_archer;
    e3d_mesh *skel_mage;
    e3d_mesh *skel_big;
    e3d_mesh *mimic_closed;
    e3d_mesh *mimic_open;
    e3d_mesh *dk_sword;
    e3d_mesh *dk_xbow;
    e3d_mesh *dk_captain;
    e3d_mesh *dread_lancer;
    e3d_mesh *dread_lancer_charge;
    e3d_mesh *arrow_3d;
    e3d_mesh *magic_bolt;
    e3d_mesh *shock_ring;
} sp_meshes_t;

extern sp_meshes_t g_mesh;

void sp_meshes_init(e3d_t *e);
void sp_meshes_apply_theme(e3d_t *e, uint8_t theme_id);
const char *sp_theme_name(uint8_t theme_id);
void sp_meshes_free(void);
