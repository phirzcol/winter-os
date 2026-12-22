/*
 * Pi Turbo Display — High-FPS Hardware-JPEG Wired Display + Audio + Touch/HID PAPP2
 *
 * Connects to pi3b-turbo-display (:5910) + PulseAudio (:4712) over USB-NCM (10.42.0.1)
 * or LAN, decodes 1024x600 / 1280x720 YUV 4:2:2 JPEGs with ZERO-COPY directly into the
 * display surface using the ESP32-P4 hardware JPEG engine (PAPP_IF_CODC), and forwards
 * Touch, USB Mouse, and USB Keyboard events back to X11 via XTest.
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "papp/papp.h"
#include "papp/img.h"

PAPP_MANIFEST(.id = "tool.pi_display", .name = "Pi Display", .version = PAPP_APP_VERSION,
              .main_stack = 24576);

#define PTD_PORT     5910
#define AUD_PORT     4712
#define PTD_MAGIC    "PTD1"
#define PTF_MAGIC    0x31465450u /* "PTF1" */
#define MAX_JPEG_LEN (320u * 1024u)

typedef struct __attribute__((packed)) {
    char     magic[4];
    uint16_t width;
    uint16_t height;
    uint8_t  quality;
    uint8_t  max_fps;
    uint8_t  subsample;
    uint8_t  flags;
    uint32_t reserved;
} ptd_hello_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t w;
    uint16_t h;
    uint32_t jpeg_len;
} ptf_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  type; /* 1=ptr, 2=key, 3=cfg, 4=refresh, 5=ping */
    uint8_t  a;
    uint16_t b;
    uint32_t c;
} ptd_ev_t;

static char           s_host[64] = "10.42.0.1";
static uint8_t        s_quality = 78;
static uint8_t        s_max_fps = 40;
static bool           s_audio_en = true;
static bool           s_hud_on = true;
static volatile bool  s_aud_stop = false;
static volatile bool  s_aud_running = false;
static papp_thread_t *s_aud_thread = NULL;

/* ── Tiny 5x7 ASCII font for zero-overhead HUD ──────────────────────────── */
static const uint8_t s_font5x7[][5] = {
    [' '] = {0x00,0x00,0x00,0x00,0x00}, ['!'] = {0x00,0x00,0x5F,0x00,0x00},
    ['-'] = {0x08,0x08,0x08,0x08,0x08}, ['.'] = {0x00,0x60,0x60,0x00,0x00},
    ['/'] = {0x20,0x10,0x08,0x04,0x02}, [':'] = {0x00,0x36,0x36,0x00,0x00},
    ['['] = {0x00,0x7F,0x41,0x41,0x00}, [']'] = {0x00,0x41,0x41,0x7F,0x00},
    ['|'] = {0x00,0x00,0x7F,0x00,0x00},
    ['0'] = {0x3E,0x51,0x49,0x45,0x3E}, ['1'] = {0x00,0x42,0x7F,0x40,0x00},
    ['2'] = {0x42,0x61,0x51,0x49,0x46}, ['3'] = {0x21,0x41,0x45,0x4B,0x31},
    ['4'] = {0x18,0x14,0x12,0x7F,0x10}, ['5'] = {0x27,0x45,0x45,0x45,0x39},
    ['6'] = {0x3C,0x4A,0x49,0x49,0x30}, ['7'] = {0x01,0x71,0x09,0x05,0x03},
    ['8'] = {0x36,0x49,0x49,0x49,0x36}, ['9'] = {0x06,0x49,0x49,0x29,0x1E},
    ['A'] = {0x7E,0x11,0x11,0x11,0x7E}, ['B'] = {0x7F,0x49,0x49,0x49,0x36},
    ['C'] = {0x3E,0x41,0x41,0x41,0x22}, ['D'] = {0x7F,0x41,0x41,0x22,0x1C},
    ['E'] = {0x7F,0x49,0x49,0x49,0x41}, ['F'] = {0x7F,0x09,0x09,0x09,0x01},
    ['G'] = {0x3E,0x41,0x49,0x49,0x7A}, ['H'] = {0x7F,0x08,0x08,0x08,0x7F},
    ['I'] = {0x00,0x41,0x7F,0x41,0x00}, ['J'] = {0x20,0x40,0x41,0x3F,0x01},
    ['K'] = {0x7F,0x08,0x14,0x22,0x41}, ['L'] = {0x7F,0x40,0x40,0x40,0x40},
    ['M'] = {0x7F,0x02,0x0C,0x02,0x7F}, ['N'] = {0x7F,0x04,0x08,0x10,0x7F},
    ['O'] = {0x3E,0x41,0x41,0x41,0x3E}, ['P'] = {0x7F,0x09,0x09,0x09,0x06},
    ['Q'] = {0x3E,0x41,0x51,0x21,0x5E}, ['R'] = {0x7F,0x09,0x19,0x29,0x46},
    ['S'] = {0x46,0x49,0x49,0x49,0x31}, ['T'] = {0x01,0x01,0x7F,0x01,0x01},
    ['U'] = {0x3F,0x40,0x40,0x40,0x3F}, ['V'] = {0x1F,0x20,0x40,0x20,0x1F},
    ['W'] = {0x3F,0x40,0x38,0x40,0x3F}, ['X'] = {0x63,0x14,0x08,0x14,0x63},
    ['Y'] = {0x07,0x08,0x70,0x08,0x07}, ['Z'] = {0x61,0x51,0x49,0x45,0x43},
};

static void draw_rect(uint16_t *fb, int stride, int sw, int sh, int x, int y, int w, int h, uint16_t col)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    for (int r = 0; r < h; r++) {
        uint16_t *p = fb + (size_t)(y + r) * (size_t)stride + x;
        for (int c = 0; c < w; c++) p[c] = col;
    }
}

static void draw_text(uint16_t *fb, int stride, int sw, int sh, int x, int y, const char *s, uint16_t col, int scale)
{
    while (*s) {
        unsigned ch = (unsigned char)toupper((unsigned char)*s++);
        if (ch < sizeof(s_font5x7) / sizeof(s_font5x7[0])) {
            for (int col_i = 0; col_i < 5; col_i++) {
                uint8_t bits = s_font5x7[ch][col_i];
                for (int row_i = 0; row_i < 7; row_i++) {
                    if (bits & (1u << row_i)) {
                        draw_rect(fb, stride, sw, sh, x + col_i * scale, y + row_i * scale, scale, scale, col);
                    }
                }
            }
        }
        x += 6 * scale;
    }
}

static void draw_cursor(uint16_t *fb, int stride, int sw, int sh, int mx, int my)
{
    uint16_t white = PAPP_RGB565(255, 255, 255);
    uint16_t black = PAPP_RGB565(0, 0, 0);
    for (int i = 0; i < 11; i++) {
        draw_rect(fb, stride, sw, sh, mx, my + i, (i < 8 ? i + 1 : 11 - i), 1, white);
        draw_rect(fb, stride, sw, sh, mx, my + i, 1, 1, black);
    }
}

/* ── PulseAudio TCP 16 kHz Stereo Stream (:4712) ────────────────────────── */
static int audio_rx_thread(void *arg)
{
    (void)arg;
    const papp_if_net_t *net = papp_net();
    if (!net) return 0;

    papp_addr_t addr = {0};
    if (net->resolve(s_host, &addr, 3000) != PAPP_E_OK) return 0;
    addr.port = AUD_PORT;

    int err = 0;
    papp_sock_t *sk = net->socket(PAPP_SOCK_TCP, &err);
    if (!sk) return 0;
    if (net->connect(sk, &addr, 2000) != PAPP_E_OK) {
        net->close(sk);
        return 0;
    }

    papp_audio_cfg_t acfg = {
        .rate = 16000,
        .channels = 2,
        .format = PAPP_AUDIO_S16,
        .latency_ms = 120,
    };
    papp_audio_stream_t *as = papp_audio_open(&acfg);
    if (!as) { net->close(sk); return 0; }

    s_aud_running = true;
    uint8_t buf[2048];
    size_t carry = 0;
    while (!s_aud_stop && !papp_exit_requested()) {
        int n = net->recv(sk, buf + carry, sizeof(buf) - carry, 250);
        if (n == PAPP_E_TIMEOUT) continue;
        if (n <= 0) break;
        size_t tot = carry + (size_t)n;
        size_t frames = tot / 4u;
        if (frames > 0) {
            (void)papp_audio_write(as, buf, frames, 150);
            size_t rem = tot - frames * 4u;
            if (rem > 0) memmove(buf, buf + frames * 4u, rem);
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

static void start_audio(void)
{
    if (s_aud_thread || !s_audio_en) return;
    s_aud_stop = false;
    papp_thread_cfg_t cfg = { .name = "ptd_aud", .stack_size = 8192, .prio = PAPP_PRIO_HIGH, .core = -1 };
    s_aud_thread = papp_thread_create(audio_rx_thread, NULL, &cfg);
}

static void stop_audio(void)
{
    s_aud_stop = true;
    if (s_aud_thread) {
        papp_thread_join(s_aud_thread, 1500, NULL);
        s_aud_thread = NULL;
    }
    s_aud_running = false;
}

/* ── Host Discovery (Cluster -> vnc.cfg -> 10.42.0.1) ───────────────────── */
static void discover_host(void)
{
    const papp_if_clst_t *cl = papp_clst();
    if (cl && cl->peer_count && cl->get_peer) {
        int n = cl->peer_count();
        for (int i = 0; i < n; i++) {
            papp_cluster_node_t nd = {0};
            if (cl->get_peer(i, &nd) == 0 && strstr(nd.name, "Pi3B")) {
                uint32_t ip = nd.ip_be;
                snprintf(s_host, sizeof(s_host), "%u.%u.%u.%u",
                         (unsigned)(ip & 0xFFu), (unsigned)((ip >> 8) & 0xFFu),
                         (unsigned)((ip >> 16) & 0xFFu), (unsigned)((ip >> 24) & 0xFFu));
                return;
            }
        }
    }
    FILE *f = fopen("/sd/config/vnc.cfg", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "host=", 5) == 0) {
                line[strcspn(line, "\r\n")] = 0;
                if (line[5]) snprintf(s_host, sizeof(s_host), "%.63s", line + 5);
                break;
            }
        }
        fclose(f);
    }
}

/* ── HID Usage -> X11 KeySym ────────────────────────────────────────────── */
static uint32_t hid_to_keysym(uint16_t usage, uint16_t mods)
{
    bool shift = (mods & (PAPP_MOD_LSHIFT | PAPP_MOD_RSHIFT)) != 0;
    if (usage >= 0x04 && usage <= 0x1D) {
        char c = (char)('a' + (usage - 0x04));
        return shift ? (uint32_t)(c - 32) : (uint32_t)c;
    }
    static const char num_lo[] = "1234567890";
    static const char num_hi[] = "!@#$%^&*()";
    if (usage >= 0x1E && usage <= 0x27)
        return (uint32_t)(shift ? num_hi[usage - 0x1E] : num_lo[usage - 0x1E]);
    switch (usage) {
    case 0x28: return 0xFF0D; /* Return */
    case 0x29: return 0xFF1B; /* Escape */
    case 0x2A: return 0xFF08; /* BackSpace */
    case 0x2B: return 0xFF09; /* Tab */
    case 0x2C: return ' ';
    case 0x2D: return shift ? '_' : '-';
    case 0x2E: return shift ? '+' : '=';
    case 0x2F: return shift ? '{' : '[';
    case 0x30: return shift ? '}' : ']';
    case 0x31: return shift ? '|' : '\\';
    case 0x33: return shift ? ':' : ';';
    case 0x34: return shift ? '"' : '\'';
    case 0x35: return shift ? '~' : '`';
    case 0x36: return shift ? '<' : ',';
    case 0x37: return shift ? '>' : '.';
    case 0x38: return shift ? '?' : '/';
    case 0x4A: return 0xFF50; /* Home */
    case 0x4B: return 0xFF55; /* Page_Up */
    case 0x4C: return 0xFFFF; /* Delete */
    case 0x4D: return 0xFF57; /* End */
    case 0x4E: return 0xFF56; /* Page_Down */
    case 0x4F: return 0xFF53; /* Right */
    case 0x50: return 0xFF51; /* Left */
    case 0x51: return 0xFF54; /* Down */
    case 0x52: return 0xFF52; /* Up */
    case 0xE0: return 0xFFE3; /* Control_L */
    case 0xE1: return 0xFFE1; /* Shift_L */
    case 0xE2: return 0xFFE9; /* Alt_L */
    case 0xE4: return 0xFFE4; /* Control_R */
    case 0xE5: return 0xFFE2; /* Shift_R */
    default:   return 0;
    }
}

static bool sock_send_all(const papp_if_net_t *net, papp_sock_t *sk, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0 && !papp_exit_requested()) {
        int n = net->send(sk, p, len, 1000);
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return len == 0;
}

static int sock_recv_exact(const papp_if_net_t *net, papp_sock_t *sk, void *buf, size_t len, uint32_t first_to_ms)
{
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while (got < len && !papp_exit_requested()) {
        int n = net->recv(sk, p + got, len - got, got == 0 ? first_to_ms : 1500);
        if (n == PAPP_E_TIMEOUT) {
            if (got == 0) return PAPP_E_TIMEOUT;
            return PAPP_E_RESET;
        }
        if (n <= 0) return n ? n : PAPP_E_RESET;
        got += (size_t)n;
    }
    return (got == len) ? PAPP_E_OK : PAPP_E_EXIT;
}

static void send_ev(const papp_if_net_t *net, papp_sock_t *sk, uint8_t type, uint8_t a, uint16_t b, uint32_t c)
{
    ptd_ev_t ev = { .type = type, .a = a, .b = b, .c = c };
    (void)sock_send_all(net, sk, &ev, sizeof(ev));
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1] && argv[1][0]) {
        snprintf(s_host, sizeof(s_host), "%s", argv[1]);
    } else {
        discover_host();
    }

    const papp_if_net_t *net = papp_net();
    const papp_if_codc_t *codc = papp_codc();
    if (!net) return 1;

    papp_disp_info_t di = {0};
    if (!papp_disp_info(&di) || !di.width || !di.height) return 1;

    /* Align surface to 16x8 for 100% zero-copy P4 HW JPEG direct decode */
    int sw = (int)(di.width & ~15u);
    int sh = (int)(di.height & ~7u);

    papp_surface_cfg_t scfg = {
        .width = (uint16_t)sw,
        .height = (uint16_t)sh,
        .format = PAPP_PIXFMT_RGB565,
        .scale = PAPP_SCALE_STRETCH,
        .buffers = 2,
    };
    papp_surface_t *surf = papp_disp_surface_create(&scfg);
    if (!surf) return 1;

    uint8_t *jbuf = (uint8_t *)papp_alloc(MAX_JPEG_LEN, PAPP_MEM_LARGE, 64);
    if (!jbuf) { papp_disp_surface_destroy(surf); return 1; }

    /* Splash status while connecting */
    {
        int stride = 0;
        uint16_t *fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (fb) {
            draw_rect(fb, stride, sw, sh, 0, 0, sw, sh, PAPP_RGB565(12, 16, 26));
            char msg[128];
            snprintf(msg, sizeof(msg), "CONNECTING TO PI TURBO DISPLAY %.48s:%d ...", s_host, PTD_PORT);
            draw_text(fb, stride, sw, sh, 40, sh / 2 - 10, msg, PAPP_RGB565(90, 220, 255), 2);
            papp_disp_present(surf);
        }
    }

    papp_addr_t addr = {0};
    if (net->resolve(s_host, &addr, 4000) != PAPP_E_OK) {
        papp_log("pi_display: resolve %s failed", s_host);
        papp_free(jbuf);
        papp_disp_surface_destroy(surf);
        return 1;
    }
    addr.port = PTD_PORT;

    int err = 0;
    papp_sock_t *sk = net->socket(PAPP_SOCK_TCP, &err);
    if (!sk) { papp_free(jbuf); papp_disp_surface_destroy(surf); return 1; }
    net->set_opt(sk, PAPP_SO_NODELAY, 1);

    if (net->connect(sk, &addr, 4000) != PAPP_E_OK) {
        papp_log("pi_display: connect %s:%d failed", s_host, PTD_PORT);
        net->close(sk);
        papp_free(jbuf);
        papp_disp_surface_destroy(surf);
        return 1;
    }

    ptd_hello_t hi = {0};
    memcpy(hi.magic, PTD_MAGIC, 4);
    hi.width = (uint16_t)sw;
    hi.height = (uint16_t)sh;
    hi.quality = s_quality;
    hi.max_fps = s_max_fps;
    hi.subsample = 0; /* 4:2:2 -> zero-copy P4 HW JPEG direct decode */
    if (!sock_send_all(net, sk, &hi, sizeof(hi))) {
        net->close(sk);
        papp_free(jbuf);
        papp_disp_surface_destroy(surf);
        return 1;
    }

    papp_log("pi_display: connected to %s:%d (%dx%d Q%u)", s_host, PTD_PORT, sw, sh, s_quality);
    start_audio();

    int mx = sw / 2, my = sh / 2;
    bool mouse_seen = false;
    bool touch_was_down = false;
    uint8_t prev_mbtn = 0;
    int64_t fps_t0 = papp_time_us();
    uint32_t fps_frames = 0, cur_fps = 0, last_kb = 0, last_dec_ms = 0;
    bool quit = false;

    while (!quit && !papp_exit_requested()) {
        /* 1. Pump touch input */
        papp_touch_point_t tp[2];
        int nt = papp_disp_touch(surf, tp, 2);
        if (nt > 0) {
            int tx = tp[0].x, ty = tp[0].y;
            if (!touch_was_down && s_hud_on && ty < 36 && tx >= sw - 260) {
                /* Top-right HUD tap zones */
                if (tx >= sw - 54) {
                    quit = true;
                } else if (tx >= sw - 110) {
                    /* Cycle quality: 65 -> 78 -> 88 */
                    s_quality = (s_quality < 70) ? 78 : (s_quality < 84 ? 88 : 65);
                    send_ev(net, sk, 3, s_quality, s_max_fps, 0);
                } else if (tx >= sw - 168) {
                    s_audio_en = !s_audio_en;
                    if (s_audio_en) start_audio(); else stop_audio();
                    send_ev(net, sk, 4, 0, 0, 0);
                } else {
                    s_hud_on = false;
                    send_ev(net, sk, 4, 0, 0, 0);
                }
                touch_was_down = true;
            } else {
                if (!touch_was_down && !s_hud_on && ty < 28 && tx >= sw - 48) {
                    s_hud_on = true;
                    send_ev(net, sk, 4, 0, 0, 0);
                } else {
                    mx = tx; my = ty;
                    send_ev(net, sk, 1, 0x01, (uint16_t)tx, (uint32_t)ty);
                }
                touch_was_down = true;
            }
        } else if (touch_was_down) {
            touch_was_down = false;
            send_ev(net, sk, 1, 0x00, (uint16_t)mx, (uint32_t)my);
        }

        /* 2. Pump USB mouse */
        papp_mouse_t m = {0};
        if (papp_input_mouse(&m)) {
            mouse_seen = true;
            mx += m.dx; my += m.dy;
            if (mx < 0) mx = 0;
            if (mx >= sw) mx = sw - 1;
            if (my < 0) my = 0;
            if (my >= sh) my = sh - 1;
            uint8_t mb = 0;
            if (m.buttons & PAPP_MOUSE_LEFT)   mb |= 0x01;
            if (m.buttons & PAPP_MOUSE_RIGHT)  mb |= 0x02;
            if (m.buttons & PAPP_MOUSE_MIDDLE) mb |= 0x04;
            if (m.wheel > 0) mb |= 0x08;
            if (m.wheel < 0) mb |= 0x10;
            if (m.dx || m.dy || mb != prev_mbtn || m.wheel) {
                prev_mbtn = mb & 0x07;
                send_ev(net, sk, 1, mb, (uint16_t)mx, (uint32_t)my);
            }
        }

        /* 3. Pump USB keyboard */
        papp_input_event_t iev;
        while (papp_input_poll_event(&iev)) {
            if (iev.type == PAPP_EV_KEY_DOWN || iev.type == PAPP_EV_KEY_UP) {
                bool dn = (iev.type == PAPP_EV_KEY_DOWN);
                if (dn && iev.code == 0x43) { /* F10: quality */
                    s_quality = (s_quality < 70) ? 78 : (s_quality < 84 ? 88 : 65);
                    send_ev(net, sk, 3, s_quality, s_max_fps, 0);
                    continue;
                }
                if (dn && iev.code == 0x44) { /* F11: audio */
                    s_audio_en = !s_audio_en;
                    if (s_audio_en) start_audio(); else stop_audio();
                    continue;
                }
                if (dn && iev.code == 0x45) { /* F12: HUD */
                    s_hud_on = !s_hud_on;
                    send_ev(net, sk, 4, 0, 0, 0);
                    continue;
                }
                uint32_t ks = hid_to_keysym(iev.code, papp_input_modifiers());
                if (ks) send_ev(net, sk, 2, dn ? 1 : 0, 0, ks);
            }
        }

        /* 4. Receive next JPEG frame (short 15 ms timeout so input stays snappy when idle) */
        ptf_hdr_t hdr = {0};
        int rr = sock_recv_exact(net, sk, &hdr, sizeof(hdr), 15);
        if (rr == PAPP_E_TIMEOUT) continue;
        if (rr != PAPP_E_OK || hdr.magic != PTF_MAGIC || hdr.jpeg_len == 0 || hdr.jpeg_len > MAX_JPEG_LEN) {
            papp_log("pi_display: stream ended (rr=%d len=%lu)", rr, (unsigned long)hdr.jpeg_len);
            break;
        }
        if (sock_recv_exact(net, sk, jbuf, hdr.jpeg_len, 1500) != PAPP_E_OK) break;

        /* 5. Zero-copy Hardware JPEG decode straight into display framebuffer! */
        int stride = 0;
        uint16_t *fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (!fb) continue;

        int64_t t0 = papp_time_us();
        uint16_t dw = 0, dh = 0;
        int dec_ok = -1;
        if (codc && codc->jpeg_decode) {
            dec_ok = codc->jpeg_decode(jbuf, hdr.jpeg_len, fb, stride,
                                       (size_t)stride * (size_t)sh * 2u, &dw, &dh);
        }
        if (dec_ok != PAPP_E_OK) {
            /* Software fallback (e.g. ESP32-S31) */
            uint16_t *swpx = NULL;
            int iw = 0, ih = 0, ist = 0;
            if (papp_img_decode(jbuf, hdr.jpeg_len, sw, sh, &swpx, &iw, &ih, &ist) == 0 && swpx) {
                int cw = iw < sw ? iw : sw;
                int ch = ih < sh ? ih : sh;
                for (int r = 0; r < ch; r++)
                    memcpy(fb + (size_t)r * (size_t)stride, swpx + (size_t)r * (size_t)ist, (size_t)cw * 2u);
                free(swpx);
                dec_ok = PAPP_E_OK;
            }
        }
        last_dec_ms = (uint32_t)((papp_time_us() - t0) / 1000LL);
        last_kb = (hdr.jpeg_len + 512u) / 1024u;

        if (dec_ok == PAPP_E_OK) {
            if (mouse_seen) draw_cursor(fb, stride, sw, sh, mx, my);

            fps_frames++;
            int64_t now = papp_time_us();
            if (now - fps_t0 >= 1000000LL) {
                cur_fps = (uint32_t)((fps_frames * 1000000LL) / (now - fps_t0));
                fps_frames = 0;
                fps_t0 = now;
            }

            if (s_hud_on) {
                int bx = sw - 260;
                draw_rect(fb, stride, sw, sh, bx, 4, 256, 26, PAPP_RGB565(18, 24, 38));
                char hud[48];
                snprintf(hud, sizeof(hud), "%2luFPS %2luK %lums Q%u %s",
                         (unsigned long)cur_fps, (unsigned long)last_kb, (unsigned long)last_dec_ms,
                         (unsigned)s_quality, s_aud_running ? "A+" : "A-");
                draw_text(fb, stride, sw, sh, bx + 6, 11, hud, PAPP_RGB565(130, 235, 255), 1);
                draw_rect(fb, stride, sw, sh, sw - 52, 6, 46, 22, PAPP_RGB565(180, 45, 55));
                draw_text(fb, stride, sw, sh, sw - 42, 13, "EXIT", PAPP_RGB565(255, 255, 255), 1);
            }
            papp_disp_present(surf);
        }
    }

    stop_audio();
    net->close(sk);
    papp_free(jbuf);
    papp_disp_surface_destroy(surf);
    return 0;
}
