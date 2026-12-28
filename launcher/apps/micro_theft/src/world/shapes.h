#pragma once
// Draws single things into the scene: cars, palms, posts and discs. Everything is
// hidden behind nearer walls.
#include "scene.h"
#include "roadside.h"

namespace world {

// ---------- The eye ------------------------------------------------------------------
struct Eye {
  float x, y, c, s;                        // place and direction of the camera
  int32_t X, Y, C, S;                      // the same: place in 1/4096 cell, direction 2.14
} eye;
const int CAMH16 = (int)(CAMH * 65536);    // its height, 16.16

void placeEye() {
  eye.x = me.camX;
  eye.y = me.camY;
  eye.c = cosf(me.camH);
  eye.s = sinf(me.camH);
  eye.X = (int32_t)(eye.x * 4096);
  eye.Y = (int32_t)(eye.y * 4096);
  eye.C = lroundf(eye.c * 16384);
  eye.S = lroundf(eye.s * 16384);
}
// A place in the world, seen from the camera: how far to the side and how far ahead.
inline void toView(int32_t wx, int32_t wy, int32_t &x, int32_t &z) {
  const int32_t rx = wx - eye.X, ry = wy - eye.Y;
  x = (ry * eye.C - rx * eye.S) >> 14;
  z = (rx * eye.C + ry * eye.S) >> 14;
}
inline int groundRowAt(int32_t z) { return HORIZON + CAMH16 / 16 * F / z; }
inline bool blink() { return (int)(me.t * 6) & 1; }   // red or blue

// ---------- Flat shapes ----------------------------------------------------------------
// z8: the distance, 8.8. With -1 a shape is in front of everything.
int16_t edgeL[MAX_H], edgeR[MAX_H];
HOT void quad(const int *px, const int *py, uint8_t col, int z8) {   // four corners
  int y0 = H, y1 = -1;
  for (int i = 0; i < 4; i++) {
    y0 = min(y0, py[i]);
    y1 = max(y1, py[i]);
  }
  y0 = max(y0, 0);
  y1 = min(y1, H - 1);
  if (y0 > y1) return;
  for (int y = y0; y <= y1; y++) {
    edgeL[y] = W;
    edgeR[y] = -1;
  }
  for (int i = 0; i < 4; i++) {
    int ax = px[i], ay = py[i], bx = px[(i + 1) & 3], by = py[(i + 1) & 3];
    if (ay > by) {
      std::swap(ax, bx);
      std::swap(ay, by);
    }
    if (by < 0 || ay >= H) continue;
    if (ay == by) {
      edgeL[ay] = min<int>(edgeL[ay], min(ax, bx));
      edgeR[ay] = max<int>(edgeR[ay], max(ax, bx));
      continue;
    }
    const int32_t f = (bx - ax) * 65536 / (by - ay);
    int32_t v = ax * 65536 + 32768;
    int y = ay;
    if (y < 0) {
      v += f * -y;
      y = 0;
    }
    for (; y <= min(by, H - 1); y++, v += f) {
      const int x = v >> 16;
      if (x < edgeL[y]) edgeL[y] = x;
      if (x > edgeR[y]) edgeR[y] = x;
    }
  }
  for (int y = y0; y <= y1; y++) {
    const int a = max<int>(edgeL[y], 0), b = min<int>(edgeR[y], W - 1);
    uint8_t *p = fb + y * W;
    for (int x = a; x <= b; x++) if (wallZ[x] > z8) p[x] = col;
  }
}
void rect(int x0, int y0, int x1, int y1, uint8_t c, int z8) {   // x1 and y1 are not part of it
  x0 = max(x0, 0);
  x1 = min(x1, W);
  y0 = max(y0, 0);
  y1 = min(y1, H);
  if (y1 <= y0) return;
  for (int x = x0; x < x1; x++) if (wallZ[x] > z8) vline(x, y0, y1, c);
}
HOT void disc(int cx, int cy, int rx, int ry, uint8_t col, int z8) {   // a filled ellipse
  if (rx < 1 || ry < 1) {
    rect(cx - rx, cy - ry, cx + rx + 1, cy + ry + 1, col, z8);
    return;
  }
  for (int i = -rx; i <= rx; i++) {
    const int x = cx + i, h = halfDisc[28 + i * 28 / (rx + 1)] * (2 * ry + 1) / 56;
    if (x < 0 || x >= W || wallZ[x] <= z8) continue;
    const int a = max(0, cy - h), b = min(H, cy + h + 1);
    if (a < b) vline(x, a, b, col);
  }
}

// ---------- Cars -------------------------------------------------------------------------
// A car is two boxes that can be seen from any side.
struct Paint { uint8_t body, side, roof; };
const Paint PAINTS[] = {                                // the player, traffic, police
  {C_PINK, C_PINKD, C_ROOF}, {C_BLUE, C_BLUED, C_BLUE}, {C_LILAC, C_LILACD, C_LILAC},
  {C_MINT, C_MINTD, C_MINT}, {C_YEL, C_YELD, C_YEL}, {C_WHITE, C_ICE, C_WHITE}};
typedef int8_t Face[4][3];                              // corners: side, along, up, in half px of the driving game
const int HALF_PX = 200;                                // half a px in cells, 16.16
struct CarView {
  int32_t ox, oz, fxu, fzu;                             // place and direction as the camera sees them
  int z8;
};

// One side of a car, if the camera can see it.
HOT bool face(const CarView &o, const Face &v, uint8_t col, bool always = false) {
  int X[4], Y[4], area = 0;
  for (int i = 0; i < 4; i++) {
    const int32_t x = o.ox + v[i][0] * o.fzu + v[i][1] * o.fxu, z = max<int32_t>(3932, o.oz - v[i][0] * o.fxu + v[i][1] * o.fzu);
    X[i] = (x * F + W / 2 * z) / z;
    Y[i] = ((CAMH16 - v[i][2] * HALF_PX) * F + HORIZON * z) / z;
  }
  for (int i = 0; i < 4; i++) area += X[i] * Y[(i + 1) & 3] - X[(i + 1) & 3] * Y[i];
  if (always || area > 0) quad(X, Y, col, o.z8);
  return area > 0;
}

// The lights on the roof of a police car, the farther one first.
void drawRoofLights(const CarView &o, int fx, int fz, bool siren) {
  for (int sd = 0; sd < 2; sd++) {
    const bool left = (fz > 0) == (sd == 0) ? fx > 0 : fx <= 0;
    const int8_t a = left ? -13 : 1, b = left ? -1 : 13;
    const uint8_t col = !siren ? (left ? C_TAIL : C_BLUED) : left == blink() ? (left ? C_TAIL : C_SIREN) : C_BUMP;
    const Face box[] = {
      {{a, -5, 40}, {a, -12, 40}, {a, -12, 34}, {a, -5, 34}}, {{b, -12, 40}, {b, -5, 40}, {b, -5, 34}, {b, -12, 34}},
      {{a, -12, 40}, {b, -12, 40}, {b, -12, 34}, {a, -12, 34}}, {{b, -5, 40}, {a, -5, 40}, {a, -5, 34}, {b, -5, 34}},
      {{a, -5, 40}, {b, -5, 40}, {b, -12, 40}, {a, -12, 40}}};
    for (auto &side : box) face(o, side, col);
  }
}

// c, s: where the car points to, 2.14.
struct CarLook { bool brakes, police, siren; };
HOT void drawCar(int32_t wx, int32_t wy, int c, int s, const Paint &paint, const CarLook &look) {
  int32_t x, z;
  toView(wx, wy, x, z);
  if (z < 655) return;
  const int fz = (c * eye.C + s * eye.S) >> 14, fx = (s * eye.C - c * eye.S) >> 14;   // its direction as the camera sees it
  const CarView o = {x * 16, z * 16, fx * HALF_PX >> 14, fz * HALF_PX >> 14, (int)(z >> 4) - 26};
  const bool close = z < (quality >= 3 ? 16000 : quality >= 2 ? 12000 : 7000);  // detailed bumpers/wheels/plates farther out on HIGH/ULTRA
  static const Face SHADOW = {{-22, 36, 0}, {22, 36, 0}, {22, -36, 0}, {-22, -36, 0}},
    LEFT = {{-20, 34, 22}, {-20, -34, 22}, {-20, -34, 4}, {-20, 34, 4}}, RIGHT = {{20, -34, 22}, {20, 34, 22}, {20, 34, 4}, {20, -34, 4}},
    REAR = {{-20, -34, 22}, {20, -34, 22}, {20, -34, 4}, {-20, -34, 4}}, FRONT = {{20, 34, 22}, {-20, 34, 22}, {-20, 34, 4}, {20, 34, 4}},
    DECK = {{-20, 34, 22}, {20, 34, 22}, {20, -34, 22}, {-20, -34, 22}},
    TAIL1 = {{-18, -34, 19}, {-10, -34, 19}, {-10, -34, 15}, {-18, -34, 15}}, TAIL2 = {{10, -34, 19}, {18, -34, 19}, {18, -34, 15}, {10, -34, 15}},
    PLATE = {{-6, -34, 14}, {6, -34, 14}, {6, -34, 10}, {-6, -34, 10}}, BUMPER = {{-20, -34, 7}, {20, -34, 7}, {20, -34, 4}, {-20, -34, 4}},
    BRAKE = {{-18, -34, 20}, {18, -34, 20}, {18, -34, 17}, {-18, -34, 17}},
    HEAD1 = {{-18, 34, 18}, {-10, 34, 18}, {-10, 34, 14}, {-18, 34, 14}}, HEAD2 = {{10, 34, 18}, {18, 34, 18}, {18, 34, 14}, {10, 34, 14}},
    CABIN[4] = {{{-14, 2, 34}, {-14, -18, 34}, {-18, -26, 22}, {-18, 14, 22}}, {{14, -18, 34}, {14, 2, 34}, {18, 14, 22}, {18, -26, 22}},
                {{-14, -18, 34}, {14, -18, 34}, {18, -26, 22}, {-18, -26, 22}}, {{14, 2, 34}, {-14, 2, 34}, {-18, 14, 22}, {18, 14, 22}}},
    ROOF = {{-14, 2, 34}, {14, 2, 34}, {14, -18, 34}, {-14, -18, 34}};
  static const Face BAND1 = {{-20, 34, 16}, {-20, -34, 16}, {-20, -34, 10}, {-20, 34, 10}}, BAND2 = {{20, -34, 16}, {20, 34, 16}, {20, 34, 10}, {20, -34, 10}};
  face(o, SHADOW, C_BLACK, true);
  for (int sd = -1; sd <= 1; sd += 2) {
    if (!face(o, sd < 0 ? LEFT : RIGHT, paint.side)) continue;
    if (look.police) face(o, sd < 0 ? BAND1 : BAND2, C_SIREN, true);
    if (!close) continue;
    for (int a = -14; a <= 26; a += 40) {               // wheels
      const int8_t w = sd * 20, front = a, back = a - 12;
      const Face wheel = {{w, front, 10}, {w, back, 10}, {w, back, 0}, {w, front, 0}};
      face(o, wheel, C_BLACK, true);
    }
  }
  if (face(o, REAR, paint.body)) {
    if (close) face(o, BUMPER, C_BUMP, true);
    face(o, TAIL1, C_TAIL, true);
    face(o, TAIL2, C_TAIL, true);
    if (look.brakes) face(o, BRAKE, C_TAIL, true);      // brake light across the back
    if (close) face(o, PLATE, C_PLATE, true);
  }
  if (face(o, FRONT, paint.body)) {
    face(o, HEAD1, C_HEAD, true);
    face(o, HEAD2, C_HEAD, true);
  }
  face(o, DECK, paint.body);
  for (auto &glass : CABIN) face(o, glass, C_GLASS);
  face(o, ROOF, paint.roof);
  if (look.police) drawRoofLights(o, fx, fz, look.siren);
}

// ---------- Posts --------------------------------------------------------------------------
const int PALM_W = 48, PALM_H = 64;
uint8_t palmArt[PALM_W * PALM_H];
void makePalm() {   // drawn once: trunk and leaves
  auto dot = [](float x, float y, float r) {
    for (int j = max(0, (int)(y - r)); j <= min(PALM_H - 1, (int)(y + r)); j++) for (int i = max(0, (int)(x - r)); i <= min(PALM_W - 1, (int)(x + r)); i++)
      if ((i - x) * (i - x) + (j - y) * (j - y) <= r * r + 0.3f) palmArt[j * PALM_W + i] = 1;
  };
  for (int i = 0; i <= 90; i++) {
    const float t = i / 90.0f;
    dot(24 - 5 * t * (1 - t), 14 + 49 * t, 0.9f + 0.7f * t);
  }
  static const float LEAF[8][3] = {   // tip x, y and how high it arches
    {-22, 8, 9}, {22, 8, 9}, {-17, 17, 10}, {17, 17, 10}, {-20, -2, 9}, {20, -2, 9}, {-9, -7, 5}, {10, -7, 5}};
  for (auto &l : LEAF) for (int i = 0; i <= 44; i++) {
    const float t = i / 44.0f;
    dot(24 + l[0] * t, 13 + l[1] * t - l[2] * 4 * t * (1 - t) * 0.6f, 0.4f + 1.9f * t * (1 - t) * 2 * (1 - t * 0.4f));
  }
}

// k: px per cell, 24.8. With `rows` only the top of it, the crown of a palm that fell.
HOT void drawPalm(int sx, int base, int32_t k, int z8, uint8_t col, int rows = PALM_H, int bottom = MAX_H) {
  const int hh = (int)(k * 41 >> 14), ww = hh * PALM_W / PALM_H;   // 0.64 cells high
  if (hh < 3) return;
  const uint32_t stepV = (PALM_H << 16) / hh, stepU = (PALM_W << 16) / max(1, ww);
  const int x0 = sx - ww / 2, y0 = base - hh, ya = max(0, y0), yb = min(min(H, bottom), y0 + hh * rows / PALM_H);
  uint32_t u = 0;
  for (int i = 0; i < ww; i++, u += stepU) {
    const int x = x0 + i;
    if (x < 0 || x >= W || wallZ[x] <= z8) continue;
    const uint8_t *art = palmArt + (u >> 16);
    uint32_t v = (ya - y0) * stepV;
    uint8_t *p = fb + ya * W + x;
    for (int y = ya; y < yb; y++, p += W, v += stepV) if (art[(v >> 16) * PALM_W]) *p = col;
  }
}
void drawLamp(int sx, int base, int32_t k, int z8) {
  const int hh = k * 36 >> 14, w = max<int>(1, k >> 14), bw = max<int>(2, k * 15 >> 16);
  rect(sx - w / 2, base - hh, sx - w / 2 + w, base, C_POLE, z8);
  rect(sx - bw / 2, base - hh, sx - bw / 2 + bw, base - hh + max<int>(1, k * 5 >> 16), C_LAMP, z8);
}

// A post that falls or lies: the pole as a flat shape from foot to tip, the crown or lamp at the tip.
void drawFallen(const Fallen &f) {
  const float len = f.lamp ? 0.56f : 0.5f, out = sinf(f.a) * len, up = cosf(f.a) * len + 0.012f;
  int32_t x0, z0, x1, z1;
  toView((int32_t)(f.x * 4096), (int32_t)(f.y * 4096), x0, z0);
  toView((int32_t)((f.x + f.dx * out) * 4096), (int32_t)((f.y + f.dy * out) * 4096), x1, z1);
  const int32_t NEAR = 500;
  if (max(z0, z1) < 700 && min(z0, z1) < NEAR) return;
  if (z1 < NEAR) {          // the tip is behind the camera
    const int32_t t = ((z0 - NEAR) << 8) / (z0 - z1);
    x1 = x0 + ((x1 - x0) * t >> 8);
    z1 = NEAR;
  }
  if (z0 < NEAR) {          // the foot is
    const int32_t t = ((z1 - NEAR) << 8) / (z1 - z0);
    x0 = x1 + ((x0 - x1) * t >> 8);
    z0 = NEAR;
  }
  const int up16 = (int)(up * 65536);
  const int sx0 = W / 2 + x0 * F / z0, sy0 = groundRowAt(z0), sx1 = W / 2 + x1 * F / z1, sy1 = HORIZON + (CAMH16 - up16) / 16 * F / z1;
  const int w0 = max<int>(1, 45 * F / z0), w1 = max<int>(1, (f.lamp ? 35 : 28) * F / z1), z8 = max<int>(0, (int)(min(z0, z1) >> 4) - 20);
  const uint8_t col = f.lamp ? C_POLE : z0 > 8192 ? C_PALMF : C_PALM;
  if (abs(sx1 - sx0) > abs(sy1 - sy0)) {
    const int X[4] = {sx0, sx1, sx1, sx0}, Y[4] = {sy0 - w0, sy1 - w1, sy1, sy0};
    quad(X, Y, col, z8);
  } else {
    const int X[4] = {sx0 - w0 / 2, sx0 - w0 / 2 + w0, sx1 - w1 / 2 + w1, sx1 - w1 / 2}, Y[4] = {sy0, sy0, sy1, sy1};
    quad(X, Y, col, z8);
  }
  const int32_t k = (F << 20) / z1;   // px per cell at the tip, 24.8
  if (f.lamp) {
    const int b = max<int>(2, k * 15 >> 16), x = sx1 - b / 2, y = sy1 - b / 3;
    rect(x, y, x + b, y + max(1, b / 3), f.a > 1.2f ? C_POLE : C_LAMP, z8);   // the light goes out
  } else {
    const int hh = k * 41 >> 14;
    drawPalm(sx1, sy1 - hh * 13 / PALM_H + hh, k, z8, col, 36, groundRowAt(z1) + 2);
  }
}

}  // namespace world
