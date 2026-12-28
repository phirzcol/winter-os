#pragma once
// Coins. A few lie on the street, always in the same places; only the ones that
// were taken are stored, and the oldest of them comes back. People who are hit
// drop a small stack. Driving over it picks it up.
#include "traffic.h"

namespace world {

const int MOST_COINS = 999, GONE = 24;   // GONE: so many are taken before the first one comes back
int coins = 0;
int coinsNew = 0;                        // what the last pickup gave
float coinPop = 0;                       // seconds since a pickup, counted down
uint8_t coinGone[MAP * MAP / 8];
int16_t goneKeys[GONE];
int goneNext = 0;

// The coin on the street at cell cx, cy, if there is one; its place in 1/4096 cell.
inline bool coinAt(int cx, int cy, int32_t &x, int32_t &y, int &key) {
  const int kind = cellAt(cx, cy);
  if (!isRoad(kind)) return false;
  const bool sv = kind == STREET_NS;
  key = (cy & (MAP - 1)) * MAP + (cx & (MAP - 1));
  const uint32_t h = hash(key + 5000);
  if (h % 5 || isSet(coinGone, key)) return false;
  const int lane = 2048 + (h & 512 ? 430 : -430);   // in the middle of one of the two lanes
  x = cx * 4096 + (sv ? lane : 2048);
  y = cy * 4096 + (sv ? 2048 : lane);
  return true;
}

struct Drop {                            // a stack of n coins; 0 = none
  float x, y, up, vx, vy, vup, t;
  uint8_t n;
};
const int DROPS = 10;
const float DROP_SECONDS = 25;           // until a stack is gone
Drop drops[DROPS];

void dropCoins(float x, float y, float vx, float vy) {
  Drop *d = &drops[0];
  for (auto &o : drops) {
    if (!o.n) { d = &o; break; }
    if (o.t > d->t) d = &o;
  }
  *d = {x, y, 0.06f, vx, vy, 0.5f, 0, (uint8_t)(1 + (rnd() >> 8) % 5)};
}

void addCoins(int n) {
  coinsNew = coinPop > 0.5f ? coinsNew + n : n;
  coins = min(MOST_COINS, coins + n);
  coinPop = 1.2f;
}

void moveCoins(float dt) {
  if (coinPop > 0) coinPop -= dt;
  Body mine = {};
  mine.x = me.x;
  mine.y = me.y;
  mine.c = cosf(me.h);
  mine.s = sinf(me.h);
  int32_t x, y;
  int key;
  if (coinAt((int)floorf(me.x), (int)floorf(me.y), x, y, key) && touches(mine, x / 4096.0f, y / 4096.0f, 0.04f)) {
    setBit(coinGone, key, true);
    if (goneKeys[goneNext] >= 0) setBit(coinGone, goneKeys[goneNext], false);
    goneKeys[goneNext] = key;
    goneNext = (goneNext + 1) % GONE;
    addCoins(1);
  }
  for (auto &d : drops) if (d.n) {
    d.t += dt;
    if (d.up > 0 || d.vup > 0) {
      d.vup -= 2.6f * dt;
      d.up += d.vup * dt;
      const float nx = d.x + d.vx * dt, ny = d.y + d.vy * dt, m = 0.05f;
      if (!closed(nx + m, ny) && !closed(nx - m, ny) && !closed(nx, ny + m) && !closed(nx, ny - m)) {
        d.x = nx;
        d.y = ny;
      }
      if (d.up <= 0) d.up = d.vup = 0;
    }
    if (d.t > 0.3f && d.up < 0.08f && touches(mine, d.x, d.y, 0.05f)) {
      addCoins(d.n);
      d.n = 0;
    } else if (d.t > DROP_SECONDS || fabsf(d.x - me.x) + fabsf(d.y - me.y) > 12) {
      d.n = 0;
    }
  }
}

void placeCoins() {
  coins = 0;
  coinPop = 0;
  memset(coinGone, 0, sizeof coinGone);
  memset(goneKeys, -1, sizeof goneKeys);
  memset(drops, 0, sizeof drops);
}

}  // namespace world
