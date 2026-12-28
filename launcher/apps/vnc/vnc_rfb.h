#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* RFB 3.8 client constants */
#define RFB_ENC_RAW             0
#define RFB_ENC_COPYRECT        1
#define RFB_ENC_TIGHT           7
#define RFB_ENC_ZRLE            16
#define RFB_ENC_DESKTOP_SIZE    (-223)
#define RFB_ENC_EXT_DESK_SIZE   (-308)

typedef enum {
    VNC_ST_IDLE = 0,
    VNC_ST_CONNECTING,
    VNC_ST_CONNECTED,
    VNC_ST_ERROR,
} vnc_state_t;

typedef enum {
    VNC_PREF_ZRLE = 0,   /* Crisp UI + low bandwidth (default for Pi desktop) */
    VNC_PREF_TIGHT = 1,  /* Tight zlib + JPEG (photos/video) */
    VNC_PREF_RAW = 2,    /* Uncompressed debug fallback */
} vnc_enc_pref_t;

typedef struct {
    void (*on_pixels)(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                      const uint16_t *rgb565);
    void (*on_fill)(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    uint16_t rgb565);
    void (*on_copyrect)(void *ctx, uint16_t dst_x, uint16_t dst_y,
                        uint16_t w, uint16_t h, uint16_t src_x, uint16_t src_y);
    void (*on_jpeg)(void *ctx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                    const uint8_t *jpg, size_t len);
    void (*on_resize)(void *ctx, uint16_t w, uint16_t h);
    void (*on_frame_done)(void *ctx);
    void (*on_status)(void *ctx, const char *msg);
} vnc_callbacks_t;

typedef struct {
    char            host[64];
    uint16_t        port;
    char            password[64];
    vnc_enc_pref_t  enc_pref;
    uint8_t         jpeg_quality;   /* 0..9 */
    uint8_t         comp_level;     /* 1..9 */
    uint16_t        want_w;         /* 0 = keep server size; else send SetDesktopSize */
    uint16_t        want_h;
    vnc_callbacks_t cb;
    void           *cb_ctx;
} vnc_cfg_t;

bool        vnc_start(const vnc_cfg_t *cfg);
void        vnc_stop(void);
vnc_state_t vnc_state(void);
uint16_t    vnc_server_w(void);
uint16_t    vnc_server_h(void);
uint32_t    vnc_frames(void);
uint64_t    vnc_rx_bytes(void);
uint64_t    vnc_rx_wait_us(void);
bool        vnc_supports_resize(void);

void        vnc_send_pointer(uint16_t x, uint16_t y, uint8_t buttons);
void        vnc_send_key(uint32_t keysym, bool down);
void        vnc_send_desktop_size(uint16_t w, uint16_t h);
void        vnc_set_roi(uint16_t x, uint16_t y, uint16_t w, uint16_t h);
void        vnc_request_full_refresh(void);
