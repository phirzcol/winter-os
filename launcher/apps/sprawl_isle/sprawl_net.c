/*
 * sprawl_net.c — 4-Player Local LAN Cross-Play over papp_net() UDP (Port 41942)
 * Host on PC Launcher OR ESP32-P4; automatic LAN discovery + direct IP join.
 */
#include "sprawl_net.h"
#include "sprawl_world.h"
#include "papp/papp.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define SP_PKT_MAGIC     0x5350574Cu /* "SPWL" */
#define SP_PKT_DISCOVER  1
#define SP_PKT_BEACON    2
#define SP_PKT_JOIN      3
#define SP_PKT_WELCOME   4
#define SP_PKT_STATE     5
#define SP_PKT_CHAT      6
#define SP_PKT_MISSION   7
#define SP_PKT_LEAVE     8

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
static bool         s_net_up = false;

static void refresh_local_ip(sp_game_t *g) {
    const papp_if_net_t *net = papp_net();
    if (!net) { snprintf(g->local_ip_str, sizeof(g->local_ip_str), "No NET"); return; }
    papp_net_info_t info;
    memset(&info, 0, sizeof(info));
    net->info(&info);
    if (info.ip[0] != 0 || info.ip[1] != 0) {
        snprintf(g->local_ip_str, sizeof(g->local_ip_str), "%u.%u.%u.%u",
                 info.ip[0], info.ip[1], info.ip[2], info.ip[3]);
    } else {
        snprintf(g->local_ip_str, sizeof(g->local_ip_str), "127.0.0.1");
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
    p->seed   = g->mission_seed;
    snprintf(p->name, sizeof(p->name), "%s", g->player_name);
}

void sp_net_init(sp_game_t *g) {
    g->lan_role = LAN_OFF;
    g->my_slot = 0;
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
    memset(g->peers, 0, sizeof(g->peers));
    snprintf(g->lan_status, sizeof(g->lan_status), "Disconnected (Solo)");
}

int sp_net_party_count(const sp_game_t *g) {
    int c = 1;
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        if (i != g->my_slot && g->peers[i].active) c++;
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
    snprintf(g->lan_status, sizeof(g->lan_status), "Hosting on %s:%d (1/4)", g->local_ip_str, SP_LAN_PORT);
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
        net->set_opt(s_sock, PAPP_SO_BROADCAST, 1);
        net->bind(s_sock, 0); /* Ephemeral port -> zero collision with local host! */
    }

    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_DISCOVER);

    /* Broadcast on LAN + probe localhost so PC <-> PC works on one machine too! */
    papp_addr_t bcast = { .family = PAPP_AF_INET, .port = SP_LAN_PORT, .ip = { 255, 255, 255, 255 } };
    send_pkt(&p, &bcast);
    papp_addr_t lo = { .family = PAPP_AF_INET, .port = SP_LAN_PORT, .ip = { 127, 0, 0, 1 } };
    send_pkt(&p, &lo);

    if (g->lan_role == LAN_OFF) {
        snprintf(g->lan_status, sizeof(g->lan_status), "Scanning LAN (%s)...", g->local_ip_str);
    }
}

bool sp_net_join_ip(sp_game_t *g, const uint8_t ip[4], uint16_t port) {
    if (!ensure_net_up(g)) return false;
    const papp_if_net_t *net = papp_net();

    if (g->lan_role == LAN_HOST) sp_net_disconnect(g);
    if (!s_sock) {
        int err = 0;
        s_sock = net->socket(PAPP_SOCK_UDP, &err);
        if (!s_sock) return false;
        net->set_opt(s_sock, PAPP_SO_BROADCAST, 1);
        net->bind(s_sock, 0);
    }

    memset(&s_host_addr, 0, sizeof(s_host_addr));
    s_host_addr.family = PAPP_AF_INET;
    s_host_addr.port = port ? port : SP_LAN_PORT;
    memcpy(s_host_addr.ip, ip, 4);

    g->lan_role = LAN_CLIENT;
    g->my_slot = 1; /* Refined when host replies SP_PKT_WELCOME */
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

static void host_forward_to_others(const sp_game_t *g, const sp_pkt_t *p, int exclude_slot) {
    for (int i = 1; i < SP_MAX_PARTY; i++) {
        if (i == exclude_slot || !g->peers[i].active) continue;
        papp_addr_t to = { .family = PAPP_AF_INET, .port = g->peers[i].port };
        memcpy(to.ip, g->peers[i].ip, 4);
        send_pkt(p, &to);
    }
}

void sp_net_send_chat(sp_game_t *g, const char *text, uint8_t emote_id) {
    if (!text || !text[0]) return;
    snprintf(g->my_balloon, sizeof(g->my_balloon), "%s", text);
    g->my_balloon_t = 5.5f;

    if (g->lan_role == LAN_OFF || !s_sock) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_CHAT);
    p.flags = emote_id;
    snprintf(p.text, sizeof(p.text), "%s", text);

    if (g->lan_role == LAN_HOST) {
        host_forward_to_others(g, &p, 0);
    } else {
        send_pkt(&p, &s_host_addr);
    }
}

void sp_net_sync_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed) {
    if (g->lan_role != LAN_HOST || !s_sock) return;
    sp_pkt_t p;
    fill_base_pkt(g, &p, SP_PKT_MISSION);
    p.mstyle = (uint8_t)style;
    p.mdiff  = (uint8_t)diff;
    p.seed   = seed;
    host_forward_to_others(g, &p, 0);
}

static void record_discovered_host(sp_game_t *g, const sp_pkt_t *p, const papp_addr_t *from) {
    for (int i = 0; i < g->ndiscovered; i++) {
        if (memcmp(g->discovered[i].ip, from->ip, 4) == 0 && g->discovered[i].port == from->port) {
            snprintf(g->discovered[i].host_name, sizeof(g->discovered[i].host_name), "%s", p->name);
            g->discovered[i].players = p->flags ? p->flags : 1;
            g->discovered[i].zone = p->zone;
            g->discovered[i].last_seen_t = g->sim_time;
            return;
        }
    }
    if (g->ndiscovered < SP_MAX_DISCOVERED) {
        sp_lan_host_info_t *h = &g->discovered[g->ndiscovered++];
        h->valid = true;
        snprintf(h->host_name, sizeof(h->host_name), "%s", p->name[0] ? p->name : "Host");
        memcpy(h->ip, from->ip, 4);
        h->port = from->port ? from->port : SP_LAN_PORT;
        h->players = p->flags ? p->flags : 1;
        h->zone = p->zone;
        h->last_seen_t = g->sim_time;
    }
}

void sp_net_tick(sp_game_t *g, float dt) {
    /* Decay peer speech balloons & drop stale peers (> 8 sec timeout) */
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        sp_peer_t *pr = &g->peers[i];
        if (!pr->active) continue;
        if (pr->balloon_timer > 0.0f) {
            pr->balloon_timer -= dt;
            if (pr->balloon_timer < 0.0f) pr->balloon_timer = 0.0f;
        }
        if (g->sim_time - pr->last_seen_t > 8.5f) {
            pr->active = false;
            if (g->lan_role == LAN_HOST) {
                snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/4)",
                         g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g));
            }
        }
    }

    const papp_if_net_t *net = papp_net();
    if (!s_sock || !net || !net->recvfrom) return;

    /* 1. Drain all pending non-blocking UDP packets (timeout = 0) */
    for (int iter = 0; iter < 16; iter++) {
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
            /* Find existing slot or assign a free slot 1..3 */
            int slot = -1;
            for (int i = 1; i < SP_MAX_PARTY; i++) {
                if (g->peers[i].active && memcmp(g->peers[i].ip, from.ip, 4) == 0 && g->peers[i].port == from.port) {
                    slot = i; break;
                }
            }
            if (slot < 0) {
                for (int i = 1; i < SP_MAX_PARTY; i++) {
                    if (!g->peers[i].active) { slot = i; break; }
                }
            }
            if (slot > 0) {
                sp_peer_t *pr = &g->peers[slot];
                memset(pr, 0, sizeof(*pr));
                pr->active = true;
                pr->slot = (uint8_t)slot;
                memcpy(pr->ip, from.ip, 4);
                pr->port = from.port;
                snprintf(pr->name, sizeof(pr->name), "%s", p.name[0] ? p.name : "Guest");
                pr->x = g->px + 2.0f; pr->y = g->py; pr->z = g->pz;
                pr->hp = p.hp ? p.hp : 100; pr->max_hp = p.max_hp ? p.max_hp : 100;
                pr->zone = p.zone;
                pr->last_seen_t = g->sim_time;

                sp_pkt_t w; fill_base_pkt(g, &w, SP_PKT_WELCOME);
                w.slot = (uint8_t)slot;
                send_pkt(&w, &from);

                snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/4)",
                         g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g));
                char join_msg[80];
                snprintf(join_msg, sizeof(join_msg), "%s joined your party (%d/4)!", pr->name, sp_net_party_count(g));
                sp_world_toast(g, join_msg);
            }
        } else if (p.type == SP_PKT_WELCOME && g->lan_role == LAN_CLIENT) {
            g->my_slot = p.slot;
            sp_peer_t *hp = &g->peers[0];
            hp->active = true; hp->slot = 0;
            snprintf(hp->name, sizeof(hp->name), "%s", p.name[0] ? p.name : "Host");
            hp->x = p.x; hp->y = p.y; hp->z = p.z; hp->yaw = p.yaw;
            hp->hp = p.hp; hp->max_hp = p.max_hp; hp->zone = p.zone;
            hp->last_seen_t = g->sim_time;
            snprintf(g->lan_status, sizeof(g->lan_status), "Connected as P%d to %s!", g->my_slot + 1, hp->name);
            sp_world_toast(g, "Joined LAN Party! Press EMOTE or CHAT to say hi!");
        } else if (p.type == SP_PKT_STATE) {
            int s = p.slot;
            if (s >= 0 && s < SP_MAX_PARTY && s != g->my_slot) {
                sp_peer_t *pr = &g->peers[s];
                pr->active = true; pr->slot = (uint8_t)s;
                snprintf(pr->name, sizeof(pr->name), "%s", p.name[0] ? p.name : "Ally");
                pr->x = p.x; pr->y = p.y; pr->z = p.z; pr->yaw = p.yaw;
                pr->hp = p.hp; pr->max_hp = p.max_hp;
                pr->zone = p.zone; pr->mstyle = p.mstyle; pr->mdiff = p.mdiff;
                pr->weapon_tier = (uint8_t)(p.weapon_tier & 0x0F);
                pr->hero_class  = (uint8_t)((p.weapon_tier >> 4) & 0x0F);
                if (pr->hero_class >= CLASS_COUNT) pr->hero_class = 0;
                pr->atk_anim = p.atk_anim;
                pr->last_seen_t = g->sim_time;
                if (g->lan_role == LAN_HOST) {
                    memcpy(pr->ip, from.ip, 4);
                    pr->port = from.port;
                    host_forward_to_others(g, &p, s);
                }
            }
        } else if (p.type == SP_PKT_CHAT) {
            int s = p.slot;
            if (s >= 0 && s < SP_MAX_PARTY && s != g->my_slot) {
                sp_peer_t *pr = &g->peers[s];
                pr->active = true;
                snprintf(pr->balloon, sizeof(pr->balloon), "%s", p.text);
                pr->balloon_timer = 5.5f;
                pr->last_seen_t = g->sim_time;
                if (g->lan_role == LAN_HOST) host_forward_to_others(g, &p, s);
            }
        } else if (p.type == SP_PKT_MISSION && g->lan_role == LAN_CLIENT) {
            g->return_x = g->px; g->return_z = g->pz;
            sp_world_load_mission(g, (sp_mstyle_t)p.mstyle, (sp_mdiff_t)p.mdiff, p.seed);
        } else if (p.type == SP_PKT_LEAVE && g->lan_role == LAN_HOST) {
            if (p.slot > 0 && p.slot < SP_MAX_PARTY) {
                g->peers[p.slot].active = false;
                snprintf(g->lan_status, sizeof(g->lan_status), "Hosting %s:%d (%d/4)",
                         g->local_ip_str, SP_LAN_PORT, sp_net_party_count(g));
            }
        }
    }

    /* 2. Periodic State Sync (~15 Hz) & Host Discovery Beacon (1 Hz) */
    if (g->lan_role == LAN_OFF) return;

    s_send_accum += dt;
    if (s_send_accum >= 0.066f) {
        s_send_accum = 0.0f;
        sp_pkt_t st;
        fill_base_pkt(g, &st, SP_PKT_STATE);
        if (g->lan_role == LAN_HOST) {
            host_forward_to_others(g, &st, 0);
        } else {
            send_pkt(&st, &s_host_addr);
        }
    }

    if (g->lan_role == LAN_HOST) {
        s_beacon_accum += dt;
        if (s_beacon_accum >= 1.0f) {
            s_beacon_accum = 0.0f;
            sp_pkt_t b; fill_base_pkt(g, &b, SP_PKT_BEACON);
            b.flags = (uint8_t)sp_net_party_count(g);
            papp_addr_t bcast = { .family = PAPP_AF_INET, .port = SP_LAN_PORT, .ip = { 255, 255, 255, 255 } };
            send_pkt(&b, &bcast);
        }
    }
}
