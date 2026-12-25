/*
 * sprawl_world.c — Stretched Sprawl Isle + surrounding water ONLY,
 * Enterable 4-Bed Harbor Inn, and 3x3 Mash-Up Missions with verified pathing.
 */
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "papp/papp.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

const sp_loot_def_t g_loot_defs[LOOT_COUNT] = {
    { "Slime Gel",     8,   false },
    { "Moss Clump",    10,  false },
    { "Bone Shard",    12,  false },
    { "Wild Fang",     15,  false },
    { "Wild Berries",  8,   false },
    { "Forest Core",   42,  true  },
    { "Cave Crystal",  58,  true  },
    { "Dark Crest",    78,  true  },
    { "Mimic Ruby",    115, true  },
    { "Lancer Emblem", 175, true  },
};

const char *sp_style_name(sp_mstyle_t s) {
    static const char *names[MSTYLE_COUNT] = { "Forest", "Cave", "Castle" };
    return (s < MSTYLE_COUNT) ? names[s] : "Forest";
}

const char *sp_diff_name(sp_mdiff_t d) {
    static const char *names[MDIFF_COUNT] = { "Easy", "Normal", "Hard" };
    return (d < MDIFF_COUNT) ? names[d] : "Easy";
}

const char *sp_weather_name(sp_weather_t w) {
    static const char *names[WEATHER_COUNT] = { "Clear", "Breezy", "Drizzle", "Foggy" };
    return (w < WEATHER_COUNT) ? names[w] : "Clear";
}

const char *sp_plaque_text(int plaque_id, const char **out_title) {
    static const struct { const char *title; const char *body; } lore[12] = {
        { "Sprawl Roast",      "Beans roasted over driftwood embers; fresh coffee sharpens code & blade." },
        { "Four Bunks Inn",    "Built from cedar beams; four warm beds await every weary adventurer." },
        { "Bram's Outfitter",  "Trading wild berries, cave crystals, and good steel since first landing." },
        { "Mission Kiosk",     "Sea-charts pinned here open shifting trails to Forest, Cave, and Keep." },
        { "Training Grounds",  "Five crates for footwork, six dummies for form, one fire to rest by." },
        { "Pine-Ridge House",  "Winter's northeast timber watchhouse; its crystal lamp guides home." },
        { "Harbor Cottage",    "Tessa's sunlit cottage with a sea breeze and clear view of East Pier." },
        { "Lantern Loft",      "Nuro's two-story village home built for late-night debates & stars." },
        { "Quiet Grove Cabin", "Mute's willow-shaded cabin watching peacefully over the west road." },
        { "West Gate Arch",    "Beyond these stones lies the Wild West — travel alert and together." },
        { "North Farm Barn",   "Golden grain, woolly sheep, and quiet mornings before the town wakes." },
        { "Crossroads Hearth", "Centered where all paths meet so no traveler stands alone at dusk." },
    };
    int id = (plaque_id >= 0 && plaque_id < 12) ? plaque_id : 0;
    if (out_title) *out_title = lore[id].title;
    return lore[id].body;
}

const char *sp_daily_post_text(int day_count) {
    static const char *posts[10] = {
        "Daily Post: A journey of a thousand tiles begins with one curious step.",
        "Daily Post: Honey never spoils — jars from ancient tombs remain edible!",
        "Daily Post: Knowing yourself is the beginning of all wisdom. — Aristotle",
        "Daily Post: Octopuses have three hearts and blue copper-based blood.",
        "Daily Post: We are what we repeatedly do; excellence is a habit.",
        "Daily Post: A day on Venus is longer than a full Venusian year!",
        "Daily Post: Not all those who wander are lost. — J.R.R. Tolkien",
        "Daily Post: Bananas are berries, while strawberries technically are not!",
        "Daily Post: The only true wisdom is knowing you still have more to learn.",
        "Daily Post: Sea otters hold hands while sleeping so they never drift apart.",
    };
    int idx = (day_count > 0 ? day_count - 1 : 0) % 10;
    return posts[idx];
}

static uint32_t s_rng = 0x51A7C0DEu;
static uint32_t rng_next(void) {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}
static int rng_range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (int)(rng_next() % (uint32_t)(hi - lo + 1));
}

void sp_world_free_meshes(sp_game_t *g) {
    for (int i = 0; i < 64; i++) {
        if (g->terrain_chunks[i]) { e3d_mesh_free(g->terrain_chunks[i]); g->terrain_chunks[i] = NULL; }
        if (g->mid_chunks[i])     { e3d_mesh_free(g->mid_chunks[i]);     g->mid_chunks[i] = NULL; }
        if (g->lod_chunks[i])     { e3d_mesh_free(g->lod_chunks[i]);     g->lod_chunks[i] = NULL; }
    }
    g->nchunks = 0;
    if (g->ocean_mesh) { e3d_mesh_free(g->ocean_mesh); g->ocean_mesh = NULL; }
}

void sp_world_toast(sp_game_t *g, const char *msg) {
    snprintf(g->toast, sizeof(g->toast), "%s", msg);
    g->toast_t = 3.2f;
}

void sp_world_add_float(sp_game_t *g, float x, float y, float z, const char *txt, uint16_t col) {
    for (int i = 0; i < SP_MAX_FLOATS; i++) {
        if (!g->floats[i].active) {
            g->floats[i].active = true;
            g->floats[i].x = x; g->floats[i].y = y; g->floats[i].z = z;
            g->floats[i].life = 1.15f;
            snprintf(g->floats[i].text, sizeof(g->floats[i].text), "%s", txt);
            g->floats[i].color = col;
            return;
        }
    }
}

static bool tile_is_wall(uint8_t t) {
    return t >= TILE_WALL_STONE && t <= TILE_FENCE;
}

static uint8_t tile_to_tex(uint8_t t) {
    switch (t) {
        case TILE_OCEAN:        return TEX_OCEAN;
        case TILE_SAND:         return TEX_SAND;
        case TILE_GRASS:        return TEX_GRASS;
        case TILE_WILD_GRASS:   return TEX_WILD_GRASS;
        case TILE_PATH:         return TEX_PATH;
        case TILE_FARM:         return TEX_FARM;
        case TILE_WOOD_FLOOR:   return TEX_WOOD_FLOOR;
        case TILE_FOREST_FLOOR: return TEX_FOREST_FLOOR;
        case TILE_CAVE_FLOOR:   return TEX_CAVE_FLOOR;
        case TILE_CASTLE_FLOOR: return TEX_CASTLE_FLOOR;
        case TILE_WALL_STONE:   return TEX_STONE_WALL;
        case TILE_WALL_WOOD:    return TEX_TIMBER_WALL;
        case TILE_WALL_FOREST:  return TEX_FOREST_FLOOR;
        case TILE_WALL_CAVE:    return TEX_CAVE_WALL;
        case TILE_WALL_CASTLE:  return TEX_CASTLE_WALL;
        case TILE_FENCE:        return TEX_TIMBER_WALL;
        default:                return TEX_GRASS;
    }
}

static bool tile_is_flat_mergeable(const sp_game_t *g, int x, int z, uint8_t want_t, float want_h) {
    int W = g->map_w, H = g->map_h;
    if (x < 0 || x >= W || z < 0 || z >= H) return false;
    uint8_t t = g->tiles[z * W + x];
    if (t != want_t || tile_is_wall(t)) return false;
    float h00 = g->heights[z * W + x];
    float h10 = (x + 1 < W) ? g->heights[z * W + (x + 1)] : h00;
    float h01 = (z + 1 < H) ? g->heights[(z + 1) * W + x] : h00;
    float h11 = (x + 1 < W && z + 1 < H) ? g->heights[(z + 1) * W + (x + 1)] : h00;
    return fabsf(h00 - want_h) < 0.02f && fabsf(h10 - want_h) < 0.02f &&
           fabsf(h01 - want_h) < 0.02f && fabsf(h11 - want_h) < 0.02f;
}

/* Build chunked smooth-shaded terrain with GREEDY 3x3 FLAT-TILE MERGING (~75% fewer ground tris -> huge P4 FPS!) */
static e3d_mesh *build_terrain_chunk(sp_game_t *g, int x_start, int z_start, int x_end, int z_end) {
    int W = g->map_w, H = g->map_h;
    int cw = x_end - x_start;
    uint8_t used[16 * 16];
    memset(used, 0, sizeof(used));

    /* Pass 1: count exact merged quads + wall quads */
    int total_quads = 0;
    for (int z = z_start; z < z_end; z++) {
        for (int x = x_start; x < x_end; x++) {
            int lidx = (z - z_start) * cw + (x - x_start);
            if (used[lidx]) continue;
            uint8_t t = g->tiles[z * W + x];
            if (g->zone == ZONE_ISLAND && t == TILE_OCEAN) { used[lidx] = 1; continue; }
            if (tile_is_wall(t)) {
                used[lidx] = 1;
                total_quads++;
                int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; k++) {
                    int nx = x + dx[k], nz = z + dz[k];
                    if (nx < 0 || nx >= W || nz < 0 || nz >= H || !tile_is_wall(g->tiles[nz * W + nx]))
                        total_quads++;
                }
            } else {
                float h0 = g->heights[z * W + x];
                int rw = 1, rh = 1;
                if (tile_is_flat_mergeable(g, x, z, t, h0)) {
                    while (rw < 3 && x + rw < x_end && !used[(z - z_start) * cw + (x + rw - x_start)] &&
                           tile_is_flat_mergeable(g, x + rw, z, t, h0)) rw++;
                    while (rh < 3 && z + rh < z_end) {
                        bool ok = true;
                        for (int kx = 0; kx < rw; kx++) {
                            if (used[(z + rh - z_start) * cw + (x + kx - x_start)] ||
                                !tile_is_flat_mergeable(g, x + kx, z + rh, t, h0)) { ok = false; break; }
                        }
                        if (!ok) break;
                        rh++;
                    }
                }
                for (int kz = 0; kz < rh; kz++)
                    for (int kx = 0; kx < rw; kx++)
                        used[(z + kz - z_start) * cw + (x + kx - x_start)] = 1;
                total_quads++;
            }
        }
    }
    if (total_quads == 0) return NULL;

    e3d_mesh *m = e3d_mesh_create(total_quads * 4, total_quads * 2);
    uint8_t (*uv)[6] = e3d_mesh_alloc_uv(m);
    uint8_t *vsh = e3d_mesh_alloc_vshade(m);

    memset(used, 0, sizeof(used));
    int vi = 0, ti = 0;
    for (int z = z_start; z < z_end; z++) {
        for (int x = x_start; x < x_end; x++) {
            int lidx = (z - z_start) * cw + (x - x_start);
            if (used[lidx]) continue;
            uint8_t t = g->tiles[z * W + x];
            if (g->zone == ZONE_ISLAND && t == TILE_OCEAN) { used[lidx] = 1; continue; }

            uint8_t tex = tile_to_tex(t);
            if (!tile_is_wall(t)) {
                float h00 = g->heights[z * W + x];
                int rw = 1, rh = 1;
                if (tile_is_flat_mergeable(g, x, z, t, h00)) {
                    while (rw < 3 && x + rw < x_end && !used[(z - z_start) * cw + (x + rw - x_start)] &&
                           tile_is_flat_mergeable(g, x + rw, z, t, h00)) rw++;
                    while (rh < 3 && z + rh < z_end) {
                        bool ok = true;
                        for (int kx = 0; kx < rw; kx++) {
                            if (used[(z + rh - z_start) * cw + (x + kx - x_start)] ||
                                !tile_is_flat_mergeable(g, x + kx, z + rh, t, h00)) { ok = false; break; }
                        }
                        if (!ok) break;
                        rh++;
                    }
                }
                for (int kz = 0; kz < rh; kz++)
                    for (int kx = 0; kx < rw; kx++)
                        used[(z + kz - z_start) * cw + (x + kx - x_start)] = 1;

                float x0 = x * SP_TILE_SIZE, x1 = (x + rw) * SP_TILE_SIZE;
                float z0 = z * SP_TILE_SIZE, z1 = (z + rh) * SP_TILE_SIZE;
                float h10 = (rw == 1 && x + 1 < W) ? g->heights[z * W + (x + 1)] : h00;
                float h01 = (rh == 1 && z + 1 < H) ? g->heights[(z + 1) * W + x] : h00;
                float h11 = (rw == 1 && rh == 1 && x + 1 < W && z + 1 < H) ? g->heights[(z + 1) * W + (x + 1)] : h00;

                int s00 = 232 + (int)(sinf(x * 0.45f) * cosf(z * 0.45f) * 18.0f);
                int s10 = 232 + (int)(sinf((x + rw) * 0.45f) * cosf(z * 0.45f) * 18.0f);
                int s01 = 232 + (int)(sinf(x * 0.45f) * cosf((z + rh) * 0.45f) * 18.0f);
                int s11 = 232 + (int)(sinf((x + rw) * 0.45f) * cosf((z + rh) * 0.45f) * 18.0f);

                int v0 = vi++; m->pos[v0][0] = x0; m->pos[v0][1] = h00; m->pos[v0][2] = z0; vsh[v0] = (uint8_t)s00;
                int v1 = vi++; m->pos[v1][0] = x1; m->pos[v1][1] = h10; m->pos[v1][2] = z0; vsh[v1] = (uint8_t)s10;
                int v2 = vi++; m->pos[v2][0] = x1; m->pos[v2][1] = h11; m->pos[v2][2] = z1; vsh[v2] = (uint8_t)s11;
                int v3 = vi++; m->pos[v3][0] = x0; m->pos[v3][1] = h01; m->pos[v3][2] = z1; vsh[v3] = (uint8_t)s01;

                /* Alpine snow/rock tinting for tall 2x build-height peaks! */
                uint8_t cr = 255, cg = 255, cb = 255;
                uint8_t use_tex = tex;
                if (h00 > 13.5f && (t == TILE_GRASS || t == TILE_WILD_GRASS)) {
                    use_tex = 0; cr = 236; cg = 240; cb = 248;
                } else if (h00 > 9.0f && (t == TILE_GRASS || t == TILE_WILD_GRASS)) {
                    use_tex = TEX_STONE_WALL; cr = 186; cg = 186; cb = 196;
                }
                uint8_t umax = (uint8_t)(rw * 64);
                uint8_t vmax = (uint8_t)(rh * 64);

                e3d_tri *t0 = &m->tris[ti];
                t0->v[0] = (uint16_t)v0; t0->v[1] = (uint16_t)v1; t0->v[2] = (uint16_t)v2;
                t0->r = cr; t0->g = cg; t0->b = cb; t0->tex = use_tex;
                uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = umax; uv[ti][3] = 0; uv[ti][4] = umax; uv[ti][5] = vmax;
                ti++;

                e3d_tri *t1 = &m->tris[ti];
                t1->v[0] = (uint16_t)v0; t1->v[1] = (uint16_t)v2; t1->v[2] = (uint16_t)v3;
                t1->r = cr; t1->g = cg; t1->b = cb; t1->tex = use_tex;
                uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = umax; uv[ti][3] = vmax; uv[ti][4] = 0; uv[ti][5] = vmax;
                ti++;
            } else {
                used[lidx] = 1;
                float x0 = x * SP_TILE_SIZE, x1 = (x + 1) * SP_TILE_SIZE;
                float z0 = z * SP_TILE_SIZE, z1 = (z + 1) * SP_TILE_SIZE;
                float yb = g->heights[z * W + x];
                float yt = yb + ((t == TILE_FENCE) ? 0.95f : (t == TILE_WALL_WOOD ? 3.2f : 3.8f));
                uint8_t tr = (t == TILE_WALL_FOREST) ? 140 : 235;
                uint8_t tg = (t == TILE_WALL_FOREST) ? 170 : 235;
                uint8_t tb = (t == TILE_WALL_FOREST) ? 135 : 240;

                /* Wall Top (+Y normal) */
                int v0 = vi++; m->pos[v0][0] = x0; m->pos[v0][1] = yt; m->pos[v0][2] = z0; vsh[v0] = 225;
                int v1 = vi++; m->pos[v1][0] = x1; m->pos[v1][1] = yt; m->pos[v1][2] = z0; vsh[v1] = 225;
                int v2 = vi++; m->pos[v2][0] = x1; m->pos[v2][1] = yt; m->pos[v2][2] = z1; vsh[v2] = 225;
                int v3 = vi++; m->pos[v3][0] = x0; m->pos[v3][1] = yt; m->pos[v3][2] = z1; vsh[v3] = 225;
                e3d_tri *t0 = &m->tris[ti];
                t0->v[0] = v0; t0->v[1] = v1; t0->v[2] = v2; t0->r = tr; t0->g = tg; t0->b = tb; t0->tex = tex;
                uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = 64; uv[ti][3] = 0; uv[ti][4] = 64; uv[ti][5] = 64; ti++;
                e3d_tri *t1 = &m->tris[ti];
                t1->v[0] = v0; t1->v[1] = v2; t1->v[2] = v3; t1->r = tr; t1->g = tg; t1->b = tb; t1->tex = tex;
                uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = 64; uv[ti][3] = 64; uv[ti][4] = 0; uv[ti][5] = 64; ti++;

                /* Exposed wall sides (outward normal) */
                int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; k++) {
                    int nx = x + dx[k], nz = z + dz[k];
                    if (nx >= 0 && nx < W && nz >= 0 && nz < H && tile_is_wall(g->tiles[nz * W + nx])) continue;
                    float ax, az, bx, bz;
                    if (k == 0)      { ax = x1; az = z0; bx = x1; bz = z1; }
                    else if (k == 1) { ax = x0; az = z1; bx = x0; bz = z0; }
                    else if (k == 2) { ax = x1; az = z1; bx = x0; bz = z1; }
                    else             { ax = x0; az = z0; bx = x1; bz = z0; }
                    int s0 = vi++; m->pos[s0][0] = ax; m->pos[s0][1] = yb; m->pos[s0][2] = az; vsh[s0] = 178;
                    int s1 = vi++; m->pos[s1][0] = bx; m->pos[s1][1] = yb; m->pos[s1][2] = bz; vsh[s1] = 178;
                    int s2 = vi++; m->pos[s2][0] = bx; m->pos[s2][1] = yt; m->pos[s2][2] = bz; vsh[s2] = 242;
                    int s3 = vi++; m->pos[s3][0] = ax; m->pos[s3][1] = yt; m->pos[s3][2] = az; vsh[s3] = 242;
                    e3d_tri *st0 = &m->tris[ti];
                    st0->v[0] = s0; st0->v[1] = s1; st0->v[2] = s2; st0->r = tr; st0->g = tg; st0->b = tb; st0->tex = tex;
                    uv[ti][0] = 0; uv[ti][1] = 64; uv[ti][2] = 64; uv[ti][3] = 64; uv[ti][4] = 64; uv[ti][5] = 0; ti++;
                    e3d_tri *st1 = &m->tris[ti];
                    st1->v[0] = s0; st1->v[1] = s2; st1->v[2] = s3; st1->r = tr; st1->g = tg; st1->b = tb; st1->tex = tex;
                    uv[ti][0] = 0; uv[ti][1] = 64; uv[ti][2] = 64; uv[ti][3] = 0; uv[ti][4] = 0; uv[ti][5] = 0; ti++;
                }
            }
        }
    }
    m->nverts = vi;
    m->ntris  = ti;
    e3d_mesh_finish(m, 30.0f);
    return m;
}

/* Preloaded 4x4 Skyrim-style Far-LOD chunk (at most 16 untextured quads = 32 tris!)
 * Pre-averages biome/height colors at map load so distant tiles softly bleed into far fog! */
static void tile_macro_rgb(uint8_t t, float h, uint8_t theme, int *r, int *g, int *b) {
    if (h > 13.5f && (t == TILE_GRASS || t == TILE_WILD_GRASS)) { *r = 228; *g = 234; *b = 244; return; }
    if (h > 9.0f  && (t == TILE_GRASS || t == TILE_WILD_GRASS)) { *r = 144; *g = 144; *b = 152; return; }
    switch (t) {
        case TILE_SAND:         *r = 212; *g = 192; *b = 144; break;
        case TILE_PATH:         *r = 172; *g = 158; *b = 132; break;
        case TILE_FARM:         *r = 108; *g = 76;  *b = 48;  break;
        case TILE_WILD_GRASS:   *r = 56;  *g = 112; *b = 64;  break;
        case TILE_FOREST_FLOOR: *r = 52;  *g = 104; *b = 54;  break;
        case TILE_CAVE_FLOOR:   *r = 82;  *g = 86;  *b = 96;  break;
        case TILE_CASTLE_FLOOR: *r = 118; *g = 118; *b = 128; break;
        default:
            if (theme == 4)      { *r = 186; *g = 206; *b = 218; } /* Frosthold */
            else if (theme == 5) { *r = 196; *g = 172; *b = 114; } /* Sunstone */
            else if (theme == 2) { *r = 84;  *g = 108; *b = 66;  } /* Clockwork */
            else                 { *r = 72;  *g = 134; *b = 60;  } /* Meadow */
            break;
    }
}

static e3d_mesh *build_lod_chunk(const sp_game_t *g, int x_start, int z_start, int x_end, int z_end) {
    int W = g->map_w, H = g->map_h;
    const int step = 4; /* 4x4 tiles (8m x 8m) -> 1 smooth untextured color-bleed quad! */
    int nx = (x_end - x_start + step - 1) / step;
    int nz = (z_end - z_start + step - 1) / step;
    if (nx <= 0 || nz <= 0) return NULL;

    int nquads = 0;
    for (int gz = 0; gz < nz; gz++) {
        int z0 = z_start + gz * step;
        int z1 = (z0 + step < z_end) ? (z0 + step) : z_end;
        for (int gx = 0; gx < nx; gx++) {
            int x0 = x_start + gx * step;
            int x1 = (x0 + step < x_end) ? (x0 + step) : x_end;
            bool has_land = false;
            for (int z = z0; z < z1 && !has_land; z++)
                for (int x = x0; x < x1; x++)
                    if (g->zone != ZONE_ISLAND || g->tiles[z * W + x] != TILE_OCEAN) { has_land = true; break; }
            if (has_land) nquads++;
        }
    }
    if (nquads == 0) return NULL;

    e3d_mesh *m = e3d_mesh_create((nx + 1) * (nz + 1), nquads * 2);
    for (int gz = 0; gz <= nz; gz++) {
        int tz = z_start + gz * step;
        if (tz > z_end) tz = z_end;
        int sz = (tz < H) ? tz : (H - 1);
        for (int gx = 0; gx <= nx; gx++) {
            int tx = x_start + gx * step;
            if (tx > x_end) tx = x_end;
            int sx = (tx < W) ? tx : (W - 1);
            int vi = gz * (nx + 1) + gx;
            m->pos[vi][0] = tx * SP_TILE_SIZE;
            m->pos[vi][1] = g->heights[sz * W + sx] - 0.14f;
            m->pos[vi][2] = tz * SP_TILE_SIZE;
        }
    }

    int ti = 0;
    for (int gz = 0; gz < nz; gz++) {
        int z0 = z_start + gz * step;
        int z1 = (z0 + step < z_end) ? (z0 + step) : z_end;
        for (int gx = 0; gx < nx; gx++) {
            int x0 = x_start + gx * step;
            int x1 = (x0 + step < x_end) ? (x0 + step) : x_end;
            int sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int z = z0; z < z1; z++) {
                for (int x = x0; x < x1; x++) {
                    uint8_t t = g->tiles[z * W + x];
                    if (g->zone == ZONE_ISLAND && t == TILE_OCEAN) continue;
                    int tr, tg, tb;
                    tile_macro_rgb(t, g->heights[z * W + x], g->map_theme, &tr, &tg, &tb);
                    sr += tr; sg += tg; sb += tb; cnt++;
                }
            }
            if (cnt == 0) continue;
            uint8_t r = (uint8_t)(sr / cnt), gr = (uint8_t)(sg / cnt), b = (uint8_t)(sb / cnt);
            int v0 = gz * (nx + 1) + gx;
            int v1 = v0 + 1;
            int v2 = v0 + (nx + 1) + 1;
            int v3 = v0 + (nx + 1);
            e3d_tri *t0 = &m->tris[ti++];
            t0->v[0] = (uint16_t)v0; t0->v[1] = (uint16_t)v1; t0->v[2] = (uint16_t)v2;
            t0->r = r; t0->g = gr; t0->b = b; t0->tex = 0;
            e3d_tri *t1 = &m->tris[ti++];
            t1->v[0] = (uint16_t)v0; t1->v[1] = (uint16_t)v2; t1->v[2] = (uint16_t)v3;
            t1->r = r; t1->g = gr; t1->b = b; t1->tex = 0;
        }
    }
    e3d_mesh_finish(m, 45.0f);
    return m;
}

/* Preloaded finer 2x2 textured Mid-LOD chunk (4m x 4m quads -> 75% fewer tris than full, STILL textured!) */
static e3d_mesh *build_mid_chunk(const sp_game_t *g, int x_start, int z_start, int x_end, int z_end) {
    int W = g->map_w, H = g->map_h;
    const int step = 2;
    int nx = (x_end - x_start + step - 1) / step;
    int nz = (z_end - z_start + step - 1) / step;
    if (nx <= 0 || nz <= 0) return NULL;

    int nquads = 0;
    for (int gz = 0; gz < nz; gz++) {
        int z0 = z_start + gz * step, z1 = (z0 + step < z_end) ? (z0 + step) : z_end;
        for (int gx = 0; gx < nx; gx++) {
            int x0 = x_start + gx * step, x1 = (x0 + step < x_end) ? (x0 + step) : x_end;
            bool has_land = false;
            for (int z = z0; z < z1 && !has_land; z++)
                for (int x = x0; x < x1; x++)
                    if (g->zone != ZONE_ISLAND || g->tiles[z * W + x] != TILE_OCEAN) { has_land = true; break; }
            if (has_land) nquads++;
        }
    }
    if (nquads == 0) return NULL;

    e3d_mesh *m = e3d_mesh_create((nx + 1) * (nz + 1), nquads * 2);
    uint8_t (*uv)[6] = e3d_mesh_alloc_uv(m);
    for (int gz = 0; gz <= nz; gz++) {
        int tz = z_start + gz * step; if (tz > z_end) tz = z_end;
        int sz = (tz < H) ? tz : (H - 1);
        for (int gx = 0; gx <= nx; gx++) {
            int tx = x_start + gx * step; if (tx > x_end) tx = x_end;
            int sx = (tx < W) ? tx : (W - 1);
            int vi = gz * (nx + 1) + gx;
            m->pos[vi][0] = tx * SP_TILE_SIZE;
            m->pos[vi][1] = g->heights[sz * W + sx] - 0.05f;
            m->pos[vi][2] = tz * SP_TILE_SIZE;
        }
    }

    int ti = 0;
    for (int gz = 0; gz < nz; gz++) {
        int z0 = z_start + gz * step, z1 = (z0 + step < z_end) ? (z0 + step) : z_end;
        for (int gx = 0; gx < nx; gx++) {
            int x0 = x_start + gx * step, x1 = (x0 + step < x_end) ? (x0 + step) : x_end;
            uint8_t best_t = TILE_OCEAN;
            float h_max = -10.0f;
            for (int z = z0; z < z1; z++) {
                for (int x = x0; x < x1; x++) {
                    uint8_t t = g->tiles[z * W + x];
                    if (g->zone == ZONE_ISLAND && t == TILE_OCEAN) continue;
                    if (best_t == TILE_OCEAN || t == TILE_PATH || t == TILE_FARM) best_t = t;
                    if (g->heights[z * W + x] > h_max) h_max = g->heights[z * W + x];
                }
            }
            if (g->zone == ZONE_ISLAND && best_t == TILE_OCEAN) continue;
            uint8_t tex = tile_to_tex(best_t);
            uint8_t cr = 255, cg = 255, cb = 255;
            if (h_max > 13.5f && (best_t == TILE_GRASS || best_t == TILE_WILD_GRASS)) { tex = 0; cr = 236; cg = 240; cb = 248; }
            else if (h_max > 9.0f && (best_t == TILE_GRASS || best_t == TILE_WILD_GRASS)) { tex = TEX_STONE_WALL; }

            int v0 = gz * (nx + 1) + gx, v1 = v0 + 1, v2 = v0 + (nx + 1) + 1, v3 = v0 + (nx + 1);
            e3d_tri *t0 = &m->tris[ti];
            t0->v[0] = (uint16_t)v0; t0->v[1] = (uint16_t)v1; t0->v[2] = (uint16_t)v2;
            t0->r = cr; t0->g = cg; t0->b = cb; t0->tex = tex;
            uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = 128; uv[ti][3] = 0; uv[ti][4] = 128; uv[ti][5] = 128;
            ti++;
            e3d_tri *t1 = &m->tris[ti];
            t1->v[0] = (uint16_t)v0; t1->v[1] = (uint16_t)v2; t1->v[2] = (uint16_t)v3;
            t1->r = cr; t1->g = cg; t1->b = cb; t1->tex = tex;
            uv[ti][0] = 0; uv[ti][1] = 0; uv[ti][2] = 128; uv[ti][3] = 128; uv[ti][4] = 0; uv[ti][5] = 128;
            ti++;
        }
    }
    e3d_mesh_finish(m, 35.0f);
    return m;
}

/* Zero-allocation in-place Far-LOD recolor when cycling Area Skin (prevents SRAM fragmentation!) */
void sp_world_recolor_lod(sp_game_t *g) {
    int W = g->map_w, H = g->map_h;
    int cw = (W > 24) ? 16 : W, ch = (H > 24) ? 16 : H;
    int ci = 0;
    for (int zs = 0; zs < H; zs += ch) {
        int ze = (zs + ch < H) ? (zs + ch) : H;
        for (int xs = 0; xs < W; xs += cw) {
            int xe = (xs + cw < W) ? (xs + cw) : W;
            if (ci >= g->nchunks) return;
            e3d_mesh *lm = g->lod_chunks[ci++];
            if (!lm) continue;
            const int step = 4;
            int nx = (xe - xs + step - 1) / step, nz = (ze - zs + step - 1) / step;
            int ti = 0;
            for (int gz = 0; gz < nz; gz++) {
                int z0 = zs + gz * step, z1 = (z0 + step < ze) ? (z0 + step) : ze;
                for (int gx = 0; gx < nx; gx++) {
                    int x0 = xs + gx * step, x1 = (x0 + step < xe) ? (x0 + step) : xe;
                    int sr = 0, sg = 0, sb = 0, cnt = 0;
                    for (int z = z0; z < z1; z++) {
                        for (int x = x0; x < x1; x++) {
                            uint8_t t = g->tiles[z * W + x];
                            if (g->zone == ZONE_ISLAND && t == TILE_OCEAN) continue;
                            int tr, tg, tb;
                            tile_macro_rgb(t, g->heights[z * W + x], g->map_theme, &tr, &tg, &tb);
                            sr += tr; sg += tg; sb += tb; cnt++;
                        }
                    }
                    if (cnt == 0 || ti + 1 >= lm->ntris) continue;
                    uint8_t r = (uint8_t)(sr / cnt), gr = (uint8_t)(sg / cnt), b = (uint8_t)(sb / cnt);
                    lm->tris[ti].r = r; lm->tris[ti].g = gr; lm->tris[ti].b = b; ti++;
                    lm->tris[ti].r = r; lm->tris[ti].g = gr; lm->tris[ti].b = b; ti++;
                }
            }
        }
    }
}

static void build_terrain_mesh(sp_game_t *g) {
    sp_world_free_meshes(g);
    int W = g->map_w, H = g->map_h;
    int cw = (W > 24) ? 16 : W;
    int ch = (H > 24) ? 16 : H;

    for (int zs = 0; zs < H; zs += ch) {
        int ze = (zs + ch < H) ? (zs + ch) : H;
        for (int xs = 0; xs < W; xs += cw) {
            int xe = (xs + cw < W) ? (xs + cw) : W;
            if (g->nchunks >= 64) break;
            e3d_mesh *cm = build_terrain_chunk(g, xs, zs, xe, ze);
            if (cm) {
                g->terrain_chunks[g->nchunks] = cm;
                g->mid_chunks[g->nchunks]     = build_mid_chunk(g, xs, zs, xe, ze);
                g->lod_chunks[g->nchunks]     = build_lod_chunk(g, xs, zs, xe, ze);
                g->chunk_cx[g->nchunks] = (xs + xe) * 0.5f * SP_TILE_SIZE;
                g->chunk_cz[g->nchunks] = (zs + ze) * 0.5f * SP_TILE_SIZE;
                g->nchunks++;
            }
        }
    }

    /* Compact 6x6 Ocean Mesh (72 tris instead of 512 -> huge FPS win + textured wave glints!) */
    if (g->zone == ZONE_ISLAND) {
        int seg = 6;
        e3d_mesh *oc = e3d_mesh_create((seg + 1) * (seg + 1), seg * seg * 2);
        uint8_t (*ouv)[6] = e3d_mesh_alloc_uv(oc);
        float ox0 = -90.0f, oz0 = -90.0f, ox1 = W * SP_TILE_SIZE + 90.0f, oz1 = H * SP_TILE_SIZE + 90.0f;
        int ovi = 0;
        for (int j = 0; j <= seg; j++) {
            float wz = oz0 + (oz1 - oz0) * ((float)j / seg);
            for (int i = 0; i <= seg; i++) {
                float wx = ox0 + (ox1 - ox0) * ((float)i / seg);
                oc->pos[ovi][0] = wx; oc->pos[ovi][1] = -0.35f; oc->pos[ovi][2] = wz;
                ovi++;
            }
        }
        int oti = 0;
        for (int j = 0; j < seg; j++) {
            for (int i = 0; i < seg; i++) {
                int a = j * (seg + 1) + i;
                int b = a + 1;
                int c = a + (seg + 1) + 1;
                int d = a + (seg + 1);
                /* +Y upward normal! */
                oc->tris[oti].v[0] = a; oc->tris[oti].v[1] = b; oc->tris[oti].v[2] = c;
                oc->tris[oti].r = 255; oc->tris[oti].g = 255; oc->tris[oti].b = 255; oc->tris[oti].tex = TEX_OCEAN;
                ouv[oti][0] = 0; ouv[oti][1] = 0; ouv[oti][2] = 240; ouv[oti][3] = 0; ouv[oti][4] = 240; ouv[oti][5] = 240;
                oti++;
                oc->tris[oti].v[0] = a; oc->tris[oti].v[1] = c; oc->tris[oti].v[2] = d;
                oc->tris[oti].r = 255; oc->tris[oti].g = 255; oc->tris[oti].b = 255; oc->tris[oti].tex = TEX_OCEAN;
                ouv[oti][0] = 0; ouv[oti][1] = 0; ouv[oti][2] = 240; ouv[oti][3] = 240; ouv[oti][4] = 0; ouv[oti][5] = 240;
                oti++;
            }
        }
        e3d_mesh_finish(oc, 10.0f);
        g->ocean_mesh = oc;
    }
}

static void add_prop(sp_game_t *g, sp_prop_kind_t k, float wx, float wz, float yaw, float rad, bool solid) {
    if (g->nprops >= SP_MAX_PROPS) return;
    sp_prop_t *p = &g->props[g->nprops++];
    p->kind = k;
    p->x = wx;
    p->y = sp_world_height_at(g, wx, wz);
    p->z = wz;
    p->yaw = yaw;
    p->radius = rad;
    p->solid = solid;
    p->hit_flash = 0;
    p->variant = (k == PROP_BUSH) ? (uint8_t)(rng_next() & 1) : (uint8_t)(rng_next() & 3);
}

void sp_world_rebuild_terrain(sp_game_t *g) {
    build_terrain_mesh(g);
}

static void spawn_enemy(sp_game_t *g, sp_enemy_kind_t k, float wx, float wz, bool is_boss, bool is_wild, int diff_lvl) {
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        if (!g->enemies[i].active) {
            sp_enemy_t *e = &g->enemies[i];
            memset(e, 0, sizeof(*e));
            e->active = true;
            e->kind = k;
            e->is_boss = is_boss;
            e->is_wild = is_wild;
            e->home_x = e->x = wx;
            e->home_z = e->z = wz;
            e->y = sp_world_height_at(g, wx, wz);
            e->yaw = (float)(rng_next() % 360);
            int scale_hp = 100 + diff_lvl * 55;
            switch (k) {
                case EN_SLIME_GREEN:  e->max_hp = 34;  e->atk = 6;  e->speed = 2.6f; break;
                case EN_SLIME_BLUE:   e->max_hp = 46;  e->atk = 8;  e->speed = 3.0f; break;
                case EN_SKEL_SWORD:   e->max_hp = 58;  e->atk = 10; e->speed = 3.4f; break;
                case EN_SKEL_ARCHER:  e->max_hp = 48;  e->atk = 9;  e->speed = 2.8f; break;
                case EN_SKEL_MAGE:    e->max_hp = 52;  e->atk = 12; e->speed = 2.6f; break;
                case EN_SKEL_BIG:     e->max_hp = 135; e->atk = 17; e->speed = 2.9f; break;
                case EN_MIMIC:        e->max_hp = 110; e->atk = 16; e->speed = 3.6f; e->state = 4; break;
                case EN_DK_SWORD:     e->max_hp = 88;  e->atk = 14; e->speed = 3.5f; break;
                case EN_DK_XBOW:      e->max_hp = 72;  e->atk = 13; e->speed = 2.9f; break;
                case EN_DK_CAPTAIN:   e->max_hp = 165; e->atk = 19; e->speed = 3.7f; break;
                case EN_DREAD_LANCER: e->max_hp = 260; e->atk = 24; e->speed = 3.9f; break;
            }
            if (!is_wild) {
                e->max_hp = (e->max_hp * scale_hp) / 100;
                e->atk    = (e->atk * (100 + diff_lvl * 28)) / 100;
            }
            e->hp = e->max_hp;
            return;
        }
    }
}

void sp_world_spawn_enemy(sp_game_t *g, sp_enemy_kind_t k, float wx, float wz, bool is_boss, bool is_wild, int diff_lvl) {
    spawn_enemy(g, k, wx, wz, is_boss, is_wild, diff_lvl);
}

/* ══════════════════════════════════════════════════════════════════════════
 * 1. STRETCHED SPRAWL ISLE (Ocean-Surrounded Self-Contained Community Island)
 * ══════════════════════════════════════════════════════════════════════════ */
void sp_world_load_island(sp_game_t *g, float spawn_x, float spawn_z) {
    g->zone = ZONE_ISLAND;
    g->zone_banner_t = 30.0f;
    g->is_custom_map = false;
    g->custom_map_file[0] = '\0';
    g->nportals = 0;
    sp_meshes_apply_theme(g->e3d, g->map_theme);
    g->link_n[0] = g->link_s[0] = g->link_e[0] = g->link_w[0] = '\0';
    g->map_w = SP_ISLE_W;
    g->map_h = SP_ISLE_H;
    g->nprops = 0;
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));

    /* Sculpt stretched-west oval island (rx=39, rz=21) surrounded purely by water */
    const float cx = 48.0f, cz = 30.0f;
    for (int z = 0; z < SP_ISLE_H; z++) {
        for (int x = 0; x < SP_ISLE_W; x++) {
            float nx = (x - cx) / 40.0f;
            float nz = (z - cz) / 22.0f;
            float warp = 0.08f * sinf(x * 0.19f + 0.6f) + 0.07f * cosf(z * 0.24f);
            float d = sqrtf(nx * nx + nz * nz) + warp;
            int idx = z * SP_ISLE_W + x;

            if (d > 1.00f) {
                g->tiles[idx] = TILE_OCEAN;
                g->heights[idx] = -0.6f;
            } else if (d > 0.90f) {
                g->tiles[idx] = TILE_SAND;
                g->heights[idx] = 0.08f;
            } else {
                /* Stretched Wild West edge (x < 42) vs Cozy East/Center Community (x >= 42) */
                bool is_wild = (x < 42);
                g->tiles[idx] = is_wild ? TILE_WILD_GRASS : TILE_GRASS;
                float hill = 0.22f + 0.35f * (1.0f - d);
                if (is_wild) hill += 0.45f * sinf(x * 0.16f) * cosf(z * 0.18f);
                /* Keep village core gentle & level */
                if (x >= 44 && x <= 82 && z >= 14 && z <= 46) hill = 0.40f;
                g->heights[idx] = hill;
            }
        }
    }

    /* Connected Village Cobble Paths (2-tile clean main road + branches) */
    for (int x = 40; x <= 82; x++) {
        for (int dz = -1; dz <= 0; dz++) {
            int z = 30 + dz;
            if (g->tiles[z * SP_ISLE_W + x] != TILE_OCEAN) g->tiles[z * SP_ISLE_W + x] = TILE_PATH;
        }
    }
    /* North-South Village Avenue (Farms <-> Coffee Shop <-> Inn/Shop) */
    for (int z = 16; z <= 44; z++) {
        for (int dx = 0; dx <= 1; dx++) {
            int x = 62 + dx;
            if (g->tiles[z * SP_ISLE_W + x] != TILE_OCEAN) g->tiles[z * SP_ISLE_W + x] = TILE_PATH;
        }
    }
    /* Expanded AI Training Grounds Spur & Spectator Deck (tile x=44..52, z=33..47 -> world x=88..104, z=66..94) */
    for (int z = 30; z <= 34; z++) {
        g->tiles[z * SP_ISLE_W + 49] = TILE_PATH;
        g->tiles[z * SP_ISLE_W + 50] = TILE_PATH;
    }
    for (int x = 44; x <= 52; x++) {
        g->tiles[33 * SP_ISLE_W + x] = TILE_PATH; /* Spectator viewing terrace */
        g->tiles[47 * SP_ISLE_W + x] = TILE_PATH; /* South target track */
    }
    for (int z = 34; z <= 47; z++) {
        g->tiles[z * SP_ISLE_W + 44] = TILE_PATH; /* West sparring lane */
        g->tiles[z * SP_ISLE_W + 52] = TILE_PATH; /* East return lane */
    }
    /* East Mission Pier Path */
    for (int x = 76; x <= 88; x++) {
        g->tiles[30 * SP_ISLE_W + x] = TILE_PATH;
        g->tiles[29 * SP_ISLE_W + x] = TILE_PATH;
    }

    /* 4 Farm Crop Fields (North Village x=50..74, z=16..21) */
    for (int z = 17; z <= 21; z++) {
        for (int x = 51; x <= 58; x++) g->tiles[z * SP_ISLE_W + x] = TILE_FARM;
        for (int x = 66; x <= 73; x++) g->tiles[z * SP_ISLE_W + x] = TILE_FARM;
    }

    /* Wooden Trail Fence separating Cozy Village from Stretched Wild West Perimeter! */
    for (int z = 14; z <= 45; z++) {
        if (z >= 28 && z <= 31) continue; /* Stone Arch opening! */
        if (g->tiles[z * SP_ISLE_W + 42] == TILE_GRASS || g->tiles[z * SP_ISLE_W + 42] == TILE_WILD_GRASS)
            g->tiles[z * SP_ISLE_W + 42] = TILE_FENCE;
    }

    build_terrain_mesh(g);

    /* ── Landmarks & Buildings (in world meters = tile * 2.0) ───────────── */
    /* Mission Kiosk (East Pier Square: tile 81, 30 -> 162, 60) */
    add_prop(g, PROP_KIOSK, 162.0f, 56.0f, 0.0f, 2.2f, true);

    /* Coffee Shop "Sprawl Roast" (North-East of Plaza: 140, 48) + Outdoor 4-seat Coffee Patio! */
    add_prop(g, PROP_COFFEE_SHOP, 140.0f, 48.0f, 0.0f, 3.4f, true);
    add_prop(g, PROP_COFFEE_TABLE, 134.0f, 55.0f, 0.0f, 1.1f, true);
    add_prop(g, PROP_COFFEE_TABLE, 145.0f, 55.0f, 0.0f, 1.1f, true);

    /* Buy/Sell General Shop (South-East of Plaza: 142, 74) */
    add_prop(g, PROP_GEN_SHOP, 142.0f, 74.0f, 180.0f, 3.4f, true);

    /* Enterable Harbor Inn "Four Bunks Inn" (South-West of Plaza: 112, 74) */
    add_prop(g, PROP_INN_EXT, 112.0f, 74.0f, 180.0f, 4.1f, true);

    /* Barn & Work Shed + 4 Crop Plots (North Farm District) */
    add_prop(g, PROP_BARN, 108.0f, 30.0f, 0.0f, 3.4f, true);
    add_prop(g, PROP_SHED, 152.0f, 32.0f, 0.0f, 2.0f, true);
    add_prop(g, PROP_CROP_PLOT, 106.0f, 38.0f, 0.0f, 0.0f, false);
    add_prop(g, PROP_CROP_PLOT, 114.0f, 38.0f, 0.0f, 0.0f, false);
    add_prop(g, PROP_CROP_PLOT, 136.0f, 38.0f, 0.0f, 0.0f, false);
    add_prop(g, PROP_CROP_PLOT, 144.0f, 38.0f, 0.0f, 0.0f, false);

    /* Cozy Community & AI Resident Homes (Winter, Tessa, Nuro, Mute!) */
    add_prop(g, PROP_COTTAGE,      158.0f, 42.0f, 210.0f, 2.8f, true); /* Winter's Pine-Ridge Watchhouse */
    add_prop(g, PROP_CRYSTAL_LAMP, 154.5f, 45.2f,   0.0f, 0.45f, true); /* Winter's porch crystal lamp */
    add_prop(g, PROP_COTTAGE,      158.0f, 76.0f, 150.0f, 2.8f, true); /* Tessa's Harbor Cottage */
    add_prop(g, PROP_LANTERN,      154.5f, 73.2f,   0.0f, 0.35f, true); /* Tessa's porch lantern */
    add_prop(g, PROP_TOWNHOME,     130.0f, 84.0f, 180.0f, 3.0f, true); /* Nuro's Lantern Loft */
    add_prop(g, PROP_CRYSTAL_LAMP, 126.5f, 80.5f,   0.0f, 0.45f, true);
    add_prop(g, PROP_COTTAGE,      100.0f, 42.0f, 330.0f, 2.8f, true); /* Mute's Quiet Grove Cabin */
    add_prop(g, PROP_LANTERN,      103.2f, 45.2f,   0.0f, 0.35f, true);

    /* Expanded AI Training Grounds (x=86..105, z=66..95):
     * Spectator Deck (north) + 5-Crate Slalom Course + 6 Target Dummies + 2 Berry Bushes + Campfire! */
    add_prop(g, PROP_COFFEE_TABLE,  98.0f, 67.2f, 0.0f, 1.1f, true);  /* Spectator viewing table */
    add_prop(g, PROP_CAMPFIRE,     103.2f, 67.2f, 0.0f, 0.65f, true); /* Training rest campfire */
    add_prop(g, PROP_LANTERN,       88.0f, 67.0f, 0.0f, 0.35f, true);
    add_prop(g, PROP_LANTERN,      104.2f, 89.5f, 0.0f, 0.35f, true);
    /* 3 West Melee Sparring Dummies + 3 South Ranged Target Dummies (6 total: indices 0..5!) */
    add_prop(g, PROP_DUMMY,  87.5f, 73.0f,  90.0f, 0.7f, true);
    add_prop(g, PROP_DUMMY,  87.5f, 79.0f,  90.0f, 0.7f, true);
    add_prop(g, PROP_DUMMY,  87.5f, 85.0f,  90.0f, 0.7f, true);
    add_prop(g, PROP_DUMMY,  90.0f, 92.5f,   0.0f, 0.7f, true);
    add_prop(g, PROP_DUMMY,  95.5f, 92.5f,   0.0f, 0.7f, true);
    add_prop(g, PROP_DUMMY, 101.0f, 92.5f,   0.0f, 0.7f, true);
    /* 5 Staggered Obstacle Crates forming a winding S-Curve Slalom Course! */
    add_prop(g, PROP_OBSTACLE_BOX,  99.0f, 73.0f, 0.0f, 1.25f, true);
    add_prop(g, PROP_OBSTACLE_BOX,  92.0f, 76.5f, 0.0f, 1.25f, true);
    add_prop(g, PROP_OBSTACLE_BOX,  99.0f, 80.5f, 0.0f, 1.25f, true);
    add_prop(g, PROP_OBSTACLE_BOX,  92.0f, 84.5f, 0.0f, 1.25f, true);
    add_prop(g, PROP_OBSTACLE_BOX,  98.5f, 88.0f, 0.0f, 1.25f, true);
    /* 2 Ripe Training Berry Bushes (guaranteed variant=1 for AI Forage Trials!) */
    add_prop(g, PROP_BUSH, 103.8f, 76.0f,  45.0f, 0.45f, false);
    if (g->nprops > 0) g->props[g->nprops - 1].variant = 1;
    add_prop(g, PROP_BUSH, 103.8f, 83.5f, 225.0f, 0.45f, false);
    if (g->nprops > 0) g->props[g->nprops - 1].variant = 1;

    /* Stone Arch to Wild West Perimeter */
    add_prop(g, PROP_ARCH, 85.0f, 60.0f, 0.0f, 0.0f, false);

    /* Glowing Village Street Lanterns (light up warm at dusk/night!) */
    static const float lpos[][2] = {
        { 120.0f, 57.0f }, { 132.0f, 57.0f }, { 148.0f, 57.0f }, { 158.0f, 59.0f },
        { 121.0f, 66.0f }, { 133.0f, 66.0f }, { 112.0f, 66.0f }, { 98.0f, 64.0f },
        { 124.0f, 44.0f }, { 88.0f, 57.0f },
    };
    for (int i = 0; i < (int)(sizeof(lpos) / sizeof(lpos[0])); i++)
        add_prop(g, PROP_LANTERN, lpos[i][0], lpos[i][1], 0.0f, 0.35f, true);
    /* Centered Crossroads Hearth (dead-center of Main Road x Village Avenue!) + Daily Wisdom Post + Plaques! */
    add_prop(g, PROP_CAMPFIRE,       125.0f, 59.0f, 0.0f,   0.65f, true);
    add_prop(g, PROP_MSG_POST,       128.8f, 56.2f, 0.0f,   0.45f, true); /* Daily Fact / Saying Message Post */
    /* 12 Small Brass Plaques mounted beside landmarks (undiscovered until explored!) */
    static const struct { float x, z, yaw; uint8_t id; } plaques[] = {
        { 140.0f, 51.6f,   0.0f,  0 }, /* Sprawl Roast */
        { 112.0f, 69.8f,   0.0f,  1 }, /* Four Bunks Inn */
        { 142.0f, 70.4f,   0.0f,  2 }, /* Bram's Shop */
        { 159.8f, 56.0f,  90.0f,  3 }, /* Mission Kiosk */
        {  96.0f, 66.2f,   0.0f,  4 }, /* Training Grounds */
        { 155.5f, 44.2f,  45.0f,  5 }, /* Winter's Watchhouse */
        { 155.5f, 74.2f, 135.0f,  6 }, /* Tessa's Harbor Cottage */
        { 128.0f, 81.2f,   0.0f,  7 }, /* Nuro's Lantern Loft */
        { 102.5f, 44.2f, 315.0f,  8 }, /* Mute's Quiet Grove Cabin */
        {  85.8f, 57.6f,  90.0f,  9 }, /* West Gate Stone Arch */
        { 108.0f, 33.8f,   0.0f, 10 }, /* North Farm Barn */
        { 123.3f, 59.0f,  90.0f, 11 }, /* Crossroads Hearth */
    };
    for (int i = 0; i < (int)(sizeof(plaques) / sizeof(plaques[0])); i++) {
        add_prop(g, PROP_PLAQUE, plaques[i].x, plaques[i].z, plaques[i].yaw, 0.35f, false);
        if (g->nprops > 0) g->props[g->nprops - 1].variant = plaques[i].id;
    }
    add_prop(g, PROP_CRYSTAL_LAMP,   159.5f, 60.5f, 0.0f,   0.45f, true);
    add_prop(g, PROP_CHERRY_TREE,    131.5f, 44.0f, 90.0f,  0.85f, true);
    add_prop(g, PROP_WILLOW_TREE,    100.0f, 52.0f, 270.0f, 0.90f, true);
    add_prop(g, PROP_ANIMAL_CAT,     136.5f, 53.0f, 45.0f,  0.40f, false);
    add_prop(g, PROP_ANIMAL_DOG,     117.0f, 68.0f, 120.0f, 0.45f, false);
    add_prop(g, PROP_ANIMAL_SHEEP,   114.0f, 42.0f, 30.0f,  0.50f, false);
    add_prop(g, PROP_ANIMAL_CHICKEN, 146.5f, 36.5f, 210.0f, 0.30f, false);
    add_prop(g, PROP_ANIMAL_DEER,     68.0f, 52.0f, 310.0f, 0.60f, false);

    /* Village Trees & Bushes (tidy yards, never blocking roads) */
    static const float vtrees[][2] = {
        { 102.0f, 46.0f }, { 116.0f, 46.0f }, { 148.0f, 42.0f }, { 164.0f, 48.0f },
        { 164.0f, 68.0f }, { 126.0f, 82.0f }, { 112.0f, 88.0f }, { 148.0f, 84.0f },
        { 98.0f, 34.0f },  { 122.0f, 26.0f },
    };
    for (int i = 0; i < (int)(sizeof(vtrees) / sizeof(vtrees[0])); i++) {
        /* Rotate each tree & bush across all 4 cardinal angles (+ offsets) so every yard looks unique! */
        float tyaw = (float)((i * 90 + (i / 4) * 35) % 360);
        float byaw = (float)(((i * 90) + 180 + (i % 3) * 30) % 360);
        add_prop(g, (i & 1) ? PROP_TREE : PROP_PINE, vtrees[i][0], vtrees[i][1], tyaw, 0.7f, true);
        add_prop(g, PROP_BUSH, vtrees[i][0] + 2.2f, vtrees[i][1] + 1.4f, byaw, 0.5f, false);
    }

    /* Stretched Wild West & North Edge Scenery (x = 24..78, z = 26..92) */
    s_rng = 0x20261225u;
    for (int i = 0; i < 42; i++) {
        float wx = (float)rng_range(24, 78);
        float wz = (float)rng_range(24, 94);
        int tx = (int)(wx / SP_TILE_SIZE), tz = (int)(wz / SP_TILE_SIZE);
        if (tx < 2 || tx >= SP_ISLE_W - 2 || tz < 2 || tz >= SP_ISLE_H - 2) continue;
        if (g->tiles[tz * SP_ISLE_W + tx] != TILE_WILD_GRASS) continue;
        if (fabsf(wz - 60.0f) < 5.0f && wx > 68.0f) continue; /* keep arch trail clear */
        int pick = rng_range(0, 3);
        sp_prop_kind_t pk = (pick == 0) ? PROP_PINE : (pick == 1) ? PROP_TREE : (pick == 2) ? PROP_ROCK : PROP_BUSH;
        add_prop(g, pk, wx, wz, (float)rng_range(0, 359), (pk == PROP_BUSH) ? 0.4f : 0.9f, pk != PROP_BUSH);
    }

    /* 10 Wandering Low-Tier Wild Monsters on the Stretched West Perimeter (safely away from town!) */
    static const float wspots[][2] = {
        { 68.0f, 44.0f }, { 56.0f, 38.0f }, { 42.0f, 44.0f }, { 32.0f, 56.0f }, { 48.0f, 58.0f },
        { 64.0f, 74.0f }, { 52.0f, 80.0f }, { 38.0f, 72.0f }, { 28.0f, 64.0f }, { 62.0f, 52.0f },
    };
    for (int i = 0; i < 10; i++) {
        sp_enemy_kind_t ek = (i % 4 == 0) ? EN_SKEL_SWORD : (i % 2 == 0) ? EN_SLIME_BLUE : EN_SLIME_GREEN;
        spawn_enemy(g, ek, wspots[i][0], wspots[i][1], false, true, 0);
    }

    g->px = spawn_x;
    g->pz = spawn_z;
    g->py = sp_world_height_at(g, g->px, g->pz);
}

/* ══════════════════════════════════════════════════════════════════════════
 * 2. ENTERABLE FOUR BUNKS INN (4 Beds — Enough for a Full 4-Player Party!)
 * ══════════════════════════════════════════════════════════════════════════ */
void sp_world_load_inn(sp_game_t *g) {
    g->zone = ZONE_INN;
    g->zone_banner_t = 30.0f;
    g->map_w = SP_INN_W;
    g->map_h = SP_INN_H;
    g->nprops = 0;
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));

    for (int z = 0; z < SP_INN_H; z++) {
        for (int x = 0; x < SP_INN_W; x++) {
            int idx = z * SP_INN_W + x;
            bool border = (x == 0 || x == SP_INN_W - 1 || z == 0 || z == SP_INN_H - 1);
            if (border && !(z == SP_INN_H - 1 && (x == 7 || x == 8))) {
                g->tiles[idx] = TILE_WALL_WOOD;
            } else {
                g->tiles[idx] = TILE_WOOD_FLOOR;
            }
            g->heights[idx] = 0.0f;
        }
    }
    build_terrain_mesh(g);

    /* 4 Cozy Beds along the back wall (Beds 1..4 for 4 players!) */
    add_prop(g, PROP_BED,  6.0f,  6.0f, 0.0f, 1.0f, true);
    add_prop(g, PROP_BED, 12.0f,  6.0f, 0.0f, 1.0f, true);
    add_prop(g, PROP_BED, 20.0f,  6.0f, 0.0f, 1.0f, true);
    add_prop(g, PROP_BED, 26.0f,  6.0f, 0.0f, 1.0f, true);

    /* Common Room Coffee Table & Warm Lanterns */
    add_prop(g, PROP_COFFEE_TABLE, 16.0f, 14.0f, 0.0f, 1.1f, true);
    add_prop(g, PROP_LANTERN, 4.5f, 15.0f, 0.0f, 0.35f, true);
    add_prop(g, PROP_LANTERN, 27.5f, 15.0f, 0.0f, 0.35f, true);

    g->px = 16.0f;
    g->pz = 20.0f;
    g->py = 0.0f;
    g->pyaw = 270.0f;
    g->cam_yaw = 270.0f;
    sp_world_toast(g, "Four Bunks Inn - 4 Beds Ready! Walk to any bed to rest.");
}

/* ══════════════════════════════════════════════════════════════════════════
 * 3. 3x3 MASH-UP MISSION GENERATOR (Forest / Cave / Castle x Easy/Normal/Hard)
 *    Modular rooms stitched with guaranteed 4-tile-wide navigable corridors!
 * ══════════════════════════════════════════════════════════════════════════ */
static void carve_rect(sp_game_t *g, int x0, int z0, int x1, int z1, uint8_t flr) {
    if (x0 < 2) x0 = 2;
    if (z0 < 2) z0 = 2;
    if (x1 > SP_MISS_W - 3) x1 = SP_MISS_W - 3;
    if (z1 > SP_MISS_H - 3) z1 = SP_MISS_H - 3;
    for (int z = z0; z <= z1; z++) {
        for (int x = x0; x <= x1; x++) {
            g->tiles[z * SP_MISS_W + x] = flr;
        }
    }
}

/* Carve guaranteed 4-tile-wide L-shaped walkable corridor between two room centers */
static void carve_corridor(sp_game_t *g, int ax, int az, int bx, int bz, uint8_t flr) {
    int x0 = ax < bx ? ax : bx;
    int x1 = ax > bx ? ax : bx;
    carve_rect(g, x0 - 2, az - 2, x1 + 2, az + 2, flr);
    int z0 = az < bz ? az : bz;
    int z1 = az > bz ? az : bz;
    carve_rect(g, bx - 2, z0 - 2, bx + 2, z1 + 2, flr);
}

void sp_world_load_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed) {
    g->zone = ZONE_MISSION;
    g->zone_banner_t = 30.0f;
    g->mission_style = style;
    g->mission_diff  = diff;
    g->mission_seed  = seed;
    g->mission_cleared = false;
    g->map_w = SP_MISS_W;
    g->map_h = SP_MISS_H;
    g->nprops = 0;
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));

    s_rng = seed ^ ((uint32_t)style * 0x9E3779B9u) ^ ((uint32_t)diff * 0x85EBCA6Bu) ^ 0x12345u;

    uint8_t flr = (style == MSTYLE_FOREST) ? TILE_FOREST_FLOOR :
                  (style == MSTYLE_CAVE)   ? TILE_CAVE_FLOOR   : TILE_CASTLE_FLOOR;
    uint8_t wll = (style == MSTYLE_FOREST) ? TILE_WALL_FOREST  :
                  (style == MSTYLE_CAVE)   ? TILE_WALL_CAVE    : TILE_WALL_CASTLE;

    for (int i = 0; i < SP_MISS_W * SP_MISS_H; i++) {
        g->tiles[i] = wll;
        g->heights[i] = 0.0f;
    }

    /* Modular room chain: 3 rooms (Easy), 4 rooms (Normal), 5 rooms (Hard) + Side Mimic Vault */
    typedef struct { int cx, cz, rx, rz; } room_t;
    room_t rooms[6];
    int nrooms = 3 + (int)diff; /* 3, 4, or 5 main rooms */

    /* Mix room placements from seed so each style/diff mashup feels fresh yet 100% connected */
    bool flip_x = (rng_next() & 1u) != 0;
    rooms[0] = (room_t){ 9,  40, 5, 5 };                                    /* Entry Courtyard */
    rooms[1] = (room_t){ flip_x ? 35 : 13, 27, 6, 5 };                      /* Mashup Chamber A */
    rooms[2] = (room_t){ flip_x ? 16 : 34, 24, 6, 5 };                      /* Mashup Chamber B */
    rooms[3] = (room_t){ 24, 15, 7, 5 };                                    /* Gauntlet Hall */
    rooms[4] = (room_t){ flip_x ? 12 : 36, 10, 7, 6 };                      /* Boss Sanctum */
    if (nrooms == 3) rooms[2] = (room_t){ 35, 11, 7, 6 };                   /* Boss room on Easy */
    if (nrooms == 4) rooms[3] = (room_t){ 35, 11, 7, 6 };                   /* Boss room on Normal */

    for (int r = 0; r < nrooms; r++) {
        carve_rect(g, rooms[r].cx - rooms[r].rx, rooms[r].cz - rooms[r].rz,
                      rooms[r].cx + rooms[r].rx, rooms[r].cz + rooms[r].rz, flr);
        if (r > 0) {
            carve_corridor(g, rooms[r - 1].cx, rooms[r - 1].cz, rooms[r].cx, rooms[r].cz, flr);
        }
    }

    /* Optional Side Mimic Treasure Alcove on Normal & Hard */
    int mimic_rx = flip_x ? 38 : 9;
    int mimic_rz = 14;
    if (diff >= MDIFF_NORMAL) {
        carve_rect(g, mimic_rx - 4, mimic_rz - 4, mimic_rx + 4, mimic_rz + 4, flr);
        carve_corridor(g, rooms[1].cx, rooms[1].cz, mimic_rx, mimic_rz, flr);
    }

    /* Gentle organic height ripples in Forest/Cave (flat clean stone in Castle) */
    if (style != MSTYLE_CASTLE) {
        for (int z = 0; z < SP_MISS_H; z++) {
            for (int x = 0; x < SP_MISS_W; x++) {
                if (!tile_is_wall(g->tiles[z * SP_MISS_W + x])) {
                    g->heights[z * SP_MISS_W + x] = 0.14f * sinf(x * 0.35f) * cosf(z * 0.35f);
                }
            }
        }
    }

    build_terrain_mesh(g);

    /* Theme Props around room corners (leaving center lanes 100% open!) */
    for (int r = 0; r < nrooms; r++) {
        float rcx = (rooms[r].cx + 0.5f) * SP_TILE_SIZE;
        float rcz = (rooms[r].cz + 0.5f) * SP_TILE_SIZE;
        float ox = (rooms[r].rx - 1.5f) * SP_TILE_SIZE;
        float oz = (rooms[r].rz - 1.5f) * SP_TILE_SIZE;
        sp_prop_kind_t corner_prop = (style == MSTYLE_FOREST) ? PROP_PINE :
                                     (style == MSTYLE_CAVE)   ? PROP_STALAGMITE : PROP_PILLAR;
        add_prop(g, corner_prop, rcx - ox, rcz - oz, (float)((r * 90 +   0) % 360), 0.75f, true);
        add_prop(g, corner_prop, rcx + ox, rcz - oz, (float)((r * 90 +  90) % 360), 0.75f, true);
        add_prop(g, corner_prop, rcx - ox, rcz + oz, (float)((r * 90 + 180) % 360), 0.75f, true);
        add_prop(g, corner_prop, rcx + ox, rcz + oz, (float)((r * 90 + 270) % 360), 0.75f, true);
        /* Warm torch/lantern or glowing cave crystal in each room */
        add_prop(g, (style == MSTYLE_CAVE) ? PROP_CRYSTAL : PROP_LANTERN,
                 rcx - ox * 0.65f, rcz, 0.0f, 0.45f, true);
    }

    /* Spawn Return Portal right behind the player in Room 0 (always usable to extract!) */
    float start_x = (rooms[0].cx + 0.5f) * SP_TILE_SIZE;
    float start_z = (rooms[0].cz + 0.5f) * SP_TILE_SIZE;
    add_prop(g, PROP_PORTAL, start_x - 4.0f, start_z + 4.0f, 0.0f, 0.9f, false);

    /* Populate Enemies across Rooms 1..(nrooms-1) with style & difficulty mash-up! */
    for (int r = 1; r < nrooms - 1; r++) {
        int count = 3 + (int)diff;
        for (int k = 0; k < count; k++) {
            float ex = (rooms[r].cx + rng_range(-rooms[r].rx + 2, rooms[r].rx - 2)) * SP_TILE_SIZE;
            float ez = (rooms[r].cz + rng_range(-rooms[r].rz + 2, rooms[r].rz - 2)) * SP_TILE_SIZE;
            sp_enemy_kind_t ek;
            if (style == MSTYLE_FOREST) {
                static const sp_enemy_kind_t fpool[4] = { EN_SLIME_GREEN, EN_SLIME_BLUE, EN_SKEL_ARCHER, EN_SKEL_MAGE };
                ek = fpool[(k + (int)diff) & 3];
            } else if (style == MSTYLE_CAVE) {
                static const sp_enemy_kind_t cpool[4] = { EN_SKEL_SWORD, EN_SKEL_ARCHER, EN_SKEL_MAGE, EN_SLIME_BLUE };
                ek = cpool[(k + (int)diff) & 3];
            } else {
                static const sp_enemy_kind_t kpool[4] = { EN_DK_SWORD, EN_DK_XBOW, EN_SKEL_ARCHER, EN_DK_SWORD };
                ek = kpool[(k + (int)diff) & 3];
            }
            spawn_enemy(g, ek, ex, ez, false, false, (int)diff);
        }
    }

    /* Side Alcove Mimic Chest on Normal & Hard! */
    if (diff >= MDIFF_NORMAL) {
        spawn_enemy(g, EN_MIMIC, (mimic_rx + 0.5f) * SP_TILE_SIZE, (mimic_rz + 0.5f) * SP_TILE_SIZE, false, false, (int)diff);
    }

    /* Boss Chamber (Last Room) */
    room_t *br = &rooms[nrooms - 1];
    float bx = (br->cx + 0.5f) * SP_TILE_SIZE;
    float bz = (br->cz + 0.5f) * SP_TILE_SIZE;
    sp_enemy_kind_t boss_k;
    if (diff == MDIFF_HARD)        boss_k = EN_DREAD_LANCER; /* Joust-Pike Rushing Charge Boss! */
    else if (style == MSTYLE_CASTLE || diff == MDIFF_NORMAL) boss_k = EN_DK_CAPTAIN;
    else                           boss_k = EN_SKEL_BIG;     /* Bone-Quake Boss! */

    spawn_enemy(g, boss_k, bx, bz, true, false, (int)diff);
    /* Boss escort guards */
    spawn_enemy(g, (style == MSTYLE_CASTLE) ? EN_DK_XBOW : EN_SKEL_ARCHER, bx - 4.5f, bz + 3.0f, false, false, (int)diff);
    if (diff >= MDIFF_NORMAL) {
        spawn_enemy(g, (style == MSTYLE_FOREST) ? EN_SKEL_MAGE : EN_DK_SWORD, bx + 4.5f, bz + 3.0f, false, false, (int)diff);
    }

    g->px = start_x;
    g->pz = start_z;
    g->py = sp_world_height_at(g, g->px, g->pz);
    g->pyaw = 270.0f;
    g->cam_yaw = 270.0f;

    char msg[96];
    snprintf(msg, sizeof(msg), "%s [%s] Mission! Defeat the Boss!", sp_style_name(style), sp_diff_name(diff));
    sp_world_toast(g, msg);
}

/* ── Height & Collision Queries ─────────────────────────────────────────── */
float sp_world_height_at(const sp_game_t *g, float wx, float wz) {
    int tx = (int)floorf(wx / SP_TILE_SIZE);
    int tz = (int)floorf(wz / SP_TILE_SIZE);
    if (tx < 0) tx = 0; else if (tx >= g->map_w) tx = g->map_w - 1;
    if (tz < 0) tz = 0; else if (tz >= g->map_h) tz = g->map_h - 1;
    return g->heights[tz * g->map_w + tx];
}

bool sp_world_is_walkable(const sp_game_t *g, float wx, float wz, float radius) {
    float pts[5][2] = {
        { wx, wz }, { wx - radius, wz }, { wx + radius, wz },
        { wx, wz - radius }, { wx, wz + radius },
    };
    for (int i = 0; i < 5; i++) {
        int tx = (int)floorf(pts[i][0] / SP_TILE_SIZE);
        int tz = (int)floorf(pts[i][1] / SP_TILE_SIZE);
        if (tx < 1 || tx >= g->map_w - 1 || tz < 1 || tz >= g->map_h - 1) return false;
        uint8_t t = g->tiles[tz * g->map_w + tx];
        if (t == TILE_OCEAN || tile_is_wall(t)) return false;
    }
    for (int i = 0; i < g->nprops; i++) {
        const sp_prop_t *p = &g->props[i];
        if (!p->solid || p->radius <= 0.0f) continue;
        float dx = wx - p->x, dz = wz - p->z;
        float rr = radius + p->radius;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    return true;
}

/* ── Day/Night Cycle, Sky Gradient & Weather ────────────────────────────── */
static int s_sky_top[3] = { 62, 138, 224 };
static int s_sky_bot[3] = { 172, 214, 246 };

void sp_world_sky_row(uint16_t *row, int y, int w, void *ctx) {
    const sp_game_t *g = (const sp_game_t *)ctx;
    int h = g->fb_h > 0 ? g->fb_h : 600;
    float t = (float)y / (float)(h > 1 ? h - 1 : 1);
    if (t > 1.0f) t = 1.0f;
    int r = (int)(s_sky_top[0] + (s_sky_bot[0] - s_sky_top[0]) * t);
    int gr = (int)(s_sky_top[1] + (s_sky_bot[1] - s_sky_top[1]) * t);
    int b = (int)(s_sky_top[2] + (s_sky_bot[2] - s_sky_top[2]) * t);
    uint16_t c = sp_rgb565(r, gr, b);
    for (int x = 0; x < w; x++) row[x] = c;
}

void sp_world_update_env(sp_game_t *g, float dt) {
    /* Gentle day/night cycle: 24 in-game hours = ~4 real minutes (0.10 hr/sec) */
    g->time_of_day += dt * 0.10f;
    if (g->time_of_day >= 24.0f) {
        g->time_of_day -= 24.0f;
        g->day_count++;
    }

    /* Weather transitions naturally every ~75 seconds */
    g->weather_timer -= dt;
    if (g->weather_timer <= 0.0f) {
        g->weather = (sp_weather_t)(rng_next() % WEATHER_COUNT);
        g->weather_timer = 65.0f + (float)(rng_next() % 45);
    }

    e3d_params *pm = e3d_params_get(g->e3d);
    e3d_light  *lt = e3d_light_get(g->e3d);

    if (g->zone == ZONE_INN) {
        s_sky_top[0] = 38; s_sky_top[1] = 28; s_sky_top[2] = 22;
        s_sky_bot[0] = 66; s_sky_bot[1] = 46; s_sky_bot[2] = 32;
        pm->ambient = 0.56f; pm->diffuse = 0.62f;
        pm->fog_density = 0.008f; pm->fog_rgb565 = sp_rgb565(56, 40, 28);
        pm->dark_halo = false;
        lt->pos[0] = 16.0f; lt->pos[1] = 12.0f; lt->pos[2] = 12.0f;
        lt->r = 255; lt->g = 228; lt->b = 186;
        return;
    }

    if (g->zone == ZONE_MISSION) {
        if (g->mission_style == MSTYLE_CAVE) {
            s_sky_top[0] = 12; s_sky_top[1] = 14; s_sky_top[2] = 24;
            s_sky_bot[0] = 26; s_sky_bot[1] = 30; s_sky_bot[2] = 46;
            pm->ambient = 0.34f; pm->diffuse = 0.72f;
            pm->fog_density = 0.022f; pm->fog_rgb565 = sp_rgb565(22, 26, 40);
            pm->dark_halo = true; pm->dark_min = 12;
            lt->r = 188; lt->g = 216; lt->b = 255;
        } else if (g->mission_style == MSTYLE_CASTLE) {
            s_sky_top[0] = 22; s_sky_top[1] = 20; s_sky_top[2] = 32;
            s_sky_bot[0] = 48; s_sky_bot[1] = 40; s_sky_bot[2] = 56;
            pm->ambient = 0.42f; pm->diffuse = 0.70f;
            pm->fog_density = 0.016f; pm->fog_rgb565 = sp_rgb565(42, 36, 50);
            pm->dark_halo = true; pm->dark_min = 16;
            lt->r = 255; lt->g = 216; lt->b = 176;
        } else {
            s_sky_top[0] = 38; s_sky_top[1] = 86; s_sky_top[2] = 74;
            s_sky_bot[0] = 86; s_sky_bot[1] = 132; s_sky_bot[2] = 104;
            pm->ambient = 0.46f; pm->diffuse = 0.68f;
            pm->fog_density = 0.014f; pm->fog_rgb565 = sp_rgb565(74, 112, 92);
            pm->dark_halo = false;
            lt->r = 236; lt->g = 252; lt->b = 212;
        }
        lt->pos[0] = g->px + 10.0f; lt->pos[1] = 18.0f; lt->pos[2] = g->pz - 10.0f;
    /* Apply Brightness inside Missions too */
    {
        static const float br_tbl[5] = { 0.60f, 0.80f, 1.00f, 1.22f, 1.48f };
        float br = br_tbl[g->brightness_lvl < 5 ? g->brightness_lvl : 2];
        pm->ambient *= br;
        pm->diffuse *= br;
        if (pm->ambient > 1.15f) pm->ambient = 1.15f;
        if (pm->diffuse > 1.25f) pm->diffuse = 1.25f;
    }
        if (g->fog_mode == 0) pm->fog_density = 0.0f;
        else if (g->fog_mode == 1) pm->fog_density *= 1.55f;
        else if (g->fog_mode == 3) pm->fog_density *= 0.65f;
        return;
    }

    /* Sprawl Isle outdoor Day/Night sky + lighting */
    float hr = g->time_of_day;
    float sun = sinf((hr - 6.0f) * (3.1415926f / 12.0f)); /* +1 at noon, -1 at midnight */
    if (sun > 0.15f) {
        /* Daytime */
        float d = sun;
        s_sky_top[0] = (int)(36 + 34 * d);
        s_sky_top[1] = (int)(92 + 64 * d);
        s_sky_top[2] = (int)(168 + 64 * d);
        s_sky_bot[0] = (int)(134 + 54 * d);
        s_sky_bot[1] = (int)(182 + 44 * d);
        s_sky_bot[2] = (int)(224 + 28 * d);
        pm->ambient = 0.44f + 0.16f * d;
        pm->diffuse = 0.68f;
        pm->dark_halo = false;
        lt->r = 255; lt->g = 248; lt->b = 228;
    } else if (sun > -0.18f) {
        /* Golden Dawn / Dusk */
        s_sky_top[0] = 92;  s_sky_top[1] = 66;  s_sky_top[2] = 118;
        s_sky_bot[0] = 236; s_sky_bot[1] = 138; s_sky_bot[2] = 88;
        pm->ambient = 0.38f;
        pm->diffuse = 0.62f;
        pm->dark_halo = false;
        lt->r = 255; lt->g = 192; lt->b = 132;
    } else {
        /* Crisp Starry Moonlit Night with gentle warm village lantern halos (NO green blowout!) */
        s_sky_top[0] = 12; s_sky_top[1] = 20; s_sky_top[2] = 44;
        s_sky_bot[0] = 26; s_sky_bot[1] = 40; s_sky_bot[2] = 74;
        pm->ambient = 0.34f;
        pm->diffuse = 0.50f;
        pm->dark_halo = true;
        pm->dark_min = 16; /* 50% moonlit baseline so night stays clean & readable */
        lt->r = 186; lt->g = 204; lt->b = 246;
    }

    if (g->weather == WEATHER_DRIZZLE || g->weather == WEATHER_FOGGY) {
        s_sky_top[0] = (s_sky_top[0] * 7 + 110 * 3) / 10;
        s_sky_top[1] = (s_sky_top[1] * 7 + 120 * 3) / 10;
        s_sky_top[2] = (s_sky_top[2] * 7 + 132 * 3) / 10;
    }
    /* Apply user Brightness / Darkness adjustment (60% / 80% / 100% / 120% / 145%) across sky & lighting! */
    static const float br_tbl[5] = { 0.60f, 0.80f, 1.00f, 1.22f, 1.48f };
    float br = br_tbl[g->brightness_lvl < 5 ? g->brightness_lvl : 2];
    if (br != 1.0f) {
        pm->ambient *= br;
        pm->diffuse *= br;
        if (pm->ambient > 1.15f) pm->ambient = 1.15f;
        if (pm->diffuse > 1.25f) pm->diffuse = 1.25f;
        int dmin = (int)((float)pm->dark_min * br);
        if (dmin < 4) dmin = 4; else if (dmin > 30) dmin = 30;
        pm->dark_min = dmin;
        for (int c = 0; c < 3; c++) {
            int st = (int)((float)s_sky_top[c] * br);
            int sb = (int)((float)s_sky_bot[c] * br);
            s_sky_top[c] = (st > 255) ? 255 : (st < 4 ? 4 : st);
            s_sky_bot[c] = (sb > 255) ? 255 : (sb < 4 ? 4 : sb);
        }
    }
    if (g->fog_mode == 0) {
        pm->fog_density = 0.0f;
    } else {
        static const float fog_tbl[4] = { 0.0f, 0.036f, 0.018f, 0.0085f };
        float fd = fog_tbl[g->fog_mode < 4 ? g->fog_mode : 2];
        if (g->weather == WEATHER_FOGGY) fd *= 1.35f;
        else if (g->weather == WEATHER_DRIZZLE) fd *= 1.15f;
        pm->fog_density = fd;
    }
    pm->fog_rgb565 = sp_rgb565(s_sky_bot[0], s_sky_bot[1], s_sky_bot[2]);
    lt->pos[0] = g->px + 30.0f * cosf(hr * 0.26f);
    lt->pos[1] = 42.0f;
    lt->pos[2] = g->pz + 30.0f * sinf(hr * 0.26f);
}

/* ── Persistent Adventurer Save / Continue (/sd/apps/sprawl_isle_save.bin) ─ */
#define SP_SAVE_MAGIC 0x53505356u /* "SPSV" */
#define SP_SAVE_PATH  "/sd/apps/sprawl_isle_save.bin"
#define SP_NAME_PATH  "/sd/apps/sprawl_player_name.txt"

bool sp_world_save_name(const sp_game_t *g) {
    if (!g || !g->player_name[0]) return false;
    FILE *f = fopen(SP_NAME_PATH, "wb");
    if (!f) return false;
    size_t len = strlen(g->player_name);
    size_t nw = fwrite(g->player_name, 1, len, f);
    fclose(f);
    return nw == len;
}

bool sp_world_load_name(sp_game_t *g) {
    if (!g) return false;
    FILE *f = fopen(SP_NAME_PATH, "rb");
    if (!f) return false;
    char buf[32];
    memset(buf, 0, sizeof(buf));
    size_t nr = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (nr == 0) return false;
    while (nr > 0 && (buf[nr - 1] == '\r' || buf[nr - 1] == '\n' || buf[nr - 1] == ' ' || buf[nr - 1] == '\t')) {
        buf[--nr] = '\0';
    }
    if (nr == 0) return false;
    snprintf(g->player_name, sizeof(g->player_name), "%.14s", buf);
    return true;
}

typedef struct {
    uint32_t magic;
    uint32_t version;
    char     player_name[16];
    uint8_t  zone;
    uint8_t  hero_class;
    uint8_t  weather;
    uint8_t  pad0;
    float    px, pz, pyaw, cam_yaw;
    int      hp, max_hp, gold, coffee, potions;
    int      weapon_tier, armor_tier;
    int      loot[LOOT_COUNT];
    int      missions_cleared[MSTYLE_COUNT][MDIFF_COUNT];
    float    time_of_day;
    int      day_count;
    int      render_scale;
    int      aa_mode;
    uint8_t  show_fps;
    uint8_t  pad1[3];
    int      level;
    int      xp;
    int      xp_next;
    int      monsters_slain;
} sp_save_data_t;

bool sp_world_save_game(const sp_game_t *g) {
    sp_save_data_t d;
    memset(&d, 0, sizeof(d));
    d.magic = SP_SAVE_MAGIC;
    d.version = 3;
    snprintf(d.player_name, sizeof(d.player_name), "%s", g->player_name);
    d.zone = (uint8_t)(g->zone == ZONE_MISSION ? ZONE_ISLAND : g->zone);
    d.hero_class = (uint8_t)g->hero_class;
    d.weather = (uint8_t)g->weather;
    d.px = (g->zone == ZONE_MISSION) ? 132.0f : g->px;
    d.pz = (g->zone == ZONE_MISSION) ? 60.0f  : g->pz;
    d.pyaw = g->pyaw;
    d.cam_yaw = g->cam_yaw;
    d.hp = g->hp; d.max_hp = g->max_hp;
    d.gold = g->gold; d.coffee = g->coffee; d.potions = g->potions;
    d.weapon_tier = g->weapon_tier; d.armor_tier = g->armor_tier;
    memcpy(d.loot, g->loot, sizeof(d.loot));
    memcpy(d.missions_cleared, g->missions_cleared, sizeof(d.missions_cleared));
    d.time_of_day = g->time_of_day;
    d.day_count = g->day_count;
    d.render_scale = g->render_scale;
    d.aa_mode = g->aa_mode;
    d.show_fps = g->show_fps ? 1 : 0;
    d.level = g->level > 0 ? g->level : 1;
    d.xp = g->xp;
    d.xp_next = g->xp_next >= 50 ? g->xp_next : 100;
    d.monsters_slain = g->monsters_slain;

    FILE *f = fopen(SP_SAVE_PATH, "wb");
    if (!f) return false;
    size_t nw = fwrite(&d, 1, sizeof(d), f);
    fclose(f);
    sp_world_save_name(g);
    return nw == sizeof(d);
}

bool sp_world_load_save(sp_game_t *g) {
    FILE *f = fopen(SP_SAVE_PATH, "rb");
    if (!f) return false;
    sp_save_data_t d;
    memset(&d, 0, sizeof(d));
    size_t nr = fread(&d, 1, sizeof(d), f);
    fclose(f);
    size_t v2_sz = offsetof(sp_save_data_t, level);
    if (d.magic != SP_SAVE_MAGIC || !((d.version == 2 && nr >= v2_sz) || (d.version == 3 && nr == sizeof(d)))) return false;

    if (d.player_name[0]) snprintf(g->player_name, sizeof(g->player_name), "%.14s", d.player_name);
    g->hero_class = (d.hero_class < CLASS_COUNT) ? (sp_class_t)d.hero_class : CLASS_FIGHTER;
    g->weather = (d.weather < WEATHER_COUNT) ? (sp_weather_t)d.weather : WEATHER_CLEAR;
    g->max_hp = d.max_hp >= 100 ? d.max_hp : 100;
    g->hp = d.hp > 0 ? d.hp : g->max_hp;
    if (g->hp > g->max_hp) g->hp = g->max_hp;
    g->gold = d.gold; g->coffee = d.coffee; g->potions = d.potions;
    g->weapon_tier = d.weapon_tier; g->armor_tier = d.armor_tier;
    memcpy(g->loot, d.loot, sizeof(g->loot));
    memcpy(g->missions_cleared, d.missions_cleared, sizeof(g->missions_cleared));
    g->time_of_day = (d.time_of_day >= 0.0f && d.time_of_day < 24.0f) ? d.time_of_day : 10.5f;
    g->day_count = d.day_count >= 1 ? d.day_count : 1;
    if (d.render_scale >= 50 && d.render_scale <= 100) g->render_scale = d.render_scale;
    g->aa_mode = d.aa_mode ? 1 : 0;
    g->show_fps = (d.show_fps != 0);
    g->level = (d.version >= 3 && d.level >= 1) ? d.level : 1;
    g->xp = (d.version >= 3 && d.xp >= 0) ? d.xp : 0;
    g->xp_next = (d.version >= 3 && d.xp_next >= 50) ? d.xp_next : (100 + (g->level - 1) * 45);
    g->monsters_slain = (d.version >= 3 && d.monsters_slain >= 0) ? d.monsters_slain : 0;

    if (d.zone == ZONE_INN) {
        sp_world_load_inn(g);
        g->px = d.px; g->pz = d.pz; g->py = 0.0f;
    } else {
        sp_world_load_island(g, d.px, d.pz);
    }
    g->pyaw = d.pyaw;
    g->cam_yaw = d.cam_yaw;
    return true;
}
