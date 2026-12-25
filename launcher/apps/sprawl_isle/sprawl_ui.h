/*
 * sprawl_ui.h — High-contrast RGB565 UI, 50%-transparent speech balloons,
 * On-Screen QWERTY Keyboard Popup, Group Emote Window, Mission Kiosk, Shop & LAN Lobby.
 */
#pragma once

#include "sprawl_types.h"

void sp_ui_draw_text(uint16_t *fb, int w, int h, int x, int y, const char *s, uint16_t col, int scale);
void sp_ui_draw_balloon_50(uint16_t *fb, int w, int h, int cx, int bottom_y,
                           const char *speaker, const char *msg, uint16_t border_col);

void sp_ui_draw_hud_and_world_labels(sp_game_t *g);
void sp_ui_draw_modals(sp_game_t *g);

/* Handle tap/click or gamepad/keyboard input for active modal or HUD buttons.
 * Returns true if the modal consumed the event. */
bool sp_ui_handle_touch(sp_game_t *g, int tx, int ty, bool pressed, bool down);
bool sp_ui_handle_buttons(sp_game_t *g, uint32_t newly_pressed, char typed_char, bool bs_pressed, bool enter_pressed);

void sp_ui_open_kb(sp_game_t *g, int target, const char *initial);
