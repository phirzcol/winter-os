#pragma once
// Display: ST7789, 135 x 240 px, SPI. The panel shows a part of the driver's
// larger picture memory, which is what the offsets below are for.
#include <Arduino_GFX_Library.h>

#define SCREEN_W     135                         // as it stands upright
#define SCREEN_H     240
#define SCREEN_ROUND 0                           // 1 = the corners are cut off
#define SCREEN_SHAPE       screen::PORTRAIT      // the layout the screens use on it (screen::Shape in gfxutil.h)
#define SCREEN_SHAPE_LYING screen::LANDSCAPE     // and when it is turned onto its side

namespace display {

// The driver for this display on the given bus. `rst` is its reset pin.
inline Arduino_GFX *create(Arduino_DataBus *bus, int8_t rst) {
  return new Arduino_ST7789(bus, rst, 0, true, SCREEN_W, SCREEN_H, 52, 40, 53, 40);
}

}  // namespace display
