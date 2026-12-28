#pragma once
// The other cars: traffic that follows the streets, keeps its distance and waits
// at intersections, and parked cars that were hit.
#include "roadside.h"

namespace world {

const int TRAFFIC = WORLD_TRAFFIC, PUSHED = 8;     // driving, and parked cars that were pushed
const int COPS = 5, COPCAR = 5;                    // police cars at the same time; their paint
const int COP0 = TRAFFIC + PUSHED, BODIES = COP0 + COPS;
Body bodies[BODIES];
const float CRUISE = 0.42f, CRUISE_TURN = 0.27f;   // cells per second

void wake(const Roadside &r) {
  int slot = TRAFFIC;
  float far = -1;
  for (int i = TRAFFIC; i < TRAFFIC + PUSHED; i++) {
    const float d = bodies[i].mode ? fabsf(bodies[i].x - me.x) + fabsf(bodies[i].y - me.y) : 1e9f;
    if (d > far) { far = d; slot = i; }
  }
  Body &b = bodies[slot];
  if (b.mode) setBit(taken, b.key, false);
  setBit(taken, r.key, true);
  b = {};
  b.mode = LOOSE;
  b.key = r.key;
  b.paint = r.paint;
  b.x = r.carX / 4096.0f;
  b.y = r.carY / 4096.0f;
  b.c = r.c;
  b.s = r.s;
  b.h = atan2f(b.s, b.c);
  mark(b);
}

// ---------- Keeping a distance ------------------------------------------------------
// Looks along the way of a car at x, y that points to c, s.
struct Ahead {
  float x, y, c, s;
  int ix, iy;
  float allowed;   // highest speed so far
  bool look(float ox, float oy) {   // true if this is the closest one yet
    const float dx = ox - x, dy = oy - y, f = dx * c + dy * s, l = -dx * s + dy * c;
    if (f <= 0.02f || f > 0.7f || fabsf(l) > 0.115f) return false;
    const float a = max(0.0f, (f - 0.27f) * 1.7f);
    if (a >= allowed) return false;
    allowed = a;
    return true;
  }
};
const int SIGHT = 717;             // in 1/1024 cell
bool peopleAhead(Ahead &a);        // people.h

float clearAhead(float x, float y, float c, float s, const Body *self, const Body **by) {
  Ahead a = {x, y, c, s, (int)(x * 1024), (int)(y * 1024), 9};
  for (auto &b : bodies) if (b.mode && nearTo(b, a.ix, a.iy, SIGHT) && &b != self && a.look(b.x, b.y) && by) *by = &b;
  const bool playerNear = self && abs((int)(me.x * 1024) - a.ix) < SIGHT && abs((int)(me.y * 1024) - a.iy) < SIGHT;
  if (playerNear && a.look(me.x, me.y) && by) *by = nullptr;
  if (peopleAhead(a) && by) *by = nullptr;
  return a.allowed;
}

// ---------- The way through an intersection --------------------------------------------
inline int turned(int d, char what) { return (d + (what == 'R' ? 1 : what == 'L' ? 3 : 0)) & 3; }

void nextTurn(Body &b) {
  static const char WAYS[] = "RLSSRL";   // every second car drives straight on; where there is no street, the next one of these
  int r = rnd() >> 8 & 3;
  b.go = false;
  do b.what = WAYS[r++];
  while (r < 6 && !street(b.ax, b.ay, turned(b.dir, b.what)));
}

bool mayCross(const Body &b) {
  for (auto &o : bodies) {
    if (&o == &b || o.mode != DRIVES || !o.go || o.ax != b.ax || o.ay != b.ay || o.dir == b.dir) continue;
    if (((o.dir ^ b.dir) & 3) == 2 && o.what != 'L' && b.what != 'L') continue;   // from the other side, nobody turns left
    return false;
  }
  const int nd = turned(b.dir, b.what);   // is there room behind the intersection?
  const P2 e = unit(nd), r = unit(nd + 1);
  const float ex = b.ax + 0.5f + e.x * 0.72f + r.x * LANE, ey = b.ay + 0.5f + e.y * 0.72f + r.y * LANE;
  for (auto &o : bodies)
    if (o.mode && &o != &b && o.v < 0.12f && fabsf(o.x - ex) < (e.x ? 0.24f : 0.1f) && fabsf(o.y - ey) < (e.y ? 0.24f : 0.1f)) return false;
  return b.wait > 4 || fabsf(me.x - b.ax - 0.5f) > 0.5f || fabsf(me.y - b.ay - 0.5f) > 0.5f;
}

// All places are measured from the middle of the intersection, along the street
// and sideways: where the car is (a, q) and what it aims at.
struct Way {
  float a, q, aimA, aimQ;
  bool turning, done;
};
Way wayOn(const Body &b, float look) {
  const P2 e = unit(b.dir), r = unit(b.dir + 1);
  const float ox = b.x - b.ax - 0.5f, oy = b.y - b.ay - 0.5f, a = ox * e.x + oy * e.y, q = ox * r.x + oy * r.y;
  Way w = {a, q, a + look, LANE, false, false};
  if (b.what == 'S') {
    w.done = a > 0.5f;
  } else if (a > -1) {   // a quarter circle into the new lane
    const bool right = b.what == 'R';
    const float sg = right ? 1 : -1, rad = right ? 0.24f : 0.36f, a0 = right ? -(LANE + rad) : LANE - rad, in = (q - LANE) * sg;
    const float at = in > rad ? rad * QUARTER_TURN + in - rad : a < a0 ? a - a0 : rad * atan2f(a - a0, rad - in), t = at + look;
    float side = 0;
    if (t <= 0) {
      w.aimA = a0 + t;
    } else if (t < rad * QUARTER_TURN) {
      w.aimA = a0 + rad * sinf(t / rad);
      side = rad * (1 - cosf(t / rad));
    } else {
      w.aimA = a0 + rad;
      side = rad + t - rad * QUARTER_TURN;
    }
    w.aimQ = LANE + sg * side;
    w.turning = at > -0.15f;
    w.done = in > 0.45f;
  }
  return w;
}

void steer(Body &b, float wx, float wy) {   // toward a point, seen from the car
  const float f = wx * b.c + wy * b.s, l = -wx * b.s + wy * b.c;
  b.w = b.v * (f < 0 ? (l < 0 ? -7.0f : 7.0f) : constrain(2 * l / max(0.02f, wx * wx + wy * wy), -7.0f, 7.0f));
}
void steerAlong(Body &b, const Way &w) {
  const P2 e = unit(b.dir), r = unit(b.dir + 1);
  const float dA = w.aimA - w.a, dQ = w.aimQ - w.q;
  steer(b, e.x * dA + r.x * dQ, e.y * dA + r.y * dQ);
}
void passed(Body &b) {   // on to the next intersection
  b.dir = turned(b.dir, b.what);
  const P2 n = unit(b.dir);
  b.ax += (int)n.x * PERIOD;
  b.ay += (int)n.y * PERIOD;
}

// ---------- Driving --------------------------------------------------------------------
bool sirenNear(const Body &b) {
  for (int i = COP0; i < BODIES; i++) if (bodies[i].mode == CHASES && nearTo(bodies[i], b.ix, b.iy, 900)) return true;
  return false;
}

void driveTraffic(Body &b, float dt) {
  Way w = wayOn(b, 0.2f);
  float limit = w.turning ? CRUISE_TURN : CRUISE;
  if (!w.turning && sirenNear(b)) {   // to the side for the police
    w.aimQ += 0.04f;
    limit = 0.22f;
  }
  const Body *other = nullptr;
  const float ahead = clearAhead(b.x, b.y, b.c, b.s, &b, &other);
  float want = min(limit, ahead);
  if (!b.go && w.a > -1.1f && w.a < -0.4f) {   // stops before the intersection until it is free
    if (w.a > -0.9f && mayCross(b)) b.go = true;
    else want = min(want, max(0.0f, (-0.63f - w.a) * 1.6f));
  }
  if (b.pushy > 0) {   // waited long enough: gently push whatever is in the way
    b.pushy -= dt;
    want = max(want, 0.15f);
  }
  if (b.v < 0.03f && want < 0.03f) {
    b.wait += dt;
    const bool stuck = other && (other->mode != DRIVES || (other->dir != b.dir && b.go));
    if (b.wait > 3.5f && stuck && ahead < 0.03f) {
      b.pushy = 1.5f;
      b.wait = 0;
    }
  } else if (b.v > 0.1f) {
    b.wait = 0;
  }
  b.brake = want < b.v - 0.02f || b.v < 0.03f;
  b.v += constrain(want - b.v, -2.4f * dt, 0.5f * dt);
  steerAlong(b, w);
  if (w.done) {
    passed(b);
    nextTurn(b);
  }
}

void findStreet(Body &b) {   // on in the direction the car points to
  const int mx = (int)floorf(b.x), my = (int)floorf(b.y);
  const bool vertical = isStreet(mx) && (!isStreet(my) || fabsf(b.s) > fabsf(b.c));
  b.dir = vertical ? (b.s > 0 ? 1 : 3) : (b.c > 0 ? 0 : 2);
  const int gx = ((mx + 2) >> 2) * PERIOD, gy = ((my + 2) >> 2) * PERIOD;   // nearest intersection
  b.ax = gx;
  b.ay = gy;
  const P2 e = unit(b.dir);
  if ((b.x - gx - 0.5f) * e.x + (b.y - gy - 0.5f) * e.y > -0.45f) {
    b.ax += (int)e.x * PERIOD;
    b.ay += (int)e.y * PERIOD;
  }
  if (cellAt(mx, my) < PLOT && street(b.ax, b.ay, b.dir + 2)) return;
  // On the beach or facing the end of a street: the nearest street, best one that goes the same way.
  float best = 1e9f;
  for (int y = gy - 8; y <= gy + 8; y += PERIOD) for (int x = gx - 8; x <= gx + 8; x += PERIOD) for (int d = 0; d < 4; d++) {
    if (!street(x, y, d + 2)) continue;
    const P2 n = unit(d);
    const float ox = b.x - x - 0.5f, oy = b.y - y - 0.5f, a = ox * n.x + oy * n.y, q = -ox * n.y + oy * n.x;
    const float cost = fabsf(q) + max(0.0f, a + 0.45f) * 3 + max(0.0f, -4 - a) + 0.4f * (1 - n.x * b.c - n.y * b.s);
    if (cost < best) {
      best = cost;
      b.ax = x;
      b.ay = y;
      b.dir = d;
    }
  }
}
void rejoin(Body &b) {   // after a crash
  findStreet(b);
  b.mode = DRIVES;
  b.v = b.vx = b.vy = 0;
  b.wait = 0;
  nextTurn(b);
}

bool enter(Body &b, float nearest) {   // a new car somewhere around the player, too far away to notice
  int gx = (int)floorf(me.x / PERIOD + 0.5f), gy = (int)floorf(me.y / PERIOD + 0.5f), d = rnd() >> 8 & 3;
  if (rnd() & 256) {   // every second one on the street the player looks along
    const int q = (int)lroundf(me.camH / QUARTER_TURN) & 3, n = 1 + (rnd() >> 8 & 1);
    gx += (int)unit(q).x * n;
    gy += (int)unit(q).y * n;
    d = (q + (rnd() >> 8 & 2)) & 3;
  } else {
    gx += (int)(rnd() >> 8) % 5 - 2;
    gy += (int)(rnd() >> 8) % 5 - 2;
  }
  gx *= PERIOD;
  gy *= PERIOD;
  if (!street(gx, gy, d + 2)) return false;
  const float back = 0.75f + (rnd() >> 8 & 255) / 100.0f;
  const P2 e = unit(d), r = unit(d + 1);
  const float x = gx + 0.5f - e.x * back + r.x * LANE, y = gy + 0.5f - e.y * back + r.y * LANE, far = hypotf(x - me.x, y - me.y);
  if (far < nearest || far > 7) return false;
  for (auto &o : bodies) if (o.mode && &o != &b && fabsf(o.x - x) < 0.6f && fabsf(o.y - y) < 0.6f) return false;
  b = {};
  b.mode = DRIVES;
  b.x = x;
  b.y = y;
  b.dir = d;
  b.c = e.x;
  b.s = e.y;
  b.h = d * QUARTER_TURN;
  b.ax = gx;
  b.ay = gy;
  b.v = CRUISE;
  b.paint = 1 + (rnd() >> 8) % 4;
  nextTurn(b);
  mark(b);
  return true;
}

// How many cars or people there should be here, out of `most`: near the coast
// there are fewer streets, so fewer of both.
int nearby(int reach, int most, int least) {
  const int gx = (int)floorf(me.x / PERIOD + 0.375f), gy = (int)floorf(me.y / PERIOD + 0.375f);
  int n = 0;
  for (int y = gy - reach; y <= gy + reach; y++) for (int x = gx - reach; x <= gx + reach; x++) n += isNode(x * PERIOD, y * PERIOD);
  return max(least, most * n / ((2 * reach + 1) * (2 * reach + 1)));
}

void chase(Body &b, float dt);     // police.h

void moveBodies(float dt) {
  bool tried = false;   // at most one new car per picture
  const int cars = nearby(2, activeTraffic, 6);
  const float cosCam = cosf(me.camH), sinCam = sinf(me.camH);
  for (int i = 0; i < BODIES; i++) {
    Body &b = bodies[i];
    const float far = b.mode ? max(fabsf(b.x - me.x), fabsf(b.y - me.y)) : 99;
    if (i < TRAFFIC) {
      const bool behind = b.mode && (b.x - me.x) * cosCam + (b.y - me.y) * sinCam < -3.2f;   // nobody sees it: better used ahead
      if (i >= cars && (far > 7.6f || behind)) {
        b.mode = NONE;
        continue;
      }
      if ((far > 7.6f || behind || (b.mode == DRIVES && b.wait > 9 && far > 3)) && !tried) {
        tried = true;
        if (!enter(b, 4.6f) && far > 7.6f) b.mode = NONE;
      }
      if (!b.mode) continue;
    } else if (!b.mode) {
      continue;
    } else if (i < COP0 && far > 8) {
      setBit(taken, b.key, false);
      b.mode = NONE;
      continue;
    }
    if (b.mode == DRIVES) driveTraffic(b, dt);
    else if (b.mode == CHASES) chase(b, dt);
    const float slide = b.vx * b.vx + b.vy * b.vy;
    if (slide > 0) {
      const float v = sqrtf(slide), k = max(0.0f, 1 - 1.1f * dt / v);
      b.vx *= k;
      b.vy *= k;
    }
    if (b.mode != DRIVES && b.mode != CHASES && b.w != 0) {
      const float d = 5 * dt;
      b.w = b.w > d ? b.w - d : b.w < -d ? b.w + d : 0;
    }
    if (b.mode == CRASHED && slide < 1e-4f && b.w == 0) {
      b.wait += dt;
      if (b.wait > 1.8f) rejoin(b);
    }
    if (b.w != 0) {
      b.h = wrapAngle(b.h + b.w * dt);
      b.c = cosf(b.h);
      b.s = sinf(b.h);
    }
    b.x += (b.vx + b.c * b.v) * dt;
    b.y += (b.vy + b.s * b.v) * dt;
    mark(b);
  }
}

void placeTraffic() {
  for (auto &b : bodies) b = {};
  for (int i = 0; i < activeTraffic && i < TRAFFIC; i++) for (int k = 0; k < 40 && !enter(bodies[i], 1.2f); k++) {}
}

}  // namespace world
