/*
 * elv_bridge.cpp — Native emresurucu/ELV1 Decoder Bridge for ESP32-P4 / ESP32-S31 PAPP2
 * Zero heap allocations per frame, zero float, zero libc in decode loop.
 * Places elv::Work in internal SRAM (PAPP_MEM_FAST) for maximum speed and allocates
 * only 2 ping-pong PSRAM frame slots (IPPP live mode).
 */
#define ELV_MAXW 1280
#include "elv_dec.h"
#include "elv_bridge.h"

#include <string.h>
#include "papp/papp.h"

static elv::Work   *s_work = nullptr;
static uint8_t     *s_slots[2] = {nullptr, nullptr};
static elv::Decoder s_dec;
static int          s_w = 0;
static int          s_h = 0;

extern "C" void elv_live_free(void)
{
    for (int i = 0; i < 2; i++) {
        if (s_slots[i]) {
            papp_free(s_slots[i]);
            s_slots[i] = nullptr;
        }
    }
    if (s_work) {
        papp_free(s_work);
        s_work = nullptr;
    }
    s_w = 0;
    s_h = 0;
}

extern "C" bool elv_live_init(int w, int h)
{
    if (w <= 0 || h <= 0 || (w & 15) != 0 || (h & 15) != 0 || w > elv::MAXW || h > elv::MAX_SIDE) {
        return false;
    }
    if (s_work && s_slots[0] && s_slots[1] && s_w == w && s_h == h) {
        return true;
    }

    elv_live_free();

    /* Allocate elv::Work in internal SRAM (PAPP_MEM_FAST) for hot-loop speed, PSRAM fallback if tight */
    s_work = (elv::Work *)papp_alloc(sizeof(elv::Work), PAPP_MEM_FAST, 64);
    if (!s_work) {
        s_work = (elv::Work *)papp_alloc(sizeof(elv::Work), PAPP_MEM_LARGE, 64);
    }
    if (!s_work) {
        papp_log("elv_bridge: Work alloc (%u B) failed", (unsigned)sizeof(elv::Work));
        return false;
    }
    memset(s_work, 0, sizeof(elv::Work));

    /* 2 ping-pong PSRAM slots for IPPP live mode */
    size_t sb = (size_t)((elv::slot_bytes(w, h) + 63) & ~63);
    for (int i = 0; i < 2; i++) {
        s_slots[i] = (uint8_t *)papp_alloc(sb, PAPP_MEM_LARGE, 64);
        if (!s_slots[i]) {
            papp_log("elv_bridge: slot %d alloc (%u B) failed", i, (unsigned)sb);
            elv_live_free();
            return false;
        }
        memset(s_slots[i], 128, sb);
    }

    uint8_t *all_slots[elv::NREF];
    for (int i = 0; i < elv::NREF; i++) {
        all_slots[i] = s_slots[i & 1];
    }

    s_dec.init(s_work, w, h, all_slots);
    s_w = w;
    s_h = h;
    papp_log("elv_bridge: initialized ELV1 live decoder %dx%d (Work=%u B, 2x%u KB slots)",
             w, h, (unsigned)sizeof(elv::Work), (unsigned)(sb / 1024));
    return true;
}

extern "C" bool elv_live_decode(const uint8_t *data, uint32_t len,
                                const uint8_t **out_y, const uint8_t **out_u, const uint8_t **out_v)
{
    if (!s_work || !data || len < elv::HDR) return false;

    elv::FrameInfo f = s_dec.decode(data, len);
    if (!f.ok) return false;

    const uint8_t *base = s_slots[f.store & 1];
    const size_t y_bytes = (size_t)s_w * (size_t)s_h;
    const size_t uv_bytes = y_bytes >> 2;
    if (out_y) *out_y = base;
    if (out_u) *out_u = base + y_bytes;
    if (out_v) *out_v = base + y_bytes + uv_bytes;
    return true;
}
