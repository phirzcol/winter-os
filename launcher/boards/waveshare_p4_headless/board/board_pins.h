#pragma once

#include "driver/gpio.h"

/* Waveshare ESP32-P4 5" hardware running headless (display and touch omitted) */

/* Shared I2C bus (ES8311 DAC 0x18 + ES7210 ADC 0x40) */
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

/* Audio (ES8311 speaker DAC + ES7210 mic ADC + PA enable) */
#define BOARD_I2S_MCLK          GPIO_NUM_13
#define BOARD_I2S_BCLK          GPIO_NUM_12
#define BOARD_I2S_WS            GPIO_NUM_10
#define BOARD_I2S_DOUT          GPIO_NUM_9
#define BOARD_I2S_DIN           GPIO_NUM_11
#define BOARD_AUDIO_PA          GPIO_NUM_53
#define BOARD_AUDIO_RATE        48000
