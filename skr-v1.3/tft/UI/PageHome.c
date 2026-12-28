// The start of the screen and the two pages of every day: HOME and MORE. See design/parts/5.md
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "ui_store.h"
#include "includes.h"
#include "PiLink.h"
#include "Pictures.h"
#include "PrintGuard.h"
#include "WiFiLink.h"

static void openWifi(void) { uiOpen(wifiInfo->state == WIFI_CONNECTED ? PAGE_ONLINE : PAGE_NETS); }

//
// ASSETS: the pictures are missing. Everything here must work with the font inside the program
//

static void assetsPaint(void)
{
  bool old = (uiAssets == UI_ASSETS_OLD);

  uiBox(18, 26, 6, 40, 0, C_SUN, C_SUN);
  uiText(38, 58, 426, UI_LEFT, F_H2, C_TEXT, "One thing is missing");
  uiTextBox(18, 106, 446, 30, 4, UI_LEFT, F_BIG, C_DIM, old ?
            "The pictures do not fit this program. Put in the SD card of the screen, then switch the printer off and on." :
            "The pictures of this screen are not there. Put in the SD card of the screen, then switch the printer off and on.");
  uiButton(1, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, "Continue");
}

static void assetsTap(uint8_t id, UI_EVENT event) { CLOSE_MENU(); }

void page_ASSETS(void)
{
  static const UI_PAGE p = {assetsPaint, assetsTap, NULL};

  if (uiMayOpen(PAGE_ASSETS)) uiRun(&p);
}

//
// CONNECT: until the printer answers
//

static uint32_t connectSince;
static uint8_t dots;

static bool connectLate(void) { return OS_GetTimeMs() - connectSince >= 20000; }

static void connectPaint(void)
{
  uiHead(UI_NONE, "Starting", true);

  if (!connectLate())
  {
    uiText(16, 144, 448, UI_CENTER, F_H1, C_TEXT, "Ender 5");
    uiText(16, 186, 448, UI_CENTER, F_BIG, C_DIM, "Talking to the printer");
    for (uint8_t i = 0; i < 3; i++) uiDisc(212 + i * 28, 222, 6, i == dots ? C_SUN : C_PANEL2);
    return;
  }

  uiText(16, 100, 448, UI_LEFT, F_H2, C_TEXT, "The printer does not answer");
  uiTextBox(16, 146, 448, 30, 3, UI_LEFT, F_BIG, C_DIM, "Is its cable plugged into the screen? Then switch the printer off and on.");
  uiButton(1, 16, 240, 180, 64, UI_PANEL, I_NONE, F_BIG_B, "For the helper");
  uiButton(2, 212, 240, 252, 64, UI_SUN, I_REDO_28, F_BIG_B, "Try again");
}

static void connectTap(uint8_t id, UI_EVENT event)
{
  if (id == 1)
  { // the pages that work without a printer
    static const char * const items[] = {"Screen", "Terminal", "About"};
    static const uint8_t page[] = {PAGE_SCREEN, PAGE_TERMINAL, PAGE_ABOUT};
    int8_t i = uiSheet("For the helper", items, 3, -1);

    if (i >= 0) uiOpen(page[i]);
    return;
  }

  Serial_DeInit(PORT_1);  // the port may hang after a loose cable
  Serial_Init(PORT_1);
  connectSince = OS_GetTimeMs();
  uiDirtyAll();
}

static void connectTick(void)
{
  if (infoHost.connected) { CLOSE_MENU(); return; }

  dots = (OS_GetTimeMs() - connectSince) / 500 % 3;
  UI_WATCH(connectLate(), 0, 56, LCD_WIDTH, LCD_HEIGHT - 56);
  if (!connectLate()) UI_WATCH(dots, 204, 214, 72, 16);
}

void page_CONNECT(void)
{
  static const UI_PAGE p = {connectPaint, connectTap, connectTick};

  if (!uiMayOpen(PAGE_CONNECT)) return;

  connectSince = OS_GetTimeMs();
  uiRun(&p);
}

//
// Unsaved changes: the question comes when the helper is done, 3.6
//

static void askUnsaved(void)
{
  static bool asked = false;

  if (!uiUnsaved) asked = false;
  if (!uiUnsaved || asked || uiSaveState() == UI_SAVE_RUNS || !infoHost.connected || isPrinting() || uiJobRuns()) return;

  asked = true;
  uiAskLater(&uiAskChanges, uiUndo, uiSave);
}

//
// HOME
//

enum { HOME_PRINT = 1, HOME_FILAMENT, HOME_MORE };

static uint32_t lastJob = 0;  // the print that ran last: its picture is not offered again

static struct { int16_t nozzle, bed; uint8_t heat, fresh, works, unread, newFiles, slot; int8_t kind; } home;  // what the page shows

enum { HEAT_COOL, HEAT_HOT, HEAT_STARTS, HEAT_UNKNOWN };

static void homeRead(void)
{
  uint32_t want = 0;

  home.fresh = printGuardTempIsFresh();
  home.nozzle = heatGetCurrentTemp(NOZZLE0);
  home.bed = heatGetCurrentTemp(BED);
  home.heat = !home.fresh ? HEAT_UNKNOWN : uiSafeToTouch() ? HEAT_COOL : (home.nozzle >= 50 || home.bed >= 40) ? HEAT_HOT : HEAT_STARTS;
  home.works = printGuardPrinterWorks() || uiJobRuns() || infoHost.status != HOST_STATUS_IDLE;
  home.unread = uiUnread();
  home.kind = uiPrefs.kindIn;
  home.newFiles = 0;
  home.slot = UI_PIC_COUNT;

  if (piFilesReady && piFilesTotal > 0)
  { // the newest one that did not just come off the bed
    uint8_t n = MIN(piFilesTotal, 4);

    while (home.newFiles < n && piFiles[home.newFiles].id != uiPrefs.lastFile) home.newFiles++;
    for (uint8_t i = 0; i < n && want == 0; i++)
      if (piFiles[i].id != lastJob) want = piFiles[i].id;
  }

  if (want)
  {
    uint8_t slot;

    picWantPi(want, 'L');
    if (picState(want, 'L', &slot) == PIC_READY) home.slot = slot;
  }
}

static void homePaint(void)
{
  UI_KIND off = home.works ? UI_OFF : 0;
  UI_COL card = uiCardColor(HOME_PRINT, UI_SUN | off), ink = off ? uiMix(C_BG, C_TEXT, 14) : C_INK;

  uiHead(UI_NONE, home.works ? "The printer is working" : "Ready to print", true);

  // Print
  uiCard(HOME_PRINT, 16, 56, 232, 218, UI_SUN | off);
  if (!off)
  {
    uiIcon(66, 247, I_SHADOW_160, uiMix(card, C_INK, 6));
    uiModel(58, 114, 176, 158, home.slot, 1000);
  }
  uiText(34, 104, 130, UI_LEFT, F_H1, ink, "Print");
  if (home.newFiles && !off) uiTextF(150, 98, 80, UI_RIGHT, F_SMALL_B, C_INK, home.newFiles > 3 ? "new files" : "%d new", home.newFiles);
  if (off) uiTextBox(34, 146, 196, 28, 3, UI_LEFT, F_BODY, C_DIM, "One moment. It works for somebody else.");

  // Filament
  bool known = home.kind >= 0 && home.kind < 3, nothing = home.kind == UI_KIND_NOTHING;

  uiCard(HOME_FILAMENT, 258, 56, 206, 104, UI_PANEL);
  uiArtPart(274, 79, ART_SPOOL, 1000, known ? C_FILAMENT : C_EDGE);
  uiText(344, known || nothing ? 104 : 117, 114, UI_LEFT, F_BIG_B, C_TEXT, "Filament");
  if (known) uiTextF(344, 131, 114, UI_LEFT, F_BODY, C_DIM, "%s is in", uiPrefs.kind[home.kind].name);
  else if (nothing) uiText(344, 131, 114, UI_LEFT, F_BODY, C_DIM, "None is in");

  // More
  uiCard(HOME_MORE, 258, 170, 206, 104, UI_PANEL);
  uiIcon(284, 203, I_MORE_38, C_TEXT);
  uiText(344, 231, 90, UI_LEFT, F_BIG_B, C_TEXT, "More");
  if (home.unread) uiDisc(442, 192, 8, C_HOT);

  // how hot it is. The numbers keep their places
  if (home.heat != HEAT_UNKNOWN)
  {
    int16_t x = 18 + uiTextWidth(F_BODY, "Nozzle ");

    uiText(18, 304, 0, UI_LEFT, F_BODY, C_DIM, "Nozzle");
    uiTextF(x, 304, 50, UI_LEFT | UI_TABULAR, F_BODY, home.nozzle >= 50 ? C_HOT : C_DIM, "%d\xC2\xB0", home.nozzle);
    x += home.nozzle >= 100 ? 58 : 46;
    uiText(x, 304, 0, UI_LEFT, F_BODY, C_DIM, "Bed");
    uiTextF(x + uiTextWidth(F_BODY, "Bed "), 304, 50, UI_LEFT | UI_TABULAR, F_BODY, home.bed >= 40 ? C_HOT : C_DIM, "%d\xC2\xB0", home.bed);
  }

  static const char * const words[] = {"Cool, safe to touch", "Hot, do not touch", "It gets hot", "Temperature unknown"};

  uiText(home.heat == HEAT_UNKNOWN ? 18 : 254, 304, home.heat == HEAT_UNKNOWN ? 444 : 208, UI_RIGHT, F_BODY_B, home.heat == HEAT_COOL ? C_ICE : home.heat == HEAT_UNKNOWN ? C_DIM : C_HOT, words[home.heat]);
}

static void homeTap(uint8_t id, UI_EVENT event)
{
  if (id == HOME_PRINT)
  {
    bool noPi = piLive.state == PI_SILENT || piLive.state == PI_OLD || piLive.state == PI_OFF || piLive.state == PI_KEY;

    if (piFilesReady && piFilesTotal > 0 && piFiles[0].id != uiPrefs.lastFile) { uiPrefs.lastFile = piFiles[0].id; uiPrefsChanged(); }  // seen now
    uiOpen(noPi && volumeExists(FS_TFT_USB) ? PAGE_STICK : PAGE_FILES);
  }
  else uiOpen(id == HOME_FILAMENT ? PAGE_FILPICK : PAGE_MORE);
}

static void homeTick(void)
{
  __typeof__(home) before = home;

  if (piLive.job) lastJob = piLive.job;
  if (isPrinting()) { uiGoHome(); return; }
  if (!infoHost.connected && !uiHalted()) { uiOpen(PAGE_CONNECT); return; }

  askUnsaved();
  homeRead();

  if (before.works != home.works) uiDirtyAll();
  if (before.nozzle != home.nozzle || before.bed != home.bed || before.heat != home.heat) uiDirty(16, 280, 448, 40);
  if (before.slot != home.slot || before.newFiles != home.newFiles) uiDirty(16, 56, 232, 218);
  if (before.kind != home.kind) uiDirty(258, 56, 206, 104);
  if (before.unread != home.unread) uiDirty(432, 180, 24, 24);
}

void page_HOME(void)
{
  static const UI_PAGE p = {homePaint, homeTap, homeTick};

  if (!uiMayOpen(PAGE_HOME)) return;

  uiListForget();
  if (uiPrefs.kindIn >= 0 && uiPrefs.kindIn < 3) uiSetFilament(uiColours[uiPrefs.kind[uiPrefs.kindIn].colour & 7]);
  piWantFiles(0, 4);
  homeRead();
  uiRun(&p);
  piWantFiles(0, 0);
  picWantNothing();
}

//
// MORE
//

enum { MORE_BACK = 1, MORE_WIFI, MORE_WARM, MORE_LIGHT, MORE_HELPER, MORE_OFF, MORE_MESSAGE };

static void morePaint(void)
{
  uint8_t n = uiUnread();
  // a message makes room for its button
  int16_t h = n ? 90 : 119, y = n ? 156 : 185;
  UI_KIND tile = UI_PANEL | UI_COLUMN;

  uiHead(MORE_BACK, "More", true);
  uiButton(MORE_WIFI,  16, 56, 143, h, tile, I_WIFI_38, F_BODY_B, "Wi-Fi");
  uiButton(MORE_WARM, 169, 56, 142, h, tile, I_HEAT_38, F_BODY_B, "Warm up");
  uiButton(MORE_LIGHT, 321, 56, 143, h, tile, I_SUN_38, F_BODY_B, "Brightness");
  uiButton(MORE_HELPER, 16, y, 143, h, tile, I_HELP_38, F_SMALL_B, "For the helper");
  uiButton(MORE_OFF, 169, y, 295, h, UI_PANEL, I_POWER_38, F_TITLE, "Turn off");

  if (n)
  {
    char t[32];

    snprintf(t, sizeof(t), n == 1 ? "1 message, read it" : "%d messages, read them", n);
    uiButton(MORE_MESSAGE, 16, 256, 448, 50, UI_PANEL, I_INFO_28, F_BIG_B, t);
  }
}

static void moreTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case MORE_BACK:    CLOSE_MENU(); break;
    case MORE_WIFI:    openWifi(); break;
    case MORE_WARM:    uiOpen(PAGE_WARMUP); break;
    case MORE_LIGHT:   uiOpen(PAGE_BRIGHT); break;
    case MORE_HELPER:  uiOpen(PAGE_HELPER); break;
    case MORE_OFF:     uiOpen(PAGE_OFF); break;
    case MORE_MESSAGE: uiOpen(PAGE_MESSAGES); break;
  }
}

static void moreTick(void)
{
  askUnsaved();
  UI_WATCH(uiUnread(), 0, 56, LCD_WIDTH, LCD_HEIGHT - 56);
}

void page_MORE(void)
{
  static const UI_PAGE p = {morePaint, moreTap, moreTick};

  if (!uiMayOpen(PAGE_MORE)) return;

  uiListForget();
  uiRun(&p);
}
