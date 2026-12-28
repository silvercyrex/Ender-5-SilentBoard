// The settings: lists of rows from the table, and what else can be done on these pages. See design/parts/3.md and 5.12
#include "ui_kit.h"
#include "includes.h"
#include "PrintGuard.h"
#include "ui_inside.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"

// a page of rows. With something to do in front of them, or without
#define LIST(page, actions) do { static const UI_LIST list = {page, actions, COUNT(actions)}; uiListPage(&list); } while (0)
#define ROWS(page) do { static const UI_LIST list = {page, NULL, 0}; uiListPage(&list); } while (0)

static void failed(const char * text) { uiTell(I_WARN_38, "That did not work", text); }

//
// Pages of tiles
//

void page_HELPER(void)
{
  static const UI_TILE tiles[8] = {{PAGE_BED, I_GRID_38}, {PAGE_HEIGHT, I_PAPER_38}, {PAGE_VIB, I_WAVE_38}, {PAGE_MOVE, I_MOVE_38},
                                   {PAGE_HEAT, I_HEAT_38}, {PAGE_TUNE, I_CHART_38}, {PAGE_SETTINGS, I_TUNE_38}, {PAGE_SYSTEM, I_GEAR_38}};

  uiHub(PAGE_HELPER, tiles);
}

void page_SETTINGS(void)
{
  static const UI_TILE tiles[8] = {{PAGE_S_HEAT, I_HEAT_38}, {PAGE_S_FIL, I_SPOOL_38}, {PAGE_S_SPEED, I_SPEED_38}, {PAGE_S_AXES, I_MOVE_38},
                                   {PAGE_S_MOTOR, I_MOTOR_38}, {PAGE_S_PRINT, I_PAUSE_38}, {PAGE_OWN, I_STAR_38}, {PAGE_SAVE, I_SAVE_38}};

  uiHub(PAGE_SETTINGS, tiles);
}

//
// Only rows
//

void page_S_HEAT(void)  { ROWS(PAGE_S_HEAT); }
void page_S_SPEED(void) { ROWS(PAGE_S_SPEED); }
void page_S_PRINT(void) { ROWS(PAGE_S_PRINT); }
void page_CHOP(void)    { ROWS(PAGE_CHOP); }
void page_CABLE(void)   { ROWS(PAGE_CABLE); }

//
// Filament
//

static void openKinds(void)  { uiOpen(PAGE_KINDS); }
static void openPush(void)   { uiOpen(PAGE_PUSH); }
static void openEsteps(void) { uiOpen(PAGE_ESTEPS); }

void page_S_FIL(void)
{
  static const UI_ACTION actions[] = {
    {"Filament kinds", "Names, heat and colour", 0, openKinds},
    {"Push or pull", "", F_NOPRINT, openPush},
    {"Measure the extruder", "Finds the steps for the filament", F_NOPRINT, openEsteps}};

  LIST(PAGE_S_FIL, actions);
}

//
// Axes
//

static void zeroHere(void)
{
  if (uiSure("Set zero here?", "The point under the nozzle becomes zero. At most 2 mm away from the old one.", "Set zero", UI_PANEL)) uiZeroHere();
}

static const char * backNext(uint8_t step) { return step ? NULL : "G61 X Y Z S0 F3000"; }

static void backEnd(uint8_t how)
{
  if (how == UI_END_DONE) uiGood("It is there");
}

static bool noPlace;
static bool placeLine(const char * line) { if (strstr(line, "No Saved")) noPlace = true; return true; }

static void place(void)
{
  static const char * const items[] = {"Remember this place", "Go back to it", "Forget it"};
  static const UI_JOB job = {"Going back", "The head moves to the remembered place. Keep your hands out.", backNext, NULL, NULL, backEnd, NULL, UI_STOP_NEXT, NULL};
  int8_t i = uiSheet(items[0], items, 3, -1);

  if (i < 0) return;
  if (i < 2 && !uiHomed()) { uiNotice(I_INFO_28, C_SUN, "Home first"); return; }  // a place counts only from the start of the axes

  if (i != 1)
  {
    if (uiSend(i ? "G60 D0" : "G60 S0") == UI_SENT) uiGood(i ? "Forgotten" : "Remembered until switched off");
    return;
  }

  noPlace = false;
  if (!uiQuestion("G60", placeLine)) return;
  if (noPlace) uiNotice(I_INFO_28, C_SUN, "No place is remembered");
  else if (uiSure("Go back to it?", "The head and the bed move. Is the way free?", "Go there", UI_PANEL)) uiJobStart(&job);
}

void page_S_AXES(void)
{
  static const UI_ACTION actions[] = {
    {"Set zero here", "At most 2 mm from the old one", F_NOPRINT | F_CONFIRM, zeroHere},
    {"Remember this place", "Remember, go back, forget", F_NOPRINT, place}};

  LIST(PAGE_S_AXES, actions);
}

//
// Motors
//

static uint8_t chipsGood;  // one bit for each of X, Y, Z, E

static bool chipLine(const char * line)
{ // "Testing X connection... OK", or "... Error: All LOW"
  if (strncmp(line, "Testing ", 8)) return true;

  const char * axis = strchr("XYZE", line[8]);

  if (axis && strstr(line, "OK")) chipsGood |= 1 << (axis - "XYZE");
  return true;
}

static void checkChips(void)
{
  char bad[9] = "", text[100];

  chipsGood = 0;
  if (!uiQuestion("M122", chipLine)) return;

  for (uint8_t i = 0, n = 0; i < 4; i++)
    if (!(chipsGood & 1 << i)) { bad[n++] = ' '; bad[n++] = "XYZE"[i]; bad[n] = '\0'; }
  snprintf(text, sizeof(text), "No answer from%s. Is the main power on? USB alone is not enough.", bad);

  bool fine = !bad[0];

  if (uiAsk(&(UI_ASK) {fine ? "All motor chips answer" : "Not all motor chips answer", fine ? "X, Y, Z and the filament motor." : text, "Details", NULL, "OK", UI_PANEL, fine ? I_CHECK_38 : I_WARN_38}) == UI_ASK_LEFT)
    terminalAsk("M122");
}

static void openChop(void) { uiOpen(PAGE_CHOP); }

void page_S_MOTOR(void)
{
  static const UI_ACTION actions[] = {
    {"Check the motor chips", "", F_NOPRINT, checkChips},
    {"Chip timing", "For people who tune motor chips", F_NOPRINT, openChop}};

  LIST(PAGE_S_MOTOR, actions);
}

//
// Save and undo, 3.6 and 6.9
//

static void undo(void) { uiHeadTap(UI_ID_UNDO); }

// both ways to the stick take a second, and end by themselves
static UI_COPY copyWait(void)
{
  uiBehind(true);
  while (uiCopyState() == UI_COPY_RUNS) loopProcess();
  uiBehind(false);

  if (uiCopyState() == UI_COPY_NOSTICK) uiTell(I_USB_38, "No USB stick", "Put a stick into the screen first.");
  return uiCopyState();
}

static void copyWrite(void)
{
  uiCopyWrite();

  UI_COPY how = copyWait();

  if (how == UI_COPY_GOOD) uiGood("The copy is on the stick");
  else if (how == UI_COPY_BAD) failed("The stick may be full or locked. The last copy is still there.");
  uiCopyForget();
}

// what would change, and what is left out. The names are those of the table
static void copyNames(void)
{
  const char * items[40];
  uint8_t n = 0;

  for (uint8_t i = 0; i < UI_ROW_COUNT && n < COUNT(items); i++)
    if (uiCopyRow(i) == UI_COPY_SEND) items[n++] = uiRows[i].name;

  uiSheet("These change", items, n, -1);
}

static void copyRead(void)
{
  uiCopyRead();

  UI_COPY how = copyWait();
  uint8_t n = uiCopyCount(UI_COPY_SEND), outside = uiCopyCount(UI_COPY_OUTSIDE);
  char question[30], text[160];

  if (how == UI_COPY_NOFILE) uiTell(I_USB_38, "No copy on this stick", "Use \"Copy to the stick\" first.");
  else if (how == UI_COPY_BAD) failed("The copy cannot be read.");
  else if (how == UI_COPY_GOOD && n + outside == 0) uiGood("The printer has the same values");
  else if (how == UI_COPY_GOOD)
  {
    snprintf(question, sizeof(question), n == 1 ? "Change 1 value?" : "Change %u values?", n);
    snprintf(text, sizeof(text), "Copy of %s. %sMeasure the bed afterwards.", uiCopyFrom()[0] ? uiCopyFrom() : "another printer", uiCopyCount(UI_COPY_MOTOR) ? "Without motor strength. " : "");
    if (outside) sprintf(text + strlen(text), " %u not allowed here.", outside);

    UI_ANSWER a;

    while ((a = uiAsk(&(UI_ASK) {question, text, "Load it", "Show", "Back", UI_PANEL, I_NONE})) == UI_ASK_MIDDLE) copyNames();
    if (a == UI_ASK_LEFT && uiCopyLoad()) return;  // it forgets the list itself
  }
  uiCopyForget();
}

static void factory(void)
{
  static const UI_ASK ask = {"Back to factory values?", "The nozzle height and the bed map are kept. Make a copy first.", "Do it", "Copy first", "Back", UI_REDBUTTON, I_WARN_38};
  UI_ANSWER a = uiAsk(&ask);

  if (a == UI_ASK_LEFT) uiFactory();
  if (a == UI_ASK_MIDDLE) copyWrite();
}

static void showAll(void) { terminalAsk("M503 S0"); }

static bool memoryGood;
static bool memoryLine(const char * line) { if (strstr(line, "EEPROM OK")) memoryGood = true; return true; }

static void checkMemory(void)
{
  memoryGood = false;
  if (!uiQuestion("M504", memoryLine)) return;
  if (memoryGood) uiGood("The memory is fine");
  else uiTell(I_WARN_38, "The saved values are damaged", "Load your copy or the factory values, then press Save.");
}

void page_SAVE(void)
{
  static const UI_ACTION actions[] = {
    {"Save now", "Keeps your changes in the printer", F_NOPRINT, uiSave},
    {"Undo my changes", "Back to what was saved last", F_NOPRINT | F_CONFIRM, undo},
    {"Copy to the stick", "For after an update", F_NOPRINT, copyWrite},
    {"Load from the stick", "Asks before it starts", F_NOPRINT | F_CONFIRM, copyRead},
    {"Factory values", "Height and map are kept", F_NOPRINT | F_CONFIRM, factory},
    {"Show all values", "", F_NOPRINT, showAll},
    {"Check the memory", "", F_NOPRINT, checkMemory}};

  LIST(PAGE_SAVE, actions);
}

//
// Brightness, for everybody
//

enum { BRIGHT_GOOD = 1, BRIGHT_BUTTON };  // two buttons for each line

static uint8_t brightRow(uint8_t i) { return uiRow(i ? "@lcd_idle_brightness" : "@lcd_brightness"); }

static void brightPaint(void)
{
  uiHead(BRIGHT_GOOD, "Brightness", true);

  for (uint8_t i = 0; i < 2; i++)
  {
    char value[12];

    uiNumberText(value, sizeof(value), uiValue[brightRow(i)], 0, "%");
    uiStepper(BRIGHT_BUTTON + 2 * i, BRIGHT_BUTTON + 1 + 2 * i, 72 + 74 * i, 58, i ? "When idle" : "Now", NULL, value);
  }

  uiButton(BRIGHT_GOOD, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, "Good");
}

static void brightTap(uint8_t id, UI_EVENT event)
{
  if (id == BRIGHT_GOOD) { CLOSE_MENU(); return; }

  uint8_t i = (id - BRIGHT_BUTTON) / 2, row = brightRow(i);

  uiSet(row, uiStepped(row, uiValue[row], (id - BRIGHT_BUTTON) % 2 ? 1 : -1));
  uiDirty(280, 72 + 74 * i, 104, 58);
}

void page_BRIGHT(void)
{
  static const UI_PAGE p = {brightPaint, brightTap, NULL};

  if (uiMayOpen(PAGE_BRIGHT)) uiRun(&p);
}

//
// Screen
//

static void adjustTouch(void)
{
  uiAdjustTouch();
  storePara();
  uiDirtyAll();
  uiGood("The touch is adjusted");
}

static void openCable(void) { uiOpen(PAGE_CABLE); }

static void normalValues(void)
{
  if (!uiSure("Our normal values?", "Everything about the screen, the filament kinds, the pause and your own buttons goes back.", "Do it", UI_PANEL)) return;

  uiPrefsNormal();
  uiDirtyAll();
  uiGood("Normal values");
}

void page_SCREEN(void)
{
  static const UI_ACTION actions[] = {
    {"Adjust the touch", "Press three points", F_NOPRINT, adjustTouch},
    {"Cable", "How it talks to the printer", F_NOPRINT, openCable},
    {"Our normal values", "Sets all values of the screen back", F_NOPRINT | F_CONFIRM, normalValues}};

  LIST(PAGE_SCREEN, actions);
}
