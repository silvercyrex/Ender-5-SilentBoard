// Moving by hand. See design/parts/5.md, 5.12
#include "PageFilament.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_printer.h"
#include "includes.h"

enum { MOVE_BACK = 1, MOVE_LEFT, MOVE_RIGHT, MOVE_FRONT, MOVE_REAR, MOVE_UP, MOVE_DOWN, MOVE_HOME, MOVE_MOTORS, MOVE_STEP = 10 };

static const uint16_t steps[] = {10, 100, 1000, 5000};  // hundredths
static uint8_t step = 2;
static bool motorsOff = false;
static struct { int32_t at[3]; bool homed; } m;  // tenths

static void moveRead(void)
{
  m.homed = uiHomed();
  for (uint8_t i = 0; i < 3; i++)
  {
    float v = coordinateGetAxisActual(i) * 10;

    m.at[i] = v + (v < 0 ? -0.5f : 0.5f);
  }
}

static bool bedBlocked(void) { return !m.homed && steps[step] >= 1000; }  // nobody knows how near the nozzle is

static void arrow(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_ICON icon)
{
  uiButton(id, x, y, w, h, UI_PANEL | (id >= MOVE_UP && id <= MOVE_DOWN && bedBlocked() ? UI_OFF : 0), icon, F_BIG_B, NULL);
}

static void movePaint(void)
{
  static const char * const words[] = {"0.1", "1", "10", "50"};
  char t[48], v[3][12];

  for (uint8_t i = 0; i < 3; i++) uiNumberShow(v[i], sizeof(v[i]), m.at[i], 1, "");
  snprintf(t, sizeof(t), "X\xC2\xA0%s  Y\xC2\xA0%s  Z\xC2\xA0%s", v[0], v[1], v[2]);
  uiHeadText(MOVE_BACK, uiPageTitle(PAGE_MOVE), m.homed ? t : "Its place is not known");

  arrow(MOVE_REAR, 121, 56, 98, 56, I_UP_32);
  arrow(MOVE_LEFT, 16, 119, 98, 56, I_LEFT_32);
  arrow(MOVE_HOME, 121, 119, 98, 56, I_HOME_32);
  arrow(MOVE_RIGHT, 226, 119, 98, 56, I_RIGHT_32);
  arrow(MOVE_FRONT, 121, 182, 98, 56, I_DOWN_32);

  arrow(MOVE_UP, 340, 56, 124, 74, I_UP_32);  // the arrow shows where the bed goes
  uiText(340, 155, 124, UI_CENTER, F_BODY_B, bedBlocked() ? C_DIM : C_TEXT, bedBlocked() ? "Use step 1" : "Bed");
  arrow(MOVE_DOWN, 340, 164, 124, 74, I_DOWN_32);

  uiTextBox(16, 271, 50, 22, 2, UI_LEFT, F_SMALL, C_DIM, "Step\nmm");
  for (uint8_t i = 0; i < 4; i++) uiButton(MOVE_STEP + i, 72 + 63 * i, 248, 57, 56, i == step ? UI_PICK : UI_PANEL, I_NONE, F_BIG_B, words[i]);
  uiButton(MOVE_MOTORS, 324, 248, 140, 56, UI_PANEL, I_NONE, F_BODY_B, motorsOff ? "Motors on" : "Motors off");
}

static uint8_t where;
enum { GO_ALL, GO_X, GO_Y, GO_Z, GO_PARK };

static const char * goNext(uint8_t i)
{
  static const char * const one[] = {"G28", "G28 X", "G28 Y", "G28 Z", "G27 P2"};

  if (where >= GO_Z && !m.homed)
  { // Marlin refuses both before X and Y have found their start
    if (i == 0) return "G28";
    return i == 1 && where == GO_PARK ? one[GO_PARK] : NULL;
  }
  return i == 0 ? one[where] : NULL;
}

static void moveTap(uint8_t id, UI_EVENT event)
{
  static const UI_JOB job = {"The head moves", "Keep your hands out.", goNext, NULL, NULL, NULL, NULL, UI_STOP_MOVE, NULL, NULL};
  static const char * const items[] = {"Everything home", "Left and right", "Front and back", "Bed", "Park at the back"};
  static const struct { char axis; int8_t way; } way[] = {{'X', -1}, {'X', 1}, {'Y', -1}, {'Y', 1}, {'Z', -1}, {'Z', 1}};  // from MOVE_LEFT on. Z up: the bed goes up, to the nozzle
  bool good = true;
  int8_t i;

  if (id == MOVE_BACK) { CLOSE_MENU(); return; }

  if (id >= MOVE_STEP) step = id - MOVE_STEP;
  else if (id == MOVE_MOTORS)
  {
    good = uiSend(motorsOff ? "M17" : "M84") == UI_SENT;
    if (good) motorsOff = !motorsOff;
  }
  else if (id == MOVE_HOME)
  {
    i = uiSheet("Go where?", items, COUNT(items), -1);
    if (i < 0) return;
    where = i;
    good = uiJobStart(&job);
    if (good) motorsOff = false;
  }
  else
  {
    char axis = way[id - MOVE_LEFT].axis;

    good = uiMove(axis, (int32_t) way[id - MOVE_LEFT].way * steps[step], uiValue[uiRow(axis == 'Z' ? "@speed_z" : "@speed_xy")] * 60);
    if (good) motorsOff = false;
  }

  if (!good) busy();
  uiDirtyAll();
}

static void moveTick(void)
{
  __typeof__(m) before = m;

  coordinateQuery(1);
  moveRead();
  if (memcmp(&before, &m, sizeof(m))) uiDirty(150, 0, 330, 56);
  if (before.homed != m.homed) uiDirty(340, 56, 124, 182);
}

void page_MOVE(void)
{
  static const UI_PAGE p = {movePaint, moveTap, moveTick};

  if (!uiMayOpen(PAGE_MOVE)) return;

  moveRead();
  uiRun(&p);
  if (!isPrinting()) coordinateQueryTurnOff();  // a print wants the reports
}
