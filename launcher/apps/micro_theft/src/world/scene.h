#pragma once
// Draws the city itself: sky, houses and ground.
#include "car.h"
#include "light.h"

namespace world {

uint8_t *fb;                               // the picture that is drawn now
uint16_t wallEnd[MAX_W];                   // first row below the walls, per column (widened for up to 800x480!)
uint16_t wallZ[MAX_W];                     // distance of the nearest wall, 8.8

// ---------- Tables ------------------------------------------------------------------
uint8_t axisU[1024], axisV[1024], groundLut[16][256];
uint8_t skyCol[MAX_HORIZON];               // sky color per row
uint16_t colTop[MAX_W], colEnd[MAX_W];     // first and last row per column
uint8_t halfDisc[57];                      // half the width of a disc with a radius of 28 px, per row
uint8_t skylineH[1024];                    // far houses, for every direction
int16_t tanX[MAX_W];                       // sideways step of the ray per column, 2.14
uint16_t angX[MAX_W];                      // its angle, 1024 = all around
uint32_t zRow[MAX_H];                      // distance of a ground row, 16.16

void makeGround() {
  enum { SW, CURB, ROAD0, ROAD1, CENTER, BLOCK0, BLOCK1, FAR = 8 };   // FAR: the same on the east or south side
  for (int i = 0; i < 1024; i++) {
    const float p = i / 256.0f, m = fabsf(p - 0.5f);
    int c;
    if (p >= 1) c = (int)((p - 1) * 164 / 40) % 3 == 0 ? BLOCK1 : BLOCK0;   // the third of it that has a lane dash
    else if (m > 0.348f) c = SW;
    else if (m > 0.33f) c = CURB;
    else if (m < 0.009f) c = CENTER;
    else c = (int)((p - 0.17f) / 0.0365f) & 1 ? ROAD1 : ROAD0;
    if (p > 0.5f && c < CENTER) c |= FAR;
    axisU[i] = c;
    axisV[i] = c << 4;
  }
  for (int off = 0; off < 16; off++) for (int a = 0; a < 16; a++) for (int b = 0; b < 16; b++) {
    const int u = a & 7, v = b & 7;
    const bool ru = u >= CURB && u <= CENTER, rv = v >= CURB && v <= CENTER, bu = u >= BLOCK0, bv = v >= BLOCK0;
    int g = G_ROAD;
    if (ru && v == SW) g = u == ROAD1 ? G_STRIPE : G_ROAD;
    else if (rv && u == SW) g = v == ROAD1 ? G_STRIPE : G_ROAD;
    else if (ru && bv) g = u == CURB ? G_EDGE : u == CENTER && v == BLOCK1 ? G_DASH : G_ROAD;
    else if (rv && bu) g = v == CURB ? G_EDGE : v == CENTER && u == BLOCK1 ? G_DASH : G_ROAD;
    else if (u == SW || v == SW) g = G_WALK;
    else if (bu && bv) g = (u ^ v) & 1 ? G_PLOT : G_PLOT2;
    // No street on this side: the sidewalk goes on.
    if (rv && !bu && off >> (a & FAR ? 0 : 2) & 1) g = u == SW ? G_WALK : u == CURB ? G_EDGE : g;
    if (ru && !bv && off >> (b & FAR ? 1 : 3) & 1) g = v == SW ? G_WALK : v == CURB ? G_EDGE : g;
    groundLut[off][a | b << 4] = GROUND + g * FADES;
  }
}

void rebuildResolutionTables() {
  for (int y = 0; y < HORIZON; y++) skyCol[y] = (uint8_t)(SKY + (y * 32) / HORIZON);
  for (int x = 0; x < W; x++) {
    const float t = (x - (W - 1) / 2.0f) / F, mid = (W - 1) / 2.0f;
    tanX[x] = (int16_t)lroundf(t * 16384);
    angX[x] = (uint16_t)(int)lroundf(atanf(t) * 1024 / FULL_TURN);
    const int half = (int)ceilf(sqrtf(max(0.0f, (float)(W / 2 * W / 2) - (x - mid) * (x - mid))));
#if SCREEN_ROUND
    colTop[x] = (uint16_t)max(0, H / 2 - half);
    colEnd[x] = (uint16_t)min(H, H / 2 + half);
#else
    (void)half; (void)mid;
    colTop[x] = 0;
    colEnd[x] = (uint16_t)H;
#endif
  }
  for (int y = 0; y < H; y++) zRow[y] = y > HORIZON ? (uint32_t)(CAMH * F / (y - HORIZON) * 65536) : 0xffffffff;
}

void makeTables() {
  makeGround();
  for (int i = 0; i <= 56; i++) halfDisc[i] = (uint8_t)sqrtf((float)(28 * 28 - (i - 28) * (i - 28)));
  uint32_t seed = 7;
  for (int i = 0; i < 1024;) {
    seed = seed * 1664525u + 1013904223u;
    const int w = 6 + (seed >> 8) % 12, h = 4 + (seed >> 16) % 20;
    for (int k = 0; k < w && i < 1024; k++) skylineH[i++] = h;
    if (i < 1024) skylineH[i++] = 0;
  }
  rebuildResolutionTables();
}

// ---------- Houses and sky ----------------------------------------------------------
inline void vline(int x, int y0, int y1, uint8_t c) {
  uint8_t *p = fb + y0 * W + x, *e = fb + y1 * W + x;
  while (p < e) {
    *p = c;
    p += W;
  }
}
inline void vlineIn(int x, int y0, int y1, int a, int e, uint8_t c) {   // the part of a..e that lies in y0..y1
  if (a < y0) a = y0;
  if (e > y1) e = y1;
  if (e > a) vline(x, a, e, c);
}
inline int fadeOf(uint32_t z) {
  /* Scale fog fade smoothly with ZMAX so distant buildings fade cleanly at 10..24 blocks! */
  const int step = (quality >= 3) ? 900 : (quality >= 2) ? 720 : (quality >= 1) ? 580 : 512;
  const int f = ((int)(z >> 8) - 384) / step;
  return f < 0 ? 0 : f > FADES - 1 ? FADES - 1 : f;
}

// Heights in 1/1024 cell.
const int CAM10 = (int)(CAMH * 1024), FLOOR10 = (int)(24 * U * 1024 + 0.5f), ROOF10 = (int)(14 * U * 1024 + 0.5f);
const int HMAX10 = 15 * FLOOR10 + ROOF10 - CAM10;   // the highest house above the camera

// One column of a house: x, from row y0 to y1; z: its distance; s: px per cell, 10.6;
// u: how far along the wall. `foot`: its lower end can be seen.
HOT void wallColumn(int x, int y0, int y1, uint32_t z, int32_t s, int side, uint32_t u, int cx, int cy, int floors, bool foot) {
  const int fade = fadeOf(z);
  const uint32_t h = hash(cy * MAP + cx + 999);
  const bool tower = floors > 5;
  vline(x, y0, y1, WALL + ((h >> 8 & 3) + (tower ? 4 : 0)) * 2 * FADES + side * FADES + fade);
  const int32_t fp = FLOOR10 * s;          // one floor in rows, 16.16
  const int32_t roof = (HORIZON << 16) - (floors * FLOOR10 + ROOF10 - CAM10) * s;
  const int32_t winMinFp = (quality >= 2) ? (3 << 15) : (quality == 1) ? (4 << 15) : (5 << 15);
  if (fp > winMinFp) {
    const uint32_t b = u * 5, in = b & 0xffff;
    /* ULTRA adds crisp vertical center mullions on close windows */
    bool inWin = (in > 14400 && in < 51100);
    if (quality >= 3 && inWin && fp > (14 << 16) && in > 31200 && in < 34300) inWin = false;
    if (inWin) {        // windows
      const uint32_t r = hash(h + (b >> 16) * 7 + side * 131), lights = hash(r + 1);
      const uint8_t dark = DARK + (tower ? FADES : 0) + fade;
      const int32_t skip = (fp * 5) / 24, high = fp / 2;
      int32_t y = roof + ROOF10 * s + skip;
      const int n = tower ? floors : floors - 1;
      const uint8_t sillCol = TRIM + (h >> 10) % 3 * FADES + fade;
      const bool drawSill = (quality >= 2 && fp > (12 << 16));
      for (int k = 0; k < n; k++, y += fp) {
        int a = y >> 16, e = (y + high) >> 16;
        if (a >= y1) break;
        if (e <= y0) continue;
        if (a < y0) a = y0;
        if (e > y1) e = y1;
        if (e <= a) e = a + 1;
        bool isLit = (lights >> k & 1) != 0;
        vline(x, a, e, isLit ? LIT + (r >> (k * 2) & 3) % 3 * FADES + fade : dark);
        if (drawSill && e < y1) fb[e * W + x] = sillCol;
      }
      if (!tower && foot) vlineIn(x, y0, y1, HORIZON + ((CAM10 - 106) * s >> 16), HORIZON + ((CAM10 - 12) * s >> 16), SHOP + fade);
    }
  }
  if (!tower || (h & 3) == 0 || (quality >= 2 && (h & 1) == 0)) {   // neon trim along the roof
    const int a = roof >> 16;
    vlineIn(x, y0, y1, a, a + 1 + (19 * s >> 16), TRIM + (h >> 10) % 3 * FADES + fade);
  }
  const int32_t awnMinFp = (quality >= 2) ? (5 << 16) : (8 << 16);
  if (!tower && foot && fp > awnMinFp) {  // awning over the shops
    const int a = HORIZON + ((CAM10 - 147) * s >> 16);
    vlineIn(x, y0, y1, a, a + 1 + (16 * s >> 16), AWN + fade);
  }
}

// The column of the screen in which the middle of the sun or moon is.
int discColumn(int heading1024) {
  int a = (heading1024 - discDir) & 1023;
  if (a > 511) a -= 1024;
  bool visible = discUp > -discR && abs(a) < 220;
  visible = visible && grayNow < 150;
  return visible ? W / 2 + (int)(F * tanf(-a * FULL_TURN / 1024)) : 9999;
}

HOT void drawSky(int x, int y0, int top, int angle, int discX, int skyline) {   // from row y0 to the houses, which begin at `top`
  const int skyEnd = min(top, HORIZON);
  uint8_t *p = fb + y0 * W + x;
  for (int y = y0; y < skyEnd; y++, p += W) *p = skyCol[y];
  if (rgb[C_STAR] != rgb[SKY]) {   // it is dark enough for stars
    const uint32_t h = hash(angle);
    const int y = (int)(((h >> 8) % 84) * HORIZON / 96);
    if (h % (quality >= 2 ? 5 : 7) == 0 && y >= y0 && y < skyEnd) fb[y * W + x] = C_STAR;
  }
  const int sR = max(6, discR * H / 240);
  const int sUp = discUp * H / 240;
  const int off = x - discX;
  if (off >= -sR && off <= sR) {
    const int mid = HORIZON - sUp, hh = halfDisc[off * 28 / sR + 28] * sR / 28;
    const int stripeStep = max(6, 6 * H / 240);
    for (int y = max(y0, mid - hh); y < min(skyEnd, mid + hh + 1); y++) {
      const int d = y - mid;
      const int d240 = d * 240 / H;
      fb[y * W + x] = discStripes && d240 > 3 && (d - stripeStep / 2) % stripeStep <= max(0, (d240 - 4) / 12 * H / 240)
          ? SUNLINE : SUN + (d + sR) * 8 / (2 * sR + 1);
    }
  }
  const int drift = (int)cloudDrift, clouds = (int)cloudsNow;
  for (int layer = 0; layer < 2; layer++) {   // clouds: far ones, and near ones that move faster and hang higher
    const int q = (layer ? angle * 2 + drift * 3 + 300 : angle + drift) & 1023, grow = clouds - cloudFrom[q] - layer * 60;
    if (grow <= 0) continue;
    const int thick = (cloudHigh[q] * (layer ? 3 : 2) * min(grow, 60) / 120) * H / 240;
    const int low = HORIZON - (cloudLow[q] + layer * 22) * H / 240;
    const int a = max(y0, low - thick), e = min(skyEnd, low), shade = max(a, low - thick / 3);
    if (!thick || e <= a) continue;
    vline(x, a, min(shade, e), C_CLOUD);
    if (e > shade) vline(x, shade, e, C_CLOUDD);
  }
  const int from = max(y0, HORIZON - skyline * H / 240);
  if (from < top) vline(x, from, top, SKYLINE);
}

// For every column of the screen: walks along the ray through the cells and draws
// the houses it meets, from near to far, each one only where it sticks out above
// the ones before. Then the sky above them.
HOT void drawColumns(uint32_t camX, uint32_t camY, int dirX, int dirY, int heading1024) {
  const int discX = discColumn(heading1024);
  int far = 0, farFor = -1;
  for (int x = 0; x < W; x++) {
    const int y00 = colTop[x], yEnd = colEnd[x];
    const int rx = dirX - (dirY * tanX[x] >> 14), ry = dirY + (dirX * tanX[x] >> 14);   // 2.14
    int cx = camX >> 16, cy = camY >> 16;
    const uint32_t dx = rx ? (1u << 30) / (uint32_t)abs(rx) : 0x3fffffff, dy = ry ? (1u << 30) / (uint32_t)abs(ry) : 0x3fffffff;
    uint32_t sx = (uint64_t)(rx < 0 ? camX & 0xffff : 0x10000 - (camX & 0xffff)) * dx >> 16;
    uint32_t sy = (uint64_t)(ry < 0 ? camY & 0xffff : 0x10000 - (camY & 0xffff)) * dy >> 16;
    const int stepX = rx < 0 ? -1 : 1, stepY = ry < 0 ? -1 : 1;
    int top = HORIZON + 1;
    bool first = true, inside = houseAt(cx, cy);   // the camera is in a house: look through it
    wallEnd[x] = HORIZON + 1;
    wallZ[x] = 0xffff;
    for (;;) {
      uint32_t z;
      int side;
      if (sx < sy) {
        z = sx;
        sx += dx;
        cx += stepX;
        side = 0;
      } else {
        z = sy;
        sy += dy;
        cy += stepY;
        side = 1;
      }
      if (z > ZMAX || !onMap(cx, cy)) break;
      const int floors = floorsAt[cy * MAP + cx];
      if (!floors) {
        inside = false;
        continue;
      }
      if (inside) continue;
      if (z < 3000) z = 3000;
      const int32_t s = ((uint32_t)F << 22) / z;                      // px per cell, 10.6
      const int yt = HORIZON - ((floors * FLOOR10 + ROOF10 - CAM10) * s >> 16);
      if (first) {
        top = min<int>(yEnd, HORIZON + (CAM10 * s >> 16) + 1);
        wallEnd[x] = top;
        wallZ[x] = min<uint32_t>(z >> 8, 0xffff);
      }
      if (yt < top) {
        const uint32_t u = side ? camX + (uint32_t)((int64_t)z * rx >> 14) : camY + (uint32_t)((int64_t)z * ry >> 14);
        wallColumn(x, max(yt, y00), top, z, s, side, u & 0xffff, cx, cy, floors, first);
        top = yt;
      }
      first = false;
      if (top <= y00 || HORIZON - (HMAX10 * s >> 16) >= top) break;   // nothing further back can stick out
    }
    if (top <= y00) continue;
    if (farFor != x >> 2) {   // how much city is there, too far away to draw? None out at sea.
      farFor = x >> 2;
      far = 0;
      for (int k = 13; k < 45; k += 4) far += cityAt((int32_t)(camX + rx * k * 4) >> 18, (int32_t)(camY + ry * k * 4) >> 18);
    }
    const int angle = (heading1024 + angX[x]) & 1023;
    drawSky(x, y00, top, angle, discX, far ? skylineH[angle] * (far + 1) / 9 + 1 : 0);
  }
}

// ---------- Ground -------------------------------------------------------------------
#define ALWAYS_INLINE __attribute__((always_inline))   // for what is called once per pixel

// Outside the streets: sea, foam, sand and grass. Places have 25 bits below the cell.
inline ALWAYS_INLINE int fromCorners(const int8_t *q, uint32_t u, uint32_t v) {   // 1/256 cell
  const int fu = u >> 17 & 255, fv = v >> 17 & 255;
  const int a = q[0] * 256 + (q[1] - q[0]) * fu, b = q[65] * 256 + (q[66] - q[65]) * fu;
  return (a * 256 + (b - a) * fv) >> 12;
}
inline ALWAYS_INLINE int natural(int kind, uint32_t u, uint32_t v, int foam0, int foam1) {   // foam: from where to where, 1/256 cell from the coast
  if (kind == DEEP) return G_SEA;
  if (kind == GRASS) return G_PLOT;
  if (kind == SANDY) return G_SAND;
  const int i = (v >> 25) * 65 + (u >> 25), d = fromCorners(shore + i, u, v);
  if (d < foam0) return d < -205 ? G_SEA : G_SHALLOW;
  if (d < foam1) return G_FOAM;
  if (d < foam1 + 14) return G_SAND2;                                  // wet sand
  return fromCorners(green + i, u, v) < 0 ? G_SAND : G_PLOT;
}

struct Waves { int foam0, foam1; uint32_t drift; };

// One row, cell by cell. WALLS: some columns still show a wall in this row.
template <bool WALLS>
HOT void groundRow(int y, uint8_t *p, uint8_t *e, const uint16_t *w, uint32_t u, uint32_t v, int32_t du, int32_t dv, int fade, const Waves &waves) {
  const bool close = (quality >= 3) ? true : (quality >= 2) ? (fade < 3) : (fade < 2);
  const bool wetReflect = (quality >= 2 && fade == 0 && (rainNow > 30 || rgb[C_STAR] != rgb[SKY]));
  while (p < e) {
    const uint32_t u0 = u, v0 = v;
    const int kind = (u | v) >> 31 ? DEEP : cells[(v >> 25) << 6 | u >> 25];
    auto run = [&](auto color) ALWAYS_INLINE {                         // until the next cell begins
      do {
        if (!WALLS || y >= *w) *p = color();
        p++;
        w++;
        u += du;
        v += dv;
      } while (p < e && ((u ^ u0) | (v ^ v0)) < 1u << 25);
    };
    auto water = [&](int g) ALWAYS_INLINE {
      const uint32_t q = v >> 20;
      if (close && !(q & 3) && ((u >> 20) + q * 13 + (q & 4 ? waves.drift : -waves.drift) & 63) < 11) g = G_SEA2;
      return GROUND + g * FADES + fade;
    };
    auto sand = [&]() ALWAYS_INLINE { return GROUND + (close && ((u >> 20) * 7 + (v >> 20) * 11 & 63) < 3 ? G_SAND2 : G_SAND) * FADES + fade; };
    auto grass = [&]() ALWAYS_INLINE { return GROUND + (close && ((u >> 23) ^ (v >> 23)) & 1 ? G_PLOT2 : G_PLOT) * FADES + fade; };
    if (kind <= PLOT) {
      const uint8_t *lut = groundLut[kind < 16 ? kind : 0];
      if (wetReflect) {
        run([&]() ALWAYS_INLINE {
          uint8_t col = lut[axisU[u >> 17 & 1023] | axisV[v >> 17 & 1023]] + fade;
          if (col == GROUND + G_ROAD * FADES && (((u >> 19) * 17 + (v >> 19) * 31 + waves.drift) & 63) == 0)
            return (uint8_t)(GROUND + G_EDGE * FADES + 2); /* subtle wet neon shimmer on road */
          return col;
        });
      } else {
        run([&]() ALWAYS_INLINE { return lut[axisU[u >> 17 & 1023] | axisV[v >> 17 & 1023]] + fade; });
      }
    } else if (kind == DEEP) {
      run([&]() ALWAYS_INLINE { return water(G_SEA); });
    } else if (kind == SANDY) {
      run(sand);
    } else if (kind == GRASS) {
      run(grass);
    } else {
      run([&]() ALWAYS_INLINE {
        const int g = natural(COAST, u, v, waves.foam0, waves.foam1);
        return g == G_SEA || g == G_SHALLOW ? water(g) : g == G_SAND ? sand() : g == G_PLOT ? grass() : GROUND + g * FADES + fade;
      });
    }
  }
}

HOT void drawGround(float camX, float camY, float dx, float dy) {
  const float ONE = 33554432.0f;   // 7 bits of cells and 25 below; the highest one is only set outside of the map
  const uint32_t u25 = (uint32_t)(int64_t)(camX * (double)ONE), v25 = (uint32_t)(int64_t)(camY * (double)ONE);
  const int32_t dX = (int32_t)(dx * ONE), dY = (int32_t)(dy * ONE);
  Waves waves;                     // the water comes and goes
  waves.foam1 = (int)(sinf(me.t * 1.4f) * 12);
  waves.foam0 = -34 - waves.foam1 / 2;
  waves.drift = (uint32_t)(int)(me.t * 5);
  int lowest = H, highest = 0;
  for (int x = 0; x < W; x++) {
    lowest = min<int>(lowest, wallEnd[x]);
    highest = max<int>(highest, wallEnd[x]);
  }
  for (int y = lowest; y < H; y++) {
    const uint32_t z = zRow[y];
    const int32_t zf = z / F;                          // step per pixel, 16.16
#if SCREEN_ROUND
    const int x0 = colTop[y], x1 = colEnd[y];          // the round screen looks the same turned by 90 degrees
#else
    const int x0 = 0, x1 = W;
#endif
    const int32_t du = -(int32_t)((int64_t)dY * zf >> 16), dv = (int32_t)((int64_t)dX * zf >> 16);
    const int32_t k = 2 * x0 - (W - 1);                // twice the distance from the middle
    const uint32_t u = u25 + (uint32_t)((int64_t)dX * z >> 16) + (uint32_t)((int64_t)du * k / 2);
    const uint32_t v = v25 + (uint32_t)((int64_t)dY * z >> 16) + (uint32_t)((int64_t)dv * k / 2);
    const int fade = z < 98304 ? 0 : z < 196608 ? 1 : z < 360000 ? 2 : 3;
    auto row = y < highest ? groundRow<true> : groundRow<false>;
    row(y, fb + y * W + x0, fb + y * W + x1, wallEnd + x0, u, v, du, dv, fade, waves);
  }
}

}  // namespace world
