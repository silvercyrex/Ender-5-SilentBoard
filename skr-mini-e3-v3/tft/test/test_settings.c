// Settings, system, Terminal. Package P4. That every page of the helper asks first is in test_core.c, "gates"
#include <direct.h>
#include "tools.h"
#include "ui_inside.h"

const char * uiNoticeText(void);  // ui.c, only for tests
extern int simWriteFull;

static const char * lastSent(void)  // the newest command, without its time
{
  static char line[130]; const char * log = marlinLog(), * p = log + strlen(log);
  if (p > log) p--;
  while (p > log && p[-1] != '\n') p--;
  for (int i = 0; *p && i < 2; p++) i += *p == ' ';
  snprintf(line, sizeof line, "%.*s", (int) strcspn(p, "\n"), p);
  return line;
}

#define SHOWS(t) do { if (!shows(t)) { const SEEN * l; int n = seenAll(&l); fails++; printf("FAIL %s:%d: not on the page: %s\n ", __FILE_NAME__, __LINE__, t); \
  for (int k = 0; k < n; k++) if (!l[k].button && !l[k].picture) printf(" [%s]", l[k].text); printf("\n"); } } while (0)

// opens a page as from the beginning: everything is read from the printer again. Not over HOME, that asks about changes
static void again(uint8_t page) { infoMenu.cur = 0; openPage(page); simRun(SEC(2)); }
static void testTechnical(void)  // the answer does not count any more after a page for everybody was open
{
  boot(); openPage(PAGE_SETTINGS); CHECK(uiShows(PAGE_SETTINGS)); simPicture("settings");
  uiOpen(PAGE_SYSTEM); simRun(300); CHECK(uiShows(PAGE_SYSTEM) && !boxOpen()); simPicture("system");
  uiOpen(PAGE_TERMINAL); simRun(300); CHECK(uiShows(PAGE_TERMINAL) && !boxOpen()); simPicture("terminal");
  goHome(); uiOpen(PAGE_SETTINGS); simRun(300); CHECK(boxOpen()); boxNo(); CHECK(uiShows(PAGE_HOME));
}

static void testTiles(void)  // every tile opens its page, and the arrow goes back to the tiles
{
  static const struct { uint8_t hub, to[8]; } hubs[] = {
    {PAGE_HELPER, {PAGE_BED, PAGE_HEIGHT, PAGE_VIB, PAGE_MOVE, PAGE_HEAT, PAGE_TUNE, PAGE_SETTINGS, PAGE_SYSTEM}},
    {PAGE_SETTINGS, {PAGE_S_HEAT, PAGE_S_FIL, PAGE_S_SPEED, PAGE_S_AXES, PAGE_S_MOTOR, PAGE_S_PRINT, PAGE_OWN, PAGE_SAVE}},
    {PAGE_SYSTEM, {PAGE_ABOUT, PAGE_STATS, PAGE_SWITCHES, PAGE_CARD, PAGE_SCREEN, PAGE_MESSAGES, PAGE_TERMINAL, PAGE_RESTART}}};
  boot(); marlin.homed = true;
  for (int h = 0; h < 3; h++)
  {
    openPage(hubs[h].hub); simRun(300);
    for (int i = 0; i < 8; i++)
    {
      tapId(2 + i); simRun(300); while (boxOpen()) boxYes();
      if (!uiShows(hubs[h].to[i])) { fails++; printf("FAIL tile %d of %s does not open %s\n", i, pageName(hubs[h].hub), pageName(hubs[h].to[i])); }
      if (uiShows(hubs[h].to[i])) { tapBack(); simRun(300); }
      if (!uiShows(hubs[h].hub)) again(hubs[h].hub);
    }
    goHome();
  }
}

static void testWhilePrinting(void)
{
  boot(); marlin.homed = true; marlin.nozzle = 205; marlin.bed = 58; startOwnPrint();
  uiOpen(PAGE_SETTINGS); simRun(300); CHECK(boxOpen()); boxNo(); CHECK(printPage());
  uiOpen(PAGE_SETTINGS); simRun(300); boxYes(); CHECK(uiShows(PAGE_SETTINGS)); simPicture("settings-printing");
  CHECK(canTap("Speed") && !canTap("Axes") && !canTap("Save and undo"));
  uiOpen(PAGE_TERMINAL); simRun(300); CHECK(uiShows(PAGE_SETTINGS));  // not while printing
  uiOpen(PAGE_S_AXES); simRun(300); CHECK(uiShows(PAGE_SETTINGS));

  // the counters can be looked at, but not be deleted. SCREEN changes only what does not disturb
  uiOpen(PAGE_STATS); simRun(SEC(1)); SHOWS("12"); CHECK(!canTap("Set to zero")); simPicture("stats-printing"); tapText("OK"); simRun(200);
  uiOpen(PAGE_SCREEN); simRun(500); CHECK(!canTap("Adjust the touch") && !canTap("Our normal values")); simPicture("screen-printing"); tapBack();
  uiOpen(PAGE_RESTART); simRun(500); CHECK(canTap("Emergency stop") && canTap("Skip the waiting") && !canTap("Stop all moves") && !canTap("Everything off")); simPicture("restart-printing"); tapBack();
  direct(uiGoHome); CHECK(printPage()); uiOpen(PAGE_SETTINGS); simRun(300); CHECK(boxOpen()); boxNo(); CHECK(printPage() && isPrinting());
}

//
// Every row of the table: changed on its page like a person does it, then the page is opened again and shows what the printer has
//

static bool isOwnCode(uint8_t i) { return uiRows[i].code[0] == '@'; }
static bool isLocked(uint8_t i) { return (uiRows[i].flags & F_LOCKED) || !strcmp(uiUnit(i), "locked"); }

static void valueOf(uint8_t i, char * out, int size)  // as the list shows it
{
  const char * unit = uiUnit(i); int32_t v = uiValue[i];
  if (!strcmp(unit, "T")) snprintf(out, size, v ? "on" : "off");
  else if (strchr(unit, '/') && strncmp(unit, "mm", 2)) { char copy[80]; snprintf(copy, sizeof copy, "%s", unit); char * w = strtok(copy, "/"); while (v-- > 0) w = strtok(NULL, "/"); snprintf(out, size, "%s", w); out[0] = toupper(out[0]); }
  else uiNumberText(out, size, v, uiRows[i].scale & 15, unit);
}

static bool rowShows(uint8_t i)  // the line with this name has the value at its right end
{
  char want[40]; const SEEN * s; int y = -1;
  valueOf(i, want, sizeof want);
  for (int turn = 0; turn < 8; turn++)
  {
    int n = seenAll(&s);
    for (int k = 0; k < n; k++) if (!s[k].button && s[k].y > 50 && !strcmp(s[k].text, uiRows[i].name)) y = s[k].y;
    for (int k = 0; k < n; k++) if (!s[k].button && s[k].y == y && !strcmp(s[k].text, want)) return true;
    if (y >= 0) break;
    simTouch(436, 255);
  }
  printf("  wanted [%s]:", want); int n = seenAll(&s); for (int k = 0; k < n; k++) if (!s[k].button && !s[k].picture) printf(" [%s]", s[k].text); printf("\n");
  return false;
}

static void typeValue(uint8_t i, int32_t v)
{
  char t[24]; uiNumberText(t, sizeof t, v, uiRows[i].scale & 15, "");
  tapText("Type it");
  for (char * c = t; *c; c++) tapText((char []) {*c, 0});
  tapText("Use it");
}

static int changed, notThere, fixed;

static void changeRow(uint8_t i)
{
  const UI_ROW * r = &uiRows[i]; const char * unit = uiUnit(i); int32_t old, want; int before = fails;
  bool sw = !strcmp(unit, "T"), choice = strchr(unit, '/') && strncmp(unit, "mm", 2), missing = marlin.old && (!strncmp(r->code, "M710", 4) || !strncmp(r->code, "M210", 4));

  uiListForget(); again(r->page); if (!uiShows(r->page)) { fails++; printf("FAIL %s does not open\n", pageName(r->page)); return; }
  for (int k = 0; k < 8 && !shows(r->name); k++) simTouch(436, 255);
  if (missing) { SHOWS("This printer does not report it"); CHECK(!canTap(r->name) && uiValue[i] == UI_UNKNOWN); notThere++; return; }
  if (isLocked(i))
  { // it can be read, a tap does nothing
    marlinLogClear(); if (canTap(r->name)) tapText(r->name);
    CHECK(uiShows(r->page) && !boxOpen() && !marlinLog()[0]); fixed++; return;
  }

  old = uiValue[i]; if (old == UI_UNKNOWN) { fails++; printf("FAIL %s has no value\n", r->name); return; }
  want = sw ? !old : choice ? (old == r->max ? r->min : old + 1) : uiStepped(i, old, 1);
  if (want == old) want = uiStepped(i, old, -1);
  marlinLogClear(); tapText(r->name);
  if (r->flags & F_EXPERT) { CHECK(boxOpen()); SHOWS("Only change this if you know why."); boxNo(); CHECK(uiValue[i] == old && uiShows(r->page)); tapText(r->name); boxYes(); }
  if (choice) { char w[40]; int32_t is = uiValue[i]; uiValue[i] = want; valueOf(i, w, sizeof w); uiValue[i] = is; tapRow(w); }
  else if (!sw)
  {
    CHECK(shows(r->name) && canTap("Use it") && !marlinLog()[0]);
    int32_t far = r->max - r->min > 4 * r->step ? uiStepped(i, want, want > old ? 1 : -1) : want;  // typed, every second row
    if (i % 2 && far >= 0 && far != old && uiAllowed(i, far)) { want = far; typeValue(i, want); } else tapId(want > old ? 3 : 2);
    tapText("Use it");
  }
  if (r->flags & F_CONFIRM) { CHECK(boxOpen()); SHOWS("Change \""); CHECK(uiValue[i] == old); boxYes(); }
  if (!strcmp(r->code, "@rotated_ui")) pressCrosses();
  simRun(1500);
  if (!isOwnCode(i) && strcmp(r->code, "=M84") && strcmp(r->code, "=FAN") && !marlinLog()[0]) { fails++; printf("FAIL %s sends nothing\n", r->name); }

  if (!strcmp(r->name, "Shift the whole map")) { CHECK(marlinSaw("G29 P6 C") && uiValue[i] == 0); changed++; return; }  // moves the map by so much, and stands at 0 again
  if (strcmp(r->code, "M211 S")) again(r->page);  // the edges are on again as soon as the helper goes
  if (uiValue[i] != want || !rowShows(i)) { fails++; printf("FAIL %s on %s: %ld, wanted %ld, was %ld, sent %s\n", r->name, pageName(r->page), (long) uiValue[i], (long) want, (long) old, lastSent()); }
  if (fails == before) changed++;
  if (!strcmp(r->code, "@rotated_ui")) { again(r->page); tapRow(r->name); boxYes(); pressCrosses(); CHECK(uiValue[i] == old); }
}

static void rows(bool old)
{
  static const uint8_t mine[] = {PAGE_S_HEAT, PAGE_S_FIL, PAGE_S_SPEED, PAGE_S_AXES, PAGE_S_MOTOR, PAGE_S_PRINT, PAGE_CHOP, PAGE_SCREEN, PAGE_CABLE,
                                 PAGE_SENSOR, PAGE_MAPSET, PAGE_SHAPE};  // the last three: pages of others, the rest of the table
  marlin.old = old; boot(); marlin.homed = true;
  for (int p = 0; p < COUNT(mine); p++)
    for (int i = 0; i < UI_ROW_COUNT; i++) if (uiRows[i].page == mine[p]) changeRow(i);
  printf("ROWS changed %d, fixed %d, not in this printer %d\n", changed, fixed, notThere);
  CHECK(changed > 70 && notThere == (old ? 7 : 0));

  // all of them at once, saved: after off and on they are still there
  int32_t keep[UI_ROW_COUNT]; memcpy(keep, uiValue, sizeof keep);
  openPage(PAGE_S_SPEED); simRun(SEC(2)); memcpy(keep, uiValue, sizeof keep); CHECK(canTap("Save")); tapText("Save"); simRun(SEC(3)); CHECK(!canTap("Save")); marlinRestart(); simRun(SEC(12));
  openPage(PAGE_S_SPEED); simRun(SEC(3));
  for (int i = 0; i < UI_ROW_COUNT; i++)
    if (uiRows[i].code[0] == 'M' && uiValue[i] != keep[i] && uiValue[i] != UI_UNKNOWN && strncmp(uiRows[i].code, "M211", 4) && strncmp(uiRows[i].code, "M420", 4)) { fails++; printf("FAIL %s is %ld after off and on, was %ld\n", uiRows[i].name, (long) uiValue[i], (long) keep[i]); }
}
static void testRows(void)      { rows(false); }
static void testRowsOld(void)   { rows(true); }

//
// SAVE
//

static void ownStick(const char * name)
{ // the tests run at the same time, so this one has a stick of its own
  static char dir[40]; char path[90]; static const char * const f[] = {"printer-settings.gcode", "printer-settings-old.gcode", "printer-settings.new"};
  sprintf(dir, "stick-%s", name); _mkdir(dir); simStickDir = dir;
  for (int i = 0; i < 3; i++) { sprintf(path, "%s/%s", dir, f[i]); remove(path); }
}

static void setRow(const char * code, int32_t v) { CHECK(uiSet(uiRow(code), v) == UI_SENT); simRun(700); }

static void testSave(void)
{
  boot(); marlin.homed = true; ownStick("save"); openPage(PAGE_SAVE); simRun(300); simPicture("save"); CHECK(!canTap("Save")); simTouch(436, 255); simPicture("save-2");

  again(PAGE_S_SPEED); setRow("M203 X", 310); uiListForget(); again(PAGE_SAVE); CHECK(uiUnsaved && canTap("Save") && canTap("Undo")); simPicture("save-changed");

  // Undo asks, and brings the old value back
  marlinLogClear(); tapRow("Undo my changes"); SHOWS("Undo all changes since the last save?"); boxNo(); CHECK(!marlinSaw("M501") && marlinValue("M203", 'X') == 310);
  tapRow("Undo my changes"); boxYes(); simRun(SEC(4)); CHECK(marlinSaw("M501") && marlinValue("M203", 'X') == 500 && !uiUnsaved);

  // Save now
  setRow("M203 X", 320); marlinLogClear(); uiListForget(); again(PAGE_SAVE); tapRow("Save now"); simRun(SEC(3)); CHECK(marlinSaw("M500") && marlinStored("M203", 'X') == 320 && !uiUnsaved); NOTICE("Saved");

  // Factory: nozzle height stays, all others go back. "Copy first" is the way out before it
  marlinSetValue("M851", 'Z', -2.35); marlinLogClear();
  tapRow("Factory values"); layoutIs("ASK", "factory"); simPicture("save-factory"); boxNo(); CHECK(!marlinSaw("M502"));
  tapRow("Factory values"); tapText("Copy first"); simRun(SEC(2)); NOTICE("The copy is on the stick"); CHECK(!marlinSaw("M502"));
  tapRow("Factory values"); boxYes(); simRun(SEC(5)); CHECK(marlinSaw("M502") && marlinValue("M203", 'X') == 500 && fabs(marlinValue("M851", 'Z') + 2.35) < .001 && uiUnsaved && !marlinSaw("M500"));

  // the memory
  uiListForget(); marlinLogClear(); again(PAGE_SAVE); tapRow("Check the memory"); simRun(SEC(1)); CHECK(marlinSaw("M504")); NOTICE("The memory is fine");
  marlin.eepromBad = true; tapRow("Check the memory"); simRun(SEC(1)); SHOWS("The saved values are damaged"); simPicture("save-damaged"); boxOk(); marlin.eepromBad = false;

  // all values stand in the terminal
  marlinLogClear(); tapRow("Show all values"); simRun(SEC(2)); CHECK(uiShows(PAGE_TERMINAL) && marlinSaw("M503 S0")); SHOWS("M603 L50"); simPicture("terminal-values"); tapBack(); simRun(300); CHECK(uiShows(PAGE_SAVE));

  // the printer is silent: it says so, and the page goes on
  marlin.mute = true; tapRow("Check the memory"); simRun(SEC(2)); SHOWS("The saved values are damaged"); boxOk(); marlin.mute = false;
}

static void testCopy(void)
{
  boot(); marlin.homed = true; ownStick("copy"); openPage(PAGE_SAVE); simRun(300);

  simStick = false; tapRow("Copy to the stick"); simRun(300); SHOWS("No USB stick"); simPicture("copy-nostick"); boxOk();
  tapRow("Load from the stick"); simRun(300); SHOWS("No USB stick"); boxOk(); simStick = true;
  tapRow("Load from the stick"); simRun(300); SHOWS("No copy on this stick"); simPicture("copy-nofile"); boxOk();

  simWriteFull = 100; tapRow("Copy to the stick"); simRun(SEC(2)); SHOWS("That did not work"); simPicture("copy-full"); boxOk(); simWriteFull = -1;
  tapRow("Copy to the stick"); simRun(SEC(2)); NOTICE("The copy is on the stick"); simPicture("copy-done");
  tapRow("Load from the stick"); simRun(SEC(2)); NOTICE("The printer has the same values"); CHECK(!boxOpen());

  // three values are different now, on the printer
  marlinSetValue("M203", 'X', 300); marlinSetValue("M900", 'K', .05); marlinSetValue("M906", 'X', 600);
  marlinLogClear(); tapRow("Load from the stick"); simRun(SEC(2)); SHOWS("Change 3 values?"); char of[60]; snprintf(of, sizeof of, "Copy of %s", marlinName(SIM_BOARD)); SHOWS(of); CHECK(!marlinSaw("M203 X")); simPicture("copy-ask");
  tapText("Show"); SHOWS("Pressure advance"); SHOWS("Top speed X"); simPicture("copy-names"); tapBack(); SHOWS("Change 3 values?");
  boxNo(); simRun(300); CHECK(!marlinSaw("M203 X") && uiCopyState() == UI_COPY_IDLE && uiShows(PAGE_SAVE));
  tapRow("Load from the stick"); simRun(SEC(2)); boxYes(); simRun(SEC(2)); NOTICE("Not saved yet");
  CHECK(marlinValue("M203", 'X') == 500 && marlinValue("M900", 'K') == 0 && marlinValue("M906", 'X') == 580 && uiUnsaved && !marlinSaw("M500"));

  // a copy of the other board, with a value that is not allowed
  FILE * f = fopen("stick-copy/printer-settings.gcode", "wb"); fprintf(f, "; Ender 5 settings, %s\n  M203 X9000 Y200\n  M906 X700 Y700\n  M900 K0.1\nG28\n", marlinName(!SIM_BOARD)); fclose(f);
  marlinLogClear(); tapRow("Load from the stick"); simRun(SEC(2)); while (boxOpen() && !shows("Load it")) boxNo();
  SHOWS("Change 2 values?"); SHOWS("Without motor strength."); SHOWS("1 not allowed here."); simPicture("copy-other"); boxYes(); simRun(SEC(4));
  CHECK(marlinValue("M203", 'Y') == 200 && marlinValue("M203", 'X') == 500 && marlinValue("M906", 'X') == 580 && !marlinSaw("G28"));

  // a print of OctoPrint begins while it is loaded: nothing more is sent
  marlinSetValue("M203", 'Y', 400); tapRow("Load from the stick"); simRun(SEC(2)); while (boxOpen() && !shows("Load it")) boxNo();
  startRemotePrint(); CHECK(!boxOpen() && !uiJobRuns());
}

//
// Axes and motors: what is not a row
//

static void testAxes(void)
{
  boot(); openPage(PAGE_S_AXES); simRun(SEC(1)); simPicture("axes");
  tapRow("Set zero here"); SHOWS("Set zero here?"); simPicture("axes-zero"); boxYes(); simRun(300); NOTICE("Home first"); CHECK(!marlinSaw("M428"));
  tapRow("Remember this place"); simPicture("axes-place"); tapRow("Remember this place"); simRun(300); NOTICE("Home first"); CHECK(!marlinSaw("G60"));

  uiSend("G28"); simRun(SEC(8)); marlin.pos[0] = 1; marlin.pos[1] = -1; simRun(SEC(3));
  tapRow("Set zero here"); boxNo(); CHECK(!marlinSaw("M428")); tapRow("Set zero here"); boxYes(); simRun(SEC(3)); CHECK(marlinSaw("M428"));
  while (boxOpen()) boxNo();
  if (!uiShows(PAGE_S_AXES)) openPage(PAGE_S_AXES);

  tapRow("Remember this place"); tapRow("Go back to it"); simRun(SEC(1)); NOTICE("No place is remembered"); CHECK(!marlinSaw("G61"));
  marlin.pos[0] = 100; marlin.pos[1] = 90; marlin.pos[2] = 30;
  tapRow("Remember this place"); tapRow("Remember this place"); simRun(SEC(1)); CHECK(marlinSaw("G60 S0")); NOTICE("Remembered");
  marlin.pos[0] = 10; marlin.pos[1] = 10; marlin.pos[2] = 50; marlinLogClear();
  tapRow("Remember this place"); tapRow("Go back to it"); simRun(SEC(1)); SHOWS("Is the way free?"); boxNo(); CHECK(!marlinSaw("G61"));
  tapRow("Remember this place"); tapRow("Go back to it"); simRun(SEC(1)); boxYes(); simRun(SEC(2)); CHECK(marlinSaw("G61 X Y Z S0") && marlin.pos[0] == 100 && marlin.pos[2] == 30 && uiShows(PAGE_S_AXES));
  tapRow("Remember this place"); tapRow("Forget it"); simRun(SEC(1)); CHECK(marlinSaw("G60 D0"));
  tapRow("Remember this place"); tapRow("Go back to it"); simRun(SEC(1)); NOTICE("No place is remembered");
}

static void testMotors(void)
{
  boot(); openPage(PAGE_S_MOTOR); simRun(SEC(1)); simPicture("motors");
  marlinLogClear(); tapRow("Check the motor chips"); simRun(SEC(1)); CHECK(marlinSaw("M122")); SHOWS("All motor chips answer"); simPicture("motors-good"); boxNo(); CHECK(uiShows(PAGE_S_MOTOR));
  marlin.chipsDead = 10; tapRow("Check the motor chips"); simRun(SEC(1)); SHOWS("Not all motor chips answer"); SHOWS("No answer from Y E."); simPicture("motors-bad");
  tapText("Details"); simRun(SEC(2)); CHECK(uiShows(PAGE_TERMINAL)); SHOWS("All LOW"); simPicture("terminal-chips"); tapBack(); simRun(200); CHECK(uiShows(PAGE_S_MOTOR));
  marlin.mute = true; tapRow("Check the motor chips"); simRun(SEC(1)); SHOWS("No answer from X Y Z E."); simPicture("motors-silent"); boxNo(); marlin.mute = false;
  tapRow("Chip timing"); simRun(SEC(1)); CHECK(uiShows(PAGE_CHOP)); simPicture("chop");

  // the printer stops answering in the middle of the question
  tapBack(); marlin.alive = false; tapRow("Check the motor chips"); CHECK(uiJobRuns()); simRun(SEC(3)); NOTICE("The printer is busy"); simRun(SEC(60)); CHECK(!uiJobRuns()); marlinRestart(); simRun(SEC(10));
}

//
// Screen and brightness
//

static void testScreen(void)
{
  boot(); openPage(PAGE_BRIGHT); layoutIs("BRIGHT", ""); simPicture("bright");
  int light = simLight, value = uiValue[uiRow("@lcd_brightness")];
  tapId(3); CHECK(uiValue[uiRow("@lcd_brightness")] == value + 10 && simLight > light); tapId(2); tapId(2); CHECK(uiValue[uiRow("@lcd_brightness")] == value - 10 && simLight < light);
  for (int i = 0; i < 12; i++) tapId(4);
  CHECK(uiValue[uiRow("@lcd_idle_brightness")] == 10); SHOWS("10\xC2\xA0%"); for (int i = 0; i < 12; i++) tapId(5); SHOWS("100\xC2\xA0%"); simPicture("bright-full");
  tapText("Good"); CHECK(uiShows(PAGE_HOME));

  openPage(PAGE_SCREEN); simPicture("screen"); simTouch(436, 255); simPicture("screen-2");
  tapRow("Colours"); tapRow("Light"); simRun(300); CHECK(uiPrefs.light); again(PAGE_SCREEN); simPicture("screen-light"); openPage(PAGE_SETTINGS); simPicture("settings-light"); openPage(PAGE_SYSTEM); simPicture("system-light"); openPage(PAGE_OWN); simPicture("own-light");
  openPage(PAGE_STATS); simRun(SEC(1)); simPicture("stats-light"); openPage(PAGE_SWITCHES); marlin.pressed[1] = true; simRun(SEC(3)); simPicture("switches-light"); openPage(PAGE_ABOUT); simPicture("about-light"); openPage(PAGE_TERMINAL); simRun(500); simPicture("terminal-light"); openPage(PAGE_BRIGHT); simPicture("bright-light");

  strcpy(uiPrefs.own[5].commands, "G28"); uiListForget(); again(PAGE_SCREEN); tapRow("Our normal values"); SHOWS("Our normal values?"); simPicture("screen-normal"); boxNo(); CHECK(uiPrefs.light);
  tapRow("Our normal values"); boxYes(); simRun(300); CHECK(!uiPrefs.light && !uiPrefs.own[5].commands[0] && uiValue[uiRow("@lcd_idle_brightness")] == uiRows[uiRow("@lcd_idle_brightness")].def);

  tapRow("Adjust the touch"); simPicture("screen-cross"); pressCrosses(); NOTICE("The touch is adjusted"); CHECK(uiShows(PAGE_SCREEN)); tapRow("Cable"); CHECK(uiShows(PAGE_CABLE)); simPicture("cable"); simTouch(436, 255); simPicture("cable-2");
}

//
// System
//

static void testSystem(void)
{
  boot(); openPage(PAGE_ABOUT); simRun(500); SHOWS(marlinName(SIM_BOARD)); SHOWS("Marlin 2.1.3"); simPicture("about"); tapBack();

  openPage(PAGE_STATS); CHECK(shows("...") || shows("12")); simRun(SEC(1)); SHOWS("12"); SHOWS("10"); SHOWS("1d 2h 3m 4s"); SHOWS("5h 6m 7s"); SHOWS("123.4m"); SHOWS("Not finished"); simPicture("stats");
  marlinLogClear(); tapText("Set to zero"); SHOWS("Set all counters to zero?"); simPicture("stats-ask"); boxNo(); CHECK(!marlinSaw("M78 S78"));
  tapText("Set to zero"); boxYes(); simRun(SEC(1)); CHECK(marlinSaw("M78 S78")); SHOWS("0.0m"); CHECK(!shows("12")); simPicture("stats-zero"); tapText("OK");

  openPage(PAGE_SWITCHES); simRun(SEC(2)); SHOWS("free"); CHECK(!shows("pressed")); simPicture("switches");
  marlin.pressed[0] = true; simRun(SEC(2)); SHOWS("pressed"); simPicture("switches-pressed"); marlin.pressed[0] = false; marlin.pressed[2] = true; simRun(SEC(2)); SHOWS("pressed"); marlin.pressed[2] = false; simRun(SEC(2)); CHECK(!shows("pressed"));
  marlin.mute = true; simRun(SEC(8)); SHOWS("..."); CHECK(!shows("free")); simPicture("switches-silent"); marlin.mute = false; simRun(SEC(7)); SHOWS("free");
  tapBack(); simRun(200); marlinLogClear(); simRun(SEC(5)); CHECK(!marlinSaw("M119"));  // only while it is open

  marlin.alive = false; simRun(SEC(1)); openPage(PAGE_STATS); simRun(SEC(1)); simPicture("stats-silent"); goHome();
}

static void testSystemOther(void)  // the other board
{
  marlin.board = !SIM_BOARD; boot(); openPage(PAGE_ABOUT); SHOWS(marlinName(!SIM_BOARD)); simPicture("about-other");
  openPage(PAGE_SWITCHES); marlin.pressed[2] = true; simRun(SEC(3)); SHOWS("pressed");
  openPage(PAGE_S_MOTOR); simRun(SEC(1)); tapRow("Check the motor chips"); simRun(SEC(1)); SHOWS("All motor chips answer"); boxNo();
}

static void testSystemOld(void)  // an older firmware, with another word for the sensor
{
  marlin.old = true; boot();
  openPage(PAGE_SWITCHES); marlin.pressed[2] = true; simRun(SEC(3)); SHOWS("pressed");
  openPage(PAGE_S_HEAT); simRun(SEC(2)); SHOWS("This printer does not report it"); simPicture("heat-old");
  openPage(PAGE_S_MOTOR); simRun(SEC(1)); tapRow("Check the motor chips"); simRun(SEC(1)); SHOWS("All motor chips answer"); boxNo();
}

static void testCard(void)
{
  boot(); openPage(PAGE_CARD); simPicture("card");
  marlinLogClear(); tapRow("Files on the card"); simRun(SEC(1)); CHECK(marlinSaw("M20 L")); SHOWS("Plant pot.gcode"); SHOWS("HOOK.GCO"); SHOWS("Parts/Clip for the cable.gcode"); simPicture("card-files");
  tapRow("Plant pot.gcode"); SHOWS("Delete Plant pot.gcode?"); simPicture("card-delete"); boxNo(); CHECK(!marlinSaw("M30"));
  tapRow("Files on the card"); simRun(SEC(1)); tapRow("Parts/Clip for the cable.gcode"); boxYes(); simRun(SEC(1)); CHECK(marlinSaw("M30 PARTS/CLIP~1.GCO")); NOTICE("Deleted");
  // a fault comes over the list, and the way to the helper leads to a page that uses the same memory: the list is gone then, not wrong
  tapRow("Files on the card"); simRun(SEC(1)); SHOWS("HOOK.GCO"); uiShowProblem(9, ""); simRun(300); uiOpen(PAGE_TERMINAL); simRun(SEC(2)); SHOWS("echo:DEBUG:off");
  tapBack(); simRun(300); if (uiShows(PAGE_PROBLEM)) tapText("OK"); simRun(300); CHECK(uiShows(PAGE_CARD) && !shows("Delete which file?"));

  tapRow("Files on the card"); simRun(SEC(1)); CHECK(shows("HOOK.GCO") && !shows("Clip")); tapRow("HOOK.GCO"); boxYes(); simRun(SEC(1)); CHECK(marlinSaw("M30 HOOK.GCO"));
  tapRow("Files on the card"); simRun(SEC(1)); tapRow("Plant pot.gcode"); boxYes(); simRun(SEC(1)); tapRow("Files on the card"); simRun(SEC(1)); NOTICE("The card is empty");

  tapRow("Take the card out"); simRun(SEC(1)); CHECK(marlinSaw("M22")); NOTICE("You can take it out now");
  tapRow("Files on the card"); simRun(SEC(1)); SHOWS("No card"); simPicture("card-none"); boxOk();
  marlin.noCard = true; tapRow("Card is in again"); simRun(SEC(1)); SHOWS("No card"); boxOk();
  marlin.noCard = false; tapRow("Card is in again"); simRun(SEC(1)); CHECK(marlinSaw("M21")); NOTICE("The card is ready");
}

static void testTerminal(void)
{
  boot(); openPage(PAGE_TERMINAL); if (!ready(PAGE_TERMINAL)) return;
  simRun(500); SHOWS("M111"); SHOWS("echo:DEBUG:off");
  marlinFromHost("M118 P0 hello there"); simRun(SEC(1)); CHECK(shows("hello there"));

  // a command: small letters become big ones, the words of a message do not
  marlinLogClear(); tapText("Write"); CHECK(canTap("Send")); typeText("m114"); simPicture("terminal-write"); tapText("Send"); simRun(SEC(1)); CHECK(marlinSaw("M114")); SHOWS("X:0.00"); simPicture("terminal-answer");
  tapText("Write"); typeText("m117 Hi you"); tapText("Send"); simRun(SEC(1)); CHECK(marlinSaw("M117 Hi you"));
  marlinLogClear(); tapText("Write"); typeText(" n1 m104 s250"); tapText("Send"); simRun(300); SHOWS("This is too hot"); boxOk(); CHECK(!marlinSaw("M104"));
  tapText("Write"); typeText("m190 s116"); tapText("Send"); simRun(300); boxOk(); CHECK(!marlinSaw("M190"));
  tapText("Write"); typeText("m104 s50"); tapText("Send"); simRun(500); CHECK(marlinSaw("M104 S50")); tapText("Write"); typeText("M104 S0"); tapText("Send"); simRun(500);
  tapText("Write"); tapText("Send"); CHECK(uiShows(PAGE_TERMINAL) && !boxOpen());  // nothing written, nothing sent

  // Debug: the flags come from the answer of the printer
  tapText("Debug"); SHOWS("Echo: off"); simPicture("terminal-debug"); tapRow("Info: off"); simRun(500); CHECK(marlin.debug == 2);
  tapText("Debug"); SHOWS("Info: on"); tapRow("Dry run, no heat: off"); simRun(500); CHECK(marlin.debug == 10);
  tapBack(); simRun(200); NOTICE("Dry run is on"); openPage(PAGE_TERMINAL); simRun(500);
  tapText("Debug"); SHOWS("Dry run, no heat: on"); tapRow("Dry run, no heat: on"); simRun(500); tapText("Debug"); tapRow("Info: on"); simRun(500); CHECK(marlin.debug == 0);

  // up and down. While one reads further up, new lines do not push the text away
  marlinFromHost("M118 P0 first of all"); for (int i = 0; i < 30; i++) { char s[60]; sprintf(s, "M118 P0 line %d with some words that do not fit into one", i); marlinFromHost(s); }
  simRun(SEC(2)); SHOWS("line 29"); CHECK(!shows("first of all")); simPicture("terminal-long");
  for (int i = 0; i < 40 && !shows("first of all"); i++) tapId(2);
  SHOWS("first of all"); marlinFromHost("M118 P0 something new"); simRun(SEC(1)); CHECK(shows("first of all") && !shows("something new")); simPicture("terminal-up");
  for (int i = 0; i < 40 && !shows("something new"); i++) tapId(3);
  SHOWS("something new");
  for (int i = 0; i < 300; i++) { char s[60]; sprintf(s, "M118 P0 %d", i); marlinFromHost(s); if (i % 40 == 39) simRun(SEC(1)); }  // much more than it can keep
  simRun(SEC(1)); SHOWS("299");
  char wide[120]; memset(wide, 'W', 100); wide[100] = '\n'; wide[101] = 0; portRaw(0, wide, 101); portRaw(0, "\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\xC3\xA4\xC3\xB6\xC3\xBC\n", 43); simRun(500); simPicture("terminal-wide"); CHECK(!seenCut()[0]);

  // without a printer: it opens from CONNECT, and what is written does not come out later
  goHome(); marlin.alive = false; simRun(SEC(60)); while (boxOpen()) boxNo();
  openPage(PAGE_TERMINAL); simRun(300); CHECK(uiShows(PAGE_TERMINAL)); if (!infoHost.connected) { tapText("Write"); typeText("G28"); tapText("Send"); NOTICE("The printer does not answer"); }
}

static void emergencyTest(void)
{
  marlinLogClear(); tapRow("Emergency stop"); layoutIs("ASK", "emergency"); boxNo(); CHECK(!marlin.killed);
  tapRow("Emergency stop"); boxYes(); simRun(SEC(2)); CHECK(marlin.killed && uiHalted() && uiShows(PAGE_PROBLEM));
}

static void testRestart(void)
{
  boot(); marlin.homed = true; openPage(PAGE_RESTART); layoutIs("RESTART", ""); simPicture("restart"); simTouch(436, 255); simPicture("restart-2"); uiListForget(); again(PAGE_RESTART);

  marlin.nozzleTarget = 200; marlinFromHost("M109 S200"); simRun(SEC(3));
  tapRow("Skip the waiting"); simPicture("restart-skip"); boxNo(); simRun(SEC(1)); marlinLogClear(); tapRow("Skip the waiting"); boxYes(); simRun(SEC(2)); marlinFromHost("M118 P0 over"); simRun(300); CHECK(marlin.nozzle < 150);
  marlinFromHost("M104 S0"); simRun(SEC(2));

  // a long move stops where it is
  marlinFromHost("G1 X200 F300"); simRun(SEC(2)); marlinLogClear(); tapRow("Stop all moves"); boxNo(); simRun(300); CHECK(!marlinSaw("M410")); tapRow("Stop all moves"); boxYes(); simRun(SEC(3)); simPicture("restart-stopped");
  if (!marlinSaw("M410")) simRun(SEC(60));
  CHECK(marlinSaw("M410") && !uiJobRuns() && uiShows(PAGE_RESTART));

  // not while it homes: it waits, and it can be called off. The simulated printer fails the test if M410 comes too early
  marlinFromHost("G28"); simRun(500); marlinLogClear(); tapRow("Stop all moves"); boxYes(); simRun(SEC(1)); CHECK(uiJobRuns() && !marlinSaw("M410")); SHOWS("Stop all moves"); simPicture("restart-waits"); simRun(SEC(6)); CHECK(marlinSaw("M410") && !uiJobRuns() && !marlin.killed);
  marlinFromHost("G28"); simRun(500); marlinLogClear(); tapRow("Stop all moves"); boxYes(); simRun(SEC(1)); tapText("Stop"); simRun(SEC(8)); CHECK(!marlinSaw("M410") && !uiJobRuns() && !marlin.killed);

  heatSetTargetTemp(BED, 60, FROM_GUI); marlin.fan = 200; simRun(SEC(1)); marlinLogClear(); tapRow("Everything off"); simPicture("restart-off"); boxNo(); CHECK(marlin.bedTarget == 60); tapRow("Everything off"); boxYes(); simRun(SEC(3));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.fan == 0 && marlinSaw("M84") && marlinSaw("M107") && marlinSaw("M81"));

  marlinLogClear(); tapRow("Restart the printer board"); simPicture("restart-board"); boxNo(); CHECK(!marlin.restarts); tapRow("Restart the printer board"); boxYes(); simRun(SEC(8)); CHECK(marlin.restarts == 1 && infoHost.connected && !uiHalted());
  while (boxOpen()) boxNo();
}

static void testHalt(void)  // after a halt nothing goes out, except from here
{
  boot(); marlin.homed = true; openPage(PAGE_RESTART); emergencyTest();
  marlin.afterKill = 0; tapText("For the helper"); if (boxOpen()) boxYes(); simRun(300); CHECK(uiShows(PAGE_SYSTEM)); simPicture("halt-system");
  tapText("Stop and restart"); simRun(300); CHECK(uiShows(PAGE_RESTART));
  static const char * const no[] = {"Emergency stop", "Skip the waiting", "Stop all moves", "Everything off"};
  for (int i = 0; i < 4; i++) { tapRow(no[i]); simRun(300); CHECK(!boxOpen()); NOTICE("The printer has stopped already"); }
  tapBack(); openPage(PAGE_TERMINAL); tapText("Write"); typeText("G28"); tapText("Send"); simRun(500); NOTICE("The printer has stopped");
  openPage(PAGE_SAVE); tapRow("Save now"); simRun(SEC(1)); tapRow("Check the memory"); simRun(300); NOTICE("Not possible now");
  openPage(PAGE_CARD); tapRow("Files on the card"); simRun(300); CHECK(!boxOpen()); openPage(PAGE_STATS); simRun(300); openPage(PAGE_SWITCHES); simRun(SEC(3));
  CHECK(marlin.afterKill == 0);

  // a dead Marlin hears neither M997 nor M999: the red page comes back and stays, N7
  uiListForget(); openPage(PAGE_RESTART); tapRow("Go on after an error"); simPicture("halt-go-on"); boxNo(); CHECK(uiHalted() && marlin.afterKill == 0); tapRow("Go on after an error"); boxYes(); simRun(300); CHECK(uiHalted() && marlin.afterKill > 0 && uiShows(PAGE_PROBLEM)); simPicture("halt-sent");
  tapText("For the helper"); if (boxOpen()) boxYes(); simRun(300); tapText("Stop and restart"); simRun(300); tapRow("Restart the printer board"); SHOWS("only switching off helps"); CHECK(!seenCut()[0]); simPicture("halt-restart"); boxYes(); simRun(300); CHECK(uiHalted() && uiShows(PAGE_PROBLEM) && !shows("Ready to print"));
  for (int i = 0; i < 60; i++) { simRun(SEC(1)); CHECK(uiHalted() && uiShows(PAGE_PROBLEM) && canTap("Turn off")); } simPicture("halt-nothing");
  marlinRestart(); simRun(SEC(12)); CHECK(infoHost.connected && !uiHalted());

  // "stopped due to errors": Marlin still listens, M999 lets it go on
  openPage(PAGE_HELPER); portRaw(0, "Error:Printer stopped due to errors. Fix the error and use M999 to restart. (Temperature is reset. Set it after restarting)\n", 124); simRun(500); CHECK(uiHalted() && uiShows(PAGE_PROBLEM));
  marlinLogClear(); tapText("For the helper"); if (boxOpen()) boxYes(); simRun(300); tapText("Stop and restart"); simRun(300); tapRow("Go on after an error"); boxYes(); simRun(SEC(3)); CHECK(marlinSaw("M999 S1") && !uiHalted() && uiShows(PAGE_HOME));
  openPage(PAGE_S_SPEED); simRun(SEC(3)); SHOWS("Print acceleration"); CHECK(uiReadState() == UI_READ_DONE);  // it talks to the printer again

  // the same with the restart of the board
  goHome(); portRaw(0, "Error:Printer stopped due to errors.\n", 37); simRun(500); tapText("For the helper"); if (boxOpen()) boxYes(); simRun(300); tapText("Stop and restart"); simRun(300); tapRow("Restart the printer board"); boxYes(); simRun(SEC(10)); CHECK(marlin.restarts == 1 && !uiHalted() && infoHost.connected);
}

//
// Own buttons
//

static void testOwn(void)
{
  boot(); marlin.homed = true; openPage(PAGE_OWN); simPicture("own"); SHOWS("Motors off");
  marlinLogClear(); tapText("Motors off"); SHOWS("Motors off?"); SHOWS("M84"); simPicture("own-ask"); boxNo(); CHECK(!marlinSaw("M84")); tapText("Motors off"); boxYes(); simRun(SEC(1)); CHECK(marlinSaw("M84")); NOTICE("Done");

  // a new one: commands first, then its name. Small letters, spaces and empty parts are no problem
  tapId(8); CHECK(canTap("Use it")); typeText("g91| g1 x5 f3000||g1 x-5|m117 Hi"); simPicture("own-type"); tapText("Use it"); typeText("To and fro"); tapText("Use it"); simRun(300); SHOWS("To and fro"); simPicture("own-new");
  CHECK(!strcmp(uiPrefs.own[5].commands, "G91| G1 X5 F3000||G1 X-5|M117 Hi"));
  marlin.pos[0] = 100; marlinLogClear(); tapText("To and fro"); boxYes(); simRun(SEC(3));
  CHECK(marlinSaw("G91") && marlinSaw("G1 X5 F3000") && marlinSaw("G1 X-5") && marlinSaw("M117 Hi") && marlinSaw("G90") && !marlin.relative && !uiJobRuns() && marlin.pos[0] == 100);

  // Change: name, commands, empty
  tapText("Change"); SHOWS("Tap the one"); simPicture("own-change"); tapText("To and fro"); simPicture("own-sheet"); tapRow("Name"); for (int i = 0; i < 10; i++) tapId(5);
  typeText("X"); tapText("Use it"); simRun(300); CHECK(!strcmp(uiPrefs.own[5].name, "X")); SHOWS("X");
  tapText("Change"); tapId(8); tapRow("Commands"); typeText("|m104 s241"); tapText("Use it"); simRun(300); SHOWS("This is too hot"); simPicture("own-hot"); boxOk(); CHECK(!strstr(uiPrefs.own[5].commands, "M104"));
  tapText("Change"); tapId(8); tapRow("Empty it"); boxNo(); CHECK(uiPrefs.own[5].commands[0]); tapText("Change"); tapId(8); tapRow("Empty it"); boxYes(); simRun(300); CHECK(!uiPrefs.own[5].commands[0] && !uiPrefs.own[5].name[0]);

  // Stop in every step. The heat is as before afterwards
  strcpy(uiPrefs.own[4].name, "Warm and push"); strcpy(uiPrefs.own[4].commands, "M140 S50|M109 S200|G91|G1 X60 F300|G28|M106 S255"); again(PAGE_OWN);
  static const char * const at[] = {"M109", "G1 X60", "G28"};
  for (int k = 0; k < 3; k++)
  {
    marlin.nozzle = k ? 200 : 25; marlin.pos[0] = 100; marlin.homed = true; marlinLogClear(); tapText("Warm and push"); boxYes(); runUntil(at[k]); simRun(SEC(1)); CHECK(uiJobRuns()); if (k == 1) simPicture("own-runs");
    tapText("Stop"); simRun(SEC(9)); if (uiJobRuns()) { fails++; printf("FAIL it does not stop in %s\n", at[k]); }
    CHECK(!marlinSaw("M106 S255") && !marlin.killed && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !marlin.relative);
    simRun(SEC(2));
  }

  // a print of OctoPrint begins: nothing more is sent
  marlin.nozzle = 25; tapText("Warm and push"); boxYes(); runUntil("M109"); simRun(SEC(1)); marlinLogClear(); startRemotePrint(); simRun(SEC(2)); CHECK(!uiJobRuns() && !marlinSaw("G1 X60") && !marlinSaw("M104 S0") && printPage());
}

static void testOwnLong(void)  // 90 characters, the longest names, all six
{
  boot(); openPage(PAGE_OWN);
  for (int i = 0; i < 6; i++) { snprintf(uiPrefs.own[i].name, sizeof uiPrefs.own[i].name, i % 2 ? "Filament test" : "Vorbereitung"); memset(uiPrefs.own[i].commands, 0, 91); while (strlen(uiPrefs.own[i].commands) < 85) strcat(uiPrefs.own[i].commands, "G4 P1|"); }
  again(PAGE_OWN); simPicture("own-long"); CHECK(!seenCut()[0]); tapId(3); simPicture("own-long-ask"); marlinLogClear(); boxYes(); simRun(SEC(9)); CHECK(marlinCount("G4 P1") == 15 && !uiJobRuns());
}

const TEST tests[] = {{"technical", testTechnical}, {"tiles", testTiles}, {"while-printing", testWhilePrinting}, {"rows", testRows}, {"rows-old", testRowsOld}, {"save", testSave}, {"copy", testCopy}, {"axes", testAxes}, {"motors", testMotors},
  {"screen", testScreen}, {"system", testSystem}, {"system-other", testSystemOther}, {"system-old", testSystemOld}, {"card", testCard}, {"terminal", testTerminal}, {"restart", testRestart}, {"halt", testHalt}, {"own", testOwn}, {"own-long", testOwnLong}, {0}};
