#pragma once
// Lets the menus and the HUD draw into the picture of the city. They use 16-bit
// colors; every one becomes the nearest color of the city's table that is always
// the same, day and night.
#include "scene.h"

namespace world {

uint8_t nearest[1024];   // 3 bits red, 4 bits green, 3 bits blue -> place in the color table
inline int nearestKey(uint16_t c) { return (c >> 13) << 7 | (c >> 7 & 15) << 3 | (c >> 2 & 7); }

void makeNearest() {
  uint8_t place[64];
  uint32_t color[64];
  int n = 0;
  auto use = [&](uint8_t p, uint32_t c) {
    place[n] = p;
    color[n++] = c;
  };
  for (int i = 0; i < C_END - C_PINK; i++) {
    const int p = C_PINK + i;
    if (p != C_PALM && p != C_PALMF && p != C_POLE && p != C_LAMP) use(p, FIXED_COLORS[i]);
  }
  for (int i = 0; i < P_COLORS; i++) use(P_SLOT[i], P_RGB[i]);
  for (int i = 0; i < 1024; i++) {
    const int r = (i >> 7) * 32 + 16, g = (i >> 3 & 15) * 16 + 8, b = (i & 7) * 32 + 16;
    int best = INT32_MAX;
    for (int k = 0; k < n; k++) {
      const int dr = r - (int)(color[k] >> 16), dg = g - (int)(color[k] >> 8 & 255), db = b - (int)(color[k] & 255);
      const int d = 3 * dr * dr + 5 * dg * dg + 2 * db * db;
      if (d >= best) continue;
      best = d;
      nearest[i] = place[k];
    }
  }
  while (n--) nearest[nearestKey(C(color[n]))] = place[n];   // a color of the table is itself
}

class Canvas : public Arduino_GFX {
 public:
  Canvas() : Arduino_GFX(W, H) {}
  bool begin(int32_t speed = GFX_NOT_DEFINED) override { return true; }
  void writePixelPreclipped(int16_t x, int16_t y, uint16_t c) override { fb[y * W + x] = nearest[nearestKey(c)]; }
  void writeFillRectPreclipped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) override {
    for (uint8_t *p = fb + y * W + x; h > 0; h--, p += W) memset(p, nearest[nearestKey(c)], w);
  }
  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) override { writeFillRect(x, y, w, 1, c); }
  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) override { writeFillRect(x, y, 1, h, c); }
} canvas;

}  // namespace world
