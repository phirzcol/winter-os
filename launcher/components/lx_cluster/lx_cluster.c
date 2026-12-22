/*
 * lx_cluster — UDP LAN discovery (5001) + TCP compute RPC (5000) +
 * adaptive scheduler with automatic local Core 1 fallback + EPPP NVS config.
 */
#include "lx_cluster.h"
#include "bsp.h"
#include "lx_net.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "eppp_link.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static const char *TAG = "lx_cluster";

#define PEER_TTL_US          (9000000LL)  /* 9 s without beacon -> offline (unless static) */
#define BEACON_INTERVAL_MS   2000
#define RPC_CONNECT_TO_MS    600
#define RPC_IO_TO_MS         8000
#define RPC_VOICE_TO_MS      30000
#define RPC_COREMARK_TO_MS   45000
#define RPC_IDLE_CLOSE_US    (12000000LL) /* close idle persistent client after 12 s       */
#define MAX_RPC_CLIENTS      4
#define MAX_POOL_SLOTS       8

typedef struct {
    uint32_t          ip_be;
    uint16_t          port;
    int               fd;
    SemaphoreHandle_t mu;
} rpc_pool_slot_t;

static SemaphoreHandle_t s_pool_lock;
static rpc_pool_slot_t   s_pool[MAX_POOL_SLOTS];

static SemaphoreHandle_t s_lock;
static lx_cluster_node_t s_self;
static lx_cluster_node_t s_peers[LX_CLUSTER_MAX_PEERS];
static int               s_peer_count;
static uint32_t          s_next_job_id = 1;
static volatile uint32_t s_active_jobs;
static volatile uint32_t s_jobs_done;
static bool              s_inited;
static esp_netif_t      *s_eppp_netif;
static lx_cluster_eppp_cfg_t s_eppp = {
#ifdef CONFIG_LX_CLUSTER_EPPP_AUTO
    .enabled = true,
#else
    .enabled = false,
#endif
    .role    = CONFIG_LX_CLUSTER_EPPP_DEFAULT_ROLE,
    .tx_pin  = CONFIG_LX_CLUSTER_EPPP_DEFAULT_TX,
    .rx_pin  = CONFIG_LX_CLUSTER_EPPP_DEFAULT_RX,
    .baud    = CONFIG_LX_CLUSTER_EPPP_DEFAULT_BAUD,
    .peer_ip_be = 0,
};

static void *psram_alloc(size_t n)
{
    if (!n) return NULL;
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

static void ip_to_str(uint32_t ip_be, char *buf, size_t len)
{
    if (!ip_be) {
        snprintf(buf, len, "-");
        return;
    }
    struct in_addr a = { .s_addr = ip_be };
    const char *s = inet_ntoa(a);
    snprintf(buf, len, "%s", s ? s : "?");
}

static void default_friendly_name(const char *board_id, char *out, size_t len)
{
    if (strcmp(board_id, "waveshare_p4_5") == 0)         snprintf(out, len, "Winter-5");
    else if (strcmp(board_id, "waveshare_p4_7") == 0)    snprintf(out, len, "Winter-7");
    else if (strcmp(board_id, "waveshare_p4_headless") == 0) snprintf(out, len, "Winter-Headless");
    else if (strcmp(board_id, "waveshare_p4_pico") == 0)     snprintf(out, len, "Winter-Pico");
    else if (strcmp(board_id, "waveshare_s31_43") == 0)      snprintf(out, len, "Tessa-S31");
    else if (strcmp(board_id, "waveshare_s31_zero") == 0)    snprintf(out, len, "Tessa-Zero");
    else snprintf(out, len, "%s", board_id && board_id[0] ? board_id : "ESP-Node");
}

static void refresh_self_dynamic(void)
{
    size_t free_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                      + heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_self.free_ram_kb = (uint32_t)(free_bytes / 1024u);
    s_self.active_jobs = (uint8_t)(s_active_jobs > 255 ? 255 : s_active_jobs);
    s_self.jobs_done   = s_jobs_done;
    s_self.last_seen_us = esp_timer_get_time();

    const char *ip = lx_net_ip();
    if (ip && ip[0]) {
        struct in_addr a;
        if (inet_aton(ip, &a)) s_self.ip_be = a.s_addr;
    } else if (s_eppp_netif) {
        esp_netif_ip_info_t info;
        if (esp_netif_get_ip_info(s_eppp_netif, &info) == ESP_OK && info.ip.addr != 0)
            s_self.ip_be = info.ip.addr;
        else
            s_self.ip_be = s_eppp.role ? EPPP_DEFAULT_CLIENT_IP() : EPPP_DEFAULT_SERVER_IP();
    } else {
        s_self.ip_be = 0;
    }
}

static void fill_beacon(lx_cluster_beacon_t *b)
{
    refresh_self_dynamic();
    memset(b, 0, sizeof(*b));
    b->magic       = LX_CLUSTER_MAGIC;
    b->version     = LX_CLUSTER_PROTO_VER;
    b->tcp_port    = LX_CLUSTER_TCP_PORT;
    b->node_id     = s_self.node_id;
    b->caps        = s_self.caps;
    b->cpu_mhz     = s_self.cpu_mhz;
    b->cores       = s_self.cores;
    b->active_jobs = s_self.active_jobs;
    b->free_ram_kb = s_self.free_ram_kb;
    b->jobs_done   = s_self.jobs_done;
    strlcpy(b->arch,  s_self.arch,  sizeof(b->arch));
    strlcpy(b->board, s_self.board, sizeof(b->board));
    strlcpy(b->name,  s_self.name,  sizeof(b->name));
}

/* ── Peer table ─────────────────────────────────────────────────────────── */

static void prune_peers_locked(int64_t now)
{
    int w = 0;
    for (int i = 0; i < s_peer_count; i++) {
        if (!s_peers[i].is_static && (now - s_peers[i].last_seen_us) > PEER_TTL_US) {
            char ipbuf[20];
            ip_to_str(s_peers[i].ip_be, ipbuf, sizeof(ipbuf));
            ESP_LOGI(TAG, "peer offline: %s (%s)", s_peers[i].name, ipbuf);
            continue;
        }
        if (w != i) s_peers[w] = s_peers[i];
        w++;
    }
    s_peer_count = w;
}

static void upsert_peer_beacon(uint32_t src_ip_be, const lx_cluster_beacon_t *b)
{
    if (b->magic != LX_CLUSTER_MAGIC || b->version != LX_CLUSTER_PROTO_VER) return;
    if (b->node_id == 0 || b->node_id == s_self.node_id) return;

    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int idx = -1;
    for (int i = 0; i < s_peer_count; i++) {
        if (s_peers[i].node_id == b->node_id ||
            (s_peers[i].is_static && s_peers[i].ip_be == src_ip_be)) {
            idx = i;
            break;
        }
    }
    bool is_new = false;
    if (idx < 0) {
        if (s_peer_count >= LX_CLUSTER_MAX_PEERS) {
            prune_peers_locked(now);
            if (s_peer_count >= LX_CLUSTER_MAX_PEERS) {
                xSemaphoreGive(s_lock);
                return;
            }
        }
        idx = s_peer_count++;
        memset(&s_peers[idx], 0, sizeof(s_peers[idx]));
        is_new = true;
    }

    lx_cluster_node_t *p = &s_peers[idx];
    p->node_id      = b->node_id;
    p->ip_be        = src_ip_be;
    p->tcp_port     = b->tcp_port ? b->tcp_port : LX_CLUSTER_TCP_PORT;
    p->cpu_mhz      = b->cpu_mhz;
    p->cores        = b->cores ? b->cores : 1;
    p->active_jobs  = b->active_jobs;
    p->caps         = b->caps;
    p->free_ram_kb  = b->free_ram_kb;
    p->jobs_done    = b->jobs_done;
    p->last_seen_us = now;
    p->is_self      = 0;
    memcpy(p->arch,  b->arch,  sizeof(p->arch) - 1);   p->arch[sizeof(p->arch) - 1] = 0;
    memcpy(p->board, b->board, sizeof(p->board) - 1);  p->board[sizeof(p->board) - 1] = 0;
    memcpy(p->name,  b->name,  sizeof(p->name) - 1);   p->name[sizeof(p->name) - 1] = 0;
    if (!p->name[0]) snprintf(p->name, sizeof(p->name), "node-%08x", (unsigned)p->node_id);

    xSemaphoreGive(s_lock);
    if (is_new) {
        char ipbuf[20];
        ip_to_str(src_ip_be, ipbuf, sizeof(ipbuf));
        ESP_LOGI(TAG, "peer discovered: %s [%s/%s] at %s:%u (%u MHz x%u, %u KB RAM)",
                 p->name, p->arch, p->board, ipbuf, (unsigned)p->tcp_port,
                 (unsigned)p->cpu_mhz, (unsigned)p->cores, (unsigned)p->free_ram_kb);
    }
}

/* ── Socket helpers ─────────────────────────────────────────────────────── */

static bool send_all(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0) {
        ssize_t n = send(fd, p, len, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static bool recv_all(int fd, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    while (len > 0) {
        ssize_t n = recv(fd, p, len, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static int tcp_connect_timeout(uint32_t ip_be, uint16_t port, int timeout_ms)
{
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (fd < 0) return -1;

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = ip_be;

    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }
    if (rc < 0) {
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
        if (select(fd + 1, NULL, &wfds, NULL, &tv) <= 0) {
            close(fd);
            return -1;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) < 0 || so_err != 0) {
            close(fd);
            return -1;
        }
    }

    fcntl(fd, F_SETFL, flags);
    struct timeval io_tv = { .tv_sec = RPC_IO_TO_MS / 1000, .tv_usec = (RPC_IO_TO_MS % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    return fd;
}

/* ── UDP Discovery Task (Core 0) ────────────────────────────────────────── */

static void discovery_task(void *arg)
{
    (void)arg;
    int sock = -1;
    int64_t next_beacon = 0;

    for (;;) {
        bool net_up = (lx_net_state() == LX_NET_CONNECTED) || s_eppp.enabled;
        if (!net_up) {
            if (sock >= 0) {
                close(sock);
                sock = -1;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (sock < 0) {
            sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock < 0) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            int one = 1;
            setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
            setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
            struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            struct sockaddr_in bind_addr = { 0 };
            bind_addr.sin_family = AF_INET;
            bind_addr.sin_port = htons(LX_CLUSTER_UDP_PORT);
            bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
            if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
                ESP_LOGW(TAG, "UDP bind :%d failed (errno %d)", LX_CLUSTER_UDP_PORT, errno);
                close(sock);
                sock = -1;
                vTaskDelay(pdMS_TO_TICKS(1500));
                continue;
            }
            ESP_LOGI(TAG, "discovery listening on UDP :%d as %s (id=%08x)",
                     LX_CLUSTER_UDP_PORT, s_self.name, (unsigned)s_self.node_id);
        }

        /* Receive any incoming beacons */
        for (int burst = 0; burst < 8; burst++) {
            lx_cluster_beacon_t rx;
            struct sockaddr_in src = { 0 };
            socklen_t srclen = sizeof(src);
            ssize_t n = recvfrom(sock, &rx, sizeof(rx), 0, (struct sockaddr *)&src, &srclen);
            if (n < (ssize_t)sizeof(rx)) break;
            upsert_peer_beacon(src.sin_addr.s_addr, &rx);
        }

        int64_t now = esp_timer_get_time();
        if (now >= next_beacon) {
            next_beacon = now + (int64_t)BEACON_INTERVAL_MS * 1000LL;
            lx_cluster_beacon_t tx;
            fill_beacon(&tx);

            /* Broadcast to subnet broadcast (e.g. 192.168.0.255) and 255.255.255.255 */
            struct sockaddr_in dst = { 0 };
            dst.sin_family = AF_INET;
            dst.sin_port = htons(LX_CLUSTER_UDP_PORT);
            if (s_self.ip_be) {
                dst.sin_addr.s_addr = (s_self.ip_be & htonl(0xFFFFFF00u)) | htonl(0x000000FFu);
                sendto(sock, &tx, sizeof(tx), 0, (struct sockaddr *)&dst, sizeof(dst));
            }
            dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
            sendto(sock, &tx, sizeof(tx), 0, (struct sockaddr *)&dst, sizeof(dst));

            /* Also unicast to any static / EPPP peers */
            xSemaphoreTake(s_lock, portMAX_DELAY);
            prune_peers_locked(now);
            for (int i = 0; i < s_peer_count; i++) {
                if (s_peers[i].is_static && s_peers[i].ip_be) {
                    dst.sin_addr.s_addr = s_peers[i].ip_be;
                    sendto(sock, &tx, sizeof(tx), 0, (struct sockaddr *)&dst, sizeof(dst));
                }
            }
            xSemaphoreGive(s_lock);
        }
    }
}

/* ── TCP Compute RPC Server Task (Core 1, persistent keep-alive) ────────── */

/* Handle one framed RPC request on a persistent socket. Returns false to close. */
static bool handle_rpc_one(int cfd)
{
    struct timeval tv = { .tv_sec = 20, .tv_usec = 0 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    int one = 1;
    setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    lx_rpc_req_t req;
    if (!recv_all(cfd, &req, sizeof(req))) return false;
    if (req.magic != LX_RPC_MAGIC || req.payload_len > LX_CLUSTER_MAX_PAYLOAD) return false;

    uint8_t *in_buf = NULL;
    if (req.payload_len > 0) {
        in_buf = (uint8_t *)psram_alloc(req.payload_len);
        if (!in_buf || !recv_all(cfd, in_buf, req.payload_len)) {
            free(in_buf);
            return false;
        }
    }

    lx_rpc_resp_t resp = {
        .magic       = LX_RPC_MAGIC,
        .status      = 0,
        .kernel      = req.kernel,
        .job_id      = req.job_id,
        .exec_us     = 0,
        .payload_len = 0,
    };

    if (req.cmd == LX_RPC_PING) {
        lx_cluster_beacon_t b;
        fill_beacon(&b);
        resp.payload_len = sizeof(b);
        bool ok = send_all(cfd, &resp, sizeof(resp)) && send_all(cfd, &b, sizeof(b));
        free(in_buf);
        return ok;
    }

    if (req.cmd != LX_RPC_SUBMIT) {
        resp.status = -5;
        bool ok = send_all(cfd, &resp, sizeof(resp));
        free(in_buf);
        return ok;
    }

    /* Size output buffer conservatively in PSRAM */
    size_t out_cap = 4096;
    if (req.kernel == LX_KERNEL_ECHO && req.payload_len > out_cap) out_cap = req.payload_len;
    else if (req.kernel == LX_KERNEL_MATMUL_F32 && req.payload_len >= 12) {
        uint32_t d[3];
        memcpy(d, in_buf, 12);
        if (d[0] <= 256 && d[1] <= 256) out_cap = (size_t)d[0] * d[1] * sizeof(float);
    } else if (req.kernel == LX_KERNEL_MANDEL_TILE && req.payload_len >= sizeof(lx_mandel_req_t)) {
        lx_mandel_req_t m;
        memcpy(&m, in_buf, sizeof(m));
        if (m.w > 0 && m.h > 0 && (size_t)m.w * m.h <= LX_CLUSTER_MAX_PAYLOAD)
            out_cap = (size_t)m.w * (size_t)m.h;
    } else if (req.kernel == LX_KERNEL_GEMM_I8 && req.payload_len >= sizeof(lx_gemm_i8_req_t)) {
        lx_gemm_i8_req_t g;
        memcpy(&g, in_buf, sizeof(g));
        if (g.M > 0 && g.N > 0 && g.M <= 256 && g.N <= 256)
            out_cap = (size_t)g.M * (size_t)g.N * sizeof(int32_t);
    } else if (req.kernel == LX_KERNEL_MIC_REC || req.kernel == LX_KERNEL_TTS) {
        out_cap = LX_CLUSTER_MAX_PAYLOAD;
    } else if (req.kernel == LX_KERNEL_STT) {
        out_cap = 8192;
    }
    if (out_cap > LX_CLUSTER_MAX_PAYLOAD) out_cap = LX_CLUSTER_MAX_PAYLOAD;

    /* Keep small RPC tile outputs (<=8 KB, e.g. Mandelbrot bands) in internal SRAM so remote
     * P4 workers crunch 128-bit PIE tiles without contending with MIPI-DSI PSRAM scanout! */
    uint8_t *out_buf = NULL;
    if (out_cap <= 8192) out_buf = (uint8_t *)heap_caps_malloc(out_cap, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!out_buf) out_buf = (uint8_t *)psram_alloc(out_cap);
    size_t out_len = 0;

    if (!out_buf) {
        resp.status = -6;
    } else {
        __atomic_add_fetch(&s_active_jobs, 1, __ATOMIC_RELAXED);
        int64_t t0 = esp_timer_get_time();
        int rc = lx_cluster_run_kernel(req.kernel, in_buf, req.payload_len, out_buf, out_cap, &out_len);
        int64_t dt = esp_timer_get_time() - t0;
        __atomic_sub_fetch(&s_active_jobs, 1, __ATOMIC_RELAXED);

        resp.status = (int16_t)rc;
        resp.exec_us = (uint32_t)(dt > 0 ? dt : 0);
        if (rc == 0) {
            resp.payload_len = (uint32_t)out_len;
            __atomic_add_fetch(&s_jobs_done, 1, __ATOMIC_RELAXED);
        }
    }

    bool ok = send_all(cfd, &resp, sizeof(resp));
    if (ok && resp.status == 0 && resp.payload_len > 0) ok = send_all(cfd, out_buf, resp.payload_len);

    free(out_buf);
    free(in_buf);
    return ok;
}

static void rpc_server_task(void *arg)
{
    (void)arg;
    int lfd = -1;
    int cfds[MAX_RPC_CLIENTS];
    int64_t c_last[MAX_RPC_CLIENTS];
    for (int i = 0; i < MAX_RPC_CLIENTS; i++) {
        cfds[i] = -1;
        c_last[i] = 0;
    }

    for (;;) {
        bool net_up = (lx_net_state() == LX_NET_CONNECTED) || s_eppp.enabled;
        if (!net_up) {
            if (lfd >= 0) {
                close(lfd);
                lfd = -1;
            }
            for (int i = 0; i < MAX_RPC_CLIENTS; i++) {
                if (cfds[i] >= 0) {
                    close(cfds[i]);
                    cfds[i] = -1;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (lfd < 0) {
            lfd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
            if (lfd < 0) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            int one = 1;
            setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

            struct sockaddr_in addr = { 0 };
            addr.sin_family = AF_INET;
            addr.sin_port = htons(LX_CLUSTER_TCP_PORT);
            addr.sin_addr.s_addr = htonl(INADDR_ANY);
            if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(lfd, 4) < 0) {
                ESP_LOGW(TAG, "TCP listen :%d failed (errno %d)", LX_CLUSTER_TCP_PORT, errno);
                close(lfd);
                lfd = -1;
                vTaskDelay(pdMS_TO_TICKS(1500));
                continue;
            }
            ESP_LOGI(TAG, "compute RPC server listening on TCP :%d (Core 1, keep-alive)", LX_CLUSTER_TCP_PORT);
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lfd, &rfds);
        int maxfd = lfd;
        for (int i = 0; i < MAX_RPC_CLIENTS; i++) {
            if (cfds[i] >= 0) {
                FD_SET(cfds[i], &rfds);
                if (cfds[i] > maxfd) maxfd = cfds[i];
            }
        }

        struct timeval sel_tv = { .tv_sec = 0, .tv_usec = 500000 };
        int ready = select(maxfd + 1, &rfds, NULL, NULL, &sel_tv);
        int64_t now = esp_timer_get_time();

        if (ready > 0 && FD_ISSET(lfd, &rfds)) {
            struct sockaddr_in caddr;
            socklen_t clen = sizeof(caddr);
            int cfd = accept(lfd, (struct sockaddr *)&caddr, &clen);
            if (cfd >= 0) {
                int slot = -1;
                int oldest = 0;
                for (int i = 0; i < MAX_RPC_CLIENTS; i++) {
                    if (cfds[i] < 0) {
                        slot = i;
                        break;
                    }
                    if (c_last[i] < c_last[oldest]) oldest = i;
                }
                if (slot < 0) {
                    close(cfds[oldest]);
                    slot = oldest;
                }
                cfds[slot] = cfd;
                c_last[slot] = now;
            }
        }

        for (int i = 0; i < MAX_RPC_CLIENTS; i++) {
            if (cfds[i] < 0) continue;
            if (ready > 0 && FD_ISSET(cfds[i], &rfds)) {
                if (handle_rpc_one(cfds[i])) {
                    c_last[i] = esp_timer_get_time();
                } else {
                    close(cfds[i]);
                    cfds[i] = -1;
                }
            } else if ((now - c_last[i]) > RPC_IDLE_CLOSE_US) {
                close(cfds[i]);
                cfds[i] = -1;
            }
        }
    }
}

/* ── Adaptive Scheduler & Client RPC ────────────────────────────────────── */

static int32_t score_peer(const lx_cluster_node_t *p, uint16_t kernel)
{
    int32_t score = (int32_t)p->cpu_mhz + (int32_t)(p->free_ram_kb / 64u);
    if (p->caps & LX_CLUSTER_CAP_NATIVE_HOST) score += 2000;
    if (p->caps & LX_CLUSTER_CAP_HEADLESS)    score += 500;
    if (p->caps & LX_CLUSTER_CAP_PIE_SIMD)    score += 100;
    if ((kernel == LX_KERNEL_STT || kernel == LX_KERNEL_TTS) &&
        (p->caps & LX_CLUSTER_CAP_VOICE_AI)) {
        score += 4000;
    }
    score -= (int32_t)p->active_jobs * 400;
    return score;
}

static bool pick_peer(uint32_t target_node_id, uint16_t kernel, lx_cluster_node_t *out)
{
    int64_t now = esp_timer_get_time();
    bool found = false;
    int32_t best_score = -1000000;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    prune_peers_locked(now);
    for (int i = 0; i < s_peer_count; i++) {
        if (!s_peers[i].ip_be) continue;
        if (target_node_id != 0) {
            if (s_peers[i].node_id == target_node_id) {
                *out = s_peers[i];
                found = true;
                break;
            }
        } else {
            if (kernel == LX_KERNEL_MIC_REC && !(s_peers[i].caps & LX_CLUSTER_CAP_MIC))
                continue;
            int32_t sc = score_peer(&s_peers[i], kernel);
            if (!found || sc > best_score) {
                best_score = sc;
                *out = s_peers[i];
                found = true;
            }
        }
    }
    xSemaphoreGive(s_lock);
    return found;
}

static rpc_pool_slot_t *pool_get_slot(uint32_t ip_be, uint16_t port)
{
    xSemaphoreTake(s_pool_lock, portMAX_DELAY);
    int free_idx = -1;
    for (int i = 0; i < MAX_POOL_SLOTS; i++) {
        if (s_pool[i].ip_be == ip_be && s_pool[i].port == port) {
            xSemaphoreGive(s_pool_lock);
            return &s_pool[i];
        }
        if (free_idx < 0 && s_pool[i].ip_be == 0) free_idx = i;
    }
    if (free_idx >= 0) {
        s_pool[free_idx].ip_be = ip_be;
        s_pool[free_idx].port  = port;
        s_pool[free_idx].fd    = -1;
        xSemaphoreGive(s_pool_lock);
        return &s_pool[free_idx];
    }
    xSemaphoreGive(s_pool_lock);
    return NULL;
}

static esp_err_t exec_remote(const lx_cluster_node_t *peer, uint16_t kernel,
                             const void *in, size_t in_len,
                             void *out, size_t out_cap, size_t *out_len,
                             uint32_t *exec_us_out)
{
    int io_ms = (kernel == LX_KERNEL_COREMARK) ? RPC_COREMARK_TO_MS
              : (kernel == LX_KERNEL_MIC_REC || kernel == LX_KERNEL_STT || kernel == LX_KERNEL_TTS) ? RPC_VOICE_TO_MS
              : RPC_IO_TO_MS;
    rpc_pool_slot_t *slot = pool_get_slot(peer->ip_be, peer->tcp_port);
    if (slot) xSemaphoreTake(slot->mu, portMAX_DELAY);

    esp_err_t final_err = ESP_FAIL;
    for (int attempt = 0; attempt < 2; attempt++) {
        bool reused = false;
        int fd = (slot && slot->fd >= 0) ? slot->fd : -1;
        if (fd >= 0) {
            reused = true;
        } else {
            fd = tcp_connect_timeout(peer->ip_be, peer->tcp_port, RPC_CONNECT_TO_MS);
            if (fd < 0) {
                final_err = ESP_ERR_TIMEOUT;
                break;
            }
            if (slot) slot->fd = fd;
        }

        struct timeval io_tv = { .tv_sec = io_ms / 1000, .tv_usec = (io_ms % 1000) * 1000 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));

        uint32_t jid = __atomic_add_fetch(&s_next_job_id, 1, __ATOMIC_RELAXED);
        lx_rpc_req_t req = {
            .magic       = LX_RPC_MAGIC,
            .cmd         = LX_RPC_SUBMIT,
            .kernel      = kernel,
            .job_id      = jid,
            .payload_len = (uint32_t)in_len,
        };

        bool ok = send_all(fd, &req, sizeof(req));
        if (ok && in_len > 0) ok = send_all(fd, in, in_len);

        lx_rpc_resp_t resp = { 0 };
        if (ok) ok = recv_all(fd, &resp, sizeof(resp));
        if (!ok || resp.magic != LX_RPC_MAGIC || resp.job_id != jid) {
            close(fd);
            if (slot) slot->fd = -1;
            final_err = ESP_FAIL;
            if (reused && attempt == 0) continue; /* stale keep-alive socket: reconnect once */
            break;
        }
        if (resp.status != 0) {
            /* Protocol framing intact: keep socket alive */
            if (!slot) close(fd);
            final_err = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        if (resp.payload_len > out_cap) {
            close(fd);
            if (slot) slot->fd = -1;
            final_err = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (resp.payload_len > 0 && !recv_all(fd, out, resp.payload_len)) {
            close(fd);
            if (slot) slot->fd = -1;
            final_err = ESP_FAIL;
            break;
        }
        if (!slot) close(fd);

        if (out_len) *out_len = resp.payload_len;
        if (exec_us_out) *exec_us_out = resp.exec_us;
        final_err = ESP_OK;
        break;
    }

    if (slot) xSemaphoreGive(slot->mu);
    return final_err;
}

esp_err_t lx_cluster_exec(uint16_t kernel,
                          const void *in, size_t in_len,
                          void *out, size_t out_cap, size_t *out_len,
                          uint32_t target_node_id, uint32_t flags,
                          lx_cluster_stat_t *stat)
{
    if (!s_inited || !out_len) return ESP_ERR_INVALID_STATE;
    if (in_len > LX_CLUSTER_MAX_PAYLOAD) return ESP_ERR_INVALID_SIZE;

    int64_t t_wall0 = esp_timer_get_time();
    bool try_remote = !(flags & LX_CLUSTER_FLAG_LOCAL_ONLY) && (target_node_id != s_self.node_id);

    if (try_remote) {
        lx_cluster_node_t peer;
        if (pick_peer(target_node_id, kernel, &peer)) {
            uint32_t r_exec_us = 0;
            esp_err_t err = exec_remote(&peer, kernel, in, in_len, out, out_cap, out_len, &r_exec_us);
            if (err == ESP_OK) {
                int64_t wall_us = esp_timer_get_time() - t_wall0;
                /* Update peer RTT estimate */
                xSemaphoreTake(s_lock, portMAX_DELAY);
                for (int i = 0; i < s_peer_count; i++) {
                    if (s_peers[i].node_id == peer.node_id) {
                        s_peers[i].last_rtt_us = (uint32_t)(wall_us > r_exec_us ? (wall_us - r_exec_us) : 0);
                        break;
                    }
                }
                xSemaphoreGive(s_lock);
                if (stat) {
                    stat->node_id  = peer.node_id;
                    stat->exec_us  = r_exec_us;
                    stat->total_us = (uint32_t)(wall_us > 0 ? wall_us : 0);
                    stat->remote   = 1;
                }
                return ESP_OK;
            }
            if (flags & LX_CLUSTER_FLAG_REMOTE_ONLY) return err;
            ESP_LOGW(TAG, "remote job on %s failed (%s), falling back locally",
                     peer.name, esp_err_to_name(err));
        } else if (flags & LX_CLUSTER_FLAG_REMOTE_ONLY) {
            return ESP_ERR_NOT_FOUND;
        }
    }

    /* Local execution (standalone or fallback) */
    __atomic_add_fetch(&s_active_jobs, 1, __ATOMIC_RELAXED);
    int64_t t0 = esp_timer_get_time();
    int rc = lx_cluster_run_kernel(kernel, in, in_len, out, out_cap, out_len);
    int64_t dt = esp_timer_get_time() - t0;
    __atomic_sub_fetch(&s_active_jobs, 1, __ATOMIC_RELAXED);
    if (rc == 0) __atomic_add_fetch(&s_jobs_done, 1, __ATOMIC_RELAXED);

    int64_t wall_us = esp_timer_get_time() - t_wall0;
    if (stat) {
        stat->node_id  = s_self.node_id;
        stat->exec_us  = (uint32_t)(dt > 0 ? dt : 0);
        stat->total_us = (uint32_t)(wall_us > 0 ? wall_us : 0);
        stat->remote   = 0;
    }
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

/* ── Public inspection & EPPP NVS API ───────────────────────────────────── */

void lx_cluster_self(lx_cluster_node_t *out)
{
    if (!out) return;
    refresh_self_dynamic();
    *out = s_self;
}

int lx_cluster_peer_count(void)
{
    if (!s_inited) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    prune_peers_locked(esp_timer_get_time());
    int n = s_peer_count;
    xSemaphoreGive(s_lock);
    return n;
}

int lx_cluster_get_peers(lx_cluster_node_t *out, int max_peers)
{
    if (!s_inited || !out || max_peers <= 0) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    prune_peers_locked(esp_timer_get_time());
    int n = s_peer_count < max_peers ? s_peer_count : max_peers;
    if (n > 0) memcpy(out, s_peers, (size_t)n * sizeof(*out));
    xSemaphoreGive(s_lock);
    return n;
}

esp_err_t lx_cluster_add_static_peer(const char *ip_str, uint16_t port)
{
    if (!s_inited || !ip_str || !ip_str[0]) return ESP_ERR_INVALID_ARG;
    struct in_addr a;
    if (!inet_aton(ip_str, &a)) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_peer_count; i++) {
        if (s_peers[i].ip_be == a.s_addr) {
            s_peers[i].is_static = 1;
            if (port) s_peers[i].tcp_port = port;
            xSemaphoreGive(s_lock);
            return ESP_OK;
        }
    }
    if (s_peer_count >= LX_CLUSTER_MAX_PEERS) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    lx_cluster_node_t *p = &s_peers[s_peer_count++];
    memset(p, 0, sizeof(*p));
    p->node_id      = ntohl(a.s_addr);
    p->ip_be        = a.s_addr;
    p->tcp_port     = port ? port : LX_CLUSTER_TCP_PORT;
    p->cores        = 1;
    p->is_static    = 1;
    p->last_seen_us = esp_timer_get_time();
    strlcpy(p->arch, "static", sizeof(p->arch));
    snprintf(p->name, sizeof(p->name), "peer-%s", ip_str);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

static esp_err_t eppp_start_link(void)
{
    if (!s_eppp.enabled || s_eppp_netif) return ESP_OK;

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    eppp_config_t cfg = s_eppp.role ? (eppp_config_t)EPPP_DEFAULT_CLIENT_CONFIG()
                                    : (eppp_config_t)EPPP_DEFAULT_SERVER_CONFIG();
    cfg.transport           = EPPP_TRANSPORT_UART;
    cfg.uart.port           = 1;
    cfg.uart.baud           = (int)s_eppp.baud;
    cfg.uart.tx_io          = s_eppp.tx_pin;
    cfg.uart.rx_io          = s_eppp.rx_pin;
    cfg.uart.queue_size     = 16;
    cfg.uart.rx_buffer_size = 2048;
    cfg.uart.rts_io         = -1;
    cfg.uart.cts_io         = -1;
    cfg.uart.flow_control   = 0;
    cfg.task.run_task       = true;
    cfg.task.stack_size     = 4096;
    cfg.task.priority       = 8;

    s_eppp_netif = eppp_init(s_eppp.role ? EPPP_CLIENT : EPPP_SERVER, &cfg);
    if (!s_eppp_netif) {
        ESP_LOGE(TAG, "eppp_init failed (role=%u tx=%d rx=%d baud=%lu)",
                 (unsigned)s_eppp.role, (int)s_eppp.tx_pin, (int)s_eppp.rx_pin, (unsigned long)s_eppp.baud);
        return ESP_FAIL;
    }
    err = eppp_netif_start(s_eppp_netif);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "eppp_netif_start failed: %s", esp_err_to_name(err));
        eppp_deinit(s_eppp_netif);
        s_eppp_netif = NULL;
        return err;
    }
    s_self.caps |= LX_CLUSTER_CAP_EPPP;

    uint32_t peer_ip = s_eppp.peer_ip_be ? s_eppp.peer_ip_be
                                         : (s_eppp.role ? EPPP_DEFAULT_SERVER_IP() : EPPP_DEFAULT_CLIENT_IP());
    char ipbuf[20];
    ip_to_str(peer_ip, ipbuf, sizeof(ipbuf));
    lx_cluster_add_static_peer(ipbuf, LX_CLUSTER_TCP_PORT);
    ESP_LOGI(TAG, "EPPP UART1 %s active (tx=%d rx=%d baud=%lu, peer=%s)",
             s_eppp.role ? "CLIENT 192.168.11.2" : "HOST 192.168.11.1",
             (int)s_eppp.tx_pin, (int)s_eppp.rx_pin, (unsigned long)s_eppp.baud, ipbuf);
    return ESP_OK;
}

static void eppp_load_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open("p4_eppp", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t u8 = 0;
    int8_t i8 = 0;
    uint32_t u32 = 0;
    if (nvs_get_u8(h, "enabled", &u8) == ESP_OK) s_eppp.enabled = (u8 != 0);
    if (nvs_get_u8(h, "role", &u8) == ESP_OK)    s_eppp.role = u8;
    if (nvs_get_i8(h, "tx_pin", &i8) == ESP_OK)  s_eppp.tx_pin = i8;
    if (nvs_get_i8(h, "rx_pin", &i8) == ESP_OK)  s_eppp.rx_pin = i8;
    if (nvs_get_u32(h, "baud", &u32) == ESP_OK && u32 >= 9600) s_eppp.baud = u32;
    if (nvs_get_u32(h, "peer_ip", &u32) == ESP_OK) s_eppp.peer_ip_be = u32;
    nvs_close(h);
}

void lx_cluster_eppp_get(lx_cluster_eppp_cfg_t *out)
{
    if (out) *out = s_eppp;
}

esp_err_t lx_cluster_eppp_set(const lx_cluster_eppp_cfg_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    s_eppp = *cfg;
    if (s_eppp.enabled) s_self.caps |= LX_CLUSTER_CAP_EPPP;
    else                s_self.caps &= ~LX_CLUSTER_CAP_EPPP;

    nvs_handle_t h;
    esp_err_t err = nvs_open("p4_eppp", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_u8(h, "enabled", s_eppp.enabled ? 1 : 0);
    nvs_set_u8(h, "role", s_eppp.role);
    nvs_set_i8(h, "tx_pin", s_eppp.tx_pin);
    nvs_set_i8(h, "rx_pin", s_eppp.rx_pin);
    nvs_set_u32(h, "baud", s_eppp.baud);
    nvs_set_u32(h, "peer_ip", s_eppp.peer_ip_be);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

/* ── Distributed Benchmark (Parallel Map-Reduce across Self + Peers) ────── */

typedef struct {
    lx_cluster_node_t node;
    lx_prime_req_t    req;
    lx_prime_resp_t   resp;
    lx_cluster_stat_t stat;
    esp_err_t         err;
    SemaphoreHandle_t done;
} bench_slice_t;

static void bench_worker(void *arg)
{
    bench_slice_t *s = (bench_slice_t *)arg;
    size_t out_len = 0;
    uint32_t flags = s->node.is_self ? LX_CLUSTER_FLAG_LOCAL_ONLY : LX_CLUSTER_FLAG_REMOTE_ONLY;
    s->err = lx_cluster_exec(LX_KERNEL_PRIME_RANGE,
                             &s->req, sizeof(s->req),
                             &s->resp, sizeof(s->resp), &out_len,
                             s->node.node_id, flags, &s->stat);
    if (s->err == ESP_OK && out_len != sizeof(s->resp)) s->err = ESP_ERR_INVALID_SIZE;
    xSemaphoreGive(s->done);
    vTaskDelete(NULL);
}

int lx_cluster_benchmark(char *out, size_t out_size)
{
    if (!out || !out_size) return 0;
    lx_cluster_node_t nodes[1 + LX_CLUSTER_MAX_PEERS];
    lx_cluster_self(&nodes[0]);
    int n_peers = lx_cluster_get_peers(&nodes[1], LX_CLUSTER_MAX_PEERS);
    int total_nodes = 1 + n_peers;
    if (total_nodes > 8) total_nodes = 8;

    const uint32_t range_total = 120000u; /* primes in [2 .. 120002) -> exact count = 11301 */
    const uint32_t chunk = range_total / (uint32_t)total_nodes;

    bench_slice_t *slices = (bench_slice_t *)calloc((size_t)total_nodes, sizeof(bench_slice_t));
    if (!slices) return snprintf(out, out_size, "benchmark: out of memory\n");

    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < total_nodes; i++) {
        slices[i].node = nodes[i];
        slices[i].req.start = 2u + (uint32_t)i * chunk;
        slices[i].req.count = (i == total_nodes - 1) ? (range_total - (uint32_t)i * chunk) : chunk;
        slices[i].done = xSemaphoreCreateBinary();
        if (i == 0) {
            /* Run self inline after spawning remote worker threads so all run in parallel */
            continue;
        }
        if (xTaskCreate(bench_worker, "clst_bm", 4096, &slices[i], 5, NULL) != pdPASS) {
            slices[i].err = ESP_ERR_NO_MEM;
            xSemaphoreGive(slices[i].done);
        }
    }

    /* Run local slice 0 in parallel while peers crunch theirs */
    size_t out_len0 = 0;
    slices[0].err = lx_cluster_exec(LX_KERNEL_PRIME_RANGE,
                                    &slices[0].req, sizeof(slices[0].req),
                                    &slices[0].resp, sizeof(slices[0].resp), &out_len0,
                                    s_self.node_id, LX_CLUSTER_FLAG_LOCAL_ONLY, &slices[0].stat);

    for (int i = 1; i < total_nodes; i++) {
        xSemaphoreTake(slices[i].done, pdMS_TO_TICKS(10000));
    }
    int64_t wall_us = esp_timer_get_time() - t0;

    uint32_t total_primes = 0;
    int ok_nodes = 0;
    int pos = snprintf(out, out_size,
                       "Distributed Prime Benchmark [2..%u) across %d node(s):\n",
                       (unsigned)(2u + range_total), total_nodes);
    for (int i = 0; i < total_nodes && pos < (int)out_size - 1; i++) {
        char ipbuf[20];
        ip_to_str(slices[i].node.ip_be, ipbuf, sizeof(ipbuf));
        if (slices[i].err == ESP_OK) {
            ok_nodes++;
            total_primes += slices[i].resp.prime_count;
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-16s %-15s %5u primes  exec %4.1f ms  wall %4.1f ms%s\n",
                            slices[i].node.name, ipbuf,
                            (unsigned)slices[i].resp.prime_count,
                            slices[i].stat.exec_us / 1000.0f,
                            slices[i].stat.total_us / 1000.0f,
                            slices[i].node.is_self ? " (local)" : "");
        } else {
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-16s %-15s FAILED (%s)\n",
                            slices[i].node.name, ipbuf, esp_err_to_name(slices[i].err));
        }
        if (slices[i].done) vSemaphoreDelete(slices[i].done);
    }
    pos += snprintf(out + pos, out_size - (size_t)pos,
                    "Total: %u primes (expected 11301) across %d/%d nodes in %.1f ms wall%s",
                    (unsigned)total_primes, ok_nodes, total_nodes, wall_us / 1000.0f,
                    (ok_nodes == total_nodes && total_primes == 11301u) ? " [VERIFIED]" : "");
    free(slices);
    return pos;
}

/* ── Distributed 128-bit PIE SIMD & EEMBC CoreMark Benchmarks ───────────── */

typedef struct {
    lx_cluster_node_t node;
    lx_simd_req_t     req;
    lx_simd_resp_t    resp;
    lx_cluster_stat_t stat;
    esp_err_t         err;
    SemaphoreHandle_t done;
} simd_slice_t;

static void simd_worker(void *arg)
{
    simd_slice_t *s = (simd_slice_t *)arg;
    size_t out_len = 0;
    uint32_t flags = s->node.is_self ? LX_CLUSTER_FLAG_LOCAL_ONLY : LX_CLUSTER_FLAG_REMOTE_ONLY;
    s->err = lx_cluster_exec(LX_KERNEL_SIMD_BENCH,
                             &s->req, sizeof(s->req),
                             &s->resp, sizeof(s->resp), &out_len,
                             s->node.node_id, flags, &s->stat);
    if (s->err == ESP_OK && out_len != sizeof(s->resp)) s->err = ESP_ERR_INVALID_SIZE;
    xSemaphoreGive(s->done);
    vTaskDelete(NULL);
}

int lx_cluster_bench_simd(char *out, size_t out_size)
{
    if (!out || !out_size) return 0;
    lx_cluster_node_t nodes[1 + LX_CLUSTER_MAX_PEERS];
    lx_cluster_self(&nodes[0]);
    int n_peers = lx_cluster_get_peers(&nodes[1], LX_CLUSTER_MAX_PEERS);
    int total_nodes = 1 + n_peers;
    if (total_nodes > 8) total_nodes = 8;

    simd_slice_t *slices = (simd_slice_t *)calloc((size_t)total_nodes, sizeof(simd_slice_t));
    if (!slices) return snprintf(out, out_size, "simd: out of memory\n");

    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < total_nodes; i++) {
        slices[i].node       = nodes[i];
        slices[i].req.length = 1024;
        slices[i].req.iters  = 4096; /* 4.19M int16 MACs per node */
        slices[i].done       = xSemaphoreCreateBinary();
        if (i == 0) continue;
        if (xTaskCreate(simd_worker, "clst_simd", 4096, &slices[i], 5, NULL) != pdPASS) {
            slices[i].err = ESP_ERR_NO_MEM;
            xSemaphoreGive(slices[i].done);
        }
    }

    size_t out_len0 = 0;
    slices[0].err = lx_cluster_exec(LX_KERNEL_SIMD_BENCH,
                                    &slices[0].req, sizeof(slices[0].req),
                                    &slices[0].resp, sizeof(slices[0].resp), &out_len0,
                                    s_self.node_id, LX_CLUSTER_FLAG_LOCAL_ONLY, &slices[0].stat);

    for (int i = 1; i < total_nodes; i++) {
        xSemaphoreTake(slices[i].done, pdMS_TO_TICKS(12000));
    }
    int64_t wall_us = esp_timer_get_time() - t0;

    double total_mmacs_scalar = 0.0;
    double total_mmacs_pie = 0.0;
    int ok_nodes = 0, all_verified = 1;
    int pos = snprintf(out, out_size,
                       "128-bit PIE SIMD Benchmark (1024x4096 int16 MACs/node) across %d node(s):\n",
                       total_nodes);
    for (int i = 0; i < total_nodes && pos < (int)out_size - 1; i++) {
        if (slices[i].err == ESP_OK) {
            const lx_simd_resp_t *r = &slices[i].resp;
            ok_nodes++;
            if (!r->verified) all_verified = 0;
            double sc_mmac = r->scalar_us ? ((double)r->total_macs / (double)r->scalar_us) : 0.0;
            double pi_mmac = r->simd_us   ? ((double)r->total_macs / (double)r->simd_us)   : 0.0;
            double speedup = (r->simd_us && r->scalar_us) ? ((double)r->scalar_us / (double)r->simd_us) : 1.0;
            total_mmacs_scalar += sc_mmac;
            total_mmacs_pie    += pi_mmac;
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s C %4.1fms (%5.1f MMAC/s) | PIE-128(%uq/c%u) %4.1fms (%6.1f MMAC/s) %4.2fx %s\n",
                            slices[i].node.name,
                            r->scalar_us / 1000.0f, sc_mmac,
                            (unsigned)r->q_regs_used, (unsigned)r->core_id,
                            r->simd_us / 1000.0f, pi_mmac,
                            speedup, r->verified ? "[OK]" : "[MISMATCH!]");
        } else {
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s FAILED (%s)\n",
                            slices[i].node.name, esp_err_to_name(slices[i].err));
            all_verified = 0;
        }
        if (slices[i].done) vSemaphoreDelete(slices[i].done);
    }
    pos += snprintf(out + pos, out_size - (size_t)pos,
                    "Cluster Aggregate: Scalar %.1f MMAC/s -> PIE-128 %.1f MMAC/s (%.2fx) in %.1f ms wall%s",
                    total_mmacs_scalar, total_mmacs_pie,
                    total_mmacs_scalar > 0.0 ? (total_mmacs_pie / total_mmacs_scalar) : 1.0,
                    wall_us / 1000.0f,
                    (ok_nodes == total_nodes && all_verified) ? " [BIT-EXACT]" : "");
    free(slices);
    return pos;
}

typedef struct {
    lx_cluster_node_t node;
    lx_gemm_i8_req_t  req;
    lx_simd_resp_t    resp;
    lx_cluster_stat_t stat;
    esp_err_t         err;
    SemaphoreHandle_t done;
} gemm8_slice_t;

static void gemm8_worker(void *arg)
{
    gemm8_slice_t *s = (gemm8_slice_t *)arg;
    size_t out_len = 0;
    uint32_t flags = s->node.is_self ? LX_CLUSTER_FLAG_LOCAL_ONLY : LX_CLUSTER_FLAG_REMOTE_ONLY;
    s->err = lx_cluster_exec(LX_KERNEL_GEMM_I8,
                             &s->req, sizeof(s->req),
                             &s->resp, sizeof(s->resp), &out_len,
                             s->node.node_id, flags, &s->stat);
    if (s->err == ESP_OK && out_len != sizeof(s->resp)) s->err = ESP_ERR_INVALID_SIZE;
    xSemaphoreGive(s->done);
    vTaskDelete(NULL);
}

int lx_cluster_bench_gemm_i8(char *out, size_t out_size)
{
    if (!out || !out_size) return 0;
    lx_cluster_node_t nodes[1 + LX_CLUSTER_MAX_PEERS];
    lx_cluster_self(&nodes[0]);
    int n_peers = lx_cluster_get_peers(&nodes[1], LX_CLUSTER_MAX_PEERS);
    int total_nodes = 1 + n_peers;
    if (total_nodes > 8) total_nodes = 8;

    gemm8_slice_t *slices = (gemm8_slice_t *)calloc((size_t)total_nodes, sizeof(gemm8_slice_t));
    if (!slices) return snprintf(out, out_size, "gemm8: out of memory\n");

    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < total_nodes; i++) {
        slices[i].node      = nodes[i];
        slices[i].req.M     = 0;
        slices[i].req.N     = 1024;
        slices[i].req.K     = 4096;
        slices[i].req.flags = 1;
        slices[i].done      = xSemaphoreCreateBinary();
        if (i == 0) continue;
        if (xTaskCreate(gemm8_worker, "clst_g8", 4096, &slices[i], 5, NULL) != pdPASS) {
            slices[i].err = ESP_ERR_NO_MEM;
            xSemaphoreGive(slices[i].done);
        }
    }

    size_t out_len0 = 0;
    slices[0].err = lx_cluster_exec(LX_KERNEL_GEMM_I8,
                                    &slices[0].req, sizeof(slices[0].req),
                                    &slices[0].resp, sizeof(slices[0].resp), &out_len0,
                                    s_self.node_id, LX_CLUSTER_FLAG_LOCAL_ONLY, &slices[0].stat);

    for (int i = 1; i < total_nodes; i++) xSemaphoreTake(slices[i].done, pdMS_TO_TICKS(12000));
    int64_t wall_us = esp_timer_get_time() - t0;

    double tot_sc = 0.0, tot_pi = 0.0;
    int ok_nodes = 0, all_ver = 1;
    int pos = snprintf(out, out_size,
                       "128-bit PIE INT8 Neural MAC Benchmark (1024x4096 s8/node) across %d node(s):\n",
                       total_nodes);
    for (int i = 0; i < total_nodes && pos < (int)out_size - 1; i++) {
        if (slices[i].err == ESP_OK) {
            const lx_simd_resp_t *r = &slices[i].resp;
            ok_nodes++;
            if (!r->verified) all_ver = 0;
            double sc_m = r->scalar_us ? ((double)r->total_macs / (double)r->scalar_us) : 0.0;
            double pi_m = r->simd_us   ? ((double)r->total_macs / (double)r->simd_us)   : 0.0;
            double sp   = (r->simd_us && r->scalar_us) ? ((double)r->scalar_us / (double)r->simd_us) : 1.0;
            tot_sc += sc_m;
            tot_pi += pi_m;
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s C %4.1fms (%5.1f MMAC/s) | PIE-I8(%uq/c%u) %4.1fms (%6.1f MMAC/s) %5.2fx %s\n",
                            slices[i].node.name, r->scalar_us / 1000.0f, sc_m,
                            (unsigned)r->q_regs_used, (unsigned)r->core_id,
                            r->simd_us / 1000.0f, pi_m, sp, r->verified ? "[OK]" : "[MISMATCH]");
        } else {
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s FAILED (%s)\n", slices[i].node.name, esp_err_to_name(slices[i].err));
            all_ver = 0;
        }
        if (slices[i].done) vSemaphoreDelete(slices[i].done);
    }
    pos += snprintf(out + pos, out_size - (size_t)pos,
                    "Cluster INT8 Aggregate: Scalar %.1f MMAC/s -> PIE-I8 %.1f MMAC/s (%.2fx) in %.1f ms wall%s",
                    tot_sc, tot_pi, tot_sc > 0.0 ? (tot_pi / tot_sc) : 1.0, wall_us / 1000.0f,
                    (ok_nodes == total_nodes && all_ver) ? " [BIT-EXACT]" : "");
    free(slices);
    return pos;
}

typedef struct {
    lx_cluster_node_t  node;
    lx_coremark_req_t  req;
    lx_coremark_resp_t resp;
    lx_cluster_stat_t  stat;
    esp_err_t          err;
    SemaphoreHandle_t  done;
} cm_slice_t;

static void cm_worker(void *arg)
{
    cm_slice_t *s = (cm_slice_t *)arg;
    size_t out_len = 0;
    uint32_t flags = s->node.is_self ? LX_CLUSTER_FLAG_LOCAL_ONLY : LX_CLUSTER_FLAG_REMOTE_ONLY;
    s->err = lx_cluster_exec(LX_KERNEL_COREMARK,
                             &s->req, sizeof(s->req),
                             &s->resp, sizeof(s->resp), &out_len,
                             s->node.node_id, flags, &s->stat);
    if (s->err == ESP_OK && out_len != sizeof(s->resp)) s->err = ESP_ERR_INVALID_SIZE;
    xSemaphoreGive(s->done);
    vTaskDelete(NULL);
}

int lx_cluster_bench_coremark(uint32_t threads, uint32_t iterations, char *out, size_t out_size)
{
    if (!out || !out_size) return 0;
    if (threads < 1 || threads > 2) threads = 2;

    lx_cluster_node_t nodes[1 + LX_CLUSTER_MAX_PEERS];
    lx_cluster_self(&nodes[0]);
    int n_peers = lx_cluster_get_peers(&nodes[1], LX_CLUSTER_MAX_PEERS);
    int total_nodes = 1 + n_peers;
    if (total_nodes > 8) total_nodes = 8;

    cm_slice_t *slices = (cm_slice_t *)calloc((size_t)total_nodes, sizeof(cm_slice_t));
    if (!slices) return snprintf(out, out_size, "coremark: out of memory\n");

    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < total_nodes; i++) {
        slices[i].node           = nodes[i];
        slices[i].req.iterations = iterations;
        slices[i].req.threads    = threads;
        slices[i].done           = xSemaphoreCreateBinary();
        if (i == 0) continue;
        if (xTaskCreate(cm_worker, "clst_cm", 4096, &slices[i], 5, NULL) != pdPASS) {
            slices[i].err = ESP_ERR_NO_MEM;
            xSemaphoreGive(slices[i].done);
        }
    }

    size_t out_len0 = 0;
    slices[0].err = lx_cluster_exec(LX_KERNEL_COREMARK,
                                    &slices[0].req, sizeof(slices[0].req),
                                    &slices[0].resp, sizeof(slices[0].resp), &out_len0,
                                    s_self.node_id, LX_CLUSTER_FLAG_LOCAL_ONLY, &slices[0].stat);

    for (int i = 1; i < total_nodes; i++) {
        xSemaphoreTake(slices[i].done, pdMS_TO_TICKS(50000));
    }
    int64_t wall_us = esp_timer_get_time() - t0;

    double total_cm = 0.0;
    uint32_t total_cores = 0;
    int ok_nodes = 0, official_all = 1;
    int pos = snprintf(out, out_size,
                       "Cluster EEMBC CoreMark 1.0 (%u thread(s)/node%s) across %d node(s):\n",
                       (unsigned)threads, iterations ? ", quick" : ", official >=10s", total_nodes);
    for (int i = 0; i < total_nodes && pos < (int)out_size - 1; i++) {
        if (slices[i].err == ESP_OK) {
            const lx_coremark_resp_t *r = &slices[i].resp;
            ok_nodes++;
            total_cm += (double)r->iter_per_sec;
            total_cores += r->threads;
            if (r->valid != 1) official_all = 0;
            double cm_mhz = (slices[i].node.cpu_mhz && r->threads)
                          ? ((double)r->iter_per_sec / (double)(slices[i].node.cpu_mhz * r->threads))
                          : 0.0;
            const char *tag = r->valid == 1 ? "VALID" : r->valid == 2 ? "CRC-OK" : "FAIL";
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s %7.1f CM (%4.2f/MHz/c)  %uT  %5u it  %4.1fs  crc=%04x [%s]\n",
                            slices[i].node.name,
                            r->iter_per_sec, cm_mhz,
                            (unsigned)r->threads, (unsigned)r->iterations,
                            r->elapsed_ms / 1000.0f, (unsigned)r->crc_final, tag);
        } else {
            pos += snprintf(out + pos, out_size - (size_t)pos,
                            "  %-15s FAILED (%s)\n",
                            slices[i].node.name, esp_err_to_name(slices[i].err));
            official_all = 0;
        }
        if (slices[i].done) vSemaphoreDelete(slices[i].done);
    }
    pos += snprintf(out + pos, out_size - (size_t)pos,
                    "Total Cluster CoreMark: %.1f iter/s across %d/%d nodes (%u RISC-V cores) in %.1fs%s",
                    total_cm, ok_nodes, total_nodes, (unsigned)total_cores,
                    wall_us / 1000000.0f,
                    (ok_nodes == total_nodes && official_all) ? " [OFFICIAL VALIDATED]" : "");
    free(slices);
    return pos;
}

/* ── DevLink Command Handler ────────────────────────────────────────────── */

int lx_cluster_devlink(const char *cmd, char *out, size_t out_size)
{
    if (!out || !out_size) return 0;
    if (!cmd) cmd = "";
    while (*cmd == ' ') cmd++;

    if (strncmp(cmd, "bench", 5) == 0) {
        return lx_cluster_benchmark(out, out_size);
    }

    if (strncmp(cmd, "simd", 4) == 0) {
        return lx_cluster_bench_simd(out, out_size);
    }

    if (strncmp(cmd, "gemm8", 5) == 0) {
        return lx_cluster_bench_gemm_i8(out, out_size);
    }

    if (strncmp(cmd, "coremark", 8) == 0) {
        uint32_t threads = 2, iters = 0;
        const char *sub = cmd + 8;
        while (*sub == ' ') sub++;
        if (*sub) sscanf(sub, "%lu %lu", (unsigned long *)&threads, (unsigned long *)&iters);
        return lx_cluster_bench_coremark(threads, iters, out, out_size);
    }

    if (strncmp(cmd, "add ", 4) == 0) {
        esp_err_t err = lx_cluster_add_static_peer(cmd + 4, LX_CLUSTER_TCP_PORT);
        return snprintf(out, out_size, err == ESP_OK ? "added static peer %s" : "invalid peer IP: %s", cmd + 4);
    }

    if (strncmp(cmd, "eppp", 4) == 0) {
        const char *sub = cmd + 4;
        while (*sub == ' ') sub++;
        lx_cluster_eppp_cfg_t c;
        lx_cluster_eppp_get(&c);
        if (!*sub || strcmp(sub, "status") == 0) {
            return snprintf(out, out_size, "eppp %s (%s) role=%s tx=%d rx=%d baud=%lu local=%s peer=%s",
                            c.enabled ? "enabled" : "disabled",
                            s_eppp_netif ? "running" : "stopped",
                            c.role ? "client" : "host",
                            (int)c.tx_pin, (int)c.rx_pin, (unsigned long)c.baud,
                            c.role ? "192.168.11.2" : "192.168.11.1",
                            c.role ? "192.168.11.1" : "192.168.11.2");
        }
        int tx = c.tx_pin, rx = c.rx_pin;
        unsigned long baud = c.baud;
        if (strncmp(sub, "host", 4) == 0 || strcmp(sub, "on") == 0) {
            c.enabled = true;
            c.role = 0;
            if (strncmp(sub, "host", 4) == 0) sscanf(sub + 4, "%d %d %lu", &tx, &rx, &baud);
        } else if (strncmp(sub, "client", 6) == 0) {
            c.enabled = true;
            c.role = 1;
            sscanf(sub + 6, "%d %d %lu", &tx, &rx, &baud);
        } else if (strcmp(sub, "off") == 0) {
            c.enabled = false;
        } else {
            return snprintf(out, out_size, "usage: cluster eppp [status | host [tx rx baud] | client [tx rx baud] | off]");
        }
        c.tx_pin = (int8_t)tx;
        c.rx_pin = (int8_t)rx;
        if (baud >= 9600) c.baud = (uint32_t)baud;
        lx_cluster_eppp_set(&c);
        if (c.enabled && !s_eppp_netif) eppp_start_link();
        return snprintf(out, out_size, "eppp %s (%s) role=%s tx=%d rx=%d baud=%lu",
                        c.enabled ? "enabled" : "disabled",
                        s_eppp_netif ? "running" : "reboot to apply",
                        c.role ? "client" : "host", (int)c.tx_pin, (int)c.rx_pin, (unsigned long)c.baud);
    }

    if (strncmp(cmd, "json", 4) == 0) {
        lx_cluster_node_t self;
        lx_cluster_self(&self);
        lx_cluster_node_t peers[LX_CLUSTER_MAX_PEERS];
        int np = lx_cluster_get_peers(peers, LX_CLUSTER_MAX_PEERS);
        char ipbuf[20];
        ip_to_str(self.ip_be, ipbuf, sizeof(ipbuf));
        int pos = snprintf(out, out_size,
            "{\"self\":{\"id\":\"%08x\",\"name\":\"%s\",\"arch\":\"%s\",\"board\":\"%s\","
            "\"ip\":\"%s\",\"mhz\":%u,\"cores\":%u,\"ram_kb\":%u,\"caps\":%u,\"jobs\":%u},\"peers\":[",
            (unsigned)self.node_id, self.name, self.arch, self.board, ipbuf,
            (unsigned)self.cpu_mhz, (unsigned)self.cores, (unsigned)self.free_ram_kb,
            (unsigned)self.caps, (unsigned)self.jobs_done);
        for (int i = 0; i < np && pos < (int)out_size - 160; i++) {
            ip_to_str(peers[i].ip_be, ipbuf, sizeof(ipbuf));
            pos += snprintf(out + pos, out_size - (size_t)pos,
                "%s{\"id\":\"%08x\",\"name\":\"%s\",\"arch\":\"%s\",\"board\":\"%s\","
                "\"ip\":\"%s\",\"port\":%u,\"mhz\":%u,\"cores\":%u,\"ram_kb\":%u,"
                "\"caps\":%u,\"active\":%u,\"jobs\":%u,\"rtt_us\":%u}",
                i ? "," : "", (unsigned)peers[i].node_id, peers[i].name, peers[i].arch, peers[i].board,
                ipbuf, (unsigned)peers[i].tcp_port, (unsigned)peers[i].cpu_mhz, (unsigned)peers[i].cores,
                (unsigned)peers[i].free_ram_kb, (unsigned)peers[i].caps, (unsigned)peers[i].active_jobs,
                (unsigned)peers[i].jobs_done, (unsigned)peers[i].last_rtt_us);
        }
        pos += snprintf(out + pos, out_size - (size_t)pos, "]}");
        return pos;
    }

    /* Default: human-readable status */
    lx_cluster_node_t self;
    lx_cluster_self(&self);
    lx_cluster_node_t peers[LX_CLUSTER_MAX_PEERS];
    int np = lx_cluster_get_peers(peers, LX_CLUSTER_MAX_PEERS);
    char ipbuf[20];
    ip_to_str(self.ip_be, ipbuf, sizeof(ipbuf));

    int pos = snprintf(out, out_size,
        "Self: %s [%s/%s] id=%08x ip=%s %uMHz x%u %.1fMB free jobs=%u\n"
        "Peers (%d online):\n",
        self.name, self.arch, self.board, (unsigned)self.node_id, ipbuf,
        (unsigned)self.cpu_mhz, (unsigned)self.cores, self.free_ram_kb / 1024.0f,
        (unsigned)self.jobs_done, np);
    for (int i = 0; i < np && pos < (int)out_size - 96; i++) {
        ip_to_str(peers[i].ip_be, ipbuf, sizeof(ipbuf));
        pos += snprintf(out + pos, out_size - (size_t)pos,
            "  %-16s %-9s %-15s %4uMHz x%u %5.1fMB jobs=%u rtt=%.1fms%s%s\n",
            peers[i].name, peers[i].arch, ipbuf,
            (unsigned)peers[i].cpu_mhz, (unsigned)peers[i].cores,
            peers[i].free_ram_kb / 1024.0f, (unsigned)peers[i].jobs_done,
            peers[i].last_rtt_us / 1000.0f,
            (peers[i].caps & LX_CLUSTER_CAP_VOICE_AI) ? " [voice-ai]" :
            (peers[i].caps & LX_CLUSTER_CAP_NATIVE_HOST) ? " [host]" :
            (peers[i].caps & LX_CLUSTER_CAP_HEADLESS) ? " [headless]" : "",
            (peers[i].caps & LX_CLUSTER_CAP_MIC) ? " [mic]" : "");
    }
    return pos;
}

/* ── Init ───────────────────────────────────────────────────────────────── */

esp_err_t lx_cluster_init(void)
{
    if (s_inited) return ESP_OK;
    s_lock = xSemaphoreCreateMutex();
    s_pool_lock = xSemaphoreCreateMutex();
    if (!s_lock || !s_pool_lock) return ESP_ERR_NO_MEM;
    for (int i = 0; i < MAX_POOL_SLOTS; i++) {
        s_pool[i].ip_be = 0;
        s_pool[i].port  = 0;
        s_pool[i].fd    = -1;
        s_pool[i].mu    = xSemaphoreCreateMutex();
        if (!s_pool[i].mu) return ESP_ERR_NO_MEM;
    }

    eppp_load_nvs();
    memset(&s_self, 0, sizeof(s_self));

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_BASE);
    s_self.node_id = ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
                     ((uint32_t)mac[4] << 8)  | (uint32_t)mac[5];
    if (s_self.node_id == 0) s_self.node_id = 0x57494E54u;

    const bsp_info_t *bi = bsp_info();
    strlcpy(s_self.board, bi->id ? bi->id : "unknown", sizeof(s_self.board));
    default_friendly_name(s_self.board, s_self.name, sizeof(s_self.name));

    /* Optional custom node name from NVS */
    nvs_handle_t h;
    if (nvs_open("p4_clst", NVS_READONLY, &h) == ESP_OK) {
        size_t nlen = sizeof(s_self.name);
        nvs_get_str(h, "name", s_self.name, &nlen);
        nvs_close(h);
    }

#if CONFIG_IDF_TARGET_ESP32S31
    strlcpy(s_self.arch, "esp32s31", sizeof(s_self.arch));
    s_self.cpu_mhz = 320;
    s_self.cores   = 2;
    s_self.caps   |= LX_CLUSTER_CAP_PIE_SIMD;
#else
    strlcpy(s_self.arch, "esp32p4", sizeof(s_self.arch));
    s_self.cpu_mhz = 360;
    s_self.cores   = 2;
    s_self.caps   |= LX_CLUSTER_CAP_PIE_SIMD;
#endif

    if (bi->display_w > 0 && bi->display_h > 0) s_self.caps |= LX_CLUSTER_CAP_DISPLAY;
    else                                        s_self.caps |= LX_CLUSTER_CAP_HEADLESS;
    s_self.caps |= LX_CLUSTER_CAP_WIFI;
    if (s_eppp.enabled) s_self.caps |= LX_CLUSTER_CAP_EPPP;
    if ((bi->caps & BSP_CAP_MIC) && bsp_audio_in_rate() > 0) s_self.caps |= LX_CLUSTER_CAP_MIC;
    if (bi->caps & BSP_CAP_AUDIO)                            s_self.caps |= LX_CLUSTER_CAP_SPEAKER;

    s_self.tcp_port = LX_CLUSTER_TCP_PORT;
    s_self.is_self  = 1;
    refresh_self_dynamic();

    s_inited = true;

    if (s_eppp.enabled) {
        eppp_start_link();
    }
    if (s_eppp.enabled && s_eppp.peer_ip_be) {
        char ipbuf[20];
        ip_to_str(s_eppp.peer_ip_be, ipbuf, sizeof(ipbuf));
        lx_cluster_add_static_peer(ipbuf, LX_CLUSTER_TCP_PORT);
    }

    xTaskCreatePinnedToCore(discovery_task, "clst_disc", 4096, NULL, 4, NULL, 0);
    xTaskCreatePinnedToCore(rpc_server_task, "clst_rpc", 6144, NULL, 5, NULL, 1);

    ESP_LOGI(TAG, "cluster ready: %s [%s/%s] id=%08x (%s)",
             s_self.name, s_self.arch, s_self.board, (unsigned)s_self.node_id,
             (s_self.caps & LX_CLUSTER_CAP_HEADLESS) ? "headless worker" : "display head");
    return ESP_OK;
}

bool lx_cluster_ready(void)
{
    return s_inited;
}
