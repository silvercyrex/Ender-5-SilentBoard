// The pictures of ui.bin: more than one colour. Each one is a pile of full areas and masks, drawn from back to front.
// Their list is in ui_art.inc, made by make_ui.py. The places and colours of the areas and the masks are in the flash chip
#include "ui.h"
#include "ui_store.h"
#include "includes.h"
#include "ui_art.inc"

void uiArtSize(UI_ART a, int16_t * w, int16_t * h) { *w = art[a].w; *h = art[a].h; }

int16_t uiArtLine(UI_ART a, int16_t y, uint16_t done) { return y + art[a].h - (int32_t) art[a].h * MIN(done, 1000) / 1000; }

// white filament on the white page, or black on the dark one, would not be seen: it gets a little of the border colour
static UI_COL visible(UI_COL c)
{
  uint16_t a = uiMix(c, c, 0), b = uiMix(C_BG, C_BG, 0);
  int16_t far = ABS((a >> 11) - (b >> 11)) * 2 + ABS((a >> 5 & 63) - (b >> 5 & 63)) + ABS((a & 31) - (b & 31)) * 2;

  return far < 20 ? uiMix(c, C_EDGE, 12) : c;
}

void uiArtPart(int16_t x, int16_t y, UI_ART a, uint16_t done, UI_COL filament)
{
  int16_t line = uiArtLine(a, y, done);
  UI_ICON icon = (UI_ICON) (I_LAYERS + art[a].mask);

  filament = visible(filament);

  #ifdef UI_TEST
    extern bool uiSeenMode(void);
    extern void uiSeenPicture(int16_t x, int16_t y, int16_t w, int16_t h);
    if (uiSeenMode()) uiSeenPicture(x, y, art[a].w, art[a].h);
  #endif
  if (uiAssets != UI_ASSETS_OK) return;  // without the masks only blocks would be left

  for (uint16_t i = art[a].first; i < art[a + 1].first; i++)
  {
    struct { uint8_t x, y, w, h, a, b, t; } l;  // colour: a, mixed with b. t + 128: a full area, else the next mask

    uiFlashRead(uiLayerDir + i * sizeof(l), &l, sizeof(l));

    UI_COL color = uiMix(l.a == C_FILAMENT ? filament : l.a, l.b, l.t & 127);
    int16_t lx = x + l.x, ly = y + l.y, w = l.w, h = l.h;
    int16_t cut = MIN(MAX(line - ly, 0), h);  // the rows above it are pale, in the same way as in uiPic()

    if (l.t & 128)
    {
      if (cut) uiFill(lx, ly, w, cut, uiMix(color, C_GHOST, 28));
      if (cut < h) uiFill(lx, ly + cut, w, h - cut, color);
    }
    else
    {
      if (cut) uiIconRows(lx, ly, icon, w, h, 0, cut, uiMix(color, C_GHOST, 28));
      if (cut < h) uiIconRows(lx, ly, icon, w, h, cut, h, color);
      icon = (UI_ICON) (icon + 1);
    }
  }
}

void uiArt(int16_t x, int16_t y, UI_ART a) { uiArtPart(x, y, a, 1000, C_FILAMENT); }

void uiArtMeasuring(int16_t x, int16_t y, uint16_t done, uint16_t all)
{ // 5 x 5 points stand for all of them. They fill up from the back, row by row
  static const uint8_t corners[4] = {20, 24, 4, 0};  // the way of the bed screws: front left, front right, back right, back left
  bool four = (all == 4);
  uint8_t count = four ? 4 : 25, n = all ? MIN((uint32_t) done * count / all, count) : 0, at = MIN(n, count - 1);
  int16_t px = 0, py = 0;

  uiArt(x, y, ART_BED_SIDE);

  for (uint8_t i = 0; i < count; i++)
  {
    uint8_t row = i / 5, col = (row & 1) ? 4 - i % 5 : i % 5;  // to and fro, as the head goes

    if (four) { row = corners[i] / 5; col = corners[i] % 5; }

    int16_t cx = x + 40 + col * 35 - row * 4, cy = y + 107 + row * 13;

    uiIcon(cx - 6, cy - 3, I_DOT, i < n ? C_ICE : C_EDGE);
    if (i == at) { px = cx; py = cy; }
  }

  if (n < count) uiIcon(px - 16, py - 103, I_PROBE, C_TEXT);
}
