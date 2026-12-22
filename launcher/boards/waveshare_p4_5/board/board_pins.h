#pragma once

#include "driver/gpio.h"

/* Waveshare ESP32-P4-WIFI6-Touch-LCD-5 (HX8394 720x1280 portrait -> 1280x720 landscape) */
#define BOARD_LCD_H_RES         720
#define BOARD_LCD_V_RES         1280
#define BOARD_LCD_BACKLIGHT     GPIO_NUM_26
#define BOARD_LCD_RESET         GPIO_NUM_27
#define BOARD_DSI_LDO           3
#define BOARD_DSI_LDO_MV        2500
#define BOARD_DSI_LANE_MBPS     700

/* Shared I2C bus (GT911 touch 0x5D/0x14 + ES8311 DAC 0x18 + ES7210 ADC 0x40) */
#define BOARD_I2C_SDA           GPIO_NUM_7
#define BOARD_I2C_SCL           GPIO_NUM_8

/* Touch (GT911: TP_RST via R37 to GPIO23; TP_INT via optional R108 to GPIO2) */
#define BOARD_TP_RST            GPIO_NUM_23
#define BOARD_TP_INT            GPIO_NUM_NC

/* MicroSD card on SDMMC Slot 0 (4-bit, LDO4) */
#define BOARD_SD_CLK            GPIO_NUM_43
#define BOARD_SD_CMD            GPIO_NUM_44
#define BOARD_SD_D0             GPIO_NUM_39
#define BOARD_SD_D1             GPIO_NUM_40
#define BOARD_SD_D2             GPIO_NUM_41
#define BOARD_SD_D3             GPIO_NUM_42
#define BOARD_SD_LDO            4

/* Audio (ES8311 speaker DAC + ES7210 mic ADC + PA enable) */
#define BOARD_I2S_MCLK          GPIO_NUM_13
#define BOARD_I2S_BCLK          GPIO_NUM_12
#define BOARD_I2S_WS            GPIO_NUM_10
#define BOARD_I2S_DOUT          GPIO_NUM_9
#define BOARD_I2S_DIN           GPIO_NUM_11
#define BOARD_AUDIO_PA          GPIO_NUM_53
#define BOARD_AUDIO_RATE        48000

/* Physical BOOT button (active-low -> HOME / Paused menu) */
#define BOARD_BOOT_BTN          GPIO_NUM_35
