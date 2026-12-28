#pragma once
// The map of the island: a small round one while driving, and one that fills the
// screen. Every pixel looks up its place on the island, so no picture is stored.
#include "shapes.h"
#include "coins.h"

namespace world {

inline int mapX()  { return 36 * W / SCREEN_W; }
inline int mapY()  { return 58 * H / SCREEN_H; }
inline int mapR()  { return 25 * H / SCREEN_H; }
inline float mapPx() { return 4.0f * (float)H / (float)SCREEN_H; }

struct MapView {
  int cx, cy, r;                                 // where it is on the screen; r = 0: everywhere
  float px;                                      // px per cell
  float midX, midY;                              // the place in its middle
  float heading;                                 // the direction that is up
};

HOT void drawMapGround(const MapView &m, float c, float s) {
  static const uint8_t NATURE[G_N] = {0, 0, 0, 0, 0, M_GREEN, M_GREEN, M_SEA, M_SEA, M_SHALLOW, C_WHITE, M_SAND, M_SAND};
  static const uint8_t BLOCK_COLORS[4] = {M_GREEN, C_LILAC, C_LILACD, C_MINT};
  uint8_t blockCol[16][16];
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) blockCol[y][x] = BLOCK_COLORS[blockKind(x, y)];
  const float ONE = 33554432.0f, k = ONE / m.px;   // 25 bits below the cell, like the ground of the city
  const int32_t upX = (int32_t)(c * k), upY = (int32_t)(s * k), u0 = (int32_t)(m.midX * ONE), v0 = (int32_t)(m.midY * ONE);
  const int foam = -(int)(300 / m.px);
  for (int y = m.r ? m.cy - m.r : 0; y < (m.r ? m.cy + m.r + 1 : H); y++) {
    const int half = m.r ? halfDisc[28 + (y - m.cy) * 28 / m.r] * m.r / 28 : 0;
#if SCREEN_ROUND
    const int x0 = m.r ? m.cx - half : colTop[y], x1 = m.r ? m.cx + half + 1 : colEnd[y];
#else
    const int x0 = m.r ? m.cx - half : 0, x1 = m.r ? m.cx + half + 1 : W;
#endif
    uint32_t u = (uint32_t)u0 + upX * (m.cy - y) - upY * (x0 - m.cx), v = (uint32_t)v0 + upY * (m.cy - y) + upX * (x0 - m.cx);
    for (uint8_t *p = fb + y * W + x0, *e = fb + y * W + x1; p < e; p++, u -= upY, v += upX) {
      const int kind = (u | v) >> 31 ? DEEP : cells[(v >> 25) << 6 | u >> 25];
      *p = kind < PLOT ? C_BUMP : kind == PLOT ? blockCol[v >> 27][u >> 27] : NATURE[natural(kind, u, v, foam, 0)];
    }
  }
}

HOT void drawMap(const MapView &m) {
  const float c = cosf(m.heading), s = sinf(m.heading);
  drawMapGround(m, c, s);
  const int reach = (m.r ? m.r : W / 2 - 2) - 3;
  auto dot = [&](float x, float y, int size, uint8_t col, uint8_t edge) {
    x -= m.midX;
    y -= m.midY;
    const int a = (int)lroundf((y * c - x * s) * m.px), b = (int)lroundf(-(x * c + y * s) * m.px);
    const int px = m.cx + a, py = m.cy + b, rim = size + (size > 3 ? 2 : 1);
    if (m.r) {
      if (a * a + b * b >= reach * reach) return;
    } else {
      if (px < 2 || px >= W - 2 || py < 2 || py >= H - 2) return;
    }
    if (size < 2) {
      rect(px - 1, py - 1, px + 1 + size, py + 1 + size, col, -1);
      return;
    }
    disc(px, py, rim, rim, edge, -1);
    disc(px, py, size, size, col, -1);
  };
  if (m.px >= 4) {   // the whole island would be full of coins
    const int n = (int)(reach / m.px) + 1, ex = (int)floorf(m.midX), ey = (int)floorf(m.midY);
    for (int y = max(0, ey - n); y <= min(MAP - 1, ey + n); y++) for (int x = max(0, ex - n); x <= min(MAP - 1, ex + n); x++) {
      int32_t a, b;
      int key;
      if (coinAt(x, y, a, b, key)) dot(a / 4096.0f, b / 4096.0f, m.px >= 7, C_YEL, 0);
    }
  }
  for (auto &d : drops) if (d.n) dot(d.x, d.y, 1, C_YEL, 0);
  const int copSize = m.r || m.px < 5 ? 2 : m.px < 9 ? 3 : 4;
  for (int i = COP0; i < BODIES; i++) if (bodies[i].mode == CHASES) dot(bodies[i].x, bodies[i].y, copSize, blink() ? C_TAIL : C_SIREN, C_BLACK);
  dot(me.x, me.y, m.r ? 4 : 7, C_PINK, C_WHITE);   // the player
}

void drawSmallMap() {   // turns with the car
  const int mx = mapX(), my = mapY(), mr = mapR();
  drawMap({mx, my, mr, mapPx(), me.x, me.y, me.camH});
  static int16_t ring[128][2];
  static int madeR = 0;
  if (madeR != mr) {
    for (int i = 0; i < 128; i++) {
      ring[i][0] = (int16_t)lroundf(cosf(i * FULL_TURN / 128) * (mr + 0.6f));
      ring[i][1] = (int16_t)lroundf(sinf(i * FULL_TURN / 128) * (mr + 0.6f));
    }
    madeR = mr;
  }
  for (auto &at : ring) {
    int rx = mx + at[0], ry = my + at[1];
    if (rx >= 0 && rx < W - 1 && ry >= 0 && ry < H - 1) {
      uint8_t *p = fb + ry * W + rx;
      p[0] = p[1] = p[W] = p[W + 1] = C_WHITE;
    }
  }
}

// The big one always has north at the top. Far out the island is in the middle,
// close up the player is.
const int ZOOM_MAX = 8;   // every step is a quarter closer
int zoom = 0;             // 0 = the whole island
float zoomNow = 0;        // follows it smoothly
void openMap() { zoom = zoomNow = 0; }
void zoomMap(int clicks, float dt) {
  zoom = constrain(zoom + clicks, 0, ZOOM_MAX);
  zoomNow += (zoom - zoomNow) * min(1.0f, dt * 9);
}
void drawBigMap() {
  memset(wallZ, 0xff, sizeof wallZ);   // no walls here
  const float toPlayer = min(1.0f, zoomNow / 3);
  drawMap({W / 2, H / 2, 0, (116.0f * H / 240.0f) / LAND_R * powf(1.25f, zoomNow), LAND_X + (me.x - LAND_X) * toPlayer, LAND_Y + (me.y - LAND_Y) * toPlayer, -QUARTER_TURN});
}

}  // namespace world
