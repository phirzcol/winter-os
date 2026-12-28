#pragma once
// Loading screen: a few of the pictures in loading_art.h, one after the other,
// each with its line of text, above a progress bar.
#include "config.h"
#include "gfxutil.h"
#include "sprites.h"
#include "loading_art.h"

namespace loading {

const int SHOWN = 3;   // pictures per loading
static_assert(PICTURES >= SHOWN, "too few pictures");
uint8_t order[PICTURES];
int first = PICTURES;  // place in `order` of the first picture shown now

// Goes to the next pictures. They come in random order, and one that was shown
// comes back only when too few new ones are left.
void next() {
  first += SHOWN;
  if (first + SHOWN <= PICTURES) return;
  first = 0;
  for (int i = 0; i < PICTURES; i++) {
    int j = esp_random() % (i + 1);
    order[i] = order[j];
    order[j] = i;
  }
}

// One entry per screen::Shape. Everything is measured from the middle of the screen.
struct Layout {
  int16_t picX, picY, cell;      // upper left corner of the picture, size of its cells
  int16_t textX;                 // middle column of the text, the title and the bar
  int16_t textY, titleY, barY;   // middle rows
  int16_t barW;
  bool twoLines;                 // the text is cut into two lines
};
const Layout LAYOUTS[3] = {
  {-120, -120, 2, 0, 65, 86, 105, 90, false},   // BIG
  {-60, -92, 1, 0, 14, 56, 78, 100, true},      // PORTRAIT
  {-115, -44, 1, 63, -24, 16, 36, 96, true},    // LANDSCAPE: the text is beside the picture
};
const uint32_t BACK = 0x0c0018, TEXT = 0xffb8e0;

void drawPicture(const Picture &p, int x, int y, int cell) {
  const uint8_t *run = p.runs;
  for (int row = 0; row < PIC_H; row++) {
    for (int col = 0; col < PIC_W;) {
      const uint8_t code = *run++;
      const int length = code >> 6 == 3 ? *run++ : (code >> 6) + 1;
      gfx->fillRect(x + col * cell, y + row * cell, length * cell, cell, p.colors[code & 63]);
      col += length;
    }
  }
}

// The columns from..to of the text with their middle at cx, cy.
void drawText(const Picture &p, int from, int to, int cx, int cy) {
  const uint16_t shades[4] = {0, mix(BACK, TEXT, 1 / 3.0f), mix(BACK, TEXT, 2 / 3.0f), C(TEXT)};
  const int x0 = cx - (to - from) / 2 - from, y0 = cy - p.textH / 2;
  for (int y = 0; y < p.textH; y++)
    for (int x = from; x < to; x++) {
      const int i = y * p.textW + x, shade = p.text[i / 4] >> (i % 4 * 2) & 3;
      if (shade) gfx->drawPixel(x0 + x, y0 + y, shades[shade]);
    }
}

void render(float tm) {
  const Layout &L = LAYOUTS[screen::shape()];
  const int cx = screen::cx, cy = screen::cy, tx = cx + L.textX;
  const float part = min(1.0f, tm / LOADING_SECONDS);
  const Picture &p = ALL[order[first + min(SHOWN - 1, (int)(part * SHOWN))]];

  gfx->fillScreen(C(BACK));
  drawPicture(p, cx + L.picX, cy + L.picY, L.cell);
  for (int i = 1; i <= 2; i++)   // on a big screen only the lower edge of this frame is visible
    gfx->drawRect(cx + L.picX - i, cy + L.picY - i, PIC_W * L.cell + 2 * i, PIC_H * L.cell + 2 * i, C(0xff3ea5));

  drawSprite(SPR_LOADING, cy + L.titleY, L.textX);   // before the text: its box reaches a bit into it
  if (L.twoLines) {
    drawText(p, 0, p.textCut, tx, cy + L.textY);
    drawText(p, p.textCut, p.textW, tx, cy + L.textY + p.textH);
  } else {
    drawText(p, 0, p.textW, tx, cy + L.textY);
  }
  gfx->drawRect(tx - L.barW / 2, cy + L.barY - 4, L.barW, 9, C(0xffffff));
  gfx->fillRect(tx - L.barW / 2 + 2, cy + L.barY - 2, (int)((L.barW - 4) * part), 5, C(0x3ef0ff));
}

}  // namespace loading
