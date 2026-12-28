/*
 * sprawl_meshes.c — Procedural RGB565 textures & low-poly 3D mesh builders
 * Clean, self-contained public code with zero external asset dependencies.
 */
#include "sprawl_meshes.h"
#include "sprawl_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

sp_meshes_t g_mesh;
e3d_sprite  g_smoke_spr[3];
static uint8_t s_smoke_bits[3][32]; /* 3 x (16x16 / 8) = 96 bytes total for dithered smoke puffs! */
e3d_sprite  g_magic_spr[8][2];      /* 8 Class-Unique 24x24 RGB565 Animated Magic/Slash Sprites! */
static uint16_t s_magic_px[8][2][24 * 24];
/* Krivanek et al. (2003) 4-Angle Pre-Baked Binary-Cutout Tree Impostors (90 KB in PSRAM, 0 B on flash/SD!) */
e3d_sprite  g_tree_imp[SP_TREE_IMP_SPECIES][SP_TREE_IMP_ANGLES];
const float g_tree_imp_cy[SP_TREE_IMP_SPECIES] = { 2.75f, 3.25f, 3.00f, 2.70f, 2.75f };
const float g_tree_imp_wh[SP_TREE_IMP_SPECIES] = { 6.20f, 7.20f, 6.60f, 6.10f, 6.20f };
static uint16_t *s_tree_imp_buf = NULL;
/* RiLoD / Krivanek 4-Angle Distant Clockwork Skyline Impostors (160 KB in PSRAM, 0 B on flash/SD!) */
e3d_sprite  g_sky_imp[SP_SKY_IMP_COUNT][SP_SKY_IMP_ANGLES];
const float g_sky_imp_cy[SP_SKY_IMP_COUNT] = { 7.20f, 7.60f, 4.70f, 3.30f, 6.20f };
const float g_sky_imp_wh[SP_SKY_IMP_COUNT] = { 15.6f, 16.8f, 11.4f, 7.60f, 13.4f };
static uint16_t *s_sky_imp_buf = NULL;
/* Mid-Distance 4-Angle Baked Town-House Impostors (301 KB in PSRAM, 0 B on flash/SD!) */
e3d_sprite  g_house_imp[SP_HOUSE_IMP_COUNT][SP_HOUSE_IMP_ANGLES];
const float g_house_imp_cy[SP_HOUSE_IMP_COUNT] = {
    2.70f, 3.60f, 3.35f, 3.45f, 3.75f, 3.00f, 3.00f, 3.95f,
    2.65f, 2.70f, 3.65f, 3.60f
};
const float g_house_imp_wh[SP_HOUSE_IMP_COUNT] = {
    6.40f, 8.20f, 7.60f, 8.00f, 8.80f, 7.00f, 7.00f, 9.00f,
    6.20f, 6.40f, 8.60f, 8.20f
};
static uint16_t *s_house_imp_buf = NULL;

#define TEX_SZ 32
static uint16_t s_tex_bufs[E3D_MAX_TEXTURES][TEX_SZ * TEX_SZ];
/* Crisp 64x64 Hero Focal Atlases (Clock Face, Arched Window, Notice Board, Double Brass Vault Door, Gear/Pipe Relief!) */
#define TEX_HI_SZ 64
static uint16_t s_tex_clock64[TEX_HI_SZ * TEX_HI_SZ];
static uint16_t s_tex_window64[TEX_HI_SZ * TEX_HI_SZ];
static uint16_t s_tex_notice64[TEX_HI_SZ * TEX_HI_SZ];
static uint16_t s_tex_sp_door64[TEX_HI_SZ * TEX_HI_SZ];
static uint16_t s_tex_sp_gears64[TEX_HI_SZ * TEX_HI_SZ];

static uint32_t tex_hash(int x, int y, uint32_t seed) {
    uint32_t h = ((uint32_t)x * 374761393u + (uint32_t)y * 668265263u) ^ seed;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

const char *sp_theme_name(uint8_t theme_id) {
    static const char *names[7] = {
        "Cozy Sprawl (Tudor)",
        "Threeshells Port (Coastal)",
        "Clockwork Steamworks",
        "Elfwood Glade (Living)",
        "Northern Frosthold",
        "Sunstone Oasis (Desert)",
        "Swamp Decay (Vampire Mire)",
    };
    return (theme_id < 7) ? names[theme_id] : names[0];
}

/* Re-skin ground/water for regional biome themes (6 = Swamp Decay on Vampire Island ONLY!) */
void sp_meshes_apply_theme(e3d_t *e, uint8_t theme_id) {
    bool is_swamp = (theme_id == 6);
    theme_id = 0; /* Keep base Island Village architecture textures locked; Swamp Decay tints ground + uses sw_* buildings! */

    for (int y = 0; y < TEX_SZ; y++) {
        for (int x = 0; x < TEX_SZ; x++) {
            int i = y * TEX_SZ + x;
            int n0 = (int)(tex_hash(x, y, 11) & 31) - 16;
            int n1 = (int)(tex_hash(x >> 1, y >> 1, 29) & 15) - 8;
            int n2 = (int)(tex_hash(x >> 2, y >> 2, 71) & 15) - 8;
            int grain = ((tex_hash(x >> 2, y, 61) & 7) - 4) * 2;
            int blade = ((tex_hash(x, y >> 1, 43) & 7) == 0) ? 14 : 0;
            int flk = ((tex_hash(x, y, 97) & 63) == 0) ? 26 : 0;

            int cob = (((x + (y & 8 ? 4 : 0)) & 7) == 0 || (y & 7) == 0) ? -24 : 8;
            int stv = (int)(tex_hash((x + (y & 8 ? 4 : 0)) >> 3, y >> 3, 53) & 15) - 8;
            int brk = ((y & 7) == 0 || ((x + (y & 8 ? 8 : 0)) & 15) == 0) ? -30 : 6;
            int bvar = (int)(tex_hash((x + (y & 8 ? 8 : 0)) >> 4, y >> 3, 19) & 15) - 8;
            int logl = (y & 7) == 0 ? -28 : ((y & 7) == 1 ? 12 : 0);
            int vb = (x & 7) == 0 ? -30 : ((x & 7) == 1 ? 10 : 0);
            int shg = ((y & 7) == 0) ? -32 : (((y & 7) == 7) ? -14 : 6);
            int ssep = (((x + (y & 8 ? 4 : 0)) & 7) == 0) ? -18 : 0;
            int sv = (int)(tex_hash((x + (y & 8 ? 4 : 0)) >> 3, y >> 3, 83) & 15) - 8;
            int sd = shg + ssep + sv;
            bool beam = (x < 2 || x >= 30 || y < 2 || y >= 30 || (y >= 15 && y <= 16));

            if (theme_id == 0) {
                /* 0: Cozy Sprawl (Classic Half-Timbered Tudor Village) */
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(68 + n1 + n2 / 2 + flk, 134 + n0 / 2 + blade + flk / 2, 56 + n1 / 2);
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(54 + n1, 110 + n0 / 2 + blade / 2, 62 + n1 + n2 / 2);
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(172 + cob + stv, 158 + cob + stv, 132 + cob + stv / 2);
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(134 + brk + bvar, 130 + brk + bvar, 124 + brk + bvar);
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(138 + logl + grain, 94 + logl / 2 + grain / 2, 54 + logl / 2);
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(104 + grain, 72 + grain / 2, 44) : sp_rgb565(214 + n1 / 2 + n2 / 2, 198 + n1 / 2, 170 + n1 / 2);
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(154 + sd, 62 + sd / 2, 48 + sd / 2);
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(56 + sd / 2, 106 + sd, 156 + sd);
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(68 + sd / 2, 118 + sd, 82 + sd / 2);
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(118 + sd, 74 + sd / 2, 46 + sd / 2);
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(168 + vb + n1, 56 + vb / 2, 48 + vb / 2);
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(198 + brk / 2 + n2 / 2, 198 + brk / 2 + n2 / 2, 208 + brk / 2);
            } else if (theme_id == 1) {
                /* 1: Threeshells Port (Whitewashed Coastal Stucco + Sky-Blue & Seafoam Seashell Roofs!) */
                int shell = (((x + (y & 4 ? 4 : 0)) & 7) == 0 || (y & 7) == 0) ? 26 : -6;
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(78 + n1 + flk, 146 + n0 / 2 + blade, 72 + n1);
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(66 + n1, 128 + n0 / 2, 82 + n1);
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(204 + cob + stv, 196 + cob + stv, 174 + cob);
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(168 + brk / 2 + bvar, 176 + brk / 2 + bvar, 184 + brk / 2);
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(162 + logl + grain, 146 + logl / 2, 126 + logl / 2); /* Driftwood */
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(82 + grain, 152 + grain / 2, 198) : sp_rgb565(234 + n1 / 2, 238 + n1 / 2, 242); /* Whitewash + sky-blue trim */
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(62 + shell + sd / 2, 158 + shell + sd / 2, 224 + sd / 2); /* Sky Blue Shell Tiles */
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(46 + shell + sd / 2, 134 + shell + sd / 2, 206 + sd / 2); /* Deep Ocean Tiles */
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(76 + shell + sd / 2, 184 + shell + sd / 2, 182 + sd / 2); /* Seafoam Teal */
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(94 + shell + sd / 2, 168 + shell + sd / 2, 214 + sd / 2); /* Coastal Azure */
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(82 + vb / 2, 154 + vb / 2, 196 + vb / 2);                 /* Boathouse Blue Planks */
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(222 + brk / 3, 232 + brk / 3, 242 + brk / 3);             /* Pearl Limestone */
            } else if (theme_id == 2) {
                /* 2: Clockwork Steamworks (Riveted Soot-Brick, Brass & Verdigris Copper Roofs!) */
                bool rivet = ((x & 7) == 1 && (y & 7) == 1);
                int rv = rivet ? 42 : 0;
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(82 + n1, 108 + n0 / 2, 64 + n1);
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(68 + n1, 88 + n0 / 2, 62 + n1);
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(112 + cob + stv, 114 + cob + stv, 124 + cob);
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(88 + brk + bvar, 86 + brk + bvar, 96 + brk);
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(132 + logl + rv, 94 + logl / 2 + rv / 2, 52 + logl / 2);  /* Riveted Bronze */
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(168 + rv, 128 + rv / 2, 54) : sp_rgb565(138 + brk / 2 + n1, 116 + brk / 2, 104 + brk / 2); /* Brass-Framed Brick */
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(172 + sd / 2 + rv, 118 + sd / 2 + rv / 2, 56 + sd / 2);   /* Riveted Copper */
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(64 + sd / 2 + rv, 144 + sd / 2 + rv / 2, 134 + sd / 2);   /* Verdigris Patina */
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(72 + sd / 2 + rv, 138 + sd / 2, 118 + sd / 2);            /* Oxidized Copper */
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(146 + sd / 2 + rv, 116 + sd / 2, 62 + sd / 2);            /* Burnished Brass */
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(118 + vb / 2 + rv, 74 + vb / 2, 58 + vb / 2);             /* Iron-Clad Foundry */
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(134 + brk / 2 + rv, 138 + brk / 2 + rv, 148 + brk / 2);   /* Steel Ashlar */
            } else if (theme_id == 3) {
                /* 3: Elfwood Glade (Golden Carved Living-Timber + Emerald Leaf & Gold-Moss Roofs!) */
                int barkg = ((x & 3) == 0) ? -18 : 8;
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(56 + n1 + flk / 2, 142 + n0 / 2 + blade, 72 + n1);
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(42 + n1, 118 + n0 / 2 + blade, 68 + n1);
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(146 + cob + stv, 152 + cob + stv, 116 + cob);
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(116 + brk + bvar, 138 + brk + bvar, 112 + brk);           /* Mossy Rune Stone */
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(156 + logl + grain, 124 + logl / 2, 74 + logl / 2);       /* Golden Heartwood */
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(76 + grain, 128 + grain / 2, 68) : sp_rgb565(188 + barkg / 2 + n1, 162 + barkg / 2, 114 + barkg / 2); /* Carved Pale Wood + Vine Trim */
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(62 + sd / 2, 144 + sd, 74 + sd / 2);                      /* Living Emerald Leaves */
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(52 + sd / 2, 132 + sd, 108 + sd / 2);                     /* Sylvan Jade Canopy */
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(126 + sd / 2, 164 + sd, 64 + sd / 2);                     /* Golden Sun-Moss */
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(82 + sd / 2, 136 + sd, 68 + sd / 2);                      /* Woven Fern Roof */
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(132 + vb + n1, 102 + vb / 2, 62 + vb / 2);                /* Cedar Tree-Barn */
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(214 + brk / 3, 212 + brk / 3, 184 + brk / 3);             /* Elven Moonstone */
            } else if (theme_id == 4) {
                /* 4: Northern Frosthold (Nordic Granite Masonry + Snow-Frosted Indigo Slate Roofs!) */
                int frost = (y < 10 || ((x + y) & 7) == 0) ? 58 : 0;
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(186 + n1, 206 + n0 / 2, 218 + n1);                        /* Frosty Snow-Meadow */
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(124 + n1, 152 + n0 / 2, 168 + n1);                        /* Tundra Moss */
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(142 + cob + stv, 152 + cob + stv, 168 + cob);             /* Frosty Slate Cobbles */
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(108 + brk + bvar, 116 + brk + bvar, 134 + brk);           /* Nordic Granite */
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(94 + logl + grain, 74 + logl / 2, 62 + logl / 2);         /* Dark Spruce Logs */
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(68 + grain, 62 + grain / 2, 72) : sp_rgb565(168 + brk / 2 + n1, 178 + brk / 2, 194 + brk / 2); /* Cold Stone & Timber */
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(84 + sd / 2 + frost, 98 + sd / 2 + frost, 138 + sd / 2 + frost);  /* Snow-Dusted Slate */
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(68 + sd / 2 + frost, 88 + sd / 2 + frost, 134 + sd / 2 + frost);  /* Deep Nordic Indigo */
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(96 + sd / 2 + frost, 126 + sd / 2 + frost, 146 + sd / 2 + frost); /* Glacial Pine Roof */
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(102 + sd / 2 + frost, 108 + sd / 2 + frost, 124 + sd / 2 + frost);/* Frost Shingles */
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(112 + vb / 2, 68 + vb / 2, 76 + vb / 2);                  /* Nordic Red Timber */
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(198 + brk / 3, 212 + brk / 3, 232 + brk / 3);             /* Ice-Cut Fortress Stone */
            } else {
                /* 5: Sunstone Oasis (Warm Desert Adobe Sandstone + Turquoise & Sun-Gold Glazed Roofs!) */
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(196 + n1, 172 + n0 / 2, 114 + n1);                        /* Sunlit Steppe */
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(178 + n1, 146 + n0 / 2, 92 + n1);                         /* Ochre Dunes */
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(208 + cob + stv, 176 + cob + stv, 126 + cob);             /* Warm Sandstone Plaza */
                s_tex_bufs[TEX_STONE_WALL][i]   = sp_rgb565(186 + brk + bvar, 148 + brk + bvar, 102 + brk);           /* Carved Sandstone */
                s_tex_bufs[TEX_TIMBER_WALL][i]  = sp_rgb565(156 + logl + grain, 112 + logl / 2, 68 + logl / 2);       /* Desert Palm Wood */
                s_tex_bufs[TEX_PLASTER_CREAM][i]= beam ? sp_rgb565(184 + grain, 136 + grain / 2, 66) : sp_rgb565(228 + n1 / 2, 194 + n1 / 2, 142 + n1 / 2); /* Warm Adobe + Gold Band */
                s_tex_bufs[TEX_ROOF_RED][i]     = sp_rgb565(196 + sd / 2, 104 + sd / 2, 56 + sd / 2);                 /* Desert Terracotta */
                s_tex_bufs[TEX_ROOF_BLUE][i]    = sp_rgb565(48 + sd / 2, 166 + sd / 2, 174 + sd / 2);                 /* Glazed Turquoise Tile */
                s_tex_bufs[TEX_ROOF_GREEN][i]   = sp_rgb565(214 + sd / 2, 168 + sd / 2, 58 + sd / 2);                 /* Sun-Gold Tile */
                s_tex_bufs[TEX_ROOF_BROWN][i]   = sp_rgb565(184 + sd / 2, 132 + sd / 2, 74 + sd / 2);                 /* Ochre Clay Roof */
                s_tex_bufs[TEX_BARN_RED][i]     = sp_rgb565(192 + vb / 2, 114 + vb / 2, 68 + vb / 2);                 /* Terracotta Adobe */
                s_tex_bufs[TEX_MARBLE_STONE][i] = sp_rgb565(234 + brk / 3, 208 + brk / 3, 152 + brk / 3);             /* Sunstone Temple Marble */
            }
            if (is_swamp) {
                /* 6: Swamp Decay Terrain Override (Vampire Island ONLY!) — murky bog moss, rotting peat, eerie dark water */
                int bog = ((tex_hash(x >> 1, y >> 1, 311) & 7) == 0) ? -18 : 0;
                int mos = ((tex_hash(x, y, 313) & 15) == 0) ? 18 : 0;
                s_tex_bufs[TEX_GRASS][i]        = sp_rgb565(56 + n1 / 2 + bog, 78 + n0 / 2 + mos, 46 + n1 / 2);
                s_tex_bufs[TEX_WILD_GRASS][i]   = sp_rgb565(44 + n1 / 2 + bog, 64 + n0 / 2 + mos, 40 + n1 / 2);
                s_tex_bufs[TEX_PATH][i]         = sp_rgb565(88 + cob + stv / 2, 92 + cob + stv / 2 + mos / 2, 72 + cob);
                s_tex_bufs[TEX_SAND][i]         = sp_rgb565(94 + n0 / 2, 92 + n0 / 2, 66 + n1 / 2); /* Bog mud bank */
                int sw_w = ((x + y * 2) & 7) == 0 ? 14 : -6;
                s_tex_bufs[TEX_OCEAN][i]        = sp_rgb565(22 + sw_w, 54 + sw_w + n1 / 2, 48 + sw_w); /* Murky mire water */
                s_tex_bufs[TEX_SPARSE_PATH][i]  = sp_rgb565(74 + n0 / 2 + (cob / 2), 82 + n0 / 2 + mos / 2, 56 + n1 / 2);
            } else {
                /* Restore normal bright coastal sand, ocean & sparse path when leaving Vampire Island! */
                int rip = ((y + (x >> 2)) & 7) == 0 ? -12 : 4;
                s_tex_bufs[TEX_SAND][i] = sp_rgb565(214 + n0 / 2 + rip, 194 + n0 / 2 + rip, 144 + n1 + rip / 2);
                int wave = ((x + y * 2) & 7) == 0 ? 24 : (((x + y * 2) & 7) == 4 ? -10 : 0);
                int glint = ((tex_hash(x >> 1, y, 131) & 31) == 0 && wave > 0) ? 36 : 0;
                s_tex_bufs[TEX_OCEAN][i] = sp_rgb565(24 + wave + glint, 98 + wave + n1 + glint, 174 + wave + glint / 2);
                int dx_c = x - 16, dy_c = y - 16, dist_c = dx_c * dx_c + dy_c * dy_c;
                int sh = (int)(tex_hash(x >> 2, y >> 2, 353) & 15);
                bool stn = ((dist_c < 34 && sh < 9) || (((x - 7) * (x - 7) + (y - 9) * (y - 9)) < 18) || (((x - 24) * (x - 24) + (y - 23) * (y - 23)) < 16));
                bool drt = (!stn) && (dist_c < 130 + (sh - 7) * 14);
                s_tex_bufs[TEX_SPARSE_PATH][i] = stn ? sp_rgb565(168 + n1 / 2, 162 + n1 / 2, 148 + n1 / 2)
                                                     : (drt ? sp_rgb565(146 + n0 / 2, 118 + n0 / 2, 82 + n1 / 2)
                                                            : sp_rgb565(64 + n0 / 2, 124 + n0 / 2, 56 + n1 / 2));
            }
        }
    }
    if (e) sp_meshes_bind_textures(e);
}

void sp_meshes_bind_textures(e3d_t *e) {
    if (!e) return;
    for (int s = TEX_GRASS; s <= TEX_SLOT_LAST; s++) {
        if (s == TEX_CLOCK_FACE)        e3d_set_texture(e, s, s_tex_clock64,    TEX_HI_SZ);
        else if (s == TEX_WINDOW_WARM)  e3d_set_texture(e, s, s_tex_window64,   TEX_HI_SZ);
        else if (s == TEX_NOTICE_BOARD) e3d_set_texture(e, s, s_tex_notice64,   TEX_HI_SZ);
        else if (s == TEX_SP_DOOR)      e3d_set_texture(e, s, s_tex_sp_door64,  TEX_HI_SZ);
        else if (s == TEX_SP_GEARS)     e3d_set_texture(e, s, s_tex_sp_gears64, TEX_HI_SZ);
        else                            e3d_set_texture(e, s, s_tex_bufs[s],    TEX_SZ);
    }
}

static void gen_textures(e3d_t *e) {
    for (int y = 0; y < TEX_SZ; y++) {
        for (int x = 0; x < TEX_SZ; x++) {
            int i = y * TEX_SZ + x;
            int n0 = (int)(tex_hash(x, y, 11) & 31) - 16;
            int n1 = (int)(tex_hash(x >> 1, y >> 1, 29) & 15) - 8;
            int blade = ((tex_hash(x, y >> 1, 43) & 7) == 0) ? 14 : 0;
            int grain = ((tex_hash(x >> 2, y, 61) & 7) - 4) * 2;

            /* Base theme-invariant textures (Sand, Ocean, Farm, Wood Floor, Mission Floors, Foliage, Runes, Wool) */
            int rip = ((y + (x >> 2)) & 7) == 0 ? -12 : 4;
            s_tex_bufs[TEX_SAND][i] = sp_rgb565(214 + n0 / 2 + rip, 194 + n0 / 2 + rip, 144 + n1 + rip / 2);

            int wave = ((x + y * 2) & 7) == 0 ? 24 : (((x + y * 2) & 7) == 4 ? -10 : 0);
            int glint = ((tex_hash(x >> 1, y, 131) & 31) == 0 && wave > 0) ? 36 : 0;
            s_tex_bufs[TEX_OCEAN][i] = sp_rgb565(24 + wave + glint, 98 + wave + n1 + glint, 174 + wave + glint / 2);

            int furrow = (y & 3) == 0 ? -26 : ((y & 3) == 1 ? 10 : 0);
            s_tex_bufs[TEX_FARM][i] = sp_rgb565(108 + furrow + n1 / 2, 76 + furrow / 2, 48 + furrow / 2);

            int plank = (y & 7) == 0 ? -28 : ((x + (y & 8 ? 16 : 0)) & 15) == 0 ? -18 : 0;
            s_tex_bufs[TEX_WOOD_FLOOR][i] = sp_rgb565(148 + plank + grain, 102 + plank / 2 + grain / 2, 60 + plank / 2);

            s_tex_bufs[TEX_FOREST_FLOOR][i] = sp_rgb565(50 + n1, 102 + n0 / 2 + blade / 2, 52 + n1);
            s_tex_bufs[TEX_CAVE_FLOOR][i] = sp_rgb565(82 + n0 / 2, 86 + n0 / 2, 96 + n1);

            int tile = ((x & 15) == 0 || (y & 15) == 0) ? -24 : 4;
            s_tex_bufs[TEX_CASTLE_FLOOR][i] = sp_rgb565(118 + tile + n1 / 2, 118 + tile + n1 / 2, 128 + tile);

            int crk = ((x ^ y) & 7) == 0 ? -16 : 4;
            s_tex_bufs[TEX_CAVE_WALL][i] = sp_rgb565(66 + n0 / 2 + crk, 64 + n0 / 2 + crk, 76 + n1 + crk);

            int cbrk = ((y & 7) == 0 || ((x + (y & 8 ? 8 : 0)) & 15) == 0) ? -28 : 6;
            s_tex_bufs[TEX_CASTLE_WALL][i] = sp_rgb565(96 + cbrk + n1 / 2, 100 + cbrk + n1 / 2, 116 + cbrk);

            int brg = ((x & 3) == 0) ? -22 : (((x + (y >> 3)) & 3) == 1 ? 10 : 0);
            s_tex_bufs[TEX_BARK][i] = sp_rgb565(112 + brg + n1, 74 + brg / 2 + n1 / 2, 42 + brg / 2);

            int lf = (int)(tex_hash(x >> 1, y >> 1, 101) & 31) - 16;
            int sun = (((x + y) & 7) == 0) ? 16 : 0;
            s_tex_bufs[TEX_LEAVES][i] = sp_rgb565(58 + lf / 2 + sun / 2, 138 + lf + sun, 56 + lf / 2);

            int pn = (int)(tex_hash(x, y >> 1, 107) & 31) - 16;
            s_tex_bufs[TEX_PINE_NEEDLES][i] = sp_rgb565(38 + pn / 2, 104 + pn, 58 + pn / 2);

            int bl = (int)(tex_hash(x >> 1, y >> 1, 113) & 31) - 16;
            int wht = ((tex_hash(x, y, 127) & 7) == 0) ? 28 : 0;
            s_tex_bufs[TEX_BLOSSOM][i] = sp_rgb565(238 + bl / 2 + wht / 2, 152 + bl + wht, 186 + bl + wht);

            int wl = ((x & 3) == 0) ? -20 : 10;
            s_tex_bufs[TEX_WILLOW_LEAVES][i] = sp_rgb565(84 + wl / 2 + n1, 142 + wl + n1, 78 + wl / 2);

            int dx = x - 16, dy = y - 16;
            int ring = ((dx * dx + dy * dy) >> 3) & 7;
            int glow = (ring == 0 || ring == 3 || ring == 6) ? 46 : -14;
            s_tex_bufs[TEX_PORTAL_RUNE][i] = sp_rgb565(68 + glow, 204 + glow, 246 + glow / 2);

            int wll = (int)(tex_hash(x >> 1, y >> 1, 149) & 15) - 8;
            s_tex_bufs[TEX_WOOL][i] = sp_rgb565(238 + wll, 234 + wll, 224 + wll);

            /* Rocky Merfolk Grotto Wall: sea-carved wet coastal blue-slate rock with horizontal tide strata & damp mineral seams */
            int gstr = (((y + ((x >> 2) & 3)) & 7) == 0) ? -22 : ((((y + 2) & 7) == 0) ? 14 : 0);
            int gcrk = (((x ^ (y * 2)) & 15) == 0) ? -18 : 0;
            int gglt = ((tex_hash(x, y, 163) & 31) == 0) ? 24 : 0; /* damp wet stone sheen */
            int gmoss = (y > 22 && ((tex_hash(x >> 1, y >> 1, 173) & 3) == 0)) ? 18 : 0; /* subtle waterline sea-moss */
            s_tex_bufs[TEX_GROTTO_WALL][i] = sp_rgb565(
                52 + n0 / 2 + gstr / 2 + gcrk + gglt / 2 - gmoss / 3,
                76 + n0 / 2 + gstr / 2 + gcrk + gglt + gmoss,
                96 + n1 + gstr / 2 + gcrk + gglt);

            /* Rocky Merfolk Grotto Floor: wet smooth coastal stone & damp blue-gray cobble pebbles */
            int gpeb = (int)(tex_hash(x >> 2, y >> 2, 181) & 15) - 8;
            int gseam = ((x & 3) == 0 || (y & 3) == 0) ? -10 : 6;
            s_tex_bufs[TEX_GROTTO_FLOOR][i] = sp_rgb565(
                66 + gpeb + gseam / 2 + n1 / 2,
                84 + gpeb + gseam / 2 + n1 / 2,
                98 + gpeb + gseam + n1 / 2);

            /* Merfolk Iridescent Fish-Scale Texture: staggered overlapping semi-circular sea-scales */
            {
                int sy = y & 7;
                int sx = (x + ((y & 8) ? 4 : 0)) & 7;
                int dx_s = sx - 4, dy_s = sy - 2;
                int d2_s = dx_s * dx_s + dy_s * dy_s;
                int rim  = (d2_s >= 12 && d2_s <= 17) ? -38 : ((d2_s <= 4) ? 28 : 4);
                int shim = ((tex_hash(x >> 2, y >> 2, 193) & 3) == 0 && d2_s < 10) ? 22 : 0;
                s_tex_bufs[TEX_MERFOLK_SCALE][i] = sp_rgb565(
                    44 + rim / 2 + shim + n1 / 2,
                    156 + rim + shim + n1 / 2,
                    178 + rim + shim + n0 / 3);
            }

            /* Desert Lamia (Snake People) Diamondback Serpent Scale Texture: gold/ochre/bronze diamond bands */
            {
                int dy_d = ((y + 2) & 7) - 4;
                int dx_d = ((x + ((y & 8) ? 4 : 0)) & 7) - 4;
                int manh = (dx_d < 0 ? -dx_d : dx_d) + (dy_d < 0 ? -dy_d : dy_d);
                int band = (((x + y) & 15) < 4) ? -28 : 10;
                int edge = (manh == 3 || manh == 4) ? -34 : ((manh <= 1) ? 24 : 2);
                s_tex_bufs[TEX_LAMIA_SCALE][i] = sp_rgb565(
                    198 + band + edge + n1 / 2,
                    154 + band + edge + n1 / 2,
                    74  + band / 2 + edge / 2 + n1 / 3);
            }

            /* Crisp Sea-Salt Whitewashed Island Stucco (House Style 2: Coastal Villa) */
            {
                bool trim = (y < 2 || y >= 30 || x < 2 || x >= 30);
                int st = (int)(tex_hash(x >> 1, y >> 1, 211) & 15) - 8;
                s_tex_bufs[TEX_WHITEWASH][i] = trim
                    ? sp_rgb565(94 + st / 2, 152 + st / 2, 198 + st / 2)
                    : sp_rgb565(234 + st / 2 + n1 / 3, 236 + st / 2 + n1 / 3, 232 + st / 2);
            }

            /* Sun-Baked Terracotta Clay Roof Tiles (House Style 3: Stone & Cedar Island Chalet) */
            {
                int row_l = ((y & 7) == 0) ? -34 : (((y & 7) == 7) ? -14 : 10);
                int rib   = (((x + ((y & 8) ? 4 : 0)) & 7) == 0) ? -22 : 6;
                int tv    = (int)(tex_hash((x + ((y & 8) ? 4 : 0)) >> 3, y >> 3, 223) & 15) - 8;
                int td    = row_l + rib + tv;
                s_tex_bufs[TEX_TERRACOTTA][i] = sp_rgb565(184 + td, 92 + td / 2, 58 + td / 2);
            }

            /* Steampunk Theme 1: Rich Terracotta-Ochre Victorian Brick w/ Dark Mortar, Bevel & Riveted Brass Top Strap! */
            {
                bool strap_edge = (y == 0 || y == 3);
                bool strap_body = (y == 1 || y == 2);
                bool strap_riv  = (y == 1) && ((x & 3) == 1);
                bool band_ao    = (y == 4 || y == 31);
                int by_row = y & 7;
                int bx_col = (x + ((y & 8) ? 8 : 0)) & 15;
                bool mortar = (by_row == 0 || bx_col == 0);
                bool bevel_hi = (!mortar) && (by_row == 1 || bx_col == 1);
                bool bevel_lo = (!mortar) && (by_row == 7 || bx_col == 15);
                int bv_s = (int)(tex_hash((x + ((y & 8) ? 8 : 0)) >> 4, y >> 3, 233) & 23) - 11;
                int soot = (y > 26) ? -(y - 26) * 4 : 0;
                if (strap_edge) {
                    s_tex_bufs[TEX_SP_BRICK][i] = sp_rgb565(56, 38, 24); /* Crisp dark-ink iron strap border */
                } else if (strap_body) {
                    s_tex_bufs[TEX_SP_BRICK][i] = strap_riv
                        ? sp_rgb565(244, 204, 108) /* Tight rhythmic golden rivets every 4px! */
                        : sp_rgb565(154 + (y == 1 ? 12 : -10), 112 + (y == 1 ? 10 : -8), 52);
                } else if (mortar) {
                    s_tex_bufs[TEX_SP_BRICK][i] = sp_rgb565(56 + soot / 2, 34 + soot / 2, 26 + soot / 2);
                } else {
                    int sh = (bevel_hi ? 16 : (bevel_lo ? -16 : 0)) + (band_ao ? -24 : 0) + soot;
                    s_tex_bufs[TEX_SP_BRICK][i] = sp_rgb565(148 + bv_s + sh, 74 + bv_s / 2 + sh / 2, 52 + bv_s / 2 + sh / 2);
                }
            }

            /* Steampunk Theme 2: Deep Verdigris Copper Dome Sheets w/ Dark Iron Ribs & Dense Rib Rivets! */
            {
                int sx_c = x & 7;
                bool rib_c = (sx_c == 0);
                bool rib_riv = (sx_c == 1) && ((y & 3) == 1);
                bool hi_c  = (sx_c == 1 && !rib_riv);
                bool sh_l  = (sx_c == 7);
                bool rust  = ((tex_hash(x >> 2, y >> 2, 243) & 7) == 0 && (y > 16));
                int seam_h = ((y & 15) == 0) ? -32 : (((y & 15) == 1) ? 16 : 0);
                int cv = (int)(tex_hash(x >> 2, y >> 2, 241) & 15) - 7;
                int add = (rib_c ? -44 : (hi_c ? 22 : (sh_l ? -18 : 0))) + seam_h + cv;
                if (rib_riv) {
                    s_tex_bufs[TEX_SP_COPPER][i] = sp_rgb565(214, 178, 96); /* Brass rivets along copper dome seams! */
                } else if (rust && !rib_c) {
                    s_tex_bufs[TEX_SP_COPPER][i] = sp_rgb565(122 + cv + seam_h / 2, 92 + cv + seam_h / 2, 62 + cv);
                } else {
                    s_tex_bufs[TEX_SP_COPPER][i] = sp_rgb565(56 + add / 2, 138 + add, 124 + add);
                }
            }

            /* Steampunk Theme 3: Burnished Riveted Brass Boiler Plate w/ Dark Ink Seams & Dense 4px Perimeter Rivets! */
            {
                int px = x & 15, py = y & 15;
                bool seam   = (px == 0 || py == 0);
                bool hi_e   = (!seam) && (px == 1 || py == 1);
                bool lo_e   = (!seam) && (px == 15 || py == 15);
                bool edge_v = (px == 2 || px == 13) && ((py & 3) == 2);
                bool edge_h = (py == 2 || py == 13) && ((px & 3) == 2);
                bool riv_b  = (!seam) && (edge_v || edge_h);
                bool sh_v   = (px == 3 || px == 14) && ((py & 3) == 3);
                bool sh_h   = (py == 3 || py == 14) && ((px & 3) == 3);
                bool riv_sh = (!seam && !riv_b) && (sh_v || sh_h);
                int bv = (int)(tex_hash(x >> 4, y >> 4, 251) & 17) - 8;
                int grad = (py < 4) ? (12 - py * 3) : ((py > 11) ? -(py - 11) * 4 : 0);
                if (seam)        s_tex_bufs[TEX_SP_BRASS][i] = sp_rgb565(56, 38, 22);
                else if (riv_b)  s_tex_bufs[TEX_SP_BRASS][i] = sp_rgb565(244, 206, 110);
                else if (riv_sh) s_tex_bufs[TEX_SP_BRASS][i] = sp_rgb565(104, 74, 34);
                else {
                    int sh = (hi_e ? 18 : (lo_e ? -20 : grad));
                    s_tex_bufs[TEX_SP_BRASS][i] = sp_rgb565(166 + sh + bv, 122 + sh + bv / 2, 56 + sh / 2);
                }
            }

            /* Onsen Theme 1: Dark Hinoki Cedar Timber Framing Warm Translucent Shoji Paper Lattice */
            {
                bool beam = (x < 3 || x >= 29 || y < 3 || y >= 29 || x == 15 || x == 16);
                bool slat = (!beam) && ((x & 7) == 0 || (y & 7) == 0);
                int wv = (int)(tex_hash(x >> 1, y >> 2, 263) & 11) - 5;
                if (beam) {
                    s_tex_bufs[TEX_ONSEN_TIMBER][i] = sp_rgb565(72 + wv, 48 + wv / 2, 34 + wv / 2);
                } else if (slat) {
                    s_tex_bufs[TEX_ONSEN_TIMBER][i] = sp_rgb565(116 + wv, 82 + wv / 2, 54 + wv / 2);
                } else {
                    s_tex_bufs[TEX_ONSEN_TIMBER][i] = sp_rgb565(242 + n1 / 3, 232 + n1 / 3, 204 + n1 / 3);
                }
            }

            /* Onsen Theme 2: Snow-Dusted Indigo-Charcoal Japanese Kawara Ceramic Roof Tiles */
            {
                int krow = ((y & 7) == 0) ? -28 : (((y & 7) == 7) ? -12 : 10);
                int krib = (((x + ((y & 8) ? 3 : 0)) & 5) == 0) ? 16 : -6;
                int kv = (int)(tex_hash(x >> 2, y >> 3, 271) & 11) - 5;
                int snow_edge = 7 + (int)(tex_hash(x >> 2, 1, 277) & 3);
                if (y < snow_edge) {
                    s_tex_bufs[TEX_ONSEN_ROOF][i] = sp_rgb565(228 + kv, 236 + kv, 246 + kv / 2);
                } else {
                    int kd = krow + krib + kv;
                    s_tex_bufs[TEX_ONSEN_ROOF][i] = sp_rgb565(56 + kd / 2, 68 + kd / 2, 86 + kd);
                }
            }

            /* Medieval Theme 1: Half-Timbered Tudor Wattle-and-Daub Plaster w/ Dark Oak Cross-Bracing */
            {
                bool edge_b = (x < 3 || x >= 29 || y < 3 || y >= 29 || y == 15 || y == 16 || x == 15 || x == 16);
                int diag1 = (x - y), diag2 = (x + y - 31);
                bool brace = (y < 16) && ((diag1 >= -1 && diag1 <= 1) || (diag2 >= -1 && diag2 <= 1));
                int wv = (int)(tex_hash(x >> 1, y >> 1, 281) & 11) - 5;
                if (edge_b || brace) {
                    s_tex_bufs[TEX_MED_TIMBER][i] = sp_rgb565(64 + wv, 44 + wv / 2, 30 + wv / 2);
                } else {
                    s_tex_bufs[TEX_MED_TIMBER][i] = sp_rgb565(222 + n1 / 2 + wv / 2, 208 + n1 / 2 + wv / 2, 178 + n1 / 2);
                }
            }

            /* Medieval Theme 2: Woven Golden Straw Thatch Roof */
            {
                int strand = ((x * 3 + (y >> 2)) & 3) == 0 ? -24 : 12;
                int layer  = ((y & 7) == 7) ? -28 : (((y & 7) == 0) ? 14 : 0);
                int sv = (int)(tex_hash(x, y >> 2, 293) & 15) - 8;
                int sd = strand / 2 + layer + sv;
                s_tex_bufs[TEX_MED_THATCH][i] = sp_rgb565(184 + sd, 146 + sd, 74 + sd / 2);
            }

            /* Medieval Theme 3: Dark Feudal Slate Roof Shingles */
            {
                int srow = ((y & 7) == 0) ? -28 : 8;
                int scol = (((x + ((y & 8) ? 4 : 0)) & 7) == 0) ? -22 : 4;
                int sv = (int)(tex_hash((x + ((y & 8) ? 4 : 0)) >> 3, y >> 3, 307) & 15) - 8;
                int sd = srow + scol + sv;
                s_tex_bufs[TEX_MED_SLATE][i] = sp_rgb565(72 + sd / 2, 78 + sd / 2, 92 + sd);
            }

            /* Egyptian / Middle East Theme 1: Carved Golden Sandstone Blocks w/ Refined Turquoise & Gold Lotus Frieze */
            {
                bool frieze = (y >= 2 && y <= 4);
                bool f_line = (y == 1 || y == 5);
                bool lotus = frieze && ((x & 3) == 1 || (x & 3) == 2);
                int brk_d = ((y & 7) == 0 || ((x + (y & 8 ? 8 : 0)) & 15) == 0) ? -22 : 5;
                int dv = (int)(tex_hash((x + (y & 8 ? 8 : 0)) >> 4, y >> 3, 313) & 11) - 5;
                if (f_line) {
                    s_tex_bufs[TEX_DESERT_SANDSTONE][i] = sp_rgb565(156, 122, 68);
                } else if (frieze) {
                    s_tex_bufs[TEX_DESERT_SANDSTONE][i] = lotus ? sp_rgb565(52, 168, 168) : sp_rgb565(214, 174, 82);
                } else {
                    s_tex_bufs[TEX_DESERT_SANDSTONE][i] = sp_rgb565(222 + brk_d + dv, 188 + brk_d + dv / 2, 128 + brk_d / 2);
                }
            }

            /* Egyptian / Middle East Theme 2: Alabaster & Gold-Banded Dome / Bazaar Stripe */
            {
                bool band = ((y & 7) == 0 || (y & 7) == 1);
                int av = (int)(tex_hash(x >> 2, y >> 2, 317) & 11) - 5;
                s_tex_bufs[TEX_DESERT_DOME][i] = band
                    ? sp_rgb565(228 + av, 182 + av / 2, 68 + av / 2)
                    : sp_rgb565(238 + av, 224 + av, 188 + av);
            }

            /* Fantasy Woodland Giant Tree-Trunk Bark w/ Mossy Seams */
            {
                int ridge = (((x * 2 + (y >> 3)) & 7) == 0) ? -28 : ((((x * 2) & 7) == 3) ? 14 : 0);
                bool moss = (((tex_hash(x >> 1, y >> 2, 331) & 7) == 0) && ((x & 3) == 1));
                int bv = (int)(tex_hash(x >> 2, y >> 2, 337) & 15) - 8;
                s_tex_bufs[TEX_TREE_TRUNK][i] = moss
                    ? sp_rgb565(58 + bv, 114 + bv, 52 + bv)
                    : sp_rgb565(104 + ridge + bv, 70 + ridge / 2 + bv / 2, 44 + ridge / 2);
            }

            /* Cohesive Riveted Steel & Warm Copper Gnomish Space Station Hull (clean industrial plates!) */
            {
                bool patch = (x >= 16 && y < 16);
                bool seam = (x == 0 || y == 0 || x == 16 || y == 16);
                bool riv = ((x == 2 || x == 14 || x == 18 || x == 30) && (y == 2 || y == 14 || y == 18 || y == 30));
                int gv = (int)(tex_hash(x >> 2, y >> 2, 347) & 9) - 4;
                if (seam) {
                    s_tex_bufs[TEX_GNOME_HULL][i] = sp_rgb565(56, 54, 58);
                } else if (riv) {
                    s_tex_bufs[TEX_GNOME_HULL][i] = sp_rgb565(212, 176, 98);
                } else if (patch) {
                    s_tex_bufs[TEX_GNOME_HULL][i] = sp_rgb565(156 + gv, 112 + gv / 2, 82 + gv / 2); /* Warm copper plate */
                } else {
                    s_tex_bufs[TEX_GNOME_HULL][i] = sp_rgb565(126 + gv, 128 + gv, 134 + gv); /* Brushed steel plate */
                }
            }

            /* Sparse Path: Patchy Dirt & Scattered Stepping Stones peeking through Wild Grass! */
            {
                int dx_c = x - 16, dy_c = y - 16;
                int dist_c = dx_c * dx_c + dy_c * dy_c;
                int sh = (int)(tex_hash(x >> 2, y >> 2, 353) & 15);
                bool stone = ((dist_c < 34 && sh < 9) || (((x - 7) * (x - 7) + (y - 9) * (y - 9)) < 18) ||
                              (((x - 24) * (x - 24) + (y - 23) * (y - 23)) < 16));
                bool dirt = (!stone) && (dist_c < 130 + (sh - 7) * 14);
                if (stone) {
                    s_tex_bufs[TEX_SPARSE_PATH][i] = sp_rgb565(168 + n1 / 2, 162 + n1 / 2, 148 + n1 / 2);
                } else if (dirt) {
                    s_tex_bufs[TEX_SPARSE_PATH][i] = sp_rgb565(146 + n0 / 2, 118 + n0 / 2, 82 + n1 / 2);
                } else {
                    s_tex_bufs[TEX_SPARSE_PATH][i] = sp_rgb565(64 + n0 / 2, 124 + n0 / 2, 56 + n1 / 2);
                }
            }

            /* Swamp Decay Wall: Rotting dark bog-oak timber, peeling mildew plaster & creeping green swamp moss! */
            {
                bool rot_beam = (x < 3 || x >= 29 || y < 2 || y >= 30 || (y >= 15 && y <= 17));
                bool moss_drip = (y < 9 || y > 24) && ((tex_hash(x >> 1, y >> 1, 367) & 3) == 0);
                int crack = (((x ^ (y * 3)) & 15) == 0) ? -22 : 0;
                if (moss_drip) {
                    s_tex_bufs[TEX_SWAMP_WALL][i] = sp_rgb565(56 + n1, 92 + n0 / 2, 46 + n1 / 2);
                } else if (rot_beam) {
                    s_tex_bufs[TEX_SWAMP_WALL][i] = sp_rgb565(58 + grain, 52 + grain / 2, 42);
                } else {
                    s_tex_bufs[TEX_SWAMP_WALL][i] = sp_rgb565(108 + n1 + crack, 114 + n1 + crack, 94 + n1 + crack);
                }
            }

            /* Swamp Decay Roof: Sagging decaying bog shingles draped with damp dark-olive swamp moss! */
            {
                int shg = ((y & 7) == 0) ? -26 : 4;
                bool moss = ((tex_hash(x >> 1, y >> 1, 379) & 3) == 0);
                if (moss) s_tex_bufs[TEX_SWAMP_ROOF][i] = sp_rgb565(52 + shg / 2, 88 + shg / 2, 44);
                else      s_tex_bufs[TEX_SWAMP_ROOF][i] = sp_rgb565(54 + shg + n1, 58 + shg + n1, 52 + shg);
            }

            /* Graveyard Tombstone: Weathered carved granite w/ subtle lichen & etched epitaph lines */
            {
                bool etch = (x >= 6 && x <= 25 && (y == 10 || y == 14 || y == 18 || y == 22));
                bool lich = ((tex_hash(x >> 1, y >> 1, 389) & 7) == 0 && (y > 22 || x < 5));
                if (etch)      s_tex_bufs[TEX_TOMBSTONE][i] = sp_rgb565(74, 78, 76);
                else if (lich) s_tex_bufs[TEX_TOMBSTONE][i] = sp_rgb565(84 + n1, 108 + n1, 78);
                else           s_tex_bufs[TEX_TOMBSTONE][i] = sp_rgb565(142 + n0 / 2, 146 + n0 / 2, 148 + n0 / 2);
            }

            /* Victorian Brass Clock Face (Clockwork Tower, Steam Arch & Guild Citadel!) */
            {
                int cx_f = x - 16, cy_f = y - 16;
                int d2_f = cx_f * cx_f + cy_f * cy_f;
                bool rim_o = (d2_f >= 165 && d2_f <= 235);
                bool rim_i = (d2_f >= 140 && d2_f < 165);
                bool tick  = (d2_f >= 100 && d2_f <= 135) &&
                             (abs(cx_f) <= 1 || abs(cy_f) <= 1 || abs(abs(cx_f) - abs(cy_f)) <= 1);
                bool hand_min = (cx_f >= -1 && cx_f <= 1 && cy_f <= 0 && cy_f >= -10);
                bool hand_hr  = (cy_f >= -1 && cy_f <= 1 && cx_f >= 0 && cx_f <= 7);
                bool hub      = (d2_f <= 4);
                if (d2_f > 235) {
                    s_tex_bufs[TEX_CLOCK_FACE][i] = sp_rgb565(142 + n1 / 2, 104 + n1 / 2, 52 + n1 / 3); /* Brass mount */
                } else if (rim_o) {
                    s_tex_bufs[TEX_CLOCK_FACE][i] = sp_rgb565(214, 168, 72); /* Bright brass bezel */
                } else if (rim_i) {
                    s_tex_bufs[TEX_CLOCK_FACE][i] = sp_rgb565(86, 62, 34); /* Inner shadow ring */
                } else if (hub || hand_min || hand_hr || tick) {
                    s_tex_bufs[TEX_CLOCK_FACE][i] = sp_rgb565(42, 32, 24); /* Wrought-iron hands & ticks */
                } else {
                    s_tex_bufs[TEX_CLOCK_FACE][i] = sp_rgb565(246 + n1 / 4, 238 + n1 / 4, 212 + n1 / 4); /* Warm ivory dial */
                }
            }

            /* Clean Riveted Iron & Copper Rocket Hull (Gnome Aether Rocket — Beveled Boiler Plates + AO Seams!) */
            {
                bool band_r = (y == 0 || y == 15 || y == 16 || y == 31);
                bool hi_r   = (y == 1 || y == 17);
                bool seam_v = (x == 0 || x == 16);
                bool riv_r  = ((y == 3 || y == 13 || y == 19 || y == 29) && ((x & 3) == 2));
                bool riv_sh = ((y == 4 || y == 14 || y == 20 || y == 30) && ((x & 3) == 3));
                int rv_s = (int)(tex_hash(x >> 3, y >> 3, 401) & 13) - 6;
                if (band_r)      s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(58, 48, 42);
                else if (seam_v) s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(68, 60, 56);
                else if (riv_r)  s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(228, 184, 92);
                else if (riv_sh) s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(92, 76, 62);
                else if (y < 16) s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(146 + rv_s + (hi_r ? 18 : 0), 136 + rv_s + (hi_r ? 18 : 0), 128 + rv_s + (hi_r ? 14 : 0));
                else             s_tex_bufs[TEX_ROCKET_HULL][i] = sp_rgb565(168 + rv_s + (hi_r ? 18 : 0), 120 + rv_s + (hi_r ? 14 : 0), 82 + rv_s + (hi_r ? 10 : 0));
            }

            /* Carved Egyptian Obelisk Sandstone w/ Subtle Hieroglyph Rows */
            {
                bool border_o = (x < 3 || x >= 29);
                bool row_sep  = ((y & 7) == 0);
                bool glyph    = (!border_o && !row_sep && (y & 7) >= 2 && (y & 7) <= 5 &&
                                 ((tex_hash(x >> 1, y >> 1, 419) & 3) == 0));
                int ov = (int)(tex_hash(x >> 2, y >> 2, 421) & 11) - 5;
                if (glyph)         s_tex_bufs[TEX_OBELISK_GLYPH][i] = sp_rgb565(166 + ov, 132 + ov / 2, 82 + ov / 2);
                else if (row_sep)  s_tex_bufs[TEX_OBELISK_GLYPH][i] = sp_rgb565(184 + ov, 150 + ov / 2, 96 + ov / 2);
                else if (border_o) s_tex_bufs[TEX_OBELISK_GLYPH][i] = sp_rgb565(204 + ov, 172 + ov / 2, 114 + ov / 2);
                else               s_tex_bufs[TEX_OBELISK_GLYPH][i] = sp_rgb565(228 + ov, 196 + ov / 2, 136 + ov / 2);
            }

            /* Framed Timber & Parchment Quest Notice Board (Guild Kiosks!) */
            {
                bool frame = (x < 3 || x >= 29 || y < 3 || y >= 29);
                bool note1 = (x >= 5 && x <= 14 && y >= 5 && y <= 15);
                bool note2 = (x >= 17 && x <= 26 && y >= 6 && y <= 18);
                bool note3 = (x >= 7 && x <= 18 && y >= 18 && y <= 26);
                bool pin   = ((x == 9 && y == 6) || (x == 21 && y == 7) || (x == 12 && y == 19));
                bool ink   = (note1 || note2 || note3) && ((y & 3) == 1) && ((x & 1) == 0) && x > 6 && x < 25;
                if (frame)      s_tex_bufs[TEX_NOTICE_BOARD][i] = sp_rgb565(112 + grain / 2, 74 + grain / 2, 42);
                else if (pin)   s_tex_bufs[TEX_NOTICE_BOARD][i] = sp_rgb565(208, 56, 48);
                else if (ink)   s_tex_bufs[TEX_NOTICE_BOARD][i] = sp_rgb565(114, 92, 68);
                else if (note1 || note2 || note3)
                                s_tex_bufs[TEX_NOTICE_BOARD][i] = sp_rgb565(238 + n1 / 4, 224 + n1 / 4, 186 + n1 / 4);
                else            s_tex_bufs[TEX_NOTICE_BOARD][i] = sp_rgb565(152 + n1 / 2, 114 + n1 / 2, 72 + n1 / 3);
            }
        }
    }
    /* Build Crisp 64x64 Hero Focal Atlases (Clock Face & Quest Notice Board — fixes 2x2 UV wrap & adds bevel/AO!) */
    for (int y = 0; y < TEX_HI_SZ; y++) {
        for (int x = 0; x < TEX_HI_SZ; x++) {
            int i = y * TEX_HI_SZ + x;
            int n1 = (int)(tex_hash(x >> 1, y >> 1, 29) & 11) - 5;
            /* 1. 64x64 Victorian Recessed Brass Clock Face (single crisp dial, 12 ticks, ornate hands, bolted bezel!) */
            {
                int cx = x - 32, cy = y - 32;
                int d2 = cx * cx + cy * cy;
                bool corner_bolt = ((abs(cx) == 26 && abs(cy) == 26) || (abs(cx) == 27 && abs(cy) == 26));
                bool rim_flange = (d2 > 840 && d2 <= 960);
                bool rim_brass  = (d2 > 670 && d2 <= 840);
                bool rim_ao     = (d2 > 580 && d2 <= 670);
                bool inner_ring = (d2 >= 320 && d2 <= 355);
                bool tick_card  = (d2 >= 420 && d2 <= 550) && (abs(cx) <= 1 || abs(cy) <= 1);
                bool tick_diag  = (d2 >= 450 && d2 <= 540) &&
                                  (abs(abs(cx) - abs(cy)) <= 1 || abs(abs(cx) * 2 - abs(cy)) <= 1 || abs(abs(cy) * 2 - abs(cx)) <= 1);
                bool hand_min   = (cx >= -1 && cx <= 1 && cy <= 2 && cy >= -21);
                bool hand_hr    = (cy >= -1 && cy <= 2 && cx >= -2 && cx <= 14);
                bool hub        = (d2 <= 12);
                int bevel_l     = (cx + cy < 0) ? 20 : -18; /* Top-left sunlit bevel, bottom-right shadow! */
                if (d2 > 960) {
                    bool border = (x < 2 || x >= 62 || y < 2 || y >= 62);
                    s_tex_clock64[i] = corner_bolt ? sp_rgb565(224, 182, 86) :
                                       (border ? sp_rgb565(72, 54, 34) : sp_rgb565(126 + n1, 92 + n1 / 2, 48 + n1 / 3));
                } else if (rim_flange) {
                    s_tex_clock64[i] = sp_rgb565(74, 56, 36);
                } else if (rim_brass) {
                    s_tex_clock64[i] = sp_rgb565(204 + bevel_l, 158 + bevel_l, 64 + bevel_l / 2);
                } else if (rim_ao) {
                    int ao = (cy < 0) ? -22 : 10; /* Recessed lip shadow at top of dial! */
                    s_tex_clock64[i] = sp_rgb565(96 + ao, 74 + ao, 46 + ao / 2);
                } else if (hub) {
                    s_tex_clock64[i] = sp_rgb565(218, 170, 68);
                } else if (hand_min || hand_hr || tick_card) {
                    s_tex_clock64[i] = sp_rgb565(34, 26, 22);
                } else if (tick_diag) {
                    s_tex_clock64[i] = sp_rgb565(62, 48, 36);
                } else if (inner_ring) {
                    s_tex_clock64[i] = sp_rgb565(188, 154, 96);
                } else {
                    int vig = d2 / 36;
                    s_tex_clock64[i] = sp_rgb565(248 - vig / 2 + n1 / 3, 240 - vig / 2 + n1 / 3, 214 - vig + n1 / 3);
                }
            }
            /* 2. 64x64 Framed Oak & Parchment Guild Notice Board */
            {
                bool frame = (x < 5 || x >= 59 || y < 5 || y >= 59);
                bool frame_hi = (x == 5 || y == 5) && !frame;
                bool bracket = (x < 9 || x >= 55) && (y < 9 || y >= 55) && frame;
                bool note1 = (x >= 9 && x <= 28 && y >= 9 && y <= 31);
                bool note2 = (x >= 33 && x <= 53 && y >= 11 && y <= 36);
                bool note3 = (x >= 13 && x <= 36 && y >= 35 && y <= 54);
                bool note4 = (x >= 40 && x <= 54 && y >= 40 && y <= 54);
                bool pin = ((abs(x - 18) <= 1 && abs(y - 11) <= 1) ||
                            (abs(x - 43) <= 1 && abs(y - 13) <= 1) ||
                            (abs(x - 24) <= 1 && abs(y - 37) <= 1) ||
                            (abs(x - 47) <= 1 && abs(y - 42) <= 1));
                bool ink = (note1 || note2 || note3 || note4) && ((y & 3) == 1) && ((x & 1) == 0) &&
                           (x > 11 && x < 51 && y > 13 && y < 52);
                if (bracket)      s_tex_notice64[i] = sp_rgb565(212, 166, 68);
                else if (frame)   s_tex_notice64[i] = sp_rgb565(98 + n1, 64 + n1 / 2, 36);
                else if (frame_hi)s_tex_notice64[i] = sp_rgb565(64, 42, 24);
                else if (pin)     s_tex_notice64[i] = sp_rgb565(214, 48, 44);
                else if (ink)     s_tex_notice64[i] = sp_rgb565(104, 82, 58);
                else if (note1 || note2 || note3 || note4)
                                  s_tex_notice64[i] = sp_rgb565(240 + n1 / 3, 226 + n1 / 3, 188 + n1 / 3);
                else              s_tex_notice64[i] = sp_rgb565(142 + n1, 106 + n1 / 2, 68 + n1 / 3);
            }
            /* 3. 64x64 Steampunk Double Riveted Brass Vault Door (twin leaves, dense 4px rivets, forged handles!) */
            {
                bool outer = (x < 4 || x >= 60 || y < 4);
                bool jamb  = (x == 4 || x == 59 || y == 4 || y == 63);
                bool mid   = (x == 31 || x == 32);
                bool h_bar = (y == 33 || y == 34) && !outer;
                bool leaf_r = (!outer && !jamb && !mid) &&
                              (((x == 7 || x == 28 || x == 35 || x == 56) && ((y & 3) == 2) && y > 6 && y < 61) ||
                               ((y == 7 || y == 31 || y == 37 || y == 60) && ((x & 3) == 2) && x > 6 && x < 57));
                bool handle = ((x >= 26 && x <= 28) || (x >= 35 && x <= 37)) && (y >= 38 && y <= 46);
                bool recess = (!outer && !jamb && !mid && !h_bar) &&
                              (((x >= 10 && x <= 25) || (x >= 38 && x <= 53)) &&
                               ((y >= 10 && y <= 28) || (y >= 40 && y <= 57)));
                bool rec_hi = recess && (x == 10 || x == 38 || y == 10 || y == 40);
                bool rec_lo = recess && (x == 25 || x == 53 || y == 28 || y == 57);
                int ao_bot  = (y > 56) ? -(y - 56) * 5 : 0;
                if (outer)       s_tex_sp_door64[i] = sp_rgb565(82 + n1 / 2, 58 + n1 / 2, 34);
                else if (jamb || mid) s_tex_sp_door64[i] = sp_rgb565(46, 32, 18);
                else if (handle) s_tex_sp_door64[i] = sp_rgb565(242, 200, 96);
                else if (leaf_r) s_tex_sp_door64[i] = sp_rgb565(244, 206, 108);
                else if (h_bar)  s_tex_sp_door64[i] = sp_rgb565(126, 90, 42);
                else if (rec_hi) s_tex_sp_door64[i] = sp_rgb565(106, 74, 34);
                else if (rec_lo) s_tex_sp_door64[i] = sp_rgb565(198, 150, 74);
                else if (recess) s_tex_sp_door64[i] = sp_rgb565(146 + n1 / 2 + ao_bot, 106 + n1 / 2 + ao_bot / 2, 48 + ao_bot / 3);
                else             s_tex_sp_door64[i] = sp_rgb565(172 + n1 / 2 + ao_bot, 126 + n1 / 2 + ao_bot / 2, 58 + ao_bot / 3);
            }
            /* 4. 64x64 Brick-Backed Interlocking Brass Gears, Exterior Copper Pipe & Pressure Gauge Wall Relief! */
            {
                int by_r = (y >> 1) & 7;
                int bx_c = ((x >> 1) + (((y >> 1) & 8) ? 8 : 0)) & 15;
                bool mort = (by_r == 0 || bx_c == 0);
                int bv = (int)(tex_hash(((x >> 1) + (((y >> 1) & 8) ? 8 : 0)) >> 4, (y >> 1) >> 3, 233) & 21) - 10;
                uint16_t col_bg = mort ? sp_rgb565(56, 34, 26) : sp_rgb565(146 + bv, 72 + bv / 2, 50 + bv / 2);

                const int gx[3] = { 26, 46, 40 };
                const int gy[3] = { 38, 45, 23 };
                const int gr[3] = { 13,  9,  7 };
                bool in_gear = false, gear_hi = false, gear_edge = false, gear_sh = false;
                for (int gi = 0; gi < 3; gi++) {
                    int dx = x - gx[gi], dy = y - gy[gi];
                    int d2 = dx * dx + dy * dy;
                    int r_in = gr[gi] - 2;
                    int r_out = gr[gi] + 2;
                    int adx = abs(dx), ady = abs(dy);
                    bool tooth = (adx <= 2 || ady <= 2 || abs(adx - ady) <= 2);
                    bool rim = (d2 <= r_in * r_in) || (tooth && d2 <= r_out * r_out);
                    bool hole = (d2 < (r_in - 3) * (r_in - 3)) && (d2 > 9) && !tooth;
                    if (rim && !hole) {
                        in_gear = true;
                        if (d2 >= (r_in - 1) * (r_in - 1) && !tooth) gear_edge = true;
                        else if (dx + dy < 0) gear_hi = true;
                    }
                    int sdx = x - (gx[gi] + 2), sdy = y - (gy[gi] + 2);
                    if (sdx * sdx + sdy * sdy <= r_in * r_in) gear_sh = true;
                }
                bool pipe_v = (x >= 8 && x <= 13 && y >= 12 && y <= 58);
                bool pipe_h = (y >= 12 && y <= 17 && x >= 8 && x <= 54);
                bool pipe_flange = (pipe_v && (y == 24 || y == 42 || y == 54)) || (pipe_h && (x == 22 || x == 42));
                bool pipe_sh = (!pipe_v && !pipe_h) &&
                               ((x == 14 && y >= 14 && y <= 59) || (y == 18 && x >= 10 && x <= 55));
                int pdx = x - 51, pdy = y - 14, pd2 = pdx * pdx + pdy * pdy;
                bool g_rim = (pd2 > 22 && pd2 <= 38);
                bool g_face = (pd2 <= 22);
                bool g_needle = g_face && (pdx >= 0 && pdx <= 4 && pdy == -pdx / 2);

                if (g_needle)        s_tex_sp_gears64[i] = sp_rgb565(204, 42, 36);
                else if (g_face)     s_tex_sp_gears64[i] = sp_rgb565(244, 236, 212);
                else if (g_rim)      s_tex_sp_gears64[i] = sp_rgb565(208, 162, 66);
                else if (pipe_flange)s_tex_sp_gears64[i] = sp_rgb565(234, 192, 92);
                else if (pipe_v || pipe_h) {
                    int hl = (pipe_v ? (x == 9 || x == 10) : (y == 13 || y == 14)) ? 28 : ((pipe_v ? (x == 13) : (y == 17)) ? -34 : 0);
                    s_tex_sp_gears64[i] = sp_rgb565(172 + hl, 124 + hl, 58 + hl / 2);
                } else if (in_gear) {
                    if (gear_edge)    s_tex_sp_gears64[i] = sp_rgb565(74, 52, 24);
                    else if (gear_hi) s_tex_sp_gears64[i] = sp_rgb565(228, 184, 86);
                    else              s_tex_sp_gears64[i] = sp_rgb565(178, 134, 58);
                } else if (gear_sh || pipe_sh) {
                    s_tex_sp_gears64[i] = sp_rgb565(74, 40, 30);
                } else {
                    s_tex_sp_gears64[i] = col_bg;
                }
            }
        }
    }
    sp_meshes_update_window_glow(NULL, 0.0f);
    sp_meshes_apply_theme(e, 0);
}

/* Dynamically warm up 64x64 arched leaded windows & Onsen shoji paper panes at dusk/night! */
void sp_meshes_update_window_glow(e3d_t *e, float night_amt) {
    static int s_last_lvl = -1;
    if (night_amt < 0.0f) night_amt = 0.0f;
    if (night_amt > 1.0f) night_amt = 1.0f;
    int lvl = (int)(night_amt * 7.0f + 0.5f);
    if (lvl == s_last_lvl && e != NULL) return;
    s_last_lvl = lvl;
    float t = (float)lvl / 7.0f;

    /* Day = cool sunlit leaded glass w/ specular reflection; Dusk/Night = cozy glowing amber-gold panes! */
    int gr = (int)(124.0f + (255.0f - 124.0f) * t);
    int gg = (int)(158.0f + (206.0f - 158.0f) * t);
    int gb = (int)(184.0f + ( 88.0f - 184.0f) * t);
    int sr = (int)(238.0f + (255.0f - 238.0f) * t);
    int sg = (int)(228.0f + (214.0f - 228.0f) * t);
    int sb = (int)(202.0f + (122.0f - 202.0f) * t);

    for (int y = 0; y < TEX_HI_SZ; y++) {
        for (int x = 0; x < TEX_HI_SZ; x++) {
            int i = y * TEX_HI_SZ + x;
            int dx = x - 32, dy = y - 22;
            int d2 = dx * dx + dy * dy;
            bool in_arch  = (y >= 22 && x >= 10 && x <= 53 && y <= 55) || (y < 22 && d2 <= 22 * 22);
            bool ao_lip   = in_arch && ((y < 22 && d2 >= 18 * 18) || (y >= 22 && (x <= 12 || x >= 51 || y >= 53)));
            bool rim_arch = (!in_arch) && ((y >= 20 && x >= 6 && x <= 57 && y <= 59) || (y < 22 && d2 <= 26 * 26));
            bool sill     = (y >= 56 && y <= 61 && x >= 4 && x <= 59);
            bool mullion  = in_arch && (abs(x - 32) <= 1 || abs(y - 26) <= 1 || abs(y - 41) <= 1 ||
                                        (y < 22 && (abs(dx - dy) <= 1 || abs(dx + dy) <= 1)));
            if (sill) {
                int sh = (y == 56) ? 24 : ((y >= 60) ? -28 : 0);
                s_tex_window64[i] = sp_rgb565(142 + sh, 118 + sh, 84 + sh / 2);
            } else if (mullion) {
                s_tex_window64[i] = sp_rgb565(56, 42, 32);
            } else if (in_arch) {
                int vig = ((y - 34) * (y - 34)) / 42 + (ao_lip ? 34 : 0);
                bool glint = (t < 0.45f) && ((x + y) >= 48 && (x + y) <= 53) && !ao_lip;
                int gl = glint ? 34 : 0;
                int cr = gr - vig + gl, cg = gg - vig + gl, cb = gb - vig / 2 + gl;
                if (cr < 34) cr = 34; else if (cr > 255) cr = 255;
                if (cg < 32) cg = 32; else if (cg > 255) cg = 255;
                if (cb < 28) cb = 28; else if (cb > 255) cb = 255;
                s_tex_window64[i] = sp_rgb565(cr, cg, cb);
            } else if (rim_arch) {
                int bevel = (x < 32 || y < 22) ? 16 : -14;
                s_tex_window64[i] = sp_rgb565(154 + bevel, 122 + bevel, 74 + bevel / 2);
            } else {
                s_tex_window64[i] = sp_rgb565(88, 62, 46);
            }
        }
    }
    for (int y = 0; y < TEX_SZ; y++) {
        for (int x = 0; x < TEX_SZ; x++) {
            int i = y * TEX_SZ + x;
            /* Also warm Onsen Shoji paper panes at dusk/night! */
            bool beam = (x < 3 || x >= 29 || y < 3 || y >= 29 || x == 15 || x == 16);
            bool slat = (!beam) && ((x & 7) == 0 || (y & 7) == 0);
            if (!beam && !slat) {
                int n1 = (int)(tex_hash(x >> 1, y >> 1, 29) & 11) - 5;
                s_tex_bufs[TEX_ONSEN_TIMBER][i] = sp_rgb565(sr + n1 / 2, sg + n1 / 2, sb + n1 / 2);
            }
        }
    }
    if (e) {
        e3d_set_texture(e, TEX_WINDOW_WARM, s_tex_window64, TEX_HI_SZ);
        e3d_set_texture(e, TEX_ONSEN_TIMBER, s_tex_bufs[TEX_ONSEN_TIMBER], TEX_SZ);
    }
}

/* ── Dynamic Textured & Flat Box/Prism Mesh Builder ─────────────────────── */
typedef struct {
    float (*v)[3];
    e3d_tri *t;
    uint8_t (*uv)[6];
    bool has_tex;
    int nv, nt;
    int cap_v, cap_t;
} mb_t;

#include "unified_chars_3d.h"
#include "species_chars_3d.h"

static void mb_init(mb_t *b, int max_v, int max_t) {
    b->v = (float (*)[3])malloc((size_t)max_v * sizeof(float[3]));
    b->t = (e3d_tri *)calloc((size_t)max_t, sizeof(e3d_tri));
    b->uv = (uint8_t (*)[6])calloc((size_t)max_t, sizeof(uint8_t[6]));
    b->has_tex = false;
    b->nv = 0; b->nt = 0;
    b->cap_v = max_v; b->cap_t = max_t;
}

static int mb_v(mb_t *b, float x, float y, float z) {
    if (b->nv >= b->cap_v) return b->cap_v - 1;
    int idx = b->nv++;
    b->v[idx][0] = x; b->v[idx][1] = y; b->v[idx][2] = z;
    return idx;
}

static void mb_tri_t(mb_t *b, int a, int c, int d, int r, int g, int bl, uint8_t tex,
                     uint8_t u0, uint8_t v0, uint8_t u1, uint8_t v1, uint8_t u2, uint8_t v2) {
    if (b->nt >= b->cap_t) return;
    int idx = b->nt++;
    e3d_tri *tr = &b->t[idx];
    tr->v[0] = (uint16_t)a; tr->v[1] = (uint16_t)c; tr->v[2] = (uint16_t)d;
    tr->r = (uint8_t)r; tr->g = (uint8_t)g; tr->b = (uint8_t)bl;
    tr->tex = tex;
    if (tex > 0) {
        b->has_tex = true;
        b->uv[idx][0] = u0; b->uv[idx][1] = v0;
        b->uv[idx][2] = u1; b->uv[idx][3] = v1;
        b->uv[idx][4] = u2; b->uv[idx][5] = v2;
    }
}

static void mb_quad_t(mb_t *b, int a, int c, int d, int e, int r, int g, int bl, uint8_t tex, uint8_t umax, uint8_t vmax) {
    mb_tri_t(b, a, c, d, r, g, bl, tex, 0, vmax, umax, vmax, umax, 0);
    mb_tri_t(b, a, d, e, r, g, bl, tex, 0, vmax, umax, 0, 0, 0);
}

/* Textured box (optional skip_bottom saves 2 tris per grounded box!) */
static void mb_box_t(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1,
                     int r, int g, int bl, uint8_t tex, uint8_t urep, uint8_t vrep, bool skip_bottom) {
    int v0 = mb_v(b, x0, y0, z0), v1 = mb_v(b, x1, y0, z0);
    int v2 = mb_v(b, x1, y1, z0), v3 = mb_v(b, x0, y1, z0);
    int v4 = mb_v(b, x0, y0, z1), v5 = mb_v(b, x1, y0, z1);
    int v6 = mb_v(b, x1, y1, z1), v7 = mb_v(b, x0, y1, z1);
    mb_quad_t(b, v0, v1, v2, v3, r, g, bl, tex, urep, vrep);
    mb_quad_t(b, v5, v4, v7, v6, r, g, bl, tex, urep, vrep);
    mb_quad_t(b, v4, v0, v3, v7, r, g, bl, tex, urep, vrep);
    mb_quad_t(b, v1, v5, v6, v2, r, g, bl, tex, urep, vrep);
    mb_quad_t(b, v3, v2, v6, v7, r, g, bl, tex, urep, urep);
    if (!skip_bottom) mb_quad_t(b, v4, v5, v1, v0, r, g, bl, tex, urep, urep);
}

/* Axis-aligned flat-colored box */
static void mb_box(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1, int r, int g, int bl) {
    mb_box_t(b, x0, y0, z0, x1, y1, z1, r, g, bl, 0, 64, 64, false);
}
static void mb_box_tex(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1,
                       int r, int g, int bl, uint8_t tex, uint8_t uv) {
    mb_box_t(b, x0, y0, z0, x1, y1, z1, r, g, bl, tex, uv, uv, true);
}

/* Textured pitched roof */
static void mb_roof_t(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1, int r, int g, int bl, uint8_t tex) {
    float zm = (z0 + z1) * 0.5f;
    int a = mb_v(b, x0, y0, z0), c = mb_v(b, x1, y0, z0);
    int d = mb_v(b, x1, y0, z1), e = mb_v(b, x0, y0, z1);
    int p0 = mb_v(b, x0, y1, zm), p1 = mb_v(b, x1, y1, zm);
    mb_quad_t(b, a, c, p1, p0, r, g, bl, tex, 128, 64);
    mb_quad_t(b, d, e, p0, p1, r, g, bl, tex, 128, 64);
    mb_tri_t(b, e, a, p0, (r * 8) / 10, (g * 8) / 10, (bl * 8) / 10, tex, 0, 64, 64, 64, 32, 0);
    mb_tri_t(b, c, d, p1, (r * 8) / 10, (g * 8) / 10, (bl * 8) / 10, tex, 0, 64, 64, 64, 32, 0);
}

/* N-sided tapered polygonal prism (6=hexagonal lamp/trunk/column, 8=octagonal fire ring!) */
static void mb_prism_t(mb_t *b, float cx, float y0, float cz, float r_bot, float r_top, float y1,
                       int sides, int r, int g, int bl, uint8_t tex, uint8_t urep, uint8_t vrep,
                       bool skip_bot, bool skip_top) {
    if (sides < 3) sides = 3;
    if (sides > 12) sides = 12;
    int vb[12], vt[12];
    for (int i = 0; i < sides; i++) {
        float ang = (float)i * (6.2831853f / (float)sides) + (3.1415926f / (float)sides);
        float ca = cosf(ang), sa = sinf(ang);
        vb[i] = mb_v(b, cx + ca * r_bot, y0, cz + sa * r_bot);
        vt[i] = mb_v(b, cx + ca * r_top, y1, cz + sa * r_top);
    }
    for (int i = 0; i < sides; i++) {
        int j = (i + 1) % sides;
        mb_quad_t(b, vb[i], vb[j], vt[j], vt[i], r, g, bl, tex, urep, vrep);
    }
    if (!skip_top) {
        int ct = mb_v(b, cx, y1, cz);
        for (int i = 0; i < sides; i++) {
            int j = (i + 1) % sides;
            mb_tri_t(b, vt[i], vt[j], ct, r, g, bl, tex, 0, 0, 64, 0, 32, 32);
        }
    }
    if (!skip_bot) {
        int cb = mb_v(b, cx, y0, cz);
        for (int i = 0; i < sides; i++) {
            int j = (i + 1) % sides;
            mb_tri_t(b, vb[j], vb[i], cb, r, g, bl, tex, 0, 0, 64, 0, 32, 32);
        }
    }
}

/* N-sided polygonal cone (6-sided pine needles, lantern pagoda roofs, faceted campfire flames!) */
static void mb_cone_t(mb_t *b, float cx, float y0, float cz, float rad, float y1,
                      int sides, int r, int g, int bl, uint8_t tex) {
    if (sides < 3) sides = 3;
    if (sides > 12) sides = 12;
    int vb[12];
    for (int i = 0; i < sides; i++) {
        float ang = (float)i * (6.2831853f / (float)sides) + (3.1415926f / (float)sides);
        vb[i] = mb_v(b, cx + cosf(ang) * rad, y0, cz + sinf(ang) * rad);
    }
    int top = mb_v(b, cx, y1, cz);
    for (int i = 0; i < sides; i++) {
        int j = (i + 1) % sides;
        mb_tri_t(b, vb[i], vb[j], top, r, g, bl, tex, 0, 64, 64, 64, 32, 0);
    }
}

/* Corner-chamfered 8-sided box (adds 45-deg edge facets to soften blocky silhouettes!) */
static void mb_chamfer_box_t(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1,
                             float bev, int r, int g, int bl, uint8_t tex, uint8_t urep, uint8_t vrep, bool skip_bot) {
    float dx = (x1 - x0) * 0.45f, dz = (z1 - z0) * 0.45f;
    if (bev > dx) bev = dx;
    if (bev > dz) bev = dz;
    float px[8] = { x0 + bev, x1 - bev, x1,       x1,       x1 - bev, x0 + bev, x0,       x0       };
    float pz[8] = { z0,       z0,       z0 + bev, z1 - bev, z1,       z1,       z1 - bev, z0 + bev };
    int vb[8], vt[8];
    for (int i = 0; i < 8; i++) {
        vb[i] = mb_v(b, px[i], y0, pz[i]);
        vt[i] = mb_v(b, px[i], y1, pz[i]);
    }
    for (int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        mb_quad_t(b, vb[i], vb[j], vt[j], vt[i], r, g, bl, tex, (i & 1) ? (uint8_t)(urep / 2) : urep, vrep);
    }
    int ct = mb_v(b, (x0 + x1) * 0.5f, y1, (z0 + z1) * 0.5f);
    for (int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        mb_tri_t(b, vt[i], vt[j], ct, r, g, bl, tex, 0, 0, 64, 0, 32, 32);
    }
    if (!skip_bot) {
        int cb = mb_v(b, (x0 + x1) * 0.5f, y0, (z0 + z1) * 0.5f);
        for (int i = 0; i < 8; i++) {
            int j = (i + 1) % 8;
            mb_tri_t(b, vb[j], vb[i], cb, r, g, bl, tex, 0, 0, 64, 0, 32, 32);
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 * PROCEDURAL PARAMETRIC TREE & FOLIAGE GENERATORS (ZERO FLASH/SD ASSETS!)
 *   1. Weber & Penn (1995) — Parametric Stem Levels, Split Angles & Taper
 *   2. Prusinkiewicz & Lindenmayer (1990) — 2-3 Iteration 3D L-Systems
 *   3. Runions, Lane & Prusinkiewicz (2007) — Space Colonization Canopies
 * ══════════════════════════════════════════════════════════════════════════ */
static uint32_t pt_xorshift(uint32_t *st) {
    uint32_t x = *st;
    if (x == 0u) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *st = x;
    return x;
}
static float pt_rand01(uint32_t *st) {
    return (float)(pt_xorshift(st) & 0xFFFFu) * (1.0f / 65535.0f);
}
static float pt_rand_sym(uint32_t *st) {
    return pt_rand01(st) * 2.0f - 1.0f;
}
static int pt_clamp_u8(int v) {
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

/* Oriented tapered N-sided stem/branch segment from (x0,y0,z0) -> (x1,y1,z1) */
static void mb_tube_seg(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1,
                        float r0, float r1, int sides, int r, int g, int bl, uint8_t tex, bool cap_top) {
    float ux = x1 - x0, uy = y1 - y0, uz = z1 - z0;
    float len = sqrtf(ux * ux + uy * uy + uz * uz);
    if (len < 0.02f) return;
    ux /= len; uy /= len; uz /= len;
    /* Build orthonormal frame (right, up, fwd) with fwd = right x up (matches mb_prism_t winding!) */
    float rx, ry, rz;
    if (fabsf(uy) < 0.92f) {
        /* up x (0,1,0) = (-uz, 0, ux) */
        rx = -uz; ry = 0.0f; rz = ux;
    } else {
        /* up x (1,0,0) = (0, uz, -uy) */
        rx = 0.0f; ry = uz; rz = -uy;
    }
    float rl = sqrtf(rx * rx + ry * ry + rz * rz);
    if (rl < 1e-5f) { rx = 1.0f; ry = 0.0f; rz = 0.0f; }
    else { rx /= rl; ry /= rl; rz /= rl; }
    float fx = ry * uz - rz * uy;
    float fy = rz * ux - rx * uz;
    float fz = rx * uy - ry * ux;

    if (sides < 3) sides = 3;
    if (sides > 8) sides = 8;
    int vb[8], vt[8];
    for (int i = 0; i < sides; i++) {
        float ang = (float)i * (6.2831853f / (float)sides);
        float ca = cosf(ang), sa = sinf(ang);
        float ox = ca * rx + sa * fx;
        float oy = ca * ry + sa * fy;
        float oz = ca * rz + sa * fz;
        vb[i] = mb_v(b, x0 + ox * r0, y0 + oy * r0, z0 + oz * r0);
        vt[i] = mb_v(b, x1 + ox * r1, y1 + oy * r1, z1 + oz * r1);
    }
    for (int i = 0; i < sides; i++) {
        int j = (i + 1) % sides;
        mb_quad_t(b, vb[i], vb[j], vt[j], vt[i], r, g, bl, tex, 32, 64);
    }
    if (cap_top && r1 > 0.01f) {
        int ct = mb_v(b, x1, y1, z1);
        for (int i = 0; i < sides; i++) {
            int j = (i + 1) % sides;
            mb_tri_t(b, vt[i], vt[j], ct, r, g, bl, tex, 0, 0, 32, 0, 16, 16);
        }
    }
}

/* Faceted organic low-poly foliage puff (8-10 tris, sunlit crown top & shaded underside!) */
static void mb_foliage_puff(mb_t *b, float cx, float cy, float cz, float rx, float ry, float rz,
                            float yaw, int sides, int r, int g, int bl, uint8_t tex, uint32_t *rng) {
    if (sides < 4) sides = 4;
    if (sides > 6) sides = 6;
    int eq[6];
    for (int i = 0; i < sides; i++) {
        float ang = yaw + (float)i * (6.2831853f / (float)sides);
        float rad_j = rng ? (0.86f + 0.28f * pt_rand01(rng)) : 1.0f;
        float y_j   = rng ? (pt_rand_sym(rng) * ry * 0.14f) : 0.0f;
        eq[i] = mb_v(b, cx + cosf(ang) * rx * rad_j, cy + y_j, cz + sinf(ang) * rz * rad_j);
    }
    int top = mb_v(b, cx, cy + ry * 1.12f, cz);
    int bot = mb_v(b, cx, cy - ry * 0.68f, cz);
    int r_hi = pt_clamp_u8(r + 14), g_hi = pt_clamp_u8(g + 16), b_hi = pt_clamp_u8(bl + 10);
    int r_lo = pt_clamp_u8(r - 16), g_lo = pt_clamp_u8(g - 18), b_lo = pt_clamp_u8(bl - 12);
    for (int i = 0; i < sides; i++) {
        int j = (i + 1) % sides;
        mb_tri_t(b, eq[i], eq[j], top, r_hi, g_hi, b_hi, tex, 0, 64, 64, 64, 32, 0);
        mb_tri_t(b, eq[j], eq[i], bot, r_lo, g_lo, b_lo, tex, 0, 64, 64, 64, 32, 0);
    }
}

/* Arched low-poly palm frond ribbon blade (2-stage curve + natural droop, 8 tris!) */
static void mb_palm_frond(mb_t *b, float x0, float y0, float z0, float az, float len, float arch_y,
                          float droop_y, float wid, int r, int g, int bl, uint8_t tex) {
    float dx = cosf(az), dz = sinf(az);
    float px = -dz * wid, pz = dx * wid;
    float mx = x0 + dx * (len * 0.52f), my = y0 + arch_y, mz = z0 + dz * (len * 0.52f);
    float tx = x0 + dx * len,           ty = y0 + droop_y, tz = z0 + dz * len;
    int v_base = mb_v(b, x0, y0, z0);
    int v_ml   = mb_v(b, mx - px, my - 0.10f, mz - pz);
    int v_mr   = mb_v(b, mx + px, my - 0.10f, mz + pz);
    int v_mc   = mb_v(b, mx, my + 0.16f, mz);
    int v_tip  = mb_v(b, tx, ty, tz);
    /* Top ridges + underside so frond reads solid from below AND above! */
    mb_tri_t(b, v_base, v_ml, v_mc, r, g, bl, tex, 0, 64, 32, 32, 64, 32);
    mb_tri_t(b, v_base, v_mc, v_mr, pt_clamp_u8(r + 12), pt_clamp_u8(g + 14), pt_clamp_u8(bl + 8), tex, 0, 64, 64, 32, 32, 32);
    mb_tri_t(b, v_ml, v_tip, v_mc, pt_clamp_u8(r - 8), pt_clamp_u8(g - 8), pt_clamp_u8(bl - 6), tex, 32, 32, 64, 0, 64, 32);
    mb_tri_t(b, v_mc, v_tip, v_mr, r, g, bl, tex, 64, 32, 64, 0, 32, 32);
    mb_tri_t(b, v_base, v_mc, v_ml, pt_clamp_u8(r - 18), pt_clamp_u8(g - 18), pt_clamp_u8(bl - 12), tex, 0, 64, 64, 32, 32, 32);
    mb_tri_t(b, v_base, v_mr, v_mc, pt_clamp_u8(r - 18), pt_clamp_u8(g - 18), pt_clamp_u8(bl - 12), tex, 0, 64, 32, 32, 64, 32);
    mb_tri_t(b, v_ml, v_mc, v_tip, pt_clamp_u8(r - 22), pt_clamp_u8(g - 22), pt_clamp_u8(bl - 14), tex, 32, 32, 64, 32, 64, 0);
    mb_tri_t(b, v_mc, v_mr, v_tip, pt_clamp_u8(r - 22), pt_clamp_u8(g - 22), pt_clamp_u8(bl - 14), tex, 64, 32, 32, 32, 64, 0);
}

/* ── 1. WEBER & PENN (1995) PARAMETRIC TREE STRUCT & BUILDER ────────────── */
static e3d_mesh *mb_finish(mb_t *b, float crease);
typedef struct {
    float   trunk_h;        /* Total trunk height (m) */
    float   base_r;         /* Trunk base radius (m) */
    float   taper;          /* Top/base radius ratio */
    float   curve_deg;      /* Total organic trunk curve bend (deg) */
    float   flare;          /* Root base flare multiplier */
    uint8_t trunk_segs;     /* Vertical curved segments (3..4) */
    uint8_t n_branches;     /* Primary limbs / conifer whorls / palm fronds */
    uint8_t sub_forks;      /* Secondary branch forks per primary limb (0..2) */
    uint8_t style;          /* 0=Deciduous Oak/Sakura, 1=Conifer Pine, 2=Coastal Palm */
    float   split_min;      /* Fractional trunk height where lowest branches start */
    float   down_angle;     /* Branch pitch angle from vertical (deg) */
    float   rotate_deg;     /* Phyllotaxis azimuth step (golden angle = 137.5 deg) */
    float   branch_len;     /* Primary limb length ratio relative to trunk_h */
    float   puff_r;         /* Canopy foliage puff radius */
    float   puff_flat;      /* Vertical puff squash ratio */
    uint8_t bark_r, bark_g, bark_b;
    uint8_t leaf_r, leaf_g, leaf_b;
    uint8_t leaf_tex;
} wp_species_t;

static e3d_mesh *build_weber_penn_tree(const wp_species_t *sp, uint32_t seed, bool far_lod) {
    uint32_t rng = seed ^ 0x51F15EEDu;
    mb_t b;
    mb_init(&b, far_lod ? 64 : 260, far_lod ? 96 : 360);

    float bend_az = pt_rand01(&rng) * 6.2831853f;
    float curve_rad = (sp->curve_deg * (0.65f + 0.70f * pt_rand01(&rng))) * (3.1415926f / 180.0f);
    float h_scale = 0.90f + 0.22f * pt_rand01(&rng);
    float total_h = sp->trunk_h * h_scale;
    int segs = far_lod ? 2 : (int)sp->trunk_segs;
    int t_sides = far_lod ? 3 : 5;

    float sx[6], sy[6], sz[6], sr[6];
    sx[0] = 0.0f; sy[0] = -0.18f; sz[0] = 0.0f; sr[0] = sp->base_r * sp->flare;
    for (int i = 1; i <= segs; i++) {
        float u = (float)i / (float)segs;
        float pitch = curve_rad * u * u;
        float step_l = (total_h / (float)segs);
        float dx = sinf(pitch) * cosf(bend_az) * step_l;
        float dy = cosf(pitch) * step_l;
        float dz = sinf(pitch) * sinf(bend_az) * step_l;
        sx[i] = sx[i - 1] + dx;
        sy[i] = sy[i - 1] + dy;
        sz[i] = sz[i - 1] + dz;
        sr[i] = sp->base_r * (1.0f - u * (1.0f - sp->taper));
        mb_tube_seg(&b, sx[i - 1], sy[i - 1], sz[i - 1], sx[i], sy[i], sz[i],
                    sr[i - 1], sr[i], t_sides, sp->bark_r, sp->bark_g, sp->bark_b, TEX_BARK, (i == segs && sp->style == 2));
    }
    /* Root flare knees at base (near LOD, deciduous & pine) */
    if (!far_lod && sp->style != 2) {
        for (int k = 0; k < 2; k++) {
            float ra = bend_az + 1.1f + (float)k * 2.5f + pt_rand_sym(&rng) * 0.4f;
            float rlen = sp->base_r * 1.95f;
            mb_tube_seg(&b, 0.0f, 0.42f, 0.0f, cosf(ra) * rlen, -0.15f, sinf(ra) * rlen,
                        sp->base_r * 0.46f, sp->base_r * 0.16f, 3,
                        pt_clamp_u8(sp->bark_r - 10), pt_clamp_u8(sp->bark_g - 8), pt_clamp_u8(sp->bark_b - 6), TEX_BARK, false);
        }
    }

    if (sp->style == 1) {
        /* WEBER-PENN CONIFER PINE: whorled downward-sweeping needle tiers + tapered alpine spire! */
        int tiers = far_lod ? 2 : (int)sp->n_branches;
        float az0 = pt_rand01(&rng) * 6.2831853f;
        for (int ti = 0; ti < tiers; ti++) {
            float u = sp->split_min + ((float)ti / (float)(tiers > 1 ? tiers - 1 : 1)) * (0.86f - sp->split_min);
            float fidx = u * (float)segs;
            int s0 = (int)fidx; if (s0 >= segs) s0 = segs - 1;
            float ft = fidx - (float)s0;
            float bx = sx[s0] + (sx[s0 + 1] - sx[s0]) * ft;
            float by = sy[s0] + (sy[s0 + 1] - sy[s0]) * ft;
            float bz = sz[s0] + (sz[s0 + 1] - sz[s0]) * ft;
            float tier_r = sp->puff_r * (1.12f - u * 0.62f) * (0.92f + 0.16f * pt_rand01(&rng));
            float cone_h = total_h * (0.44f - u * 0.10f);
            int shade = (ti * 10) - 8;
            int cr = pt_clamp_u8((int)sp->leaf_r + shade);
            int cg = pt_clamp_u8((int)sp->leaf_g + shade + 4);
            int cb = pt_clamp_u8((int)sp->leaf_b + shade);
            float off_a = az0 + (float)ti * (sp->rotate_deg * 0.0174533f);
            float ox = cosf(off_a) * (0.14f * (1.0f - u));
            float oz = sinf(off_a) * (0.14f * (1.0f - u));
            mb_cone_t(&b, bx + ox, by, bz + oz, tier_r, by + cone_h, far_lod ? 4 : 6, cr, cg, cb, sp->leaf_tex);
            /* Add an organic jutting lower pine bough on near LOD */
            if (!far_lod && ti == 0) {
                float ba = off_a + 2.2f;
                float brx = bx + cosf(ba) * (tier_r * 0.56f);
                float brz = bz + sinf(ba) * (tier_r * 0.56f);
                mb_cone_t(&b, brx, by + 0.20f, brz, tier_r * 0.48f, by + cone_h * 0.72f, 5,
                          pt_clamp_u8(cr - 4), pt_clamp_u8(cg - 4), pt_clamp_u8(cb - 2), sp->leaf_tex);
            }
        }
        /* Top leader spire cone */
        mb_cone_t(&b, sx[segs], sy[segs] - 0.35f, sz[segs], sp->puff_r * 0.44f, sy[segs] + total_h * 0.36f,
                  far_lod ? 4 : 5, pt_clamp_u8(sp->leaf_r + 18), pt_clamp_u8(sp->leaf_g + 22), pt_clamp_u8(sp->leaf_b + 14), sp->leaf_tex);
    } else if (sp->style == 2) {
        /* WEBER-PENN COASTAL PALM: sweeping curved crown of arched fronds + hanging coconuts! */
        float top_x = sx[segs], top_y = sy[segs], top_z = sz[segs];
        int nfr = far_lod ? 4 : (int)sp->n_branches;
        float az = pt_rand01(&rng) * 6.2831853f;
        for (int i = 0; i < nfr; i++) {
            float flen = total_h * sp->branch_len * (0.78f + 0.36f * pt_rand01(&rng));
            float arch = 0.25f + 0.35f * pt_rand01(&rng);
            float droop = -0.35f - 0.55f * pt_rand01(&rng);
            float wid = far_lod ? 0.48f : (0.38f + 0.14f * pt_rand01(&rng));
            int tint = (int)(pt_rand_sym(&rng) * 12.0f);
            mb_palm_frond(&b, top_x, top_y, top_z, az, flen, arch, droop, wid,
                          pt_clamp_u8(sp->leaf_r + tint), pt_clamp_u8(sp->leaf_g + tint), pt_clamp_u8(sp->leaf_b + tint / 2), sp->leaf_tex);
            az += (6.2831853f / (float)nfr) + pt_rand_sym(&rng) * 0.22f;
        }
        if (!far_lod) {
            for (int c = 0; c < 2; c++) {
                float ca = bend_az + 0.7f + (float)c * 1.4f;
                float cx = top_x + cosf(ca) * 0.24f, cz = top_z + sinf(ca) * 0.24f;
                mb_box(&b, cx - 0.14f, top_y - 0.34f, cz - 0.14f, cx + 0.14f, top_y - 0.06f, cz + 0.14f, 106, 68, 36);
            }
        }
    } else {
        /* WEBER-PENN DECIDUOUS OAK / CHERRY BLOSSOM: multi-level golden-angle limbs + layered organic puffs! */
        float az = pt_rand01(&rng) * 6.2831853f;
        if (far_lod) {
            /* Ultra-cheap 2-puff organic silhouette (~28 tris total!) */
            mb_foliage_puff(&b, sx[segs], sy[segs] + sp->puff_r * 0.35f, sz[segs],
                            sp->puff_r * 1.38f, sp->puff_r * sp->puff_flat * 1.15f, sp->puff_r * 1.30f,
                            az, 4, sp->leaf_r, sp->leaf_g, sp->leaf_b, sp->leaf_tex, &rng);
            mb_foliage_puff(&b, sx[segs] + cosf(az) * 0.55f, sy[segs] + sp->puff_r * 0.95f, sz[segs] + sinf(az) * 0.55f,
                            sp->puff_r * 0.92f, sp->puff_r * sp->puff_flat * 0.85f, sp->puff_r * 0.88f,
                            az + 0.8f, 4, pt_clamp_u8(sp->leaf_r + 14), pt_clamp_u8(sp->leaf_g + 16), pt_clamp_u8(sp->leaf_b + 10), sp->leaf_tex, &rng);
        } else {
            int nb = (int)sp->n_branches;
            for (int bi = 0; bi < nb; bi++) {
                float u = sp->split_min + ((float)bi / (float)(nb > 1 ? nb - 1 : 1)) * (0.98f - sp->split_min);
                float fidx = u * (float)segs;
                int s0 = (int)fidx; if (s0 >= segs) s0 = segs - 1;
                float ft = fidx - (float)s0;
                float bx = sx[s0] + (sx[s0 + 1] - sx[s0]) * ft;
                float by = sy[s0] + (sy[s0 + 1] - sy[s0]) * ft;
                float bz = sz[s0] + (sz[s0 + 1] - sz[s0]) * ft;
                float br0 = (sr[s0] + (sr[s0 + 1] - sr[s0]) * ft) * 0.68f;
                float down = (sp->down_angle * (0.80f + 0.40f * pt_rand01(&rng)) - u * 14.0f) * (3.1415926f / 180.0f);
                float blen = total_h * sp->branch_len * (1.12f - u * 0.35f) * (0.85f + 0.30f * pt_rand01(&rng));
                float ex = bx + sinf(down) * cosf(az) * blen;
                float ey = by + cosf(down) * blen;
                float ez = bz + sinf(down) * sinf(az) * blen;
                mb_tube_seg(&b, bx, by, bz, ex, ey, ez, br0, br0 * 0.48f, 4,
                            sp->bark_r, sp->bark_g, sp->bark_b, TEX_BARK, false);
                /* Optional secondary sub-fork on lower limbs */
                if (sp->sub_forks > 0 && (bi & 1) == 0) {
                    float fa = az + (bi == 0 ? 0.65f : -0.65f);
                    float fl = blen * 0.56f;
                    float fx2 = ex + cosf(fa) * fl * 0.78f;
                    float fy2 = ey + fl * 0.48f;
                    float fz2 = ez + sinf(fa) * fl * 0.78f;
                    mb_tube_seg(&b, (bx + ex) * 0.5f, (by + ey) * 0.5f, (bz + ez) * 0.5f,
                                fx2, fy2, fz2, br0 * 0.46f, br0 * 0.22f, 3,
                                sp->bark_r, sp->bark_g, sp->bark_b, TEX_BARK, false);
                    int tv = (int)(pt_rand_sym(&rng) * 12.0f);
                    mb_foliage_puff(&b, fx2, fy2 + 0.15f, fz2, sp->puff_r * 0.76f, sp->puff_r * sp->puff_flat * 0.76f,
                                    sp->puff_r * 0.76f, fa, 4, pt_clamp_u8(sp->leaf_r + tv),
                                    pt_clamp_u8(sp->leaf_g + tv), pt_clamp_u8(sp->leaf_b + tv / 2), sp->leaf_tex, &rng);
                }
                int tv = (int)(pt_rand_sym(&rng) * 14.0f) + (bi * 4 - 6);
                float pr = sp->puff_r * (0.88f + 0.26f * pt_rand01(&rng));
                mb_foliage_puff(&b, ex, ey + pr * 0.18f, ez, pr, pr * sp->puff_flat, pr * (0.90f + 0.20f * pt_rand01(&rng)),
                                az, 5, pt_clamp_u8(sp->leaf_r + tv), pt_clamp_u8(sp->leaf_g + tv),
                                pt_clamp_u8(sp->leaf_b + tv / 2), sp->leaf_tex, &rng);
                az += sp->rotate_deg * (3.1415926f / 180.0f) + pt_rand_sym(&rng) * 0.25f;
            }
            /* Sunlit central crown cap above trunk apex */
            mb_foliage_puff(&b, sx[segs], sy[segs] + sp->puff_r * 0.68f, sz[segs],
                            sp->puff_r * 1.08f, sp->puff_r * sp->puff_flat * 0.92f, sp->puff_r * 1.04f,
                            az, 5, pt_clamp_u8(sp->leaf_r + 16), pt_clamp_u8(sp->leaf_g + 20),
                            pt_clamp_u8(sp->leaf_b + 12), sp->leaf_tex, &rng);
        }
    }
    return mb_finish(&b, 28.0f);
}

/* ── 2. PRUSINKIEWICZ & LINDENMAYER (1990) 3D L-SYSTEM PLANT BUILDER ────── */
typedef struct {
    const char *axiom;
    const char *rule_x;
    const char *rule_f;
    uint8_t     iters;
    float       step_len;
    float       len_decay;
    float       base_r;
    float       r_decay;
    float       angle_deg;
    float       puff_r;
    uint8_t     bark_r, bark_g, bark_b;
    uint8_t     leaf_r, leaf_g, leaf_b;
    uint8_t     leaf_tex;
    bool        with_berries;
} lsys_plant_t;

typedef struct {
    float x, y, z;
    float yaw, pitch; /* yaw in XZ plane, pitch from vertical +Y */
    float len, rad;
} lsys_turtle_t;

static e3d_mesh *build_lsystem_plant(const lsys_plant_t *lp, uint32_t seed, bool far_lod) {
    uint32_t rng = seed ^ 0x15757E31u;
    char cur[256], nxt[256];
    snprintf(cur, sizeof(cur), "%s", lp->axiom);
    int nit = far_lod ? 1 : (int)lp->iters;
    for (int it = 0; it < nit; it++) {
        size_t o = 0;
        for (size_t i = 0; cur[i] && o + 24 < sizeof(nxt); i++) {
            const char *rep = NULL;
            if (cur[i] == 'X' && lp->rule_x) rep = lp->rule_x;
            else if (cur[i] == 'F' && lp->rule_f) rep = lp->rule_f;
            if (rep) {
                for (size_t k = 0; rep[k] && o + 2 < sizeof(nxt); k++) nxt[o++] = rep[k];
            } else {
                nxt[o++] = cur[i];
            }
        }
        nxt[o] = '\0';
        memcpy(cur, nxt, o + 1);
    }

    mb_t b;
    mb_init(&b, far_lod ? 56 : 260, far_lod ? 84 : 360);
    lsys_turtle_t stk[12];
    int sp = 0;
    lsys_turtle_t t;
    t.x = 0.0f; t.y = -0.10f; t.z = 0.0f;
    t.yaw = pt_rand01(&rng) * 6.2831853f;
    t.pitch = pt_rand_sym(&rng) * 0.14f;
    t.len = lp->step_len * (0.92f + 0.16f * pt_rand01(&rng));
    t.rad = lp->base_r;
    float da = lp->angle_deg * (3.1415926f / 180.0f);

    for (size_t i = 0; cur[i]; i++) {
        char c = cur[i];
        if (c == 'F') {
            float dx = sinf(t.pitch) * cosf(t.yaw) * t.len;
            float dy = cosf(t.pitch) * t.len;
            float dz = sinf(t.pitch) * sinf(t.yaw) * t.len;
            float nx = t.x + dx, ny = t.y + dy, nz = t.z + dz;
            float nr = t.rad * lp->r_decay;
            if (t.rad >= 0.06f) {
                mb_tube_seg(&b, t.x, t.y, t.z, nx, ny, nz, t.rad, nr, far_lod ? 3 : 4,
                            lp->bark_r, lp->bark_g, lp->bark_b, TEX_BARK, false);
            }
            t.x = nx; t.y = ny; t.z = nz;
            t.len *= lp->len_decay;
            t.rad = nr;
        } else if (c == '+') { t.yaw += da * (0.85f + 0.30f * pt_rand01(&rng)); }
        else if (c == '-')   { t.yaw -= da * (0.85f + 0.30f * pt_rand01(&rng)); }
        else if (c == '&')   { t.pitch += da * (0.82f + 0.36f * pt_rand01(&rng)); }
        else if (c == '^')   { t.pitch -= da * (0.82f + 0.36f * pt_rand01(&rng)); }
        else if (c == '/')   { t.yaw += 2.39996f; /* golden angle 137.5 deg roll! */ }
        else if (c == '[')   { if (sp < 11) stk[sp++] = t; }
        else if (c == ']')   { if (sp > 0) t = stk[--sp]; }
        else if (c == 'L') {
            int tv = (int)(pt_rand_sym(&rng) * 14.0f);
            float pr = lp->puff_r * (far_lod ? 1.25f : (0.82f + 0.36f * pt_rand01(&rng)));
            mb_foliage_puff(&b, t.x, t.y, t.z, pr, pr * 0.72f, pr * (0.88f + 0.24f * pt_rand01(&rng)),
                            t.yaw, far_lod ? 4 : 5,
                            pt_clamp_u8(lp->leaf_r + tv), pt_clamp_u8(lp->leaf_g + tv), pt_clamp_u8(lp->leaf_b + tv / 2),
                            lp->leaf_tex, &rng);
        } else if (c == 'V') {
            /* Hanging weeping-willow frond drape descending vertically from branch tip! */
            float drop = 1.15f + 1.10f * pt_rand01(&rng);
            float y_bot = t.y - drop;
            if (y_bot < 0.28f) y_bot = 0.28f;
            float w = far_lod ? 0.45f : 0.32f;
            mb_tube_seg(&b, t.x, t.y + 0.15f, t.z, t.x + pt_rand_sym(&rng) * 0.18f, y_bot, t.z + pt_rand_sym(&rng) * 0.18f,
                        w, w * 0.35f, 3, pt_clamp_u8(lp->leaf_r - 10), pt_clamp_u8(lp->leaf_g - 8),
                        pt_clamp_u8(lp->leaf_b - 6), lp->leaf_tex, false);
        } else if (c == 'B' && lp->with_berries && !far_lod) {
            float bx = t.x + cosf(t.yaw) * (lp->puff_r * 0.72f);
            float by = t.y + 0.16f + pt_rand01(&rng) * 0.22f;
            float bz = t.z + sinf(t.yaw) * (lp->puff_r * 0.72f);
            bool gold = (pt_xorshift(&rng) & 3u) == 0u;
            mb_box(&b, bx - 0.12f, by - 0.12f, bz - 0.12f, bx + 0.12f, by + 0.12f, bz + 0.12f,
                   gold ? 250 : 228, gold ? 206 : 48, gold ? 76 : 88);
        }
    }
    return mb_finish(&b, 30.0f);
}

/* ── 3. RUNIONS, LANE & PRUSINKIEWICZ (2007) SPACE COLONIZATION CROWN ───── */
/* Grows organic branches toward crown attractors while carving clearance around balconies! */
static void mb_space_colonization_crown(mb_t *b, float base_y, float crown_r, float crown_h,
                                        float excl_y, float excl_r, uint32_t seed) {
    uint32_t rng = seed ^ 0x5C010427u;
    enum { MAX_ATTR = 44, MAX_NODES = 48 };
    float ax[MAX_ATTR], ay[MAX_ATTR], az[MAX_ATTR];
    bool  alive[MAX_ATTR];
    int na = 0;
    for (int tries = 0; tries < 220 && na < MAX_ATTR; tries++) {
        float ang = pt_rand01(&rng) * 6.2831853f;
        float rad = crown_r * (0.28f + 0.72f * sqrtf(pt_rand01(&rng)));
        float u   = pt_rand01(&rng);
        float px  = cosf(ang) * rad;
        float pz  = sinf(ang) * rad;
        float py  = base_y + u * crown_h * (1.0f - 0.35f * (rad / crown_r));
        /* Obstacle exclusion: keep lower apartment balconies & skyway rim clear! */
        if (py < excl_y && (px * px + pz * pz) < excl_r * excl_r) continue;
        ax[na] = px; ay[na] = py; az[na] = pz; alive[na] = true;
        na++;
    }

    float nx[MAX_NODES], ny[MAX_NODES], nz[MAX_NODES], nrad[MAX_NODES];
    int   npar[MAX_NODES];
    bool  nleaf[MAX_NODES];
    int nn = 0;
    /* Seed 5 root nodes around the top of the great-tree trunk */
    nx[nn] = 0.0f; ny[nn] = base_y - 0.6f; nz[nn] = 0.0f; npar[nn] = -1; nleaf[nn] = false; nn++;
    for (int k = 0; k < 4; k++) {
        float ka = (float)k * 1.5707963f + 0.35f;
        nx[nn] = cosf(ka) * 2.6f; ny[nn] = base_y + 0.4f; nz[nn] = sinf(ka) * 2.6f;
        npar[nn] = 0; nleaf[nn] = false; nn++;
    }

    const float infl_d2 = 7.4f * 7.4f;
    const float kill_d2 = 2.6f * 2.6f;
    const float step_d  = 1.95f;
    for (int iter = 0; iter < 12 && nn < MAX_NODES; iter++) {
        float gx[MAX_NODES], gy[MAX_NODES], gz[MAX_NODES];
        int   cnt[MAX_NODES];
        for (int i = 0; i < nn; i++) { gx[i] = gy[i] = gz[i] = 0.0f; cnt[i] = 0; }
        for (int ai = 0; ai < na; ai++) {
            if (!alive[ai]) continue;
            int best = -1; float bd2 = infl_d2;
            for (int ni = 0; ni < nn; ni++) {
                float dx = ax[ai] - nx[ni], dy = ay[ai] - ny[ni], dz = az[ai] - nz[ni];
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < kill_d2) { alive[ai] = false; best = -1; break; }
                if (d2 < bd2) { bd2 = d2; best = ni; }
            }
            if (best >= 0 && alive[ai]) {
                float d = sqrtf(bd2);
                gx[best] += (ax[ai] - nx[best]) / d;
                gy[best] += (ay[ai] - ny[best]) / d;
                gz[best] += (az[ai] - nz[best]) / d;
                cnt[best]++;
            }
        }
        int cur_nn = nn;
        bool grew = false;
        for (int ni = 0; ni < cur_nn && nn < MAX_NODES; ni++) {
            if (cnt[ni] == 0) continue;
            float l = sqrtf(gx[ni] * gx[ni] + gy[ni] * gy[ni] + gz[ni] * gz[ni]);
            if (l < 1e-4f) continue;
            float px = nx[ni] + (gx[ni] / l) * step_d;
            float py = ny[ni] + (gy[ni] / l) * step_d;
            float pz = nz[ni] + (gz[ni] / l) * step_d;
            nx[nn] = px; ny[nn] = py; nz[nn] = pz; npar[nn] = ni; nleaf[nn] = true;
            nleaf[ni] = false;
            nn++;
            grew = true;
        }
        if (!grew) break;
    }

    /* Pipe-model branch radius accumulation from tips back to trunk (Leonardo da Vinci rule!) */
    for (int i = 0; i < nn; i++) nrad[i] = nleaf[i] ? 0.34f : 0.0f;
    for (int i = nn - 1; i > 0; i--) {
        int p = npar[i];
        if (p >= 0) nrad[p] = sqrtf(nrad[p] * nrad[p] + nrad[i] * nrad[i]);
    }
    for (int i = 0; i < nn; i++) {
        if (nrad[i] < 0.30f) nrad[i] = 0.30f;
        if (nrad[i] > 1.35f) nrad[i] = 1.35f;
    }

    /* Emit sculpted organic upper limbs + lush sunlit canopy tufts! */
    for (int i = 1; i < nn; i++) {
        int p = npar[i];
        if (p < 0) continue;
        mb_tube_seg(b, nx[p], ny[p], nz[p], nx[i], ny[i], nz[i],
                    nrad[p] * 0.85f, nrad[i] * 0.72f, 4, 114, 80, 50, TEX_TREE_TRUNK, false);
        if (nleaf[i] || ny[i] > base_y + crown_h * 0.55f) {
            int tv = (int)(pt_rand_sym(&rng) * 16.0f);
            float pr = 2.65f + 1.15f * pt_rand01(&rng);
            mb_foliage_puff(b, nx[i], ny[i] + 0.45f, nz[i], pr, pr * 0.62f, pr * 0.95f,
                            pt_rand01(&rng) * 6.283f, 5,
                            pt_clamp_u8(54 + tv), pt_clamp_u8(152 + tv), pt_clamp_u8(68 + tv / 2), TEX_LEAVES, &rng);
        }
    }
}

/* Sculpted chamfered torso that tapers smoothly from waist (rx0, rz0) to chest/shoulders (rx1, rz1) */
static void mb_taper_torso(mb_t *b, float y0, float y1, float rx0, float rz0, float rx1, float rz1, uint32_t rgb) {
    int r = (int)((rgb >> 16) & 255), g = (int)((rgb >> 8) & 255), bl = (int)(rgb & 255);
    float bx0 = rx0 * 0.32f, bz0 = rz0 * 0.32f;
    float bx1 = rx1 * 0.32f, bz1 = rz1 * 0.32f;
    float px0[8] = { -rx0+bx0, rx0-bx0, rx0, rx0, rx0-bx0, -rx0+bx0, -rx0, -rx0 };
    float pz0[8] = { -rz0, -rz0, -rz0+bz0, rz0-bz0, rz0, rz0, rz0-bz0, -rz0+bz0 };
    float px1[8] = { -rx1+bx1, rx1-bx1, rx1, rx1, rx1-bx1, -rx1+bx1, -rx1, -rx1 };
    float pz1[8] = { -rz1, -rz1, -rz1+bz1, rz1-bz1, rz1, rz1, rz1-bz1, -rz1+bz1 };
    int vb[8], vt[8];
    for (int i = 0; i < 8; i++) {
        vb[i] = mb_v(b, px0[i], y0, pz0[i]);
        vt[i] = mb_v(b, px1[i], y1, pz1[i]);
    }
    for (int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        mb_quad_t(b, vb[i], vb[j], vt[j], vt[i], r, g, bl, 0, 64, 64);
    }
    int ct = mb_v(b, 0.0f, y1, 0.0f);
    for (int i = 0; i < 8; i++) mb_tri_t(b, vt[i], vt[(i + 1) % 8], ct, r, g, bl, 0, 0, 0, 0, 0, 0, 0);
}

static e3d_mesh *mb_finish(mb_t *b, float crease) {
    e3d_mesh *m = e3d_mesh_create(b->nv, b->nt);
    memcpy(m->pos, b->v, (size_t)b->nv * sizeof(float[3]));
    memcpy(m->tris, b->t, (size_t)b->nt * sizeof(e3d_tri));
    if (b->has_tex) {
        uint8_t (*uv)[6] = e3d_mesh_alloc_uv(m);
        memcpy(uv, b->uv, (size_t)b->nt * sizeof(uint8_t[6]));
    }
    free(b->v); free(b->t); free(b->uv);
    e3d_mesh_finish(m, crease);
    return m;
}

/* ── Rich Parametric RPG Class & Villager Character Builder ─────────────── */
static uint32_t dim_rgb(uint32_t rgb, int pct) {
    int r = ((rgb >> 16) & 255) * pct / 100;
    int g = ((rgb >> 8) & 255) * pct / 100;
    int b = (rgb & 255) * pct / 100;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void mb_box_rgb(mb_t *b, float x0, float y0, float z0, float x1, float y1, float z1, uint32_t rgb) {
    mb_box(b, x0, y0, z0, x1, y1, z1, (int)((rgb >> 16) & 255), (int)((rgb >> 8) & 255), (int)(rgb & 255));
}

/* style: 0=Fighter, 1=Archmage, 2=Priestess(F), 3=Paladin, 4=Gadgeteer, 5=Ranger(F), 6=Boxer,
 *        7=Mina(F), 8=Bram, 9=Rowan, 10=Tessa(F), 11=Kael, 12=Gideon
 * pose:  0=Idle, 1=Walk Left Stride, 2=Walk Right Stride, 3=Attack Stage 1 (Windup/LeftJab/BowDraw), 4=Attack Stage 2 (Slash/RightCross/Release)
 * armed: true = weapon raised out in front of player; false = unarmed, arms relaxed down, no weapon! */
static e3d_mesh *build_rpg_char(int style, int pose, bool armed) {
    mb_t b; mb_init(&b, 1400, 2000);
    bool swing_pose = (pose >= 3);
    bool swing2 = (pose == 4);
    if (swing_pose) armed = true;

    uint32_t prim = 0x3A74C4, sec = 0x363A48, acc = 0xE2B238, skin = 0xF0C6A2, hair = 0x4A3222;
    bool is_robe = false, is_bulky = false, is_female = false;
    switch (style) {
        case 0: /* Fighter */      prim = 0x3672C8; sec = 0x383C4C; acc = 0xC8383C; hair = 0x4E3220; is_bulky = true; break;
        case 1: /* Archmage */     prim = 0x2C4696; sec = 0x222E64; acc = 0xE8B838; hair = 0xD8D4CC; is_robe = true; break;
        case 2: /* Priestess */    prim = 0xF0ECE4; sec = 0xD4C8B4; acc = 0xE2B034; hair = 0x7A5434; is_robe = true; is_female = true; break;
        case 3: /* Paladin */      prim = 0xBCC4D4; sec = 0x586276; acc = 0xE6B83C; hair = 0x8A6438; is_bulky = true; break;
        case 4: /* Gadgeteer */    prim = 0x9C6A3C; sec = 0x424858; acc = 0xD89A34; hair = 0x5E3824; break;
        case 5: /* Ranger */       prim = 0x367A48; sec = 0x4E3A28; acc = 0xC89642; hair = 0x3A281C; is_female = true; break;
        case 6: /* Boxer */        prim = 0xC8383C; sec = 0x26324A; acc = 0xF2C848; hair = 0x2E221C; is_bulky = true; break;
        case 7: /* Mina (F) */     prim = 0xA85832; sec = 0x4C382A; acc = 0xF4ECE0; hair = 0x3C2418; is_female = true; break;
        case 8: /* Bram */         prim = 0x3878A8; sec = 0x4A3C30; acc = 0xC89648; hair = 0x5E4432; break;
        case 9: /* Rowan */        prim = 0x2E8C68; sec = 0x3E4652; acc = 0xE2B238; hair = 0x2C2420; break;
        case 10:/* Tessa (F) */    prim = 0x549644; sec = 0x486238; acc = 0xE2C468; hair = 0x784426; is_robe = true; is_female = true; break;
        case 11:/* Kael */         prim = 0xB84242; sec = 0x3A3C4C; acc = 0xD8A842; hair = 0x282428; is_bulky = true; break;
        case 12:/* Gideon */       prim = 0x744A94; sec = 0x443652; acc = 0xE6C06A; hair = 0xC8C4BC; break;
    }

    float sc_w = is_bulky ? 1.07f : 1.0f;
    float sc_h = is_bulky ? 1.04f : 1.0f;
    float y_shoe = 0.22f * sc_h, y_hip = 0.92f * sc_h, y_shldr = 1.46f * sc_h;
    float y_head0 = 1.56f * sc_h, hr = is_female ? 0.135f : 0.145f, y_head1 = 1.88f * sc_h;
    float tx = (is_female ? 0.16f : 0.19f) * sc_w;
    float tz = (is_female ? 0.20f : 0.24f) * sc_w;
    float aw = is_bulky ? 0.11f : (is_female ? 0.08f : 0.09f);
    float arm_sw_l = (pose == 1) ? -0.18f : (pose == 2 ? 0.20f : 0.0f);
    float arm_sw_r = (pose == 1) ?  0.20f : (pose == 2 ? -0.18f : 0.0f);
    uint32_t shoe = dim_rgb(sec, 58);

    /* 1-4. Unified Studio-Grade 50/50 Corridor 3D Human Master (Smooth 1,270t Female / 1,170t Male + Stride/Swing!) */
    sp_mb_append_unified_human(&b, is_female, sc_h, sc_w, pose, armed, is_robe,
                               prim, sec, acc, skin, hair, shoe);

    /* Modular 3D Class Garment Layers (Flared Short Skirt / Flowing Robe / Fighter Cape / Pauldrons) */
    if (is_robe) {
        float hem_rx = (pose == 1 || pose == 2) ? 0.36f : 0.32f;
        mb_taper_torso(&b, y_shoe + 0.02f, y_shoe + 0.14f, hem_rx, 0.34f, 0.29f, 0.31f, acc);
        mb_taper_torso(&b, y_shoe + 0.14f, y_hip + 0.16f,  0.29f, 0.31f, is_female ? 0.16f : 0.21f, is_female ? 0.19f : 0.24f, prim);
    } else if (is_female) {
        /* Flared short anime skirt over leggings for Ranger & Mina! */
        mb_taper_torso(&b, y_hip - 0.12f, y_hip + 0.18f, 0.26f, 0.29f, 0.14f, 0.16f, prim);
    }
    if (style == 0) { /* Fighter crimson battle cape + beveled shoulder pauldrons */
        mb_box_rgb(&b, -tx - 0.14f, 0.42f, -tz - 0.02f, -tx, y_shldr, tz + 0.02f, acc);
        mb_chamfer_box_t(&b, -0.15f, y_shldr - 0.10f, -tz - 0.10f, 0.15f, y_shldr + 0.06f, -tz + 0.02f, 0.04f, 178, 186, 202, 0, 64, 64, false);
        mb_chamfer_box_t(&b, -0.15f, y_shldr - 0.10f,  tz - 0.02f, 0.15f, y_shldr + 0.06f,  tz + 0.10f, 0.04f, 178, 186, 202, 0, 64, 64, false);
    } else if (style == 1) { /* Archmage gold pauldrons */
        mb_chamfer_box_t(&b, -0.16f, y_shldr - 0.08f, -tz - 0.10f, 0.16f, y_shldr + 0.05f, -tz + 0.02f, 0.04f, 232, 184, 56, 0, 64, 64, false);
        mb_chamfer_box_t(&b, -0.16f, y_shldr - 0.08f,  tz - 0.02f, 0.16f, y_shldr + 0.05f,  tz + 0.10f, 0.04f, 232, 184, 56, 0, 64, 64, false);
    } else if (style == 1 || style == 12) { /* Archmage & Gideon wizard/innkeeper beard */
        mb_box_rgb(&b, hr - 0.02f, y_head0 - 0.12f, -0.09f, hr + 0.04f, y_head0 + 0.08f, 0.09f, hair);
    }

    /* 5. Class Headgear / Hair (Polygonal Hats & Styled Hair — Open around face!) */
    if (style == 1) { /* Archmage 6-sided pointed wizard hat! */
        mb_prism_t(&b, 0.0f, y_head1 - 0.04f, 0.0f, 0.56f, 0.52f, y_head1 + 0.06f, 6,
                   (int)((prim >> 16) & 255), (int)((prim >> 8) & 255), (int)(prim & 255), 0, 64, 64, false, false);
        mb_prism_t(&b, 0.0f, y_head1 + 0.06f, 0.0f, 0.30f, 0.28f, y_head1 + 0.16f, 6,
                   (int)((acc >> 16) & 255), (int)((acc >> 8) & 255), (int)(acc & 255), 0, 64, 64, true, true);
        mb_cone_t(&b, 0.0f, y_head1 + 0.16f, 0.0f, 0.28f, y_head1 + 0.74f, 6,
                  (int)((prim >> 16) & 255), (int)((prim >> 8) & 255), (int)(prim & 255), 0);
    } else if (style == 3) { /* Paladin chamfered silver-gold crested helm */
        mb_chamfer_box_t(&b, -hr - 0.04f, y_head1 - 0.10f, -hr - 0.04f, hr + 0.05f, y_head1 + 0.12f, hr + 0.04f, 0.06f,
                         (int)((prim >> 16) & 255), (int)((prim >> 8) & 255), (int)(prim & 255), 0, 64, 64, false);
        mb_box_rgb(&b, -hr - 0.04f, y_head0,         -hr - 0.04f, 0.06f, y_head1, hr + 0.04f, prim);
        mb_box_rgb(&b, -0.18f,      y_head1 + 0.12f, -0.05f,      0.16f, y_head1 + 0.30f, 0.05f, acc);
    } else if (style == 5) { /* Ranger forest hood open at the front so her face & eyes show clearly! */
        mb_chamfer_box_t(&b, -hr - 0.06f, y_head0 - 0.02f, -hr - 0.06f, hr - 0.02f, y_head1 + 0.10f, hr + 0.06f, 0.06f,
                         (int)((prim >> 16) & 255), (int)((prim >> 8) & 255), (int)(prim & 255), 0, 64, 64, false);
        mb_box_rgb(&b, -hr - 0.04f, y_head1 - 0.04f, -hr - 0.05f, hr + 0.06f, y_head1 + 0.09f, hr + 0.05f, prim);
        mb_cone_t(&b, -0.16f, y_head1 + 0.04f, 0.0f, 0.20f, y_head1 + 0.26f, 6, 44, 102, 58, 0);
    } else if (style == 4) { /* Gadgeteer brass goggles seated cleanly on brow */
        mb_box_rgb(&b, hr - 0.02f,  y_head1 - 0.14f, -0.11f, hr + 0.06f, y_head1 - 0.05f, -0.02f, acc);
        mb_box_rgb(&b, hr - 0.02f,  y_head1 - 0.14f,  0.02f, hr + 0.06f, y_head1 - 0.05f,  0.11f, acc);
        mb_box_rgb(&b, hr + 0.05f,  y_head1 - 0.13f, -0.09f, hr + 0.08f, y_head1 - 0.06f, -0.04f, 0x70E0FF);
        mb_box_rgb(&b, hr + 0.05f,  y_head1 - 0.13f,  0.04f, hr + 0.08f, y_head1 - 0.06f,  0.09f, 0x70E0FF);
    } else if (style == 6) { /* Boxer crimson martial headband */
        mb_prism_t(&b, 0.0f, y_head1 - 0.13f, 0.0f, hr + 0.02f, hr + 0.02f, y_head1 - 0.06f, 8, 216, 46, 54, 0, 64, 64, false, false);
        mb_box_rgb(&b, -hr - 0.18f, y_head1 - 0.22f, -0.05f, -hr - 0.02f, y_head1 - 0.08f, 0.05f, 0xD82E36);
    } else {
        /* Real 3D scalp & back hair are already on the unified 50/50 head! Add flowing back hair for females or visor cap for Bram/Rowan */
        if (is_female && style != 10) {
            mb_prism_t(&b, -0.07f, y_head0 - 0.26f, 0.0f, 0.14f, 0.15f, y_head1 - 0.08f, 8,
                       (int)((hair >> 16) & 255), (int)((hair >> 8) & 255), (int)(hair & 255), 0, 64, 64, false, false);
        } else if (style == 8 || style == 9) { /* Cap with front visor */
            mb_prism_t(&b, 0.0f, y_head1 - 0.05f, 0.0f, hr + 0.02f, hr + 0.02f, y_head1 + 0.06f, 8,
                       (int)((acc >> 16) & 255), (int)((acc >> 8) & 255), (int)(acc & 255), 0, 64, 64, false, false);
            mb_box_rgb(&b, hr - 0.02f, y_head1 - 0.06f, -hr * 0.85f, hr + 0.16f, y_head1 - 0.01f, hr * 0.85f, dim_rgb(acc, 84));
        }
    }

    /* 6. Signature Class Weapons (ONLY drawn when armed; held VISIBLY OUT IN FRONT of the hero!) */
    if (armed && style == 0) { /* Fighter Greatsword: Held angled forward-up -> Overhead Windup -> Wide Slash! */
        if (pose == 3) {
            mb_box_rgb(&b, 0.18f, y_shldr + 0.26f, tz - 0.04f, 0.36f, y_shldr + 0.44f, tz + 0.24f, acc);
            mb_box_rgb(&b, -0.22f, y_shldr + 0.42f, tz + 0.04f, 0.26f, y_shldr + 1.48f, tz + 0.18f, 0xE6EEF8);
        } else if (pose == 4) {
            mb_box_rgb(&b, 0.56f, 1.08f, -0.18f, 1.88f, 1.24f, 0.08f, 0xE6EEF8);
            mb_box_rgb(&b, 0.46f, 0.94f, -0.24f, 0.58f, 1.34f, 0.26f, acc);
            mb_box_rgb(&b, 1.18f, 1.06f, -0.72f, 1.80f, 1.26f, -0.10f, 0xB8E4FF);
        } else {
            /* Angled diagonally forward-up out in front of Fighter! */
            float rx = 0.46f + arm_sw_r * 0.5f;
            mb_box_rgb(&b, rx - 0.06f, 0.96f, tz + 0.02f, rx + 0.08f, 1.18f, tz + 0.14f, 0x724C2E);
            mb_box_rgb(&b, rx - 0.02f, 1.14f, tz - 0.10f, rx + 0.12f, 1.24f, tz + 0.26f, acc);
            mb_box_rgb(&b, rx + 0.06f, 1.22f, tz + 0.02f, rx + 0.42f, 1.82f, tz + 0.13f, 0xDCE6F2);
            mb_box_rgb(&b, rx + 0.34f, 1.76f, tz + 0.02f, rx + 0.72f, 2.34f, tz + 0.12f, 0xEEF4FF);
        }
    } else if (armed && style == 1) { /* Archmage Faceted Arcane Crystal Staff held visibly out in front! */
        if (pose == 3) {
            mb_box_rgb(&b, 0.20f, 1.10f, tz + 0.10f, 0.30f, 2.65f, tz + 0.20f, 0x6E4C2E);
            mb_cone_t(&b, 0.25f, 2.65f, tz + 0.15f, 0.24f, 3.05f, 6, 104, 232, 255, 0);
        } else if (pose == 4) {
            mb_box_rgb(&b, 0.42f, 1.08f, 0.14f, 1.78f, 1.18f, 0.26f, 0x6E4C2E);
            mb_cone_t(&b, 1.92f, 0.98f, 0.20f, 0.26f, 1.44f, 6, 118, 240, 255, 0);
        } else {
            float rx = 0.48f + arm_sw_r * 0.5f;
            mb_box_rgb(&b, rx, 0.24f, tz + 0.04f, rx + 0.10f, 2.08f, tz + 0.14f, 0x6E4C2E);
            mb_box_rgb(&b, rx - 0.04f, 2.06f, tz, rx + 0.14f, 2.18f, tz + 0.18f, acc);
            mb_cone_t(&b, rx + 0.05f, 2.18f, tz + 0.09f, 0.18f, 2.58f, 6, 104, 232, 255, 0);
        }
    } else if (armed && style == 2) { /* Priestess Golden Cross Staff held visibly out in front! */
        if (pose == 3) {
            mb_box_rgb(&b, 0.20f, 0.95f, tz + 0.10f, 0.32f, 2.68f, tz + 0.22f, 0x724A2C);
            mb_box_rgb(&b, 0.18f, 2.22f, tz - 0.18f, 0.34f, 2.38f, tz + 0.50f, acc);
            mb_cone_t(&b, 0.26f, 2.42f, tz + 0.16f, 0.24f, 2.86f, 6, 255, 236, 122, 0);
        } else if (pose == 4) {
            mb_box_rgb(&b, 0.44f, 1.08f, 0.14f, 1.72f, 1.20f, 0.28f, 0x724A2C);
            mb_box_rgb(&b, 1.34f, 0.86f, 0.12f, 1.48f, 1.44f, 0.30f, acc);
            mb_cone_t(&b, 1.70f, 1.00f, 0.21f, 0.26f, 1.42f, 6, 255, 236, 122, 0);
        } else {
            float rx = 0.48f + arm_sw_r * 0.5f;
            mb_box_rgb(&b, rx, 0.20f, tz + 0.04f, rx + 0.11f, 2.28f, tz + 0.15f, 0x6C482A);
            mb_box_rgb(&b, rx, 1.74f, tz - 0.22f, rx + 0.11f, 1.90f, tz + 0.44f, acc);
            mb_cone_t(&b, rx + 0.05f, 2.26f, tz + 0.09f, 0.16f, 2.58f, 6, 255, 232, 118, 0);
        }
    } else if (armed && style == 3) { /* Paladin Broadsword + Chamfered Kite Shield held out in front! */
        float sx = swing_pose ? 0.34f : (0.18f + arm_sw_l * 0.4f);
        mb_chamfer_box_t(&b, -0.06f + sx, 0.66f, -tz - aw - 0.08f, 0.38f + sx, 1.52f, -tz - aw + 0.04f, 0.05f, 59, 102, 168, 0, 64, 64, false);
        mb_box_rgb(&b, 0.00f + sx, 0.80f, -tz - aw - 0.11f, 0.30f + sx, 1.38f, -tz - aw - 0.06f, acc);
        if (pose == 3) {
            mb_box_rgb(&b, 0.16f, y_shldr + 0.22f, tz - 0.04f, 0.34f, y_shldr + 0.38f, tz + 0.24f, acc);
            mb_box_rgb(&b, -0.14f, y_shldr + 0.38f, tz + 0.04f, 0.26f, y_shldr + 1.36f, tz + 0.16f, 0xE6EEF8);
        } else if (pose == 4) {
            mb_box_rgb(&b, 0.52f, 1.02f, -0.12f, 1.74f, 1.20f, 0.08f, 0xE8EEF8);
            mb_box_rgb(&b, 0.44f, 0.92f, -0.18f, 0.54f, 1.32f, 0.22f, acc);
            mb_box_rgb(&b, 1.10f, 0.98f, -0.52f, 1.70f, 1.24f, -0.06f, 0xFFE680);
        } else {
            float rx = 0.46f + arm_sw_r * 0.5f;
            mb_box_rgb(&b, rx - 0.04f, 0.96f, tz + 0.04f, rx + 0.08f, 1.18f, tz + 0.16f, acc);
            mb_box_rgb(&b, rx + 0.04f, 1.18f, tz + 0.04f, rx + 0.38f, 1.76f, tz + 0.15f, 0xDCE2EC);
            mb_box_rgb(&b, rx + 0.32f, 1.70f, tz + 0.04f, rx + 0.64f, 2.24f, tz + 0.14f, 0xEEF4FF);
        }
    } else if (armed && style == 4) { /* Gadgeteer Brass Pack + Forward-Leveled Wrench-Blaster! */
        mb_chamfer_box_t(&b, -tx - 0.28f, y_hip + 0.08f, -0.26f, -tx, y_shldr + 0.06f, 0.26f, 0.06f, 134, 92, 54, 0, 64, 64, false);
        mb_prism_t(&b, -tx - 0.28f, y_shldr - 0.10f, 0.0f, 0.13f, 0.13f, y_shldr + 0.22f, 6, 216, 154, 52, 0, 64, 64, false, false);
        if (pose == 3) {
            mb_box_rgb(&b, 0.30f, 1.18f, 0.14f, 1.24f, 1.34f, 0.28f, 0x98A2AE);
            mb_box_rgb(&b, 1.18f, 1.10f, 0.10f, 1.38f, 1.40f, 0.32f, 0xFFB848);
        } else if (pose == 4) {
            mb_box_rgb(&b, 0.44f, 1.06f, 0.14f, 1.54f, 1.22f, 0.28f, 0x98A2AE);
            mb_box_rgb(&b, 1.42f, 0.94f, 0.06f, 1.76f, 1.32f, 0.36f, 0x70E8FF);
        } else {
            float rx = 0.44f + arm_sw_r * 0.5f;
            mb_box_rgb(&b, rx, 1.04f, tz + 0.02f, rx + 0.78f, 1.18f, tz + 0.16f, 0x98A2AE);
            mb_box_rgb(&b, rx + 0.62f, 0.96f, tz - 0.04f, rx + 0.88f, 1.26f, tz + 0.22f, acc);
        }
    } else if (armed && style == 5) { /* Ranger Quiver + Curved 3-Segment Recurve Bow HELD OUT IN FRONT! */
        mb_prism_t(&b, -tx - 0.14f, y_hip + 0.18f, 0.0f, 0.11f, 0.13f, y_shldr + 0.16f, 6, 122, 78, 44, 0, 64, 64, false, false);
        float bx = swing_pose ? (swing2 ? 0.82f : 0.74f) : 0.68f;
        float bz = -tz - aw;
        /* Curved Recurve Bow: center riser + angled upper & lower limbs + taut white bowstring */
        mb_box_rgb(&b, bx,         0.98f, bz - 0.02f, bx + 0.10f, 1.46f, bz + 0.08f, 0x9A6838);
        mb_box_rgb(&b, bx - 0.14f, 1.44f, bz - 0.02f, bx + 0.04f, 1.86f, bz + 0.08f, 0xB47C44);
        mb_box_rgb(&b, bx - 0.14f, 0.60f, bz - 0.02f, bx + 0.04f, 1.00f, bz + 0.08f, 0xB47C44);
        mb_box_rgb(&b, bx - 0.14f, 0.64f, bz + 0.02f, bx - 0.10f, 1.82f, bz + 0.06f, 0xEAE6DA);
        if (!swing2) {
            /* Gleaming nocked feathered arrow ready in bow! */
            float ax0 = swing_pose ? 0.18f : 0.34f;
            mb_box_rgb(&b, ax0, 1.18f, bz + 0.01f, bx + 0.46f, 1.26f, bz + 0.07f, 0xE8F4FF);
            mb_box_rgb(&b, ax0 - 0.08f, 1.14f, bz, ax0 + 0.06f, 1.30f, bz + 0.08f, 0x62E884);
        }
    } else if (style == 7) { /* Mina steaming coffee cup in hand! */
        mb_prism_t(&b, 0.26f, y_hip + 0.04f, tz + 0.11f, 0.10f, 0.11f, y_hip + 0.26f, 6, 246, 242, 234, 0, 64, 64, false, false);
    } else if (style == 10) { /* Tessa wide 6-sided botanical sun-hat! */
        mb_prism_t(&b, 0.0f, y_head1 - 0.02f, 0.0f, 0.52f, 0.48f, y_head1 + 0.07f, 6, 230, 200, 110, 0, 64, 64, false, false);
        mb_prism_t(&b, 0.0f, y_head1 + 0.07f, 0.0f, 0.26f, 0.22f, y_head1 + 0.24f, 6, 216, 180, 88, 0, 64, 64, true, false);
    } else if (style == 11) { /* Kael wooden practice staff */
        mb_box_rgb(&b, 0.14f, 0.12f, tz + 0.14f, 0.26f, 2.05f, tz + 0.26f, 0x7E5632);
    }

    return mb_finish(&b, 28.0f);
}

/* ── First-Person Foreground Weapon / Bow / Staff / Dual-Fist Viewmodels ──
 * Built cleanly around wrist/grip pivot (0,0,0) with bold, readable thickness
 * so tips/tops poke cleanly into view and rotate smoothly from a shoulder pivot! */
static e3d_mesh *build_fp_weapon(int style, bool active) {
    mb_t b; mb_init(&b, 140, 220);
    if (style == 0) { /* Fighter Chunky Gleaming Greatsword (origin at grip, blade along +Y!) */
        (void)active;
        /* Leather pommel + grip */
        mb_box_rgb(&b, -0.05f, -0.34f, -0.05f,  0.05f, -0.24f,  0.05f, 0xD8A838); /* Brass pommel */
        mb_box_rgb(&b, -0.04f, -0.24f, -0.04f,  0.04f,  0.06f,  0.04f, 0x6A4428); /* Wrapped hilt */
        /* Broad crimson-and-gold crossguard */
        mb_box_rgb(&b, -0.06f,  0.04f, -0.20f,  0.06f,  0.14f,  0.20f, 0xC8383C);
        mb_box_rgb(&b, -0.07f,  0.06f, -0.08f,  0.07f,  0.12f,  0.08f, 0xE8B838);
        /* Thick, meaty beveled steel blade + dark central fuller + gleaming pointed tip! */
        mb_box_rgb(&b, -0.032f, 0.14f, -0.082f, 0.032f, 0.62f,  0.082f, 0xCED8E6); /* Lower broad blade */
        mb_box_rgb(&b, -0.040f, 0.16f, -0.024f, 0.040f, 0.84f,  0.024f, 0x8A98AE); /* Central steel ridge */
        mb_box_rgb(&b, -0.028f, 0.60f, -0.070f, 0.028f, 0.96f,  0.070f, 0xE6EEF8); /* Upper bright blade */
        mb_box_rgb(&b, -0.022f, 0.94f, -0.046f, 0.022f, 1.08f,  0.046f, 0xF4F9FF); /* Tapered gleam */
        mb_cone_t(&b, 0.0f, 1.06f, 0.0f, 0.052f, 1.24f, 4, 248, 252, 255, 0);       /* Sharp gleaming tip! */
    } else if (style == 1) { /* Archmage Chunky Sapphire Crystal Staff (tip pokes into view!) */
        (void)active;
        mb_prism_t(&b, 0.0f, -0.34f, 0.0f, 0.058f, 0.064f, 0.78f, 6, 114, 78, 46, 0, 64, 64, false, false);
        mb_box_rgb(&b, -0.09f, 0.72f, -0.09f, 0.09f, 0.84f, 0.09f, 0xE8B838); /* Ornate gold collar */
        mb_box_rgb(&b, -0.12f, 0.82f, -0.04f, 0.12f, 0.94f, 0.04f, 0xD8A42E); /* Gold prongs */
        mb_cone_t(&b, 0.0f, 0.84f, 0.0f, 0.16f, 1.24f, 6, 108, 238, 255, 0);  /* Radiant sapphire crystal spire! */
    } else if (style == 2) { /* Priestess Chunky Golden Sun-Cross Staff */
        (void)active;
        mb_prism_t(&b, 0.0f, -0.34f, 0.0f, 0.056f, 0.062f, 0.82f, 6, 122, 82, 48, 0, 64, 64, false, false);
        mb_box_rgb(&b, -0.06f, 0.76f, -0.28f, 0.06f, 0.90f, 0.28f, 0xF0C240); /* Bold horizontal gold bar */
        mb_box_rgb(&b, -0.06f, 0.62f, -0.07f, 0.06f, 1.16f, 0.07f, 0xF8D258); /* Tall sun-cross vertical */
        mb_cone_t(&b, 0.0f, 1.12f, 0.0f, 0.11f, 1.28f, 6, 255, 248, 172, 0);  /* Sunburst finial! */
    } else if (style == 3) {
        if (!active) {
            /* Paladin Chunky Golden-Hilted Broadsword */
            mb_box_rgb(&b, -0.05f, -0.32f, -0.05f,  0.05f, -0.22f,  0.05f, 0xF0C240);
            mb_box_rgb(&b, -0.04f, -0.22f, -0.04f,  0.04f,  0.06f,  0.04f, 0x2E508C);
            mb_box_rgb(&b, -0.06f,  0.04f, -0.19f,  0.06f,  0.14f,  0.19f, 0xF0C240);
            mb_box_rgb(&b, -0.032f, 0.14f, -0.076f, 0.032f, 0.92f,  0.076f, 0xDCE6F4);
            mb_box_rgb(&b, -0.040f, 0.16f, -0.022f, 0.040f, 0.82f,  0.022f, 0xF0C240); /* Gold holy fuller! */
            mb_cone_t(&b, 0.0f, 0.92f, 0.0f, 0.056f, 1.14f, 4, 248, 252, 255, 0);
        } else {
            /* Paladin Off-Hand Kite Shield Edge (peeks cleanly in lower-left!) */
            mb_chamfer_box_t(&b, -0.05f, -0.36f, -0.24f, 0.05f, 0.34f, 0.24f, 0.04f, 52, 94, 164, 0, 64, 64, false);
            mb_box_rgb(&b, -0.06f, -0.26f, -0.16f, 0.06f, 0.26f, 0.16f, 0xE8B838);
            mb_box_rgb(&b, -0.07f, -0.20f, -0.11f, 0.07f, 0.20f, 0.11f, 0x3B66A8);
        }
    } else if (style == 4) { /* Gadgeteer Chunky Brass Wrench-Blaster (jaw pokes up-forward!) */
        (void)active;
        mb_box_rgb(&b, -0.05f, -0.24f, -0.05f,  0.05f, 0.14f,  0.05f, 0x6E4C2E); /* Grip */
        mb_box_rgb(&b, -0.07f,  0.10f, -0.08f,  0.54f, 0.26f,  0.08f, 0x98A4B2); /* Heavy steel barrel */
        mb_box_rgb(&b,  0.34f,  0.04f, -0.12f,  0.64f, 0.34f,  0.12f, 0xD89A34); /* Brass wrench jaw */
        mb_box_rgb(&b,  0.56f,  0.12f, -0.07f,  0.72f, 0.28f,  0.07f, 0x70E8FF); /* Glowing plasma core tip */
    } else if (style == 5) { /* Ranger Chunky Curved Recurve Bow + Bowstring + Feathered Arrow! */
        (void)active;
        mb_box_rgb(&b,  0.18f, -0.22f, -0.06f,  0.32f,  0.26f,  0.06f, 0x8E5E30); /* Bow riser */
        mb_box_rgb(&b,  0.04f,  0.24f, -0.05f,  0.24f,  0.76f,  0.05f, 0xB88044); /* Upper recurve limb */
        mb_box_rgb(&b,  0.04f, -0.66f, -0.05f,  0.24f, -0.20f,  0.05f, 0xB88044); /* Lower recurve limb */
        mb_box_rgb(&b,  0.03f, -0.62f, -0.02f,  0.07f,  0.72f,  0.02f, 0xF4F0E4); /* Taut white bowstring */
        mb_box_rgb(&b, -0.04f,  0.02f, -0.035f, 0.84f,  0.10f,  0.035f, 0xECF4FF);/* Nocked arrow shaft */
        mb_box_rgb(&b, -0.12f, -0.02f, -0.055f, 0.06f,  0.14f,  0.055f, 0x62E884);/* Emerald fletching */
        mb_cone_t(&b, 0.86f, 0.06f, 0.0f, 0.075f, 0.22f, 4, 240, 248, 255, 0);     /* Steel broadhead */
    } else if (style == 6) { /* Boxer / Martial Chunky Taped Fist & Forearm (bobbing twin guard!) */
        (void)active;
        mb_box_rgb(&b, -0.34f, -0.14f, -0.085f, 0.02f,  0.04f,  0.085f, 0xEAB892); /* Forearm */
        mb_box_rgb(&b, -0.06f, -0.15f, -0.095f, 0.08f,  0.06f,  0.095f, 0xF0EDE6); /* White wrist wrap */
        mb_chamfer_box_t(&b, 0.02f, -0.16f, -0.15f, 0.34f, 0.16f, 0.15f, 0.055f, 214, 46, 54, 0, 64, 64, false); /* Padded fist */
        mb_box_rgb(&b, 0.10f, 0.10f, -0.12f, 0.30f, 0.18f, 0.12f, 0xF46E74); /* Knuckle highlight */
    } else { /* Witch (style == 7) Enchanted Sapphire-Gold Arcane Wand! */
        (void)active;
        mb_prism_t(&b, 0.0f, -0.34f, 0.0f, 0.044f, 0.048f, 0.78f, 6, 54, 42, 74, 0, 64, 64, false, false);
        mb_box_rgb(&b, -0.075f, 0.30f, -0.075f, 0.075f, 0.38f, 0.075f, 0xF0C240); /* Gold grip ring */
        mb_box_rgb(&b, -0.095f, 0.72f, -0.095f, 0.095f, 0.84f, 0.095f, 0xF4C848); /* Ornate gold star collar */
        mb_box_rgb(&b, -0.16f,  0.84f, -0.04f,  0.16f,  0.96f, 0.04f,  0x2E58B8); /* Royal sapphire wing-guard */
        mb_box_rgb(&b, -0.04f,  0.84f, -0.16f,  0.04f,  0.96f, 0.16f,  0x2E58B8); /* Cross wing-guard */
        mb_cone_t(&b, 0.0f, 0.88f, 0.0f, 0.15f, 1.28f, 6, 118, 214, 255, 0);      /* Radiant witch crystal spire! */
    }
    return mb_finish(&b, 25.0f);
}

/* ── 8 Class-Unique 24x24 Full-Color RGB565 Animated Magic & Slash Sprites! ── */
static void gen_magic_sprites(void) {
    const int S = 24;
    const float C = 11.5f;
    for (int cls = 0; cls < 8; cls++) {
        for (int fr = 0; fr < 2; fr++) {
            uint16_t *px = s_magic_px[cls][fr];
            memset(px, 0, S * S * sizeof(uint16_t));
            for (int y = 0; y < S; y++) {
                for (int x = 0; x < S; x++) {
                    float dx = (float)x - C, dy = (float)y - C;
                    float r = sqrtf(dx * dx + dy * dy);
                    float ang = atan2f(dy, dx);
                    uint16_t col = 0;

                    if (cls == 0) {
                        /* Fighter: Sweeping Steel-Cyan Crescent Slash Wave! */
                        float off = fr ? 2.2f : -1.2f;
                        float d1 = sqrtf((dx - off) * (dx - off) + dy * dy);
                        float d2 = sqrtf((dx - off + 3.2f) * (dx - off + 3.2f) + dy * dy);
                        if (d1 < 10.2f && d1 > 5.8f && d2 > 7.8f && dx > -4.0f) {
                            col = (d1 > 8.4f) ? sp_rgb565(245, 252, 255) : sp_rgb565(118, 220, 255);
                        }
                    } else if (cls == 1) {
                        /* Archmage: Spinning 4-Arm Sapphire-Violet Arcane Star Vortex! */
                        float a = ang + (fr ? 0.7854f : 0.0f);
                        float star = fabsf(cosf(2.0f * a));
                        float lim = 4.2f + 6.8f * star * star;
                        if (r < 3.6f) col = sp_rgb565(232, 252, 255);
                        else if (r < lim) col = (r < lim * 0.68f) ? sp_rgb565(88, 198, 255) : sp_rgb565(142, 92, 248);
                    } else if (cls == 2) {
                        /* Priestess: Radiant Golden Sun-Cross + Luminous Halo Ring! */
                        float ax = fabsf(dx), ay = fabsf(dy);
                        float armw = fr ? 2.4f : 1.8f;
                        bool cross = ((ax < armw && ay < 10.5f) || (ay < armw && ax < 10.5f));
                        bool ring  = (r > 5.8f && r < (fr ? 8.2f : 7.5f));
                        if (r < 3.2f) col = sp_rgb565(255, 255, 232);
                        else if (cross) col = sp_rgb565(255, 224, 92);
                        else if (ring)  col = sp_rgb565(255, 192, 64);
                    } else if (cls == 3) {
                        /* Paladin: Gilded Aegis Shield-Wave Starburst! */
                        float manh = fabsf(dx) + fabsf(dy);
                        float lim = fr ? 11.2f : 9.6f;
                        if (manh < 4.5f) col = sp_rgb565(255, 250, 212);
                        else if (manh < lim && manh > lim - 3.6f) col = sp_rgb565(255, 206, 68);
                        else if (manh < lim - 3.6f) col = sp_rgb565(76, 162, 244);
                    } else if (cls == 4) {
                        /* Gadgeteer: Spinning 8-Tooth Brass Steampunk Cog + Cyan Plasma Core! */
                        float a = ang + (fr ? 0.3927f : 0.0f);
                        float tooth = (cosf(8.0f * a) > 0.0f) ? 10.4f : 8.0f;
                        if (r < 3.4f) col = sp_rgb565(132, 248, 255);
                        else if (r < 5.2f) col = sp_rgb565(255, 236, 128);
                        else if (r < tooth) col = sp_rgb565(224, 152, 48);
                    } else if (cls == 5) {
                        /* Ranger: Emerald-White Swirling Wind-Gale Crest! */
                        float swirl = sinf(r * 0.85f - ang * 2.0f + (fr ? 1.57f : 0.0f));
                        if (r < 3.0f) col = sp_rgb565(232, 255, 236);
                        else if (r < 9.8f && swirl > 0.22f) col = (r < 6.4f) ? sp_rgb565(120, 248, 156) : sp_rgb565(72, 204, 126);
                    } else if (cls == 6) {
                        /* Boxer: Explosive 8-Spike Crimson-Gold Sonic Punch Star! */
                        float a = ang + (fr ? 0.3927f : 0.0f);
                        float spk = fabsf(cosf(4.0f * a));
                        float lim = 4.5f + 6.8f * spk * spk;
                        if (r < 3.8f) col = sp_rgb565(255, 252, 212);
                        else if (r < lim * 0.72f) col = sp_rgb565(255, 204, 58);
                        else if (r < lim) col = sp_rgb565(232, 64, 58);
                    } else {
                        /* Witch: Spinning 5-Point Sapphire-Gold Arcane Starbolt! */
                        float a = ang + (fr ? 0.6283f : 0.0f);
                        float spk = fabsf(cosf(2.5f * a));
                        float lim = 4.0f + 7.2f * spk * spk;
                        if (r < 3.4f) col = sp_rgb565(255, 248, 186);
                        else if (r < lim * 0.68f) col = sp_rgb565(118, 210, 255);
                        else if (r < lim) col = sp_rgb565(52, 92, 218);
                    }
                    px[y * S + x] = col;
                }
            }
            memset(&g_magic_spr[cls][fr], 0, sizeof(g_magic_spr[cls][fr]));
            g_magic_spr[cls][fr].w = S;
            g_magic_spr[cls][fr].h = S;
            g_magic_spr[cls][fr].format = E3D_SPRITE_RGB565;
            g_magic_spr[cls][fr].flags  = E3D_SPRITE_KEY;
            g_magic_spr[cls][fr].key    = 0x0000;
            g_magic_spr[cls][fr].pixels = px;
        }
    }
}

static e3d_mesh *build_building(float w, float h, float d, uint8_t wall_tex, uint8_t roof_tex,
                                int wr, int wg, int wb, int rr, int rg, int rb, bool awning, bool chimney) {
    mb_t b; mb_init(&b, 200, 260);
    float hw = w * 0.5f, hd = d * 0.5f;
    /* Textured Stone Foundation (skip invisible bottom face!) */
    mb_box_t(&b, -hw - 0.15f, 0.0f, -hd - 0.15f, hw + 0.15f, 0.35f, hd + 0.15f, 118, 114, 108, TEX_STONE_WALL, 128, 32, true);
    /* Textured Half-Timber / Plaster / Barn / Timber Walls */
    mb_box_t(&b, -hw, 0.35f, -hd, hw, h, hd, wr, wg, wb, wall_tex, 128, 64, true);
    /* Textured Layered Shingle Roof */
    mb_roof_t(&b, -hw - 0.35f, h - 0.05f, -hd - 0.35f, hw + 0.35f, h + 2.0f, hd + 0.35f, rr, rg, rb, roof_tex);
    /* Textured Wooden Front Door facing +z */
    mb_box_t(&b, -0.75f, 0.35f, hd, 0.75f, 2.35f, hd + 0.14f, 92, 58, 34, TEX_WOOD_FLOOR, 64, 64, true);
    /* Warm mullioned windows (daytime glass -> cozy amber glow at dusk/night!) */
    mb_box_t(&b, -hw + 0.6f, 1.2f, hd, -hw + 1.8f, 2.2f, hd + 0.12f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
    mb_box_t(&b,  hw - 1.8f, 1.2f, hd,  hw - 0.6f, 2.2f, hd + 0.12f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
    if (awning) {
        mb_box_t(&b, -hw + 0.3f, 2.35f, hd, hw - 0.3f, 2.65f, hd + 1.15f, 210, 74, 54, TEX_ROOF_RED, 128, 32, false);
    }
    if (chimney) {
        mb_box_t(&b, hw - 1.3f, h + 0.4f, -hd + 0.5f, hw - 0.5f, h + 2.6f, -hd + 1.3f, 112, 86, 78, TEX_STONE_WALL, 32, 64, true);
    }
    return mb_finish(&b, 20.0f);
}

static e3d_mesh *build_skeleton(float scale, int mode) {
    /* mode: 0=sword, 1=archer, 2=mage, 3=big_bonequake */
    mb_t b; mb_init(&b, 160, 220);
    int br = 228, bg = 224, bb = 208;
    if (mode == 3) { br = 236; bg = 214; bb = 178; }
    /* Legs */
    mb_box(&b, -0.10f*scale, 0.0f, -0.22f*scale, 0.10f*scale, 0.70f*scale, -0.06f*scale, br, bg, bb);
    mb_box(&b, -0.10f*scale, 0.0f,  0.06f*scale, 0.10f*scale, 0.70f*scale,  0.22f*scale, br, bg, bb);
    /* Ribcage */
    mb_box(&b, -0.18f*scale, 0.70f*scale, -0.26f*scale, 0.18f*scale, 1.38f*scale, 0.26f*scale, br, bg, bb);
    /* Skull */
    mb_box(&b, -0.22f*scale, 1.42f*scale, -0.22f*scale, 0.22f*scale, 1.88f*scale, 0.22f*scale, 242, 238, 226);
    /* Glowing eyes */
    int er = (mode == 2) ? 90 : 255, eg = (mode == 2) ? 170 : 64, eb = (mode == 2) ? 255 : 44;
    mb_box(&b, 0.20f*scale, 1.60f*scale, -0.14f*scale, 0.25f*scale, 1.70f*scale, -0.04f*scale, er, eg, eb);
    mb_box(&b, 0.20f*scale, 1.60f*scale,  0.04f*scale, 0.25f*scale, 1.70f*scale,  0.14f*scale, er, eg, eb);
    /* Arms */
    mb_box(&b, -0.08f*scale, 0.82f*scale, -0.40f*scale, 0.12f*scale, 1.32f*scale, -0.26f*scale, br, bg, bb);
    mb_box(&b, -0.08f*scale, 0.82f*scale,  0.26f*scale, 0.12f*scale, 1.32f*scale,  0.40f*scale, br, bg, bb);

    if (mode == 0) { /* Sword */
        mb_box(&b, 0.14f*scale, 0.90f*scale, 0.30f*scale, 0.32f*scale, 1.80f*scale, 0.40f*scale, 196, 206, 218);
    } else if (mode == 1) { /* Bow */
        mb_box(&b, 0.22f*scale, 0.65f*scale, 0.24f*scale, 0.36f*scale, 1.65f*scale, 0.36f*scale, 148, 96, 52);
    } else if (mode == 2) { /* Mage staff + robe trim */
        mb_box(&b, -0.22f*scale, 0.55f*scale, -0.30f*scale, 0.22f*scale, 1.32f*scale, 0.30f*scale, 74, 44, 124);
        mb_box(&b, 0.18f*scale, 0.20f*scale, 0.32f*scale, 0.28f*scale, 1.92f*scale, 0.42f*scale, 120, 78, 42);
        mb_box(&b, 0.14f*scale, 1.92f*scale, 0.26f*scale, 0.34f*scale, 2.18f*scale, 0.48f*scale, 110, 215, 255);
    } else { /* Big Bone-Quake hammer + crown */
        mb_box(&b, -0.24f*scale, 1.88f*scale, -0.24f*scale, 0.24f*scale, 2.08f*scale, 0.24f*scale, 224, 178, 48);
        mb_box(&b, 0.18f*scale, 0.60f*scale, 0.32f*scale, 0.30f*scale, 1.90f*scale, 0.44f*scale, 112, 74, 42);
        mb_box(&b, 0.06f*scale, 1.68f*scale, 0.14f*scale, 0.44f*scale, 2.12f*scale, 0.62f*scale, 148, 152, 166);
    }
    return mb_finish(&b, 30.0f);
}

static e3d_mesh *build_dark_knight(float scale, int mode) {
    /* mode: 0=sword, 1=xbow, 2=captain, 3=lancer_idle, 4=lancer_charge */
    mb_t b; mb_init(&b, 190, 260);
    int ar = 48, ag = 50, ab = 64;
    int tr = (mode >= 2) ? 196 : 138, tg = (mode >= 2) ? 46 : 48, tb = 54;
    /* Greaves */
    mb_box(&b, -0.20f*scale, 0.0f, -0.26f*scale, 0.20f*scale, 0.72f*scale, -0.04f*scale, ar, ag, ab);
    mb_box(&b, -0.20f*scale, 0.0f,  0.04f*scale, 0.20f*scale, 0.72f*scale,  0.26f*scale, ar, ag, ab);
    /* Plate Armor Torso */
    mb_box(&b, -0.30f*scale, 0.72f*scale, -0.36f*scale, 0.30f*scale, 1.52f*scale, 0.36f*scale, ar, ag, ab);
    /* Crimson Cape / Tabard */
    mb_box(&b, -0.36f*scale, 0.35f*scale, -0.30f*scale, -0.28f*scale, 1.48f*scale, 0.30f*scale, tr, tg, tb);
    /* Pauldrons */
    mb_box(&b, -0.32f*scale, 1.24f*scale, -0.52f*scale, 0.32f*scale, 1.58f*scale, -0.30f*scale, 76, 78, 96);
    mb_box(&b, -0.32f*scale, 1.24f*scale,  0.30f*scale, 0.32f*scale, 1.58f*scale,  0.52f*scale, 76, 78, 96);
    /* Great Helm + Plume */
    mb_box(&b, -0.26f*scale, 1.54f*scale, -0.26f*scale, 0.26f*scale, 2.04f*scale, 0.26f*scale, 64, 68, 84);
    mb_box(&b, 0.22f*scale, 1.72f*scale, -0.18f*scale, 0.29f*scale, 1.82f*scale, 0.18f*scale, 255, 86, 48);
    if (mode >= 2) {
        mb_box(&b, -0.16f*scale, 2.04f*scale, -0.08f*scale, 0.16f*scale, 2.42f*scale, 0.08f*scale, tr, tg, tb);
    }

    if (mode == 0 || mode == 2) { /* Broadsword + Shield */
        mb_box(&b, 0.22f*scale, 0.78f*scale, -0.56f*scale, 0.36f*scale, 1.48f*scale, -0.26f*scale, 86, 88, 108);
        mb_box(&b, 0.20f*scale, 0.88f*scale,  0.36f*scale, 0.38f*scale, 2.05f*scale,  0.48f*scale, 210, 218, 232);
    } else if (mode == 1) { /* Crossbow */
        mb_box(&b, 0.18f*scale, 1.02f*scale, 0.18f*scale, 0.88f*scale, 1.18f*scale, 0.34f*scale, 128, 84, 46);
        mb_box(&b, 0.62f*scale, 1.04f*scale, -0.24f*scale, 0.74f*scale, 1.16f*scale, 0.76f*scale, 168, 174, 188);
    } else if (mode == 3) { /* Dread Lancer Idle — towering joust pike upright */
        mb_box(&b, 0.24f*scale, 0.20f*scale, 0.38f*scale, 0.42f*scale, 3.60f*scale, 0.56f*scale, 178, 186, 204);
        mb_box(&b, 0.18f*scale, 1.02f*scale, 0.30f*scale, 0.48f*scale, 1.24f*scale, 0.64f*scale, 214, 172, 52);
    } else { /* Dread Lancer RUSHING CRUSH CHARGE — 3.0m Joust Pike dropped dead-level horizontal! */
        mb_box(&b, 0.18f*scale, 1.02f*scale, 0.26f*scale, 3.45f*scale, 1.22f*scale, 0.46f*scale, 238, 242, 255);
        mb_box(&b, 0.22f*scale, 0.94f*scale, 0.16f*scale, 0.56f*scale, 1.32f*scale, 0.56f*scale, 238, 182, 48);
        mb_box(&b, 2.85f*scale, 1.04f*scale, 0.28f*scale, 3.65f*scale, 1.20f*scale, 0.44f*scale, 255, 118, 62);
    }
    return mb_finish(&b, 25.0f);
}

void sp_meshes_init(e3d_t *e) {
    memset(&g_mesh, 0, sizeof(g_mesh));
    gen_textures(e);

    /* Characters: 8 Articulated Fantasy Hero Classes (including Pure-Quad Playable Witch!) */
    for (int i = 0; i < 8; i++) {
        if (i == CLASS_WITCH) {
            g_mesh.hero_cls[i]        = sp_build_witch_mesh(1.0f, 0);
            g_mesh.hero_walk_l[i]     = sp_build_witch_mesh(1.0f, 1);
            g_mesh.hero_walk_r[i]     = sp_build_witch_mesh(1.0f, 2);
            g_mesh.hero_unarmed[i]    = sp_build_witch_mesh(1.0f, 0);
            g_mesh.hero_unarmed_wl[i] = sp_build_witch_mesh(1.0f, 1);
            g_mesh.hero_unarmed_wr[i] = sp_build_witch_mesh(1.0f, 2);
            g_mesh.hero_swing[i]      = sp_build_witch_mesh(1.0f, 3);
            g_mesh.hero_swing2[i]     = sp_build_witch_mesh(1.0f, 4);
        } else {
            g_mesh.hero_cls[i]        = build_rpg_char(i, 0, true);
            g_mesh.hero_walk_l[i]     = build_rpg_char(i, 1, true);
            g_mesh.hero_walk_r[i]     = build_rpg_char(i, 2, true);
            g_mesh.hero_unarmed[i]    = build_rpg_char(i, 0, false);
            g_mesh.hero_unarmed_wl[i] = build_rpg_char(i, 1, false);
            g_mesh.hero_unarmed_wr[i] = build_rpg_char(i, 2, false);
            g_mesh.hero_swing[i]      = build_rpg_char(i, 3, true);
            g_mesh.hero_swing2[i]     = build_rpg_char(i, 4, true);
        }
        g_mesh.fp_weapon[i]       = build_fp_weapon(i, false);
        g_mesh.fp_weapon_act[i]   = build_fp_weapon(i, true);
    }
    for (int i = 0; i < 6; i++) {
        g_mesh.npc_cls[i]    = build_rpg_char(7 + i, 0, true);
    }
    gen_magic_sprites();

    /* Village Buildings (Richly Textured Plaster, Shingles, Barn Wood & Marble!) */
    g_mesh.coffee_shop = build_building(6.4f, 3.4f, 5.2f, TEX_PLASTER_CREAM, TEX_ROOF_BROWN, 214, 184, 146, 118, 68, 42, true, true);
    g_mesh.gen_shop    = build_building(6.4f, 3.4f, 5.2f, TEX_PLASTER_CREAM, TEX_ROOF_BLUE,  198, 188, 166, 56, 114, 158, true, false);
    g_mesh.inn_ext     = build_building(8.0f, 4.4f, 6.2f, TEX_PLASTER_CREAM, TEX_ROOF_RED,   206, 174, 138, 152, 58, 48, false, true);
    g_mesh.barn        = build_building(6.4f, 3.8f, 5.4f, TEX_BARN_RED,      TEX_ROOF_BROWN, 168, 56, 48, 92, 74, 62, false, false);
    g_mesh.shed        = build_building(3.8f, 2.6f, 3.4f, TEX_TIMBER_WALL,   TEX_ROOF_BROWN, 148, 108, 68, 102, 78, 52, false, false);
    /* Island Village House Style 1: Half-Timber Cream Plaster + Mossy Green Shingle Roof Cottage */
    g_mesh.cottage     = build_building(5.2f, 3.0f, 4.6f, TEX_PLASTER_CREAM, TEX_ROOF_GREEN, 214, 208, 194, 74, 118, 86, false, true);

    /* Island Village House Style 2: Whitewashed Coastal Villa (Veranda Porch, Sky-Blue Shutters & Ocean Roof!) */
    {
        mb_t b; mb_init(&b, 260, 360);
        /* Elevated Stone & Driftwood Porch Foundation extending forward (+Z) */
        mb_box_t(&b, -3.05f, 0.0f, -2.55f, 3.05f, 0.42f, 3.45f, 134, 138, 144, TEX_STONE_WALL, 160, 32, true);
        mb_box_t(&b, -2.95f, 0.38f, 2.25f, 2.95f, 0.48f, 3.40f, 152, 118, 82, TEX_WOOD_FLOOR, 128, 32, false);
        /* Crisp Whitewashed Coastal Stucco Walls */
        mb_box_t(&b, -2.85f, 0.42f, -2.35f, 2.85f, 3.35f, 2.25f, 236, 238, 234, TEX_WHITEWASH, 128, 64, true);
        /* Ocean-Blue Shingled Roof overhanging the front veranda! */
        mb_roof_t(&b, -3.25f, 3.30f, -2.75f, 3.25f, 5.25f, 2.65f, 62, 138, 196, TEX_ROOF_BLUE);
        /* Sloped Front Porch Canopy + 4 Timber Veranda Posts */
        mb_box_t(&b, -3.15f, 2.85f, 2.25f, 3.15f, 3.15f, 3.65f, 58, 128, 186, TEX_ROOF_BLUE, 128, 32, false);
        static const float px_p[4] = { -2.75f, -1.15f, 1.15f, 2.75f };
        for (int i = 0; i < 4; i++) {
            mb_prism_t(&b, px_p[i], 0.46f, 3.22f, 0.13f, 0.12f, 2.88f, 6, 224, 228, 232, TEX_WHITEWASH, 16, 64, true, true);
        }
        /* Porch Railings left & right of front steps */
        mb_box(&b, -2.75f, 1.05f, 3.16f, -1.15f, 1.20f, 3.28f, 198, 212, 224);
        mb_box(&b,  1.15f, 1.05f, 3.16f,  2.75f, 1.20f, 3.28f, 198, 212, 224);
        /* Painted Sea-Blue Front Door + Warm Mullioned Windows w/ Sky-Blue Shutters & Flowerboxes! */
        mb_box_t(&b, -0.72f, 0.42f, 2.25f, 0.72f, 2.40f, 2.40f, 52, 112, 168, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box_t(&b, -2.25f, 1.32f, 2.25f, -1.25f, 2.28f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box(&b, -2.52f, 1.30f, 2.25f, -2.26f, 2.30f, 2.40f, 66, 134, 188); /* Left shutter */
        mb_box(&b, -1.24f, 1.30f, 2.25f, -0.98f, 2.30f, 2.40f, 66, 134, 188);
        mb_box_t(&b,  1.25f, 1.32f, 2.25f,  2.25f, 2.28f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box(&b,  0.98f, 1.30f, 2.25f,  1.24f, 2.30f, 2.40f, 66, 134, 188);
        mb_box(&b,  2.26f, 1.30f, 2.25f,  2.52f, 2.30f, 2.40f, 66, 134, 188);
        /* Planter flowerboxes under front windows */
        mb_box(&b, -2.35f, 1.08f, 2.28f, -1.15f, 1.32f, 2.58f, 128, 84, 50);
        mb_box(&b, -2.25f, 1.32f, 2.34f, -1.25f, 1.48f, 2.52f, 82, 164, 78);
        mb_box(&b,  1.15f, 1.08f, 2.28f,  2.35f, 1.32f, 2.58f, 128, 84, 50);
        mb_box(&b,  1.25f, 1.32f, 2.34f,  2.25f, 1.48f, 2.52f, 232, 118, 138);
        /* Side Whitewashed Chimney */
        mb_box_t(&b, 2.35f, 3.60f, -1.35f, 3.10f, 5.95f, -0.55f, 218, 222, 224, TEX_WHITEWASH, 32, 64, true);
        g_mesh.house_coastal = mb_finish(&b, 20.0f);
    }

    /* Island Village House Style 3: Stone-Base Cedar Chalet (Cobble 1st Floor + Cedar Loft + Steep Terracotta Roof + Dormer!) */
    {
        mb_t b; mb_init(&b, 260, 360);
        /* Sturdy Cobble Stone Ground Story */
        mb_box_t(&b, -2.85f, 0.0f, -2.55f, 2.85f, 2.15f, 2.55f, 140, 136, 132, TEX_STONE_WALL, 128, 64, true);
        /* Warm Cedar Log Upper Half-Story overhanging slightly */
        mb_box_t(&b, -3.00f, 2.15f, -2.68f, 3.00f, 3.55f, 2.68f, 154, 106, 62, TEX_TIMBER_WALL, 128, 48, true);
        /* Tall Steep Sun-Baked Terracotta Clay-Tile Roof */
        mb_roof_t(&b, -3.40f, 3.48f, -3.05f, 3.40f, 6.25f, 3.05f, 186, 94, 58, TEX_TERRACOTTA);
        /* Projecting Front Gable Dormer Window on Roof! */
        mb_box_t(&b, -0.95f, 3.65f, 1.55f, 0.95f, 4.95f, 2.95f, 152, 104, 62, TEX_TIMBER_WALL, 64, 48, false);
        mb_roof_t(&b, -1.15f, 4.90f, 1.45f, 1.15f, 5.65f, 3.18f, 186, 94, 58, TEX_TERRACOTTA);
        mb_box_t(&b, -0.52f, 3.92f, 2.94f, 0.52f, 4.72f, 3.06f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        /* Heavy Oak Door + Timber Porch Hood + Ground Windows */
        mb_box_t(&b, -0.78f, 0.05f, 2.55f, 0.78f, 2.12f, 2.72f, 92, 56, 32, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box_t(&b, -1.15f, 2.12f, 2.55f, 1.15f, 2.40f, 3.35f, 178, 86, 52, TEX_TERRACOTTA, 64, 32, false);
        mb_box_t(&b, -2.35f, 0.95f, 2.55f, -1.35f, 1.85f, 2.68f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.35f, 0.95f, 2.55f,  2.35f, 1.85f, 2.68f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        /* Tall Rustic Stone Side Chimney on Left Wall */
        mb_box_t(&b, -3.55f, 0.0f, -0.85f, -2.75f, 6.65f, 0.55f, 124, 120, 122, TEX_STONE_WALL, 48, 160, true);
        g_mesh.house_chalet = mb_finish(&b, 20.0f);
    }

    /* Tall 2-Story Townhome (Textured Stone Base + Half-Timber Plaster + Shingle Roof!) */
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.1f, 0.0f, -2.7f, 3.1f, 0.35f, 2.7f, 114, 112, 108, TEX_STONE_WALL, 128, 32, true);
        mb_box_t(&b, -2.9f, 0.35f, -2.5f, 2.9f, 3.1f, 2.5f, 212, 198, 174, TEX_PLASTER_CREAM, 128, 64, true);
        mb_box_t(&b, -3.1f, 3.0f, -2.65f, 3.1f, 3.25f, 2.65f, 112, 78, 48, TEX_TIMBER_WALL, 128, 16, false);
        mb_box_t(&b, -2.85f, 3.25f, -2.45f, 2.85f, 5.65f, 2.45f, 224, 214, 196, TEX_PLASTER_CREAM, 128, 64, true);
        mb_roof_t(&b, -3.25f, 5.60f, -2.85f, 3.25f, 7.65f, 2.85f, 138, 72, 54, TEX_ROOF_RED);
        mb_box_t(&b, -0.7f, 0.35f, 2.5f, 0.7f, 2.25f, 2.64f, 88, 56, 32, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box_t(&b, -2.2f, 1.2f, 2.5f, -1.2f, 2.1f, 2.62f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.2f, 1.2f, 2.5f,  2.2f, 2.1f, 2.62f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b, -2.1f, 3.9f, 2.45f, -0.9f, 4.9f, 2.58f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  0.9f, 3.9f, 2.45f,  2.1f, 4.9f, 2.58f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.townhome = mb_finish(&b, 20.0f);
    }

    /* Grand Wide Municipal / Guild Hall (Textured Marble Ashlar + Slate Roof + Clock Tower!) */
    {
        mb_t b; mb_init(&b, 260, 360);
        mb_box_t(&b, -5.4f, 0.0f, -3.8f, 5.4f, 0.55f, 3.8f, 128, 128, 136, TEX_STONE_WALL, 192, 32, true);
        mb_box_t(&b, -5.0f, 0.55f, -3.4f, 5.0f, 4.6f, 3.0f, 196, 196, 206, TEX_MARBLE_STONE, 192, 128, true);
        mb_roof_t(&b, -5.4f, 4.55f, -3.8f, 5.4f, 6.8f, 3.8f, 52, 82, 136, TEX_ROOF_BLUE);
        for (int i = 0; i < 4; i++) {
            float cx = -4.0f + (float)i * 2.66f;
            /* 6-sided fluted classical marble columns! */
            mb_prism_t(&b, cx, 0.55f, 3.32f, 0.34f, 0.30f, 4.55f, 6, 226, 224, 218, TEX_MARBLE_STONE, 32, 128, true, true);
        }
        mb_box_t(&b, -1.2f, 0.55f, 2.95f, 1.2f, 3.0f, 3.12f, 88, 52, 32, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box(&b, -0.45f, 3.3f, 3.0f, 0.45f, 4.2f, 3.16f, 232, 186, 56);
        mb_chamfer_box_t(&b, -1.4f, 5.8f, -1.4f, 1.4f, 8.6f, 1.4f, 0.32f, 184, 188, 202, TEX_MARBLE_STONE, 64, 64, true);
        mb_cone_t(&b, 0.0f, 8.6f, 0.0f, 1.75f, 10.6f, 6, 52, 82, 136, TEX_ROOF_BLUE);
        mb_box(&b, -3.0f, 1.8f, 3.0f, -2.3f, 3.8f, 3.14f, 188, 44, 52);
        mb_box(&b,  2.3f, 1.8f, 3.0f,  3.0f, 3.8f, 3.14f, 188, 44, 52);
        g_mesh.guild_hall = mb_finish(&b, 20.0f);
    }

    /* Blacksmith Forge & Works Building (Dark Stone Furnace + Wide Smoking Chimney + Anvil Sign!) */
    {
        mb_t b; mb_init(&b, 260, 360);
        mb_box_t(&b, -3.7f, 0.0f, -3.0f, 3.7f, 0.45f, 3.0f, 112, 108, 108, TEX_STONE_WALL, 160, 32, true);
        mb_box_t(&b, -3.5f, 0.45f, -2.8f, 3.5f, 3.7f, 2.8f, 134, 128, 126, TEX_STONE_WALL, 160, 96, true);
        mb_roof_t(&b, -3.9f, 3.65f, -3.2f, 3.9f, 5.75f, 3.2f, 72, 76, 86, TEX_CASTLE_WALL);
        /* Massive Exterior Stone Forge Chimney with glowing furnace firebox on left wall! */
        mb_box_t(&b, -4.4f, 0.0f, -1.6f, -3.4f, 6.8f, 1.4f, 92, 90, 96, TEX_STONE_WALL, 64, 160, true);
        mb_box(&b, -4.48f, 0.7f, -0.7f, -4.34f, 1.8f, 0.7f, 255, 136, 44); /* Glowing forge grate */
        /* Heavy Timber Double Door facing +Z + Awning + Iron Anvil Sign! */
        mb_box_t(&b, -0.95f, 0.45f, 2.80f, 0.95f, 2.55f, 2.96f, 84, 52, 30, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box_t(&b, -3.2f, 2.60f, 2.80f, 3.2f, 2.90f, 3.90f, 96, 62, 38, TEX_TIMBER_WALL, 128, 32, false);
        mb_box_t(&b, -2.6f, 1.3f, 2.80f, -1.4f, 2.2f, 2.94f, 255, 232, 186, TEX_WINDOW_WARM, 63, 63, true); /* Warm forge glow window */
        mb_box_t(&b,  1.4f, 1.3f, 2.80f,  2.6f, 2.2f, 2.94f, 255, 232, 186, TEX_WINDOW_WARM, 63, 63, true);
        /* Hanging Iron Anvil Emblem above Forge doorway */
        mb_box(&b, -0.65f, 3.05f, 2.88f, 0.65f, 3.45f, 3.12f, 58, 62, 74);
        mb_box(&b, -0.35f, 2.85f, 2.90f, 0.35f, 3.08f, 3.10f, 58, 62, 74);
        g_mesh.forge = mb_finish(&b, 20.0f);
    }

    /* Starter Weapons Barrel (Iron-banded oak barrel bristling with free 0G starter blades & staves!) */
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 0.44f, 0.48f, 0.96f, 8, 138, 92, 52, TEX_TIMBER_WALL, 64, 64, true, false);
        mb_prism_t(&b, 0.0f, 0.16f, 0.0f, 0.48f, 0.48f, 0.25f, 8, 62, 66, 76, 0, 32, 32, true, true);
        mb_prism_t(&b, 0.0f, 0.72f, 0.0f, 0.50f, 0.50f, 0.81f, 8, 62, 66, 76, 0, 32, 32, true, true);
        /* Sticking-out Starter Steel Blade + Crossguard + Wooden Staff + Practice Axe! */
        mb_box(&b, -0.18f, 0.88f, -0.06f, -0.06f, 1.72f, 0.06f, 206, 214, 228);
        mb_box(&b, -0.28f, 1.38f, -0.08f,  0.04f, 1.46f, 0.08f, 214, 174, 62);
        mb_box(&b,  0.10f, 0.88f, -0.14f,  0.22f, 1.88f, -0.02f, 148, 102, 56);
        mb_box(&b,  0.04f, 0.88f,  0.12f,  0.18f, 1.62f,  0.24f, 188, 198, 212);
        g_mesh.barrel_weap = mb_finish(&b, 25.0f);
    }

    /* Starter Wearables Barrel (Iron-banded oak barrel holding free 0G tunics, caps & wooden shields!) */
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 0.44f, 0.48f, 0.96f, 8, 138, 92, 52, TEX_TIMBER_WALL, 64, 64, true, false);
        mb_prism_t(&b, 0.0f, 0.16f, 0.0f, 0.48f, 0.48f, 0.25f, 8, 62, 66, 76, 0, 32, 32, true, true);
        mb_prism_t(&b, 0.0f, 0.72f, 0.0f, 0.50f, 0.50f, 0.81f, 8, 62, 66, 76, 0, 32, 32, true, true);
        /* Folded Blue/Tan Starter Tunic + Leather Cap + Round Wooden Buckler sticking out! */
        mb_box(&b, -0.34f, 0.88f, -0.26f, 0.18f, 1.24f, 0.22f, 68, 118, 178);
        mb_box(&b,  0.04f, 0.92f, -0.20f, 0.42f, 1.54f, 0.28f, 164, 116, 68);
        mb_box(&b,  0.16f, 1.12f, -0.04f, 0.46f, 1.34f, 0.12f, 224, 192, 74); /* Shield boss */
        g_mesh.barrel_armor = mb_finish(&b, 25.0f);
    }

    /* Blacksmith Iron Anvil on Oak Stump + Quench Bucket */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 0.48f, 0.44f, 0.62f, 8, 122, 82, 46, TEX_BARK, 48, 48, true, false);
        mb_box(&b, -0.34f, 0.62f, -0.22f, 0.34f, 0.84f, 0.22f, 54, 58, 68);
        mb_box(&b, -0.58f, 0.84f, -0.26f, 0.46f, 1.12f, 0.26f, 76, 82, 96); /* Anvil top */
        mb_box(&b,  0.46f, 0.90f, -0.14f, 0.82f, 1.08f, 0.14f, 84, 90, 106); /* Anvil horn */
        /* Quench tub with water beside stump */
        mb_prism_t(&b, -0.82f, 0.0f, 0.30f, 0.30f, 0.34f, 0.56f, 6, 126, 86, 48, TEX_TIMBER_WALL, 32, 32, true, false);
        mb_box(&b, -1.04f, 0.50f, 0.08f, -0.60f, 0.57f, 0.52f, 54, 152, 222);
        g_mesh.anvil = mb_finish(&b, 25.0f);
    }

    /* Transparent Open-Work 3D Cuttable Spider Web (True razor-thin angled silk ribbons spanning 7.6m corridor!) */
    {
        mb_t b; mb_init(&b, 320, 260);
        const float w_r = 3.82f, h_r = 1.65f, h_mid = 1.68f, th = 0.048f;
        /* Helper macro to emit one razor-thin angled silk ribbon quad in Z=0 plane (genuinely see-through!) */
        #define WEB_STRAND(X0, Y0, X1, Y1, RR, GG, BB) do { \
            float _dx = (X1) - (X0), _dy = (Y1) - (Y0); \
            float _ln = sqrtf(_dx * _dx + _dy * _dy); \
            if (_ln > 0.01f) { \
                float _px = -(_dy / _ln) * th, _py = (_dx / _ln) * th; \
                int _v0 = mb_v(&b, (X0) - _px, (Y0) - _py, 0.0f); \
                int _v1 = mb_v(&b, (X1) - _px, (Y1) - _py, 0.0f); \
                int _v2 = mb_v(&b, (X1) + _px, (Y1) + _py, 0.0f); \
                int _v3 = mb_v(&b, (X0) + _px, (Y0) + _py, 0.0f); \
                mb_quad_t(&b, _v0, _v1, _v2, _v3, (RR), (GG), (BB), 0, 0, 0); \
            } \
        } while (0)
        /* 8 Radial Anchor Spokes from hub to cave walls/floor/ceiling */
        for (int s = 0; s < 8; s++) {
            float a = (float)s * (3.1415926f * 0.25f);
            float sx = cosf(a) * w_r, sy = sinf(a) * h_r;
            WEB_STRAND(0.0f, h_mid, sx, h_mid + sy, 228, 236, 244);
        }
        /* 4 Concentric Octagonal Silk Rings with wide transparent gaps between threads! */
        static const float r_sc[4] = { 0.24f, 0.48f, 0.72f, 0.94f };
        for (int ri = 0; ri < 4; ri++) {
            float rr = r_sc[ri];
            for (int s = 0; s < 8; s++) {
                float a0 = (float)s * (3.1415926f * 0.25f);
                float a1 = (float)(s + 1) * (3.1415926f * 0.25f);
                float x0 = cosf(a0) * w_r * rr, y0 = h_mid + sinf(a0) * h_r * rr;
                float x1 = cosf(a1) * w_r * rr, y1 = h_mid + sinf(a1) * h_r * rr;
                WEB_STRAND(x0, y0, x1, y1, 238, 244, 252);
            }
        }
        #undef WEB_STRAND
        g_mesh.spider_web = mb_finish(&b, 20.0f);
    }

    /* Dropped Enemy Loot Pouch (Cinched leather drawstring pouch with golden tie & gleam!) */
    {
        mb_t b; mb_init(&b, 100, 140);
        mb_prism_t(&b, 0.0f, 0.02f, 0.0f, 0.34f, 0.28f, 0.46f, 6, 154, 104, 58, 0, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.44f, 0.0f, 0.16f, 0.26f, 0.62f, 6, 174, 122, 72, 0, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.42f, 0.0f, 0.22f, 0.22f, 0.49f, 6, 248, 208, 68, 0, 32, 32, true, true); /* Gold drawstring */
        mb_box(&b, -0.06f, 0.58f, -0.06f, 0.06f, 0.72f, 0.06f, 255, 236, 112); /* Coin glint */
        g_mesh.loot_pouch = mb_finish(&b, 25.0f);
    }

    /* Dark Souls Death Corpse Pack (Glowing Golden-Cyan Adventurer Satchel + Planted Sword Marker!) */
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_prism_t(&b, 0.0f, 0.02f, 0.0f, 0.46f, 0.38f, 0.56f, 6, 134, 86, 48, 0, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.52f, 0.0f, 0.26f, 0.26f, 0.62f, 6, 110, 244, 255, 0, 32, 32, true, true); /* Spirit ring */
        /* Planted Ghostly Sword Marker standing upright in the bundle! */
        mb_box(&b, -0.07f, 0.40f, -0.07f, 0.07f, 1.78f, 0.07f, 214, 242, 255);
        mb_box(&b, -0.34f, 1.38f, -0.09f, 0.34f, 1.48f, 0.09f, 252, 216, 78);
        mb_box(&b, -0.09f, 1.76f, -0.09f, 0.09f, 1.98f, 0.09f, 120, 248, 255); /* Beacon pommel */
        g_mesh.death_pack = mb_finish(&b, 20.0f);
    }

    /* World Item Pickups: Steaming Coffee Cup & Glowing Health Potion */
    {
        mb_t b; mb_init(&b, 48, 64);
        mb_box(&b, -0.28f, 0.10f, -0.28f, 0.28f, 0.72f, 0.28f, 244, 240, 232);
        mb_box(&b, -0.22f, 0.72f, -0.22f, 0.22f, 0.80f, 0.22f, 96, 56, 32);
        mb_box(&b,  0.26f, 0.24f, -0.08f, 0.44f, 0.58f, 0.08f, 244, 240, 232);
        g_mesh.item_coffee = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 48, 64);
        mb_box(&b, -0.26f, 0.10f, -0.26f, 0.26f, 0.62f, 0.26f, 224, 56, 72);
        mb_box(&b, -0.12f, 0.62f, -0.12f, 0.12f, 0.84f, 0.12f, 214, 226, 240);
        mb_box(&b, -0.14f, 0.84f, -0.14f, 0.14f, 0.94f, 0.14f, 148, 102, 58);
        g_mesh.item_potion = mb_finish(&b, 20.0f);
    }

    /* Mission Kiosk (textured timber booth + slate shingle canopy + quest board) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box_t(&b, -2.2f, 0.0f, -1.6f, 2.2f, 0.35f, 1.6f, 138, 102, 64, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box_t(&b, -2.0f, 0.35f, -1.4f, -1.7f, 3.0f, -1.1f, 108, 72, 42, TEX_BARK, 32, 64, true);
        mb_box_t(&b,  1.7f, 0.35f, -1.4f,  2.0f, 3.0f, -1.1f, 108, 72, 42, TEX_BARK, 32, 64, true);
        mb_box_t(&b, -2.0f, 0.35f,  1.1f, -1.7f, 3.0f,  1.4f, 108, 72, 42, TEX_BARK, 32, 64, true);
        mb_box_t(&b,  1.7f, 0.35f,  1.1f,  2.0f, 3.0f,  1.4f, 108, 72, 42, TEX_BARK, 32, 64, true);
        mb_roof_t(&b, -2.5f, 2.95f, -1.9f, 2.5f, 4.1f, 1.9f, 46, 116, 198, TEX_ROOF_BLUE);
        mb_box_t(&b, -1.55f, 1.1f, -1.1f, 1.55f, 2.55f, -0.82f, 255, 255, 255, TEX_NOTICE_BOARD, 63, 63, false);
        g_mesh.kiosk = mb_finish(&b, 20.0f);
    }

    /* Coffee Table + 4 Chairs + Cups */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box(&b, -0.85f, 0.72f, -0.85f, 0.85f, 0.86f, 0.85f, 152, 104, 62);
        mb_box(&b, -0.15f, 0.0f, -0.15f, 0.15f, 0.72f, 0.15f, 112, 74, 42);
        /* 2 Coffee mugs on table */
        mb_box(&b, -0.35f, 0.86f, -0.25f, -0.15f, 1.06f, -0.05f, 244, 240, 232);
        mb_box(&b,  0.15f, 0.86f,  0.10f,  0.35f, 1.06f,  0.30f, 244, 240, 232);
        /* 4 Stools/chairs */
        mb_box(&b, -1.45f, 0.0f, -0.25f, -0.95f, 0.52f, 0.25f, 128, 86, 48);
        mb_box(&b,  0.95f, 0.0f, -0.25f,  1.45f, 0.52f, 0.25f, 128, 86, 48);
        mb_box(&b, -0.25f, 0.0f, -1.45f,  0.25f, 0.52f, -0.95f, 128, 86, 48);
        mb_box(&b, -0.25f, 0.0f,  0.95f,  0.25f, 0.52f,  1.45f, 128, 86, 48);
        g_mesh.coffee_table = mb_finish(&b, 20.0f);
    }

    /* Farm Crop Plot */
    {
        mb_t b; mb_init(&b, 120, 160);
        mb_box(&b, -1.8f, 0.0f, -1.2f, 1.8f, 0.16f, 1.2f, 102, 72, 46);
        for (int i = -1; i <= 1; i++) {
            float rx = (float)i * 1.1f;
            mb_box(&b, rx - 0.35f, 0.16f, -0.95f, rx + 0.35f, 0.72f, 0.95f, 78, 158, 66);
            mb_box(&b, rx - 0.20f, 0.65f, -0.60f, rx + 0.20f, 0.95f, -0.20f, 236, 178, 48);
            mb_box(&b, rx - 0.20f, 0.65f,  0.20f, rx + 0.20f, 0.95f,  0.60f, 236, 178, 48);
        }
        g_mesh.crop_plot = mb_finish(&b, 25.0f);
    }

    /* Practice Dummy */
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_box(&b, -0.10f, 0.0f, -0.10f, 0.10f, 1.65f, 0.10f, 118, 82, 46);
        mb_box(&b, -0.26f, 0.78f, -0.26f, 0.26f, 1.48f, 0.26f, 214, 184, 118);
        mb_box(&b, -0.10f, 1.18f, -0.68f, 0.10f, 1.34f, 0.68f, 138, 96, 52);
        mb_box(&b, -0.20f, 1.50f, -0.20f, 0.20f, 1.88f, 0.20f, 224, 198, 136);
        g_mesh.dummy = mb_finish(&b, 25.0f);
    }

    /* Obstacle Navigation Box */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -1.1f, 0.0f, -1.1f, 1.1f, 1.25f, 1.1f, 168, 124, 72);
        mb_box(&b, -1.15f, 0.55f, -1.15f, 1.15f, 0.72f, 1.15f, 116, 82, 44);
        g_mesh.obstacle_box = mb_finish(&b, 20.0f);
    }

    /* Cozy Bed (for 4-Bed Harbor Inn!) */
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_box(&b, -0.85f, 0.0f, -1.25f, 0.85f, 0.42f, 1.25f, 122, 82, 48);
        mb_box(&b, -0.88f, 0.0f, -1.30f, 0.88f, 1.15f, -1.12f, 108, 70, 38);
        mb_box(&b, -0.78f, 0.42f, -1.10f, 0.78f, 0.66f, 1.15f, 240, 238, 232);
        mb_box(&b, -0.76f, 0.64f, -0.45f, 0.76f, 0.74f, 1.16f, 64, 124, 188);
        mb_box(&b, -0.58f, 0.66f, -1.04f, 0.58f, 0.84f, -0.58f, 252, 248, 238);
        g_mesh.bed = mb_finish(&b, 20.0f);
    }

    /* Cozy Double Bed (Wide Oak Frame + Twin Pillows + Warm Quilt for Married Couples!) */
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box_t(&b, -1.45f, 0.0f, -1.28f, 1.45f, 0.42f, 1.28f, 124, 82, 46, TEX_WOOD_FLOOR, 64, 32, true);
        mb_box_t(&b, -1.50f, 0.0f, -1.34f, 1.50f, 1.24f, -1.14f, 108, 68, 36, TEX_TIMBER_WALL, 64, 64, true);
        mb_box(&b, -1.36f, 0.42f, -1.12f, 1.36f, 0.66f, 1.18f, 244, 240, 232);
        mb_box(&b, -1.34f, 0.64f, -0.40f, 1.34f, 0.76f, 1.20f, 168, 56, 62); /* Crimson quilt */
        mb_box(&b, -1.34f, 0.72f, -0.42f, 1.34f, 0.78f, -0.26f, 236, 194, 72); /* Gold trim */
        /* Twin fluffy pillows! */
        mb_box(&b, -1.12f, 0.66f, -1.04f, -0.14f, 0.86f, -0.54f, 252, 248, 238);
        mb_box(&b,  0.14f, 0.66f, -1.04f,  1.12f, 0.86f, -0.54f, 252, 248, 238);
        g_mesh.double_bed = mb_finish(&b, 20.0f);
    }

    /* Wooden Chair with 4 Actual Distinct Legs, Seat & Slatted Backrest! */
    {
        mb_t b; mb_init(&b, 110, 160);
        /* 4 Distinct Wooden Legs */
        mb_box(&b, -0.34f, 0.0f, -0.34f, -0.24f, 0.48f, -0.24f, 106, 68, 36);
        mb_box(&b,  0.24f, 0.0f, -0.34f,  0.34f, 0.48f, -0.24f, 106, 68, 36);
        mb_box(&b, -0.34f, 0.0f,  0.24f, -0.24f, 0.48f,  0.34f, 106, 68, 36);
        mb_box(&b,  0.24f, 0.0f,  0.24f,  0.34f, 0.48f,  0.34f, 106, 68, 36);
        /* Plank Seat */
        mb_box_t(&b, -0.38f, 0.46f, -0.38f, 0.38f, 0.56f, 0.38f, 146, 98, 54, TEX_WOOD_FLOOR, 32, 32, false);
        /* Tall Rear Posts + Two Horizontal Backrest Slats */
        mb_box(&b, -0.34f, 0.54f, -0.34f, -0.24f, 1.18f, -0.24f, 114, 74, 40);
        mb_box(&b,  0.24f, 0.54f, -0.34f,  0.34f, 1.18f, -0.24f, 114, 74, 40);
        mb_box(&b, -0.28f, 0.72f, -0.33f,  0.28f, 0.86f, -0.25f, 138, 92, 50);
        mb_box(&b, -0.28f, 0.98f, -0.33f,  0.28f, 1.14f, -0.25f, 138, 92, 50);
        g_mesh.chair = mb_finish(&b, 20.0f);
    }

    /* Carved Stone Fireplace & Chimney (Hearth + Coals + Logs; animated flame + smoke drawn inside!) */
    {
        mb_t b; mb_init(&b, 180, 260);
        mb_box_t(&b, -1.55f, 0.0f, -0.78f,  1.55f, 0.22f,  0.86f, 112, 110, 114, TEX_STONE_WALL, 96, 24, true);
        mb_box_t(&b, -1.42f, 0.22f,-0.74f, -0.76f, 1.65f,  0.54f, 124, 120, 122, TEX_STONE_WALL, 64, 64, true);
        mb_box_t(&b,  0.76f, 0.22f,-0.74f,  1.42f, 1.65f,  0.54f, 124, 120, 122, TEX_STONE_WALL, 64, 64, true);
        mb_box_t(&b, -1.42f, 0.22f,-0.78f,  1.42f, 1.65f, -0.44f,  58,  52,  54, TEX_STONE_WALL, 96, 64, true); /* soot back */
        /* Heavy Timber Mantel Shelf + Stone Chimney Breast rising to ceiling! */
        mb_box_t(&b, -1.58f, 1.62f,-0.76f,  1.58f, 1.86f,  0.72f, 118,  76,  42, TEX_TIMBER_WALL, 96, 24, false);
        mb_box_t(&b, -1.10f, 1.86f,-0.72f,  1.10f, 3.35f,  0.34f, 118, 116, 120, TEX_STONE_WALL, 96, 96, true);
        /* Glowing Red Coals & Crossed Firewood Logs inside Hearth */
        mb_box(&b, -0.62f, 0.22f, -0.34f,  0.62f, 0.34f,  0.26f, 224,  76,  24);
        mb_box_t(&b, -0.58f, 0.32f, -0.14f,  0.58f, 0.48f,  0.14f,  92,  56,  32, TEX_BARK, 48, 24, false);
        mb_box_t(&b, -0.14f, 0.34f, -0.42f,  0.14f, 0.50f,  0.38f,  84,  48,  28, TEX_BARK, 48, 24, false);
        g_mesh.fireplace = mb_finish(&b, 20.0f);
    }

    /* 4-Legged Wooden Dining Table set with Glazed Plates, Ceramic Cups & Meal! */
    {
        mb_t b; mb_init(&b, 180, 260);
        /* 4 Distinct Wooden Legs */
        mb_box(&b, -1.26f, 0.0f, -0.74f, -1.12f, 0.78f, -0.60f, 108, 70, 38);
        mb_box(&b,  1.12f, 0.0f, -0.74f,  1.26f, 0.78f, -0.60f, 108, 70, 38);
        mb_box(&b, -1.26f, 0.0f,  0.60f, -1.12f, 0.78f,  0.74f, 108, 70, 38);
        mb_box(&b,  1.12f, 0.0f,  0.60f,  1.26f, 0.78f,  0.74f, 108, 70, 38);
        /* Tabletop */
        mb_box_t(&b, -1.42f, 0.76f, -0.88f, 1.42f, 0.88f, 0.88f, 148, 102, 58, TEX_WOOD_FLOOR, 96, 64, false);
        /* 2 Cream Ceramic Plates (with warm roast/bread on top!) */
        mb_prism_t(&b, -0.76f, 0.88f,  0.18f, 0.28f, 0.30f, 0.93f, 8, 246, 242, 232, 0, 32, 32, true, false);
        mb_box(&b,     -0.88f, 0.93f,  0.08f,-0.64f, 1.00f, 0.28f, 198, 128, 64);
        mb_prism_t(&b,  0.76f, 0.88f, -0.18f, 0.28f, 0.30f, 0.93f, 8, 246, 242, 232, 0, 32, 32, true, false);
        mb_box(&b,      0.64f, 0.93f, -0.28f, 0.88f, 1.00f,-0.08f, 198, 128, 64);
        /* 2 Ceramic Cups / Mugs + Center Serving Bowl */
        mb_prism_t(&b, -0.44f, 0.88f, -0.34f, 0.09f, 0.10f, 1.08f, 6, 76, 152, 212, 0, 32, 32, true, false);
        mb_prism_t(&b,  0.44f, 0.88f,  0.34f, 0.09f, 0.10f, 1.08f, 6, 212, 92, 76,  0, 32, 32, true, false);
        mb_prism_t(&b,  0.00f, 0.88f,  0.00f, 0.24f, 0.28f, 1.04f, 8, 224, 178, 72, 0, 32, 32, true, false);
        g_mesh.dining_table = mb_finish(&b, 20.0f);
    }

    /* Stocked Wooden Bookshelf / Kitchen Cupboard (Books, Pottery & Jars!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box_t(&b, -1.15f, 0.0f, -0.36f,  1.15f, 2.35f,  0.30f, 108, 72, 40, TEX_TIMBER_WALL, 64, 96, true);
        /* Shelves with colorful book rows & ceramic pottery */
        mb_box(&b, -1.00f, 0.42f, 0.02f, -0.24f, 0.82f, 0.34f, 176, 52, 56);
        mb_box(&b, -0.18f, 0.42f, 0.02f,  0.46f, 0.80f, 0.34f,  52, 114, 178);
        mb_box(&b,  0.52f, 0.42f, 0.02f,  0.98f, 0.78f, 0.34f,  68, 148, 86);
        mb_box(&b, -0.96f, 1.12f, 0.02f,  0.12f, 1.50f, 0.34f, 212, 168, 56);
        mb_prism_t(&b, 0.56f, 1.12f, 0.16f, 0.14f, 0.16f, 1.54f, 6, 232, 226, 212, 0, 32, 32, true, false);
        mb_box(&b, -0.98f, 1.76f, 0.02f, -0.08f, 2.12f, 0.34f, 134, 64, 168);
        mb_box(&b,  0.04f, 1.76f, 0.02f,  0.94f, 2.10f, 0.34f,  58, 154, 148);
        g_mesh.shelf = mb_finish(&b, 20.0f);
    }

    /* Open-Cage Polygonal Street Lamp (6-sided iron post + open 4-strut lantern cage so live flame shines through!) */
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 0.28f, 0.22f, 0.28f, 6, 64, 64, 74, TEX_STONE_WALL, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.28f, 0.0f, 0.14f, 0.11f, 2.70f, 6, 68, 66, 76, 0, 32, 64, true, true);
        /* Iron lamp tray + glowing wick/ember cup */
        mb_prism_t(&b, 0.0f, 2.68f, 0.0f, 0.28f, 0.34f, 2.82f, 6, 54, 54, 64, 0, 32, 32, true, false);
        mb_box(&b, -0.14f, 2.78f, -0.14f, 0.14f, 2.90f, 0.14f, 236, 96, 30);
        /* 4 Thin Corner Iron Cage Struts (wide open 360 deg so animated flame inside is clearly visible!) */
        mb_box(&b, -0.27f, 2.80f, -0.27f, -0.21f, 3.44f, -0.21f, 52, 52, 62);
        mb_box(&b,  0.21f, 2.80f, -0.27f,  0.27f, 3.44f, -0.21f, 52, 52, 62);
        mb_box(&b, -0.27f, 2.80f,  0.21f, -0.21f, 3.44f,  0.27f, 52, 52, 62);
        mb_box(&b,  0.21f, 2.80f,  0.21f,  0.27f, 3.44f,  0.27f, 52, 52, 62);
        /* Pointed 6-sided iron roof hood + tiny chimney cap */
        mb_cone_t(&b,  0.0f, 3.42f, 0.0f, 0.44f, 3.82f, 6, 58, 56, 66, 0);
        g_mesh.lantern = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 180, 250);
        /* 8-sided Stone Firepit Ring + Charred Ember Bed + 3 Crossed Logs + 3 Layered Flickering Flame Tongues! */
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 1.02f, 0.94f, 0.28f, 8, 118, 114, 116, TEX_STONE_WALL, 48, 24, true, false);
        /* Dark ash & glowing red-orange coal bed inside hearth */
        mb_prism_t(&b, 0.0f, 0.22f, 0.0f, 0.72f, 0.66f, 0.30f, 8,  52,  26,  18, 0, 32, 32, true, false);
        mb_box(&b, -0.34f, 0.26f, -0.26f,  0.34f, 0.36f,  0.26f, 224,  72,  24);
        /* 3 Crossed rustic firewood logs sticking out of the coals (animated flame sheet drawn on top!) */
        mb_box_t(&b, -0.76f, 0.28f, -0.14f,  0.76f, 0.46f,  0.14f, 102, 62, 34, TEX_BARK, 64, 32, false);
        mb_box_t(&b, -0.14f, 0.30f, -0.76f,  0.14f, 0.48f,  0.76f,  92, 54, 30, TEX_BARK, 64, 32, false);
        mb_box_t(&b, -0.56f, 0.34f, -0.52f,  0.52f, 0.50f, -0.24f,  84, 48, 26, TEX_BARK, 64, 32, false);
        g_mesh.campfire = mb_finish(&b, 25.0f);
    }
    /* Standing Dungeon / Village Iron Torch (static wood+iron brazier; animated flame + smoke drawn on top!) */
    {
        mb_t b; mb_init(&b, 80, 120);
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 0.22f, 0.16f, 0.22f, 6,  68,  66,  74, TEX_STONE_WALL, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.22f, 0.0f, 0.09f, 0.11f, 1.95f, 6,  98,  62,  34, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, 0.0f, 1.90f, 0.0f, 0.18f, 0.26f, 2.28f, 6,  52,  50,  58, 0, 32, 32, true, false);
        mb_box(&b, -0.16f, 2.16f, -0.16f, 0.16f, 2.34f, 0.16f, 232, 86, 28); /* glowing ember cup */
        g_mesh.torch = mb_finish(&b, 25.0f);
    }
    /* Handheld / Pickup Torch Item (wooden handle + iron collar + resin-soaked pitch head) */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_prism_t(&b, 0.0f, 0.00f, 0.0f, 0.06f, 0.08f, 0.72f, 6, 118,  76,  42, TEX_BARK, 32, 64, false, true);
        mb_prism_t(&b, 0.0f, 0.66f, 0.0f, 0.11f, 0.13f, 0.78f, 6,  64,  62,  72, 0, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.76f, 0.0f, 0.10f, 0.12f, 0.94f, 6, 224,  98,  34, 0, 32, 32, true, false);
        g_mesh.item_torch = mb_finish(&b, 20.0f);
    }
    /* Cozy Brass 3-Candle Cluster (Inn tables, cottages, dungeon shrines; animated mini-flames drawn on top!) */
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_prism_t(&b,  0.00f, 0.00f,  0.00f, 0.34f, 0.28f, 0.10f, 6, 198, 158, 54, 0, 32, 32, true, false);
        mb_prism_t(&b,  0.00f, 0.10f,  0.00f, 0.09f, 0.08f, 0.62f, 6, 246, 238, 212, 0, 32, 32, true, false);
        mb_prism_t(&b, -0.16f, 0.10f,  0.10f, 0.07f, 0.07f, 0.44f, 6, 240, 232, 204, 0, 32, 32, true, false);
        mb_prism_t(&b,  0.15f, 0.10f, -0.09f, 0.07f, 0.07f, 0.52f, 6, 244, 236, 208, 0, 32, 32, true, false);
        g_mesh.candle = mb_finish(&b, 25.0f);
    }
    /* 4-Frame Crossed Vertex Flame Sheets (ESP32-P4 Fast Rule: only 8 tris/frame, swapped every 4 frames!) */
    for (int f = 0; f < 4; f++) {
        static const float sway_x[4] = {  0.00f,  0.12f, -0.06f, -0.11f };
        static const float sway_z[4] = {  0.05f, -0.08f,  0.11f, -0.04f };
        static const float h_mul[4]  = {  1.00f,  1.16f,  0.90f,  1.10f };
        float sx = sway_x[f], sz = sway_z[f], hm = h_mul[f];
        e3d_mesh *fm = e3d_mesh_create(16, 8);
        /* Plane A (X-aligned crossed sheet: outer orange-red flame + inner yellow-white core) */
        int v = 0, t = 0;
        /* Outer Sheet A */
        fm->pos[v][0] = -0.36f; fm->pos[v][1] = 0.00f;      fm->pos[v][2] = 0.0f; v++;
        fm->pos[v][0] =  0.36f; fm->pos[v][1] = 0.00f;      fm->pos[v][2] = 0.0f; v++;
        fm->pos[v][0] =  0.22f + sx*0.5f; fm->pos[v][1] = 0.42f*hm; fm->pos[v][2] = 0.0f; v++;
        fm->pos[v][0] =  sx;    fm->pos[v][1] = 0.92f*hm;   fm->pos[v][2] = sz*0.5f; v++;
        fm->tris[t].v[0]=0; fm->tris[t].v[1]=1; fm->tris[t].v[2]=2; fm->tris[t].r=255; fm->tris[t].g=118; fm->tris[t].b=24; t++;
        fm->tris[t].v[0]=0; fm->tris[t].v[1]=2; fm->tris[t].v[2]=3; fm->tris[t].r=255; fm->tris[t].g=168; fm->tris[t].b=42; t++;
        /* Outer Sheet B (Z-aligned perpendicular crossed sheet) */
        fm->pos[v][0] = 0.0f;   fm->pos[v][1] = 0.00f;      fm->pos[v][2] = -0.36f; v++;
        fm->pos[v][0] = 0.0f;   fm->pos[v][1] = 0.00f;      fm->pos[v][2] =  0.36f; v++;
        fm->pos[v][0] = 0.0f;   fm->pos[v][1] = 0.44f*hm;   fm->pos[v][2] =  0.22f + sz*0.5f; v++;
        fm->pos[v][0] = sx*0.5f;fm->pos[v][1] = 0.88f*hm;   fm->pos[v][2] =  sz; v++;
        fm->tris[t].v[0]=4; fm->tris[t].v[1]=5; fm->tris[t].v[2]=6; fm->tris[t].r=255; fm->tris[t].g=132; fm->tris[t].b=28; t++;
        fm->tris[t].v[0]=4; fm->tris[t].v[1]=6; fm->tris[t].v[2]=7; fm->tris[t].r=255; fm->tris[t].g=182; fm->tris[t].b=48; t++;
        /* Bright Hot Yellow-White Inner Core (Sheet A & B) */
        fm->pos[v][0] = -0.18f; fm->pos[v][1] = 0.04f;      fm->pos[v][2] = 0.02f; v++;
        fm->pos[v][0] =  0.18f; fm->pos[v][1] = 0.04f;      fm->pos[v][2] = 0.02f; v++;
        fm->pos[v][0] =  sx*0.4f; fm->pos[v][1] = 0.56f*hm; fm->pos[v][2] = 0.02f; v++;
        fm->tris[t].v[0]=8; fm->tris[t].v[1]=9; fm->tris[t].v[2]=10; fm->tris[t].r=255; fm->tris[t].g=244; fm->tris[t].b=146; t++;
        fm->pos[v][0] = 0.02f;  fm->pos[v][1] = 0.04f;      fm->pos[v][2] = -0.18f; v++;
        fm->pos[v][0] = 0.02f;  fm->pos[v][1] = 0.04f;      fm->pos[v][2] =  0.18f; v++;
        fm->pos[v][0] = 0.02f;  fm->pos[v][1] = 0.54f*hm;   fm->pos[v][2] =  sz*0.4f; v++;
        fm->tris[t].v[0]=11; fm->tris[t].v[1]=12; fm->tris[t].v[2]=13; fm->tris[t].r=255; fm->tris[t].g=250; fm->tris[t].b=176; t++;
        /* Tiny flying ember spark above flame! */
        fm->pos[v][0] = -0.05f - sx; fm->pos[v][1] = (0.98f + 0.14f*(f&1))*hm; fm->pos[v][2] = sz; v++;
        fm->pos[v][0] =  0.05f - sx; fm->pos[v][1] = (1.10f + 0.14f*(f&1))*hm; fm->pos[v][2] = sz; v++;
        fm->tris[t].v[0]=3; fm->tris[t].v[1]=14; fm->tris[t].v[2]=15; fm->tris[t].r=255; fm->tris[t].g=218; fm->tris[t].b=92; t++;
        fm->tris[t].v[0]=7; fm->tris[t].v[1]=14; fm->tris[t].v[2]=15; fm->tris[t].r=255; fm->tris[t].g=198; fm->tris[t].b=72; t++;
        e3d_mesh_finish(fm, 0.0f);
        g_mesh.flame_sheet[f] = fm;
    }
    /* 3 Single Camera-Facing Dithered Smoke Puff Billboards (E3D_SPRITE_MONO + 1-bit transparency!) */
    {
        static const uint8_t bayer4[4][4] = {
            {  0,  8,  2, 10 },
            { 12,  4, 14,  6 },
            {  3, 11,  1,  9 },
            { 15,  7, 13,  5 },
        };
        static const uint16_t smoke_cols[3] = {
            0x9CF3, /* Mid-light soft warm gray near fire */
            0xB596, /* Lighter drifting smoke */
            0xCE59, /* Pale fading wisp */
        };
        static const float density[3] = { 0.72f, 0.48f, 0.28f };
        for (int s = 0; s < 3; s++) {
            memset(s_smoke_bits[s], 0, 32);
            for (int y = 0; y < 16; y++) {
                for (int x = 0; x < 16; x++) {
                    float nx = (x - 7.5f) / 7.2f;
                    float ny = (y - 7.5f) / 7.2f;
                    /* Organic 2-lobe cloud silhouette */
                    float d1 = sqrtf((nx + 0.18f)*(nx + 0.18f) + (ny - 0.05f)*(ny - 0.05f));
                    float d2 = sqrtf((nx - 0.24f)*(nx - 0.24f) + (ny + 0.12f)*(ny + 0.12f));
                    float d = (d1 < d2) ? d1 : d2;
                    float falloff = 1.0f - d;
                    if (falloff > 0.05f) {
                        int thr = (int)(falloff * density[s] * 17.0f);
                        if (thr > bayer4[y & 3][x & 3]) {
                            s_smoke_bits[s][y * 2 + (x >> 3)] |= (uint8_t)(0x80u >> (x & 7));
                        }
                    }
                }
            }
            memset(&g_smoke_spr[s], 0, sizeof(g_smoke_spr[s]));
            g_smoke_spr[s].w = 16;
            g_smoke_spr[s].h = 16;
            g_smoke_spr[s].format = E3D_SPRITE_MONO;
            g_smoke_spr[s].flags = E3D_SPRITE_KEY;
            g_smoke_spr[s].fg = smoke_cols[s];
            g_smoke_spr[s].pixels = s_smoke_bits[s];
        }
    }
    {
        mb_t b; mb_init(&b, 120, 160);
        /* 6-sided Carved Stone Pedestal + Faceted Octahedral Crystal Orb! */
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 0.50f, 0.40f, 0.45f, 6, 124, 128, 144, TEX_STONE_WALL, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.45f, 0.0f, 0.24f, 0.18f, 2.02f, 6, 146, 152, 168, TEX_MARBLE_STONE, 32, 64, true, false);
        mb_cone_t(&b,  0.0f, 2.52f, 0.0f, 0.38f, 3.05f, 6, 104, 232, 255, 0);
        mb_cone_t(&b,  0.0f, 2.52f, 0.0f, 0.38f, 2.08f, 6, 68, 186, 246, 0);
        g_mesh.crystal_lamp = mb_finish(&b, 25.0f);
    }
    /* Small Brass Square Plaque on a neat short iron/wood pedestal (easy to spot up close!) */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -0.07f, 0.0f, -0.07f, 0.07f, 1.05f, 0.07f, 68, 56, 44);
        /* Dark bronze bevel frame */
        mb_box(&b, -0.34f, 0.88f, -0.09f, 0.34f, 1.46f, 0.09f, 88, 66, 32);
        /* Bright brushed brass square face on BOTH sides so readable from any angle */
        mb_box(&b, -0.28f, 0.94f, -0.11f, 0.28f, 1.40f, 0.11f, 224, 184, 72);
        g_mesh.plaque = mb_finish(&b, 22.0f);
    }
    /* Daily Fact / Famous Saying Message Post (Timber post + pitched hood + parchment notice!) */
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_box_t(&b, -0.12f, 0.0f, -0.12f, 0.12f, 2.35f, 0.12f, 96, 64, 38, TEX_BARK, 32, 64, false);
        mb_box_t(&b, -0.68f, 1.18f, -0.14f, 0.68f, 2.18f, 0.14f, 118, 82, 48, TEX_TIMBER_WALL, 64, 64, false);
        /* Bright cream parchment notice pinned to front & back */
        mb_box(&b, -0.52f, 1.32f, -0.17f, 0.52f, 2.04f, 0.17f, 246, 236, 206);
        /* Small peaked cedar rain-hood */
        mb_box_t(&b, -0.78f, 2.18f, -0.30f, 0.78f, 2.36f, 0.30f, 146, 56, 44, TEX_ROOF_BROWN, 64, 32, false);
        g_mesh.msg_post = mb_finish(&b, 26.0f);
    }

    /* Stone Arch (textured stone gate to Wild West Perimeter) */
    {
        mb_t b; mb_init(&b, 80, 120);
        mb_box_t(&b, -0.45f, 0.0f, -2.2f, 0.45f, 3.2f, -1.4f, 134, 128, 122, TEX_STONE_WALL, 64, 128, true);
        mb_box_t(&b, -0.45f, 0.0f,  1.4f, 0.45f, 3.2f,  2.2f, 134, 128, 122, TEX_STONE_WALL, 64, 128, true);
        mb_box_t(&b, -0.55f, 3.1f, -2.4f, 0.55f, 3.8f,  2.4f, 118, 112, 108, TEX_STONE_WALL, 128, 32, false);
        g_mesh.arch = mb_finish(&b, 20.0f);
    }

    /* Integrated Rocky Cave Entrance Arch (grounded boulder mound + timber frame + dark closed back + warm torch!) */
    {
        mb_t b; mb_init(&b, 260, 380);
        /* Outer rocky hillside boulders left, right, back & rugged domed roof */
        mb_chamfer_box_t(&b, -3.55f, -0.45f, -2.45f, -1.45f, 2.95f, 1.55f, 0.48f, 122, 118, 114, TEX_CAVE_WALL, 96, 96, true);
        mb_chamfer_box_t(&b,  1.45f, -0.45f, -2.45f,  3.55f, 2.85f, 1.55f, 0.48f, 116, 114, 112, TEX_CAVE_WALL, 96, 96, true);
        mb_chamfer_box_t(&b, -3.20f,  2.25f, -2.55f,  3.20f, 4.35f, 1.35f, 0.65f, 128, 124, 118, TEX_STONE_WALL, 128, 64, false);
        mb_chamfer_box_t(&b, -2.25f,  3.55f, -2.35f,  2.15f, 5.10f, 0.85f, 0.52f, 112, 110, 108, TEX_CAVE_WALL, 96, 48, false);
        /* Closed solid stone back shell + dark recessed inner cave opening */
        mb_chamfer_box_t(&b, -3.10f, -0.45f, -3.15f,  3.10f, 4.10f, -1.75f, 0.45f, 96, 94, 96, TEX_CAVE_WALL, 128, 96, true);
        mb_box(&b, -1.55f, 0.0f, -1.78f,  1.55f, 2.65f, -1.25f, 14, 14, 20);
        mb_box(&b, -1.55f, 0.0f, -1.65f, -1.32f, 2.65f,  1.15f, 26, 24, 30);
        mb_box(&b,  1.32f, 0.0f, -1.65f,  1.55f, 2.65f,  1.15f, 26, 24, 30);
        mb_box(&b, -1.55f, 2.48f,-1.65f,  1.55f, 2.75f,  1.15f, 22, 20, 26);
        /* Timber mine-frame entrance posts + angled crossbeam */
        mb_box_t(&b, -1.56f, 0.0f, 1.05f, -1.24f, 2.72f, 1.42f, 104, 68, 38, TEX_BARK, 32, 96, true);
        mb_box_t(&b,  1.24f, 0.0f, 1.05f,  1.56f, 2.72f, 1.42f, 104, 68, 38, TEX_BARK, 32, 96, true);
        mb_box_t(&b, -1.78f, 2.58f, 1.02f, 1.78f, 2.94f, 1.48f,  96, 62, 34, TEX_TIMBER_WALL, 96, 32, false);
        /* Warm glowing entrance torch on left timber post */
        mb_box(&b, -1.52f, 1.55f, 1.42f, -1.34f, 2.15f, 1.62f, 88, 56, 32);
        mb_box(&b, -1.58f, 2.15f, 1.38f, -1.28f, 2.52f, 1.68f, 255, 198, 68);
        g_mesh.cave_entrance = mb_finish(&b, 30.0f);
    }

    /* Perspone Map-Hop & Mission Portal Archway (Carved Castle Stone + Swirling Arcane Rune Core!) */
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box_t(&b, -2.15f, 0.0f, -0.62f, 2.15f, 0.35f, 0.62f, 94, 98, 118, TEX_CASTLE_WALL, 128, 32, true);
        mb_box_t(&b, -1.90f, 0.35f, -0.46f, -1.24f, 4.05f, 0.46f, 118, 124, 148, TEX_CASTLE_WALL, 64, 128, true);
        mb_box_t(&b,  1.24f, 0.35f, -0.46f,  1.90f, 4.05f, 0.46f, 118, 124, 148, TEX_CASTLE_WALL, 64, 128, true);
        mb_box_t(&b, -2.10f, 3.92f, -0.56f,  2.10f, 4.70f, 0.56f, 104, 110, 136, TEX_CASTLE_WALL, 128, 32, false);
        mb_box(&b, -0.34f, 4.70f, -0.34f,  0.34f, 5.38f, 0.34f, 255, 214, 72);
        mb_box_t(&b, -1.22f, 0.40f, -0.14f,  1.22f, 3.90f, 0.14f, 84, 218, 255, TEX_PORTAL_RUNE, 64, 64, true);
        g_mesh.portal = mb_finish(&b, 20.0f);
    }

    /* Procedural Parametric Trees (Weber & Penn 1995 + L-Systems 1990) — 4 Organic Variants + Far LOD each! */
    {
        static const wp_species_t sp_oak = {
            .trunk_h = 2.95f, .base_r = 0.34f, .taper = 0.44f, .curve_deg = 16.0f, .flare = 1.26f,
            .trunk_segs = 3, .n_branches = 4, .sub_forks = 1, .style = 0,
            .split_min = 0.46f, .down_angle = 52.0f, .rotate_deg = 137.5f, .branch_len = 0.54f,
            .puff_r = 1.32f, .puff_flat = 0.68f,
            .bark_r = 116, .bark_g = 76, .bark_b = 44, .leaf_r = 58, .leaf_g = 138, .leaf_b = 58, .leaf_tex = TEX_LEAVES
        };
        static const wp_species_t sp_pine = {
            .trunk_h = 4.65f, .base_r = 0.28f, .taper = 0.28f, .curve_deg = 8.0f, .flare = 1.20f,
            .trunk_segs = 3, .n_branches = 4, .sub_forks = 0, .style = 1,
            .split_min = 0.22f, .down_angle = 65.0f, .rotate_deg = 137.5f, .branch_len = 0.40f,
            .puff_r = 1.65f, .puff_flat = 0.90f,
            .bark_r = 98, .bark_g = 64, .bark_b = 36, .leaf_r = 44, .leaf_g = 112, .leaf_b = 62, .leaf_tex = TEX_PINE_NEEDLES
        };
        static const wp_species_t sp_palm = {
            .trunk_h = 4.75f, .base_r = 0.27f, .taper = 0.52f, .curve_deg = 22.0f, .flare = 1.18f,
            .trunk_segs = 4, .n_branches = 6, .sub_forks = 0, .style = 2,
            .split_min = 0.95f, .down_angle = 72.0f, .rotate_deg = 60.0f, .branch_len = 0.48f,
            .puff_r = 1.0f, .puff_flat = 0.40f,
            .bark_r = 142, .bark_g = 102, .bark_b = 58, .leaf_r = 70, .leaf_g = 164, .leaf_b = 62, .leaf_tex = TEX_LEAVES
        };
        static const wp_species_t sp_cherry = {
            .trunk_h = 2.85f, .base_r = 0.32f, .taper = 0.42f, .curve_deg = 22.0f, .flare = 1.24f,
            .trunk_segs = 3, .n_branches = 4, .sub_forks = 1, .style = 0,
            .split_min = 0.42f, .down_angle = 62.0f, .rotate_deg = 137.5f, .branch_len = 0.62f,
            .puff_r = 1.36f, .puff_flat = 0.56f,
            .bark_r = 88, .bark_g = 58, .bark_b = 48, .leaf_r = 244, .leaf_g = 158, .leaf_b = 190, .leaf_tex = TEX_BLOSSOM
        };
        static const lsys_plant_t lp_willow = {
            .axiom = "F[&X]/[-&X]/[+&X]/[&X]FL",
            .rule_x = "F[&FV]L[/+FV]",
            .rule_f = NULL,
            .iters = 2, .step_len = 1.65f, .len_decay = 0.72f, .base_r = 0.40f, .r_decay = 0.64f,
            .angle_deg = 46.0f, .puff_r = 1.18f,
            .bark_r = 96, .bark_g = 72, .bark_b = 48, .leaf_r = 90, .leaf_g = 148, .leaf_b = 82,
            .leaf_tex = TEX_WILLOW_LEAVES, .with_berries = false
        };
        for (int vi = 0; vi < SP_TREE_VARIANTS; vi++) {
            uint32_t sd = 0x13579BDFu + (uint32_t)vi * 0x2468ACE1u;
            g_mesh.tree[vi]        = build_weber_penn_tree(&sp_oak,    sd + 11u, false);
            g_mesh.pine[vi]        = build_weber_penn_tree(&sp_pine,   sd + 23u, false);
            g_mesh.palm[vi]        = build_weber_penn_tree(&sp_palm,   sd + 37u, false);
            g_mesh.cherry_tree[vi] = build_weber_penn_tree(&sp_cherry, sd + 53u, false);
            g_mesh.willow_tree[vi] = build_lsystem_plant(&lp_willow,   sd + 71u, false);
        }
        g_mesh.tree_lod        = build_weber_penn_tree(&sp_oak,    0xAAA1u, true);
        g_mesh.pine_lod        = build_weber_penn_tree(&sp_pine,   0xBBB2u, true);
        g_mesh.palm_lod        = build_weber_penn_tree(&sp_palm,   0xCCC3u, true);
        g_mesh.cherry_tree_lod = build_weber_penn_tree(&sp_cherry, 0xDDD4u, true);
        g_mesh.willow_tree_lod = build_lsystem_plant(&lp_willow,   0xEEE5u, true);
    }

    /* Village & Wild Animals (Cat, Dog, Sheep, Chicken, Deer!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box(&b, -0.35f, 0.22f, -0.18f, 0.35f, 0.56f, 0.18f, 232, 142, 64);
        mb_box(&b, -0.30f, 0.0f, -0.16f, -0.16f, 0.24f, -0.04f, 212, 122, 52);
        mb_box(&b, -0.30f, 0.0f,  0.04f, -0.16f, 0.24f,  0.16f, 212, 122, 52);
        mb_box(&b,  0.16f, 0.0f, -0.16f,  0.30f, 0.24f, -0.04f, 212, 122, 52);
        mb_box(&b,  0.16f, 0.0f,  0.04f,  0.30f, 0.24f,  0.16f, 212, 122, 52);
        mb_box(&b,  0.26f, 0.42f, -0.16f, 0.56f, 0.74f, 0.16f, 240, 152, 74);
        mb_box(&b,  0.32f, 0.74f, -0.15f, 0.44f, 0.88f, -0.05f, 224, 126, 56);
        mb_box(&b,  0.32f, 0.74f,  0.05f, 0.44f, 0.88f,  0.15f, 224, 126, 56);
        mb_box(&b, -0.44f, 0.45f, -0.05f, -0.32f, 0.96f, 0.05f, 224, 126, 56);
        g_mesh.animal_cat = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 150, 210);
        mb_box(&b, -0.48f, 0.34f, -0.22f, 0.48f, 0.78f, 0.22f, 156, 102, 58);
        mb_box(&b, -0.42f, 0.0f, -0.20f, -0.26f, 0.36f, -0.06f, 134, 86, 48);
        mb_box(&b, -0.42f, 0.0f,  0.06f, -0.26f, 0.36f,  0.20f, 134, 86, 48);
        mb_box(&b,  0.26f, 0.0f, -0.20f,  0.42f, 0.36f, -0.06f, 134, 86, 48);
        mb_box(&b,  0.26f, 0.0f,  0.06f,  0.42f, 0.36f,  0.20f, 134, 86, 48);
        mb_box(&b,  0.38f, 0.62f, -0.22f, 0.76f, 1.00f, 0.22f, 168, 112, 66);
        mb_box(&b,  0.74f, 0.64f, -0.12f, 0.94f, 0.84f, 0.12f, 122, 78, 44);
        mb_box(&b,  0.34f, 0.56f, -0.24f, 0.46f, 0.72f, 0.24f, 206, 46, 52);
        mb_box(&b, -0.62f, 0.64f, -0.06f, -0.44f, 1.06f, 0.06f, 148, 96, 54);
        g_mesh.animal_dog = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box_t(&b, -0.56f, 0.38f, -0.38f, 0.56f, 1.08f, 0.38f, 242, 238, 228, TEX_WOOL, 64, 64, false);
        mb_box(&b, -0.42f, 0.0f, -0.26f, -0.28f, 0.40f, -0.12f, 58, 54, 52);
        mb_box(&b, -0.42f, 0.0f,  0.12f, -0.28f, 0.40f,  0.26f, 58, 54, 52);
        mb_box(&b,  0.28f, 0.0f, -0.26f,  0.42f, 0.40f, -0.12f, 58, 54, 52);
        mb_box(&b,  0.28f, 0.0f,  0.12f,  0.42f, 0.40f,  0.26f, 58, 54, 52);
        mb_box(&b,  0.48f, 0.64f, -0.22f, 0.86f, 1.02f, 0.22f, 64, 58, 56);
        g_mesh.animal_sheep = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box(&b, -0.26f, 0.22f, -0.20f, 0.26f, 0.60f, 0.20f, 248, 244, 236);
        mb_box(&b, -0.08f, 0.0f, -0.12f, 0.08f, 0.22f, -0.04f, 232, 174, 48);
        mb_box(&b, -0.08f, 0.0f,  0.04f, 0.08f, 0.22f,  0.12f, 232, 174, 48);
        mb_box(&b,  0.18f, 0.52f, -0.12f, 0.42f, 0.78f, 0.12f, 250, 246, 238);
        mb_box(&b,  0.40f, 0.58f, -0.06f, 0.54f, 0.68f, 0.06f, 238, 176, 42);
        mb_box(&b,  0.24f, 0.78f, -0.05f, 0.38f, 0.90f, 0.05f, 218, 44, 48);
        g_mesh.animal_chicken = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_box(&b, -0.64f, 0.72f, -0.26f, 0.64f, 1.24f, 0.26f, 168, 118, 72);
        mb_box(&b, -0.54f, 0.0f, -0.22f, -0.40f, 0.74f, -0.10f, 138, 94, 56);
        mb_box(&b, -0.54f, 0.0f,  0.10f, -0.40f, 0.74f,  0.22f, 138, 94, 56);
        mb_box(&b,  0.40f, 0.0f, -0.22f,  0.54f, 0.74f, -0.10f, 138, 94, 56);
        mb_box(&b,  0.40f, 0.0f,  0.10f,  0.54f, 0.74f,  0.22f, 138, 94, 56);
        mb_box(&b,  0.44f, 1.10f, -0.14f, 0.74f, 1.72f, 0.14f, 168, 118, 72);
        mb_box(&b,  0.52f, 1.58f, -0.16f, 1.02f, 1.92f, 0.16f, 178, 126, 78);
        mb_box(&b,  0.56f, 1.92f, -0.34f, 0.66f, 2.38f, -0.12f, 212, 194, 162);
        mb_box(&b,  0.56f, 1.92f,  0.12f, 0.66f, 2.38f,  0.34f, 212, 194, 162);
        g_mesh.animal_deer = mb_finish(&b, 25.0f);
    }
    /* Procedural L-System Wild Bushes & Berry Bushes (4 Variants + Far LOD!) */
    {
        static const lsys_plant_t lp_bush = {
            .axiom = "[&FLB]/[&FLB]/[&FLB]FL",
            .rule_x = NULL,
            .rule_f = "F[+&L]",
            .iters = 1, .step_len = 0.58f, .len_decay = 0.72f, .base_r = 0.08f, .r_decay = 0.65f,
            .angle_deg = 52.0f, .puff_r = 0.56f,
            .bark_r = 96, .bark_g = 66, .bark_b = 40, .leaf_r = 56, .leaf_g = 136, .leaf_b = 58,
            .leaf_tex = TEX_LEAVES, .with_berries = false
        };
        lsys_plant_t lp_berry = lp_bush;
        lp_berry.with_berries = true;
        lp_berry.leaf_r = 50; lp_berry.leaf_g = 126; lp_berry.leaf_b = 54;
        for (int vi = 0; vi < SP_TREE_VARIANTS; vi++) {
            uint32_t sd = 0x77112233u + (uint32_t)vi * 0x19283746u;
            g_mesh.bush[vi]         = build_lsystem_plant(&lp_bush,  sd, false);
            g_mesh.bush_berries[vi] = build_lsystem_plant(&lp_berry, sd, false);
        }
        g_mesh.bush_lod = build_lsystem_plant(&lp_bush, 0x9988u, true);
    }
    /* Small Seafoa Antidote Herb Plant (Distinct emerald star leaves + bright pale-cyan blossom!) */
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_box(&b, -0.46f, 0.00f, -0.14f,  0.46f, 0.28f,  0.14f,  42, 168,  86);
        mb_box(&b, -0.14f, 0.00f, -0.46f,  0.14f, 0.28f,  0.46f,  52, 184,  96);
        mb_box(&b, -0.32f, 0.16f, -0.32f,  0.32f, 0.36f,  0.32f,  68, 202, 114);
        mb_box(&b, -0.06f, 0.24f, -0.06f,  0.06f, 0.62f,  0.06f,  48, 152,  76);
        mb_box(&b, -0.20f, 0.56f, -0.20f,  0.20f, 0.80f,  0.20f, 148, 250, 255);
        mb_box(&b, -0.10f, 0.78f, -0.10f,  0.10f, 0.90f,  0.10f, 255, 252, 210);
        g_mesh.herb_plant = mb_finish(&b, 26.0f);
    }
    {
        mb_t b; mb_init(&b, 48, 72);
        mb_box(&b, -0.28f, 0.00f, -0.10f,  0.28f, 0.16f,  0.10f,  42, 132,  64);
        mb_box(&b, -0.10f, 0.00f, -0.28f,  0.10f, 0.16f,  0.28f,  48, 144,  72);
        g_mesh.herb_picked = mb_finish(&b, 26.0f);
    }
    {
        /* 4-Side Asymmetrical Boulder / Rock Crag: wide low slab + tall jagged spire + companion stone! */
        mb_t b; mb_init(&b, 140, 210);
        mb_chamfer_box_t(&b, -1.04f, 0.0f, -0.78f,  0.76f, 0.96f, 0.92f, 0.34f, 122, 120, 118, TEX_STONE_WALL, 64, 64, true);
        mb_chamfer_box_t(&b, -0.22f, 0.64f,-0.84f,  0.92f, 1.58f, 0.32f, 0.28f, 138, 136, 134, TEX_CAVE_WALL, 64, 48, true);
        mb_chamfer_box_t(&b, -1.16f, 0.0f, -0.96f, -0.34f, 0.54f,-0.16f, 0.18f, 108, 108, 112, TEX_STONE_WALL, 32, 32, true);
        g_mesh.rock = mb_finish(&b, 28.0f);
    }
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_cone_t(&b, 0.0f, 0.0f, 0.0f, 0.85f, 2.85f, 6, 108, 106, 122, TEX_CAVE_WALL);
        mb_cone_t(&b, 0.55f, 0.0f, 0.35f, 0.52f, 1.75f, 6, 96, 96, 112, TEX_CAVE_WALL);
        g_mesh.stalagmite = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_cone_t(&b, 0.0f, 0.0f, 0.0f, 0.55f, 2.1f, 6, 88, 214, 255, 0);
        mb_cone_t(&b, 0.45f, 0.0f, -0.25f, 0.36f, 1.4f, 6, 124, 232, 255, 0);
        g_mesh.crystal = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 0.66f, 0.62f, 0.45f, 6, 122, 124, 136, TEX_CASTLE_WALL, 64, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.45f, 0.0f, 0.46f, 0.44f, 3.60f, 6, 104, 108, 122, TEX_CASTLE_WALL, 64, 128, true, true);
        mb_prism_t(&b, 0.0f, 3.60f, 0.0f, 0.62f, 0.66f, 4.00f, 6, 122, 124, 136, TEX_CASTLE_WALL, 64, 32, false, false);
        g_mesh.pillar = mb_finish(&b, 25.0f);
    }

    /* Enemies */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -0.62f, 0.0f, -0.62f, 0.62f, 0.72f, 0.62f, 92, 206, 86);
        mb_box(&b, -0.44f, 0.64f, -0.44f, 0.44f, 1.02f, 0.44f, 118, 228, 112);
        mb_box(&b, 0.58f, 0.45f, -0.28f, 0.66f, 0.62f, -0.10f, 24, 28, 24);
        mb_box(&b, 0.58f, 0.45f,  0.10f, 0.66f, 0.62f,  0.28f, 24, 28, 24);
        g_mesh.slime = mb_finish(&b, 35.0f);
    }
    g_mesh.skel_sword  = build_skeleton(1.0f, 0);
    g_mesh.skel_archer = build_skeleton(1.0f, 1);
    g_mesh.skel_mage   = build_skeleton(1.0f, 2);
    g_mesh.skel_big    = build_skeleton(1.42f, 3);

    /* Mimic Chest (closed & toothy open!) */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -0.68f, 0.0f, -0.52f, 0.68f, 0.88f, 0.52f, 142, 90, 44);
        mb_box(&b, -0.72f, 0.52f, -0.56f, 0.72f, 0.64f, 0.56f, 218, 178, 54);
        g_mesh.mimic_closed = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 96, 140);
        mb_box(&b, -0.68f, 0.0f, -0.52f, 0.68f, 0.58f, 0.52f, 142, 90, 44);
        mb_box(&b, -0.62f, 0.54f, -0.44f, 0.62f, 0.88f, 0.44f, 188, 36, 48); /* mouth */
        mb_box(&b, -0.68f, 0.92f, -0.52f, 0.68f, 1.32f, 0.25f, 142, 90, 44); /* hinged lid */
        mb_box(&b, 0.56f, 0.56f, -0.35f, 0.68f, 0.78f, -0.15f, 248, 244, 232); /* teeth */
        mb_box(&b, 0.56f, 0.56f,  0.15f, 0.68f, 0.78f,  0.35f, 248, 244, 232);
        mb_box(&b, 0.56f, 0.38f, -0.14f, 0.95f, 0.54f,  0.14f, 224, 64, 112); /* tongue */
        g_mesh.mimic_open = mb_finish(&b, 20.0f);
    }

    g_mesh.dk_sword           = build_dark_knight(1.08f, 0);
    g_mesh.dk_xbow            = build_dark_knight(1.08f, 1);
    g_mesh.dk_captain         = build_dark_knight(1.32f, 2);
    g_mesh.dread_lancer       = build_dark_knight(1.48f, 3);
    g_mesh.dread_lancer_charge= build_dark_knight(1.48f, 4);

    /* 3D 8-Legged Lab Spiders with 3-Frame Alternating Tetrapod Scuttling Leg Animation! */
    for (int st = 0; st < 3; st++) {
        float sc = (st == 0) ? 1.0f : (st == 1 ? 1.48f : 1.95f);
        int br = (st == 2) ? 94 : (st == 1 ? 66 : 52);
        int bg = (st == 2) ? 32 : (st == 1 ? 42 : 46);
        int bb = (st == 2) ? 108 : (st == 1 ? 78 : 66);
        static const float lx[4] = { 0.26f, 0.04f, -0.22f, -0.46f };
        for (int pose = 0; pose < 3; pose++) { /* 0=Neutral, 1=Walk Gait A, 2=Walk Gait B */
            mb_t b; mb_init(&b, 240, 340);
            float body_tilt = (pose == 1) ? 0.04f * sc : (pose == 2 ? -0.02f * sc : 0.0f);
            /* Bulbous rear abdomen (with bright warning chevron stripe!) */
            mb_box(&b, -0.78f*sc, 0.34f*sc + body_tilt, -0.48f*sc, -0.08f*sc, 0.96f*sc + body_tilt, 0.48f*sc, br, bg, bb);
            mb_box(&b, -0.64f*sc, 0.90f*sc + body_tilt, -0.26f*sc, -0.24f*sc, 1.04f*sc + body_tilt, 0.26f*sc,
                   (st == 2) ? 245 : 148, (st == 2) ? 72 : 238, (st == 2) ? 186 : 82);
            /* Front cephalothorax + 4 glowing venom-green/amber eyes + fangs! */
            mb_box(&b, -0.10f*sc, 0.30f*sc, -0.34f*sc,  0.44f*sc, 0.72f*sc, 0.34f*sc, br + 12, bg + 8, bb + 12);
            mb_box(&b,  0.40f*sc, 0.48f*sc, -0.22f*sc,  0.50f*sc, 0.62f*sc, -0.08f*sc, 168, 255, 76);
            mb_box(&b,  0.40f*sc, 0.48f*sc,  0.08f*sc,  0.50f*sc, 0.62f*sc,  0.22f*sc, 168, 255, 76);
            /* Venom Mandibles / Fore-arms */
            float m_off = (pose == 1) ? 0.05f * sc : (pose == 2 ? -0.04f * sc : 0.0f);
            mb_box(&b,  0.42f*sc, 0.20f*sc + m_off, -0.26f*sc,  0.72f*sc, 0.40f*sc + m_off, -0.10f*sc, 34, 28, 40);
            mb_box(&b,  0.42f*sc, 0.20f*sc - m_off,  0.10f*sc,  0.72f*sc, 0.40f*sc - m_off,  0.26f*sc, 34, 28, 40);
            mb_box(&b,  0.64f*sc, 0.14f*sc + m_off, -0.22f*sc,  0.76f*sc, 0.28f*sc + m_off, -0.12f*sc, 128, 255, 92);
            mb_box(&b,  0.64f*sc, 0.14f*sc - m_off,  0.12f*sc,  0.76f*sc, 0.28f*sc - m_off,  0.22f*sc, 128, 255, 92);
            /* Boss crown crest on Spider Queen! */
            if (st == 2) {
                mb_box(&b, -0.05f*sc, 0.72f*sc, -0.28f*sc, 0.28f*sc, 1.02f*sc, 0.28f*sc, 232, 186, 62);
            }
            /* 8 Articulated Bent Spider Legs (Alternating Tetrapod Walking Gait!) */
            for (int lg = 0; lg < 4; lg++) {
                float base_x = lx[lg] * sc;
                for (int side = -1; side <= 1; side += 2) {
                    float s = (float)side;
                    /* Tetrapod group: (lg even & left) or (lg odd & right) move together! */
                    bool grp_a = (((lg & 1) == 0) == (side < 0));
                    float swing_x = 0.0f, lift_y = 0.0f, knee_z = 0.0f;
                    if (pose == 1) {
                        if (grp_a) { swing_x =  0.18f * sc; lift_y = 0.22f * sc; knee_z =  0.08f * sc; }
                        else       { swing_x = -0.15f * sc; lift_y = 0.00f;      knee_z = -0.04f * sc; }
                    } else if (pose == 2) {
                        if (grp_a) { swing_x = -0.15f * sc; lift_y = 0.00f;      knee_z = -0.04f * sc; }
                        else       { swing_x =  0.18f * sc; lift_y = 0.22f * sc; knee_z =  0.08f * sc; }
                    }
                    float x_hip  = base_x + swing_x * 0.35f;
                    float x_foot = base_x + swing_x;
                    float z_knee = s * (0.82f * sc + knee_z);
                    float z_foot = s * (0.94f * sc + knee_z);
                    /* Upper femur rising out from body */
                    mb_box(&b, x_hip - 0.07f*sc, 0.44f*sc + lift_y * 0.65f, s * 0.30f*sc,
                               x_hip + 0.07f*sc, 0.66f*sc + lift_y,         z_knee, 46, 38, 56);
                    /* Lower tibia stepping forward/back & lifting cleanly during stride! */
                    mb_box(&b, x_foot - 0.06f*sc, lift_y,                   s * (0.76f * sc + knee_z),
                               x_foot + 0.06f*sc, 0.58f*sc + lift_y * 0.85f, z_foot, 30, 24, 38);
                }
            }
            e3d_mesh *sm = mb_finish(&b, 35.0f);
            if (pose == 0) {
                if (st == 0) g_mesh.spider = sm;
                else if (st == 1) g_mesh.spider_mb = sm;
                else g_mesh.spider_boss = sm;
            } else if (pose == 1) {
                g_mesh.spider_w1[st] = sm;
            } else {
                g_mesh.spider_w2[st] = sm;
            }
        }
    }

    /* 3D Pure-Quad Merfolk Family (Sculpted Scales, Fin Ears, Shell Armor & Forked Tail Fluke!) */
    g_mesh.merman       = sp_build_mer_m_mesh(1.02f, 0);
    g_mesh.merwoman     = sp_build_mer_f_mesh(1.02f, 0);
    g_mesh.merfolk_mb   = sp_build_mer_m_mesh(1.38f, 0);
    g_mesh.merfolk_boss = sp_build_mer_f_mesh(1.68f, 0);

    /* 3D Pure-Quad Desert Lamia Family (Sculpted Coiled Serpent Tail, Cobra Hood & Golden Circlet!) */
    g_mesh.lamia_m      = sp_build_lamia_m_mesh(1.02f, 0);
    g_mesh.lamia_f      = sp_build_lamia_f_mesh(1.02f, 0);
    g_mesh.lamia_mb     = sp_build_lamia_m_mesh(1.38f, 0);
    g_mesh.lamia_boss   = sp_build_lamia_f_mesh(1.68f, 0);

    /* 3D Arrow, Magic Bolt, Spider Venom Spit & Bone-Quake Shockwave Ring */
    {
        mb_t b; mb_init(&b, 48, 64);
        mb_box(&b, -0.55f, -0.05f, -0.05f, 0.55f, 0.05f, 0.05f, 178, 128, 72);
        mb_box(&b,  0.50f, -0.11f, -0.11f, 0.82f, 0.11f, 0.11f, 236, 242, 252);
        mb_box(&b, -0.68f, -0.14f, -0.04f, -0.45f, 0.14f, 0.04f, 228, 74, 58);
        g_mesh.arrow_3d = mb_finish(&b, 20.0f);
    }
    g_mesh.magic_bolt = e3d_mesh_sphere(0.32f, 6, 4, 110, 214, 255);
    g_mesh.venom_spit = e3d_mesh_sphere(0.34f, 6, 4, 128, 255, 86);
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -1.0f, 0.05f, -1.0f,  1.0f, 0.35f, -0.78f, 255, 198, 72);
        mb_box(&b, -1.0f, 0.05f,  0.78f, 1.0f, 0.35f,  1.0f,  255, 198, 72);
        mb_box(&b, -1.0f, 0.05f, -0.78f, -0.78f, 0.35f, 0.78f, 255, 198, 72);
        mb_box(&b,  0.78f, 0.05f, -0.78f, 1.0f, 0.35f, 0.78f, 255, 198, 72);
        g_mesh.shock_ring = mb_finish(&b, 20.0f);
    }

    /* ── Vampire Lord Character (Model 12: Pale Face, Fangs, High Crimson-Lined Cloak!) ── */
    {
        mb_t b; mb_init(&b, 220, 310);
        mb_box(&b, -0.14f, 0.00f, -0.22f, 0.16f, 0.72f, -0.04f, 28, 26, 36);
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.16f, 0.72f,  0.22f, 28, 26, 36);
        mb_taper_torso(&b, 0.70f, 1.48f, 0.20f, 0.25f, 0.25f, 0.31f, 0x221C2Au);
        mb_box(&b,  0.19f, 0.92f, -0.10f, 0.27f, 1.44f, 0.10f, 168, 24, 34);
        mb_box(&b,  0.24f, 1.24f, -0.05f, 0.29f, 1.34f, 0.05f, 244, 204, 62);
        mb_box(&b, -0.34f, 0.18f, -0.34f, -0.22f, 1.48f, 0.34f, 22, 18, 28);
        mb_box(&b, -0.24f, 0.22f, -0.30f, -0.18f, 1.46f, 0.30f, 152, 20, 32);
        mb_box(&b, -0.32f, 1.44f, -0.32f, -0.10f, 1.98f, 0.32f, 148, 22, 34);
        mb_box(&b, -0.10f, 0.88f, -0.44f, 0.14f, 1.42f, -0.28f, 34, 28, 42);
        mb_box(&b, -0.10f, 0.88f,  0.28f, 0.14f, 1.42f,  0.44f, 34, 28, 42);
        mb_box(&b, -0.08f, 0.76f, -0.42f, 0.12f, 0.90f, -0.30f, 228, 224, 232);
        mb_box(&b, -0.08f, 0.76f,  0.30f, 0.12f, 0.90f,  0.42f, 228, 224, 232);
        mb_box(&b, -0.20f, 1.50f, -0.20f, 0.22f, 1.94f, 0.20f, 232, 226, 236);
        mb_box(&b, -0.22f, 1.84f, -0.22f, 0.22f, 2.02f, 0.22f, 20, 18, 26);
        mb_box(&b,  0.18f, 1.78f, -0.06f, 0.24f, 1.88f, 0.06f, 20, 18, 26);
        mb_box(&b,  0.20f, 1.71f, -0.13f, 0.25f, 1.78f, -0.05f, 236, 36, 48);
        mb_box(&b,  0.20f, 1.71f,  0.05f, 0.25f, 1.78f,  0.13f, 236, 36, 48);
        mb_box(&b,  0.20f, 1.56f, -0.09f, 0.24f, 1.62f,  0.09f, 118, 24, 34);
        mb_box(&b,  0.22f, 1.54f, -0.08f, 0.26f, 1.60f, -0.05f, 255, 255, 255);
        mb_box(&b,  0.22f, 1.54f,  0.05f, 0.26f, 1.60f,  0.08f, 255, 255, 255);
        g_mesh.vampire = mb_finish(&b, 30.0f);
    }

    /* ── Nocturnal Zombie Villager NPC (Model 13: Olive Undead Skin, Shambling Arms!) ── */
    {
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -0.14f, 0.00f, -0.22f, 0.14f, 0.68f, -0.04f, 68, 62, 54);
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.14f, 0.68f,  0.22f, 62, 58, 52);
        mb_taper_torso(&b, 0.66f, 1.40f, 0.20f, 0.25f, 0.24f, 0.29f, 0x5A6650u);
        mb_box(&b, -0.18f, 0.72f, -0.24f, 0.24f, 0.94f, 0.24f, 92, 74, 54);
        mb_box(&b, -0.04f, 1.12f, -0.42f, 0.56f, 1.30f, -0.26f, 94, 108, 82);
        mb_box(&b, -0.04f, 1.14f,  0.26f, 0.56f, 1.32f,  0.42f, 94, 108, 82);
        mb_box(&b,  0.52f, 1.10f, -0.40f, 0.66f, 1.26f, -0.28f, 128, 152, 106);
        mb_box(&b,  0.52f, 1.12f,  0.28f, 0.66f, 1.28f,  0.40f, 128, 152, 106);
        mb_box(&b, -0.18f, 1.42f, -0.20f, 0.24f, 1.86f, 0.20f, 132, 156, 108);
        mb_box(&b, -0.20f, 1.78f, -0.21f, 0.22f, 1.92f, 0.21f, 56, 52, 46);
        mb_box(&b,  0.21f, 1.62f, -0.14f, 0.27f, 1.71f, -0.05f, 242, 232, 118);
        mb_box(&b,  0.21f, 1.62f,  0.05f, 0.27f, 1.71f,  0.14f, 242, 232, 118);
        mb_box(&b,  0.22f, 1.48f, -0.09f, 0.26f, 1.54f,  0.09f, 64, 72, 54);
        g_mesh.zombie_npc = mb_finish(&b, 30.0f);
    }

    /* ── Outdoor A-Frame Canvas Camp Tent (Outdoor NPCs & Player Camping!) ── */
    {
        mb_t b; mb_init(&b, 120, 160);
        mb_roof_t(&b, -1.45f, 0.02f, -1.75f, 1.45f, 2.05f, 1.75f, 212, 194, 152, TEX_WOOL);
        mb_box(&b, -0.07f, 0.00f, -1.82f, 0.07f, 2.12f, -1.68f, 108, 72, 40);
        mb_box(&b, -0.07f, 0.00f,  1.68f, 0.07f, 2.12f,  1.82f, 108, 72, 40);
        mb_box(&b, -0.58f, 0.02f, 1.66f, 0.58f, 1.25f, 1.80f, 34, 28, 24);
        mb_box(&b, -0.45f, 0.04f, -1.20f, 0.45f, 0.22f, 1.30f, 64, 118, 168);
        g_mesh.tent = mb_finish(&b, 25.0f);
    }

    /* ── Gothic Vampire Throne on Crimson-Carpeted Stone Dais (Castle F1!) ── */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box_t(&b, -2.10f, 0.00f, -1.60f, 2.10f, 0.34f, 1.80f, 76, 74, 86, TEX_CASTLE_WALL, 96, 32, true);
        mb_box(&b,   -1.05f, 0.32f, -1.30f, 1.05f, 0.38f, 2.10f, 152, 22, 34);
        mb_box(&b, -0.82f, 0.34f, -0.70f, 0.82f, 0.96f, 0.65f, 44, 40, 52);
        mb_box(&b, -0.74f, 0.96f, -0.62f, 0.74f, 1.12f, 0.58f, 168, 24, 38);
        mb_box(&b, -0.86f, 0.96f, -0.76f, 0.86f, 3.10f, -0.46f, 36, 32, 46);
        mb_box(&b, -0.68f, 1.12f, -0.48f, 0.68f, 2.86f, -0.36f, 156, 22, 36);
        mb_box(&b, -0.92f, 0.96f, -0.62f, -0.68f, 1.52f, 0.62f, 48, 44, 58);
        mb_box(&b,  0.68f, 0.96f, -0.62f,  0.92f, 1.52f, 0.62f, 48, 44, 58);
        mb_box(&b, -0.32f, 3.08f, -0.68f, 0.32f, 3.55f, -0.50f, 232, 186, 56);
        g_mesh.throne = mb_finish(&b, 20.0f);
    }

    /* ── Ornate Ebony & Crimson-Lined Vampire Coffin (Castle F2 Bedroom!) ── */
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box_t(&b, -1.25f, 0.00f, -1.95f, 1.25f, 0.24f, 1.95f, 72, 68, 80, TEX_CASTLE_WALL, 64, 64, true);
        mb_box(&b, -0.82f, 0.24f, -1.55f, 0.82f, 0.92f, 1.55f, 34, 26, 34);
        mb_box(&b, -0.70f, 0.86f, -1.42f, 0.70f, 0.98f, 1.42f, 162, 22, 34);
        mb_box(&b, -0.86f, 0.84f, -1.60f, 0.86f, 0.96f, -1.48f, 224, 178, 52);
        mb_box(&b, -0.86f, 0.84f,  1.48f, 0.86f, 0.96f,  1.60f, 224, 178, 52);
        mb_box(&b, -1.32f, 0.24f, -1.52f, -0.86f, 1.08f, 1.52f, 42, 32, 42);
        mb_box(&b, -1.36f, 0.56f, -0.65f, -1.28f, 0.72f, 0.65f, 224, 178, 52);
        g_mesh.coffin = mb_finish(&b, 20.0f);
    }

    /* ── Heavy Iron-Barred Dungeon Wolf Cage (Castle Basement!) ── */
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box(&b, -1.55f, 0.00f, -1.55f, 1.55f, 0.14f, 1.55f, 66, 66, 74);
        mb_box(&b, -1.55f, 2.38f, -1.55f, 1.55f, 2.54f, 1.55f, 54, 54, 62);
        for (int s = -2; s <= 2; s++) {
            float o = (float)s * 0.72f;
            mb_box(&b, o - 0.05f, 0.14f, -1.52f, o + 0.05f, 2.38f, -1.42f, 52, 54, 64);
            mb_box(&b, o - 0.05f, 0.14f,  1.42f, o + 0.05f, 2.38f,  1.52f, 52, 54, 64);
            if (s != -2 && s != 2) {
                mb_box(&b, -1.52f, 0.14f, o - 0.05f, -1.42f, 2.38f, o + 0.05f, 52, 54, 64);
                mb_box(&b,  1.42f, 0.14f, o - 0.05f,  1.52f, 2.38f, o + 0.05f, 52, 54, 64);
            }
        }
        g_mesh.cage = mb_finish(&b, 20.0f);
    }

    /* ── Dungeon Torture Rack / Wooden Stocks & Iron Chains (Castle Basement!) ── */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box_t(&b, -1.35f, 0.00f, -0.75f, -1.12f, 0.92f, -0.52f, 94, 58, 34, TEX_TIMBER_WALL, 32, 64, true);
        mb_box_t(&b,  1.12f, 0.00f, -0.75f,  1.35f, 0.92f, -0.52f, 94, 58, 34, TEX_TIMBER_WALL, 32, 64, true);
        mb_box_t(&b, -1.35f, 0.00f,  0.52f, -1.12f, 0.92f,  0.75f, 94, 58, 34, TEX_TIMBER_WALL, 32, 64, true);
        mb_box_t(&b,  1.12f, 0.00f,  0.52f,  1.35f, 0.92f,  0.75f, 94, 58, 34, TEX_TIMBER_WALL, 32, 64, true);
        mb_box_t(&b, -1.42f, 0.86f, -0.82f,  1.42f, 1.06f,  0.82f, 108, 68, 40, TEX_WOOD_FLOOR, 64, 64, false);
        mb_box(&b, -1.52f, 1.06f, -0.68f, -1.26f, 1.32f, 0.68f, 64, 66, 76);
        mb_box(&b,  1.26f, 1.06f, -0.68f,  1.52f, 1.32f, 0.68f, 64, 66, 76);
        mb_box(&b, -0.95f, 1.06f, -0.45f, -0.72f, 1.24f, 0.45f, 82, 84, 96);
        mb_box(&b,  0.72f, 1.06f, -0.45f,  0.95f, 1.24f, 0.45f, 82, 84, 96);
        g_mesh.torture_rack = mb_finish(&b, 20.0f);
    }

    /* ── Carved Stone Castle Staircase (Visual F1 <-> F2 <-> Basement Stairwell!) ── */
    {
        mb_t b; mb_init(&b, 160, 220);
        for (int s = 0; s < 6; s++) {
            float y1 = 0.42f * (float)(s + 1);
            float z0 = -1.65f + (float)s * 0.55f;
            float z1 = z0 + 0.58f;
            mb_box_t(&b, -1.35f, 0.0f, z0, 1.35f, y1, z1, 106, 106, 118, TEX_CASTLE_WALL, 64, 32, true);
        }
        mb_box_t(&b, -1.55f, 0.0f, -1.65f, -1.32f, 2.75f, 1.75f, 84, 84, 96, TEX_STONE_WALL, 64, 64, true);
        mb_box_t(&b,  1.32f, 0.0f, -1.65f,  1.55f, 2.75f, 1.75f, 84, 84, 96, TEX_STONE_WALL, 64, 64, true);
        g_mesh.stairs = mb_finish(&b, 20.0f);
    }

    /* ── Snarling Grey Dungeon Wolf (Basement Wolf Cages!) ── */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box(&b, -0.52f, 0.00f, -0.24f, -0.34f, 0.56f, -0.08f, 94, 96, 104);
        mb_box(&b, -0.52f, 0.00f,  0.08f, -0.34f, 0.56f,  0.24f, 94, 96, 104);
        mb_box(&b,  0.34f, 0.00f, -0.24f,  0.52f, 0.56f, -0.08f, 94, 96, 104);
        mb_box(&b,  0.34f, 0.00f,  0.08f,  0.52f, 0.56f,  0.24f, 94, 96, 104);
        mb_box(&b, -0.58f, 0.48f, -0.28f, 0.58f, 1.02f, 0.28f, 112, 114, 122);
        mb_box(&b,  0.26f, 0.62f, -0.32f, 0.66f, 1.14f, 0.32f, 134, 136, 144);
        mb_box(&b, -0.96f, 0.68f, -0.10f, -0.56f, 0.94f, 0.10f, 88, 90, 98);
        mb_box(&b,  0.56f, 0.84f, -0.22f, 0.94f, 1.24f, 0.22f, 116, 118, 128);
        mb_box(&b,  0.88f, 0.86f, -0.14f, 1.18f, 1.08f, 0.14f, 98, 100, 108);
        mb_box(&b,  0.62f, 1.24f, -0.20f, 0.74f, 1.44f, -0.08f, 86, 88, 96);
        mb_box(&b,  0.62f, 1.24f,  0.08f, 0.74f, 1.44f,  0.20f, 86, 88, 96);
        mb_box(&b,  0.86f, 1.06f, -0.18f, 0.96f, 1.15f, -0.08f, 255, 206, 48);
        mb_box(&b,  0.86f, 1.06f,  0.08f, 0.96f, 1.15f,  0.18f, 255, 206, 48);
        mb_box(&b,  1.06f, 0.82f, -0.10f, 1.14f, 0.88f, -0.05f, 255, 255, 255);
        mb_box(&b,  1.06f, 0.82f,  0.05f, 1.14f, 0.88f,  0.10f, 255, 255, 255);
        g_mesh.wolf = mb_finish(&b, 30.0f);
    }

    /* ── Timber Ferry Pier / Dock (extends from shore x=-1.6 out to sea x=+4.8 w/ Harbor Lantern!) ── */
    {
        mb_t b; mb_init(&b, 200, 280);
        /* Planked wooden deck elevated cleanly above gentle surf */
        mb_box_t(&b, -1.60f, 0.28f, -1.60f, 4.80f, 0.50f, 1.60f, 152, 108, 66, TEX_WOOD_FLOOR, 64, 64, false);
        /* Side timber curbstones */
        mb_box_t(&b, -1.60f, 0.50f, -1.62f, 4.80f, 0.64f, -1.42f, 118, 82, 48, TEX_BARK, 32, 64, true);
        mb_box_t(&b, -1.60f, 0.50f,  1.42f, 4.80f, 0.64f,  1.62f, 118, 82, 48, TEX_BARK, 32, 64, true);
        /* 6 Sturdy Underwater Support Pilings + Mooring Bollards */
        static const float px_p[3] = { -1.10f, 1.80f, 4.45f };
        for (int k = 0; k < 3; k++) {
            mb_box_t(&b, px_p[k] - 0.22f, -1.75f, -1.55f, px_p[k] + 0.22f, 0.98f, -1.15f, 92, 64, 38, TEX_BARK, 32, 64, true);
            mb_box_t(&b, px_p[k] - 0.22f, -1.75f,  1.15f, px_p[k] + 0.22f, 0.98f,  1.55f, 92, 64, 38, TEX_BARK, 32, 64, true);
            /* Coiled rope collar on mooring posts */
            mb_box(&b, px_p[k] - 0.25f, 0.66f, -1.58f, px_p[k] + 0.25f, 0.82f, -1.12f, 206, 178, 122);
            mb_box(&b, px_p[k] - 0.25f, 0.66f,  1.12f, px_p[k] + 0.25f, 0.82f,  1.58f, 206, 178, 122);
        }
        /* Tall Harbor Lantern Beacon Post on seaward corner so every Ferry Dock is unmistakable! */
        mb_box_t(&b, 4.30f, 0.50f, 1.24f, 4.58f, 3.25f, 1.52f, 76, 54, 36, TEX_BARK, 32, 64, true);
        mb_box(&b, 3.72f, 3.05f, 1.28f, 4.56f, 3.25f, 1.48f, 64, 68, 78);
        mb_box(&b, 3.68f, 2.52f, 1.18f, 4.10f, 3.05f, 1.58f, 255, 224, 118); /* Glowing beacon glass */
        mb_box(&b, 3.62f, 3.05f, 1.12f, 4.16f, 3.20f, 1.64f, 44, 48, 56);
        g_mesh.dock = mb_finish(&b, 20.0f);
    }

    /* ── Coastal Wooden Ferry Sailboat (Forward = +X! Hull, benches, tall mast, striped sail, bow lantern!) ── */
    {
        mb_t b; mb_init(&b, 260, 360);
        /* Main Oak Hull Floor & Gunwales (open cockpit deck so passenger stands clearly inside!) */
        mb_box_t(&b, -2.55f, -0.28f, -1.38f, 2.15f, 0.24f,  1.38f, 134, 88, 50, TEX_WOOD_FLOOR, 64, 64, false);
        mb_box_t(&b, -2.65f,  0.18f, -1.48f, 2.20f, 0.72f, -1.20f, 114, 72, 38, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -2.65f,  0.18f,  1.20f, 2.20f, 0.72f,  1.48f, 114, 72, 38, TEX_TIMBER_WALL, 64, 32, true);
        /* Coastal Sky-Blue Hull Trim Stripe along outer gunwales */
        mb_box(&b, -2.68f, 0.50f, -1.51f, 2.22f, 0.66f, -1.46f, 62, 146, 212);
        mb_box(&b, -2.68f, 0.50f,  1.46f, 2.22f, 0.66f,  1.51f, 62, 146, 212);
        /* Raised Stern Transom & Captain's Helm Deck + Wooden Tiller! */
        mb_box_t(&b, -2.72f, -0.22f, -1.42f, -1.65f, 0.88f, 1.42f, 104, 66, 36, TEX_TIMBER_WALL, 64, 32, true);
        mb_box(&b, -2.88f, 0.55f, -0.10f, -1.45f, 0.72f, 0.10f, 162, 114, 66); /* Rudder tiller */
        /* Tapered Pointed Bow Prow (+X) + Brass Bow Lantern! */
        mb_box_t(&b, 2.15f, -0.20f, -1.06f, 2.85f, 0.76f, 1.06f, 118, 76, 42, TEX_TIMBER_WALL, 48, 32, true);
        mb_box_t(&b, 2.85f, -0.05f, -0.58f, 3.45f, 0.82f, 0.58f, 128, 84, 46, TEX_TIMBER_WALL, 32, 32, true);
        mb_box(&b, 3.20f, 0.78f, -0.12f, 3.95f, 0.94f, 0.12f, 142, 98, 56); /* Bowsprit spar */
        mb_box(&b, 3.55f, 0.92f, -0.20f, 3.92f, 1.36f, 0.20f, 255, 226, 118); /* Glowing Bow Lantern! */
        /* Passenger Wooden Side Benches */
        mb_box_t(&b, -1.35f, 0.24f, -1.18f, 1.65f, 0.50f, -0.78f, 168, 124, 76, TEX_WOOD_FLOOR, 48, 32, false);
        mb_box_t(&b, -1.35f, 0.24f,  0.78f, 1.65f, 0.50f,  1.18f, 168, 124, 76, TEX_WOOD_FLOOR, 48, 32, false);
        /* Tall Central Mast + Yardarm + Billowing Cream & Coastal-Blue Square Sail + Red Pennant! */
        mb_box_t(&b, 0.52f, 0.24f, -0.14f, 0.84f, 5.15f, 0.14f, 112, 74, 40, TEX_BARK, 32, 64, true);
        mb_box(&b, 0.58f, 4.35f, -1.95f, 0.78f, 4.54f, 1.95f, 102, 66, 36); /* Top yardarm */
        mb_box(&b, 0.62f, 1.95f, -1.85f, 0.76f, 2.10f, 1.85f, 102, 66, 36); /* Bottom boom */
        /* Billowing Sail (slightly forward-curved in 3 bands so it looks filled with sea breeze!) */
        mb_box_t(&b, 0.76f, 3.65f, -1.82f, 0.98f, 4.40f, 1.82f, 248, 244, 232, TEX_WHITEWASH, 64, 64, true);
        mb_box(&b,   0.92f, 2.85f, -1.84f, 1.14f, 3.68f, 1.84f,  52, 134, 206); /* Bold sea-blue stripe! */
        mb_box_t(&b, 0.78f, 2.08f, -1.82f, 1.00f, 2.88f, 1.82f, 248, 244, 232, TEX_WHITEWASH, 64, 64, true);
        /* Fluttering Crimson Masthead Pennant Flag */
        mb_box(&b, -0.35f, 4.92f, -0.06f, 0.65f, 5.26f, 0.06f, 214, 52, 58);
        mb_box(&b, -0.78f, 4.98f, -0.05f, -0.32f, 5.20f, 0.05f, 236, 78, 72);
        g_mesh.ferry_boat = mb_finish(&b, 20.0f);
    }

    /* ── Captain Barnacle (Friendly Ferryman standing at the Boat's Stern Helm! Forward = +X) ── */
    {
        mb_t b; mb_init(&b, 180, 260);
        /* Sea Boots & Trousers */
        mb_box(&b, -0.14f, 0.00f, -0.22f, 0.14f, 0.66f, -0.04f, 44, 52, 68);
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.14f, 0.66f,  0.22f, 44, 52, 68);
        mb_box(&b, -0.16f, 0.00f, -0.23f, 0.18f, 0.24f, -0.03f, 32, 26, 22);
        mb_box(&b, -0.16f, 0.00f,  0.03f, 0.18f, 0.24f,  0.23f, 32, 26, 22);
        /* Navy Captain Pea-Coat + Gold Brass Buttons & Scarf */
        mb_box(&b, -0.22f, 0.64f, -0.30f, 0.22f, 1.38f, 0.30f, 34, 64, 114);
        mb_box(&b,  0.20f, 0.80f, -0.12f, 0.25f, 1.24f, 0.12f, 238, 198, 78); /* Brass buttons/trim */
        mb_box(&b, -0.20f, 1.28f, -0.24f, 0.24f, 1.42f, 0.24f, 212, 168, 56); /* Warm yellow scarf */
        /* Left arm gripping tiller, Right arm raised in friendly sailor wave! */
        mb_box(&b, -0.08f, 0.84f, -0.44f, 0.36f, 1.18f, -0.26f, 34, 64, 114);
        mb_box(&b,  0.26f, 0.86f, -0.42f, 0.42f, 1.02f, -0.28f, 224, 178, 142);
        mb_box(&b, -0.08f, 1.14f,  0.26f, 0.18f, 1.66f,  0.44f, 34, 64, 114);
        mb_box(&b, -0.04f, 1.64f,  0.28f, 0.16f, 1.82f,  0.42f, 224, 178, 142);
        /* Weathered Sailor Head, Bright Eyes, Friendly Grey Captain's Beard & Navy Peaked Cap! */
        mb_box(&b, -0.22f, 1.42f, -0.22f, 0.22f, 1.86f, 0.22f, 226, 180, 144);
        mb_box(&b,  0.18f, 1.40f, -0.18f, 0.26f, 1.58f, 0.18f, 206, 212, 220); /* Captain's beard! */
        mb_box(&b,  0.20f, 1.64f, -0.12f, 0.25f, 1.72f, -0.05f, 28, 34, 46);   /* Eyes */
        mb_box(&b,  0.20f, 1.64f,  0.05f, 0.25f, 1.72f,  0.12f, 28, 34, 46);
        /* Captain's Visor Cap w/ Gold Anchor Badge */
        mb_box(&b, -0.26f, 1.84f, -0.26f, 0.34f, 1.94f, 0.26f, 24, 34, 54);    /* Visor brim */
        mb_box(&b, -0.25f, 1.94f, -0.25f, 0.25f, 2.12f, 0.25f, 248, 248, 252); /* White cap crown */
        mb_box(&b,  0.22f, 1.96f, -0.08f, 0.28f, 2.06f, 0.08f, 255, 214, 72);  /* Gold emblem */
        g_mesh.ferryman = mb_finish(&b, 30.0f);
    }

    /* ── Solid 6m Stone Ring Curtain Wall with Crenellated Battlements! ── */
    {
        mb_t b; mb_init(&b, 260, 380);
        /* 4 subdivided 1.55m bays so even wide stretched walls stay crisp with zero texture warping! */
        for (int s = 0; s < 4; s++) {
            float sx0 = -3.10f + (float)s * 1.55f;
            float sx1 = sx0 + 1.55f;
            mb_box_t(&b, sx0, -0.40f, -0.92f, sx1, 4.55f, 0.92f, 112, 112, 124, TEX_CASTLE_WALL, 32, 64, true);
            mb_box_t(&b, sx0,  4.45f, -1.08f, sx1, 4.78f, 1.08f,  92,  94, 106, TEX_STONE_WALL,  32, 16, true);
        }
        /* Crenellated Battlements (4 merlons on front & back parapet with crisp embrasure gaps!) */
        for (int m = 0; m < 4; m++) {
            float x0 = -2.85f + (float)m * 1.56f;
            float x1 = x0 + 0.96f;
            mb_box_t(&b, x0, 4.78f,  0.66f, x1, 5.55f,  1.06f, 118, 118, 130, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b, x0, 4.78f, -1.06f, x1, 5.55f, -0.66f, 118, 118, 130, TEX_CASTLE_WALL, 32, 32, true);
        }
        g_mesh.castle_wall = mb_finish(&b, 85.0f);
    }

    /* ── Massive Square Corner Castle Tower with 4-Sided Battlements & Crimson Banner! ── */
    {
        mb_t b; mb_init(&b, 240, 340);
        /* Broad stone plinth + tall 5.6m x 5.6m x 7.0m square tower shaft */
        mb_box_t(&b, -3.00f, -0.50f, -3.00f, 3.00f, 1.25f, 3.00f,  92,  92, 104, TEX_STONE_WALL, 64, 32, true);
        mb_box_t(&b, -2.75f,  1.25f, -2.75f, 2.75f, 6.85f, 2.75f, 112, 112, 124, TEX_CASTLE_WALL, 64, 64, true);
        /* Overhanging battlemented turret crown */
        mb_box_t(&b, -3.05f, 6.65f, -3.05f, 3.05f, 7.12f, 3.05f,  88,  90, 102, TEX_STONE_WALL, 64, 16, true);
        /* Crenellated merlons around all 4 sides of the tower crown! */
        for (int m = 0; m < 4; m++) {
            float p0 = -2.90f + (float)m * 1.62f;
            float p1 = p0 + 0.94f;
            mb_box_t(&b, p0, 7.12f,  2.55f, p1, 8.02f,  3.05f, 120, 120, 132, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b, p0, 7.12f, -3.05f, p1, 8.02f, -2.55f, 120, 120, 132, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b, -3.05f, 7.12f, p0, -2.55f, 8.02f, p1, 120, 120, 132, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b,  2.55f, 7.12f, p0,  3.05f, 8.02f, p1, 120, 120, 132, TEX_CASTLE_WALL, 32, 32, true);
        }
        /* Narrow dark arrow-slit windows + warm candlelit upper lancets */
        mb_box(&b, -0.22f, 4.20f,  2.74f, 0.22f, 5.45f,  2.82f, 232, 162, 68);
        mb_box(&b, -0.22f, 4.20f, -2.82f, 0.22f, 5.45f, -2.74f, 232, 162, 68);
        mb_box(&b,  2.74f, 4.20f, -0.22f, 2.82f, 5.45f,  0.22f, 232, 162, 68);
        mb_box(&b, -2.82f, 4.20f, -0.22f, -2.74f, 5.45f, 0.22f, 232, 162, 68);
        /* Vampire Crimson Wall Banner + Roof Pennant Pole */
        mb_box(&b, -0.58f, 2.10f, 2.74f, 0.58f, 3.85f, 2.84f, 154, 24, 34);
        mb_box(&b, -0.06f, 7.12f, -0.06f, 0.06f, 9.65f, 0.06f, 52, 54, 64);
        mb_box(&b,  0.06f, 8.85f, -0.05f, 1.45f, 9.55f, 0.05f, 178, 28, 38);
        g_mesh.castle_tower = mb_finish(&b, 20.0f);
    }

    /* ── Towering Central Gothic Castle Keep (12m x 10m x 11m w/ Battlements & Twin Spires!) ── */
    {
        mb_t b; mb_init(&b, 320, 440);
        /* Main Lower Citadel Keep (12.4m x 10.4m x 6.4m) */
        mb_box_t(&b, -6.20f, -0.50f, -5.20f, 6.20f, 6.40f, 5.20f, 104, 104, 118, TEX_CASTLE_WALL, 64, 64, true);
        /* Lower Keep Battlement Parapet Ledge & Merlons */
        mb_box_t(&b, -6.45f, 6.25f, -5.45f, 6.45f, 6.65f, 5.45f, 86, 88, 100, TEX_STONE_WALL, 64, 16, true);
        for (int m = 0; m < 6; m++) {
            float x0 = -6.10f + (float)m * 2.15f;
            mb_box_t(&b, x0, 6.65f,  4.95f, x0 + 1.25f, 7.45f,  5.45f, 118, 118, 132, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b, x0, 6.65f, -5.45f, x0 + 1.25f, 7.45f, -4.95f, 118, 118, 132, TEX_CASTLE_WALL, 32, 32, true);
        }
        /* Upper Second-Floor Keep Hall (Bedroom & Gallery — 8.2m x 6.4m, y=6.4..10.2m!) */
        mb_box_t(&b, -4.10f, 6.40f, -3.20f, 4.10f, 10.20f, 3.20f, 96, 96, 112, TEX_CASTLE_WALL, 64, 64, true);
        /* Steep Dark Slate Gothic Roof over Upper Keep */
        mb_box(&b, -4.45f, 10.15f, -3.55f, 4.45f, 10.75f, 3.55f, 46, 48, 62);
        mb_box(&b, -3.65f, 10.75f, -2.65f, 3.65f, 11.65f, 2.65f, 42, 44, 58);
        mb_box(&b, -2.45f, 11.65f, -1.65f, 2.45f, 12.45f, 1.65f, 38, 40, 54);
        /* Twin Flanking Gothic Keep Spires (West & East corners of Upper Keep!) */
        for (int side = -1; side <= 1; side += 2) {
            float sx = (float)side * 4.55f;
            mb_box_t(&b, sx - 1.35f, 6.40f, -1.35f, sx + 1.35f, 11.40f, 1.35f, 108, 108, 122, TEX_CASTLE_WALL, 48, 64, true);
            mb_box(&b, sx - 1.55f, 11.40f, -1.55f, sx + 1.55f, 12.20f, 1.55f, 44, 46, 62);
            mb_box(&b, sx - 1.05f, 12.20f, -1.05f, sx + 1.05f, 13.30f, 1.05f, 38, 40, 56);
            mb_box(&b, sx - 0.52f, 13.30f, -0.52f, sx + 0.52f, 14.35f, 0.52f, 34, 36, 52);
            mb_box(&b, sx - 0.14f, 14.35f, -0.14f, sx + 0.14f, 15.20f, 0.14f, 178, 32, 44); /* Crimson spire tip! */
        }
        /* Grand Iron-Bound Double Keep Doors facing South (+Z) + Crimson Gothic Stained Windows! */
        mb_box(&b, -1.75f, 0.00f, 5.16f, 1.75f, 3.65f, 5.34f, 48, 32, 24);
        mb_box(&b, -1.95f, 0.00f, 5.14f, -1.70f, 3.85f, 5.38f, 68, 70, 80);
        mb_box(&b,  1.70f, 0.00f, 5.14f,  1.95f, 3.85f, 5.38f, 68, 70, 80);
        mb_box(&b, -1.95f, 3.65f, 5.14f,  1.95f, 3.95f, 5.38f, 68, 70, 80);
        /* Warm Glowing Crimson/Amber Gothic Windows on F1 & F2 */
        mb_box(&b, -4.40f, 2.20f, 5.18f, -3.45f, 4.10f, 5.28f, 232, 92, 68);
        mb_box(&b,  3.45f, 2.20f, 5.18f,  4.40f, 4.10f, 5.28f, 232, 92, 68);
        mb_box(&b, -2.20f, 7.60f, 3.18f, -1.25f, 9.20f, 3.28f, 244, 152, 74);
        mb_box(&b,  1.25f, 7.60f, 3.18f,  2.20f, 9.20f, 3.28f, 244, 152, 74);
        mb_box(&b, -0.55f, 7.40f, 3.18f,  0.55f, 9.35f, 3.28f, 214, 52, 64); /* Central crimson rose window */
        g_mesh.castle_keep = mb_finish(&b, 20.0f);
    }

    /* ── Fortified Twin-Turret Castle Gatehouse (Open Walkable South Gap Archway + Battlements!) ── */
    {
        mb_t b; mb_init(&b, 220, 320);
        /* Left & Right Fortified Stone Gatehouse Turrets (leaving wide 4.4m walkable gap in center!) */
        mb_box_t(&b, -4.60f, -0.40f, -1.45f, -2.20f, 5.85f, 1.45f, 108, 108, 122, TEX_CASTLE_WALL, 48, 64, true);
        mb_box_t(&b,  2.20f, -0.40f, -1.45f,  4.60f, 5.85f, 1.45f, 108, 108, 122, TEX_CASTLE_WALL, 48, 64, true);
        /* Overhead Stone Gatehouse Bridge spanning the archway (y = 3.95..5.65m -> walk cleanly underneath!) */
        mb_box_t(&b, -2.25f, 3.95f, -1.25f, 2.25f, 5.65f, 1.25f, 102, 102, 116, TEX_CASTLE_WALL, 64, 32, true);
        /* Raised Iron Portcullis Grille teeth tucked under the archway lintel */
        for (int bar = -3; bar <= 3; bar++) {
            float bx = (float)bar * 0.58f;
            mb_box(&b, bx - 0.08f, 3.25f, -0.14f, bx + 0.08f, 4.02f, 0.14f, 46, 48, 56);
        }
        mb_box(&b, -2.20f, 3.45f, -0.16f, 2.20f, 3.64f, 0.16f, 46, 48, 56);
        /* Battlement Parapet Ledge & 6 Merlons across the top of the Gatehouse! */
        mb_box_t(&b, -4.78f, 5.65f, -1.62f, 4.78f, 6.02f, 1.62f, 88, 90, 102, TEX_STONE_WALL, 64, 16, true);
        for (int m = 0; m < 6; m++) {
            float x0 = -4.52f + (float)m * 1.62f;
            mb_box_t(&b, x0, 6.02f,  1.15f, x0 + 0.96f, 6.88f,  1.60f, 120, 120, 134, TEX_CASTLE_WALL, 32, 32, true);
            mb_box_t(&b, x0, 6.02f, -1.60f, x0 + 0.96f, 6.88f, -1.15f, 120, 120, 134, TEX_CASTLE_WALL, 32, 32, true);
        }
        /* Vampire Crest Banner hanging above the Gatehouse Archway */
        mb_box(&b, -0.68f, 4.18f, 1.24f, 0.68f, 5.45f, 1.36f, 162, 24, 36);
        mb_box(&b, -0.22f, 4.55f, 1.32f, 0.22f, 5.10f, 1.40f, 232, 198, 86);
        g_mesh.castle_gate = mb_finish(&b, 20.0f);
    }

    /* ── Surface Steampunk Underground Rail Station Entrance (Brass Gears, Riveted Iron Arch & Pipes!) ── */
    {
        mb_t b; mb_init(&b, 280, 380);
        /* Heavy stone & dark-iron hillside bunker housing with open south entrance tunnel */
        mb_box_t(&b, -3.40f, -0.30f, -2.80f, -1.90f, 4.10f, 1.60f,  68,  64,  62, TEX_CASTLE_WALL, 48, 64, true);
        mb_box_t(&b,  1.90f, -0.30f, -2.80f,  3.40f, 4.10f, 1.60f,  68,  64,  62, TEX_CASTLE_WALL, 48, 64, true);
        mb_box_t(&b, -3.40f, -0.30f, -2.80f,  3.40f, 4.10f, -1.70f, 42,  40,  46, TEX_CASTLE_WALL, 64, 64, true);
        /* Curved/faceted copper-clad barrel roof over the subway entrance */
        mb_box(&b, -3.55f, 3.95f, -2.95f, 3.55f, 4.55f, 1.85f,  74, 118, 104); /* Patina verdigris copper! */
        mb_box(&b, -2.65f, 4.55f, -2.85f, 2.65f, 5.15f, 1.75f,  86, 134, 116);
        /* Ornate Riveted Brass Archway Framing the Underground Stairwell (+Z front) */
        mb_box(&b, -2.10f, 0.00f, 1.45f, -1.72f, 3.65f, 1.82f, 202, 152,  58);
        mb_box(&b,  1.72f, 0.00f, 1.45f,  2.10f, 3.65f, 1.82f, 202, 152,  58);
        mb_box(&b, -2.25f, 3.35f, 1.42f,  2.25f, 3.85f, 1.88f, 218, 166,  64);
        /* Glowing Amber "RAIL" Signboard Plate above Arch */
        mb_box(&b, -1.45f, 3.92f, 1.68f,  1.45f, 4.52f, 1.94f, 255, 208,  92);
        mb_box(&b, -1.25f, 4.06f, 1.92f,  1.25f, 4.38f, 1.98f,  48,  34,  22);
        /* Giant Interlocking Decorative Brass Cogwheels on Left & Right Walls! */
        for (int s = -1; s <= 1; s += 2) {
            float gx = (float)s * 2.68f;
            mb_box(&b, gx - 0.65f, 1.95f, 1.56f, gx + 0.65f, 3.25f, 1.78f, 214, 162, 62);
            mb_box(&b, gx - 0.84f, 2.42f, 1.58f, gx + 0.84f, 2.78f, 1.76f, 194, 142, 48);
            mb_box(&b, gx - 0.18f, 1.76f, 1.58f, gx + 0.18f, 3.44f, 1.76f, 194, 142, 48);
            mb_box(&b, gx - 0.24f, 2.36f, 1.74f, gx + 0.24f, 2.84f, 1.86f,  58,  52, 48); /* Axle hub */
        }
        /* Twin Tall Brass Steam-Vent Chimneys on the Roof! */
        mb_box(&b, -2.55f, 4.40f, -1.40f, -1.95f, 6.65f, -0.80f, 186, 136, 54);
        mb_box(&b, -2.68f, 6.45f, -1.52f, -1.82f, 6.82f, -0.68f, 224, 174, 72);
        mb_box(&b,  1.95f, 4.40f, -1.40f,  2.55f, 6.35f, -0.80f, 186, 136, 54);
        mb_box(&b,  1.82f, 6.15f, -1.52f,  2.68f, 6.52f, -0.68f, 224, 174, 72);
        /* Dark Descending Tunnel Opening & Steps Inside */
        mb_box(&b, -1.72f, 0.00f, -1.70f, 1.72f, 3.35f, -1.45f, 14, 16, 22);
        mb_box_t(&b, -1.68f, 0.00f,  0.40f, 1.68f, 0.22f, 1.45f, 92, 92, 102, TEX_STONE_WALL, 48, 32, true);
        mb_box_t(&b, -1.68f, -0.22f, -0.65f, 1.68f, 0.00f, 0.40f, 78, 78, 88, TEX_STONE_WALL, 48, 32, true);
        g_mesh.steampunk_entry = mb_finish(&b, 20.0f);
    }

    /* ── Steampunk Underground Rail Ticket Booth (Mahogany Counter, Brass Grille & Warm Globe!) ── */
    {
        mb_t b; mb_init(&b, 200, 280);
        /* Mahogany timber kiosk base & back/side walls */
        mb_box_t(&b, -1.65f, 0.00f, -1.25f, 1.65f, 1.15f,  1.25f, 102, 58, 34, TEX_TIMBER_WALL, 64, 48, true);
        mb_box_t(&b, -1.65f, 1.15f, -1.25f, 1.65f, 2.75f, -0.95f,  86, 48, 28, TEX_TIMBER_WALL, 64, 48, true);
        mb_box_t(&b, -1.65f, 1.15f, -1.25f, -1.35f, 2.75f, 1.25f,  86, 48, 28, TEX_TIMBER_WALL, 32, 48, true);
        mb_box_t(&b,  1.35f, 1.15f, -1.25f,  1.65f, 2.75f, 1.25f,  86, 48, 28, TEX_TIMBER_WALL, 32, 48, true);
        /* Polished Brass Service Countertop + Brass Ticket Window Bars (+Z front!) */
        mb_box(&b, -1.78f, 1.12f, 0.85f, 1.78f, 1.26f, 1.48f, 212, 162, 64);
        for (int g = -3; g <= 3; g++) {
            float bx = (float)g * 0.36f;
            if (g == 0) continue; /* Center speaking/ticket pass-through gap! */
            mb_box(&b, bx - 0.04f, 1.26f, 1.14f, bx + 0.04f, 2.55f, 1.22f, 218, 172, 70);
        }
        mb_box(&b, -1.42f, 2.52f, 1.10f, 1.42f, 2.72f, 1.28f, 202, 152, 56);
        /* Copper-Patina Canopy Roof + Brass Finial + Station Clockface + Warm Ticket Globe Lamp */
        mb_box(&b, -1.95f, 2.72f, -1.45f, 1.95f, 3.05f, 1.62f,  72, 118, 104);
        mb_box(&b, -1.35f, 3.05f, -0.95f, 1.35f, 3.42f, 1.05f, 198, 148,  56);
        mb_box_t(&b, -0.58f, 2.86f, 1.56f, 0.58f, 3.92f, 1.72f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box(&b, -0.26f, 2.15f,  0.15f, 0.26f, 2.55f, 0.65f, 255, 232, 138); /* Warm interior globe */
        g_mesh.ticket_booth = mb_finish(&b, 20.0f);
    }

    /* ── Station Waiting Bench (Wrought-Iron Legs & Slatted Oak Seat + Backrest!) ── */
    {
        mb_t b; mb_init(&b, 120, 160);
        /* 4 Wrought-iron legs + curved side armrests */
        mb_box(&b, -1.42f, 0.00f, -0.38f, -1.26f, 0.82f, -0.22f, 44, 48, 56);
        mb_box(&b,  1.26f, 0.00f, -0.38f,  1.42f, 0.82f, -0.22f, 44, 48, 56);
        mb_box(&b, -1.42f, 0.00f,  0.22f, -1.26f, 0.68f,  0.38f, 44, 48, 56);
        mb_box(&b,  1.26f, 0.00f,  0.22f,  1.42f, 0.68f,  0.38f, 44, 48, 56);
        mb_box(&b, -1.44f, 0.62f, -0.36f, -1.24f, 0.72f,  0.40f, 58, 62, 72);
        mb_box(&b,  1.24f, 0.62f, -0.36f,  1.44f, 0.72f,  0.40f, 58, 62, 72);
        /* Warm Oak Seat Planks & Slatted Backrest (faces +Z) */
        mb_box_t(&b, -1.48f, 0.44f, -0.30f, 1.48f, 0.54f,  0.38f, 148, 98, 54, TEX_WOOD_FLOOR, 64, 32, false);
        mb_box_t(&b, -1.48f, 0.68f, -0.40f, 1.48f, 1.08f, -0.26f, 134, 86, 46, TEX_WOOD_FLOOR, 64, 32, true);
        g_mesh.bench = mb_finish(&b, 20.0f);
    }

    /* ── 6m Steampunk Rail Track Segment (Wooden Sleepers + Twin Iron Rails along X!) ── */
    {
        mb_t b; mb_init(&b, 140, 200);
        /* Gravel ballast bed */
        mb_box(&b, -3.05f, 0.00f, -1.45f, 3.05f, 0.08f, 1.45f, 56, 54, 58);
        /* 6 Timber railway sleepers across Z */
        for (int s = 0; s < 6; s++) {
            float sx = -2.50f + (float)s * 1.00f;
            mb_box(&b, sx - 0.16f, 0.06f, -1.28f, sx + 0.16f, 0.16f, 1.28f, 82, 54, 34);
        }
        /* Twin gleaming iron rails running West-East (-X..+X) */
        mb_box(&b, -3.05f, 0.15f, -0.92f, 3.05f, 0.28f, -0.76f, 168, 174, 186);
        mb_box(&b, -3.05f, 0.15f,  0.76f, 3.05f, 0.28f,  0.92f, 168, 174, 186);
        g_mesh.rail_track = mb_finish(&b, 20.0f);
    }

    /* ── Car 1: Small Open-Top Steam-Powered Rail Cart (Forward = +X! Brass Boiler, Stack, Benches!) ── */
    {
        mb_t b; mb_init(&b, 280, 380);
        /* Heavy iron chassis + 4 spoked iron rail wheels + front cowcatcher bumper */
        mb_box(&b, -2.55f, 0.36f, -1.22f, 2.55f, 0.58f, 1.22f, 44, 46, 54);
        mb_box(&b,  2.55f, 0.22f, -1.02f, 2.95f, 0.54f, 1.02f, 184, 134, 52); /* Brass cowcatcher */
        static const float wx_p[2] = { -1.55f, 1.55f };
        for (int k = 0; k < 2; k++) {
            mb_box(&b, wx_p[k] - 0.36f, 0.14f, -1.16f, wx_p[k] + 0.36f, 0.62f, -0.92f, 76, 78, 88);
            mb_box(&b, wx_p[k] - 0.36f, 0.14f,  0.92f, wx_p[k] + 0.36f, 0.62f,  1.16f, 76, 78, 88);
            mb_box(&b, wx_p[k] - 0.12f, 0.30f, -1.22f, wx_p[k] + 0.12f, 0.46f,  1.22f, 212, 162, 62);
        }
        /* Compact Front Brass-Banded Steam Boiler (x = +0.85..+2.45) + Smokestack + Glowing Headlamp! */
        mb_box(&b, 0.85f, 0.58f, -0.78f, 2.48f, 1.72f, 0.78f,  52,  58,  66); /* Riveted iron boiler */
        mb_box(&b, 1.15f, 0.56f, -0.82f, 1.32f, 1.76f, 0.82f, 216, 166,  62); /* Brass boiler band 1 */
        mb_box(&b, 1.95f, 0.56f, -0.82f, 2.12f, 1.76f, 0.82f, 216, 166,  62); /* Brass boiler band 2 */
        mb_box(&b, 1.55f, 1.72f, -0.26f, 2.02f, 2.95f, 0.26f,  46,  48,  56); /* Smokestack */
        mb_box(&b, 1.46f, 2.75f, -0.34f, 2.10f, 3.04f, 0.34f, 224, 174,  68); /* Flared brass stack rim */
        mb_box(&b, 0.96f, 1.72f, -0.30f, 1.40f, 2.18f, 0.30f, 212, 162,  62); /* Brass steam dome */
        mb_box(&b, 2.46f, 1.05f, -0.24f, 2.66f, 1.52f, 0.24f, 255, 236, 148); /* Bright brass headlamp! */
        mb_box(&b, 0.78f, 0.78f, -0.32f, 0.88f, 1.24f, 0.32f, 255, 118,  42); /* Glowing firebox hatch */
        /* Open-Top Timber Cart Sidewalls & Passenger Benches (x = -2.45..+0.85 -> passengers clearly visible!) */
        mb_box_t(&b, -2.45f, 0.58f, -1.22f, 0.85f, 1.22f, -1.04f, 134, 72, 42, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -2.45f, 0.58f,  1.04f, 0.85f, 1.22f,  1.22f, 134, 72, 42, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -2.55f, 0.58f, -1.22f, -2.35f, 1.22f, 1.22f, 118, 62, 36, TEX_TIMBER_WALL, 48, 32, true);
        /* Brass top safety rail + wooden passenger benches on left & right */
        mb_box(&b, -2.50f, 1.22f, -1.24f, 0.88f, 1.32f, -1.02f, 216, 166, 64);
        mb_box(&b, -2.50f, 1.22f,  1.02f, 0.88f, 1.32f,  1.24f, 216, 166, 64);
        mb_box_t(&b, -2.20f, 0.58f, -1.02f, 0.15f, 0.92f, -0.58f, 168, 118, 70, TEX_WOOD_FLOOR, 48, 32, false);
        mb_box_t(&b, -2.20f, 0.58f,  0.58f, 0.15f, 0.92f,  1.02f, 168, 118, 70, TEX_WOOD_FLOOR, 48, 32, false);
        /* Rear iron coupling bar to Car 2 */
        mb_box(&b, -3.15f, 0.42f, -0.14f, -2.50f, 0.56f, 0.14f, 64, 68, 78);
        g_mesh.train_loco = mb_finish(&b, 20.0f);
    }

    /* ── Car 2: Coupled Open-Top Steampunk Passenger Cart with Facing Wooden Benches! ── */
    {
        mb_t b; mb_init(&b, 240, 320);
        /* Iron undercarriage + 4 spoked rail wheels + front coupling hitch */
        mb_box(&b, -2.45f, 0.36f, -1.22f, 2.45f, 0.58f, 1.22f, 44, 46, 54);
        mb_box(&b,  2.42f, 0.42f, -0.14f, 3.05f, 0.56f, 0.14f, 64, 68, 78);
        static const float wx_c[2] = { -1.50f, 1.50f };
        for (int k = 0; k < 2; k++) {
            mb_box(&b, wx_c[k] - 0.36f, 0.14f, -1.16f, wx_c[k] + 0.36f, 0.62f, -0.92f, 76, 78, 88);
            mb_box(&b, wx_c[k] - 0.36f, 0.14f,  0.92f, wx_c[k] + 0.36f, 0.62f,  1.16f, 76, 78, 88);
            mb_box(&b, wx_c[k] - 0.12f, 0.30f, -1.22f, wx_c[k] + 0.12f, 0.46f,  1.22f, 212, 162, 62);
        }
        /* Open-top mahogany cart walls w/ brass handrail & corner brass lanterns! */
        mb_box_t(&b, -2.45f, 0.58f, -1.22f, 2.45f, 1.22f, -1.04f, 134, 72, 42, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -2.45f, 0.58f,  1.04f, 2.45f, 1.22f,  1.22f, 134, 72, 42, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -2.45f, 0.58f, -1.22f, -2.25f, 1.22f, 1.22f, 118, 62, 36, TEX_TIMBER_WALL, 48, 32, true);
        mb_box_t(&b,  2.25f, 0.58f, -1.22f,  2.45f, 1.22f, 1.22f, 118, 62, 36, TEX_TIMBER_WALL, 48, 32, true);
        mb_box(&b, -2.48f, 1.22f, -1.24f, 2.48f, 1.32f, -1.02f, 216, 166, 64);
        mb_box(&b, -2.48f, 1.22f,  1.02f, 2.48f, 1.32f,  1.24f, 216, 166, 64);
        /* Facing Wooden Passenger Benches along both sides (open top so riders are 100% visible!) */
        mb_box_t(&b, -2.15f, 0.58f, -1.02f, 2.15f, 0.92f, -0.56f, 168, 118, 70, TEX_WOOD_FLOOR, 64, 32, false);
        mb_box_t(&b, -2.15f, 0.58f,  0.56f, 2.15f, 0.92f,  1.02f, 168, 118, 70, TEX_WOOD_FLOOR, 64, 32, false);
        /* Tail brass lantern glowing warm red-amber */
        mb_box(&b, -2.62f, 1.10f, -0.18f, -2.42f, 1.48f, 0.18f, 255, 164, 72);
        g_mesh.train_car = mb_finish(&b, 20.0f);
    }

    /* ── Steam Engineer / Conductor (Brass Goggles, Striped Overalls, Always Stays Aboard Car 1!) ── */
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_box(&b, -0.14f, 0.00f, -0.20f, 0.14f, 0.64f, -0.04f, 48, 62, 92);
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.14f, 0.64f,  0.20f, 48, 62, 92);
        mb_box(&b, -0.20f, 0.64f, -0.28f, 0.20f, 1.38f,  0.28f, 58, 76, 114); /* Blue engineer bib overalls */
        mb_box(&b,  0.18f, 0.78f, -0.16f, 0.24f, 1.32f,  0.16f, 182, 48, 42); /* Red bandana kerchief */
        mb_box(&b, -0.06f, 0.88f, -0.42f, 0.36f, 1.18f, -0.26f, 186, 136, 76);
        mb_box(&b, -0.06f, 0.88f,  0.26f, 0.36f, 1.18f,  0.42f, 186, 136, 76);
        mb_box(&b, -0.20f, 1.40f, -0.20f, 0.20f, 1.84f,  0.20f, 228, 184, 148);
        /* Glowing Brass Steampunk Goggles + Engineer's Cap! */
        mb_box(&b,  0.18f, 1.60f, -0.18f, 0.26f, 1.74f, -0.03f, 224, 174,  62);
        mb_box(&b,  0.18f, 1.60f,  0.03f, 0.26f, 1.74f,  0.18f, 224, 174,  62);
        mb_box(&b,  0.24f, 1.63f, -0.15f, 0.28f, 1.71f, -0.06f, 132, 232, 255);
        mb_box(&b,  0.24f, 1.63f,  0.06f, 0.28f, 1.71f,  0.15f, 132, 232, 255);
        mb_box(&b, -0.24f, 1.82f, -0.24f, 0.32f, 1.94f,  0.24f,  42,  54,  82);
        mb_box(&b, -0.22f, 1.94f, -0.22f, 0.22f, 2.12f,  0.22f,  64,  82, 122);
        g_mesh.conductor = mb_finish(&b, 30.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * STEAMPUNK ARCHITECTURAL BUILDING THEME COLLECTION (variant == 1!)
     * Riveted Victorian Brick, Verdigris Copper Roofs, Brass Gears, Amber Portholes & Steam Vents!
     * ══════════════════════════════════════════════════════════════════════════ */
    /* Helper lambda-style block builder via local static helper? Inline clean blocks! */
        /* 1. Steampunk Cottage (Stone Plinth, Brick & Brass Cornice Collar, Copper Roof, Flanged Steam Stack!) */
    {
        mb_t b; mb_init(&b, 260, 380);
        mb_box_t(&b, -2.68f, -0.35f, -2.38f, 2.68f, 0.36f, 2.38f, 112, 110, 118, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -2.55f,  0.36f, -2.25f, 2.55f, 3.15f, 2.25f, 238, 224, 214, TEX_SP_BRICK, 96, 64, true);
        mb_box_t(&b, -2.72f,  3.02f, -2.40f, 2.72f, 3.30f, 2.40f, 224, 198, 146, TEX_SP_BRASS, 96, 16, false); /* Cornice collar */
        mb_roof_t(&b, -2.85f, 3.24f, -2.55f, 2.85f, 5.32f, 2.55f, 216, 238, 232, TEX_SP_COPPER);
        /* Crisp 64x64 Double Riveted Brass Vault Door (+Z) + Arched Windows */
        mb_box_t(&b, -0.86f, 0.36f, 2.22f, 0.86f, 2.28f, 2.42f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -2.08f, 1.32f, 2.24f, -1.16f, 2.34f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.16f, 1.32f, 2.24f,  2.08f, 2.34f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        /* Cylindrical Flanged Brass Steam Stack + Exhaust Cowl */
        mb_prism_t(&b, 1.65f, 3.80f, -0.85f, 0.36f, 0.30f, 6.05f, 6, 224, 200, 148, TEX_SP_BRASS, 32, 64, true, false);
        mb_prism_t(&b, 1.65f, 5.75f, -0.85f, 0.48f, 0.44f, 6.22f, 6, 232, 182, 74, 0, 16, 16, false, false);
        g_mesh.sp_cottage = mb_finish(&b, 20.0f);
    }

    /* 2. Steampunk Coastal Manor (Octagonal Copper Cupola Dome + Brass Porch Columns & Finial!) */
    {
        mb_t b; mb_init(&b, 280, 400);
        mb_box_t(&b, -3.02f, -0.35f, -2.52f, 3.02f, 0.44f, 3.38f, 118, 116, 124, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -2.85f,  0.44f, -2.35f, 2.85f, 3.65f, 2.25f, 238, 224, 214, TEX_SP_BRICK, 96, 64, true);
        mb_box_t(&b, -3.15f,  3.55f, -2.65f, 3.15f, 4.10f, 3.45f, 216, 238, 232, TEX_SP_COPPER, 96, 32, false);
        /* True Octagonal Verdigris Copper Cupola Dome + Brass Lantern Finial */
        mb_prism_t(&b, 0.0f, 4.10f, -0.05f, 2.35f, 2.10f, 5.15f, 8, 216, 238, 232, TEX_SP_COPPER, 64, 32, true, false);
        mb_cone_t(&b,  0.0f, 5.15f, -0.05f, 2.22f, 6.65f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 0.0f, 6.55f, -0.05f, 0.34f, 0.14f, 7.35f, 6, 232, 184, 72, 0, 16, 16, true, false);
        /* Hexagonal brass porch columns + brass door + crisp 64x64 windows */
        mb_prism_t(&b, -2.65f, 0.44f, 3.12f, 0.22f, 0.18f, 3.55f, 6, 212, 162, 62, 0, 16, 32, true, true);
        mb_prism_t(&b,  2.65f, 0.44f, 3.12f, 0.22f, 0.18f, 3.55f, 6, 212, 162, 62, 0, 16, 32, true, true);
        mb_box_t(&b, -0.86f, 0.44f, 2.22f, 0.86f, 2.48f, 2.42f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -2.22f, 1.55f, 2.24f, -1.24f, 2.62f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.24f, 1.55f, 2.24f,  2.22f, 2.62f, 2.38f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_house_coastal = mb_finish(&b, 20.0f);
    }

    /* 3. Steampunk Clockwork Chalet (Brick & Riveted Brass Workshop-House w/ Flanged Smokestack & 64x64 Clock!) */
    {
        mb_t b; mb_init(&b, 280, 400);
        mb_box_t(&b, -2.98f, -0.35f, -2.68f, 2.98f, 0.36f, 2.68f, 114, 112, 120, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -2.85f,  0.36f, -2.55f, 2.85f, 2.32f, 2.55f, 238, 224, 214, TEX_SP_BRICK, 96, 48, true);
        mb_box_t(&b, -3.05f,  2.32f, -2.72f, 3.05f, 4.02f, 2.72f, 228, 206, 158, TEX_SP_BRASS, 96, 48, true);
        mb_roof_t(&b, -3.38f, 3.96f, -3.02f, 3.38f, 6.52f, 3.02f, 216, 238, 232, TEX_SP_COPPER);
        /* Cylindrical Iron Smokestack w/ Flanged Brass Collar Rings + Single 64x64 Gable Clockface */
        mb_prism_t(&b, -3.22f, -0.20f, -0.15f, 0.56f, 0.42f, 7.25f, 6, 86, 88, 98, TEX_CASTLE_WALL, 32, 96, true, false);
        mb_prism_t(&b, -3.22f,  6.78f, -0.15f, 0.62f, 0.58f, 7.28f, 6, 224, 172, 68, 0, 16, 16, false, false);
        mb_prism_t(&b, -3.22f,  3.85f, -0.15f, 0.64f, 0.64f, 4.18f, 6, 212, 162, 62, 0, 16, 16, false, false);
        mb_box_t(&b, -0.84f, 0.36f, 2.52f, 0.84f, 2.22f, 2.72f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -2.28f, 2.66f, 2.70f, -1.24f, 3.64f, 2.82f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.24f, 2.66f, 2.70f,  2.28f, 3.64f, 2.82f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b, -0.62f, 4.42f, 2.70f,  0.62f, 5.66f, 2.84f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        g_mesh.sp_house_chalet = mb_finish(&b, 20.0f);
    }

    /* 4. Steampunk Coffee Shop ("The Brass Kettle" — Octagonal Rooftop Brass Espresso Boiler + Copper Awning!) */
    {
        mb_t b; mb_init(&b, 300, 420);
        mb_box_t(&b, -3.52f, -0.35f, -2.72f, 3.52f, 0.36f, 2.72f, 114, 112, 120, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -3.40f,  0.36f, -2.60f, 3.40f, 3.72f, 2.60f, 238, 224, 214, TEX_SP_BRICK, 96, 64, true);
        mb_box_t(&b, -3.68f,  3.66f, -2.88f, 3.68f, 4.38f, 2.88f, 216, 238, 232, TEX_SP_COPPER, 96, 32, false);
        /* Cylindrical Octagonal Rooftop Brass Espresso Boiler + Pressure Ring + Copper Dome Cap! */
        mb_prism_t(&b, 0.0f, 4.38f, 0.0f, 1.62f, 1.56f, 6.25f, 8, 232, 210, 160, TEX_SP_BRASS, 64, 48, true, false);
        mb_prism_t(&b, 0.0f, 5.18f, 0.0f, 1.72f, 1.72f, 5.45f, 8, 72, 150, 134, 0, 16, 16, false, false);
        mb_cone_t(&b,  0.0f, 6.25f, 0.0f, 1.68f, 7.25f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 0.0f, 7.10f, 0.0f, 0.32f, 0.28f, 7.85f, 6, 224, 174, 68, 0, 16, 16, true, false);
        /* Sloped Copper Awning + Warm 64x64 Cafe Windows + Door */
        mb_box_t(&b, -3.55f, 2.48f, 2.60f, 3.55f, 2.90f, 3.75f, 216, 238, 232, TEX_SP_COPPER, 96, 32, false);
        mb_box_t(&b, -0.88f, 0.36f, 2.58f, 0.88f, 2.34f, 2.78f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -2.88f, 1.18f, 2.60f, -1.34f, 2.34f, 2.74f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.34f, 1.18f, 2.60f,  2.88f, 2.34f, 2.74f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_coffee_shop = mb_finish(&b, 20.0f);
    }

    /* 5. Steampunk General Shop ("Cogsworth & Co. Emporium" — Brick/Brass Cornice + Crisp 64x64 Clock Medallion!) */
    {
        mb_t b; mb_init(&b, 280, 380);
        mb_box_t(&b, -3.68f, -0.35f, -2.78f, 3.68f, 0.36f, 2.78f, 114, 112, 120, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -3.55f,  0.36f, -2.65f, 3.55f, 3.88f, 2.65f, 236, 222, 212, TEX_SP_BRICK, 96, 64, true);
        mb_box_t(&b, -3.72f,  3.70f, -2.82f, 3.72f, 4.02f, 2.82f, 224, 198, 148, TEX_SP_BRASS, 96, 16, false);
        mb_roof_t(&b, -3.88f, 3.96f, -2.98f, 3.88f, 6.02f, 2.98f, 216, 238, 232, TEX_SP_COPPER);
        /* Crisp Single 64x64 Brass Gable Clock Medallion + Door + 64x64 Shopfront Windows */
        mb_box_t(&b, -0.95f, 4.22f, 2.62f, 0.95f, 5.88f, 2.86f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b, -0.90f, 0.36f, 2.62f, 0.90f, 2.42f, 2.82f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -3.08f, 1.12f, 2.64f, -1.44f, 2.50f, 2.78f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.44f, 1.12f, 2.64f,  3.08f, 2.50f, 2.78f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_gen_shop = mb_finish(&b, 20.0f);
    }

    /* 6. Steampunk 2-Story Inn ("The Copper Boiler Inn" — Twin Flanged Smokestacks + Brass Belt Collar!) */
    {
        mb_t b; mb_init(&b, 320, 440);
        mb_box_t(&b, -4.28f, -0.35f, -3.28f, 4.28f, 0.38f, 3.28f, 114, 112, 120, TEX_STONE_WALL, 96, 16, true);
        mb_box_t(&b, -4.15f,  0.38f, -3.15f, 4.15f, 3.20f, 3.15f, 238, 224, 214, TEX_SP_BRICK, 128, 64, true);
        mb_box_t(&b, -4.38f,  3.08f, -3.38f, 4.38f, 3.40f, 3.38f, 224, 180, 78, 0, 16, 16, false); /* Brass belt collar */
        mb_box_t(&b, -4.32f,  3.32f, -3.32f, 4.32f, 5.72f, 3.32f, 228, 206, 158, TEX_SP_BRASS, 128, 48, true);
        mb_roof_t(&b, -4.62f, 5.66f, -3.62f, 4.62f, 7.95f, 3.62f, 216, 238, 232, TEX_SP_COPPER);
        /* Twin Cylindrical Flanged Brass Boiler Smokestacks */
        mb_prism_t(&b, -3.10f, 6.20f, -0.90f, 0.42f, 0.34f, 8.75f, 6, 228, 206, 158, TEX_SP_BRASS, 32, 64, true, false);
        mb_prism_t(&b, -3.10f, 8.45f, -0.90f, 0.52f, 0.48f, 8.88f, 6, 228, 178, 70, 0, 16, 16, false, false);
        mb_prism_t(&b,  3.10f, 6.20f, -0.90f, 0.42f, 0.34f, 8.75f, 6, 228, 206, 158, TEX_SP_BRASS, 32, 64, true, false);
        mb_prism_t(&b,  3.10f, 8.45f, -0.90f, 0.52f, 0.48f, 8.88f, 6, 228, 178, 70, 0, 16, 16, false, false);
        /* Crisp 64x64 Mullioned Inn Windows & Archway Door */
        mb_box_t(&b, -1.00f, 0.38f, 3.12f, 1.00f, 2.56f, 3.34f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        for (int wx = -1; wx <= 1; wx += 2) {
            mb_box_t(&b, (float)wx * 2.65f - 0.65f, 1.32f, 3.14f, (float)wx * 2.65f + 0.65f, 2.44f, 3.28f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
            mb_box_t(&b, (float)wx * 2.65f - 0.65f, 3.92f, 3.30f, (float)wx * 2.65f + 0.65f, 5.04f, 3.44f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        }
        mb_box_t(&b, -0.65f, 3.92f, 3.30f, 0.65f, 5.04f, 3.44f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_inn_ext = mb_finish(&b, 20.0f);
    }

    /* 7. Steampunk Forge & Steam Foundry (Heavy Iron Furnace + Cylindrical Flanged Blast Stack!) */
    {
        mb_t b; mb_init(&b, 300, 420);
        mb_box_t(&b, -3.68f, -0.35f, -2.98f, 3.68f, 0.38f, 2.98f, 92, 90, 98, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -3.55f,  0.38f, -2.85f, 3.55f, 3.98f, 2.85f, 108, 102, 108, TEX_CASTLE_WALL, 96, 64, true);
        mb_roof_t(&b, -3.88f, 3.92f, -3.18f, 3.88f, 6.02f, 3.18f, 228, 204, 154, TEX_SP_BRASS);
        /* Cylindrical Industrial Blast Furnace Stack + Brass Heat Collars + Glowing Firebox! */
        mb_prism_t(&b, -3.95f, -0.20f, -0.10f, 1.15f, 0.78f, 7.95f, 8, 224, 208, 198, TEX_SP_BRICK, 64, 96, true, false);
        mb_prism_t(&b, -3.95f,  4.20f, -0.10f, 1.05f, 1.05f, 4.55f, 8, 224, 174, 68, 0, 16, 16, false, false);
        mb_prism_t(&b, -3.95f,  7.55f, -0.10f, 0.98f, 0.92f, 8.08f, 8, 224, 174, 68, 0, 16, 16, false, false);
        mb_box(&b, -5.06f, 0.78f, -0.72f, -4.82f, 2.08f, 0.72f, 255, 134, 42); /* Roaring firebox glow! */
        mb_box_t(&b, -1.00f, 0.38f, 2.82f, 1.00f, 2.62f, 3.04f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b,  1.45f, 1.48f, 2.84f, 2.78f, 2.60f, 2.98f, 255, 228, 178, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_forge = mb_finish(&b, 20.0f);
    }

    /* 8. Steampunk Grand Guild Hall (Octagonal Verdigris Rotunda Dome + 4 Hex Brass Columns + 64x64 Clock!) */
    {
        mb_t b; mb_init(&b, 360, 500);
        mb_box_t(&b, -5.28f, -0.35f, -3.68f, 5.28f, 0.44f, 4.30f, 116, 114, 124, TEX_STONE_WALL, 96, 16, true);
        mb_box_t(&b, -5.10f,  0.44f, -3.50f, 5.10f, 4.48f, 3.50f, 236, 222, 212, TEX_SP_BRICK, 128, 64, true);
        mb_box_t(&b, -5.38f,  4.42f, -3.78f, 5.38f, 5.02f, 4.20f, 228, 206, 158, TEX_SP_BRASS, 128, 16, false);
        /* Grand Octagonal Verdigris Copper Rotunda Dome + Brass Lantern Cupola + Spire! */
        mb_prism_t(&b, 0.0f, 5.02f, 0.0f, 3.65f, 3.25f, 6.85f, 8, 216, 238, 232, TEX_SP_COPPER, 96, 48, true, false);
        mb_cone_t(&b,  0.0f, 6.85f, 0.0f, 3.45f, 8.95f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 0.0f, 8.65f, 0.0f, 0.55f, 0.16f, 10.25f, 6, 232, 182, 72, 0, 16, 16, true, false);
        /* 4 Hexagonal Front Brass Portico Columns w/ Capitals + Crisp 64x64 Victorian Clock Crest */
        for (int k = 0; k < 4; k++) {
            float cx_p = -4.20f + (float)k * 2.80f;
            mb_prism_t(&b, cx_p, 0.44f, 3.82f, 0.36f, 0.30f, 4.45f, 6, 228, 206, 158, TEX_SP_BRASS, 32, 64, true, true);
        }
        mb_box_t(&b, -1.18f, 5.10f, 3.22f, 1.18f, 7.15f, 3.48f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b, -1.24f, 0.44f, 3.48f, 1.24f, 3.00f, 3.68f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        /* Flanking Warm Wall Sconces & Side Gear/Pipe Reliefs! */
        mb_box(&b, -1.78f, 2.10f, 3.52f, -1.46f, 2.58f, 3.78f, 255, 212, 92);
        mb_box(&b,  1.46f, 2.10f, 3.52f,  1.78f, 2.58f, 3.78f, 255, 212, 92);
        mb_box_t(&b,  5.08f, 1.15f, -1.45f, 5.20f, 3.65f, 1.45f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b, -5.20f, 1.15f, -1.45f,-5.08f, 3.65f, 1.45f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        g_mesh.sp_guild_hall = mb_finish(&b, 20.0f);
    }

    /* 9. Steampunk Mission & Dispatch Kiosk (Copper-Domed Brass Pneumatic Booth w/ Notice Board!) */
    {
        mb_t b; mb_init(&b, 180, 260);
        mb_box_t(&b, -2.05f, 0.0f, -1.55f, 2.05f, 1.25f, 1.55f, 238, 224, 214, TEX_SP_BRICK, 64, 32, true);
        mb_box_t(&b, -1.95f, 1.25f, -1.45f, -1.65f, 3.15f, -1.15f, 228, 206, 158, TEX_SP_BRASS, 16, 48, true);
        mb_box_t(&b,  1.65f, 1.25f, -1.45f,  1.95f, 3.15f, -1.15f, 228, 206, 158, TEX_SP_BRASS, 16, 48, true);
        mb_box_t(&b, -1.95f, 1.25f,  1.15f, -1.65f, 3.15f,  1.45f, 228, 206, 158, TEX_SP_BRASS, 16, 48, true);
        mb_box_t(&b,  1.65f, 1.25f,  1.15f,  1.95f, 3.15f,  1.45f, 228, 206, 158, TEX_SP_BRASS, 16, 48, true);
        mb_box_t(&b, -2.35f, 3.10f, -1.85f, 2.35f, 3.75f, 1.85f, 216, 238, 232, TEX_SP_COPPER, 64, 32, false);
        mb_box(&b, -1.15f, 3.75f, -0.85f, 1.15f, 4.45f, 0.85f, 214, 164, 64);
        mb_box_t(&b, -1.05f, 1.40f, -0.22f, 1.05f, 2.80f, 0.22f, 255, 255, 255, TEX_NOTICE_BOARD, 63, 63, false);
        g_mesh.sp_kiosk = mb_finish(&b, 20.0f);
    }

    /* 10. Steampunk Barn/Stables, Shed & 2-Story Townhome */
    {
        mb_t b; mb_init(&b, 200, 280);
        mb_box_t(&b, -3.45f, 0.0f, -2.85f, 3.45f, 3.65f, 2.85f, 236, 220, 210, TEX_SP_BRICK, 96, 64, true);
        mb_roof_t(&b, -3.75f, 3.60f, -3.15f, 3.75f, 6.05f, 3.15f, 216, 238, 232, TEX_SP_COPPER);
        mb_box_t(&b, -1.35f, 0.0f, 2.82f, 1.35f, 2.65f, 3.00f, 228, 204, 154, TEX_SP_BRASS, 48, 48, true);
        mb_box_t(&b, -0.65f, 3.95f, 2.84f, 0.65f, 4.95f, 3.00f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_barn = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_box_t(&b, -1.95f, 0.0f, -1.75f, 1.95f, 2.75f, 1.75f, 238, 224, 214, TEX_SP_BRICK, 64, 48, true);
        mb_roof_t(&b, -2.20f, 2.70f, -2.00f, 2.20f, 4.15f, 2.00f, 216, 238, 232, TEX_SP_COPPER);
        mb_box_t(&b, -0.65f, 0.0f, 1.72f, 0.65f, 1.95f, 1.88f, 228, 204, 154, TEX_SP_BRASS, 32, 48, true);
        mb_box(&b, 1.15f, 3.15f, -0.65f, 1.65f, 4.85f, -0.15f, 212, 162, 62);
        g_mesh.sp_shed = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -2.95f, 0.0f, -2.65f, 2.95f, 3.10f, 2.65f, 238, 224, 214, TEX_SP_BRICK, 96, 64, true);
        mb_box_t(&b, -3.12f, 3.10f, -2.78f, 3.12f, 5.75f, 2.78f, 228, 206, 158, TEX_SP_BRASS, 96, 48, true);
        mb_roof_t(&b, -3.40f, 5.70f, -3.05f, 3.40f, 7.65f, 3.05f, 216, 238, 232, TEX_SP_COPPER);
        mb_box_t(&b, -0.82f, 0.0f, 2.62f, 0.82f, 2.18f, 2.80f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box_t(&b, -2.15f, 3.85f, 2.76f, -1.15f, 4.95f, 2.88f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.15f, 3.85f, 2.76f,  2.15f, 4.95f, 2.88f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sp_townhome = mb_finish(&b, 20.0f);
    }

    /* 11. Steampunk Grand Clockwork Citadel (Riveted Straps, Exposed Gears/Pipes, Wall Sconces, Octagonal Dome!) */
    {
        mb_t b; mb_init(&b, 460, 660);
        mb_box_t(&b, -6.40f, -0.50f, -5.40f, 6.40f, 0.48f, 5.40f, 110, 108, 118, TEX_STONE_WALL, 128, 16, true);
        mb_box_t(&b, -6.20f,  0.48f, -5.20f, 6.20f, 6.40f, 5.20f, 236, 220, 210, TEX_SP_BRICK, 128, 64, true);
        /* Two Protruding Horizontal Riveted Brass Belt Straps wrapping the entire brick Citadel! */
        mb_box_t(&b, -6.34f,  2.22f, -5.34f, 6.34f, 2.56f, 5.34f, 228, 206, 158, TEX_SP_BRASS, 128, 16, false);
        mb_box_t(&b, -6.54f,  6.15f, -5.54f, 6.54f, 6.82f, 5.54f, 228, 206, 158, TEX_SP_BRASS, 128, 16, false);
        /* Upper Riveted Brass Belfry Cube + Corner Pilasters */
        mb_box_t(&b, -4.15f,  6.40f, -3.25f, 4.15f, 10.40f, 3.25f, 228, 206, 158, TEX_SP_BRASS, 96, 64, true);
        /* True Octagonal Verdigris Copper Grand Dome + Brass Finial Spire! */
        mb_prism_t(&b, 0.0f, 10.35f, 0.0f, 4.35f, 3.75f, 11.95f, 8, 216, 238, 232, TEX_SP_COPPER, 96, 48, true, false);
        mb_cone_t(&b,  0.0f, 11.95f, 0.0f, 3.95f, 14.35f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 0.0f, 14.05f, 0.0f, 0.52f, 0.16f, 16.00f, 6, 232, 184, 72, 0, 16, 16, true, false);
        /* Twin Flanking Cylindrical Brick & Copper Steam Spires w/ Riveted Brass Collar Rings */
        for (int s = -1; s <= 1; s += 2) {
            float sx = (float)s * 4.85f;
            mb_prism_t(&b, sx,  6.40f, 0.0f, 1.38f, 1.22f, 11.65f, 8, 236, 222, 212, TEX_SP_BRICK, 48, 64, true, false);
            mb_prism_t(&b, sx, 11.35f, 0.0f, 1.48f, 1.48f, 11.78f, 8, 228, 206, 158, TEX_SP_BRASS, 48, 16, false, false);
            mb_cone_t(&b,  sx, 11.75f, 0.0f, 1.45f, 13.85f, 8, 216, 238, 232, TEX_SP_COPPER);
            mb_prism_t(&b, sx, 13.70f, 0.0f, 0.22f, 0.08f, 15.30f, 6, 228, 178, 68, 0, 16, 16, true, false);
        }
        /* Giant Crisp 64x64 Victorian Clockface + Double Riveted Brass Vault Doors + Amber Sconces! */
        mb_box_t(&b, -1.72f, 7.05f, 3.22f, 1.72f, 10.05f, 3.46f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b, -1.92f, 0.48f, 5.16f, 1.92f,  4.05f, 5.46f, 255, 255, 255, TEX_SP_DOOR, 63, 63, true);
        mb_box(&b, -2.55f, 2.55f, 5.20f, -2.18f, 3.12f, 5.52f, 255, 212, 88); /* Glowing wall sconce L */
        mb_box(&b,  2.18f, 2.55f, 5.20f,  2.55f, 3.12f, 5.52f, 255, 212, 88); /* Glowing wall sconce R */
        mb_box_t(&b, -4.65f, 2.55f, 5.18f, -3.42f, 4.45f, 5.32f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  3.42f, 2.55f, 5.18f,  4.65f, 4.45f, 5.32f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        /* Exterior Interlocking Brass Gears + Steam Pipe + Pressure Gauge Relief Plaques (cleanly flanking outside windows!) */
        mb_box_t(&b, -6.02f, 2.65f, 5.18f, -4.76f, 5.55f, 5.30f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b,  4.76f, 2.65f, 5.18f,  6.02f, 5.55f, 5.30f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b,  6.18f, 2.70f,-2.20f,  6.30f, 5.70f, 2.20f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b, -6.30f, 2.70f,-2.20f, -6.18f, 5.70f, 2.20f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        /* Vertical Exterior Copper Steam Pipe w/ Elbow on Front-Right Corner */
        mb_prism_t(&b, 5.65f, 0.48f, 5.38f, 0.22f, 0.22f, 5.85f, 6, 198, 146, 62, 0, 16, 32, true, false);
        g_mesh.sp_castle_keep = mb_finish(&b, 20.0f);
    }

    /* 12. Steampunk Brass Gas-Lamp Post (variant == 1 of PROP_LANTERN!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 0.34f, 0.24f, 0.65f, 6, 218, 196, 148, TEX_SP_BRASS, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.65f, 0.0f, 0.14f, 0.11f, 3.25f, 6, 64, 62, 68, 0, 16, 64, true, true);
        mb_box(&b, -0.10f, 3.15f, -0.10f, 0.72f, 3.32f, 0.10f, 206, 156, 58); /* Brass goose-neck arm */
        mb_box(&b,  0.34f, 2.68f, -0.26f, 0.86f, 3.18f, 0.26f, 255, 224, 118); /* Glowing amber gas globe */
        mb_box(&b,  0.26f, 3.16f, -0.34f, 0.94f, 3.36f, 0.34f, 76, 152, 138);  /* Copper cap */
        g_mesh.sp_lantern = mb_finish(&b, 25.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * STEAMPUNK CITY DECORATIONS (Clock Tower, Cogwheel Monument, Steam Pipe Arch, Boiler Tower!)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* 13. Central Steampunk Brass & Copper Clock Tower (Stone Base + Riveted Belt + Gear/Pipe Shaft + 4x 64x64 Dials!) */
    {
        mb_t b; mb_init(&b, 380, 560);
        /* Rounded Octagonal Stone Ashlar Base topped by Protruding Riveted Brass Collar! */
        mb_prism_t(&b, 0.0f, -0.35f, 0.0f, 2.68f, 2.42f, 2.25f, 8, 132, 130, 138, TEX_STONE_WALL, 96, 48, true, false);
        mb_prism_t(&b, 0.0f,  2.15f, 0.0f, 2.62f, 2.62f, 2.68f, 8, 228, 206, 158, TEX_SP_BRASS, 96, 16, false, false);
        /* Brick Shaft w/ 2 Protruding Riveted Brass Belt Straps + 4x 64x64 Interlocking Gear/Pipe/Gauge Reliefs! */
        mb_box_t(&b, -1.85f,  2.65f, -1.85f, 1.85f, 7.65f, 1.85f, 238, 224, 214, TEX_SP_BRICK, 64, 96, true);
        mb_box_t(&b, -2.02f,  4.45f, -2.02f, 2.02f, 4.78f, 2.02f, 228, 206, 158, TEX_SP_BRASS, 64, 16, false);
        mb_box_t(&b, -2.02f,  6.25f, -2.02f, 2.02f, 6.58f, 2.02f, 228, 206, 158, TEX_SP_BRASS, 64, 16, false);
        mb_box_t(&b, -1.45f,  2.85f,  1.83f, 1.45f, 6.15f, 1.95f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b, -1.45f,  2.85f, -1.95f, 1.45f, 6.15f,-1.83f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b,  1.83f,  2.85f, -1.45f, 1.95f, 6.15f, 1.45f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        mb_box_t(&b, -1.95f,  2.85f, -1.45f,-1.83f, 6.15f, 1.45f, 255, 255, 255, TEX_SP_GEARS, 63, 63, true);
        /* Overhanging Riveted Brass Belfry Cornice + Belfry Cube + 4x Crisp Single 64x64 Victorian Clock Faces! */
        mb_box_t(&b, -2.35f,  7.42f, -2.35f, 2.35f, 7.82f, 2.35f, 228, 206, 158, TEX_SP_BRASS, 64, 16, false);
        mb_box_t(&b, -2.12f,  7.75f, -2.12f, 2.12f, 10.65f, 2.12f, 228, 206, 158, TEX_SP_BRASS, 64, 64, true);
        mb_box_t(&b, -1.32f, 8.05f,  2.10f, 1.32f, 10.28f,  2.24f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b, -1.32f, 8.05f, -2.24f, 1.32f, 10.28f, -2.10f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b,  2.10f, 8.05f, -1.32f, 2.24f, 10.28f,  1.32f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        mb_box_t(&b, -2.24f, 8.05f, -1.32f,-2.10f, 10.28f,  1.32f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true);
        /* Octagonal Verdigris Copper Belfry Dome w/ Riveted Ribs + Brass Finial Spire! */
        mb_prism_t(&b, 0.0f, 10.60f, 0.0f, 2.48f, 2.22f, 11.48f, 8, 216, 238, 232, TEX_SP_COPPER, 64, 24, true, false);
        mb_cone_t(&b,  0.0f, 11.48f, 0.0f, 2.34f, 13.75f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 0.0f, 13.55f, 0.0f, 0.34f, 0.08f, 15.20f, 6, 234, 186, 74, 0, 16, 16, true, false);
        g_mesh.sp_clock_tower = mb_finish(&b, 20.0f);
    }

    /* 14. Interlocking Giant Brass Cogwheel Plaza Monument */
    {
        mb_t b; mb_init(&b, 200, 280);
        mb_box_t(&b, -2.15f, 0.0f, -2.15f, 2.15f, 0.85f, 2.15f, 132, 128, 136, TEX_STONE_WALL, 64, 24, true);
        mb_box_t(&b, -1.45f, 0.85f, -1.45f, 1.45f, 1.45f, 1.45f, 228, 204, 154, TEX_SP_BRASS, 48, 24, true);
        /* Main Vertical Giant Brass Cogwheel */
        mb_box_t(&b, -1.65f, 1.55f, -0.26f, 1.65f, 4.85f, 0.26f, 232, 208, 158, TEX_SP_BRASS, 48, 48, false);
        mb_box(&b, -2.05f, 2.85f, -0.28f, 2.05f, 3.55f, 0.28f, 198, 148, 52);
        mb_box(&b, -0.35f, 1.15f, -0.28f, 0.35f, 5.25f, 0.28f, 198, 148, 52);
        mb_box(&b, -0.52f, 2.68f, -0.44f, 0.52f, 3.72f, 0.44f, 76, 152, 138); /* Copper hub */
        /* Secondary Perpendicular Meshing Copper Cogwheel */
        mb_box_t(&b, 0.65f, 1.35f, -1.25f, 1.15f, 3.55f, 1.25f, 216, 238, 232, TEX_SP_COPPER, 32, 32, false);
        g_mesh.sp_gear_monument = mb_finish(&b, 20.0f);
    }

    /* 15. Overhead Riveted Brass Street Steam-Pipe Arch (Spans 8m Street Openly!) */
    {
        mb_t b; mb_init(&b, 200, 290);
        /* Left & Right Brick & Brass Support Pylons (open 6.8m road gap underneath!) */
        mb_box_t(&b, -4.35f, 0.0f, -0.58f, -3.45f, 4.95f, 0.58f, 236, 220, 210, TEX_SP_BRICK, 32, 64, true);
        mb_box_t(&b,  3.45f, 0.0f, -0.58f,  4.35f, 4.95f, 0.58f, 236, 220, 210, TEX_SP_BRICK, 32, 64, true);
        mb_box(&b, -4.52f, 4.95f, -0.72f, -3.28f, 5.38f, 0.72f, 212, 166, 72); /* Brass pylon cap L */
        mb_box(&b,  3.28f, 4.95f, -0.72f,  4.52f, 5.38f, 0.72f, 212, 166, 72); /* Brass pylon cap R */
        /* Overhead Twin Riveted Brass Steam Pipes + Center Clock Dial + Warm Hanging Lanterns */
        mb_box_t(&b, -4.45f, 4.55f, -0.42f, 4.45f, 5.25f, 0.42f, 228, 206, 158, TEX_SP_BRASS, 96, 32, false);
        mb_box_t(&b, -3.85f, 5.25f, -0.26f, 3.85f, 5.72f, 0.26f, 216, 238, 232, TEX_SP_COPPER, 96, 16, false);
        mb_box_t(&b, -0.62f, 4.30f, -0.52f, 0.62f, 5.56f, 0.52f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, false);
        mb_box(&b, -3.55f, 3.65f, -0.26f, -3.15f, 4.15f, 0.26f, 255, 206, 86);
        mb_box(&b,  3.15f, 3.65f, -0.26f,  3.55f, 4.15f, 0.26f, 255, 206, 86);
        g_mesh.sp_steam_pipe = mb_finish(&b, 20.0f);
    }

    /* 16. Pressurized Brass & Copper Street Steam Boiler / Water Tower (Flanged Collar Rings + Diagonal Braces!) */
    {
        mb_t b; mb_init(&b, 240, 340);
        /* 4 Iron Trestle Legs + Cross Braces */
        mb_box(&b, -1.25f, -0.25f, -1.25f, -0.92f, 2.25f, -0.92f, 54, 56, 64);
        mb_box(&b,  0.92f, -0.25f, -1.25f,  1.25f, 2.25f, -0.92f, 54, 56, 64);
        mb_box(&b, -1.25f, -0.25f,  0.92f, -0.92f, 2.25f,  1.25f, 54, 56, 64);
        mb_box(&b,  0.92f, -0.25f,  0.92f,  1.25f, 2.25f,  1.25f, 54, 56, 64);
        mb_box(&b, -1.20f,  1.05f, -1.16f,  1.20f, 1.26f, -1.00f, 68, 70, 78);
        mb_box(&b, -1.20f,  1.05f,  1.00f,  1.20f, 1.26f,  1.16f, 68, 70, 78);
        /* Riveted Cylindrical Brass Boiler Tank + Top/Bottom Compression Collar Rings + Copper Dome */
        mb_prism_t(&b, 0.0f, 2.15f, 0.0f, 1.55f, 1.55f, 5.15f, 8, 228, 206, 158, TEX_SP_BRASS, 64, 48, false, false);
        mb_prism_t(&b, 0.0f, 2.15f, 0.0f, 1.72f, 1.72f, 2.46f, 8, 78, 82, 92, 0, 16, 16, false, false);
        mb_prism_t(&b, 0.0f, 4.86f, 0.0f, 1.72f, 1.72f, 5.18f, 8, 78, 82, 92, 0, 16, 16, false, false);
        mb_cone_t(&b,  0.0f, 5.15f, 0.0f, 1.68f, 6.55f, 8, 216, 238, 232, TEX_SP_COPPER);
        mb_prism_t(&b, 1.58f, 2.40f, 0.0f, 0.22f, 0.18f, 6.35f, 6, 198, 148, 56, 0, 16, 32, false, false);
        mb_box_t(&b, -0.52f, 3.22f, 1.48f, 0.52f, 4.24f, 1.70f, 255, 255, 255, TEX_CLOCK_FACE, 63, 63, true); /* Crisp 64x64 gauge */
        g_mesh.sp_boiler_tank = mb_finish(&b, 20.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * KATANA WEAPON MESHES (First-Person Foreground + Third-Person Hand Blade!)
     * ══════════════════════════════════════════════════════════════════════════ */
    {
        mb_t b; mb_init(&b, 160, 240);
        /* Traditional Tsuka Hilt (black silk ito wrap over crimson samegawa rayskin + gold kashira cap) */
        mb_box_rgb(&b, -0.044f, -0.36f, -0.046f, 0.044f, -0.28f, 0.046f, 0xE8B838); /* Gold kashira pommel */
        mb_box_rgb(&b, -0.036f, -0.28f, -0.040f, 0.036f,  0.06f, 0.040f, 0x1E1A22); /* Black wrapped grip */
        mb_box_rgb(&b, -0.040f, -0.22f, -0.018f, 0.040f, -0.14f, 0.018f, 0xB82832); /* Crimson diamond wrap */
        mb_box_rgb(&b, -0.040f, -0.10f, -0.018f, 0.040f, -0.02f, 0.018f, 0xB82832);
        /* Round Ornate Gold Tsuba Handguard + Brass Habaki Blade Collar */
        mb_prism_t(&b, 0.0f, 0.055f, 0.0f, 0.115f, 0.115f, 0.095f, 8, 232, 184, 58, 0, 16, 16, false, false);
        mb_box_rgb(&b, -0.028f, 0.095f, -0.056f, 0.028f, 0.165f, 0.056f, 0xE6B840); /* Brass habaki */
        /* Gently Curved Slender Katana Steel Blade (curves subtly backward in +Z -> -Z with razor silver edge!) */
        mb_box_rgb(&b, -0.016f, 0.16f, -0.044f, 0.016f, 0.48f,  0.048f, 0xD2DCE8); /* Lower steel spine */
        mb_box_rgb(&b, -0.012f, 0.16f, -0.054f, 0.012f, 0.48f, -0.018f, 0xF4FAFF); /* Razor hamon edge */
        mb_box_rgb(&b, -0.015f, 0.46f, -0.028f, 0.015f, 0.80f,  0.060f, 0xDAE4F0); /* Mid curved segment */
        mb_box_rgb(&b, -0.011f, 0.46f, -0.038f, 0.011f, 0.80f, -0.004f, 0xF8FCFF);
        mb_box_rgb(&b, -0.013f, 0.78f, -0.004f, 0.013f, 1.12f,  0.076f, 0xE4EEF8); /* Upper curved segment */
        mb_box_rgb(&b, -0.010f, 0.78f, -0.014f, 0.010f, 1.12f,  0.016f, 0xFFFFFF);
        mb_cone_t(&b, 0.0f, 1.10f, 0.044f, 0.042f, 1.32f, 4, 250, 254, 255, 0);    /* Sharp kissaki tip! */
        g_mesh.fp_katana = mb_finish(&b, 22.0f);
    }
    {
        mb_t b; mb_init(&b, 110, 160);
        mb_box_rgb(&b, -0.032f, -0.24f, -0.032f, 0.032f, 0.04f, 0.032f, 0x201C26);
        mb_box_rgb(&b, -0.075f,  0.03f, -0.075f, 0.075f, 0.08f, 0.075f, 0xE8B838);
        mb_box_rgb(&b, -0.018f,  0.08f, -0.036f, 0.018f, 0.56f, 0.038f, 0xDCE6F2);
        mb_box_rgb(&b, -0.016f,  0.54f, -0.012f, 0.016f, 1.04f, 0.058f, 0xF2F8FF);
        mb_cone_t(&b, 0.0f, 1.02f, 0.030f, 0.038f, 1.24f, 4, 250, 254, 255, 0);
        g_mesh.katana_3p = mb_finish(&b, 22.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * ONSEN AREA CHARACTER SKINS: GEISHA ROBES (Model 14) & JP PERIOD MAN (Model 15)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* Model 14: Geisha Kimono Robes (Crimson & Ivory Silk Kimono, Wide Gold Obi Bow, Kanzashi Updo!) */
    {
        mb_t b; mb_init(&b, 240, 340);
        /* Traditional white tabi sandals + full ankle-length crimson silk kimono skirt */
        mb_box(&b, -0.14f, 0.00f, -0.18f, 0.16f, 0.12f, -0.03f, 242, 238, 228);
        mb_box(&b, -0.14f, 0.00f,  0.03f, 0.16f, 0.12f,  0.18f, 242, 238, 228);
        mb_box(&b, -0.24f, 0.10f, -0.28f, 0.24f, 0.84f,  0.28f, 186, 36, 56); /* Flowing crimson kimono skirt */
        mb_box(&b, -0.25f, 0.12f, -0.29f, 0.25f, 0.26f,  0.29f, 236, 186, 78); /* Gold hem brocade */
        /* Kimono Bodice + Ivory Under-Collar (Juban) + Wide Gold Obi Sash + Back Otaiko Bow! */
        mb_taper_torso(&b, 0.82f, 1.44f, 0.19f, 0.24f, 0.23f, 0.28f, 0xC42840u);
        mb_box(&b,  0.17f, 1.26f, -0.11f, 0.25f, 1.46f,  0.11f, 248, 244, 238); /* White kimono collar V */
        mb_box(&b, -0.24f, 0.84f, -0.28f, 0.25f, 1.12f,  0.28f, 236, 184, 58);  /* Wide woven gold obi */
        mb_box(&b, -0.38f, 0.82f, -0.20f, -0.22f, 1.18f, 0.20f, 244, 198, 72);  /* Sculpted back obi bow! */
        /* Wide Graceful Hanging Kimono Sleeves (Furisode) + Hands */
        mb_box(&b, -0.12f, 0.72f, -0.46f, 0.14f, 1.38f, -0.25f, 198, 42, 64);
        mb_box(&b, -0.12f, 0.72f,  0.25f, 0.14f, 1.38f,  0.46f, 198, 42, 64);
        mb_box(&b,  0.04f, 0.88f, -0.36f, 0.16f, 1.00f, -0.24f, 248, 238, 234);
        mb_box(&b,  0.04f, 0.88f,  0.24f, 0.16f, 1.00f,  0.36f, 248, 238, 234);
        /* Porcelain Face (Oshiroi), Expressive Dark Eyes, Ruby Lips, Jet-Black Shimada Updo + Kanzashi Pin! */
        mb_box(&b, -0.18f, 1.46f, -0.19f, 0.20f, 1.88f,  0.19f, 252, 242, 240);
        mb_box(&b, -0.23f, 1.66f, -0.24f, 0.16f, 1.96f,  0.24f,  22,  18,  26); /* Black hair framing sides */
        mb_box(&b, -0.20f, 1.86f, -0.18f, 0.14f, 2.08f,  0.18f,  20,  16,  24); /* Traditional high top bun */
        mb_box(&b, -0.12f, 1.92f, -0.28f, 0.08f, 2.02f,  0.28f, 242, 188, 56);  /* Golden kanzashi pin! */
        mb_box(&b,  0.02f, 1.86f,  0.16f, 0.14f, 1.98f,  0.28f, 236, 72, 108);  /* Sakura hair ornament */
        mb_box(&b,  0.18f, 1.67f, -0.12f, 0.22f, 1.73f, -0.04f,  24,  20,  28); /* Left eye */
        mb_box(&b,  0.18f, 1.67f,  0.04f, 0.22f, 1.73f,  0.12f,  24,  20,  28); /* Right eye */
        mb_box(&b,  0.19f, 1.54f, -0.05f, 0.23f, 1.59f,  0.05f, 214,  34,  52); /* Ruby lips */
        g_mesh.geisha = mb_finish(&b, 30.0f);
    }

    /* Model 15: Japanese Period Men's Outfit (Indigo Haori Jacket, Wide Pleated Hakama, Waist Sash & Topknot!) */
    {
        mb_t b; mb_init(&b, 240, 340);
        /* Wooden geta sandals + Wide Pleated Charcoal-Slate Hakama Trousers */
        mb_box(&b, -0.14f, 0.00f, -0.22f, 0.18f, 0.12f, -0.04f, 148, 104, 62);
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.18f, 0.12f,  0.22f, 148, 104, 62);
        mb_box(&b, -0.22f, 0.12f, -0.28f, 0.22f, 0.80f, -0.02f,  52,  58,  72); /* Left pleated hakama leg */
        mb_box(&b, -0.22f, 0.12f,  0.02f, 0.22f, 0.80f,  0.28f,  52,  58,  72); /* Right pleated hakama leg */
        /* Deep Indigo Haori Period Jacket + Cream Inner Kimono Collar + Gold/Crimson Obi Sash */
        mb_taper_torso(&b, 0.78f, 1.48f, 0.21f, 0.26f, 0.26f, 0.32f, 0x263A64u);
        mb_box(&b,  0.20f, 1.00f, -0.11f, 0.28f, 1.46f,  0.11f, 238, 232, 216); /* Cream inner kimono front */
        mb_box(&b,  0.21f, 0.96f, -0.14f, 0.27f, 1.44f, -0.09f, 214, 174, 72);  /* Gold haori lapel trim */
        mb_box(&b,  0.21f, 0.96f,  0.09f, 0.27f, 1.44f,  0.14f, 214, 174, 72);
        mb_box(&b, -0.25f, 0.76f, -0.30f, 0.26f, 0.94f,  0.30f, 164, 46, 54);   /* Crimson waist sash */
        /* Wide Period Haori Sleeves + Warm Skin Hands */
        mb_box(&b, -0.12f, 0.84f, -0.46f, 0.14f, 1.42f, -0.28f,  38,  58, 102);
        mb_box(&b, -0.12f, 0.84f,  0.28f, 0.14f, 1.42f,  0.46f,  38,  58, 102);
        mb_box(&b,  0.02f, 0.78f, -0.42f, 0.14f, 0.90f, -0.30f, 232, 188, 152);
        mb_box(&b,  0.02f, 0.78f,  0.30f, 0.14f, 0.90f,  0.42f, 232, 188, 152);
        /* Warm Expressive Face + Traditional Dark Hair & Edo Chonmage Topknot! */
        mb_box(&b, -0.19f, 1.50f, -0.19f, 0.21f, 1.92f,  0.19f, 234, 190, 154);
        mb_box(&b, -0.22f, 1.78f, -0.22f, 0.16f, 1.98f,  0.22f,  26,  24,  30); /* Black hair cap */
        mb_box(&b, -0.14f, 1.96f, -0.07f, 0.08f, 2.10f,  0.07f,  24,  22,  28); /* Topknot chonmage! */
        mb_box(&b,  0.19f, 1.70f, -0.12f, 0.23f, 1.76f, -0.04f,  28,  24,  30); /* Left eye */
        mb_box(&b,  0.19f, 1.70f,  0.04f, 0.23f, 1.76f,  0.12f,  28,  24,  30); /* Right eye */
        mb_box(&b,  0.19f, 1.57f, -0.07f, 0.23f, 1.61f,  0.07f, 168, 106,  84); /* Calm smile */
        g_mesh.jp_man = mb_finish(&b, 30.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * ONSEN / JAPANESE HOT SPRINGS RESORT THEME COLLECTION (variant == 2!)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* 1. Yukimi Onsen Ryokan Inn (2-Story Tiered Japanese Kawara Roof, Hinoki Cedar, Shoji & Red Noren!) */
    {
        mb_t b; mb_init(&b, 300, 420);
        mb_box_t(&b, -4.35f, 0.0f, -3.55f, 4.35f, 0.45f, 3.55f, 108, 104, 110, TEX_STONE_WALL, 96, 16, true);
        mb_box_t(&b, -4.15f, 0.45f, -3.35f, 4.15f, 3.35f, 3.35f, 232, 222, 198, TEX_ONSEN_TIMBER, 128, 64, true);
        /* Lower Sweeping Eaves Skirt */
        mb_box_t(&b, -4.75f, 3.25f, -3.95f, 4.75f, 3.72f, 3.95f, 72, 82, 102, TEX_ONSEN_ROOF, 128, 32, true);
        /* Upper Second-Story Ryokan Guest Floor */
        mb_box_t(&b, -3.45f, 3.70f, -2.75f, 3.45f, 6.20f, 2.75f, 236, 226, 202, TEX_ONSEN_TIMBER, 96, 48, true);
        /* Sweeping Tiered Upper Kawara Tile Roof w/ Pale Ridge Cap */
        mb_roof_t(&b, -4.15f, 6.15f, -3.45f, 4.15f, 8.25f, 3.45f, 74, 84, 104, TEX_ONSEN_ROOF);
        mb_box(&b, -4.25f, 8.10f, -0.24f, 4.25f, 8.42f, 0.24f, 224, 218, 206); /* Ridge beam */
        /* Entrance Wood Porch + Crimson Noren Split Curtain (+Z) + Hanging Red/Amber Paper Lanterns! */
        mb_box(&b, -1.55f, 0.45f, 3.32f, 1.55f, 2.65f, 3.48f, 62, 42, 28);
        mb_box(&b, -1.45f, 1.72f, 3.46f, -0.06f, 2.62f, 3.58f, 178, 36, 46); /* Left crimson noren */
        mb_box(&b,  0.06f, 1.72f, 3.46f,  1.45f, 2.62f, 3.58f, 178, 36, 46); /* Right crimson noren */
        mb_box(&b, -2.15f, 2.25f, 3.52f, -1.75f, 2.85f, 3.92f, 255, 198, 86); /* Hanging glowing lantern L */
        mb_box(&b,  1.75f, 2.25f, 3.52f,  2.15f, 2.85f, 3.92f, 255, 198, 86); /* Hanging glowing lantern R */
        mb_box(&b, -2.55f, 4.35f, 2.72f, -0.85f, 5.55f, 2.84f, 255, 228, 146); /* Warm shoji glow upstairs */
        mb_box(&b,  0.85f, 4.35f, 2.72f,  2.55f, 5.55f, 2.84f, 255, 228, 146);
        g_mesh.on_inn_ext = mb_finish(&b, 20.0f);
    }

    /* 2. Onsen Tea & Coffee Bar (Cedar & Shoji Café, Indigo Noren, Slatted Awning & Warm Lanterns!) */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -3.55f, 0.0f, -2.85f, 3.55f, 0.35f, 2.85f, 102, 98, 104, TEX_STONE_WALL, 96, 16, true);
        mb_box_t(&b, -3.35f, 0.35f, -2.65f, 3.35f, 3.35f, 2.65f, 232, 222, 198, TEX_ONSEN_TIMBER, 96, 64, true);
        mb_roof_t(&b, -4.05f, 3.30f, -3.35f, 4.05f, 5.45f, 3.35f, 74, 84, 104, TEX_ONSEN_ROOF);
        mb_box(&b, -4.12f, 5.32f, -0.20f, 4.12f, 5.60f, 0.20f, 224, 218, 206);
        /* Cedar Front Serving Counter & Awning + Indigo-Gold Tea Noren (+Z) */
        mb_box(&b, -3.35f, 2.55f, 2.65f, 3.35f, 2.88f, 3.65f, 92, 62, 38);
        mb_box(&b, -1.25f, 0.35f, 2.62f, 1.25f, 2.45f, 2.76f, 58, 38, 26);
        mb_box(&b, -1.18f, 1.65f, 2.74f, -0.05f, 2.42f, 2.86f, 42, 72, 134);  /* Indigo noren L */
        mb_box(&b,  0.05f, 1.65f, 2.74f,  1.18f, 2.42f, 2.86f, 42, 72, 134);  /* Indigo noren R */
        mb_box(&b, -2.85f, 1.15f, 2.62f, -1.55f, 2.25f, 2.78f, 255, 220, 128);/* Glowing café window */
        mb_box(&b,  1.55f, 1.15f, 2.62f,  2.85f, 2.25f, 2.78f, 255, 220, 128);
        mb_box(&b, -2.45f, 2.02f, 3.20f, -2.05f, 2.58f, 3.60f, 232, 62, 54);  /* Red chōchin lantern */
        mb_box(&b,  2.05f, 2.02f, 3.20f,  2.45f, 2.58f, 3.60f, 232, 62, 54);
        g_mesh.on_coffee_shop = mb_finish(&b, 20.0f);
    }

    /* 3. Onsen Bathhouse Pavilion (variant==2 of PROP_COTTAGE) & Guest Villas (Chalet/Coastal) */
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.15f, 0.0f, -2.65f, 3.15f, 0.38f, 2.65f, 102, 98, 104, TEX_STONE_WALL, 64, 16, true);
        mb_box_t(&b, -2.95f, 0.38f, -2.45f, 2.95f, 3.15f, 2.45f, 232, 222, 198, TEX_ONSEN_TIMBER, 96, 64, true);
        mb_roof_t(&b, -3.65f, 3.10f, -3.15f, 3.65f, 5.10f, 3.15f, 74, 84, 104, TEX_ONSEN_ROOF);
        mb_box(&b, -3.72f, 4.98f, -0.18f, 3.72f, 5.24f, 0.18f, 224, 218, 206);
        /* Bathhouse Sky-Blue/Crimson Onsen Noren (+Z) & Warm Shoji Panels */
        mb_box(&b, -1.05f, 0.38f, 2.42f, 1.05f, 2.35f, 2.58f, 58, 38, 26);
        mb_box(&b, -0.98f, 1.55f, 2.56f, -0.04f, 2.32f, 2.68f, 38, 118, 178); /* Blue bathhouse noren */
        mb_box(&b,  0.04f, 1.55f, 2.56f,  0.98f, 2.32f, 2.68f, 186, 46, 56);  /* Red bathhouse noren */
        mb_box(&b, -1.65f, 2.05f, 2.56f, -1.25f, 2.55f, 2.96f, 255, 210, 102);
        mb_box(&b,  1.25f, 2.05f, 2.56f,  1.65f, 2.55f, 2.96f, 255, 210, 102);
        g_mesh.on_cottage = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.10f, 0.0f, -2.55f, 3.10f, 0.72f, 2.55f, 108, 104, 110, TEX_STONE_WALL, 64, 24, true);
        mb_box_t(&b, -2.92f, 0.72f, -2.40f, 2.92f, 3.35f, 2.40f, 232, 222, 198, TEX_ONSEN_TIMBER, 96, 48, true);
        mb_roof_t(&b, -3.65f, 3.30f, -3.10f, 3.65f, 5.25f, 3.10f, 74, 84, 104, TEX_ONSEN_ROOF);
        mb_box(&b, -3.72f, 5.14f, -0.18f, 3.72f, 5.38f, 0.18f, 224, 218, 206);
        mb_box(&b, -0.92f, 0.72f, 2.38f, 0.92f, 2.48f, 2.54f, 64, 42, 28);
        mb_box(&b, -0.84f, 1.72f, 2.52f, 0.84f, 2.42f, 2.64f, 168, 42, 52);
        mb_box(&b, -2.35f, 1.35f, 2.38f, -1.25f, 2.35f, 2.50f, 255, 224, 134);
        mb_box(&b,  1.25f, 1.35f, 2.38f,  2.35f, 2.35f, 2.50f, 255, 224, 134);
        g_mesh.on_house_chalet = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.25f, 0.0f, -2.55f, 3.25f, 0.42f, 3.15f, 122, 86, 52, TEX_WOOD_FLOOR, 96, 64, true); /* Engawa wood veranda! */
        mb_box_t(&b, -2.95f, 0.42f, -2.45f, 2.95f, 3.25f, 2.35f, 236, 226, 202, TEX_ONSEN_TIMBER, 96, 48, true);
        mb_roof_t(&b, -3.70f, 3.20f, -3.05f, 3.70f, 5.15f, 3.45f, 74, 84, 104, TEX_ONSEN_ROOF);
        mb_box(&b, -3.76f, 5.02f, 0.05f, 3.76f, 5.28f, 0.40f, 224, 218, 206);
        mb_box(&b, -0.88f, 0.42f, 2.32f, 0.88f, 2.38f, 2.48f, 58, 38, 26);
        mb_box(&b, -0.82f, 1.58f, 2.46f, 0.82f, 2.32f, 2.58f, 44, 86, 138);
        mb_box(&b, -2.45f, 1.15f, 2.32f, -1.25f, 2.25f, 2.46f, 255, 224, 134);
        mb_box(&b,  1.25f, 1.15f, 2.32f,  2.45f, 2.25f, 2.46f, 255, 224, 134);
        g_mesh.on_house_coastal = mb_finish(&b, 20.0f);
    }

    /* 4. Carved Stone Torō Japanese Garden Lantern (variant == 2 of PROP_LANTERN!) */
    {
        mb_t b; mb_init(&b, 130, 180);
        mb_box_t(&b, -0.48f, 0.0f, -0.48f, 0.48f, 0.34f, 0.48f, 134, 136, 140, TEX_STONE_WALL, 32, 16, true);
        mb_prism_t(&b, 0.0f, 0.34f, 0.0f, 0.22f, 0.18f, 1.68f, 6, 146, 148, 152, TEX_STONE_WALL, 24, 48, true, true);
        mb_box(&b, -0.46f, 1.66f, -0.46f, 0.46f, 1.88f, 0.46f, 136, 138, 142); /* Platform */
        mb_box(&b, -0.34f, 1.88f, -0.34f, 0.34f, 2.46f, 0.34f, 255, 214, 108); /* Glowing amber paper chamber */
        mb_box(&b, -0.38f, 1.88f, -0.38f, -0.26f, 2.46f, -0.26f, 126, 128, 132);
        mb_box(&b,  0.26f, 1.88f, -0.38f,  0.38f, 2.46f, -0.26f, 126, 128, 132);
        mb_box(&b, -0.38f, 1.88f,  0.26f, -0.26f, 2.46f,  0.38f, 126, 128, 132);
        mb_box(&b,  0.26f, 1.88f,  0.26f,  0.38f, 2.46f,  0.38f, 126, 128, 132);
        mb_cone_t(&b, 0.0f, 2.44f, 0.0f, 0.72f, 2.94f, 6, 132, 136, 142, TEX_STONE_WALL); /* Flared stone pagoda roof */
        mb_box(&b, -0.10f, 2.92f, -0.10f, 0.10f, 3.12f, 0.10f, 154, 156, 160); /* Lotus finial */
        g_mesh.on_lantern = mb_finish(&b, 22.0f);
    }

    /* 5. Outdoor Rotenburo Hot Spring Rock Basin (Volcanic Rim, Turquoise Mineral Water, Bamboo Spout & Cedar Deck!) */
    {
        mb_t b; mb_init(&b, 260, 380);
        /* Warm Hinoki Cedar Soaking Deck Step on front (+Z) */
        mb_box_t(&b, -2.55f, 0.00f, 2.10f, 2.55f, 0.34f, 3.25f, 168, 124, 76, TEX_WOOD_FLOOR, 96, 32, true);
        /* Volcanic Rock Basin Perimeter Rim (4 chunky staggered stone walls enclosing the steaming pool!) */
        mb_box_t(&b, -3.25f, 0.00f, -2.65f, 3.25f, 0.88f, -1.95f, 94, 96, 102, TEX_CAVE_WALL, 96, 24, true); /* Back boulder rim */
        mb_box_t(&b, -3.25f, 0.00f,  1.65f, 3.25f, 0.62f,  2.20f, 96, 98, 104, TEX_CAVE_WALL, 96, 24, true); /* Front low step rim */
        mb_box_t(&b, -3.35f, 0.00f, -2.20f,-2.55f, 0.82f,  2.15f, 88, 92,  98, TEX_CAVE_WALL, 64, 24, true); /* Left boulder rim */
        mb_box_t(&b,  2.55f, 0.00f, -2.20f, 3.35f, 0.82f,  2.15f, 88, 92,  98, TEX_CAVE_WALL, 64, 24, true); /* Right boulder rim */
        /* Scenic Mossy Corner Accent Boulders */
        mb_box(&b, -3.35f, 0.72f, -2.75f, -1.95f, 1.55f, -1.65f, 82, 92, 86);
        mb_box(&b,  1.85f, 0.72f, -2.75f,  3.35f, 1.72f, -1.55f, 78, 88, 84);
        /* Steaming Mineral Turquoise Hot Spring Water Surface! */
        mb_box(&b, -2.62f, 0.12f, -2.02f, 2.62f, 0.56f, 1.72f, 84, 214, 224);
        mb_box(&b, -2.10f, 0.54f, -1.45f, 2.10f, 0.59f, 1.20f, 146, 238, 244); /* Bright mineral shimmer */
        /* Bamboo Privacy Fence Along Back + Bamboo Shishi-Odoshi Water Spout Pouring Into Spring! */
        mb_box(&b, -3.35f, 0.85f, -2.68f, 3.35f, 2.28f, -2.50f, 134, 152, 86);  /* Woven bamboo screen */
        mb_box(&b, -3.35f, 1.48f, -2.72f, 3.35f, 1.58f, -2.46f, 78, 62, 42);    /* Dark rope tie */
        mb_box(&b, -0.18f, 0.85f, -2.25f, 0.18f, 1.42f, -1.42f, 142, 166, 82);  /* Bamboo hot water spout */
        mb_box(&b, -0.10f, 0.55f, -1.52f, 0.10f, 1.24f, -1.32f, 186, 246, 252); /* Pouring spring stream! */
        /* Wooden Onsen Bucket & Folded White Towel Sitting On Cedar Deck */
        mb_box(&b,  1.65f, 0.34f,  2.35f, 2.10f, 0.68f,  2.80f, 198, 154, 92);
        mb_box(&b, -2.10f, 0.34f,  2.40f,-1.55f, 0.48f,  2.85f, 246, 248, 252);
        g_mesh.onsen_pool = mb_finish(&b, 20.0f);
    }

    /* 6. Traditional Vermilion & Cedar Japanese Torii Entrance Gate (Open Walkable 5.4m Arch!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        /* Stone Plinths + Twin Vermilion Pillars */
        mb_box(&b, -3.05f, 0.0f, -0.45f, -2.35f, 0.65f, 0.45f, 68, 66, 72);
        mb_box(&b,  2.35f, 0.0f, -0.45f,  3.05f, 0.65f, 0.45f, 68, 66, 72);
        mb_prism_t(&b, -2.70f, 0.65f, 0.0f, 0.28f, 0.25f, 4.95f, 8, 206, 48, 38, 0, 16, 64, false, false);
        mb_prism_t(&b,  2.70f, 0.65f, 0.0f, 0.28f, 0.25f, 4.95f, 8, 206, 48, 38, 0, 16, 64, false, false);
        /* Lower Tie Beam (Nuki) + Center Tablet (Gakuzuka) + Sweeping Upper Kasagi Lintel w/ Dark Cap */
        mb_box(&b, -3.55f, 3.85f, -0.22f, 3.55f, 4.22f, 0.22f, 206, 48, 38);
        mb_box(&b, -0.34f, 4.20f, -0.24f, 0.34f, 4.88f, 0.24f, 34, 32, 38);
        mb_box(&b, -0.22f, 4.32f, -0.26f, 0.22f, 4.76f, 0.26f, 236, 188, 62); /* Gold kanji plaque */
        mb_box(&b, -4.15f, 4.78f, -0.34f, 4.15f, 5.18f, 0.34f, 214, 52, 40);
        mb_box(&b, -4.35f, 5.16f, -0.40f, 4.35f, 5.42f, 0.40f, 38, 40, 48);   /* Dark cap beam */
        g_mesh.onsen_torii = mb_finish(&b, 20.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * MEDIEVAL FEUDAL CHARACTER SKINS: BARON (Model 16) & PLATE KNIGHT (Model 17)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* Model 16: Feudal Baron (Fur-Trimmed Crimson Velvet Mantle, Gold Chain of Office & Golden Coronet!) */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box(&b, -0.14f, 0.00f, -0.22f, 0.16f, 0.72f, -0.04f,  46,  34,  28); /* Riding boots */
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.16f, 0.72f,  0.22f,  46,  34,  28);
        mb_taper_torso(&b, 0.70f, 1.48f, 0.22f, 0.28f, 0.26f, 0.34f, 0x8E1E2Cu); /* Deep crimson velvet doublet */
        mb_box(&b, -0.26f, 0.70f, -0.32f, 0.28f, 0.86f,  0.32f, 232, 184, 58);   /* Gilded belt */
        mb_box(&b,  0.16f, 1.18f, -0.24f, 0.30f, 1.44f,  0.24f, 244, 202, 68);   /* Gold chain of office */
        /* Ermine Fur Mantle & Flowing Royal Crimson Cape */
        mb_box(&b, -0.36f, 0.22f, -0.36f, -0.22f, 1.46f, 0.36f, 128,  22,  36);
        mb_box(&b, -0.32f, 1.36f, -0.38f,  0.26f, 1.54f, 0.38f, 244, 240, 234);  /* White ermine fur collar! */
        mb_box(&b, -0.12f, 0.88f, -0.44f,  0.14f, 1.38f,-0.28f, 146,  28,  42);
        mb_box(&b, -0.12f, 0.88f,  0.28f,  0.14f, 1.38f, 0.44f, 146,  28,  42);
        mb_box(&b,  0.00f, 0.76f, -0.42f,  0.14f, 0.90f,-0.30f, 234, 192, 158);
        mb_box(&b,  0.00f, 0.76f,  0.30f,  0.14f, 0.90f, 0.42f, 234, 192, 158);
        /* Noble Bearded Face + Golden Baron's Coronet Crown! */
        mb_box(&b, -0.19f, 1.52f, -0.20f,  0.21f, 1.94f, 0.20f, 236, 194, 160);
        mb_box(&b, -0.22f, 1.78f, -0.22f,  0.18f, 1.96f, 0.22f,  98,  76,  60);  /* Silver-brown hair */
        mb_box(&b,  0.14f, 1.48f, -0.16f,  0.25f, 1.66f, 0.16f,  94,  72,  56);  /* Noble trimmed beard */
        mb_box(&b,  0.19f, 1.72f, -0.12f,  0.23f, 1.78f,-0.04f,  32,  28,  34);  /* Eyes */
        mb_box(&b,  0.19f, 1.72f,  0.04f,  0.23f, 1.78f, 0.12f,  32,  28,  34);
        mb_box(&b, -0.22f, 1.92f, -0.22f,  0.22f, 2.06f, 0.22f, 246, 204,  62);  /* Golden Coronet Crown! */
        mb_box(&b,  0.12f, 2.04f, -0.06f,  0.22f, 2.16f, 0.06f, 232,  38,  48);  /* Ruby crown jewel */
        g_mesh.baron = mb_finish(&b, 30.0f);
    }

    /* Model 17: Plate-Armored Medieval Knight (Steel Plate, Plumed Great-Helm, Kite Shield & Longsword!) */
    {
        mb_t b; mb_init(&b, 260, 360);
        /* Steel Greaves */
        mb_box(&b, -0.15f, 0.00f, -0.22f,  0.16f, 0.74f, -0.04f, 154, 164, 178);
        mb_box(&b, -0.15f, 0.00f,  0.04f,  0.16f, 0.74f,  0.22f, 154, 164, 178);
        /* Steel Plate Cuirass + Crimson/Gold Heraldic Tabard + Broad Steel Pauldrons */
        mb_taper_torso(&b, 0.72f, 1.48f, 0.21f, 0.26f, 0.26f, 0.32f, 0xA6B2C2u);
        mb_box(&b,  0.18f, 0.62f, -0.16f,  0.28f, 1.40f,  0.16f, 172,  32,  42); /* Heraldic crimson tabard */
        mb_box(&b,  0.25f, 0.94f, -0.05f,  0.30f, 1.28f,  0.05f, 242, 198,  62); /* Gold heraldic cross */
        mb_box(&b,  0.25f, 1.08f, -0.12f,  0.30f, 1.16f,  0.12f, 242, 198,  62);
        mb_box(&b, -0.18f, 1.24f, -0.46f,  0.18f, 1.52f, -0.26f, 184, 194, 208); /* Left pauldron */
        mb_box(&b, -0.18f, 1.24f,  0.26f,  0.18f, 1.52f,  0.46f, 184, 194, 208); /* Right pauldron */
        mb_box(&b, -0.10f, 0.82f, -0.44f,  0.14f, 1.26f, -0.28f, 156, 166, 180);
        mb_box(&b, -0.10f, 0.82f,  0.28f,  0.14f, 1.26f,  0.44f, 156, 166, 180);
        /* Visored Steel Great-Helm + Soaring Crimson Knight Plume! */
        mb_box(&b, -0.21f, 1.50f, -0.21f,  0.23f, 1.98f,  0.21f, 182, 192, 206);
        mb_box(&b,  0.21f, 1.72f, -0.16f,  0.26f, 1.78f,  0.16f,  26,  28,  34); /* Visor slit */
        mb_box(&b,  0.21f, 1.56f, -0.04f,  0.26f, 1.90f,  0.04f, 232, 186,  62); /* Gold helm crest */
        mb_box(&b, -0.26f, 1.94f, -0.07f,  0.12f, 2.26f,  0.07f, 214,  34,  44); /* Crimson helmet plume! */
        /* Heraldic Kite Shield on Left Arm (-Z) + Upright Steel Longsword in Right Hand (+Z)! */
        mb_box(&b, -0.02f, 0.62f, -0.56f,  0.34f, 1.38f, -0.44f, 168,  32,  44);
        mb_box(&b,  0.04f, 0.72f, -0.58f,  0.28f, 1.28f, -0.42f, 236, 190,  62);
        mb_box(&b,  0.04f, 0.78f,  0.34f,  0.14f, 1.06f,  0.44f,  74,  52,  32); /* Hilt */
        mb_box(&b, -0.04f, 1.04f,  0.24f,  0.22f, 1.12f,  0.54f, 232, 184,  58); /* Crossguard */
        mb_box(&b,  0.06f, 1.12f,  0.36f,  0.14f, 2.12f,  0.42f, 224, 234, 246); /* Gleaming blade! */
        g_mesh.knight = mb_finish(&b, 26.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * MEDIEVAL FIGHTER VILLAGE THEME COLLECTION (variant == 3 on buildings!)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* 1. Medieval House Style 1: Thatched Half-Timber Squire Cottage */
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.05f, 0.0f, -2.55f, 3.05f, 0.72f, 2.55f, 118, 114, 118, TEX_STONE_WALL, 64, 24, true);
        mb_box_t(&b, -2.92f, 0.72f, -2.42f, 2.92f, 3.15f, 2.42f, 230, 218, 192, TEX_MED_TIMBER, 96, 64, true);
        mb_roof_t(&b, -3.55f, 3.05f, -3.05f, 3.55f, 5.55f, 3.05f, 194, 156, 84, TEX_MED_THATCH);
        mb_box_t(&b,  1.65f, 3.20f, -1.65f, 2.45f, 5.95f, -0.85f, 112, 108, 114, TEX_STONE_WALL, 32, 48, true); /* Stone chimney */
        mb_box(&b, -0.78f, 0.0f, 2.40f, 0.78f, 2.15f, 2.58f, 78, 52, 34);  /* Oak arched door */
        mb_box_t(&b, -2.25f, 1.35f, 2.40f, -1.25f, 2.25f, 2.52f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true); /* Warm leaded window */
        mb_box_t(&b,  1.25f, 1.35f, 2.40f,  2.25f, 2.25f, 2.52f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_cottage = mb_finish(&b, 20.0f);
    }

    /* 2. Medieval House Style 2: Stone-Base Jettied Half-Timber Yeoman House w/ Slate Roof */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -2.95f, 0.0f, -2.45f, 2.95f, 2.55f, 2.45f, 122, 118, 124, TEX_STONE_WALL, 96, 48, true);
        /* Overhanging Jettied Tudor Upper Story! */
        mb_box_t(&b, -3.28f, 2.55f, -2.78f, 3.28f, 4.95f, 2.78f, 232, 220, 194, TEX_MED_TIMBER, 96, 48, true);
        mb_roof_t(&b, -3.65f, 4.90f, -3.15f, 3.65f, 7.05f, 3.15f, 82, 88, 106, TEX_MED_SLATE);
        mb_box(&b, -0.82f, 0.0f, 2.42f, 0.82f, 2.18f, 2.58f, 72, 48, 30);
        mb_box_t(&b, -2.25f, 3.25f, 2.74f, -1.15f, 4.25f, 2.88f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.15f, 3.25f, 2.74f,  2.25f, 4.25f, 2.88f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_house_chalet = mb_finish(&b, 20.0f);
    }

    /* 3. Medieval House Style 3: Timber-Frame Knight's Longhouse w/ Heraldic Shield Crest */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -3.35f, 0.0f, -2.45f, 3.35f, 0.55f, 2.45f, 108, 104, 110, TEX_STONE_WALL, 96, 16, true);
        mb_box_t(&b, -3.20f, 0.55f, -2.35f, 3.20f, 3.35f, 2.35f, 224, 210, 184, TEX_MED_TIMBER, 128, 64, true);
        mb_roof_t(&b, -3.75f, 3.28f, -2.95f, 3.75f, 5.45f, 2.95f, 82, 88, 106, TEX_MED_SLATE);
        mb_box(&b, -0.86f, 0.0f, 2.32f, 0.86f, 2.25f, 2.48f, 76, 50, 32);
        mb_box(&b, -0.45f, 2.55f, 2.34f, 0.45f, 3.25f, 2.50f, 178, 34, 44);  /* Crimson heraldic shield crest */
        mb_box(&b, -0.14f, 2.65f, 2.48f, 0.14f, 3.15f, 2.56f, 242, 198, 64);
        mb_box_t(&b, -2.55f, 1.35f, 2.32f, -1.45f, 2.25f, 2.46f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.45f, 1.35f, 2.32f,  2.55f, 2.25f, 2.46f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_house_coastal = mb_finish(&b, 20.0f);
    }

    /* 4. Medieval 2-Story Overhanging Townhome */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -2.95f, 0.0f, -2.65f, 2.95f, 3.05f, 2.65f, 122, 118, 124, TEX_STONE_WALL, 96, 64, true);
        mb_box_t(&b, -3.28f, 3.05f, -2.95f, 3.28f, 5.85f, 2.95f, 232, 220, 194, TEX_MED_TIMBER, 96, 64, true);
        mb_roof_t(&b, -3.65f, 5.80f, -3.25f, 3.65f, 7.95f, 3.25f, 82, 88, 106, TEX_MED_SLATE);
        mb_box(&b, -0.82f, 0.0f, 2.62f, 0.82f, 2.20f, 2.78f, 74, 48, 30);
        mb_box_t(&b, -2.25f, 3.85f, 2.92f, -1.15f, 4.95f, 3.06f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.15f, 3.85f, 2.92f,  2.25f, 4.95f, 3.06f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_townhome = mb_finish(&b, 20.0f);
    }

    /* 5. Medieval Tavern & Inn ("The Iron Boar" — Half-Timber 2-Story, Stone Chimney & Hanging Sign!) */
    {
        mb_t b; mb_init(&b, 280, 380);
        mb_box_t(&b, -4.15f, 0.0f, -3.25f, 4.15f, 3.15f, 3.25f, 122, 118, 124, TEX_STONE_WALL, 128, 64, true);
        mb_box_t(&b, -4.45f, 3.15f, -3.55f, 4.45f, 6.05f, 3.55f, 232, 220, 194, TEX_MED_TIMBER, 128, 64, true);
        mb_roof_t(&b, -4.85f, 6.00f, -3.95f, 4.85f, 8.25f, 3.95f, 82, 88, 106, TEX_MED_SLATE);
        mb_box_t(&b, -3.45f, 5.50f, -2.25f, -2.35f, 8.95f, -1.15f, 108, 104, 112, TEX_STONE_WALL, 32, 64, true);
        mb_box(&b, -1.25f, 0.0f, 3.22f, 1.25f, 2.48f, 3.40f, 76, 50, 32);
        mb_box(&b,  1.85f, 2.65f, 3.25f, 2.85f, 2.82f, 4.25f, 46, 46, 54);    /* Iron tavern sign bracket */
        mb_box(&b,  2.05f, 1.78f, 3.92f, 2.65f, 2.65f, 4.12f, 178, 36, 46);   /* Hanging tavern shield sign */
        mb_box_t(&b, -3.15f, 3.85f, 3.52f, -1.65f, 5.05f, 3.66f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.65f, 3.85f, 3.52f,  3.15f, 5.05f, 3.66f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_inn_ext = mb_finish(&b, 20.0f);
    }

    /* 6. Medieval Fighter's Great Hall & Garrison (PROP_GUILD_HALL, variant==3) */
    {
        mb_t b; mb_init(&b, 300, 420);
        mb_box_t(&b, -5.05f, 0.0f, -3.65f, 5.05f, 3.55f, 3.65f, 118, 116, 124, TEX_STONE_WALL, 128, 64, true);
        mb_box_t(&b, -4.85f, 3.55f, -3.45f, 4.85f, 6.25f, 3.45f, 230, 218, 192, TEX_MED_TIMBER, 128, 64, true);
        mb_roof_t(&b, -5.45f, 6.20f, -4.05f, 5.45f, 8.65f, 4.05f, 82, 88, 106, TEX_MED_SLATE);
        /* Grand Arched Oak Portal + Twin Crimson & Gold Fighter Banners (+Z) */
        mb_box(&b, -1.55f, 0.0f, 3.62f, 1.55f, 3.05f, 3.85f, 72, 46, 28);
        mb_box(&b, -3.45f, 1.25f, 3.65f, -2.45f, 4.85f, 3.82f, 182, 32, 42);  /* Left Fighter Banner */
        mb_box(&b,  2.45f, 1.25f, 3.65f,  3.45f, 4.85f, 3.82f, 182, 32, 42);  /* Right Fighter Banner */
        mb_box(&b, -3.15f, 2.35f, 3.80f, -2.75f, 4.15f, 3.88f, 244, 198, 64); /* Gold sword emblem */
        mb_box(&b,  2.75f, 2.35f, 3.80f,  3.15f, 4.15f, 3.88f, 244, 198, 64);
        mb_box_t(&b, -1.25f, 4.15f, 3.44f,  1.25f, 5.55f, 3.60f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_guild_hall = mb_finish(&b, 20.0f);
    }

    /* 7. Medieval Provisions Outfitter (GEN_SHOP), Armorer's Smithy (FORGE), Hearth Roast (COFFEE) & Bounty Board (KIOSK) */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -3.65f, 0.0f, -2.85f, 3.65f, 3.45f, 2.85f, 230, 218, 192, TEX_MED_TIMBER, 128, 64, true);
        mb_roof_t(&b, -4.15f, 3.40f, -3.35f, 4.15f, 5.75f, 3.35f, 194, 156, 84, TEX_MED_THATCH);
        mb_box(&b, -3.25f, 2.45f, 2.82f, 3.25f, 2.85f, 3.95f, 178, 38, 46);   /* Crimson market awning */
        mb_box(&b, -1.15f, 0.0f, 2.82f, 1.15f, 2.35f, 2.98f, 76, 50, 32);
        mb_box(&b, -2.95f, 0.0f, 2.92f, -1.65f, 0.95f, 3.68f, 142, 98, 56);   /* Supply crates */
        mb_box(&b,  1.65f, 0.0f, 2.92f,  2.95f, 0.95f, 3.68f, 142, 98, 56);
        g_mesh.med_gen_shop = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 260, 360);
        mb_box_t(&b, -3.65f, 0.0f, -2.95f, 3.65f, 3.55f, 2.95f, 108, 104, 112, TEX_STONE_WALL, 96, 64, true);
        mb_roof_t(&b, -4.15f, 3.50f, -3.45f, 4.15f, 5.75f, 3.45f, 76, 82, 98, TEX_MED_SLATE);
        mb_box_t(&b, -3.25f, 3.60f, -2.25f, -1.95f, 7.65f, -0.95f, 92, 88, 96, TEX_STONE_WALL, 48, 96, true); /* Tall furnace chimney! */
        mb_box(&b, -1.15f, 0.0f, 2.92f, 1.15f, 2.48f, 3.12f, 68, 44, 28);
        mb_box(&b,  1.45f, 0.65f, 2.92f, 2.85f, 1.95f, 3.16f, 255, 118, 32);  /* Glowing forge furnace */
        mb_box(&b, -2.65f, 2.35f, 2.94f, -1.65f, 3.15f, 3.14f, 184, 192, 206);/* Hanging iron anvil sign */
        g_mesh.med_forge = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.35f, 0.0f, -2.65f, 3.35f, 3.25f, 2.65f, 230, 218, 192, TEX_MED_TIMBER, 96, 64, true);
        mb_roof_t(&b, -3.85f, 3.20f, -3.15f, 3.85f, 5.45f, 3.15f, 194, 156, 84, TEX_MED_THATCH);
        mb_box(&b, -1.05f, 0.0f, 2.62f, 1.05f, 2.35f, 2.78f, 76, 50, 32);
        mb_box_t(&b, -2.65f, 1.25f, 2.62f, -1.45f, 2.25f, 2.76f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.45f, 1.25f, 2.62f,  2.65f, 2.25f, 2.76f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.med_coffee_shop = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_box_t(&b, -1.95f, 0.0f, -1.35f, 1.95f, 1.05f, 1.35f, 112, 108, 114, TEX_STONE_WALL, 64, 24, true);
        mb_box(&b, -1.78f, 1.05f, -1.18f, -1.52f, 3.05f, -0.92f, 82, 54, 34);
        mb_box(&b,  1.52f, 1.05f, -1.18f,  1.78f, 3.05f, -0.92f, 82, 54, 34);
        mb_box(&b, -1.78f, 1.05f,  0.92f, -1.52f, 3.05f,  1.18f, 82, 54, 34);
        mb_box(&b,  1.52f, 1.05f,  0.92f,  1.78f, 3.05f,  1.18f, 82, 54, 34);
        mb_roof_t(&b, -2.35f, 3.00f, -1.75f, 2.35f, 4.35f, 1.75f, 194, 156, 84, TEX_MED_THATCH);
        mb_box_t(&b, -1.15f, 1.35f, -0.18f, 1.15f, 2.75f, 0.18f, 255, 255, 255, TEX_NOTICE_BOARD, 63, 63, false); /* Pinned parchment bounties */
        g_mesh.med_kiosk = mb_finish(&b, 20.0f);
    }

    /* 8. Medieval Timber Horse Stables (PROP_BARN, variant==3) & Tack Shed (PROP_SHED, variant==3) */
    {
        mb_t b; mb_init(&b, 260, 360);
        mb_box_t(&b, -3.75f, 0.0f, -2.95f, 3.75f, 1.05f, 2.95f, 114, 110, 116, TEX_STONE_WALL, 96, 24, true);
        mb_box_t(&b, -3.65f, 1.05f, -2.85f, 3.65f, 3.75f, 2.85f, 132, 92, 54, TEX_TIMBER_WALL, 128, 64, true);
        mb_roof_t(&b, -4.15f, 3.70f, -3.35f, 4.15f, 6.25f, 3.35f, 194, 156, 84, TEX_MED_THATCH);
        /* Wide Double Stable Doors + Upper Hayloft Window w/ Golden Hay + Front Water Trough (+Z) */
        mb_box(&b, -1.65f, 0.0f, 2.82f, -0.06f, 2.75f, 3.02f, 78, 52, 32);
        mb_box(&b,  0.06f, 0.0f, 2.82f,  1.65f, 2.75f, 3.02f, 78, 52, 32);
        mb_box(&b, -0.85f, 3.95f, 2.82f,  0.85f, 5.05f, 3.00f, 218, 178, 72); /* Golden hayloft */
        mb_box(&b,  1.85f, 0.0f,  2.98f,  3.45f, 0.72f, 3.72f, 108, 74, 44);  /* Oak water trough */
        mb_box(&b,  1.95f, 0.58f, 3.08f,  3.35f, 0.75f, 3.62f,  68, 168, 212);/* Fresh water inside trough */
        g_mesh.med_barn = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 160, 220);
        mb_box_t(&b, -1.95f, 0.0f, -1.75f, 1.95f, 2.65f, 1.75f, 128, 88, 52, TEX_TIMBER_WALL, 64, 48, true);
        mb_roof_t(&b, -2.35f, 2.60f, -2.15f, 2.35f, 4.15f, 2.15f, 194, 156, 84, TEX_MED_THATCH);
        mb_box(&b, -0.68f, 0.0f, 1.72f, 0.68f, 1.95f, 1.88f, 74, 48, 30);
        g_mesh.med_shed = mb_finish(&b, 20.0f);
    }

    /* 9. Medieval Wrought-Iron Street Lantern Post (PROP_LANTERN, variant==3) */
    {
        mb_t b; mb_init(&b, 130, 180);
        mb_box(&b, -0.32f, 0.0f, -0.32f, 0.32f, 0.42f, 0.32f, 96, 94, 100);
        mb_box(&b, -0.11f, 0.42f, -0.11f, 0.11f, 3.25f, 0.11f, 48, 48, 54);
        mb_box(&b, -0.08f, 3.08f, -0.08f, 0.68f, 3.22f, 0.08f, 48, 48, 54);
        mb_box(&b,  0.34f, 2.52f, -0.22f, 0.78f, 3.04f, 0.22f, 255, 198, 76); /* Warm candle-glass */
        mb_box(&b,  0.28f, 3.02f, -0.28f, 0.84f, 3.22f, 0.28f, 44, 44, 50);
        g_mesh.med_lantern = mb_finish(&b, 22.0f);
    }

    /* 10. 3D Medieval Horses (variant 0=Chestnut Bay Warhorse, 1=White Destrier, 2=Black Charger!) */
    {
        static const uint8_t coat[3][3] = { {146, 84, 46}, {228, 226, 222}, {44, 42, 48} };
        static const uint8_t mane[3][3] = { { 48, 32, 24}, {178, 176, 174}, {24, 22, 28} };
        for (int h = 0; h < 3; h++) {
            mb_t b; mb_init(&b, 190, 270);
            int cr = coat[h][0], cg = coat[h][1], cb = coat[h][2];
            int mr = mane[h][0], mg = mane[h][1], mbc = mane[h][2];
            /* 4 Muscular Legs + Dark Hooves */
            float lx[4] = { -0.78f, -0.78f,  0.64f,  0.64f };
            float lz[4] = { -0.26f,  0.26f, -0.26f,  0.26f };
            for (int k = 0; k < 4; k++) {
                mb_box(&b, lx[k] - 0.11f, 0.00f, lz[k] - 0.11f, lx[k] + 0.11f, 0.16f, lz[k] + 0.11f, 36, 32, 30); /* Hoof */
                mb_box(&b, lx[k] - 0.10f, 0.16f, lz[k] - 0.10f, lx[k] + 0.10f, 0.96f, lz[k] + 0.10f, cr, cg, cb); /* Leg */
            }
            /* Barrel Torso + Leather Saddle & Crimson Saddleblanket */
            mb_box(&b, -0.96f, 0.92f, -0.40f,  0.86f, 1.56f,  0.40f, cr, cg, cb);
            mb_box(&b, -0.38f, 1.48f, -0.44f,  0.34f, 1.62f,  0.44f, 172, 34, 44); /* Heraldic saddlecloth */
            mb_box(&b, -0.28f, 1.56f, -0.36f,  0.24f, 1.72f,  0.36f,  98, 62, 36); /* Leather saddle */
            /* Arched Neck, Sculpted Head, Ears, Flowing Mane & Tail (+X forward!) */
            mb_box(&b,  0.58f, 1.44f, -0.22f,  1.06f, 2.08f,  0.22f, cr, cg, cb);  /* Neck */
            mb_box(&b,  0.86f, 1.78f, -0.19f,  1.48f, 2.14f,  0.19f, cr, cg, cb);  /* Head & muzzle */
            mb_box(&b,  0.84f, 2.12f, -0.16f,  0.96f, 2.30f, -0.06f, cr, cg, cb);  /* Left ear */
            mb_box(&b,  0.84f, 2.12f,  0.06f,  0.96f, 2.30f,  0.16f, cr, cg, cb);  /* Right ear */
            mb_box(&b,  0.50f, 1.56f, -0.08f,  0.86f, 2.16f,  0.08f, mr, mg, mbc); /* Flowing mane */
            mb_box(&b, -1.16f, 0.66f, -0.11f, -0.92f, 1.48f,  0.11f, mr, mg, mbc); /* Flowing tail */
            mb_box(&b,  1.16f, 1.96f, -0.21f,  1.24f, 2.04f,  0.21f,  24, 22, 26); /* Eyes */
            g_mesh.horse[h] = mb_finish(&b, 26.0f);
        }
    }

    /* 11. Tall Medieval Heraldic Banner & Crossed Weapon Stand + Carved Stone Village Well */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box(&b, -0.45f, 0.0f, -0.45f, 0.45f, 0.35f, 0.45f, 108, 104, 110);
        mb_box(&b, -0.09f, 0.35f, -0.09f, 0.09f, 4.95f, 0.09f, 88, 60, 36);
        mb_box(&b, -0.68f, 4.45f, -0.08f, 0.68f, 4.62f, 0.08f, 234, 186, 62);
        mb_box(&b, -0.58f, 1.85f, -0.05f, 0.58f, 4.48f, 0.05f, 182, 32, 42);  /* Tall crimson pennant */
        mb_box(&b, -0.12f, 2.55f, -0.08f, 0.12f, 3.95f, 0.08f, 244, 198, 64); /* Gold sword crest */
        mb_box(&b, -0.34f, 3.35f, -0.08f, 0.34f, 3.55f, 0.08f, 244, 198, 64);
        g_mesh.med_banner = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 180, 260);
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 1.35f, 1.30f, 1.05f, 8, 122, 120, 128, TEX_STONE_WALL, 64, 32, false, false);
        mb_prism_t(&b, 0.0f, 0.68f, 0.0f, 1.02f, 1.02f, 0.76f, 8,  54, 148, 204, 0, 16, 16, false, false); /* Cool well water */
        mb_box(&b, -1.12f, 1.02f, -0.14f, -0.92f, 2.85f, 0.14f, 88, 60, 36);
        mb_box(&b,  0.92f, 1.02f, -0.14f,  1.12f, 2.85f, 0.14f, 88, 60, 36);
        mb_roof_t(&b, -1.55f, 2.80f, -1.25f, 1.55f, 3.85f, 1.25f, 194, 156, 84, TEX_MED_THATCH);
        mb_box(&b, -0.22f, 1.55f, -0.22f,  0.22f, 2.02f, 0.22f, 124, 86, 48); /* Hanging oak bucket */
        g_mesh.med_well = mb_finish(&b, 20.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * FANTASY WOODLAND ELVES (Pure-Quad Models 18..19) & FAIRY ARCHERS (Models 20..21)
     * ══════════════════════════════════════════════════════════════════════════ */
    g_mesh.elf_girl = sp_build_elf_f_mesh(1.0f, 0);
    g_mesh.elf_boy  = sp_build_elf_m_mesh(1.0f, 0);
    for (int wi = 2; wi < 4; wi++) {
        /* 2=Fairy Girl (wings+short skirt), 3=Fairy Boy (wings+shorts) */
        bool is_girl  = (wi == 2);
        bool is_fairy = true;
        mb_t b; mb_init(&b, 260, 360);
        uint32_t tunic = is_fairy ? (is_girl ? 0xC868E4u : 0x44B878u) : (is_girl ? 0x2E8E52u : 0x3A7A44u);
        int tr = (tunic >> 16) & 255, tg = (tunic >> 8) & 255, tb = tunic & 255;
        /* Boots + Bare Legs + Short Skirt (Girls) or Tailored Woodland Shorts (Boys)! */
        mb_box(&b, -0.10f, 0.00f, -0.18f, 0.12f, 0.34f, -0.04f,  98,  66,  42); /* Left boot */
        mb_box(&b, -0.10f, 0.00f,  0.04f, 0.12f, 0.34f,  0.18f,  98,  66,  42); /* Right boot */
        mb_box(&b, -0.09f, 0.34f, -0.17f, 0.10f, 0.62f, -0.05f, 244, 206, 178); /* Bare lower leg L */
        mb_box(&b, -0.09f, 0.34f,  0.05f, 0.10f, 0.62f,  0.17f, 244, 206, 178); /* Bare lower leg R */
        if (is_girl) {
            /* Short flared woodland/petal skirt! */
            mb_box(&b, -0.22f, 0.54f, -0.26f, 0.22f, 0.86f, 0.26f, tr, tg, tb);
            mb_box(&b, -0.24f, 0.52f, -0.28f, 0.24f, 0.60f, 0.28f, 236, 198, 76); /* Gold skirt hem */
        } else {
            /* Tailored woodland shorts! */
            mb_box(&b, -0.15f, 0.56f, -0.21f, 0.16f, 0.86f, -0.02f, 68, 92, 54);
            mb_box(&b, -0.15f, 0.56f,  0.02f, 0.16f, 0.86f,  0.21f, 68, 92, 54);
        }
        /* Woodland Archer Tunic, Gold Belt, Arms & Back Quiver of Arrows */
        mb_taper_torso(&b, 0.84f, 1.44f, 0.18f, 0.23f, 0.22f, 0.27f, tunic);
        mb_box(&b, -0.21f, 0.82f, -0.25f, 0.22f, 0.92f,  0.25f, 232, 188, 62);
        mb_box(&b, -0.08f, 0.94f, -0.40f, 0.16f, 1.38f, -0.24f, 244, 206, 178); /* Left arm */
        mb_box(&b, -0.08f, 0.94f,  0.24f, 0.16f, 1.38f,  0.40f, 244, 206, 178); /* Right arm */
        mb_box(&b, -0.28f, 0.96f, -0.10f, -0.16f, 1.46f, 0.10f, 128, 84, 46);   /* Arrow quiver on back */
        /* Curved Woodland Archer Recurve Bow held in front (+X/+Z)! */
        mb_box(&b,  0.26f, 0.72f,  0.26f, 0.42f, 1.68f,  0.34f, 148, 96, 48);   /* Bow arc */
        mb_box(&b,  0.18f, 0.76f,  0.28f, 0.22f, 1.64f,  0.32f, 244, 240, 224); /* Bowstring */
        /* Shimmering Iridescent Fairy Wings (for Fairies!) */
        if (is_fairy) {
            int wr = is_girl ? 156 : 128, wg = is_girl ? 228 : 246, wb = is_girl ? 255 : 196;
            mb_box(&b, -0.34f, 1.12f, -0.78f, -0.26f, 1.72f, -0.12f, wr, wg, wb); /* Upper wing L */
            mb_box(&b, -0.34f, 1.12f,  0.12f, -0.26f, 1.72f,  0.78f, wr, wg, wb); /* Upper wing R */
            mb_box(&b, -0.32f, 0.78f, -0.56f, -0.24f, 1.14f, -0.10f, wr, wg, wb); /* Lower wing L */
            mb_box(&b, -0.32f, 0.78f,  0.10f, -0.24f, 1.14f,  0.56f, wr, wg, wb); /* Lower wing R */
        }
        /* Expressive Face, Pointed Elf/Fairy Ears & Flowing Hair */
        mb_box(&b, -0.17f, 1.46f, -0.18f, 0.19f, 1.86f,  0.18f, 246, 210, 184);
        mb_box(&b, -0.06f, 1.62f, -0.30f, 0.08f, 1.74f, -0.17f, 246, 210, 184); /* Pointed ear L */
        mb_box(&b, -0.06f, 1.62f,  0.17f, 0.08f, 1.74f,  0.30f, 246, 210, 184); /* Pointed ear R */
        int hr = is_girl ? 236 : 112, hg = is_girl ? 196 : 78, hb = is_girl ? 96 : 48;
        mb_box(&b, -0.20f, 1.74f, -0.20f, 0.18f, 1.94f,  0.20f, hr, hg, hb);
        if (is_girl) mb_box(&b, -0.24f, 1.24f, -0.20f, -0.14f, 1.84f, 0.20f, hr, hg, hb); /* Long back hair */
        mb_box(&b,  0.17f, 1.65f, -0.11f, 0.21f, 1.71f, -0.04f,  34,  92,  54); /* Emerald eyes */
        mb_box(&b,  0.17f, 1.65f,  0.04f, 0.21f, 1.71f,  0.11f,  34,  92,  54);
        e3d_mesh *wm = mb_finish(&b, 28.0f);
        if (wi == 2) g_mesh.fairy_girl = wm;
        else g_mesh.fairy_boy = wm;
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * EGYPTIAN DESERT LAMIA WOMEN & MEN (Models 22 & 23: Pure-Quad Coiled Serpent Tails!)
     * ══════════════════════════════════════════════════════════════════════════ */
    g_mesh.lamia_woman = sp_build_lamia_f_mesh(1.0f, 0);
    g_mesh.lamia_man   = sp_build_lamia_m_mesh(1.0f, 0);

    /* ══════════════════════════════════════════════════════════════════════════
     * PLUCKY GNOMISH ROCKET ENGINEER (Model 24: Short, Brass Goggles, Pointy Cap!)
     * ══════════════════════════════════════════════════════════════════════════ */
    {
        mb_t b; mb_init(&b, 200, 280);
        mb_box(&b, -0.14f, 0.00f, -0.20f, 0.16f, 0.42f, -0.04f,  68,  48,  34); /* Chunky short boots */
        mb_box(&b, -0.14f, 0.00f,  0.04f, 0.16f, 0.42f,  0.20f,  68,  48,  34);
        mb_box(&b, -0.22f, 0.40f, -0.26f, 0.24f, 0.96f,  0.26f, 118,  74,  44); /* Sooty tinker apron */
        mb_box(&b, -0.23f, 0.56f, -0.27f, 0.25f, 0.68f,  0.27f, 218, 168,  62); /* Brass toolbelt */
        mb_box(&b, -0.10f, 0.54f, -0.40f, 0.14f, 0.90f, -0.24f, 152,  52,  46);
        mb_box(&b, -0.10f, 0.54f,  0.24f, 0.14f, 0.90f,  0.40f, 152,  52,  46);
        mb_box(&b,  0.12f, 0.56f,  0.26f, 0.44f, 0.68f,  0.38f, 194, 154,  62); /* Brass wrench in hand! */
        /* Big Expressive Gnome Head, Bushy White Beard, Giant Brass Welding Goggles & Pointy Red Tinker Cap! */
        mb_box(&b, -0.20f, 0.96f, -0.20f, 0.22f, 1.36f,  0.20f, 242, 196, 162);
        mb_box(&b,  0.14f, 0.80f, -0.18f, 0.28f, 1.10f,  0.18f, 238, 236, 230); /* Bushy white gnome beard */
        mb_box(&b,  0.18f, 1.14f, -0.16f, 0.28f, 1.28f, -0.03f, 224, 174,  58); /* Brass goggle L */
        mb_box(&b,  0.18f, 1.14f,  0.03f, 0.28f, 1.28f,  0.16f, 224, 174,  58); /* Brass goggle R */
        mb_box(&b,  0.24f, 1.16f, -0.13f, 0.30f, 1.26f, -0.06f, 128, 238, 255); /* Glowing goggle lens L */
        mb_box(&b,  0.24f, 1.16f,  0.06f, 0.30f, 1.26f,  0.13f, 128, 238, 255); /* Glowing goggle lens R */
        mb_cone_t(&b, 0.0f, 1.32f, 0.0f, 0.30f, 1.98f, 8, 206, 48, 42, 0);      /* Tall pointy red tinker cap! */
        g_mesh.gnome = mb_finish(&b, 28.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * MASSIVE CASTLE-KEEP-SIZED 4-STORY LIVING GREAT-TREE APARTMENT BUILDING!
     * (Flared Roots, 16m Carved Bark Trunk, 4 Stories of Glowing Windows, Balconies & Giant Canopy!)
     * ══════════════════════════════════════════════════════════════════════════ */
    {
        mb_t b; mb_init(&b, 1100, 1550);
        /* Sprawling Flared Tree Root Buttresses (11m footprint!) */
        mb_box_t(&b, -5.8f, -0.4f, -1.6f,  5.8f, 2.2f,  1.6f, 112, 78, 48, TEX_TREE_TRUNK, 96, 32, true);
        mb_box_t(&b, -1.6f, -0.4f, -5.8f,  1.6f, 2.2f,  5.8f, 112, 78, 48, TEX_TREE_TRUNK, 96, 32, true);
        mb_box_t(&b, -4.6f, -0.4f, -4.6f,  4.6f, 1.4f,  4.6f, 102, 72, 44, TEX_TREE_TRUNK, 96, 24, true);
        /* Towering 4-Story Octagonal Great-Tree Trunk (4.5m radius -> 3.8m radius, 16.5m tall!) */
        mb_prism_t(&b, 0.0f, 0.0f, 0.0f, 4.65f, 3.85f, 16.5f, 8, 116, 82, 52, TEX_TREE_TRUNK, 128, 128, true, true);
        /* Carved Arched Woodland Entry Door (+Z) w/ Glowing Lanterns */
        mb_box(&b, -1.35f, 0.0f,  4.25f,  1.35f, 3.10f, 4.75f,  86,  54,  32);
        mb_box(&b, -1.65f, 2.85f, 4.35f,  1.65f, 3.45f, 4.95f, 168, 124,  62); /* Carved vine lintel */
        mb_box(&b, -2.05f, 2.05f, 4.45f, -1.60f, 2.65f, 4.88f, 255, 224, 118); /* Entry lantern L */
        mb_box(&b,  1.60f, 2.05f, 4.45f,  2.05f, 2.65f, 4.88f, 255, 224, 118); /* Entry lantern R */
        /* 4 Stacked Apartment Stories of Warm Arched Windows + Timber Balconies w/ Corner Railing Posts! */
        for (int fl = 0; fl < 4; fl++) {
            float fy = 3.8f + (float)fl * 3.1f;
            float r_w = 4.45f - (float)fl * 0.16f;
            float br = r_w + 0.55f;
            /* Wooden Balcony Ledge wrapping the trunk at each floor */
            mb_box_t(&b, -br, fy - 0.25f, -br, br, fy + 0.12f, br, 164, 124, 82, TEX_WOOD_FLOOR, 96, 32, false);
            /* Corner balcony railing posts on floors 0..2 for crisp treetop silhouette! */
            if (fl < 3) {
                float pr = br - 0.16f;
                mb_box(&b, -pr - 0.12f, fy + 0.10f,  pr - 0.12f, -pr + 0.12f, fy + 1.05f,  pr + 0.12f, 118, 82, 46);
                mb_box(&b,  pr - 0.12f, fy + 0.10f,  pr - 0.12f,  pr + 0.12f, fy + 1.05f,  pr + 0.12f, 118, 82, 46);
                mb_box(&b, -pr - 0.12f, fy + 0.10f, -pr - 0.12f, -pr + 0.12f, fy + 1.05f, -pr + 0.12f, 118, 82, 46);
                mb_box(&b,  pr - 0.12f, fy + 0.10f, -pr - 0.12f,  pr + 0.12f, fy + 1.05f, -pr + 0.12f, 118, 82, 46);
                mb_box(&b, -pr, fy + 0.88f,  pr - 0.08f,  pr, fy + 1.02f,  pr + 0.08f, 146, 106, 62);
                mb_box(&b, -pr, fy + 0.88f, -pr - 0.08f,  pr, fy + 1.02f, -pr + 0.08f, 146, 106, 62);
            }
            /* Warm Arched Mullioned Apartment Windows on all 4 Cardinal Faces (+Z, -Z, +X, -X) */
            mb_box_t(&b, -1.65f, fy + 0.35f,  r_w - 0.15f, -0.55f, fy + 1.85f,  r_w + 0.25f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
            mb_box_t(&b,  0.55f, fy + 0.35f,  r_w - 0.15f,  1.65f, fy + 1.85f,  r_w + 0.25f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
            mb_box_t(&b, -1.25f, fy + 0.35f, -r_w - 0.25f,  1.25f, fy + 1.85f, -r_w + 0.15f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
            mb_box_t(&b,  r_w - 0.15f, fy + 0.35f, -1.25f,  r_w + 0.25f, fy + 1.85f,  1.25f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
            mb_box_t(&b, -r_w - 0.25f, fy + 0.35f, -1.25f, -r_w + 0.15f, fy + 1.85f,  1.25f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        }
        /* Space Colonization Organic Canopy Crown (Runions, Lane & Prusinkiewicz 2007)
         * Grows gnarled spreading limbs around balcony exclusion zone into a lush sculpted emerald crown! */
        mb_space_colonization_crown(&b, 15.8f, 11.4f, 9.2f, 15.6f, 5.8f, 0xE1F78EE1u);
        g_mesh.tree_apt = mb_finish(&b, 22.0f);
    }
    /* Elevated Timber & Rope Suspension Bridge (1-unit X span, scaled between nearby Giant Tree Apartments!) */
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box_t(&b, -0.50f, -0.14f, -0.78f, 0.50f, 0.08f, 0.78f, 168, 126, 82, TEX_WOOD_FLOOR, 128, 32, false);
        mb_box(&b, -0.50f, 0.90f, -0.82f, 0.50f, 1.02f, -0.72f, 186, 152, 98); /* Top rope rail L */
        mb_box(&b, -0.50f, 0.90f,  0.72f, 0.50f, 1.02f,  0.82f, 186, 152, 98); /* Top rope rail R */
        mb_box(&b, -0.50f, 0.44f, -0.80f, 0.50f, 0.52f, -0.74f, 162, 128, 80); /* Mid rope cable L */
        mb_box(&b, -0.50f, 0.44f,  0.74f, 0.50f, 0.52f,  0.80f, 162, 128, 80); /* Mid rope cable R */
        g_mesh.tree_bridge = mb_finish(&b, 20.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * EGYPTIAN / MIDDLE EASTERN DESERT THEME COLLECTION (variant == 4!)
     * ══════════════════════════════════════════════════════════════════════════ */
    /* 1. Domed Egyptian Caravanserai Inn (PROP_INN_EXT, variant==4) */
    {
        mb_t b; mb_init(&b, 280, 380);
        mb_box_t(&b, -4.35f, 0.0f, -3.45f, 4.35f, 4.45f, 3.45f, 232, 198, 138, TEX_DESERT_SANDSTONE, 128, 64, true);
        mb_box(&b, -4.55f, 4.35f, -3.65f, 4.55f, 4.95f, 3.65f,  46, 178, 186); /* Turquoise parapet rim */
        /* Central Golden-Banded Alabaster Dome + Twin Flanking Sandstone Minarets */
        mb_prism_t(&b, 0.0f, 4.85f, 0.0f, 2.85f, 2.35f, 6.85f, 8, 242, 226, 188, TEX_DESERT_DOME, 96, 48, false, false);
        mb_cone_t(&b,  0.0f, 6.85f, 0.0f, 2.35f, 8.65f, 8, 236, 194, 74, TEX_DESERT_DOME);
        mb_box(&b, -0.14f, 8.60f, -0.14f, 0.14f, 9.65f, 0.14f, 248, 212, 72);  /* Gold crescent spire */
        for (int s = -1; s <= 1; s += 2) {
            float sx = (float)s * 3.65f;
            mb_box_t(&b, sx - 0.72f, 4.45f, 2.15f, sx + 0.72f, 7.45f, 3.45f, 228, 194, 134, TEX_DESERT_SANDSTONE, 32, 64, true);
            mb_cone_t(&b, sx, 7.45f, 2.80f, 0.85f, 8.85f, 6, 46, 178, 186, 0);
        }
        mb_box(&b, -1.35f, 0.0f, 3.42f, 1.35f, 2.85f, 3.62f,  68,  46,  28);
        mb_box_t(&b, -3.25f, 1.65f, 3.42f, -2.05f, 2.85f, 3.58f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  2.05f, 1.65f, 3.42f,  3.25f, 2.85f, 3.58f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.des_inn_ext = mb_finish(&b, 20.0f);
    }

    /* 2. Sun-Bazaar Spice & Silk Market (GEN_SHOP) & Oasis Cardamom Café (COFFEE_SHOP) */
    {
        mb_t b; mb_init(&b, 240, 340);
        mb_box_t(&b, -3.65f, 0.0f, -2.85f, 3.65f, 3.55f, 2.85f, 232, 198, 138, TEX_DESERT_SANDSTONE, 128, 64, true);
        mb_box(&b, -3.85f, 3.45f, -3.05f, 3.85f, 3.95f, 3.05f,  46, 178, 186);
        mb_box_t(&b, -3.45f, 2.45f, 2.82f, 3.45f, 2.95f, 4.15f, 228, 182, 72, TEX_DESERT_DOME, 96, 32, false); /* Bazaar awning */
        mb_box(&b, -1.15f, 0.0f, 2.82f, 1.15f, 2.38f, 3.00f,  72,  48,  30);
        mb_box(&b, -2.95f, 0.0f, 2.95f, -1.75f, 0.92f, 3.72f, 196,  64,  48); /* Spice sacks */
        mb_box(&b,  1.75f, 0.0f, 2.95f,  2.95f, 0.92f, 3.72f, 228, 172,  52);
        g_mesh.des_gen_shop = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.35f, 0.0f, -2.65f, 3.35f, 3.35f, 2.65f, 232, 198, 138, TEX_DESERT_SANDSTONE, 96, 64, true);
        mb_prism_t(&b, 0.0f, 3.35f, 0.0f, 2.05f, 1.55f, 4.85f, 8, 242, 226, 188, TEX_DESERT_DOME, 64, 32, false, false);
        mb_cone_t(&b,  0.0f, 4.85f, 0.0f, 1.55f, 5.95f, 8,  46, 178, 186, 0);
        mb_box(&b, -1.05f, 0.0f, 2.62f, 1.05f, 2.35f, 2.80f,  72,  48,  30);
        mb_box_t(&b, -2.55f, 1.25f, 2.62f, -1.45f, 2.25f, 2.76f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.45f, 1.25f, 2.62f,  2.55f, 2.25f, 2.76f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.des_coffee_shop = mb_finish(&b, 20.0f);
    }

    /* 3. Three Sandstone Courtyard Desert Houses (Cottage / Chalet / Coastal, variant==4) & Brass Crescent Lamp */
    {
        mb_t b; mb_init(&b, 190, 260);
        mb_box_t(&b, -3.05f, 0.0f, -2.45f, 3.05f, 3.25f, 2.45f, 232, 198, 138, TEX_DESERT_SANDSTONE, 96, 64, true);
        mb_box(&b, -3.22f, 3.18f, -2.62f, 3.22f, 3.65f, 2.62f, 214, 176, 112); /* Stepped roof parapet */
        mb_box(&b, -0.82f, 0.0f, 2.42f, 0.82f, 2.22f, 2.58f,  72,  48,  30);
        mb_box(&b, -2.35f, 1.35f, 2.42f, -1.35f, 2.25f, 2.55f,  46, 178, 186); /* Turquoise arch shutter */
        mb_box(&b,  1.35f, 1.35f, 2.42f,  2.35f, 2.25f, 2.55f,  46, 178, 186);
        g_mesh.des_cottage = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 210, 290);
        mb_box_t(&b, -3.05f, 0.0f, -2.45f, 3.05f, 3.35f, 2.45f, 228, 192, 132, TEX_DESERT_SANDSTONE, 96, 64, true);
        mb_box_t(&b, -1.95f, 3.35f, -1.85f, 1.95f, 5.15f, 1.85f, 236, 202, 142, TEX_DESERT_SANDSTONE, 64, 32, true); /* Rooftop windcatcher */
        mb_box(&b, -2.15f, 5.05f, -2.05f, 2.15f, 5.45f, 2.05f,  46, 178, 186);
        mb_box(&b, -0.82f, 0.0f, 2.42f, 0.82f, 2.22f, 2.58f,  72,  48,  30);
        mb_box_t(&b, -2.25f, 1.35f, 2.42f, -1.25f, 2.25f, 2.55f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.25f, 1.35f, 2.42f,  2.25f, 2.25f, 2.55f, 255, 255, 255, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.des_house_chalet = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.15f, 0.0f, -2.55f, 3.15f, 3.35f, 2.55f, 232, 198, 138, TEX_DESERT_SANDSTONE, 96, 64, true);
        mb_prism_t(&b, 0.0f, 3.35f, 0.0f, 1.85f, 1.35f, 4.65f, 8, 242, 226, 188, TEX_DESERT_DOME, 64, 32, false, false);
        mb_cone_t(&b,  0.0f, 4.65f, 0.0f, 1.35f, 5.65f, 8, 236, 194, 74, TEX_DESERT_DOME);
        mb_box(&b, -0.85f, 0.0f, 2.52f, 0.85f, 2.25f, 2.68f,  72,  48,  30);
        g_mesh.des_house_coastal = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box(&b, -0.35f, 0.0f, -0.35f, 0.35f, 0.45f, 0.35f, 222, 186, 126);
        mb_box(&b, -0.10f, 0.45f, -0.10f, 0.10f, 3.25f, 0.10f, 218, 168, 62);
        mb_box(&b,  0.22f, 2.55f, -0.22f, 0.68f, 3.05f, 0.22f, 255, 216, 104);
        mb_box(&b, -0.06f, 3.05f, -0.08f, 0.65f, 3.22f, 0.08f,  46, 178, 186);
        g_mesh.des_lantern = mb_finish(&b, 22.0f);
    }

    /* 4. Carved Egyptian Sandstone Obelisk (w/ Vertical Hieroglyphs!) & Stepped Mini-Pyramid Shrine */
    {
        mb_t b; mb_init(&b, 120, 170);
        mb_box_t(&b, -1.35f, 0.0f, -1.35f, 1.35f, 1.15f, 1.35f, 232, 206, 156, TEX_DESERT_SANDSTONE, 48, 24, true);
        mb_prism_t(&b, 0.0f, 1.15f, 0.0f, 0.92f, 0.56f, 9.45f, 4, 244, 232, 204, TEX_OBELISK_GLYPH, 63, 192, true, true);
        mb_cone_t(&b,  0.0f, 9.45f, 0.0f, 0.58f, 10.95f, 4, 248, 208, 68, 0); /* Gleaming gold pyramidion! */
        g_mesh.obelisk = mb_finish(&b, 18.0f);
    }
    {
        mb_t b; mb_init(&b, 180, 250);
        mb_box_t(&b, -5.2f, 0.0f, -5.2f, 5.2f, 1.8f, 5.2f, 226, 190, 130, TEX_DESERT_SANDSTONE, 128, 32, true);
        mb_box_t(&b, -3.9f, 1.8f, -3.9f, 3.9f, 3.6f, 3.9f, 230, 194, 134, TEX_DESERT_SANDSTONE, 96, 32, true);
        mb_box_t(&b, -2.6f, 3.6f, -2.6f, 2.6f, 5.4f, 2.6f, 234, 198, 138, TEX_DESERT_SANDSTONE, 64, 32, true);
        mb_cone_t(&b, 0.0f, 5.4f, 0.0f, 2.2f, 7.6f, 4, 248, 208, 68, 0);      /* Golden capstone! */
        mb_box(&b, -1.1f, 0.0f, 5.15f, 1.1f, 2.0f, 5.45f, 46, 178, 186);      /* Turquoise shrine portal */
        g_mesh.pyramid = mb_finish(&b, 18.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * GNOMISH GUNPOWDER LAUNCHPAD, SKETCHY ROCKET, AIRLOCK, DISCWORLD & MOON!
     * ══════════════════════════════════════════════════════════════════════════ */
    /* 1. Gnomish Gunpowder Launchpad (Scorched Blast Pad, Open-Truss Gantry Tower & Powder Kegs!) */
    {
        mb_t b; mb_init(&b, 320, 440);
        /* Scorched Blast Apron + Yellow/Black Caution Rim */
        mb_box_t(&b, -4.4f, -0.30f, -4.4f, 4.4f, 0.36f, 4.4f,  74,  72,  78, TEX_STONE_WALL, 96, 96, false);
        mb_box(&b, -4.6f, 0.04f, -4.6f, 4.6f, 0.24f, -4.1f, 236, 188,  42);
        mb_box(&b, -4.6f, 0.04f,  4.1f, 4.6f, 0.24f,  4.6f, 236, 188,  42);
        mb_box(&b, -2.1f, 0.34f, -2.1f, 2.1f, 0.44f,  2.1f,  36,  34,  38); /* Charred scorch circle! */
        /* Open-Truss Steampunk Iron & Brass Gantry Service Tower on West Side (-X) — true silhouette depth! */
        mb_box(&b, -4.25f, 0.36f, -1.18f, -3.92f, 10.25f, -0.85f, 76, 74, 82);
        mb_box(&b, -4.25f, 0.36f,  0.85f, -3.92f, 10.25f,  1.18f, 76, 74, 82);
        mb_box(&b, -2.92f, 0.36f, -1.18f, -2.58f, 10.25f, -0.85f, 76, 74, 82);
        mb_box(&b, -2.92f, 0.36f,  0.85f, -2.58f, 10.25f,  1.18f, 76, 74, 82);
        for (int lv = 0; lv < 3; lv++) {
            float ly = 3.1f + (float)lv * 3.2f;
            mb_box_t(&b, -4.38f, ly, -1.30f, -2.45f, ly + 0.38f, 1.30f, 212, 168, 72, TEX_SP_BRASS, 32, 16, false);
        }
        mb_box(&b, -2.75f, 6.42f, -0.58f, -0.85f, 6.84f, 0.58f, 212, 162, 62); /* Boarding catwalk arm! */
        mb_prism_t(&b, -3.40f, 10.25f, 0.0f, 0.42f, 0.24f, 11.25f, 6, 255, 88, 42, 0, 16, 16, false, false);
        /* Stacked Black Gunpowder Kegs beside the pad! */
        mb_prism_t(&b, 3.1f, 0.36f, 2.5f, 0.58f, 0.58f, 1.48f, 6, 48, 44, 46, 0, 16, 16, false, false);
        mb_prism_t(&b, 3.3f, 0.36f, 1.2f, 0.58f, 0.58f, 1.48f, 6, 48, 44, 46, 0, 16, 16, false, false);
        mb_box(&b, 2.65f, 0.78f, 2.15f, 3.55f, 1.05f, 2.85f, 224, 48, 38);  /* Red "BOOM" band! */
        g_mesh.launchpad = mb_finish(&b, 20.0f);
    }

    /* 2. Sketchy Patchwork Metal Gunpowder Rocket (Silhouette Collars, Swept Strut Fins & Recessed Viewport!) */
    {
        mb_t b; mb_init(&b, 300, 420);
        /* Flared Iron Gunpowder Thruster Bell + Heavy Blast Collar Ring */
        mb_prism_t(&b, 0.0f, 0.35f, 0.0f, 1.62f, 0.96f, 1.65f, 8, 56, 56, 66, 0, 32, 32, false, false);
        mb_prism_t(&b, 0.0f, 1.48f, 0.0f, 1.78f, 1.78f, 1.85f, 8, 212, 164, 62, 0, 16, 16, false, false);
        /* 3 Swept Angled Copper & Patina Landing Fins (angled organic struts instead of flat slabs!) */
        mb_tube_seg(&b, -1.25f, 3.35f,  0.0f, -2.55f, 0.38f,  0.0f, 0.34f, 0.22f, 4, 188, 104, 58, 0, true);
        mb_tube_seg(&b,  1.25f, 3.20f,  0.0f,  2.55f, 0.38f,  0.0f, 0.34f, 0.22f, 4, 188, 104, 58, 0, true);
        mb_tube_seg(&b,  0.0f,  3.28f, -1.25f, 0.0f,  0.38f, -2.55f, 0.34f, 0.22f, 4,  76, 152, 138, 0, true);
        /* Cohesive Riveted Steel & Copper Hull + Twin Silhouette Compression Collars + Porthole Ring */
        mb_prism_t(&b, 0.0f, 1.75f, 0.0f, 1.66f, 1.42f, 7.65f, 8, 232, 236, 242, TEX_ROCKET_HULL, 96, 96, false, false);
        mb_prism_t(&b, 0.0f, 4.05f, 0.0f, 1.78f, 1.74f, 4.72f, 8, 228, 204, 152, TEX_SP_BRASS, 64, 16, false, false);
        mb_prism_t(&b, 0.0f, 7.25f, 0.0f, 1.56f, 1.52f, 7.68f, 8, 224, 174, 68, 0, 16, 16, false, false);
        mb_prism_t(&b, 0.0f, 5.82f, 1.52f, 0.68f, 0.56f, 6.22f, 6, 214, 164, 62, 0, 16, 16, false, false);
        mb_box(&b, -0.40f, 5.42f, 1.52f, 0.40f, 6.28f, 1.88f, 128, 238, 255);  /* Glowing cyan porthole! */
        /* Pointy Red-and-Gold Nosecone + Brass Lightning Rod Spire */
        mb_cone_t(&b,  0.0f, 7.65f, 0.0f, 1.55f, 10.75f, 8, 206, 52, 42, 0);
        mb_prism_t(&b, 0.0f, 10.60f, 0.0f, 0.14f, 0.04f, 12.40f, 6, 236, 192, 68, 0, 16, 16, true, false);
        g_mesh.rocket_full = mb_finish(&b, 22.0f);
    }
    {
        /* Partially Reassembled Rocket (base bell + half hull + propped fin while Gnomes bolt it back!) */
        mb_t b; mb_init(&b, 160, 220);
        mb_prism_t(&b, 0.0f, 0.35f, 0.0f, 1.55f, 0.95f, 1.65f, 8, 56, 56, 64, 0, 32, 32, false, false);
        mb_prism_t(&b, 0.0f, 1.55f, 0.0f, 1.65f, 1.58f, 4.05f, 8, 232, 236, 242, TEX_ROCKET_HULL, 96, 48, false, false);
        mb_box(&b, -2.55f, 0.35f, -0.18f, -1.15f, 2.85f, 0.18f, 188, 104, 58);
        mb_box(&b,  1.85f, 0.35f,  1.45f,  3.25f, 1.15f, 1.95f, 206, 52, 42);  /* Loose nosecone sitting on pad! */
        g_mesh.rocket_parts = mb_finish(&b, 22.0f);
    }

    /* 3. Questionable Gnomish Space Station Airlock / Return Escape Pod Hatch! */
    {
        mb_t b; mb_init(&b, 180, 250);
        mb_box_t(&b, -1.85f, 0.0f, -0.65f, 1.85f, 3.45f, 0.65f, 134, 142, 156, TEX_GNOME_HULL, 64, 64, true);
        mb_box(&b, -1.25f, 0.25f, 0.62f, 1.25f, 2.75f, 0.85f, 206, 156, 58);   /* Brass bulkhead door */
        mb_prism_t(&b, 0.0f, 1.45f, 0.88f, 0.55f, 0.55f, 1.58f, 8, 224, 58, 44, 0, 16, 16, false, false); /* Red spin wheel! */
        mb_box(&b, -0.55f, 2.88f, 0.64f, 0.55f, 3.28f, 0.86f, 112, 252, 148);  /* Green "PROBABLY SEALED" lamp */
        g_mesh.airlock = mb_finish(&b, 20.0f);
    }

    /* 4. TERRY PRATCHETT-STYLE DISCWORLD (Great A'Tuin Star Turtle + 4 Elephants + Flat Disc World!) */
    {
        mb_t b; mb_init(&b, 420, 620);
        /* GREAT A'TUIN THE STAR TURTLE (Swimming majestically beneath the Disc!) */
        mb_prism_t(&b, 0.0f, -7.8f, 0.0f, 11.5f, 14.5f, -3.2f, 12,  52, 108,  78, 0, 64, 64, false, false); /* Lower shell */
        mb_prism_t(&b, 0.0f, -3.2f, 0.0f, 14.5f,  9.5f, -0.2f, 12,  66, 128,  88, 0, 64, 64, false, false); /* Upper carapace! */
        /* Wise Star-Turtle Head & Neck stretching forward (+Z) + 4 Giant Swimming Flippers! */
        mb_box(&b, -2.6f, -5.8f, 11.5f,  2.6f, -2.2f, 20.5f,  74, 134,  92); /* Turtle head & neck */
        mb_box(&b, -1.9f, -3.8f, 18.8f, -1.2f, -3.1f, 19.6f, 255, 232, 128); /* Wise golden eye L */
        mb_box(&b,  1.2f, -3.8f, 18.8f,  1.9f, -3.1f, 19.6f, 255, 232, 128); /* Wise golden eye R */
        mb_box(&b, -21.5f, -6.2f,  3.5f, -11.0f, -4.4f,  9.5f, 64, 122, 84); /* Front flipper L */
        mb_box(&b,  11.0f, -6.2f,  3.5f,  21.5f, -4.4f,  9.5f, 64, 122, 84); /* Front flipper R */
        mb_box(&b, -18.0f, -6.4f, -10.5f,-10.0f, -4.8f, -5.0f, 58, 112, 78); /* Rear flipper L */
        mb_box(&b,  10.0f, -6.4f, -10.5f, 18.0f, -4.8f, -5.0f, 58, 112, 78); /* Rear flipper R */

        /* THE 4 GREAT ELEPHANTS (Berilia, Tubul, Great T'Phon & Jerakeen standing on A'Tuin's shell!) */
        float ex[4] = { -6.5f,  6.5f, -6.5f,  6.5f };
        float ez[4] = {  6.5f,  6.5f, -6.5f, -6.5f };
        for (int e = 0; e < 4; e++) {
            float x = ex[e], z = ez[e];
            mb_box(&b, x - 2.2f, -1.6f, z - 2.2f, x + 2.2f, 4.6f, z + 2.2f, 138, 138, 148); /* Elephant body & legs */
            mb_box(&b, x - 1.3f,  0.4f, z + (z > 0 ? 1.8f : -3.4f), x + 1.3f, 3.6f, z + (z > 0 ? 3.4f : -1.8f), 146, 146, 156); /* Head */
            mb_box(&b, x - 0.5f, -1.2f, z + (z > 0 ? 3.2f : -4.2f), x + 0.5f, 2.2f, z + (z > 0 ? 4.2f : -3.2f), 152, 150, 160); /* Trunk */
            mb_box(&b, x - 1.2f,  1.2f, z + (z > 0 ? 3.1f : -4.4f), x - 0.7f, 1.9f, z + (z > 0 ? 4.4f : -3.1f), 246, 242, 224); /* Ivory tusk */
        }

        /* THE FLAT CIRCULAR DISCWORLD (Balanced atop the 4 Elephants!) */
        mb_prism_t(&b, 0.0f, 4.2f, 0.0f, 20.5f, 21.0f, 5.8f, 16,  92,  76,  62, 0, 64, 64, false, false); /* Rim rock crust */
        mb_prism_t(&b, 0.0f, 5.7f, 0.0f, 20.8f, 20.8f, 6.2f, 16,  38, 138, 214, 0, 64, 64, false, false); /* Circular Rim Ocean! */
        /* Green, Desert & Snowy Continents across the top of the Flat Disc! */
        mb_box(&b, -12.5f, 6.15f, -10.5f,  4.5f, 6.95f,  7.5f,  68, 158,  66); /* Emerald continent */
        mb_box(&b,   2.5f, 6.15f,  -4.5f, 14.5f, 6.85f, 11.5f, 224, 192, 116); /* Golden Klatch desert continent */
        mb_box(&b, -10.5f, 6.15f,   6.5f,  2.5f, 6.75f, 14.5f,  78, 164,  76); /* Rimward islands */
        /* Central Hub Mountain Spire (Cori Celesti!) gleaming snow-white at the dead center of the Disc! */
        mb_cone_t(&b,  0.0f, 6.8f, 0.0f, 4.6f, 12.8f, 8, 238, 244, 255, 0);
        /* Shimmering Blue Rimfall Waterfall spilling off the flat edge into the cosmic Aether! */
        mb_box(&b, -21.2f, -2.5f, -5.5f, -20.2f, 6.1f,  5.5f, 118, 224, 255);
        mb_box(&b,  20.2f, -2.5f, -5.5f,  21.2f, 6.1f,  5.5f, 118, 224, 255);
        mb_box(&b,  -5.5f, -2.5f, 20.2f,   5.5f, 6.1f, 21.2f, 118, 224, 255);
        mb_box(&b,  -5.5f, -2.5f,-21.2f,   5.5f, 6.1f,-20.2f, 118, 224, 255);
        g_mesh.discworld = mb_finish(&b, 24.0f);
    }

    /* 5. Glowing Cratered Orbiting Moon (Glides across the starry void past the Space Station viewport!) */
    g_mesh.space_moon = e3d_mesh_sphere(5.8f, 10, 6, 236, 232, 208);

    /* 6. Single Stretched Arched '^' Timber & Stone River Bridge (stretches via p->radius / 3.0m!)
     *    Gentle parabolic '^' arch: rises +1.05m at mid-span, dips down to -0.90m at both +-X ends
     *    so abutments tuck cleanly underground into riverbanks with ZERO gaps or floating edges! */
    {
        mb_t b; mb_init(&b, 320, 440);
        const int nseg = 6;
        for (int si = 0; si < nseg; si++) {
            float u0 = -1.0f + 2.0f * (float)si / (float)nseg;
            float u1 = -1.0f + 2.0f * (float)(si + 1) / (float)nseg;
            float x0 = u0 * 3.05f, x1 = u1 * 3.05f;
            float y0 = 1.05f - 1.95f * u0 * u0;
            float y1 = 1.05f - 1.95f * u1 * u1;
            /* Arched Oak Plank Deck Top + Side Fascia */
            int t0 = mb_v(&b, x0, y0, -2.15f), t1 = mb_v(&b, x1, y1, -2.15f);
            int t2 = mb_v(&b, x1, y1,  2.15f), t3 = mb_v(&b, x0, y0,  2.15f);
            int b0 = mb_v(&b, x0, y0 - 0.55f, -2.15f), b1 = mb_v(&b, x1, y1 - 0.55f, -2.15f);
            int b2 = mb_v(&b, x1, y1 - 0.55f,  2.15f), b3 = mb_v(&b, x0, y0 - 0.55f,  2.15f);
            mb_quad_t(&b, t0, t3, t2, t1, 148, 104, 62, TEX_WOOD_FLOOR, 48, 48);
            mb_quad_t(&b, b0, b1, t1, t0, 102,  68, 40, TEX_TIMBER_WALL, 32, 16);
            mb_quad_t(&b, b2, b3, t3, t2, 102,  68, 40, TEX_TIMBER_WALL, 32, 16);
            /* Arched Left & Right Oak Handrails following the exact '^' arch! */
            for (int r = -1; r <= 1; r += 2) {
                float sz = (float)r * 2.08f;
                int rl0 = mb_v(&b, x0, y0 + 0.85f, sz - 0.12f), rl1 = mb_v(&b, x1, y1 + 0.85f, sz - 0.12f);
                int rl2 = mb_v(&b, x1, y1 + 1.12f, sz - 0.12f), rl3 = mb_v(&b, x0, y0 + 1.12f, sz - 0.12f);
                int rr0 = mb_v(&b, x0, y0 + 0.85f, sz + 0.12f), rr1 = mb_v(&b, x1, y1 + 0.85f, sz + 0.12f);
                int rr2 = mb_v(&b, x1, y1 + 1.12f, sz + 0.12f), rr3 = mb_v(&b, x0, y0 + 1.12f, sz + 0.12f);
                mb_quad_t(&b, rl3, rr3, rr2, rl2, 134, 92, 52, 0, 0, 0);
                mb_quad_t(&b, rl0, rl1, rl2, rl3, 118, 78, 44, 0, 0, 0);
                mb_quad_t(&b, rr1, rr0, rr3, rr2, 118, 78, 44, 0, 0, 0);
            }
        }
        /* Twin Stone Bridge Piers plunging deep into river bed (-3.6m) + Railing Posts! */
        for (int s = -1; s <= 1; s += 2) {
            float px = (float)s * 1.45f;
            float u = px / 3.05f;
            float py = 1.05f - 1.95f * u * u;
            for (int r = -1; r <= 1; r += 2) {
                float sz = (float)r * 2.08f;
                mb_box_t(&b, px - 0.28f, -3.60f, sz - 0.28f, px + 0.28f, py - 0.25f, sz + 0.28f, 116, 114, 122, TEX_STONE_WALL, 32, 64, true);
                mb_box(&b,   px - 0.14f, py - 0.10f, sz - 0.14f, px + 0.14f, py + 1.24f, sz + 0.14f, 98, 66, 38);
            }
        }
        g_mesh.bridge = mb_finish(&b, 68.0f);
    }

    /* 7. Wild Birds Everywhere (0=Sky Hawk, 1=Woodland Bluejay/Songbird, 2=Desert Golden Falcon!) */
    {
        static const uint8_t bcol[3][3] = { {118, 92, 68}, {58, 134, 218}, {198, 152, 76} };
        static const uint8_t wcol[3][3] = { { 78, 60, 46}, {36,  86, 164}, {132,  92, 42} };
        for (int bi = 0; bi < 3; bi++) {
            mb_t b; mb_init(&b, 96, 140);
            int r = bcol[bi][0], g = bcol[bi][1], bl = bcol[bi][2];
            int wr = wcol[bi][0], wg = wcol[bi][1], wb = wcol[bi][2];
            /* Sleek aerodynamic bird body (+X forward) + tail fan + golden beak */
            mb_box(&b, -0.34f, -0.10f, -0.14f,  0.34f,  0.14f,  0.14f, r, g, bl);
            mb_box(&b,  0.28f, -0.02f, -0.11f,  0.52f,  0.18f,  0.11f, r, g, bl); /* Head */
            mb_box(&b,  0.50f,  0.02f, -0.05f,  0.68f,  0.10f,  0.05f, 242, 194, 58); /* Beak */
            mb_box(&b, -0.62f, -0.06f, -0.18f, -0.30f,  0.04f,  0.18f, wr, wg, wb); /* Tail fan */
            /* Wide Outstretched Sweeping Wings (-Z / +Z)! */
            mb_box(&b, -0.16f,  0.02f, -1.05f,  0.22f,  0.10f, -0.12f, wr, wg, wb);
            mb_box(&b, -0.16f,  0.02f,  0.12f,  0.22f,  0.10f,  1.05f, wr, wg, wb);
            mb_box(&b, -0.10f,  0.08f, -1.42f,  0.14f,  0.15f, -1.00f, r, g, bl); /* Wingtips */
            mb_box(&b, -0.10f,  0.08f,  1.00f,  0.14f,  0.15f,  1.42f, r, g, bl);
            g_mesh.animal_bird[bi] = mb_finish(&b, 26.0f);
        }
    }

    /* 8. Giant Gothic Vampire Bat (Southern Vampire Island — Wide Leathery Wings & Crimson Eyes!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        /* Furry Midnight-Black Bat Body + Pointed Ears + Glowing Crimson Eyes & Fangs */
        mb_box(&b, -0.45f, -0.18f, -0.24f,  0.48f,  0.24f,  0.24f, 38, 32, 46);
        mb_box(&b,  0.42f, -0.06f, -0.20f,  0.76f,  0.30f,  0.20f, 34, 28, 42); /* Head */
        mb_box(&b,  0.48f,  0.28f, -0.18f,  0.62f,  0.54f, -0.06f, 28, 22, 36); /* Pointed ear L */
        mb_box(&b,  0.48f,  0.28f,  0.06f,  0.62f,  0.54f,  0.18f, 28, 22, 36); /* Pointed ear R */
        mb_box(&b,  0.72f,  0.10f, -0.15f,  0.80f,  0.19f, -0.05f, 246, 38, 52); /* Glowing crimson eye L */
        mb_box(&b,  0.72f,  0.10f,  0.05f,  0.80f,  0.19f,  0.15f, 246, 38, 52); /* Glowing crimson eye R */
        /* Wide Jagged Leathery Bat Wings (4.4m wingspan!) w/ Crimson Membrane Ribs */
        mb_box(&b, -0.28f,  0.02f, -1.35f,  0.42f,  0.14f, -0.22f, 46, 34, 54);
        mb_box(&b, -0.28f,  0.02f,  0.22f,  0.42f,  0.14f,  1.35f, 46, 34, 54);
        mb_box(&b, -0.16f,  0.12f, -2.25f,  0.32f,  0.22f, -1.25f, 34, 24, 42); /* Outer wing L */
        mb_box(&b, -0.16f,  0.12f,  1.25f,  0.32f,  0.22f,  2.25f, 34, 24, 42); /* Outer wing R */
        mb_box(&b,  0.28f,  0.06f, -2.22f,  0.44f,  0.18f,  2.22f, 92, 24, 38); /* Leading crimson wing bone */
        g_mesh.animal_bat = mb_finish(&b, 26.0f);
    }

    /* 9. Coastal Red Beach Crab (Seafoa & AI Island shores — sideways scuttler w/ raised claws!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box(&b, -0.34f, 0.14f, -0.44f,  0.34f, 0.42f,  0.44f, 224, 68, 42);  /* Wide domed red carapace */
        mb_box(&b, -0.24f, 0.36f, -0.30f,  0.24f, 0.48f,  0.30f, 242, 92, 54);  /* Shell highlight */
        mb_box(&b,  0.28f, 0.40f, -0.18f,  0.40f, 0.54f, -0.08f, 24, 24, 28);   /* Eye stalk L */
        mb_box(&b,  0.28f, 0.40f,  0.08f,  0.40f, 0.54f,  0.18f, 24, 24, 28);   /* Eye stalk R */
        /* Raised Snapping Front Pincers */
        mb_box(&b,  0.26f, 0.22f, -0.66f,  0.66f, 0.44f, -0.36f, 236, 78, 44);
        mb_box(&b,  0.26f, 0.22f,  0.36f,  0.66f, 0.44f,  0.66f, 236, 78, 44);
        /* 6 Scuttling Crab Legs */
        for (int li = -1; li <= 1; li++) {
            float lx = (float)li * 0.20f;
            mb_box(&b, lx - 0.05f, 0.0f, -0.74f, lx + 0.05f, 0.20f, -0.38f, 194, 54, 34);
            mb_box(&b, lx - 0.05f, 0.0f,  0.38f, lx + 0.05f, 0.20f,  0.74f, 194, 54, 34);
        }
        g_mesh.animal_crab = mb_finish(&b, 26.0f);
    }

    /* 10. Coastal White & Grey Seagull (Seafoa & AI Island skies!) */
    {
        mb_t b; mb_init(&b, 120, 160);
        mb_box(&b, -0.34f, -0.10f, -0.15f,  0.34f,  0.16f,  0.15f, 246, 248, 252); /* Crisp white body */
        mb_box(&b,  0.30f,  0.00f, -0.11f,  0.56f,  0.20f,  0.11f, 250, 250, 252); /* Head */
        mb_box(&b,  0.54f,  0.04f, -0.05f,  0.76f,  0.12f,  0.05f, 246, 186, 42);  /* Yellow gull beak */
        mb_box(&b, -0.64f, -0.04f, -0.18f, -0.30f,  0.06f,  0.18f, 238, 242, 248); /* Tail */
        mb_box(&b, -0.16f,  0.04f, -1.10f,  0.24f,  0.12f, -0.12f, 178, 190, 206); /* Grey gull wings */
        mb_box(&b, -0.16f,  0.04f,  0.12f,  0.24f,  0.12f,  1.10f, 178, 190, 206);
        mb_box(&b, -0.10f,  0.10f, -1.52f,  0.16f,  0.16f, -1.04f, 44, 48, 56);    /* Black wingtips */
        mb_box(&b, -0.10f,  0.10f,  1.04f,  0.16f,  0.16f,  1.52f, 44, 48, 56);
        g_mesh.animal_seagull = mb_finish(&b, 26.0f);
    }

    /* 11. Carved Graveyard Tombstones (Standard Mossy Stone + Special Clean Memorial for Monique - Loved Child!) */
    {
        mb_t b; mb_init(&b, 140, 200);
        mb_box_tex(&b, -0.62f, 0.0f, -0.26f, 0.62f, 0.24f, 0.26f, 118, 122, 118, TEX_STONE_WALL, 64); /* Plinth */
        mb_box_tex(&b, -0.46f, 0.22f, -0.14f, 0.46f, 1.48f, 0.14f, 154, 158, 156, TEX_TOMBSTONE, 64); /* Slab */
        mb_box_tex(&b, -0.32f, 1.44f, -0.13f, 0.32f, 1.66f, 0.13f, 148, 152, 150, TEX_TOMBSTONE, 64); /* Arched top */
        mb_box(&b, -0.52f, 0.18f, -0.20f, -0.28f, 0.44f, 0.20f, 64, 102, 54); /* Creeping moss patch */
        g_mesh.tombstone = mb_finish(&b, 22.0f);
    }
    {
        /* Respectful Clean White-Marble Memorial Stone w/ Gentle Flower Bouquet for Monique - Loved Child */
        mb_t b; mb_init(&b, 160, 220);
        mb_box_tex(&b, -0.66f, 0.0f, -0.30f, 0.66f, 0.26f, 0.30f, 214, 218, 224, TEX_MARBLE_STONE, 64);
        mb_box_tex(&b, -0.48f, 0.24f, -0.14f, 0.48f, 1.56f, 0.14f, 238, 240, 244, TEX_MARBLE_STONE, 64);
        mb_box_tex(&b, -0.34f, 1.52f, -0.14f, 0.34f, 1.78f, 0.14f, 242, 244, 248, TEX_MARBLE_STONE, 64);
        /* Small flower cluster & soft warm memorial candle at the base */
        mb_box(&b, -0.26f, 0.26f, 0.14f, -0.14f, 0.42f, 0.26f, 76, 152, 82);
        mb_box(&b, -0.24f, 0.40f, 0.15f, -0.14f, 0.52f, 0.25f, 246, 184, 206); /* Pink blossom */
        mb_box(&b, -0.06f, 0.38f, 0.16f,  0.04f, 0.50f, 0.26f, 252, 242, 186); /* White-gold blossom */
        mb_box(&b,  0.20f, 0.26f, 0.16f,  0.30f, 0.46f, 0.26f, 242, 232, 208); /* Candle */
        mb_box(&b,  0.22f, 0.46f, 0.18f,  0.28f, 0.56f, 0.24f, 255, 214, 96);  /* Warm flame */
        g_mesh.tombstone_loved = mb_finish(&b, 22.0f);
    }

    /* 12. SWAMP DECAY ARCHITECTURAL THEME (variant == 6 on ALL Vampire Island Houses & Buildings!) */
    {
        /* sw_cottage: Sagging mossy dark swamp cottage w/ rotting porch & eerie pale-green window glow */
        mb_t b; mb_init(&b, 260, 380);
        mb_box_tex(&b, -2.6f, 0.0f, -2.2f, 2.6f, 0.48f, 2.2f, 78, 86, 70, TEX_STONE_WALL, 64);
        mb_box_tex(&b, -2.4f, 0.45f, -2.0f, 2.4f, 3.05f, 2.0f, 118, 126, 102, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -2.85f, 2.95f, -2.35f, 2.85f, 3.55f, 2.35f, 76, 94, 68, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -2.15f, 3.50f, -1.75f, 2.15f, 4.35f, 1.75f, 68, 86, 62, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -1.15f, 4.30f, -1.10f, 1.15f, 4.90f, 1.10f, 60, 78, 56, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -0.58f, 0.45f, 1.98f, 0.58f, 2.35f, 2.10f, 62, 48, 36); /* Warped bog-wood door */
        mb_box_t(&b, -1.85f, 1.45f, 1.98f, -1.05f, 2.25f, 2.08f, 208, 242, 168, TEX_WINDOW_WARM, 63, 63, true); /* Dim eerie swamp-lantern window */
        mb_box_t(&b,  1.05f, 1.45f, 1.98f,  1.85f, 2.25f, 2.08f, 208, 242, 168, TEX_WINDOW_WARM, 63, 63, true);
        mb_box(&b,  1.45f, 3.20f, -1.45f,  2.15f, 5.40f, -0.85f, 84, 88, 80); /* Mossy crooked chimney */
        mb_box(&b, -2.80f, 2.20f,  2.15f, -2.20f, 3.00f,  2.35f, 58, 104, 48); /* Hanging swamp moss */
        mb_box(&b,  1.95f, 2.35f,  2.15f,  2.65f, 3.00f,  2.35f, 58, 104, 48);
        g_mesh.sw_cottage = mb_finish(&b, 20.0f);
    }
    {
        /* sw_house_coastal: Weathered stilt-porch mire house w/ hanging moss & decaying cedar rafters */
        mb_t b; mb_init(&b, 280, 400);
        mb_box_tex(&b, -2.8f, 0.0f, -2.3f, 2.8f, 0.65f, 2.8f, 68, 62, 50, TEX_TIMBER_WALL, 64); /* Bog-oak deck */
        mb_box_tex(&b, -2.5f, 0.62f, -2.1f, 2.5f, 3.30f, 1.85f, 112, 122, 98, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -2.95f, 3.25f, -2.35f, 2.95f, 3.90f, 2.70f, 70, 88, 62, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -2.10f, 3.85f, -1.65f, 2.10f, 4.75f, 1.75f, 62, 80, 56, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -2.55f, 0.62f, 2.45f, -2.35f, 3.28f, 2.65f, 66, 56, 44); /* Porch post L */
        mb_box(&b,  2.35f, 0.62f, 2.45f,  2.55f, 3.28f, 2.65f, 66, 56, 44); /* Porch post R */
        mb_box(&b, -0.58f, 0.62f, 1.82f,  0.58f, 2.50f, 1.94f, 56, 44, 34);
        mb_box_t(&b, -1.95f, 1.65f, 1.82f, -1.15f, 2.45f, 1.94f, 212, 244, 172, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.15f, 1.65f, 1.82f,  1.95f, 2.45f, 1.94f, 212, 244, 172, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sw_house_coastal = mb_finish(&b, 20.0f);
    }
    {
        /* sw_house_chalet: Steep-gabled rotting gothic bog cabin w/ lichen stone base */
        mb_t b; mb_init(&b, 280, 400);
        mb_box_tex(&b, -2.7f, 0.0f, -2.2f, 2.7f, 1.35f, 2.2f, 82, 92, 78, TEX_STONE_WALL, 64);
        mb_box_tex(&b, -2.5f, 1.32f, -2.0f, 2.5f, 3.35f, 2.0f, 108, 116, 94, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -3.00f, 3.30f, -2.35f, 3.00f, 4.05f, 2.35f, 68, 86, 62, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -2.00f, 4.00f, -1.75f, 2.00f, 5.10f, 1.75f, 58, 76, 54, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -0.58f, 0.15f, 2.18f, 0.58f, 2.25f, 2.28f, 58, 46, 36);
        mb_box_t(&b, -1.75f, 1.75f, 1.98f, -1.05f, 2.55f, 2.08f, 218, 242, 168, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.05f, 1.75f, 1.98f,  1.75f, 2.55f, 2.08f, 218, 242, 168, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sw_house_chalet = mb_finish(&b, 20.0f);
    }
    {
        /* sw_inn_ext: Two-story Mossy Mire Inn w/ overhanging eaves & eerie warm beacon */
        mb_t b; mb_init(&b, 320, 460);
        mb_box_tex(&b, -3.7f, 0.0f, -3.0f, 3.7f, 0.55f, 3.0f, 76, 84, 70, TEX_STONE_WALL, 64);
        mb_box_tex(&b, -3.5f, 0.52f, -2.8f, 3.5f, 5.10f, 2.8f, 114, 122, 98, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -4.05f, 5.05f, -3.25f, 4.05f, 5.85f, 3.25f, 68, 86, 60, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -2.90f, 5.80f, -2.35f, 2.90f, 6.85f, 2.35f, 58, 76, 52, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -0.75f, 0.52f, 2.78f, 0.75f, 2.65f, 2.92f, 60, 46, 34);
        mb_box_t(&b, -2.65f, 1.50f, 2.78f, -1.45f, 2.45f, 2.88f, 244, 236, 178, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.45f, 1.50f, 2.78f,  2.65f, 2.45f, 2.88f, 244, 236, 178, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b, -2.45f, 3.45f, 2.78f, -1.35f, 4.35f, 2.88f, 224, 244, 176, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.35f, 3.45f, 2.78f,  2.45f, 4.35f, 2.88f, 224, 244, 176, TEX_WINDOW_WARM, 63, 63, true);
        mb_box(&b, -1.55f, 2.75f, 2.90f,  1.55f, 3.25f, 3.05f, 76, 98, 62); /* Hanging inn sign */
        g_mesh.sw_inn_ext = mb_finish(&b, 20.0f);
    }
    {
        /* sw_gen_shop, sw_coffee_shop, sw_barn, sw_lantern: Swamp Decay village utility buildings */
        mb_t b; mb_init(&b, 260, 380);
        mb_box_tex(&b, -3.1f, 0.0f, -2.5f, 3.1f, 3.35f, 2.5f, 114, 122, 98, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -3.5f, 3.30f, -2.9f, 3.5f, 4.25f, 2.9f, 68, 86, 62, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -2.6f, 2.15f, 2.48f, 2.6f, 2.70f, 3.35f, 62, 92, 54); /* Mossy tattered awning */
        mb_box(&b, -0.65f, 0.0f, 2.48f, 0.65f, 2.15f, 2.60f, 56, 44, 34);
        mb_box_t(&b, -2.25f, 1.15f, 2.48f, -1.15f, 1.95f, 2.58f, 234, 244, 176, TEX_WINDOW_WARM, 63, 63, true);
        mb_box_t(&b,  1.15f, 1.15f, 2.48f,  2.25f, 1.95f, 2.58f, 234, 244, 176, TEX_WINDOW_WARM, 63, 63, true);
        g_mesh.sw_gen_shop = mb_finish(&b, 20.0f);
    }
    {
        mb_t b; mb_init(&b, 260, 380);
        mb_box_tex(&b, -2.8f, 0.0f, -2.3f, 2.8f, 3.25f, 2.3f, 112, 118, 96, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -3.2f, 3.20f, -2.7f, 3.2f, 4.15f, 2.7f, 64, 82, 58, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -2.3f, 2.10f, 2.28f, 2.3f, 2.65f, 3.15f, 88, 72, 54);
        mb_box(&b, -0.60f, 0.0f, 2.28f, 0.60f, 2.10f, 2.40f, 54, 42, 32);
        mb_box(&b,  1.25f, 3.40f, -1.25f, 1.85f, 4.95f, -0.65f, 82, 86, 78);
        g_mesh.sw_coffee_shop = mb_finish(&b, 20.0f);
    }
    {
        /* sw_barn: Decaying mossy Graveyard Caretaker / Farm Barn */
        mb_t b; mb_init(&b, 280, 400);
        mb_box_tex(&b, -3.5f, 0.0f, -2.8f, 3.5f, 3.70f, 2.8f, 96, 102, 82, TEX_SWAMP_WALL, 64);
        mb_box_tex(&b, -3.9f, 3.65f, -3.1f, 3.9f, 4.55f, 3.1f, 62, 82, 56, TEX_SWAMP_ROOF, 64);
        mb_box_tex(&b, -2.5f, 4.50f, -2.5f, 2.5f, 5.55f, 2.5f, 54, 74, 48, TEX_SWAMP_ROOF, 64);
        mb_box(&b, -1.25f, 0.0f, 2.78f, 1.25f, 2.75f, 2.92f, 54, 46, 36); /* Wide sagging barn doors */
        g_mesh.sw_barn = mb_finish(&b, 20.0f);
    }
    {
        /* sw_lantern: Crooked bog-iron street post w/ pale marsh-fire lantern */
        mb_t b; mb_init(&b, 100, 140);
        mb_box(&b, -0.14f, 0.0f, -0.14f, 0.14f, 3.10f, 0.14f, 52, 58, 50);
        mb_box(&b, -0.10f, 2.95f, -0.10f, 0.72f, 3.12f, 0.10f, 52, 58, 50);
        mb_box(&b,  0.48f, 2.48f, -0.18f, 0.84f, 2.94f, 0.18f, 184, 246, 142); /* Eerie swamp willow-wisp glow */
        mb_box(&b,  0.42f, 2.92f, -0.22f, 0.90f, 3.06f, 0.22f, 44, 54, 44);
        g_mesh.sw_lantern = mb_finish(&b, 22.0f);
    }

    /* 13. NEW VAMPIRE ISLAND MONSTERS: Werewolf, Swamp Goblin & Bog Feral Zombie (distinct from Village Zombies!) */
    {
        /* Werewolf: Hulking shaggy dark charcoal-silver wolf-man w/ snout, pointed ears, yellow eyes & claws! */
        mb_t b; mb_init(&b, 260, 380);
        mb_box(&b, -0.34f, 0.0f,  -0.22f, -0.10f, 0.82f, 0.12f, 64, 62, 68);  /* Hind leg L */
        mb_box(&b,  0.10f, 0.0f,  -0.22f,  0.34f, 0.82f, 0.12f, 64, 62, 68);  /* Hind leg R */
        mb_box(&b, -0.38f, 0.72f, -0.26f,  0.38f, 1.12f, 0.26f, 88, 62, 46);  /* Tattered breeches */
        mb_box(&b, -0.52f, 1.08f, -0.32f,  0.52f, 1.98f, 0.36f, 76, 74, 82);  /* Broad shaggy wolf chest */
        mb_box(&b, -0.36f, 1.72f, -0.38f,  0.36f, 2.18f, 0.22f, 96, 94, 102); /* Silver shoulder mane */
        /* Snarling Wolf Head + Long Snout + Pointed Ears + Glowing Yellow Eyes */
        mb_box(&b, -0.26f, 1.96f, -0.14f,  0.26f, 2.44f, 0.36f, 72, 70, 78);
        mb_box(&b, -0.14f, 2.02f,  0.32f,  0.14f, 2.26f, 0.68f, 58, 56, 64);  /* Wolf snout */
        mb_box(&b, -0.24f, 2.42f, -0.02f, -0.10f, 2.74f, 0.14f, 54, 52, 60);  /* Pointed ear L */
        mb_box(&b,  0.10f, 2.42f, -0.02f,  0.24f, 2.74f, 0.14f, 54, 52, 60);  /* Pointed ear R */
        mb_box(&b, -0.18f, 2.24f,  0.32f, -0.08f, 2.34f, 0.40f, 252, 218, 42);/* Glowing gold eye L */
        mb_box(&b,  0.08f, 2.24f,  0.32f,  0.18f, 2.34f, 0.40f, 252, 218, 42);/* Glowing gold eye R */
        /* Long Lunging Clawed Arms + Bushy Tail */
        mb_box(&b, -0.78f, 1.12f, -0.14f, -0.48f, 1.92f, 0.44f, 68, 66, 74);
        mb_box(&b,  0.48f, 1.12f, -0.14f,  0.78f, 1.92f, 0.44f, 68, 66, 74);
        mb_box(&b, -0.76f, 1.06f,  0.40f, -0.50f, 1.24f, 0.66f, 224, 218, 206); /* Claws L */
        mb_box(&b,  0.50f, 1.06f,  0.40f,  0.76f, 1.24f, 0.66f, 224, 218, 206); /* Claws R */
        mb_box(&b, -0.12f, 0.86f, -0.78f,  0.12f, 1.24f, -0.24f, 84, 82, 90);   /* Wolf tail */
        g_mesh.werewolf = mb_finish(&b, 24.0f);
    }
    {
        /* Swamp Goblin: Small hunched mossy-green raider w/ wide pointed ears, glowing eyes & jagged dagger! */
        mb_t b; mb_init(&b, 220, 320);
        mb_box(&b, -0.22f, 0.0f,  -0.12f, -0.06f, 0.48f, 0.12f, 78, 126, 56);
        mb_box(&b,  0.06f, 0.0f,  -0.12f,  0.22f, 0.48f, 0.12f, 78, 126, 56);
        mb_box(&b, -0.28f, 0.46f, -0.18f,  0.28f, 1.02f, 0.20f, 112, 82, 52);  /* Ragged leather vest */
        mb_box(&b, -0.24f, 1.00f, -0.18f,  0.24f, 1.44f, 0.26f, 88, 146, 62);  /* Green goblin head */
        mb_box(&b, -0.58f, 1.16f, -0.06f, -0.22f, 1.34f, 0.08f, 76, 134, 54);  /* Wide pointy ear L */
        mb_box(&b,  0.22f, 1.16f, -0.06f,  0.58f, 1.34f, 0.08f, 76, 134, 54);  /* Wide pointy ear R */
        mb_box(&b, -0.16f, 1.22f,  0.22f, -0.06f, 1.32f, 0.29f, 250, 224, 48); /* Yellow eyes */
        mb_box(&b,  0.06f, 1.22f,  0.22f,  0.16f, 1.32f, 0.29f, 250, 224, 48);
        mb_box(&b, -0.44f, 0.54f, -0.10f, -0.26f, 0.98f, 0.22f, 82, 136, 58);  /* Arm L */
        mb_box(&b,  0.26f, 0.58f, -0.08f,  0.44f, 0.98f, 0.34f, 82, 136, 58);  /* Arm R */
        mb_box(&b,  0.30f, 0.64f,  0.32f,  0.40f, 0.80f, 0.86f, 184, 192, 202);/* Jagged iron dagger */
        g_mesh.goblin = mb_finish(&b, 24.0f);
    }
    {
        /* Feral Bog Zombie (DISTINCT from neat dark-coat Village Zombies!):
         * Deeply hunched rotting pale-grey/bog-moss undead w/ torn brown grave shroud, exposed bone ribs & raised claws! */
        mb_t b; mb_init(&b, 240, 340);
        mb_box(&b, -0.26f, 0.0f,  -0.14f, -0.06f, 0.72f, 0.12f, 86, 74, 58);   /* Muddy ragged legs */
        mb_box(&b,  0.06f, 0.0f,  -0.10f,  0.26f, 0.72f, 0.16f, 86, 74, 58);
        mb_box(&b, -0.34f, 0.68f, -0.18f,  0.34f, 1.48f, 0.24f, 108, 92, 68);  /* Torn burial shroud */
        mb_box(&b, -0.24f, 0.96f,  0.20f,  0.24f, 1.06f, 0.28f, 218, 212, 194);/* Exposed bone ribs! */
        mb_box(&b, -0.22f, 1.14f,  0.20f,  0.22f, 1.24f, 0.28f, 218, 212, 194);
        mb_box(&b, -0.22f, 1.42f,  0.04f,  0.22f, 1.88f, 0.46f, 134, 152, 122);/* Hunched forward rotting head */
        mb_box(&b, -0.14f, 1.62f,  0.42f, -0.05f, 1.72f, 0.49f, 198, 248, 86); /* Sickly lime undead eyes */
        mb_box(&b,  0.05f, 1.62f,  0.42f,  0.14f, 1.72f, 0.49f, 198, 248, 86);
        /* Outstretched Shambling Clawed Arms reaching forward (+Z) */
        mb_box(&b, -0.52f, 1.18f,  0.10f, -0.32f, 1.42f, 0.88f, 128, 146, 116);
        mb_box(&b,  0.32f, 1.18f,  0.10f,  0.52f, 1.42f, 0.88f, 128, 146, 116);
        g_mesh.feral_zombie = mb_finish(&b, 24.0f);
    }
    {
        /* 14. BIG BAD: Malakor, The Hollow Sovereign (modeled after title7a.bmp — towering pitch-black void wraith w/ glowing violet eyes!) */
        mb_t b; mb_init(&b, 320, 460);
        /* Swirling pitch-black tattered shadow cloak & void tendrils (3.6m tall!) */
        mb_box(&b, -0.72f, 0.12f, -0.52f,  0.72f, 1.45f, 0.52f, 18, 14, 26);
        mb_box(&b, -0.92f, 0.04f, -0.34f, -0.58f, 0.95f, 0.34f, 24, 16, 36); /* Shadow tendril L */
        mb_box(&b,  0.58f, 0.04f, -0.34f,  0.92f, 0.95f, 0.34f, 24, 16, 36); /* Shadow tendril R */
        mb_box(&b, -0.82f, 1.40f, -0.46f,  0.82f, 2.75f, 0.46f, 16, 12, 24); /* Broad void mantle */
        mb_box(&b, -1.08f, 2.15f, -0.42f, -0.68f, 2.88f, 0.38f, 44, 22, 72); /* Violet-rimmed pauldron L */
        mb_box(&b,  0.68f, 2.15f, -0.42f,  1.08f, 2.88f, 0.38f, 44, 22, 72); /* Violet-rimmed pauldron R */
        /* Hooded Void Head + Jagged Obsidian Crown + Piercing Glowing Violet Eyes! */
        mb_box(&b, -0.38f, 2.68f, -0.36f,  0.38f, 3.36f, 0.36f, 12, 10, 18);
        mb_box(&b, -0.44f, 3.26f, -0.38f,  0.44f, 3.46f, 0.38f, 62, 28, 102); /* Obsidian crown band */
        mb_box(&b, -0.36f, 3.44f, -0.10f, -0.20f, 3.82f, 0.10f, 92, 42, 148); /* Crown spire L */
        mb_box(&b, -0.08f, 3.44f, -0.10f,  0.08f, 3.96f, 0.10f, 124, 58, 196);/* Crown spire C */
        mb_box(&b,  0.20f, 3.44f, -0.10f,  0.36f, 3.82f, 0.10f, 92, 42, 148); /* Crown spire R */
        mb_box(&b, -0.22f, 2.94f,  0.33f, -0.06f, 3.08f, 0.42f, 212, 84, 255);/* Piercing violet eye L */
        mb_box(&b,  0.06f, 2.94f,  0.33f,  0.22f, 3.08f, 0.42f, 212, 84, 255);/* Piercing violet eye R */
        /* Long Reaching Shadow Arms w/ Crackling Violet Void Claws & Staff */
        mb_box(&b, -1.24f, 1.48f, -0.18f, -0.78f, 2.45f, 0.72f, 20, 14, 30);
        mb_box(&b,  0.78f, 1.48f, -0.18f,  1.24f, 2.45f, 0.72f, 20, 14, 30);
        mb_box(&b, -1.22f, 1.38f,  0.66f, -0.80f, 1.66f, 1.12f, 178, 62, 246); /* Void claw L */
        mb_box(&b,  0.80f, 1.38f,  0.66f,  1.22f, 1.66f, 1.12f, 178, 62, 246); /* Void claw R */
        mb_box(&b, -0.22f, 1.72f,  0.42f,  0.22f, 2.22f, 0.54f, 152, 46, 224); /* Glowing Aether Rift Core */
        g_mesh.big_bad = mb_finish(&b, 24.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * GUILD HALL INTERIOR: TROPE ANIME BUNNY GIRL RECEPTIONIST (Model 25)
     * + L-SHAPED RECEPTION DESK, QUEST BOARD, WEAPON RACK & WOVEN RUGS!
     * ══════════════════════════════════════════════════════════════════════════ */
    {
        /* Model 25: Pure-Quad Studio Anime Bunny Girl (Black High-Cut Leotard, Emerald Bow, Organic Tall Ears & Fluffy Tail!) */
        g_mesh.bunny_girl = sp_build_bunny_pq_mesh(1.0f, 0);
    }
    {
        /* L-Shaped Wooden Guild Reception Desk (matches isometric reference: main front counter + left return,
         * brass service bell, open guild ledger books, stacked parchment, inkwell & white feather quills!) */
        mb_t b; mb_init(&b, 220, 320);
        /* Main front counter (8.4m wide along X, 1.15m tall) */
        mb_box_t(&b, -4.20f, 0.00f, -0.65f,  4.20f, 1.10f,  0.65f, 126,  84,  48, TEX_TIMBER_WALL, 64, 32, true);
        mb_box_t(&b, -4.35f, 1.08f, -0.78f,  4.35f, 1.24f,  0.78f, 152, 102,  58, TEX_WOOD_FLOOR,  64, 24, true);
        /* Left L-return counter wing (-X side extending toward -Z wall) */
        mb_box_t(&b, -4.20f, 0.00f, -2.55f, -2.90f, 1.10f, -0.65f, 126,  84,  48, TEX_TIMBER_WALL, 32, 32, true);
        mb_box_t(&b, -4.35f, 1.08f, -2.65f, -2.78f, 1.24f, -0.65f, 152, 102,  58, TEX_WOOD_FLOOR,  32, 24, true);
        /* Brass service bell on left counter */
        mb_box(&b, -2.70f, 1.24f, -0.18f, -2.32f, 1.46f,  0.18f, 238, 194,  62);
        mb_box(&b, -2.55f, 1.46f, -0.05f, -2.47f, 1.54f,  0.05f, 250, 224, 118);
        /* Open Guild Ledger Book + Parchment Stacks + Inkwell & White Feather Quills! */
        mb_box(&b, -0.85f, 1.24f, -0.28f,  0.35f, 1.32f,  0.34f, 244, 234, 204); /* Open ledger */
        mb_box(&b,  0.75f, 1.24f, -0.24f,  1.55f, 1.32f,  0.26f, 238, 228, 198); /* Contract sheet */
        mb_box(&b,  2.10f, 1.24f, -0.28f,  2.95f, 1.52f,  0.30f, 228, 214, 182); /* Stacked parchment */
        mb_box(&b,  1.62f, 1.24f,  0.18f,  1.82f, 1.40f,  0.38f,  36,  42,  62); /* Inkwell */
        mb_box(&b,  1.68f, 1.38f,  0.24f,  1.78f, 1.76f,  0.34f, 248, 248, 252); /* White feather quill */
        mb_box(&b,  3.15f, 1.24f, -0.35f,  3.95f, 1.68f,  0.32f, 118,  74,  42); /* Oak guild strongbox */
        g_mesh.guild_desk = mb_finish(&b, 32.0f);
    }
    {
        /* Large Wall-Mounted Guild Quest / Bounty Board (oak frame, corkboard, pinned maps & parchment flyers!) */
        mb_t b; mb_init(&b, 180, 260);
        mb_box_t(&b, -2.85f, 1.35f, -0.18f,  2.85f, 3.85f,  0.12f, 108,  68,  38, TEX_TIMBER_WALL, 64, 32, true);
        mb_box(&b, -2.55f, 1.58f,  0.10f,  2.55f, 3.62f,  0.18f, 158, 118,  74); /* Corkboard backing */
        /* Pinned parchment notices, wanted posters & central archipelago map! */
        mb_box(&b, -2.30f, 2.75f,  0.18f, -1.45f, 3.45f,  0.24f, 242, 230, 196);
        mb_box(&b, -1.25f, 2.55f,  0.18f, -0.35f, 3.40f,  0.24f, 238, 224, 186);
        mb_box(&b, -0.15f, 2.25f,  0.18f,  1.25f, 3.42f,  0.25f, 218, 206, 168); /* Pinned world map! */
        mb_box(&b,  1.45f, 2.70f,  0.18f,  2.30f, 3.42f,  0.24f, 244, 232, 198);
        mb_box(&b, -2.20f, 1.78f,  0.18f, -1.35f, 2.52f,  0.24f, 236, 222, 184);
        mb_box(&b, -1.10f, 1.75f,  0.18f, -0.30f, 2.38f,  0.24f, 246, 236, 202);
        mb_box(&b,  1.40f, 1.78f,  0.18f,  2.28f, 2.52f,  0.24f, 232, 218, 182);
        /* Red wax seal pins */
        mb_box(&b, -1.92f, 3.34f,  0.22f, -1.80f, 3.44f,  0.28f, 212,  44,  44);
        mb_box(&b,  0.50f, 3.30f,  0.22f,  0.64f, 3.42f,  0.28f, 212,  44,  44);
        mb_box(&b,  1.82f, 3.32f,  0.22f,  1.94f, 3.42f,  0.28f, 212,  44,  44);
        g_mesh.quest_board = mb_finish(&b, 32.0f);
    }
    {
        /* Guild Hall Timber Weapon Rack (holding steel longswords, polearms & battle-axe!) */
        mb_t b; mb_init(&b, 160, 240);
        mb_box(&b, -1.45f, 0.00f, -0.35f, -1.25f, 2.20f,  0.35f, 112,  72,  40); /* Left upright */
        mb_box(&b,  1.25f, 0.00f, -0.35f,  1.45f, 2.20f,  0.35f, 112,  72,  40); /* Right upright */
        mb_box(&b, -1.45f, 0.12f, -0.32f,  1.45f, 0.28f,  0.32f, 128,  84,  48); /* Base rail */
        mb_box(&b, -1.45f, 1.48f, -0.22f,  1.45f, 1.66f,  0.22f, 128,  84,  48); /* Upper crossbar */
        /* Two upright steel swords + spear + battle-axe */
        mb_box(&b, -0.95f, 0.28f, -0.06f, -0.83f, 2.05f,  0.06f, 206, 214, 224); /* Longsword 1 blade */
        mb_box(&b, -1.12f, 0.62f, -0.08f, -0.66f, 0.72f,  0.08f, 198, 158,  62); /* Crossguard 1 */
        mb_box(&b, -0.35f, 0.28f, -0.06f, -0.23f, 1.92f,  0.06f, 198, 208, 220); /* Longsword 2 blade */
        mb_box(&b, -0.52f, 0.58f, -0.08f, -0.06f, 0.68f,  0.08f, 198, 158,  62); /* Crossguard 2 */
        mb_box(&b,  0.28f, 0.22f, -0.05f,  0.38f, 2.55f,  0.05f, 134,  92,  52); /* Spear shaft */
        mb_box(&b,  0.24f, 2.48f, -0.08f,  0.42f, 2.95f,  0.08f, 214, 222, 232); /* Spearhead */
        mb_box(&b,  0.86f, 0.24f, -0.05f,  0.96f, 2.30f,  0.05f, 126,  84,  48); /* Battle-axe shaft */
        mb_box(&b,  0.64f, 1.85f, -0.08f,  1.18f, 2.26f,  0.08f, 192, 202, 214); /* Battle-axe head */
        g_mesh.weapon_rack = mb_finish(&b, 28.0f);
    }
    {
        /* Warm Woven Geometric Guild Hall Floor Rug (non-solid flat tapestry) */
        mb_t b; mb_init(&b, 60, 96);
        mb_box(&b, -2.40f, 0.00f, -1.55f,  2.40f, 0.03f,  1.55f, 146,  64,  54); /* Crimson border */
        mb_box(&b, -2.05f, 0.01f, -1.22f,  2.05f, 0.04f,  1.22f, 206, 156,  84); /* Ochre inner band */
        mb_box(&b, -1.65f, 0.02f, -0.88f,  1.65f, 0.05f,  0.88f,  58, 108, 114); /* Teal diamond field */
        mb_box(&b, -0.85f, 0.03f, -0.42f,  0.85f, 0.06f,  0.42f, 186,  84,  56); /* Center motif */
        g_mesh.rug = mb_finish(&b, 32.0f);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     * NEW TWIN-WORLD BESTIARY: GIANT WASP, WOOD DRYAD, HORNED BUNNY, WOLF KOBOLD
     * + OFF-PATH EXPLORATION LANDMARK PROPS (CARROT, STANDING STONE, AMBUSH, LEAF, HACK, HIVE, LAMIA NEST)
     * ══════════════════════════════════════════════════════════════════════════ */
    {
        /* Giant Wasp: Oversized hovering yellow-black striped hornet w/ translucent wings & barbed stinger! */
        mb_t b; mb_init(&b, 220, 320);
        mb_box(&b, -0.38f, 1.35f, -0.95f,  0.38f, 1.92f, -0.35f, 250, 210,  26); /* Yellow band 1 */
        mb_box(&b, -0.35f, 1.38f, -1.32f,  0.35f, 1.88f, -0.95f,  28,  24,  24); /* Black band */
        mb_box(&b, -0.28f, 1.42f, -1.65f,  0.28f, 1.82f, -1.32f, 250, 210,  26); /* Yellow band 2 */
        mb_box(&b, -0.09f, 1.48f, -2.18f,  0.09f, 1.66f, -1.65f,  24,  20,  24); /* Barbed stinger! */
        mb_box(&b, -0.34f, 1.42f, -0.35f,  0.34f, 1.98f,  0.36f,  36,  30,  26); /* Dark thorax */
        mb_box(&b, -0.30f, 1.44f,  0.36f,  0.30f, 1.92f,  0.88f, 236, 190,  30); /* Wasp head */
        mb_box(&b, -0.32f, 1.58f,  0.76f, -0.14f, 1.80f,  0.94f, 255,  66,  20); /* Amber eye L */
        mb_box(&b,  0.14f, 1.58f,  0.76f,  0.32f, 1.80f,  0.94f, 255,  66,  20); /* Amber eye R */
        mb_box(&b, -1.85f, 1.98f, -0.55f, -0.24f, 2.06f,  0.32f, 216, 240, 250); /* Wide wing L */
        mb_box(&b,  0.24f, 1.98f, -0.55f,  1.85f, 2.06f,  0.32f, 216, 240, 250); /* Wide wing R */
        g_mesh.giant_wasp = mb_finish(&b, 26.0f);
    }
    {
        /* Wood Dryad: Tall bark-and-emerald forest spirit w/ glowing heartwood core, antler crown & wisps! */
        mb_t b; mb_init(&b, 240, 340);
        mb_box(&b, -0.58f, 0.00f, -0.58f,  0.58f, 0.88f,  0.58f,  66, 112,  56); /* Root-woven lower skirt */
        mb_box(&b, -0.44f, 0.86f, -0.42f,  0.44f, 1.54f,  0.42f,  84, 134,  66); /* Emerald robe */
        mb_box(&b, -0.32f, 1.52f, -0.24f,  0.32f, 2.38f,  0.24f, 108,  76,  46); /* Living-bark torso */
        mb_box(&b, -0.16f, 1.78f,  0.20f,  0.16f, 2.14f,  0.30f,  76, 250, 158); /* Glowing heartwood core! */
        mb_box(&b, -0.78f, 1.98f, -0.14f, -0.32f, 2.22f,  0.28f,  92, 132,  60); /* Vine arm L */
        mb_box(&b,  0.32f, 1.98f, -0.14f,  0.78f, 2.22f,  0.28f,  92, 132,  60); /* Vine arm R */
        mb_box(&b, -0.24f, 2.38f, -0.22f,  0.24f, 2.80f,  0.22f, 168, 220, 164); /* Nymph head */
        mb_box(&b, -0.15f, 2.56f,  0.20f, -0.05f, 2.66f,  0.27f,  82, 255, 184); /* Glowing eye L */
        mb_box(&b,  0.05f, 2.56f,  0.20f,  0.15f, 2.66f,  0.27f,  82, 255, 184); /* Glowing eye R */
        mb_box(&b, -0.40f, 2.78f, -0.08f, -0.24f, 3.45f,  0.08f,  96,  62,  36); /* Antler L */
        mb_box(&b,  0.24f, 2.78f, -0.08f,  0.40f, 3.45f,  0.08f,  96,  62,  36); /* Antler R */
        mb_box(&b, -0.72f, 3.10f, -0.58f,  0.72f, 3.68f,  0.58f,  52, 194,  82); /* Lush leafy crown! */
        g_mesh.wood_dryad = mb_finish(&b, 26.0f);
    }
    {
        /* Horned Bunny (Isekai Almiraj): Fluffy white rabbit w/ crimson eyes, tall pink-lined ears & gleaming gold horn! */
        mb_t b; mb_init(&b, 200, 300);
        mb_box(&b, -0.44f, 0.00f, -0.56f,  0.44f, 0.58f,  0.52f, 246, 242, 232); /* Fluffy plump body */
        mb_box(&b, -0.20f, 0.18f, -0.78f,  0.20f, 0.44f, -0.54f, 255, 252, 252); /* Cotton tail! */
        mb_box(&b, -0.32f, 0.48f,  0.28f,  0.32f, 0.94f,  0.88f, 248, 244, 236); /* Cute rabbit head */
        mb_box(&b, -0.24f, 0.68f,  0.84f, -0.10f, 0.80f,  0.92f, 244,  36,  46); /* Red eye L */
        mb_box(&b,  0.10f, 0.68f,  0.84f,  0.24f, 0.80f,  0.92f, 244,  36,  46); /* Red eye R */
        mb_box(&b, -0.24f, 0.92f,  0.34f, -0.08f, 1.66f,  0.50f, 246, 242, 234); /* Tall bunny ear L */
        mb_box(&b,  0.08f, 0.92f,  0.34f,  0.24f, 1.66f,  0.50f, 246, 242, 234); /* Tall bunny ear R */
        mb_box(&b, -0.20f, 0.98f,  0.46f, -0.12f, 1.54f,  0.54f, 248, 162, 184); /* Pink inner ear L */
        mb_box(&b,  0.12f, 0.98f,  0.46f,  0.20f, 1.54f,  0.54f, 248, 162, 184); /* Pink inner ear R */
        mb_box(&b, -0.10f, 0.86f,  0.74f,  0.10f, 1.28f,  0.96f, 250, 224, 108); /* Ivory-gold horn base */
        mb_box(&b, -0.06f, 1.26f,  0.82f,  0.06f, 1.72f,  0.98f, 255, 236, 138); /* Sharp Almiraj horn tip! */
        g_mesh.horned_bunny = mb_finish(&b, 24.0f);
    }
    {
        /* Wolf Kobold: Canine wolf-headed armored dungeon/swamp raider w/ leather cuirass, buckler & polearm! */
        mb_t b; mb_init(&b, 260, 380);
        mb_box(&b, -0.28f, 0.00f, -0.16f, -0.08f, 0.78f,  0.16f,  92,  86,  96); /* Lupine leg L */
        mb_box(&b,  0.08f, 0.00f, -0.16f,  0.28f, 0.78f,  0.16f,  92,  86,  96); /* Lupine leg R */
        mb_box(&b, -0.38f, 0.74f, -0.26f,  0.38f, 1.64f,  0.26f, 114,  74,  48); /* Leather armor cuirass */
        mb_box(&b, -0.12f, 0.62f, -0.78f,  0.12f, 0.86f, -0.24f,  80,  76,  86); /* Bushy wolf tail! */
        mb_box(&b, -0.28f, 1.64f, -0.24f,  0.28f, 2.08f,  0.28f,  96,  90, 102); /* Wolf head */
        mb_box(&b, -0.16f, 1.68f,  0.26f,  0.16f, 1.92f,  0.66f, 112, 106, 118); /* Snarling wolf snout! */
        mb_box(&b, -0.24f, 2.06f, -0.06f, -0.10f, 2.40f,  0.10f,  86,  80,  92); /* Pointed wolf ear L */
        mb_box(&b,  0.10f, 2.06f, -0.06f,  0.24f, 2.40f,  0.10f,  86,  80,  92); /* Pointed wolf ear R */
        mb_box(&b, -0.20f, 1.88f,  0.26f, -0.08f, 1.98f,  0.34f, 255, 214,  36); /* Yellow eye L */
        mb_box(&b,  0.08f, 1.88f,  0.26f,  0.20f, 1.98f,  0.34f, 255, 214,  36); /* Yellow eye R */
        mb_box(&b, -0.62f, 0.92f, -0.08f, -0.44f, 1.62f,  0.54f, 148, 154, 166); /* Spiked iron buckler! */
        mb_box(&b,  0.42f, 0.42f,  0.18f,  0.54f, 2.48f,  0.30f, 116,  78,  42); /* Polearm shaft */
        mb_box(&b,  0.36f, 2.42f,  0.14f,  0.60f, 2.96f,  0.34f, 206, 214, 224); /* Iron spearhead! */
        g_mesh.wolf_kobold = mb_finish(&b, 26.0f);
    }
    {
        /* Colossal Volcanic-Soil Giant Carrot (Carrotvale Bunny-Girl Village!) */
        mb_t b; mb_init(&b, 140, 220);
        mb_box(&b, -1.25f, -0.40f, -1.25f, 1.25f, 0.45f, 1.25f,  84,  54,  34); /* Soil mound */
        mb_box(&b, -0.82f,  0.40f, -0.82f, 0.82f, 2.15f, 0.82f, 250, 118,  20); /* Giant orange carrot! */
        mb_box(&b, -0.96f,  2.10f, -0.96f, 0.96f, 2.65f, 0.96f, 242, 102,  16); /* Broad carrot crown */
        mb_box(&b, -1.15f,  2.65f, -1.15f, 1.15f, 3.65f, 1.15f,  36, 174,  52); /* Lush emerald fronds! */
        mb_box(&b, -0.72f,  3.60f, -0.72f, 0.72f, 4.45f, 0.72f,  46, 198,  64);
        g_mesh.giant_carrot = mb_finish(&b, 32.0f);
    }
    {
        /* Skyrim-Style Carved Rune Standing Stone Monolith Circle! */
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -2.40f, -0.60f, -2.40f,  2.40f, 0.40f,  2.40f, 116, 120, 126); /* Stone dais */
        mb_box(&b, -0.68f,  0.40f, -0.48f,  0.68f, 5.20f,  0.48f,  98, 104, 114); /* Tall rune monolith */
        mb_box(&b, -0.22f,  1.20f,  0.46f,  0.22f, 4.40f,  0.54f,  72, 226, 255); /* Glowing cyan rune strip! */
        mb_box(&b, -0.22f,  1.20f, -0.54f,  0.22f, 4.40f, -0.46f,  72, 226, 255);
        mb_box(&b, -0.74f,  2.80f, -0.54f,  0.74f, 3.08f,  0.54f,  72, 226, 255); /* Rune ring */
        mb_box(&b, -2.00f,  0.40f,  0.90f, -1.35f, 2.55f,  1.45f, 108, 112, 118); /* Perimeter stone 1 */
        mb_box(&b,  1.35f,  0.40f,  0.90f,  2.00f, 2.25f,  1.45f, 108, 112, 118); /* Perimeter stone 2 */
        mb_box(&b, -0.35f,  0.40f, -2.10f,  0.35f, 2.85f, -1.55f, 108, 112, 118); /* Perimeter stone 3 */
        g_mesh.standing_stone = mb_finish(&b, 36.0f);
    }
    {
        /* Baldur's Gate-Style Overturned Roadside Ambush Merchant Cart! */
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -1.90f, 0.00f, -0.95f,  1.40f, 1.15f,  0.95f, 124,  78,  42); /* Overturned cart bed */
        mb_box(&b, -1.65f, 1.10f, -0.85f,  1.25f, 2.05f,  0.85f, 226, 214, 188); /* Tattered white canvas */
        mb_box(&b, -2.25f, 0.00f,  1.05f, -1.15f, 0.22f,  2.15f,  92,  58,  32); /* Broken spoked wheel */
        mb_box(&b,  1.55f, 0.00f, -0.20f,  2.45f, 0.78f,  0.70f, 174, 124,  62); /* Spilled loot crate */
        mb_box(&b,  1.85f, 0.00f,  1.15f,  2.55f, 0.45f,  1.85f,  96,  92,  88); /* Ambush fire stones */
        mb_box(&b,  1.95f, 0.45f,  1.25f,  2.45f, 1.35f,  1.75f, 255, 118,  26); /* Ambush flame! */
        g_mesh.ambush_cart = mb_finish(&b, 32.0f);
    }
    {
        /* Harry Potter-Style Floating Golden-Leaf & Rune Puzzle Pedestal! */
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -2.10f, -0.40f, -2.10f,  2.10f, 0.30f,  2.10f, 118, 128, 118); /* Mossy puzzle ring */
        mb_box(&b, -0.68f,  0.30f, -0.68f,  0.68f, 1.65f,  0.68f, 194, 198, 184); /* Central rune pedestal */
        mb_box(&b, -0.42f,  1.95f, -0.42f,  0.42f, 2.85f,  0.42f,  58, 246, 174); /* Levitating emerald crystal! */
        mb_box(&b, -1.80f,  0.30f,  0.80f, -1.35f, 1.95f,  1.25f, 188, 192, 178); /* Focus pillar 1 */
        mb_box(&b,  1.35f,  0.30f,  0.80f,  1.80f, 1.95f,  1.25f, 188, 192, 178); /* Focus pillar 2 */
        mb_box(&b, -0.24f,  0.30f, -1.95f,  0.24f, 1.95f, -1.50f, 188, 192, 178); /* Focus pillar 3 */
        /* Floating golden-leaf glints hovering overhead! */
        mb_box(&b, -1.65f,  2.85f, -0.25f, -1.15f, 3.25f,  0.25f, 255, 220,  56);
        mb_box(&b,  1.15f,  3.25f, -0.25f,  1.65f, 3.65f,  0.25f, 255, 220,  56);
        mb_box(&b, -0.25f,  3.05f,  1.15f,  0.25f, 3.45f,  1.65f,  88, 250, 112);
        mb_box(&b, -0.25f,  3.45f, -1.65f,  0.25f, 3.85f, -1.15f,  88, 250, 112);
        g_mesh.leaf_puzzle = mb_finish(&b, 32.0f);
    }
    {
        /* Cyberpunk-Steampunk Clockwork Hack / Data-Relay Terminal w/ Twin Tesla Spires! */
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -1.45f, -0.40f, -1.25f,  1.45f, 0.35f,  1.25f,  76,  82,  92); /* Riveted base */
        mb_box(&b, -1.15f,  0.35f, -0.72f,  1.15f, 2.75f,  0.55f,  62,  68,  78); /* Iron relay cabinet */
        mb_box(&b, -1.22f,  2.55f, -0.78f,  1.22f, 2.82f,  0.62f, 210, 158,  62); /* Brass crown trim */
        mb_box(&b, -0.82f,  1.35f,  0.52f,  0.82f, 2.25f,  0.66f,  36, 246, 246); /* Glowing cyan screen! */
        mb_box(&b, -0.88f,  0.68f,  0.55f,  0.88f, 1.15f,  1.05f, 198, 148,  56); /* Brass keyboard deck */
        mb_box(&b, -0.85f,  2.80f, -0.22f, -0.58f, 4.95f,  0.06f, 204, 132,  56); /* Tesla spire L */
        mb_box(&b,  0.58f,  2.80f, -0.22f,  0.85f, 4.55f,  0.06f, 204, 132,  56); /* Tesla spire R */
        mb_box(&b, -0.92f,  4.95f, -0.28f, -0.52f, 5.45f,  0.12f,  42, 250, 255); /* Spark tip L */
        mb_box(&b,  0.52f,  4.55f, -0.28f,  0.92f, 5.05f,  0.12f,  42, 250, 255); /* Spark tip R */
        g_mesh.hack_node = mb_finish(&b, 32.0f);
    }
    {
        /* Papery Striped Giant Wasp Hive Mound! */
        mb_t b; mb_init(&b, 120, 180);
        mb_box(&b, -1.55f, -0.40f, -1.55f,  1.55f, 1.15f,  1.55f, 174, 144,  88);
        mb_box(&b, -1.25f,  1.15f, -1.25f,  1.25f, 2.25f,  1.25f, 152, 122,  72);
        mb_box(&b, -0.88f,  2.25f, -0.88f,  0.88f, 3.15f,  0.88f, 184, 154,  92);
        mb_box(&b, -0.42f,  0.45f,  1.52f,  0.42f, 1.05f,  1.62f,  20,  16,  14); /* Dark hive mouth */
        g_mesh.wasp_hive = mb_finish(&b, 32.0f);
    }
    {
        /* Mossy Serpentine Underground Lamia Nest Vault Entrance! */
        mb_t b; mb_init(&b, 180, 260);
        mb_box(&b, -2.65f, -0.60f, -2.10f,  2.65f, 0.45f,  2.10f,  72,  92,  76); /* Mossy stone pad */
        mb_box(&b, -2.25f,  0.45f, -0.55f, -1.20f, 3.85f,  0.75f,  62, 122,  86); /* Jade serpent pillar L */
        mb_box(&b,  1.20f,  0.45f, -0.55f,  2.25f, 3.85f,  0.75f,  62, 122,  86); /* Jade serpent pillar R */
        mb_box(&b, -2.45f,  3.75f, -0.65f,  2.45f, 4.75f,  0.85f,  56, 112,  82); /* Carved serpent lintel */
        mb_box(&b, -0.68f,  4.75f, -0.45f,  0.68f, 5.75f,  0.45f,  46, 224, 118); /* Glowing emerald crest! */
        mb_box(&b, -1.20f,  0.40f, -1.20f,  1.20f, 3.75f,  0.35f,  10,  16,  14); /* Pitch-black cavern mouth */
        mb_box(&b, -2.15f,  0.45f,  1.45f, -1.45f, 1.95f,  2.15f,  46, 250, 112); /* Venom brazier L */
        mb_box(&b,  1.45f,  0.45f,  1.45f,  2.15f, 1.95f,  2.15f,  46, 250, 112); /* Venom brazier R */
        g_mesh.lamia_nest = mb_finish(&b, 36.0f);
    }
    /* 3 Ultra-Fast Textured Steampunk Brick & Brass Curved City Wall Arcs (replaces 48 wall props -> ~90% fewer tris!) */
    {
        static const float arc_spans[3] = { 38.0f, 122.0f, 160.0f };
        static const int   arc_segs[3]  = { 4, 10, 12 };
        const float R = 72.0f; /* Exact 36-tile radius of Round Clockwork City! */
        for (int ai = 0; ai < 3; ai++) {
            int ns = arc_segs[ai];
            float span_rad = arc_spans[ai] * (3.1415926f / 180.0f);
            float a0 = -0.5f * span_rad;
            float da = span_rad / (float)ns;
            mb_t b; mb_init(&b, ns * 16 + 32, ns * 14 + 32);
            const float rin = R - 1.35f, rout = R + 1.35f;
            const float y0 = -2.0f, y1 = 5.4f, y2 = 6.2f;
            for (int si = 0; si < ns; si++) {
                float t0 = a0 + da * (float)si;
                float t1 = a0 + da * (float)(si + 1);
                float c0 = cosf(t0), s0 = sinf(t0);
                float c1 = cosf(t1), s1 = sinf(t1);
                float xi0 = c0 * rin  - R, zi0 = s0 * rin;
                float xi1 = c1 * rin  - R, zi1 = s1 * rin;
                float xo0 = c0 * rout - R, zo0 = s0 * rout;
                float xo1 = c1 * rout - R, zo1 = s1 * rout;
                int bo0 = mb_v(&b, xo0, y0, zo0), bo1 = mb_v(&b, xo1, y0, zo1);
                int mo0 = mb_v(&b, xo0, y1, zo0), mo1 = mb_v(&b, xo1, y1, zo1);
                int to0 = mb_v(&b, xo0, y2, zo0), to1 = mb_v(&b, xo1, y2, zo1);
                int bi0 = mb_v(&b, xi0, y0, zi0), bi1 = mb_v(&b, xi1, y0, zi1);
                int mi0 = mb_v(&b, xi0, y1, zi0), mi1 = mb_v(&b, xi1, y1, zi1);
                int ti0 = mb_v(&b, xi0, y2, zi0), ti1 = mb_v(&b, xi1, y2, zi1);
                /* Outer & inner Steampunk Brick wall faces */
                mb_quad_t(&b, bo0, bo1, mo1, mo0, 146, 134, 122, TEX_SP_BRICK, 64, 48);
                mb_quad_t(&b, bi1, bi0, mi0, mi1, 132, 120, 110, TEX_SP_BRICK, 64, 48);
                /* Burnished Brass Crown Trim Band + Parapet Top! */
                mb_quad_t(&b, mo0, mo1, to1, to0, 218, 168,  66, TEX_SP_BRASS, 64, 16);
                mb_quad_t(&b, mi1, mi0, ti0, ti1, 204, 154,  58, TEX_SP_BRASS, 64, 16);
                mb_quad_t(&b, ti0, to0, to1, ti1, 138, 132, 122, TEX_STONE_WALL, 32, 32);
            }
            g_mesh.cw_wall_arc[ai] = mb_finish(&b, 156.0f);
        }
    }

    /* Bake Krivanek et al. (2003) 4-Angle 48x48 Binary-Cutout Tree Impostors directly via offscreen e3d! */
    if (!s_tree_imp_buf) {
        size_t npx = (size_t)SP_TREE_IMP_SPECIES * SP_TREE_IMP_ANGLES * SP_TREE_IMP_SZ * SP_TREE_IMP_SZ;
        s_tree_imp_buf = (uint16_t *)malloc(npx * sizeof(uint16_t));
    }
    if (s_tree_imp_buf) {
        e3d_t *baker = e3d_create(SP_TREE_IMP_SZ, SP_TREE_IMP_SZ, 1);
        if (baker) {
            sp_meshes_bind_textures(baker);
            e3d_params *bp = e3d_params_get(baker);
            bp->clear_rgb565 = 0xF81Fu; /* Magenta chroma key -> replaced with binary 0x0000 cutout! */
            bp->fog_density  = 0.0f;
            bp->fog_keep_bg  = true;
            bp->shadows      = false;
            bp->dither       = false;
            bp->dark_halo    = false;
            bp->ambient      = 0.46f;
            bp->diffuse      = 0.64f;
            bp->specular     = 0.04f;
            e3d_light *bl = e3d_light_get(baker);
            bl->pos[0] = -14.0f; bl->pos[1] = 18.0f; bl->pos[2] = -10.0f;
            bl->r = 255.0f; bl->g = 248.0f; bl->b = 232.0f;

            const e3d_mesh *src_m[SP_TREE_IMP_SPECIES] = {
                g_mesh.tree[0], g_mesh.pine[0], g_mesh.palm[0], g_mesh.cherry_tree[0], g_mesh.willow_tree[0]
            };
            const float dist = 16.0f;
            for (int sp = 0; sp < SP_TREE_IMP_SPECIES; sp++) {
                e3d_camera *bc = e3d_cam(baker);
                bc->pos[0] = -dist; bc->pos[1] = g_tree_imp_cy[sp]; bc->pos[2] = 0.0f;
                bc->heading = 0.0f; bc->pitch = 0.0f; bc->tilt = 0.0f;
                e3d_set_focal(baker, (float)SP_TREE_IMP_SZ * (dist / g_tree_imp_wh[sp]));
                for (int ai = 0; ai < SP_TREE_IMP_ANGLES; ai++) {
                    uint16_t *dst = s_tree_imp_buf + ((sp * SP_TREE_IMP_ANGLES + ai) * (SP_TREE_IMP_SZ * SP_TREE_IMP_SZ));
                    e3d_object o;
                    e3d_object_init(&o, src_m[sp]);
                    e3d_rotate(&o.m, 0.0f, (float)ai * 90.0f, 0.0f);
                    o.flags = E3D_NO_SHADOW;
                    e3d_begin(baker, dst, SP_TREE_IMP_SZ);
                    e3d_draw(baker, &o);
                    e3d_end(baker);
                    for (int pi = 0; pi < SP_TREE_IMP_SZ * SP_TREE_IMP_SZ; pi++) {
                        if (dst[pi] == 0xF81Fu) dst[pi] = 0x0000u;
                        else if (dst[pi] == 0x0000u) dst[pi] = 0x0821u;
                    }
                    memset(&g_tree_imp[sp][ai], 0, sizeof(e3d_sprite));
                    g_tree_imp[sp][ai].w = SP_TREE_IMP_SZ;
                    g_tree_imp[sp][ai].h = SP_TREE_IMP_SZ;
                    g_tree_imp[sp][ai].format = E3D_SPRITE_RGB565;
                    g_tree_imp[sp][ai].flags  = E3D_SPRITE_KEY;
                    g_tree_imp[sp][ai].key    = 0x0000u;
                    g_tree_imp[sp][ai].pixels = dst;
                }
            }
            e3d_destroy(baker);
        }
    }

    /* Bake RiLoD / Krivanek 4-Angle 64x64 Distant Clockwork Skyline Impostors (Clock Tower, Citadel, Guild, Boiler, Rocket!) */
    if (!s_sky_imp_buf) {
        size_t npx = (size_t)SP_SKY_IMP_COUNT * SP_SKY_IMP_ANGLES * SP_SKY_IMP_SZ * SP_SKY_IMP_SZ;
        s_sky_imp_buf = (uint16_t *)malloc(npx * sizeof(uint16_t));
    }
    if (s_sky_imp_buf) {
        e3d_t *sbaker = e3d_create(SP_SKY_IMP_SZ, SP_SKY_IMP_SZ, 1);
        if (sbaker) {
            sp_meshes_bind_textures(sbaker);
            e3d_params *bp = e3d_params_get(sbaker);
            bp->clear_rgb565 = 0xF81Fu;
            bp->fog_density  = 0.0f;
            bp->fog_keep_bg  = true;
            bp->shadows      = false;
            bp->dither       = false;
            bp->dark_halo    = false;
            bp->ambient      = 0.48f;
            bp->diffuse      = 0.62f;
            bp->specular     = 0.06f;
            e3d_light *bl = e3d_light_get(sbaker);
            bl->pos[0] = -24.0f; bl->pos[1] = 32.0f; bl->pos[2] = -18.0f;
            bl->r = 255.0f; bl->g = 248.0f; bl->b = 232.0f;

            const e3d_mesh *sky_m[SP_SKY_IMP_COUNT] = {
                g_mesh.sp_clock_tower, g_mesh.sp_castle_keep, g_mesh.sp_guild_hall,
                g_mesh.sp_boiler_tank, g_mesh.rocket_full
            };
            const float dist = 34.0f;
            for (int si = 0; si < SP_SKY_IMP_COUNT; si++) {
                e3d_camera *bc = e3d_cam(sbaker);
                bc->pos[0] = -dist; bc->pos[1] = g_sky_imp_cy[si]; bc->pos[2] = 0.0f;
                bc->heading = 0.0f; bc->pitch = 0.0f; bc->tilt = 0.0f;
                e3d_set_focal(sbaker, (float)SP_SKY_IMP_SZ * (dist / g_sky_imp_wh[si]));
                for (int ai = 0; ai < SP_SKY_IMP_ANGLES; ai++) {
                    uint16_t *dst = s_sky_imp_buf + ((si * SP_SKY_IMP_ANGLES + ai) * (SP_SKY_IMP_SZ * SP_SKY_IMP_SZ));
                    e3d_object o;
                    e3d_object_init(&o, sky_m[si]);
                    e3d_rotate(&o.m, 0.0f, (float)ai * 90.0f, 0.0f);
                    o.flags = E3D_NO_SHADOW;
                    e3d_begin(sbaker, dst, SP_SKY_IMP_SZ);
                    e3d_draw(sbaker, &o);
                    e3d_end(sbaker);
                    for (int pi = 0; pi < SP_SKY_IMP_SZ * SP_SKY_IMP_SZ; pi++) {
                        if (dst[pi] == 0xF81Fu) dst[pi] = 0x0000u;
                        else if (dst[pi] == 0x0000u) dst[pi] = 0x0821u;
                    }
                    memset(&g_sky_imp[si][ai], 0, sizeof(e3d_sprite));
                    g_sky_imp[si][ai].w = SP_SKY_IMP_SZ;
                    g_sky_imp[si][ai].h = SP_SKY_IMP_SZ;
                    g_sky_imp[si][ai].format = E3D_SPRITE_RGB565;
                    g_sky_imp[si][ai].flags  = E3D_SPRITE_KEY;
                    g_sky_imp[si][ai].key    = 0x0000u;
                    g_sky_imp[si][ai].pixels = dst;
                }
            }
            e3d_destroy(sbaker);
        }
    }

    /* Bake Mid-Distance 4-Angle 56x56 Town-House Impostors (Clockwork City & Town residential/shop rings >46m!) */
    if (!s_house_imp_buf) {
        size_t npx = (size_t)SP_HOUSE_IMP_COUNT * SP_HOUSE_IMP_ANGLES * SP_HOUSE_IMP_SZ * SP_HOUSE_IMP_SZ;
        s_house_imp_buf = (uint16_t *)malloc(npx * sizeof(uint16_t));
    }
    if (s_house_imp_buf) {
        e3d_t *hbaker = e3d_create(SP_HOUSE_IMP_SZ, SP_HOUSE_IMP_SZ, 1);
        if (hbaker) {
            sp_meshes_bind_textures(hbaker);
            e3d_params *bp = e3d_params_get(hbaker);
            bp->clear_rgb565 = 0xF81Fu;
            bp->fog_density  = 0.0f;
            bp->fog_keep_bg  = true;
            bp->shadows      = false;
            bp->dither       = false;
            bp->dark_halo    = false;
            bp->ambient      = 0.48f;
            bp->diffuse      = 0.62f;
            bp->specular     = 0.05f;
            e3d_light *bl = e3d_light_get(hbaker);
            bl->pos[0] = -20.0f; bl->pos[1] = 26.0f; bl->pos[2] = -14.0f;
            bl->r = 255.0f; bl->g = 248.0f; bl->b = 232.0f;

            const e3d_mesh *house_m[SP_HOUSE_IMP_COUNT] = {
                g_mesh.sp_cottage, g_mesh.sp_townhome, g_mesh.sp_house_coastal, g_mesh.sp_house_chalet,
                g_mesh.sp_inn_ext, g_mesh.sp_gen_shop, g_mesh.sp_coffee_shop,   g_mesh.sp_forge,
                g_mesh.cottage,    g_mesh.med_cottage, g_mesh.med_inn_ext,      g_mesh.med_townhome
            };
            const float dist = 24.0f;
            for (int hi = 0; hi < SP_HOUSE_IMP_COUNT; hi++) {
                if (!house_m[hi]) continue;
                e3d_camera *bc = e3d_cam(hbaker);
                bc->pos[0] = -dist; bc->pos[1] = g_house_imp_cy[hi]; bc->pos[2] = 0.0f;
                bc->heading = 0.0f; bc->pitch = 0.0f; bc->tilt = 0.0f;
                e3d_set_focal(hbaker, (float)SP_HOUSE_IMP_SZ * (dist / g_house_imp_wh[hi]));
                for (int ai = 0; ai < SP_HOUSE_IMP_ANGLES; ai++) {
                    uint16_t *dst = s_house_imp_buf + ((hi * SP_HOUSE_IMP_ANGLES + ai) * (SP_HOUSE_IMP_SZ * SP_HOUSE_IMP_SZ));
                    e3d_object o;
                    e3d_object_init(&o, house_m[hi]);
                    e3d_rotate(&o.m, 0.0f, (float)ai * 90.0f, 0.0f);
                    o.flags = E3D_NO_SHADOW;
                    e3d_begin(hbaker, dst, SP_HOUSE_IMP_SZ);
                    e3d_draw(hbaker, &o);
                    e3d_end(hbaker);
                    for (int pi = 0; pi < SP_HOUSE_IMP_SZ * SP_HOUSE_IMP_SZ; pi++) {
                        if (dst[pi] == 0xF81Fu) dst[pi] = 0x0000u;
                        else if (dst[pi] == 0x0000u) dst[pi] = 0x0821u;
                    }
                    memset(&g_house_imp[hi][ai], 0, sizeof(e3d_sprite));
                    g_house_imp[hi][ai].w = SP_HOUSE_IMP_SZ;
                    g_house_imp[hi][ai].h = SP_HOUSE_IMP_SZ;
                    g_house_imp[hi][ai].format = E3D_SPRITE_RGB565;
                    g_house_imp[hi][ai].flags  = E3D_SPRITE_KEY;
                    g_house_imp[hi][ai].key    = 0x0000u;
                    g_house_imp[hi][ai].pixels = dst;
                }
            }
            e3d_destroy(hbaker);
        }
    }
}

void sp_meshes_free(void) {
    e3d_mesh **ptrs = (e3d_mesh **)&g_mesh;
    int n = (int)(sizeof(g_mesh) / sizeof(e3d_mesh *));
    for (int i = 0; i < n; i++) {
        if (ptrs[i]) { e3d_mesh_free(ptrs[i]); ptrs[i] = NULL; }
    }
    if (s_tree_imp_buf)  { free(s_tree_imp_buf);  s_tree_imp_buf  = NULL; }
    if (s_sky_imp_buf)   { free(s_sky_imp_buf);   s_sky_imp_buf   = NULL; }
    if (s_house_imp_buf) { free(s_house_imp_buf); s_house_imp_buf = NULL; }
}
