#pragma once
// The island: what every cell is, where the streets run and where the sea begins.
// The data comes from tools/make_island.py.
#include "base.h"
#include "island_data.h"

namespace world {

// What each cell is. Up to 15: an intersection, with a bit for every street that
// is missing (1 = east, 2 = south, 4 = west, 8 = north).
enum Cell : uint8_t { NODE = 0, STREET_NS = 16, STREET_EW, PLOT, GRASS, SANDY, COAST, DEEP };
enum BlockKind : uint8_t { NOTHING, HOUSES, TOWERS, PARK };

uint8_t cells[MAP * MAP];
uint8_t floorsAt[MAP * MAP];             // 0 = open, else floors of the house here
int8_t shore[65 * 65], green[65 * 65];   // distance to the coast and to the end of the sand, 1/16 cell, at the corners of the cells
uint16_t cityRow[16];                    // a bit per block with something on it

inline bool onMap(int cx, int cy) { return (unsigned)(cx | cy) < (unsigned)MAP; }
inline int cellAt(int cx, int cy) { return onMap(cx, cy) ? cells[cy * MAP + cx] : DEEP; }
inline int houseAt(int cx, int cy) { return onMap(cx, cy) ? floorsAt[cy * MAP + cx] : 0; }
inline BlockKind blockKind(int bx, int by) {
  if ((unsigned)(bx | by) > 15u) return NOTHING;
  const char k = BLOCKS[by][bx];
  return k == 'H' ? HOUSES : k == 'T' ? TOWERS : k == 'P' ? PARK : NOTHING;
}
inline bool cityAt(int bx, int by) { return (unsigned)(bx | by) < 16u && cityRow[by] >> bx & 1; }
inline bool isStreet(int c) { return (c & (PERIOD - 1)) == 0; }
inline bool isRoad(int kind) { return kind == STREET_NS || kind == STREET_EW; }   // a street between two intersections
inline bool isNode(int ax, int ay) { return cellAt(ax, ay) < 16; }

// Is there a street from the intersection at cell ax, ay in direction d?
inline bool street(int ax, int ay, int d) {
  int x = ax >> 2, y = ay >> 2;
  d &= 3;
  if (d == 2) x--;
  if (d == 3) y--;
  return (unsigned)(x | y) < 16u && (d & 1 ? STREETS_SOUTH : STREETS_EAST)[y] >> x & 1;
}

void buildMap() {
  memcpy(shore, SHORE_DATA, sizeof shore);   // read for every pixel of a beach, so they are kept in the fast memory
  memcpy(green, GREEN_DATA, sizeof green);
  for (int y = 0; y < 16; y++) {
    cityRow[y] = 0;
    for (int x = 0; x < 16; x++) cityRow[y] |= (blockKind(x, y) != NOTHING) << x;
  }
  for (int y = 0; y < MAP; y++) for (int x = 0; x < MAP; x++) {
    const int i = y * 65 + x;
    const BlockKind k = blockKind(x >> 2, y >> 2);
    auto least = [&](const int8_t *f) { return min(min(f[i], f[i + 1]), min(f[i + 65], f[i + 66])); };
    auto most = [&](const int8_t *f) { return max(max(f[i], f[i + 1]), max(f[i + 65], f[i + 66])); };
    int c = most(shore) <= -14 ? DEEP : least(shore) < 3 ? COAST : most(green) < 0 ? SANDY : least(green) > 0 ? GRASS : COAST;
    int floors = 0;
    const bool sx = isStreet(x), sy = isStreet(y);
    if (sx && sy) {
      int off = 0;
      for (int d = 0; d < 4; d++) off |= !street(x, y, d) << d;
      if (off != 15) c = off;
    } else if (sx) {
      if (street(x, y & ~3, 1)) c = STREET_NS;
    } else if (sy) {
      if (street(x & ~3, y, 0)) c = STREET_EW;
    } else if (k) {
      const uint32_t h = hash(y * MAP + x);
      c = PLOT;
      floors = k == PARK ? 0 : k == HOUSES ? 2 + h % 3 : 6 + h % 10;
    }
    cells[y * MAP + x] = c;
    floorsAt[y * MAP + x] = floors;
  }
}

// Distance to the coast in cells, less than 0 = sea. nx, ny: the way inland.
float shoreAt(float x, float y, float *nx = nullptr, float *ny = nullptr) {
  x = constrain(x, 0.0f, MAP - 0.01f);
  y = constrain(y, 0.0f, MAP - 0.01f);
  const int cx = (int)x, cy = (int)y;
  const float u = x - cx, v = y - cy;
  const int8_t *q = shore + cy * 65 + cx;
  if (nx) {
    *nx = (q[1] - q[0]) * (1 - v) + (q[66] - q[65]) * v;
    *ny = (q[65] - q[0]) * (1 - u) + (q[66] - q[1]) * u;
    const float n = max(0.01f, sqrtf(*nx * *nx + *ny * *ny));
    *nx /= n;
    *ny /= n;
  }
  return ((q[0] * (1 - u) + q[1] * u) * (1 - v) + (q[65] * (1 - u) + q[66] * u) * v) / 16;
}

const float DRY = 0.06f;   // this far from the water everybody stops
inline bool solid(float x, float y) { return houseAt((int)floorf(x), (int)floorf(y)); }
inline bool wet(float x, float y) {
  const int k = cellAt((int)floorf(x), (int)floorf(y));
  return k == DEEP || (k == COAST && shoreAt(x, y) < DRY);
}
inline bool closed(float x, float y) { return solid(x, y) || wet(x, y); }

}  // namespace world
