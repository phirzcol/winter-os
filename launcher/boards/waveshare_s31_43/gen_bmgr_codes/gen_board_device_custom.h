/*
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO., LTD
 * SPDX-License-Identifier: LicenseRef-Espressif-Modified-MIT
 *
 * Auto-generated custom device structure definitions
 * DO NOT MODIFY THIS FILE MANUALLY
 *
 * See LICENSE file for details.
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

// Custom device structure definitions
// These structures are dynamically generated based on YAML configuration

// Structure definition for rtc_pcf85063
typedef struct {
    const char *name;           /*!< Custom device name */
    const char *type;           /*!< Device type: "custom" */
    const char *chip;           /*!< Chip name */
    int8_t       address;
    int32_t      frequency;
    int8_t       int_gpio;
    uint8_t     peripheral_count;
    const char *peripheral_name;
} dev_custom_rtc_pcf85063_config_t;

// Structure definition for imu_qmi8658
typedef struct {
    const char *name;           /*!< Custom device name */
    const char *type;           /*!< Device type: "custom" */
    const char *chip;           /*!< Chip name */
    int8_t       address;
    int8_t       fallback_address;
    int32_t      frequency;
    int8_t       int_gpio;
    uint8_t     peripheral_count;
    const char *peripheral_name;
} dev_custom_imu_qmi8658_config_t;

// Structure definition for bat_bq27220
typedef struct {
    const char *name;           /*!< Custom device name */
    const char *type;           /*!< Device type: "custom" */
    const char *chip;           /*!< Chip name */
    int8_t       address;
    int32_t      frequency;
    int16_t      design_capacity_mah;
    uint8_t     peripheral_count;
    const char *peripheral_name;
} dev_custom_bat_bq27220_config_t;

// Structure definition for canfd
typedef struct {
    const char *name;           /*!< Custom device name */
    const char *type;           /*!< Device type: "custom" */
    const char *chip;           /*!< Chip name */
    int8_t       tx_gpio;
    int8_t       rx_gpio;
    int32_t      arbitration_bitrate;
    int32_t      data_bitrate;
} dev_custom_canfd_config_t;

