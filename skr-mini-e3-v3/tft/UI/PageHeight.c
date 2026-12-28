// Nozzle height, bed screws, sensor. See design/parts/6.md, 6.1, 6.3 and 6.8
#include "PageBed.h"
#include "ui_frame.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "includes.h"

//
// HEIGHT: the number, and the wizard with a sheet of paper
//

enum { HEIGHT_BACK = 1, HEIGHT_TYPE, HEIGHT_PAPER, HEIGHT_STOP, HEIGHT_NEXT, HEIGHT_UP, HEIGHT_DOWN, HEIGHT_STEP };  // STEP and the two behind it
enum { H_NUMBER, H_READY, H_HOMES, H_PAPER, H_RIGHT };

#define AWAY "!9uHB"    // up, home, the map as before. Also after Stop
#define PAPER_FROM 200  // the nozzle begins 2 mm over the bed, because the old number may be wrong

static const uint8_t steps[] = {100, 10, 5};  // hundredths

static struct { uint8_t page, step; int16_t sum; int32_t old; } h;  // sum: of all steps, down is minus

static uint8_t heightRow(void) { return uiRow("M851 Z"); }
static int32_t heightNew(void) { return h.old + PAPER_FROM + h.sum; }

static void heightGo(uint8_t page)
{
  h.page = page;
  uiDirtyAll();
}

// a step of a wizard while the printer moves
static void movesPaint(uint8_t step, const char * title, const char * text)
{
  bool stops = uiJobStopping();

  uiStepPage(stops ? "Stopping" : title, 4, step, ART_HEIGHT_HOME, stops ? uiJobStopText() : text);
  if (!stops) uiStopButton(HEIGHT_STOP);
}

static void heightPaint(void)
{
  char t[80], n[16];

  switch (h.page)
  {
    case H_NUMBER:
    {
      int32_t v = uiValue[heightRow()];
      UI_KIND off = v == UI_UNKNOWN ? UI_OFF : 0;

      if (off) strcpy(n, uiReadState() == UI_READ_DONE ? "-" : "..."); else uiNumberShow(n, sizeof(n), v, 2, "mm");
      uiHead(HEIGHT_BACK, "Nozzle height", true);
      uiSay(UI_AT(16, 118, 448, 0), UI_AS(UI_CENTER, F_H1, C_TEXT), n);
      uiTextBox(16, 158, 448, 28, 2, UI_CENTER, F_BIG, C_DIM, "How far the nozzle is below the point where the sensor switches.");
      uiPut(HEIGHT_TYPE, UI_AT(16, 240, 180, 64), UI_PANEL | off, "Type it");
      uiPut(HEIGHT_PAPER, UI_AT(212, 240, 252, 64), UI_SUN | off, "Set it with paper");
      break;
    }

    case H_READY:
      uiStepPage("Get ready", 4, 0, ART_HEIGHT_READY, "Clean the nozzle. Empty the bed. Take a sheet of normal paper.");
      uiTwo(HEIGHT_STOP, I_STOP_28, "Stop", HEIGHT_NEXT, I_NONE, "Go on");
      break;

    case H_HOMES:
      movesPaint(1, "It finds its start", "Keep your hands out.");
      break;

    case H_PAPER:
      uiHead(UI_NONE, "Paper under the nozzle", true);
      uiSteps(4, 2);
      uiArt(16, 76, ART_HEIGHT_PAPER);
      uiTextBox(182, 96, 282, 27, 2, UI_LEFT, F_BIG, C_TEXT, "Keep sliding the paper. Press Closer until it rubs.");
      if (h.sum) uiNumberShow(n, sizeof(n), heightNew(), 2, "mm"); else strcpy(n, "-");
      uiSay(UI_AT(182, 146, 170, 0), UI_AS(UI_LEFT, F_SMALL, C_DIM), "New number");
      uiSay(UI_AT(182, 172, 170, 0), UI_AS(UI_LEFT | UI_TABULAR, F_VALUE, C_TEXT), n);
      uiSay(UI_AT(334, 172, 130, 0), UI_AS(UI_RIGHT, F_SMALL, C_DIM), "Step in mm");

      for (uint8_t i = 0; i < COUNT(steps); i++)
      {
        static const char * const words[] = {"1", "0.1", "0.05"};

        uiPut(HEIGHT_STEP + i, UI_AT(16 + 100 * i, 180, 92, 52), i == h.step ? UI_PICK : i == 0 && h.sum <= -100 ? UI_PANEL | UI_OFF : UI_PANEL, words[i]);
      }

      uiPut(HEIGHT_NEXT, UI_AT(316, 180, 148, 52), UI_PANEL | UI_WITH(I_CHECK_28), "It rubs");
      uiPut(HEIGHT_STOP, UI_AT(16, 240, 128, 64), UI_PANEL | UI_WITH(I_STOP_28), "Stop");
      uiPut(HEIGHT_UP, UI_AT(154, 240, 150, 64), UI_PANEL, "Away");  // no arrows: the bed moves, and it goes the other way
      uiPut(HEIGHT_DOWN, UI_AT(314, 240, 150, 64), UI_SUN, "Closer");
      break;

    case H_RIGHT:
      uiNumberShow(n, sizeof(n), heightNew(), 2, "mm");
      snprintf(t, sizeof(t), "The paper just rubs? The new number is %s.", n);
      uiStepPage("Is it right?", 4, 3, ART_HEIGHT_CHECK, t);
      uiTwo(HEIGHT_UP, I_NONE, "Not yet", HEIGHT_NEXT, I_CHECK_28, "Yes, save");
      break;
  }
}

// ---- the jobs of the wizard

static void homeEnd(uint8_t how)
{
  if (how == UI_END_DONE) heightGo(H_PAPER); else uiWizardEnd(how);
}

static void saveEnd(uint8_t how)
{
  if (how == UI_END_DONE) uiNotice(I_CHECK_28, C_ICE, "Saved");
  if (how == UI_END_FAILED) uiTell(I_WARN_38, "Not saved", "The printer could not store the number. Try again.");
  uiWizardEnd(how);
}

// every way out of the wizard. FOREIGN and HALTED: nothing goes to the printer
static void heightEnd(uint8_t how)
{
  heightGo(H_NUMBER);
  if (mapOn != UI_UNKNOWN && (how == UI_END_STOPPED || how == UI_END_FAILED)) bedBack(AWAY);
}

// ---- buttons

static void __attribute__((noinline)) cannotBe(void) { uiTell(I_WARN_38, "This cannot be right", "Is the sensor on the head tight?"); }

static void heightStep(int16_t by)
{
  char n[12], line[24];
  int16_t sum = h.sum + by;

  if (sum > 100 || sum < -400 || (by < 0 && h.old + PAPER_FROM + sum < uiRows[heightRow()].min))
  {
    cannotBe();
    return;
  }

  uiNumberText(n, sizeof(n), by, 2, "");
  snprintf(line, sizeof(line), "M290 P0 Z%s", n);
  if (uiSend(line) != UI_SENT) return;

  h.sum = sum;
  if (h.step == 0 && sum <= -100) h.step = 1;  // 1 mm more could press the nozzle into the bed
  uiDirty(16, 128, 448, 108);
}

static void heightTap(uint8_t id, UI_EVENT event)
{
  static const BED_JOB home = {NULL, NULL, "?HF9uCd", NULL, NULL, homeEnd};
  // M500 also stores whether the map is on: so it is put back before it. G28 clears the height that M290 has moved, and switches the map on
  static const BED_JOB save = {"Saving it", "The new number is stored. Then it finds its start again.", "!C9uBMHB", NULL, NULL, saveEnd};
  char line[64];

  switch (id)
  {
    case HEIGHT_BACK: CLOSE_MENU(); break;
    case HEIGHT_TYPE: uiEdit(heightRow()); uiDirtyAll(); break;

    case HEIGHT_PAPER:
      if (!uiSettleChanges()) break;
      h.old = uiValue[heightRow()];
      h.sum = 0;
      h.step = 1;
      mapOn = UI_UNKNOWN;
      uiWizardBegin(heightEnd);
      heightGo(H_READY);
      break;

    case HEIGHT_STOP:
      if (h.page == H_HOMES) { uiJobStop(); uiDirtyAll(); } else uiWizardEnd(UI_END_STOPPED);
      break;

    case HEIGHT_NEXT:
      if (h.page == H_READY)
      {
        snprintf(line, sizeof(line), "G1 X%d Y%d F6000", FRAME_CENTRE_X, FRAME_CENTRE_Y);
        if (bedStart(&home, line, -1, -1)) heightGo(H_HOMES);
      }
      else if (h.page == H_RIGHT) { uiCommand(line, heightRow(), heightNew()); bedStart(&save, line, -1, -1); }
      else if (uiAllowed(heightRow(), heightNew())) heightGo(H_RIGHT);
      else cannotBe();
      break;

    case HEIGHT_UP:   if (h.page == H_RIGHT) heightGo(H_PAPER); else heightStep(steps[h.step]); break;
    case HEIGHT_DOWN: heightStep(-steps[h.step]); break;
    default:          h.step = id - HEIGHT_STEP; uiDirty(16, 180, 448, 52); break;
  }
}

static void heightTick(void)
{
  LCD_WAKE();
  UI_WATCH(uiValue[heightRow()], 0, 56, LCD_WIDTH, 264);
  UI_WATCH(uiReadState(), 0, 56, LCD_WIDTH, 264);
}

void page_HEIGHT(void)
{
  static const UI_PAGE p = {heightPaint, heightTap, heightTick};

  if (!uiMayOpen(PAGE_HEIGHT)) return;

  if (!uiWizardOpen()) { h.page = H_NUMBER; uiRead(PAGE_HEIGHT); }  // else a message was on top of a step
  uiRun(&p);
  if (!uiInStack(PAGE_HEIGHT)) { uiReadEnd(); uiWizardEnd(UI_END_STOPPED); }
}

//
// SCREWS: the sensor taps the four corners, and the page tells how far to turn
//

enum { SCREWS_BACK = 1, SCREWS_PAPER, SCREWS_GEAR, SCREWS_STOP = HEIGHT_STOP, SCREWS_MEASURE, SCREWS_NEXT };

const uint8_t corner[4][2] = FRAME_CORNERS;  // front left, front right, back right, back left
static struct { int16_t worst; uint8_t paper; bool known; } s;  // paper: 1 to 8, two rounds with paper. 0: no
const char * const cornerName[] = {"Front left", "Front right", "Back right", "Back left"};

static int16_t screwOff(uint8_t i) { return bedCorner[i] - bedCorner[0]; }

// eighths of a turn, 0: good. Over one turn in quarters
static uint8_t screwTurn(uint8_t i)
{
  int32_t d = ABS(screwOff(i)), n = (d * 8 + uiPrefs.screwPitch * 5) / (uiPrefs.screwPitch * 10);

  if (d <= 50) return 0;
  return n > 8 ? MIN((n + 1) / 2 * 2, 80) : MAX(n, 1);
}

static void cornerPaint(uint8_t i)
{
  bool right = (i == 1 || i == 2), back = i >= 2;
  uint32_t at = UI_AT(right ? 320 : 16, back ? 74 : 174, 144, 0);
  UI_ALIGN side = right ? UI_RIGHT : UI_LEFT;
  uint8_t n = s.known ? screwTurn(i) : 0;
  UI_COL c = !s.known ? C_DIM : n ? C_HOT : C_ICE;
  char t[20] = "OK";

  if (n)
  { // "1 1/4 turns"
    uint8_t k = n >= 8 ? snprintf(t, sizeof(t), "%d ", n / 8) : 0, up = n % 8, down = 8;

    for (; up && up % 2 == 0; up /= 2) down /= 2;
    if (up) k += snprintf(t + k, sizeof(t) - k, "%d/%d ", up, down);
    strcpy(t + k, n > 8 ? "turns" : "turn");
  }

  uiSay(at, UI_AS(side, F_SMALL, C_DIM), cornerName[i]);
  if (s.known) uiSay(at + UI_AT(0, 28, 0, 0), UI_AS(side, F_VALUE, c), t);
  if (n) uiSay(at + UI_AT(0, 52, 0, 0), UI_AS(side, F_BODY_B, c), (screwOff(i) > 0) != uiPrefs.screwOther ? "tighten" : "loosen");
  uiIcon(168 + (right ? 102 : 8), 60 + (back ? 8 : 122), I_KNOB, c);
}

static void paperPaint(void)
{
  uint8_t i = (s.paper - 1) & 3;

  uiTextF(238, 222, 226, UI_LEFT, F_BODY_B, C_DIM, "Round %d of 2", (s.paper + 3) / 4);

  if (uiJobRuns())
  {
    movesPaint(i, "Keep your hands out", "The nozzle goes to the next corner.");
    return;
  }

  uiHead(UI_NONE, cornerName[i], true);
  uiSteps(4, i);
  uiArt(44, 104, ART_HEIGHT_PAPER);
  uiTextBox(238, 98, 226, 29, 4, UI_LEFT, F_BIG, C_TEXT, "Turn this screw until the paper just rubs.");
  uiTwo(SCREWS_STOP, I_STOP_28, "Stop", SCREWS_NEXT, s.paper < 8 ? I_NONE : I_CHECK_28, s.paper < 8 ? "Next corner" : "Done");
}

static void screwsPaint(void)
{
  if (s.paper) { paperPaint(); return; }

  uiHead(SCREWS_BACK, "Bed screws", true);
  uiArt(168, 60, ART_BED_TOP);
  for (uint8_t i = 0; i < 4; i++) cornerPaint(i);
  if (!s.known) uiTextBox(176, 134, 125, 22, 2, UI_CENTER, F_SMALL, C_DIM, "Not measured\nyet");

  uiPut(SCREWS_PAPER, UI_AT(16, 240, 150, 64), UI_PANEL, "With paper");
  uiPut(SCREWS_GEAR, UI_AT(176, 240, 72, 64), UI_PANEL | UI_WITH(I_GEAR_28), NULL);
  uiPut(SCREWS_MEASURE, UI_AT(258, 240, 206, 64), UI_SUN, s.known ? "Measure again" : "Measure");
}

static void otherWay(void) { uiPrefs.screwOther = !uiPrefs.screwOther; uiPrefsChanged(); uiDirtyAll(); }
static void openMap(void)  { uiOpen(PAGE_MAP); }

static void measureEnd(uint8_t how)
{
  static const UI_ASK worse = {"It got worse. Is it the other way round?", "", "No", NULL, "Yes", UI_PANEL, I_NONE};
  static const UI_ASK level = {"The bed is level", "Now measure the bed map.", "Later", NULL, "Open it", UI_PANEL, I_NONE};
  int16_t before = s.worst;

  s.known = (how == UI_END_DONE);
  s.worst = 0;
  for (uint8_t i = 1; i < 4; i++) s.worst = MAX(s.worst, ABS(screwOff(i)));

  if (!s.known) s.worst = 0;
  else if (before && s.worst > before + 50)
    uiAskLater(&worse, NULL, otherWay);
  else if (s.worst <= 50)
    uiAskLater(&level, NULL, openMap);
}

// ---- the same with a sheet of paper, without the sensor

static void cornerEnd(uint8_t how)
{
  if (how != UI_END_DONE) uiWizardEnd(how);
  uiDirtyAll();
}

static void paperEnd(uint8_t how)
{
  s.paper = 0;
  uiDirtyAll();
  if (how <= UI_END_FAILED && mapOn != UI_UNKNOWN) bedBack(AWAY);
}

static void paperGo(uint8_t paper)
{
  static BED_JOB job = {NULL, NULL, NULL, NULL, NULL, cornerEnd};
  const uint8_t * c = corner[(paper - 1) & 3];
  uint8_t before = s.paper;
  char line[24];

  snprintf(line, sizeof(line), "G1 X%d Y%d F6000", c[0], c[1]);
  job.plan = before ? "9zCP" : "?HF9zCP";
  if (!bedStart(&job, line, -1, -1)) return;
  s.paper = paper;
  if (before == 0) uiWizardBegin(paperEnd);
  uiDirtyAll();
}

static void screwsGear(void)
{
  static const char * const items[] = {"Pitch 0.7 mm (M4)", "Pitch 0.8 mm (M5)", "Pitch 0.5 mm (M3)", "Turn the other way"};
  static const uint8_t pitch[] = {70, 80, 50};
  int8_t i = 0;

  while (i < 3 && pitch[i] != uiPrefs.screwPitch) i++;
  i = uiSheet("Screws of the bed", items, 4, i < 3 ? i : -1);
  if (i < 0) return;
  if (i == 3) { otherWay(); return; }
  uiPrefs.screwPitch = pitch[i];
  uiPrefsChanged();
}

static void screwsTap(uint8_t id, UI_EVENT event)
{
  static const BED_JOB measure = {"Measuring the corners", "A small pin taps the bed. Keep your hands out.", "?H5678xKB", "B", bedArt, measureEnd};  // G30 switches the map off

  switch (id)
  {
    case SCREWS_BACK: CLOSE_MENU(); break;
    case SCREWS_GEAR: screwsGear(); uiDirtyAll(); break;
    case SCREWS_MEASURE: bedStart(&measure, "", -1, -1); break;

    case SCREWS_PAPER:
      mapOn = UI_UNKNOWN;
      s.known = false;
      paperGo(1);
      break;

    case SCREWS_NEXT: if (s.paper < 8) paperGo(s.paper + 1); else uiWizardEnd(UI_END_DONE); break;
    case SCREWS_STOP: if (uiJobRuns()) { uiJobStop(); uiDirtyAll(); } else uiWizardEnd(UI_END_STOPPED); break;
  }
}

void page_SCREWS(void)
{
  static const UI_PAGE p = {screwsPaint, screwsTap, NULL};

  if (!uiMayOpen(PAGE_SCREWS)) return;

  uiRun(&p);
  if (!uiInStack(PAGE_SCREWS)) { uiWizardEnd(UI_END_STOPPED); s.known = false; s.worst = 0; }
}

//
// SENSOR: rows, and the test that taps one place again and again
//

static void sensorTested(uint8_t how)
{
  if (how == UI_END_DONE)
    bedTell(bedValue <= 50 ? I_NONE : I_WARN_38, bedValue <= 20 ? "Good" : bedValue <= 50 ? "Just good enough" : "Not good", bedValue <= 50 ? "The spread is %s." : "The spread is %s. Is the sensor tight and clean?", bedValue);
}

static void sensorRepeat(void)
{
  static const BED_JOB test = {"Testing the sensor", "It taps the same place again and again.", "?HCKB", "B", bedArt, sensorTested};
  char text[50];
  int32_t n = 10;
  UI_ANSWER a;

  do
  {
    snprintf(text, sizeof(text), "The sensor taps the same place %d times.", (int) n);
    a = bedEmpty(text, "Other", "Start");
    if (a == UI_ASK_MIDDLE) uiPad("How many times?", "", 0, 4, 50, false, &n);
  }
  while (a == UI_ASK_MIDDLE);

  if (a != UI_ASK_RIGHT) return;
  snprintf(text, sizeof(text), "M48 P%d X%d Y%d V2", (int) n, FRAME_CENTRE_X, FRAME_CENTRE_Y);  // V2: it counts aloud
  bedStart(&test, text, -1, -1);
}

static void sensorSelf(void)
{
  static const BED_JOB self = {"Self test", "The pin goes out and in until you stop it.", "s", "r", NULL, NULL};

  bedStart(&self, "", -1, -1);
}

static void sensorSend(void)
{
  static const char * const commands[] = {"M401 R1", "M402 R1", NULL, "M280 P0 S160"};

  uiSend(commands[uiListRow]);
}

static void sensorModes(void)
{
  static const char * const items[] = {"Switch mode", "Remember the mode", "5 volt mode", "Open drain mode"};
  static const uint8_t code[] = {60, 130, 140, 150};
  char line[16];
  int8_t i = uiSheet("Sensor modes", items, 4, -1);

  if (i < 0) return;
  if (i > 0 && uiAsk(&(UI_ASK) {items[i], "Only for another make of sensor. A wrong mode can damage the printer board.", "Set it", NULL, "Back", UI_REDBUTTON, I_WARN_38}) != UI_ASK_LEFT) return;
  snprintf(line, sizeof(line), "M280 P0 S%d", code[i]);
  uiSend(line);
}

void page_SENSOR(void)
{
  static const UI_ACTION actions[] = {
    {"Pin out", "The small pin comes out", F_NOPRINT, sensorSend},
    {"Pin in", "", F_NOPRINT, sensorSend},
    {"Self test", "The pin moves until you stop it", F_NOPRINT, sensorSelf},
    {"Reset", "When its light blinks", F_NOPRINT, sensorSend},
    {"More sensor modes", "For another make of sensor", F_NOPRINT, sensorModes},
    {"Repeat test", "Taps one place, shows the spread", F_NOPRINT, sensorRepeat}};
  static const UI_LIST list = {PAGE_SENSOR, actions, COUNT(actions)};

  uiListPage(&list);
}
