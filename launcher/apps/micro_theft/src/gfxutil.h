#pragma once
// Small drawing helpers on top of Arduino_GFX: colours, curves, leaves, stars.
#include <Arduino_GFX_Library.h>
#include <math.h>

extern Arduino_GFX *gfx;

#ifndef SCREEN_W
#error "Include src/board.h first: the display file of the board sets the screen size."
#endif

// The screen the frame is drawn on, as the display file describes it. Screens
// center themselves on cx and fill w x h. These are variables, so a board
// whose screen can be turned can swap them between frames.
namespace screen {
const int LONG_SIDE = SCREEN_W > SCREEN_H ? SCREEN_W : SCREEN_H;   // for tables with one entry per row
int w = SCREEN_W, h = SCREEN_H;   // size in px
int cx = w / 2, cy = h / 2;       // center
bool isRound = SCREEN_ROUND;      // the corners are cut off
bool lying = false;               // turned onto its side

// A board whose screen can be turned calls this when it is turned.
inline void turn(bool ontoItsSide) {
  lying = ontoItsSide;
  w = lying ? SCREEN_H : SCREEN_W;
  h = lying ? SCREEN_W : SCREEN_H;
  cx = w / 2;
  cy = h / 2;
}

// Which layout a screen gets: every table of positions has one entry per layout.
// BIG is made for 240 px or more in both directions. The two others are for a
// smaller screen: PORTRAIT stands upright, LANDSCAPE lies on its side. The
// display file names the layout for each way the display can be held, so a
// new display either uses one of these or adds its own.
enum Shape : uint8_t { BIG, PORTRAIT, LANDSCAPE };
inline Shape shape() { return lying ? SCREEN_SHAPE_LYING : SCREEN_SHAPE; }
}

// 0xRRGGBB -> RGB565
constexpr uint16_t C(uint32_t h) {
  return ((h >> 8) & 0xF800) | ((h >> 5) & 0x07E0) | ((h >> 3) & 0x001F);
}

inline uint32_t mixRGB(uint32_t a, uint32_t b, float t) {
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  uint32_t out = 0;
  for (int s = 16; s >= 0; s -= 8) {
    int ca = (a >> s) & 255, cb = (b >> s) & 255;
    out |= (uint32_t)(ca + (cb - ca) * t + 0.5f) << s;
  }
  return out;
}
inline uint16_t mix(uint32_t a, uint32_t b, float t) { return C(mixRGB(a, b, t)); }

// The same in whole numbers, t from 0 to 256: for colors worked out in every
// frame, on chips without float hardware.
inline uint32_t blendRGB(uint32_t a, uint32_t b, int t) {
  uint32_t rb = a & 0xff00ff, g = a & 0x00ff00;
  rb += (((b & 0xff00ff) - rb) * t) >> 8;
  g += (((b & 0x00ff00) - g) * t) >> 8;
  return (rb & 0xff00ff) | (g & 0x00ff00);
}

struct Stop { float o; uint32_t c; };
inline uint32_t gradRGB(const Stop *s, int n, float t) {
  if (t <= s[0].o) return s[0].c;
  for (int i = 1; i < n; i++)
    if (t <= s[i].o) return mixRGB(s[i - 1].c, s[i].c, (t - s[i - 1].o) / (s[i].o - s[i - 1].o));
  return s[n - 1].c;
}

inline void qpt(float x0, float y0, float cx, float cy, float x1, float y1, float t, float &ox, float &oy) {
  float u = 1 - t;
  ox = u * u * x0 + 2 * u * t * cx + t * t * x1;
  oy = u * u * y0 + 2 * u * t * cy + t * t * y1;
}

// A thick quadratic curve, drawn as a row of filled circles.
inline void thickQuad(float x0, float y0, float cx, float cy, float x1, float y1, float w, uint16_t col) {
  float len = fabsf(x1 - x0) + fabsf(y1 - y0);
  int n = max(6, (int)(len / 3));
  int r = max(1, (int)(w / 2 + 0.5f));
  for (int i = 0; i <= n; i++) {
    float px, py;
    qpt(x0, y0, cx, cy, x1, y1, (float)i / n, px, py);
    gfx->fillCircle((int16_t)px, (int16_t)py, r, col);
  }
}

// A leaf between two quadratic curves that share start and end points.
inline void leaf(float x0, float y0, float ax, float ay, float bx, float by, float x1, float y1, uint16_t col, int n = 6) {
  float pa[2], pb[2], qa[2], qb[2];
  qpt(x0, y0, ax, ay, x1, y1, 0, pa[0], pa[1]);
  qpt(x0, y0, bx, by, x1, y1, 0, pb[0], pb[1]);
  for (int i = 1; i <= n; i++) {
    float t = (float)i / n;
    qpt(x0, y0, ax, ay, x1, y1, t, qa[0], qa[1]);
    qpt(x0, y0, bx, by, x1, y1, t, qb[0], qb[1]);
    gfx->fillTriangle(pa[0], pa[1], qa[0], qa[1], pb[0], pb[1], col);
    gfx->fillTriangle(qa[0], qa[1], qb[0], qb[1], pb[0], pb[1], col);
    pa[0] = qa[0]; pa[1] = qa[1]; pb[0] = qb[0]; pb[1] = qb[1];
  }
}

// Side view palm: trunk from (bx,by), crown leaning by `lean`, height h, scale k.
inline void palm(float bx, float by, float lean, float h, uint16_t col, float k) {
  float tx = bx + lean, ty = by - h;
  thickQuad(bx, by, bx + lean * 0.2f, by - h * 0.55f, tx, ty, 6 * k, col);
  for (int i = 0; i < 7; i++) {
    float a = -PI + (i / 6.0f) * PI + (lean > 0 ? 0.15f : -0.15f);
    float L = (30 + (i % 2) * 7) * k;
    float ca = cosf(a), sa = sinf(a);
    float ex = tx + ca * L, ey = ty + sa * L * 0.55f + L * 0.35f * fabsf(ca);
    float mx = tx + ca * L * 0.5f, my = ty + sa * L * 0.5f;
    leaf(tx, ty, mx, my - 9 * k, mx, my - 2, ex, ey, col);
  }
  gfx->fillCircle(tx, ty + 3, max(1, (int)(4 * k)), col);
}

// Palm seen from above: 8 leaves around a dot.
inline void topPalm(float cx, float cy, uint16_t col, uint16_t dot) {
  for (int i = 0; i < 8; i++) {
    float a = i * TWO_PI / 8 + 0.2f;
    leaf(cx, cy, cx + cosf(a + 0.3f) * 12, cy + sinf(a + 0.3f) * 12,
         cx + cosf(a - 0.3f) * 12, cy + sinf(a - 0.3f) * 12,
         cx + cosf(a) * 18, cy + sinf(a) * 18, col, 4);
  }
  gfx->fillCircle(cx, cy, 2, dot);
}

inline void star(float cx, float cy, float r, uint16_t col) {
  // The directions of the ten corners, worked out before: a row of stars is drawn
  // in every frame, also on chips without float hardware.
  static const float DX[10] = {0, 0.5878f, 0.9511f, 0.9511f, 0.5878f, 0, -0.5878f, -0.9511f, -0.9511f, -0.5878f};
  static const float DY[10] = {-1, -0.8090f, -0.3090f, 0.3090f, 0.8090f, 1, 0.8090f, 0.3090f, -0.3090f, -0.8090f};
  float px[10], py[10];
  for (int i = 0; i < 10; i++) {
    float q = (i % 2) ? r * 0.45f : r;
    px[i] = cx + DX[i] * q;
    py[i] = cy + DY[i] * q;
  }
  for (int i = 0; i < 10; i++) {
    int j = (i + 1) % 10;
    gfx->fillTriangle(cx, cy, px[i], py[i], px[j], py[j], col);
  }
}

// Filled star with a dark outline.
inline void outlinedStar(float cx, float cy, float r, uint16_t col, uint16_t edge) {
  star(cx, cy, r + 2, edge);
  star(cx, cy, r, col);
}

// A band of thin lines along the edge of the screen: rings on a round screen,
// a frame on any other.
inline void edgeGlow(int thick, uint16_t col) {
  if (screen::isRound) {
    int r = min(screen::cx, screen::cy);
    for (int i = 1; i <= thick; i++) gfx->drawCircle(screen::cx, screen::cy, r - i, col);
  } else {
    for (int i = 0; i < thick; i++) gfx->drawRect(i, i, screen::w - 2 * i, screen::h - 2 * i, col);
  }
}

// A solid band along the edge of the screen, its left and right half in two colors.
inline void edgeHalves(int thick, uint16_t left, uint16_t right) {
  if (screen::isRound) {
    int r = min(screen::cx, screen::cy) - 1, in = r - thick + 1;
    gfx->fillArc(screen::cx, screen::cy, r, in, 90, 270, left);
    gfx->fillArc(screen::cx, screen::cy, r, in, 270, 360, right);
    gfx->fillArc(screen::cx, screen::cy, r, in, 0, 90, right);
  } else {
    int side = screen::h - 2 * thick, rest = screen::w - screen::cx;
    gfx->fillRect(0, 0, screen::cx, thick, left);
    gfx->fillRect(0, screen::h - thick, screen::cx, thick, left);
    gfx->fillRect(0, thick, thick, side, left);
    gfx->fillRect(screen::cx, 0, rest, thick, right);
    gfx->fillRect(screen::cx, screen::h - thick, rest, thick, right);
    gfx->fillRect(screen::w - thick, thick, thick, side, right);
  }
}

// Battery level in percent as a small battery, 22 x 11 px, (x, y) at its top left.
inline void batteryIcon(int x, int y, int percent) {
  gfx->fillRoundRect(x, y, 20, 11, 2, C(0xffffff));
  gfx->fillRect(x + 20, y + 3, 2, 5, C(0xffffff));
  gfx->fillRect(x + 2, y + 2, 16, 7, C(0x0a0014));
  gfx->fillRect(x + 3, y + 3, 14 * percent / 100, 5, percent > 20 ? C(0x3ef0ff) : C(0xff2a40));
}

// Index i brought back into 0..n-1. It goes around at both ends, so a menu
// continues at the top after its last item.
inline int wrapIndex(int i, int n) { return ((i % n) + n) % n; }
