#pragma once
// The driving game (rules and top-down view) and the two end screens.
#include "config.h"
#include "gfxutil.h"
#include "hud.h"
#include "sprites.h"

namespace game {

enum Type : uint8_t { CIV, TAXI, POLICE };
enum Result { RUNNING, CAUGHT, WANTED };
struct Car { float x, y, v, tx; uint8_t type, col; bool alive; float py = 0; };   // py: y one frame ago
enum Pickup : uint8_t { PICK_COIN, PICK_STAR, PICK_SUPER };   // gold coin, white star, blue super star
struct Coin { float x, y; bool alive; uint8_t kind = PICK_COIN; };

const int MAX_CARS = 12;
const int MAX_COINS = 12;
const int PLAYER_Y = 150;   // leaves room below to see police coming
const int ROAD_L = 66, ROAD_W = 108;
const float LANES[3] = {86, 120, 154};
const float ROAD_MID = ROAD_L + ROAD_W / 2.0f;   // the views put this in the middle of the screen

Car cars[MAX_CARS];
Coin coins[MAX_COINS];
float px, scroll, t, spawnIn, flash, invuln, warn;
float coinIn, coinPop;   // time to the next coin row; short pop after a pickup
float starIn, bonus;     // time to the next road star; short ring after picking one up
bool bonusSuper;         // that ring is blue (super star) instead of white
int lane, stars, coinCount;
int endChoice = 0;       // end screen: 0 = retry, 1 = back to the menu
bool firstPolice;      // the early police car has come
float firstPoliceAt;   // when it comes this run (random)

// The same rules run under both cameras. The 3D road is faster and longer,
// so its speeds and distances are stretched by `stretch`.
bool view3d = false;
float stretch = 1;                    // speed and distance factor of the current view
float ahead = PLAYER_Y + 30;          // how far ahead of the player things appear
void setView3d(bool on) {
  view3d = on;
  stretch = on ? SPEED_3D : 1;
  ahead = on ? AHEAD_3D : PLAYER_Y + 30;
}
float spawnY() { return PLAYER_Y - ahead; }

// How close a car must be to count as a hit, in game px. Seen from above, the
// car bodies (20 x 34) show the truth. From behind, a car looks clear of you
// long before its full length has passed, so the zone is shorter in that view.
// Police need a clearer overlap than traffic, because that hit ends the run.
const float HIT_SIDE = 18, CATCH_SIDE = 13;
float hitAhead(bool cop) { return view3d ? (cop ? 14 : 16) : (cop ? 26 : 30); }
float hitBehind(bool cop) { return view3d ? (cop ? 22 : 12) : (cop ? 26 : 30); }

float frand(float a, float b) { return a + (b - a) * (esp_random() % 10000) / 10000.0f; }

void reset() {
  for (auto &c : cars) c.alive = false;
  for (auto &c : coins) c.alive = false;
  coinIn = 1.5f;
  coinPop = 0;
  starIn = frand(STAR_GAP_MIN, STAR_GAP_MAX);
  bonus = 0;
  coinCount = 0;
  lane = 1;
  px = LANES[lane];
  scroll = t = 0;
  spawnIn = 1.0f;
  flash = invuln = 0;
  warn = -1;
  stars = 0;
  firstPolice = false;
  firstPoliceAt = frand(FIRST_POLICE_MIN, FIRST_POLICE_MAX);
}

// The road moves and nothing else happens: for a screen that shows the empty road.
void cruise(float dt) { scroll += stretch * ROAD_SPEED_START * dt; }

float roadSpeed() { return stretch * min(ROAD_SPEED_MAX, ROAD_SPEED_START + ROAD_SPEED_RAMP * t); }
float policeSpeed() { return min(POLICE_SPEED_MAX, POLICE_SPEED_START + POLICE_SPEED_RAMP * t); }
int laneOf(float x) { return constrain((int)lroundf((x - LANES[0]) / (LANES[1] - LANES[0])), 0, 2); }

Car *freeSlot() {
  for (auto &c : cars) if (!c.alive) return &c;
  return nullptr;
}
Car *police() {
  for (auto &c : cars) if (c.alive && c.type == POLICE) return &c;
  return nullptr;
}
// No traffic within `gap` px of y in lane l (ignores `self`).
bool laneClear(int l, float y, float gap, const Car *self) {
  for (auto &o : cars)
    if (&o != self && o.alive && o.type != POLICE && laneOf(o.tx) == l && fabsf(o.y - y) < gap) return false;
  return true;
}

void spawnTraffic() {
  Car *c = freeSlot();
  if (!c) return;
  for (int tries = 0; tries < 3; tries++) {
    int l = esp_random() % 3;
    if (!laneClear(l, spawnY(), 70 * stretch, nullptr)) continue;
    *c = {LANES[l], spawnY(), frand(TRAFFIC_SPEED_MIN, TRAFFIC_SPEED_MAX) * stretch, LANES[l],
          (uint8_t)((int)(esp_random() % 100) < TAXI_PERCENT ? TAXI : CIV),
          (uint8_t)(esp_random() % 3), true};
    return;
  }
}

// A short row of coins in one lane.
void spawnCoins() {
  int l = esp_random() % 3;
  for (int i = 0; i < COIN_ROW; i++) {
    Coin *c = nullptr;
    for (auto &k : coins) if (!k.alive) { c = &k; break; }
    if (!c) return;
    *c = {LANES[l], spawnY() - i * COIN_SPACING * stretch, true};
  }
}

// A star that takes wanted stars away: white removes one, the rarer blue one removes all.
void spawnRoadStar() {
  for (auto &k : coins) {
    if (k.alive) continue;
    bool super = (int)(esp_random() % 100) < SUPER_STAR_PERCENT;
    k = {LANES[esp_random() % 3], spawnY(), true, (uint8_t)(super ? PICK_SUPER : PICK_STAR)};
    return;
  }
}

void spawnPolice() {
  Car *c = freeSlot();
  if (c) *c = {LANES[lane], 255, 0, LANES[lane], POLICE, 0, true};   // takes your lane, then stays in it
  if (DEBUG_LOG) Serial.printf("%.2f police spawn lane %d\n", t, lane);
}

// Traffic in the police lane moves over to make room.
void giveWay() {
  Car *p = police();
  if (!p || p->y > 250) return;
  int pl = laneOf(p->x);
  for (auto &c : cars) {
    if (!c.alive || c.type == POLICE || laneOf(c.tx) != pl) continue;
    int opts[2], n = 0;
    if (pl == 1) {
      int first = esp_random() % 2 ? 0 : 2;
      opts[n++] = first;
      opts[n++] = 2 - first;
    } else {
      opts[n++] = 1;
    }
    // Never cut in right in front of the player.
    bool nearPlayer = c.y > PLAYER_Y - 80 * stretch && c.y < PLAYER_Y + 40;
    for (int i = 0; i < n; i++) {
      if (nearPlayer && opts[i] == lane) continue;
      if (laneClear(opts[i], c.y, 40 * stretch, &c)) { c.tx = LANES[opts[i]]; break; }
    }
  }
}

Result update(float dt, int clicks) {
  t += dt;
  float speed = roadSpeed();
  scroll += speed * dt;

  int before = lane;
  lane = constrain(lane + clicks, 0, 2);
  if (DEBUG_LOG && clicks) Serial.printf("%.2f lane %d -> %d (clicks %d) px=%.0f\n", t, before, lane, clicks, px);
  px += (LANES[lane] - px) * min(1.0f, dt * LANE_SLIDE);

  spawnIn -= dt;
  if (spawnIn <= 0) {
    spawnIn = max(SPAWN_MIN, SPAWN_START - SPAWN_RAMP * t) * frand(0.8f, 1.2f);
    float chance = POLICE_CHANCE + stars * POLICE_PER_STAR;
    if (t > POLICE_AFTER && !police() && warn < 0 && frand(0, 1) < chance) warn = POLICE_WARNING;
    else spawnTraffic();
  }
  if (!firstPolice && FIRST_POLICE_MAX > 0 && t > firstPoliceAt && !police() && warn < 0) {
    firstPolice = true;
    warn = POLICE_WARNING;
  }
  if (warn >= 0) {
    warn -= dt;
    if (warn < 0) spawnPolice();
  }

  // Coins and stars lie on the road. Driving over one picks it up.
  coinIn -= dt;
  coinPop -= dt;
  if (coinIn <= 0) {
    coinIn = frand(COIN_GAP_MIN, COIN_GAP_MAX);
    spawnCoins();
  }
  starIn -= dt;
  bonus -= dt;
  if (starIn <= 0) {
    starIn = frand(STAR_GAP_MIN, STAR_GAP_MAX);
    if (stars > 0) spawnRoadStar();   // only useful while you are wanted
  }
  for (auto &c : coins) {
    if (!c.alive) continue;
    float prev = c.y;
    c.y += speed * dt;
    if (fabsf(c.x - px) < 18 && c.y > PLAYER_Y - 22 && prev < PLAYER_Y + 22) {
      c.alive = false;
      if (c.kind == PICK_COIN) {
        coinCount++;
        coinPop = 0.2f;
      } else {
        bonusSuper = c.kind == PICK_SUPER;
        stars = bonusSuper ? 0 : max(0, stars - 1);
        bonus = 0.3f;
      }
    } else if (c.y > 290) {
      c.alive = false;
    }
  }

  giveWay();
  for (auto &c : cars) c.py = c.y;
  for (auto &c : cars) {
    if (!c.alive) continue;
    if (c.type == POLICE) continue;
    c.y += (speed - c.v) * dt;
    float step = YIELD_SPEED * dt;
    c.x += constrain(c.tx - c.x, -step, step);
    if (c.y > 280) c.alive = false;
  }
  // Police drive straight up their lane and brake behind a car that can't move over.
  if (Car *p = police()) {
    // Once past the player they pull away at road pace.
    p->y -= policeSpeed() * (p->y < PLAYER_Y - 30 ? stretch : 1) * dt;
    for (auto &c : cars)
      if (c.alive && c.type != POLICE && fabsf(c.x - p->x) < 20 && c.y < p->y && p->y - c.y < POLICE_GAP)
        p->y = c.y + POLICE_GAP;
    if (p->y < spawnY() - 20) p->alive = false;
  }
  // A car that catches up with a slower one in its lane takes its speed.
  for (auto &a : cars)
    for (auto &b : cars)
      if (&a != &b && a.alive && b.alive && a.type != POLICE && b.type != POLICE &&
          laneOf(a.tx) == laneOf(b.tx) && a.y < b.y && b.y - a.y < 40)
        a.v = b.v;

  // Collisions: only real overlaps count (see hitAhead). The path since the last
  // frame is checked, so a fast car can't jump over the player.
  flash -= dt;
  invuln -= dt;
  for (auto &c : cars) {
    if (!c.alive) continue;
    bool cop = c.type == POLICE;
    if (fabsf(c.x - px) >= (cop ? CATCH_SIDE : HIT_SIDE)) continue;
    if (max(c.y, c.py) <= PLAYER_Y - hitAhead(cop) || min(c.y, c.py) >= PLAYER_Y + hitBehind(cop)) continue;
    if (DEBUG_LOG) {
      Serial.printf("%.2f HIT type=%d car x=%.0f y=%.0f tx=%.0f | px=%.0f lane=%d invuln=%.2f\n",
                    t, c.type, c.x, c.y, c.tx, px, lane, invuln);
      if (Car *p = police()) Serial.printf("      police x=%.0f y=%.0f\n", p->x, p->y);
    }
    if (c.type == POLICE) return CAUGHT;
    if (invuln > 0) continue;
    c.alive = false;
    flash = 0.25f;
    invuln = 0.6f;
    if (++stars >= MAX_STARS) return WANTED;
  }
  return RUNNING;
}

// ---------- drawing --------------------------------------------------------
const uint16_t RED = C(0xff2a40), BLUE = C(0x2a7aff);
const int FLASH_EDGE[3] = {6, 4, 4}, SIREN_EDGE[3] = {16, 10, 10};   // bands along the screen edge, per screen::Shape

// Game px to screen px, across the road, in the top-down view.
int offX() { return screen::cx - (int)ROAD_MID; }

void lights(int x, int y, int h) {
  gfx->fillRect(x - 8, y - h, 4, 2, C(0xfff6b0));
  gfx->fillRect(x + 4, y - h, 4, 2, C(0xfff6b0));
  gfx->fillRect(x - 8, y + h - 2, 4, 2, C(0xff2a2a));
  gfx->fillRect(x + 4, y + h - 2, 4, 2, C(0xff2a2a));
}
void glass(int x, int y, uint16_t g) {
  gfx->fillRoundRect(x - 7, y - 9, 14, 7, 2, g);
  gfx->fillRect(x - 7, y + 7, 14, 4, g);
}
bool sirenPhase(uint32_t ms) { return (ms / 150) % 2; }

// Red/blue glow around a police car, drawn under all cars.
void policeGlow(const Car &c, uint32_t ms) {
  int x = (int)c.x + offX(), y = (int)c.y;
  if (sirenPhase(ms)) {
    gfx->fillCircle(x - 4, y, 16, C(0x3a0618));
    gfx->fillCircle(x - 4, y, 10, C(0x8a1030));
  } else {
    gfx->fillCircle(x + 4, y, 16, C(0x06103a));
    gfx->fillCircle(x + 4, y, 10, C(0x1a3aa0));
  }
}

void drawCar(const Car &c, uint32_t ms) {
  int x = (int)c.x + offX(), y = (int)c.y;
  switch (c.type) {
    case CIV: {
      static const uint32_t cols[3] = {0x7fb3ff, 0xb7a6ff, 0x8fe3c0};
      gfx->fillRoundRect(x - 10, y - 17, 20, 34, 5, C(cols[c.col]));
      glass(x, y, C(0x1c2238));
      lights(x, y, 17);
      break;
    }
    case TAXI: {
      gfx->fillRoundRect(x - 10, y - 17, 20, 34, 5, C(0xffd34d));
      uint16_t k = C(0x111111);
      for (int i = -12; i < 12; i += 4) {
        gfx->fillRect(x - 10, y + i, 2, 2, k); gfx->fillRect(x - 8, y + i + 2, 2, 2, k);
        gfx->fillRect(x + 8, y + i, 2, 2, k);  gfx->fillRect(x + 6, y + i + 2, 2, 2, k);
      }
      glass(x, y, C(0x1a1a2a));
      gfx->fillRect(x - 6, y - 1, 12, 5, C(0xffffff));
      lights(x, y, 17);
      break;
    }
    case POLICE: {
      uint16_t dark = C(0x2a2a33);
      gfx->fillRoundRect(x - 10, y - 17, 20, 34, 5, C(0xf4f4f4));
      gfx->fillRoundRect(x - 10, y - 17, 20, 8, 5, dark);
      gfx->fillRoundRect(x - 10, y + 10, 20, 7, 4, dark);
      gfx->drawRoundRect(x - 10, y - 17, 20, 34, 5, C(0xffffff));
      glass(x, y, C(0x1a2a3a));
      bool a = sirenPhase(ms);
      gfx->fillRect(x - 7, y - 1, 7, 3, a ? RED : C(0x5a1020));
      gfx->fillRect(x, y - 1, 7, 3, a ? C(0x1a3070) : BLUE);
      break;
    }
  }
}
void drawPlayer(int x, int y) {
  gfx->fillRoundRect(x - 10, y - 17, 20, 34, 5, C(0xff3ea5));
  glass(x, y, C(0x2b0035));
  gfx->fillRect(x - 7, y - 2, 14, 8, C(0xe0308f));
  lights(x, y, 17);
}

float coinSpin(uint32_t ms, float phase) { return fabsf(cosf(ms * 0.006f + phase)); }

// A star lying on the road: white, or blue with a white heart for the super star.
void drawRoadStar(int x, int y, float r, bool super) {
  if (r < 2) { gfx->fillRect(x - 1, y - 1, 3, 3, super ? C(0x7fd4ff) : C(0xffffff)); return; }
  if (!super) { outlinedStar(x, y, r, C(0xffffff), C(0x0a0014)); return; }
  outlinedStar(x, y, r * 1.2f, C(0x7fd4ff), C(0x1a4fd0));
  star(x, y, r * 0.55f, C(0xffffff));
}

// Any pickup in the top-down view or as a flat picture.
void drawPickup(const Coin &c, int x, int y, float r, uint32_t ms) {
  if (c.kind == PICK_COIN) hud::drawCoin(x, y, r, coinSpin(ms, c.x * 0.2f));
  else drawRoadStar(x, y, r * 1.4f, c.kind == PICK_SUPER);
}

// Wanted stars, coins, and the ring after a crash or a pickup. Shared by both
// views. `plates` puts a dark plate behind stars and coins, for a view that is
// busy up there.
const int HUD_PLATE_H = 20;

void drawHud(bool plates = false) {
  if (plates) {
    const int top = hud::row() - HUD_PLATE_H / 2, r = HUD_PLATE_H / 2;
    char number[8];
    snprintf(number, sizeof number, "%d", coinCount);
    const int coinsW = hud::coinsWidth(number);
    gfx->fillRoundRect(hud::inset() - 3, top, MAX_STARS * hud::STAR_GAP + 4, HUD_PLATE_H, r, hud::EDGE);
    gfx->fillRoundRect(screen::w - hud::inset() - coinsW - 4, top, coinsW + 7, HUD_PLATE_H, r, hud::EDGE);
  }
  for (int i = 0; i < MAX_STARS; i++) hud::drawStar(i, i < stars ? hud::STAR_ON : hud::STAR_OFF);
  hud::drawCoins(coinCount, coinPop > 0);
  const int edge = FLASH_EDGE[screen::shape()];
  if (flash > 0) edgeGlow(edge, RED);
  else if (bonus > 0) edgeGlow(edge, bonusSuper ? C(0x7fd4ff) : C(0xffffff));
}

// Flashing red/blue marker at the bottom of the lane the police are coming up in.
void sirenMarker(float x, uint32_t ms) {
  int cx = (int)x + offX(), y = screen::h - 16;
  bool a = sirenPhase(ms);
  gfx->fillRoundRect(cx - 13, y, 12, 6, 2, a ? RED : C(0x5a1020));
  gfx->fillRoundRect(cx + 1, y, 12, 6, 2, a ? C(0x1a3070) : BLUE);
}

void render(uint32_t ms, bool hud = true) {
  gfx->fillScreen(C(0x14002e));
  int s = (int)scroll;
  const int left = ROAD_L + offX(), right = left + ROAD_W;   // road edges on the screen
  uint16_t grid = C(0x3a1260);
  const int lines = screen::h / 24 + 1;   // ground lines, 24 px apart
  for (int k = 0; k < lines; k++) {
    int y = (k * 24 + s) % (lines * 24) - 24;
    gfx->writeFastHLine(0, y, left - 4, grid);
    gfx->writeFastHLine(right + 4, y, screen::w - (right + 4), grid);
  }
  const int palms = screen::h / 80 + 1;   // per side, 80 px apart
  if (left >= 30)                         // only where their middle is on the screen
    for (int k = 0; k < palms; k++) {
      topPalm(left - 30, (k * 80 + s) % (palms * 80) - 40, C(0x2a0a4a), C(0xff3ea5));
      topPalm(right + 30, (k * 80 + 40 + s) % (palms * 80) - 40, C(0x2a0a4a), C(0xff3ea5));
    }
  gfx->fillRect(left, 0, ROAD_W, screen::h, C(0x0a0014));
  gfx->fillRect(left - 2, 0, 3, screen::h, C(0xff3ea5));
  gfx->fillRect(right - 1, 0, 3, screen::h, C(0xff3ea5));
  for (int y = s % 40 - 40; y < screen::h; y += 40) {   // lane dashes at the thirds of the road
    gfx->fillRect(left + ROAD_W / 3, y, 2, 20, C(0x3ef0ff));
    gfx->fillRect(right - ROAD_W / 3 - 2, y, 2, 20, C(0x3ef0ff));
  }

  for (auto &c : coins)
    if (c.alive) drawPickup(c, (int)c.x + offX(), (int)c.y, 6, ms);
  Car *p = police();
  if (p) policeGlow(*p, ms);
  for (auto &c : cars) if (c.alive) drawCar(c, ms);
  if (invuln <= 0 || (ms / 80) % 2) drawPlayer((int)px + offX(), PLAYER_Y);
  if (warn >= 0) sirenMarker(LANES[lane], ms);                 // police will take your lane
  else if (p && p->y > 205) sirenMarker(p->x, ms);              // police still below the screen
  if (hud) drawHud();
}

// Whole screen edge flashing red/blue, drawn over the frozen game.
void drawSirenRing(uint32_t ms) {
  bool a = sirenPhase(ms);
  edgeHalves(SIREN_EDGE[screen::shape()], a ? RED : BLUE, a ? BLUE : RED);
}

// Shared end screen: title, stars, reason, coins and seconds survived, then retry or menu.
// One entry per screen::Shape, rows measured from the middle of the screen.
struct EndLayout {
  int16_t titleY;
  int16_t starY, starGap, starR;
  int16_t reasonY, statY, buttonY;
};
const EndLayout ENDS[3] = {
  {-46, -2, 36, 15, 32, 55, 84},    // BIG
  {-46, -2, 26, 10, 32, 55, 84},    // PORTRAIT: smaller stars
  {-45, -10, 26, 10, 14, 31, 54},   // LANDSCAPE: rows closer together
};

void renderEnd(float tm, const Sprite &title, const Sprite &reason) {
  gfx->fillScreen(C(0x14002e));
  const EndLayout &L = ENDS[screen::shape()];
  const int cx = screen::cx, cy = screen::cy;
  drawSprite(title, cy + L.titleY);
  for (int i = 0; i < MAX_STARS; i++) {
    bool on = i < stars && tm > i * 0.12f;
    outlinedStar(cx + (i - 2) * L.starGap, cy + L.starY, L.starR, on ? hud::STAR_ON : hud::STAR_OFF, hud::EDGE);
  }
  drawSprite(reason, cy + L.reasonY);
  char buf[24];
  snprintf(buf, sizeof buf, "%d  %d s", coinCount, (int)t);
  hud::drawCoins(buf, cx - hud::coinsWidth(buf) / 2, cy + L.statY);
  if (tm > 0.6f) {   // turn to choose, press to confirm
    gfx->fillRoundRect(cx + (endChoice == 0 ? -67 : 3), cy + L.buttonY - 11, 64, 22, 11, C(0xff3ea5));
    drawSprite(SPR_END_RETRY, cy + L.buttonY, -35);
    drawSprite(SPR_END_MENU, cy + L.buttonY, 35);
  }
}
void renderCaught(float tm) { renderEnd(tm, SPR_WANTED, SPR_CAUGHT); }
void renderWanted(float tm) { renderEnd(tm, SPR_WANTED, SPR_FIVE); }

}  // namespace game
