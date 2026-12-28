#pragma once
// Everything that runs into something.
#include "traffic.h"

namespace world {

void policeHit();       // police.h

void bumps() {
  Body p = {};   // the player's car
  p.mode = PLAYER;
  p.x = me.x;
  p.y = me.y;
  p.c = cosf(me.h);
  p.s = sinf(me.h);
  p.vx = p.c * me.v;
  p.vy = p.s * me.v;
  const int mx = (int)floorf(me.x), my = (int)floorf(me.y);
  bool broke = false;
  for (int cy = my - 1; cy <= my + 1; cy++) for (int cx = mx - 1; cx <= mx + 1; cx++) broke |= hitRoadside(p, cx, cy);
  if (broke) {
    p.vx *= 0.7f;
    p.vy *= 0.7f;
  }
  const int mex = (int)(me.x * 1024), mey = (int)(me.y * 1024), REACH = 260;
  for (int i = 0; i < BODIES; i++) {
    Body &b = bodies[i];
    if (!b.mode) continue;
    if (nearTo(b, mex, mey, REACH) && collide(p, b, 0.4f, true) && b.mode == CHASES) policeHit();
    for (int j = i + 1; j < BODIES; j++)
      if (bodies[j].mode && nearTo(bodies[j], b.ix, b.iy, REACH)) collide(b, bodies[j], 0.5f, true);
    const int bx = (int)floorf(b.x), by = (int)floorf(b.y);
    if (b.vx != 0 || b.vy != 0 || b.pushy > 0 || b.mode == CHASES || cellAt(bx, by) >= PLOT) {
      hitRoadside(b, bx, by);
      outOfHouses(b);
      outOfWater(b);
    }
  }
  for (auto &b : bodies) if (b.mode && nearTo(b, mex, mey, REACH)) collide(p, b, 1, false);   // what still overlaps cannot give way
  me.v = p.vx * p.c + p.vy * p.s;
  float cap = 9;
  outOfHouses(p, &cap);
  outOfWater(p, &cap);
  if (!closed(p.x, p.y)) {
    good = {p.x, p.y};
  } else if (fabsf(good.x - p.x) + fabsf(good.y - p.y) < 1) {   // never inside a house or in the water, however many cars push
    p.x = good.x;
    p.y = good.y;
  } else {
    p.x = floorf(p.x / PERIOD + 0.375f) * PERIOD + 0.5f;        // cannot happen; the middle of the next street
  }
  // At a wall the police car has to give way.
  for (int i = COP0; i < BODIES; i++) if (bodies[i].mode && nearTo(bodies[i], mex, mey, REACH)) collide(p, bodies[i], 0, false);
  me.x = p.x;
  me.y = p.y;
  me.v = constrain(me.v, -cap, cap);
}

}  // namespace world
