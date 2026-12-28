#pragma once
// Intro: sunset, moving grid, four palms walking along the outer grid lines, logo.
#include "config.h"
#include "gfxutil.h"
#include "sprites.h"

namespace intro {

// The scene, one entry per screen shape (screen::Shape).
struct Scene {
  int16_t horizon;       // screen row of the horizon
  int16_t sunY, sunR;    // middle row and radius of the sun
  float palm;            // palm size
  const Sprite *logo;
  int16_t logoY;         // middle row of the logo
  int16_t pressY;        // row of "press to start"
};
const Scene SCENES[3] = {
  {166, 118, 46, 1, &SPR_LOGO, 120, 212},       // BIG
  {166, 118, 46, 1, &SPR_LOGO_S, 100, 212},     // PORTRAIT
  {93, 55, 34, 0.56f, &SPR_LOGO_S, 56, 120},    // LANDSCAPE
};
const int MAX_SUN_R = 46;           // the largest sun radius above
const float QEND = 0.75f;           // palms leave the screen at this depth

Scene sc = SCENES[0];               // the scene in use, set by layout()
uint16_t skyRow[screen::LONG_SIDE];   // used down to the horizon
uint16_t sunRow[MAX_SUN_R * 2 + 1];
float T = 0;

// Picks the scene for the screen and fills its color tables. Call it again
// when the shape of the screen changes.
void layout() {
  sc = SCENES[screen::shape()];
  const float k = (float)sc.sunR / MAX_SUN_R;
  static const Stop sky[] = {{0, 0x2b0057}, {0.6f, 0xff3ea5}, {1, 0xff9a3e}};
  for (int y = 0; y < sc.horizon; y++) skyRow[y] = C(gradRGB(sky, 3, (float)y / sc.horizon));
  for (int i = 0; i <= sc.sunR * 2; i++) {
    int y = sc.sunY - sc.sunR + i;
    uint16_t c = mix(0xffe066, 0xff5e9a, (float)i / (sc.sunR * 2));
    for (int s = 0; s < 5; s++) {   // stripes across the lower half
      int ys = sc.sunY + (int)((6 + s * 8) * k), th = max(1, (int)((1.5f + s * 0.8f) * k + 0.5f));
      if (y >= ys && y < ys + th) c = C(0xff5ea8);
    }
    sunRow[i] = c;
  }
}

void init() { layout(); }

void reset() { T = 0; }

inline float ground() { return screen::h - sc.horizon; }   // rows below the horizon
inline float rowY(float q) { return sc.horizon + ground() * q * q; }
inline float lineX(int i, float y) { return screen::cx + i * 8 + i * 52 * (y - sc.horizon) / ground(); }

// Sunset, moving grid and palms; shared by the intro and the start menu.
void renderScene(float dt) {
  T += dt;
  for (int y = 0; y < sc.horizon; y++) gfx->writeFastHLine(0, y, screen::w, skyRow[y]);
  for (int i = 0; i <= sc.sunR * 2; i++) {
    int dy = i - sc.sunR, y = sc.sunY + dy;
    if (y >= sc.horizon) break;
    int half = (int)sqrtf((float)(sc.sunR * sc.sunR - dy * dy));
    gfx->writeFastHLine(screen::cx - half, y, half * 2, sunRow[i]);
  }

  const uint16_t pink = C(0xff3ea5);
  gfx->fillRect(0, sc.horizon, screen::w, screen::h - sc.horizon, C(0x14002e));
  for (int i = -12; i <= 12; i++) gfx->drawLine(screen::cx + i * 8, sc.horizon, lineX(i, screen::h), screen::h, pink);
  float o = fmodf(T * INTRO_SPEED, 1.0f);
  for (int k = 0; k < 6; k++) {
    float y = rowY((k + o) / 5);
    if (y <= screen::h) gfx->writeFastHLine(0, (int)y, screen::w, pink);
  }

  // Four palms: two depths x two sides, far ones first.
  float base = fmodf(T * INTRO_SPEED / 5, QEND);
  float qs[2] = {base, fmodf(base + QEND / 2, QEND)};
  if (qs[0] > qs[1]) { float t = qs[0]; qs[0] = qs[1]; qs[1] = t; }
  for (int p = 0; p < 2; p++) {
    float q = qs[p], t = q / QEND, y = rowY(q);
    uint32_t col = mixRGB(0x5a1450, 0x1a0428, min(1.0f, t * 2));
    if (q < 0.06f) col = mixRGB(0xff8a50, col, q / 0.06f);   // fade in at the horizon
    for (int side = -1; side <= 1; side += 2)
      palm(lineX(side * 6, y), y, side * (4 + 10 * t) * sc.palm, (46 + 130 * t) * sc.palm, C(col), (0.6f + 1.1f * t) * sc.palm);
  }

}

void render(float dt) {
  renderScene(dt);
  drawSprite(*sc.logo, sc.logoY);
  if (T > 1.2f && ((int)(T * 2) % 2 == 0)) drawSprite(SPR_PRESS_START, sc.pressY);
}

}  // namespace intro
