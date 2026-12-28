/*
 * PAPP2 Native RFB 3.8 VNC Client
 * Supports: VNCAuth (DES) + None, RGB565 native, ZRLE, Tight (+JPEG), CopyRect,
 *           Raw, DesktopSize (-223), and ExtendedDesktopSize (-308) + SetDesktopSize (251)
 *           for automatic server-side resolution matching to each ESP32 display!
 */
#include "vnc_rfb.h"
#include "vnc_des.h"

#include "papp/papp.h"
#include "miniz_tinfl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static inline void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static inline void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

#define RECV_BUF_SZ     (256u * 1024u)
#define ZLIB_OUT_SZ     (4096u * 1024u)
#define ZLIB_OUT_FALLBK (1536u * 1024u)
#define TINFL_DICT_SZ   32768u

typedef struct {
    tinfl_decompressor dec;
    uint8_t            dict[TINFL_DICT_SZ];
    size_t             dict_ofs;
    bool               inited;
} rfb_zstream_t;

static const papp_if_net_t *s_net;
static papp_sock_t         *s_sock;
static papp_mutex_t        *s_tx_mu;
static papp_thread_t       *s_thread;
static volatile vnc_state_t s_state = VNC_ST_IDLE;
static volatile bool        s_stop_flag;
static vnc_cfg_t            s_cfg;

static volatile uint16_t    s_srv_w;
static volatile uint16_t    s_srv_h;
static volatile uint16_t    s_roi_x;
static volatile uint16_t    s_roi_y;
static volatile uint16_t    s_roi_w;
static volatile uint16_t    s_roi_h;
static volatile uint32_t    s_frames;
static volatile uint64_t    s_rx_bytes;
static volatile uint64_t    s_rx_wait_us;
static volatile bool        s_ext_resize;
static uint32_t             s_screen_id;
static bool                 s_auto_resized;

static uint8_t             *s_recv_buf;
static uint8_t             *s_zlib_out;
static size_t               s_zlib_out_cap;
static uint16_t            *s_tile_buf;
static rfb_zstream_t       *s_zstreams;   /* 0..3 = Tight, 4 = ZRLE */

static void post_status(const char *msg)
{
    if (s_cfg.cb.on_status) s_cfg.cb.on_status(s_cfg.cb_ctx, msg);
}

static bool sock_send_all(const void *buf, size_t len)
{
    if (!s_net || !s_sock || s_stop_flag) return false;
    const uint8_t *p = (const uint8_t *)buf;
    size_t off = 0;
    if (s_tx_mu) papp_mutex_lock(s_tx_mu);
    bool ok = true;
    while (off < len && !s_stop_flag && !papp_exit_requested()) {
        int n = s_net->send(s_sock, p + off, len - off, 3000);
        if (n <= 0) { ok = false; break; }
        off += (size_t)n;
    }
    if (s_tx_mu) papp_mutex_unlock(s_tx_mu);
    return ok;
}

static bool sock_recv_exact(void *buf, size_t len)
{
    if (!s_net || !s_sock) return false;
    uint8_t *p = (uint8_t *)buf;
    size_t off = 0;
    uint64_t t0 = papp_time_us();
    while (off < len && !s_stop_flag && !papp_exit_requested()) {
        int n = s_net->recv(s_sock, p + off, len - off, 500);
        if (n == PAPP_E_TIMEOUT) continue;
        if (n <= 0) return false;
        off += (size_t)n;
    }
    s_rx_bytes += (uint64_t)off;
    s_rx_wait_us += (papp_time_us() - t0);
    return off == len;
}

static bool sock_skip(size_t len)
{
    uint8_t tmp[256];
    while (len > 0) {
        size_t chunk = len > sizeof(tmp) ? sizeof(tmp) : len;
        if (!sock_recv_exact(tmp, chunk)) return false;
        len -= chunk;
    }
    return true;
}

/* Feed EVERY compressed byte of a Z_SYNC_FLUSH block through tinfl — NEVER stop early
 * when out_pos == out_cap, otherwise trailing Z_SYNC_FLUSH bytes stay unread and corrupt
 * every subsequent rectangle on that persistent RFB zlib stream! */
static size_t zstream_inflate_feed(rfb_zstream_t *zs, const uint8_t *in, size_t in_len,
                                   uint8_t *out, size_t out_cap, size_t out_pos)
{
    if (!zs->inited) {
        tinfl_init(&zs->dec);
        zs->dict_ofs = 0;
        zs->inited = true;
    }
    size_t in_rem = in_len;
    const uint8_t *ip = in;
    while (in_rem > 0) {
        size_t ib = in_rem;
        size_t ob = TINFL_DICT_SZ - zs->dict_ofs;
        tinfl_status st = tinfl_decompress(
            &zs->dec, ip, &ib,
            zs->dict, zs->dict + zs->dict_ofs, &ob,
            TINFL_FLAG_HAS_MORE_INPUT | TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (ob > 0 && out && out_pos < out_cap) {
            size_t cp = (out_pos + ob <= out_cap) ? ob : (out_cap - out_pos);
            memcpy(out + out_pos, zs->dict + zs->dict_ofs, cp);
            out_pos += cp;
        }
        zs->dict_ofs = (zs->dict_ofs + ob) & (TINFL_DICT_SZ - 1u);
        ip += ib;
        in_rem -= ib;
        if (st < TINFL_STATUS_DONE) break; /* error */
        if (st == TINFL_STATUS_DONE) break;
        if (ib == 0 && ob == 0) break;
    }
    return out_pos;
}

/* Stream-receive `comp_len` bytes from socket in RECV_BUF_SZ chunks and inflate ALL of them
 * into `out` (up to `out_cap`), draining any excess through tinfl so the zlib state NEVER desyncs. */
static bool zstream_recv_and_inflate(rfb_zstream_t *zs, uint32_t comp_len,
                                     uint8_t *out, size_t out_cap, size_t *out_len)
{
    size_t out_pos = 0;
    uint32_t rem = comp_len;
    while (rem > 0) {
        size_t chunk = rem > RECV_BUF_SZ ? RECV_BUF_SZ : (size_t)rem;
        if (!sock_recv_exact(s_recv_buf, chunk)) return false;
        out_pos = zstream_inflate_feed(zs, s_recv_buf, chunk, out, out_cap, out_pos);
        rem -= (uint32_t)chunk;
    }
    if (out_len) *out_len = out_pos;
    return true;
}

static void send_fb_update_req(bool incremental, uint16_t w, uint16_t h)
{
    uint16_t rx = 0, ry = 0, rw = w, rh = h;
    uint16_t cx = s_roi_x, cy = s_roi_y, cw = s_roi_w, ch = s_roi_h;
    if (cw > 0 && ch > 0 && cx < w && cy < h) {
        rx = cx;
        ry = cy;
        rw = (cx + cw <= w) ? cw : (uint16_t)(w - cx);
        rh = (cy + ch <= h) ? ch : (uint16_t)(h - cy);
    }
    uint8_t msg[10];
    msg[0] = 3; /* FramebufferUpdateRequest */
    msg[1] = incremental ? 1 : 0;
    put_be16(&msg[2], rx);
    put_be16(&msg[4], ry);
    put_be16(&msg[6], rw);
    put_be16(&msg[8], rh);
    (void)sock_send_all(msg, sizeof(msg));
}

void vnc_set_roi(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    s_roi_x = x;
    s_roi_y = y;
    s_roi_w = w;
    s_roi_h = h;
    if (s_state == VNC_ST_CONNECTED && s_srv_w && s_srv_h) {
        send_fb_update_req(false, s_srv_w, s_srv_h);
    }
}

void vnc_send_desktop_size(uint16_t w, uint16_t h)
{
    if (s_state != VNC_ST_CONNECTED || !s_ext_resize || w < 160 || h < 120) return;
    /* RFB SetDesktopSize (msg 251): 8-byte header + 16-byte screen struct */
    uint8_t msg[24];
    memset(msg, 0, sizeof(msg));
    msg[0] = 251;
    msg[1] = 0;
    put_be16(&msg[2], w);
    put_be16(&msg[4], h);
    msg[6] = 1; /* number-of-screens */
    msg[7] = 0;
    put_be32(&msg[8], s_screen_id);
    put_be16(&msg[12], 0);
    put_be16(&msg[14], 0);
    put_be16(&msg[16], w);
    put_be16(&msg[18], h);
    put_be32(&msg[20], 0);
    (void)sock_send_all(msg, sizeof(msg));
}

void vnc_send_pointer(uint16_t x, uint16_t y, uint8_t buttons)
{
    if (s_state != VNC_ST_CONNECTED) return;
    uint8_t msg[6];
    msg[0] = 5; /* PointerEvent */
    msg[1] = buttons;
    put_be16(&msg[2], x);
    put_be16(&msg[4], y);
    (void)sock_send_all(msg, sizeof(msg));
}

void vnc_send_key(uint32_t keysym, bool down)
{
    if (s_state != VNC_ST_CONNECTED || !keysym) return;
    uint8_t msg[8];
    msg[0] = 4; /* KeyEvent */
    msg[1] = down ? 1 : 0;
    msg[2] = 0;
    msg[3] = 0;
    put_be32(&msg[4], keysym);
    (void)sock_send_all(msg, sizeof(msg));
}

void vnc_request_full_refresh(void)
{
    if (s_state != VNC_ST_CONNECTED) return;
    send_fb_update_req(false, s_srv_w, s_srv_h);
}

/* ── Handshake ──────────────────────────────────────────────────────────── */

static bool do_handshake(void)
{
    char ver[13] = {0};
    if (!sock_recv_exact(ver, 12)) {
        post_status("Handshake failed (no server version).");
        return false;
    }
    int major = 3, minor = 8;
    (void)sscanf(ver, "RFB %d.%d", &major, &minor);
    const char *our_ver = (minor >= 8) ? "RFB 003.008\n" :
                          (minor == 7) ? "RFB 003.007\n" : "RFB 003.003\n";
    if (!sock_send_all(our_ver, 12)) return false;

    uint8_t chosen_sec = 0;
    if (minor >= 7) {
        uint8_t nsec = 0;
        if (!sock_recv_exact(&nsec, 1)) return false;
        if (nsec == 0) {
            uint8_t rlen_b[4];
            if (sock_recv_exact(rlen_b, 4)) (void)sock_skip(be32(rlen_b));
            post_status("Server refused connection.");
            return false;
        }
        uint8_t types[32];
        size_t to_read = nsec > sizeof(types) ? sizeof(types) : nsec;
        if (!sock_recv_exact(types, to_read)) return false;
        if (nsec > to_read && !sock_skip(nsec - to_read)) return false;

        bool has_none = false, has_vncauth = false;
        for (size_t i = 0; i < to_read; i++) {
            if (types[i] == 1) has_none = true;
            if (types[i] == 2) has_vncauth = true;
        }
        if (has_none) chosen_sec = 1;
        else if (has_vncauth) chosen_sec = 2;
        else {
            post_status("Unsupported VNC security type.");
            return false;
        }
        if (!sock_send_all(&chosen_sec, 1)) return false;
    } else {
        uint8_t sec4[4];
        if (!sock_recv_exact(sec4, 4)) return false;
        uint32_t st = be32(sec4);
        if (st == 1 || st == 2) chosen_sec = (uint8_t)st;
        else { post_status("Server security rejected."); return false; }
    }

    if (chosen_sec == 2) {
        uint8_t challenge[16];
        if (!sock_recv_exact(challenge, 16)) return false;
        vnc_des_auth(challenge, s_cfg.password);
        if (!sock_send_all(challenge, 16)) return false;
    }

    if (minor >= 8 || chosen_sec == 2) {
        uint8_t res4[4];
        if (!sock_recv_exact(res4, 4)) return false;
        if (be32(res4) != 0) {
            post_status("VNC password rejected.");
            return false;
        }
    }

    /* ClientInit: shared = 1 */
    uint8_t shared = 1;
    if (!sock_send_all(&shared, 1)) return false;

    /* ServerInit: 2+2+16+4 = 24 bytes + name */
    uint8_t sinit[24];
    if (!sock_recv_exact(sinit, 24)) return false;
    s_srv_w = be16(&sinit[0]);
    s_srv_h = be16(&sinit[2]);
    uint32_t name_len = be32(&sinit[20]);
    char srv_name[64] = "VNC";
    if (name_len > 0) {
        size_t keep = name_len < sizeof(srv_name) - 1 ? name_len : sizeof(srv_name) - 1;
        if (!sock_recv_exact(srv_name, keep)) return false;
        srv_name[keep] = '\0';
        if (name_len > keep && !sock_skip(name_len - keep)) return false;
    }

    /* SetPixelFormat: 16-bit RGB565 little-endian */
    uint8_t spf[20];
    memset(spf, 0, sizeof(spf));
    spf[0] = 0;  /* SetPixelFormat */
    spf[4] = 16; /* bits-per-pixel */
    spf[5] = 16; /* depth */
    spf[6] = 0;  /* little-endian */
    spf[7] = 1;  /* true-colour */
    put_be16(&spf[8], 31);  /* red-max */
    put_be16(&spf[10], 63); /* green-max */
    put_be16(&spf[12], 31); /* blue-max */
    spf[14] = 11;           /* red-shift */
    spf[15] = 5;            /* green-shift */
    spf[16] = 0;            /* blue-shift */
    if (!sock_send_all(spf, sizeof(spf))) return false;

    /* SetEncodings */
    int32_t encs[10];
    int nenc = 0;
    if (s_cfg.enc_pref == VNC_PREF_ZRLE) {
        encs[nenc++] = RFB_ENC_ZRLE;
        encs[nenc++] = RFB_ENC_COPYRECT;
        encs[nenc++] = RFB_ENC_RAW;
    } else if (s_cfg.enc_pref == VNC_PREF_TIGHT) {
        int q = s_cfg.jpeg_quality <= 9 ? s_cfg.jpeg_quality : 5;
        int c = (s_cfg.comp_level >= 1 && s_cfg.comp_level <= 9) ? s_cfg.comp_level : 5;
        encs[nenc++] = RFB_ENC_TIGHT;
        encs[nenc++] = RFB_ENC_COPYRECT;
        encs[nenc++] = RFB_ENC_ZRLE;
        encs[nenc++] = RFB_ENC_RAW;
        encs[nenc++] = -32 + q;  /* JPEG quality level */
        encs[nenc++] = -256 + c; /* Tight compression level */
    } else {
        encs[nenc++] = RFB_ENC_COPYRECT;
        encs[nenc++] = RFB_ENC_RAW;
    }
    encs[nenc++] = RFB_ENC_EXT_DESK_SIZE;
    encs[nenc++] = RFB_ENC_DESKTOP_SIZE;

    uint8_t emsg[4 + 10 * 4];
    emsg[0] = 2; /* SetEncodings */
    emsg[1] = 0;
    put_be16(&emsg[2], (uint16_t)nenc);
    for (int i = 0; i < nenc; i++)
        put_be32(&emsg[4 + i * 4], (uint32_t)encs[i]);
    if (!sock_send_all(emsg, (size_t)(4 + nenc * 4))) return false;

    if (s_cfg.cb.on_resize) s_cfg.cb.on_resize(s_cfg.cb_ctx, s_srv_w, s_srv_h);

    char msg[112];
    snprintf(msg, sizeof(msg), "Connected: %s (%ux%u)", srv_name, s_srv_w, s_srv_h);
    post_status(msg);
    return true;
}

/* ── Rectangle Decoders ─────────────────────────────────────────────────── */

static bool decode_raw(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    size_t row_bytes = (size_t)w * 2u;
    size_t max_rows = RECV_BUF_SZ / (row_bytes ? row_bytes : 2u);
    if (max_rows == 0) max_rows = 1;
    uint16_t done = 0;
    while (done < h) {
        uint16_t chunk_h = (uint16_t)((h - done > max_rows) ? max_rows : (h - done));
        if (!sock_recv_exact(s_recv_buf, row_bytes * chunk_h)) return false;
        if (s_cfg.cb.on_pixels)
            s_cfg.cb.on_pixels(s_cfg.cb_ctx, x, (uint16_t)(y + done), w, chunk_h,
                               (const uint16_t *)s_recv_buf);
        done = (uint16_t)(done + chunk_h);
    }
    return true;
}

static bool decode_copyrect(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint8_t b[4];
    if (!sock_recv_exact(b, 4)) return false;
    uint16_t sx = be16(&b[0]);
    uint16_t sy = be16(&b[2]);
    if (s_cfg.cb.on_copyrect) s_cfg.cb.on_copyrect(s_cfg.cb_ctx, x, y, w, h, sx, sy);
    return true;
}

static bool read_compact_len(uint32_t *out)
{
    uint8_t b = 0;
    if (!sock_recv_exact(&b, 1)) return false;
    uint32_t len = b & 0x7Fu;
    if (b & 0x80u) {
        if (!sock_recv_exact(&b, 1)) return false;
        len |= (uint32_t)(b & 0x7Fu) << 7;
        if (b & 0x80u) {
            if (!sock_recv_exact(&b, 1)) return false;
            len |= (uint32_t)b << 14;
        }
    }
    *out = len;
    return true;
}

static bool decode_tight(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint8_t ctl = 0;
    if (!sock_recv_exact(&ctl, 1)) return false;
    for (int i = 0; i < 4; i++) {
        if ((ctl & (1u << i)) && s_zstreams[i].inited) {
            tinfl_init(&s_zstreams[i].dec);
            s_zstreams[i].dict_ofs = 0;
        }
    }
    uint8_t sub = ctl >> 4;
    if (sub == 0x08) {
        /* Fill: 2 bytes RGB565 */
        uint8_t c[2];
        if (!sock_recv_exact(c, 2)) return false;
        uint16_t px = (uint16_t)(c[0] | ((uint16_t)c[1] << 8));
        if (s_cfg.cb.on_fill) s_cfg.cb.on_fill(s_cfg.cb_ctx, x, y, w, h, px);
        return true;
    }
    if (sub == 0x09) {
        /* JPEG */
        uint32_t jlen = 0;
        if (!read_compact_len(&jlen)) return false;
        if (jlen > RECV_BUF_SZ) return sock_skip(jlen);
        if (!sock_recv_exact(s_recv_buf, jlen)) return false;
        if (s_cfg.cb.on_jpeg) s_cfg.cb.on_jpeg(s_cfg.cb_ctx, x, y, w, h, s_recv_buf, jlen);
        return true;
    }

    /* Basic Tight */
    int sid = sub & 0x03;
    bool has_flt = (sub & 0x04) != 0;
    int flt_id = 0;
    int ncols = 0;
    uint16_t pal[256];

    if (has_flt) {
        uint8_t fid = 0;
        if (!sock_recv_exact(&fid, 1)) return false;
        flt_id = fid;
        if (flt_id == 1) {
            uint8_t nc = 0;
            if (!sock_recv_exact(&nc, 1)) return false;
            ncols = (int)nc + 1;
            uint8_t pb[512];
            if (!sock_recv_exact(pb, (size_t)ncols * 2u)) return false;
            for (int i = 0; i < ncols; i++)
                pal[i] = (uint16_t)(pb[i * 2] | ((uint16_t)pb[i * 2 + 1] << 8));
        }
    }

    size_t row_bytes = (ncols == 2) ? (((size_t)w + 7u) / 8u)
                     : (ncols > 2)  ? (size_t)w
                                    : (size_t)w * 2u;
    size_t data_sz = row_bytes * h;
    const uint8_t *src = NULL;
    size_t src_len = 0;

    if (data_sz < 12) {
        if (!sock_recv_exact(s_recv_buf, data_sz)) return false;
        src = s_recv_buf;
        src_len = data_sz;
    } else {
        uint32_t clen = 0;
        if (!read_compact_len(&clen)) return false;
        if (!zstream_recv_and_inflate(&s_zstreams[sid], clen, s_zlib_out,
                                      data_sz <= s_zlib_out_cap ? data_sz : s_zlib_out_cap, &src_len))
            return false;
        src = s_zlib_out;
    }

    if (!s_cfg.cb.on_pixels || src_len == 0) return true;
    if (ncols == 2) {
        static uint16_t row_px[2048];
        uint16_t cw = w > 2048 ? 2048 : w;
        for (uint16_t r = 0; r < h; r++) {
            size_t rb = (size_t)r * row_bytes;
            for (uint16_t c = 0; c < cw; c++) {
                size_t bi = rb + (c >> 3);
                uint8_t bit = (bi < src_len) ? ((src[bi] >> (7 - (c & 7))) & 1u) : 0;
                row_px[c] = bit ? pal[1] : pal[0];
            }
            s_cfg.cb.on_pixels(s_cfg.cb_ctx, x, (uint16_t)(y + r), cw, 1, row_px);
        }
    } else if (ncols > 2) {
        static uint16_t row_px[2048];
        uint16_t cw = w > 2048 ? 2048 : w;
        for (uint16_t r = 0; r < h; r++) {
            size_t rb = (size_t)r * row_bytes;
            for (uint16_t c = 0; c < cw; c++) {
                uint8_t idx = (rb + c < src_len) ? src[rb + c] : 0;
                row_px[c] = (idx < ncols) ? pal[idx] : 0;
            }
            s_cfg.cb.on_pixels(s_cfg.cb_ctx, x, (uint16_t)(y + r), cw, 1, row_px);
        }
    } else if (flt_id == 0) {
        if (src_len >= (size_t)w * h * 2u) {
            s_cfg.cb.on_pixels(s_cfg.cb_ctx, x, y, w, h, (const uint16_t *)src);
        }
    } else if (flt_id == 2) {
        /* RFB Tight GradientFilter (RGB565): pred = clamp(left + top - top_left) per channel */
        if (src_len >= (size_t)w * h * 2u && w <= 2048) {
            static uint16_t prev_row[2048];
            static uint16_t cur_row[2048];
            memset(prev_row, 0, (size_t)w * sizeof(uint16_t));
            const uint16_t *in_px = (const uint16_t *)src;
            for (uint16_t r = 0; r < h; r++) {
                int lr = 0, lg = 0, lb = 0;
                int tlr = 0, tlg = 0, tlb = 0;
                for (uint16_t c = 0; c < w; c++) {
                    uint16_t tp = prev_row[c];
                    int tr = (tp >> 11) & 31, tg = (tp >> 5) & 63, tb = tp & 31;
                    int pr = lr + tr - tlr; if (pr < 0) pr = 0; else if (pr > 31) pr = 31;
                    int pg = lg + tg - tlg; if (pg < 0) pg = 0; else if (pg > 63) pg = 63;
                    int pb = lb + tb - tlb; if (pb < 0) pb = 0; else if (pb > 31) pb = 31;
                    uint16_t dp = in_px[(size_t)r * w + c];
                    int rr = (pr + ((dp >> 11) & 31)) & 31;
                    int rg = (pg + ((dp >> 5) & 63)) & 63;
                    int rb = (pb + (dp & 31)) & 31;
                    uint16_t outp = (uint16_t)((rr << 11) | (rg << 5) | rb);
                    cur_row[c] = outp;
                    tlr = tr; tlg = tg; tlb = tb;
                    lr = rr; lg = rg; lb = rb;
                }
                memcpy(prev_row, cur_row, (size_t)w * sizeof(uint16_t));
                s_cfg.cb.on_pixels(s_cfg.cb_ctx, x, (uint16_t)(y + r), w, 1, cur_row);
            }
        }
    }
    return true;
}

static inline uint16_t zrle_px(const uint8_t *d, size_t *pos)
{
    uint16_t v = (uint16_t)(d[*pos] | ((uint16_t)d[*pos + 1] << 8));
    *pos += 2;
    return v;
}

static void decode_zrle_tile(uint16_t tx, uint16_t ty, uint16_t tw, uint16_t th,
                             const uint8_t *d, size_t dlen, size_t *pos)
{
    if (*pos >= dlen) return;
    uint8_t sub = d[(*pos)++];
    bool rle = (sub & 128u) != 0;
    uint8_t pal_n = sub & 127u;
    uint32_t npix = (uint32_t)tw * th;

    uint16_t pal[128];
    if (*pos + (size_t)pal_n * 2u > dlen) { *pos = dlen; return; }
    for (int i = 0; i < pal_n; i++) pal[i] = zrle_px(d, pos);

    if (pal_n == 1) {
        if (s_cfg.cb.on_fill) s_cfg.cb.on_fill(s_cfg.cb_ctx, tx, ty, tw, th, pal[0]);
        return;
    }

    uint16_t *tile = s_tile_buf;
    if (!tile) return;
    if (!rle) {
        if (pal_n == 0) {
            if (*pos + (size_t)npix * 2u > dlen) { *pos = dlen; return; }
            for (uint32_t i = 0; i < npix; i++) tile[i] = zrle_px(d, pos);
        } else {
            uint8_t bpp = (pal_n <= 2) ? 1 : (pal_n <= 4) ? 2 : 4;
            uint8_t ppb = (uint8_t)(8u / bpp);
            size_t rb = ((size_t)tw + ppb - 1u) / ppb;
            size_t psz = rb * th;
            if (*pos + psz > dlen) { *pos = dlen; return; }
            uint8_t mask = (uint8_t)((1u << bpp) - 1u);
            for (uint16_t r = 0; r < th; r++) {
                size_t rs = *pos + (size_t)r * rb;
                for (uint16_t c = 0; c < tw; c++) {
                    uint8_t sh = (uint8_t)((ppb - 1u - (c % ppb)) * bpp);
                    uint8_t idx = (d[rs + c / ppb] >> sh) & mask;
                    tile[(uint32_t)r * tw + c] = (idx < pal_n) ? pal[idx] : 0;
                }
            }
            *pos += psz;
        }
    } else {
        uint32_t done = 0;
        if (pal_n == 0) {
            while (done < npix && *pos + 2 <= dlen) {
                uint16_t col = zrle_px(d, pos);
                uint32_t run = 1;
                uint8_t b;
                do { if (*pos >= dlen) break; b = d[(*pos)++]; run += b; } while (b == 255);
                if (done + run > npix) run = npix - done;
                for (uint32_t i = 0; i < run; i++) tile[done++] = col;
            }
        } else {
            while (done < npix && *pos < dlen) {
                uint8_t ib = d[(*pos)++];
                uint8_t idx = ib & 0x7Fu;
                uint16_t col = (idx < pal_n) ? pal[idx] : 0;
                uint32_t run = 1;
                if (ib & 128u) {
                    uint8_t b;
                    do { if (*pos >= dlen) break; b = d[(*pos)++]; run += b; } while (b == 255);
                }
                if (done + run > npix) run = npix - done;
                for (uint32_t i = 0; i < run; i++) tile[done++] = col;
            }
        }
        while (done < npix) tile[done++] = 0;
    }

    if (s_cfg.cb.on_pixels) s_cfg.cb.on_pixels(s_cfg.cb_ctx, tx, ty, tw, th, tile);
}

static bool decode_zrle(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint8_t len4[4];
    if (!sock_recv_exact(len4, 4)) return false;
    uint32_t zlen = be32(len4);
    if (zlen == 0) return true;

    size_t dlen = 0;
    if (!zstream_recv_and_inflate(&s_zstreams[4], zlen, s_zlib_out, s_zlib_out_cap, &dlen))
        return false;

    size_t pos = 0;
    for (uint16_t ty = 0; ty < h && pos < dlen; ty = (uint16_t)(ty + 64)) {
        uint16_t th = (uint16_t)((h - ty > 64) ? 64 : (h - ty));
        for (uint16_t tx = 0; tx < w && pos < dlen; tx = (uint16_t)(tx + 64)) {
            uint16_t tw = (uint16_t)((w - tx > 64) ? 64 : (w - tx));
            decode_zrle_tile((uint16_t)(x + tx), (uint16_t)(y + ty), tw, th, s_zlib_out, dlen, &pos);
        }
    }
    return true;
}

/* ── Main RX Loop ───────────────────────────────────────────────────────── */

static int vnc_rx_thread(void *arg)
{
    (void)arg;
    s_net = papp_net();
    if (!s_net) {
        post_status("Network service unavailable.");
        s_state = VNC_ST_ERROR;
        return 0;
    }

    s_state = VNC_ST_CONNECTING;
    post_status("Checking Wi-Fi...");
    if (s_net->up(10000) != PAPP_E_OK) {
        post_status("Wi-Fi not connected.");
        s_state = VNC_ST_ERROR;
        return 0;
    }

    char msg[112];
    snprintf(msg, sizeof(msg), "Connecting to %s:%u...", s_cfg.host, s_cfg.port);
    post_status(msg);

    papp_addr_t addr = {0};
    if (s_net->resolve(s_cfg.host, &addr, 5000) != PAPP_E_OK) {
        post_status("Could not resolve host.");
        s_state = VNC_ST_ERROR;
        return 0;
    }
    addr.port = s_cfg.port ? s_cfg.port : 5900;

    int err = 0;
    s_sock = s_net->socket(PAPP_SOCK_TCP, &err);
    if (!s_sock) {
        post_status("Socket creation failed.");
        s_state = VNC_ST_ERROR;
        return 0;
    }
    (void)s_net->set_opt(s_sock, PAPP_SO_NODELAY, 1);

    if (s_net->connect(s_sock, &addr, 6000) != PAPP_E_OK) {
        post_status("TCP connect failed (is VNC server running?).");
        s_net->close(s_sock);
        s_sock = NULL;
        s_state = VNC_ST_ERROR;
        return 0;
    }

    if (!do_handshake()) {
        s_net->close(s_sock);
        s_sock = NULL;
        s_state = VNC_ST_ERROR;
        return 0;
    }

    s_state = VNC_ST_CONNECTED;
    s_frames = 0;
    s_ext_resize = false;
    s_auto_resized = false;

    /* Initial full framebuffer request + 1 pre-requested incremental update!
     * Keeping 1 pre-request in flight eliminates the pull-and-wait TCP RTT stall
     * so the PC captures/encodes frame N+1 WHILE the P4 decodes frame N! */
    send_fb_update_req(false, s_srv_w, s_srv_h);
    send_fb_update_req(true, s_srv_w, s_srv_h);

    while (!s_stop_flag && !papp_exit_requested()) {
        uint8_t mtype = 0;
        if (!sock_recv_exact(&mtype, 1)) break;

        if (mtype == 0) {
            /* FramebufferUpdate */
            uint8_t hdr[3];
            if (!sock_recv_exact(hdr, 3)) break;
            uint16_t nrects = be16(&hdr[1]);
            bool got_pixels = false;
            bool need_full = false;

            /* Pre-request next incremental frame IMMEDIATELY before decoding this frame! */
            if (nrects > 0 && !s_stop_flag) send_fb_update_req(true, s_srv_w, s_srv_h);

            for (uint16_t i = 0; i < nrects && !s_stop_flag; i++) {
                uint8_t rh[12];
                if (!sock_recv_exact(rh, 12)) { s_stop_flag = true; break; }
                uint16_t rx = be16(&rh[0]);
                uint16_t ry = be16(&rh[2]);
                uint16_t rw = be16(&rh[4]);
                uint16_t rh_h = be16(&rh[6]);
                int32_t enc = (int32_t)be32(&rh[8]);

                if (enc == RFB_ENC_RAW) {
                    if (!decode_raw(rx, ry, rw, rh_h)) { s_stop_flag = true; break; }
                    got_pixels = true;
                } else if (enc == RFB_ENC_COPYRECT) {
                    if (!decode_copyrect(rx, ry, rw, rh_h)) { s_stop_flag = true; break; }
                    got_pixels = true;
                } else if (enc == RFB_ENC_TIGHT) {
                    if (!decode_tight(rx, ry, rw, rh_h)) { s_stop_flag = true; break; }
                    got_pixels = true;
                } else if (enc == RFB_ENC_ZRLE) {
                    if (!decode_zrle(rx, ry, rw, rh_h)) { s_stop_flag = true; break; }
                    got_pixels = true;
                } else if (enc == RFB_ENC_DESKTOP_SIZE) {
                    s_srv_w = rw;
                    s_srv_h = rh_h;
                    if (s_cfg.cb.on_resize) s_cfg.cb.on_resize(s_cfg.cb_ctx, rw, rh_h);
                    need_full = true;
                } else if (enc == RFB_ENC_EXT_DESK_SIZE) {
                    uint8_t eh[4];
                    if (!sock_recv_exact(eh, 4)) { s_stop_flag = true; break; }
                    uint8_t nscr = eh[0];
                    for (uint8_t sc = 0; sc < nscr; sc++) {
                        uint8_t sb[16];
                        if (!sock_recv_exact(sb, 16)) { s_stop_flag = true; break; }
                        if (sc == 0) s_screen_id = be32(&sb[0]);
                    }
                    s_ext_resize = true;
                    s_srv_w = rw;
                    s_srv_h = rh_h;
                    if (s_cfg.cb.on_resize) s_cfg.cb.on_resize(s_cfg.cb_ctx, rw, rh_h);
                    if (!s_auto_resized && s_cfg.want_w >= 160 && s_cfg.want_h >= 120 &&
                        (rw != s_cfg.want_w || rh_h != s_cfg.want_h)) {
                        s_auto_resized = true;
                        vnc_send_desktop_size(s_cfg.want_w, s_cfg.want_h);
                    }
                    /* Do NOT set need_full here: TigerVNC sends ExtendedDesktopSize
                     * in reply to every non-incremental FBU request, so requesting
                     * incremental=0 again loops forever. The server already marks
                     * the resized framebuffer dirty for the next incremental=1 FBU! */
                } else {
                    /* Unknown encoding — stop cleanly to avoid desync */
                    post_status("Unknown VNC encoding from server.");
                    s_stop_flag = true;
                    break;
                }
            }
            if (got_pixels) {
                s_frames++;
                if (s_cfg.cb.on_frame_done) s_cfg.cb.on_frame_done(s_cfg.cb_ctx);
            }
            if (!s_stop_flag && (need_full || nrects == 0)) send_fb_update_req(!need_full, s_srv_w, s_srv_h);
        } else if (mtype == 1) {
            /* SetColourMapEntries */
            uint8_t h5[5];
            if (!sock_recv_exact(h5, 5)) break;
            uint16_t nc = be16(&h5[3]);
            if (!sock_skip((size_t)nc * 6u)) break;
        } else if (mtype == 2) {
            /* Bell — ignore */
        } else if (mtype == 3) {
            /* ServerCutText */
            uint8_t h7[7];
            if (!sock_recv_exact(h7, 7)) break;
            uint32_t clen = be32(&h7[3]);
            if (!sock_skip(clen)) break;
        } else {
            break;
        }
    }

    if (s_sock) {
        s_net->close(s_sock);
        s_sock = NULL;
    }
    if (s_state == VNC_ST_CONNECTED) {
        post_status("Disconnected.");
        s_state = VNC_ST_IDLE;
    }
    return 0;
}

bool vnc_start(const vnc_cfg_t *cfg)
{
    if (!cfg || !cfg->host[0]) return false;
    vnc_stop();
    s_cfg = *cfg;
    s_stop_flag = false;
    s_state = VNC_ST_CONNECTING;

    if (!s_tx_mu) s_tx_mu = papp_mutex_create(false);
    s_recv_buf = (uint8_t *)papp_alloc(RECV_BUF_SZ, 0, 16);
    s_zlib_out = (uint8_t *)papp_alloc(ZLIB_OUT_SZ, PAPP_MEM_LARGE, 16);
    s_zlib_out_cap = s_zlib_out ? ZLIB_OUT_SZ : 0;
    if (!s_zlib_out) {
        s_zlib_out = (uint8_t *)papp_alloc(ZLIB_OUT_FALLBK, 0, 16);
        s_zlib_out_cap = s_zlib_out ? ZLIB_OUT_FALLBK : 0;
    }
    s_tile_buf = (uint16_t *)papp_alloc(64u * 64u * sizeof(uint16_t), 0, 16);
    s_zstreams = (rfb_zstream_t *)papp_alloc(sizeof(rfb_zstream_t) * 5u, 0, 16);
    if (!s_recv_buf || !s_zlib_out || !s_tile_buf || !s_zstreams) {
        vnc_stop();
        post_status("Out of PSRAM for VNC buffers.");
        s_state = VNC_ST_ERROR;
        return false;
    }
    memset(s_zstreams, 0, sizeof(rfb_zstream_t) * 5u);

    s_frames = 0;
    s_rx_bytes = 0;
    s_rx_wait_us = 0;
    papp_thread_cfg_t tc = {
        .name = "vnc_rx",
        .stack_size = 16384,
        .prio = PAPP_PRIO_HIGH,
        .core = -1,
    };
    s_thread = papp_thread_create(vnc_rx_thread, NULL, &tc);
    if (!s_thread) {
        vnc_stop();
        s_state = VNC_ST_ERROR;
        return false;
    }
    return true;
}

void vnc_stop(void)
{
    s_stop_flag = true;
    if (s_thread) {
        papp_thread_join(s_thread, 2500, NULL);
        s_thread = NULL;
    }
    if (s_sock && s_net) {
        s_net->close(s_sock);
        s_sock = NULL;
    }
    papp_free(s_recv_buf); s_recv_buf = NULL;
    papp_free(s_zlib_out); s_zlib_out = NULL;
    papp_free(s_tile_buf); s_tile_buf = NULL;
    papp_free(s_zstreams); s_zstreams = NULL;
    if (s_tx_mu) { papp_mutex_destroy(s_tx_mu); s_tx_mu = NULL; }
    s_state = VNC_ST_IDLE;
    s_ext_resize = false;
}

vnc_state_t vnc_state(void)          { return s_state; }
uint16_t    vnc_server_w(void)       { return s_srv_w; }
uint16_t    vnc_server_h(void)       { return s_srv_h; }
uint32_t    vnc_frames(void)         { return s_frames; }
uint64_t    vnc_rx_bytes(void)       { return s_rx_bytes; }
uint64_t    vnc_rx_wait_us(void)     { return s_rx_wait_us; }
bool        vnc_supports_resize(void){ return s_ext_resize; }
