/*
 * sprawl_npcs.c — Named Island Community Chatbots ("live on the island")
 * Context-aware dialogue: live Weather, Time of Day, Far-Off Rumors,
 * Offer Coffee & Sit Down, and keyword-aware free-text replies!
 */
#include "sprawl_npcs.h"
#include "sprawl_world.h"
#include "sprawl_net.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

static bool str_icontains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

static const char *time_greeting(float hr) {
    if (hr < 6.0f || hr >= 21.0f) return "Late night";
    if (hr < 12.0f) return "Good morning";
    if (hr < 17.5f) return "Good afternoon";
    return "Good evening";
}

void sp_npcs_init(sp_game_t *g) {
    static const struct {
        const char *name;
        const char *role;
        float x, z;
        uint32_t shirt, hat;
        uint8_t zone;
    } defs[SP_NPC_COUNT] = {
        { "Mina",   "Barista (Sprawl Roast)", 138.0f, 54.0f, 0xA85832u, 0xE8D8B8u, ZONE_ISLAND },
        { "Bram",   "General Shopkeeper",     142.0f, 68.0f, 0x3878A8u, 0x4C3828u, ZONE_ISLAND },
        { "Rowan",  "Mission Guide",          158.0f, 59.0f, 0x2E8C68u, 0xD8A838u, ZONE_ISLAND },
        { "Tessa",  "Island Botanist",        122.0f, 41.0f, 0x589844u, 0xC89C54u, ZONE_ISLAND },
        { "Kael",   "Practice Master",        101.0f, 69.0f, 0xB84444u, 0x3A3A48u, ZONE_ISLAND },
        { "Gideon", "Innkeeper (4 Bunks)",     16.0f, 10.5f, 0x7A4E98u, 0xD4B078u, ZONE_INN    },
    };

    g->nnpcs = SP_NPC_COUNT;
    for (int i = 0; i < SP_NPC_COUNT; i++) {
        sp_npc_t *n = &g->npcs[i];
        memset(n, 0, sizeof(*n));
        n->id = i;
        snprintf(n->name_buf, sizeof(n->name_buf), "%s", defs[i].name);
        snprintf(n->role_buf, sizeof(n->role_buf), "%s", defs[i].role);
        n->name = n->name_buf;
        n->role = n->role_buf;
        n->role_id = (uint8_t)i;
        n->model_id = (uint8_t)(6 + i);
        n->home_x = n->x = defs[i].x;
        n->home_z = n->z = defs[i].z;
        n->y = 0.4f;
        n->yaw = 90.0f;
        n->shirt_rgb = defs[i].shirt;
        n->hat_rgb   = defs[i].hat;
        n->zone      = defs[i].zone;
        n->chatter_cd = 4.0f + (float)i * 3.5f;
    }
}

static void npc_say_balloon(sp_npc_t *n, const char *txt, float secs) {
    snprintf(n->balloon, sizeof(n->balloon), "%.71s", txt);
    n->balloon_timer = secs;
}

/* Bind each NPC to their nearest house door (or Castle stairs for Vampire, or outdoor Tent if >38m from houses!) */
void sp_npcs_bind_schedules(sp_game_t *g) {
    float hr = g->time_of_day;
    bool is_f2 = (g->is_custom_map && str_icontains(g->custom_map_file, "castle_f2"));
    bool is_f1 = (g->is_custom_map && str_icontains(g->custom_map_file, "castle_f1"));

    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        n->is_nocturnal = (n->model_id == 12 || n->model_id == 13);
        n->is_prisoner  = (n->name && str_icontains(n->name, "Food"));
        n->has_home_door = false;
        n->door_x = n->home_x;
        n->door_z = n->home_z;
        n->walk_phase = 0.0f;

        if (n->zone == ZONE_INN || n->is_prisoner || (g->is_underground && n->model_id != 12)) {
            n->is_prisoner = true;
            n->sched_state = 0;
            continue;
        }

        if (n->model_id == 12) {
            /* Vampire Lord (Count Vaelor): walks to East Stairs at dawn/dusk! */
            float best_d2 = 99999.0f;
            for (int k = 0; k < g->nprops; k++) {
                if (g->props[k].kind == PROP_STAIRS) {
                    float dx = g->props[k].x - n->home_x, dz = g->props[k].z - n->home_z;
                    float d2 = dx * dx + dz * dz;
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        n->door_x = g->props[k].x;
                        n->door_z = g->props[k].z;
                        n->has_home_door = true;
                    }
                }
            }
            bool night = (hr >= 19.5f || hr < 6.0f);
            bool present_here = is_f2 ? !night : (is_f1 ? night : night);
            if (present_here) {
                n->sched_state = 0;
                n->x = n->home_x; n->z = n->home_z;
                n->sitting = true; n->sit_timer = 9999.0f;
            } else {
                n->sched_state = 2; /* On the other floor (Coffin upstairs by day, Throne downstairs by night!) */
                n->x = n->door_x; n->z = n->door_z;
            }
            continue;
        }

        /* Find nearest enterable building doorway within 38m! */
        float best_d2 = 38.0f * 38.0f;
        for (int k = 0; k < g->nprops; k++) {
            float dx_p = 0.0f, dz_p = 0.0f;
            if (!sp_world_building_door_pos(&g->props[k], &dx_p, &dz_p)) continue;
            float dx = dx_p - n->home_x, dz = dz_p - n->home_z;
            float d2 = dx * dx + dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                n->door_x = dx_p;
                n->door_z = dz_p;
                n->has_home_door = true;
            }
        }

        bool want_awake = n->is_nocturnal ? (hr >= 19.5f || hr < 6.0f) : (hr >= 6.0f && hr < 20.5f);
        if (want_awake) {
            n->sched_state = 0;
            n->x = n->home_x; n->z = n->home_z;
        } else if (n->has_home_door) {
            n->sched_state = 2; /* Sleeping indoors! */
            n->x = n->door_x; n->z = n->door_z;
        } else {
            n->sched_state = 3; /* Outdoor traveler: pitched Camp Tent for the night! */
            n->x = n->home_x; n->z = n->home_z;
        }
    }
}

bool sp_npc_provoke_at(sp_game_t *g, float hx, float hz, float max_r) {
    float r2 = max_r * max_r;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        if (n->sched_state == 2 || n->sched_state == 3 || n->sched_state == 5) continue;
        if (n->model_id != 12 && n->model_id != 13) continue; /* Only Vampire & Zombie NPCs turn hostile on attack! */
        float dx = n->x - hx, dz = n->z - hz;
        if (dx * dx + dz * dz <= r2) {
            n->sched_state = 5;
            sp_enemy_kind_t ek = (n->model_id == 12) ? EN_VAMPIRE : EN_ZOMBIE;
            sp_world_spawn_enemy(g, ek, n->x, n->z, n->model_id == 12, true, 0);
            sp_world_add_float(g, n->x, n->y + 2.3f, n->z, "PROVOKED!", sp_rgb565(255, 76, 76));
            char pm[88];
            snprintf(pm, sizeof(pm), "%s turns HOSTILE! %s", n->name,
                     n->model_id == 12 ? "The Vampire Lord bares his fangs!" : "'GRRR! You hit meee!!'");
            sp_world_toast(g, pm);
            return true;
        }
    }
    return false;
}

void sp_npcs_update(sp_game_t *g, float dt) {
    bool thin_client = (g->lan_role == LAN_CLIENT);
    float hr = g->time_of_day;
    bool is_f2 = (g->is_custom_map && str_icontains(g->custom_map_file, "castle_f2"));

    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i) || n->sched_state == 5) continue;

        if (n->balloon_timer > 0.0f) {
            n->balloon_timer -= dt;
            if (n->balloon_timer < 0.0f) n->balloon_timer = 0.0f;
        }

        /* ── Living Day/Night Walking Schedules (Everyone WALKS, NEVER teleports!) ── */
        if (g->zone == ZONE_ISLAND && !n->is_prisoner && !thin_client) {
            bool want_here;
            if (n->model_id == 12) {
                bool night = (hr >= 19.5f || hr < 6.0f);
                want_here = is_f2 ? !night : night;
            } else if (n->is_nocturnal) {
                want_here = (hr >= 19.5f || hr < 6.0f); /* Zombies come out at night, sleep by day! */
            } else {
                want_here = (hr >= 6.0f && hr < 20.5f); /* Villagers awake by day, sleep indoors/tent at night! */
            }

            if (!want_here && (n->sched_state == 0 || n->sched_state == 4)) {
                n->sitting = false;
                n->sched_state = 1; /* Start WALKING toward door / stairs / tent spot! */
                if (n->model_id == 12)
                    npc_say_balloon(n, is_f2 ? "Dusk falls... to my Throne!" : "Dawn approaches... to my Coffin!", 4.5f);
                else if (n->is_nocturnal)
                    npc_say_balloon(n, "Sun... ughh... time for beddd...", 4.5f);
                else if (n->has_home_door)
                    npc_say_balloon(n, "Getting late... heading inside to sleep!", 4.5f);
                else
                    npc_say_balloon(n, "Pitching my camp tent for the night!", 4.5f);
            } else if (want_here && (n->sched_state == 2 || n->sched_state == 3 || n->sched_state == 1)) {
                if (n->sched_state == 2) {
                    /* Step out from home door / stairs and WALK smoothly to station! */
                    n->x = n->door_x; n->z = n->door_z;
                }
                n->sched_state = 4; /* WALK_OUT */
                if (n->is_nocturnal && n->model_id == 13)
                    npc_say_balloon(n, "Mooooonrise... grrr... good eveninggg!", 4.5f);
                else if (!n->is_nocturnal)
                    npc_say_balloon(n, "Good morning! Fresh day!", 4.0f);
            }

            if (n->sched_state == 1 || n->sched_state == 4) {
                float gx = (n->sched_state == 1) ? (n->has_home_door ? n->door_x : n->home_x) : n->home_x;
                float gz = (n->sched_state == 1) ? (n->has_home_door ? n->door_z : n->home_z) : n->home_z;
                float mdx = gx - n->x, mdz = gz - n->z;
                float md = sqrtf(mdx * mdx + mdz * mdz);
                if (md < 1.25f) {
                    if (n->sched_state == 1) {
                        n->sched_state = n->has_home_door ? 2 : 3;
                    } else {
                        n->sched_state = 0;
                        if (n->model_id == 12) { n->sitting = true; n->sit_timer = 9999.0f; }
                    }
                } else {
                    float spd = (n->model_id == 13) ? 1.85f : 2.65f;
                    float step = spd * dt;
                    if (step > md) step = md;
                    float nx = n->x + (mdx / md) * step;
                    float nz = n->z + (mdz / md) * step;
                    /* Walk cleanly around minor obstacles without ever teleporting!
                     * Skip collision scans when player is >95m away so distant continent NPCs cost ~0 CPU! */
                    float pdx_s = g->px - n->x, pdz_s = g->pz - n->z;
                    if (pdx_s * pdx_s + pdz_s * pdz_s > 95.0f * 95.0f || sp_world_is_walkable(g, nx, nz, 0.35f) || md < 4.0f) {
                        n->x = nx; n->z = nz;
                    } else {
                        /* Gentle sidestep around obstacle */
                        float sx = n->x + (-mdz / md) * step;
                        float sz = n->z + ( mdx / md) * step;
                        if (sp_world_is_walkable(g, sx, sz, 0.35f)) { n->x = sx; n->z = sz; }
                        else { n->x = nx; n->z = nz; }
                    }
                    n->y = sp_world_height_at(g, n->x, n->z);
                    n->yaw = atan2f(mdz, mdx) * (180.0f / 3.1415926f);
                    n->walk_phase += step * 2.8f;
                }
                continue;
            }
            if (n->sched_state == 2 || n->sched_state == 3) {
                n->y = sp_world_height_at(g, n->x, n->z);
                continue; /* Asleep indoors or inside outdoor Camp Tent! */
            }
        }

        float dx = g->px - n->x, dz = g->pz - n->z;
        float d2 = dx * dx + dz * dz;
        if (d2 > 85.0f * 85.0f) continue; /* Freeze far-away continent NPCs (>85m) at zero CPU cost! */
        if (thin_client && d2 > 144.0f) continue;

        n->y = sp_world_height_at(g, n->x, n->z);
        if (n->sitting) {
            if (n->model_id != 12) {
                n->sit_timer -= dt;
                if (n->sit_timer <= 0.0f && g->ui_mode != UI_NPC_CHAT) n->sitting = false;
            }
        } else {
            if (!thin_client && !n->is_prisoner) {
                float ang = g->sim_time * 0.35f + (float)i * 1.4f;
                float tx = n->home_x + cosf(ang) * 1.1f;
                float tz = n->home_z + sinf(ang * 0.7f) * 1.1f;
                float nx = n->x + (tx - n->x) * dt * 1.2f;
                float nz = n->z + (tz - n->z) * dt * 1.2f;
                if (!sp_world_is_door_or_sign_poi(g, nx, nz, 2.7f) && sp_world_is_walkable(g, nx, nz, 0.50f)) {
                    n->x = nx;
                    n->z = nz;
                } else if (sp_world_is_door_or_sign_poi(g, n->x, n->z, 2.5f)) {
                    n->x += (n->home_x - n->x) * dt * 2.5f;
                    n->z += (n->home_z - n->z) * dt * 2.5f;
                }
            }
            if (d2 < 49.0f) {
                n->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
            }
        }

        n->chatter_cd -= dt;
        if (n->chatter_cd <= 0.0f && n->balloon_timer <= 0.0f) {
            n->chatter_cd = 16.0f + (float)((i * 7 + (int)g->sim_time) % 14);
            bool night = (g->time_of_day < 6.0f || g->time_of_day >= 19.0f);
            if (n->model_id == 13) {
                npc_say_balloon(n, night ? "Grrr... lovelyy moon... cofffeee?" : "Ugggh... bright suuun...", 4.8f);
            } else if (n->model_id == 12) {
                npc_say_balloon(n, is_f2 ? "Zzz... resting in my coffin..." : "Ah, a guest! Do mind the empty village!", 5.0f);
            } else if (n->is_prisoner) {
                npc_say_balloon(n, "Hey! I'm Food! Watch those wolves!", 5.0f);
            } else {
                switch (n->role_id % 6) {
                    case 0:
                        npc_say_balloon(n, night ? "Warm decaf for night owls!" :
                            (g->weather == WEATHER_DRIZZLE ? "Rainy day roast is fresh!" : "Fresh coffee ready!"), 5.0f);
                        break;
                    case 1: npc_say_balloon(n, "Buying wild & mission loot!", 4.5f); break;
                    case 2: npc_say_balloon(n, "Forest, Cave & Castle runs open!", 5.0f); break;
                    case 3: npc_say_balloon(n, "Four soft beds ready for your party!", 5.2f); break;
                    case 4: npc_say_balloon(n, g->weather == WEATHER_DRIZZLE ? "The crops love this drizzle!" : "Crops are thriving!", 4.8f); break;
                    default: npc_say_balloon(n, "Whack the dummies to warm up!", 4.5f); break;
                }
            }
        }
    }
}

int sp_npcs_find_nearest(const sp_game_t *g, float max_dist) {
    int best = -1;
    float best_d2 = max_dist * max_dist;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        const sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        if (n->sched_state == 2 || n->sched_state == 3 || n->sched_state == 5) continue;
        float dx = n->x - g->px, dz = n->z - g->pz;
        float d2 = dx * dx + dz * dz;
        if (d2 < best_d2) { best_d2 = d2; best = i; }
    }
    return best;
}

void sp_npcs_populate_guild_hall(sp_game_t *g) {
    /* Remove any stale ZONE_INN NPCs (keep all ZONE_ISLAND outdoor NPCs untouched!) */
    int out = 0;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        if (g->npcs[i].zone != ZONE_INN) {
            if (out != i) {
                g->npcs[out] = g->npcs[i];
                g->npcs[out].id = out;
                g->npcs[out].name = g->npcs[out].name_buf;
                g->npcs[out].role = g->npcs[out].role_buf;
            }
            out++;
        }
    }
    g->nnpcs = out;

    /* 4 Permanent Adventurers' Guild Hall NPCs (Usagi Bunny Girl + 3 Recruitable Guild Followers!): */
    static const struct {
        const char *name;
        const char *role;
        uint8_t     model_id;
        uint8_t     role_id;
        float       x, z, yaw;
        bool        sitting;
        const char *greeting;
    } gdefs[4] = {
        { "Usagi",   "Guild Desk Bunny",   25,            25, 20.2f,  4.8f,  90.0f, false, "Welcome to the Guild! Ring the bell or talk to me!" },
        { "Kira",    "Guild Archer",       CLASS_RANGER,   5, 13.4f, 15.2f, 270.0f, true,  "Need keen eyes & arrows? Recruit me at the desk!" },
        { "Garrick", "Guild Fighter",      CLASS_FIGHTER,  0, 17.8f, 19.3f, 270.0f, true,  "My blade is sharp—redeem a ticket and let's ride!" },
        { "Lyra",    "Guild Mage",         CLASS_ARCHMAGE, 1, 21.8f, 15.2f, 270.0f, true,  "Arcane fire at your service! Ask Usagi at the desk!" },
    };

    for (int i = 0; i < 4 && g->nnpcs < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[g->nnpcs];
        memset(n, 0, sizeof(*n));
        n->id = g->nnpcs;
        snprintf(n->name_buf, sizeof(n->name_buf), "%s", gdefs[i].name);
        snprintf(n->role_buf, sizeof(n->role_buf), "%s", gdefs[i].role);
        n->name = n->name_buf;
        n->role = n->role_buf;
        n->role_id = gdefs[i].role_id;
        n->model_id = gdefs[i].model_id;
        n->home_x = n->x = gdefs[i].x;
        n->home_z = n->z = gdefs[i].z;
        n->y = 0.0f;
        n->yaw = gdefs[i].yaw;
        n->zone = ZONE_INN;
        n->sitting = gdefs[i].sitting;
        n->sit_timer = gdefs[i].sitting ? 99999.0f : 0.0f;
        n->is_prisoner = true; /* Stays cleanly at Guild Desk / Guild Tables! */
        n->sched_state = 0;
        n->chatter_cd = 3.0f + (float)i * 4.0f;
        snprintf(n->balloon, sizeof(n->balloon), "%.71s", gdefs[i].greeting);
        n->balloon_timer = (i == 0) ? 7.0f : 4.5f;
        g->nnpcs++;
    }
}

void sp_npc_open_chat(sp_game_t *g, int npc_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
    if (n->model_id == 25) {
        /* Trope Anime Bunny Girl Receptionist opens the Adventurers' Guild Desk directly! */
        npc_say_balloon(n, "Welcome back, Adventurer-san! How can the Guild help?", 5.0f);
        g->active_npc = npc_idx;
        g->ui_mode = UI_GUILD_DESK;
        g->ui_cursor = 0;
        return;
    }
    if (n->zone == ZONE_INN && (n->model_id == CLASS_RANGER || n->model_id == CLASS_FIGHTER || n->model_id == CLASS_ARCHMAGE)) {
        /* Talking to Kira, Garrick, or Lyra in the Guild Hall opens the Guild Desk to recruit them! */
        npc_say_balloon(n, "Ready to travel anywhere! Sign my contract at Usagi's desk!", 5.0f);
        g->active_npc = npc_idx;
        g->ui_mode = UI_GUILD_DESK;
        g->ui_cursor = (n->model_id == CLASS_RANGER) ? 0 : ((n->model_id == CLASS_FIGHTER) ? 1 : 2);
        return;
    }
    g->active_npc = npc_idx;
    g->dlg_node = 0;
    g->ui_mode = UI_NPC_CHAT;
    g->ui_cursor = 0;

    if (n->has_custom_dlg && n->num_dlg_nodes > 0) {
        char tmp[76];
        snprintf(tmp, sizeof(tmp), "%.75s", n->dlg_nodes[0].npc_text);
        snprintf(g->npc_reply, sizeof(g->npc_reply), "%s: \"%s\"", n->name, tmp);
        npc_say_balloon(n, tmp, 4.5f);
    } else {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s, %s! I'm %s (%s). It's %s today. Grab a cup of coffee if you want to sit down and chat!",
            time_greeting(g->time_of_day), g->player_name, n->name, n->role, sp_weather_name(g->weather));
        npc_say_balloon(n, "Pull up a chair!", 4.0f);
    }
}

void sp_npc_offer_coffee(sp_game_t *g, int npc_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
    if (g->coffee <= 0) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "You're out of Hot Coffee! Visit a Coffee Shop or Merchant (15G) to grab a steaming mug.");
        return;
    }
    g->coffee--;
    n->coffee_given++;
    n->sitting = true;
    n->sit_timer = 20.0f;
    g->sit_timer = 15.0f;
    g->sit_npc_id = npc_idx;
    g->hp = g->max_hp;

    static const char *thanks[SP_NPC_COUNT] = {
        "laughs: 'My own dark roast! Let's sit at the patio table. Sailors from Threeshells brought wild tales today...'",
        "sips happily: 'Now THAT hits the spot! Sit down, friend—merchants whisper about Clockwork City.'",
        "clinks mugs with you: 'Best brew in the archipelago! Sit a spell—the outer Seafoa currents shifted this morning.'",
        "smiles warmly: 'Nothing beats hot coffee! Rest up—your whole party is always welcome here.'",
        "warms their hands on the cup: 'Thank you! Sit by the garden—spores drifted in from the Elf Tree canopy.'",
        "takes a gulp: 'Good fuel before sparring! Sit down—let me warn you about the Dread Lancer's joust charge!'",
    };
    if (n->model_id == 13) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s groans happily: 'Mmm... cofffeee... almost as goood as braaaains... err, roast beans! Siiit with meee! (HP Restored!)'", n->name);
        npc_say_balloon(n, "Mmm... cofffeee... grrr!", 5.5f);
    } else {
        snprintf(g->npc_reply, sizeof(g->npc_reply), "%s %s (HP Restored!)", n->name, thanks[n->role_id % 6]);
        npc_say_balloon(n, "Mmm, great coffee! Let's talk!", 6.0f);
    }
    snprintf(g->my_balloon, sizeof(g->my_balloon), "Shared coffee with %s!", n->name);
    g->my_balloon_t = 4.5f;
}

void sp_npc_reply_topic(sp_game_t *g, int npc_idx, int topic_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
    int hr = (int)g->time_of_day;
    bool night = (hr < 6 || hr >= 19);
    int r = n->role_id % 6;

    if (n->model_id == 13) {
        /* Polite Zombified Normal Village NPC Speech! */
        if (topic_idx == 0) {
            snprintf(g->npc_reply, sizeof(g->npc_reply),
                "%s groans: 'Ugggh... Day %d, %02d:00... %s skiiies... %s'",
                n->name, g->day_count, hr, sp_weather_name(g->weather),
                night ? "Moooonlight feels sooo nice on our bones... we sleeeep all day so folks think the village is emptyyy!'" :
                        "Sun's too briiight... grrr... gotta shuffle back inside for my nap soon!'");
            npc_say_balloon(n, "Ugggh... nice moooon...", 4.5f);
        } else if (topic_idx == 1) {
            snprintf(g->npc_reply, sizeof(g->npc_reply),
                "%s mutters: 'Grrr... Count Vaelor sits on his throoone at night and naps in his coffiiin upstairs by day... and poor Food is downstairs by the wolveees!'",
                n->name);
            npc_say_balloon(n, "Nooot an empty village...", 4.8f);
        } else {
            snprintf(g->npc_reply, sizeof(g->npc_reply),
                "%s shambles politely: 'We don't biiiite unless you swing fiiirst! Pitch a teeeent outside to get Well Resteeed... ughhh!'",
                n->name);
            npc_say_balloon(n, "Friendlyyy zombieee!", 4.5f);
        }
        return;
    }

    if (topic_idx == 0) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Day %d, %02d:00 and %s skies. %s'",
            n->name, g->day_count, hr, sp_weather_name(g->weather),
            night ? "I love when the village lanterns glow over the water—perfect time for coffee or resting at the Inn." :
            (g->weather == WEATHER_DRIZZLE ? "Light drizzle keeps the wild edge misty. Watch for blue slimes!" :
             g->weather == WEATHER_FOGGY   ? "Sea fog rolled in from the horizon. Stick to the cobble paths or bring friends!" :
             "Clear salt breeze across the island—great visibility for clearing a mission at the Kiosk!"));
        npc_say_balloon(n, sp_weather_name(g->weather), 4.0f);
    } else if (topic_idx == 1) {
        static const char *rumors[SP_NPC_COUNT] = {
            "'Captains from Port Threeshells say they trade sky-blue seashells and seafood—and swear a gadgeteer washed ashore there!'",
            "'Word is Clockwork City across the strait sealed its giant brass gate! Only old-world relics can crank it open again.'",
            "'Beyond our horizon lies the Seafoa lagoon and an ancient mountain cave whose portal hums whenever someone defeats its warden.'",
            "'Travelers on our LAN ferry say real-world kids and AI minds both visit custom islands to practice, swap coffee, and party up!'",
            "'Migrating birds drop glowing leaves from a colossal Elf Tree Village far inland, guarded by tangled Dark Forest trails.'",
            "'Scouts report a towering Northern Castle full of Dark Knights—crossbowmen on the walls and a Dread Lancer with a joust pike!'",
        };
        snprintf(g->npc_reply, sizeof(g->npc_reply), "%s: %s", n->name, rumors[r]);
        npc_say_balloon(n, "Heard a far-off rumor...", 4.5f);
    } else if (topic_idx == 2) {
        static const char *tips[SP_NPC_COUNT] = {
            "'Buy Hot Coffee (15G), then offer it to anyone on the island to sit down and restore full HP!'",
            "'Wild monsters drop loot you can sell for gold! For big drops, run Cave or Castle missions at the Kiosk or Guild Hall.'",
            "'At the Mission Kiosk or Guild Hall you can mix Forest, Cave, or Castle across Easy, Normal, and Hard with 4 LAN friends!'",
            "'All 4 beds inside Four Bunks Inn are free for your party. Rest & save anytime—you wake up right where you left off!'",
            "'Try building your own linked multi-region world in the PC World Builder and load it from MENU -> Custom Maps!'",
            "'Practice on dummies! When a Hard Boss drops its pike level, sidestep fast—it crashes and staggers!'",
        };
        snprintf(g->npc_reply, sizeof(g->npc_reply), "%s: %s", n->name, tips[r]);
        npc_say_balloon(n, "Island tip shared!", 4.0f);
    }
}

void sp_npc_reply_text(sp_game_t *g, int npc_idx, const char *user_msg) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
    if (!user_msg || !user_msg[0]) return;

    if (n->model_id == 13) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s groans thoughtfully at \"%s\": 'Ugggh... grrr... yes, we're polite nocturnal folk! The village only LOOKS empty in daylight while we sleeeep...'",
            n->name, user_msg);
        npc_say_balloon(n, "Grrr... uhhh... yes!", 4.5f);
        return;
    }

    if (str_icontains(user_msg, "weather") || str_icontains(user_msg, "rain") || str_icontains(user_msg, "night") || str_icontains(user_msg, "time")) {
        sp_npc_reply_topic(g, npc_idx, 0);
    } else if (str_icontains(user_msg, "rumor") || str_icontains(user_msg, "far") || str_icontains(user_msg, "shell") ||
               str_icontains(user_msg, "clock") || str_icontains(user_msg, "seafoa") || str_icontains(user_msg, "elf")) {
        sp_npc_reply_topic(g, npc_idx, 1);
    } else if (str_icontains(user_msg, "coffee") || str_icontains(user_msg, "drink") || str_icontains(user_msg, "roast")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Always time for coffee! Sprawl Roast brews all day and night—bring a cup and let's sit together.'", n->name);
        npc_say_balloon(n, "Coffee sounds great!", 4.5f);
    } else if (str_icontains(user_msg, "castle") || str_icontains(user_msg, "knight") || str_icontains(user_msg, "boss") || str_icontains(user_msg, "lancer")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'The Castle mash-up has Crossbow Knights, Mimics, and the Dread Lancer on Hard! Upgrade your blade at Bram's Shop first.'", n->name);
        npc_say_balloon(n, "Watch out for that pike!", 4.5f);
    } else if (str_icontains(user_msg, "cave") || str_icontains(user_msg, "forest") || str_icontains(user_msg, "mission")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Head east to Rowan's Mission Kiosk! Forest, Cave, and Castle each have Easy, Normal, and Hard tiers with rich loot.'", n->name);
        npc_say_balloon(n, "Try the Mission Kiosk!", 4.5f);
    } else if (str_icontains(user_msg, "holiday") || str_icontains(user_msg, "christmas") || str_icontains(user_msg, "gift") || str_icontains(user_msg, "merry")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Happy Holidays to you, Gil, and the whole P4 Launcher crew! Pull up a chair—coffee and beds are ready for the whole party!'", n->name);
        npc_say_balloon(n, "Happy Holidays!!", 5.5f);
    } else if (str_icontains(user_msg, "ai") || str_icontains(user_msg, "bot") || str_icontains(user_msg, "sprawl")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Sprawl Isle is our peaceful little home on the sea—built so humans and island AIs can explore, train, and swap stories together.'", n->name);
        npc_say_balloon(n, "Welcome to Sprawl Isle!", 4.5f);
    } else if (str_icontains(user_msg, "hello") || str_icontains(user_msg, "hi") || str_icontains(user_msg, "hey")) {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s: 'Hey %s! Great seeing you around the square. Ask me about the weather, far-off rumors, or missions anytime!'", n->name, g->player_name);
        npc_say_balloon(n, "Hey there, friend!", 4.0f);
    } else {
        snprintf(g->npc_reply, sizeof(g->npc_reply),
            "%s ponders \"%s\": 'Interesting thought! Out here on Sprawl Isle during %s skies, we mostly talk weather, coffee, and rumors beyond the sea.'",
            n->name, user_msg, sp_weather_name(g->weather));
        npc_say_balloon(n, "Hmm, good question!", 4.0f);
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 * AI PARTY FOLLOWERS (Up to 3 Companions — Solo OR Mixed with LAN Co-op!)
 * ══════════════════════════════════════════════════════════════════════════ */
static float fdist2d(float ax, float az, float bx, float bz) {
    float dx = ax - bx, dz = az - bz;
    return sqrtf(dx * dx + dz * dz);
}

static void follower_say(sp_follower_t *f, const char *txt, float secs) {
    if (!f || !txt) return;
    snprintf(f->balloon, sizeof(f->balloon), "%.63s", txt);
    f->balloon_timer = secs;
}

static sp_class_t npc_default_class(int role_id) {
    switch (role_id % 6) {
        case 0: return CLASS_PRIEST;   /* Mina -> Priestess Healer! */
        case 1: return CLASS_PALADIN;  /* Bram -> Shield Paladin! */
        case 2: return CLASS_RANGER;   /* Rowan -> Bow Ranger! */
        case 3: return CLASS_FIGHTER;  /* Gideon -> Swordsman! */
        case 4: return CLASS_ARCHMAGE; /* Tessa -> Archmage! */
        default: return CLASS_BOXER;   /* Kael -> Rapid Boxer! */
    }
}

static const char *summon_class_name(sp_class_t cls) {
    static const char *names[CLASS_COUNT] = {
        "Alden", "Lyra", "Sera", "Garrick", "Pip", "Sylvi", "Rocco", "Morgana"
    };
    return ((int)cls >= 0 && (int)cls < CLASS_COUNT) ? names[cls] : "Ally";
}

int sp_followers_count(const sp_game_t *g) {
    int c = 0;
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (g->followers[i].active) c++;
    }
    return c;
}

bool sp_followers_is_npc_recruited(const sp_game_t *g, int npc_idx) {
    if (npc_idx < 0) return false;
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (g->followers[i].active && g->followers[i].npc_id == npc_idx) return true;
    }
    return false;
}

static void init_follower_slot(sp_game_t *g, int slot, const char *name, sp_class_t cls, int npc_id, float sx, float sz) {
    sp_follower_t *f = &g->followers[slot];
    memset(f, 0, sizeof(*f));
    f->active = true;
    snprintf(f->name, sizeof(f->name), "%.15s", name && name[0] ? name : "Ally");
    f->hero_class = cls;
    f->npc_id = npc_id;
    f->x = sx; f->z = sz;
    f->y = sp_world_height_at(g, sx, sz);
    f->yaw = g->pyaw;
    f->max_hp = (cls == CLASS_PALADIN || cls == CLASS_FIGHTER) ? 130 : (cls == CLASS_BOXER ? 115 : 100);
    f->hp = f->max_hp;
    f->atk_cd = 0.4f;
    f->heal_cd = 2.0f;
}

bool sp_followers_toggle_npc(sp_game_t *g, int npc_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return false;
    /* Already recruited -> dismiss back to town! */
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (g->followers[i].active && g->followers[i].npc_id == npc_idx) {
            g->followers[i].active = false;
            g->npcs[npc_idx].x = g->npcs[npc_idx].home_x;
            g->npcs[npc_idx].z = g->npcs[npc_idx].home_z;
            char msg[80];
            snprintf(msg, sizeof(msg), "%s returned to town. See you around!", g->npcs[npc_idx].name);
            sp_world_toast(g, msg);
            return false;
        }
    }
    int open = -1;
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (!g->followers[i].active) { open = i; break; }
    }
    if (open < 0) {
        sp_world_toast(g, "Party is full (8/8)! Dismiss a follower in Party menu first.");
        return false;
    }
    sp_npc_t *n = &g->npcs[npc_idx];
    sp_class_t cls = npc_default_class(n->role_id);
    init_follower_slot(g, open, n->name, cls, npc_idx, n->x, n->z);
    follower_say(&g->followers[open], "Count me in! Let's go!", 5.0f);
    char msg[84];
    snprintf(msg, sizeof(msg), "%s joined your party! (%d/%d)", n->name, sp_net_party_count(g), SP_MAX_PARTY);
    sp_world_toast(g, msg);
    return true;
}

bool sp_followers_recruit_guild(sp_game_t *g, int guild_choice, bool use_ticket) {
    static const char *g_names[3] = { "Kira", "Garrick", "Lyra" };
    static const sp_class_t g_cls[3] = { CLASS_RANGER, CLASS_FIGHTER, CLASS_ARCHMAGE };
    static const char *g_lines[3] = {
        "My bow is yours! Let's hunt secrets across the world!",
        "Shield up! I'll guard you wherever you go!",
        "Arcane spells primed! Lead the way, explorer!"
    };
    int gc = (guild_choice >= 0 && guild_choice < 3) ? guild_choice : 0;

    /* Check if this Guild Follower is already in the party -> dismiss */
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (g->followers[i].active && strcmp(g->followers[i].name, g_names[gc]) == 0) {
            g->followers[i].active = false;
            char msg[88];
            snprintf(msg, sizeof(msg), "%s returned to the Adventurers' Guild Hall.", g_names[gc]);
            sp_world_toast(g, msg);
            return false;
        }
    }

    int open = -1;
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (!g->followers[i].active) { open = i; break; }
    }
    if (open < 0) {
        sp_world_toast(g, "Follower slots full (3/3)! Dismiss a follower first.");
        return false;
    }

    if (use_ticket && g->follower_tickets > 0) {
        g->follower_tickets--;
    } else if (g->gold >= 50) {
        g->gold -= 50;
    } else {
        sp_world_toast(g, "Need 1 Follower Ticket (find Secret/10 Plaques!) or 50G guild fee!");
        return false;
    }

    float ang = (g->pyaw + (open == 0 ? -135.0f : (open == 1 ? 135.0f : 180.0f))) * (3.1415926f / 180.0f);
    float sx = g->px + cosf(ang) * 2.2f, sz = g->pz + sinf(ang) * 2.2f;
    if (!sp_world_is_walkable(g, sx, sz, 0.45f)) { sx = g->px; sz = g->pz; }
    init_follower_slot(g, open, g_names[gc], g_cls[gc], -1, sx, sz);
    follower_say(&g->followers[open], g_lines[gc], 6.0f);
    sp_world_save_game(g);
    char msg[96];
    snprintf(msg, sizeof(msg), "Recruited %s (%s)! Follows you anywhere! (Tickets left: %d)",
             g_names[gc], gc == 0 ? "Archer" : (gc == 1 ? "Fighter" : "Mage"), (int)g->follower_tickets);
    sp_world_toast(g, msg);
    return true;
}

void sp_followers_cycle_slot(sp_game_t *g, int slot) {
    if (slot < 0 || slot >= SP_MAX_FOLLOWERS) return;
    sp_follower_t *f = &g->followers[slot];
    if (!f->active) {
        static const sp_class_t defaults[3] = { CLASS_PRIEST, CLASS_BOXER, CLASS_RANGER };
        sp_class_t cls = defaults[slot % 3];
        float ang = (g->pyaw + (slot == 0 ? -135.0f : (slot == 1 ? 135.0f : 180.0f))) * (3.1415926f / 180.0f);
        float sx = g->px + cosf(ang) * 2.8f, sz = g->pz + sinf(ang) * 2.8f;
        if (!sp_world_is_walkable(g, sx, sz, 0.45f)) { sx = g->px; sz = g->pz; }
        init_follower_slot(g, slot, summon_class_name(cls), cls, -1, sx, sz);
        follower_say(f, "Ready for adventure!", 4.0f);
    } else if ((int)f->hero_class + 1 < CLASS_COUNT) {
        sp_class_t nxt = (sp_class_t)((int)f->hero_class + 1);
        f->hero_class = nxt;
        if (f->npc_id < 0) snprintf(f->name, sizeof(f->name), "%.15s", summon_class_name(nxt));
        f->max_hp = (nxt == CLASS_PALADIN || nxt == CLASS_FIGHTER) ? 130 : (nxt == CLASS_BOXER ? 115 : 100);
        f->hp = f->max_hp;
        follower_say(f, "Switched gear!", 3.0f);
    } else {
        if (f->npc_id >= 0 && f->npc_id < g->nnpcs) {
            g->npcs[f->npc_id].x = g->npcs[f->npc_id].home_x;
            g->npcs[f->npc_id].z = g->npcs[f->npc_id].home_z;
        }
        f->active = false;
    }
}

void sp_followers_fill_party(sp_game_t *g) {
    static const int dream_npcs[3] = { 0, 5, 2 };
    static const sp_class_t dream_cls[3] = { CLASS_PRIEST, CLASS_BOXER, CLASS_RANGER };
    int added = 0;
    for (int slot = 0; slot < SP_MAX_FOLLOWERS; slot++) {
        if (g->followers[slot].active) continue;
        float ang = (g->pyaw + (slot == 0 ? -135.0f : (slot == 1 ? 135.0f : 180.0f))) * (3.1415926f / 180.0f);
        float sx = g->px + cosf(ang) * 2.8f, sz = g->pz + sinf(ang) * 2.8f;
        if (!sp_world_is_walkable(g, sx, sz, 0.45f)) { sx = g->px; sz = g->pz; }
        int nid = dream_npcs[slot];
        if (!g->is_custom_map && nid < g->nnpcs && !sp_followers_is_npc_recruited(g, nid)) {
            init_follower_slot(g, slot, g->npcs[nid].name, dream_cls[slot], nid, sx, sz);
        } else {
            init_follower_slot(g, slot, summon_class_name(dream_cls[slot]), dream_cls[slot], -1, sx, sz);
        }
        follower_say(&g->followers[slot], slot == 0 ? "I'll keep us healed!" : (slot == 1 ? "Gloves up! Let's roll!" : "Arrows ready!"), 4.5f);
        added++;
    }
    sp_world_toast(g, added > 0 ? "AI Party assembled! Use EMOTE [E] to issue orders!" : "Party is already full!");
}

void sp_followers_dismiss_all(sp_game_t *g) {
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        if (g->followers[i].active && g->followers[i].npc_id >= 0 && g->followers[i].npc_id < g->nnpcs) {
            g->npcs[g->followers[i].npc_id].x = g->npcs[g->followers[i].npc_id].home_x;
            g->npcs[g->followers[i].npc_id].z = g->npcs[g->followers[i].npc_id].home_z;
        }
        g->followers[i].active = false;
    }
    sp_world_toast(g, "All AI followers dismissed.");
}

void sp_followers_order(sp_game_t *g, uint8_t emote_id) {
    if (sp_followers_count(g) == 0) return;
    if (emote_id == 0 || emote_id == 4) {
        g->follower_stance = F_STANCE_FOLLOW;
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++)
            if (g->followers[i].active) follower_say(&g->followers[i], "Right behind you!", 3.5f);
    } else if (emote_id == 1 || emote_id == 5) {
        g->follower_stance = F_STANCE_HOLD;
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++)
            if (g->followers[i].active) follower_say(&g->followers[i], "Holding position!", 3.5f);
    } else if (emote_id == 2) {
        g->follower_stance = F_STANCE_ATTACK;
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++)
            if (g->followers[i].active) follower_say(&g->followers[i], "Charging in!!", 3.5f);
    } else if (emote_id == 3) {
        bool healed = false;
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
            sp_follower_t *f = &g->followers[i];
            if (!f->active || f->ko_timer > 0.0f) continue;
            if (f->hero_class == CLASS_PRIEST && f->heal_cd <= 1.5f) {
                f->heal_cd = 6.0f;
                f->atk_anim = 0.28f;
                g->hp += 25;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_world_add_float(g, g->px, g->py + 2.3f, g->pz, "+25 HP!", sp_rgb565(120, 255, 168));
                follower_say(f, "Healing Light! Stay strong!", 4.0f);
                healed = true;
            }
        }
        if (!healed) {
            for (int i = 0; i < SP_MAX_FOLLOWERS; i++)
                if (g->followers[i].active) { follower_say(&g->followers[i], "Hang in there!", 3.0f); break; }
        }
    }
}

void sp_followers_warp_to_player(sp_game_t *g) {
    static const float angs[3] = { -135.0f, 135.0f, 180.0f };
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        sp_follower_t *f = &g->followers[i];
        if (!f->active) continue;
        float rad = (g->pyaw + angs[i]) * (3.1415926f / 180.0f);
        float tx = g->px + cosf(rad) * 2.6f;
        float tz = g->pz + sinf(rad) * 2.6f;
        if (!sp_world_is_walkable(g, tx, tz, 0.45f)) { tx = g->px; tz = g->pz; }
        f->x = tx; f->z = tz;
        f->y = sp_world_height_at(g, tx, tz);
        f->yaw = g->pyaw;
        f->hp = f->max_hp;
        f->ko_timer = 0.0f;
    }
}

void sp_followers_update(sp_game_t *g, float dt) {
    static const float form_ang[3]  = { -135.0f, 135.0f, 180.0f };
    static const float form_dist[3] = { 2.7f, 2.7f, 3.6f };
    bool can_fight = (g->zone != ZONE_INN);
    float aggro_r = (g->follower_stance == F_STANCE_ATTACK) ? 16.0f :
                    (g->follower_stance == F_STANCE_HOLD ? 4.8f : 11.5f);

    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        sp_follower_t *f = &g->followers[i];
        if (!f->active) continue;

        if (f->atk_cd > 0.0f) f->atk_cd -= dt;
        if (f->atk_anim > 0.0f) f->atk_anim -= dt;
        if (f->heal_cd > 0.0f) f->heal_cd -= dt;
        if (f->hit_flash > 0.0f) f->hit_flash -= dt;
        if (f->balloon_timer > 0.0f) {
            f->balloon_timer -= dt;
            if (f->balloon_timer < 0.0f) f->balloon_timer = 0.0f;
        }
        if (f->ko_timer > 0.0f) {
            f->ko_timer -= dt;
            if (f->ko_timer <= 0.0f) {
                f->hp = f->max_hp / 2;
                follower_say(f, "Back in the fight!", 3.5f);
            }
            continue;
        }

        float dp = fdist2d(f->x, f->z, g->px, g->pz);
        if (dp > 22.0f && g->follower_stance != F_STANCE_HOLD) {
            float rad = (g->pyaw + form_ang[i]) * (3.1415926f / 180.0f);
            float tx = g->px + cosf(rad) * form_dist[i];
            float tz = g->pz + sinf(rad) * form_dist[i];
            if (!sp_world_is_walkable(g, tx, tz, 0.45f)) { tx = g->px; tz = g->pz; }
            f->x = tx; f->z = tz;
            f->y = sp_world_height_at(g, tx, tz);
            continue;
        }

        if (f->hero_class == CLASS_PRIEST && f->heal_cd <= 0.0f) {
            if (g->hp < (g->max_hp * 3) / 4) {
                f->heal_cd = 5.5f;
                f->atk_anim = 0.28f;
                g->hp += 20;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_world_add_float(g, g->px, g->py + 2.3f, g->pz, "+20 HP!", sp_rgb565(120, 255, 168));
                follower_say(f, "Healing Light!", 3.2f);
            } else {
                for (int k = 0; k < SP_MAX_FOLLOWERS; k++) {
                    if (g->followers[k].active && g->followers[k].ko_timer <= 0.0f &&
                        g->followers[k].hp < (g->followers[k].max_hp * 3) / 4) {
                        f->heal_cd = 5.5f;
                        f->atk_anim = 0.28f;
                        g->followers[k].hp += 24;
                        if (g->followers[k].hp > g->followers[k].max_hp) g->followers[k].hp = g->followers[k].max_hp;
                        sp_world_add_float(g, g->followers[k].x, g->followers[k].y + 2.1f, g->followers[k].z, "+24 HP!", sp_rgb565(120, 255, 168));
                        follower_say(f, "Got you patched up!", 3.0f);
                        break;
                    }
                }
            }
        }

        int tgt_en = -1;
        float best_d = aggro_r;
        if (can_fight) {
            for (int e = 0; e < SP_MAX_ENEMIES; e++) {
                sp_enemy_t *en = &g->enemies[e];
                if (!en->active || en->state == 4) continue;
                float de = fdist2d(f->x, f->z, en->x, en->z);
                float dpe = fdist2d(g->px, g->pz, en->x, en->z);
                if (de < best_d && dpe < aggro_r + 6.0f) { best_d = de; tgt_en = e; }
            }
        }

        bool is_ranged = (f->hero_class == CLASS_ARCHMAGE || f->hero_class == CLASS_PRIEST ||
                          f->hero_class == CLASS_GADGETEER || f->hero_class == CLASS_RANGER ||
                          f->hero_class == CLASS_WITCH);
        float mx = 0.0f, mz = 0.0f;
        float spd = (f->hero_class == CLASS_BOXER || f->hero_class == CLASS_RANGER) ? 7.6f : 6.9f;

        if (tgt_en >= 0) {
            sp_enemy_t *en = &g->enemies[tgt_en];
            float dx = en->x - f->x, dz = en->z - f->z;
            float d = sqrtf(dx * dx + dz * dz);
            if (d > 0.01f) f->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);

            if (is_ranged) {
                if (d > 9.5f && g->follower_stance != F_STANCE_HOLD) {
                    mx = (dx / d) * spd; mz = (dz / d) * spd;
                } else if (d < 3.6f && g->follower_stance != F_STANCE_HOLD) {
                    mx = -(dx / d) * (spd * 0.65f); mz = -(dz / d) * (spd * 0.65f);
                }
                if (d <= 12.0f && f->atk_cd <= 0.0f) {
                    f->atk_cd = (f->hero_class == CLASS_RANGER) ? 0.95f : 1.15f;
                    f->atk_anim = 0.24f;
                    uint8_t pk = (f->hero_class == CLASS_RANGER) ? 0 : 2;
                    float pspd = (f->hero_class == CLASS_RANGER) ? 16.0f : 13.5f;
                    int dmg = 11 + g->weapon_tier * 4;
                    if (d > 0.01f) {
                        sp_spawn_ally_proj(g, pk, f->x + (dx / d) * 0.8f, f->y + 1.2f, f->z + (dz / d) * 0.8f,
                                           (dx / d) * pspd, (dz / d) * pspd, dmg);
                    }
                }
            } else {
                float reach = en->is_boss ? 2.8f : 2.1f;
                if (d > reach && g->follower_stance != F_STANCE_HOLD) {
                    mx = (dx / d) * spd; mz = (dz / d) * spd;
                } else if (d <= reach + 0.5f && f->atk_cd <= 0.0f) {
                    bool is_box = (f->hero_class == CLASS_BOXER);
                    f->atk_cd = is_box ? 0.45f : 0.78f;
                    f->atk_anim = is_box ? 0.18f : 0.26f;
                    int dmg = (is_box ? 11 : 14) + g->weapon_tier * 5;
                    sp_apply_enemy_hit(g, tgt_en, dmg, false);
                }
            }
        } else {
            if (f->hp < f->max_hp && (int)(g->sim_time * 2.0f) != (int)((g->sim_time - dt) * 2.0f)) {
                f->hp++;
            }
            if (g->follower_stance != F_STANCE_HOLD) {
                float rad = (g->pyaw + form_ang[i]) * (3.1415926f / 180.0f);
                float gx = g->px + cosf(rad) * form_dist[i];
                float gz = g->pz + sinf(rad) * form_dist[i];
                float dx = gx - f->x, dz = gz - f->z;
                float d = sqrtf(dx * dx + dz * dz);
                if (d > 0.65f) {
                    float fspd = (d > 5.0f) ? 8.4f : (d > 2.0f ? 6.6f : 3.6f);
                    mx = (dx / d) * fspd;
                    mz = (dz / d) * fspd;
                    f->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
                }
            }
        }

        for (int k = 0; k < SP_MAX_FOLLOWERS; k++) {
            if (k == i || !g->followers[k].active) continue;
            float sx = f->x - g->followers[k].x, sz = f->z - g->followers[k].z;
            float sd = sqrtf(sx * sx + sz * sz);
            if (sd > 0.01f && sd < 1.35f) {
                mx += (sx / sd) * 2.4f;
                mz += (sz / sd) * 2.4f;
            }
        }

        if (mx != 0.0f || mz != 0.0f) {
            float nx = f->x + mx * dt;
            float nz = f->z + mz * dt;
            if (sp_world_is_walkable(g, nx, f->z, 0.45f)) f->x = nx;
            if (sp_world_is_walkable(g, f->x, nz, 0.45f)) f->z = nz;
            f->y = sp_world_height_at(g, f->x, f->z);
        }
    }
}
