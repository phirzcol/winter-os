/*
 * Input manager (ARCHITECTURE §7.5, first cut).
 *
 * Sources (USB HID gamepads/keyboards, board buttons, DevLink injection)
 * feed logical devices: up to PAPP_MAX_PLAYERS gamepads in the standard
 * layout and one merged keyboard. Changes become events in one queue that the
 * running app drains through INPT. HOME (or Select+Start held 1 s) is a system
 * chord and goes to the launcher. Board buttons (BSP) merge into player 1.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "papp_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LX_INPUT_SYS_HOME = 1,      /* HOME pressed, or Select+Start held 1 s */
} lx_input_sys_t;

typedef void (*lx_input_sys_cb_t)(lx_input_sys_t ev);

/* Starts the USB HID host when the board has BSP_CAP_USB_HOST. */
esp_err_t lx_input_init(lx_input_sys_cb_t sys_cb);

/* Consumers */
bool     lx_input_gamepad(int player, papp_gamepad_t *out);
bool     lx_input_key_down(uint16_t usage);
bool     lx_input_keyboard_attached(void);          /* a USB keyboard or the board's own */
uint16_t lx_input_modifiers(void);
bool     lx_input_poll_event(papp_input_event_t *out);
void     lx_input_flush(void);
/* One-line summary of connected devices, for launcher screens. */
void     lx_input_describe(char *buf, size_t len);
/* PAPP_ANALOG_*: 0..65535, -1 if the board has no such input. */
int      lx_input_analog(int ch);
/* INPT v4 */
bool     lx_input_joystick(int player, papp_joystick_t *out);
bool     lx_input_motion(int player, papp_motion_t *out);
bool     lx_input_rumble(int player, uint16_t strong, uint16_t weak, uint32_t ms);  /* false: no motors */
void     lx_input_rumble_stop(void);                /* every motor off, wheels back to the user's settings (app teardown) */
/* INPT v5, force-feedback wheels; false: not one */
bool     lx_input_wheel_range(int player, uint16_t degrees);   /* 0 = the user's */
bool     lx_input_force(int player, int16_t force);
bool     lx_input_spring(int player, int32_t strength);        /* -1 = the user's */
/* INPT v6: movement, wheels and clicks since the last call (then 0 again); false = no mouse */
bool     lx_input_mouse(papp_mouse_t *out);
bool     lx_input_mouse_attached(void);
void     lx_input_mouse_reset(void);                /* a new app run: what came before isn't its */
/* Shared landscape display-space pointer (USB mouse, or S31 tilt). */
bool     lx_input_pointer(int *x, int *y, bool *pressed, bool consume_click);
bool     lx_input_pointer_app_touch(void);          /* mouse acts as touch in apps that don't poll INPT->mouse */
bool     lx_input_pointer_visible_in_app(void);     /* draw software cursor over app surface */
void     lx_input_pointer_app_native(void);         /* app called INPT->mouse(): stop virtual touch */
void     lx_input_pointer_quiet(void);              /* ignore held clicks until released (leaving a menu) */
void     lx_input_pointer_set_force(bool on);       /* HOME menu "Cursor: Always / Auto" */
bool     lx_input_pointer_force(void);
#if CONFIG_IDF_TARGET_ESP32S31
typedef enum {
    LX_TILT_STATUS_OFF = 0,
    LX_TILT_STATUS_PAUSED_USB,
    LX_TILT_STATUS_NO_IMU,
    LX_TILT_STATUS_ACTIVE,
} lx_tilt_status_t;
void             lx_input_tilt_settings(uint8_t *sensitivity, uint8_t *axes);
esp_err_t        lx_input_tilt_set(uint8_t sensitivity, uint8_t axes);
void             lx_input_tilt_recenter(void);
bool             lx_input_tilt_enabled(void);
esp_err_t        lx_input_tilt_set_enabled(bool on);
lx_tilt_status_t lx_input_tilt_status(void);
#endif
/* The user's settings for the player's wheel (gamepads_mine.txt range= / spring=): false = no FFB wheel there */
bool     lx_input_wheel_settings(int player, uint16_t *range, int *spring_pct);
esp_err_t lx_input_wheel_set_settings(int player, uint16_t range, int spring_pct);   /* saved; task with an internal stack */

/* Sources: gamepads */
int  lx_input_pad_attach(const char *name, uint16_t vid, uint16_t pid);   /* -> player or -1 */
void lx_input_pad_update(int player, uint32_t buttons, int16_t lx, int16_t ly, int16_t rx, int16_t ry,
                         uint16_t lt, uint16_t rt);
void lx_input_pad_detach(int player);
/* kind = PAPP_PAD_*. A throttle joins the player of a flight stick that has none: the handle is then
 * player + PAPP_MAX_PLAYERS, used like a player with update / joystick / detach */
int  lx_input_pad_attach_kind(const char *name, uint16_t vid, uint16_t pid, int kind);
void lx_input_pad_set_kind(int player, int kind);    /* it changed (a Wii Remote got a Nunchuk) */
/* INPT v4 views, after lx_input_pad_update: every control (sources that know more than the standard
 * pad), motion sensors */
void lx_input_pad_joystick(int player, const papp_joystick_t *j);
void lx_input_pad_motion(int player, const papp_motion_t *m);
/* Outputs: the source's function sends rumble and lights to the pad. Runs on the "lx_padout" task (internal
 * stack), only for changes, may block on the transport. Set it after attach; NULL before freeing ctx (waits
 * for a send in progress). Setting one gives a short buzz and the player's colour */
typedef struct {
    uint16_t strong, weak;      /* motors 0..65535: heavy (left), light (right) */
    uint8_t  r, g, b;           /* light bar: the player's colour */
    uint8_t  player;            /* 0..3: player LEDs */
    /* force-feedback wheels (lx_input_pad_set_ffb): */
    int16_t  force;             /* steady push, -32768 left .. 32767 right; a rumble adds the shake */
    uint16_t spring;            /* centring spring 0..65535 */
    uint16_t range;             /* degrees lock to lock */
    uint8_t  shake;             /* rumble on a wheel: 0 none, 1 / 2 = push one way / the other (strong, weak: how
                                   hard); the task flips it every LX_PAD_SHAKE_MS */
} lx_pad_out_state_t;
#define LX_PAD_SHAKE_MS 30
#define LX_PAD_RANGE_DEFAULT  900
#define LX_PAD_SPRING_DEFAULT 25    /* percent */
typedef void (*lx_pad_out_fn)(void *ctx, const lx_pad_out_state_t *s);
void lx_input_pad_set_out(int player, lx_pad_out_fn fn, void *ctx);
/* The output function also drives a force-feedback wheel (force, spring, range, shake); after set_out */
void lx_input_pad_set_ffb(int player, bool on);

/* Sources: HID gamepads of other transports (Bluetooth, lx_input_hidpad.c). open attaches a
 * player (NULL: no free slot); desc = the HID report descriptor (parsed here, may be freed after);
 * report = one input report, report id first when the pad uses ids. */
typedef struct lx_hidpad lx_hidpad_t;
lx_hidpad_t *lx_input_hidpad_open(const char *name, uint16_t vid, uint16_t pid, const uint8_t *desc, size_t len);
void         lx_input_hidpad_report(lx_hidpad_t *pad, const uint8_t *report, size_t len);
void         lx_input_hidpad_close(lx_hidpad_t *pad);
/* How to send output reports (rumble, lights) to the pad: data = the report, id first. Called on the
 * lx_padout task. NULL: none any more (call it before the transport's context goes) */
typedef void (*lx_hidpad_send_fn)(void *ctx, const uint8_t *data, size_t len);
void         lx_input_hidpad_set_sender(lx_hidpad_t *pad, lx_hidpad_send_fn fn, void *ctx);
void        *lx_input_hidpad_sender_ctx(lx_hidpad_t *pad);   /* to free it after close */
/* Report timing since the last call (then reset): a stall is a gap of LX_HIDPAD_STALL_US or more */
#define LX_HIDPAD_STALL_US 100000
typedef struct {
    int      player;
    uint32_t reports, ms;       /* reports in the last ms milliseconds */
    uint32_t gap_max_ms;        /* longest gap between two reports */
    uint32_t stalls;
    uint32_t stalls_in_use;     /* stalls within LX_HIDPAD_IN_USE_US of an input change (someone playing) */
    uint32_t idle_ms;           /* since the last report */
    uint32_t still_ms;          /* since the last input change (buttons, or sticks / triggers moved) */
} lx_hidpad_stats_t;
#define LX_HIDPAD_IN_USE_US 2000000
void         lx_input_hidpad_stats(lx_hidpad_t *pad, lx_hidpad_stats_t *out);
uint32_t     lx_input_hidpad_still_ms(lx_hidpad_t *pad);   /* since the last input change; no reset */

/* Button mapping, per pad model (VID:PID), as text on the SD card: your own in
 * /sd/config/gamepads_mine.txt, else the shared /sd/config/gamepads.txt (lx_padmap.c).
 * Bits are PAPP_BTN_ positions. set_map also clears a pre-0.23 copy in NVS (flash):
 * call it from a task with an internal stack, never from an app thread. */
#define LX_INPUT_MAP_BITS 20
int       lx_input_pad_first(void);                 /* first real pad, or -1 */
/* Its picture's name in /sd/config/pads (<name>.png + <name>.txt, tools/make_pad_pictures.py): gamepads.txt's
 * pic=, else by kind and maker ("gamepad" for any other). false = no pad there */
bool      lx_input_pad_picture(int player, char *name, size_t len);
uint32_t  lx_input_pad_raw(int player);             /* buttons before the mapping */
esp_err_t lx_input_pad_set_map(int player, const uint8_t *map);   /* NULL: remove yours (database or default) */
void      lx_input_pad_reload_maps(void);           /* the files changed: apply them to the connected pads */

/* Sources: keyboards (boot report: modifiers + up to 6 usages) */
void lx_input_kbd_attach(void);
void lx_input_kbd_report(uint8_t mods, const uint8_t keys[6]);
void lx_input_kbd_detach(void);

/* Sources: mice. src = the source's slot (0..LX_MOUSE_SOURCES-1, one per device), buttons = bit n held */
#define LX_MOUSE_SOURCES 11                         /* 0..7 USB, 8 Gamepad pointer, 9 S31 tilt, 10 DevLink injection */
void lx_input_mouse_attach(int src);
void lx_input_mouse_report(int src, int dx, int dy, int wheel, int hwheel, uint8_t buttons);
void lx_input_mouse_detach(int src);

/* ── Unified Controls, Virtual Overlays, Gamepad Pointer Mode & Keymap ─── */
typedef enum {
    LX_OVL_OFF = 0,
    LX_OVL_XBOX,        /* Full Xbox-style pad: L-Stick, R-Stick, D-Pad, A/B/X/Y, L1/R1/L2/R2, Sel/Sta */
    LX_OVL_RETRO,       /* Retro SNES/Genesis/PS1 pad: Large D-Pad, A/B/X/Y, L1/R1, Sel/Sta */
    LX_OVL_KEYBOARD,    /* Compact On-Screen QWERTY Keyboard */
    LX_OVL_COUNT,
} lx_overlay_mode_t;

typedef enum {
    LX_PAD_MODE_GAME = 0,     /* Controller goes straight to games */
    LX_PAD_MODE_POINTER = 1,  /* Stick/D-pad moves touch/mouse pointer; A=tap/click, B=back, X=OSK, Y=ovl */
} lx_pad_mode_t;

typedef enum {
    LX_PTR_SRC_LSTICK_DPAD = 0,
    LX_PTR_SRC_LSTICK,
    LX_PTR_SRC_RSTICK,
    LX_PTR_SRC_DPAD,
    LX_PTR_SRC_COUNT,
} lx_ptr_src_t;

#define LX_KEYMAP_SLOTS 14
/* Slot order: UP, DOWN, LEFT, RIGHT, A, B, X, Y, L1, R1, L2, R2, SELECT, START */
typedef struct {
    bool              ovl_enabled;    /* master overlay switch */
    lx_overlay_mode_t ovl_mode;       /* Off / Xbox / Retro / Keyboard */
    uint8_t           ovl_opacity;    /* 0, 25, 50, 75, 100 */
    bool              ovl_pill;       /* show compact top-center mode/hide pill */
    lx_pad_mode_t     pad_mode;       /* Game vs Pointer/Touch mode */
    lx_ptr_src_t      ptr_src;        /* Which stick/dpad moves pointer */
    uint8_t           ptr_speed;      /* 50..200 (default 100) */
    bool              kbd_to_pad;     /* Map USB keyboard -> P1 gamepad for games */
    uint8_t           kbd_preset;     /* 0=Arrows+ZXAS, 1=WASD+JKLUIO, 2=Custom */
    uint8_t           keymap[LX_KEYMAP_SLOTS]; /* USB HID usages */
    uint8_t           touch_axes;     /* bit0=RevX, bit1=RevY, bit2=SwapXY */
} lx_ctrl_cfg_t;

void        lx_ctrl_get(lx_ctrl_cfg_t *out);
esp_err_t   lx_ctrl_set(const lx_ctrl_cfg_t *cfg, bool save_to_sd);
void        lx_ctrl_load(void);
void        lx_ctrl_apply_preset(lx_ctrl_cfg_t *cfg, uint8_t preset);
const char *lx_ctrl_slot_name(int slot);
uint32_t    lx_ctrl_slot_btn(int slot);
void        lx_ctrl_key_name(uint8_t usage, char *out, size_t len);
void        lx_ctrl_set_typing(bool typing);
const char *lx_ctrl_ovl_mode_name(lx_overlay_mode_t m);
const char *lx_ctrl_ptr_src_name(lx_ptr_src_t s);

void lx_ctrl_cycle_overlay(void);
void lx_ctrl_step_opacity(void);
void lx_ctrl_toggle_overlay_enabled(void);
void lx_ctrl_toggle_pad_mode(void);

/* Virtual touch overlay -> Player 1 gamepad & virtual keyboard */
void lx_input_vpad_update(uint32_t buttons, int16_t lx, int16_t ly, int16_t rx, int16_t ry,
                          uint16_t lt, uint16_t rt);
void lx_input_vkbd_key(uint8_t usage, uint8_t mods, bool down);
void lx_input_transform_touch(int w, int h, uint16_t *x, uint16_t *y);

/* USB host diagnostics & hub mode for Controls panel */
bool      lx_input_usb_dock_blocking(void);
bool      lx_input_usb_fs_forced(void);
esp_err_t lx_input_usb_set_fs_forced(bool on);

/* DevLink injection: press for hold_ms, then release */
void lx_input_inject_buttons(int player, uint32_t buttons, uint32_t hold_ms);
void lx_input_inject_key(uint16_t usage, uint16_t mods, uint32_t hold_ms);
/* Movement now; buttons held for hold_ms. The injected mouse counts as attached for 10 s after it */
void lx_input_inject_mouse(int dx, int dy, int wheel, uint8_t buttons, uint32_t hold_ms);

#ifdef __cplusplus
}
#endif
