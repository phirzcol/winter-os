#pragma once
// Start menu, the How to play screen, the settings, the panel of the view screen
// and the pause menu. Turn to choose, press to confirm. Every list goes around at
// its ends. What runs behind them is drawn before, by the main file.
#include "config.h"
#include "gfxutil.h"
#include "sprites.h"
#include "intro.h"
#include "city.h"

namespace menu {

enum Item { PLAY, HOW_TO, SETTINGS, COUNT };
enum Choice { NONE, START, SHOW_HOW_TO, SHOW_SETTINGS };

int selected = PLAY;

void reset() { selected = PLAY; }

Choice update(int clicks, bool press) {
  selected = wrapIndex(selected + clicks, COUNT);
  if (!press) return NONE;
  return selected == PLAY ? START : selected == HOW_TO ? SHOW_HOW_TO : SHOW_SETTINGS;
}

// Start menu, one entry per screen shape (screen::Shape). All positions are
// measured from the middle of the screen.
struct Layout {
  int16_t listX, listY;      // middle of the first pill
  int16_t gap;               // from one pill to the next
  int16_t pillW, pillH;
  const Sprite *logo;        // small logo beside or above the list, or none
  int16_t logoX, logoY;
};
const Layout LAYOUTS[3] = {
  {0, 0, 34, 144, 30, &SPR_LOGO_XXS, 0, -57},         // BIG: logo above the list
  {0, 12, 32, 131, 28, &SPR_LOGO_S, 0, -60},         // PORTRAIT: logo above the list
  {52, -35, 35, 130, 30, &SPR_LOGO_XS, -68, 0},     // LANDSCAPE: logo left of the list
};

/* Direct tap hit-test on Start Menu pills (PLAY / HOW TO PLAY / SETTINGS) */
Choice tapMain(int tx, int ty) {
  const Layout &L = LAYOUTS[screen::shape()];
  const int cx = screen::cx, cy = screen::cy;
  for (int i = 0; i < COUNT; i++) {
    int y = cy + L.listY + i * L.gap;
    int x0 = cx + L.listX - L.pillW / 2 - 8;
    int x1 = cx + L.listX + L.pillW / 2 + 8;
    int y0 = y - L.pillH / 2 - 2;
    int y1 = y + L.pillH / 2 + 2;
    if (tx >= x0 && tx <= x1 && ty >= y0 && ty <= y1) {
      selected = i;
      return selected == PLAY ? START : selected == HOW_TO ? SHOW_HOW_TO : SHOW_SETTINGS;
    }
  }
  return NONE;
}

// `battery` is the level in percent, or -1 on a board that has none to show.
// `logo`: draw it too. Over the city the display adds it (see logoPlace).
void render(int battery, bool logo) {
  // Each item sits in its own pill over the scene: black, or pink when selected.
  const uint16_t black = C(0x0a0014), pink = C(0xff3ea5);
  const Sprite *items[COUNT] = {&SPR_MENU_PLAY, &SPR_MENU_HOWTO, &SPR_MENU_SETTINGS};
  const Layout &L = LAYOUTS[screen::shape()];
  const int cx = screen::cx, cy = screen::cy;
  if (L.logo && logo) drawSprite(*L.logo, cy + L.logoY, L.logoX);
  for (int i = 0; i < COUNT; i++) {
    int y = cy + L.listY + i * L.gap;
    gfx->fillRoundRect(cx + L.listX - L.pillW / 2, y - L.pillH / 2, L.pillW, L.pillH, L.pillH / 2, i == selected ? pink : black);
    drawSprite(*items[i], y, L.listX);
  }
  if (battery >= 0) {   // top left corner; a round screen has none, so there it sits at the top
    if (screen::isRound) batteryIcon(cx - 11, 10, battery);
    else batteryIcon(5, 5, battery);
  }
}

// ---------- How to play -------------------------------------------------------
// The rules on one screen; press goes back to the menu. Each shape has its own
// list of lines: x from the middle of the screen, y as a screen row. A narrow
// screen gets the long line in two parts, a low one gets two columns.
struct HowLine { const Sprite *text; int16_t x, y; };
const Sprite &HOW_STEER = STEERS_BY_TILT ? SPR_HOW_TILT : SPR_HOW1;   // the board says how it steers
const HowLine HOW_BIG[] = {
  {&HOW_STEER, 0, 82}, {&SPR_HOW2, 0, 98}, {&SPR_HOW_COINS, 0, 118}, {&SPR_HOW_STARS, 0, 134},
  {&SPR_HOW3, 0, 154}, {&SPR_HOW4, 0, 170}, {&SPR_HOW5, 0, 186}, {HAS_WORLD ? &SPR_HOW_PAGES : &SPR_BACK, 0, 210}, {nullptr, 0, 0}};
const HowLine HOW_PORTRAIT[] = {
  {&HOW_STEER, 0, 60}, {&SPR_HOW2, 0, 76}, {&SPR_HOW_COINS, 0, 98}, {&SPR_HOW_STARS_A, 0, 114}, {&SPR_HOW_STARS_B, 0, 130},
  {&SPR_HOW3, 0, 152}, {&SPR_HOW4, 0, 168}, {&SPR_HOW5, 0, 184}, {&SPR_BACK, 0, 218}, {nullptr, 0, 0}};
const HowLine HOW_LANDSCAPE[] = {
  {&HOW_STEER, -61, 46}, {&SPR_HOW2, -61, 62}, {&SPR_HOW_COINS, -61, 80}, {&SPR_HOW_STARS_A, -61, 96}, {&SPR_HOW_STARS_B, -61, 112},
  {&SPR_HOW3, 57, 50}, {&SPR_HOW4, 57, 66}, {&SPR_HOW5, 57, 82}, {&SPR_BACK, 57, 112}, {nullptr, 0, 0}};
const HowLine *const HOW_LINES[3] = {HOW_BIG, HOW_PORTRAIT, HOW_LANDSCAPE};
const int16_t HOW_TITLE_Y[3] = {50, 22, 13};   // the line under the title follows 18 rows below

// The free city has a page of its own; turning shows the other one.
const HowLine HOW_WORLD[] = {
  {&SPR_HOW_DRIVE, 0, 82}, {&SPR_HOW2, 0, 98}, {&SPR_HOW_COINS, 0, 118}, {&SPR_HOW_DROP, 0, 134},
  {&SPR_HOW_PERSON, 0, 154}, {&SPR_HOW_COPS, 0, 170}, {&SPR_HOW_HITS, 0, 186}, {&SPR_HOW_PAGES, 0, 210}, {nullptr, 0, 0}};

void renderHowTo(bool world) {
  gfx->fillScreen(C(0x14002e));
  const int titleY = HOW_TITLE_Y[screen::shape()];
  drawSprite(HAS_WORLD ? (world ? SPR_HOW_CITY : SPR_HOW_ROAD) : SPR_MENU_HOWTO, titleY);
  gfx->drawFastHLine(screen::cx - 50, titleY + 18, 100, C(0xff3ea5));
  for (const HowLine *l = world ? HOW_WORLD : HOW_LINES[screen::shape()]; l->text; l++) drawSprite(*l->text, l->y, l->x);
}

// ---------- Settings ----------------------------------------------------------
// A list of lines, each with a value that a press changes. The scene behind it
// shows every choice at once. A mode with other settings opens its own list.
struct Line {
  const Sprite *name;
  uint8_t *value;                // null: this line goes back
  const Sprite *const *names;    // one for each value (or nullptr if textVals used)
  uint8_t count;
  const char *textName = nullptr;          // optional 5x7 text label (when name == nullptr)
  const char *const *textVals = nullptr;   // optional 5x7 text values + 4-bar visual meter
};
enum Change { NOTHING, CHANGED, DONE };

const Sprite *const PLACE_NAMES[city::PLACES] = {&SPR_HIGHWAY, &SPR_BEACH, &SPR_CITY};
const Sprite *const TIME_NAMES[city::TIMES] = {&SPR_DAY, &SPR_SUNSET, &SPR_NIGHT};
const Line PLACE = {&SPR_SET_PLACE, &city::place, PLACE_NAMES, city::PLACES};
const Line GO_BACK = {&SPR_SET_BACK, nullptr, nullptr, 0};
const Line ROAD_SETTINGS[] = {PLACE, {&SPR_SET_TIME, &city::timeOfDay, TIME_NAMES, city::TIMES}, GO_BACK};

const Line *lines = ROAD_SETTINGS;
int lineCount = 0, setting = 0;

template <int N> void openSettings(const Line (&list)[N]) {
  lines = list;
  lineCount = N;
  setting = 0;
}

Change updateSettings(int clicks, bool press) {
  setting = wrapIndex(setting + clicks, lineCount);
  if (!press) return NOTHING;
  const Line &l = lines[setting];
  if (!l.value) return DONE;
  *l.value = wrapIndex(*l.value + 1, l.count);
  return CHANGED;
}

struct SettingsLayout {
  int16_t up;             // middle of the last line, above the bottom edge
  int16_t gap;            // from one line to the next
  int16_t pillW, pillH;
};
const SettingsLayout SETTINGS_LAYOUTS[3] = {
  {38, 28, 148, 24},      // BIG
  {22, 28, 127, 24},      // PORTRAIT
  {15, 26, 148, 23},      // LANDSCAPE
};
const SettingsLayout LONG_LIST = {24, 20, 186, 18};   // fits 9 lines cleanly on 400x240!
const int LONG = 4;
const int SETTING_INSET = 11;   // from the end of a pill to its text
const int SETTING_EDGE = 4;     // the panel is this much larger than its lines

/* Direct tap hit-test on any Settings row (selects AND cycles that exact row, or BACK!) */
Change tapSettings(int tx, int ty) {
  const SettingsLayout &L = lineCount > LONG ? LONG_LIST : SETTINGS_LAYOUTS[screen::shape()];
  const int x0 = screen::cx - L.pillW / 2 - 6;
  const int x1 = screen::cx + L.pillW / 2 + 6;
  if (tx < x0 || tx > x1) return NOTHING;
  for (int i = 0; i < lineCount; i++) {
    const int y = screen::h - L.up - (lineCount - 1 - i) * L.gap;
    if (ty >= y - L.gap / 2 && ty <= y + L.gap / 2) {
      setting = i;
      const Line &l = lines[setting];
      if (!l.value) return DONE;
      *l.value = wrapIndex(*l.value + 1, l.count);
      return CHANGED;
    }
  }
  return NOTHING;
}

void renderSettings() {
  const SettingsLayout &L = lineCount > LONG ? LONG_LIST : SETTINGS_LAYOUTS[screen::shape()];
  const int panelW = L.pillW + 2 * SETTING_EDGE, panelH = (lineCount - 1) * L.gap + L.pillH + 2 * SETTING_EDGE;
  const int panelX = screen::cx - panelW / 2;
  const int panelY = screen::h - L.up + L.pillH / 2 + SETTING_EDGE - panelH;
  gfx->fillRoundRect(panelX, panelY, panelW, panelH, L.pillH / 2 + SETTING_EDGE, C(0x0a0014));
  for (int i = 0; i < lineCount; i++) {
    const Line &l = lines[i];
    const int y = screen::h - L.up - (lineCount - 1 - i) * L.gap;
    const bool sel = (i == setting);
    if (sel) gfx->fillRoundRect(screen::cx - L.pillW / 2, y - L.pillH / 2, L.pillW, L.pillH, L.pillH / 2, C(0xff3ea5));
    if (!l.value) { drawSprite(*l.name, y); continue; }
    const int end = L.pillW / 2 - SETTING_INSET;   // name on the left, value on the right
    if (l.name && l.names) {
      const Sprite &value = *l.names[*l.value];
      drawSprite(*l.name, y, l.name->w / 2 - end);
      drawSprite(value, y, end - value.w / 2);
    } else if (l.textName && l.textVals) {
      /* Crisp 5x7 text setting + 4-bar neon visual slider (e.g. QUALITY [||||] ULTRA) */
      const int leftX = screen::cx - end;
      const int rightX = screen::cx + end;
      gfx->setTextSize(1);
      gfx->setTextColor(C(0xffffff));
      gfx->setCursor(leftX, y - 3);
      gfx->print(l.textName);
      const char *vstr = l.textVals[*l.value];
      const int vlen = (int)strlen(vstr) * 6;
      const int valX = rightX - vlen;
      /* Draw 4-segment visual meter right before the value text */
      const int barW = 7, barGap = 2, barH = 7;
      const int meterW = (int)l.count * (barW + barGap) - barGap;
      const int meterX = valX - meterW - 6;
      for (int b = 0; b < (int)l.count; b++) {
        uint16_t bc = (b <= (int)*l.value)
            ? (sel ? C(0xffe066) : C(0x3ef0ff))
            : C(0x2e1c48);
        gfx->fillRect(meterX + b * (barW + barGap), y - barH / 2, barW, barH, bc);
      }
      gfx->setTextColor(sel ? C(0xffe066) : C(0x3ef0ff));
      gfx->setCursor(valX, y - 3);
      gfx->print(vstr);
    }
  }
  /* Live FPS pill tucked cleanly above the Settings panel so you see exact speed while sliding Quality! */
  int fps = board::displayFps();
  if (fps > 0) {
    char ftxt[24];
    snprintf(ftxt, sizeof ftxt, "%d FPS", fps);
    int fw = (int)strlen(ftxt) * 6 + 10;
    int fx = screen::cx - fw / 2;
    int fy = max(2, panelY - 14);
    gfx->fillRoundRect(fx, fy, fw, 12, 5, C(0x0a0014));
    gfx->setTextSize(1);
    gfx->setTextColor(C(0x4eff8a));
    gfx->setCursor(fx + 5, fy + 2);
    gfx->print(ftxt);
  }
}

// ---------- View screen ------------------------------------------------------
// After Play the empty road runs in the view the run will use. This draws the
// small panel over it: the name of the view and how to get the other one.
struct ViewLayout {
  int16_t panelY, panelW, panelH;   // the panel hangs below the top edge
  int16_t nameX, nameY;             // name and hint, from the middle of the panel
  int16_t hintX, hintY;
  int16_t pressUp;                  // "press to start", above the bottom edge
};
const ViewLayout VIEWS[3] = {
  {36, 108, 64, 0, -8, 0, 18, 28},     // BIG: a round screen is narrow at the top, so the panel sits lower
  {16, 108, 64, 0, -8, 0, 18, 16},     // PORTRAIT
  {5, 152, 36, -46, 1, 22, 1, 11},     // LANDSCAPE: name and hint side by side
};

const int VIEW_EDGE = 10;   // at least this much panel on both sides of the name

void renderView(const Sprite &name, const Sprite &hint, float tm) {
  const ViewLayout &L = VIEWS[screen::shape()];
  const int w = max<int>(L.panelW, name.w + 2 * VIEW_EDGE), x = screen::cx - w / 2, mid = L.panelY + L.panelH / 2;
  gfx->fillRoundRect(x, L.panelY, w, L.panelH, 10, C(0x0a0014));
  gfx->drawRoundRect(x, L.panelY, w, L.panelH, 10, C(0xff3ea5));
  drawSprite(name, mid + L.nameY, L.nameX);
  drawSprite(hint, mid + L.hintY, L.hintX);
  if ((int)(tm * 2) % 2 == 0) drawSprite(SPR_PRESS_START, screen::h - L.pressUp);
}

// ---------- Pause menu --------------------------------------------------------
// Drawn over the frozen game: a dark band across the middle of the screen with
// the title and the choices. One entry per screen::Shape.
struct PauseLayout {
  int16_t bandW;             // 0 = across the whole screen
  int16_t titleY, firstY;    // title and first choice, below the top of the band
};
const PauseLayout PAUSES[3] = {{0, 26, 62}, {0, 26, 62}, {150, 25, 57}};
const int PAUSE_H = 62, PAUSE_GAP = 26;   // height of the band without its choices, and one choice

int choice = 0;

/* Direct tap hit-test on Pause Menu items (RESUME / MAP / SETTINGS / RESTART / EXIT) */
int tapPause(int tx, int ty, int count) {
  const PauseLayout &L = PAUSES[screen::shape()];
  const int cx = screen::cx, bh = PAUSE_H + count * PAUSE_GAP;
  const int y0 = screen::cy - bh / 2;
  if (tx < cx - 72 || tx > cx + 72) return -1;
  for (int i = 0; i < count; i++) {
    const int y = y0 + L.firstY + i * PAUSE_GAP;
    if (ty >= y - PAUSE_GAP / 2 && ty <= y + PAUSE_GAP / 2) {
      choice = i;
      return i;
    }
  }
  return -1;
}

void renderPause(const Sprite *const *items, int count) {
  const uint16_t pink = C(0xff3ea5);
  const PauseLayout &L = PAUSES[screen::shape()];
  const int cx = screen::cx, bw = L.bandW ? L.bandW : screen::w, bh = PAUSE_H + count * PAUSE_GAP;
  const int x0 = cx - bw / 2, y0 = screen::cy - bh / 2;
  gfx->fillRect(x0, y0, bw, bh, C(0x0a0014));
  gfx->writeFastHLine(x0, y0, bw, pink);                        // pink lines where the band ends on the screen
  gfx->writeFastHLine(x0, y0 + bh - 1, bw, pink);
  if (L.bandW) {
    gfx->fillRect(x0, y0, 1, bh, pink);
    gfx->fillRect(x0 + bw - 1, y0, 1, bh, pink);
  }
  drawSprite(SPR_PAUSED, y0 + L.titleY);
  for (int i = 0; i < count; i++) {
    const int y = y0 + L.firstY + i * PAUSE_GAP;
    if (i == choice) gfx->fillRoundRect(cx - 50, y - 11, 100, 22, 11, pink);
    drawSprite(*items[i], y);
  }
}

}  // namespace menu
