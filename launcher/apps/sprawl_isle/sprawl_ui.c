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

    /* Real 50%-transparent dark navy rounded-feel balloon! */
    uint16_t fill_c = sp_rgb565(12, 22, 42);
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
        g->ui_mode = (g->kb_target == 4) ? UI_PAUSE : UI_LAN_LOBBY;
    }
}

/* ── HUD Layout Geometry Helpers ────────────────────────────────────────── */
typedef struct { int x, y, w, h; } rect_t;

static bool pt_in(rect_t r, int x, int y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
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
    int bw = (W >= 800) ? 88 : 66;
    int bh = (W >= 800) ? 44 : 34;

    *btn_hit   = (rect_t){ W - bw - 14,       H - bh - 14,      bw, bh };
    *btn_act   = (rect_t){ W - bw * 2 - 24,   H - bh - 14,      bw, bh };
    *btn_emote = (rect_t){ W - bw - 14,       H - bh * 2 - 24,  bw, bh };
    *btn_chat  = (rect_t){ W - bw * 2 - 24,   H - bh * 2 - 24,  bw, bh };
    *btn_map   = (rect_t){ W - 122,           10,               110, 106 };
    *btn_lan   = (rect_t){ W - 122,           124,              110, 32 };
    *btn_caml  = (rect_t){ W - 122,           162,              52,  32 };
    *btn_camr  = (rect_t){ W - 64,            162,              52,  32 };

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
        float sx, sy, depth;
        if (e3d_project_world(g->e3d, n->x, n->y + 2.35f, n->z, &sx, &sy, &depth) && depth > 0.5f && depth < 42.0f) {
            if (n->balloon_timer > 0.0f) {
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
            if (e->is_boss) {
                const char *bn = (e->kind == EN_DREAD_LANCER) ? "DREAD LANCER" :
                                 (e->kind == EN_DK_CAPTAIN)   ? "DREAD CAPTAIN" : "BONE WARDEN";
                sp_ui_draw_text(fb, W, H, bx, by - 11, bn, sp_rgb565(255, 224, 96), 1);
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

    /* ── 6. Compact High-Contrast Top-Left Status Bar (HP, Shared XP, Gold, Coffee) ── */
    draw_panel(fb, W, H, 10, 10, 214, 66, sp_rgb565(16, 24, 38), sp_rgb565(228, 194, 88), true);
    /* HP bar */
    fill_rect(fb, W, H, 20, 17, 194, 13, sp_rgb565(42, 22, 26));
    int hpw = (g->hp * 194) / (g->max_hp > 0 ? g->max_hp : 1);
    fill_rect(fb, W, H, 20, 17, hpw, 13, sp_rgb565(64, 208, 118));
    draw_rect_border(fb, W, H, 20, 17, 194, 13, sp_rgb565(240, 244, 252), 1);
    char buf[64];
    snprintf(buf, sizeof(buf), "HP %d/%d  Lv.%d", g->hp, g->max_hp, g->level > 0 ? g->level : 1);
    sp_ui_draw_text(fb, W, H, 25, 20, buf, sp_rgb565(255, 255, 255), 1);
    /* Shared Party XP Bar */
    int xpn = g->xp_next > 0 ? g->xp_next : 100;
    int xpw = (g->xp * 194) / xpn;
    if (xpw < 0) xpw = 0; else if (xpw > 194) xpw = 194;
    fill_rect(fb, W, H, 20, 34, 194, 11, sp_rgb565(18, 30, 52));
    fill_rect(fb, W, H, 20, 34, xpw, 11, sp_rgb565(74, 188, 255));
    draw_rect_border(fb, W, H, 20, 34, 194, 11, sp_rgb565(190, 224, 255), 1);
    snprintf(buf, sizeof(buf), "XP %d/%d (Shared)", g->xp, xpn);
    sp_ui_draw_text(fb, W, H, 25, 36, buf, sp_rgb565(255, 255, 255), 1);

    snprintf(buf, sizeof(buf), "%s  %dG  COF:%d", class_name_str(g->hero_class), g->gold, g->coffee);
    sp_ui_draw_text(fb, W, H, 20, 52, buf, sp_rgb565(255, 228, 112), 1);

    /* Optional FPS + Live Perf Telemetry readout (toggleable inside MENU [M]!) */
    if (g->show_fps) {
        const e3d_stats *st = g->e3d ? e3d_get_stats(g->e3d) : NULL;
        if (st) {
            snprintf(buf, sizeof(buf), "%.0f FPS %d%% G:%dms R:%dms T:%d",
                     g->fps, g->render_scale, st->t_geom_us / 1000, st->t_raster_us / 1000, st->tris_drawn);
        } else {
            snprintf(buf, sizeof(buf), "%.0f FPS  %d%% %s", g->fps, g->render_scale, g->aa_mode ? "AA" : "");
        }
        fill_rect_50(fb, W, H, 10, 80, 268, 18, sp_rgb565(12, 20, 34));
        sp_ui_draw_text(fb, W, H, 16, 85, buf, sp_rgb565(186, 232, 255), 1);
    }

    /* Unified Party Roster Strip (Shows Remote LAN Teammates + Local AI Followers!) */
    {
        int py = g->show_fps ? 102 : 82;
        static const char *st_tag[3] = { "FLW", "ATK", "HLD" };
        for (int i = 0; i < SP_MAX_PARTY; i++) {
            if (i == g->my_slot || !g->peers[i].active) continue;
            uint16_t bd = g->peers[i].is_bot ? sp_rgb565(112, 238, 160) : sp_rgb565(96, 214, 255);
            draw_panel(fb, W, H, 10, py, 206, 24, sp_rgb565(16, 32, 54), bd, true);
            int mhp = g->peers[i].max_hp > 0 ? g->peers[i].max_hp : 100;
            int fw = ((int)g->peers[i].hp * 198) / mhp;
            if (fw < 0) fw = 0; else if (fw > 198) fw = 198;
            fill_rect(fb, W, H, 14, py + 18, 198, 3, sp_rgb565(42, 22, 26));
            fill_rect(fb, W, H, 14, py + 18, fw, 3, bd);
            char ptag[8];
            if (g->peers[i].is_bot) snprintf(ptag, sizeof(ptag), "[AI]");
            else snprintf(ptag, sizeof(ptag), "[P%d]", i + 1);
            snprintf(buf, sizeof(buf), "%s %s (%s)",
                     ptag, g->peers[i].name, class_name_str((sp_class_t)g->peers[i].hero_class));
            sp_ui_draw_text(fb, W, H, 15, py + 5, buf, sp_rgb565(234, 248, 255), 1);
            py += 27;
        }
        for (int i = 0; i < SP_MAX_FOLLOWERS; i++) {
            sp_follower_t *f = &g->followers[i];
            if (!f->active) continue;
            draw_panel(fb, W, H, 10, py, 206, 24, sp_rgb565(16, 40, 32), sp_rgb565(120, 245, 160), true);
            int mhp = f->max_hp > 0 ? f->max_hp : 100;
            int fw = (f->hp * 198) / mhp;
            if (fw < 0) fw = 0; else if (fw > 198) fw = 198;
            fill_rect(fb, W, H, 14, py + 18, 198, 3, sp_rgb565(42, 22, 26));
            fill_rect(fb, W, H, 14, py + 18, fw, 3, sp_rgb565(96, 236, 152));
            snprintf(buf, sizeof(buf), "[AI] %s %.5s %s", f->name, class_name_str(f->hero_class),
                     st_tag[g->follower_stance < 3 ? g->follower_stance : 0]);
            sp_ui_draw_text(fb, W, H, 15, py + 5, buf, sp_rgb565(228, 255, 236), 1);
            py += 27;
        }
    }

    /* ── 7. Top-Center Location Title (Auto-hides after 30 seconds!) ────── */
    int cx = W / 2;
    if (g->zone_banner_t > 0.0f) {
        draw_panel(fb, W, H, cx - 135, 10, 270, 44, sp_rgb565(16, 24, 38), sp_rgb565(120, 174, 232), true);
        if (g->zone == ZONE_ISLAND) {
            const char *ttl = (g->is_custom_map && g->custom_map_name[0]) ? g->custom_map_name : "SPRAWL ISLE";
            sp_ui_draw_text(fb, W, H, cx - 122, 16, ttl, sp_rgb565(255, 224, 96), 2);
        } else if (g->zone == ZONE_INN) {
            sp_ui_draw_text(fb, W, H, cx - 122, 16, "FOUR BUNKS INN", sp_rgb565(255, 214, 128), 2);
        } else {
            snprintf(buf, sizeof(buf), "%s (%s)", sp_style_name(g->mission_style), sp_diff_name(g->mission_diff));
            sp_ui_draw_text(fb, W, H, cx - 122, 16, buf, sp_rgb565(255, 184, 92), 2);
        }
        int hh = (int)g->time_of_day;
        int mm = (int)((g->time_of_day - (float)hh) * 60.0f);
        snprintf(buf, sizeof(buf), "Day %d  %02d:%02d  %s", g->day_count, hh, mm, sp_weather_name(g->weather));
        sp_ui_draw_text(fb, W, H, cx - 122, 37, buf, sp_rgb565(214, 232, 252), 1);
    }

    /* ── 8. Top-Right Mini-Map (Tap = Pause/Menu) + LAN Party Pill + <CAM/CAM> ─ */
    rect_t b_hit, b_act, b_chat, b_emote, b_lan, b_map, b_caml, b_camr;
    int pad_cx, pad_cy, pad_r;
    get_hud_rects(g, &b_hit, &b_act, &b_chat, &b_emote, &b_lan, &b_map, &b_caml, &b_camr, &pad_cx, &pad_cy, &pad_r);

    draw_panel(fb, W, H, b_map.x, b_map.y, b_map.w, b_map.h, sp_rgb565(12, 22, 38), sp_rgb565(228, 194, 88), false);
    /* Cached Mini-Map Bitmap (rebuilt ONLY on zone/map change -> fast row memcpy instead of 10,800 divides/frame!) */
    int mw = b_map.w - 8, mh = b_map.h - 24;
    if (mw > 160) mw = 160;
    if (mh > 120) mh = 120;
    {
        static uint16_t s_mm_buf[160 * 120];
        static int      s_mm_zone = -1, s_mm_w = 0, s_mm_h = 0, s_mm_mw = 0, s_mm_mh = 0;
        static uint32_t s_mm_seed = 0xFFFFFFFFu;
        static bool     s_mm_cmap = false;
        if (s_mm_zone != (int)g->zone || s_mm_w != g->map_w || s_mm_h != g->map_h ||
            s_mm_mw != mw || s_mm_mh != mh || s_mm_seed != g->mission_seed || s_mm_cmap != g->is_custom_map) {
            s_mm_zone = (int)g->zone; s_mm_w = g->map_w; s_mm_h = g->map_h;
            s_mm_mw = mw; s_mm_mh = mh; s_mm_seed = g->mission_seed; s_mm_cmap = g->is_custom_map;
            for (int py = 0; py < mh; py++) {
                int tz = (py * g->map_h) / mh;
                uint16_t *dst = &s_mm_buf[py * mw];
                const uint8_t *trow = &g->tiles[tz * g->map_w];
                for (int px = 0; px < mw; px++) {
                    int tx = (px * g->map_w) / mw;
                    uint8_t t = trow[tx];
                    uint16_t c;
                    if (t == TILE_OCEAN) c = sp_rgb565(22, 68, 128);
                    else if (t == TILE_SAND) c = sp_rgb565(214, 194, 146);
                    else if (t == TILE_PATH) c = sp_rgb565(198, 184, 152);
                    else if (t == TILE_FARM) c = sp_rgb565(142, 102, 54);
                    else if (t == TILE_WILD_GRASS) c = sp_rgb565(46, 98, 56);
                    else if (t >= TILE_WALL_STONE) c = sp_rgb565(64, 68, 82);
                    else c = sp_rgb565(76, 148, 72);
                    dst[px] = c;
                }
            }
        }
        for (int py = 0; py < mh; py++) {
            int dy = b_map.y + 4 + py;
            if (dy < 0 || dy >= H) continue;
            memcpy(&fb[dy * W + (b_map.x + 4)], &s_mm_buf[py * mw], (size_t)mw * sizeof(uint16_t));
        }
    }
    /* Player dot + Party dots on Mini-Map */
    int ptx = b_map.x + 4 + (int)((g->px / (g->map_w * SP_TILE_SIZE)) * mw);
    int ptz = b_map.y + 4 + (int)((g->pz / (g->map_h * SP_TILE_SIZE)) * mh);
    fill_rect(fb, W, H, ptx - 2, ptz - 2, 5, 5, sp_rgb565(255, 255, 255));
    for (int i = 0; i < SP_MAX_PARTY; i++) {
        if (i == g->my_slot || !g->peers[i].active || g->peers[i].zone != (uint8_t)g->zone) continue;
        int rx = b_map.x + 4 + (int)((g->peers[i].x / (g->map_w * SP_TILE_SIZE)) * mw);
        int rz = b_map.y + 4 + (int)((g->peers[i].z / (g->map_h * SP_TILE_SIZE)) * mh);
        fill_rect(fb, W, H, rx - 2, rz - 2, 4, 4, sp_rgb565(96, 228, 255));
    }
    sp_ui_draw_text(fb, W, H, b_map.x + 28, b_map.y + b_map.h - 15, "MENU [M]", sp_rgb565(255, 224, 96), 1);

    /* LAN Party Button + 360-degree Camera Touch Buttons */
    uint16_t lan_bd = (g->lan_role != LAN_OFF) ? sp_rgb565(96, 236, 152) : sp_rgb565(120, 174, 232);
    draw_panel(fb, W, H, b_lan.x, b_lan.y, b_lan.w, b_lan.h, sp_rgb565(18, 34, 58), lan_bd, true);
    snprintf(buf, sizeof(buf), "LAN %d/%d [L]", sp_net_party_count(g), SP_MAX_PARTY);
    sp_ui_draw_text(fb, W, H, b_lan.x + 12, b_lan.y + 11, buf, sp_rgb565(255, 255, 255), 1);

    draw_panel(fb, W, H, b_caml.x, b_caml.y, b_caml.w, b_caml.h, sp_rgb565(18, 30, 50), sp_rgb565(228, 194, 88), true);
    draw_panel(fb, W, H, b_camr.x, b_camr.y, b_camr.w, b_camr.h, sp_rgb565(18, 30, 50), sp_rgb565(228, 194, 88), true);
    sp_ui_draw_text(fb, W, H, b_caml.x + 8, b_caml.y + 11, "< CAM", sp_rgb565(255, 238, 148), 1);
    sp_ui_draw_text(fb, W, H, b_camr.x + 8, b_camr.y + 11, "CAM >", sp_rgb565(255, 238, 148), 1);

    /* ── 9. Bottom-Left Touch Circle Pad + Bottom-Right Action Buttons ──── */
    /* Circle pad ring (precomputed trig LUT -> zero cosf/sinf per frame!) */
    {
        static bool s_ring_ready = false;
        static float s_rcos[36], s_rsin[36];
        if (!s_ring_ready) {
            for (int a = 0; a < 36; a++) {
                float rad = a * (3.1415926f * 2.0f / 36.0f);
                s_rcos[a] = cosf(rad); s_rsin[a] = sinf(rad);
            }
            s_ring_ready = true;
        }
        for (int a = 0; a < 36; a++) {
            int px = pad_cx + (int)(s_rcos[a] * pad_r);
            int py = pad_cy + (int)(s_rsin[a] * pad_r);
            fill_rect(fb, W, H, px - 1, py - 1, 3, 3, sp_rgb565(228, 206, 118));
        }
    }
    int knob_x = pad_cx + (int)(g->pad_jx * (pad_r - 14));
    int knob_y = pad_cy + (int)(g->pad_jy * (pad_r - 14));
    fill_rect_50(fb, W, H, knob_x - 14, knob_y - 14, 28, 28, sp_rgb565(64, 134, 212));
    draw_rect_border(fb, W, H, knob_x - 14, knob_y - 14, 28, 28, sp_rgb565(255, 255, 255), 2);

    /* Action Buttons: CHAT, EMOTE, Dynamic Context ACT, HIT */
    const char *act_lbl = "ACT [A]";
    bool act_hi = false;
    if (sp_npcs_find_nearest(g, 4.4f) >= 0) {
        act_lbl = "TALK [A]"; act_hi = true;
    } else if (g->zone == ZONE_INN) {
        if (g->pz > (SP_INN_H - 3) * SP_TILE_SIZE) { act_lbl = "EXIT [A]"; act_hi = true; }
        else { act_lbl = "REST [A]"; act_hi = true; }
    } else {
        for (int i = 0; i < g->nprops; i++) {
            sp_prop_t *pr = &g->props[i];
            float dx = g->px - pr->x, dz = g->pz - pr->z;
            float d2 = dx * dx + dz * dz;
            if (pr->kind == PROP_BUSH && pr->variant == 1 && d2 < 3.4f * 3.4f) { act_lbl = "PICK [A]"; act_hi = true; break; }
            if (pr->kind == PROP_PLAQUE && d2 < 3.4f * 3.4f) { act_lbl = "READ [A]"; act_hi = true; break; }
            if (pr->kind == PROP_MSG_POST && d2 < 3.8f * 3.8f) { act_lbl = "READ [A]"; act_hi = true; break; }
            if (pr->kind == PROP_CAMPFIRE && d2 < 3.8f * 3.8f) { act_lbl = "WARM [A]"; act_hi = true; break; }
            if (pr->kind == PROP_PORTAL && d2 < 3.8f * 3.8f) { act_lbl = "WARP [A]"; act_hi = true; break; }
            if (pr->kind >= PROP_ITEM_COFFEE && pr->kind <= PROP_ITEM_CHEST && d2 < 3.5f * 3.5f) { act_lbl = "GET [A]"; act_hi = true; break; }
            if (pr->kind == PROP_KIOSK && d2 < 6.5f * 6.5f) { act_lbl = "QUEST[A]"; act_hi = true; break; }
            if (pr->kind == PROP_GEN_SHOP && d2 < 6.5f * 6.5f) { act_lbl = "SHOP [A]"; act_hi = true; break; }
            if (pr->kind == PROP_INN_EXT && d2 < 7.0f * 7.0f) { act_lbl = "INN [A]"; act_hi = true; break; }
        }
    }
    draw_panel(fb, W, H, b_chat.x,  b_chat.y,  b_chat.w,  b_chat.h,  sp_rgb565(24, 52, 92),  sp_rgb565(120, 214, 255), true);
    draw_panel(fb, W, H, b_emote.x, b_emote.y, b_emote.w, b_emote.h, sp_rgb565(64, 42, 96),  sp_rgb565(232, 168, 255), true);
    draw_panel(fb, W, H, b_act.x,   b_act.y,   b_act.w,   b_act.h,
               act_hi ? sp_rgb565(34, 114, 72) : sp_rgb565(26, 78, 56),
               act_hi ? sp_rgb565(255, 232, 96) : sp_rgb565(120, 245, 160), true);
    draw_panel(fb, W, H, b_hit.x,   b_hit.y,   b_hit.w,   b_hit.h,   sp_rgb565(108, 36, 36), sp_rgb565(255, 168, 96),  true);

    sp_ui_draw_text(fb, W, H, b_chat.x + 12,  b_chat.y + 15,  "CHAT [T]", sp_rgb565(255, 255, 255), 1);
    sp_ui_draw_text(fb, W, H, b_emote.x + 8,  b_emote.y + 15, "EMOTE [E]", sp_rgb565(255, 255, 255), 1);
    sp_ui_draw_text(fb, W, H, b_act.x + 10,   b_act.y + 15,   act_lbl,    act_hi ? sp_rgb565(255, 242, 132) : sp_rgb565(255, 255, 255), 1);
    sp_ui_draw_text(fb, W, H, b_hit.x + 14,   b_hit.y + 15,   "HIT [X]",  sp_rgb565(255, 255, 255), 1);

    /* Toast Banner */
    if (g->toast_t > 0.0f) {
        int tw = (int)strlen(g->toast) * 12 + 28;
        if (tw > W - 40) tw = W - 40;
        draw_panel(fb, W, H, cx - tw / 2, 62, tw, 30, sp_rgb565(16, 28, 48), sp_rgb565(255, 224, 96), true);
        sp_ui_draw_text(fb, W, H, cx - tw / 2 + 12, 70, g->toast, sp_rgb565(255, 255, 255), 2);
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
        /* Bram's General Shop: Sell All Loot + Buy Coffee / Potions / Upgrades */
        int pw = 620, ph = 370;
        if (pw > W - 20) pw = W - 20;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(18, 26, 42), sp_rgb565(120, 214, 255), false);

        char hdr[64];
        snprintf(hdr, sizeof(hdr), "BRAM'S ISLAND SHOP   [GOLD: %dG]", g->gold);
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, hdr, sp_rgb565(255, 224, 96), 2);

        int loot_val = 0, loot_cnt = 0;
        for (int i = 0; i < LOOT_COUNT; i++) { loot_cnt += g->loot[i]; loot_val += g->loot[i] * g_loot_defs[i].sell_price; }

        char items[5][64];
        snprintf(items[0], 64, "SELL ALL LOOT (%d items -> +%dG)", loot_cnt, loot_val);
        snprintf(items[1], 64, "Buy Hot Coffee (15G)  [Have: %d] - Offer to NPCs!", g->coffee);
        snprintf(items[2], 64, "Buy Health Potion (25G) [Have: %d] - Restores HP", g->potions);
        snprintf(items[3], 64, g->weapon_tier < 3 ? "Upgrade Weapon (%dG) [Tier %d -> %d]" : "Weapon MAXED (Tier 3 Lancer Pike!)",
                 (g->weapon_tier + 1) * 120, g->weapon_tier, g->weapon_tier + 1);
        snprintf(items[4], 64, g->armor_tier < 3 ? "Upgrade Armor (%dG)  [Tier %d -> %d]" : "Armor MAXED (Tier 3 Sunplate!)",
                 (g->armor_tier + 1) * 110, g->armor_tier, g->armor_tier + 1);

        for (int i = 0; i < 5; i++) {
            int by = py + 52 + i * 44;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, 38,
                       sel ? sp_rgb565(46, 102, 174) : sp_rgb565(28, 38, 58),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(104, 134, 176), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + 12, items[i], sp_rgb565(255, 255, 255), 1);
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
        draw_wrapped_text(fb, W, H, px + 18, py + 282, 74, bag, sp_rgb565(198, 224, 248), 1);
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
        sp_ui_draw_text(fb, W, H, px + 18, py + 14, "FOUR BUNKS INN - REST & SAVE", sp_rgb565(255, 224, 96), 2);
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
        int pw = 560, ph = 568;
        if (ph > H - 12) ph = H - 12;
        int px = cx - pw / 2, py = cy - ph / 2;
        draw_panel(fb, W, H, px, py, pw, ph, sp_rgb565(16, 24, 40), sp_rgb565(255, 214, 92), false);
        int hh = (int)g->time_of_day, mm = (int)((g->time_of_day - (float)hh) * 60.0f);
        char mhdr[72];
        snprintf(mhdr, sizeof(mhdr), "SPRAWL SETTINGS  (Day %d %02d:%02d %s)", g->day_count, hh, mm, sp_weather_name(g->weather));
        sp_ui_draw_text(fb, W, H, px + 18, py + 8, mhdr, sp_rgb565(255, 224, 96), 1);
        static const char *dd_names[3] = { "Near (Max FPS)", "Mid (Balanced)", "Full (Far)" };
        static const char *fg_names[4] = { "OFF (No Fog)", "Near Mist", "Mid Haze", "Full Far" };
        static const int   br_pct[5]   = { 60, 80, 100, 120, 145 };
        static const char *am_names[4] = { "BGM + SFX", "SFX Only", "Music Only", "Muted" };
        char nam_lbl[64], cls_lbl[64], thm_lbl[64], br_lbl[64], vol_lbl[64], aud_lbl[64], scl_lbl[68], dd_lbl[64], fg_lbl[68], aa_lbl[68], pot_lbl[64], ber_lbl[64], lan_lbl[64];
        snprintf(nam_lbl, sizeof(nam_lbl), "Player Name: %s  (Auto-Saved for AI!)", g->player_name);
        snprintf(cls_lbl, sizeof(cls_lbl), "Hero Class: %s", class_name_str(g->hero_class));
        snprintf(thm_lbl, sizeof(thm_lbl), "Area Skin: %s", sp_theme_name(g->map_theme));
        snprintf(br_lbl,  sizeof(br_lbl),  "Brightness: %d%%  (60/80/100/120/145%%)", br_pct[g->brightness_lvl < 5 ? g->brightness_lvl : 2]);
        snprintf(vol_lbl, sizeof(vol_lbl), "Audio Volume: %d%%  (Tap: Cycle 0-100%%)", g->audio_vol);
        snprintf(aud_lbl, sizeof(aud_lbl), "Sound Mode: %s  (BGM+SFX / SFX / Music / Mute)", am_names[g->audio_mode < 4 ? g->audio_mode : 0]);
        snprintf(scl_lbl, sizeof(scl_lbl), "Render Scale: %d%%  (40/50/67/78/88/100%%)", g->render_scale);
        snprintf(dd_lbl,  sizeof(dd_lbl),  "Draw Distance: %s", dd_names[g->draw_dist < 3 ? g->draw_dist : 1]);
        snprintf(fg_lbl,  sizeof(fg_lbl),  "Far Fog: %s  |  Far-LOD Bleed: %s", fg_names[g->fog_mode < 4 ? g->fog_mode : 2], g->far_lod ? "ON" : "OFF");
        snprintf(aa_lbl,  sizeof(aa_lbl),  "Edge AA: %s  |  Show FPS: %s", g->aa_mode ? "ON" : "OFF", g->show_fps ? "ON" : "OFF");
        snprintf(pot_lbl, sizeof(pot_lbl), "Drink Health Potion [Have: %d -> Full HP]", g->potions);
        snprintf(ber_lbl, sizeof(ber_lbl), "Eat Wild Berry [Have: %d -> +25 HP | Sell 8G]", g->loot[LOOT_WILD_BERRIES]);
        snprintf(lan_lbl, sizeof(lan_lbl), "LAN Cross-Play & AI Followers (%d/%d)", sp_net_party_count(g), SP_MAX_PARTY);
        const char *opts[17] = {
            "Resume Game",
            nam_lbl,
            cls_lbl,
            thm_lbl,
            br_lbl,
            vol_lbl,
            aud_lbl,
            scl_lbl,
            dd_lbl,
            fg_lbl,
            aa_lbl,
            "Custom Maps (/sd/maps/*.spmap)",
            pot_lbl,
            ber_lbl,
            lan_lbl,
            "Save & Return to Village Square",
            "Save & Exit App",
        };
        int rh = (ph - 36) / 17;
        for (int i = 0; i < 17; i++) {
            int by = py + 28 + i * rh;
            bool sel = (g->ui_cursor == i);
            draw_panel(fb, W, H, px + 18, by, pw - 36, rh - 2,
                       sel ? sp_rgb565(52, 108, 178) : sp_rgb565(28, 38, 60),
                       sel ? sp_rgb565(255, 232, 96) : sp_rgb565(112, 142, 184), false);
            sp_ui_draw_text(fb, W, H, px + 28, by + (rh - 10) / 2, opts[i], sp_rgb565(255, 255, 255), 1);
        }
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
        } else if (idx == 3 && g->weapon_tier < 3) {
            int cost = (g->weapon_tier + 1) * 120;
            if (g->gold >= cost) { g->gold -= cost; g->weapon_tier++; sp_world_toast(g, "Weapon Upgraded! Attacks deal more damage!"); }
            else sp_world_toast(g, "Not enough gold for Weapon Upgrade!");
        } else if (idx == 4 && g->armor_tier < 3) {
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
            else if (act == 4) { g->hp = g->max_hp; sp_world_toast(g, "Healed to Full HP!"); }
            else if (act == 5) { g->ui_mode = UI_INN_BED; g->ui_cursor = 0; return; }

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
        else if (idx == 1) {
            sp_ui_open_kb(g, 4, g->player_name);
        } else if (idx == 2) {
            g->hero_class = (sp_class_t)((g->hero_class + 1) % CLASS_COUNT);
            char msg[64];
            snprintf(msg, sizeof(msg), "Switched Hero Class to %s!", class_name_str(g->hero_class));
            sp_world_toast(g, msg);
        } else if (idx == 3) {
            g->map_theme = (uint8_t)((g->map_theme + 1) % 6);
            sp_meshes_apply_theme(g->e3d, g->map_theme);
            sp_world_recolor_lod(g); /* Zero-allocation in-place Far-LOD recolor (no SRAM leak!) */
            sp_net_sync_world(g);
            char msg[72];
            snprintf(msg, sizeof(msg), "Building Theme: %s!", sp_theme_name(g->map_theme));
            sp_world_toast(g, msg);
        } else if (idx == 4) {
            g->brightness_lvl = (uint8_t)((g->brightness_lvl + 1) % 5);
        } else if (idx == 5) {
            static const int vols[5] = { 0, 25, 50, 75, 100 };
            int cur = 3;
            for (int k = 0; k < 5; k++) if (g->audio_vol == vols[k]) { cur = k; break; }
            g->audio_vol = vols[(cur + 1) % 5];
            sp_audio_apply_settings(g);
            if (g->audio_vol > 0) sp_audio_play_sfx(g, SP_SFX_PICK);
        } else if (idx == 6) {
            g->audio_mode = (uint8_t)((g->audio_mode + 1) % 4);
            sp_audio_apply_settings(g);
            if (g->audio_mode == 0 || g->audio_mode == 1) sp_audio_play_sfx(g, SP_SFX_EMOTE);
        } else if (idx == 7) {
            static const int scales[6] = { 40, 50, 67, 78, 88, 100 };
            int cur = 2;
            for (int k = 0; k < 6; k++) if (g->render_scale == scales[k]) { cur = k; break; }
            g->render_scale = scales[(cur + 1) % 6];
            e3d_set_render_scale(g->e3d, g->render_scale);
        } else if (idx == 8) {
            g->draw_dist = (uint8_t)((g->draw_dist + 1) % 3);
        } else if (idx == 9) {
            /* Cycles Fog OFF/Near/Mid/Full; holding Far-LOD ON (toggles Far-LOD on wrap) */
            if (g->fog_mode < 3) g->fog_mode++;
            else { g->fog_mode = 0; g->far_lod = !g->far_lod; }
        } else if (idx == 10) {
            /* Cycles 4 combinations of AA + FPS counter cleanly */
            int st = (g->aa_mode ? 1 : 0) | (g->show_fps ? 2 : 0);
            st = (st + 1) & 3;
            g->aa_mode = (st & 1) ? 1 : 0;
            g->show_fps = (st & 2) != 0;
            e3d_set_aa(g->e3d, g->aa_mode);
        } else if (idx == 11) {
            sp_cmap_scan_dir(g);
            g->ui_mode = UI_CUSTOM_MAPS; g->ui_cursor = 0;
        } else if (idx == 12) {
            if (g->potions > 0) { g->potions--; g->hp = g->max_hp; sp_audio_play_sfx(g, SP_SFX_HEAL); sp_world_toast(g, "Drank Health Potion! Full HP."); }
            else sp_world_toast(g, "No potions left! Visit Bram's Shop.");
            g->ui_mode = UI_NONE;
        } else if (idx == 13) {
            if (g->loot[LOOT_WILD_BERRIES] > 0) {
                g->loot[LOOT_WILD_BERRIES]--;
                g->hp += 25;
                if (g->hp > g->max_hp) g->hp = g->max_hp;
                sp_audio_play_sfx(g, SP_SFX_HEAL);
                sp_world_toast(g, "Ate Wild Berries! +25 HP.");
            } else {
                sp_world_toast(g, "No Wild Berries! Press ACT [A] near a Berry Bush to pick some.");
            }
            g->ui_mode = UI_NONE;
        } else if (idx == 14) {
            g->ui_mode = UI_LAN_LOBBY; g->ui_cursor = 0; sp_net_scan_lan(g);
        } else if (idx == 15) {
            sp_npcs_init(g);
            sp_world_load_island(g, 130.0f, 60.0f);
            sp_world_save_game(g);
            g->ui_mode = UI_NONE;
        } else if (idx == 16) {
            sp_world_save_game(g);
            g->quit_requested = true;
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
            int pw = W - 20 < 620 ? W - 20 : 620, ph = 370;
            int px = cx - pw / 2, py = cy - ph / 2;
            for (int i = 0; i < 5; i++) {
                rect_t r = { px + 18, py + 52 + i * 44, pw - 36, 38 };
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
            int pw = 560, ph = (H - 12 < 568) ? H - 12 : 568;
            int px = cx - pw / 2, py = cy - ph / 2;
            int rh = (ph - 36) / 17;
            for (int i = 0; i < 17; i++) {
                rect_t r = { px + 18, py + 28 + i * rh, pw - 36, rh - 2 };
                if (pt_in(r, tx, ty)) { exec_modal_choice(g, i); return true; }
            }
            if (!pt_in((rect_t){ px, py, pw, ph }, tx, ty)) g->ui_mode = UI_NONE;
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
            /* Drag anywhere on the open 3D screen to smoothly look around 360 degrees! */
            g->cam_dragging = true;
            g->cam_last_x = tx;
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
        g->cam_last_x = tx;
        g->cam_yaw += (float)mdx * 0.45f;
        while (g->cam_yaw < 0.0f) g->cam_yaw += 360.0f;
        while (g->cam_yaw >= 360.0f) g->cam_yaw -= 360.0f;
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

    if (newly_pressed & (PAPP_BTN_B | PAPP_BTN_START)) {
        g->ui_mode = UI_NONE;
        return true;
    }

    int count = 5, cols = 1;
    if (g->ui_mode == UI_EMOTE)     { count = SP_EMOTE_COUNT; cols = 4; }
    else if (g->ui_mode == UI_KIOSK){ count = 9; cols = 3; }
    else if (g->ui_mode == UI_NPC_CHAT) { count = 6; cols = 2; }
    else if (g->ui_mode == UI_INN_BED)  { count = 3; cols = 1; }
    else if (g->ui_mode == UI_LAN_LOBBY){ count = 5 + (g->ndiscovered < 2 ? g->ndiscovered : 2); cols = 1; }
    else if (g->ui_mode == UI_PAUSE)    { count = 17; cols = 1; }
    else if (g->ui_mode == UI_CUSTOM_MAPS) { count = 1 + (g->nmap_list < 7 ? g->nmap_list : 7); cols = 1; }
    else if (g->ui_mode == UI_PARTY)    { count = 7; cols = 1; }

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
