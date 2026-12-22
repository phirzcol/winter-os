/*
 * BSP — Waveshare ESP32-P4-Pico (headless EPPP compute worker node).
 * No display, touch, audio, or onboard C6 radio: maximum free PSRAM (~30+ MB)
 * dedicated to lx_cluster RPC compute jobs over UART1 EPPP.
 */
#include "bsp.h"
#include "driver/gpio.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "waveshare_p4_pico";

#define BOARD_BOOT_BTN GPIO_NUM_35

static bsp_info_t s_info = {
    .id          = "waveshare_p4_pico",
    .name        = "Waveshare ESP32-P4-Pico (EPPP Node)",
    .caps        = BSP_CAP_USB_HOST,
    .display_w   = 0,
    .display_h   = 0,
    .display_rot = 0,
};
static bool s_boot_btn;

esp_err_t bsp_init(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);
    size_t psram_size = esp_psram_get_size();
    ESP_LOGI(TAG, "P4-Pico rev=%u.%u flash=%lu MiB PSRAM=%u MiB",
             chip.revision / 100, chip.revision % 100,
             (unsigned long)(flash_size >> 20), (unsigned)(psram_size >> 20));
    return ESP_OK;
}

const bsp_info_t *bsp_info(void) { return &s_info; }

esp_err_t bsp_display_init(void) { return ESP_ERR_NOT_SUPPORTED; }
int bsp_display_fb_count(void) { return 0; }
uint16_t *bsp_display_fb(int index) { (void)index; return NULL; }
esp_err_t bsp_display_show(int index) { (void)index; return ESP_ERR_NOT_SUPPORTED; }
int bsp_display_visible(void) { return 0; }
bool bsp_display_wait_vsync(uint32_t timeout_ms)
{
    vTaskDelay(pdMS_TO_TICKS(timeout_ms < 16 ? timeout_ms : 16));
    return false;
}
bool bsp_display_wait_flip(uint32_t timeout_ms) { (void)timeout_ms; return true; }
void bsp_display_backlight(int percent) { (void)percent; }
esp_err_t bsp_display_scanout(bool on) { (void)on; return ESP_ERR_NOT_SUPPORTED; }

esp_err_t bsp_touch_init(void) { return ESP_ERR_NOT_FOUND; }
int bsp_touch_read(bsp_touch_point_t *pts, int max) { (void)pts; (void)max; return 0; }
bool bsp_touch_describe(char *buf, size_t len) { (void)buf; (void)len; return false; }

esp_err_t bsp_audio_init(void) { return ESP_ERR_NOT_SUPPORTED; }
int bsp_audio_rate(void) { return 48000; }
size_t bsp_audio_write(const int16_t *stereo, size_t frames, uint32_t timeout_ms)
{
    (void)stereo; (void)frames; (void)timeout_ms;
    return 0;
}
void bsp_audio_volume(int percent) { (void)percent; }
void bsp_audio_mute(bool mute) { (void)mute; }

esp_err_t bsp_sdcard_mount(const char *mount_point) { (void)mount_point; return ESP_ERR_NOT_FOUND; }
bool bsp_sdcard_mounted(void) { return false; }
esp_err_t bsp_sdcard_unmount(void) { return ESP_OK; }

esp_err_t bsp_buttons_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BOARD_BOOT_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&cfg) == ESP_OK) {
        s_boot_btn = true;
        s_info.caps |= BSP_CAP_GPIO_PAD;
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}
uint32_t bsp_buttons_read(void) { return s_boot_btn && gpio_get_level(BOARD_BOOT_BTN) == 0 ? BSP_BTN_HOME : 0; }
int bsp_analog_read(int ch) { (void)ch; return -1; }
esp_err_t bsp_rtc_init(void) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t bsp_rtc_get(int64_t *utc) { (void)utc; return ESP_ERR_NOT_SUPPORTED; }
esp_err_t bsp_rtc_set(int64_t utc) { (void)utc; return ESP_ERR_NOT_SUPPORTED; }
int bsp_battery_mv(void) { return -1; }
