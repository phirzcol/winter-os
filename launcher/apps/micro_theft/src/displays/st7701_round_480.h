#pragma once
// Display: ST7701S, round, 480 x 480 px, RGB bus. The game draws at half that
// size and every pixel is shown as 2 x 2, so the screens look as they do on a
// 240 px display and a frame stays small enough to draw quickly.
//
// The display has no picture memory of its own: the chip has to send it every
// picture, all the time. It does so from a copy of the last finished frame and
// doubles the pixels on the way, so no large picture is ever stored.
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>

#define SCREEN_W     240                   // what the game draws
#define SCREEN_H     240
#define SCREEN_ROUND 1                     // 1 = the corners are cut off
#define SCREEN_SHAPE       screen::BIG     // the layout the screens use on it (screen::Shape in gfxutil.h)
#define SCREEN_SHAPE_LYING screen::BIG     // and when it is turned onto its side

#define DISPLAY_W    (SCREEN_W * 2)        // what the display has
#define DISPLAY_H    (SCREEN_H * 2)
#define DISPLAY_HZ   16000000              // pixel clock: about 60 pictures per second
#define DISPLAY_ROWS 10                    // rows prepared at a time, an even number that divides DISPLAY_H
#define DISPLAY_CORE 0                     // the core that feeds the display; the game runs on the other one

namespace display {

// The pins of the RGB bus, lowest bit of each color first.
struct RgbPins { int8_t de, vsync, hsync, pclk, r[5], g[6], b[5]; };

uint16_t *shown = nullptr;                 // the frame on the display
SemaphoreHandle_t sent = nullptr;          // given each time the whole frame was read

// Called by the display driver when it needs the next rows, `pos` px into the picture.
bool IRAM_ATTR feed(esp_lcd_panel_handle_t, void *rows, int pos, int bytes, void *) {
  const uint16_t *in = shown + pos / 4;    // four px of the display for each px of the frame
  uint32_t *out = (uint32_t *)rows;        // two px in each entry
  for (int r = bytes / (4 * DISPLAY_W); r > 0; r--) {
    uint32_t *below = out + SCREEN_W;
    for (int c = 0; c < SCREEN_W; c++) out[c] = below[c] = *in++ * 0x10001u;
    out += 2 * SCREEN_W;
  }
  BaseType_t woken = pdFALSE;
  if (pos + bytes / 2 >= DISPLAY_W * DISPLAY_H) xSemaphoreGiveFromISR(sent, &woken);
  return woken == pdTRUE;
}

class DoubledDisplay : public Arduino_G {
public:
  DoubledDisplay(Arduino_DataBus *bus, const RgbPins &pins) : Arduino_G(SCREEN_W, SCREEN_H), bus(bus), pins(pins) {}

  bool begin(int32_t speed = GFX_NOT_DEFINED) override {
    shown = (uint16_t *)heap_caps_calloc(SCREEN_W * SCREEN_H, 2, MALLOC_CAP_INTERNAL);
    sent = xSemaphoreCreateBinary();
    if (!shown || !sent || !bus->begin()) return false;
    bus->sendCommand(0x01);   // restart
    delay(120);
    bus->batchOperation(st7701_type5_init_operations, sizeof(st7701_type5_init_operations));
    bus->sendCommand(0x36);   // color order: red first
    bus->sendData(0x00);

    // The rows are prepared by an interrupt on the core that starts the
    // driver, so a task on the other core does that.
    starter = xTaskGetCurrentTaskHandle();
    auto start = [](void *me) {
      auto *d = (DoubledDisplay *)me;
      d->started = d->startDriver();
      xTaskNotifyGive(d->starter);
      vTaskDelete(nullptr);
    };
    if (xTaskCreatePinnedToCore(start, "display", 4096, this, 5, nullptr, DISPLAY_CORE) != pdPASS) return false;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    return started;
  }

  // Takes a finished frame. It is swapped in right after the display got the
  // last row of the old one, so a picture never shows parts of two frames.
  void draw16bitRGBBitmap(int16_t, int16_t, uint16_t *frame, int16_t w, int16_t h) override {
    if (!started || w != SCREEN_W || h != SCREEN_H) return;
    xSemaphoreTake(sent, 0);
    xSemaphoreTake(sent, pdMS_TO_TICKS(50));
    memcpy(shown, frame, SCREEN_W * SCREEN_H * 2);
  }

  // Only full frames are sent.
  void drawBitmap(int16_t, int16_t, uint8_t *, int16_t, int16_t, uint16_t, uint16_t) override {}
  void drawIndexedBitmap(int16_t, int16_t, uint8_t *, uint16_t *, int16_t, int16_t, int16_t) override {}
  void draw3bitRGBBitmap(int16_t, int16_t, uint8_t *, int16_t, int16_t) override {}
  void draw24bitRGBBitmap(int16_t, int16_t, uint8_t *, int16_t, int16_t) override {}

private:
  Arduino_DataBus *bus;
  RgbPins pins;
  TaskHandle_t starter;
  bool started = false;

  bool startDriver() {
    esp_lcd_rgb_panel_config_t c = {};
    c.clk_src = LCD_CLK_SRC_DEFAULT;
    c.timings.pclk_hz = DISPLAY_HZ;
    c.timings.h_res = DISPLAY_W;
    c.timings.v_res = DISPLAY_H;
    c.timings.hsync_front_porch = c.timings.vsync_front_porch = 10;
    c.timings.hsync_pulse_width = c.timings.vsync_pulse_width = 4;
    c.timings.hsync_back_porch = c.timings.vsync_back_porch = 20;
    c.data_width = 16;
    c.bits_per_pixel = 16;
    c.bounce_buffer_size_px = DISPLAY_W * DISPLAY_ROWS;
    c.de_gpio_num = pins.de;
    c.vsync_gpio_num = pins.vsync;
    c.hsync_gpio_num = pins.hsync;
    c.pclk_gpio_num = pins.pclk;
    c.disp_gpio_num = GFX_NOT_DEFINED;
    int n = 0;
    for (int8_t p : pins.b) c.data_gpio_nums[n++] = p;
    for (int8_t p : pins.g) c.data_gpio_nums[n++] = p;
    for (int8_t p : pins.r) c.data_gpio_nums[n++] = p;
    c.flags.no_fb = true;

    esp_lcd_panel_handle_t panel;
    esp_lcd_rgb_panel_event_callbacks_t on = {};
    on.on_bounce_empty = feed;
    return esp_lcd_new_rgb_panel(&c, &panel) == ESP_OK
        && esp_lcd_rgb_panel_register_event_callbacks(panel, &on, nullptr) == ESP_OK
        && esp_lcd_panel_reset(panel) == ESP_OK
        && esp_lcd_panel_init(panel) == ESP_OK;
  }
};

// The driver for this display. The bus carries only the start commands, the
// picture goes through the RGB pins. The reset pin is up to the board.
inline Arduino_G *create(Arduino_DataBus *bus, const RgbPins &pins) {
  return new DoubledDisplay(bus, pins);
}

}  // namespace display
