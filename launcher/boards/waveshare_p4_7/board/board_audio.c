/*
 * BSP audio — Waveshare ESP32-P4-WIFI6-Touch-LCD-7
 * Full-duplex I2S0: ES8311 speaker DAC (0x18, DOUT GPIO 9, PA GPIO 53)
 * plus automatic dual-mic ES7210 ADC (0x40, DIN GPIO 11) with fallback to
 * ES8311 built-in mic ADC on boards without a separate ES7210.
 */
#include "board_internal.h"
#include "esp_check.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "waveshare7_audio";
static i2s_chan_handle_t s_tx;
static i2s_chan_handle_t s_rx;
static esp_codec_dev_handle_t s_codec;
static const audio_codec_ctrl_if_t *s_ctrl;
static const audio_codec_data_if_t *s_data;
static const audio_codec_gpio_if_t *s_gpio;
static const audio_codec_if_t *s_codec_if;
static esp_codec_dev_handle_t s_mic;
static const audio_codec_ctrl_if_t *s_mic_ctrl;
static const audio_codec_if_t *s_mic_if;
static bool s_tx_enabled;
static bool s_rx_enabled;
static bool s_mic_open;
static bool s_mic_is_es8311;

static void mic_cleanup(void)
{
    if (s_mic && !s_mic_is_es8311) { esp_codec_dev_delete(s_mic); }
    s_mic = NULL;
    s_mic_is_es8311 = false;
    if (s_mic_if)   { audio_codec_delete_codec_if(s_mic_if); s_mic_if = NULL; }
    if (s_mic_ctrl) { audio_codec_delete_ctrl_if(s_mic_ctrl); s_mic_ctrl = NULL; }
    s_mic_open = false;
    if (s_rx) {
        if (s_rx_enabled) i2s_channel_disable(s_rx);
        i2s_del_channel(s_rx);
        s_rx = NULL;
        s_rx_enabled = false;
    }
}

static void audio_cleanup(void)
{
    mic_cleanup();
    if (s_codec)    { esp_codec_dev_delete(s_codec); s_codec = NULL; }
    if (s_codec_if) { audio_codec_delete_codec_if(s_codec_if); s_codec_if = NULL; }
    if (s_gpio)     { audio_codec_delete_gpio_if(s_gpio); s_gpio = NULL; }
    if (s_data)     { audio_codec_delete_data_if(s_data); s_data = NULL; }
    if (s_ctrl)     { audio_codec_delete_ctrl_if(s_ctrl); s_ctrl = NULL; }
    if (s_tx) {
        if (s_tx_enabled) i2s_channel_disable(s_tx);
        i2s_del_channel(s_tx);
        s_tx = NULL;
        s_tx_enabled = false;
    }
}

static bool probe_es7210(void)
{
    if (!s_rx || !s_data) return false;
    if (i2c_master_probe(board_i2c_bus(), ES7210_CODEC_DEFAULT_ADDR >> 1, 50) != ESP_OK) {
        return false;
    }
    audio_codec_i2c_cfg_t ctrl = {
        .addr = ES7210_CODEC_DEFAULT_ADDR,
        .bus_handle = board_i2c_bus(),
    };
    s_mic_ctrl = audio_codec_new_i2c_ctrl(&ctrl);
    if (!s_mic_ctrl) return false;

    es7210_codec_cfg_t mic_cfg = {
        .ctrl_if = s_mic_ctrl,
        .mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2,
        .mclk_src = ES7210_MCLK_FROM_PAD,
        .mclk_div = 256,
    };
    s_mic_if = es7210_codec_new(&mic_cfg);
    if (!s_mic_if) return false;

    esp_codec_dev_cfg_t dev = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN,
        .codec_if = s_mic_if,
        .data_if = s_data,
    };
    s_mic = esp_codec_dev_new(&dev);
    if (!s_mic) return false;

    s_mic_is_es8311 = false;
    board_set_cap(BSP_CAP_MIC);
    ESP_LOGI(TAG, "ES7210 dual-mic ADC detected at 48 kHz");
    return true;
}

esp_err_t bsp_audio_init(void)
{
    if (s_codec) return ESP_OK;
    ESP_RETURN_ON_FALSE(board_i2c_bus(), ESP_ERR_INVALID_STATE, TAG, "I2C not initialized");
    ESP_RETURN_ON_ERROR(i2c_master_probe(board_i2c_bus(), ES8311_CODEC_DEFAULT_ADDR >> 1, 50),
                        TAG, "ES8311 probe");

    bool has_es7210 = (i2c_master_probe(board_i2c_bus(), ES7210_CODEC_DEFAULT_ADDR >> 1, 50) == ESP_OK);

    esp_err_t ret;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear = true;
    chan.dma_desc_num = 6;
    chan.dma_frame_num = 480;
    ESP_GOTO_ON_ERROR(i2s_new_channel(&chan, &s_tx, &s_rx), fail, TAG, "I2S duplex channel");

    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(BOARD_AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = BOARD_I2S_MCLK,
            .bclk = BOARD_I2S_BCLK,
            .ws   = BOARD_I2S_WS,
            .dout = BOARD_I2S_DOUT,
            .din  = BOARD_I2S_DIN,
        },
    };
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(s_tx, &std), fail, TAG, "I2S TX mode");
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(s_rx, &std), fail, TAG, "I2S RX mode");
    ESP_GOTO_ON_ERROR(i2s_channel_enable(s_tx), fail, TAG, "I2S TX enable");
    s_tx_enabled = true;
    ESP_GOTO_ON_ERROR(i2s_channel_enable(s_rx), fail, TAG, "I2S RX enable");
    s_rx_enabled = true;

    audio_codec_i2c_cfg_t ctrl = { .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = board_i2c_bus() };
    audio_codec_i2s_cfg_t data = {
        .port = I2S_NUM_0,
        .tx_handle = s_tx,
        .rx_handle = s_rx,
    };
    s_ctrl = audio_codec_new_i2c_ctrl(&ctrl);
    s_data = audio_codec_new_i2s_data(&data);
    s_gpio = audio_codec_new_gpio();
    ESP_GOTO_ON_FALSE(s_ctrl && s_data && s_gpio, ESP_ERR_NO_MEM, fail, TAG, "codec interfaces");

    es8311_codec_cfg_t codec = {
        .ctrl_if = s_ctrl,
        .gpio_if = s_gpio,
        .codec_mode = has_es7210 ? ESP_CODEC_DEV_WORK_MODE_DAC : ESP_CODEC_DEV_WORK_MODE_BOTH,
        .pa_pin = BOARD_AUDIO_PA,
        .use_mclk = true,
        .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3 },
        .mclk_div = 256,
    };
    s_codec_if = es8311_codec_new(&codec);
    ESP_GOTO_ON_FALSE(s_codec_if, ESP_ERR_NO_MEM, fail, TAG, "es8311_codec_new");

    esp_codec_dev_cfg_t dev = {
        .dev_type = has_es7210 ? ESP_CODEC_DEV_TYPE_OUT : ESP_CODEC_DEV_TYPE_IN_OUT,
        .codec_if = s_codec_if,
        .data_if = s_data,
    };
    s_codec = esp_codec_dev_new(&dev);
    ESP_GOTO_ON_FALSE(s_codec, ESP_ERR_NO_MEM, fail, TAG, "esp_codec_dev_new");

    esp_codec_dev_sample_info_t samples = {
        .bits_per_sample = 16,
        .channel = 2,
        .channel_mask = 3,
        .sample_rate = BOARD_AUDIO_RATE,
    };
    ESP_GOTO_ON_FALSE(esp_codec_dev_open(s_codec, &samples) == ESP_CODEC_DEV_OK,
                      ESP_FAIL, fail, TAG, "codec open");
    ESP_GOTO_ON_FALSE(esp_codec_dev_set_out_vol(s_codec, 60) == ESP_CODEC_DEV_OK,
                      ESP_FAIL, fail, TAG, "codec volume");

    if (!has_es7210 || !probe_es7210()) {
        s_mic = s_codec;
        s_mic_is_es8311 = true;
        esp_codec_dev_set_in_gain(s_mic, 24.0f);
        board_set_cap(BSP_CAP_MIC);
        ESP_LOGI(TAG, "ES8311 built-in mic ADC active at 48 kHz (full-duplex)");
    }

    board_set_cap(BSP_CAP_AUDIO);
    ESP_LOGI(TAG, "ES8311 48 kHz stereo ready");
    return ESP_OK;

fail:
    audio_cleanup();
    return ret;
}

int bsp_audio_rate(void) { return BOARD_AUDIO_RATE; }

size_t bsp_audio_write(const int16_t *stereo, size_t frames, uint32_t timeout_ms)
{
    if (!s_codec || !stereo || frames > SIZE_MAX / 4) return 0;
    size_t written = 0;
    esp_err_t err = i2s_channel_write(s_tx, stereo, frames * 4, &written, pdMS_TO_TICKS(timeout_ms));
    if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
        ESP_LOGE(TAG, "audio write: %s", esp_err_to_name(err));
    }
    return written / 4;
}

void bsp_audio_volume(int percent)
{
    if (!s_codec) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    esp_codec_dev_set_out_vol(s_codec, percent);
}

esp_err_t bsp_audio_in_start(void)
{
    if (!s_mic) return ESP_ERR_NOT_SUPPORTED;
    if (s_mic_open) return ESP_OK;
    if (!s_mic_is_es8311) {
        esp_codec_dev_sample_info_t samples = {
            .bits_per_sample = 16,
            .channel = 2,
            .channel_mask = 3,
            .sample_rate = BOARD_AUDIO_RATE,
        };
        if (esp_codec_dev_open(s_mic, &samples) != ESP_CODEC_DEV_OK) return ESP_FAIL;
    }
    esp_codec_dev_set_in_gain(s_mic, 24.0f);
    s_mic_open = true;
    return ESP_OK;
}

void bsp_audio_in_stop(void)
{
    if (!s_mic || !s_mic_open) return;
    if (!s_mic_is_es8311) esp_codec_dev_close(s_mic);
    s_mic_open = false;
}

int bsp_audio_in_rate(void)
{
    return s_mic ? BOARD_AUDIO_RATE : 0;
}

size_t bsp_audio_in_read(int16_t *mono, size_t frames, uint32_t timeout_ms)
{
    if (!s_mic_open || !s_rx || !mono) return 0;
    int16_t tmp[256 * 2];
    size_t total = 0;
    TickType_t start = xTaskGetTickCount();
    TickType_t limit = pdMS_TO_TICKS(timeout_ms);
    while (total < frames) {
        size_t chunk = frames - total;
        if (chunk > 256) chunk = 256;
        TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= limit) break;
        size_t got = 0;
        esp_err_t err = i2s_channel_read(s_rx, tmp, chunk * 4, &got, limit - elapsed);
        for (size_t i = 0; i < got / 4; ++i) mono[total++] = tmp[i * 2];
        if (err != ESP_OK) break;
    }
    return total;
}

void bsp_audio_in_gain(int db)
{
    if (!s_mic_open || !s_mic) return;
    if (db < 0) db = 0;
    if (db > 42) db = 42;
    esp_codec_dev_set_in_gain(s_mic, (float)db);
}
