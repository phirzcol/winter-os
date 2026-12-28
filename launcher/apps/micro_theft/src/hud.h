#pragma once
// The row at the top of a running game: wanted stars on the left, coins on the
// right. Every mode uses it. A round screen is narrow at the top, so there the
// row sits lower and further in.
#include "config.h"
#include "gfxutil.h"

namespace hud {

const int Y = 12, INSET = 5, Y_ROUND = 34, INSET_ROUND = 52;
const int STAR_R = 6, STAR_GAP = 16;
const int LETTER_W = 12;                 // of the numbers, text size 2
const uint16_t STAR_ON = C(0xffe066), STAR_OFF = C(0x7d5fa0), EDGE = C(0x0a0014);

inline int row() { return screen::isRound ? Y_ROUND : Y; }
inline int inset() { return screen::isRound ? INSET_ROUND : INSET; }

void drawStar(int i, uint16_t color, int grow = 0) {
  outlinedStar(inset() + STAR_R + 1 + i * STAR_GAP, row(), STAR_R + grow, color, EDGE);
}

// A spinning gold coin. `spin` 0..1 is how far it is turned (1 = facing you).
void drawCoin(int x, int y, float r, float spin) {
  int ry = max(1, (int)(r + 0.5f)), rx = max(1, (int)(r * (0.3f + 0.7f * spin) + 0.5f));
  gfx->fillEllipse(x, y, rx, ry, C(0xc98a00));
  if (rx > 2 && ry > 2) gfx->fillEllipse(x, y, rx - 2, ry - 2, C(0xffd84a));
  if (rx > 4) gfx->fillRect(x - 1, y - ry / 2, 2, ry, C(0xc98a00));
}

void print(const char *text, int x, int y, uint16_t color) {   // with a shadow
  gfx->setTextSize(2);
  gfx->setTextColor(EDGE);
  gfx->setCursor(x + 1, y + 1);
  gfx->print(text);
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(text);
}

// A coin and a number, 14 rows high around y.
const int COIN_W = 18;
int coinsWidth(const char *number) { return COIN_W + (int)strlen(number) * LETTER_W; }
void drawCoins(const char *number, int x, int y, bool popped = false) {
  drawCoin(x + 7, y, popped ? 8 : 6, 1);
  print(number, x + COIN_W, y - 7, STAR_ON);
}
void drawCoins(int n, bool popped) {   // at their place in the row: they end at the inset
  char number[8];
  snprintf(number, sizeof number, "%d", n);
  drawCoins(number, screen::w - inset() - coinsWidth(number), row(), popped);
}

}  // namespace hud
