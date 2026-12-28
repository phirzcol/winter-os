#pragma once
// The board the game is built for. A board file holds the pins, sets up the
// screen and the input, and names its display. The display has its own file
// in displays/, so two boards with the same display share it. Together they
// give the game the same few things on every board.
//
// From the display file:
//   SCREEN_W, SCREEN_H   size the game draws in px, as the screen stands upright
//   SCREEN_ROUND         1 when its corners are cut off
//   SCREEN_SHAPE         the layout the screens use on it (screen::Shape in gfxutil.h),
//   SCREEN_SHAPE_LYING   and the one for when it is turned onto its side
//   display::create()    the driver for the display
//
// From the board file:
//   SCREEN_TURNS         1 when the board can be held upright or lying, and that picks the view
//   STEERS_BY_TILT       1 when lanes are changed by tilting the board
//   HAS_WORLD            1 when it runs the free city mode (src/world/), which needs a 240 x 240 screen
//   gfx                  the frame every screen draws into
//   board::begin()       start the screen and the input
//   board::update(may)   once per frame; true when the screen was turned (only if `may` is set)
//   board::takeClicks()  steps left (-) or right (+) since the last call; in menus up and down
//   board::takePress()   true once for every press
//   board::wantedLane()  lane 0..2 the board asks for directly, or -1 to steer by clicks
//   board::batteryPercent()  battery level 0..100, or -1 when the board cannot measure one
//   board::show()        send the finished frame to the screen
//
// With HAS_WORLD also, for frames with one byte per pixel and a color table:
//   board::smallFrame()  the frame to draw into; the one before may still be on its way to the screen
//   board::showSmall()   send it in the background, with an image on top if there is one
//   board::waitForDisplay()  until everything is sent; before drawing into `gfx` again
//
// The board is picked from the board the sketch is built for. For another
// board, add a file in boards/ and a line here. For another display, add a
// file in displays/ and include it from the board file.
#if defined(PAPP_PLATFORM)
#include "boards/papp_board.h"
#elif defined(ARDUINO_M5STACK_STICKC_PLUS2)
#include "boards/m5stickc_plus2.h"
#elif defined(ARDUINO_ESP32S3_DEV)
#include "boards/esp32s3_round_knob.h"
#else
#include "boards/esp32c3_round.h"
#endif
