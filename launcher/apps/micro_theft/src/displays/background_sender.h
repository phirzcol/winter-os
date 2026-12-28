#pragma once
// Sends frames to a 240 x 240 SPI display in the background: a task of its own
// turns the frame into display colors, piece by piece, and the SPI hardware sends
// one piece while the next one is prepared. Meanwhile the game draws.
//
// The library starts the display. After sender::begin() everything has to go
// through this file, because the bus belongs to the SPI driver of the chip then.
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include "../sprite.h"

namespace sender {

const int ROWS = 20, PIECES = SCREEN_H / ROWS;   // rows per piece
static_assert(SCREEN_H % ROWS == 0, "the pieces have to fill the screen");

struct Pins { int sck, mosi, cs, dc; };

// What to send: a frame with 16 bits per pixel, or one with a byte per pixel and
// a table of 256 colors. `over` is an image that is put on top on the way.
struct Job {
  const uint16_t *full;
  const uint8_t *small;
  const Sprite *over;
  int overX, overY;
};

Job job;
Pins pins;
uint16_t table[256], *piece[2];   // colors with their two bytes swapped, as the display wants them
spi_device_handle_t device;
TaskHandle_t task;
SemaphoreHandle_t ready;          // the display has the whole frame

inline uint16_t swapped(uint16_t c) { return c >> 8 | c << 8; }

IRAM_ATTR void convert(const uint8_t *src, uint16_t *dst, int n) {
  uint32_t *d = (uint32_t *)dst;
  for (; n > 0; n -= 4, src += 4, d += 2) {
    d[0] = table[src[0]] | (uint32_t)table[src[1]] << 16;
    d[1] = table[src[2]] | (uint32_t)table[src[3]] << 16;
  }
}
IRAM_ATTR void convert(const uint16_t *src, uint16_t *dst, int n) {
  const uint32_t *s = (const uint32_t *)src;
  uint32_t *d = (uint32_t *)dst;
  for (; n > 0; n -= 2, s++) *d++ = (*s & 0x00ff00ff) << 8 | (*s >> 8 & 0x00ff00ff);
}

void putOver(uint16_t *rows, int first) {
  const Sprite &s = *job.over;
  for (int y = max(first, job.overY); y < min(first + ROWS, job.overY + s.h); y++) {
    const uint16_t *from = s.px + (y - job.overY) * s.w;
    uint16_t *to = rows + (y - first) * SCREEN_W + job.overX;
    for (int x = 0; x < s.w; x++) if (from[x] != SPRITE_KEY) to[x] = swapped(from[x]);
  }
}

void command(uint8_t c, const uint8_t *data = nullptr, int n = 0) {
  spi_transaction_t t = {};
  t.flags = SPI_TRANS_USE_TXDATA;
  t.length = 8;
  t.tx_data[0] = c;
  digitalWrite(pins.dc, LOW);
  spi_device_polling_transmit(device, &t);
  digitalWrite(pins.dc, HIGH);
  if (!n) return;
  t.length = n * 8;
  memcpy(t.tx_data, data, n);
  spi_device_polling_transmit(device, &t);
}

void run(void *) {
  static spi_transaction_t transfer[2];
  const uint8_t columns[4] = {0, 0, 0, SCREEN_W - 1}, rows[4] = {0, 0, 0, SCREEN_H - 1};
  const int pixels = ROWS * SCREEN_W;
  spi_transaction_t *done;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    command(0x2A, columns, 4);
    command(0x2B, rows, 4);
    command(0x2C);
    for (int i = 0; i < PIECES; i++) {
      if (i >= 2) spi_device_get_trans_result(device, &done, portMAX_DELAY);   // the piece that was here is out
      uint16_t *p = piece[i & 1];
      if (job.small) convert(job.small + i * pixels, p, pixels);
      else convert(job.full + i * pixels, p, pixels);
      if (job.over) putOver(p, i * ROWS);
      spi_transaction_t &t = transfer[i & 1];
      t = {};
      t.length = pixels * 16;
      t.tx_buffer = p;
      spi_device_queue_trans(device, &t, portMAX_DELAY);
    }
    for (int i = 0; i < 2; i++) spi_device_get_trans_result(device, &done, portMAX_DELAY);
    xSemaphoreGive(ready);
  }
}

// Takes the bus over from the library. False if there is no memory or no bus.
bool begin(const Pins &p, uint32_t hz) {
  pins = p;
  spi_bus_config_t bus = {};
  bus.mosi_io_num = pins.mosi;
  bus.miso_io_num = -1;
  bus.sclk_io_num = pins.sck;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = ROWS * SCREEN_W * 2;
  spi_device_interface_config_t config = {};
  config.clock_speed_hz = hz;
  config.spics_io_num = pins.cs;
  config.queue_size = 2;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
  if (spi_bus_add_device(SPI2_HOST, &config, &device) != ESP_OK) return false;
  pinMode(pins.dc, OUTPUT);
  digitalWrite(pins.dc, HIGH);
  for (auto &b : piece) if (!(b = (uint16_t *)heap_caps_malloc(ROWS * SCREEN_W * 2, MALLOC_CAP_DMA))) return false;
  ready = xSemaphoreCreateBinary();
  xSemaphoreGive(ready);
  return xTaskCreate(run, "sender", 3072, nullptr, 10, &task) == pdPASS;   // above the game, so the display never waits
}

void wait() {   // until the display has the last frame
  xSemaphoreTake(ready, portMAX_DELAY);
  xSemaphoreGive(ready);
}

// Both return at once. The frame must stay as it is until wait() or the next send.
void start(const Job &next) {
  job = next;
  xTaskNotifyGive(task);
}
void send(const uint16_t *frame) {
  xSemaphoreTake(ready, portMAX_DELAY);
  start({frame, nullptr, nullptr, 0, 0});
}
// `colors`: 256 times 0xRRGGBB, or null to keep the ones of the last frame.
void send(const uint8_t *frame, const uint32_t *colors, const Sprite *over, int overX, int overY) {
  xSemaphoreTake(ready, portMAX_DELAY);
  if (colors) for (int i = 0; i < 256; i++) table[i] = swapped(C(colors[i]));
  start({nullptr, frame, over, overX, overY});
}

}  // namespace sender
