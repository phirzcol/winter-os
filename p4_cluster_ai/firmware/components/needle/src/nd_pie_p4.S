/*
 * ESP32-P4 rev v3.2 (XespV PIE-128) SIMD kernels for Needle 2.
 * Placed in IRAM (.iram1) to avoid instruction-cache stalls.
 */
#include "sdkconfig.h"

#if CONFIG_IDF_TARGET_ESP32P4

    .section .iram1.nd_pie, "ax"
    .align 4

/* int32_t nd_pie_dot_s8_64(const int8_t *a, const int8_t *b)
 * a0 = a (16-byte aligned, 64 bytes)
 * a1 = b (16-byte aligned, 64 bytes)
 */
    .global nd_pie_dot_s8_64
    .type   nd_pie_dot_s8_64, @function
nd_pie_dot_s8_64:
    esp.zero.xacc
    esp.vld.128.ip           q0, a0, 16
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc.ld.ip q0, a0, 16, q2, q3
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc       q2, q3
    esp.movx.r.xacc.l        a0
    ret
    .size nd_pie_dot_s8_64, .-nd_pie_dot_s8_64

/* void nd_pie_dot_s8_64_x2(const int8_t *kp, const int8_t *q0, const int8_t *q1, int32_t out[2])
 * Loads kp[0..63] from PSRAM ONCE into q0..q3 and computes dot(kp,q0) & dot(kp,q1).
 */
    .global nd_pie_dot_s8_64_x2
    .type   nd_pie_dot_s8_64_x2, @function
nd_pie_dot_s8_64_x2:
    esp.vld.128.ip           q0, a0, 16
    esp.vld.128.ip           q1, a0, 16
    esp.vld.128.ip           q2, a0, 16
    esp.vld.128.ip           q3, a0, 16

    esp.zero.xacc
    esp.vld.128.ip           q4, a1, 16
    esp.vmulas.s8.xacc.ld.ip q5, a1, 16, q0, q4
    esp.vmulas.s8.xacc.ld.ip q4, a1, 16, q1, q5
    esp.vmulas.s8.xacc.ld.ip q5, a1, 16, q2, q4
    esp.vmulas.s8.xacc       q3, q5
    esp.movx.r.xacc.l        a4
    sw                       a4, 0(a3)

    esp.zero.xacc
    esp.vld.128.ip           q4, a2, 16
    esp.vmulas.s8.xacc.ld.ip q5, a2, 16, q0, q4
    esp.vmulas.s8.xacc.ld.ip q4, a2, 16, q1, q5
    esp.vmulas.s8.xacc.ld.ip q5, a2, 16, q2, q4
    esp.vmulas.s8.xacc       q3, q5
    esp.movx.r.xacc.l        a5
    sw                       a5, 4(a3)
    ret
    .size nd_pie_dot_s8_64_x2, .-nd_pie_dot_s8_64_x2

/* int32_t nd_quad_dot_i16_128(const uint8_t *q, const int16_t *T)
 * Zero-spill RV32B (sh1add) inner loop: 32 bytes (128 weights) -> 32 int16 lookups.
 * a0 = q (4-byte aligned, 32 bytes), a1 = T (internal SRAM int16_t[32*256]).
 */
    .global nd_quad_dot_i16_128
    .type   nd_quad_dot_i16_128, @function
nd_quad_dot_i16_128:
    li      t0, 8
    li      t1, 0
    li      t2, 0
.Lqd_loop:
    lw      a2, 0(a0)
    addi    a0, a0, 4

    andi    a3, a2, 0xff
    sh1add  a3, a3, a1
    lh      a3, 0(a3)

    srli    a4, a2, 8
    andi    a4, a4, 0xff
    addi    a1, a1, 512
    sh1add  a4, a4, a1
    lh      a4, 0(a4)
    add     t1, t1, a3

    srli    a5, a2, 16
    andi    a5, a5, 0xff
    addi    a1, a1, 512
    sh1add  a5, a5, a1
    lh      a5, 0(a5)
    add     t2, t2, a4

    srli    a6, a2, 24
    addi    a1, a1, 512
    sh1add  a6, a6, a1
    lh      a6, 0(a6)
    add     t1, t1, a5

    addi    a1, a1, 512
    addi    t0, t0, -1
    add     t2, t2, a6
    bnez    t0, .Lqd_loop

    add     a0, t1, t2
    ret
    .size nd_quad_dot_i16_128, .-nd_quad_dot_i16_128

/* int32_t nd_pie_dot_s8_128(const int8_t *a, const int8_t *b)
 * a0 = a (16-byte aligned, 128 bytes)
 * a1 = b (16-byte aligned, 128 bytes)
 */
    .global nd_pie_dot_s8_128
    .type   nd_pie_dot_s8_128, @function
nd_pie_dot_s8_128:
    esp.zero.xacc
    esp.vld.128.ip           q0, a0, 16
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc.ld.ip q0, a0, 16, q2, q3
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc.ld.ip q0, a0, 16, q2, q3
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc.ld.ip q0, a0, 16, q2, q3
    esp.vld.128.ip           q1, a1, 16
    esp.vmulas.s8.xacc.ld.ip q2, a0, 16, q0, q1
    esp.vld.128.ip           q3, a1, 16
    esp.vmulas.s8.xacc       q2, q3
    esp.movx.r.xacc.l        a0
    ret
    .size nd_pie_dot_s8_128, .-nd_pie_dot_s8_128

/* void nd_pie_quad_build_s16(int16_t *dst, const int16_t *p0, const int16_t *p1)
 * a0 = dst (16-byte aligned, 256 x int16_t = 512 bytes)
 * a1 = p0  (16-byte aligned, 16 x int16_t = 32 bytes)
 * a2 = p1  (2-byte aligned,  16 x int16_t = 32 bytes)
 * Computes dst[hi*16 + lo] = p0[lo] + p1[hi] for hi=0..15, lo=0..15.
 */
    .global nd_pie_quad_build_s16
    .type   nd_pie_quad_build_s16, @function
nd_pie_quad_build_s16:
    esp.vld.128.ip  q0, a1, 16      /* q0 = p0[0..7] */
    esp.vld.128.ip  q1, a1, 0       /* q1 = p0[8..15] */
    li              t0, 16
.Lquad_loop:
    esp.vldbc.16.ip q2, a2, 2       /* q2 = broadcast(p1[hi]), a2 += 2 */
    esp.vadd.s16    q3, q0, q2      /* q3 = p0[0..7] + p1[hi] */
    esp.vst.128.ip  q3, a0, 16
    esp.vadd.s16    q4, q1, q2      /* q4 = p0[8..15] + p1[hi] */
    esp.vst.128.ip  q4, a0, 16
    addi            t0, t0, -1
    bnez            t0, .Lquad_loop
    ret
    .size nd_pie_quad_build_s16, .-nd_pie_quad_build_s16

#endif /* CONFIG_IDF_TARGET_ESP32P4 */
