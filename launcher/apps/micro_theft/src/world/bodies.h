#pragma once
// Cars as something solid: what they touch, how they push each other, and what
// keeps them out of houses and water. Each one is two circles, one at each end.
#include "car.h"

namespace world {

enum Mode : uint8_t { NONE, LOOSE, DRIVES, CRASHED, CHASES, PLAYER };
struct Body {
  float x, y, h, c, s;       // place, heading and its cosine and sine
  float vx, vy, w;           // sliding and spinning after a hit
  float v;                   // driving
  Mode mode;
  uint8_t paint, dir;
  char what;                 // at the next intersection: S, R or L
  int ax, ay, key;           // the next intersection; for a parked car, where it stood
  float wait, pushy;
  bool go, brake;            // go: may cross the intersection
  int ix, iy;                // the place in 1/1024 cell, for quick checks
  float px, py, since;       // police: where it was a moment ago, to notice that it is stuck
};
const float CR = 0.062f, COFF = 0.045f;   // radius of the circles, and how far each is from the middle

template <class T> inline void mark(T &t) { t.ix = (int)(t.x * 1024); t.iy = (int)(t.y * 1024); }
template <class T> inline bool nearTo(const T &t, int ix, int iy, int r) {
  return (unsigned)(t.ix - ix + r) <= (unsigned)(2 * r) && (unsigned)(t.iy - iy + r) <= (unsigned)(2 * r);
}

// Is a circle at x, y touched by the car?
inline bool touches(const Body &b, float x, float y, float r) {
  const float dx = x - b.x, dy = y - b.y;
  if (fabsf(dx) > 0.2f || fabsf(dy) > 0.2f) return false;
  const float along = constrain(dx * b.c + dy * b.s, -COFF, COFF), ex = dx - b.c * along, ey = dy - b.s * along;
  return ex * ex + ey * ey < (r + CR) * (r + CR);
}

void upset(Body &b) {   // a driver who was hit lets go of the wheel
  if (b.mode == CHASES) b.v *= 0.35f;   // the police do not
  if (b.mode != DRIVES) return;
  b.vx += b.c * b.v;
  b.vy += b.s * b.v;
  b.v = 0;
  b.mode = CRASHED;
  b.wait = 0;
}

// Pushes two cars apart; with `knock` the hit also moves and spins them.
bool collide(Body &a, Body &b, float shareA, bool knock) {
  const float INERTIA = 0.004f;
  if (fabsf(b.x - a.x) > 0.22f || fabsf(b.y - a.y) > 0.22f) return false;
  bool hit = false, hard = false;
  for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; j += 2) {
    const float rax = a.c * COFF * i, ray = a.s * COFF * i, rbx = b.c * COFF * j, rby = b.s * COFF * j;
    float nx = b.x + rbx - a.x - rax, ny = b.y + rby - a.y - ray, d2 = nx * nx + ny * ny;
    if (d2 >= 4 * CR * CR || d2 < 1e-9f) continue;
    const float d = sqrtf(d2), push = 2 * CR - d;
    nx /= d;
    ny /= d;
    hit = true;
    a.x -= nx * push * shareA;
    a.y -= ny * push * shareA;
    b.x += nx * push * (1 - shareA);
    b.y += ny * push * (1 - shareA);
    if (!knock) continue;
    const float cax = rax + nx * CR, cay = ray + ny * CR, cbx = rbx - nx * CR, cby = rby - ny * CR;
    const float vn = (a.vx + a.c * a.v - a.w * cay - b.vx - b.c * b.v + b.w * cby) * nx + (a.vy + a.s * a.v + a.w * cax - b.vy - b.s * b.v - b.w * cbx) * ny;
    if (vn <= 0) continue;
    const float ta = cax * ny - cay * nx, tb = cbx * ny - cby * nx, imp = 1.2f * vn / (2 + (ta * ta + tb * tb) / INERTIA);
    a.vx -= imp * nx;
    a.vy -= imp * ny;
    a.w -= ta * imp / INERTIA;
    b.vx += imp * nx;
    b.vy += imp * ny;
    b.w += tb * imp / INERTIA;
    if (imp > 0.09f) hard = true;
  }
  if (hard) {
    upset(a);
    upset(b);
  }
  return hit;
}

// After a car was pushed out of something in the direction dx, dy: the player's
// car slides along (`cap`: highest speed that is left), any other car just loses
// the speed into it.
void loseSpeed(Body &b, float dx, float dy, float *cap) {
  const float into = -(b.vx * dx + b.vy * dy);
  if (into <= 0) return;
  if (cap) {
    const float v = fabsf(b.vx * b.c + b.vy * b.s), q = v > into ? into / v : 1;
    *cap = min(*cap, WORLD_SPEED * (1 - q * q));
  } else {
    b.vx += dx * into;
    b.vy += dy * into;
  }
}

void outOfHouses(Body &b, float *cap = nullptr) {
  const int mx = (int)floorf(b.x), my = (int)floorf(b.y);
  const float ux = b.x - mx, uy = b.y - my;
  for (int cy = my - (uy < 0.12f); cy <= my + (uy > 0.88f); cy++) for (int cx = mx - (ux < 0.12f); cx <= mx + (ux > 0.88f); cx++) {
    if (!houseAt(cx, cy)) continue;
    for (int e = -1; e <= 1; e += 2) {
      const float px = b.x + b.c * COFF * e, py = b.y + b.s * COFF * e;
      float dx = px - constrain(px, (float)cx, cx + 1.0f), dy = py - constrain(py, (float)cy, cy + 1.0f), push;
      const float d2 = dx * dx + dy * dy;
      if (d2 >= CR * CR) continue;
      if (d2 > 1e-8f) {
        const float d = sqrtf(d2);
        dx /= d;
        dy /= d;
        push = CR - d;
      } else {   // the middle is inside: out through the nearest side, but not into the next house
        auto shut = [&](int x, int y) { return houseAt(x, y) ? 9.0f : 0; };
        const float l = px - cx + shut(cx - 1, cy), r = cx + 1 - px + shut(cx + 1, cy);
        const float t = py - cy + shut(cx, cy - 1), d = cy + 1 - py + shut(cx, cy + 1), m = min(min(l, r), min(t, d));
        if (m > 2) continue;
        dx = m == l ? -1 : m == r ? 1 : 0;
        dy = dx ? 0 : m == t ? -1 : 1;
        push = m + CR;
      }
      b.x += dx * push;
      b.y += dy * push;
      loseSpeed(b, dx, dy, cap);
    }
  }
}

void outOfWater(Body &b, float *cap = nullptr) {   // at the coast and at the edge of a bridge
  const int cx = (int)floorf(b.x), cy = (int)floorf(b.y), here = cellAt(cx, cy);
  if (here == PLOT || here == GRASS || here == SANDY) return;
  for (int e = -1; e <= 1; e += 2) {
    const float px = b.x + b.c * COFF * e, py = b.y + b.s * COFF * e;
    if (!wet(px, py)) continue;
    float dx, dy, push;
    if (here < PLOT) {   // on a street: back onto it
      dx = constrain(px, cx + 0.01f, cx + 0.99f) - px;
      dy = constrain(py, cy + 0.01f, cy + 0.99f) - py;
      push = max(1e-4f, sqrtf(dx * dx + dy * dy));
      dx /= push;
      dy /= push;
    } else {
      push = DRY - shoreAt(px, py, &dx, &dy);
    }
    if (push < 0) continue;
    b.x += dx * push;
    b.y += dy * push;
    loseSpeed(b, dx, dy, cap);
  }
}

}  // namespace world
