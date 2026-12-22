#pragma once

#include <stdbool.h>
#include "lvgl.h"

/* Unified Controls Panel (4 tabs: Overlay, Gamepad, Keyboard, Touch/Tilt). */
void controls_ui_build(int sw, int sh,
                       void (*on_back)(void),
                       void (*on_map_pad)(void),
                       void (*on_focus_clear)(void),
                       void (*on_focus_add)(lv_obj_t *),
                       void (*on_focus_set)(lv_obj_t *));

void controls_ui_open(void);
bool controls_ui_is_active(void);
bool controls_ui_is_capturing_key(void);
bool controls_ui_handle_key(uint16_t usage); /* returns true if consumed by key remapper */
void controls_ui_tick(void);                 /* refreshes live device list when open */
