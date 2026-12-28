#pragma once
// The player's car, the camera behind it, and the driver who takes over when
// nobody plays.
#include "island.h"

namespace world {

struct State {
  float x, y, h, v, turn;     // place, heading, speed
  float camX, camY, camH, t;
} me;
P2 good = {0, 0};             // the last place outside of all houses
bool braking = false;

// ---------- The player drives ---------------------------------------------------
// Every click asks for a bit more turn; the car takes it as fast as its steering
// allows.
const float CLICK = 18 * HALF_TURN / 180;   // 20 clicks are a full turn of the knob and of the car
const float BEND = 5.5f;             // 1 / smallest radius
float toTurn = 0;                    // what is left of the turn the player asked for

void drivePlayer(float dt, int clicks) {
#if defined(PAPP_PLATFORM)
  (void)clicks;
  float st = board::steerAxis();
  float gas = board::throttle();
  float brk = board::brake();
  toTurn = 0;
  braking = (brk > 0.15f);
  float targetSpeed;
  if (brk > 0.15f) {
    /* Brake hard, then smoothly back into reverse when held! */
    targetSpeed = -0.30f * brk;
  } else {
    float base = WORLD_SPEED + (WORLD_SPEED_TURN - WORLD_SPEED) * fabsf(st);
    targetSpeed = base * (1.0f + 0.48f * gas);
  }
  float accel = (targetSpeed < me.v) ? 1.8f : (me.v < 0 ? 2.2f : 0.95f);
  me.v += constrain(targetSpeed - me.v, -accel * dt, accel * dt);
  float steerDir = (me.v < -0.04f) ? -st : st;
  float turnRate = max(fabsf(me.v), 0.36f) * 4.2f;
  me.h = wrapAngle(me.h + steerDir * turnRate * dt);
#else
  toTurn = constrain(toTurn + clicks * CLICK, -3.6f, 3.6f);
  braking = false;
  const float speed = WORLD_SPEED + (WORLD_SPEED_TURN - WORLD_SPEED) * min(1.0f, fabsf(toTurn) / 0.7f);
  me.v += constrain(speed - me.v, -1.4f * dt, (me.v < 0 ? 2.0f : 0.7f) * dt);
  const float most = max(fabsf(me.v), 0.3f) * BEND * dt, step = constrain(toTurn * min(1.0f, dt * 8), -most, most);
  me.h = wrapAngle(me.h + step);
  toTurn -= step;
#endif
}

// ---------- The car drives by itself ----------------------------------------------
// It aims at a point a little ahead on its path, like a person would.
const float LANE = 0.105f;           // lane next to the middle of the street
const char PLAN[] = "RLSRULRSLU";    // right, left, straight, U-turn
P2 path[96];
int pathN = 0;
int atX, atY, dir, plan = 0;         // the next intersection, the heading, and what to do there

void addPoint(float x, float y) { if (pathN < 96) path[pathN++] = {x, y}; }
void addLine(P2 a, P2 b) {
  const float d = hypotf(b.x - a.x, b.y - a.y);
  const int n = max(1, (int)(d / 0.1f));
  for (int i = 1; i <= n; i++) addPoint(a.x + (b.x - a.x) * i / n, a.y + (b.y - a.y) * i / n);
}

void addTurn(char what) {   // through the intersection, then up to shortly before the next one
  const P2 A = {atX + 0.5f, atY + 0.5f}, e = unit(dir), r = unit(dir + 1);
  auto to = [&](char w) { return (w == 'R' ? dir + 1 : w == 'L' ? dir + 3 : w == 'U' ? dir + 2 : dir) & 3; };
  for (const char *other = "SRL"; !street(atX, atY, to(what));) what = *other++;   // no street there: another way
  const int nd = to(what);
  const P2 e2 = unit(nd), r2 = unit(nd + 1), last = path[pathN - 1];
  auto at = [&](float along, float side) { return P2{A.x + e.x * along + r.x * side, A.y + e.y * along + r.y * side}; };
  if (what == 'S') addLine(last, at(0.6f, LANE));
  else if (what == 'U') {
    const P2 p[] = {at(-0.35f, 0.2f), at(-0.05f, 0.22f), at(0.17f, 0.08f), at(0.17f, -0.1f), at(-0.03f, -0.22f), at(-0.3f, -0.2f), at(-0.6f, -LANE)};
    for (P2 q : p) addLine(path[pathN - 1], q);
  } else {
    const P2 a = at(-0.5f, LANE), c = {A.x + (r.x + r2.x) * LANE, A.y + (r.y + r2.y) * LANE};
    const P2 b = {A.x + r2.x * LANE + e2.x * 0.5f, A.y + r2.y * LANE + e2.y * 0.5f};
    addLine(last, a);
    for (int i = 1; i <= 10; i++) {
      const float t = i / 10.0f, u = 1 - t;
      addPoint(u * u * a.x + 2 * u * t * c.x + t * t * b.x, u * u * a.y + 2 * u * t * c.y + t * t * b.y);
    }
  }
  dir = nd;
  atX += (int)e2.x * PERIOD;
  atY += (int)e2.y * PERIOD;
  addLine(path[pathN - 1], {atX + 0.5f + r2.x * LANE - e2.x * 0.62f, atY + 0.5f + r2.y * LANE - e2.y * 0.62f});
}

// The speed that keeps a distance to whatever is ahead (traffic.h). `self` is
// not set for the player's car. `by`: the car that is in the way.
struct Body;
float clearAhead(float x, float y, float c, float s, const Body *self, const Body **by);

void driveItself(float dt) {
  const float LOOK = 0.3f;
  int near = 0;
  float best = 1e9f;
  for (int i = 0; i < min(pathN, 12); i++) {
    const float d = hypotf(path[i].x - me.x, path[i].y - me.y);
    if (d < best) { best = d; near = i; }
  }
  if (near > 0) {
    memmove(path, path + near, (pathN - near) * sizeof(P2));
    pathN -= near;
  }
  if (pathN < 25) {
    addTurn(PLAN[plan]);
    plan = (plan + 1) % (sizeof PLAN - 1);
  }
  P2 aim = path[min(pathN - 1, 3)];
  for (int i = 0; i < pathN; i++) if (hypotf(path[i].x - me.x, path[i].y - me.y) >= LOOK) { aim = path[i]; break; }
  const float want = 2 * sinf(wrapAngle(atan2f(aim.y - me.y, aim.x - me.x) - me.h)) / LOOK;   // 1 / radius
  me.turn += (constrain(want, -BEND, BEND) - me.turn) * min(1.0f, dt * 12);
  float speed = fabsf(me.turn) > 1.2f ? WORLD_SPEED_TURN : WORLD_SPEED;
  speed = min(speed, clearAhead(me.x, me.y, cosf(me.h), sinf(me.h), nullptr, nullptr));
  static float waits = 0;   // stuck face to face with another car: creep on after a while
  waits = speed < 0.03f ? min(4.0f, waits + dt) : max(0.0f, waits - 2 * dt);
  if (waits > 2.5f) speed = 0.15f;
  braking = speed < me.v - 0.03f;
  me.v += constrain(speed - me.v, -1.4f * dt, 0.6f * dt);
  me.h = wrapAngle(me.h + me.v * me.turn * dt);
}

// ---------- The camera ------------------------------------------------------------
// It follows a bit later than the car turns, and comes closer when there is a
// house behind the car. If that is not enough it goes into the house, and the
// house is not drawn.
float camDist = CAMDIST;
void moveCamera(float dt) {
  me.camH = wrapAngle(me.camH + wrapAngle(me.h - me.camH) * min(1.0f, dt * 3.2f));
  const float cx = cosf(me.camH), cy = sinf(me.camH);
  auto isFree = [&](float d) {
    const float m = 0.06f, x = me.x - cx * d, y = me.y - cy * d;
    return !solid(x - m, y - m) && !solid(x + m, y - m) && !solid(x - m, y + m) && !solid(x + m, y + m);
  };
  float dist = CAMDIST;
  while (dist > 0.36f && !isFree(dist)) dist -= 0.02f;
  camDist += (dist - camDist) * min(1.0f, dt * 6);
  me.camX = me.x - cx * camDist;
  me.camY = me.y - cy * camDist;
}

// On the road along the bay, to the north.
void placeCar() {
  atX = 28;
  atY = 40;
  dir = 3;
  plan = 0;
  me = {atX + 0.5f + LANE, atY + 3.4f, -QUARTER_TURN, 0, 0, 0, 0, 0, 0};
  me.camH = me.h;
  toTurn = 0;
  pathN = 0;
  addPoint(me.x, me.y);
  addLine({me.x, me.y}, {me.x, atY + 1.1f});
  camDist = CAMDIST;
  moveCamera(0);
}

}  // namespace world
