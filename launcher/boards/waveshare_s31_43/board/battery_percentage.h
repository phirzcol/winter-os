#pragma once

#include <stdint.h>

/* Same voltage-only estimate as the original S31 launcher. */
static inline unsigned battery_voltage_percentage(uint16_t voltage_mv)
{
    const unsigned empty_mv = 3250;
    const unsigned full_mv = 4220;
    if (voltage_mv <= empty_mv) return 0;
    if (voltage_mv >= full_mv) return 100;
    return ((voltage_mv - empty_mv) * 100U + (full_mv - empty_mv) / 2U) /
           (full_mv - empty_mv);
}
