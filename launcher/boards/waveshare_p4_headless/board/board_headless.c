/*
 * Headless display & touch stubs — Waveshare ESP32-P4 Headless Node.
 * Avoids MIPI-DSI, LDO3, LEDC backlight, and GT911 touch initialization so
 * zero PSRAM is consumed by framebuffers and the launcher runs cleanly headless.
 */
#include "board_internal.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "waveshare_headless";

esp_err_t bsp_display_init(void)
{
    ESP_LOGI(TAG, "Headless board: display disabled");
    return ESP_ERR_NOT_SUPPORTED;
}

int bsp_display_fb_count(void) { return 0; }
uint16_t *bsp_display_fb(int index) { (void)index; return NULL; }
esp_err_t bsp_display_show(int index) { (void)index; return ESP_ERR_NOT_SUPPORTED; }
int bsp_display_visible(void) { return 0; }

bool bsp_display_wait_vsync(uint32_t timeout_ms)
{
    vTaskDelay(pdMS_TO_TICKS(timeout_ms < 16 ? timeout_ms : 16));
    return false;
}

bool bsp_display_wait_flip(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return true;
}

void bsp_display_backlight(int percent) { (void)percent; }
esp_err_t bsp_display_scanout(bool on) { (void)on; return ESP_ERR_NOT_SUPPORTED; }

esp_err_t bsp_touch_init(void) { return ESP_ERR_NOT_FOUND; }
int bsp_touch_read(bsp_touch_point_t *pts, int max) { (void)pts; (void)max; return 0; }
bool bsp_touch_describe(char *buf, size_t len) { (void)buf; (void)len; return false; }
