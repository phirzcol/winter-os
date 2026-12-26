/*
 * e3d private: the engine's SIMD code (the P4's 128-bit integer unit).
 * Included by e3d_simd_pie.c and e3d_simd_espv.c, each compiled for one chip
 * generation (see e3d_simd.h), with E3D_SIMD_NAME set. The arithmetic of
 * simd_light is light_batch_c's in e3d_render.c.
 */

static const int16_t lb_one[8] __attribute__((aligned(16))) = {
    16384, 16384, 16384, 16384, 16384, 16384, 16384, 16384 };

/* PIE takes its integer operands only in x8-x15, hence the register variables. Each step
 * of 8 normals walks the 3 normal arrays and the 6 nl arrays by the stride
 * of one array. */
E3D_FAST static void simd_light(const int16_t *qn, int16_t *nl, int np, const int16_t *K, int shin)
{
    int16_t ds[16] __attribute__((aligned(16)));   /* kd, then the highlight base / power */
    register int sh __asm__("a1") = 14;
    register int st __asm__("a0") = np * (int)sizeof(int16_t);
    __asm__ volatile("esp.movx.w.sar %0" : : "r"(sh));
    for (int i = 0; i < np; i += 8) {
        register const int16_t *pk __asm__("a2") = K;
        register const int16_t *pn __asm__("a3") = qn + i;
        register int16_t *pl __asm__("a4") = nl + i;
        register int16_t *pd __asm__("a5") = ds;
        __asm__ volatile(
            "esp.vld.128.ip q7, %[k], 16\n\t"
            "esp.vld.128.ip q6, %[k], 0\n\t"
            "esp.vld.128.xp q0, %[n], %[st]\n\t"
            "esp.vld.128.xp q1, %[n], %[st]\n\t"
            "esp.vld.128.xp q2, %[n], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q7, 0\n\t"
            "esp.vsmulas.s16.qacc q1, q7, 1\n\t"
            "esp.vsmulas.s16.qacc q2, q7, 2\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q7, 3\n\t"
            "esp.vsmulas.s16.qacc q1, q7, 4\n\t"
            "esp.vsmulas.s16.qacc q2, q7, 5\n\t"
            "esp.srcmb.s16.qacc q4, %[sh], 1\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q7, 6\n\t"
            "esp.vsmulas.s16.qacc q1, q7, 7\n\t"
            "esp.vsmulas.s16.qacc q2, q6, 0\n\t"
            "esp.srcmb.s16.qacc q5, %[sh], 1\n\t"
            "esp.vld.128.xp q0, %[l], %[st]\n\t"
            "esp.vld.128.xp q1, %[l], %[st]\n\t"
            "esp.vld.128.xp q2, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vmulas.s16.qacc q3, q0\n\t"
            "esp.vmulas.s16.qacc q4, q1\n\t"
            "esp.vmulas.s16.qacc q5, q2\n\t"
            "esp.srcmb.s16.qacc q0, %[sh], 1\n\t"
            "esp.vld.128.xp q1, %[l], %[st]\n\t"
            "esp.vld.128.xp q2, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vmulas.s16.qacc q3, q1\n\t"
            "esp.vmulas.s16.qacc q4, q2\n\t"
            "esp.vld.128.xp q1, %[l], %[st]\n\t"
            "esp.vmulas.s16.qacc q5, q1\n\t"
            "esp.srcmb.s16.qacc q1, %[sh], 1\n\t"
            "esp.zero.q q2\n\t"
            "esp.vmax.s16 q0, q0, q2\n\t"
            "esp.vcmp.gt.s16 q3, q0, q2\n\t"
            "esp.vmax.s16 q1, q1, q2\n\t"
            "esp.andq q1, q1, q3\n\t"
            "esp.vst.128.ip q0, %[d], 16\n\t"
            "esp.vst.128.ip q1, %[d], 0"
            : [k] "+r"(pk), [n] "+r"(pn), [l] "+r"(pl), [d] "+r"(pd)
            : [st] "r"(st), [sh] "r"(sh)
            : "memory");
        register const int16_t *po __asm__("a3") = lb_one;
        __asm__ volatile(
            "esp.vld.128.ip q1, %[d], 0\n\t"
            "esp.vld.128.ip q2, %[o], 0\n\t"
            "mv t0, %[n]\n"
            "1:\n\t"
            "andi t1, t0, 1\n\t"
            "beqz t1, 2f\n\t"
            "esp.vmul.s16 q2, q2, q1\n"
            "2:\n\t"
            "srli t0, t0, 1\n\t"
            "beqz t0, 3f\n\t"
            "esp.vmul.s16 q1, q1, q1\n\t"
            "j 1b\n"
            "3:\n\t"
            "esp.vst.128.ip q2, %[d], 0"
            : [d] "+r"(pd), [o] "+r"(po)
            : [n] "r"(shin)
            : "t0", "t1", "memory");
        pk = K + 8;
        pd = ds;
        pl = nl + i;
        __asm__ volatile(
            "esp.vld.128.ip q6, %[k], 0\n\t"
            "esp.vld.128.ip q0, %[d], 16\n\t"
            "esp.vld.128.ip q1, %[d], 0\n\t"
            "esp.vld.128.ip q2, %[o], 0\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q6, 1\n\t"
            "esp.vsmulas.s16.qacc q2, q6, 7\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q6, 2\n\t"
            "esp.vsmulas.s16.qacc q2, q6, 7\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q0, q6, 3\n\t"
            "esp.vsmulas.s16.qacc q2, q6, 7\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q1, q6, 4\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q1, q6, 5\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]\n\t"
            "esp.zero.qacc\n\t"
            "esp.vsmulas.s16.qacc q1, q6, 6\n\t"
            "esp.srcmb.s16.qacc q3, %[sh], 1\n\t"
            "esp.vst.128.xp q3, %[l], %[st]"
            : [k] "+r"(pk), [d] "+r"(pd), [l] "+r"(pl), [o] "+r"(po)
            : [st] "r"(st), [sh] "r"(sh)
            : "memory");
    }
}

/* fill / copy: dst (and src) 16-byte aligned, n a multiple of 64 */
E3D_FAST static void simd_fill64(void *dst, uint32_t v, size_t n)
{
    uint32_t vv[4] __attribute__((aligned(16))) = { v, v, v, v };
    const uint32_t *pv = vv;
    __asm__ volatile("esp.vld.128.ip q0, %0, 0" : "+r"(pv) : "m"(vv) : "memory");
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("esp.vst.128.ip q0, %0, 16\n\t"
                         "esp.vst.128.ip q0, %0, 16\n\t"
                         "esp.vst.128.ip q0, %0, 16\n\t"
                         "esp.vst.128.ip q0, %0, 16"
                         : "+r"(dst) : : "memory");
}

E3D_FAST static void simd_copy64(void *dst, const void *src, size_t n)
{
    for (size_t i = 0; i < n; i += 64)
        __asm__ volatile("esp.vld.128.ip q0, %0, 16\n\t"
                         "esp.vld.128.ip q1, %0, 16\n\t"
                         "esp.vld.128.ip q2, %0, 16\n\t"
                         "esp.vld.128.ip q3, %0, 16\n\t"
                         "esp.vst.128.ip q0, %1, 16\n\t"
                         "esp.vst.128.ip q1, %1, 16\n\t"
                         "esp.vst.128.ip q2, %1, 16\n\t"
                         "esp.vst.128.ip q3, %1, 16"
                         : "+r"(src), "+r"(dst) : : "memory");
}

/* 1-cycle 2x horizontal RGB565 upscale via esp.vzip.16 (16 src px -> 32 dst px per loop!)
 * Requires: dst and src 16-byte aligned, src_px > 0 and multiple of 8. */
E3D_FAST static void simd_stretch2x(uint16_t *dst, const uint16_t *src, int src_px)
{
    register uint16_t       *rd __asm__("a0") = dst;
    register const uint16_t *rs __asm__("a1") = src;
    register int             n16 __asm__("a2") = src_px >> 4;
    if (n16 > 0) {
        __asm__ volatile(
            "1:\n\t"
            "esp.vld.128.ip q0, %[s], 16\n\t"
            "esp.vld.128.ip q2, %[s], 16\n\t"
            "esp.orq        q1, q0, q0\n\t"
            "esp.orq        q3, q2, q2\n\t"
            "esp.vzip.16    q0, q1\n\t"
            "esp.vzip.16    q2, q3\n\t"
            "esp.vst.128.ip q0, %[d], 16\n\t"
            "esp.vst.128.ip q1, %[d], 16\n\t"
            "esp.vst.128.ip q2, %[d], 16\n\t"
            "esp.vst.128.ip q3, %[d], 16\n\t"
            "addi           %[n], %[n], -1\n\t"
            "bnez           %[n], 1b"
            : [d] "+r"(rd), [s] "+r"(rs), [n] "+r"(n16)
            :
            : "memory");
    }
    if (src_px & 8) {
        __asm__ volatile(
            "esp.vld.128.ip q0, %[s], 16\n\t"
            "esp.orq        q1, q0, q0\n\t"
            "esp.vzip.16    q0, q1\n\t"
            "esp.vst.128.ip q0, %[d], 16\n\t"
            "esp.vst.128.ip q1, %[d], 16"
            : [d] "+r"(rd), [s] "+r"(rs)
            :
            : "memory");
    }
}

/* Constants for 8-wide 128-bit RGB565 darkening & fog blending */
static const uint16_t k_rgb_cst[56] __attribute__((aligned(16))) = {
    0x001Fu, 0x001Fu, 0x001Fu, 0x001Fu, 0x001Fu, 0x001Fu, 0x001Fu, 0x001Fu, /* [ 0] B mask */
    0x003Fu, 0x003Fu, 0x003Fu, 0x003Fu, 0x003Fu, 0x003Fu, 0x003Fu, 0x003Fu, /* [ 8] G mask */
    1u,      1u,      1u,      1u,      1u,      1u,      1u,      1u,      /* [16] >>5 via vmul.u16 */
    1024u,   1024u,   1024u,   1024u,   1024u,   1024u,   1024u,   1024u,   /* [24] <<5 via vmul.u16 */
    0x003Eu, 0x003Eu, 0x003Eu, 0x003Eu, 0x003Eu, 0x003Eu, 0x003Eu, 0x003Eu, /* [32] 2*R even mask */
    32768u,  32768u,  32768u,  32768u,  32768u,  32768u,  32768u,  32768u,  /* [40] <<10 via vmul.u16 */
    32u,     32u,     32u,     32u,     32u,     32u,     32u,     32u,     /* [48] 32 for (32 - f) */
};

/* 8-pixel-wide 128-bit uniform RGB565 darken: c = (c * factor) >> 5, factor in 0..32.
 * Bit-exact to scalar RGB565 channel scaling. dst 16-byte aligned, n_px multiple of 8. */
E3D_FAST static void simd_darken_u(uint16_t *dst, int n_px, int factor)
{
    int n8 = n_px >> 3;
    if (n8 <= 0) return;
    uint16_t fv = (uint16_t)factor;
    uint16_t fvec[8] __attribute__((aligned(16))) = { fv, fv, fv, fv, fv, fv, fv, fv };
    register uint16_t       *rp  __asm__("a0") = dst;
    register const uint16_t *rc  __asm__("a1") = k_rgb_cst;
    register int             rn  __asm__("a2") = n8;
    register const uint16_t *rf  __asm__("a3") = fvec;
    register int             rsh __asm__("a4") = 5;
    __asm__ volatile(
        "esp.movx.w.sar %[sh]\n\t"
        "esp.vld.128.ip q4, %[f], 0\n\t"
        "esp.vld.128.ip q5, %[c], 16\n\t"
        "esp.vld.128.ip q6, %[c], 16\n\t"
        "esp.vld.128.ip q7, %[c], 16\n\t"
        "1:\n\t"
        "esp.vld.128.ip q0, %[p], 0\n\t"
        "esp.andq       q1, q0, q5\n\t"
        "esp.vmul.u16   q1, q1, q4\n\t"
        "esp.vmul.u16   q2, q0, q7\n\t"
        "esp.andq       q3, q2, q6\n\t"
        "esp.vmul.u16   q3, q3, q4\n\t"
        "esp.vld.128.ip q0, %[c], 16\n\t"
        "esp.vmul.u16   q3, q3, q0\n\t"
        "esp.orq        q1, q1, q3\n\t"
        "esp.vmul.u16   q2, q2, q7\n\t"
        "esp.vld.128.ip q0, %[c], 16\n\t"
        "esp.andq       q2, q2, q0\n\t"
        "esp.vmul.u16   q2, q2, q4\n\t"
        "esp.andq       q2, q2, q0\n\t"
        "esp.vld.128.ip q0, %[c], -32\n\t"
        "esp.vmul.u16   q2, q2, q0\n\t"
        "esp.orq        q1, q1, q2\n\t"
        "esp.vst.128.ip q1, %[p], 16\n\t"
        "addi           %[n], %[n], -1\n\t"
        "bnez           %[n], 1b"
        : [p] "+r"(rp), [c] "+r"(rc), [n] "+r"(rn)
        : [f] "r"(rf), [sh] "r"(rsh), "m"(fvec)
        : "memory");
}

/* 8-pixel-wide 128-bit per-pixel RGB565 darken: c[i] = (c[i] * factors[i]) >> 5 (0..32).
 * dst and factors 16-byte aligned, n_px multiple of 8. */
E3D_FAST static void simd_darken_v(uint16_t *dst, const uint16_t *factors, int n_px)
{
    int n8 = n_px >> 3;
    if (n8 <= 0) return;
    register uint16_t       *rp  __asm__("a0") = dst;
    register const uint16_t *rc  __asm__("a1") = k_rgb_cst;
    register int             rn  __asm__("a2") = n8;
    register const uint16_t *rf  __asm__("a3") = factors;
    register int             rsh __asm__("a4") = 5;
    __asm__ volatile(
        "esp.movx.w.sar %[sh]\n\t"
        "esp.vld.128.ip q5, %[c], 16\n\t"
        "esp.vld.128.ip q6, %[c], 16\n\t"
        "esp.vld.128.ip q7, %[c], 16\n\t"
        "1:\n\t"
        "esp.vld.128.ip q4, %[f], 16\n\t"
        "esp.vld.128.ip q0, %[p], 0\n\t"
        "esp.andq       q1, q0, q5\n\t"
        "esp.vmul.u16   q1, q1, q4\n\t"
        "esp.vmul.u16   q2, q0, q7\n\t"
        "esp.andq       q3, q2, q6\n\t"
        "esp.vmul.u16   q3, q3, q4\n\t"
        "esp.vld.128.ip q0, %[c], 16\n\t"
        "esp.vmul.u16   q3, q3, q0\n\t"
        "esp.orq        q1, q1, q3\n\t"
        "esp.vmul.u16   q2, q2, q7\n\t"
        "esp.vld.128.ip q0, %[c], 16\n\t"
        "esp.andq       q2, q2, q0\n\t"
        "esp.vmul.u16   q2, q2, q4\n\t"
        "esp.andq       q2, q2, q0\n\t"
        "esp.vld.128.ip q0, %[c], -32\n\t"
        "esp.vmul.u16   q2, q2, q0\n\t"
        "esp.orq        q1, q1, q2\n\t"
        "esp.vst.128.ip q1, %[p], 16\n\t"
        "addi           %[n], %[n], -1\n\t"
        "bnez           %[n], 1b"
        : [p] "+r"(rp), [c] "+r"(rc), [n] "+r"(rn), [f] "+r"(rf)
        : [sh] "r"(rsh)
        : "memory");
}

/* 8-pixel-wide 128-bit bit-exact RGB565 fog blend:
 * c[i] = (c[i]*f[i] + fog*(32 - f[i])) >> 5 across all 3 channels simultaneously!
 * dst, f8, and fog_c24 ([0..7]=fB, [8..15]=fG, [16..23]=2*fR) must be 16-byte aligned. */
E3D_FAST static void simd_fog_blend8(uint16_t *dst, const uint16_t *f8, const uint16_t *fog_c24)
{
    register uint16_t       *rp   __asm__("a0") = dst;
    register const uint16_t *rf   __asm__("a1") = f8;
    register const uint16_t *rfc  __asm__("a2") = fog_c24;
    register const uint16_t *rc   __asm__("a3") = k_rgb_cst;
    register int             rsh5 __asm__("a4") = 5;
    register int             rsh0 __asm__("a5") = 0;
    __asm__ volatile(
        "esp.movx.w.sar %[sh5]\n\t"
        "esp.vld.128.ip q0, %[p], 0\n\t"
        "esp.vld.128.ip q4, %[f], 0\n\t"
        "esp.vld.128.ip q5, %[c], 16\n\t"
        "esp.andq       q1, q0, q5\n\t"
        "esp.vld.128.ip q6, %[c], 16\n\t"
        "esp.vld.128.ip q7, %[c], 16\n\t"
        "esp.vmul.u16   q2, q0, q7\n\t"
        "esp.andq       q3, q2, q6\n\t"
        "esp.vmul.u16   q2, q2, q7\n\t"
        "esp.vld.128.ip q5, %[c], 16\n\t"
        "esp.vld.128.ip q6, %[c], 16\n\t"
        "esp.andq       q2, q2, q6\n\t"
        "esp.vld.128.ip q5, %[c], 16\n\t"
        "esp.vld.128.ip q5, %[c], -48\n\t"
        "esp.vsub.s16   q5, q5, q4\n\t"
        "esp.movx.w.sar %[sh0]\n\t"
        "esp.vmul.u16   q1, q1, q4\n\t"
        "esp.vld.128.ip q0, %[fc], 16\n\t"
        "esp.vmul.u16   q0, q0, q5\n\t"
        "esp.vadd.u16   q1, q1, q0\n\t"
        "esp.vmul.u16   q3, q3, q4\n\t"
        "esp.vld.128.ip q0, %[fc], 16\n\t"
        "esp.vmul.u16   q0, q0, q5\n\t"
        "esp.vadd.u16   q3, q3, q0\n\t"
        "esp.vmul.u16   q2, q2, q4\n\t"
        "esp.vld.128.ip q0, %[fc], 0\n\t"
        "esp.vmul.u16   q0, q0, q5\n\t"
        "esp.vadd.u16   q2, q2, q0\n\t"
        "esp.movx.w.sar %[sh5]\n\t"
        "esp.vmul.u16   q1, q1, q7\n\t"
        "esp.vmul.u16   q3, q3, q7\n\t"
        "esp.vld.128.ip q0, %[c], 32\n\t"
        "esp.vmul.u16   q3, q3, q0\n\t"
        "esp.orq        q1, q1, q3\n\t"
        "esp.vmul.u16   q2, q2, q7\n\t"
        "esp.andq       q2, q2, q6\n\t"
        "esp.vld.128.ip q0, %[c], 0\n\t"
        "esp.vmul.u16   q2, q2, q0\n\t"
        "esp.orq        q1, q1, q2\n\t"
        "esp.vst.128.ip q1, %[p], 0"
        : [p] "+r"(rp), [fc] "+r"(rfc), [c] "+r"(rc)
        : [f] "r"(rf), [sh5] "r"(rsh5), [sh0] "r"(rsh0)
        : "memory");
}

static const e3d_simd_t simd_table = {
    E3D_SIMD_NAME, simd_light, simd_fill64, simd_copy64,
    simd_stretch2x, simd_darken_u, simd_darken_v, simd_fog_blend8
};
