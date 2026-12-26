/*
 * sprawl_npcs.h — 6 Named Island Community Chatbot NPCs + Offer Coffee & Sit Down
 */
#pragma once

#include "sprawl_types.h"

void sp_npcs_init(sp_game_t *g);
void sp_npcs_bind_schedules(sp_game_t *g);
void sp_npcs_update(sp_game_t *g, float dt);
int  sp_npcs_find_nearest(const sp_game_t *g, float max_dist);
bool sp_npc_provoke_at(sp_game_t *g, float hx, float hz, float max_r);
void sp_npc_open_chat(sp_game_t *g, int npc_idx);
void sp_npc_offer_coffee(sp_game_t *g, int npc_idx);
void sp_npc_reply_topic(sp_game_t *g, int npc_idx, int topic_idx);
void sp_npc_reply_text(sp_game_t *g, int npc_idx, const char *user_msg);

/* AI Party Followers (Up to 3 Companions — Solo or Mixed with LAN Cross-Play!) */
int  sp_followers_count(const sp_game_t *g);
bool sp_followers_is_npc_recruited(const sp_game_t *g, int npc_idx);
bool sp_followers_toggle_npc(sp_game_t *g, int npc_idx);
bool sp_followers_recruit_guild(sp_game_t *g, int guild_choice, bool use_ticket);
void sp_followers_cycle_slot(sp_game_t *g, int slot);
void sp_npcs_populate_guild_hall(sp_game_t *g);
void sp_followers_fill_party(sp_game_t *g);
void sp_followers_dismiss_all(sp_game_t *g);
void sp_followers_order(sp_game_t *g, uint8_t emote_id);
void sp_followers_warp_to_player(sp_game_t *g);
void sp_followers_update(sp_game_t *g, float dt);
