#pragma once
// The settings of the free city, as lists for the settings screen (menu.h).
#include "../menu.h"
#include "hud.h"

namespace world {

uint8_t stillStart = 0;   // behind the start menu: 0 = the city, 1 = the sunset with the grid

const Sprite *const TIME_NAMES[TIMES] = {&SPR_RUNS, &SPR_SUNRISE, &SPR_DAY, &SPR_SUNSET, &SPR_NIGHT};
const Sprite *const SPEED_NAMES[SPEEDS] = {&SPR_1X, &SPR_2X, &SPR_4X, &SPR_8X, &SPR_16X, &SPR_32X};
const Sprite *const WEATHER_NAMES[WEATHERS + 1] = {&SPR_RANDOM, &SPR_SUN, &SPR_CLOUDS, &SPR_RAIN, &SPR_STORM};
const Sprite *const ON_OFF[2] = {&SPR_OFF, &SPR_ON};
const Sprite *const START_NAMES[2] = {&SPR_DYNAMIC, &SPR_STATIC};

const char *const QUALITY_NAMES[QUALITIES] = {"LOW", "MED", "HIGH", "ULTRA"};

const menu::Line QUALITY = {nullptr, &quality, nullptr, QUALITIES, "QUALITY", QUALITY_NAMES};
const menu::Line TIME = {&SPR_SET_TIME, &timeChoice, TIME_NAMES, TIMES, nullptr, nullptr};
const menu::Line SPEED = {&SPR_SET_SPEED, &timeSpeed, SPEED_NAMES, SPEEDS, nullptr, nullptr};
const menu::Line CLOCK = {&SPR_SET_CLOCK, &showClock, ON_OFF, 2, nullptr, nullptr};
const menu::Line WEATHER = {&SPR_SET_WEATHER, &weatherChoice, WEATHER_NAMES, WEATHERS + 1, nullptr, nullptr};
const menu::Line SMALL_MAP = {&SPR_SET_MAP, &smallMap, ON_OFF, 2, nullptr, nullptr};
const menu::Line START_SCREEN = {&SPR_SET_START, &stillStart, START_NAMES, 2, nullptr, nullptr};
const menu::Line SETTINGS[] = {QUALITY, TIME, SPEED, CLOCK, WEATHER, SMALL_MAP, START_SCREEN, menu::PLACE, menu::GO_BACK};
const menu::Line PAUSE_SETTINGS[] = {QUALITY, TIME, SPEED, CLOCK, WEATHER, SMALL_MAP, menu::GO_BACK};   // while a game is paused

// The driving modes have the same setting for the time. There it always stands still.
const uint8_t ROAD_TIME[TIMES] = {city::SUNSET, city::DAY, city::DAY, city::SUNSET, city::NIGHT};

// Stored as one block. New ones go to the end, so what is stored stays right.
const menu::Line *const KEPT[] = {&TIME, &SPEED, &WEATHER, &CLOCK, &SMALL_MAP, &START_SCREEN, &QUALITY};
const int KEPT_COUNT = sizeof KEPT / sizeof *KEPT;

void applyQualityTier() {
  static const struct { int w, h; uint32_t zBlocks; int traffic, walkers, things, rad; } TIERS[QUALITIES] = {
    { 400, 240, 10, 16, 10, 110, 5 }, /* LOW   (1.0x — max FPS / S31) */
    { 512, 300, 14, 24, 13, 150, 6 }, /* MED   (1.6x — balanced) */
    { 640, 360, 19, 32, 16, 190, 7 }, /* HIGH  (2.4x — P4 default) */
    { 800, 480, 24, 40, 17, 230, 8 }, /* ULTRA (4.0x — max P4/PC detail!) */
  };
  if (quality >= QUALITIES) quality = 2;
  const auto &t = TIERS[quality];
  W = t.w;
  H = t.h;
  HORIZON = H * 96 / 240;
  F = H * 120 / 240;
  ZMAX = t.zBlocks << 16;
  activeTraffic = t.traffic;
  activeWalkers = t.walkers;
  activeMaxThings = t.things;
  activeRoadsideR = t.rad;
  rebuildResolutionTables();
  board::setCityResolution(W, H);
}

void applySettings() {
  useChoices();
  city::timeOfDay = ROAD_TIME[timeChoice];
  applyQualityTier();
}
void loadSettings(const uint8_t *stored, int count) {
  for (int i = 0; i < min(count, KEPT_COUNT); i++) if (stored[i] < KEPT[i]->count) *KEPT[i]->value = stored[i];
  applySettings();
}
void storeSettings(uint8_t *to) {
  for (int i = 0; i < KEPT_COUNT; i++) to[i] = *KEPT[i]->value;
}

}  // namespace world
