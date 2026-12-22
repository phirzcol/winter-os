/*
 * Winter Cluster Chat Room — Native PAPP2 LVGL App
 *
 * Interactive multi-persona group chat across the whole Winter Cluster:
 *   - RG556-Brain (Qwen2.5-1.5B-Instruct)
 *   - Pi3B-Brain  (SmolLM2-360M-Instruct)
 *   - P4 AI-Box   (Pico #1 + Pico #3 + Winter-Headless via 20 MHz SPI2 + GPIO)
 *
 * Accessibility & Controls:
 *   - High-contrast dark slate UI with large 18-20px fonts
 *   - Color-blind safe: explicit text tags ([YOU], [NURO], [WINTER], [TESSA],
 *     [MUTE]), text node status ([RG556: OK/OFF]), clear checkmarks
 *   - Participant checkboxes, Save Chat / Load Chat / New Chat modals
 *   - Full Touch, On-Screen Keyboard, USB Keyboard, USB Mouse, and Gamepad support
 */

#include "papp/papp.h"
#include "lvgl.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PAPP_MANIFEST(
    .id = "tool.cluster_chat",
    .name = "Cluster Chat",
    .version = PAPP_APP_VERSION,
    .main_stack = 32768,
);

/* ── Palette (High-Contrast, Color-Blind Safe) ─────────────────────────── */
#define THEME_BG          lv_color_hex(0x0E1216)
#define THEME_BAR         lv_color_hex(0x182028)
#define THEME_PANEL       lv_color_hex(0x1C252E)
#define THEME_PANEL_HI    lv_color_hex(0x2A3642)
#define THEME_YOU_BG      lv_color_hex(0x162620)
#define THEME_ACCENT      lv_color_hex(0x00BAFF)
#define THEME_YOU_ACCENT  lv_color_hex(0x52F28A)
#define THEME_P4_ACCENT   lv_color_hex(0xFFD166)
#define THEME_TEXT        lv_color_hex(0xF2F6FA)
#define THEME_TEXT_DIM    lv_color_hex(0xA6B6C4)
#define THEME_BORDER      lv_color_hex(0x3B4C5C)
#define THEME_DANGER      lv_color_hex(0xB83232)

#define CHAT_CFG_PATH     "/sd/config/cluster_chat.cfg"
#define DEFAULT_AP_URL    "http://10.42.1.1:8766"
#define DEFAULT_API_URL   "http://192.168.0.158:8766"

#define MAX_MESSAGES      28
#define MAX_SAVED_CHATS   24
#define NUM_MEMBERS       4

static const char *const k_member_ids[NUM_MEMBERS]   = { "nuro", "winter", "tessa", "p4box" };
static const char *const k_member_names[NUM_MEMBERS] = { "Nuro", "Winter", "Tessa", "Mute" };

typedef struct {
    char name[24];
    char node[24];
    char ts[12];
    char text[400];
} chat_msg_t;

typedef struct {
    char name[48];
    int  count;
    char updated[24];
} saved_chat_t;

typedef struct {
    int        rev;
    bool       busy;
    bool       online;
    bool       rg556_ok;
    bool       pi3b_ok;
    bool       p4box_ok;
    char       thinking[48];
    char       title[48];
    char       mode[24];
    char       mode_short[16];
    char       modes[96];
    char       err[96];
    chat_msg_t msgs[MAX_MESSAGES];
    int        msg_cnt;
} room_state_t;

typedef enum {
    CMD_NONE = 0,
    CMD_POLL,
    CMD_SEND,
    CMD_CLEAR,
    CMD_SAVE,
    CMD_LIST,
    CMD_LOAD,
    CMD_MODE,
} net_cmd_type_t;

typedef struct {
    net_cmd_type_t type;
    char           arg1[360];
    char           arg2[64];
} net_cmd_t;

/* ── Globals ────────────────────────────────────────────────────────────── */
static const papp_if_fs_t  *s_fs;
static const papp_if_net_t *s_net;

static papp_surface_t *s_surface;
static int             s_width = 1280;
static int             s_height = 720;
static int             s_stride = 1280;
static lv_display_t   *s_display;
static lv_indev_t     *s_touch_indev;
static lv_indev_t     *s_mouse_indev;
static lv_indev_t     *s_keypad_indev;
static lv_obj_t       *s_mouse_cursor;
static lv_group_t     *s_main_group;
static lv_group_t     *s_modal_group;

static papp_mutex_t   *s_mu;
static papp_thread_t  *s_worker;
static volatile bool   s_quit = false;

static char s_api_url[128] = DEFAULT_AP_URL;
static bool s_custom_url = false;
static bool s_member_sel[NUM_MEMBERS] = { true, true, true, false };

static room_state_t s_room;
static room_state_t s_parse_tmp;
static room_state_t s_ui_copy;
static int          s_rendered_rev = -1;
static bool         s_rendered_online = false;
static bool         s_rendered_busy = false;
static bool         s_rendered_nodes[3] = { false, false, false };
static char         s_rendered_thinking[48] = "";
static char         s_rendered_title[48] = "";
static char         s_rendered_mode[16] = "";
static volatile bool s_state_dirty = true;

static saved_chat_t  s_saved[MAX_SAVED_CHATS];
static saved_chat_t  s_saved_parse[MAX_SAVED_CHATS];
static saved_chat_t  s_saved_ui[MAX_SAVED_CHATS];
static int           s_saved_cnt = 0;
static volatile bool s_saved_dirty = false;
static char          s_toast_msg[96] = "";
static volatile bool s_toast_dirty = false;

/* Pending command slot (UI -> worker) */
static net_cmd_t     s_pending_cmd;

/* Input state */
static int32_t  s_mouse_x = 640, s_mouse_y = 360;
static bool     s_mouse_seen = false;
static bool     s_mouse_left_down = false;
static uint32_t s_prev_pad = 0;
static uint32_t s_keys[32];
static int      s_key_cnt = 0;
static uint32_t s_last_key = 0;
static bool     s_key_down = false;

/* LVGL Main UI */
static lv_obj_t *s_scr;
static lv_obj_t *s_title_lbl;
static lv_obj_t *s_nodes_lbl;
static lv_obj_t *s_status_lbl;
static lv_obj_t *s_mode_lbl;
static lv_obj_t *s_cb[NUM_MEMBERS];
static lv_obj_t *s_log_box;
static lv_obj_t *s_quick_row;
static lv_obj_t *s_dock;
static lv_obj_t *s_input_ta;
static lv_obj_t *s_send_btn;
static lv_obj_t *s_send_lbl;
static lv_obj_t *s_keys_lbl;
static lv_obj_t *s_main_kbd;
static bool      s_osk_visible = false;

/* Modals (Save / Load) */
static lv_obj_t *s_modal_bg;
static lv_obj_t *s_save_ta;
static lv_obj_t *s_load_list;
static lv_obj_t *s_load_status_lbl;
static bool      s_modal_is_save = false;

/* ── Helpers ────────────────────────────────────────────────────────────── */

static uint32_t tick_ms(void)
{
    return (uint32_t)(papp_time_us() / 1000LL);
}

static void url_encode(const char *src, char *dst, size_t dst_sz)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 4 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[j++] = (char)c;
        } else if (c == ' ') {
            dst[j++] = '+';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[c >> 4];
            dst[j++] = hex[c & 0x0F];
        }
    }
    if (dst_sz) dst[j] = '\0';
}

static void load_cfg(void)
{
    if (!s_fs || !s_fs->open || !s_fs->read || !s_fs->close) return;
    papp_file_t *f = s_fs->open(CHAT_CFG_PATH, "rb");
    if (!f) return;
    char buf[256];
    size_t n = s_fs->read(f, buf, sizeof(buf) - 1);
    (void)s_fs->close(f);
    buf[n] = '\0';
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ')) p[--len] = '\0';
        if (strncmp(p, "url=", 4) == 0 && strncmp(p + 4, "http", 4) == 0) {
            snprintf(s_api_url, sizeof(s_api_url), "%s", p + 4);
            size_t ulen = strlen(s_api_url);
            while (ulen > 0 && s_api_url[ulen - 1] == '/') s_api_url[--ulen] = '\0';
            s_custom_url = true;
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static void set_toast(const char *msg)
{
    papp_mutex_lock(s_mu);
    snprintf(s_toast_msg, sizeof(s_toast_msg), "%s", msg ? msg : "");
    s_toast_dirty = true;
    papp_mutex_unlock(s_mu);
}

static void queue_cmd(net_cmd_type_t type, const char *a1, const char *a2)
{
    papp_mutex_lock(s_mu);
    s_pending_cmd.type = type;
    snprintf(s_pending_cmd.arg1, sizeof(s_pending_cmd.arg1), "%s", a1 ? a1 : "");
    snprintf(s_pending_cmd.arg2, sizeof(s_pending_cmd.arg2), "%s", a2 ? a2 : "");
    papp_mutex_unlock(s_mu);
}

static void build_members_csv(char *out, size_t out_sz)
{
    out[0] = '\0';
    for (int i = 0; i < NUM_MEMBERS; i++) {
        if (!s_member_sel[i]) continue;
        if (out[0]) strncat(out, ",", out_sz - strlen(out) - 1);
        strncat(out, k_member_ids[i], out_sz - strlen(out) - 1);
    }
    if (!out[0]) {
        /* Keep at least Nuro selected if user unchecked all */
        s_member_sel[0] = true;
        if (s_cb[0]) lv_obj_add_state(s_cb[0], LV_STATE_CHECKED);
        snprintf(out, out_sz, "nuro");
    }
}

/* ── HTTP Helpers ───────────────────────────────────────────────────────── */

static char *http_request(const char *method, const char *path,
                          const char *body, size_t max_resp,
                          uint32_t timeout_ms, int *out_status)
{
    if (out_status) *out_status = 0;
    if (!s_net || !path) return NULL;

    char url[256];
    snprintf(url, sizeof(url), "%s%s", s_api_url, path);

    papp_http_req_t req = {
        .method = method ? method : "GET",
        .url = url,
        .headers = (body && body[0])
                       ? "Content-Type: application/x-www-form-urlencoded\r\n"
                       : NULL,
        .body = (body && body[0]) ? body : NULL,
        .body_len = (body && body[0]) ? strlen(body) : 0,
        .timeout_ms = timeout_ms ? timeout_ms : 6000,
        .max_redirects = 2,
        .insecure = 1,
    };

    int status = 0;
    papp_http_t *h = s_net->http_open(&req, &status);
    if (out_status) *out_status = status;
    if (!h) return NULL;

    char *buf = (char *)papp_alloc(max_resp + 1, 0, 16);
    if (!buf) {
        s_net->http_close(h);
        return NULL;
    }

    size_t total = 0;
    while (total < max_resp && !papp_exit_requested() && !s_quit) {
        int n = s_net->http_read(h, buf + total, max_resp - total);
        if (n <= 0) break;
        total += (size_t)n;
    }
    buf[total] = '\0';
    s_net->http_close(h);
    return buf;
}

/* ── State & Chat-List Parsers ──────────────────────────────────────────── */

static void parse_state_txt(char *raw)
{
    room_state_t *next = &s_parse_tmp;
    memset(next, 0, sizeof(*next));
    next->online = true;
    snprintf(next->title, sizeof(next->title), "New Chat");
    snprintf(next->mode, sizeof(next->mode), "core");
    snprintf(next->mode_short, sizeof(next->mode_short), "CORE");
    snprintf(next->modes, sizeof(next->modes), "core,dnd,story");

    char *p = raw;
    while (p && *p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(p);
        while (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

        if (strncmp(p, "REV=", 4) == 0) {
            next->rev = atoi(p + 4);
        } else if (strncmp(p, "BUSY=", 5) == 0) {
            next->busy = (atoi(p + 5) != 0);
        } else if (strncmp(p, "THINKING=", 9) == 0) {
            snprintf(next->thinking, sizeof(next->thinking), "%s", p + 9);
        } else if (strncmp(p, "TITLE=", 6) == 0) {
            snprintf(next->title, sizeof(next->title), "%s", p + 6);
        } else if (strncmp(p, "MODE=", 5) == 0) {
            snprintf(next->mode, sizeof(next->mode), "%s", p + 5);
        } else if (strncmp(p, "MODE_SHORT=", 11) == 0) {
            snprintf(next->mode_short, sizeof(next->mode_short), "%s", p + 11);
        } else if (strncmp(p, "MODES=", 6) == 0) {
            snprintf(next->modes, sizeof(next->modes), "%s", p + 6);
        } else if (strncmp(p, "RG556=", 6) == 0) {
            next->rg556_ok = (atoi(p + 6) != 0);
        } else if (strncmp(p, "PI3B=", 5) == 0) {
            next->pi3b_ok = (atoi(p + 5) != 0);
        } else if (strncmp(p, "P4BOX=", 6) == 0) {
            next->p4box_ok = (atoi(p + 6) != 0);
        } else if (strncmp(p, "MSG|", 4) == 0 && next->msg_cnt < MAX_MESSAGES) {
            char *f1 = p + 4;
            char *f2 = strchr(f1, '|');
            char *f3 = f2 ? strchr(f2 + 1, '|') : NULL;
            char *f4 = f3 ? strchr(f3 + 1, '|') : NULL;
            if (f2 && f3 && f4) {
                *f2 = '\0'; *f3 = '\0'; *f4 = '\0';
                chat_msg_t *m = &next->msgs[next->msg_cnt++];
                snprintf(m->name, sizeof(m->name), "%s", f1);
                snprintf(m->node, sizeof(m->node), "%s", f2 + 1);
                snprintf(m->ts,   sizeof(m->ts),   "%s", f3 + 1);
                snprintf(m->text, sizeof(m->text), "%s", f4 + 1);
            }
        }

        if (!nl) break;
        p = nl + 1;
    }

    papp_mutex_lock(s_mu);
    s_room = *next;
    s_state_dirty = true;
    papp_mutex_unlock(s_mu);
}

static void parse_chats_txt(char *raw)
{
    int cnt = 0;

    char *p = raw;
    while (p && *p && cnt < MAX_SAVED_CHATS) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(p);
        while (len > 0 && p[len - 1] == '\r') p[--len] = '\0';

        if (strncmp(p, "CHAT|", 5) == 0) {
            char *f1 = p + 5;
            char *f2 = strchr(f1, '|');
            char *f3 = f2 ? strchr(f2 + 1, '|') : NULL;
            if (f2 && f3) {
                *f2 = '\0'; *f3 = '\0';
                snprintf(s_saved_parse[cnt].name, sizeof(s_saved_parse[cnt].name), "%s", f1);
                s_saved_parse[cnt].count = atoi(f2 + 1);
                snprintf(s_saved_parse[cnt].updated, sizeof(s_saved_parse[cnt].updated), "%s", f3 + 1);
                cnt++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }

    papp_mutex_lock(s_mu);
    memcpy(s_saved, s_saved_parse, (size_t)cnt * sizeof(saved_chat_t));
    s_saved_cnt = cnt;
    s_saved_dirty = true;
    papp_mutex_unlock(s_mu);
}

/* ── Background Network Worker ──────────────────────────────────────────── */

static void do_poll_state(void)
{
    if (s_quit || papp_exit_requested()) return;
    int status = 0;
    char *resp = http_request("GET", "/api/state.txt", NULL, 16384, 2000, &status);
    if (s_quit || papp_exit_requested()) {
        if (resp) papp_free(resp);
        return;
    }
    if (resp && status >= 200 && status < 300) {
        parse_state_txt(resp);
        papp_free(resp);
    } else {
        if (resp) papp_free(resp);
        /* Auto-switch between direct Pi AP (10.42.1.1) and home LAN (192.168.0.158) */
        if (!s_custom_url && !s_quit && !papp_exit_requested()) {
            const char *alt = (strcmp(s_api_url, DEFAULT_AP_URL) == 0) ? DEFAULT_API_URL : DEFAULT_AP_URL;
            snprintf(s_api_url, sizeof(s_api_url), "%s", alt);
            status = 0;
            resp = http_request("GET", "/api/state.txt", NULL, 16384, 1500, &status);
            if (resp && status >= 200 && status < 300) {
                parse_state_txt(resp);
                papp_free(resp);
                return;
            }
            if (resp) papp_free(resp);
        }
        papp_mutex_lock(s_mu);
        s_room.online = false;
        snprintf(s_room.err, sizeof(s_room.err),
                 "Chat server offline (%.50s, HTTP %d)", s_api_url, status);
        s_state_dirty = true;
        papp_mutex_unlock(s_mu);
    }
}

static int chat_worker(void *arg)
{
    (void)arg;
    if (s_net && s_net->up && !s_quit && !papp_exit_requested()) {
        (void)s_net->up(3000);
    }

    uint32_t last_poll = 0;
    while (!s_quit && !papp_exit_requested()) {
        net_cmd_t cmd;
        papp_mutex_lock(s_mu);
        cmd = s_pending_cmd;
        s_pending_cmd.type = CMD_NONE;
        bool busy = s_room.busy;
        papp_mutex_unlock(s_mu);

        if (cmd.type == CMD_SEND) {
            char enc_txt[1024];
            char enc_mem[128];
            char body[1200];
            url_encode(cmd.arg1, enc_txt, sizeof(enc_txt));
            url_encode(cmd.arg2, enc_mem, sizeof(enc_mem));
            snprintf(body, sizeof(body), "text=%s&members=%s", enc_txt, enc_mem);
            int st = 0;
            char *r = http_request("POST", "/api/send", body, 512, 8000, &st);
            if (r) papp_free(r);
            if (st == 409) set_toast("Wait for current turn to finish...");
            else if (st < 200 || st >= 300) set_toast("Send failed (check Pi3B :8766)");
            do_poll_state();
            last_poll = tick_ms();
            continue;
        } else if (cmd.type == CMD_CLEAR) {
            int st = 0;
            char *r = http_request("POST", "/api/clear", "ok=1", 256, 6000, &st);
            if (r) papp_free(r);
            set_toast("Started new chat room.");
            do_poll_state();
            last_poll = tick_ms();
            continue;
        } else if (cmd.type == CMD_SAVE) {
            char enc[192], body[224];
            url_encode(cmd.arg1, enc, sizeof(enc));
            snprintf(body, sizeof(body), "name=%s", enc);
            int st = 0;
            char *r = http_request("POST", "/api/chats/save", body, 512, 6000, &st);
            if (r) papp_free(r);
            if (st >= 200 && st < 300) {
                char msg[96];
                snprintf(msg, sizeof(msg), "Saved chat: %.60s", cmd.arg1[0] ? cmd.arg1 : "(auto)");
                set_toast(msg);
            } else {
                set_toast("Save chat failed.");
            }
            do_poll_state();
            last_poll = tick_ms();
            continue;
        } else if (cmd.type == CMD_LIST) {
            int st = 0;
            char *r = http_request("GET", "/api/chats.txt", NULL, 4096, 6000, &st);
            if (r && st >= 200 && st < 300) {
                parse_chats_txt(r);
                papp_free(r);
            } else {
                if (r) papp_free(r);
                papp_mutex_lock(s_mu);
                s_saved_cnt = 0;
                s_saved_dirty = true;
                papp_mutex_unlock(s_mu);
            }
            continue;
        } else if (cmd.type == CMD_LOAD) {
            char enc[192], body[224];
            url_encode(cmd.arg1, enc, sizeof(enc));
            snprintf(body, sizeof(body), "name=%s", enc);
            int st = 0;
            char *r = http_request("POST", "/api/chats/load", body, 512, 6000, &st);
            if (r) papp_free(r);
            if (st >= 200 && st < 300) {
                char msg[96];
                snprintf(msg, sizeof(msg), "Loaded chat: %.60s", cmd.arg1);
                set_toast(msg);
            } else {
                set_toast("Load chat failed.");
            }
            do_poll_state();
            last_poll = tick_ms();
            continue;
        } else if (cmd.type == CMD_MODE) {
            char enc[48], body[80];
            url_encode(cmd.arg1, enc, sizeof(enc));
            snprintf(body, sizeof(body), "mode=%s", enc);
            int st = 0;
            char *r = http_request("POST", "/api/mode", body, 256, 4000, &st);
            if (r) papp_free(r);
            if (st >= 200 && st < 300) {
                char msg[64];
                snprintf(msg, sizeof(msg), "Switched mode: %.32s", cmd.arg1);
                set_toast(msg);
            } else {
                set_toast("Mode switch failed (busy?)");
            }
            do_poll_state();
            last_poll = tick_ms();
            continue;
        } else if (cmd.type == CMD_POLL) {
            do_poll_state();
            last_poll = tick_ms();
            continue;
        }

        uint32_t now = tick_ms();
        uint32_t interval = busy ? 700u : 1400u;
        if (last_poll == 0 || (now - last_poll) >= interval) {
            do_poll_state();
            last_poll = tick_ms();
        } else {
            papp_delay_ms(60);
        }
    }
    return 0;
}

/* ── LVGL Display & Input Drivers ───────────────────────────────────────── */

static void flush_display(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)area;
    (void)px_map;
    if (lv_display_flush_is_last(disp))
        (void)papp_disp_present(s_surface);
    lv_display_flush_ready(disp);
}

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    papp_touch_point_t pt = {0};
    int n = papp_disp_touch(s_surface, &pt, 1);
    if (n > 0) {
        data->point.x = pt.x;
        data->point.y = pt.y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static void mouse_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    papp_mouse_t m = {0};
    if (papp_input_mouse(&m) && m.connected) {
        if (!s_mouse_seen && (m.dx || m.dy || m.buttons || m.clicks)) {
            s_mouse_seen = true;
            if (s_mouse_cursor) lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
        }
        s_mouse_x += m.dx;
        s_mouse_y += m.dy;
        if (s_mouse_x < 0) s_mouse_x = 0;
        if (s_mouse_y < 0) s_mouse_y = 0;
        if (s_mouse_x >= s_width) s_mouse_x = s_width - 1;
        if (s_mouse_y >= s_height) s_mouse_y = s_height - 1;
        s_mouse_left_down = ((m.buttons | m.clicks) & PAPP_MOUSE_LEFT) != 0;
    } else {
        s_mouse_left_down = false;
    }
    data->point.x = s_mouse_x;
    data->point.y = s_mouse_y;
    data->state = s_mouse_left_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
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
        if (s_key_cnt > 1)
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
    if (s_key_cnt < 32) s_keys[s_key_cnt++] = k;
}

/* ── Layout & OSK Helpers ───────────────────────────────────────────────── */

static void layout_main_panes(void)
{
    const bool compact = (s_height <= 500);
    const int hdr_h   = compact ? 48 : 58;
    const int cb_h    = compact ? 46 : 54;
    const int top_y   = hdr_h + cb_h + 6;
    const int quick_h = compact ? 36 : 42;
    const int dock_h  = compact ? 52 : 62;
    const int kbd_h   = s_osk_visible ? (compact ? 190 : 250) : 0;

    if (s_main_kbd) {
        if (s_osk_visible) {
            lv_obj_set_size(s_main_kbd, s_width, kbd_h);
            lv_obj_set_pos(s_main_kbd, 0, s_height - kbd_h);
            lv_obj_clear_flag(s_main_kbd, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_main_kbd, LV_OBJ_FLAG_HIDDEN);
        }
    }

    int dock_y = s_height - kbd_h - dock_h;
    if (s_dock) {
        lv_obj_set_pos(s_dock, 0, dock_y);
        lv_obj_set_size(s_dock, s_width, dock_h);
    }

    int log_bottom = dock_y - 4;
    if (s_quick_row) {
        if (s_osk_visible) {
            lv_obj_add_flag(s_quick_row, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(s_quick_row, LV_OBJ_FLAG_HIDDEN);
            int qy = dock_y - quick_h - 4;
            lv_obj_set_pos(s_quick_row, 12, qy);
            lv_obj_set_size(s_quick_row, s_width - 24, quick_h);
            log_bottom = qy - 4;
        }
    }

    if (s_log_box) {
        int lh = log_bottom - top_y;
        if (lh < 80) lh = 80;
        lv_obj_set_pos(s_log_box, 12, top_y);
        lv_obj_set_size(s_log_box, s_width - 24, lh);
        lv_obj_scroll_to_y(s_log_box, LV_COORD_MAX, LV_ANIM_OFF);
    }

    if (s_keys_lbl) {
        lv_label_set_text(s_keys_lbl, s_osk_visible ? "Hide Keys" : "Keys");
    }
}

static void set_osk(bool show)
{
    if (s_osk_visible == show) return;
    s_osk_visible = show;
    layout_main_panes();
}

/* ── Modals (Save Chat / Load Chat) ─────────────────────────────────────── */

static void close_modal(void)
{
    if (s_modal_bg) {
        lv_obj_delete(s_modal_bg);
        s_modal_bg = NULL;
        s_save_ta = NULL;
        s_load_list = NULL;
        s_load_status_lbl = NULL;
    }
    if (s_modal_group) {
        lv_group_delete(s_modal_group);
        s_modal_group = NULL;
    }
    if (s_keypad_indev && s_main_group)
        lv_indev_set_group(s_keypad_indev, s_main_group);
}

static void modal_cancel_cb(lv_event_t *e)
{
    (void)e;
    close_modal();
}

static void save_confirm_cb(lv_event_t *e)
{
    (void)e;
    char name[48] = "";
    if (s_save_ta) {
        snprintf(name, sizeof(name), "%s", lv_textarea_get_text(s_save_ta));
    }
    close_modal();
    queue_cmd(CMD_SAVE, name, NULL);
}

static void save_kbd_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) save_confirm_cb(e);
    else if (code == LV_EVENT_CANCEL) close_modal();
}

static void open_save_modal(void)
{
    if (s_modal_bg) return;
    set_osk(false);
    s_modal_is_save = true;

    s_modal_bg = lv_obj_create(s_scr);
    lv_obj_set_size(s_modal_bg, s_width, s_height);
    lv_obj_set_pos(s_modal_bg, 0, 0);
    lv_obj_set_style_bg_color(s_modal_bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_modal_bg, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_modal_bg, 0, 0);
    lv_obj_set_style_radius(s_modal_bg, 0, 0);
    lv_obj_set_style_pad_all(s_modal_bg, 0, 0);
    lv_obj_clear_flag(s_modal_bg, LV_OBJ_FLAG_SCROLLABLE);

    int mw = (s_width >= 960) ? 760 : (s_width - 40);
    lv_obj_t *box = lv_obj_create(s_modal_bg);
    lv_obj_set_size(box, mw, 160);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 42);
    lv_obj_set_style_bg_color(box, THEME_PANEL, 0);
    lv_obj_set_style_border_color(box, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_pad_all(box, 16, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ttl = lv_label_create(box);
    lv_label_set_text(ttl, "SAVE CHAT SESSION (stored on Pi3B Cluster)");
    lv_obj_set_style_text_color(ttl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(ttl, &lv_font_montserrat_20, 0);
    lv_obj_align(ttl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_save_ta = lv_textarea_create(box);
    lv_obj_set_size(s_save_ta, mw - 260, 48);
    lv_obj_align(s_save_ta, LV_ALIGN_BOTTOM_LEFT, 0, -4);
    lv_textarea_set_one_line(s_save_ta, true);
    lv_textarea_set_placeholder_text(s_save_ta, "e.g. robotics_plan");
    papp_mutex_lock(s_mu);
    if (s_room.title[0] && strcmp(s_room.title, "New Chat") != 0)
        lv_textarea_set_text(s_save_ta, s_room.title);
    else
        lv_textarea_set_text(s_save_ta, "cluster_chat");
    papp_mutex_unlock(s_mu);
    lv_obj_set_style_bg_color(s_save_ta, THEME_PANEL_HI, 0);
    lv_obj_set_style_text_color(s_save_ta, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_save_ta, &lv_font_montserrat_20, 0);

    lv_obj_t *sb = lv_button_create(box);
    lv_obj_set_size(sb, 108, 48);
    lv_obj_align(sb, LV_ALIGN_BOTTOM_RIGHT, -118, -4);
    lv_obj_set_style_bg_color(sb, THEME_ACCENT, 0);
    lv_obj_add_event_cb(sb, save_confirm_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(sb);
    lv_label_set_text(sl, "Save");
    lv_obj_set_style_text_color(sl, lv_color_black(), 0);
    lv_obj_set_style_text_font(sl, &lv_font_montserrat_18, 0);
    lv_obj_center(sl);

    lv_obj_t *cb = lv_button_create(box);
    lv_obj_set_size(cb, 108, 48);
    lv_obj_align(cb, LV_ALIGN_BOTTOM_RIGHT, 0, -4);
    lv_obj_set_style_bg_color(cb, THEME_PANEL_HI, 0);
    lv_obj_add_event_cb(cb, modal_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(cb);
    lv_label_set_text(cl, "Cancel");
    lv_obj_set_style_text_color(cl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_18, 0);
    lv_obj_center(cl);

    lv_obj_t *kbd = lv_keyboard_create(s_modal_bg);
    lv_obj_set_size(kbd, s_width, (s_height >= 580) ? 280 : 210);
    lv_obj_align(kbd, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kbd, s_save_ta);
    lv_obj_add_event_cb(kbd, save_kbd_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kbd, save_kbd_cb, LV_EVENT_CANCEL, NULL);

    s_modal_group = lv_group_create();
    lv_group_add_obj(s_modal_group, s_save_ta);
    lv_group_add_obj(s_modal_group, sb);
    lv_group_add_obj(s_modal_group, cb);
    lv_group_focus_obj(s_save_ta);
    if (s_keypad_indev) lv_indev_set_group(s_keypad_indev, s_modal_group);
}

static void load_item_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    char name[48] = "";
    papp_mutex_lock(s_mu);
    if (idx >= 0 && idx < s_saved_cnt) {
        snprintf(name, sizeof(name), "%s", s_saved[idx].name);
    }
    papp_mutex_unlock(s_mu);
    close_modal();
    if (name[0]) queue_cmd(CMD_LOAD, name, NULL);
}

static void load_refresh_cb(lv_event_t *e)
{
    (void)e;
    if (s_load_status_lbl) lv_label_set_text(s_load_status_lbl, "Refreshing saved chats...");
    queue_cmd(CMD_LIST, NULL, NULL);
}

static void populate_load_list(void)
{
    if (!s_load_list) return;
    lv_obj_clean(s_load_list);

    int cnt = 0;
    papp_mutex_lock(s_mu);
    cnt = s_saved_cnt;
    if (cnt > MAX_SAVED_CHATS) cnt = MAX_SAVED_CHATS;
    memcpy(s_saved_ui, s_saved, (size_t)cnt * sizeof(saved_chat_t));
    papp_mutex_unlock(s_mu);

    if (s_load_status_lbl) {
        if (cnt == 0)
            lv_label_set_text(s_load_status_lbl, "No saved chats yet. Tap Save first!");
        else
            lv_label_set_text_fmt(s_load_status_lbl, "Tap a saved session to load (%d found):", cnt);
    }

    for (int i = 0; i < cnt; i++) {
        lv_obj_t *row = lv_button_create(s_load_list);
        lv_obj_set_size(row, LV_PCT(100), 56);
        lv_obj_set_style_bg_color(row, THEME_PANEL_HI, 0);
        lv_obj_set_style_border_color(row, THEME_BORDER, 0);
        lv_obj_set_style_border_width(row, 2, 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_pad_hor(row, 16, 0);
        lv_obj_add_event_cb(row, load_item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *lbl = lv_label_create(row);
        lv_label_set_text_fmt(lbl, "%s   (%d msgs | %s)",
                              s_saved_ui[i].name, s_saved_ui[i].count,
                              s_saved_ui[i].updated[0] ? s_saved_ui[i].updated : "saved");
        lv_obj_set_style_text_color(lbl, THEME_TEXT, 0);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);

        if (s_modal_group) lv_group_add_obj(s_modal_group, row);
    }
}

static void open_load_modal(void)
{
    if (s_modal_bg) return;
    set_osk(false);
    s_modal_is_save = false;

    s_modal_bg = lv_obj_create(s_scr);
    lv_obj_set_size(s_modal_bg, s_width, s_height);
    lv_obj_set_pos(s_modal_bg, 0, 0);
    lv_obj_set_style_bg_color(s_modal_bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_modal_bg, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_modal_bg, 0, 0);
    lv_obj_set_style_radius(s_modal_bg, 0, 0);
    lv_obj_set_style_pad_all(s_modal_bg, 0, 0);
    lv_obj_clear_flag(s_modal_bg, LV_OBJ_FLAG_SCROLLABLE);

    int mw = (s_width >= 960) ? 800 : (s_width - 40);
    int mh = (s_height >= 580) ? 520 : (s_height - 40);
    lv_obj_t *box = lv_obj_create(s_modal_bg);
    lv_obj_set_size(box, mw, mh);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, THEME_PANEL, 0);
    lv_obj_set_style_border_color(box, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_pad_all(box, 16, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ttl = lv_label_create(box);
    lv_label_set_text(ttl, "LOAD SAVED CHAT");
    lv_obj_set_style_text_color(ttl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(ttl, &lv_font_montserrat_24, 0);
    lv_obj_align(ttl, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *rb = lv_button_create(box);
    lv_obj_set_size(rb, 114, 42);
    lv_obj_align(rb, LV_ALIGN_TOP_RIGHT, -122, -2);
    lv_obj_set_style_bg_color(rb, THEME_PANEL_HI, 0);
    lv_obj_add_event_cb(rb, load_refresh_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rl = lv_label_create(rb);
    lv_label_set_text(rl, "Refresh");
    lv_obj_set_style_text_color(rl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(rl, &lv_font_montserrat_18, 0);
    lv_obj_center(rl);

    lv_obj_t *cb = lv_button_create(box);
    lv_obj_set_size(cb, 110, 42);
    lv_obj_align(cb, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_set_style_bg_color(cb, THEME_DANGER, 0);
    lv_obj_add_event_cb(cb, modal_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(cb);
    lv_label_set_text(cl, "Close");
    lv_obj_set_style_text_color(cl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_18, 0);
    lv_obj_center(cl);

    s_load_status_lbl = lv_label_create(box);
    lv_label_set_text(s_load_status_lbl, "Loading saved chat list...");
    lv_obj_set_style_text_color(s_load_status_lbl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(s_load_status_lbl, &lv_font_montserrat_16, 0);
    lv_obj_align(s_load_status_lbl, LV_ALIGN_TOP_LEFT, 0, 46);

    s_load_list = lv_obj_create(box);
    lv_obj_set_size(s_load_list, mw - 36, mh - 116);
    lv_obj_align(s_load_list, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(s_load_list, THEME_BG, 0);
    lv_obj_set_style_border_color(s_load_list, THEME_BORDER, 0);
    lv_obj_set_style_border_width(s_load_list, 1, 0);
    lv_obj_set_style_radius(s_load_list, 8, 0);
    lv_obj_set_style_pad_all(s_load_list, 10, 0);
    lv_obj_set_style_pad_row(s_load_list, 8, 0);
    lv_obj_set_flex_flow(s_load_list, LV_FLEX_FLOW_COLUMN);

    s_modal_group = lv_group_create();
    lv_group_add_obj(s_modal_group, rb);
    lv_group_add_obj(s_modal_group, cb);
    if (s_keypad_indev) lv_indev_set_group(s_keypad_indev, s_modal_group);

    queue_cmd(CMD_LIST, NULL, NULL);
}

/* ── Main UI Callbacks ──────────────────────────────────────────────────── */

static void send_text_now(const char *txt)
{
    if (!txt) return;
    while (*txt == ' ' || *txt == '\t') txt++;
    if (!*txt) return;

    char members_csv[64];
    build_members_csv(members_csv, sizeof(members_csv));
    queue_cmd(CMD_SEND, txt, members_csv);
    set_toast("Sending to cluster...");
}

static void mode_btn_cb(lv_event_t *e)
{
    (void)e;
    char modes_buf[96], cur[24];
    papp_mutex_lock(s_mu);
    snprintf(modes_buf, sizeof(modes_buf), "%s", s_room.modes[0] ? s_room.modes : "core,dnd,story");
    snprintf(cur, sizeof(cur), "%s", s_room.mode[0] ? s_room.mode : "core");
    papp_mutex_unlock(s_mu);

    char list[8][24];
    int n = 0;
    char *tok = strtok(modes_buf, ",");
    while (tok && n < 8) {
        snprintf(list[n++], sizeof(list[0]), "%s", tok);
        tok = strtok(NULL, ",");
    }
    if (n <= 0) return;
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(list[i], cur) == 0) { idx = (i + 1) % n; break; }
    }
    queue_cmd(CMD_MODE, list[idx], NULL);
}

static void send_btn_cb(lv_event_t *e)
{
    (void)e;
    if (!s_input_ta) return;
    const char *txt = lv_textarea_get_text(s_input_ta);
    if (!txt || !*txt) return;
    char copy[360];
    snprintf(copy, sizeof(copy), "%s", txt);
    lv_textarea_set_text(s_input_ta, "");
    set_osk(false);
    send_text_now(copy);
}

static void quick_btn_cb(lv_event_t *e)
{
    const char *prompt = (const char *)lv_event_get_user_data(e);
    if (!prompt) return;
    /* If user tapped a P4 tool quick prompt, ensure P4-Box is included */
    if (strstr(prompt, "P4 ") || strstr(prompt, "sysinfo") || strstr(prompt, "notes") || strstr(prompt, "files")) {
        s_member_sel[3] = true;
        if (s_cb[3]) lv_obj_add_state(s_cb[3], LV_STATE_CHECKED);
    }
    send_text_now(prompt);
}

static void member_cb_changed(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= NUM_MEMBERS) return;
    lv_obj_t *cb = lv_event_get_target(e);
    s_member_sel[idx] = lv_obj_has_state(cb, LV_STATE_CHECKED);
}

static void keys_btn_cb(lv_event_t *e)
{
    (void)e;
    set_osk(!s_osk_visible);
}

static void input_ta_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) {
        set_osk(true);
    } else if (code == LV_EVENT_READY) {
        send_btn_cb(e);
    }
}

static void main_kbd_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        send_btn_cb(e);
    } else if (code == LV_EVENT_CANCEL) {
        set_osk(false);
    }
}

static void save_btn_cb(lv_event_t *e)  { (void)e; open_save_modal(); }
static void load_btn_cb(lv_event_t *e)  { (void)e; open_load_modal(); }
static void new_btn_cb(lv_event_t *e)   { (void)e; queue_cmd(CMD_CLEAR, NULL, NULL); }
static void exit_btn_cb(lv_event_t *e)  { (void)e; s_quit = true; }

/* ── Render Live Room State to LVGL ─────────────────────────────────────── */

static void render_messages(const room_state_t *st)
{
    if (!s_log_box) return;
    lv_obj_clean(s_log_box);

    const bool compact = (s_height <= 500);
    const lv_font_t *body_font = compact ? &lv_font_montserrat_18 : &lv_font_montserrat_20;
    const lv_font_t *meta_font = compact ? &lv_font_montserrat_14 : &lv_font_montserrat_16;

    if (!st->online && st->msg_cnt == 0) {
        lv_obj_t *err = lv_label_create(s_log_box);
        lv_label_set_text(err, st->err[0] ? st->err : "Connecting to Winter Cluster Chat Room...");
        lv_obj_set_style_text_color(err, THEME_TEXT, 0);
        lv_obj_set_style_text_font(err, body_font, 0);
        return;
    }

    for (int i = 0; i < st->msg_cnt; i++) {
        const chat_msg_t *m = &st->msgs[i];
        bool is_you = (strcmp(m->name, "You") == 0);
        bool is_p4  = (strcmp(m->name, "Mute") == 0 || strcmp(m->name, "P4-Box") == 0);
        bool is_sys = (strcmp(m->name, "Room") == 0);

        lv_obj_t *card = lv_obj_create(s_log_box);
        lv_obj_set_width(card, LV_PCT(100));
        lv_obj_set_height(card, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(card, is_you ? THEME_YOU_BG : THEME_PANEL, 0);
        lv_obj_set_style_border_color(card,
            is_you ? THEME_YOU_ACCENT : (is_p4 ? THEME_P4_ACCENT : (is_sys ? THEME_BORDER : THEME_ACCENT)), 0);
        lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_TOP |
                                           LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(card, is_you ? 2 : 1, 0);
        lv_obj_set_style_outline_color(card, is_you ? THEME_YOU_ACCENT : (is_p4 ? THEME_P4_ACCENT : THEME_ACCENT), 0);
        lv_obj_set_style_outline_width(card, 0, 0);
        lv_obj_set_style_radius(card, 10, 0);
        lv_obj_set_style_pad_hor(card, 16, 0);
        lv_obj_set_style_pad_ver(card, 10, 0);
        lv_obj_set_style_pad_row(card, 4, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        char upper_name[28];
        size_t k = 0;
        for (; m->name[k] && k + 1 < sizeof(upper_name); k++)
            upper_name[k] = (char)toupper((unsigned char)m->name[k]);
        upper_name[k] = '\0';

        lv_obj_t *meta = lv_label_create(card);
        lv_label_set_text_fmt(meta, "[%s]   (%s)   %s", upper_name, m->node, m->ts);
        lv_obj_set_style_text_color(meta,
            is_you ? THEME_YOU_ACCENT : (is_p4 ? THEME_P4_ACCENT : THEME_ACCENT), 0);
        lv_obj_set_style_text_font(meta, meta_font, 0);

        lv_obj_t *body = lv_label_create(card);
        lv_obj_set_width(body, LV_PCT(100));
        lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
        lv_label_set_text(body, m->text);
        lv_obj_set_style_text_color(body, THEME_TEXT, 0);
        lv_obj_set_style_text_font(body, body_font, 0);
    }

    lv_obj_update_layout(s_log_box);
    lv_obj_scroll_to_y(s_log_box, LV_COORD_MAX, LV_ANIM_OFF);
}

static void sync_ui_from_state(void)
{
    papp_mutex_lock(s_mu);
    s_ui_copy = s_room;
    s_state_dirty = false;
    papp_mutex_unlock(s_mu);

    const room_state_t *st = &s_ui_copy;

    bool hdr_changed = (st->online != s_rendered_online) ||
                       (st->rg556_ok != s_rendered_nodes[0]) ||
                       (st->pi3b_ok != s_rendered_nodes[1]) ||
                       (st->p4box_ok != s_rendered_nodes[2]) ||
                       (st->busy != s_rendered_busy) ||
                       (strcmp(st->thinking, s_rendered_thinking) != 0) ||
                       (strcmp(st->title, s_rendered_title) != 0) ||
                       (strcmp(st->mode_short, s_rendered_mode) != 0);

    if (hdr_changed) {
        s_rendered_online = st->online;
        s_rendered_nodes[0] = st->rg556_ok;
        s_rendered_nodes[1] = st->pi3b_ok;
        s_rendered_nodes[2] = st->p4box_ok;
        s_rendered_busy = st->busy;
        snprintf(s_rendered_thinking, sizeof(s_rendered_thinking), "%s", st->thinking);
        snprintf(s_rendered_title, sizeof(s_rendered_title), "%s", st->title);
        snprintf(s_rendered_mode, sizeof(s_rendered_mode), "%s", st->mode_short);
        if (s_mode_lbl) {
            lv_label_set_text_fmt(s_mode_lbl, "Mode: %s", st->mode_short[0] ? st->mode_short : "CORE");
        }

        if (s_title_lbl) {
            lv_label_set_text_fmt(s_title_lbl, "CLUSTER CHAT  |  %s",
                                  st->title[0] ? st->title : "New Chat");
        }
        if (s_nodes_lbl) {
            if (!st->online) {
                lv_label_set_text(s_nodes_lbl, "SERVER: OFFLINE (retrying...)");
            } else {
                lv_label_set_text_fmt(s_nodes_lbl, "RG556:%s | Pi3B:%s | Mute:%s",
                                      st->rg556_ok ? "OK" : "OFF",
                                      st->pi3b_ok  ? "OK" : "OFF",
                                      st->p4box_ok ? "OK" : "OFF");
            }
        }
        if (s_status_lbl) {
            if (!st->online) {
                lv_label_set_text(s_status_lbl, "OFFLINE");
            } else if (st->busy) {
                lv_label_set_text_fmt(s_status_lbl, "THINKING: %s...",
                                      st->thinking[0] ? st->thinking : "Cluster");
            } else {
                lv_label_set_text(s_status_lbl, "READY");
            }
        }
        if (s_send_lbl) {
            lv_label_set_text(s_send_lbl, st->busy ? "Wait..." : "Send");
        }
    }

    if (st->rev != s_rendered_rev || (!st->online && s_rendered_rev < 0)) {
        s_rendered_rev = st->rev;
        render_messages(st);
    }
}

/* ── Build Screen ───────────────────────────────────────────────────────── */

static lv_obj_t *make_hdr_btn(lv_obj_t *parent, const char *txt, int w, int h,
                              lv_color_t bg, lv_color_t fg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_set_style_border_color(b, THEME_BORDER, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, fg, 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_center(l);
    if (s_main_group) lv_group_add_obj(s_main_group, b);
    return b;
}

static void build_screen(void)
{
    const bool compact = (s_height <= 500);
    const int hdr_h = compact ? 48 : 58;
    const int cb_h  = compact ? 46 : 54;

    s_main_group = lv_group_create();
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, THEME_BG, 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    /* ── Top Header Bar ── */
    lv_obj_t *hdr = lv_obj_create(s_scr);
    lv_obj_set_size(hdr, s_width, hdr_h);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_style_bg_color(hdr, THEME_BAR, 0);
    lv_obj_set_style_border_color(hdr, THEME_BORDER, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 2, 0);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 14, 0);
    lv_obj_set_style_pad_ver(hdr, 6, 0);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    s_title_lbl = lv_label_create(hdr);
    lv_label_set_text(s_title_lbl, "CLUSTER CHAT  |  New Chat");
    lv_obj_set_style_text_color(s_title_lbl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(s_title_lbl, compact ? &lv_font_montserrat_18 : &lv_font_montserrat_20, 0);
    lv_obj_align(s_title_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    s_nodes_lbl = lv_label_create(hdr);
    lv_label_set_text(s_nodes_lbl, "Checking cluster nodes...");
    lv_obj_set_style_text_color(s_nodes_lbl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_nodes_lbl, compact ? &lv_font_montserrat_14 : &lv_font_montserrat_16, 0);
    lv_obj_align(s_nodes_lbl, LV_ALIGN_CENTER, -20, 0);

    int bh = hdr_h - 16;
    int bw = compact ? 74 : 88;
    lv_obj_t *btn_row = lv_obj_create(hdr);
    lv_obj_remove_style_all(btn_row);
    lv_obj_set_size(btn_row, LV_SIZE_CONTENT, bh);
    lv_obj_align(btn_row, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(btn_row, 8, 0);

    make_hdr_btn(btn_row, "Save", bw, bh, THEME_PANEL_HI, THEME_TEXT, save_btn_cb);
    make_hdr_btn(btn_row, "Load", bw, bh, THEME_PANEL_HI, THEME_TEXT, load_btn_cb);
    make_hdr_btn(btn_row, "New",  bw - 10, bh, THEME_PANEL_HI, THEME_TEXT, new_btn_cb);
    make_hdr_btn(btn_row, "Exit", bw - 10, bh, THEME_DANGER, THEME_TEXT, exit_btn_cb);

    /* ── Participant Checkboxes Bar ── */
    lv_obj_t *cbar = lv_obj_create(s_scr);
    lv_obj_set_size(cbar, s_width, cb_h);
    lv_obj_set_pos(cbar, 0, hdr_h);
    lv_obj_set_style_bg_color(cbar, THEME_PANEL, 0);
    lv_obj_set_style_border_color(cbar, THEME_BORDER, 0);
    lv_obj_set_style_border_side(cbar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(cbar, 1, 0);
    lv_obj_set_style_radius(cbar, 0, 0);
    lv_obj_set_style_pad_hor(cbar, 16, 0);
    lv_obj_set_style_pad_ver(cbar, 6, 0);
    lv_obj_clear_flag(cbar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cb_wrap = lv_obj_create(cbar);
    lv_obj_remove_style_all(cb_wrap);
    lv_obj_set_size(cb_wrap, LV_SIZE_CONTENT, cb_h - 12);
    lv_obj_align(cb_wrap, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_flex_flow(cb_wrap, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cb_wrap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(cb_wrap, compact ? 14 : 26, 0);

    lv_obj_t *inc_lbl = lv_label_create(cb_wrap);
    lv_label_set_text(inc_lbl, "Include:");
    lv_obj_set_style_text_color(inc_lbl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(inc_lbl, &lv_font_montserrat_18, 0);

    for (int i = 0; i < NUM_MEMBERS; i++) {
        s_cb[i] = lv_checkbox_create(cb_wrap);
        lv_checkbox_set_text(s_cb[i], k_member_names[i]);
        lv_obj_set_style_text_color(s_cb[i], THEME_TEXT, 0);
        lv_obj_set_style_text_font(s_cb[i], compact ? &lv_font_montserrat_18 : &lv_font_montserrat_20, 0);
        lv_obj_set_style_border_color(s_cb[i], THEME_ACCENT, LV_PART_INDICATOR);
        lv_obj_set_style_border_width(s_cb[i], 2, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(s_cb[i], THEME_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (s_member_sel[i]) lv_obj_add_state(s_cb[i], LV_STATE_CHECKED);
        lv_obj_add_event_cb(s_cb[i], member_cb_changed, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
        lv_group_add_obj(s_main_group, s_cb[i]);
    }

    lv_obj_t *mbtn = lv_button_create(cb_wrap);
    lv_obj_set_height(mbtn, cb_h - 14);
    lv_obj_set_style_bg_color(mbtn, THEME_PANEL_HI, 0);
    lv_obj_set_style_border_color(mbtn, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(mbtn, 2, 0);
    lv_obj_set_style_radius(mbtn, 8, 0);
    lv_obj_set_style_pad_hor(mbtn, 12, 0);
    lv_obj_add_event_cb(mbtn, mode_btn_cb, LV_EVENT_CLICKED, NULL);
    s_mode_lbl = lv_label_create(mbtn);
    lv_label_set_text(s_mode_lbl, "Mode: CORE");
    lv_obj_set_style_text_color(s_mode_lbl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(s_mode_lbl, compact ? &lv_font_montserrat_16 : &lv_font_montserrat_18, 0);
    lv_obj_center(s_mode_lbl);
    lv_group_add_obj(s_main_group, mbtn);

    s_status_lbl = lv_label_create(cbar);
    lv_label_set_text(s_status_lbl, "CONNECTING...");
    lv_obj_set_style_text_color(s_status_lbl, THEME_P4_ACCENT, 0);
    lv_obj_set_style_text_font(s_status_lbl, &lv_font_montserrat_18, 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_RIGHT_MID, 0, 0);

    /* ── Scrollable Chat Log ── */
    s_log_box = lv_obj_create(s_scr);
    lv_obj_set_style_bg_color(s_log_box, THEME_BG, 0);
    lv_obj_set_style_border_color(s_log_box, THEME_BORDER, 0);
    lv_obj_set_style_border_width(s_log_box, 1, 0);
    lv_obj_set_style_radius(s_log_box, 10, 0);
    lv_obj_set_style_pad_all(s_log_box, 12, 0);
    lv_obj_set_style_pad_row(s_log_box, 10, 0);
    lv_obj_set_flex_flow(s_log_box, LV_FLEX_FLOW_COLUMN);

    /* ── Quick Prompts Row ── */
    s_quick_row = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_quick_row);
    lv_obj_set_flex_flow(s_quick_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_quick_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_quick_row, 10, 0);

    static const struct { const char *lbl; const char *prompt; } k_quicks[] = {
        { "Say Hi!",         "Hey everyone, introduce yourselves and report your role!" },
        { "D&D Quest",       "You enter a rain-soaked neon tavern in the undercity. A hooded courier slides an encrypted datachip across your table. What do you do?" },
        { "Explore Ideas",   "Let's brainstorm one cool project we can build together on this cluster." },
        { "Mute Sysinfo",    "check system info" },
        { "Mute Notes",      "read my notes" },
    };
    for (size_t i = 0; i < sizeof(k_quicks) / sizeof(k_quicks[0]); i++) {
        lv_obj_t *qb = lv_button_create(s_quick_row);
        lv_obj_set_height(qb, compact ? 34 : 38);
        lv_obj_set_style_bg_color(qb, THEME_PANEL_HI, 0);
        lv_obj_set_style_border_color(qb, THEME_BORDER, 0);
        lv_obj_set_style_border_width(qb, 1, 0);
        lv_obj_set_style_radius(qb, 8, 0);
        lv_obj_set_style_pad_hor(qb, 14, 0);
        lv_obj_add_event_cb(qb, quick_btn_cb, LV_EVENT_CLICKED, (void *)k_quicks[i].prompt);
        lv_obj_t *ql = lv_label_create(qb);
        lv_label_set_text(ql, k_quicks[i].lbl);
        lv_obj_set_style_text_color(ql, THEME_TEXT, 0);
        lv_obj_set_style_text_font(ql, &lv_font_montserrat_16, 0);
        lv_obj_center(ql);
    }

    /* ── Bottom Input Dock ── */
    s_dock = lv_obj_create(s_scr);
    lv_obj_set_style_bg_color(s_dock, THEME_BAR, 0);
    lv_obj_set_style_border_color(s_dock, THEME_BORDER, 0);
    lv_obj_set_style_border_side(s_dock, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(s_dock, 2, 0);
    lv_obj_set_style_radius(s_dock, 0, 0);
    lv_obj_set_style_pad_hor(s_dock, 12, 0);
    lv_obj_set_style_pad_ver(s_dock, 8, 0);
    lv_obj_clear_flag(s_dock, LV_OBJ_FLAG_SCROLLABLE);

    int send_w = compact ? 100 : 124;
    int keys_w = compact ? 106 : 128;
    int inp_h  = compact ? 36 : 46;

    s_input_ta = lv_textarea_create(s_dock);
    lv_obj_set_size(s_input_ta, s_width - send_w - keys_w - 44, inp_h);
    lv_obj_align(s_input_ta, LV_ALIGN_LEFT_MID, 0, 0);
    lv_textarea_set_one_line(s_input_ta, true);
    lv_textarea_set_placeholder_text(s_input_ta, "Tap to type a message to the cluster...");
    lv_obj_set_style_bg_color(s_input_ta, THEME_BG, 0);
    lv_obj_set_style_border_color(s_input_ta, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(s_input_ta, 2, 0);
    lv_obj_set_style_text_color(s_input_ta, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_input_ta, &lv_font_montserrat_20, 0);
    lv_obj_add_event_cb(s_input_ta, input_ta_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(s_input_ta, input_ta_cb, LV_EVENT_READY, NULL);
    lv_group_add_obj(s_main_group, s_input_ta);

    lv_obj_t *kb = lv_button_create(s_dock);
    lv_obj_set_size(kb, keys_w, inp_h);
    lv_obj_align(kb, LV_ALIGN_RIGHT_MID, -(send_w + 10), 0);
    lv_obj_set_style_bg_color(kb, THEME_PANEL_HI, 0);
    lv_obj_set_style_border_color(kb, THEME_BORDER, 0);
    lv_obj_set_style_border_width(kb, 1, 0);
    lv_obj_set_style_radius(kb, 8, 0);
    lv_obj_add_event_cb(kb, keys_btn_cb, LV_EVENT_CLICKED, NULL);
    s_keys_lbl = lv_label_create(kb);
    lv_label_set_text(s_keys_lbl, "Keys");
    lv_obj_set_style_text_color(s_keys_lbl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_keys_lbl, &lv_font_montserrat_18, 0);
    lv_obj_center(s_keys_lbl);

    s_send_btn = lv_button_create(s_dock);
    lv_obj_set_size(s_send_btn, send_w, inp_h);
    lv_obj_align(s_send_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_send_btn, THEME_ACCENT, 0);
    lv_obj_set_style_radius(s_send_btn, 8, 0);
    lv_obj_add_event_cb(s_send_btn, send_btn_cb, LV_EVENT_CLICKED, NULL);
    s_send_lbl = lv_label_create(s_send_btn);
    lv_label_set_text(s_send_lbl, "Send");
    lv_obj_set_style_text_color(s_send_lbl, lv_color_black(), 0);
    lv_obj_set_style_text_font(s_send_lbl, &lv_font_montserrat_20, 0);
    lv_obj_center(s_send_lbl);

    /* ── Docked On-Screen Keyboard (hidden by default) ── */
    s_main_kbd = lv_keyboard_create(s_scr);
    lv_keyboard_set_textarea(s_main_kbd, s_input_ta);
    lv_obj_add_event_cb(s_main_kbd, main_kbd_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_main_kbd, main_kbd_cb, LV_EVENT_CANCEL, NULL);

    layout_main_panes();
    lv_group_focus_obj(s_input_ta);
}

/* ── Input Polling (USB Keyboard + Gamepad) ─────────────────────────────── */

static void poll_inputs(void)
{
    papp_input_event_t ev;
    while (papp_input_poll_event(&ev)) {
        if (ev.type != PAPP_EV_KEY_DOWN) continue;
        if (ev.code == 0x29) { /* Escape */
            if (s_modal_bg) close_modal();
            else if (s_osk_visible) set_osk(false);
            else s_quit = true;
            continue;
        }
        if (ev.code == 0x28 || ev.code == 0x58) { /* Enter */
            if (s_modal_bg && s_modal_is_save) save_confirm_cb(NULL);
            else if (!s_modal_bg && s_input_ta && lv_textarea_get_text(s_input_ta)[0]) send_btn_cb(NULL);
            else key_push(LV_KEY_ENTER);
        } else if (ev.code == 0x2A) key_push(LV_KEY_BACKSPACE);
        else if (ev.code == 0x2B) key_push(LV_KEY_NEXT);
        else if (ev.code == 0x4F) key_push(LV_KEY_RIGHT);
        else if (ev.code == 0x50) key_push(LV_KEY_LEFT);
        else if (ev.code == 0x51) key_push(LV_KEY_DOWN);
        else if (ev.code == 0x52) key_push(LV_KEY_UP);
        else if (ev.text >= 32 && ev.text <= 126) key_push((uint32_t)ev.text);
    }

    papp_gamepad_t pad = {0};
    uint32_t btns = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    uint32_t pressed = btns & ~s_prev_pad;
    s_prev_pad = btns;

    if (pressed & PAPP_BTN_LEFT)  key_push(LV_KEY_PREV);
    if (pressed & PAPP_BTN_RIGHT) key_push(LV_KEY_NEXT);
    if (pressed & PAPP_BTN_UP)    key_push(LV_KEY_PREV);
    if (pressed & PAPP_BTN_DOWN)  key_push(LV_KEY_NEXT);
    if (pressed & PAPP_BTN_A)     key_push(LV_KEY_ENTER);
    if (pressed & PAPP_BTN_X && !s_modal_bg) set_osk(!s_osk_visible);
    if (pressed & PAPP_BTN_Y && !s_modal_bg) queue_cmd(CMD_POLL, NULL, NULL);
    if (pressed & PAPP_BTN_B) {
        if (s_modal_bg) close_modal();
        else if (s_osk_visible) set_osk(false);
        else s_quit = true;
    }
}

/* ── Main Entry Point ───────────────────────────────────────────────────── */

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    s_fs = papp_fs();
    s_net = papp_net();
    s_mu = papp_mutex_create(false);

    papp_disp_info_t info = {0};
    if (papp_disp_info(&info) && info.width >= 320 && info.height >= 240) {
        s_width = info.width;
        s_height = info.height;
    }
    s_mouse_x = s_width / 2;
    s_mouse_y = s_height / 2;

    papp_surface_cfg_t scfg = {
        .width = (uint16_t)s_width,
        .height = (uint16_t)s_height,
        .format = PAPP_PIXFMT_RGB565,
        .scale = PAPP_SCALE_FIT_ASPECT,
        .buffers = 1,
    };
    s_surface = papp_disp_surface_create(&scfg);
    if (!s_surface) return 1;
    void *fb = papp_disp_lock(s_surface, &s_stride);
    if (!fb || s_stride < s_width) {
        papp_disp_surface_destroy(s_surface);
        return 1;
    }

    load_cfg();

    lv_init();
    lv_tick_set_cb(tick_ms);
    s_display = lv_display_create(s_width, s_height);
    lv_display_set_default(s_display);
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_display, fb, NULL,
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

    /* Software cursor arrow for USB mouse */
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
    lv_indev_set_cursor(s_mouse_indev, s_mouse_cursor);

    build_screen();
    lv_indev_set_group(s_keypad_indev, s_main_group);
    lv_screen_load(s_scr);

    papp_thread_cfg_t tc = {
        .name = "chat_net",
        .stack_size = 12288,
        .prio = PAPP_PRIO_NORMAL,
        .core = -1,
    };
    s_worker = papp_thread_create(chat_worker, NULL, &tc);

    while (!papp_exit_requested() && !s_quit) {
        poll_inputs();

        if (s_state_dirty) {
            sync_ui_from_state();
        }
        if (s_saved_dirty) {
            s_saved_dirty = false;
            populate_load_list();
        }
        if (s_toast_dirty) {
            char msg[96];
            papp_mutex_lock(s_mu);
            snprintf(msg, sizeof(msg), "%s", s_toast_msg);
            s_toast_dirty = false;
            papp_mutex_unlock(s_mu);
            if (s_status_lbl && msg[0]) {
                lv_label_set_text(s_status_lbl, msg);
            }
        }

        uint32_t wait = lv_timer_handler();
        papp_delay_ms(wait > 12 ? 12 : wait ? wait : 1);
    }

    s_quit = true;
    /* Wait generously so any in-flight HTTP call finishes before we tear down LVGL & mutex */
    bool joined = true;
    if (s_worker) joined = (papp_thread_join(s_worker, 8000, NULL) == 0);
    close_modal();
    lv_deinit();
    if (joined && s_mu) papp_mutex_destroy(s_mu);
    papp_disp_surface_destroy(s_surface);
    return 0;
}
