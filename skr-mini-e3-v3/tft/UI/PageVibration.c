// The vibration test of the Pi (Vibration.c decides, R31 to R40), and the test by hand. See design/parts/6.md, 6.7
#include "Vibration.h"
#include "includes.h"
#include "PiLink.h"
#include "PrintGuard.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_printer.h"

// for the case that the Pi does not do it. It may still be alive and calculate, and only its wires to the screen are dead.
// So the first line goes to OctoPrint's plugin over the printer and its USB cable. Else it would go on with the next axis
static void freePrinter(void)
{
  storeCmd("M118 P2 vibration-check stop\n");
  storeCmd("M496\n");
  printGuardFreeHead();
}

void vibrationLoop(void)
{
  VIBRATION_INPUT in = {OS_GetTimeMs(), isPrinting() || infoHost.status != HOST_STATUS_IDLE, !isNotEmptyCmdQueue() && !isPendingCmd()};

  vibrationStep(&in);

  if (vibrationIsBusy()) LCD_WAKE();  // also behind a message box
}

enum { ID_BACK = 1, ID_HAND, ID_START, ID_STOP, ID_EMERGENCY, ID_AGAIN, ID_DONE, ID_WORST };

#define LINE(y)      UI_AT(16, y, 448, 0)
#define RIGHT(y)     UI_AT(238, y, 226, 0)  // beside the drawing
#define BIG          UI_AS(UI_LEFT, F_BIG, C_TEXT)
#define BIG_B        UI_AS(UI_LEFT, F_BIG_B, C_TEXT)
#define SECOND       UI_AS(UI_LEFT, F_BODY, C_DIM)

static uint32_t stopSince;  // 0: not stopping. The emergency stop comes after 3 s

static bool stopIsSlow(bool stopping)
{
  if (!stopping) stopSince = 0;
  else if (!stopSince) stopSince = OS_GetTimeMs() | 1;

  return stopping && OS_GetTimeMs() - stopSince >= 3000;
}

// both tests: the way it shakes, and Stop
static void shakePaint(const char * title, bool front, bool stops)
{
  uiHead(UI_NONE, stops ? "Stopping" : title, false);
  uiArt(16, 56, front ? ART_SHAKE_Y : ART_SHAKE_X);
  if (!stops) uiStopButton(ID_STOP);
  else if (stopIsSlow(true)) uiPut(ID_EMERGENCY, UI_AT(16, 240, 220, 64), UI_PANEL, "Emergency stop");
}

static void askEmergency(void)
{
  static const UI_ASK ask = {"Stop everything now?", "The printer must be switched off and on afterwards.", "Stop now", NULL, "Back", UI_REDBUTTON, I_WARN_38};

  if (uiAsk(&ask) == UI_ASK_LEFT) sendEmergencyCmd("M112\n");
}

//
// VIB
//

// both give a W_... of assets/words.txt
static uint8_t codeText(SHAPE_CODE code)
{
  return code >= SHAPE_CODE_NOPLUGIN && code <= SHAPE_CODE_PRINTER ? W_VIB_NOPLUGIN + code - SHAPE_CODE_NOPLUGIN : W_VIB_INTERNAL;
}

static uint8_t whyNot(void)  // why no test can start now. 0: it can
{
  SHAPE_LINK link = wifiLinkShapeLink();

  if (link == SHAPE_LINK_OK) return wifiInfo->shape.state == SHAPE_NONE ? codeText(wifiInfo->shape.code) : 0;
  return link == SHAPE_LINK_WAIT ? W_VIB_WAIT : W_VIB_STARTING + link - SHAPE_LINK_STARTING;
}

static bool hasCurves(void) { return PI_CURVES && piCurveReady[0] && piCurveReady[1]; }

// what was measured last, at 56 to 200
static void valuesPaint(uint16_t x, uint16_t y)
{
  bool curves = hasCurves();

  if (curves)
  {
    uiBox(16, 56, 448, 112, 12, C_SHADOW, C_SHADOW);
    for (uint8_t i = 0; i < 4; i++)
    { // 429 pixels for 15 to 120 Hz
      uiFill(128 + 102 * i, 66, 1, 76, C_PANEL2);
      uiTextF(93 + 102 * i, 161, 70, UI_CENTER, F_SMALL, C_DIM, i == 3 ? "%u Hz" : "%u", 40 + 25 * i);
    }
  }

  for (int8_t a = 1; a >= 0; a--)
  {
    static const char * const names[] = {"Left, right", "Front, back"};
    uint16_t v = a ? y : x;
    int16_t left = 16 + 228 * a;
    UI_COL color = a ? C_LILAC : C_TEXT;
    char value[16];

    sprintf(value, "%u.%u Hz", v / 10, v % 10);
    if (curves)
    {
      int16_t y16[PI_CURVE_N];

      for (uint8_t i = 0; i < PI_CURVE_N; i++) y16[i] = (138 << 4) - piCurve[a][i] * 4;
      uiCurve(26, y16, PI_CURVE_N, 11, 4, color);
      uiDisc(left + 8, 189, 6, color);
    }
    else uiBox(left, 64, 220, 112, 12, C_PANEL, C_EDGE);

    uiSay(curves ? UI_AT(left + 22, 197, 112, 0) : UI_AT(left + 16, 100, 188, 0), SECOND, names[a]);
    uiSay(curves ? UI_AT(left + 142, 197, 78, 0) : UI_AT(left + 16, 150, 188, 0), curves ? UI_AS(UI_LEFT, F_BODY_B, C_TEXT) : UI_AS(UI_LEFT, F_H1, C_TEXT), value);
  }
}

static void askPaint(void)
{
  uint8_t why = whyNot();
  bool measured = wifiInfo->shape.x && wifiInfo->shape.y;

  uiHead(ID_BACK, "Vibration test", true);
  uiPut(ID_HAND, UI_AT(16, 240, 180, 64), UI_PANEL, "By hand");
  if (why) { uiLines(LINE(100), BIG, uiWord(why)); return; }

  uiPut(ID_START, UI_AT(212, 240, 252, 64), UI_SUN, measured ? "Test again" : "Start the test");
  if (measured) { valuesPaint(wifiInfo->shape.x, wifiInfo->shape.y); return; }

  uiSay(LINE(100), UI_AS(UI_LEFT, F_H2, C_TEXT), "Not measured yet");
  uiLines(LINE(140), UI_AS(UI_LEFT, F_BIG, C_DIM), uiWord(W_VIB_WHY));
}

static void runPaint(VIBRATION_STATE state)
{
  const SHAPE_INFO * shape = &wifiInfo->shape;
  const char * what = "Saving", * text = "Keep your hands out. Do not switch off.";
  bool front = shape->axis == 'Y', percent = false;

  shakePaint("Vibration test", front, state == VIBRATION_STOPPING);

  if (state == VIBRATION_STOPPING) { what = "Please wait"; text = "It may finish the way to its start first."; }
  else if (state == VIBRATION_STARTING) what = "The test begins";
  else if (vibrationInDoubt()) { what = "No answer"; text = "The head may still shake. Press Stop, or wait."; }
  else
  {
    percent = true;
    if (shape->state == SHAPE_HOMING) what = "Going to its start";
    if (shape->state == SHAPE_SHAKING) what = front ? "Front and back" : "Left and right";
    if (shape->state == SHAPE_THINKING) what = "Calculating";
    uiTextF(238, 142, 226, UI_LEFT | UI_TABULAR, F_H1, C_ICE, "%u %%", shape->percent);
    uiBar(16, 264, 304, 16, shape->percent * 10, C_ICE);
  }

  uiSay(RIGHT(88), BIG_B, what);
  uiLines(percent ? RIGHT(180) : RIGHT(122), SECOND, text);
}

static void endPaint(void)
{
  const VIBRATION_RESULT * result = vibrationEnd();
  const char * title = "Not measured";
  uint8_t text;

  uiTwo(ID_AGAIN, I_NONE, "Again", ID_DONE, I_NONE, "Done");

  switch (result->end)
  {
    case VIBRATION_END_DONE:
      uiHead(UI_NONE, "Measured and saved", true);
      valuesPaint(result->x, result->y);
      uiSay(LINE(224), SECOND, uiWord(result->code == SHAPE_CODE_NOQUICK ? W_VIB_UNSURE : W_VIB_GOOD));
      return;

    case VIBRATION_END_STOPPED:
      title = "Stopped";
      text = result->late ? W_VIB_LATE : W_VIB_STOPPED;
      break;

    case VIBRATION_END_FAILED:
      text = codeText(result->code);
      if (result->code == SHAPE_CODE_HOT) uiTextF(16, 176, 448, UI_LEFT, F_BIG_B, C_HOT, "Nozzle %d\xC2\xB0, bed %d\xC2\xB0", heatGetCurrentTemp(NOZZLE0), heatGetCurrentTemp(BED));
      break;

    case VIBRATION_END_NOSTART:     text = W_VIB_NOSTART; break;
    case VIBRATION_END_INTERRUPTED: text = W_VIB_RESTARTED; break;
    default:                        text = W_VIB_ENDED; break;
  }

  uiHead(UI_NONE, title, true);
  uiLines(LINE(100), BIG, uiWord(text));
}

static void vibPaint(void)
{
  VIBRATION_STATE state = vibrationState();

  if (state == VIBRATION_ASK) askPaint();
  else if (state == VIBRATION_ENDED) endPaint();
  else if (state != VIBRATION_CLOSED) runPaint(state);
}

static void vibTap(uint8_t id, UI_EVENT event)
{
  static const UI_ASK ask = {"Is the bed empty?", "The head shakes and gets loud, about 7 minutes. Stay nearby.", "Not yet", NULL, "Start", UI_PANEL, I_NONE};

  switch (id)
  {
    case ID_HAND:  uiOpen(PAGE_SHAPE); break;
    case ID_STOP:  vibrationStop(); break;
    case ID_AGAIN: vibrationAgain(); break;
    case ID_EMERGENCY: askEmergency(); break;
    case ID_START: if (uiAsk(&ask) == UI_ASK_RIGHT && !whyNot()) vibrationStart(); break;

    default:
      vibrationClose();
      CLOSE_MENU();
  }
}

static void vibTick(void)
{
  static VIBRATION_STATE was;
  VIBRATION_STATE state = vibrationState();

  if (state == VIBRATION_CLOSED) { CLOSE_MENU(); return; }

  if (PI_CURVES && state == VIBRATION_ENDED && was != state)
  {
    piCurveReady[0] = false;  // they are of the test before
    piWantCurves();
  }
  was = state;

  // everything that the page shows, mixed into one number
  uint32_t sum = state | stopIsSlow(state == VIBRATION_STOPPING) << 3 | vibrationInDoubt() << 4 | hasCurves() << 5 | wifiLinkShapeLink() << 6;

  if (state == VIBRATION_ENDED) sum += heatGetCurrentTemp(NOZZLE0) << 20 | heatGetCurrentTemp(BED) << 10;
  for (uint8_t i = 0; i < sizeof(SHAPE_INFO); i++) sum = sum * 31 + ((const uint8_t *) &wifiInfo->shape)[i];
  UI_WATCH(sum, 0, 0, LCD_WIDTH, LCD_HEIGHT);
}

void page_VIB(void)
{
  static const UI_PAGE p = {vibPaint, vibTap, vibTick};

  if (!uiMayOpen(PAGE_VIB)) return;

  vibrationOpen(freePrinter);
  if (PI_CURVES) piWantCurves();
  uiRun(&p);
  if (!uiInStack(PAGE_VIB)) vibrationClose();  // another page took its place. This also ends a test
}

//
// SHAPE: without a sensor. The printer goes through all tones, and one looks and listens when it is worst
//

enum { H_FROM, H_TO, H_STRENGTH, H_HOLD, H_TIME, H_COUNT };

static const struct { const char * name, * help, * unit; int16_t min, max, step, normal; } handRows[H_COUNT] = {
  {"From", "", "Hz", 5, 50, 1, 5}, {"Up to", "", "Hz", 60, 200, 5, 100}, {"Strength", "", "", 10, 60, 5, 60},
  {"Hold each tone", "Swings of one tone", "", 1, 8, 1, 5}, {"Time for double", "Seconds from 20 to 40 Hz", "s", 20, 60, 5, 40}};

static int16_t handValue[H_COUNT] = {5, 100, 60, 5, 40};

static struct { uint32_t since; uint16_t worst, seconds; uint8_t axis; bool shakes, ends, answered, unknown; } hand;  // worst: Hz, 0: not pressed

// 2 ^ (t / time) x from, as rtg does it (resonance_generator.cpp). The part between two octaves is a parabola, wrong by less than 1 %
static float toneAt(uint32_t ms)
{
  uint32_t octave = handValue[H_TIME] * 1000;
  float f = handValue[H_FROM], x;

  for (; ms >= octave; ms -= octave) f *= 2;
  x = (float) ms / octave;
  return f * (1 + x * (0.6565f + 0.3435f * x));
}

static uint16_t handSeconds(void)
{
  uint16_t s = 0;

  while (toneAt(s * 1000) < handValue[H_TO]) s++;
  return s;
}

static uint16_t toneNow(void)
{
  float f = toneAt(OS_GetTimeMs() - hand.since);

  return f < handValue[H_TO] ? (uint16_t) (f + 0.5f) : handValue[H_TO];
}

static const char * handNext(uint8_t step)
{
  static char line[48];

  if (step == 0)
  {
    sprintf(line, "M495 %c F%d T%d O%d A%d C%d S", 'X' + hand.axis, handValue[H_FROM], handValue[H_TO], handValue[H_TIME], handValue[H_STRENGTH], handValue[H_HOLD]);
    return line;
  }

  hand.shakes = false;
  hand.ends = true;
  if (step == 1) return "M496";  // only its answer proves that nothing shakes any more

  if (!hand.answered) { uiShowProblem(8, ""); uiJobFail(); }
  return NULL;
}

static bool handLine(const char * line)
{
  if (strstr(line, "Resonance Test aborted") || strstr(line, "Resonance Test to abort")) hand.answered = true;
  if (!strstr(line, "Unknown command")) return strncmp(line, "Error:", 6) != 0;

  hand.unknown = true;
  return false;
}

// after its "ok" Marlin shakes in the background
static bool handMore(void)
{
  if (hand.ends) return false;
  if (!hand.shakes) { hand.shakes = true; hand.since = OS_GetTimeMs(); }
  return OS_GetTimeMs() - hand.since < (hand.seconds + 5) * 1000UL;
}

static void handEnd(uint8_t how)
{
  if (how != UI_END_FOREIGN && how != UI_END_HALTED)
  {
    if (!hand.answered) storeCmd("M496\n");  // it went wrong while it homed: maybe it shakes all the same
    printGuardFreeHead();                    // R3: the head is held after such a test
    if (!hand.answered && hand.since) uiTell(I_WARN_38, "Does it still shake?", "The printer did not confirm that it has stopped. If it still shakes, switch it off.");  // the page of E8 closes with the next temperature
  }
  else if (how == UI_END_FOREIGN) printGuardCheckSeen();  // a print has begun. If it is stopped before it has homed, the head must not park
  if (hand.unknown) uiTell(I_INFO_38, "Not possible", uiWord(W_HAND_UNKNOWN));
}

static const UI_JOB handJob = {NULL, NULL, handNext, handLine, handMore, handEnd, NULL, UI_STOP_M496, NULL, NULL};

static void handPaint(void)
{
  bool stops = uiJobStopping();

  shakePaint(hand.axis ? "Front and back" : "Left and right", hand.axis, stops);

  if (stops || !hand.shakes) { uiLines(RIGHT(92), BIG, stops ? uiJobStopText() : "It finds its start first. Keep your hands out."); return; }

  uint16_t tone = toneNow();
  bool possible = tone >= 20 && tone <= 100;  // what "Calm X" takes

  uiSay(RIGHT(84), SECOND, "Now about");
  uiTextF(238, 132, 226, UI_LEFT | UI_TABULAR, F_H1, C_TEXT, "%u Hz", tone);
  uiLines(RIGHT(168), SECOND, uiWord(!possible ? W_HAND_NOT : hand.worst ? W_HAND_AGAIN : W_HAND_PRESS));
  if (hand.worst) uiTextF(238, 222, 226, UI_LEFT, F_BODY_B, C_ICE, "Worst at %u Hz", hand.worst);
  uiPut(ID_WORST, UI_AT(16, 240, 304, 64), possible ? UI_SUN : UI_SUN | UI_OFF, "Now it is worst");
}

static void handTap(uint8_t id, UI_EVENT event)
{
  if (id == ID_STOP) uiJobStop();
  else if (id == ID_EMERGENCY) askEmergency();
  else if (hand.shakes) hand.worst = toneNow();
  uiDirtyAll();
}

static void handTick(void)
{
  if (!uiJobRuns()) { CLOSE_MENU(); return; }

  LCD_WAKE();
  UI_WATCH(uiJobStopping() | stopIsSlow(uiJobStopping()) << 1 | (hand.shakes ? toneNow() << 2 : 0), 0, 0, LCD_WIDTH, LCD_HEIGHT);
}

static void changeHand(void)
{
  char text[H_COUNT][32];
  const char * items[H_COUNT];

  for (uint8_t i = 0; i < H_COUNT; i++)
  {
    sprintf(text[i], "%s: %d%s%s", handRows[i].name, handValue[i], handRows[i].unit[0] ? " " : "", handRows[i].unit);
    items[i] = text[i];
  }

  int8_t i = uiSheet("Test by hand", items, H_COUNT, -1);
  int32_t v;

  if (i < 0) return;
  v = handValue[i];
  if (uiNumber(handRows[i].name, handRows[i].help, handRows[i].unit, 0, handRows[i].min, handRows[i].max, handRows[i].step, handRows[i].normal, &v)) handValue[i] = v;
}

static void takeWorst(void)
{
  char question[40];

  sprintf(question, "Calm %u Hz from now on?", hand.worst);
  if (uiAsk(&(UI_ASK) {question, "Then print something with corners. Save it if they are cleaner.", "No", NULL, "Yes", UI_PANEL, I_NONE}) == UI_ASK_RIGHT) uiSet(uiRow(hand.axis ? "M593 Y F" : "M593 X F"), hand.worst * 10);
}

static void handStart(void)
{
  static const UI_PAGE p = {handPaint, handTap, handTick};
  UI_ANSWER a;

  memset(&hand, 0, sizeof(hand));
  hand.axis = uiListRow;

  do
  {
    char text[80];

    hand.seconds = handSeconds();
    sprintf(text, "It gets loud for about %u minutes. Watch when it shakes most.", (hand.seconds + 30) / 60);
    a = uiAsk(&(UI_ASK) {"Is everything tight?", text, "Not yet", "Change", "Start", UI_PANEL, I_NONE});
    if (a == UI_ASK_MIDDLE) changeHand();
  } while (a == UI_ASK_MIDDLE && uiShows(PAGE_SHAPE));

  if (a != UI_ASK_RIGHT || !uiJobStart(&handJob)) return;

  uiOver(&p);
  uiJobStop();  // only if something has closed the page. Else it has ended
  if (hand.worst && uiShows(PAGE_SHAPE)) takeWorst();
}

void page_SHAPE(void)
{
  static const char help[] = "Takes 3 minutes and is loud";
  static const UI_ACTION actions[] = {{"Shake left and right", help, F_CONFIRM | F_NOPRINT, handStart}, {"Shake front and back", help, F_CONFIRM | F_NOPRINT, handStart}};
  static const UI_LIST list = {PAGE_SHAPE, actions, COUNT(actions)};

  uiListPage(&list);
}
