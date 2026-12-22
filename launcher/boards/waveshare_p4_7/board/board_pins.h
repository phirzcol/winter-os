#pragma once

#include "driver/gpio.h"

/* Waveshare ESP32-P4-WIFI6-Touch-LCD-7 (EK79007 1024x600 native landscape) */
#define BOARD_LCD_H_RES         1024
#define BOARD_LCD_V_RES         600
#define BOARD_LCD_BACKLIGHT     GPIO_NUM_32
#define BOARD_LCD_RESET         GPIO_NUM_33
#define BOARD_DSI_LDO           3
#define BOARD_DSI_LDO_MV        2500

/* Shared I2C bus (GT911 touch 0x5D/0x14 + ES8311 DAC 0x18) */
#define BOARD_I2C_SDA           GPIO_NUM_7
#define BOARD_I2C_SCL           GPIO_NUM_8

/* MicroSD card on SDMMC Slot 0 (4-bit, LDO4) */
#define BOARD_SD_CLK            GPIO_NUM_43
#define BOARD_SD_CMD            GPIO_NUM_44
#define BOARD_SD_D0             GPIO_NUM_39
#define BOARD_SD_D1             GPIO_NUM_40
#define BOARD_SD_D2             GPIO_NUM_41
#define BOARD_SD_D3             GPIO_NUM_42
#define BOARD_SD_LDO            4

/* Audio (ES8311 speaker DAC + ES7210/ES8311 mic ADC + PA enable) */
#define BOARD_I2S_MCLK          GPIO_NUM_13
#define BOARD_I2S_BCLK          GPIO_NUM_12
#define BOARD_I2S_WS            GPIO_NUM_10
#define BOARD_I2S_DOUT          GPIO_NUM_9
#define BOARD_I2S_DIN           GPIO_NUM_11
#define BOARD_AUDIO_PA          GPIO_NUM_53
#define BOARD_AUDIO_RATE        48000

/* Physical BOOT button (active-low -> HOME / Paused menu) */
#define BOARD_BOOT_BTN          GPIO_NUM_35
