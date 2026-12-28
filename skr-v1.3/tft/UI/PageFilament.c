// Filament: which one goes in, change it, the three kinds, push by hand, measure the extruder. See design/parts/6.md, 6.5 and 6.6
#include "PageFilament.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "includes.h"

#define DEG "\xC2\xB0"

void busy(void) { uiNotice(I_INFO_28, C_SUN, "The printer is busy. Try again."); }
static uint32_t now(void) { return OS_GetTimeMs(); }
static UI_COL kindColour(uint8_t kind) { return uiColours[uiPrefs.kind[kind].colour & 7]; }

void kindHeat(char * out, uint8_t size, uint8_t kind) { snprintf(out, size, "%d" DEG " / %d" DEG, uiPrefs.kind[kind].nozzle, uiPrefs.kind[kind].bed); }

void heatText(char * out, uint8_t size, int16_t is, int16_t goal)
{
  snprintf(out, size, goal > 0 ? "%d" DEG " of %d" DEG : "%d" DEG, is, goal);
}

void kindCard(uint8_t id, uint8_t kind, int16_t y, bool pick, UI_FONT font, const char * below)
{
  int16_t x = 16 + 153 * kind;
  const char * name = uiPrefs.kind[kind].name;

  uiCard(id, x, y, 142, 164, pick ? UI_PICK : UI_PANEL);
  uiArtPart(x + 47, y + 12, ART_SPOOL_S, 1000, kindColour(kind));
  if (pick) uiIcon(x + 107, y + 10, I_CHECK_24, C_BG);
  uiText(x + 5, y + 102, 132, UI_CENTER, uiTextWidth(F_H2, name) <= 132 ? F_H2 : F_BIG_B, pick ? C_BG : C_TEXT, name);
  uiTextBox(x + 5, y + 138, 132, 20, 2, UI_CENTER, font, pick ? C_BG : C_DIM, below);
}

//
// Pushes and pulls filament in small parts, for everything on these pages. The next part goes shortly before the last one has ended,
// so Stop needs no M410: after 2 seconds, very slow ones after 5, the filament stands still. uiPush() puts E back behind every part, so it is never wrong
//

static struct { int16_t left, then, done; uint16_t feed, thenFeed; uint32_t until; bool asked; } push;

static void pushStart(int16_t mm, uint16_t feed, int16_t then, uint16_t thenFeed)  // two lengths, the second one with another speed. mm/min
{
  memset(&push, 0, sizeof(push));
  push.left = mm; push.feed = feed; push.then = then; push.thenFeed = thenFeed;
  push.until = now();
}

static bool pushRuns(void) { return push.left || push.then || (push.asked && (int32_t) (push.until + 300 - now()) > 0); }

static void pushStop(void) { push.left = push.then = 0; }

static void pushTick(void)
{
  if (!push.left)
  {
    push.left = push.then; push.feed = push.thenFeed; push.then = 0;
    if (!push.left) return;
  }

  if (!push.asked) { push.asked = uiPushBegin(); return; }
  if ((int32_t) (push.until - now()) > 300 || !isIdleCmdQueue()) return;

  int16_t part = MIN(MIN(MAX(push.feed / 30, 5), 10), ABS(push.left));  // not smaller: Marlin rounds each part to whole steps

  if (!uiPush(push.left < 0 ? -part : part, push.feed)) return;  // too cold or no place: again in the next round

  push.done += part;
  push.left -= push.left < 0 ? -part : part;
  if ((int32_t) (push.until - now()) < 0) push.until = now();
  push.until += part * 60000UL / push.feed;
}

//
// The wizards: FILMOVE and ESTEPS. Both warm up and push, so they are one
//

enum { W_STOP = 1, W_MIDDLE, W_NEXT, W_MINUS, W_PLUS, W_KIND = 10 };
typedef enum { W_NONE, W_START, W_OVER, E_KIND, W_WARM, F_PULL, F_OUT, F_IN, F_PUSH, F_COLOUR, E_MARK, E_PUSH, E_LEFT } STEP;

static struct
{
  uint8_t page, step, next;   // next: behind W_WARM
  int8_t kind;                // that goes in, -1: only take the old one out
  bool inPause, out, again;   // out: there is an old one. again: it was warm already, go on where it was
  int16_t goal, nozzle, bed;  // nozzle, bed: what the heaters get back at the end. -1: they stay
  uint8_t half;               // ESTEPS: half millimetres to the mark
} w;

static FILMOVE_RESULT result = FILMOVE_DONE;

FILMOVE_RESULT filmoveResult(void) { return result; }

static const struct { uint8_t step, art; const char * title, * text, * middle, * right; } steps[] = {
  {W_WARM,   ART_FIL_WARM,   "Warming up",           "Do not touch the nozzle.", NULL, NULL},
  {F_PULL,   ART_FIL_OUT,    "Take the old one out", "It pulls it back. Wait a moment.", NULL, NULL},
  {F_OUT,    ART_FIL_OUT,    "Take the old one out", "Pull it out of the head now.", "Stuck", "It is out"},
  {F_IN,     ART_FIL_IN,     "Put the new one in",   "Squeeze the lever. Push it down until it stops.", "Will not go", "It is in"},
  {F_PUSH,   ART_FIL_IN,     "Put the new one in",   "Let go. It goes on by itself now.", NULL, NULL},
  {F_COLOUR, ART_FIL_COLOUR, "Look at the colour",   "Is only the new colour coming out?", "A bit more", "Yes"},
  {E_MARK,   ART_MARK,       "Make a mark",          "On the filament, 120\xC2\xA0mm above the head.", NULL, "Done"},
  {E_PUSH,   ART_PUSH,       "Pushing 100 mm",       "This takes 100 seconds.", NULL, NULL},
};

static int16_t rowOr(const char * code)  // the printer has not told it: our normal value
{
  uint8_t row = uiRow(code);

  return uiValue[row] == UI_UNKNOWN ? uiRows[row].def : uiValue[row];
}

static void go(uint8_t step)
{
  int16_t mm;

  w.step = step;
  if (step == F_PULL)
  {
    mm = rowOr("M603 U");
    pushStart(-MIN(mm, 10), 180, -MAX(mm - 10, 0), 600);  // slowly first, so that the tip stays thin
  }
  if (step == F_IN)     uiSetFilament(kindColour(w.kind));  // the drawings show it
  if (step == F_PUSH)   pushStart(rowOr("M603 L"), 240, 0, 0);
  if (step == F_COLOUR) pushStart(50, 180, 0, 0);
  if (step == E_PUSH)   pushStart(100, 60, 0, 0);
  uiDirtyAll();
}

static void warmTo(uint8_t next, bool again)
{
  w.next = next;
  w.again = again;
  uiWarm(w.goal, -1);
  go(W_WARM);
}

static void isIn(int8_t kind)
{
  uiPrefs.kindIn = kind;
  uiPrefsChanged();
}

UI_ANSWER filamentAsk(int8_t kind, const char * name)
{
  int8_t in = uiPrefs.kindIn;
  char question[40], text[50];

  snprintf(question, sizeof(question), "Is %s in the printer?", name);
  snprintf(text, sizeof(text), in >= 0 ? "The screen remembers %s." : in == UI_KIND_NOTHING ? "The screen remembers that none is in." : "The screen does not know what is in it.", in >= 0 ? uiPrefs.kind[in].name : "");

  UI_ANSWER a = uiAsk(&(UI_ASK) {question, text, "Yes, it is in", NULL, "Change filament", UI_PANEL, I_NONE});

  if (a == UI_ASK_LEFT) isIn(kind);
  return a;
}

// every way out of all three pages. FOREIGN and HALTED: nothing goes to the printer
static void over(uint8_t how)
{
  memset(&push, 0, sizeof(push));
  uiPushEnd();
  uiWarmEnd(false);
  w.step = W_OVER;
  result = how == UI_END_DONE ? FILMOVE_DONE : how == UI_END_STOPPED ? FILMOVE_STOPPED : FILMOVE_FAILED;

  if (how > UI_END_FAILED) return;
  if (w.nozzle >= 0) uiTarget(NOZZLE0, w.nozzle);
  if (w.bed >= 0) uiTarget(BED, w.bed);
}

static void finish(uint8_t how)
{
  bool home = (how == UI_END_DONE && w.page == PAGE_FILMOVE && !w.inPause);

  uiWizardEnd(how);
  if (home)
  {
    if (uiInStack(PAGE_READY)) while (!uiShows(PAGE_READY)) CLOSE_MENU();  // it was missing for this print
    else uiGoHome();
    uiNotice(I_COOL_28, C_ICE, "The nozzle cools down");
  }
  else CLOSE_MENU();
}

static int32_t newSteps(void)  // of 100 mm it has pushed 120 - left
{
  int32_t moved = 240 - w.half;

  return (rowOr("M92 E") * 200 + moved / 2) / moved;
}

static void useSteps(void)
{
  static const UI_ASK ask = {"This is a lot", "The change is more than 15\xC2\xA0%. Did the filament slip? Then measure again.", "Use it", NULL, "Back", UI_PANEL, I_WARN_38};
  uint8_t row = uiRow("M92 E");
  int32_t old = rowOr("M92 E"), v = newSteps();

  if (ABS(v - old) * 100 > old * 15 &&
      uiAsk(&ask) != UI_ASK_LEFT) return;
  if (!uiShows(PAGE_ESTEPS)) return;  // a print has begun meanwhile

  uiWizardEnd(UI_END_DONE);
  if (uiSet(row, v) == UI_SENT) uiSettleChanges();
  if (uiShows(PAGE_ESTEPS)) CLOSE_MENU();
}

static void flowPaint(void)
{
  char t[40], a[12], b[12];

  if (w.step == E_KIND)
  {
    uiHead(W_STOP, "Which filament is in?", true);
    for (uint8_t i = 0; i < 3; i++)
    {
      snprintf(t, sizeof(t), "%d" DEG, uiPrefs.kind[i].nozzle);
      kindCard(W_KIND + i, i, 56, false, F_BODY, t);
    }
    uiTextBox(16, 256, 448, 28, 2, UI_LEFT, F_BIG, C_DIM, "Put it in first if there is none. The nozzle gets warm for it.");
    return;
  }

  if (w.step == E_LEFT)
  {
    uiHead(UI_NONE, "How far is the mark?", true);
    uiSteps(4, 3);
    uiText(16, 98, 448, UI_LEFT, F_BODY, C_DIM, "Millimetres from the head to the mark");
    uiButton(W_MINUS, 16, 112, 120, 64, UI_PANEL | UI_REPEAT, I_MINUS_28, F_BIG_B, NULL);
    uiBox(144, 112, 192, 64, 12, C_SHADOW, C_SHADOW);
    uiNumberText(t, sizeof(t), w.half * 5, 1, "");
    uiText(144, 156, 192, UI_CENTER | UI_TABULAR, F_H2, C_TEXT, t);
    uiButton(W_PLUS, 344, 112, 120, 64, UI_PANEL | UI_REPEAT, I_PLUS_28, F_BIG_B, NULL);
    uiNumberText(a, sizeof(a), rowOr("M92 E"), 1, "");
    uiNumberText(b, sizeof(b), newSteps(), 1, "");
    snprintf(t, sizeof(t), "%s becomes %s", a, b);
    uiText(16, 212, 448, UI_CENTER, F_BODY_B, C_TEXT, t);
    uiTwo(W_STOP, I_STOP_28, "Stop", W_NEXT, I_NONE, "Use it");
    return;
  }

  uint8_t i = 0, at = w.step == W_WARM && w.again ? w.next : w.step;

  while (i < COUNT(steps) && steps[i].step != w.step) i++;
  if (i == COUNT(steps)) return;

  bool off = (w.step == W_WARM && uiWarmState() >= UI_WARM_FAILED), estep = (w.page == PAGE_ESTEPS);
  uint8_t place = at == W_WARM ? 0 : estep ? at - E_MARK + 1 : at <= F_OUT ? 1 : at == F_COLOUR ? 2 + w.out : 1 + w.out;
  const char * middle = steps[i].middle, * right = off ? "Try again" : steps[i].right;

  uiStepPage(steps[i].title, estep ? 4 : 1 + w.out + (w.kind >= 0 ? 2 : 0), place, steps[i].art,
             !off ? steps[i].text : uiWarmState() == UI_WARM_FAILED ? "The nozzle did not get warm." : "The nozzle was switched off.");

  if (w.step == W_WARM && !off) heatText(t, sizeof(t), heatGetCurrentTemp(NOZZLE0), w.goal);
  else if (!right) snprintf(t, sizeof(t), "%d\xC2\xA0mm", push.done);
  else t[0] = '\0';
  uiText(238, 224, 226, UI_LEFT | UI_TABULAR, F_VALUE, C_HOT, t);

  if (!right) uiStopButton(W_STOP);
  else if (!middle) uiTwo(W_STOP, I_STOP_28, "Stop", W_NEXT, off ? I_NONE : I_CHECK_28, right);
  else
  {
    uiButton(W_STOP, 16, 240, 150, 64, UI_PANEL, I_STOP_28, F_BIG_B, "Stop");
    uiButton(W_MIDDLE, 176, 240, 150, 64, UI_PANEL | (w.step == F_COLOUR && pushRuns() ? UI_OFF : 0), I_NONE, F_BIG_B, middle);
    uiButton(W_NEXT, 336, 240, 128, 64, UI_SUN, w.step == F_COLOUR ? I_NONE : I_CHECK_28, F_BIG_B, right);
  }
}

static void flowTap(uint8_t id, UI_EVENT event)
{
  if (id >= W_KIND)
  { // ESTEPS begins
    if (!uiSettleChanges() || !uiShows(PAGE_ESTEPS)) return;
    if (uiValue[uiRow("M92 E")] == UI_UNKNOWN) { busy(); return; }
    w.goal = uiPrefs.kind[id - W_KIND].nozzle;
    w.nozzle = heatGetTargetTemp(NOZZLE0);
    w.bed = -1;
    w.half = 40;
    uiSetFilament(kindColour(id - W_KIND));
    uiWizardBegin(over);
    warmTo(E_MARK, false);
    return;
  }

  switch (id)
  {
    case W_STOP: finish(UI_END_STOPPED); break;

    case W_MIDDLE:
      if (w.step == F_IN) uiTell(I_INFO_38, "It will not go in", "Cut the end at a slant. Make it straight. Is the old one really out?");
      if (w.step == F_OUT) { pushStart(10, 240, -60, 600); w.step = F_PULL; }
      if (w.step == F_COLOUR) pushStart(20, 180, 0, 0);
      uiDirtyAll();
      break;

    case W_NEXT:
      switch (w.step)
      {
        case W_WARM:   warmTo(w.next, w.again); break;
        case F_OUT:    isIn(UI_KIND_NOTHING); if (w.kind < 0) finish(UI_END_DONE); else go(F_IN); break;
        case F_IN:     isIn(w.kind); go(F_PUSH); break;
        case F_COLOUR: finish(UI_END_DONE); break;
        case E_MARK:   go(E_PUSH); break;
        case E_LEFT:   useSteps(); break;
      }
      break;

    case W_MINUS:
    case W_PLUS:
      w.half = MIN(MAX(w.half + (id == W_PLUS ? 1 : -1), 0), 120);
      uiDirty(16, 112, 448, 112);
      break;
  }
}

static void flowTick(void)
{
  if (w.step == E_KIND) return;
  LCD_WAKE();

  if (!uiWizardOpen()) { CLOSE_MENU(); return; }
  if (w.inPause && !isPaused())
  { // somebody has gone on with the print, or ended it. OctoPrint sets the heat itself, for an own print we must do it
    uiWizardEnd(isPrintingFromTFT() ? UI_END_STOPPED : UI_END_FOREIGN);
    CLOSE_MENU();
    return;
  }

  UI_WARM warm = uiWarmState();

  UI_WATCH(warm, 16, 78, 448, 226);

  if (w.step == W_WARM)
  {
    UI_WATCH(heatGetCurrentTemp(NOZZLE0), 238, 196, 226, 36);
    if (warm == UI_WARM_READY) { if (w.again) { w.step = w.next; uiDirtyAll(); } else go(w.next); }
    return;
  }

  if (warm >= UI_WARM_FAILED && w.step != E_LEFT)
  { // Marlin switches the nozzle off after 10 minutes without filament. "Try again" comes back to this step
    w.next = w.step;
    w.again = true;
    w.step = W_WARM;
    uiDirtyAll();
    return;
  }

  pushTick();
  UI_WATCH(push.done, 238, 196, 226, 36);
  if (w.step == F_COLOUR) UI_WATCH(pushRuns(), 176, 240, 150, 64);

  if (pushRuns()) return;
  if (w.step == F_PULL) go(F_OUT);
  if (w.step == F_PUSH) go(F_COLOUR);
  if (w.step == E_PUSH) go(E_LEFT);
}

static const UI_PAGE flow = {flowPaint, flowTap, flowTick};

static void flowRun(uint8_t page)
{
  uiRun(&flow);
  if (uiInStack(page)) return;  // a message is on top
  uiReadEnd();
  uiWizardEnd(UI_END_STOPPED);
  w.step = W_NONE;
}

void flowForget(void)  // a halt or a print from the Pi has closed everything at once
{
  if (w.step == W_OVER && !uiInStack(w.page)) w.step = W_NONE;
}

static bool flowIsOver(void)  // it has ended below a message
{
  if (w.step != W_OVER) return false;

  w.step = W_NONE;
  CLOSE_MENU();
  return true;
}

void filmoveOpen(int8_t kind, bool inPause)
{
  w.kind = kind;
  w.inPause = inPause;
  w.step = W_START;
  uiOpen(PAGE_FILMOVE);
}

static void filmoveBegin(void)
{
  int8_t in = uiPrefs.kindIn;

  if (w.step != W_START)
  { // opened without the door
    w.kind = MAX(in, 0);
    w.inPause = isPaused();
  }

  w.page = PAGE_FILMOVE;
  w.out = (w.kind < 0 || in != UI_KIND_NOTHING);
  w.goal = 0;
  for (uint8_t i = 0; i < 3; i++)  // the hotter one of both. If nobody knows what has to come out: the hottest
    if (i == w.kind || i == in || in == UI_KIND_UNKNOWN) w.goal = MAX(w.goal, uiPrefs.kind[i].nozzle);

  w.nozzle = 0;
  w.bed = -1;
  if (w.inPause && !uiPausedTargets(&w.nozzle, &w.bed)) w.nozzle = heatGetTargetTemp(NOZZLE0);

  if (in >= 0) uiSetFilament(kindColour(in));
  result = FILMOVE_RUNS;
  uiWizardBegin(over);
  uiSend("M603");  // how long the ways are
  warmTo(w.out ? F_PULL : F_IN, false);
}

void page_FILMOVE(void)
{
  if (!uiMayOpen(PAGE_FILMOVE) || flowIsOver()) return;

  if (!uiWizardOpen()) filmoveBegin();
  flowRun(PAGE_FILMOVE);
}

void page_ESTEPS(void)
{
  if (!uiMayOpen(PAGE_ESTEPS) || flowIsOver()) return;

  if (!uiWizardOpen())
  {
    w.page = PAGE_ESTEPS;
    w.step = E_KIND;
    w.inPause = false;
    uiRead(PAGE_S_AXES);
  }
  flowRun(PAGE_ESTEPS);
}

//
// FILPICK
//

enum { PICK_BACK = 1, PICK_IN, PICK_OUT, PICK_KIND = 10 };

static void filpickPaint(void)
{
  int8_t in = uiPrefs.kindIn;

  uiHead(PICK_BACK, "Which one goes in?", true);
  for (uint8_t i = 0; i < 3; i++) kindCard(PICK_KIND + i, i, 56, false, F_SMALL, uiPrefs.kind[i].words);

  uiCard(PICK_IN, 16, 236, 268, 68, UI_PANEL);
  uiText(30, 262, 240, UI_LEFT, F_SMALL, C_DIM, "In the printer now");
  uiText(30, 290, 160, UI_LEFT, F_BIG_B, C_TEXT, in >= 0 ? uiPrefs.kind[in].name : in == UI_KIND_NOTHING ? "Nothing" : "Not known");
  uiText(200, 290, 72, UI_RIGHT, F_SMALL_B, C_ICE, "change");
  uiButton(PICK_OUT, 294, 236, 170, 68, UI_PANEL | (in == UI_KIND_NOTHING ? UI_OFF : 0), I_NONE, F_BIG_B, "Take it out");
}

static int8_t kindSheet(const char * title, const char * more, int8_t chosen)  // more: a fourth line or NULL
{
  const char * items[4] = {uiPrefs.kind[0].name, uiPrefs.kind[1].name, uiPrefs.kind[2].name, more};

  return uiSheet(title, items, more ? 4 : 3, chosen);
}

static void filpickTap(uint8_t id, UI_EVENT event)
{
  int8_t i;

  if (id >= PICK_KIND) filmoveOpen(id - PICK_KIND, false);
  else if (id == PICK_OUT) filmoveOpen(-1, false);
  else if (id == PICK_BACK) CLOSE_MENU();
  else
  {
    i = kindSheet("What is in the printer?", "Nothing", uiPrefs.kindIn == UI_KIND_NOTHING ? 3 : uiPrefs.kindIn);
    if (i >= 0) isIn(i == 3 ? UI_KIND_NOTHING : i);
  }
}

void page_FILPICK(void)
{
  static const UI_PAGE p = {filpickPaint, filpickTap, NULL};

  if (uiMayOpen(PAGE_FILPICK)) uiRun(&p);
}

//
// KINDS
//

static void kindsPaint(void)
{
  char t[20];

  uiHead(1, uiPageTitle(PAGE_KINDS), true);
  for (uint8_t i = 0; i < 3; i++)
  {
    const UI_KINDDATA * k = &uiPrefs.kind[i];
    int16_t y = 56 + 84 * i;

    uiCard(W_KIND + i, 16, y, 448, 76, UI_PANEL);
    uiArtPart(30, y + 14, ART_SPOOL_S, 1000, kindColour(i));
    uiText(94, y + 33, 190, UI_LEFT, F_BIG_B, C_TEXT, k->name);
    uiText(94, y + 59, 190, UI_LEFT, F_SMALL, C_DIM, k->words);
    kindHeat(t, sizeof(t), i);
    uiText(290, y + 46, 128, UI_RIGHT, F_BODY_B, C_TEXT, t);
    uiIcon(428, y + 26, I_NEXT_24, C_DIM);
  }
}

static void kindsTap(uint8_t id, UI_EVENT event)
{
  static const struct { int16_t nozzle, bed; } normal[] = {{205, 60}, {235, 75}, {225, 45}};

  if (id == 1) { CLOSE_MENU(); return; }

  uint8_t n = id - W_KIND;
  UI_KINDDATA * k = &uiPrefs.kind[n];
  int8_t i = 0;

  while (uiShows(PAGE_KINDS))
  { // until the person goes back
    char t[6][32], name[sizeof(k->name)];
    const char * items[6], * materials[MAT_OTHER + 1];
    int32_t v;

    snprintf(t[0], sizeof(t[0]), "Name: %s", k->name);
    snprintf(t[1], sizeof(t[1]), "Material: %s", uiMaterialName(k->material));
    snprintf(t[2], sizeof(t[2]), "Words: %s", k->words);
    snprintf(t[3], sizeof(t[3]), "Nozzle: %d" DEG, k->nozzle);
    snprintf(t[4], sizeof(t[4]), "Bed: %d" DEG, k->bed);
    snprintf(t[5], sizeof(t[5]), "Colour: %s", uiColourNames[k->colour & 7]);
    for (i = 0; i < 6; i++) items[i] = t[i];
    strcpy(name, k->name);

    i = uiSheet(name, items, 6, -1);
    if (i < 0) return;

    if (i == 0) uiTypeText("Name", "Use it", k->name, sizeof(k->name), false);
    if (i == 1)
    { // this one is compared with the file, the name is free
      for (uint8_t m = 0; m <= MAT_OTHER; m++) materials[m] = uiMaterialName(m);
      i = uiSheet("Material", materials, MAT_OTHER + 1, k->material);
      if (i >= 0) k->material = i;
      i = 1;
    }
    if (i == 2) uiTypeText("Words", "Use it", k->words, sizeof(k->words), false);
    if (i == 3 || i == 4)
    {
      v = i == 3 ? k->nozzle : k->bed;
      if (uiNumber(i == 3 ? "Nozzle" : "Bed", "Look at the label of the spool", DEG, 0, i == 3 ? 180 : 0, i == 3 ? 240 : 115, 5, i == 3 ? normal[n].nozzle : normal[n].bed, &v))
      {
        if (i == 3) k->nozzle = v; else k->bed = v;
      }
    }
    if (i == 5)
    {
      i = uiSheetColour("Colour of the filament", uiColourNames, uiColours, 8, k->colour & 7);
      if (i >= 0) k->colour = i;
      if (n == uiPrefs.kindIn) uiSetFilament(kindColour(n));
    }
    uiPrefsChanged();
  }
}

void page_KINDS(void)
{
  static const UI_PAGE p = {kindsPaint, kindsTap, NULL};

  if (uiMayOpen(PAGE_KINDS)) uiRun(&p);
}

//
// PUSH: a few millimetres by hand
//

enum { PUSH_BACK = 1, PUSH_SHORTER, PUSH_LONGER, PUSH_SLOWER, PUSH_FASTER, PUSH_PULL, PUSH_PUSH, PUSH_STOP };

static const uint8_t lengths[] = {1, 5, 10, 50};
static uint8_t length = 2, speed = 3;  // mm/s

static bool isCold(void) { return heatGetCurrentTemp(NOZZLE0) < MAX(rowOr("=COLD"), infoSettings.min_ext_temp); }
static bool pushWorks(void) { return uiWarmState() == UI_WARM_WAITS || pushRuns(); }

static void pushBegin(void)
{
  if (uiWizardOpen()) return;

  w.nozzle = w.bed = -1;
  uiWizardBegin(over);
}

void pushWarmAsk(void)
{
  int8_t i = kindSheet("Warm it up first", NULL, uiPrefs.kindIn);

  if (i < 0) return;
  pushBegin();
  if (w.nozzle < 0) w.nozzle = heatGetTargetTemp(NOZZLE0);  // it goes back to this when the page closes
  w.goal = uiPrefs.kind[i].nozzle;
  uiWarm(w.goal, -1);
}

static void pushPaint(void)
{
  char t[40];
  int16_t is = heatGetCurrentTemp(NOZZLE0);
  UI_WARM warm = uiWarmState();

  uiHead(PUSH_BACK, uiPageTitle(PAGE_PUSH), true);
  uiNumberText(t, sizeof(t), lengths[length], 0, "mm");
  uiStepper(PUSH_SHORTER, PUSH_LONGER, 64, 58, "Length", NULL, t);
  uiNumberText(t, sizeof(t), speed, 0, "mm/s");
  uiStepper(PUSH_SLOWER, PUSH_FASTER, 132, 58, "Speed", NULL, t);

  if (pushWorks())
  {
    bool warms = !pushRuns();

    uiText(16, 262, 304, UI_LEFT, F_BODY_B, C_TEXT, warms ? "Warming up" : "It moves");
    if (warms) heatText(t, sizeof(t), is, w.goal); else snprintf(t, sizeof(t), "%d of %d\xC2\xA0mm", push.done, lengths[length]);
    uiText(16, 292, 304, UI_LEFT | UI_TABULAR, F_BODY_B, C_HOT, t);
    uiStopButton(PUSH_STOP);
    return;
  }

  uiText(16, 224, 70, UI_LEFT, F_BODY, C_DIM, "Nozzle");
  snprintf(t, sizeof(t), "%d" DEG, is);
  uiText(92, 224, 60, UI_LEFT | UI_TABULAR, F_BODY, is >= 50 ? C_HOT : C_DIM, t);
  uiText(200, 224, 264, UI_RIGHT, F_BODY, C_DIM, warm == UI_WARM_FAILED ? "It did not get warm" : isCold() ? "Too cold, it warms up first" : "Ready");
  uiTwo(PUSH_PULL, I_NONE, "Pull", PUSH_PUSH, I_NONE, "Push");
}

static void pushTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case PUSH_BACK:    CLOSE_MENU(); return;
    case PUSH_SHORTER: if (length > 0) length--; break;
    case PUSH_LONGER:  if (length < COUNT(lengths) - 1) length++; break;
    case PUSH_SLOWER:  if (speed > 1) speed--; break;
    case PUSH_FASTER:  if (speed < 10) speed++; break;
    case PUSH_STOP:    pushStop(); if (uiWarmState() == UI_WARM_WAITS) uiWizardEnd(UI_END_STOPPED); break;

    default:
      if (isCold()) { pushWarmAsk(); break; }
      pushBegin();
      pushStart(id == PUSH_PUSH ? lengths[length] : -lengths[length], speed * 60, 0, 0);
      break;
  }
  uiDirtyAll();
}

static void pushPageTick(void)
{
  LCD_WAKE();
  pushTick();
  UI_WATCH(pushWorks() + isCold() * 2 + uiWarmState() * 4, 0, 56, LCD_WIDTH, 264);
  UI_WATCH(heatGetCurrentTemp(NOZZLE0), 16, 204, 448, 100);
  UI_WATCH(push.done, 16, 270, 304, 34);
}

void page_PUSH(void)
{
  static const UI_PAGE p = {pushPaint, pushTap, pushPageTick};

  if (!uiMayOpen(PAGE_PUSH)) return;

  uiRun(&p);
  if (uiInStack(PAGE_PUSH)) return;
  uiWizardEnd(UI_END_STOPPED);
  w.step = W_NONE;
}
