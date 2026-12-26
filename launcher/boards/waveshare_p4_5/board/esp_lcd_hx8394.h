#pragma once

#include <stddef.h>
#include <stdint.h>
#include "soc/soc_caps.h"

#if SOC_MIPI_DSI_SUPPORTED
#include "esp_idf_version.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_mipi_dsi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int cmd;
    const void *data;
    size_t data_bytes;
    unsigned int delay_ms;
} hx8394_lcd_init_cmd_t;

typedef struct {
    const hx8394_lcd_init_cmd_t *init_cmds;
    uint16_t init_cmds_size;
    struct {
        esp_lcd_dsi_bus_handle_t dsi_bus;
        const esp_lcd_dpi_panel_config_t *dpi_config;
        uint8_t lane_num;
    } mipi_config;
} hx8394_vendor_config_t;

esp_err_t esp_lcd_new_panel_hx8394(const esp_lcd_panel_io_handle_t io,
                                   const esp_lcd_panel_dev_config_t *panel_dev_config,
                                   esp_lcd_panel_handle_t *ret_panel);

#define HX8394_PANEL_BUS_DSI_2CH_CONFIG()                \
    {                                                    \
        .bus_id = 0,                                     \
        .num_data_lanes = 2,                             \
        .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,     \
        .lane_bit_rate_mbps = 700,                       \
    }

#define HX8394_PANEL_IO_DBI_CONFIG()                     \
    {                                                    \
        .virtual_channel = 0,                            \
        .lcd_cmd_bits = 8,                               \
        .lcd_param_bits = 8,                             \
    }

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
#define HX8394_720_1280_PANEL_DPI_CONFIG_RGB565()        \
    {                                                    \
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,     \
        .dpi_clock_freq_mhz = 48,                        \
        .virtual_channel = 0,                            \
        .in_color_format = LCD_COLOR_FMT_RGB565,         \
        .out_color_format = LCD_COLOR_FMT_RGB565,        \
        .num_fbs = 2,                                    \
        .video_timing = {                                \
            .h_size = 720,                               \
            .v_size = 1280,                              \
            .hsync_back_porch = 20,                      \
            .hsync_pulse_width = 20,                     \
            .hsync_front_porch = 40,                     \
            .vsync_back_porch = 10,                      \
            .vsync_pulse_width = 4,                      \
            .vsync_front_porch = 24,                     \
        },                                               \
    }
#else
#define HX8394_720_1280_PANEL_DPI_CONFIG_RGB565()        \
    {                                                    \
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,     \
        .dpi_clock_freq_mhz = 48,                        \
        .virtual_channel = 0,                            \
        .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,   \
        .num_fbs = 2,                                    \
        .video_timing = {                                \
            .h_size = 720,                               \
            .v_size = 1280,                              \
            .hsync_back_porch = 20,                      \
            .hsync_pulse_width = 20,                     \
            .hsync_front_porch = 40,                     \
            .vsync_back_porch = 10,                      \
            .vsync_pulse_width = 4,                      \
            .vsync_front_porch = 24,                     \
        },                                               \
        .flags.use_dma2d = true,                         \
    }
#endif

#ifdef __cplusplus
}
#endif
#endif /* SOC_MIPI_DSI_SUPPORTED */
