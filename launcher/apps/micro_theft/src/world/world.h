#pragma once
// The free city mode: begin, one step, one picture. The rest of the game only
// uses this file.
#include "crashes.h"
#include "people.h"
#include "hud.h"

namespace world {

bool byItself = true;   // nobody plays: the car drives by itself

void reset() {          // a new game
  startSky();
  placeRoadside();
  placeCar();
  placeTraffic();
  placePolice();
  placeCoins();
  placePeople();
}

void init() {           // once, after the start
  rndState = esp_random() | 1;
  buildMap();
  makeTables();
  makePalm();
  makeClouds();
  makeNearest();
  reset();
}

void update(float dt, int clicks = 0) {
  me.t += dt;
  if (caughtFor > 0) {  // everything stands still, only the message and the sky move
    me.v = 0;
    moveSky(dt, rnd());
    if ((caughtFor -= dt) <= 0) letGo();
    return;
  }
  if (byItself) driveItself(dt);
  else drivePlayer(dt, clicks);
  me.x += cosf(me.h) * me.v * dt;
  me.y += sinf(me.h) * me.v * dt;
  movePolice(dt);
  moveBodies(dt);
  moveFallen(dt);
  bumps();
  coolDown(dt);
  moveCoins(dt);
  movePeople(dt);
  moveSky(dt, rnd());
  moveCamera(dt);
}

// Draws into a frame with one byte per pixel; `rgb` holds the colors. After that
// menus can draw on top through `gfx`.
void begin(uint8_t *frame) {
  fb = frame;
  gfx = &canvas;
  colors();
}
void render(uint8_t *frame, bool hud) {
  begin(frame);
  placeEye();
  drawColumns((uint32_t)(eye.x * 65536), (uint32_t)(eye.y * 65536), eye.C, eye.S, (int)lroundf(me.camH * 1024 / FULL_TURN) & 1023);
  drawGround(eye.x, eye.y, eye.c, eye.s);
  drawThings();
  drawRain();
  if (hud) drawHud();
}
void renderMap(uint8_t *frame) {
  begin(frame);
  drawBigMap();
}

}  // namespace world
