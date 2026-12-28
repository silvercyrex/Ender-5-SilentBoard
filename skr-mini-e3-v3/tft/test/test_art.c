// The pictures of ui.bin: each one stays in its place, looks the same when it is painted in parts, and fills from below. Package "art"
#include "tools.h"

static UI_ART now;
static uint16_t done = 1000;
static int16_t atX, atY;
static uint16_t first[LCD_HEIGHT][LCD_WIDTH];

static void one(void) { uiArtPart(atX, atY, now, done, C_FILAMENT); }
static void (* paintNow)(void) = one;
static void paint(void) { paintNow(); }
static void tap(uint8_t id, UI_EVENT e) { }
static void tick(void) { }
static void page(void) { static const UI_PAGE p = {paint, tap, tick}; uiRun(&p); }
static void openIt(void) { OPEN_MENU(page); }
static void begin(void) { boot(); direct(openIt); simRun(300); }
static void keep(void) { for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) first[y][x] = simPixel(x, y); }
static int differ(void) { int n = 0; for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) n += first[y][x] != simPixel(x, y); return n; }

static void drawOnce(void) { uiDirtyAll(); simRun(60); }
static void drawParts(void)
{
  for (int y = 0; y < LCD_HEIGHT; ) { int h = MIN(1 + rand() % 40, LCD_HEIGHT - y), x = rand() % LCD_WIDTH; uiDirty(0, y, x, h); simRun(15); uiDirty(x, y, LCD_WIDTH - x, h); simRun(15); y += h; }
  simRun(60);
}

static void testEach(void)
{
  begin(); srand(1);
  for (int light = 0; light < 2; light++)
  {
    uiSetTheme(light);
    for (int a = 0; a < ART_COUNT; a++)
    {
      int16_t w, h;
      now = a; uiArtSize(a, &w, &h); atX = 100; atY = 40; done = 1000;
      drawOnce(); keep();
      uint16_t back = first[0][0]; int in = 0, out = 0;
      for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++)
        if (first[y][x] != back) { if (x >= atX && x < atX + w && y >= atY && y < atY + h) in++; else out++; }
      if (out || in < 200) { fails++; printf("FAIL picture %d: %d pixels, %d outside of its place\n", a, in, out); }
      for (done = 0; done <= 1000; done += 250)
      {
        drawOnce(); keep(); drawParts();
        if (differ()) { fails++; printf("FAIL picture %d, done %d: parts look different, %d pixels\n", a, done, differ()); }
      }
    }
  }
}

static void testFill(void)
{ // above the line as if nothing was done, below it as if all was done
  static uint16_t pale[LCD_HEIGHT][LCD_WIDTH], full[LCD_HEIGHT][LCD_WIDTH];
  begin(); now = ART_MODEL; atX = 50; atY = 60;
  done = 0; drawOnce(); keep(); memcpy(pale, first, sizeof(pale));
  done = 1000; drawOnce(); keep(); memcpy(full, first, sizeof(full));
  for (done = 0; done <= 1000; done += 37)
  {
    int wrong = 0, line = uiArtLine(now, atY, done);
    drawOnce();
    for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) wrong += simPixel(x, y) != (y < line ? pale : full)[y][x];
    CHECK(wrong == 0);
  }
}

static int show;
static void gallery(void)
{ // the pictures as the pages show them
  static const UI_ART sheet[] = {
    ART_PRINTER, ART_SPOOL_BIG, ART_FIL_WARM, ART_FIL_OUT, ART_FIL_IN, ART_FIL_COLOUR, ART_MARK, ART_PUSH, ART_HEIGHT_READY, ART_HEIGHT_HOME,
    ART_HEIGHT_CHECK, ART_HEIGHT_PAPER, ART_SHAKE_X, ART_SHAKE_Y, ART_STICK, ART_SEND};
  static const UI_COL knob[4] = {C_HOT, C_ICE, C_ICE, C_HOT};
  if (show < 8) { uiArt(16, 78, sheet[show * 2]); uiArt(250, 78, sheet[show * 2 + 1]); }
  if (show == 8) { uiArtMeasuring(16, 56, 12, 100); uiArtMeasuring(250, 56, 61, 100); }
  if (show == 9)
  {
    uiArt(168, 60, ART_BED_TOP);
    for (int i = 0; i < 4; i++) uiIcon(168 + (i & 1 ? 102 : 8), 60 + (i & 2 ? 122 : 8), I_KNOB, knob[i]);
    uiArtPart(20, 80, ART_MODEL, 620, C_FILAMENT); uiDisc(400, 120, 36, C_TEXT); uiIcon(383, 99, I_PAUSE_BARS, C_BG);
    uiArtPart(340, 200, ART_SPOOL, 1000, UI_RGB(255, 154, 61)); uiArtPart(410, 200, ART_SPOOL_S, 1000, UI_RGB(74, 134, 224));
  }
  if (show == 10) { uiArt(260, 42, ART_SWITCH); uiBox(16, 56, 232, 218, 14, C_SUN, C_SUNEDGE); uiIcon(52, 244, I_SHADOW_160, UI_MIX(C_SUN, C_INK, 6)); uiArt(67, 112, ART_MODEL); }
  if (show == 12)
  { // colours that are nearly the page itself
    uiArtPart(16, 78, ART_FIL_IN, 1000, UI_RGB(244, 248, 245)); uiArtPart(200, 78, ART_FIL_IN, 1000, UI_RGB(48, 54, 58));
    uiArtPart(410, 78, ART_SPOOL, 1000, UI_RGB(244, 248, 245)); uiArtPart(410, 150, ART_SPOOL, 1000, UI_RGB(48, 54, 58));
  }
  if (show == 11)
  {
    for (int i = 0; i < 3; i++) uiArt(16 + 153 * i, 58, ART_FIRST_FAR + i);
    uiArt(16, 180, ART_MESSAGE); uiArt(150, 180, ART_PROBLEM); uiArt(290, 200, ART_FOLDER); uiArtPart(390, 200, ART_MODEL_S, 0, C_FILAMENT);
  }
}

static void testLook(void)
{
  begin(); paintNow = gallery;
  for (int light = 0; light < 2; light++)
    for (show = 0; show < 13; show++) { char name[40]; uiSetTheme(light); drawOnce(); sprintf(name, "art-%s-%d", light ? "light" : "dark", show); simPicture(name); }
}

static void testNoFile(void) { simAssets = simCard = simStick = false; simRun(SEC(8)); CLOSE_MENU(); simRun(300); direct(openIt); drawOnce(); CHECK(simPixel(50, 100) == simPixel(5, 5)); }  // nothing to draw, nothing breaks

const TEST tests[] = {{"each", testEach}, {"fill", testFill}, {"look", testLook}, {"without-file", testNoFile}, {0}};
