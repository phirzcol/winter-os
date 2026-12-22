/*
 * Cyber-Slate Weather & 5-Day Forecast — Native PAPP2 App
 *
 * Ported & upgraded from expansion branch/main/weather_app.c:
 *   - Zero API key required! Open-Meteo primary + wttr.in automatic fallback
 *   - Worldwide city geocoding + 5-digit US ZIP lookup + NorCal quick presets
 *   - Responsive Cyber-Slate UI for 800x480 (Tessa-S31), 1024x600 (Winter-7),
 *     and 1280x720 (Winter-5)
 *   - Cluster Neural Voice Readout ("Speak" button -> Desktop-PC / Pi3B-Brain Piper TTS)
 *   - Full Touch, USB Mouse (with cursor), USB Keyboard, and Gamepad support
 */

#include "papp/papp.h"
#include "lvgl.h"

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PAPP_MANIFEST(
    .id = "tool.weather",
    .name = "Weather",
    .version = PAPP_APP_VERSION,
    .main_stack = 32768,
);

/* ── Cyber-Slate & Electric-Cyan Palette (from expansion branch theme.h) ── */
#define THEME_BG          lv_color_hex(0x101410)
#define THEME_PANEL       lv_color_hex(0x202420)
#define THEME_PANEL_HI    lv_color_hex(0x353B3E)
#define THEME_ACCENT      lv_color_hex(0x00BAFF)
#define THEME_TEXT        lv_color_hex(0xEEEEEE)
#define THEME_TEXT_DIM    lv_color_hex(0x9BA3A8)
#define THEME_GOOD        lv_color_hex(0x29F620)
#define THEME_WARN        lv_color_hex(0xFFA500)
#define THEME_BAD         lv_color_hex(0xFF3031)

#define WX_CFG_PATH       "/sd/config/weather.cfg"
#define WX_TTS_MAX_BYTES  (320u * 1024u)
#define WX_FORECAST_DAYS  5

typedef enum {
    WX_ST_IDLE = 0,
    WX_ST_FETCHING,
    WX_ST_OK,
    WX_ST_FAIL,
} wx_state_t;

typedef struct {
    char  day_hdr[32];
    char  cond[32];
    char  temps[36];
    char  precip[20];
    int   wmo;
    float tmin;
    float tmax;
    int   pop;
    bool  valid;
} wx_day_t;

typedef struct {
    wx_state_t state;
    char  city_display[64];
    char  coords_str[48];
    char  now_temp[24];
    char  feels_str[32];
    char  condition[48];
    char  badge_tag[16];
    char  humidity_str[24];
    char  wind_str[36];
    char  cloud_str[36];
    char  hilo_str[36];
    char  source[32];
    char  err_msg[96];
    int64_t fetched_us;
    wx_day_t days[WX_FORECAST_DAYS];
    int   day_cnt;
    float cur_temp_val;
    int   cur_hum_val;
    float cur_wind_val;
    int   cur_wmo;
} wx_data_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint16_t speed_pct;
    uint16_t voice_id;
} wx_tts_req_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;
    uint32_t sample_count;
    uint8_t  engine_id;
    uint8_t  reserved[3];
} wx_tts_resp_hdr_t;

/* ── Globals ────────────────────────────────────────────────────────────── */
static const papp_if_fs_t      *s_fs;
static const papp_if_net_t     *s_net;
static const papp_if_clst_t    *s_clst;

static papp_surface_t *s_surface;
static int             s_width = 1024;
static int             s_height = 600;
static int             s_stride = 1024;
static lv_display_t   *s_display;
static lv_indev_t     *s_touch_indev;
static lv_indev_t     *s_mouse_indev;
static lv_indev_t     *s_keypad_indev;
static lv_obj_t       *s_mouse_cursor;
static lv_group_t     *s_main_group;
static lv_group_t     *s_modal_group;

static papp_mutex_t   *s_data_mu;
static papp_thread_t  *s_fetch_thr;
static papp_thread_t  *s_tts_thr;
static volatile bool   s_fetch_running;
static volatile bool   s_tts_running;
static volatile bool   s_tts_cancel;
static volatile bool   s_ui_dirty;
static volatile bool   s_quit;

/* Persisted config */
static char  s_cfg_city[64] = "Sacramento";
static bool  s_cfg_metric = false;
static float s_cfg_lat = 38.5816f;
static float s_cfg_lon = -121.4944f;
static bool  s_cfg_has_coords = false;

static wx_data_t s_wx;
static char      s_tts_status[96];
static volatile bool s_tts_status_dirty;

/* Input state */
static int32_t  s_mouse_x = 400, s_mouse_y = 240;
static bool     s_mouse_seen = false;
static bool     s_mouse_left_down = false;
static uint32_t s_prev_pad = 0;
static uint32_t s_keys[24];
static int      s_key_cnt = 0;
static uint32_t s_last_key = 0;
static bool     s_key_down = false;

/* LVGL Widgets */
static lv_obj_t *s_scr;
static lv_obj_t *s_city_lbl;
static lv_obj_t *s_coords_lbl;
static lv_obj_t *s_badge_lbl;
static lv_obj_t *s_temp_lbl;
static lv_obj_t *s_feels_lbl;
static lv_obj_t *s_cond_lbl;
static lv_obj_t *s_humid_lbl;
static lv_obj_t *s_wind_lbl;
static lv_obj_t *s_cloud_lbl;
static lv_obj_t *s_hilo_lbl;
static lv_obj_t *s_status_lbl;
static lv_obj_t *s_unit_btn_lbl;
static lv_obj_t *s_speak_btn;
static lv_obj_t *s_speak_lbl;
static lv_obj_t *s_spinner;

static lv_obj_t *s_day_cards[WX_FORECAST_DAYS];
static lv_obj_t *s_day_hdr_lbl[WX_FORECAST_DAYS];
static lv_obj_t *s_day_cond_lbl[WX_FORECAST_DAYS];
static lv_obj_t *s_day_temp_lbl[WX_FORECAST_DAYS];
static lv_obj_t *s_day_pop_lbl[WX_FORECAST_DAYS];

/* City Modal */
static lv_obj_t *s_modal_bg;
static lv_obj_t *s_city_ta;
static lv_obj_t *s_modal_kbd;

/* ── Utility Helpers ────────────────────────────────────────────────────── */

static uint32_t tick_ms(void)
{
    return (uint32_t)(papp_time_us() / 1000LL);
}

static bool ci_contains(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen) return true;
    }
    return false;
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
            dst[j++] = '%'; dst[j++] = '2'; dst[j++] = '0';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[c >> 4];
            dst[j++] = hex[c & 0x0F];
        }
    }
    if (dst_sz) dst[j] = '\0';
}

static bool is_us_zip(const char *s)
{
    if (!s) return false;
    while (*s == ' ') s++;
    int digits = 0;
    while (isdigit((unsigned char)*s)) { digits++; s++; }
    while (*s == ' ') s++;
    return digits == 5 && *s == '\0';
}

static const char *wmo_to_text(int code)
{
    switch (code) {
    case 0: return "Clear Sky";
    case 1: return "Mainly Clear";
    case 2: return "Partly Cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: return "Light Drizzle";
    case 53: return "Drizzle";
    case 55: return "Heavy Drizzle";
    case 56: case 57: return "Freezing Drizzle";
    case 61: return "Light Rain";
    case 63: return "Rain";
    case 65: return "Heavy Rain";
    case 66: case 67: return "Freezing Rain";
    case 71: return "Light Snow";
    case 73: return "Snow";
    case 75: return "Heavy Snow";
    case 77: return "Snow Grains";
    case 80: return "Light Showers";
    case 81: return "Rain Showers";
    case 82: return "Heavy Showers";
    case 85: case 86: return "Snow Showers";
    case 95: return "Thunderstorm";
    case 96: case 99: return "Storm w/ Hail";
    default: return "Partly Cloudy";
    }
}

static const char *wmo_to_badge(int code)
{
    if (code == 0 || code == 1) return "CLEAR";
    if (code == 2) return "PARTLY";
    if (code == 3) return "CLOUDY";
    if (code == 45 || code == 48) return "FOG";
    if (code >= 51 && code <= 67) return "RAIN";
    if (code >= 71 && code <= 77) return "SNOW";
    if (code >= 80 && code <= 82) return "SHOWER";
    if (code == 85 || code == 86) return "SNOW";
    if (code >= 95) return "STORM";
    return "WEATHER";
}

/* Sakamoto's weekday algorithm: 0=Sun..6=Sat */
static int calc_dow(int y, int m, int d)
{
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void format_day_header(int idx, const char *iso_date, char *out, size_t out_sz)
{
    static const char *const dnames[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const mnames[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    int y = 0, m = 0, d = 0;
    if (iso_date && sscanf(iso_date, "%d-%d-%d", &y, &m, &d) == 3 &&
        m >= 1 && m <= 12 && d >= 1 && d <= 31) {
        int dow = calc_dow(y, m, d);
        if (idx == 0)
            snprintf(out, out_sz, "Today (%s)", dnames[dow]);
        else if (idx == 1)
            snprintf(out, out_sz, "Tomorrow (%s)", dnames[dow]);
        else
            snprintf(out, out_sz, "%s %s %d", dnames[dow], mnames[m - 1], d);
        return;
    }
    static const char *const fallbacks[] = {"Today", "Tomorrow", "Day 3", "Day 4", "Day 5"};
    snprintf(out, out_sz, "%s", (idx >= 0 && idx < 5) ? fallbacks[idx] : "Day");
}

/* ── Config Persistence (/sd/config/weather.cfg) ────────────────────────── */

static void save_cfg(void)
{
    if (!s_fs || !s_fs->open || !s_fs->write || !s_fs->close) return;
    if (s_fs->mkdir) (void)s_fs->mkdir("/sd/config");
    papp_file_t *f = s_fs->open(WX_CFG_PATH, "wb");
    if (!f) return;
    char buf[256];
    int n = snprintf(buf, sizeof(buf),
                     "city=%s\nmetric=%d\nlat=%.4f\nlon=%.4f\nhas_coords=%d\n",
                     s_cfg_city, s_cfg_metric ? 1 : 0,
                     (double)s_cfg_lat, (double)s_cfg_lon,
                     s_cfg_has_coords ? 1 : 0);
    if (n > 0) (void)s_fs->write(f, buf, (size_t)n);
    (void)s_fs->close(f);
}

static void load_cfg(void)
{
    if (!s_fs || !s_fs->open || !s_fs->read || !s_fs->close) return;
    papp_file_t *f = s_fs->open(WX_CFG_PATH, "rb");
    if (!f) return;
    char buf[320];
    size_t n = s_fs->read(f, buf, sizeof(buf) - 1);
    (void)s_fs->close(f);
    buf[n] = '\0';
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ')) p[--len] = '\0';
        if (strncmp(p, "city=", 5) == 0 && p[5]) {
            snprintf(s_cfg_city, sizeof(s_cfg_city), "%s", p + 5);
        } else if (strncmp(p, "metric=", 7) == 0) {
            s_cfg_metric = (atoi(p + 7) != 0);
        } else if (strncmp(p, "lat=", 4) == 0) {
            s_cfg_lat = (float)strtod(p + 4, NULL);
        } else if (strncmp(p, "lon=", 4) == 0) {
            s_cfg_lon = (float)strtod(p + 4, NULL);
        } else if (strncmp(p, "has_coords=", 11) == 0) {
            s_cfg_has_coords = (atoi(p + 11) != 0);
        }
        if (!nl) break;
        p = nl + 1;
    }
}

/* ── HTTPS GET Helper via PAPP2 NET Interface ───────────────────────────── */

static char *http_get_str(const char *url, size_t max_bytes, int *out_status)
{
    if (out_status) *out_status = 0;
    if (!s_net || !url) return NULL;

    for (int pass = 0; pass < 2; pass++) {
        papp_http_req_t req = {
            .method = "GET",
            .url = url,
            .headers = "User-Agent: WinterWeather/1.0\r\nAccept: application/json, text/plain\r\n",
            .timeout_ms = 12000,
            .max_redirects = 4,
            .insecure = (uint8_t)pass, /* pass 0: strict TLS, pass 1: fallback if RTC/cert issue */
        };
        int status = 0;
        papp_http_t *h = s_net->http_open(&req, &status);
        if (out_status) *out_status = status;
        if (!h) {
            if (pass == 0 && (status == PAPP_E_CERT || status == PAPP_E_TLS))
                continue;
            return NULL;
        }
        if (status < 200 || status >= 300) {
            s_net->http_close(h);
            return NULL;
        }
        char *buf = (char *)papp_alloc(max_bytes + 1, 0, 16);
        if (!buf) {
            s_net->http_close(h);
            return NULL;
        }
        size_t total = 0;
        while (total < max_bytes && !papp_exit_requested()) {
            int n = s_net->http_read(h, buf + total, max_bytes - total);
            if (n <= 0) break;
            total += (size_t)n;
        }
        buf[total] = '\0';
        s_net->http_close(h);
        return buf;
    }
    return NULL;
}

/* JSON lightweight field extractors (scoped to a sub-object) */
static bool json_find_float(const char *obj, const char *key, float *out)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(obj, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t') p++;
    char *end = NULL;
    double v = strtod(p, &end);
    if (end == p) return false;
    *out = (float)v;
    return true;
}

static bool json_find_int(const char *obj, const char *key, int *out)
{
    float v = 0.0f;
    if (!json_find_float(obj, key, &v)) return false;
    *out = (int)lrintf(v);
    return true;
}

static bool json_find_str(const char *obj, const char *key, char *out, size_t out_sz)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char *p = strstr(obj, pat);
    if (!p) return false;
    p += strlen(pat);
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_sz) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i > 0;
}

static int json_find_float_array(const char *obj, const char *key, float *arr, int max_n)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":[", key);
    const char *p = strstr(obj, pat);
    if (!p) return 0;
    p += strlen(pat);
    int n = 0;
    while (*p && *p != ']' && n < max_n) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (*p == ']' || !*p) break;
        char *end = NULL;
        double v = strtod(p, &end);
        if (end == p) break;
        arr[n++] = (float)v;
        p = end;
    }
    return n;
}

static int json_find_int_array(const char *obj, const char *key, int *arr, int max_n)
{
    float tmp[WX_FORECAST_DAYS];
    int cap = max_n > WX_FORECAST_DAYS ? WX_FORECAST_DAYS : max_n;
    int n = json_find_float_array(obj, key, tmp, cap);
    for (int i = 0; i < n; i++) arr[i] = (int)lrintf(tmp[i]);
    return n;
}

static int json_find_str_array(const char *obj, const char *key, char out[][24], int max_n)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":[", key);
    const char *p = strstr(obj, pat);
    if (!p) return 0;
    p += strlen(pat);
    int n = 0;
    while (*p && *p != ']' && n < max_n) {
        while (*p && *p != '"' && *p != ']') p++;
        if (*p != '"') break;
        p++;
        size_t i = 0;
        while (*p && *p != '"' && i + 1 < 24) out[n][i++] = *p++;
        out[n][i] = '\0';
        if (*p == '"') p++;
        n++;
    }
    return n;
}

/* ── Geocoding (NorCal Presets + US ZIP + Open-Meteo Global) ────────────── */

typedef struct {
    const char *name;
    const char *label;
    float lat;
    float lon;
} city_preset_t;

static const city_preset_t k_presets[] = {
    { "Sacramento",    "Sacramento, CA",    38.5816f, -121.4944f },
    { "Yuba",          "Yuba City, CA",     39.1404f, -121.6169f },
    { "Marysville",    "Marysville, CA",    39.1457f, -121.5914f },
    { "Coloma",        "Coloma, CA",        38.8016f, -120.8919f },
    { "Roseville",     "Roseville, CA",     38.7521f, -121.2880f },
    { "Chico",         "Chico, CA",         39.7285f, -121.8375f },
    { "San Francisco", "San Francisco, CA", 37.7749f, -122.4194f },
    { "Reno",          "Reno, NV",          39.5296f, -119.8138f },
};

static bool resolve_city_coords(const char *city, float *out_lat, float *out_lon,
                                char *out_label, size_t label_sz)
{
    if (!city || !city[0]) {
        *out_lat = 38.5816f; *out_lon = -121.4944f;
        snprintf(out_label, label_sz, "Sacramento, CA");
        return true;
    }

    for (size_t i = 0; i < sizeof(k_presets) / sizeof(k_presets[0]); i++) {
        if (ci_contains(city, k_presets[i].name)) {
            *out_lat = k_presets[i].lat;
            *out_lon = k_presets[i].lon;
            snprintf(out_label, label_sz, "%s", k_presets[i].label);
            return true;
        }
    }

    /* 5-digit US ZIP code via Zippopotam.us (free, no key!) */
    if (is_us_zip(city)) {
        char zip[8] = {0};
        const char *p = city;
        while (*p == ' ') p++;
        memcpy(zip, p, 5);
        char zurl[96];
        snprintf(zurl, sizeof(zurl), "https://api.zippopotam.us/us/%s", zip);
        int st = 0;
        char *resp = http_get_str(zurl, 4096, &st);
        if (resp && st == 200) {
            char place[48] = "", abbr[8] = "", lats[24] = "", lons[24] = "";
            bool ok_lat = json_find_str(resp, "latitude", lats, sizeof(lats));
            bool ok_lon = json_find_str(resp, "longitude", lons, sizeof(lons));
            if (ok_lat && ok_lon) {
                *out_lat = (float)strtod(lats, NULL);
                *out_lon = (float)strtod(lons, NULL);
                (void)json_find_str(resp, "place name", place, sizeof(place));
                (void)json_find_str(resp, "state abbreviation", abbr, sizeof(abbr));
                if (place[0] && abbr[0])
                    snprintf(out_label, label_sz, "%.36s, %.4s (%.5s)", place, abbr, zip);
                else
                    snprintf(out_label, label_sz, "ZIP %.5s", zip);
                papp_free(resp);
                return true;
            }
        }
        papp_free(resp);
    }

    /* Global Open-Meteo Geocoding API (free, no key!) */
    char enc[96];
    url_encode(city, enc, sizeof(enc));
    char url[256];
    snprintf(url, sizeof(url),
             "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json",
             enc);
    int st = 0;
    char *resp = http_get_str(url, 8192, &st);
    if (resp && st == 200) {
        const char *res = strstr(resp, "\"results\"");
        if (res) {
            float lat = 0.0f, lon = 0.0f;
            if (json_find_float(res, "latitude", &lat) &&
                json_find_float(res, "longitude", &lon)) {
                char nm[40] = "", adm[32] = "", cc[8] = "";
                (void)json_find_str(res, "name", nm, sizeof(nm));
                (void)json_find_str(res, "admin1", adm, sizeof(adm));
                (void)json_find_str(res, "country_code", cc, sizeof(cc));
                if (nm[0] && adm[0])
                    snprintf(out_label, label_sz, "%.32s, %.24s", nm, adm);
                else if (nm[0] && cc[0])
                    snprintf(out_label, label_sz, "%.32s, %.6s", nm, cc);
                else
                    snprintf(out_label, label_sz, "%s", city);
                *out_lat = lat;
                *out_lon = lon;
                papp_free(resp);
                return true;
            }
        }
    }
    papp_free(resp);
    return false;
}

/* ── Open-Meteo + wttr.in Fetchers ──────────────────────────────────────── */

static bool fetch_open_meteo(float lat, float lon, bool metric, const char *label, wx_data_t *out)
{
    char url[448];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,"
             "weather_code,wind_speed_10m,wind_gusts_10m,cloud_cover,precipitation"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
             "&temperature_unit=%s&wind_speed_unit=%s&forecast_days=5&timezone=auto",
             (double)lat, (double)lon,
             metric ? "celsius" : "fahrenheit",
             metric ? "kmh" : "mph");

    int st = 0;
    char *resp = http_get_str(url, 24576, &st);
    if (!resp || st != 200) {
        papp_free(resp);
        return false;
    }

    const char *cur = strstr(resp, ",\"current\":{");
    if (!cur) cur = strstr(resp, "\"current\":{");
    if (!cur) {
        papp_free(resp);
        return false;
    }

    float temp = 0.0f, feels = 0.0f, wind = 0.0f, gust = 0.0f, precip = 0.0f;
    int hum = 0, wmo = 0, cloud = 0;
    bool has_temp = json_find_float(cur, "temperature_2m", &temp);
    if (!has_temp) {
        papp_free(resp);
        return false;
    }
    bool has_feels = json_find_float(cur, "apparent_temperature", &feels);
    (void)json_find_int(cur, "relative_humidity_2m", &hum);
    (void)json_find_int(cur, "weather_code", &wmo);
    (void)json_find_float(cur, "wind_speed_10m", &wind);
    (void)json_find_float(cur, "wind_gusts_10m", &gust);
    (void)json_find_int(cur, "cloud_cover", &cloud);
    (void)json_find_float(cur, "precipitation", &precip);

    char u = metric ? 'C' : 'F';
    const char *wu = metric ? "km/h" : "mph";

    memset(out, 0, sizeof(*out));
    out->state = WX_ST_OK;
    snprintf(out->city_display, sizeof(out->city_display), "%s", label);
    snprintf(out->coords_str, sizeof(out->coords_str), "%.2f%c, %.2f%c",
             fabs((double)lat), lat >= 0 ? 'N' : 'S',
             fabs((double)lon), lon >= 0 ? 'E' : 'W');
    snprintf(out->now_temp, sizeof(out->now_temp), "%.1f\xC2\xB0%c", (double)temp, u);
    if (has_feels)
        snprintf(out->feels_str, sizeof(out->feels_str), "Feels like %.0f\xC2\xB0%c", (double)feels, u);
    else
        out->feels_str[0] = '\0';
    snprintf(out->condition, sizeof(out->condition), "%s", wmo_to_text(wmo));
    snprintf(out->badge_tag, sizeof(out->badge_tag), "%s", wmo_to_badge(wmo));
    snprintf(out->humidity_str, sizeof(out->humidity_str), "%d%%", hum);
    if (gust > wind + 1.5f)
        snprintf(out->wind_str, sizeof(out->wind_str), "%.0f %s (G %.0f)", (double)wind, wu, (double)gust);
    else
        snprintf(out->wind_str, sizeof(out->wind_str), "%.1f %s", (double)wind, wu);
    if (precip > 0.05f)
        snprintf(out->cloud_str, sizeof(out->cloud_str), "%d%% cld | %.1f mm", cloud, (double)precip);
    else
        snprintf(out->cloud_str, sizeof(out->cloud_str), "%d%% cover", cloud);
    snprintf(out->source, sizeof(out->source), "Open-Meteo");
    out->cur_temp_val = temp;
    out->cur_hum_val = hum;
    out->cur_wind_val = wind;
    out->cur_wmo = wmo;
    out->fetched_us = papp_time_us();

    const char *daily = strstr(resp, ",\"daily\":{");
    if (!daily) daily = strstr(resp, "\"daily\":{");
    if (daily) {
        char dates[WX_FORECAST_DAYS][24] = {{0}};
        int wmos[WX_FORECAST_DAYS] = {0};
        float tmaxs[WX_FORECAST_DAYS] = {0};
        float tmins[WX_FORECAST_DAYS] = {0};
        int pops[WX_FORECAST_DAYS] = {0};

        int nd = json_find_str_array(daily, "time", dates, WX_FORECAST_DAYS);
        int nw = json_find_int_array(daily, "weather_code", wmos, WX_FORECAST_DAYS);
        int nx = json_find_float_array(daily, "temperature_2m_max", tmaxs, WX_FORECAST_DAYS);
        int nn = json_find_float_array(daily, "temperature_2m_min", tmins, WX_FORECAST_DAYS);
        int np = json_find_int_array(daily, "precipitation_probability_max", pops, WX_FORECAST_DAYS);

        int cnt = nx < nn ? nx : nn;
        if (cnt > WX_FORECAST_DAYS) cnt = WX_FORECAST_DAYS;
        out->day_cnt = cnt;
        for (int i = 0; i < cnt; i++) {
            wx_day_t *dy = &out->days[i];
            dy->valid = true;
            dy->wmo = (i < nw) ? wmos[i] : 0;
            dy->tmin = tmins[i];
            dy->tmax = tmaxs[i];
            dy->pop = (i < np) ? pops[i] : 0;
            format_day_header(i, (i < nd) ? dates[i] : NULL, dy->day_hdr, sizeof(dy->day_hdr));
            snprintf(dy->cond, sizeof(dy->cond), "%s", wmo_to_text(dy->wmo));
            snprintf(dy->temps, sizeof(dy->temps), "%.0f\xC2\xB0 / %.0f\xC2\xB0%c",
                     (double)dy->tmin, (double)dy->tmax, u);
            if (dy->pop > 0)
                snprintf(dy->precip, sizeof(dy->precip), "Rain %d%%", dy->pop);
            else
                snprintf(dy->precip, sizeof(dy->precip), "Dry");
        }
        if (cnt > 0) {
            snprintf(out->hilo_str, sizeof(out->hilo_str), "L %.0f\xC2\xB0 / H %.0f\xC2\xB0%c",
                     (double)tmins[0], (double)tmaxs[0], u);
        }
    }
    if (!out->hilo_str[0]) snprintf(out->hilo_str, sizeof(out->hilo_str), "--");

    papp_free(resp);
    return true;
}

static bool fetch_wttr_fallback(const char *city, bool metric, wx_data_t *out)
{
    char enc[96];
    url_encode(city && city[0] ? city : "Sacramento", enc, sizeof(enc));
    char url[224];
    snprintf(url, sizeof(url), "https://wttr.in/%s?format=%%t%%7C%%C%%7C%%h%%7C%%w&%s",
             enc, metric ? "m" : "u");
    int st = 0;
    char *resp = http_get_str(url, 2048, &st);
    if (!resp || st != 200) {
        papp_free(resp);
        snprintf(url, sizeof(url), "http://wttr.in/%s?format=%%t%%7C%%C%%7C%%h%%7C%%w&%s",
                 enc, metric ? "m" : "u");
        resp = http_get_str(url, 2048, &st);
    }
    if (!resp || st != 200) {
        papp_free(resp);
        return false;
    }

    size_t len = strlen(resp);
    while (len > 0 && (resp[len - 1] == '\r' || resp[len - 1] == '\n' || resp[len - 1] == ' '))
        resp[--len] = '\0';

    char *p1 = strchr(resp, '|');
    char *p2 = p1 ? strchr(p1 + 1, '|') : NULL;
    char *p3 = p2 ? strchr(p2 + 1, '|') : NULL;
    if (!p1 || !p2 || !p3) {
        papp_free(resp);
        return false;
    }
    *p1 = *p2 = *p3 = '\0';

    memset(out, 0, sizeof(*out));
    out->state = WX_ST_OK;
    snprintf(out->city_display, sizeof(out->city_display), "%s", city);
    snprintf(out->now_temp, sizeof(out->now_temp), "%s", resp[0] == '+' ? resp + 1 : resp);
    snprintf(out->condition, sizeof(out->condition), "%s", p1 + 1);
    snprintf(out->badge_tag, sizeof(out->badge_tag), "LIVE");
    snprintf(out->humidity_str, sizeof(out->humidity_str), "%s", p2 + 1);
    snprintf(out->wind_str, sizeof(out->wind_str), "%s", p3 + 1);
    snprintf(out->cloud_str, sizeof(out->cloud_str), "wttr.in live");
    snprintf(out->hilo_str, sizeof(out->hilo_str), "--");
    snprintf(out->source, sizeof(out->source), "wttr.in");
    out->fetched_us = papp_time_us();
    papp_free(resp);
    return true;
}

/* ── Background Workers (Weather Fetch & Cluster Neural Voice Readout) ──── */

static int fetch_worker(void *arg)
{
    (void)arg;
    char city[64];
    bool metric;
    papp_mutex_lock(s_data_mu);
    snprintf(city, sizeof(city), "%s", s_cfg_city);
    metric = s_cfg_metric;
    s_wx.state = WX_ST_FETCHING;
    s_ui_dirty = true;
    papp_mutex_unlock(s_data_mu);

    if (!s_net) {
        papp_mutex_lock(s_data_mu);
        s_wx.state = WX_ST_FAIL;
        snprintf(s_wx.err_msg, sizeof(s_wx.err_msg), "Network interface unavailable");
        s_ui_dirty = true;
        papp_mutex_unlock(s_data_mu);
        s_fetch_running = false;
        return 0;
    }

    if (s_net->up(12000) != PAPP_E_OK) {
        papp_mutex_lock(s_data_mu);
        s_wx.state = WX_ST_FAIL;
        snprintf(s_wx.err_msg, sizeof(s_wx.err_msg), "Wi-Fi offline (Settings -> Wi-Fi)");
        s_ui_dirty = true;
        papp_mutex_unlock(s_data_mu);
        s_fetch_running = false;
        return 0;
    }

    float lat = s_cfg_lat, lon = s_cfg_lon;
    char label[64];
    snprintf(label, sizeof(label), "%s", city);
    bool geo_ok = resolve_city_coords(city, &lat, &lon, label, sizeof(label));
    if (geo_ok) {
        s_cfg_lat = lat;
        s_cfg_lon = lon;
        s_cfg_has_coords = true;
        save_cfg();
    } else if (!s_cfg_has_coords) {
        lat = 38.5816f;
        lon = -121.4944f;
    }

    wx_data_t tmp;
    bool ok = fetch_open_meteo(lat, lon, metric, label, &tmp);
    if (!ok) ok = fetch_wttr_fallback(city, metric, &tmp);

    papp_mutex_lock(s_data_mu);
    if (ok) {
        s_wx = tmp;
    } else {
        s_wx.state = WX_ST_FAIL;
        snprintf(s_wx.err_msg, sizeof(s_wx.err_msg), "Could not reach Open-Meteo or wttr.in");
    }
    s_ui_dirty = true;
    papp_mutex_unlock(s_data_mu);

    s_fetch_running = false;
    return 0;
}

static void start_fetch(void)
{
    if (s_fetch_running) return;
    if (s_fetch_thr) {
        papp_thread_join(s_fetch_thr, 100, NULL);
        s_fetch_thr = NULL;
    }
    s_fetch_running = true;
    papp_thread_cfg_t tc = {
        .name = "wx_fetch",
        .stack_size = 12288,
        .prio = PAPP_PRIO_NORMAL,
        .core = -1,
    };
    s_fetch_thr = papp_thread_create(fetch_worker, NULL, &tc);
    if (!s_fetch_thr) s_fetch_running = false;
}

static void post_tts_status(const char *msg)
{
    papp_mutex_lock(s_data_mu);
    snprintf(s_tts_status, sizeof(s_tts_status), "%s", msg ? msg : "");
    s_tts_status_dirty = true;
    papp_mutex_unlock(s_data_mu);
}

static int tts_worker(void *arg)
{
    (void)arg;
    char speech[320];
    papp_mutex_lock(s_data_mu);
    if (s_wx.state != WX_ST_OK) {
        papp_mutex_unlock(s_data_mu);
        post_tts_status("Fetch weather first before speaking.");
        s_tts_running = false;
        return 0;
    }
    const char *deg_word = s_cfg_metric ? "degrees Celsius" : "degrees Fahrenheit";
    const char *spd_word = s_cfg_metric ? "kilometers per hour" : "miles per hour";
    if (s_wx.day_cnt >= 2) {
        snprintf(speech, sizeof(speech),
                 "Weather for %s. Currently %.0f %s and %s, humidity %d percent, wind %.0f %s. "
                 "Today high %.0f, low %.0f. Tomorrow %s, high %.0f.",
                 s_wx.city_display, (double)s_wx.cur_temp_val, deg_word,
                 s_wx.condition, s_wx.cur_hum_val, (double)s_wx.cur_wind_val, spd_word,
                 (double)s_wx.days[0].tmax, (double)s_wx.days[0].tmin,
                 s_wx.days[1].cond, (double)s_wx.days[1].tmax);
    } else {
        snprintf(speech, sizeof(speech),
                 "Weather for %s. Currently %s and %s, humidity %s, wind %s.",
                 s_wx.city_display, s_wx.now_temp, s_wx.condition,
                 s_wx.humidity_str, s_wx.wind_str);
    }
    papp_mutex_unlock(s_data_mu);

    uint8_t *resp = (uint8_t *)papp_alloc(WX_TTS_MAX_BYTES, 0, 16);
    if (!resp || !s_clst) {
        papp_free(resp);
        post_tts_status("Cluster voice service unavailable.");
        s_tts_running = false;
        return 0;
    }

    post_tts_status("Synthesizing weather readout via cluster...");
    uint8_t req_buf[sizeof(wx_tts_req_t) + sizeof(speech)];
    wx_tts_req_t req = { .sample_rate = 16000, .speed_pct = 100, .voice_id = 0 };
    memcpy(req_buf, &req, sizeof(req));
    size_t slen = strlen(speech);
    memcpy(req_buf + sizeof(req), speech, slen + 1);

    size_t out_len = 0;
    papp_cluster_stat_t st = {0};
    int rc = s_clst->exec(PAPP_CLST_K_TTS, req_buf, sizeof(req) + slen + 1,
                          resp, WX_TTS_MAX_BYTES, &out_len,
                          0, PAPP_CLST_F_PREFER_REMOTE, &st);
    if (!s_tts_cancel && !papp_exit_requested() && rc == PAPP_E_OK && out_len > sizeof(wx_tts_resp_hdr_t)) {
        wx_tts_resp_hdr_t th;
        memcpy(&th, resp, sizeof(th));
        uint32_t sr = (th.sample_rate >= 8000 && th.sample_rate <= 48000) ? th.sample_rate : 16000;
        size_t ns = (out_len - sizeof(th)) / sizeof(int16_t);
        if (th.sample_count && th.sample_count < ns) ns = th.sample_count;
        const char *eng = th.engine_id == 1 ? "Piper-Neural" :
                          th.engine_id == 2 ? "Host-TTS" : "ESP32-TTS";
        char msg[80];
        snprintf(msg, sizeof(msg), "Speaking forecast via %s (%ums)", eng, (unsigned)(st.total_us / 1000u));
        post_tts_status(msg);

        papp_audio_cfg_t acfg = { .rate = sr, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 120 };
        papp_audio_stream_t *as = papp_audio_open(&acfg);
        if (as) {
            const int16_t *pcm = (const int16_t *)(resp + sizeof(th));
            size_t pos = 0;
            while (pos < ns && !s_tts_cancel && !papp_exit_requested()) {
                size_t chunk = (ns - pos > 512) ? 512 : (ns - pos);
                (void)papp_audio_write(as, pcm + pos, chunk, 300);
                pos += chunk;
            }
            if (!s_tts_cancel) papp_delay_ms(160);
            papp_audio_close(as);
        }
    } else if (!s_tts_cancel) {
        post_tts_status("Voice synthesis unavailable.");
    }

    papp_free(resp);
    s_tts_running = false;
    s_ui_dirty = true;
    return 0;
}

static void toggle_speak(void)
{
    if (s_tts_running) {
        s_tts_cancel = true;
        return;
    }
    if (s_tts_thr) {
        papp_thread_join(s_tts_thr, 100, NULL);
        s_tts_thr = NULL;
    }
    s_tts_cancel = false;
    s_tts_running = true;
    papp_thread_cfg_t tc = {
        .name = "wx_tts",
        .stack_size = 8192,
        .prio = PAPP_PRIO_NORMAL,
        .core = -1,
    };
    s_tts_thr = papp_thread_create(tts_worker, NULL, &tc);
    if (!s_tts_thr) s_tts_running = false;
    s_ui_dirty = true;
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
    if (s_key_cnt < 24) s_keys[s_key_cnt++] = k;
}

/* ── UI Update & City Modal ─────────────────────────────────────────────── */

static void close_city_modal(void);

static void update_ui(void)
{
    wx_data_t wx;
    papp_mutex_lock(s_data_mu);
    wx = s_wx;
    papp_mutex_unlock(s_data_mu);

    if (s_spinner) {
        if (wx.state == WX_ST_FETCHING) lv_obj_clear_flag(s_spinner, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_spinner, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_unit_btn_lbl)
        lv_label_set_text(s_unit_btn_lbl, s_cfg_metric ? "\xC2\xB0""C" : "\xC2\xB0""F");

    if (s_speak_btn && s_speak_lbl) {
        lv_label_set_text(s_speak_lbl, s_tts_running ? "Stop" : "Speak");
        lv_obj_set_style_bg_color(s_speak_btn,
                                  s_tts_running ? lv_color_hex(0xB83232) : lv_color_hex(0x1E6B52), 0);
    }

    if (wx.state == WX_ST_OK) {
        lv_label_set_text(s_city_lbl, wx.city_display[0] ? wx.city_display : s_cfg_city);
        lv_label_set_text(s_coords_lbl, wx.coords_str);
        lv_label_set_text(s_badge_lbl, wx.badge_tag[0] ? wx.badge_tag : "LIVE");
        lv_label_set_text(s_temp_lbl, wx.now_temp);
        lv_label_set_text(s_feels_lbl, wx.feels_str);
        lv_label_set_text(s_cond_lbl, wx.condition);
        lv_label_set_text(s_humid_lbl, wx.humidity_str);
        lv_label_set_text(s_wind_lbl, wx.wind_str);
        lv_label_set_text(s_cloud_lbl, wx.cloud_str);
        lv_label_set_text(s_hilo_lbl, wx.hilo_str);

        for (int i = 0; i < WX_FORECAST_DAYS; i++) {
            if (!s_day_cards[i]) continue;
            if (i < wx.day_cnt && wx.days[i].valid) {
                lv_obj_clear_flag(s_day_cards[i], LV_OBJ_FLAG_HIDDEN);
                lv_label_set_text(s_day_hdr_lbl[i], wx.days[i].day_hdr);
                lv_label_set_text(s_day_cond_lbl[i], wx.days[i].cond);
                lv_label_set_text(s_day_temp_lbl[i], wx.days[i].temps);
                lv_label_set_text(s_day_pop_lbl[i], wx.days[i].precip);
            } else {
                lv_obj_add_flag(s_day_cards[i], LV_OBJ_FLAG_HIDDEN);
            }
        }

        int mins = (int)((papp_time_us() - wx.fetched_us) / 60000000LL);
        if (mins < 1)
            lv_label_set_text_fmt(s_status_lbl, "Online | Updated just now (%s)", wx.source);
        else
            lv_label_set_text_fmt(s_status_lbl, "Online | %d min ago (%s)", mins, wx.source);
        lv_obj_set_style_text_color(s_status_lbl, THEME_GOOD, 0);
    } else if (wx.state == WX_ST_FETCHING) {
        lv_label_set_text(s_city_lbl, s_cfg_city);
        lv_label_set_text(s_cond_lbl, "Fetching live weather...");
        lv_label_set_text(s_status_lbl, "Querying Open-Meteo (no API key required)...");
        lv_obj_set_style_text_color(s_status_lbl, THEME_WARN, 0);
    } else if (wx.state == WX_ST_FAIL) {
        lv_label_set_text(s_city_lbl, s_cfg_city);
        lv_label_set_text(s_cond_lbl, "Weather unavailable");
        lv_label_set_text(s_status_lbl, wx.err_msg[0] ? wx.err_msg : "Connection failed");
        lv_obj_set_style_text_color(s_status_lbl, THEME_BAD, 0);
    }
}

static void apply_new_city(const char *city_txt)
{
    if (!city_txt) return;
    while (*city_txt == ' ') city_txt++;
    if (!*city_txt) return;
    snprintf(s_cfg_city, sizeof(s_cfg_city), "%s", city_txt);
    s_cfg_has_coords = false;
    save_cfg();
    close_city_modal();
    start_fetch();
}

static void preset_btn_cb(lv_event_t *e)
{
    const char *city = (const char *)lv_event_get_user_data(e);
    apply_new_city(city);
}

static void modal_save_cb(lv_event_t *e)
{
    (void)e;
    if (s_city_ta) apply_new_city(lv_textarea_get_text(s_city_ta));
}

static void modal_cancel_cb(lv_event_t *e)
{
    (void)e;
    close_city_modal();
}

static void modal_kbd_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) modal_save_cb(e);
    else if (code == LV_EVENT_CANCEL) close_city_modal();
}

static void close_city_modal(void)
{
    if (s_modal_bg) {
        lv_obj_delete(s_modal_bg);
        s_modal_bg = NULL;
        s_city_ta = NULL;
        s_modal_kbd = NULL;
    }
    if (s_modal_group) {
        lv_group_delete(s_modal_group);
        s_modal_group = NULL;
    }
    if (s_keypad_indev && s_main_group)
        lv_indev_set_group(s_keypad_indev, s_main_group);
}

static void open_city_modal(void)
{
    if (s_modal_bg) return;

    s_modal_bg = lv_obj_create(s_scr);
    lv_obj_set_size(s_modal_bg, s_width, s_height);
    lv_obj_set_pos(s_modal_bg, 0, 0);
    lv_obj_set_style_bg_color(s_modal_bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_modal_bg, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_modal_bg, 0, 0);
    lv_obj_set_style_radius(s_modal_bg, 0, 0);
    lv_obj_set_style_pad_all(s_modal_bg, 0, 0);
    lv_obj_clear_flag(s_modal_bg, LV_OBJ_FLAG_SCROLLABLE);

    int mw = (s_width >= 1000) ? 720 : (s_width - 40);
    int mh = (s_height >= 580) ? 260 : 216;
    lv_obj_t *box = lv_obj_create(s_modal_bg);
    lv_obj_set_size(box, mw, mh);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_style_bg_color(box, THEME_PANEL, 0);
    lv_obj_set_style_border_color(box, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_pad_all(box, 12, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(box);
    lv_label_set_text(title, "Set City Name or 5-Digit US ZIP");
    lv_obj_set_style_text_color(title, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 0);

    /* Input row */
    s_city_ta = lv_textarea_create(box);
    lv_obj_set_size(s_city_ta, mw - 230, 42);
    lv_obj_align(s_city_ta, LV_ALIGN_TOP_LEFT, 0, 32);
    lv_textarea_set_one_line(s_city_ta, true);
    lv_textarea_set_text(s_city_ta, s_cfg_city);
    lv_textarea_set_placeholder_text(s_city_ta, "e.g. Sacramento or 95814");
    lv_obj_set_style_bg_color(s_city_ta, THEME_PANEL_HI, 0);
    lv_obj_set_style_text_color(s_city_ta, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_city_ta, &lv_font_montserrat_18, 0);

    lv_obj_t *save_b = lv_button_create(box);
    lv_obj_set_size(save_b, 92, 42);
    lv_obj_align(save_b, LV_ALIGN_TOP_RIGHT, -100, 32);
    lv_obj_set_style_bg_color(save_b, THEME_ACCENT, 0);
    lv_obj_add_event_cb(save_b, modal_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(save_b);
    lv_label_set_text(sl, "Save");
    lv_obj_set_style_text_color(sl, lv_color_black(), 0);
    lv_obj_set_style_text_font(sl, &lv_font_montserrat_16, 0);
    lv_obj_center(sl);

    lv_obj_t *can_b = lv_button_create(box);
    lv_obj_set_size(can_b, 92, 42);
    lv_obj_align(can_b, LV_ALIGN_TOP_RIGHT, 0, 32);
    lv_obj_set_style_bg_color(can_b, THEME_PANEL_HI, 0);
    lv_obj_add_event_cb(can_b, modal_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = lv_label_create(can_b);
    lv_label_set_text(cl, "Cancel");
    lv_obj_set_style_text_color(cl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(cl, &lv_font_montserrat_16, 0);
    lv_obj_center(cl);

    /* Quick-pick city presets */
    lv_obj_t *prow = lv_obj_create(box);
    lv_obj_set_size(prow, mw - 28, mh - 102);
    lv_obj_align(prow, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_opa(prow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(prow, 0, 0);
    lv_obj_set_style_pad_all(prow, 0, 0);
    lv_obj_set_style_pad_gap(prow, 8, 0);
    lv_obj_set_flex_flow(prow, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_clear_flag(prow, LV_OBJ_FLAG_SCROLLABLE);

    s_modal_group = lv_group_create();
    lv_group_add_obj(s_modal_group, s_city_ta);
    lv_group_add_obj(s_modal_group, save_b);
    lv_group_add_obj(s_modal_group, can_b);

    for (size_t i = 0; i < sizeof(k_presets) / sizeof(k_presets[0]); i++) {
        lv_obj_t *pb = lv_button_create(prow);
        lv_obj_set_size(pb, LV_SIZE_CONTENT, 34);
        lv_obj_set_style_bg_color(pb, THEME_PANEL_HI, 0);
        lv_obj_set_style_border_color(pb, lv_color_hex(0x4E5B62), 0);
        lv_obj_set_style_border_width(pb, 1, 0);
        lv_obj_set_style_radius(pb, 6, 0);
        lv_obj_set_style_pad_hor(pb, 12, 0);
        lv_obj_add_event_cb(pb, preset_btn_cb, LV_EVENT_CLICKED, (void *)k_presets[i].name);
        lv_obj_t *pl = lv_label_create(pb);
        lv_label_set_text(pl, k_presets[i].label);
        lv_obj_set_style_text_color(pl, THEME_TEXT, 0);
        lv_obj_set_style_text_font(pl, &lv_font_montserrat_14, 0);
        lv_obj_center(pl);
        lv_group_add_obj(s_modal_group, pb);
    }

    /* On-screen keyboard at bottom */
    int kbh = s_height - mh - 20;
    if (kbh < 180) kbh = 180;
    if (kbh > 250) kbh = 250;
    s_modal_kbd = lv_keyboard_create(s_modal_bg);
    lv_obj_set_size(s_modal_kbd, s_width, kbh);
    lv_obj_align(s_modal_kbd, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_modal_kbd, s_city_ta);
    lv_obj_add_event_cb(s_modal_kbd, modal_kbd_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_modal_kbd, modal_kbd_cb, LV_EVENT_CANCEL, NULL);

    if (s_keypad_indev) {
        lv_indev_set_group(s_keypad_indev, s_modal_group);
        lv_group_focus_obj(s_city_ta);
    }
}

/* ── Header Button Callbacks ────────────────────────────────────────────── */

static void hdr_btn_cb(lv_event_t *e)
{
    intptr_t act = (intptr_t)lv_event_get_user_data(e);
    if (act == 1) {
        s_quit = true;
    } else if (act == 2) {
        open_city_modal();
    } else if (act == 3) {
        s_cfg_metric = !s_cfg_metric;
        save_cfg();
        start_fetch();
    } else if (act == 4) {
        toggle_speak();
    } else if (act == 5) {
        start_fetch();
    }
}

static lv_obj_t *make_hdr_btn(lv_obj_t *parent, const char *txt, int w, intptr_t act,
                              lv_color_t bg, lv_color_t fg, lv_obj_t **lbl_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, 36);
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_set_style_radius(b, 6, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_add_event_cb(b, hdr_btn_cb, LV_EVENT_CLICKED, (void *)act);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_color(l, fg, 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    if (s_main_group) lv_group_add_obj(s_main_group, b);
    return b;
}

static lv_obj_t *make_metric_tile(lv_obj_t *parent, int w, int h, const char *title,
                                  const char *init_val, lv_obj_t **val_out)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, w, h);
    lv_obj_set_style_bg_color(c, THEME_PANEL_HI, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(0x465258), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_radius(c, 8, 0);
    lv_obj_set_style_pad_hor(c, 12, 0);
    lv_obj_set_style_pad_ver(c, 8, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *tl = lv_label_create(c);
    lv_label_set_text(tl, title);
    lv_obj_set_style_text_color(tl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(tl, &lv_font_montserrat_14, 0);
    lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *vl = lv_label_create(c);
    lv_label_set_text(vl, init_val);
    lv_obj_set_style_text_color(vl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(vl, (s_width >= 1000) ? &lv_font_montserrat_20 : &lv_font_montserrat_16, 0);
    lv_obj_align(vl, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    if (val_out) *val_out = vl;
    return c;
}

/* ── Main Responsive Screen Builder ─────────────────────────────────────── */

static void build_screen(void)
{
    bool compact = (s_width < 900);
    int pad = compact ? 10 : 16;
    int hdr_h = 52;
    int body_y = hdr_h + pad;
    int body_h = s_height - body_y - pad;
    int left_w = ((s_width - pad * 3) * 53) / 100;
    int right_w = s_width - pad * 3 - left_w;

    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, THEME_BG, 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    s_main_group = lv_group_create();

    /* Header Bar */
    lv_obj_t *hdr = lv_obj_create(s_scr);
    lv_obj_set_size(hdr, s_width, hdr_h);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_style_bg_color(hdr, THEME_PANEL, 0);
    lv_obj_set_style_border_color(hdr, THEME_ACCENT, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 2, 0);
    lv_obj_set_style_radius(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, pad, 0);
    lv_obj_set_style_pad_ver(hdr, 6, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    make_hdr_btn(hdr, LV_SYMBOL_LEFT " Exit", compact ? 76 : 92, 1, lv_color_hex(0xB83232), THEME_TEXT, NULL);

    lv_obj_t *title = lv_label_create(hdr);
    lv_label_set_text(title, compact ? "WEATHER" : "WEATHER & FORECAST");
    lv_obj_set_style_text_color(title, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(title, compact ? &lv_font_montserrat_18 : &lv_font_montserrat_20, 0);

    lv_obj_t *btns = lv_obj_create(hdr);
    lv_obj_set_size(btns, LV_SIZE_CONTENT, 40);
    lv_obj_set_style_bg_opa(btns, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btns, 0, 0);
    lv_obj_set_style_pad_all(btns, 0, 0);
    lv_obj_set_style_pad_column(btns, compact ? 6 : 8, 0);
    lv_obj_set_flex_flow(btns, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btns, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(btns, LV_OBJ_FLAG_SCROLLABLE);

    make_hdr_btn(btns, LV_SYMBOL_EDIT " City", compact ? 76 : 88, 2, THEME_PANEL_HI, THEME_TEXT, NULL);
    make_hdr_btn(btns, s_cfg_metric ? "\xC2\xB0""C" : "\xC2\xB0""F", compact ? 48 : 56, 3,
                 THEME_PANEL_HI, THEME_TEXT, &s_unit_btn_lbl);
    s_speak_btn = make_hdr_btn(btns, "Speak", compact ? 72 : 84, 4,
                               lv_color_hex(0x1E6B52), THEME_TEXT, &s_speak_lbl);
    make_hdr_btn(btns, LV_SYMBOL_REFRESH " Fetch", compact ? 84 : 96, 5, THEME_ACCENT, lv_color_black(), NULL);

    /* ── Left Panel: Current Conditions ── */
    lv_obj_t *cur = lv_obj_create(s_scr);
    lv_obj_set_size(cur, left_w, body_h);
    lv_obj_set_pos(cur, pad, body_y);
    lv_obj_set_style_bg_color(cur, THEME_PANEL, 0);
    lv_obj_set_style_border_color(cur, THEME_PANEL_HI, 0);
    lv_obj_set_style_border_width(cur, 1, 0);
    lv_obj_set_style_radius(cur, 12, 0);
    lv_obj_set_style_pad_all(cur, compact ? 14 : 20, 0);
    lv_obj_clear_flag(cur, LV_OBJ_FLAG_SCROLLABLE);

    s_city_lbl = lv_label_create(cur);
    lv_label_set_text(s_city_lbl, s_cfg_city);
    lv_obj_set_style_text_color(s_city_lbl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(s_city_lbl, compact ? &lv_font_montserrat_20 : &lv_font_montserrat_24, 0);
    lv_obj_align(s_city_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_coords_lbl = lv_label_create(cur);
    lv_label_set_text(s_coords_lbl, "");
    lv_obj_set_style_text_color(s_coords_lbl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(s_coords_lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(s_coords_lbl, LV_ALIGN_TOP_LEFT, 0, compact ? 26 : 30);

    /* High-contrast condition pill badge (top-right of current card) */
    lv_obj_t *badge = lv_obj_create(cur);
    lv_obj_set_size(badge, LV_SIZE_CONTENT, 32);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(badge, lv_color_hex(0x0E3A4E), 0);
    lv_obj_set_style_border_color(badge, THEME_ACCENT, 0);
    lv_obj_set_style_border_width(badge, 1, 0);
    lv_obj_set_style_radius(badge, 8, 0);
    lv_obj_set_style_pad_hor(badge, 12, 0);
    lv_obj_set_style_pad_ver(badge, 4, 0);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
    s_badge_lbl = lv_label_create(badge);
    lv_label_set_text(s_badge_lbl, "SYNC");
    lv_obj_set_style_text_color(s_badge_lbl, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(s_badge_lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(s_badge_lbl);

    /* Hero Temperature + Feels Like + Condition */
    s_temp_lbl = lv_label_create(cur);
    lv_label_set_text(s_temp_lbl, "--");
    lv_obj_set_style_text_color(s_temp_lbl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_temp_lbl, &lv_font_montserrat_48, 0);
    lv_obj_align(s_temp_lbl, LV_ALIGN_TOP_LEFT, 0, compact ? 52 : 66);

    s_feels_lbl = lv_label_create(cur);
    lv_label_set_text(s_feels_lbl, "");
    lv_obj_set_style_text_color(s_feels_lbl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(s_feels_lbl, &lv_font_montserrat_16, 0);
    lv_obj_align(s_feels_lbl, LV_ALIGN_TOP_RIGHT, 0, compact ? 74 : 90);

    s_cond_lbl = lv_label_create(cur);
    lv_label_set_text(s_cond_lbl, "Loading weather...");
    lv_obj_set_style_text_color(s_cond_lbl, THEME_TEXT, 0);
    lv_obj_set_style_text_font(s_cond_lbl, compact ? &lv_font_montserrat_20 : &lv_font_montserrat_24, 0);
    lv_obj_align(s_cond_lbl, LV_ALIGN_TOP_LEFT, 0, compact ? 112 : 132);

    /* 2x2 Metrics Grid */
    int inner_w = left_w - (compact ? 28 : 40);
    int gap = compact ? 8 : 12;
    int tile_w = (inner_w - gap) / 2;
    int grid_y = compact ? 150 : 182;
    int grid_h = body_h - grid_y - (compact ? 56 : 74);
    int tile_h = (grid_h - gap) / 2;
    if (tile_h < 56) tile_h = 56;
    if (tile_h > 96) tile_h = 96;

    lv_obj_t *grid = lv_obj_create(cur);
    lv_obj_set_size(grid, inner_w, tile_h * 2 + gap);
    lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, grid_y);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_gap(grid, gap, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

    make_metric_tile(grid, tile_w, tile_h, "HUMIDITY", "--%", &s_humid_lbl);
    make_metric_tile(grid, tile_w, tile_h, "WIND", "--", &s_wind_lbl);
    make_metric_tile(grid, tile_w, tile_h, "SKY / PRECIP", "--", &s_cloud_lbl);
    make_metric_tile(grid, tile_w, tile_h, "TODAY RANGE", "--", &s_hilo_lbl);

    s_status_lbl = lv_label_create(cur);
    lv_label_set_text(s_status_lbl, "Connecting...");
    lv_obj_set_style_text_color(s_status_lbl, THEME_TEXT_DIM, 0);
    lv_obj_set_style_text_font(s_status_lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(s_status_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* ── Right Panel: 5-Day Forecast ── */
    lv_obj_t *fore = lv_obj_create(s_scr);
    lv_obj_set_size(fore, right_w, body_h);
    lv_obj_set_pos(fore, pad * 2 + left_w, body_y);
    lv_obj_set_style_bg_color(fore, THEME_PANEL, 0);
    lv_obj_set_style_border_color(fore, THEME_PANEL_HI, 0);
    lv_obj_set_style_border_width(fore, 1, 0);
    lv_obj_set_style_radius(fore, 12, 0);
    lv_obj_set_style_pad_all(fore, compact ? 12 : 18, 0);
    lv_obj_clear_flag(fore, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ftitle = lv_label_create(fore);
    lv_label_set_text(ftitle, "5-DAY FORECAST");
    lv_obj_set_style_text_color(ftitle, THEME_ACCENT, 0);
    lv_obj_set_style_text_font(ftitle, compact ? &lv_font_montserrat_18 : &lv_font_montserrat_20, 0);
    lv_obj_align(ftitle, LV_ALIGN_TOP_LEFT, 0, 0);

    int f_in_w = right_w - (compact ? 24 : 36);
    int f_top = compact ? 30 : 38;
    int f_gap = compact ? 6 : 10;
    int f_avail = body_h - (compact ? 24 : 36) - f_top;
    int card_h = (f_avail - f_gap * (WX_FORECAST_DAYS - 1)) / WX_FORECAST_DAYS;
    if (card_h < 54) card_h = 54;

    for (int i = 0; i < WX_FORECAST_DAYS; i++) {
        lv_obj_t *fc = lv_obj_create(fore);
        lv_obj_set_size(fc, f_in_w, card_h);
        lv_obj_align(fc, LV_ALIGN_TOP_LEFT, 0, f_top + i * (card_h + f_gap));
        lv_obj_set_style_bg_color(fc, THEME_PANEL_HI, 0);
        lv_obj_set_style_border_color(fc, (i == 0) ? THEME_ACCENT : lv_color_hex(0x465258), 0);
        lv_obj_set_style_border_width(fc, 1, 0);
        lv_obj_set_style_radius(fc, 8, 0);
        lv_obj_set_style_pad_hor(fc, 12, 0);
        lv_obj_set_style_pad_ver(fc, compact ? 6 : 8, 0);
        lv_obj_clear_flag(fc, LV_OBJ_FLAG_SCROLLABLE);
        s_day_cards[i] = fc;

        s_day_hdr_lbl[i] = lv_label_create(fc);
        lv_label_set_text(s_day_hdr_lbl[i], "--");
        lv_obj_set_style_text_color(s_day_hdr_lbl[i], THEME_ACCENT, 0);
        lv_obj_set_style_text_font(s_day_hdr_lbl[i], compact ? &lv_font_montserrat_16 : &lv_font_montserrat_18, 0);
        lv_obj_align(s_day_hdr_lbl[i], LV_ALIGN_TOP_LEFT, 0, 0);

        s_day_temp_lbl[i] = lv_label_create(fc);
        lv_label_set_text(s_day_temp_lbl[i], "--");
        lv_obj_set_style_text_color(s_day_temp_lbl[i], THEME_TEXT, 0);
        lv_obj_set_style_text_font(s_day_temp_lbl[i], compact ? &lv_font_montserrat_16 : &lv_font_montserrat_18, 0);
        lv_obj_align(s_day_temp_lbl[i], LV_ALIGN_TOP_RIGHT, 0, 0);

        s_day_cond_lbl[i] = lv_label_create(fc);
        lv_label_set_text(s_day_cond_lbl[i], "");
        lv_obj_set_style_text_color(s_day_cond_lbl[i], THEME_TEXT_DIM, 0);
        lv_obj_set_style_text_font(s_day_cond_lbl[i], &lv_font_montserrat_14, 0);
        lv_obj_align(s_day_cond_lbl[i], LV_ALIGN_BOTTOM_LEFT, 0, 0);

        s_day_pop_lbl[i] = lv_label_create(fc);
        lv_label_set_text(s_day_pop_lbl[i], "");
        lv_obj_set_style_text_color(s_day_pop_lbl[i], lv_color_hex(0x7AD7FF), 0);
        lv_obj_set_style_text_font(s_day_pop_lbl[i], &lv_font_montserrat_14, 0);
        lv_obj_align(s_day_pop_lbl[i], LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    }

    /* Loading Spinner */
    s_spinner = lv_spinner_create(s_scr);
    lv_obj_set_size(s_spinner, 56, 56);
    lv_obj_center(s_spinner);
    lv_obj_set_style_arc_color(s_spinner, THEME_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_spinner, 5, LV_PART_INDICATOR);
    lv_obj_add_flag(s_spinner, LV_OBJ_FLAG_HIDDEN);
}

/* ── Input Polling (USB Keyboard + Gamepad) ─────────────────────────────── */

static void poll_inputs(void)
{
    papp_input_event_t ev;
    while (papp_input_poll_event(&ev)) {
        if (ev.type != PAPP_EV_KEY_DOWN) continue;
        if (ev.code == 0x29) { /* Escape */
            if (s_modal_bg) close_city_modal();
            else s_quit = true;
            continue;
        }
        if (ev.code == 0x28 || ev.code == 0x58) {
            if (s_modal_bg && s_city_ta) modal_save_cb(NULL);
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
    if (pressed & PAPP_BTN_X && !s_modal_bg) start_fetch();
    if (pressed & PAPP_BTN_Y && !s_modal_bg) toggle_speak();
    if (pressed & PAPP_BTN_B) {
        if (s_modal_bg) close_city_modal();
        else s_quit = true;
    }
}

/* ── Main Entry Point ───────────────────────────────────────────────────── */

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    s_fs = papp_fs();
    s_net = papp_net();
    s_clst = papp_clst();
    s_data_mu = papp_mutex_create(false);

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

    /* Software cursor arrow on top layer for USB mouse (Tessa-S31!) */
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

    /* Kick off automatic initial live weather fetch */
    start_fetch();

    uint32_t last_age_tick = tick_ms();
    while (!papp_exit_requested() && !s_quit) {
        poll_inputs();

        if (s_ui_dirty) {
            s_ui_dirty = false;
            update_ui();
        }
        if (s_tts_status_dirty) {
            char msg[96];
            papp_mutex_lock(s_data_mu);
            snprintf(msg, sizeof(msg), "%s", s_tts_status);
            s_tts_status_dirty = false;
            papp_mutex_unlock(s_data_mu);
            if (s_status_lbl && msg[0]) {
                lv_label_set_text(s_status_lbl, msg);
                lv_obj_set_style_text_color(s_status_lbl, THEME_ACCENT, 0);
            }
        }
        uint32_t now = tick_ms();
        if (now - last_age_tick >= 60000u) {
            last_age_tick = now;
            if (s_wx.state == WX_ST_OK && !s_tts_running) update_ui();
        }

        uint32_t wait = lv_timer_handler();
        papp_delay_ms(wait > 12 ? 12 : wait ? wait : 1);
    }

    s_tts_cancel = true;
    if (s_tts_thr) papp_thread_join(s_tts_thr, 2500, NULL);
    if (s_fetch_thr) papp_thread_join(s_fetch_thr, 2500, NULL);
    close_city_modal();
    lv_deinit();
    if (s_data_mu) papp_mutex_destroy(s_data_mu);
    papp_disp_surface_destroy(s_surface);
    return 0;
}
