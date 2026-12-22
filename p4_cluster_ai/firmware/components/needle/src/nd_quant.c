#include "nd_quant.h"
#include "nd_pie_p4.h"

#include <math.h>
#include <string.h>

float nd_f16_slow(uint16_t h)
{
    uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
    uint32_t exp  = (h >> 10) & 0x1Fu;
    uint32_t man  = h & 0x3FFu;
    uint32_t bits;

    if (exp == 0) {
        if (man == 0) {
            bits = sign; /* +-0 */
        } else {
            /* Subnormal: renormalise into a float32 exponent. */
            exp = 127 - 15 + 1;
            while ((man & 0x400u) == 0) {
                man <<= 1;
                exp--;
            }
            man &= 0x3FFu;
            bits = sign | (exp << 23) | (man << 13);
        }
    } else if (exp == 0x1F) {
        bits = sign | 0x7F800000u | (man << 13); /* inf / nan */
    } else {
        bits = sign | ((exp + 127 - 15) << 23) | (man << 13);
    }

    {
        float f;
        memcpy(&f, &bits, 4);
        return f;
    }
}

ND_HOT void nd_fwht(float *x, uint32_t n)
{
    uint32_t len;

    for (len = 1; len < n; len <<= 1) {
        uint32_t i;
        for (i = 0; i < n; i += len << 1) {
            uint32_t j;
            for (j = i; j < i + len; j++) {
                float a = x[j];
                float b = x[j + len];
                x[j]       = a + b;
                x[j + len] = a - b;
            }
        }
    }
}

uint32_t nd_cq_scratch(const nd_tensor *t)
{
    return nd_cq_in_pad(t);
}

void nd_cq_prepare(const nd_tensor *t, const float *x, float *xh)
{
    uint32_t in_pad = nd_cq_in_pad(t);
    uint32_t g      = t->group;
    uint32_t ngroup = in_pad / g;
    float    scale  = 1.0f / sqrtf((float)g);
    uint32_t gi;

    memcpy(xh, x, t->shape[1] * sizeof(float));
    if (in_pad > t->shape[1])
        memset(xh + t->shape[1], 0, (in_pad - t->shape[1]) * sizeof(float));

    for (gi = 0; gi < ngroup; gi++) {
        float   *blk = xh + (size_t)gi * g;
        uint32_t j;
        nd_fwht(blk, g);
        for (j = 0; j < g; j++)
            blk[j] *= scale;
    }
}

typedef struct {
    const uint8_t  *packed;
    const uint16_t *norms;
    const float    *xh, *cb;
    float          *y;
    uint32_t        ngroup, g, bits, rowbytes, base;
} gemv_ctx;

/* Sum over one group of cb[idx] * xh[j], for the common packings.
 * Indices are an LSB-first bitstream per row: index k occupies bits
 * [k*bits, (k+1)*bits). */
static ND_HOT float dot_group(const uint8_t *p, uint32_t bit_off, uint32_t bits,
                       uint32_t g, const float *cb, const float *xh)
{
    float    s = 0.0f;
    uint32_t j;

    /* Four independent accumulators: a single running sum serialises on the
     * FPU's add latency, which dominates this loop on an LX7. */
    if (bits == 2 && (bit_off & 7u) == 0) {
        const uint8_t *q = p + (bit_off >> 3);
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (j = 0; j < g; j += 8) {
            uint8_t b0 = q[0], b1 = q[1];
            q += 2;
            s0 += cb[b0 & 3u]        * xh[j];
            s1 += cb[(b0 >> 2) & 3u] * xh[j + 1];
            s2 += cb[(b0 >> 4) & 3u] * xh[j + 2];
            s3 += cb[(b0 >> 6) & 3u] * xh[j + 3];
            s0 += cb[b1 & 3u]        * xh[j + 4];
            s1 += cb[(b1 >> 2) & 3u] * xh[j + 5];
            s2 += cb[(b1 >> 4) & 3u] * xh[j + 6];
            s3 += cb[(b1 >> 6) & 3u] * xh[j + 7];
        }
        return (s0 + s1) + (s2 + s3);
    }
    if (bits == 4 && (bit_off & 7u) == 0) {
        const uint8_t *q = p + (bit_off >> 3);
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (j = 0; j < g; j += 4) {
            uint8_t b0 = q[0], b1 = q[1];
            q += 2;
            s0 += cb[b0 & 15u] * xh[j];
            s1 += cb[b0 >> 4]  * xh[j + 1];
            s2 += cb[b1 & 15u] * xh[j + 2];
            s3 += cb[b1 >> 4]  * xh[j + 3];
        }
        return (s0 + s1) + (s2 + s3);
    }

    /* Generic bit reader (covers bits == 3, and any unaligned start). Only
     * fetches the second byte when the field actually straddles, so the last
     * index of the last row never reads past the blob. */
    for (j = 0; j < g; j++) {
        uint32_t b   = bit_off + j * bits;
        uint32_t byt = b >> 3;
        uint32_t sh  = b & 7u;
        uint32_t w   = p[byt];
        if (sh + bits > 8)
            w |= (uint32_t)p[byt + 1] << 8;
        s += cb[(w >> sh) & ((1u << bits) - 1u)] * xh[j];
    }
    return s;
}

/* Row-range variant. `base` shifts the tensor row that output i maps to, so
 * the mHC phi tensors (all 27 layers stacked into one tensor) can hand out a
 * per-layer slice and still be split across cores. */
static ND_HOT void gemv_rows_offset(void *vc, uint32_t i0, uint32_t i1)
{
    const gemv_ctx *c = (const gemv_ctx *)vc;
    uint32_t        i;

    for (i = i0; i < i1; i++) {
        uint32_t        r   = c->base + i;
        const uint8_t  *row = c->packed + (size_t)r * c->rowbytes;
        const uint16_t *nrm = c->norms + (size_t)r * c->ngroup;
        float           acc = 0.0f;
        uint32_t        gi;

        for (gi = 0; gi < c->ngroup; gi++)
            acc += nd_f16(nrm[gi]) *
                   dot_group(row, gi * c->g * c->bits, c->bits, c->g, c->cb,
                             c->xh + (size_t)gi * c->g);
        c->y[i] = acc;
    }
}

ND_HOT void nd_cq_gemv_rows(const nd_cact *c, const nd_tensor *t, const void *blob,
                     const float *xh, uint32_t r0, uint32_t nrows, float *y)
{
    const uint8_t *packed   = (const uint8_t *)blob;
    uint32_t       out      = t->shape[0];
    uint32_t       rowbytes = nd_cq_row_bytes(t);
    gemv_ctx       ctx;

    ctx.packed   = packed;
    ctx.norms    = (const uint16_t *)(const void *)(packed +
                       (size_t)out * rowbytes);
    ctx.xh       = xh;
    ctx.cb       = nd_cact_codebook(c, t->bits);
    ctx.y        = y;
    ctx.ngroup   = nd_cq_groups(t);
    ctx.g        = t->group;
    ctx.bits     = t->bits;
    ctx.rowbytes = rowbytes;
    ctx.base     = r0;

    nd_parallel_rows(gemv_rows_offset, &ctx, nrows);
}



static ND_HOT void gemv_rows_generic(void *vc, uint32_t r0, uint32_t r1)
{
    const gemv_ctx *c = (const gemv_ctx *)vc;
    uint32_t        r;

    for (r = r0; r < r1; r++) {
        const uint8_t  *row = c->packed + (size_t)r * c->rowbytes;
        const uint16_t *nrm = c->norms + (size_t)r * c->ngroup;
        float           acc = 0.0f;
        uint32_t        gi;

        for (gi = 0; gi < c->ngroup; gi++)
            acc += nd_f16(nrm[gi]) *
                   dot_group(row, gi * c->g * c->bits, c->bits, c->g, c->cb,
                             c->xh + (size_t)gi * c->g);
        c->y[r] = acc;
    }
}

ND_HOT void nd_cq_gemv_prepared(const nd_cact *c, const nd_tensor *t, const void *blob,
                         const float *xh, float *y)
{
    const uint8_t *packed   = (const uint8_t *)blob;
    uint32_t       out      = t->shape[0];
    uint32_t       rowbytes = nd_cq_row_bytes(t);
    gemv_ctx       ctx;

    ctx.packed   = packed;
    ctx.norms    = (const uint16_t *)(const void *)(packed +
                       (size_t)out * rowbytes);
    ctx.xh       = xh;
    ctx.cb       = nd_cact_codebook(c, t->bits);
    ctx.y        = y;
    ctx.ngroup   = nd_cq_groups(t);
    ctx.g        = t->group;
    ctx.bits     = t->bits;
    ctx.rowbytes = rowbytes;

    nd_parallel_rows(gemv_rows_generic, &ctx, out);
}

ND_HOT void nd_cq_lut_build(const nd_cact *c, const float *xh, uint32_t in_pad,
                            float *lut)
{
    const float *cb = nd_cact_codebook(c, 2);
    uint32_t     p;

    /* T[i0 | (i1 << 2)] = cb[i0]*xh[2p] + cb[i1]*xh[2p+1], matching the
     * LSB-first packing (the low 2 bits of a nibble are the earlier weight). */
    for (p = 0; p < in_pad / 2; p++) {
        float  x0 = xh[2 * p];
        float  x1 = xh[2 * p + 1];
        float  a0 = cb[0] * x0, a1 = cb[1] * x0, a2 = cb[2] * x0, a3 = cb[3] * x0;
        float  b0 = cb[0] * x1, b1 = cb[1] * x1, b2 = cb[2] * x1, b3 = cb[3] * x1;
        float *T  = lut + (size_t)p * 16;

        T[0]  = a0 + b0; T[1]  = a1 + b0; T[2]  = a2 + b0; T[3]  = a3 + b0;
        T[4]  = a0 + b1; T[5]  = a1 + b1; T[6]  = a2 + b1; T[7]  = a3 + b1;
        T[8]  = a0 + b2; T[9]  = a1 + b2; T[10] = a2 + b2; T[11] = a3 + b2;
        T[12] = a0 + b3; T[13] = a1 + b3; T[14] = a2 + b3; T[15] = a3 + b3;
    }
}

/* One group's contribution: 8 weights per iteration, four table lookups. */
static ND_HOT float dot_group_lut2(const uint8_t *q, const float *T, uint32_t g)
{
    float    s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    uint32_t j;

    for (j = 0; j < g; j += 8) {
        uint8_t b0 = q[0], b1 = q[1];
        q += 2;
        s0 += T[b0 & 15u];
        s1 += T[16 + (b0 >> 4)];
        s2 += T[32 + (b1 & 15u)];
        s3 += T[48 + (b1 >> 4)];
        T += 64;                      /* 4 pairs consumed */
    }
    return (s0 + s1) + (s2 + s3);
}

/* Default splitter: run everything on the calling thread. */
static void rows_serial(nd_row_fn fn, void *ctx, uint32_t nrows)
{
    fn(ctx, 0, nrows);
}

void (*nd_parallel_rows)(nd_row_fn fn, void *ctx, uint32_t nrows) = rows_serial;

typedef struct {
    const nd_tensor *t;
    const uint8_t   *packed;
    const uint16_t  *norms;
    const float     *lut;
    float           *y;
    uint32_t         ngroup, gbytes, gpairs, g, rowbytes;
} lut2_ctx;

static ND_HOT void lut2_rows(void *vc, uint32_t r0, uint32_t r1)
{
    const lut2_ctx *c = (const lut2_ctx *)vc;
    uint32_t        r;

    for (r = r0; r < r1; r++) {
        const uint8_t  *row = c->packed + (size_t)r * c->rowbytes;
        const uint16_t *nrm = c->norms + (size_t)r * c->ngroup;
        float           acc = 0.0f;
        uint32_t        gi;

        for (gi = 0; gi < c->ngroup; gi++)
            acc += nd_f16(nrm[gi]) *
                   dot_group_lut2(row + (size_t)gi * c->gbytes,
                                  c->lut + (size_t)gi * c->gpairs * 16, c->g);
        c->y[r] = acc;
    }
}

ND_HOT void nd_cq_gemv_lut2(const nd_tensor *t, const void *blob,
                            const float *lut, float *y)
{
    const uint8_t *packed   = (const uint8_t *)blob;
    uint32_t       out      = t->shape[0];
    uint32_t       g        = t->group;
    uint32_t       rowbytes = nd_cq_row_bytes(t);
    lut2_ctx       ctx;

    ctx.t        = t;
    ctx.packed   = packed;
    ctx.norms    = (const uint16_t *)(const void *)(packed +
                       (size_t)out * rowbytes);
    ctx.lut      = lut;
    ctx.y        = y;
    ctx.ngroup   = nd_cq_groups(t);
    ctx.g        = g;
    ctx.gbytes   = g / 4;              /* 2 bits per weight */
    ctx.gpairs   = g / 2;
    ctx.rowbytes = rowbytes;

    nd_parallel_rows(lut2_rows, &ctx, out);
}

/* ==========================================================================
 * ESP32-P4 Accelerated Kernels (int16 Quad-LUT + PIE-128 XespV SIMD)
 * ========================================================================== */

#if ND_USE_P4_PIE
int nd_pie_self_test(void)
{
    static int8_t  a128[128] __attribute__((aligned(16)));
    static int8_t  b128[128] __attribute__((aligned(16)));
    static int16_t p0[16]    __attribute__((aligned(16)));
    static int16_t p1[16]    __attribute__((aligned(16)));
    static int16_t qdst[256] __attribute__((aligned(16)));
    int32_t ref64 = 0, ref128 = 0, got64, got128;
    int i, hi, lo;

    for (i = 0; i < 128; i++) {
        a128[i] = (int8_t)((i * 37 - 63) & 0xFF);
        b128[i] = (int8_t)(((127 - i) * 19 - 91) & 0xFF);
        ref128 += (int32_t)a128[i] * (int32_t)b128[i];
        if (i < 64)
            ref64 += (int32_t)a128[i] * (int32_t)b128[i];
    }
    got64  = nd_pie_dot_s8_64(a128, b128);
    got128 = nd_pie_dot_s8_128(a128, b128);
    if (got64 != ref64)   return -1;
    if (got128 != ref128) return -2;

    for (i = 0; i < 16; i++) {
        p0[i] = (int16_t)(i * 700 - 5000);
        p1[i] = (int16_t)(i * -600 + 4000);
    }
    nd_pie_quad_build_s16(qdst, p0, p1);
    for (hi = 0; hi < 16; hi++) {
        for (lo = 0; lo < 16; lo++) {
            int16_t want = (int16_t)(p0[lo] + p1[hi]);
            if (qdst[hi * 16 + lo] != want)
                return -3;
        }
    }
    /* Verify dual-head GQA dot product */
    {
        int32_t out2[2] = {0, 0};
        int32_t ref_b = 0;
        for (i = 0; i < 64; i++)
            ref_b += (int32_t)a128[i] * (int32_t)b128[64 + i];
        nd_pie_dot_s8_64_x2(a128, b128, b128 + 64, out2);
        if (out2[0] != ref64 || out2[1] != ref_b)
            return -4;
    }
    /* Verify zero-spill quad-LUT group dot */
    {
        static uint8_t  qbytes[32] __attribute__((aligned(4)));
        static int16_t  qtbl[32 * 256];
        int32_t ref_q = 0, got_q;
        for (i = 0; i < 32; i++) {
            qbytes[i] = (uint8_t)((i * 53 + 17) & 0xFF);
            for (lo = 0; lo < 256; lo++)
                qtbl[i * 256 + lo] = (int16_t)(((i * 31 + lo * 13) & 0x3FF) - 512);
            ref_q += qtbl[i * 256 + qbytes[i]];
        }
        got_q = nd_quad_dot_i16_128(qbytes, qtbl);
        if (got_q != ref_q)
            return -5;
    }
    return 0;
}
#endif

typedef struct {
    const float *cb;
    const float *xh;
    int16_t     *lut4;
    float       *scales;
    uint32_t     group;
    uint32_t     gquads;
} lut4_build_ctx;

/* Per-group scratch (max 4 groups for d_model=512 -> 16 KB BSS, zero stack) */
static float s_pf_buf[4][64 * 16];

static ND_HOT void lut4_build_worker(void *vc, uint32_t g0, uint32_t g1)
{
    const lut4_build_ctx *c = (const lut4_build_ctx *)vc;
    const float *cb = c->cb;
    uint32_t group  = c->group;
    uint32_t gquads = c->gquads;
    uint32_t gi;

    for (gi = g0; gi < g1; gi++) {
        const float *xg    = c->xh + (size_t)gi * group;
        float       *pf    = s_pf_buf[gi & 3u];
        float        max_p = 0.0f;
        uint32_t     p, k, q;

        for (p = 0; p < group / 2; p++) {
            float  x0 = xg[2 * p];
            float  x1 = xg[2 * p + 1];
            float  a0 = cb[0] * x0, a1 = cb[1] * x0, a2 = cb[2] * x0, a3 = cb[3] * x0;
            float  b0 = cb[0] * x1, b1 = cb[1] * x1, b2 = cb[2] * x1, b3 = cb[3] * x1;
            float *T  = pf + (size_t)p * 16;

            T[0]  = a0 + b0; T[1]  = a1 + b0; T[2]  = a2 + b0; T[3]  = a3 + b0;
            T[4]  = a0 + b1; T[5]  = a1 + b1; T[6]  = a2 + b1; T[7]  = a3 + b1;
            T[8]  = a0 + b2; T[9]  = a1 + b2; T[10] = a2 + b2; T[11] = a3 + b2;
            T[12] = a0 + b3; T[13] = a1 + b3; T[14] = a2 + b3; T[15] = a3 + b3;
            for (k = 0; k < 16; k++) {
                float av = fabsf(T[k]);
                if (av > max_p) max_p = av;
            }
        }

        {
            float scale   = (max_p > 0.0f) ? (max_p / 16380.0f) : 1.0f;
            float inv     = (max_p > 0.0f) ? (16380.0f / max_p) : 0.0f;
            c->scales[gi] = scale;

            for (q = 0; q < gquads; q++) {
                int16_t p0[16] __attribute__((aligned(16)));
                int16_t p1[16] __attribute__((aligned(16)));
                const float *f0 = pf + (size_t)(2 * q) * 16;
                const float *f1 = pf + (size_t)(2 * q + 1) * 16;
                int16_t *dst = c->lut4 + ((size_t)gi * gquads + q) * 256;

                for (k = 0; k < 16; k++) {
                    p0[k] = (int16_t)nd_f2i(f0[k] * inv);
                    p1[k] = (int16_t)nd_f2i(f1[k] * inv);
                }
#if ND_USE_P4_PIE
                nd_pie_quad_build_s16(dst, p0, p1);
#else
                {
                    uint32_t hi, lo;
                    for (hi = 0; hi < 16; hi++) {
                        int16_t v1 = p1[hi];
                        int16_t *row = dst + hi * 16;
                        for (lo = 0; lo < 16; lo++)
                            row[lo] = (int16_t)(p0[lo] + v1);
                    }
                }
#endif
            }
        }
    }
}

ND_HOT void nd_cq_lut4_build_i16(const nd_cact *c, const float *xh,
                                 uint32_t in_pad, uint32_t group,
                                 int16_t *lut4, float *scales)
{
    uint32_t ngroup = in_pad / group;
    lut4_build_ctx ctx;
    ctx.cb     = nd_cact_codebook(c, 2);
    ctx.xh     = xh;
    ctx.lut4   = lut4;
    ctx.scales = scales;
    ctx.group  = group;
    ctx.gquads = group / 4;
    if (ngroup <= 4)
        nd_parallel_rows(lut4_build_worker, &ctx, ngroup);
    else
        lut4_build_worker(&ctx, 0, ngroup);
}

#if !ND_USE_P4_PIE
/* 128-weight group = 32 bytes = 8 uint32_t words -> 32 int16 table lookups! */
static ND_HOT int32_t dot_group_quad_i16_128(const uint8_t *q, const int16_t *T)
{
    const uint32_t *qw = (const uint32_t *)(const void *)q;
    int32_t         s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    uint32_t        k;

    for (k = 0; k < 8; k++) {
        uint32_t w = qw[k];
        s0 += T[        (w        & 0xFFu)];
        s1 += T[256  + ((w >>  8) & 0xFFu)];
        s2 += T[512  + ((w >> 16) & 0xFFu)];
        s3 += T[768  +  (w >> 24)];
        T += 1024;
    }
    return (s0 + s1) + (s2 + s3);
}
#endif

typedef struct {
    const uint8_t  *packed;
    const uint16_t *norms;
    const int16_t  *lut4;
    const float    *scales;
    float          *y;
    uint32_t        ngroup, gbytes, gquads, rowbytes;
} lut4_i16_ctx;

static ND_HOT void lut4_i16_rows(void *vc, uint32_t r0, uint32_t r1)
{
    const lut4_i16_ctx *c = (const lut4_i16_ctx *)vc;
    uint32_t            r;

    for (r = r0; r < r1; r++) {
        const uint8_t  *row = c->packed + (size_t)r * c->rowbytes;
        const uint16_t *nrm = c->norms + (size_t)r * c->ngroup;
        float           acc = 0.0f;
        uint32_t        gi;

        for (gi = 0; gi < c->ngroup; gi++) {
#if ND_USE_P4_PIE
            int32_t sum = nd_quad_dot_i16_128(
                row + (size_t)gi * c->gbytes,
                c->lut4 + (size_t)gi * c->gquads * 256);
#else
            int32_t sum = dot_group_quad_i16_128(
                row + (size_t)gi * c->gbytes,
                c->lut4 + (size_t)gi * c->gquads * 256);
#endif
            acc += (nd_f16(nrm[gi]) * c->scales[gi]) * (float)sum;
        }
        c->y[r] = acc;
    }
}

ND_HOT void nd_cq_gemv_lut4_i16(const nd_tensor *t, const void *blob,
                                const int16_t *lut4, const float *scales, float *y)
{
    const uint8_t *packed   = (const uint8_t *)blob;
    uint32_t       out      = t->shape[0];
    uint32_t       g        = t->group;
    uint32_t       rowbytes = nd_cq_row_bytes(t);
    lut4_i16_ctx   ctx;

    ctx.packed   = packed;
    ctx.norms    = (const uint16_t *)(const void *)(packed + (size_t)out * rowbytes);
    ctx.lut4     = lut4;
    ctx.scales   = scales;
    ctx.y        = y;
    ctx.ngroup   = nd_cq_groups(t);
    ctx.gbytes   = g / 4;
    ctx.gquads   = g / 4;
    ctx.rowbytes = rowbytes;

    nd_parallel_rows(lut4_i16_rows, &ctx, out);
}

/* ---- PIE-128 int8 4-bit GEMV (mHC phi + vocabulary gather) ------------- */
static uint16_t s_cb4_i8x2[256];
static float    s_cb4_scale = 0.0f;
static const float *s_cb4_src = NULL;

static void ensure_cb4_table(const float *cb4)
{
    if (s_cb4_src == cb4 && s_cb4_scale > 0.0f)
        return;
    {
        float mx = 0.0f;
        int8_t q[16];
        int i, lo, hi;
        for (i = 0; i < 16; i++) {
            float a = fabsf(cb4[i]);
            if (a > mx) mx = a;
        }
        s_cb4_scale = (mx > 0.0f) ? (mx / 127.0f) : 1.0f;
        for (i = 0; i < 16; i++) {
            float v = cb4[i] / s_cb4_scale;
            if (v > 127.0f) v = 127.0f;
            if (v < -127.0f) v = -127.0f;
            q[i] = (int8_t)nd_f2i(v);
        }
        for (hi = 0; hi < 16; hi++) {
            for (lo = 0; lo < 16; lo++) {
                s_cb4_i8x2[(hi << 4) | lo] =
                    (uint16_t)((uint8_t)q[lo]) | ((uint16_t)((uint8_t)q[hi]) << 8);
            }
        }
        s_cb4_src = cb4;
    }
}

ND_HOT void nd_cq_quant_xh_s8(const float *xh, uint32_t in_pad, uint32_t group,
                              int8_t *xh_i8, float *scales)
{
    uint32_t ngroup = in_pad / group;
    uint32_t gi, j;
    for (gi = 0; gi < ngroup; gi++) {
        const float *src = xh + (size_t)gi * group;
        int8_t      *dst = xh_i8 + (size_t)gi * group;
        float        mx  = 0.0f;
        for (j = 0; j < group; j++) {
            float a = fabsf(src[j]);
            if (a > mx) mx = a;
        }
        {
            float sc  = (mx > 0.0f) ? (mx / 127.0f) : 1.0f;
            float inv = (mx > 0.0f) ? (127.0f / mx) : 0.0f;
            scales[gi] = sc;
            for (j = 0; j < group; j++)
                dst[j] = (int8_t)nd_f2i(src[j] * inv);
        }
    }
}

static ND_HOT float dot_row_4bit_s8_128(const uint8_t *row, const uint16_t *nrm,
                                        uint32_t ngroup, const int8_t *xh_i8,
                                        const float *xh_scales)
{
    int8_t   wbuf[128] __attribute__((aligned(16)));
    uint16_t *w16 = (uint16_t *)(void *)wbuf;
    float    acc  = 0.0f;
    uint32_t gi, k;

    for (gi = 0; gi < ngroup; gi++) {
        const uint8_t *q = row + (size_t)gi * 64;
        for (k = 0; k < 64; k += 4) {
            w16[k]     = s_cb4_i8x2[q[k]];
            w16[k + 1] = s_cb4_i8x2[q[k + 1]];
            w16[k + 2] = s_cb4_i8x2[q[k + 2]];
            w16[k + 3] = s_cb4_i8x2[q[k + 3]];
        }
#if ND_USE_P4_PIE
        {
            int32_t d = nd_pie_dot_s8_128(wbuf, xh_i8 + (size_t)gi * 128);
            acc += (nd_f16(nrm[gi]) * xh_scales[gi]) * (float)d;
        }
#else
        {
            int32_t d = 0;
            const int8_t *xg = xh_i8 + (size_t)gi * 128;
            for (k = 0; k < 128; k++) d += (int32_t)wbuf[k] * (int32_t)xg[k];
            acc += (nd_f16(nrm[gi]) * xh_scales[gi]) * (float)d;
        }
#endif
    }
    return acc * s_cb4_scale;
}

typedef struct {
    const uint8_t  *p_pre, *p_post, *p_res;
    const uint16_t *n_pre, *n_post, *n_res;
    uint32_t        r_pre, n_pre_cnt, r_post, n_post_cnt, r_res, n_res_cnt;
    uint32_t        ngroup, rowbytes;
    const int8_t   *xh_i8;
    const float    *xh_scales;
    float          *y_pre, *y_post, *y_res;
} mhc_phi_ctx;

static ND_HOT void mhc_phi_worker(void *vc, uint32_t i0, uint32_t i1)
{
    const mhc_phi_ctx *c = (const mhc_phi_ctx *)vc;
    uint32_t           i;
    uint32_t           c0 = c->n_pre_cnt;
    uint32_t           c1 = c0 + c->n_post_cnt;

    for (i = i0; i < i1; i++) {
        if (i < c0) {
            uint32_t r = c->r_pre + i;
            c->y_pre[i] = dot_row_4bit_s8_128(
                c->p_pre + (size_t)r * c->rowbytes,
                c->n_pre + (size_t)r * c->ngroup,
                c->ngroup, c->xh_i8, c->xh_scales);
        } else if (i < c1) {
            uint32_t idx = i - c0;
            uint32_t r = c->r_post + idx;
            c->y_post[idx] = dot_row_4bit_s8_128(
                c->p_post + (size_t)r * c->rowbytes,
                c->n_post + (size_t)r * c->ngroup,
                c->ngroup, c->xh_i8, c->xh_scales);
        } else {
            uint32_t idx = i - c1;
            uint32_t r = c->r_res + idx;
            c->y_res[idx] = dot_row_4bit_s8_128(
                c->p_res + (size_t)r * c->rowbytes,
                c->n_res + (size_t)r * c->ngroup,
                c->ngroup, c->xh_i8, c->xh_scales);
        }
    }
}

ND_HOT void nd_cq_gemv_mhc_phi_s8(const nd_cact *c,
                           const nd_tensor *t_pre,  const void *b_pre,  uint32_t r_pre,  uint32_t n_pre,  float *y_pre,
                           const nd_tensor *t_post, const void *b_post, uint32_t r_post, uint32_t n_post, float *y_post,
                           const nd_tensor *t_res,  const void *b_res,  uint32_t r_res,  uint32_t n_res,  float *y_res,
                           const int8_t *xh_i8, const float *xh_scales)
{
    uint32_t rowbytes = nd_cq_row_bytes(t_pre);
    mhc_phi_ctx ctx;

    ensure_cb4_table(nd_cact_codebook(c, 4));
    ctx.p_pre      = (const uint8_t *)b_pre;
    ctx.n_pre      = (const uint16_t *)(const void *)(ctx.p_pre + (size_t)t_pre->shape[0] * rowbytes);
    ctx.p_post     = (const uint8_t *)b_post;
    ctx.n_post     = (const uint16_t *)(const void *)(ctx.p_post + (size_t)t_post->shape[0] * rowbytes);
    ctx.p_res      = (const uint8_t *)b_res;
    ctx.n_res      = (const uint16_t *)(const void *)(ctx.p_res + (size_t)t_res->shape[0] * rowbytes);
    ctx.r_pre      = r_pre;  ctx.n_pre_cnt  = n_pre;
    ctx.r_post     = r_post; ctx.n_post_cnt = n_post;
    ctx.r_res      = r_res;  ctx.n_res_cnt  = n_res;
    ctx.ngroup     = nd_cq_groups(t_pre);
    ctx.rowbytes   = rowbytes;
    ctx.xh_i8      = xh_i8;
    ctx.xh_scales  = xh_scales;
    ctx.y_pre      = y_pre;
    ctx.y_post     = y_post;
    ctx.y_res      = y_res;

    nd_parallel_rows(mhc_phi_worker, &ctx, n_pre + n_post + n_res);
}

ND_HOT void nd_cq_gemv_gather(const nd_cact *c, const nd_tensor *t, const void *blob,
                              const float *xh, const uint32_t *ids, uint32_t n,
                              float *y)
{
    const uint8_t  *packed   = (const uint8_t *)blob;
    uint32_t        out      = t->shape[0];
    uint32_t        g        = t->group;
    uint32_t        ngroup   = nd_cq_groups(t);
    uint32_t        rowbytes = nd_cq_row_bytes(t);
    const uint16_t *norms    = (const uint16_t *)(const void *)(packed +
                                (size_t)out * rowbytes);
    const float    *cb       = nd_cact_codebook(c, t->bits);
    uint32_t        i;

#if ND_USE_P4_PIE
    if (t->bits == 4 && g == 128 && ngroup <= 16) {
        static int8_t xh_i8[2048] __attribute__((aligned(16)));
        float  xh_sc[16];
        ensure_cb4_table(cb);
        nd_cq_quant_xh_s8(xh, ngroup * 128, 128, xh_i8, xh_sc);
        for (i = 0; i < n; i++) {
            const uint8_t  *row = packed + (size_t)ids[i] * rowbytes;
            const uint16_t *nrm = norms + (size_t)ids[i] * ngroup;
            y[i] = dot_row_4bit_s8_128(row, nrm, ngroup, xh_i8, xh_sc);
        }
        return;
    }
#endif

    for (i = 0; i < n; i++) {
        const uint8_t  *row = packed + (size_t)ids[i] * rowbytes;
        const uint16_t *nrm = norms + (size_t)ids[i] * ngroup;
        float           acc = 0.0f;
        uint32_t        gi;

        for (gi = 0; gi < ngroup; gi++)
            acc += nd_f16(nrm[gi]) *
                   dot_group(row, gi * g * t->bits, t->bits, g, cb,
                             xh + (size_t)gi * g);
        y[i] = acc;
    }
}

void nd_cq_gemv(const nd_cact *c, const nd_tensor *t, const void *blob,
                const float *x, float *scratch, float *y)
{
    nd_cq_prepare(t, x, scratch);
    nd_cq_gemv_prepared(c, t, blob, scratch, y);
}

void nd_cq_dequant_row(const nd_cact *c, const nd_tensor *t, const void *blob,
                       uint32_t row, float *scratch, float *w)
{
    const uint8_t  *packed   = (const uint8_t *)blob;
    uint32_t        out      = t->shape[0];
    uint32_t        g        = t->group;
    uint32_t        ngroup   = nd_cq_groups(t);
    uint32_t        rowbytes = nd_cq_row_bytes(t);
    const uint16_t *norms    = (const uint16_t *)(const void *)(packed +
                                (size_t)out * rowbytes);
    const float    *cb       = nd_cact_codebook(c, t->bits);
    const uint8_t  *p        = packed + (size_t)row * rowbytes;
    const uint16_t *nrm      = norms + (size_t)row * ngroup;
    float           scale    = 1.0f / sqrtf((float)g);
    uint32_t        gi;

    for (gi = 0; gi < ngroup; gi++) {
        float   *blk    = scratch + (size_t)gi * g;
        float    norm   = nd_f16(nrm[gi]);
        uint32_t bit_off = gi * g * t->bits;
        uint32_t j;

        for (j = 0; j < g; j++) {
            uint32_t b   = bit_off + j * t->bits;
            uint32_t byt = b >> 3;
            uint32_t sh  = b & 7u;
            uint32_t v   = p[byt];
            if (sh + t->bits > 8)
                v |= (uint32_t)p[byt + 1] << 8;
            blk[j] = cb[(v >> sh) & ((1u << t->bits) - 1u)] * norm;
        }
        nd_fwht(blk, g);
        for (j = 0; j < g; j++)
            blk[j] *= scale;
    }
    memcpy(w, scratch, t->shape[1] * sizeof(float));
}
