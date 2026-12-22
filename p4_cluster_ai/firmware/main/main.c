/*
 * Needle 2 on Waveshare ESP32-P4-Pico (rev v3.2 @ 400 MHz, 32 MB Flash, 32 MB Hex PSRAM).
 *
 * Identical firmware for Pico #2 and Pico #3:
 *   - Copies 13.1 MB needle2.cact from flash into 200 MHz 16-bit Hex PSRAM at boot.
 *   - Dual-core HP RISC-V row-parallel GEMV (Core 0 + Core 1).
 *   - Byte-level grammar-locked JSON tool calling (nd_grammar.c) wired to Pico #1's p4box schema.
 *   - 2-Pico GPIO UART1 Pipeline Split (!mode solo | pipe0 | pipe1) over TX=GPIO21, RX=GPIO22 @ 4 Mbps:
 *       pipe0 (Pico #2): runs layers [0 .. split-1], streams boundary lanes to pipe1.
 *       pipe1 (Pico #3): runs layers [split .. n_layers-1] + logits + grammar, returns sampled token.
 *     During prompt prefill/priming, both Picos run simultaneously in a 2-stage pipeline!
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_partition.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "nd_cact.h"
#include "nd_grammar.h"
#include "nd_model.h"
#include "nd_pie_p4.h"
#include "nd_quant.h"
#include "nd_sample.h"
#include "nd_tokenizer.h"
#include "p4_spi_bus.h"
#include "tools_schema.h"

#define MAX_NEW          96
#define ND_LINE_MAX      6144

/* Right-header 5-pin bridge on Master (Pico #1 <-> Winter-Headless):
 *   Pico #1 GPIO 20 (REQ)  -> Winter-Headless GPIO 22
 *   Pico #1 GPIO 21 (MOSI) -> Winter-Headless GPIO 21
 *   Pico #1 GND            <-> Winter-Headless GND
 *   Pico #1 GPIO 22 (MISO) <- Winter-Headless GPIO 5
 *   Pico #1 GPIO 23 (ACK)  <- Winter-Headless GPIO 3
 */
#define HOST_REQ_GPIO    GPIO_NUM_20
#define HOST_MOSI_GPIO   GPIO_NUM_21
#define HOST_MISO_GPIO   GPIO_NUM_22
#define HOST_ACK_GPIO    GPIO_NUM_23

/* Inter-Pico UART1 pipeline bus (legacy !mode pipe*, TX=21, RX=22) */
#define PIPE_UART_NUM    UART_NUM_1
#define PIPE_TX_GPIO     GPIO_NUM_21
#define PIPE_RX_GPIO     GPIO_NUM_22
#define PIPE_BAUD        4000000

#define PIPE_MAGIC       0x50344E32u /* "P4N2" */

typedef enum {
    MODE_SOLO  = 0,
    MODE_PIPE0 = 1, /* Stage 0 (Pico #1): UART1 ring */
    MODE_PIPE1 = 2, /* Stage 1 (Pico #2): UART1 ring */
    MODE_PIPE2 = 3, /* Stage 2 (Pico #3): UART1 ring */
    MODE_SPI0  = 4, /* Stage 0 (Pico #1): 20-40 MHz Full-Duplex DMA SPI2 Master */
    MODE_SPI1  = 5, /* Stage 1 (Pico #3): SPI2 Slave CS=GPIO2, RDY=GPIO6, L9..17 */
    MODE_SPI2  = 6, /* Stage 2 (Pico #2): SPI2 Slave CS=GPIO2, RDY=GPIO5, L18..26 + grammar */
} node_mode_t;

typedef enum {
    PMSG_RESET    = 1,
    PMSG_SNAPSHOT = 2,
    PMSG_REWIND   = 3,
    PMSG_PREFILL  = 4, /* Stage0 -> Stage1: boundary lanes (no sample needed) */
    PMSG_DECODE   = 5, /* Stage0 -> Stage1: boundary lanes -> Stage1 returns sampled token */
    PMSG_ACK      = 6, /* Stage1 -> Stage0: token_id / status */
    PMSG_SYNC_SMP = 7, /* Stage0 -> Stage1: reset sampler + forced token */
} pipe_cmd_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t cmd;
    uint16_t flags;
    uint32_t token;
    uint32_t payload_bytes;
} pipe_hdr_t;

static const char TOOLS_RAW[] = ND_TOOLS_JSON;
static char       TOOLS_JSON[sizeof(TOOLS_RAW)];

static nd_model    s_model;
static nd_grammar  s_grammar;
static nd_sampler  s_usb_smp;
static node_mode_t s_mode         = MODE_SOLO;
static uint32_t    s_split_layer  = 9;  /* 3-Pico default: [0..8] | [9..17] | [18..26] */
static uint32_t    s_split_layer2 = 18;
static int         s_pipe_stages  = 3;  /* 2 or 3 stages on GPIO UART1 ring */
static int         s_spi_stages   = 2;  /* 2 (Pico #1+#3) or 3 (Pico #1+#3+#2) on SPI2 rail */
static int         s_spi_mhz      = 20; /* SPI2 clock speed (10..40 MHz) */
static int         s_show_think   = 0;  /* default fast tool-call mode (toggle with !think 1) */
static bool        s_pipe_inited  = false;
static bool        s_host_inited  = false;
static bool        s_host_enabled = true; /* auto-forward run_skill / ask_host over UART1 bridge */
static p4spi_frame_t *s_spi_f0    = NULL;
static p4spi_frame_t *s_spi_f1    = NULL;
static p4spi_frame_t *s_spi_nop   = NULL;
static p4spi_frame_t *s_spi_rx    = NULL;

static void pack_lanes_f16(const nd_model *m, uint16_t *dst);
static void unpack_lanes_f16(nd_model *m, const uint16_t *src);

static void spi_ensure_frames(void)
{
    if (!s_spi_f0)  s_spi_f0  = p4spi_alloc_frame();
    if (!s_spi_f1)  s_spi_f1  = p4spi_alloc_frame();
    if (!s_spi_nop) s_spi_nop = p4spi_alloc_frame();
    if (!s_spi_rx)  s_spi_rx  = p4spi_alloc_frame();
    if (s_spi_nop) { s_spi_nop->magic = P4SPI_MAGIC; s_spi_nop->cmd = SPICMD_NOP; }
}

static int spi_master_ctl(int slave_idx, uint16_t cmd, uint16_t flags, uint32_t tok)
{
    spi_ensure_frames();
    s_spi_f0->magic = P4SPI_MAGIC;
    s_spi_f0->cmd   = cmd;
    s_spi_f0->flags = flags;
    s_spi_f0->token = tok;
    if (p4spi_master_xfer(slave_idx, s_spi_f0, s_spi_rx, 5000) != 0) return -1;
    if (p4spi_master_xfer(slave_idx, s_spi_nop, s_spi_rx, 5000) != 0) return -2;
    return (s_spi_rx->magic == P4SPI_MAGIC && s_spi_rx->cmd == SPICMD_ACK) ? 0 : -3;
}

static int spi_master_ctl_all(uint16_t cmd, uint16_t flags, uint32_t tok)
{
    int rc = spi_master_ctl(1, cmd, flags, tok);
    if (rc != 0) return rc;
    if (s_spi_stages >= 3) {
        rc = spi_master_ctl(2, cmd, flags, tok);
    }
    return rc;
}

static int spi_final_slave(void)
{
    return (s_spi_stages >= 3) ? 2 : 1;
}

/* True 2-stage or 3-stage overlapping DMA SPI2 pipeline for priming/prefill! */
static int spi_pipe_prefill(const uint32_t *ids, int n, int decode_last, uint32_t *out_tok, int show_prog)
{
    spi_ensure_frames();
    int64_t t0 = esp_timer_get_time();

    if (s_spi_stages == 2) {
        for (int step = 0; step <= n; step++) {
            if (step < n) {
                nd_model_step_stage0(&s_model, ids[step], s_split_layer);
                s_spi_f0->magic = P4SPI_MAGIC;
                s_spi_f0->cmd   = (step + 1 == n && decode_last) ? SPICMD_DECODE : SPICMD_PREFILL;
                s_spi_f0->flags = 0;
                s_spi_f0->token = ids[step];
                s_spi_f0->seq   = (uint32_t)step;
                pack_lanes_f16(&s_model, s_spi_f0->lanes);
            }
            const p4spi_frame_t *tx1 = (step < n) ? s_spi_f0 : s_spi_nop;
            if (p4spi_master_xfer(1, tx1, s_spi_rx, 5000) != 0) {
                printf("ERR spi2_s1_xfer step=%d\n", step);
                return -1;
            }
            if (step == n && out_tok) {
                *out_tok = s_spi_rx->token;
            }
            if (show_prog && step >= 1 && ((step % 16 == 0) || step == n)) {
                double el = (esp_timer_get_time() - t0) / 1000000.0;
                printf("EVT priming %d/%d (%.1fs, %.2f tok/s)\n",
                       step, n, el, step / (el > 0.001 ? el : 0.001));
                fflush(stdout);
            }
        }
        return 0;
    }

    for (int step = 0; step <= n + 1; step++) {
        /* 1. Compute Stage 0 on Master while S1 & S2 compute previous tokens in parallel! */
        if (step < n) {
            nd_model_step_stage0(&s_model, ids[step], s_split_layer);
            s_spi_f0->magic = P4SPI_MAGIC;
            s_spi_f0->cmd   = SPICMD_PREFILL;
            s_spi_f0->flags = 0;
            s_spi_f0->token = ids[step];
            s_spi_f0->seq   = (uint32_t)step;
            pack_lanes_f16(&s_model, s_spi_f0->lanes);
        }
        /* 2. Full-duplex swap with Stage-1 (Pico #3): send step, receive step-1 */
        if (step <= n) {
            const p4spi_frame_t *tx1 = (step < n) ? s_spi_f0 : s_spi_nop;
            if (p4spi_master_xfer(1, tx1, s_spi_f1, 5000) != 0) {
                printf("ERR spi_s1_xfer step=%d\n", step);
                return -1;
            }
        }
        /* 3. Full-duplex swap with Stage-2 (Pico #2): send step-1, receive step-2 ACK */
        if (step >= 1) {
            if (step <= n) {
                s_spi_f1->magic = P4SPI_MAGIC;
                s_spi_f1->cmd   = (step == n && decode_last) ? SPICMD_DECODE : SPICMD_PREFILL;
                s_spi_f1->flags = 0;
                s_spi_f1->token = ids[step - 1];
                s_spi_f1->seq   = (uint32_t)(step - 1);
                if (p4spi_master_xfer(2, s_spi_f1, s_spi_rx, 5000) != 0) {
                    printf("ERR spi_s2_xfer step=%d\n", step);
                    return -2;
                }
            } else {
                if (p4spi_master_xfer(2, s_spi_nop, s_spi_rx, 5000) != 0) {
                    printf("ERR spi_s2_drain\n");
                    return -3;
                }
                if (out_tok) *out_tok = s_spi_rx->token;
            }
        }
        if (show_prog && step >= 2 && (((step - 1) % 16 == 0) || step - 1 == n)) {
            int done = step - 1;
            double el = (esp_timer_get_time() - t0) / 1000000.0;
            printf("EVT priming %d/%d (%.1fs, %.2f tok/s)\n",
                   done, n, el, done / (el > 0.001 ? el : 0.001));
            fflush(stdout);
        }
    }
    return 0;
}

static int spi_pipe_decode_step(uint32_t id, uint32_t *out_tok)
{
    spi_ensure_frames();
    nd_model_step_stage0(&s_model, id, s_split_layer);
    s_spi_f0->magic = P4SPI_MAGIC;
    s_spi_f0->cmd   = SPICMD_DECODE;
    s_spi_f0->flags = 0;
    s_spi_f0->token = id;
    pack_lanes_f16(&s_model, s_spi_f0->lanes);

    if (s_spi_stages == 2) {
        if (p4spi_master_xfer(1, s_spi_f0, s_spi_rx, 5000) != 0) return -1;
        if (p4spi_master_xfer(1, s_spi_nop, s_spi_rx, 5000) != 0) return -2;
        if (out_tok) *out_tok = s_spi_rx->token;
        return 0;
    }

    if (p4spi_master_xfer(1, s_spi_f0, s_spi_rx, 5000) != 0) return -1;
    if (p4spi_master_xfer(1, s_spi_nop, s_spi_f1, 5000) != 0) return -2;

    s_spi_f1->magic = P4SPI_MAGIC;
    s_spi_f1->cmd   = SPICMD_DECODE;
    s_spi_f1->flags = 0;
    s_spi_f1->token = id;
    if (p4spi_master_xfer(2, s_spi_f1, s_spi_rx, 5000) != 0) return -3;
    if (p4spi_master_xfer(2, s_spi_nop, s_spi_rx, 5000) != 0) return -4;
    if (out_tok) *out_tok = s_spi_rx->token;
    return 0;
}

static void spi_slave_worker_loop(int slave_idx)
{
    nd_sampler smp;
    nd_sampler_init(&smp, &s_model.tok, &s_grammar);
    if (p4spi_slave_init(slave_idx) != 0) return;

    p4spi_frame_t *tx = p4spi_alloc_frame();
    p4spi_frame_t *rx = p4spi_alloc_frame();
    if (!tx || !rx) { printf("ERR spi_slave_oom\n"); return; }

    tx->magic = P4SPI_MAGIC;
    tx->cmd   = SPICMD_ACK;

    uint32_t l0 = (slave_idx == 1) ? s_split_layer : s_split_layer2;
    uint32_t l1 = (slave_idx == 1) ? s_split_layer2 : s_model.n_layers;
    int is_final = (slave_idx == 2) ? 1 : 0;
    printf("EVT spi_worker role=S%d final=%d layers=%u..%u\n",
           slave_idx, is_final, (unsigned)l0, (unsigned)(l1 - 1));
    fflush(stdout);

    for (;;) {
        if (p4spi_slave_xfer(tx, rx, 0) != 0) continue;
        if (rx->magic != P4SPI_MAGIC) {
            tx->magic = P4SPI_MAGIC;
            tx->cmd   = SPICMD_ACK;
            tx->token = 0xBAD00001u;
            continue;
        }
        tx->magic = P4SPI_MAGIC;
        tx->cmd   = SPICMD_ACK;
        tx->flags = 0;
        tx->seq   = rx->seq;
        tx->token = rx->token;

        if (rx->cmd == SPICMD_NOP) {
            /* keep clean ACK */
        } else if (rx->cmd == SPICMD_PING) {
            memcpy(tx->lanes, rx->lanes, sizeof(tx->lanes));
        } else if (rx->cmd == SPICMD_CONFIG) {
            is_final = (rx->flags & 0x8000u) ? 1 : 0;
            l0       = (rx->flags >> 8) & 0x7Fu;
            l1       = rx->flags & 0xFFu;
            if (l1 > s_model.n_layers) l1 = s_model.n_layers;
            nd_model_reset(&s_model);
            nd_sampler_init(&smp, &s_model.tok, &s_grammar);
            printf("EVT spi_cfg role=S%d final=%d layers=%u..%u\n",
                   slave_idx, is_final, (unsigned)l0, (unsigned)(l1 - 1));
            fflush(stdout);
        } else if (rx->cmd == SPICMD_RESET) {
            nd_model_reset(&s_model);
        } else if (rx->cmd == SPICMD_SNAPSHOT) {
            nd_model_snapshot(&s_model);
            tx->token = s_model.n_sink;
        } else if (rx->cmd == SPICMD_REWIND) {
            nd_model_rewind(&s_model);
        } else if (rx->cmd == SPICMD_SYNC_SMP) {
            if (rx->flags == 0) nd_sampler_init(&smp, &s_model.tok, &s_grammar);
            else nd_sample_accept(&smp, rx->token);
        } else if (rx->cmd == SPICMD_PREFILL || rx->cmd == SPICMD_DECODE) {
            unpack_lanes_f16(&s_model, rx->lanes);
            if (!is_final) {
                nd_model_step_stage_mid(&s_model, rx->token, l0, l1);
                pack_lanes_f16(&s_model, tx->lanes);
            } else {
                const float *lg = nd_model_step_stage1(&s_model, rx->token, l0);
                uint32_t out_tok = 0;
                if (rx->cmd == SPICMD_DECODE) {
                    out_tok = nd_sample_hidden(&s_model, &smp, lg);
                    if (out_tok != (uint32_t)-1 && out_tok != ND_EOS_ID && out_tok != ND_IM_END_ID)
                        nd_sample_accept(&smp, out_tok);
                }
                tx->token = out_tok;
            }
        }
    }
}

/* Compact FP16 lane packing (4*512*2 = 4096 bytes, 2x faster over UART/SPI/USB!) */
static uint16_t    s_lane_f16[ND_MAX_LANES * 512];

static void pack_lanes_f16(const nd_model *m, uint16_t *dst)
{
    uint32_t n = m->lanes * m->d_model;
    for (uint32_t i = 0; i < n; i++)
        dst[i] = nd_f32_to_f16(m->lane[i]);
}

static void unpack_lanes_f16(nd_model *m, const uint16_t *src)
{
    uint32_t n = m->lanes * m->d_model;
    for (uint32_t i = 0; i < n; i++)
        m->lane[i] = nd_f16(src[i]);
}

static const char B64_ENC[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void print_b64(const uint8_t *src, size_t len)
{
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = ((uint32_t)src[i] << 16) |
                     ((i + 1 < len ? (uint32_t)src[i + 1] : 0u) << 8) |
                     (i + 2 < len ? (uint32_t)src[i + 2] : 0u);
        putchar(B64_ENC[(v >> 18) & 63]);
        putchar(B64_ENC[(v >> 12) & 63]);
        putchar(i + 1 < len ? B64_ENC[(v >> 6) & 63] : '=');
        putchar(i + 2 < len ? B64_ENC[v & 63] : '=');
    }
}

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static size_t decode_b64(const char *s, uint8_t *dst, size_t cap)
{
    size_t w = 0;
    while (*s && w < cap) {
        int a = b64_val(s[0]);
        int b = s[1] ? b64_val(s[1]) : -1;
        if (a < 0 || b < 0) break;
        int c = (s[2] && s[2] != '=') ? b64_val(s[2]) : -1;
        int d = (s[3] && s[3] != '=') ? b64_val(s[3]) : -1;
        if (w < cap) dst[w++] = (uint8_t)((a << 2) | (b >> 4));
        if (c >= 0 && w < cap) dst[w++] = (uint8_t)(((b & 15) << 4) | (c >> 2));
        if (d >= 0 && w < cap) dst[w++] = (uint8_t)(((c & 3) << 6) | d);
        if (!s[1] || !s[2] || !s[3]) break;
        s += 4;
    }
    return w;
}

/* ── Second-core GEMV worker (Core 0 + Core 1 @ 400 MHz) ────────────────── */
static SemaphoreHandle_t s_go, s_done;
static nd_row_fn         s_fn;
static void             *s_ctx;
static uint32_t          s_r0, s_r1;

static void worker_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_go, portMAX_DELAY);
        s_fn(s_ctx, s_r0, s_r1);
        xSemaphoreGive(s_done);
    }
}

static void rows_dual_core(nd_row_fn fn, void *ctx, uint32_t nrows)
{
    uint32_t half = nrows / 2;
    if (half < 2 || !s_go) {
        fn(ctx, 0, nrows);
        return;
    }
    s_fn  = fn;
    s_ctx = ctx;
    s_r0  = half;
    s_r1  = nrows;
    xSemaphoreGive(s_go);
    fn(ctx, 0, half);
    xSemaphoreTake(s_done, portMAX_DELAY);
}

static void worker_start(void)
{
    s_go   = xSemaphoreCreateBinary();
    s_done = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(worker_task, "nd_worker", 8192, NULL,
                            configMAX_PRIORITIES - 2, NULL, 1);
    nd_parallel_rows = rows_dual_core;
}

/* ── Inter-Pico UART1 Pipeline Link (4 Mbps, TX=21, RX=22) ──────────────── */
static void pipe_uart_init(void)
{
    if (s_pipe_inited) return;
    uart_config_t cfg = {
        .baud_rate  = PIPE_BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(PIPE_UART_NUM, 16384, 16384, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PIPE_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(PIPE_UART_NUM, PIPE_TX_GPIO, PIPE_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    s_pipe_inited = true;
}

static int pipe_write_all(const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0) {
        int n = uart_write_bytes(PIPE_UART_NUM, (const char *)p, len);
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int pipe_read_all(void *buf, size_t len, uint32_t timeout_ms)
{
    uint8_t *p = (uint8_t *)buf;
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000LL;
    while (len > 0) {
        int64_t rem_ms = (deadline - esp_timer_get_time()) / 1000LL;
        if (rem_ms <= 0) return -1;
        int n = uart_read_bytes(PIPE_UART_NUM, p, len, pdMS_TO_TICKS(rem_ms > 50 ? 50 : rem_ms));
        if (n > 0) {
            p += n;
            len -= (size_t)n;
        }
    }
    return 0;
}

static int pipe_send_msg(uint16_t cmd, uint16_t flags, uint32_t token, const void *payload, uint32_t bytes)
{
    pipe_hdr_t h = { PIPE_MAGIC, cmd, flags, token, bytes };
    if (pipe_write_all(&h, sizeof(h)) != 0) return -1;
    if (bytes > 0 && payload) {
        if (pipe_write_all(payload, bytes) != 0) return -1;
    }
    return 0;
}

static int pipe_recv_hdr(pipe_hdr_t *h, uint32_t timeout_ms)
{
    if (pipe_read_all(h, sizeof(*h), timeout_ms) != 0) return -1;
    return (h->magic == PIPE_MAGIC) ? 0 : -2;
}

/* ── Winter-Headless 5-Pin 2-Phase Synchronous Half-Duplex REQ/ACK Bridge ──
 * 100% lossless, zero baud-rate drift, zero /dev/mem, contention-free turnaround!
 * Uses the 3 proven-working signal lines + center GND:
 *   Pico #1 GPIO 20 (REQ)  -> Winter-Headless GPIO 22
 *   Pico #1 GPIO 21 (DATA) <-> Winter-Headless GPIO 21 (half-duplex bidirectional!)
 *   Pico #1 GPIO 23 (ACK)  <- Winter-Headless GPIO 3
 *   Pico #1 GPIO 22        (kept high-Z input)
 */
static int s_host_req_lvl = 0;
static int s_host_ack_lvl = 0;

static void host_data_dir(bool is_out)
{
    if (is_out) {
        gpio_set_direction(HOST_MOSI_GPIO, GPIO_MODE_OUTPUT);
    } else {
        gpio_set_direction(HOST_MOSI_GPIO, GPIO_MODE_INPUT);
        gpio_set_pull_mode(HOST_MOSI_GPIO, GPIO_PULLDOWN_ONLY);
    }
}

static void host_uart_init(void)
{
    if (s_host_inited || s_pipe_inited) return;

    gpio_reset_pin(HOST_REQ_GPIO);
    gpio_set_direction(HOST_REQ_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(HOST_REQ_GPIO, 0);
    s_host_req_lvl = 0;

    gpio_reset_pin(HOST_MOSI_GPIO);
    host_data_dir(false); /* idle high-Z input until transmitting */

    gpio_reset_pin(HOST_MISO_GPIO);
    gpio_set_direction(HOST_MISO_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HOST_MISO_GPIO, GPIO_PULLDOWN_ONLY);

    gpio_reset_pin(HOST_ACK_GPIO);
    gpio_set_direction(HOST_ACK_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HOST_ACK_GPIO, GPIO_PULLDOWN_ONLY);

    s_host_ack_lvl = gpio_get_level(HOST_ACK_GPIO);
    s_host_inited = true;
}

static int host_xfer_bit(bool is_tx, int tx_bit, uint32_t timeout_ms)
{
    if (is_tx) gpio_set_level(HOST_MOSI_GPIO, tx_bit & 1);
    s_host_req_lvl ^= 1;
    gpio_set_level(HOST_REQ_GPIO, s_host_req_lvl);

    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000LL;
    int poll = 0;
    while (gpio_get_level(HOST_ACK_GPIO) == s_host_ack_lvl) {
        if (esp_timer_get_time() >= deadline) return -1;
        if (++poll > 200) {
            vTaskDelay(1);
            poll = 0;
        } else {
            esp_rom_delay_us(5);
        }
    }
    s_host_ack_lvl ^= 1;
    return is_tx ? 0 : (gpio_get_level(HOST_MOSI_GPIO) & 1);
}

static int host_tx_byte(uint8_t tx, uint32_t first_bit_ms)
{
    for (int b = 7; b >= 0; b--) {
        if (host_xfer_bit(true, (tx >> b) & 1, (b == 7) ? first_bit_ms : 500) < 0)
            return -1;
    }
    return 0;
}

static int host_rx_byte(uint8_t *rx_out, uint32_t first_bit_ms)
{
    uint8_t rx = 0;
    for (int b = 7; b >= 0; b--) {
        int r = host_xfer_bit(false, 0, (b == 7) ? first_bit_ms : 500);
        if (r < 0) return -1;
        rx = (uint8_t)((rx << 1) | (uint8_t)r);
    }
    if (rx_out) *rx_out = rx;
    return 0;
}

static void json_escape_copy(const char *src, char *dst, size_t cap)
{
    size_t w = 0;
    for (; *src && w + 2 < cap; src++) {
        if (*src == '"' || *src == '\\') dst[w++] = '\\';
        if ((unsigned char)*src >= 0x20) dst[w++] = *src;
    }
    dst[w] = '\0';
}

static int host_rpc(const char *req_json, uint32_t first_byte_ms, uint32_t total_ms)
{
    static char rxbuf[2048];
    host_uart_init();
    if (!s_host_inited) return -1;

    /* 1. TX Phase: drive DATA (GPIO 21) as OUTPUT */
    s_host_ack_lvl = gpio_get_level(HOST_ACK_GPIO);
    host_data_dir(true);
    size_t len = strlen(req_json);
    if (len > 1024) len = 1024;

    uint8_t hdr[4] = { 0xA5u, 0x5Au, (uint8_t)(len & 0xFFu), (uint8_t)((len >> 8) & 0xFFu) };
    for (int i = 0; i < 4; i++) {
        if (host_tx_byte(hdr[i], (i == 0) ? first_byte_ms : 500) != 0) {
            host_data_dir(false);
            printf("HOST_OFFLINE\n");
            fflush(stdout);
            return -2;
        }
    }
    for (size_t i = 0; i < len; i++) {
        if (host_tx_byte((uint8_t)req_json[i], 500) != 0) {
            host_data_dir(false);
            printf("HOST_OFFLINE\n");
            fflush(stdout);
            return -3;
        }
    }

    /* 2. Turnaround: release DATA (GPIO 21) to high-Z INPUT before clocking response! */
    host_data_dir(false);

    /* 3. RX Phase: first bit waits up to total_ms while Winter-Headless runs the command! */
    uint8_t rhdr[4] = {0};
    for (int i = 0; i < 4; i++) {
        if (host_rx_byte(&rhdr[i], (i == 0) ? total_ms : 500) != 0) {
            printf("HOST_TIMEOUT\n");
            fflush(stdout);
            return -4;
        }
    }
    if (rhdr[0] != 0x5Au || rhdr[1] != 0xA5u) {
        printf("HOST_BAD_HDR %02x %02x\n", rhdr[0], rhdr[1]);
        fflush(stdout);
        return -5;
    }
    uint32_t rlen = (uint32_t)rhdr[2] | ((uint32_t)rhdr[3] << 8);
    if (rlen >= sizeof(rxbuf)) rlen = sizeof(rxbuf) - 1;
    for (uint32_t i = 0; i < rlen; i++) {
        uint8_t ch = 0;
        if (host_rx_byte(&ch, 500) != 0) {
            printf("HOST_TRUNC %u/%u\n", (unsigned)i, (unsigned)rlen);
            fflush(stdout);
            return -6;
        }
        rxbuf[i] = (char)ch;
    }
    /* 4. Final release-confirm bit: ensures Slave switched DATA back to INPUT */
    (void)host_xfer_bit(false, 0, 500);
    rxbuf[rlen] = '\0';
    printf("HOST_RES %s\n", rxbuf);
    fflush(stdout);
    return 0;
}

/* ── Argument Parsing & Tool Handlers ───────────────────────────────────── */
static int arg_str(const char *json, const char *key, char *out, size_t cap)
{
    char quoted[ND_GR_STRLEN + 4];
    const char *p;
    size_t w = 0;
    snprintf(quoted, sizeof(quoted), "\"%s\"", key);
    p = strstr(json, quoted);
    if (!p) return 0;
    p = strchr(p + strlen(quoted), ':');
    if (!p) return 0;
    p = strchr(p, '"');
    if (!p) return 0;
    p++;
    while (*p && *p != '"' && w + 1 < cap) out[w++] = *p++;
    out[w] = '\0';
    return w > 0;
}

static float arg_num(const char *json, const char *key, float dflt)
{
    char quoted[ND_GR_STRLEN + 4];
    const char *p;
    snprintf(quoted, sizeof(quoted), "\"%s\"", key);
    p = strstr(json, quoted);
    if (!p) return dflt;
    p = strchr(p + strlen(quoted), ':');
    if (!p) return dflt;
    return (float)atof(p + 1);
}

static void dispatch_call(const char *generated)
{
    const char *call = strstr(generated, "<tool_call>");
    const char *end  = call ? strstr(call, "</tool_call>") : NULL;
    char name[ND_GR_STRLEN] = "";

    if (!call || !arg_str(call, "name", name, sizeof(name))) {
        printf("ACT none\n");
        fflush(stdout);
        return;
    }

    /* Emit raw schema-verified JSON payload for Pico #1 / Pi3B host execution */
    printf("CALL ");
    if (end) {
        const char *js = call + strlen("<tool_call>");
        fwrite(js, 1, (size_t)(end - js), stdout);
    } else {
        printf("%s", call + strlen("<tool_call>"));
    }
    printf("\n");

    /* Direct local hardware execution when gpio is requested */
    if (!strcmp(name, "gpio") || !strcmp(name, "gpio_set")) {
        int pin = (int)arg_num(call, "pin", -1);
        char state[16] = "";
        arg_str(call, "state", state, sizeof(state));
        if (pin >= 0 && pin <= 54 && pin != PIPE_TX_GPIO && pin != PIPE_RX_GPIO) {
            gpio_reset_pin((gpio_num_t)pin);
            gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
            if (!strcmp(state, "on")) {
                gpio_set_level((gpio_num_t)pin, 1);
            } else if (!strcmp(state, "off")) {
                gpio_set_level((gpio_num_t)pin, 0);
            } else if (!strcmp(state, "blink")) {
                for (int b = 0; b < 3; b++) {
                    gpio_set_level((gpio_num_t)pin, 1);
                    vTaskDelay(pdMS_TO_TICKS(150));
                    gpio_set_level((gpio_num_t)pin, 0);
                    vTaskDelay(pdMS_TO_TICKS(150));
                }
            }
        }
        printf("ACT gpio pin=%d state=%s\n", pin, state);
    } else if (!strcmp(name, "persona") || !strcmp(name, "set_persona")) {
        char p[32] = "", pe[64], req[160];
        if (!arg_str(call, "id", p, sizeof(p))) arg_str(call, "persona", p, sizeof(p));
        printf("ACT persona id=%s\n", p);
        fflush(stdout);
        if (s_host_enabled && (s_mode == MODE_SPI0 || s_mode == MODE_SOLO)) {
            json_escape_copy(p, pe, sizeof(pe));
            snprintf(req, sizeof(req), "{\"op\":\"persona\",\"persona\":\"%s\"}", pe);
            host_rpc(req, 1500, 5000);
        }
    } else if (!strcmp(name, "skill") || !strcmp(name, "run_skill")) {
        char sk[48] = "", arg[96] = "", sk_e[96], arg_e[192], req[360];
        arg_str(call, "skill", sk, sizeof(sk));
        arg_str(call, "arg", arg, sizeof(arg));
        printf("ACT skill name=%s arg=%s\n", sk, arg);
        fflush(stdout);
        if (s_host_enabled && (s_mode == MODE_SPI0 || s_mode == MODE_SOLO)) {
            json_escape_copy(sk, sk_e, sizeof(sk_e));
            json_escape_copy(arg, arg_e, sizeof(arg_e));
            snprintf(req, sizeof(req), "{\"op\":\"skill\",\"skill\":\"%s\",\"arg\":\"%s\"}", sk_e, arg_e);
            host_rpc(req, 1500, 8000);
        }
    } else if (!strcmp(name, "host") || !strcmp(name, "ask_host")) {
        char tgt[24] = "", q[160] = "", q_e[320], req[400];
        if (!arg_str(call, "op", tgt, sizeof(tgt))) arg_str(call, "target", tgt, sizeof(tgt));
        if (!arg_str(call, "text", q, sizeof(q))) arg_str(call, "query", q, sizeof(q));
        printf("ACT host op=%s text=%s\n", tgt, q);
        fflush(stdout);
        if (s_host_enabled && (s_mode == MODE_SPI0 || s_mode == MODE_SOLO)) {
            if (!strcmp(tgt, "bash")) {
                json_escape_copy(q, q_e, sizeof(q_e));
                snprintf(req, sizeof(req), "{\"op\":\"bash\",\"cmd\":\"%s\"}", q_e);
                host_rpc(req, 1500, 8000);
            } else if (!strcmp(tgt, "note")) {
                json_escape_copy(q, q_e, sizeof(q_e));
                snprintf(req, sizeof(req), "{\"op\":\"note_save\",\"topic\":\"note\",\"text\":\"%s\"}", q_e);
                host_rpc(req, 1500, 5000);
            } else if (!strcmp(tgt, "gpio")) {
                int pin = -1;
                for (const char *p = q; *p; p++) {
                    if (*p >= '0' && *p <= '9') { pin = atoi(p); break; }
                }
                const char *st = strstr(q, "blink") ? "blink" : (strstr(q, "off") ? "off" : "on");
                if (pin >= 0 && pin <= 54 && pin != PIPE_TX_GPIO && pin != PIPE_RX_GPIO) {
                    gpio_reset_pin((gpio_num_t)pin);
                    gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
                    if (!strcmp(st, "on")) gpio_set_level((gpio_num_t)pin, 1);
                    else if (!strcmp(st, "off")) gpio_set_level((gpio_num_t)pin, 0);
                    else {
                        for (int b = 0; b < 3; b++) {
                            gpio_set_level((gpio_num_t)pin, 1); vTaskDelay(pdMS_TO_TICKS(150));
                            gpio_set_level((gpio_num_t)pin, 0); vTaskDelay(pdMS_TO_TICKS(150));
                        }
                    }
                }
                printf("ACT gpio pin=%d state=%s\n", pin, st);
                fflush(stdout);
            }
        }
    } else {
        printf("ACT %s\n", name);
    }
    fflush(stdout);
}

/* ── Prefix Priming (Solo or 2-Pico Pipelined!) ─────────────────────────── */
static void prime_prefix(void)
{
    static uint32_t ids[512];
    static char     pre[2048];
    int64_t         t0 = esp_timer_get_time();
    int             n, i;

    snprintf(pre, sizeof(pre), "<|im_start|>user\n<tools>%s</tools>", TOOLS_JSON);
    nd_model_reset(&s_model);
    if (s_mode == MODE_PIPE0) {
        pipe_send_msg(PMSG_RESET, 0, 0, NULL, 0);
        pipe_hdr_t ack;
        pipe_recv_hdr(&ack, 2000);
    } else if (s_mode == MODE_SPI0) {
        spi_master_ctl_all(SPICMD_RESET, 0, 0);
    }

    ids[0] = ND_BOS_ID;
    n = nd_tok_encode(&s_model.tok, pre, strlen(pre), ids + 1,
                      (uint32_t)(sizeof(ids) / sizeof(ids[0]) - 1));
    if (n < 0) {
        printf("ERR prefix_too_long\n");
        return;
    }
    n += 1;
    printf("EVT priming mode=%d stages=%d tokens=%d\n", (int)s_mode, s_spi_stages, n);
    fflush(stdout);

    if (s_mode == MODE_SPI0) {
        spi_pipe_prefill(ids, n, 0, NULL, 1);
        spi_master_ctl_all(SPICMD_SNAPSHOT, 0, 0);
    } else {
        uint32_t lane_bytes = s_model.lanes * s_model.d_model * (uint32_t)sizeof(uint16_t);
        int in_flight = (s_pipe_stages >= 3) ? 2 : 1;
        for (i = 0; i < n; i++) {
            if (s_mode == MODE_PIPE0) {
                /* Pipeline overlap: Stage0 computes token i while downstream finishes i-in_flight */
                nd_model_step_stage0(&s_model, ids[i], s_split_layer);
                if (i >= in_flight) {
                    pipe_hdr_t ack;
                    pipe_recv_hdr(&ack, 5000);
                }
                pack_lanes_f16(&s_model, s_lane_f16);
                pipe_send_msg(PMSG_PREFILL, 0, ids[i], s_lane_f16, lane_bytes);
            } else {
                nd_model_step_hidden(&s_model, ids[i]);
            }
            if ((i + 1) % 16 == 0 || i + 1 == n) {
                double el = (esp_timer_get_time() - t0) / 1000000.0;
                printf("EVT priming %d/%d (%.1fs, %.2f tok/s)\n",
                       i + 1, n, el, (i + 1) / (el > 0.001 ? el : 0.001));
                fflush(stdout);
            }
        }
        if (s_mode == MODE_PIPE0) {
            pipe_hdr_t ack;
            int rem = (n < in_flight) ? n : in_flight;
            for (int k = 0; k < rem; k++)
                pipe_recv_hdr(&ack, 5000);
            pipe_send_msg(PMSG_SNAPSHOT, 0, 0, NULL, 0);
            pipe_recv_hdr(&ack, 2000);
        }
    }
    nd_model_snapshot(&s_model);
    double ms = (esp_timer_get_time() - t0) / 1000.0;
    printf("EVT prefix_ready tokens=%d ms=%.0f tps=%.2f sink=%u\n",
           n, ms, n / (ms / 1000.0), (unsigned)s_model.n_sink);
    fflush(stdout);
}

/* ── Benchmark Helper ───────────────────────────────────────────────────── */
static void run_bench(int n_tok)
{
    int64_t t;
    uint32_t lane_bytes = s_model.lanes * s_model.d_model * (uint32_t)sizeof(uint16_t);
    int in_flight = (s_pipe_stages >= 3) ? 2 : 1;
    nd_model_rewind(&s_model);
    if (s_mode == MODE_PIPE0) {
        pipe_send_msg(PMSG_REWIND, 0, 0, NULL, 0);
        pipe_hdr_t ack;
        pipe_recv_hdr(&ack, 2000);
    } else if (s_mode == MODE_SPI0) {
        spi_master_ctl_all(SPICMD_REWIND, 0, 0);
    }
    memset(nd_prof, 0, sizeof(nd_prof));

    t = esp_timer_get_time();
    if (s_mode == MODE_SPI0) {
        static uint32_t b_ids[32];
        int bn = (n_tok > 32) ? 32 : n_tok;
        for (int i = 0; i < bn; i++) b_ids[i] = (uint32_t)(100 + i);
        spi_pipe_prefill(b_ids, bn, 0, NULL, 0);
    } else {
        for (int i = 0; i < n_tok; i++) {
            uint32_t tok = (uint32_t)(100 + i);
            if (s_mode == MODE_PIPE0) {
                nd_model_step_stage0(&s_model, tok, s_split_layer);
                if (i >= in_flight) {
                    pipe_hdr_t ack;
                    pipe_recv_hdr(&ack, 5000);
                }
                pack_lanes_f16(&s_model, s_lane_f16);
                pipe_send_msg(PMSG_PREFILL, 0, tok, s_lane_f16, lane_bytes);
            } else {
                nd_model_step_hidden(&s_model, tok);
            }
        }
        if (s_mode == MODE_PIPE0) {
            pipe_hdr_t ack;
            int rem = (n_tok < in_flight) ? n_tok : in_flight;
            for (int k = 0; k < rem; k++)
                pipe_recv_hdr(&ack, 5000);
        }
    }
    double ms = (esp_timer_get_time() - t) / 1000.0;
    printf("EVT bench mode=%d tokens=%d ms=%.0f ms_per_tok=%.1f tps=%.2f\n",
           (int)s_mode, n_tok, ms, ms / n_tok, n_tok / (ms / 1000.0));
#ifdef ND_PROFILE
    static const char *PN[ND_P_COUNT] = {
        "proj2bit", "attention", "hadamard", "mhc_phi4",
        "engram", "logits4", "prep+lut", "confpool" };
    for (int p = 0; p < ND_P_COUNT; p++) {
        printf("EVT prof %-10s %7.1f ms/tok  %5.1f%%\n",
               PN[p], nd_prof[p] / 1000.0 / n_tok,
               100.0 * nd_prof[p] / 1000.0 / (ms > 0.1 ? ms : 0.1));
    }
#endif
    fflush(stdout);
    nd_model_rewind(&s_model);
    if (s_mode == MODE_PIPE0) {
        pipe_send_msg(PMSG_REWIND, 0, 0, NULL, 0);
        pipe_hdr_t ack;
        pipe_recv_hdr(&ack, 2000);
    } else if (s_mode == MODE_SPI0) {
        spi_master_ctl_all(SPICMD_REWIND, 0, 0);
    }
}

/* ── Inference (Solo or Pipe0 Master) ───────────────────────────────────── */
static void run_inference(const char *query)
{
    static uint32_t ids[512];
    static char     out[1024];
    static char     suf[512];
    nd_sampler      smp;
    const float    *lg = NULL;
    int             n;
    uint32_t        i, produced = 0, w = 0;
    uint32_t        lane_bytes = s_model.lanes * s_model.d_model * (uint32_t)sizeof(uint16_t);
    int             in_flight = (s_pipe_stages >= 3) ? 2 : 1;
    uint32_t        next_id = 0;
    int64_t         t0;
    double          pre_ms;

    snprintf(suf, sizeof(suf), "\n%.400s<|im_end|>\n<|im_start|>assistant\n", query);
    nd_model_rewind(&s_model);
    nd_sampler_init(&smp, &s_model.tok, &s_grammar);

    if (s_mode == MODE_PIPE0) {
        pipe_hdr_t ack;
        pipe_send_msg(PMSG_REWIND, 0, 0, NULL, 0);
        pipe_recv_hdr(&ack, 2000);
        pipe_send_msg(PMSG_SYNC_SMP, 0, 0, NULL, 0);
        pipe_recv_hdr(&ack, 2000);
    } else if (s_mode == MODE_SPI0) {
        spi_master_ctl_all(SPICMD_REWIND, 0, 0);
        spi_master_ctl(spi_final_slave(), SPICMD_SYNC_SMP, 0, 0);
    }

    n = nd_tok_encode_ex(&s_model.tok, suf, strlen(suf), ids,
                         (uint32_t)(sizeof(ids) / sizeof(ids[0])), 0);
    if (n < 0) {
        printf("ERR prompt_too_long\n");
        return;
    }

    /* Optional fast tool-call mode: skip <think>...</think> */
    uint32_t forced[8], nf = 0;
    if (!s_show_think) {
        uint32_t tmp[4];
        forced[nf++] = ND_THINK_START_ID;
        forced[nf++] = ND_THINK_END_ID;
        int tn = nd_tok_encode_ex(&s_model.tok, "\n", 1, tmp, 4, 0);
        for (int fi = 0; fi < tn; fi++) forced[nf++] = tmp[fi];
        forced[nf++] = ND_TOOL_CALL_START_ID;
    }

    /* Combine suffix + forced tokens into one pipelined prefill stream! */
    uint32_t total_pre = (uint32_t)n + nf;
    for (uint32_t fi = 0; fi < nf; fi++) {
        char pc[128];
        ids[(uint32_t)n + fi] = forced[fi];
        nd_sample_accept(&smp, forced[fi]);
        nd_tok_decode_ex(&s_model.tok, &forced[fi], 1, pc, sizeof(pc), 0);
        if (w + strlen(pc) < sizeof(out) - 1) { strcpy(out + w, pc); w += strlen(pc); }
        if (s_mode == MODE_PIPE0) {
            pipe_hdr_t ack;
            pipe_send_msg(PMSG_SYNC_SMP, 1, forced[fi], NULL, 0);
            pipe_recv_hdr(&ack, 2000);
        } else if (s_mode == MODE_SPI0) {
            spi_master_ctl(spi_final_slave(), SPICMD_SYNC_SMP, 1, forced[fi]);
        }
    }

    t0 = esp_timer_get_time();
    if (s_mode == MODE_SPI0) {
        spi_pipe_prefill(ids, (int)total_pre, 1, &next_id, 0);
    } else {
        for (i = 0; i < total_pre; i++) {
            if (s_mode == MODE_PIPE0) {
                nd_model_step_stage0(&s_model, ids[i], s_split_layer);
                if ((int)i >= in_flight) {
                    pipe_hdr_t ack;
                    pipe_recv_hdr(&ack, 5000);
                }
                uint16_t cmd = (i + 1 == total_pre) ? PMSG_DECODE : PMSG_PREFILL;
                pack_lanes_f16(&s_model, s_lane_f16);
                pipe_send_msg(cmd, 0, ids[i], s_lane_f16, lane_bytes);
            } else {
                lg = nd_model_step_hidden(&s_model, ids[i]);
            }
        }
        if (s_mode == MODE_PIPE0) {
            pipe_hdr_t ack;
            int rem = ((int)total_pre < in_flight) ? (int)total_pre : in_flight;
            for (int k = 0; k < rem; k++) {
                if (pipe_recv_hdr(&ack, 8000) == 0 && k + 1 == rem)
                    next_id = ack.token;
            }
        }
    }
    pre_ms = (esp_timer_get_time() - t0) / 1000.0;
    printf("EVT prefill tokens=%u ms=%.0f tps=%.2f\n",
           (unsigned)total_pre, pre_ms, total_pre / (pre_ms / 1000.0));
    fflush(stdout);

    t0 = esp_timer_get_time();
    for (i = 0; i < MAX_NEW; i++) {
        uint32_t id = (s_mode == MODE_PIPE0 || s_mode == MODE_SPI0) ? next_id : nd_sample_hidden(&s_model, &smp, lg);
        char piece[256];
        if (id == (uint32_t)-1) {
            printf("ERR no_legal_token\n");
            break;
        }
        if (id == ND_EOS_ID || id == ND_IM_END_ID) break;
        nd_sample_accept(&smp, id);

        nd_tok_decode_ex(&s_model.tok, &id, 1, piece, sizeof(piece), 0);
        printf("TOK ");
        for (uint32_t k = 0; piece[k]; k++) {
            if (piece[k] == '\n') printf("\\n");
            else if (piece[k] != '\r') putchar(piece[k]);
        }
        printf("\n");
        fflush(stdout);

        if (w + strlen(piece) < sizeof(out) - 1) {
            strcpy(out + w, piece);
            w += strlen(piece);
        }
        produced++;

        if (s_mode == MODE_PIPE0) {
            pipe_hdr_t ack;
            nd_model_step_stage0(&s_model, id, s_split_layer);
            pack_lanes_f16(&s_model, s_lane_f16);
            pipe_send_msg(PMSG_DECODE, 0, id, s_lane_f16, lane_bytes);
            if (pipe_recv_hdr(&ack, 8000) != 0) {
                printf("ERR pipe_timeout\n");
                break;
            }
            next_id = ack.token;
        } else if (s_mode == MODE_SPI0) {
            if (spi_pipe_decode_step(id, &next_id) != 0) {
                printf("ERR spi_decode_timeout\n");
                break;
            }
        } else {
            lg = nd_model_step_hidden(&s_model, id);
        }
    }
    out[w] = '\0';

    double dec_ms = (esp_timer_get_time() - t0) / 1000.0;
    float conf = nd_model_confidence(&s_model);
    if (conf >= 0.0f) printf("CONF %.4f\n", conf);
    printf("EVT done tokens=%u ms=%.0f tps=%.2f\n",
           (unsigned)produced, dec_ms, produced ? produced / (dec_ms / 1000.0) : 0.0);
    fflush(stdout);
    dispatch_call(out);
}

/* ── Pipe1 Middle/Final Worker Loop (UART1 Ring) ────────────────────────── */
static void pipe_worker_loop(int is_final)
{
    nd_sampler smp;
    nd_sampler_init(&smp, &s_model.tok, &s_grammar);
    pipe_uart_init();
    uint32_t lane_bytes = s_model.lanes * s_model.d_model * (uint32_t)sizeof(uint16_t);
    uint32_t l0 = is_final ? (s_pipe_stages >= 3 ? s_split_layer2 : s_split_layer) : s_split_layer;
    uint32_t l1 = is_final ? s_model.n_layers : s_split_layer2;

    printf("EVT pipe_worker role=%s uart1 tx=%d rx=%d baud=%d layers=%u..%u\n",
           is_final ? "final" : "mid",
           (int)PIPE_TX_GPIO, (int)PIPE_RX_GPIO, PIPE_BAUD,
           (unsigned)l0, (unsigned)(l1 - 1));
    fflush(stdout);

    for (;;) {
        pipe_hdr_t h;
        if (pipe_recv_hdr(&h, 1000) != 0) continue;
        if (h.cmd == PMSG_RESET) {
            nd_model_reset(&s_model);
            pipe_send_msg(is_final ? PMSG_ACK : PMSG_RESET, 0, 0, NULL, 0);
        } else if (h.cmd == PMSG_SNAPSHOT) {
            nd_model_snapshot(&s_model);
            pipe_send_msg(is_final ? PMSG_ACK : PMSG_SNAPSHOT, 0, s_model.n_sink, NULL, 0);
        } else if (h.cmd == PMSG_REWIND) {
            nd_model_rewind(&s_model);
            pipe_send_msg(is_final ? PMSG_ACK : PMSG_REWIND, 0, 0, NULL, 0);
        } else if (h.cmd == PMSG_SYNC_SMP) {
            if (is_final) {
                if (h.flags == 0) nd_sampler_init(&smp, &s_model.tok, &s_grammar);
                else nd_sample_accept(&smp, h.token);
                pipe_send_msg(PMSG_ACK, 0, 0, NULL, 0);
            } else {
                pipe_send_msg(PMSG_SYNC_SMP, h.flags, h.token, NULL, 0);
            }
        } else if (h.cmd == PMSG_PREFILL || h.cmd == PMSG_DECODE) {
            if (h.payload_bytes == lane_bytes) {
                pipe_read_all(s_lane_f16, lane_bytes, 2000);
                unpack_lanes_f16(&s_model, s_lane_f16);
                if (!is_final) {
                    nd_model_step_stage_mid(&s_model, h.token, l0, l1);
                    pack_lanes_f16(&s_model, s_lane_f16);
                    pipe_send_msg(h.cmd, h.flags, h.token, s_lane_f16, lane_bytes);
                } else {
                    const float *lg = nd_model_step_stage1(&s_model, h.token, l0);
                    uint32_t out_tok = 0;
                    if (h.cmd == PMSG_DECODE) {
                        out_tok = nd_sample_hidden(&s_model, &smp, lg);
                        if (out_tok != (uint32_t)-1 && out_tok != ND_EOS_ID && out_tok != ND_IM_END_ID)
                            nd_sample_accept(&smp, out_tok);
                    }
                    pipe_send_msg(PMSG_ACK, 0, out_tok, NULL, 0);
                }
            }
        }
    }
}

/* ── USB-Relayed Split Commands (Pi3B relay before GPIO soldering) ──────── */
static void handle_usb_split_cmd(const char *line)
{
    uint32_t lane_bytes = s_model.lanes * s_model.d_model * (uint32_t)sizeof(uint16_t);
    if (!strcmp(line, "!s_rst")) {
        nd_model_reset(&s_model);
        nd_sampler_init(&s_usb_smp, &s_model.tok, &s_grammar);
        printf("EVT stage_ok cmd=rst\n");
    } else if (!strcmp(line, "!s_snap")) {
        nd_model_snapshot(&s_model);
        printf("EVT stage_ok cmd=snap sink=%u\n", (unsigned)s_model.n_sink);
    } else if (!strcmp(line, "!s_rew")) {
        nd_model_rewind(&s_model);
        nd_sampler_init(&s_usb_smp, &s_model.tok, &s_grammar);
        printf("EVT stage_ok cmd=rew pos=%u\n", (unsigned)s_model.pos);
    } else if (!strncmp(line, "!s_smp ", 7)) {
        unsigned fl = 0, tok = 0;
        sscanf(line + 7, "%u %u", &fl, &tok);
        if (fl == 0) nd_sampler_init(&s_usb_smp, &s_model.tok, &s_grammar);
        else nd_sample_accept(&s_usb_smp, tok);
        printf("EVT stage_ok cmd=smp\n");
    } else if (!strncmp(line, "!enc ", 5)) {
        static uint32_t ids[512];
        static char     suf[512];
        snprintf(suf, sizeof(suf), "\n%.400s<|im_end|>\n<|im_start|>assistant\n", line + 5);
        int n = nd_tok_encode_ex(&s_model.tok, suf, strlen(suf), ids, 500, 0);
        if (n < 0) { printf("ERR enc\n"); fflush(stdout); return; }
        uint32_t forced[8], nf = 0;
        if (!s_show_think) {
            uint32_t tmp[4];
            forced[nf++] = ND_THINK_START_ID;
            forced[nf++] = ND_THINK_END_ID;
            int tn = nd_tok_encode_ex(&s_model.tok, "\n", 1, tmp, 4, 0);
            for (int fi = 0; fi < tn; fi++) forced[nf++] = tmp[fi];
            forced[nf++] = ND_TOOL_CALL_START_ID;
        }
        printf("EVT enc n=%d nf=%u ids=", n, (unsigned)nf);
        for (int i = 0; i < n; i++) printf("%u%s", (unsigned)ids[i], (i + 1 < n) ? "," : "");
        printf(" forced=");
        for (uint32_t i = 0; i < nf; i++) printf("%u%s", (unsigned)forced[i], (i + 1 < nf) ? "," : "");
        printf("\n");
    } else if (!strncmp(line, "!s0 ", 4)) {
        unsigned l_end = 9, tok = 0;
        sscanf(line + 4, "%u %u", &l_end, &tok);
        int64_t t0 = esp_timer_get_time();
        nd_model_step_stage0(&s_model, tok, l_end);
        int64_t dt = esp_timer_get_time() - t0;
        pack_lanes_f16(&s_model, s_lane_f16);
        printf("EVT s0 us=%lld b64=", (long long)dt);
        print_b64((const uint8_t *)s_lane_f16, lane_bytes);
        printf("\n");
    } else if (!strncmp(line, "!sm ", 4)) {
        unsigned l0 = 9, l1 = 18, tok = 0;
        const char *p = line + 4;
        char *endp = NULL;
        l0  = (unsigned)strtoul(p, &endp, 10); p = endp;
        l1  = (unsigned)strtoul(p, &endp, 10); p = endp;
        tok = (unsigned)strtoul(p, &endp, 10); p = endp;
        while (*p == ' ') p++;
        size_t got = decode_b64(p, (uint8_t *)s_lane_f16, lane_bytes);
        if (got != lane_bytes) {
            printf("ERR sm_b64 got=%u want=%u\n", (unsigned)got, (unsigned)lane_bytes);
            fflush(stdout);
            return;
        }
        unpack_lanes_f16(&s_model, s_lane_f16);
        int64_t t0 = esp_timer_get_time();
        nd_model_step_stage_mid(&s_model, tok, l0, l1);
        int64_t dt = esp_timer_get_time() - t0;
        pack_lanes_f16(&s_model, s_lane_f16);
        printf("EVT sm us=%lld b64=", (long long)dt);
        print_b64((const uint8_t *)s_lane_f16, lane_bytes);
        printf("\n");
    } else if (!strncmp(line, "!sf ", 4)) {
        unsigned l0 = 18, tok = 0, do_smp = 0;
        const char *p = line + 4;
        char *endp = NULL;
        l0     = (unsigned)strtoul(p, &endp, 10); p = endp;
        tok    = (unsigned)strtoul(p, &endp, 10); p = endp;
        do_smp = (unsigned)strtoul(p, &endp, 10); p = endp;
        while (*p == ' ') p++;
        size_t got = decode_b64(p, (uint8_t *)s_lane_f16, lane_bytes);
        if (got != lane_bytes) {
            printf("ERR sf_b64 got=%u want=%u\n", (unsigned)got, (unsigned)lane_bytes);
            fflush(stdout);
            return;
        }
        unpack_lanes_f16(&s_model, s_lane_f16);
        int64_t t0 = esp_timer_get_time();
        const float *lg = nd_model_step_stage1(&s_model, tok, l0);
        uint32_t out_tok = 0;
        char piece[128] = "";
        if (do_smp) {
            out_tok = nd_sample_hidden(&s_model, &s_usb_smp, lg);
            if (out_tok != (uint32_t)-1 && out_tok != ND_EOS_ID && out_tok != ND_IM_END_ID) {
                nd_sample_accept(&s_usb_smp, out_tok);
                nd_tok_decode_ex(&s_model.tok, &out_tok, 1, piece, sizeof(piece), 0);
            }
        }
        int64_t dt = esp_timer_get_time() - t0;
        printf("EVT sf us=%lld tok=%u piece=", (long long)dt, (unsigned)out_tok);
        for (int k = 0; piece[k]; k++) {
            if (piece[k] == '\n') printf("\\n");
            else if (piece[k] != '\r') putchar(piece[k]);
        }
        printf("\n");
    }
    fflush(stdout);
}

static int spi_master_autolink(int retries_s1)
{
    if (p4spi_master_init(s_spi_mhz) != 0) return -1;
    uint32_t r1 = 0, r2 = 0;
    int rc1 = -1, rc2 = -1;
    for (int a = 0; a < retries_s1; a++) {
        rc1 = p4spi_master_ping_timeout(1, &r1, 1200);
        if (rc1 == 0) break;
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    if (rc1 != 0) {
        printf("EVT spi_ping s1_rc=%d s1_us=%u s2_rc=-2 s2_us=0 fallback=solo\n", rc1, (unsigned)r1);
        fflush(stdout);
        return -1;
    }
    rc2 = p4spi_master_ping_timeout(2, &r2, 250);
    printf("EVT spi_ping s1_rc=%d s1_us=%u s2_rc=%d s2_us=%u\n",
           rc1, (unsigned)r1, rc2, (unsigned)r2);

    if (rc2 == 0) {
        s_spi_stages   = 3;
        s_split_layer  = s_model.n_layers / 3;       /* 9  */
        s_split_layer2 = (2 * s_model.n_layers) / 3; /* 18 */
        spi_master_ctl(1, SPICMD_CONFIG, (uint16_t)((s_split_layer << 8) | s_split_layer2), 0);
        spi_master_ctl(2, SPICMD_CONFIG, (uint16_t)(0x8000u | (s_split_layer2 << 8) | s_model.n_layers), 0);
    } else {
        s_spi_stages   = 2;
        s_split_layer  = (s_model.n_layers + 1) / 2; /* 14 */
        s_split_layer2 = s_model.n_layers;           /* 27 */
        spi_master_ctl(1, SPICMD_CONFIG, (uint16_t)(0x8000u | (s_split_layer << 8) | s_model.n_layers), 0);
    }
    s_mode = MODE_SPI0;
    printf("EVT spi_linked stages=%d split=%u/%u/%u mhz=%d\n",
           s_spi_stages, (unsigned)s_split_layer, (unsigned)s_split_layer2,
           (unsigned)s_model.n_layers, s_spi_mhz);
    fflush(stdout);
    return 0;
}

static bool wait_for_solo_override(int delay_ms)
{
    char buf[16];
    int len = 0;
    int64_t deadline = esp_timer_get_time() + (int64_t)delay_ms * 1000LL;
    while (esp_timer_get_time() < deadline) {
        int c = getchar();
        if (c == EOF) { vTaskDelay(pdMS_TO_TICKS(15)); continue; }
        if (c == '\r') continue;
        if (c == '\n') {
            buf[len] = '\0';
            if (strstr(buf, "!solo") != NULL) return true;
            len = 0;
        } else if (len < (int)sizeof(buf) - 1) {
            buf[len++] = (char)c;
        }
    }
    return false;
}

void app_main(void)
{
    const esp_partition_t *part;
    esp_partition_mmap_handle_t handle;
    const void *blob = NULL;
    const char *gerr = NULL;
    esp_chip_info_t chip;

    vTaskDelay(pdMS_TO_TICKS(300));
    esp_chip_info(&chip);
    worker_start();

    uint8_t mac[6] = {0};
    esp_efuse_mac_get_default(mac);
    printf("EVT boot chip=esp32p4 rev=%u.%u cores=%u psram=%uMB mac=%02x:%02x:%02x:%02x:%02x:%02x\n",
           chip.revision / 100, chip.revision % 100, chip.cores,
           (unsigned)(esp_psram_get_size() >> 20),
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    {
        int prc = nd_pie_self_test();
        printf("EVT pie_selftest=%s rc=%d\n", prc == 0 ? "PASS" : "FAIL", prc);
        fflush(stdout);
        if (prc != 0) return;
    }

    if (nd_json_compact(TOOLS_RAW, strlen(TOOLS_RAW), TOOLS_JSON, sizeof(TOOLS_JSON)) < 0) {
        printf("ERR schema_too_large\n");
        return;
    }

    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "model");
    if (!part) {
        printf("ERR no_model_partition\n");
        return;
    }

    /* Copy the 13.1 MB model into 200 MHz 16-bit Hex PSRAM (64-byte aligned!) */
    void *psram_blob = heap_caps_aligned_alloc(64, part->size, MALLOC_CAP_SPIRAM);
    if (psram_blob) {
        int64_t t0 = esp_timer_get_time();
        if (esp_partition_read(part, 0, psram_blob, part->size) == ESP_OK) {
            blob = psram_blob;
            printf("EVT loaded_to_psram bytes=%u ms=%.0f\n",
                   (unsigned)part->size, (esp_timer_get_time() - t0) / 1000.0);
        } else {
            heap_caps_free(psram_blob);
        }
    }
    if (!blob) {
        if (esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &blob, &handle) != ESP_OK) {
            printf("ERR mmap_failed\n");
            return;
        }
        printf("EVT mapped_flash bytes=%u\n", (unsigned)part->size);
    }

    if (nd_model_open(&s_model, blob, part->size) != 0) {
        printf("ERR model_open (flash needle2.cact to 0x210000!)\n");
        return;
    }
    s_split_layer  = s_model.n_layers / 3;       /* 9  */
    s_split_layer2 = (2 * s_model.n_layers) / 3; /* 18 */
    if (nd_grammar_compile(&s_grammar, TOOLS_JSON, strlen(TOOLS_JSON), &gerr) != 0) {
        printf("ERR grammar %s\n", gerr ? gerr : "?");
        return;
    }
    nd_sampler_init(&s_usb_smp, &s_model.tok, &s_grammar);

    printf("EVT ready model=needle2 layers=%u split=%u d_model=%u vocab=%u window=%u "
           "tools=%u psram_free=%u internal_free=%u\n",
           (unsigned)s_model.n_layers, (unsigned)s_split_layer,
           (unsigned)s_model.d_model, (unsigned)s_model.vocab,
           (unsigned)s_model.window, (unsigned)s_grammar.n_tools,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    fflush(stdout);

    /* MAC-based cluster auto-boot (send !solo during delay to stay standalone):
     *   Pico #1 (e8:f6:0a:ee:ce:2d) -> Master (SPI2 auto-detect 2-or-3 Picos + UART1 host bridge)
     *   Pico #3 (e8:f6:0a:ee:d1:1f) -> Stage-1 SPI2 Slave (S1: CS=GPIO2, RDY=GPIO6)
     *   Slot 2  (e8:f6:0a:ee:d0:0c) -> Stage-2 SPI2 Slave (S2: CS=GPIO2, RDY=GPIO5)
     */
    static const uint8_t MAC_PICO1[6] = { 0xe8, 0xf6, 0x0a, 0xee, 0xce, 0x2d };
    static const uint8_t MAC_PICO3[6] = { 0xe8, 0xf6, 0x0a, 0xee, 0xd1, 0x1f };
    static const uint8_t MAC_SLOT2[6] = { 0xe8, 0xf6, 0x0a, 0xee, 0xd0, 0x0c };

    if (memcmp(mac, MAC_PICO3, 6) == 0) {
        printf("EVT autoboot role=spi1 delay=600ms\n");
        fflush(stdout);
        if (!wait_for_solo_override(600)) {
            s_mode = MODE_SPI1;
            spi_slave_worker_loop(1);
        }
    } else if (memcmp(mac, MAC_SLOT2, 6) == 0) {
        printf("EVT autoboot role=spi2 delay=600ms\n");
        fflush(stdout);
        if (!wait_for_solo_override(600)) {
            s_mode = MODE_SPI2;
            spi_slave_worker_loop(2);
        }
    } else if (memcmp(mac, MAC_PICO1, 6) == 0) {
        printf("EVT autoboot role=spi0 delay=900ms\n");
        fflush(stdout);
        if (!wait_for_solo_override(900)) {
            host_uart_init();
            spi_master_autolink(3);
        }
    }

    prime_prefix();
    run_bench(6);

    printf("\nEVT READY (commands: !think 0|1, !bench, !mode solo|spi0|spi1|spi2, !spi_mhz N, !spi_ping, !host_ping, !host <cmd>, !status, or type request)\n");
    fflush(stdout);

    static char line[ND_LINE_MAX];
    for (;;) {
        int len = 0;
        for (;;) {
            int c = getchar();
            if (c == EOF) { vTaskDelay(pdMS_TO_TICKS(2)); continue; }
            if (c == '\r') continue;
            if (c == '\n') break;
            if (len < ND_LINE_MAX - 1) line[len++] = (char)c;
        }
        line[len] = '\0';
        if (len == 0) continue;

        if (!strncmp(line, "!bus_drive ", 11)) {
            if (!strcmp(line + 11, "all z")) {
                p4bus_cmd_drive(-1, "z");
            } else {
                int pin = -1; char md[8] = "z";
                sscanf(line + 11, "%d %7s", &pin, md);
                p4bus_cmd_drive(pin, md);
            }
        } else if (!strcmp(line, "!bus_read")) {
            p4bus_cmd_read();
        } else if (!strncmp(line, "!spi_mhz ", 9)) {
            s_spi_mhz = atoi(line + 9);
            if (s_mode == MODE_SPI0) p4spi_master_init(s_spi_mhz);
            else { printf("EVT spi_mhz=%d\n", s_spi_mhz); fflush(stdout); }
        } else if (!strcmp(line, "!spi_ping")) {
            uint32_t r1 = 0, r2 = 0;
            int rc1 = p4spi_master_ping_timeout(1, &r1, 1500);
            int rc2 = p4spi_master_ping_timeout(2, &r2, 300);
            printf("EVT spi_ping s1_rc=%d s1_us=%u s2_rc=%d s2_us=%u\n",
                   rc1, (unsigned)r1, rc2, (unsigned)r2);
            fflush(stdout);
        } else if (!strcmp(line, "!host_ping")) {
            host_rpc("{\"op\":\"ping\"}", 1500, 3000);
        } else if (!strncmp(line, "!persona ", 9)) {
            char pe[64], req[160];
            json_escape_copy(line + 9, pe, sizeof(pe));
            snprintf(req, sizeof(req), "{\"op\":\"persona\",\"persona\":\"%s\"}", pe);
            host_rpc(req, 1500, 5000);
        } else if (!strncmp(line, "!host_auto", 10)) {
            s_host_enabled = (line[10] == ' ') ? (line[11] != '0') : !s_host_enabled;
            printf("EVT host_auto=%d\n", s_host_enabled ? 1 : 0);
            fflush(stdout);
        } else if (!strncmp(line, "!host ", 6)) {
            char ce[320], req[400];
            json_escape_copy(line + 6, ce, sizeof(ce));
            snprintf(req, sizeof(req), "{\"op\":\"bash\",\"cmd\":\"%s\"}", ce);
            host_rpc(req, 1500, 8000);
        } else if (!strncmp(line, "!s_", 3) || !strncmp(line, "!s0 ", 4) ||
            !strncmp(line, "!sm ", 4) || !strncmp(line, "!sf ", 4) ||
            !strncmp(line, "!enc ", 5)) {
            handle_usb_split_cmd(line);
        } else if (!strncmp(line, "!think", 6)) {
            s_show_think = (line[6] == ' ') ? (line[7] != '0') : !s_show_think;
            printf("EVT think=%d\n", s_show_think);
            fflush(stdout);
        } else if (!strcmp(line, "!bench")) {
            run_bench(8);
        } else if (!strcmp(line, "!status")) {
            printf("EVT status mode=%d stages=%d split=%u/%u/%u think=%d spi_mhz=%d host=%d psram_free=%u internal_free=%u\n",
                   (int)s_mode, s_spi_stages, (unsigned)s_split_layer, (unsigned)s_split_layer2,
                   (unsigned)s_model.n_layers, s_show_think, s_spi_mhz, s_host_enabled ? 1 : 0,
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            fflush(stdout);
        } else if (!strncmp(line, "!mode ", 6)) {
            if (!strcmp(line + 6, "solo")) {
                s_mode = MODE_SOLO;
                prime_prefix();
            } else if (!strcmp(line + 6, "pipe0")) {
                pipe_uart_init();
                s_pipe_stages = 3;
                s_mode = MODE_PIPE0;
                prime_prefix();
            } else if (!strcmp(line + 6, "pipe1")) {
                s_pipe_stages = 3;
                s_mode = MODE_PIPE1;
                pipe_worker_loop(0);
            } else if (!strcmp(line + 6, "pipe2")) {
                s_pipe_stages = 3;
                s_mode = MODE_PIPE2;
                pipe_worker_loop(1);
            } else if (!strcmp(line + 6, "spi0")) {
                if (spi_master_autolink(2) == 0) {
                    prime_prefix();
                    run_bench(12);
                }
            } else if (!strcmp(line + 6, "spi1")) {
                s_mode = MODE_SPI1;
                spi_slave_worker_loop(1);
            } else if (!strcmp(line + 6, "spi2")) {
                s_mode = MODE_SPI2;
                spi_slave_worker_loop(2);
            } else {
                printf("ERR unknown_mode (use solo|pipe0|pipe1|pipe2|spi0|spi1|spi2)\n");
                fflush(stdout);
            }
        } else {
            run_inference(line);
        }
    }
}
