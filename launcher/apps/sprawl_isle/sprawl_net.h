/*
 * sprawl_net.h — 4-Player Local LAN Cross-Play (P4 <-> P4, PC <-> P4, PC <-> PC)
 * Uses standard papp_net() UDP sockets (identical binary on ESP32-P4 and PC Launcher!).
 */
#pragma once

#include "sprawl_types.h"

void sp_net_init(sp_game_t *g);
void sp_net_shutdown(sp_game_t *g);

bool sp_net_start_host(sp_game_t *g);
void sp_net_scan_lan(sp_game_t *g);
bool sp_net_join_ip(sp_game_t *g, const uint8_t ip[4], uint16_t port);
bool sp_net_join_str(sp_game_t *g, const char *ip_str);
void sp_net_disconnect(sp_game_t *g);

void sp_net_send_chat(sp_game_t *g, const char *text, uint8_t emote_id);
void sp_net_sync_mission(sp_game_t *g, sp_mstyle_t style, sp_mdiff_t diff, uint32_t seed);
void sp_net_tick(sp_game_t *g, float dt);
int  sp_net_party_count(const sp_game_t *g);
