/*
 * e3d renderer: geometry (transform, light, clip, project) into draw lists,
 * then rasterising into an RGB565 target with a 1/x depth buffer (2.30).
 * From the projection on it is fixed point: each vertex is projected once to
 * a screen record, and triangles whose corners all have one are culled and
 * written with integer work only; the rest are clipped in float.
 *
 * Draw lists are layers, drawn in order:
 *   floor   background: drawn without a depth test, writes depth and marks its
 *           pixels in the stencil (1)
 *   shadow  only over unshadowed floor (stencil 1); darkens it, stencil 2
 *   opaque  depth tested (w > z), the objects and wireframes; the floor's depth
 *           hides what is below it
 *   fx      additive glows, depth tested
 *
 * Rasterising is tiled: the frame is cut into TILE_H-row bands, each drawn in
 * a colour + depth + stencil tile in internal SRAM and copied out once, so
 * PSRAM sees one write per pixel. Primitives are binned by band as they are
 * made, so the rasteriser reads only those of its band. Geometry and
 * rasterising both run on the two cores when there are 2 threads: objects are
 * taken from a shared list, then bands, as the threads come for them.
 */
#include "e3d.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "e3d_port.h"
#include "e3d_mem.h"
#include "e3d_simd.h"

#define now_us     e3d_port_time_us
#define alloc_sram e3d_port_alloc_sram
#define alloc_fast e3d_port_alloc_any
#define free_fast  e3d_port_free_aligned

#define SRAM_CHUNKS  8             /* per thread: 8 x 6 KB */
#define SRAM_RESERVE (40 * 1024)
#define DMA_RESERVE  (48 * 1024)   /* of that, DMA-capable: SD card transfers and Wi-Fi buffers */
#define NEAR    0.55f              /* view-space x of the near plane (1/0.55 = 1.82 < 2.0 in 2.30 depth!) */
#define TILE_H  12                 /* 12 rows x 16-bit Z = 48 KB/tile -> BOTH cores fit in HP SRAM at 1024px! */
#define FOG_ZN  4096               /* Direct integer LUT indexed by 16-bit z >> 4 (zero float casts!) */

enum { M_FLAT, M_GOURAUD, M_FLOOR, M_SHADOW, M_LINE, M_GLOW, M_BILLBOARD, M_TEX };
enum { L_FLOOR, L_SHADOW, L_OPAQUE, L_FX, NLAYERS };

/* A primitive in fixed point, 36 bytes, written as 9 words: thousands are
 * written each frame, so they are kept small. Triangles use all three corners,
 * lines two, the glow corner 0 (x[1]: its radius). */
#define SUB   16                   /* screen positions: 12.4 */
#define WONE  1073741824.f         /* depth 1/x: 2.30 */
/* guard band: corners stay this close to the centre, so that they fit 12.4 (|x| < 2048): 1800 px,
   less on frames wider or taller than about 490 px (e3d_create works it out) */
#define GB    (e->gb)
typedef union {
    struct {
        int32_t w[3];
        int16_t x[3], y[3];
        uint8_t r[3], g[3], b[3];
        uint8_t mode;
    };
    uint32_t u[9];
} prim_t;
_Static_assert(sizeof(prim_t) == 36, "prim_t size");

/* A layer's primitives, in chunks taken from the thread's pool. Chunks in
 * internal SRAM come first in the pool: writing a primitive there is several
 * times cheaper than to PSRAM, where every new cache line is read first. */
#define CHUNK   128
#define MAXCH   128
typedef struct {
    prim_t *ch[MAXCH];
    int n;
} plist_t;

static inline const prim_t *prim_at(const plist_t *l, int i) { return &l->ch[i / CHUNK][i % CHUNK]; }

/* the primitives of one layer that touch one band: indices into the layer's list */
typedef struct {
    uint16_t *i;
    int n, cap;
} bin_t;

typedef struct {
    uint16_t *c;
    uint16_t *z;                   /* 1/x in 16-bit (w >> 15), 0 = nothing (half bandwidth & SRAM!) */
    uint8_t *s;                    /* stencil: 1 floor, 2 shadowed floor (allocated in PSRAM, skipped when !shadows) */
    uint16_t *line;                /* render scale: one row stretched to the target width */
    int y0, y1;
    int in_psram;                  /* buffers that went to PSRAM, for e3d_stats */
} tile_t;

typedef struct {
    float v[3];                    /* view space */
    float c[3];                    /* colour 0..255 */
} cvert;

/* A vertex on the screen, as primitives take it: 1/x in 2.30, x and y in
 * 12.4. Its clip code says where it is; the screen bits only when not C_NEAR,
 * the position only when neither C_NEAR nor C_GB. */
typedef struct {
    int32_t w;
    int16_t x, y;
} sv_t;
enum { C_L = 1, C_R = 2, C_T = 4, C_B = 8, C_GB = 16, C_NEAR = 32, C_OFF = 64 };
#define C_OUT (C_L | C_R | C_T | C_B | C_NEAR)   /* all corners with one of these: nothing to draw */

/* What one geometry thread owns: its draw lists, binned by band as they are
 * made (bins[band * NLAYERS + layer]), and per-object scratch. */
typedef struct {
    plist_t list[NLAYERS];
    prim_t **pool;                 /* chunks: npool_sram in SRAM, then PSRAM ones */
    int npool, npool_sram, pool_cap, pool_used;
    bin_t *bins;
    void *scratch;                 /* holds the arrays below */
    void *lscratch;                /* holds nl */
    float (*vpos)[3];              /* view space */
    sv_t *sv, *ssv;                /* on the screen: the vertices, their shadows */
    uint8_t *clip, *sclip;         /* their clip codes */
    int nvert_cap;
    float (*lt)[2];                /* lit corner normals: kd, ks */
    uint32_t *ltag;
    int16_t *nl;                   /* batched lighting, per normal: L, H in, then colour factors out (SoA) */
    int16_t *nlb;                  /* the same for back faces (the normals turned round) */
    int nnorm_cap;
    uint32_t tag;
    int tris_drawn, shadow_tris;
    int32_t t_work, t_shadow, t_xform, t_light;   /* us this frame, for e3d_stats */
} geo_t;

/* an object recorded by e3d_draw, drawn in e3d_end */
typedef struct {
    e3d_object o;
    bool shadow;
} job_t;

typedef struct {
    const e3d_sprite *spr;
    int16_t x0, y0, w, h;
    int32_t z;
    uint8_t flip_x;
    uint8_t flash;
} bb_t;

#define E3D_MAX_BILLBOARDS 128
#define E3D_MAX_HALOS      16

typedef struct {
    float wx, wy, wz, world_r;
    uint8_t warmth;
} halo_req_t;

typedef struct {
    int16_t sx, sy;
    int32_t r2;
    uint32_t inv_r2;   /* (32 << 16) / r2 for zero-divide radial falloff */
    uint8_t warmth;
} halo_scr_t;

struct e3d {
    int w, h;                      /* the size drawn: the target scaled by the render scale */
    int w0, h0;                    /* the target's size */
    float gb;                      /* the guard band, GB (for the target's size: enough at any scale) */
    float focal0;                  /* the lens at the target's size */
    uint16_t *xmap;                /* target column -> drawn column */
    int scale;                     /* render scale, percent */
    int tile_h;                    /* adaptive band height (12 on P4, 8/6 on tight-SRAM S31 -> tiles_psram:0+0!) */
    int aa_mode;                   /* 0 = off, 1 = fast bilinear / edge AA */
    e3d_quality_t quality;
    uint16_t *fb;
    int stride;
    const uint16_t *bg;
    e3d_row_fn bg_fn;
    void *bg_ctx;
    e3d_camera cam;
    e3d_light light;
    e3d_params par;
    float focal;
    e3d_mat view;
    float vlight[3];               /* the light in view space */
    int shin_n;                    /* shininess as a whole number, 0 if it is not */
    bool floor_drawn;              /* shadows need a floor drawn before them */
    geo_t geo[2];
    job_t *jobs;
    int njobs, jobs_cap;
    int next_job;                  /* the next job to take, shared by the threads */
    int next_band;                 /* and the next band to draw */
    int task;                      /* what the worker does on go: 0 geometry, 1 raster, 2 simd check */
    const e3d_simd_t *simd_cand;   /* candidate table for Core-1 verification on S31 */
    int nbands;                    /* bands drawn this frame */
    int nbands0;                   /* bands the bins were made for (the target's height) */
    tile_t tile[2];
    e3d_stats st, st_frame;
    int64_t t0;
    uint8_t fog_lut[257];
    uint8_t fog_z[FOG_ZN];         /* direct integer fog factor by (z16 >> 4): see fog_tile */
    uint16_t fog_zmax;             /* max z16 with fog < 32 (pixels closer than this skip fog completely!) */
    float fog_zk;                  /* the density fog_z was made for */
    int threads;
#if E3D_PORT_THREADS
    e3d_port_thread worker;
    e3d_port_sem go, done;
#endif
    volatile bool quit;
    bb_t bbs[E3D_MAX_BILLBOARDS];
    int nbbs;
    const uint16_t *tex[E3D_MAX_TEXTURES];
    uint8_t tex_shift[E3D_MAX_TEXTURES];
    uint8_t *tex8;                 /* E3D_MAX_TEXTURES * 1024 indexed 32x32 textures (half cache footprint!) */
    uint16_t *tex_shade;           /* E3D_MAX_TEXTURES * 21 * 32 pre-shaded RGB565 COLORMAP (64B = 1 cache line!) */
    uint8_t tex8_valid[E3D_MAX_TEXTURES];
    halo_req_t halo_req[E3D_MAX_HALOS];
    halo_scr_t halo_scr[E3D_MAX_HALOS];
    int nhalo_req, nhalo_scr;
};

static inline int rgb565_dist2(uint16_t a, uint16_t b)
{
    int dr = ((int)(a >> 11) - (int)(b >> 11)) * 2;
    int dg = ((int)((a >> 5) & 63) - (int)((b >> 5) & 63));
    int db = ((int)(a & 31) - (int)(b & 31)) * 2;
    return dr * dr + dg * dg + db * db;
}

static void *tex_alloc_safe(size_t n)
{
    /* Keep at least 80 KB of internal DMA SRAM free for Wi-Fi, SD, and tile buffers
     * (puts textures in zero-wait HP SRAM on P4 while safely staying in PSRAM on S31!). */
    if (!e3d_port_is_s31() && e3d_port_dma_free() >= n + DMA_RESERVE + (32 * 1024)) {
        void *p = alloc_sram(n);
        if (p) return p;
    }
    return e3d_port_ext_alloc(n);
}

static void build_tex32_colormap(e3d_t *e, int slot, const uint16_t *pixels)
{
    if (!e->tex8)
        e->tex8 = tex_alloc_safe((size_t)E3D_MAX_TEXTURES * 1024u);
    if (!e->tex_shade)
        e->tex_shade = tex_alloc_safe((size_t)E3D_MAX_TEXTURES * 21u * 32u * sizeof(uint16_t));
    if (!e->tex8 || !e->tex_shade) {
        e->tex8_valid[slot] = 0;
        return;
    }
    uint16_t pal[32];
    int best_d[1024];
    pal[0] = pixels[0];
    int npal = 1;
    for (int i = 0; i < 1024; i++)
        best_d[i] = rgb565_dist2(pixels[i], pal[0]);
    /* Farthest-point 32-color palette: exact/lossless for <=32 unique colors, preserves beams/rivets/highlights! */
    for (int k = 1; k < 32; k++) {
        int far_i = 0, far_d = -1;
        for (int i = 0; i < 1024; i++) {
            if (best_d[i] > far_d) {
                far_d = best_d[i];
                far_i = i;
            }
        }
        if (far_d <= 0)
            break;
        uint16_t pc = pixels[far_i];
        pal[npal++] = pc;
        for (int i = 0; i < 1024; i++) {
            if (best_d[i] > 0) {
                int d = rgb565_dist2(pixels[i], pc);
                if (d < best_d[i]) best_d[i] = d;
            }
        }
    }
    for (int k = npal; k < 32; k++)
        pal[k] = pal[0];

    /* Map each texel to its nearest palette entry */
    uint8_t *t8 = e->tex8 + (size_t)slot * 1024u;
    for (int i = 0; i < 1024; i++) {
        uint16_t px = pixels[i];
        int bi = 0, bd = 0x7fffffff;
        for (int k = 0; k < npal; k++) {
            if (pal[k] == px) { bi = k; break; }
            int d = rgb565_dist2(px, pal[k]);
            if (d < bd) { bd = d; bi = k; }
        }
        t8[i] = (uint8_t)bi;
    }

    /* Pre-bake all 21 shade rows (sf = 12..32) into contiguous 64-byte cache-line blocks */
    uint16_t *ptbl = e->tex_shade + (size_t)slot * (21u * 32u);
    for (int sf = 12; sf <= 32; sf++) {
        uint16_t *row = ptbl + (size_t)(sf - 12) * 32u;
        for (int k = 0; k < 32; k++) {
            if (sf == 32) {
                row[k] = pal[k];
            } else {
                uint32_t c = pal[k];
                c = (c | (c << 16)) & 0x07E0F81Fu;
                c = ((c * (uint32_t)sf) >> 5) & 0x07E0F81Fu;
                row[k] = (uint16_t)(c | (c >> 16));
            }
        }
    }
    e->tex8_valid[slot] = 1;
}

void e3d_set_texture(e3d_t *e, int slot, const uint16_t *pixels, int size)
{
    if (!e || slot <= 0 || slot >= E3D_MAX_TEXTURES)
        return;
    e->tex[slot] = pixels;
    e->tex_shift[slot] = (size == 32) ? 5 : (size == 128) ? 7 : (size == 256) ? 8 : 6;
    if (pixels && size == 32)
        build_tex32_colormap(e, slot, pixels);
    else
        e->tex8_valid[slot] = 0;
}

void e3d_add_halo(e3d_t *e, float wx, float wy, float wz, float world_r, uint8_t warmth)
{
    if (!e || e->nhalo_req >= E3D_MAX_HALOS || world_r <= 0.1f)
        return;
    halo_req_t *h = &e->halo_req[e->nhalo_req++];
    h->wx = wx; h->wy = wy; h->wz = wz;
    h->world_r = world_r;
    h->warmth = warmth;
}

void e3d_set_aa(e3d_t *e, int mode) { if (e) e->aa_mode = mode ? 1 : 0; }
int  e3d_get_aa(const e3d_t *e)     { return e ? e->aa_mode : 0; }

static inline uint16_t avg565(uint16_t a, uint16_t b)
{
    return (uint16_t)(((a & 0xF7DEu) >> 1) + ((b & 0xF7DEu) >> 1) + (a & b & 0x0821u));
}

/* ── Setup ───────────────────────────────────────────────────────────────── */

static void raster(e3d_t *e, int tid);
static void geo_run(e3d_t *e, int tid);
static bool light_batch_check(void (*light_batch)(const int16_t *, int16_t *, int, const int16_t *, int));

/* the SIMD code for the chip this runs on (e3d_simd.h), NULL = plain C; one
 * choice per run, made by the first e3d_create. On ESP32-S31, xespv lives ONLY
 * on Core 1 (tid == 1), so Core 0 (tid == 0) stays plain C while Core 1 uses SIMD. */
static const e3d_simd_t *s_simd;
static bool s_simd_picked;
static bool s_simd_core1_only;
static bool s_simd_stretch_ok;
static bool s_simd_darken_ok;
static bool s_simd_fog_ok;

static inline const e3d_simd_t *simd_for(int tid)
{
    return (s_simd && (!s_simd_core1_only || tid == 1)) ? s_simd : NULL;
}

static bool stretch2x_check(void (*fn)(uint16_t *, const uint16_t *, int))
{
    if (!fn) return false;
    uint16_t src[16] __attribute__((aligned(16)));
    uint16_t dst[32] __attribute__((aligned(16)));
    for (int i = 0; i < 16; i++) src[i] = (uint16_t)(0x1234u + (uint16_t)(i * 0x0F11u));
    memset(dst, 0, sizeof(dst));
    fn(dst, src, 16);
    for (int i = 0; i < 16; i++) {
        if (dst[2 * i] != src[i] || dst[2 * i + 1] != src[i])
            return false;
    }
    return true;
}

static uint16_t darken_px_c(uint16_t px, int f)
{
    uint32_t c = px;
    c = (c | (c << 16)) & 0x07E0F81Fu;
    c = ((c * (uint32_t)f) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(c | (c >> 16));
}

static bool darken_check(void (*fn_u)(uint16_t *, int, int),
                         void (*fn_v)(uint16_t *, const uint16_t *, int))
{
    if (!fn_u || !fn_v) return false;
    static const uint16_t base[8] = {
        0xFFFFu, 0xF800u, 0x07E0u, 0x001Fu, 0xA514u, 0x7BEFu, 0x1234u, 0x0000u
    };
    static const uint16_t fv[8] __attribute__((aligned(16))) = { 0, 1, 7, 15, 16, 23, 31, 32 };
    uint16_t buf[8] __attribute__((aligned(16)));
    for (int f = 0; f <= 32; f += 7) {
        memcpy(buf, base, sizeof(buf));
        fn_u(buf, 8, f);
        for (int i = 0; i < 8; i++)
            if (buf[i] != darken_px_c(base[i], f)) return false;
    }
    memcpy(buf, base, sizeof(buf));
    fn_v(buf, fv, 8);
    for (int i = 0; i < 8; i++)
        if (buf[i] != darken_px_c(base[i], (int)fv[i])) return false;
    return true;
}

static bool fog_blend_check(void (*fn)(uint16_t *, const uint16_t *, const uint16_t *))
{
    if (!fn) return false;
    static const uint16_t base[8] = {
        0xFFFFu, 0xF800u, 0x07E0u, 0x001Fu, 0xA514u, 0x7BEFu, 0x1234u, 0x0000u
    };
    static const uint16_t fv[8] __attribute__((aligned(16))) = { 0, 1, 7, 15, 16, 23, 31, 32 };
    uint16_t fog_rgb = 0x9E7Du;
    uint16_t fB = fog_rgb & 0x1Fu, fG = (fog_rgb >> 5) & 0x3Fu, fR2 = ((fog_rgb >> 11) & 0x1Fu) << 1;
    uint16_t fc24[24] __attribute__((aligned(16)));
    for (int i = 0; i < 8; i++) { fc24[i] = fB; fc24[8 + i] = fG; fc24[16 + i] = fR2; }
    uint16_t buf[8] __attribute__((aligned(16)));
    memcpy(buf, base, sizeof(buf));
    fn(buf, fv, fc24);
    uint32_t fc = (fog_rgb | ((uint32_t)fog_rgb << 16)) & 0x07E0F81Fu;
    for (int i = 0; i < 8; i++) {
        uint32_t c = base[i];
        c = (c | (c << 16)) & 0x07E0F81Fu;
        c = ((c * (uint32_t)fv[i] + fc * (uint32_t)(32 - fv[i])) >> 5) & 0x07E0F81Fu;
        uint16_t ref = (uint16_t)(c | (c >> 16));
        if (buf[i] != ref) return false;
    }
    return true;
}

static void simd_verify_here(const e3d_simd_t *cand)
{
    if (!cand || !light_batch_check(cand->light)) {
        s_simd = NULL;
        s_simd_stretch_ok = false;
        s_simd_darken_ok = false;
        s_simd_fog_ok = false;
        return;
    }
    s_simd = cand;
    s_simd_stretch_ok = stretch2x_check(cand->stretch2x);
    s_simd_darken_ok  = darken_check(cand->darken_u, cand->darken_v);
    s_simd_fog_ok     = fog_blend_check(cand->fog_blend8);
}

#if E3D_PORT_THREADS
static int worker_main(void *arg)
{
    e3d_t *e = arg;
    /* only e3d_destroy ends it: leaving on an exit request would leave the
     * thread that draws waiting for its half of a frame */
    while (!e->quit) {
        if (!e3d_port_sem_take(e->go, 100))
            continue;
        if (e->quit)
            break;
        if (e->task == 2)
            simd_verify_here(e->simd_cand);
        else if (e->task)
            raster(e, 1);
        else
            geo_run(e, 1);
        e3d_port_sem_give(e->done);
    }
    return 0;
}
#endif

/* A tile buffer in internal SRAM while that leaves DMA_RESERVE of it, else in PSRAM (slower):
 * with too little left the SD card can't read or write (a launcher with Bluetooth up has
 * ~150 KB free; two 320-wide tiles are 72 KB) */
static void *tile_buf(size_t n, int *in_psram)
{
#ifndef E3D_HOST
    if (e3d_port_dma_free() < DMA_RESERVE + n + 1024) {
        ++*in_psram;
        return e3d_port_ext_alloc(n);
    }
#endif
    return alloc_fast(n);
}

static bool tile_alloc(tile_t *t, int w, int tile_h)
{
    size_t n = (size_t)w * (size_t)tile_h;
    t->c = tile_buf(n * sizeof(uint16_t), &t->in_psram);
    t->z = tile_buf(n * sizeof(uint16_t), &t->in_psram);
    /* Stencil is unused when shadows=false: keep it in PSRAM so both cores' c+z fit in HP SRAM! */
    t->s = e3d_port_ext_alloc(n);
    t->line = tile_buf((size_t)w * sizeof(uint16_t), &t->in_psram);
    return t->c && t->z && t->s && t->line;
}

static void tile_free(tile_t *t)
{
    if (t->c) free_fast(t->c);
    if (t->z) free_fast(t->z);
    if (t->s) e3d_port_ext_free(t->s);
    if (t->line) free_fast(t->line);
    memset(t, 0, sizeof(*t));
}

e3d_t *e3d_create(int width, int height, int threads)
{
    e3d_t *e = calloc(1, sizeof(*e));
    if (!e)
        return NULL;
    e->w = e->w0 = width;
    e->h = e->h0 = height;
    {
        int half = (width > height ? width : height) / 2;
        e->gb = half + 1800 < 2040 ? 1800.f : (float)(2040 - half);
    }
    e->tile_h = TILE_H;
#ifndef E3D_HOST
    {
        /* Pick the tallest band height (12 / 8 / 6 / 4) that fits ALL cores' c+z+line tiles
         * in internal SRAM above DMA_RESERVE so Core 1 (S31's SIMD core!) never spills to PSRAM! */
        size_t cores = (threads > 1 && e3d_port_threads_available()) ? 2u : 1u;
        size_t avail = e3d_port_dma_free();
        static const int cand_h[4] = { TILE_H, 8, 6, 4 };
        for (int ci = 0; ci < 4; ci++) {
            int th = cand_h[ci];
            size_t need = cores * ((size_t)width * (size_t)th * 4u + (size_t)width * 2u) + DMA_RESERVE + 4096u;
            e->tile_h = th;
            if (avail >= need) break;
        }
    }
#endif
    e->xmap = calloc((size_t)width, sizeof(uint16_t));
    e->nbands = e->nbands0 = (height + e->tile_h - 1) / e->tile_h;
    e->geo[0].bins = calloc((size_t)e->nbands * NLAYERS, sizeof(bin_t));
    e->geo[1].bins = calloc((size_t)e->nbands * NLAYERS, sizeof(bin_t));
    if (!e->xmap || !e->geo[0].bins || !e->geo[1].bins || !tile_alloc(&e->tile[0], width, e->tile_h)) {
        e3d_destroy(e);
        return NULL;
    }
    e->focal = e->focal0 = (float)width / 42.44f * 35.f;
    e->scale = 100;
    e->par = (e3d_params){
        .ambient = 0.35f, .diffuse = 0.95f, .specular = 0.85f, .shininess = 24.f,
        .shadow_y = 1.f, .shadow_dark = 0.45f, .fog_density = 0.f,
        .fog_rgb565 = 0xA514, .clear_rgb565 = 0, .shadows = true, .dither = false,
    };
    e->light = (e3d_light){ .pos = { 0, 1000, 0 }, .r = 240, .g = 240, .b = 220 };
    for (int i = 0; i <= 256; i++)   /* fog factor for depth * density * 32 = i */
        e->fog_lut[i] = (uint8_t)(expf(-(float)i / 32.f) * 32.f + 0.5f);
    e->threads = 1;
#if E3D_PORT_THREADS
    if (threads > 1 && e3d_port_threads_available() && tile_alloc(&e->tile[1], width, e->tile_h)) {
        e->go = e3d_port_sem_create();
        e->done = e3d_port_sem_create();
        if (e->go && e->done)
            e->worker = e3d_port_thread_start(worker_main, e, 1, 8192);
        if (e->worker)
            e->threads = 2;
    }
#else
    (void)threads;
#endif
    if (!s_simd_picked) {
        s_simd_picked = true;
        bool c1_only = false;
        const e3d_simd_t *cand = e3d_simd_pick(&c1_only);
        s_simd_core1_only = c1_only;
        if (cand && c1_only) {
#if E3D_PORT_THREADS
            if (e->threads == 2) {
                e->simd_cand = cand;
                e->task = 2;
                e3d_port_sem_give(e->go);
                e3d_port_sem_take(e->done, -1);
            }
#endif
        } else {
            simd_verify_here(cand);
        }
        E3D_LOG("SIMD: %s%s (2x:%d dk:%d fg:%d) th:%d tiles_psram:%d+%d",
                s_simd ? s_simd->name : "none, plain C",
                (s_simd && s_simd_core1_only) ? " [Core1]" : "",
                s_simd_stretch_ok ? 1 : 0, s_simd_darken_ok ? 1 : 0, s_simd_fog_ok ? 1 : 0,
                e->tile_h, e->tile[0].in_psram, e->tile[1].in_psram);
    }
    return e;
}

void e3d_destroy(e3d_t *e)
{
    if (!e)
        return;
#if E3D_PORT_THREADS
    if (e->worker) {
        e->quit = true;
        e3d_port_sem_give(e->go);
        e3d_port_thread_join(e->worker);
    }
    if (e->go) e3d_port_sem_destroy(e->go);
    if (e->done) e3d_port_sem_destroy(e->done);
#endif
    for (int k = 0; k < 2; k++) {
        geo_t *g = &e->geo[k];
        for (int i = 0; i < g->npool; i++) {
            if (i < g->npool_sram)
                free_fast(g->pool[i]);
            else
                free(g->pool[i]);
        }
        free(g->pool);
        if (g->bins)
            for (int i = 0; i < e->nbands0 * NLAYERS; i++)
                if (g->bins[i].i)
                    free_fast(g->bins[i].i);
        free(g->bins);
        free(g->scratch);
        free(g->lscratch);
    }
    free(e->jobs);
    if (e->tex8) free_fast(e->tex8);
    if (e->tex_shade) free_fast(e->tex_shade);
    tile_free(&e->tile[0]);
    tile_free(&e->tile[1]);
    free(e->xmap);
    free(e);
}

e3d_camera *e3d_cam(e3d_t *e) { return &e->cam; }
e3d_light *e3d_light_get(e3d_t *e) { return &e->light; }
e3d_params *e3d_params_get(e3d_t *e) { return &e->par; }
void e3d_set_focal(e3d_t *e, float f)
{
    e->focal0 = f;
    e->focal = f * (float)e->w / (float)e->w0;
}

void e3d_set_render_scale(e3d_t *e, int percent)
{
    if (percent > 100) percent = 100;
    if (percent < 25) percent = 25;
    e->w = (e->w0 * percent + 50) / 100;
    e->h = (e->h0 * percent + 50) / 100;
    e->nbands = (e->h + e->tile_h - 1) / e->tile_h;
    e->focal = e->focal0 * (float)e->w / (float)e->w0;
    e->scale = percent;
    for (int x = 0; x < e->w0; x++)
        e->xmap[x] = (uint16_t)(x * e->w / e->w0);
}
int e3d_render_scale(const e3d_t *e) { return e->scale; }

void e3d_set_quality(e3d_t *e, e3d_quality_t q)
{
    e->quality = q == E3D_QUALITY_FAST ? E3D_QUALITY_FAST : E3D_QUALITY_STANDARD;
    e3d_set_render_scale(e, e->quality == E3D_QUALITY_FAST ? E3D_FAST_SCALE : 100);
}
e3d_quality_t e3d_quality(const e3d_t *e) { return e->quality; }

/* fog is left out in fast mode */
static inline bool fog_on(const e3d_t *e)
{
    return e->par.fog_density > 0.f && e->quality != E3D_QUALITY_FAST;
}
void e3d_set_background(e3d_t *e, const uint16_t *img) { e->bg = img; e->bg_fn = NULL; }
void e3d_set_background_rows(e3d_t *e, e3d_row_fn fn, void *ctx) { e->bg_fn = fn; e->bg_ctx = ctx; e->bg = NULL; }
const e3d_stats *e3d_get_stats(e3d_t *e) { return &e->st; }

void e3d_camera_move(e3d_t *e, float dx, float dy, float dz, float dh, float dp, float dt)
{
    e->cam.pos[0] += dx;
    e->cam.pos[1] += dy;
    e->cam.pos[2] += dz;
    e->cam.heading = fmodf(e->cam.heading + dh, 360.f);
    e->cam.pitch = fmodf(e->cam.pitch + dp, 360.f);
    e->cam.tilt = fmodf(e->cam.tilt + dt, 360.f);
}

/* chunk c into the pool: at the end, or after the SRAM ones when sram */
static bool pool_add(geo_t *g, prim_t *c, bool sram)
{
    if (g->npool == g->pool_cap) {
        int cap = g->pool_cap ? g->pool_cap * 2 : 16;
        prim_t **q = realloc(g->pool, sizeof(*q) * (size_t)cap);
        if (!q)
            return false;
        g->pool = q;
        g->pool_cap = cap;
    }
    int at = sram ? g->npool_sram++ : g->npool;
    memmove(&g->pool[at + 1], &g->pool[at], sizeof(*g->pool) * (size_t)(g->npool - at));
    g->pool[at] = c;
    g->npool++;
    return true;
}

/* the first primitive of a new chunk */
static prim_t *push_chunk(geo_t *g, plist_t *l)
{
    int c = l->n / CHUNK;
    if (c == MAXCH)
        return NULL;
    if (g->pool_used == g->npool) {
        prim_t *q = malloc(sizeof(prim_t) * CHUNK);
        if (!q)
            return NULL;
        if (!pool_add(g, q, false)) {
            free(q);
            return NULL;
        }
    }
    l->ch[c] = g->pool[g->pool_used++];
    l->n++;
    return l->ch[c];
}

static inline prim_t *push(geo_t *g, int layer)
{
    plist_t *l = &g->list[layer];
    unsigned n = (unsigned)l->n;
    if (__builtin_expect(n % CHUNK == 0, 0))
        return push_chunk(g, l);
    l->n = (int)n + 1;
    return &l->ch[n / CHUNK][n % CHUNK];
}

/* bins are small and hot: SRAM when it can */
static bool bin_grow(bin_t *bin)
{
    int cap = bin->cap ? bin->cap * 2 : 64;
    uint16_t *q = alloc_fast(sizeof(*q) * (size_t)cap);
    if (!q)
        return false;
    if (bin->i) {
        memcpy(q, bin->i, sizeof(*q) * (size_t)bin->n);
        free_fast(bin->i);
    }
    bin->i = q;
    bin->cap = cap;
    return true;
}

/* p (the last one pushed to the layer) into the bins of the bands that rows
 * [y0, y1) touch (0 <= y0, y1 <= h) */
static inline void bin_prim(const e3d_t *e, geo_t *g, int layer, const prim_t *p, int y0, int y1)
{
    (void)p;
    if (y1 <= y0)
        return;
    uint16_t idx = (uint16_t)(g->list[layer].n - 1);
    int th = e->tile_h;
    unsigned b, b1;
    if (th == 12) {
        b = (unsigned)y0 / 12u;
        b1 = (unsigned)(y1 - 1) / 12u;
    } else if (th == 8) {
        b = (unsigned)y0 >> 3;
        b1 = (unsigned)(y1 - 1) >> 3;
    } else if (th == 4) {
        b = (unsigned)y0 >> 2;
        b1 = (unsigned)(y1 - 1) >> 2;
    } else {
        b = (unsigned)y0 / (unsigned)th;
        b1 = (unsigned)(y1 - 1) / (unsigned)th;
    }
    if (b1 >= (unsigned)e->nbands)
        b1 = (unsigned)e->nbands - 1;
    bin_t *bin = &g->bins[b * NLAYERS + layer];
    for (; b <= b1; b++, bin += NLAYERS) {
        if (__builtin_expect(bin->n == bin->cap, 0) && !bin_grow(bin))
            continue;
        bin->i[bin->n++] = idx;
    }
}

void e3d_begin(e3d_t *e, uint16_t *pixels, int stride)
{
    e->fb = pixels;
    e->stride = stride;
#ifndef E3D_HOST
    /* One more SRAM chunk a frame, for the thread with fewer, while the
     * internal heap keeps SRAM_RESERVE free for the launcher and the app, and
     * DMA_RESERVE of it DMA-capable (without it, SD card reads fail). */
    geo_t *gs = &e->geo[e->threads == 2 && e->geo[1].npool_sram < e->geo[0].npool_sram];
    if (gs->npool_sram < SRAM_CHUNKS &&
        e3d_port_sram_free() > SRAM_RESERVE + sizeof(prim_t) * CHUNK &&
        e3d_port_dma_free() > DMA_RESERVE + sizeof(prim_t) * CHUNK) {
        prim_t *c = alloc_sram(sizeof(prim_t) * CHUNK);
        if (c && !pool_add(gs, c, true))
            free_fast(c);
    }
#endif
    for (int k = 0; k < 2; k++) {
        e->geo[k].pool_used = 0;
        for (int i = 0; i < NLAYERS; i++)
            e->geo[k].list[i].n = 0;
        e->geo[k].tris_drawn = e->geo[k].shadow_tris = 0;
        e->geo[k].t_work = e->geo[k].t_shadow = e->geo[k].t_xform = e->geo[k].t_light = 0;
        for (int i = 0; i < e->nbands * NLAYERS; i++)
            e->geo[k].bins[i].n = 0;
    }
    e->njobs = 0;
    e->nbbs = 0;
    e->nhalo_req = 0;
    e->nhalo_scr = 0;
    memset(&e->st_frame, 0, sizeof(e->st_frame));
    e->floor_drawn = false;
    e->t0 = now_us();
    int n = (int)e->par.shininess;
    e->shin_n = ((float)n == e->par.shininess && n > 0 && n <= 1024) ? n : 0;

    /* the original's view: tilt(x) * pitch(z) * heading(y) * move(-pos) */
    e3d_mat r;
    e3d_move(&e->view, -e->cam.pos[0], -e->cam.pos[1], -e->cam.pos[2]);
    e3d_rotate(&r, 0, -e->cam.heading, 0);
    e3d_mul(&r, &e->view);
    e->view = r;
    e3d_rotate(&r, 0, 0, -e->cam.pitch);
    e3d_mul(&r, &e->view);
    e->view = r;
    e3d_rotate(&r, -e->cam.tilt, 0, 0);
    e3d_mul(&r, &e->view);
    e->view = r;
}

/* ── Geometry ────────────────────────────────────────────────────────────── */

static inline float dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* 1/sqrt(x) to about 0.2%: no fsqrt or fdiv, which are slow on the P4's FPU */
static inline float rsqrt_fast(float x)
{
    union { float f; uint32_t i; } u = { x };
    u.i = 0x5f375a86u - (u.i >> 1);
    return u.f * (1.5f - 0.5f * x * u.f * u.f);
}

static inline void norm3(float v[3])
{
    float l = dot3(v, v);
    if (l > 0.f) {
        l = rsqrt_fast(l);
        v[0] *= l; v[1] *= l; v[2] *= l;
    }
}

static inline float clampc(float c) { return c < 0.5f ? 0.5f : c > 254.5f ? 254.5f : c; }

static inline float ipow(float s, int n)
{
    float r = 1.f;
    for (; n; n >>= 1, s *= s)
        if (n & 1)
            r *= s;
    return r;
}

/* Lighting at a point with unit normal n, as two factors so it can be cached per
 * corner and used with any surface colour:
 *   colour = base * (ambient + kd * light) + ks * light
 * kd: diffuse (n.L), ks: Blinn-Phong highlight. */
static void light_terms(const e3d_t *e, const float p[3], const float n[3], float *kd, float *ks)
{
    /* in view space: the camera is at the origin */
    const float *lp = e->vlight;
    float L[3] = { lp[0] - p[0], lp[1] - p[1], lp[2] - p[2] };
    float V[3] = { -p[0], -p[1], -p[2] };
    norm3(L);
    norm3(V);
    float d = dot3(n, L);
    if (d <= 0.f) {
        *kd = *ks = 0.f;
        return;
    }
    float H[3] = { L[0] + V[0], L[1] + V[1], L[2] + V[2] };
    norm3(H);
    float s = dot3(n, H);
    *kd = d * e->par.diffuse * (1.f / 255.f);
    *ks = s <= 0.f ? 0.f : (e->shin_n ? ipow(s, e->shin_n) : powf(s, e->par.shininess)) * e->par.specular;
}

static inline void lit_color(const e3d_t *e, const float base[3], float kd, float ks, float out[3])
{
    out[0] = clampc(base[0] * (e->par.ambient + kd * e->light.r) + ks * e->light.r);
    out[1] = clampc(base[1] * (e->par.ambient + kd * e->light.g) + ks * e->light.g);
    out[2] = clampc(base[2] * (e->par.ambient + kd * e->light.b) + ks * e->light.b);
}

static inline float clampxy(float v) { return v < -1e6f ? -1e6f : v > 1e6f ? 1e6f : v; }

static inline int16_t row_clamp(float y, int h)
{
    return (int16_t)(y < 0.f ? 0 : y > (float)h ? h : (int)y);
}

/* view space (x >= NEAR) -> screen x, y and 1/x */
static inline void project_vert(const e3d_t *e, const float v[3], float out[3])
{
    float w = 1.f / v[0];
    out[0] = clampxy((float)e->w * 0.5f + v[2] * w * e->focal);
    out[1] = clampxy((float)e->h * 0.5f - v[1] * w * e->focal);
    out[2] = w;
}

/* screen position in 12.4, rounded (|v| < GB, so the bias keeps it positive) */
static inline int32_t fix4(float v) { return (int32_t)(v * (float)SUB + 32768.5f) - 32768; }

/* the corners of one primitive, packed into its 9 words: 9 stores, not 19 */
static inline void prim_write(prim_t *p, int mode, const int32_t w[3], const int32_t x[3], const int32_t y[3],
                              const uint8_t rgb[3][3])
{
    uint32_t *u = p->u;
    u[0] = (uint32_t)w[0];
    u[1] = (uint32_t)w[1];
    u[2] = (uint32_t)w[2];
    u[3] = (uint16_t)x[0] | (uint32_t)x[1] << 16;
    u[4] = (uint16_t)x[2] | (uint32_t)y[0] << 16;
    u[5] = (uint16_t)y[1] | (uint32_t)y[2] << 16;
    u[6] = rgb[0][0] | (uint32_t)rgb[1][0] << 8 | (uint32_t)rgb[2][0] << 16 | (uint32_t)rgb[0][1] << 24;
    u[7] = rgb[1][1] | (uint32_t)rgb[2][1] << 8 | (uint32_t)rgb[0][2] << 16 | (uint32_t)rgb[1][2] << 24;
    u[8] = rgb[2][2] | (uint32_t)mode << 8;
}

static void push_gb(e3d_t *e, geo_t *g, int layer, int mode, const float *s[3], const uint8_t rgb[3][3]);

/* a projected triangle (corners s: x, y, 1/x) with corner colours rgb into the layer */
E3D_FAST static void push_proj(e3d_t *e, geo_t *g, int layer, int mode, const float *s0, const float *s1,
                               const float *s2, const uint8_t rgb[3][3])
{
    const float *s[3] = { s0, s1, s2 };
    if ((s0[0] < 0 && s1[0] < 0 && s2[0] < 0) || (s0[1] < 0 && s1[1] < 0 && s2[1] < 0) ||
        (s0[0] > e->w && s1[0] > e->w && s2[0] > e->w) || (s0[1] > e->h && s1[1] > e->h && s2[1] > e->h))
        return;
    float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f;
    for (int i = 0; i < 3; i++)
        if (fabsf(s[i][0] - cx) > GB || fabsf(s[i][1] - cy) > GB) {
            push_gb(e, g, layer, mode, s, rgb);
            return;
        }
    prim_t *p = push(g, layer);
    if (!p)
        return;
    int32_t w[3], x[3], y[3];
    float lo = s0[1], hi = s0[1];
    for (int i = 0; i < 3; i++) {
        w[i] = (int32_t)(s[i][2] * WONE);
        x[i] = fix4(s[i][0]);
        y[i] = fix4(s[i][1]);
        lo = s[i][1] < lo ? s[i][1] : lo;
        hi = s[i][1] > hi ? s[i][1] : hi;
    }
    prim_write(p, mode, w, x, y, rgb);
    bin_prim(e, g, layer, p, row_clamp(lo - 1.f, e->h), row_clamp(hi + 2.f, e->h));
    if (layer == L_SHADOW)
        g->shadow_tris++;
    else
        g->tris_drawn++;
}

/* a triangle whose corners are all on the screen records (no clipping needed) */
E3D_FAST static void push_sv(e3d_t *e, geo_t *g, int layer, int mode, const sv_t *a, const sv_t *b, const sv_t *c,
                             const uint8_t rgb[3][3])
{
    /* the rows whose pixel centres it covers, as raster_tri takes them */
    int lo = a->y < b->y ? a->y : b->y, hi = a->y < b->y ? b->y : a->y;
    lo = c->y < lo ? c->y : lo;
    hi = c->y > hi ? c->y : hi;
    lo = (lo + 7) >> 4;
    hi = (hi + 7) >> 4;
    lo = lo < 0 ? 0 : lo;
    hi = hi > e->h ? e->h : hi;
    if (lo >= hi)
        return;
    prim_t *p = push(g, layer);
    if (!p)
        return;
    int32_t w[3] = { a->w, b->w, c->w }, x[3] = { a->x, b->x, c->x }, y[3] = { a->y, b->y, c->y };
    prim_write(p, mode, w, x, y, rgb);
    bin_prim(e, g, layer, p, lo, hi);
    if (layer == L_SHADOW)
        g->shadow_tris++;
    else
        g->tris_drawn++;
}

/* a line between two vertices on the screen records */
static void __attribute__((noinline)) push_line_sv(e3d_t *e, geo_t *g, const sv_t *a, const sv_t *b, const uint8_t ca[3],
                                  const uint8_t cb[3])
{
    int lo = a->y < b->y ? a->y : b->y, hi = a->y < b->y ? b->y : a->y;
    lo = (lo >> 4) - 1;
    hi = (hi >> 4) + 2;
    lo = lo < 0 ? 0 : lo;
    hi = hi > e->h ? e->h : hi;
    if (lo >= hi)
        return;
    prim_t *p = push(g, L_OPAQUE);
    if (!p)
        return;
    int32_t w[3] = { a->w, b->w, 0 }, x[3] = { a->x, b->x, 0 }, y[3] = { a->y, b->y, 0 };
    uint8_t rgb[3][3] = { { ca[0], ca[1], ca[2] }, { cb[0], cb[1], cb[2] }, { 0 } };
    prim_write(p, M_LINE, w, x, y, rgb);
    bin_prim(e, g, L_OPAQUE, p, lo, hi);
}

/* twice the signed screen area: > 0 when the corners turn the way of a front face */
static inline int64_t sv_area(const sv_t *a, const sv_t *b, const sv_t *c)
{
    return (int64_t)(b->x - a->x) * (c->y - a->y) - (int64_t)(c->x - a->x) * (b->y - a->y);
}

/* the clip code of a screen point (no branches) */
static inline int screen_code(const e3d_t *e, float x, float y)
{
    float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f;
    return (x < 0.f) | (x > (float)e->w) << 1 | (y < 0.f) << 2 | (y > (float)e->h) << 3 |
           ((fabsf(x - cx) > GB) | (fabsf(y - cy) > GB)) << 4;
}

/* A triangle with a corner too far off screen for 12.4: clipped to the guard
 * band in screen space, where 1/x and the colours are linear, then fanned. */
typedef struct { float x, y, w, c[3]; } gbv;

static int gb_clip(const gbv *in, int n, gbv *out, int axis, float lim, float sgn)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const gbv *a = &in[i], *b = &in[(i + 1) % n];
        float da = sgn * ((axis ? a->y : a->x) - lim), db = sgn * ((axis ? b->y : b->x) - lim);
        if (da <= 0.f)
            out[m++] = *a;
        if ((da <= 0.f) != (db <= 0.f)) {
            float t = da / (da - db);
            gbv *o = &out[m++];
            o->x = a->x + (b->x - a->x) * t;
            o->y = a->y + (b->y - a->y) * t;
            o->w = a->w + (b->w - a->w) * t;
            for (int k = 0; k < 3; k++)
                o->c[k] = a->c[k] + (b->c[k] - a->c[k]) * t;
        }
    }
    return m;
}

static void push_gb(e3d_t *e, geo_t *g, int layer, int mode, const float *s[3], const uint8_t rgb[3][3])
{
    gbv a[9], b[9];
    for (int i = 0; i < 3; i++) {
        a[i] = (gbv){ s[i][0], s[i][1], s[i][2], { rgb[i][0], rgb[i][1], rgb[i][2] } };
    }
    float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f, lim = GB - 2.f;
    int n = gb_clip(a, 3, b, 0, cx + lim, 1.f);
    n = gb_clip(b, n, a, 0, cx - lim, -1.f);
    n = gb_clip(a, n, b, 1, cy + lim, 1.f);
    n = gb_clip(b, n, a, 1, cy - lim, -1.f);
    for (int i = 1; i + 1 < n; i++) {
        const gbv *v[3] = { &a[0], &a[i], &a[i + 1] };
        float q[3][3];
        uint8_t c[3][3];
        for (int k = 0; k < 3; k++) {
            q[k][0] = v[k]->x;
            q[k][1] = v[k]->y;
            q[k][2] = v[k]->w;
            for (int j = 0; j < 3; j++) {
                float f = v[k]->c[j] + 0.5f;
                c[k][j] = (uint8_t)(f < 0.f ? 0.f : f > 255.f ? 255.f : f);
            }
        }
        push_proj(e, g, layer, mode, q[0], q[1], q[2], c);
    }
}

static void project_push(e3d_t *e, geo_t *g, int layer, int mode, const cvert *a, const cvert *b, const cvert *c)
{
    float s[3][3];
    const cvert *v[3] = { a, b, c };
    uint8_t rgb[3][3];
    for (int i = 0; i < 3; i++) {
        project_vert(e, v[i]->v, s[i]);
        for (int q = 0; q < 3; q++)
            rgb[i][q] = (uint8_t)(v[i]->c[q] + 0.5f);
    }
    push_proj(e, g, layer, mode, s[0], s[1], s[2], rgb);
}

static void lerp_cv(const cvert *a, const cvert *b, float t, cvert *o)
{
    for (int k = 0; k < 3; k++) {
        o->v[k] = a->v[k] + (b->v[k] - a->v[k]) * t;
        o->c[k] = a->c[k] + (b->c[k] - a->c[k]) * t;
    }
}

static void __attribute__((noinline)) emit_tri(e3d_t *e, geo_t *g, int layer, int mode, const cvert in[3]);

/* Adaptive 3D view-space subdivision for close/grazing textured triangles:
 * eliminates PS1-style affine texture crawling & middle-pulling on wide walls and castle walls! */
static void emit_tri_tex_subdiv(e3d_t *e, geo_t *g, int layer, int mode, const cvert in[3], int depth)
{
    float z0 = in[0].v[0], z1 = in[1].v[0], z2 = in[2].v[0];
    float zmax = z0 > z1 ? (z0 > z2 ? z0 : z2) : (z1 > z2 ? z1 : z2);
    if (zmax < NEAR)
        return;
    float zmin = z0 < z1 ? (z0 < z2 ? z0 : z2) : (z1 < z2 ? z1 : z2);
    float zmin_c = zmin < NEAR ? NEAR : zmin;
    int max_d = (zmax > zmin_c * 2.35f) ? 3 : 2;
    if (depth < max_d && zmin_c < 16.0f && zmax > zmin_c * 1.42f) {
        /* Split the edge with the largest 3D depth span (or longest 3D length) in true view space */
        float d01 = fabsf(z0 - z1), d12 = fabsf(z1 - z2), d20 = fabsf(z2 - z0);
        int ea = 0, eb = 1, ec = 2;
        if (d12 >= d01 && d12 >= d20) { ea = 1; eb = 2; ec = 0; }
        else if (d20 >= d01 && d20 >= d12) { ea = 2; eb = 0; ec = 1; }
        cvert mid;
        lerp_cv(&in[ea], &in[eb], 0.5f, &mid);
        cvert t1[3] = { in[ea], mid, in[ec] };
        cvert t2[3] = { mid, in[eb], in[ec] };
        emit_tri_tex_subdiv(e, g, layer, mode, t1, depth + 1);
        emit_tri_tex_subdiv(e, g, layer, mode, t2, depth + 1);
        return;
    }
    emit_tri(e, g, layer, mode, in);
}

/* clip against the near plane x = NEAR, then fan */
static void __attribute__((noinline)) emit_tri(e3d_t *e, geo_t *g, int layer, int mode, const cvert in[3])
{
    int inside = (in[0].v[0] >= NEAR) + (in[1].v[0] >= NEAR) + (in[2].v[0] >= NEAR);
    if (inside == 3) {
        project_push(e, g, layer, mode, &in[0], &in[1], &in[2]);
        return;
    }
    if (inside == 0)
        return;
    cvert out[4];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        const cvert *a = &in[i], *b = &in[(i + 1) % 3];
        bool ia = a->v[0] >= NEAR, ib = b->v[0] >= NEAR;
        if (ia)
            out[n++] = *a;
        if (ia != ib)
            lerp_cv(a, b, (NEAR - a->v[0]) / (b->v[0] - a->v[0]), &out[n++]);
    }
    for (int i = 1; i + 1 < n; i++)
        project_push(e, g, layer, mode, &out[0], &out[i], &out[i + 1]);
}

static void emit_line(e3d_t *e, geo_t *g, const cvert *a0, const cvert *b0)
{
    cvert a = *a0, b = *b0;
    if (a.v[0] < NEAR && b.v[0] < NEAR)
        return;
    if (a.v[0] < NEAR)
        lerp_cv(&a, &b, (NEAR - a.v[0]) / (b.v[0] - a.v[0]), &a);
    else if (b.v[0] < NEAR)
        lerp_cv(&b, &a, (NEAR - b.v[0]) / (a.v[0] - b.v[0]), &b);
    float sa[3], sb[3];
    project_vert(e, a.v, sa);
    project_vert(e, b.v, sb);
    /* clip to the screen (plus a pixel) in screen space, where 1/x and the colours are linear */
    float t0 = 0.f, t1 = 1.f, d[2] = { sb[0] - sa[0], sb[1] - sa[1] };
    float lo[2] = { -1.f, -1.f }, hi[2] = { (float)e->w + 1.f, (float)e->h + 1.f };
    for (int k = 0; k < 2; k++) {
        if (d[k] == 0.f) {
            if (sa[k] < lo[k] || sa[k] > hi[k])
                return;
            continue;
        }
        float ta = (lo[k] - sa[k]) / d[k], tb = (hi[k] - sa[k]) / d[k];
        if (ta > tb) { float t = ta; ta = tb; tb = t; }
        t0 = ta > t0 ? ta : t0;
        t1 = tb < t1 ? tb : t1;
    }
    if (t0 > t1)
        return;
    prim_t *p = push(g, L_OPAQUE);
    if (!p)
        return;
    int32_t w[3] = { 0 }, x[3] = { 0 }, y[3] = { 0 };
    uint8_t rgb[3][3] = { { 0 } };
    float ts[2] = { t0, t1 };
    for (int i = 0; i < 2; i++) {
        float t = ts[i];
        w[i] = (int32_t)((sa[2] + (sb[2] - sa[2]) * t) * WONE);
        x[i] = fix4(sa[0] + d[0] * t);
        y[i] = fix4(sa[1] + d[1] * t);
        for (int k = 0; k < 3; k++)
            rgb[i][k] = (uint8_t)(a.c[k] + (b.c[k] - a.c[k]) * t + 0.5f);
    }
    prim_write(p, M_LINE, w, x, y, rgb);
    float ya = (float)y[0] / SUB, yb = (float)y[1] / SUB;
    float l = ya < yb ? ya : yb, h = ya < yb ? yb : ya;
    bin_prim(e, g, L_OPAQUE, p, row_clamp(l - 1.f, e->h), row_clamp(h + 2.f, e->h));
}

E3D_FAST static void xform(const e3d_mat *m, const float in[3], float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = m->m[i][0] * in[0] + m->m[i][1] * in[1] + m->m[i][2] * in[2] + m->m[i][3];
}

/* normals: the cofactor matrix of the 3x3 part (inverse transpose up to scale) */
static void normal_matrix(const e3d_mat *m, float n[3][3])
{
    const float (*a)[4] = m->m;
    n[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    n[0][1] = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    n[0][2] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    n[1][0] = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    n[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    n[1][2] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    n[2][0] = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    n[2][1] = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    n[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    float det = a[0][0] * n[0][0] + a[0][1] * n[0][1] + a[0][2] * n[0][2];
    if (det < 0.f)
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                n[i][j] = -n[i][j];
}

/* Per-object scratch, per thread, in PSRAM: it is reused object after object,
 * so it lives in the cache anyway. (PIE stores reach PSRAM through the cache
 * faster than they reach internal SRAM.) */
static bool ensure_scratch(geo_t *g, int nverts, int nnorm)
{
    if (nverts <= g->nvert_cap && nnorm <= g->nnorm_cap)
        return true;
    if (nverts < g->nvert_cap)
        nverts = g->nvert_cap;
    if (nnorm < g->nnorm_cap)
        nnorm = g->nnorm_cap;
    size_t nv = (size_t)nverts, nn = (size_t)nnorm, np = (nn + 7) & ~(size_t)7;
    size_t base = (nv * (sizeof(float[3]) + 2 * sizeof(sv_t) + 2) + nn * (sizeof(float[2]) + sizeof(uint32_t)) + 15) &
                  ~(size_t)15;
    uint8_t *p = malloc(base);
    uint8_t *q = malloc(np * 12 * sizeof(int16_t));
    if (!p || !q) {
        free(p);
        free(q);
        return false;
    }
    free(g->lscratch);
    g->lscratch = q;
    g->nl = (int16_t *)q;
    g->nlb = g->nl + np * 6;
    free(g->scratch);
    g->scratch = p;
    g->vpos = (float (*)[3])p;
    g->sv = (sv_t *)(g->vpos + nv);
    g->ssv = g->sv + nv;
    g->lt = (float (*)[2])(g->ssv + nv);
    g->ltag = (uint32_t *)(g->lt + nn);
    g->clip = (uint8_t *)(g->ltag + nn);
    g->sclip = g->clip + nv;
    memset(g->ltag, 0, nn * sizeof(uint32_t));
    g->nvert_cap = nverts;
    g->nnorm_cap = nnorm;
    return true;
}

/* every vertex into view space and onto the screen, with its clip code: the
 * rows are written out so the dependent float chains overlap */
E3D_FAST static void xform_verts(const e3d_t *e, geo_t *g, const e3d_mat *vm, const float (*pos)[3], int n)
{
    const float b00 = vm->m[0][0], b01 = vm->m[0][1], b02 = vm->m[0][2], b03 = vm->m[0][3];
    const float b10 = vm->m[1][0], b11 = vm->m[1][1], b12 = vm->m[1][2], b13 = vm->m[1][3];
    const float b20 = vm->m[2][0], b21 = vm->m[2][1], b22 = vm->m[2][2], b23 = vm->m[2][3];
    const float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f, f = e->focal;
    float (*vp)[3] = g->vpos;
    sv_t *sv = g->sv;
    uint8_t *cl = g->clip;
    for (int i = 0; i < n; i++) {
        float x = pos[i][0], y = pos[i][1], z = pos[i][2];
        float v0 = b00 * x + b01 * y + b02 * z + b03;
        float v1 = b10 * x + b11 * y + b12 * z + b13;
        float v2 = b20 * x + b21 * y + b22 * z + b23;
        vp[i][0] = v0;
        vp[i][1] = v1;
        vp[i][2] = v2;
        int c = C_NEAR;
        if (v0 >= NEAR) {
            float w = 1.f / v0, k = w * f, X = cx + v2 * k, Y = cy - v1 * k;
            c = screen_code(e, X, Y);
            if (!(c & C_GB)) {
                sv[i].w = (int32_t)(w * WONE);
                sv[i].x = (int16_t)fix4(X);
                sv[i].y = (int16_t)fix4(Y);
            }
        }
        cl[i] = (uint8_t)c;
    }
}

/* is the sphere (view-space centre c, radius r) at least partly in the frustum? */
static bool sphere_visible(const e3d_t *e, const float c[3], float r)
{
    if (c[0] + r < NEAR)
        return false;
    float tx = (float)e->w * 0.5f / e->focal, ty = (float)e->h * 0.5f / e->focal;
    float kx = sqrtf(1.f + tx * tx), ky = sqrtf(1.f + ty * ty);
    if (c[2] - c[0] * tx > r * kx || -c[2] - c[0] * tx > r * kx)
        return false;
    if (c[1] - c[0] * ty > r * ky || -c[1] - c[0] * ty > r * ky)
        return false;
    return true;
}

/* Planar shadows. The light's projection onto y = shadow_y is projective,
 * so with the view and the object's matrix it is one 4x4 matrix: a shadow
 * vertex takes 4 rows and one divide. Its 4th coordinate is the vertex's
 * world y less the light's. Triangles facing the light make the silhouette;
 * their shadows are the ones that turn like front faces seen from above. */
static void shadow_matrix(const e3d_t *e, const e3d_mat *m, e3d_mat *q)
{
    const float *L = e->light.pos;
    float sy = e->par.shadow_y, d = sy - L[1];
    const e3d_mat s = { { { d, L[0], 0.f, -sy * L[0] },
                          { 0.f, sy, 0.f, -sy * L[1] },
                          { 0.f, L[2], d, -sy * L[2] },
                          { 0.f, 1.f, 0.f, -L[1] } } };
    *q = e->view;
    e3d_mul(q, &s);
    e3d_mul(q, m);
}

static inline void shadow_vert(const float (*q)[4], const float p[3], float h[4])
{
    for (int r = 0; r < 4; r++)
        h[r] = q[r][0] * p[0] + q[r][1] * p[1] + q[r][2] * p[2] + q[r][3];
}

static void __attribute__((noinline)) draw_shadow(e3d_t *e, geo_t *g, const e3d_object *o)
{
    const e3d_mesh *mesh = o->mesh;
    e3d_mat qm;
    shadow_matrix(e, &o->m, &qm);
    const float (*q)[4] = (const float (*)[4])qm.m;
    const float q00 = q[0][0], q01 = q[0][1], q02 = q[0][2], q03 = q[0][3];
    const float q10 = q[1][0], q11 = q[1][1], q12 = q[1][2], q13 = q[1][3];
    const float q20 = q[2][0], q21 = q[2][1], q22 = q[2][2], q23 = q[2][3];
    const float q30 = q[3][0], q31 = q[3][1], q32 = q[3][2], q33 = q[3][3];
    const float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f, f = e->focal;
    const float lo = e->par.shadow_y + 0.01f - e->light.pos[1];   /* the vertex above the floor... */
    const float (*pos)[3] = (const float (*)[3])mesh->pos;
    sv_t *sv = g->ssv;
    uint8_t *cl = g->sclip;
    for (int i = 0; i < mesh->nverts; i++) {
        float x = pos[i][0], y = pos[i][1], z = pos[i][2];
        float hx = q00 * x + q01 * y + q02 * z + q03;
        float hy = q10 * x + q11 * y + q12 * z + q13;
        float hz = q20 * x + q21 * y + q22 * z + q23;
        float hw = q30 * x + q31 * y + q32 * z + q33;
        int c = C_OFF;
        if (hw < -1.f && hw > lo) {                  /* ...and below the light */
            c = C_NEAR;
            if (hx <= NEAR * hw) {                   /* view x = hx / hw >= NEAR (hw < 0) */
                float iw = 1.f / hx, k = f * iw, X = cx + hz * k, Y = cy - hy * k;
                c = screen_code(e, X, Y);
                if (!(c & C_GB)) {
                    sv[i].w = (int32_t)(hw * iw * WONE);
                    sv[i].x = (int16_t)fix4(X);
                    sv[i].y = (int16_t)fix4(Y);
                }
            }
        }
        cl[i] = (uint8_t)c;
    }
    bool all = (o->flags & E3D_DOUBLE_SIDED) != 0;
    bool above = e->cam.pos[1] > e->par.shadow_y;
    const float up[3] = { e->view.m[0][1], e->view.m[1][1], e->view.m[2][1] };   /* world y in view space */
    static const uint8_t black[3][3];
    for (int t = 0; t < mesh->ntris; t++) {
        const e3d_tri *tri = &mesh->tris[t];
        int i0 = tri->v[0], i1 = tri->v[1], i2 = tri->v[2];
        int c0 = cl[i0], c1 = cl[i1], c2 = cl[i2], any = c0 | c1 | c2;
        if ((any & C_OFF) || (c0 & c1 & c2 & C_OUT))
            continue;
        if (!(any & (C_NEAR | C_GB))) {
            if (!all) {
                int64_t a = sv_area(&sv[i0], &sv[i1], &sv[i2]);
                if (above ? a <= 0 : a >= 0)
                    continue;
            }
            push_sv(e, g, L_SHADOW, M_SHADOW, &sv[i0], &sv[i1], &sv[i2], black);
            continue;
        }
        /* near the camera or far off screen: in view space, clipped */
        cvert cv[3];
        memset(cv, 0, sizeof(cv));
        for (int k = 0; k < 3; k++) {
            float h[4];
            shadow_vert(q, pos[tri->v[k]], h);
            float iw = 1.f / h[3];
            cv[k].v[0] = h[0] * iw;
            cv[k].v[1] = h[1] * iw;
            cv[k].v[2] = h[2] * iw;
        }
        if (!all) {
            const float *s0 = cv[0].v, *s1 = cv[1].v, *s2 = cv[2].v;
            float a[3] = { s0[0] - s1[0], s0[1] - s1[1], s0[2] - s1[2] };
            float b[3] = { s2[0] - s1[0], s2[1] - s1[1], s2[2] - s1[2] };
            float n[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
            if (dot3(n, up) <= 0.f)
                continue;
        }
        emit_tri(e, g, L_SHADOW, M_SHADOW, cv);
    }
}

/* Objects are recorded here (copied, so the caller may change them) and drawn
 * in e3d_end, shared between the threads. */
void e3d_draw(e3d_t *e, const e3d_object *o)
{
    if (!o->mesh || (o->flags & E3D_HIDDEN) || !e->fb)
        return;
    if (e->njobs == e->jobs_cap) {
        int cap = e->jobs_cap ? e->jobs_cap * 2 : 64;
        job_t *j = realloc(e->jobs, sizeof(*j) * (size_t)cap);
        if (!j)
            return;
        e->jobs = j;
        e->jobs_cap = cap;
    }
    job_t *j = &e->jobs[e->njobs++];
    j->o = *o;
    bool floor = (o->flags & E3D_FLOOR) != 0;
    j->shadow = e->par.shadows && e->floor_drawn && !floor && !(o->flags & E3D_NO_SHADOW) &&
                e->light.pos[1] > e->par.shadow_y;
    if (floor)
        e->floor_drawn = true;
    e->st_frame.objects++;
    e->st_frame.tris_in += o->mesh->ntris;
}

/* â”€â”€ Batched lighting â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
 * Lights all of an object's corner normals at once, in 16-bit fixed point.
 * The light and half vectors are made per vertex in float, since they need
 * 1/sqrt. Then, per normal, 8 at a time with the chip's SIMD (e3d_simd.h):
 *   - the normal goes into world space
 *   - n.L and n.H, with the highlight power by repeated squaring
 *   - the colour factors F = ambient + kd * light (Q11) and S = ks * light (Q4)
 * A corner's colour is then base * F + S, in integers.
 *
 * nl holds 6 arrays of np: L x, y, z and H x, y, z per normal on the way in,
 * F r, g, b and S r, g, b on the way out. K is the normal matrix in Q14
 * (m00 m01 m02 m10 m11 m12 m20 m21 | m22), then D r, g, b (diffuse * light
 * / 255, Q11), S r, g, b (specular * light, Q4) and the ambient (Q11). */

static inline int16_t sat16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

/* the same arithmetic in C: without SIMD, and the check of the SIMD one */
static void light_batch_c(const int16_t *qn, int16_t *nl, int np, const int16_t *K, int shin)
{
    for (int u = 0; u < np; u++) {
        int32_t n[3] = { qn[u], qn[np + u], qn[2 * np + u] }, w[3];
        for (int r = 0; r < 3; r++)
            w[r] = sat16((K[3 * r] * n[0] + K[3 * r + 1] * n[1] + K[3 * r + 2] * n[2]) >> 14);
        int32_t d = sat16((w[0] * nl[u] + w[1] * nl[np + u] + w[2] * nl[2 * np + u]) >> 14);
        int32_t s = sat16((w[0] * nl[3 * np + u] + w[1] * nl[4 * np + u] + w[2] * nl[5 * np + u]) >> 14);
        d = d < 0 ? 0 : d;
        s = d > 0 && s > 0 ? s : 0;
        int32_t p = 16384;
        for (int e = shin; e; e >>= 1, s = (s * s) >> 14)
            if (e & 1)
                p = (p * s) >> 14;
        for (int c = 0; c < 3; c++) {
            nl[c * np + u] = sat16((d * K[9 + c] + 16384 * K[15]) >> 14);
            nl[(3 + c) * np + u] = sat16((p * K[12 + c]) >> 14);
        }
    }
}


/* A SIMD lighting kernel against the C one on made-up normals: a difference
 * beyond rounding means plain C is used. */
static bool light_batch_check(void (*light_batch)(const int16_t *, int16_t *, int, const int16_t *, int))
{
    enum { N = 64 };
    int16_t *qn = malloc(sizeof(int16_t) * 3 * N), *a = malloc(sizeof(int16_t) * 6 * N), *b = malloc(sizeof(int16_t) * 6 * N);
    bool ok = false;
    if (qn && a && b) {
        uint32_t r = 12345;
        for (int set = 0; set < 3; set++)
            for (int u = 0; u < N; u++) {
                float v[3];
                for (int c = 0; c < 3; c++) {
                    r = r * 1664525u + 1013904223u;
                    v[c] = (float)(int32_t)(r >> 8 & 0xffff) / 32768.f - 1.f;
                }
                norm3(v);
                for (int c = 0; c < 3; c++) {
                    if (set == 0)
                        qn[c * N + u] = (int16_t)(v[c] * 16384.f);
                    else
                        a[((set - 1) * 3 + c) * N + u] = (int16_t)(v[c] * 16384.f);
                }
            }
        e3d_mat m;
        e3d_rotate(&m, 30, 50, 70);
        int16_t K[16] __attribute__((aligned(16)));
        for (int i = 0; i < 9; i++)
            K[i] = (int16_t)lrintf(m.m[i / 3][i % 3] * 16384.f);
        const int16_t rest[7] = { 1831, 1700, 1500, 3264, 3000, 2800, 717 };
        memcpy(K + 9, rest, sizeof(rest));
        for (int u = 1; u < N; u += 2) {   /* H near the turned normal: bright highlights */
            for (int c = 0; c < 3; c++) {
                float h = (K[3 * c] * qn[u] + K[3 * c + 1] * qn[N + u] + K[3 * c + 2] * qn[2 * N + u]) / (16384.f * 16384.f);
                a[(3 + c) * N + u] = (int16_t)(h * (16000.f - 40.f * (float)u));
                a[c * N + u] = (int16_t)(h * 16000.f);   /* and L along it, so n.L > 0 */
            }
        }
        memcpy(b, a, sizeof(int16_t) * 6 * N);
        light_batch(qn, a, N, K, 24);
        light_batch_c(qn, b, N, K, 24);
        int worst = 0;
        for (int i = 0; i < 6 * N; i++) {
            int d = a[i] - b[i];
            d = d < 0 ? -d : d;
            worst = d > worst ? d : worst;
        }
        ok = worst <= 2;
        if (!ok)
            E3D_LOG("SIMD lighting differs from C by %d, using C", worst);
    }
    free(qn); free(a); free(b);
    return ok;
}


/* the colour factors of the object's normals into g->nl (see above), and
 * with back into g->nlb for back faces too (the batch again, with the normal
 * matrix negated); false
 * when the batch does not apply and corners are lit one by one: a scale that
 * is not uniform, or a shininess that is not a whole number */
E3D_FAST static bool light_object(const e3d_t *e, geo_t *g, const e3d_mesh *mesh, const float nm[3][3], int16_t K[16],
                                  bool back)
{
    if (!mesh->qn || !mesh->nnorm || !e->shin_n)
        return false;
    float r0 = dot3(nm[0], nm[0]), r1 = dot3(nm[1], nm[1]), r2 = dot3(nm[2], nm[2]);
    float k2 = (r0 + r1 + r2) * (1.f / 3.f), tol = k2 * 0.01f;
    if (k2 <= 0.f || fabsf(r0 - k2) > tol || fabsf(r1 - k2) > tol || fabsf(r2 - k2) > tol ||
        fabsf(dot3(nm[0], nm[1])) > tol || fabsf(dot3(nm[0], nm[2])) > tol || fabsf(dot3(nm[1], nm[2])) > tol)
        return false;
    float k = 16384.f * rsqrt_fast(k2);
    for (int i = 0; i < 9; i++)
        K[i] = sat16(lrintf(nm[i / 3][i % 3] * k));
    const float lc[3] = { e->light.r, e->light.g, e->light.b };
    for (int c = 0; c < 3; c++) {
        K[9 + c] = sat16(lrintf(e->par.diffuse * (1.f / 255.f) * lc[c] * 2048.f));
        K[12 + c] = sat16(lrintf(e->par.specular * lc[c] * 16.f));
    }
    K[15] = sat16(lrintf(e->par.ambient * 2048.f));

    /* L and H per vertex, written straight into the lanes of its normals
     * (the mesh keeps them in vertex order) */
    const float *lp = e->vlight;   /* view space: the camera is at the origin */
    int nn = mesh->nnorm, np = (nn + 7) & ~7;
    int16_t *nl = g->nl;
    int pv = -1;
    int16_t lx = 0, ly = 0, lz = 0, hx = 0, hy = 0, hz = 0;
    for (int u = 0; u < nn; u++) {
        int v = mesh->nrm_vert[u];
        if (v != pv) {
            pv = v;
            const float *p = g->vpos[v];
            float L[3] = { lp[0] - p[0], lp[1] - p[1], lp[2] - p[2] };
            float V[3] = { -p[0], -p[1], -p[2] };
            /* no branches: they cost more than the arithmetic on the P4 */
            float ll = rsqrt_fast(dot3(L, L) + 1e-6f) * 16384.f, vv = rsqrt_fast(dot3(V, V) + 1e-6f) * 16384.f;
            float H[3] = { L[0] * ll + V[0] * vv, L[1] * ll + V[1] * vv, L[2] * ll + V[2] * vv };
            float hh = rsqrt_fast(dot3(H, H) + 1.f) * 16384.f;
            lx = (int16_t)(L[0] * ll); ly = (int16_t)(L[1] * ll); lz = (int16_t)(L[2] * ll);
            hx = (int16_t)(H[0] * hh); hy = (int16_t)(H[1] * hh); hz = (int16_t)(H[2] * hh);
        }
        nl[u] = lx;
        nl[np + u] = ly;
        nl[2 * np + u] = lz;
        nl[3 * np + u] = hx;
        nl[4 * np + u] = hy;
        nl[5 * np + u] = hz;
    }
    for (int u = nn; u < np; u++)
        for (int c = 0; c < 6; c++)
            nl[c * np + u] = 0;
    int16_t Kb[16] __attribute__((aligned(16)));
    if (back) {
        memcpy(g->nlb, nl, sizeof(int16_t) * 6 * (size_t)np);
        for (int i = 0; i < 16; i++)
            Kb[i] = (int16_t)(i < 9 ? -K[i] : K[i]);
    }
    const e3d_simd_t *simd = simd_for(g == &e->geo[1] ? 1 : 0);
    if (simd) {
        simd->light(mesh->qn, nl, np, K, e->shin_n);
        if (back)
            simd->light(mesh->qn, g->nlb, np, Kb, e->shin_n);
        return true;
    }
    light_batch_c(mesh->qn, nl, np, K, e->shin_n);
    if (back)
        light_batch_c(mesh->qn, g->nlb, np, Kb, e->shin_n);
    return true;
}

/* base * F + S of the batch, rounded, at most 255 (without a branch: c >= 0) */
static inline uint8_t mix8(int base, int f, int s)
{
    int c = (base * f + s * 128 + 1024) >> 11;
    return (uint8_t)(c | (255 - c) >> 31);
}

/* a corner's colour from its normal's factors f (arrays np apart) */
static inline void corner_rgb(const int16_t *f, int np, int r, int g, int b, uint8_t out[3])
{
    out[0] = mix8(r, f[0], f[3 * np]);
    out[1] = mix8(g, f[np], f[4 * np]);
    out[2] = mix8(b, f[2 * np], f[5 * np]);
}

static void draw_object(e3d_t *e, geo_t *g, const job_t *j)
{
    const e3d_object *o = &j->o;
    const e3d_mesh *mesh = o->mesh;
    bool floor = (o->flags & E3D_FLOOR) != 0;
    bool shadow = j->shadow;

    float c[3], cv[3];
    xform(&o->m, mesh->center, c);
    float sc = 0.f;
    for (int j = 0; j < 3; j++) {
        float l = o->m.m[0][j] * o->m.m[0][j] + o->m.m[1][j] * o->m.m[1][j] + o->m.m[2][j] * o->m.m[2][j];
        if (l > sc)
            sc = l;
    }
    float radius = mesh->radius * sqrtf(sc);
    xform(&e->view, c, cv);
    bool visible = sphere_visible(e, cv, radius);
    if (!visible && !shadow)
        return;
    if (!ensure_scratch(g, mesh->nverts, mesh->nnorm))
        return;

    if (shadow) {
        int64_t ts = now_us();
        draw_shadow(e, g, o);
        g->t_shadow += (int32_t)(now_us() - ts);
    }
    if (!visible)
        return;
    e3d_mat mv = e->view;
    e3d_mul(&mv, &o->m);
    int64_t tx = now_us();
    xform_verts(e, g, &mv, (const float (*)[3])mesh->pos, mesh->nverts);
    g->t_xform += (int32_t)(now_us() - tx);

    /* lit in view space (the view is a rotation, so normals turn with it) */
    float nm[3][3];
    normal_matrix(&mv, nm);
    bool two_sided = (o->flags & E3D_DOUBLE_SIDED) || floor;
    bool flat = (o->flags & E3D_FLAT) || e->quality == E3D_QUALITY_FAST;   /* fast mode: flat */
    bool unlit = (o->flags & E3D_UNLIT) != 0;
    bool wire = (o->flags & E3D_WIRE) != 0;
    int layer = floor ? L_FLOOR : L_OPAQUE;
    int mode = floor ? M_FLOOR : flat ? M_FLAT : M_GOURAUD;
    float obj_rgb[3] = { (float)((o->color >> 16) & 255), (float)((o->color >> 8) & 255), (float)(o->color & 255) };
    uint32_t tag = ++g->tag ? g->tag : ++g->tag;   /* lit-corner cache of this draw */
    int16_t K[16] __attribute__((aligned(16)));
    bool back = wire || (o->flags & E3D_DOUBLE_SIDED);   /* back faces drawn often enough to batch */
    int64_t tli = now_us();
    bool batch = !unlit && !flat && light_object(e, g, mesh, nm, K, back);
    g->t_light += (int32_t)(now_us() - tli);
    int np = (mesh->nnorm + 7) & ~7;

    const uint8_t *cl = g->clip;
    const sv_t *sv = g->sv;
    for (int t = 0; t < mesh->ntris; t++) {
        const e3d_tri *tri = &mesh->tris[t];
        int i0 = tri->v[0], i1 = tri->v[1], i2 = tri->v[2];
        int c0 = cl[i0], c1 = cl[i1], c2 = cl[i2];
        if (c0 & c1 & c2 & C_OUT)
            continue;
        /* on the screen records: integer tests, no clipping */
        bool scr = !((c0 | c1 | c2) & (C_NEAR | C_GB)), fast = scr && !wire;
        bool front;
        if (scr) {
            front = sv_area(&sv[i0], &sv[i1], &sv[i2]) > 0;
        } else {
            const float *a = g->vpos[i0], *b = g->vpos[i1], *cc = g->vpos[i2];
            float e1[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
            float e2[3] = { cc[0] - b[0], cc[1] - b[1], cc[2] - b[2] };
            float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
            front = dot3(n, b) < 0.f;
        }
        if (!front && !two_sided && !wire)
            continue;
        float sign = front ? 1.f : -1.f;

        bool is_tex = (tri->tex > 0 && tri->tex < E3D_MAX_TEXTURES && mesh->tri_uv != NULL &&
                       e->tex[tri->tex] != NULL && !wire && !floor);
        if (is_tex) {
            uint8_t sh[3] = { 255, 255, 255 };
            if (!unlit) {
                if (batch && (front || back)) {
                    /* Smooth shared-vertex Gouraud lighting already batched via PIE SIMD! */
                    const int16_t *f = front ? g->nl : g->nlb;
                    for (int k = 0; k < 3; k++) {
                        uint8_t lc[3];
                        corner_rgb(f + tri->n[k], np, 255, 255, 255, lc);
                        int lum = ((int)lc[0] + (int)lc[1] + (int)lc[2]) / 3;
                        /* Smoothly map lit luminance onto 136..255 (sf 17..32) — zero quad pops! */
                        int s = 136 + ((lum * 135) >> 8);
                        if (s < 128) s = 128;
                        if (s > 255) s = 255;
                        sh[k] = (uint8_t)s;
                    }
                } else {
                    const float *p0 = g->vpos[i0], *p1 = g->vpos[i1], *p2 = g->vpos[i2];
                    float f1[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
                    float f2[3] = { p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2] };
                    float fn[3] = { sign * (f1[1] * f2[2] - f1[2] * f2[1]), sign * (f1[2] * f2[0] - f1[0] * f2[2]),
                                    sign * (f1[0] * f2[1] - f1[1] * f2[0]) };
                    norm3(fn);
                    float mid[3] = { (p0[0] + p1[0] + p2[0]) * (1.f / 3.f), (p0[1] + p1[1] + p2[1]) * (1.f / 3.f),
                                     (p0[2] + p1[2] + p2[2]) * (1.f / 3.f) };
                    float kd, ks;
                    light_terms(e, mid, fn, &kd, &ks);
                    float lum = e->par.ambient + kd * (e->light.r + e->light.g + e->light.b) * (1.f / 3.f);
                    int s = 136 + (int)((lum - 0.36f) * 185.0f + 0.5f);
                    if (s < 128) s = 128;
                    if (s > 255) s = 255;
                    sh[0] = sh[1] = sh[2] = (uint8_t)s;
                }
            }
            if (mesh->vshade) {
                for (int k = 0; k < 3; k++) {
                    int s = ((int)sh[k] * (int)mesh->vshade[tri->v[k]]) >> 8;
                    if (s < 104) s = 104;
                    if (s > 255) s = 255;
                    sh[k] = (uint8_t)s;
                }
            }
            uint8_t tmode = (uint8_t)(0x80u | (tri->tex & 0x7Fu));
            const uint8_t *uv = mesh->tri_uv[t];
            uint8_t rgb[3][3] = {
                { uv[0], uv[1], sh[0] },
                { uv[2], uv[3], sh[1] },
                { uv[4], uv[5], sh[2] },
            };
            float tz0 = g->vpos[i0][0], tz1 = g->vpos[i1][0], tz2 = g->vpos[i2][0];
            float tzmin = tz0 < tz1 ? (tz0 < tz2 ? tz0 : tz2) : (tz1 < tz2 ? tz1 : tz2);
            float tzmax = tz0 > tz1 ? (tz0 > tz2 ? tz0 : tz2) : (tz1 > tz2 ? tz1 : tz2);
            bool need_sub = (tzmin < 16.0f && (tzmin < NEAR || tzmax > tzmin * 1.42f));
            if (fast && !need_sub) {
                push_sv(e, g, layer, tmode, &sv[i0], &sv[i1], &sv[i2], rgb);
            } else {
                cvert v[3];
                for (int k = 0; k < 3; k++) {
                    memcpy(v[k].v, g->vpos[tri->v[k]], sizeof(v[k].v));
                    v[k].c[0] = (float)rgb[k][0];
                    v[k].c[1] = (float)rgb[k][1];
                    v[k].c[2] = (float)rgb[k][2];
                }
                if (need_sub)
                    emit_tri_tex_subdiv(e, g, layer, tmode, v, 0);
                else
                    emit_tri(e, g, layer, tmode, v);
            }
            continue;
        }

        float base[3];
        if (o->color >= 0)
            memcpy(base, obj_rgb, sizeof(base));
        else {
            base[0] = tri->r;
            base[1] = tri->g;
            base[2] = tri->b;
        }
        cvert v[3];
        uint8_t rgb[3][3];
        bool batched = batch && (front || back);
        if (batched) {
            int br = (int)base[0], bg = (int)base[1], bb = (int)base[2];
            const int16_t *f = front ? g->nl : g->nlb;
            corner_rgb(f + tri->n[0], np, br, bg, bb, rgb[0]);
            corner_rgb(f + tri->n[1], np, br, bg, bb, rgb[1]);
            corner_rgb(f + tri->n[2], np, br, bg, bb, rgb[2]);
        } else if (unlit) {
            for (int k = 0; k < 3; k++)
                for (int q = 0; q < 3; q++)
                    v[k].c[q] = clampc(base[q]);
        } else if (flat) {
            const float *p0 = g->vpos[i0], *p1 = g->vpos[i1], *p2 = g->vpos[i2];
            float f1[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
            float f2[3] = { p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2] };
            float fn[3] = { sign * (f1[1] * f2[2] - f1[2] * f2[1]), sign * (f1[2] * f2[0] - f1[0] * f2[2]),
                            sign * (f1[0] * f2[1] - f1[1] * f2[0]) };
            norm3(fn);
            float mid[3] = { (p0[0] + p1[0] + p2[0]) / 3.f, (p0[1] + p1[1] + p2[1]) / 3.f, (p0[2] + p1[2] + p2[2]) / 3.f };
            float kd, ks;
            light_terms(e, mid, fn, &kd, &ks);
            lit_color(e, base, kd, ks, v[0].c);
            memcpy(v[1].c, v[0].c, sizeof(v[0].c));
            memcpy(v[2].c, v[0].c, sizeof(v[0].c));
        } else {
            for (int k = 0; k < 3; k++) {
                int u = tri->n[k];
                float kd, ks;
                if (front && g->ltag[u] == tag) {
                    kd = g->lt[u][0];
                    ks = g->lt[u][1];
                } else {
                    const float *ln = mesh->nrm[u];
                    float wn[3];
                    for (int q = 0; q < 3; q++)
                        wn[q] = sign * (nm[q][0] * ln[0] + nm[q][1] * ln[1] + nm[q][2] * ln[2]);
                    norm3(wn);
                    light_terms(e, g->vpos[mesh->nrm_vert[u]], wn, &kd, &ks);
                    if (front) {
                        g->lt[u][0] = kd;
                        g->lt[u][1] = ks;
                        g->ltag[u] = tag;
                    }
                }
                lit_color(e, base, kd, ks, v[k].c);
            }
        }
        if (!batched)
            for (int k = 0; k < 3; k++)
                for (int q = 0; q < 3; q++)
                    rgb[k][q] = (uint8_t)(v[k].c[q] + 0.5f);
        if (wire && scr) {
            /* a closed mesh has each edge twice, once each way: drawn once */
            const uint16_t *vi = tri->v;
            for (int k = 0; k < 3; k++) {
                int a = vi[k], b = vi[k == 2 ? 0 : k + 1];
                if ((mesh->open || a < b) && !(cl[a] & cl[b] & C_OUT))
                    push_line_sv(e, g, &sv[a], &sv[b], rgb[k], rgb[k == 2 ? 0 : k + 1]);
            }
            g->tris_drawn++;
            continue;
        }
        if (fast) {
            push_sv(e, g, layer, mode, &sv[i0], &sv[i1], &sv[i2], rgb);
            continue;
        }
        if (batched)
            for (int k = 0; k < 3; k++)
                for (int q = 0; q < 3; q++)
                    v[k].c[q] = rgb[k][q];
        for (int k = 0; k < 3; k++)
            memcpy(v[k].v, g->vpos[tri->v[k]], sizeof(v[k].v));
        if (wire) {
            emit_line(e, g, &v[0], &v[1]);
            emit_line(e, g, &v[1], &v[2]);
            emit_line(e, g, &v[2], &v[0]);
            g->tris_drawn++;
        } else {
            emit_tri(e, g, layer, mode, v);
        }
    }
}

/* The original's lightDisplay: a glow where the light is, hidden behind objects. */
void e3d_draw_light(e3d_t *e)
{
    float lv[3];
    xform(&e->view, e->light.pos, lv);
    if (lv[0] <= NEAR)
        return;
    float dist = sqrtf(dot3(lv, lv));
    prim_t *p = push(&e->geo[0], L_FX);
    if (!p)
        return;
    float s[3];
    project_vert(e, lv, s);
    float cx = (float)e->w * 0.5f, cy = (float)e->h * 0.5f;
    if (fabsf(s[0] - cx) > GB || fabsf(s[1] - cy) > GB)
        return;
    float r = 16000.f / dist * (float)e->w / 640.f;
    r = r < 4.f ? 4.f : r > (float)e->h ? (float)e->h : r;
    int32_t w[3] = { (int32_t)(s[2] * WONE), 0, 0 }, x[3] = { fix4(s[0]), fix4(r), 0 }, y[3] = { fix4(s[1]), 0, 0 };
    uint8_t rgb[3][3] = { { (uint8_t)clampc(e->light.r), (uint8_t)clampc(e->light.g), (uint8_t)clampc(e->light.b) } };
    prim_write(p, M_GLOW, w, x, y, rgb);
    bin_prim(e, &e->geo[0], L_FX, p, row_clamp(s[1] - r - 1.f, e->h), row_clamp(s[1] + r + 2.f, e->h));
}

bool e3d_project_world(const e3d_t *e, float wx, float wy, float wz,
                       float *out_sx, float *out_sy, float *out_depth)
{
    if (!e)
        return false;
    float pos[3] = { wx, wy, wz }, v[3], s[3];
    xform(&e->view, pos, v);
    if (v[0] <= NEAR * 0.5f)
        return false;
    project_vert(e, v, s);
    float sx_scale = (float)e->w0 / (float)e->w;
    float sy_scale = (float)e->h0 / (float)e->h;
    if (out_sx) *out_sx = s[0] * sx_scale;
    if (out_sy) *out_sy = s[1] * sy_scale;
    if (out_depth) *out_depth = v[0];
    return true;
}

void e3d_draw_billboard(e3d_t *e, float wx, float wy, float wz, float world_h,
                        const e3d_sprite *spr, bool flip_x, uint8_t flash)
{
    if (!e || !spr || !spr->pixels || spr->w == 0 || spr->h == 0)
        return;
    if (e->nbbs >= E3D_MAX_BILLBOARDS)
        return;
    float pos[3] = { wx, wy, wz }, v[3], s[3];
    xform(&e->view, pos, v);
    if (v[0] <= NEAR)
        return;
    project_vert(e, v, s);
    float sh = (world_h * e->focal) / v[0];
    if (sh < 2.f)
        return;
    float sw = sh * ((float)spr->w / (float)spr->h);
    int iw = (int)(sw + 0.5f);
    int ih = (int)(sh + 0.5f);
    if (iw < 1 || ih < 1 || iw > 2048 || ih > 2048)
        return;
    int x0 = (int)(s[0] - sw * 0.5f + 0.5f);
    int y0 = (int)(s[1] - sh + 0.5f);
    if (x0 >= e->w || x0 + iw <= 0 || y0 >= e->h || y0 + ih <= 0)
        return;
    prim_t *p = push(&e->geo[0], L_OPAQUE);
    if (!p)
        return;
    int idx = e->nbbs++;
    float zb_dist = v[0] - 0.25f;
    if (zb_dist < 0.55f) zb_dist = 0.55f;
    bb_t *bb = &e->bbs[idx];
    bb->spr = spr;
    bb->x0 = (int16_t)x0;
    bb->y0 = (int16_t)y0;
    bb->w = (int16_t)iw;
    bb->h = (int16_t)ih;
    bb->z = (int32_t)((1.0f / zb_dist) * WONE);
    bb->flip_x = flip_x ? 1 : 0;
    bb->flash = flash;
    int32_t w[3] = { idx, 0, 0 };
    int32_t x[3] = { 0, 0, 0 }, y[3] = { 0, 0, 0 };
    uint8_t rgb[3][3] = { { 0 } };
    prim_write(p, M_BILLBOARD, w, x, y, rgb);
    bin_prim(e, &e->geo[0], L_OPAQUE, p, row_clamp((float)y0, e->h), row_clamp((float)(y0 + ih), e->h));
}

/* â”€â”€ Rasteriser (into a tile) â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
 * Integer from the primitive on: 12.4 corners, 2.30 depth, 16.16 edges and
 * colours. Only the per-triangle setup is in float (one reciprocal for the
 * gradients, one divide per edge); pixels are integer. */

#define PACK_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_MAX (255 << 16)

static inline uint16_t pack565(int32_t r, int32_t g, int32_t b)
{
    return (uint16_t)(((r >> 8) & 0xF800) | ((g >> 13) & 0x07E0) | (b >> 19));
}

/* Ordered dithering (e3d_params.dither): RGB565 drops 3 bits of red and blue and 2 of
 * green, so a smooth shade falls into steps of 8 and 4. A 4x4 Bayer threshold, added in
 * 16.16 before the cut, spreads each in-between shade over neighbouring pixels. Fixed in
 * screen space, so a still picture stays still. (After Mallow's K60E work.) */
static const uint8_t k_bayer4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* t 0..15: up to 7.5 of a red or blue step of 8, 3.75 of a green step of 4; no clamp */
static inline uint16_t pack565_dn(int32_t r, int32_t g, int32_t b, int32_t t)
{
    return pack565(r + (t << 15), g + (t << 14), b + (t << 15));
}

static inline uint16_t pack565_d(int32_t r, int32_t g, int32_t b, int32_t t)
{
    r += t << 15;
    g += t << 14;
    b += t << 15;
    r = r > C_MAX ? C_MAX : r;
    g = g > C_MAX ? C_MAX : g;
    b = b > C_MAX ? C_MAX : b;
    return pack565(r, g, b);
}

/* a span's channel from c by d for n pixels stays where a dither step cannot carry it past 255 */
static inline bool span_room(int32_t c, int32_t d, int n)
{
    int32_t end = c + d * (n - 1), top = c > end ? c : end;
    return top <= C_MAX - (8 << 16);
}

static inline int32_t fx16(float v)   /* to 16.16, kept in range */
{
    return (int32_t)(v < -32000.f ? -32000.f * 65536.f : v > 32000.f ? 32000.f * 65536.f : v * 65536.f);
}

/* A span's colour channel in 16.16: the start c (float, 16.16 units) and the
 * gradient d. The gradient is used as it is when the whole span stays in
 * 0..255, the common case; else both ends are clamped and the step remade. */
static inline void span_c(float c, int32_t d, int n, int32_t *ci, int32_t *di)
{
    int32_t a = (int32_t)c, b = a + d * (n - 1);
    if ((uint32_t)a <= C_MAX && (uint32_t)b <= C_MAX) {
        *ci = a;
        *di = d;
        return;
    }
    a = c < 0.f ? 0 : c > (float)C_MAX ? C_MAX : a;
    float cb = c + (float)d * (float)(n - 1);
    b = cb < 0.f ? 0 : cb > (float)C_MAX ? C_MAX : (int32_t)cb;
    *ci = a;
    *di = n > 1 ? (b - a) / (n - 1) : 0;
}

/* the span of a row from the two edges, clipped to the tile's width */
#define ROW_SPAN()                                                         \
    if (y == ym && y != ys) {                                              \
        xb = fx16(x1 + ((float)y + 0.5f - y1) * s12);                      \
        dxb = fx16(s12);                                                   \
    }                                                                      \
    int32_t l = xa < xb ? xa : xb, r = xa < xb ? xb : xa;                  \
    int xs = (l + 0x7FFF) >> 16, xe = (r + 0x7FFF) >> 16;                  \
    if (xs < 0) xs = 0;                                                    \
    if (xe > W) xe = W

E3D_FAST static void raster_tri(const e3d_t *e, const prim_t *p, tile_t *tl)
{
    int i0 = 0, i1 = 1, i2 = 2, t;
    if (p->y[i1] < p->y[i0]) { t = i0; i0 = i1; i1 = t; }
    if (p->y[i2] < p->y[i0]) { t = i0; i0 = i2; i2 = t; }
    if (p->y[i2] < p->y[i1]) { t = i1; i1 = i2; i2 = t; }
    int Y0 = p->y[i0], Y1 = p->y[i1], Y2 = p->y[i2];
    /* rows whose pixel centre is in [y0, y2) */
    int ys = (Y0 + 7) >> 4, ye = (Y2 + 7) >> 4, ym = (Y1 + 7) >> 4;
    if (ys < tl->y0) ys = tl->y0;
    if (ye > tl->y1) ye = tl->y1;
    if (ys >= ye)
        return;
    const float k4 = 1.f / SUB;
    float x0 = p->x[i0] * k4, y0 = Y0 * k4, x1 = p->x[i1] * k4, y1 = Y1 * k4, x2 = p->x[i2] * k4, y2 = Y2 * k4;
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (!(fabsf(area) > 1e-3f))
        return;

    /* edges in 16.16 at the first row's pixel centre, stepped per row */
    float py = (float)ys + 0.5f;
    float sl = (x2 - x0) / (y2 - y0);
    float s01 = y1 > y0 ? (x1 - x0) / (y1 - y0) : 0.f;
    float s12 = y2 > y1 ? (x2 - x1) / (y2 - y1) : 0.f;
    int32_t xa = fx16(x0 + (py - y0) * sl), dxa = fx16(sl), xb, dxb;
    if (ys < ym) {
        xb = fx16(x0 + (py - y0) * s01);
        dxb = fx16(s01);
    } else {
        xb = fx16(x1 + (py - y1) * s12);
        dxb = fx16(s12);
    }
    int mode = p->mode, W = e->w;
    int row0 = (ys - tl->y0) * W;

    if (mode == M_SHADOW) {   /* edges only */
        int dark = (int)(e->par.shadow_dark * 32.f);
        for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W) {
            ROW_SPAN();
            uint16_t *fb = tl->c + row0;
            uint8_t *sb = tl->s + row0;
            for (int i = xs; i < xe; i++) {
                if (sb[i] == 1) {
                    sb[i] = 2;
                    uint16_t c = fb[i];
                    int cr = ((c >> 11) * dark) >> 5, cg = (((c >> 5) & 63) * dark) >> 5, cb = ((c & 31) * dark) >> 5;
                    fb[i] = (uint16_t)((cr << 11) | (cg << 5) | cb);
                }
            }
        }
        return;
    }

    /* the gradients; the row values are kept in float (the FPU's registers
     * are free, the integer ones are not) */
    float ia = 1.f / area;
    float ex1 = (y2 - y0) * ia, ex2 = (y1 - y0) * ia;   /* d/dx: (a1-a0)*ex1 - (a2-a0)*ex2 */
    float ey1 = (x2 - x0) * ia, ey2 = (x1 - x0) * ia;   /* d/dy: (a2-a0)*ey2 - (a1-a0)*ey1 */
#define GRADS(A, S, a0, dx, dy) \
    float a0 = (float)A[i0] * S, dx = (float)(A[i1] - A[i0]) * S * ex1 - (float)(A[i2] - A[i0]) * S * ex2, \
          dy = (float)(A[i2] - A[i0]) * S * ey2 - (float)(A[i1] - A[i0]) * S * ey1
    GRADS(p->w, 1.f, w0, dwdx, dwdy);
    int32_t dw = (int32_t)dwdx;
    float wr = w0 + dwdy * (py - y0);
    if (mode == M_FLAT) {
        uint16_t flat = PACK_RGB(p->r[i0], p->g[i0], p->b[i0]);
        for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy) {
            ROW_SPAN();
            uint16_t *fb = tl->c + row0;
            uint16_t *zb = tl->z + row0;
            int32_t w = (int32_t)(wr + dwdx * ((float)xs + 0.5f - x0));
            for (int i = xs; i < xe; i++, w += dw) {
                int32_t zi = w >> 15;
                if (zi > (int32_t)zb[i]) {
                    zb[i] = (uint16_t)zi;
                    fb[i] = flat;
                }
            }
        }
        return;
    }
    if ((mode & 0x80) != 0) {
        int tid = mode & 0x7F;
        const uint16_t *tex = (tid > 0 && tid < E3D_MAX_TEXTURES) ? e->tex[tid] : NULL;
        if (!tex)
            return;
        GRADS(p->r, 65536.f, u0, dudx, dudy);
        GRADS(p->g, 65536.f, v0, dvdx, dvdy);
        int32_t du = (int32_t)dudx, dv = (int32_t)dvdx;
        float ur = u0 + dudy * (py - y0), vr = v0 + dvdy * (py - y0);
        int sh = e->tex_shift[tid];
        int s0 = p->b[i0], s1 = p->b[i1], s2 = p->b[i2];
        int smin = s0 < s1 ? (s0 < s2 ? s0 : s2) : (s1 < s2 ? s1 : s2);
        int smax = s0 > s1 ? (s0 > s2 ? s0 : s2) : (s1 > s2 ? s1 : s2);

        if (sh == 5 && e->tex8_valid[tid]) {
            /* 8-bit indexed 32x32 + pre-shaded 64-byte COLORMAP LUT + wrap-free 5.27 UVs!
             * Zero per-pixel RGB565 spread/multiply/repack & half the texture cache footprint! */
            const uint8_t *t8 = e->tex8 + (size_t)tid * 1024u;
            uint32_t du32 = (uint32_t)du << 11, dv32 = (uint32_t)dv << 11;
            if (smin >= 248 || smax - smin <= 14) {
                int sf = (smin >= 248) ? 32 : (((s0 + s1 + s2) / 3 + 4) >> 3);
                if (sf < 12) sf = 12;
                if (sf > 32) sf = 32;
                const uint16_t *pal = e->tex_shade + ((size_t)tid * 21u + (size_t)(sf - 12)) * 32u;
                for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy, ur += dudy, vr += dvdy) {
                    ROW_SPAN();
                    int n = xe - xs;
                    if (n <= 0) continue;
                    uint16_t *fb = tl->c + row0 + xs;
                    uint16_t *zb = tl->z + row0 + xs;
                    float dx = (float)xs + 0.5f - x0;
                    int32_t w = (int32_t)(wr + dwdx * dx);
                    uint32_t tu32 = (uint32_t)(int32_t)(ur + dudx * dx) << 11;
                    uint32_t tv32 = (uint32_t)(int32_t)(vr + dvdx * dx) << 11;
                    int i = 0;
                    for (; i + 1 < n; i += 2) {
                        int32_t zi = w >> 15;
                        if (zi > (int32_t)zb[i]) {
                            zb[i] = (uint16_t)zi;
                            fb[i] = pal[t8[((tv32 >> 22) & 0x3E0u) | (tu32 >> 27)]];
                        }
                        w += dw; tu32 += du32; tv32 += dv32;
                        zi = w >> 15;
                        if (zi > (int32_t)zb[i + 1]) {
                            zb[i + 1] = (uint16_t)zi;
                            fb[i + 1] = pal[t8[((tv32 >> 22) & 0x3E0u) | (tu32 >> 27)]];
                        }
                        w += dw; tu32 += du32; tv32 += dv32;
                    }
                    if (i < n) {
                        int32_t zi = w >> 15;
                        if (zi > (int32_t)zb[i]) {
                            zb[i] = (uint16_t)zi;
                            fb[i] = pal[t8[((tv32 >> 22) & 0x3E0u) | (tu32 >> 27)]];
                        }
                    }
                }
            } else {
                const uint16_t *ptbl = e->tex_shade + (size_t)tid * (21u * 32u);
                GRADS(p->b, 65536.f, b0, dbdx, dbdy);
                int32_t db = (int32_t)dbdx;
                float br = b0 + dbdy * (py - y0);
                for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy, ur += dudy, vr += dvdy, br += dbdy) {
                    ROW_SPAN();
                    int n = xe - xs;
                    if (n <= 0) continue;
                    uint16_t *fb = tl->c + row0 + xs;
                    uint16_t *zb = tl->z + row0 + xs;
                    float dx = (float)xs + 0.5f - x0;
                    int32_t w = (int32_t)(wr + dwdx * dx);
                    uint32_t tu32 = (uint32_t)(int32_t)(ur + dudx * dx) << 11;
                    uint32_t tv32 = (uint32_t)(int32_t)(vr + dvdx * dx) << 11;
                    int32_t tb = (int32_t)(br + dbdx * dx);
                    for (int i = 0; i < n; i++, w += dw, tu32 += du32, tv32 += dv32, tb += db) {
                        int32_t zi = w >> 15;
                        if (zi > (int32_t)zb[i]) {
                            zb[i] = (uint16_t)zi;
                            int32_t s = (tb >> 19) - 12;
                            if (s < 0) s = 0;
                            else if (s > 20) s = 20;
                            fb[i] = ptbl[(s << 5) | t8[((tv32 >> 22) & 0x3E0u) | (tu32 >> 27)]];
                        }
                    }
                }
            }
            return;
        }

        int mask = (1 << sh) - 1;
        if (smin >= 248) {
            /* Full-brightness fallback for non-32x32 textures */
            for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy, ur += dudy, vr += dvdy) {
                ROW_SPAN();
                int n = xe - xs;
                if (n <= 0) continue;
                uint16_t *fb = tl->c + row0 + xs;
                uint16_t *zb = tl->z + row0 + xs;
                float dx = (float)xs + 0.5f - x0;
                int32_t w = (int32_t)(wr + dwdx * dx);
                int32_t tu = (int32_t)(ur + dudx * dx);
                int32_t tv = (int32_t)(vr + dvdx * dx);
                for (int i = 0; i < n; i++, w += dw, tu += du, tv += dv) {
                    int32_t zi = w >> 15;
                    if (zi > (int32_t)zb[i]) {
                        zb[i] = (uint16_t)zi;
                        fb[i] = tex[(((tv >> 16) & mask) << sh) | ((tu >> 16) & mask)];
                    }
                }
            }
        } else {
            GRADS(p->b, 65536.f, b0, dbdx, dbdy);
            int32_t db = (int32_t)dbdx;
            float br = b0 + dbdy * (py - y0);
            for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy, ur += dudy, vr += dvdy, br += dbdy) {
                ROW_SPAN();
                int n = xe - xs;
                if (n <= 0) continue;
                uint16_t *fb = tl->c + row0 + xs;
                uint16_t *zb = tl->z + row0 + xs;
                float dx = (float)xs + 0.5f - x0;
                int32_t w = (int32_t)(wr + dwdx * dx);
                int32_t tu = (int32_t)(ur + dudx * dx);
                int32_t tv = (int32_t)(vr + dvdx * dx);
                int32_t tb = (int32_t)(br + dbdx * dx);
                for (int i = 0; i < n; i++, w += dw, tu += du, tv += dv, tb += db) {
                    int32_t zi = w >> 15;
                    if (zi > (int32_t)zb[i]) {
                        zb[i] = (uint16_t)zi;
                        int32_t s = tb >> 19;
                        if (s < 12) s = 12;
                        else if (s > 32) s = 32;
                        uint32_t c = tex[(((tv >> 16) & mask) << sh) | ((tu >> 16) & mask)];
                        c = (c | (c << 16)) & 0x07E0F81Fu;
                        c = ((c * (uint32_t)s) >> 5) & 0x07E0F81Fu;
                        fb[i] = (uint16_t)(c | (c >> 16));
                    }
                }
            }
        }
        return;
    }
    GRADS(p->r, 65536.f, r0, drdx, drdy);
    GRADS(p->g, 65536.f, g0, dgdx, dgdy);
    GRADS(p->b, 65536.f, b0, dbdx, dbdy);
#undef GRADS
    int32_t dr = (int32_t)drdx, dg = (int32_t)dgdx, db = (int32_t)dbdx;
    float rr = r0 + drdy * (py - y0), gr = g0 + dgdy * (py - y0), br = b0 + dbdy * (py - y0);
    /* Every pixel centre a span takes is inside the triangle, so its colours lie between the
     * corners'. With the corners clear of 0 and of the top by a margin, and no gradient so steep
     * that rounding could carry a colour out, nothing needs clamping: decided once here instead
     * of three clamps on every row. (Mallow's K60E colour shortcut.) */
    int lo = 255, hi = 0;
    for (int k = 0; k < 3; k++) {
        int a = p->r[k], b = p->g[k], c = p->b[k];
        lo = a < lo ? a : lo; lo = b < lo ? b : lo; lo = c < lo ? c : lo;
        hi = a > hi ? a : hi; hi = b > hi ? b : hi; hi = c > hi ? c : hi;
    }
    const float steep = 512.f * 65536.f;
    bool dither = e->par.dither;
    bool tame = lo >= 2 && fabsf(drdx) < steep && fabsf(dgdx) < steep && fabsf(dbdx) < steep &&
                fabsf(drdy) < steep && fabsf(dgdy) < steep && fabsf(dbdy) < steep &&
                hi <= (dither ? 255 - 8 - 2 : 255 - 2);   /* a dither step up to 7.5, 2 for rounding */

    for (int y = ys; y < ye; y++, xa += dxa, xb += dxb, row0 += W, wr += dwdy, rr += drdy, gr += dgdy, br += dbdy) {
        ROW_SPAN();
        int n = xe - xs;
        if (n <= 0)
            continue;
        uint16_t *fb = tl->c + row0 + xs;
        uint16_t *zb = tl->z + row0 + xs;
        float dx = (float)xs + 0.5f - x0;
        int32_t w = (int32_t)(wr + dwdx * dx);
        int32_t cr, cg, cb, sr, sg, sb2;
        if (tame) {
            cr = (int32_t)(rr + drdx * dx);
            cg = (int32_t)(gr + dgdx * dx);
            cb = (int32_t)(br + dbdx * dx);
            sr = dr;
            sg = dg;
            sb2 = db;
        } else {
            span_c(rr + drdx * dx, dr, n, &cr, &sr);
            span_c(gr + dgdx * dx, dg, n, &cg, &sg);
            span_c(br + dbdx * dx, db, n, &cb, &sb2);
        }
        if (dither) {
            const uint8_t *bt = k_bayer4[y & 3];
            bool room = tame || (span_room(cr, sr, n) && span_room(cg, sg, n) && span_room(cb, sb2, n));
            if (mode == M_FLOOR) {   /* the floor is drawn first: no depth test */
                uint8_t *sb = tl->s + row0 + xs;
                memset(sb, 1, (size_t)n);
                if (room)
                    for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                        zb[i] = (uint16_t)(w > 0 ? (w >> 15) : 0);
                        fb[i] = pack565_dn(cr, cg, cb, bt[(xs + i) & 3]);
                    }
                else
                    for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                        zb[i] = (uint16_t)(w > 0 ? (w >> 15) : 0);
                        fb[i] = pack565_d(cr, cg, cb, bt[(xs + i) & 3]);
                    }
            } else if (room) {
                for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                    int32_t zi = w >> 15;
                    if (zi > (int32_t)zb[i]) {
                        zb[i] = (uint16_t)zi;
                        fb[i] = pack565_dn(cr, cg, cb, bt[(xs + i) & 3]);
                    }
                }
            } else {
                for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                    int32_t zi = w >> 15;
                    if (zi > (int32_t)zb[i]) {
                        zb[i] = (uint16_t)zi;
                        fb[i] = pack565_d(cr, cg, cb, bt[(xs + i) & 3]);
                    }
                }
            }
            continue;
        }
        if (mode == M_FLOOR) {
            uint8_t *sb = tl->s + row0 + xs;
            for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                zb[i] = (uint16_t)(w > 0 ? (w >> 15) : 0);
                sb[i] = 1;
                fb[i] = pack565(cr, cg, cb);
            }
        } else {
            for (int i = 0; i < n; i++, w += dw, cr += sr, cg += sg, cb += sb2) {
                int32_t zi = w >> 15;
                if (zi > (int32_t)zb[i]) {
                    zb[i] = (uint16_t)zi;
                    fb[i] = pack565(cr, cg, cb);
                }
            }
        }
    }
}
#undef ROW_SPAN

/* a line, one pixel per step along its longer axis: position, depth and
 * colours stepped in 16.16 (depth in its own units) */
static void __attribute__((noinline)) raster_line(const e3d_t *e, const prim_t *p, tile_t *tl)
{
    int dx4 = p->x[1] - p->x[0], dy4 = p->y[1] - p->y[0];
    int ax = dx4 < 0 ? -dx4 : dx4, ay = dy4 < 0 ? -dy4 : dy4;
    int steps = ((ax > ay ? ax : ay) >> 4) + 1;
    int32_t sx = (dx4 << 12) / steps, sy = (dy4 << 12) / steps, sw = (p->w[1] - p->w[0]) / steps;
    int32_t sr = ((p->r[1] - p->r[0]) << 16) / steps, sg = ((p->g[1] - p->g[0]) << 16) / steps,
            sb = ((p->b[1] - p->b[0]) << 16) / steps;
    /* only the steps whose rows are in the band (a step either side to spare) */
    int i0 = 0, i1 = steps;
    if (sy != 0) {
        int32_t ya = p->y[0] << 12;
        int ta = (int)(((int64_t)(tl->y0 << 16) - ya) / sy), tb = (int)(((int64_t)(tl->y1 << 16) - ya) / sy);
        if (ta > tb) { int q = ta; ta = tb; tb = q; }
        i0 = ta - 1 > 0 ? ta - 1 : 0;
        i1 = tb + 1 < steps ? tb + 1 : steps;
    }
    int32_t x = (p->x[0] << 12) + sx * i0, y = (p->y[0] << 12) + sy * i0, w = p->w[0] + sw * i0;
    int32_t r = (p->r[0] << 16) + 0x8000 + sr * i0, g = (p->g[0] << 16) + 0x8000 + sg * i0,
            b = (p->b[0] << 16) + 0x8000 + sb * i0;
    int W = e->w, yt0 = tl->y0, yt1 = tl->y1;
    for (int i = i0; i <= i1; i++, x += sx, y += sy, w += sw, r += sr, g += sg, b += sb) {
        int px = x >> 16, py = y >> 16;
        if ((unsigned)px >= (unsigned)W || py < yt0 || py >= yt1)
            continue;
        int at = (py - yt0) * W + px;
        int32_t zi = w >> 15;
        if (zi >= (int32_t)tl->z[at]) {
            tl->z[at] = (uint16_t)(zi > 0 ? zi : 0);
            tl->c[at] = PACK_RGB(r >> 16, g >> 16, b >> 16);
        }
    }
}

static void raster_glow(const e3d_t *e, const prim_t *p, tile_t *tl)
{
    float cx = p->x[0] * (1.f / SUB), cy = p->y[0] * (1.f / SUB), R = p->x[1] * (1.f / SUB);
    int32_t w = p->w[0];
    int y0 = (int)(cy - R), y1 = (int)(cy + R) + 1, x0 = (int)(cx - R), x1 = (int)(cx + R) + 1;
    if (y0 < tl->y0) y0 = tl->y0;
    if (y1 > tl->y1) y1 = tl->y1;
    if (x0 < 0) x0 = 0;
    if (x1 > e->w) x1 = e->w;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float ddx = (float)x + 0.5f - cx, ddy = (float)y + 0.5f - cy;
            float d = sqrtf(ddx * ddx + ddy * ddy) / R;
            int at = (y - tl->y0) * e->w + x;
            if (d >= 1.f || (w >> 15) < (int32_t)tl->z[at])
                continue;
            float k = (1.f - d) * (1.f - d);
            float hot = d < 0.25f ? (0.25f - d) * 4.f : 0.f;   /* white core */
            uint16_t *px = &tl->c[at];
            int r = (*px >> 11) << 3, g = ((*px >> 5) & 63) << 2, b = (*px & 31) << 3;
            r += (int)(p->r[0] * k + 255.f * hot);
            g += (int)(p->g[0] * k + 255.f * hot);
            b += (int)(p->b[0] * k + 255.f * hot);
            *px = PACK_RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
        }
}

E3D_FAST static void raster_billboard(const e3d_t *e, const prim_t *p, tile_t *tl)
{
    int idx = p->w[0];
    if ((unsigned)idx >= (unsigned)e->nbbs)
        return;
    const bb_t *bb = &e->bbs[idx];
    const e3d_sprite *s = bb->spr;
    int y0 = bb->y0 < tl->y0 ? tl->y0 : bb->y0;
    int y1 = bb->y0 + bb->h > tl->y1 ? tl->y1 : bb->y0 + bb->h;
    int x0 = bb->x0 < 0 ? 0 : bb->x0;
    int x1 = bb->x0 + bb->w > e->w ? e->w : bb->x0 + bb->w;
    if (x0 >= x1 || y0 >= y1)
        return;
    int32_t du = ((int32_t)s->w << 16) / bb->w;
    int32_t dv = ((int32_t)s->h << 16) / bb->h;
    int32_t v = (y0 - bb->y0) * dv + (dv >> 1);
    int32_t u_start = (x0 - bb->x0) * du + (du >> 1);
    int W = e->w;
    uint16_t bz = (uint16_t)(bb->z > 0 ? ((uint32_t)bb->z >> 15) : 0u);
    bool key = (s->flags & E3D_SPRITE_KEY) != 0;
    bool flip = bb->flip_x != 0;
    uint8_t flash = bb->flash;
    int sw = s->w, sh = s->h;

    for (int y = y0; y < y1; y++, v += dv) {
        int sv = v >> 16;
        if (sv < 0) sv = 0;
        if (sv >= sh) sv = sh - 1;
        uint16_t *dst_c = tl->c + (y - tl->y0) * W;
        uint16_t *dst_z = tl->z + (y - tl->y0) * W;
        int32_t u = u_start;

        if (s->format == E3D_SPRITE_RGB565) {
            const uint16_t *row = (const uint16_t *)s->pixels + (size_t)sv * sw;
            uint16_t kcol = s->key;
            for (int x = x0; x < x1; x++, u += du) {
                if (bz < dst_z[x])
                    continue;
                int su = u >> 16;
                if (flip) su = sw - 1 - su;
                if ((unsigned)su >= (unsigned)sw)
                    continue;
                uint16_t c = row[su];
                if (key && c == kcol)
                    continue;
                if (flash) {
                    int r = ((c >> 11) << 3) + flash; if (r > 255) r = 255;
                    int g = (((c >> 5) & 63) << 2) + flash; if (g > 255) g = 255;
                    int b = ((c & 31) << 3) + flash; if (b > 255) b = 255;
                    c = PACK_RGB(r, g, b);
                }
                dst_z[x] = bz;
                dst_c[x] = c;
            }
        } else if (s->format == E3D_SPRITE_PAL8) {
            const uint8_t *row = (const uint8_t *)s->pixels + (size_t)sv * sw;
            const uint16_t *pal = s->palette;
            uint16_t kidx = s->key;
            uint16_t ncol = s->ncolors;
            for (int x = x0; x < x1; x++, u += du) {
                if (bz < dst_z[x])
                    continue;
                int su = u >> 16;
                if (flip) su = sw - 1 - su;
                if ((unsigned)su >= (unsigned)sw)
                    continue;
                unsigned vi = row[su];
                if ((key && vi == kidx) || vi >= ncol)
                    continue;
                uint16_t c = pal[vi];
                if (flash) {
                    int r = ((c >> 11) << 3) + flash; if (r > 255) r = 255;
                    int g = (((c >> 5) & 63) << 2) + flash; if (g > 255) g = 255;
                    int b = ((c & 31) << 3) + flash; if (b > 255) b = 255;
                    c = PACK_RGB(r, g, b);
                }
                dst_z[x] = bz;
                dst_c[x] = c;
            }
        }
    }
}

/* Direct integer 16-bit Z fog table (zero float casts per pixel!) */
static void fog_table(e3d_t *e)
{
    float k = e->par.fog_density * 32.f * 32768.f; /* depth * density * 32 = k / z16 */
    if (k == e->fog_zk)
        return;
    e->fog_zk = k;
    int last_fog = 0;
    e->fog_z[0] = 0;
    for (int i = 1; i < FOG_ZN; i++) {
        float zmid = (float)(i * 16 + 8);
        float idx = k / zmid;
        uint8_t fv = idx >= 256.f ? 0 : e->fog_lut[(int)idx];
        e->fog_z[i] = fv;
        if (fv < 32) last_fog = i;
    }
    e->fog_zmax = (uint16_t)(last_fog * 16 + 15);
}

E3D_FAST static void fog_tile(const e3d_t *e, tile_t *tl, const e3d_simd_t *simd)
{
    uint16_t fog_rgb = e->par.fog_rgb565;
    uint32_t fc = (fog_rgb | ((uint32_t)fog_rgb << 16)) & 0x07E0F81Fu;
    uint32_t fpart[33];
    for (int f = 0; f <= 32; f++)
        fpart[f] = fc * (uint32_t)(32 - f);

    int n = (tl->y1 - tl->y0) * e->w;
    bool keep = e->par.fog_keep_bg;
    const uint8_t *fz = e->fog_z;
    uint16_t zmax = e->fog_zmax;
    uint16_t *cp = tl->c;
    const uint16_t *zp = tl->z;
    bool use_simd = (simd != NULL && s_simd_fog_ok);

    uint16_t fc24[24] __attribute__((aligned(16)));
    if (use_simd) {
        uint16_t fB = fog_rgb & 0x1Fu;
        uint16_t fG = (fog_rgb >> 5) & 0x3Fu;
        uint16_t fR2 = ((fog_rgb >> 11) & 0x1Fu) << 1;
        for (int k = 0; k < 8; k++) { fc24[k] = fB; fc24[8 + k] = fG; fc24[16 + k] = fR2; }
    }

    uint16_t f8[8] __attribute__((aligned(16)));
    int i = 0;
    for (; i + 8 <= n; i += 8) {
        /* Fast 8-pixel integer Z check: 32-bit all-sky quick-skip + single-compare range test! */
        bool any = false;
        if (keep) {
            const uint32_t *z32 = (const uint32_t *)(zp + i);
            if ((z32[0] | z32[1] | z32[2] | z32[3]) == 0u)
                continue;
            for (int k = 0; k < 8; k++) {
                uint16_t z = zp[i + k];
                if ((uint16_t)(z - 1u) < zmax) {
                    uint8_t fv = fz[z >> 4];
                    f8[k] = fv;
                    if (fv < 32) any = true;
                } else {
                    f8[k] = 32;
                }
            }
        } else {
            for (int k = 0; k < 8; k++) {
                uint16_t z = zp[i + k];
                if (z > zmax) {
                    f8[k] = 32;
                } else if (z > 0) {
                    uint8_t fv = fz[z >> 4];
                    f8[k] = fv;
                    if (fv < 32) any = true;
                } else {
                    f8[k] = 0;
                    any = true;
                }
            }
        }
        if (!any) continue;
        if (use_simd && !((uintptr_t)(cp + i) & 15)) {
            simd->fog_blend8(cp + i, f8, fc24);
        } else {
            for (int k = 0; k < 8; k++) {
                uint32_t f = f8[k];
                if (f >= 32) continue;
                uint32_t c = cp[i + k];
                c = (c | (c << 16)) & 0x07E0F81Fu;
                c = ((c * f + fpart[f]) >> 5) & 0x07E0F81Fu;
                cp[i + k] = (uint16_t)(c | (c >> 16));
            }
        }
    }
    for (; i < n; i++) {
        uint16_t z = zp[i];
        uint32_t f;
        if (z > zmax) continue;
        if (z > 0) {
            f = fz[z >> 4];
            if (f >= 32) continue;
        } else if (keep) {
            continue;
        } else {
            f = 0;
        }
        uint32_t c = cp[i];
        c = (c | (c << 16)) & 0x07E0F81Fu;
        c = ((c * f + fpart[f]) >> 5) & 0x07E0F81Fu;
        cp[i] = (uint16_t)(c | (c >> 16));
    }
}

static void prepare_halos(e3d_t *e)
{
    e->nhalo_scr = 0;
    if (!e->par.dark_halo)
        return;
    for (int i = 0; i < e->nhalo_req; i++) {
        const halo_req_t *rq = &e->halo_req[i];
        float p[3] = { rq->wx, rq->wy, rq->wz }, v[3], s[3];
        xform(&e->view, p, v);
        if (v[0] <= NEAR * 0.6f)
            continue;
        project_vert(e, v, s);
        float sr = (rq->world_r * e->focal) / v[0];
        if (sr < 18.f) sr = 18.f;
        if (sr > (float)e->w * 1.15f) sr = (float)e->w * 1.15f;
        if (s[0] + sr < 0.f || s[0] - sr > (float)e->w || s[1] + sr < 0.f || s[1] - sr > (float)e->h)
            continue;
        int32_t r2 = (int32_t)(sr * sr);
        if (r2 < 64) r2 = 64;
        halo_scr_t *sc = &e->halo_scr[e->nhalo_scr++];
        sc->sx = (int16_t)(s[0] + 0.5f);
        sc->sy = (int16_t)(s[1] + 0.5f);
        sc->r2 = r2;
        sc->inv_r2 = (uint32_t)((32ULL << 16) / (uint64_t)r2);
        sc->warmth = rq->warmth;
    }
}

static inline void halo_eval_pt(const halo_scr_t *const *act, int nact, int dmin,
                                int x, int y, int *out_br, int *out_warm)
{
    int br = dmin;
    int warm = 0;
    for (int k = 0; k < nact; k++) {
        const halo_scr_t *hk = act[k];
        int32_t dx = x - hk->sx;
        int32_t dy = y - hk->sy;
        int32_t d2 = dx * dx + dy * dy;
        if (d2 < hk->r2) {
            int f = 32 - (int)(((uint32_t)d2 * hk->inv_r2) >> 16);
            f = (f * 38) >> 5;
            if (f > 32) f = 32;
            if (f > br) {
                br = f;
                warm = hk->warmth;
            }
        }
    }
    *out_br = br;
    *out_warm = warm;
}

static inline void halo_apply_span(uint16_t *row, int x0, int x1, int dmin, int br, int warm)
{
    if (br >= 32 && warm == 0) return;
    if (warm > 0 && br > dmin) {
        int span = br - dmin;
        int b_br = br > 3 ? (br - ((warm * span) >> 7)) : br;
        if (b_br < dmin) b_br = dmin;
        int wr = (warm * span) >> 6;
        for (int xx = x0; xx < x1; xx++) {
            uint16_t px = row[xx];
            int r = (((px >> 11) * br) >> 5) + wr; if (r > 31) r = 31;
            int g = ((((px >> 5) & 63) * br) >> 5) + wr; if (g > 63) g = 63;
            int b = ((px & 31) * b_br) >> 5;
            row[xx] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    } else if (br < 32) {
        uint32_t ub = (uint32_t)br;
        for (int xx = x0; xx < x1; xx++) {
            uint32_t c = row[xx];
            c = (c | (c << 16)) & 0x07E0F81Fu;
            c = ((c * ub) >> 5) & 0x07E0F81Fu;
            row[xx] = (uint16_t)(c | (c >> 16));
        }
    }
}

E3D_FAST static void halo_tile(const e3d_t *e, tile_t *tl, const e3d_simd_t *simd)
{
    int W = e->w, y0 = tl->y0, y1 = tl->y1;
    int nh = e->nhalo_scr;
    int dmin = e->par.dark_min;
    if (dmin > 30) dmin = 30;
    const halo_scr_t *hs = e->halo_scr;
    bool use_dk = (simd != NULL && s_simd_darken_ok);

    /* Pre-filter halos that actually overlap this tile's vertical band [y0, y1)! */
    const halo_scr_t *act[E3D_MAX_HALOS];
    int nact = 0;
    for (int k = 0; k < nh; k++) {
        int32_t dy = 0;
        if (hs[k].sy < y0) dy = y0 - hs[k].sy;
        else if (hs[k].sy >= y1) dy = hs[k].sy - (y1 - 1);
        if (dy * dy < hs[k].r2) act[nact++] = &hs[k];
    }

    /* Fast path: no halo touches this tile -> 128-bit 8-px-wide uniform night floor! */
    if (nact == 0) {
        int n = (y1 - y0) * W;
        uint16_t *cp = tl->c;
        int i = 0;
        if (use_dk && !((uintptr_t)cp & 15)) {
            int n8 = n & ~7;
            if (n8 > 0) {
                simd->darken_u(cp, n8, dmin);
                i = n8;
            }
        }
        uint32_t ud = (uint32_t)dmin;
        for (; i < n; i++) {
            uint32_t c = cp[i];
            c = (c | (c << 16)) & 0x07E0F81Fu;
            c = ((c * ud) >> 5) & 0x07E0F81Fu;
            cp[i] = (uint16_t)(c | (c >> 16));
        }
        return;
    }

    /* 4x2 radial halo grid (4x less distance math, visually identical smooth radial falloff!)
     * + 128-bit 8-px-wide SIMD darken_v on dark non-warm regions! */
    uint16_t f8[8] __attribute__((aligned(16)));
    for (int y = y0; y < y1; y += 2) {
        uint16_t *row0 = tl->c + (y - y0) * W;
        uint16_t *row1 = (y + 1 < y1) ? (row0 + W) : NULL;
        int x = 0;
        for (; x + 8 <= W; x += 8) {
            int br0, w0, br1, w1;
            halo_eval_pt(act, nact, dmin, x + 2, y, &br0, &w0);
            halo_eval_pt(act, nact, dmin, x + 6, y, &br1, &w1);
            if (br0 >= 32 && w0 == 0 && br1 >= 32 && w1 == 0)
                continue;
            if (use_dk && w0 == 0 && w1 == 0 && !((uintptr_t)(row0 + x) & 15)) {
                f8[0] = f8[1] = f8[2] = f8[3] = (uint16_t)br0;
                f8[4] = f8[5] = f8[6] = f8[7] = (uint16_t)br1;
                simd->darken_v(row0 + x, f8, 8);
                if (row1 && !((uintptr_t)(row1 + x) & 15)) {
                    simd->darken_v(row1 + x, f8, 8);
                } else if (row1) {
                    halo_apply_span(row1, x, x + 4, dmin, br0, 0);
                    halo_apply_span(row1, x + 4, x + 8, dmin, br1, 0);
                }
            } else {
                halo_apply_span(row0, x, x + 4, dmin, br0, w0);
                halo_apply_span(row0, x + 4, x + 8, dmin, br1, w1);
                if (row1) {
                    halo_apply_span(row1, x, x + 4, dmin, br0, w0);
                    halo_apply_span(row1, x + 4, x + 8, dmin, br1, w1);
                }
            }
        }
        for (; x < W; x += 4) {
            int br, wm;
            halo_eval_pt(act, nact, dmin, x + 1, y, &br, &wm);
            int xe = (x + 4 <= W) ? (x + 4) : W;
            halo_apply_span(row0, x, xe, dmin, br, wm);
            if (row1) halo_apply_span(row1, x, xe, dmin, br, wm);
        }
    }
}


/* Block fill and copy, n bytes: with the chip's SIMD (e3d_simd.h) when both
 * ends are 16-byte aligned and n is a multiple of 64. */
static inline bool simd_ok(const e3d_simd_t *simd, const void *a, const void *b, size_t n)
{
    return simd && !(((uintptr_t)a | (uintptr_t)b) & 15) && !(n & 63);
}

E3D_FAST static void fill32(const e3d_simd_t *simd, void *dst, uint32_t v, size_t n)
{
    if (simd_ok(simd, dst, dst, n)) {
        simd->fill64(dst, v, n);
        return;
    }
    if (v == 0) {
        memset(dst, 0, n);
        return;
    }
    uint32_t *d = dst;
    for (size_t i = 0; i < n / 4; i++)
        d[i] = v;
}

E3D_FAST static void copy_block(const e3d_simd_t *simd, void *dst, const void *src, size_t n)
{
    if (simd_ok(simd, dst, src, n)) {
        simd->copy64(dst, src, n);
        return;
    }
    memcpy(dst, src, n);
}

E3D_FAST static void raster_band(e3d_t *e, tile_t *tl, int band, int tid)
{
    const e3d_simd_t *simd = simd_for(tid);
    int W = e->w, th = e->tile_h, y0 = band * th, y1 = y0 + th > e->h ? e->h : y0 + th, n = (y1 - y0) * W;
    tl->y0 = y0;
    tl->y1 = y1;
    /* Deferred Horizon Sky-Skip: when using a sky row callback without floor/shadow pre-pass,
     * defer sky gradient generation until AFTER opaque geometry so rows fully covered by terrain/buildings
     * skip 100% of sky writes! Uses tl->line in HP SRAM (zero stack, saves ~1.5-2.5ms/frame)! */
    bool defer_sky = (e->bg_fn != NULL && !e->par.shadows && tl->line != NULL);
    if (!defer_sky) {
        if (e->bg_fn) {
            for (int y = y0; y < y1; y++)
                e->bg_fn(tl->c + (y - y0) * W, y * e->h0 / e->h, W, e->bg_ctx);
        } else if (e->bg && W == e->w0 && e->h == e->h0) {
            copy_block(simd, tl->c, e->bg + y0 * W, sizeof(uint16_t) * (size_t)n);
        } else if (e->bg) {
            for (int y = y0; y < y1; y++) {   /* render scale: sample the full-size image */
                const uint16_t *src = e->bg + (y * e->h0 / e->h) * e->w0;
                uint16_t *dst = tl->c + (y - y0) * W;
                for (int x = 0; x < W; x++)
                    dst[x] = src[x * e->w0 / W];
            }
        } else {
            /* fog left out (fast mode) on a sky that would be all fog: clear to the fog colour */
            uint16_t c = e->par.fog_density > 0.f && !fog_on(e) && !e->par.fog_keep_bg ? e->par.fog_rgb565
                                                                                       : e->par.clear_rgb565;
            fill32(simd, tl->c, c * 0x10001u, sizeof(uint16_t) * (size_t)n);
        }
    }
    fill32(simd, tl->z, 0, sizeof(uint16_t) * (size_t)n);
    if (e->par.shadows)
        fill32(simd, tl->s, 0, (size_t)n);
    for (int l = 0; l < NLAYERS; l++) {
        if (defer_sky && l == L_FX) {
            uint16_t *srow = tl->line;
            for (int y = y0; y < y1; y++) {
                uint16_t *crow = tl->c + (y - y0) * W;
                const uint16_t *zrow = tl->z + (y - y0) * W;
                /* Fast 32-bit Z scan: check whether row is 0% sky (skip!), 100% sky (direct!), or mixed */
                bool has_sky = false, has_geo = false;
                int x = 0;
                for (; x + 1 < W; x += 2) {
                    uint32_t zz;
                    memcpy(&zz, &zrow[x], sizeof(zz));
                    if (zz == 0u) { has_sky = true; }
                    else if ((zz & 0xFFFFu) == 0u || (zz >> 16) == 0u) { has_sky = true; has_geo = true; break; }
                    else { has_geo = true; }
                    if (has_sky && has_geo) break;
                }
                if (!has_sky && x < W && zrow[x] == 0) has_sky = true;
                if (!has_sky) continue; /* Entire row covered by ground/buildings -> 0 sky writes! */
                if (!has_geo) {
                    e->bg_fn(crow, y * e->h0 / e->h, W, e->bg_ctx);
                } else {
                    e->bg_fn(srow, y * e->h0 / e->h, W, e->bg_ctx);
                    for (int xi = 0; xi < W; xi++) {
                        if (zrow[xi] == 0) crow[xi] = srow[xi];
                    }
                }
            }
        }
        for (int k = 0; k < e->threads; k++) {
            const bin_t *bin = &e->geo[k].bins[band * NLAYERS + l];
            const plist_t *list = &e->geo[k].list[l];
            for (int i = 0; i < bin->n; i++) {
                const prim_t *p = prim_at(list, bin->i[i]);
                if (p->mode == M_LINE)
                    raster_line(e, p, tl);
                else if (p->mode == M_GLOW)
                    raster_glow(e, p, tl);
                else if (p->mode == M_BILLBOARD)
                    raster_billboard(e, p, tl);
                else
                    raster_tri(e, p, tl);
            }
        }
    }
    if (fog_on(e))
        fog_tile(e, tl, simd);
    if (e->par.dark_halo)
        halo_tile(e, tl, simd);
    if (e->w != e->w0 || e->h != e->h0) {
        /* render scale: stretch each drawn row to the target's width, then write it to every
         * target row that shows it (with 1-cycle 128-bit esp.vzip.16 fast path at 50% scale!) */
        int W0 = e->w0, H0 = e->h0, H = e->h;
        const uint16_t *xm = e->xmap;
        bool aa = (e->aa_mode != 0);
        bool exact_2x = (!aa && W * 2 == W0 && H * 2 == H0);
        if (exact_2x) {
            bool use_vzip = (simd != NULL && s_simd_stretch_ok && !(W & 7));
            for (int y = y0; y < y1; y++) {
                int ya = y * 2;
                const uint16_t *src = tl->c + (y - y0) * W;
                uint16_t *fb0 = e->fb + ya * e->stride;
                uint16_t *fb1 = e->fb + (ya + 1) * e->stride;
                if (use_vzip && !((uintptr_t)src & 15) && !((uintptr_t)fb0 & 15)) {
                    /* Direct SRAM->FB 1-cycle 2x horizontal stretch via esp.vzip.16! */
                    simd->stretch2x(fb0, src, W);
                    if (!((uintptr_t)fb1 & 15))
                        simd->stretch2x(fb1, src, W);
                    else
                        copy_block(simd, fb1, fb0, sizeof(uint16_t) * (size_t)W0);
                } else if (!((uintptr_t)fb0 & 3)) {
                    /* Fast 32-bit packed 2x integer upscale (zero xmap lookups, 2x fewer stores!) */
                    uint32_t *d0 = (uint32_t *)fb0;
                    for (int x = 0; x < W; x++) {
                        uint32_t p = src[x];
                        d0[x] = p | (p << 16);
                    }
                    copy_block(simd, fb1, fb0, sizeof(uint16_t) * (size_t)W0);
                } else {
                    uint16_t *ln = tl->line;
                    for (int x = 0; x < W; x++) {
                        uint16_t p = src[x];
                        ln[2 * x] = p;
                        ln[2 * x + 1] = p;
                    }
                    copy_block(simd, fb0, ln, sizeof(uint16_t) * (size_t)W0);
                    copy_block(simd, fb1, ln, sizeof(uint16_t) * (size_t)W0);
                }
            }
            return;
        }
        for (int y = y0; y < y1; y++) {
            int ya = (y * H0 + H - 1) / H, yb = ((y + 1) * H0 + H - 1) / H;
            if (ya >= yb)
                continue;
            const uint16_t *src = tl->c + (y - y0) * W;
            uint16_t *ln = tl->line;
            if (!aa) {
                int x = 0;
                if (!((uintptr_t)ln & 3)) {
                    uint32_t *ln32 = (uint32_t *)ln;
                    for (; x + 4 <= W0; x += 4) {
                        uint32_t p0 = src[xm[x]],     p1 = src[xm[x + 1]];
                        uint32_t p2 = src[xm[x + 2]], p3 = src[xm[x + 3]];
                        ln32[x >> 1]       = p0 | (p1 << 16);
                        ln32[(x >> 1) + 1] = p2 | (p3 << 16);
                    }
                }
                for (; x < W0; x++)
                    ln[x] = src[xm[x]];
                for (int yy = ya; yy < yb; yy++)
                    copy_block(simd, e->fb + yy * e->stride, ln, sizeof(uint16_t) * (size_t)W0);
            } else {
                /* Fast horizontal bilinear blend on stretched columns */
                for (int x = 0; x < W0; x++) {
                    int sx = xm[x];
                    if (x > 0 && xm[x - 1] == sx && sx + 1 < W)
                        ln[x] = avg565(src[sx], src[sx + 1]);
                    else
                        ln[x] = src[sx];
                }
                copy_block(simd, e->fb + ya * e->stride, ln, sizeof(uint16_t) * (size_t)W0);
                /* Fast vertical bilinear blend on duplicated output rows */
                if (yb - ya >= 2) {
                    if (y + 1 < y1) {
                        const uint16_t *src2 = tl->c + (y + 1 - y0) * W;
                        for (int x = 0; x < W0; x++) {
                            int sx = xm[x];
                            uint16_t c2 = (x > 0 && xm[x - 1] == sx && sx + 1 < W)
                                        ? avg565(src2[sx], src2[sx + 1]) : src2[sx];
                            ln[x] = avg565(ln[x], c2);
                        }
                    }
                    for (int yy = ya + 1; yy < yb; yy++)
                        copy_block(simd, e->fb + yy * e->stride, ln, sizeof(uint16_t) * (size_t)W0);
                }
            }
        }
    } else if (e->aa_mode != 0) {
        /* 100% scale selective edge-only AA (softens jagged silhouette edges without blurring flat areas) */
        for (int y = y0; y < y1; y++) {
            const uint16_t *src = tl->c + (y - y0) * W;
            uint16_t *dst = e->fb + y * e->stride;
            dst[0] = src[0];
            for (int x = 1; x < W - 1; x++) {
                uint16_t l = src[x - 1], c = src[x], r = src[x + 1];
                int gl = (l >> 5) & 63, gc = (c >> 5) & 63, gr = (r >> 5) & 63;
                int dl = gc - gl; if (dl < 0) dl = -dl;
                int dr = gc - gr; if (dr < 0) dr = -dr;
                if (dl > 10 || dr > 10)
                    dst[x] = avg565(c, dl > dr ? l : r);
                else
                    dst[x] = c;
            }
            dst[W - 1] = src[W - 1];
        }
    } else if (e->stride == W) {
        copy_block(simd, e->fb + y0 * W, tl->c, sizeof(uint16_t) * (size_t)n);
    } else {
        for (int y = y0; y < y1; y++)
            memcpy(e->fb + y * e->stride, tl->c + (y - y0) * W, sizeof(uint16_t) * (size_t)W);
    }
}

static void raster(e3d_t *e, int tid)
{
    tile_t *tl = &e->tile[tid];
    for (;;) {   /* bands as the threads come for them: the sky's are cheap, the floor's are not */
        int b = __atomic_fetch_add(&e->next_band, 1, __ATOMIC_RELAXED);
        if (b >= e->nbands)
            break;
        raster_band(e, tl, b, tid);
    }
}

static void geo_run(e3d_t *e, int tid)
{
    geo_t *g = &e->geo[tid];
    for (;;) {
        int i = __atomic_fetch_add(&e->next_job, 1, __ATOMIC_RELAXED);
        if (i >= e->njobs)
            break;
        int64_t tw = now_us();
        draw_object(e, g, &e->jobs[i]);
        g->t_work += (int32_t)(now_us() - tw);
    }
}

/* task 0: geometry, 1: rasterising; on both cores when there are 2 threads */
static void run(e3d_t *e, int task)
{
#if E3D_PORT_THREADS
    if (e->threads == 2) {
        e->task = task;
        e3d_port_sem_give(e->go);
        if (task)
            raster(e, 0);
        else
            geo_run(e, 0);
        e3d_port_sem_take(e->done, -1);
        return;
    }
#endif
    if (task)
        raster(e, 0);
    else
        geo_run(e, 0);
}

void e3d_end(e3d_t *e)
{
    if (!e->fb)
        return;
    e->next_job = 0;
    xform(&e->view, e->light.pos, e->vlight);
    run(e, 0);
    int64_t t1 = now_us();
    e->next_band = 0;
    if (fog_on(e))
        fog_table(e);
    prepare_halos(e);
    run(e, 1);
    int64_t t2 = now_us();
    for (int k = 0; k < 2; k++) {
        const geo_t *g = &e->geo[k];
        e->st_frame.tris_drawn += g->tris_drawn;
        e->st_frame.shadow_tris += g->shadow_tris;
        e->st_frame.prim_chunks += g->pool_used;
        e->st_frame.prim_chunks_sram += g->pool_used < g->npool_sram ? g->pool_used : g->npool_sram;
        e->st_frame.t_geo_work_us += g->t_work;
        e->st_frame.t_geo_shadow_us += g->t_shadow;
        e->st_frame.t_geo_xform_us += g->t_xform;
        e->st_frame.t_geo_light_us += g->t_light;
    }
    e->st_frame.tile_bufs_psram = e->tile[0].in_psram + e->tile[1].in_psram;
    e->st_frame.t_geom_us = (int)(t1 - e->t0);
    e->st_frame.t_raster_us = (int)(t2 - t1);
    e->st = e->st_frame;
}

/* ── Text ────────────────────────────────────────────────────────────────── */

static const char font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.:-/%+";
static const uint8_t font5x7[][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E },
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F }, { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E },
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E },
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 },
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C },
    { 0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11 }, { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E },
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C },
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 },
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 },
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C },
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F },
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 },
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 },
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 },
    { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E }, { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 },
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 },
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A }, { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 },
    { 0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04 }, { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F },
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }, { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 },
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00 },
    { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 }, { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 },
};

void e3d_text(uint16_t *pixels, int stride, int w, int h, int x, int y, const char *s,
              uint16_t color, int scale)
{
    if (scale < 1)
        scale = 1;
    for (; *s; s++, x += 6 * scale) {
        char ch = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
        const char *f = strchr(font_chars, ch);
        if (!f || !ch)
            continue;
        const uint8_t *g = font5x7[f - font_chars];
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++) {
                if (!(g[r] & (0x10 >> c)))
                    continue;
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++) {
                        int px = x + c * scale + sx, py = y + r * scale + sy;
                        if (px >= 0 && py >= 0 && px < w && py < h)
                            pixels[py * stride + px] = color;
                    }
            }
    }
}
