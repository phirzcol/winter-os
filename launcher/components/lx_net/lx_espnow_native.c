/* Native ESP-NOW backend for the ESPN service on ESP32-S31. */
#include "lx_espnow.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define EVENT_SLOTS 32
#define SENT_SLOTS 32

typedef struct {
    size_t len;
    uint32_t generation;
    uint8_t bytes[15 + LXEN_MAX_DATA];
} native_event_t;

static const char *TAG = "lx_espnow_native";
static const uint8_t s_broadcast[6] = { 255, 255, 255, 255, 255, 255 };
static lx_espnow_event_cb_t s_cb;
static QueueHandle_t s_free, s_events;
static SemaphoreHandle_t s_dispatch_lock, s_send_slot;
static native_event_t *s_storage;
static bool s_ready, s_on;
static portMUX_TYPE s_spin = portMUX_INITIALIZER_UNLOCKED;
static bool s_accept_events;
static uint32_t s_generation;
static uint16_t s_ids[SENT_SLOTS];
static unsigned s_id_head, s_id_count;
static uint32_t s_dropped;

void lx_espnow_set_event_cb(lx_espnow_event_cb_t cb) { s_cb = cb; }
int lx_espnow_ext_version(void) { return 0; }

static void events_task(void *arg)
{
    (void)arg;
    native_event_t *event;
    for (;;) {
        xQueueReceive(s_events, &event, portMAX_DELAY);
        xSemaphoreTake(s_dispatch_lock, portMAX_DELAY);
        portENTER_CRITICAL(&s_spin);
        bool valid = s_accept_events && event->generation == s_generation;
        portEXIT_CRITICAL(&s_spin);
        if (valid && s_cb) s_cb(event->bytes, event->len);
        xSemaphoreGive(s_dispatch_lock);
        xQueueSend(s_free, &event, portMAX_DELAY);
    }
}

static esp_err_t setup(void)
{
    if (s_ready) return ESP_OK;
    if (!s_free) s_free = xQueueCreate(EVENT_SLOTS, sizeof(native_event_t *));
    if (!s_events) s_events = xQueueCreate(EVENT_SLOTS, sizeof(native_event_t *));
    if (!s_dispatch_lock) s_dispatch_lock = xSemaphoreCreateMutex();
    if (!s_send_slot) {
        s_send_slot = xSemaphoreCreateBinary();
        if (s_send_slot) xSemaphoreGive(s_send_slot);
    }
    if (!s_storage) s_storage = heap_caps_calloc(EVENT_SLOTS, sizeof(*s_storage), MALLOC_CAP_SPIRAM);
    if (!s_free || !s_events || !s_dispatch_lock || !s_send_slot || !s_storage) return ESP_ERR_NO_MEM;
    if (xTaskCreate(events_task, "lx_espnow_rx", 4096, NULL, 5, NULL) != pdPASS)
        return ESP_ERR_NO_MEM;
    for (int i = 0; i < EVENT_SLOTS; ++i) {
        native_event_t *event = &s_storage[i];
        xQueueSend(s_free, &event, 0);
    }
    s_ready = true;
    return ESP_OK;
}

static void queue_event(const uint8_t *header, size_t header_len, const uint8_t *data, size_t len)
{
    portENTER_CRITICAL(&s_spin);
    bool accept = s_accept_events;
    uint32_t generation = s_generation;
    portEXIT_CRITICAL(&s_spin);
    if (!accept) return;
    native_event_t *event;
    if (xQueueReceive(s_free, &event, 0) != pdTRUE) {
        portENTER_CRITICAL(&s_spin);
        ++s_dropped;
        portEXIT_CRITICAL(&s_spin);
        return;
    }
    event->len = header_len + len;
    event->generation = generation;
    memcpy(event->bytes, header, header_len);
    if (len) memcpy(event->bytes + header_len, data, len);
    if (xQueueSend(s_events, &event, 0) != pdTRUE) {
        xQueueSend(s_free, &event, 0);
        portENTER_CRITICAL(&s_spin);
        ++s_dropped;
        portEXIT_CRITICAL(&s_spin);
    }
}

static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (!info || !info->src_addr || !data || len <= 0 || len > LXEN_MAX_DATA) return;
    uint8_t h[15] = { LXEN_EV_RECV };
    memcpy(h + 1, info->src_addr, 6);
    memcpy(h + 7, info->des_addr ? info->des_addr : s_broadcast, 6);
    if (info->rx_ctrl) {
        h[13] = (uint8_t)info->rx_ctrl->rssi;
        h[14] = info->rx_ctrl->channel;
    }
    queue_event(h, sizeof(h), data, (size_t)len);
}

static void on_sent(const esp_now_send_info_t *info, esp_now_send_status_t status)
{
    uint16_t id;
    portENTER_CRITICAL(&s_spin);
    if (!s_id_count) {
        bool accept = s_accept_events;
        portEXIT_CRITICAL(&s_spin);
        if (accept) ESP_LOGW(TAG, "Unexpected ESP-NOW send callback");
        return;
    }
    id = s_ids[s_id_head];
    s_id_head = (s_id_head + 1) % SENT_SLOTS;
    --s_id_count;
    portEXIT_CRITICAL(&s_spin);
    uint8_t h[10] = { LXEN_EV_SENT, (uint8_t)id, (uint8_t)(id >> 8) };
    if (info && info->des_addr) memcpy(h + 3, info->des_addr, 6);
    h[9] = status == ESP_NOW_SEND_SUCCESS ? LXEN_SENT_OK : LXEN_SENT_NO_ACK;
    queue_event(h, sizeof(h), NULL, 0);
    xSemaphoreGive(s_send_slot);
}

static esp_err_t channel_now(uint8_t *channel)
{
    wifi_second_chan_t second;
    return esp_wifi_get_channel(channel, &second);
}

static esp_err_t add_peer(const uint8_t *mac, uint8_t channel, bool encrypt, const uint8_t *lmk)
{
    esp_now_peer_info_t peer = { .channel = channel, .ifidx = WIFI_IF_STA, .encrypt = encrypt };
    memcpy(peer.peer_addr, mac, 6);
    if (encrypt) memcpy(peer.lmk, lmk, ESP_NOW_KEY_LEN);
    esp_err_t err = esp_now_add_peer(&peer);
    if (err == ESP_ERR_ESPNOW_EXIST) err = esp_now_mod_peer(&peer);
    return err;
}

static esp_err_t set_rate(const uint8_t *mac, uint8_t rate)
{
    static const struct { wifi_phy_mode_t mode; wifi_phy_rate_t rate; } map[LXEN_RATE_COUNT] = {
        { WIFI_PHY_MODE_11B, WIFI_PHY_RATE_1M_L }, { WIFI_PHY_MODE_11B, WIFI_PHY_RATE_2M_L },
        { WIFI_PHY_MODE_11G, WIFI_PHY_RATE_6M }, { WIFI_PHY_MODE_11G, WIFI_PHY_RATE_12M },
        { WIFI_PHY_MODE_11G, WIFI_PHY_RATE_24M }, { WIFI_PHY_MODE_11G, WIFI_PHY_RATE_54M },
    };
    if (rate >= LXEN_RATE_COUNT) return ESP_ERR_INVALID_ARG;
    esp_now_rate_config_t config = { .phymode = map[rate].mode, .rate = map[rate].rate };
    return esp_now_set_peer_rate_config(mac, &config);
}

esp_err_t lx_espnow_probe(uint8_t hello[12])
{
    esp_err_t err = setup();
    if (err != ESP_OK) return err;
    uint8_t result[12] = { LXEN_EXT_VERSION, 2, (uint8_t)LXEN_MAX_DATA, (uint8_t)(LXEN_MAX_DATA >> 8) };
    uint32_t version;
    err = esp_now_get_version(&version);
    if (err != ESP_OK) return err;
    result[1] = (uint8_t)version;
    err = esp_wifi_get_mac(WIFI_IF_STA, result + 4);
    if (err != ESP_OK) return err;
    err = channel_now(result + 10);
    if (err != ESP_OK) return err;
    result[11] = s_on;
    if (hello) memcpy(hello, result, sizeof(result));
    return ESP_OK;
}

esp_err_t lx_espnow_cmd(uint8_t cmd, const void *args, size_t n, uint8_t *reply, size_t *rlen, uint32_t timeout_ms)
{
    (void)timeout_ms;
    const uint8_t *a = args;
    esp_err_t err = setup();
    if (err != ESP_OK) return err;
    if (n && !a) return ESP_ERR_INVALID_ARG;
    uint8_t out[12];
    size_t out_len = 0;
    switch (cmd) {
    case LXEN_CMD_HELLO:
        err = lx_espnow_probe(out);
        out_len = sizeof(out);
        break;
    case LXEN_CMD_START:
        if (n < 1) return ESP_ERR_INVALID_ARG;
        if (a[0]) {
            err = esp_wifi_set_channel(a[0], WIFI_SECOND_CHAN_NONE);
            if (err != ESP_OK) ESP_LOGW(TAG, "channel %u: %s", a[0], esp_err_to_name(err));
        }
        err = channel_now(out);
        if (err != ESP_OK) break;
        if (!s_on) {
            err = esp_now_init();
            if (err != ESP_OK) break;
            err = esp_now_register_recv_cb(on_recv);
            if (err == ESP_OK) err = esp_now_register_send_cb(on_sent);
            if (err == ESP_OK) err = add_peer(s_broadcast, 0, false, NULL);
            if (err != ESP_OK) {
                esp_err_t cleanup = esp_now_deinit();
                if (cleanup != ESP_OK) ESP_LOGE(TAG, "ESP-NOW cleanup: %s", esp_err_to_name(cleanup));
                break;
            }
            s_on = true;
            portENTER_CRITICAL(&s_spin);
            s_accept_events = true;
            portEXIT_CRITICAL(&s_spin);
        }
        out_len = 1;
        break;
    case LXEN_CMD_STOP:
        if (!s_on) break;
        xSemaphoreTake(s_dispatch_lock, portMAX_DELAY);
        portENTER_CRITICAL(&s_spin);
        s_accept_events = false;
        ++s_generation;
        portEXIT_CRITICAL(&s_spin);
        xSemaphoreGive(s_dispatch_lock);
        err = esp_now_deinit();
        if (err == ESP_OK) {
            s_on = false;
            portENTER_CRITICAL(&s_spin);
            s_id_head = s_id_count = 0;
            uint32_t dropped = s_dropped;
            s_dropped = 0;
            portEXIT_CRITICAL(&s_spin);
            xSemaphoreGive(s_send_slot);
            if (dropped) ESP_LOGW(TAG, "Dropped %lu ESP-NOW events", (unsigned long)dropped);
        } else {
            portENTER_CRITICAL(&s_spin);
            s_accept_events = true;
            portEXIT_CRITICAL(&s_spin);
        }
        break;
    case LXEN_CMD_PEER_ADD:
        if (n < 24) return ESP_ERR_INVALID_ARG;
        err = add_peer(a, a[6], a[7] != 0, a + 8);
        if (err == ESP_OK && n >= 25 && a[24]) err = set_rate(a, a[24]);
        break;
    case LXEN_CMD_PEER_DEL:
        if (n < 6) return ESP_ERR_INVALID_ARG;
        err = esp_now_del_peer(a);
        break;
    case LXEN_CMD_CHANNEL:
        if (n < 1) return ESP_ERR_INVALID_ARG;
        err = esp_wifi_set_channel(a[0], WIFI_SECOND_CHAN_NONE);
        if (err == ESP_OK) err = channel_now(out);
        out_len = 1;
        break;
    case LXEN_CMD_PMK:
        if (n < ESP_NOW_KEY_LEN) return ESP_ERR_INVALID_ARG;
        err = esp_now_set_pmk(a);
        break;
    case LXEN_CMD_RATE:
        if (n < 7) return ESP_ERR_INVALID_ARG;
        err = set_rate(a, a[6]);
        break;
    default:
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (err == ESP_OK && reply && rlen) {
        if (*rlen > out_len) *rlen = out_len;
        memcpy(reply, out, *rlen);
    }
    return err;
}

esp_err_t lx_espnow_send(uint16_t id, const uint8_t mac[6], const void *data, size_t len)
{
    if (!mac || !data || !len || len > LXEN_MAX_DATA) return ESP_ERR_INVALID_ARG;
    if (!s_on) return ESP_ERR_ESPNOW_NOT_INIT;
    /* IDF does not guarantee callback order for multiple sends in flight. */
    if (xSemaphoreTake(s_send_slot, pdMS_TO_TICKS(50)) != pdTRUE) return ESP_ERR_TIMEOUT;
    portENTER_CRITICAL(&s_spin);
    if (s_id_count == SENT_SLOTS) {
        portEXIT_CRITICAL(&s_spin);
        xSemaphoreGive(s_send_slot);
        return ESP_ERR_NO_MEM;
    }
    s_ids[(s_id_head + s_id_count) % SENT_SLOTS] = id;
    ++s_id_count;
    portEXIT_CRITICAL(&s_spin);
    esp_err_t err = esp_now_send(mac, data, len);
    if (err != ESP_OK) {
        portENTER_CRITICAL(&s_spin);
        --s_id_count;
        portEXIT_CRITICAL(&s_spin);
        xSemaphoreGive(s_send_slot);
    }
    return err;
}
