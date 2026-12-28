#pragma once
// Board: M5StickC Plus2. An ESP32 with a small display, three buttons, a tilt
// sensor (MPU6886) and a battery.
//
//   menus   side button = up, power button = down, front button = confirm
//   game    tilt left or right to change lanes, front button = pause
//   view    held upright the road is seen from above (2D), lying on its left
//           side from behind the car (3D)
#include "../displays/st7789_135x240.h"
#include <Wire.h>

#define SCREEN_TURNS 1          // how the board is held picks the view
#define STEERS_BY_TILT 1
#define HAS_WORLD 0

// ---------- Display pins ----------------------------------------------------
#define TFT_SCK   13
#define TFT_MOSI  15
#define TFT_CS    5
#define TFT_DC    14
#define TFT_RST   12
#define TFT_BL    27            // backlight
#define SPI_HZ    40000000UL
#define ROTATION_UPRIGHT 0      // 2 = turn the upright picture around
#define ROTATION_LYING   1      // 3 = turn the lying picture around

// ---------- Buttons (pressed = low) and power -------------------------------
#define BTN_CONFIRM 37          // front
#define BTN_UP      39          // side
#define BTN_DOWN    35          // power button; holding it for 6 s switches the board off
#define POWER_HOLD  4           // kept high, or the board switches off when it runs on its battery
#define BTN_QUIET_MS 120        // a button counts once in this time

// ---------- Battery ---------------------------------------------------------
#define BAT_PIN      38         // battery voltage, halved by a divider on the board
#define BAT_EMPTY_MV 3300
#define BAT_FULL_MV  4150
#define BAT_EVERY_MS 2000       // measured this often

// ---------- Tilt sensor (MPU6886, I2C) --------------------------------------
#define IMU_SDA   21
#define IMU_SCL   22
#define IMU_ADDR  0x68
#define TILT_REVERSE_UPRIGHT 0  // 1 = swap left/right while the board stands upright
#define TILT_REVERSE_LYING   0  // 1 = swap left/right while it lies on its side
#define TILT_LANE_DEG   14.0f   // tilt this far to leave the middle lane
#define TILT_BACK_DEG    7.0f   // and back under this to return to it
#define TURN_LYING_DEG  60.0f   // turned further than this, the board counts as lying
#define TURN_UPRIGHT_DEG 30.0f  // turned back under this, as upright
#define TILT_SMOOTH      0.35f  // share of each new reading, 1 = no smoothing

#include "../gfxutil.h"         // screen::turn, after the display file above

namespace board {

Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, GFX_NOT_DEFINED);
Arduino_GFX *panel = display::create(bus, TFT_RST);
// Full frame, sent once per frame. For the lying board the canvas turns its
// drawing, so the frame that goes to the display keeps its shape.
Arduino_Canvas *canvas = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);

// ---------- tilt sensor -----------------------------------------------------
bool imuOk = false;
bool lying = false;           // the board lies on its side
float gx = 0, gy = 1;         // gravity across and along the board, smoothed, in g
int tiltLane = 1;             // lane the tilt asks for

bool imuWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission((uint8_t)IMU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

// Gravity along the short (x) and the long (y) side of the board, in g.
bool imuRead(float &x, float &y) {
  Wire.beginTransmission((uint8_t)IMU_ADDR);
  Wire.write(0x3B);   // first acceleration register
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)IMU_ADDR, (uint8_t)4) != 4) return false;
  int16_t rx = (int16_t)((Wire.read() << 8) | Wire.read());
  int16_t ry = (int16_t)((Wire.read() << 8) | Wire.read());
  x = rx / 16384.0f;   // the sensor starts in its 2 g range
  y = ry / 16384.0f;
  return true;
}

// Turns the drawing to how the board is held and tells the screens.
void applyTurn() {
  canvas->setRotation(lying ? ROTATION_LYING : ROTATION_UPRIGHT);
  screen::turn(lying);
}

// Reads the tilt. Returns true when the board was turned between upright and
// lying, which only happens while `mayTurn` is set.
bool update(bool mayTurn) {
  float x, y;
  if (!imuOk || !imuRead(x, y)) return false;
  gx += (x - gx) * TILT_SMOOTH;
  gy += (y - gy) * TILT_SMOOTH;
  if (gx * gx + gy * gy < 0.12f) {   // lying flat: no way to tell left from right
    tiltLane = 1;
    return false;
  }

  // How far the board is turned from upright, 0..90 degrees, whichever way.
  float turned = atan2f(fabsf(gx), fabsf(gy)) * 57.29578f;
  bool was = lying;
  if (mayTurn) {
    if (!lying && turned > TURN_LYING_DEG) lying = true;
    else if (lying && turned < TURN_UPRIGHT_DEG) lying = false;
  }

  // Steering: the tilt away from the position the board is held in. Turning
  // the board clockwise, like a steering wheel, steers right.
  float tilt = lying ? atan2f(gy, fabsf(gx)) : atan2f(-gx, fabsf(gy));
  tilt *= 57.29578f;
  if (lying ? TILT_REVERSE_LYING : TILT_REVERSE_UPRIGHT) tilt = -tilt;
  if (tiltLane == 1) tiltLane = tilt < -TILT_LANE_DEG ? 0 : tilt > TILT_LANE_DEG ? 2 : 1;
  else if (tiltLane == 0 && tilt > -TILT_BACK_DEG) tiltLane = tilt > TILT_LANE_DEG ? 2 : 1;
  else if (tiltLane == 2 && tilt < TILT_BACK_DEG) tiltLane = tilt < -TILT_LANE_DEG ? 0 : 1;

  if (lying == was) return false;
  applyTurn();
  return true;
}

// The lane the tilt asks for, 0..2. Without a working sensor -1: the buttons steer.
int wantedLane() { return imuOk ? tiltLane : -1; }

// ---------- buttons ---------------------------------------------------------
struct Button { uint8_t pin; bool down; uint32_t last; };
Button btnConfirm = {BTN_CONFIRM}, btnUp = {BTN_UP}, btnDown = {BTN_DOWN};

// True once when the button goes down.
bool tapped(Button &b) {
  bool down = digitalRead(b.pin) == LOW;
  bool hit = down && !b.down && millis() - b.last > BTN_QUIET_MS;
  if (hit) b.last = millis();
  b.down = down;
  return hit;
}

int takeClicks() { return (tapped(btnDown) ? 1 : 0) - (tapped(btnUp) ? 1 : 0); }
bool takePress() { return tapped(btnConfirm); }

// Battery level in percent, from its voltage. On USB power it reads full.
int batteryPercent() {
  static uint32_t last = 0;
  static int percent = -1;
  if (percent < 0 || millis() - last >= BAT_EVERY_MS) {
    last = millis();
    uint32_t mv = 0;
    for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(BAT_PIN);
    mv = mv / 8 * 2;
    percent = constrain(((int)mv - BAT_EMPTY_MV) * 100 / (BAT_FULL_MV - BAT_EMPTY_MV), 0, 100);
  }
  return percent;
}

void begin() {
  pinMode(POWER_HOLD, OUTPUT);
  digitalWrite(POWER_HOLD, HIGH);
  pinMode(BTN_CONFIRM, INPUT);   // these pins have their pull-ups on the board
  pinMode(BTN_UP, INPUT);
  pinMode(BTN_DOWN, INPUT);

  Wire.begin(IMU_SDA, IMU_SCL, 400000);
  imuWrite(0x6B, 0x80);          // reset
  delay(50);
  imuOk = imuWrite(0x6B, 0x01);  // wake up
  delay(20);
  float x, y;
  if (imuOk && imuRead(x, y)) {  // start the way the board is held
    gx = x;
    gy = y;
    lying = fabsf(x) > fabsf(y);
  } else {
    imuOk = false;
    Serial.println("tilt sensor not found, buttons steer");
  }

  if (!canvas->begin(SPI_HZ)) Serial.println("display init failed");
  applyTurn();
  canvas->fillScreen(0);
  canvas->flush();
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
}

void show() { canvas->flush(); }

}  // namespace board

Arduino_GFX *gfx = board::canvas;
