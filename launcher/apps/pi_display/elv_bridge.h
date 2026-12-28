/*
 * elv_bridge.h — C bridge to emresurucu/ELV1 header-only decoder (elv_dec.h)
 * Used by pi_display.papp for ultra-low-bandwidth ELV1-Live (PTF3) streaming
 * from Sprawl Game Dev Suite / Desktop / YouTube to ESP32-P4 & ESP32-S31.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize (or reconfigure) ELV1 live IPPP decoder for W x H (multiples of 16, W <= 1280). */
bool elv_live_init(int w, int h);

/* Decode one ELV1 frame (10-byte HDR + range-coded payload).
 * On success returns true and outputs pointers to planar YUV420 buffers (Y: W*H, U/V: (W/2)*(H/2)). */
bool elv_live_decode(const uint8_t *data, uint32_t len,
                     const uint8_t **out_y, const uint8_t **out_u, const uint8_t **out_v);

/* Free SRAM work buffer and 2 PSRAM reference slots. */
void elv_live_free(void);

#ifdef __cplusplus
}
#endif
