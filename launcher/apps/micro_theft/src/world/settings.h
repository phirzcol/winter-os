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

const menu::Line TIME = {&SPR_SET_TIME, &timeChoice, TIME_NAMES, TIMES};
const menu::Line SPEED = {&SPR_SET_SPEED, &timeSpeed, SPEED_NAMES, SPEEDS};
const menu::Line CLOCK = {&SPR_SET_CLOCK, &showClock, ON_OFF, 2};
const menu::Line WEATHER = {&SPR_SET_WEATHER, &weatherChoice, WEATHER_NAMES, WEATHERS + 1};
const menu::Line SMALL_MAP = {&SPR_SET_MAP, &smallMap, ON_OFF, 2};
const menu::Line START_SCREEN = {&SPR_SET_START, &stillStart, START_NAMES, 2};
const menu::Line SETTINGS[] = {TIME, SPEED, CLOCK, WEATHER, SMALL_MAP, START_SCREEN, menu::PLACE, menu::GO_BACK};
const menu::Line PAUSE_SETTINGS[] = {TIME, SPEED, CLOCK, WEATHER, SMALL_MAP, menu::GO_BACK};   // while a game is paused

// The driving modes have the same setting for the time. There it always stands still.
const uint8_t ROAD_TIME[TIMES] = {city::SUNSET, city::DAY, city::DAY, city::SUNSET, city::NIGHT};

// Stored as one block. New ones go to the end, so what is stored stays right.
const menu::Line *const KEPT[] = {&TIME, &SPEED, &WEATHER, &CLOCK, &SMALL_MAP, &START_SCREEN};
const int KEPT_COUNT = sizeof KEPT / sizeof *KEPT;

void applySettings() {
  useChoices();
  city::timeOfDay = ROAD_TIME[timeChoice];
}
void loadSettings(const uint8_t *stored, int count) {
  for (int i = 0; i < min(count, KEPT_COUNT); i++) if (stored[i] < KEPT[i]->count) *KEPT[i]->value = stored[i];
  applySettings();
}
void storeSettings(uint8_t *to) {
  for (int i = 0; i < KEPT_COUNT; i++) to[i] = *KEPT[i]->value;
}

}  // namespace world
