/*
 * VoicePad — Hybrid Cluster Voice Dictator & Neural TTS Reader for Winter & Tessa.
 *
 * Forked from muEdit (GPL-3.0-or-later) and extended with PAPP2 CLST / MICR / AUDI
 * hybrid compute integration:
 *   - Dictate: captures local mic (Winter-5 ES7210 / USB mic) or automatically
 *     pulls live 16 kHz audio from a cluster peer with CAP_MIC (e.g. Tessa-S31
 *     borrowing Winter-5's ES7210 over Wi-Fi 6), then runs Whisper-Tiny STT on
 *     tools/pcompute_host.py (or standalone ESP32 fallback when offline).
 *   - Read: streams sentence-by-sentence neural TTS (Piper VITS ONNX on host,
 *     or standalone on-ESP32 formant synthesis when offline) to ES8311 speaker.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>

#include "papp/papp.h"
#include "lvgl.h"
#include "src/misc/lv_text.h"

PAPP_MANIFEST(.id = "tool.voicepad", .name = "VoicePad", .version = PAPP_APP_VERSION,
              .main_stack = 32768);

#define TEXT_LIMIT (512u * 1024u)
#define PATH_CAP 512
#define KEY_QUEUE_CAP 24
#define UNDO_LIMIT 24
#define UNDO_BYTES_LIMIT (1024u * 1024u)
#define LINE_NUMBER_TEXT_LIMIT (128u * 1024u)
#define TOOLBAR_BUTTON_COUNT 24
#define VOICEPAD_CFG_PATH "/sd/config/voicepad.cfg"
#define EDITOR_FONT (&lv_font_unscii_16)
#define VOICE_RPC_MAX (384u * 1024u)

/* Packed cluster RPC structs matching components/lx_cluster/include/lx_cluster.h */
typedef struct __attribute__((packed)) {
    uint32_t max_ms;
    uint32_t sample_rate;
    uint16_t silence_ms;
    uint16_t gain_db;
} vp_mic_rec_req_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint32_t sample_count;
    uint16_t peak_abs;
    uint16_t vad_triggered;
} vp_mic_rec_resp_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint32_t flags;
} vp_stt_req_t;

typedef struct __attribute__((packed)) {
    uint16_t engine_id;
    uint16_t confidence;
    uint32_t text_len;
} vp_stt_resp_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint16_t speed_pct;
    uint16_t voice_id;
} vp_tts_req_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint32_t sample_count;
    uint16_t engine_id;
    uint16_t reserved;
} vp_tts_resp_hdr_t;

static papp_surface_t *s_surface;
static lv_display_t *s_display;
static lv_indev_t *s_touch;
static lv_indev_t *s_mouse_indev;
static lv_indev_t *s_keypad;
static lv_group_t *s_main_group;
static lv_obj_t *s_toolbar_buttons[TOOLBAR_BUTTON_COUNT];
static unsigned s_toolbar_button_count;
static lv_group_t *s_save_group;
static lv_group_t *s_overwrite_group;
static lv_obj_t *s_main_root;
static lv_obj_t *s_save_root;
static lv_obj_t *s_textarea;
static lv_obj_t *s_editor_row;
static lv_obj_t *s_line_gutter;
static lv_obj_t *s_line_numbers;
static lv_obj_t *s_keyboard;
static lv_obj_t *s_save_path;
static lv_obj_t *s_save_keyboard;
static lv_obj_t *s_overwrite_dialog;
static lv_obj_t *s_overwrite_path_label;
static lv_obj_t *s_path_label;
static lv_obj_t *s_app_label;
static lv_obj_t *s_status_label;
static lv_obj_t *s_mouse_cursor;
static lv_obj_t *s_position_label;
static lv_obj_t *s_dictate_btn;
static lv_obj_t *s_dictate_lbl;
static lv_obj_t *s_mode_btn;
static lv_obj_t *s_mode_lbl;
static lv_obj_t *s_vad_btn;
static lv_obj_t *s_vad_lbl;
static lv_obj_t *s_read_btn;
static lv_obj_t *s_read_lbl;
static lv_obj_t *s_ask_btn;
static lv_obj_t *s_ask_lbl;
static lv_obj_t *s_persona_btn;
static lv_obj_t *s_persona_lbl;
static lv_obj_t *s_settings_dialog;
static lv_group_t *s_settings_group;
static lv_obj_t *s_mic_gain_slider;
static lv_obj_t *s_mic_gain_lbl;
static lv_obj_t *s_vad_ms_slider;
static lv_obj_t *s_vad_ms_lbl;
static lv_obj_t *s_tts_speed_slider;
static lv_obj_t *s_tts_speed_lbl;
static lv_obj_t *s_set_mode_btn;
static lv_obj_t *s_set_mode_lbl;
static lv_obj_t *s_set_vad_btn;
static lv_obj_t *s_set_vad_lbl;
static lv_obj_t *s_find_root;
static lv_obj_t *s_find_text;
static lv_obj_t *s_find_keyboard;
static lv_group_t *s_find_group;
static const papp_if_fs_t *s_fs;
static const papp_if_clst_t *s_clst;

static int s_width = 800;
static int s_height = 480;
static int s_stride;
static bool s_quit;
static bool s_dirty;
static bool s_suppress_change;
static bool s_pad_mouse_click_pending;
static bool s_mouse_click_pending;
static bool s_mouse_left_down;
static bool s_line_numbers_dirty;
static int s_mouse_x, s_mouse_y;
static char s_path[PATH_CAP];
static char s_overwrite_path[PATH_CAP];
static uint32_t s_keys[KEY_QUEUE_CAP];
static int s_key_count;
static uint32_t s_last_key;
static bool s_key_down;
static uint32_t s_previous_buttons;
static uint32_t s_repeat_button;
static int64_t s_repeat_at;
static uint32_t s_pad_pointer_at;
static uint32_t s_pad_pointer_tick;
static int32_t s_pad_pointer_remainder_x;
static int32_t s_pad_pointer_remainder_y;
static uint32_t s_cursor_active_at;
static uint32_t s_line_numbers_update_at;
static char *s_undo[UNDO_LIMIT];
static size_t s_undo_len[UNDO_LIMIT];
static size_t s_undo_bytes;
static int s_undo_count;
static int s_undo_pos;
static char *s_clipboard;
static size_t s_clipboard_len;
static bool s_insert_mode = true;
static char s_search[128];
static bool s_selecting;
static uint32_t s_selection_anchor;

/* Async voice worker state & user settings */
enum { VOICE_IDLE = 0, VOICE_DICTATING = 1, VOICE_READING = 2, VOICE_ASKING = 3 };
static const char *const k_persona_ids[]    = { "winter", "tessa", "ops_raw" };
static const char *const k_persona_labels[] = { "Winter", "Tessa", "Raw" };
static int s_persona_idx = 0;
static papp_mutex_t *s_voice_mu;
static papp_thread_t *s_voice_thread;
static volatile int s_voice_mode = VOICE_IDLE;
static volatile bool s_voice_cancel;
static volatile bool s_voice_stop_rec;
static volatile bool s_voice_done;
static volatile bool s_dictate_cont = false;   /* false=10s short note, true=Continuous */
static volatile bool s_vad_enabled  = true;    /* true=Quit on silence, false=Manual/Timer */
static volatile int  s_mic_gain_db  = 24;      /* 0..36 dB hardware PGA gain */
static volatile int  s_vad_silence_ms = 1100;  /* 500..3000 ms silence stop */
static volatile int  s_tts_speed_pct  = 100;   /* 75..150 % Piper TTS speed */
static bool s_voice_status_dirty;
static char s_voice_status[160];
static bool s_voice_insert_ready;
static char s_voice_insert_buf[4096];
static char *s_tts_text_copy;
static char s_cluster_badge[96] = "Cluster: checking...";
static uint32_t s_cluster_poll_at;

typedef enum { ACT_NONE, ACT_OPEN, ACT_NEW, ACT_EXIT } pending_action_t;
static pending_action_t s_pending_action;

static uint32_t tick_ms(void) { return (uint32_t)(papp_time_us() / 1000u); }

static void voice_post_status(const char *msg)
{
    if (!s_voice_mu) return;
    papp_mutex_lock(s_voice_mu);
    snprintf(s_voice_status, sizeof(s_voice_status), "%s", msg ? msg : "");
    s_voice_status_dirty = true;
    papp_mutex_unlock(s_voice_mu);
}

static void flush_display(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    (void)area;
    (void)pixels;
    if (lv_display_flush_is_last(display)) (void)papp_disp_present(s_surface);
    lv_display_flush_ready(display);
}

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    papp_touch_point_t point;
    if (papp_disp_touch(s_surface, &point, 1) > 0) {
        data->point.x = point.x;
        data->point.y = point.y;
        data->state = LV_INDEV_STATE_PRESSED;
        return;
    }
    data->state = LV_INDEV_STATE_RELEASED;
}

static void mouse_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_cursor_active_at && tick_ms() - s_cursor_active_at > 1500)
        lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
    data->point.x = s_mouse_x;
    data->point.y = s_mouse_y;
    data->state = (s_mouse_left_down || s_mouse_click_pending || s_pad_mouse_click_pending)
                      ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = false;
    s_mouse_click_pending = false;
    s_pad_mouse_click_pending = false;
}

static void process_mouse(void)
{
    papp_mouse_t mouse = {0};
    bool available = papp_input_mouse(&mouse) && mouse.connected;
    s_mouse_left_down = available && (mouse.buttons & PAPP_MOUSE_LEFT) != 0;
    if (!available) return;

    if (mouse.dx || mouse.dy) {
        int64_t next_x = (int64_t)s_mouse_x + (int64_t)mouse.dx * 2;
        int64_t next_y = (int64_t)s_mouse_y + (int64_t)mouse.dy * 2;
        s_mouse_x = (int)(next_x < 0 ? 0 : next_x >= s_width ? s_width - 1 : next_x);
        s_mouse_y = (int)(next_y < 0 ? 0 : next_y >= s_height ? s_height - 1 : next_y);
        lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
        s_cursor_active_at = tick_ms();
        lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
        lv_obj_move_foreground(s_mouse_cursor);
    }
    if (s_mouse_left_down || (mouse.clicks & PAPP_MOUSE_LEFT)) {
        lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
        s_cursor_active_at = tick_ms();
    }
    if (mouse.clicks & PAPP_MOUSE_LEFT) s_mouse_click_pending = true;
}

static void key_push(uint32_t key)
{
    if (s_key_count < KEY_QUEUE_CAP) s_keys[s_key_count++] = key;
}

static void keypad_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_key_down) {
        s_key_down = false;
        data->state = LV_INDEV_STATE_RELEASED;
    } else if (s_key_count > 0) {
        s_last_key = s_keys[0];
        memmove(s_keys, s_keys + 1, (size_t)--s_key_count * sizeof(s_keys[0]));
        s_key_down = true;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->key = s_last_key;
    data->continue_reading = s_key_down || s_key_count > 0;
}

static void set_status(const char *message)
{
    if (s_status_label) lv_label_set_text(s_status_label, message ? message : "");
}

static void set_path(const char *path)
{
    if (!path) path = "Untitled";
    snprintf(s_path, sizeof(s_path), "%s", path);
    if (s_path_label) lv_label_set_text(s_path_label, s_path);
}

static size_t utf8_chars(const char *text)
{
    size_t count = 0;
    for (const unsigned char *p = (const unsigned char *)text; p && *p; ++p)
        if ((*p & 0xC0) != 0x80) ++count;
    return count;
}

static size_t utf8_offset(const char *text, size_t char_index)
{
    size_t chars = 0, bytes = 0;
    const unsigned char *p = (const unsigned char *)text;
    while (p && p[bytes] && chars < char_index) {
        unsigned char c = p[bytes];
        size_t step = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 :
                      (c & 0xF8) == 0xF0 ? 4 : 1;
        bytes += step;
        ++chars;
    }
    return bytes;
}

static void undo_reset(const char *text)
{
    for (int i = 0; i < s_undo_count; ++i) free(s_undo[i]);
    s_undo_count = 0;
    s_undo_pos = -1;
    s_undo_bytes = 0;
    size_t n = text ? strlen(text) : 0;
    if (n + 1 > UNDO_BYTES_LIMIT) return;
    s_undo[0] = strdup(text ? text : "");
    if (!s_undo[0]) return;
    s_undo_len[0] = n;
    s_undo_count = 1;
    s_undo_pos = 0;
    s_undo_bytes = n + 1;
}

static void undo_record(const char *text)
{
    size_t n = strlen(text);
    if (n + 1 > UNDO_BYTES_LIMIT) return;
    if (s_undo_pos >= 0 && s_undo_pos < s_undo_count &&
        s_undo_len[s_undo_pos] == n && !memcmp(s_undo[s_undo_pos], text, n + 1)) return;
    while (s_undo_count > s_undo_pos + 1) {
        --s_undo_count;
        s_undo_bytes -= s_undo_len[s_undo_count] + 1;
        free(s_undo[s_undo_count]);
    }
    while (s_undo_count >= UNDO_LIMIT || s_undo_bytes + n + 1 > UNDO_BYTES_LIMIT) {
        if (s_undo_count <= 1) break;
        s_undo_bytes -= s_undo_len[0] + 1;
        free(s_undo[0]);
        memmove(s_undo, s_undo + 1, (size_t)(s_undo_count - 1) * sizeof(s_undo[0]));
        memmove(s_undo_len, s_undo_len + 1, (size_t)(s_undo_count - 1) * sizeof(s_undo_len[0]));
        --s_undo_count;
        --s_undo_pos;
    }
    if (s_undo_count >= UNDO_LIMIT || s_undo_bytes + n + 1 > UNDO_BYTES_LIMIT) return;
    char *copy = strdup(text);
    if (!copy) return;
    s_undo[s_undo_count] = copy;
    s_undo_len[s_undo_count] = n;
    s_undo_bytes += n + 1;
    s_undo_pos = s_undo_count++;
}

static void update_position(void)
{
    if (!s_position_label || !s_textarea) return;
    const char *text = lv_textarea_get_text(s_textarea);
    uint32_t cursor = lv_textarea_get_cursor_pos(s_textarea);
    uint32_t line = 1, column = 1;
    size_t bytes = 0;
    for (uint32_t i = 0; text[bytes] && i < cursor; ++i) {
        unsigned char c = (unsigned char)text[bytes];
        size_t step = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 :
                      (c & 0xF8) == 0xF0 ? 4 : 1;
        if (c == '\n') { ++line; column = 1; }
        else ++column;
        bytes += step;
    }
    char buf[192];
    snprintf(buf, sizeof(buf), "Ln %u:%u | %u ch | %s",
             (unsigned)line, (unsigned)column, (unsigned)strlen(text), s_cluster_badge);
    lv_label_set_text(s_position_label, buf);
}

static void sync_line_number_scroll(void)
{
    if (!s_textarea || !s_line_gutter) return;
    lv_obj_scroll_to_y(s_line_gutter, lv_obj_get_scroll_y(s_textarea), LV_ANIM_OFF);
}

static void update_line_numbers(void)
{
    if (!s_textarea || !s_line_numbers || !s_editor_row) return;

    const char *text = lv_textarea_get_text(s_textarea);
    size_t logical_lines = 1;
    for (const char *p = text; *p; ++p) if (*p == '\n') ++logical_lines;

    unsigned digits = 1;
    for (size_t n = logical_lines; n >= 10; n /= 10) ++digits;
    if (digits < 2) digits = 2;
    int32_t digit_width = lv_font_get_glyph_width(EDITOR_FONT, '0', '0');
    if (digit_width < 1) digit_width = 8;
    lv_obj_set_width(s_line_gutter, digits * digit_width + 18);
    lv_obj_update_layout(s_editor_row);

    int32_t text_width = lv_obj_get_content_width(s_textarea);
    if (text_width < 40) text_width = 40;
    int32_t line_height = lv_font_get_line_height(EDITOR_FONT);
    if (line_height < 1) line_height = 1;
    int32_t line_space = lv_obj_get_style_text_line_space(s_textarea, LV_PART_MAIN);
    int32_t row_stride = line_height + line_space;
    if (row_stride < 1) row_stride = 1;
    lv_obj_set_style_text_line_space(s_line_numbers, line_space, 0);

    char *numbers = malloc(LINE_NUMBER_TEXT_LIMIT);
    if (!numbers) {
        lv_label_set_text(s_line_numbers, "");
        s_line_numbers_dirty = false;
        return;
    }
    size_t used = 0;
    size_t line_number = 1;
    const char *line = text;
    bool truncated = false;
    for (;;) {
        const char *end = strchr(line, '\n');
        size_t bytes = end ? (size_t)(end - line) : strlen(line);
        char *line_text = malloc(bytes + 1);
        if (!line_text) break;
        memcpy(line_text, line, bytes);
        line_text[bytes] = '\0';

        lv_point_t measured = {0};
        if (bytes)
            lv_text_get_size(&measured, line_text, EDITOR_FONT, 0, line_space,
                             text_width, LV_TEXT_FLAG_NONE);
        free(line_text);
        size_t visual_rows = bytes && measured.y > 0
            ? (size_t)(measured.y + line_space + row_stride - 1) / (size_t)row_stride : 1;
        if (!visual_rows) visual_rows = 1;

        for (size_t row = 0; row < visual_rows; ++row) {
            int written = row == 0
                ? snprintf(numbers + used, LINE_NUMBER_TEXT_LIMIT - used, "%0*zu\n",
                           (int)digits, line_number)
                : snprintf(numbers + used, LINE_NUMBER_TEXT_LIMIT - used, "\n");
            if (written < 0 || (size_t)written >= LINE_NUMBER_TEXT_LIMIT - used) {
                truncated = true;
                break;
            }
            used += (size_t)written;
        }
        if (truncated || !end) break;
        ++line_number;
        line = end + 1;
    }
    if (truncated && used + 5 < LINE_NUMBER_TEXT_LIMIT) {
        memcpy(numbers + used, "...\n", 5);
        used += 4;
    }
    numbers[used] = '\0';
    lv_label_set_text(s_line_numbers, numbers);
    free(numbers);
    s_line_numbers_dirty = false;
    sync_line_number_scroll();
}

static void schedule_line_numbers(void)
{
    s_line_numbers_dirty = true;
    s_line_numbers_update_at = tick_ms() + 180;
}

static void editor_scroll_event(lv_event_t *event)
{
    (void)event;
    sync_line_number_scroll();
}

/* ── Cluster Status Badge & Hybrid Voice Engine ─────────────────────────── */

static void refresh_cluster_badge(void)
{
    if (!s_clst) {
        snprintf(s_cluster_badge, sizeof(s_cluster_badge), "Local only");
        return;
    }
    papp_cluster_node_t self = {0};
    s_clst->self_info(&self);
    int np = s_clst->peer_count();
    char host_name[28] = "";
    char mic_name[28] = "";

    if ((self.caps & PAPP_CLST_CAP_MIC) || papp_mic_sample_rate() > 0)
        snprintf(mic_name, sizeof(mic_name), "Local");

    for (int i = 0; i < np; i++) {
        papp_cluster_node_t p = {0};
        if (s_clst->get_peer(i, &p) != PAPP_E_OK) continue;
        if (!host_name[0] && (p.caps & PAPP_CLST_CAP_VOICE_AI))
            snprintf(host_name, sizeof(host_name), "%s", p.name);
        if (!mic_name[0] && (p.caps & PAPP_CLST_CAP_MIC))
            snprintf(mic_name, sizeof(mic_name), "%s", p.name);
    }

    if (host_name[0]) {
        snprintf(s_cluster_badge, sizeof(s_cluster_badge), "HYBRID:%s | Mic:%s",
                 host_name, mic_name[0] ? mic_name : "none");
    } else {
        snprintf(s_cluster_badge, sizeof(s_cluster_badge), "ESP32 %dN | Mic:%s",
                 np + 1, mic_name[0] ? mic_name : "none");
    }
}

static void save_voice_prefs(void)
{
    if (!s_fs || !s_fs->open || !s_fs->write || !s_fs->close) return;
    if (s_fs->mkdir) (void)s_fs->mkdir("/sd/config");
    papp_file_t *f = s_fs->open(VOICEPAD_CFG_PATH, "wb");
    if (!f) return;
    char buf[160];
    int n = snprintf(buf, sizeof(buf),
                     "cont=%d\nvad=%d\nmic_gain=%d\nvad_ms=%d\ntts_speed=%d\n",
                     s_dictate_cont ? 1 : 0, s_vad_enabled ? 1 : 0,
                     (int)s_mic_gain_db, (int)s_vad_silence_ms, (int)s_tts_speed_pct);
    if (n > 0) (void)s_fs->write(f, buf, (size_t)n);
    (void)s_fs->close(f);
}

static void load_voice_prefs(void)
{
    if (!s_fs || !s_fs->open || !s_fs->read || !s_fs->close) return;
    papp_file_t *f = s_fs->open(VOICEPAD_CFG_PATH, "rb");
    if (!f) return;
    char buf[256];
    size_t n = s_fs->read(f, buf, sizeof(buf) - 1);
    (void)s_fs->close(f);
    buf[n] = '\0';
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        int v = 0;
        if (sscanf(p, "cont=%d", &v) == 1) s_dictate_cont = (v != 0);
        else if (sscanf(p, "vad=%d", &v) == 1) s_vad_enabled = (v != 0);
        else if (sscanf(p, "mic_gain=%d", &v) == 1) {
            if (v < 0) v = 0;
            if (v > 36) v = 36;
            s_mic_gain_db = v;
        } else if (sscanf(p, "vad_ms=%d", &v) == 1) {
            if (v < 500) v = 500;
            if (v > 3000) v = 3000;
            s_vad_silence_ms = v;
        } else if (sscanf(p, "tts_speed=%d", &v) == 1) {
            if (v < 75) v = 75;
            if (v > 150) v = 150;
            s_tts_speed_pct = v;
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static void update_voice_buttons(void)
{
    int mode = s_voice_mode;
    if (s_dictate_btn && s_dictate_lbl) {
        if (mode == VOICE_DICTATING) {
            lv_label_set_text(s_dictate_lbl, s_voice_stop_rec ? "Stopping" : "Stop Mic");
            lv_obj_set_style_bg_color(s_dictate_btn, lv_color_hex(0xC23232), 0);
        } else {
            lv_label_set_text(s_dictate_lbl, "Dictate");
            lv_obj_set_style_bg_color(s_dictate_btn, lv_color_hex(0x1E7A4C), 0);
        }
    }
    if (s_mode_btn && s_mode_lbl) {
        lv_label_set_text(s_mode_lbl, s_dictate_cont ? "Cont" : "10s");
        lv_obj_set_style_bg_color(s_mode_btn, lv_color_hex(s_dictate_cont ? 0x6E3FA8 : 0x2C5470), 0);
    }
    if (s_vad_btn && s_vad_lbl) {
        lv_label_set_text(s_vad_lbl, s_vad_enabled ? "VAD:On" : "VAD:Off");
        lv_obj_set_style_bg_color(s_vad_btn, lv_color_hex(s_vad_enabled ? 0x246B5A : 0x7A4E1D), 0);
    }
    if (s_set_mode_btn && s_set_mode_lbl) {
        lv_label_set_text(s_set_mode_lbl, s_dictate_cont ? "Mode: Continuous" : "Mode: 10s Note");
        lv_obj_set_style_bg_color(s_set_mode_btn, lv_color_hex(s_dictate_cont ? 0x6E3FA8 : 0x2C5470), 0);
    }
    if (s_set_vad_btn && s_set_vad_lbl) {
        lv_label_set_text(s_set_vad_lbl, s_vad_enabled ? "Quit on Silence: ON" : "Quit on Silence: OFF");
        lv_obj_set_style_bg_color(s_set_vad_btn, lv_color_hex(s_vad_enabled ? 0x246B5A : 0x7A4E1D), 0);
    }
    if (s_read_btn && s_read_lbl) {
        if (mode == VOICE_READING) {
            lv_label_set_text(s_read_lbl, "Stop TTS");
            lv_obj_set_style_bg_color(s_read_btn, lv_color_hex(0xC26A1E), 0);
        } else {
            lv_label_set_text(s_read_lbl, "Read");
            lv_obj_set_style_bg_color(s_read_btn, lv_color_hex(0x1B6DA8), 0);
        }
    }
    if (s_ask_btn && s_ask_lbl) {
        if (mode == VOICE_ASKING) {
            lv_label_set_text(s_ask_lbl, "Stop AI");
            lv_obj_set_style_bg_color(s_ask_btn, lv_color_hex(0xC26A1E), 0);
        } else {
            lv_label_set_text(s_ask_lbl, "Ask AI");
            lv_obj_set_style_bg_color(s_ask_btn, lv_color_hex(0x5E3AA8), 0);
        }
    }
    if (s_persona_btn && s_persona_lbl) {
        lv_label_set_text(s_persona_lbl, k_persona_labels[s_persona_idx]);
        lv_obj_set_style_bg_color(s_persona_btn,
            s_persona_idx == 0 ? lv_color_hex(0x215A7C) :
            s_persona_idx == 1 ? lv_color_hex(0x7A336E) : lv_color_hex(0x3A4550), 0);
    }
}

static void cancel_voice_worker(void)
{
    s_voice_cancel = true;
    s_voice_stop_rec = true;
    if (s_voice_thread) {
        papp_thread_join(s_voice_thread, 4000, NULL);
        s_voice_thread = NULL;
    }
    s_voice_mode = VOICE_IDLE;
    s_voice_done = false;
    s_voice_cancel = false;
    s_voice_stop_rec = false;
    free(s_tts_text_copy);
    s_tts_text_copy = NULL;
    update_voice_buttons();
}

static void queue_voice_text(const char *txt, size_t tlen)
{
    if (!s_voice_mu || !txt || !tlen) return;
    papp_mutex_lock(s_voice_mu);
    if (s_voice_insert_ready && s_voice_insert_buf[0]) {
        size_t cur = strlen(s_voice_insert_buf);
        if (cur + 2 < sizeof(s_voice_insert_buf)) {
            if (s_voice_insert_buf[cur - 1] != ' ' && s_voice_insert_buf[cur - 1] != '\n')
                s_voice_insert_buf[cur++] = ' ';
            size_t avail = sizeof(s_voice_insert_buf) - 1 - cur;
            if (tlen > avail) tlen = avail;
            memcpy(s_voice_insert_buf + cur, txt, tlen);
            s_voice_insert_buf[cur + tlen] = '\0';
        }
    } else {
        if (tlen > sizeof(s_voice_insert_buf) - 1) tlen = sizeof(s_voice_insert_buf) - 1;
        memcpy(s_voice_insert_buf, txt, tlen);
        s_voice_insert_buf[tlen] = '\0';
    }
    if (s_voice_insert_buf[0]) s_voice_insert_ready = true;
    papp_mutex_unlock(s_voice_mu);
}

static int run_stt_chunk(uint8_t *pcm_pkt, uint8_t *stt_resp, uint32_t cap_rate,
                         size_t n_samples, const char *mic_src, int chunk_num, bool cont)
{
    if (!s_clst || n_samples < 1600) return 0;
    char msg[128];
    if (cont)
        snprintf(msg, sizeof(msg), "Cont #%d: transcribing %.1fs (%s)...",
                 chunk_num, (float)n_samples / (float)cap_rate, mic_src);
    else
        snprintf(msg, sizeof(msg), "Transcribing %.1fs audio (%s)...",
                 (float)n_samples / (float)cap_rate, mic_src);
    voice_post_status(msg);

    vp_stt_req_t sreq = { .sample_rate = cap_rate, .flags = 0 };
    memcpy(pcm_pkt, &sreq, sizeof(sreq));
    size_t req_len = sizeof(sreq) + n_samples * sizeof(int16_t);
    size_t resp_len = 0;
    papp_cluster_stat_t st = {0};
    int rc = s_clst->exec(PAPP_CLST_K_STT, pcm_pkt, req_len,
                          stt_resp, 4196, &resp_len,
                          0, PAPP_CLST_F_PREFER_REMOTE, &st);
    if (rc == PAPP_E_OK && resp_len >= sizeof(vp_stt_resp_hdr_t)) {
        vp_stt_resp_hdr_t sh;
        memcpy(&sh, stt_resp, sizeof(sh));
        size_t tlen = resp_len - sizeof(sh);
        if (tlen > 4000) tlen = 4000;
        const char *txt = (const char *)(stt_resp + sizeof(sh));
        size_t slen = strnlen(txt, tlen);
        if (slen > 0) queue_voice_text(txt, slen);
        const char *eng = sh.engine_id == 1 ? "Whisper" : sh.engine_id == 2 ? "Host-STT" : "ESP32-STT";
        if (slen > 0) {
            snprintf(msg, sizeof(msg), "%s (%ums): +%u chars%s",
                     eng, (unsigned)(st.total_us / 1000u), (unsigned)slen,
                     cont && !s_voice_stop_rec ? " | listening..." : "");
        } else {
            snprintf(msg, sizeof(msg), "%s (%ums): no speech%s",
                     eng, (unsigned)(st.total_us / 1000u),
                     cont && !s_voice_stop_rec ? " | listening..." : "");
        }
        voice_post_status(msg);
        return (int)slen;
    }
    voice_post_status("STT failed (check cluster connection).");
    return -1;
}

static int dictate_worker_fn(void *arg)
{
    (void)arg;
    uint8_t *pcm_pkt = (uint8_t *)papp_alloc(VOICE_RPC_MAX, 0, 16);
    uint8_t *stt_resp = (uint8_t *)malloc(4200);
    if (!pcm_pkt || !stt_resp) {
        voice_post_status("Dictate: out of memory");
        free(stt_resp);
        papp_free(pcm_pkt);
        s_voice_done = true;
        return 0;
    }

    int open_gain = s_mic_gain_db;
    uint32_t local_sr = 0;
    papp_mic_stream_t *ms = papp_mic_open(open_gain, &local_sr);
    bool use_local = (ms && local_sr >= 8000);
    int chunk_num = 0;

    if (use_local) {
        size_t chunk_in = (size_t)(local_sr / 50u);
        if (chunk_in < 160) chunk_in = 160;
        if (chunk_in > 2048) chunk_in = 2048;
        int16_t *in_buf = (int16_t *)malloc(chunk_in * sizeof(int16_t));
        if (in_buf) {
            uint32_t decim = local_sr / 16000u;
            if (decim < 1) decim = 1;
            bool exact = (decim * 16000u == local_sr);
            size_t max_samp = (VOICE_RPC_MAX - sizeof(vp_stt_req_t)) / sizeof(int16_t);
            if (max_samp > 16000u * 10u) max_samp = 16000u * 10u; /* 10s per chunk */

            /* Discard initial 60 ms ADC settle */
            for (int w = 0; w < 3; w++) papp_mic_read(ms, in_buf, chunk_in, 40);

            do {
                /* If user adjusted Mic Gain slider between continuous chunks, reopen cleanly */
                if (s_mic_gain_db != open_gain) {
                    papp_mic_close(ms);
                    open_gain = s_mic_gain_db;
                    ms = papp_mic_open(open_gain, &local_sr);
                    if (!ms || local_sr < 8000) break;
                    for (int w = 0; w < 3; w++) papp_mic_read(ms, in_buf, chunk_in, 40);
                }

                chunk_num++;
                bool cont = s_dictate_cont;
                bool vad_on = s_vad_enabled;
                uint32_t sil_limit_ms = (uint32_t)s_vad_silence_ms;
                int16_t *dst_pcm = (int16_t *)(pcm_pkt + sizeof(vp_stt_req_t));
                size_t n_samples = 0;
                int32_t dc_x1 = 0, dc_y1 = 0;
                uint32_t noise_sum = 0, noise_frames = 0, noise_floor = 120;
                uint32_t speech_ms = 0, quiet_ms = 0;
                bool speech_started = false;
                uint32_t meter_peak = 0;
                int64_t t_start = papp_time_us();
                int64_t t_end = t_start + 10000000LL; /* 10 seconds */
                int64_t t_next_ui = t_start;

                while (!s_voice_cancel && !s_voice_stop_rec && !papp_exit_requested() &&
                       n_samples < max_samp && papp_time_us() < t_end) {
                    size_t got = papp_mic_read(ms, in_buf, chunk_in, 50);
                    if (!got) continue;
                    for (size_t i = 0; i < got; i++) {
                        int32_t x = in_buf[i];
                        int32_t y = x - dc_x1 + ((dc_y1 * 253) >> 8);
                        dc_x1 = x; dc_y1 = y;
                        if (y > 32767) y = 32767;
                        if (y < -32768) y = -32768;
                        in_buf[i] = (int16_t)y;
                    }
                    uint64_t abs_sum = 0;
                    size_t prod = 0;
                    if (exact) {
                        for (size_t i = 0; i + decim <= got && n_samples < max_samp; i += decim) {
                            int32_t acc = 0;
                            for (uint32_t d = 0; d < decim; d++) acc += in_buf[i + d];
                            int16_t s = (int16_t)(acc / (int32_t)decim);
                            dst_pcm[n_samples++] = s;
                            uint32_t a = (uint32_t)(s < 0 ? -s : s);
                            if (a > meter_peak) meter_peak = a;
                            abs_sum += a;
                            prod++;
                        }
                    } else {
                        size_t out_c = (got * 16000u) / local_sr;
                        for (size_t j = 0; j < out_c && n_samples < max_samp; j++) {
                            int16_t s = in_buf[(j * got) / (out_c ? out_c : 1)];
                            dst_pcm[n_samples++] = s;
                            uint32_t a = (uint32_t)(s < 0 ? -s : s);
                            if (a > meter_peak) meter_peak = a;
                            abs_sum += a;
                            prod++;
                        }
                    }
                    if (!prod) continue;
                    uint32_t fms = (uint32_t)((prod * 1000u) / 16000u);
                    uint32_t mean = (uint32_t)(abs_sum / prod);

                    int64_t now = papp_time_us();
                    if (now >= t_next_ui) {
                        t_next_ui = now + 350000LL;
                        unsigned pct = (unsigned)((meter_peak * 100u) / 32768u);
                        if (pct > 100u) pct = 100u;
                        char msg[128];
                        if (cont)
                            snprintf(msg, sizeof(msg), "Cont #%d [%s|%ddB] %.1f/10s lvl:%u%%",
                                     chunk_num, vad_on ? "VAD" : "NoVAD", open_gain,
                                     (float)n_samples / 16000.0f, pct);
                        else
                            snprintf(msg, sizeof(msg), "Rec 10s [%s|%ddB] %.1f/10s lvl:%u%%",
                                     vad_on ? "VAD" : "NoVAD", open_gain,
                                     (float)n_samples / 16000.0f, pct);
                        voice_post_status(msg);
                        meter_peak = 0;
                    }

                    if (vad_on) {
                        if (noise_frames < 8) {
                            noise_sum += mean;
                            noise_frames++;
                            noise_floor = noise_sum / noise_frames;
                        } else {
                            uint32_t thr = noise_floor * 3u;
                            if (thr < 260u) thr = 260u;
                            if (thr > 2500u) thr = 2500u;
                            if (mean >= thr) {
                                speech_ms += fms; quiet_ms = 0;
                                if (speech_ms >= 140u) speech_started = true;
                            } else if (speech_started) {
                                quiet_ms += fms;
                                if (quiet_ms >= sil_limit_ms) break;
                            }
                        }
                    }
                }

                /* Transcribe unless hard-cancelled (Stop Mic transcribes what was captured!) */
                if (!s_voice_cancel && !papp_exit_requested() && n_samples >= 4000) {
                    /* In continuous VAD mode, skip empty silence-only chunks cleanly */
                    if (!cont || !vad_on || speech_started || s_voice_stop_rec) {
                        (void)run_stt_chunk(pcm_pkt, stt_resp, 16000, n_samples, "local", chunk_num, cont);
                    }
                }
            } while (s_dictate_cont && !s_voice_cancel && !s_voice_stop_rec && !papp_exit_requested());

            free(in_buf);
        }
        if (ms) papp_mic_close(ms);
    } else if (s_clst) {
        /* 2. No local mic: borrow a cluster peer's microphone over Wi-Fi */
        uint8_t *mic_resp = (uint8_t *)papp_alloc(VOICE_RPC_MAX, 0, 16);
        if (mic_resp) {
            do {
                chunk_num++;
                bool cont = s_dictate_cont;
                bool vad_on = s_vad_enabled;
                char msg[128];
                snprintf(msg, sizeof(msg), "%s cluster mic [%s|%ddB]...",
                         cont ? "Cont" : "Rec 10s", vad_on ? "VAD" : "NoVAD", (int)s_mic_gain_db);
                voice_post_status(msg);

                vp_mic_rec_req_t mreq = {
                    .max_ms = 10000u,
                    .sample_rate = 16000u,
                    .silence_ms = vad_on ? (uint16_t)s_vad_silence_ms : 0u,
                    .gain_db = (uint16_t)s_mic_gain_db,
                };
                size_t out_len = 0;
                papp_cluster_stat_t st = {0};
                int rc = s_clst->exec(PAPP_CLST_K_MIC_REC, &mreq, sizeof(mreq),
                                      mic_resp, VOICE_RPC_MAX, &out_len,
                                      0, PAPP_CLST_F_REMOTE_ONLY, &st);
                if (rc == PAPP_E_OK && out_len >= sizeof(vp_mic_rec_resp_hdr_t) + 320) {
                    vp_mic_rec_resp_hdr_t mh;
                    memcpy(&mh, mic_resp, sizeof(mh));
                    uint32_t cap_rate = mh.sample_rate ? mh.sample_rate : 16000u;
                    size_t n_samples = (out_len - sizeof(mh)) / sizeof(int16_t);
                    size_t max_samp = (VOICE_RPC_MAX - sizeof(vp_stt_req_t)) / sizeof(int16_t);
                    if (n_samples > max_samp) n_samples = max_samp;
                    memcpy(pcm_pkt + sizeof(vp_stt_req_t), mic_resp + sizeof(mh), n_samples * sizeof(int16_t));
                    if (!s_voice_cancel && !papp_exit_requested())
                        (void)run_stt_chunk(pcm_pkt, stt_resp, cap_rate, n_samples, "remote-mic", chunk_num, cont);
                } else {
                    voice_post_status("No local or cluster microphone available.");
                    break;
                }
            } while (s_dictate_cont && !s_voice_cancel && !s_voice_stop_rec && !papp_exit_requested());
            papp_free(mic_resp);
        }
    } else {
        voice_post_status("No microphone or cluster service available.");
    }

    if (s_voice_cancel) voice_post_status("Dictation cancelled.");
    free(stt_resp);
    papp_free(pcm_pkt);
    s_voice_stop_rec = false;
    s_voice_done = true;
    return 0;
}

/* Split text into natural sentence chunks (<= 180 chars) for low-latency streaming TTS */
static size_t next_tts_chunk(const char *p, char *out, size_t cap)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (!*p) { out[0] = '\0'; return 0; }
    size_t max_n = cap - 1;
    if (max_n > 180) max_n = 180;
    size_t len = 0, last_space = 0;
    while (p[len] && len < max_n) {
        char c = p[len];
        if (c == '\n') { len++; break; }
        if (c == ' ' || c == '\t') last_space = len;
        if ((c == '.' || c == '!' || c == '?') && len >= 12) { len++; break; }
        len++;
    }
    if (p[len] && len == max_n && last_space > 24) len = last_space;
    size_t w = 0;
    for (size_t i = 0; i < len && w < cap - 1; i++) {
        char c = p[i];
        out[w++] = (c == '\r' || c == '\n' || c == '\t') ? ' ' : c;
    }
    out[w] = '\0';
    return len;
}

static int read_worker_fn(void *arg)
{
    const char *full_text = (const char *)arg;
    uint8_t *tts_resp = (uint8_t *)papp_alloc(VOICE_RPC_MAX, 0, 16);
    if (!tts_resp || !s_clst) {
        voice_post_status("Read: out of memory or no cluster service");
        papp_free(tts_resp);
        s_voice_done = true;
        return 0;
    }

    papp_audio_stream_t *astream = NULL;
    uint32_t stream_rate = 0;
    const char *cursor = full_text;
    int chunk_idx = 0;

    while (!s_voice_cancel && !papp_exit_requested()) {
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') cursor++;
        if (!*cursor) break;

        char sentence[200];
        size_t consumed = next_tts_chunk(cursor, sentence, sizeof(sentence));
        if (!consumed) break;
        cursor += consumed;
        if (!sentence[0]) continue;
        chunk_idx++;

        uint8_t req_buf[sizeof(vp_tts_req_t) + 208];
        vp_tts_req_t treq = { .sample_rate = 16000, .speed_pct = (uint16_t)s_tts_speed_pct, .voice_id = 0 };
        memcpy(req_buf, &treq, sizeof(treq));
        size_t slen = strlen(sentence);
        memcpy(req_buf + sizeof(treq), sentence, slen + 1);

        char msg[128];
        snprintf(msg, sizeof(msg), "Synthesizing chunk %d...", chunk_idx);
        voice_post_status(msg);

        size_t out_len = 0;
        papp_cluster_stat_t st = {0};
        int rc = s_clst->exec(PAPP_CLST_K_TTS, req_buf, sizeof(treq) + slen + 1,
                              tts_resp, VOICE_RPC_MAX, &out_len,
                              0, PAPP_CLST_F_PREFER_REMOTE, &st);
        if (s_voice_cancel || papp_exit_requested()) break;
        if (rc != PAPP_E_OK || out_len <= sizeof(vp_tts_resp_hdr_t)) {
            voice_post_status("TTS failed on cluster.");
            break;
        }

        vp_tts_resp_hdr_t th;
        memcpy(&th, tts_resp, sizeof(th));
        uint32_t sr = (th.sample_rate >= 8000 && th.sample_rate <= 48000) ? th.sample_rate : 16000;
        size_t n_samp = (out_len - sizeof(th)) / sizeof(int16_t);
        if (th.sample_count && th.sample_count < n_samp) n_samp = th.sample_count;

        const char *eng = th.engine_id == 1 ? "Piper-Neural" :
                          th.engine_id == 2 ? "Host-TTS" : "ESP32-Formant";
        snprintf(msg, sizeof(msg), "Speaking #%d via %s (%ums)",
                 chunk_idx, eng, (unsigned)(st.total_us / 1000u));
        voice_post_status(msg);

        if (!astream || stream_rate != sr) {
            if (astream) papp_audio_close(astream);
            papp_audio_cfg_t acfg = { .rate = sr, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 120 };
            astream = papp_audio_open(&acfg);
            stream_rate = sr;
            if (!astream) {
                voice_post_status("Audio speaker unavailable on this board.");
                break;
            }
        }

        const int16_t *pcm = (const int16_t *)(tts_resp + sizeof(th));
        size_t off = 0;
        while (off < n_samp && !s_voice_cancel && !papp_exit_requested()) {
            size_t step = n_samp - off;
            if (step > 1024) step = 1024;
            size_t wr = papp_audio_write(astream, pcm + off, step, 120);
            off += wr ? wr : step;
        }
        if (s_voice_cancel) {
            papp_audio_clear(astream);
            break;
        }
    }

    if (astream) {
        if (!s_voice_cancel && !papp_exit_requested()) {
            papp_audio_stats_t ast = {0};
            for (int w = 0; w < 30 && !s_voice_cancel; w++) {
                papp_audio_stats(astream, &ast);
                if (ast.queued_frames == 0) break;
                papp_delay_ms(30);
            }
        }
        papp_audio_close(astream);
    }

    voice_post_status(s_voice_cancel ? "Reading stopped." : "Finished reading.");
    papp_free(tts_resp);
    s_voice_done = true;
    return 0;
}

static bool has_selection(void);

/* Minimal JSON string field extractor (e.g. "text":"...") */
static bool json_extract_str(const char *json, const char *key, char *out, size_t cap)
{
    if (!json || !key || !out || cap < 2) return false;
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < cap) {
        if (*p == '\\' && p[1]) {
            p++;
            if (*p == 'n' || *p == 't') out[n++] = ' ';
            else out[n++] = *p;
            p++;
        } else {
            out[n++] = *p++;
        }
    }
    out[n] = '\0';
    return n > 0;
}

static uint32_t find_brain_peer(void)
{
    if (!s_clst || !s_clst->peer_count || !s_clst->get_peer) return 0;
    int n = s_clst->peer_count();
    uint32_t best_llm = 0, best_voice = 0, best_host = 0;
    for (int i = 0; i < n; i++) {
        papp_cluster_node_t nd = {0};
        if (s_clst->get_peer(i, &nd) != 0) continue;
        if (nd.caps & PAPP_CLST_CAP_LLM) best_llm = nd.node_id;
        if (nd.caps & PAPP_CLST_CAP_VOICE_AI) best_voice = nd.node_id;
        if (nd.caps & PAPP_CLST_CAP_NATIVE_HOST) best_host = nd.node_id;
    }
    if (best_voice) return best_voice; /* Pi3B-Brain auto-routes LLM to RG556 + holds notes/USB DevLink */
    if (best_llm) return best_llm;
    return best_host;
}

static int ask_ai_worker_fn(void *arg)
{
    const char *prompt = (const char *)arg;
    if (!s_clst || !prompt) {
        s_voice_done = true;
        return 0;
    }
    uint32_t brain_id = find_brain_peer();
    if (!brain_id) {
        voice_post_status("Ask AI: no Cluster Brain host online.");
        s_voice_done = true;
        return 0;
    }

    char req_json[1024];
    char esc[640];
    size_t ei = 0;
    for (const char *p = prompt; *p && ei + 2 < sizeof(esc); p++) {
        if (*p == '"' || *p == '\\') { esc[ei++] = '\\'; esc[ei++] = *p; }
        else if (*p == '\n' || *p == '\r') { esc[ei++] = ' '; }
        else if ((unsigned char)*p >= 32) { esc[ei++] = *p; }
    }
    esc[ei] = '\0';
    const char *pid = k_persona_ids[s_persona_idx];
    int rlen = snprintf(req_json, sizeof(req_json),
                        "{\"text\":\"%s\",\"persona\":\"%s\",\"source\":\"voicepad\"}", esc, pid);
    if (rlen <= 0) { s_voice_done = true; return 0; }

    char msg[128];
    snprintf(msg, sizeof(msg), "Asking %s AI on cluster...", k_persona_labels[s_persona_idx]);
    voice_post_status(msg);

    char *resp_buf = (char *)malloc(8192);
    if (!resp_buf) { voice_post_status("Ask AI: out of memory."); s_voice_done = true; return 0; }
    size_t out_len = 0;
    papp_cluster_stat_t st = {0};
    int rc = s_clst->exec(PAPP_CLST_K_AGENT, req_json, (size_t)rlen,
                          resp_buf, 8191, &out_len,
                          brain_id, PAPP_CLST_F_REMOTE_ONLY, &st);
    if (rc != PAPP_E_OK || out_len == 0) {
        snprintf(msg, sizeof(msg), "Ask AI failed (rc=%d).", rc);
        voice_post_status(msg);
        free(resp_buf);
        s_voice_done = true;
        return 0;
    }
    resp_buf[out_len] = '\0';

    char reply_txt[1536] = "";
    char tool_name[48] = "ai";
    if (!json_extract_str(resp_buf, "text", reply_txt, sizeof(reply_txt))) {
        snprintf(reply_txt, sizeof(reply_txt), "%.1000s", resp_buf);
    }
    (void)json_extract_str(resp_buf, "tool", tool_name, sizeof(tool_name));
    free(resp_buf);

    char formatted[1664];
    int flen = snprintf(formatted, sizeof(formatted), "\n[%s]: %s\n",
                        k_persona_labels[s_persona_idx], reply_txt);
    if (flen > 0) queue_voice_text(formatted, (size_t)flen);

    snprintf(msg, sizeof(msg), "%s (%s, %ums) — speaking...",
             k_persona_labels[s_persona_idx], tool_name, (unsigned)(st.total_us / 1000u));
    voice_post_status(msg);

    if (!s_voice_cancel && !papp_exit_requested() && reply_txt[0]) {
        read_worker_fn((void *)reply_txt);
        return 0;
    }
    s_voice_done = true;
    return 0;
}

static void toggle_persona(void)
{
    s_persona_idx = (s_persona_idx + 1) % 3;
    update_voice_buttons();
    char msg[64];
    snprintf(msg, sizeof(msg), "Persona: %s (contained voice/style)", k_persona_labels[s_persona_idx]);
    set_status(msg);
}

static void trigger_ask_ai(void)
{
    if (s_voice_mode != VOICE_IDLE) {
        cancel_voice_worker();
        set_status("Stopped.");
        return;
    }
    const char *src = lv_textarea_get_text(s_textarea);
    char *copy = NULL;
    if (has_selection()) {
        lv_obj_t *lbl = lv_textarea_get_label(s_textarea);
        uint32_t a = lv_label_get_text_selection_start(lbl);
        uint32_t b = lv_label_get_text_selection_end(lbl);
        if (a > b) { uint32_t t = a; a = b; b = t; }
        size_t ba = utf8_offset(src, a), bb = utf8_offset(src, b);
        copy = (char *)malloc(bb - ba + 1);
        if (copy) { memcpy(copy, src + ba, bb - ba); copy[bb - ba] = '\0'; }
    } else if (src && src[0]) {
        const char *end = src + strlen(src);
        while (end > src && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ')) end--;
        const char *start = end;
        while (start > src && start[-1] != '\n') start--;
        while (start < end && (*start == ' ' || *start == '\t')) start++;
        if (end > start) {
            size_t len = (size_t)(end - start);
            copy = (char *)malloc(len + 1);
            if (copy) { memcpy(copy, start, len); copy[len] = '\0'; }
        }
    }
    if (!copy || !copy[0]) {
        free(copy);
        copy = strdup("cluster status");
    }
    if (!copy) { set_status("Out of memory."); return; }

    s_tts_text_copy = copy;
    s_voice_cancel = false;
    s_voice_done = false;
    s_voice_mode = VOICE_ASKING;
    update_voice_buttons();
    set_status("Sending to Cluster AI...");
    papp_thread_cfg_t cfg = { .name = "vp_ai", .stack_size = 16384, .prio = PAPP_PRIO_NORMAL, .core = -1 };
    s_voice_thread = papp_thread_create(ask_ai_worker_fn, s_tts_text_copy, &cfg);
    if (!s_voice_thread) {
        free(s_tts_text_copy);
        s_tts_text_copy = NULL;
        s_voice_mode = VOICE_IDLE;
        update_voice_buttons();
        set_status("Could not start AI thread.");
    }
}

static void trigger_dictate(void)
{
    if (s_voice_mode == VOICE_DICTATING) {
        if (!s_voice_stop_rec) {
            /* Graceful stop: finish current capture and transcribe what was spoken */
            s_voice_stop_rec = true;
            update_voice_buttons();
            set_status("Stopping mic & transcribing...");
        } else {
            cancel_voice_worker();
            set_status("Dictation cancelled.");
        }
        return;
    }
    if (s_voice_mode != VOICE_IDLE) {
        cancel_voice_worker();
        set_status("Stopped.");
        return;
    }
    s_voice_cancel = false;
    s_voice_stop_rec = false;
    s_voice_done = false;
    s_voice_mode = VOICE_DICTATING;
    update_voice_buttons();
    set_status(s_dictate_cont ? "Starting continuous dictation..." : "Starting 10s dictation...");
    papp_thread_cfg_t cfg = { .name = "vp_stt", .stack_size = 12288, .prio = PAPP_PRIO_NORMAL, .core = -1 };
    s_voice_thread = papp_thread_create(dictate_worker_fn, NULL, &cfg);
    if (!s_voice_thread) {
        s_voice_mode = VOICE_IDLE;
        update_voice_buttons();
        set_status("Could not start dictation thread.");
    }
}

static void toggle_dictate_mode(void)
{
    s_dictate_cont = !s_dictate_cont;
    update_voice_buttons();
    save_voice_prefs();
    set_status(s_dictate_cont ? "Mode: Continuous (until Stop Mic)" : "Mode: 10s short note");
}

static void toggle_vad_mode(void)
{
    s_vad_enabled = !s_vad_enabled;
    update_voice_buttons();
    save_voice_prefs();
    set_status(s_vad_enabled ? "Quit on silence: ON" : "Quit on silence: OFF (manual/10s)");
}

static void trigger_read(void)
{
    if (s_voice_mode != VOICE_IDLE) {
        cancel_voice_worker();
        set_status("Stopped.");
        return;
    }
    const char *src = lv_textarea_get_text(s_textarea);
    char *copy = NULL;
    if (has_selection()) {
        lv_obj_t *lbl = lv_textarea_get_label(s_textarea);
        uint32_t a = lv_label_get_text_selection_start(lbl);
        uint32_t b = lv_label_get_text_selection_end(lbl);
        if (a > b) { uint32_t t = a; a = b; b = t; }
        size_t ba = utf8_offset(src, a), bb = utf8_offset(src, b);
        copy = (char *)malloc(bb - ba + 1);
        if (copy) { memcpy(copy, src + ba, bb - ba); copy[bb - ba] = '\0'; }
    } else if (src && src[0]) {
        copy = strdup(src);
    } else {
        copy = strdup("Welcome to VoicePad on the Winter and Tessa hybrid compute cluster. "
                      "Press Dictate to speak, or type text and press Read.");
    }
    if (!copy) {
        set_status("Not enough memory to read document.");
        return;
    }
    s_tts_text_copy = copy;
    s_voice_cancel = false;
    s_voice_done = false;
    s_voice_mode = VOICE_READING;
    update_voice_buttons();
    set_status("Starting neural TTS...");
    papp_thread_cfg_t cfg = { .name = "vp_tts", .stack_size = 12288, .prio = PAPP_PRIO_NORMAL, .core = -1 };
    s_voice_thread = papp_thread_create(read_worker_fn, s_tts_text_copy, &cfg);
    if (!s_voice_thread) {
        free(s_tts_text_copy);
        s_tts_text_copy = NULL;
        s_voice_mode = VOICE_IDLE;
        update_voice_buttons();
        set_status("Could not start TTS thread.");
    }
}

static void poll_voice_state(void)
{
    if (s_voice_mu) {
        bool status_changed = false;
        char status_copy[160] = "";
        bool insert_ready = false;
        char *insert_copy = NULL;

        papp_mutex_lock(s_voice_mu);
        if (s_voice_status_dirty) {
            snprintf(status_copy, sizeof(status_copy), "%s", s_voice_status);
            s_voice_status_dirty = false;
            status_changed = true;
        }
        if (s_voice_insert_ready) {
            insert_copy = strdup(s_voice_insert_buf);
            s_voice_insert_ready = false;
            insert_ready = true;
        }
        papp_mutex_unlock(s_voice_mu);

        if (status_changed) set_status(status_copy);
        if (insert_ready && insert_copy) {
            const char *cur = lv_textarea_get_text(s_textarea);
            uint32_t pos = lv_textarea_get_cursor_pos(s_textarea);
            if (pos > 0) {
                size_t bo = utf8_offset(cur, pos - 1);
                if (cur[bo] && cur[bo] != ' ' && cur[bo] != '\n' && cur[bo] != '\t')
                    lv_textarea_add_char(s_textarea, ' ');
            }
            lv_textarea_add_text(s_textarea, insert_copy);
            free(insert_copy);
        }
    }

    if (s_voice_done && s_voice_thread) {
        papp_thread_join(s_voice_thread, 200, NULL);
        s_voice_thread = NULL;
        s_voice_done = false;
        s_voice_mode = VOICE_IDLE;
        free(s_tts_text_copy);
        s_tts_text_copy = NULL;
        update_voice_buttons();
    }

    uint32_t now = tick_ms();
    if (s_voice_mode == VOICE_IDLE && (int32_t)(now - s_cluster_poll_at) >= 0) {
        s_cluster_poll_at = now + 2000u;
        refresh_cluster_badge();
    }
}

/* ── Standard muEdit Editor Actions ─────────────────────────────────────── */

static void apply_history(int position)
{
    if (position < 0 || position >= s_undo_count || position == s_undo_pos) return;
    s_undo_pos = position;
    s_suppress_change = true;
    lv_textarea_set_text(s_textarea, s_undo[position]);
    uint32_t cursor = lv_textarea_get_cursor_pos(s_textarea);
    uint32_t len = (uint32_t)utf8_chars(s_undo[position]);
    lv_textarea_set_cursor_pos(s_textarea, cursor > len ? (int32_t)len : (int32_t)cursor);
    s_suppress_change = false;
    schedule_line_numbers();
    s_dirty = true;
    set_status(position < s_undo_count - 1 ? "Undo/Redo changes not saved" : "Modified");
    update_position();
}

static void selection_update(void)
{
    if (!s_textarea || !s_selecting) return;
    lv_obj_t *label = lv_textarea_get_label(s_textarea);
    uint32_t cursor = lv_textarea_get_cursor_pos(s_textarea);
    lv_label_set_text_selection_start(label, s_selection_anchor < cursor ? s_selection_anchor : cursor);
    lv_label_set_text_selection_end(label, s_selection_anchor < cursor ? cursor : s_selection_anchor);
}

static void copy_selection(void)
{
    lv_obj_t *label = lv_textarea_get_label(s_textarea);
    uint32_t a = lv_label_get_text_selection_start(label);
    uint32_t b = lv_label_get_text_selection_end(label);
    const char *text = lv_textarea_get_text(s_textarea);
    size_t char_len = utf8_chars(text);
    if (a == LV_DRAW_LABEL_NO_TXT_SEL || b == LV_DRAW_LABEL_NO_TXT_SEL || a == b || a > char_len || b > char_len) {
        set_status("Select text before copying");
        return;
    }
    if (a > b) { uint32_t t = a; a = b; b = t; }
    size_t byte_a = utf8_offset(text, a), byte_b = utf8_offset(text, b);
    char *copy = malloc(byte_b - byte_a + 1);
    if (!copy) { set_status("Not enough memory for clipboard"); return; }
    memcpy(copy, text + byte_a, byte_b - byte_a);
    copy[byte_b - byte_a] = '\0';
    free(s_clipboard);
    s_clipboard = copy;
    s_clipboard_len = byte_b - byte_a;
    set_status("Selection copied");
}

static bool has_selection(void)
{
    if (!s_textarea) return false;
    lv_obj_t *label = lv_textarea_get_label(s_textarea);
    uint32_t a = lv_label_get_text_selection_start(label);
    uint32_t b = lv_label_get_text_selection_end(label);
    return a != LV_LABEL_TEXT_SELECTION_OFF && b != LV_LABEL_TEXT_SELECTION_OFF && a != b;
}

static void paste_clipboard(void)
{
    if (!s_clipboard || !s_clipboard_len) { set_status("Clipboard is empty"); return; }
    lv_textarea_add_text(s_textarea, s_clipboard);
}

static void select_all_text(void)
{
    if (!s_textarea) return;
    s_selection_anchor = 0;
    s_selecting = true;
    lv_textarea_set_text_selection(s_textarea, true);
    lv_label_set_text_selection_start(lv_textarea_get_label(s_textarea), 0);
    lv_label_set_text_selection_end(lv_textarea_get_label(s_textarea),
                                    (uint32_t)utf8_chars(lv_textarea_get_text(s_textarea)));
    set_status("All text selected");
}

static void type_character(uint32_t ch)
{
    if (!s_textarea || ch < 32) return;
    if (s_selecting) {
        uint32_t a = lv_label_get_text_selection_start(lv_textarea_get_label(s_textarea));
        uint32_t b = lv_label_get_text_selection_end(lv_textarea_get_label(s_textarea));
        const char *src = lv_textarea_get_text(s_textarea);
        size_t char_len = utf8_chars(src);
        if (a != LV_LABEL_TEXT_SELECTION_OFF && b != LV_LABEL_TEXT_SELECTION_OFF && a <= char_len && b <= char_len) {
            if (a > b) { uint32_t t = a; a = b; b = t; }
            size_t byte_a = utf8_offset(src, a), byte_b = utf8_offset(src, b);
            char encoded[5] = {0};
            size_t enc = ch < 0x80 ? (encoded[0] = (char)ch, 1) :
                         ch < 0x800 ? (encoded[0] = (char)(0xC0 | (ch >> 6)), encoded[1] = (char)(0x80 | (ch & 0x3F)), 2) :
                         ch < 0x10000 ? (encoded[0] = (char)(0xE0 | (ch >> 12)), encoded[1] = (char)(0x80 | ((ch >> 6) & 0x3F)), encoded[2] = (char)(0x80 | (ch & 0x3F)), 3) :
                         (encoded[0] = (char)(0xF0 | (ch >> 18)), encoded[1] = (char)(0x80 | ((ch >> 12) & 0x3F)), encoded[2] = (char)(0x80 | ((ch >> 6) & 0x3F)), encoded[3] = (char)(0x80 | (ch & 0x3F)), 4);
            size_t byte_len = strlen(src);
            char *out = malloc(byte_len - (byte_b - byte_a) + enc + 1);
            if (!out) return;
            memcpy(out, src, byte_a);
            memcpy(out + byte_a, encoded, enc);
            memcpy(out + byte_a + enc, src + byte_b, byte_len - byte_b + 1);
            s_suppress_change = true;
            lv_textarea_set_text(s_textarea, out);
            lv_textarea_set_cursor_pos(s_textarea, (int32_t)a + 1);
            s_suppress_change = false;
            free(out);
            undo_record(lv_textarea_get_text(s_textarea));
            schedule_line_numbers();
            s_dirty = true;
            s_selecting = false;
            lv_textarea_clear_selection(s_textarea);
            update_position();
            return;
        }
    }
    lv_textarea_add_char(s_textarea, ch);
}

static void delete_selection(void)
{
    lv_obj_t *label = lv_textarea_get_label(s_textarea);
    uint32_t a = lv_label_get_text_selection_start(label);
    uint32_t b = lv_label_get_text_selection_end(label);
    const char *src = lv_textarea_get_text(s_textarea);
    size_t len = strlen(src), char_len = utf8_chars(src);
    if (a == LV_LABEL_TEXT_SELECTION_OFF || b == LV_LABEL_TEXT_SELECTION_OFF || a > char_len || b > char_len) return;
    if (a > b) { uint32_t t = a; a = b; b = t; }
    size_t byte_a = utf8_offset(src, a), byte_b = utf8_offset(src, b);
    char *out = malloc(len - (byte_b - byte_a) + 1);
    if (!out) return;
    memcpy(out, src, byte_a);
    memcpy(out + byte_a, src + byte_b, len - byte_b + 1);
    s_suppress_change = true;
    lv_textarea_set_text(s_textarea, out);
    lv_textarea_set_cursor_pos(s_textarea, (int32_t)a);
    s_suppress_change = false;
    free(out);
    schedule_line_numbers();
    undo_record(lv_textarea_get_text(s_textarea));
    s_dirty = true;
    s_selecting = false;
    lv_textarea_clear_selection(s_textarea);
    update_position();
}

static void cut_selection(void)
{
    if (!has_selection()) { set_status("Select text before cutting"); return; }
    copy_selection();
    delete_selection();
    set_status("Selection cut");
}

static bool valid_sd_path(const char *path)
{
    if (!path || strncmp(path, "/sd/", 4) != 0 || strlen(path) >= PATH_CAP) return false;
    if (strstr(path, "/../") || strstr(path, "/./") || strstr(path, "//")) return false;
    size_t n = strlen(path);
    return n > 4 && strcmp(path + n - 3, "/..") != 0 && strcmp(path + n - 2, "/.") != 0;
}

static void mark_clean(void)
{
    s_dirty = false;
    set_status("Saved");
    update_position();
}

static bool load_text_file(const char *path)
{
    if (!s_fs || !s_fs->size || !s_fs->open || !s_fs->read || !s_fs->close) return false;
    long size = s_fs->size(path);
    if (size < 0) { set_status("Could not open that file."); return false; }
    if ((unsigned long)size > TEXT_LIMIT) {
        papp_ui_message("VoicePad", "This build opens text files up to 512 KB.");
        return false;
    }
    char *buffer = (char *)malloc((size_t)size + 1u);
    if (!buffer) return false;
    papp_file_t *file = s_fs->open(path, "rb");
    if (!file) { free(buffer); return false; }
    size_t done = 0;
    while (done < (size_t)size) {
        size_t n = s_fs->read(file, buffer + done, (size_t)size - done);
        if (!n) break;
        done += n;
    }
    int close_result = s_fs->close(file);
    if (done != (size_t)size || close_result != 0 || memchr(buffer, '\0', done)) {
        free(buffer);
        set_status("File could not be opened as text.");
        return false;
    }
    buffer[done] = '\0';
    s_suppress_change = true;
    lv_textarea_set_text(s_textarea, buffer);
    s_suppress_change = false;
    schedule_line_numbers();
    undo_reset(buffer);
    s_selecting = false;
    lv_textarea_clear_selection(s_textarea);
    free(buffer);
    set_path(path);
    mark_clean();
    return true;
}

static bool make_parent_dirs(const char *path)
{
    if (!s_fs || !s_fs->mkdir) return false;
    char parent[PATH_CAP];
    snprintf(parent, sizeof(parent), "%s", path);
    char *slash = strrchr(parent, '/');
    if (!slash || slash <= parent + 3) return true;
    *slash = '\0';
    for (char *p = parent + 4; *p; ++p) {
        if (*p != '/') continue;
        *p = '\0';
        (void)s_fs->mkdir(parent);
        *p = '/';
    }
    (void)s_fs->mkdir(parent);
    return true;
}

static bool write_text_file(const char *path)
{
    if (!valid_sd_path(path) || !s_fs || !s_fs->open || !s_fs->write || !s_fs->close) {
        set_status("Use a valid path under /sd/.");
        return false;
    }
    const char *text = lv_textarea_get_text(s_textarea);
    size_t length = strlen(text);
    if (length > TEXT_LIMIT) return false;
    (void)make_parent_dirs(path);
    const bool safe = s_fs->hdr.version >= 2 && s_fs->rename && s_fs->remove;
    char tmp[PATH_CAP + 8];
    const char *target = path;
    if (safe) {
        if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return false;
        target = tmp;
    }
    papp_file_t *file = s_fs->open(target, "wb");
    if (!file) return false;
    size_t done = 0;
    while (done < length) {
        size_t n = s_fs->write(file, text + done, length - done);
        if (!n) break;
        done += n;
    }
    int close_result = s_fs->close(file);
    if (done != length || close_result != 0) {
        if (safe) (void)s_fs->remove(tmp);
        return false;
    }
    if (safe) {
        if (s_fs->size(path) >= 0) (void)s_fs->remove(path);
        if (s_fs->rename(tmp, path) != 0) return false;
    }
    set_path(path);
    mark_clean();
    return true;
}

static void do_open(void)
{
    static const papp_pick_cfg_t cfg = {
        .title = "Open text file",
        .root = "/sd",
        .extensions = ".txt,.md,.json,.cfg,.ini,.log,.c,.h,.py,.csv",
        .flags = PAPP_PICK_FILES_F
    };
    papp_pick_result_t result = {0};
    if (papp_ui_pick_file(&cfg, &result) > PAPP_PICK_CANCEL) (void)load_text_file(result.path);
}

static void clear_document(void)
{
    s_suppress_change = true;
    lv_textarea_set_text(s_textarea, "");
    s_suppress_change = false;
    schedule_line_numbers();
    set_path("Untitled");
    mark_clean();
    undo_reset("");
    s_selecting = false;
    lv_textarea_clear_selection(s_textarea);
    lv_group_focus_obj(s_textarea);
}

static void perform_pending_action(void);
static void begin_save_as(void);

static int save_current(void)
{
    if (valid_sd_path(s_path)) return write_text_file(s_path) ? 1 : -1;
    begin_save_as();
    return 0;
}

static void request_action(pending_action_t action)
{
    if (!s_dirty) {
        s_pending_action = action;
        perform_pending_action();
        return;
    }
    static const char *const choices[] = { "Save", "Discard changes", "Cancel" };
    int selected = papp_ui_menu("Unsaved changes", choices, 3, 0);
    if (selected == 2 || selected < 0) return;
    s_pending_action = action;
    if (selected == 0) {
        int result = save_current();
        if (result == 1) perform_pending_action();
        else if (result < 0) s_pending_action = ACT_NONE;
    } else {
        perform_pending_action();
    }
}

static void perform_pending_action(void)
{
    pending_action_t action = s_pending_action;
    s_pending_action = ACT_NONE;
    if (action == ACT_OPEN) do_open();
    else if (action == ACT_NEW) clear_document();
    else if (action == ACT_EXIT) s_quit = true;
}

static void save_screen_close(bool saved)
{
    lv_indev_set_group(s_keypad, s_main_group);
    lv_screen_load(s_main_root);
    if (s_overwrite_group) { lv_group_delete(s_overwrite_group); s_overwrite_group = NULL; }
    if (s_save_group) { lv_group_delete(s_save_group); s_save_group = NULL; }
    if (s_save_root) {
        lv_obj_del(s_save_root);
        s_save_root = NULL; s_save_keyboard = NULL; s_save_path = NULL;
    }
    s_overwrite_dialog = NULL;
    s_overwrite_path_label = NULL;
    if (s_textarea) lv_group_focus_obj(s_textarea);
    if (saved) perform_pending_action();
    else s_pending_action = ACT_NONE;
}

static void close_overwrite_dialog(void)
{
    if (s_overwrite_dialog) lv_obj_del(s_overwrite_dialog);
    s_overwrite_dialog = NULL;
    s_overwrite_path_label = NULL;
    lv_indev_set_group(s_keypad, s_save_group);
    if (s_overwrite_group) lv_group_delete(s_overwrite_group);
    s_overwrite_group = NULL;
    if (s_save_path) lv_group_focus_obj(s_save_path);
}

static void overwrite_dialog_event(lv_event_t *event)
{
    intptr_t action = (intptr_t)lv_event_get_user_data(event);
    if (action == 1) {
        if (write_text_file(s_overwrite_path)) save_screen_close(true);
        else if (s_overwrite_path_label)
            lv_label_set_text(s_overwrite_path_label, "Could not save the file.");
        return;
    }
    close_overwrite_dialog();
}

static lv_obj_t *overwrite_dialog_button(lv_obj_t *parent, const char *text, intptr_t action)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, 190, 48);
    lv_obj_set_style_border_width(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(button, lv_color_hex(0x55D8FF), LV_STATE_FOCUSED);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_group_add_obj(s_overwrite_group, button);
    lv_obj_add_event_cb(button, overwrite_dialog_event, LV_EVENT_CLICKED, (void *)action);
    return button;
}

static void show_overwrite_dialog(const char *path)
{
    if (s_overwrite_dialog || !s_save_root) return;
    snprintf(s_overwrite_path, sizeof(s_overwrite_path), "%s", path);
    s_overwrite_dialog = lv_obj_create(s_save_root);
    lv_obj_set_size(s_overwrite_dialog, LV_PCT(100), LV_PCT(100));
    lv_obj_center(s_overwrite_dialog);
    lv_obj_set_style_pad_all(s_overwrite_dialog, 0, 0);
    lv_obj_set_style_border_width(s_overwrite_dialog, 0, 0);
    lv_obj_set_style_bg_color(s_overwrite_dialog, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_overwrite_dialog, LV_OPA_70, 0);
    lv_obj_set_scrollbar_mode(s_overwrite_dialog, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *panel = lv_obj_create(s_overwrite_dialog);
    lv_obj_set_size(panel, LV_PCT(76), 210);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x17212B), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0x4D6072), 0);
    lv_obj_set_style_border_width(panel, 2, 0);

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text(title, "File already exists");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);
    s_overwrite_path_label = lv_label_create(panel);
    lv_obj_set_width(s_overwrite_path_label, LV_PCT(90));
    lv_label_set_long_mode(s_overwrite_path_label, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_overwrite_path_label, path);
    lv_obj_align(s_overwrite_path_label, LV_ALIGN_TOP_MID, 0, 66);

    lv_obj_t *buttons = lv_obj_create(panel);
    lv_obj_set_size(buttons, LV_PCT(100), 56);
    lv_obj_align(buttons, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_style_pad_all(buttons, 0, 0);
    lv_obj_set_style_pad_column(buttons, 16, 0);
    lv_obj_set_style_border_width(buttons, 0, 0);
    lv_obj_set_style_bg_opa(buttons, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_overwrite_group = lv_group_create();
    lv_obj_t *overwrite = overwrite_dialog_button(buttons, "Overwrite", 1);
    overwrite_dialog_button(buttons, "Cancel", 0);
    lv_indev_set_group(s_keypad, s_overwrite_group);
    lv_group_focus_obj(overwrite);
}

static void save_as_event(lv_event_t *event)
{
    const intptr_t action = (intptr_t)lv_event_get_user_data(event);
    if (action == 0) { save_screen_close(false); return; }
    const char *path = lv_textarea_get_text(s_save_path);
    if (!valid_sd_path(path)) {
        papp_ui_message("Save As", "Enter a full path under /sd/, e.g. /sd/documents/notes.txt.");
        return;
    }
    if (s_fs && s_fs->size && s_fs->size(path) >= 0) {
        show_overwrite_dialog(path);
        return;
    }
    if (write_text_file(path)) save_screen_close(true);
}

static lv_obj_t *make_button(lv_obj_t *parent, lv_group_t *group, const char *label,
                             int width, lv_event_cb_t callback, intptr_t user_data,
                             lv_obj_t **label_out)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, width, 46);
    lv_obj_set_style_border_width(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(button, lv_color_hex(0x55D8FF), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(button, lv_color_hex(0x55D8FF), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(button, 1, LV_STATE_FOCUSED);
    lv_obj_set_style_pad_hor(button, 4, 0);
    lv_obj_t *text = lv_label_create(button);
    lv_label_set_text(text, label);
    lv_obj_set_style_text_font(text, &lv_font_montserrat_14, 0);
    lv_obj_center(text);
    if (label_out) *label_out = text;
    if (group) lv_group_add_obj(group, button);
    if (group == s_main_group && s_toolbar_button_count < TOOLBAR_BUTTON_COUNT)
        s_toolbar_buttons[s_toolbar_button_count++] = button;
    if (callback) lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, (void *)user_data);
    return button;
}

static void close_find(void)
{
    lv_indev_set_group(s_keypad, s_main_group);
    lv_screen_load(s_main_root);
    if (s_find_root) lv_obj_del(s_find_root);
    s_find_root = s_find_text = s_find_keyboard = NULL;
    if (s_find_group) lv_group_delete(s_find_group);
    s_find_group = NULL;
    lv_group_focus_obj(s_textarea);
}

static void find_next(void)
{
    if (!s_find_text) return;
    const char *query = lv_textarea_get_text(s_find_text);
    if (!query || !*query) { set_status("Enter text to find"); return; }
    snprintf(s_search, sizeof(s_search), "%s", query);
    const char *text = lv_textarea_get_text(s_textarea);
    size_t text_len = strlen(text), qlen = strlen(s_search);
    size_t cursor = utf8_offset(text, lv_textarea_get_cursor_pos(s_textarea));
    size_t found = (size_t)-1;
    for (size_t pass = 0; pass < 2 && found == (size_t)-1; ++pass) {
        size_t begin = pass ? 0 : cursor;
        size_t end = pass ? cursor : text_len;
        if (qlen > end) continue;
        for (size_t i = begin; i + qlen <= end; ++i) {
            size_t j = 0;
            while (j < qlen && tolower((unsigned char)text[i + j]) ==
                                tolower((unsigned char)s_search[j])) ++j;
            if (j == qlen) { found = i; break; }
        }
    }
    if (found == (size_t)-1) { set_status("No match found"); return; }
    lv_textarea_set_cursor_pos(s_textarea, (int32_t)(utf8_chars(text) - utf8_chars(text + found) + utf8_chars(s_search)));
    lv_obj_t *label = lv_textarea_get_label(s_textarea);
    uint32_t start_chars = (uint32_t)(utf8_chars(text) - utf8_chars(text + found));
    lv_label_set_text_selection_start(label, start_chars);
    lv_label_set_text_selection_end(label, start_chars + (uint32_t)utf8_chars(s_search));
    set_status("Match selected");
    update_position();
}

static void find_button_event(lv_event_t *event)
{
    intptr_t action = (intptr_t)lv_event_get_user_data(event);
    if (action == 0) { find_next(); close_find(); return; }
    if (action == 1) { close_find(); return; }
    find_next();
}

static void find_keyboard_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_READY) { find_next(); close_find(); }
    else if (lv_event_get_code(event) == LV_EVENT_CANCEL) close_find();
}

static void begin_find(void)
{
    if (s_find_root) return;
    s_find_root = lv_obj_create(NULL);
    lv_obj_set_style_pad_all(s_find_root, 18, 0);
    lv_obj_set_style_bg_color(s_find_root, lv_color_hex(0x17212B), 0);
    lv_obj_set_style_bg_opa(s_find_root, LV_OPA_COVER, 0);
    lv_obj_t *title = lv_label_create(s_find_root);
    lv_label_set_text(title, "Find in document");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 10, 4);
    s_find_group = lv_group_create();
    s_find_text = lv_textarea_create(s_find_root);
    lv_obj_set_size(s_find_text, LV_PCT(100), 56);
    lv_obj_align(s_find_text, LV_ALIGN_TOP_LEFT, 0, 52);
    lv_textarea_set_one_line(s_find_text, true);
    lv_textarea_set_placeholder_text(s_find_text, "Text to find");
    lv_textarea_set_text(s_find_text, s_search);
    lv_group_add_obj(s_find_group, s_find_text);
    lv_obj_t *next = make_button(s_find_root, s_find_group, "Find Next", 180, find_button_event, 2, NULL);
    lv_obj_align(next, LV_ALIGN_TOP_LEFT, 0, 118);
    lv_obj_t *done = make_button(s_find_root, s_find_group, "Find & Close", 200, find_button_event, 0, NULL);
    lv_obj_align(done, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_t *cancel = make_button(s_find_root, s_find_group, "Cancel", 140, find_button_event, 1, NULL);
    lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, 0, 118);
    s_find_keyboard = lv_keyboard_create(s_find_root);
    lv_obj_set_size(s_find_keyboard, LV_PCT(100), s_height * 0.47);
    lv_obj_align(s_find_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_find_keyboard, s_find_text);
    lv_obj_add_event_cb(s_find_keyboard, find_keyboard_event, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_find_keyboard, find_keyboard_event, LV_EVENT_CANCEL, NULL);
    lv_group_add_obj(s_find_group, s_find_keyboard);
    lv_group_focus_obj(s_find_text);
    lv_indev_set_group(s_keypad, s_find_group);
    lv_screen_load(s_find_root);
}

static void begin_save_as(void)
{
    if (s_save_root) return;
    s_save_root = lv_obj_create(NULL);
    lv_obj_set_style_pad_all(s_save_root, 18, 0);
    lv_obj_set_style_bg_color(s_save_root, lv_color_hex(0x17212B), 0);
    lv_obj_set_style_bg_opa(s_save_root, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(s_save_root);
    lv_label_set_text(title, "Save document to SD card");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 10, 4);

    s_save_group = lv_group_create();
    lv_obj_t *row = lv_obj_create(s_save_root);
    lv_obj_set_size(row, LV_PCT(100), 58);
    lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 48);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 12, 0);

    s_save_path = lv_textarea_create(row);
    lv_obj_set_flex_grow(s_save_path, 1);
    lv_obj_set_height(s_save_path, 52);
    lv_textarea_set_one_line(s_save_path, true);
    lv_textarea_set_placeholder_text(s_save_path, "/sd/documents/notes.txt");
    lv_textarea_set_text(s_save_path,
        valid_sd_path(s_path) ? s_path : "/sd/documents/voicepad.txt");
    lv_group_add_obj(s_save_group, s_save_path);

    make_button(row, s_save_group, "Save", 110, save_as_event, 1, NULL);
    make_button(row, s_save_group, "Cancel", 110, save_as_event, 0, NULL);

    s_save_keyboard = lv_keyboard_create(s_save_root);
    lv_obj_set_size(s_save_keyboard, LV_PCT(100), s_height * 0.47);
    lv_obj_align(s_save_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_save_keyboard, s_save_path);
    lv_group_add_obj(s_save_group, s_save_keyboard);
    lv_group_focus_obj(s_save_keyboard);
    lv_indev_set_group(s_keypad, s_save_group);
    lv_screen_load(s_save_root);
}

static void hide_editor_keyboard(void)
{
    if (!s_keyboard || lv_obj_has_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN)) return;
    lv_obj_add_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_path_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_app_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_position_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_status_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(s_editor_row, s_height - 184);
    lv_obj_set_height(s_textarea, s_height - 184);
    lv_indev_set_group(s_keypad, s_main_group);
    lv_group_focus_obj(s_textarea);
}

static void show_editor_keyboard(void)
{
    if (!s_keyboard) return;
    lv_obj_clear_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_path_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_app_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_position_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_status_label, LV_OBJ_FLAG_HIDDEN);
    int keyboard_height = s_height * 0.40;
    lv_obj_set_size(s_keyboard, LV_PCT(100), keyboard_height);
    lv_obj_align(s_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_height(s_editor_row, s_height - keyboard_height - 184);
    lv_obj_set_height(s_textarea, s_height - keyboard_height - 184);
    lv_keyboard_set_textarea(s_keyboard, s_textarea);
    lv_indev_set_group(s_keypad, s_main_group);
    lv_group_focus_obj(s_keyboard);
}

static void keyboard_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_READY || lv_event_get_code(event) == LV_EVENT_CANCEL)
        hide_editor_keyboard();
}

static void toggle_selection_mode(void)
{
    if (!s_selecting) {
        s_selection_anchor = lv_textarea_get_cursor_pos(s_textarea);
        s_selecting = true;
        lv_textarea_set_text_selection(s_textarea, true);
        set_status("Selection started");
    } else {
        s_selecting = false;
        lv_textarea_clear_selection(s_textarea);
        set_status("Selection cleared");
    }
    selection_update();
}

static void close_settings_dialog(void)
{
    if (!s_settings_dialog) return;
    save_voice_prefs();
    lv_obj_del(s_settings_dialog);
    s_settings_dialog = NULL;
    s_mic_gain_slider = s_mic_gain_lbl = NULL;
    s_vad_ms_slider = s_vad_ms_lbl = NULL;
    s_tts_speed_slider = s_tts_speed_lbl = NULL;
    s_set_mode_btn = s_set_mode_lbl = NULL;
    s_set_vad_btn = s_set_vad_lbl = NULL;
    lv_indev_set_group(s_keypad, s_main_group);
    if (s_settings_group) { lv_group_delete(s_settings_group); s_settings_group = NULL; }
    if (s_textarea) lv_group_focus_obj(s_textarea);
}

static void settings_slider_event(lv_event_t *event)
{
    intptr_t which = (intptr_t)lv_event_get_user_data(event);
    lv_obj_t *sl = lv_event_get_target_obj(event);
    int val = (int)lv_slider_get_value(sl);
    char buf[64];
    if (which == 1) {
        s_mic_gain_db = val;
        if (s_mic_gain_lbl) {
            snprintf(buf, sizeof(buf), "Mic Volume / Gain: %d dB", val);
            lv_label_set_text(s_mic_gain_lbl, buf);
        }
    } else if (which == 2) {
        s_vad_silence_ms = val;
        if (s_vad_ms_lbl) {
            snprintf(buf, sizeof(buf), "Quit-on-Silence Delay: %.1f s", (float)val / 1000.0f);
            lv_label_set_text(s_vad_ms_lbl, buf);
        }
    } else if (which == 3) {
        s_tts_speed_pct = val;
        if (s_tts_speed_lbl) {
            snprintf(buf, sizeof(buf), "Read Speed (TTS): %d%%", val);
            lv_label_set_text(s_tts_speed_lbl, buf);
        }
    }
}

static void settings_btn_event(lv_event_t *event)
{
    intptr_t act = (intptr_t)lv_event_get_user_data(event);
    if (act == 1) toggle_dictate_mode();
    else if (act == 2) toggle_vad_mode();
    else if (act == 3) {
        int v = s_mic_gain_db - 3;
        if (v < 0) v = 0;
        s_mic_gain_db = v;
        if (s_mic_gain_slider) lv_slider_set_value(s_mic_gain_slider, v, LV_ANIM_OFF);
        if (s_mic_gain_lbl) { char b[64]; snprintf(b, sizeof(b), "Mic Volume / Gain: %d dB", v); lv_label_set_text(s_mic_gain_lbl, b); }
    } else if (act == 4) {
        int v = s_mic_gain_db + 3;
        if (v > 36) v = 36;
        s_mic_gain_db = v;
        if (s_mic_gain_slider) lv_slider_set_value(s_mic_gain_slider, v, LV_ANIM_OFF);
        if (s_mic_gain_lbl) { char b[64]; snprintf(b, sizeof(b), "Mic Volume / Gain: %d dB", v); lv_label_set_text(s_mic_gain_lbl, b); }
    } else {
        close_settings_dialog();
    }
}

static void show_settings_dialog(void)
{
    if (s_settings_dialog || !s_main_root) return;
    s_settings_dialog = lv_obj_create(s_main_root);
    lv_obj_set_size(s_settings_dialog, LV_PCT(100), LV_PCT(100));
    lv_obj_center(s_settings_dialog);
    lv_obj_set_style_pad_all(s_settings_dialog, 0, 0);
    lv_obj_set_style_border_width(s_settings_dialog, 0, 0);
    lv_obj_set_style_bg_color(s_settings_dialog, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_settings_dialog, LV_OPA_70, 0);
    lv_obj_set_scrollbar_mode(s_settings_dialog, LV_SCROLLBAR_MODE_OFF);

    int pw = s_width >= 1000 ? 640 : 580;
    int ph = s_height >= 560 ? 390 : 370;
    lv_obj_t *panel = lv_obj_create(s_settings_dialog);
    lv_obj_set_size(panel, pw, ph);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x17212B), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0x55D8FF), 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_pad_all(panel, 16, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(panel, 10, 0);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text(title, "Voice & Mic Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x6CE2FF), 0);

    s_settings_group = lv_group_create();
    char buf[64];

    /* 1. Mic Volume / Gain Slider (0..36 dB) with - / + bench buttons */
    s_mic_gain_lbl = lv_label_create(panel);
    snprintf(buf, sizeof(buf), "Mic Volume / Gain: %d dB", (int)s_mic_gain_db);
    lv_label_set_text(s_mic_gain_lbl, buf);
    lv_obj_set_style_text_font(s_mic_gain_lbl, &lv_font_montserrat_14, 0);

    lv_obj_t *gain_row = lv_obj_create(panel);
    lv_obj_set_size(gain_row, LV_PCT(100), 42);
    lv_obj_set_style_pad_all(gain_row, 0, 0);
    lv_obj_set_style_border_width(gain_row, 0, 0);
    lv_obj_set_style_bg_opa(gain_row, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(gain_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(gain_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(gain_row, 12, 0);
    lv_obj_set_scrollbar_mode(gain_row, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *bminus = make_button(gain_row, s_settings_group, "-3dB", 68, settings_btn_event, 3, NULL);
    lv_obj_set_height(bminus, 36);
    s_mic_gain_slider = lv_slider_create(gain_row);
    lv_obj_set_flex_grow(s_mic_gain_slider, 1);
    lv_obj_set_height(s_mic_gain_slider, 14);
    lv_slider_set_range(s_mic_gain_slider, 0, 36);
    lv_slider_set_value(s_mic_gain_slider, (int32_t)s_mic_gain_db, LV_ANIM_OFF);
    lv_obj_add_event_cb(s_mic_gain_slider, settings_slider_event, LV_EVENT_VALUE_CHANGED, (void *)1);
    lv_group_add_obj(s_settings_group, s_mic_gain_slider);
    lv_obj_t *bplus = make_button(gain_row, s_settings_group, "+3dB", 68, settings_btn_event, 4, NULL);
    lv_obj_set_height(bplus, 36);

    /* 2. Quit-on-Silence Delay Slider (0.5..3.0 s) */
    s_vad_ms_lbl = lv_label_create(panel);
    snprintf(buf, sizeof(buf), "Quit-on-Silence Delay: %.1f s", (float)s_vad_silence_ms / 1000.0f);
    lv_label_set_text(s_vad_ms_lbl, buf);
    lv_obj_set_style_text_font(s_vad_ms_lbl, &lv_font_montserrat_14, 0);

    s_vad_ms_slider = lv_slider_create(panel);
    lv_obj_set_width(s_vad_ms_slider, LV_PCT(100));
    lv_obj_set_height(s_vad_ms_slider, 14);
    lv_slider_set_range(s_vad_ms_slider, 500, 3000);
    lv_slider_set_value(s_vad_ms_slider, (int32_t)s_vad_silence_ms, LV_ANIM_OFF);
    lv_obj_add_event_cb(s_vad_ms_slider, settings_slider_event, LV_EVENT_VALUE_CHANGED, (void *)2);
    lv_group_add_obj(s_settings_group, s_vad_ms_slider);

    /* 3. Read Speed Slider (75..150%) */
    s_tts_speed_lbl = lv_label_create(panel);
    snprintf(buf, sizeof(buf), "Read Speed (TTS): %d%%", (int)s_tts_speed_pct);
    lv_label_set_text(s_tts_speed_lbl, buf);
    lv_obj_set_style_text_font(s_tts_speed_lbl, &lv_font_montserrat_14, 0);

    s_tts_speed_slider = lv_slider_create(panel);
    lv_obj_set_width(s_tts_speed_slider, LV_PCT(100));
    lv_obj_set_height(s_tts_speed_slider, 14);
    lv_slider_set_range(s_tts_speed_slider, 75, 150);
    lv_slider_set_value(s_tts_speed_slider, (int32_t)s_tts_speed_pct, LV_ANIM_OFF);
    lv_obj_add_event_cb(s_tts_speed_slider, settings_slider_event, LV_EVENT_VALUE_CHANGED, (void *)3);
    lv_group_add_obj(s_settings_group, s_tts_speed_slider);

    /* 4. Mode / VAD quick toggles + Close button */
    lv_obj_t *row = lv_obj_create(panel);
    lv_obj_set_size(row, LV_PCT(100), 50);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);

    s_set_mode_btn = make_button(row, s_settings_group, "Mode", 175, settings_btn_event, 1, &s_set_mode_lbl);
    s_set_vad_btn  = make_button(row, s_settings_group, "VAD", 195, settings_btn_event, 2, &s_set_vad_lbl);
    lv_obj_t *bclose = make_button(row, s_settings_group, "Done", 120, settings_btn_event, 0, NULL);
    lv_obj_set_style_bg_color(bclose, lv_color_hex(0x1B6DA8), 0);

    update_voice_buttons();
    lv_indev_set_group(s_keypad, s_settings_group);
    lv_group_focus_obj(s_mic_gain_slider);
}

static void button_event(lv_event_t *event)
{
    const intptr_t action = (intptr_t)lv_event_get_user_data(event);
    if (action == 1) request_action(ACT_NEW);
    else if (action == 2) request_action(ACT_OPEN);
    else if (action == 3) {
        int result = save_current();
        if (result < 0) papp_ui_message("Save", "The document could not be saved.");
    } else if (action == 4) begin_save_as();
    else if (action == 5) {
        if (s_keyboard && !lv_obj_has_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN)) hide_editor_keyboard();
        else show_editor_keyboard();
    } else if (action == 6) request_action(ACT_EXIT);
    else if (action == 7) begin_find();
    else if (action == 8) apply_history(s_undo_pos - 1);
    else if (action == 9) apply_history(s_undo_pos + 1);
    else if (action == 10) toggle_selection_mode();
    else if (action == 11) copy_selection();
    else if (action == 12) { delete_selection(); paste_clipboard(); }
    else if (action == 14) cut_selection();
    else if (action == 20) trigger_dictate();
    else if (action == 21) trigger_read();
    else if (action == 22) toggle_dictate_mode();
    else if (action == 23) toggle_vad_mode();
    else if (action == 24) show_settings_dialog();
    else if (action == 25) trigger_ask_ai();
    else if (action == 26) toggle_persona();
}

static void text_changed(lv_event_t *event)
{
    (void)event;
    if (s_suppress_change) return;
    s_dirty = true;
    undo_record(lv_textarea_get_text(s_textarea));
    schedule_line_numbers();
    update_position();
}

static void build_main_screen(void)
{
    s_main_root = lv_obj_create(NULL);
    lv_obj_set_style_pad_all(s_main_root, 12, 0);
    lv_obj_set_style_bg_color(s_main_root, lv_color_hex(0x18222B), 0);
    lv_obj_set_style_bg_opa(s_main_root, LV_OPA_COVER, 0);

    lv_obj_t *header = lv_obj_create(s_main_root);
    lv_obj_set_size(header, LV_PCT(100), 52);
    lv_obj_align(header, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(header, 6, 0);

    s_main_group = lv_group_create();
    int rem = (s_width - 24) - 8 * 6;
    /* Proportional weights: New Open Save Dictate 10s/Cont VAD Read Settings Exit (sum=91) */
    const int w_unit = rem > 0 ? rem : 728;
    make_button(header, s_main_group, "New",     (w_unit * 9)  / 91, button_event, 1,  NULL);
    make_button(header, s_main_group, "Open",    (w_unit * 9)  / 91, button_event, 2,  NULL);
    make_button(header, s_main_group, "Save",    (w_unit * 9)  / 91, button_event, 3,  NULL);
    s_dictate_btn = make_button(header, s_main_group, "Dictate",  (w_unit * 13) / 91, button_event, 20, &s_dictate_lbl);
    s_mode_btn    = make_button(header, s_main_group, "10s",      (w_unit * 9)  / 91, button_event, 22, &s_mode_lbl);
    s_vad_btn     = make_button(header, s_main_group, "VAD:On",   (w_unit * 12) / 91, button_event, 23, &s_vad_lbl);
    s_read_btn    = make_button(header, s_main_group, "Read",     (w_unit * 10) / 91, button_event, 21, &s_read_lbl);
    make_button(header, s_main_group, "Settings",(w_unit * 12) / 91, button_event, 24, NULL);
    make_button(header, s_main_group, "Exit",    (w_unit * 8)  / 91, button_event, 6,  NULL);
    update_voice_buttons();

    lv_obj_t *editbar = lv_obj_create(s_main_root);
    lv_obj_set_size(editbar, LV_PCT(100), 48);
    lv_obj_align(editbar, LV_ALIGN_TOP_LEFT, 0, 54);
    lv_obj_set_style_pad_all(editbar, 0, 0);
    lv_obj_set_style_border_width(editbar, 0, 0);
    lv_obj_set_style_bg_opa(editbar, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(editbar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(editbar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(editbar, 6, 0);
    int ew = (s_width - 88) / 11;
    if (ew < 56) ew = 56;
    s_ask_btn     = make_button(editbar, s_main_group, "Ask AI", ew + 12, button_event, 25, &s_ask_lbl);
    s_persona_btn = make_button(editbar, s_main_group, "Winter", ew + 6,  button_event, 26, &s_persona_lbl);
    make_button(editbar, s_main_group, "Kbd", ew, button_event, 5, NULL);
    make_button(editbar, s_main_group, "SaveAs", ew, button_event, 4, NULL);
    make_button(editbar, s_main_group, "Find", ew, button_event, 7, NULL);
    make_button(editbar, s_main_group, "Undo", ew, button_event, 8, NULL);
    make_button(editbar, s_main_group, "Redo", ew, button_event, 9, NULL);
    make_button(editbar, s_main_group, "Sel", ew, button_event, 10, NULL);
    make_button(editbar, s_main_group, "Copy", ew, button_event, 11, NULL);
    make_button(editbar, s_main_group, "Paste", ew, button_event, 12, NULL);
    make_button(editbar, s_main_group, "Cut", ew, button_event, 14, NULL);
    update_voice_buttons();

    s_editor_row = lv_obj_create(s_main_root);
    lv_obj_set_size(s_editor_row, LV_PCT(100), s_height - 184);
    lv_obj_align(s_editor_row, LV_ALIGN_TOP_LEFT, 0, 108);
    lv_obj_set_style_pad_all(s_editor_row, 0, 0);
    lv_obj_set_style_pad_column(s_editor_row, 0, 0);
    lv_obj_set_style_border_width(s_editor_row, 0, 0);
    lv_obj_set_style_bg_opa(s_editor_row, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_editor_row, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(s_editor_row, LV_DIR_NONE);
    lv_obj_set_flex_flow(s_editor_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_editor_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    s_line_gutter = lv_obj_create(s_editor_row);
    lv_obj_set_width(s_line_gutter, 42);
    lv_obj_set_height(s_line_gutter, s_height - 184);
    lv_obj_set_style_pad_all(s_line_gutter, 0, 0);
    lv_obj_set_style_pad_top(s_line_gutter, 8, 0);
    lv_obj_set_style_border_width(s_line_gutter, 0, 0);
    lv_obj_set_style_bg_opa(s_line_gutter, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_line_gutter, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(s_line_gutter, LV_DIR_VER);

    s_line_numbers = lv_label_create(s_line_gutter);
    lv_obj_set_width(s_line_numbers, LV_PCT(100));
    lv_obj_set_style_text_font(s_line_numbers, EDITOR_FONT, 0);
    lv_obj_set_style_text_color(s_line_numbers, lv_color_hex(0x8A9AA8), 0);
    lv_obj_set_style_text_align(s_line_numbers, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(s_line_numbers, LV_LABEL_LONG_CLIP);

    s_textarea = lv_textarea_create(s_editor_row);
    lv_obj_set_flex_grow(s_textarea, 1);
    lv_obj_set_height(s_textarea, s_height - 184);
    lv_textarea_set_placeholder_text(s_textarea, "Press Dictate to speak, or type here and press Read.");
    lv_textarea_set_max_length(s_textarea, (uint32_t)TEXT_LIMIT);
    lv_obj_set_style_text_font(s_textarea, EDITOR_FONT, 0);
    lv_obj_t *textarea_label = lv_textarea_get_label(s_textarea);
    lv_obj_set_style_text_color(textarea_label, lv_color_hex(0x10202A), LV_PART_SELECTED);
    lv_obj_set_style_bg_color(textarea_label, lv_color_hex(0x75CFFF), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(textarea_label, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_add_event_cb(s_textarea, text_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_textarea, editor_scroll_event, LV_EVENT_SCROLL, NULL);
    lv_group_add_obj(s_main_group, s_textarea);

    s_keyboard = lv_keyboard_create(s_main_root);
    lv_obj_set_size(s_keyboard, LV_PCT(100), s_height * 0.40);
    lv_obj_align(s_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_keyboard, s_textarea);
    lv_obj_add_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_keyboard, keyboard_event, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_keyboard, keyboard_event, LV_EVENT_CANCEL, NULL);
    lv_group_add_obj(s_main_group, s_keyboard);

    s_path_label = lv_label_create(s_main_root);
    int footer_side_width = (s_width - 170) / 2;
    if (footer_side_width < 180) footer_side_width = 180;
    lv_obj_set_width(s_path_label, footer_side_width);
    lv_label_set_long_mode(s_path_label, LV_LABEL_LONG_DOT);
    lv_obj_align(s_path_label, LV_ALIGN_BOTTOM_LEFT, 8, -4);
    lv_obj_set_style_text_color(s_path_label, lv_color_hex(0xB8D8EF), 0);
    lv_obj_set_style_text_font(s_path_label, &lv_font_montserrat_14, 0);
    set_path("Untitled");

    s_app_label = lv_label_create(s_main_root);
    lv_label_set_text(s_app_label, "VoicePad");
    lv_obj_set_width(s_app_label, 140);
    lv_obj_set_style_text_font(s_app_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_app_label, lv_color_hex(0x6CE2FF), 0);
    lv_obj_set_style_text_align(s_app_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_app_label, LV_ALIGN_BOTTOM_MID, 0, -3);

    s_position_label = lv_label_create(s_main_root);
    lv_obj_set_width(s_position_label, s_width - 28);
    lv_label_set_long_mode(s_position_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_position_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_position_label, lv_color_hex(0x98D2B0), 0);
    lv_obj_align(s_position_label, LV_ALIGN_BOTTOM_LEFT, 8, -26);

    s_status_label = lv_label_create(s_main_root);
    lv_obj_set_width(s_status_label, footer_side_width);
    lv_label_set_long_mode(s_status_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_status_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(s_status_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(s_status_label, LV_ALIGN_BOTTOM_RIGHT, -8, -4);
    lv_label_set_text(s_status_label, "Ctrl+D Dictate | Ctrl+R Read");

    static const lv_point_precise_t cursor_points[] = {
        { 0, 0 }, { 0, 22 }, { 6, 16 }, { 10, 24 }, { 13, 22 }, { 9, 14 }, { 17, 14 }, { 0, 0 }
    };
    s_mouse_cursor = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_mouse_cursor);
    lv_obj_set_size(s_mouse_cursor, 20, 26);
    lv_obj_remove_flag(s_mouse_cursor, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *outline = lv_line_create(s_mouse_cursor);
    lv_line_set_points(outline, cursor_points, sizeof(cursor_points) / sizeof(cursor_points[0]));
    lv_obj_set_style_line_color(outline, lv_color_hex(0x07111F), 0);
    lv_obj_set_style_line_width(outline, 4, 0);
    lv_obj_set_style_line_rounded(outline, true, 0);
    lv_obj_remove_flag(outline, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *face = lv_line_create(s_mouse_cursor);
    lv_line_set_points(face, cursor_points, sizeof(cursor_points) / sizeof(cursor_points[0]));
    lv_obj_set_style_line_color(face, lv_color_white(), 0);
    lv_obj_set_style_line_width(face, 1, 0);
    lv_obj_set_style_line_rounded(face, true, 0);
    lv_obj_remove_flag(face, LV_OBJ_FLAG_CLICKABLE);

    if (s_dictate_btn) lv_group_focus_obj(s_dictate_btn);
    else lv_group_focus_obj(s_textarea);

    static const char *k_welcome =
        "Welcome to VoicePad on the Winter and Tessa hybrid cluster.\n"
        "Press Read to hear neural Piper TTS (or ESP32 standalone voice).\n"
        "Press Dictate to transcribe speech with Whisper-Tiny.\n";
    s_suppress_change = true;
    lv_textarea_set_text(s_textarea, k_welcome);
    lv_textarea_set_cursor_pos(s_textarea, (int32_t)utf8_chars(k_welcome));
    s_suppress_change = false;
    undo_reset(k_welcome);
    update_line_numbers();
    refresh_cluster_badge();
    update_position();
}

static lv_obj_t *active_textarea(void)
{
    return s_save_root ? s_save_path : s_textarea;
}

static void handle_usb_keyboard(void)
{
    papp_input_event_t event;
    while (papp_input_poll_event(&event)) {
        if (event.type != PAPP_EV_KEY_DOWN) continue;
        lv_obj_t *area = active_textarea();
        if (!area) continue;
        if ((event.mods & (PAPP_MOD_LCTRL | PAPP_MOD_RCTRL)) && area == s_textarea) {
            switch (event.code) {
            case 0x07: trigger_dictate(); continue; /* Ctrl+D */
            case 0x0A: trigger_ask_ai(); continue;  /* Ctrl+G */
            case 0x15: trigger_read(); continue;    /* Ctrl+R */
            case 0x16: {
                int saved = save_current();
                if (saved < 0) papp_ui_message("Save", "Could not save.");
                continue;
            }
            case 0x09: begin_find(); continue;      /* Ctrl+F */
            case 0x04: select_all_text(); continue; /* Ctrl+A */
            case 0x06: copy_selection(); continue;  /* Ctrl+C */
            case 0x19: delete_selection(); paste_clipboard(); continue; /* Ctrl+V */
            case 0x1B: cut_selection(); continue;   /* Ctrl+X */
            case 0x1D: apply_history(s_undo_pos - 1); continue; /* Ctrl+Z */
            case 0x1C: apply_history(s_undo_pos + 1); continue; /* Ctrl+Y */
            case 0x12: request_action(ACT_OPEN); continue; /* Ctrl+O */
            case 0x11: request_action(ACT_NEW); continue;  /* Ctrl+N */
            default: break;
            }
        }
        switch (event.code) {
        case 0x2A:
            if (area == s_textarea && has_selection()) delete_selection();
            else lv_textarea_delete_char(area);
            break;
        case 0x4C:
            if (area == s_textarea && has_selection()) delete_selection();
            else lv_textarea_delete_char_forward(area);
            break;
        case 0x28: case 0x58: lv_textarea_add_char(area, '\n'); break;
        case 0x2B: lv_textarea_add_char(area, '\t'); break;
        case 0x4F: lv_textarea_cursor_right(area); break;
        case 0x50: lv_textarea_cursor_left(area); break;
        case 0x51: lv_textarea_cursor_down(area); break;
        case 0x52: lv_textarea_cursor_up(area); break;
        default:
            if (event.text >= 32) {
                if (area == s_textarea) type_character(event.text);
                else lv_textarea_add_char(area, event.text);
            }
            break;
        }
    }
}

static bool cursor_is_on_first_line(void)
{
    if (!s_textarea) return false;
    const char *text = lv_textarea_get_text(s_textarea);
    uint32_t cursor = lv_textarea_get_cursor_pos(s_textarea);
    const unsigned char *p = (const unsigned char *)text;
    for (uint32_t i = 0; p && *p && i < cursor; ++i) {
        if (*p == '\n') return false;
        if (*p < 0x80) ++p;
        else if ((*p & 0xE0) == 0xC0) p += 2;
        else if ((*p & 0xF0) == 0xE0) p += 3;
        else if ((*p & 0xF8) == 0xF0) p += 4;
        else ++p;
    }
    return true;
}

static lv_obj_t *visible_keyboard(void)
{
    if (s_overwrite_dialog) return NULL;
    if (s_find_keyboard && !lv_obj_has_flag(s_find_keyboard, LV_OBJ_FLAG_HIDDEN)) return s_find_keyboard;
    if (s_save_keyboard && !lv_obj_has_flag(s_save_keyboard, LV_OBJ_FLAG_HIDDEN)) return s_save_keyboard;
    if (s_keyboard && !lv_obj_has_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN)) return s_keyboard;
    return NULL;
}

static bool navigate_main_controls(uint32_t direction)
{
    lv_obj_t *keyboard = visible_keyboard();
    if (keyboard) {
        lv_group_focus_obj(keyboard);
        return false;
    }
    if (!s_main_group || !s_textarea || s_find_root || s_save_root || s_overwrite_dialog || s_settings_dialog) return false;

    lv_obj_t *focused = lv_group_get_focused(s_main_group);
    int index = -1;
    for (unsigned i = 0; i < s_toolbar_button_count; ++i) {
        if (s_toolbar_buttons[i] == focused) { index = (int)i; break; }
    }
    if (index >= 0) {
        const int first_row = 9;
        if (direction == PAPP_BTN_LEFT || direction == PAPP_BTN_RIGHT) {
            int rs = index < first_row ? 0 : first_row;
            int re = index < first_row ? first_row : (int)s_toolbar_button_count;
            int nxt = index + (direction == PAPP_BTN_LEFT ? -1 : 1);
            if (nxt < rs) nxt = rs;
            if (nxt >= re) nxt = re - 1;
            lv_group_focus_obj(s_toolbar_buttons[nxt]);
            return true;
        }
        if (direction == PAPP_BTN_DOWN) {
            if (index < first_row && s_toolbar_button_count > (unsigned)first_row) {
                int nxt = first_row + index;
                if (nxt >= (int)s_toolbar_button_count) nxt = (int)s_toolbar_button_count - 1;
                lv_group_focus_obj(s_toolbar_buttons[nxt]);
            } else {
                lv_group_focus_obj(s_textarea);
            }
            return true;
        }
        if (direction == PAPP_BTN_UP) {
            if (index >= first_row) {
                int col = index - first_row;
                if (col >= first_row) col = first_row - 1;
                lv_group_focus_obj(s_toolbar_buttons[col]);
            }
            return true;
        }
    }
    if (focused == s_textarea && direction == PAPP_BTN_UP && cursor_is_on_first_line() && s_toolbar_button_count) {
        lv_group_focus_obj(s_toolbar_buttons[0]);
        return true;
    }
    return false;
}

static void process_pad(void)
{
    papp_gamepad_t pad = {0};
    (void)papp_input_gamepad(0, &pad);
    const uint32_t dpad_mask = PAPP_BTN_UP | PAPP_BTN_DOWN | PAPP_BTN_LEFT | PAPP_BTN_RIGHT;
    uint32_t nav = pad.buttons;
    if (!(pad.buttons & dpad_mask)) {
        int abs_x = pad.lx < 0 ? -pad.lx : pad.lx;
        int abs_y = pad.ly < 0 ? -pad.ly : pad.ly;
        if (abs_x > 10000 || abs_y > 10000) {
            if (abs_x > abs_y) nav |= pad.lx < 0 ? PAPP_BTN_LEFT : PAPP_BTN_RIGHT;
            else nav |= pad.ly < 0 ? PAPP_BTN_UP : PAPP_BTN_DOWN;
        }
    }
    uint32_t pressed = nav & ~s_previous_buttons;
    s_previous_buttons = nav;
    int64_t now = (int64_t)papp_time_us();
    uint32_t now_ms = (uint32_t)(now / 1000);
    uint32_t dt = s_pad_pointer_tick ? now_ms - s_pad_pointer_tick : 0;
    s_pad_pointer_tick = now_ms;
    if (dt > 50) dt = 50;

    int axes[2] = { pad.rx, pad.ry }, speed[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        int mag = axes[i] < 0 ? -axes[i] : axes[i];
        if (mag > 6500) {
            int sc = (mag - 6500) * 1000 / (32767 - 6500);
            speed[i] = 70 + (sc * sc * 950) / 1000000;
            if (axes[i] < 0) speed[i] = -speed[i];
        }
    }
    if (speed[0] || speed[1]) {
        s_pad_pointer_at = now_ms;
        s_cursor_active_at = now_ms;
        lv_obj_clear_flag(s_mouse_cursor, LV_OBJ_FLAG_HIDDEN);
        int32_t ax = s_pad_pointer_remainder_x + speed[0] * (int32_t)dt;
        int32_t ay = s_pad_pointer_remainder_y + speed[1] * (int32_t)dt;
        int mx = ax / 1000, my = ay / 1000;
        s_pad_pointer_remainder_x = ax - mx * 1000;
        s_pad_pointer_remainder_y = ay - my * 1000;
        s_mouse_x = s_mouse_x + mx < 0 ? 0 : s_mouse_x + mx >= s_width ? s_width - 1 : s_mouse_x + mx;
        s_mouse_y = s_mouse_y + my < 0 ? 0 : s_mouse_y + my >= s_height ? s_height - 1 : s_mouse_y + my;
        lv_obj_set_pos(s_mouse_cursor, s_mouse_x, s_mouse_y);
        lv_obj_move_foreground(s_mouse_cursor);
    }

    const uint32_t dirs[4] = { PAPP_BTN_UP, PAPP_BTN_DOWN, PAPP_BTN_LEFT, PAPP_BTN_RIGHT };
    const uint32_t keys[4] = { LV_KEY_UP, LV_KEY_DOWN, LV_KEY_LEFT, LV_KEY_RIGHT };
    for (int i = 0; i < 4; i++) {
        if (pressed & dirs[i]) {
            if (!navigate_main_controls(dirs[i])) key_push(keys[i]);
            s_repeat_button = dirs[i];
            s_repeat_at = now + 400000;
        } else if ((nav & dirs[i]) && s_repeat_button == dirs[i] && now >= s_repeat_at) {
            if (!navigate_main_controls(dirs[i])) key_push(keys[i]);
            s_repeat_at = now + 85000;
        }
    }
    if (!(nav & s_repeat_button)) s_repeat_button = 0;

    if (pressed & PAPP_BTN_A) {
        if (now_ms - s_pad_pointer_at < 1500) s_pad_mouse_click_pending = true;
        else key_push(LV_KEY_ENTER);
    }
    if (pressed & PAPP_BTN_B) {
        if (s_settings_dialog) close_settings_dialog();
        else if (s_voice_mode != VOICE_IDLE) cancel_voice_worker();
        else if (s_find_root) close_find();
        else if (s_save_root) save_screen_close(false);
        else if (s_keyboard && !lv_obj_has_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN)) hide_editor_keyboard();
        else request_action(ACT_EXIT);
    }
    if (pressed & PAPP_BTN_X) {
        if (!s_find_root && !s_save_root && !s_settings_dialog) {
            if (s_keyboard && !lv_obj_has_flag(s_keyboard, LV_OBJ_FLAG_HIDDEN)) hide_editor_keyboard();
            else show_editor_keyboard();
        }
    }
    bool main_active = !s_find_root && !s_save_root && !s_overwrite_dialog && !s_settings_dialog;
    if (main_active && (pressed & PAPP_BTN_Y)) trigger_dictate();
    if (main_active && (pressed & PAPP_BTN_R1)) trigger_read();
    if (main_active && (pressed & PAPP_BTN_START)) (void)save_current();
    if (main_active && (pressed & PAPP_BTN_SELECT)) request_action(ACT_OPEN);
}

int main(int argc, char **argv)
{
    s_fs = papp_fs();
    s_clst = papp_clst();
    s_voice_mu = papp_mutex_create(false);
    if (!s_fs) {
        papp_ui_message("VoicePad", "PAPP2 filesystem service unavailable.");
        return 1;
    }

    papp_disp_info_t info = {0};
    if (papp_disp_info(&info) && info.width >= 400 && info.height >= 240) {
        s_width = info.width;
        s_height = info.height;
    }
    s_mouse_x = s_width / 2;
    s_mouse_y = s_height / 2;

    papp_surface_cfg_t cfg = { .width = (uint16_t)s_width, .height = (uint16_t)s_height,
        .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 1 };
    s_surface = papp_disp_surface_create(&cfg);
    if (!s_surface) return 1;
    void *framebuffer = papp_disp_lock(s_surface, &s_stride);
    if (!framebuffer || s_stride < s_width) {
        papp_disp_surface_destroy(s_surface);
        return 1;
    }

    lv_init();
    lv_tick_set_cb(tick_ms);
    s_display = lv_display_create(s_width, s_height);
    lv_display_set_default(s_display);
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_display, framebuffer, NULL,
        (uint32_t)s_stride * (uint32_t)s_height * sizeof(uint16_t), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(s_display, flush_display);
    lv_theme_t *theme = lv_theme_default_init(s_display, lv_palette_main(LV_PALETTE_CYAN),
        lv_palette_main(LV_PALETTE_GREEN), true, LV_FONT_DEFAULT);
    lv_display_set_theme(s_display, theme);

    s_touch = lv_indev_create();
    lv_indev_set_type(s_touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_touch, touch_read);
    lv_indev_set_display(s_touch, s_display);
    s_mouse_indev = lv_indev_create();
    lv_indev_set_type(s_mouse_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_mouse_indev, mouse_read);
    lv_indev_set_display(s_mouse_indev, s_display);
    lv_timer_t *mt = lv_indev_get_read_timer(s_mouse_indev);
    if (mt) lv_timer_set_period(mt, 16);
    s_keypad = lv_indev_create();
    lv_indev_set_type(s_keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(s_keypad, keypad_read);
    lv_indev_set_display(s_keypad, s_display);

    load_voice_prefs();
    build_main_screen();
    lv_indev_set_group(s_keypad, s_main_group);
    lv_screen_load(s_main_root);
    lv_indev_set_cursor(s_mouse_indev, s_mouse_cursor);

    if (argc >= 2 && argv && argv[1] && valid_sd_path(argv[1])) (void)load_text_file(argv[1]);

    while (!papp_exit_requested() && !s_quit) {
        process_pad();
        process_mouse();
        handle_usb_keyboard();
        poll_voice_state();
        if (s_line_numbers_dirty && (int32_t)(tick_ms() - s_line_numbers_update_at) >= 0)
            update_line_numbers();
        uint32_t wait = lv_timer_handler();
        if (!s_save_root && !s_find_root) {
            selection_update();
            update_position();
        }
        papp_delay_ms(wait > 10 ? 10 : wait ? wait : 1);
    }

    cancel_voice_worker();
    if (s_voice_mu) papp_mutex_destroy(s_voice_mu);
    lv_deinit();
    for (int i = 0; i < s_undo_count; ++i) free(s_undo[i]);
    free(s_clipboard);
    papp_disp_surface_destroy(s_surface);
    return 0;
}
