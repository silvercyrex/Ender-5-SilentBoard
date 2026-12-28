// Turning the printer off: cool down, stop the Pi, then tell that the switch may be used. TurnOff.c decides, R21 to R27
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_printer.h"
#include "includes.h"
#include "LineGuard.h"
#include "PrintGuard.h"
#include "TurnOff.h"

enum { ID_BACK = 1, ID_CANCEL };

static bool open = false, fanOn = false;
static TURN_OFF_STATE state;
static int16_t hottest;       // for the bar
static uint16_t left;         // seconds
static bool isCool, fault;

static bool silent(void) { return uiInStack(PAGE_PROBLEM) && !uiHalted(); }  // the red page of E8: Marlin has not switched the heaters off itself

static void readInput(TURN_OFF_INPUT * in)
{
  in->now = OS_GetTimeMs();
  in->printing = isPrinting() || infoHost.status != HOST_STATUS_IDLE;
  in->tempKnown = printGuardTempIsFresh();
  in->nozzle = heatGetCurrentTemp(NOZZLE0);
  in->fault = fault = uiInStack(PAGE_PROBLEM);  // E1 to E4, E6 to E8
  in->heating = in->tempKnown && !fault && (heatGetTargetTemp(NOZZLE0) > 0 || heatGetTargetTemp(BED) > 0);
  in->working = printGuardPrinterWorks();
}

static void heatersOff(void)
{
  uiTarget(NOZZLE0, 0);
  uiTarget(BED, 0);
  if (uiSend("M106 S255") == UI_SENT) fanOn = true;  // the part fan cools the nozzle too
}

// a fan that somebody else has switched on stays on
static void fanOff(void)
{
  if (fanOn) uiSend("M107");
  fanOn = false;
}

static void leave(void)
{
  open = false;
  fanOff();
  turnOffCancel();
}

static void refuse(void)
{
  uiTell(I_INFO_38, "Not possible now", !isPrinting() && printGuardPrinterWorks() ? "The printer is still working. Wait until it has ended." : "A print is running. Stop it, or wait until it has ended.");
}

// in the main loop: something else may have taken the place of the page, also while a message was on top of it
void turnOffLoop(void) { if (open && !uiInStack(PAGE_OFF)) leave(); }

// the nozzle comes nearer to the room by 1/16 in 9 s with the fan on
static uint8_t minutesLeft(int16_t nozzle)
{
  int32_t over = (nozzle - 25) * 64;
  uint16_t s = 59;

  while (over > (TURN_OFF_TEMP - 25) * 64) { over -= over >> 4; s += 9; }
  return s / 60;
}

static void offPaint(void)
{
  static const struct { const char * title, * unit, * text; } words[] = {
    [TURN_OFF_CHECKING] = {"One moment", "", "Is the printer still working for somebody?"},
    [TURN_OFF_COOLING] = {"Wait, it is still hot", "Nozzle", "The fan is cooling it down to 50\xC2\xB0."},
    [TURN_OFF_BLIND] = {"Wait, it may be hot", "minutes", "The printer does not tell its temperature."},
    [TURN_OFF_ASKING] = {"Almost done", "seconds", "The Wi-Fi part is stopping."},
    [TURN_OFF_WAITING] = {"Almost done", "seconds", "The Wi-Fi part is stopping."}};

  if (state == TURN_OFF_DONE)
  {
    uiHead(ID_BACK, "Turn off", false);
    uiArt(260, 42, ART_SWITCH);
    uiLines(UI_AT(18, 104, 236, 0), UI_AS(UI_LEFT, F_H1, C_TEXT), "You can switch off now");
    if (isCool) uiSay(UI_AT(18, 228, 236, 0), UI_AS(UI_LEFT, F_BIG_B, C_ICE), "The nozzle is cool.");
    uiLines(UI_AT(18, 264, 236, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), "To start again, switch it off and on.");
    return;
  }

  bool cooling = (state == TURN_OFF_COOLING), ends = (state == TURN_OFF_ASKING || state == TURN_OFF_WAITING), warn = fault || state == TURN_OFF_BLIND;
  int32_t v = cooling ? heatGetCurrentTemp(NOZZLE0) : ends ? left : (left + 59) / 60, part = left, all = ends ? TURN_OFF_PI_MS / 1000 : TURN_OFF_BLIND_MS / 1000;
  UI_COL color = ends ? C_ICE : C_HOT;
  int16_t x = 16;
  char s[24];

  uiHead(UI_NONE, words[state].title, false);

  if (state != TURN_OFF_CHECKING)
  {
    if (cooling) { part = v - TURN_OFF_TEMP; all = hottest - TURN_OFF_TEMP + 1; }
    sprintf(s, "%d%s", (int) v, cooling ? "\xC2\xB0" : "");
    uiText(16, 168, 0, UI_LEFT, F_GIANT, color, s);
    x += uiTextWidth(F_GIANT, s) + 22;
    uiBar(16, 210, 448, 12, NOBEYOND(0, part * 1000 / all, 1000), color);
  }

  uiSay(UI_AT(x, 104, 464 - x, 0), UI_AS(UI_LEFT, F_BIG_B, C_TEXT), words[state].unit);
  uiLines(UI_AT(x, 137, 464 - x, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), words[state].text);
  uiSay(UI_AT(16, cooling || warn ? 267 : 280, 292, 0), UI_AS(UI_LEFT, F_BODY_B, C_TEXT), "Do not use the switch yet.");
  if (!ends) uiPut(ID_CANCEL, UI_AT(314, 240, 150, 64), UI_PANEL, "Cancel");
  if (warn) uiSay(UI_AT(16, 295, 292, 0), UI_AS(UI_LEFT, F_BODY_B, C_HOT), "Smell or smoke? Switch it off.");
  if (!cooling || warn) return;

  uint8_t m = minutesLeft(v);

  sprintf(s, "About %u minute%s.", m, m == 1 ? "" : "s");
  uiSay(UI_AT(16, 295, 292, 0), UI_AS(UI_LEFT, F_BODY_B, C_TEXT), s);
}

static void offTap(uint8_t id, UI_EVENT event)
{
  leave();
  CLOSE_MENU();
}

static void offTick(void)
{
  TURN_OFF_INPUT in;

  readInput(&in);

  TURN_OFF_STATE now = turnOffStep(&in);

  if (now == TURN_OFF_NONE || now == TURN_OFF_REFUSED)
  {
    leave();
    CLOSE_MENU();
    if (now == TURN_OFF_REFUSED) refuse();
    return;
  }

  if (now == TURN_OFF_CHECKING) coordinateQuery(MS_TO_SEC(2000));  // the answers tell if it moves
  if (now != state)
  {
    if (now == TURN_OFF_ASKING) fanOff();
    if (now >= TURN_OFF_WAITING && silent()) lineHeatersOff();
    state = now;
    uiDirtyAll();
    LCD_WAKE();
  }

  if (in.nozzle > hottest) hottest = in.nozzle;
  left = now == TURN_OFF_ASKING ? TURN_OFF_PI_MS / 1000 : turnOffSecondsLeft(in.now);
  isCool = in.tempKnown && in.nozzle < TURN_OFF_TEMP;
  UI_WATCH(now == TURN_OFF_COOLING ? in.nozzle : now == TURN_OFF_DONE ? isCool : left, 0, 56, LCD_WIDTH, LCD_HEIGHT - 56);
}

void page_OFF(void)
{
  static const UI_PAGE p = {offPaint, offTap, offTick};
  TURN_OFF_INPUT in;

  if (!uiMayOpen(PAGE_OFF)) return;

  if (!open)
  {
    static const UI_ASK ask = {"Turn off the printer?", "Then wait until this screen says that it is safe.", "Back", NULL, "Turn off", UI_PANEL, I_NONE};
    UI_ANSWER a = uiAsk(&ask);

    if (!uiShows(PAGE_OFF)) return;  // a message came on top, the question comes again after it. Or a print has begun

    if (a == UI_ASK_RIGHT && silent())
    { // E8: the heaters may be on. A print of OctoPrint may go on without the screen, so the Pi is asked first
      if (!isPrintingFromRemoteHost()) lineHeatersOff();
      setPrintAbort();  // sends nothing
    }

    readInput(&in);
    state = a == UI_ASK_RIGHT ? turnOffStart(&in, heatersOff) : TURN_OFF_NONE;
    if (state == TURN_OFF_NONE || state == TURN_OFF_REFUSED)
    {
      CLOSE_MENU();
      if (state == TURN_OFF_REFUSED) refuse();
      return;
    }

    open = true;
    hottest = in.nozzle;
    left = turnOffSecondsLeft(in.now);
    LCD_WAKE();
  }

  uiRun(&p);
}
