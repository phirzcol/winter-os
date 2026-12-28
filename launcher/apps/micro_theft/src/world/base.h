#pragma once
// The free city mode: an island with streets to drive through freely, seen from
// behind the car. This file holds what all its parts share.
//
// The city is a grid of cells. For every column of the screen a ray walks
// through the grid and draws only the walls it can see; the ground is looked up
// per pixel. The picture has one byte per pixel and a table of 256 colors, and
// the math of the drawing is in whole numbers, because the small chips have no
// float unit.
//
// Unit: 1 cell = the width of a street, from house front to house front. That is
// 164 px of the driving game, so everything has the same size in both.
#include "../config.h"
#include "../gfxutil.h"

namespace world {

static_assert(SCREEN_W >= 240 && SCREEN_H == 240, "the city mode needs at least 240 x 240 px");
#define HOT IRAM_ATTR   // runs from the fast memory

/* 4-Tier Dynamic Quality Engine (0=LOW 400x240, 1=MED 512x300, 2=HIGH 640x360, 3=ULTRA 800x480) */
constexpr int MAX_W = 800;
constexpr int MAX_H = 480;
constexpr int MAX_HORIZON = 200;
constexpr int QUALITIES = 4;

uint8_t quality = 2;              // 0=LOW, 1=MED, 2=HIGH (P4 default), 3=ULTRA
int W = 640, H = 360, HORIZON = 144, F = 180;
uint32_t ZMAX = 19u << 16;        // dynamic draw distance (10..24 blocks)
int activeTraffic = 32;           // 16 / 24 / 32 / 40
int activeWalkers = 16;           // 10 / 13 / 16 / 17 (18 unique characters)
int activeMaxThings = 190;        // 110 / 150 / 190 / 230
int activeRoadsideR = 7;          // 5 / 6 / 7 / 8

const float U = 1 / 164.0f;    // one px of the driving game in cells
const float CAMH = 60 * U, CAMDIST = 78 * U;   // the camera: height, and distance behind the car
const int MAP = 64;            // cells per side
const int PERIOD = 4;          // a street every 4 cells

// ---------- Colors ------------------------------------------------------------
// Places in the color table. Names with M_ are only used on the map. The
// characters use the free places (see tools/make_characters.py). Walls and
// ground have one color for each of the FADES distances.
enum {
  SKY = 0,
  SUN = 48,
  C_CLOUD = 56, C_CLOUDD, C_STAR, C_RAIN, C_SIREN, C_ICE, C_GOLD, C_GOLDL,
  SUNLINE = 64, SKYLINE, M_SEA,
  WALL = 68,
  LIT = 132,
  DARK = 144,
  TRIM = 152,
  AWN = 164,
  SHOP = 168,
  GROUND = 172,
  M_SHALLOW = 224, M_SAND,
  C_PINK = 230, C_PINKD, C_ROOF, C_GLASS, C_TAIL, C_PLATE, C_BLACK, C_BLUE, C_BLUED, C_LILAC, C_LILACD, C_MINT,
  C_MINTD, C_YEL, C_YELD, C_BUMP, M_GREEN, C_PALM, C_PALMF, C_POLE, C_LAMP, C_WHITE, C_END,
  C_HEAD = C_PLATE,
};
const int FADES = 4;
// Kinds of ground, each with FADES colors from GROUND on.
enum { G_ROAD, G_WALK, G_EDGE, G_DASH, G_STRIPE, G_PLOT, G_PLOT2, G_SEA, G_SEA2, G_SHALLOW, G_FOAM, G_SAND, G_SAND2, G_N };
uint32_t rgb[256];             // the color table, 0xRRGGBB

// ---------- Small helpers -------------------------------------------------------
const float HALF_TURN = 3.14159265f, FULL_TURN = 6.2831853f, QUARTER_TURN = 1.5707963f;   // as float: double is slow here
struct P2 { float x, y; };
// Directions are 0..3 = east, south, west, north.
inline P2 unit(int d) {
  static const P2 u[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
  return u[d & 3];
}
inline float wrapAngle(float a) {
  while (a > HALF_TURN) a -= FULL_TURN;
  while (a < -HALF_TURN) a += FULL_TURN;
  return a;
}

// The same number always gives the same result: for everything that looks
// random but has to be there again when the player comes back.
inline uint32_t hash(uint32_t n) {
  n *= 2654435761u;
  n ^= n >> 15;
  n *= 2246822519u;
  return n ^ (n >> 13);
}
uint32_t rndState = 12345;
inline uint32_t rnd() {
  rndState ^= rndState << 13;
  rndState ^= rndState >> 17;
  rndState ^= rndState << 5;
  const uint32_t r = rndState * 0x9E3779B1u;
  return r ^ r >> 15;
}

inline bool isSet(const uint8_t *bits, int key) { return bits[key >> 3] >> (key & 7) & 1; }
inline void setBit(uint8_t *bits, int key, bool on) {
  if (on) bits[key >> 3] |= 1 << (key & 7);
  else bits[key >> 3] &= ~(1 << (key & 7));
}

}  // namespace world
