/*
 * BSP touch — Waveshare ESP32-P4-WIFI6-Touch-LCD-5 (GT911 on shared I2C0).
 * Pulses TP_RST (GPIO 23, wired via R37) before probing 0x5D / 0x14 so the
 * controller wakes cleanly even after warm reboots.
 * Native panel is 720x1280 portrait (non-mirrored); rotates into 1280x720 landscape
 * coordinates matching bsp_info()->display_rot.
 */
#include "board_internal.h"
#include <stdio.h>
#include <string.h>
#include "esp_check.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "waveshare5_touch";

#define GT911_REG_CONFIG 0x8047
#define GT911_REG_PID    0x8140
#define GT911_REG_STATUS 0x814E
#define GT911_REG_POINTS 0x814F

static i2c_master_dev_handle_t s_touch;
static bsp_touch_point_t s_points[BSP_TOUCH_MAX_POINTS];
static int s_count;
static uint16_t s_raw_width = BOARD_LCD_H_RES;
static uint16_t s_raw_height = BOARD_LCD_V_RES;
static uint8_t s_cfg_ver;

static esp_err_t read_reg(uint16_t reg, uint8_t *data, size_t size)
{
    uint8_t addr[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF) };
    return i2c_master_transmit_receive(s_touch, addr, sizeof(addr), data, size, 50);
}

static void touch_hw_reset(void)
{
#if defined(BOARD_TP_RST)
    if (BOARD_TP_RST >= 0) {
        gpio_config_t io = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = 1ULL << BOARD_TP_RST,
        };
        if (gpio_config(&io) == ESP_OK) {
            gpio_set_level(BOARD_TP_RST, 0);
            vTaskDelay(pdMS_TO_TICKS(10));
            gpio_set_level(BOARD_TP_RST, 1);
            vTaskDelay(pdMS_TO_TICKS(60));
        }
    }
#endif
}

esp_err_t bsp_touch_init(void)
{
    if (s_touch) return ESP_OK;
    ESP_RETURN_ON_FALSE(board_i2c_bus(), ESP_ERR_INVALID_STATE, TAG, "I2C not initialized");

    touch_hw_reset();

    const uint8_t addresses[] = { 0x5D, 0x14 };
    for (unsigned i = 0; i < sizeof(addresses); i++) {
        if (i2c_master_probe(board_i2c_bus(), addresses[i], 50) != ESP_OK) continue;
        i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addresses[i],
            .scl_speed_hz = 400000,
        };
        ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(board_i2c_bus(), &cfg, &s_touch), TAG, "add touch");
        uint8_t pid[4] = { 0 };
        uint8_t range[5] = { 0 };
        esp_err_t err = read_reg(GT911_REG_PID, pid, sizeof(pid));
        bool identified = (err == ESP_OK && memcmp(pid, "911", 3) == 0);
        if (identified) {
            err = read_reg(GT911_REG_CONFIG, range, sizeof(range));
            if (err == ESP_OK) {
                s_cfg_ver = range[0];
                uint16_t w = (uint16_t)(range[1] | ((uint16_t)range[2] << 8));
                uint16_t h = (uint16_t)(range[3] | ((uint16_t)range[4] << 8));
                if (w && h) { s_raw_width = w; s_raw_height = h; }
            }
        }
        if (identified && err == ESP_OK) {
            board_set_cap(BSP_CAP_TOUCH);
            ESP_LOGI(TAG, "GT911 at 0x%02x, sensor %ux%u (cfg v%u)",
                     addresses[i], s_raw_width, s_raw_height, s_cfg_ver);
            return ESP_OK;
        }
        i2c_master_bus_rm_device(s_touch);
        s_touch = NULL;
    }
    ESP_LOGW(TAG, "GT911 not found");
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
    if (!s_touch || !points || max <= 0) return -1;
    uint8_t status = 0;
    if (read_reg(GT911_REG_STATUS, &status, 1) != ESP_OK) return -1;
    if (status & 0x80) {
        unsigned count = status & 0x0F;
        if (count > BSP_TOUCH_MAX_POINTS) count = BSP_TOUCH_MAX_POINTS;
        uint8_t raw[BSP_TOUCH_MAX_POINTS * 8];
        if (count) {
            if (read_reg(GT911_REG_POINTS, raw, count * 8) != ESP_OK) return -1;
        }
        uint8_t clear[3] = { 0x81, 0x4E, 0x00 };
        if (i2c_master_transmit(s_touch, clear, sizeof(clear), 50) != ESP_OK) return -1;

        const bsp_info_t *b = bsp_info();
        for (unsigned i = 0; i < count; i++) {
            const uint8_t *p = raw + i * 8;
            uint16_t rx = (uint16_t)(p[1] | ((uint16_t)p[2] << 8));
            uint16_t ry = (uint16_t)(p[3] | ((uint16_t)p[4] << 8));
            int px = (int)((uint32_t)rx * b->display_w / s_raw_width);
            int py = (int)((uint32_t)ry * b->display_h / s_raw_height);
            if (px >= b->display_w) px = b->display_w - 1;
            if (py >= b->display_h) py = b->display_h - 1;

            int x = px, y = py;
            if (b->display_rot == 90)        { x = b->display_h - 1 - py; y = px; }
            else if (b->display_rot == 270)  { x = py; y = b->display_w - 1 - px; }

            s_points[i] = (bsp_touch_point_t){
                .x = (uint16_t)x,
                .y = (uint16_t)y,
                .size = (uint16_t)(p[5] | ((uint16_t)p[6] << 8)),
                .id = p[0],
            };
        }
        s_count = (int)count;
    }
    int n = s_count < max ? s_count : max;
    memcpy(points, s_points, (size_t)n * sizeof(*points));
    return n;
}
