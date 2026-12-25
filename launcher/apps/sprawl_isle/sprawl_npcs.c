/*
 * sprawl_npcs.c — Named Island Community Chatbots ("live on the island")
 * Context-aware dialogue: live Weather, Time of Day, Far-Off Rumors,
 * Offer Coffee & Sit Down, and keyword-aware free-text replies!
 */
#include "sprawl_npcs.h"
#include "sprawl_world.h"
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

void sp_npcs_update(sp_game_t *g, float dt) {
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone) continue;

        n->y = sp_world_height_at(g, n->x, n->z);
        if (n->balloon_timer > 0.0f) {
            n->balloon_timer -= dt;
            if (n->balloon_timer < 0.0f) n->balloon_timer = 0.0f;
        }
        if (n->sitting) {
            n->sit_timer -= dt;
            if (n->sit_timer <= 0.0f && g->ui_mode != UI_NPC_CHAT) n->sitting = false;
        } else {
            float ang = g->sim_time * 0.35f + (float)i * 1.4f;
            float tx = n->home_x + cosf(ang) * 1.1f;
            float tz = n->home_z + sinf(ang * 0.7f) * 1.1f;
            n->x += (tx - n->x) * dt * 1.2f;
            n->z += (tz - n->z) * dt * 1.2f;
            float dx = g->px - n->x, dz = g->pz - n->z;
            if (dx * dx + dz * dz < 49.0f) {
                n->yaw = atan2f(dz, dx) * (180.0f / 3.1415926f);
            }
        }

        n->chatter_cd -= dt;
        if (n->chatter_cd <= 0.0f && n->balloon_timer <= 0.0f) {
            n->chatter_cd = 16.0f + (float)((i * 7 + (int)g->sim_time) % 14);
            bool night = (g->time_of_day < 6.0f || g->time_of_day >= 19.0f);
            switch (n->role_id % 6) {
                case 0:
                    npc_say_balloon(n, night ? "Warm decaf for night owls!" :
                        (g->weather == WEATHER_DRIZZLE ? "Rainy day roast is fresh!" : "Fresh coffee ready!"), 5.0f);
                    break;
                case 1:
                    npc_say_balloon(n, "Buying wild & mission loot!", 4.5f);
                    break;
                case 2:
                    npc_say_balloon(n, "Forest, Cave & Castle runs open!", 5.0f);
                    break;
                case 3:
                    npc_say_balloon(n, "Four soft beds ready for your party!", 5.2f);
                    break;
                case 4:
                    npc_say_balloon(n, g->weather == WEATHER_DRIZZLE ? "The crops love this drizzle!" : "Crops are thriving!", 4.8f);
                    break;
                default:
                    npc_say_balloon(n, "Whack the dummies to warm up!", 4.5f);
                    break;
            }
        }
    }
}

int sp_npcs_find_nearest(const sp_game_t *g, float max_dist) {
    int best = -1;
    float best_d2 = max_dist * max_dist;
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        const sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone) continue;
        float dx = n->x - g->px, dz = n->z - g->pz;
        float d2 = dx * dx + dz * dz;
        if (d2 < best_d2) { best_d2 = d2; best = i; }
    }
    return best;
}

void sp_npc_open_chat(sp_game_t *g, int npc_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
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
    snprintf(g->npc_reply, sizeof(g->npc_reply), "%s %s (HP Restored!)", n->name, thanks[n->role_id % 6]);
    npc_say_balloon(n, "Mmm, great coffee! Let's talk!", 6.0f);
    snprintf(g->my_balloon, sizeof(g->my_balloon), "Shared coffee with %s!", n->name);
    g->my_balloon_t = 4.5f;
}

void sp_npc_reply_topic(sp_game_t *g, int npc_idx, int topic_idx) {
    if (npc_idx < 0 || npc_idx >= g->nnpcs) return;
    sp_npc_t *n = &g->npcs[npc_idx];
    int hr = (int)g->time_of_day;
    bool night = (hr < 6 || hr >= 19);
    int r = n->role_id % 6;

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
