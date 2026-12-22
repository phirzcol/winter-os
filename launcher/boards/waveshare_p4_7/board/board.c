/*
 * BSP core — Waveshare ESP32-P4-WIFI6-Touch-LCD-7 (32 MB Flash / 32 MB PSRAM).
 * Board ID "waveshare_p4_7" (dropped 'b' to stay distinct from upstream waveshare_p4_7b).
 */
#include "board_internal.h"
#include <stdio.h>
#include "esp_check.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_psram.h"
#include "esp_attr.h"
#include "esp_rtc_time.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "driver/gpio.h"
#include "sdmmc_cmd.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"

static const char *TAG = "waveshare_p4_7";

static bsp_info_t s_info = {
    .id          = "waveshare_p4_7",
    .name        = "Waveshare ESP32-P4 WiFi6 Touch LCD 7",
    .caps        = BSP_CAP_USB_HOST,
    .display_w   = BOARD_LCD_H_RES,
    .display_h   = BOARD_LCD_V_RES,
    .display_rot = 0,
};

static i2c_master_bus_handle_t s_i2c;
static bool s_sd_mounted;
static sdmmc_card_t *s_sd_card;
static char s_sd_mp[16];
static sd_pwr_ctrl_handle_t s_sd_power;

esp_err_t bsp_init(void)
{
    if (s_i2c) return ESP_OK;

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_size = 0;
    ESP_RETURN_ON_ERROR(esp_flash_get_size(NULL, &flash_size), TAG, "flash size");
    size_t psram_size = esp_psram_get_size();
    ESP_LOGI(TAG, "P4 rev=%u.%u flash=%lu MiB PSRAM=%u MiB (%s)",
             chip.revision / 100, chip.revision % 100,
             (unsigned long)(flash_size >> 20), (unsigned)(psram_size >> 20),
             s_info.id);
    if (flash_size < 32u * 1024 * 1024 || psram_size < 32u * 1024 * 1024) {
        ESP_LOGW(TAG, "Expected 32/32 MiB flash/PSRAM; running with %lu/%u MiB",
                 (unsigned long)(flash_size >> 20), (unsigned)(psram_size >> 20));
    }

    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&cfg, &s_i2c), TAG, "shared I2C");
    return ESP_OK;
}

i2c_master_bus_handle_t board_i2c_bus(void) { return s_i2c; }
void board_set_cap(uint32_t cap) { s_info.caps |= cap; }
const bsp_info_t *bsp_info(void) { return &s_info; }

esp_err_t bsp_sdcard_mount(const char *mount_point)
{
    if (s_sd_mounted) return ESP_OK;
    ESP_RETURN_ON_FALSE(mount_point && mount_point[0] == '/', ESP_ERR_INVALID_ARG,
                        TAG, "invalid SD mount point");
    sd_pwr_ctrl_ldo_config_t power_cfg = { .ldo_chan_id = BOARD_SD_LDO };
    ESP_RETURN_ON_ERROR(sd_pwr_ctrl_new_on_chip_ldo(&power_cfg, &s_sd_power), TAG, "SD LDO");

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.pwr_ctrl_handle = s_sd_power;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = BOARD_SD_CLK;
    slot.cmd = BOARD_SD_CMD;
    slot.d0 = BOARD_SD_D0;
    slot.d1 = BOARD_SD_D1;
    slot.d2 = BOARD_SD_D2;
    slot.d3 = BOARD_SD_D3;

    esp_vfs_fat_sdmmc_mount_config_t cfg = {
        .format_if_mount_failed = false,
        .max_files = 32,
        .allocation_unit_size = 64 * 1024,
    };
    sdmmc_card_t *card = NULL;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(mount_point, &host, &slot, &cfg, &card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(err));
        sd_pwr_ctrl_del_on_chip_ldo(s_sd_power);
        s_sd_power = NULL;
        return err;
    }
    s_sd_mounted = true;
    s_sd_card = card;
    snprintf(s_sd_mp, sizeof(s_sd_mp), "%s", mount_point);
    board_set_cap(BSP_CAP_SDCARD);
    ESP_LOGI(TAG, "SD mounted at %s (%s)", mount_point, card->cid.name);
    return ESP_OK;
}

bool bsp_sdcard_mounted(void) { return s_sd_mounted; }

static esp_err_t sd_host_keep(void) { return ESP_OK; }

esp_err_t bsp_sdcard_unmount(void)
{
    if (!s_sd_mounted) return ESP_OK;
    s_sd_card->host.flags &= ~SDMMC_HOST_FLAG_DEINIT_ARG;
    s_sd_card->host.deinit = sd_host_keep;
    esp_err_t err = esp_vfs_fat_sdcard_unmount(s_sd_mp, s_sd_card);
    s_sd_card = NULL;
    s_sd_mounted = false;
    if (s_sd_power) sd_pwr_ctrl_del_on_chip_ldo(s_sd_power);
    s_sd_power = NULL;
    return err;
}

static bool s_boot_btn;

esp_err_t bsp_buttons_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BOARD_BOOT_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err == ESP_OK) {
        s_boot_btn = true;
        board_set_cap(BSP_CAP_GPIO_PAD);
    }
    return err;
}

uint32_t bsp_buttons_read(void)
{
    return s_boot_btn && gpio_get_level(BOARD_BOOT_BTN) == 0 ? BSP_BTN_HOME : 0;
}
int bsp_analog_read(int ch) { (void)ch; return -1; }
/* ── Hardware RTC: PCF85063A (I2C0 @ 0x51) or ESP32-P4 Internal VDD_BAT LP-RTC ─ */
#define PCF85063_ADDR       0x51
#define PCF85063_REG_CTRL1  0x00
#define PCF85063_REG_SEC    0x04
#define P4_LPRTC_MAGIC      0x57525443u /* "WRTC" */

typedef struct {
    uint32_t magic;
    int64_t  base_utc;
    uint64_t base_rtc_us;
    uint32_t chk;
} p4_lprtc_t;

static RTC_NOINIT_ATTR p4_lprtc_t s_lprtc;
static i2c_master_dev_handle_t s_rtc_dev;
static bool s_rtc_internal;

static uint32_t lprtc_chk(const p4_lprtc_t *r)
{
    uint32_t a = (uint32_t)(r->base_utc & 0xFFFFFFFFu) ^ (uint32_t)((uint64_t)r->base_utc >> 32);
    uint32_t b = (uint32_t)(r->base_rtc_us & 0xFFFFFFFFu) ^ (uint32_t)(r->base_rtc_us >> 32);
    return r->magic ^ a ^ (b * 2654435761u) ^ 0xA55A5AA5u;
}

static bool lprtc_valid(void)
{
    if (s_lprtc.magic != P4_LPRTC_MAGIC || s_lprtc.chk != lprtc_chk(&s_lprtc)) return false;
    if (s_lprtc.base_utc < 1704067200LL) return false;
    uint64_t now_us = esp_rtc_get_time_us();
    return now_us >= s_lprtc.base_rtc_us;
}

static uint8_t bcd_to_bin(uint8_t v) { return (uint8_t)(((v >> 4) * 10u) + (v & 0x0Fu)); }
static uint8_t bin_to_bcd(uint8_t v) { return (uint8_t)(((v / 10u) << 4) | (v % 10u)); }

static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (m + (m > 2 ? (unsigned)-3 : 9u)) + 2u) / 5u + d - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (int64_t)era * 146097LL + (int64_t)doe - 719468LL;
}

static void civil_from_days(int64_t z, int *y_out, unsigned *m_out, unsigned *d_out)
{
    z += 719468LL;
    int64_t era = (z >= 0 ? z : z - 146096LL) / 146097LL;
    unsigned doe = (unsigned)(z - era * 146097LL);
    unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int y = (int)yoe + (int)era * 400;
    unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    unsigned mp = (5u * doy + 2u) / 153u;
    unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    unsigned m = mp + (mp < 10u ? 3u : (unsigned)-9);
    y += (m <= 2u);
    *y_out = y; *m_out = m; *d_out = d;
}

esp_err_t bsp_rtc_init(void)
{
    if (s_rtc_dev || s_rtc_internal) return ESP_OK;
    if (s_i2c && i2c_master_probe(s_i2c, PCF85063_ADDR, 50) == ESP_OK) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address  = PCF85063_ADDR,
            .scl_speed_hz    = 100000,
        };
        if (i2c_master_bus_add_device(s_i2c, &dev_cfg, &s_rtc_dev) == ESP_OK) {
            uint8_t reg = PCF85063_REG_CTRL1, ctrl1 = 0;
            if (i2c_master_transmit_receive(s_rtc_dev, &reg, 1, &ctrl1, 1, 50) == ESP_OK) {
                uint8_t want = (uint8_t)(ctrl1 & ~((1u << 5) | (1u << 1)));
                if (want != ctrl1) {
                    uint8_t wr[2] = { PCF85063_REG_CTRL1, want };
                    (void)i2c_master_transmit(s_rtc_dev, wr, sizeof(wr), 50);
                }
            }
            uint8_t sec_reg = PCF85063_REG_SEC, sec = 0x80;
            (void)i2c_master_transmit_receive(s_rtc_dev, &sec_reg, 1, &sec, 1, 50);
            board_set_cap(BSP_CAP_RTC);
            ESP_LOGI(TAG, "PCF85063A RTC at 0x%02X (%s)", PCF85063_ADDR,
                     (sec & 0x80u) ? "OS=1: needs sync" : "battery OK");
            return ESP_OK;
        }
    }

    /* Fall back to ESP32-P4 built-in VDD_BAT LP-RTC timer + battery-backed LP-RAM */
    s_rtc_internal = true;
    board_set_cap(BSP_CAP_RTC);
    int64_t utc = 0;
    if (bsp_rtc_get(&utc) == ESP_OK) {
        ESP_LOGI(TAG, "Internal P4 VDD_BAT LP-RTC valid (battery OK, UTC=%lld)", (long long)utc);
    } else {
        ESP_LOGW(TAG, "Internal P4 VDD_BAT LP-RTC unsynced (new battery or no coin cell — waiting for sync)");
    }
    return ESP_OK;
}

esp_err_t bsp_rtc_get(int64_t *utc)
{
    if (!utc) return ESP_ERR_INVALID_ARG;
    if (s_rtc_dev) {
        uint8_t reg = PCF85063_REG_SEC;
        uint8_t buf[7] = {0};
        ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_rtc_dev, &reg, 1, buf, sizeof(buf), 50), TAG, "RTC read");
        if (buf[0] & 0x80u) return ESP_ERR_INVALID_STATE;
        unsigned sec = bcd_to_bin(buf[0] & 0x7Fu);
        unsigned min = bcd_to_bin(buf[1] & 0x7Fu);
        unsigned hr  = bcd_to_bin(buf[2] & 0x3Fu);
        unsigned day = bcd_to_bin(buf[3] & 0x3Fu);
        unsigned mon = bcd_to_bin(buf[5] & 0x1Fu);
        int year     = 2000 + (int)bcd_to_bin(buf[6]);
        if (year < 2024 || mon < 1 || mon > 12 || day < 1 || day > 31 || hr > 23 || min > 59 || sec > 59)
            return ESP_ERR_INVALID_STATE;
        *utc = days_from_civil(year, mon, day) * 86400LL + (int64_t)hr * 3600LL + (int64_t)min * 60LL + (int64_t)sec;
        return ESP_OK;
    }
    if (s_rtc_internal) {
        if (!lprtc_valid()) return ESP_ERR_INVALID_STATE;
        uint64_t delta_us = esp_rtc_get_time_us() - s_lprtc.base_rtc_us;
        *utc = s_lprtc.base_utc + (int64_t)(delta_us / 1000000ULL);
        return ESP_OK;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t bsp_rtc_set(int64_t utc)
{
    if (utc < 1704067200LL) return ESP_ERR_INVALID_ARG;
    if (s_rtc_dev) {
        int64_t days = utc / 86400LL;
        int64_t rem  = utc % 86400LL;
        if (rem < 0) { rem += 86400LL; days--; }
        int year = 2000;
        unsigned mon = 1, day = 1;
        civil_from_days(days, &year, &mon, &day);
        if (year < 2000 || year > 2099) return ESP_ERR_INVALID_ARG;
        unsigned wday = (unsigned)((days + 4LL) % 7LL);
        unsigned hr   = (unsigned)(rem / 3600LL);
        unsigned min  = (unsigned)((rem % 3600LL) / 60LL);
        unsigned sec  = (unsigned)(rem % 60LL);
        uint8_t wr[8] = {
            PCF85063_REG_SEC,
            (uint8_t)(bin_to_bcd((uint8_t)sec) & 0x7Fu),
            bin_to_bcd((uint8_t)min),
            bin_to_bcd((uint8_t)hr),
            bin_to_bcd((uint8_t)day),
            (uint8_t)(wday & 0x07u),
            bin_to_bcd((uint8_t)mon),
            bin_to_bcd((uint8_t)(year - 2000)),
        };
        ESP_RETURN_ON_ERROR(i2c_master_transmit(s_rtc_dev, wr, sizeof(wr), 50), TAG, "RTC write");
        ESP_LOGI(TAG, "PCF85063A RTC synced -> %04d-%02u-%02u %02u:%02u:%02u UTC",
                 year, mon, day, hr, min, sec);
        return ESP_OK;
    }
    if (s_rtc_internal) {
        s_lprtc.magic = P4_LPRTC_MAGIC;
        s_lprtc.base_utc = utc;
        s_lprtc.base_rtc_us = esp_rtc_get_time_us();
        s_lprtc.chk = lprtc_chk(&s_lprtc);
        ESP_LOGI(TAG, "Internal P4 VDD_BAT LP-RTC synced -> UTC=%lld", (long long)utc);
        return ESP_OK;
    }
    return ESP_ERR_NOT_SUPPORTED;
}
int bsp_battery_mv(void) { return -1; }
