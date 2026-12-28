/*
 * sprawl_world.c — Stretched Sprawl Isle + surrounding water ONLY,
 * Enterable 4-Bed Harbor Inn, and 3x3 Mash-Up Missions with verified pathing.
 */
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "sprawl_custom_map.h"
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
    { "Antidote Herb", 12,  false },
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
    static const struct { const char *title; const char *body; } lore[SP_PLAQUE_COUNT] = {
        /* 0..11: Original AI Island (The Sprawl) Landmarks */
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

        /* 12..39: World Landmarks & Mundane Curiosity Plaques (Seafoa, Vampire Isle, Continent, Space!) */
        { "Seafoa Pier Post",  "Salt-crusted bollard: three ferries a day, zero sea-monster refunds." },
        { "Mayor's Ramble",    "Engraved by Mayor Hammond: 'InGen? Labyrinth? Laboratory? Yes!'" },
        { "Herbalist Barrel",  "Smells faintly of mint and spider-antidote. Definitely not pickles." },
        { "Old Coastal Rock",  "This boulder has been sitting here longer than the town charter." },
        { "Guild Desk Notice", "Bunny Receptionist Rule #1: Ring the bell twice for Adventurer Contracts!" },
        { "Suspicious Crate",  "The cake is a lie. Someone bolted brass to a plain crate just to warn you." },
        { "Whispered Rumor",   "Psst! Secret plaques hide in hard-to-reach places — find one for a Follower Ticket!" },
        { "Lantern Post #7",   "Local moths voted this iron lamp post the #1 tourist destination." },
        { "Mirehaven Fence",   "Moss grows on the north side, south side, and honestly everywhere in the mire." },
        { "Hollow Rest Bench", "Reserved for tired feet, brooding poets, and polite nocturnal neighbors." },
        { "Bog Barrel",        "Definitely not a Mimic. Probably. Do not knock three times." },
        { "Castle Courtyard",  "Count Vaelor naps upstairs by day and takes the throne after sunset." },
        { "Ironspire Valve",   "Brass Steam Valve #42: Turn left for whistles, right for espresso." },
        { "Clockwork Crate",   "Stamped 'Property of Cogswell Gearworks — Contains 99% Spare Springs.'" },
        { "River Bridge Post", "Troll toll officially waived on Tuesdays and holidays." },
        { "Highkeep Well",     "Toss a copper coin in; local knights claim it sharpens swordsmanship." },
        { "Knight's Stable",   "Please do not feed the warhorses espresso. Last time took three days." },
        { "Silverleaf Trunk",  "Carved into ancient bark: 'Count the rings and you owe the elves tea.'" },
        { "Woodland Bench",    "A quiet mossy seat where arrows are fletched and songs begin." },
        { "Yukimi Cedar Post", "Leave your sword by the snowbank; hot springs cure everything else." },
        { "Snowy Lantern",     "Still warm to the touch even when mountain flurries drift past." },
        { "Khem-Sands Pillar", "Sun-baked sandstone: 'Hydrate first, argue with desert lamia never.'" },
        { "Bazaar Spice Jar",  "Warning: Cardamom blend rated 'Mild' by locals, 'Volcanic' by tourists." },
        { "Crossroads Sign",   "Three roads meet here: grab a tent, a coffee, or a better map." },
        { "Outpost Hearth",    "Travelers who stop to read tiny brass plates tend to survive longer." },
        { "Launchpad Warning", "Gnomish Safety Rule #1: Duck when the rocket makes a kazoo noise." },
        { "Tin Bulkhead",      "Riveted by Gnome Engineers: 'If it rattles, that means it is working!'" },
        { "Discworld Window",  "Look closely outside — four elephants? A great turtle? Ask a gnome!" },

        /* 40..47: 8 SECRET PLAQUES in Hard-to-Reach Places (Exploration Incentive -> Follower Tickets!) */
        { "Secret: Seafoa Peak",    "SECRET PLAQUE! You climbed Seafoa's steepest overlook — true explorer!" },
        { "Secret: Labyrinth Rim",  "SECRET PLAQUE! Tucked on the rocky ridge above the Spider Labyrinth!" },
        { "Secret: Mire Cliff",     "SECRET PLAQUE! Perched at the mistiest northern crag of Vampire Island!" },
        { "Secret: Volcano Crest",  "SECRET PLAQUE! Scorching views from the high volcanic rim of Khem-Sands!" },
        { "Secret: Frost Summit",   "SECRET PLAQUE! Above the Yukimi snowline where only bold climbers tread!" },
        { "Secret: Fork Overlook",  "SECRET PLAQUE! Hidden high above the Silverleaf river fork!" },
        { "Secret: Blast Zone",     "SECRET PLAQUE! Behind the Gnomish Rocket gantry — smell that gunpowder!" },
        { "Secret: Aether Airlock", "SECRET PLAQUE! Wedged behind the Gnome Station airlock in deep space!" },
    };
    int id = (plaque_id >= 0 && plaque_id < SP_PLAQUE_COUNT) ? plaque_id : 0;
    if (out_title) *out_title = lore[id].title;
    return lore[id].body;
}

int sp_plaques_found_count(const sp_game_t *g) {
    int c = 0;
    uint64_t m = g->plaques_found_mask;
    for (int i = 0; i < SP_PLAQUE_COUNT; i++) {
        if (m & (1ULL << i)) c++;
    }
    return c;
}

bool sp_world_record_plaque_found(sp_game_t *g, int plaque_id) {
    if (plaque_id < 0 || plaque_id >= SP_PLAQUE_COUNT) return false;
    uint64_t bit = (1ULL << plaque_id);
    if (g->plaques_found_mask & bit) return false; /* already discovered */
    g->plaques_found_mask |= bit;
    int cnt = sp_plaques_found_count(g);
    int bonus_tickets = 0;
    bool is_secret = (plaque_id >= SP_SECRET_PLAQUE_FIRST);
    if (is_secret && !(g->plaque_reward_mask & 1u)) {
        g->plaque_reward_mask |= 1u;
        bonus_tickets += 1;
    }
    if (cnt >= 10 && !(g->plaque_reward_mask & 2u)) {
        g->plaque_reward_mask |= 2u;
        bonus_tickets += 1;
    }
    if (cnt >= 25 && !(g->plaque_reward_mask & 4u)) {
        g->plaque_reward_mask |= 4u;
        bonus_tickets += 1;
    }
    if (cnt >= SP_PLAQUE_COUNT && !(g->plaque_reward_mask & 8u)) {
        g->plaque_reward_mask |= 8u;
        bonus_tickets += 2;
        g->gold += 500;
    }
    if (bonus_tickets > 0) {
        int nt = (int)g->follower_tickets + bonus_tickets;
        g->follower_tickets = (uint8_t)(nt > 99 ? 99 : nt);
    }
    sp_world_save_game(g);
    return true;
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
    for (int i = 0; i < SP_MAX_CHUNKS; i++) {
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

static uint8_t tile_to_tex(const sp_game_t *g, uint8_t t) {
    bool is_grotto = (g && g->is_underground && g->map_theme == 1);
    switch (t) {
        case TILE_OCEAN:        return TEX_OCEAN;
        case TILE_SAND:         return TEX_SAND;
        case TILE_GRASS:        return TEX_GRASS;
        case TILE_WILD_GRASS:   return TEX_WILD_GRASS;
        case TILE_PATH:         return TEX_PATH;
        case TILE_FARM:         return TEX_FARM;
        case TILE_WOOD_FLOOR:   return TEX_WOOD_FLOOR;
        case TILE_FOREST_FLOOR: return TEX_FOREST_FLOOR;
        case TILE_CAVE_FLOOR:   return is_grotto ? TEX_GROTTO_FLOOR : TEX_CAVE_FLOOR;
        case TILE_CASTLE_FLOOR: return TEX_CASTLE_FLOOR;
        case TILE_WALL_STONE:   return TEX_STONE_WALL;
        case TILE_WALL_WOOD:    return TEX_TIMBER_WALL;
        case TILE_WALL_FOREST:  return TEX_FOREST_FLOOR;
        case TILE_WALL_CAVE:    return is_grotto ? TEX_GROTTO_WALL : TEX_CAVE_WALL;
        case TILE_WALL_CASTLE:  return (g && g->is_space_station) ? TEX_GNOME_HULL : TEX_CASTLE_WALL;
        case TILE_FENCE:        return (g && g->is_space_station) ? TEX_SP_BRASS : TEX_TIMBER_WALL;
        case TILE_SPARSE_PATH:  return TEX_SPARSE_PATH;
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

#define SP_WATER_Y          (-0.25f)  /* Continuous flat ocean plane over descending terrain! */
#define SP_WATER_WADE_MIN_Y (-1.05f)  /* Half-in / half-out wading depth cutoff (0.80m below surface) */

/* Smooth coastal seabed shelf under the flat ocean plane so beaches & steep mountains intersect water cleanly! */
static void prepare_coastal_seabed(sp_game_t *g) {
    if (g->zone != ZONE_ISLAND || g->is_underground) return;
    int W = g->map_w, H = g->map_h;
    for (int z = 0; z < H; z++) {
        for (int x = 0; x < W; x++) {
            int idx = z * W + x;
            if (g->tiles[idx] != TILE_OCEAN) continue;
            int min_d = 3;
            for (int dz = -2; dz <= 2; dz++) {
                int nz = z + dz;
                if (nz < 0 || nz >= H) continue;
                for (int dx = -2; dx <= 2; dx++) {
                    int nx = x + dx;
                    if (nx < 0 || nx >= W) continue;
                    if (g->tiles[nz * W + nx] != TILE_OCEAN) {
                        int d = (abs(dx) > abs(dz)) ? abs(dx) : abs(dz);
                        if (d < min_d) min_d = d;
                    }
                }
            }
            if (min_d == 1)      g->heights[idx] = -0.52f; /* Knee-deep surf shelf */
            else if (min_d == 2) g->heights[idx] = -1.18f; /* Crosses half-in/half-out -1.05m cutoff */
            else                 g->heights[idx] = -1.75f; /* Deep ocean floor */
        }
    }
}

/* Deterministic edge-matched rock relief for irregular cave/grotto walls!
 * Corner offsets depend ONLY on shared world grid vertex (gx, gz) so ALL 4 sides match with ZERO cracks! */
static void cave_pillar_offset(int gx, int gz, bool is_grotto, float *dx, float *dz) {
    uint32_t h = (uint32_t)gx * 73856093u ^ (uint32_t)gz * 19349663u ^ (is_grotto ? 0x5A3Cu : 0xA519u);
    h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
    float amp = is_grotto ? 0.18f : 0.26f;
    float fx = ((float)(h & 255u) / 127.5f) - 1.0f;
    float fz = ((float)((h >> 8) & 255u) / 127.5f) - 1.0f;
    *dx = fx * amp;
    *dz = fz * amp;
}

/* Build chunked smooth-shaded terrain with GREEDY 2x2 FLAT-TILE MERGING, Seabed & Irregular Cave Walls! */
static e3d_mesh *build_terrain_chunk(sp_game_t *g, int x_start, int z_start, int x_end, int z_end) {
    int W = g->map_w, H = g->map_h;
    int cw = x_end - x_start;
    uint8_t used[16 * 16];
    memset(used, 0, sizeof(used));

    /* Pass 1: count exact merged quads + wall quads (irregular TILE_WALL_CAVE uses 4 sculpted quads/face!) */
    int total_quads = 0;
    for (int z = z_start; z < z_end; z++) {
        for (int x = x_start; x < x_end; x++) {
            int lidx = (z - z_start) * cw + (x - x_start);
            if (used[lidx]) continue;
            uint8_t t = g->tiles[z * W + x];
            if (g->zone == ZONE_ISLAND && !g->is_underground && t == TILE_OCEAN && g->heights[z * W + x] <= -1.40f) {
                used[lidx] = 1; continue;
            }
            if (tile_is_wall(t)) {
                used[lidx] = 1;
                total_quads++;
                int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; k++) {
                    int nx = x + dx[k], nz = z + dz[k];
                    if (nx < 0 || nx >= W || nz < 0 || nz >= H || !tile_is_wall(g->tiles[nz * W + nx]))
                        total_quads += (t == TILE_WALL_CAVE) ? 4 : 1;
                }
            } else {
                float h0 = g->heights[z * W + x];
                int rw = 1, rh = 1;
                /* Cap greedy merge at 2x2 overland (and 1x1 underground) so affine quads never warp/panel near feet! */
                int max_m = g->is_underground ? 1 : 2;
                if (max_m > 1 && tile_is_flat_mergeable(g, x, z, t, h0)) {
                    while (rw < max_m && x + rw < x_end && !used[(z - z_start) * cw + (x + rw - x_start)] &&
                           tile_is_flat_mergeable(g, x + rw, z, t, h0)) rw++;
                    while (rh < max_m && z + rh < z_end) {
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
            if (g->zone == ZONE_ISLAND && !g->is_underground && t == TILE_OCEAN && g->heights[z * W + x] <= -1.40f) {
                used[lidx] = 1; continue;
            }

            /* Underwater coastal seabed renders as sandy/rocky floor underneath the flat ocean water plane! */
            uint8_t tex = (!g->is_underground && t == TILE_OCEAN) ? TEX_SAND : tile_to_tex(g, t);
            if (!tile_is_wall(t)) {
                float h00 = g->heights[z * W + x];
                int rw = 1, rh = 1;
                int max_m = g->is_underground ? 1 : 2;
                if (max_m > 1 && tile_is_flat_mergeable(g, x, z, t, h00)) {
                    while (rw < max_m && x + rw < x_end && !used[(z - z_start) * cw + (x + rw - x_start)] &&
                           tile_is_flat_mergeable(g, x + rw, z, t, h00)) rw++;
                    while (rh < max_m && z + rh < z_end) {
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

                /* Shallow wadeable grotto water stitched seamlessly at -0.10m (zero land-to-water gaps!) */
                if (g->is_underground && t == TILE_OCEAN) h00 = -0.10f;
                float x0 = x * SP_TILE_SIZE, x1 = (x + rw) * SP_TILE_SIZE;
                float z0 = z * SP_TILE_SIZE, z1 = (z + rh) * SP_TILE_SIZE;
                float h10 = h00, h01 = h00, h11 = h00;
                if (rw == 1 && x + 1 < W) {
                    uint8_t nt = g->tiles[z * W + (x + 1)];
                    if (!tile_is_wall(nt)) h10 = (g->is_underground && nt == TILE_OCEAN) ? -0.10f : g->heights[z * W + (x + 1)];
                }
                if (rh == 1 && z + 1 < H) {
                    uint8_t nt = g->tiles[(z + 1) * W + x];
                    if (!tile_is_wall(nt)) h01 = (g->is_underground && nt == TILE_OCEAN) ? -0.10f : g->heights[(z + 1) * W + x];
                }
                if (rw == 1 && rh == 1 && x + 1 < W && z + 1 < H) {
                    uint8_t nt = g->tiles[(z + 1) * W + (x + 1)];
                    if (!tile_is_wall(nt)) h11 = (g->is_underground && nt == TILE_OCEAN) ? -0.10f : g->heights[(z + 1) * W + (x + 1)];
                }

                float dh_max = fabsf(h10 - h00);
                float d2 = fabsf(h01 - h00); if (d2 > dh_max) dh_max = d2;
                float d3 = fabsf(h11 - h00); if (d3 > dh_max) dh_max = d3;
                float d4 = fabsf(h11 - h10); if (d4 > dh_max) dh_max = d4;
                float d5 = fabsf(h11 - h01); if (d5 > dh_max) dh_max = d5;
                bool is_cliff = (!g->is_underground && t != TILE_PATH && dh_max >= 1.55f);

                int s00 = 232 + (int)(sinf(x * 0.45f) * cosf(z * 0.45f) * 18.0f);
                int s10 = 232 + (int)(sinf((x + rw) * 0.45f) * cosf(z * 0.45f) * 18.0f);
                int s01 = 232 + (int)(sinf(x * 0.45f) * cosf((z + rh) * 0.45f) * 18.0f);
                int s11 = 232 + (int)(sinf((x + rw) * 0.45f) * cosf((z + rh) * 0.45f) * 18.0f);
                if (is_cliff) { s00 = (s00 * 80) / 100; s10 = (s10 * 80) / 100; s01 = (s01 * 80) / 100; s11 = (s11 * 80) / 100; }

                int v0 = vi++; m->pos[v0][0] = x0; m->pos[v0][1] = h00; m->pos[v0][2] = z0; vsh[v0] = (uint8_t)s00;
                int v1 = vi++; m->pos[v1][0] = x1; m->pos[v1][1] = h10; m->pos[v1][2] = z0; vsh[v1] = (uint8_t)s10;
                int v2 = vi++; m->pos[v2][0] = x1; m->pos[v2][1] = h11; m->pos[v2][2] = z1; vsh[v2] = (uint8_t)s11;
                int v3 = vi++; m->pos[v3][0] = x0; m->pos[v3][1] = h01; m->pos[v3][2] = z1; vsh[v3] = (uint8_t)s01;

                /* Steep cliff rock-cut texture + Alpine snow/rock tinting for tall peaks!
                 * Full-relief 1:1 Continent maps (map_w > 320, non-sea) scale rock/snow bands to 29m/48m! */
                bool hi_rel = (g->map_w > 320 && g->is_custom_map && strstr(g->custom_map_file, "sea") == NULL);
                float rock_y = hi_rel ? 24.5f : 9.0f;
                float snow_y = hi_rel ? 41.0f : 13.5f;
                uint8_t cr = 255, cg = 255, cb = 255;
                uint8_t use_tex = tex;
                if (is_cliff) {
                    use_tex = (g->map_theme == 5) ? TEX_STONE_WALL : TEX_CAVE_WALL;
                    cr = 172; cg = 166; cb = 176;
                } else if (h00 > snow_y && (t == TILE_GRASS || t == TILE_WILD_GRASS)) {
                    use_tex = 0; cr = 236; cg = 240; cb = 248;
                } else if (h00 > rock_y && (t == TILE_GRASS || t == TILE_WILD_GRASS)) {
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
                /* Solid dungeon/interior walls anchor cleanly below pond floor (-0.55m -> 4.2m) so ZERO floating gap! */
                float yb = (t == TILE_FENCE) ? g->heights[z * W + x] : (g->is_underground ? -0.55f : (g->heights[z * W + x] - 0.15f));
                float yt = (t == TILE_FENCE) ? (yb + 0.95f) :
                           (g->is_underground ? ((t == TILE_WALL_WOOD) ? 3.2f : 4.2f) : (g->heights[z * W + x] + (t == TILE_WALL_WOOD ? 3.2f : 3.8f)));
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

                /* Exposed wall sides (outward normal — irregular sculpted organic rock for TILE_WALL_CAVE!) */
                int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
                bool is_grotto = (g->is_underground && g->map_theme == 1);
                for (int k = 0; k < 4; k++) {
                    int nx = x + dx[k], nz = z + dz[k];
                    if (nx >= 0 && nx < W && nz >= 0 && nz < H && tile_is_wall(g->tiles[nz * W + nx])) continue;
                    float ax, az, bx, bz;
                    int gax, gaz, gbx, gbz;
                    if (k == 0)      { ax = x1; az = z0; bx = x1; bz = z1; gax = x + 1; gaz = z;     gbx = x + 1; gbz = z + 1; }
                    else if (k == 1) { ax = x0; az = z1; bx = x0; bz = z0; gax = x;     gaz = z + 1; gbx = x;     gbz = z;     }
                    else if (k == 2) { ax = x1; az = z1; bx = x0; bz = z1; gax = x + 1; gaz = z + 1; gbx = x;     gbz = z + 1; }
                    else             { ax = x0; az = z0; bx = x1; bz = z0; gax = x;     gaz = z;     gbx = x + 1; gbz = z;     }
                    if (t == TILE_WALL_CAVE) {
                        /* Edge-matched 3x3 sculpted cave rock relief (4 rotated variants, matching edges on all 4 sides!):
                         * - Merfolk Grotto: smooth rounded sea-carved arches & tidal hollows
                         * - Spider Cave: jagged angular volcanic crags & overhangs */
                        float pax, paz, pbx, pbz;
                        cave_pillar_offset(gax, gaz, is_grotto, &pax, &paz);
                        cave_pillar_offset(gbx, gbz, is_grotto, &pbx, &pbz);
                        float nx_f = (float)dx[k], nz_f = (float)dz[k];
                        int rot_var = (int)(((uint32_t)x * 7u + (uint32_t)z * 13u + (uint32_t)k) & 3u);
                        static const float grotto_prof[4] = {  0.34f, -0.14f,  0.22f,  0.10f };
                        static const float spider_prof[4] = {  0.46f, -0.22f,  0.34f, -0.10f };
                        static const float y_bias[4]      = {  0.18f, -0.22f,  0.08f, -0.12f };
                        float belly = is_grotto ? grotto_prof[rot_var] : spider_prof[rot_var];
                        float ym = yb + (yt - yb) * 0.48f;
                        float ymc = ym + (is_grotto ? y_bias[rot_var] * 0.6f : y_bias[rot_var]);
                        float mx_b = (ax + bx) * 0.5f + nx_f * (belly * 0.35f);
                        float mz_b = (az + bz) * 0.5f + nz_f * (belly * 0.35f);
                        float mx_t = (ax + bx) * 0.5f + nx_f * (is_grotto ? 0.14f : 0.24f);
                        float mz_t = (az + bz) * 0.5f + nz_f * (is_grotto ? 0.14f : 0.24f);
                        float cx_m = (ax + bx) * 0.5f + (pax + pbx) * 0.25f + nx_f * belly;
                        float cz_m = (az + bz) * 0.5f + (paz + pbz) * 0.25f + nz_f * belly;

                        uint8_t sh_c = (belly > 0.15f) ? 248 : 162;
                        uint8_t sh_b = is_grotto ? 160 : 168;
                        uint8_t sh_m = 216;
                        uint8_t sh_t = is_grotto ? 214 : 204;

                        int gv[9];
                        gv[0] = vi++; m->pos[gv[0]][0] = ax;       m->pos[gv[0]][1] = yb;  m->pos[gv[0]][2] = az;       vsh[gv[0]] = sh_b;
                        gv[1] = vi++; m->pos[gv[1]][0] = mx_b;     m->pos[gv[1]][1] = yb;  m->pos[gv[1]][2] = mz_b;     vsh[gv[1]] = sh_b;
                        gv[2] = vi++; m->pos[gv[2]][0] = bx;       m->pos[gv[2]][1] = yb;  m->pos[gv[2]][2] = bz;       vsh[gv[2]] = sh_b;
                        gv[3] = vi++; m->pos[gv[3]][0] = ax + pax; m->pos[gv[3]][1] = ym;  m->pos[gv[3]][2] = az + paz; vsh[gv[3]] = sh_m;
                        gv[4] = vi++; m->pos[gv[4]][0] = cx_m;     m->pos[gv[4]][1] = ymc; m->pos[gv[4]][2] = cz_m;     vsh[gv[4]] = sh_c;
                        gv[5] = vi++; m->pos[gv[5]][0] = bx + pbx; m->pos[gv[5]][1] = ym;  m->pos[gv[5]][2] = bz + pbz; vsh[gv[5]] = sh_m;
                        gv[6] = vi++; m->pos[gv[6]][0] = ax;       m->pos[gv[6]][1] = yt;  m->pos[gv[6]][2] = az;       vsh[gv[6]] = sh_t;
                        gv[7] = vi++; m->pos[gv[7]][0] = mx_t;     m->pos[gv[7]][1] = yt;  m->pos[gv[7]][2] = mz_t;     vsh[gv[7]] = sh_t;
                        gv[8] = vi++; m->pos[gv[8]][0] = bx;       m->pos[gv[8]][1] = yt;  m->pos[gv[8]][2] = bz;       vsh[gv[8]] = sh_t;

                        static const uint8_t u_g[3] = { 0, 32, 64 };
                        static const uint8_t v_g[3] = { 64, 32, 0 };
                        for (int qr = 0; qr < 2; qr++) {
                            for (int qc = 0; qc < 2; qc++) {
                                int i00 = gv[qr * 3 + qc];
                                int i10 = gv[qr * 3 + qc + 1];
                                int i11 = gv[(qr + 1) * 3 + qc + 1];
                                int i01 = gv[(qr + 1) * 3 + qc];
                                e3d_tri *st0 = &m->tris[ti];
                                st0->v[0] = i00; st0->v[1] = i10; st0->v[2] = i11;
                                st0->r = tr; st0->g = tg; st0->b = tb; st0->tex = tex;
                                uv[ti][0] = u_g[qc]; uv[ti][1] = v_g[qr];
                                uv[ti][2] = u_g[qc + 1]; uv[ti][3] = v_g[qr];
                                uv[ti][4] = u_g[qc + 1]; uv[ti][5] = v_g[qr + 1]; ti++;
                                e3d_tri *st1 = &m->tris[ti];
                                st1->v[0] = i00; st1->v[1] = i11; st1->v[2] = i01;
                                st1->r = tr; st1->g = tg; st1->b = tb; st1->tex = tex;
                                uv[ti][0] = u_g[qc]; uv[ti][1] = v_g[qr];
                                uv[ti][2] = u_g[qc + 1]; uv[ti][3] = v_g[qr + 1];
                                uv[ti][4] = u_g[qc]; uv[ti][5] = v_g[qr + 1]; ti++;
                            }
                        }
                    } else {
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
    }
    m->nverts = vi;
    m->ntris  = ti;
    e3d_mesh_finish(m, 30.0f);
    return m;
}

/* Preloaded 4x4 Skyrim-style Far-LOD chunk (at most 16 untextured quads = 32 tris!)
 * Pre-averages biome/height colors at map load so distant tiles softly bleed into far fog! */
static void tile_macro_rgb(uint8_t t, float h, uint8_t theme, bool hi_rel, int *r, int *g, int *b) {
    float rock_y = hi_rel ? 24.5f : 9.0f;
    float snow_y = hi_rel ? 41.0f : 13.5f;
    if (h > snow_y && (t == TILE_GRASS || t == TILE_WILD_GRASS)) { *r = 228; *g = 234; *b = 244; return; }
    if (h > rock_y && (t == TILE_GRASS || t == TILE_WILD_GRASS)) { *r = 144; *g = 144; *b = 152; return; }
    switch (t) {
        case TILE_SAND:
            if (theme == 6) { *r = 92; *g = 94; *b = 64; } else { *r = 212; *g = 192; *b = 144; }
            break;
        case TILE_PATH:
            if (theme == 6) { *r = 88; *g = 92; *b = 72; } else { *r = 172; *g = 158; *b = 132; }
            break;
        case TILE_SPARSE_PATH:
            if (theme == 6) { *r = 76; *g = 84; *b = 58; } else { *r = 134; *g = 128; *b = 92; }
            break;
        case TILE_FARM:         *r = 108; *g = 76;  *b = 48;  break;
        case TILE_WILD_GRASS:
            if (theme == 6) { *r = 44; *g = 68; *b = 42; } else { *r = 56; *g = 112; *b = 64; }
            break;
        case TILE_FOREST_FLOOR: *r = 52;  *g = 104; *b = 54;  break;
        case TILE_CAVE_FLOOR:
            if (theme == 1) { *r = 66; *g = 84; *b = 98; }
            else            { *r = 82; *g = 86; *b = 96; }
            break;
        case TILE_WALL_CAVE:
            if (theme == 1) { *r = 52; *g = 76; *b = 96; }
            else            { *r = 66; *g = 64; *b = 76; }
            break;
        case TILE_CASTLE_FLOOR: *r = 118; *g = 118; *b = 128; break;
        default:
            if (theme == 4)      { *r = 186; *g = 206; *b = 218; } /* Frosthold */
            else if (theme == 5) { *r = 196; *g = 172; *b = 114; } /* Sunstone */
            else if (theme == 2) { *r = 84;  *g = 108; *b = 66;  } /* Clockwork */
            else if (theme == 6) { *r = 56;  *g = 78;  *b = 46;  } /* Swamp Decay */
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
            m->pos[vi][1] = g->heights[sz * W + sx] - 0.02f;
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
                    tile_macro_rgb(t, g->heights[z * W + x], g->map_theme,
                                   g->map_w > 320 && g->is_custom_map && strstr(g->custom_map_file, "sea") == NULL,
                                   &tr, &tg, &tb);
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
            m->pos[vi][1] = g->heights[sz * W + sx] - 0.01f;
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
            bool hi_rel = (g->map_w > 320 && g->is_custom_map && strstr(g->custom_map_file, "sea") == NULL);
            float rock_y = hi_rel ? 24.5f : 9.0f;
            float snow_y = hi_rel ? 41.0f : 13.5f;
            uint8_t tex = tile_to_tex(g, best_t);
            uint8_t cr = 255, cg = 255, cb = 255;
            if (h_max > snow_y && (best_t == TILE_GRASS || best_t == TILE_WILD_GRASS)) { tex = 0; cr = 236; cg = 240; cb = 248; }
            else if (h_max > rock_y && (best_t == TILE_GRASS || best_t == TILE_WILD_GRASS)) { tex = TEX_STONE_WALL; }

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

/* Zero-allocation in-place Far-LOD recolor when cycling Area Skin (works for both preloaded & streamed chunks!) */
void sp_world_recolor_lod(sp_game_t *g) {
    int W = g->map_w, H = g->map_h;
    int cw = (W > 24) ? 16 : W, ch = (H > 24) ? 16 : H;
    for (int ci = 0; ci < g->nchunks; ci++) {
        e3d_mesh *lm = g->lod_chunks[ci];
        if (!lm) continue;
        int xs = (int)g->chunk_gx[ci] * cw;
        int zs = (int)g->chunk_gz[ci] * ch;
        int xe = (xs + cw < W) ? (xs + cw) : W;
        int ze = (zs + ch < H) ? (zs + ch) : H;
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
                        tile_macro_rgb(t, g->heights[z * W + x], g->map_theme,
                                       g->map_w > 320 && g->is_custom_map && strstr(g->custom_map_file, "sea") == NULL,
                                       &tr, &tg, &tb);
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

/* Sliding-window 9x9 chunk streamer (288m x 288m active ring) for full 1:1 864x672 Twin Worlds! */
void sp_world_stream_chunks(sp_game_t *g) {
    if (!g->stream_terrain || g->zone != ZONE_ISLAND) return;
    int W = g->map_w, H = g->map_h;
    const int cw = 16, ch = 16;
    const int R = 4; /* 9x9 = max 81 chunks (288m x 288m > 135m far LOD draw distance!) */
    int pcx = (int)floorf(g->px / (cw * SP_TILE_SIZE));
    int pcz = (int)floorf(g->pz / (ch * SP_TILE_SIZE));
    int max_gx = (W + cw - 1) / cw;
    int max_gz = (H + ch - 1) / ch;
    if (pcx < 0) pcx = 0; else if (pcx >= max_gx) pcx = max_gx - 1;
    if (pcz < 0) pcz = 0; else if (pcz >= max_gz) pcz = max_gz - 1;
    if (pcx == g->stream_pcx && pcz == g->stream_pcz) return;
    g->stream_pcx = pcx;
    g->stream_pcz = pcz;

    /* 1. Evict chunks outside the active (2R+1)x(2R+1) ring and compact slots */
    int out = 0;
    for (int i = 0; i < g->nchunks; i++) {
        int dx = (int)g->chunk_gx[i] - pcx; if (dx < 0) dx = -dx;
        int dz = (int)g->chunk_gz[i] - pcz; if (dz < 0) dz = -dz;
        if (dx > R || dz > R) {
            if (g->terrain_chunks[i]) { e3d_mesh_free(g->terrain_chunks[i]); g->terrain_chunks[i] = NULL; }
            if (g->mid_chunks[i])     { e3d_mesh_free(g->mid_chunks[i]);     g->mid_chunks[i] = NULL; }
            if (g->lod_chunks[i])     { e3d_mesh_free(g->lod_chunks[i]);     g->lod_chunks[i] = NULL; }
        } else {
            if (out != i) {
                g->terrain_chunks[out] = g->terrain_chunks[i];
                g->mid_chunks[out]     = g->mid_chunks[i];
                g->lod_chunks[out]     = g->lod_chunks[i];
                g->chunk_cx[out]       = g->chunk_cx[i];
                g->chunk_cz[out]       = g->chunk_cz[i];
                g->chunk_gx[out]       = g->chunk_gx[i];
                g->chunk_gz[out]       = g->chunk_gz[i];
                g->terrain_chunks[i] = g->mid_chunks[i] = g->lod_chunks[i] = NULL;
            }
            out++;
        }
    }
    g->nchunks = out;

    /* 2. Build any missing chunks inside [pcx-R..pcx+R] x [pcz-R..pcz+R] */
    for (int gz = pcz - R; gz <= pcz + R; gz++) {
        if (gz < 0 || gz >= max_gz) continue;
        int zs = gz * ch;
        int ze = (zs + ch < H) ? (zs + ch) : H;
        for (int gx = pcx - R; gx <= pcx + R; gx++) {
            if (gx < 0 || gx >= max_gx) continue;
            bool exists = false;
            for (int i = 0; i < g->nchunks; i++) {
                if (g->chunk_gx[i] == gx && g->chunk_gz[i] == gz) { exists = true; break; }
            }
            if (exists || g->nchunks >= SP_MAX_CHUNKS) continue;
            int xs = gx * cw;
            int xe = (xs + cw < W) ? (xs + cw) : W;
            e3d_mesh *cm = build_terrain_chunk(g, xs, zs, xe, ze);
            if (cm) {
                int idx = g->nchunks++;
                g->terrain_chunks[idx] = cm;
                g->mid_chunks[idx]     = g->is_underground ? NULL : build_mid_chunk(g, xs, zs, xe, ze);
                g->lod_chunks[idx]     = g->is_underground ? NULL : build_lod_chunk(g, xs, zs, xe, ze);
                g->chunk_cx[idx] = (xs + xe) * 0.5f * SP_TILE_SIZE;
                g->chunk_cz[idx] = (zs + ze) * 0.5f * SP_TILE_SIZE;
                g->chunk_gx[idx] = (int16_t)gx;
                g->chunk_gz[idx] = (int16_t)gz;
            }
        }
    }
}

static void build_terrain_mesh(sp_game_t *g) {
    sp_world_free_meshes(g);
    prepare_coastal_seabed(g);
    int W = g->map_w, H = g->map_h;
    int cw = (W > 24) ? 16 : W;
    int ch = (H > 24) ? 16 : H;
    int total_ch = ((W + cw - 1) / cw) * ((H + ch - 1) / ch);

    if (total_ch > SP_MAX_CHUNKS && g->zone == ZONE_ISLAND) {
        g->stream_terrain = true;
        g->stream_pcx = -9999;
        g->stream_pcz = -9999;
        sp_world_stream_chunks(g);
    } else {
        g->stream_terrain = false;
        int gz_i = 0;
        for (int zs = 0; zs < H; zs += ch, gz_i++) {
            int ze = (zs + ch < H) ? (zs + ch) : H;
            int gx_i = 0;
            for (int xs = 0; xs < W; xs += cw, gx_i++) {
                int xe = (xs + cw < W) ? (xs + cw) : W;
                if (g->nchunks >= SP_MAX_CHUNKS) break;
                e3d_mesh *cm = build_terrain_chunk(g, xs, zs, xe, ze);
                if (cm) {
                    int idx = g->nchunks++;
                    g->terrain_chunks[idx] = cm;
                    g->mid_chunks[idx]     = g->is_underground ? NULL : build_mid_chunk(g, xs, zs, xe, ze);
                    g->lod_chunks[idx]     = g->is_underground ? NULL : build_lod_chunk(g, xs, zs, xe, ze);
                    g->chunk_cx[idx] = (xs + xe) * 0.5f * SP_TILE_SIZE;
                    g->chunk_cz[idx] = (zs + ze) * 0.5f * SP_TILE_SIZE;
                    g->chunk_gx[idx] = (int16_t)gx_i;
                    g->chunk_gz[idx] = (int16_t)gz_i;
                }
            }
        }
    }

    /* Smart 16x16 Ocean Mesh with Under-Island Overdraw Culling (skip in underground caves & Space Station!) */
    if (g->zone == ZONE_ISLAND && !g->is_underground && !g->is_space_station) {
        const int seg = 16;
        float ox0 = -90.0f, oz0 = -90.0f, ox1 = W * SP_TILE_SIZE + 90.0f, oz1 = H * SP_TILE_SIZE + 90.0f;
        float cell_w = (ox1 - ox0) / (float)seg;
        float cell_h = (oz1 - oz0) / (float)seg;
        uint8_t keep[16 * 16];
        int kept_quads = 0;
        for (int j = 0; j < seg; j++) {
            float wz0 = oz0 + cell_h * (float)j;
            float wz1 = wz0 + cell_h;
            for (int i = 0; i < seg; i++) {
                float wx0 = ox0 + cell_w * (float)i;
                float wx1 = wx0 + cell_w;
                bool visible_water = false;
                if (wx0 < 0.0f || wz0 < 0.0f || wx1 > W * SP_TILE_SIZE || wz1 > H * SP_TILE_SIZE) {
                    visible_water = true;
                } else {
                    int tx0 = (int)floorf(wx0 / SP_TILE_SIZE) - 1;
                    int tx1 = (int)ceilf(wx1 / SP_TILE_SIZE) + 1;
                    int tz0 = (int)floorf(wz0 / SP_TILE_SIZE) - 1;
                    int tz1 = (int)ceilf(wz1 / SP_TILE_SIZE) + 1;
                    if (tx0 < 0) tx0 = 0;
                    if (tx1 >= W) tx1 = W - 1;
                    if (tz0 < 0) tz0 = 0;
                    if (tz1 >= H) tz1 = H - 1;
                    for (int tz = tz0; tz <= tz1 && !visible_water; tz++) {
                        for (int tx = tx0; tx <= tx1; tx++) {
                            uint8_t t = g->tiles[tz * W + tx];
                            if (t == TILE_OCEAN || t == TILE_SAND || g->heights[tz * W + tx] < 0.35f) {
                                visible_water = true; break;
                            }
                        }
                    }
                }
                keep[j * seg + i] = visible_water ? 1 : 0;
                if (visible_water) kept_quads++;
            }
        }
        if (kept_quads > 0) {
            e3d_mesh *oc = e3d_mesh_create((seg + 1) * (seg + 1), kept_quads * 2);
            uint8_t (*ouv)[6] = e3d_mesh_alloc_uv(oc);
            int ovi = 0;
            for (int j = 0; j <= seg; j++) {
                float wz = oz0 + cell_h * (float)j;
                for (int i = 0; i <= seg; i++) {
                    float wx = ox0 + cell_w * (float)i;
                    oc->pos[ovi][0] = wx; oc->pos[ovi][1] = SP_WATER_Y; oc->pos[ovi][2] = wz;
                    ovi++;
                }
            }
            int oti = 0;
            for (int j = 0; j < seg; j++) {
                for (int i = 0; i < seg; i++) {
                    if (!keep[j * seg + i]) continue;
                    int a = j * (seg + 1) + i;
                    int b = a + 1;
                    int c = a + (seg + 1) + 1;
                    int d = a + (seg + 1);
                    oc->tris[oti].v[0] = a; oc->tris[oti].v[1] = b; oc->tris[oti].v[2] = c;
                    oc->tris[oti].r = 255; oc->tris[oti].g = 255; oc->tris[oti].b = 255; oc->tris[oti].tex = TEX_OCEAN;
                    ouv[oti][0] = 0; ouv[oti][1] = 0; ouv[oti][2] = 120; ouv[oti][3] = 0; ouv[oti][4] = 120; ouv[oti][5] = 120;
                    oti++;
                    oc->tris[oti].v[0] = a; oc->tris[oti].v[1] = c; oc->tris[oti].v[2] = d;
                    oc->tris[oti].r = 255; oc->tris[oti].g = 255; oc->tris[oti].b = 255; oc->tris[oti].tex = TEX_OCEAN;
                    ouv[oti][0] = 0; ouv[oti][1] = 0; ouv[oti][2] = 120; ouv[oti][3] = 120; ouv[oti][4] = 0; ouv[oti][5] = 120;
                    oti++;
                }
            }
            e3d_mesh_finish(oc, 10.0f);
            g->ocean_mesh = oc;
        }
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
                case EN_SPIDER:       e->max_hp = 44;  e->atk = 7;  e->speed = 3.1f; break;
                case EN_SPIDER_MB:    e->max_hp = 155; e->atk = 15; e->speed = 3.3f; break;
                case EN_SPIDER_BOSS:  e->max_hp = 275; e->atk = 21; e->speed = 3.5f; break;
                case EN_MERMAN:       e->max_hp = 58;  e->atk = 10; e->speed = 3.2f; break;
                case EN_MERWOMAN:     e->max_hp = 48;  e->atk = 9;  e->speed = 2.9f; break;
                case EN_MERFOLK_MB:   e->max_hp = 165; e->atk = 16; e->speed = 3.4f; break;
                case EN_MERFOLK_BOSS: e->max_hp = 290; e->atk = 22; e->speed = 3.5f; break;
                case EN_VAMPIRE:      e->max_hp = 240; e->atk = 20; e->speed = 4.2f; break;
                case EN_ZOMBIE:       e->max_hp = 68;  e->atk = 11; e->speed = 2.4f; break;
                case EN_WEREWOLF:     e->max_hp = 92;  e->atk = 16; e->speed = 4.3f; break;
                case EN_GOBLIN:       e->max_hp = 46;  e->atk = 9;  e->speed = 3.7f; break;
                case EN_FERAL_ZOMBIE: e->max_hp = 62;  e->atk = 11; e->speed = 2.7f; break;
                case EN_BIG_BAD:      e->max_hp = 520; e->atk = 28; e->speed = 4.1f; e->is_boss = true; break;
                case EN_GIANT_WASP:   e->max_hp = 42;  e->atk = 11; e->speed = 4.5f; break;
                case EN_WOOD_DRYAD:   e->max_hp = 78;  e->atk = 13; e->speed = 3.0f; break;
                case EN_HORNED_BUNNY: e->max_hp = 36;  e->atk = 8;  e->speed = 4.2f; break;
                case EN_WOLF_KOBOLD:  e->max_hp = 68;  e->atk = 13; e->speed = 3.9f; break;
                case EN_LAMIA_WILD:   e->max_hp = 86;  e->atk = 15; e->speed = 3.5f; break;
            }
            /* Giant Forest Map Boss boost for any non-intrinsic boss creature spawned with is_boss=true! */
            if (is_boss && k != EN_DREAD_LANCER && k != EN_SPIDER_BOSS && k != EN_MERFOLK_BOSS && k != EN_VAMPIRE && k != EN_BIG_BAD) {
                e->max_hp = (e->max_hp * 32) / 10;
                e->atk    = (e->atk * 16) / 10;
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
    g->is_underground = false;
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

    /* Cozy Community & AI Resident Homes — All 3 Permanent Island Village House Styles! */
    add_prop(g, PROP_COTTAGE,       158.0f, 42.0f, 210.0f, 2.8f, true); /* Style 1: Winter's Timber Cottage */
    add_prop(g, PROP_CRYSTAL_LAMP,  154.5f, 45.2f,   0.0f, 0.45f, true);
    add_prop(g, PROP_HOUSE_COASTAL, 158.0f, 76.0f, 150.0f, 3.0f, true); /* Style 2: Tessa's Coastal Villa */
    add_prop(g, PROP_LANTERN,       154.5f, 73.2f,   0.0f, 0.35f, true);
    add_prop(g, PROP_TOWNHOME,      130.0f, 84.0f, 180.0f, 3.0f, true); /* Nuro's Lantern Loft */
    add_prop(g, PROP_CRYSTAL_LAMP,  126.5f, 80.5f,   0.0f, 0.45f, true);
    add_prop(g, PROP_HOUSE_CHALET,  100.0f, 42.0f, 330.0f, 2.9f, true); /* Style 3: Mute's Stone & Cedar Chalet */
    add_prop(g, PROP_LANTERN,       103.2f, 45.2f,   0.0f, 0.35f, true);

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

    /* Blacksmith Forge / Works right along the southern village square! */
    add_prop(g, PROP_FORGE, 128.0f, 76.0f, 180.0f, 3.3f, true);
    sp_world_nudge_npcs_clear_of_pois(g);
    g->tent_pitched = false;
    g->in_tent = false;
    g->tent_rest_t = 0.0f;
    sp_npcs_bind_schedules(g);
    memset(g->drops, 0, sizeof(g->drops)); /* Uncollected enemy loot clears on area re-entry! */
    g->px = spawn_x;
    g->pz = spawn_z;
    g->py = sp_world_height_at(g, g->px, g->pz);
}

/* ══════════════════════════════════════════════════════════════════════════
 * 2. ENTERABLE FURNISHED INTERIORS (Every Building Has a 3D Interior!)
 *    Stone Fireplace, 4-Legged Chairs, Dining Table w/ Plates & Cups, Beds!
 * ══════════════════════════════════════════════════════════════════════════ */
void sp_world_load_interior(sp_game_t *g, sp_prop_kind_t bldg_kind, const char *title, uint32_t seed) {
    g->zone = ZONE_INN;
    g->is_underground = false;
    g->zone_banner_t = 30.0f;
    g->interior_kind = bldg_kind;
    snprintf(g->interior_title, sizeof(g->interior_title), "%.39s", (title && title[0]) ? title : "Cozy Interior");
    bool is_guild_inn = (bldg_kind == PROP_GUILD_HALL || bldg_kind == PROP_INN_EXT);
    int iw = is_guild_inn ? 22 : SP_INN_W;
    int ih = SP_INN_H;
    g->map_w = iw;
    g->map_h = ih;
    g->nprops = 0;
    g->tent_pitched = false;
    g->in_tent = false;
    g->tent_rest_t = 0.0f;
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));
    memset(g->drops, 0, sizeof(g->drops));

    bool stone_room = (bldg_kind == PROP_GEN_SHOP || bldg_kind == PROP_FORGE || bldg_kind == PROP_HOUSE_CHALET);
    bool couple_home = (title && strchr(title, '&') != NULL);

    for (int z = 0; z < ih; z++) {
        for (int x = 0; x < iw; x++) {
            int idx = z * iw + x;
            bool border = (x == 0 || x == iw - 1 || z == 0 || z == ih - 1);
            /* Guild Office / Inn Permanent 2-Room Partition Wall at x == 15 w/ Open Doorway at z == 4..5! */
            bool partition = (is_guild_inn && x == 15 && z > 0 && z < ih - 1 && !(z == 4 || z == 5));
            if ((border && !(z == ih - 1 && (x == 7 || x == 8))) || partition) {
                g->tiles[idx] = stone_room ? TILE_WALL_STONE : TILE_WALL_WOOD;
            } else {
                g->tiles[idx] = (bldg_kind == PROP_BARN) ? TILE_FARM : TILE_WOOD_FLOOR;
            }
            g->heights[idx] = 0.0f;
        }
    }
    build_terrain_mesh(g);

    if (is_guild_inn) {
        /* ── PERMANENT GUILD OFFICE / INN 2-ROOM INTERIOR ───────────────────────
         * Main Guild Hall (x=2..30, z=2..22):
         *   - Left Wall: Roaring Stone Fireplace, Woven Rug & 2 Hearth Benches
         *   - Back-Left Corner: Weapon Rack, Stacked Crates & Barrels, Brass Pipes & Wall Lantern
         *   - Back-Center-Right: L-Shaped Guild Reception Desk (run by Trope Anime Bunny Girl Usagi!)
         *     + Wall Quest / Bounty Board flanked by 2 Torches
         *   - Center & Front Floor: 3 Round Tavern/Adventurer Tables w/ Stools, Benches, Rugs
         *     & Recruitable Guild Followers (Archer Kira, Fighter Garrick, Mage Lyra!)
         *   - Right Partition Doorway (x=30..32, z=8..12) -> Back Sleeping Quarters (x=32..42):
         *     4 Cozy Inn Beds through the doorway w/ bedside candles & lanterns! */
        /* Woven Geometric Floor Rugs (non-solid) */
        add_prop(g, PROP_RUG,           6.8f, 11.5f,  90.0f, 0.00f, false); /* Fireplace hearth rug */
        add_prop(g, PROP_RUG,          20.0f,  9.2f,   0.0f, 0.00f, false); /* Reception desk runner */
        add_prop(g, PROP_RUG,          16.0f, 19.6f,   0.0f, 0.00f, false); /* Entry doormat rug */
        add_prop(g, PROP_RUG,          17.8f, 17.6f,   0.0f, 0.00f, false); /* Front adventurer table rug */

        /* Left Wall: Roaring Stone Fireplace + Firewood + 2 Hearth Benches */
        add_prop(g, PROP_FIREPLACE,     3.6f, 11.5f,  90.0f, 1.15f, true);
        add_prop(g, PROP_BENCH,         6.8f,  9.4f,  90.0f, 0.75f, true);
        add_prop(g, PROP_BENCH,         6.8f, 13.8f,  90.0f, 0.75f, true);
        add_prop(g, PROP_LANTERN,       3.8f,  7.6f,   0.0f, 0.35f, true);

        /* Back-Left Corner: Weapon Rack + Stacked Crates & Barrels + Brass Wall Pipes */
        add_prop(g, PROP_WEAPON_RACK,   6.8f,  3.1f,   0.0f, 0.85f, true);
        add_prop(g, PROP_OBSTACLE_BOX,  9.8f,  3.5f,   0.0f, 0.75f, true);
        add_prop(g, PROP_BARREL_WEAP,  11.8f,  3.5f,   0.0f, 0.55f, true);
        add_prop(g, PROP_BARREL_ARMOR, 13.1f,  3.5f,   0.0f, 0.55f, true);
        add_prop(g, PROP_SP_STEAM_PIPE,11.6f,  2.7f,   0.0f, 0.00f, false);

        /* Back-Center-Right: L-Shaped Guild Reception Desk + Quest Board + Flanking Torches */
        add_prop(g, PROP_GUILD_DESK,   20.2f,  6.8f,   0.0f, 1.10f, true);
        add_prop(g, PROP_QUEST_BOARD,  20.2f,  2.6f,   0.0f, 0.00f, false);
        add_prop(g, PROP_TORCH,        15.6f,  3.0f,   0.0f, 0.30f, true);
        add_prop(g, PROP_TORCH,        24.8f,  3.0f,   0.0f, 0.30f, true);

        /* Right Partition Wall Accents beside the Archway Doorway (x=28.4) */
        add_prop(g, PROP_LANTERN,      28.4f,  7.2f,   0.0f, 0.35f, true);
        add_prop(g, PROP_SHELF,        28.4f, 14.8f, 270.0f, 0.70f, true);
        add_prop(g, PROP_LANTERN,      28.4f, 18.6f,   0.0f, 0.35f, true);

        /* Center & Front Floor: 3 Round Tavern / Adventurer Tables w/ Stools & Benches */
        add_prop(g, PROP_DINING_TABLE, 13.4f, 13.4f,   0.0f, 1.05f, true);
        add_prop(g, PROP_CHAIR,        11.2f, 13.4f,  90.0f, 0.40f, true);
        add_prop(g, PROP_CHAIR,        15.6f, 13.4f, 270.0f, 0.40f, true);

        add_prop(g, PROP_COFFEE_TABLE, 21.8f, 13.4f,   0.0f, 1.00f, true);
        add_prop(g, PROP_CHAIR,        19.6f, 13.4f,  90.0f, 0.40f, true);
        add_prop(g, PROP_CHAIR,        24.0f, 13.4f, 270.0f, 0.40f, true);

        add_prop(g, PROP_DINING_TABLE, 17.8f, 17.6f,   0.0f, 1.05f, true);
        add_prop(g, PROP_CHAIR,        15.5f, 17.6f,  90.0f, 0.40f, true);
        add_prop(g, PROP_CHAIR,        20.1f, 17.6f, 270.0f, 0.40f, true);

        /* Guild Desk Brass Plaque (#16) tucked beside the desk corner */
        add_prop(g, PROP_PLAQUE,       15.2f,  6.8f,   0.0f, 0.35f, false);
        if (g->nprops > 0) g->props[g->nprops - 1].variant = 16;

        /* Back Sleeping Quarters (Through the Right Doorway x=30..32, z=8..12 -> Room x=32..42!): */
        add_prop(g, PROP_BED,          35.0f,  5.0f,   0.0f, 0.95f, true);
        add_prop(g, PROP_BED,          39.6f,  5.0f,   0.0f, 0.95f, true);
        add_prop(g, PROP_BED,          35.0f, 17.2f, 180.0f, 0.95f, true);
        add_prop(g, PROP_BED,          39.6f, 17.2f, 180.0f, 0.95f, true);
        add_prop(g, PROP_CANDLE,       37.3f,  5.2f,   0.0f, 0.25f, false);
        add_prop(g, PROP_CANDLE,       37.3f, 17.0f,   0.0f, 0.25f, false);
        add_prop(g, PROP_LANTERN,      33.5f, 11.0f,   0.0f, 0.35f, true);
        add_prop(g, PROP_LANTERN,      40.8f, 11.0f,   0.0f, 0.35f, true);

        /* Populate Bunny Girl Guild Receptionist (Usagi) + Recruitable Guild Followers! */
        sp_npcs_populate_guild_hall(g);
    } else if (bldg_kind == PROP_COFFEE_SHOP) {
        /* Cozy Roast Cafe: Stone Fireplace + 3 Dining/Coffee Tables + 6 4-Legged Chairs + Shelves & Candles! */
        add_prop(g, PROP_FIREPLACE,   16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, PROP_DINING_TABLE, 9.0f, 11.5f,   0.0f, 1.15f, true);
        add_prop(g, PROP_CHAIR,        6.6f, 11.5f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       11.4f, 11.5f, 270.0f, 0.45f, true);
        add_prop(g, PROP_DINING_TABLE,23.0f, 11.5f,   0.0f, 1.15f, true);
        add_prop(g, PROP_CHAIR,       20.6f, 11.5f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       25.4f, 11.5f, 270.0f, 0.45f, true);
        add_prop(g, PROP_COFFEE_TABLE,16.0f, 15.2f,   0.0f, 1.00f, true);
        add_prop(g, PROP_CHAIR,       13.6f, 15.2f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       18.4f, 15.2f, 270.0f, 0.45f, true);
        add_prop(g, PROP_SHELF,        5.2f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       26.8f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_DOUBLE_BED,  26.2f, 17.5f, 270.0f, 1.15f, true); /* Back apartment sleeping nook! */
        add_prop(g, PROP_CANDLE,       9.0f,  5.5f,   0.0f, 0.25f, false);
        add_prop(g, PROP_CANDLE,      23.0f,  5.5f,   0.0f, 0.25f, false);
        add_prop(g, PROP_LANTERN,      4.5f, 18.0f,   0.0f, 0.35f, true);
    } else if (bldg_kind == PROP_GEN_SHOP) {
        /* General Shop & Trade Counter + Shelves + Fireplace + Living Quarters Double Bed! */
        add_prop(g, PROP_FIREPLACE,   16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, PROP_SHELF,        6.0f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       10.5f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       21.5f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       26.0f,  4.8f,   0.0f, 0.70f, true);
        add_prop(g, PROP_DINING_TABLE,16.0f, 11.2f,   0.0f, 1.15f, true); /* Main trade & tea counter! */
        add_prop(g, PROP_CHAIR,       16.0f,  8.8f,   0.0f, 0.45f, true);
        add_prop(g, PROP_OBSTACLE_BOX, 5.4f, 11.5f,   0.0f, 0.90f, true);
        add_prop(g, PROP_OBSTACLE_BOX, 5.4f, 15.2f,   0.0f, 0.90f, true);
        add_prop(g, couple_home ? PROP_DOUBLE_BED : PROP_BED, 25.5f, 14.8f, 270.0f, 1.10f, true);
        add_prop(g, PROP_CANDLE,      13.6f, 11.2f,   0.0f, 0.25f, false);
        add_prop(g, PROP_LANTERN,      4.5f, 18.0f,   0.0f, 0.35f, true);
        add_prop(g, PROP_LANTERN,     27.5f, 18.0f,   0.0f, 0.35f, true);
    } else if (bldg_kind == PROP_BARN) {
        /* Cozy Farm Barn: Hay Crates, Warm Lanterns, Workbench Table, Sheep & Chickens! */
        add_prop(g, PROP_OBSTACLE_BOX, 5.8f,  5.6f,   0.0f, 0.90f, true);
        add_prop(g, PROP_OBSTACLE_BOX, 8.6f,  5.6f,   0.0f, 0.90f, true);
        add_prop(g, PROP_OBSTACLE_BOX,25.6f,  5.6f,   0.0f, 0.90f, true);
        add_prop(g, PROP_DINING_TABLE,16.0f,  7.0f,   0.0f, 1.10f, true);
        add_prop(g, PROP_CHAIR,       13.4f,  7.0f,  90.0f, 0.45f, true);
        add_prop(g, PROP_ANIMAL_SHEEP, 9.5f, 13.2f,  45.0f, 0.50f, false);
        add_prop(g, PROP_ANIMAL_SHEEP,22.5f, 12.8f, 225.0f, 0.50f, false);
        add_prop(g, PROP_ANIMAL_CHICKEN,13.5f,15.5f, 110.0f, 0.30f, false);
        add_prop(g, PROP_ANIMAL_CHICKEN,19.2f,15.0f, 290.0f, 0.30f, false);
        add_prop(g, PROP_LANTERN,      4.8f, 17.5f,   0.0f, 0.35f, true);
        add_prop(g, PROP_LANTERN,     27.2f, 17.5f,   0.0f, 0.35f, true);
        add_prop(g, PROP_TORCH,       16.0f,  4.2f,   0.0f, 0.35f, true);
    } else if (bldg_kind == PROP_FORGE) {
        /* Blacksmith Forge & Works:
         * Roaring Stone Furnace + Anvil (Torg's +1 Upgrade Forge!) + Free 0G Starter Weapons & Wearables Barrels! */
        add_prop(g, PROP_FIREPLACE,    16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, PROP_TORCH,         9.5f,  4.4f,   0.0f, 0.35f, true);
        add_prop(g, PROP_TORCH,        22.5f,  4.4f,   0.0f, 0.35f, true);
        add_prop(g, PROP_ANVIL,        16.0f, 10.6f,   0.0f, 0.85f, true); /* Talk to Torg / Upgrade +1! */
        add_prop(g, PROP_BARREL_WEAP,   9.2f, 13.8f,   0.0f, 0.65f, true); /* Free Starter Weapons Barrel (0G)! */
        add_prop(g, PROP_BARREL_ARMOR, 22.8f, 13.8f,   0.0f, 0.65f, true); /* Free Starter Wearables Barrel (0G)! */
        add_prop(g, PROP_OBSTACLE_BOX,  5.2f,  6.8f,   0.0f, 0.90f, true);
        add_prop(g, PROP_SHELF,        26.4f,  6.8f, 270.0f, 0.70f, true);
        add_prop(g, PROP_LANTERN,       4.8f, 17.8f,   0.0f, 0.35f, true);
        add_prop(g, PROP_LANTERN,      27.2f, 17.8f,   0.0f, 0.35f, true);
    } else if (bldg_kind == PROP_SHED) {
        /* Training & Work Shed: Worktable w/ Cups, Practice Dummy, Storage Crates & Free Spare Torch! */
        add_prop(g, PROP_FIREPLACE,   16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, PROP_DINING_TABLE, 9.5f, 11.5f,   0.0f, 1.10f, true);
        add_prop(g, PROP_CHAIR,        9.5f, 14.0f, 180.0f, 0.45f, true);
        add_prop(g, PROP_DUMMY,       22.5f, 11.5f, 270.0f, 0.70f, true);
        add_prop(g, PROP_OBSTACLE_BOX, 5.5f,  5.8f,   0.0f, 0.90f, true);
        add_prop(g, PROP_SHELF,       26.0f,  5.5f,   0.0f, 0.70f, true);
        add_prop(g, PROP_ITEM_TORCH,  11.8f, 11.5f,   0.0f, 0.00f, false); /* Free spare torch! */
        add_prop(g, PROP_LANTERN,      4.8f, 17.8f,   0.0f, 0.35f, true);
    } else if (bldg_kind == PROP_HOUSE_COASTAL) {
        /* House Style 2 Prebuilt Interior — Sunlit Whitewashed Coastal Villa:
         * Side hearth, sea-chart library, tea & dining nooks, coastal bed/double bed & glowing crystal lamp! */
        add_prop(g, PROP_FIREPLACE,    6.8f,  4.4f,   0.0f, 1.15f, true);
        add_prop(g, PROP_SHELF,       16.0f,  4.4f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       20.4f,  4.4f,   0.0f, 0.70f, true);
        add_prop(g, couple_home ? PROP_DOUBLE_BED : PROP_BED, 25.4f, 6.8f, 270.0f, 1.10f, true);
        add_prop(g, PROP_CANDLE,      25.4f, 10.2f,   0.0f, 0.25f, false);
        add_prop(g, PROP_DINING_TABLE,10.5f, 12.8f,   0.0f, 1.15f, true);
        add_prop(g, PROP_CHAIR,        7.9f, 12.8f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       13.1f, 12.8f, 270.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       10.5f, 10.4f,   0.0f, 0.45f, true);
        add_prop(g, PROP_COFFEE_TABLE,22.2f, 14.5f,   0.0f, 1.00f, true);
        add_prop(g, PROP_CHAIR,       19.8f, 14.5f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CRYSTAL_LAMP, 4.8f, 17.8f,   0.0f, 0.45f, true);
        add_prop(g, PROP_LANTERN,     27.2f, 17.8f,   0.0f, 0.35f, true);
        add_prop(g, PROP_CANDLE,      10.5f,  5.0f,   0.0f, 0.25f, false);
    } else if (bldg_kind == PROP_HOUSE_CHALET) {
        /* House Style 3 Prebuilt Interior — Stone-Base & Cedar Island Chalet Lodge:
         * Roaring stone hearth flanked by torches, rustic lodge banquet table, pantry crates & sleeping corner! */
        add_prop(g, PROP_FIREPLACE,   16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, PROP_TORCH,       11.2f,  4.4f,   0.0f, 0.35f, true);
        add_prop(g, PROP_TORCH,       20.8f,  4.4f,   0.0f, 0.35f, true);
        add_prop(g, couple_home ? PROP_DOUBLE_BED : PROP_BED, 6.4f, 8.2f, 90.0f, 1.10f, true);
        add_prop(g, PROP_SHELF,       26.2f,  5.6f, 270.0f, 0.70f, true);
        add_prop(g, PROP_OBSTACLE_BOX,25.8f, 10.5f,   0.0f, 0.90f, true);
        add_prop(g, PROP_OBSTACLE_BOX,25.8f, 14.0f,   0.0f, 0.90f, true);
        add_prop(g, PROP_DINING_TABLE,16.0f, 12.6f,   0.0f, 1.15f, true);
        add_prop(g, PROP_CHAIR,       13.4f, 12.6f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       18.6f, 12.6f, 270.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       16.0f, 10.2f,   0.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       16.0f, 15.0f, 180.0f, 0.45f, true);
        add_prop(g, PROP_CANDLE,       6.4f, 11.4f,   0.0f, 0.25f, false);
        add_prop(g, PROP_LANTERN,      4.8f, 17.8f,   0.0f, 0.35f, true);
        add_prop(g, PROP_LANTERN,     27.2f, 17.8f,   0.0f, 0.35f, true);
        add_prop(g, PROP_ITEM_TORCH,  23.2f,  6.2f,   0.0f, 0.00f, false);
    } else {
        /* House Style 1 Prebuilt Interior — Classic Half-Timber Cottage / Townhome:
         * Stone Fireplace, Dining Table w/ Plates & Cups, 4-Legged Chairs, Double or Single Bed, Shelves, Candles! */
        bool flip = ((seed & 1u) != 0);
        float bed_x = flip ? 6.8f : 25.2f;
        float shf_x = flip ? 25.8f : 5.6f;
        add_prop(g, PROP_FIREPLACE,   16.0f,  4.2f,   0.0f, 1.15f, true);
        add_prop(g, (couple_home || bldg_kind == PROP_TOWNHOME) ? PROP_DOUBLE_BED : PROP_BED,
                 bed_x, 7.2f, 0.0f, 1.10f, true);
        add_prop(g, PROP_SHELF,       shf_x,  5.2f,   0.0f, 0.70f, true);
        add_prop(g, PROP_SHELF,       shf_x, 11.8f, flip ? 270.0f : 90.0f, 0.70f, true);
        add_prop(g, PROP_DINING_TABLE,16.0f, 12.6f,   0.0f, 1.15f, true);
        add_prop(g, PROP_CHAIR,       13.4f, 12.6f,  90.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       18.6f, 12.6f, 270.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       16.0f, 10.2f,   0.0f, 0.45f, true);
        add_prop(g, PROP_CHAIR,       16.0f, 15.0f, 180.0f, 0.45f, true);
        add_prop(g, PROP_CANDLE,      bed_x + (flip ? 2.6f : -2.6f), 6.2f, 0.0f, 0.25f, false);
        add_prop(g, PROP_CANDLE,      13.6f,  5.0f,   0.0f, 0.25f, false);
        add_prop(g, PROP_LANTERN,      4.8f, 17.8f,   0.0f, 0.35f, true);
        add_prop(g, PROP_CRYSTAL_LAMP,27.2f, 17.8f,   0.0f, 0.45f, true);
        if ((seed & 3u) == 0) add_prop(g, PROP_ANIMAL_CAT, 11.2f, 8.2f, 45.0f, 0.40f, false);
    }

    g->px = 16.0f;
    g->pz = 20.0f;
    g->py = 0.0f;
    g->pyaw = 270.0f;
    g->cam_yaw = 270.0f;
    char msg[96];
    snprintf(msg, sizeof(msg), "Entered %s! Rest by hearth/bed, or press [A] at South Door to exit.", g->interior_title);
    sp_world_toast(g, msg);
}

void sp_world_load_inn(sp_game_t *g) {
    sp_world_load_interior(g, PROP_INN_EXT, "Four Bunks Inn", 0);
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
    g->is_underground = false;
    g->zone_banner_t = 30.0f;
    g->mission_style = style;
    g->mission_diff  = diff;
    g->mission_seed  = seed;
    g->mission_cleared = false;
    g->map_w = SP_MISS_W;
    g->map_h = SP_MISS_H;
    g->nprops = 0;
    g->tent_pitched = false;
    g->in_tent = false;
    g->tent_rest_t = 0.0f;
    memset(g->enemies, 0, sizeof(g->enemies));
    memset(g->projs, 0, sizeof(g->projs));
    memset(g->drops, 0, sizeof(g->drops));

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

/* ── Smooth Bilinear Height, Hard Steep-Cliff Slope & Water/POI Queries ─── */
static float tile_corner_h(const sp_game_t *g, int x, int z) {
    if (x < 0) x = 0; else if (x >= g->map_w) x = g->map_w - 1;
    if (z < 0) z = 0; else if (z >= g->map_h) z = g->map_h - 1;
    uint8_t t = g->tiles[z * g->map_w + x];
    if (g->is_underground && t == TILE_OCEAN) return -0.10f;
    return g->heights[z * g->map_w + x];
}

float sp_world_height_at(const sp_game_t *g, float wx, float wz) {
    float fx = wx / SP_TILE_SIZE;
    float fz = wz / SP_TILE_SIZE;
    int tx = (int)floorf(fx);
    int tz = (int)floorf(fz);
    if (tx < 0) tx = 0; else if (tx >= g->map_w) tx = g->map_w - 1;
    if (tz < 0) tz = 0; else if (tz >= g->map_h) tz = g->map_h - 1;
    uint8_t t00 = g->tiles[tz * g->map_w + tx];
    if (tile_is_wall(t00)) return g->heights[tz * g->map_w + tx];
    float u = fx - (float)tx; if (u < 0.0f) u = 0.0f; else if (u > 1.0f) u = 1.0f;
    float v = fz - (float)tz; if (v < 0.0f) v = 0.0f; else if (v > 1.0f) v = 1.0f;
    float h00 = tile_corner_h(g, tx, tz);
    float h10 = (tx + 1 < g->map_w && !tile_is_wall(g->tiles[tz * g->map_w + tx + 1])) ? tile_corner_h(g, tx + 1, tz) : h00;
    float h01 = (tz + 1 < g->map_h && !tile_is_wall(g->tiles[(tz + 1) * g->map_w + tx])) ? tile_corner_h(g, tx, tz + 1) : h00;
    float h11 = (tx + 1 < g->map_w && tz + 1 < g->map_h && !tile_is_wall(g->tiles[(tz + 1) * g->map_w + tx + 1]))
                ? tile_corner_h(g, tx + 1, tz + 1) : h00;
    float hx0 = h00 + (h10 - h00) * u;
    float hx1 = h01 + (h11 - h01) * u;
    return hx0 + (hx1 - hx0) * v;
}

float sp_world_slope_at(const sp_game_t *g, float wx, float wz) {
    int tx = (int)floorf(wx / SP_TILE_SIZE);
    int tz = (int)floorf(wz / SP_TILE_SIZE);
    if (tx < 0) tx = 0; else if (tx >= g->map_w) tx = g->map_w - 1;
    if (tz < 0) tz = 0; else if (tz >= g->map_h) tz = g->map_h - 1;
    float h00 = tile_corner_h(g, tx, tz);
    float h10 = (tx + 1 < g->map_w) ? tile_corner_h(g, tx + 1, tz) : h00;
    float h01 = (tz + 1 < g->map_h) ? tile_corner_h(g, tx, tz + 1) : h00;
    float h11 = (tx + 1 < g->map_w && tz + 1 < g->map_h) ? tile_corner_h(g, tx + 1, tz + 1) : h00;
    float dh = fabsf(h10 - h00);
    float a = fabsf(h01 - h00); if (a > dh) dh = a;
    float b = fabsf(h11 - h00); if (b > dh) dh = b;
    float c = fabsf(h11 - h10); if (c > dh) dh = c;
    float d = fabsf(h11 - h01); if (d > dh) dh = d;
    return dh;
}

/* ── Shared Adaptive Spatial Prop Grid (16x16 small maps, 32x32 giant 1:1 continents!) ── */
#define SP_PGRID_MAX_N 32
#define SP_PGRID_MAX_BIG 384
static int      s_pgrid_n = 16;
static int16_t  s_pgrid_head[SP_PGRID_MAX_N * SP_PGRID_MAX_N];
static int16_t  s_pgrid_next[SP_MAX_PROPS];
static uint8_t  s_pgrid_is_big[SP_MAX_PROPS];
static int16_t  s_pgrid_big[SP_PGRID_MAX_BIG];
static int      s_pgrid_nbig = 0;
static int16_t  s_tree_apts[24];
static int      s_ntree_apts = 0;
static float    s_pgrid_minx = 0.0f, s_pgrid_minz = 0.0f;
static float    s_pgrid_invx = 1.0f, s_pgrid_invz = 1.0f;
static uint32_t s_pgrid_sig  = 0xFFFFFFFFu;

static inline bool prop_is_big_landmark(const sp_prop_t *p) {
    sp_prop_kind_t k = p->kind;
    return (k >= PROP_CASTLE_WALL && k <= PROP_CASTLE_GATE) ||
           k == PROP_SP_CLOCK_TOWER || k == PROP_SP_BOILER_TANK ||
           (k == PROP_GUILD_HALL && p->variant == 1) ||
           k == PROP_CW_WALL_ARC ||
           k == PROP_LAUNCHPAD || k == PROP_ROCKET ||
           (k == PROP_BRIDGE && p->radius > 3.5f);
}

void sp_pgrid_ensure(const sp_game_t *g) {
    uint32_t sig = ((uint32_t)g->nprops << 8) ^ ((uint32_t)g->zone << 24) ^
                   ((uint32_t)g->map_w << 16) ^ (uint32_t)g->map_h;
    if (g->nprops > 0) {
        sig ^= (uint32_t)(int)(g->props[0].x * 16.0f) * 2654435761u;
        sig ^= (uint32_t)(int)(g->props[g->nprops - 1].z * 16.0f) * 2246822519u;
        sig ^= (uint32_t)g->props[g->nprops - 1].kind * 3266489917u;
    }
    if (sig == s_pgrid_sig) return;
    s_pgrid_sig = sig;
    s_pgrid_nbig = 0;
    s_ntree_apts = 0;
    if (g->nprops <= 0) {
        s_pgrid_n = 16;
        memset(s_pgrid_head, -1, sizeof(int16_t) * 16 * 16);
        return;
    }

    float minx = g->props[0].x, maxx = minx;
    float minz = g->props[0].z, maxz = minz;
    for (int i = 1; i < g->nprops; i++) {
        float x = g->props[i].x, z = g->props[i].z;
        if (x < minx) minx = x; if (x > maxx) maxx = x;
        if (z < minz) minz = z; if (z > maxz) maxz = z;
    }
    float spanx = maxx - minx; if (spanx < 16.0f) spanx = 16.0f;
    float spanz = maxz - minz; if (spanz < 16.0f) spanz = 16.0f;
    s_pgrid_n = (spanx > 420.0f || spanz > 420.0f) ? 32 : 16;
    memset(s_pgrid_head, -1, sizeof(int16_t) * (size_t)(s_pgrid_n * s_pgrid_n));
    s_pgrid_minx = minx - 1.0f;
    s_pgrid_minz = minz - 1.0f;
    s_pgrid_invx = (float)s_pgrid_n / (spanx + 2.0f);
    s_pgrid_invz = (float)s_pgrid_n / (spanz + 2.0f);

    for (int i = 0; i < g->nprops; i++) {
        s_pgrid_is_big[i] = 0;
        if (g->props[i].kind == PROP_TREE_APT && s_ntree_apts < 24) {
            s_tree_apts[s_ntree_apts++] = (int16_t)i;
        }
        if (prop_is_big_landmark(&g->props[i]) && s_pgrid_nbig < SP_PGRID_MAX_BIG) {
            s_pgrid_big[s_pgrid_nbig++] = (int16_t)i;
            s_pgrid_is_big[i] = 1;
        }
        int cx = (int)((g->props[i].x - s_pgrid_minx) * s_pgrid_invx);
        int cz = (int)((g->props[i].z - s_pgrid_minz) * s_pgrid_invz);
        if (cx < 0) cx = 0; else if (cx >= s_pgrid_n) cx = s_pgrid_n - 1;
        if (cz < 0) cz = 0; else if (cz >= s_pgrid_n) cz = s_pgrid_n - 1;
        int cell = cz * s_pgrid_n + cx;
        s_pgrid_next[i] = s_pgrid_head[cell];
        s_pgrid_head[cell] = (int16_t)i;
    }
}

void sp_pgrid_begin(const sp_game_t *g, float wx, float wz, float rad, sp_pgrid_it_t *it) {
    sp_pgrid_ensure(g);
    if (g->nprops <= 0) {
        it->cx0 = 1; it->cx1 = 0; it->cz0 = 1; it->cz1 = 0;
        it->cx = 1; it->cz = 1; it->cur = -1;
        return;
    }
    int cx0 = (int)((wx - rad - s_pgrid_minx) * s_pgrid_invx);
    int cx1 = (int)((wx + rad - s_pgrid_minx) * s_pgrid_invx);
    int cz0 = (int)((wz - rad - s_pgrid_minz) * s_pgrid_invz);
    int cz1 = (int)((wz + rad - s_pgrid_minz) * s_pgrid_invz);
    if (cx0 < 0) cx0 = 0; if (cx1 >= s_pgrid_n) cx1 = s_pgrid_n - 1;
    if (cz0 < 0) cz0 = 0; if (cz1 >= s_pgrid_n) cz1 = s_pgrid_n - 1;
    it->cx0 = cx0; it->cx1 = cx1; it->cz0 = cz0; it->cz1 = cz1;
    it->cx = cx0; it->cz = cz0;
    it->cur = (cx0 <= cx1 && cz0 <= cz1) ? s_pgrid_head[cz0 * s_pgrid_n + cx0] : -1;
}

int sp_pgrid_next(sp_pgrid_it_t *it) {
    while (it->cur < 0) {
        it->cx++;
        if (it->cx > it->cx1) {
            it->cx = it->cx0;
            it->cz++;
            if (it->cz > it->cz1) return -1;
        }
        it->cur = s_pgrid_head[it->cz * s_pgrid_n + it->cx];
    }
    int idx = it->cur;
    it->cur = s_pgrid_next[idx];
    return idx;
}

bool sp_pgrid_is_big_idx(int idx) {
    return (idx >= 0 && idx < SP_MAX_PROPS) ? (s_pgrid_is_big[idx] != 0) : false;
}

int sp_pgrid_big_list(const int16_t **out_ptr) {
    if (out_ptr) *out_ptr = s_pgrid_big;
    return s_pgrid_nbig;
}

int sp_pgrid_tree_apts(const int16_t **out_ptr) {
    if (out_ptr) *out_ptr = s_tree_apts;
    return s_ntree_apts;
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
        if (tile_is_wall(t)) return false;
        /* Overland flat ocean plane: walk smoothly down seabed into surf, STOP at half-in/half-out depth (-1.05m)! */
        if (!g->is_underground && g->zone == ZONE_ISLAND) {
            float sh = sp_world_height_at(g, pts[i][0], pts[i][1]);
            if (sh < SP_WATER_WADE_MIN_Y) return false;
        }
    }
    /* O(1) spatial grid query (replaces linear O(5000) PSRAM scan that burned ~90ms/frame!) */
    sp_pgrid_it_t it;
    sp_pgrid_begin(g, wx, wz, radius + 7.5f, &it);
    int i;
    while ((i = sp_pgrid_next(&it)) >= 0) {
        const sp_prop_t *p = &g->props[i];
        if (!p->solid || p->radius <= 0.0f) continue;
        if (p->kind == PROP_CASTLE_WALL && p->variant >= 2) continue; /* Handled by oriented box below */
        if (p->kind == PROP_CASTLE_GATE) {
            /* Open central gatehouse archway: only the two side turrets at local x = +/-3.1m are solid! */
            float yr = p->yaw * (3.1415926f / 180.0f);
            float cs = cosf(yr), sn = sinf(yr);
            float dx = wx - p->x, dz = wz - p->z;
            float lx = dx * cs + dz * sn;
            float lz = -dx * sn + dz * cs;
            float pr = radius + 1.05f;
            float d1 = (lx - 3.1f) * (lx - 3.1f) + lz * lz;
            float d2 = (lx + 3.1f) * (lx + 3.1f) + lz * lz;
            if (d1 < pr * pr || d2 < pr * pr) return false;
            continue;
        }
        /* True Oriented Box Collision for rectangular buildings so the camera NEVER clips inside a wall! */
        float bhx = 0.0f, bhz = 0.0f;
        switch (p->kind) {
            case PROP_CASTLE_KEEP:   bhx = 6.25f; bhz = 5.25f; break;
            case PROP_GUILD_HALL:    bhx = 4.25f; bhz = 3.55f; break;
            case PROP_INN_EXT:       bhx = 4.05f; bhz = 3.20f; break;
            case PROP_FORGE:         bhx = 3.60f; bhz = 2.95f; break;
            case PROP_COFFEE_SHOP:   bhx = 3.30f; bhz = 2.75f; break;
            case PROP_GEN_SHOP:      bhx = 3.30f; bhz = 2.75f; break;
            case PROP_BARN:          bhx = 3.40f; bhz = 2.85f; break;
            case PROP_HOUSE_COASTAL: bhx = 3.00f; bhz = 2.60f; break;
            case PROP_HOUSE_CHALET:  bhx = 2.95f; bhz = 2.65f; break;
            case PROP_TOWNHOME:      bhx = 2.95f; bhz = 2.60f; break;
            case PROP_COTTAGE:       bhx = 2.75f; bhz = 2.45f; break;
            case PROP_SHED:          bhx = 2.00f; bhz = 1.80f; break;
            case PROP_SP_CLOCK_TOWER:bhx = 2.35f; bhz = 2.35f; break;
            default: break;
        }
        if (bhx > 0.0f) {
            float dx = wx - p->x, dz = wz - p->z;
            float maxr = bhx + radius + 1.0f;
            if (dx * dx + dz * dz < maxr * maxr) {
                float yr = p->yaw * (3.1415926f / 180.0f);
                float cs = cosf(yr), sn = sinf(yr);
                float lx =  dx * cs + dz * sn;
                float lz = -dx * sn + dz * cs;
                /* Extra 0.12m buffer keeps the 1st-person NEAR plane cleanly outside every building facade! */
                if (fabsf(lx) < bhx + radius + 0.12f && fabsf(lz) < bhz + radius + 0.12f) return false;
            }
            continue;
        }
        float dx = wx - p->x, dz = wz - p->z;
        float rr = radius + p->radius;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    /* Oriented bounding-box collision for stretched continuous Curtain Walls (variant >= 2) */
    for (int bi = 0; bi < s_pgrid_nbig; bi++) {
        const sp_prop_t *p = &g->props[s_pgrid_big[bi]];
        if (!p->solid || p->kind != PROP_CASTLE_WALL || p->variant < 2) continue;
        float hl = 3.1f * (float)p->variant * 0.5f;
        float dx = wx - p->x, dz = wz - p->z;
        if (dx * dx + dz * dz > (hl + radius + 1.5f) * (hl + radius + 1.5f)) continue;
        float yr = p->yaw * (3.1415926f / 180.0f);
        float cs = cosf(yr), sn = sinf(yr);
        /* Inverse of e3d_rotate(0, yaw, 0): lx = dx*cs + dz*sn, lz = -dx*sn + dz*cs */
        float lx = dx * cs + dz * sn;
        float lz = -dx * sn + dz * cs;
        if (fabsf(lx) < hl + radius && fabsf(lz) < 1.05f + radius) return false;
    }
    return true;
}

/* Hard steep-cliff cutoff: blocks climbing up steep rocky cliffs while keeping roads & smoothed trails walkable! */
bool sp_world_can_step(const sp_game_t *g, float from_x, float from_z, float to_x, float to_z, float radius) {
    if (!sp_world_is_walkable(g, to_x, to_z, radius)) return false;
    if (g->zone != ZONE_ISLAND || g->is_underground) return true;
    int tx = (int)floorf(to_x / SP_TILE_SIZE);
    int tz = (int)floorf(to_z / SP_TILE_SIZE);
    if (tx < 0) tx = 0; else if (tx >= g->map_w) tx = g->map_w - 1;
    if (tz < 0) tz = 0; else if (tz >= g->map_h) tz = g->map_h - 1;
    uint8_t dst_t = g->tiles[tz * g->map_w + tx];
    float h_from = sp_world_height_at(g, from_x, from_z);
    float h_to   = sp_world_height_at(g, to_x, to_z);
    float rise   = h_to - h_from;
    float slp    = sp_world_slope_at(g, to_x, to_z);
    float max_slp = (dst_t == TILE_PATH || dst_t == TILE_SPARSE_PATH) ? 2.25f : 1.85f;
    /* Hard cut: cannot climb uphill onto a steep cliff or step up a sheer ledge! */
    if (rise > 0.03f && slp > max_slp) return false;
    if (rise > 0.68f) return false;
    /* Extreme sheer cliff face (> 2.45m per tile) is a solid barrier from any direction */
    if (dst_t != TILE_PATH && slp > 2.45f && rise > -0.15f) return false;
    return true;
}

/* Exact front doorway world coordinates for every enterable building (front door faces local +Z!) */
static float building_door_hd(const sp_prop_t *p) {
    if (!p) return 0.0f;
    switch (p->kind) {
        case PROP_COFFEE_SHOP:   return 2.65f;
        case PROP_GEN_SHOP:      return 2.65f;
        case PROP_INN_EXT:       return 3.15f;
        case PROP_BARN:          return 2.80f;
        case PROP_SHED:          return 1.75f;
        case PROP_COTTAGE:       return 2.40f;
        case PROP_HOUSE_COASTAL: return 2.95f;
        case PROP_HOUSE_CHALET:  return 2.65f;
        case PROP_TOWNHOME:      return 2.55f;
        case PROP_GUILD_HALL:    return 3.50f;
        case PROP_FORGE:         return 2.90f;
        case PROP_TREE_APT:      return 4.60f;
        case PROP_CASTLE_KEEP:   return 5.20f;
        default: return 0.0f;
    }
}

bool sp_world_building_door_pos(const sp_prop_t *p, float *out_x, float *out_z) {
    float hd = building_door_hd(p);
    if (hd <= 0.0f) return false;
    float dist = hd + 1.15f; /* Doorstep spot right outside the wooden/brass front door */
    float rad = p->yaw * (3.1415926f / 180.0f);
    if (out_x) *out_x = p->x - sinf(rad) * dist;
    if (out_z) *out_z = p->z + cosf(rad) * dist;
    return true;
}

bool sp_world_building_door_wall_pos(const sp_prop_t *p, float *out_x, float *out_z) {
    float hd = building_door_hd(p);
    if (hd <= 0.0f) return false;
    float rad = p->yaw * (3.1415926f / 180.0f);
    if (out_x) *out_x = p->x - sinf(rad) * hd;
    if (out_z) *out_z = p->z + cosf(rad) * hd;
    return true;
}

/* Door & Sign POI Exclusion Zone: keeps NPCs cleanly away from doors, brass signs, kiosks & portals! */
bool sp_world_is_door_or_sign_poi(const sp_game_t *g, float wx, float wz, float clearance) {
    float c2 = clearance * clearance;
    if (g->zone == ZONE_INN) {
        float dx = wx - 16.0f, dz = wz - 20.6f;
        if (dx * dx + dz * dz < c2) return true;
    }
    sp_pgrid_it_t it;
    sp_pgrid_begin(g, wx, wz, clearance + 6.0f, &it);
    int i;
    while ((i = sp_pgrid_next(&it)) >= 0) {
        const sp_prop_t *p = &g->props[i];
        float px, pz;
        if (sp_world_building_door_pos(p, &px, &pz)) {
            float dx = wx - px, dz = wz - pz;
            if (dx * dx + dz * dz < c2) return true;
        } else if (p->kind == PROP_PLAQUE || p->kind == PROP_MSG_POST ||
                   p->kind == PROP_KIOSK || p->kind == PROP_PORTAL || p->kind == PROP_CAVE_ENTRANCE) {
            float dx = wx - p->x, dz = wz - p->z;
            if (dx * dx + dz * dz < c2) return true;
        }
    }
    for (int i = 0; i < g->nportals; i++) {
        float dx = wx - g->portals[i].x, dz = wz - g->portals[i].z;
        if (dx * dx + dz * dz < c2) return true;
    }
    return false;
}

void sp_world_nudge_npcs_clear_of_pois(sp_game_t *g) {
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone) continue;
        if (!sp_world_is_door_or_sign_poi(g, n->home_x, n->home_z, 2.7f)) continue;
        bool moved = false;
        for (float r = 1.6f; r <= 5.6f && !moved; r += 1.0f) {
            for (int a = 0; a < 12; a++) {
                float ang = (float)a * (6.2831853f / 12.0f);
                float cx = n->home_x + cosf(ang) * r;
                float cz = n->home_z + sinf(ang) * r;
                if (sp_world_is_walkable(g, cx, cz, 0.55f) && !sp_world_is_door_or_sign_poi(g, cx, cz, 2.7f)) {
                    n->home_x = n->x = cx;
                    n->home_z = n->z = cz;
                    moved = true;
                    break;
                }
            }
        }
    }
}

/* Desert biome detector (Sunstone Desert theme OR broad inland sand dunes -> Lamia reskin!) */
bool sp_world_is_desert_at(const sp_game_t *g, float wx, float wz) {
    if (g->is_underground) return false;
    if (g->map_theme == 5) return true; /* Sunstone Desert Area Skin! */
    int tx = (int)floorf(wx / SP_TILE_SIZE);
    int tz = (int)floorf(wz / SP_TILE_SIZE);
    if (tx < 2 || tx >= g->map_w - 2 || tz < 2 || tz >= g->map_h - 2) return false;
    if (g->tiles[tz * g->map_w + tx] != TILE_SAND) return false;
    /* Inland sand far from ocean = Desert; beach sand touching ocean = Coastal! */
    for (int dz = -3; dz <= 3; dz++) {
        for (int dx = -3; dx <= 3; dx++) {
            int nx = tx + dx, nz = tz + dz;
            if (nx >= 0 && nx < g->map_w && nz >= 0 && nz < g->map_h && g->tiles[nz * g->map_w + nx] == TILE_OCEAN)
                return false;
        }
    }
    return true;
}

/* Merfolk movement tile rule:
 * - Underground cave/grotto: ALL non-wall water & land tiles are traversable!
 * - Desert (Lamia snake-people): ALL walkable desert terrain!
 * - Overland coastal/ponds: restricted to water ponds, shallow shore & offshore rocks! */
bool sp_world_is_merfolk_tile(const sp_game_t *g, float wx, float wz) {
    int tx = (int)floorf(wx / SP_TILE_SIZE);
    int tz = (int)floorf(wz / SP_TILE_SIZE);
    if (tx < 1 || tx >= g->map_w - 1 || tz < 1 || tz >= g->map_h - 1) return false;
    uint8_t tl = g->tiles[tz * g->map_w + tx];
    if (tile_is_wall(tl)) return false;
    /* Solid prop check */
    for (int i = 0; i < g->nprops; i++) {
        const sp_prop_t *p = &g->props[i];
        if (!p->solid || p->radius <= 0.0f) continue;
        float dx = wx - p->x, dz = wz - p->z;
        float rr = 0.65f + p->radius;
        if (dx * dx + dz * dz < rr * rr) return false;
    }
    if (g->is_underground) return true; /* Merfolk roam BOTH water & cave floor in Merfolk Grotto! */
    if (sp_world_is_desert_at(g, wx, wz)) return (tl != TILE_OCEAN); /* Desert Lamia roam dry desert! */
    /* Overland Merfolk: water ponds, shore waterline, and offshore rocks! */
    if (tl == TILE_OCEAN) return true;
    for (int dz = -1; dz <= 1; dz++) {
        for (int dx = -1; dx <= 1; dx++) {
            int nx = tx + dx, nz = tz + dz;
            if (nx >= 0 && nx < g->map_w && nz >= 0 && nz < g->map_h && g->tiles[nz * g->map_w + nx] == TILE_OCEAN)
                return (tl == TILE_SAND);
        }
    }
    return false;
}

/* ── Day/Night Cycle, Sky Gradient & Weather ────────────────────────────── */
static int s_sky_top[3] = { 62, 138, 224 };
static int s_sky_bot[3] = { 172, 214, 246 };

static uint32_t sky_hash(uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

void sp_world_sky_row(uint16_t *row, int y, int w, void *ctx) {
    const sp_game_t *g = (const sp_game_t *)ctx;
    int h = g->fb_h > 0 ? g->fb_h : 600;
    /* Deep Cosmic Aether Starfield Sky + Subtle Teal/Violet Nebula Wisps when aboard Space Station! */
    if (g->is_space_station) {
        float ny = (float)y / (float)(h > 1 ? h - 1 : 1);
        int yaw_px  = (int)(g->cam_yaw * ((float)w / 76.0f));
        float nb = 1.0f - fabsf(ny - 0.44f) * 2.4f;
        if (nb < 0.0f) nb = 0.0f;
        int br0 = 4 + (int)(nb * 18.0f);
        int bg0 = 6 + (int)(nb * 22.0f);
        int bb0 = 16 + (int)(nb * 44.0f);
        for (int x = 0; x < w; x += 4) {
            int wx = (x + yaw_px) >> 5;
            int wisp = (int)(sky_hash((uint32_t)(wx + 512), (uint32_t)((y >> 4) + 512)) & 31u);
            int nr = br0 + (int)(nb * (float)wisp * 0.45f);
            int ng = bg0 + (int)(nb * (float)(31 - wisp) * 0.55f);
            int nb_c = bb0 + (int)(nb * (float)wisp * 0.75f);
            uint16_t bgc = sp_rgb565(nr, ng, nb_c);
            row[x] = bgc;
            if (x + 1 < w) row[x + 1] = bgc;
            if (x + 2 < w) row[x + 2] = bgc;
            if (x + 3 < w) row[x + 3] = bgc;
        }
        /* Full 360-degree twinkling starfield (top AND bottom of viewport so looking down at Discworld is pure space!) */
        int sy_cell = (y + (int)(g->cam_pitch * 5.2f)) >> 2;
        int tw_tick = (int)(g->sim_time * 3.2f);
        for (int x = 0; x < w; x += 3) {
            int sx_cell = (x + yaw_px) >> 2;
            uint32_t hv = sky_hash((uint32_t)(sx_cell + 8192), (uint32_t)(sy_cell + 8192));
            if ((hv & 63u) == 0u) {
                int tw = ((hv >> 8) + (uint32_t)tw_tick) & 7u;
                int lv = (tw == 0) ? 145 : ((tw == 4) ? 195 : 248);
                int ox = x + (int)((hv >> 12) & 2u);
                int tint = (int)((hv >> 14) & 3u);
                int sr = (tint == 1) ? (lv * 210 >> 8) : lv;
                int sg = (tint == 2) ? (lv * 225 >> 8) : lv;
                int sb = (tint == 3) ? (lv * 190 >> 8) : lv;
                if (ox < w) row[ox] = sp_rgb565(sr, sg, sb);
                if ((hv & 256u) && ox + 1 < w) row[ox + 1] = sp_rgb565(sr >> 1, sg >> 1, sb >> 1);
            }
        }
        return;
    }
    float pitch_shift = g->cam_pitch * 0.011f;
    float t = (float)y / (float)(h > 1 ? h - 1 : 1) + pitch_shift;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    int br = (int)(s_sky_top[0] + (s_sky_bot[0] - s_sky_top[0]) * t);
    int bg = (int)(s_sky_top[1] + (s_sky_bot[1] - s_sky_top[1]) * t);
    int bb = (int)(s_sky_top[2] + (s_sky_bot[2] - s_sky_top[2]) * t);
    uint16_t c = sp_rgb565(br, bg, bb);
    int fx = 0;
    if (!((uintptr_t)row & 3)) {
        uint32_t c32 = (uint32_t)c | ((uint32_t)c << 16);
        uint32_t *r32 = (uint32_t *)row;
        int w2 = w >> 1;
        for (int i = 0; i < w2; i++) r32[i] = c32;
        fx = w2 << 1;
    }
    for (; fx < w; fx++) row[fx] = c;

    /* Outdoor Sky Dome: Twinkling Stars, Drifting Clouds, Moving Golden Sun & Crescent Silver Moon! */
    if (g->zone != ZONE_ISLAND || g->is_underground) return;
    float horizon_y = (float)h * (0.56f - pitch_shift);
    if ((float)y > horizon_y + 12.0f) return;

    float sun_ang = (g->time_of_day - 6.0f) * (3.1415926f / 12.0f);
    float sun_sin = sinf(sun_ang);
    float fov_x = 76.0f, fov_y = 48.0f;

    /* 1. Twinkling Night / Dusk Starfield (anchored to 3D sky dome yaw & pitch!) */
    if (sun_sin < 0.10f && (float)y < horizon_y - 4.0f) {
        int sy_cell = (y + (int)(g->cam_pitch * 5.2f)) >> 2;
        int yaw_px  = (int)(g->cam_yaw * ((float)w / fov_x));
        int tw_tick = (int)(g->sim_time * 3.0f);
        float star_vis = (0.10f - sun_sin) * 2.2f;
        if (star_vis > 1.0f) star_vis = 1.0f;
        if (g->weather == WEATHER_FOGGY) star_vis *= 0.35f;
        else if (g->weather == WEATHER_DRIZZLE) star_vis *= 0.55f;
        int star_lvl = (int)(225.0f * star_vis);
        if (star_lvl > 32) {
            for (int x = 0; x < w; x += 4) {
                int sx_cell = (x + yaw_px) >> 2;
                uint32_t hv = sky_hash((uint32_t)(sx_cell + 4096), (uint32_t)(sy_cell + 4096));
                if ((hv & 127u) == 0u) {
                    int tw = ((hv >> 8) + (uint32_t)tw_tick) & 7u;
                    int lv = star_lvl - (tw == 0 ? 70 : (tw == 4 ? 35 : 0));
                    if (lv < 40) lv = 40;
                    int sr = br + ((lv * 255) >> 8); if (sr > 255) sr = 255;
                    int sg = bg + ((lv * 252) >> 8); if (sg > 255) sg = 255;
                    int sb = bb + ((lv * 240) >> 8); if (sb > 255) sb = 255;
                    int ox = x + (int)((hv >> 12) & 3u);
                    if (ox < w) row[ox] = sp_rgb565(sr, sg, sb);
                    if ((hv & 256u) && ox + 1 < w) row[ox + 1] = sp_rgb565((sr + br) >> 1, (sg + bg) >> 1, (sb + bb) >> 1);
                }
            }
        }
    }

    /* 2. Soft Painterly 2-Octave Cumulus Clouds (Sunlit Tops + Soft Shaded Undersides — ZERO harsh blotches!) */
    if ((float)y < horizon_y - 2.0f) {
        float ny = ((float)y / (horizon_y > 16.0f ? horizon_y : 16.0f));
        if (ny > 0.04f && ny < 0.90f) {
            /* Sunlit top & shaded underside palette per time of day */
            int tr, tg, tb, ur, ug, ub;
            if (sun_sin > 0.18f) {
                tr = 252; tg = 250; tb = 244;
                ur = 178; ug = 196; ub = 222;
            } else if (sun_sin > -0.18f) {
                tr = 255; tg = 204; tb = 148;
                ur = 132; ug = 98;  ub = 138;
            } else {
                tr = 92;  tg = 108; tb = 146;
                ur = 36;  ug = 46;  ub = 72;
            }
            if (g->weather == WEATHER_DRIZZLE || g->weather == WEATHER_FOGGY) {
                tr = (tr * 3 + 128) >> 2; tg = (tg * 3 + 134) >> 2; tb = (tb * 3 + 146) >> 2;
            }
            /* Smooth dome envelope: thick cumulus mid-sky, fading softly at zenith & horizon */
            float hfade = (ny < 0.25f) ? ((ny - 0.04f) / 0.21f) : ((ny > 0.72f) ? ((0.90f - ny) / 0.18f) : 1.0f);
            if (hfade < 0.0f) hfade = 0.0f;
            int env_i = (int)(hfade * 255.0f);
            int cov = (g->weather == WEATHER_CLEAR) ? 136 : (g->weather == WEATHER_BREEZY ? 122 : 102);
            int drift1 = (int)(g->sim_time * 4.0f) + (int)(g->cam_yaw * ((float)w / fov_x));
            int drift2 = (int)(g->sim_time * 6.5f) + (int)(g->cam_yaw * ((float)w / fov_x));
            /* 2-octave smooth bilinear value noise (64px macro puffs + 32px wispy edges) */
            float cy1 = ny * 3.8f;
            int iy1 = (int)cy1, fy1 = (int)((cy1 - (float)iy1) * 256.0f);
            float cy2 = ny * 7.6f;
            int iy2 = (int)cy2, fy2 = (int)((cy2 - (float)iy2) * 256.0f);
            int shade_t = (fy1 * 200) >> 8; /* Brighter on upper crest, softly shaded underneath */
            int cr = tr + (((ur - tr) * shade_t) >> 8);
            int cg = tg + (((ug - tg) * shade_t) >> 8);
            int cb = tb + (((ub - tb) * shade_t) >> 8);
            /* Cell-cached 2-octave bilinear cumulus clouds: ~25x fewer sky_hash calls per row! */
            int prev_ix1 = 0x7fffffff, prev_ix2 = 0x7fffffff;
            int l1 = 0, r1 = 0, l2 = 0, r2 = 0;
            uint32_t y1_a = (uint32_t)(iy1 * 31 + 7), y1_b = (uint32_t)((iy1 + 1) * 31 + 7);
            uint32_t y2_a = (uint32_t)(iy2 * 19 + 13), y2_b = (uint32_t)((iy2 + 1) * 19 + 13);
            for (int x = 0; x < w; x += 4) {
                int x1 = x + drift1;
                int ix1 = x1 >> 6, fx1 = (x1 & 63) << 2;
                if (ix1 != prev_ix1) {
                    prev_ix1 = ix1;
                    int a00 = (int)(sky_hash((uint32_t)(ix1 + 1024), y1_a) & 255u);
                    int a10 = (int)(sky_hash((uint32_t)(ix1 + 1025), y1_a) & 255u);
                    int a01 = (int)(sky_hash((uint32_t)(ix1 + 1024), y1_b) & 255u);
                    int a11 = (int)(sky_hash((uint32_t)(ix1 + 1025), y1_b) & 255u);
                    l1 = a00 + (((a01 - a00) * fy1) >> 8);
                    r1 = a10 + (((a11 - a10) * fy1) >> 8);
                }
                int n1_c = l1 + (((r1 - l1) * fx1) >> 8);

                int x2 = x + drift2;
                int ix2 = x2 >> 5, fx2 = (x2 & 31) << 3;
                if (ix2 != prev_ix2) {
                    prev_ix2 = ix2;
                    int b00 = (int)(sky_hash((uint32_t)(ix2 + 4096), y2_a) & 255u);
                    int b10 = (int)(sky_hash((uint32_t)(ix2 + 4097), y2_a) & 255u);
                    int b01 = (int)(sky_hash((uint32_t)(ix2 + 4096), y2_b) & 255u);
                    int b11 = (int)(sky_hash((uint32_t)(ix2 + 4097), y2_b) & 255u);
                    l2 = b00 + (((b01 - b00) * fy2) >> 8);
                    r2 = b10 + (((b11 - b10) * fy2) >> 8);
                }
                int n2_c = l2 + (((r2 - l2) * fx2) >> 8);

                int v = (n1_c * 3 + n2_c) >> 2;
                int d = ((v - cov) * env_i) >> 8;
                if (d > 4) {
                    int a = d * 2; if (a > 178) a = 178;
                    int nr = br + (((cr - br) * a) >> 8);
                    int ng = bg + (((cg - bg) * a) >> 8);
                    int nb_c = bb + (((cb - bb) * a) >> 8);
                    uint16_t cc = sp_rgb565(nr, ng, nb_c);
                    row[x] = cc;
                    if (x + 1 < w) row[x + 1] = cc;
                    if (x + 2 < w) row[x + 2] = cc;
                    if (x + 3 < w) row[x + 3] = cc;
                }
            }
        }
    }

    /* 2b. Distant Slow-Drifting Steampunk Airship Silhouette over the Continent! (Zero 3D tris!) */
    if (g->is_custom_map && strstr(g->custom_map_file, "continent") != NULL && (float)y < horizon_y - 16.0f) {
        float ship_az = fmodf(215.0f + g->sim_time * 0.45f, 360.0f);
        float da = ship_az - g->cam_yaw;
        while (da >  180.0f) da -= 360.0f;
        while (da < -180.0f) da += 360.0f;
        if (fabsf(da) < 42.0f) {
            int ax = (int)((float)w * (0.5f + da / fov_x));
            int ay = (int)(horizon_y * 0.46f);
            int dy = y - ay;
            if (dy >= -7 && dy <= 10) {
                uint16_t hull_c = sp_rgb565((br + 148) >> 1, (bg + 138) >> 1, (bb + 124) >> 1);
                uint16_t band_c = sp_rgb565((br + 178) >> 1, (bg + 142) >> 1, (bb + 86) >> 1);
                uint16_t gond_c = sp_rgb565((br + 88) >> 1,  (bg + 64) >> 1,  (bb + 48) >> 1);
                if (dy >= -7 && dy <= 4) {
                    /* Elliptical dirigible balloon envelope + rear tail fin */
                    int hw = 17 - (dy * dy) / 3;
                    if (hw > 3) {
                        uint16_t col = (dy == -1 || dy == 0) ? band_c : hull_c;
                        for (int x = ax - hw; x <= ax + hw; x++) if (x >= 0 && x < w) row[x] = col;
                    }
                    if (dy >= -5 && dy <= 2 && ax - 19 >= 0 && ax - 15 < w) {
                        for (int x = ax - 19; x <= ax - 15; x++) if (x >= 0 && x < w) row[x] = gond_c;
                    }
                } else if (dy >= 6 && dy <= 9) {
                    /* Underslung brass/wood gondola cabin */
                    for (int x = ax - 6; x <= ax + 6; x++) if (x >= 0 && x < w) row[x] = gond_c;
                }
            }
        }
    }

    /* 3. Moving Golden Sun & Glowing Crescent Silver Moon! */
    float sun_az = fmodf(90.0f + (g->time_of_day - 6.0f) * 15.0f + 720.0f, 360.0f);
    float sun_el = sun_sin * 42.0f;
    if (sun_el > -6.0f) {
        float da = sun_az - g->cam_yaw;
        while (da >  180.0f) da -= 360.0f;
        while (da < -180.0f) da += 360.0f;
        if (fabsf(da) < 52.0f) {
            int sx = (int)((float)w * (0.5f + da / fov_x));
            int sy = (int)(horizon_y - (sun_el / fov_y) * (float)h);
            int dy = y - sy;
            int r_halo = (w >= 800) ? 34 : 24;
            int r_core = (w >= 800) ? 14 : 10;
            if (dy >= -r_halo && dy <= r_halo) {
                int x0 = sx - r_halo; if (x0 < 0) x0 = 0;
                int x1 = sx + r_halo; if (x1 >= w) x1 = w - 1;
                int rh2 = r_halo * r_halo, rc2 = r_core * r_core;
                for (int x = x0; x <= x1; x++) {
                    int dx = x - sx, d2 = dx * dx + dy * dy;
                    if (d2 <= rc2) {
                        row[x] = sp_rgb565(255, 250, 206);
                    } else if (d2 < rh2) {
                        int f = ((rh2 - d2) * 165) / rh2;
                        int nr = br + (((255 - br) * f) >> 8);
                        int ng = bg + (((216 - bg) * f) >> 8);
                        int nb = bb + (((112 - bb) * f) >> 8);
                        row[x] = sp_rgb565(nr, ng, nb);
                    }
                }
            }
        }
    }

    float moon_az = fmodf(sun_az + 180.0f, 360.0f);
    float moon_el = -sun_el;
    if (moon_el > -5.0f) {
        float da = moon_az - g->cam_yaw;
        while (da >  180.0f) da -= 360.0f;
        while (da < -180.0f) da += 360.0f;
        if (fabsf(da) < 52.0f) {
            int mx = (int)((float)w * (0.5f + da / fov_x));
            int my = (int)(horizon_y - (moon_el / fov_y) * (float)h);
            int dy = y - my;
            int r_halo = (w >= 800) ? 26 : 18;
            int r_core = (w >= 800) ? 12 : 9;
            if (dy >= -r_halo && dy <= r_halo) {
                int x0 = mx - r_halo; if (x0 < 0) x0 = 0;
                int x1 = mx + r_halo; if (x1 >= w) x1 = w - 1;
                int rh2 = r_halo * r_halo, rc2 = r_core * r_core;
                for (int x = x0; x <= x1; x++) {
                    int dx = x - mx, d2 = dx * dx + dy * dy;
                    if (d2 <= rc2) {
                        /* Subtle lunar sea craters & silver rim */
                        int cr_d = (dx + 3) * (dx + 3) + (dy + 2) * (dy + 2);
                        row[x] = (cr_d < 22) ? sp_rgb565(196, 206, 224) : sp_rgb565(238, 244, 255);
                    } else if (d2 < rh2) {
                        int f = ((rh2 - d2) * 120) / rh2;
                        int nr = br + (((186 - br) * f) >> 8);
                        int ng = bg + (((210 - bg) * f) >> 8);
                        int nb = bb + (((252 - bb) * f) >> 8);
                        row[x] = sp_rgb565(nr, ng, nb);
                    }
                }
            }
        }
    }
}

void sp_world_update_env(sp_game_t *g, float dt) {
    /* Gentle day/night cycle: 24 in-game hours = ~4 real minutes (0.10 hr/sec) */
    g->time_of_day += dt * 0.10f;
    if (g->time_of_day >= 24.0f) {
        g->time_of_day -= 24.0f;
        g->day_count++;
    }

    /* Weather transitions naturally every ~75 seconds (Server/Host owns canonical weather for LAN Clients!) */
    if (g->lan_role != LAN_CLIENT) {
        g->weather_timer -= dt;
        if (g->weather_timer <= 0.0f) {
            g->weather = (sp_weather_t)(rng_next() % WEATHER_COUNT);
            g->weather_timer = 65.0f + (float)(rng_next() % 45);
        }
    }

    e3d_params *pm = e3d_params_get(g->e3d);
    e3d_light  *lt = e3d_light_get(g->e3d);

    if (g->zone == ZONE_INN) {
        /* Cozy fireplace & candle hearth pools with soft corner shadows for sneaking! */
        s_sky_top[0] = 32; s_sky_top[1] = 22; s_sky_top[2] = 18;
        s_sky_bot[0] = 56; s_sky_bot[1] = 38; s_sky_bot[2] = 26;
        pm->ambient = 0.44f; pm->diffuse = 0.62f;
        pm->fog_density = 0.008f; pm->fog_rgb565 = sp_rgb565(48, 34, 24);
        pm->dark_halo = true;
        pm->dark_min = 17;
        lt->pos[0] = 16.0f; lt->pos[1] = 12.0f; lt->pos[2] = 10.0f;
        lt->r = 255; lt->g = 224; lt->b = 176;
        sp_meshes_update_window_glow(g->e3d, 0.85f);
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

    /* Underground Custom Dungeon Maps (Merfolk Rocky Grotto vs Spider Lab Cave — 24/7 moody lighting!) */
    if (g->is_underground) {
        if (g->map_theme == 1) {
            /* Seafoa North Merfolk Rocky Grotto: damp coastal teal-slate mist */
            s_sky_top[0] = 8;  s_sky_top[1] = 20; s_sky_top[2] = 30;
            s_sky_bot[0] = 18; s_sky_bot[1] = 40; s_sky_bot[2] = 56;
            pm->ambient = 0.34f; pm->diffuse = 0.70f;
            pm->fog_density = 0.017f; pm->fog_rgb565 = sp_rgb565(16, 36, 52);
            pm->dark_halo = true; pm->dark_min = 10;
            lt->r = 166; lt->g = 224; lt->b = 248;
        } else {
            /* Seafoa South Spider Labyrinth Cave: deep dry cavern rock */
            s_sky_top[0] = 10; s_sky_top[1] = 10; s_sky_top[2] = 16;
            s_sky_bot[0] = 22; s_sky_bot[1] = 22; s_sky_bot[2] = 30;
            pm->ambient = 0.28f; pm->diffuse = 0.72f;
            pm->fog_density = 0.020f; pm->fog_rgb565 = sp_rgb565(20, 20, 28);
            pm->dark_halo = true; pm->dark_min = 9;
            lt->r = 216; lt->g = 198; lt->b = 180;
        }
        lt->pos[0] = g->px + 8.0f; lt->pos[1] = 16.0f; lt->pos[2] = g->pz - 8.0f;
        {
            static const float br_tbl[5] = { 0.60f, 0.80f, 1.00f, 1.22f, 1.48f };
            float br = br_tbl[g->brightness_lvl < 5 ? g->brightness_lvl : 2];
            pm->ambient *= br; pm->diffuse *= br;
            if (pm->ambient > 1.15f) pm->ambient = 1.15f;
            if (pm->diffuse > 1.25f) pm->diffuse = 1.25f;
            int dmin = (int)((float)pm->dark_min * br);
            pm->dark_min = (dmin < 5) ? 5 : (dmin > 24 ? 24 : dmin);
        }
        if (g->fog_mode == 0) pm->fog_density = 0.0f;
        else if (g->fog_mode == 1) pm->fog_density *= 1.50f;
        else if (g->fog_mode == 3) pm->fog_density *= 0.65f;
        sp_meshes_update_window_glow(g->e3d, 0.90f);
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
        /* Golden Dawn / Dusk — street lamps & torches begin casting warm pools as evening settles! */
        s_sky_top[0] = 92;  s_sky_top[1] = 66;  s_sky_top[2] = 118;
        s_sky_bot[0] = 236; s_sky_bot[1] = 138; s_sky_bot[2] = 88;
        pm->ambient = 0.38f;
        pm->diffuse = 0.62f;
        pm->dark_halo = (sun < 0.04f);
        pm->dark_min = 22;
        lt->r = 255; lt->g = 192; lt->b = 132;
    } else {
        /* Crisp Starry Moonlit Night with gentle warm village lantern halos (NO green blowout!) */
        s_sky_top[0] = 10; s_sky_top[1] = 16; s_sky_top[2] = 36;
        s_sky_bot[0] = 22; s_sky_bot[1] = 34; s_sky_bot[2] = 64;
        pm->ambient = 0.34f;
        pm->diffuse = 0.50f;
        pm->dark_halo = true;
        pm->dark_min = 13; /* Refined moonlit shadow vs lantern contrast for stealth hiding! */
        lt->r = 186; lt->g = 204; lt->b = 246;
    }
    /* Lights Out late at night (22:00..05:30) once villagers are asleep indoors! */
    g->lights_out = (g->zone == ZONE_ISLAND && !g->is_underground && (hr >= 22.0f || hr < 5.5f));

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

    /* Dynamic Dusk/Night Window & Shoji Glow (smooth transition from sunlit glass -> warm hearth amber!) */
    {
        float night_amt = 0.0f;
        if (sun < 0.22f) {
            night_amt = (0.22f - sun) / 0.45f;
            if (night_amt > 1.0f) night_amt = 1.0f;
        }
        /* Keep cozy evening glow in towns, dim slightly during deep lights-out sleep hours */
        if (g->lights_out) night_amt *= 0.42f;
        sp_meshes_update_window_glow(g->e3d, night_amt);
    }
}

void sp_world_weapon_label(const sp_game_t *g, char *out, size_t sz) {
    static const char *const cls_w[CLASS_COUNT] = {
        "Blade", "Staff", "Mace", "Broadsword", "Blaster", "Bow", "Wraps", "Wand"
    };
    static const char *const tier_p[4] = { "Starter", "Iron", "Steel", "Lancer" };
    int c = ((int)g->hero_class >= 0 && (int)g->hero_class < CLASS_COUNT) ? (int)g->hero_class : 0;
    int t = (g->weapon_tier >= 0 && g->weapon_tier < 4) ? g->weapon_tier : 0;
    if (g->has_katana && g->equip_katana) {
        static const char *const k_tier[4] = { "Katana", "Tempered Katana", "Master Katana", "Imperial Katana" };
        if (g->weapon_plus > 0) snprintf(out, sz, "%s +%d", k_tier[t], g->weapon_plus);
        else                    snprintf(out, sz, "%s", k_tier[t]);
        return;
    }
    if (g->weapon_plus > 0) {
        snprintf(out, sz, "%s %s +%d", tier_p[t], cls_w[c], g->weapon_plus);
    } else if (t == 0 && g->has_starter_weap) {
        snprintf(out, sz, "Starter %s (0G)", cls_w[c]);
    } else if (t == 0 && !g->has_starter_weap && g->weapon_plus == 0) {
        snprintf(out, sz, "Bare Hands");
    } else {
        snprintf(out, sz, "%s %s", tier_p[t], cls_w[c]);
    }
}

void sp_world_armor_label(const sp_game_t *g, char *out, size_t sz) {
    static const char *const tier_a[4] = { "Starter Tunic", "Leather Vest", "Chain Mail", "Sunplate" };
    int t = (g->armor_tier >= 0 && g->armor_tier < 4) ? g->armor_tier : 0;
    if (g->armor_plus > 0) {
        snprintf(out, sz, "%s +%d", tier_a[t], g->armor_plus);
    } else if (t == 0 && g->has_starter_armor) {
        snprintf(out, sz, "Starter Tunic (0G)");
    } else if (t == 0 && !g->has_starter_armor && g->armor_plus == 0) {
        snprintf(out, sz, "Traveler Cloth");
    } else {
        snprintf(out, sz, "%s", tier_a[t]);
    }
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
    uint8_t  perf_surf;         /* 0 = Native Sharp UI, 1 = PPA Perf Surface (former pad0 -> 100% v10-compatible!) */
    float    px, pz, pyaw, cam_yaw;
    int      hp, max_hp, gold, coffee, potions;
    int      weapon_tier, armor_tier;
    int      loot[10];
    int      missions_cleared[MSTYLE_COUNT][MDIFF_COUNT];
    float    time_of_day;
    int      day_count;
    int      render_scale;
    int      aa_mode;
    uint8_t  show_fps;
    uint8_t  first_person;
    uint8_t  target_fps;        /* 0 = Off (Max FPS), 20, 30, 60 (stored in former pad1[0] -> 100% v10-compatible!) */
    uint8_t  dyn_scale_saved;   /* 0 = legacy default, 1 = OFF, 2 = ON (stored in former pad1[1]) */
    int      level;
    int      xp;
    int      xp_next;
    int      monsters_slain;
    /* v4 tail fields (keeps v2/v3 offsets 100% unchanged!) */
    int      antidote_herbs;
    uint8_t  has_antidote_skill;
    uint8_t  herb_quest_state;
    uint8_t  torches;
    uint8_t  torches_saved;
    /* v5 tail fields: Controller layout preset + custom button bindings! */
    uint8_t  ctrl_preset;
    uint8_t  brightness_lvl;
    uint8_t  audio_mode;
    uint8_t  audio_vol;
    uint32_t ctrl_bind[ACT_COUNT];
    /* v8 tail fields: Forge +1 upgrade levels & salvaged equipment pieces! */
    int      weapon_plus;
    int      armor_plus;
    int      equip_weap_pieces;
    int      equip_armor_pieces;
    uint8_t  has_starter_weap;
    uint8_t  has_starter_armor;
    uint8_t  has_katana;
    uint8_t  equip_katana;
    /* v9 tail fields: Perspone-SMO v1.0 Body 1/2, Start City, Main Storyline, Radial Dungeons, Big Bad & Map! */
    uint8_t  body_type;
    uint8_t  start_city;
    uint8_t  story_stage;
    uint8_t  big_bad_clears;
    uint8_t  radial_done_mask;
    uint8_t  active_goal;
    char     saved_map[48];
    /* v10 tail fields: "Gotta Read Them All" 48-plaque bitmask & Guild Follower Tickets! */
    uint64_t plaques_found_mask;
    uint8_t  follower_tickets;
    uint8_t  plaque_reward_mask;
} sp_save_data_t;

bool sp_world_save_game(const sp_game_t *g) {
    sp_save_data_t d;
    memset(&d, 0, sizeof(d));
    d.magic = SP_SAVE_MAGIC;
    d.version = 10;
    snprintf(d.player_name, sizeof(d.player_name), "%s", g->player_name);
    d.zone = (uint8_t)(g->zone == ZONE_MISSION ? ZONE_ISLAND : g->zone);
    d.hero_class = (uint8_t)g->hero_class;
    d.weather = (uint8_t)g->weather;
    d.perf_surf = g->perf_surf ? 1 : 0;
    d.px = (g->zone == ZONE_MISSION) ? 96.0f : g->px;
    d.pz = (g->zone == ZONE_MISSION) ? 67.5f : g->pz;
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
    d.show_fps = (uint8_t)((g->show_fps ? 1 : 0) | (g->show_party_hud ? 2 : 0) | (g->show_touch_hud ? 4 : 0));
    d.first_person = g->first_person ? 1 : 0;
    d.target_fps = g->target_fps;
    d.dyn_scale_saved = g->dyn_scale ? 2 : 1;
    d.level = g->level > 0 ? g->level : 1;
    d.xp = g->xp;
    d.xp_next = g->xp_next >= 50 ? g->xp_next : 100;
    d.monsters_slain = g->monsters_slain;
    d.antidote_herbs = g->loot[LOOT_ANTIDOTE_HERB];
    d.has_antidote_skill = g->has_antidote_skill ? 1 : 0;
    d.herb_quest_state = g->herb_quest_state;
    d.torches = (uint8_t)(g->torches < 0 ? 0 : (g->torches > 99 ? 99 : g->torches));
    d.torches_saved = 1;
    d.ctrl_preset = g->ctrl_preset;
    d.brightness_lvl = g->brightness_lvl;
    d.audio_mode = g->audio_mode;
    d.audio_vol = (uint8_t)(g->audio_vol < 0 ? 0 : (g->audio_vol > 100 ? 100 : g->audio_vol));
    memcpy(d.ctrl_bind, g->ctrl_bind, sizeof(d.ctrl_bind));
    d.weapon_plus = g->weapon_plus;
    d.armor_plus = g->armor_plus;
    d.equip_weap_pieces = g->equip_weap_pieces;
    d.equip_armor_pieces = g->equip_armor_pieces;
    d.has_starter_weap = g->has_starter_weap ? 1 : 0;
    d.has_starter_armor = g->has_starter_armor ? 1 : 0;
    d.has_katana = g->has_katana ? 1 : 0;
    d.equip_katana = g->equip_katana ? 1 : 0;
    d.body_type = g->body_type;
    d.start_city = g->start_city;
    d.story_stage = g->story_stage;
    d.big_bad_clears = g->big_bad_clears;
    d.radial_done_mask = g->radial_done_mask;
    d.active_goal = g->active_goal;
    snprintf(d.saved_map, sizeof(d.saved_map), "%.47s", g->is_custom_map ? g->custom_map_file : "");
    d.plaques_found_mask = g->plaques_found_mask;
    d.follower_tickets   = g->follower_tickets;
    d.plaque_reward_mask = g->plaque_reward_mask;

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
    size_t v3_sz = offsetof(sp_save_data_t, antidote_herbs);
    size_t v4_sz = offsetof(sp_save_data_t, ctrl_preset);
    size_t v7_sz = offsetof(sp_save_data_t, weapon_plus);
    size_t v8_sz = offsetof(sp_save_data_t, body_type);
    size_t v9_sz = offsetof(sp_save_data_t, plaques_found_mask);
    if (d.magic != SP_SAVE_MAGIC ||
        !((d.version == 2 && nr >= v2_sz) || (d.version == 3 && nr >= v3_sz) ||
          (d.version == 4 && nr >= v4_sz) || ((d.version >= 5 && d.version <= 7) && nr >= v7_sz) ||
          (d.version == 8 && nr >= v8_sz) || (d.version == 9 && nr >= v9_sz) ||
          (d.version == 10 && nr == sizeof(d))))
        return false;

    if (d.player_name[0]) snprintf(g->player_name, sizeof(g->player_name), "%.14s", d.player_name);
    g->hero_class = (d.hero_class < CLASS_COUNT) ? (sp_class_t)d.hero_class : CLASS_FIGHTER;
    g->weather = (d.weather < WEATHER_COUNT) ? (sp_weather_t)d.weather : WEATHER_CLEAR;
    g->perf_surf = (d.perf_surf != 0);
    g->max_hp = d.max_hp >= 100 ? d.max_hp : 100;
    g->hp = d.hp > 0 ? d.hp : g->max_hp;
    if (g->hp > g->max_hp) g->hp = g->max_hp;
    g->gold = d.gold; g->coffee = d.coffee; g->potions = d.potions;
    g->weapon_tier = d.weapon_tier; g->armor_tier = d.armor_tier;
    memcpy(g->loot, d.loot, sizeof(d.loot));
    g->loot[LOOT_ANTIDOTE_HERB] = (d.version >= 4 && d.antidote_herbs > 0) ? d.antidote_herbs : 0;
    g->has_antidote_skill = (d.version >= 4 && d.has_antidote_skill != 0);
    g->herb_quest_state = (d.version >= 4) ? d.herb_quest_state : 0;
    g->torches = (d.version >= 4 && d.torches_saved) ? (int)d.torches : 3;
    if (d.version >= 5) {
        g->ctrl_preset = (d.ctrl_preset <= 2) ? d.ctrl_preset : 0;
        if (d.brightness_lvl < 5) g->brightness_lvl = d.brightness_lvl;
        if (d.audio_mode < 4) g->audio_mode = d.audio_mode;
        if (d.audio_vol <= 100) g->audio_vol = (int)d.audio_vol;
        if (d.version >= 7) {
            bool valid_bind = false;
            for (int i = 0; i < ACT_COUNT; i++) if (d.ctrl_bind[i] != 0) valid_bind = true;
            if (valid_bind) memcpy(g->ctrl_bind, d.ctrl_bind, sizeof(g->ctrl_bind));
        }
    }
    if (d.version >= 8) {
        g->weapon_plus = d.weapon_plus > 0 ? d.weapon_plus : 0;
        g->armor_plus  = d.armor_plus  > 0 ? d.armor_plus  : 0;
        g->equip_weap_pieces  = d.equip_weap_pieces  > 0 ? d.equip_weap_pieces  : 0;
        g->equip_armor_pieces = d.equip_armor_pieces > 0 ? d.equip_armor_pieces : 0;
        g->has_starter_weap   = (d.has_starter_weap != 0);
        g->has_starter_armor  = (d.has_starter_armor != 0);
        g->has_katana         = (d.has_katana != 0);
        g->equip_katana       = (d.has_katana != 0 && d.equip_katana != 0);
    } else {
        g->has_starter_weap = true;
        g->has_starter_armor = true;
    }
    if (d.version >= 9) {
        g->body_type        = d.body_type ? 1 : 0;
        g->start_city       = d.start_city < 8 ? d.start_city : 0;
        g->story_stage      = d.story_stage <= 7 ? d.story_stage : 0;
        g->big_bad_clears   = d.big_bad_clears;
        g->radial_done_mask = d.radial_done_mask;
        g->active_goal      = d.active_goal <= 7 ? d.active_goal : 0;
        if (d.saved_map[0]) {
            snprintf(g->custom_map_file, sizeof(g->custom_map_file), "%.47s", d.saved_map);
            g->is_custom_map = true;
        }
    }
    if (d.version >= 10) {
        g->plaques_found_mask = d.plaques_found_mask;
        g->follower_tickets   = d.follower_tickets;
        g->plaque_reward_mask = d.plaque_reward_mask;
    }
    memcpy(g->missions_cleared, d.missions_cleared, sizeof(g->missions_cleared));
    g->time_of_day = (d.time_of_day >= 0.0f && d.time_of_day < 24.0f) ? d.time_of_day : 10.5f;
    g->day_count = d.day_count >= 1 ? d.day_count : 1;
    if (d.render_scale >= 50 && d.render_scale <= 100) g->render_scale = d.render_scale;
    g->aa_mode = d.aa_mode ? 1 : 0;
    g->show_fps       = (d.show_fps & 1) != 0;
    g->show_party_hud = (d.show_fps & 2) != 0;
    g->show_touch_hud = (d.show_fps & 4) != 0;
    g->first_person = (d.version >= 6) ? (d.first_person != 0) : true; /* First-Person default! */
    g->target_fps = (d.target_fps == 20 || d.target_fps == 30 || d.target_fps == 60) ? d.target_fps : 0;
    if (d.dyn_scale_saved == 1) g->dyn_scale = false;
    else if (d.dyn_scale_saved == 2) g->dyn_scale = true;
    g->level = (d.version >= 3 && d.level >= 1) ? d.level : 1;
    g->xp = (d.version >= 3 && d.xp >= 0) ? d.xp : 0;
    g->xp_next = (d.version >= 3 && d.xp_next >= 50) ? d.xp_next : (100 + (g->level - 1) * 45);
    g->monsters_slain = (d.version >= 3 && d.monsters_slain >= 0) ? d.monsters_slain : 0;

    if (d.zone == ZONE_INN) {
        FILE *probe = fopen("/sd/maps/0_archipelago_land.spmap", "rb");
        if (probe) {
            fclose(probe);
            g->is_custom_map = true;
            snprintf(g->custom_map_file, sizeof(g->custom_map_file), "0_archipelago_land.spmap");
            g->return_x = 724.0f; g->return_z = 1228.0f;
        }
        sp_world_load_inn(g);
        g->px = d.px; g->pz = d.pz; g->py = 0.0f;
    } else {
        sp_cmap_load_home(g, d.px, d.pz, true);
    }
    g->pyaw = d.pyaw;
    g->cam_yaw = d.cam_yaw;
    return true;
}
