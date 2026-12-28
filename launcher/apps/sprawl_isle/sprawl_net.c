/*
 * sprawl_net.c — 4-Player Local LAN Cross-Play over papp_net() UDP (Port 41942)
 * Host on PC Launcher OR ESP32-P4; subnet-directed + global LAN discovery,
 * smooth peer interpolation, co-op combat hit sync, world/theme sync,
 * and Host AI Follower slot broadcasting!
 */
#include "sprawl_net.h"
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "sprawl_custom_map.h"
#include "papp/papp.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define SP_PKT_MAGIC     0x5350574Cu /* "SPWL" */
#define SP_PKT_DISCOVER  1
#define SP_PKT_BEACON    2
#define SP_PKT_JOIN      3
#define SP_PKT_WELCOME   4
#define SP_PKT_STATE     5
#define SP_PKT_CHAT      6
#define SP_PKT_MISSION   7
#define SP_PKT_LEAVE     8
#define SP_PKT_HIT       9   /* Co-op enemy damage sync (flags = enemy_idx, hp = dmg) */
#define SP_PKT_WORLD     10  /* Host time/weather/theme/zone sync */
#define SP_PKT_SENSE     11  /* Host dynamic world perception & authoritative monster sync (hp=0 -> destroyed!) */
#define SP_PKT_XP        12  /* Shared Party XP & Gold Pool broadcast (hp = xp_gain, max_hp = gold_share) */
#define SP_PKT_READ      13  /* AI/Client plaque & daily message post inspection request/reply */

#define SP_PFLAG_BOT     0x01u

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  type;
    uint8_t  slot;
    uint8_t  zone;
    uint8_t  flags;
    uint16_t hp;
    uint16_t max_hp;
    float    x, y, z, yaw;
    uint8_t  weapon_tier;
    uint8_t  atk_anim;
    uint8_t  mstyle;
    uint8_t  mdiff;
    uint32_t seed;
    char     name[16];
    char     text[64];
} sp_pkt_t;

static papp_sock_t *s_sock = NULL;
static papp_addr_t  s_host_addr;
static float        s_send_accum = 0.0f;
static float        s_beacon_accum = 0.0f;
static float        s_sense_accum = 0.0f;
static int          s_sense_cursor = 0;
static bool         s_net_up = false;

static float lerp_angle_deg(float cur, float tgt, float t) {
    float diff = tgt - cur;
    while (diff >  180.0f) diff -= 360.0f;
    while (diff < -180.0f) diff += 360.0f;
    float res = cur + diff * t;
    while (res <   0.0f) res += 360.0f;
    while (res >= 360.0f) res -= 360.0f;
    return res;
}

static void refresh_local_ip(sp_game_t *g) {
    const papp_if_net_t *net = papp_net();
    if (!net) {
        memset(g->local_ip_bytes, 0, 4);
        snprintf(g->local_ip_str, sizeof(g->local_ip_str), "No NET");
        return;
    }
    papp_net_info_t info;
    memset(&info, 0, sizeof(info));
    net->info(&info);
    if (info.ip[0] != 0 || info.ip[1] != 0) {
        memcpy(g->local_ip_bytes, info.ip, 4);
        snprintf(g->local_ip_str, sizeof(g->local_ip_str), "%u.%u.%u.%u",
                 info.ip[0], info.ip[1], info.ip[2], info.ip[3]);
        /* Auto-update default Join IP prefix to match real Wi-Fi subnet (e.g. 192.168.0.x)! */
        if (strcmp(g->join_ip_str, "192.168.1.100") == 0) {
            snprintf(g->join_ip_str, sizeof(g->join_ip_str), "%u.%u.%u.170",
                     info.ip[0], info.ip[1], info.ip[2]);
        }
    } else {
        g->local_ip_bytes[0] = 127; g->local_ip_bytes[1] = 0;
        g->local_ip_bytes[2] = 0;   g->local_ip_bytes[3] = 1;
        snprintf(g->local_ip_str, sizeof(g->local_ip_str), "No Wi-Fi");
    }
}

static bool ensure_net_up(sp_game_t *g) {
    const papp_if_net_t *net = papp_net();
    if (!net || !net->socket) {
        snprintf(g->lan_status, sizeof(g->lan_status), "NET interface unavailable");
        return false;
    }
    if (!s_net_up) {
        int r = net->up(3000);
        if (r == PAPP_E_OK) s_net_up = true;
    }
    refresh_local_ip(g);
    return true;
}

static void close_sock(void) {
    const papp_if_net_t *net = papp_net();
    if (s_sock && net && net->close) {
        net->close(s_sock);
    }
    s_sock = NULL;
}

static void send_pkt(const sp_pkt_t *p, const papp_addr_t *to) {
    const papp_if_net_t *net = papp_net();
    if (!s_sock || !net || !net->sendto) return;
    net->sendto(s_sock, p, sizeof(*p), to);
}

/* Broadcast to BOTH 255.255.255.255 and directed LAN subnet (fixes multi-NIC Windows PC <-> ESP32-P4!) */
static void send_lan_broadcast(const sp_game_t *g, const sp_pkt_t *p, bool include_localhost) {
    papp_addr_t bcast = { .family = PAPP_AF_INET, .port = SP_LAN_PORT, .ip = { 255, 255, 255, 255 } };
    send_pkt(p, &bcast);
    if (g->local_ip_bytes[0] != 0 && g->local_ip_bytes[0] != 127) {
        papp_addr_t sub = { .family = PAPP_AF_INET, .port = SP_LAN_PORT,
                            .ip = { g->local_ip_bytes[0], g->local_ip_bytes[1], g->local_ip_bytes[2], 255 } };
        send_pkt(p, &sub);
    }
    if (include_localhost) {
        papp_addr_t lo = { .family = PAPP_AF_INET, .port = SP_LAN_PORT, .ip = { 127, 0, 0, 1 } };
        send_pkt(p, &lo);
    }
}

static void fill_base_pkt(const sp_game_t *g, sp_pkt_t *p, uint8_t type) {
    memset(p, 0, sizeof(*p));
    p->magic = SP_PKT_MAGIC;
    p->type  = type;
    p->slot  = g->my_slot;
    p->zone  = (uint8_t)g->zone;
    p->hp    = (uint16_t)g->hp;
    p->max_hp = (uint16_t)g->max_hp;
    p->x = g->px; p->y = g->py; p->z = g->pz; p->yaw = g->pyaw;
    p->weapon_tier = (uint8_t)((g->weapon_tier & 0x0F) | (((int)g->hero_class & 0x0F) << 4));
    p->atk_anim = (g->atk_anim > 0.0f) ? 1 : 0;
    p->mstyle = (uint8_t)g->mission_style;
    p->mdiff  = (uint8_t)g->mission_diff;
    p->seed   = g->my_client_uid; /* Unique sender UID (overwritten by mission_seed on SP_PKT_MISSION) */
    snprintf(p->name, sizeof(p->name), "%s", g->player_name);
}

static uint32_t make_client_uid(const sp_game_t *g) {
    uint64_t t = papp_time_us();
    uint32_t h = (uint32_t)(t ^ (t >> 23) ^ (uintptr_t)g ^ 0x9E3779B9u);
    h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
    return h ? h : 0x5350574Cu;
}

void sp_net_init(sp_game_t *g) {
    g->lan_role = LAN_OFF;
    g->my_slot = 0;
    g->my_client_uid = make_client_uid(g);
    g->join_retry_t = 0.0f;
    memset(g->local_ip_bytes, 0, 4);
    snprintf(g->local_ip_str, sizeof(g->local_ip_str), "Offline");
    snprintf(g->join_ip_str, sizeof(g->join_ip_str), "192.168.1.100");
    snprintf(g->lan_status, sizeof(g->lan_status), "Solo Mode (Open LAN to Host or Join)");
    memset(g->peers, 0, sizeof(g->peers));
    memset(g->discovered, 0, sizeof(g->discovered));
    g->ndiscovered = 0;
}

void sp_net_shutdown(sp_game_t *g) {
    sp_net_disconnect(g);
}

void sp_net_disconnect(sp_game_t *g) {
    if (g->lan_role == LAN_CLIENT && s_sock) {
        sp_pkt_t p; fill_base_pkt(g, &p, SP_PKT_LEAVE);
        send_pkt(&p, &s_host_addr);
    }
    close_sock();
    g->lan_role = LAN_OFF;
    g->my_slot = 0;
    g->join_retry_t = 0.0f;
    memset(g->peers, 0, sizeof(g->peers));
    snprintf(g->lan_status, sizeof(g->lan_status), "Disconnected (Solo)");
}

int sp_net_human_count(const sp_game_t *g) {
    int c = 1;
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        if (i != g->my_slot && g->peers[i].active && !g->peers[i].is_bot && g->peers[i].zone != 255) c++;
    }
    return c;
}

int sp_net_party_count(const sp_game_t *g) {
    int c = 1;
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        if (i != g->my_slot && g->peers[i].active && g->peers[i].zone != 255) c++;
    }
    /* Local AI followers count when solo or hosting */
    if (g->lan_role != LAN_CLIENT) {
        c += sp_followers_count(g);
        if (c > SP_MAX_PARTY) c = SP_MAX_PARTY;
    }
    return c;
}

bool sp_net_start_host(sp_game_t *g) {
    sp_net_disconnect(g);
    if (!ensure_net_up(g)) return false;

    const papp_if_net_t *net = papp_net();
    int err = 0;
    s_sock = net->socket(PAPP_SOCK_UDP, &err);
    if (!s_sock) {
        snprintf(g->lan_status, sizeof(g->lan_status), "UDP socket failed (%d)", err);
        return false;
    }
    net->set_opt(s_sock, PAPP_SO_REUSEADDR, 1);
    net->set_opt(s_sock, PAPP_SO_BROADCAST, 1);
    if (net->bind(s_sock, SP_LAN_PORT) != PAPP_E_OK) {
        close_sock();
        snprintf(g->lan_status, sizeof(g->lan_status), "Port %d busy (try Join instead!)", SP_LAN_PORT);
        return false;
    }

    g->lan_role = LAN_HOST;
    g->my_slot = 0;
    s_beacon_accum = 1.0f;
    snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/%d)", g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g), SP_MAX_PARTY);
    sp_world_toast(g, "LAN Party Hosted! Friends on Wi-Fi/PC can Join now.");
    return true;
}

void sp_net_scan_lan(sp_game_t *g) {
    if (!ensure_net_up(g)) return;
    const papp_if_net_t *net = papp_net();

    if (!s_sock) {
        int err = 0;
        s_sock = net->socket(PAPP_SOCK_UDP, &err);
        if (!s_sock) return;
        net->set_opt(s_sock, PAPP_SO_REUSEADDR, 1);
        net->set_opt(s_sock, PAPP_SO_BROADCAST, 1);
        /* Bind port 41942 so handhelds ALSO directly hear every Host's 1 Hz Wi-Fi beacon!
         * Falls back to ephemeral port 0 if another local PC instance is already hosting on 41942. */
        if (net->bind(s_sock, SP_LAN_PORT) != PAPP_E_OK) {
            net->bind(s_sock, 0);
        }
    }

    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_DISCOVER);
    send_lan_broadcast(g, &p, true);

    if (g->lan_role == LAN_OFF) {
        snprintf(g->lan_status, sizeof(g->lan_status), "Scanning LAN (%s)...", g->local_ip_str);
    }
}

bool sp_net_join_ip(sp_game_t *g, const uint8_t ip[4], uint16_t port) {
    if (!ensure_net_up(g)) return false;
    const papp_if_net_t *net = papp_net();

    if (g->lan_role == LAN_HOST) sp_net_disconnect(g);
    close_sock();
    {
        int err = 0;
        s_sock = net->socket(PAPP_SOCK_UDP, &err);
        if (!s_sock) return false;
        net->set_opt(s_sock, PAPP_SO_BROADCAST, 1);
        net->bind(s_sock, 0); /* Client uses ephemeral port so it never collides with local host */
    }

    memset(&s_host_addr, 0, sizeof(s_host_addr));
    s_host_addr.family = PAPP_AF_INET;
    s_host_addr.port = port ? port : SP_LAN_PORT;
    memcpy(s_host_addr.ip, ip, 4);

    g->lan_role = LAN_CLIENT;
    g->my_slot = 255; /* Unassigned until host replies SP_PKT_WELCOME (prevents slot contention!) */
    g->join_retry_t = 1.0f;
    memset(g->peers, 0, sizeof(g->peers));

    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_JOIN);
    send_pkt(&p, &s_host_addr);

    snprintf(g->lan_status, sizeof(g->lan_status), "Joining %u.%u.%u.%u:%u...",
             ip[0], ip[1], ip[2], ip[3], s_host_addr.port);
    return true;
}

bool sp_net_join_str(sp_game_t *g, const char *ip_str) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (!ip_str || sscanf(ip_str, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 ||
        a > 255 || b > 255 || c > 255 || d > 255) {
        snprintf(g->lan_status, sizeof(g->lan_status), "Invalid IP: %s", ip_str ? ip_str : "");
        return false;
    }
    uint8_t ip[4] = { (uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d };
    return sp_net_join_ip(g, ip, SP_LAN_PORT);
}

static void host_forward_to_humans(const sp_game_t *g, const sp_pkt_t *p, int exclude_slot) {
    for (int i = 1; i < SP_MAX_PARTY; i++) {
        if (i == exclude_slot || !g->peers[i].active || g->peers[i].is_bot) continue;
        papp_addr_t to = { .family = PAPP_AF_INET, .port = g->peers[i].port };
        memcpy(to.ip, g->peers[i].ip, 4);
        send_pkt(p, &to);
    }
}

void sp_net_send_chat(sp_game_t *g, const char *text, uint8_t emote_id) {
    if (!text || !text[0]) return;
    snprintf(g->my_balloon, sizeof(g->my_balloon), "%.63s", text);
    g->my_balloon_t = 5.5f;

    if (g->lan_role == LAN_OFF || !s_sock) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_CHAT);
    p.flags = emote_id;
    snprintf(p.text, sizeof(p.text), "%.63s", text);

    if (g->lan_role == LAN_HOST) {
        host_forward_to_humans(g, &p, 0);
    } else {
        send_pkt(&p, &s_host_addr);
    }
}

void sp_net_send_hit(sp_game_t *g, int enemy_idx, int dmg) {
    if (g->lan_role == LAN_OFF || !s_sock) return;
    if (enemy_idx < 0 || (enemy_idx >= SP_MAX_ENEMIES && enemy_idx < 128) || enemy_idx >= 144 || dmg <= 0) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_HIT);
    p.flags = (uint8_t)enemy_idx;
    p.hp    = (uint16_t)dmg;
    if (g->lan_role == LAN_HOST) {
        host_forward_to_humans(g, &p, 0);
    } else {
        send_pkt(&p, &s_host_addr);
    }
}

void sp_net_broadcast_enemy_death(const sp_game_t *g, int enemy_idx) {
    if (g->lan_role != LAN_HOST || !s_sock) return;
    if (enemy_idx < 0 || enemy_idx >= SP_MAX_ENEMIES) return;
    sp_pkt_t sp;
    memset(&sp, 0, sizeof(sp));
    sp.magic  = SP_PKT_MAGIC;
    sp.type   = SP_PKT_SENSE;
    sp.slot   = 1; /* category 1 = ENEMY */
    sp.zone   = (uint8_t)g->zone;
    sp.flags  = 255; /* 255 = PERMANENTLY DESTROYED */
    sp.hp     = 0;
    sp.max_hp = (uint16_t)enemy_idx;
    snprintf(sp.name, sizeof(sp.name), "Destroyed");
    host_forward_to_humans(g, &sp, 0);
}

void sp_net_broadcast_xp(const sp_game_t *g, int xp_gain, int gold_share, const char *src_name) {
    if (g->lan_role != LAN_HOST || !s_sock || xp_gain <= 0) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_XP);
    p.hp     = (uint16_t)xp_gain;
    p.max_hp = (uint16_t)(gold_share > 0 ? gold_share : 0);
    snprintf(p.text, sizeof(p.text), "%.63s", src_name ? src_name : "Monster");
    host_forward_to_humans(g, &p, 0);
}

static void fill_world_pkt(const sp_game_t *g, sp_pkt_t *p) {
    fill_base_pkt(g, p, SP_PKT_WORLD);
    p->x = g->time_of_day;
    p->flags = (uint8_t)g->weather;
    p->weapon_tier = g->map_theme;
    p->hp = (uint16_t)g->day_count;
}

void sp_net_sync_world(sp_game_t *g) {
    if (g->lan_role != LAN_HOST || !s_sock) return;
    sp_pkt_t p;
    fill_world_pkt(g, &p);
    host_forward_to_humans(g, &p, 0);
}

void sp_net_sync_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed) {
    if (!s_sock) return;
    bool persistent_client = (g->lan_role == LAN_CLIENT && g->peers[0].active && g->peers[0].zone == 255);
    if (g->lan_role != LAN_HOST && !persistent_client) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_MISSION);
    p.mstyle = (uint8_t)style;
    p.mdiff  = (uint8_t)diff;
    p.seed   = seed;
    if (g->lan_role == LAN_HOST) host_forward_to_humans(g, &p, 0);
    else send_pkt(&p, &s_host_addr);
}

static void record_discovered_host(sp_game_t *g, const sp_pkt_t *p, const papp_addr_t *from) {
    bool is_lo = (from->ip[0] == 127);
    const char *hname = p->name[0] ? p->name : "Host";
    for (int i = 0; i < g->ndiscovered; i++) {
        bool same_ep = (memcmp(g->discovered[i].ip, from->ip, 4) == 0 && g->discovered[i].port == from->port);
        bool same_host_lo = (g->discovered[i].port == (from->port ? from->port : SP_LAN_PORT) &&
                             strcmp(g->discovered[i].host_name, hname) == 0 &&
                             (is_lo || g->discovered[i].ip[0] == 127));
        if (same_ep || same_host_lo) {
            if (!is_lo) memcpy(g->discovered[i].ip, from->ip, 4); /* Prefer real LAN IP over 127.0.0.1 */
            snprintf(g->discovered[i].host_name, sizeof(g->discovered[i].host_name), "%.15s", hname);
            g->discovered[i].players = p->flags ? p->flags : 1;
            g->discovered[i].zone = p->zone;
            g->discovered[i].last_seen_t = g->sim_time;
            return;
        }
    }
    if (g->ndiscovered < SP_MAX_DISCOVERED) {
        sp_lan_host_info_t *h = &g->discovered[g->ndiscovered++];
        h->valid = true;
        snprintf(h->host_name, sizeof(h->host_name), "%.15s", hname);
        memcpy(h->ip, from->ip, 4);
        h->port = from->port ? from->port : SP_LAN_PORT;
        h->players = p->flags ? p->flags : 1;
        h->zone = p->zone;
        h->last_seen_t = g->sim_time;
    }
}

static void apply_world_sync(sp_game_t *g, const sp_pkt_t *p) {
    if (p->x >= 0.0f && p->x < 24.0f) g->time_of_day = p->x;
    if (p->flags < WEATHER_COUNT) g->weather = (sp_weather_t)p->flags;
    if (p->hp >= 1) g->day_count = (int)p->hp;
    if (p->weapon_tier < 7 && p->weapon_tier != g->map_theme) {
        g->map_theme = p->weapon_tier;
        sp_meshes_apply_theme(g->e3d, g->map_theme);
        sp_world_recolor_lod(g);
    }
    /* Let each player enter/exit buildings independently (do not yank players back into Inn!) */
    if (p->zone == (uint8_t)ZONE_INN && g->zone == ZONE_ISLAND && g->door_cd <= 0.0f && !g->is_custom_map) {
        g->return_x = g->px; g->return_z = g->pz;
        sp_world_load_inn(g);
        sp_followers_warp_to_player(g);
    } else if (p->zone == (uint8_t)ZONE_ISLAND && g->zone != ZONE_ISLAND && g->door_cd <= 0.0f && !g->is_custom_map) {
        sp_cmap_load_home(g, g->return_x > 10.0f ? g->return_x : 96.0f,
                             g->return_z > 10.0f ? g->return_z : 67.5f,
                             g->return_x > 10.0f);
        sp_followers_warp_to_player(g);
    }
}

static const char *sense_prop_label(sp_prop_kind_t k, float x, float z) {
    switch (k) {
        case PROP_TREE: case PROP_PINE: case PROP_PALM: case PROP_CHERRY_TREE: case PROP_WILLOW_TREE: return "Tree";
        case PROP_BUSH: return "BerryBush";
        case PROP_ROCK: case PROP_STALAGMITE: return "Rock";
        case PROP_LANTERN: case PROP_CRYSTAL_LAMP: return "Lantern";
        case PROP_CAMPFIRE: return "Campfire";
        case PROP_COFFEE_SHOP: return "CoffeeShop";
        case PROP_GEN_SHOP: return "GeneralShop";
        case PROP_INN_EXT: return "HarborInn";
        case PROP_BARN: return "Barn";
        case PROP_SHED: return "WorkShed";
        case PROP_KIOSK: return "MissionKiosk";
        case PROP_COTTAGE:
            if (x > 150.0f && z < 55.0f) return "WinterHouse";
            if (x > 150.0f && z > 65.0f) return "TessaHouse";
            if (x < 110.0f && z < 52.0f) return "MuteCabin";
            return "Cottage";
        case PROP_TOWNHOME: return "NuroLoft";
        case PROP_GUILD_HALL: return "GuildHall";
        case PROP_COFFEE_TABLE: return "Table";
        case PROP_DUMMY: return "Dummy";
        case PROP_OBSTACLE_BOX: return "Crate";
        case PROP_ARCH: return "StoneArch";
        case PROP_PORTAL: return "Portal";
        case PROP_ANIMAL_CAT: return "Cat";
        case PROP_ANIMAL_DOG: return "Dog";
        case PROP_ANIMAL_SHEEP: return "Sheep";
        case PROP_ANIMAL_CHICKEN: return "Chicken";
        case PROP_ANIMAL_DEER: return "Deer";
        case PROP_PLAQUE: return "BrassPlaque";
        case PROP_MSG_POST: return "DailyPost";
        case PROP_CAVE_ENTRANCE: return "CaveEntrance";
        default: return "Prop";
    }
}

static void send_tilemap_sense(const sp_game_t *g, float wx, float wz, const papp_addr_t *to) {
    /* Pack exact 21x21 (42m x 42m) local walkability bitmask (441 bits = 56 bytes) into ONE SP_PKT_SENSE packet! */
    int cx = (int)floorf(wx / SP_TILE_SIZE);
    int cz = (int)floorf(wz / SP_TILE_SIZE);
    int ox = cx - 10;
    int oz = cz - 10;
    sp_pkt_t sp;
    memset(&sp, 0, sizeof(sp));
    sp.magic  = SP_PKT_MAGIC;
    sp.type   = SP_PKT_SENSE;
    sp.slot   = 3; /* category 3 = 21x21 WALL/OCEAN TILEMAP BITMASK */
    sp.zone   = (uint8_t)g->zone;
    sp.hp     = 21;
    sp.max_hp = 21;
    sp.x      = (float)ox;
    sp.z      = (float)oz;
    uint8_t *bits = (uint8_t *)sp.text;
    for (int dz = 0; dz < 21; dz++) {
        int tz = oz + dz;
        for (int dx = 0; dx < 21; dx++) {
            int tx = ox + dx;
            bool blocked = (tx < 1 || tx >= g->map_w - 1 || tz < 1 || tz >= g->map_h - 1);
            if (!blocked) {
                uint8_t t = g->tiles[tz * g->map_w + tx];
                if (t == TILE_OCEAN || (t >= TILE_WALL_STONE && t <= TILE_FENCE)) blocked = true;
            }
            if (blocked) {
                int bit = dz * 21 + dx;
                bits[bit >> 3] |= (uint8_t)(1u << (bit & 7));
            }
        }
    }
    send_pkt(&sp, to);
}

static void host_stream_sense(const sp_game_t *g) {
    /* Stream 21x21 wall bitmask + nearby live entities (enemies, NPCs, props) to each connected client at 4 Hz! */
    for (int slot = 1; slot < SP_MAX_PARTY; slot++) {
        const sp_peer_t *pr = &g->peers[slot];
        if (!pr->active || pr->is_bot || pr->zone != (uint8_t)g->zone) continue;
        papp_addr_t to = { .family = PAPP_AF_INET, .port = pr->port };
        memcpy(to.ip, pr->ip, 4);

        /* 0. Live 21x21 wall/fence/ocean bitmask so AI NEVER walks through walls! */
        send_tilemap_sense(g, pr->x, pr->z, &to);

        int sent = 0;
        /* 1. Authoritative enemy sync: active enemies near client + destroyed permanence sweep! */
        for (int i = 0; i < SP_MAX_ENEMIES && sent < 5; i++) {
            const sp_enemy_t *e = &g->enemies[i];
            if (!e->active) {
                /* Broadcast permanently destroyed enemies (max_hp > 0 means existed in this zone!) */
                if (e->max_hp > 0 && ((s_sense_cursor + i) % 8 == 0)) {
                    sp_pkt_t sp;
                    memset(&sp, 0, sizeof(sp));
                    sp.magic = SP_PKT_MAGIC;
                    sp.type  = SP_PKT_SENSE;
                    sp.slot  = 1;
                    sp.zone  = (uint8_t)g->zone;
                    sp.flags = 255;
                    sp.hp    = 0;
                    sp.max_hp = (uint16_t)i;
                    snprintf(sp.name, sizeof(sp.name), "Destroyed");
                    send_pkt(&sp, &to);
                    sent++;
                }
                continue;
            }
            float dx = e->x - pr->x, dz = e->z - pr->z;
            if (dx * dx + dz * dz > 28.0f * 28.0f) continue;
            sp_pkt_t sp;
            memset(&sp, 0, sizeof(sp));
            sp.magic = SP_PKT_MAGIC;
            sp.type  = SP_PKT_SENSE;
            sp.slot  = 1; /* category 1 = ENEMY */
            sp.zone  = (uint8_t)g->zone;
            sp.flags = (uint8_t)e->kind;
            sp.hp    = (uint16_t)e->hp;
            sp.max_hp = (uint16_t)i; /* enemy index for synchronized SP_PKT_HIT! */
            sp.x = e->x; sp.y = e->y; sp.z = e->z; sp.yaw = e->yaw;
            sp.seed = (uint32_t)(e->is_boss ? 160 : 95); /* radius * 100 */
            snprintf(sp.name, sizeof(sp.name), "%s", e->is_boss ? "BossEnemy" : "WildEnemy");
            send_pkt(&sp, &to);
            sent++;
        }

        /* 2. Named NPCs within 22m */
        for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS && sent < 5; i++) {
            const sp_npc_t *n = &g->npcs[i];
            if (n->zone != g->zone) continue;
            float dx = n->x - pr->x, dz = n->z - pr->z;
            if (dx * dx + dz * dz > 22.0f * 22.0f) continue;
            sp_pkt_t sp;
            memset(&sp, 0, sizeof(sp));
            sp.magic = SP_PKT_MAGIC;
            sp.type  = SP_PKT_SENSE;
            sp.slot  = 2; /* category 2 = NPC */
            sp.zone  = (uint8_t)g->zone;
            sp.flags = (uint8_t)i;
            sp.hp    = 100;
            sp.max_hp = (uint16_t)i;
            sp.x = n->x; sp.y = n->y; sp.z = n->z; sp.yaw = n->yaw;
            sp.seed = 65; /* radius * 100 */
            snprintf(sp.name, sizeof(sp.name), "%.15s", n->name);
            send_pkt(&sp, &to);
            sent++;
        }

        /* 3. Round-robin sweep of nearby Props within 22m (buildings, crates, dummies, bushes, trees!) */
        if (g->nprops > 0) {
            int scanned = 0;
            while (scanned < g->nprops && sent < 10) {
                int idx = (s_sense_cursor + scanned) % g->nprops;
                scanned++;
                const sp_prop_t *p = &g->props[idx];
                if (p->kind == PROP_CROP_PLOT) continue;
                float dx = p->x - pr->x, dz = p->z - pr->z;
                if (dx * dx + dz * dz > 22.0f * 22.0f) continue;
                sp_pkt_t sp;
                memset(&sp, 0, sizeof(sp));
                sp.magic = SP_PKT_MAGIC;
                sp.type  = SP_PKT_SENSE;
                sp.slot  = 0; /* category 0 = PROP */
                sp.zone  = (uint8_t)g->zone;
                sp.flags = (uint8_t)p->kind;
                sp.hp    = (uint16_t)idx;
                sp.max_hp = (uint16_t)((p->solid ? 1u : 0u) | (((uint16_t)p->variant & 31u) << 1));
                sp.x = p->x; sp.y = p->y; sp.z = p->z; sp.yaw = p->yaw;
                sp.seed = (uint32_t)(p->radius * 100.0f);
                snprintf(sp.name, sizeof(sp.name), "%.15s", sense_prop_label(p->kind, p->x, p->z));
                send_pkt(&sp, &to);
                sent++;
            }
        }
    }
    if (g->nprops > 0) s_sense_cursor = (s_sense_cursor + 6) % g->nprops;
}

void sp_net_tick(sp_game_t *g, float dt) {
    /* 0. Smooth remote peer interpolation + speech balloon decay + timeout */
    float sm = dt * 12.0f;
    if (sm > 1.0f) sm = 1.0f;
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        sp_peer_t *pr = &g->peers[i];
        if (!pr->active) continue;
        if (pr->has_pos) {
            float dx = pr->tx - pr->x, dz = pr->tz - pr->z;
            if (dx * dx + dz * dz > 100.0f) {
                pr->x = pr->tx; pr->y = pr->ty; pr->z = pr->tz; pr->yaw = pr->tyaw;
            } else {
                pr->x += dx * sm;
                pr->y += (pr->ty - pr->y) * sm;
                pr->z += dz * sm;
                pr->yaw = lerp_angle_deg(pr->yaw, pr->tyaw, sm);
            }
        }
        if (pr->balloon_timer > 0.0f) {
            pr->balloon_timer -= dt;
            if (pr->balloon_timer < 0.0f) pr->balloon_timer = 0.0f;
        }
        if (g->sim_time - pr->last_seen_t > 8.5f) {
            pr->active = false;
            if (g->lan_role == LAN_HOST) {
                snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/%d)",
                         g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g), SP_MAX_PARTY);
            }
        }
    }

    const papp_if_net_t *net = papp_net();
    if (!s_sock || !net || !net->recvfrom) return;

    /* 1. Drain all pending non-blocking UDP packets (timeout = 0) */
    for (int iter = 0; iter < 24; iter++) {
        sp_pkt_t p;
        papp_addr_t from;
        memset(&from, 0, sizeof(from));
        int n = net->recvfrom(s_sock, &p, sizeof(p), &from, 0);
        if (n < (int)sizeof(sp_pkt_t) || p.magic != SP_PKT_MAGIC) break;

        if (p.type == SP_PKT_DISCOVER && g->lan_role == LAN_HOST) {
            sp_pkt_t b; fill_base_pkt(g, &b, SP_PKT_BEACON);
            b.flags = (uint8_t)sp_net_party_count(g);
            send_pkt(&b, &from);
        } else if (p.type == SP_PKT_BEACON && g->lan_role != LAN_HOST) {
            record_discovered_host(g, &p, &from);
        } else if (p.type == SP_PKT_JOIN && g->lan_role == LAN_HOST) {
            /* Match existing client by unique client_uid (p.seed) OR exact (ip, port) so no two clients ever fight! */
            int slot = -1;
            for (int i = 1; i < SP_MAX_PARTY; i++) {
                if (g->peers[i].active && !g->peers[i].is_bot) {
                    bool uid_match = (p.seed != 0 && g->peers[i].client_uid == p.seed);
                    bool ep_match  = (memcmp(g->peers[i].ip, from.ip, 4) == 0 && g->peers[i].port == from.port);
                    if (uid_match || ep_match) { slot = i; break; }
                }
            }
            if (slot < 0) {
                for (int i = 1; i < SP_MAX_PARTY; i++) {
                    if (!g->peers[i].active || g->peers[i].is_bot) { slot = i; break; }
                }
            }
            if (slot > 0) {
                sp_peer_t *pr = &g->peers[slot];
                bool already = pr->active && !pr->is_bot;
                if (!already) memset(pr, 0, sizeof(*pr));
                pr->active = true;
                pr->is_bot = false;
                pr->slot = (uint8_t)slot;
                memcpy(pr->ip, from.ip, 4);
                pr->port = from.port;
                pr->client_uid = p.seed;
                snprintf(pr->name, sizeof(pr->name), "%.15s", p.name[0] ? p.name : "Guest");
                if (!pr->has_pos) {
                    pr->x = pr->tx = g->px + 2.0f; pr->y = pr->ty = g->py; pr->z = pr->tz = g->pz;
                    pr->has_pos = true;
                }
                pr->hp = p.hp ? p.hp : 100; pr->max_hp = p.max_hp ? p.max_hp : 100;
                pr->zone = p.zone;
                pr->last_seen_t = g->sim_time;

                sp_pkt_t w; fill_base_pkt(g, &w, SP_PKT_WELCOME);
                w.slot = (uint8_t)slot;
                send_pkt(&w, &from);

                /* Also immediately push Host's time/weather/theme/zone + initial 21x21 wall map! */
                sp_pkt_t wp; fill_world_pkt(g, &wp);
                send_pkt(&wp, &from);
                send_tilemap_sense(g, pr->x, pr->z, &from);

                /* Push permanently destroyed monsters in this zone so joining client NEVER sees dead foes! */
                for (int ei = 0; ei < SP_MAX_ENEMIES; ei++) {
                    if (!g->enemies[ei].active && g->enemies[ei].max_hp > 0) {
                        sp_pkt_t dp;
                        memset(&dp, 0, sizeof(dp));
                        dp.magic = SP_PKT_MAGIC; dp.type = SP_PKT_SENSE; dp.slot = 1;
                        dp.zone = (uint8_t)g->zone; dp.flags = 255; dp.hp = 0; dp.max_hp = (uint16_t)ei;
                        snprintf(dp.name, sizeof(dp.name), "Destroyed");
                        send_pkt(&dp, &from);
                    }
                }

                /* If Host is already inside a Mission, warp joining teammate straight into it! */
                if (g->zone == ZONE_MISSION) {
                    sp_pkt_t mp; fill_base_pkt(g, &mp, SP_PKT_MISSION);
                    mp.mstyle = (uint8_t)g->mission_style;
                    mp.mdiff  = (uint8_t)g->mission_diff;
                    mp.seed   = g->mission_seed;
                    send_pkt(&mp, &from);
                }

                snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/%d)",
                         g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g), SP_MAX_PARTY);
                if (!already) {
                    char join_msg[80];
                    snprintf(join_msg, sizeof(join_msg), "%s joined P%d (%d/%d)!", pr->name, slot + 1, sp_net_party_count(g), SP_MAX_PARTY);
                    sp_world_toast(g, join_msg);
                }
            }
        } else if (p.type == SP_PKT_WELCOME && g->lan_role == LAN_CLIENT) {
            g->my_slot = p.slot;
            g->join_retry_t = 0.0f;
            sp_peer_t *hp = &g->peers[0];
            hp->active = true; hp->is_bot = false; hp->slot = 0;
            snprintf(hp->name, sizeof(hp->name), "%.15s", p.name[0] ? p.name : "Host");
            hp->x = hp->tx = p.x; hp->y = hp->ty = p.y; hp->z = hp->tz = p.z; hp->yaw = hp->tyaw = p.yaw;
            hp->has_pos = true;
            hp->hp = p.hp; hp->max_hp = p.max_hp; hp->zone = p.zone;
            hp->hero_class = (uint8_t)((p.weapon_tier >> 4) & 0x0F);
            if (hp->hero_class >= CLASS_COUNT) hp->hero_class = 0;
            hp->last_seen_t = g->sim_time;
            snprintf(g->lan_status, sizeof(g->lan_status), "Connected as P%d to %s!", g->my_slot + 1, hp->name);
            sp_world_toast(g, "Joined LAN Party! Press EMOTE [E] or CHAT [T] to say hi!");
        } else if (p.type == SP_PKT_STATE) {
            int s = p.slot;
            if (g->lan_role == LAN_HOST) {
                /* Authoritative slot lookup on Host by client_uid or (ip, port) — NEVER let one client overwrite another's slot! */
                s = -1;
                for (int i = 1; i < SP_MAX_PARTY; i++) {
                    if (g->peers[i].active && !g->peers[i].is_bot) {
                        bool uid_ok = (p.seed != 0 && g->peers[i].client_uid != 0 && g->peers[i].client_uid == p.seed);
                        bool ep_ok  = (memcmp(g->peers[i].ip, from.ip, 4) == 0 && g->peers[i].port == from.port);
                        if (uid_ok || ep_ok) { s = i; break; }
                    }
                }
                if (s < 1) continue; /* Unknown sender — wait for its SP_PKT_JOIN! */
                p.slot = (uint8_t)s;
            }
            if (s >= 0 && s < SP_MAX_PARTY && s != g->my_slot) {
                sp_peer_t *pr = &g->peers[s];
                bool was_active = pr->active && pr->has_pos;
                pr->active = true;
                pr->is_bot = ((p.flags & SP_PFLAG_BOT) != 0);
                pr->slot = (uint8_t)s;
                snprintf(pr->name, sizeof(pr->name), "%.15s", p.name[0] ? p.name : "Ally");
                pr->tx = p.x; pr->ty = p.y; pr->tz = p.z; pr->tyaw = p.yaw;
                if (!was_active) {
                    pr->x = p.x; pr->y = p.y; pr->z = p.z; pr->yaw = p.yaw;
                    pr->has_pos = true;
                }
                pr->hp = p.hp; pr->max_hp = p.max_hp;
                pr->zone = p.zone; pr->mstyle = p.mstyle; pr->mdiff = p.mdiff;
                pr->weapon_tier = (uint8_t)(p.weapon_tier & 0x0F);
                pr->hero_class  = (uint8_t)((p.weapon_tier >> 4) & 0x0F);
                if (pr->hero_class >= CLASS_COUNT) pr->hero_class = 0;
                pr->atk_anim = p.atk_anim;
                if (p.text[0] && pr->is_bot) {
                    snprintf(pr->balloon, sizeof(pr->balloon), "%.63s", p.text);
                    pr->balloon_timer = 3.5f;
                }
                pr->last_seen_t = g->sim_time;
                if (g->lan_role == LAN_HOST && !pr->is_bot) {
                    memcpy(pr->ip, from.ip, 4);
                    pr->port = from.port;
                    if (p.seed != 0) pr->client_uid = p.seed;
                    host_forward_to_humans(g, &p, s);
                }
            }
        } else if (p.type == SP_PKT_CHAT) {
            int s = p.slot;
            if (g->lan_role == LAN_HOST) {
                s = -1;
                for (int i = 1; i < SP_MAX_PARTY; i++) {
                    if (g->peers[i].active && !g->peers[i].is_bot &&
                        ((p.seed != 0 && g->peers[i].client_uid == p.seed) ||
                         (memcmp(g->peers[i].ip, from.ip, 4) == 0 && g->peers[i].port == from.port))) {
                        s = i; break;
                    }
                }
                if (s < 1) continue;
                p.slot = (uint8_t)s;
            }
            if (s >= 0 && s < SP_MAX_PARTY && s != g->my_slot) {
                sp_peer_t *pr = &g->peers[s];
                pr->active = true;
                snprintf(pr->balloon, sizeof(pr->balloon), "%.63s", p.text);
                pr->balloon_timer = 5.5f;
                pr->last_seen_t = g->sim_time;
                if (g->lan_role == LAN_HOST) host_forward_to_humans(g, &p, s);
            }
        } else if (p.type == SP_PKT_HIT) {
            /* Co-op synchronized combat damage (flags 0..127 = enemy, 128+ = Practice Dummy!) */
            if (p.zone == (uint8_t)g->zone && p.slot != g->my_slot) {
                if (p.flags >= 128) sp_apply_dummy_hit(g, (int)(p.flags - 128), (int)p.hp);
                else sp_apply_enemy_hit(g, (int)p.flags, (int)p.hp, true);
            }
            if (g->lan_role == LAN_HOST) host_forward_to_humans(g, &p, p.slot);
        } else if (p.type == SP_PKT_WORLD && g->lan_role == LAN_CLIENT) {
            apply_world_sync(g, &p);
        } else if (p.type == SP_PKT_SENSE && g->lan_role == LAN_CLIENT) {
            /* Authoritative Cross-World Monster Sync & Permanent Destruction on Clients! */
            if (p.slot == 1 && p.zone == (uint8_t)g->zone) {
                int idx = (int)p.max_hp;
                if (idx >= 0 && idx < SP_MAX_ENEMIES) {
                    sp_enemy_t *e = &g->enemies[idx];
                    if (p.hp == 0 || p.flags == 255) {
                        if (e->active) {
                            sp_world_add_float(g, e->x, e->y + 2.2f, e->z, "DEFEATED!", sp_rgb565(255, 224, 96));
                        }
                        e->active = false;
                        e->hp = 0;
                        e->respawn_t = 0.0f;
                    } else {
                        if (!e->active) {
                            e->active = true;
                            e->kind = (sp_enemy_kind_t)p.flags;
                            e->x = p.x; e->y = p.y; e->z = p.z; e->yaw = p.yaw;
                            if (e->max_hp < (int)p.hp) e->max_hp = (int)p.hp;
                        } else {
                            float dx = p.x - e->x, dz = p.z - e->z;
                            if (dx * dx + dz * dz > 36.0f) {
                                e->x = p.x; e->y = p.y; e->z = p.z; e->yaw = p.yaw;
                            } else {
                                e->x += dx * 0.45f; e->y += (p.y - e->y) * 0.45f; e->z += dz * 0.45f;
                                e->yaw = lerp_angle_deg(e->yaw, p.yaw, 0.45f);
                            }
                        }
                        e->hp = (int)p.hp;
                        e->is_boss = (p.seed >= 150);
                    }
                }
            }
        } else if (p.type == SP_PKT_XP && g->lan_role == LAN_CLIENT) {
            /* Shared Party XP & Gold Pool from Host! */
            sp_grant_shared_xp(g, (int)p.hp, (int)p.max_hp, p.text);
        } else if (p.type == SP_PKT_MISSION && g->lan_role == LAN_CLIENT) {
            g->return_x = g->px; g->return_z = g->pz;
            sp_world_load_mission(g, (sp_mstyle_t)p.mstyle, (sp_mdiff_t)p.mdiff, p.seed);
            sp_followers_warp_to_player(g);
        } else if (p.type == SP_PKT_READ && g->lan_role == LAN_HOST) {
            /* AI / Client inspecting a nearby Brass Plaque or Daily Message Post -> return exact flavor text! */
            int best_i = -1;
            float best_d2 = 5.5f * 5.5f;
            for (int i = 0; i < g->nprops; i++) {
                const sp_prop_t *pr = &g->props[i];
                if (pr->kind != PROP_PLAQUE && pr->kind != PROP_MSG_POST) continue;
                float dx = pr->x - p.x, dz = pr->z - p.z;
                float d2 = dx * dx + dz * dz;
                if (d2 < best_d2) { best_d2 = d2; best_i = i; }
            }
            if (best_i >= 0) {
                const sp_prop_t *pr = &g->props[best_i];
                sp_pkt_t rp;
                memset(&rp, 0, sizeof(rp));
                rp.magic = SP_PKT_MAGIC;
                rp.type  = SP_PKT_READ;
                rp.slot  = (pr->kind == PROP_MSG_POST) ? 1 : 0; /* 0 = Brass Plaque, 1 = Daily Post */
                rp.zone  = (uint8_t)g->zone;
                rp.flags = pr->variant;
                rp.hp    = (uint16_t)best_i;
                rp.x = pr->x; rp.y = pr->y; rp.z = pr->z;
                if (pr->kind == PROP_MSG_POST) {
                    snprintf(rp.name, sizeof(rp.name), "DailyPost");
                    snprintf(rp.text, sizeof(rp.text), "%.63s", sp_daily_post_text(g->day_count));
                } else {
                    const char *ttl = "Plaque";
                    const char *body = sp_plaque_text(pr->variant, &ttl);
                    snprintf(rp.name, sizeof(rp.name), "%.15s", ttl);
                    snprintf(rp.text, sizeof(rp.text), "%.63s", body);
                }
                send_pkt(&rp, &from);
            }
        } else if (p.type == SP_PKT_LEAVE && g->lan_role == LAN_HOST) {
            for (int i = 1; i < SP_MAX_PARTY; i++) {
                if (g->peers[i].active && !g->peers[i].is_bot &&
                    ((p.seed != 0 && g->peers[i].client_uid == p.seed) ||
                     (memcmp(g->peers[i].ip, from.ip, 4) == 0 && g->peers[i].port == from.port))) {
                    g->peers[i].active = false;
                    snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/%d)",
                             g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g), SP_MAX_PARTY);
                    break;
                }
            }
        }
    }

    /* 2. Client JOIN retry while waiting for WELCOME */
    if (g->lan_role == LAN_CLIENT && !g->peers[0].active) {
        g->join_retry_t -= dt;
        if (g->join_retry_t <= 0.0f) {
            g->join_retry_t = 1.0f;
            sp_pkt_t p; fill_base_pkt(g, &p, SP_PKT_JOIN);
            send_pkt(&p, &s_host_addr);
        }
    }

    /* 2b. Auto-rescan every 1.5s while LAN Lobby is open in Solo mode so hosts pop up effortlessly! */
    if (g->lan_role == LAN_OFF) {
        if (g->ui_mode == UI_LAN_LOBBY) {
            s_beacon_accum += dt;
            if (s_beacon_accum >= 1.5f) {
                s_beacon_accum = 0.0f;
                sp_pkt_t dp; fill_base_pkt(g, &dp, SP_PKT_DISCOVER);
                send_lan_broadcast(g, &dp, true);
            }
        }
        return;
    }

    s_send_accum += dt;
    if (s_send_accum >= 0.066f) {
        s_send_accum = 0.0f;
        sp_pkt_t st;
        fill_base_pkt(g, &st, SP_PKT_STATE);
        if (g->lan_role == LAN_HOST) {
            host_forward_to_humans(g, &st, 0);
            /* Broadcast Host's active AI followers in any open party slots 1..3 so clients see them! */
            int fi = 0;
            for (int slot = 1; slot < SP_MAX_PARTY && fi < SP_MAX_FOLLOWERS; slot++) {
                if (g->peers[slot].active && !g->peers[slot].is_bot) continue;
                while (fi < SP_MAX_FOLLOWERS && !g->followers[fi].active) fi++;
                if (fi >= SP_MAX_FOLLOWERS) break;
                const sp_follower_t *f = &g->followers[fi++];
                sp_pkt_t bp;
                memset(&bp, 0, sizeof(bp));
                bp.magic = SP_PKT_MAGIC;
                bp.type  = SP_PKT_STATE;
                bp.slot  = (uint8_t)slot;
                bp.zone  = (uint8_t)g->zone;
                bp.flags = SP_PFLAG_BOT;
                bp.hp    = (uint16_t)f->hp;
                bp.max_hp = (uint16_t)f->max_hp;
                bp.x = f->x; bp.y = f->y; bp.z = f->z; bp.yaw = f->yaw;
                bp.weapon_tier = (uint8_t)(((int)f->hero_class & 0x0F) << 4);
                bp.atk_anim = (f->atk_anim > 0.0f) ? 1 : 0;
                snprintf(bp.name, sizeof(bp.name), "%.15s", f->name);
                if (f->balloon_timer > 0.2f && f->balloon[0]) {
                    snprintf(bp.text, sizeof(bp.text), "%.63s", f->balloon);
                }
                host_forward_to_humans(g, &bp, 0);
            }
        } else if (g->my_slot < SP_MAX_PARTY) {
            send_pkt(&st, &s_host_addr);
        }
    }

    if (g->lan_role == LAN_HOST) {
        s_sense_accum += dt;
        if (s_sense_accum >= 0.25f) {
            s_sense_accum = 0.0f;
            host_stream_sense(g);
        }
        s_beacon_accum += dt;
        if (s_beacon_accum >= 1.0f) {
            s_beacon_accum = 0.0f;
            sp_pkt_t b; fill_base_pkt(g, &b, SP_PKT_BEACON);
            b.flags = (uint8_t)sp_net_party_count(g);
            send_lan_broadcast(g, &b, false);
        }
    }
}
