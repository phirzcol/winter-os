/*
 * lx_usbd:
 *   1. PAPP HIDD interface (USB HID device on ESP32-P4 FS OTG port 0).
 *   2. USB-NCM Ethernet Dock mode (/sd/config/usb_dock.txt): turns the P4's
 *      2nd USB-C port into a native Linux/Windows/ChromeOS CDC-NCM Ethernet NIC
 *      (480 Mbps High-Speed on RHPORT 1 for waveshare_p4_headless; Full-Speed on
 *      RHPORT 0 for waveshare_p4_7 / waveshare_p4_5) bridged to esp_netif DHCP.
 */
#include "lx_usbd.h"
#include "lx_devlink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_private/usb_phy.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "lwip/ip4_addr.h"
#include "soc/lp_clkrst_struct.h"
#include "soc/lp_system_struct.h"
#include "soc/usb_serial_jtag_struct.h"
#include "tusb.h"

static const char *TAG = "lx_usbd";

#define USB_DOCK_CFG_PATH "/sd/config/usb_dock.txt"
#define RHPORT_HID        0
#define EP_HID            0x81
#define REPORT_DESC_MAX   512

/* USB-NCM endpoints & TX queue */
#define EP_NCM_NOTIF      0x81
#define EP_NCM_OUT        0x02
#define EP_NCM_IN         0x82
#define NCM_TX_SLOTS      16
#define NCM_MAX_FRAME     1536

/* TinyUSB global host-side MAC address symbol (required by ncm_device.c) */
uint8_t tud_network_mac_address[6] = { 0x02, 0x57, 0x49, 0x4E, 0x00, 0x01 };

typedef struct {
    uint8_t id, len;
    uint16_t wait_ms;
    uint8_t data[16];
} report_t;

typedef struct {
    uint16_t len;
    uint8_t  data[NCM_MAX_FRAME];
} ncm_tx_pkt_t;

typedef struct {
    esp_netif_driver_base_t base;
} ncm_netif_drv_t;

/* Shared TinyUSB state */
static volatile bool     s_ncm_mode;
static volatile bool     s_ncm_running;
static volatile bool     s_ncm_link_up;
static int               s_ncm_rhport = 0;
static bool              s_ncm_hs = false;
static uint8_t           s_dev_mac[6];
static char              s_mac_str[13];
static esp_netif_t      *s_ncm_netif;
static ncm_netif_drv_t   s_ncm_drv;
static QueueHandle_t     s_ncm_tx_q;
static ncm_tx_pkt_t     *s_ncm_tx_pool;
static QueueHandle_t     s_ncm_free_q;
static ncm_tx_pkt_t     *s_ncm_pending_tx;

static lx_usbnet_cfg_t   s_dock_cfg = { .enabled = false, .wifi_off = false, .auto_wifi = false, .rhport = -1, .backlight = -1 };
static bool              s_dock_cfg_loaded;
static volatile bool     s_wifi_suppressed;
static void            (*s_fallback_cb)(void);

/* HIDD state */
static uint8_t           s_report_desc[REPORT_DESC_MAX];
static uint16_t          s_report_desc_len;
static uint8_t           s_config_hid[TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN];
static uint8_t           s_config_ncm_fs[TUD_CONFIG_DESC_LEN + TUD_CDC_NCM_DESC_LEN];
static uint8_t           s_config_ncm_hs[TUD_CONFIG_DESC_LEN + TUD_CDC_NCM_DESC_LEN];
static char              s_manufacturer[32] = "Winter Cluster";
static char              s_product[32] = "ESP32-P4 USB-NCM";
static char              s_serial[13] = "000000000000";
static uint8_t           s_boot_id;
static volatile uint8_t  s_leds;
static volatile bool     s_running;
static usb_phy_handle_t  s_phy;
static TaskHandle_t      s_task;
static QueueHandle_t     s_queue;
static volatile bool     s_task_quit;

static tusb_desc_device_t s_device_hid = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,
    .idProduct = 0x82F0,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static tusb_desc_device_t s_device_ncm = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,
    .idProduct = 0x4002,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

#if TUD_OPT_HIGH_SPEED
static tusb_desc_device_qualifier_t s_dev_qual = {
    .bLength = sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .bNumConfigurations = 1,
    .bReserved = 0,
};
#endif

/* ── USB-C PHY routing between serial/JTAG and OTG FS (port 0) ──────────── */

#if CONFIG_IDF_TARGET_ESP32P4
static void phy_to_otg(void)
{
    LP_SYS.usb_ctrl.sw_hw_usb_phy_sel = 1;
    LP_SYS.usb_ctrl.sw_usb_phy_sel = 1;            /* serial/JTAG -> PHY 1, OTG FS -> PHY 0 */
    USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
}

static void phy_to_jtag(void)
{
    LP_SYS.usb_ctrl.sw_usb_phy_sel = 0;
    USB_SERIAL_JTAG.conf0.usb_pad_enable = 1;
}

#define DIRTY_MAGIC 0x48494444u
static RTC_NOINIT_ATTR uint32_t s_dirty;

static void reset_otg_fs(void)
{
    LP_AON_CLKRST.hp_usb_clkrst_ctrl1.rst_en_usb_otg11 = 1;
    esp_rom_delay_us(10);
    LP_AON_CLKRST.hp_usb_clkrst_ctrl1.rst_en_usb_otg11 = 0;
}

static void restore_on_shutdown(void)
{
    if (s_dirty == DIRTY_MAGIC) {
        phy_to_jtag();
        reset_otg_fs();
        s_dirty = 0;
    }
}

__attribute__((constructor)) static void restore_at_boot(void)
{
    if (s_dirty != DIRTY_MAGIC && !LP_SYS.usb_ctrl.sw_usb_phy_sel) return;
    reset_otg_fs();
    LP_AON_CLKRST.hp_usb_clkrst_ctrl1.rst_en_usb_device = 1;
    esp_rom_delay_us(10);
    LP_AON_CLKRST.hp_usb_clkrst_ctrl1.rst_en_usb_device = 0;
    USB_SERIAL_JTAG.conf0.phy_sel = 0;
    phy_to_jtag();
    s_dirty = 0;
}
#endif

/* ── USB-NCM Dock Configuration (/sd/config/usb_dock.txt) ───────────────── */

void lx_usbnet_load_cfg(void)
{
    if (s_dock_cfg_loaded) return;
    s_dock_cfg_loaded = true;
    s_dock_cfg = (lx_usbnet_cfg_t){
        .enabled = false,
        .wifi_off = false,
        .auto_wifi = false,
        .rhport = -1,
        .backlight = -1,
    };
    s_wifi_suppressed = false;

#if !CONFIG_IDF_TARGET_ESP32P4
    return;
#else
    FILE *f = fopen(USB_DOCK_CFG_PATH, "r");
    if (!f) return;

    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || !*p) continue;
        char *nl = strpbrk(p, "\r\n");
        if (nl) *nl = '\0';

        if (strncmp(p, "enabled=", 8) == 0) {
            s_dock_cfg.enabled = (atoi(p + 8) != 0);
        } else if (strncmp(p, "wifi_off=", 9) == 0) {
            s_dock_cfg.wifi_off = (atoi(p + 9) != 0);
        } else if (strncmp(p, "auto_wifi=", 10) == 0) {
            s_dock_cfg.auto_wifi = (atoi(p + 10) != 0);
        } else if (strncmp(p, "rhport=", 7) == 0) {
            if (strcmp(p + 7, "auto") == 0) s_dock_cfg.rhport = -1;
            else s_dock_cfg.rhport = atoi(p + 7) ? 1 : 0;
        } else if (strncmp(p, "backlight=", 10) == 0) {
            int bl = atoi(p + 10);
            if (bl < 0) bl = -1;
            if (bl > 100) bl = 100;
            s_dock_cfg.backlight = bl;
        }
    }
    fclose(f);

    if (s_dock_cfg.enabled && s_dock_cfg.rhport < 0) {
        /* Auto-select physical 2nd USB-C controller per Waveshare P4 board:
         * - waveshare_p4_headless / waveshare_p4_5: 2nd USB-C is 480 Mbps HS OTG (rhport 1)
         * - waveshare_p4_7 / others:                2nd USB-C is FS OTG (rhport 0), keeping USB-A host free */
        const char *bid = bsp_info() ? bsp_info()->id : "";
        s_dock_cfg.rhport = (strcmp(bid, "waveshare_p4_headless") == 0 ||
                             strcmp(bid, "waveshare_p4_5") == 0) ? 1 : 0;
    }

    s_wifi_suppressed = (s_dock_cfg.enabled && s_dock_cfg.wifi_off);

    if (s_dock_cfg.enabled) {
        ESP_LOGI(TAG, "USB-Dock config: enabled=1 rhport=%d (%s) wifi_off=%d auto_wifi=%d backlight=%d",
                 s_dock_cfg.rhport, s_dock_cfg.rhport == 1 ? "HS-480M" : "FS-12M",
                 s_dock_cfg.wifi_off ? 1 : 0, s_dock_cfg.auto_wifi ? 1 : 0, s_dock_cfg.backlight);
    }
#endif
}

bool lx_usbnet_dock_enabled(void)
{
    lx_usbnet_load_cfg();
    return s_dock_cfg.enabled;
}

bool lx_usbnet_wifi_off(void)
{
    lx_usbnet_load_cfg();
    return s_dock_cfg.enabled && s_dock_cfg.wifi_off && s_wifi_suppressed;
}

void lx_usbnet_set_fallback_cb(void (*cb)(void))
{
    s_fallback_cb = cb;
}

bool lx_usbnet_uses_hs_otg(void)
{
    lx_usbnet_load_cfg();
    return s_dock_cfg.enabled && s_dock_cfg.rhport == 1;
}

int lx_usbnet_dock_backlight(void)
{
    lx_usbnet_load_cfg();
    return s_dock_cfg.enabled ? s_dock_cfg.backlight : -1;
}

/* ── USB-NCM esp_netif Glue & Task ──────────────────────────────────────── */

static esp_err_t ncm_netif_transmit(void *h, void *buffer, size_t len)
{
    (void)h;
    if (!s_ncm_running || !s_ncm_link_up || !buffer || len == 0 || len > NCM_MAX_FRAME)
        return ESP_OK;

    ncm_tx_pkt_t *pkt = NULL;
    if (xQueueReceive(s_ncm_free_q, &pkt, pdMS_TO_TICKS(10)) != pdTRUE || !pkt)
        return ESP_ERR_NO_MEM;

    memcpy(pkt->data, buffer, len);
    pkt->len = (uint16_t)len;
    if (xQueueSend(s_ncm_tx_q, &pkt, pdMS_TO_TICKS(10)) != pdTRUE) {
        xQueueSend(s_ncm_free_q, &pkt, 0);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void ncm_free_rx_buf(void *h, void *buffer)
{
    (void)h;
    free(buffer);
}

static esp_err_t ncm_post_attach(esp_netif_t *netif, void *args)
{
    (void)args;
    const esp_netif_driver_ifconfig_t drv_cfg = {
        .handle = &s_ncm_drv,
        .transmit = ncm_netif_transmit,
        .driver_free_rx_buffer = ncm_free_rx_buf,
    };
    ESP_ERROR_CHECK(esp_netif_set_mac(netif, s_dev_mac));
    ESP_ERROR_CHECK(esp_netif_set_driver_config(netif, &drv_cfg));
    esp_netif_action_start(netif, NULL, 0, NULL);
    return ESP_OK;
}

static void ncm_usb_task(void *arg)
{
    (void)arg;
    bool was_mounted = false;
    bool fallback_fired = false;
    int64_t unmounted_since_us = esp_timer_get_time();
    while (!s_task_quit) {
        tud_task_ext(2, false);

        bool mounted = tud_mounted();
        if (mounted && !was_mounted) {
            was_mounted = true;
            s_ncm_link_up = true;
            unmounted_since_us = 0;
            if (s_dock_cfg.wifi_off) s_wifi_suppressed = true;
            tud_network_link_state((uint8_t)s_ncm_rhport, true);
            if (s_ncm_netif) esp_netif_action_connected(s_ncm_netif, NULL, 0, NULL);
            ESP_LOGI(TAG, "USB-NCM mounted (%s) -> requesting DHCP on usb0",
                     s_ncm_hs ? "480 Mbps HS" : "12 Mbps FS");
        } else if (!mounted && was_mounted) {
            was_mounted = false;
            s_ncm_link_up = false;
            unmounted_since_us = esp_timer_get_time();
            if (s_ncm_netif) esp_netif_action_disconnected(s_ncm_netif, NULL, 0, NULL);
            ESP_LOGW(TAG, "USB-NCM unmounted");
        }

        if (!mounted) {
            if (s_dock_cfg.auto_wifi && s_dock_cfg.wifi_off && !fallback_fired) {
                if (unmounted_since_us == 0) unmounted_since_us = esp_timer_get_time();
                if ((esp_timer_get_time() - unmounted_since_us) >= 4000000LL) {
                    fallback_fired = true;
                    s_wifi_suppressed = false;
                    ESP_LOGI(TAG, "USB-Dock: no USB host after 4s (auto_wifi=1) -> enabling C6 Wi-Fi fallback");
                    if (s_fallback_cb) s_fallback_cb();
                }
            }
            if (s_ncm_pending_tx) {
                xQueueSend(s_ncm_free_q, &s_ncm_pending_tx, 0);
                s_ncm_pending_tx = NULL;
            }
            ncm_tx_pkt_t *drop = NULL;
            while (xQueueReceive(s_ncm_tx_q, &drop, 0) == pdTRUE)
                xQueueSend(s_ncm_free_q, &drop, 0);
            continue;
        }

        /* Drain queued Ethernet frames into TinyUSB NCM IN endpoints */
        for (int burst = 0; burst < 8; burst++) {
            if (!s_ncm_pending_tx) {
                if (xQueueReceive(s_ncm_tx_q, &s_ncm_pending_tx, 0) != pdTRUE)
                    break;
            }
            if (!tud_network_can_xmit(s_ncm_pending_tx->len))
                break;
            ncm_tx_pkt_t *pkt = s_ncm_pending_tx;
            s_ncm_pending_tx = NULL;
            tud_network_xmit(pkt, pkt->len);
            xQueueSend(s_ncm_free_q, &pkt, 0);
        }
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

static void on_ncm_got_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base;
    if (id == IP_EVENT_ETH_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
        if (ev->esp_netif == s_ncm_netif)
            ESP_LOGI(TAG, "USB-NCM DHCP address: " IPSTR " gw " IPSTR,
                     IP2STR(&ev->ip_info.ip), IP2STR(&ev->ip_info.gw));
    }
}

esp_err_t lx_usbnet_init(void)
{
#if !CONFIG_IDF_TARGET_ESP32P4
    return ESP_ERR_NOT_SUPPORTED;
#else
    lx_usbnet_load_cfg();
    if (!s_dock_cfg.enabled) return ESP_ERR_NOT_SUPPORTED;
    if (s_ncm_running) return ESP_OK;

    s_ncm_rhport = s_dock_cfg.rhport;
    s_ncm_hs = (s_ncm_rhport == 1);

    /* Derive distinct locally-administered MACs for P4 (lwIP) and Pi host (usb0) */
    uint8_t base_mac[6] = {0};
    esp_read_mac(base_mac, ESP_MAC_BASE);
    memcpy(s_dev_mac, base_mac, 6);
    s_dev_mac[0] = (uint8_t)((s_dev_mac[0] & 0xFEu) | 0x02u);
    memcpy(tud_network_mac_address, s_dev_mac, 6);
    tud_network_mac_address[5] ^= 0x01u;

    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X",
             base_mac[0], base_mac[1], base_mac[2], base_mac[3], base_mac[4], base_mac[5]);
    snprintf(s_mac_str, sizeof(s_mac_str), "%02X%02X%02X%02X%02X%02X",
             tud_network_mac_address[0], tud_network_mac_address[1], tud_network_mac_address[2],
             tud_network_mac_address[3], tud_network_mac_address[4], tud_network_mac_address[5]);
    snprintf(s_manufacturer, sizeof(s_manufacturer), "Winter Cluster");
    snprintf(s_product, sizeof(s_product), "%s USB-NCM", bsp_info() ? bsp_info()->id : "ESP32-P4");

    /* Build FS and HS NCM configuration descriptors */
    const uint8_t cfg_fs[] = {
        TUD_CONFIG_DESCRIPTOR(1, 2, 0, sizeof(s_config_ncm_fs), 0x00, 100),
        TUD_CDC_NCM_DESCRIPTOR(0, 2, 4, EP_NCM_NOTIF, 64, EP_NCM_OUT, EP_NCM_IN, 64, CFG_TUD_NET_MTU),
    };
    const uint8_t cfg_hs[] = {
        TUD_CONFIG_DESCRIPTOR(1, 2, 0, sizeof(s_config_ncm_hs), 0x00, 100),
        TUD_CDC_NCM_DESCRIPTOR(0, 2, 4, EP_NCM_NOTIF, 64, EP_NCM_OUT, EP_NCM_IN, 512, CFG_TUD_NET_MTU),
    };
    memcpy(s_config_ncm_fs, cfg_fs, sizeof(s_config_ncm_fs));
    memcpy(s_config_ncm_hs, cfg_hs, sizeof(s_config_ncm_hs));

    /* Allocate TX buffer pool in PSRAM */
    s_ncm_tx_pool = (ncm_tx_pkt_t *)heap_caps_calloc(NCM_TX_SLOTS, sizeof(ncm_tx_pkt_t),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ncm_tx_pool) s_ncm_tx_pool = calloc(NCM_TX_SLOTS, sizeof(ncm_tx_pkt_t));
    s_ncm_tx_q = xQueueCreate(NCM_TX_SLOTS, sizeof(ncm_tx_pkt_t *));
    s_ncm_free_q = xQueueCreate(NCM_TX_SLOTS, sizeof(ncm_tx_pkt_t *));
    if (!s_ncm_tx_pool || !s_ncm_tx_q || !s_ncm_free_q) return ESP_ERR_NO_MEM;
    for (int i = 0; i < NCM_TX_SLOTS; i++) {
        ncm_tx_pkt_t *p = &s_ncm_tx_pool[i];
        xQueueSend(s_ncm_free_q, &p, 0);
    }

    /* Create esp_netif with route_prio 160 (preferred over Wi-Fi 100 and RMII 150) */
    esp_netif_inherent_config_t inh = ESP_NETIF_INHERENT_DEFAULT_ETH();
    inh.if_key = "USB_NCM";
    inh.if_desc = "usb_ncm";
    inh.route_prio = 160;
    esp_netif_config_t net_cfg = {
        .base = &inh,
        .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH,
    };
    s_ncm_netif = esp_netif_new(&net_cfg);
    if (!s_ncm_netif) return ESP_ERR_NO_MEM;
    s_ncm_drv.base.post_attach = ncm_post_attach;
    ESP_ERROR_CHECK(esp_netif_attach(s_ncm_netif, &s_ncm_drv));
    (void)esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_ncm_got_ip, NULL);

    /* Configure ESP32-P4 internal USB PHY */
    usb_phy_config_t phy = {
        .controller = USB_PHY_CTRL_OTG,
        .target = s_ncm_hs ? USB_PHY_TARGET_UTMI : USB_PHY_TARGET_INT,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .otg_speed = s_ncm_hs ? USB_PHY_SPEED_HIGH : USB_PHY_SPEED_FULL,
    };
    esp_err_t err = usb_new_phy(&phy, &s_phy);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "USB-NCM PHY init failed (rhport %d): %s", s_ncm_rhport, esp_err_to_name(err));
        return err;
    }

    if (!s_ncm_hs) {
        static bool hooked;
        if (!hooked) hooked = esp_register_shutdown_handler(restore_on_shutdown) == ESP_OK;
        ESP_LOGI(TAG, "Switching 2nd USB-C (FS OTG port 0) from USB-Serial-JTAG to USB-NCM");
        vTaskDelay(pdMS_TO_TICKS(50));
        lx_devlink_pause(true);
        s_dirty = DIRTY_MAGIC;
        phy_to_otg();
    } else {
        ESP_LOGI(TAG, "Starting 480 Mbps High-Speed USB-NCM on OTG port 1 (UTMI PHY)");
    }

    s_ncm_mode = true;
    tusb_rhport_init_t init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = s_ncm_hs ? TUSB_SPEED_HIGH : TUSB_SPEED_FULL,
    };
    if (!tusb_init((uint8_t)s_ncm_rhport, &init)) {
        ESP_LOGE(TAG, "tusb_init(%d) failed for USB-NCM", s_ncm_rhport);
        s_ncm_mode = false;
        usb_del_phy(s_phy);
        s_phy = NULL;
        if (!s_ncm_hs) {
            phy_to_jtag();
            reset_otg_fs();
            s_dirty = 0;
            lx_devlink_pause(false);
        }
        return ESP_FAIL;
    }

    s_task_quit = false;
    s_ncm_running = true;
    if (xTaskCreatePinnedToCore(ncm_usb_task, "lx_usbnet", 4096, NULL, 18, &s_task, 0) != pdPASS) {
        s_ncm_running = false;
        s_ncm_mode = false;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "USB-NCM ready on rhport %d (dev MAC " MACSTR ", host MAC " MACSTR ")",
             s_ncm_rhport, MAC2STR(s_dev_mac), MAC2STR(tud_network_mac_address));
    return ESP_OK;
#endif
}

bool lx_usbnet_info(bsp_ethernet_info_t *out)
{
    if (!out) return false;
    *out = (bsp_ethernet_info_t){0};
    if (!s_ncm_running || !s_ncm_netif || !s_ncm_link_up) return false;

    esp_netif_ip_info_t ip = {0};
    if (esp_netif_get_ip_info(s_ncm_netif, &ip) != ESP_OK || ip.ip.addr == 0)
        return false;

    snprintf(out->ip, sizeof(out->ip), IPSTR, IP2STR(&ip.ip));
    out->address = ip.ip.addr;
    out->netmask = ip.netmask.addr;
    out->gateway = ip.gw.addr;
    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_dns_info(s_ncm_netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK &&
        dns.ip.type == ESP_IPADDR_TYPE_V4)
        out->dns = dns.ip.u_addr.ip4.addr;
    return true;
}

/* ── TinyUSB Network Callbacks (required when CFG_TUD_NCM = 1) ──────────── */

void tud_network_init_cb(void)
{
    /* Nothing to reset; link up/down tracked in ncm_usb_task */
}

bool tud_network_default_link_state_cb(void)
{
    return true;
}

bool tud_network_recv_cb(const uint8_t *src, uint16_t size)
{
    if (!s_ncm_running || !s_ncm_netif || !src || size == 0 || size > NCM_MAX_FRAME) {
        tud_network_recv_renew();
        return true;
    }
    uint8_t *copy = (uint8_t *)malloc(size);
    if (copy) {
        memcpy(copy, src, size);
        if (esp_netif_receive(s_ncm_netif, copy, size, NULL) != ESP_OK)
            free(copy);
    }
    tud_network_recv_renew();
    return true;
}

uint16_t tud_network_xmit_cb(uint8_t *dst, void *ref, uint16_t arg)
{
    const ncm_tx_pkt_t *pkt = (const ncm_tx_pkt_t *)ref;
    if (!pkt || !dst || arg == 0) return 0;
    uint16_t n = (arg <= pkt->len) ? arg : pkt->len;
    memcpy(dst, pkt->data, n);
    return n;
}

/* ── HIDD (Existing PAPP USB HID Device Interface) ──────────────────────── */

static void usb_hid_task(void *arg)
{
    (void)arg;
    report_t r;
    bool have = false;
    int64_t last_sent = 0;
    while (!s_task_quit) {
        tud_task_ext(1, false);
        if (!tud_mounted()) {
            xQueueReset(s_queue);
            have = false;
            continue;
        }
        if (!have) have = xQueueReceive(s_queue, &r, 0) == pdTRUE;
        if (!have) continue;
        if (tud_suspended()) {
            tud_remote_wakeup();
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        if (!tud_hid_ready()) continue;
        if (r.wait_ms && esp_timer_get_time() - last_sent < (int64_t)r.wait_ms * 1000) continue;
        if (tud_hid_get_protocol() == HID_PROTOCOL_BOOT) {
            if (s_boot_id && r.id == s_boot_id) tud_hid_report(0, r.data, r.len);
        } else {
            tud_hid_report(r.id, r.data, r.len);
        }
        last_sent = esp_timer_get_time();
        have = false;
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

static void hidd_stop(void)
{
    if (!s_running) return;
    tud_disconnect();
    vTaskDelay(pdMS_TO_TICKS(20));
    s_task_quit = true;
    for (int i = 0; i < 50 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(5));
    tusb_deinit(RHPORT_HID);
    if (s_phy) {
        usb_del_phy(s_phy);
        s_phy = NULL;
    }
#if CONFIG_IDF_TARGET_ESP32P4
    phy_to_jtag();
    reset_otg_fs();
    s_dirty = 0;
#endif
    s_running = false;
    lx_devlink_pause(false);
    s_leds = 0;
    ESP_LOGI(TAG, "USB-C back to the launcher");
}

static int hidd_start(const papp_hidd_cfg_t *cfg)
{
#if !CONFIG_IDF_TARGET_ESP32P4
    (void)cfg;
    return PAPP_E_UNSUPPORTED;
#else
    if (s_ncm_running) return PAPP_E_UNSUPPORTED; /* don't disrupt active USB-NCM link */
    if (!cfg || !cfg->report_desc || !cfg->report_desc_len || cfg->report_desc_len > REPORT_DESC_MAX) return PAPP_E_ARG;
    if (s_running) hidd_stop();
    memcpy(s_report_desc, cfg->report_desc, cfg->report_desc_len);
    s_report_desc_len = cfg->report_desc_len;
    s_boot_id = cfg->boot_keyboard_id;
    snprintf(s_manufacturer, sizeof(s_manufacturer), "%s", cfg->manufacturer ? cfg->manufacturer : "P4 Launcher");
    snprintf(s_product, sizeof(s_product), "%s", cfg->product ? cfg->product : "P4 Launcher app");
    s_device_hid.idVendor = cfg->vid ? cfg->vid : 0x303A;
    s_device_hid.idProduct = cfg->pid ? cfg->pid : 0x82F0;
    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_BASE);
    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    const uint8_t config[] = {
        TUD_CONFIG_DESCRIPTOR(1, 1, 0, sizeof(s_config_hid), TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
        TUD_HID_DESCRIPTOR(0, 0, s_boot_id ? HID_ITF_PROTOCOL_KEYBOARD : HID_ITF_PROTOCOL_NONE, 0, EP_HID, 16, 1),
    };
    memcpy(s_config_hid, config, sizeof(s_config_hid));
    uint8_t *hid = s_config_hid + TUD_CONFIG_DESC_LEN + 9;
    hid[7] = (uint8_t)(s_report_desc_len & 0xFF);
    hid[8] = (uint8_t)(s_report_desc_len >> 8);
    if (s_boot_id) s_config_hid[TUD_CONFIG_DESC_LEN + 6] = HID_SUBCLASS_BOOT;

    if (!s_queue) s_queue = xQueueCreate(128, sizeof(report_t));
    if (!s_queue) return PAPP_E_NOMEM;
    xQueueReset(s_queue);
    usb_phy_config_t phy = {
        .controller = USB_PHY_CTRL_OTG,
        .target = USB_PHY_TARGET_INT,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .otg_speed = USB_PHY_SPEED_FULL,
    };
    if (usb_new_phy(&phy, &s_phy) != ESP_OK) return PAPP_E_UNSUPPORTED;
    static bool hooked;
    if (!hooked) hooked = esp_register_shutdown_handler(restore_on_shutdown) == ESP_OK;
    ESP_LOGI(TAG, "USB-C goes to the app as \"%s\"", s_product);
    vTaskDelay(pdMS_TO_TICKS(50));
    lx_devlink_pause(true);
    s_dirty = DIRTY_MAGIC;
    phy_to_otg();
    s_ncm_mode = false;
    tusb_rhport_init_t init = { .role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL };
    if (!tusb_init(RHPORT_HID, &init)) {
        usb_del_phy(s_phy);
        s_phy = NULL;
        phy_to_jtag();
        reset_otg_fs();
        s_dirty = 0;
        lx_devlink_pause(false);
        return PAPP_E_IO;
    }
    s_task_quit = false;
    if (xTaskCreatePinnedToCore(usb_hid_task, "lx_usbd", 4096, NULL, 5, &s_task, 0) != pdPASS) {
        tusb_deinit(RHPORT_HID);
        usb_del_phy(s_phy);
        s_phy = NULL;
        phy_to_jtag();
        reset_otg_fs();
        s_dirty = 0;
        lx_devlink_pause(false);
        return PAPP_E_NOMEM;
    }
    s_running = true;
    return PAPP_E_OK;
#endif
}

static int hidd_report(uint8_t id, const void *data, uint8_t len, uint16_t wait_ms)
{
    if (!s_running) return PAPP_E_UNSUPPORTED;
    if (len > 16 || (len && !data)) return PAPP_E_ARG;
    if (!tud_mounted()) return PAPP_E_OK;
    report_t r = { .id = id, .len = len, .wait_ms = wait_ms };
    if (len) memcpy(r.data, data, len);
    return xQueueSend(s_queue, &r, tud_suspended() ? 0 : pdMS_TO_TICKS(100)) == pdTRUE ? PAPP_E_OK : PAPP_E_LIMIT;
}

static uint8_t hidd_leds(void) { return s_running ? s_leds : 0; }

static int hidd_state(void)
{
    if (!s_running) return 0;
    int s = PAPP_HIDD_RUNNING;
    if (tud_mounted()) s |= PAPP_HIDD_MOUNTED;
    if (tud_suspended()) s |= PAPP_HIDD_SUSPENDED;
    if (tud_mounted() && tud_hid_get_protocol() == HID_PROTOCOL_BOOT) s |= PAPP_HIDD_BOOT;
    return s;
}

const papp_if_hidd_t lx_if_hidd = {
    .hdr = { PAPP_IF_HIDD, PAPP_IF_HIDD_VER, sizeof(papp_if_hidd_t) },
    .start = hidd_start,
    .stop = hidd_stop,
    .report = hidd_report,
    .leds = hidd_leds,
    .state = hidd_state,
};

void lx_usbd_end_run(void)
{
    if (s_running) hidd_stop();
}

/* ── TinyUSB Descriptor Callbacks ───────────────────────────────────────── */

const uint8_t *tud_descriptor_device_cb(void)
{
    return s_ncm_mode ? (const uint8_t *)&s_device_ncm : (const uint8_t *)&s_device_hid;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    if (!s_ncm_mode) return s_config_hid;
#if TUD_OPT_HIGH_SPEED
    if (tud_speed_get() == TUSB_SPEED_HIGH) return s_config_ncm_hs;
#endif
    return s_config_ncm_fs;
}

#if TUD_OPT_HIGH_SPEED
const uint8_t *tud_descriptor_device_qualifier_cb(void)
{
    return (const uint8_t *)&s_dev_qual;
}

const uint8_t *tud_descriptor_other_speed_configuration_cb(uint8_t index)
{
    (void)index;
    static uint8_t other[TUD_CONFIG_DESC_LEN + TUD_CDC_NCM_DESC_LEN];
    const uint8_t *src = (tud_speed_get() == TUSB_SPEED_HIGH) ? s_config_ncm_fs : s_config_ncm_hs;
    memcpy(other, src, sizeof(other));
    other[1] = TUSB_DESC_OTHER_SPEED_CONFIG;
    return other;
}
#endif

const uint8_t *tud_hid_descriptor_report_cb(uint8_t itf) { (void)itf; return s_report_desc; }

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t buf[33];
    const char *s;
    switch (index) {
    case 0: buf[1] = 0x0409; buf[0] = (TUSB_DESC_STRING << 8) | 4; return buf;
    case 1: s = s_manufacturer; break;
    case 2: s = s_product; break;
    case 3: s = s_serial; break;
    case 4: s = s_mac_str; break;
    default: return NULL;
    }
    size_t n = strlen(s);
    if (n > 32) n = 32;
    for (size_t i = 0; i < n; i++) buf[1 + i] = (uint8_t)s[i];
    buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return buf;
}

uint16_t tud_hid_get_report_cb(uint8_t itf, uint8_t id, hid_report_type_t type, uint8_t *buf, uint16_t len)
{
    (void)itf; (void)id; (void)type; (void)buf; (void)len;
    return 0;
}

void tud_hid_set_report_cb(uint8_t itf, uint8_t id, hid_report_type_t type, const uint8_t *buf, uint16_t len)
{
    (void)itf;
    if (type != HID_REPORT_TYPE_OUTPUT || !len) return;
    if (id == 0 && len >= 2 && s_boot_id && buf[0] == s_boot_id) s_leds = buf[1];
    else if (id == 0 || id == s_boot_id) s_leds = buf[0];
}
