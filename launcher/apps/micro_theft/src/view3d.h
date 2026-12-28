#pragma once
// Chase-camera view of the same game: the road runs to the horizon and bends,
// cars are seen from behind. It only draws; the rules live in game.h and the
// houses of the city in city.h.
#include "config.h"
#include "gfxutil.h"
#include "sprites.h"
#include "game.h"
#include "city.h"

namespace view3d {

// Where the camera puts things on the screen, one entry per screen shape
// (screen::Shape). How high the camera seems to be is the rows from the horizon
// down to the player divided by `wide`. A screen lying on its side has few rows,
// so its road is drawn narrower to look down from about the same height.
struct Camera {
  int16_t horizon;   // screen row of the horizon
  int16_t base;      // screen row of the player's rear wheels
  int16_t sunR;      // sun radius
  int16_t sunUp;     // middle of the sun, in rows above the horizon
  int16_t marker;    // screen row of the siren marker
  float wide;        // screen px per game px across the road, at the player
};
const Camera CAMERAS[3] = {
  {96, 180, 28, 38, 204, 1.4f},    // BIG
  {96, 180, 28, 38, 204, 1.4f},    // PORTRAIT
  {42, 105, 18, 20, 125, 1.15f},   // LANDSCAPE
};
const int MAX_SUN_R = 28;          // the largest sun radius above
const float CAM = 68;              // camera distance behind the player, in game px
const float ROAD_HALF = 57;        // half road width in game px, edge lines included
const float FAR = 1600;            // the bend is followed up to this distance
const float BEHIND = 105;          // police start this far behind the player
const float GRID = 120;            // ground grid spacing along the road
const float DASH = 120;            // lane dash plus gap; the dash is a third of it
const float PALM_GAP = 260;        // distance between roadside palms
const float WALL = ROAD_HALF + city::SIDEWALK;   // from the middle of the road to the houses
const float HOUSES_FROM = -38, HOUSES_TO = 1250; // houses are drawn between these distances
const int   HOUSE_BLOCKS = 4;      // blocks that can be in sight at once
const float STREET_THINGS_TO = 800;   // palms and lamps on the sidewalk are drawn up to here
const int SKY_TILE = 480;          // the skyline repeats after this many px

Camera cam = CAMERAS[0];           // the camera in use, set by layout()
float span;                        // rows from the horizon down to the player
float carK;                        // size of a car at the player: its art is 30 units wide for a 20 px car
int sunY;                          // screen row of the middle of the sun

float rowScale[screen::LONG_SIDE], rowDist[screen::LONG_SIDE], rowX[screen::LONG_SIDE];   // one entry per screen row
uint16_t skyRow[screen::LONG_SIDE];   // used down to the horizon
uint16_t sunRow[MAX_SUN_R * 2 + 1];
uint8_t sunHalf[MAX_SUN_R * 2 + 1];
const int BUILDINGS = 40;
uint8_t bldW[BUILDINGS], bldH[BUILDINGS];
int16_t bldX[BUILDINGS];

// Picks the camera for the screen and fills the tables that depend on it and on
// the time of day. Call it again when either of them changes.
void layout() {
  cam = CAMERAS[screen::shape()];
  span = cam.base - cam.horizon;
  carK = 20 * cam.wide / 30;
  sunY = cam.horizon - cam.sunUp;
  const city::Light &light = city::light();
  for (int y = 0; y < cam.horizon; y++) skyRow[y] = C(gradRGB(light.sky, 3, (float)y / cam.horizon));
  for (int y = 0; y < screen::LONG_SIDE; y++) {
    float s = y > cam.horizon ? (y - cam.horizon) / span : 0;
    rowScale[y] = s;
    rowDist[y] = s > 0 ? CAM * (1 / s - 1) : FAR;
    rowX[y] = screen::cx;
  }
  for (int i = 0; i <= cam.sunR * 2; i++) {
    int dy = i - cam.sunR;
    sunHalf[i] = (uint8_t)sqrtf((float)(cam.sunR * cam.sunR - dy * dy));
    sunRow[i] = mix(light.discTop, light.discBottom, i / (2.0f * cam.sunR));
    for (int k = 0; k < 4 && light.stripe; k++) {
      int ys = (4 + k * 6) * cam.sunR / MAX_SUN_R;   // stripes across the lower half
      if (dy >= ys && dy < ys + 1 + k / 2) sunRow[i] = C(light.stripe);
    }
  }
}

void init() {
  layout();
  uint32_t seed = 7;   // fixed, so the skyline looks the same on every start
  int x = 0;
  for (int i = 0; i < BUILDINGS; i++) {
    seed = seed * 1664525u + 1013904223u;
    bldX[i] = x;
    bldW[i] = 8 + (seed >> 8) % 12;
    bldH[i] = 4 + (seed >> 16) % 22;
    x += bldW[i] + 1;
    if (x >= SKY_TILE) { bldW[i] = max(1, SKY_TILE - bldX[i]); x = SKY_TILE; }
  }
}

float wrap(float v, float m) { v = fmodf(v, m); return v < 0 ? v + m : v; }

// Quick sine, good to about 0.1 %. The chip has no float hardware, and this
// runs for every screen row.
float fastSin(float x) {
  x *= 0.15915494f;                 // turns
  x -= floorf(x + 0.5f);            // -0.5 .. 0.5
  float y = 8 * x - 16 * x * fabsf(x);
  return 0.225f * (y * fabsf(y) - y) + y;
}

// Direction of the road at distance D, in radians. The bend strength is
// CURVE_MAX * sin(aD) * sin(bD + p); this is its exact running total.
float heading(float D) {
  const float a = 0.00043f, b = 0.0012f, p = 1.3f, sinP = 0.9635582f;
  return CURVE_MAX * 0.5f * ((fastSin((a - b) * D - p) + sinP) / (a - b) - (fastSin((a + b) * D + p) - sinP) / (a + b));
}

float centerAt(float y) {
  if (y > screen::h - 1) return screen::cx;
  if (y <= cam.horizon) return rowX[cam.horizon + 1];
  return rowX[(int)y];
}

// ---------- sky ------------------------------------------------------------
void drawSky(float turn) {
  for (int y = 0; y < cam.horizon; y++) gfx->writeFastHLine(0, y, screen::w, skyRow[y]);
  int cx = screen::cx - (int)(turn * 30);
  for (int i = 0; i <= cam.sunR * 2; i++)
    gfx->writeFastHLine(cx - sunHalf[i], sunY - cam.sunR + i, sunHalf[i] * 2, sunRow[i]);
  const uint16_t city = C(city::light().skyline), lit = C(city::light().skylineLit);
  int shift = (int)wrap(turn * 120, SKY_TILE);
  for (int i = 0; i < BUILDINGS; i++) {
    for (int rep = 0; rep < 2; rep++) {
      int x = bldX[i] - shift + rep * SKY_TILE;
      if (x >= screen::w || x + bldW[i] <= 0) continue;
      gfx->fillRect(x, cam.horizon - bldH[i], bldW[i], bldH[i], city);
      if (bldH[i] > 12) {
        gfx->fillRect(x + 2, cam.horizon - bldH[i] + 3, 2, 2, lit);
        gfx->fillRect(x + bldW[i] - 4, cam.horizon - bldH[i] + 8, 2, 2, lit);
      }
    }
  }
}

// ---------- road -----------------------------------------------------------
// One row of the open highway's ground: a grid, on both sides of the road.
void gridRow(int y, bool stripe, bool cross) {
  const city::Light &light = city::light();
  const uint16_t line = C(light.grid);
  const int xc = (int)rowX[y], rows = y - cam.horizon;
  const float s = rowScale[y];
  gfx->writeFastHLine(0, y, screen::w, C(stripe ? light.groundB : light.groundA));
  if (cross) gfx->writeFastHLine(0, y, screen::w, line);
  if (rows < 3) return;
  int w = max(1, (int)(s * 1.5f));
  for (int j = 1; j <= 8; j++) {
    int off = (int)((ROAD_HALF + j * 46) * cam.wide * s);
    gfx->writeFastHLine(xc - off, y, w, line);
    gfx->writeFastHLine(xc + off, y, w, line);
  }
}

// One row of the ground in the city, `pos` px into its block. Returns false where
// a side street or a crosswalk is: there the road has no edges and no lane dashes.
bool cityRow(int y, float pos, uint16_t road) {
  const city::Light &light = city::light();
  const uint16_t plot = C(light.plot), middle = C(light.dashFar), stripe = C(light.crosswalk);
  const int xc = (int)rowX[y], rows = y - cam.horizon;
  const float px = cam.wide * rowScale[y];
  const int half = (int)(ROAD_HALF * px);
  const bool detail = rows >= 5;        // further away a row covers more than a street
  if (detail && pos < city::STREET) {   // side street with its middle line
    gfx->writeFastHLine(0, y, screen::w, road);
    if (fabsf(pos - city::STREET / 2) < 2 + 0.6f / rowScale[y]) {
      if (xc - half > 2) gfx->writeFastHLine(0, y, xc - half - 2, middle);
      if (xc + half + 2 < screen::w) gfx->writeFastHLine(xc + half + 2, y, screen::w - xc - half - 2, middle);
    }
    return false;
  }
  const int side = (int)(WALL * px) + 1;
  if (xc - side > 0) gfx->writeFastHLine(0, y, xc - side, plot);
  if (xc + side < screen::w) gfx->writeFastHLine(xc + side, y, screen::w - xc - side, plot);
  gfx->writeFastHLine(xc - side, y, side * 2, detail && ((int)(pos * (1 / 30.0f)) & 1) ? C(light.walkB) : C(light.walkA));
  if (rows < 8) return true;
  bool crosswalk = (pos > city::STREET + 5 && pos < city::STREET + 24) || (pos > city::BLOCK - 24 && pos < city::BLOCK - 5);
  if (!crosswalk) return true;
  gfx->writeFastHLine(xc - half, y, half * 2, road);
  const float gap = ROAD_HALF * 2 / 10 * px;
  for (int i = 0; i < 10; i++) gfx->writeFastHLine((int)(xc - half + (i + 0.25f) * gap), y, max(1, (int)(gap * 0.5f)), stripe);
  return false;
}

void drawRoad() {
  float scroll = game::scroll;
  // Where the road centre sits on each row: add up the bend from the player outward.
  float h0 = heading(scroll), X = 0, dPrev = 0;
  for (int y = cam.base; y > cam.horizon; y--) {
    float d = min(rowDist[y], FAR);
    X += (heading(scroll + (d + dPrev) * 0.5f) - h0) * (d - dPrev);
    dPrev = d;
    rowX[y] = screen::cx + X * cam.wide * rowScale[y];
  }

  const city::Light &light = city::light();
  const uint16_t road = C(light.road), edge = C(light.edge), dash = C(light.dash), dashFar = C(light.dashFar);
  // Positions along the road, kept small and positive so no slow float modulo is needed per row.
  float gridPos = wrap(scroll, GRID * 2) + GRID * 2, dashPos = wrap(scroll, DASH) + DASH;
  float blockPos = wrap(scroll, city::BLOCK);
  const bool houses = city::hasHouses();
  long lastCell = 0;
  for (int y = cam.horizon; y < screen::h; y++) {
    float s = rowScale[y], d = rowDist[y];
    int xc = (int)rowX[y], rows = y - cam.horizon;
    if (houses) {
      float pos = blockPos + d;
      while (pos >= city::BLOCK) pos -= city::BLOCK;
      if (pos < 0) pos += city::BLOCK;
      if (!cityRow(y, pos, road)) continue;
    } else {
      long cell = (long)((gridPos + d) * (1 / GRID));
      bool near = rows >= 6;
      gridRow(y, near && (cell & 1), near && cell != lastCell && rows > 6);
      lastCell = cell;
    }
    int half = (int)(ROAD_HALF * cam.wide * s);
    if (half < 1) continue;
    gfx->writeFastHLine(xc - half, y, half * 2, road);
    int ew = max(1, (int)(3 * cam.wide * s));
    gfx->writeFastHLine(xc - half, y, ew, edge);
    gfx->writeFastHLine(xc + half - ew, y, ew, edge);
    bool far = s < 0.1f;
    float phase = dashPos + d;
    if (!far) while (phase >= DASH) phase -= DASH;
    if (far || phase < DASH / 3) {
      int off = (int)(17 * cam.wide * s), dw = max(1, (int)(2 * cam.wide * s));
      gfx->writeFastHLine(xc - off - dw / 2, y, dw, far ? dashFar : dash);
      gfx->writeFastHLine(xc + off - dw / 2, y, dw, far ? dashFar : dash);
    }
  }
}

// ---------- things on the road ---------------------------------------------
// A car from behind. (cx, by) is the middle of its rear wheels on the road; k is its size.
void rearCar(uint8_t type, uint8_t col, bool player, int cx, int by, float k, uint32_t ms) {
  static const uint32_t civ[3] = {0x7fb3ff, 0xb7a6ff, 0x8fe3c0};
  uint32_t body = player ? 0xff3ea5 : type == game::TAXI ? 0xffd34d : type == game::POLICE ? 0xf4f4f4 : civ[col % 3];
  uint32_t roof = player ? 0xe0308f : type == game::POLICE ? 0xf4f4f4 : mixRGB(body, 0x000000, 0.18f);
  uint32_t glass = player ? 0x2b0035 : type == game::POLICE ? 0x1a2a3a : type == game::TAXI ? 0x1a1a2a : 0x1c2238;
  bool siren = type == game::POLICE && !player, a = game::sirenPhase(ms);

  // One part of the car, given in car units (x right, y up from the road).
  auto part = [&](float x, float y, float w, float h, float r, uint16_t c) {
    int x0 = cx + (int)lroundf(x * k), x1 = cx + (int)lroundf((x + w) * k);
    int y0 = by - (int)lroundf((y + h) * k), y1 = by - (int)lroundf(y * k);
    int ww = max(1, x1 - x0), hh = max(1, y1 - y0), rr = min((int)(r * k), min(ww, hh) / 2);
    if (rr > 0) gfx->fillRoundRect(x0, y0, ww, hh, rr, c);
    else gfx->fillRect(x0, y0, ww, hh, c);
  };

  if (30 * k < 6) {                         // far away: a block with a tail light line
    part(-15, 0, 30, 20, 0, C(body));
    part(-15, 12, 30, 4, 0, siren ? (a ? game::RED : game::BLUE) : C(0xff2a2a));
    return;
  }
  bool detail = 30 * k >= 12;
  if (siren && k > 0.3f) {                  // red/blue glow behind the roof
    int gx = cx + (int)((a ? -7 : 7) * k), gy = by - (int)(22 * k);
    gfx->fillCircle(gx, gy, max(2, (int)(22 * k)), a ? C(0x3a0618) : C(0x06103a));
    gfx->fillCircle(gx, gy, max(1, (int)(13 * k)), a ? C(0x8a1030) : C(0x1a3aa0));
  }
  part(-16, -1, 32, 4, 1, C(0x05000a));                       // shadow
  if (detail) { part(-15, 0, 6, 7, 1, C(0x05000a)); part(9, 0, 6, 7, 1, C(0x05000a)); }   // wheels
  part(-15, 4, 30, 13, 3, C(body));
  part(-11, 15, 22, 9, 3, C(roof));
  part(-9, 16, 18, 6, 2, C(glass));
  part(-14, 12, 6, 3, 0, C(0xff2a2a));                        // tail lights
  part(8, 12, 6, 3, 0, C(0xff2a2a));
  if (detail) part(-15, 5, 30, 2, 0, C(mixRGB(body, 0x000000, 0.35f)));   // bumper
  if (type == game::TAXI && !player) {
    if (detail)
      for (int i = 0; i < 7; i++) {
        part(-14 + i * 4, 10, 2, 2, 0, C(0x111111));
        part(-12 + i * 4, 8, 2, 2, 0, C(0x111111));
      }
    part(-5, 24, 10, 3, 1, C(0xffffff));                      // roof sign
  } else if (siren) {
    part(-15, 7, 30, 4, 0, C(0x2a2a33));                      // dark band
    part(-9, 24, 9, 3, 1, a ? game::RED : C(0x5a1020));       // light bar
    part(0, 24, 9, 3, 1, a ? C(0x1a3070) : game::BLUE);
  } else if (detail) {
    part(-4, 8, 8, 3, 0, C(0xfff6b0));                        // plate
  }
}

void roadPalm(float x, float yb, float s, int side) {
  uint16_t col = mix(city::light().palmFar, city::light().palmNear, min(1.0f, s * 2.5f));
  if (s >= 0.28f) {
    palm(x, yb, side * 8 * s, 150 * s, col, 1.5f * s);
    return;
  }
  int h = (int)(150 * s), w = max(1, (int)(4 * s)), L = max(2, (int)(38 * s)), ty = (int)yb - h;
  gfx->fillRect((int)x - w / 2, ty, w, h, col);
  gfx->fillTriangle(x - L, ty + L / 2, x, ty - L / 2, x + L, ty + L / 2, col);
  gfx->fillTriangle(x - L * 2 / 3, ty - L / 3, x, ty + L / 3, x + L * 2 / 3, ty - L / 3, col);
}

// A street lamp on the sidewalk, its arm over the road.
void lamp(float x, float yb, float s, int side) {
  const float px = cam.wide * s;
  const int h = (int)(92 * px), w = max(1, (int)(2.4f * px)), arm = (int)(18 * px), top = (int)yb - h;
  const uint16_t pole = C(0x4a3a70);
  gfx->fillRect((int)x - w / 2, top, w, h, pole);
  if (arm > 1) gfx->fillRect((int)(side > 0 ? x - arm : x), top, arm, w, pole);
  const int headW = max(1, (int)(9 * px));
  gfx->fillRect((int)(x - side * arm - headW / 2), top + w, headW, max(1, (int)(3 * px)), city::light().lampsOn ? C(0xfff0b8) : pole);
}

// ---------- houses ---------------------------------------------------------
struct Spot { float px, x, y; };   // px per game px, middle of the road and ground row at one distance
Spot spotAt(float d) {
  float s = CAM / (CAM + d), y = cam.horizon + span * s;
  Spot p = {cam.wide * s, (float)screen::cx, y};
  if (y < cam.base) {
    int r = (int)y;
    float f = y - r;
    if (r <= cam.horizon) { r = cam.horizon + 1; f = 0; }
    p.x = rowX[r] + (rowX[r + 1] - rowX[r]) * f;
  }
  return p;
}

// A wall between two upright edges at xa and xb, each from its top row t to its bottom row b.
void wallBetween(float xa, float ta, float ba, float xb, float tb, float bb, uint16_t col) {
  if (xa > xb) { std::swap(xa, xb); std::swap(ta, tb); std::swap(ba, bb); }
  int x0 = max(0, (int)xa), x1 = min(screen::w - 1, (int)xb);
  if (x1 < x0) return;
  const float k = xb - xa > 0.5f ? 1 / (xb - xa) : 0, skip = max(0.0f, x0 - xa);
  // Rows in 1/65536, so the loop over the columns needs no float.
  const float dt = (tb - ta) * k, db = (bb - ba) * k;
  int32_t t = (int32_t)((ta + dt * skip) * 65536), tStep = (int32_t)(dt * 65536);
  int32_t b = (int32_t)((ba + db * skip) * 65536), bStep = (int32_t)(db * 65536);
  for (int x = x0; x <= x1; x++, t += tStep, b += bStep) {
    int top = max(0, (int)(t >> 16)), bottom = min(screen::h, (int)(b >> 16));
    if (bottom > top) gfx->writeFastVLine(x, top, bottom - top, col);
  }
}

// One house, its front along the road and the end that faces the camera. `near`
// is the distance to that end.
void house(long block, int side, int lot, float near) {
  const city::Style &style = city::style();
  const city::House h = city::houseAt(block, side, lot);
  const bool cut = near < HOUSES_FROM;       // the near end is behind the camera
  const float far = near + city::LOT;
  const Spot a = spotAt(cut ? HOUSES_FROM : near), b = spotAt(far);
  const float xa = a.x + side * WALL * a.px, xb = b.x + side * WALL * b.px;
  if (side > 0 ? min(xa, xb) >= screen::w : max(xa, xb) < 0) return;
  const float ta = a.y - h.height * a.px, tb = b.y - h.height * b.px;

  // Every color of this house, faded by its distance.
  const city::Light &light = city::light();
  const uint32_t haze = light.haze;
  const int fade = constrain((int)((far - 250) * (218 / (HOUSES_TO - 250))), 0, 218);   // of 256
  auto faded = [&](uint32_t c) { return C(blendRGB(c, haze, fade)); };
  const uint32_t base = blendRGB(style.wall[(h.seed >> 8) & 3], light.tint, light.tintBy);
  const int litOf128 = style.lit + light.lit;
  const uint16_t dark = faded(blendRGB(blendRGB(base, 0x000000, 140), light.glass, light.glassBy)), trim = faded(style.trim[(h.seed >> 10) % 3]);
  const uint16_t lit[3] = {faded(style.window[0]), faded(style.window[1]), faded(style.window[2])};
  const bool hasTrim = (h.seed >> 12) % style.trimOneIn == 0;

  // The end facing the camera, as far as the house in front does not hide it.
  const float hidden = !cut && lot > 0 ? city::houseAt(block, side, lot - 1).height : 0;
  if (!cut && hidden < h.height) {
    const int w = (int)(city::DEPTH * a.px) + 1, x = (int)(side > 0 ? xa : xa - w + 1), y = (int)ta;
    gfx->fillRect(x, y, w, (int)((h.height - hidden) * a.px) + 1, faded(blendRGB(base, 0x000000, 90)));
    if (city::FLOOR * a.px > 3.5f) {
      const int ww = max(1, (int)(9 * a.px)), wh = max(1, (int)(11 * a.px));
      for (int f = 0; f < h.floors; f++) {
        const float z = f * city::FLOOR + 8;
        if (z < hidden) continue;
        const int wy = (int)(a.y - (z + 11) * a.px);
        if (wy + wh < 0) break;
        for (int i = 0; i < city::END_BAYS; i++) {
          const int wx = (int)(xa + side * (14 + i * city::DEPTH / city::END_BAYS) * a.px) - (side < 0 ? ww : 0);
          if (side > 0 ? wx >= screen::w : wx + ww < 0) break;
          const uint32_t r = city::windowAt(h, 256 + f * city::END_BAYS + i);
          gfx->fillRect(wx, wy, ww, wh, (int)(r & 127) < litOf128 ? lit[(r >> 7) % 3] : dark);
        }
      }
      if (hasTrim) gfx->fillRect(x, y, w, max(1, (int)(3 * a.px)), trim);
    }
  }

  // The front along the road.
  wallBetween(xa, ta, a.y, xb, tb, b.y, faded(base));
  auto line = [&](float z, float thick, uint16_t col) {   // a line along the front, z above the ground
    wallBetween(xa, a.y - (z + thick) * a.px - 0.9f, a.y - z * a.px, xb, b.y - (z + thick) * b.px - 0.9f, b.y - z * b.px, col);
  };
  const float seen = fabsf(xa - xb);
  if (seen >= city::BAYS) {
    const float bay = city::LOT / city::BAYS;
    const int first = style.shops ? 1 : 0;   // the lowest floor with windows
    for (int i = 0; i < city::BAYS; i++) {
      const float d = near + bay * (i + 0.22f);
      if (d < HOUSES_FROM) continue;
      const Spot p = spotAt(d), q = spotAt(d + bay * 0.56f);
      const float x0 = p.x + side * WALL * p.px, x1 = q.x + side * WALL * q.px;
      const int x = (int)min(x0, x1), w = max(1, (int)fabsf(x0 - x1));
      if (x >= screen::w || x + w < 0) continue;
      const float px = (p.px + q.px) * 0.5f, ground = (p.y + q.y) * 0.5f;
      const int wh = max(1, (int)(12 * px));
      const int32_t up = (int32_t)(city::FLOOR * px * 65536);       // one floor, rows in 1/65536
      int32_t row = (int32_t)((ground - (first * city::FLOOR + 19) * px) * 65536);
      for (int f = first; f < h.floors; f++, row -= up) {
        const int y = row >> 16;
        if (y + wh < 0) break;
        const uint32_t r = city::windowAt(h, f * city::BAYS + i);
        gfx->fillRect(x, y, w, wh, (int)(r & 127) < litOf128 ? lit[(r >> 7) % 3] : dark);
      }
      if (style.shops) gfx->fillRect(x, (int)(ground - 17 * px), w, max(1, (int)(15 * px)), faded(0xe09a6c));
    }
  } else if (seen >= 2) {                    // far away: a lit line on some floors
    const uint16_t glow = C(blendRGB(style.window[0], haze, 128));
    for (int f = 1; f < h.floors; f += 2)
      if ((h.seed >> f) & 1) gfx->fillRect((int)min(xa, xb), (int)(b.y - (f * city::FLOOR + 14) * b.px), (int)seen, 1, glow);
  }
  if (hasTrim) line(h.height - 4, 3, trim);
  if (style.shops && a.px > 0.28f) line(city::FLOOR - 3, 2.5f, faded(0xd8b4d8));   // awning over the shops
}

// Flashing red/blue bar low in the lane the police are coming up in.
void sirenMarker(float laneX, uint32_t ms) {
  const int y = cam.marker;
  int cx = screen::cx + (int)((laneX - game::ROAD_MID) * cam.wide * rowScale[y]);
  bool a = game::sirenPhase(ms);
  gfx->fillRoundRect(cx - 15, y, 14, 6, 2, a ? game::RED : C(0x5a1020));
  gfx->fillRoundRect(cx + 1, y, 14, 6, 2, a ? C(0x1a3070) : game::BLUE);
}

enum Kind : uint8_t { PALM_L, PALM_R, COIN, CAR, PLAYER, LAMP_L, LAMP_R, HOUSE_L, HOUSE_R };
struct Item { float d; uint8_t kind, idx; };   // idx: which coin or car; for a house its lot, counted from the first block in sight

// Houses, and what stands on the sidewalk in front of them. Added far to near,
// so the list needs little sorting.
int addStreet(Item *items, long block) {
  int n = 0;
  const city::Style &style = city::style();
  for (int i = HOUSE_BLOCKS * city::LOTS - 1; i >= 0; i--) {
    float near = (block + i / city::LOTS) * city::BLOCK - game::scroll + city::STREET + (i % city::LOTS) * city::LOT;
    if (near + city::LOT < HOUSES_FROM + 4 || near > HOUSES_TO) continue;
    float mid = near + city::LOT / 2;
    items[n++] = {mid, HOUSE_L, (uint8_t)i};
    items[n++] = {mid, HOUSE_R, (uint8_t)i};
    if (mid > STREET_THINGS_TO) continue;
    if (style.lamps && (i & 1)) { items[n++] = {mid - 1, LAMP_L, 0}; items[n++] = {mid - 1, LAMP_R, 0}; }
    if (style.palms) { items[n++] = {mid - 31, PALM_L, 0}; items[n++] = {mid - 31, PALM_R, 0}; }
  }
  return n;
}

void render(uint32_t ms, bool hud = true) {
  using namespace game;
  float turn = heading(scroll);
  drawSky(turn);
  drawRoad();

  Car *cop = police();
  if (warn >= 0) sirenMarker(LANES[lane], ms);                    // police will take your lane
  else if (cop && cop->y > PLAYER_Y + 20) sirenMarker(cop->x, ms);   // police still behind you

  // Everything standing on the road, sorted far to near.
  static Item items[MAX_CARS + MAX_COINS + 1 + HOUSE_BLOCKS * city::LOTS * 6];
  int n = 0;
  const bool houses = city::hasHouses();
  const long block = (long)((scroll + HOUSES_FROM) / city::BLOCK);   // of the last house still in sight
  if (houses) n = addStreet(items, block);
  else {
    float first = PALM_GAP - wrap(scroll, PALM_GAP);
    for (int k = -1; k < 6; k++) {
      float d = first + k * PALM_GAP;
      if (d < -25 || d > 1400) continue;
      items[n++] = {d, PALM_L, 0};
      items[n++] = {d, PALM_R, 0};
    }
  }
  // In the city the palms are smaller and stand on the sidewalk.
  const float palmOff = ROAD_HALF + (houses ? 9 : 28), palmSize = houses ? 0.7f : 1;
  for (int i = 0; i < MAX_COINS; i++)
    if (coins[i].alive) items[n++] = {PLAYER_Y - coins[i].y, COIN, (uint8_t)i};
  for (int i = 0; i < MAX_CARS; i++)
    if (cars[i].alive) items[n++] = {PLAYER_Y - cars[i].y, CAR, (uint8_t)i};
  items[n++] = {0, PLAYER, 0};
  for (int i = 1; i < n; i++) {
    Item it = items[i];
    int j = i - 1;
    while (j >= 0 && items[j].d < it.d) { items[j + 1] = items[j]; j--; }
    items[j + 1] = it;
  }

  for (int i = 0; i < n; i++) {
    const Item &it = items[i];
    if (it.kind == HOUSE_L || it.kind == HOUSE_R) {
      house(block + it.idx / city::LOTS, it.kind == HOUSE_L ? -1 : 1, it.idx % city::LOTS, it.d - city::LOT / 2);
      continue;
    }
    bool isCop = it.kind == CAR && cars[it.idx].type == POLICE;
    float s;
    if (it.d >= 0) s = CAM / (CAM + it.d);
    else if (isCop) s = 1 - it.d * (1.4f / BEHIND);   // squeezed, so police rise into view early
    else if (it.d > -32) s = CAM / (CAM + it.d);
    else continue;                                    // passed and out of sight
    float yb = cam.horizon + span * s, xc = centerAt(yb);
    switch (it.kind) {
      case PALM_L: roadPalm(xc - palmOff * cam.wide * s, yb, s * palmSize, -1); break;
      case PALM_R: roadPalm(xc + palmOff * cam.wide * s, yb, s * palmSize, 1); break;
      case LAMP_L: lamp(xc - (ROAD_HALF + 5) * cam.wide * s, yb, s, -1); break;
      case LAMP_R: lamp(xc + (ROAD_HALF + 5) * cam.wide * s, yb, s, 1); break;
      case COIN: {
        float r = 6 * cam.wide * s;
        int x = (int)(xc + (coins[it.idx].x - ROAD_MID) * cam.wide * s);
        if (r < 1.2f && coins[it.idx].kind == PICK_COIN) gfx->fillRect(x, (int)yb - 2, 2, 2, C(0xffd84a));
        else drawPickup(coins[it.idx], x, (int)(yb - r - 3 * s), r, ms);
        break;
      }
      case CAR: {
        const Car &c = cars[it.idx];
        rearCar(c.type, c.col, false, (int)(xc + (c.x - ROAD_MID) * cam.wide * s), (int)yb, s * carK, ms);
        break;
      }
      case PLAYER:
        if (invuln <= 0 || (ms / 80) % 2)
          rearCar(CIV, 0, true, screen::cx + (int)((px - ROAD_MID) * cam.wide), cam.base, carK, ms);
        break;
    }
  }
  if (hud) drawHud(houses);   // houses reach up behind the stars
}

}  // namespace view3d
