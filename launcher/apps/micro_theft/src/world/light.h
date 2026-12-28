#pragma once
// The light in the city: the time of day and the weather. The picture has a table
// of 256 colors, and both only change that table, so they cost almost no time.
// What moves in the sky (sun, moon, clouds, rain) is a few numbers that the
// drawing code reads.
#include "base.h"
#include "people_art.h"

namespace world {

// ---------- Time of day -------------------------------------------------------
float minutes = 8 * 60;   // since midnight

enum {
  L_SKY0, L_SKY1, L_SKY2, L_DISC0, L_DISC1, L_SKYLINE, L_PALMF, L_PALM, L_ROAD, L_WALK, L_EDGE, L_DASH, L_STRIPE,
  L_PARK, L_PARK2, L_HAZE, L_GHAZE, L_TINT, L_GLASS, L_GLASST, L_AWN, L_SHOP, L_POLE, L_LAMP, L_CLOUD, L_CLOUDD,
  L_SEA, L_SHALLOW, L_SAND, L_N,
};
struct Light {
  uint32_t c[L_N];
  int tintBy;   // how much of L_TINT is mixed into the walls, of 256
  int dark;     // 0 = day, 256 = night: lit windows and stars in the sky
};
enum { DAWN, DAYTIME, SUNSET, NIGHT };
// clang-format off
const Light LIGHTS[] = {
  // DAWN
  {{0x3f49a8, 0xff93b4, 0xffd592, 0xfff6cc, 0xffb878, 0x5a4a92, 0x3f6a78, 0x23504f, 0x1e1a38, 0x74648f,
    0xff3ea5, 0xd8f6ff, 0xe0d4ee, 0x35705c, 0x3d7c62, 0xa487bc, 0x54447c, 0xffb8a8, 0x4c3a70, 0x33306a,
    0xf0cce0, 0xe8a47c, 0x584a7c, 0xfff0b8, 0xffc4cc, 0xd890b4, 0x4a62b0, 0x8a9cd0, 0xe4bca4}, 50, 120},
  // DAYTIME
  {{0x2f7bff, 0x7fd0ff, 0xffe3f2, 0xfffdf0, 0xfff0a0, 0x9db4ec, 0x3fae84, 0x12795c, 0x3a3450, 0xc4b8d6,
    0xff3ea5, 0xffffff, 0xf4eeff, 0x62b878, 0x6fc584, 0xb9c6f0, 0x9a98c4, 0xdcd4ff, 0x5a86c0, 0x3a6ab0,
    0xffe4f4, 0xf6c49c, 0x7468a0, 0xd8d8f0, 0xffffff, 0xd4e2f8, 0x1f74cc, 0x4cc0e0, 0xffe0a4}, 96, 0},
  // SUNSET
  {{0x2b0057, 0xff3ea5, 0xff9a3e, 0xffe066, 0xff5e9a, 0x2a0845, 0x5a1450, 0x2a0a4a, 0x0a0014, 0x2e1c48,
    0xff3ea5, 0x3ef0ff, 0xc9b8e8, 0x14303a, 0x1a3c40, 0x6a2474, 0x1c0830, 0x000000, 0x4a2038, 0x0b0520,
    0xd8b4d8, 0xe09a6c, 0x4a3a70, 0xfff0b8, 0xff8a7a, 0xb0308a, 0x34105c, 0x842c8c, 0x7c5262}, 0, 200},
  // NIGHT
  {{0x04010e, 0x150a48, 0x4a1a78, 0xf4ecff, 0xc4b4ff, 0x0e0428, 0x2a1050, 0x180838, 0x06000e, 0x1e143a,
    0xc02a90, 0x3ef0ff, 0x9a8ac0, 0x0a1c2c, 0x0e2432, 0x240c4c, 0x0c0422, 0x0a0428, 0x24102c, 0x07031a,
    0xa07ab8, 0xf0ac74, 0x3c2e60, 0xfff0b8, 0x2c1c66, 0x1a0e44, 0x0c0e3c, 0x222a68, 0x40325a}, 104, 256},
};
// clang-format on
// Between two entries the colors change slowly.
const struct { int at; uint8_t light; } DAY_PLAN[] = {
  {0, NIGHT}, {4 * 60 + 40, NIGHT}, {6 * 60 + 10, DAWN}, {7 * 60 + 40, DAYTIME}, {16 * 60 + 15, DAYTIME},
  {18 * 60, SUNSET}, {19 * 60 + 10, SUNSET}, {20 * 60 + 40, NIGHT}, {24 * 60, NIGHT},
};

// The setting: the day runs, or it stays at one time.
enum TimeChoice : uint8_t { T_RUNS, T_SUNRISE, T_DAY, T_SUNSET, T_NIGHT, TIMES };
const int FIXED_TIME[TIMES] = {0, 6 * 60 + 25, 13 * 60, 18 * 60 + 15, 22 * 60 + 30};
uint8_t timeChoice = T_RUNS;
uint8_t timeSpeed = 0;    // the setting: day and weather run 1, 2, 4 ... 32 times as fast
const int SPEEDS = 6;

// The sun or the moon: direction (1024 = all around), middle above the horizon and radius in px.
int discDir = 0, discUp = 0, discR = 28;
bool discStripes = false;
void placeDisc() {   // up in the east, high in the south, down in the west
  const bool sun = minutes > 5.6f * 60 && minutes < 19.4f * 60;
  const float t = sun ? (minutes / 60 - 5.8f) / 13 : (minutes / 60 + (minutes > 720 ? 0 : 24) - 19.6f) / 9.4f;
  discDir = (int)(t * 512) & 1023;
  discUp = t < 0 || t > 1 ? -99 : (int)(sinf(t * HALF_TURN) * (sun ? 84 : 74)) - (sun ? 14 : 10);
  discR = sun ? 28 : 15;
  discStripes = sun && minutes > 17 * 60;
}

// ---------- Weather -------------------------------------------------------------
enum Weather : uint8_t { CLEAR, CLOUDY, RAIN, STORM, WEATHERS };
struct Sky { uint8_t clouds, gray, rain; };   // all of 255: how many clouds, how dull the colors, how much rain
const Sky SKIES[WEATHERS] = {{50, 0, 0}, {190, 90, 0}, {255, 170, 150}, {255, 220, 255}};
// How often each one comes (of 100) and how long it stays, in seconds. Rain never follows rain.
const struct { uint8_t often, least, most; } WEATHER_PLAN[WEATHERS] = {{46, 35, 75}, {26, 20, 45}, {19, 20, 45}, {9, 15, 30}};
Weather weather = CLEAR;
uint8_t weatherChoice = 0;   // the setting: 0 = random, else a Weather + 1
float cloudsNow = 50, grayNow = 0, rainNow = 0, cloudDrift = 0;
float weatherLeft = 45;               // seconds until the next weather
float flashLeft = 0, flashIn = 5;     // lightning: how long it still lasts, and until the next one

void setWeather(Weather w, bool atOnce = false) {
  weather = w;
  if (atOnce) {
    cloudsNow = SKIES[w].clouds;
    grayNow = SKIES[w].gray;
    rainNow = SKIES[w].rain;
  }
}

void nextWeather(uint32_t random) {
  int pick = (random >> 16) % (weather >= RAIN ? WEATHER_PLAN[CLEAR].often + WEATHER_PLAN[CLOUDY].often : 100), w = 0;
  while (pick >= WEATHER_PLAN[w].often) pick -= WEATHER_PLAN[w++].often;
  setWeather((Weather)w);
  weatherLeft = WEATHER_PLAN[w].least + (WEATHER_PLAN[w].most - WEATHER_PLAN[w].least) * (int)(random >> 8 & 255) / 255;
}

void useChoices() {   // after a setting was changed
  if (timeChoice != T_RUNS) minutes = FIXED_TIME[timeChoice];
  if (weatherChoice) setWeather((Weather)(weatherChoice - 1), true);
  placeDisc();
}

// Behind the start menu it is always a clear sunset.
void sunsetSky() {
  minutes = FIXED_TIME[T_SUNSET];
  setWeather(CLEAR, true);
  weatherLeft = 45;
  flashLeft = 0;
  placeDisc();
}

void startSky() {
  minutes = 8 * 60;
  setWeather(CLEAR, true);
  weatherLeft = 45;
  flashLeft = 0;
  flashIn = 5;
  useChoices();
}

void moveSky(float real, uint32_t random) {
  const float dt = real * (1 << timeSpeed);
  if (timeChoice == T_RUNS) minutes += dt * 1440 / WORLD_DAY_SECONDS;
  if (minutes >= 1440) minutes -= 1440;
  placeDisc();
  if (!weatherChoice && (weatherLeft -= dt) <= 0) nextWeather(random);
  auto toward = [&](float &v, float to, float speed) {
    const float d = to - v, m = speed * dt;
    v += d > m ? m : d < -m ? -m : d;
  };
  toward(cloudsNow, SKIES[weather].clouds, 26);
  toward(grayNow, SKIES[weather].gray, 24);
  toward(rainNow, cloudsNow < 180 ? 0 : SKIES[weather].rain, 34);
  cloudDrift += real * 3.5f * (1 + timeSpeed);
  if (cloudDrift >= 1024) cloudDrift -= 1024;
  // Never more than one lightning per second, however fast the time runs.
  if (flashLeft > 0) flashLeft -= real;
  else if (rainNow > 200 && (flashIn -= min(dt, real * 4)) <= 0) {
    flashLeft = 0.34f;
    flashIn = 4 + (random >> 8 & 255) / 25.0f;
  }
}

// How bright the lightning is, of 256: twice, and the second one fades.
int flashNow() {
  if (flashLeft <= 0) return 0;
  return flashLeft > 0.26f ? 170 : flashLeft > 0.2f ? 30 : (int)(flashLeft * 700);
}

// Clouds: for every direction where the cloud there begins and how thick it is,
// and from which amount of clouds on it shows.
uint8_t cloudLow[1024], cloudHigh[1024], cloudFrom[1024];
void makeClouds() {
  uint32_t seed = 99;
  auto next = [&](int n) {
    seed = seed * 1664525u + 1013904223u;
    return (int)((seed >> 12) % n);
  };
  for (int i = 0, k = 0; i < 1024; k++) {
    const int wide = min(1024 - i, 46 + next(70)), low = 26 + next(34), from = k % 4 == 0 ? 0 : k % 4 == 2 ? 70 : 130;
    const int b1 = wide / 4 + next(max(1, wide / 5)), b2 = wide * 2 / 3 + next(max(1, wide / 6));
    for (int a = 0; a < wide; a++) {
      auto bump = [&](int mid, float r, float high) {
        const float q = 1 - (a - mid) * (a - mid) / (r * r);
        return q > 0 ? sqrtf(q) * high : 0;
      };
      const float h = max(max(bump(wide / 2, wide * 0.5f, 5), bump(b1, wide * 0.24f, 9)), bump(b2, wide * 0.3f, 13));
      cloudLow[i + a] = low;
      cloudHigh[i + a] = (uint8_t)h;
      cloudFrom[i + a] = from;
    }
    i += wide + next(14);
  }
}

// ---------- The color table -----------------------------------------------------
// Everything that looks the same day and night, from C_PINK on.
const uint32_t FIXED_COLORS[] = {
  0xff3ea5, 0xb02a74, 0xe0308f, 0x2b0035, 0xff2a2a, 0xfff6b0, 0x05000a, 0x7fb3ff, 0x587db2, 0xb7a6ff, 0x8074b2,
  0x8fe3c0, 0x649e86, 0xffd34d, 0xb29335, 0x2a2a33, 0x4f9e6c, 0x2a0a4a, 0x5a1450, 0x4a3a70, 0xfff0b8, 0xffffff,
};
static_assert(sizeof FIXED_COLORS / 4 == C_END - C_PINK, "one color for each name");

// Where in the day it is: between the lights a and b, t of 256.
struct Between {
  const Light *a, *b;
  int t;
  uint32_t color(int i) const { return blendRGB(a->c[i], b->c[i], t); }
  int tintBy() const { return a->tintBy + (b->tintBy - a->tintBy) * t / 256; }
  int dark() const { return a->dark + (b->dark - a->dark) * t / 256; }
};
Between lightNow() {
  int k = 0;
  while (minutes >= DAY_PLAN[k + 1].at) k++;
  const auto &from = DAY_PLAN[k], &to = DAY_PLAN[k + 1];
  return {&LIGHTS[from.light], &LIGHTS[to.light], (int)((minutes - from.at) * 256 / (to.at - from.at))};
}

void colors() {
  const Between now = lightNow();
  int dark = now.dark();
  const int tintBy = now.tintBy();
  uint32_t c[L_N];
  const int gray = (int)grayNow, flash = flashNow();
  auto dull = [&](uint32_t c, int by) {   // toward a darker blue-gray of the same brightness
    const int l = ((c >> 16 & 255) * 5 + (c >> 8 & 255) * 9 + (c & 255) * 2) >> 4;
    return blendRGB(c, (uint32_t)(l * 150 >> 8) << 16 | (l * 164 >> 8) << 8 | (l * 200 >> 8), by);
  };
  for (int i = 0; i < L_N; i++) {
    const bool cloud = i == L_CLOUD || i == L_CLOUDD;
    const bool sky = i <= L_DISC1 || i == L_HAZE || i == L_GHAZE || i == L_SKYLINE || cloud;
    const bool bright = i == L_EDGE || i == L_DASH || i == L_LAMP || i == L_SHOP;
    c[i] = dull(now.color(i), sky ? gray : bright ? gray / 4 : gray / 2);
    if (flash) c[i] = blendRGB(c[i], 0xe8e4ff, i <= L_SKY2 || cloud ? flash : flash / 2);
  }
  c[L_ROAD] = blendRGB(c[L_ROAD], c[L_SKY1], (int)rainNow / 6);   // a wet road mirrors a bit of the sky
  dark = min(256, dark + gray * 5 / 8);                           // under dark clouds the first lights go on

  // The sky.
  for (int i = 0; i < 32; i++)
    rgb[SKY + i] = i < 20 ? blendRGB(c[L_SKY0], c[L_SKY1], i * 256 / 20) : blendRGB(c[L_SKY1], c[L_SKY2], (i - 20) * 256 / 12);
  for (int i = 0; i < 8; i++) rgb[SUN + i] = blendRGB(c[L_DISC0], c[L_DISC1], i * 36);
  rgb[SUNLINE] = c[L_SKY1];
  rgb[SKYLINE] = c[L_SKYLINE];
  rgb[C_CLOUD] = c[L_CLOUD];
  rgb[C_CLOUDD] = c[L_CLOUDD];
  rgb[C_STAR] = blendRGB(c[L_SKY0], 0xffffff, constrain((dark - 180) * 3 - gray, 0, 230));
  rgb[C_RAIN] = blendRGB(0x8ea0d8, 0xe4ecff, 256 - dark);
  rgb[C_SIREN] = 0x2f6bff;
  rgb[C_ICE] = 0xbfe0ff;
  rgb[C_GOLD] = 0xc98a00;
  rgb[C_GOLDL] = 0xfff6c0;

  // The houses: walls of four low and four high ones, lit windows and roof lines.
  const uint32_t wall[8] = {0xb0486f, 0xb86a50, 0x3f8c88, 0x7657a8, 0x1d0f45, 0x2a1258, 0x15123f, 0x331050};
  const uint32_t lit[3] = {0xffe9a0, 0xffd84a, 0x7fd4ff}, trim[3] = {0x3ef0ff, 0xff7ac8, 0xffe066};
  uint32_t w[8], l[3], tr[3];
  for (int i = 0; i < 8; i++) {
    w[i] = blendRGB(wall[i], c[L_TINT], tintBy);
    w[i] = dull(w[i], gray / 2);
    if (flash) w[i] = blendRGB(w[i], 0xe8e4ff, flash / 2);
  }
  for (int i = 0; i < 3; i++) {   // the windows go on one kind after the other
    l[i] = blendRGB(blendRGB(c[L_GLASS], 0xffffff, i == 2 ? 90 : 30), lit[i], constrain(dark * 2 - 90 - i * 70, 0, 256));
    tr[i] = dull(trim[i], gray / 4);
  }
  const uint32_t haze = c[L_HAZE];
  for (int f = 0; f < FADES; f++) {
    const int t = f * 218 / (FADES - 1);
    for (int i = 0; i < 8; i++)
      for (int s = 0; s < 2; s++) rgb[WALL + (i * 2 + s) * FADES + f] = blendRGB(s ? blendRGB(w[i], 0, 80) : w[i], haze, t);
    for (int i = 0; i < 3; i++) {
      rgb[LIT + i * FADES + f] = blendRGB(l[i], haze, t);
      rgb[TRIM + i * FADES + f] = blendRGB(tr[i], haze, t);
    }
    rgb[DARK + f] = blendRGB(c[L_GLASS], haze, t);
    rgb[DARK + FADES + f] = blendRGB(c[L_GLASST], haze, t);
    rgb[AWN + f] = blendRGB(c[L_AWN], haze, t);
    rgb[SHOP + f] = blendRGB(c[L_SHOP], haze, t);
  }

  // The ground.
  const uint32_t ground[G_N] = {
    c[L_ROAD], c[L_WALK], c[L_EDGE], c[L_DASH], c[L_STRIPE], c[L_PARK], c[L_PARK2],
    c[L_SEA], blendRGB(c[L_SEA], c[L_SHALLOW], 150), c[L_SHALLOW], blendRGB(c[L_SHALLOW], 0xffffff, 170 - dark / 3),
    c[L_SAND], blendRGB(c[L_SAND], c[L_ROAD], 60)};
  for (int g = 0; g < G_N; g++) for (int f = 0; f < FADES; f++) {
    uint32_t q = ground[g];
    if (f >= 2 && (g == G_DASH || g == G_STRIPE)) q = blendRGB(q, ground[G_ROAD], 128);   // far away a pixel holds line and road
    if (f >= 2 && g == G_SEA2) q = ground[G_SEA];
    rgb[GROUND + g * FADES + f] = g >= G_SEA && g <= G_FOAM ? blendRGB(q, haze, f * 34) : blendRGB(q, c[L_GHAZE], f * 60);
  }

  for (int i = 0; i < C_END - C_PINK; i++) rgb[C_PINK + i] = FIXED_COLORS[i];
  rgb[M_SEA] = 0x1c4ca4;   // the map looks the same day and night
  rgb[M_SHALLOW] = 0x4a94d8;
  rgb[M_SAND] = 0xf6d996;
  rgb[C_PALM] = c[L_PALM];
  rgb[C_PALMF] = c[L_PALMF];
  rgb[C_POLE] = c[L_POLE];
  rgb[C_LAMP] = c[L_LAMP];
  for (int i = 0; i < P_COLORS; i++) rgb[P_SLOT[i]] = P_RGB[i];   // the characters use the free places between
}

}  // namespace world
