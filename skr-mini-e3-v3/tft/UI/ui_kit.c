// Parts that every page uses: header, lists, choices, bed map, model, wizard. See design/parts/4.md
#include "ui_kit.h"
#include "includes.h"
#include "PiLink.h"
#include "WiFiLink.h"
#include "ui_pages.h"
#include "ui_printer.h"
#include "ui_store.h"

#define NBSP "\xC2\xA0"  // a space where no line may break

const char * const uiColourNames[8] = {"Green", "White", "Black", "Grey", "Red", "Blue", "Yellow", "Orange"};
const UI_COL uiColours[8] = {UI_RGB(0x6f, 0xd0, 0x8c), UI_RGB(0xf4, 0xf8, 0xf5), UI_RGB(0x30, 0x36, 0x3a), UI_RGB(0x9a, 0xa5, 0xa8),
                             UI_RGB(0xe0, 0x52, 0x4a), UI_RGB(0x4a, 0x86, 0xe0), UI_RGB(0xff, 0xd3, 0x4d), UI_RGB(0xff, 0x9a, 0x3d)};

static bool printing(void) { return isPrinting() || infoHost.status != HOST_STATUS_IDLE; }

//
// Header
//

UI_HEADSTATE uiHeadState(void)
{
  UI_HEADSTATE h = {piLive.clock, piLive.wifi == WIFI_GOOD ? UI_WIFI_GOOD : piLive.wifi == WIFI_LOST ? UI_WIFI_LOST : UI_WIFI_NONE, UI_SAVE_NONE};

  if (uiUnsaved && uiHelperPage()) h.save = (printing() || uiSaveState() == UI_SAVE_RUNS) ? UI_SAVE_PALE : UI_SAVE_SHOWN;
  return h;
}

static bool undone = false;  // the list reads its values again

void uiHeadTap(uint8_t id)
{
  static const UI_ASK undo = {"Undo all changes since the last save?", "", "Undo them", NULL, "Keep them", UI_PANEL, I_NONE};

  if (id == UI_ID_WIFI)
  {
    uiOpen(wifiInfo->state == WIFI_CONNECTED ? PAGE_ONLINE : PAGE_NETS);
  }
  else if (id == UI_ID_SAVE)
  {
    uiSave();
  }
  else if (uiAsk(&undo) == UI_ASK_LEFT)
  {
    uiUndo();
    undone = true;
  }
}

void uiHeadIcon(uint8_t backId, const char * title, uint8_t id, UI_ICON icon)
{
  uiButton(id, 408, 4, 56, 48, UI_PANEL, icon, F_BODY_B, NULL);
  uiHeadTitle(backId, title, 402);
}

void uiHeadText(uint8_t backId, const char * title, const char * right)
{
  int16_t w = uiTextWidth(F_BODY, right);

  uiText(462 - w, 37, w, UI_LEFT, F_BODY, C_DIM, right);
  uiHeadTitle(backId, title, 452 - w);
}

//
// Small pieces
//

void uiNumberText(char * out, uint8_t size, int32_t v, uint8_t dec, const char * unit)
{
  static const int16_t power[] = {1, 10, 100, 1000};
  uint32_t a = ABS(v), p = power[MIN(dec, 3)];
  char part[8] = "";

  if (dec) snprintf(part, sizeof(part), ".%0*u", dec, (unsigned) (a % p));
  snprintf(out, size, "%s%u%s%s%s", v < 0 ? "-" : "", (unsigned) (a / p), part, unit[0] && strcmp(unit, "\xC2\xB0") ? NBSP : "", unit);
}

// the same to look at: with a real minus. A "-" is short and low, beside big digits it looks like a mark
void uiNumberShow(char * out, uint8_t size, int32_t v, uint8_t dec, const char * unit)
{
  if (v < 0 && size > 4) { strcpy(out, "\xE2\x88\x92"); out += 3; size -= 3; }
  uiNumberText(out, size, ABS(v), dec, unit);
}

void uiStepper(uint8_t idMinus, uint8_t idPlus, int16_t y, int16_t h, const char * name, const char * now, const char * value)
{
  int16_t middle = y + h / 2;

  uiText(16, middle + (now ? -1 : 9), 180, UI_LEFT, F_BIG_B, C_TEXT, name);
  if (now) uiText(16, middle + 22, 180, UI_LEFT | UI_TABULAR, F_SMALL, C_HOT, now);
  uiButton(idMinus, 200, y, 76, h, UI_PANEL | UI_REPEAT, I_MINUS_28, F_BIG_B, NULL);
  uiText(280, middle + 10, 104, UI_CENTER | UI_TABULAR, uiTextWidth(F_VALUE, value) > 98 ? F_BIG_B : F_VALUE, C_TEXT, value);  // "0.20 mm"
  uiButton(idPlus, 388, y, 76, h, UI_PANEL | UI_REPEAT, I_PLUS_28, F_BIG_B, NULL);
}

void uiPut(uint8_t id, uint32_t at, uint32_t kind, const char * label)
{
  uiButton(id, at & 511, at >> 9 & 511, at >> 18 & 511, (at >> 27) * 4, kind & 255, (int32_t) (kind >> 8 & 0xFFFFF) - 1, kind >> 28 ^ F_BIG_B, label);
}

void uiSay(uint32_t at, uint32_t as, const char * text)
{
  uiText(at & 511, at >> 9 & 511, at >> 18 & 511, as & 15, as >> 4 & 15, as >> 8, text);
}

void uiLines(uint32_t at, uint32_t as, const char * text)
{
  UI_FONT font = as >> 4 & 15;

  uiTextBox(at & 511, at >> 9 & 511, at >> 18 & 511, font >= F_H2 ? 44 : font >= F_BIG ? 30 : 27, 4, as & 15, font, as >> 8, text);
}

void uiSteps(uint8_t count, uint8_t now)
{
  for (uint8_t i = 0; i < count; i++)
  {
    int16_t x0 = 16 + (454 * i) / count, x1 = 16 + (454 * (i + 1)) / count - 6;
    UI_COL c = i < now ? C_ICE : i == now ? C_SUNEDGE : C_PANEL2;

    uiDisc(x0 + 4, 62, 4, c);
    uiDisc(x1 - 4, 62, 4, c);
    uiFill(x0 + 4, 58, x1 - x0 - 8, 8, c);
  }
}

void uiStepPage(const char * title, uint8_t count, uint8_t now, UI_ART art, const char * text)
{
  uiHead(UI_NONE, title, true);
  uiSteps(count, now);
  uiArt(16, 78, art);
  uiTextBox(238, 98, 226, 29, 4, UI_LEFT, F_BIG, C_TEXT, text);
}

void uiTwo(uint8_t leftId, UI_ICON leftIcon, const char * left, uint8_t rightId, UI_ICON rightIcon, const char * right)
{
  uiButton(leftId, 16, 240, 180, 64, UI_PANEL, leftIcon, F_BIG_B, left);
  uiButton(rightId, 212, 240, 252, 64, UI_SUN, rightIcon, F_BIG_B, right);
}

void uiStopButton(uint8_t id) { uiButton(id, 336, 240, 128, 64, UI_PANEL, I_STOP_28, F_BIG_B, "Stop"); }

// the picture stands on the bed. Without one the neutral model stands there
void uiModel(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t slot, uint16_t done)
{
  int16_t pw, ph, line;
  bool have = uiPicSize(slot, &pw, &ph);

  if (!have) uiArtSize(ART_MODEL, &pw, &ph);

  int16_t px = x + (w - pw) / 2, py = y + h - 10 - ph;

  if (w >= 198) uiIcon(x + (w - 198) / 2, y + h - 28, I_PLATE_206, C_SHADOW);

  if (have)
  {
    uiPic(slot, px, py, done);
    line = uiPicLine(slot, py, done);
  }
  else
  {
    uiArtPart(px, py, ART_MODEL, done, C_FILAMENT);
    line = uiArtLine(ART_MODEL, py, done);
  }

  if (done > 0 && done < 1000)
  {
    uiFill(x + 6, line - 1, w - 12, 3, C_SUNEDGE);
    if (line - 38 >= y) uiIcon(x + w / 2 + 6, line - 38, I_NOZZLE_MARK, C_TEXT);  // near the top it would stand on the title
  }
}

//
// Heat of the last minutes, 0 to 260 degrees
//

#define CHART_N 112
#define CHART_Y(t) (178 - (int32_t) (t) * 120 / 260)

void uiHeatChart(void)
{
  static const uint8_t heater[] = {BED, NOZZLE0};  // the nozzle in front
  int16_t y16[CHART_N];

  uiBox(16, 56, 448, 124, 12, C_SHADOW, C_SHADOW);
  for (int16_t t = 100; t <= 200; t += 100)
  {
    uiFill(56, CHART_Y(t), 396, 1, C_PANEL2);
    uiTextF(14, CHART_Y(t) + 6, 38, UI_RIGHT, F_SMALL, C_DIM, "%d", t);
  }

  for (uint8_t h = 0; h < 2; h++)
  {
    UI_COL c = heater[h] == BED ? C_LILAC : C_HOT;
    int16_t goal = heatGetTargetTemp(heater[h]);
    uint8_t n = 0;

    if (goal > 0) uiFill(56, CHART_Y(goal), 396, 2, uiMix(C_SHADOW, c, 13));

    // the newest one is at the right. 99 of the 112 fit beside the labels
    while (n < 99 && uiHeatLog(heater[h], n) >= 0) n++;

    // the log has whole degrees, so a line that stands still would go up and down in steps. Only for drawing: a mean with both neighbours
    int32_t left = 0, here = n ? MIN(uiHeatLog(heater[h], n - 1), 260) : 0;

    for (uint8_t i = 0; i < n; i++)
    {
      int32_t next = i + 1 < n ? MIN(uiHeatLog(heater[h], n - 2 - i), 260) : here;
      int32_t sum = (i == 0 || i + 1 == n) ? here * 4 : left + here * 2 + next;  // the first and the newest one stay as they are

      y16[i] = 178 * 16 - sum * 120 * 4 / 260;
      left = here;
      here = next;
    }
    if (n >= 2) uiCurve(452 - (n - 1) * 4, y16, n, 4, 4, c);
    if (n >= 1) uiDisc(452, y16[n - 1] / 16, 5, c);
  }
}

//
// Bed map
//

// mean of the points that belong to this field. false: none of them has a value
static bool fieldValue(const int16_t (* z)[10], uint8_t fields, uint8_t i, uint8_t j, int32_t * value, bool * guessed)
{
  uint8_t per = 10 / fields, n = 0;
  int32_t sum = 0;

  *guessed = false;
  for (uint8_t a = i * per; a < (i + 1) * per; a++)
    for (uint8_t b = j * per; b < (j + 1) * per; b++)
    {
      if (z[a][b] == UI_NOPOINT) continue;
      sum += z[a][b];
      n++;
      if (!uiMeshMeasured(a, b)) *guessed = true;
    }

  if (n) *value = sum / n;
  return n != 0;
}

void uiMap(int16_t x, int16_t y, uint8_t fields, uint8_t size, uint8_t gap, const int16_t (* z)[10], int8_t markI, int8_t markJ)
{
  int32_t sum = 0, v;
  uint8_t n = 0;
  bool guessed;

  for (uint8_t i = 0; z && i < 10; i++)
    for (uint8_t j = 0; j < 10; j++)
      if (z[i][j] != UI_NOPOINT) { sum += z[i][j]; n++; }

  int32_t mean = n ? sum / n : 0;

  uint8_t all = fields * fields;

  for (uint8_t f = 0; f <= all; f++)
  { // the back of the bed is on top. The chosen one comes once more at the end, so no neighbour lies on its frame
    uint8_t i = f < all ? f / fields : markI, j = f < all ? f % fields : markJ;

    if (i >= fields) break;

    int16_t fx = x + i * (size + gap), fy = y + (fields - 1 - j) * (size + gap);

    if (f == all)
    { // a line of the background between frame and field: both are pale in the dark theme
      uiBox(fx - 4, fy - 4, size + 8, size + 8, 8, C_TEXT, C_TEXT);
      uiBox(fx - 2, fy - 2, size + 4, size + 4, 8, C_BG, C_BG);
    }

    if (!z || !fieldValue(z, fields, i, j, &v, &guessed))
    {
      uiBox(fx, fy, size, size, 6, C_PANEL, C_PANEL);
      uiDisc(fx + size / 2, fy + size / 2, 2, C_DIM);
      continue;
    }

    // full colour at 0.08 mm, in 8 equal steps. Mixed before it becomes 16 bit: else neighbours turn greenish or pink
    static const uint8_t flat[3] = {0xe9, 0xf3, 0xf0}, high[3] = {0xff, 0xb3, 0x5c}, low[3] = {0x58, 0xb6, 0xd3};
    const uint8_t * end = v > mean ? high : low;
    int32_t t = MIN((ABS(v - mean) + 5) / 10, 8), rgb[3];

    for (uint8_t k = 0; k < 3; k++) rgb[k] = flat[k] + (end[k] - flat[k]) * t / 8;

    UI_COL c = UI_RGB(rgb[0], rgb[1], rgb[2]);

    uiBox(fx, fy, size, size, 6, c, c);

    if (guessed)
      for (int16_t k = 5; k < size - 5; k += 4)
      { // worked out, not measured: a border of dots
        uiFill(fx + k, fy + 2, 2, 2, C_INK);        uiFill(fx + k, fy + size - 4, 2, 2, C_INK);
        uiFill(fx + 2, fy + k, 2, 2, C_INK);        uiFill(fx + size - 4, fy + k, 2, 2, C_INK);
      }

    if (size >= 40)
    {
      int32_t h = (v + (v < 0 ? -5 : 5)) / 10;

      uiTextF(fx, fy + size / 2 + 7, size, UI_CENTER, F_SMALL_B, C_INK, "%s%d", h > 0 ? "+" : h < 0 ? "\xE2\x88\x92" : "", (int) ABS(h));
    }
  }
}

//
// Wizards
//

static void (* wizardEnd)(uint8_t) = NULL;
static bool wizardInPrint;

void uiWizardBegin(void (* end)(uint8_t how))
{
  if (wizardEnd) uiWizardEnd(UI_END_STOPPED);
  wizardEnd = end;
  wizardInPrint = isPrinting();  // a change of filament in a pause
}

bool uiWizardOpen(void) { return wizardEnd != NULL; }

void uiWizardEnd(uint8_t how)
{
  void (* end)(uint8_t) = wizardEnd;

  wizardEnd = NULL;  // first, so it runs only once
  if (!end) return;
  uiBehind(true);
  end(how);
  uiBehind(false);
}

const UI_ASK uiAskChanges = {"Keep your changes?", "Some settings were changed. They are not saved yet.", "Undo", NULL, "Save", UI_PANEL, I_NONE};

bool uiSettleChanges(void)
{
  if (!uiUnsaved) return true;

  UI_ANSWER a = uiAsk(&uiAskChanges);

  if (a == UI_ASK_LEFT) uiUndo();
  if (a == UI_ASK_RIGHT) uiSave();
  uiBehind(true);
  while (uiSaveState() == UI_SAVE_RUNS) loopProcess();  // a second. It ends by itself if the printer does not answer
  uiBehind(false);
  return !uiUnsaved;
}

void uiWizardWatch(void)
{
  if (wizardEnd && !wizardInPrint && isPrinting()) uiWizardEnd(UI_END_FOREIGN);
}

//
// Arrows of a list, the same everywhere: 1 or more pages
//

#define ID_UP      2
#define ID_DOWN    3
#define ID_AGAIN   4
#define ID_ROW     10

void uiArrows(uint8_t page, uint8_t pages)
{
  uiButton(ID_UP, 408, 56, 56, 98, UI_PANEL | UI_REPEAT | (page > 0 ? 0 : UI_OFF), I_UP_28, F_BIG_B, NULL);
  uiTextF(404, 186, 64, UI_CENTER, F_SMALL, C_DIM, "%d of %d", page + 1, pages);
  uiButton(ID_DOWN, 408, 206, 56, 98, UI_PANEL | UI_REPEAT | (page + 1 < pages ? 0 : UI_OFF), I_DOWN_28, F_BIG_B, NULL);
}

// held down they go on turning, twice in a second. true: the page is another one
bool uiTurn(uint8_t id, UI_EVENT event, uint8_t * page, uint8_t pages)
{
  static uint8_t held = 0;

  if (id != ID_UP && id != ID_DOWN) return false;
  if (event == UI_TAP) held = 0;
  else if (held++ % 4) return false;

  if (id == ID_UP ? *page == 0 : *page + 1 >= pages) return false;
  if (id == ID_UP) (*page)--; else (*page)++;
  uiDirtyAll();
  return true;
}

//
// Choice of one
//

typedef struct { const char * title; const char * const * items; const UI_COL * colours; uint8_t count, page; int8_t chosen; } SHEET;

static SHEET sheet;

static void sheetPaint(void)
{
  uint8_t pages = (sheet.count + 3) / 4;
  int16_t w = pages > 1 ? 384 : 448;

  uiHead(1, sheet.title, true);

  if (sheet.colours)
  {
    for (uint8_t i = 0; i < sheet.count; i++)
    {
      int16_t x = 16 + 114 * (i % 4), y = 56 + 126 * (i / 4);
      bool pick = (i == sheet.chosen);

      uiCard(ID_ROW + i, x, y, 106, 122, pick ? UI_PICK : UI_PANEL);
      uiDisc(x + 53, y + 46, 30, C_EDGE);
      uiDisc(x + 53, y + 46, 28, sheet.colours[i]);
      if (pick) uiIcon(x + 39, y + 32, I_CHECK_28, i == 2 ? C_WHITE : C_INK);
      uiText(x, y + 104, 106, UI_CENTER, F_BODY_B, pick ? C_BG : C_TEXT, sheet.items[i]);
    }
    return;
  }

  for (uint8_t i = sheet.page * 4; i < sheet.count && i < sheet.page * 4 + 4; i++)
  {
    int16_t y = 56 + 62 * (i % 4);
    bool pick = (i == sheet.chosen);

    uiButton(ID_ROW + i, 16, y, w, 56, pick ? UI_PICK : UI_PANEL, I_NONE, F_BIG_B, NULL);
    uiText(32, y + 37, w - 70, UI_LEFT, F_BIG_B, pick ? C_BG : C_TEXT, sheet.items[i]);
    if (pick) uiIcon(16 + w - 42, y + 14, I_CHECK_28, C_BG);
  }

  if (pages > 1) uiArrows(sheet.page, pages);
}

static int8_t picked;

static void sheetTap(uint8_t id, UI_EVENT event)
{
  if (id == 1) CLOSE_MENU();
  else if (id >= ID_ROW) { picked = id - ID_ROW; CLOSE_MENU(); }
  else uiTurn(id, event, &sheet.page, (sheet.count + 3) / 4);
}

static int8_t choose(const SHEET * mine)
{
  static const UI_PAGE p = {sheetPaint, sheetTap, NULL};
  SHEET before = sheet;  // a fault can come on top, and behind it another sheet. This one goes on afterwards

  sheet = *mine;
  picked = -1;
  sheet.page = (!sheet.colours && sheet.chosen > 0 && sheet.chosen < sheet.count) ? sheet.chosen / 4 : 0;

  int8_t choice = uiOver(&p) ? picked : -1;

  picked = -1;
  sheet = before;
  return choice;
}

int8_t uiSheet(const char * title, const char * const * items, uint8_t count, int8_t chosen)
{
  return choose(&(SHEET) {title, items, NULL, MIN(count, 40), 0, chosen});
}

int8_t uiSheetColour(const char * title, const char * const * items, const UI_COL * colours, uint8_t count, int8_t chosen)
{
  return choose(&(SHEET) {title, items, colours, MIN(count, 8), 0, chosen});
}

//
// Rows of the settings table
//

typedef enum { ROW_NUMBER, ROW_SWITCH, ROW_CHOICE, ROW_FIXED } ROWTYPE;

static ROWTYPE rowType(uint8_t row)
{
  const char * unit = uiUnit(row);

  if (!strcmp(unit, "locked")) return ROW_FIXED;
  if (!strcmp(unit, "T")) return ROW_SWITCH;
  return (strchr(unit, '/') && strncmp(unit, "mm", 2)) ? ROW_CHOICE : ROW_NUMBER;
}

// the words of a choice stand in one text, "dark/light"
static uint8_t splitWords(const char * unit, char * copy, uint8_t size, const char ** words, uint8_t max)
{
  uint8_t n = 0;

  strncpy_no_pad(copy, unit, size);
  for (char * p = copy; p && n < max; )
  {
    words[n++] = p;
    if (*p >= 'a' && *p <= 'z') *p -= 32;
    p = strchr(p, '/');
    if (p) *p++ = '\0';
  }

  return n;
}

static void valueText(uint8_t row, char * out, uint8_t size)
{
  int32_t v = uiValue[row];
  ROWTYPE type = rowType(row);

  if (type == ROW_FIXED) strncpy_no_pad(out, "fixed", size);
  else if (v == UI_UNKNOWN) strncpy_no_pad(out, "-", size);
  else if (type == ROW_SWITCH) strncpy_no_pad(out, v ? "on" : "off", size);
  else if (type == ROW_CHOICE)
  {
    char copy[72];
    const char * word[10];
    uint8_t n = splitWords(uiUnit(row), copy, sizeof(copy), word, COUNT(word));

    strncpy_no_pad(out, v >= 0 && v < n ? word[v] : "-", size);
  }
  else uiNumberShow(out, size, v, uiRows[row].scale & 15, uiUnit(row));
}

static bool expertAsked = false;  // "Only change this if you know why.", once for each visit of a list

static bool expertAsks(const char * name)
{
  if (expertAsked) return true;

  expertAsked = uiAsk(&(UI_ASK) {name, "Only change this if you know why.", "Continue", NULL, "Back", UI_PANEL, I_WARN_38}) == UI_ASK_LEFT;
  return expertAsked;
}

bool uiEditNumber(uint8_t row, const char * help, int32_t * value);  // ui_keys.c

bool uiEdit(uint8_t row)
{
  const UI_ROW * r = &uiRows[row];
  int32_t old = uiValue[row], v = old;
  char help[64], from[24], to[24], question[48], text[140];

  if (old == UI_UNKNOWN || (r->flags & F_LOCKED) || ((r->flags & F_NOPRINT) && printing())) return false;
  if ((r->flags & F_EXPERT) && !expertAsks(r->name)) return false;

  uiHelp(row, help, sizeof(help));

  switch (rowType(row))
  {
    case ROW_FIXED: return false;
    case ROW_SWITCH: v = !old; break;
    case ROW_CHOICE:
    {
      char copy[72];
      const char * word[10];
      uint8_t n = splitWords(uiUnit(row), copy, sizeof(copy), word, COUNT(word));

      v = uiSheet(r->name, word, n, old);
      if (v < 0) return false;
      break;
    }
    case ROW_NUMBER: if (!uiEditNumber(row, help, &v)) return false; break;
  }

  if (v == old || !uiAllowed(row, v)) return false;

  if (r->flags & F_CONFIRM)
  {
    valueText(row, from, sizeof(from));
    if (rowType(row) == ROW_NUMBER) uiNumberShow(to, sizeof(to), v, r->scale & 15, uiUnit(row));
    else strcpy(to, v ? "on" : "off");
    snprintf(question, sizeof(question), "Change \"%s\"?", r->name);
    snprintf(text, sizeof(text), "From %s to %s. %s%s", from, to, help, help[0] ? "." : "");
    if (uiAsk(&(UI_ASK) {question, text, "Change it", NULL, "Back", UI_PANEL, I_NONE}) != UI_ASK_LEFT) return false;
  }

  return uiSet(row, v) == UI_SENT;
}

//
// A page that is only a list
//

typedef struct { const UI_LIST * list; uint8_t page, pages, count, item[4]; bool hasRows, hasActions; } LIST;  // item: action, or actionCount + row

static LIST l;
uint8_t uiListRow;
static uint8_t lastPage[PAGE_COUNT];  // until the helper area closes

void uiListForget(void) { memset(lastPage, 0, sizeof(lastPage)); }

static uint8_t itemFlags(uint8_t item) { return item < l.list->actionCount ? l.list->actions[item].flags : uiRows[item - l.list->actionCount].flags; }

// four on a page. A row with the flag "new page" begins one, so values that belong together stand together
static void layPage(uint8_t want)
{
  uint8_t page = 0, n = 0, all = l.list->actionCount + UI_ROW_COUNT, total = 0;

  l.count = 0;
  l.hasRows = l.hasActions = false;
  for (uint8_t i = 0; i < all; i++)
  {
    if (i >= l.list->actionCount && uiRows[i - l.list->actionCount].page != l.list->page) continue;
    if (n == 4 || (n > 0 && (itemFlags(i) & F_NEWPAGE))) { page++; n = 0; }
    if (page == want)
    {
      l.item[l.count++] = i;
      if (i < l.list->actionCount) l.hasActions = true; else l.hasRows = true;
    }
    n++;
    total++;
  }

  l.page = want;
  l.pages = page + 1;
  lastPage[l.list->page] = want;
  if (want >= l.pages && total) layPage(0);
}

static bool unknownHere(void)
{
  for (uint8_t i = 0; i < l.count; i++)
    if (l.item[i] >= l.list->actionCount && uiValue[l.item[i] - l.list->actionCount] == UI_UNKNOWN && rowType(l.item[i] - l.list->actionCount) != ROW_FIXED) return true;

  return false;
}

static bool reads(void) { UI_READ s = uiReadState(); return s == UI_READ_RUNS || s == UI_READ_WAITS; }

static UI_COL pale(UI_COL c, bool yes) { return yes ? uiMix(C_BG, c, 11) : c; }

static void switchPaint(int16_t x, int16_t y, bool on, bool off)
{
  uiBox(x, y, 52, 24, 12, pale(on ? C_ICE : C_PANEL2, off), pale(on ? C_ICE : C_EDGE, off));
  uiDisc(on ? x + 40 : x + 12, y + 12, 8, pale(on ? C_INK : C_TEXT, off));
}

static void rowPaint(uint8_t i)
{
  int16_t y = 56 + 62 * i, w = l.pages > 1 ? 384 : 448, right = 16 + w - 14;
  uint8_t item = l.item[i], flags = itemFlags(item);
  bool noPrint = (flags & F_NOPRINT) && printing();

  if (item < l.list->actionCount)
  {
    const UI_ACTION * a = &l.list->actions[item];

    uiButton(ID_ROW + i, 16, y, w, 56, UI_PANEL | (noPrint ? UI_OFF : 0), I_NONE, F_BODY_B, NULL);
    uiText(30, a->help[0] ? y + 24 : y + 36, w - 56, UI_LEFT, F_BODY_B, noPrint ? C_DIM : C_TEXT, a->name);
    uiText(30, y + 47, w - 56, UI_LEFT, F_SMALL, C_DIM, a->help);
    uiIcon(right - 22, y + 16, I_NEXT_24, pale(C_DIM, noPrint));
    return;
  }

  uint8_t row = item - l.list->actionCount;
  const UI_ROW * r = &uiRows[row];
  ROWTYPE type = rowType(row);
  bool locked = r->flags & F_LOCKED, unknown = (uiValue[row] == UI_UNKNOWN && type != ROW_FIXED), waits = unknown && reads(), off = noPrint || unknown;
  char value[32], help[64];

  valueText(row, value, sizeof(value));
  uiHelp(row, help, sizeof(help));
  if (unknown && !waits) strcpy(help, "This printer does not report it");

  uiButton(locked ? UI_NONE : ID_ROW + i, 16, y, w, 56, UI_PANEL | (off || locked ? UI_OFF : 0), I_NONE, F_BODY_B, NULL);
  int16_t base = help[0] ? y + 24 : y + 36;  // no help: one line in the middle

  // only the box is pale: one also wants to read what cannot be changed now
  uiText(30, base, 218, UI_LEFT, F_BODY_B, off ? C_DIM : C_TEXT, r->name);
  uiText(30, y + 47, w - 28, UI_LEFT, F_SMALL, C_DIM, help);

  if (waits)
  {
    uiText(right - 60, base, 60, UI_RIGHT, F_BODY_B, C_DIM, "...");
  }
  else if (locked)
  {
    uiIcon(right - 22, base - 20, I_LOCK_24, pale(C_DIM, off));
    uiText(right - 134, base, 104, UI_RIGHT, F_BODY_B, C_DIM, value);
  }
  else if (type == ROW_SWITCH && !unknown)
  {
    switchPaint(right - 52, base - 19, uiValue[row], off);
    uiText(right - 104, base, 44, UI_RIGHT, F_BODY_B, uiValue[row] && !off ? C_ICE : C_DIM, value);
  }
  else uiText(right - 134, base, 134, UI_RIGHT, F_BODY_B, off ? C_DIM : C_TEXT, value);
}

static const char * listTitle;

static void listPaint(void)
{
  UI_READ state = uiReadState();

  uiHead(1, listTitle, true);

  if (!l.hasActions && (state == UI_READ_WAITS || state == UI_READ_SILENT) && unknownHere())
  { // nothing to show yet: one text instead of four empty rows
    bool silent = (state == UI_READ_SILENT);
    int16_t w = l.pages > 1 ? 384 : 448;

    uiText(16, 150, w, UI_CENTER, F_BIG_B, C_TEXT, silent ? "No answer from the printer" : "The printer is busy, please wait");
    uiText(16, 182, w, UI_CENTER, F_BODY, C_DIM, silent ? "Is it switched on?" : "The values come when it is done.");
    if (silent) uiButton(ID_AGAIN, w - 236, 240, 252, 64, UI_SUN, I_NONE, F_BIG_B, "Try again");
  }
  else
  {
    for (uint8_t i = 0; i < l.count; i++) rowPaint(i);
  }

  if (l.pages > 1) uiArrows(l.page, l.pages);
}

static void listTap(uint8_t id, UI_EVENT event)
{
  if (id == 1) { CLOSE_MENU(); return; }
  if (id == ID_AGAIN) { uiRead(l.list->page); uiDirtyAll(); return; }

  uint8_t page = l.page;

  if (uiTurn(id, event, &page, l.pages)) { layPage(page); return; }
  if (id < ID_ROW || id >= ID_ROW + l.count) return;

  uint8_t item = l.item[id - ID_ROW];

  if (item >= l.list->actionCount) { uiEdit(item - l.list->actionCount); uiDirtyAll(); }
  else if (uiListRow = item, l.list->actions[item].open) l.list->actions[item].open();  // it asks itself if it has to
}

static void listTick(void)
{
  static int32_t seen[4];
  static uint8_t seenState;
  uint8_t state = uiReadState() | printing() << 4;

  if (undone && uiSaveState() != UI_SAVE_RUNS && !uiUnsaved) { undone = false; uiRead(l.list->page); }

  if (state != seenState) { seenState = state; uiDirtyAll(); }
  if (reads()) return;  // painted after the last line of the answer, not between two lines

  for (uint8_t i = 0; i < l.count; i++)
  {
    int32_t v = l.item[i] < l.list->actionCount ? 0 : uiValue[l.item[i] - l.list->actionCount];

    if (v != seen[i]) { seen[i] = v; uiDirty(16, 56 + 62 * i, 448, 56); }
  }
}

void uiListPage(const UI_LIST * list)
{
  static const UI_PAGE p = {listPaint, listTap, listTick};

  if (!uiMayOpen(list->page)) return;

  LIST before = l;  // a list can come on top of the editor of another one
  const char * titleBefore = listTitle;
  bool rows = false;

  l.list = list;
  listTitle = uiPageTitle(list->page);
  layPage(lastPage[list->page]);
  for (uint8_t i = 0; i < UI_ROW_COUNT; i++) rows |= (uiRows[i].page == list->page);
  if (rows) uiRead(list->page);

  uiRun(&p);

  if (rows) uiReadEnd();
  if (!uiInStack(list->page)) expertAsked = false;
  l = before;
  listTitle = titleBefore;
}
