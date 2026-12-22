#include "board_internal.h"

#include <string.h>

#include "esp_board_manager_includes.h"
#include "esp_log.h"
#include "s31_board_support.h"

static const char *TAG = "s31_board";
static bsp_info_t s_info = {
    .id = "waveshare_s31_43",
    .name = "Waveshare ESP32-S31 4.3\"",
    .caps = BSP_CAP_USB_HOST,
    .display_w = 800,
    .display_h = 480,
    .display_rot = 0,
};
static bool s_sd_mounted;

esp_err_t bsp_init(void)
{
    esp_err_t err = s31_board_support_prepare();
    return err == ESP_OK ? board_devices_init() : err;
}

void board_set_cap(uint32_t cap)
{
    s_info.caps |= cap;
}

const bsp_info_t *bsp_info(void)
{
    return &s_info;
}

esp_err_t bsp_sdcard_mount(const char *mount_point)
{
    if (!mount_point || strcmp(mount_point, "/sd") != 0) return ESP_ERR_INVALID_ARG;
    if (s_sd_mounted) return ESP_OK;

    esp_err_t err = esp_board_manager_init_device_by_name("fs_sdcard");
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(err));
        esp_err_t cleanup = esp_board_manager_deinit_device_by_name("sdcard_power_ctrl");
        if (cleanup != ESP_OK)
            ESP_LOGW(TAG, "SD power cleanup failed: %s", esp_err_to_name(cleanup));
        return err;
    }
    s_sd_mounted = true;
    board_set_cap(BSP_CAP_SDCARD);
    ESP_LOGI(TAG, "SD card mounted at /sd");
    return ESP_OK;
}

bool bsp_sdcard_mounted(void)
{
    return s_sd_mounted;
}

esp_err_t bsp_sdcard_unmount(void)
{
    if (!s_sd_mounted) return ESP_OK;
    esp_err_t err = esp_board_manager_deinit_device_by_name("fs_sdcard");
    s_sd_mounted = false;
    return err;
}
