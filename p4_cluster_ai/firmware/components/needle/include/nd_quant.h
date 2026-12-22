/* nd_quant.h - Cactus-Quants kernels.
 *
 * A CQ tensor stores, per group of `group` weights, a codebook index per
 * weight plus one FP16 group norm. The logical weights are
 *
 *     w_group = (codebook[idx] * norm) @ H,     H = Walsh(group)/sqrt(group)
 *
 * H is symmetric and orthonormal, so for a matvec we never have to
 * materialise w:
 *
 *     <w_group, x_group> = <(cb[idx] * norm) @ H, x_group>
 *                        = <cb[idx] * norm, H @ x_group>
 *
 * i.e. transform the *activation* once per group (O(in log group)) and every
 * output row then costs one codebook lookup and one multiply-add per weight,
 * with no dequantised weights in RAM. That is what makes a 45M-parameter model
 * tractable on an LX7 reading weights straight out of flash.
 */
#ifndef ND_QUANT_H
#define ND_QUANT_H

#include <stdint.h>
#include <string.h>

#include "nd_cact.h"

/* The GEMV inner loop runs ~45M times per token. On the ESP32 the definitions
 * are placed in IRAM so they are not fetched through the instruction cache
 * from flash. Applied at the definition only: repeating it on the prototype
 * makes GCC emit conflicting section names. */
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define ND_HOT IRAM_ATTR
#else
#define ND_HOT
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* IEEE half -> float.
 *
 * Inline and branch-free on the normal-number path: this is called once per
 * norm scale, per MLP diagonal and per confidence probe element, which adds up
 * to >100K calls per token. As an out-of-line call it cost more than the
 * arithmetic it feeds. Subnormals and inf/nan fall back to the slow path. */
float nd_f16_slow(uint16_t h);

static inline float nd_f16(uint16_t h)
{
    uint32_t e = (h >> 10) & 0x1Fu;
    uint32_t bits;
    float    f;

    if (e == 0u || e == 0x1Fu)
        return nd_f16_slow(h);

    bits = ((uint32_t)(h & 0x8000u) << 16) |
           ((e + (127u - 15u)) << 23) |
           ((uint32_t)(h & 0x3FFu) << 13);
    memcpy(&f, &bits, 4);
    return f;
}

/* IEEE float -> half (compact 2-byte wire format for inter-Pico pipeline lanes). */
static inline uint16_t nd_f32_to_f16(float f)
{
    uint32_t bits;
    uint32_t sign;
    int32_t  exp;
    uint32_t man;

    memcpy(&bits, &f, 4);
    sign = (bits >> 16) & 0x8000u;
    exp  = (int32_t)((bits >> 23) & 0xFFu) - 127 + 15;
    man  = bits & 0x007FFFFFu;

    if (exp <= 0) {
        if (exp < -10) return (uint16_t)sign;
        man = (man | 0x00800000u) >> (1 - exp);
        return (uint16_t)(sign | ((man + 0x00001000u) >> 13));
    }
    if (exp >= 31)
        return (uint16_t)(sign | 0x7BFFu); /* clamp to max finite fp16 */
    man += 0x00001000u;
    if (man & 0x00800000u) {
        man = 0;
        exp++;
        if (exp >= 31) return (uint16_t)(sign | 0x7BFFu);
    }
    return (uint16_t)(sign | ((uint32_t)exp << 10) | (man >> 13));
}

/* exp(x), ~5x faster than libm's and accurate to ~1e-7 relative.
 *
 * silu, the attention gate, the engram alpha, Sinkhorn and the attention
 * softmax together make ~30K exponential calls per token; on an LX7 that is
 * software-emulated and measurable. Range-reduce to 2^k * 2^f with f in
 * [-0.5, 0.5], evaluate 2^f with a degree-5 polynomial, and apply 2^k by
 * assembling the exponent field directly. */
static inline float nd_expf(float x)
{
    float    z, f, p;
    int      k;
    uint32_t bits;
    float    scale;

    if (x > 88.0f)  return 3.4028235e38f;
    if (x < -88.0f) return 0.0f;

    z = x * 1.44269504f;               /* x / ln 2 */
    k = (int)(z + (z >= 0.0f ? 0.5f : -0.5f));
    f = z - (float)k;

    p = 0.0013333f;
    p = p * f + 0.0096181f;
    p = p * f + 0.0555041f;
    p = p * f + 0.2402265f;
    p = p * f + 0.6931472f;
    p = p * f + 1.0f;

    bits = (uint32_t)(k + 127) << 23;  /* 2^k */
    memcpy(&scale, &bits, 4);
    return p * scale;
}

/* Single-cycle RV32F round-to-nearest-even float -> int32 (replaces libm lrintf). */
static inline int32_t nd_f2i(float x)
{
#if defined(__riscv_flen) && (__riscv_flen >= 32)
    int32_t r;
    __asm__("fcvt.w.s %0, %1, rne" : "=r"(r) : "f"(x));
    return r;
#else
    return (int32_t)(x >= 0.0f ? (x + 0.5f) : (x - 0.5f));
#endif
}

/* Fast natural log(x) for x > 0 (used in Sinkhorn; accurate to ~1e-6). */
static inline float nd_logf(float x)
{
    uint32_t bits;
    int      e;
    float    m, y, y2;

    memcpy(&bits, &x, 4);
    e = (int)((bits >> 23) & 0xFFu) - 127;
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;
    memcpy(&m, &bits, 4);
    if (m > 1.41421356f) {
        m *= 0.5f;
        e++;
    }
    /* ln(m) = 2 * (y + y^3/3 + y^5/5 + y^7/7), y = (m-1)/(m+1) */
    y  = (m - 1.0f) / (m + 1.0f);
    y2 = y * y;
    return (float)e * 0.69314718f +
           2.0f * y * (1.0f + y2 * (0.33333333f + y2 * (0.20000000f + y2 * 0.14285714f)));
}

/* In-place unnormalised fast Walsh-Hadamard transform. `n` must be a power
 * of two. Apply 1/sqrt(n) yourself if you want the orthonormal H. */
void nd_fwht(float *x, uint32_t n);

/* Scratch an activation needs before nd_cq_gemv: `in_pad` floats. */
uint32_t nd_cq_scratch(const nd_tensor *t);

/* Prepare an activation for one or more matvecs that share a reduction axis:
 * zero-pads x to in_pad and applies the orthonormal H per group.
 * `xh` must hold nd_cq_scratch(t) floats. Reusable across every tensor with
 * the same (shape[1], group). */
void nd_cq_prepare(const nd_tensor *t, const float *x, float *xh);

/* y[0..out) = W @ x, where `xh` came from nd_cq_prepare on the same tensor. */
void nd_cq_gemv_prepared(const nd_cact *c, const nd_tensor *t, const void *blob,
                         const float *xh, float *y);

/* Same, but only rows [r0, r0+nrows). The mHC phi tensors stack every layer
 * into one tensor, so a layer's slice is a row range. */
void nd_cq_gemv_rows(const nd_cact *c, const nd_tensor *t, const void *blob,
                     const float *xh, uint32_t r0, uint32_t nrows, float *y);

/* Convenience: prepare + matvec. `scratch` holds nd_cq_scratch(t) floats. */
void nd_cq_gemv(const nd_cact *c, const nd_tensor *t, const void *blob,
                const float *x, float *scratch, float *y);

/* ---- 2-bit lookup path -------------------------------------------------
 *
 * At 2 bits the per-weight work (extract index, index the codebook, load the
 * activation, multiply-add) is ~6 instructions, and it repeats for every
 * output row. Since the activation is fixed across rows, precompute instead:
 * for each adjacent PAIR of reduction positions, tabulate the 16 possible
 * partial sums. The inner loop then becomes one indexed load and one add per
 * pair - no multiplies at all.
 *
 * The table is 16 floats per pair (in_pad/2 pairs), built once per prepared
 * activation and shared by every tensor that reduces over it.
 */
static inline uint32_t nd_cq_lut_floats(uint32_t in_pad)
{
    return in_pad / 2 * 16;
}

/* ---- optional row-level parallelism ------------------------------------
 *
 * Every GEMV here is embarrassingly parallel across output rows: each row
 * reads its own slice of weights and writes one output. The engine stays
 * single-threaded and portable by default; a platform can install a splitter
 * (the ESP32 build hands half the rows to the second core) and every matvec
 * picks it up. */
typedef void (*nd_row_fn)(void *ctx, uint32_t r0, uint32_t r1);
extern void (*nd_parallel_rows)(nd_row_fn fn, void *ctx, uint32_t nrows);

/* Build the pair table from an already-prepared activation. */
void nd_cq_lut_build(const nd_cact *c, const float *xh, uint32_t in_pad,
                            float *lut);

/* y[0..out) = W @ x for a 2-bit tensor, via the pair table. */
void nd_cq_gemv_lut2(const nd_tensor *t, const void *blob,
                            const float *lut, float *y);

/* ---- ESP32-P4 internal-SRAM int16 quad-LUT path (2-bit) ----------------
 * 1 byte (4 weights) -> 1 int16 lookup, built with PIE-128 esp.vadd.s16.
 * For in_pad=512: 128 quads * 256 entries * 2B = 64 KB in internal DIRAM. */
void nd_cq_lut4_build_i16(const nd_cact *c, const float *xh, uint32_t in_pad,
                          uint32_t group, int16_t *lut4, float *scales);

void nd_cq_gemv_lut4_i16(const nd_tensor *t, const void *blob,
                         const int16_t *lut4, const float *scales, float *y);

/* ---- ESP32-P4 PIE-128 int8 4-bit GEMV path (group=128) ----------------- */
void nd_cq_quant_xh_s8(const float *xh, uint32_t in_pad, uint32_t group,
                       int8_t *xh_i8, float *scales);

void nd_cq_gemv_mhc_phi_s8(const nd_cact *c,
                           const nd_tensor *t_pre,  const void *b_pre,  uint32_t r_pre,  uint32_t n_pre,  float *y_pre,
                           const nd_tensor *t_post, const void *b_post, uint32_t r_post, uint32_t n_post, float *y_post,
                           const nd_tensor *t_res,  const void *b_res,  uint32_t r_res,  uint32_t n_res,  float *y_res,
                           const int8_t *xh_i8, const float *xh_scales);

/* A quad table (one byte -> one lookup -> four weights) was tried and removed:
 * it issues fewer instructions but forces group-outer iteration, which uses
 * only 32 bytes of every 64-byte cache line and measured 38% slower on the
 * ESP32-S3. The pair table above is the faster of the two.
 */

/* y[i] = W[ids[i]] . x, for a prepared activation. Used to score only the
 * tokens a grammar currently permits instead of the whole 8192-row vocabulary. */
void nd_cq_gemv_gather(const nd_cact *c, const nd_tensor *t, const void *blob,
                              const float *xh, const uint32_t *ids, uint32_t n,
                              float *y);

/* Reconstruct one dequantised output row into `w` (shape[1] floats).
 * Used for validation and for the engram tables, which are gathered by row
 * rather than streamed as a matvec. `scratch` holds in_pad floats. */
void nd_cq_dequant_row(const nd_cact *c, const nd_tensor *t, const void *blob,
                       uint32_t row, float *scratch, float *w);

#ifdef __cplusplus
}
#endif
#endif /* ND_QUANT_H */
