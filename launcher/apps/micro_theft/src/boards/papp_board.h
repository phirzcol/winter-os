#pragma once
/*
 * papp_board.h — Universal ESP32-P4 / ESP32-S31 / PC Launcher board adapter
 * for Micro Theft ESP32.
 *
 * Full-Screen Widescreen 400x240:
 *   - Edge-to-edge widescreen play area across all screens (exact 2x fast-path
 *     on 800x480 S31, seamless hardware PPA full-screen on 1024x600 P4-7",
 *     1280x720 P4-5", and PC Launcher).
 *   - Controller-aware HUD: when a gamepad (or keyboard) is connected, all
 *     on-screen touch controls are completely hidden for a 100% unobstructed
 *     view. On touch-only handhelds (or when touching the screen), sleek
 *     alpha-blended translucent Miami-neon controls overlay the corners so
 *     the game remains visible right through them.
 *
 * Controls:
 *   - Menus:  D-Pad / Left Stick / Touch < > = navigate, A / Start / Touch OK = confirm, B = back
 *   - City:   Left Stick / D-Pad L/R / Touch < > = smooth proportional steering
 *             R2 / A / D-Pad Up / Touch BOOST    = turbo boost
 *             L2 / B / D-Pad Down / Touch BRAKE  = brake & reverse
 *             X / Select / Touch MAP             = quick-toggle Big Island Map
 *             Start / Y / Touch PAUSE            = pause menu
 *   - Road:   Left Stick / D-Pad L/R / L1 & R1 / Touch < > = switch lanes
 *             Start / Y / B / Touch PAUSE        = pause menu
 *   - Global: Select + Start (or Touch EXIT)     = return to Launcher
 */
#include "Arduino_GFX_Library.h"

#define SCREEN_W           400
#define SCREEN_H           240
#define SCREEN_ROUND       0
#define SCREEN_SHAPE       screen::BIG
#define SCREEN_SHAPE_LYING screen::BIG

#define SCREEN_TURNS       0
#define STEERS_BY_TILT     0
#define HAS_WORLD          1

/* Include gfxutil + sprite definitions before board::showSmall references Sprite */
#include "../gfxutil.h"
#include "../sprite.h"

namespace board {

static constexpr int SURF_W = SCREEN_W;
static constexpr int SURF_H = SCREEN_H;

static papp_surface_t *s_surf = nullptr;
alignas(4) static uint16_t s_frame[SCREEN_W * SCREEN_H];
alignas(4) static uint8_t  s_small[SCREEN_W * SCREEN_H];

static Arduino_Canvas s_canvas(SCREEN_W, SCREEN_H, s_frame);
Arduino_Canvas *canvas = &s_canvas;

/* Live input state exposed to main.cpp & world::drivePlayer */
static uint32_t s_prev_btns = 0;
static int      s_clicks = 0;
static bool     s_press = false;
static bool     s_back = false;
static bool     s_quick_map = false;
static bool     s_exit_req = false;
static float    s_steer = 0.0f;      /* -1.0 (left) .. +1.0 (right) */
static float    s_throttle = 0.0f;   /* 0.0 .. 1.0 (turbo boost) */
static float    s_brake = 0.0f;      /* 0.0 .. 1.0 (brake / reverse) */
static uint32_t s_rep_ms = 0;
static int      s_rep_dir = 0;
static bool     s_prev_touch = false;
static int      s_touch_x = -1, s_touch_y = -1;
static bool     s_in_city_drive = false;
static bool     s_in_road_drive = false;
static int      s_disp_fps = 0;

/* Controller / touch visibility state */
static bool     s_pad_connected = false;
static uint32_t s_last_key_ms = 0;
static uint32_t s_last_touch_ms = 0;

/* Translucent touch button hitboxes overlaid on the full 400x240 widescreen play area
 * (tucked cleanly in bottom corners + tiny top-center pills, clear of stars/coins/radar!) */
struct BtnBox { int x, y, w, h; const char *lbl; uint16_t col; };
static const BtnBox BTN_LEFT  = {   8, 184, 46, 48, "<",     C(0x3ef0ff) };
static const BtnBox BTN_RIGHT = {  58, 184, 46, 48, ">",     C(0x3ef0ff) };
static const BtnBox BTN_EXIT  = { 150,   4, 44, 18, "EXIT",  C(0xff4a6a) };
static const BtnBox BTN_PAUSE = { 206,   4, 48, 18, "PAUSE", C(0xff7af5) };
static const BtnBox BTN_MAP   = { 294, 194, 44, 38, "MAP",   C(0xffd84a) };
static const BtnBox BTN_GAS   = { 344, 140, 48, 42, "BOOST", C(0x4eff8a) };
static const BtnBox BTN_BRK   = { 344, 188, 48, 44, "BRAKE", C(0xff4a6a) };
static const BtnBox BTN_OK    = { 334, 186, 58, 46, "OK",    C(0x4eff8a) };
static const BtnBox BTN_BACK  = { 278, 192, 50, 40, "BACK",  C(0xff8098) };

static inline bool inBox(const BtnBox &b, int x, int y) {
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

/* Fast 5-bit RGB565 alpha blend: a = 0..32 (0 = dst only, 32 = src only) */
static inline uint16_t blend565(uint16_t dst, uint16_t src, uint32_t a) {
    uint32_t d = (dst | ((uint32_t)dst << 16)) & 0x07E0F81Fu;
    uint32_t s = (src | ((uint32_t)src << 16)) & 0x07E0F81Fu;
    uint32_t r = ((d * (32u - a) + s * a) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(r | (r >> 16));
}

static inline void blendRect(uint16_t *fb, int stride, int x, int y, int w, int h, uint16_t c, uint32_t a) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SURF_W) w = SURF_W - x;
    if (y + h > SURF_H) h = SURF_H - y;
    if (w <= 0 || h <= 0) return;
    uint32_t s = (c | ((uint32_t)c << 16)) & 0x07E0F81Fu;
    uint32_t sa = s * a;
    uint32_t inv = 32u - a;
    for (int j = 0; j < h; j++) {
        uint16_t *row = fb + (size_t)(y + j) * stride + x;
        for (int i = 0; i < w; i++) {
            uint32_t d = (row[i] | ((uint32_t)row[i] << 16)) & 0x07E0F81Fu;
            uint32_t r = ((d * inv + sa) >> 5) & 0x07E0F81Fu;
            row[i] = (uint16_t)(r | (r >> 16));
        }
    }
}

static inline void blendText(uint16_t *fb, int stride, int x, int y, const char *s, uint16_t c, uint32_t a) {
    for (; *s; s++, x += 6) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t *gl = s_agfx_font5x7[ch - 32];
        for (int col = 0; col < 5; col++) {
            uint8_t bits = gl[col];
            for (int row = 0; row < 7; row++) {
                if ((bits & (1u << row)) && x + col >= 0 && x + col < SURF_W && y + row >= 0 && y + row < SURF_H) {
                    uint16_t &dst = fb[(size_t)(y + row) * stride + (x + col)];
                    dst = (a >= 32) ? c : blend565(dst, c, a);
                }
            }
        }
    }
}

static void drawGlassBtn(uint16_t *fb, int stride, const BtnBox &b, bool hot) {
    uint16_t bg = hot ? b.col : C(0x120624);
    uint16_t fg = hot ? C(0x0a0414) : b.col;
    uint32_t fillA = hot ? 20u : 10u; /* ~31% idle glass, ~62% when pressed */
    uint32_t rimA  = hot ? 30u : 22u; /* ~69% crisp translucent neon rim */
    blendRect(fb, stride, b.x + 1, b.y + 1, b.w - 2, b.h - 2, bg, fillA);
    blendRect(fb, stride, b.x, b.y, b.w, 1, b.col, rimA);
    blendRect(fb, stride, b.x, b.y + b.h - 1, b.w, 1, b.col, rimA);
    blendRect(fb, stride, b.x, b.y + 1, 1, b.h - 2, b.col, rimA);
    blendRect(fb, stride, b.x + b.w - 1, b.y + 1, 1, b.h - 2, b.col, rimA);
    int tw = (int)strlen(b.lbl) * 6;
    blendText(fb, stride, b.x + (b.w - tw) / 2, b.y + (b.h - 7) / 2, b.lbl, fg, hot ? 32u : 26u);
}

static inline bool shouldShowTouchControls() {
    uint32_t now = millis();
    if (s_last_touch_ms != 0 && (now - s_last_touch_ms) < 10000u) return true;
    if (s_pad_connected) return false;
    if (s_last_key_ms != 0 && (now - s_last_key_ms) < 8000u) return false;
    return true;
}

static void drawTouchOverlay(uint16_t *fb, int stride) {
    if (!shouldShowTouchControls()) return;

    bool tDown = s_prev_touch;
    drawGlassBtn(fb, stride, BTN_EXIT,  tDown && inBox(BTN_EXIT,  s_touch_x, s_touch_y));
    drawGlassBtn(fb, stride, BTN_PAUSE, tDown && inBox(BTN_PAUSE, s_touch_x, s_touch_y));
    drawGlassBtn(fb, stride, BTN_LEFT,  s_steer < -0.25f);
    drawGlassBtn(fb, stride, BTN_RIGHT, s_steer >  0.25f);

    if (s_in_city_drive) {
        drawGlassBtn(fb, stride, BTN_MAP, tDown && inBox(BTN_MAP, s_touch_x, s_touch_y));
        drawGlassBtn(fb, stride, BTN_GAS, s_throttle > 0.25f);
        drawGlassBtn(fb, stride, BTN_BRK, s_brake > 0.25f);
    } else if (!s_in_road_drive) {
        drawGlassBtn(fb, stride, BTN_OK,   tDown && inBox(BTN_OK,   s_touch_x, s_touch_y));
        drawGlassBtn(fb, stride, BTN_BACK, tDown && inBox(BTN_BACK, s_touch_x, s_touch_y));
    }
}

void begin() {
    papp_surface_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.width   = SURF_W;
    cfg.height  = SURF_H;
    cfg.format  = PAPP_PIXFMT_RGB565;
    cfg.scale   = PAPP_SCALE_STRETCH;
    cfg.buffers = 2;
    s_surf = papp_disp_surface_create(&cfg);
    if (!s_surf) {
        papp_log("mtesp32: papp_disp_surface_create failed!");
        return;
    }
    memset(s_frame, 0, sizeof(s_frame));
    memset(s_small, 0, sizeof(s_small));
}

void shutdown() {
    if (s_surf) {
        papp_disp_surface_destroy(s_surf);
        s_surf = nullptr;
    }
}

void setDriveMode(bool cityDrive, bool roadDrive) {
    s_in_city_drive = cityDrive;
    s_in_road_drive = roadDrive;
}
void setDisplayFps(int f) { s_disp_fps = f; }

float steerAxis()   { return s_steer; }
float throttle()    { return s_throttle; }
float brake()       { return s_brake; }
bool  takeBack()    { bool b = s_back; s_back = false; return b; }
bool  takeMapKey()  { bool m = s_quick_map; s_quick_map = false; return m; }
bool  exitWanted()  { return s_exit_req || papp_exit_requested(); }

bool update(bool mayTurn) {
    (void)mayTurn;
    papp_gamepad_t gp;
    memset(&gp, 0, sizeof(gp));
    s_pad_connected = papp_input_gamepad(0, &gp);

    /* Combine Gamepad + D-pad + USB Keyboard */
    uint32_t kb = 0;
    if (papp_input_key_down(0x50) || papp_input_key_down(0x04)) kb |= PAPP_BTN_LEFT;   /* Left / A */
    if (papp_input_key_down(0x4F) || papp_input_key_down(0x07)) kb |= PAPP_BTN_RIGHT;  /* Right / D */
    if (papp_input_key_down(0x52) || papp_input_key_down(0x1A)) kb |= PAPP_BTN_UP;     /* Up / W */
    if (papp_input_key_down(0x51) || papp_input_key_down(0x16)) kb |= PAPP_BTN_DOWN;   /* Down / S */
    if (papp_input_key_down(0x28) || papp_input_key_down(0x2C)) kb |= PAPP_BTN_A;      /* Enter / Space */
    if (papp_input_key_down(0x29))                              kb |= PAPP_BTN_START;  /* Esc */
    if (papp_input_key_down(0x2A))                              kb |= PAPP_BTN_B;      /* Backspace */
    if (papp_input_key_down(0x10))                              kb |= PAPP_BTN_X;      /* M = Map */

    uint32_t now = millis();
    if (kb != 0) s_last_key_ms = now;

    uint32_t b = gp.buttons | kb;
    uint32_t newly = b & ~s_prev_btns;
    s_prev_btns = b;

    if ((b & PAPP_BTN_SELECT) && (b & PAPP_BTN_START)) s_exit_req = true;

    /* Analog sticks & triggers */
    float lx = (float)gp.lx / 32767.0f;
    float ly = (float)gp.ly / 32767.0f;
    if (fabsf(lx) < 0.16f) lx = 0.0f;
    if (fabsf(ly) < 0.25f) ly = 0.0f;

    float steer = lx;
    if (b & (PAPP_BTN_LEFT  | PAPP_BTN_L1)) steer = -1.0f;
    if (b & (PAPP_BTN_RIGHT | PAPP_BTN_R1)) steer =  1.0f;

    float gas = (float)gp.rt / 65535.0f;
    if (b & (PAPP_BTN_A | PAPP_BTN_UP | PAPP_BTN_R2)) gas = 1.0f;
    float brk = (float)gp.lt / 65535.0f;
    if (b & (PAPP_BTN_B | PAPP_BTN_DOWN | PAPP_BTN_L2)) brk = 1.0f;

    /* Discrete menu / lane clicks */
    int dir = 0;
    if (b & (PAPP_BTN_LEFT | PAPP_BTN_UP | PAPP_BTN_L1) || lx < -0.45f || ly < -0.45f) dir = -1;
    else if (b & (PAPP_BTN_RIGHT | PAPP_BTN_DOWN | PAPP_BTN_R1) || lx > 0.45f || ly > 0.45f) dir = 1;

    if (dir != 0) {
        if (dir != s_rep_dir) {
            s_clicks += dir;
            s_rep_dir = dir;
            s_rep_ms = now + 260;
        } else if ((int32_t)(now - s_rep_ms) >= 0) {
            s_clicks += dir;
            s_rep_ms = now + (s_in_road_drive ? 150 : 140);
        }
    } else {
        s_rep_dir = 0;
    }

    if (s_in_city_drive) {
        if (newly & (PAPP_BTN_START | PAPP_BTN_Y)) s_press = true;
        if (newly & (PAPP_BTN_X | PAPP_BTN_SELECT)) s_quick_map = true;
    } else if (s_in_road_drive) {
        if (newly & (PAPP_BTN_START | PAPP_BTN_Y | PAPP_BTN_B)) s_press = true;
    } else {
        if (newly & (PAPP_BTN_A | PAPP_BTN_START)) s_press = true;
        if (newly & PAPP_BTN_B) s_back = true;
    }

    /* Multi-touch translucent overlay controls (up to 4 simultaneous fingers!) */
    papp_touch_point_t pts[4];
    int npts = s_surf ? papp_disp_touch(s_surf, pts, 4) : 0;
    bool tNow = (npts > 0);
    int tx = tNow ? (int)pts[0].x : -1;
    int ty = tNow ? (int)pts[0].y : -1;
    bool tTap = tNow && !s_prev_touch;
    if (tNow) s_last_touch_ms = now;
    s_prev_touch = tNow;
    s_touch_x = tx;
    s_touch_y = ty;

    for (int i = 0; i < npts; i++) {
        int px = (int)pts[i].x, py = (int)pts[i].y;
        bool handled = false;
        if (inBox(BTN_LEFT, px, py))  { steer = -1.0f; if (tTap && i == 0) s_clicks -= 1; handled = true; }
        if (inBox(BTN_RIGHT, px, py)) { steer =  1.0f; if (tTap && i == 0) s_clicks += 1; handled = true; }
        if (s_in_city_drive) {
            if (inBox(BTN_GAS, px, py)) { gas = 1.0f; handled = true; }
            if (inBox(BTN_BRK, px, py)) { brk = 1.0f; handled = true; }
            if (tTap && inBox(BTN_MAP, px, py)) { s_quick_map = true; handled = true; }
        }
        if (tTap && i == 0 && !handled) {
            if (inBox(BTN_EXIT, px, py)) s_exit_req = true;
            else if (inBox(BTN_PAUSE, px, py)) s_press = true;
            else if (!s_in_city_drive && !s_in_road_drive) {
                if (inBox(BTN_BACK, px, py)) s_back = true;
                else s_press = true; /* OK button or tap anywhere in menu confirms */
            }
        }
    }

    s_steer = steer;
    s_throttle = gas;
    s_brake = brk;
    return false;
}

int  takeClicks() { int c = s_clicks; s_clicks = 0; return c; }
bool takePress()  { bool p = s_press; s_press = false; return p; }
int  wantedLane() { return -1; }
int  batteryPercent() { return -1; }

void show() {
    if (!s_surf) return;
    int stride = 0;
    uint16_t *fb = (uint16_t *)papp_disp_lock(s_surf, &stride);
    if (!fb) return;
    if (stride == SCREEN_W) {
        memcpy(fb, s_frame, (size_t)SCREEN_W * SCREEN_H * sizeof(uint16_t));
    } else {
        for (int y = 0; y < SCREEN_H; y++)
            memcpy(fb + (size_t)y * stride, s_frame + (size_t)y * SCREEN_W, SCREEN_W * sizeof(uint16_t));
    }
    drawTouchOverlay(fb, stride);
    papp_disp_present(s_surf);
}

uint8_t *smallFrame() { return s_small; }

void showSmall(const uint32_t *colors, const Sprite *over, int overX, int overY) {
    if (!s_surf) return;
    uint16_t pal[256];
    for (int i = 0; i < 256; i++) pal[i] = C(colors[i]);

    int stride = 0;
    uint16_t *fb = (uint16_t *)papp_disp_lock(s_surf, &stride);
    if (!fb) return;

    /* Fast 32-bit paired palette blit (400px = 200 uint32_t writes/row!) */
    for (int y = 0; y < SCREEN_H; y++) {
        const uint8_t *src = s_small + (size_t)y * SCREEN_W;
        uint32_t *dst32 = (uint32_t *)(fb + (size_t)y * stride);
        for (int x = 0; x < SCREEN_W; x += 4) {
            uint32_t p0 = pal[src[x]],     p1 = pal[src[x + 1]];
            uint32_t p2 = pal[src[x + 2]], p3 = pal[src[x + 3]];
            dst32[x >> 1]       = p0 | (p1 << 16);
            dst32[(x >> 1) + 1] = p2 | (p3 << 16);
        }
    }
    if (over) {
        for (int j = 0; j < over->h; j++) {
            int dy = overY + j;
            if (dy < 0 || dy >= SCREEN_H) continue;
            const uint16_t *srow = over->px + (size_t)j * over->w;
            uint16_t *drow = fb + (size_t)dy * stride;
            for (int i = 0; i < over->w; i++) {
                int dx = overX + i;
                if (dx < 0 || dx >= SCREEN_W) continue;
                uint16_t px = srow[i];
                if (!over->keyed || px != SPRITE_KEY) drow[dx] = px;
            }
        }
    }
    drawTouchOverlay(fb, stride);
    papp_disp_present(s_surf);
}

void waitForDisplay() {}

}  // namespace board

Arduino_GFX *gfx = board::canvas;
