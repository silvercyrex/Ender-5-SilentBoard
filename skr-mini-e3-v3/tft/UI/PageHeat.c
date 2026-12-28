// Heat: one tap for each filament, both heaters with their curve, tuning. See design/parts/5.md, 5.11 and 5.12, and 6.md, 6.4
#include "PageFilament.h"
#include "ui_kit.h"
#include "ui_frame.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "includes.h"
#include "PrintGuard.h"

#define DEG "\xC2\xB0"

static const uint8_t heater[2] = {NOZZLE0, BED};

//
// Heat that was switched on here and forgotten. Marlin only switches the nozzle off, and only after 10 minutes, the bed would stay warm
//

#define FORGOTTEN_MS (30 * 60000UL)

static uint32_t heatSince = 0;  // the last time somebody wanted heat on WARMUP or HEAT. 0: it is not from here

static void setHeat(uint8_t i, int16_t goal)
{
  uiTarget(heater[i], goal);
  heatSince = MAX(OS_GetTimeMs(), 1);
}

static void allOff(void)
{
  uiTarget(NOZZLE0, 0);
  uiTarget(BED, 0);
  fanSetTargetSpeed(0, 0);
  heatSince = 0;
}

void uiHeatForgotten(void)
{
  flowForget();
  if (!heatSince) return;

  if (isPrinting() || uiHalted()) heatSince = 0;  // the heat belongs to the print now
  else if (uiPrinterInUse() || printGuardPrinterWorks()) heatSince = MAX(OS_GetTimeMs(), 1);
  else if (OS_GetTimeMs() - heatSince >= FORGOTTEN_MS)
  {
    allOff();
    uiNotice(I_COOL_28, C_ICE, "Cooled down to be safe");
    uiMessage(UI_FROM_SCREEN, "Cooled down to be safe.");
  }
}

//
// WARMUP
//

enum { WARMUP_BACK = 1, WARMUP_COOL, WARMUP_KIND = 10 };

static void warmupPaint(void)
{
  char t[20];
  int16_t goal[2] = {heatGetTargetTemp(NOZZLE0), heatGetTargetTemp(BED)};
  bool fresh = printGuardTempIsFresh();

  uiHead(WARMUP_BACK, uiPageTitle(PAGE_WARMUP), true);
  for (uint8_t i = 0; i < 3; i++)
  {
    kindHeat(t, sizeof(t), i);
    kindCard(WARMUP_KIND + i, i, 56, goal[0] == uiPrefs.kind[i].nozzle && goal[1] == uiPrefs.kind[i].bed, F_BODY, t);
  }

  for (uint8_t i = 0; i < 2 && fresh; i++)
  {
    int16_t is = heatGetCurrentTemp(heater[i]);

    uiText(16, 264 + 30 * i, 70, UI_LEFT, F_BODY, C_DIM, i ? "Bed" : "Nozzle");
    heatText(t, sizeof(t), is, goal[i]);
    uiText(92, 264 + 30 * i, 220, UI_LEFT | UI_TABULAR, F_BODY_B, is >= (i ? 40 : 50) ? C_HOT : C_TEXT, t);
  }
  if (!fresh) uiText(16, 279, 300, UI_LEFT, F_BODY, C_DIM, "Temperature unknown");

  uiButton(WARMUP_COOL, 336, 240, 128, 64, UI_PANEL | (goal[0] || goal[1] ? 0 : UI_OFF), I_NONE, F_BIG_B, "Cool down");
}

static void warmupTap(uint8_t id, UI_EVENT event)
{
  if (id == WARMUP_BACK) { CLOSE_MENU(); return; }
  if (id == WARMUP_COOL) { allOff(); return; }

  setHeat(0, uiPrefs.kind[id - WARMUP_KIND].nozzle);
  setHeat(1, uiPrefs.kind[id - WARMUP_KIND].bed);
}

static void warmupTick(void)
{
  UI_WATCH(heatGetTargetTemp(NOZZLE0) * 1000 + heatGetTargetTemp(BED) + printGuardTempIsFresh() * 1000000, 0, 56, LCD_WIDTH, 264);
  UI_WATCH(heatGetCurrentTemp(NOZZLE0) * 1000 + heatGetCurrentTemp(BED), 16, 240, 310, 64);
}

void page_WARMUP(void)
{
  static const UI_PAGE p = {warmupPaint, warmupTap, warmupTick};

  if (uiMayOpen(PAGE_WARMUP)) uiRun(&p);
}

//
// HEAT
//

enum { HEAT_BACK = 1, HEAT_LESS, HEAT_MORE, HEAT_OFF, HEAT_TYPE, HEAT_LINE = 10 };  // + LINE for the bed

static const uint8_t most[2] = {FRAME_MAX_NOZZLE, FRAME_MAX_BED};
static struct { int16_t goal[2]; uint32_t changed[2]; } h;  // changed: not sent yet. While somebody holds + only the last value goes out. 0: sent

static void heatPaint(void)
{
  char t[12];

  uiHead(HEAT_BACK, uiPageTitle(PAGE_HEAT), true);
  uiHeatChart();

  for (uint8_t i = 0; i < 2; i++)
  {
    int16_t y = 186 + 62 * i, base = y + 37;
    uint8_t id = i * HEAT_LINE;

    uiText(16, base, 78, UI_LEFT, F_BIG_B, C_TEXT, i ? "Bed" : "Nozzle");
    snprintf(t, sizeof(t), printGuardTempIsFresh() ? "%d" DEG : "-", heatGetCurrentTemp(heater[i]));
    uiText(100, base, 76, UI_LEFT | UI_TABULAR, F_VALUE, i ? C_LILAC : C_HOT, t);
    uiButton(id + HEAT_LESS, 180, y, 68, 56, UI_PANEL | UI_REPEAT | (h.goal[i] ? 0 : UI_OFF), I_MINUS_28, F_BIG_B, NULL);
    uiCard(id + HEAT_TYPE, 254, y, 66, 56, UI_PLAIN);
    if (h.goal[i]) snprintf(t, sizeof(t), "%d" DEG, h.goal[i]); else strcpy(t, "off");
    uiText(254, base, 66, UI_CENTER | UI_TABULAR, F_BIG_B, h.goal[i] ? C_TEXT : C_DIM, t);
    uiButton(id + HEAT_MORE, 326, y, 68, 56, UI_PANEL | UI_REPEAT | (h.goal[i] < most[i] ? 0 : UI_OFF), I_PLUS_28, F_BIG_B, NULL);
    uiButton(id + HEAT_OFF, 400, y, 64, 56, UI_PANEL | (h.goal[i] ? 0 : UI_OFF), I_NONE, F_BODY_B, "Off");
  }
}

static void heatTap(uint8_t id, UI_EVENT event)
{
  if (id == HEAT_BACK) { CLOSE_MENU(); return; }

  uint8_t i = id > HEAT_LINE;
  int32_t v = h.goal[i];

  switch (id % HEAT_LINE)
  {
    case HEAT_LESS: v = v > (i ? 30 : 100) ? v - 5 : 0; break;
    case HEAT_MORE:
    { // from "off" at once to what the filament needs
      const UI_KINDDATA * k = &uiPrefs.kind[MAX(uiPrefs.kindIn, 0)];

      v = v ? MIN(v + 5, most[i]) : i ? k->bed : k->nozzle;
      break;
    }
    case HEAT_OFF:  v = 0; break;
    case HEAT_TYPE: if (!uiPad(i ? "Bed" : "Nozzle", DEG, 0, 0, most[i], false, &v)) return; break;
  }

  h.goal[i] = v;
  h.changed[i] = MAX(OS_GetTimeMs(), 1);
  uiDirty(180, 186 + 62 * i, 284, 56);
}

static void heatTick(void)
{
  UI_WATCH(OS_GetTimeMs() / 2000, 16, 56, 448, 124);  // so often comes a new point

  for (uint8_t i = 0; i < 2; i++)
  {
    static int16_t is[2];
    int16_t now = printGuardTempIsFresh() ? heatGetCurrentTemp(heater[i]) : -1, goal = heatGetTargetTemp(heater[i]);

    if (is[i] != now) { is[i] = now; uiDirty(100, 186 + 62 * i, 76, 56); }

    if (h.changed[i])
    {
      if (OS_GetTimeMs() - h.changed[i] < 300) continue;
      h.changed[i] = 0;
      setHeat(i, h.goal[i]);
    }
    else if (h.goal[i] != goal) { h.goal[i] = goal; uiDirty(180, 186 + 62 * i, 284, 56); }  // somebody else
  }
}

void page_HEAT(void)
{
  static const UI_PAGE p = {heatPaint, heatTap, heatTick};

  if (!uiMayOpen(PAGE_HEAT)) return;

  uiRun(&p);
  for (uint8_t i = 0; i < 2; i++)
  { // the last tap was just now
    if (h.changed[i] && !isPrinting()) setHeat(i, h.goal[i]);
    h.changed[i] = 0;
  }
}

//
// TUNE
//

enum { TUNE_BACK = 1, TUNE_NOZZLE, TUNE_BED, TUNE_LESS, TUNE_MORE, TUNE_START };

static const uint8_t tuneMin[2] = {150, 45}, tuneMax[2] = {220, 100};
static uint8_t tuneAt[2] = {210, 60}, tuneBed = 0, rounds;
static char tuneOld[40];
static bool tooHot;

static void pidText(char * out, uint8_t size)  // "P 21.73, I 1.54, D 76.6"
{
  char code[] = "M301 P", v[12];
  uint8_t n = 0;

  if (tuneBed) code[3] = '4';
  for (uint8_t i = 0; i < 3; i++)
  {
    code[5] = "PID"[i];
    uint8_t row = uiRow(code);

    if (uiValue[row] == UI_UNKNOWN) strcpy(v, "-"); else uiNumberText(v, sizeof(v), uiValue[row], uiRows[row].scale & 15, "");
    n += snprintf(out + n, size - n, "%s%c\xC2\xA0%s", i ? ", " : "", code[5], v);
  }
}

static void tunePaint(void)
{
  char t[40];

  uiHead(TUNE_BACK, uiPageTitle(PAGE_TUNE), true);
  for (uint8_t i = 0; i < 2; i++)
    uiButton(TUNE_NOZZLE + i, 16 + 229 * i, 56, 219, 80, i == tuneBed ? UI_PICK : UI_PANEL, i ? I_BED_38 : I_NOZZLE_38, F_BIG_B, i ? "Bed" : "Nozzle");
  snprintf(t, sizeof(t), "%d" DEG, tuneAt[tuneBed]);
  uiStepper(TUNE_LESS, TUNE_MORE, 146, 56, "At", NULL, t);
  pidText(t, sizeof(t));
  uiText(16, 227, 50, UI_LEFT, F_SMALL, C_DIM, "Now");
  uiText(66, 227, 398, UI_LEFT, F_SMALL, C_DIM, t);
  uiButton(TUNE_START, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, "Start");
}

static const char * tuneNext(uint8_t i)
{
  static char line[28];

  if (i == 0) { rounds = 0; return "M106 S0"; }
  if (i == 1) { snprintf(line, sizeof(line), "M303 E%d S%d C5 U1", -tuneBed, tuneAt[tuneBed]); return line; }
  return i == 2 ? tuneBed ? "M304" : "M301" : NULL;  // the new values
}

static bool tuneLine(const char * line)
{
  if (strstr(line, "bias:")) rounds++;
  if (!strstr(line, "failed!") && strncmp(line, "Error:", 6)) return true;

  tooHot = strstr(line, "too high");
  return false;
}

static uint16_t tuneBar(void) { return rounds * 200; }

static void tuneEnd(uint8_t how)
{
  if (how > UI_END_FAILED) return;

  if (how == UI_END_DONE)
  {
    char t[120], v[40];

    pidText(v, sizeof(v));
    snprintf(t, sizeof(t), "Before: %s.\nNow: %s.", tuneOld, v);
    uiAskLater(&(UI_ASK) {"Keep the new values?", t, "Throw away", NULL, "Keep it", UI_PANEL, I_NONE}, uiUndo, uiSave);
    return;
  }

  uiTarget(NOZZLE0, 0);
  uiTarget(BED, 0);
  uiUndo();  // nothing else was unsaved, see TUNE_START
  if (how == UI_END_FAILED) uiTell(I_WARN_38, "It did not work", tooHot ? "It got too hot. The old values stay." : "It took too long. The old values stay.");
}

static void tuneTap(uint8_t id, UI_EVENT event)
{
  static UI_JOB job = {NULL, "It gets hot and cools down 5 times. Do not touch it.", tuneNext, tuneLine, NULL, tuneEnd, tuneBar, UI_STOP_M108, NULL, NULL};
  uint8_t * at = &tuneAt[tuneBed];
  char t[40];

  switch (id)
  {
    case TUNE_BACK:   CLOSE_MENU(); return;
    case TUNE_NOZZLE:
    case TUNE_BED:    tuneBed = id - TUNE_NOZZLE; break;
    case TUNE_LESS:   *at = MAX(*at - 5, tuneMin[tuneBed]); break;
    case TUNE_MORE:   *at = MIN(*at + 5, tuneMax[tuneBed]); break;

    case TUNE_START:
      snprintf(t, sizeof(t), "Tune the %s at %d" DEG "?", tuneBed ? "bed" : "nozzle", *at);
      if (uiAsk(&(UI_ASK) {t, tuneBed ? "It gets hot and cools down 5 times. About 20\xC2\xA0minutes. The bed must be empty." :
                                        "It gets hot and cools down 5 times. About 6\xC2\xA0minutes. The bed must be empty.", "Back", NULL, "Start", UI_PANEL, I_NONE}) != UI_ASK_RIGHT) break;
      if (!uiSettleChanges() || !uiShows(PAGE_TUNE)) break;  // it ends with M500 or M501
      pidText(tuneOld, sizeof(tuneOld));
      tooHot = false;
      job.title = tuneBed ? "Tuning the bed" : "Tuning the nozzle";
      if (!uiJobStart(&job)) busy();
      break;
  }
  uiDirtyAll();
}

static void tuneTick(void) { UI_WATCH(uiValue[uiRow(tuneBed ? "M304 P" : "M301 P")] + uiReadState(), 16, 206, 448, 26); }

void page_TUNE(void)
{
  static const UI_PAGE p = {tunePaint, tuneTap, tuneTick};

  if (!uiMayOpen(PAGE_TUNE)) return;

  uiRead(PAGE_S_HEAT);
  uiRun(&p);
  uiReadEnd();
}
