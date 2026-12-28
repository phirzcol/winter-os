#pragma once
// Board: ESP32-S3 with a round 2.1" display and a ring around it that turns
// and presses. Turning gives the clicks, pushing the display the press. An
// I2C chip (PCF8574) switches the display on and reads the press.
#include "../displays/st7701_round_480.h"
#include <Wire.h>

#define SCREEN_TURNS 0         // the view is picked with the knob
#define STEERS_BY_TILT 0
#define HAS_WORLD 0

// ---------- Display pins ----------------------------------------------------
#define TFT_CS    16           // the bus for the start commands
#define TFT_SCK   2
#define TFT_MOSI  1
#define TFT_BL    6            // backlight
#define TFT_BRIGHTNESS 204     // 0..255
#define TFT_RGB   {40, 7, 15, 41, {46, 3, 8, 18, 17}, {14, 13, 12, 11, 10, 9}, {5, 45, 48, 47, 21}}

// ---------- I2C chip: one byte, one bit per pin -----------------------------
#define EXP_SDA   38
#define EXP_SCL   39
#define EXP_ADDR  0x21
#define EXP_POWER 0x08         // display power
#define EXP_RESET 0x10         // display reset, low = reset
#define EXP_PRESS 0x20         // the display is pushed when this is low

// ---------- Rotary encoder --------------------------------------------------
#define ENC_CLK   42
#define ENC_DT    4
#define ENC_STEPS 2            // signal changes per detent
#define ENC_REVERSE 1          // 0 = swap left/right
#include "../inputs/knob.h"

#define LED_PIN   43           // light on the back

namespace board {

Arduino_DataBus *bus = new Arduino_SWSPI(GFX_NOT_DEFINED, TFT_CS, TFT_SCK, TFT_MOSI, GFX_NOT_DEFINED);
Arduino_G *panel = display::create(bus, TFT_RGB);
Arduino_Canvas *canvas = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);   // full frame, sent once per frame

void expWrite(uint8_t bits) {
  Wire.beginTransmission((uint8_t)EXP_ADDR);
  Wire.write(bits);
  if (Wire.endTransmission() != 0) Serial.println("display power chip not found");
}

void begin() {
  // Power off first: the chip keeps its state through a restart, and the
  // display only starts reliably from the beginning. Pins that are read stay high.
  Wire.begin(EXP_SDA, EXP_SCL);
  expWrite(0xFF & ~(EXP_POWER | EXP_RESET));
  delay(150);
  expWrite(0xFF & ~EXP_RESET);
  delay(100);
  expWrite(0xFF);
  delay(120);

  if (!canvas->begin()) Serial.println("display init failed");
  canvas->fillScreen(0);
  canvas->flush();
  ledcAttach(TFT_BL, 5000, 8);
  ledcWrite(TFT_BL, TFT_BRIGHTNESS);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  knob::begin();
}

int takeClicks() { return knob::takeClicks(); }

bool takePress() {
  if (Wire.requestFrom((uint8_t)EXP_ADDR, (uint8_t)1) != 1) return false;
  return knob::takePress(!(Wire.read() & EXP_PRESS));
}

bool update(bool mayTurn) { return false; }   // nothing to read: the knob works by interrupt
int wantedLane() { return -1; }               // the knob steers by clicks
int batteryPercent() { return -1; }           // no battery to measure

void show() { canvas->flush(); }

}  // namespace board

Arduino_GFX *gfx = board::canvas;
