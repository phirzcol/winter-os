#include "soc/soc_caps.h"

#if SOC_MIPI_DSI_SUPPORTED
#include <stdlib.h>
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_vendor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_lcd_hx8394.h"

#define HX8394_CMD_DSI_INT0 (0xBA)
#define HX8394_DSI_1_LANE   (0x60)
#define HX8394_DSI_2_LANE   (0x61)
#define HX8394_DSI_3_LANE   (0x62)
#define HX8394_DSI_4_LANE   (0x63)

typedef struct {
    esp_lcd_panel_io_handle_t io;
    int reset_gpio_num;
    uint8_t madctl_val;
    uint8_t colmod_val;
    const hx8394_lcd_init_cmd_t *init_cmds;
    uint16_t init_cmds_size;
    uint8_t lane_num;
    struct { unsigned int reset_level : 1; } flags;
    esp_err_t (*del)(esp_lcd_panel_t *panel);
    esp_err_t (*init)(esp_lcd_panel_t *panel);
} hx8394_panel_t;

static const char *TAG = "hx8394";

static esp_err_t panel_hx8394_del(esp_lcd_panel_t *panel);
static esp_err_t panel_hx8394_init(esp_lcd_panel_t *panel);
static esp_err_t panel_hx8394_reset(esp_lcd_panel_t *panel);
static esp_err_t panel_hx8394_invert_color(esp_lcd_panel_t *panel, bool invert_color_data);
static esp_err_t panel_hx8394_disp_on_off(esp_lcd_panel_t *panel, bool on_off);

/* Exact Waveshare ESP32-P4-WIFI6-Touch-LCD-5 HX8394 initialization sequence */
static const hx8394_lcd_init_cmd_t vendor_specific_init_code_default[] = {
    {0xB9, (uint8_t[]){0xFF, 0x83, 0x94}, 3, 0},
    {0xB1, (uint8_t[]){0x48, 0x0A, 0x6A, 0x09, 0x33, 0x54, 0x71, 0x71, 0x2E, 0x45}, 10, 0},
    {0xBA, (uint8_t[]){0x61, 0x03, 0x68, 0x6B, 0xB2, 0xC0}, 6, 0},
    {0xB2, (uint8_t[]){0x00, 0x80, 0x64, 0x0C, 0x06, 0x2F}, 6, 0},
    {0xB4, (uint8_t[]){0x1C, 0x78, 0x1C, 0x78, 0x1C, 0x78, 0x01, 0x0C, 0x86, 0x75, 0x00, 0x3F, 0x1C, 0x78, 0x1C, 0x78, 0x1C, 0x78, 0x01, 0x0C, 0x86}, 21, 0},
    {0xD3, (uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x08, 0x32, 0x10, 0x05, 0x00, 0x05, 0x32, 0x13, 0xC1, 0x00, 0x01, 0x32, 0x10, 0x08, 0x00, 0x00, 0x37, 0x03, 0x07, 0x07, 0x37, 0x05, 0x05, 0x37, 0x0C, 0x40}, 33, 0},
    {0xD5, (uint8_t[]){0x18, 0x18, 0x18, 0x18, 0x22, 0x23, 0x20, 0x21, 0x04, 0x05, 0x06, 0x07, 0x00, 0x01, 0x02, 0x03, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x19, 0x19, 0x19, 0x19}, 44, 0},
    {0xD6, (uint8_t[]){0x18, 0x18, 0x19, 0x19, 0x21, 0x20, 0x23, 0x22, 0x03, 0x02, 0x01, 0x00, 0x07, 0x06, 0x05, 0x04, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x19, 0x19, 0x18, 0x18}, 44, 0},
    {0xE0, (uint8_t[]){0x07, 0x08, 0x09, 0x0D, 0x10, 0x14, 0x16, 0x13, 0x24, 0x36, 0x48, 0x4A, 0x58, 0x6F, 0x76, 0x80, 0x97, 0xA5, 0xA8, 0xB5, 0xC6, 0x62, 0x63, 0x68, 0x6F, 0x72, 0x78, 0x7F, 0x7F, 0x00, 0x02, 0x08, 0x0D, 0x0C, 0x0E, 0x0F, 0x10, 0x24, 0x36, 0x48, 0x4A, 0x58, 0x6F, 0x78, 0x82, 0x99, 0xA4, 0xA0, 0xB1, 0xC0, 0x5E, 0x5E, 0x64, 0x6B, 0x6C, 0x73, 0x7F, 0x7F}, 58, 0},
    {0xCC, (uint8_t[]){0x0B}, 1, 0},
    {0xC0, (uint8_t[]){0x1F, 0x73}, 2, 0},
    {0xB6, (uint8_t[]){0x6B, 0x6B}, 2, 0},
    {0xD4, (uint8_t[]){0x02}, 1, 0},
    {0xBD, (uint8_t[]){0x01}, 1, 0},
    {0xB1, (uint8_t[]){0x00}, 1, 0},
    {0xBD, (uint8_t[]){0x00}, 1, 0},
    {0xBF, (uint8_t[]){0x40, 0x81, 0x50, 0x00, 0x1A, 0xFC, 0x01}, 7, 0},
    {0x3A, (uint8_t[]){0x50}, 1, 0},
    {0x11, (uint8_t[]){0x00}, 0, 200},
    {0xB2, (uint8_t[]){0x00, 0x80, 0x64, 0x0C, 0x06, 0x2F, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x18}, 12, 0},
    {0x29, (uint8_t[]){0x00}, 0, 80},
};

esp_err_t esp_lcd_new_panel_hx8394(const esp_lcd_panel_io_handle_t io,
                                   const esp_lcd_panel_dev_config_t *panel_dev_config,
                                   esp_lcd_panel_handle_t *ret_panel)
{
    ESP_RETURN_ON_FALSE(io && panel_dev_config && ret_panel, ESP_ERR_INVALID_ARG, TAG, "invalid args");
    hx8394_vendor_config_t *vc = (hx8394_vendor_config_t *)panel_dev_config->vendor_config;
    ESP_RETURN_ON_FALSE(vc && vc->mipi_config.dpi_config && vc->mipi_config.dsi_bus,
                        ESP_ERR_INVALID_ARG, TAG, "invalid vendor config");

    esp_err_t ret = ESP_OK;
    hx8394_panel_t *hx = calloc(1, sizeof(*hx));
    ESP_RETURN_ON_FALSE(hx, ESP_ERR_NO_MEM, TAG, "no mem");

    if (panel_dev_config->reset_gpio_num >= 0) {
        gpio_config_t io_conf = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = 1ULL << panel_dev_config->reset_gpio_num,
        };
        ESP_GOTO_ON_ERROR(gpio_config(&io_conf), err, TAG, "rst gpio");
    }

    switch (panel_dev_config->rgb_ele_order) {
    case LCD_RGB_ELEMENT_ORDER_RGB: hx->madctl_val = 0; break;
    case LCD_RGB_ELEMENT_ORDER_BGR: hx->madctl_val = LCD_CMD_BGR_BIT; break;
    default: ESP_GOTO_ON_FALSE(false, ESP_ERR_NOT_SUPPORTED, err, TAG, "color order");
    }

    switch (panel_dev_config->bits_per_pixel) {
    case 16: hx->colmod_val = 0x55; break;
    case 18: hx->colmod_val = 0x66; break;
    case 24: hx->colmod_val = 0x77; break;
    default: ESP_GOTO_ON_FALSE(false, ESP_ERR_NOT_SUPPORTED, err, TAG, "bpp");
    }

    hx->io = io;
    hx->init_cmds = vc->init_cmds;
    hx->init_cmds_size = vc->init_cmds_size;
    hx->lane_num = vc->mipi_config.lane_num;
    hx->reset_gpio_num = panel_dev_config->reset_gpio_num;
    hx->flags.reset_level = panel_dev_config->flags.reset_active_high;

    esp_lcd_panel_handle_t ph = NULL;
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_dpi(vc->mipi_config.dsi_bus, vc->mipi_config.dpi_config, &ph),
                      err, TAG, "dpi panel");

    hx->del = ph->del;
    hx->init = ph->init;
    ph->del = panel_hx8394_del;
    ph->init = panel_hx8394_init;
    ph->reset = panel_hx8394_reset;
    ph->invert_color = panel_hx8394_invert_color;
    ph->disp_on_off = panel_hx8394_disp_on_off;
    ph->user_data = hx;
    *ret_panel = ph;
    return ESP_OK;

err:
    if (hx) {
        if (panel_dev_config->reset_gpio_num >= 0) gpio_reset_pin(panel_dev_config->reset_gpio_num);
        free(hx);
    }
    return ret;
}

static esp_err_t panel_hx8394_del(esp_lcd_panel_t *panel)
{
    hx8394_panel_t *hx = (hx8394_panel_t *)panel->user_data;
    if (hx->reset_gpio_num >= 0) gpio_reset_pin(hx->reset_gpio_num);
    hx->del(panel);
    free(hx);
    return ESP_OK;
}

static esp_err_t panel_hx8394_init(esp_lcd_panel_t *panel)
{
    hx8394_panel_t *hx = (hx8394_panel_t *)panel->user_data;
    esp_lcd_panel_io_handle_t io = hx->io;
    uint8_t lane_cmd = HX8394_DSI_2_LANE;
    switch (hx->lane_num) {
    case 0: case 2: lane_cmd = HX8394_DSI_2_LANE; break;
    case 1: lane_cmd = HX8394_DSI_1_LANE; break;
    case 3: lane_cmd = HX8394_DSI_3_LANE; break;
    case 4: lane_cmd = HX8394_DSI_4_LANE; break;
    default: return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, LCD_CMD_SLPOUT, NULL, 0), TAG, "SLPOUT");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, LCD_CMD_MADCTL, &hx->madctl_val, 1), TAG, "MADCTL");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, LCD_CMD_COLMOD, &hx->colmod_val, 1), TAG, "COLMOD");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, HX8394_CMD_DSI_INT0, &lane_cmd, 1), TAG, "DSI_INT0");

    const hx8394_lcd_init_cmd_t *cmds = hx->init_cmds ? hx->init_cmds : vendor_specific_init_code_default;
    uint16_t n = hx->init_cmds ? hx->init_cmds_size
                               : (uint16_t)(sizeof(vendor_specific_init_code_default) / sizeof(hx8394_lcd_init_cmd_t));
    for (int i = 0; i < n; i++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, cmds[i].cmd, cmds[i].data, cmds[i].data_bytes),
                            TAG, "init %d", i);
        if (cmds[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(cmds[i].delay_ms));
    }
    return hx->init(panel);
}

static esp_err_t panel_hx8394_reset(esp_lcd_panel_t *panel)
{
    hx8394_panel_t *hx = (hx8394_panel_t *)panel->user_data;
    if (hx->reset_gpio_num >= 0) {
        gpio_set_level(hx->reset_gpio_num, hx->flags.reset_level);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level(hx->reset_gpio_num, !hx->flags.reset_level);
        vTaskDelay(pdMS_TO_TICKS(10));
    } else if (hx->io) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(hx->io, LCD_CMD_SWRESET, NULL, 0), TAG, "SWRESET");
        vTaskDelay(pdMS_TO_TICKS(120));
    }
    return ESP_OK;
}

static esp_err_t panel_hx8394_invert_color(esp_lcd_panel_t *panel, bool inv)
{
    hx8394_panel_t *hx = (hx8394_panel_t *)panel->user_data;
    ESP_RETURN_ON_FALSE(hx->io, ESP_ERR_INVALID_STATE, TAG, "io");
    return esp_lcd_panel_io_tx_param(hx->io, inv ? LCD_CMD_INVON : LCD_CMD_INVOFF, NULL, 0);
}

static esp_err_t panel_hx8394_disp_on_off(esp_lcd_panel_t *panel, bool on)
{
    hx8394_panel_t *hx = (hx8394_panel_t *)panel->user_data;
    ESP_RETURN_ON_FALSE(hx->io, ESP_ERR_INVALID_STATE, TAG, "io");
    return esp_lcd_panel_io_tx_param(hx->io, on ? LCD_CMD_DISPON : LCD_CMD_DISPOFF, NULL, 0);
}
#endif
