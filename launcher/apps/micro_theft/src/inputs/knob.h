#pragma once
// A rotary encoder with a push button, shared by the boards that have one.
// Turning is counted by interrupt, one click per detent.
//
// The board file defines these before it includes this file:
//   ENC_CLK, ENC_DT   the two pins of the encoder
//   ENC_STEPS         signal changes per detent: 4, or 2 for a knob that rests on every half cycle
//   ENC_REVERSE       1 = swap left/right
// It reads the button itself, because that is not on a pin on every board.
#include <Arduino.h>

namespace knob {

DRAM_ATTR static const int8_t QENC[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
volatile int32_t delta = 0;
static volatile uint8_t state = 0;

void IRAM_ATTR onChange() {
  static int8_t acc = 0;
  state = ((state << 2) | (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT)) & 0x0F;
  int8_t s = QENC[state];
  if (s == 0) return;
  acc += s;
  if (acc >= ENC_STEPS) { delta++; acc = 0; }
  if (acc <= -ENC_STEPS) { delta--; acc = 0; }
  uint8_t now = state & 3;
  if (ENC_STEPS == 2 && (now == 0 || now == 3)) acc = 0;   // at rest: drop what is left of a bounce
}

void begin() {
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT, INPUT_PULLUP);
  state = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  attachInterrupt(digitalPinToInterrupt(ENC_CLK), onChange, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_DT), onChange, CHANGE);
}

// Clicks since the last call, left (-) or right (+).
int takeClicks() {
  noInterrupts();
  int32_t d = delta;
  delta = 0;
  interrupts();
  return ENC_REVERSE ? -d : d;
}

// True once for every press. `down` tells whether the button is down right now.
bool takePress(bool down) {
  static bool was = false;
  static uint32_t tLast = 0;
  bool pressed = down && !was && millis() - tLast > 200;
  if (pressed) tLast = millis();
  was = down;
  return pressed;
}

}  // namespace knob
