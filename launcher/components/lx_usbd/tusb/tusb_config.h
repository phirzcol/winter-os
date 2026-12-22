/* TinyUSB for the launcher's USB device port (lx_usbd):
 *   - HID device mode (PAPP HIDD interface on P4 FS OTG port 0)
 *   - USB-NCM Ethernet Dock mode (P4 FS OTG port 0 on Winter-7, HS 480 Mbps OTG port 1 on Winter-Headless) */
#pragma once
#include "sdkconfig.h"

#define CFG_TUSB_OS              OPT_OS_FREERTOS
#define CFG_TUSB_OS_INC_PATH     freertos/
#define CFG_TUSB_DEBUG           0
#define CFG_TUD_ENABLED          1
#define CFG_TUSB_RHPORT0_MODE    (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)
#if CONFIG_IDF_TARGET_ESP32P4
#define CFG_TUSB_RHPORT1_MODE    (OPT_MODE_DEVICE | OPT_MODE_HIGH_SPEED)
#define CFG_TUD_MAX_SPEED        OPT_MODE_HIGH_SPEED
#endif
#define CFG_TUD_ENDPOINT0_SIZE   64
#define CFG_TUSB_MEM_ALIGN       __attribute__((aligned(4)))
#define CFG_TUD_HID              1
#define CFG_TUD_HID_EP_BUFSIZE   16
#define CFG_TUD_CDC              0
#define CFG_TUD_MSC              0
#define CFG_TUD_MIDI             0
#define CFG_TUD_VENDOR           0
#define CFG_TUD_AUDIO            0
#define CFG_TUD_VIDEO            0
#define CFG_TUD_ECM_RNDIS        0
#define CFG_TUD_NCM              1
#define CFG_TUD_NET_MTU          1514
#define CFG_TUD_NCM_IN_NTB_MAX_SIZE   2048
#define CFG_TUD_NCM_OUT_NTB_MAX_SIZE  2048
#define CFG_TUD_NCM_IN_NTB_N     2
#define CFG_TUD_NCM_OUT_NTB_N    2
#define CFG_TUD_DFU              0
#define CFG_TUD_DFU_RUNTIME      0
#define CFG_TUD_BTH              0
#define CFG_TUD_USBTMC           0
#define CFG_TUD_PRINTER          0
#define CFG_TUD_MTP              0
