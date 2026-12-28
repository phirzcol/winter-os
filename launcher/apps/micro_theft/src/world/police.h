#pragma once
// Wanted stars and the police cars they bring.
#include "traffic.h"
#include "coins.h"

namespace world {

// ---------- Wanted stars ------------------------------------------------------------
// Hitting a person gives a star, a police officer two. One star goes away after a
// while without another hit, but only while no police car sees the player.
int stars = 0;
float starLeft = 0, starNew = 0;   // seconds until the next one goes; how long the new ones still blink
int starFrom = 0;                  // the first of the new ones
bool seen = false;                 // a police car sees the player

void addStars(int n) {
  starFrom = starNew > 0 ? min(starFrom, stars) : stars;
  stars = min(MAX_STARS, stars + n);
  starLeft = WORLD_STAR_SECONDS;
  starNew = 1.2f;
}
void coolDown(float dt) {
  if (starNew > 0) starNew -= dt;
  if (stars && !seen && (starLeft -= dt) <= 0) {
    stars--;
    starLeft = WORLD_STAR_SECONDS;
  }
}

// ---------- Police cars ---------------------------------------------------------------
// The more stars, the more cars and the faster. Far away they drive along the
// streets and turn to where the player is; when they see the player they drive
// straight there. Standing next to a police car for a moment means caught, and so
// does being hit too often.
const uint8_t COPS_AT[] = {0, 1, 2, 3, 4, 5};   // by the number of stars
const float COP_SPEED[] = {0.4f, 0.47f, 0.50f, 0.54f, 0.57f, 0.61f};
static_assert(sizeof COPS_AT == MAX_STARS + 1 && sizeof COP_SPEED / sizeof *COP_SPEED == MAX_STARS + 1, "one entry for each number of stars");
const float HIT_EVERY = 2;                 // seconds until the next hit counts
float copIn = 0, held = 0, caughtFor = 0;  // until the next car; next to one for so long; how long the message still stays
int lost = 0;                              // coins that are lost this time
int copHits = 0;                           // hits so far
float hitLeft = 0;                         // time since the last one, counted down

// Nothing between two places? `drive`: water is in the way too.
bool freeLine(float x0, float y0, float x1, float y1, bool drive = false) {
  const float dx = x1 - x0, dy = y1 - y0;
  const int n = (int)(max(fabsf(dx), fabsf(dy)) * 5) + 1;
  for (int i = 1; i < n; i++) {
    const float x = x0 + dx * i / n, y = y0 + dy * i / n;
    if (solid(x, y) || (drive && wet(x, y))) return false;
  }
  return true;
}
bool inView(float x, float y) {
  const float c = cosf(me.camH), s = sinf(me.camH), dx = x - me.camX, dy = y - me.camY, f = dx * c + dy * s, l = -dx * s + dy * c;
  return f > 0 && f < 5.5f && fabsf(l) < f * 1.1f + 0.2f && freeLine(me.camX, me.camY, x, y);
}

void towardPlayer(Body &b) {   // the turn that leads closest to the player
  float best = 1e9f;
  for (char w : {'S', 'R', 'L'}) {
    if (!street(b.ax, b.ay, turned(b.dir, w))) continue;
    const P2 n = unit(turned(b.dir, w));
    const float d = fabsf(b.ax + 0.5f + n.x * 2 - me.x) + fabsf(b.ay + 0.5f + n.y * 2 - me.y) + (w == 'S' ? 0 : 0.1f);
    if (d < best) {
      best = d;
      b.what = w;
    }
  }
}

void chase(Body &b, float dt) {
  const float dx = me.x - b.x, dy = me.y - b.y, d = sqrtf(dx * dx + dy * dy);
  const bool sees = d < 4 && freeLine(b.x, b.y, me.x, me.y, true);
  float wx, wy, want = COP_SPEED[stars];
  if (sees) {
    seen = seen || d < 3;
    const float lead = min(d, 0.8f) * 0.5f / WORLD_SPEED * me.v;   // to where the player will be
    wx = dx + cosf(me.h) * lead;
    wy = dy + sinf(me.h) * lead;
    const float far = max(0.01f, sqrtf(wx * wx + wy * wy)), k = min(1.0f, 0.4f / far);
    wx *= k;
    wy *= k;
    if (d < 0.5f) want = min(want, max(0.25f, fabsf(me.v) + 0.15f));   // next to the player: push, not crash
    b.go = true;                       // the place on the street has to be found again
  } else {
    if (b.go) {
      findStreet(b);
      b.go = false;
    }
    Way w = wayOn(b, 0.25f);
    if (w.a < -0.6f) towardPlayer(b);
    if (w.done) {
      passed(b);
      towardPlayer(b);
      w = wayOn(b, 0.25f);
    }
    if (w.turning) want = min(want, 0.38f);
    else w.aimQ = 0.02f;               // in the middle of the street, the others make room
    const P2 e = unit(b.dir), r = unit(b.dir + 1);
    const float dA = w.aimA - w.a, dQ = w.aimQ - w.q;
    wx = e.x * dA + r.x * dQ;
    wy = e.y * dA + r.y * dQ;
  }
  // Around cars that are in the way.
  for (auto &o : bodies) if (o.mode && &o != &b && nearTo(o, b.ix, b.iy, 600)) {
    const float ox = o.x - b.x, oy = o.y - b.y, f = ox * b.c + oy * b.s, l = -ox * b.s + oy * b.c;
    if (f < 0.05f || f > 0.5f || fabsf(l) > 0.14f || (sees && f > d)) continue;
    const float side = (l > 0 ? -1 : 1) * (0.17f - fabsf(l));
    wx -= b.s * side;
    wy += b.c * side;
    if (f < 0.25f) want = min(want, max(0.2f, o.v + 0.05f));
  }
  if (b.pushy > 0) {                   // stuck: back off, turning toward the player
    b.pushy -= dt;
    b.v += constrain(-0.25f - b.v, -2 * dt, 2 * dt);
    steer(b, wx, wy);
    b.w = -b.w;
  } else {
    steer(b, wx, wy);
    if (fabsf(b.w) > 3 * b.v) want = min(want, 0.36f);
    b.v += constrain(want - b.v, -2.4f * dt, 0.8f * dt);
  }
  b.brake = false;
  if ((b.since += dt) > 1.2f) {
    if (fabsf(b.x - b.px) + fabsf(b.y - b.py) < 0.1f && d > 0.35f && b.pushy <= 0) b.pushy = 0.9f;
    b.px = b.x;
    b.py = b.y;
    b.since = 0;
  }
}

void sendCop() {   // one more car, somewhere the player does not look
  for (int i = COP0; i < BODIES; i++) {
    Body &b = bodies[i];
    if (b.mode) continue;
    if (!enter(b, 2.4f)) return;
    if (inView(b.x, b.y) || hypotf(b.x - me.x, b.y - me.y) > 5) {
      b.mode = NONE;
      return;
    }
    b.mode = CHASES;
    b.paint = COPCAR;
    b.px = b.x;
    b.py = b.y;
    copIn = WORLD_COP_EVERY;
    return;
  }
}

void movePolice(float dt) {
  seen = false;
  int n = 0;
  float nearest = 9;
  for (int i = COP0; i < BODIES; i++) {
    Body &b = bodies[i];
    if (!b.mode) continue;
    const float d = max(fabsf(b.x - me.x), fabsf(b.y - me.y));
    if (d > 6.5f || (b.mode != CHASES && d > 3 && !inView(b.x, b.y))) {
      b.mode = NONE;
      continue;
    }
    if (b.mode != CHASES) {
      if (!stars || b.mode != DRIVES) continue;
      b.mode = CHASES;
      b.go = true;
    }
    if (!stars) {                      // nobody wanted any more: siren off
      const float v = b.v;
      rejoin(b);
      b.v = v;
      continue;
    }
    n++;
    nearest = min(nearest, d);
  }
  if (stars && n < COPS_AT[stars] && (copIn -= dt) <= 0) sendCop();
  const bool holds = stars && nearest < 0.36f && fabsf(me.v) < 0.17f;
  held = holds ? held + dt : max(0.0f, held - dt * 0.6f);
  if (hitLeft > 0) hitLeft -= dt;
  if (!stars) copHits = 0;
  if (held > WORLD_HOLD_SECONDS || copHits >= WORLD_HITS) {
    caughtFor = WORLD_CAUGHT_SECONDS;
    lost = (coins + 1) / 2;
    held = 0;
  }
}

void policeHit() {   // a police car ran into the player
  if (!stars || hitLeft > 0) return;
  copHits++;
  hitLeft = HIT_EVERY;
}

void letGo() {       // after the message: no stars, half the coins, and on
  coins -= lost;
  stars = copHits = 0;
  starNew = hitLeft = toTurn = 0;
}

void placePolice() {
  stars = copHits = 0;
  starLeft = starNew = copIn = held = caughtFor = hitLeft = 0;
  seen = false;
}

}  // namespace world
