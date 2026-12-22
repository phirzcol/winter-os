/* Stubs for Wi-Fi-less boards (e.g. waveshare_p4_pico over EPPP). */
#include "lx_espnow.h"
#include "esp_wifi_types.h"

void lx_espnow_set_event_cb(lx_espnow_event_cb_t cb) { (void)cb; }
int lx_espnow_ext_version(void) { return 0; }
esp_err_t lx_espnow_probe(uint8_t hello[12]) { (void)hello; return ESP_ERR_NOT_SUPPORTED; }
esp_err_t lx_espnow_cmd(uint8_t cmd, const void *args, size_t n, uint8_t *reply, size_t *rlen, uint32_t timeout_ms)
{
    (void)cmd; (void)args; (void)n; (void)reply; (void)rlen; (void)timeout_ms;
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t lx_espnow_send(uint16_t id, const uint8_t mac[6], const void *data, size_t len)
{
    (void)id; (void)mac; (void)data; (void)len;
    return ESP_ERR_NOT_SUPPORTED;
}

/* wifi_remote_over_eppp omits these Wi-Fi diagnostic/scan symbols; P4-Pico uses EPPP IP directly. */
__attribute__((weak)) esp_err_t esp_wifi_remote_restore(void) { return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_scan_start(const wifi_scan_config_t *cfg, bool block) { (void)cfg; (void)block; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_scan_get_ap_num(uint16_t *n) { if (n) *n = 0; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_scan_get_ap_records(uint16_t *n, wifi_ap_record_t *rec) { (void)rec; if (n) *n = 0; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_sta_get_ap_info(wifi_ap_record_t *ap) { (void)ap; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_get_protocol(wifi_interface_t ifx, uint8_t *proto) { (void)ifx; if (proto) *proto = 0; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_get_bandwidth(wifi_interface_t ifx, wifi_bandwidth_t *bw) { (void)ifx; (void)bw; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_get_max_tx_power(int8_t *power) { if (power) *power = 0; return ESP_ERR_NOT_SUPPORTED; }
__attribute__((weak)) esp_err_t esp_wifi_remote_set_ps(wifi_ps_type_t type) { (void)type; return ESP_ERR_NOT_SUPPORTED; }
