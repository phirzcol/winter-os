#include "board_internal.h"

#include <string.h>

#include "driver/ledc.h"
#include "esp_board_manager_includes.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "s31_display";
static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_fb[2];
static periph_ledc_handle_t *s_backlight;
static periph_ledc_config_t *s_backlight_config;
static SemaphoreHandle_t s_vsync, s_flip;
static portMUX_TYPE s_flip_lock = portMUX_INITIALIZER_UNLOCKED;
static int s_visible, s_next;
static bool s_pending, s_complete;

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t panel,
                               const esp_lcd_rgb_panel_event_data_t *event, void *ctx)
{
    (void)panel;
    (void)event;
    (void)ctx;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &woken);
    return woken == pdTRUE;
}

static bool IRAM_ATTR on_frame_complete(esp_lcd_panel_handle_t panel,
                                        const esp_lcd_rgb_panel_event_data_t *event, void *ctx)
{
    (void)panel;
    (void)event;
    (void)ctx;
    BaseType_t woken = pdFALSE;
    portENTER_CRITICAL_ISR(&s_flip_lock);
    if (s_pending && !s_complete) {
        s_complete = true;
        xSemaphoreGiveFromISR(s_flip, &woken);
    }
    portEXIT_CRITICAL_ISR(&s_flip_lock);
    return woken == pdTRUE;
}

esp_err_t bsp_display_init(void)
{
    if (s_panel) return ESP_OK;
    dev_display_lcd_handles_t *lcd = NULL;
    esp_err_t err = esp_board_manager_init_device_by_name("display_lcd");
    if (err != ESP_OK) return err;
    err = esp_board_manager_get_device_handle("display_lcd", (void **)&lcd);
    if (err != ESP_OK || !lcd || !lcd->panel_handle) {
        if (err == ESP_OK) err = ESP_ERR_INVALID_STATE;
        goto fail_display;
    }
    s_vsync = xSemaphoreCreateBinary();
    s_flip = xSemaphoreCreateBinary();
    if (!s_vsync || !s_flip) {
        err = ESP_ERR_NO_MEM;
        goto fail_display;
    }
    err = esp_lcd_rgb_panel_get_frame_buffer(lcd->panel_handle, 2,
                                              (void **)&s_fb[0], (void **)&s_fb[1]);
    if (err != ESP_OK) goto fail_display;
    memset(s_fb[0], 0, 800 * 480 * sizeof(uint16_t));
    memset(s_fb[1], 0, 800 * 480 * sizeof(uint16_t));
    esp_lcd_rgb_panel_event_callbacks_t callbacks = {
        .on_vsync = on_vsync,
        .on_frame_buf_complete = on_frame_complete,
    };
    err = esp_lcd_rgb_panel_register_event_callbacks(lcd->panel_handle, &callbacks, NULL);
    if (err != ESP_OK) goto fail_display;
    err = esp_board_manager_init_device_by_name("lcd_brightness");
    if (err != ESP_OK) goto fail_display;
    err = esp_board_manager_get_device_handle("lcd_brightness", (void **)&s_backlight);
    if (err == ESP_OK)
        err = esp_board_periph_get_config("ledc_backlight", (void **)&s_backlight_config);
    if (err != ESP_OK || !s_backlight || !s_backlight_config) {
        if (err == ESP_OK) err = ESP_ERR_INVALID_STATE;
        esp_board_manager_deinit_device_by_name("lcd_brightness");
        goto fail_display;
    }
    s_panel = lcd->panel_handle;
    err = bsp_display_show(0);
    if (err != ESP_OK) {
        s_panel = NULL;
        esp_board_manager_deinit_device_by_name("lcd_brightness");
        goto fail_display;
    }
    bsp_display_backlight(100);
    board_set_cap(BSP_CAP_DISPLAY);
    return ESP_OK;

fail_display:
    ESP_LOGE(TAG, "Display init failed: %s", esp_err_to_name(err));
    if (lcd && lcd->panel_handle) {
        esp_lcd_rgb_panel_event_callbacks_t callbacks = {0};
        esp_lcd_rgb_panel_register_event_callbacks(lcd->panel_handle, &callbacks, NULL);
    }
    if (s_flip) vSemaphoreDelete(s_flip);
    if (s_vsync) vSemaphoreDelete(s_vsync);
    s_flip = s_vsync = NULL;
    s_fb[0] = s_fb[1] = NULL;
    esp_board_manager_deinit_device_by_name("display_lcd");
    return err;
}

int bsp_display_fb_count(void) { return s_panel ? 2 : 0; }
uint16_t *bsp_display_fb(int index) { return s_panel && index >= 0 && index < 2 ? s_fb[index] : NULL; }
int bsp_display_visible(void)
{
    portENTER_CRITICAL(&s_flip_lock);
    int visible = s_visible;
    portEXIT_CRITICAL(&s_flip_lock);
    return visible;
}

esp_err_t bsp_display_show(int index)
{
    if (!s_panel || index < 0 || index >= 2) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_flip_lock);
    if (s_pending) {
        portEXIT_CRITICAL(&s_flip_lock);
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_flip, 0);
    s_next = index;
    s_complete = false;
    s_pending = true;  /* Arm before submitting: completion can precede draw_bitmap's return. */
    portEXIT_CRITICAL(&s_flip_lock);
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, 0, 0, 800, 480, s_fb[index]);
    if (err != ESP_OK) {
        portENTER_CRITICAL(&s_flip_lock);
        s_pending = s_complete = false;
        portEXIT_CRITICAL(&s_flip_lock);
    }
    return err;
}

bool bsp_display_wait_flip(uint32_t timeout_ms)
{
    portENTER_CRITICAL(&s_flip_lock);
    bool pending = s_pending;
    portEXIT_CRITICAL(&s_flip_lock);
    if (!pending) return true;
    if (xSemaphoreTake(s_flip, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) return false;
    portENTER_CRITICAL(&s_flip_lock);
    s_visible = s_next;
    s_pending = false;
    portEXIT_CRITICAL(&s_flip_lock);
    return true;
}

bool bsp_display_wait_vsync(uint32_t timeout_ms)
{
    if (!s_vsync) return false;
    xSemaphoreTake(s_vsync, 0);
    return xSemaphoreTake(s_vsync, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void bsp_display_backlight(int percent)
{
    if (!s_backlight || !s_backlight_config) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    uint32_t max = (1u << s_backlight_config->duty_resolution) - 1;
    esp_err_t err = ledc_set_duty(s_backlight->speed_mode, s_backlight->channel, percent * max / 100);
    if (err == ESP_OK) err = ledc_update_duty(s_backlight->speed_mode, s_backlight->channel);
    if (err != ESP_OK) ESP_LOGE(TAG, "Backlight: %s", esp_err_to_name(err));
}

esp_err_t bsp_display_scanout(bool on)
{
    (void)on;
    return ESP_ERR_NOT_SUPPORTED;
}
