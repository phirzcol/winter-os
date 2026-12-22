#include "board_internal.h"
#include "battery_percentage.h"

#include <limits.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_board_manager_includes.h"
#include "esp_codec_dev.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "s31_board_support.h"

static const char *TAG = "s31_devices";
static dev_lcd_touch_handles_t *s_touch;
static dev_audio_codec_handles_t *s_dac, *s_adc;
static i2s_chan_handle_t s_tx, s_rx;
static s31_rtc_handle_t *s_rtc;
static s31_battery_handle_t *s_battery;
static s31_imu_handle_t *s_imu;
static bool s_buttons;
static bool s_touch_failed;
static bool s_imu_failed;
static SemaphoreHandle_t s_imu_lock, s_battery_lock;
static int64_t s_battery_retry_us;

esp_err_t board_devices_init(void)
{
    s_imu_lock = xSemaphoreCreateMutex();
    s_battery_lock = xSemaphoreCreateMutex();
    if (!s_imu_lock || !s_battery_lock) {
        if (s_imu_lock) vSemaphoreDelete(s_imu_lock);
        if (s_battery_lock) vSemaphoreDelete(s_battery_lock);
        s_imu_lock = s_battery_lock = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t bsp_touch_init(void)
{
    if (s_touch) return ESP_OK;
    esp_err_t err = esp_board_manager_init_device_by_name("lcd_touch");
    if (err != ESP_OK) return err;
    err = esp_board_manager_get_device_handle("lcd_touch", (void **)&s_touch);
    if (err != ESP_OK || !s_touch || !s_touch->touch_handle) {
        s_touch = NULL;
        esp_board_manager_deinit_device_by_name("lcd_touch");
        return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;
    }
    board_set_cap(BSP_CAP_TOUCH);
    return ESP_OK;
}

int bsp_touch_read(bsp_touch_point_t *points, int max)
{
    if (!s_touch || !points || max <= 0) return -1;
    if (max > BSP_TOUCH_MAX_POINTS) max = BSP_TOUCH_MAX_POINTS;
    esp_err_t err = esp_lcd_touch_read_data(s_touch->touch_handle);
    if (err != ESP_OK) {
        if (!__atomic_exchange_n(&s_touch_failed, true, __ATOMIC_RELAXED))
            ESP_LOGW(TAG, "Touch read failed: %s", esp_err_to_name(err));
        return -1;
    }
    esp_lcd_touch_point_data_t data[BSP_TOUCH_MAX_POINTS];
    uint8_t count = 0;
    err = esp_lcd_touch_get_data(s_touch->touch_handle, data, &count, (uint8_t)max);
    if (err != ESP_OK) {
        if (!__atomic_exchange_n(&s_touch_failed, true, __ATOMIC_RELAXED))
            ESP_LOGW(TAG, "Touch data failed: %s", esp_err_to_name(err));
        return -1;
    }
    if (__atomic_exchange_n(&s_touch_failed, false, __ATOMIC_RELAXED))
        ESP_LOGI(TAG, "Touch reading recovered");
    for (int i = 0; i < count; ++i) {
        points[i] = (bsp_touch_point_t){
            .x = data[i].x, .y = data[i].y,
            .size = data[i].strength, .id = data[i].track_id,
        };
    }
    return count;
}

esp_err_t bsp_audio_init(void)
{
    if (s_dac) return ESP_OK;
    esp_err_t err = esp_board_manager_init_device_by_name("audio_dac");
    if (err != ESP_OK) return err;
    err = esp_board_manager_get_device_handle("audio_dac", (void **)&s_dac);
    if (err == ESP_OK) err = esp_board_periph_get_handle("i2s_audio_out", (void **)&s_tx);
    if (err != ESP_OK || !s_dac || !s_dac->codec_dev || !s_tx) {
        if (err == ESP_OK) err = ESP_ERR_INVALID_STATE;
        goto fail;
    }
    esp_codec_dev_sample_info_t format = {
        .sample_rate = 48000, .channel = 2, .bits_per_sample = 16, .mclk_multiple = 256,
    };
    if (esp_codec_dev_open(s_dac->codec_dev, &format) != ESP_CODEC_DEV_OK) {
        err = ESP_FAIL;
        goto fail;
    }
    board_set_cap(BSP_CAP_AUDIO | BSP_CAP_MIC);
    return ESP_OK;
fail:
    ESP_LOGE(TAG, "Audio output setup failed: %s", esp_err_to_name(err));
    s_dac = NULL;
    s_tx = NULL;
    esp_board_manager_deinit_device_by_name("audio_dac");
    return err;
}

int bsp_audio_rate(void) { return 48000; }
int bsp_audio_in_rate(void) { return s_dac ? 48000 : 0; }

size_t bsp_audio_write(const int16_t *stereo, size_t frames, uint32_t timeout_ms)
{
    if (!s_tx || !stereo || frames > SIZE_MAX / 4) return 0;
    size_t written = 0;
    esp_err_t err = i2s_channel_write(s_tx, stereo, frames * 4, &written, timeout_ms);
    if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
        ESP_LOGE(TAG, "Audio write failed: %s", esp_err_to_name(err));
    return written / 4;
}

void bsp_audio_volume(int percent)
{
    if (!s_dac) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    int err = esp_codec_dev_set_out_vol(s_dac->codec_dev, percent);
    if (err != ESP_CODEC_DEV_OK) ESP_LOGE(TAG, "Volume failed: %d", err);
}

/* Verify ES8389 runs from BCLK in 2-channel STD mode (no TDM reference loopback).
 * Keeping esp_codec_dev's native Ratio-64 clock dividers (0x05=0x51, 0x06=0x04,
 * 0x07=0xC0, 0x09=0xC1) avoids engaging ES8389's fragile 4x BCLK multiplier on
 * ESP32-S31's 40 MHz XTAL fractional divider, yielding zero-spike 24 kHz ADC
 * samples duplicated cleanly onto the 48 kHz stereo I2S bus (1.000x pitch). */
static esp_err_t mic_configure_bclk(dev_audio_codec_handles_t *adc)
{
    if (!adc->data_if || !adc->codec_if || !adc->data_if->get_bus_info ||
        !adc->codec_if->hw_base.get_reg || !adc->codec_if->hw_base.set_reg)
        return ESP_ERR_NOT_SUPPORTED;

    esp_codec_dev_bus_info_t bus = {0};
    int result = adc->data_if->get_bus_info(adc->data_if, ESP_CODEC_DEV_TYPE_IN, &bus);
    if (result != ESP_CODEC_DEV_OK) return ESP_FAIL;
    if (bus.mode != ESP_CODEC_DEV_I2S_MODE_STD_PHILIPS || bus.sample_rate != 48000 ||
        bus.total_slot != 2 || bus.slot_bit != 16 || bus.total_frame_bits != 32) {
        ESP_LOGE(TAG, "Microphone requires 48 kHz stereo with 16-bit I2S slots");
        return ESP_ERR_NOT_SUPPORTED;
    }

    const audio_hw_base_t *hw = &adc->codec_if->hw_base;
    int source = 0, reference = 0, misc = 0;
    result = hw->get_reg(hw, 0x02, &source);
    if (result == ESP_CODEC_DEV_OK) result = hw->get_reg(hw, 0x23, &reference);
    if (result == ESP_CODEC_DEV_OK) result = hw->get_reg(hw, 0xF0, &misc);
    if (result != ESP_CODEC_DEV_OK) return ESP_FAIL;
    if ((source & 0xC0) != 0x40) {
        ESP_LOGE(TAG, "Microphone requires BCLK clock source (reg 0x02=0x%02x)", source);
        return ESP_ERR_INVALID_STATE;
    }
    if (reference & 0x80) {
        if (hw->set_reg(hw, 0x23, reference & ~0x80) != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "Failed to clear ES8389 DAC reference bit");
            return ESP_FAIL;
        }
    }
    if (misc & 0x08) {
        if (hw->set_reg(hw, 0xF0, misc & ~0x08) != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "Failed to clear ES8389 TDM ref bit (0xF0)");
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}

esp_err_t bsp_audio_in_start(void)
{
    if (!s_dac) return ESP_ERR_INVALID_STATE;
    if (s_adc) return ESP_OK;
    bool opened = false;
    esp_err_t err = esp_board_manager_init_device_by_name("audio_adc");
    if (err != ESP_OK) return err;
    err = esp_board_manager_get_device_handle("audio_adc", (void **)&s_adc);
    if (err == ESP_OK) err = esp_board_periph_get_handle("i2s_audio_in", (void **)&s_rx);
    if (err != ESP_OK || !s_adc || !s_adc->codec_dev || !s_rx) {
        if (err == ESP_OK) err = ESP_ERR_INVALID_STATE;
        goto fail;
    }
    esp_codec_dev_sample_info_t format = {
        .sample_rate = 48000, .channel = 2, .bits_per_sample = 16, .mclk_multiple = 256,
    };
    if (esp_codec_dev_open(s_adc->codec_dev, &format) != ESP_CODEC_DEV_OK) {
        err = ESP_FAIL;
        goto fail;
    }
    opened = true;
    err = mic_configure_bclk(s_adc);
    if (err != ESP_OK) goto fail;
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
fail:
    ESP_LOGE(TAG, "Microphone setup failed: %s", esp_err_to_name(err));
    if (opened && esp_codec_dev_close(s_adc->codec_dev) != ESP_CODEC_DEV_OK)
        ESP_LOGE(TAG, "Microphone cleanup close failed");
    s_adc = NULL;
    s_rx = NULL;
    esp_err_t cleanup = esp_board_manager_deinit_device_by_name("audio_adc");
    if (cleanup != ESP_OK) ESP_LOGE(TAG, "Microphone cleanup failed: %s", esp_err_to_name(cleanup));
    return err;
}

void bsp_audio_in_stop(void)
{
    if (!s_adc) return;
    int result = esp_codec_dev_close(s_adc->codec_dev);
    if (result != ESP_CODEC_DEV_OK) ESP_LOGE(TAG, "Microphone close failed: %d", result);
    esp_err_t err = esp_board_manager_deinit_device_by_name("audio_adc");
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Microphone deinit failed: %s", esp_err_to_name(err));
        return;
    }
    s_adc = NULL;
    s_rx = NULL;
}

size_t bsp_audio_in_read(int16_t *mono, size_t frames, uint32_t timeout_ms)
{
    if (!s_rx || !mono) return 0;
    int16_t samples[256 * 2];
    size_t total = 0;
    TickType_t start = xTaskGetTickCount();
    TickType_t timeout = pdMS_TO_TICKS(timeout_ms);
    while (total < frames) {
        size_t count = frames - total;
        if (count > 256) count = 256;
        TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= timeout) break;
        uint32_t remaining_ms = (uint32_t)((timeout - elapsed) * portTICK_PERIOD_MS);
        size_t got = 0;
        esp_err_t err = i2s_channel_read(s_rx, samples, count * 4, &got, remaining_ms);
        for (size_t i = 0; i < got / 4; ++i) mono[total++] = samples[i * 2];
        if (err != ESP_OK) {
            if (err != ESP_ERR_TIMEOUT) ESP_LOGE(TAG, "Microphone read failed: %s", esp_err_to_name(err));
            break;
        }
    }
    return total;
}

void bsp_audio_in_gain(int db)
{
    if (!s_adc) return;
    int err = esp_codec_dev_set_in_gain(s_adc->codec_dev, db);
    if (err != ESP_CODEC_DEV_OK) ESP_LOGE(TAG, "Microphone gain failed: %d", err);
}

esp_err_t bsp_buttons_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << 61,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err == ESP_OK) {
        s_buttons = true;
        board_set_cap(BSP_CAP_GPIO_PAD);
    }
    if (bsp_battery_mv() < 0) ESP_LOGW(TAG, "Battery gauge unavailable");
    return err;
}

uint32_t bsp_buttons_read(void)
{
    return s_buttons && gpio_get_level(GPIO_NUM_61) == 0 ? BSP_BTN_HOME : 0;
}

int bsp_analog_read(int channel)
{
    if (channel < BSP_ANALOG_ACCEL_X || channel > BSP_ANALOG_ACCEL_Z) return -1;
    xSemaphoreTake(s_imu_lock, portMAX_DELAY);
    s31_imu_data_t data;
    esp_err_t err = ESP_OK;
    if (!s_imu) {
        err = s31_imu_acquire(&s_imu);
        if (err == ESP_OK) {
            uint8_t who, revision;
            err = s31_imu_get_identity(s_imu, &who, &revision);
            if (err == ESP_OK && who != 0x05) err = ESP_ERR_INVALID_RESPONSE;
            if (err == ESP_OK) ESP_LOGI(TAG, "QMI8658 identity 0x%02x revision 0x%02x", who, revision);
            else {
                esp_err_t release = s31_imu_release();
                if (release != ESP_OK) ESP_LOGE(TAG, "IMU release: %s", esp_err_to_name(release));
                s_imu = NULL;
            }
        }
    }
    if (err == ESP_OK) err = s31_imu_read(s_imu, &data);
    if (err != ESP_OK && !s_imu_failed) ESP_LOGW(TAG, "IMU reading failed: %s", esp_err_to_name(err));
    if (err == ESP_OK && s_imu_failed) ESP_LOGI(TAG, "IMU reading recovered");
    s_imu_failed = err != ESP_OK;
    xSemaphoreGive(s_imu_lock);
    if (err != ESP_OK) return -1;
    float g = channel == BSP_ANALOG_ACCEL_X ? data.accel_x_g :
              channel == BSP_ANALOG_ACCEL_Y ? data.accel_y_g : data.accel_z_g;
    int value = (int)(32768.0f + 4096.0f * g);
    return value < 0 ? 0 : value > 65535 ? 65535 : value;
}

esp_err_t bsp_rtc_init(void)
{
    if (s_rtc) return ESP_OK;
    esp_err_t err = s31_rtc_acquire(&s_rtc);
    if (err == ESP_OK) board_set_cap(BSP_CAP_RTC);
    return err;
}

static int64_t utc_to_epoch(const s31_rtc_time_t *t)
{
    int y = t->year, m = t->month, d = t->day;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return ((int64_t)era * 146097 + doe - 719468) * 86400 +
           t->hour * 3600 + t->minute * 60 + t->second;
}

esp_err_t bsp_rtc_get(int64_t *utc)
{
    if (!utc) return ESP_ERR_INVALID_ARG;
    if (!s_rtc) return ESP_ERR_INVALID_STATE;
    s31_rtc_time_t t;
    esp_err_t err = s31_rtc_get_time(s_rtc, &t);
    if (err != ESP_OK) return err;
    if (t.voltage_low || t.year < 2024 || t.year > 2099 || t.month < 1 || t.month > 12 ||
        t.day < 1 || t.day > 31 || t.hour > 23 || t.minute > 59 || t.second > 59)
        return ESP_ERR_INVALID_STATE;
    int64_t epoch = utc_to_epoch(&t);
    time_t check = (time_t)epoch;
    struct tm normalized;
    if (!gmtime_r(&check, &normalized) || normalized.tm_mday != t.day ||
        normalized.tm_mon + 1 != t.month || normalized.tm_year + 1900 != t.year)
        return ESP_ERR_INVALID_STATE;
    *utc = epoch;
    return ESP_OK;
}

esp_err_t bsp_rtc_set(int64_t utc)
{
    if (!s_rtc) return ESP_ERR_INVALID_STATE;
    if (utc < 1704067200LL || utc >= 4102444800LL) return ESP_ERR_INVALID_ARG;
    time_t seconds = (time_t)utc;
    struct tm t;
    if (!gmtime_r(&seconds, &t)) return ESP_ERR_INVALID_ARG;
    s31_rtc_time_t value = {
        .year = t.tm_year + 1900, .month = t.tm_mon + 1, .day = t.tm_mday,
        .weekday = t.tm_wday, .hour = t.tm_hour, .minute = t.tm_min, .second = t.tm_sec,
    };
    return s31_rtc_set_time(s_rtc, &value);
}

int bsp_battery_mv(void)
{
    xSemaphoreTake(s_battery_lock, portMAX_DELAY);
    uint16_t voltage = 0;
    esp_err_t err = ESP_OK;
    if (!s_battery) {
        int64_t now = esp_timer_get_time();
        if (now < s_battery_retry_us) {
            xSemaphoreGive(s_battery_lock);
            return -1;
        }
        err = s31_battery_acquire(&s_battery);
        if (err != ESP_OK) s_battery_retry_us = now + 5000000;
    }
    if (err == ESP_OK) err = s31_battery_get_voltage(s_battery, &voltage);
    xSemaphoreGive(s_battery_lock);
    if (err != ESP_OK) return -1;
    board_set_cap(BSP_CAP_BATTERY);
    return voltage;
}

int bsp_battery_percent(int millivolts)
{
    if (millivolts <= 0 || millivolts > UINT16_MAX) return -1;
    return (int)battery_voltage_percentage((uint16_t)millivolts);
}
