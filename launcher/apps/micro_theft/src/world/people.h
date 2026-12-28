#pragma once
// People. They walk from corner to corner: along the sidewalks, and over the
// street only on the crosswalks. All of them are near the player.
#include "police.h"
#include "people_art.h"

namespace world {

struct Corner {                    // an intersection and which of its four corners
  int ax, ay;
  int8_t sx, sy;
};
enum Mood : uint8_t { AWAY, WALKS, JUMPS, LIES };
struct Person {
  float x, y, up, vx, vy, vup;     // up: height above the ground
  Mood mood;
  uint8_t who, dir;
  bool crossing, noticed;
  float off, speed, walked, t, scared, wait;   // off: how far from the middle of the street
  Corner from, to;
  int ix, iy;                      // the place in 1/1024 cell, for quick checks
};
const int WALKERS = WORLD_PEOPLE;
Person people[WALKERS];
inline bool isFast(int who) { return who == P_JOGGER || who == P_SKATER; }
inline bool isPolice(int who) { return who == P_POLICE1 || who == P_POLICE2; }

bool onRoad(float x, float y) {
  const int cx = (int)floorf(x), cy = (int)floorf(y), kind = cellAt(cx, cy);
  const bool sx = kind <= STREET_NS, sy = kind < STREET_NS || kind == STREET_EW;
  const bool rx = fabsf(x - cx - 0.5f) < 0.34f, ry = fabsf(y - cy - 0.5f) < 0.34f;
  return sx && sy ? rx || ry : sx ? rx : sy && ry;
}
bool peopleAhead(Ahead &a) {       // for traffic.h: people on the road
  bool found = false;
  for (auto &p : people) if (p.mood && nearTo(p, a.ix, a.iy, SIGHT) && onRoad(p.x, p.y) && a.look(p.x, p.y)) found = true;
  return found;
}

// ---------- Where they go -------------------------------------------------------------
P2 placeOf(const Corner &c, float off) { return {c.ax + 0.5f + c.sx * off, c.ay + 0.5f + c.sy * off}; }

void nextCorner(Person &p) {
  const Corner a = p.to;
  Corner c;
  for (int tries = 0; tries < 12; tries++) {
    c = a;
    switch ((rnd() >> 8) % 6) {
      case 0: c.sx = -a.sx; break;                   // over the street
      case 1: c.sy = -a.sy; break;
      case 2:
      case 3:                                        // along the block
        c.ax += a.sx * PERIOD;
        c.sx = -a.sx;
        break;
      default:
        c.ay += a.sy * PERIOD;
        c.sy = -a.sy;
    }
    const bool stays = c.ax == a.ax && c.ay == a.ay;
    if (!stays && !street(a.ax, a.ay, c.ax > a.ax ? 0 : c.ay > a.ay ? 1 : c.ax < a.ax ? 2 : 3)) {   // no street there
      c = a;
      c.sx = -a.sx;
      continue;
    }
    if (c.ax != p.from.ax || c.ay != p.from.ay || c.sx != p.from.sx || c.sy != p.from.sy) break;     // not straight back
  }
  p.from = a;
  p.to = c;
  p.crossing = a.ax == c.ax && a.ay == c.ay;
  p.wait = 0;
}
void turnBack(Person &p) {
  std::swap(p.from, p.to);
  p.wait = 0;
}

// To the nearest corner in a straight line, after a jump or a fall.
void findWay(Person &p) {
  Corner c = {(int)floorf(p.x / PERIOD + 0.375f) * PERIOD, (int)floorf(p.y / PERIOD + 0.375f) * PERIOD, 1, 1};
  if (!isNode(c.ax, c.ay)) {                         // on the beach: the nearest intersection there is
    float best = 1e9f;
    const int gx = c.ax, gy = c.ay;
    for (int y = gy - 8; y <= gy + 8; y += PERIOD) for (int x = gx - 8; x <= gx + 8; x += PERIOD) {
      const float d = fabsf(x + 0.5f - p.x) + fabsf(y + 0.5f - p.y);
      if (!isNode(x, y) || d >= best) continue;
      best = d;
      c.ax = x;
      c.ay = y;
    }
  }
  c.sx = p.x < c.ax + 0.5f ? -1 : 1;
  c.sy = p.y < c.ay + 0.5f ? -1 : 1;
  p.from = p.to;
  p.to = c;
  p.crossing = false;
  p.wait = 0;
}

bool appear(Person &p, float nearest) {   // a new person near the player
  int gx = (int)floorf(me.x / PERIOD + 0.5f), gy = (int)floorf(me.y / PERIOD + 0.5f), d = rnd() >> 8 & 3;
  if (rnd() & 256) {                      // every second one on the street the player looks along
    const int q = (int)lroundf(me.camH / QUARTER_TURN) & 3;
    if (rnd() & 256) {
      gx += (int)unit(q).x;
      gy += (int)unit(q).y;
    }
    d = q + (rnd() >> 8 & 2);
  } else {
    gx += (int)(rnd() >> 8) % 3 - 1;
    gy += (int)(rnd() >> 8) % 3 - 1;
  }
  if (!street(gx * PERIOD, gy * PERIOD, d)) return false;
  const P2 e = unit(d);
  Person q = {};
  q.off = rnd() & 256 ? 0.385f : 0.455f;  // next to the curb or along the houses
  q.from = {gx * PERIOD, gy * PERIOD, 1, 1};
  const int8_t s = rnd() & 256 ? 1 : -1;
  if (e.x != 0) {
    q.from.sx = (int8_t)e.x;
    q.from.sy = s;
    q.to = q.from;
    q.to.ax += (int)e.x * PERIOD;
    q.to.sx = -(int8_t)e.x;
  } else {
    q.from.sy = (int8_t)e.y;
    q.from.sx = s;
    q.to = q.from;
    q.to.ay += (int)e.y * PERIOD;
    q.to.sy = -(int8_t)e.y;
  }
  const P2 a = placeOf(q.from, q.off), b = placeOf(q.to, q.off);
  const float t = (rnd() >> 8 & 255) / 256.0f;
  q.x = a.x + (b.x - a.x) * t;
  q.y = a.y + (b.y - a.y) * t;
  const float far = hypotf(q.x - me.x, q.y - me.y);
  if (far < nearest || far > 5) return false;
  if (rnd() & 256) turnBack(q);
  uint32_t used = 1;                      // 0 is the player; everybody else only once
  for (auto &o : people) if (o.mood && &o != &p) used |= 1u << o.who;
  int who = 1 + (rnd() >> 8) % (PEOPLE - 1);
  while (used >> who & 1) who = who % (PEOPLE - 1) + 1;
  q.who = who;
  q.mood = WALKS;
  q.speed = isFast(who) ? 0.2f : 0.09f + (rnd() >> 8 & 31) / 1000.0f;
  mark(q);
  p = q;
  return true;
}
static_assert(WALKERS < PEOPLE, "nobody walks around twice");

// ---------- What happens to them --------------------------------------------------------
// Keeps a person off the houses and out of the water; true if there was one in the way.
bool offWalls(Person &p, float m) {
  const float x = p.x, y = p.y;
  if (solid(x + m, y)) p.x = floorf(x + m) - m;
  else if (solid(x - m, y)) p.x = floorf(x - m) + 1 + m;
  if (solid(p.x, y + m)) p.y = floorf(y + m) - m;
  else if (solid(p.x, y - m)) p.y = floorf(y - m) + 1 + m;
  if (wet(p.x, p.y) && cellAt((int)floorf(p.x), (int)floorf(p.y)) >= PLOT) {
    float nx, ny;
    const float d = DRY - shoreAt(p.x, p.y, &nx, &ny);
    p.x += nx * d;
    p.y += ny * d;
  }
  return p.x != x || p.y != y;
}

void knock(Person &p, float vx, float vy) {
  p.mood = LIES;
  p.t = 0;
  p.vx = vx * 0.95f;
  p.vy = vy * 0.95f;
  p.vup = 0.35f + 0.4f * hypotf(vx, vy);
  p.up = max(p.up, 0.01f);
}

// The player's car as the people see it.
struct Threat {
  Body car;
  float c, s;                      // its heading
  float rx, ry;                    // from the car to the person
  float side() const { return -rx * s + ry * c; }
  bool shut(const Person &p, float out) const { return closed(p.x - s * out, p.y + c * out); }   // no room on this side?
};

void fall(Person &p, const Threat &t, float dt) {   // up in the air, sliding, lying
  const float nx = p.x + p.vx * dt, ny = p.y + p.vy * dt;
  if (closed(nx, ny)) {
    p.vx = p.vy = 0;
  } else {
    p.x = nx;
    p.y = ny;
  }
  offWalls(p, 0.06f);
  if (p.mood == LIES) {
    const float v = sqrtf(p.vx * p.vx + p.vy * p.vy);
    if (v > 0) {
      const float k = max(0.0f, 1 - (p.up > 0 ? 0.2f : 1.8f) * dt / v);
      p.vx *= k;
      p.vy *= k;
    }
    if (touches(t.car, p.x, p.y, 0.035f)) {         // never under the car: slides out to the side
      float s = t.side() < 0 ? -1 : 1;
      if (t.shut(p, s * 0.05f)) s = -s;
      const float qx = p.x - t.s * s * 1.2f * dt, qy = p.y + t.c * s * 1.2f * dt;
      if (!closed(qx, qy)) {
        p.x = qx;
        p.y = qy;
      }
    }
    if (p.t <= 3.2f) return;
    p.scared = 2.5f;
    p.noticed = false;
  } else {
    if (p.t <= 0.42f) return;
    p.scared = 1.6f;
    p.vx = p.vy = 0;
  }
  p.mood = WALKS;
  findWay(p);
}

void hitByCar(Person &p, const Threat &t) {
  if (touches(t.car, p.x, p.y, 0.018f)) {
    if (fabsf(me.v) > 0.12f) {
      float s = t.side() < 0 ? -0.3f : 0.3f;        // thrown ahead and to the side
      if (t.shut(p, s * 0.3f)) s = -s;
      knock(p, t.c * me.v - t.s * s, t.s * me.v + t.c * s);
      dropCoins(p.x, p.y, t.c * me.v * 1.5f, t.s * me.v * 1.5f);
      me.v *= 0.9f;
      addStars(isPolice(p.who) ? 2 : 1);
      return;
    }
    const float d = max(0.01f, sqrtf(t.rx * t.rx + t.ry * t.ry)), qx = p.x + t.rx / d * 0.01f, qy = p.y + t.ry / d * 0.01f;
    if (!closed(qx, qy)) {                          // a slow car only pushes
      p.x = qx;
      p.y = qy;
    }
  }
  for (auto &b : bodies) if (b.mode && nearTo(b, p.ix, p.iy, 205)) {
    const float vx = b.vx + b.c * b.v, vy = b.vy + b.s * b.v;
    if (vx * vx + vy * vy > 0.03f && touches(b, p.x, p.y, 0.015f)) {
      knock(p, vx, vy);
      return;
    }
  }
}

bool jumpsAway(Person &p, const Threat &t) {        // sees the car coming and jumps to the side
  const float v = fabsf(me.v), sg = me.v < 0 ? -1 : 1, ahead = (t.rx * t.c + t.ry * t.s) * sg, side = t.side();
  if (ahead < 0 || ahead > 0.8f) {
    p.noticed = false;
    return false;
  }
  if (p.noticed || v <= 0.15f || fabsf(side) >= 0.12f || ahead >= 0.17f + v * 0.5f) return false;
  p.noticed = true;                                 // one chance per car; one in five is too slow
  if ((rnd() >> 8) % 5 == 0) return false;
  float s = side < 0 ? -1 : 1;
  if (t.shut(p, s * 0.2f)) s = -s;
  p.mood = JUMPS;
  p.t = 0;
  p.vx = -t.s * s * 0.55f;
  p.vy = t.c * s * 0.55f;
  p.vup = 0.5f;
  p.up = 0.001f;
  return true;
}

void walk(Person &p, float dt) {
  const P2 to = placeOf(p.to, p.off);
  const float dx = to.x - p.x, dy = to.y - p.y, d = sqrtf(dx * dx + dy * dy);
  if (d < 0.02f) {
    nextCorner(p);
    return;
  }
  if (p.scared > 0) p.scared -= dt;
  p.dir = fabsf(dx) > fabsf(dy) ? (dx > 0 ? 0 : 2) : (dy > 0 ? 1 : 3);
  bool stop = false;
  for (auto &b : bodies) if (b.mode && nearTo(b, p.ix, p.iy, 819)) {
    const float bx = b.x - p.x, by = b.y - p.y;
    if (bx * dx + by * dy > 0 && bx * bx + by * by < 0.03f) stop = true;   // a car in the way
    // Before crossing, a car that comes is let through.
    const bool comes = b.v > 0.1f && -bx * b.c - by * b.s > 0 && fabsf(-bx * b.s + by * b.c) < 0.5f;
    if (p.crossing && d > 0.7f && comes && p.wait < 3) stop = true;
  }
  if (stop) {
    p.wait += dt;
    if (p.wait > 4) turnBack(p);
    return;
  }
  const float step = min(d, (p.scared > 0 ? 0.3f : p.speed) * dt);
  p.x += dx / d * step;
  p.y += dy / d * step;
  p.walked += step;
  if (offWalls(p, 0.03f)) findWay(p);
}

void movePeople(float dt) {
  Threat t = {};
  t.c = cosf(me.h);
  t.s = sinf(me.h);
  t.car.x = me.x;
  t.car.y = me.y;
  t.car.c = t.c;
  t.car.s = t.s;
  const float camC = cosf(me.camH), camS = sinf(me.camH);
  bool tried = false;              // at most one new person per picture
  const int most = nearby(1, activeWalkers, 5);
  for (int i = 0; i < WALKERS; i++) {
    Person &p = people[i];
    t.rx = p.x - me.x;
    t.ry = p.y - me.y;
    if (!p.mood || max(fabsf(t.rx), fabsf(t.ry)) > 5.2f || t.rx * camC + t.ry * camS < -1.8f) {   // far away or behind: better used ahead
      if (i >= most) {
        p.mood = AWAY;
        continue;
      }
      if (!tried) {
        tried = true;
        if (!appear(p, 2.8f) && fabsf(t.rx) + fabsf(t.ry) > 7) p.mood = AWAY;
      }
      if (!p.mood) continue;
    }
    p.t += dt;
    mark(p);
    if (p.up > 0 || p.vup > 0) {
      p.vup -= 2.6f * dt;
      p.up += p.vup * dt;
      if (p.up <= 0) {
        p.up = 0;
        p.vup = p.mood == LIES && p.vup < -0.3f ? -p.vup * 0.3f : 0;
      }
    }
    if (p.mood == LIES || p.mood == JUMPS) fall(p, t, dt);
    if (p.mood == LIES) continue;
    if (p.up < 0.06f) hitByCar(p, t);
    if (p.mood == LIES || p.mood == JUMPS || jumpsAway(p, t)) continue;
    walk(p, dt);
  }
}

void placePeople() {
  for (auto &p : people) p = {};
  for (int i = 0; i < activeWalkers && i < WALKERS; i++) for (int k = 0; k < 40 && !appear(people[i], 0.5f); k++) {}
}

}  // namespace world
