/*
 * Unified Controls configuration, keyboard->gamepad keymaps, overlay settings,
 * gamepad pointer mode, and touch axis orientation.
 *
 * Persisted cleanly to /sd/config/controls.cfg (SD file so both Launcher UI
 * and in-app HOME pause menu can save safely without flash-write conflicts).
 */
#include "lx_input.h"
#include "lx_input_priv.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

static const char *TAG = "lx_ctrl";

#define CTRL_CFG_PATH "/sd/config/controls.cfg"

static const struct { const char *name; uint32_t btn; } k_slots[LX_KEYMAP_SLOTS] = {
    { "UP",     PAPP_BTN_UP },
    { "DOWN",   PAPP_BTN_DOWN },
    { "LEFT",   PAPP_BTN_LEFT },
    { "RIGHT",  PAPP_BTN_RIGHT },
    { "A",      PAPP_BTN_A },
    { "B",      PAPP_BTN_B },
    { "X",      PAPP_BTN_X },
    { "Y",      PAPP_BTN_Y },
    { "L1",     PAPP_BTN_L1 },
    { "R1",     PAPP_BTN_R1 },
    { "L2",     PAPP_BTN_L2 },
    { "R2",     PAPP_BTN_R2 },
    { "SELECT", PAPP_BTN_SELECT },
    { "START",  PAPP_BTN_START },
};

/* Preset 0: Arrows + ZXAS (classic emulator layout) */
static const uint8_t k_preset_arrows[LX_KEYMAP_SLOTS] = {
    0x52, /* UP    = Up Arrow */
    0x51, /* DOWN  = Down Arrow */
    0x50, /* LEFT  = Left Arrow */
    0x4F, /* RIGHT = Right Arrow */
    0x1D, /* A     = Z */
    0x1B, /* B     = X */
    0x04, /* X     = A */
    0x16, /* Y     = S */
    0x14, /* L1    = Q */
    0x1A, /* R1    = W */
    0x1E, /* L2    = 1 */
    0x1F, /* R2    = 2 */
    0x2B, /* SEL   = Tab */
    0x28, /* START = Enter */
};

/* Preset 1: WASD + JKLUIO (modern PC layout) */
static const uint8_t k_preset_wasd[LX_KEYMAP_SLOTS] = {
    0x1A, /* UP    = W */
    0x16, /* DOWN  = S */
    0x04, /* LEFT  = A */
    0x07, /* RIGHT = D */
    0x0D, /* A     = J */
    0x0E, /* B     = K */
    0x18, /* X     = U */
    0x0C, /* Y     = I */
    0x14, /* L1    = Q */
    0x08, /* R1    = E */
    0x1E, /* L2    = 1 */
    0x1F, /* R2    = 2 */
    0x2C, /* SEL   = Space */
    0x28, /* START = Enter */
};

static portMUX_TYPE s_ctrl_mux = portMUX_INITIALIZER_UNLOCKED;
static lx_ctrl_cfg_t s_cfg = {
    .ovl_enabled = false,
    .ovl_mode    = LX_OVL_RETRO,
    .ovl_opacity = 50,
    .ovl_pill    = true,
    .pad_mode    = LX_PAD_MODE_GAME,
    .ptr_src     = LX_PTR_SRC_LSTICK_DPAD,
    .ptr_speed   = 100,
    .kbd_to_pad  = true,
    .kbd_preset  = 0,
    .keymap      = { 0x52, 0x51, 0x50, 0x4F, 0x1D, 0x1B, 0x04, 0x16, 0x14, 0x1A, 0x1E, 0x1F, 0x2B, 0x28 },
    .touch_axes  = 0,
};

static uint8_t snap_opacity(int v)
{
    if (v <= 12) return 0;
    if (v <= 37) return 25;
    if (v <= 62) return 50;
    if (v <= 87) return 75;
    return 100;
}

static void sanitize_cfg(lx_ctrl_cfg_t *c)
{
    if (c->ovl_mode >= LX_OVL_COUNT) c->ovl_mode = LX_OVL_RETRO;
    c->ovl_opacity = snap_opacity(c->ovl_opacity);
    if (c->pad_mode > LX_PAD_MODE_POINTER) c->pad_mode = LX_PAD_MODE_GAME;
    if (c->ptr_src >= LX_PTR_SRC_COUNT) c->ptr_src = LX_PTR_SRC_LSTICK_DPAD;
    if (c->ptr_speed < 50) c->ptr_speed = 50;
    if (c->ptr_speed > 200) c->ptr_speed = 200;
    if (c->kbd_preset > 2) c->kbd_preset = 0;
    c->touch_axes &= 7;
}

void lx_ctrl_apply_preset(lx_ctrl_cfg_t *cfg, uint8_t preset)
{
    if (!cfg) return;
    if (preset == 1) {
        memcpy(cfg->keymap, k_preset_wasd, sizeof(cfg->keymap));
        cfg->kbd_preset = 1;
    } else {
        memcpy(cfg->keymap, k_preset_arrows, sizeof(cfg->keymap));
        cfg->kbd_preset = 0;
    }
}

void lx_ctrl_get(lx_ctrl_cfg_t *out)
{
    if (!out) return;
    taskENTER_CRITICAL(&s_ctrl_mux);
    *out = s_cfg;
    taskEXIT_CRITICAL(&s_ctrl_mux);
}

static esp_err_t save_cfg_file(const lx_ctrl_cfg_t *c)
{
    mkdir("/sd/config", 0775);
    FILE *f = fopen(CTRL_CFG_PATH, "w");
    if (!f) return ESP_FAIL;
    fprintf(f, "ovl_enabled=%d\n", c->ovl_enabled ? 1 : 0);
    fprintf(f, "ovl_mode=%d\n", (int)c->ovl_mode);
    fprintf(f, "ovl_opacity=%u\n", (unsigned)c->ovl_opacity);
    fprintf(f, "ovl_pill=%d\n", c->ovl_pill ? 1 : 0);
    fprintf(f, "pad_mode=%d\n", (int)c->pad_mode);
    fprintf(f, "ptr_src=%d\n", (int)c->ptr_src);
    fprintf(f, "ptr_speed=%u\n", (unsigned)c->ptr_speed);
    fprintf(f, "kbd_to_pad=%d\n", c->kbd_to_pad ? 1 : 0);
    fprintf(f, "kbd_preset=%u\n", (unsigned)c->kbd_preset);
    fprintf(f, "touch_axes=%u\n", (unsigned)c->touch_axes);
    fprintf(f, "keymap=");
    for (int i = 0; i < LX_KEYMAP_SLOTS; i++) {
        fprintf(f, "%s%02X", i ? "," : "", c->keymap[i]);
    }
    fprintf(f, "\n");
    fclose(f);
    return ESP_OK;
}

esp_err_t lx_ctrl_set(const lx_ctrl_cfg_t *cfg, bool save_to_sd)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    lx_ctrl_cfg_t clean = *cfg;
    sanitize_cfg(&clean);
    taskENTER_CRITICAL(&s_ctrl_mux);
    s_cfg = clean;
    taskEXIT_CRITICAL(&s_ctrl_mux);
    lx_ctrl_notify_changed();
    return save_to_sd ? save_cfg_file(&clean) : ESP_OK;
}

void lx_ctrl_load(void)
{
    FILE *f = fopen(CTRL_CFG_PATH, "r");
    if (!f) return;
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, "ovl_enabled=", 12) == 0) c.ovl_enabled = atoi(line + 12) != 0;
        else if (strncmp(line, "ovl_mode=", 9) == 0) c.ovl_mode = (lx_overlay_mode_t)atoi(line + 9);
        else if (strncmp(line, "ovl_opacity=", 12) == 0) c.ovl_opacity = (uint8_t)atoi(line + 12);
        else if (strncmp(line, "ovl_pill=", 9) == 0) c.ovl_pill = atoi(line + 9) != 0;
        else if (strncmp(line, "pad_mode=", 9) == 0) c.pad_mode = (lx_pad_mode_t)atoi(line + 9);
        else if (strncmp(line, "ptr_src=", 8) == 0) c.ptr_src = (lx_ptr_src_t)atoi(line + 8);
        else if (strncmp(line, "ptr_speed=", 10) == 0) c.ptr_speed = (uint8_t)atoi(line + 10);
        else if (strncmp(line, "kbd_to_pad=", 11) == 0) c.kbd_to_pad = atoi(line + 11) != 0;
        else if (strncmp(line, "kbd_preset=", 11) == 0) c.kbd_preset = (uint8_t)atoi(line + 11);
        else if (strncmp(line, "touch_axes=", 11) == 0) c.touch_axes = (uint8_t)atoi(line + 11);
        else if (strncmp(line, "keymap=", 7) == 0) {
            const char *p = line + 7;
            for (int i = 0; i < LX_KEYMAP_SLOTS && *p; i++) {
                unsigned v = 0;
                if (sscanf(p, "%x", &v) == 1) c.keymap[i] = (uint8_t)v;
                p = strchr(p, ',');
                if (!p) break;
                p++;
            }
        }
    }
    fclose(f);
    sanitize_cfg(&c);
    taskENTER_CRITICAL(&s_ctrl_mux);
    s_cfg = c;
    taskEXIT_CRITICAL(&s_ctrl_mux);
    lx_ctrl_notify_changed();
    ESP_LOGI(TAG, "loaded controls: ovl=%s(%d%%,%s) pad_mode=%s kbd_pad=%d touch_axes=%u",
             c.ovl_enabled ? "ON" : "OFF", c.ovl_opacity, lx_ctrl_ovl_mode_name(c.ovl_mode),
             c.pad_mode == LX_PAD_MODE_POINTER ? "Pointer" : "Game",
             c.kbd_to_pad ? 1 : 0, (unsigned)c.touch_axes);
}

const char *lx_ctrl_slot_name(int slot)
{
    return (slot >= 0 && slot < LX_KEYMAP_SLOTS) ? k_slots[slot].name : "";
}

uint32_t lx_ctrl_slot_btn(int slot)
{
    return (slot >= 0 && slot < LX_KEYMAP_SLOTS) ? k_slots[slot].btn : 0;
}

const char *lx_ctrl_ovl_mode_name(lx_overlay_mode_t m)
{
    switch (m) {
    case LX_OVL_XBOX:     return "Xbox Pad";
    case LX_OVL_RETRO:    return "Retro Pad";
    case LX_OVL_KEYBOARD: return "Keyboard";
    default:              return "Off";
    }
}

const char *lx_ctrl_ptr_src_name(lx_ptr_src_t s)
{
    switch (s) {
    case LX_PTR_SRC_LSTICK: return "Left Stick";
    case LX_PTR_SRC_RSTICK: return "Right Stick";
    case LX_PTR_SRC_DPAD:   return "D-Pad";
    default:                return "L-Stick + D-Pad";
    }
}

void lx_ctrl_key_name(uint8_t usage, char *out, size_t len)
{
    if (!out || !len) return;
    if (usage >= 0x04 && usage <= 0x1D) { snprintf(out, len, "%c", 'A' + (usage - 0x04)); return; }
    if (usage >= 0x1E && usage <= 0x26) { snprintf(out, len, "%c", '1' + (usage - 0x1E)); return; }
    if (usage == 0x27) { snprintf(out, len, "0"); return; }
    switch (usage) {
    case 0x00: snprintf(out, len, "None"); break;
    case 0x28: snprintf(out, len, "Enter"); break;
    case 0x29: snprintf(out, len, "Esc"); break;
    case 0x2A: snprintf(out, len, "Bksp"); break;
    case 0x2B: snprintf(out, len, "Tab"); break;
    case 0x2C: snprintf(out, len, "Space"); break;
    case 0x2D: snprintf(out, len, "-"); break;
    case 0x2E: snprintf(out, len, "="); break;
    case 0x2F: snprintf(out, len, "["); break;
    case 0x30: snprintf(out, len, "]"); break;
    case 0x33: snprintf(out, len, ";"); break;
    case 0x34: snprintf(out, len, "'"); break;
    case 0x36: snprintf(out, len, ","); break;
    case 0x37: snprintf(out, len, "."); break;
    case 0x38: snprintf(out, len, "/"); break;
    case 0x4F: snprintf(out, len, "Right"); break;
    case 0x50: snprintf(out, len, "Left"); break;
    case 0x51: snprintf(out, len, "Down"); break;
    case 0x52: snprintf(out, len, "Up"); break;
    case 0x58: snprintf(out, len, "NumEnt"); break;
    default:   snprintf(out, len, "0x%02X", usage); break;
    }
}

void lx_ctrl_cycle_overlay(void)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    if (!c.ovl_enabled || c.ovl_mode == LX_OVL_OFF) {
        c.ovl_enabled = true;
        c.ovl_mode = LX_OVL_XBOX;
        if (c.ovl_opacity == 0) c.ovl_opacity = 50;
    } else if (c.ovl_mode == LX_OVL_XBOX) {
        c.ovl_mode = LX_OVL_RETRO;
    } else if (c.ovl_mode == LX_OVL_RETRO) {
        c.ovl_mode = LX_OVL_KEYBOARD;
    } else {
        c.ovl_enabled = false;
        c.ovl_mode = LX_OVL_OFF;
    }
    lx_ctrl_set(&c, true);
}

void lx_ctrl_step_opacity(void)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    static const uint8_t steps[5] = { 0, 25, 50, 75, 100 };
    int idx = 0;
    for (int i = 0; i < 5; i++) if (c.ovl_opacity == steps[i]) { idx = i; break; }
    c.ovl_opacity = steps[(idx + 1) % 5];
    lx_ctrl_set(&c, true);
}

void lx_ctrl_toggle_overlay_enabled(void)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.ovl_enabled = !c.ovl_enabled;
    if (c.ovl_enabled && c.ovl_mode == LX_OVL_OFF) c.ovl_mode = LX_OVL_RETRO;
    lx_ctrl_set(&c, true);
}

void lx_ctrl_toggle_pad_mode(void)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.pad_mode = (c.pad_mode == LX_PAD_MODE_GAME) ? LX_PAD_MODE_POINTER : LX_PAD_MODE_GAME;
    lx_ctrl_set(&c, true);
}

void lx_input_transform_touch(int w, int h, uint16_t *x, uint16_t *y)
{
    if (!x || !y || w <= 1 || h <= 1) return;
    uint8_t axes;
    taskENTER_CRITICAL(&s_ctrl_mux);
    axes = s_cfg.touch_axes;
    taskEXIT_CRITICAL(&s_ctrl_mux);
    if (!axes) return;
    int tx = *x, ty = *y;
    if (axes & 4) { /* Swap X / Y scaled across aspect */
        int nx = ty * (w - 1) / (h - 1);
        int ny = tx * (h - 1) / (w - 1);
        tx = nx; ty = ny;
    }
    if (axes & 1) tx = (w - 1) - tx;
    if (axes & 2) ty = (h - 1) - ty;
    if (tx < 0) tx = 0;
    if (tx >= w) tx = w - 1;
    if (ty < 0) ty = 0;
    if (ty >= h) ty = h - 1;
    *x = (uint16_t)tx;
    *y = (uint16_t)ty;
}
