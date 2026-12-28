#include "ui.h"
#include "ui_pages.h"
#include "ui_store.h"
#include "ui_builtin.h"
#include "ui_corner.h"
#include "includes.h"
#include <stdarg.h>

#define BAND_PIXELS   (LCD_WIDTH * 16)
#define DIRTY_COUNT   8
#define RELEASE_MS    40    // a finger on a resistive screen bounces
#define SHOW_PRESS_MS 90    // a short tap still flashes the button
#define SLIDE_OFF     14    // so far the finger may leave the button

#ifdef __arm__
  #define HOT __attribute__((optimize("O2")))  // the loops that touch every pixel
#else
  #define HOT
#endif

UI_STATS uiStats;

static uint16_t band[BAND_PIXELS] __attribute__((aligned(4)));
static uint16_t palette[C_COUNT];
static struct { int16_t x0, y0, x1, y1; } clip, dirty[DIRTY_COUNT];
static uint8_t dirtyCount = 0;
static const UI_PAGE * curPage = NULL;
static uint8_t behind = 0;  // inside of tick(), of the main loop or of an end(): nothing may wait there
static uint8_t heldId = UI_NONE, lookId = UI_NONE;  // finger went down on it, shown as pressed

static enum { DRAW, HIT, FIND, LIST } mode = DRAW;  // LIST: only in the tests
static struct { int16_t x, y; uint8_t id; UI_KIND kind; int16_t rx, ry, rw, rh; } query;

//
// Colours
//

#define TO(v, m) (((v) * (m) + 127) / 255)  // rounded: cutting would make dark colours visibly darker
#define C565(c) (uint16_t)(TO((c) >> 16, 31) << 11 | TO((c) >> 8 & 255, 63) << 5 | TO((c) & 255, 31))
static const uint32_t themes[2][C_COUNT] = {
  // bg       panel     panel2    edge      text      dim       sun       sunedge   ink       hot       ice       red       white     lilac     shadow    ghost     filament
  {0x0e2a33, 0x184552, 0x22586a, 0x4a8395, 0xf4f8f5, 0xb3d0d6, 0xffd34d, 0xffd34d, 0x0e2a33, 0xff9270, 0x8fd6ea, 0xd42a2a, 0xffffff, 0xcbb6ff, 0x0a2028, 0x1c4a58, 0x6fd08c},
  {0xffffff, 0xdfecef, 0xc3dbe1, 0x6a8d98, 0x0e2a33, 0x3f626c, 0xffd34d, 0xb8860b, 0x0e2a33, 0xc2410c, 0x0b6f8a, 0xc62020, 0xffffff, 0x6a4bc4, 0xb4cdd4, 0xa9c6cd, 0x6fd08c}};
static const uint8_t to32[16] = {0, 2, 4, 6, 9, 11, 13, 15, 17, 19, 21, 23, 26, 28, 30, 32};

void uiSetTheme(bool light) { for (uint8_t i = 0; i < C_FILAMENT; i++) palette[i] = C565(themes[light][i]); if (!palette[C_FILAMENT]) palette[C_FILAMENT] = C565(themes[0][C_FILAMENT]); }

static inline uint16_t raw(UI_COL c) { return c < C_COUNT ? palette[c] : (uint16_t) c; }

// t: 0 to 32. All three parts of the colour in one multiplication
static inline uint16_t mix(uint16_t a, uint16_t b, uint32_t t)
{
  uint32_t x = (a | (uint32_t) a << 16) & 0x07E0F81F, y = (b | (uint32_t) b << 16) & 0x07E0F81F;

  x = (x + ((y - x) * t >> 5)) & 0x07E0F81F;
  return x | x >> 16;
}

UI_COL uiMix(UI_COL a, UI_COL b, uint8_t t) { return 0x10000u | mix(raw(a), raw(b), t); }
void uiSetFilament(UI_COL color) { palette[C_FILAMENT] = raw(color); }

//
// Shapes
//

static inline uint16_t * at(int16_t x, int16_t y) { return band + (y - clip.y0) * (clip.x1 - clip.x0) + x - clip.x0; }
static inline bool outside(int16_t x, int16_t y, int16_t w, int16_t h) { return x >= clip.x1 || y >= clip.y1 || x + w <= clip.x0 || y + h <= clip.y0; }

static void span(int16_t x0, int16_t x1, int16_t y, uint16_t c)
{
  if (x0 < clip.x0) x0 = clip.x0;
  if (x1 > clip.x1) x1 = clip.x1;

  if (x0 >= x1) return;

  uint16_t * p = at(x0, y), * e = p + (x1 - x0);

  if ((uintptr_t) p & 2) *p++ = c;
  for (uint32_t cc = c | (uint32_t) c << 16; e - p >= 2; p += 2) *(uint32_t *) p = cc;
  if (p < e) *p = c;
}

static inline void dot(int16_t x, int16_t y, uint16_t c, uint32_t t)
{
  if (x < clip.x0 || x >= clip.x1 || t == 0) return;

  uint16_t * p = at(x, y);

  *p = (t >= 32) ? c : mix(*p, c, t);
}

void uiFill(int16_t x, int16_t y, int16_t w, int16_t h, UI_COL color)
{
  if (outside(x, y, w, h)) return;

  for (int16_t j = MAX(y, clip.y0); j < MIN(y + h, clip.y1); j++) span(x, x + w, j, raw(color));
}

static const uint8_t * cornerOf(uint8_t * r)
{
  switch (*r)
  {
    case 14: return corner14;
    case 12: return corner12;
    case 8:  return corner8;
    case 6:  return corner6;
    default: *r = 0; return NULL;
  }
}

void uiBox(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t r, UI_COL fill, UI_COL edge)
{
  if (outside(x, y, w, h)) return;

  const uint8_t * corner = cornerOf(&r);
  uint16_t f = raw(fill), e = raw(edge);

  for (int16_t j = MAX(y, clip.y0); j < MIN(y + h, clip.y1); j++)
  {
    int16_t row = MIN(j - y, y + h - 1 - j);
    int16_t in = (row < r) ? r : 0;

    if (row < 2)
    {
      span(x + in, x + w - in, j, e);
    }
    else
    {
      int16_t b = MAX(in, 2);

      span(x + in, x + b, j, e);
      span(x + b, x + w - b, j, f);
      span(x + w - b, x + w - in, j, e);
    }

    for (int16_t i = 0; i < in; i++)
    {
      uint8_t c = corner[row * r + i], o = to32[c >> 4], n = to32[c & 15];

      dot(x + i, j, e, o);         dot(x + i, j, f, n);
      dot(x + w - 1 - i, j, e, o); dot(x + w - 1 - i, j, f, n);
    }
  }
}

static uint32_t root(uint32_t v)
{
  uint32_t r = 0;

  for (uint32_t b = 1u << 30; b; b >>= 2)
  {
    if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
    else r >>= 1;
  }

  return r;
}

void uiRing(int16_t cx, int16_t cy, uint8_t r, uint8_t thick, UI_COL color)
{
  if (outside(cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2)) return;

  int32_t hole = (thick >= r) ? -99 : (r - thick) * 16;
  uint16_t c = raw(color);

  for (int16_t j = MAX(cy - r - 1, clip.y0); j < MIN(cy + r + 1, clip.y1); j++)
  {
    int32_t dy = 2 * (j - cy) + 1;

    for (int16_t i = MAX(cx - r - 1, clip.x0); i < MIN(cx + r + 1, clip.x1); i++)
    {
      int32_t dx = 2 * (i - cx) + 1, q = dx * dx + dy * dy;           // (2 x distance)^2

      if (q > 4 * (r + 1) * (r + 1)) continue;

      int32_t d = (hole < 0 && q < 4 * (r - 1) * (r - 1)) ? 0 : root(q << 6);  // 1/16 pixel
      int32_t t = MIN(r * 16 + 8 - d, d - hole + 8);

      if (t > 0) dot(i, j, c, MIN(t, 16) * 2);
    }
  }
}

void uiDisc(int16_t cx, int16_t cy, uint8_t r, UI_COL color) { uiRing(cx, cy, r, 255, color); }

void uiBar(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t permille, UI_COL color)
{
  if (outside(x, y, w, h)) return;
  if (color == C_SUN) color = C_SUNEDGE;  // yellow on white can hardly be seen. In the dark both are the same

  int16_t cut = x + (int32_t) w * MIN(permille, 1000) / 1000;
  uint8_t r = 6;
  const uint8_t * corner = (h >= 12) ? cornerOf(&r) : NULL;

  if (!corner) r = 0;

  for (int16_t j = MAX(y, clip.y0); j < MIN(y + h, clip.y1); j++)
  {
    int16_t row = MIN(j - y, y + h - 1 - j), in = (row < r) ? r : 0;

    span(x + in, MIN(cut, x + w - in), j, raw(color));
    span(MAX(cut, x + in), x + w - in, j, palette[C_PANEL2]);

    for (int16_t i = 0; i < in; i++)
    {
      uint8_t t = to32[corner[row * r + i] >> 4];

      dot(x + i, j, x + i < cut ? raw(color) : palette[C_PANEL2], t);
      dot(x + w - 1 - i, j, x + w - 1 - i < cut ? raw(color) : palette[C_PANEL2], t);
    }
  }
}

void uiCurve(int16_t x, const int16_t * y16, uint16_t n, uint8_t step, uint8_t thick, UI_COL color)
{
  if (n < 2 || outside(x, clip.y0, (n - 1) * step + 1, 1)) return;

  uint16_t c = raw(color);

  for (int16_t i = MAX(x, clip.x0); i < MIN(x + (n - 1) * step + 1, clip.x1); i++)
  {
    uint16_t k = MIN((i - x) / step, n - 2);
    int32_t rise = y16[k + 1] - y16[k], m = rise * 16 / step;              // m: slope in 1/256
    int32_t y = y16[k] + rise * (i - x - k * step) / step;
    int32_t half = thick * root(65536 + m * m) / 32;                        // thick/2 across the line, measured downwards

    for (int16_t j = MAX((y - half) / 16 - 1, clip.y0); j < MIN((y + half) / 16 + 2, clip.y1); j++)
    {
      int32_t t = half + 8 - abs(j * 16 + 8 - y);

      if (t > 0) dot(i, j, c, MIN(t, 16) * 2);
    }
  }
}

void uiBits(int16_t x, int16_t y, uint8_t n, uint8_t s, const uint8_t * rows, UI_COL color)
{
  if (outside(x, y, n * s, n * s)) return;

  for (int16_t j = MAX(y, clip.y0); j < MIN(y + n * s, clip.y1); j++)
  {
    const uint8_t * r = rows + (j - y) / s * ((n + 7) / 8);

    for (uint8_t i = 0; i < n; i++)
      if (r[i / 8] & 0x80 >> i % 8) span(x + i * s, x + (i + 1) * s, j, raw(color));
  }
}

//
// Masks from the flash chip: letters, icons
//

HOT static void maskRow(const uint8_t * m, int16_t from, int16_t to, uint16_t * p, uint16_t c)
{
  uint16_t last = ~c, lut[16];
  uint32_t known = 0;

  for (int32_t i = from; i < to; i++, p++)
  {
    uint32_t b = m[i >> 1], a;

    if (i & 1) a = b & 15;
    else if (b == 0) { i++; p++; continue; }  // two empty ones: most of all pixels
    else a = b >> 4;

    if (a == 0) continue;
    if (a == 15) { *p = c; continue; }

    // most backgrounds are plain: keep the mixed colours
    if (*p != last) { last = *p; known = 0; }
    if (!(known >> a & 1)) { lut[a] = mix(last, c, to32[a]); known |= 1u << a; }
    *p = lut[a];
  }
}

static void mask(uint32_t addr, int16_t w, int16_t h, int16_t x, int16_t y, uint16_t c)
{
  if (w == 0 || outside(x, y, w, h)) return;

  uint8_t buf[512];
  uint16_t stride = (w + 1) / 2;
  int16_t from = MAX(clip.x0 - x, 0), to = MIN(clip.x1 - x, w);
  int16_t j = MAX(clip.y0 - y, 0), end = MIN(clip.y1 - y, h), per = sizeof(buf) / stride;

  while (j < end)
  {
    int16_t rows = MIN(end - j, per);

    uiFlashRead(addr + j * stride, buf, rows * stride);
    for (int16_t k = 0; k < rows; k++, j++) maskRow(buf + k * stride, from, to, at(x + from, y + j), c);
  }

  uiStats.blend += (to - from) * (MIN(clip.y1 - y, h) - MAX(clip.y0 - y, 0));
}

void uiIcon(int16_t x, int16_t y, UI_ICON icon, UI_COL color)
{
  struct { uint32_t addr; uint16_t w, h; } d;

  if (icon < 0 || icon >= I_COUNT || outside(x, y, 200, 136)) return;

  if (uiAssets != UI_ASSETS_OK)
  { // letters for the few icons that have no text
    static const struct { uint8_t icon; char c; } letter[] = {{I_BACK_24, '<'}, {I_LEFT_24, '<'}, {I_RIGHT_24, '>'}, {I_NEXT_24, '>'}, {I_UP_24, '^'}, {I_DOWN_24, 'v'}, {I_HOME_24, 'H'}};

    for (uint8_t i = 0; i < COUNT(letter); i++)
      if (icon / 4 == letter[i].icon / 4) uiText(x + 8, y + 24, 0, UI_LEFT, F_BODY_B, color, (char[2]) {letter[i].c, 0});
    return;
  }

  uiFlashRead(uiIconDir + icon * sizeof(d), &d, sizeof(d));
  mask(UI_BIN_ADDR + d.addr, d.w, d.h, x, y, raw(color));
}

// rows from .. to of a mask that is w x h large. The place is known without a look into the flash chip, so what is outside costs nothing
void uiIconRows(int16_t x, int16_t y, UI_ICON icon, int16_t w, int16_t h, int16_t from, int16_t to, UI_COL color)
{
  uint32_t addr;

  if (uiAssets != UI_ASSETS_OK || icon < 0 || icon >= I_COUNT || outside(x, y + from, w, to - from)) return;

  uiFlashRead(uiIconDir + icon * 8, &addr, sizeof(addr));
  mask(UI_BIN_ADDR + addr + from * ((w + 1) / 2), w, to - from, x, y + from, raw(color));
}

//
// Text
//

typedef struct { uint16_t cp, adv; uint8_t w, h; int8_t x, y; uint32_t data; } GLYPH;

static const uint8_t * nextChar(const uint8_t * s, uint16_t * cp)
{
  uint8_t c = *s++, more = c < 0xC0 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
  uint32_t v = c < 0x80 ? c : c < 0xC0 ? 0xFFFD : c & 0x3F >> more;

  while (more--)
  {
    if ((*s & 0xC0) != 0x80) { v = 0xFFFD; break; }
    v = v << 6 | (*s++ & 0x3F);
  }

  *cp = (v > 0xFFFF) ? 0xFFFD : v;
  return s;
}

static uint8_t builtinScale(UI_FONT f)
{
  static const uint8_t scale[F_COUNT] = {[F_H1] = 2, [F_NUM] = 3, [F_HUGE] = 4, [F_GIANT] = 5};
  return scale[f] ? scale[f] : 1;
}

static const GLYPH * glyph(UI_FONT f, uint16_t cp)
{
  if (cp == 0xA0) cp = ' ';  // a space where no line may break

  static struct { uint32_t key; GLYPH g; } cache[128];
  uint32_t key = (uint32_t) (f + 1) << 16 | cp;
  uint8_t slot = (cp + f * 53) & 127;

  if (cache[slot].key == key && uiAssets == UI_ASSETS_OK) return &cache[slot].g;

  GLYPH * g = &cache[slot].g;

  if (uiAssets != UI_ASSETS_OK)
  {
    // the small font has only ASCII
    if (cp > 126) cp = (cp == 0x2212 || cp == 0x2013 || cp == 0x2014) ? '-' : cp == 0x2026 ? '.' : cp == 0x2019 ? '\'' : cp == 0xB2 ? '2' : cp == 0xB0 ? ' ' : '?';
    if (cp < 32) cp = '?';
    cache[slot].key = 0;
    *g = (GLYPH) {cp, builtinGlyph[cp - 32].adv, builtinGlyph[cp - 32].w, builtinGlyph[cp - 32].h, builtinGlyph[cp - 32].x, builtinGlyph[cp - 32].y, builtinGlyph[cp - 32].off};
    return g;
  }

  const UI_FONTDATA * d = &uiFonts[f];

  if (d->ascii && cp >= 32 && cp < 127)
  {
    uiFlashRead(UI_BIN_ADDR + d->glyphs + (cp - 32) * sizeof(GLYPH), g, sizeof(GLYPH));
  }
  else
  {
    int16_t lo = 0, hi = d->count - 1;

    for (g->cp = 0; lo <= hi && g->cp != cp; )
    {
      int16_t mid = (lo + hi) / 2;

      uiFlashRead(UI_BIN_ADDR + d->glyphs + mid * sizeof(GLYPH), g, sizeof(GLYPH));
      if (g->cp < cp) lo = mid + 1; else hi = mid - 1;
    }

    if (g->cp != cp)  // not in the font: the last one is the box
    {
      uiFlashRead(UI_BIN_ADDR + d->glyphs + (d->count - 1) * sizeof(GLYPH), g, sizeof(GLYPH));
      if (g->cp != 0xFFFD) g->w = 0;
    }
  }

  cache[slot].key = key;
  return g;
}

static int16_t kern(UI_FONT f, uint16_t a, uint16_t b)
{ // in 1/16 pixel
  static struct { uint16_t key; int8_t v; } cache[128];

  if (uiAssets != UI_ASSETS_OK || a < 33 || a > 126 || b < 33 || b > 126) return 0;

  uint16_t face = uiFonts[f].kern == uiFonts[0].kern ? 0 : 0x4000, key = 0x8000 | face | (a - 32) << 7 | b;
  uint8_t slot = (a * 31 + b) & 127;

  if (cache[slot].key != key)
  {
    uiFlashRead(UI_BIN_ADDR + uiFonts[f].kern + (a - 32) * 95 + b - 32, &cache[slot].v, 1);
    cache[slot].key = key;
  }

  return cache[slot].v * 4 * uiFonts[f].size * 16 / 1000;
}

// width of the first len bytes, in 1/16 pixel
static int32_t width16(UI_FONT f, bool tab, const char * text, uint16_t len)
{
  const uint8_t * s = (const uint8_t *) text, * e = s + len;
  int32_t x = 0;
  uint16_t cp, before = 0;

  while (s < e && *s)
  {
    s = nextChar(s, &cp);
    if (cp < 32) continue;
    if (tab && cp >= '0' && cp <= '9' && uiAssets == UI_ASSETS_OK) { x += uiFonts[f].digit; before = 0; continue; }
    x += kern(f, before, cp) + glyph(f, cp)->adv * (uiAssets == UI_ASSETS_OK ? 1 : builtinScale(f));
    before = cp;
  }

  return x;
}

int16_t uiTextWidth(UI_FONT f, const char * text) { return (width16(f, false, text, 0xFFFF) + 15) / 16; }

static void drawGlyph(UI_FONT f, const GLYPH * g, int16_t x, int16_t base, uint16_t c)
{
  if (uiAssets == UI_ASSETS_OK)
  {
    mask(UI_BIN_ADDR + g->data, g->w, g->h, x + g->x, base + g->y, c);
    return;
  }

  static const uint8_t level[4] = {0, 11, 21, 32};
  uint8_t s = builtinScale(f), stride = (g->w + 3) / 4;

  x += g->x * s;
  if (outside(x, base + g->y * s, g->w * s, g->h * s)) return;

  for (int16_t j = MAX(base + g->y * s, clip.y0); j < MIN(base + (g->y + g->h) * s, clip.y1); j++)
    for (int16_t i = 0; i < g->w * s; i++)
    {
      uint8_t v = builtinData[g->data + (j - base - g->y * s) / s * stride + i / s / 4] >> (6 - i / s % 4 * 2) & 3;
      dot(x + i, j, c, level[v]);
    }
}

static void drawText(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT f, uint16_t c, const char * text, uint16_t len)
{
  bool tab = align & UI_TABULAR, dots = false;
  int32_t full = width16(f, tab, text, len), pen = x * 16;

  if (w > 0 && full > w * 16 + 8)
  { // cut it
    int32_t room = w * 16 - glyph(f, 0x2026)->adv * (uiAssets == UI_ASSETS_OK ? 1 : builtinScale(f));

    while (len && (full = width16(f, tab, text, len)) > room)
    {
      len--;
      while (len && (text[len] & 0xC0) == 0x80) len--;
    }
    dots = true;
  }
  else if ((align & 3) == UI_CENTER) pen += (w * 16 - full) / 2;
  else if ((align & 3) == UI_RIGHT) pen += w * 16 - full;

  const uint8_t * s = (const uint8_t *) text, * e = s + len;
  uint16_t cp, before = 0;

  while (s < e)
  {
    s = nextChar(s, &cp);
    if (cp < 32) continue;

    const GLYPH * g = glyph(f, cp);

    if (tab && cp >= '0' && cp <= '9' && uiAssets == UI_ASSETS_OK)
    {
      drawGlyph(f, g, (pen + (uiFonts[f].digit - g->adv) / 2 + 8) >> 4, base, c);
      pen += uiFonts[f].digit;
      before = 0;
      continue;
    }

    pen += kern(f, before, cp);
    g = glyph(f, cp);
    drawGlyph(f, g, (pen + 8) >> 4, base, c);
    pen += g->adv * (uiAssets == UI_ASSETS_OK ? 1 : builtinScale(f));
    before = cp;
  }

  if (dots) drawGlyph(f, glyph(f, 0x2026), (pen + 8) >> 4, base, c);
  #ifdef UI_TEST
    extern void uiSeenCut(const char * text);
    if (dots) uiSeenCut(text);
  #endif
}

static uint8_t fontSize(UI_FONT f)
{
  static const uint8_t size[F_COUNT] = {20, 20, 22, 22, 24, 24, 27, 28, 34, 42, 62, 88, 104};
  return size[f];
}

#ifdef UI_TEST
void uiSeenText(int16_t x, int16_t y, int16_t w, int16_t h, const char * text);  // in test/tools.c
void uiSeenButton(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, uint8_t kind);
void uiSeenPicture(int16_t x, int16_t y, int16_t w, int16_t h);

static void seen(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT f, const char * text)
{
  if (mode != LIST) return;

  int16_t is = uiTextWidth(f, text), size = fontSize(f);

  if (w > 0 && is > w) is = w;
  if (w > 0 && (align & 3) == UI_CENTER) x += (w - is) / 2;
  if (w > 0 && (align & 3) == UI_RIGHT) x += w - is;
  uiSeenText(x, base - size * 3 / 4, is, size, text);
}
#else
  #define seen(...) ((void) 0)
#endif

void uiText(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT f, UI_COL color, const char * text)
{
  uint8_t size = fontSize(f) + 4;

  seen(x, base, w, align, f, text);

  // not in this part: skip it before any letter is looked up
  if (outside(clip.x0, base - size, 1, size + size / 3) || (w > 0 && (x >= clip.x1 || x + w <= clip.x0))) return;

  drawText(x, base, w, align, f, raw(color), text, strlen(text));
}

void uiTextF(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT f, UI_COL color, const char * format, ...)
{
  char s[100];
  va_list a;

  va_start(a, format);
  vsnprintf(s, sizeof(s), format, a);
  va_end(a);

  uiText(x, base, w, align, f, color, s);
}

uint8_t uiTextBox(int16_t x, int16_t base, int16_t w, uint8_t step, uint8_t maxLines, UI_ALIGN align, UI_FONT f, UI_COL color, const char * text)
{
  uint8_t line = 0;

  if (base > -500) seen(x, base, w, align, f, text);

  while (*text && line < maxLines)
  {
    uint16_t len = 0, fit = 0;

    for (;; )
    {
      while (text[len] && text[len] != ' ' && text[len] != '\n') len++;
      if (fit && width16(f, false, text, len) > w * 16 + 8) break;
      fit = len;
      if (text[len] != ' ') break;
      len++;
    }

    bool last = (line == maxLines - 1);

    if (!outside(clip.x0, base - 100, 1, 130)) drawText(x, base, w, align, f, raw(color), text, last ? strcspn(text, "\n") : fit);

    text += fit;
    while (*text == ' ') text++;
    if (*text == '\n') text++;
    base += step;
    line++;
  }

  return line;
}

//
// Buttons
//

void uiTouch(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h)
{
  #ifdef UI_TEST
    if (mode == LIST) { uiSeenButton(id, x, y, w, h, UI_PLAIN); return; }
  #endif
  if (mode == DRAW || id == UI_NONE) return;

  if (mode == HIT ? (query.x >= x && query.x < x + w && query.y >= y && query.y < y + h) : id == query.id)
  {
    query.id = id;
    query.rx = x; query.ry = y; query.rw = w; query.rh = h;
  }
}

bool uiPressed(uint8_t id) { return id != UI_NONE && id == lookId; }

static void look(uint8_t id, UI_KIND kind, UI_COL * fill, UI_COL * edge, UI_COL * text)
{
  static const uint8_t style[6][4] = {  // normal, pressed, border, text
    {C_PANEL, C_PANEL2, C_EDGE, C_TEXT}, {C_PANEL2, C_EDGE, C_EDGE, C_TEXT}, {C_SUN, C_SUN, C_SUNEDGE, C_INK},
    {C_RED, C_RED, C_RED, C_WHITE}, {C_TEXT, C_DIM, C_TEXT, C_BG}, {C_BG, C_PANEL, C_BG, C_TEXT}};
  if ((kind & UI_OFF) && (kind & UI_STYLE) == UI_SUN) kind = UI_PANEL | UI_OFF;  // pale yellow would look like mud

  const uint8_t * s = style[kind & UI_STYLE];
  bool down = uiPressed(id);

  *fill = s[down ? 1 : 0];
  *edge = s[2];
  *text = s[3];

  if (down && ((kind & UI_STYLE) == UI_SUN || (kind & UI_STYLE) == UI_REDBUTTON)) *fill = *edge = uiMix(*fill, C_INK, 7);
  if (down && (kind & UI_STYLE) <= UI_PANEL2) *edge = C_TEXT;  // the two fills are nearly the same, and the finger covers most of it
  if (down && (kind & UI_STYLE) == UI_PLAIN) *edge = *fill;
  if (kind & UI_OFF) { *fill = uiMix(C_BG, *fill, 11); *edge = uiMix(C_BG, *edge, 11); *text = uiMix(C_BG, *text, 15); }
}

UI_COL uiCardColor(uint8_t id, UI_KIND kind) { UI_COL f, e, t; look(id, kind, &f, &e, &t); return f; }

static void area(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_KIND kind)
{
  #ifdef UI_TEST
    if (mode == LIST) { uiSeenButton(id, x, y, w, h, kind); return; }
  #endif
  if (mode == DRAW || (kind & UI_OFF)) return;

  // the gaps between buttons belong to them: 3 pixels more on each side
  uint8_t before = query.id;
  int16_t bx = query.rx;

  uiTouch(id, x - 3, y - 3, w + 6, h + 6);
  if (query.id != before || query.rx != bx) query.kind = kind;
}

void uiCard(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_KIND kind)
{
  area(id, x, y, w, h, kind);
  if (outside(x, y, w, h)) return;

  UI_COL fill, edge, text;

  look(id, kind, &fill, &edge, &text);
  uiBox(x, y, w, h, (kind & UI_KEY) ? 8 : 14, fill, edge);
}

void uiButton(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_KIND kind, UI_ICON icon, UI_FONT f, const char * label)
{
  area(id, x, y, w, h, kind);
  if (label) seen(x, y + h / 2, w, UI_CENTER, f, label);
  if (outside(x, y, w, h)) return;

  UI_COL fill, edge, text;

  look(id, kind, &fill, &edge, &text);
  if ((kind & UI_STYLE) != UI_PLAIN || uiPressed(id)) uiBox(x, y, w, h, (kind & UI_KEY) ? 8 : 12, fill, edge);

  static const uint8_t sizes[4] = {24, 28, 32, 38};
  uint8_t is = icon == I_NONE ? 0 : icon < I_WARN_56 ? sizes[icon & 3] : 56, size = fontSize(f), step = (size * 9 + 4) / 8;
  int16_t gap = (icon != I_NONE && label) ? (is > 30 && !(kind & UI_COLUMN) ? 16 : 10) : 0, room = w - (kind & UI_COLUMN ? 8 : 12);

  if (kind & UI_COLUMN)
  {
    // only count the lines first: at y -999 nothing is drawn
    uint8_t lines = label ? uiTextBox(x + 4, -999, room, step, 2, UI_CENTER, f, text, label) : 0;
    int16_t top = y + (h - is - gap - lines * step) / 2;

    uiIcon(x + (w - is) / 2, top, icon, text);
    if (label) uiTextBox(x + 4, top + is + gap + (step + size * 4 / 5) / 2, room, step, 2, UI_CENTER, f, text, label);
  }
  else
  {
    if (label && f == F_BIG_B && uiTextWidth(f, label) > w - 28 - is - gap) { f = F_BODY_B; size = fontSize(f); }

    int16_t tw = label ? MIN(uiTextWidth(f, label), room - is - gap) : 0, left = x + (w - is - gap - tw) / 2;

    uiIcon(left, y + (h - is) / 2, icon, text);
    if (label) uiText(left + is + gap, y + h / 2 + (size * 9 + 12) / 25, tw + 1, UI_LEFT, f, text, label);  // capitals in the middle
  }
}

#define HEAD_H 56

void uiHeadTitle(uint8_t backId, const char * title, int16_t right)
{
  if (backId != UI_NONE)
  {
    uiTouch(backId, 0, 0, 72, HEAD_H);
    if (!outside(0, 0, 60, HEAD_H))
    {
      if (uiPressed(backId)) uiBox(4, 4, 52, 48, 12, C_PANEL2, C_PANEL2);
      uiIcon(14, 12, I_BACK_32, C_TEXT);
    }
  }

  int16_t x = (backId != UI_NONE) ? 60 : 18;

  uiText(x, 39, right - x, UI_LEFT, F_TITLE, C_TEXT, title);
}

void uiHead(uint8_t backId, const char * title, bool status)
{
  int16_t right = LCD_WIDTH - 18;
  UI_HEADSTATE h = uiHeadState();

  if (status && backId != UI_NONE && h.save)
  { // only pages with a way back: a wizard has other things to do
    UI_KIND off = (h.save == UI_SAVE_PALE) ? UI_OFF : 0;

    uiButton(UI_ID_UNDO, 304, 4, 76, 48, UI_PANEL | off, I_NONE, F_BODY_B, "Undo");
    uiButton(UI_ID_SAVE, 388, 4, 76, 48, UI_SUN | off, I_NONE, F_BODY_B, "Save");
    right = 298;
  }
  else if (status)
  {
    if (h.clock >= 0)
    {
      char t[8];

      snprintf(t, sizeof(t), "%02d:%02d", h.clock / 60 % 24, h.clock % 60);
      right -= uiTextWidth(F_BODY, "00:00");  // the same place at every time
      uiText(right, 37, LCD_WIDTH - 18 - right, UI_RIGHT | UI_TABULAR, F_BODY, C_DIM, t);
      right -= 10;
    }
    if (h.wifi == UI_WIFI_LOST)
    {
      right -= 24;
      uiTouch(UI_ID_WIFI, right - 20, 0, 64, HEAD_H - 2);
      if (uiPressed(UI_ID_WIFI)) uiBox(right - 14, 4, 52, 48, 12, C_PANEL2, C_PANEL2);
      uiIcon(right, 16, I_WIFI_OFF_24, C_HOT);
      right -= 24;
    }
    else if (h.wifi == UI_WIFI_GOOD)
    {
      right -= 24;
      uiIcon(right, 16, I_WIFI_24, C_DIM);
      right -= 10;
    }
  }

  uiHeadTitle(backId, title, right);
}

//
// Pictures of prints
//

static bool picHead(uint8_t slot, UI_PICHEAD * h, uint8_t size)
{
  if (slot >= UI_PIC_COUNT) return false;

  uiFlashRead(UI_PIC_ADDR + slot * UI_PIC_SIZE, h, size);  // 16 bytes are enough for the size
  return h->magic == UI_PIC_MAGIC && h->w && h->h;
}

bool uiPicSize(uint8_t slot, int16_t * w, int16_t * h)
{
  UI_PICHEAD p;
  bool good = picHead(slot, &p, 16);

  *w = good ? p.w : 0; *h = good ? p.h : 0;
  return good;
}

static int16_t picLine(int16_t h, uint16_t done) { return h - (int32_t) h * MIN(done, 1000) / 1000; }

int16_t uiPicLine(uint8_t slot, int16_t y, uint16_t done)
{
  UI_PICHEAD h;

  return picHead(slot, &h, 16) ? y + picLine(h.h, done) : y;
}

HOT static void picRow(uint16_t * p, const uint8_t * m, int32_t i, int32_t end, const uint16_t * color, const uint8_t * alpha)
{
  for (; i < end; i++, p++)
  {
    uint32_t c = (i & 1) ? m[i >> 1] & 15 : m[i >> 1] >> 4;

    if (c) *p = alpha[c] == 32 ? color[c] : mix(*p, color[c], alpha[c]);  // the edge lies over the page, or over the bed below it
  }
}

void uiPic(uint8_t slot, int16_t x, int16_t y, uint16_t done)
{
  UI_PICHEAD h;

  #ifdef UI_TEST
    if (mode == LIST && picHead(slot, &h, 16)) uiSeenPicture(x, y, h.w, h.h);
  #endif
  if (clip.x0 >= clip.x1 || outside(x, y, 255, 255) || !picHead(slot, &h, sizeof(h)) || outside(x, y, h.w, h.h)) return;

  uint16_t color[2][16];
  uint8_t alpha[16], buf[256];
  int16_t from = MAX(clip.x0 - x, 0), to = MIN(clip.x1 - x, h.w), stride = (h.w + 1) / 2, line = picLine(h.h, done);
  int16_t j = MAX(clip.y0 - y, 0), end = MIN(clip.y1 - y, h.h);

  for (int c = 1; c < 16; c++)
  {
    alpha[c] = (h.alpha[c - 1] >> 3) + (h.alpha[c - 1] >> 7);  // 0..32
    color[0][c] = h.color[c - 1];
    color[1][c] = mix(h.color[c - 1], palette[C_GHOST], 28);
  }

  uiStats.blend += (to - from) * (end - j) / 2;  // a table look-up is about half the work of mixing

  for (; j < end; )
  { // as many rows at once as fit: every read costs a few microseconds more than its bytes
    int16_t rows = MIN(end - j, (int16_t) sizeof(buf) / stride);

    uiFlashRead(UI_PIC_ADDR + slot * UI_PIC_SIZE + sizeof(h) + (uint32_t) j * stride, buf, rows * stride);
    for (int16_t k = 0; k < rows; k++, j++) picRow(at(x + from, y + j), buf + k * stride, from, to, color[j < line], alpha);
  }
}

//
// What has to be painted
//

static struct { char text[64]; UI_ICON icon; UI_COL color; uint32_t until; } notice;

void uiDirty(int16_t x, int16_t y, int16_t w, int16_t h)
{
  int16_t x1 = MIN(x + w, LCD_WIDTH), y1 = MIN(y + h, LCD_HEIGHT);

  x = MAX(x, 0); y = MAX(y, 0);
  if (x >= x1 || y >= y1) return;

  uint8_t i = 0;

  // take in what touches it. With a full list everything goes into the last one
  while (i < dirtyCount)
  {
    bool touches = x <= dirty[i].x1 && x1 >= dirty[i].x0 && y <= dirty[i].y1 && y1 >= dirty[i].y0;

    if (touches || dirtyCount == DIRTY_COUNT)
    {
      x = MIN(x, dirty[i].x0); y = MIN(y, dirty[i].y0); x1 = MAX(x1, dirty[i].x1); y1 = MAX(y1, dirty[i].y1);
      dirty[i] = dirty[--dirtyCount];
      i = 0;
    }
    else i++;
  }

  dirty[dirtyCount].x0 = x; dirty[dirtyCount].y0 = y; dirty[dirtyCount].x1 = x1; dirty[dirtyCount++].y1 = y1;
}

void uiDirtyAll(void) { uiDirty(0, 0, LCD_WIDTH, LCD_HEIGHT); }

static bool ask(uint8_t id, int16_t x, int16_t y)
{ // the paint function answers: nothing is inside of an empty clip area
  if (!curPage) return false;

  query.id = id; query.x = x; query.y = y; query.rx = -1000; query.kind = 0;
  clip.x0 = clip.x1 = clip.y0 = clip.y1 = 0;
  mode = (id == UI_NONE) ? HIT : FIND;
  curPage->paint();
  mode = DRAW;

  return query.rx != -1000;
}

#ifdef UI_TEST
void uiSeenAll(void)
{ // tells the tests every text and every button of the page
  if (!curPage) return;

  clip.x0 = clip.x1 = clip.y0 = clip.y1 = 0;
  mode = LIST;
  curPage->paint();
  mode = DRAW;
}

const char * uiNoticeText(void) { return notice.text; }
bool uiSeenMode(void) { return mode == LIST; }  // for the pictures of ui_art.c
#endif

void uiDirtyId(uint8_t id) { if (ask(id, 0, 0)) uiDirty(query.rx, query.ry, query.rw, query.rh); }

void uiFlush(void)
{
  while (dirtyCount && curPage)
  {
    int16_t x0 = dirty[0].x0, y0 = dirty[0].y0, x1 = dirty[0].x1, y1 = dirty[0].y1, rows = BAND_PIXELS / (x1 - x0);

    dirty[0] = dirty[--dirtyCount];
    LCD_SetWindow(x0, y0, x1 - 1, y1 - 1);  // one window for all strips
    uiStats.windows++;

    for (int16_t y = y0; y < y1; y += rows)
    {
      clip.x0 = x0; clip.x1 = x1; clip.y0 = y; clip.y1 = MIN(y + rows, y1);
      uiFill(x0, y, x1 - x0, clip.y1 - y, C_BG);
      curPage->paint();
      uiStats.paints++;

      if (notice.text[0] && y < HEAD_H)
      {
        UI_FONT f = uiTextWidth(F_BIG_B, notice.text) <= LCD_WIDTH - 78 ? F_BIG_B : F_SMALL_B;

        uiFill(0, 0, LCD_WIDTH, HEAD_H, C_BG);
        uiBox(6, 4, LCD_WIDTH - 12, 48, 12, C_PANEL2, C_PANEL2);
        uiIcon(20, 14, notice.icon, notice.color);
        uiText(60, f == F_BIG_B ? 37 : 35, LCD_WIDTH - 78, UI_LEFT, f, C_TEXT, notice.text);
      }

      const uint16_t * p = band, * e = band + (clip.y1 - y) * (x1 - x0);

      uiStats.pixels += e - p;
      for (; e - p >= 4; p += 4) { LCD_WR_16BITS_DATA(p[0]); LCD_WR_16BITS_DATA(p[1]); LCD_WR_16BITS_DATA(p[2]); LCD_WR_16BITS_DATA(p[3]); }
      for (; p < e; p++) LCD_WR_16BITS_DATA(*p);
    }
  }
}

// for the start, when no page runs yet
void uiPaintOnce(void (* paint)(void), int16_t y, int16_t h)
{
  const UI_PAGE page = {paint, NULL, NULL}, * before = curPage;

  if (!palette[C_TEXT]) uiSetTheme(false);
  curPage = &page;
  dirtyCount = 0;
  uiDirty(0, y, LCD_WIDTH, h);
  uiFlush();
  curPage = before;
}

void uiNotice(UI_ICON icon, UI_COL color, const char * text)
{
  if (uiShows(PAGE_PROBLEM)) return;  // nothing covers the words of a fault

  strncpy_no_pad(notice.text, text, sizeof(notice.text));
  notice.icon = icon; notice.color = color; notice.until = OS_GetTimeMs() + 4000;
  LCD_WAKE();
  uiDirty(0, 0, LCD_WIDTH, HEAD_H);
}

//
// Touch
//

static void setLook(uint8_t id)
{
  if (id == lookId) return;

  uint8_t old = lookId;

  lookId = id;
  uiDirtyId(old);
  uiDirtyId(id);
}

static void give(uint8_t id, UI_EVENT event)
{
  if (id >= UI_ID_HEAD) uiHeadTap(id);  // the buttons of the header are the same on every page
  else curPage->tap(id, event);
}

int16_t uiTouchX, uiTouchY;

static void poll(void)
{
  static enum { UP, DOWN, LIFTING } state = UP;
  static uint32_t since, sample, repeat;
  static UI_KIND kind;
  static int16_t hx, hy, hw, hh;
  static bool inside;
  uint32_t now = OS_GetTimeMs();

  if (notice.text[0] && (int32_t) (now - notice.until) >= 0) { notice.text[0] = '\0'; uiDirty(0, 0, LCD_WIDTH, HEAD_H); }

  if (TS_IsPressed())
  {
    uint16_t x, y;

    if (state == LIFTING) state = DOWN;
    if (state == DOWN && now - sample < 20) return;

    TS_GetCoordinates(&x, &y);
    sample = now;

    if (state == UP)
    {
      state = DOWN; since = now; repeat = now + 500; inside = true;
      uiTouchX = x; uiTouchY = y;
      heldId = UI_NONE;

      if (ask(UI_NONE, x, y))
      {
        heldId = query.id; kind = query.kind; hx = query.rx; hy = query.ry; hw = query.rw; hh = query.rh;
        BUZZER_PLAY(SOUND_KEYPRESS);
        setLook(heldId);
      }
    }
    else if (heldId != UI_NONE)
    { // the converter gives nonsense now and then: only two readings in a row count
      static bool wasIn = true;
      bool in = (int16_t) x > hx - SLIDE_OFF && (int16_t) x < hx + hw + SLIDE_OFF && (int16_t) y > hy - SLIDE_OFF && (int16_t) y < hy + hh + SLIDE_OFF;

      if (in == wasIn) inside = in;
      wasIn = in;
      setLook(inside ? heldId : UI_NONE);

      if (inside && (kind & UI_REPEAT) && (int32_t) (now - repeat) >= 0) { repeat = now + 120; give(heldId, UI_REPEATED); }
    }
  }
  else if (state == DOWN)
  {
    state = LIFTING; sample = now;
  }
  else if (state == LIFTING && now - sample >= RELEASE_MS && now - since >= SHOW_PRESS_MS)
  {
    uint8_t id = heldId;
    bool blocked = LCD_IsBlocked();

    state = UP; heldId = UI_NONE;
    setLook(UI_NONE);
    if (id != UI_NONE && inside && !blocked && (int32_t) (now - repeat) < 0) give(id, UI_TAP);
    else if (id != UI_NONE && inside && !blocked && !(kind & UI_REPEAT)) give(id, UI_TAP);
  }
}

// one round of a page while somebody waits in a loop of his own, without a menu: Stop. It stays curPage between the rounds. NULL: over
void uiRound(const UI_PAGE * page)
{
  static const UI_PAGE * now = NULL, * below;

  if (page != now)
  {
    if (page) below = curPage; else curPage = below;
    now = page;
    heldId = lookId = UI_NONE;
    dirtyCount = 0;
    if (curPage) uiDirtyAll();
  }
  if (!page) return;

  if (page->tick) page->tick();
  curPage = page;
  uiFlush();
  poll();
}

bool uiMayWait(void) { return behind == 0; }
void uiBehind(bool begin) { behind += begin ? 1 : -1; }

void uiRun(const UI_PAGE * page)
{
  FP_MENU me = infoMenu.menu[infoMenu.cur];
  uint8_t depth = infoMenu.cur, wasBehind = behind;
  const UI_PAGE * below = curPage;  // set when a question or an editor stands over a page
  UI_HEADSTATE head = uiHeadState();

  curPage = page;
  behind = 0;
  heldId = lookId = UI_NONE;
  dirtyCount = 0;
  if (!palette[C_TEXT]) uiSetTheme(false);
  uiDirtyAll();

  while (infoMenu.cur == depth && infoMenu.menu[depth] == me)
  {
    UI_HEADSTATE now = uiHeadState();

    curPage = page;

    if (memcmp(&now, &head, sizeof(now))) { head = now; uiDirty(0, 0, LCD_WIDTH, HEAD_H); }

    behind++;
    if (page->tick) page->tick();
    uiPageCheck();
    behind--;
    if (infoMenu.cur != depth || infoMenu.menu[depth] != me) break;  // tick() has closed the page: its values may be gone, do not paint it again
    uiFlush();
    behind++;
    loopProcess();
    behind--;
    if (infoMenu.cur != depth || infoMenu.menu[depth] != me) break;  // the finger that goes up now has pressed on a page that is gone
    curPage = page;
    poll();
  }

  curPage = below;
  behind = wasBehind;
  heldId = lookId = UI_NONE;
  if (below) uiDirtyAll();
}
