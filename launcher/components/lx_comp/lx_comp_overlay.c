/*
 * Compositor-level On-Screen Touch Overlays (Xbox Pad, Retro Pad, Keyboard).
 *
 * Features:
 *   - Alpha-blended directly onto the panel framebuffer at 0/25/50/75/100% opacity
 *   - Rotation-aware (works cleanly on 5" P4 rot=90, 7" P4 rot=0, 4.3" S31 rot=0)
 *   - Multi-touch hit-testing (simultaneous D-Pad/sticks + face/shoulder buttons)
 *   - Works over EVERY .papp app & emulator without modifying any app
 *   - Top-center quick pill ([MODE] / [VIS%]) for instant mode & opacity switching
 */
#include "lx_comp.h"
#include "lx_gfx.h"
#include "lx_input.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_cache.h"
#include "esp_timer.h"

#define CACHE_ALIGN 128

typedef struct {
    int16_t  x, y, w, h;
    uint32_t btn;       /* PAPP_BTN_* for gamepad widgets, 0 for special */
    uint8_t  key;       /* HID usage for keyboard keys */
    uint8_t  special;   /* 1=SHIFT, 2=MODE_PILL, 3=VIS_PILL, 4=HIDE_PILL */
    const char *label;
} ovl_btn_t;

typedef struct {
    int16_t cx, cy, r;
    bool    is_right;
    bool    active;
    int16_t kx, ky;     /* current knob offset */
} ovl_stick_t;

typedef struct {
    int16_t cx, cy, r;  /* circular D-pad center & outer radius */
    bool    present;
} ovl_dpad_t;

#define MAX_OVL_BTNS 48

static ovl_btn_t   s_btns[MAX_OVL_BTNS];
static int         s_nbtns;
static ovl_dpad_t  s_dpad;
static ovl_stick_t s_lstick, s_rstick;
static int         s_built_w, s_built_h;
static int         s_built_mode = -1;
static bool        s_built_pill = false;

static uint32_t    s_pressed_mask;
static uint8_t     s_vkbd_held;
static bool        s_vkbd_shift;
static int64_t     s_last_pill_us;
static int64_t     s_last_touch_poll_us;
static bool        s_any_vpad_sent;

static inline uint16_t blend565(uint16_t dst, uint16_t src, uint8_t a)
{
    if (a >= 250) return src;
    if (a <= 4)   return dst;
    uint32_t a5 = (uint32_t)(a + 4) >> 3; /* 1..32, fits in 32-bit without green overflow */
    if (a5 > 32u) a5 = 32u;
    uint32_t inv = 32u - a5;
    uint32_t s = ((uint32_t)src | ((uint32_t)src << 16)) & 0x07E0F81Fu;
    uint32_t d = ((uint32_t)dst | ((uint32_t)dst << 16)) & 0x07E0F81Fu;
    uint32_t o = ((s * a5 + d * inv) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(o | (o >> 16));
}

static inline void put_px_rot(uint16_t *fb, int pw, int ph, int rot, int lx, int ly, uint16_t col, uint8_t a)
{
    int px, py;
    switch (rot) {
    case 90:  px = ly;          py = ph - 1 - lx; break;
    case 270: px = pw - 1 - ly; py = lx;          break;
    case 180: px = pw - 1 - lx; py = ph - 1 - ly; break;
    default:  px = lx;          py = ly;          break;
    }
    if ((unsigned)px >= (unsigned)pw || (unsigned)py >= (unsigned)ph) return;
    uint16_t *p = &fb[(size_t)py * pw + px];
    *p = blend565(*p, col, a);
}

static void fill_rect_alpha(uint16_t *fb, int pw, int ph, int rot,
                            int x, int y, int w, int h, uint16_t col, uint8_t a)
{
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            put_px_rot(fb, pw, ph, rot, x + dx, y + dy, col, a);
        }
    }
}

static void draw_box_alpha(uint16_t *fb, int pw, int ph, int rot,
                           int x, int y, int w, int h,
                           uint16_t bg, uint16_t border, uint8_t a_bg, uint8_t a_bd)
{
    if (w < 4 || h < 4) return;
    /* Interior */
    fill_rect_alpha(fb, pw, ph, rot, x + 2, y + 2, w - 4, h - 4, bg, a_bg);
    /* Crisp 2px border */
    fill_rect_alpha(fb, pw, ph, rot, x, y, w, 2, border, a_bd);
    fill_rect_alpha(fb, pw, ph, rot, x, y + h - 2, w, 2, border, a_bd);
    fill_rect_alpha(fb, pw, ph, rot, x, y + 2, 2, h - 4, border, a_bd);
    fill_rect_alpha(fb, pw, ph, rot, x + w - 2, y + 2, 2, h - 4, border, a_bd);
}

static void draw_circle_alpha(uint16_t *fb, int pw, int ph, int rot,
                              int cx, int cy, int r, uint16_t bg, uint16_t border,
                              uint8_t a_bg, uint8_t a_bd)
{
    int r2 = r * r;
    int ri = (r - 2) * (r - 2);
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 > r2) continue;
            if (d2 >= ri) put_px_rot(fb, pw, ph, rot, cx + dx, cy + dy, border, a_bd);
            else          put_px_rot(fb, pw, ph, rot, cx + dx, cy + dy, bg, a_bg);
        }
    }
}

static void add_btn(int x, int y, int w, int h, uint32_t btn, uint8_t key, uint8_t special, const char *lbl)
{
    if (s_nbtns >= MAX_OVL_BTNS) return;
    s_btns[s_nbtns++] = (ovl_btn_t){
        .x = (int16_t)x, .y = (int16_t)y, .w = (int16_t)w, .h = (int16_t)h,
        .btn = btn, .key = key, .special = special, .label = lbl,
    };
}

static void build_layout(int dw, int dh, lx_overlay_mode_t mode, bool pill)
{
    s_nbtns = 0;
    memset(&s_dpad, 0, sizeof(s_dpad));
    memset(&s_lstick, 0, sizeof(s_lstick));
    memset(&s_rstick, 0, sizeof(s_rstick));
    s_built_w = dw;
    s_built_h = dh;
    s_built_mode = (int)mode;
    s_built_pill = pill;

    if (pill) {
        int pw = dw >= 1000 ? 116 : 94;
        int ph = dw >= 1000 ? 34 : 28;
        int cx = dw / 2;
        add_btn(cx - pw - 4, 6, pw, ph, 0, 0, 2, "MODE");
        add_btn(cx + 4,      6, pw, ph, 0, 0, 3, "VIS");
    }

    const int pad = dw >= 1000 ? 22 : 14;
    if (mode == LX_OVL_RETRO) {
        /* Top shoulders */
        int sw = dw >= 1000 ? 136 : 108;
        int sh = dw >= 1000 ? 52 : 44;
        add_btn(pad, pad, sw, sh, PAPP_BTN_L1, 0, 0, "L1");
        add_btn(dw - pad - sw, pad, sw, sh, PAPP_BTN_R1, 0, 0, "R1");

        /* Large tactile D-Pad (bottom-left) */
        int dr = dw >= 1000 ? 102 : 82;
        s_dpad = (ovl_dpad_t){ .cx = (int16_t)(pad + dr + 16), .cy = (int16_t)(dh - pad - dr - 16),
                               .r = (int16_t)dr, .present = true };

        /* Diamond A/B/X/Y (bottom-right) */
        int bs = dw >= 1000 ? 74 : 60;
        int bx = dw - pad - bs * 2 - 20;
        int by = dh - pad - bs * 2 - 20;
        int step = bs + 8;
        add_btn(bx,        by - step / 2, bs, bs, PAPP_BTN_Y, 0, 0, "Y");
        add_btn(bx - step, by + step / 2, bs, bs, PAPP_BTN_X, 0, 0, "X");
        add_btn(bx + step, by + step / 2, bs, bs, PAPP_BTN_B, 0, 0, "B");
        add_btn(bx,        by + step * 3 / 2, bs, bs, PAPP_BTN_A, 0, 0, "A");

        /* Center SEL / HOME / START */
        int cw = dw >= 1000 ? 94 : 76;
        int ch = dw >= 1000 ? 44 : 36;
        int cy = dh - pad - ch;
        int mid = dw / 2;
        add_btn(mid - cw - cw / 2 - 12, cy, cw, ch, PAPP_BTN_SELECT, 0, 0, "SEL");
        add_btn(mid - cw / 2,           cy, cw, ch, PAPP_BTN_HOME,   0, 0, "HOME");
        add_btn(mid + cw / 2 + 12,      cy, cw, ch, PAPP_BTN_START,  0, 0, "STA");
    } else if (mode == LX_OVL_XBOX) {
        /* Dual shoulders L2/L1 and R1/R2 */
        int sw = dw >= 1000 ? 104 : 84;
        int sh = dw >= 1000 ? 48 : 40;
        add_btn(pad,          pad, sw, sh, PAPP_BTN_L2, 0, 0, "L2");
        add_btn(pad + sw + 8, pad, sw, sh, PAPP_BTN_L1, 0, 0, "L1");
        add_btn(dw - pad - sw * 2 - 8, pad, sw, sh, PAPP_BTN_R1, 0, 0, "R1");
        add_btn(dw - pad - sw,         pad, sw, sh, PAPP_BTN_R2, 0, 0, "R2");

        /* Left Analog Stick (upper-left) + D-Pad (lower-left) */
        int sr = dw >= 1000 ? 70 : 56;
        int dr = dw >= 1000 ? 68 : 54;
        s_lstick = (ovl_stick_t){ .cx = (int16_t)(pad + sr + 14), .cy = (int16_t)(dh / 2 - 22),
                                  .r = (int16_t)sr, .is_right = false };
        s_dpad   = (ovl_dpad_t) { .cx = (int16_t)(pad + dr + sr + 36), .cy = (int16_t)(dh - pad - dr - 14),
                                  .r = (int16_t)dr, .present = true };

        /* Right Diamond A/B/X/Y + Right Analog Stick */
        int bs = dw >= 1000 ? 64 : 52;
        int step = bs + 6;
        int bx = dw - pad - bs * 2 - 12;
        int by = dh / 2 - bs - 6;
        add_btn(bx,        by - step / 2, bs, bs, PAPP_BTN_Y, 0, 0, "Y");
        add_btn(bx - step, by + step / 2, bs, bs, PAPP_BTN_X, 0, 0, "X");
        add_btn(bx + step, by + step / 2, bs, bs, PAPP_BTN_B, 0, 0, "B");
        add_btn(bx,        by + step * 3 / 2, bs, bs, PAPP_BTN_A, 0, 0, "A");

        s_rstick = (ovl_stick_t){ .cx = (int16_t)(dw - pad - sr * 2 - 64), .cy = (int16_t)(dh - pad - sr - 6),
                                  .r = (int16_t)sr, .is_right = true };

        /* Center SEL / HOME / STA + L3 / R3 */
        int cw = dw >= 1000 ? 76 : 62;
        int ch = dw >= 1000 ? 38 : 32;
        int cy = dh - pad - ch;
        int mid = dw / 2;
        add_btn(mid - cw - cw / 2 - 10, cy, cw, ch, PAPP_BTN_SELECT, 0, 0, "SEL");
        add_btn(mid - cw / 2,           cy, cw, ch, PAPP_BTN_HOME,   0, 0, "HOME");
        add_btn(mid + cw / 2 + 10,      cy, cw, ch, PAPP_BTN_START,  0, 0, "STA");
    } else if (mode == LX_OVL_KEYBOARD) {
        /* 4-row compact QWERTY docked at bottom 44% of screen */
        static const struct { const char *lbl; uint8_t u; uint8_t sp; } r0[] = {
            {"1",0x1E,0},{"2",0x1F,0},{"3",0x20,0},{"4",0x21,0},{"5",0x22,0},
            {"6",0x23,0},{"7",0x24,0},{"8",0x25,0},{"9",0x26,0},{"0",0x27,0},{"BK",0x2A,0},
        };
        static const struct { const char *lbl; uint8_t u; uint8_t sp; } r1[] = {
            {"Q",0x14,0},{"W",0x1A,0},{"E",0x08,0},{"R",0x15,0},{"T",0x17,0},
            {"Y",0x1C,0},{"U",0x18,0},{"I",0x0C,0},{"O",0x12,0},{"P",0x13,0},{"-",0x2D,0},
        };
        static const struct { const char *lbl; uint8_t u; uint8_t sp; } r2[] = {
            {"A",0x04,0},{"S",0x16,0},{"D",0x07,0},{"F",0x09,0},{"G",0x0A,0},
            {"H",0x0B,0},{"J",0x0D,0},{"K",0x0E,0},{"L",0x0F,0},{"ENT",0x28,0},
        };
        static const struct { const char *lbl; uint8_t u; uint8_t sp; } r3[] = {
            {"SHF",0,1},{"Z",0x1D,0},{"X",0x1B,0},{"C",0x06,0},{"V",0x19,0},
            {"B",0x05,0},{"N",0x11,0},{"M",0x10,0},{"SPC",0x2C,0},{"ESC",0x29,0},
        };
        const int kb_h = (dh * 44) / 100;
        const int y0 = dh - kb_h - 6;
        const int gap = 6;
        const int rh = (kb_h - gap * 3) / 4;
        const int x0 = 12, avail_w = dw - 24;

        for (int row = 0; row < 4; row++) {
            int n = (row == 0) ? 11 : (row == 1) ? 11 : (row == 2) ? 10 : 10;
            int kw = (avail_w - gap * (n - 1)) / n;
            int y = y0 + row * (rh + gap);
            for (int i = 0; i < n; i++) {
                int x = x0 + i * (kw + gap);
                if (row == 0)      add_btn(x, y, kw, rh, 0, r0[i].u, r0[i].sp, r0[i].lbl);
                else if (row == 1) add_btn(x, y, kw, rh, 0, r1[i].u, r1[i].sp, r1[i].lbl);
                else if (row == 2) add_btn(x, y, kw, rh, 0, r2[i].u, r2[i].sp, r2[i].lbl);
                else               add_btn(x, y, kw, rh, 0, r3[i].u, r3[i].sp, r3[i].lbl);
            }
        }
    }
}

static void ensure_layout(int dw, int dh, const lx_ctrl_cfg_t *cfg)
{
    if (s_built_w != dw || s_built_h != dh ||
        s_built_mode != (int)cfg->ovl_mode || s_built_pill != cfg->ovl_pill) {
        build_layout(dw, dh, cfg->ovl_mode, cfg->ovl_pill);
    }
}

void lx_comp_overlay_reset(void)
{
    if (s_any_vpad_sent) {
        lx_input_vpad_update(0, 0, 0, 0, 0, 0, 0);
        s_any_vpad_sent = false;
    }
    if (s_vkbd_held) {
        lx_input_vkbd_key(s_vkbd_held, 0, false);
        s_vkbd_held = 0;
    }
    s_pressed_mask = 0;
    s_lstick.active = s_rstick.active = false;
    s_lstick.kx = s_lstick.ky = s_rstick.kx = s_rstick.ky = 0;
}

int lx_comp_overlay_filter_touch(int dw, int dh,
                                 const bsp_touch_point_t *raw, int n,
                                 bsp_touch_point_t *pass_out, int max_pass)
{
    s_last_touch_poll_us = esp_timer_get_time();

    /* First copy & apply user touch axis calibration (RevX/RevY/SwapXY) */
    bsp_touch_point_t pts[BSP_TOUCH_MAX_POINTS];
    int count = n > BSP_TOUCH_MAX_POINTS ? BSP_TOUCH_MAX_POINTS : (n < 0 ? 0 : n);
    for (int i = 0; i < count; i++) {
        pts[i] = raw[i];
        lx_input_transform_touch(dw, dh, &pts[i].x, &pts[i].y);
    }

    lx_ctrl_cfg_t cfg;
    lx_ctrl_get(&cfg);
    if (!cfg.ovl_enabled || cfg.ovl_mode == LX_OVL_OFF) {
        if (s_any_vpad_sent || s_vkbd_held) lx_comp_overlay_reset();
        int out = count < max_pass ? count : max_pass;
        for (int i = 0; i < out; i++) pass_out[i] = pts[i];
        return out;
    }

    ensure_layout(dw, dh, &cfg);

    uint32_t btns = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    uint8_t k_now = 0;
    bool pill_mode_hit = false, pill_vis_hit = false, shift_hit = false;
    s_lstick.active = s_rstick.active = false;
    s_lstick.kx = s_lstick.ky = s_rstick.kx = s_rstick.ky = 0;

    int pass = 0;
    for (int i = 0; i < count; i++) {
        int tx = pts[i].x, ty = pts[i].y;
        bool consumed = false;

        /* 1. Check rectangular buttons / keys / pills */
        for (int b = 0; b < s_nbtns; b++) {
            const ovl_btn_t *o = &s_btns[b];
            if (tx >= o->x && tx < o->x + o->w && ty >= o->y && ty < o->y + o->h) {
                consumed = true;
                if (o->special == 2) pill_mode_hit = true;
                else if (o->special == 3) pill_vis_hit = true;
                else if (o->special == 1) shift_hit = true;
                else if (o->btn) btns |= o->btn;
                else if (o->key) k_now = o->key;
                break;
            }
        }

        /* 2. Check D-Pad (8-way with diagonal support) */
        if (!consumed && s_dpad.present) {
            int dx = tx - s_dpad.cx, dy = ty - s_dpad.cy;
            int lim = s_dpad.r + 18;
            if (dx * dx + dy * dy <= lim * lim) {
                consumed = true;
                int dz = s_dpad.r / 5;
                if (dx < -dz) btns |= PAPP_BTN_LEFT;
                if (dx >  dz) btns |= PAPP_BTN_RIGHT;
                if (dy < -dz) btns |= PAPP_BTN_UP;
                if (dy >  dz) btns |= PAPP_BTN_DOWN;
            }
        }

        /* 3. Check Xbox analog sticks */
        if (!consumed && cfg.ovl_mode == LX_OVL_XBOX) {
            ovl_stick_t *stks[2] = { &s_lstick, &s_rstick };
            for (int s = 0; s < 2; s++) {
                ovl_stick_t *st = stks[s];
                int dx = tx - st->cx, dy = ty - st->cy;
                int lim = st->r + 24;
                if (dx * dx + dy * dy <= lim * lim) {
                    consumed = true;
                    st->active = true;
                    float fx = (float)dx / (float)st->r;
                    float fy = (float)dy / (float)st->r;
                    float mag = sqrtf(fx * fx + fy * fy);
                    if (mag > 1.0f) { fx /= mag; fy /= mag; }
                    st->kx = (int16_t)(fx * (st->r * 0.55f));
                    st->ky = (int16_t)(fy * (st->r * 0.55f));
                    int16_t ax = (int16_t)(fx * 32767.0f);
                    int16_t ay = (int16_t)(fy * 32767.0f);
                    if (!st->is_right) { lx = ax; ly = ay; }
                    else               { rx = ax; ry = ay; }
                    break;
                }
            }
        }

        if (!consumed && pass < max_pass) {
            pass_out[pass++] = pts[i];
        }
    }

    int64_t now = esp_timer_get_time();
    if ((pill_mode_hit || pill_vis_hit || shift_hit) && now - s_last_pill_us > 280000) {
        s_last_pill_us = now;
        if (pill_mode_hit) lx_ctrl_cycle_overlay();
        else if (pill_vis_hit) lx_ctrl_step_opacity();
        else if (shift_hit) s_vkbd_shift = !s_vkbd_shift;
    }

    if (cfg.ovl_mode == LX_OVL_XBOX || cfg.ovl_mode == LX_OVL_RETRO) {
        uint16_t lt = (btns & PAPP_BTN_L2) ? 65535 : 0;
        uint16_t rt = (btns & PAPP_BTN_R2) ? 65535 : 0;
        s_pressed_mask = btns;
        lx_input_vpad_update(btns, lx, ly, rx, ry, lt, rt);
        s_any_vpad_sent = true;
    } else {
        if (s_any_vpad_sent) {
            lx_input_vpad_update(0, 0, 0, 0, 0, 0, 0);
            s_any_vpad_sent = false;
        }
        s_pressed_mask = 0;
        if (k_now != s_vkbd_held) {
            if (s_vkbd_held) lx_input_vkbd_key(s_vkbd_held, 0, false);
            if (k_now) {
                lx_input_vkbd_key(k_now, s_vkbd_shift ? PAPP_MOD_LSHIFT : 0, true);
                if (s_vkbd_shift) s_vkbd_shift = false;
            }
            s_vkbd_held = k_now;
        }
    }

    return pass;
}

/* Poll touch for pure-gamepad emulators that never call disp_touch_read() */
void lx_comp_overlay_tick(int dw, int dh)
{
    lx_ctrl_cfg_t cfg;
    lx_ctrl_get(&cfg);
    if (!cfg.ovl_enabled || cfg.ovl_mode == LX_OVL_OFF) {
        if (s_any_vpad_sent || s_vkbd_held) lx_comp_overlay_reset();
        return;
    }
    int64_t now = esp_timer_get_time();
    if (now - s_last_touch_poll_us < 12000) return; /* app already polled touch this frame */
    if (!(bsp_info()->caps & BSP_CAP_TOUCH)) return;
    bsp_touch_point_t raw[BSP_TOUCH_MAX_POINTS], dummy[BSP_TOUCH_MAX_POINTS];
    int n = bsp_touch_read(raw, BSP_TOUCH_MAX_POINTS);
    if (n >= 0) {
        (void)lx_comp_overlay_filter_touch(dw, dh, raw, n, dummy, BSP_TOUCH_MAX_POINTS);
    }
}

void lx_comp_overlay_draw(uint16_t *fb, int dw, int dh, bool ppa_output)
{
    lx_ctrl_cfg_t cfg;
    lx_ctrl_get(&cfg);
    if (!cfg.ovl_enabled || cfg.ovl_mode == LX_OVL_OFF || cfg.ovl_opacity == 0) return;

    ensure_layout(dw, dh, &cfg);

    const bsp_info_t *b = bsp_info();
    const int pw = b->display_w, ph = b->display_h, rot = b->display_rot;
    const size_t fb_bytes = (size_t)pw * ph * 2;
    const uint8_t a_main = (uint8_t)((cfg.ovl_opacity * 210) / 100);
    const uint8_t a_edge = (uint8_t)((cfg.ovl_opacity * 255) / 100);

    if (ppa_output)
        esp_cache_msync(fb, fb_bytes, ESP_CACHE_MSYNC_FLAG_DIR_M2C);

    lx_canvas_t c;
    lx_canvas_init(&c, fb, pw, ph, rot);
    const int tscale = (dw >= 1000) ? 2 : 1;

    const uint16_t col_bg   = LX_RGB(0x16, 0x22, 0x30);
    const uint16_t col_hi   = LX_RGB(0x00, 0xBA, 0xFF);
    const uint16_t col_edge = LX_RGB(0xD8, 0xEC, 0xFF);
    const uint16_t col_txt  = LX_RGB(0xFF, 0xFF, 0xFF);

    /* Draw D-Pad */
    if (s_dpad.present) {
        int r = s_dpad.r, arm = r / 3;
        draw_circle_alpha(fb, pw, ph, rot, s_dpad.cx, s_dpad.cy, r, col_bg, col_edge, a_main / 2, a_edge);
        /* Cross arms */
        draw_box_alpha(fb, pw, ph, rot, s_dpad.cx - arm, s_dpad.cy - r + 6, arm * 2, (r - 6) * 2,
                       col_bg, col_edge, a_main, a_edge);
        draw_box_alpha(fb, pw, ph, rot, s_dpad.cx - r + 6, s_dpad.cy - arm, (r - 6) * 2, arm * 2,
                       col_bg, col_edge, a_main, a_edge);
        if (s_pressed_mask & PAPP_BTN_UP)
            fill_rect_alpha(fb, pw, ph, rot, s_dpad.cx - arm + 3, s_dpad.cy - r + 9, arm * 2 - 6, r - arm - 9, col_hi, a_edge);
        if (s_pressed_mask & PAPP_BTN_DOWN)
            fill_rect_alpha(fb, pw, ph, rot, s_dpad.cx - arm + 3, s_dpad.cy + arm, arm * 2 - 6, r - arm - 9, col_hi, a_edge);
        if (s_pressed_mask & PAPP_BTN_LEFT)
            fill_rect_alpha(fb, pw, ph, rot, s_dpad.cx - r + 9, s_dpad.cy - arm + 3, r - arm - 9, arm * 2 - 6, col_hi, a_edge);
        if (s_pressed_mask & PAPP_BTN_RIGHT)
            fill_rect_alpha(fb, pw, ph, rot, s_dpad.cx + arm, s_dpad.cy - arm + 3, r - arm - 9, arm * 2 - 6, col_hi, a_edge);
    }

    /* Draw Analog Sticks (Xbox layout) */
    if (cfg.ovl_mode == LX_OVL_XBOX) {
        ovl_stick_t *stks[2] = { &s_lstick, &s_rstick };
        const char *sn[2] = { "L", "R" };
        for (int i = 0; i < 2; i++) {
            ovl_stick_t *st = stks[i];
            draw_circle_alpha(fb, pw, ph, rot, st->cx, st->cy, st->r, col_bg, col_edge, a_main / 2, a_edge);
            int kr = st->r * 42 / 100;
            draw_circle_alpha(fb, pw, ph, rot, st->cx + st->kx, st->cy + st->ky, kr,
                              st->active ? col_hi : LX_RGB(0x2C, 0x3E, 0x52), col_edge, a_main, a_edge);
            int tw = lx_text_width(sn[i], tscale);
            lx_text(&c, st->cx + st->kx - tw / 2, st->cy + st->ky - 8 * tscale, sn[i], col_txt, tscale);
        }
    }

    /* Draw Buttons / Keys / Quick Pills */
    for (int i = 0; i < s_nbtns; i++) {
        const ovl_btn_t *o = &s_btns[i];
        bool active = (o->btn && (s_pressed_mask & o->btn)) ||
                      (o->key && s_vkbd_held == o->key) ||
                      (o->special == 1 && s_vkbd_shift);
        draw_box_alpha(fb, pw, ph, rot, o->x, o->y, o->w, o->h,
                       active ? col_hi : col_bg,
                       active ? col_txt : col_edge,
                       active ? a_edge : a_main, a_edge);

        char dyn[16];
        const char *txt = o->label;
        if (o->special == 2) {
            snprintf(dyn, sizeof(dyn), "%s",
                     cfg.ovl_mode == LX_OVL_XBOX ? "XBOX" :
                     cfg.ovl_mode == LX_OVL_RETRO ? "RETRO" : "KEYS");
            txt = dyn;
        } else if (o->special == 3) {
            snprintf(dyn, sizeof(dyn), "VIS %u%%", (unsigned)cfg.ovl_opacity);
            txt = dyn;
        }
        if (txt && txt[0]) {
            int sc = (o->special >= 2 || o->w < 54) ? 1 : tscale;
            int tw = lx_text_width(txt, sc);
            int th = 16 * sc;
            lx_text(&c, o->x + (o->w - tw) / 2, o->y + (o->h - th) / 2, txt,
                    active ? LX_RGB(0x08, 0x10, 0x18) : col_txt, sc);
        }
    }

    if (ppa_output)
        esp_cache_msync(fb, fb_bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
}
