#pragma once
// What is drawn on top of the city while it is played.
#include "../hud.h"
#include "../sprites.h"
#include "canvas.h"
#include "things.h"
#include "map.h"

namespace world {

uint8_t showClock = 0;       // settings: 0 = off, 1 = on
uint8_t smallMap = 1;

// Red and blue light at the edge of the screen, on the side a police car is. The
// closer it is, the wider. Around the whole edge: about to be caught.
void drawArc(int mid, int half, uint8_t col) {   // 256 = all around, 0 = up, then clockwise
  static int16_t rim[256][2];
  static int madeW = 0, madeH = 0;
  if (madeW != W || madeH != H) {
    for (int i = 0; i < 256; i++) {
      const float sx = sinf(i * FULL_TURN / 256), sy = -cosf(i * FULL_TURN / 256);
#if SCREEN_ROUND
      rim[i][0] = (int16_t)lroundf(sx * 116);
      rim[i][1] = (int16_t)lroundf(sy * 116);
#else
      const float rx = (float)(W / 2 - 4), ry = (float)(H / 2 - 4);
      const float tx = fabsf(sx) > 1e-4f ? rx / fabsf(sx) : 1e6f;
      const float ty = fabsf(sy) > 1e-4f ? ry / fabsf(sy) : 1e6f;
      const float k = tx < ty ? tx : ty;
      rim[i][0] = (int16_t)lroundf(sx * k);
      rim[i][1] = (int16_t)lroundf(sy * k);
#endif
    }
    madeW = W; madeH = H;
  }
  const int rpx = max(2, 2 * H / 240);
  for (int i = mid - half; i <= mid + half; i++) {
    const int x = W / 2 + rim[i & 255][0], y = H / 2 + rim[i & 255][1];
    rect(x - rpx, y - rpx, x + rpx + 1, y + rpx + 1, col, -1);
  }
}
void drawSirens() {
  const bool now = blink(), wasHit = copHits && hitLeft > HIT_EVERY - 1.2f;
  if (caughtFor > 0 || held > 0.25f || wasHit) {
    drawArc(64, 64, now ? C_TAIL : C_SIREN);
    drawArc(192, 63, now ? C_SIREN : C_TAIL);
  } else {
    for (int i = COP0; i < BODIES; i++) if (bodies[i].mode == CHASES) {
      const float dx = bodies[i].x - me.x, dy = bodies[i].y - me.y, d = sqrtf(dx * dx + dy * dy);
      if (d >= 3) continue;
      const int at = (int)((atan2f(dy, dx) - me.camH) * 256 / FULL_TURN) & 255;
      drawArc(at, 4 + (int)((3 - d) * 6), now != (bool)(i & 1) ? C_TAIL : C_SIREN);
    }
  }
  if (wasHit && caughtFor <= 0) drawSprite(copHits == 1 ? SPR_HIT_1 : SPR_HIT_2, 68);
}

void drawCaught() {        // a band across the middle (400x240 logical canvas)
  const int top = SCREEN_H / 2 - 28, high = 64;
  const uint16_t edge = blink() ? C(0xff2a2a) : C(0x2f6bff);
  gfx->fillRect(0, top, SCREEN_W, high, hud::EDGE);
  gfx->fillRect(0, top, SCREEN_W, 2, edge);
  gfx->fillRect(0, top + high - 2, SCREEN_W, 2, edge);
  drawSprite(SPR_CITY_CAUGHT, top + (lost ? 22 : 32));
  if (!lost) return;
  char number[8];
  snprintf(number, sizeof number, "-%d", lost);
  hud::drawCoins(number, SCREEN_W / 2 - hud::coinsWidth(number) / 2, top + 50);
}

void drawStars() {
  for (int i = 0; i < MAX_STARS; i++) {
    const bool on = i < stars, fresh = on && starNew > 0 && i >= starFrom;             // a new one is bigger and blinks
    const bool going = i == stars - 1 && starLeft < 3 && ((int)(starLeft * 6) & 1);    // the next one to go blinks too
    const bool white = fresh && ((int)(starNew * 10) & 1);
    hud::drawStar(i, !on || going ? hud::STAR_OFF : white ? C(0xffffff) : hud::STAR_ON, fresh);
  }
}

void drawHud() {
  gfx = &canvas;
  if (showClock) {         // at the very top
    char clock[8];
    snprintf(clock, sizeof clock, "%02d:%02d", (int)minutes / 60, (int)minutes % 60);
    hud::print(clock, SCREEN_W / 2 - 5 * hud::LETTER_W / 2 + 1, 6, C(0xffffff));
  }
  if (smallMap) drawSmallMap();
  drawSirens();
  drawStars();
  hud::drawCoins(coins, coinPop > 0.9f);
  if (coinPop > 0) {       // what was just picked up rises below the row
    char number[8];
    snprintf(number, sizeof number, "+%d", coinsNew);
    hud::print(number, SCREEN_W - hud::inset() + 2 - (int)strlen(number) * hud::LETTER_W, 47 - (int)((1.2f - coinPop) * 3), C(0xffffff));
  }
  if (caughtFor > 0) drawCaught();
}

}  // namespace world
