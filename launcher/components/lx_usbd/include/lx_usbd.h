/* lx_usbd: USB device port — PAPP HIDD device + USB-NCM Ethernet Dock mode for Pi3B/PC/Chromebook. */
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "bsp.h"
#include "papp_abi.h"

extern const papp_if_hidd_t lx_if_hidd;
/* At the end of an app's run: the port goes back to the launcher's USB serial/JTAG link. */
void lx_usbd_end_run(void);

/* ── USB-NCM Ethernet Dock Mode (/sd/config/usb_dock.txt) ───────────────── */
typedef struct {
    bool enabled;       /* enabled=1 -> start TinyUSB CDC-NCM Ethernet */
    bool wifi_off;      /* wifi_off=1 -> keep C6 Wi-Fi & BT disabled to save power */
    bool auto_wifi;     /* auto_wifi=1 -> if no USB host mounts within 4s (or unplugged), fall back to Wi-Fi */
    int  rhport;        /* 0 = FS OTG (2nd USB-C on Winter-7), 1 = HS 480M OTG (2nd USB-C on 5"/Headless) */
    int  backlight;     /* -1 = unchanged, 0..100 = docked backlight % */
} lx_usbnet_cfg_t;

void      lx_usbnet_load_cfg(void);
bool      lx_usbnet_dock_enabled(void);
bool      lx_usbnet_wifi_off(void);
bool      lx_usbnet_uses_hs_otg(void);
int       lx_usbnet_dock_backlight(void);
void      lx_usbnet_set_fallback_cb(void (*cb)(void));
esp_err_t lx_usbnet_init(void);
bool      lx_usbnet_info(bsp_ethernet_info_t *out);
