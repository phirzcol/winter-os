/*
 * VNC Viewer — Dynamic-Resolution VNC + Audio PAPP2 Client for Winter & Tessa.
 *
 * Designed for Pi3B-Brain (TigerVNC + PulseAudio TCP) and any RFB 3.8 server:
 *   - Auto-discovers Pi3B-Brain / Desktop-PC live IP via PAPP2 CLST service
 *   - Negotiates SetDesktopSize (RFB -308 / msg 251) so the server renders at
 *     each board's exact screen size (800x480 Tessa, 1024x600 Winter-7,
 *     1280x720 Winter-5) or Half-Res for maximum FPS over 2.4 GHz Wi-Fi
 *   - Native RGB565 ZRLE + Tight (+JPEG via TJpgDec) + CopyRect + Raw
 *   - Optional 16 kHz stereo PCM audio stream from port 4712 (PulseAudio TCP)
 *   - Full Touch, USB Mouse (L/M/R + wheel), USB Keyboard, Gamepad & OSK
 */
#include "vnc_rfb.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "papp/papp.h"
#include "papp/img.h"
#include "lvgl.h"

PAPP_MANIFEST(.id = "tool.vnc", .name = "VNC Viewer", .version = PAPP_APP_VERSION,
              .main_stack = 32768);

#define VNC_CFG_PATH "/sd/config/vnc.cfg"

/* Display & LVGL state */
static papp_surface_t *s_surface;
static lv_display_t   *s_display;
static lv_indev_t     *s_touch_indev;
static lv_indev_t     *s_mouse_indev;
static lv_indev_t     *s_keypad_indev;
static lv_obj_t       *s_mouse_cursor;
static int             s_width = 800;
static int             s_height = 480;
static int             s_stride;
static bool            s_quit;

/* Pointer & input state */
static int             s_mouse_x = 400;
static int             s_mouse_y = 240;
static bool            s_mouse_left_down;
static bool            s_mouse_click_pending;
static uint8_t         s_mouse_buttons_cur;
static uint32_t        s_prev_pad_btns;
static uint32_t        s_pad_tick;
static int32_t         s_pad_rem_x, s_pad_rem_y;
static uint32_t        s_keys[24];
static int             s_key_cnt;
static uint32_t        s_last_key;
static bool            s_key_down;

/* Saved / active VNC settings */
static char            s_host[64] = "pi3b-brain.local";
static char            s_port_str[8] = "5900";
static char            s_pass[64] = "";
static char            s_aud_port_str[8] = "4712";
static int             s_enc_pref = 0;   /* 0=ZRLE, 1=Tight, 2=Raw */
static int             s_res_mode = 0;   /* 0=Match Screen, 1=Half-Res, 2=Server Native */
static bool            s_audio_en = true;

/* Hub UI */
static lv_obj_t       *s_hub_scr;
static lv_group_t     *s_hub_group;
static lv_obj_t       *s_host_ta;
static lv_obj_t       *s_port_ta;
static lv_obj_t       *s_pass_ta;
static lv_obj_t       *s_active_ta;
static lv_obj_t       *s_hub_kbd;
static lv_obj_t       *s_hub_status;
static lv_obj_t       *s_enc_btn_lbl;
static lv_obj_t       *s_res_btn_lbl;
static lv_obj_t       *s_aud_btn_lbl;
static lv_obj_t       *s_peer_btn[3];
static lv_obj_t       *s_peer_lbl[3];
static char            s_peer_ip[3][32];
static char            s_peer_name[3][28];
static int             s_peer_cnt;
static bool            s_auto_filled_pi;
static uint32_t        s_peer_poll_at;

/* Viewer UI & Zero-Copy Single-Buffer Direct Surface (0ms sync, zero rewind frames, 100% LVGL sync!) */
static bool            s_in_viewer;
static lv_obj_t       *s_view_scr;
static uint16_t       *s_fb[2];
static bool            s_double_buf;
static int             s_cur_idx;
static size_t          s_fb_alloc_bytes;   /* Includes lx_comp's 16 hidden JPEG rows */
static papp_mutex_t   *s_fb_mu;
static volatile bool   s_fb_dirty;
static bool            s_dirty_valid;
static int32_t         s_dirty_x0;
static int32_t         s_dirty_y0;
static int32_t         s_dirty_x1;
static int32_t         s_dirty_y1;
static bool            s_prev_dirty_valid;
static int32_t         s_prev_x0, s_prev_y0, s_prev_x1, s_prev_y1;
static bool            s_cur_is_full;
static bool            s_synced_prev;
static uint16_t        s_remote_w = 800;
static uint16_t        s_remote_h = 480;

/* Live microsecond profiler (logged every 2s over DevLink) */
static uint64_t        s_prof_t0;
static uint32_t        s_prof_frames;
static uint64_t        s_prof_rx_bytes0;
static uint64_t        s_prof_rx_wait0;
static uint64_t        s_prof_jpg_us;
static uint64_t        s_prof_sync_us;
static uint64_t        s_prof_pres_us;
static uint32_t        s_prof_dir_cnt;
static uint32_t        s_prof_tile_cnt;
static uint32_t        s_prof_sw_cnt;
static uint16_t        s_roi_x;
static uint16_t        s_roi_y;
static uint16_t        s_roi_w = 800;
static uint16_t        s_roi_h = 480;
static int             s_mon_mode = 0;   /* 0=All, 1=Mon1 (Left), 2=Mon2 (Right) */
static bool            s_pan_mode = false;
static uint16_t        s_pan_x;
static uint16_t        s_pan_y;
static uint16_t        s_fit_w = 800;
static uint16_t        s_fit_h = 480;
static uint16_t        s_fit_ox;
static uint16_t        s_fit_oy;

static lv_obj_t       *s_bar;
static lv_obj_t       *s_bar_tab;
static lv_obj_t       *s_bar_stats;
static lv_obj_t       *s_bar_aud_lbl;
static lv_obj_t       *s_bar_res_lbl;
static lv_obj_t       *s_bar_mon_lbl;
static lv_obj_t       *s_bar_pan_lbl;
static lv_obj_t       *s_view_osk;
static bool            s_bar_visible = true;
static bool            s_osk_visible = false;
static uint32_t        s_bar_hide_at;
static uint32_t        s_fps_last_ms;
static uint32_t        s_fps_last_frames;
static uint32_t        s_cur_fps;

/* Status cross-thread handoff */
static papp_mutex_t   *s_st_mu;
static bool            s_st_dirty;
static char            s_st_buf[128];

/* Remote pointer dedup */
static int16_t         s_sent_rx = -1;
static int16_t         s_sent_ry = -1;
static uint8_t         s_sent_btn;

/* Audio streaming worker (PulseAudio simple-protocol-tcp 16 kHz S16LE stereo) */
static papp_thread_t  *s_aud_thread;
static volatile bool   s_aud_stop;
static volatile bool   s_aud_running;

static const papp_if_fs_t   *s_fs;
static const papp_if_clst_t *s_clst;

static uint32_t tick_ms(void) { return (uint32_t)(papp_time_us() / 1000u); }

static void post_status_msg(const char *msg)
{
    if (!s_st_mu || !msg) return;
    papp_mutex_lock(s_st_mu);
    snprintf(s_st_buf, sizeof(s_st_buf), "%s", msg);
    s_st_dirty = true;
    papp_mutex_unlock(s_st_mu);
}

/* ── Persistent Config (/sd/config/vnc.cfg) ─────────────────────────────── */

static void save_cfg(void)
{
    if (!s_fs || !s_fs->open || !s_fs->write || !s_fs->close) return;
    if (s_fs->mkdir) (void)s_fs->mkdir("/sd/config");
    papp_file_t *f = s_fs->open(VNC_CFG_PATH, "wb");
    if (!f) return;
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "host=%s\nport=%s\npass=%s\naud_port=%s\nenc=%d\nres=%d\naud=%d\n",
                     s_host, s_port_str, s_pass, s_aud_port_str,
                     s_enc_pref, s_res_mode, s_audio_en ? 1 : 0);
    if (n > 0) (void)s_fs->write(f, buf, (size_t)n);
    (void)s_fs->close(f);
}

static void load_cfg(void)
{
    if (!s_fs || !s_fs->open || !s_fs->read || !s_fs->close) return;
    papp_file_t *f = s_fs->open(VNC_CFG_PATH, "rb");
    if (!f) return;
    char buf[384];
    size_t n = s_fs->read(f, buf, sizeof(buf) - 1);
    (void)s_fs->close(f);
    buf[n] = '\0';
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(p);
        while (l > 0 && (p[l - 1] == '\r' || p[l - 1] == '\n')) p[--l] = '\0';
        int v = 0;
        if (strncmp(p, "host=", 5) == 0 && p[5]) snprintf(s_host, sizeof(s_host), "%s", p + 5);
        else if (strncmp(p, "port=", 5) == 0 && p[5]) snprintf(s_port_str, sizeof(s_port_str), "%s", p + 5);
        else if (strncmp(p, "pass=", 5) == 0) snprintf(s_pass, sizeof(s_pass), "%s", p + 5);
        else if (strncmp(p, "aud_port=", 9) == 0 && p[9]) snprintf(s_aud_port_str, sizeof(s_aud_port_str), "%s", p + 9);
        else if (sscanf(p, "enc=%d", &v) == 1) s_enc_pref = (v >= 0 && v <= 2) ? v : 0;
        else if (sscanf(p, "res=%d", &v) == 1) s_res_mode = (v >= 0 && v <= 2) ? v : 0;
        else if (sscanf(p, "aud=%d", &v) == 1) s_audio_en = (v != 0);
        if (!nl) break;
        p = nl + 1;
    }
}

/* ── Geometry & Blitting (1:1 Direct Fast-Path + Aspect-Fit Fallback) ───── */

static void compute_target_size(uint16_t *w_out, uint16_t *h_out)
{
    if (s_res_mode == 0) {
        *w_out = (uint16_t)s_width;
        *h_out = (uint16_t)s_height;
    } else if (s_res_mode == 1) {
        /* Half-Res aligned to 8 px: ~4x fewer pixels over 2.4 GHz Wi-Fi */
        uint16_t hw = (uint16_t)((s_width / 2) & ~7);
        uint16_t hh = (uint16_t)((s_height / 2) & ~7);
        if (hw < 320) hw = 320;
        if (hh < 240) hh = 240;
        *w_out = hw;
        *h_out = hh;
    } else {
        *w_out = 0;
        *h_out = 0;
    }
}

static void update_fit_layout(void)
{
    uint32_t rw = s_remote_w ? s_remote_w : (uint32_t)s_width;
    uint32_t rh = s_remote_h ? s_remote_h : (uint32_t)s_height;

    /* Single-monitor crop: isolate Left (Mon1) or Right (Mon2) monitor on dual-monitor desktops */
    uint32_t mx = 0, my = 0, mw = rw, mh = rh;
    if (s_mon_mode == 1) {
        mw = rw / 2u; if (!mw) mw = rw;
        mx = 0;
    } else if (s_mon_mode == 2) {
        mw = rw - (rw / 2u); if (!mw) mw = rw;
        mx = rw / 2u;
    }

    if (s_pan_mode) {
        /* 1:1 native pixel window inside the selected monitor (zero scaling blur!) */
        uint32_t vw = mw < (uint32_t)s_width ? mw : (uint32_t)s_width;
        uint32_t vh = mh < (uint32_t)s_height ? mh : (uint32_t)s_height;
        uint32_t max_px = mw > vw ? (mw - vw) : 0;
        uint32_t max_py = mh > vh ? (mh - vh) : 0;
        if (s_pan_x > max_px) s_pan_x = (uint16_t)max_px;
        if (s_pan_y > max_py) s_pan_y = (uint16_t)max_py;
        s_roi_x = (uint16_t)(mx + s_pan_x);
        s_roi_y = (uint16_t)(my + s_pan_y);
        s_roi_w = (uint16_t)vw;
        s_roi_h = (uint16_t)vh;
        s_fit_w = (uint16_t)vw;
        s_fit_h = (uint16_t)vh;
        s_fit_ox = (uint16_t)(((uint32_t)s_width - vw) / 2u);
        s_fit_oy = (uint16_t)(((uint32_t)s_height - vh) / 2u);
    } else {
        s_roi_x = (uint16_t)mx;
        s_roi_y = (uint16_t)my;
        s_roi_w = (uint16_t)mw;
        s_roi_h = (uint16_t)mh;
        uint32_t fw = (uint32_t)s_width;
        uint32_t fh = (mh * fw) / (mw ? mw : 1u);
        if (fh > (uint32_t)s_height) {
            fh = (uint32_t)s_height;
            fw = (mw * fh) / (mh ? mh : 1u);
        }
        if (!fw) fw = 1;
        if (!fh) fh = 1;
        s_fit_w = (uint16_t)fw;
        s_fit_h = (uint16_t)fh;
        s_fit_ox = (uint16_t)(((uint32_t)s_width - fw) / 2u);
        s_fit_oy = (uint16_t)(((uint32_t)s_height - fh) / 2u);
    }
}

static void mark_dirty_locked(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s_width) x1 = s_width;
    if (y1 > s_height) y1 = s_height;
    if (x1 <= x0 || y1 <= y0) return;
    if (!s_dirty_valid) {
        s_dirty_x0 = x0; s_dirty_y0 = y0;
        s_dirty_x1 = x1; s_dirty_y1 = y1;
        s_dirty_valid = true;
    } else {
        if (x0 < s_dirty_x0) s_dirty_x0 = x0;
        if (y0 < s_dirty_y0) s_dirty_y0 = y0;
        if (x1 > s_dirty_x1) s_dirty_x1 = x1;
        if (y1 > s_dirty_y1) s_dirty_y1 = y1;
    }
}

static void clear_both_fbs_locked(void)
{
    size_t sz = (size_t)s_width * (size_t)s_height * 2u;
    if (s_fb[0]) memset(s_fb[0], 0, sz);
    if (s_double_buf && s_fb[1]) memset(s_fb[1], 0, sz);
    s_dirty_valid = false;
    s_prev_dirty_valid = false;
    s_cur_is_full = false;
    s_synced_prev = true;
}

static void ensure_prev_synced_locked(void)
{
    /* Single-buffer mode: s_fb[0] always holds the complete live desktop -> 0.0ms sync, zero rewind frames! */
    s_synced_prev = true;
}

/* Crisp 88x26 opaque top-center MENU pill drawn straight to RGB565 back buffer (<40 us, zero LVGL!) */
static void draw_menu_pill_rgb565(uint16_t *fb)
{
    if (!fb) return;
    const int pw = 88, ph = 26;
    const int px = (s_width - pw) / 2;
    const int py = 2;
    const uint16_t bg  = 0x1189u; /* #12324E dark navy */
    const uint16_t bdr = 0x4E3Eu; /* #4FC3F7 bright cyan */
    const uint16_t fg  = 0xFFFFu; /* white */

    for (int y = 0; y < ph; y++) {
        uint16_t *row = fb + (size_t)(py + y) * (size_t)s_width + px;
        bool edge_y = (y < 2 || y >= ph - 2);
        for (int x = 0; x < pw; x++) {
            bool edge_x = (x < 2 || x >= pw - 2);
            row[x] = (edge_y || edge_x) ? bdr : bg;
        }
    }
    /* Minimal 5x7 glyphs for "MENU" (2x scaled = 10x14 each, centered!) */
    static const uint8_t glyphs[4][7] = {
        { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* M */
        { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* E */
        { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* N */
        { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* U */
    };
    int gx0 = px + (pw - (4 * 12 - 2)) / 2;
    int gy0 = py + (ph - 14) / 2;
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 7; r++) {
            uint8_t bits = glyphs[c][r];
            for (int col = 0; col < 5; col++) {
                if (bits & (1u << (4 - col))) {
                    int dx = gx0 + c * 12 + col * 2;
                    int dy = gy0 + r * 2;
                    uint16_t *r0 = fb + (size_t)dy * (size_t)s_width + dx;
                    uint16_t *r1 = r0 + s_width;
                    r0[0] = fg; r0[1] = fg;
                    r1[0] = fg; r1[1] = fg;
                }
            }
        }
    }
    mark_dirty_locked(px, py, px + pw, py + ph);
}

static void sync_lvgl_buf_locked(void)
{
    if (!s_double_buf || !s_display) return;
    lv_draw_buf_t *act = lv_display_get_buf_active(s_display);
    if (act && act->data != (uint8_t *)s_fb[s_cur_idx]) {
        papp_disp_present(s_surface);
        s_cur_idx ^= 1;
    }
    memcpy(s_fb[s_cur_idx], s_fb[s_cur_idx ^ 1], (size_t)s_width * (size_t)s_height * 2u);
    s_prev_dirty_valid = false;
    s_synced_prev = true;
}

static void apply_view_roi(void)
{
    papp_mutex_lock(s_fb_mu);
    update_fit_layout();
    clear_both_fbs_locked();
    mark_dirty_locked(0, 0, s_width, s_height);
    s_fb_dirty = true;
    uint16_t rx = s_roi_x, ry = s_roi_y, rw = s_roi_w, rh = s_roi_h;
    papp_mutex_unlock(s_fb_mu);
    if (s_mon_mode == 0 && !s_pan_mode) vnc_set_roi(0, 0, 0, 0);
    else vnc_set_roi(rx, ry, rw, rh);
}

static void map_local_to_remote(int lx, int ly, uint16_t *rx, uint16_t *ry)
{
    int relx = lx - (int)s_fit_ox;
    int rely = ly - (int)s_fit_oy;
    if (relx < 0) relx = 0;
    if (rely < 0) rely = 0;
    if (relx >= (int)s_fit_w) relx = (int)s_fit_w - 1;
    if (rely >= (int)s_fit_h) rely = (int)s_fit_h - 1;
    uint32_t rw = s_roi_w ? s_roi_w : (s_remote_w ? s_remote_w : (uint32_t)s_width);
    uint32_t rh = s_roi_h ? s_roi_h : (s_remote_h ? s_remote_h : (uint32_t)s_height);
    uint32_t mx = (uint32_t)s_roi_x + ((uint32_t)relx * rw) / (s_fit_w ? s_fit_w : 1u);
    uint32_t my = (uint32_t)s_roi_y + ((uint32_t)rely * rh) / (s_fit_h ? s_fit_h : 1u);
    if (mx >= s_remote_w) mx = s_remote_w - 1u;
    if (my >= s_remote_h) my = s_remote_h - 1u;
    *rx = (uint16_t)mx;
    *ry = (uint16_t)my;
}

static void cb_resize(void *ctx, uint16_t w, uint16_t h)
{
    (void)ctx;
    if (!w || !h) return;
    papp_mutex_lock(s_fb_mu);
    s_remote_w = w;
    s_remote_h = h;
    /* Auto-isolate Monitor 1 if server sends a wide dual-monitor desktop (aspect > 2.2:1)! */
    if (w > h * 2 + (h / 5) && s_mon_mode == 0) s_mon_mode = 1;
    update_fit_layout();
    clear_both_fbs_locked();
    mark_dirty_locked(0, 0, s_width, s_height);
    s_fb_dirty = true;
    uint16_t rx = s_roi_x, ry = s_roi_y, rw = s_roi_w, rh = s_roi_h;
    papp_mutex_unlock(s_fb_mu);
    if (s_mon_mode != 0 || s_pan_mode) vnc_set_roi(rx, ry, rw, rh);
}

static void cb_pixels(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                      const uint16_t *px)
{
    (void)ctx;
    if (!s_fb[0] || !px || !w || !h) return;
    papp_mutex_lock(s_fb_mu);
    uint16_t *dst_fb = s_fb[s_cur_idx];

    /* Clip incoming rect to the active monitor / pan ROI (ignores the other monitor completely!) */
    int32_t x0 = (int32_t)x, y0 = (int32_t)y;
    int32_t x1 = x0 + (int32_t)w, y1 = y0 + (int32_t)h;
    int32_t rx0 = (int32_t)s_roi_x, ry0 = (int32_t)s_roi_y;
    int32_t rx1 = rx0 + (int32_t)(s_roi_w ? s_roi_w : s_remote_w);
    int32_t ry1 = ry0 + (int32_t)(s_roi_h ? s_roi_h : s_remote_h);
    if (x0 < rx0) x0 = rx0;
    if (y0 < ry0) y0 = ry0;
    if (x1 > rx1) x1 = rx1;
    if (y1 > ry1) y1 = ry1;
    if (x1 <= x0 || y1 <= y0) { papp_mutex_unlock(s_fb_mu); return; }

    uint32_t src_off_x = (uint32_t)(x0 - (int32_t)x);
    uint32_t src_off_y = (uint32_t)(y0 - (int32_t)y);
    uint32_t lx = (uint32_t)(x0 - rx0);
    uint32_t ly = (uint32_t)(y0 - ry0);
    uint32_t cw_in = (uint32_t)(x1 - x0);
    uint32_t ch_in = (uint32_t)(y1 - y0);
    uint32_t sw = s_roi_w ? s_roi_w : (uint32_t)s_width;
    uint32_t sh = s_roi_h ? s_roi_h : (uint32_t)s_height;

    if (sw == (uint32_t)s_fit_w && sh == (uint32_t)s_fit_h) {
        /* 1:1 zero-scale direct row memcpy straight into active s_surface back buffer! */
        uint32_t dx0 = (uint32_t)s_fit_ox + lx;
        uint32_t dy0 = (uint32_t)s_fit_oy + ly;
        uint32_t cw = (dx0 < (uint32_t)s_width) ? (dx0 + cw_in <= (uint32_t)s_width ? cw_in : (uint32_t)s_width - dx0) : 0;
        uint32_t ch = (dy0 < (uint32_t)s_height) ? (dy0 + ch_in <= (uint32_t)s_height ? ch_in : (uint32_t)s_height - dy0) : 0;
        if (dx0 == 0 && dy0 == 0 && cw == (uint32_t)s_width && ch >= (uint32_t)s_height - 16u) s_cur_is_full = true;
        else ensure_prev_synced_locked();
        for (uint32_t r = 0; r < ch; r++) {
            memcpy(dst_fb + (size_t)(dy0 + r) * (size_t)s_width + dx0,
                   px + (size_t)(src_off_y + r) * (size_t)w + src_off_x, (size_t)cw * 2u);
        }
        mark_dirty_locked((int32_t)dx0, (int32_t)dy0, (int32_t)(dx0 + cw), (int32_t)(dy0 + ch));
    } else {
        uint32_t dx0 = s_fit_ox + (lx * s_fit_w) / sw;
        uint32_t dy0 = s_fit_oy + (ly * s_fit_h) / sh;
        uint32_t dx1 = s_fit_ox + ((lx + cw_in) * s_fit_w + sw - 1u) / sw;
        uint32_t dy1 = s_fit_oy + ((ly + ch_in) * s_fit_h + sh - 1u) / sh;
        if (dx1 > (uint32_t)s_width) dx1 = (uint32_t)s_width;
        if (dy1 > (uint32_t)s_height) dy1 = (uint32_t)s_height;
        uint32_t dw = dx1 > dx0 ? dx1 - dx0 : 0;
        uint32_t dh = dy1 > dy0 ? dy1 - dy0 : 0;
        if (dx0 == 0 && dy0 == 0 && dw == (uint32_t)s_width && dh >= (uint32_t)s_height - 16u) s_cur_is_full = true;
        else ensure_prev_synced_locked();

        if (dw == cw_in * 2u && dh == ch_in * 2u && ((dx0 & 1u) == 0)) {
            /* Ultra-fast 32-bit word-packed 2x upscaler for Half-Res mode (~2 ms for 512x296 -> 1024x592!) */
            for (uint32_t sy = 0; sy < ch_in; sy++) {
                const uint16_t *srow = px + (size_t)(src_off_y + sy) * (size_t)w + src_off_x;
                uint16_t *d0 = dst_fb + (size_t)(dy0 + sy * 2u) * (size_t)s_width + dx0;
                uint16_t *d1 = d0 + s_width;
                uint32_t *d0_32 = (uint32_t *)d0;
                for (uint32_t sx = 0; sx < cw_in; sx++) {
                    uint32_t p = srow[sx];
                    d0_32[sx] = p | (p << 16);
                }
                memcpy(d1, d0, (size_t)dw * 2u);
            }
        } else {
            /* Global-coordinate scaling phase: guarantees identical pixel rows/cols across
             * ALL tile boundaries so text lines NEVER jitter or morph vertically when typing! */
            for (uint32_t dy = 0; dy < dh; dy++) {
                uint32_t gy = (dy0 + dy) - (uint32_t)s_fit_oy;
                uint32_t rsy = (gy * sh) / (s_fit_h ? (uint32_t)s_fit_h : 1u);
                int32_t sy_rel = (int32_t)rsy - (int32_t)ly;
                if (sy_rel < 0) sy_rel = 0;
                if ((uint32_t)sy_rel >= ch_in) sy_rel = (int32_t)ch_in - 1;
                uint32_t sy = src_off_y + (uint32_t)sy_rel;
                if (sy >= h) sy = h - 1u;
                const uint16_t *srow = px + (size_t)sy * (size_t)w + src_off_x;
                uint16_t *drow = dst_fb + (size_t)(dy0 + dy) * (size_t)s_width + dx0;
                for (uint32_t dx = 0; dx < dw; dx++) {
                    uint32_t gx = (dx0 + dx) - (uint32_t)s_fit_ox;
                    uint32_t rsx = (gx * sw) / (s_fit_w ? (uint32_t)s_fit_w : 1u);
                    int32_t sx_rel = (int32_t)rsx - (int32_t)lx;
                    if (sx_rel < 0) sx_rel = 0;
                    if ((uint32_t)sx_rel >= cw_in) sx_rel = (int32_t)cw_in - 1;
                    drow[dx] = srow[sx_rel];
                }
            }
        }
        mark_dirty_locked((int32_t)dx0, (int32_t)dy0, (int32_t)dx1, (int32_t)dy1);
    }
    papp_mutex_unlock(s_fb_mu);
}

static void cb_fill(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    (void)ctx;
    if (!s_fb[0] || !w || !h) return;
    papp_mutex_lock(s_fb_mu);
    ensure_prev_synced_locked();
    uint16_t *dst_fb = s_fb[s_cur_idx];
    int32_t x0 = (int32_t)x, y0 = (int32_t)y;
    int32_t x1 = x0 + (int32_t)w, y1 = y0 + (int32_t)h;
    int32_t rx0 = (int32_t)s_roi_x, ry0 = (int32_t)s_roi_y;
    int32_t rx1 = rx0 + (int32_t)(s_roi_w ? s_roi_w : s_remote_w);
    int32_t ry1 = ry0 + (int32_t)(s_roi_h ? s_roi_h : s_remote_h);
    if (x0 < rx0) x0 = rx0;
    if (y0 < ry0) y0 = ry0;
    if (x1 > rx1) x1 = rx1;
    if (y1 > ry1) y1 = ry1;
    if (x1 <= x0 || y1 <= y0) { papp_mutex_unlock(s_fb_mu); return; }

    uint32_t lx = (uint32_t)(x0 - rx0), ly = (uint32_t)(y0 - ry0);
    uint32_t cw = (uint32_t)(x1 - x0), ch = (uint32_t)(y1 - y0);
    uint32_t sw = s_roi_w ? s_roi_w : (uint32_t)s_width;
    uint32_t sh = s_roi_h ? s_roi_h : (uint32_t)s_height;
    uint32_t dx0 = s_fit_ox + (lx * s_fit_w) / sw;
    uint32_t dy0 = s_fit_oy + (ly * s_fit_h) / sh;
    uint32_t dx1 = s_fit_ox + ((lx + cw) * s_fit_w + sw - 1u) / sw;
    uint32_t dy1 = s_fit_oy + ((ly + ch) * s_fit_h + sh - 1u) / sh;
    if (dx1 > (uint32_t)s_width) dx1 = (uint32_t)s_width;
    if (dy1 > (uint32_t)s_height) dy1 = (uint32_t)s_height;
    for (uint32_t dy = dy0; dy < dy1; dy++) {
        uint16_t *row = dst_fb + dy * (uint32_t)s_width;
        for (uint32_t dx = dx0; dx < dx1; dx++) row[dx] = color;
    }
    mark_dirty_locked((int32_t)dx0, (int32_t)dy0, (int32_t)dx1, (int32_t)dy1);
    papp_mutex_unlock(s_fb_mu);
}

static void cb_copyrect(void *ctx, uint16_t dx, uint16_t dy, uint16_t w, uint16_t h,
                        uint16_t sx, uint16_t sy)
{
    (void)ctx;
    if (!s_fb[0] || !w || !h) return;
    papp_mutex_lock(s_fb_mu);
    ensure_prev_synced_locked();
    uint16_t *dst_fb = s_fb[s_cur_idx];
    uint32_t rw = s_remote_w ? s_remote_w : (uint32_t)s_width;
    uint32_t rh = s_remote_h ? s_remote_h : (uint32_t)s_height;
    uint32_t ddx0 = s_fit_ox + ((uint32_t)dx * s_fit_w) / rw;
    uint32_t ddy0 = s_fit_oy + ((uint32_t)dy * s_fit_h) / rh;
    uint32_t ssx0 = s_fit_ox + ((uint32_t)sx * s_fit_w) / rw;
    uint32_t ssy0 = s_fit_oy + ((uint32_t)sy * s_fit_h) / rh;
    uint32_t cw = ((uint32_t)w * s_fit_w) / rw;
    uint32_t ch = ((uint32_t)h * s_fit_h) / rh;
    if (ddx0 + cw > (uint32_t)s_width) cw = (ddx0 < (uint32_t)s_width) ? (uint32_t)s_width - ddx0 : 0;
    if (ssx0 + cw > (uint32_t)s_width) cw = (ssx0 < (uint32_t)s_width) ? (uint32_t)s_width - ssx0 : 0;
    if (ddy0 + ch > (uint32_t)s_height) ch = (ddy0 < (uint32_t)s_height) ? (uint32_t)s_height - ddy0 : 0;
    if (ssy0 + ch > (uint32_t)s_height) ch = (ssy0 < (uint32_t)s_height) ? (uint32_t)s_height - ssy0 : 0;
    if (cw > 0 && ch > 0) {
        if (ddy0 > ssy0) {
            for (int32_t r = (int32_t)ch - 1; r >= 0; r--) {
                memmove(dst_fb + (ddy0 + (uint32_t)r) * (uint32_t)s_width + ddx0,
                        dst_fb + (ssy0 + (uint32_t)r) * (uint32_t)s_width + ssx0, cw * 2u);
            }
        } else {
            for (uint32_t r = 0; r < ch; r++) {
                memmove(dst_fb + (ddy0 + r) * (uint32_t)s_width + ddx0,
                        dst_fb + (ssy0 + r) * (uint32_t)s_width + ssx0, cw * 2u);
            }
        }
        mark_dirty_locked((int32_t)ddx0, (int32_t)ddy0, (int32_t)(ddx0 + cw), (int32_t)(ddy0 + ch));
    }
    papp_mutex_unlock(s_fb_mu);
}

static uint16_t       *s_hw_jpg_buf;
static size_t          s_hw_jpg_cap;

static void cb_jpeg(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    const uint8_t *jpg, size_t len)
{
    uint64_t t0 = papp_time_us();
    const papp_if_codc_t *codc = papp_codc();

    /* ULTRA-FAST PATH #1: Zero-Copy Direct HW-JPEG straight into s_surface back buffer!
     * For 1:1 unscaled tiles (including exact 1024x600 full-screen!), lx_svc_codec.c decodes
     * directly into s_fb[s_cur_idx] with ZERO CPU memcpy when full-width, or 1 single stride copy
     * for partial tiles — eliminating ALL 3 intermediate PSRAM copies (~75 ms/frame saved!). */
    if (codc && codc->jpeg_decode && s_fb[0] && w >= 16 && h >= 16 && (w & 7u) == 0 && (h & 7u) == 0) {
        papp_mutex_lock(s_fb_mu);
        uint32_t sw = s_roi_w ? s_roi_w : (uint32_t)s_width;
        uint32_t sh = s_roi_h ? s_roi_h : (uint32_t)s_height;
        bool one_to_one = (sw == (uint32_t)s_fit_w && sh == (uint32_t)s_fit_h);
        int32_t rx0 = (int32_t)s_roi_x, ry0 = (int32_t)s_roi_y;
        if (one_to_one && (int32_t)x >= rx0 && (int32_t)y >= ry0) {
            uint32_t dx0 = (uint32_t)s_fit_ox + (uint32_t)((int32_t)x - rx0);
            uint32_t dy0 = (uint32_t)s_fit_oy + (uint32_t)((int32_t)y - ry0);
            if (dx0 + w <= (uint32_t)s_width && dy0 + h <= (uint32_t)s_height) {
                uint16_t *dst_fb = s_fb[s_cur_idx];
                bool is_full_frame = (dx0 == 0 && dy0 == 0 && w == (uint16_t)s_width && h >= (uint16_t)(s_height - 16));
                if (is_full_frame) s_cur_is_full = true;
                else ensure_prev_synced_locked();

                uint16_t *out_ptr = dst_fb + (size_t)dy0 * (size_t)s_width + dx0;
                size_t offset_bytes = ((size_t)dy0 * (size_t)s_width + dx0) * 2u;
                size_t room = (s_fb_alloc_bytes > offset_bytes) ? (s_fb_alloc_bytes - offset_bytes) : 0;
                uint16_t dw = 0, dh = 0;
                if (codc->jpeg_decode(jpg, len, out_ptr, s_width, room, &dw, &dh) == PAPP_E_OK && dw == w && dh == h) {
                    mark_dirty_locked((int32_t)dx0, (int32_t)dy0, (int32_t)(dx0 + dw), (int32_t)(dy0 + dh));
                    if (dx0 == 0 && w == (uint16_t)s_width) s_prof_dir_cnt++;
                    else s_prof_tile_cnt++;
                    s_prof_jpg_us += (papp_time_us() - t0);
                    papp_mutex_unlock(s_fb_mu);
                    return;
                }
            }
        }
        papp_mutex_unlock(s_fb_mu);

        /* FAST PATH #2: Scaled HW-JPEG (e.g. Half-Res 512x296 -> 1024x592 2x upscaled!) */
        uint16_t pad_w = (uint16_t)((w + 15u) & ~15u);
        uint16_t pad_h = (uint16_t)((h + 15u) & ~15u);
        size_t need = (size_t)pad_w * (size_t)pad_h * 2u;
        size_t alloc_sz = (need + 63u) & ~63u;
        if (alloc_sz > s_hw_jpg_cap) {
            if (s_hw_jpg_buf) papp_free(s_hw_jpg_buf);
            s_hw_jpg_buf = (uint16_t *)papp_alloc(alloc_sz, PAPP_MEM_LARGE, 64);
            s_hw_jpg_cap = s_hw_jpg_buf ? alloc_sz : 0;
        }
        if (s_hw_jpg_buf) {
            uint16_t dw = 0, dh = 0;
            if (codc->jpeg_decode(jpg, len, s_hw_jpg_buf, (int)w, s_hw_jpg_cap, &dw, &dh) == PAPP_E_OK &&
                dw == w && dh == h) {
                s_prof_tile_cnt++;
                s_prof_jpg_us += (papp_time_us() - t0);
                cb_pixels(ctx, x, y, dw, dh, s_hw_jpg_buf);
                return;
            }
        }
    }

    /* Software fallback (TJpgDec) for odd-sized / non-8-aligned tiles or non-P4 boards */
    s_prof_sw_cnt++;
    uint16_t *dec = NULL;
    int dw = 0, dh = 0, dstride = 0;
    if (papp_img_decode(jpg, len, w, h, &dec, &dw, &dh, &dstride) == 0 && dec) {
        int cw = dw < (int)w ? dw : (int)w;
        int ch = dh < (int)h ? dh : (int)h;
        s_prof_jpg_us += (papp_time_us() - t0);
        if (dstride == cw) {
            cb_pixels(ctx, x, y, (uint16_t)cw, (uint16_t)ch, dec);
        } else {
            for (int r = 0; r < ch; r++)
                cb_pixels(ctx, x, (uint16_t)(y + r), (uint16_t)cw, 1, dec + (size_t)r * (size_t)dstride);
        }
        free(dec);
    }
}

static void cb_frame_done(void *ctx)
{
    (void)ctx;
    papp_mutex_lock(s_fb_mu);
    if (!s_bar_visible && !s_osk_visible && s_in_viewer && s_fb[0]) {
        /* Direct Zero-LVGL Present: draw crisp top-center MENU pill directly on s_fb[0] and present! */
        draw_menu_pill_rgb565(s_fb[0]);
        uint64_t tp0 = papp_time_us();
        papp_disp_present(s_surface);
        s_prof_pres_us += (papp_time_us() - tp0);
        s_prof_frames++;
        s_dirty_valid = false;
        s_cur_is_full = false;
    } else {
        s_fb_dirty = true;
    }
    papp_mutex_unlock(s_fb_mu);
}

static void cb_status(void *ctx, const char *msg)
{
    (void)ctx;
    post_status_msg(msg);
}

/* ── Live PulseAudio TCP Stream (Pi3B:4712 -> ESP32 Speaker) ────────────── */

static int audio_rx_thread(void *arg)
{
    (void)arg;
    const papp_if_net_t *net = papp_net();
    if (!net) return 0;
    uint16_t aport = (uint16_t)atoi(s_aud_port_str);
    if (!aport) aport = 4712;

    papp_addr_t addr = {0};
    if (net->resolve(s_host, &addr, 4000) != PAPP_E_OK) return 0;
    addr.port = aport;

    int err = 0;
    papp_sock_t *sk = net->socket(PAPP_SOCK_TCP, &err);
    if (!sk) return 0;
    if (net->connect(sk, &addr, 2500) != PAPP_E_OK) {
        net->close(sk);
        return 0;
    }

    uint8_t buf[2048];
    size_t carry = 0;
    int hdr_got = 0;
    while (hdr_got < 4 && !s_aud_stop && !papp_exit_requested()) {
        int n = net->recv(sk, buf + hdr_got, (size_t)(4 - hdr_got), 400);
        if (n == PAPP_E_TIMEOUT) continue;
        if (n <= 0) { net->close(sk); return 0; }
        hdr_got += n;
    }
    if (hdr_got < 4) { net->close(sk); return 0; }
    bool is_mono = (buf[0] == 'P' && buf[1] == 'T' && buf[2] == 'A' && buf[3] == 'M');
    carry = is_mono ? 0u : 4u;
    size_t frame_bytes = is_mono ? 2u : 4u;

    papp_audio_cfg_t acfg = {
        .rate = 16000,
        .channels = is_mono ? 1 : 2,
        .format = PAPP_AUDIO_S16,
        .latency_ms = 120,
    };
    papp_audio_stream_t *as = papp_audio_open(&acfg);
    if (!as) {
        net->close(sk);
        return 0;
    }

    s_aud_running = true;
    while (!s_aud_stop && !papp_exit_requested()) {
        int n = net->recv(sk, buf + carry, sizeof(buf) - carry, 300);
        if (n == PAPP_E_TIMEOUT) continue;
        if (n <= 0) break;
        size_t tot = carry + (size_t)n;
        size_t frames = tot / frame_bytes;
        if (frames > 0) {
            (void)papp_audio_write(as, buf, frames, 150);
            size_t rem = tot - frames * frame_bytes;
            if (rem > 0) memmove(buf, buf + frames * frame_bytes, rem);
            carry = rem;
        } else {
            carry = tot;
        }
    }

    s_aud_running = false;
    papp_audio_close(as);
    net->close(sk);
    return 0;
}

static void start_audio_stream(void)
{
    if (s_aud_thread || !s_audio_en) return;
    s_aud_stop = false;
    papp_thread_cfg_t cfg = { .name = "vnc_aud", .stack_size = 8192, .prio = PAPP_PRIO_HIGH, .core = -1 };
    s_aud_thread = papp_thread_create(audio_rx_thread, NULL, &cfg);
}

static void stop_audio_stream(void)
{
    s_aud_stop = true;
    if (s_aud_thread) {
        papp_thread_join(s_aud_thread, 1500, NULL);
        s_aud_thread = NULL;
    }
    s_aud_running = false;
}

/* ── Display Flush & Input Drivers ──────────────────────────────────────── */

static void flush_display(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)area;
    (void)px_map;
    if (lv_display_flush_is_last(disp)) {
        papp_mutex_lock(s_fb_mu);
        papp_disp_present(s_surface);
        if (s_double_buf) s_cur_idx ^= 1;
        papp_mutex_unlock(s_fb_mu);
    }
    lv_display_flush_ready(disp);
}

static bool point_in_obj_pad(lv_obj_t *obj, int x, int y, int pad)
{
    if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    return x >= (a.x1 - pad) && x <= (a.x2 + pad) && y >= (a.y1 - pad) && y <= (a.y2 + pad);
}

static bool viewer_ui_hit(int x, int y)
{
    /* Generous touch guard margin around menu bar/pill so finger taps NEVER leak to remote desktop */
    if (s_bar_visible && point_in_obj_pad(s_bar, x, y, 14)) return true;
    if (!s_bar_visible) {
        int mx0 = (s_width - 88) / 2 - 18;
        int mx1 = (s_width + 88) / 2 + 18;
        if (x >= mx0 && x <= mx1 && y >= 0 && y <= 44) return true;
    }
    if (s_osk_visible && point_in_obj_pad(s_view_osk, x, y, 4)) return true;
    return false;
}

static void vnc_pan_by(int dx, int dy)
{
    if (!s_pan_mode) return;
    int nx = (int)s_pan_x + dx;
    int ny = (int)s_pan_y + dy;
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    uint16_t old_x = s_pan_x, old_y = s_pan_y;
    s_pan_x = (uint16_t)nx;
    s_pan_y = (uint16_t)ny;
    update_fit_layout();
    if (s_pan_x != old_x || s_pan_y != old_y) apply_view_roi();
}

static void update_bar_visibility(void);

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    static int tx = 0, ty = 0;
    static int pan_px = -1, pan_py = -1;
    static bool was_down = false;
    static bool menu_tap_armed = true;
    papp_touch_point_t pt[2];
    int nt = papp_disp_touch(s_surface, pt, 2);
    if (nt >= 2 && s_in_viewer && s_pan_mode) {
        int cx = ((int)pt[0].x + (int)pt[1].x) / 2;
        int cy = ((int)pt[0].y + (int)pt[1].y) / 2;
        if (pan_px >= 0) {
            int dx = (pan_px - cx) * 2;
            int dy = (pan_py - cy) * 2;
            if (dx || dy) vnc_pan_by(dx, dy);
        }
        pan_px = cx; pan_py = cy;
        data->point.x = tx; data->point.y = ty;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    pan_px = -1; pan_py = -1;
    if (nt > 0) {
        tx = pt[0].x;
        ty = pt[0].y;
        /* Auto-hide software cursor on touch so ghost mouse arrows never stick in upper-right */
        if (s_mouse_cursor && !lv_obj_has_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN))
            lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
        /* Direct tap on top-center MENU pill in zero-LVGL fast mode opens the bar immediately! */
        if (s_in_viewer && !s_bar_visible && !s_osk_visible) {
            int mx0 = (s_width - 88) / 2 - 18;
            int mx1 = (s_width + 88) / 2 + 18;
            if (tx >= mx0 && tx <= mx1 && ty >= 0 && ty <= 44) {
                if (menu_tap_armed) {
                    menu_tap_armed = false;
                    s_bar_visible = true;
                    update_bar_visibility();
                }
                data->point.x = tx; data->point.y = ty;
                data->state = LV_INDEV_STATE_RELEASED;
                return;
            }
        }
        menu_tap_armed = false;
        data->point.x = tx;
        data->point.y = ty;
        data->state = LV_INDEV_STATE_PRESSED;
        if (s_in_viewer && vnc_state() == VNC_ST_CONNECTED && !viewer_ui_hit(tx, ty)) {
            /* Tapping the desktop outside the expanded bar immediately auto-hides the bar */
            if (s_bar_visible) {
                s_bar_visible = false;
                update_bar_visibility();
            }
            uint16_t rx = 0, ry = 0;
            map_local_to_remote(tx, ty, &rx, &ry);
            vnc_send_pointer(rx, ry, 1);
            s_sent_rx = (int16_t)rx; s_sent_ry = (int16_t)ry; s_sent_btn = 1;
            was_down = true;
        }
    } else {
        menu_tap_armed = true;
        data->point.x = tx;
        data->point.y = ty;
        data->state = LV_INDEV_STATE_RELEASED;
        if (was_down && s_in_viewer && vnc_state() == VNC_ST_CONNECTED) {
            vnc_send_pointer((uint16_t)s_sent_rx, (uint16_t)s_sent_ry, 0);
            s_sent_btn = 0;
            was_down = false;
        }
    }
}

static void mouse_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = s_mouse_x;
    data->point.y = s_mouse_y;
    if (s_mouse_click_pending) {
        s_mouse_click_pending = false;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = s_mouse_left_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    }
}

static void keypad_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_key_down) {
        data->key = s_last_key;
        data->state = LV_INDEV_STATE_RELEASED;
        s_key_down = false;
        return;
    }
    if (s_key_cnt > 0) {
        s_last_key = s_keys[0];
        memmove(s_keys, s_keys + 1, (size_t)(s_key_cnt - 1) * sizeof(s_keys[0]));
        s_key_cnt--;
        data->key = s_last_key;
        data->state = LV_INDEV_STATE_PRESSED;
        s_key_down = true;
        return;
    }
    data->key = s_last_key;
    data->state = LV_INDEV_STATE_RELEASED;
}

static void key_push(uint32_t k)
{
    if (s_key_cnt < 24) s_keys[s_key_cnt++] = k;
}

static uint32_t hid_to_x11_keysym(const papp_input_event_t *ev)
{
    if (ev->text >= 32 && ev->text <= 126) return (uint32_t)ev->text;
    switch (ev->code) {
    case 0x28: case 0x58: return 0xFF0D; /* Enter */
    case 0x29: return 0xFF1B;            /* Escape */
    case 0x2A: return 0xFF08;            /* Backspace */
    case 0x2B: return 0xFF09;            /* Tab */
    case 0x49: return 0xFF63;            /* Insert */
    case 0x4A: return 0xFF50;            /* Home */
    case 0x4B: return 0xFF55;            /* PageUp */
    case 0x4C: return 0xFFFF;            /* Delete */
    case 0x4D: return 0xFF57;            /* End */
    case 0x4E: return 0xFF56;            /* PageDown */
    case 0x4F: return 0xFF53;            /* Right */
    case 0x50: return 0xFF51;            /* Left */
    case 0x51: return 0xFF54;            /* Down */
    case 0x52: return 0xFF52;            /* Up */
    case 0x3A: return 0xFFBE;            /* F1 */
    case 0x3B: return 0xFFBF;            /* F2 */
    case 0x3C: return 0xFFC0;            /* F3 */
    case 0x3D: return 0xFFC1;            /* F4 */
    case 0x3E: return 0xFFC2;            /* F5 */
    case 0x3F: return 0xFFC3;            /* F6 */
    case 0x40: return 0xFFC4;            /* F7 */
    case 0x41: return 0xFFC5;            /* F8 */
    case 0x42: return 0xFFC6;            /* F9 */
    case 0x43: return 0xFFC7;            /* F10 */
    case 0x44: return 0xFFC8;            /* F11 */
    case 0x45: return 0xFFC9;            /* F12 */
    default: break;
    }
    /* Ctrl+letter fallback */
    if (ev->code >= 0x04 && ev->code <= 0x1D)
        return (uint32_t)('a' + (ev->code - 0x04));
    return 0;
}

/* ── Forward Declarations ───────────────────────────────────────────────── */
static void enter_viewer(void);
static void leave_viewer(void);
static void refresh_hub_buttons(void);

/* ── Viewer Controls & Floating Bar ─────────────────────────────────────── */

#define BAR_AUTO_HIDE_MS 4000u

static void update_bar_visibility(void)
{
    if (!s_bar || !s_bar_tab) return;
    papp_mutex_lock(s_fb_mu);
    if (s_bar_visible) {
        s_bar_hide_at = tick_ms() + BAR_AUTO_HIDE_MS;
        lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_bar_tab, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_bar);
        lv_obj_invalidate(s_bar);
        s_fb_dirty = true;
    } else {
        lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_bar_tab, LV_OBJ_FLAG_HIDDEN);
    }
    papp_mutex_unlock(s_fb_mu);
    if (!s_bar_visible && s_in_viewer && vnc_state() == VNC_ST_CONNECTED) {
        /* Cleanly refresh the strip behind the closed bar on the next frame */
        vnc_request_full_refresh();
    }
}

static void toggle_view_osk(void)
{
    if (!s_view_osk) return;
    papp_mutex_lock(s_fb_mu);
    s_osk_visible = !s_osk_visible;
    if (s_osk_visible) {
        lv_obj_clear_flag(s_view_osk, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_view_osk);
        lv_obj_invalidate(s_view_osk);
        s_fb_dirty = true;
    } else {
        lv_obj_add_flag(s_view_osk, LV_OBJ_FLAG_HIDDEN);
    }
    papp_mutex_unlock(s_fb_mu);
    if (!s_osk_visible && s_in_viewer && vnc_state() == VNC_ST_CONNECTED)
        vnc_request_full_refresh();
}

static void view_osk_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CANCEL || code == LV_EVENT_READY) {
        toggle_view_osk();
        return;
    }
    if (code != LV_EVENT_VALUE_CHANGED) return;
    lv_obj_t *kb = lv_event_get_target_obj(e);
    uint32_t bid = lv_keyboard_get_selected_button(kb);
    const char *txt = lv_keyboard_get_button_text(kb, bid);
    if (!txt || !txt[0]) return;
    uint32_t ks = 0;
    if (strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) ks = 0xFF08;
    else if (strcmp(txt, LV_SYMBOL_NEW_LINE) == 0 || strcmp(txt, "Enter") == 0) ks = 0xFF0D;
    else if (strcmp(txt, LV_SYMBOL_LEFT) == 0) ks = 0xFF51;
    else if (strcmp(txt, LV_SYMBOL_RIGHT) == 0) ks = 0xFF53;
    else if (strcmp(txt, LV_SYMBOL_UP) == 0) ks = 0xFF52;
    else if (strcmp(txt, LV_SYMBOL_DOWN) == 0) ks = 0xFF54;
    else if (strlen(txt) == 1 && (uint8_t)txt[0] >= 32 && (uint8_t)txt[0] <= 126) ks = (uint32_t)txt[0];
    if (ks) {
        vnc_send_key(ks, true);
        vnc_send_key(ks, false);
    }
}

static void bar_btn_cb(lv_event_t *e)
{
    intptr_t act = (intptr_t)lv_event_get_user_data(e);
    if (act != 1) s_bar_hide_at = tick_ms() + BAR_AUTO_HIDE_MS;
    if (act == 1) {
        s_bar_visible = !s_bar_visible;
        update_bar_visibility();
    } else if (act == 2) {
        toggle_view_osk();
    } else if (act == 3) {
        s_audio_en = !s_audio_en;
        if (s_audio_en) start_audio_stream();
        else stop_audio_stream();
        if (s_bar_aud_lbl) lv_label_set_text(s_bar_aud_lbl, s_audio_en ? "Aud:On" : "Aud:Off");
        save_cfg();
    } else if (act == 4) {
        /* Cycle Full <-> Half-Res dynamically on TigerVNC! */
        s_res_mode = (s_res_mode == 0) ? 1 : 0;
        uint16_t tw = 0, th = 0;
        compute_target_size(&tw, &th);
        if (tw && th) vnc_send_desktop_size(tw, th);
        if (s_bar_res_lbl) lv_label_set_text(s_bar_res_lbl, s_res_mode == 1 ? "Half" : "Full");
        save_cfg();
    } else if (act == 5) {
        vnc_request_full_refresh();
    } else if (act == 6) {
        leave_viewer();
    } else if (act == 7) {
        /* Cycle Single-Monitor Crop: All -> Mon1 (Left) -> Mon2 (Right) */
        s_mon_mode = (s_mon_mode + 1) % 3;
        s_pan_x = 0; s_pan_y = 0;
        if (s_bar_mon_lbl)
            lv_label_set_text(s_bar_mon_lbl, s_mon_mode == 0 ? "All" : (s_mon_mode == 1 ? "M1" : "M2"));
        apply_view_roi();
    } else if (act == 8) {
        /* Toggle Fit Full-Monitor <-> Pan 1:1 Native Crop */
        s_pan_mode = !s_pan_mode;
        if (s_bar_pan_lbl) lv_label_set_text(s_bar_pan_lbl, s_pan_mode ? "Pan" : "Fit");
        apply_view_roi();
    }
}

static lv_obj_t *make_bar_btn(lv_obj_t *parent, const char *txt, int w, intptr_t act,
                              uint32_t bg_hex, lv_obj_t **lbl_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, 38);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x6BA4C8), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    lv_obj_add_event_cb(b, bar_btn_cb, LV_EVENT_CLICKED, (void *)act);
    return b;
}

static void build_viewer_screen(void)
{
    /* Transparent viewer screen so LVGL ONLY draws s_bar / s_view_osk on top of direct s_fb video! */
    s_view_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_opa(s_view_scr, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(s_view_scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Solid-opaque, fixed-width control bar centered at TOP_MID:
     * Never blocks top-right Windows/Linux Close (X) or top-left macOS/tab buttons!
     * Auto-hides after 4s of inactivity or on any tap outside the bar. */
    int compact = (s_width < 880) ? 1 : 0;
    int bar_w = compact ? 596 : 672;
    s_bar = lv_obj_create(s_view_scr);
    lv_obj_set_size(s_bar, bar_w, 50);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x0E1A28), 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_bar, lv_color_hex(0x4FC3F7), 0);
    lv_obj_set_style_border_width(s_bar, 2, 0);
    lv_obj_set_style_radius(s_bar, 10, 0);
    lv_obj_set_style_pad_all(s_bar, 5, 0);
    lv_obj_set_style_pad_column(s_bar, compact ? 4 : 6, 0);
    lv_obj_set_style_shadow_width(s_bar, 0, 0);
    lv_obj_set_flex_flow(s_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_bar_stats = lv_label_create(s_bar);
    lv_obj_set_width(s_bar_stats, compact ? 114 : 138);
    lv_label_set_long_mode(s_bar_stats, LV_LABEL_LONG_CLIP);
    lv_label_set_text(s_bar_stats, "VNC ...");
    lv_obj_set_style_text_font(s_bar_stats, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_bar_stats, lv_color_hex(0x6CE2FF), 0);

    make_bar_btn(s_bar, "Kbd",  compact ? 48 : 54, 2, 0x26445C, NULL);
    make_bar_btn(s_bar, s_mon_mode == 0 ? "All" : (s_mon_mode == 1 ? "M1" : "M2"), compact ? 44 : 50, 7, 0x2E6294, &s_bar_mon_lbl);
    make_bar_btn(s_bar, s_pan_mode ? "Pan" : "Fit", compact ? 46 : 52, 8, 0x36726C, &s_bar_pan_lbl);
    make_bar_btn(s_bar, s_audio_en ? "Aud" : "Mute", compact ? 54 : 64, 3, 0x246B5A, &s_bar_aud_lbl);
    make_bar_btn(s_bar, s_res_mode == 1 ? "Half" : "Full", compact ? 50 : 56, 4, 0x5B3D8F, &s_bar_res_lbl);
    make_bar_btn(s_bar, "Rfr",  compact ? 46 : 50, 5, 0x26445C, NULL);
    make_bar_btn(s_bar, "Hide", compact ? 52 : 58, 1, 0x334150, NULL);
    make_bar_btn(s_bar, "Exit", compact ? 52 : 58, 6, 0xB83232, NULL);

    /* Slim top-center pull-down pill so top-right X and top-left controls are always 100% clear */
    s_bar_tab = make_bar_btn(s_view_scr, "MENU", 88, 1, 0x12324E, NULL);
    lv_obj_set_size(s_bar_tab, 88, 30);
    lv_obj_align(s_bar_tab, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_set_style_bg_opa(s_bar_tab, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_bar_tab, lv_color_hex(0x4FC3F7), 0);
    lv_obj_set_style_border_width(s_bar_tab, 2, 0);

    /* On-screen keyboard for touch/gamepad typing in VNC */
    s_view_osk = lv_keyboard_create(s_view_scr);
    lv_obj_set_size(s_view_osk, LV_PCT(100), (s_height * 42) / 100);
    lv_obj_align(s_view_osk, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_view_osk, NULL);
    lv_obj_add_flag(s_view_osk, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_view_osk, view_osk_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_view_osk, view_osk_cb, LV_EVENT_CANCEL, NULL);
    lv_obj_add_event_cb(s_view_osk, view_osk_cb, LV_EVENT_READY, NULL);

    update_bar_visibility();
}

static void enter_viewer(void)
{
    if (s_host_ta) snprintf(s_host, sizeof(s_host), "%s", lv_textarea_get_text(s_host_ta));
    if (s_port_ta) snprintf(s_port_str, sizeof(s_port_str), "%s", lv_textarea_get_text(s_port_ta));
    if (s_pass_ta) snprintf(s_pass, sizeof(s_pass), "%s", lv_textarea_get_text(s_pass_ta));
    save_cfg();

    if (!s_host[0]) {
        if (s_hub_status) lv_label_set_text(s_hub_status, "Enter a host IP or tap a cluster peer.");
        return;
    }

    papp_mutex_lock(s_fb_mu);
    clear_both_fbs_locked();
    s_remote_w = (uint16_t)s_width;
    s_remote_h = (uint16_t)s_height;
    update_fit_layout();
    s_prof_t0 = papp_time_us();
    s_prof_frames = 0; s_prof_rx_bytes0 = 0; s_prof_rx_wait0 = 0;
    s_prof_jpg_us = 0; s_prof_sync_us = 0; s_prof_pres_us = 0;
    s_prof_dir_cnt = 0; s_prof_tile_cnt = 0; s_prof_sw_cnt = 0;
    papp_mutex_unlock(s_fb_mu);

    vnc_cfg_t cfg = {0};
    snprintf(cfg.host, sizeof(cfg.host), "%s", s_host);
    cfg.port = (uint16_t)(atoi(s_port_str) > 0 ? atoi(s_port_str) : 5900);
    snprintf(cfg.password, sizeof(cfg.password), "%s", s_pass);
    cfg.enc_pref = (vnc_enc_pref_t)s_enc_pref;
    cfg.jpeg_quality = 5;
    cfg.comp_level = 5;
    compute_target_size(&cfg.want_w, &cfg.want_h);
    cfg.cb.on_pixels = cb_pixels;
    cfg.cb.on_fill = cb_fill;
    cfg.cb.on_copyrect = cb_copyrect;
    cfg.cb.on_jpeg = cb_jpeg;
    cfg.cb.on_resize = cb_resize;
    cfg.cb.on_frame_done = cb_frame_done;
    cfg.cb.on_status = cb_status;

    if (!s_view_scr) build_viewer_screen();
    if (s_bar_aud_lbl) lv_label_set_text(s_bar_aud_lbl, s_audio_en ? "Aud:On" : "Aud:Off");
    if (s_bar_res_lbl) lv_label_set_text(s_bar_res_lbl, s_res_mode == 1 ? "Half" : "Full");
    s_bar_visible = true;
    s_osk_visible = false;
    if (s_view_osk) lv_obj_add_flag(s_view_osk, LV_OBJ_FLAG_HIDDEN);
    update_bar_visibility();

    s_in_viewer = true;
    /* Hide local LVGL cursor inside viewer (Windows renders the native cursor in-stream -> zero square traces!) */
    if (s_mouse_cursor) lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
    s_fps_last_ms = tick_ms();
    s_fps_last_frames = 0;
    s_cur_fps = 0;
    s_sent_rx = -1; s_sent_ry = -1; s_sent_btn = 0;
    lv_screen_load(s_view_scr);

    if (vnc_start(&cfg)) {
        if (s_audio_en) start_audio_stream();
    } else {
        leave_viewer();
    }
}

static void leave_viewer(void)
{
    stop_audio_stream();
    vnc_stop();
    s_in_viewer = false;
    papp_mutex_lock(s_fb_mu);
    sync_lvgl_buf_locked();
    papp_mutex_unlock(s_fb_mu);
    if (s_hub_scr) {
        lv_screen_load(s_hub_scr);
        lv_obj_invalidate(s_hub_scr);
        if (s_hub_group) lv_indev_set_group(s_keypad_indev, s_hub_group);
        refresh_hub_buttons();
    }
}

/* ── Connect Hub Screen ─────────────────────────────────────────────────── */

static void refresh_hub_buttons(void)
{
    static const char *const enc_names[] = { "Enc: ZRLE", "Enc: Tight", "Enc: Raw" };
    static const char *const res_names[] = { "Res: Match", "Res: Half", "Res: Native" };
    if (s_enc_btn_lbl) lv_label_set_text(s_enc_btn_lbl, enc_names[s_enc_pref % 3]);
    if (s_res_btn_lbl) lv_label_set_text(s_res_btn_lbl, res_names[s_res_mode % 3]);
    if (s_aud_btn_lbl) lv_label_set_text(s_aud_btn_lbl, s_audio_en ? "Audio: ON" : "Audio: OFF");
}

static void poll_cluster_peers(void)
{
    if (!s_clst) return;
    int np = s_clst->peer_count();
    int found = 0;
    for (int i = 0; i < np && found < 3; i++) {
        papp_cluster_node_t p = {0};
        if (s_clst->get_peer(i, &p) != PAPP_E_OK) continue;
        if (!(p.caps & PAPP_CLST_CAP_NATIVE_HOST)) continue;
        const uint8_t *ip = (const uint8_t *)&p.ip_be;
        snprintf(s_peer_ip[found], sizeof(s_peer_ip[found]), "%u.%u.%u.%u",
                 ip[0], ip[1], ip[2], ip[3]);
        snprintf(s_peer_name[found], sizeof(s_peer_name[found]), "%s", p.name);
        if (!s_auto_filled_pi && strstr(p.name, "Pi") != NULL &&
            (strcmp(s_host, "pi3b-brain.local") == 0 || !s_host[0])) {
            snprintf(s_host, sizeof(s_host), "%s", s_peer_ip[found]);
            if (s_host_ta) lv_textarea_set_text(s_host_ta, s_host);
            s_auto_filled_pi = true;
        }
        found++;
    }
    s_peer_cnt = found;
    for (int i = 0; i < 3; i++) {
        if (!s_peer_btn[i] || !s_peer_lbl[i]) continue;
        if (i < found) {
            char txt[192];
            snprintf(txt, sizeof(txt), "%.24s (%s)", s_peer_name[i], s_peer_ip[i]);
            lv_label_set_text(s_peer_lbl[i], txt);
            lv_obj_clear_flag(s_peer_btn[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_peer_btn[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void hub_ta_focus_cb(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target_obj(e);
    s_active_ta = ta;
    if (s_hub_kbd) {
        lv_keyboard_set_textarea(s_hub_kbd, ta);
        lv_obj_clear_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN);
    }
}

static void hub_kbd_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_READY || c == LV_EVENT_CANCEL) {
        if (s_hub_kbd) lv_obj_add_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN);
    }
}

static void hub_btn_cb(lv_event_t *e)
{
    intptr_t act = (intptr_t)lv_event_get_user_data(e);
    if (act == 1) {
        enter_viewer();
    } else if (act == 2) {
        s_enc_pref = (s_enc_pref + 1) % 3;
        refresh_hub_buttons();
        save_cfg();
    } else if (act == 3) {
        s_res_mode = (s_res_mode + 1) % 3;
        refresh_hub_buttons();
        save_cfg();
    } else if (act == 4) {
        s_audio_en = !s_audio_en;
        refresh_hub_buttons();
        save_cfg();
    } else if (act == 5) {
        s_quit = true;
    } else if (act >= 10 && act < 13) {
        int idx = (int)(act - 10);
        if (idx < s_peer_cnt) {
            snprintf(s_host, sizeof(s_host), "%s", s_peer_ip[idx]);
            if (s_host_ta) lv_textarea_set_text(s_host_ta, s_host);
            if (s_hub_status) {
                char m[80];
                snprintf(m, sizeof(m), "Selected %s (%s)", s_peer_name[idx], s_peer_ip[idx]);
                lv_label_set_text(s_hub_status, m);
            }
        }
    }
}

static lv_obj_t *make_hub_btn(lv_obj_t *parent, const char *txt, int w, int h,
                              uint32_t bg_hex, intptr_t act, lv_obj_t **lbl_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_border_width(b, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(b, lv_color_hex(0x6CE2FF), LV_STATE_FOCUSED);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    if (s_hub_group) lv_group_add_obj(s_hub_group, b);
    lv_obj_add_event_cb(b, hub_btn_cb, LV_EVENT_CLICKED, (void *)act);
    return b;
}

static void build_hub_screen(void)
{
    s_hub_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_hub_scr, lv_color_hex(0x131D27), 0);
    lv_obj_set_style_bg_opa(s_hub_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_hub_scr, 16, 0);
    lv_obj_clear_flag(s_hub_scr, LV_OBJ_FLAG_SCROLLABLE);

    s_hub_group = lv_group_create();

    /* Header row */
    lv_obj_t *title = lv_label_create(s_hub_scr);
    lv_label_set_text(title, "Cluster VNC + Audio Viewer");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x6CE2FF), 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *bexit = make_hub_btn(s_hub_scr, "Exit", 90, 40, 0xA83232, 5, NULL);
    lv_obj_align(bexit, LV_ALIGN_TOP_RIGHT, 0, 0);

    /* Auto-discovered cluster peers row */
    lv_obj_t *peer_row = lv_obj_create(s_hub_scr);
    lv_obj_set_size(peer_row, LV_PCT(100), 46);
    lv_obj_align(peer_row, LV_ALIGN_TOP_LEFT, 0, 48);
    lv_obj_set_style_pad_all(peer_row, 0, 0);
    lv_obj_set_style_border_width(peer_row, 0, 0);
    lv_obj_set_style_bg_opa(peer_row, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(peer_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(peer_row, 8, 0);
    lv_obj_clear_flag(peer_row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *plbl = lv_label_create(peer_row);
    lv_label_set_text(plbl, "Cluster Hosts:");
    lv_obj_set_style_text_font(plbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(plbl, lv_color_hex(0x98D2B0), 0);

    for (int i = 0; i < 3; i++) {
        s_peer_btn[i] = make_hub_btn(peer_row, "...", 210, 38, 0x1F4E66, 10 + i, &s_peer_lbl[i]);
        lv_obj_add_flag(s_peer_btn[i], LV_OBJ_FLAG_HIDDEN);
    }

    /* Host / Port / Password fields */
    lv_obj_t *form = lv_obj_create(s_hub_scr);
    lv_obj_set_size(form, LV_PCT(100), 68);
    lv_obj_align(form, LV_ALIGN_TOP_LEFT, 0, 102);
    lv_obj_set_style_pad_all(form, 0, 0);
    lv_obj_set_style_border_width(form, 0, 0);
    lv_obj_set_style_bg_opa(form, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(form, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(form, 10, 0);
    lv_obj_clear_flag(form, LV_OBJ_FLAG_SCROLLABLE);

    s_host_ta = lv_textarea_create(form);
    lv_obj_set_flex_grow(s_host_ta, 3);
    lv_obj_set_height(s_host_ta, 48);
    lv_textarea_set_one_line(s_host_ta, true);
    lv_textarea_set_placeholder_text(s_host_ta, "Host IP (e.g. 192.168.0.x)");
    lv_textarea_set_text(s_host_ta, s_host);
    lv_obj_add_event_cb(s_host_ta, hub_ta_focus_cb, LV_EVENT_CLICKED, NULL);
    lv_group_add_obj(s_hub_group, s_host_ta);

    s_port_ta = lv_textarea_create(form);
    lv_obj_set_width(s_port_ta, 96);
    lv_obj_set_height(s_port_ta, 48);
    lv_textarea_set_one_line(s_port_ta, true);
    lv_textarea_set_placeholder_text(s_port_ta, "5900");
    lv_textarea_set_text(s_port_ta, s_port_str);
    lv_obj_add_event_cb(s_port_ta, hub_ta_focus_cb, LV_EVENT_CLICKED, NULL);
    lv_group_add_obj(s_hub_group, s_port_ta);

    s_pass_ta = lv_textarea_create(form);
    lv_obj_set_flex_grow(s_pass_ta, 2);
    lv_obj_set_height(s_pass_ta, 48);
    lv_textarea_set_one_line(s_pass_ta, true);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_textarea_set_placeholder_text(s_pass_ta, "VNC Password");
    lv_textarea_set_text(s_pass_ta, s_pass);
    lv_obj_add_event_cb(s_pass_ta, hub_ta_focus_cb, LV_EVENT_CLICKED, NULL);
    lv_group_add_obj(s_hub_group, s_pass_ta);

    /* Options + Big Connect Button row */
    lv_obj_t *opts = lv_obj_create(s_hub_scr);
    lv_obj_set_size(opts, LV_PCT(100), 58);
    lv_obj_align(opts, LV_ALIGN_TOP_LEFT, 0, 178);
    lv_obj_set_style_pad_all(opts, 0, 0);
    lv_obj_set_style_border_width(opts, 0, 0);
    lv_obj_set_style_bg_opa(opts, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(opts, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(opts, 10, 0);
    lv_obj_clear_flag(opts, LV_OBJ_FLAG_SCROLLABLE);

    int bw = (s_width - 64) / 4;
    if (bw < 130) bw = 130;
    make_hub_btn(opts, "Enc: ZRLE",  bw, 50, 0x2B4860, 2, &s_enc_btn_lbl);
    make_hub_btn(opts, "Res: Match", bw, 50, 0x5B3D8F, 3, &s_res_btn_lbl);
    make_hub_btn(opts, "Audio: ON",  bw, 50, 0x246B5A, 4, &s_aud_btn_lbl);
    lv_obj_t *bconn = make_hub_btn(opts, "Connect", bw, 50, 0x1E874B, 1, NULL);

    /* Status + info text */
    s_hub_status = lv_label_create(s_hub_scr);
    lv_obj_set_width(s_hub_status, LV_PCT(100));
    lv_obj_align(s_hub_status, LV_ALIGN_TOP_LEFT, 0, 250);
    lv_obj_set_style_text_font(s_hub_status, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_hub_status, lv_color_hex(0xD8E8F2), 0);
    char info_txt[160];
    snprintf(info_txt, sizeof(info_txt),
             "Board display: %dx%d | Auto-resizes Pi3B-Brain to match screen | Audio TCP :%s",
             s_width, s_height, s_aud_port_str);
    lv_label_set_text(s_hub_status, info_txt);

    /* On-screen keyboard (hidden until field clicked) */
    s_hub_kbd = lv_keyboard_create(s_hub_scr);
    lv_obj_set_size(s_hub_kbd, LV_PCT(100), (s_height * 44) / 100);
    lv_obj_align(s_hub_kbd, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_hub_kbd, hub_kbd_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_hub_kbd, hub_kbd_cb, LV_EVENT_CANCEL, NULL);

    refresh_hub_buttons();
    lv_group_focus_obj(bconn);
}

/* ── Input Polling (USB Mouse, USB Keyboard, Gamepad) ───────────────────── */

static void poll_inputs(void)
{
    /* 1. USB Mouse */
    papp_mouse_t m = {0};
    if (papp_input_mouse(&m) && m.connected) {
        if (m.dx || m.dy) {
            int nx = s_mouse_x + m.dx;
            int ny = s_mouse_y + m.dy;
            if (s_in_viewer && s_pan_mode) {
                int pdx = 0, pdy = 0;
                if (nx < 0) { pdx = nx * 2; nx = 0; }
                else if (nx >= s_width) { pdx = (nx - (s_width - 1)) * 2; nx = s_width - 1; }
                if (ny < 0) { pdy = ny * 2; ny = 0; }
                else if (ny >= s_height) { pdy = (ny - (s_height - 1)) * 2; ny = s_height - 1; }
                if (pdx || pdy) vnc_pan_by(pdx, pdy);
            }
            s_mouse_x = nx;
            s_mouse_y = ny;
            if (s_mouse_x < 0) s_mouse_x = 0;
            if (s_mouse_y < 0) s_mouse_y = 0;
            if (s_mouse_x >= s_width) s_mouse_x = s_width - 1;
            if (s_mouse_y >= s_height) s_mouse_y = s_height - 1;
            /* Only show local LVGL arrow on opaque Hub screen (viewer uses real Windows cursor -> zero square traces!) */
            if (!s_in_viewer) {
                lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
                lv_obj_move_foreground(s_mouse_cursor);
            } else if (!lv_obj_has_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN)) {
                lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
            }
        }
        bool left = (m.buttons & PAPP_MOUSE_LEFT) != 0;
        if ((m.clicks & PAPP_MOUSE_LEFT) && !left) s_mouse_click_pending = true;
        s_mouse_left_down = left;

        uint8_t vnc_btn = 0;
        if (m.buttons & PAPP_MOUSE_LEFT)   vnc_btn |= 1u;
        if (m.buttons & PAPP_MOUSE_MIDDLE) vnc_btn |= 2u;
        if (m.buttons & PAPP_MOUSE_RIGHT)  vnc_btn |= 4u;
        s_mouse_buttons_cur = vnc_btn;

        if (s_in_viewer && vnc_state() == VNC_ST_CONNECTED && !viewer_ui_hit(s_mouse_x, s_mouse_y)) {
            uint16_t rx = 0, ry = 0;
            map_local_to_remote(s_mouse_x, s_mouse_y, &rx, &ry);
            if ((int16_t)rx != s_sent_rx || (int16_t)ry != s_sent_ry || vnc_btn != s_sent_btn) {
                vnc_send_pointer(rx, ry, vnc_btn);
                s_sent_rx = (int16_t)rx; s_sent_ry = (int16_t)ry; s_sent_btn = vnc_btn;
            }
            if (m.wheel != 0) {
                uint8_t wb = (m.wheel > 0) ? 8u : 16u; /* VNC scroll up=bit3, down=bit4 */
                vnc_send_pointer(rx, ry, vnc_btn | wb);
                vnc_send_pointer(rx, ry, vnc_btn);
            }
        }
    }

    /* 2. USB Keyboard */
    papp_input_event_t ev;
    while (papp_input_poll_event(&ev)) {
        if (ev.type != PAPP_EV_KEY_DOWN && ev.type != PAPP_EV_KEY_UP) continue;
        bool down = (ev.type == PAPP_EV_KEY_DOWN);
        if (s_in_viewer && vnc_state() == VNC_ST_CONNECTED) {
            if (down && ev.code == 0x45) { /* F12 toggles floating bar */
                s_bar_visible = !s_bar_visible;
                update_bar_visibility();
                continue;
            }
            /* Forward Shift/Ctrl/Alt modifiers + keysym */
            uint32_t ks = hid_to_x11_keysym(&ev);
            if (ks) {
                bool ctrl = (ev.mods & (PAPP_MOD_LCTRL | PAPP_MOD_RCTRL)) != 0;
                bool alt  = (ev.mods & (PAPP_MOD_LALT  | PAPP_MOD_RALT))  != 0;
                if (down && ctrl) vnc_send_key(0xFFE3, true);
                if (down && alt)  vnc_send_key(0xFFE9, true);
                vnc_send_key(ks, down);
                if (!down && alt)  vnc_send_key(0xFFE9, false);
                if (!down && ctrl) vnc_send_key(0xFFE3, false);
            }
        } else if (down) {
            lv_obj_t *ta = s_active_ta;
            if (!ta && s_hub_kbd) ta = lv_keyboard_get_textarea(s_hub_kbd);
            if (!ta) ta = s_host_ta;
            if (ev.code == 0x2A) lv_textarea_delete_char(ta);
            else if (ev.code == 0x2B) { /* Tab cycles Host -> Port -> Password */
                if (ta == s_host_ta && s_port_ta) s_active_ta = s_port_ta;
                else if (ta == s_port_ta && s_pass_ta) s_active_ta = s_pass_ta;
                else s_active_ta = s_host_ta;
                if (s_hub_kbd && s_active_ta) lv_keyboard_set_textarea(s_hub_kbd, s_active_ta);
            }
            else if (ev.code == 0x28 || ev.code == 0x58) enter_viewer();
            else if (ev.code == 0x29) {
                if (s_hub_kbd && !lv_obj_has_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN))
                    lv_obj_add_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN);
            } else if (ev.text >= 32 && ev.text <= 126) {
                lv_textarea_add_char(ta, ev.text);
            }
        }
    }

    /* 3. Gamepad */
    papp_gamepad_t pad = {0};
    (void)papp_input_gamepad(0, &pad);
    uint32_t pressed = pad.buttons & ~s_prev_pad_btns;
    uint32_t released = ~pad.buttons & s_prev_pad_btns;
    s_prev_pad_btns = pad.buttons;

    uint32_t now_ms = tick_ms();
    uint32_t dt = s_pad_tick ? now_ms - s_pad_tick : 0;
    s_pad_tick = now_ms;
    if (dt > 50) dt = 50;

    int axes[2] = { pad.rx, pad.ry }, spd[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        int mag = axes[i] < 0 ? -axes[i] : axes[i];
        if (mag > 6500) {
            int sc = (mag - 6500) * 1000 / (32767 - 6500);
            spd[i] = 90 + (sc * sc * 900) / 1000000;
            if (axes[i] < 0) spd[i] = -spd[i];
        }
    }
    if (spd[0] || spd[1]) {
        int32_t ax = s_pad_rem_x + spd[0] * (int32_t)dt;
        int32_t ay = s_pad_rem_y + spd[1] * (int32_t)dt;
        int mx = ax / 1000, my = ay / 1000;
        s_pad_rem_x = ax - mx * 1000;
        s_pad_rem_y = ay - my * 1000;
        s_mouse_x = s_mouse_x + mx < 0 ? 0 : s_mouse_x + mx >= s_width ? s_width - 1 : s_mouse_x + mx;
        s_mouse_y = s_mouse_y + my < 0 ? 0 : s_mouse_y + my >= s_height ? s_height - 1 : s_mouse_y + my;
        if (!s_in_viewer) {
            lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
            lv_obj_move_foreground(s_mouse_cursor);
        }
        if (s_in_viewer && vnc_state() == VNC_ST_CONNECTED) {
            uint16_t rx = 0, ry = 0;
            map_local_to_remote(s_mouse_x, s_mouse_y, &rx, &ry);
            vnc_send_pointer(rx, ry, s_sent_btn);
            s_sent_rx = (int16_t)rx; s_sent_ry = (int16_t)ry;
        }
    }

    if (s_in_viewer) {
        if (pressed & PAPP_BTN_A) {
            if (viewer_ui_hit(s_mouse_x, s_mouse_y)) s_mouse_click_pending = true;
            else if (vnc_state() == VNC_ST_CONNECTED) {
                uint16_t rx = 0, ry = 0;
                map_local_to_remote(s_mouse_x, s_mouse_y, &rx, &ry);
                vnc_send_pointer(rx, ry, 1);
                s_sent_btn = 1;
            }
        }
        if (released & PAPP_BTN_A) {
            if (s_sent_btn & 1u) {
                uint16_t rx = 0, ry = 0;
                map_local_to_remote(s_mouse_x, s_mouse_y, &rx, &ry);
                vnc_send_pointer(rx, ry, 0);
                s_sent_btn = 0;
            }
        }
        if (pressed & PAPP_BTN_X) {
            if (vnc_state() == VNC_ST_CONNECTED) {
                uint16_t rx = 0, ry = 0;
                map_local_to_remote(s_mouse_x, s_mouse_y, &rx, &ry);
                vnc_send_pointer(rx, ry, 4); /* Right-click */
                vnc_send_pointer(rx, ry, 0);
            }
        }
        if (pressed & PAPP_BTN_Y) toggle_view_osk();
        if (pressed & PAPP_BTN_SELECT) { s_bar_visible = !s_bar_visible; update_bar_visibility(); }
        if (pressed & PAPP_BTN_B) leave_viewer();
    } else {
        /* Never let keyboard-emulated gamepad keys (e.g. X/Z/Esc mapped to PAPP_BTN_B)
         * exit the app while typing a host/password! Only hide OSK on B. */
        if (!papp_input_keyboard()) {
            if (pressed & PAPP_BTN_LEFT)  key_push(LV_KEY_PREV);
            if (pressed & PAPP_BTN_RIGHT) key_push(LV_KEY_NEXT);
            if (pressed & PAPP_BTN_UP)    key_push(LV_KEY_PREV);
            if (pressed & PAPP_BTN_DOWN)  key_push(LV_KEY_NEXT);
            if (pressed & PAPP_BTN_A)     key_push(LV_KEY_ENTER);
            if (pressed & PAPP_BTN_B) {
                if (s_hub_kbd && !lv_obj_has_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN))
                    lv_obj_add_flag(s_hub_kbd, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
}

/* ── Main Entry Point ───────────────────────────────────────────────────── */

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    s_fs = papp_fs();
    s_clst = papp_clst();
    s_fb_mu = papp_mutex_create(true); /* Recursive so lv_refr_now + flush_display stay 100% atomic! */
    s_st_mu = papp_mutex_create(false);

    papp_disp_info_t info = {0};
    if (papp_disp_info(&info) && info.width >= 320 && info.height >= 240) {
        s_width = info.width;
        s_height = info.height;
    }
    s_mouse_x = s_width / 2;
    s_mouse_y = s_height / 2;

    /* Pre-allocate 64-byte aligned PSRAM scratch pool for scaled HW-JPEG (Half-Res mode) */
    size_t pre_jpg = ((size_t)1280u * 720u * 2u + 63u) & ~63u;
    s_hw_jpg_buf = (uint16_t *)papp_alloc(pre_jpg, PAPP_MEM_LARGE, 64);
    s_hw_jpg_cap = s_hw_jpg_buf ? pre_jpg : 0;

    /* Single-buffer surface (buffers = 1): 0ms sync, zero rewind frames, 100% deterministic LVGL menu! */
    papp_surface_cfg_t scfg = {
        .width = (uint16_t)s_width,
        .height = (uint16_t)s_height,
        .format = PAPP_PIXFMT_RGB565,
        .scale = PAPP_SCALE_FIT_ASPECT,
        .buffers = 1,
    };
    s_surface = papp_disp_surface_create(&scfg);
    if (!s_surface) { if (s_hw_jpg_buf) papp_free(s_hw_jpg_buf); return 1; }
    s_fb[0] = (uint16_t *)papp_disp_lock(s_surface, &s_stride);
    if (!s_fb[0] || s_stride < s_width) {
        papp_disp_surface_destroy(s_surface);
        if (s_hw_jpg_buf) papp_free(s_hw_jpg_buf);
        return 1;
    }
    s_fb[1] = NULL;
    s_double_buf = false;
    s_cur_idx = 0;
    s_fb_alloc_bytes = (((size_t)s_width * (((size_t)s_height + 15u) & ~15u) * 2u) + 63u) & ~63u;
    clear_both_fbs_locked();

    load_cfg();

    lv_init();
    lv_tick_set_cb(tick_ms);
    s_display = lv_display_create(s_width, s_height);
    lv_display_set_default(s_display);
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_display, s_fb[0], NULL,
                           (uint32_t)s_stride * (uint32_t)s_height * 2u,
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(s_display, flush_display);
    lv_theme_t *theme = lv_theme_default_init(s_display, lv_palette_main(LV_PALETTE_CYAN),
                                              lv_palette_main(LV_PALETTE_GREEN), true, LV_FONT_DEFAULT);
    lv_display_set_theme(s_display, theme);

    s_touch_indev = lv_indev_create();
    lv_indev_set_type(s_touch_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_touch_indev, touch_read);
    lv_indev_set_display(s_touch_indev, s_display);

    s_mouse_indev = lv_indev_create();
    lv_indev_set_type(s_mouse_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_mouse_indev, mouse_read);
    lv_indev_set_display(s_mouse_indev, s_display);
    lv_timer_t *mt = lv_indev_get_read_timer(s_mouse_indev);
    if (mt) lv_timer_set_period(mt, 16);

    s_keypad_indev = lv_indev_create();
    lv_indev_set_type(s_keypad_indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(s_keypad_indev, keypad_read);
    lv_indev_set_display(s_keypad_indev, s_display);

    /* Visible software cursor arrow on top layer */
    static const lv_point_precise_t cpts[] = {
        { 0, 0 }, { 0, 20 }, { 5, 15 }, { 9, 22 }, { 12, 20 }, { 8, 13 }, { 15, 13 }, { 0, 0 }
    };
    s_mouse_cursor = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_mouse_cursor);
    lv_obj_set_size(s_mouse_cursor, 18, 24);
    lv_obj_remove_flag(s_mouse_cursor, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *co = lv_line_create(s_mouse_cursor);
    lv_line_set_points(co, cpts, sizeof(cpts) / sizeof(cpts[0]));
    lv_obj_set_style_line_color(co, lv_color_hex(0x07111F), 0);
    lv_obj_set_style_line_width(co, 4, 0);
    lv_obj_t *cf = lv_line_create(s_mouse_cursor);
    lv_line_set_points(cf, cpts, sizeof(cpts) / sizeof(cpts[0]));
    lv_obj_set_style_line_color(cf, lv_color_white(), 0);
    lv_obj_set_style_line_width(cf, 1, 0);
    /* Do NOT bind lv_indev_set_cursor (it auto-unhides ghost arrows in DIRECT mode on touch!) */

    build_hub_screen();
    lv_indev_set_group(s_keypad_indev, s_hub_group);
    lv_screen_load(s_hub_scr);
    poll_cluster_peers();

    while (!papp_exit_requested() && !s_quit) {
        poll_inputs();

        /* Status message handoff */
        if (s_st_dirty) {
            char msg[128];
            papp_mutex_lock(s_st_mu);
            snprintf(msg, sizeof(msg), "%s", s_st_buf);
            s_st_dirty = false;
            papp_mutex_unlock(s_st_mu);
            if (s_in_viewer && s_bar_stats) lv_label_set_text(s_bar_stats, msg);
            if (s_hub_status) lv_label_set_text(s_hub_status, msg);
        }

        if (s_in_viewer) {
            if (s_fb_dirty && (s_bar_visible || s_osk_visible)) {
                papp_mutex_lock(s_fb_mu);
                s_fb_dirty = false;
                if (s_bar_visible && s_bar) lv_obj_invalidate(s_bar);
                if (s_osk_visible && s_view_osk) lv_obj_invalidate(s_view_osk);
                /* Atomic draw + present under recursive s_fb_mu so vnc_rx NEVER overwrites s_bar mid-draw! */
                lv_refr_now(s_display);
                papp_mutex_unlock(s_fb_mu);
            }
            uint32_t now = tick_ms();
            if (s_bar_visible && vnc_state() == VNC_ST_CONNECTED &&
                (int32_t)(now - s_bar_hide_at) >= 0) {
                s_bar_visible = false;
                update_bar_visibility();
            }
            if (now - s_fps_last_ms >= 1000u) {
                uint32_t fc = vnc_frames();
                s_cur_fps = fc - s_fps_last_frames;
                s_fps_last_frames = fc;
                s_fps_last_ms = now;
                if (s_bar_visible && s_bar_stats && vnc_state() == VNC_ST_CONNECTED) {
                    char stxt[64];
                    snprintf(stxt, sizeof(stxt), "%ux%u %ufps%s",
                             vnc_server_w(), vnc_server_h(), (unsigned)s_cur_fps,
                             s_aud_running ? " [A]" : "");
                    lv_label_set_text(s_bar_stats, stxt);
                }
            }
            /* Print 2-second microsecond profiler telemetry (visible in papp_dev.py log) */
            uint64_t now_us = papp_time_us();
            if (vnc_state() == VNC_ST_CONNECTED && s_prof_t0 && (now_us - s_prof_t0) >= 2000000u) {
                double dt_s = (double)(now_us - s_prof_t0) / 1e6;
                uint64_t rxb = vnc_rx_bytes(), rxw = vnc_rx_wait_us();
                papp_mutex_lock(s_fb_mu);
                uint32_t pf = s_prof_frames;
                uint64_t pj = s_prof_jpg_us, ps = s_prof_sync_us, pp = s_prof_pres_us;
                uint32_t pd = s_prof_dir_cnt, pt = s_prof_tile_cnt, psw = s_prof_sw_cnt;
                uint64_t db = rxb - s_prof_rx_bytes0;
                uint64_t dw_us = rxw - s_prof_rx_wait0;
                s_prof_t0 = now_us; s_prof_frames = 0; s_prof_rx_bytes0 = rxb; s_prof_rx_wait0 = rxw;
                s_prof_jpg_us = 0; s_prof_sync_us = 0; s_prof_pres_us = 0;
                s_prof_dir_cnt = 0; s_prof_tile_cnt = 0; s_prof_sw_cnt = 0;
                papp_mutex_unlock(s_fb_mu);
                if (pf > 0) {
                    printf("VNC_PROF: %.1f fps | %ux%u | %.2f Mbps (%.1f KB/f) | rx %.1fms | jpg %.1fms (dir=%u tile=%u sw=%u) | sync %.1fms | ppa_wait %.1fms\n",
                           pf / dt_s, vnc_server_w(), vnc_server_h(),
                           (db * 8.0) / (dt_s * 1e6), (db / 1024.0) / pf,
                           (dw_us / 1000.0) / pf, (pj / 1000.0) / pf,
                           (unsigned)pd, (unsigned)pt, (unsigned)psw,
                           (ps / 1000.0) / pf, (pp / 1000.0) / pf);
                }
            }
            if (vnc_state() == VNC_ST_ERROR) {
                leave_viewer();
            }
        } else {
            uint32_t now = tick_ms();
            if ((int32_t)(now - s_peer_poll_at) >= 0) {
                s_peer_poll_at = now + 2000u;
                poll_cluster_peers();
            }
        }

        uint32_t wait = lv_timer_handler();
        papp_delay_ms(wait > 8 ? 8 : wait ? wait : 1);
    }

    stop_audio_stream();
    vnc_stop();
    lv_deinit();
    if (s_fb_mu) papp_mutex_destroy(s_fb_mu);
    if (s_st_mu) papp_mutex_destroy(s_st_mu);
    papp_disp_surface_destroy(s_surface);
    if (s_hw_jpg_buf) papp_free(s_hw_jpg_buf);
    return 0;
}
