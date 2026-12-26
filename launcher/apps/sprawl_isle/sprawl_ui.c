/*
 * sprawl_ui.c — High-contrast colorblind-friendly HUD, 50%-transparent speech balloons,
 * On-Screen Touch/D-Pad QWERTY Keyboard Popup, Party Emote Window, Mission Kiosk,
 * Buy/Sell Shop, Coffee Sit-Down NPC Chat, 4-Bed Inn Rest & LAN Cross-Play Lobby.
 */
#include "sprawl_ui.h"
#include "sprawl_world.h"
#include "sprawl_meshes.h"
#include "sprawl_npcs.h"
#include "sprawl_net.h"
#include "sprawl_custom_map.h"
#include "sprawl_audio.h"
#include "papp/papp.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

extern void sp_cast_antidote(sp_game_t *g);
extern void sp_toggle_sneak(sp_game_t *g);
extern void sp_toggle_weapon(sp_game_t *g);
extern void sp_toggle_voice_audio(sp_game_t *g);
extern void sp_toggle_camp_tent(sp_game_t *g);
extern void sp_ctrl_apply_preset(sp_game_t *g, uint8_t preset);
extern const char *sp_ctrl_btn_name(uint32_t bit);
extern void sp_grant_shared_xp(sp_game_t *g, int xp_gain, int gold_share, const char *src_name);

const sp_emote_def_t g_emotes[SP_EMOTE_COUNT] = {
    { "Let's go!",  "LET'S GO! >>",     "GO"   },
    { "Stop!",      "STOP! [HOLD]",     "STOP" },
    { "Attack!",    "ATTACK!! [X]",     "ATK"  },
    { "Heal me!",   "NEED HEAL! [+]",   "HEAL" },
    { "Follow me!", "FOLLOW ME!",       "FLW"  },
    { "Wait up!",   "WAIT UP!",         "WAIT" },
    { "Coffee?",    "COFFEE BREAK? c[_]","COF" },
    { "Hello! :)",  "HELLO EVERYONE :)", "HI"  },
    { "GG! *",      "GG! GREAT RUN! *", "GG"   },
    { "Haha! :D",   "HAHA! :D",         "LOL"  },
    { "Sleepy zZ",  "SLEEPY... zZz",    "ZZZ"  },
    { "Watch out!", "WATCH OUT! (!)",   "WARN" },
};

/* ── Compact Crisp 5x7 Full ASCII Font (32..126) ────────────────────────── */
static const uint8_t s_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /*   */ {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */ {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */ {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */ {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */ {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x14,0x08,0x3E,0x08,0x14}, /* * */ {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */ {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */ {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */ {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */ {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */ {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */ {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */ {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */ {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x08,0x14,0x22,0x41,0x00}, /* < */ {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x00,0x41,0x22,0x14,0x08}, /* > */ {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */ {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */ {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */ {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x09,0x01}, /* F */ {0x3E,0x41,0x49,0x49,0x7A}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */ {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */ {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */ {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */ {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */ {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */ {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */ {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */ {0x3F,0x40,0x38,0x40,0x3F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */ {0x07,0x08,0x70,0x08,0x07}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */ {0x00,0x7F,0x41,0x41,0x00}, /* [ */
    {0x02,0x04,0x08,0x10,0x20}, /* \ */ {0x00,0x41,0x41,0x7F,0x00}, /* ] */
    {0x04,0x02,0x01,0x02,0x04}, /* ^ */ {0x40,0x40,0x40,0x40,0x40}, /* _ */
    {0x00,0x01,0x02,0x04,0x00}, /* ` */ {0x20,0x54,0x54,0x54,0x78}, /* a */
    {0x7F,0x48,0x44,0x44,0x38}, /* b */ {0x38,0x44,0x44,0x44,0x20}, /* c */
    {0x38,0x44,0x44,0x48,0x7F}, /* d */ {0x38,0x54,0x54,0x54,0x18}, /* e */
    {0x08,0x7E,0x09,0x01,0x02}, /* f */ {0x0C,0x52,0x52,0x52,0x3E}, /* g */
    {0x7F,0x08,0x04,0x04,0x78}, /* h */ {0x00,0x44,0x7D,0x40,0x00}, /* i */
    {0x20,0x40,0x44,0x3D,0x00}, /* j */ {0x7F,0x10,0x28,0x44,0x00}, /* k */
    {0x00,0x41,0x7F,0x40,0x00}, /* l */ {0x7C,0x04,0x18,0x04,0x78}, /* m */
    {0x7C,0x08,0x04,0x04,0x78}, /* n */ {0x38,0x44,0x44,0x44,0x38}, /* o */
    {0x7C,0x14,0x14,0x14,0x08}, /* p */ {0x08,0x14,0x14,0x18,0x7C}, /* q */
    {0x7C,0x08,0x04,0x04,0x08}, /* r */ {0x48,0x54,0x54,0x54,0x20}, /* s */
    {0x04,0x3F,0x44,0x40,0x20}, /* t */ {0x3C,0x40,0x40,0x20,0x7C}, /* u */
    {0x1C,0x20,0x40,0x20,0x1C}, /* v */ {0x3C,0x40,0x30,0x40,0x3C}, /* w */
    {0x44,0x28,0x10,0x28,0x44}, /* x */ {0x0C,0x50,0x50,0x50,0x3C}, /* y */
    {0x44,0x64,0x54,0x4C,0x44}, /* z */ {0x00,0x08,0x36,0x41,0x00}, /* { */
    {0x00,0x00,0x7F,0x00,0x00}, /* | */ {0x00,0x41,0x36,0x08,0x00}, /* } */
    {0x08,0x04,0x08,0x10,0x08}, /* ~ */
};

/* ── 2D Drawing Primitives ──────────────────────────────────────────────── */
static void fill_rect(uint16_t *fb, int w, int h, int x, int y, int rw, int rh, uint16_t col) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = (x + rw > w) ? w : x + rw, y1 = (y + rh > h) ? h : y + rh;
    for (int py = y0; py < y1; py++) {
        uint16_t *row = fb + py * w;
        for (int px = x0; px < x1; px++) row[px] = col;
    }
}

static void fill_rect_50(uint16_t *fb, int w, int h, int x, int y, int rw, int rh, uint16_t col) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = (x + rw > w) ? w : x + rw, y1 = (y + rh > h) ? h : y + rh;
    for (int py = y0; py < y1; py++) {
        uint16_t *row = fb + py * w;
        for (int px = x0; px < x1; px++) row[px] = sp_blend50(row[px], col);
    }
}

static void draw_rect_border(uint16_t *fb, int w, int h, int x, int y, int rw, int rh, uint16_t col, int thick) {
    fill_rect(fb, w, h, x, y, rw, thick, col);
    fill_rect(fb, w, h, x, y + rh - thick, rw, thick, col);
    fill_rect(fb, w, h, x, y, thick, rh, col);
    fill_rect(fb, w, h, x + rw - thick, y, thick, rh, col);
}

static void draw_panel(uint16_t *fb, int w, int h, int x, int y, int rw, int rh, uint16_t bg, uint16_t border, bool alpha50) {
    if (alpha50) fill_rect_50(fb, w, h, x, y, rw, rh, bg);
    else         fill_rect(fb, w, h, x, y, rw, rh, bg);
    draw_rect_border(fb, w, h, x, y, rw, rh, border, 2);
}

/* Styled Fantasy Wood / Brass RPG Panel with 2px bevel, drop shadow & corner rivets (< 0.4ms total HUD!) */
static void draw_rpg_panel(uint16_t *fb, int w, int h, int x, int y, int rw, int rh,
                           uint16_t bg, uint16_t rim, uint16_t hi, bool alpha50, bool rivets) {
    if (rw < 6 || rh < 6) return;
    /* Soft drop shadow (bottom + right 2px) */
    fill_rect_50(fb, w, h, x + 2, y + rh, rw, 2, sp_rgb565(10, 6, 4));
    fill_rect_50(fb, w, h, x + rw, y + 2, 2, rh, sp_rgb565(10, 6, 4));
    /* Main wood / leather fill */
    if (alpha50) fill_rect_50(fb, w, h, x + 2, y + 2, rw - 4, rh - 4, bg);
    else         fill_rect(fb, w, h, x + 2, y + 2, rw - 4, rh - 4, bg);
    /* Outer dark iron/wood trim */
    draw_rect_border(fb, w, h, x, y, rw, rh, sp_rgb565(34, 22, 14), 1);
    /* Burnished brass / bronze frame */
    draw_rect_border(fb, w, h, x + 1, y + 1, rw - 2, rh - 2, rim, 2);
    /* Inner top & left warm specular bevel */
    fill_rect(fb, w, h, x + 3, y + 3, rw - 6, 1, hi);
    fill_rect(fb, w, h, x + 3, y + 3, 1, rh - 6, hi);
    /* Inner bottom shadow groove */
    fill_rect(fb, w, h, x + 3, y + rh - 4, rw - 6, 1, sp_rgb565(28, 18, 12));
    if (rivets && rw >= 24 && rh >= 18) {
        uint16_t rv = sp_rgb565(234, 198, 118), rd = sp_rgb565(52, 34, 20);
        int rx[2] = { x + 3, x + rw - 6 };
        int ry[2] = { y + 3, y + rh - 6 };
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 2; j++) {
                fill_rect(fb, w, h, rx[i], ry[j], 3, 3, rd);
                fill_rect(fb, w, h, rx[i], ry[j], 2, 2, rv);
            }
        }
    }
}

/* Glossy 3D-shaded RPG Meter Bar (recessed wood trough + lit top sheen + shaded base) */
static void draw_rpg_bar(uint16_t *fb, int w, int h, int x, int y, int bw, int bh,
                         int fill_w, uint16_t bg, uint16_t col, uint16_t sheen) {
    if (fill_w < 0) fill_w = 0;
    if (fill_w > bw) fill_w = bw;
    fill_rect(fb, w, h, x, y, bw, bh, bg);
    if (fill_w > 0) {
        fill_rect(fb, w, h, x, y, fill_w, bh, col);
        if (bh >= 6) fill_rect(fb, w, h, x, y + 1, fill_w, 2, sheen);
        if (bh >= 8) fill_rect_50(fb, w, h, x, y + bh - 2, fill_w, 2, sp_rgb565(12, 10, 8));
    }
    draw_rect_border(fb, w, h, x, y, bw, bh, sp_rgb565(42, 28, 18), 1);
}

static void draw_disc(uint16_t *fb, int w, int h, int cx, int cy, int r, uint16_t col) {
    int r2 = r * r;
    for (int dy = -r; dy <= r; dy++) {
        int py = cy + dy;
        if (py < 0 || py >= h) continue;
        uint16_t *row = fb + py * w;
        for (int dx = -r; dx <= r; dx++) {
            int px = cx + dx;
            if (px >= 0 && px < w && dx * dx + dy * dy <= r2) row[px] = col;
        }
    }
}

static void draw_ring(uint16_t *fb, int w, int h, int cx, int cy, int r, uint16_t col) {
    int r_out = r * r, r_in = (r - 2) * (r - 2);
    for (int dy = -r; dy <= r; dy++) {
        int py = cy + dy;
        if (py < 0 || py >= h) continue;
        uint16_t *row = fb + py * w;
        for (int dx = -r; dx <= r; dx++) {
            int px = cx + dx;
            int d2 = dx * dx + dy * dy;
            if (px >= 0 && px < w && d2 <= r_out && d2 >= r_in) row[px] = col;
        }
    }
}

static void draw_elbow(uint16_t *fb, int w, int h, int x0, int y0, int x1, int y1, uint16_t col) {
    int lx = (x0 < x1) ? x0 : x1;
    int lw = (x0 < x1) ? (x1 - x0 + 1) : (x0 - x1 + 1);
    fill_rect(fb, w, h, lx, y0, lw, 2, col);
    int ty = (y0 < y1) ? y0 : y1;
    int th = (y0 < y1) ? (y1 - y0 + 1) : (y0 - y1 + 1);
    fill_rect(fb, w, h, x1, ty, 2, th, col);
}

static const char *const s_ctrl_act_names[ACT_COUNT] = {
    "Attack / Interact", "Jump",          "Sprint (Hold)", "Sneak / Crouch",
    "Draw / Sheathe",    "1st / 3rd POV", "Torch Light",   "Antidote / Skill",
    "Party Chat",        "Voice / Mute",  "Quick Heal",    "Start Menu (All)",
};

static const char *const s_ctrl_act_short[ACT_COUNT] = {
    "Act/Hit", "Jump",  "Sprint", "Sneak",
    "Weapon",  "1st/3rd", "Torch", "Antidote",
    "Chat",    "Audio", "Heal",   "Menu",
};

static const char *action_for_btn(const sp_game_t *g, uint32_t bit, const char *fallback) {
    for (int i = 0; i < ACT_COUNT; i++) {
        if (g->ctrl_bind[i] == bit) return s_ctrl_act_short[i];
    }
    return fallback;
}

/* ── Live Visual Xbox Controller Layout Diagram (Updates with Preset & Remaps!) ── */
static void draw_xbox_guide(const sp_game_t *g, uint16_t *fb, int W, int H, int px, int py, int pw) {
    int cx = px + pw / 2;
    int cy = py + 92;
    uint16_t body_c  = sp_rgb565(34, 44, 62);
    uint16_t body_hi = sp_rgb565(98, 124, 162);
    uint16_t dark_c  = sp_rgb565(18, 24, 36);
    uint16_t line_c  = sp_rgb565(132, 188, 246);
    uint16_t gold_c  = sp_rgb565(255, 224, 96);
    uint16_t white_c = sp_rgb565(255, 255, 255);

    /* Triggers (LT / RT) */
    draw_panel(fb, W, H, cx - 84, cy - 66, 36, 14, sp_rgb565(46, 56, 76), sp_rgb565(160, 184, 218), false);
    draw_panel(fb, W, H, cx + 48, cy - 66, 36, 14, sp_rgb565(46, 56, 76), sp_rgb565(160, 184, 218), false);
    sp_ui_draw_text(fb, W, H, cx - 72, cy - 63, "LT", white_c, 1);
    sp_ui_draw_text(fb, W, H, cx + 60, cy - 63, "RT", white_c, 1);

    /* Bumpers (LB / RB) */
    draw_panel(fb, W, H, cx - 96, cy - 50, 52, 14, sp_rgb565(64, 76, 98), sp_rgb565(198, 214, 236), false);
    draw_panel(fb, W, H, cx + 44, cy - 50, 52, 14, sp_rgb565(64, 76, 98), sp_rgb565(198, 214, 236), false);
    sp_ui_draw_text(fb, W, H, cx - 76, cy - 46, "LB", white_c, 1);
    sp_ui_draw_text(fb, W, H, cx + 64, cy - 46, "RB", white_c, 1);

    /* Main Sculpted Xbox Controller Chassis + Swept Left/Right Grips */
    draw_disc(fb, W, H, cx - 82, cy + 44, 28, body_c);
    draw_disc(fb, W, H, cx + 82, cy + 44, 28, body_c);
    draw_disc(fb, W, H, cx - 74, cy + 16, 36, body_c);
    draw_disc(fb, W, H, cx + 74, cy + 16, 36, body_c);
    fill_rect(fb, W, H, cx - 82, cy - 36, 164, 74, body_c);
    draw_rect_border(fb, W, H, cx - 82, cy - 36, 164, 74, body_hi, 2);
    /* Lower ergonomic grip accents */
    draw_ring(fb, W, H, cx - 82, cy + 44, 28, body_hi);
    draw_ring(fb, W, H, cx + 82, cy + 44, 28, body_hi);
    fill_rect(fb, W, H, cx - 80, cy - 34, 160, 70, body_c);
    fill_rect(fb, W, H, cx - 98, cy + 18, 42, 32, body_c);
    fill_rect(fb, W, H, cx + 56, cy + 18, 42, 32, body_c);

    /* Xbox Guide Button (Center Top) + VIEW & MENU Pills */
    draw_disc(fb, W, H, cx, cy - 22, 11, sp_rgb565(22, 40, 32));
    draw_ring(fb, W, H, cx, cy - 22, 11, sp_rgb565(120, 245, 160));
    sp_ui_draw_text(fb, W, H, cx - 3, cy - 25, "X", sp_rgb565(168, 255, 198), 1);
    draw_panel(fb, W, H, cx - 34, cy - 8, 22, 12, dark_c, sp_rgb565(180, 206, 238), false);
    draw_panel(fb, W, H, cx + 12, cy - 8, 22, 12, dark_c, sp_rgb565(180, 206, 238), false);
    sp_ui_draw_text(fb, W, H, cx - 29, cy - 5, "VW", white_c, 1);
    sp_ui_draw_text(fb, W, H, cx + 17, cy - 5, "ST", white_c, 1);

    /* Left Analog Stick (LS / L3) */
    draw_disc(fb, W, H, cx - 64, cy - 10, 17, dark_c);
    draw_ring(fb, W, H, cx - 64, cy - 10, 17, sp_rgb565(152, 178, 214));
    sp_ui_draw_text(fb, W, H, cx - 70, cy - 13, "L3", gold_c, 1);

    /* Cross D-Pad */
    fill_rect(fb, W, H, cx - 44, cy + 18, 28, 10, dark_c);
    fill_rect(fb, W, H, cx - 35, cy + 9,  10, 28, dark_c);
    draw_rect_border(fb, W, H, cx - 44, cy + 18, 28, 10, sp_rgb565(152, 178, 214), 1);
    draw_rect_border(fb, W, H, cx - 35, cy + 9,  10, 28, sp_rgb565(152, 178, 214), 1);

    /* Right Analog Stick (RS / R3) */
    draw_disc(fb, W, H, cx + 32, cy + 20, 17, dark_c);
    draw_ring(fb, W, H, cx + 32, cy + 20, 17, sp_rgb565(152, 178, 214));
    sp_ui_draw_text(fb, W, H, cx + 26, cy + 17, "R3", gold_c, 1);

    /* 4 High-Contrast Labeled Face Buttons (Y, X, B, A) */
    draw_disc(fb, W, H, cx + 64, cy - 24, 9, sp_rgb565(178, 134, 24)); /* Y */
    draw_ring(fb, W, H, cx + 64, cy - 24, 9, gold_c);
    sp_ui_draw_text(fb, W, H, cx + 61, cy - 27, "Y", white_c, 1);

    draw_disc(fb, W, H, cx + 48, cy - 10, 9, sp_rgb565(34, 96, 186));  /* X */
    draw_ring(fb, W, H, cx + 48, cy - 10, 9, sp_rgb565(132, 206, 255));
    sp_ui_draw_text(fb, W, H, cx + 45, cy - 13, "X", white_c, 1);

    draw_disc(fb, W, H, cx + 80, cy - 10, 9, sp_rgb565(172, 38, 44));  /* B */
    draw_ring(fb, W, H, cx + 80, cy - 10, 9, sp_rgb565(255, 148, 148));
    sp_ui_draw_text(fb, W, H, cx + 77, cy - 13, "B", white_c, 1);

    draw_disc(fb, W, H, cx + 64, cy + 4,  9, sp_rgb565(32, 138, 68));  /* A */
    draw_ring(fb, W, H, cx + 64, cy + 4,  9, sp_rgb565(132, 252, 172));
    sp_ui_draw_text(fb, W, H, cx + 61, cy + 1,  "A", white_c, 1);

    /* ── Live Dynamic Left Callouts (LT, LB, VIEW, LS/L3, D-UP, D-L/R/D) ── */
    int lx = px + 14;
    char cb[44];
    const char *lb_act = (g->ctrl_preset == 1) ? "Cam Left" : action_for_btn(g, PAPP_BTN_L1, "Sprint");
    const char *rb_act = (g->ctrl_preset == 1) ? "Cam Right" : action_for_btn(g, PAPP_BTN_R1, "Skill");

    snprintf(cb, sizeof(cb), "LT: %s", action_for_btn(g, PAPP_BTN_L2, "---"));
    sp_ui_draw_text(fb, W, H, lx, cy - 64, cb, gold_c, 1);
    draw_elbow(fb, W, H, lx + 114, cy - 60, cx - 84, cy - 60, line_c);

    snprintf(cb, sizeof(cb), "LB: %s", lb_act);
    sp_ui_draw_text(fb, W, H, lx, cy - 44, cb, white_c, 1);
    draw_elbow(fb, W, H, lx + 114, cy - 40, cx - 96, cy - 42, line_c);

    snprintf(cb, sizeof(cb), "VIEW: %s", action_for_btn(g, PAPP_BTN_SELECT, "Chat"));
    sp_ui_draw_text(fb, W, H, lx, cy - 22, cb, sp_rgb565(120, 238, 255), 1);
    draw_elbow(fb, W, H, lx + 114, cy - 18, cx - 34, cy - 4, sp_rgb565(96, 214, 255));

    snprintf(cb, sizeof(cb), "LS: Move | L3:%s", action_for_btn(g, PAPP_BTN_L3, "Sneak"));
    sp_ui_draw_text(fb, W, H, lx, cy + 2, cb, gold_c, 1);
    draw_elbow(fb, W, H, lx + 138, cy + 6, cx - 82, cy - 6, line_c);

    snprintf(cb, sizeof(cb), "D-UP: %s", action_for_btn(g, PAPP_BTN_UP, "Audio"));
    sp_ui_draw_text(fb, W, H, lx, cy + 26, cb, sp_rgb565(132, 252, 178), 1);
    draw_elbow(fb, W, H, lx + 114, cy + 30, cx - 44, cy + 22, sp_rgb565(112, 236, 160));

    snprintf(cb, sizeof(cb), "D-L/R/D: %s", (g->ctrl_preset == 1) ? "Move/Skill" : "Heal / ---");
    sp_ui_draw_text(fb, W, H, lx, cy + 48, cb, sp_rgb565(198, 218, 244), 1);

    /* ── Live Dynamic Right Callouts (RT, RB, MENU, Y/X, A/B, RS/R3) ─────── */
    int rx = cx + 116;
    if (rx + 150 > px + pw - 8) rx = px + pw - 166;

    snprintf(cb, sizeof(cb), "RT: %s", action_for_btn(g, PAPP_BTN_R2, (g->ctrl_preset == 1) ? "Heal" : "Act/Hit"));
    sp_ui_draw_text(fb, W, H, rx, cy - 64, cb, gold_c, 1);
    draw_elbow(fb, W, H, cx + 84, cy - 60, rx - 4, cy - 60, line_c);

    snprintf(cb, sizeof(cb), "RB: %s", rb_act);
    sp_ui_draw_text(fb, W, H, rx, cy - 44, cb, white_c, 1);
    draw_elbow(fb, W, H, cx + 96, cy - 42, rx - 4, cy - 40, line_c);

    snprintf(cb, sizeof(cb), "Y:%s | X:%s", action_for_btn(g, PAPP_BTN_Y, "---"), action_for_btn(g, PAPP_BTN_X, "Weapon"));
    sp_ui_draw_text(fb, W, H, rx, cy - 22, cb, sp_rgb565(168, 224, 255), 1);
    draw_elbow(fb, W, H, cx + 74, cy - 22, rx - 4, cy - 18, line_c);

    snprintf(cb, sizeof(cb), "A:%s | B:%s", action_for_btn(g, PAPP_BTN_A, "Act/Hit"), action_for_btn(g, PAPP_BTN_B, "Jump"));
    sp_ui_draw_text(fb, W, H, rx, cy + 2, cb, sp_rgb565(132, 252, 178), 1);
    draw_elbow(fb, W, H, cx + 89, cy - 6, rx - 4, cy + 6, sp_rgb565(112, 236, 160));

    snprintf(cb, sizeof(cb), "RS:3D Look|R3:%s", action_for_btn(g, PAPP_BTN_R3, "POV"));
    sp_ui_draw_text(fb, W, H, rx, cy + 26, cb, gold_c, 1);
    draw_elbow(fb, W, H, cx + 50, cy + 24, rx - 4, cy + 30, line_c);

    snprintf(cb, sizeof(cb), "START: All Menus");
    sp_ui_draw_text(fb, W, H, rx, cy + 48, cb, sp_rgb565(198, 218, 244), 1);
}

void sp_ui_draw_text(uint16_t *fb, int w, int h, int x, int y, const char *s, uint16_t col, int scale) {
    if (!s || scale < 1) return;
    int cx = x;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '\n') { y += 8 * scale; cx = x; continue; }
        if (c < 32 || c > 126) c = '?';
        const uint8_t *glyph = s_font5x7[c - 32];
        for (int col_i = 0; col_i < 5; col_i++) {
            uint8_t bits = glyph[col_i];
            for (int row_i = 0; row_i < 7; row_i++) {
                if (bits & (1u << row_i)) {
                    fill_rect(fb, w, h, cx + col_i * scale, y + row_i * scale, scale, scale, col);
                }
            }
        }
        cx += 6 * scale;
    }
}

static void draw_wrapped_text(uint16_t *fb, int w, int h, int x, int y, int max_cols, const char *s, uint16_t col, int scale) {
    if (!s || max_cols < 8) return;
    char line[96];
    int cy = y;
    const char *p = s;
    while (*p) {
        int len = 0, last_sp = -1;
        while (p[len] && p[len] != '\n' && len < max_cols && len < (int)sizeof(line) - 1) {
            if (p[len] == ' ') last_sp = len;
            len++;
        }
        int take = len;
        if (p[len] && p[len] != '\n' && last_sp > 0) take = last_sp;
        memcpy(line, p, (size_t)take);
        line[take] = '\0';
        sp_ui_draw_text(fb, w, h, x, cy, line, col, scale);
        cy += 9 * scale;
        p += take;
        while (*p == ' ' || *p == '\n') p++;
    }
}

/* ── 50%-Transparent Speech Balloon Popup (Floating above Players & NPCs!) ── */
void sp_ui_draw_balloon_50(uint16_t *fb, int w, int h, int cx, int bottom_y,
                           const char *speaker, const char *msg, uint16_t border_col) {
    if (!msg || !msg[0]) return;
    int scale = (w >= 800) ? 2 : 1;
    int mlen = (int)strlen(msg);
    int slen = speaker ? (int)strlen(speaker) : 0;
    int chars = mlen > slen ? mlen : slen;
    if (chars > 30) chars = 30;

    int bw = chars * 6 * scale + 18;
    int bh = (speaker && speaker[0]) ? (18 * scale + 12) : (10 * scale + 10);
    int bx = cx - bw / 2;
    int by = bottom_y - bh - 10;
    if (bx < 6) bx = 6;
    if (bx + bw > w - 6) bx = w - 6 - bw;
    if (by < 6) by = 6;

    /* Real 50%-transparent warm dark-wood rounded RPG speech balloon! */
    uint16_t fill_c = sp_rgb565(34, 22, 14);
    if (border_col == sp_rgb565(255, 224, 96) || border_col == sp_rgb565(255, 220, 96)) {
        border_col = sp_rgb565(186, 142, 74); /* Soft burnished brass rim */
    }
    fill_rect_50(fb, w, h, bx + 2, by, bw - 4, bh, fill_c);
    fill_rect_50(fb, w, h, bx, by + 2, 2, bh - 4, fill_c);
    fill_rect_50(fb, w, h, bx + bw - 2, by + 2, 2, bh - 4, fill_c);
    /* Crisp high-contrast border */
    fill_rect(fb, w, h, bx + 2, by, bw - 4, 2, border_col);
    fill_rect(fb, w, h, bx + 2, by + bh - 2, bw - 4, 2, border_col);
    fill_rect(fb, w, h, bx, by + 2, 2, bh - 4, border_col);
    fill_rect(fb, w, h, bx + bw - 2, by + 2, 2, bh - 4, border_col);
    /* Balloon pointer tail */
    int tx = cx;
    if (tx < bx + 10) tx = bx + 10;
    if (tx > bx + bw - 10) tx = bx + bw - 10;
    fill_rect_50(fb, w, h, tx - 5, by + bh, 10, 4, fill_c);
    fill_rect_50(fb, w, h, tx - 2, by + bh + 4, 4, 4, fill_c);
    fill_rect(fb, w, h, tx - 6, by + bh, 2, 4, border_col);
    fill_rect(fb, w, h, tx + 4, by + bh, 2, 4, border_col);

    char trunc[32];
    snprintf(trunc, sizeof(trunc), "%.30s", msg);
    if (speaker && speaker[0]) {
        sp_ui_draw_text(fb, w, h, bx + 9, by + 5, speaker, sp_rgb565(255, 226, 98), scale);
        sp_ui_draw_text(fb, w, h, bx + 9, by + 5 + 9 * scale, trunc, sp_rgb565(255, 255, 255), scale);
    } else {
        sp_ui_draw_text(fb, w, h, bx + 9, by + 6, trunc, sp_rgb565(255, 255, 255), scale);
    }
}

/* ── On-Screen QWERTY Keyboard Layout ───────────────────────────────────── */
static const char *const s_kb_rows[4] = {
    "1234567890.",
    "QWERTYUIOP",
    "ASDFGHJKL?",
    "ZXCVBNM!,-",
};

void sp_ui_open_kb(sp_game_t *g, int target, const char *initial) {
    g->ui_mode = UI_CHAT_KB;
    g->kb_target = target;
    g->kb_row = 1; g->kb_col = 0;
    if (initial && initial[0]) {
        snprintf(g->kb_buf, sizeof(g->kb_buf), "%s", initial);
        g->kb_len = (int)strlen(g->kb_buf);
    } else {
        g->kb_buf[0] = '\0';
        g->kb_len = 0;
    }
}

static void kb_submit(sp_game_t *g) {
    if (g->kb_target == 0) {
        if (g->kb_len > 0) sp_net_send_chat(g, g->kb_buf, 0);
        g->ui_mode = UI_NONE;
    } else if (g->kb_target == 1) {
        if (g->kb_len > 0) sp_npc_reply_text(g, g->active_npc, g->kb_buf);
        g->ui_mode = UI_NPC_CHAT;
    } else if (g->kb_target == 2) {
        snprintf(g->join_ip_str, sizeof(g->join_ip_str), "%.19s", g->kb_buf);
        sp_net_join_str(g, g->join_ip_str);
        g->ui_mode = UI_LAN_LOBBY;
    } else if (g->kb_target == 3 || g->kb_target == 4) {
        if (g->kb_len > 0) {
            snprintf(g->player_name, sizeof(g->player_name), "%.14s", g->kb_buf);
            sp_world_save_name(g);
            sp_world_save_game(g);
            char nmsg[84];
            snprintf(nmsg, sizeof(nmsg), "Saved name '%s' (auto-reused next launch!)", g->player_name);
            sp_world_toast(g, nmsg);
        }
        g->ui_mode = (g->kb_target == 4) ? UI_SET_HERO : UI_LAN_LOBBY;
    }
}

/* ── HUD Layout Geometry Helpers ────────────────────────────────────────── */
typedef struct { int x, y, w, h; } rect_t;

static bool pt_in(rect_t r, int x, int y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static bool same_drop_area_ui(const sp_game_t *g, const sp_drop_t *d) {
    if (!d || !d->active || d->zone != (uint8_t)g->zone) return false;
    if (g->is_custom_map) return strcmp(d->map_file, g->custom_map_file) == 0;
    return d->map_file[0] == '\0';
}

static void consume_5_equip_pieces(sp_game_t *g, bool prefer_weap) {
    int need = 5;
    int *first = prefer_weap ? &g->equip_weap_pieces : &g->equip_armor_pieces;
    int *second = prefer_weap ? &g->equip_armor_pieces : &g->equip_weap_pieces;
    int take = (*first < need) ? *first : need;
    *first -= take;
    need -= take;
    if (need > 0) {
        int take2 = (*second < need) ? *second : need;
        *second -= take2;
    }
}

static const char *class_name_str(sp_class_t c) {
    static const char *names[CLASS_COUNT] = { "Fighter", "Archmage", "Priestess", "Paladin", "Gadgeteer", "Ranger", "Boxer" };
    return (c < CLASS_COUNT) ? names[c] : "Fighter";
}

static void get_hud_rects(const sp_game_t *g, rect_t *btn_hit, rect_t *btn_act,
                          rect_t *btn_chat, rect_t *btn_emote, rect_t *btn_lan,
                          rect_t *btn_map, rect_t *btn_caml, rect_t *btn_camr,
                          int *pad_cx, int *pad_cy, int *pad_r) {
    int W = g->fb_w, H = g->fb_h;
    int bw = (W >= 800) ? 94 : 72;
    int bh = (W >= 800) ? 44 : 34;

    /* Unified Bottom-Right Controls: CHAT (only non-Start overlay), JUMP [B], Unified ACT/ATTACK [A]! */
    *btn_hit   = (rect_t){ W - bw - 14,       H - bh - 14,      bw, bh };
    *btn_act   = (rect_t){ W - bw * 2 - 24,   H - bh - 14,      bw, bh };
    *btn_emote = (rect_t){ -999, -999, 0, 0 };
    *btn_chat  = (rect_t){ W - bw - 14,       H - bh * 2 - 24,  bw, bh };
    *btn_map   = (rect_t){ W - 122,           10,               110, 106 };
    *btn_lan   = (rect_t){ -999, -999, 0, 0 };
    *btn_caml  = (rect_t){ W - 122,           124,              52,  32 };
    *btn_camr  = (rect_t){ W - 64,            124,              52,  32 };

    *pad_r  = (H >= 500) ? 58 : 42;
    *pad_cx = 18 + *pad_r;
    *pad_cy = H - 18 - *pad_r;
}

/* ── Draw Floating 3D Balloons, Enemy HP Bars, Party & HUD ──────────────── */
void sp_ui_draw_hud_and_world_labels(sp_game_t *g) {
    int W = g->fb_w, H = g->fb_h;
    uint16_t *fb = g->fb;

    /* 1. Project 3D Floating 50%-Transparent Speech Balloons for NPCs */
    for (int i = 0; i < g->nnpcs && i < SP_MAX_NPCS; i++) {
        sp_npc_t *n = &g->npcs[i];
        if (n->zone != g->zone || sp_followers_is_npc_recruited(g, i)) continue;
        if (n->sched_state == 2 || n->sched_state == 5) continue;
        float sx, sy, depth;
        float ny_off = (n->sched_state == 3) ? 2.0f : 2.35f;
        if (e3d_project_world(g->e3d, n->x, n->y + ny_off, n->z, &sx, &sy, &depth) && depth > 0.5f && depth < 42.0f) {
            if (n->sched_state == 3) {
                char ttag[36];
                snprintf(ttag, sizeof(ttag), "%s (Tent Zzz)", n->name);
                int nw = (int)strlen(ttag) * 6 + 10;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(18, 28, 46));
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 5, (int)sy - 9, ttag, sp_rgb565(186, 224, 255), 1);
            } else if (n->balloon_timer > 0.0f) {
                sp_ui_draw_balloon_50(fb, W, H, (int)sx, (int)sy, n->name, n->balloon, sp_rgb565(255, 214, 92));
            } else if (depth < 24.0f) {
                /* Crisp high-contrast NPC nameplate */
                int nw = (int)strlen(n->name) * 6 + 10;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(14, 24, 40));
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 5, (int)sy - 9, n->name, sp_rgb565(255, 232, 128), 1);
            }
        }
    }

    /* 2. Project Local AI Party Followers' Nameplates & 50%-Transparent Speech Balloons! */
    for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
        sp_follower_t *f = &g->followers[i];
        if (!f->active) continue;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, f->x, f->y + 2.35f, f->z, &sx, &sy, &depth) && depth > 0.5f && depth < 50.0f) {
            if (f->balloon_timer > 0.0f) {
                sp_ui_draw_balloon_50(fb, W, H, (int)sx, (int)sy, f->name, f->balloon, sp_rgb565(120, 245, 160));
            } else {
                char tag[28];
                snprintf(tag, sizeof(tag), "%s%s", f->name, f->ko_timer > 0.0f ? " [KO]" : "");
                int nw = (int)strlen(tag) * 6 + 12;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(18, 48, 34));
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 6, (int)sy - 9, tag, sp_rgb565(142, 252, 182), 1);
            }
        }
    }

    /* 2b. Project Remote LAN Party Members & Host-Synced Followers! */
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        sp_peer_t *pr = &g->peers[i];
        if (!pr->active || i == g->my_slot || pr->zone != (uint8_t)g->zone) continue;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, pr->x, pr->y + 2.35f, pr->z, &sx, &sy, &depth) && depth > 0.5f && depth < 55.0f) {
            uint16_t bcol = pr->is_bot ? sp_rgb565(120, 245, 160) : sp_rgb565(96, 224, 255);
            if (pr->balloon_timer > 0.0f) {
                sp_ui_draw_balloon_50(fb, W, H, (int)sx, (int)sy, pr->name, pr->balloon, bcol);
            } else {
                int nw = (int)strlen(pr->name) * 6 + 12;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(16, 42, 68));
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 6, (int)sy - 9, pr->name, bcol, 1);
            }
        }
    }

    /* 3. Local Player's Own 50%-Transparent Speech Balloon */
    if (g->my_balloon_t > 0.0f) {
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, g->px, g->py + 2.4f, g->pz, &sx, &sy, &depth) && depth > 0.5f) {
            sp_ui_draw_balloon_50(fb, W, H, (int)sx, (int)sy, g->player_name, g->my_balloon, sp_rgb565(120, 245, 160));
        }
    }

    /* 4. Enemy Health Bars (for damaged enemies or bosses) */
    for (int i = 0; i < SP_MAX_ENEMIES; i++) {
        sp_enemy_t *e = &g->enemies[i];
        if (!e->active || e->state == 4) continue;
        if (!e->is_boss && e->hp == e->max_hp) continue;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, e->x, e->y + (e->is_boss ? 3.2f : 2.1f), e->z, &sx, &sy, &depth) && depth > 0.5f && depth < 36.0f) {
            int bw = e->is_boss ? 92 : 44;
            int bx = (int)sx - bw / 2, by = (int)sy - 8;
            fill_rect(fb, W, H, bx - 1, by - 1, bw + 2, 8, sp_rgb565(16, 16, 24));
            int fw = (e->hp * bw) / (e->max_hp > 0 ? e->max_hp : 1);
            fill_rect(fb, W, H, bx, by, fw, 6, e->is_boss ? sp_rgb565(255, 152, 42) : sp_rgb565(236, 76, 68));
            if (e->is_boss || e->kind == EN_SPIDER_MB || e->kind == EN_MERFOLK_MB || e->kind == EN_VAMPIRE) {
                const char *bn = (e->kind == EN_DREAD_LANCER) ? "DREAD LANCER" :
                                 (e->kind == EN_DK_CAPTAIN)   ? "DREAD CAPTAIN" :
                                 (e->kind == EN_SPIDER_BOSS)  ? "SPIDER QUEEN" :
                                 (e->kind == EN_SPIDER_MB)    ? "GIANT BROOD SPIDER" :
                                 (e->kind == EN_MERFOLK_BOSS) ? "ABYSSAL TIDE LORD" :
                                 (e->kind == EN_MERFOLK_MB)   ? "MERFOLK WARLORD" :
                                 (e->kind == EN_VAMPIRE)      ? "VAMPIRE LORD" :
                                 (e->kind == EN_WEREWOLF)     ? "ALPHA DIRE WEREWOLF" :
                                 (e->kind == EN_GOBLIN)       ? "SWAMP GOBLIN KING" :
                                 (e->kind == EN_FERAL_ZOMBIE) ? "BOG ROT COLOSSUS" :
                                 (e->kind == EN_SLIME_GREEN || e->kind == EN_SLIME_BLUE) ? "GIANT FOREST SLIME" :
                                 (e->kind == EN_BIG_BAD)      ? "MALAKOR, HOLLOW SOVEREIGN" :
                                 (e->kind == EN_SKEL_ARCHER)  ? "DREAD BONE SNIPER" : "BONE WARDEN";
                sp_ui_draw_text(fb, W, H, bx, by - 11, bn, sp_rgb565(255, 224, 96), 1);
            }
        }
    }

    /* 4b. Project 3D Labels for Ferry Boats & Docks (visible from 65m away!), Loot Pouches & Forge! */
    if (!g->sailing) {
        for (int i = 0; i < g->nprops; i++) {
            const sp_prop_t *pr = &g->props[i];
            if (pr->kind == PROP_STEAMPUNK_ENTRY) {
                const char *st = "STEAMPUNK UNDER-RAIL [A]";
                float sx, sy, depth;
                if (e3d_project_world(g->e3d, pr->x, pr->y + 5.6f, pr->z, &sx, &sy, &depth) && depth > 0.5f && depth < 68.0f) {
                    int nw = (int)strlen(st) * 6 + 14;
                    fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(34, 24, 14));
                    draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(242, 188, 72), 1);
                    sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 7, (int)sy - 10, st, sp_rgb565(255, 232, 142), 1);
                }
                continue;
            }
            if (pr->kind != PROP_FERRY_BOAT) continue;
            const char *flbl = (pr->variant < g->nportals) ? g->portals[pr->variant].label : "Free Ferry";
            char ft[44];
            snprintf(ft, sizeof(ft), "%s [A]", flbl);
            float sx, sy, depth;
            if (e3d_project_world(g->e3d, pr->x, pr->y + 5.55f, pr->z, &sx, &sy, &depth) && depth > 0.5f && depth < 68.0f) {
                int nw = (int)strlen(ft) * 6 + 14;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(12, 34, 64));
                draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(255, 224, 96), 1);
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 7, (int)sy - 10, ft, sp_rgb565(168, 246, 255), 1);
            }
        }
    }
    /* 4c. Floating 3D Boarding Prompt above the 2-Car Steam Train when stopped at platform! */
    if (g->has_train && g->train_state == 2 && !g->player_on_train) {
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, g->train_x - 2.4f, 3.25f, g->train_z, &sx, &sy, &depth) && depth > 0.5f && depth < 50.0f) {
            char tl[44];
            snprintf(tl, sizeof(tl), "BOARD STEAM TRAIN [A] (%ds)", (int)g->train_timer + 1);
            int nw = (int)strlen(tl) * 6 + 14;
            fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(36, 22, 12));
            draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 14, nw, 16, sp_rgb565(255, 214, 78), 1);
            sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 7, (int)sy - 10, tl, sp_rgb565(255, 244, 178), 1);
        }
    }
    for (int i = 0; i < SP_MAX_DROPS; i++) {
        const sp_drop_t *d = &g->drops[i];
        if (!d->active) continue;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, d->x, d->y + 1.15f, d->z, &sx, &sy, &depth) && depth > 0.5f && depth < 20.0f) {
            const char *lt = "LOOT [A]";
            int nw = (int)strlen(lt) * 6 + 10;
            fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(34, 24, 12));
            draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(255, 214, 86), 1);
            sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 5, (int)sy - 9, lt, sp_rgb565(255, 236, 132), 1);
        }
    }
    if (same_drop_area_ui(g, &g->death_pack)) {
        const sp_drop_t *dp = &g->death_pack;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, dp->x, dp->y + 1.85f, dp->z, &sx, &sy, &depth) && depth > 0.5f && depth < 55.0f) {
            const char *dt = "YOUR GEAR [A]";
            int nw = (int)strlen(dt) * 6 + 12;
            fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 13, nw, 15, sp_rgb565(12, 34, 58));
            draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 13, nw, 15, sp_rgb565(120, 248, 255), 1);
            sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 6, (int)sy - 9, dt, sp_rgb565(255, 255, 255), 1);
        }
    }
    if (g->zone == ZONE_ISLAND) {
        for (int i = 0; i < g->nprops; i++) {
            const sp_prop_t *pr = &g->props[i];
            const char *ot = NULL;
            float ly = 2.35f;
            if (pr->kind == PROP_ONSEN_POOL) { ot = "Hot Springs (15G) [A]"; ly = 2.35f; }
            else if (pr->kind == PROP_ROCKET) {
                ot = (g->rocket_state == 3) ? "REASSEMBLING ROCKET..." :
                     (g->has_rocket_ticket ? "LAUNCH ROCKET! [A]" : "AETHER ROCKET (25G) [A]");
                ly = 6.8f + g->rocket_alt;
            } else if (pr->kind == PROP_AIRLOCK) {
                ot = "RETURN POD TO COAST [A]";
                ly = 3.7f;
            }
            if (!ot) continue;
            float sx, sy, depth;
            if (e3d_project_world(g->e3d, pr->x, pr->y + ly, pr->z, &sx, &sy, &depth) && depth > 0.5f && depth < 38.0f) {
                int nw = (int)strlen(ot) * 6 + 10;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(12, 42, 54));
                draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(120, 248, 255), 1);
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 5, (int)sy - 9, ot, sp_rgb565(224, 252, 255), 1);
            }
        }
    }
    if (g->zone == ZONE_INN && g->interior_kind == PROP_FORGE) {
        for (int i = 0; i < g->nprops; i++) {
            const sp_prop_t *pr = &g->props[i];
            const char *ft = NULL;
            float ly = 1.65f;
            if (pr->kind == PROP_ANVIL) { ft = "Torg (Smith) [A]"; ly = 1.9f; }
            else if (pr->kind == PROP_BARREL_WEAP)  { ft = "WEAPONS (0G) [A]"; }
            else if (pr->kind == PROP_BARREL_ARMOR) { ft = "WEARABLES (0G) [A]"; }
            if (!ft) continue;
            float sx, sy, depth;
            if (e3d_project_world(g->e3d, pr->x, pr->y + ly, pr->z, &sx, &sy, &depth) && depth > 0.5f && depth < 24.0f) {
                int nw = (int)strlen(ft) * 6 + 10;
                fill_rect_50(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(24, 20, 34));
                draw_rect_border(fb, W, H, (int)sx - nw / 2, (int)sy - 12, nw, 13, sp_rgb565(255, 198, 86), 1);
                sp_ui_draw_text(fb, W, H, (int)sx - nw / 2 + 5, (int)sy - 9, ft, sp_rgb565(255, 236, 152), 1);
            }
        }
    }

    /* 5. Floating Damage / Loot Popups */
    for (int i = 0; i < SP_MAX_FLOATS; i++) {
        sp_float_t *f = &g->floats[i];
        if (!f->active) continue;
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, f->x, f->y, f->z, &sx, &sy, &depth) && depth > 0.5f) {
            sp_ui_draw_text(fb, W, H, (int)sx - 18, (int)sy - 10, f->text, f->color, 2);
        }
    }

    /* ── 6. Fantasy Wood & Brass RPG Top-Left Status Card (HP, Shared XP, Stamina, Gold, Coffee) ── */
    uint16_t hud_wood = sp_rgb565(56, 36, 22);
    uint16_t hud_rim  = sp_rgb565(182, 138, 72);
    uint16_t hud_hi   = sp_rgb565(228, 188, 114);
    uint16_t hud_parch = sp_rgb565(84, 58, 36);
    draw_rpg_panel(fb, W, H, 10, 10, 216, 78, hud_wood, hud_rim, hud_hi, true, true);
    /* HP bar */
    int hpw = (g->hp * 194) / (g->max_hp > 0 ? g->max_hp : 1);
    draw_rpg_bar(fb, W, H, 21, 17, 194, 13, hpw,
                 sp_rgb565(38, 18, 18), sp_rgb565(56, 184, 96), sp_rgb565(124, 232, 148));
    char buf[64];
    snprintf(buf, sizeof(buf), "HP %d/%d  Lv.%d", g->hp, g->max_hp, g->level > 0 ? g->level : 1);
    sp_ui_draw_text(fb, W, H, 26, 20, buf, sp_rgb565(255, 250, 236), 1);
    /* Shared Party XP Bar */
    int xpn = g->xp_next > 0 ? g->xp_next : 100;
    int xpw = (g->xp * 194) / xpn;
    draw_rpg_bar(fb, W, H, 21, 33, 194, 10, xpw,
                 sp_rgb565(20, 30, 48), sp_rgb565(54, 146, 216), sp_rgb565(122, 206, 255));
    snprintf(buf, sizeof(buf), "XP %d/%d (Shared)", g->xp, xpn);
    sp_ui_draw_text(fb, W, H, 26, 35, buf, sp_rgb565(242, 246, 255), 1);
    /* Stamina Bar (Refilled by Outdoor Camp Tent + Well Rested Buff!) */
    int stmax = (g->max_stamina > 1.0f) ? (int)g->max_stamina : 100;
    int stw = ((int)g->stamina * 194) / stmax;
    draw_rpg_bar(fb, W, H, 21, 46, 194, 11, stw,
                 sp_rgb565(36, 28, 16),
                 g->well_rested_t > 0.0f ? sp_rgb565(74, 218, 176) : sp_rgb565(214, 162, 42),
                 g->well_rested_t > 0.0f ? sp_rgb565(154, 252, 224) : sp_rgb565(252, 218, 108));
    snprintf(buf, sizeof(buf), "ST %d/%d%s", (int)g->stamina, stmax, g->well_rested_t > 0.0f ? " [RESTED]" : "");
    sp_ui_draw_text(fb, W, H, 26, 48, buf, sp_rgb565(255, 252, 240), 1);

    int eq_pcs = g->equip_weap_pieces + g->equip_armor_pieces;
    if (eq_pcs > 0) {
        snprintf(buf, sizeof(buf), "%.7s %dG COF:%d EQ:%d/5", class_name_str(g->hero_class), g->gold, g->coffee, eq_pcs);
    } else {
        snprintf(buf, sizeof(buf), "%s  %dG  COF:%d", class_name_str(g->hero_class), g->gold, g->coffee);
    }
    sp_ui_draw_text(fb, W, H, 21, 64, buf, sp_rgb565(255, 228, 148), 1);

    /* Optional FPS + Live Perf Telemetry ribbon (styled warm wood/brass!) */
    if (g->show_fps) {
        const e3d_stats *st = g->e3d ? e3d_get_stats(g->e3d) : NULL;
        if (st) {
            if (g->target_fps > 0)
                snprintf(buf, sizeof(buf), "%.0f/%d FPS %d%% G:%dms R:%dms T:%d",
                         g->fps, (int)g->target_fps, g->active_rscale, st->t_geom_us / 1000, st->t_raster_us / 1000, st->tris_drawn);
            else
                snprintf(buf, sizeof(buf), "%.0f FPS %d%% G:%dms R:%dms T:%d",
                         g->fps, g->active_rscale, st->t_geom_us / 1000, st->t_raster_us / 1000, st->tris_drawn);
        } else {
            snprintf(buf, sizeof(buf), "%.0f FPS  %d%% %s", g->fps, g->active_rscale, g->aa_mode ? "AA" : "");
        }
        draw_rpg_panel(fb, W, H, 10, 92, 236, 18, hud_parch, hud_rim, hud_hi, true, false);
        sp_ui_draw_text(fb, W, H, 16, 97, buf, sp_rgb565(252, 236, 196), 1);
    }

    /* Unified Party Roster Strip (Beveled Leather/Bronze Plates w/ Class Emblem!) */
    {
        int py = g->show_fps ? 115 : 94;
        static const char *st_tag[3] = { "FLW", "ATK", "HLD" };
        for (int i = 0; i < SP_MAX_PARTY; i++) {
            if (i == g->my_slot || !g->peers[i].active) continue;
            uint16_t bar_c = g->peers[i].is_bot ? sp_rgb565(92, 214, 138) : sp_rgb565(82, 196, 242);
            uint16_t bar_hi = g->peers[i].is_bot ? sp_rgb565(156, 248, 188) : sp_rgb565(162, 232, 255);
            draw_rpg_panel(fb, W, H, 10, py, 216, 25, hud_wood, hud_rim, hud_hi, true, false);
            int mhp = g->peers[i].max_hp > 0 ? g->peers[i].max_hp : 100;
            int fw = ((int)g->peers[i].hp * 194) / mhp;
            draw_rpg_bar(fb, W, H, 15, py + 17, 194, 5, fw, sp_rgb565(34, 18, 16), bar_c, bar_hi);
            /* Small brass shield emblem on right */
            fill_rect(fb, W, H, 212, py + 5, 9, 10, sp_rgb565(168, 126, 62));
            fill_rect(fb, W, H, 214, py + 7, 5, 6, bar_c);
            char ptag[8];
            if (g->peers[i].is_bot) snprintf(ptag, sizeof(ptag), "[AI]");
            else snprintf(ptag, sizeof(ptag), "[P%d]", i + 1);
            snprintf(buf, sizeof(buf), "%s %.12s (%.7s)",
                     ptag, g->peers[i].name, class_name_str((sp_class_t)g->peers[i].hero_class));
            sp_ui_draw_text(fb, W, H, 16, py + 6, buf, sp_rgb565(252, 242, 222), 1);
            py += 28;
        }
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
            sp_follower_t *f = &g->followers[i];
            if (!f->active) continue;
            draw_rpg_panel(fb, W, H, 10, py, 216, 25, sp_rgb565(42, 48, 28), hud_rim, hud_hi, true, false);
            int mhp = f->max_hp > 0 ? f->max_hp : 100;
            int fw = (f->hp * 194) / mhp;
            draw_rpg_bar(fb, W, H, 15, py + 17, 194, 5, fw, sp_rgb565(28, 22, 16),
                         sp_rgb565(84, 218, 134), sp_rgb565(156, 252, 186));
            fill_rect(fb, W, H, 212, py + 5, 9, 10, sp_rgb565(168, 126, 62));
            fill_rect(fb, W, H, 214, py + 7, 5, 6, sp_rgb565(96, 232, 148));
            snprintf(buf, sizeof(buf), "[AI] %s %.5s %s", f->name, class_name_str(f->hero_class),
                     st_tag[g->follower_stance < 3 ? g->follower_stance : 0]);
            sp_ui_draw_text(fb, W, H, 16, py + 6, buf, sp_rgb565(242, 255, 232), 1);
            py += 28;
        }
    }

    /* ── 7. Unified Top-Center Stack (ZERO OVERLAP: Compass -> Goal -> Status Ribbon -> Zone/Rail!) ── */
    int cx = W / 2;
    int top_stack_y = 6;
    /* ── 7a. TOP-CENTER WOOD & BRASS COMPASS BAR WITH GOAL POINTER! ─────── */
    if (g->zone == ZONE_ISLAND && !g->sailing && g->train_ride_cam == 0 && g->rocket_cam_mode == 0) {
        static const char *st_maps[8] = {
            "western_archipelago.spmap", "southern_island.spmap", "continent.spmap",
            "continent.spmap", "continent.spmap", "continent.spmap", "continent.spmap", "continent.spmap"
        };
        static const float st_x[8] = { 228.0f, 158.0f, 178.0f, 240.0f, 472.0f, 550.0f, 532.0f, 248.0f };
        static const float st_z[8] = { 196.0f, 124.0f, 266.0f, 102.0f, 225.0f,  26.0f, 408.0f, 396.0f };
        static const char *st_lbl[8] = {
            "Ch1: Seafoa Story NPC (Tide Seal)",
            "Ch2: Mirehaven Vesper (Dusk Seal)",
            "Ch3: Ironspire Cogswell (Gear Seal)",
            "Ch4: Highkeep Baron (Oath Seal)",
            "Ch5: Silverleaf Lyra (Heartwood Seal)",
            "Ch6: Yukimi Hana (Frost-Spring Seal)",
            "Ch7: Khem-Sands Oracle (Sun Seal)",
            "Ch8: VOID RIFT -> Fight MALAKOR!"
        };
        static const char *rd_maps[6] = {
            "continent.spmap", "continent.spmap", "continent.spmap",
            "continent.spmap", "continent.spmap", "southern_island.spmap"
        };
        static const char *rd_dng[6] = {
            "rd_ironspire_vault.spmap", "rd_highkeep_keep.spmap", "rd_silverleaf_den.spmap",
            "rd_yukimi_grotto.spmap",   "rd_khem_tomb.spmap",     "rd_vampire_crypt.spmap"
        };
        static const float rd_x[6] = {  76.0f, 268.0f, 572.0f, 566.0f, 568.0f,  98.0f };
        static const float rd_z[6] = { 184.0f,  18.0f, 256.0f,  86.0f, 326.0f, 256.0f };
        static const char *rd_lbl[6] = {
            "Radial: Sunken Foundry Vault",
            "Radial: Blackcrag Ruined Bastion",
            "Radial: Web-Choked Hollow Cavern",
            "Radial: Frostbite Crystal Grotto",
            "Radial: Sunken Pharaoh's Crypt",
            "Radial: Howling Bog Catacombs"
        };

        const char *want_map = st_maps[g->story_stage < 8 ? g->story_stage : 7];
        float gx = st_x[g->story_stage < 8 ? g->story_stage : 7];
        float gz = st_z[g->story_stage < 8 ? g->story_stage : 7];
        char glbl[64];
        if (g->active_goal >= 1 && g->active_goal <= 6) {
            int ri = (int)g->active_goal - 1;
            want_map = rd_maps[ri];
            gx = rd_x[ri]; gz = rd_z[ri];
            snprintf(glbl, sizeof(glbl), "%s", rd_lbl[ri]);
            if (g->is_custom_map && strstr(g->custom_map_file, rd_dng[ri]) != NULL) {
                want_map = g->custom_map_file;
                for (int ei = 0; ei < SP_MAX_ENEMIES; ei++) {
                    if (g->enemies[ei].active && g->enemies[ei].is_boss) {
                        gx = g->enemies[ei].x; gz = g->enemies[ei].z;
                        snprintf(glbl, sizeof(glbl), "DEFEAT DUNGEON BOSS!");
                        break;
                    }
                }
            }
        } else {
            int stg = (g->story_stage < 8) ? (int)g->story_stage : 7;
            snprintf(glbl, sizeof(glbl), "%s", st_lbl[stg]);
            if (g->is_custom_map && strstr(g->custom_map_file, "sovereign_citadel") != NULL) {
                want_map = g->custom_map_file;
                gx = 48.0f; gz = 24.0f;
                for (int ei = 0; ei < SP_MAX_ENEMIES; ei++) {
                    if (g->enemies[ei].active && g->enemies[ei].kind == EN_BIG_BAD) {
                        gx = g->enemies[ei].x; gz = g->enemies[ei].z;
                        break;
                    }
                }
                snprintf(glbl, sizeof(glbl), "DEFEAT MALAKOR, HOLLOW SOVEREIGN!");
            }
        }

        const char *cur_map = g->is_custom_map ? g->custom_map_file : "";
        if (want_map[0] && strstr(cur_map, want_map) == NULL) {
            if (strstr(cur_map, "western_archipelago") != NULL) {
                gx = 244.0f; gz = 286.0f;
                snprintf(glbl, sizeof(glbl), "Travel -> Ferry to Vampire Mire");
                for (int pi = 0; pi < g->nportals; pi++) {
                    if (strstr(g->portals[pi].target_map, "southern_island") != NULL) {
                        gx = g->portals[pi].x; gz = g->portals[pi].z; break;
                    }
                }
            } else if (strstr(cur_map, "southern_island") != NULL) {
                if (strstr(want_map, "continent") != NULL) {
                    gx = 296.0f; gz = 236.0f;
                    snprintf(glbl, sizeof(glbl), "Travel -> Steam Rail to Continent");
                } else {
                    gx = 191.0f; gz = 89.0f;
                    snprintf(glbl, sizeof(glbl), "Travel -> Ferry to Archipelago");
                }
            } else if (strstr(cur_map, "continent") != NULL) {
                gx = 154.0f; gz = 247.0f;
                snprintf(glbl, sizeof(glbl), "Travel -> Steam Rail to Mire/Isles");
            } else if (g->nportals > 0) {
                gx = g->portals[0].x; gz = g->portals[0].z;
                snprintf(glbl, sizeof(glbl), "Exit -> %s", g->portals[0].label);
            }
        }

        int cw = (W >= 800) ? 344 : 236;
        int cx0 = cx - cw / 2, cy0 = top_stack_y;
        draw_rpg_panel(fb, W, H, cx0, cy0, cw, 22, hud_wood, hud_rim, hud_hi, true, true);
        fill_rect(fb, W, H, cx, cy0 + 3, 1, 5, sp_rgb565(255, 242, 186));

        static const char *c_lbls[8] = { "E", "SE", "S", "SW", "W", "NW", "N", "NE" };
        static const float c_degs[8] = { 0.0f, 45.0f, 90.0f, 135.0f, 180.0f, 225.0f, 270.0f, 315.0f };
        float px_per_deg = (float)(cw - 28) / 140.0f;
        for (int ci = 0; ci < 8; ci++) {
            float rel = c_degs[ci] - g->cam_yaw;
            while (rel >  180.0f) rel -= 360.0f;
            while (rel < -180.0f) rel += 360.0f;
            if (rel >= -66.0f && rel <= 66.0f) {
                int tx = cx + (int)(rel * px_per_deg);
                int tw = (int)strlen(c_lbls[ci]) * 6;
                uint16_t cc = (ci == 6) ? sp_rgb565(255, 228, 102) : sp_rgb565(234, 214, 178);
                sp_ui_draw_text(fb, W, H, tx - tw / 2, cy0 + 7, c_lbls[ci], cc, 1);
            }
        }

        if (g->active_goal == 7) {
            char gsub[84];
            snprintf(gsub, sizeof(gsub), "GOTTA READ THEM ALL: %d/%d Found  |  Tickets: %d [G]",
                     sp_plaques_found_count(g), SP_PLAQUE_COUNT, (int)g->follower_tickets);
            int gsw = (int)strlen(gsub) * 6 + 18;
            if (gsw > W - 360) gsw = W - 360;
            draw_rpg_panel(fb, W, H, cx - gsw / 2, cy0 + 24, gsw, 18, hud_parch, hud_rim, hud_hi, true, false);
            sp_ui_draw_text(fb, W, H, cx - gsw / 2 + 9, cy0 + 29, gsub, sp_rgb565(255, 232, 138), 1);
        } else {
            float gdx = gx - g->px, gdz = gz - g->pz;
            float gdist = sqrtf(gdx * gdx + gdz * gdz);
            float tdeg = atan2f(gdz, gdx) * (180.0f / 3.1415926f);
            float grel = tdeg - g->cam_yaw;
            while (grel >  180.0f) grel -= 360.0f;
            while (grel < -180.0f) grel += 360.0f;
            int gpx = cx + (int)(grel * px_per_deg);
            if (grel < -64.0f) {
                sp_ui_draw_text(fb, W, H, cx0 + 7, cy0 + 7, "<<", sp_rgb565(255, 236, 108), 1);
            } else if (grel > 64.0f) {
                sp_ui_draw_text(fb, W, H, cx0 + cw - 20, cy0 + 7, ">>", sp_rgb565(255, 236, 108), 1);
            } else {
                fill_rect(fb, W, H, gpx - 5, cy0 + 5, 11, 11, sp_rgb565(34, 22, 12));
                fill_rect(fb, W, H, gpx - 3, cy0 + 7,  7,  7, sp_rgb565(255, 214, 68));
                fill_rect(fb, W, H, gpx - 1, cy0 + 9,  3,  3, sp_rgb565(255, 252, 230));
            }

            char gsub[84];
            snprintf(gsub, sizeof(gsub), "%s (%dm) [G]", glbl, (int)gdist);
            int gsw = (int)strlen(gsub) * 6 + 18;
            if (gsw > W - 360) gsw = W - 360;
            draw_rpg_panel(fb, W, H, cx - gsw / 2, cy0 + 24, gsw, 18, hud_parch, hud_rim, hud_hi, true, false);
            sp_ui_draw_text(fb, W, H, cx - gsw / 2 + 9, cy0 + 29, gsub, sp_rgb565(255, 238, 176), 1);
        }
        top_stack_y = cy0 + 45;
    }

    /* ── 7b. Unified Non-Overlapping Status Ribbon (Torch, Weapon, Sneak, Poison, Death Pack) ── */
    {
        char sline[128];
        sline[0] = '\0';
        int slen = 0;
        bool alert_col = false;
        if (g->death_pack.active) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "DEATH PACK DROPPED!  |  ");
            alert_col = true;
        }
        if (g->poison_t > 0.0f) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "POISON %ds [H]  |  ", (int)g->poison_t + 1);
            alert_col = true;
        }
        if (g->torch_lit) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "TORCH %ds (x%d) [F]  |  ", (int)g->torch_fuel_t + 1, g->torches);
        } else if ((g->e3d && e3d_params_get(g->e3d)->dark_halo) || g->is_underground) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "TORCH x%d [F]  |  ", g->torches);
        }
        if (g->sneaking) {
            const char *stxt = (g->stealth_state == 0) ? "HIDDEN 2.5x" :
                               (g->stealth_state == 1) ? "CAUTION" : "DETECTED!";
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "SNEAK:%s %d%%  |  ", stxt, g->stealth_vis);
        }
        if (!g->weapon_armed) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "UNARMED [U/X]  |  ");
        }
        if (g->sprinting) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "SPRINT >>  |  ");
        }
        if (g->well_rested_t > 0.0f) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "RESTED %dm%02ds  |  ",
                             (int)g->well_rested_t / 60, (int)g->well_rested_t % 60);
        }
        if (g->audio_mode == 3) {
            slen += snprintf(sline + slen, sizeof(sline) - (size_t)slen, "MUTED  |  ");
        }
        /* Trim trailing "  |  " */
        if (slen >= 5 && strcmp(sline + slen - 5, "  |  ") == 0) {
            sline[slen - 5] = '\0';
            slen -= 5;
        }
        if (slen > 0) {
            int sw = slen * 6 + 18;
            if (sw > W - 360) sw = W - 360;
            uint16_t sbg = alert_col ? sp_rgb565(82, 24, 34) : hud_wood;
            uint16_t srim = alert_col ? sp_rgb565(242, 168, 72) : hud_rim;
            draw_rpg_panel(fb, W, H, cx - sw / 2, top_stack_y, sw, 18, sbg, srim, hud_hi, true, false);
            sp_ui_draw_text(fb, W, H, cx - sw / 2 + 9, top_stack_y + 5, sline,
                            alert_col ? sp_rgb565(255, 244, 172) : sp_rgb565(246, 232, 198), 1);
            top_stack_y += 21;
        }
    }

    if (g->zone_banner_t > 0.0f) {
        const char *ttl = "SPRAWL ISLE";
        if (g->zone == ZONE_ISLAND) {
            ttl = (g->is_custom_map && g->custom_map_name[0]) ? g->custom_map_name : "SPRAWL ISLE";
        } else if (g->zone == ZONE_INN) {
            ttl = g->interior_title[0] ? g->interior_title : "FOUR BUNKS INN";
        } else {
            snprintf(buf, sizeof(buf), "%s (%s)", sp_style_name(g->mission_style), sp_diff_name(g->mission_diff));
            ttl = buf;
        }
        int isc = ((int)strlen(ttl) > 22) ? 1 : 2;
        int tw_px = (int)strlen(ttl) * (isc == 2 ? 12 : 6);
        int bw = tw_px + 30;
        if (bw < 240) bw = 240;
        if (bw > W - 340) bw = W - 340;
        int bh = (isc == 2) ? 44 : 36;
        draw_rpg_panel(fb, W, H, cx - bw / 2, top_stack_y, bw, bh, hud_wood, hud_rim, hud_hi, true, true);
        sp_ui_draw_text(fb, W, H, cx - tw_px / 2, top_stack_y + 6, ttl, sp_rgb565(255, 228, 128), isc);
        int hh = (int)g->time_of_day;
        int mm = (int)((g->time_of_day - (float)hh) * 60.0f);
        char dline[64];
        snprintf(dline, sizeof(dline), "Day %d  %02d:%02d  %s", g->day_count, hh, mm, sp_weather_name(g->weather));
        int dw = (int)strlen(dline) * 6;
        sp_ui_draw_text(fb, W, H, cx - dw / 2, top_stack_y + bh - 14, dline, sp_rgb565(234, 218, 186), 1);
        top_stack_y += bh + 4;
    }

    /* Steampunk Underground Rail Live Timetable Strip (always cleanly below stack — zero collision!) */
    if (g->has_train && g->train_ride_cam == 0) {
        int ty = top_stack_y;
        char tmsg[80];
        if (g->train_state == 0) {
            int rem = (int)g->train_timer + 1;
            snprintf(tmsg, sizeof(tmsg), "STEAM RAIL -> %s  |  Next Train: %d:%02d", g->train_dest_name, rem / 60, rem % 60);
        } else if (g->train_state == 1) {
            snprintf(tmsg, sizeof(tmsg), "WHOO-WHOO! 2-Car Steam Train pulling in!");
        } else if (g->train_state == 2) {
            snprintf(tmsg, sizeof(tmsg), "BOARDING -> %s! Walk to carts & press [A] (%ds)", g->train_dest_name, (int)g->train_timer + 1);
        } else if (g->train_state == 4) {
            snprintf(tmsg, sizeof(tmsg), "Passengers disembarking! Train departs in %ds", (int)g->train_timer + 1);
        } else {
            snprintf(tmsg, sizeof(tmsg), "Steam Train pulling away! Returns in ~2:00");
        }
        int tw = (int)strlen(tmsg) * 6 + 24;
        if (tw > W - 340) tw = W - 340;
        draw_rpg_panel(fb, W, H, cx - tw / 2, ty, tw, 22, sp_rgb565(58, 36, 18), sp_rgb565(222, 168, 66), hud_hi, true, false);
        sp_ui_draw_text(fb, W, H, cx - tw / 2 + 12, ty + 7, tmsg, sp_rgb565(255, 236, 158), 1);
    }

    /* ── 8. Top-Right Circular Compass-Rose Mini-Map Bezel (Tap = Start Menu) + <CAM/CAM> ─ */
    rect_t b_hit, b_act, b_chat, b_emote, b_lan, b_map, b_caml, b_camr;
    int pad_cx, pad_cy, pad_r;
    get_hud_rects(g, &b_hit, &b_act, &b_chat, &b_emote, &b_lan, &b_map, &b_caml, &b_camr, &pad_cx, &pad_cy, &pad_r);

    /* Cached Mini-Map Bitmap (rebuilt ONLY on zone/map change) */
    int mw = b_map.w - 8, mh = b_map.h - 24;
    if (mw > 160) mw = 160;
    if (mh > 120) mh = 120;
    int mm_cx = b_map.x + b_map.w / 2;
    int mm_cy = b_map.y + 4 + mh / 2;
    int mm_r  = (mw < mh ? mw : mh) / 2;
    /* Circular brass compass-rose outer bezel + cardinal brass prongs */
    draw_disc(fb, W, H, mm_cx, mm_cy, mm_r + 6, sp_rgb565(34, 22, 14));
    draw_disc(fb, W, H, mm_cx, mm_cy, mm_r + 5, sp_rgb565(172, 128, 64));
    draw_disc(fb, W, H, mm_cx, mm_cy, mm_r + 2, sp_rgb565(88, 60, 32));
    draw_disc(fb, W, H, mm_cx, mm_cy, mm_r,     sp_rgb565(18, 42, 74));
    /* 4 Cardinal compass prongs (N/S/E/W) */
    fill_rect(fb, W, H, mm_cx - 3, mm_cy - mm_r - 8, 7, 5, sp_rgb565(228, 188, 102));
    fill_rect(fb, W, H, mm_cx - 3, mm_cy + mm_r + 3, 7, 5, sp_rgb565(182, 138, 72));
    fill_rect(fb, W, H, mm_cx - mm_r - 8, mm_cy - 3, 5, 7, sp_rgb565(182, 138, 72));
    fill_rect(fb, W, H, mm_cx + mm_r + 3, mm_cy - 3, 5, 7, sp_rgb565(182, 138, 72));
    {
        static uint16_t s_mm_buf[160 * 120];
        static int      s_mm_zone = -1, s_mm_w = 0, s_mm_h = 0, s_mm_mw = 0, s_mm_mh = 0;
        static uint32_t s_mm_seed = 0xFFFFFFFFu;
        static bool     s_mm_cmap = false;
        static char     s_mm_file[48] = "";
        if (s_mm_zone != (int)g->zone || s_mm_w != g->map_w || s_mm_h != g->map_h ||
            s_mm_mw != mw || s_mm_mh != mh || s_mm_seed != g->mission_seed ||
            s_mm_cmap != g->is_custom_map || strcmp(s_mm_file, g->custom_map_file) != 0) {
            s_mm_zone = (int)g->zone; s_mm_w = g->map_w; s_mm_h = g->map_h;
            s_mm_mw = mw; s_mm_mh = mh; s_mm_seed = g->mission_seed; s_mm_cmap = g->is_custom_map;
            snprintf(s_mm_file, sizeof(s_mm_file), "%.47s", g->custom_map_file);
            for (int py = 0; py < mh; py++) {
                int tz = (py * g->map_h) / mh;
                uint16_t *dst = &s_mm_buf[py * mw];
                const uint8_t *trow = &g->tiles[tz * g->map_w];
                for (int px = 0; px < mw; px++) {
                    int tx = (px * g->map_w) / mw;
                    uint8_t t = trow[tx];
                    float th = g->heights[tz * g->map_w + tx];
                    uint16_t c;
                    if (t == TILE_OCEAN) c = sp_rgb565(22, 68, 128);
                    else if (th > 13.5f && (t == TILE_GRASS || t == TILE_WILD_GRASS)) c = sp_rgb565(232, 238, 248);
                    else if (t == TILE_SAND) c = sp_rgb565(214, 194, 146);
                    else if (t == TILE_PATH) c = sp_rgb565(198, 184, 152);
                    else if (t == TILE_SPARSE_PATH) c = sp_rgb565(146, 138, 102);
                    else if (t == TILE_FARM) c = sp_rgb565(142, 102, 54);
                    else if (t == TILE_WILD_GRASS) c = sp_rgb565(46, 98, 56);
                    else if (t == TILE_CAVE_FLOOR) c = (g->map_theme == 1) ? sp_rgb565(68, 102, 124) : sp_rgb565(96, 100, 112);
                    else if (t == TILE_CASTLE_FLOOR) c = sp_rgb565(126, 126, 138);
                    else if (t == TILE_WOOD_FLOOR) c = sp_rgb565(148, 102, 60);
                    else if (t >= TILE_WALL_STONE) c = (g->is_underground && g->map_theme == 1) ? sp_rgb565(36, 56, 72) : sp_rgb565(48, 50, 62);
                    else c = sp_rgb565(76, 148, 72);
                    dst[px] = c;
                }
            }
        }
        /* Circular-masked fast row span blit into compass bezel */
        int r2 = mm_r * mm_r;
        int mx0 = b_map.x + 4, my0 = b_map.y + 4;
        for (int py = 0; py < mh; py++) {
            int dy = my0 + py;
            if (dy < 0 || dy >= H) continue;
            int cy_d = dy - mm_cy;
            int rem = r2 - cy_d * cy_d;
            if (rem <= 0) continue;
            int half = (int)sqrtf((float)rem);
            int lx = mm_cx - half, rx = mm_cx + half;
            if (lx < mx0) lx = mx0;
            if (rx > mx0 + mw - 1) rx = mx0 + mw - 1;
            if (rx >= lx) {
                memcpy(&fb[dy * W + lx], &s_mm_buf[py * mw + (lx - mx0)], (size_t)(rx - lx + 1) * sizeof(uint16_t));
            }
        }
    }
    /* Player dot + Ferry Dock Beacons + Party dots + Death Pack marker clipped inside circular bezel */
    int mm_r2 = (mm_r - 2) * (mm_r - 2);
    for (int i = 0; i < g->nportals; i++) {
        if (!sp_ferry_is_portal(&g->portals[i])) continue;
        int ftx = b_map.x + 4 + (int)((g->portals[i].x / (g->map_w * SP_TILE_SIZE)) * mw);
        int ftz = b_map.y + 4 + (int)((g->portals[i].z / (g->map_h * SP_TILE_SIZE)) * mh);
        if ((ftx - mm_cx) * (ftx - mm_cx) + (ftz - mm_cy) * (ftz - mm_cy) <= mm_r2) {
            fill_rect(fb, W, H, ftx - 3, ftz - 3, 7, 7, sp_rgb565(255, 220, 72));
            fill_rect(fb, W, H, ftx - 1, ftz - 1, 3, 3, sp_rgb565(32, 148, 232));
        }
    }
    if (same_drop_area_ui(g, &g->death_pack)) {
        int dtx = b_map.x + 4 + (int)((g->death_pack.x / (g->map_w * SP_TILE_SIZE)) * mw);
        int dtz = b_map.y + 4 + (int)((g->death_pack.z / (g->map_h * SP_TILE_SIZE)) * mh);
        if ((dtx - mm_cx) * (dtx - mm_cx) + (dtz - mm_cy) * (dtz - mm_cy) <= mm_r2)
            fill_rect(fb, W, H, dtx - 2, dtz - 2, 5, 5, sp_rgb565(96, 248, 255));
    }
    int ptx = b_map.x + 4 + (int)((g->px / (g->map_w * SP_TILE_SIZE)) * mw);
    int ptz = b_map.y + 4 + (int)((g->pz / (g->map_h * SP_TILE_SIZE)) * mh);
    if ((ptx - mm_cx) * (ptx - mm_cx) + (ptz - mm_cy) * (ptz - mm_cy) <= mm_r2) {
        fill_rect(fb, W, H, ptx - 3, ptz - 3, 7, 7, sp_rgb565(32, 20, 12));
        fill_rect(fb, W, H, ptx - 2, ptz - 2, 5, 5, sp_rgb565(255, 252, 236));
    }
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        if (i == g->my_slot || !g->peers[i].active || g->peers[i].zone != (uint8_t)g->zone) continue;
        int rx = b_map.x + 4 + (int)((g->peers[i].x / (g->map_w * SP_TILE_SIZE)) * mw);
        int rz = b_map.y + 4 + (int)((g->peers[i].z / (g->map_h * SP_TILE_SIZE)) * mh);
        if ((rx - mm_cx) * (rx - mm_cx) + (rz - mm_cy) * (rz - mm_cy) <= mm_r2)
            fill_rect(fb, W, H, rx - 2, rz - 2, 4, 4, sp_rgb565(96, 228, 255));
    }
    /* Crisp beveled START MENU plaque tucked at bottom of compass bezel */
    draw_rpg_panel(fb, W, H, b_map.x + 4, b_map.y + b_map.h - 21, b_map.w - 8, 20, hud_wood, hud_rim, hud_hi, false, false);
    sp_ui_draw_text(fb, W, H, b_map.x + 25, b_map.y + b_map.h - 15, "START MENU", sp_rgb565(255, 232, 148), 1);

    /* 360-degree Camera Touch Buttons (Beveled Leather & Brass!) */
    draw_rpg_panel(fb, W, H, b_caml.x, b_caml.y, b_caml.w, b_caml.h, hud_wood, hud_rim, hud_hi, true, false);
    draw_rpg_panel(fb, W, H, b_camr.x, b_camr.y, b_camr.w, b_camr.h, hud_wood, hud_rim, hud_hi, true, false);
    sp_ui_draw_text(fb, W, H, b_caml.x + 9, b_caml.y + 12, "< CAM", sp_rgb565(255, 236, 174), 1);
    sp_ui_draw_text(fb, W, H, b_camr.x + 9, b_camr.y + 12, "CAM >", sp_rgb565(255, 236, 174), 1);

    /* ── 9. Bottom-Left Styled Leather & Brass Compass Joystick + Bottom-Right RPG Action Buttons ── */
    draw_ring(fb, W, H, pad_cx, pad_cy, pad_r + 1, sp_rgb565(34, 22, 14));
    draw_ring(fb, W, H, pad_cx, pad_cy, pad_r - 1, sp_rgb565(176, 132, 68));
    draw_ring(fb, W, H, pad_cx, pad_cy, pad_r - 3, sp_rgb565(72, 46, 28));
    /* Cardinal brass tick studs on joystick ring */
    fill_rect(fb, W, H, pad_cx - 2, pad_cy - pad_r - 2, 5, 6, sp_rgb565(232, 192, 108));
    fill_rect(fb, W, H, pad_cx - 2, pad_cy + pad_r - 4, 5, 6, sp_rgb565(232, 192, 108));
    fill_rect(fb, W, H, pad_cx - pad_r - 2, pad_cy - 2, 6, 5, sp_rgb565(232, 192, 108));
    fill_rect(fb, W, H, pad_cx + pad_r - 4, pad_cy - 2, 6, 5, sp_rgb565(232, 192, 108));
    int knob_x = pad_cx + (int)(g->pad_jx * (pad_r - 16));
    int knob_y = pad_cy + (int)(g->pad_jy * (pad_r - 16));
    draw_disc(fb, W, H, knob_x + 1, knob_y + 2, 17, sp_rgb565(26, 16, 10));
    draw_disc(fb, W, H, knob_x, knob_y, 16, sp_rgb565(184, 138, 72));
    draw_disc(fb, W, H, knob_x, knob_y, 13, sp_rgb565(112, 72, 42));
    draw_disc(fb, W, H, knob_x - 3, knob_y - 3, 5, sp_rgb565(168, 118, 72));

    /* Dynamic Unified Context Button (Attack OR Door/NPC/Sign/Loot/Forge/Tent Interact!) + Jump [B] + Chat! */
    const char *act_lbl = "ATTACK [A]";
    bool act_hi = false;
    if (g->has_train && g->train_state == 2 && !g->player_on_train &&
        fabsf(g->px - (g->train_x - 2.8f)) < 8.8f && fabsf(g->pz - g->train_z) < 7.2f) {
        act_lbl = "BOARD [A]"; act_hi = true;
    }
    if (!act_hi && g->in_tent) {
        act_lbl = "PACK [A]"; act_hi = true;
    } else if (g->tent_pitched &&
               (g->px - g->tent_x)*(g->px - g->tent_x) + (g->pz - g->tent_z)*(g->pz - g->tent_z) < 3.2f * 3.2f) {
        act_lbl = "TENT [A]"; act_hi = true;
    }
    if (!act_hi && same_drop_area_ui(g, &g->death_pack) &&
        (g->px - g->death_pack.x)*(g->px - g->death_pack.x) + (g->pz - g->death_pack.z)*(g->pz - g->death_pack.z) < 3.4f * 3.4f) {
        act_lbl = "RETRV [A]"; act_hi = true;
    }
    for (int i = 0; i < SP_MAX_DROPS && !act_hi; i++) {
        if (!g->drops[i].active) continue;
        float dx = g->px - g->drops[i].x, dz = g->pz - g->drops[i].z;
        if (dx * dx + dz * dz < 3.2f * 3.2f) { act_lbl = "LOOT [A]"; act_hi = true; break; }
    }
    if (!act_hi && g->zone == ZONE_INN && (g->px - 16.0f)*(g->px - 16.0f) + (g->pz - 20.6f)*(g->pz - 20.6f) < 2.8f * 2.8f) {
        act_lbl = "EXIT [A]"; act_hi = true;
    } else if (!act_hi && sp_npcs_find_nearest(g, 3.8f) >= 0) {
        act_lbl = "TALK [A]"; act_hi = true;
    } else if (!act_hi && g->zone == ZONE_INN) {
        for (int i = 0; i < g->nprops && !act_hi; i++) {
            sp_prop_t *pr = &g->props[i];
            float dx = g->px - pr->x, dz = g->pz - pr->z;
            float d2 = dx * dx + dz * dz;
            if (pr->kind == PROP_GUILD_DESK && d2 < 4.4f * 4.4f) { act_lbl = "DESK [A]"; act_hi = true; }
            else if (pr->kind == PROP_QUEST_BOARD && d2 < 4.0f * 4.0f) { act_lbl = "GOALS [A]"; act_hi = true; }
            else if (pr->kind == PROP_PLAQUE && d2 < 3.0f * 3.0f) { act_lbl = "READ [A]"; act_hi = true; }
            else if (pr->kind == PROP_ANVIL && d2 < 3.6f * 3.6f) { act_lbl = "FORGE [A]"; act_hi = true; }
            else if (pr->kind == PROP_BARREL_WEAP && d2 < 3.2f * 3.2f) { act_lbl = "WEAP [A]"; act_hi = true; }
            else if (pr->kind == PROP_BARREL_ARMOR && d2 < 3.2f * 3.2f) { act_lbl = "ARMOR [A]"; act_hi = true; }
            else if (pr->kind == PROP_ITEM_TORCH && d2 < 3.2f * 3.2f) { act_lbl = "GET [A]"; act_hi = true; }
            else if ((pr->kind == PROP_BED || pr->kind == PROP_DOUBLE_BED) && d2 < 3.2f * 3.2f) { act_lbl = "REST [A]"; act_hi = true; }
            else if (pr->kind == PROP_FIREPLACE && d2 < 3.4f * 3.4f) { act_lbl = "WARM [A]"; act_hi = true; }
            else if ((pr->kind == PROP_DINING_TABLE || pr->kind == PROP_COFFEE_TABLE || pr->kind == PROP_SHELF) && d2 < 3.2f * 3.2f) {
                if (g->interior_kind == PROP_GEN_SHOP) act_lbl = "SHOP [A]";
                else if (g->interior_kind == PROP_INN_EXT && strstr(g->interior_title, "Outpost") != NULL)
                    act_lbl = (pr->kind == PROP_DINING_TABLE) ? "SHOP [A]" : ((pr->kind == PROP_COFFEE_TABLE) ? "CAFE [A]" : "READ [A]");
                else if (g->interior_kind == PROP_GUILD_HALL && pr->kind == PROP_DINING_TABLE) act_lbl = "QUEST[A]";
                else if (g->interior_kind == PROP_COFFEE_SHOP && pr->kind != PROP_SHELF) act_lbl = "CAFE [A]";
                else act_lbl = (pr->kind == PROP_SHELF) ? "READ [A]" : "SIT [A]";
                act_hi = true;
            } else if (pr->kind == PROP_CHAIR && d2 < 2.1f * 2.1f) { act_lbl = "SIT [A]"; act_hi = true; }
        }
    } else {
        for (int i = 0; i < g->nportals && !act_hi; i++) {
            float dx = g->px - g->portals[i].x, dz = g->pz - g->portals[i].z;
            bool is_f = sp_ferry_is_portal(&g->portals[i]);
            if (dx * dx + dz * dz < (is_f ? (7.8f * 7.8f) : 16.0f)) {
                act_lbl = is_f ? "SAIL [A]" : "WARP [A]";
                act_hi = true;
                break;
            }
        }
        for (int i = 0; i < g->nprops && !act_hi; i++) {
            sp_prop_t *pr = &g->props[i];
            float dx = g->px - pr->x, dz = g->pz - pr->z;
            float d2 = dx * dx + dz * dz;
            if (pr->kind == PROP_BUSH && pr->variant == 1 && d2 < 3.2f * 3.2f) { act_lbl = "PICK [A]"; act_hi = true; break; }
            if (pr->kind == PROP_HERB && pr->variant == 1 && d2 < 3.2f * 3.2f) { act_lbl = "HERB [A]"; act_hi = true; break; }
            if (pr->kind == PROP_PLAQUE && d2 < 3.0f * 3.0f) { act_lbl = "READ [A]"; act_hi = true; break; }
            if (pr->kind == PROP_TOMBSTONE && d2 < 3.2f * 3.2f) { act_lbl = "READ [A]"; act_hi = true; break; }
            if (pr->kind == PROP_MSG_POST && d2 < 3.4f * 3.4f) { act_lbl = "READ [A]"; act_hi = true; break; }
            if (pr->kind == PROP_CAMPFIRE && d2 < 3.4f * 3.4f) { act_lbl = "WARM [A]"; act_hi = true; break; }
            if (pr->kind == PROP_BENCH && d2 < 2.6f * 2.6f) { act_lbl = "BENCH [A]"; act_hi = true; break; }
            if (pr->kind == PROP_ONSEN_POOL && d2 < 4.8f * 4.8f) { act_lbl = "SOAK [A]"; act_hi = true; break; }
            if (pr->kind == PROP_HORSE && d2 < 3.2f * 3.2f) { act_lbl = "HORSE [A]"; act_hi = true; break; }
            if (pr->kind == PROP_MED_WELL && d2 < 3.2f * 3.2f) { act_lbl = "WELL [A]"; act_hi = true; break; }
            if (pr->kind == PROP_ROCKET && d2 < 6.5f * 6.5f) { act_lbl = "LAUNCH[A]"; act_hi = true; break; }
            if (pr->kind == PROP_AIRLOCK && d2 < 4.2f * 4.2f) { act_lbl = "POD [A]"; act_hi = true; break; }
            if (pr->kind == PROP_PORTAL && d2 < 3.4f * 3.4f) { act_lbl = "WARP [A]"; act_hi = true; break; }
            if (((pr->kind >= PROP_ITEM_COFFEE && pr->kind <= PROP_ITEM_CHEST) || pr->kind == PROP_ITEM_TORCH) && d2 < 3.5f * 3.5f) { act_lbl = "GET [A]"; act_hi = true; break; }
            if (pr->kind == PROP_KIOSK && d2 < 3.8f * 3.8f) { act_lbl = "QUEST[A]"; act_hi = true; break; }
            float door_x = 0.0f, door_z = 0.0f;
            if (sp_world_building_door_pos(pr, &door_x, &door_z)) {
                float ddx = g->px - door_x, ddz = g->pz - door_z;
                if (ddx * ddx + ddz * ddz < 2.85f * 2.85f) { act_lbl = "DOOR [A]"; act_hi = true; break; }
            }
        }
    }
    draw_rpg_panel(fb, W, H, b_chat.x, b_chat.y, b_chat.w, b_chat.h, sp_rgb565(64, 42, 24), hud_rim, hud_hi, true, true);
    draw_rpg_panel(fb, W, H, b_act.x,  b_act.y,  b_act.w,  b_act.h,  sp_rgb565(68, 46, 26), hud_rim, hud_hi, true, true);
    draw_rpg_panel(fb, W, H, b_hit.x,  b_hit.y,  b_hit.w,  b_hit.h,
                   act_hi ? sp_rgb565(46, 98, 52) : sp_rgb565(104, 44, 28),
                   act_hi ? sp_rgb565(238, 204, 92) : sp_rgb565(214, 152, 74), hud_hi, true, true);

    int cw_t = (int)strlen("CHAT [VW]") * 6;
    int jw_t = (int)strlen("JUMP [B]") * 6;
    int aw_t = (int)strlen(act_lbl) * 6;
    sp_ui_draw_text(fb, W, H, b_chat.x + (b_chat.w - cw_t) / 2, b_chat.y + (b_chat.h - 7) / 2, "CHAT [VW]", sp_rgb565(255, 242, 206), 1);
    sp_ui_draw_text(fb, W, H, b_act.x + (b_act.w - jw_t) / 2,   b_act.y + (b_act.h - 7) / 2,   "JUMP [B]",  sp_rgb565(255, 242, 206), 1);
    sp_ui_draw_text(fb, W, H, b_hit.x + (b_hit.w - aw_t) / 2,   b_hit.y + (b_hit.h - 7) / 2,   act_lbl,     act_hi ? sp_rgb565(255, 248, 168) : sp_rgb565(255, 242, 206), 1);

    /* Live Dock-to-Dock Ferry Sailing Progress Banner! */
    if (g->sailing) {
        int pct = (g->sail_dur > 0.05f) ? (int)((g->sail_t / g->sail_dur) * 100.0f) : 100;
        if (pct > 100) pct = 100;
        int bw = (W - 60 < 450) ? W - 60 : 450;
        int bx = cx - bw / 2, by = H - 72;
        draw_panel(fb, W, H, bx, by, bw, 46, sp_rgb565(12, 32, 58), sp_rgb565(255, 224, 96), true);
        char smsg[84];
        snprintf(smsg, sizeof(smsg), "SAILING: %s (Capt. Barnacle) %d%% | [B] Dock", g->sail_label, pct);
        sp_ui_draw_text(fb, W, H, bx + 12, by + 9, smsg, sp_rgb565(168, 246, 255), 1);
        fill_rect(fb, W, H, bx + 12, by + 26, bw - 24, 10, sp_rgb565(18, 44, 72));
        fill_rect(fb, W, H, bx + 12, by + 26, ((bw - 24) * pct) / 100, 10, sp_rgb565(74, 198, 255));
        draw_rect_border(fb, W, H, bx + 12, by + 26, bw - 24, 10, sp_rgb565(255, 232, 132), 1);
    }

    /* Real-Time Outdoor Camp Tent Resting Banner (Does NOT skip world time!) */
    if (g->has_train && g->train_state == 2 && !g->player_on_train &&
        fabsf(g->px - (g->train_x - 2.8f)) < 8.8f && fabsf(g->pz - g->train_z) < 7.2f) {
        act_lbl = "BOARD [A]"; act_hi = true;
    }
    if (!act_hi && g->in_tent) {
        int pct = (int)((g->tent_rest_t / 120.0f) * 100.0f);
        if (pct > 100) pct = 100;
        int rem = 120 - (int)g->tent_rest_t;
        if (rem < 0) rem = 0;
        int bw = (W - 60 < 420) ? W - 60 : 420;
        int bx = cx - bw / 2, by = H - 72;
        draw_panel(fb, W, H, bx, by, bw, 46, sp_rgb565(16, 30, 44), sp_rgb565(132, 255, 198), true);
        char cmsg[80];
        if (pct >= 100) snprintf(cmsg, sizeof(cmsg), "WELL RESTED IN TENT! Full HP & Stamina | [B] Pack Up");
        else snprintf(cmsg, sizeof(cmsg), "RESTING IN TENT (%d%%) Well Rested in %d:%02d | [B] Pack", pct, rem / 60, rem % 60);
        sp_ui_draw_text(fb, W, H, bx + 12, by + 9, cmsg, sp_rgb565(255, 246, 178), 1);
        fill_rect(fb, W, H, bx + 12, by + 26, bw - 24, 10, sp_rgb565(22, 34, 48));
        fill_rect(fb, W, H, bx + 12, by + 26, ((bw - 24) * pct) / 100, 10, sp_rgb565(96, 238, 176));
        draw_rect_border(fb, W, H, bx + 12, by + 26, bw - 24, 10, sp_rgb565(224, 248, 255), 1);
    }

    /* Toast Banner */
    if (g->toast_t > 0.0f) {
        int tw = (int)strlen(g->toast) * 12 + 28;
        if (tw > W - 40) tw = W - 40;
        draw_panel(fb, W, H, cx - tw / 2, 62, tw, 30, sp_rgb565(16, 28, 48), sp_rgb565(255, 224, 96), true);
        sp_ui_draw_text(fb, W, H, cx - tw / 2 + 12, 70, g->toast, sp_rgb565(255, 255, 255), 2);
    }

    /* Fast RGB565 Cinematic Fade-to-Black Transition (Dark Tunnel Departure -> Destination Station!) */
    if (g->fade_alpha > 0.05f) {
        int npix = W * H;
        if (g->fade_alpha >= 0.90f) {
            memset(fb, 0, (size_t)npix * sizeof(uint16_t));
            const char *fmsg = g->train_fading_in ? "ARRIVING AT STATION..." : "TRAVELING THROUGH DARK TUNNEL...";
            int fw = (int)strlen(fmsg) * 12;
            sp_ui_draw_text(fb, W, H, cx - fw / 2, H / 2 - 8, fmsg, sp_rgb565(242, 198, 92), 2);
        } else if (g->fade_alpha >= 0.55f) {
            for (int p = 0; p < npix; p++) fb[p] = (uint16_t)((fb[p] >> 2) & 0x39E7u);
        } else {
            for (int p = 0; p < npix; p++) fb[p] = (uint16_t)((fb[p] >> 1) & 0x7BEFu);
        }
    }
}

/* ── Draw Active Modal Windows ──────────────────────────────────────────── */
void sp_ui_draw_modals(sp_game_t *g) {
    if (g->ui_mode == UI_NONE) return;
    int W = g->fb_w, H = g->fb_h;
    uint16_t *fb = g->fb;

    /* Soft dim behind modal */
    fill_rect_50(fb, W, H, 0, 0, W, H, sp_rgb565(4, 8, 16));

    int cx = W / 2, cy = H / 2;

    if (g->ui_mode == UI_EMOTE) {
        /* 4x3 High-Contrast Party Emote & Callout Window */
        int pw = 620, ph = 310;
        if (pw > W - 24) pw = W - 24;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(18, 26, 44), sp_rgb565(232, 168, 255), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "PARTY EMOTES & CALLOUTS (50% Balloon)", sp_rgb565(255, 224, 96), 2);

        int cw = (pw - 44) / 4, ch = 66;
        for (int i = 0; i < SP_EMOTE_COUNT; i++) {
            int col = i % 4, row = i / 4;
            int bx = px + 16 + col * (cw + 4);
            int by = py + 52 + row * (ch + 8);
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, bx, by, cw, ch,
                       sel ? sp_rgb565(52, 96, 158) : sp_rgb565(28, 38, 60),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(112, 148, 198), false);
            sp_ui_draw_text(fb, W, H, bx + 10, by + 10, g_emotes[i].tag, sp_rgb565(255, 224, 96), 2);
            sp_ui_draw_text(fb, W, H, bx + 10, by + 38, g_emotes[i].label, sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 26, "Tap / Arrows+Enter to send | B/Esc to close", sp_rgb565(186, 210, 240), 1);
    }
    else if (g->ui_mode == UI_CHAT_KB) {
        /* On-Screen Touch & D-Pad QWERTY Keyboard Popup */
        int pw = 660, ph = 340;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = H - ph - 24;
        if (py < 20) py = 20;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 22, 38), sp_rgb565(120, 214, 255), false);

        const char *hdr = (g->kb_target == 0) ? "PARTY CHAT (Type on PC or Tap Keys)" :
                          (g->kb_target == 1) ? "ASK ISLAND NPC A QUESTION" :
                          (g->kb_target == 2) ? "ENTER HOST LAN IP ADDRESS" : "SET YOUR PLAYER NAME";
        sp_ui_draw_text(fb, W, H, px + 16, py + 12, hdr, sp_rgb565(255, 224, 96), 2);

        /* Input text box */
        draw_panel(fb, W, H, px + 16, py + 42, pw - 32, 36, sp_rgb565(8, 14, 26), sp_rgb565(255, 255, 255), false);
        char disp[64];
        snprintf(disp, sizeof(disp), "%s_", g->kb_buf);
        sp_ui_draw_text(fb, W, H, px + 24, py + 52, disp, sp_rgb565(128, 248, 178), 2);

        /* 4 Keyboard Rows */
        int kw = (pw - 44) / 11;
        int kh = 42;
        for (int r = 0; r < 4; r++) {
            const char *row = s_kb_rows[r];
            int rlen = (int)strlen(row);
            int rx0 = px + 18 + ((11 - rlen) * kw) / 2;
            for (int c = 0; c < rlen; c++) {
                int bx = rx0 + c * kw;
                int by = py + 90 + r * (kh + 6);
                bool sel = (g->kb_row == r && g->kb_col == c);
                draw_panel(fb, W, H, bx, by, kw - 4, kh,
                           sel ? sp_rgb565(56, 118, 196) : sp_rgb565(30, 42, 64),
                           sel ? sp_rgb565(255, 232, 96) : sp_rgb565(98, 128, 172), false);
                char ch[2] = { row[c], '\0' };
                sp_ui_draw_text(fb, W, H, bx + kw / 2 - 8, by + 13, ch, sp_rgb565(255, 255, 255), 2);
            }
        }
        /* Bottom Action Bar: SPACE, BKSP, SEND, CLOSE */
        int by = py + ph - 52;
        const char *acts[4] = { "SPACE", "BKSP", "SEND [ENTER]", "CLOSE [ESC]" };
        int aw = (pw - 48) / 4;
        for (int i = 0; i < 4; i++) {
            int bx = px + 16 + i * (aw + 5);
            bool sel = (g->kb_row == 4 && g->kb_col == i);
            uint16_t bg = (i == 2) ? sp_rgb565(32, 112, 64) : (i == 3 ? sp_rgb565(112, 40, 44) : sp_rgb565(38, 52, 78));
            draw_panel(fb, W, H, bx, by, aw, 38, sel ? sp_rgb565(64, 128, 206) : bg,
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(178, 206, 240), false);
            sp_ui_draw_text(fb, W, H, bx + 12, by + 13, acts[i], sp_rgb565(255, 255, 255), 1);
        }
    }
    else if (g->ui_mode == UI_KIOSK) {
        /* 3x3 Mash-Up Mission Kiosk (Forest / Cave / Castle x Easy / Normal / Hard) */
        int pw = 660, ph = 360;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(16, 26, 44), sp_rgb565(255, 214, 92), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "SPRAWL MISSION KIOSK (3x3 MASH-UP)", sp_rgb565(255, 224, 96), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 38, "Pick Style + Difficulty. Higher tiers drop rarer loot & bigger bosses!", sp_rgb565(202, 226, 250), 1);

        int cw = (pw - 48) / 3, ch = 78;
        for (int s = 0; s < MSTYLE_COUNT; s++) {
            for (int d = 0; d < MDIFF_COUNT; d++) {
                int idx = s * 3 + d;
                int bx = px + 16 + d * (cw + 8);
                int by = py + 58 + s * (ch + 10);
                bool sel = (g->ui_cursor == idx);
                uint16_t bg = (s == 0) ? sp_rgb565(24, 64, 42) : (s == 1 ? sp_rgb565(34, 40, 68) : sp_rgb565(64, 34, 44));
                draw_panel(fb, W, H, bx, by, cw, ch, sel ? sp_rgb565(56, 114, 186) : bg,
                           sel ? sp_rgb565(255, 238, 96) : sp_rgb565(142, 168, 204), false);
                char ttl[40];
                snprintf(ttl, sizeof(ttl), "%s - %s", sp_style_name((sp_mstyle_t)s), sp_diff_name((sp_mdiff_t)d));
                sp_ui_draw_text(fb, W, H, bx + 10, by + 10, ttl, sp_rgb565(255, 255, 255), 2);
                const char *sub = (d == 0) ? "3 Rooms | +100G" : (d == 1 ? "4 Rms+Mimic | +220G" : "5 Rms+Lancer | +400G");
                sp_ui_draw_text(fb, W, H, bx + 10, by + 36, sub, sp_rgb565(255, 224, 128), 1);
                snprintf(ttl, sizeof(ttl), "Cleared: %d", g->missions_cleared[s][d]);
                sp_ui_draw_text(fb, W, H, bx + 10, by + 54, ttl, sp_rgb565(178, 238, 198), 1);
            }
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 22, "Tap or Arrows+Enter to Launch Mission (Syncs LAN Party!) | B/Esc Close", sp_rgb565(186, 214, 244), 1);
    }
    else if (g->ui_mode == UI_SHOP) {
        /* Bram's General Shop: Sell All Loot + Buy Coffee / Potions / Torches / Upgrades */
        int pw = 620, ph = 398;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(18, 26, 42), sp_rgb565(120, 214, 255), false);

        char hdr[64];
        snprintf(hdr, sizeof(hdr), "BRAM'S ISLAND SHOP   [GOLD: %dG]", g->gold);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, hdr, sp_rgb565(255, 224, 96), 2);

        int loot_val = 0, loot_cnt = 0;
        for (int i = 0; i < LOOT_COUNT; i++) { loot_cnt += g->loot[i]; loot_val += g->loot[i] * g_loot_defs[i].sell_price; }

        char items[6][68];
        snprintf(items[0], 68, "SELL ALL LOOT (%d items -> +%dG)", loot_cnt, loot_val);
        snprintf(items[1], 68, "Buy Hot Coffee (15G)  [Have: %d] - Offer to NPCs!", g->coffee);
        snprintf(items[2], 68, "Buy Health Potion (25G) [Have: %d] - Restores HP", g->potions);
        snprintf(items[3], 68, "Buy Torch (15G)  [Have: %d] - Lights caves & nights! [F]", g->torches);
        char wlbl[36], albl[36];
        sp_world_weapon_label(g, wlbl, sizeof(wlbl));
        sp_world_armor_label(g, albl, sizeof(albl));
        snprintf(items[4], 68, g->weapon_tier < 3 ? "Upgrade %s (%dG) [Tier %d->%d]" : "%s (MAX Tier 3!)",
                 wlbl, (g->weapon_tier + 1) * 120, g->weapon_tier, g->weapon_tier + 1);
        snprintf(items[5], 68, g->armor_tier < 3 ? "Upgrade %s (%dG) [Tier %d->%d]" : "%s (MAX Tier 3!)",
                 albl, (g->armor_tier + 1) * 110, g->armor_tier, g->armor_tier + 1);

        for (int i = 0; i < 6; i++) {
            int by = py + 50 + i * 40;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, 35,
                       sel ? sp_rgb565(46, 102, 174) : sp_rgb565(28, 38, 58),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(104, 134, 176), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 11, items[i], sp_rgb565(255, 255, 255), 1);
        }

        /* Loot breakdown strip */
        char bag[128] = "Bag: ";
        for (int i = 0; i < LOOT_COUNT; i++) {
            if (g->loot[i] > 0) {
                char chunk[32];
                snprintf(chunk, sizeof(chunk), "%s x%d  ", g_loot_defs[i].name, g->loot[i]);
                strncat(bag, chunk, sizeof(bag) - strlen(bag) - 1);
            }
        }
        if (loot_cnt == 0) snprintf(bag, sizeof(bag), "Bag: Empty (Forage Berry Bushes, fight edge monsters, or run missions!)");
        draw_wrapped_text(fb, W, H, px + 18, py + 302, 74, bag, sp_rgb565(198, 224, 248), 1);
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 22, "Tap or Up/Down+Enter to Buy/Sell | B/Esc Close", sp_rgb565(180, 206, 236), 1);
    }
    else if (g->ui_mode == UI_NPC_CHAT) {
        /* Cozy Island Chatbot Sit-Down Window + Offer Coffee! */
        sp_npc_t *n = &g->npcs[g->active_npc];
        int pw = 660, ph = 350;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(18, 24, 40), sp_rgb565(255, 214, 92), false);

        char hdr[64];
        snprintf(hdr, sizeof(hdr), "%s - %s%s", n->name, n->role, n->sitting ? " [SITTING WITH COFFEE]" : "");
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, hdr, sp_rgb565(255, 224, 96), 2);

        /* Reply Box */
        draw_panel(fb, W, H, px + 16, py + 44, pw - 32, 118, sp_rgb565(10, 16, 30), sp_rgb565(112, 152, 206), false);
        draw_wrapped_text(fb, W, H, px + 26, py + 54, 48, g->npc_reply, sp_rgb565(246, 250, 255), 2);

        /* 6 Interactive Chat Buttons (Custom Branching Dialogue Tree OR Standard Community Topics!) */
        char opt0[36], opt3[36];
        snprintf(opt0, sizeof(opt0), "Offer Coffee & Sit (%d)", g->coffee);
        bool recruited = sp_followers_is_npc_recruited(g, g->active_npc);
        snprintf(opt3, sizeof(opt3), "%s", recruited ? "Dismiss from Party" : "Recruit to Party!");
        const char *opts[6];
        if (n->has_custom_dlg && g->dlg_node >= 0 && g->dlg_node < n->num_dlg_nodes) {
            const sp_dlg_node_t *nd = &n->dlg_nodes[g->dlg_node];
            opts[0] = nd->choice_label[0][0] ? nd->choice_label[0] : "Tell me more...";
            opts[1] = nd->choice_label[1][0] ? nd->choice_label[1] : opt0;
            opts[2] = nd->choice_label[2][0] ? nd->choice_label[2] : "Weather & Time";
            opts[3] = opt3;
            opts[4] = "Type Custom Question";
            opts[5] = "Goodbye [ESC]";
        } else {
            opts[0] = opt0;
            opts[1] = "Weather & Time";
            opts[2] = "Far-Off Rumors";
            opts[3] = opt3;
            opts[4] = (n->role_id == 0) ? "Buy Coffee (15G)" : (n->role_id == 1 ? "Open Shop" : (n->role_id == 2 ? "Open Missions" : "Type Custom Question"));
            opts[5] = "Goodbye [ESC]";
        }
        int bw = (pw - 44) / 2, bh = 44;
        for (int i = 0; i < 6; i++) {
            int col = i % 2, row = i / 2;
            int bx = px + 16 + col * (bw + 12);
            int by = py + 176 + row * (bh + 8);
            bool sel = (g->ui_cursor == i);
            uint16_t bg = (i == 0) ? sp_rgb565(96, 58, 32) : sp_rgb565(30, 42, 66);
            draw_panel(fb, W, H, bx, by, bw, bh, sel ? sp_rgb565(56, 118, 192) : bg,
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(126, 158, 204), false);
            sp_ui_draw_text(fb, W, H, bx + 12, by + 14, opts[i], sp_rgb565(255, 255, 255), 1);
        }
    }
    else if (g->ui_mode == UI_INN_BED) {
        int pw = 510, ph = 230;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(24, 20, 34), sp_rgb565(255, 214, 92), false);
        char bttl[56];
        snprintf(bttl, sizeof(bttl), "%.26s - REST & SAVE", g->interior_title[0] ? g->interior_title : "FOUR BUNKS INN");
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, bttl, sp_rgb565(255, 224, 96), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 44, "You rest for a while. World stays live; wake up right where you left off!", sp_rgb565(224, 236, 252), 1);
        const char *opts[3] = {
            "Rest & Save  (Continue Playing)",
            "Rest, Save & Exit  (Resume Here Next Launch)",
            "Not now [ESC]",
        };
        for (int i = 0; i < 3; i++) {
            int by = py + 76 + i * 44;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, 36, sel ? sp_rgb565(56, 114, 186) : sp_rgb565(34, 40, 62),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(126, 152, 196), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 11, opts[i], sp_rgb565(255, 255, 255), 1);
        }
    }
    else if (g->ui_mode == UI_LAN_LOBBY) {
        /* 4-Player Local LAN Cross-Play Lobby (P4 <-> P4, PC <-> P4, PC <-> PC) */
        int pw = 660, ph = 370;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 24, 42), sp_rgb565(96, 224, 255), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "LOCAL LAN CROSS-PLAY (UP TO 4 PLAYERS)", sp_rgb565(112, 234, 255), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 38, g->lan_status, sp_rgb565(255, 226, 112), 1);

        char ip_lbl[64], nm_lbl[64], fl_lbl[64];
        snprintf(ip_lbl, sizeof(ip_lbl), "Join IP: %s (Tap to Edit)", g->join_ip_str);
        snprintf(nm_lbl, sizeof(nm_lbl), "Player Name: %s (Tap to Edit)", g->player_name);
        snprintf(fl_lbl, sizeof(fl_lbl), "AI Party Followers (%d/3) & Stance ->", sp_followers_count(g));
        const char *acts[5] = {
            (g->lan_role == LAN_HOST) ? "Stop Hosting Party" : "HOST PARTY (PC or P4, Port 41942)",
            "SCAN LOCAL LAN (Auto-Find Hosts)",
            ip_lbl,
            nm_lbl,
            fl_lbl,
        };
        for (int i = 0; i < 5; i++) {
            int by = py + 58 + i * 40;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, 34,
                       sel ? sp_rgb565(46, 110, 184) : sp_rgb565(26, 38, 60),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(102, 146, 198), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 10, acts[i], sp_rgb565(255, 255, 255), 1);
        }

        /* Discovered LAN Hosts list (one-tap join!) */
        sp_ui_draw_text(fb, W, H, px + 18, py + 266, "DISCOVERED LAN PARTIES (Tap or Select Below):", sp_rgb565(120, 245, 160), 1);
        if (g->ndiscovered == 0) {
            sp_ui_draw_text(fb, W, H, px + 24, py + 288, "No hosts found yet. Click SCAN or Host on another PC / ESP32-P4!", sp_rgb565(174, 196, 224), 1);
        } else {
            for (int i = 0; i < g->ndiscovered && i < 2; i++) {
                sp_lan_host_info_t *h = &g->discovered[i];
                int by = py + 284 + i * 36;
                bool sel = (g->ui_cursor == 5 + i);
                draw_panel(fb, W, H, px + 18, by, pw - 36, 32,
                           sel ? sp_rgb565(36, 128, 78) : sp_rgb565(22, 54, 48),
                           sel ? sp_rgb565(255, 232, 96) : sp_rgb565(112, 236, 162), false);
                char hl[80];
                snprintf(hl, sizeof(hl), "JOIN: %s  (%u.%u.%u.%u:%u)  [%u/%d players]",
                         h->host_name, h->ip[0], h->ip[1], h->ip[2], h->ip[3], h->port, h->players, SP_MAX_PARTY);
                sp_ui_draw_text(fb, W, H, px + 28, by + 9, hl, sp_rgb565(255, 255, 255), 1);
            }
        }
    }
    else if (g->ui_mode == UI_PAUSE) {
        /* Clean Real-Game Nested Main Pause Menu! */
        int pw = 520, ph = 436;
        if (pw > W - 20) pw = W - 20;
        if (ph > H - 16) ph = H - 16;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 22, 38), sp_rgb565(255, 214, 92), false);
        int hh = (int)g->time_of_day, mm = (int)((g->time_of_day - (float)hh) * 60.0f);
        sp_ui_draw_text(fb, W, H, px + 20, py + 12, "SPRAWL ISLE  -  GAME MENU", sp_rgb565(255, 224, 96), 2);
        char sub[76];
        snprintf(sub, sizeof(sub), "Day %d  %02d:%02d  %s  |  %s (Lv.%d %s)",
                 g->day_count, hh, mm, sp_weather_name(g->weather), g->player_name, g->level > 0 ? g->level : 1, class_name_str(g->hero_class));
        sp_ui_draw_text(fb, W, H, px + 20, py + 34, sub, sp_rgb565(192, 222, 250), 1);

        static const char *pnames[3] = { "Skyrim Xbox", "Classic", "Custom" };
        char ctrl_lbl[64], lan_lbl[64], goal_lbl[64];
        snprintf(goal_lbl, sizeof(goal_lbl), "GOALS & STORYLINE [G]     ->  (Seals %d/7 | Malakor #%d)", (int)g->story_stage, (int)g->big_bad_clears);
        snprintf(ctrl_lbl, sizeof(ctrl_lbl), "CONTROLS & XBOX GUIDE     ->  [%s]", pnames[g->ctrl_preset < 3 ? g->ctrl_preset : 0]);
        snprintf(lan_lbl,  sizeof(lan_lbl),  "MULTIPLAYER LAN & PARTY   ->  (%d/%d online)", sp_net_party_count(g), SP_MAX_PARTY);
        const char *opts[10] = {
            "RESUME GAME",
            goal_lbl,
            "PARTY EMOTES & CALLOUTS   ->  (Balloons & AI Orders)",
            "DISPLAY & AUDIO SETTINGS  ->  (Graphics, POV, Sound)",
            ctrl_lbl,
            "HERO, BODY & BAG ITEMS    ->  (Name, Body 1/2, Class, Bag)",
            lan_lbl,
            "CUSTOM MAPS (/sd/maps)    ->",
            "SAVE GAME NOW",
            "Save & Exit Game",
        };
        int rh = (ph - 76) / 10;
        for (int i = 0; i < 10; i++) {
            int by = py + 54 + i * rh;
            bool sel = (g->ui_cursor == i);
            uint16_t bg = (i == 0) ? sp_rgb565(24, 72, 46) :
                          (i == 1) ? sp_rgb565(56, 42, 86) :
                          (i == 9) ? sp_rgb565(78, 28, 34) : sp_rgb565(24, 34, 56);
            draw_panel(fb, W, H, px + 18, by, pw - 36, rh - 4,
                       sel ? sp_rgb565(50, 108, 182) : bg,
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(110, 142, 188), false);
            sp_ui_draw_text(fb, W, H, px + 30, by + (rh - 11) / 2, opts[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 20, py + ph - 18, "D-Pad / LS + A to Open  |  B / START to Resume", sp_rgb565(176, 204, 236), 1);
    }
    else if (g->ui_mode == UI_SET_DISPLAY) {
        /* Nested Page: Combined DISPLAY & AUDIO Settings on One Clean 2-Column Page! */
        int pw = (W - 22 < 840) ? W - 22 : 840;
        int ph = (H - 22 < 438) ? H - 22 : 438;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 22, 38), sp_rgb565(120, 214, 255), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 12, "DISPLAY & AUDIO SETTINGS", sp_rgb565(255, 224, 96), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 34, "Graphics, Camera & Sound all on one page (auto-saved!)", sp_rgb565(192, 222, 250), 1);

        int col_w = (pw - 48) / 2;
        int lx = px + 18, rx = px + 30 + col_w;
        sp_ui_draw_text(fb, W, H, lx, py + 52, "[ DISPLAY & GRAPHICS ]", sp_rgb565(120, 238, 255), 1);
        sp_ui_draw_text(fb, W, H, rx, py + 52, "[ SOUND & VOICE AUDIO ]", sp_rgb565(132, 252, 178), 1);

        static const char *dd_names[3] = { "Near (Max FPS)", "Mid (Balanced)", "Full (Far)" };
        static const char *fg_names[4] = { "OFF", "Near Mist", "Mid Haze", "Full Far" };
        static const int   br_pct[5]   = { 60, 80, 100, 120, 145 };
        static const char *am_names[4] = { "BGM + SFX", "SFX Only", "Music Only", "Muted" };

        char d_lbl[9][56];
        snprintf(d_lbl[0], 56, "Camera POV [V/R3]: %s", g->first_person ? "1st Person (FPS+)" : "3rd Person");
        snprintf(d_lbl[1], 56, "Brightness: %d%% (60..145%%)", br_pct[g->brightness_lvl < 5 ? g->brightness_lvl : 2]);
        snprintf(d_lbl[2], 56, "Render Scale: %d%% %s", g->render_scale, g->render_scale == 50 ? "(2x SIMD!)" : "(40..100%)");
        snprintf(d_lbl[3], 56, "PPA Surface: %s", g->perf_surf ? "PERF 768p (PPA+ FPS!)" : "Native (Sharp UI)");
        snprintf(d_lbl[4], 56, "Dynamic Motion Scale: %s", g->dyn_scale ? "ON (50% move)" : "OFF");
        snprintf(d_lbl[5], 56, "Draw Distance: %s", dd_names[g->draw_dist < 3 ? g->draw_dist : 1]);
        snprintf(d_lbl[6], 56, "Fog: %s | Far-LOD: %s", fg_names[g->fog_mode < 4 ? g->fog_mode : 2], g->far_lod ? "ON" : "OFF");
        snprintf(d_lbl[7], 56, "Edge AA: %s | Show FPS: %s", g->aa_mode ? "ON" : "OFF", g->show_fps ? "ON" : "OFF");
        if (g->target_fps > 0) snprintf(d_lbl[8], 56, "FPS Limiter: %d FPS (Steady Pacing)", (int)g->target_fps);
        else                   snprintf(d_lbl[8], 56, "FPS Limiter: OFF (Max Uncapped)");

        int rh = (ph - 96) / 9;
        for (int i = 0; i < 9; i++) {
            int by = py + 66 + i * rh;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, lx, by, col_w, rh - 3,
                       sel ? sp_rgb565(50, 108, 182) : sp_rgb565(24, 34, 56),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(102, 138, 182), false);
            sp_ui_draw_text(fb, W, H, lx + 10, by + (rh - 11) / 2, d_lbl[i], sp_rgb565(255, 255, 255), 1);
        }

        /* Visual Volume Meter Bar on Right Column */
        int vbar_w = col_w - 16;
        fill_rect(fb, W, H, rx + 8, py + 68, vbar_w, 14, sp_rgb565(18, 28, 46));
        int vfill = (g->audio_mode == 3) ? 0 : ((g->audio_vol * vbar_w) / 100);
        fill_rect(fb, W, H, rx + 8, py + 68, vfill, 14, (g->audio_mode == 3) ? sp_rgb565(168, 48, 48) : sp_rgb565(72, 224, 138));
        draw_rect_border(fb, W, H, rx + 8, py + 68, vbar_w, 14, sp_rgb565(198, 224, 248), 1);

        char a_lbl[5][56];
        snprintf(a_lbl[0], 56, "Master Volume: %d%% (Tap to Cycle)", g->audio_vol);
        snprintf(a_lbl[1], 56, "Sound Mode: %s", am_names[g->audio_mode < 4 ? g->audio_mode : 1]);
        snprintf(a_lbl[2], 56, "Voice / Audio Mute [D-UP]: %s", g->audio_mode == 3 ? "MUTED" : "LIVE");
        snprintf(a_lbl[3], 56, "Test Audio Chime (Play SFX)");
        snprintf(a_lbl[4], 56, "<< BACK TO GAME MENU [B / ESC]");
        int arh = (ph - 120) / 5;
        for (int i = 0; i < 5; i++) {
            int idx = 9 + i;
            int by = py + 92 + i * arh;
            bool sel = (g->ui_cursor == idx);
            uint16_t bg = (i == 4) ? sp_rgb565(32, 46, 74) : sp_rgb565(22, 40, 52);
            draw_panel(fb, W, H, rx, by, col_w, arh - 6,
                       sel ? sp_rgb565(46, 118, 174) : bg,
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(102, 168, 152), false);
            sp_ui_draw_text(fb, W, H, rx + 10, by + (arh - 13) / 2, a_lbl[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 18, "D-Pad / LS + A to Toggle  |  Left/Right Switches Column  |  B Back", sp_rgb565(176, 204, 236), 1);
    }
    else if (g->ui_mode == UI_SET_CONTROLS) {
        /* Nested Page: VISUAL XBOX CONTROLLER GUIDE + Preset Switcher + Live Button Remapper! */
        int pw = (W - 16 < 920) ? W - 16 : 920;
        int ph = (H - 16 < 516) ? H - 16 : 516;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(12, 20, 34), sp_rgb565(255, 214, 92), false);
        sp_ui_draw_text(fb, W, H, px + 16, py + 8, "CONTROLS & XBOX LAYOUT GUIDE", sp_rgb565(255, 224, 96), 2);

        /* Top Preset Selector Tabs (indices 0..3): SKYRIM | CLASSIC | CUSTOM | BACK */
        const char *tabs[4] = {
            g->ctrl_preset == 0 ? "* SKYRIM (XBOX) *" : "SKYRIM (XBOX)",
            g->ctrl_preset == 1 ? "* CLASSIC PAD *"   : "CLASSIC HANDHELD",
            g->ctrl_preset == 2 ? "* CUSTOM *"        : "CUSTOM (REMAP)",
            "<< BACK [B]",
        };
        int tw = (pw - 52) / 4;
        for (int i = 0; i < 4; i++) {
            int bx = px + 14 + i * (tw + 8);
            bool sel = (g->ui_cursor == i);
            bool active = (i == (int)g->ctrl_preset);
            uint16_t bg = active ? sp_rgb565(28, 86, 56) : sp_rgb565(24, 34, 56);
            draw_panel(fb, W, H, bx, py + 30, tw, 24,
                       sel ? sp_rgb565(52, 114, 188) : bg,
                       sel ? sp_rgb565(255, 238, 96) : (active ? sp_rgb565(120, 248, 172) : sp_rgb565(104, 138, 184)), false);
            sp_ui_draw_text(fb, W, H, bx + 10, py + 38, tabs[i], sp_rgb565(255, 255, 255), 1);
        }

        /* Live Visual Xbox Controller Diagram (Updates dynamically with Preset & Custom Remaps!) */
        draw_xbox_guide(g, fb, W, H, px, py + 58, pw);

        /* Interactive 2-Column Button Remapper Grid (indices 4..15 = ACT_ATTACK..ACT_MENU) */
        int gy0 = py + 236;
        int gw = (pw - 42) / 2;
        int gh = (ph - 262) / 6;
        if (gh < 22) gh = 22;
        sp_ui_draw_text(fb, W, H, px + 16, gy0 - 12,
                        g->ctrl_rebinding >= 0 ? ">>> PRESS ANY CONTROLLER BUTTON NOW (ESC TO CANCEL) <<<" :
                                                 "TAP OR PRESS [A] ON ANY ACTION BELOW TO REBIND CONTROLLER BUTTON:",
                        g->ctrl_rebinding >= 0 ? sp_rgb565(255, 232, 96) : sp_rgb565(132, 232, 255), 1);
        for (int a = 0; a < ACT_COUNT; a++) {
            int col = a / 6, row = a % 6;
            int bx = px + 14 + col * (gw + 14);
            int by = gy0 + row * gh;
            int idx = 4 + a;
            bool sel = (g->ui_cursor == idx);
            bool reb = (g->ctrl_rebinding == a);
            draw_panel(fb, W, H, bx, by, gw, gh - 3,
                       reb ? sp_rgb565(146, 94, 16) : (sel ? sp_rgb565(50, 108, 182) : sp_rgb565(22, 32, 50)),
                       reb ? sp_rgb565(255, 255, 140) : (sel ? sp_rgb565(255, 232, 96) : sp_rgb565(92, 126, 168)), false);
            char line[56];
            if (reb) snprintf(line, sizeof(line), "%-16s  >> PRESS BUTTON... <<", s_ctrl_act_names[a]);
            else     snprintf(line, sizeof(line), "%-16s  [ %s ]", s_ctrl_act_names[a], sp_ctrl_btn_name(g->ctrl_bind[a]));
            sp_ui_draw_text(fb, W, H, bx + 10, by + (gh - 10) / 2, line, sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 16, py + ph - 16,
                        "PC Keys: WASD Move | Space Jump | X/E Act/Hit | Shift Run | Z Sneak | U Arm | V POV | F Torch | T Chat | Esc Menu",
                        sp_rgb565(176, 206, 238), 1);
    }
    else if (g->ui_mode == UI_SET_HERO) {
        /* Nested Page: HERO PROFILE, CLASS, STANCE & QUICK BAG */
        int pw = 560, ph = 420;
        if (pw > W - 20) pw = W - 20;
        if (ph > H - 20) ph = H - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 24, 38), sp_rgb565(120, 245, 160), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 12, "HERO, STANCE & QUICK BAG", sp_rgb565(132, 252, 178), 2);
        char wlbl[36], albl[36];
        sp_world_weapon_label(g, wlbl, sizeof(wlbl));
        sp_world_armor_label(g, albl, sizeof(albl));
        char hsub[96];
        snprintf(hsub, sizeof(hsub), "%s | Lv.%d %s | %s | %s | Eq:%d/5",
                 g->player_name, g->level > 0 ? g->level : 1, class_name_str(g->hero_class),
                 wlbl, albl, g->equip_weap_pieces + g->equip_armor_pieces);
        sp_ui_draw_text(fb, W, H, px + 18, py + 34, hsub, sp_rgb565(255, 226, 112), 1);

        char rows[10][72];
        snprintf(rows[0], 72, "Player Name: %s  |  Body: %s (Tap Name)", g->player_name, g->body_type ? "Body 2 (Female)" : "Body 1 (Male)");
        snprintf(rows[1], 72, "Hero Class: %s  (Tap to Cycle 7 Classes)", class_name_str(g->hero_class));
        snprintf(rows[2], 72, "Sneak / Crouch [Z/L3]: %s  (Light %d%% | 2.5x Atk)", g->sneaking ? "ON (Crouched)" : "OFF (Standing)", g->stealth_vis);
        snprintf(rows[3], 72, "Weapon Stance [U/X]: %s", g->weapon_armed ? "ARMED (Held In Front)" : "SHEATHED (Unarmed)");
        if (g->has_katana)
            snprintf(rows[4], 72, "Katana Blade: %s  (Tap to Swap Class Weapon)", g->equip_katana ? "EQUIPPED (+10 Fast Slash)" : "SHEATHED IN BAG");
        else
            snprintf(rows[4], 72, "Katana Blade: Not Owned (Visit Yukimi Hot Springs Resort!)");
        snprintf(rows[5], 72, "Drink Health Potion [Have:%d -> Full HP]", g->potions);
        if (g->torch_lit)
            snprintf(rows[6], 72, "Extinguish Torch [F/LT] (Lit %ds, Spare:%d)", (int)g->torch_fuel_t + 1, g->torches);
        else
            snprintf(rows[6], 72, "Light Handheld Torch [F/LT] [Have:%d]", g->torches);
        if (g->has_antidote_skill)
            snprintf(rows[7], 72, "Cast Antidote [H/RB] (+15 HP, Cures Poison) | Berries:%d", g->loot[LOOT_WILD_BERRIES]);
        else if (g->poison_t > 0.0f || g->loot[LOOT_ANTIDOTE_HERB] > 0)
            snprintf(rows[7], 72, "Chew Antidote Herb [H/RB] (Have:%d) | Berries:%d", g->loot[LOOT_ANTIDOTE_HERB], g->loot[LOOT_WILD_BERRIES]);
        else
            snprintf(rows[7], 72, "Eat Wild Berry [Have:%d -> +25 HP | Herbs:%d]", g->loot[LOOT_WILD_BERRIES], g->loot[LOOT_ANTIDOTE_HERB]);
        if (g->in_tent)
            snprintf(rows[8], 72, "Pack Up Camp Tent [C/B] (Currently Resting Outside)");
        else if (g->zone != ZONE_ISLAND || g->is_underground)
            snprintf(rows[8], 72, "Camp Tent [C]: OUTDOORS ONLY (No Indoors / Dungeons)");
        else
            snprintf(rows[8], 72, "Pitch Camp Tent [C] (Real-Time Rest -> Well Rested!)");
        snprintf(rows[9], 72, "<< BACK TO GAME MENU [B / ESC]");

        int rh = (ph - 74) / 10;
        for (int i = 0; i < 10; i++) {
            int by = py + 52 + i * rh;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, rh - 3,
                       sel ? sp_rgb565(46, 114, 178) : (i == 9 ? sp_rgb565(32, 46, 74) : sp_rgb565(24, 36, 56)),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(108, 168, 148), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + (rh - 11) / 2, rows[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 18, "D-Pad / LS + A to Use  |  B Back to Menu  |  START Resume", sp_rgb565(176, 204, 236), 1);
    }
    else if (g->ui_mode == UI_CUSTOM_MAPS) {
        int pw = 560, ph = 380;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 24, 42), sp_rgb565(120, 245, 160), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "CUSTOM MAPS (/sd/maps/*.spmap)", sp_rgb565(120, 245, 160), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 38, "Build & expand linked regions in PC sprawl_flyover.exe!", sp_rgb565(202, 226, 250), 1);

        int total = 1 + (g->nmap_list < 7 ? g->nmap_list : 7);
        for (int i = 0; i < total; i++) {
            int by = py + 58 + i * 36;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, 32,
                       sel ? sp_rgb565(42, 118, 86) : sp_rgb565(26, 38, 58),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(108, 148, 186), false);
            char lbl[64];
            if (i == 0) snprintf(lbl, sizeof(lbl), "Built-In: Sprawl Isle (Read-Only Default)");
            else        snprintf(lbl, sizeof(lbl), "Custom Map: %s", g->map_list[i - 1]);
            sp_ui_draw_text(fb, W, H, px + 28, by + 10, lbl, sp_rgb565(255, 255, 255), 1);
        }
        if (g->nmap_list == 0) {
            sp_ui_draw_text(fb, W, H, px + 24, py + 110, "No custom .spmap files found in /sd/maps/ yet.", sp_rgb565(184, 208, 236), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 22, "Tap or Arrows+Enter to Load | B/Esc Back", sp_rgb565(180, 206, 236), 1);
    }
    else if (g->ui_mode == UI_PARTY) {
        int pw = 620, ph = 390;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 28, 34), sp_rgb565(120, 245, 160), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "PARTY & AI FOLLOWERS (UP TO 4 HEROES)", sp_rgb565(132, 252, 178), 2);
        sp_ui_draw_text(fb, W, H, px + 18, py + 38, "Followers fight, heal, and obey EMOTE [E] orders (sync over LAN when Hosting!)", sp_rgb565(202, 232, 224), 1);

        static const char *stance_names[3] = {
            "FOLLOW (Balanced Formation + Defend)",
            "ATTACK (Aggressive Chase 16m!)",
            "HOLD (Guard Current Position)"
        };
        char rows[7][76];
        for (int s = 0; s < SP_MAX_FOLLOWERS; s++) {
            const sp_follower_t *f = &g->followers[s];
            if (f->active) {
                snprintf(rows[s], sizeof(rows[s]), "Slot %d: %s (%s) HP %d/%d  [Tap: Cycle Class / Dismiss]",
                         s + 1, f->name, class_name_str(f->hero_class), f->hp, f->max_hp);
            } else {
                snprintf(rows[s], sizeof(rows[s]), "Slot %d: [EMPTY]  -> Tap to Summon Companion!", s + 1);
            }
        }
        snprintf(rows[3], sizeof(rows[3]), "Follower Stance: %s", stance_names[g->follower_stance < 3 ? g->follower_stance : 0]);
        snprintf(rows[4], sizeof(rows[4]), "FILL FULL 4-HERO PARTY! (Mina Priestess + Kael Boxer + Rowan Ranger)");
        snprintf(rows[5], sizeof(rows[5]), "Dismiss All AI Followers");
        snprintf(rows[6], sizeof(rows[6]), "Back to LAN Cross-Play Lobby [ESC]");

        for (int i = 0; i < 7; i++) {
            int by = py + 58 + i * 42;
            bool sel = (g->ui_cursor == i);
            uint16_t bg = (i == 4) ? sp_rgb565(26, 84, 58) : (i == 5 ? sp_rgb565(78, 34, 38) : sp_rgb565(24, 40, 54));
            draw_panel(fb, W, H, px + 18, by, pw - 36, 36,
                       sel ? sp_rgb565(46, 114, 168) : bg,
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(112, 186, 152), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 11, rows[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 20, "Tip: You can also talk to any town NPC and click 'Recruit to Party!'", sp_rgb565(184, 224, 212), 1);
    }
    else if (g->ui_mode == UI_FORGE) {
        /* Torg's Forge & Works: Master Smith (+1 upgrade for 5 pieces!) & Free 0G Starter Barrels! */
        int pw = 640, ph = 370;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(24, 18, 22), sp_rgb565(255, 178, 72), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "TORG'S FORGE & WORKS  -  BLACKSMITH", sp_rgb565(255, 216, 96), 2);

        char wlbl[36], albl[36], fsub[96];
        sp_world_weapon_label(g, wlbl, sizeof(wlbl));
        sp_world_armor_label(g, albl, sizeof(albl));
        int total_ep = g->equip_weap_pieces + g->equip_armor_pieces;
        snprintf(fsub, sizeof(fsub), "Equipped: %s  |  %s  |  Equip Pieces: %d (Need 5 per +1)",
                 wlbl, albl, total_ep);
        sp_ui_draw_text(fb, W, H, px + 18, py + 40, fsub, sp_rgb565(255, 232, 168), 1);
        sp_ui_draw_text(fb, W, H, px + 18, py + 56, "Bring any 5 salvaged equipment pieces from monsters to temper gear +1!", sp_rgb565(202, 222, 246), 1);

        char rows[5][84];
        snprintf(rows[0], sizeof(rows[0]), "Temper Weapon -> +%d : %s  [Cost: 5 Pieces | Have %d]",
                 g->weapon_plus + 1, wlbl, total_ep);
        snprintf(rows[1], sizeof(rows[1]), "Temper Wearable -> +%d : %s (+15 HP)  [Cost: 5 Pieces | Have %d]",
                 g->armor_plus + 1, albl, total_ep);
        snprintf(rows[2], sizeof(rows[2]), "Weapons Barrel: Grab Free Starter Weapon  (0G Value - Cannot Sell)");
        snprintf(rows[3], sizeof(rows[3]), "Wearables Barrel: Grab Free Starter Wearable  (0G Value - Cannot Sell)");
        snprintf(rows[4], sizeof(rows[4]), "Leave Forge [B / ESC]");

        for (int i = 0; i < 5; i++) {
            int by = py + 82 + i * 48;
            bool sel = (g->ui_cursor == i);
            bool can_up = (i < 2 && total_ep >= 5);
            uint16_t bg = can_up ? sp_rgb565(34, 82, 48) : (i == 4 ? sp_rgb565(48, 34, 42) : sp_rgb565(38, 30, 36));
            draw_panel(fb, W, H, px + 18, by, pw - 36, 40,
                       sel ? sp_rgb565(132, 74, 28) : bg,
                       sel ? sp_rgb565(255, 238, 112) : (can_up ? sp_rgb565(132, 252, 172) : sp_rgb565(186, 138, 92)), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 13, rows[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 22, "Tip: Died and lost gear? Grab free 0G Starter Gear or retrieve your Death Pack!", sp_rgb565(184, 214, 240), 1);
    }
    else if (g->ui_mode == UI_GOALS) {
        int pw = (W - 20 < 680) ? W - 20 : 680;
        int ph = (H - 16 < 448) ? H - 16 : 448;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(14, 20, 36), sp_rgb565(255, 224, 96), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 12, "GOAL CHOICE  -  STORYLINE & RADIAL QUESTS", sp_rgb565(255, 224, 96), 2);
        char gsub[96];
        snprintf(gsub, sizeof(gsub), "Select any quest to aim your Top Compass!  |  Story Seals: %d/7  |  Malakor Clears: %d",
                 (int)g->story_stage, (int)g->big_bad_clears);
        sp_ui_draw_text(fb, W, H, px + 18, py + 34, gsub, sp_rgb565(188, 224, 255), 1);

        static const char *st_desc[8] = {
            "Ch1 Seafoa: Talk to Chronicler Rowan for Tide Seal",
            "Ch2 Vampire Mire: Talk to Vesper in Mirehaven (Dusk Seal)",
            "Ch3 Ironspire: Talk to Artificer Cogswell (Gear Seal)",
            "Ch4 Highkeep: Talk to Baron Aldric (Oath Seal)",
            "Ch5 Silverleaf: Talk to Arch-Ranger Lyra (Heartwood Seal)",
            "Ch6 Yukimi Onsen: Talk to Mistress Hana (Frost Seal)",
            "Ch7 Khem-Sands: Talk to Oracle Nefertis (Sun-Disc Seal)",
            "Ch8 FINAL: Enter Aether Void Rift & Defeat MALAKOR!"
        };
        static const char *rd_desc[6] = {
            "Radial [Ironspire NW]: Sunken Foundry Vault (Castle)",
            "Radial [Highkeep N]: Blackcrag Ruined Bastion (Castle)",
            "Radial [Silverleaf E]: Web-Choked Hollow Cavern (Cave)",
            "Radial [Yukimi NE]: Frostbite Crystal Grotto (Grotto)",
            "Radial [Khem-Sands SE]: Sunken Pharaoh's Crypt (Crypt)",
            "Radial [Vampire Mire SW]: Howling Bog Catacombs (Cave)"
        };

        char rows[9][88];
        int stg = (g->story_stage < 8) ? (int)g->story_stage : 7;
        int pfound = sp_plaques_found_count(g);
        snprintf(rows[0], 88, "%s MAIN STORY: %s", (g->active_goal == 0) ? "[ACTIVE]" : "[TRACK ]", st_desc[stg]);
        for (int i = 0; i < 6; i++) {
            bool done = (g->radial_done_mask & (1u << i)) != 0;
            bool act = (g->active_goal == (uint8_t)(i + 1));
            snprintf(rows[i + 1], 88, "%s %s %s", act ? "[ACTIVE]" : "[TRACK ]", done ? "[DONE]" : "[OPEN]", rd_desc[i]);
        }
        snprintf(rows[7], 88, "%s %s Gotta Read Them All: %d/%d Found (%d Undiscovered | Tickets:%d)",
                 (g->active_goal == 7) ? "[ACTIVE]" : "[TRACK ]",
                 (pfound >= SP_PLAQUE_COUNT) ? "[DONE]" : "[SIDE]",
                 pfound, SP_PLAQUE_COUNT, SP_PLAQUE_COUNT - pfound, (int)g->follower_tickets);
        snprintf(rows[8], 88, "<< CLOSE GOAL CHOICE [B / ESC / G]");

        int rh = (ph - 76) / 9;
        for (int i = 0; i < 9; i++) {
            int by = py + 54 + i * rh;
            bool sel = (g->ui_cursor == i);
            bool act = (i <= 7 && g->active_goal == (uint8_t)i);
            uint16_t bg = act ? sp_rgb565(34, 82, 56) : (i == 0 ? sp_rgb565(48, 32, 74) : (i == 7 ? sp_rgb565(58, 42, 22) : (i == 8 ? sp_rgb565(36, 44, 66) : sp_rgb565(22, 32, 52))));
            draw_panel(fb, W, H, px + 18, by, pw - 36, rh - 4,
                       sel ? sp_rgb565(56, 112, 184) : bg,
                       sel ? sp_rgb565(255, 236, 96) : (act ? sp_rgb565(126, 252, 168) : sp_rgb565(116, 152, 198)), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + (rh - 11) / 2, rows[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 18, "Plaques stay hidden until discovered! Find Secret Plaques for Guild Follower Tickets!", sp_rgb565(184, 214, 240), 1);
    }
    else if (g->ui_mode == UI_GUILD_DESK) {
        int pw = (W - 24 < 640) ? W - 24 : 640;
        int ph = 390;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(26, 18, 34), sp_rgb565(255, 188, 214), false);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "USAGI'S ADVENTURERS' GUILD DESK", sp_rgb565(255, 206, 224), 2);
        char ginfo[96];
        int pf = sp_plaques_found_count(g);
        snprintf(ginfo, sizeof(ginfo), "Gotta Read Them All: %d/%d Found (%d Left)  |  Tickets: %d  |  Gold: %dG",
                 pf, SP_PLAQUE_COUNT, SP_PLAQUE_COUNT - pf, (int)g->follower_tickets, g->gold);
        sp_ui_draw_text(fb, W, H, px + 18, py + 40, ginfo, sp_rgb565(255, 236, 152), 1);
        sp_ui_draw_text(fb, W, H, px + 18, py + 56, "\"Welcome, Adventurer-san! Redeem a Follower Ticket or hire a Guild Ally!\"", sp_rgb565(224, 218, 246), 1);

        const char *cost_lbl = (g->follower_tickets > 0) ? "1 TICKET (FREE)" : "50G CONTRACT";
        char rows[6][84];
        snprintf(rows[0], 84, "Recruit KIRA (Guild Archer - Ranged Bow)       [%s]", cost_lbl);
        snprintf(rows[1], 84, "Recruit GARRICK (Guild Fighter - Heavy Blade)  [%s]", cost_lbl);
        snprintf(rows[2], 84, "Recruit LYRA (Guild Mage - Arcane Bolts)       [%s]", cost_lbl);
        snprintf(rows[3], 84, "Open 3x3 Guild Mission Contracts (Forest / Cave / Castle)");
        snprintf(rows[4], 84, "Dismiss All Current Followers (%d/3 Active)", sp_followers_count(g));
        snprintf(rows[5], 84, "<< Leave Reception Desk [B / ESC]");

        for (int i = 0; i < 6; i++) {
            int by = py + 80 + i * 44;
            bool sel = (g->ui_cursor == i);
            uint16_t bg = (i < 3) ? sp_rgb565(42, 30, 56) : (i == 5 ? sp_rgb565(36, 42, 58) : sp_rgb565(28, 42, 58));
            draw_panel(fb, W, H, px + 18, by, pw - 36, 38,
                       sel ? sp_rgb565(126, 58, 114) : bg,
                       sel ? sp_rgb565(255, 236, 112) : sp_rgb565(214, 156, 188), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 13, rows[i], sp_rgb565(255, 255, 255), 1);
        }
        sp_ui_draw_text(fb, W, H, px + 18, py + ph - 22, "Tip: Sleeping Beds are right through the East Archway! Guild Allies follow anywhere!", sp_rgb565(188, 224, 255), 1);
    }
}

/* ── Execute Selected Option for Current Modal ──────────────────────────── */
static void exec_modal_choice(sp_game_t *g, int idx) {
    if (g->ui_mode == UI_EMOTE) {
        if (idx >= 0 && idx < SP_EMOTE_COUNT) {
            sp_net_send_chat(g, g_emotes[idx].balloon_text, (uint8_t)(idx + 1));
            sp_followers_order(g, (uint8_t)idx);
            sp_audio_play_sfx(g, SP_SFX_EMOTE);
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_KIOSK) {
        if (idx >= 0 && idx < 9) {
            sp_mstyle_t s = (sp_mstyle_t)(idx / 3);
            sp_mdiff_t  d = (sp_mdiff_t)(idx % 3);
            uint32_t seed = (uint32_t)(papp_time_us() & 0xFFFFFFFFu) ^ 0xA55A1234u;
            g->return_x = g->px; g->return_z = g->pz;
            sp_world_load_mission(g, s, d, seed);
            sp_followers_warp_to_player(g);
            sp_net_sync_mission(g, s, d, seed);
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_SHOP) {
        if (idx == 0) {
            int earned = 0, cnt = 0;
            for (int i = 0; i < LOOT_COUNT; i++) {
                if (g->loot[i] > 0) {
                    earned += g->loot[i] * g_loot_defs[i].sell_price;
                    cnt += g->loot[i];
                    g->loot[i] = 0;
                }
            }
            g->gold += earned;
            if (cnt > 0) sp_audio_play_sfx(g, SP_SFX_COIN);
            char m[64];
            snprintf(m, sizeof(m), cnt > 0 ? "Sold %d loot for +%dG!" : "No monster loot to sell yet!", cnt, earned);
            sp_world_toast(g, m);
        } else if (idx == 1) {
            if (g->gold >= 15) { g->gold -= 15; g->coffee++; sp_world_toast(g, "Bought Hot Coffee! Offer it to an NPC!"); }
            else sp_world_toast(g, "Need 15G for Hot Coffee!");
        } else if (idx == 2) {
            if (g->gold >= 25) { g->gold -= 25; g->potions++; sp_world_toast(g, "Bought Health Potion!"); }
            else sp_world_toast(g, "Need 25G for Health Potion!");
        } else if (idx == 3) {
            if (g->gold >= 15) { g->gold -= 15; g->torches++; sp_audio_play_sfx(g, SP_SFX_COIN); sp_world_toast(g, "Bought Torch! Press [F] to light in dark caves!"); }
            else sp_world_toast(g, "Need 15G for a Torch!");
        } else if (idx == 4 && g->weapon_tier < 3) {
            int cost = (g->weapon_tier + 1) * 120;
            if (g->gold >= cost) { g->gold -= cost; g->weapon_tier++; sp_world_toast(g, "Weapon Upgraded! Attacks deal more damage!"); }
            else sp_world_toast(g, "Not enough gold for Weapon Upgrade!");
        } else if (idx == 5 && g->armor_tier < 3) {
            int cost = (g->armor_tier + 1) * 110;
            if (g->gold >= cost) { g->gold -= cost; g->armor_tier++; g->max_hp += 25; g->hp = g->max_hp; sp_world_toast(g, "Armor Upgraded! Max HP increased!"); }
            else sp_world_toast(g, "Not enough gold for Armor Upgrade!");
        }
    } else if (g->ui_mode == UI_NPC_CHAT) {
        sp_npc_t *n = &g->npcs[g->active_npc];
        if (n->has_custom_dlg && g->dlg_node >= 0 && g->dlg_node < n->num_dlg_nodes && idx < 3) {
            const sp_dlg_node_t *nd = &n->dlg_nodes[g->dlg_node];
            uint8_t act = nd->choice_action[idx];
            int8_t nxt  = nd->choice_next[idx];
            if (act == 1)      { g->ui_mode = UI_SHOP; g->ui_cursor = 0; return; }
            else if (act == 2) { sp_npc_offer_coffee(g, g->active_npc); return; }
            else if (act == 3) { g->ui_mode = UI_KIOSK; g->ui_cursor = 0; return; }
            else if (act == 4) { g->hp = g->max_hp; g->poison_t = 0.0f; sp_world_toast(g, "Healed to Full HP & Poison cured!"); }
            else if (act == 5) { g->ui_mode = UI_INN_BED; g->ui_cursor = 0; return; }
            else if (act == 6) {
                /* Seafoa Herbalist Antidote Fetch Quest (Gather 3 Antidote Herbs -> Learn Antidote Skill!) */
                if (g->has_antidote_skill) {
                    g->poison_t = 0.0f;
                    g->hp += 25; if (g->hp > g->max_hp) g->hp = g->max_hp;
                    sp_audio_play_sfx(g, SP_SFX_HEAL);
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s smiles: 'You already mastered Antidote! Press [H] anytime a spider poisons you. Fresh herbal tea (+25 HP)!'", n->name);
                    return;
                } else if (g->loot[LOOT_ANTIDOTE_HERB] >= 3) {
                    g->loot[LOOT_ANTIDOTE_HERB] -= 3;
                    g->has_antidote_skill = true;
                    g->herb_quest_state = 2;
                    g->poison_t = 0.0f;
                    sp_grant_shared_xp(g, 60, 40, "Herbalist Quest");
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_toast(g, "LEARNED SKILL: ANTIDOTE! Press [H] or MENU to cure Poison anytime!");
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s cheers: 'Perfect Antidote Herbs! I've taught you the ANTIDOTE skill! Press [H] anytime to purge spider venom!'", n->name);
                    return;
                } else {
                    g->herb_quest_state = 1;
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s: 'Bring me 3 Antidote Herbs (Have %d/3)! Look in the SW glade near that lone Spider - bright cyan star blooms!'",
                             n->name, g->loot[LOOT_ANTIDOTE_HERB]);
                    return;
                }
            } else if (act == 7) {
                /* Yukimi Onsen Paid Hot Springs Admission (15G -> Full HP, Stamina, Poison Cure & Well Rested!) */
                if (g->gold >= 15) {
                    g->gold -= 15;
                    g->hp = g->max_hp;
                    g->stamina = g->max_stamina;
                    g->poison_t = 0.0f;
                    g->well_rested_t = 600.0f;
                    sp_audio_play_sfx(g, SP_SFX_HEAL);
                    sp_world_toast(g, "Paid 15G for Yukimi Hot Springs! Full HP, Stamina & Well Rested!");
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s bows warmly: 'Enjoy our steaming mineral waters! Your aches melt away — Full HP, Stamina & Well Rested!'", n->name);
                } else {
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s smiles gently: 'Hot Springs entry is 15G, traveler. Come back anytime for a steaming soak!'", n->name);
                }
                return;
            } else if (act == 8) {
                /* Yukimi Onsen Traditional Katana Blade (80G to acquire, free equip toggle afterward!) */
                if (g->has_katana) {
                    g->equip_katana = !g->equip_katana;
                    g->weapon_armed = true;
                    sp_audio_play_sfx(g, SP_SFX_PICK);
                    sp_world_toast(g, g->equip_katana ? "Equipped Curved Katana! (+10 Fast Slash)" : "Sheathed Katana — using class weapon.");
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s nods: '%s'", n->name,
                             g->equip_katana ? "Your Katana gleams in the snow! Balanced, razor-sharp, and swift." : "Your Katana rests safely in your Hero Bag whenever you want it.");
                } else if (g->gold >= 80) {
                    g->gold -= 80;
                    g->has_katana = true;
                    g->equip_katana = true;
                    g->weapon_armed = true;
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_toast(g, "ACQUIRED KATANA! Drawn & Equipped (+10 Fast Slash, toggle anytime in Hero Bag!)");
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s presents a folded-steel Katana: 'Wield it with calm spirit! You can toggle it anytime in your Hero Bag.'", n->name);
                } else {
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s: 'This hand-folded Katana is 80G (Have %dG). Finest curved steel in the northern peaks!'", n->name, g->gold);
                }
                return;
            } else if (act == 9) {
                /* Gnomish Gunpowder Rocket Launch Ticket (25G!) */
                if (g->has_rocket_ticket) {
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s grins: 'You already hold a Golden Blast-Pass! Step up to the Sketchy Rocket & press [A] to launch!'", n->name);
                } else if (g->gold >= 25) {
                    g->gold -= 25;
                    g->has_rocket_ticket = true;
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_toast(g, "Bought Aether Rocket Ticket (25G)! Walk to the Sketchy Metal Rocket & press [A]!");
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s stamps your pass: 'One Aether Rocket Ticket! Walk over to the rocket & press [A] — it'll be a real BLAST!'", n->name);
                } else {
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s chuckles: 'Gunpowder isn't free — 25G a ticket (Have %dG)! Don't blow your budget yet!'", n->name, g->gold);
                }
                return;
            } else if (act == 10) {
                static const char *seal_names[7] = {
                    "Tide Seal (Seafoa)", "Dusk Seal (Vampire Mire)", "Gear Seal (Ironspire)",
                    "Oath Seal (Highkeep)", "Heartwood Seal (Silverleaf)", "Frost-Spring Seal (Yukimi)", "Sun-Disc Seal (Khem-Sands)"
                };
                if (g->story_stage < 7) {
                    const char *sn = seal_names[g->story_stage];
                    g->story_stage++;
                    g->active_goal = 0;
                    g->gold += 80;
                    sp_grant_shared_xp(g, 120, 0, "Story Seal");
                    sp_audio_play_sfx(g, SP_SFX_COIN);
                    sp_world_save_game(g);
                    if (g->story_stage >= 7) {
                        sp_world_toast(g, "ALL 7 SEALS GATHERED! Malakor's Void Rift at Aether Coast is UNLOCKED!");
                        snprintf(g->npc_reply, sizeof(g->npc_reply),
                                 "%s: 'You hold the final %s! The Void Rift at Aether Coast is UNLOCKED — follow your compass and banish Malakor!'", n->name, sn);
                    } else {
                        char smsg[96];
                        snprintf(smsg, sizeof(smsg), "STORY SEAL %d/7: %s! +120 XP +80G! Compass updated!", (int)g->story_stage, sn);
                        sp_world_toast(g, smsg);
                        snprintf(g->npc_reply, sizeof(g->npc_reply),
                                 "%s entrusts you with the %s! (%d/7 Seals — Follow your Top Compass to the next realm!)", n->name, sn, (int)g->story_stage);
                    }
                } else {
                    snprintf(g->npc_reply, sizeof(g->npc_reply),
                             "%s: 'All 7 Seals shine in your pack! Head to the Void Rift at Aether Coast to confront Malakor!'", n->name);
                }
                return;
            } else if (act >= 11 && act <= 16) {
                int ri = act - 11;
                g->active_goal = (uint8_t)(ri + 1);
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_save_game(g);
                sp_world_toast(g, "Radial Dungeon Quest tracked! Follow the Gold Diamond on your Top Compass!");
                snprintf(g->npc_reply, sizeof(g->npc_reply),
                         "%s marks the remote dungeon on your Compass: 'Clear the boss inside for +150G & salvaged Forge gear!'", n->name);
                return;
            }

            if (nxt >= 0 && nxt < n->num_dlg_nodes) {
                g->dlg_node = nxt;
                snprintf(g->npc_reply, sizeof(g->npc_reply), "%s: \"%s\"", n->name, n->dlg_nodes[nxt].npc_text);
            } else if (nxt < 0) {
                g->ui_mode = UI_NONE;
            }
            return;
        }
        if (n->has_custom_dlg) {
            if (idx == 3) { sp_followers_toggle_npc(g, g->active_npc); g->ui_mode = UI_NONE; }
            else if (idx == 4) sp_ui_open_kb(g, 1, "");
            else g->ui_mode = UI_NONE;
            return;
        }
        if (idx == 0) sp_npc_offer_coffee(g, g->active_npc);
        else if (idx == 1) sp_npc_reply_topic(g, g->active_npc, 0);
        else if (idx == 2) sp_npc_reply_topic(g, g->active_npc, 1);
        else if (idx == 3) { sp_followers_toggle_npc(g, g->active_npc); g->ui_mode = UI_NONE; }
        else if (idx == 4) {
            if (n->role_id == 0) {
                if (g->gold >= 15) { g->gold -= 15; g->coffee++; snprintf(g->npc_reply, sizeof(g->npc_reply), "%s slides over a fresh cup of Hot Coffee! (Have %d.)", n->name, g->coffee); }
                else snprintf(g->npc_reply, sizeof(g->npc_reply), "%s smiles: 'It's 15G a cup—grab some loot and I'll pour you a fresh one!'", n->name);
            } else if (n->role_id == 1) {
                g->ui_mode = UI_SHOP; g->ui_cursor = 0;
            } else if (n->role_id == 2) {
                g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
            } else {
                sp_ui_open_kb(g, 1, "");
            }
        } else if (idx == 5) {
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_INN_BED) {
        if (idx == 0) {
            g->hp = g->max_hp;
            bool ok = sp_world_save_game(g);
            sp_world_toast(g, ok ? "You rest for a while. Full HP & progress saved!" : "You rest for a while. Full HP restored!");
            g->ui_mode = UI_NONE;
        } else if (idx == 1) {
            g->hp = g->max_hp;
            sp_world_save_game(g);
            g->quit_requested = true;
        } else {
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_LAN_LOBBY) {
        if (idx == 0) {
            if (g->lan_role == LAN_HOST) sp_net_disconnect(g);
            else sp_net_start_host(g);
        } else if (idx == 1) {
            sp_net_scan_lan(g);
        } else if (idx == 2) {
            sp_ui_open_kb(g, 2, g->join_ip_str);
        } else if (idx == 3) {
            sp_ui_open_kb(g, 3, g->player_name);
        } else if (idx == 4) {
            g->ui_mode = UI_PARTY; g->ui_cursor = 0;
        } else if (idx >= 5 && idx < 5 + g->ndiscovered) {
            sp_lan_host_info_t *h = &g->discovered[idx - 5];
            sp_net_join_ip(g, h->ip, h->port);
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_PARTY) {
        if (idx >= 0 && idx < SP_MAX_FOLLOWERS) {
            sp_followers_cycle_slot(g, idx);
        } else if (idx == 3) {
            g->follower_stance = (sp_fstance_t)(((int)g->follower_stance + 1) % 3);
        } else if (idx == 4) {
            sp_followers_fill_party(g);
            g->ui_mode = UI_NONE;
        } else if (idx == 5) {
            sp_followers_dismiss_all(g);
        } else if (idx == 6) {
            g->ui_mode = UI_LAN_LOBBY; g->ui_cursor = 0;
        }
    } else if (g->ui_mode == UI_PAUSE) {
        if (idx == 0) g->ui_mode = UI_NONE;
        else if (idx == 1) { g->ui_mode = UI_GOALS; g->ui_cursor = g->active_goal; }
        else if (idx == 2) { g->ui_mode = UI_EMOTE; g->ui_cursor = 0; }
        else if (idx == 3) { g->ui_mode = UI_SET_DISPLAY; g->ui_cursor = 0; }
        else if (idx == 4) { g->ui_mode = UI_SET_CONTROLS; g->ui_cursor = 0; g->ctrl_rebinding = -1; }
        else if (idx == 5) { g->ui_mode = UI_SET_HERO; g->ui_cursor = 0; }
        else if (idx == 6) { g->ui_mode = UI_LAN_LOBBY; g->ui_cursor = 0; sp_net_scan_lan(g); }
        else if (idx == 7) { sp_cmap_scan_dir(g); g->ui_mode = UI_CUSTOM_MAPS; g->ui_cursor = 0; }
        else if (idx == 8) {
            bool ok = sp_world_save_game(g);
            sp_world_toast(g, ok ? "Game Saved! (Hero, Story Seals, Goals & Position saved!)" : "Save failed (check SD card).");
            g->ui_mode = UI_NONE;
        } else if (idx == 9) {
            sp_world_save_game(g);
            g->quit_requested = true;
        }
    } else if (g->ui_mode == UI_SET_DISPLAY) {
        if (idx == 0) {
            g->first_person = !g->first_person;
            sp_world_toast(g, g->first_person ? "Camera View: First-Person (FPS Boost!)" : "Camera View: Third-Person Chase");
        } else if (idx == 1) {
            g->brightness_lvl = (uint8_t)((g->brightness_lvl + 1) % 5);
        } else if (idx == 2) {
            static const int scales[6] = { 40, 50, 67, 78, 88, 100 };
            int cur = 2;
            for (int k = 0; k < 6; k++) if (g->render_scale == scales[k]) { cur = k; break; }
            g->render_scale = scales[(cur + 1) % 6];
            g->active_rscale = g->render_scale;
            e3d_set_render_scale(g->e3d, g->render_scale);
        } else if (idx == 3) {
            g->perf_surf = !g->perf_surf;
            g->surf_recreate_req = true;
            sp_world_toast(g, g->perf_surf ? "PPA Performance Surface ON (Hardware Scaled +FPS!)" : "Native Sharp UI Surface Restored!");
        } else if (idx == 4) {
            g->dyn_scale = !g->dyn_scale;
            if (!g->dyn_scale) { g->active_rscale = g->render_scale; e3d_set_render_scale(g->e3d, g->render_scale); }
        } else if (idx == 5) {
            g->draw_dist = (uint8_t)((g->draw_dist + 1) % 3);
        } else if (idx == 6) {
            if (g->fog_mode < 3) g->fog_mode++;
            else { g->fog_mode = 0; g->far_lod = !g->far_lod; }
        } else if (idx == 7) {
            int st = (g->aa_mode ? 1 : 0) | (g->show_fps ? 2 : 0);
            st = (st + 1) & 3;
            g->aa_mode = (st & 1) ? 1 : 0;
            g->show_fps = (st & 2) != 0;
            e3d_set_aa(g->e3d, g->aa_mode);
        } else if (idx == 8) {
            static const uint8_t caps[4] = { 0, 20, 30, 60 };
            int cur = 0;
            for (int k = 0; k < 4; k++) if (g->target_fps == caps[k]) { cur = k; break; }
            g->target_fps = caps[(cur + 1) & 3];
        } else if (idx == 9) {
            static const int vols[5] = { 0, 25, 50, 75, 100 };
            int cur = 3;
            for (int k = 0; k < 5; k++) if (g->audio_vol == vols[k]) { cur = k; break; }
            g->audio_vol = vols[(cur + 1) % 5];
            sp_audio_apply_settings(g);
            if (g->audio_vol > 0) sp_audio_play_sfx(g, SP_SFX_PICK);
        } else if (idx == 10) {
            g->audio_mode = (uint8_t)((g->audio_mode + 1) % 4);
            sp_audio_apply_settings(g);
            if (g->audio_mode == 0 || g->audio_mode == 1) sp_audio_play_sfx(g, SP_SFX_EMOTE);
        } else if (idx == 11) {
            sp_toggle_voice_audio(g);
        } else if (idx == 12) {
            sp_audio_play_sfx(g, SP_SFX_COIN);
        } else if (idx == 13) {
            sp_world_save_game(g);
            g->ui_mode = UI_PAUSE; g->ui_cursor = 2;
            return;
        }
        sp_world_save_game(g);
    } else if (g->ui_mode == UI_SET_CONTROLS) {
        if (idx == 0) {
            sp_ctrl_apply_preset(g, 0);
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_save_game(g);
            sp_world_toast(g, "Layout: SKYRIM (Xbox) applied & saved!");
        } else if (idx == 1) {
            sp_ctrl_apply_preset(g, 1);
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_save_game(g);
            sp_world_toast(g, "Layout: CLASSIC HANDHELD applied & saved!");
        } else if (idx == 2) {
            g->ctrl_preset = 2;
            sp_world_toast(g, "Custom Mode! Select any action below to rebind its button.");
        } else if (idx == 3) {
            g->ctrl_rebinding = -1;
            sp_world_save_game(g);
            g->ui_mode = UI_PAUSE; g->ui_cursor = 2;
        } else if (idx >= 4 && idx < 4 + ACT_COUNT) {
            g->ctrl_rebinding = (int8_t)(idx - 4);
            sp_audio_play_sfx(g, SP_SFX_PICK);
            char rm[72];
            snprintf(rm, sizeof(rm), "Press any controller button for '%s' (Esc to cancel)...", s_ctrl_act_names[g->ctrl_rebinding]);
            sp_world_toast(g, rm);
        }
    } else if (g->ui_mode == UI_SET_HERO) {
        if (idx == 0) {
            sp_ui_open_kb(g, 4, g->player_name);
        } else if (idx == 1) {
            g->hero_class = (sp_class_t)((g->hero_class + 1) % CLASS_COUNT);
            char msg[64]; snprintf(msg, sizeof(msg), "Switched Hero Class to %s!", class_name_str(g->hero_class));
            sp_world_toast(g, msg);
        } else if (idx == 2) {
            sp_toggle_sneak(g);
        } else if (idx == 3) {
            sp_toggle_weapon(g);
        } else if (idx == 4) {
            if (g->has_katana) {
                g->equip_katana = !g->equip_katana;
                g->weapon_armed = true;
                sp_audio_play_sfx(g, SP_SFX_PICK);
                sp_world_toast(g, g->equip_katana ? "Equipped Katana Blade! (+10 Fast Slash)" : "Switched back to Class Weapon.");
            } else {
                sp_world_toast(g, "Visit Kenji at Yukimi Hot Springs (NE snow peak) to acquire a Katana!");
            }
        } else if (idx == 5) {
            if (g->potions > 0) { g->potions--; g->hp = g->max_hp; sp_audio_play_sfx(g, SP_SFX_HEAL); sp_world_toast(g, "Drank Health Potion! Full HP."); }
            else sp_world_toast(g, "No potions left! Visit Bram's Shop.");
            g->ui_mode = UI_NONE;
        } else if (idx == 6) {
            sp_toggle_torch(g);
            g->ui_mode = UI_NONE;
        } else if (idx == 7) {
            if (g->has_antidote_skill || g->poison_t > 0.0f || g->loot[LOOT_ANTIDOTE_HERB] > 0) {
                sp_cast_antidote(g);
            } else if (g->loot[LOOT_WILD_BERRIES] > 0) {
                g->loot[LOOT_WILD_BERRIES]--;
                g->hp += 25; if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_toast(g, "Ate Wild Berries! +25 HP.");
            } else {
                sp_world_toast(g, "No Antidote Herbs or Wild Berries yet!");
            }
            g->ui_mode = UI_NONE;
        } else if (idx == 8) {
            sp_toggle_camp_tent(g);
            g->ui_mode = UI_NONE;
        } else if (idx == 9) {
            g->ui_mode = UI_PAUSE; g->ui_cursor = 4;
        }
    } else if (g->ui_mode == UI_CUSTOM_MAPS) {
        if (idx == 0) {
            sp_npcs_init(g);
            sp_world_load_island(g, 132.0f, 60.0f);
            g->ui_mode = UI_NONE;
        } else if (idx > 0 && idx - 1 < g->nmap_list) {
            sp_cmap_load_file(g, g->map_list[idx - 1], 0, 0, false);
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_FORGE) {
        int total_ep = g->equip_weap_pieces + g->equip_armor_pieces;
        if (idx == 0) {
            if (total_ep >= 5) {
                consume_5_equip_pieces(g, true);
                g->weapon_plus++;
                g->has_starter_weap = true;
                g->weapon_armed = true;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_save_game(g);
                char wlbl[36], fmsg[88];
                sp_world_weapon_label(g, wlbl, sizeof(wlbl));
                snprintf(fmsg, sizeof(fmsg), "Torg tempered your weapon into %s! (+5 ATK!)", wlbl);
                sp_world_toast(g, fmsg);
            } else {
                char fmsg[84];
                snprintf(fmsg, sizeof(fmsg), "Need 5 salvaged equipment pieces to temper +1 (Have %d/5)!", total_ep);
                sp_world_toast(g, fmsg);
            }
        } else if (idx == 1) {
            if (total_ep >= 5) {
                consume_5_equip_pieces(g, false);
                g->armor_plus++;
                g->has_starter_armor = true;
                g->max_hp += 15;
                g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_COIN);
                sp_world_save_game(g);
                char albl[36], fmsg[88];
                sp_world_armor_label(g, albl, sizeof(albl));
                snprintf(fmsg, sizeof(fmsg), "Torg reinforced your gear into %s! (+2 DEF, +15 HP!)", albl);
                sp_world_toast(g, fmsg);
            } else {
                char fmsg[84];
                snprintf(fmsg, sizeof(fmsg), "Need 5 salvaged equipment pieces to temper +1 (Have %d/5)!", total_ep);
                sp_world_toast(g, fmsg);
            }
        } else if (idx == 2) {
            g->has_starter_weap = true;
            g->weapon_armed = true;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, "Equipped free Starter Weapon (0G value) from the Weapons Barrel!");
        } else if (idx == 3) {
            g->has_starter_armor = true;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_toast(g, "Equipped free Starter Wearable (0G value) from the Wearables Barrel!");
        } else {
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_GOALS) {
        if (idx >= 0 && idx <= 7) {
            g->active_goal = (uint8_t)idx;
            sp_audio_play_sfx(g, SP_SFX_PICK);
            sp_world_save_game(g);
            sp_world_toast(g, idx == 0 ? "Compass set to MAIN STORYLINE!" :
                              (idx == 7 ? "Tracking Side Quest: Gotta Read Them All (No Spoilers)!" :
                                          "Compass set to Remote Radial Dungeon!"));
            g->ui_mode = UI_NONE;
        } else {
            g->ui_mode = UI_NONE;
        }
    } else if (g->ui_mode == UI_GUILD_DESK) {
        if (idx >= 0 && idx <= 2) {
            sp_followers_recruit_guild(g, idx, true);
            sp_audio_play_sfx(g, SP_SFX_PICK);
        } else if (idx == 3) {
            g->ui_mode = UI_KIOSK; g->ui_cursor = 0;
        } else if (idx == 4) {
            sp_followers_dismiss_all(g);
            sp_audio_play_sfx(g, SP_SFX_PICK);
        } else {
            g->ui_mode = UI_NONE;
        }
    }
}

/* ── Touch / Mouse Hit Testing ──────────────────────────────────────────── */
bool sp_ui_handle_touch(sp_game_t *g, int tx, int ty, bool pressed, bool down) {
    int W = g->fb_w, H = g->fb_h;
    int cx = W / 2, cy = H / 2;

    if (g->ui_mode != UI_NONE) {
        g->pad_dragging = false;
        g->pad_jx = 0.0f; g->pad_jy = 0.0f;
        if (!pressed) return true;

        if (g->ui_mode == UI_EMOTE) {
            int pw = W - 24 < 620 ? W - 24 : 620, ph = 310;
            int px = cx - pw / 2, py = cy - ph / 2;
            int cw = (pw - 44) / 4, ch = 66;
            for (int i = 0; i < SP_EMOTE_COUNT; i++) {
                rect_t r = { px + 16 + (i % 4) * (cw + 4), py + 52 + (i / 4) * (ch + 8), cw, ch };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_CHAT_KB) {
            int pw = W - 20 < 660 ? W - 20 : 660, ph = 340;
            int px = cx - pw / 2, py = H - ph - 24; if (py < 20) py = 20;
            int kw = (pw - 44) / 11, kh = 42;
            for (int r = 0; r < 4; r++) {
                const char *row = s_kb_rows[r];
                int rlen = (int)strlen(row);
                int rx0 = px + 18 + ((11 - rlen) * kw) / 2;
                for (int c = 0; c < rlen; c++) {
                    rect_t kr = { rx0 + c * kw, py + 90 + r * (kh + 6), kw - 4, kh };
                    if (pt_in(kr, tx, ty)) {
                        if (g->kb_len < (int)sizeof(g->kb_buf) - 2) {
                            g->kb_buf[g->kb_len++] = row[c];
                            g->kb_buf[g->kb_len] = '\0';
                        }
                        return true;
                    }
                }
            }
            int by = py + ph - 52, aw = (pw - 48) / 4;
            for (int i = 0; i < 4; i++) {
                rect_t ar = { px + 16 + i * (aw + 5), by, aw, 38 };
                if (pt_in(ar, tx, ty)) {
                    if (i == 0 && g->kb_len < (int)sizeof(g->kb_buf) - 2) { g->kb_buf[g->kb_len++] = ' '; g->kb_buf[g->kb_len] = '\0'; }
                    else if (i == 1 && g->kb_len > 0) { g->kb_buf[--g->kb_len] = '\0'; }
                    else if (i == 2) kb_submit(g);
                    else if (i == 3) g->ui_mode = (g->kb_target == 1) ? UI_NPC_CHAT : (g->kb_target >= 2 ? UI_LAN_LOBBY : UI_NONE);
                    return true;
                }
            }
            return true;
        }
        if (g->ui_mode == UI_KIOSK) {
            int pw = W - 20 < 660 ? W - 20 : 660, ph = 360;
            int px = cx - pw / 2, py = cy - ph / 2;
            int cw = (pw - 48) / 3, ch = 78;
            for (int s = 0; s < 3; s++) for (int d = 0; d < 3; d++) {
                rect_t r = { px + 16 + d * (cw + 8), py + 58 + s * (ch + 10), cw, ch };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, s * 3 + d); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_SHOP) {
            int pw = W - 20 < 620 ? W - 20 : 620, ph = 398;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 6; i++) {
                rect_t r = { px + 18, py + 50 + i * 40, pw - 36, 35 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_NPC_CHAT) {
            int pw = W - 20 < 660 ? W - 20 : 660, ph = 350;
            int px = cx - pw / 2, py = cy - ph / 2;
            int bw = (pw - 44) / 2, bh = 44;
            for (int i = 0; i < 6; i++) {
                rect_t r = { px + 16 + (i % 2) * (bw + 12), py + 176 + (i / 2) * (bh + 8), bw, bh };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_INN_BED) {
            int pw = 510, ph = 230, px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 3; i++) {
                rect_t r = { px + 18, py + 76 + i * 44, pw - 36, 36 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_LAN_LOBBY) {
            int pw = W - 20 < 660 ? W - 20 : 660, ph = 370;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 5; i++) {
                rect_t r = { px + 18, py + 58 + i * 40, pw - 36, 34 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            for (int i = 0; i < g->ndiscovered && i < 2; i++) {
                rect_t r = { px + 18, py + 284 + i * 36, pw - 36, 32 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, 5 + i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_PAUSE) {
            int pw = (W - 20 < 520) ? W - 20 : 520;
            int ph = (H - 16 < 436) ? H - 16 : 436;
            int px = cx - pw / 2, py = cy - ph / 2;
            int rh = (ph - 76) / 10;
            for (int i = 0; i < 10; i++) {
                rect_t r = { px + 18, py + 54 + i * rh, pw - 36, rh - 4 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_SET_DISPLAY) {
            int pw = (W - 22 < 840) ? W - 22 : 840;
            int ph = (H - 22 < 438) ? H - 22 : 438;
            int px = cx - pw / 2, py = cy - ph / 2;
            int col_w = (pw - 48) / 2;
            int lx = px + 18, rx = px + 30 + col_w;
            int rh = (ph - 96) / 9;
            for (int i = 0; i < 9; i++) {
                rect_t r = { lx, py + 66 + i * rh, col_w, rh - 3 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            int arh = (ph - 120) / 5;
            for (int i = 0; i < 5; i++) {
                rect_t r = { rx, py + 92 + i * arh, col_w, arh - 6 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = 9 + i; exec_modal_choice(g, 9 + i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) { g->ui_mode = UI_PAUSE; g->ui_cursor = 2; }
            return true;
        }
        if (g->ui_mode == UI_SET_CONTROLS) {
            int pw = (W - 16 < 920) ? W - 16 : 920;
            int ph = (H - 16 < 516) ? H - 16 : 516;
            int px = cx - pw / 2, py = cy - ph / 2;
            int tw = (pw - 52) / 4;
            for (int i = 0; i < 4; i++) {
                rect_t r = { px + 14 + i * (tw + 8), py + 30, tw, 24 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            int gy0 = py + 236, gw = (pw - 42) / 2, gh = (ph - 262) / 6;
            if (gh < 22) gh = 22;
            for (int a = 0; a < ACT_COUNT; a++) {
                int col = a / 6, row = a % 6;
                rect_t r = { px + 14 + col * (gw + 14), gy0 + row * gh, gw, gh - 3 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = 4 + a; exec_modal_choice(g, 4 + a); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) { g->ctrl_rebinding = -1; g->ui_mode = UI_PAUSE; g->ui_cursor = 2; }
            return true;
        }
        if (g->ui_mode == UI_SET_HERO) {
            int pw = (W - 20 < 560) ? W - 20 : 560;
            int ph = (H - 20 < 420) ? H - 20 : 420;
            int px = cx - pw / 2, py = cy - ph / 2;
            int rh = (ph - 74) / 10;
            for (int i = 0; i < 10; i++) {
                rect_t r = { px + 18, py + 52 + i * rh, pw - 36, rh - 3 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) { g->ui_mode = UI_PAUSE; g->ui_cursor = 4; }
            return true;
        }
        if (g->ui_mode == UI_CUSTOM_MAPS) {
            int pw = W - 20 < 560 ? W - 20 : 560, ph = 380;
            int px = cx - pw / 2, py = cy - ph / 2;
            int total = 1 + (g->nmap_list < 7 ? g->nmap_list : 7);
            for (int i = 0; i < total; i++) {
                rect_t r = { px + 18, py + 58 + i * 36, pw - 36, 32 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_PARTY) {
            int pw = W - 20 < 620 ? W - 20 : 620, ph = 390;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 7; i++) {
                rect_t r = { px + 18, py + 58 + i * 42, pw - 36, 36 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_FORGE) {
            int pw = W - 20 < 640 ? W - 20 : 640, ph = 370;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 5; i++) {
                rect_t r = { px + 18, py + 82 + i * 48, pw - 36, 40 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_GOALS) {
            int pw = (W - 20 < 680) ? W - 20 : 680;
            int ph = (H - 16 < 448) ? H - 16 : 448;
            int px = cx - pw / 2, py = cy - ph / 2;
            int rh = (ph - 76) / 9;
            for (int i = 0; i < 9; i++) {
                rect_t r = { px + 18, py + 54 + i * rh, pw - 36, rh - 4 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        if (g->ui_mode == UI_GUILD_DESK) {
            int pw = (W - 24 < 640) ? W - 24 : 640, ph = 390;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 6; i++) {
                rect_t r = { px + 18, py + 80 + i * 44, pw - 36, 38 };
                if (pt_in(r, tx, ty)) { g->ui_cursor = i; exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
            return true;
        }
        return true;
    }

    /* Gameplay HUD touch buttons + left circle pad + 360-degree touch camera look! */
    rect_t b_hit, b_act, b_chat, b_emote, b_lan, b_map, b_caml, b_camr;
    int pad_cx, pad_cy, pad_r;
    get_hud_rects(g, &b_hit, &b_act, &b_chat, &b_emote, &b_lan, &b_map, &b_caml, &b_camr, &pad_cx, &pad_cy, &pad_r);

    g->cam_btn_dir = 0;
    if (down) {
        if (pt_in(b_caml, tx, ty)) { g->cam_btn_dir = -1; return true; }
        if (pt_in(b_camr, tx, ty)) { g->cam_btn_dir =  1; return true; }
    }

    if (pressed) {
        if (pt_in(b_chat, tx, ty))  { sp_ui_open_kb(g, 0, ""); return true; }
        if (pt_in(b_emote, tx, ty)) { g->ui_mode = UI_EMOTE; g->ui_cursor = 0; return true; }
        if (pt_in(b_lan, tx, ty))   { g->ui_mode = UI_LAN_LOBBY; g->ui_cursor = 0; sp_net_scan_lan(g); return true; }
        if (pt_in(b_map, tx, ty))   { g->ui_mode = UI_PAUSE; g->ui_cursor = 0; return true; }
        int dx = tx - pad_cx, dy = ty - pad_cy;
        if (dx * dx + dy * dy <= (pad_r + 24) * (pad_r + 24)) {
            g->pad_dragging = true;
        } else if (!pt_in(b_hit, tx, ty) && !pt_in(b_act, tx, ty)) {
            /* Drag anywhere on the open 3D screen to smoothly look around 360 degrees + Up/Down! */
            g->cam_dragging = true;
            g->cam_last_x = tx;
            g->cam_last_y = ty;
        }
    }
    if (!down) {
        g->pad_dragging = false;
        g->cam_dragging = false;
        g->pad_jx = 0.0f; g->pad_jy = 0.0f;
    } else if (g->pad_dragging) {
        float dx = (float)(tx - pad_cx) / (float)pad_r;
        float dy = (float)(ty - pad_cy) / (float)pad_r;
        float m = sqrtf(dx * dx + dy * dy);
        if (m > 1.0f) { dx /= m; dy /= m; }
        g->pad_jx = dx; g->pad_jy = dy;
    } else if (g->cam_dragging) {
        int mdx = tx - g->cam_last_x;
        int mdy = ty - g->cam_last_y;
        g->cam_last_x = tx;
        g->cam_last_y = ty;
        g->cam_yaw += (float)mdx * 0.45f;
        g->cam_pitch -= (float)mdy * 0.30f;
        while (g->cam_yaw < 0.0f) g->cam_yaw += 360.0f;
        while (g->cam_yaw >= 360.0f) g->cam_yaw -= 360.0f;
        if (g->first_person) {
            if (g->cam_pitch < -45.0f) g->cam_pitch = -45.0f;
            if (g->cam_pitch >  45.0f) g->cam_pitch =  45.0f;
        } else {
            if (g->cam_pitch < -44.0f) g->cam_pitch = -44.0f;
            if (g->cam_pitch >  -8.0f) g->cam_pitch =  -8.0f;
        }
    }
    return false;
}

/* ── Gamepad & Keyboard Navigation Inside Modals ────────────────────────── */
bool sp_ui_handle_buttons(sp_game_t *g, uint32_t newly_pressed, char typed_char, bool bs_pressed, bool enter_pressed) {
    if (g->ui_mode == UI_NONE) return false;

    if (g->ui_mode == UI_CHAT_KB) {
        /* Direct PC keyboard typing works immediately inside OSK! */
        if (typed_char >= 32 && typed_char <= 126 && g->kb_len < (int)sizeof(g->kb_buf) - 2) {
            g->kb_buf[g->kb_len++] = typed_char;
            g->kb_buf[g->kb_len] = '\0';
            return true;
        }
        if (bs_pressed && g->kb_len > 0) {
            g->kb_buf[--g->kb_len] = '\0';
            return true;
        }
        if (enter_pressed) {
            kb_submit(g);
            return true;
        }
        if (newly_pressed & PAPP_BTN_B) {
            g->ui_mode = (g->kb_target == 1) ? UI_NPC_CHAT : (g->kb_target >= 2 ? UI_LAN_LOBBY : UI_NONE);
            return true;
        }
        if (newly_pressed & PAPP_BTN_UP)    g->kb_row = (g->kb_row + 4) % 5;
        if (newly_pressed & PAPP_BTN_DOWN)  g->kb_row = (g->kb_row + 1) % 5;
        int max_c = (g->kb_row == 4) ? 4 : (int)strlen(s_kb_rows[g->kb_row]);
        if (g->kb_col >= max_c) g->kb_col = max_c - 1;
        if (newly_pressed & PAPP_BTN_LEFT)  g->kb_col = (g->kb_col + max_c - 1) % max_c;
        if (newly_pressed & PAPP_BTN_RIGHT) g->kb_col = (g->kb_col + 1) % max_c;
        if (newly_pressed & PAPP_BTN_A) {
            if (g->kb_row < 4) {
                if (g->kb_len < (int)sizeof(g->kb_buf) - 2) {
                    g->kb_buf[g->kb_len++] = s_kb_rows[g->kb_row][g->kb_col];
                    g->kb_buf[g->kb_len] = '\0';
                }
            } else {
                if (g->kb_col == 0 && g->kb_len < (int)sizeof(g->kb_buf) - 2) { g->kb_buf[g->kb_len++] = ' '; g->kb_buf[g->kb_len] = '\0'; }
                else if (g->kb_col == 1 && g->kb_len > 0) g->kb_buf[--g->kb_len] = '\0';
                else if (g->kb_col == 2) kb_submit(g);
                else g->ui_mode = (g->kb_target == 1) ? UI_NPC_CHAT : (g->kb_target >= 2 ? UI_LAN_LOBBY : UI_NONE);
            }
        }
        return true;
    }

    if (newly_pressed & PAPP_BTN_START) {
        g->ctrl_rebinding = -1;
        g->ui_mode = UI_NONE;
        return true;
    }
    if (newly_pressed & PAPP_BTN_B) {
        g->ctrl_rebinding = -1;
        if (g->ui_mode == UI_SET_DISPLAY || g->ui_mode == UI_SET_CONTROLS ||
            g->ui_mode == UI_SET_HERO || g->ui_mode == UI_CUSTOM_MAPS ||
            g->ui_mode == UI_EMOTE || g->ui_mode == UI_LAN_LOBBY) {
            g->ui_mode = UI_PAUSE;
            g->ui_cursor = 0;
        } else {
            g->ui_mode = UI_NONE;
        }
        return true;
    }

    int count = 6, cols = 1;
    if (g->ui_mode == UI_EMOTE)          { count = SP_EMOTE_COUNT; cols = 4; }
    else if (g->ui_mode == UI_KIOSK)     { count = 9; cols = 3; }
    else if (g->ui_mode == UI_NPC_CHAT)  { count = 6; cols = 2; }
    else if (g->ui_mode == UI_INN_BED)   { count = 3; cols = 1; }
    else if (g->ui_mode == UI_LAN_LOBBY) { count = 5 + (g->ndiscovered < 2 ? g->ndiscovered : 2); cols = 1; }
    else if (g->ui_mode == UI_PAUSE)     { count = 10; cols = 1; }
    else if (g->ui_mode == UI_SET_DISPLAY)  { count = 14; cols = 1; }
    else if (g->ui_mode == UI_SET_CONTROLS) { count = 4 + ACT_COUNT; cols = 1; }
    else if (g->ui_mode == UI_SET_HERO)     { count = 10; cols = 1; }
    else if (g->ui_mode == UI_CUSTOM_MAPS)  { count = 1 + (g->nmap_list < 7 ? g->nmap_list : 7); cols = 1; }
    else if (g->ui_mode == UI_PARTY)        { count = 7; cols = 1; }
    else if (g->ui_mode == UI_FORGE)        { count = 5; cols = 1; }
    else if (g->ui_mode == UI_GOALS)        { count = 9; cols = 1; }
    else if (g->ui_mode == UI_GUILD_DESK)   { count = 6; cols = 1; }

    /* Column-jump navigation for 2-column Display & Audio and Controls pages! */
    if (g->ui_mode == UI_SET_DISPLAY && (newly_pressed & (PAPP_BTN_LEFT | PAPP_BTN_RIGHT))) {
        if (g->ui_cursor < 9) g->ui_cursor = 9 + (g->ui_cursor < 5 ? g->ui_cursor : 4);
        else                  g->ui_cursor = g->ui_cursor - 9;
        return true;
    }
    if (g->ui_mode == UI_SET_CONTROLS && (newly_pressed & (PAPP_BTN_LEFT | PAPP_BTN_RIGHT))) {
        if (g->ui_cursor < 4) {
            g->ui_cursor = (newly_pressed & PAPP_BTN_RIGHT) ? ((g->ui_cursor + 1) % 4) : ((g->ui_cursor + 3) % 4);
        } else {
            int a = g->ui_cursor - 4;
            g->ui_cursor = 4 + ((a < 6) ? (a + 6) : (a - 6));
        }
        return true;
    }

    if (newly_pressed & PAPP_BTN_UP)    g->ui_cursor = (g->ui_cursor - cols + count) % count;
    if (newly_pressed & PAPP_BTN_DOWN)  g->ui_cursor = (g->ui_cursor + cols) % count;
    if (cols > 1) {
        if (newly_pressed & PAPP_BTN_LEFT)  g->ui_cursor = (g->ui_cursor - 1 + count) % count;
        if (newly_pressed & PAPP_BTN_RIGHT) g->ui_cursor = (g->ui_cursor + 1) % count;
    }
    if ((newly_pressed & PAPP_BTN_A) || enter_pressed) {
        exec_modal_choice(g, g->ui_cursor);
    }
    return true;
}
