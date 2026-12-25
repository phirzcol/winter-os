/*
 * sprawl_meshes.c — Procedural RGB565 textures & low-poly 3D mesh builders
 * Clean, self-contained public code with zero external asset dependencies.
 */
#include "sprawl_meshes.h"
#include "sprawl_types.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

sp_meshes_t g_mesh;

#define TEX_SZ 32
static uint16_t s_tex_bufs[32][TEX_SZ * TEX_SZ];

static uint32_t tex_hash(int x, int y, uint32_t seed) {
    uint32_t h = ((uint32_t)x * 374761393u + (uint32_t)y * 668265263u) ^ seed;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

const char *sp_theme_name(uint8_t theme_id) {
    static const char *names[6] = {
        "Cozy Sprawl (Tudor)",
        "Threeshells Port (Coastal)",
        "Clockwork Steamworks",
        "Elfwood Glade (Living)",
        "Northern Frosthold",
        "Sunstone Oasis (Desert)",
    };
    return (theme_id < 6) ? names[theme_id] : names[0];
}

/* Re-skin building walls, roofs, stonework, timber & regional roads/grass on the fly (0 FPS cost!) */
void sp_meshes_apply_theme(e3d_t *e, uint8_t theme_id) {
    if (theme_id >= 6) theme_id = 0;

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
        }
    }
    if (e) {
        for (int s = TEX_GRASS; s <= TEX_SLOT_LAST; s++) {
            e3d_set_texture(e, s, s_tex_bufs[s], TEX_SZ);
        }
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
        }
    }
    sp_meshes_apply_theme(e, 0);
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
 *        7=Mina(F), 8=Bram, 9=Rowan, 10=Tessa(F), 11=Kael, 12=Gideon */
static e3d_mesh *build_rpg_char(int style, bool swing_pose) {
    mb_t b; mb_init(&b, 540, 760);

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

    float sc_w = is_bulky ? 1.15f : (is_female ? 0.90f : 1.0f);
    float y_shoe = 0.18f, y_hip = 0.80f, y_shldr = 1.44f, y_head0 = 1.46f, hr = is_female ? 0.20f : 0.22f, y_head1 = y_head0 + 0.41f;
    uint32_t shoe = dim_rgb(sec, 58);

    /* 1. Legs / Flared Robe / Combat Stride */
    if (is_robe) {
        mb_box_rgb(&b, -0.17f, 0.0f, -0.21f, 0.19f, y_shoe, -0.05f, shoe);
        mb_box_rgb(&b, -0.17f, 0.0f,  0.05f, 0.19f, y_shoe,  0.21f, shoe);
        /* Chamfered flared skirt/robe tapering gracefully into the waist! */
        mb_taper_torso(&b, y_shoe - 0.01f, y_shoe + 0.12f, 0.34f, 0.36f, 0.32f, 0.34f, acc);
        mb_taper_torso(&b, y_shoe + 0.12f, y_hip + 0.06f,  0.32f, 0.34f, is_female ? 0.21f : 0.25f, is_female ? 0.24f : 0.27f, prim);
    } else {
        float lx = 0.13f * sc_w, lz0 = 0.05f * sc_w, lz1 = 0.21f * sc_w;
        float stride = (swing_pose && (style == 0 || style == 3 || style == 6)) ? 0.14f : 0.0f;
        /* Left leg steps forward during melee lunge/punch! */
        mb_box_rgb(&b, -lx + stride, 0.0f,   -lz1, lx + 0.06f + stride, y_shoe,       -lz0, shoe);
        mb_box_rgb(&b, -lx + stride*0.5f, y_shoe, -lz1, lx + stride*0.5f, y_hip + 0.06f, -lz0, sec);
        /* Right leg braces back */
        mb_box_rgb(&b, -lx - stride, 0.0f,    lz0, lx + 0.05f - stride, y_shoe,        lz1, shoe);
        mb_box_rgb(&b, -lx - stride*0.5f, y_shoe,  lz0, lx - stride*0.5f, y_hip + 0.06f,  lz1, sec);
        if (is_female) {
            /* Short flared tunic skirt over leggings for Ranger & Mina */
            mb_taper_torso(&b, y_hip - 0.16f, y_hip + 0.06f, 0.27f, 0.30f, 0.20f, 0.23f, prim);
        }
    }

    /* 2. Sculpted Chamfered Torso (V-Tapered Athletic Male vs Hourglass + Defined Chest Female!) */
    float tx = (is_female ? 0.21f : 0.24f) * sc_w;
    float tz = (is_female ? 0.26f : 0.30f) * sc_w;
    if (is_female) {
        /* Tapered waist (0.18x0.21) widening softly into upper torso (0.21x0.26) */
        mb_taper_torso(&b, y_hip + 0.02f, y_hip + 0.32f, 0.18f, 0.21f, 0.20f, 0.24f, prim);
        mb_taper_torso(&b, y_hip + 0.32f, y_shldr,       0.20f, 0.24f, 0.21f, 0.26f, prim);
        /* Defined beveled anatomical chest contour facing +X (softened corners, cohesive shading!) */
        mb_chamfer_box_t(&b, 0.14f, y_hip + 0.30f, -0.20f, 0.29f, y_hip + 0.50f, 0.20f, 0.06f,
                         (int)((dim_rgb(prim, 106) >> 16) & 255), (int)((dim_rgb(prim, 106) >> 8) & 255), (int)(dim_rgb(prim, 106) & 255),
                         0, 64, 64, false);
        /* Fitted waist sash + buckle */
        mb_taper_torso(&b, y_hip, y_hip + 0.09f, 0.20f, 0.23f, 0.19f, 0.22f, acc);
    } else {
        /* Athletic V-tapered male torso (narrow waist widening to broad chest & shoulders!) */
        uint32_t torso_col = (style == 6) ? skin : prim; /* Boxer shows athletic bare/wrapped upper chest or singlet */
        mb_taper_torso(&b, y_hip + 0.02f, y_shldr, tx * 0.84f, tz * 0.80f, tx * 1.06f, tz * 1.06f, torso_col);
        if (style == 6) {
            /* Boxer athletic tank-strap & championship gold belt! */
            mb_taper_torso(&b, y_hip + 0.08f, y_shldr - 0.02f, tx * 0.88f, tz * 0.65f, tx * 1.08f, tz * 0.72f, prim);
            mb_taper_torso(&b, y_hip - 0.02f, y_hip + 0.12f,   tx * 0.90f, tz * 0.86f, tx * 0.92f, tz * 0.88f, acc);
        } else {
            mb_taper_torso(&b, y_hip, y_hip + 0.10f, tx * 0.88f, tz * 0.85f, tx * 0.90f, tz * 0.87f, acc);
        }
        /* Sculpted pectoral / chestplate bevel on front +X */
        mb_chamfer_box_t(&b, tx * 0.85f, y_hip + 0.34f, -tz * 0.78f, tx * 1.12f, y_shldr - 0.04f, tz * 0.78f, 0.05f,
                         (int)((dim_rgb(torso_col, 106) >> 16) & 255), (int)((dim_rgb(torso_col, 106) >> 8) & 255), (int)(dim_rgb(torso_col, 106) & 255),
                         0, 64, 64, false);
    }
    mb_box_rgb(&b, tx - 0.01f, y_hip + 0.01f, -0.07f, tx + 0.06f, y_hip + 0.11f, 0.07f, 0xF8DC68); /* belt buckle */

    if (style == 0) { /* Fighter crimson battle cape + beveled shoulder pauldrons */
        mb_box_rgb(&b, -tx - 0.14f, 0.36f, -tz - 0.04f, -tx, y_shldr, tz + 0.04f, acc);
        mb_chamfer_box_t(&b, -0.18f, y_shldr - 0.12f, -tz - 0.14f, 0.18f, y_shldr + 0.06f, -tz + 0.02f, 0.05f, 178, 186, 202, 0, 64, 64, false);
        mb_chamfer_box_t(&b, -0.18f, y_shldr - 0.12f,  tz - 0.02f, 0.18f, y_shldr + 0.06f,  tz + 0.14f, 0.05f, 178, 186, 202, 0, 64, 64, false);
    } else if (style == 1) { /* Archmage sapphire brooch & gold pauldrons */
        mb_box_rgb(&b, tx - 0.01f, y_shldr - 0.24f, -0.09f, tx + 0.08f, y_shldr - 0.08f, 0.09f, 0x52C2F6);
        mb_chamfer_box_t(&b, -0.20f, y_shldr - 0.10f, -tz - 0.14f, 0.20f, y_shldr + 0.05f, -tz + 0.02f, 0.05f, 232, 184, 56, 0, 64, 64, false);
        mb_chamfer_box_t(&b, -0.20f, y_shldr - 0.10f,  tz - 0.02f, 0.20f, y_shldr + 0.05f,  tz + 0.14f, 0.05f, 232, 184, 56, 0, 64, 64, false);
    } else if (style == 2) { /* Priestess golden stole */
        mb_box_rgb(&b, tx + 0.05f, y_shoe + 0.16f, -0.13f, tx + 0.10f, y_shldr - 0.04f, -0.05f, acc);
        mb_box_rgb(&b, tx + 0.05f, y_shoe + 0.16f,  0.05f, tx + 0.10f, y_shldr - 0.04f,  0.13f, acc);
    } else if (style == 7) { /* Mina white barista apron */
        mb_box_rgb(&b, tx + 0.04f, 0.34f, -tz + 0.04f, tx + 0.10f, y_shldr - 0.18f, tz - 0.04f, 0xF4F0E4);
    } else if (style == 8 || style == 12) { /* Bram / Gideon vest */
        mb_box_rgb(&b, -tx - 0.02f, y_hip + 0.06f, -tz - 0.02f, tx + 0.05f, y_shldr - 0.02f, -0.07f, 0x6E4424);
        mb_box_rgb(&b, -tx - 0.02f, y_hip + 0.06f,  0.07f,      tx + 0.05f, y_shldr - 0.02f,  tz + 0.02f, 0x6E4424);
    }

    /* 3. Dynamic Arms & Hand-to-Hand / Weapon Combat Poses! */
    float aw = is_bulky ? 0.15f : (is_female ? 0.10f : 0.12f);
    uint32_t arm_col = (style == 6) ? skin : dim_rgb(prim, 92);
    if (style == 6) {
        /* BOXER: Raised boxing guard idle -> Explosive twisting right-cross punch + gold impact burst! */
        uint32_t glove = 0xD82E36; /* Classic crimson taped boxing gloves! */
        if (swing_pose) {
            /* Left hand tucked tight at chin guard */
            mb_box_rgb(&b, 0.06f, y_hip + 0.28f, -tz - aw, 0.34f, y_shldr - 0.04f, -tz, arm_col);
            mb_chamfer_box_t(&b, 0.28f, y_hip + 0.34f, -tz - aw - 0.03f, 0.52f, y_hip + 0.56f, -tz + 0.03f, 0.05f, 216, 46, 54, 0, 64, 64, false);
            /* Right arm fully extended straight cross punch + golden knockback burst! */
            mb_box_rgb(&b, 0.08f, y_hip + 0.34f, tz - 0.04f, 0.78f, y_hip + 0.52f, tz + aw, arm_col);
            mb_chamfer_box_t(&b, 0.76f, y_hip + 0.30f, tz - 0.08f, 1.06f, y_hip + 0.56f, tz + aw + 0.06f, 0.06f, 216, 46, 54, 0, 64, 64, false);
            mb_cone_t(&b, 1.18f, y_hip + 0.24f, tz + 0.02f, 0.24f, y_hip + 0.62f, 6, 255, 224, 72, 0); /* Impact star! */
        } else {
            /* Classic bobbing twin-fists-up boxing guard! */
            mb_box_rgb(&b, 0.04f, y_hip + 0.22f, -tz - aw, 0.34f, y_shldr - 0.06f, -tz, arm_col);
            mb_chamfer_box_t(&b, 0.30f, y_hip + 0.32f, -tz - aw - 0.02f, 0.54f, y_hip + 0.54f, -tz + 0.02f, 0.05f, 216, 46, 54, 0, 64, 64, false);
            mb_box_rgb(&b, 0.08f, y_hip + 0.24f,  tz,      0.40f, y_shldr - 0.06f,  tz + aw, arm_col);
            mb_chamfer_box_t(&b, 0.36f, y_hip + 0.34f,  tz - 0.02f,      0.60f, y_hip + 0.56f,  tz + aw + 0.02f, 0.05f, 216, 46, 54, 0, 64, 64, false);
        }
        (void)glove;
    } else if (style == 5 && swing_pose) {
        /* RANGER: True Archer Draw Pose (left arm extended holding bow, right elbow pulled back to cheek!) */
        mb_box_rgb(&b, 0.12f, y_hip + 0.36f, -tz - aw, 0.66f, y_hip + 0.50f, -tz + 0.02f, arm_col);
        mb_box_rgb(&b, -0.14f, y_hip + 0.36f, tz,      0.22f, y_hip + 0.50f,  tz + aw, arm_col);
    } else if (style == 1 && swing_pose) {
        /* ARCHMAGE: Both arms thrust forward channeling staff + arcane blast! */
        mb_box_rgb(&b, 0.10f, y_hip + 0.34f, -tz - aw, 0.60f, y_hip + 0.50f, -tz, arm_col);
        mb_box_rgb(&b, 0.10f, y_hip + 0.34f,  tz,      0.60f, y_hip + 0.50f,  tz + aw, arm_col);
    } else if (style == 2 && swing_pose) {
        /* PRIESTESS: Raised blessing arm + forward smite cross! */
        mb_box_rgb(&b, 0.06f, y_hip + 0.44f, -tz - aw, 0.36f, y_shldr + 0.22f, -tz, arm_col);
        mb_box_rgb(&b, 0.10f, y_hip + 0.36f,  tz,      0.56f, y_hip + 0.52f,    tz + aw, arm_col);
    } else {
        mb_box_rgb(&b, -0.12f, y_hip + 0.14f, -tz - aw, 0.14f, y_shldr - 0.04f, -tz, arm_col);
        mb_box_rgb(&b, -0.12f, y_hip,         -tz - aw, 0.16f, y_hip + 0.16f,   -tz, skin);
        if (swing_pose) {
            mb_box_rgb(&b, 0.10f, y_hip + 0.32f, tz - 0.04f, 0.64f, y_hip + 0.54f, tz + aw, arm_col);
        } else {
            mb_box_rgb(&b, -0.12f, y_hip + 0.14f, tz, 0.16f, y_shldr - 0.04f, tz + aw, arm_col);
            mb_box_rgb(&b, -0.12f, y_hip,         tz, 0.18f, y_hip + 0.16f,   tz + aw, skin);
        }
    }

    /* 4. Chamfered Soft-Edge Head + Eyes facing +X */
    mb_chamfer_box_t(&b, -hr, y_head0, -hr, hr, y_head1, hr, 0.06f,
                     (int)((skin >> 16) & 255), (int)((skin >> 8) & 255), (int)(skin & 255), 0, 64, 64, false);
    mb_box_rgb(&b, hr - 0.01f, y_head0 + 0.15f, -0.11f, hr + 0.04f, y_head0 + 0.24f, -0.04f, 0x1E1826);
    mb_box_rgb(&b, hr - 0.01f, y_head0 + 0.15f,  0.04f, hr + 0.04f, y_head0 + 0.24f,  0.11f, 0x1E1826);

    /* 5. Class Headgear / Hair (Polygonal Hats & Styled Hair!) */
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
    } else if (style == 5) { /* Ranger chamfered forest hood + hair */
        mb_chamfer_box_t(&b, -hr - 0.06f, y_head0 - 0.02f, -hr - 0.06f, hr + 0.04f, y_head1 + 0.10f, hr + 0.06f, 0.06f,
                         (int)((prim >> 16) & 255), (int)((prim >> 8) & 255), (int)(prim & 255), 0, 64, 64, false);
        mb_cone_t(&b, -0.16f, y_head1 + 0.04f, 0.0f, 0.20f, y_head1 + 0.26f, 6, 44, 102, 58, 0);
    } else if (style == 4) { /* Gadgeteer brass goggles + hair */
        mb_chamfer_box_t(&b, -hr - 0.03f, y_head1 - 0.06f, -hr - 0.03f, hr + 0.03f, y_head1 + 0.08f, hr + 0.03f, 0.05f,
                         (int)((hair >> 16) & 255), (int)((hair >> 8) & 255), (int)(hair & 255), 0, 64, 64, false);
        mb_box_rgb(&b, hr - 0.02f,  y_head1 - 0.10f, -0.16f, hr + 0.08f, y_head1 + 0.03f, -0.02f, acc);
        mb_box_rgb(&b, hr - 0.02f,  y_head1 - 0.10f,  0.02f, hr + 0.08f, y_head1 + 0.03f,  0.16f, acc);
        mb_box_rgb(&b, hr + 0.06f,  y_head1 - 0.08f, -0.13f, hr + 0.10f, y_head1,         -0.05f, 0x70E0FF);
        mb_box_rgb(&b, hr + 0.06f,  y_head1 - 0.08f,  0.05f, hr + 0.10f, y_head1,          0.13f, 0x70E0FF);
    } else if (style == 6) { /* Boxer crimson martial headband + hair */
        mb_chamfer_box_t(&b, -hr - 0.03f, y_head1 - 0.08f, -hr - 0.03f, hr + 0.03f, y_head1 + 0.07f, hr + 0.03f, 0.05f,
                         (int)((hair >> 16) & 255), (int)((hair >> 8) & 255), (int)(hair & 255), 0, 64, 64, false);
        mb_chamfer_box_t(&b, -hr - 0.05f, y_head1 - 0.12f, -hr - 0.05f, hr + 0.05f, y_head1 - 0.02f, hr + 0.05f, 0.04f,
                         216, 46, 54, 0, 64, 64, false);
        mb_box_rgb(&b, -hr - 0.24f, y_head1 - 0.24f, -0.08f, -hr - 0.04f, y_head1 - 0.04f, 0.08f, 0xD82E36); /* headband tails */
    } else {
        mb_chamfer_box_t(&b, -hr - 0.03f, y_head1 - 0.08f, -hr - 0.03f, hr + 0.03f, y_head1 + 0.07f, hr + 0.03f, 0.05f,
                         (int)((hair >> 16) & 255), (int)((hair >> 8) & 255), (int)(hair & 255), 0, 64, 64, false);
        mb_box_rgb(&b, -hr - 0.04f, y_head0 + 0.02f, -hr - 0.03f, 0.04f, y_head1, hr + 0.03f, hair);
        if (is_female && style != 10) { /* Long flowing hair / ponytail for Priestess & Mina */
            mb_box_rgb(&b, -hr - 0.22f, y_head0 - 0.22f, -0.11f, -hr - 0.04f, y_head0 + 0.22f, 0.11f, hair);
        } else if (style == 8 || style == 9) { /* Cap with front visor */
            mb_box_rgb(&b, -hr - 0.04f, y_head1 - 0.02f, -hr - 0.04f, hr + 0.04f, y_head1 + 0.14f, hr + 0.04f, acc);
            mb_box_rgb(&b,  hr - 0.02f, y_head1 - 0.02f, -hr,         hr + 0.24f, y_head1 + 0.04f, hr, dim_rgb(acc, 84));
        }
    }

    /* 6. Signature Class Weapons, Sweeping Slash Arcs & Props! */
    if (style == 0) { /* Fighter Greatsword + Sweeping Slash Arc! */
        if (swing_pose) {
            mb_box_rgb(&b, 0.52f, 1.08f, -0.10f, 1.78f, 1.24f, 0.08f, 0xE6EEF8);
            mb_box_rgb(&b, 0.44f, 0.94f, -0.20f, 0.56f, 1.34f, 0.26f, acc);
            mb_box_rgb(&b, 1.22f, 1.06f, -0.58f, 1.72f, 1.24f, -0.06f, 0xB8E4FF); /* bright slash trail! */
        } else {
            mb_box_rgb(&b, 0.14f, 0.78f, tz + 0.12f, 0.28f, 1.02f, tz + 0.26f, 0x724C2E);
            mb_box_rgb(&b, 0.15f, 1.02f, tz + 0.14f, 0.27f, 2.22f, tz + 0.24f, 0xD6DEE8);
        }
    } else if (style == 1) { /* Archmage Faceted Arcane Crystal Staff */
        if (swing_pose) {
            mb_box_rgb(&b, 0.40f, 1.08f, 0.16f, 1.68f, 1.18f, 0.26f, 0x6E4C2E);
            mb_cone_t(&b, 1.82f, 1.00f, 0.21f, 0.22f, 1.40f, 6, 104, 232, 255, 0);
        } else {
            mb_box_rgb(&b, 0.16f, 0.10f, tz + 0.14f, 0.25f, 2.02f, tz + 0.23f, 0x6E4C2E);
            mb_box_rgb(&b, 0.12f, 2.00f, tz + 0.10f, 0.29f, 2.12f, tz + 0.27f, acc);
            mb_cone_t(&b, 0.20f, 2.12f, tz + 0.18f, 0.16f, 2.48f, 6, 104, 232, 255, 0);
        }
    } else if (style == 2) { /* Priestess Wooden Cross Staff + Radiant Halo */
        if (swing_pose) {
            mb_box_rgb(&b, 0.42f, 1.08f, 0.16f, 1.65f, 1.20f, 0.28f, 0x724A2C);
            mb_box_rgb(&b, 1.32f, 0.88f, 0.14f, 1.46f, 1.42f, 0.30f, acc);
            mb_cone_t(&b, 1.62f, 1.02f, 0.22f, 0.24f, 1.38f, 6, 255, 232, 112, 0);
        } else {
            mb_box_rgb(&b, 0.14f, 0.08f, tz + 0.12f, 0.26f, 2.24f, tz + 0.24f, 0x6C482A);
            mb_box_rgb(&b, 0.14f, 1.68f, tz - 0.18f, 0.26f, 1.84f, tz + 0.54f, 0x6C482A);
            mb_box_rgb(&b, 0.12f, 1.70f, tz + 0.14f, 0.28f, 1.82f, tz + 0.22f, acc);
        }
    } else if (style == 3) { /* Paladin Broadsword + Chamfered Kite Shield */
        float sx = swing_pose ? 0.28f : 0.0f;
        mb_chamfer_box_t(&b, -0.16f + sx, 0.62f, -tz - aw - 0.08f, 0.28f + sx, 1.48f, -tz - aw + 0.04f, 0.05f, 59, 102, 168, 0, 64, 64, false);
        mb_box_rgb(&b, -0.10f + sx, 0.76f, -tz - aw - 0.11f, 0.20f + sx, 1.34f, -tz - aw - 0.06f, acc);
        if (swing_pose) {
            mb_box_rgb(&b, 0.50f, 1.04f, -0.06f, 1.62f, 1.20f, 0.08f, 0xE2E8F4);
            mb_box_rgb(&b, 0.44f, 0.94f, -0.16f, 0.54f, 1.30f, 0.22f, acc);
        } else {
            mb_box_rgb(&b, 0.16f, 0.72f, tz + 0.16f, 0.26f, 0.96f, tz + 0.26f, acc);
            mb_box_rgb(&b, 0.17f, 0.96f, tz + 0.17f, 0.25f, 2.02f, tz + 0.25f, 0xDCE2EC);
        }
    } else if (style == 4) { /* Gadgeteer Octagonal Brass Pack + Steampunk Wrench */
        mb_chamfer_box_t(&b, -tx - 0.28f, y_hip + 0.08f, -0.26f, -tx, y_shldr + 0.06f, 0.26f, 0.06f, 134, 92, 54, 0, 64, 64, false);
        mb_prism_t(&b, -tx - 0.28f, y_shldr - 0.10f, 0.0f, 0.13f, 0.13f, y_shldr + 0.22f, 6, 216, 154, 52, 0, 64, 64, false, false);
        if (swing_pose) {
            mb_box_rgb(&b, 0.44f, 1.06f, 0.14f, 1.50f, 1.20f, 0.28f, 0x98A2AE);
            mb_box_rgb(&b, 1.40f, 0.96f, 0.08f, 1.68f, 1.30f, 0.34f, 0xFFE278); /* spark blast! */
        } else {
            mb_box_rgb(&b, 0.14f, 0.34f, tz + 0.14f, 0.26f, 1.72f, tz + 0.26f, 0x8C949E);
            mb_box_rgb(&b, 0.06f, 1.68f, tz + 0.08f, 0.36f, 1.98f, tz + 0.32f, 0xA8B0BA);
        }
    } else if (style == 5) { /* Ranger Quiver + Curved Bow + Nocked Arrow on Draw! */
        mb_prism_t(&b, -tx - 0.14f, y_hip + 0.18f, 0.0f, 0.11f, 0.13f, y_shldr + 0.16f, 6, 122, 78, 44, 0, 64, 64, false, false);
        if (swing_pose) {
            mb_box_rgb(&b, 0.62f, 0.72f, -tz - aw - 0.02f, 0.74f, 1.74f, -tz - aw + 0.10f, 0x9A6838); /* Bow held forward */
            mb_box_rgb(&b, 0.12f, 1.22f, -tz - aw + 0.01f, 1.12f, 1.30f, -tz - aw + 0.09f, 0xE6EEF8); /* Nocked arrow! */
        } else {
            mb_box_rgb(&b, 0.24f, 0.62f, -tz - aw - 0.04f, 0.36f, 1.78f, -tz - aw + 0.08f, 0x9A6838);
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
    /* Warm lit windows */
    mb_box(&b, -hw + 0.6f, 1.2f, hd, -hw + 1.8f, 2.2f, hd + 0.12f, 252, 228, 138);
    mb_box(&b,  hw - 1.8f, 1.2f, hd,  hw - 0.6f, 2.2f, hd + 0.12f, 252, 228, 138);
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

    /* Characters: 7 Fantasy Hero Classes (incl. Boxer!) + 6 Named Island NPCs */
    for (int i = 0; i < 7; i++) {
        g_mesh.hero_cls[i]   = build_rpg_char(i, false);
        g_mesh.hero_swing[i] = build_rpg_char(i, true);
    }
    for (int i = 0; i < 6; i++) {
        g_mesh.npc_cls[i]    = build_rpg_char(7 + i, false);
    }

    /* Village Buildings (Richly Textured Plaster, Shingles, Barn Wood & Marble!) */
    g_mesh.coffee_shop = build_building(6.4f, 3.4f, 5.2f, TEX_PLASTER_CREAM, TEX_ROOF_BROWN, 214, 184, 146, 118, 68, 42, true, true);
    g_mesh.gen_shop    = build_building(6.4f, 3.4f, 5.2f, TEX_PLASTER_CREAM, TEX_ROOF_BLUE,  198, 188, 166, 56, 114, 158, true, false);
    g_mesh.inn_ext     = build_building(8.0f, 4.4f, 6.2f, TEX_PLASTER_CREAM, TEX_ROOF_RED,   206, 174, 138, 152, 58, 48, false, true);
    g_mesh.barn        = build_building(6.4f, 3.8f, 5.4f, TEX_BARN_RED,      TEX_ROOF_BROWN, 168, 56, 48, 92, 74, 62, false, false);
    g_mesh.shed        = build_building(3.8f, 2.6f, 3.4f, TEX_TIMBER_WALL,   TEX_ROOF_BROWN, 148, 108, 68, 102, 78, 52, false, false);
    g_mesh.cottage     = build_building(5.2f, 3.0f, 4.6f, TEX_PLASTER_CREAM, TEX_ROOF_GREEN, 214, 208, 194, 74, 118, 86, false, true);

    /* Tall 2-Story Townhome (Textured Stone Base + Half-Timber Plaster + Shingle Roof!) */
    {
        mb_t b; mb_init(&b, 220, 300);
        mb_box_t(&b, -3.1f, 0.0f, -2.7f, 3.1f, 0.35f, 2.7f, 114, 112, 108, TEX_STONE_WALL, 128, 32, true);
        mb_box_t(&b, -2.9f, 0.35f, -2.5f, 2.9f, 3.1f, 2.5f, 212, 198, 174, TEX_PLASTER_CREAM, 128, 64, true);
        mb_box_t(&b, -3.1f, 3.0f, -2.65f, 3.1f, 3.25f, 2.65f, 112, 78, 48, TEX_TIMBER_WALL, 128, 16, false);
        mb_box_t(&b, -2.85f, 3.25f, -2.45f, 2.85f, 5.65f, 2.45f, 224, 214, 196, TEX_PLASTER_CREAM, 128, 64, true);
        mb_roof_t(&b, -3.25f, 5.60f, -2.85f, 3.25f, 7.65f, 2.85f, 138, 72, 54, TEX_ROOF_RED);
        mb_box_t(&b, -0.7f, 0.35f, 2.5f, 0.7f, 2.25f, 2.64f, 88, 56, 32, TEX_WOOD_FLOOR, 64, 64, true);
        mb_box(&b, -2.2f, 1.2f, 2.5f, -1.2f, 2.1f, 2.62f, 252, 228, 140);
        mb_box(&b,  1.2f, 1.2f, 2.5f,  2.2f, 2.1f, 2.62f, 252, 228, 140);
        mb_box(&b, -2.1f, 3.9f, 2.45f, -0.9f, 4.9f, 2.58f, 252, 228, 140);
        mb_box(&b,  0.9f, 3.9f, 2.45f,  2.1f, 4.9f, 2.58f, 252, 228, 140);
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
        mb_box_t(&b, -1.5f, 1.1f, -1.1f, 1.5f, 2.5f, -0.85f, 188, 144, 88, TEX_WOOD_FLOOR, 64, 64, false);
        mb_box(&b, -1.2f, 1.4f, -0.85f, -0.4f, 2.2f, -0.78f, 244, 236, 208);
        mb_box(&b, -0.2f, 1.5f, -0.85f,  0.5f, 2.3f, -0.78f, 250, 224, 138);
        mb_box(&b,  0.6f, 1.3f, -0.85f,  1.3f, 2.1f, -0.78f, 220, 242, 255);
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

    /* Polygonal Glowing Street Lantern (6-sided!), Octagonal Campfire Brazier & Faceted Crystal Lamp! */
    {
        mb_t b; mb_init(&b, 120, 160);
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 0.28f, 0.22f, 0.28f, 6, 64, 64, 74, TEX_STONE_WALL, 32, 32, true, false);
        mb_prism_t(&b, 0.0f, 0.28f, 0.0f, 0.14f, 0.11f, 2.75f, 6, 72, 68, 76, 0, 32, 64, true, true);
        mb_prism_t(&b, 0.0f, 2.75f, 0.0f, 0.26f, 0.32f, 3.35f, 6, 255, 224, 118, 0, 32, 32, false, false);
        mb_cone_t(&b,  0.0f, 3.35f, 0.0f, 0.42f, 3.74f, 6, 62, 60, 68, 0);
        g_mesh.lantern = mb_finish(&b, 25.0f);
    }
    {
        mb_t b; mb_init(&b, 180, 250);
        /* 8-sided Stone Firepit Ring + Charred Ember Bed + 3 Crossed Logs + 3 Layered Flickering Flame Tongues! */
        mb_prism_t(&b, 0.0f, 0.0f,  0.0f, 1.02f, 0.94f, 0.28f, 8, 118, 114, 116, TEX_STONE_WALL, 48, 24, true, false);
        /* Dark ash & glowing red-orange coal bed inside hearth */
        mb_prism_t(&b, 0.0f, 0.22f, 0.0f, 0.72f, 0.66f, 0.30f, 8,  52,  26,  18, 0, 32, 32, true, false);
        mb_box(&b, -0.34f, 0.26f, -0.26f,  0.34f, 0.36f,  0.26f, 224,  72,  24);
        /* 3 Crossed rustic firewood logs sticking out of the coals */
        mb_box_t(&b, -0.76f, 0.28f, -0.14f,  0.76f, 0.46f,  0.14f, 102, 62, 34, TEX_BARK, 64, 32, false);
        mb_box_t(&b, -0.14f, 0.30f, -0.76f,  0.14f, 0.48f,  0.76f,  92, 54, 30, TEX_BARK, 64, 32, false);
        mb_box_t(&b, -0.56f, 0.34f, -0.52f,  0.52f, 0.50f, -0.24f,  84, 48, 26, TEX_BARK, 64, 32, false);
        /* 3 Staggered low flickering flame tongues (replaces single tall cone!) */
        mb_cone_t(&b,  0.02f, 0.40f,  0.00f, 0.32f, 1.04f, 5, 255, 132,  32, 0);
        mb_cone_t(&b, -0.22f, 0.38f,  0.16f, 0.22f, 0.80f, 5, 255, 186,  52, 0);
        mb_cone_t(&b,  0.24f, 0.38f, -0.14f, 0.20f, 0.72f, 5, 255, 228,  92, 0);
        g_mesh.campfire = mb_finish(&b, 25.0f);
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

    /* 4-Side Asymmetrical Trees (Oak, Pine, Palm, Cherry, Willow) — Rotating 0/90/180/270 creates 4 distinct silhouettes per mesh! */
    {
        /* OAK TREE: leaning 2-part trunk + side branch stub + exposed root + 3 staggered uneven canopy lobes */
        mb_t b; mb_init(&b, 220, 320);
        mb_prism_t(&b, 0.0f,  0.0f,  0.0f,  0.40f, 0.28f, 1.35f, 6, 114, 74, 42, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, 0.14f, 1.25f,-0.08f, 0.28f, 0.20f, 2.55f, 6, 122, 82, 46, TEX_BARK, 32, 64, true, true);
        /* Exposed root knee (-Z) & visible side limb (+X) */
        mb_box_t(&b, -0.18f, 0.0f, -0.78f,  0.16f, 0.34f, -0.22f, 102, 66, 36, TEX_BARK, 32, 32, true);
        mb_box_t(&b,  0.18f, 1.68f,-0.16f,  0.98f, 2.02f,  0.14f, 112, 74, 42, TEX_BARK, 32, 32, false);
        /* Primary mid canopy shifted slightly (-X, +Z) */
        mb_chamfer_box_t(&b, -1.58f, 2.08f, -1.24f,  1.28f, 3.58f, 1.56f, 0.46f, 54, 132, 56, TEX_LEAVES, 96, 64, false);
        /* High domed crown peak offset to (+X, -Z) */
        mb_chamfer_box_t(&b, -0.58f, 3.18f, -1.26f,  1.38f, 4.72f, 0.68f, 0.36f, 74, 158, 70, TEX_LEAVES, 64, 64, true);
        /* Low overhanging bough lobe jutting out (-X, +Z) */
        mb_chamfer_box_t(&b, -1.82f, 1.72f, -0.12f, -0.32f, 2.94f, 1.48f, 0.32f, 46, 118, 52, TEX_LEAVES, 64, 64, false);
        g_mesh.tree = mb_finish(&b, 28.0f);
    }
    {
        /* PINE TREE: wind-sculpted offset tiers + leaning spire + low asymmetrical side bough */
        mb_t b; mb_init(&b, 180, 260);
        mb_prism_t(&b, 0.0f,  0.0f,  0.0f, 0.32f, 0.22f, 1.55f, 6, 102, 66, 36, TEX_BARK, 32, 64, true, true);
        mb_box_t(&b, -0.14f, 0.0f, 0.20f, 0.16f, 0.32f, 0.64f, 92, 58, 32, TEX_BARK, 32, 32, true);
        mb_cone_t(&b, -0.18f, 1.05f,  0.14f, 1.72f, 3.18f, 6, 36,  96, 54, TEX_PINE_NEEDLES);
        mb_cone_t(&b,  0.18f, 2.28f, -0.12f, 1.32f, 4.48f, 6, 48, 116, 66, TEX_PINE_NEEDLES);
        mb_cone_t(&b,  0.34f, 3.48f,  0.18f, 0.88f, 5.72f, 6, 64, 138, 80, TEX_PINE_NEEDLES);
        /* Low overhanging alpine bough on (-X, -Z) side */
        mb_cone_t(&b, -0.86f, 1.42f, -0.48f, 0.86f, 2.86f, 6, 42, 108, 60, TEX_PINE_NEEDLES);
        g_mesh.pine = mb_finish(&b, 25.0f);
    }
    {
        /* PALM TREE: sweeping curved trunk + 4 uneven-length staggered fronds + coconut cluster on +X/+Z side */
        mb_t b; mb_init(&b, 200, 280);
        mb_prism_t(&b, 0.00f, 0.0f, 0.00f, 0.30f, 0.24f, 1.65f, 6, 138, 98, 56, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, 0.20f, 1.55f, 0.08f, 0.24f, 0.19f, 3.25f, 6, 148, 108, 64, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, 0.48f, 3.15f, 0.16f, 0.19f, 0.15f, 4.72f, 6, 138, 98, 56, TEX_BARK, 32, 64, true, false);
        /* 4 Distinctly Uneven Fronds (long drooping +X, high arched -Z, medium +Z, short perked -X) */
        mb_box_t(&b,  0.35f, 4.55f, -0.22f,  2.75f, 4.86f,  0.54f, 64, 158, 60, TEX_LEAVES, 128, 32, false);
        mb_box_t(&b,  2.25f, 4.10f, -0.14f,  2.98f, 4.62f,  0.46f, 56, 146, 54, TEX_LEAVES, 64, 32, false);
        mb_box_t(&b,  0.16f, 4.74f, -2.35f,  0.84f, 5.08f,  0.32f, 78, 174, 68, TEX_LEAVES, 32, 128, false);
        mb_box_t(&b,  0.12f, 4.48f,  0.04f,  0.80f, 4.80f,  2.15f, 70, 166, 62, TEX_LEAVES, 32, 96, false);
        mb_box_t(&b, -1.48f, 4.64f, -0.20f,  0.56f, 4.94f,  0.48f, 82, 178, 72, TEX_LEAVES, 96, 32, false);
        /* Pair of coconuts tucked asymmetrically under (+X, +Z) crown */
        mb_box(&b, 0.56f, 4.28f, 0.24f, 0.84f, 4.56f, 0.52f, 108, 70, 38);
        mb_box(&b, 0.28f, 4.24f, 0.34f, 0.54f, 4.50f, 0.60f, 96, 60, 32);
        g_mesh.palm = mb_finish(&b, 25.0f);
    }
    {
        /* CHERRY BLOSSOM / SAKURA: gnarled leaning trunk + bonsai side branch + 3 uneven pink blossom clouds */
        mb_t b; mb_init(&b, 220, 320);
        mb_prism_t(&b,  0.00f, 0.0f,  0.00f, 0.38f, 0.28f, 1.30f, 6, 86, 56, 46, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, -0.18f, 1.20f, 0.14f, 0.26f, 0.18f, 2.48f, 6, 92, 62, 50, TEX_BARK, 32, 64, true, true);
        mb_box_t(&b, -0.04f, 1.56f, 0.04f, 0.96f, 1.88f, 0.42f, 84, 54, 44, TEX_BARK, 32, 32, false);
        /* 3 Staggered Billowing Blossom Clouds */
        mb_chamfer_box_t(&b, -1.78f, 2.06f, -1.16f,  1.06f, 3.52f, 1.56f, 0.48f, 242, 152, 184, TEX_BLOSSOM, 96, 64, false);
        mb_chamfer_box_t(&b, -1.12f, 3.22f, -1.52f,  0.84f, 4.76f, 0.44f, 0.36f, 252, 186, 210, TEX_BLOSSOM, 64, 64, true);
        mb_chamfer_box_t(&b,  0.22f, 1.68f, -0.34f,  1.86f, 2.86f, 1.18f, 0.34f, 248, 168, 198, TEX_BLOSSOM, 64, 64, false);
        g_mesh.cherry_tree = mb_finish(&b, 28.0f);
    }
    {
        /* WEEPING WILLOW: leaning trunk + uneven twin crown + 4 different-length hanging vine curtains! */
        mb_t b; mb_init(&b, 220, 320);
        mb_prism_t(&b, 0.00f, 0.0f,  0.00f, 0.48f, 0.34f, 1.45f, 6, 94, 70, 46, TEX_BARK, 32, 64, true, true);
        mb_prism_t(&b, 0.20f, 1.35f,-0.14f, 0.32f, 0.24f, 2.75f, 6, 102, 76, 52, TEX_BARK, 32, 64, true, true);
        /* Uneven 2-tier canopy */
        mb_chamfer_box_t(&b, -1.88f, 2.40f, -1.62f,  1.58f, 4.18f, 1.84f, 0.54f, 92, 146, 84, TEX_WILLOW_LEAVES, 96, 64, false);
        mb_chamfer_box_t(&b, -0.45f, 3.55f, -1.42f,  1.52f, 4.85f, 0.62f, 0.38f, 106, 162, 96, TEX_WILLOW_LEAVES, 64, 64, true);
        /* 4 Distinct Hanging Vine Drapes (West sweeps ground, East arches high showing trunk, North split left, South low right!) */
        mb_box_t(&b, -1.96f, 0.35f, -1.40f, -1.52f, 2.55f, 1.55f, 78, 132, 70, TEX_WILLOW_LEAVES, 64, 96, true);
        mb_box_t(&b,  1.26f, 1.48f, -1.10f,  1.66f, 2.68f, 1.32f, 88, 142, 78, TEX_WILLOW_LEAVES, 64, 48, false);
        mb_box_t(&b, -1.62f, 0.78f, -1.78f,  0.48f, 2.58f,-1.38f, 84, 138, 74, TEX_WILLOW_LEAVES, 64, 64, true);
        mb_box_t(&b, -0.48f, 0.56f,  1.50f,  1.58f, 2.52f, 1.92f, 82, 136, 72, TEX_WILLOW_LEAVES, 64, 64, true);
        g_mesh.willow_tree = mb_finish(&b, 28.0f);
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
    {
        /* 4-Side Asymmetrical PLAIN LEAFY BUSH (No Berries — also shown after foraging a Berry Bush!) */
        mb_t b; mb_init(&b, 140, 200);
        mb_chamfer_box_t(&b, -0.92f, 0.0f, -0.78f,  0.54f, 1.06f, 0.58f, 0.26f, 54, 128, 56, TEX_LEAVES, 64, 64, true);
        mb_chamfer_box_t(&b, -0.06f, 0.0f, -0.86f,  0.88f, 1.34f, 0.14f, 0.22f, 68, 148, 66, TEX_LEAVES, 64, 64, true);
        mb_chamfer_box_t(&b, -0.62f, 0.0f,  0.12f,  0.66f, 0.68f, 0.96f, 0.20f, 48, 118, 52, TEX_LEAVES, 64, 48, true);
        g_mesh.bush = mb_finish(&b, 30.0f);
    }
    {
        /* 4-Side Asymmetrical WILD BERRY BUSH (Plump Crimson & Bright Golden Berry Clusters — press ACT [A] to pick!) */
        mb_t b; mb_init(&b, 200, 290);
        mb_chamfer_box_t(&b, -0.92f, 0.0f, -0.78f,  0.54f, 1.06f, 0.58f, 0.26f, 50, 122, 54, TEX_LEAVES, 64, 64, true);
        mb_chamfer_box_t(&b, -0.06f, 0.0f, -0.86f,  0.88f, 1.34f, 0.14f, 0.22f, 62, 142, 62, TEX_LEAVES, 64, 64, true);
        mb_chamfer_box_t(&b, -0.62f, 0.0f,  0.12f,  0.66f, 0.68f, 0.96f, 0.20f, 46, 114, 50, TEX_LEAVES, 64, 48, true);
        /* Distinct raised wild berry clusters on multiple flanks (easy to spot by shape & bright contrast!) */
        mb_box(&b,  0.50f, 0.60f,  0.12f,  0.76f, 0.86f,  0.38f, 224,  48,  86);
        mb_box(&b,  0.22f, 1.18f, -0.46f,  0.48f, 1.44f, -0.20f, 250, 204,  76);
        mb_box(&b, -0.84f, 0.72f, -0.22f, -0.58f, 0.98f,  0.04f, 232,  56,  92);
        mb_box(&b, -0.26f, 0.56f,  0.76f,  0.02f, 0.82f,  1.02f, 252, 214,  88);
        mb_box(&b, -0.34f, 0.98f, -0.68f, -0.08f, 1.24f, -0.42f, 224,  48,  86);
        g_mesh.bush_berries = mb_finish(&b, 30.0f);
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

    /* 3D Arrow, Magic Bolt & Bone-Quake Shockwave Ring */
    {
        mb_t b; mb_init(&b, 48, 64);
        mb_box(&b, -0.55f, -0.05f, -0.05f, 0.55f, 0.05f, 0.05f, 178, 128, 72);
        mb_box(&b,  0.50f, -0.11f, -0.11f, 0.82f, 0.11f, 0.11f, 236, 242, 252);
        mb_box(&b, -0.68f, -0.14f, -0.04f, -0.45f, 0.14f, 0.04f, 228, 74, 58);
        g_mesh.arrow_3d = mb_finish(&b, 20.0f);
    }
    g_mesh.magic_bolt = e3d_mesh_sphere(0.32f, 6, 4, 110, 214, 255);
    {
        mb_t b; mb_init(&b, 64, 96);
        mb_box(&b, -1.0f, 0.05f, -1.0f,  1.0f, 0.35f, -0.78f, 255, 198, 72);
        mb_box(&b, -1.0f, 0.05f,  0.78f, 1.0f, 0.35f,  1.0f,  255, 198, 72);
        mb_box(&b, -1.0f, 0.05f, -0.78f, -0.78f, 0.35f, 0.78f, 255, 198, 72);
        mb_box(&b,  0.78f, 0.05f, -0.78f, 1.0f, 0.35f, 0.78f, 255, 198, 72);
        g_mesh.shock_ring = mb_finish(&b, 20.0f);
    }
}

void sp_meshes_free(void) {
    e3d_mesh **ptrs = (e3d_mesh **)&g_mesh;
    int n = (int)(sizeof(g_mesh) / sizeof(e3d_mesh *));
    for (int i = 0; i < n; i++) {
        if (ptrs[i]) { e3d_mesh_free(ptrs[i]); ptrs[i] = NULL; }
    }
}
