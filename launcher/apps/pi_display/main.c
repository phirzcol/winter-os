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
#include "elv_bridge.h"

PAPP_MANIFEST(.id = "tool.pi_display", .name = "Pi Display", .version = PAPP_APP_VERSION,
              .main_stack = 24576);

#define PTD_PORT     5910
#define PTD_DISC_PORT 5911
#define AUD_PORT     4712
#define PTD_MAGIC    "PTD1"
#define PTF_MAGIC    0x31465450u /* "PTF1" (Hardware JPEG) */
#define PTF3_MAGIC   0x33465450u /* "PTF3" (ELV1-Live IPPP Delta Video) */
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
static bool           s_pan_mode = false;
static volatile bool  s_aud_stop = false;
static volatile bool  s_aud_running = false;
static volatile bool  s_aud_mono = false;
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

/* Fast integer full-range BT.601 YUV420p -> RGB565 fallback (for S31 / launchers without PPA YUV blit) */
static void yuv420_to_rgb565_sw(const uint8_t *y_p, const uint8_t *u_p, const uint8_t *v_p,
                                int fw, int fh, uint16_t *fb, int stride, int sw, int sh)
{
    int dx = (sw > fw) ? (sw - fw) / 2 : 0;
    int dy = (sh > fh) ? (sh - fh) / 2 : 0;
    int cw = fw < sw ? fw : sw;
    int ch = fh < sh ? fh : sh;
    int uvw = fw >> 1;
    for (int y = 0; y < ch; y++) {
        const uint8_t *yr = y_p + (size_t)y * (size_t)fw;
        const uint8_t *ur = u_p + (size_t)(y >> 1) * (size_t)uvw;
        const uint8_t *vr = v_p + (size_t)(y >> 1) * (size_t)uvw;
        uint16_t *dst = fb + (size_t)(dy + y) * (size_t)stride + dx;
        for (int x = 0; x < cw; x++) {
            int Y = yr[x];
            int U = ur[x >> 1] - 128;
            int V = vr[x >> 1] - 128;
            int r = Y + ((359 * V) >> 8);
            int g = Y - ((88 * U + 183 * V) >> 8);
            int b = Y + ((454 * U) >> 8);
            if ((unsigned)r > 255u) r = r < 0 ? 0 : 255;
            if ((unsigned)g > 255u) g = g < 0 ? 0 : 255;
            if ((unsigned)b > 255u) b = b < 0 ? 0 : 255;
            dst[x] = PAPP_RGB565(r, g, b);
        }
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

    /* Auto-detect "PTAM" 16 kHz Mono header from PC Suite (32 KB/s) vs raw 16 kHz Stereo from Pi3B */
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
    if (!as) { net->close(sk); return 0; }

    s_aud_mono = is_mono;
    s_aud_running = true;
    while (!s_aud_stop && !papp_exit_requested()) {
        int n = net->recv(sk, buf + carry, sizeof(buf) - carry, 250);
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
    s_aud_mono = false;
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

typedef struct {
    char name[32];
    char ip[48];
    char label[40];
} ptd_peer_t;

static ptd_peer_t s_peers[4];
static int        s_peer_cnt = 0;

/* ── Host Discovery (UDP :5911 multi-host picker -> Cluster -> vnc.cfg -> 10.42.0.1) ── */
static bool discover_udp_beacon(const papp_if_net_t *net)
{
    if (!net || !net->socket || !net->bind || !net->recvfrom) return false;
    s_peer_cnt = 0;
    int err = 0;
    papp_sock_t *udp = net->socket(PAPP_SOCK_UDP, &err);
    if (!udp) return false;
    if (net->bind(udp, PTD_DISC_PORT) == PAPP_E_OK) {
        int64_t t_end = papp_time_us() + 1400000LL;
        while (papp_time_us() < t_end && s_peer_cnt < 4 && !papp_exit_requested()) {
            char buf[180];
            papp_addr_t from = {0};
            int n = net->recvfrom(udp, buf, sizeof(buf) - 1, &from, 350);
            if (n <= 12) continue;
            buf[n] = '\0';
            /* Format: PTD_BEACON|<Machine>|<IP>|<Port>|<Label> */
            if (strncmp(buf, "PTD_BEACON|", 11) != 0) continue;
            char *nm = buf + 11;
            char *p1 = strchr(nm, '|');
            if (!p1) continue;
            *p1 = '\0';
            char *ip = p1 + 1;
            char *p2 = strchr(ip, '|');
            char *lbl = "";
            if (p2) {
                *p2 = '\0';
                char *p3 = strchr(p2 + 1, '|');
                if (p3) lbl = p3 + 1;
            }
            if (!ip[0]) continue;
            bool dup = false;
            for (int i = 0; i < s_peer_cnt; i++) {
                if (strcmp(s_peers[i].ip, ip) == 0) { dup = true; break; }
            }
            if (!dup) {
                snprintf(s_peers[s_peer_cnt].name, sizeof(s_peers[s_peer_cnt].name), "%.31s", nm);
                snprintf(s_peers[s_peer_cnt].ip, sizeof(s_peers[s_peer_cnt].ip), "%.47s", ip);
                snprintf(s_peers[s_peer_cnt].label, sizeof(s_peers[s_peer_cnt].label), "%.39s", lbl);
                s_peer_cnt++;
            }
        }
    }
    net->close(udp);
    if (s_peer_cnt > 0) {
        snprintf(s_host, sizeof(s_host), "%.63s", s_peers[0].ip);
        papp_log("pi_display: found %d LAN ELV1 host(s), default=%s", s_peer_cnt, s_host);
        return true;
    }
    return false;
}

static void pick_discovered_host(papp_surface_t *surf, int sw, int sh)
{
    if (s_peer_cnt <= 1) return;
    /* Multiple ELV1 hosts on LAN (e.g. Windows PC + Linux Laptop + Pi3B): let user tap one! */
    for (;;) {
        if (papp_exit_requested()) return;
        int stride = 0;
        uint16_t *fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (fb) {
            draw_rect(fb, stride, sw, sh, 0, 0, sw, sh, PAPP_RGB565(12, 16, 26));
            draw_text(fb, stride, sw, sh, 40, 28, "SELECT ELV1-LIVE SERVER", PAPP_RGB565(110, 224, 255), 2);
            for (int i = 0; i < s_peer_cnt; i++) {
                int by = 84 + i * 74;
                draw_rect(fb, stride, sw, sh, 40, by, sw - 80, 60, PAPP_RGB565(26, 44, 68));
                char line[128];
                snprintf(line, sizeof(line), "%d. %.24s  %.24s  [%.20s]", i + 1, s_peers[i].name, s_peers[i].ip, s_peers[i].label);
                draw_text(fb, stride, sw, sh, 58, by + 22, line, PAPP_RGB565(255, 255, 255), 2);
            }
            papp_disp_present(surf);
        }
        papp_touch_point_t tp;
        if (papp_disp_touch(surf, &tp, 1) > 0) {
            for (int i = 0; i < s_peer_cnt; i++) {
                int by = 84 + i * 74;
                if (tp.y >= by && tp.y < by + 60) {
                    snprintf(s_host, sizeof(s_host), "%.63s", s_peers[i].ip);
                    return;
                }
            }
        }
        papp_delay_ms(30);
    }
}

static void discover_host(const papp_if_net_t *net)
{
    if (discover_udp_beacon(net)) return;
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
    const papp_if_net_t *net = papp_net();
    const papp_if_codc_t *codc = papp_codc();
    if (!net) return 1;

    if (argc > 1 && argv[1] && argv[1][0]) {
        snprintf(s_host, sizeof(s_host), "%s", argv[1]);
    } else {
        discover_host(net);
    }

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

    if (s_peer_cnt > 1) pick_discovered_host(surf, sw, sh);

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
    hi.flags = 0x01;  /* Bit 0: advertise PTF3 ELV1-Live IPPP delta decoder support! */
    if (!sock_send_all(net, sk, &hi, sizeof(hi))) {
        net->close(sk);
        papp_free(jbuf);
        papp_disp_surface_destroy(surf);
        return 1;
    }

    papp_log("pi_display: connected to %s:%d (%dx%d Q%u)", s_host, PTD_PORT, sw, sh, s_quality);
    start_audio();

    int mx = sw / 2, my = sh / 2;
    int pan_prev_x = -1, pan_prev_y = -1;
    bool mouse_seen = false;
    bool touch_was_down = false;
    uint8_t prev_mbtn = 0;
    int64_t fps_t0 = papp_time_us();
    uint32_t fps_frames = 0, cur_fps = 0, last_kb = 0, last_dec_ms = 0;
    bool quit = false;

    while (!quit && !papp_exit_requested()) {
        /* 1. Pump touch input (1 finger = click/drag, 2 fingers = smooth PAN viewport!) */
        papp_touch_point_t tp[2];
        int nt = papp_disp_touch(surf, tp, 2);
        if (nt >= 2) {
            int cx = ((int)tp[0].x + (int)tp[1].x) / 2;
            int cy = ((int)tp[0].y + (int)tp[1].y) / 2;
            if (pan_prev_x >= 0) {
                int16_t pdx = (int16_t)((pan_prev_x - cx) * 2);
                int16_t pdy = (int16_t)((pan_prev_y - cy) * 2);
                if (pdx || pdy) send_ev(net, sk, 8, 0, (uint16_t)pdx, (uint32_t)(uint16_t)pdy);
            }
            pan_prev_x = cx;
            pan_prev_y = cy;
            touch_was_down = false;
        } else if (nt == 1) {
            pan_prev_x = -1; pan_prev_y = -1;
            int tx = tp[0].x, ty = tp[0].y;
            if (!touch_was_down && s_hud_on && ty < 36 && tx >= sw - 380) {
                /* Top-right HUD tap zones: [STATS/HIDE] [MON] [FIT/PAN] [Q/A] [EXIT] */
                if (tx >= sw - 54) {
                    quit = true;
                } else if (tx >= sw - 102) {
                    /* Toggle FIT <-> PAN 1:1 */
                    s_pan_mode = !s_pan_mode;
                    send_ev(net, sk, 7, 0, 0, 0);
                } else if (tx >= sw - 150) {
                    /* Cycle Monitor 1/2/... on PC! */
                    send_ev(net, sk, 6, 0, 0, 0);
                } else if (tx >= sw - 202) {
                    /* Cycle quality: 65 -> 78 -> 88 */
                    s_quality = (s_quality < 70) ? 78 : (s_quality < 84 ? 88 : 65);
                    send_ev(net, sk, 3, s_quality, s_max_fps, 0);
                } else if (tx >= sw - 252) {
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
        } else {
            pan_prev_x = -1; pan_prev_y = -1;
            if (touch_was_down) {
                touch_was_down = false;
                send_ev(net, sk, 1, 0x00, (uint16_t)mx, (uint32_t)my);
            }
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
                if (dn && iev.code == 0x41) { /* F8: cycle monitor */
                    send_ev(net, sk, 6, 0, 0, 0);
                    continue;
                }
                if (dn && iev.code == 0x42) { /* F9: toggle FIT <-> PAN 1:1 */
                    s_pan_mode = !s_pan_mode;
                    send_ev(net, sk, 7, 0, 0, 0);
                    continue;
                }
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

        /* 4. Receive next frame (PTF1 Hardware-JPEG or PTF3 ELV1-Live Delta) */
        ptf_hdr_t hdr = {0};
        int rr = sock_recv_exact(net, sk, &hdr, sizeof(hdr), 15);
        if (rr == PAPP_E_TIMEOUT) continue;
        bool is_elv1 = (hdr.magic == PTF3_MAGIC);
        bool is_jpeg = (hdr.magic == PTF_MAGIC);
        if (rr != PAPP_E_OK || (!is_jpeg && !is_elv1) || hdr.jpeg_len == 0 || hdr.jpeg_len > MAX_JPEG_LEN) {
            papp_log("pi_display: stream ended (rr=%d magic=0x%08lx len=%lu)",
                     rr, (unsigned long)hdr.magic, (unsigned long)hdr.jpeg_len);
            break;
        }
        if (sock_recv_exact(net, sk, jbuf, hdr.jpeg_len, 1500) != PAPP_E_OK) break;

        /* 5. Decode into display framebuffer (ELV1-Live -> Hardware PPA YUV420 blit, or HW-JPEG zero-copy) */
        int stride = 0;
        uint16_t *fb = (uint16_t *)papp_disp_lock(surf, &stride);
        if (!fb) continue;

        int64_t t0 = papp_time_us();
        int dec_ok = -1;
        if (is_elv1) {
            const uint8_t *yp = NULL, *up = NULL, *vp = NULL;
            if (elv_live_init((int)hdr.w, (int)hdr.h) &&
                elv_live_decode(jbuf, hdr.jpeg_len, &yp, &up, &vp)) {
                /* Hardware PPA YUV420 -> RGB565 + hardware scaling (zero CPU color conversion on ESP32-P4!) */
                uint16_t sx = 256, sy = 256;
                int dx = 0, dy = 0;
                if ((int)hdr.w <= sw && (int)hdr.h <= sh) {
                    /* Exact 1:1 if nearly full screen, else hardware upscale in 1/16 PPA steps */
                    if ((int)hdr.w * 10 < sw * 9 || (int)hdr.h * 10 < sh * 9) {
                        int s_x = ((sw * 256) / (int)hdr.w) & ~15;
                        int s_y = ((sh * 256) / (int)hdr.h) & ~15;
                        int sc = s_x < s_y ? s_x : s_y;
                        if (sc < 256) sc = 256;
                        sx = sy = (uint16_t)sc;
                    }
                    int dw_px = ((int)hdr.w * (int)sx) >> 8;
                    int dh_px = ((int)hdr.h * (int)sy) >> 8;
                    if (dw_px > sw) { sx = 256; dw_px = (int)hdr.w; }
                    if (dh_px > sh) { sy = 256; dh_px = (int)hdr.h; }
                    dx = (sw - dw_px) / 2;
                    dy = (sh - dh_px) / 2;
                    papp_yuv_t yuv = {
                        .y = yp, .u = up, .v = vp,
                        .w = hdr.w, .h = hdr.h,
                        .stride_y = hdr.w, .stride_uv = (uint16_t)(hdr.w >> 1),
                        .dx = (int16_t)dx, .dy = (int16_t)dy,
                        .scale_x = sx, .scale_y = sy,
                        .flags = PAPP_YUV_FULL_RANGE,
                    };
                    dec_ok = papp_disp_blit_yuv(surf, &yuv);
                }
                if (dec_ok != PAPP_E_OK) {
                    yuv420_to_rgb565_sw(yp, up, vp, (int)hdr.w, (int)hdr.h, fb, stride, sw, sh);
                    dec_ok = PAPP_E_OK;
                }
            }
        } else {
            uint16_t dw = 0, dh = 0;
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
                int bx = sw - 380;
                draw_rect(fb, stride, sw, sh, bx, 4, 376, 26, PAPP_RGB565(18, 24, 38));
                char hud[56];
                snprintf(hud, sizeof(hud), "%s %2luF %2luK %lums %s",
                         is_elv1 ? "ELV1" : "JPG",
                         (unsigned long)cur_fps, (unsigned long)last_kb, (unsigned long)last_dec_ms,
                         s_aud_running ? (s_aud_mono ? "AM" : "AS") : "A-");
                draw_text(fb, stride, sw, sh, bx + 6, 11, hud,
                          is_elv1 ? PAPP_RGB565(170, 255, 160) : PAPP_RGB565(130, 235, 255), 1);
                draw_rect(fb, stride, sw, sh, sw - 148, 6, 44, 22, PAPP_RGB565(46, 98, 148));
                draw_text(fb, stride, sw, sh, sw - 138, 13, "MON", PAPP_RGB565(255, 255, 255), 1);
                draw_rect(fb, stride, sw, sh, sw - 100, 6, 44, 22,
                          s_pan_mode ? PAPP_RGB565(138, 84, 180) : PAPP_RGB565(46, 118, 108));
                draw_text(fb, stride, sw, sh, sw - 90, 13, s_pan_mode ? "PAN" : "FIT", PAPP_RGB565(255, 255, 255), 1);
                draw_rect(fb, stride, sw, sh, sw - 52, 6, 46, 22, PAPP_RGB565(180, 45, 55));
                draw_text(fb, stride, sw, sh, sw - 42, 13, "EXIT", PAPP_RGB565(255, 255, 255), 1);
            }
            papp_disp_present(surf);
        }
    }

    stop_audio();
    elv_live_free();
    net->close(sk);
    papp_free(jbuf);
    papp_disp_surface_destroy(surf);
    return 0;
}
