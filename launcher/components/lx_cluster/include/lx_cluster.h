/*
 * lx_cluster — cross-board adaptive compute & interchange layer.
 *
 * Unifies Winter (ESP32-P4), Tessa (ESP32-S31), future Wi-Fi-less P4-Pico
 * nodes over EPPP, and PC/Atom companions (tools/pcompute_host.py) on one
 * lightweight LAN protocol:
 *   - UDP 5001: periodic capability beacons + automatic peer discovery
 *   - TCP 5000: framed compute RPC (server on Core 1 + adaptive client)
 *
 * When standalone or if a remote peer drops, jobs fall back locally so PAPPs
 * run unchanged anywhere.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LX_CLUSTER_MAGIC        0x434C5354u  /* "CLST" */
#define LX_CLUSTER_PROTO_VER    1
#define LX_CLUSTER_UDP_PORT     5001
#define LX_CLUSTER_TCP_PORT     5000
#define LX_CLUSTER_MAX_PEERS    32
#define LX_CLUSTER_MAX_PAYLOAD  (384 * 1024)

#define LX_RPC_MAGIC            0x50434D50u  /* "PCMP" */

/* Node capability bits */
#define LX_CLUSTER_CAP_DISPLAY     (1u << 0)
#define LX_CLUSTER_CAP_HEADLESS    (1u << 1)
#define LX_CLUSTER_CAP_WIFI        (1u << 2)
#define LX_CLUSTER_CAP_EPPP        (1u << 3)
#define LX_CLUSTER_CAP_PIE_SIMD    (1u << 4)
#define LX_CLUSTER_CAP_NATIVE_HOST (1u << 5)
#define LX_CLUSTER_CAP_MIC         (1u << 6)
#define LX_CLUSTER_CAP_SPEAKER     (1u << 7)
#define LX_CLUSTER_CAP_VOICE_AI    (1u << 8)
#define LX_CLUSTER_CAP_LLM         (1u << 9)
#define LX_CLUSTER_CAP_VISION      (1u << 10)
#define LX_CLUSTER_CAP_COMPILER    (1u << 11)
#define LX_CLUSTER_CAP_STORAGE     (1u << 12)

/* RPC commands */
enum {
    LX_RPC_PING   = 1,
    LX_RPC_SUBMIT = 2,
};

/* Built-in cross-architecture compute kernels */
enum {
    LX_KERNEL_ECHO        = 1,  /* raw bytes -> identical raw bytes                         */
    LX_KERNEL_CRC32       = 2,  /* raw bytes -> uint32_t IEEE CRC32                         */
    LX_KERNEL_PRIME_RANGE = 3,  /* {u32 start, u32 count} -> {u32 primes, u32 checksum}     */
    LX_KERNEL_MATMUL_F32  = 4,  /* {u32 M, N, K, float A[M*K], B[K*N]} -> float C[M*N]      */
    LX_KERNEL_MANDEL_TILE = 5,  /* lx_mandel_req_t -> uint8_t iters[w*h]                    */
    LX_KERNEL_SIMD_BENCH  = 6,  /* lx_simd_req_t -> lx_simd_resp_t (scalar vs 128-bit PIE)  */
    LX_KERNEL_COREMARK    = 7,  /* lx_coremark_req_t -> lx_coremark_resp_t (EEMBC CoreMark) */
    LX_KERNEL_GEMM_I8     = 8,  /* lx_gemm_i8_req_t -> int32 C[M*N] or lx_simd_resp_t bench */
    LX_KERNEL_MIC_REC     = 9,  /* lx_mic_rec_req_t -> lx_mic_rec_resp_hdr_t + int16 PCM    */
    LX_KERNEL_STT         = 10, /* lx_stt_req_t + int16 PCM -> lx_stt_resp_hdr_t + UTF-8    */
    LX_KERNEL_TTS         = 11, /* lx_tts_req_t + UTF-8 -> lx_tts_resp_hdr_t + int16 PCM    */
    LX_KERNEL_AGENT       = 12, /* UTF-8 JSON req {text,persona,src} -> UTF-8 JSON reply    */
};

/* Execution flags */
#define LX_CLUSTER_FLAG_AUTO          0u
#define LX_CLUSTER_FLAG_LOCAL_ONLY    (1u << 0)
#define LX_CLUSTER_FLAG_REMOTE_ONLY   (1u << 1)
#define LX_CLUSTER_FLAG_PREFER_REMOTE (1u << 2)

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t tcp_port;
    uint32_t node_id;
    uint32_t caps;
    uint16_t cpu_mhz;
    uint8_t  cores;
    uint8_t  active_jobs;
    uint32_t free_ram_kb;
    uint32_t jobs_done;
    char     arch[12];
    char     board[24];
    char     name[24];
} lx_cluster_beacon_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t cmd;
    uint16_t kernel;
    uint32_t job_id;
    uint32_t payload_len;
} lx_rpc_req_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    int16_t  status;
    uint16_t kernel;
    uint32_t job_id;
    uint32_t exec_us;
    uint32_t payload_len;
} lx_rpc_resp_t;

typedef struct __attribute__((packed)) {
    uint32_t start;
    uint32_t count;
} lx_prime_req_t;

typedef struct __attribute__((packed)) {
    uint32_t prime_count;
    uint32_t checksum;
} lx_prime_resp_t;

typedef struct __attribute__((packed)) {
    int32_t x0, y0, w, h;
    int32_t full_w, full_h, max_iter;
    float   cx, cy, scale;
} lx_mandel_req_t;

typedef struct __attribute__((packed)) {
    uint32_t length;       /* int16 elements, multiple of 32 (default 1024, max 4096) */
    uint32_t iters;        /* dot-product repetitions (default 4096, max 65536)       */
} lx_simd_req_t;

typedef struct __attribute__((packed)) {
    uint32_t scalar_us;    /* pure C int16 dot-product time (us)                      */
    uint32_t simd_us;      /* 128-bit PIE vector dot-product time (us)                */
    uint32_t total_macs;   /* length * iters                                          */
    int32_t  scalar_sum;   /* deterministic reference dot product                     */
    int32_t  simd_sum;     /* 128-bit PIE dot product (must equal scalar_sum)         */
    uint8_t  has_pie;      /* 1 if hardware 128-bit PIE ran                           */
    uint8_t  q_regs_used;  /* 128-bit Q registers exercised (8: q0..q7)               */
    uint8_t  verified;     /* 1 if simd_sum == scalar_sum                             */
    uint8_t  core_id;      /* CPU core that executed the PIE kernel                   */
} lx_simd_resp_t;

typedef struct __attribute__((packed)) {
    uint32_t iterations;   /* 0 = official EEMBC auto-scale (>=10s); >0 = fixed/core  */
    uint32_t threads;      /* 1 or 2 FreeRTOS contexts (0 defaults to all cores)      */
} lx_coremark_req_t;

typedef struct __attribute__((packed)) {
    uint32_t valid;        /* 1 = official EEMBC >=10s pass, 2 = short CRC pass, 0=err*/
    uint32_t iterations;   /* total iterations executed across all threads            */
    uint32_t threads;      /* threads actually run (1 or 2)                           */
    uint32_t elapsed_ms;   /* measured wall time (ms)                                 */
    float    iter_per_sec; /* CoreMark score (Iterations/Sec)                         */
    uint16_t crc_list;
    uint16_t crc_matrix;
    uint16_t crc_state;
    uint16_t crc_final;
} lx_coremark_resp_t;

typedef struct __attribute__((packed)) {
    uint32_t M;            /* 0 = PIE-128 int8 benchmark (1024x4096 MACs -> lx_simd_resp_t) */
    uint32_t N;            /* rows of B_T / cols of C                                       */
    uint32_t K;            /* shared inner dim (multiple of 64 uses PIE esp.vmulas.s8.xacc) */
    uint32_t flags;        /* bit 0 = bench mode (when M==0, N=length, K=iters)             */
    /* Followed by int8_t A[M*K], int8_t B_T[N*K] when M > 0 -> returns int32_t C[M*N]     */
} lx_gemm_i8_req_t;

typedef struct __attribute__((packed)) {
    uint32_t max_ms;       /* max capture ms (default 5000, max 10000)                      */
    uint32_t sample_rate;  /* output sample rate Hz (default 16000)                         */
    uint16_t silence_ms;   /* VAD silence stop ms after speech (default 900, 0 = fixed)     */
    uint16_t gain_db;      /* mic gain dB (default 24, max 42)                              */
} lx_mic_rec_req_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;  /* actual output sample rate Hz (16000)                          */
    uint32_t sample_count; /* number of int16_t mono samples following this header          */
    uint16_t peak_abs;     /* peak |sample| in captured clip (0..32767)                     */
    uint16_t vad_triggered;/* 1 if speech was detected                                      */
} lx_mic_rec_resp_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;  /* input PCM rate Hz (16000)                                     */
    uint32_t flags;        /* reserved (0)                                                  */
    /* Followed by int16_t mono PCM samples                                                */
} lx_stt_req_t;

typedef struct __attribute__((packed)) {
    uint16_t engine_id;    /* 1=Host-Whisper/Moonshine, 2=Host-Alt, 3=ESP32-Standalone      */
    uint16_t confidence;   /* 0..100                                                        */
    uint32_t text_len;     /* UTF-8 bytes following header (NUL-terminated)                 */
} lx_stt_resp_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;  /* desired output rate Hz (16000)                                */
    uint16_t speed_pct;    /* 50..200 (100 = normal)                                        */
    uint16_t voice_id;     /* 0 = default neural voice                                      */
    /* Followed by UTF-8 text                                                              */
} lx_tts_req_t;

typedef struct __attribute__((packed)) {
    uint32_t sample_rate;  /* output PCM rate Hz (16000)                                    */
    uint32_t sample_count; /* int16_t mono samples following header                         */
    uint16_t engine_id;    /* 1=Host-Piper-Neural, 2=Host-SAPI/espeak, 3=ESP32-Formant      */
    uint16_t reserved;
} lx_tts_resp_hdr_t;

typedef struct {
    uint32_t node_id;
    uint32_t ip_be;             /* IPv4 in network byte order (0 for local self if offline) */
    uint16_t tcp_port;
    uint16_t cpu_mhz;
    uint8_t  cores;
    uint8_t  active_jobs;
    uint8_t  is_self;
    uint8_t  is_static;
    uint32_t caps;
    uint32_t free_ram_kb;
    uint32_t jobs_done;
    uint32_t last_rtt_us;
    int64_t  last_seen_us;
    char     arch[12];
    char     board[24];
    char     name[24];
} lx_cluster_node_t;

typedef struct {
    uint32_t node_id;           /* node that actually executed the job                      */
    uint32_t exec_us;           /* compute time on worker (us)                              */
    uint32_t total_us;          /* end-to-end wall time including network (us)              */
    uint8_t  remote;            /* 1 if executed on a peer, 0 if executed locally           */
} lx_cluster_stat_t;

typedef struct {
    bool     enabled;
    uint8_t  role;              /* 0 = host (gateway), 1 = client (headless Pico)           */
    int8_t   tx_pin;
    int8_t   rx_pin;
    uint32_t baud;
    uint32_t peer_ip_be;        /* optional static peer IP across EPPP link                 */
} lx_cluster_eppp_cfg_t;

/* Lifecycle */
esp_err_t lx_cluster_init(void);
bool      lx_cluster_ready(void);

/* Discovery & status */
void lx_cluster_self(lx_cluster_node_t *out);
int  lx_cluster_peer_count(void);
int  lx_cluster_get_peers(lx_cluster_node_t *out, int max_peers);
esp_err_t lx_cluster_add_static_peer(const char *ip_str, uint16_t port);

/* Compute execution (target_node_id == 0 selects automatically; falls back locally unless REMOTE_ONLY) */
esp_err_t lx_cluster_exec(uint16_t kernel,
                          const void *in, size_t in_len,
                          void *out, size_t out_cap, size_t *out_len,
                          uint32_t target_node_id, uint32_t flags,
                          lx_cluster_stat_t *stat);

/* Direct local kernel execution (used by worker & fallback) */
int lx_cluster_run_kernel(uint16_t kernel,
                          const void *in, size_t in_len,
                          void *out, size_t out_cap, size_t *out_len);

/* EPPP inter-chip IP configuration persisted in NVS ("p4_eppp") */
void      lx_cluster_eppp_get(lx_cluster_eppp_cfg_t *out);
esp_err_t lx_cluster_eppp_set(const lx_cluster_eppp_cfg_t *cfg);

/* Distributed multi-node benchmarks & DevLink command handler */
int lx_cluster_benchmark(char *out, size_t out_size);
int lx_cluster_bench_simd(char *out, size_t out_size);
int lx_cluster_bench_gemm_i8(char *out, size_t out_size);
int lx_cluster_bench_coremark(uint32_t threads, uint32_t iterations, char *out, size_t out_size);
int lx_cluster_devlink(const char *cmd, char *out, size_t out_size);

#ifdef __cplusplus
}
#endif
