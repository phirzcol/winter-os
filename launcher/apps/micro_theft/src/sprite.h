#pragma once
// Pre-rendered images (logo and text) stored in flash as RGB565.
#include "gfxutil.h"

#define SPRITE_KEY 0xF81F   // transparent colour in keyed sprites
const int SPRITE_SCREEN_W = 240;   // the images are placed for a screen this wide

struct Sprite {
  int16_t x, y, w, h;     // position as rendered (x on a SPRITE_SCREEN_W wide screen, y relative to dy)
  const uint16_t *px;
  bool keyed;             // true: SPRITE_KEY pixels are transparent
};

// Draws the image at the same distance from the middle of the screen on any width.
inline void drawSprite(const Sprite &s, int16_t dy = 0, int16_t dx = 0) {
  int16_t x = s.x + dx + screen::cx - SPRITE_SCREEN_W / 2;
  if (s.keyed)
    gfx->draw16bitRGBBitmapWithTranColor(x, s.y + dy, (uint16_t *)s.px, SPRITE_KEY, s.w, s.h);
  else
    gfx->draw16bitRGBBitmap(x, s.y + dy, (uint16_t *)s.px, s.w, s.h);
}
