#pragma once
// Display: GC9A01, round, 240 x 240 px, SPI.
#include <Arduino_GFX_Library.h>

#define SCREEN_W     240
#define SCREEN_H     240
#define SCREEN_ROUND 1                     // 1 = the corners are cut off
#define SCREEN_SHAPE       screen::BIG     // the layout the screens use on it (screen::Shape in gfxutil.h)
#define SCREEN_SHAPE_LYING screen::BIG     // and when it is turned onto its side

namespace display {

// The driver for this display on the given bus. `rst` is its reset pin.
inline Arduino_GFX *create(Arduino_DataBus *bus, int8_t rst) {
  return new Arduino_GC9A01(bus, rst, 0, true);
}

}  // namespace display
