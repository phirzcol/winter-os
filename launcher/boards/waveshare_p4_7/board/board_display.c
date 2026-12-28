/*
 * BSP display — Waveshare ESP32-P4-WIFI6-Touch-LCD-7 (hardware-verified EK79007 1024x600).
 * MIPI-DSI 2 lanes @ 1000 Mbps, double-buffered RGB565 framebuffers.
 * Backlight: GPIO 32, inverted 20 kHz 10-bit LEDC PWM. Reset: GPIO 33.
 */
#include "board_internal.h"
#include <string.h>
#include "esp_check.h"
#include "esp_cache.h"
#include "esp_idf_version.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_ek79007.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_timer.h"

static const char *TAG = "waveshare7_disp";
#define NUM_FBS 2

static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_dsi_bus_handle_t s_bus;
static esp_ldo_channel_handle_t s_ldo;
static uint16_t *s_fbs[NUM_FBS];
static SemaphoreHandle_t DRAM_ATTR s_vsync;
static portMUX_TYPE DRAM_ATTR s_flip_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t DRAM_ATTR s_refresh;
static uint32_t s_flip_after;
static int s_visible;
static int s_brightness = 100;
static bool s_pending, s_backlight_ready, s_scanout_on = true;

static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t panel,
                                      esp_lcd_dpi_panel_event_data_t *event, void *ctx)
{
    (void)panel; (void)event; (void)ctx;
    portENTER_CRITICAL_ISR(&s_flip_lock);
    s_refresh++;
    portEXIT_CRITICAL_ISR(&s_flip_lock);
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &woken);
    return woken == pdTRUE;
}

static void display_cleanup(void)
{
    if (s_panel) { esp_lcd_panel_del(s_panel); s_panel = NULL; }
    if (s_io)    { esp_lcd_panel_io_del(s_io); s_io = NULL; }
    if (s_bus)   { esp_lcd_del_dsi_bus(s_bus); s_bus = NULL; }
    if (s_ldo)   { esp_ldo_release_channel(s_ldo); s_ldo = NULL; }
    if (s_vsync) { vSemaphoreDelete(s_vsync); s_vsync = NULL; }
    memset(s_fbs, 0, sizeof(s_fbs));
    s_pending = false;
}

esp_err_t bsp_display_init(void)
{
    if (s_panel) return ESP_OK;
    esp_err_t ret;

    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_channel_config_t channel = {
        .gpio_num = BOARD_LCD_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
        .flags.output_invert = 1,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "backlight channel");
    s_backlight_ready = true;

    s_vsync = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_vsync, ESP_ERR_NO_MEM, TAG, "vsync semaphore");

    esp_ldo_channel_config_t power = {
        .chan_id = BOARD_DSI_LDO, .voltage_mv = BOARD_DSI_LDO_MV,
    };
    ESP_GOTO_ON_ERROR(esp_ldo_acquire_channel(&power, &s_ldo), fail, TAG, "DSI LDO");

    esp_lcd_dsi_bus_config_t bus = {
        .bus_id = 0,
        .num_data_lanes = 2,
        .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,
        .lane_bit_rate_mbps = 1000,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_dsi_bus(&bus, &s_bus), fail, TAG, "DSI bus");

    esp_lcd_dbi_io_config_t io = {
        .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_dbi(s_bus, &io, &s_io), fail, TAG, "panel IO");

#if defined(EK79007_1024_600_PANEL_60HZ_CONFIG_CF)
    esp_lcd_dpi_panel_config_t dpi =
        EK79007_1024_600_PANEL_60HZ_CONFIG_CF(LCD_COLOR_FMT_RGB565);
#elif ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
    esp_lcd_dpi_panel_config_t dpi = {
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = 52,
        .virtual_channel = 0,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = NUM_FBS,
        .video_timing = {
            .h_size = 1024,
            .v_size = 600,
            .hsync_back_porch = 160,
            .hsync_pulse_width = 70,
            .hsync_front_porch = 160,
            .vsync_back_porch = 23,
            .vsync_pulse_width = 10,
            .vsync_front_porch = 12,
        },
    };
#else
    esp_lcd_dpi_panel_config_t dpi =
        EK79007_1024_600_PANEL_60HZ_CONFIG(LCD_COLOR_PIXEL_FORMAT_RGB565);
#endif
    dpi.num_fbs = NUM_FBS;

    ek79007_vendor_config_t vendor = {
        .mipi_config = { .dsi_bus = s_bus, .dpi_config = &dpi },
    };
    esp_lcd_panel_dev_config_t panel = {
        .bits_per_pixel = 16,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .reset_gpio_num = BOARD_LCD_RESET,
        .vendor_config = &vendor,
    };
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_ek79007(s_io, &panel, &s_panel), fail, TAG, "EK79007");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(s_panel), fail, TAG, "panel reset");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(s_panel), fail, TAG, "panel init");

    void *fb0 = NULL, *fb1 = NULL;
    ESP_GOTO_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(s_panel, NUM_FBS, &fb0, &fb1), fail, TAG, "framebuffers");
    s_fbs[0] = fb0;
    s_fbs[1] = fb1;

    esp_lcd_dpi_panel_event_callbacks_t callbacks = { .on_frame_buf_complete = on_refresh_done };
    ESP_GOTO_ON_ERROR(esp_lcd_dpi_panel_register_event_callbacks(s_panel, &callbacks, NULL), fail, TAG, "vsync callback");

    size_t bytes = BOARD_LCD_H_RES * BOARD_LCD_V_RES * sizeof(uint16_t);
    for (int i = 0; i < NUM_FBS; i++) {
        memset(s_fbs[i], 0, bytes);
        ESP_GOTO_ON_ERROR(esp_cache_msync(s_fbs[i], bytes,
                                          ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED),
                          fail, TAG, "frame cache");
    }
    ESP_GOTO_ON_ERROR(bsp_display_show(0), fail, TAG, "initial frame");
    bsp_display_backlight(100);
    board_set_cap(BSP_CAP_DISPLAY);
    ESP_LOGI(TAG, "EK79007 1024x600 RGB565, %d panel buffers", NUM_FBS);
    return ESP_OK;
fail:
    display_cleanup();
    return ret;
}

int bsp_display_fb_count(void) { return s_panel ? NUM_FBS : 0; }

uint16_t *bsp_display_fb(int index)
{
    return (s_panel && index >= 0 && index < NUM_FBS) ? s_fbs[index] : NULL;
}

esp_err_t bsp_display_show(int index)
{
    ESP_RETURN_ON_FALSE(s_panel && index >= 0 && index < NUM_FBS,
                        ESP_ERR_INVALID_ARG, TAG, "invalid panel buffer");
    /* Note: esp_lcd_panel_draw_bitmap() already performs the exact C2M cache sync on s_fbs[index]
     * right before latching cur_fb_index — skip duplicate 1.23 MB PSRAM flush! */
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, 0, 0,
                                              BOARD_LCD_H_RES, BOARD_LCD_V_RES, s_fbs[index]);
    if (err != ESP_OK) { ESP_LOGE(TAG, "panel flip: %s", esp_err_to_name(err)); return err; }
    portENTER_CRITICAL(&s_flip_lock);
    /* esp_lcd_panel_draw_bitmap() already latched dpi_panel->cur_fb_index = index before
     * returning, and portENTER_CRITICAL provides a full memory fence. The very next
     * on_frame_buf_complete ISR (mipi_dsi_dma_trans_done_cb) is therefore guaranteed to
     * have switched DW-GDMA onto s_fbs[index], completely retiring the previous buffer. */
    s_flip_after = s_refresh;
    s_pending = true;
    s_visible = index;
    portEXIT_CRITICAL(&s_flip_lock);
    return ESP_OK;
}

bool bsp_display_wait_flip(uint32_t timeout_ms)
{
    if (!s_scanout_on) return true;
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (;;) {
        portENTER_CRITICAL(&s_flip_lock);
        bool done = !s_pending || (uint32_t)(s_refresh - s_flip_after) >= 1;
        if (done) s_pending = false;
        portEXIT_CRITICAL(&s_flip_lock);
        if (done) return true;
        int64_t left = deadline - esp_timer_get_time();
        if (left <= 0) return false;
        TickType_t ticks = pdMS_TO_TICKS((left + 999) / 1000);
        if (xSemaphoreTake(s_vsync, ticks ? ticks : 1) != pdTRUE) return false;
    }
}

int bsp_display_visible(void) { return s_visible; }

bool bsp_display_wait_vsync(uint32_t timeout_ms)
{
    if (!s_scanout_on) { vTaskDelay(pdMS_TO_TICKS(16)); return true; }
    if (!s_vsync) return false;
    xSemaphoreTake(s_vsync, 0);
    return xSemaphoreTake(s_vsync, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void bsp_display_backlight(int percent)
{
    if (!s_backlight_ready) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_brightness = percent;
    esp_err_t err = ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * percent / 100);
    if (err == ESP_OK) err = ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    if (err != ESP_OK) ESP_LOGE(TAG, "backlight: %s", esp_err_to_name(err));
}

esp_err_t bsp_display_scanout(bool on)
{
    if (!s_panel) return ESP_ERR_INVALID_STATE;
    if (on == s_scanout_on) return ESP_OK;
    if (!on) {
        int saved = s_brightness;
        bsp_display_backlight(0);
        s_brightness = saved;
        esp_err_t err = esp_lcd_panel_disp_on_off(s_panel, false);
        if (err == ESP_OK) s_scanout_on = false;
        return err;
    }
    esp_err_t err = esp_lcd_panel_disp_on_off(s_panel, true);
    if (err == ESP_OK) {
        s_scanout_on = true;
        bsp_display_backlight(s_brightness);
    }
    return err;
}
