/*
 * sprawl_npcs.h — 6 Named Island Community Chatbot NPCs + Offer Coffee & Sit Down
 */
#pragma once

#include "sprawl_types.h"

void sp_npcs_init(sp_game_t *g);
void sp_npcs_update(sp_game_t *g, float dt);
int  sp_npcs_find_nearest(const sp_game_t *g, float max_dist);
void sp_npc_open_chat(sp_game_t *g, int npc_idx);
void sp_npc_offer_coffee(sp_game_t *g, int npc_idx);
void sp_npc_reply_topic(sp_game_t *g, int npc_idx, int topic_idx);
void sp_npc_reply_text(sp_game_t *g, int npc_idx, const char *user_msg);
