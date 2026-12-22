/*
 * Cluster Fractal — Live Distributed Compute PAPP (PAPP_IF_CLST).
 *
 * Splits every 400x240 Mandelbrot frame into 16 horizontal bands and dispatches
 * them dynamically in parallel across ALL online cluster nodes (Winter-5,
 * Winter-7, Winter-Headless, Tessa-S31, Winter-Pico, Tessa-Zero, and PC host).
 * Falls back cleanly to local execution when standalone or in Solo mode.
 *
 * Controls (Touch / Mouse / Keyboard / Gamepad):
 *   - Tap/Click fractal  : zoom in 2x at clicked point
 *   - Right-click / B    : zoom out 2x
 *   - Tap MODE / C / X   : toggle CLUSTER vs SOLO mode
 *   - Tap AUTO / Space/A : toggle continuous auto-zoom stress flythrough
 *   - Tap RESET / R / Y  : reset view
 *   - HOME / Ctrl+Esc    : pause menu / exit
 */
#include "papp/papp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PAPP_MANIFEST(
    .id = "tool.cluster_mandel",
    .name = "Cluster Fractal",
    .version = PAPP_APP_VERSION,
    .main_stack = 24576
);

#define SURF_W      400
#define SURF_H      240
#define HUD_H       36
#define FRAC_H      (SURF_H - HUD_H)
#define NUM_TILES   16
#define TILE_H      (FRAC_H / NUM_TILES)   /* 12 px * 400 = 4800 bytes/tile */
#define MAX_NODES   8

typedef struct __attribute__((packed)) {
    int32_t x0, y0, w, h;
    int32_t full_w, full_h, max_iter;
    float   cx, cy, scale;
} mandel_req_t;

/* ── Minimal 5x7 uppercase/digit/punctuation bitmap font ─────────────────── */
static const uint8_t k_font5x7[][5] = {
    [' ' - 32] = {0x00,0x00,0x00,0x00,0x00}, ['!' - 32] = {0x00,0x00,0x5F,0x00,0x00},
    ['%' - 32] = {0x23,0x13,0x08,0x64,0x62}, ['(' - 32] = {0x00,0x1C,0x22,0x41,0x00},
    [')' - 32] = {0x00,0x41,0x22,0x1C,0x00}, ['+' - 32] = {0x08,0x08,0x3E,0x08,0x08},
    [',' - 32] = {0x00,0x50,0x30,0x00,0x00}, ['-' - 32] = {0x08,0x08,0x08,0x08,0x08},
    ['.' - 32] = {0x00,0x60,0x60,0x00,0x00}, ['/' - 32] = {0x20,0x10,0x08,0x04,0x02},
    ['0' - 32] = {0x3E,0x51,0x49,0x45,0x3E}, ['1' - 32] = {0x00,0x42,0x7F,0x40,0x00},
    ['2' - 32] = {0x42,0x61,0x51,0x49,0x46}, ['3' - 32] = {0x21,0x41,0x45,0x4B,0x31},
    ['4' - 32] = {0x18,0x14,0x12,0x7F,0x10}, ['5' - 32] = {0x27,0x45,0x45,0x45,0x39},
    ['6' - 32] = {0x3C,0x4A,0x49,0x49,0x30}, ['7' - 32] = {0x01,0x71,0x09,0x05,0x03},
    ['8' - 32] = {0x36,0x49,0x49,0x49,0x36}, ['9' - 32] = {0x06,0x49,0x49,0x29,0x1E},
    [':' - 32] = {0x00,0x36,0x36,0x00,0x00}, ['=' - 32] = {0x14,0x14,0x14,0x14,0x14},
    ['A' - 32] = {0x7E,0x11,0x11,0x11,0x7E}, ['B' - 32] = {0x7F,0x49,0x49,0x49,0x36},
    ['C' - 32] = {0x3E,0x41,0x41,0x41,0x22}, ['D' - 32] = {0x7F,0x41,0x41,0x22,0x1C},
    ['E' - 32] = {0x7F,0x49,0x49,0x49,0x41}, ['F' - 32] = {0x7F,0x09,0x09,0x09,0x01},
    ['G' - 32] = {0x3E,0x41,0x49,0x49,0x7A}, ['H' - 32] = {0x7F,0x08,0x08,0x08,0x7F},
    ['I' - 32] = {0x00,0x41,0x7F,0x41,0x00}, ['J' - 32] = {0x20,0x40,0x41,0x3F,0x01},
    ['K' - 32] = {0x7F,0x08,0x14,0x22,0x41}, ['L' - 32] = {0x7F,0x40,0x40,0x40,0x40},
    ['M' - 32] = {0x7F,0x02,0x0C,0x02,0x7F}, ['N' - 32] = {0x7F,0x04,0x08,0x10,0x7F},
    ['O' - 32] = {0x3E,0x41,0x41,0x41,0x3E}, ['P' - 32] = {0x7F,0x09,0x09,0x09,0x06},
    ['Q' - 32] = {0x3E,0x41,0x51,0x21,0x5E}, ['R' - 32] = {0x7F,0x09,0x19,0x29,0x46},
    ['S' - 32] = {0x46,0x49,0x49,0x49,0x31}, ['T' - 32] = {0x01,0x01,0x7F,0x01,0x01},
    ['U' - 32] = {0x3F,0x40,0x40,0x40,0x3F}, ['V' - 32] = {0x1F,0x20,0x40,0x20,0x1F},
    ['W' - 32] = {0x3F,0x40,0x38,0x40,0x3F}, ['X' - 32] = {0x63,0x14,0x08,0x14,0x63},
    ['Y' - 32] = {0x07,0x08,0x70,0x08,0x07}, ['Z' - 32] = {0x61,0x51,0x49,0x45,0x43},
    ['[' - 32] = {0x00,0x7F,0x41,0x41,0x00}, [']' - 32] = {0x00,0x41,0x41,0x7F,0x00},
    ['_' - 32] = {0x40,0x40,0x40,0x40,0x40},
};

static void draw_rect(uint16_t *px, int stride, int x, int y, int w, int h, uint16_t col)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SURF_W) w = SURF_W - x;
    if (y + h > SURF_H) h = SURF_H - y;
    for (int r = 0; r < h; r++) {
        uint16_t *row = px + (y + r) * stride + x;
        for (int c = 0; c < w; c++) row[c] = col;
    }
}

static void draw_text(uint16_t *px, int stride, int x, int y, const char *s, uint16_t col)
{
    for (; *s; s++) {
        char ch = *s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch >= 32 && ch <= '_') {
            const uint8_t *g = k_font5x7[ch - 32];
            for (int c = 0; c < 5; c++) {
                uint8_t bits = g[c];
                if (x + c >= 0 && x + c < SURF_W) {
                    for (int r = 0; r < 7; r++) {
                        if ((bits & (1u << r)) && y + r >= 0 && y + r < SURF_H)
                            px[(y + r) * stride + x + c] = col;
                    }
                }
            }
        }
        x += 6;
    }
}

/* Vivid RGB565 Mandelbrot palette */
static uint16_t s_pal[256];
static void init_palette(void)
{
    for (int i = 0; i < 255; i++) {
        float t = (float)i / 40.0f;
        int r = (int)(127.5f + 127.5f * sinf(t * 2.1f + 0.0f));
        int g = (int)(127.5f + 127.5f * sinf(t * 2.1f + 2.094f));
        int b = (int)(127.5f + 127.5f * sinf(t * 2.1f + 4.188f));
        s_pal[i] = PAPP_RGB565(r, g, b);
    }
    s_pal[255] = 0x0000;
}

static const uint16_t k_node_colors[MAX_NODES] = {
    PAPP_RGB565(0, 230, 120),   /* local self: emerald */
    PAPP_RGB565(40, 180, 255),  /* peer 1: cyan */
    PAPP_RGB565(255, 170, 40),  /* peer 2: amber */
    PAPP_RGB565(230, 90, 255),  /* peer 3: magenta */
    PAPP_RGB565(255, 90, 90),   /* peer 4: coral */
    PAPP_RGB565(180, 255, 60),  /* peer 5: lime */
    PAPP_RGB565(255, 230, 80),  /* peer 6: gold */
    PAPP_RGB565(130, 150, 255), /* peer 7: periwinkle */
};

/* ── Distributed tile worker state ──────────────────────────────────────── */
static uint8_t  s_iter_buf[SURF_W * FRAC_H];
static uint8_t  s_tile_owner[NUM_TILES];

typedef struct {
    int                 slot;
    papp_cluster_node_t node;
    const papp_if_clst_t *clst;
    float               cx, cy, scale;
    int                 max_iter;
    volatile int       *next_tile;
    int                 tiles_done;
    uint32_t            total_exec_us;
    uint32_t            total_wall_us;
    int                 failed;
} worker_ctx_t;

static void compute_tile_local_fallback(const mandel_req_t *r, uint8_t *dst)
{
    float inv = r->scale / (float)r->full_w;
    float hw = 0.5f * (float)r->full_w;
    float hh = 0.5f * (float)r->full_h;
    int max_it = r->max_iter > 255 ? 255 : r->max_iter;
    for (int row = 0; row < r->h; row++) {
        float ci = r->cy + ((float)(r->y0 + row) - hh) * inv;
        for (int col = 0; col < r->w; col++) {
            float cr = r->cx + ((float)(r->x0 + col) - hw) * inv;
            float zr = 0.0f, zi = 0.0f;
            int it = 0;
            while (it < max_it) {
                float zr2 = zr * zr, zi2 = zi * zi;
                if (zr2 + zi2 > 4.0f) break;
                zi = 2.0f * zr * zi + ci;
                zr = zr2 - zi2 + cr;
                it++;
            }
            dst[(size_t)row * (size_t)r->w + (size_t)col] = (uint8_t)it;
        }
    }
}

static int tile_worker(void *arg)
{
    worker_ctx_t *w = (worker_ctx_t *)arg;
    for (;;) {
        if (papp_exit_requested()) break;
        int t = __atomic_fetch_add(w->next_tile, 1, __ATOMIC_SEQ_CST);
        if (t >= NUM_TILES) break;

        int y0 = t * TILE_H;
        int h = (t == NUM_TILES - 1) ? (FRAC_H - y0) : TILE_H;
        mandel_req_t req = {
            .x0 = 0, .y0 = y0, .w = SURF_W, .h = h,
            .full_w = SURF_W, .full_h = FRAC_H,
            .max_iter = w->max_iter,
            .cx = w->cx, .cy = w->cy, .scale = w->scale,
        };
        uint8_t *dst = s_iter_buf + (size_t)y0 * SURF_W;
        size_t need = (size_t)SURF_W * (size_t)h;
        size_t got = 0;
        papp_cluster_stat_t st = { 0 };
        int rc = PAPP_E_UNSUPPORTED;

        if (w->clst) {
            uint32_t flags = w->node.is_self ? PAPP_CLST_F_LOCAL_ONLY : PAPP_CLST_F_REMOTE_ONLY;
            rc = w->clst->exec(PAPP_CLST_K_MANDEL_TILE, &req, sizeof(req),
                               dst, need, &got, w->node.node_id, flags, &st);
        }

        if (rc == PAPP_E_OK && got == need) {
            s_tile_owner[t] = (uint8_t)w->slot;
            w->tiles_done++;
            w->total_exec_us += st.exec_us;
            w->total_wall_us += st.total_us;
        } else {
            /* If a remote node dropped mid-frame, compute locally so no tile is ever black */
            int64_t t0 = papp_time_us();
            compute_tile_local_fallback(&req, dst);
            uint32_t dt = (uint32_t)(papp_time_us() - t0);
            s_tile_owner[t] = 0;
            w->failed++;
            w->total_exec_us += dt;
            w->total_wall_us += dt;
            if (!w->node.is_self) break; /* stop hitting a dead peer for rest of frame */
        }
    }
    return 0;
}

/* Scenic Mandelbrot zoom targets for auto-zoom stress mode */
static const struct { float x, y, min_scale; } k_targets[] = {
    { -0.7436438f,  0.1318259f, 0.0008f },  /* Seahorse Valley */
    { -0.1607013f,  1.0375665f, 0.0012f },  /* Triple Spiral */
    {  0.2817179f,  0.5771053f, 0.0010f },  /* Elephant Fringe */
    { -1.2506600f,  0.0201200f, 0.0015f },  /* Mini-brot */
};

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    init_palette();

    papp_surface_cfg_t cfg = {
        .width = SURF_W, .height = SURF_H,
        .format = PAPP_PIXFMT_RGB565,
        .scale = PAPP_SCALE_STRETCH,
        .buffers = 2,
    };
    papp_surface_t *surf = papp_disp_surface_create(&cfg);
    if (!surf) {
        papp_log("cluster_mandel: no display\n");
        return 1;
    }

    const papp_if_clst_t *clst = papp_clst();
    /* 0 = MESH (self + peers), 1 = OFFLOAD (remote P4 peers only), 2 = SOLO (local only) */
    int run_mode = clst ? 0 : 2;
    bool auto_zoom = true;      /* immediately starts hammering the cluster! */
    int target_idx = 0;

    float cx = -0.55f, cy = 0.0f, scale = 3.2f;
    uint32_t frame_num = 0;
    uint32_t prev_btn = 0;
    bool prev_touch = false;
    int tx_last = 0, ty_last = 0;

    papp_cluster_node_t nodes[MAX_NODES];
    worker_ctx_t wctx[MAX_NODES];
    papp_thread_t *threads[MAX_NODES];

    papp_log("Cluster Fractal PIE-128 started (CLST=%s)\n", clst ? "available" : "unavailable");

    while (!papp_exit_requested()) {
        /* 1. Refresh online cluster roster */
        int n_nodes = 0;
        if (clst) {
            int np = clst->peer_count();
            if (run_mode != 1 || np == 0) {
                memset(&nodes[n_nodes], 0, sizeof(nodes[n_nodes]));
                clst->self_info(&nodes[n_nodes]);
                n_nodes++;
            }
            if (run_mode != 2) {
                for (int i = 0; i < np && n_nodes < MAX_NODES; i++) {
                    if (clst->get_peer(i, &nodes[n_nodes]) == PAPP_E_OK) n_nodes++;
                }
            }
        }
        if (n_nodes == 0) {
            memset(&nodes[0], 0, sizeof(nodes[0]));
            nodes[0].is_self = 1;
            snprintf(nodes[0].name, sizeof(nodes[0].name), "Local");
            n_nodes = 1;
        }

        /* 2. Auto-zoom smoothly through high-detail PIE-128 range and deep FPU spirals */
        if (auto_zoom) {
            float tx = k_targets[target_idx].x;
            float ty = k_targets[target_idx].y;
            cx += (tx - cx) * 0.10f;
            cy += (ty - cy) * 0.10f;
            scale *= 0.94f;
            if (scale < k_targets[target_idx].min_scale) {
                target_idx = (target_idx + 1) % (int)(sizeof(k_targets) / sizeof(k_targets[0]));
                scale = 3.2f;
            }
        }

        int max_iter = 160 + (int)(24.0f * logf(3.5f / (scale > 0.0001f ? scale : 0.0001f)));
        if (max_iter < 160) max_iter = 160;
        if (max_iter > 255) max_iter = 255;
        float step = scale / (float)SURF_W;
        /* 1 = PIE16 (8-wide Q4.12), 2 = PIE32 (4-wide Q5.27), 0 = FPU float */
        int math_tier = 0;
        if (cx > -2.5f && cx < 2.5f && cy > -2.5f && cy < 2.5f) {
            if (step >= 0.0008f)      math_tier = 1;
            else if (step >= 5.0e-8f) math_tier = 2;
        }

        /* 3. Fan out 16 tiles across all selected nodes dynamically in parallel */
        volatile int next_tile = 0;
        int64_t t_frame0 = papp_time_us();

        for (int i = 0; i < n_nodes; i++) {
            memset(&wctx[i], 0, sizeof(wctx[i]));
            wctx[i].slot      = i;
            wctx[i].node      = nodes[i];
            wctx[i].clst      = clst;
            wctx[i].cx        = cx;
            wctx[i].cy        = cy;
            wctx[i].scale     = scale;
            wctx[i].max_iter  = max_iter;
            wctx[i].next_tile = &next_tile;
            threads[i]        = NULL;
        }

        /* Spawn worker threads for slots 1..n-1 and run slot 0 on main thread */
        papp_thread_cfg_t tcfg = { .name = "clst_w", .stack_size = 8192, .prio = PAPP_PRIO_NORMAL, .core = -1 };
        for (int i = 1; i < n_nodes; i++) {
            threads[i] = papp_thread_create(tile_worker, &wctx[i], &tcfg);
        }
        tile_worker(&wctx[0]);
        for (int i = 1; i < n_nodes; i++) {
            if (threads[i]) papp_thread_join(threads[i], 10000, NULL);
        }

        int64_t frame_us = papp_time_us() - t_frame0;
        float frame_ms = frame_us / 1000.0f;
        float fps = frame_us > 0 ? (1000000.0f / (float)frame_us) : 0.0f;
        frame_num++;

        /* 4. Render colorized fractal + left-edge node ownership bars + HUD */
        int stride = 0;
        uint16_t *px = (uint16_t *)papp_disp_lock(surf, &stride);
        if (px) {
            int pal_shift = (int)(frame_num * 3);
            for (int y = 0; y < FRAC_H; y++) {
                const uint8_t *src = s_iter_buf + (size_t)y * SURF_W;
                uint16_t *dst = px + (size_t)y * (size_t)stride;
                int tid = y / TILE_H;
                if (tid >= NUM_TILES) tid = NUM_TILES - 1;
                uint16_t owner_col = k_node_colors[s_tile_owner[tid] % MAX_NODES];
                /* 4-pixel colored bar on left edge shows WHICH board computed this band! */
                dst[0] = owner_col; dst[1] = owner_col; dst[2] = owner_col; dst[3] = 0x0000;
                for (int x = 4; x < SURF_W; x++) {
                    uint8_t it = src[x];
                    dst[x] = (it >= (uint8_t)max_iter) ? 0x0000 : s_pal[(it + pal_shift) & 254];
                }
            }

            /* HUD panel along bottom 36 px */
            draw_rect(px, stride, 0, FRAC_H, SURF_W, HUD_H, PAPP_RGB565(12, 20, 38));
            draw_rect(px, stride, 0, FRAC_H, SURF_W, 1, PAPP_RGB565(50, 95, 160));

            const char *mstr = run_mode == 0 ? "MESH" : run_mode == 1 ? "P4OFF" : "SOLO";
            char line1[80];
            snprintf(line1, sizeof(line1), "%s %dN %.0fMS %.1fFPS I%d",
                     mstr, n_nodes, frame_ms, fps, max_iter);
            draw_text(px, stride, 6, FRAC_H + 4, line1, PAPP_RGB565(240, 248, 255));

            /* Active math engine pill: PIE16 (8x Q4.12), PIE32 (4x Q5.27), or FPU */
            draw_rect(px, stride, 198, FRAC_H + 2, 44, 12,
                      math_tier == 1 ? PAPP_RGB565(18, 145, 95) :
                      math_tier == 2 ? PAPP_RGB565(18, 130, 175) : PAPP_RGB565(150, 90, 25));
            draw_text(px, stride, 202, FRAC_H + 5,
                      math_tier == 1 ? "PIE16" : math_tier == 2 ? "PIE32" : " FPU ", 0xFFFF);

            /* Clickable HUD pills on right side of line 1 */
            draw_rect(px, stride, 246, FRAC_H + 2, 48, 12,
                      run_mode == 0 ? PAPP_RGB565(20, 120, 210) :
                      run_mode == 1 ? PAPP_RGB565(150, 60, 200) : PAPP_RGB565(90, 90, 100));
            draw_text(px, stride, 250, FRAC_H + 5, mstr, 0xFFFF);

            draw_rect(px, stride, 298, FRAC_H + 2, 48, 12,
                      auto_zoom ? PAPP_RGB565(25, 150, 80) : PAPP_RGB565(70, 80, 95));
            draw_text(px, stride, 304, FRAC_H + 5, "AUTO", 0xFFFF);

            draw_rect(px, stride, 350, FRAC_H + 2, 46, 12, PAPP_RGB565(75, 55, 110));
            draw_text(px, stride, 355, FRAC_H + 5, "RESET", 0xFFFF);

            /* Line 2: live per-node tile share with matching color dot */
            int nx = 6;
            for (int i = 0; i < n_nodes && nx < SURF_W - 60; i++) {
                draw_rect(px, stride, nx, FRAC_H + 20, 6, 8, k_node_colors[i % MAX_NODES]);
                char tag[24];
                char shortname[9];
                snprintf(shortname, sizeof(shortname), "%.8s", nodes[i].name);
                snprintf(tag, sizeof(tag), "%s:%d", shortname, wctx[i].tiles_done);
                draw_text(px, stride, nx + 9, FRAC_H + 21, tag, PAPP_RGB565(200, 220, 245));
                nx += 9 + (int)strlen(tag) * 6 + 6;
            }
            papp_disp_present(surf);
        }

        /* 5. Poll interactive input (touch / virtual mouse / gamepad / keyboard) */
        papp_touch_point_t tp[1];
        bool down = papp_disp_touch(surf, tp, 1) > 0;
        if (down) {
            tx_last = tp[0].x;
            ty_last = tp[0].y;
        } else if (prev_touch) {
            if (ty_last >= FRAC_H) {
                if (tx_last >= 246 && tx_last < 296) {
                    if (clst) run_mode = (run_mode + 1) % 3;
                } else if (tx_last >= 298 && tx_last < 348) {
                    auto_zoom = !auto_zoom;
                } else if (tx_last >= 350) {
                    auto_zoom = false; cx = -0.55f; cy = 0.0f; scale = 3.2f;
                }
            } else {
                auto_zoom = false;
                float inv = scale / (float)SURF_W;
                cx += ((float)tx_last - 0.5f * SURF_W) * inv;
                cy += ((float)ty_last - 0.5f * FRAC_H) * inv;
                scale *= 0.5f;
            }
        }
        prev_touch = down;

        papp_gamepad_t pad = { 0 };
        papp_input_gamepad(0, &pad);
        uint32_t edge = pad.buttons & ~prev_btn;
        prev_btn = pad.buttons;
        if (edge & PAPP_BTN_X) { if (clst) run_mode = (run_mode + 1) % 3; }
        if (edge & PAPP_BTN_A) { auto_zoom = !auto_zoom; }
        if (edge & PAPP_BTN_B) { auto_zoom = false; scale *= 2.0f; if (scale > 4.0f) scale = 4.0f; }
        if (edge & PAPP_BTN_Y) { auto_zoom = false; cx = -0.55f; cy = 0.0f; scale = 3.2f; }

        papp_input_event_t ev;
        while (papp_input_poll_event(&ev)) {
            if (ev.type == PAPP_EV_KEY_DOWN) {
                if (ev.code == 0x06) { if (clst) run_mode = (run_mode + 1) % 3; }   /* C */
                else if (ev.code == 0x2C) { auto_zoom = !auto_zoom; }               /* Space */
                else if (ev.code == 0x15) { auto_zoom = false; cx = -0.55f; cy = 0.0f; scale = 3.2f; } /* R */
                else if (ev.code == 0x2A) { auto_zoom = false; scale *= 2.0f; }     /* Backspace */
            }
        }

        if ((frame_num % 10) == 0) {
            papp_log("frame %lu (%s %s %dN I%d): %.1f ms (%.1f FPS)\n",
                     (unsigned long)frame_num,
                     run_mode == 0 ? "MESH" : run_mode == 1 ? "P4OFF" : "SOLO",
                     math_tier == 1 ? "PIE16" : math_tier == 2 ? "PIE32" : "FPU",
                     n_nodes, max_iter, frame_ms, fps);
        }
    }

    papp_disp_surface_destroy(surf);
    return 0;
}
