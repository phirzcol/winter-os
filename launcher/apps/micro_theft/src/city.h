#pragma once
// The place the road runs through, the open highway or a street in the city, and
// the time of day there.
// This file says which houses stand where and what they look like; a view draws
// them. Everything is worked out from the position along the road, so nothing is
// stored and the same house comes back every time.
#include "config.h"
#include "gfxutil.h"

namespace city {

enum Place : uint8_t { HIGHWAY, BEACH, CITY, PLACES };
uint8_t place = PLACE_DEFAULT;

enum Time : uint8_t { DAY, SUNSET, NIGHT, TIMES };
uint8_t timeOfDay = TIME_DEFAULT;

// The colors that depend on the time of day.
struct Light {
  Stop sky[3];                   // from the top edge down to the horizon
  uint32_t discTop, discBottom;  // the sun or the moon
  uint32_t stripe;               // stripes across the lower half of the sun, 0 = none
  uint32_t skyline, skylineLit;  // houses on the horizon and their windows
  uint32_t groundA, groundB, grid;     // ground of the highway
  uint32_t palmFar, palmNear;
  uint32_t road, edge, dash, dashFar, crosswalk;
  uint32_t plot, walkA, walkB;   // city ground: behind the houses, and the sidewalk
  uint32_t haze;                 // far houses fade into this
  uint32_t tint; uint8_t tintBy; // every wall is mixed with this color, by this much of 256
  uint32_t glass; uint8_t glassBy;     // the same for windows that are not lit
  int8_t lit;                    // added to how many windows are lit, out of 128
  bool lampsOn;
};
const Light LIGHTS[TIMES] = {
  // DAY
  {{{0, 0x2f7bff}, {0.6f, 0x7fd0ff}, {1, 0xffe3f2}}, 0xfffdf0, 0xfff0a0, 0, 0x9db4ec, 0xd6e2ff,
   0xf0c894, 0xe8bb84, 0xd89a72, 0x2f9c7a, 0x12795c,
   0x3a3450, 0xff3ea5, 0xffffff, 0xb8b0d0, 0xf4eeff, 0x8a80a8, 0xc8bcd8, 0xb8abc9,
   0xb9c6f0, 0xdcd4ff, 104, 0x3a78c0, 190, -54, false},
  // SUNSET
  {{{0, 0x2b0057}, {0.6f, 0xff3ea5}, {1, 0xff9a3e}}, 0xffe066, 0xff5e9a, 0xff5ea8, 0x2a0845, 0xffd84a,
   0x14002e, 0x1b0440, 0x8a1f78, 0x5a1450, 0x2a0a4a,
   0x0a0014, 0xff3ea5, 0x3ef0ff, 0x1f7880, 0xc9b8e8, 0x0f0320, 0x2e1c48, 0x241638,
   0x6a2474, 0x000000, 0, 0x000000, 0, 0, true},
  // NIGHT
  {{{0, 0x04010e}, {0.6f, 0x150a48}, {1, 0x4a1a78}}, 0xf4ecff, 0xb7a0ff, 0, 0x0e0428, 0xffd84a,
   0x080018, 0x0c0226, 0x3c1a66, 0x2a1050, 0x140630,
   0x06000e, 0xc02a90, 0x3ef0ff, 0x1f7880, 0x9a8ac0, 0x08011a, 0x1c1236, 0x160e2c,
   0x240c4c, 0x0a0428, 120, 0x000000, 0, 26, true},
};
inline const Light &light() { return LIGHTS[timeOfDay]; }

// Measures in game px. A block is a side street and the houses up to the next one.
const float BLOCK = 600;
const float STREET = 105;                    // width of a side street
const int   LOTS = 4;                        // houses per block on each side
const float LOT = (BLOCK - STREET) / LOTS;   // length of a house along the road
const float DEPTH = 240;                     // how far a house reaches away from the road
const float SIDEWALK = 25;                   // from the edge of the road to the houses
const float FLOOR = 24;                      // height of one floor
const float ROOF = 14;                       // height of the wall above the top floor
const int   BAYS = 5;                        // windows next to each other on a front
const int   END_BAYS = 10;                   // and on the end at a side street

struct Style {
  uint8_t floorsMin, floorsMax;
  uint32_t wall[4];
  uint32_t trim[3];     // line along the roof
  uint32_t window[3];   // lit windows
  uint8_t lit;          // how many windows are lit, out of 128
  uint8_t trimOneIn;    // one house in this many has a roof line
  bool shops;           // shop windows and an awning at street level
  bool palms, lamps;    // what stands on the sidewalk
};
const Style STYLES[PLACES] = {
  {},                                                                                                    // HIGHWAY: no houses
  {2, 4, {0xb0486f, 0xb86a50, 0x3f8c88, 0x7657a8}, {0x3ef0ff, 0xff7ac8, 0xffe066}, {0xffe9a0, 0xffd84a, 0xffb36b},
   70, 1, true, true, false},                                                                            // BEACH
  {6, 15, {0x1d0f45, 0x2a1258, 0x15123f, 0x331050}, {0xff3ea5, 0x3ef0ff, 0x8a5cff}, {0xffd84a, 0xffe9a0, 0x7fd4ff},
   58, 4, false, false, true},                                                                           // CITY
};

inline bool hasHouses() { return place != HIGHWAY; }
inline const Style &style() { return STYLES[place]; }

struct House {
  uint32_t seed;     // a fixed random number: picks the colors and the lit windows
  int floors;
  float height;
};

// `side` is -1 on the left of the road and 1 on the right.
inline House houseAt(long block, int side, int lot) {
  uint32_t h = (uint32_t)(block * LOTS * 2 + lot * 2 + (side > 0)) * 2654435761u;
  h ^= h >> 15;
  h *= 2246822519u;
  h ^= h >> 13;
  const Style &s = style();
  int floors = s.floorsMin + h % (s.floorsMax - s.floorsMin + 1);
  return {h, floors, floors * FLOOR + ROOF};
}

// A fixed random number for window number n of a house: is it lit, and in which color.
inline uint32_t windowAt(const House &h, int n) {
  uint32_t r = (h.seed ^ (uint32_t)n) * 2654435761u;
  r ^= r >> 15;
  r *= 2246822519u;
  return r ^ (r >> 13);
}

}  // namespace city
