/*
 * BSP touch — Waveshare ESP32-P4-WIFI6-Touch-LCD-7 (GT911 on shared I2C0, mirrored XY).
 */
#include "board_internal.h"
#include <stdio.h>
#include <string.h>
#include "esp_check.h"

static const char *TAG = "waveshare7_touch";
static i2c_master_dev_handle_t s_touch;
static bsp_touch_point_t s_points[BSP_TOUCH_MAX_POINTS];
static int s_count;
static uint16_t s_raw_width, s_raw_height;
static uint8_t s_cfg_ver;

static uint16_t touch_coordinate(uint16_t raw, uint16_t raw_extent, uint16_t pixel_extent)
{
    uint32_t scaled = (uint32_t)raw * pixel_extent / raw_extent;
    if (scaled >= pixel_extent) scaled = pixel_extent - 1;
    return (uint16_t)(pixel_extent - 1 - scaled);
}

static esp_err_t read_reg(uint16_t reg, uint8_t *data, size_t size)
{
    uint8_t addr[] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF) };
    return i2c_master_transmit_receive(s_touch, addr, sizeof(addr), data, size, 50);
}

esp_err_t bsp_touch_init(void)
{
    if (s_touch) return ESP_OK;
    ESP_RETURN_ON_FALSE(board_i2c_bus(), ESP_ERR_INVALID_STATE, TAG, "I2C not initialized");
    const uint8_t addresses[] = { 0x5d, 0x14 };
    for (unsigned i = 0; i < sizeof(addresses); i++) {
        esp_err_t err = i2c_master_probe(board_i2c_bus(), addresses[i], 50);
        if (err != ESP_OK) continue;
        i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addresses[i],
            .scl_speed_hz = 400000,
        };
        ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c_bus(), &cfg, &s_touch), TAG, "touch device");
        uint8_t pid[4];
        err = read_reg(0x8140, pid, sizeof(pid));
        bool identified = (err == ESP_OK && memcmp(pid, "911", 3) == 0);
        uint8_t range[5];
        if (identified) {
            err = read_reg(0x8047, range, sizeof(range));
            if (err == ESP_OK) {
                s_cfg_ver = range[0];
                s_raw_width = (uint16_t)(range[1] | ((uint16_t)range[2] << 8));
                s_raw_height = (uint16_t)(range[3] | ((uint16_t)range[4] << 8));
            }
        }
        if (identified && err == ESP_OK && s_raw_width && s_raw_height) {
            board_set_cap(BSP_CAP_TOUCH);
            ESP_LOGI(TAG, "GT911 at 0x%02x, range %ux%u (cfg v%u)",
                     addresses[i], s_raw_width, s_raw_height, s_cfg_ver);
            return ESP_OK;
        }
        ESP_LOGE(TAG, "GT911 identity/read failed at 0x%02x: %s", addresses[i], esp_err_to_name(err));
        ESP_RETURN_ON_ERROR(i2c_master_bus_rm_device(s_touch), TAG, "touch cleanup");
        s_touch = NULL;
    }
    ESP_LOGE(TAG, "GT911 not found");
    return ESP_ERR_NOT_FOUND;
}

bool bsp_touch_describe(char *buf, size_t len)
{
    if (!s_touch || !buf || len == 0) return false;
    snprintf(buf, len, "GT911 %ux%u, config v%u", s_raw_width, s_raw_height, s_cfg_ver);
    return true;
}

int bsp_touch_read(bsp_touch_point_t *points, int max)
{
    ESP_RETURN_ON_FALSE(s_touch && points && max > 0, -1, TAG, "invalid touch read");
    uint8_t status;
    esp_err_t status_err = read_reg(0x814e, &status, 1);
    if (status_err != ESP_OK) {
        ESP_LOGE(TAG, "touch status: %s", esp_err_to_name(status_err));
        return -1;
    }
    if (status & 0x80) {
        unsigned count = status & 15;
        uint8_t raw[BSP_TOUCH_MAX_POINTS * 8];
        if (count > BSP_TOUCH_MAX_POINTS) {
            ESP_LOGE(TAG, "invalid GT911 point count %u", count);
            return -1;
        }
        if (count) {
            esp_err_t err = read_reg(0x814f, raw, count * 8);
            if (err != ESP_OK) { ESP_LOGE(TAG, "touch points: %s", esp_err_to_name(err)); return -1; }
        }
        uint8_t clear[] = { 0x81, 0x4e, 0 };
        esp_err_t err = i2c_master_transmit(s_touch, clear, sizeof(clear), 50);
        if (err != ESP_OK) { ESP_LOGE(TAG, "touch acknowledge: %s", esp_err_to_name(err)); return -1; }
        for (unsigned i = 0; i < count; i++) {
            const uint8_t *p = raw + i * 8;
            uint16_t x = touch_coordinate((uint16_t)(p[1] | ((uint16_t)p[2] << 8)), s_raw_width, BOARD_LCD_H_RES);
            uint16_t y = touch_coordinate((uint16_t)(p[3] | ((uint16_t)p[4] << 8)), s_raw_height, BOARD_LCD_V_RES);
            s_points[i] = (bsp_touch_point_t){
                .id = p[0], .x = x, .y = y,
                .size = (uint16_t)(p[5] | ((uint16_t)p[6] << 8)),
            };
        }
        s_count = (int)count;
    }
    int count = s_count < max ? s_count : max;
    memcpy(points, s_points, (size_t)count * sizeof(*points));
    return count;
}
