
#include <string.h>
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "driver/jpeg_decode.h"

#define MAX_JPEG_SIZE   (128 * 1024)
#define MAX_OUT_RGB565  (854 * 480 * 2)

// Hook this to your BSP / PAPP present_ext display call
extern void display_present_rgb565(const uint16_t *fb, int width, int height);

static jpeg_decoder_handle_t s_jpg_dec = NULL;

void player_init_hw_jpeg(void) {
    jpeg_decode_engine_cfg_t eng_cfg = {
        .intr_priority = 0,
        .timeout_ms = 40,
    };
    ESP_ERROR_CHECK(jpeg_new_decoder_engine(&eng_cfg, &s_jpg_dec));
}

// Finds JPEG SOI (0xFF 0xD8) and EOI (0xFF 0xD9) inside the multipart stream
void stream_mjpeg_loop(const char *url) {
    jpeg_decode_memory_alloc_cfg_t rx_mem_cfg = { .buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER };
    jpeg_decode_memory_alloc_cfg_t tx_mem_cfg = { .buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER };
    size_t rx_alloc = 0, tx_alloc = 0;

    uint8_t *jpg_buf = jpeg_alloc_decoder_mem(MAX_JPEG_SIZE, &rx_mem_cfg, &rx_alloc);
    uint8_t *rgb_buf = jpeg_alloc_decoder_mem(MAX_OUT_RGB565, &tx_mem_cfg, &tx_alloc);
    uint8_t *net_tmp = heap_caps_malloc(16384, MALLOC_CAP_SPIRAM);

    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 5000 };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (esp_http_client_open(client, 0) != ESP_OK) return;
    esp_http_client_fetch_headers(client);

    jpeg_decode_cfg_t dec_cfg = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR, // Match panel byte order
    };

    size_t jpg_len = 0;
    bool in_frame = false;
    uint8_t prev = 0;

    while (1) {
        int r = esp_http_client_read(client, (char *)net_tmp, 16384);
        if (r <= 0) break;

        for (int i = 0; i < r; i++) {
            uint8_t b = net_tmp[i];
            if (!in_frame) {
                if (prev == 0xFF && b == 0xD8) {
                    in_frame = true;
                    jpg_buf[0] = 0xFF;
                    jpg_buf[1] = 0xD8;
                    jpg_len = 2;
                }
            } else {
                if (jpg_len < rx_alloc) {
                    jpg_buf[jpg_len++] = b;
                } else {
                    in_frame = false; // Frame overflow, drop and resync
                }
                if (prev == 0xFF && b == 0xD9 && in_frame) {
                    jpeg_decode_picture_info_t info;
                    if (jpeg_decoder_get_info(jpg_buf, jpg_len, &info) == ESP_OK) {
                        uint32_t out_size = 0;
                        if (jpeg_decoder_process(s_jpg_dec, &dec_cfg, jpg_buf, jpg_len,
                                                 rgb_buf, tx_alloc, &out_size) == ESP_OK) {
                            display_present_rgb565((uint16_t *)rgb_buf, info.width, info.height);
                        }
                    }
                    in_frame = false;
                    jpg_len = 0;
                }
            }
            prev = b;
        }
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    free(net_tmp);
    free(jpg_buf);
    free(rgb_buf);
}
