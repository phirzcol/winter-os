#pragma once
// Board: ESP32-C3 with a round display and a KY-040 rotary encoder. Turning
// the knob gives the clicks, pushing it the press.
#include "../displays/gc9a01_round_240.h"

#define SCREEN_TURNS 0         // the view is picked with the knob
#define STEERS_BY_TILT 0
#define HAS_WORLD 1            // the free city mode

// ---------- Display pins ----------------------------------------------------
#define TFT_SCK   7
#define TFT_MOSI  6
#define TFT_CS    8
#define TFT_DC    4
#define TFT_RST   3
#define SPI_HZ    80000000UL   // lower to 40000000UL if the picture shows noise
#include "../displays/background_sender.h"

// ---------- Rotary encoder --------------------------------------------------
#define ENC_CLK   10
#define ENC_DT    5
#define ENC_SW    2
#define ENC_STEPS 4            // signal changes per detent
#define ENC_REVERSE 0          // 1 = swap left/right
#include "../inputs/knob.h"

namespace board {

Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, GFX_NOT_DEFINED);
Arduino_GFX *panel = display::create(bus, TFT_RST);

// The full frame, sent once per frame. It has a fixed place in memory: next to
// the city, the heap has no gap left that is large enough for it.
alignas(4) uint16_t frame[SCREEN_W * SCREEN_H];
struct Canvas : Arduino_Canvas {
  Canvas() : Arduino_Canvas(SCREEN_W, SCREEN_H, panel) { _framebuffer = frame; }
};
Arduino_Canvas *canvas = new Canvas;

void begin() {
  if (!canvas->begin(SPI_HZ) || !sender::begin({TFT_SCK, TFT_MOSI, TFT_CS, TFT_DC}, SPI_HZ)) Serial.println("display init failed");
  canvas->fillScreen(0);

  knob::begin();
  pinMode(ENC_SW, INPUT_PULLUP);
}

int takeClicks() { return knob::takeClicks(); }
bool takePress() { return knob::takePress(digitalRead(ENC_SW) == LOW); }

bool update(bool mayTurn) { return false; }   // nothing to read: the knob works by interrupt
int wantedLane() { return -1; }               // the knob steers by clicks
int batteryPercent() { return -1; }           // no battery to measure

void show() {   // there is one such frame, so it has to be out before the next one is drawn
  sender::send(canvas->getFramebuffer());
  sender::wait();
}

// The memory of one full frame is just enough for two small ones, with a byte per
// pixel: the city draws one while the other is on its way to the display.
int smallNow = 0;
uint8_t *smallFrame() { return (uint8_t *)canvas->getFramebuffer() + smallNow * SCREEN_W * SCREEN_H; }
void showSmall(const uint32_t *colors, const Sprite *over, int overX, int overY) {
  sender::send(smallFrame(), colors, over, overX, overY);
  smallNow ^= 1;
}
void waitForDisplay() { sender::wait(); }

}  // namespace board

Arduino_GFX *gfx = board::canvas;
