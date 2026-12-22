#ifndef ND_PIE_P4_H
#define ND_PIE_P4_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(ESP_PLATFORM) && defined(CONFIG_IDF_TARGET_ESP32P4)
#define ND_USE_P4_PIE 1

/* 64-element int8 dot product using ESP32-P4 XespV PIE-128 (40-bit XACC).
 * Both `a` and `b` MUST be 16-byte aligned. */
int32_t nd_pie_dot_s8_64(const int8_t *a, const int8_t *b);

/* Dual-head GQA 64-element int8 dot product: loads kp[64] from PSRAM ONCE
 * and dots it against BOTH q0[64] and q1[64] (all 16-byte aligned). */
void nd_pie_dot_s8_64_x2(const int8_t *kp, const int8_t *q0, const int8_t *q1, int32_t out[2]);

/* 128-element int8 dot product using ESP32-P4 XespV PIE-128 (40-bit XACC).
 * Both `a` and `b` MUST be 16-byte aligned. */
int32_t nd_pie_dot_s8_128(const int8_t *a, const int8_t *b);

/* Zero-spill RV32B (sh1add) 128-weight (32-byte) int16 quad-LUT group dot.
 * `q` MUST be 4-byte aligned; `T` is 32 x 256 int16_t entries. */
int32_t nd_quad_dot_i16_128(const uint8_t *q, const int16_t *T);

/* Build 256-entry int16 quad-LUT: dst[hi*16 + lo] = p0[lo] + p1[hi].
 * `dst` (512 bytes) and `p0` (32 bytes) MUST be 16-byte aligned. */
void nd_pie_quad_build_s16(int16_t *dst, const int16_t *p0, const int16_t *p1);

/* Run boot-time verification of all PIE kernels against scalar C reference.
 * Returns 0 on exact match, non-zero error code otherwise. */
int nd_pie_self_test(void);

#else
#define ND_USE_P4_PIE 0
static inline int nd_pie_self_test(void) { return 0; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* ND_PIE_P4_H */
