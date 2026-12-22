/*
 * Launcher Control Panel — "Controls" Tabbed Screen
 *
 * 4 High-Contrast, Color-Blind Safe Tabs:
 *   1. Overlay    — Master On/Off, Layout (Off / Xbox / Retro / Keyboard),
 *                   Visibility (0 / 25 / 50 / 75 / 100%), Corner Mode Pill
 *   2. Gamepad    — Game Mode vs Pointer/Touch Mode, Pointer Stick/D-Pad Source,
 *                   Speed, USB Hub Full-Speed toggle, Disable USB-Dock, Map Physical Pad
 *   3. Keyboard   — Keyboard->Gamepad On/Off, Presets (Arrows+ZXAS / WASD+JKLUIO),
 *                   Interactive per-button key remapper for all 14 actions
 *   4. Touch/Tilt — Touch axis orientation (RevX / RevY / SwapXY), Cursor Always/Auto,
 *                   plus S31 QMI8658 Tilt controls on ESP32-S31
 */
#include "controls_ui.h"
#include "lx_input.h"
#include "bsp.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "esp_log.h"

#define C_BG_TOP    lv_color_hex(0x0B1528)
#define C_BG_BOT    lv_color_hex(0x071020)
#define C_PANEL     lv_color_hex(0x13223A)
#define C_BTN       lv_color_hex(0x213A5E)
#define C_ACTIVE    lv_color_hex(0x00A8E8)
#define C_GOOD      lv_color_hex(0x28A745)
#define C_WARN      lv_color_hex(0xC97A10)
#define C_TEXT      lv_color_hex(0xF0F6FC)
#define C_DIM       lv_color_hex(0x9BB0C8)
#define C_DARK_TXT  lv_color_hex(0x08121E)
#define C_ACCENT    lv_color_hex(0x47D1FF)

static int s_sw = 800, s_sh = 480;
static void (*s_cb_back)(void);
static void (*s_cb_map_pad)(void);
static void (*s_cb_focus_clear)(void);
static void (*s_cb_focus_add)(lv_obj_t *);
static void (*s_cb_focus_set)(lv_obj_t *);

static lv_obj_t *s_scr;
static lv_obj_t *s_back_btn;
static lv_obj_t *s_tab_btns[4];
static lv_obj_t *s_panes[4];
static int       s_cur_tab = 0;

/* Tab 0: Overlay */
static lv_obj_t *s_ovl_en_btn, *s_ovl_en_lbl;
static lv_obj_t *s_ovl_mode_btns[4];
static lv_obj_t *s_ovl_vis_btns[5];
static lv_obj_t *s_ovl_pill_btn, *s_ovl_pill_lbl;
static lv_obj_t *s_ovl_summary;

/* Tab 1: Gamepad */
static lv_obj_t *s_pm_game_btn, *s_pm_ptr_btn;
static lv_obj_t *s_psrc_btns[4];
static lv_obj_t *s_pspd_dec, *s_pspd_inc, *s_pspd_lbl;
static lv_obj_t *s_map_phys_btn;
static lv_obj_t *s_usbfs_btn, *s_usbfs_lbl;
static lv_obj_t *s_undock_btn;
static lv_obj_t *s_dev_lbl;

/* Tab 2: Keyboard */
static lv_obj_t *s_kbd_en_btn, *s_kbd_en_lbl;
static lv_obj_t *s_kbd_p0_btn, *s_kbd_p1_btn;
static lv_obj_t *s_kbd_slot_btns[LX_KEYMAP_SLOTS];
static lv_obj_t *s_kbd_slot_lbls[LX_KEYMAP_SLOTS];
static lv_obj_t *s_kbd_hint_lbl;
static int       s_capture_slot = -1;

/* Tab 3: Touch / Tilt */
static lv_obj_t *s_tax_btns[4];
static lv_obj_t *s_tax_lbls[4];
static lv_obj_t *s_cur_btn, *s_cur_lbl;
#if CONFIG_IDF_TARGET_ESP32S31
static lv_obj_t *s_s31_tilt_lbl;
static lv_obj_t *s_s31_btns[7];
static lv_obj_t *s_s31_en_lbl;
#endif

static void style_focus(lv_obj_t *o)
{
    lv_obj_set_style_outline_width(o, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(o, C_ACCENT, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(o, 3, LV_STATE_FOCUSED);
}

static lv_obj_t *mk_btn(lv_obj_t *parent, int x, int y, int w, int h, const char *txt,
                        const lv_font_t *font, lv_event_cb_t cb, void *ud, lv_obj_t **out_lbl)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, C_BTN, 0);
    lv_obj_set_style_radius(b, 8, 0);
    style_focus(b);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, C_TEXT, 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    if (out_lbl) *out_lbl = l;
    return b;
}

static void set_btn_active(lv_obj_t *b, bool active)
{
    if (!b) return;
    lv_obj_set_style_bg_color(b, active ? C_ACTIVE : C_BTN, 0);
    lv_obj_set_style_border_width(b, active ? 2 : 1, 0);
    lv_obj_set_style_border_color(b, active ? C_TEXT : lv_color_hex(0x3B5374), 0);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (l) lv_obj_set_style_text_color(l, active ? C_DARK_TXT : C_TEXT, 0);
}

static void rebuild_focus(void)
{
    if (!s_cb_focus_clear) return;
    s_cb_focus_clear();
    s_cb_focus_add(s_back_btn);
    for (int i = 0; i < 4; i++) s_cb_focus_add(s_tab_btns[i]);

    if (s_cur_tab == 0) {
        s_cb_focus_add(s_ovl_en_btn);
        for (int i = 0; i < 4; i++) s_cb_focus_add(s_ovl_mode_btns[i]);
        for (int i = 0; i < 5; i++) s_cb_focus_add(s_ovl_vis_btns[i]);
        s_cb_focus_add(s_ovl_pill_btn);
    } else if (s_cur_tab == 1) {
        s_cb_focus_add(s_pm_game_btn);
        s_cb_focus_add(s_pm_ptr_btn);
        for (int i = 0; i < 4; i++) s_cb_focus_add(s_psrc_btns[i]);
        s_cb_focus_add(s_pspd_dec);
        s_cb_focus_add(s_pspd_inc);
        s_cb_focus_add(s_map_phys_btn);
        if (s_usbfs_btn) s_cb_focus_add(s_usbfs_btn);
        if (s_undock_btn && !lv_obj_has_flag(s_undock_btn, LV_OBJ_FLAG_HIDDEN))
            s_cb_focus_add(s_undock_btn);
    } else if (s_cur_tab == 2) {
        s_cb_focus_add(s_kbd_en_btn);
        s_cb_focus_add(s_kbd_p0_btn);
        s_cb_focus_add(s_kbd_p1_btn);
        for (int i = 0; i < LX_KEYMAP_SLOTS; i++) s_cb_focus_add(s_kbd_slot_btns[i]);
    } else {
        for (int i = 0; i < 4; i++) s_cb_focus_add(s_tax_btns[i]);
        s_cb_focus_add(s_cur_btn);
#if CONFIG_IDF_TARGET_ESP32S31
        for (int i = 0; i < 7; i++) s_cb_focus_add(s_s31_btns[i]);
#endif
    }
    s_cb_focus_set(s_tab_btns[s_cur_tab]);
}

static void refresh_all(void)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);

    for (int i = 0; i < 4; i++) {
        set_btn_active(s_tab_btns[i], i == s_cur_tab);
        if (i == s_cur_tab) lv_obj_remove_flag(s_panes[i], LV_OBJ_FLAG_HIDDEN);
        else                lv_obj_add_flag(s_panes[i], LV_OBJ_FLAG_HIDDEN);
    }

    /* Tab 0: Overlay */
    lv_label_set_text(s_ovl_en_lbl, c.ovl_enabled ? "Overlay: ON" : "Overlay: OFF");
    set_btn_active(s_ovl_en_btn, c.ovl_enabled);
    for (int i = 0; i < 4; i++) set_btn_active(s_ovl_mode_btns[i], (int)c.ovl_mode == i);
    static const uint8_t vis[5] = { 0, 25, 50, 75, 100 };
    for (int i = 0; i < 5; i++) set_btn_active(s_ovl_vis_btns[i], c.ovl_opacity == vis[i]);
    lv_label_set_text(s_ovl_pill_lbl, c.ovl_pill ? "Quick Pill: ON" : "Quick Pill: OFF");
    set_btn_active(s_ovl_pill_btn, c.ovl_pill);
    lv_label_set_text_fmt(s_ovl_summary,
        "Active: %s  |  Layout: %s  |  Visibility: %u%%  (0%% hides UI in immersive games; HOME -> Controls adjusts live)",
        c.ovl_enabled ? "ON" : "OFF", lx_ctrl_ovl_mode_name(c.ovl_mode), (unsigned)c.ovl_opacity);

    /* Tab 1: Gamepad */
    set_btn_active(s_pm_game_btn, c.pad_mode == LX_PAD_MODE_GAME);
    set_btn_active(s_pm_ptr_btn,  c.pad_mode == LX_PAD_MODE_POINTER);
    for (int i = 0; i < 4; i++) set_btn_active(s_psrc_btns[i], (int)c.ptr_src == i);
    lv_label_set_text_fmt(s_pspd_lbl, "Pointer Speed: %u%%", (unsigned)c.ptr_speed);
    if (s_usbfs_btn && s_usbfs_lbl) {
        bool fs = lx_input_usb_fs_forced();
        lv_label_set_text(s_usbfs_lbl, fs ? "USB Hub FS: ON" : "USB Hub FS: AUTO");
        set_btn_active(s_usbfs_btn, fs);
    }
    if (s_undock_btn) {
        if (lx_input_usb_dock_blocking()) lv_obj_remove_flag(s_undock_btn, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_undock_btn, LV_OBJ_FLAG_HIDDEN);
    }
    char devs[192] = "";
    lx_input_describe(devs, sizeof(devs));
    if (lx_input_usb_dock_blocking()) {
        lv_label_set_text(s_dev_lbl, "USB-Dock mode is blocking USB Host! Tap 'Disable USB-Dock' & reboot.");
    } else {
        lv_label_set_text_fmt(s_dev_lbl, "Connected: %s", devs[0] ? devs : "None (plug hub / pad / keyboard)");
    }

    /* Tab 2: Keyboard */
    lv_label_set_text(s_kbd_en_lbl, c.kbd_to_pad ? "Kbd -> Gamepad: ON" : "Kbd -> Gamepad: OFF");
    set_btn_active(s_kbd_en_btn, c.kbd_to_pad);
    set_btn_active(s_kbd_p0_btn, c.kbd_preset == 0);
    set_btn_active(s_kbd_p1_btn, c.kbd_preset == 1);
    for (int i = 0; i < LX_KEYMAP_SLOTS; i++) {
        char kn[16];
        lx_ctrl_key_name(c.keymap[i], kn, sizeof(kn));
        if (s_capture_slot == i) {
            lv_label_set_text_fmt(s_kbd_slot_lbls[i], "%s: [PRESS KEY]", lx_ctrl_slot_name(i));
            set_btn_active(s_kbd_slot_btns[i], true);
        } else {
            lv_label_set_text_fmt(s_kbd_slot_lbls[i], "%s: %s", lx_ctrl_slot_name(i), kn);
            set_btn_active(s_kbd_slot_btns[i], false);
        }
    }
    if (s_capture_slot >= 0) {
        lv_label_set_text_fmt(s_kbd_hint_lbl,
            "Press a USB keyboard key for %s (or Esc to cancel)...", lx_ctrl_slot_name(s_capture_slot));
    } else {
        lv_label_set_text(s_kbd_hint_lbl,
            "Tap any button below, then press a USB keyboard key to remap it for games.");
    }

    /* Tab 3: Touch / Tilt */
    lv_label_set_text(s_tax_lbls[0], (c.touch_axes & 1) ? "Touch Rev X: ON" : "Touch Rev X: OFF");
    lv_label_set_text(s_tax_lbls[1], (c.touch_axes & 2) ? "Touch Rev Y: ON" : "Touch Rev Y: OFF");
    lv_label_set_text(s_tax_lbls[2], (c.touch_axes & 4) ? "Touch Swap XY: ON" : "Touch Swap XY: OFF");
    set_btn_active(s_tax_btns[0], (c.touch_axes & 1) != 0);
    set_btn_active(s_tax_btns[1], (c.touch_axes & 2) != 0);
    set_btn_active(s_tax_btns[2], (c.touch_axes & 4) != 0);
    bool cur_on = lx_input_pointer_force();
    lv_label_set_text(s_cur_lbl, cur_on ? "App Cursor: ALWAYS" : "App Cursor: AUTO");
    set_btn_active(s_cur_btn, cur_on);

#if CONFIG_IDF_TARGET_ESP32S31
    uint8_t tsens = 50, taxes = 0;
    lx_input_tilt_settings(&tsens, &taxes);
    bool ten = lx_input_tilt_enabled();
    lx_tilt_status_t tst = lx_input_tilt_status();
    const char *tsn = tst == LX_TILT_STATUS_ACTIVE ? "Active" :
                      tst == LX_TILT_STATUS_PAUSED_USB ? "Paused (USB/Pad)" :
                      tst == LX_TILT_STATUS_NO_IMU ? "No IMU" : "Off";
    lv_label_set_text_fmt(s_s31_tilt_lbl, "S31 Tilt: %s | Sens %u%% | RevX:%s RevY:%s Swap:%s",
                          tsn, (unsigned)tsens,
                          (taxes & 1) ? "ON" : "OFF", (taxes & 2) ? "ON" : "OFF", (taxes & 4) ? "ON" : "OFF");
    lv_label_set_text(s_s31_en_lbl, ten ? "Tilt: ON" : "Tilt: OFF");
    set_btn_active(s_s31_btns[0], ten);
#endif
}

/* ── Event Callbacks ────────────────────────────────────────────────────── */

static void on_back_click(lv_event_t *e)
{
    (void)e;
    s_capture_slot = -1;
    lx_ctrl_set_typing(false);
    if (s_cb_back) s_cb_back();
}

static void on_tab_click(lv_event_t *e)
{
    s_capture_slot = -1;
    lx_ctrl_set_typing(false);
    s_cur_tab = (int)(intptr_t)lv_event_get_user_data(e);
    refresh_all();
    rebuild_focus();
}

static void on_ovl_toggle(lv_event_t *e)
{
    (void)e;
    lx_ctrl_toggle_overlay_enabled();
    refresh_all();
}

static void on_ovl_mode(lv_event_t *e)
{
    int m = (int)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.ovl_mode = (lx_overlay_mode_t)m;
    c.ovl_enabled = (m != LX_OVL_OFF);
    if (c.ovl_enabled && c.ovl_opacity == 0) c.ovl_opacity = 50;
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_ovl_vis(lv_event_t *e)
{
    uint8_t v = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.ovl_opacity = v;
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_ovl_pill(lv_event_t *e)
{
    (void)e;
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.ovl_pill = !c.ovl_pill;
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_pad_mode(lv_event_t *e)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.pad_mode = (lx_pad_mode_t)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_ptr_src(lv_event_t *e)
{
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.ptr_src = (lx_ptr_src_t)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_ptr_speed(lv_event_t *e)
{
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    int v = (int)c.ptr_speed + delta;
    if (v < 50) v = 50;
    if (v > 200) v = 200;
    c.ptr_speed = (uint8_t)v;
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_map_phys(lv_event_t *e)
{
    (void)e;
    if (s_cb_map_pad) s_cb_map_pad();
}

static void on_usbfs(lv_event_t *e)
{
    (void)e;
    lx_input_usb_set_fs_forced(!lx_input_usb_fs_forced());
    refresh_all();
}

static void on_undock(lv_event_t *e)
{
    (void)e;
    FILE *f = fopen("/sd/config/usb_dock.txt", "w");
    if (f) {
        fputs("enabled=0\nwifi_off=0\nauto_wifi=1\nrhport=1\nbacklight=60\n", f);
        fclose(f);
    }
    lv_label_set_text(s_dev_lbl, "USB-Dock disabled in /sd/config/usb_dock.txt — reboot board to enable USB Host.");
}

static void on_kbd_toggle(lv_event_t *e)
{
    (void)e;
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    c.kbd_to_pad = !c.kbd_to_pad;
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_kbd_preset(lv_event_t *e)
{
    uint8_t p = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    lx_ctrl_apply_preset(&c, p);
    lx_ctrl_set(&c, true);
    s_capture_slot = -1;
    lx_ctrl_set_typing(false);
    refresh_all();
}

static void on_kbd_slot(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_capture_slot == slot) {
        s_capture_slot = -1;
        lx_ctrl_set_typing(false);
    } else {
        s_capture_slot = slot;
        lx_ctrl_set_typing(true);
    }
    refresh_all();
}

static void on_touch_axis(lv_event_t *e)
{
    int act = (int)(intptr_t)lv_event_get_user_data(e);
    lx_ctrl_cfg_t c;
    lx_ctrl_get(&c);
    if (act == 3) c.touch_axes = 0;
    else c.touch_axes ^= (uint8_t)(1u << act);
    lx_ctrl_set(&c, true);
    refresh_all();
}

static void on_cursor_force(lv_event_t *e)
{
    (void)e;
    bool next = !lx_input_pointer_force();
    lx_input_pointer_set_force(next);
    if (next) {
        FILE *f = fopen("/sd/config/show_cursor.txt", "w");
        if (f) { fputs("1\n", f); fclose(f); }
    } else {
        unlink("/sd/config/show_cursor.txt");
    }
    refresh_all();
}

#if CONFIG_IDF_TARGET_ESP32S31
static void on_s31_tilt(lv_event_t *e)
{
    int a = (int)(intptr_t)lv_event_get_user_data(e);
    if (a == 0) lx_input_tilt_set_enabled(!lx_input_tilt_enabled());
    else if (a == 1) lx_input_tilt_recenter();
    else {
        uint8_t sens = 50, axes = 0;
        lx_input_tilt_settings(&sens, &axes);
        if (a == 2 && sens > 10) sens = sens < 20 ? 10 : sens - 10;
        if (a == 3 && sens < 100) sens = sens > 90 ? 100 : sens + 10;
        if (a >= 4) axes ^= (uint8_t)(1u << (a - 4));
        lx_input_tilt_set(sens, axes);
    }
    refresh_all();
}
#endif

/* ── Build Screen ───────────────────────────────────────────────────────── */

void controls_ui_build(int sw, int sh,
                       void (*on_back)(void),
                       void (*on_map_pad)(void),
                       void (*on_focus_clear)(void),
                       void (*on_focus_add)(lv_obj_t *),
                       void (*on_focus_set)(lv_obj_t *))
{
    s_sw = sw; s_sh = sh;
    s_cb_back = on_back;
    s_cb_map_pad = on_map_pad;
    s_cb_focus_clear = on_focus_clear;
    s_cb_focus_add = on_focus_add;
    s_cb_focus_set = on_focus_set;

    const bool wide = (sw >= 1000);
    const lv_font_t *f_btn = wide ? &lv_font_montserrat_20 : &lv_font_montserrat_16;
    const lv_font_t *f_sm  = wide ? &lv_font_montserrat_16 : &lv_font_montserrat_14;

    s_scr = lv_obj_create(NULL);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_scr, C_BG_TOP, 0);
    lv_obj_set_style_bg_grad_color(s_scr, C_BG_BOT, 0);
    lv_obj_set_style_bg_grad_dir(s_scr, LV_GRAD_DIR_VER, 0);

    /* Top Header + Back + 4 Tabs */
    s_back_btn = mk_btn(s_scr, 16, 12, 54, 46, LV_SYMBOL_LEFT, &lv_font_montserrat_24, on_back_click, NULL, NULL);

    lv_obj_t *title = lv_label_create(s_scr);
    lv_label_set_text(title, "Controls");
    lv_obj_set_style_text_font(title, wide ? &lv_font_montserrat_28 : &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(title, C_TEXT, 0);
    lv_obj_set_pos(title, 82, 18);

    static const char *const k_tabs[4] = { "Overlay", "Gamepad", "Keyboard", "Touch / Tilt" };
    int tx0 = wide ? 240 : 210;
    int tw = (sw - tx0 - 16 - 30) / 4;
    for (int i = 0; i < 4; i++) {
        s_tab_btns[i] = mk_btn(s_scr, tx0 + i * (tw + 10), 12, tw, 46, k_tabs[i], f_btn,
                               on_tab_click, (void *)(intptr_t)i, NULL);
    }

    int py = 70, pw = sw - 32, ph = sh - py - 14;
    for (int i = 0; i < 4; i++) {
        lv_obj_t *p = s_panes[i] = lv_obj_create(s_scr);
        lv_obj_set_pos(p, 16, py);
        lv_obj_set_size(p, pw, ph);
        lv_obj_set_style_bg_color(p, C_PANEL, 0);
        lv_obj_set_style_border_color(p, lv_color_hex(0x2E476A), 0);
        lv_obj_set_style_border_width(p, 1, 0);
        lv_obj_set_style_radius(p, 12, 0);
        lv_obj_set_style_pad_all(p, 0, 0);
        lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    }

    int in_w = pw - 32;

    /* ── TAB 0: OVERLAY ── */
    {
        lv_obj_t *p = s_panes[0];
        lv_obj_t *h1 = lv_label_create(p);
        lv_label_set_text(h1, "On-Screen Touch Overlay (works in games, emulators & apps)");
        lv_obj_set_style_text_font(h1, f_btn, 0);
        lv_obj_set_style_text_color(h1, C_ACCENT, 0);
        lv_obj_set_pos(h1, 16, 14);

        s_ovl_en_btn = mk_btn(p, 16, 52, 220, 50, "Overlay: OFF", f_btn, on_ovl_toggle, NULL, &s_ovl_en_lbl);
        s_ovl_pill_btn = mk_btn(p, 250, 52, 220, 50, "Quick Pill: ON", f_btn, on_ovl_pill, NULL, &s_ovl_pill_lbl);

        lv_obj_t *h2 = lv_label_create(p);
        lv_label_set_text(h2, "Overlay Layout:");
        lv_obj_set_style_text_font(h2, f_sm, 0);
        lv_obj_set_style_text_color(h2, C_DIM, 0);
        lv_obj_set_pos(h2, 16, 118);

        static const char *const k_modes[4] = { "Off", "Xbox Pad", "Retro Pad", "Keyboard" };
        int mw = (in_w - 30) / 4;
        for (int i = 0; i < 4; i++) {
            s_ovl_mode_btns[i] = mk_btn(p, 16 + i * (mw + 10), 146, mw, 52, k_modes[i], f_btn,
                                        on_ovl_mode, (void *)(intptr_t)i, NULL);
        }

        lv_obj_t *h3 = lv_label_create(p);
        lv_label_set_text(h3, "Overlay Visibility (0% hides UI for full-screen immersion):");
        lv_obj_set_style_text_font(h3, f_sm, 0);
        lv_obj_set_style_text_color(h3, C_DIM, 0);
        lv_obj_set_pos(h3, 16, 214);

        static const uint8_t vis[5] = { 0, 25, 50, 75, 100 };
        static const char *const k_vis[5] = { "0% (Hide)", "25%", "50%", "75%", "100%" };
        int vw = (in_w - 40) / 5;
        for (int i = 0; i < 5; i++) {
            s_ovl_vis_btns[i] = mk_btn(p, 16 + i * (vw + 10), 242, vw, 52, k_vis[i], f_btn,
                                       on_ovl_vis, (void *)(intptr_t)vis[i], NULL);
        }

        s_ovl_summary = lv_label_create(p);
        lv_obj_set_style_text_font(s_ovl_summary, f_sm, 0);
        lv_obj_set_style_text_color(s_ovl_summary, C_TEXT, 0);
        lv_obj_set_width(s_ovl_summary, in_w);
        lv_label_set_long_mode(s_ovl_summary, LV_LABEL_LONG_WRAP);
        lv_obj_set_pos(s_ovl_summary, 16, 314);
    }

    /* ── TAB 1: GAMEPAD ── */
    {
        lv_obj_t *p = s_panes[1];
        lv_obj_t *h1 = lv_label_create(p);
        lv_label_set_text(h1, "Gamepad Mode (Select+R1 toggles anytime; Pointer Mode: A=Tap, B=Back, X=Keys, Y=Overlay)");
        lv_obj_set_style_text_font(h1, f_sm, 0);
        lv_obj_set_style_text_color(h1, C_ACCENT, 0);
        lv_obj_set_width(h1, in_w);
        lv_obj_set_pos(h1, 16, 12);

        int hw = (in_w - 14) / 2;
        s_pm_game_btn = mk_btn(p, 16, 48, hw, 50, "Game Mode (Pads -> Games)", f_btn,
                               on_pad_mode, (void *)(intptr_t)LX_PAD_MODE_GAME, NULL);
        s_pm_ptr_btn  = mk_btn(p, 16 + hw + 14, 48, hw, 50, "Pointer / Touch Mode (Pads -> Screen)", f_btn,
                               on_pad_mode, (void *)(intptr_t)LX_PAD_MODE_POINTER, NULL);

        lv_obj_t *h2 = lv_label_create(p);
        lv_label_set_text(h2, "Pointer Movement Input:");
        lv_obj_set_style_text_font(h2, f_sm, 0);
        lv_obj_set_style_text_color(h2, C_DIM, 0);
        lv_obj_set_pos(h2, 16, 112);

        static const char *const k_src[4] = { "L-Stick + D-Pad", "Left Stick", "Right Stick", "D-Pad Only" };
        int sw4 = (in_w - 30) / 4;
        for (int i = 0; i < 4; i++) {
            s_psrc_btns[i] = mk_btn(p, 16 + i * (sw4 + 10), 138, sw4, 48, k_src[i], f_sm,
                                    on_ptr_src, (void *)(intptr_t)i, NULL);
        }

        s_pspd_dec = mk_btn(p, 16, 202, 74, 46, " - ", f_btn, on_ptr_speed, (void *)(intptr_t)-25, NULL);
        s_pspd_lbl = lv_label_create(p);
        lv_obj_set_style_text_font(s_pspd_lbl, f_btn, 0);
        lv_obj_set_style_text_color(s_pspd_lbl, C_TEXT, 0);
        lv_obj_set_pos(s_pspd_lbl, 102, 214);
        s_pspd_inc = mk_btn(p, 304, 202, 74, 46, " + ", f_btn, on_ptr_speed, (void *)(intptr_t)25, NULL);

        s_map_phys_btn = mk_btn(p, 394, 202, 240, 46, "Map Physical Pad", f_btn, on_map_phys, NULL, NULL);
        s_usbfs_btn = mk_btn(p, 16, 262, 220, 46, "USB Hub FS: AUTO", f_sm, on_usbfs, NULL, &s_usbfs_lbl);
        s_undock_btn = mk_btn(p, 250, 262, 240, 46, "Disable USB-Dock", f_sm, on_undock, NULL, NULL);
        lv_obj_set_style_bg_color(s_undock_btn, C_WARN, 0);

        s_dev_lbl = lv_label_create(p);
        lv_obj_set_style_text_font(s_dev_lbl, f_sm, 0);
        lv_obj_set_style_text_color(s_dev_lbl, C_TEXT, 0);
        lv_obj_set_width(s_dev_lbl, in_w);
        lv_label_set_long_mode(s_dev_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_pos(s_dev_lbl, 16, 322);
    }

    /* ── TAB 2: KEYBOARD ── */
    {
        lv_obj_t *p = s_panes[2];
        int rw = (in_w - 20) / 3;
        s_kbd_en_btn = mk_btn(p, 16, 12, rw, 44, "Kbd -> Gamepad: ON", f_sm, on_kbd_toggle, NULL, &s_kbd_en_lbl);
        s_kbd_p0_btn = mk_btn(p, 16 + rw + 10, 12, rw, 44, "Preset: Arrows+ZXAS", f_sm, on_kbd_preset, (void *)0, NULL);
        s_kbd_p1_btn = mk_btn(p, 16 + (rw + 10) * 2, 12, rw, 44, "Preset: WASD+JKLUIO", f_sm, on_kbd_preset, (void *)1, NULL);

        s_kbd_hint_lbl = lv_label_create(p);
        lv_obj_set_style_text_font(s_kbd_hint_lbl, f_sm, 0);
        lv_obj_set_style_text_color(s_kbd_hint_lbl, C_ACCENT, 0);
        lv_obj_set_pos(s_kbd_hint_lbl, 16, 64);

        /* 14 keymap buttons in 4 cols x 4 rows (compact enough for 800x480!) */
        int cols = 4;
        int kw = (in_w - (cols - 1) * 8) / cols;
        int kh = wide ? 52 : 42;
        int kg = wide ? 10 : 7;
        for (int i = 0; i < LX_KEYMAP_SLOTS; i++) {
            int col = i % cols, row = i / cols;
            s_kbd_slot_btns[i] = mk_btn(p, 16 + col * (kw + 8), 94 + row * (kh + kg), kw, kh,
                                        "", f_sm, on_kbd_slot, (void *)(intptr_t)i, &s_kbd_slot_lbls[i]);
        }
    }

    /* ── TAB 3: TOUCH / TILT ── */
    {
        lv_obj_t *p = s_panes[3];
        lv_obj_t *h1 = lv_label_create(p);
        lv_label_set_text(h1, "Touch Screen Orientation & App Cursor");
        lv_obj_set_style_text_font(h1, f_btn, 0);
        lv_obj_set_style_text_color(h1, C_ACCENT, 0);
        lv_obj_set_pos(h1, 16, 14);

        static const char *const k_tax[4] = { "Touch Rev X: OFF", "Touch Rev Y: OFF", "Touch Swap XY: OFF", "Reset Touch" };
        int tw4 = (in_w - 30) / 4;
        for (int i = 0; i < 4; i++) {
            s_tax_btns[i] = mk_btn(p, 16 + i * (tw4 + 10), 50, tw4, 48, k_tax[i], f_sm,
                                   on_touch_axis, (void *)(intptr_t)i, &s_tax_lbls[i]);
        }
        s_cur_btn = mk_btn(p, 16, 112, 240, 48, "App Cursor: AUTO", f_btn, on_cursor_force, NULL, &s_cur_lbl);

#if CONFIG_IDF_TARGET_ESP32S31
        s_s31_tilt_lbl = lv_label_create(p);
        lv_obj_set_style_text_font(s_s31_tilt_lbl, f_sm, 0);
        lv_obj_set_style_text_color(s_s31_tilt_lbl, C_TEXT, 0);
        lv_obj_set_pos(s_s31_tilt_lbl, 16, 178);

        static const char *const k_s31[7] = { "Tilt: ON", "Center", "Slower", "Faster", "Tilt Rev X", "Tilt Rev Y", "Tilt Swap XY" };
        for (int i = 0; i < 7; i++) {
            int col = i % 4, row = i / 4;
            lv_obj_t *lbl = NULL;
            s_s31_btns[i] = mk_btn(p, 16 + col * (tw4 + 10), 210 + row * 58, tw4, 48, k_s31[i], f_sm,
                                   on_s31_tilt, (void *)(intptr_t)i, &lbl);
            if (i == 0) s_s31_en_lbl = lbl;
        }
#else
        lv_obj_t *note = lv_label_create(p);
        lv_label_set_text(note, "Tip: Use Touch Rev X / Rev Y / Swap XY if your touch panel is rotated.\n"
                                "On 4.3\" ESP32-S31, QMI8658 Tilt controls also appear here.");
        lv_obj_set_style_text_font(note, f_sm, 0);
        lv_obj_set_style_text_color(note, C_DIM, 0);
        lv_obj_set_pos(note, 16, 180);
#endif
    }

    refresh_all();
}

void controls_ui_open(void)
{
    s_capture_slot = -1;
    lx_ctrl_set_typing(false);
    refresh_all();
    lv_screen_load(s_scr);
    rebuild_focus();
}

bool controls_ui_is_active(void)
{
    return s_scr && lv_screen_active() == s_scr;
}

bool controls_ui_is_capturing_key(void)
{
    return controls_ui_is_active() && s_capture_slot >= 0;
}

bool controls_ui_handle_key(uint16_t usage)
{
    if (!controls_ui_is_capturing_key()) return false;
    if (usage == 0x29) { /* Esc cancels capture */
        s_capture_slot = -1;
        lx_ctrl_set_typing(false);
        refresh_all();
        return true;
    }
    if (usage > 0 && usage <= 255) {
        lx_ctrl_cfg_t c;
        lx_ctrl_get(&c);
        c.keymap[s_capture_slot] = (uint8_t)usage;
        c.kbd_preset = 2; /* Custom */
        lx_ctrl_set(&c, true);
        s_capture_slot = -1;
        lx_ctrl_set_typing(false);
        refresh_all();
        return true;
    }
    return false;
}

void controls_ui_tick(void)
{
    if (!controls_ui_is_active()) return;
    if (s_cur_tab == 1 && s_dev_lbl) {
        char devs[192] = "";
        lx_input_describe(devs, sizeof(devs));
        if (!lx_input_usb_dock_blocking()) {
            lv_label_set_text_fmt(s_dev_lbl, "Connected: %s", devs[0] ? devs : "None (plug hub / pad / keyboard)");
        }
    }
}
