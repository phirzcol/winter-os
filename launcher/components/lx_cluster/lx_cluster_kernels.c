/*
 * Built-in deterministic compute kernels shared across ESP32-P4, ESP32-S31,
 * and tools/pcompute_host.py — including real 128-bit PIE SIMD (q0..q7)
 * and EEMBC CoreMark 1.0 cluster execution.
 */
#include "lx_cluster.h"
#include "bsp.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

/* Implemented in coremark/core_portme.c */
int lx_cluster_run_coremark(const lx_coremark_req_t *req, lx_coremark_resp_t *resp);

static uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return ~crc;
}

static bool is_prime_u32(uint32_t n)
{
    if (n < 2) return false;
    if (n == 2 || n == 3) return true;
    if ((n & 1u) == 0 || (n % 3u) == 0) return false;
    for (uint32_t i = 5; (uint64_t)i * i <= n; i += 6) {
        if ((n % i) == 0 || (n % (i + 2)) == 0) return false;
    }
    return true;
}

/* ── 128-bit PIE SIMD vs Scalar C Int16 Dot-Product Kernel ──────────────── */

static int32_t __attribute__((noinline))
dot_s16_scalar(const int16_t *a, const int16_t *b, uint32_t len)
{
    int32_t acc = 0;
    for (uint32_t i = 0; i < len; i++) {
        acc += (int32_t)a[i] * (int32_t)b[i];
    }
    return acc;
}

#if SOC_CPU_HAS_PIE
/*
 * 4x-unrolled 128-bit PIE signed 16-bit MAC loop using ALL 8 128-bit vector
 * registers q0..q7 (32 int16 MACs / 64 bytes per iteration, interleaved loads
 * and MACs to avoid pipeline stalls).
 *
 * Requires: a and b 16-byte aligned, len > 0 and multiple of 32, and execution
 * on Core 1 (ESP32-S31 PIE lives on Core 1; ESP32-P4 has PIE on both cores).
 */
static int32_t __attribute__((noinline))
dot_s16_pie_128(const int16_t *a, const int16_t *b, uint32_t len)
{
    const int16_t *pa = a;
    const int16_t *pb = b;
    uint32_t chunks = len >> 5;
    uint32_t acc_lo = 0;

    __asm__ volatile (
        "esp.zero.xacc\n\t"
        "1:\n\t"
        "esp.vld.128.ip q0, %0, 16\n\t"
        "esp.vld.128.ip q4, %1, 16\n\t"
        "esp.vld.128.ip q1, %0, 16\n\t"
        "esp.vld.128.ip q5, %1, 16\n\t"
        "esp.vmulas.s16.xacc q0, q4\n\t"
        "esp.vld.128.ip q2, %0, 16\n\t"
        "esp.vld.128.ip q6, %1, 16\n\t"
        "esp.vmulas.s16.xacc q1, q5\n\t"
        "esp.vld.128.ip q3, %0, 16\n\t"
        "esp.vld.128.ip q7, %1, 16\n\t"
        "esp.vmulas.s16.xacc q2, q6\n\t"
        "esp.vmulas.s16.xacc q3, q7\n\t"
        "addi %2, %2, -1\n\t"
        "bnez %2, 1b\n\t"
        "esp.movx.r.xacc.l %3\n\t"
        : "+r"(pa), "+r"(pb), "+r"(chunks), "=r"(acc_lo)
        :
        : "memory"
    );
    return (int32_t)acc_lo;
}
#endif

typedef struct {
    uint32_t          len;
    uint32_t          iters;
    lx_simd_resp_t   *resp;
    int               rc;
    SemaphoreHandle_t done;
} simd_run_ctx_t;

static void run_simd_bench_body(simd_run_ctx_t *ctx)
{
    size_t bytes = (size_t)ctx->len * sizeof(int16_t);
    int16_t *a = (int16_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    int16_t *b = (int16_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!a) a = (int16_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_8BIT);
    if (!b) b = (int16_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_8BIT);
    if (!a || !b) {
        free(a);
        free(b);
        ctx->rc = -6;
        return;
    }

    /* Deterministic values in [-256, +255] so dot product fits signed 32-bit exact */
    for (uint32_t i = 0; i < ctx->len; i++) {
        a[i] = (int16_t)(((i * 37u + 13u) & 0x1FFu) - 256);
        b[i] = (int16_t)(((i * 53u + 29u) & 0x1FFu) - 256);
    }

    /* Warm up cache + scalar baseline */
    volatile int32_t sink = dot_s16_scalar(a, b, ctx->len);
    int32_t scalar_sum = 0;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t it = 0; it < ctx->iters; it++) {
        scalar_sum = dot_s16_scalar(a, b, ctx->len);
        sink = scalar_sum;
    }
    int64_t scalar_us = esp_timer_get_time() - t0;

    int32_t simd_sum = scalar_sum;
    int64_t simd_us = scalar_us;
    uint8_t has_pie = 0;
    uint8_t q_regs = 0;

#if SOC_CPU_HAS_PIE
    has_pie = 1;
    q_regs = 8;
    sink = dot_s16_pie_128(a, b, ctx->len);
    int64_t t1 = esp_timer_get_time();
    for (uint32_t it = 0; it < ctx->iters; it++) {
        simd_sum = dot_s16_pie_128(a, b, ctx->len);
        sink = simd_sum;
    }
    simd_us = esp_timer_get_time() - t1;
#endif
    (void)sink;

    lx_simd_resp_t r = {
        .scalar_us   = (uint32_t)(scalar_us > 0 ? scalar_us : 1),
        .simd_us     = (uint32_t)(simd_us > 0 ? simd_us : 1),
        .total_macs  = ctx->len * ctx->iters,
        .scalar_sum  = scalar_sum,
        .simd_sum    = simd_sum,
        .has_pie     = has_pie,
        .q_regs_used = q_regs,
        .verified    = (simd_sum == scalar_sum) ? 1 : 0,
        .core_id     = (uint8_t)xPortGetCoreID(),
    };
    *ctx->resp = r;
    free(a);
    free(b);
    ctx->rc = 0;
}

/* ── Permanent Core 1 PIE worker & Core 0 dual-core helper (NEVER deleted!) ─ */
/* Avoids repeated xTaskCreate/vTaskDelete of PIE-using tasks (which triggers an
 * ESP32-S31 v0.0 IDLE0 PIE-TCB cleanup race in IDF 6.1.1) and cuts per-tile latency. */

static inline bool in_cardioid_or_bulb(double cr, double ci)
{
    double ci2 = ci * ci;
    double x = cr - 0.25;
    double q = x * x + ci2;
    if (q * (q + x) <= 0.25 * ci2) return true;
    double y = cr + 1.0;
    if (y * y + ci2 <= 0.0625) return true;
    return false;
}

typedef struct {
    void (*fn)(void *);
    void *arg;
    SemaphoreHandle_t done;
} perm_job_t;

static SemaphoreHandle_t s_c1_lock, s_c1_go;
static perm_job_t        s_c1_job;
static bool              s_c1_started;

static void perm_c1_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_c1_go, portMAX_DELAY);
        if (s_c1_job.fn) s_c1_job.fn(s_c1_job.arg);
        xSemaphoreGive(s_c1_job.done);
    }
}

static bool run_on_core1(void (*fn)(void *), void *arg)
{
    if (xPortGetCoreID() == 1) {
        fn(arg);
        return true;
    }
    if (!s_c1_started) {
        s_c1_lock = xSemaphoreCreateMutex();
        s_c1_go   = xSemaphoreCreateBinary();
        if (!s_c1_lock || !s_c1_go) return false;
        if (xTaskCreatePinnedToCore(perm_c1_task, "pie_c1", 6144, NULL, 5, NULL, 1) != pdPASS)
            return false;
        s_c1_started = true;
    }
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    if (!done) return false;
    xSemaphoreTake(s_c1_lock, portMAX_DELAY);
    s_c1_job.fn   = fn;
    s_c1_job.arg  = arg;
    s_c1_job.done = done;
    xSemaphoreGive(s_c1_go);
    xSemaphoreTake(done, portMAX_DELAY);
    xSemaphoreGive(s_c1_lock);
    vSemaphoreDelete(done);
    return true;
}

static SemaphoreHandle_t s_c0_lock, s_c0_go;
static perm_job_t        s_c0_job;
static bool              s_c0_started;

static void perm_c0_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_c0_go, portMAX_DELAY);
        if (s_c0_job.fn) s_c0_job.fn(s_c0_job.arg);
        xSemaphoreGive(s_c0_job.done);
    }
}

static bool start_on_core0(void (*fn)(void *), void *arg, SemaphoreHandle_t *done_out)
{
    if (!s_c0_started) {
        s_c0_lock = xSemaphoreCreateMutex();
        s_c0_go   = xSemaphoreCreateBinary();
        if (!s_c0_lock || !s_c0_go) return false;
        if (xTaskCreatePinnedToCore(perm_c0_task, "mnd_c0", 6144, NULL, 4, NULL, 0) != pdPASS)
            return false;
        s_c0_started = true;
    }
    if (xSemaphoreTake(s_c0_lock, 0) != pdTRUE) return false;
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    if (!done) {
        xSemaphoreGive(s_c0_lock);
        return false;
    }
    s_c0_job.fn   = fn;
    s_c0_job.arg  = arg;
    s_c0_job.done = done;
    *done_out = done;
    xSemaphoreGive(s_c0_go);
    return true;
}

static void join_core0(SemaphoreHandle_t done)
{
    xSemaphoreTake(done, portMAX_DELAY);
    xSemaphoreGive(s_c0_lock);
    vSemaphoreDelete(done);
}

static void simd_job_wrapper(void *arg)
{
    run_simd_bench_body((simd_run_ctx_t *)arg);
}

/* ── 128-bit PIE INT8 Neural GEMM Kernel (esp.vmulas.s8.xacc, 16 MACs/inst) ─ */

static int32_t __attribute__((noinline))
dot_s8_scalar(const int8_t *a, const int8_t *b, uint32_t len)
{
    int32_t acc = 0;
    for (uint32_t i = 0; i < len; i++) {
        acc += (int32_t)a[i] * (int32_t)b[i];
    }
    return acc;
}

#if SOC_CPU_HAS_PIE
/*
 * 4x-unrolled 128-bit PIE signed 8-bit MAC loop using ALL 8 128-bit vector
 * registers q0..q7 (64 int8 MACs / 128 bytes loaded per loop iteration!).
 * Requires: a and b 16-byte aligned, len multiple of 64, executed on Core 1.
 * All GPR operands explicitly bound to a0..a3 (x10..x13) for 4-bit PIE encoding.
 */
static int32_t __attribute__((noinline))
dot_s8_pie_128(const int8_t *a, const int8_t *b, uint32_t len)
{
    register const int8_t *pa     __asm__("a0") = a;
    register const int8_t *pb     __asm__("a1") = b;
    register uint32_t      chunks __asm__("a2") = len >> 6;
    register uint32_t      acc_lo __asm__("a3") = 0;

    __asm__ volatile (
        "esp.zero.xacc\n\t"
        "1:\n\t"
        "esp.vld.128.ip q0, %0, 16\n\t"
        "esp.vld.128.ip q4, %1, 16\n\t"
        "esp.vld.128.ip q1, %0, 16\n\t"
        "esp.vld.128.ip q5, %1, 16\n\t"
        "esp.vmulas.s8.xacc q0, q4\n\t"
        "esp.vld.128.ip q2, %0, 16\n\t"
        "esp.vld.128.ip q6, %1, 16\n\t"
        "esp.vmulas.s8.xacc q1, q5\n\t"
        "esp.vld.128.ip q3, %0, 16\n\t"
        "esp.vld.128.ip q7, %1, 16\n\t"
        "esp.vmulas.s8.xacc q2, q6\n\t"
        "esp.vmulas.s8.xacc q3, q7\n\t"
        "addi %2, %2, -1\n\t"
        "bnez %2, 1b\n\t"
        "esp.movx.r.xacc.l %3\n\t"
        : "+r"(pa), "+r"(pb), "+r"(chunks), "=r"(acc_lo)
        :
        : "memory"
    );
    return (int32_t)acc_lo;
}
#endif

typedef struct {
    uint32_t        len;
    uint32_t        iters;
    lx_simd_resp_t *resp;
    int             rc;
} gemm_i8_bench_ctx_t;

static void gemm_i8_bench_c1(void *arg)
{
    gemm_i8_bench_ctx_t *ctx = (gemm_i8_bench_ctx_t *)arg;
    size_t bytes = (size_t)ctx->len;
    int8_t *a = (int8_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    int8_t *b = (int8_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!a) a = (int8_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_8BIT);
    if (!b) b = (int8_t *)heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_8BIT);
    if (!a || !b) {
        free(a);
        free(b);
        ctx->rc = -6;
        return;
    }

    for (uint32_t i = 0; i < ctx->len; i++) {
        a[i] = (int8_t)(((i * 37u + 11u) & 0x7Fu) - 64);
        b[i] = (int8_t)(((i * 53u + 23u) & 0x7Fu) - 64);
    }

    volatile int32_t sink = dot_s8_scalar(a, b, ctx->len);
    int32_t scalar_sum = 0;
    int64_t t0 = esp_timer_get_time();
    for (uint32_t it = 0; it < ctx->iters; it++) {
        scalar_sum = dot_s8_scalar(a, b, ctx->len);
        sink = scalar_sum;
    }
    int64_t scalar_us = esp_timer_get_time() - t0;

    int32_t simd_sum = scalar_sum;
    int64_t simd_us = scalar_us;
    uint8_t has_pie = 0, q_regs = 0;

#if SOC_CPU_HAS_PIE
    has_pie = 1;
    q_regs = 8;
    sink = dot_s8_pie_128(a, b, ctx->len);
    int64_t t1 = esp_timer_get_time();
    for (uint32_t it = 0; it < ctx->iters; it++) {
        simd_sum = dot_s8_pie_128(a, b, ctx->len);
        sink = simd_sum;
    }
    simd_us = esp_timer_get_time() - t1;
#endif
    (void)sink;

    lx_simd_resp_t r = {
        .scalar_us   = (uint32_t)(scalar_us > 0 ? scalar_us : 1),
        .simd_us     = (uint32_t)(simd_us > 0 ? simd_us : 1),
        .total_macs  = ctx->len * ctx->iters,
        .scalar_sum  = scalar_sum,
        .simd_sum    = simd_sum,
        .has_pie     = has_pie,
        .q_regs_used = q_regs,
        .verified    = (simd_sum == scalar_sum) ? 1 : 0,
        .core_id     = (uint8_t)xPortGetCoreID(),
    };
    *ctx->resp = r;
    free(a);
    free(b);
    ctx->rc = 0;
}

typedef struct {
    uint32_t      M, N, K;
    const int8_t *A;
    const int8_t *B_T;
    int32_t      *C;
    int           rc;
} gemm_i8_exec_ctx_t;

static void gemm_i8_exec_c1(void *arg)
{
    gemm_i8_exec_ctx_t *g = (gemm_i8_exec_ctx_t *)arg;
#if SOC_CPU_HAS_PIE
    uint32_t k64 = g->K & ~63u;
    uint32_t krem = g->K - k64;
    if (k64 >= 64) {
        int8_t *ra = (int8_t *)heap_caps_aligned_alloc(16, k64, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        int8_t *rb = (int8_t *)heap_caps_aligned_alloc(16, k64, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (ra && rb) {
            for (uint32_t i = 0; i < g->M; i++) {
                const int8_t *ai = g->A + (size_t)i * g->K;
                memcpy(ra, ai, k64);
                int32_t *ci = g->C + (size_t)i * g->N;
                for (uint32_t j = 0; j < g->N; j++) {
                    const int8_t *bj = g->B_T + (size_t)j * g->K;
                    memcpy(rb, bj, k64);
                    int32_t acc = dot_s8_pie_128(ra, rb, k64);
                    if (krem) acc += dot_s8_scalar(ai + k64, bj + k64, krem);
                    ci[j] = acc;
                }
            }
            free(ra);
            free(rb);
            g->rc = 0;
            return;
        }
        free(ra);
        free(rb);
    }
#endif
    for (uint32_t i = 0; i < g->M; i++) {
        const int8_t *ai = g->A + (size_t)i * g->K;
        int32_t *ci = g->C + (size_t)i * g->N;
        for (uint32_t j = 0; j < g->N; j++) {
            ci[j] = dot_s8_scalar(ai, g->B_T + (size_t)j * g->K, g->K);
        }
    }
    g->rc = 0;
}

/* ── Cross-Board Microphone Capture Kernel (ES7210 / BSP_CAP_MIC + VAD) ── */

static int run_mic_rec_kernel(const lx_mic_rec_req_t *req, void *out, size_t out_cap, size_t *out_len)
{
    const bsp_info_t *bi = bsp_info();
    int in_rate = (bi && (bi->caps & BSP_CAP_MIC)) ? bsp_audio_in_rate() : 0;
    if (in_rate <= 0) return -7; /* no onboard microphone on this node */

    if (out_cap <= sizeof(lx_mic_rec_resp_hdr_t) + 64) return -2;
    uint32_t target_rate = (req->sample_rate >= 8000 && req->sample_rate <= 48000) ? req->sample_rate : 16000u;
    uint32_t max_ms = req->max_ms ? req->max_ms : 5000u;
    if (max_ms > 10000u) max_ms = 10000u;
    uint16_t silence_ms = req->silence_ms;
    uint16_t gain_db = req->gain_db ? req->gain_db : 24u;
    if (gain_db > 42u) gain_db = 42u;

    size_t max_samples = (out_cap - sizeof(lx_mic_rec_resp_hdr_t)) / sizeof(int16_t);
    size_t want_samples = (size_t)(((uint64_t)max_ms * target_rate) / 1000u);
    if (want_samples > max_samples) want_samples = max_samples;
    if (want_samples < 160) return -2;

    if (bsp_audio_in_start() != ESP_OK) return -8;
    bsp_audio_in_gain((int)gain_db);

    int16_t *pcm_out = (int16_t *)((uint8_t *)out + sizeof(lx_mic_rec_resp_hdr_t));
    size_t out_pos = 0;

    /* Read in ~20 ms native chunks */
    size_t chunk_in = (size_t)(in_rate / 50);
    if (chunk_in < 160) chunk_in = 160;
    if (chunk_in > 2048) chunk_in = 2048;
    int16_t *in_buf = (int16_t *)malloc(chunk_in * sizeof(int16_t));
    if (!in_buf) {
        bsp_audio_in_stop();
        return -6;
    }

    int32_t dc_x1 = 0, dc_y1 = 0;
    uint32_t decim = (uint32_t)(in_rate / (int)target_rate);
    if (decim < 1) decim = 1;
    bool exact_div = ((int)(decim * target_rate) == in_rate);

    uint32_t noise_sum = 0, noise_frames = 0;
    uint32_t noise_floor = 120;
    uint32_t speech_ms = 0, quiet_ms = 0;
    bool speech_started = false;
    uint16_t peak_abs = 0;

    /* Discard initial 60 ms ADC settle transient */
    for (int w = 0; w < 3; w++) bsp_audio_in_read(in_buf, chunk_in, 40);

    int64_t t_end = esp_timer_get_time() + (int64_t)max_ms * 1000LL + 300000LL;
    while (out_pos < want_samples && esp_timer_get_time() < t_end) {
        size_t got = bsp_audio_in_read(in_buf, chunk_in, 60);
        if (got == 0) continue;

        /* High-pass DC blocker (~25 Hz) */
        for (size_t i = 0; i < got; i++) {
            int32_t x = in_buf[i];
            int32_t y = x - dc_x1 + ((dc_y1 * 253) >> 8);
            dc_x1 = x;
            dc_y1 = y;
            if (y > 32767) y = 32767;
            if (y < -32768) y = -32768;
            in_buf[i] = (int16_t)y;
        }

        /* Decimate to target_rate & measure frame energy */
        uint64_t abs_sum = 0;
        size_t produced = 0;
        if (exact_div) {
            for (size_t i = 0; i + decim <= got && out_pos < want_samples; i += decim) {
                int32_t acc = 0;
                for (uint32_t d = 0; d < decim; d++) acc += in_buf[i + d];
                int16_t s = (int16_t)(acc / (int32_t)decim);
                pcm_out[out_pos++] = s;
                uint16_t a = (uint16_t)(s < 0 ? -s : s);
                if (a > peak_abs) peak_abs = a;
                abs_sum += a;
                produced++;
            }
        } else {
            size_t out_chunk = (got * target_rate) / (size_t)in_rate;
            for (size_t j = 0; j < out_chunk && out_pos < want_samples; j++) {
                size_t src = (j * got) / (out_chunk ? out_chunk : 1);
                int16_t s = in_buf[src];
                pcm_out[out_pos++] = s;
                uint16_t a = (uint16_t)(s < 0 ? -s : s);
                if (a > peak_abs) peak_abs = a;
                abs_sum += a;
                produced++;
            }
        }

        if (produced == 0) continue;
        uint32_t frame_ms = (uint32_t)((produced * 1000u) / target_rate);
        if (frame_ms == 0) frame_ms = 20;
        uint32_t mean_abs = (uint32_t)(abs_sum / produced);

        /* First 160 ms calibrates room noise floor */
        if (noise_frames < 8) {
            noise_sum += mean_abs;
            noise_frames++;
            noise_floor = noise_sum / noise_frames;
        } else if (silence_ms > 0) {
            uint32_t thresh = noise_floor * 3u;
            if (thresh < 260u) thresh = 260u;
            if (thresh > 2500u) thresh = 2500u;
            if (mean_abs >= thresh) {
                speech_ms += frame_ms;
                quiet_ms = 0;
                if (speech_ms >= 140u) speech_started = true;
            } else if (speech_started) {
                quiet_ms += frame_ms;
                if (quiet_ms >= silence_ms) break;
            }
        }
    }

    free(in_buf);
    bsp_audio_in_stop();

    lx_mic_rec_resp_hdr_t hdr = {
        .sample_rate   = target_rate,
        .sample_count  = (uint32_t)out_pos,
        .peak_abs      = peak_abs,
        .vad_triggered = speech_started ? 1 : 0,
    };
    memcpy(out, &hdr, sizeof(hdr));
    *out_len = sizeof(hdr) + out_pos * sizeof(int16_t);
    return 0;
}

/* ── Standalone On-ESP32 Formant TTS Fallback (zero external deps!) ─────── */

typedef struct {
    float f1, f2, f3;
    float bw1, bw2, bw3;
    uint16_t ms;
    uint8_t voiced; /* 1=vowel/sonorant, 2=voiced-fric, 3=unvoiced-fric, 0=silence */
    float amp;
} sp_phone_t;

typedef struct {
    float y1, y2;
} bq_res_t;

static inline float bq_step(bq_res_t *st, float x, float f_hz, float bw_hz, float sr)
{
    const float pi2 = 6.2831853f;
    float r = expf(-3.14159265f * bw_hz / sr);
    float a1 = -2.0f * r * cosf(pi2 * f_hz / sr);
    float a2 = r * r;
    float g = (1.0f - r) * 1.4f;
    float y = g * x - a1 * st->y1 - a2 * st->y2;
    st->y2 = st->y1;
    st->y1 = y;
    return y;
}

static sp_phone_t map_char_phone(char c, char next, int *advance)
{
    *advance = 1;
    c = (char)tolower((unsigned char)c);
    next = (char)tolower((unsigned char)next);
    /* Common English digraphs */
    if (c == 't' && next == 'h') { *advance = 2; return (sp_phone_t){300, 1700, 2600, 120, 250, 350, 65, 3, 0.30f}; }
    if (c == 's' && next == 'h') { *advance = 2; return (sp_phone_t){400, 2200, 3100, 150, 300, 400, 80, 3, 0.40f}; }
    if (c == 'c' && next == 'h') { *advance = 2; return (sp_phone_t){350, 2100, 3000, 150, 300, 400, 75, 3, 0.42f}; }
    if (c == 'e' && next == 'e') { *advance = 2; return (sp_phone_t){280, 2300, 3000, 60, 100, 140, 115, 1, 0.85f}; }
    if (c == 'o' && next == 'o') { *advance = 2; return (sp_phone_t){310, 870, 2250, 65, 90, 130, 115, 1, 0.85f}; }
    if (c == 'n' && next == 'g') { *advance = 2; return (sp_phone_t){280, 1400, 2400, 80, 140, 180, 85, 1, 0.55f}; }

    switch (c) {
    case 'a': return (sp_phone_t){730, 1180, 2450, 70, 110, 140, 100, 1, 0.90f};
    case 'e': return (sp_phone_t){530, 1840, 2480, 65, 100, 140, 95,  1, 0.85f};
    case 'i': return (sp_phone_t){300, 2200, 2950, 60, 100, 140, 95,  1, 0.82f};
    case 'o': return (sp_phone_t){500, 860,  2400, 70, 100, 140, 105, 1, 0.90f};
    case 'u': return (sp_phone_t){350, 950,  2280, 65, 100, 140, 95,  1, 0.84f};
    case 'y': return (sp_phone_t){320, 2100, 2850, 65, 100, 140, 80,  1, 0.78f};
    case 'l': return (sp_phone_t){360, 1300, 2650, 75, 120, 160, 70,  1, 0.65f};
    case 'r': return (sp_phone_t){420, 1300, 1750, 75, 120, 160, 70,  1, 0.68f};
    case 'w': return (sp_phone_t){320, 760,  2250, 70, 100, 150, 70,  1, 0.70f};
    case 'm': return (sp_phone_t){280, 1150, 2200, 80, 140, 180, 75,  1, 0.55f};
    case 'n': return (sp_phone_t){280, 1600, 2500, 80, 140, 180, 70,  1, 0.55f};
    case 'v': case 'z': return (sp_phone_t){320, 1600, 2600, 100, 200, 300, 70, 2, 0.50f};
    case 's': case 'f': case 'x': return (sp_phone_t){400, 2800, 3600, 180, 350, 450, 75, 3, 0.36f};
    case 'h': return (sp_phone_t){550, 1500, 2500, 180, 280, 350, 60, 3, 0.28f};
    case 'p': case 't': case 'k': case 'c': case 'q':
              return (sp_phone_t){400, 1700, 2600, 160, 280, 360, 50, 3, 0.32f};
    case 'b': case 'd': case 'g': case 'j':
              return (sp_phone_t){320, 1450, 2400, 110, 200, 280, 55, 2, 0.52f};
    case '.': case '!': case '?': case '\n':
              return (sp_phone_t){0, 0, 0, 100, 100, 100, 240, 0, 0.0f};
    case ',': case ';': case ':':
              return (sp_phone_t){0, 0, 0, 100, 100, 100, 140, 0, 0.0f};
    default:
              return (sp_phone_t){0, 0, 0, 100, 100, 100, 65,  0, 0.0f};
    }
}

static int run_tts_standalone(const lx_tts_req_t *req, const char *text, size_t text_len,
                              void *out, size_t out_cap, size_t *out_len)
{
    if (out_cap <= sizeof(lx_tts_resp_hdr_t) + 64) return -2;
    uint32_t sr = (req->sample_rate >= 8000 && req->sample_rate <= 24000) ? req->sample_rate : 16000u;
    uint16_t spd = (req->speed_pct >= 50 && req->speed_pct <= 200) ? req->speed_pct : 100u;
    size_t max_samp = (out_cap - sizeof(lx_tts_resp_hdr_t)) / sizeof(int16_t);
    int16_t *pcm = (int16_t *)((uint8_t *)out + sizeof(lx_tts_resp_hdr_t));

    bq_res_t r1 = {0}, r2 = {0}, r3 = {0};
    float pitch_phase = 0.0f;
    float base_f0 = 132.0f;
    uint32_t lfsr = 0xACE1u;
    size_t pos = 0;

    for (size_t i = 0; i < text_len && pos < max_samp; ) {
        int adv = 1;
        char nxt = (i + 1 < text_len) ? text[i + 1] : '\0';
        sp_phone_t ph = map_char_phone(text[i], nxt, &adv);
        i += (size_t)adv;

        uint32_t dur_ms = (uint32_t)ph.ms * 100u / spd;
        if (dur_ms < 20) dur_ms = 20;
        size_t n = (size_t)((dur_ms * sr) / 1000u);
        if (pos + n > max_samp) n = max_samp - pos;

        /* Gentle intonation droop over utterance */
        float f0 = base_f0 * (1.06f - 0.14f * ((float)i / (float)(text_len ? text_len : 1)));
        float f0_inc = f0 / (float)sr;

        for (size_t s = 0; s < n; s++) {
            float env = 1.0f;
            if (s < 80) env = (float)s / 80.0f;
            else if (n - s < 80) env = (float)(n - s) / 80.0f;

            float sample = 0.0f;
            if (ph.voiced > 0) {
                /* White noise source */
                lfsr = (lfsr >> 1) ^ (-(int32_t)(lfsr & 1u) & 0xB400u);
                float noise = ((float)(int32_t)(lfsr & 0xFFFFu) / 32768.0f) - 1.0f;
                /* Glottal sawtooth-pulse source */
                pitch_phase += f0_inc;
                if (pitch_phase >= 1.0f) pitch_phase -= 1.0f;
                float glottal = (pitch_phase < 0.08f) ? (1.0f - pitch_phase * 12.5f)
                                                      : (-0.15f + 0.15f * pitch_phase);

                float exc = (ph.voiced == 1) ? (glottal + 0.04f * noise)
                          : (ph.voiced == 2) ? (0.65f * glottal + 0.35f * noise)
                                             : (0.75f * noise);
                float y = 0.55f * bq_step(&r1, exc, ph.f1, ph.bw1, (float)sr)
                        + 0.35f * bq_step(&r2, exc, ph.f2, ph.bw2, (float)sr)
                        + 0.20f * bq_step(&r3, exc, ph.f3, ph.bw3, (float)sr);
                sample = y * ph.amp * env * 22000.0f;
            }
            if (sample > 31000.0f) sample = 31000.0f;
            if (sample < -31000.0f) sample = -31000.0f;
            pcm[pos++] = (int16_t)sample;
        }
    }

    lx_tts_resp_hdr_t hdr = {
        .sample_rate  = sr,
        .sample_count = (uint32_t)pos,
        .engine_id    = 3, /* ESP32 standalone formant synth */
        .reserved     = 0,
    };
    memcpy(out, &hdr, sizeof(hdr));
    *out_len = sizeof(hdr) + pos * sizeof(int16_t);
    return 0;
}

static int run_stt_standalone(const lx_stt_req_t *req, const int16_t *pcm, size_t n_samples,
                              void *out, size_t out_cap, size_t *out_len)
{
    if (out_cap < sizeof(lx_stt_resp_hdr_t) + 96) return -2;
    uint32_t sr = (req->sample_rate >= 8000 && req->sample_rate <= 48000) ? req->sample_rate : 16000u;
    size_t frame = sr / 50u; /* 20 ms */
    if (frame < 160) frame = 160;
    uint32_t active_frames = 0, syllables = 0;
    bool in_syl = false;
    uint16_t peak = 0;

    for (size_t i = 0; i + frame <= n_samples; i += frame) {
        uint64_t sum = 0;
        for (size_t j = 0; j < frame; j++) {
            int32_t v = pcm[i + j];
            uint16_t a = (uint16_t)(v < 0 ? -v : v);
            if (a > peak) peak = a;
            sum += a;
        }
        uint32_t mean = (uint32_t)(sum / frame);
        if (mean > 320) {
            active_frames++;
            if (!in_syl) { syllables++; in_syl = true; }
        } else if (mean < 180) {
            in_syl = false;
        }
    }

    char *dst = (char *)((uint8_t *)out + sizeof(lx_stt_resp_hdr_t));
    size_t cap = out_cap - sizeof(lx_stt_resp_hdr_t);
    float sec = (float)n_samples / (float)sr;
    int n = 0;
    if (active_frames < 3) {
        n = snprintf(dst, cap, "[No speech detected (%.1fs, peak %u)]", sec, (unsigned)peak);
    } else {
        n = snprintf(dst, cap, "[ESP32 offline: %.1fs speech, ~%u syl — run pcompute_host.py for Whisper STT]",
                     sec, (unsigned)syllables);
    }
    if (n < 0) n = 0;
    if ((size_t)n >= cap) n = (int)cap - 1;
    dst[n] = '\0';

    lx_stt_resp_hdr_t hdr = {
        .engine_id  = 3, /* ESP32 standalone fallback */
        .confidence = active_frames >= 3 ? 40 : 0,
        .text_len   = (uint32_t)n,
    };
    memcpy(out, &hdr, sizeof(hdr));
    *out_len = sizeof(hdr) + (size_t)n + 1;
    return 0;
}

/* ── 8-wide 128-bit PIE SIMD Mandelbrot Kernel (Q4.12, q0..q7, Core 1) ──── */

#if SOC_CPU_HAS_PIE
/*
 * Computes 8 horizontal Mandelbrot pixels simultaneously in Q4.12 fixed-point
 * (1.0 = 4096, 2.0 = 8192, 4.0 = 16384, SAR = 12) using ALL 8 128-bit vector
 * registers q0..q7 with sticky escape masking and early exit via esp.max.u16.a.
 * Mathematically overflow-free because |zr|, |zi| are gated to < 2.0 before squaring.
 */
static void __attribute__((noinline))
mandel_8px_pie_q412(const int16_t *cr8, const int16_t *ci8,
                    const int16_t *consts, int16_t *iter8_out, int max_iter)
{
    register const int16_t *r_cr  __asm__("a0") = cr8;
    register const int16_t *r_ci  __asm__("a1") = ci8;
    register const int16_t *r_cst __asm__("a2") = consts; /* [0..7]=8192(2.0), [8..15]=16384(4.0) */
    register int16_t       *r_out __asm__("a3") = iter8_out;
    register int            r_it  __asm__("a4") = max_iter;
    register uint32_t       r_tmp __asm__("a5") = 12;

    __asm__ volatile (
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.zero.q q0\n\t"
        "esp.zero.q q1\n\t"
        "esp.vld.128.ip q2, %[cr], 0\n\t"
        "esp.vld.128.ip q3, %[ci], 0\n\t"
        "esp.zero.q q5\n\t"
        "esp.vcmp.eq.s16 q4, q5, q5\n\t"
        "1:\n\t"
        "esp.vabs.16 q6, q0\n\t"
        "esp.vld.128.ip q7, %[cst], 16\n\t"
        "esp.vcmp.lt.s16 q6, q6, q7\n\t"
        "esp.andq q4, q4, q6\n\t"
        "esp.vabs.16 q6, q1\n\t"
        "esp.vcmp.lt.s16 q6, q6, q7\n\t"
        "esp.andq q4, q4, q6\n\t"
        "esp.andq q0, q0, q4\n\t"
        "esp.andq q1, q1, q4\n\t"
        "esp.vmul.s16 q6, q0, q0\n\t"
        "esp.vmul.s16 q7, q1, q1\n\t"
        "esp.vadd.s16 q7, q6, q7\n\t"
        "esp.vld.128.ip q6, %[cst], -16\n\t"
        "esp.vcmp.lt.s16 q7, q7, q6\n\t"
        "esp.andq q4, q4, q7\n\t"
        "esp.vsub.s16 q5, q5, q4\n\t"
        "esp.max.u16.a q4, %[tmp]\n\t"
        "beqz %[tmp], 2f\n\t"
        "esp.andq q0, q0, q4\n\t"
        "esp.andq q1, q1, q4\n\t"
        "esp.vmul.s16 q6, q0, q0\n\t"
        "esp.vmul.s16 q7, q0, q1\n\t"
        "esp.vadd.s16 q7, q7, q7\n\t"
        "esp.vmul.s16 q0, q1, q1\n\t"
        "esp.vsub.s16 q0, q6, q0\n\t"
        "esp.vadd.s16 q0, q0, q2\n\t"
        "esp.vadd.s16 q1, q7, q3\n\t"
        "addi %[it], %[it], -1\n\t"
        "bnez %[it], 1b\n\t"
        "2:\n\t"
        "esp.vst.128.ip q5, %[out], 0\n\t"
        : [cst] "+r"(r_cst), [it] "+r"(r_it), [tmp] "+r"(r_tmp)
        : [cr] "r"(r_cr), [ci] "r"(r_ci), [out] "r"(r_out)
        : "memory"
    );
}

static void mandel_tile_pie_body(const lx_mandel_req_t *r, uint8_t *dst)
{
    static const int16_t k_consts[16] __attribute__((aligned(16))) = {
        8192, 8192, 8192, 8192, 8192, 8192, 8192, 8192,
        16384, 16384, 16384, 16384, 16384, 16384, 16384, 16384,
    };
    int16_t cr8[8]   __attribute__((aligned(16)));
    int16_t ci8[8]   __attribute__((aligned(16)));
    int16_t out8[8]  __attribute__((aligned(16)));

    float inv = r->scale / (float)r->full_w;
    float half_w = 0.5f * (float)r->full_w;
    float half_h = 0.5f * (float)r->full_h;
    int max_it = r->max_iter > 255 ? 255 : r->max_iter;

    for (int row = 0; row < r->h; row++) {
        float ci_f = r->cy + ((float)(r->y0 + row) - half_h) * inv;
        int32_t ci_q = (int32_t)(ci_f * 4096.0f);
        if (ci_q > 12288) ci_q = 12288;
        if (ci_q < -12288) ci_q = -12288;
        for (int k = 0; k < 8; k++) ci8[k] = (int16_t)ci_q;

        uint8_t *drow = dst + (size_t)row * (size_t)r->w;
        int col = 0;
        for (; col + 8 <= r->w; col += 8) {
            bool all_inside = true;
            for (int k = 0; k < 8; k++) {
                float cr_f = r->cx + ((float)(r->x0 + col + k) - half_w) * inv;
                if (all_inside && !in_cardioid_or_bulb((double)cr_f, (double)ci_f)) all_inside = false;
                int32_t cr_q = (int32_t)(cr_f * 4096.0f);
                if (cr_q > 12288) cr_q = 12288;
                if (cr_q < -12288) cr_q = -12288;
                cr8[k] = (int16_t)cr_q;
            }
            if (all_inside) {
                memset(drow + col, (uint8_t)max_it, 8);
                continue;
            }
            mandel_8px_pie_q412(cr8, ci8, k_consts, out8, max_it);
            for (int k = 0; k < 8; k++) {
                int16_t v = out8[k];
                drow[col + k] = (uint8_t)(v < 0 ? 0 : (v > max_it ? max_it : v));
            }
        }
        /* Tail pixels (if w is not a multiple of 8) */
        for (; col < r->w; col++) {
            float cr = r->cx + ((float)(r->x0 + col) - half_w) * inv;
            float zr = 0.0f, zi = 0.0f;
            int it = 0;
            while (it < max_it) {
                float zr2 = zr * zr, zi2 = zi * zi;
                if (zr2 + zi2 > 4.0f) break;
                zi = 2.0f * zr * zi + ci_f;
                zr = zr2 - zi2 + cr;
                it++;
            }
            drow[col] = (uint8_t)it;
        }
    }
}

typedef struct {
    const lx_mandel_req_t *req;
    uint8_t               *dst;
    uint8_t                mode; /* 1 = PIE16 (Q4.12 8-wide), 2 = PIE32 (Q5.27 4-wide) */
    SemaphoreHandle_t      done;
} mandel_c1_ctx_t;

#if CONFIG_IDF_TARGET_ESP32P4
/*
 * 4-wide 32-bit fixed-point Q5.27 PIE-128 Mandelbrot kernel (1.0 = 2^27 = 134,217,728,
 * step resolution 7.45e-9 = 32,768x deeper zoom than Q4.12, higher precision than IEEE float!).
 * Uses exact signed-signed 16-bit split (Z = (zh<<16)+zl) + esp.vunzip.16 +
 * esp.vmul.s32.s16xs16 + esp.src.q half-swap across all 8 128-bit registers q0..q7.
 */
static void __attribute__((noinline))
mandel_4px_pie_q527(const int32_t *cr_ci, const int32_t *consts,
                    int32_t *iter4_out, int max_iter)
{
    register const int32_t *r_c   __asm__("a0") = cr_ci;     /* [0..3]=cr, [4..7]=ci */
    register const int32_t *r_cst __asm__("a1") = consts;    /* [0..3]=2.0, [4..7]=0x8000, [8..11]=4.0 */
    register int32_t       *r_out __asm__("a2") = iter4_out; /* int32_t[4] */
    register int            r_it  __asm__("a3") = max_iter;
    register uint32_t       r_tmp __asm__("a4") = 8;

    __asm__ volatile (
        "esp.movx.w.sar.bytes %[tmp]\n\t"
        "esp.zero.q q0\n\t"
        "esp.zero.q q1\n\t"
        "esp.zero.q q3\n\t"
        "esp.vcmp.eq.s32 q2, q3, q3\n\t"
        "1:\n\t"
        "esp.vld.128.ip q7, %[cst], 16\n\t"
        "esp.vabs.32 q6, q0\n\t"
        "esp.vcmp.lt.s32 q6, q6, q7\n\t"
        "esp.andq q2, q2, q6\n\t"
        "esp.vabs.32 q6, q1\n\t"
        "esp.vcmp.lt.s32 q6, q6, q7\n\t"
        "esp.andq q2, q2, q6\n\t"
        "esp.andq q0, q0, q2\n\t"
        "esp.andq q1, q1, q2\n\t"
        "esp.vld.128.ip q6, %[cst], 16\n\t"
        "esp.vadd.s32 q4, q0, q6\n\t"
        "esp.vadd.s32 q5, q1, q6\n\t"
        "esp.vunzip.16 q4, q5\n\t"
        "esp.orq q4, q0, q0\n\t"
        "esp.orq q6, q1, q1\n\t"
        "esp.vunzip.16 q4, q6\n\t"
        "li %[tmp], 0\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vmul.s32.s16xs16 q0, q1, q5, q5\n\t"
        "li %[tmp], 5\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vsl.32 q0, q0\n\t"
        "esp.vsl.32 q1, q1\n\t"
        "li %[tmp], 10\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vmul.s32.s16xs16 q6, q7, q5, q4\n\t"
        "esp.vadd.s32 q0, q0, q6\n\t"
        "esp.vadd.s32 q1, q1, q7\n\t"
        "esp.vadd.s32 q6, q0, q1\n\t"
        "esp.vld.128.ip q7, %[cst], -32\n\t"
        "esp.vcmp.lt.s32 q6, q6, q7\n\t"
        "esp.andq q2, q2, q6\n\t"
        "esp.vsub.s32 q3, q3, q2\n\t"
        "esp.max.u32.a q2, %[tmp]\n\t"
        "beqz %[tmp], 2f\n\t"
        "esp.vsub.s32 q0, q0, q1\n\t"
        "esp.vld.128.ip q6, %[c], 16\n\t"
        "esp.vadd.s32 q0, q0, q6\n\t"
        "esp.src.q q6, q5, q5\n\t"
        "li %[tmp], 0\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vmul.s32.s16xs16 q1, q7, q5, q6\n\t"
        "li %[tmp], 6\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vsl.32 q1, q1\n\t"
        "li %[tmp], 10\n\t"
        "esp.movx.w.sar %[tmp]\n\t"
        "esp.vmul.s32.s16xs16 q6, q7, q6, q4\n\t"
        "esp.vadd.s32 q6, q6, q7\n\t"
        "esp.vadd.s32 q1, q1, q6\n\t"
        "esp.vld.128.ip q6, %[c], -16\n\t"
        "esp.vadd.s32 q1, q1, q6\n\t"
        "addi %[it], %[it], -1\n\t"
        "bnez %[it], 1b\n\t"
        "2:\n\t"
        "esp.vst.128.ip q3, %[out], 0\n\t"
        : [c] "+r"(r_c), [cst] "+r"(r_cst), [it] "+r"(r_it), [tmp] "+r"(r_tmp)
        : [out] "r"(r_out)
        : "memory"
    );
}

static void mandel_tile_pie32_body(const lx_mandel_req_t *r, uint8_t *dst)
{
    static const int32_t k_consts32[12] __attribute__((aligned(16))) = {
        0x10000000, 0x10000000, 0x10000000, 0x10000000, /* 2.0 in Q5.27 (2^28) */
        0x00008000, 0x00008000, 0x00008000, 0x00008000, /* rounding half 0x8000 */
        0x20000000, 0x20000000, 0x20000000, 0x20000000, /* 4.0 in Q5.27 (2^29) */
    };
    int32_t cr_ci[8] __attribute__((aligned(16)));
    int32_t out4[4]  __attribute__((aligned(16)));

    double inv = (double)r->scale / (double)r->full_w;
    double half_w = 0.5 * (double)r->full_w;
    double half_h = 0.5 * (double)r->full_h;
    int max_it = r->max_iter > 255 ? 255 : r->max_iter;

    for (int row = 0; row < r->h; row++) {
        double ci_d = (double)r->cy + ((double)(r->y0 + row) - half_h) * inv;
        int64_t ci_q = (int64_t)(ci_d * 134217728.0);
        if (ci_q >  402653184LL) ci_q =  402653184LL;
        if (ci_q < -402653184LL) ci_q = -402653184LL;
        for (int k = 0; k < 4; k++) cr_ci[4 + k] = (int32_t)ci_q;

        uint8_t *drow = dst + (size_t)row * (size_t)r->w;
        int col = 0;
        for (; col + 4 <= r->w; col += 4) {
            bool all_inside = true;
            for (int k = 0; k < 4; k++) {
                double cr_d = (double)r->cx + ((double)(r->x0 + col + k) - half_w) * inv;
                if (all_inside && !in_cardioid_or_bulb(cr_d, ci_d)) all_inside = false;
                int64_t cr_q = (int64_t)(cr_d * 134217728.0);
                if (cr_q >  402653184LL) cr_q =  402653184LL;
                if (cr_q < -402653184LL) cr_q = -402653184LL;
                cr_ci[k] = (int32_t)cr_q;
            }
            if (all_inside) {
                memset(drow + col, (uint8_t)max_it, 4);
                continue;
            }
            mandel_4px_pie_q527(cr_ci, k_consts32, out4, max_it);
            for (int k = 0; k < 4; k++) {
                int32_t v = out4[k];
                drow[col + k] = (uint8_t)(v < 0 ? 0 : (v > max_it ? max_it : v));
            }
        }
        for (; col < r->w; col++) {
            float cr = (float)((double)r->cx + ((double)(r->x0 + col) - half_w) * inv);
            float ci = (float)ci_d;
            float zr = 0.0f, zi = 0.0f;
            int it = 0;
            while (it < max_it) {
                float zr2 = zr * zr, zi2 = zi * zi;
                if (zr2 + zi2 > 4.0f) break;
                zi = 2.0f * zr * zi + ci;
                zr = zr2 - zi2 + cr;
                it++;
            }
            drow[col] = (uint8_t)it;
        }
    }
}
#endif

static void mandel_tile_fpu(const lx_mandel_req_t *r, uint8_t *dst);

static void mandel_job_c1(void *arg)
{
    mandel_c1_ctx_t *c = (mandel_c1_ctx_t *)arg;
    if (c->mode == 1) {
        mandel_tile_pie_body(c->req, c->dst);
    } else {
#if CONFIG_IDF_TARGET_ESP32P4
        mandel_tile_pie32_body(c->req, c->dst);
#else
        /* ESP32-S31 xespv widening-mul differs from P4 xespv2p1; run FPU+cardioid on Core 1
         * in parallel with Core 0 FPU+cardioid for 100% exact deep-zoom speed on S31. */
        mandel_tile_fpu(c->req, c->dst);
#endif
    }
}

static void mandel_job_c0(void *arg)
{
    mandel_c1_ctx_t *c = (mandel_c1_ctx_t *)arg;
#if CONFIG_IDF_TARGET_ESP32P4
    /* ESP32-P4 has 128-bit PIE on BOTH Core 0 and Core 1! */
    if (c->mode == 1)      mandel_tile_pie_body(c->req, c->dst);
    else if (c->mode == 2) mandel_tile_pie32_body(c->req, c->dst);
    else                   mandel_tile_fpu(c->req, c->dst);
#else
    /* ESP32-S31 PIE is on Core 1 only; Core 0 assists with FPU! */
    mandel_tile_fpu(c->req, c->dst);
#endif
}
#endif

static void mandel_tile_fpu(const lx_mandel_req_t *r, uint8_t *dst)
{
    float inv = r->scale / (float)r->full_w;
    float half_w = 0.5f * (float)r->full_w;
    float half_h = 0.5f * (float)r->full_h;
    int max_it = r->max_iter > 255 ? 255 : r->max_iter;
    for (int row = 0; row < r->h; row++) {
        float ci = r->cy + ((float)(r->y0 + row) - half_h) * inv;
        uint8_t *drow = dst + (size_t)row * (size_t)r->w;
        for (int col = 0; col < r->w; col++) {
            float cr = r->cx + ((float)(r->x0 + col) - half_w) * inv;
            if (in_cardioid_or_bulb((double)cr, (double)ci)) {
                drow[col] = (uint8_t)max_it;
                continue;
            }
            float zr = 0.0f, zi = 0.0f;
            int it = 0;
            while (it < max_it) {
                float zr2 = zr * zr, zi2 = zi * zi;
                if (zr2 + zi2 > 4.0f) break;
                zi = 2.0f * zr * zi + ci;
                zr = zr2 - zi2 + cr;
                it++;
            }
            drow[col] = (uint8_t)it;
        }
    }
}

int lx_cluster_run_kernel(uint16_t kernel,
                          const void *in, size_t in_len,
                          void *out, size_t out_cap, size_t *out_len)
{
    if (!out_len) return -1;
    *out_len = 0;

    switch (kernel) {
    case LX_KERNEL_ECHO:
        if (in_len > out_cap) return -2;
        if (in_len && in && out) memcpy(out, in, in_len);
        *out_len = in_len;
        return 0;

    case LX_KERNEL_CRC32: {
        if (out_cap < sizeof(uint32_t)) return -2;
        uint32_t crc = crc32_ieee((const uint8_t *)in, in_len);
        memcpy(out, &crc, sizeof(crc));
        *out_len = sizeof(crc);
        return 0;
    }

    case LX_KERNEL_PRIME_RANGE: {
        if (!in || in_len < sizeof(lx_prime_req_t) || out_cap < sizeof(lx_prime_resp_t))
            return -2;
        lx_prime_req_t req;
        memcpy(&req, in, sizeof(req));
        if (req.count > 2000000u) return -3;
        uint32_t cnt = 0, sum = 0;
        for (uint32_t i = 0; i < req.count; i++) {
            uint32_t v = req.start + i;
            if (is_prime_u32(v)) {
                cnt++;
                sum = (sum * 33u) ^ v;
            }
        }
        lx_prime_resp_t resp = { .prime_count = cnt, .checksum = sum };
        memcpy(out, &resp, sizeof(resp));
        *out_len = sizeof(resp);
        return 0;
    }

    case LX_KERNEL_MATMUL_F32: {
        if (!in || in_len < 12) return -2;
        uint32_t dims[3];
        memcpy(dims, in, 12);
        uint32_t M = dims[0], N = dims[1], K = dims[2];
        if (!M || !N || !K || M > 256 || N > 256 || K > 256) return -3;
        size_t need_in = 12 + ((size_t)M * K + (size_t)K * N) * sizeof(float);
        size_t need_out = (size_t)M * N * sizeof(float);
        if (in_len < need_in || out_cap < need_out) return -2;
        const float *A = (const float *)((const uint8_t *)in + 12);
        const float *B = A + (size_t)M * K;
        float *C = (float *)out;
        for (uint32_t i = 0; i < M; i++) {
            const float *ai = A + (size_t)i * K;
            float *ci = C + (size_t)i * N;
            for (uint32_t j = 0; j < N; j++) {
                float acc = 0.0f;
                for (uint32_t k = 0; k < K; k++) acc += ai[k] * B[(size_t)k * N + j];
                ci[j] = acc;
            }
        }
        *out_len = need_out;
        return 0;
    }

    case LX_KERNEL_MANDEL_TILE: {
        if (!in || in_len < sizeof(lx_mandel_req_t)) return -2;
        lx_mandel_req_t r;
        memcpy(&r, in, sizeof(r));
        if (r.w <= 0 || r.h <= 0 || r.full_w <= 0 || r.full_h <= 0 || r.max_iter <= 0) return -3;
        size_t pixels = (size_t)r.w * (size_t)r.h;
        if (pixels > out_cap || pixels > LX_CLUSTER_MAX_PAYLOAD) return -2;
        uint8_t *dst = (uint8_t *)out;
#if SOC_CPU_HAS_PIE
        /*
         * 3-tier adaptive Mandelbrot compute engine:
         *   Tier 1 (PIE16, 8-wide Q4.12): step >= 0.0008  (scale >= 0.32 on 400px) -> ~7x FPU
         *   Tier 2 (PIE32, 4-wide Q5.27): step >= 5e-8    (scale >= 0.00002 on 400px, 16,000x deeper!)
         *   Tier 3 (FPU,   32-bit float): ultra-deep microscopic zoom or out-of-range coords
         */
        float step = r.scale / (float)r.full_w;
        uint8_t pie_mode = 0;
        if (r.cx > -2.5f && r.cx < 2.5f && r.cy > -2.5f && r.cy < 2.5f) {
            if (r.w >= 8 && step >= 0.0008f)      pie_mode = 1;
            else if (r.w >= 4 && step >= 5.0e-8f) pie_mode = 2;
        }
        if (pie_mode != 0) {
            /* Dual-core parallel split for PIE32 tiles (h >= 8):
             *   - P4: Core 1 PIE32 + Core 0 PIE32 (2x PIE!)
             *   - S31: Core 1 PIE32 + Core 0 FPU (2x cores, zero Core 0 PIE!) */
            if (pie_mode == 2 && r.h >= 8) {
                int h1 = r.h / 2;
                lx_mandel_req_t r0 = r;
                r0.h = h1;
                lx_mandel_req_t r1 = r;
                r1.y0 += h1;
                r1.h  = r.h - h1;
                mandel_c1_ctx_t c0 = { .req = &r0, .dst = dst, .mode = pie_mode };
                mandel_c1_ctx_t c1 = { .req = &r1, .dst = dst + (size_t)h1 * (size_t)r.w, .mode = pie_mode };
                SemaphoreHandle_t done0 = NULL;
                if (start_on_core0(mandel_job_c0, &c0, &done0)) {
                    run_on_core1(mandel_job_c1, &c1);
                    join_core0(done0);
                    *out_len = pixels;
                    return 0;
                }
            }
            mandel_c1_ctx_t c = { .req = &r, .dst = dst, .mode = pie_mode };
            if (!run_on_core1(mandel_job_c1, &c)) mandel_tile_fpu(&r, dst);
            *out_len = pixels;
            return 0;
        }
#endif
        mandel_tile_fpu(&r, dst);
        *out_len = pixels;
        return 0;
    }

    case LX_KERNEL_SIMD_BENCH: {
        if (out_cap < sizeof(lx_simd_resp_t)) return -2;
        lx_simd_req_t req = { .length = 1024, .iters = 4096 };
        if (in && in_len >= sizeof(lx_simd_req_t)) memcpy(&req, in, sizeof(req));
        if (req.length < 32) req.length = 1024;
        if (req.length > 4096) req.length = 4096;
        req.length = (req.length + 31u) & ~31u;
        if (req.iters == 0) req.iters = 4096;
        if (req.iters > 65536) req.iters = 65536;

        lx_simd_resp_t resp = { 0 };
        simd_run_ctx_t ctx = {
            .len  = req.length,
            .iters = req.iters,
            .resp = &resp,
            .rc   = -1,
            .done = NULL,
        };
        /* Ensure PIE executes natively on Core 1 via permanent worker (zero TCB deletion!) */
        if (!run_on_core1(simd_job_wrapper, &ctx)) return -6;
        if (ctx.rc != 0) return ctx.rc;
        memcpy(out, &resp, sizeof(resp));
        *out_len = sizeof(resp);
        return 0;
    }

    case LX_KERNEL_COREMARK: {
        if (out_cap < sizeof(lx_coremark_resp_t)) return -2;
        lx_coremark_req_t req = { .iterations = 0, .threads = 2 };
        if (in && in_len >= sizeof(lx_coremark_req_t)) memcpy(&req, in, sizeof(req));
        lx_coremark_resp_t resp = { 0 };
        int rc = lx_cluster_run_coremark(&req, &resp);
        if (rc != 0) return rc;
        memcpy(out, &resp, sizeof(resp));
        *out_len = sizeof(resp);
        return 0;
    }

    case LX_KERNEL_GEMM_I8: {
        lx_gemm_i8_req_t req = { .M = 0, .N = 1024, .K = 4096, .flags = 1 };
        if (in && in_len >= sizeof(lx_gemm_i8_req_t)) memcpy(&req, in, sizeof(req));
        if (req.M == 0 || (req.flags & 1u)) {
            if (out_cap < sizeof(lx_simd_resp_t)) return -2;
            uint32_t len = (req.N >= 64 && req.N <= 4096) ? ((req.N + 63u) & ~63u) : 1024u;
            uint32_t iters = (req.K >= 1 && req.K <= 65536) ? req.K : 4096u;
            lx_simd_resp_t resp = { 0 };
            gemm_i8_bench_ctx_t ctx = { .len = len, .iters = iters, .resp = &resp, .rc = -1 };
            if (!run_on_core1(gemm_i8_bench_c1, &ctx)) return -6;
            if (ctx.rc != 0) return ctx.rc;
            memcpy(out, &resp, sizeof(resp));
            *out_len = sizeof(resp);
            return 0;
        }
        if (req.M > 256 || req.N > 256 || req.K > 2048 || !req.N || !req.K) return -3;
        size_t need_in = sizeof(req) + (size_t)req.M * req.K + (size_t)req.N * req.K;
        size_t need_out = (size_t)req.M * req.N * sizeof(int32_t);
        if (!in || in_len < need_in || out_cap < need_out) return -2;
        const int8_t *A = (const int8_t *)((const uint8_t *)in + sizeof(req));
        const int8_t *B_T = A + (size_t)req.M * req.K;
        gemm_i8_exec_ctx_t g = { .M = req.M, .N = req.N, .K = req.K, .A = A, .B_T = B_T, .C = (int32_t *)out, .rc = -1 };
        if (!run_on_core1(gemm_i8_exec_c1, &g)) return -6;
        if (g.rc != 0) return g.rc;
        *out_len = need_out;
        return 0;
    }

    case LX_KERNEL_MIC_REC: {
        lx_mic_rec_req_t req = { .max_ms = 5000, .sample_rate = 16000, .silence_ms = 900, .gain_db = 24 };
        if (in && in_len >= sizeof(req)) memcpy(&req, in, sizeof(req));
        return run_mic_rec_kernel(&req, out, out_cap, out_len);
    }

    case LX_KERNEL_STT: {
        if (!in || in_len < sizeof(lx_stt_req_t)) return -2;
        lx_stt_req_t req;
        memcpy(&req, in, sizeof(req));
        const int16_t *pcm = (const int16_t *)((const uint8_t *)in + sizeof(req));
        size_t n_samples = (in_len - sizeof(req)) / sizeof(int16_t);
        return run_stt_standalone(&req, pcm, n_samples, out, out_cap, out_len);
    }

    case LX_KERNEL_TTS: {
        if (!in || in_len < sizeof(lx_tts_req_t)) return -2;
        lx_tts_req_t req;
        memcpy(&req, in, sizeof(req));
        const char *text = (const char *)((const uint8_t *)in + sizeof(req));
        size_t text_len = in_len - sizeof(req);
        while (text_len > 0 && text[text_len - 1] == '\0') text_len--;
        return run_tts_standalone(&req, text, text_len, out, out_cap, out_len);
    }

    default:
        return -4;
    }
}
