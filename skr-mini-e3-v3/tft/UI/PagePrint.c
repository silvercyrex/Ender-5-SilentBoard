// Everything while something prints. See design/parts/5.md, 5.6 to 5.9
#include "ui_frame.h"
#include "ui_glue.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "ui_store.h"
#include "includes.h"
#include "Maintainer.h"
#include "PageFilament.h"
#include "PiLink.h"
#include "Pictures.h"
#include "PrintGuard.h"

// the right half beside the picture, and the bottom row. Most of these pages look like this
static void model(uint16_t done);
static void side(int16_t base, UI_FONT font, UI_COL color, const char * text) { uiText(238, base, 226, UI_LEFT | UI_TABULAR, font, color, text); }
static void sideBox(int16_t base, uint8_t step, UI_FONT font, UI_COL color, const char * text) { uiTextBox(238, base, 226, step, 5, UI_LEFT, font, color, text); }
static void low(uint8_t id, int16_t x, int16_t w, UI_KIND kind, const char * label) { uiButton(id, x, 240, w, 64, kind, I_NONE, F_BIG_B, label); }
static void sideDirty(void) { uiDirty(238, 56, 226, 180); }

static void watch(int32_t state)  // paints everything again when it is another one
{
  static int32_t last;

  if (state != last) uiDirtyAll();
  last = state;
}

static struct { char name[31]; uint32_t pic; int16_t minutes, clock; uint8_t done, slot, state; } print;  // what PRINT shows, also STOPASK and Stop. minutes -1: not known

static void model(uint16_t done) { uiModel(16, 56, 206, 170, print.slot, done); }

//
// Stop. abortPrint() waits inside of Printing.c and calls this in every round. No other page runs in this time
//

#define STOP_LATE_MS 3000  // from now on it is not normal any more, and the person must be able to do something

enum { STOPPING_EMERGENCY = 1, STOPPING_YES, STOPPING_NO };

static uint32_t stopSince = 0;  // 0: nothing is being stopped
static enum { STOP_WAITS, STOP_LATE, STOP_ASKS, STOP_HALT } stopState;

static void stoppingPaint(void)
{
  static const char * const text[] = {"It stops and moves the head away. This can take 10 seconds.", "Still moving? Switch the printer off at its switch, or press this:",
                                      "The printer must be switched off and on afterwards.", "Everything is stopped. Switch the printer off at its switch."};

  uiHead(UI_NONE, stopState == STOP_ASKS ? "Stop everything now?" : "Stopping", false);
  model(print.done * 10);
  sideBox(92, 28, F_BIG, C_TEXT, text[stopState]);

  if (stopState == STOP_LATE) low(STOPPING_EMERGENCY, 16, 448, UI_REDBUTTON, "Emergency stop");
  if (stopState == STOP_ASKS)
  {
    low(STOPPING_YES, 16, 180, UI_REDBUTTON, "Stop now");
    low(STOPPING_NO, 212, 252, UI_SUN, "Back");
  }
}

static void stoppingTap(uint8_t id, UI_EVENT event)
{
  uiNotice(I_NONE, C_TEXT, "");  // nothing covers the question
  if (id == STOPPING_YES) sendEmergencyCmd("M112\n");
  stopState = id == STOPPING_EMERGENCY ? STOP_ASKS : id == STOPPING_YES ? STOP_HALT : STOP_LATE;
  uiDirtyAll();
}

static void stoppingTick(void)
{
  LCD_WAKE();
  if (stopState == STOP_WAITS && OS_GetTimeMs() - stopSince >= STOP_LATE_MS) { stopState = STOP_LATE; uiDirtyAll(); }
}

void uiStopRound(void)
{
  static const UI_PAGE p = {stoppingPaint, stoppingTap, stoppingTick};

  if (!stopSince)
  {
    stopSince = MAX(OS_GetTimeMs(), 1);
    stopState = STOP_WAITS;
  }
  uiRound(&p);
}

void uiStopOver(void)
{
  if (stopSince) uiRound(NULL);
  stopSince = 0;
}

//
// What all these pages show, and how far the start of the print is
//

#define DEG "\xC2\xB0"
#define TO_PERCENT(speed) (((speed) * 100 + 127) / 255)

static struct { int16_t nozzle, nozzleGoal, bed, bedGoal, speed, flow, fan, layer, layers; int32_t at[3]; int8_t part; bool fresh; } live;

static int32_t where(AXIS axis) { return coordinateGetAxis(axis) * 100; }  // 0.01 mm. Own print: what was sent last, else what the printer reports

// ADJUST: speed, nozzle heat and fan, as the printer counts them. The loops of BTT send a new one, at most twice in a second
enum { LINE_SPEED, LINE_HEAT, LINE_FAN };

static uint32_t adjustTime = 0;  // the last tap

static bool adjusting(void) { return adjustTime && OS_GetTimeMs() - adjustTime < 4000; }  // it may still be on its way: show what was wanted

static int lineNow(int i) { return i == LINE_SPEED ? speedGetCurrentPercent(0) : i == LINE_HEAT ? heatGetTargetTemp(NOZZLE0) : fanGetCurrentSpeed(0); }

static void lineSet(int i, int v)
{
  if (i == LINE_SPEED) speedSetTargetPercent(0, v);
  else if (i == LINE_HEAT) uiTarget(NOZZLE0, v);
  else fanSetTargetSpeed(0, v);
}

static void linesForget(void)  // nothing waits any more
{
  lineSet(LINE_SPEED, lineNow(LINE_SPEED));
  lineSet(LINE_FAN, lineNow(LINE_FAN));
  adjustTime = 0;
}

static bool liveChanged(void)  // reads everything. true: something is different now
{
  __typeof__(live) before;

  memcpy(&before, &live, sizeof(live));
  live.nozzle = heatGetCurrentTemp(NOZZLE0);
  live.nozzleGoal = heatGetTargetTemp(NOZZLE0);
  live.bed = heatGetCurrentTemp(BED);
  live.bedGoal = heatGetTargetTemp(BED);
  live.speed = adjusting() ? speedGetTargetPercent(0) : speedGetCurrentPercent(0);
  live.flow = speedGetCurrentPercent(1);
  live.fan = TO_PERCENT(adjusting() ? fanGetTargetSpeed(0) : fanGetCurrentSpeed(0));
  for (uint8_t i = 0; i < 3; i++) live.at[i] = where(i);
  live.layer = getPrintLayerNumber();
  live.layers = getPrintLayerCount();
  live.part = uiPartNow();
  live.fresh = printGuardTempIsFresh();
  return memcmp(&before, &live, sizeof(live)) != 0;
}

enum { MIDDLE_NONE, MIDDLE_MEASURE, MIDDLE_SHAKE };  // what may come between warming up and printing

static struct
{
  uint32_t since, goalSince, middleSince;
  int32_t e;
  int16_t goals, minutes;        // goals: sum of both, to see that one has changed. minutes 0: not known
  uint8_t rises, middle, point, points;
  bool over, hadMiddle, slow;    // over: plastic comes out, it prints
  bool firstShown;
  int8_t height;                 // sum of the taps on FIRST, 0.01 mm
  int8_t partOut;                // the last one that was left out here
  bool parts;                    // the file has marks for its parts
  uint8_t hotter;                // choice of "Hotter when fast"
  int16_t file[3], own[3];       // speed, nozzle, fan: what the file wanted before somebody changed it (-1: nobody has), and what was sent instead
} begin;

static void beginPrint(void)
{
  memset(&begin, 0, sizeof(begin));
  begin.since = begin.goalSince = OS_GetTimeMs();
  begin.e = where(E_AXIS);
  begin.partOut = begin.file[0] = begin.file[1] = begin.file[2] = -1;
}

// a status message of Marlin or of the vibration check. true: the pages show it themselves (also those that measure or heat
// without a print), so no notice over the title. Outside of a print the values are not used
bool printSays(const char * text)
{
  const char * number = text + strcspn(text, "0123456789");

  if (strncmp(text, "Probing", 7) == 0)
  {
    begin.middle = MIDDLE_MEASURE;
    begin.point = atoi(number);
    number += strcspn(number, "/");
    begin.points = *number ? atoi(number + 1) : 100;
  }
  else if (strncmp(text, "Vibration check, ", 17) == 0) begin.middle = MIDDLE_SHAKE;
  else if (strncmp(text, "Printing Obj", 12) == 0)
  { // the only sign of the parts in a print from the Pi
    char mark[12];

    snprintf(mark, sizeof(mark), "M486 S%d", atoi(number));
    uiPartSent(mark);
    return begin.parts = true;
  }
  else
  {
    if (begin.middle == MIDDLE_SHAKE) begin.middle = MIDDLE_NONE;  // its result
    return strstr(text, "eating...") || strstr(text, "ooling...");
  }

  begin.middleSince = OS_GetTimeMs();
  begin.hadMiddle = true;
  return true;
}

// minutes until this heater is warm. 0: not known. -1: it is warm
static int heatMinutes(int heater)
{
  int missing = heatGetTargetTemp(heater) - heatGetCurrentTemp(heater), now = uiHeatLog(heater, 0), before = uiHeatLog(heater, 20), long_ = uiHeatLog(heater, 90);

  if (missing <= 2) return -1;
  if (OS_GetTimeMs() - begin.goalSince > 180000 && long_ >= 0 && now - long_ < 2) begin.slow = true;  // the page does not judge: Marlin switches off by itself on a real fault
  if (before < 0 || now <= before) return 0;
  return missing * 40 / (now - before) / 60 + 1;
}

// PRINT and WARM call it in every round
static void beginWatch(void)
{
  uint32_t now = OS_GetTimeMs();
  int32_t e = where(E_AXIS), by = e - begin.e;
  int goals = heatGetTargetTemp(NOZZLE0) + heatGetTargetTemp(BED), n, b;

  if (uiPartNow() >= 0) begin.parts = true;
  if (begin.over) return;

  // twice, because the first report after another print jumps to a new number
  begin.e = e;
  if (by > 5 && by < 6000 && heatGetTargetTemp(NOZZLE0) >= 170 && heatGetCurrentTemp(NOZZLE0) >= heatGetTargetTemp(NOZZLE0) - 10 && ++begin.rises > 1) begin.over = true;

  if (goals != begin.goals) { begin.goals = goals; begin.goalSince = now; }
  if (begin.middle && now - begin.middleSince > (begin.middle == MIDDLE_MEASURE ? 20000 : 300000)) begin.middle = MIDDLE_NONE;

  begin.slow = now - begin.since > 15 * 60000;
  n = heatMinutes(NOZZLE0);
  b = heatMinutes(BED);
  begin.minutes = now - begin.since < 20000 || n == 0 || b == 0 ? 0 : MAX(MAX(n, b), 1);
}

//
// The height of the first layer. FIRST changes it with M290, which our Marlin also adds to M851 Z. It is stored after
// the print, but nothing else that the file has changed (M204, M900 ...): so the stored values are read again first
//

static bool heightKeeps = false;  // must still be stored

static void heightKeep(void)  // DONE and STOPPED call it in every round
{
  uint8_t row = uiRow("M851 Z");
  int32_t v;

  if (!heightKeeps) return;
  if (uiReadState() == UI_READ_NONE) { uiRead(PAGE_HEIGHT); return; }
  if (uiReadState() != UI_READ_DONE || getCmdQueueFree() < 8) return;

  v = uiValue[row];
  uiReadEnd();
  heightKeeps = false;
  uiUnsaved = true;  // if one of these does not work, HOME asks
  if (v == UI_UNKNOWN || uiSend("M501") != UI_SENT) return;
  if (uiSet(row, v) == UI_SENT) uiSave();
}

static void heightEnd(void)  // the page closes before that was possible: HOME asks
{
  if (heightKeeps) uiUnsaved = true;
  if (heightKeeps) uiReadEnd();
  heightKeeps = false;
}

//
// PRINT: the page that lies over HOME as long as something prints
//

enum { PRINT_PAUSE = 1, PRINT_ADJUST, PRINT_STOP };
enum { GOES_ON, PAUSING, HOLDS };

static uint32_t pauseAsked = 0;  // OctoPrint needs up to a minute until the head stands still
static uint32_t goesOn = 0;      // PAUSED: time of the tap on "Go on", 0: it waits
static bool printSeen = false;   // the end of this print has not been told yet

static void printRead(void)
{
  bool own = isPrintingFromTFT();
  uint32_t left = getPrintRemainingTime();

  print.done = MIN(updatePrintProgress(), 100);
  print.minutes = left ? (left + 59) / 60 : -1;
  print.clock = piLive.clock;
  print.state = printGuardHolds() ? HOLDS : pauseAsked ? PAUSING : GOES_ON;

  if (!own && piLive.job)
  {
    if (print.pic != piLive.job) piWantFile(print.pic = piLive.job);
    if (piFilesReady && piFiles[0].id == print.pic) strcpy(print.name, piFiles[0].name);

    if (getPrintProgressSource() != PROG_SLICER)
    { // the file has no M73, so OctoPrint's own numbers
      print.done = MIN(piLive.percent, 100);
      if (piLive.minutes >= 0) print.minutes = piLive.minutes;
    }
  }

  print.slot = UI_PIC_COUNT;
  if (print.pic)
  {
    if (own) picWantStick(infoFile.path, print.pic, 'L'); else picWantPi(print.pic, 'L');
    if (picState(print.pic, 'L', &print.slot) != PIC_READY) print.slot = UI_PIC_COUNT;
  }
}

static void readyText(char * out, uint8_t size)
{
  static const char days[] = "MonTueWedThuFriSatSun";
  uint32_t t = print.clock + print.minutes;
  uint8_t later = t / 1440, h = t % 1440 / 60, m = t % 60;

  if (later == 0) snprintf(out, size, "Ready at %d:%02d", h, m);
  else if (later == 1) snprintf(out, size, "Ready tomorrow %d:%02d", h, m);
  else if (piLive.weekday == 0) snprintf(out, size, "Ready in %d days", later);
  else snprintf(out, size, "Ready %.3s %d:%02d", days + (piLive.weekday - 1 + later) % 7 * 3, h, m);
}

static void printPaint(void)
{
  static const char * const states[] = {NULL, "Pausing", "One moment, please"};
  bool time = print.minutes >= 0 && print.done < 100;
  char big[8], ready[32] = "";

  uiHead(UI_NONE, print.state == GOES_ON ? print.name : states[print.state], true);
  model(print.done * 10);

  if (time && print.minutes >= 100)
  { // too wide for a word beside it
    snprintf(big, sizeof(big), "%d:%02d", print.minutes / 60, print.minutes % 60);
    uiText(238, 122, 226, UI_LEFT, uiTextWidth(F_HUGE, big) <= 226 ? F_HUGE : F_NUM, C_TEXT, big);
    uiText(240, 149, 224, UI_LEFT, F_BIG, C_TEXT, "hours left");
  }
  else
  {
    const char * unit = time ? "min left" : "% done";

    snprintf(big, sizeof(big), "%d", time ? print.minutes : print.done);
    uiText(238, 128, 0, UI_LEFT, F_HUGE, C_TEXT, big);

    int16_t x = 238 + uiTextWidth(F_HUGE, big) + 9;

    uiText(x, 128, 464 - x, UI_LEFT, uiTextWidth(F_TITLE, unit) <= 464 - x ? F_TITLE : F_BIG, C_TEXT, unit);
  }

  if (print.done >= 100) strcpy(ready, "Nearly ready");
  else if (time && print.clock >= 0) readyText(ready, sizeof(ready));
  uiText(238, 176, 226, UI_LEFT, uiTextWidth(F_BIG, ready) <= 226 ? F_BIG : F_BODY, C_DIM, ready);

  uiBar(238, 187, 226, 14, print.done * 10, C_SUN);
  if (time) uiTextF(238, 226, 226, UI_LEFT, F_BODY, C_DIM, "%d %% done", print.done);  // else it is the large number

  uiButton(PRINT_PAUSE, 16, 240, 150, 64, UI_SUN | (print.state == GOES_ON ? 0 : UI_OFF), I_PAUSE_28, F_BIG_B, "Pause");
  uiButton(PRINT_ADJUST, 176, 240, 150, 64, UI_PANEL, I_TUNE_28, F_BIG_B, "Adjust");
  uiStopButton(PRINT_STOP);
}

static void printTap(uint8_t id, UI_EVENT event)
{
  if (id == PRINT_ADJUST) uiOpen(PAGE_ADJUST);
  else if (id == PRINT_STOP) uiOpen(PAGE_STOPASK);
  else if (!getHostDialog() && !getPrintRunout() && pausePrint(true, PAUSE_NORMAL) && !isPaused()) pauseAsked = MAX(OS_GetTimeMs(), 1);
}

void uiPrintBegins(void) { printSeen = false; }  // the end of the one before may not have been told: a red page closes everything

static void printEnds(void)
{
  uint8_t page = isAborted() ? PAGE_STOPPED : PAGE_DONE;

  printSeen = false;
  linesForget();
  heightKeeps = begin.height && !uiUnsaved && !uiHalted();
  if (heightKeeps) uiReadEnd();  // not an old answer of another page
  else if (begin.height) uiUnsaved = true;
  CLOSE_MENU();
  uiOpen(page);
}

static void printTick(void)
{
  __typeof__(print) before = print;

  if (!isPrinting()) { printEnds(); return; }
  if (isPaused()) { pauseAsked = goesOn = 0; uiOpen(PAGE_PAUSED); return; }
  if (pauseAsked && OS_GetTimeMs() - pauseAsked > 60000) pauseAsked = 0;  // it did not listen, so Pause can be pressed again

  beginWatch();
  if (!begin.over) { uiOpen(PAGE_WARM); return; }
  if (!begin.firstShown)
  {
    int32_t z = where(Z_AXIS);

    if (z > 100) begin.firstShown = true;
    else if (z > 5 && z < 65) { begin.firstShown = true; firstOpen(false); return; }
  }

  printRead();

  if (print.state != before.state) uiDirtyAll();
  if (strcmp(print.name, before.name)) uiDirty(0, 0, LCD_WIDTH, 56);
  if (print.done != before.done || print.slot != before.slot) uiDirty(16, 56, 448, 180);
  if (print.minutes != before.minutes || print.clock != before.clock) uiDirty(238, 56, 226, 130);
}

void page_PRINT(void)
{
  static const UI_PAGE p = {printPaint, printTap, printTick};

  if (!isPrinting() && printSeen) { printEnds(); return; }  // it ended below another page
  if (!uiMayOpen(PAGE_PRINT)) return;

  if (!printSeen) { pauseAsked = 0; beginPrint(); }
  printSeen = true;
  strcpy(print.name, "Printing");
  print.pic = 0;
  if (isPrintingFromTFT())
  {
    picName(infoFile.path, print.name, sizeof(print.name));
    print.pic = picStickKey(infoFile.path);
  }

  printRead();
  uiRun(&p);
  picWantNothing();
}

//
// STOPASK
//

enum { STOPASK_STOP = 1, STOPASK_KEEP };

static void stopaskPaint(void)
{
  uiModel(12, 40, 180, 170, print.slot, print.done * 10);
  uiTextBox(200, 86, 264, 40, 2, UI_LEFT, F_H2, C_TEXT, "Stop this print?");
  uiTextBox(200, 126, 264, 30, 3, UI_LEFT, F_BIG, C_DIM, "It stays unfinished. You cannot go on with it later.");
  uiButton(STOPASK_STOP, 16, 240, 180, 64, UI_REDBUTTON, I_STOP_28, F_BIG_B, "Stop it");
  low(STOPASK_KEEP, 212, 252, UI_SUN, "Keep printing");
}

static void stopaskTap(uint8_t id, UI_EVENT event)
{
  CLOSE_MENU();
  if (id == STOPASK_STOP) abortPrint();  // waits until it has ended, at most 10 s, and shows uiStopRound() meanwhile
}

static uint32_t stopaskSince;

static void stopaskTick(void)
{
  if (OS_GetTimeMs() - stopaskSince > 60000) CLOSE_MENU();  // nobody answers
}

void page_STOPASK(void)
{
  static const UI_PAGE p = {stopaskPaint, stopaskTap, stopaskTick};

  if (!uiMayOpen(PAGE_STOPASK)) return;

  stopaskSince = OS_GetTimeMs();
  uiRun(&p);
}

//
// WARM: from the start of a print until the first plastic comes out
//

enum { WARM_ADJUST = 1, WARM_STOP };

static void warmHeat(int base, const char * name, int is, int goal, UI_COL color)
{
  char t[24];

  heatText(t, sizeof(t), is, goal);
  side(base, F_BODY_B, C_TEXT, name);
  uiText(330, base, 134, UI_RIGHT | UI_TABULAR, F_BODY, C_DIM, t);
  uiBar(238, base + 10, 226, 14, goal > 0 ? MIN(is * 1000 / goal, 1000) : 0, color);
}

static void warmPaint(void)
{
  char t[32] = "It is getting warm";

  if (begin.middle)
  {
    bool measures = begin.middle == MIDDLE_MEASURE;

    uiHead(UI_NONE, measures ? "Measuring the bed" : "Short shake test", true);
    if (measures) uiArtMeasuring(16, 56, begin.point, begin.points); else uiArt(16, 66, ART_SHAKE_X);
    sideBox(82, 27, F_BODY, C_TEXT, measures ? "A small pin taps the bed in many places. That is normal. Keep your hands out." : "It gets loud for a moment. That is normal. Keep your hands out.");
    if (measures) uiTextF(238, 222, 226, UI_LEFT | UI_TABULAR, F_BODY_B, C_TEXT, "%d of %d", begin.point, begin.points);
    uiTextBox(16, 264, 300, 25, 2, UI_LEFT, F_BODY, C_DIM, "Step 2 of 3. Then it prints.");
    uiStopButton(WARM_STOP);
    return;
  }

  if (begin.minutes) snprintf(t, sizeof(t), "Starts in about %d min", begin.minutes);
  uiHead(UI_NONE, t, true);
  model(0);
  warmHeat(82, "Nozzle", live.nozzle, live.nozzleGoal, C_HOT);
  warmHeat(132, "Bed", live.bed, live.bedGoal, C_LILAC);
  side(188, F_SMALL_B, C_TEXT, begin.hadMiddle ? "Step 3 of 3: warming up" : "Step 1 of 2: warming up");
  side(214, F_SMALL, C_DIM, "Then: the first layer");

  uiTextBox(16, 264, begin.slow ? 304 : 176, 23, 3, UI_LEFT, F_SMALL, C_DIM, begin.slow ? "It takes longer than usual. Stop it and call your helper if this stays." : "Hot, do not touch. No movement now is normal.");
  if (!begin.slow) low(WARM_ADJUST, 206, 120, UI_PANEL, "Adjust");
  uiStopButton(WARM_STOP);
}

static void warmTap(uint8_t id, UI_EVENT event) { uiOpen(id == WARM_STOP ? PAGE_STOPASK : PAGE_ADJUST); }

static void warmTick(void)
{
  if (!isPrinting()) return;
  beginWatch();
  if (isPaused() || begin.over) { CLOSE_MENU(); return; }

  printRead();
  watch(((print.slot * 256 + begin.point) * 1024 + begin.minutes) * 8 + begin.middle * 2 + begin.slow);
  if (liveChanged()) sideDirty();
}

void page_WARM(void)
{
  static const UI_PAGE p = {warmPaint, warmTap, warmTick};

  if (uiMayOpen(PAGE_WARM)) uiRun(&p);
}

//
// FIRST: is the first layer right? Once in each print, and again from ADJUST2
//

#define FIRST_MOST 50  // 0.01 mm in one print. More is not a matter of this page

enum { FIRST_CLOSER = 1, FIRST_AWAY, FIRST_STOP, FIRST_GOOD };

static bool firstLater = false;
static uint32_t firstSince;

void firstOpen(bool later)
{
  firstLater = later;
  uiOpen(PAGE_FIRST);
}

static void firstPaint(void)
{
  static const struct { int16_t x; uint8_t art, color; const char * name; } looks[] = {{16, ART_FIRST_FAR, C_DIM, "Too far"}, {169, ART_FIRST_GOOD, C_ICE, "Good"}, {322, ART_FIRST_CLOSE, C_DIM, "Too close"}};
  char t[16];

  uiHead(UI_NONE, "First layer", true);
  for (uint8_t i = 0; i < 3; i++)
  {
    uiArt(looks[i].x, 58, looks[i].art);
    uiText(looks[i].x, 166, 142, UI_CENTER, F_BODY_B, looks[i].color, looks[i].name);
  }

  uiButton(FIRST_CLOSER, 16, 180, 150, 52, UI_PANEL, I_NONE, F_BIG_B, "Closer");
  uiNumberShow(t, sizeof(t), begin.height, 2, "mm");
  uiText(170, 215, 140, UI_CENTER | UI_TABULAR, F_VALUE, C_TEXT, t);
  uiButton(FIRST_AWAY, 314, 180, 150, 52, UI_PANEL, I_NONE, F_BIG_B, "Away");

  uiTextBox(16, 268, 170, 25, 2, UI_LEFT, F_BODY, C_DIM, firstLater ? "Changes the height now." : "Like the middle? Do nothing.");
  uiButton(FIRST_STOP, 200, 240, 128, 64, UI_PANEL, I_STOP_28, F_BIG_B, "Stop");
  low(FIRST_GOOD, 336, 128, UI_SUN, "Good");
}

static void firstTap(uint8_t id, UI_EVENT event)
{
  int8_t by = id == FIRST_CLOSER ? -5 : 5;
  bool before = uiUnsaved;

  if (id == FIRST_GOOD) CLOSE_MENU();
  else if (id == FIRST_STOP) uiOpen(PAGE_STOPASK);
  else if (!isPrinting()) return;  // it has just ended
  else if (ABS(begin.height + by) > FIRST_MOST) uiNotice(I_WARN_28, C_HOT, "More is not possible here. Call your helper.");
  else if (uiSend(by < 0 ? "M290 Z-0.05" : "M290 Z0.05") == UI_SENT)
  {
    begin.height += by;
    uiUnsaved = before;  // it is stored after the print, without a question
    uiDirty(168, 180, 144, 52);
  }
}

static void firstTick(void)
{
  if (isPaused() || (!firstLater && (where(Z_AXIS) > 100 || OS_GetTimeMs() - firstSince > 10 * 60000))) CLOSE_MENU();
}

void page_FIRST(void)
{
  static const UI_PAGE p = {firstPaint, firstTap, firstTick};
  static uint32_t of = 0;  // the print that firstSince is about

  if (!uiMayOpen(PAGE_FIRST)) return;

  if (of != begin.since) { of = begin.since; firstSince = OS_GetTimeMs(); }
  uiRun(&p);
}

//
// ADJUST
//

enum { ADJUST_BACK = 1, ADJUST_MORE, ADJUST_NORMAL, ADJUST_STOP, ADJUST_LINE = 10 };

static const struct { const char * name, * unit; int16_t min, max, step; } lines[] = {{"Speed", "%", 50, 200, 5}, {"Nozzle heat", DEG, 180, 240, 5}, {"Cooling fan", "%", 0, 100, 10}};

static int adjustValue(int i) { return i == LINE_SPEED ? live.speed : i == LINE_HEAT ? live.nozzleGoal : live.fan; }

static void adjustPaint(void)
{
  uiHead(ADJUST_BACK, "Adjust", true);

  for (uint8_t i = 0; i < 3; i++)
  {
    char now[16], value[12];

    snprintf(now, sizeof(now), "now %d" DEG, live.nozzle);
    uiNumberShow(value, sizeof(value), adjustValue(i), 0, lines[i].unit);
    uiStepper(ADJUST_LINE + 2 * i, ADJUST_LINE + 2 * i + 1, 58 + 60 * i, 54, lines[i].name, i == LINE_HEAT ? now : NULL, value);
  }

  low(ADJUST_MORE, 16, 150, UI_PANEL, "More");
  low(ADJUST_NORMAL, 176, 150, UI_PANEL, "Normal");
  uiStopButton(ADJUST_STOP);
}

static bool command(const char * format, int a, int b)
{
  char g[32];

  snprintf(g, sizeof(g), format, a, b);
  return isPrinting() && uiSend(g) == UI_SENT;  // it may have ended behind an editor
}

static void adjustNormal(void)
{
  if (!command("M221 S100", 0, 0)) return;

  begin.file[LINE_SPEED] = 100;
  begin.own[LINE_SPEED] = lineNow(LINE_SPEED);

  for (uint8_t i = 0; i < 3; i++)
  { // heat and fan only if they were changed here and the file has not set them again since
    if (begin.file[i] >= 0 && (adjusting() || begin.own[i] == lineNow(i))) lineSet(i, begin.file[i]);
    else if (i == LINE_HEAT && begin.hotter) lineSet(i, lineNow(i));
    begin.file[i] = -1;
  }
  begin.hotter = 0;
  adjustTime = OS_GetTimeMs();
  uiNotice(I_CHECK_28, C_ICE, "Back to normal");
}

static void adjustTap(uint8_t id, UI_EVENT event)
{
  if (id == ADJUST_BACK) CLOSE_MENU();
  else if (id == ADJUST_MORE) uiOpen(PAGE_ADJUST2);
  else if (id == ADJUST_STOP) uiOpen(PAGE_STOPASK);
  else if (id == ADJUST_NORMAL) adjustNormal();
  else
  {
    int i = (id - ADJUST_LINE) / 2, v = adjustValue(i), step = lines[i].step;

    if (i == LINE_HEAT && v < lines[i].min) { uiNotice(I_INFO_28, C_SUN, "Not now. It still warms up."); return; }
    v = (id - ADJUST_LINE) % 2 ? (v / step + 1) * step : (v - 1) / step * step;
    v = NOBEYOND(lines[i].min, v, lines[i].max);
    if (i == LINE_FAN) v = (v * 255 + 50) / 100;
    if (i == LINE_HEAT) begin.hotter = 0;  // M104 without F ends it

    if (!adjusting()) linesForget();
    if (begin.file[i] < 0 || (!adjusting() && begin.own[i] != lineNow(i))) begin.file[i] = lineNow(i);
    begin.own[i] = v;
    lineSet(i, v);
    adjustTime = OS_GetTimeMs();
  }
}

static void adjustTick(void)
{
  if (liveChanged()) uiDirtyAll();
}

void page_ADJUST(void)
{
  static const UI_PAGE p = {adjustPaint, adjustTap, adjustTick};

  if (uiMayOpen(PAGE_ADJUST)) uiRun(&p);
}

//
// ADJUST2
//

static void moreBed(void)
{
  int32_t v = heatGetTargetTemp(BED);
  char help[24];

  snprintf(help, sizeof(help), "It is %d" DEG " now", heatGetCurrentTemp(BED));
  if (uiNumber("Bed heat", help, DEG, 0, 0, FRAME_MAX_BED, 1, uiPrefs.kind[MAX(uiPrefs.kindIn, 0)].bed, &v) && isPrinting()) uiTarget(BED, v);
}

static void moreFlow(void)
{
  int32_t v = speedGetCurrentPercent(1);

  if (uiNumber("Plastic flow", "More or less plastic, 100 % is normal", "%", 0, 75, 125, 1, 100, &v)) { linesForget(); speedSetTargetPercent(1, v); }
}

static void moreFirst(void) { firstOpen(true); }

static void moreHotter(void)
{
  static const char * const items[] = {"Off", "Up to 10" DEG, "Up to 20" DEG};
  int16_t goal = heatGetTargetTemp(NOZZLE0);
  int8_t pick;

  if (goal < 180) { uiNotice(I_INFO_28, C_SUN, "Not now. It still warms up."); return; }

  pick = uiSheet("Hotter when fast", items, 3, begin.hotter);
  if (pick < 0) return;

  begin.hotter = pick;
  if (pick) command("M104 S%d B%d F2", goal, MIN(goal + 10 * pick, FRAME_MAX_NOZZLE)); else command("M104 S%d", goal, 0);
  if (pick) uiNotice(I_INFO_28, C_SUN, "Ends when the file sets a new heat");
}

static void morePart(void)   { uiOpen(PAGE_PART); }
static void moreStatus(void) { uiOpen(PAGE_STATUS); }
static void moreHelper(void) { uiOpen(PAGE_HELPER); }

void page_ADJUST2(void)
{
  static const UI_ACTION actions[] = {
    {"Bed heat", "Real and wanted heat of the bed", 0, moreBed}, {"Plastic flow", "More or less plastic, 100 % is normal", 0, moreFlow},
    {"First layer height", "Moves the nozzle closer or away now", 0, moreFirst}, {"Hotter when fast", "More heat when much plastic flows", 0, moreHotter},
    {"Leave out a part", "When one of several went wrong", 0, morePart}, {"What it does now", "All numbers of this print", 0, moreStatus}, {"For the helper", "Settings", 0, moreHelper}};
  static const UI_LIST list = {PAGE_ADJUST2, actions, COUNT(actions)};

  uiListPage(&list);
}

//
// STATUS: only to read
//

enum { STATUS_BACK = 1, STATUS_CHANGE, STATUS_STOP };

static void statusPaint(void)
{
  static const char * const names[] = {"Nozzle", "Bed", "Cooling fan", "Speed, flow", "Height", "Layer", "Place"};
  char t[7][24] = {{0}};

  uiHead(STATUS_BACK, "What it does now", true);

  heatText(t[0], sizeof(t[0]), live.nozzle, live.nozzleGoal);
  heatText(t[1], sizeof(t[1]), live.bed, live.bedGoal);
  snprintf(t[2], sizeof(t[2]), "%d %%", live.fan);
  snprintf(t[3], sizeof(t[3]), "%d %%, %d %%", live.speed, live.flow);
  uiNumberShow(t[4], sizeof(t[4]), live.at[Z_AXIS], 2, "mm");
  if (live.layers > 0) snprintf(t[5], sizeof(t[5]), "%d of %d", live.layer, live.layers);
  else if (live.layer > 0) snprintf(t[5], sizeof(t[5]), "%d", live.layer);
  else strcpy(t[5], "-");
  snprintf(t[6], sizeof(t[6]), "X %d  Y %d", (int) live.at[X_AXIS] / 100, (int) live.at[Y_AXIS] / 100);

  for (uint8_t i = 0; i < 7; i++)
  {
    uiText(16, 78 + 25 * i, 180, UI_LEFT, F_BODY, C_DIM, names[i]);
    uiText(200, 78 + 25 * i, 264, UI_LEFT | UI_TABULAR, F_BODY_B, i < 2 ? C_HOT : C_TEXT, t[i]);
  }

  if (!isPrinting()) return;
  low(STATUS_CHANGE, 16, 310, UI_PANEL, "Change");
  uiStopButton(STATUS_STOP);
}

static void statusTap(uint8_t id, UI_EVENT event)
{
  if (id == STATUS_STOP) { uiOpen(PAGE_STOPASK); return; }
  if (id == STATUS_CHANGE && uiInStack(PAGE_ADJUST)) { while (!uiShows(PAGE_ADJUST)) CLOSE_MENU(); return; }

  CLOSE_MENU();
  if (id == STATUS_CHANGE) uiOpen(PAGE_ADJUST);
}

static void statusTick(void)
{
  watch(isPrinting());
  if (liveChanged()) uiDirty(200, 56, 264, 180);
}

void page_STATUS(void)
{
  static const UI_PAGE p = {statusPaint, statusTap, statusTick};

  if (uiMayOpen(PAGE_STATUS)) uiRun(&p);
}

//
// PART: one of several has gone wrong, the others go on
//

enum { PART_BACK = 1, PART_STOP, PART_UP, PART_DOWN, PART_ROW = 10 };

static int partTop = 0;

static void partText(int part, char * out, uint8_t size)
{
  uint8_t same = 1;

  if (!uiPartName(part)[0]) { snprintf(out, size, "Part %d", part + 1); return; }
  for (uint8_t i = 0; i < part; i++) same += strcmp(uiPartName(i), uiPartName(part)) == 0;
  snprintf(out, size, same > 1 ? "%s (%d)" : "%s", uiPartName(part), same);
}

static void partPaint(void)
{
  static const char * const names[] = {"The one it prints now", "Print it again", "By number"}, * const helps[] = {"Stops only this part, the others go on", "The part that was left out last", "For the helper. The numbers stand in the file"};
  int count = uiPartCount(), pages = count / 3 + 1;

  uiHead(PART_BACK, "Leave out a part", true);

  if (count == 1 || (count == 0 && !begin.parts))
  {
    uiTextBox(16, 112, 448, 32, 3, UI_LEFT, F_BIG, C_TEXT, "This print has only one part. Use Stop.");
    uiStopButton(PART_STOP);
    return;
  }

  for (int i = 0; i < 3; i++)
  {
    int row = count ? partTop + i : i, part = row - 1, y = 56 + 62 * i;
    const char * name = names[row % 3], * help = helps[row % 3];
    bool off = !count && row == 1 && begin.partOut < 0;
    char t[32];

    if (row > count && count) break;
    if (count)
    {
      if (row) { name = t; help = uiPartLeftOut(part) ? "Left out" : part == live.part ? "Is printed now" : "Is printed"; }
      else { part = live.part; help = t; off = part < 0 || uiPartLeftOut(part); }
      if (part >= 0) partText(part, t, sizeof(t)); else strcpy(t, "Between two parts");
    }

    uiCard(PART_ROW + row, 16, y, 448, 56, UI_PANEL | (off ? UI_OFF : 0));
    uiText(30, y + 23, 390, UI_LEFT, F_BODY_B, off ? C_DIM : C_TEXT, name);
    uiText(30, y + 46, 390, UI_LEFT, F_SMALL, C_DIM, help);
    uiIcon(430, y + 16, I_NEXT_24, off ? C_EDGE : C_TEXT);
  }

  if (!count)
  {
    uiTextBox(16, 268, 300, 25, 2, UI_LEFT, F_BODY, C_DIM, "Look which part it works on, then press the first one.");
    uiStopButton(PART_STOP);
    return;
  }

  uiButton(PART_UP, 16, 248, 72, 56, UI_PANEL | (partTop ? 0 : UI_OFF), I_UP_28, F_BIG_B, NULL);
  uiTextF(96, 283, 90, UI_CENTER | UI_TABULAR, F_BODY, C_DIM, "%d of %d", partTop / 3 + 1, pages);
  uiButton(PART_DOWN, 194, 248, 72, 56, UI_PANEL | (partTop / 3 + 1 < pages ? 0 : UI_OFF), I_DOWN_28, F_BIG_B, NULL);
  uiButton(PART_STOP, 336, 248, 128, 56, UI_PANEL, I_STOP_28, F_BIG_B, "Stop");
}

static void partAsk(int8_t part, const char * name)  // part -1: the one it prints now, whatever its number is
{
  bool again = part >= 0 && uiPartLeftOut(part);
  char q[48];

  if (again) strcpy(q, "Print it again?"); else snprintf(q, sizeof(q), "Leave out %s?", name);
  if (uiAsk(&(UI_ASK) {q, again ? "What is missing below stays missing." : "The others go on.", again ? "Print it again" : "Leave it out", NULL, again ? "Leave it out" : "Keep it", UI_PANEL, I_NONE}) != UI_ASK_LEFT) return;

  if (part < 0) part = uiPartNow();
  if (command(part < 0 ? "M486 C" : "M486 %c%d", again ? 'U' : 'P', part)) begin.partOut = again ? -1 : part;
  uiDirtyAll();
}

static void partTap(uint8_t id, UI_EVENT event)
{
  char name[32];
  int8_t part = id - PART_ROW - 1;

  if (id == PART_BACK) CLOSE_MENU();
  else if (id == PART_STOP) uiOpen(PAGE_STOPASK);
  else if (id == PART_UP || id == PART_DOWN) { partTop += id == PART_UP ? -3 : 3; uiDirtyAll(); }
  else if (uiPartCount() > 1)
  {
    if (part < 0) part = live.part;
    if (part < 0) return;
    partText(part, name, sizeof(name));
    partAsk(part, name);
  }
  else if (id == PART_ROW) partAsk(uiPartNow(), "this part");  // the number of now: until the answer the file may be at the next one
  else if (id == PART_ROW + 1) partAsk(begin.partOut, "");
  else
  {
    int32_t v = 0;

    if (!maintainerIsOpen() && uiAsk(&uiAskHelper) != UI_ASK_LEFT) return;
    if (!uiPad("Number of the part", "", 0, 0, 31, true, &v)) return;
    snprintf(name, sizeof(name), "part %d", (int) v);
    partAsk(v, name);
  }
}

static void partTick(void)
{
  uint32_t out = begin.partOut;

  if (uiPartNow() >= 0) begin.parts = true;
  liveChanged();
  for (uint8_t i = 0; i < 32; i++) out = out * 3 + uiPartLeftOut(i);
  watch(out * 7 + (live.part * 256 + uiPartCount()) * 2 + begin.parts);
}

void page_PART(void)
{
  static const UI_PAGE p = {partPaint, partTap, partTick};

  if (!uiMayOpen(PAGE_PART)) return;

  if (partTop > uiPartCount()) partTop = 0;
  uiRun(&p);
}

//
// STOPPED and DONE: let it cool, then take it off. Nothing moves here
//

static bool coolDone, coolStays;  // coolStays: the head was not moved away

static void coolPaint(void)
{
  bool cool = live.fresh && live.bed <= 35, hot = live.nozzle >= 50 || live.nozzleGoal > 0;
  char t[40] = "";

  uiHead(UI_NONE, coolDone ? "Your print is ready" : "Print stopped", true);
  model(coolDone ? 1000 : print.done * 10);

  if (!live.fresh)
  { // N1: an old number may never look cool
    sideBox(92, 28, F_BIG_B, C_HOT, "The printer does not answer. It may still be hot.");
  }
  else if (cool)
  {
    side(112, F_VALUE, C_ICE, coolDone ? "Take it off now" : "Clear the bed");
    if (!hot) side(164, F_SMALL_B, C_ICE, "Cool, safe to touch");
  }
  else
  {
    snprintf(t, sizeof(t), "%d" DEG, live.bed);
    side(74, F_BODY_B, C_TEXT, "Let the bed cool");
    side(136, F_NUM, C_HOT, t);
    uiText(247 + uiTextWidth(F_NUM, t), 136, 0, UI_LEFT, F_BODY, C_DIM, "wait for 35" DEG);
  }

  if (live.fresh && hot)
  {
    snprintf(t, sizeof(t), "Do not touch the nozzle.\nIt has %d" DEG, live.nozzle);
    sideBox(165, 24, F_SMALL_B, C_HOT, t);
  }

  if (coolDone)
  {
    uint32_t m = infoPrintSummary.time / 60;

    if (m >= 60) snprintf(t, sizeof(t), "It took %d h %d min", (int) (m / 60), (int) (m % 60)); else snprintf(t, sizeof(t), "It took %d min", (int) MAX(m, 1));
    side(220, F_BODY, C_DIM, t);
  }
  else if (coolStays) sideBox(212, 20, F_SMALL, C_DIM, "The head has not moved.");

  low(1, 16, 448, UI_SUN, coolDone ? "I took it off" : "The bed is empty now");
}

static void coolTap(uint8_t id, UI_EVENT event) { CLOSE_MENU(); }

static void coolTick(void)
{
  if (liveChanged()) sideDirty();
  heightKeep();
}

static void coolPage(uint8_t page, bool done)
{
  static const UI_PAGE p = {coolPaint, coolTap, coolTick};

  if (!uiMayOpen(page)) return;

  coolDone = done;
  coolStays = !done && infoFile.source < FS_REMOTE_HOST && !printGuardPositionKnown();
  uiRun(&p);
  if (!uiInStack(page)) heightEnd();
}

void page_STOPPED(void) { coolPage(PAGE_STOPPED, false); }
void page_DONE(void)    { coolPage(PAGE_DONE, true); }

//
// PAUSED
//

#define GO_ON_MS (5 * 60000)  // OctoPrint warms up again before it says that it goes on

enum { PAUSED_ON = 1, PAUSED_FILAMENT, PAUSED_STOP };

static bool pausedAway;      // the head stands at its parking place

static void pausedPaint(void)
{
  int16_t nozzle = 0, bed = 0;
  bool off, cold;
  char t[80];

  uiPausedTargets(&nozzle, &bed);
  off = nozzle > 0 && live.nozzleGoal == 0;
  cold = live.nozzle < nozzle - 20 || live.bed < bed - 5;

  uiHead(UI_NONE, goesOn ? "Going on" : "Paused", true);
  model(print.done * 10);
  sideBox(80, 28, F_BIG_B, C_TEXT, pausedAway ? "The nozzle waits at the back." : "The head stays where it is.");

  if (goesOn) strcpy(t, "It gets warm again. Then it goes on by itself.");
  else snprintf(t, sizeof(t), "%s Going on takes %s.", off && bed > 0 && live.bedGoal == 0 ? "The heaters are off to be safe." : off ? "The nozzle is off to be safe." : "The bed stays warm.", cold ? "3\xC2\xA0min" : "a moment");
  sideBox(138, 26, F_BODY, C_DIM, t);

  snprintf(t, sizeof(t), "Nozzle %d" DEG ", bed %d" DEG, live.nozzle, live.bed);
  side(226, F_BODY_B, live.nozzle >= 50 || live.bed >= 40 || !live.fresh ? C_HOT : C_TEXT, t);

  if (!goesOn)
  { // while Marlin itself asks something, only its question goes on
    UI_KIND off_ = getHostDialog() ? UI_OFF : 0;

    low(PAUSED_ON, 16, 150, UI_SUN | off_, "Go on");
    low(PAUSED_FILAMENT, 176, 150, UI_PANEL | off_, "Filament");
  }
  uiStopButton(PAUSED_STOP);
}

static int8_t printKind(void)  // the filament of this print. The file does not tell it: the one that is in
{
  char name[31], filament[8] = "";
  uint16_t minutes = 0;
  int8_t kind;

  if (isPrintingFromTFT()) picParts(infoFile.path, name, sizeof(name), filament, &minutes);
  kind = uiKindFor(isPrintingFromTFT() ? filament : piFilesReady && piFiles[0].id == print.pic ? piFiles[0].material : "");
  return kind >= 0 ? kind : MAX(uiPrefs.kindIn, 0);
}

static void pausedTap(uint8_t id, UI_EVENT event)
{
  int8_t kind = printKind();
  UI_ANSWER a;

  if (id == PAUSED_STOP) uiOpen(PAGE_STOPASK);
  else if (id == PAUSED_FILAMENT) filmoveOpen(kind, true);
  else if (uiPrefs.kindIn == UI_KIND_NOTHING && (a = filamentAsk(kind, uiPrefs.kind[kind].name)) != UI_ASK_LEFT)
  { // the old one came out and no new one went in
    if (a == UI_ASK_RIGHT && isPaused()) filmoveOpen(kind, true);
  }
  else if (isPaused() && !getPrintRunout() && pausePrint(false, PAUSE_NORMAL)) { goesOn = MAX(OS_GetTimeMs(), 1); uiDirtyAll(); }
}

static void pausedTick(void)
{
  if (!isPrinting()) return;
  if (!isPaused() && !printGuardHolds()) { CLOSE_MENU(); return; }

  if (!isPaused() && !goesOn) goesOn = MAX(OS_GetTimeMs(), 1);  // somebody else has pressed it
  if (isPaused() && goesOn && OS_GetTimeMs() - goesOn > GO_ON_MS) goesOn = 0;

  if (liveChanged()) sideDirty();
  pausedAway = (!isPrintingFromTFT() || printGuardPositionKnown()) && live.at[X_AXIS] / 100 == (int32_t) infoSettings.pause_pos[X_AXIS] && live.at[Y_AXIS] / 100 == (int32_t) infoSettings.pause_pos[Y_AXIS];
  watch((goesOn != 0) * 4 + getHostDialog() * 2 + pausedAway);
}

void page_PAUSED(void)
{
  static const UI_PAGE p = {pausedPaint, pausedTap, pausedTick};

  if (uiMayOpen(PAGE_PAUSED)) uiRun(&p);
}
