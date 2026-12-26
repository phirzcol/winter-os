/*
 * e3d private: the engine's SIMD code and the choice of it.
 *
 * The P4's 128-bit integer SIMD comes in two encodings: PIE on chip revisions
 * v1.x (-march ..._xesppie) and _xespv on v3.x. The instructions are the
 * same, the encodings are not, so code built for one generation faults on
 * the other. The SIMD functions (e3d_simd_kernels.inc) are therefore built
 * twice, once per generation (e3d_simd_pie.c, e3d_simd_espv.c, each with its
 * -march), and the first e3d_create picks the set for the chip it runs on.
 * The rest of the engine is plain RV32, so one binary runs on both.
 *
 * Plain C instead: a file built without its -march (its set is NULL), a chip
 * revision the port can't tell (a PAPP on a launcher older than 0.33), a
 * kernel that fails its check against the C lighting, or -DE3D_NO_SIMD.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "e3d_port.h"

typedef struct {
    const char *name;
    /* lighting of np normals, 8 at a time (np a multiple of 8): see light_batch_c */
    void (*light)(const int16_t *qn, int16_t *nl, int np, const int16_t *K, int shin);
    /* dst (and src) 16-byte aligned, n a multiple of 64 */
    void (*fill64)(void *dst, uint32_t v, size_t n);
    void (*copy64)(void *dst, const void *src, size_t n);
    /* 1-cycle 2x horizontal RGB565 stretch via esp.vzip.16: src_px (mult of 8) -> 2*src_px dst */
    void (*stretch2x)(uint16_t *dst, const uint16_t *src, int src_px);
    /* 8-pixel-wide 128-bit uniform RGB565 darken: c = (c * factor) >> 5 (factor 0..32) */
    void (*darken_u)(uint16_t *dst, int n_px, int factor);
    /* 8-pixel-wide 128-bit per-pixel RGB565 darken: c[i] = (c[i] * factors[i]) >> 5 (0..32) */
    void (*darken_v)(uint16_t *dst, const uint16_t *factors, int n_px);
    /* 8-pixel-wide 128-bit bit-exact RGB565 fog blend: c[i] = (c[i]*f[i] + fog*(32-f[i])) >> 5 */
    void (*fog_blend8)(uint16_t *dst, const uint16_t *f8, const uint16_t *fog_c24);
} e3d_simd_t;

extern const e3d_simd_t *const e3d_simd_pie;    /* P4 chip v1.x; NULL when not built for it */
extern const e3d_simd_t *const e3d_simd_espv;   /* P4 chip v3.x & S31 Core 1; NULL when not built for it */

static inline const e3d_simd_t *e3d_simd_pick(bool *core1_only)
{
    if (core1_only) *core1_only = false;
#if defined(E3D_NO_SIMD)
    return NULL;
#else
    int rev = e3d_port_chip_rev();          /* major * 100 + minor, -1 = unknown / S31 / PC */
    if (rev >= 0)
        return rev >= 300 ? e3d_simd_espv : e3d_simd_pie;
    if (e3d_port_is_s31()) {
        /* ESP32-S31 has 128-bit xespv ONLY on Core 1 (Core 0 must stay scalar C!). */
        if (core1_only) *core1_only = true;
        return e3d_simd_espv;
    }
    return NULL;
#endif
}
