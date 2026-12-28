#pragma once
// What stands along the streets: palms, lamps and parked cars. Nothing of this is
// stored, it is worked out from the place; only what the player changed is.
#include "bodies.h"

namespace world {

uint8_t broken[MAP * MAP / 4];   // a bit per side of a cell: the post is broken
uint8_t taken[MAP * MAP / 4];    // the same: the parked car was pushed away

struct Roadside {
  int32_t postX, postY;          // in 1/4096 cell
  int32_t carX, carY;
  int key;                       // the bit above
  bool post, lamp, car;
  uint8_t paint;
  int8_t c, s;                   // where the parked car points
};
inline bool hasThings(int cx, int cy) {
  const int k = cellAt(cx, cy);
  return k >= STREET_NS && k != DEEP && !(k == PLOT && floorsAt[cy * MAP + cx]);
}
inline int sideKey(int cx, int cy, int k) { return ((cy & (MAP - 1)) * MAP + (cx & (MAP - 1))) * 2 + k; }

HOT Roadside roadside(int cx, int cy, int k) {   // k: which side of the street
  const int kind = cellAt(cx, cy);
  if (!isRoad(kind)) {   // a palm here and there on the beach, on the grass and in the parks
    Roadside r = {};
    const uint32_t h = hash(cy * MAP + cx + 7000);
    r.key = sideKey(cx, cy, 0);
    r.postX = cx * 4096 + 900 + (h >> 8 & 2047);
    r.postY = cy * 4096 + 900 + (h >> 20 & 2047);
    r.post = !k && h % (kind == PLOT || kind == GRASS ? 3 : 6) == 0 && !isSet(broken, r.key)
             && (kind != COAST || shoreAt(r.postX / 4096.0f, r.postY / 4096.0f) > 0.4f);
    return r;
  }
  const bool sv = kind == STREET_NS;
  const int side = k ? 3785 : 311;
  const int nx = sv ? (k ? cx + 1 : cx - 1) : cx, ny = sv ? cy : (k ? cy + 1 : cy - 1);   // the cell next to the street
  const bool bridge = cellAt(nx, ny) == DEEP;
  Roadside r;
  r.key = sideKey(cx, cy, k);
  r.postX = cx * 4096 + (sv ? side : 2048);
  r.postY = cy * 4096 + (sv ? 2048 : side);
  r.lamp = bridge || blockKind(nx >> 2, ny >> 2) == TOWERS;
  r.post = !isSet(broken, r.key);
  const int park = k ? 3154 : 942;
  const uint32_t h = hash((cy & (MAP - 1)) * 4096 + (cx & (MAP - 1)) * 2 + k);
  r.carX = cx * 4096 + (sv ? park : 2048);
  r.carY = cy * 4096 + (sv ? 2048 : park);
  r.car = h % 5 < 2 && !bridge && !isSet(taken, r.key);
  r.paint = (h >> 8) % 4 + 1;
  r.c = sv ? 0 : k ? 1 : -1;
  r.s = sv ? (k ? -1 : 1) : 0;
  return r;
}

// ---------- Posts that fall over ----------------------------------------------------
struct Fallen {
  float x, y, dx, dy;            // where it stood, and the way it falls
  float a, va;                   // 0 = upright, 1.57 = on the ground
  bool lamp, used;
};
const int FALLEN = 14;
Fallen fallen[FALLEN];

void breakPost(const Roadside &r, float dx, float dy) {
  setBit(broken, r.key, true);
  int slot = 0;                  // a free one, or the one that is farthest away
  float far = -1;
  for (int i = 0; i < FALLEN; i++) {
    const float d = fallen[i].used ? fabsf(fallen[i].x - me.x) + fabsf(fallen[i].y - me.y) : 1e9f;
    if (d > far) { far = d; slot = i; }
  }
  const float n = max(1e-4f, sqrtf(dx * dx + dy * dy));
  fallen[slot] = {r.postX / 4096.0f, r.postY / 4096.0f, dx / n, dy / n, 0.06f, 1.2f, r.lamp, true};
}

void moveFallen(float dt) {
  for (auto &f : fallen) if (f.used && (f.a < 1.55f || f.va != 0)) {
    f.va += 7 * sinf(f.a) * dt;
    f.a += f.va * dt;
    if (f.a > 1.55f) {   // one small bounce
      f.a = 1.55f;
      f.va = f.va > 1.2f ? -f.va * 0.22f : 0;
    }
  }
}

void placeRoadside() {   // everything stands again
  memset(broken, 0, sizeof broken);
  memset(taken, 0, sizeof taken);
  memset(fallen, 0, sizeof fallen);
}

void wake(const Roadside &r);    // a parked car that is hit becomes a car that can move (traffic.h)

// What a moving car touches at the side of the street. True if a post broke.
bool hitRoadside(const Body &b, int cx, int cy) {
  if (!hasThings(cx, cy)) return false;
  bool broke = false;
  for (int k = 0; k < 2; k++) {
    const Roadside r = roadside(cx, cy, k);
    if (r.post && touches(b, r.postX / 4096.0f, r.postY / 4096.0f, 0.012f)) {
      breakPost(r, b.vx + b.c * b.v, b.vy + b.s * b.v);
      broke = true;
    }
    if (!r.car) continue;
    const float x = r.carX / 4096.0f, y = r.carY / 4096.0f;
    if (touches(b, x + r.c * COFF, y + r.s * COFF, CR) || touches(b, x - r.c * COFF, y - r.s * COFF, CR)) wake(r);
  }
  return broke;
}

}  // namespace world
