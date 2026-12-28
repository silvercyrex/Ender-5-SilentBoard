// The printer side: the table of settings, reading, saving, undo, the copy on the stick, jobs, edges, defaults, both boards. Package P0
#include "tools.h"
#include "ui_inside.h"

const char * uiNoticeText(void);  // ui.c, only for tests

// like CHECK(), and tells what is on the page
#define SHOWS(t) do { if (!shows(t)) { const SEEN * l; int n = seenAll(&l); fails++; printf("FAIL %s:%d: not on the page: %s\n ", __FILE_NAME__, __LINE__, t); for (int k = 0; k < n; k++) if (!l[k].button) printf(" [%s]", l[k].text); printf("\n"); } } while (0)

static const char * sent(void)  // the first command since marlinLogClear()
{
  const char * p = marlinLog(); static char line[130]; int spaces = 0;
  for (; *p && spaces < 2; p++) spaces += *p == ' ';
  snprintf(line, sizeof line, "%.*s", (int) strcspn(p, "\n"), p);
  return line;
}

// HOME asks "Keep your changes?" as soon as something is not saved, so most tests stand on another page
static void bootAway(void) { boot(); openPage(PAGE_MESSAGES); }

static bool readAll(uint8_t page) { uiRead(page); for (int i = 0; i < 60 && uiReadState() != UI_READ_DONE; i++) simRun(100); return uiReadState() == UI_READ_DONE; }
static uint8_t row(const char * code) { return uiRow(code); }
static int32_t shown(const char * code) { return uiValue[uiRow(code)]; }
static void set(const char * code, int32_t v) { if (uiSet(uiRow(code), v) != UI_SENT) { fails++; printf("FAIL %s cannot be set to %ld\n", code, (long) v); } simRun(700); }

//
// 9.2 "table": every row is read, set to its ends and read back. The answers come from the simulated Marlin
//

static bool screenRow(uint8_t i) { return uiRows[i].code[0] == '@'; }
static bool noAnswer(uint8_t i) { const char * c = uiRows[i].code; return !strcmp(c, "=SHIFT") || !strcmp(c, "=M84") || !strcmp(c, "=FAN"); }  // Marlin cannot be asked

static void table(void)
{
  for (int i = 0; i < UI_ROW_COUNT; i++)
  {
    const UI_ROW * r = &uiRows[i];
    if (screenRow(i)) continue;
    if (!readAll(r->page)) { fails++; printf("FAIL page of %s is not read\n", r->name); }
    bool there = strncmp(r->code, "M710", 4) && strncmp(r->code, "M210", 4);
    if (!marlin.old) there = true;
    if (noAnswer(i) || !strcmp(r->code, "M211 S")) continue;  // edges off: only while the area of the helper is open, see "edges"
    if ((uiValue[i] != UI_UNKNOWN) != there) { fails++; printf("FAIL %s: %s\n", r->name, there ? "no value" : "has a value"); continue; }
    if (!there || (r->flags & F_LOCKED && r->min == r->max)) continue;

    int32_t before = uiValue[i], v[4] = {r->min, r->max, before, uiStepped(i, before, 1)};
    for (int k = 0; k < 4; k++)
    {
      if (!uiAllowed(i, v[k])) continue;
      marlinLogClear();
      UI_RESULT got = uiSet(i, v[k]); simRun(900);
      if (got != UI_SENT || uiValue[i] != v[k]) { fails++; printf("FAIL %s to %ld: result %d, value %ld, sent %s\n", r->name, (long) v[k], got, (long) uiValue[i], sent()); }
      if (notice("The printer kept")) { fails++; printf("FAIL %s to %ld is not taken: %s\n", r->name, (long) v[k], sent()); }
      simRun(3500);
    }
    marlinLogClear();
    CHECK(uiSet(i, r->max + 1) == UI_REFUSED && uiSet(i, UI_UNKNOWN) == UI_REFUSED); simRun(300);
    if (r->flags & F_ZERO) { if (r->min > 1) CHECK(uiSet(i, r->min - 1) == UI_REFUSED || r->min - 1 == 0); } else CHECK(uiSet(i, r->min - 1) == UI_REFUSED || r->min - 1 == 0);
    simRun(300); if (marlinCount("M92") + marlinCount("M203")) { fails++; printf("FAIL %s: a refused value was sent: %s\n", r->name, sent()); }
    uiSet(i, before); simRun(900);
  }
}

static void testTable(void) { boot(); marlin.homed = true; table(); }

static void testWords(void)  // the exact commands, and that they arrive in Marlin's own units
{
  static const struct { const char * code; int32_t v; const char * sent, * name; char letter; double marlin; } w[] = {
    {"M203 X", 300, "M203 X300", "M203", 'X', 300}, {"M203 Z", 65, "M203 Z6.5", "M203", 'Z', 6.5}, {"M205 J", 5, "M205 J0.05", "M205", 'J', 0.05},
    {"M207 F", 30, "M207 F1800", "M207", 'F', 1800}, {"M210 Z", 3, "M210 Z180", "M210", 'Z', 180}, {"M710 S", 100, "M710 S255", "M710", 'S', 255},
    {"M900 K", 4, "M900 K0.04", "M900", 'K', 0.04}, {"M593 X F", 451, "M593 X F45.1", "M593X", 'F', 45.1}, {"M593 Y D", 12, "M593 Y D0.12", "M593Y", 'D', 0.12},
    {"M301 P", 2222, "M301 P22.22", "M301", 'P', 22.22}, {"M851 X", -415, "M851 X-41.5", "M851", 'X', -41.5}, {"M906 E", 600, "M906 E600", "M906", 'E', 600},
    {"=M569 X", 0, "M569 S0 X", "M569", 'X', 0}, {"=M569 E", 1, "M569 S1 E", "M569", 'E', 1}, {"M86 S", 5, "M86 S300", "M86", 'S', 300}, {"M420 Z", 5, "M420 Z5", "M420", 'Z', 5},
    {"M206 X", -15, "M206 X-1.5", "M206", 'X', -1.5}, {"M852 I", 12, "M852 I0.0012", "M852", 'I', 0.0012}, {"M205 B", 20, "M205 B20000", "M205", 'B', 20000},
  };
  boot(); marlin.homed = true; readAll(PAGE_S_SPEED); marlinSetValue("M205", 'B', 1000);
  for (int i = 0; i < COUNT(w); i++)
  {
    readAll(uiRows[row(w[i].code)].page); marlinLogClear(); set(w[i].code, w[i].v);
    if (strcmp(sent(), w[i].sent)) { fails++; printf("FAIL %s: sent \"%s\", not \"%s\"\n", w[i].code, sent(), w[i].sent); }
    if (fabs(marlinValue(w[i].name, w[i].letter) - w[i].marlin) > 1e-6) { fails++; printf("FAIL %s: Marlin has %f\n", w[i].code, marlinValue(w[i].name, w[i].letter)); }
    simRun(4000);
  }

  // M919 sets what is not named to its default, so all three go together, and the other motors stay
  readAll(PAGE_CHOP); set("=M919 XO", 5); set("=M919 XP", 7); set("=M919 XS", 3); set("=M919 EO", 9);
  CHECK(marlinChopper(0, 0) == 5 && marlinChopper(0, 1) == 7 && marlinChopper(0, 2) == 3 && marlinChopper(3, 0) == 9 && marlinChopper(3, 1) == 2 && marlinChopper(1, 0) == 4);

  // a value that Marlin does not take: the screen shows what the printer has, with a note
  readAll(PAGE_S_SPEED); marlinSetValue("M205", 'J', 0.08); storeCmd("M205\n"); simRun(500);
  marlin.stubborn = true; set("M205 J", 12); CHECK(shown("M205 J") == 8 && notice("The printer kept 0.08")); simPicture("data-kept"); marlin.stubborn = false;
}

//
// "busy": the printer has something long to do, or does not answer
//

static void testBusy(void)
{
  boot(); marlinFromHost("G28"); simRun(500); marlinLogClear();
  uiRead(PAGE_S_SPEED); simRun(2500); CHECK(uiReadState() == UI_READ_WAITS);
  for (int i = 0; i < 20; i++) { uiRead(PAGE_S_SPEED); simRun(100); }   // the page asks again and again
  simRun(SEC(5)); CHECK(uiReadState() == UI_READ_DONE && marlinCount("M503") == 1);

  // a page closes while its question is open: the next page asks for its own
  uiRead(PAGE_S_SPEED); uiReadEnd(); CHECK(uiReadState() == UI_READ_NONE); uiRead(PAGE_CHOP); simRun(SEC(1)); CHECK(uiReadState() == UI_READ_DONE && marlinSaw("M919"));

  // the queue is full: nothing gets lost in silence
  marlinFromHost("G28"); simRun(300);
  while (uiFree() > 2) storeCmd("M400\n");
  int32_t old = shown("M203 X");
  CHECK(uiSet(row("M203 X"), 100) == UI_FULL && shown("M203 X") == old); simRun(100); CHECK(notice("The printer is busy. Try again."));
  while (uiFree() > 0) storeCmd("M400\n");
  CHECK(uiSend("M119") == UI_FULL && !uiMove('X', 100, 3000)); simRun(SEC(12)); CHECK(uiFree() > 10);

  // it is switched off: "does not answer", and after that it goes on
  marlin.alive = false; uiRead(PAGE_S_SPEED); simRun(SEC(12)); CHECK(uiReadState() == UI_READ_SILENT);
  marlinRestart(); simRun(SEC(8)); CHECK(readAll(PAGE_S_SPEED));
}

static void testPrintingRead(void)  // while it prints only short questions, and F_NOPRINT rows are refused
{
  boot(); startOwnPrint(); runUntil("G1"); marlinLogClear();
  CHECK(readAll(PAGE_S_SPEED) && !marlinSaw("M503") && marlinSaw("M203"));
  marlinLogClear(); CHECK(readAll(PAGE_S_SPEED) && !marlinSaw("M203"));  // 10 minutes fresh
  CHECK(uiSet(row("M203 X"), 100) == (uiRows[row("M203 X")].flags & F_NOPRINT ? UI_REFUSED : UI_SENT));
  CHECK(uiSet(row("M204 P"), 800) == UI_SENT); simRun(SEC(40)); CHECK(marlinValue("M204", 'P') == 800);
  uiSave(); simRun(SEC(1)); CHECK(!marlinSaw("M500"));
}

//
// Save and undo
//

static void testSave(void)
{
  bootAway(); marlin.homed = true; readAll(PAGE_S_SPEED); CHECK(!uiUnsaved);
  set("M203 X", 300); CHECK(uiUnsaved && marlinStored("M203", 'X') == 500);
  uiSave(); CHECK(uiSaveState() == UI_SAVE_RUNS); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_GOOD && !uiUnsaved && marlinStored("M203", 'X') == 300 && notice("Saved")); simPicture("data-saved");

  set("M203 X", 200); uiUndo(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_GOOD && !uiUnsaved && shown("M203 X") == 300 && marlinValue("M203", 'X') == 300); simRun(SEC(5));

  // the store of the printer is broken: said in big, and the values stay unsaved
  set("M203 X", 250); marlin.eepromBad = true; uiSave(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_BAD && uiUnsaved); SHOWS("Not saved"); simPicture("data-not-saved"); boxOk();
  uiUndo(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_BAD && uiUnsaved); SHOWS("Not undone"); boxOk(); marlin.eepromBad = false;

  // the same with the buttons: HOME asks, "Save" fails, and the reason is there before HOME asks again
  goHome(); simRun(SEC(1)); SHOWS("Keep your changes?"); marlin.eepromBad = true; tapText("Save"); simRun(SEC(1)); SHOWS("Not saved"); while (boxOpen()) boxOk(); marlin.eepromBad = false; openPage(PAGE_MESSAGES);

  // the printer goes off during the saving
  uiSave(); marlin.alive = false; simRun(SEC(45)); CHECK(uiSaveState() == UI_SAVE_BAD && uiUnsaved); while (boxOpen()) boxOk();
  marlinRestart(); simRun(SEC(9)); CHECK(!uiUnsaved);  // it started again, with its saved values
  CHECK(readAll(PAGE_S_SPEED) && shown("M203 X") == 300);
}

//
// A job for the tests
//

static const char * jobLines[8];
static int jobEnd, jobEnds, jobRound;
static bool jobGoesOn;
static const char * jobNext(uint8_t step) { return jobLines[step]; }
static void jobOver(uint8_t how) { jobEnd = how; jobEnds++; if (jobRound) printGuardFreeHead(); }
static uint16_t jobBar(void) { return 400; }
static bool jobMore(void) { return jobGoesOn && marlinShakes(); }
static UI_JOB job = {"Test job", "It does something long.", jobNext, NULL, jobMore, jobOver, NULL, UI_STOP_MOVE, NULL};
static void startJob(void) { if (!uiJobStart(&job)) { fails++; printf("FAIL %s cannot start: connected %d, halted %d, printing %d, stops %d, save %d, page %d\n", jobLines[0], infoHost.connected, uiHalted(), isPrinting(), printGuardStops(), uiSaveState(), infoMenu.cur); } }

static void jobOf(const char * one, const char * two)
{
  memset(jobLines, 0, sizeof jobLines); jobLines[0] = one; jobLines[1] = two; jobEnd = -1; jobEnds = 0; marlinLogClear();
  direct(startJob); CHECK(uiJobRuns() || jobEnds);
}
static void measure(int seconds) { jobOf("G29 P1", NULL); simRun(SEC(seconds)); }  // a page does it as a job too

//
// Bed map, 4.10
//

static void testMesh(void)
{
  bootAway(); job.permille = NULL; uiMeshRead(); simRun(SEC(1));
  CHECK(uiMesh() && uiMesh()[0][0] == UI_NOPOINT && uiMesh()[9][9] == UI_NOPOINT);  // only zeros: there is no map
  CHECK(uiMeshSlot() == -1);

  measure(75); CHECK(marlin.probed == 1);
  uiMeshRead(); simRun(SEC(1));
  CHECK(uiMesh()[0][0] == (int16_t) lroundf(simMesh[0][0] * 1000) && uiMesh()[3][7] == (int16_t) lroundf(simMesh[3][7] * 1000) && uiMesh()[9][4] == UI_NOPOINT);
  uiMeshNote(0); uiSend("G29 P3"); uiMeshRead(); simRun(SEC(1));
  CHECK(uiMesh()[9][4] != UI_NOPOINT && !uiMeshMeasured(9, 4) && uiMeshMeasured(0, 0) && uiMeshMeasured(8, 9) && uiUnsaved && uiMapChanged);

  uiSave(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_GOOD && uiMeshSlot() == 0 && !memcmp(simSlots[0], simMesh, sizeof simMesh)); simRun(SEC(4));
  float before = simMesh[2][2]; uiSet(row("=SHIFT"), 10); simRun(SEC(1)); CHECK(fabsf(simMesh[2][2] - before - 0.1f) < 1e-4f && uiMapChanged);
  uiUndo(); simRun(SEC(1)); CHECK(fabsf(simMesh[2][2] - before) < 1e-4f && !uiMapChanged); simRun(SEC(4));

  // N10: half a map is never stored. M108 stops the measuring, see marlin.patch
  measure(20); uiJobStop(); simRun(SEC(2)); CHECK(!uiJobRuns()); marlinLogClear();
  uiSave(); simRun(SEC(1)); CHECK(!marlinSaw("M500") && uiSaveState() == UI_SAVE_BAD); SHOWS("only half measured"); boxOk();
  uiUndo(); simRun(SEC(1)); CHECK(fabsf(simMesh[2][2] - before) < 1e-4f); uiSave(); simRun(SEC(1)); CHECK(marlinSaw("M500"));
}

//
// The copy on the stick, 6.9
//

#define COPY "files/printer-settings.gcode"
static char copyText[8000];
static const char * copyFile(const char * name) { FILE * f = fopen(name, "rb"); size_t n = f ? fread(copyText, 1, sizeof copyText - 1, f) : 0; copyText[n] = 0; if (f) fclose(f); return copyText; }
static void writeCopy(const char * text) { FILE * f = fopen(COPY, "wb"); fputs(text, f); fclose(f); }
static void noCopies(void) { remove(COPY); remove("files/printer-settings-old.gcode"); remove("files/printer-settings.new"); }
static UI_COPY copyWait(void) { for (int i = 0; i < 100 && uiCopyState() == UI_COPY_RUNS; i++) simRun(100); return uiCopyState(); }

static void copyLoad(void) { CHECK(uiCopyLoad()); }

static void testCopy(void)
{
  noCopies(); bootAway(); marlin.homed = true; readAll(PAGE_S_SPEED);
  uiCopyRead(); CHECK(copyWait() == UI_COPY_NOFILE); uiCopyForget();

  set("M203 X", 300); set("M900 K", 4); set("M593 X F", 451); set("M906 X", 600); set("=M569 X", 0); set("M851 Z", -205); set("M206 X", -10);
  uiCopyWrite(); CHECK(copyWait() == UI_COPY_GOOD); copyFile(COPY);
  CHECK(!strncmp(copyText, "; Ender 5 settings, ", 20) && strstr(copyText, marlinName(SIM_BOARD)) && strstr(copyText, "\n  M203 X300.0000") && strstr(copyText, "\n  M906 X600") && !strstr(copyText, "echo:") && !strstr(copyText, "ok"));
  CHECK(uiUnsaved);  // a copy is no saving

  // a second one keeps the first
  set("M203 X", 310); uiCopyWrite(); CHECK(copyWait() == UI_COPY_GOOD && strstr(copyFile(COPY), "X310.") && strstr(copyFile("files/printer-settings-old.gcode"), "X300."));

  // back again
  set("M203 X", 500); set("M900 K", 0); set("M593 X F", 0); set("M906 X", 580); set("=M569 X", 1); set("M851 Z", -210); marlinLogClear();
  uiCopyRead(); CHECK(copyWait() == UI_COPY_GOOD); CHECK(uiCopyCount(UI_COPY_OUTSIDE) == 0 && uiCopyCount(UI_COPY_MOTOR) == 0 && uiCopyRow(row("M203 X")) == UI_COPY_SEND && uiCopyRow(row("M203 Y")) == UI_COPY_SAME);
  if (uiCopyCount(UI_COPY_SEND) != 6) { fails++; for (int i = 0; i < UI_ROW_COUNT; i++) if (uiCopyRow(i) == UI_COPY_SEND) printf("  different: %s\n", uiRows[i].name); }
  CHECK(strlen(uiCopyFrom()) > 5 && !marlinSaw("M203 X"));       // reading sends nothing
  direct(copyLoad); simPicture("data-load"); for (int i = 0; i < 50 && uiJobRuns(); i++) simRun(100); simRun(200); CHECK(notice("Not saved yet"));
  CHECK(!uiJobRuns() && marlinValue("M203", 'X') == 310 && marlinValue("M900", 'K') == 0.04 && fabs(marlinValue("M593X", 'F') - 45.1) < 1e-6 && marlinValue("M906", 'X') == 600 && marlinValue("M569", 'X') == 0 && marlinValue("M851", 'Z') == -2.05);
  CHECK(uiUnsaved && shown("M203 X") == 310 && uiCopyState() == UI_COPY_IDLE && !marlinSaw("M500"));

  // a strange file: values outside of the limits, other commands, dirt, no end of the last line. N2: only rows of the table are ever sent
  char strange[1000]; snprintf(strange, sizeof strange, "; Ender 5 settings, %s\r\nM104 S300\nG28\nM500\nM502\n  M203 X9000.0000 Y200.0000\n\x01\xFF\xFE garbage without end and much longer than any line of Marlin could be ........................................................................................\n"
            "  M906 X900\n  M906 T0 E500\n  M569 S1 X\nM112\n  M420 S1 Z5.0000\n  M900 K0.06", marlinName(!SIM_BOARD)); writeCopy(strange);
  marlinLogClear(); uiCopyRead(); CHECK(copyWait() == UI_COPY_GOOD);
  CHECK(uiCopyRow(row("M203 X")) == UI_COPY_OUTSIDE && uiCopyRow(row("M203 Y")) == UI_COPY_SEND && uiCopyRow(row("M900 K")) == UI_COPY_SEND && uiCopyRow(row("M906 E")) == UI_COPY_MOTOR && uiCopyRow(row("M420 S")) == UI_COPY_SAME && !strcmp(uiCopyFrom(), marlinName(!SIM_BOARD)));
  direct(copyLoad); simRun(SEC(4));
  CHECK(!marlinSaw("M104") && !marlinSaw("G28") && !marlinSaw("M500") && !marlinSaw("M502") && !marlinSaw("M112") && !marlinSaw("M906 ") && !marlinSaw("M420 S") && marlinValue("M203", 'Y') == 200 && marlinValue("M203", 'X') == 310 && marlinValue("M900", 'K') == 0.06);

  // the stick is full, or gone, or the printer is silent: the good copy stays
  uiCopyWrite(); CHECK(copyWait() == UI_COPY_GOOD); strcpy(copyText, copyFile(COPY)); static char good[8000]; strcpy(good, copyText);
  simWriteFull = 200; uiCopyWrite(); CHECK(copyWait() == UI_COPY_BAD && !strcmp(copyFile(COPY), good)); simWriteFull = -1;
  marlin.alive = false; uiCopyWrite(); CHECK(copyWait() != UI_COPY_GOOD && !strcmp(copyFile(COPY), good)); marlinRestart(); simRun(SEC(8));
  simStick = false; uiCopyWrite(); CHECK(uiCopyState() == UI_COPY_NOSTICK); uiCopyRead(); CHECK(uiCopyState() == UI_COPY_NOSTICK); simStick = true;
  noCopies();
}

static void factory(void) { CHECK(uiFactory()); }
static void zeroHere(void) { CHECK(uiZeroHere()); }

static void testFactory(void)  // M502 keeps the nozzle height and the map
{
  bootAway(); marlin.homed = true; measure(75); uiSend("G29 P3"); uiSend("G29 S2"); uiSend("M420 S1"); simRun(SEC(1)); readAll(PAGE_S_SPEED);
  set("M851 Z", -195); set("M203 X", 300); uiSave(); simRun(SEC(5)); float before = simMesh[4][4];
  marlinLogClear(); direct(factory); simRun(SEC(3)); CHECK(!uiJobRuns());
  CHECK(marlinValue("M203", 'X') == 500 && marlinValue("M851", 'Z') == -1.95 && marlinValue("M851", 'X') == -42 && simSlot == 2 && simMesh[4][4] == before && marlinValue("M420", 'S') == 1);
  CHECK(uiUnsaved && shown("M203 X") == 500 && !marlinSaw("M500") && marlinStored("M203", 'X') == 300 && notice("Factory values")); simPicture("data-factory");

  // the printer does not tell its values: nothing is changed
  simRun(SEC(5)); marlinLogClear(); marlin.mute = true; direct(factory); simRun(SEC(40)); CHECK(!marlinSaw("M502") && !uiJobRuns()); marlin.mute = false; while (boxOpen()) boxOk();
}

static void testZero(void)
{
  bootAway(); marlin.homed = true; readAll(PAGE_S_SPEED);
  marlin.homed = false; storeCmd("M84 X Y E\n"); simRun(500); marlinLogClear(); uiZeroHere(); simRun(300); CHECK(!marlinSaw("M428") && notice("Home first")); simRun(SEC(4));

  uiSend("G28"); simRun(SEC(7)); uiSend("G1 X1.5 Y1 Z3 F6000"); simRun(SEC(4));
  direct(zeroHere); simRun(SEC(2)); CHECK(!uiJobRuns() && marlinValue("M206", 'X') == -1.5 && marlinValue("M206", 'Y') == -1 && marlinValue("M206", 'Z') == 0 && uiUnsaved);  // Z has its own page
  simRun(SEC(5));

  // further than 2 mm: Marlin takes up to 20, the screen puts the old ones back
  uiSend("G1 X9 Y1 Z3 F6000"); simRun(SEC(3)); direct(zeroHere); simRun(SEC(2));
  CHECK(marlinValue("M206", 'X') == -1.5 && marlinValue("M206", 'Y') == -1 && marlinValue("M206", 'Z') == 0); SHOWS("The head must stand within 2 mm"); simPicture("data-zero-far"); boxOk();
  uiSend("G1 X100 Y100 Z3 F6000"); simRun(SEC(3)); direct(zeroHere); simRun(SEC(2)); CHECK(marlinValue("M206", 'X') == -1.5); SHOWS("The head must stand within 2 mm"); boxOk();
}

//
// "job-stop": Stop in every kind of command, 4.11
//

static void ended(int how, const char * what)
{
  if (uiJobRuns() || jobEnd != how || jobEnds != 1) { fails++; printf("FAIL %s: end %d (%d times), wanted %d\n", what, jobEnd, jobEnds, how); }
}

static void testJobBehind(void)  // N11: OctoPrint homes, and the move of a job waits behind that. Stop must not break the homing
{
  bootAway(); marlin.homed = true; marlinLogClear();
  marlinFromHost("G28"); simRun(200); jobOf("G1 X200 F100", "M117 next"); simRun(SEC(1)); CHECK(shows("Test job") && !marlinSaw("G1 X200"));
  tapText("Stop"); simRun(SEC(8)); ended(UI_END_STOPPED, "behind G28"); CHECK(!marlin.killed && !marlinSaw("M410") && !marlinSaw("G1 X200"));
  marlinFromHost("G28"); simRun(200); jobOf("G1 X200 F100", "M117 next"); simRun(SEC(9)); CHECK(marlinSaw("G1 X200"));  // without Stop it goes on by itself
  tapText("Stop"); simRun(SEC(3)); ended(UI_END_STOPPED, "after G28"); CHECK(marlinSaw("M410") && !marlin.killed);
  marlinLogClear(); jobOf("G1 X190 F600", "M117 next"); simRun(300); marlinFromHost("G28"); simRun(SEC(1));  // it comes during the move and begins right behind it
  for (int i = 0; i < 80 && !marlinSaw("M118 P1 ui "); i++) simRun(100);
  tapText("Stop"); simRun(SEC(8)); ended(UI_END_STOPPED, "before G28"); CHECK(!marlin.killed);
}

static void testJobStop(void)
{
  static const struct { const char * one, * sends; int wait, until; } k[] = {
    {"G1 X200 F100", "M410", 5, 3}, {"G29 P1", "M108", 20, 4}, {"G26", "M108", 10, 4}, {"M303 E0 S200 C5 U1", "M108", 20, 4}, {"M109 S200", "M108", 10, 4}, {"M190 S60", "M108", 10, 4},
    {"G28", NULL, 2, 8}, {"M48 P10", NULL, 3, 20}, {"G30", NULL, 1, 6},
  };
  bootAway(); marlin.homed = true;

  for (int i = 0; i < COUNT(k); i++)
  {
    job.permille = i % 2 ? jobBar : NULL;
    marlin.homed = true; jobOf(k[i].one, "M117 next"); simRun(SEC(k[i].wait));
    CHECK(shows("Test job") && shows("It does something long.") && !strcmp(uiJobCommand(), k[i].one)); if (i == 0) { simPicture("data-job"); CHECK(shows("Running for 0:0")); layoutIs("WORK", "no bar"); }
    if (i == 1) { simPicture("data-job-bar"); CHECK(shows("Less than a minute left")); layoutIs("WORK", ""); }
    CHECK(!boxOpen()); tapText("Stop"); if (!k[i].sends) SHOWS("Stopping"); if (i == 6) { simPicture("data-job-stopping"); layoutIs("WORK", "homing, stop pressed"); }
    if (i == 6) SHOWS("It finds its start first.");
    simRun(SEC(k[i].until)); ended(UI_END_STOPPED, k[i].one);
    if (marlinSaw("M117")) { fails++; printf("FAIL %s: the next command was sent\n", k[i].one); }
    CHECK(k[i].sends ? marlinSaw(k[i].sends) : !marlinSaw("M410") && !marlinSaw("M108"));
    CHECK(!marlin.killed && !shows("Test job"));
    storeCmd("M104 S0\n"); storeCmd("M140 S0\n"); simRun(SEC(2));
  }

  // all goes well
  jobOf("G28", "M117 next"); simRun(SEC(8)); ended(UI_END_DONE, "two commands"); CHECK(marlinSaw("M117 next"));

  // M495 says ok and goes on behind it
  jobGoesOn = true; jobRound = 1; job.more = jobMore;
  jobOf("M495 X A60 C2 F15 T120 O30 S", "M117 next"); simRun(SEC(30)); CHECK(uiJobRuns() && marlinShakes()); tapText("Stop"); simRun(SEC(4)); ended(UI_END_STOPPED, "M495"); CHECK(marlinSaw("M496") && marlin.aborted == 1 && !marlinSaw("M117"));
  simRun(SEC(5)); jobOf("M495 X A60 C2 F15 T120 O30 S", NULL); simRun(SEC(5)); tapText("Stop"); SHOWS("It finds its start first."); simRun(SEC(20)); ended(UI_END_STOPPED, "M495 while it homes"); CHECK(!marlinSaw("M410"));
  jobGoesOn = false; jobRound = 0; simRun(SEC(5));

  // Stop before it was sent: the printer never gets it
  storeCmd("G4 S5\n"); jobOf("G28", NULL); uiJobStop(); simRun(300); ended(UI_END_STOPPED, "not sent yet"); simRun(SEC(10)); CHECK(!marlinSaw("G28"));

  // no Stop at all
  job.stop = UI_STOP_NEVER; jobOf("G28", NULL); CHECK(!canTap("Stop") && shows("Emergency stop")); uiJobStop(); CHECK(!uiJobStopping()); simRun(SEC(8)); ended(UI_END_DONE, "never"); job.stop = UI_STOP_MOVE;
}

static bool atLeast(const char * s, const char * what, int n) { while ((s = strstr(s, what))) { s++; n--; } return n <= 0; }

static void testJobBad(void)  // everything that can go wrong
{
  bootAway(); marlin.homed = true; job.permille = NULL;

  // two at once, or while something prints
  jobOf("G28", NULL); CHECK(!uiJobStart(&job)); simRun(SEC(8)); ended(UI_END_DONE, "G28");

  // Stop does not help: after 20 s it says what to do
  marlin.deafM410 = true; jobOf("G1 X240 F60", NULL); simRun(SEC(2)); tapText("Stop"); simRun(SEC(22)); CHECK(boxOpen() && shows("It does not stop") && atLeast(portLog(0), "M410", 6)); simPicture("data-job-stuck"); boxNo(); CHECK(uiJobRuns());
  marlin.deafM410 = false; simRun(SEC(5)); ended(UI_END_STOPPED, "stuck");

  // Marlin says "Error:"
  jobOf("M421 I99 J1 Z0", "M117 next"); simRun(SEC(3)); ended(UI_END_FAILED, "Error:"); CHECK(!marlinSaw("M117")); while (boxOpen()) boxOk();

  // no answer any more
  jobOf("G28", NULL); marlin.alive = false; simRun(SEC(45)); CHECK(!uiJobRuns() && (jobEnd == UI_END_FAILED || jobEnd == UI_END_HALTED) && jobEnds == 1); marlinRestart(); simRun(SEC(10)); while (boxOpen()) boxOk(); goHome();

  // it halts
  marlin.homed = true; jobOf("G28", "M117 next"); simRun(SEC(1)); marlin.killed = true; portRaw(0, "Error:Heating failed, system stopped! Heater_ID: E0\nError:Printer halted. kill() called!\n", 89); simRun(SEC(2)); ended(UI_END_HALTED, "halt"); CHECK(uiShows(PAGE_PROBLEM) && marlin.afterKill == 0);
  simRun(SEC(20)); CHECK(marlin.afterKill == 0); marlinRestart(); simRun(SEC(9)); CHECK(!uiHalted());

  // the button on the board during a job
  marlin.homed = true; jobOf("G29 P1", "M117 next"); simRun(SEC(10)); marlinRestart(); simRun(SEC(3)); ended(UI_END_HALTED, "restart"); simRun(SEC(8)); CHECK(!marlinSaw("M117"));

  // Emergency stop
  marlin.homed = true; jobOf("G29 P1", NULL); simRun(SEC(5)); tapText("Emergency stop"); CHECK(boxOpen() && shows("Stop everything now?")); simPicture("data-emergency"); boxNo(); simRun(300); CHECK(uiJobRuns() && !marlin.killed);
  tapText("Emergency stop"); boxYes(); simRun(SEC(1)); CHECK(marlin.killed && uiShows(PAGE_PROBLEM)); ended(UI_END_HALTED, "emergency");
}

static void testJobStuck(void)  // "It does not stop" stands there once, and goes away with the job
{
  bootAway(); marlin.homed = true; job.permille = NULL; marlin.deafM410 = true;
  jobOf("G1 X240 F150", NULL); simRun(SEC(2)); tapText("Stop"); simRun(SEC(43)); CHECK(uiJobRuns() && boxOpen() && shows("It does not stop")); boxNo(); simRun(600); CHECK(!boxOpen() && uiJobRuns());  // nobody was there for a while
  simRun(SEC(22)); CHECK(boxOpen()); for (int i = 0; i < 200 && uiJobRuns(); i++) simRun(SEC(1)); simRun(SEC(1)); ended(UI_END_STOPPED, "late"); CHECK(!boxOpen() && !marlin.killed); marlin.deafM410 = false;
}

static void testMapInFile(void)  // a file that measures and stores the map: it is whole, so other settings may be saved
{
  bootAway(); marlin.homed = true;
  FILE * f = newFile("whole.gcode"); fprintf(f, "G28\nG29 P1\nG29 P3\nG29 S0\nM420 S1\nG1 X100 F3000\n"); fclose(f);
  startOwnPrint(); for (int i = 0; i < 400 && isPrinting(); i++) simRun(SEC(1)); simRun(SEC(5)); CHECK(!isPrinting());
  while (boxOpen()) boxOk(); goHome(); while (boxOpen()) boxOk(); openPage(PAGE_MESSAGES); readAll(PAGE_S_SPEED); marlinLogClear(); set("M203 X", 310); uiSave(); simRun(SEC(2)); CHECK(marlinSaw("M500") && !boxOpen());

  // stopped in the middle and stored all the same: that map is a half one
  static const char * const lines[] = {"Mesh invalidated. Probing mesh.\n", "Probing mesh point 12/100.\n", "Mesh only partially populated.\n", "Mesh saved in slot 0\n"};
  for (int i = 0; i < COUNT(lines); i++) portRaw(0, lines[i], strlen(lines[i]));
  simRun(300); marlinLogClear(); set("M203 X", 320); uiSave(); simRun(SEC(2)); CHECK(!marlinSaw("M500") && shows("only half measured")); boxOk();
}

//
// "foreign-start": the Pi begins a print in the middle of a job or a move, N12
//

static void octoStarts(void)  // its message waits behind the move that runs. The first moves come after the heating
{
  marlinFromHost("M118 P0 A1 action:print_start");
  for (int i = 0; i < 1000 && !isPrintingFromRemoteHost(); i++) simRun(20);
  CHECK(isPrintingFromRemoteHost()); simRun(300); CHECK(!marlin.relative); simRun(700); CHECK(printPage()); octoPrinting = true;
}

static void testForeign(void)
{
  boot(); marlin.homed = true; job.permille = NULL;
  jobOf("G1 X200 F600", "G1 X10 F600"); jobLines[2] = "M117 next"; simRun(SEC(2)); marlinLogClear();
  octoStarts(); ended(UI_END_FOREIGN, "job"); CHECK(printPage());
  CHECK(!marlinSaw("G1") && !marlinSaw("M117") && !marlinSaw("M410") && !marlinSaw("M108"));
  simRun(SEC(20)); CHECK(!marlinSaw("G1") && !marlinSaw("M84") && !marlinSaw("M420"));
  CHECK(!uiJobStart(&job));  // not while it prints
}

static void testForeignMove(void)  // the queue has moves of our own: they go, and G91 never stays on
{
  boot(); marlin.homed = true; storeCmd("G90\n"); simRun(500);
  marlinFromHost("G4 P10"); uiMove('X', 5000, 300); uiMove('X', 5000, 300); uiMove('X', -5000, 300); simRun(200);
  octoStarts(); simRun(SEC(10));
  CHECK(!marlin.relative); if (marlin.relative) printf("%s", marlinLog());
}

//
// "edges": moves at the ends of the printer, odd lines, the limits
//

static void testEdges(void)
{
  boot(); marlin.homed = true; uiSend("G28"); simRun(SEC(7));
  CHECK(!uiAllowed(row("M203 X"), 49) && uiAllowed(row("M203 X"), 50) && uiAllowed(row("M203 X"), 600) && !uiAllowed(row("M203 X"), 601) && !uiAllowed(row("M86 E"), 1) && !uiAllowed(row("M710 A"), 0));
  CHECK(uiAllowed(row("M593 X F"), 0) && !uiAllowed(row("M593 X F"), 100) && uiAllowed(row("M593 X F"), 200));  // off, or 20 Hz and more
  CHECK(uiStepped(row("M593 X F"), 200, -1) == 0 && uiStepped(row("M593 X F"), 0, 1) == 200 && uiStepped(row("M203 X"), 600, 1) == 600 && uiStepped(row("M203 X"), 50, -1) == 50);

  CHECK(!uiTarget(NOZZLE0, 241) && !uiTarget(BED, 116) && !uiTarget(NOZZLE0, -1) && uiTarget(NOZZLE0, 0));

  // the head never leaves the printer, also with many taps before it has moved
  for (int i = 0; i < 5; i++) { uiMove('X', 10000, 6000); simRun(100); }
  simRun(SEC(15)); CHECK(marlin.pos[0] <= 240.01f && !marlin.relative); if (marlin.pos[0] > 240) printf("  X is at %.2f\n", marlin.pos[0]);
  for (int i = 0; i < 5; i++) { uiMove('Z', -10000, 600); simRun(100); }
  simRun(SEC(15)); CHECK(marlin.pos[2] >= -0.01f);
  marlin.homed = false; uiSend("M84 X Y E"); simRun(SEC(1)); CHECK(!uiHomed());

  // cold: no filament moves, with or without a page
  marlinLogClear(); CHECK(!uiPush(10, 300)); uiPushBegin(); simRun(500); CHECK(!uiPush(10, 300)); simRun(500); CHECK(!marlinSaw("G1 E")); uiPushEnd();

  // odd lines do not bring values, and do not crash
  readAll(PAGE_S_SPEED); int32_t was = shown("M203 X");
  static const char * const odd[] = {"  M203", "  M203 X", "  M203 Xabc", "  M203 X nan", "  M203 X99999999999999999999", "echo:  M203", "  M9999 X5", "  M", "  M919 X", "ui", "ui ", "ui 999", "ui x", "Part", "Part 99 x", "Part -1 y",
    "Bed Topography Report", "\t\t\t", "Mean Mesh Height:", "Mesh saved in slot", "Mesh saved in slot 99", "echo:Active Mesh Slot -1", "echo:EEPROM can hold", "// action", "  M593 X F", "  M145", "echo:Advance K="};
  for (int i = 0; i < COUNT(odd); i++) { char s[200]; sprintf(s, "%s\n", odd[i]); portRaw(0, s, strlen(s)); simRun(50); }
  CHECK(shown("M203 X") == was); if (shown("M203 X") != was) printf("  now %ld\n", (long) shown("M203 X"));
  CHECK(uiShows(PAGE_HOME) && !boxOpen());
}

static void testPush(void)
{
  boot(); marlin.homed = true; marlin.nozzle = marlin.nozzleTarget = 210; storeCmd("M104 S210\n"); storeCmd("G92 E123.4\n"); simRun(SEC(3));
  uiPushBegin(); simRun(500);
  CHECK(uiPush(10, 300)); simRun(SEC(4)); CHECK(fabsf(marlin.pos[3] - 123.4f) < 0.01f && marlin.maxPush == 10 && !marlin.relativeE);  // E is as before
  CHECK(uiPush(-10, 300)); simRun(SEC(4)); CHECK(fabsf(marlin.pos[3] - 123.4f) < 0.01f); uiPushEnd();
}

//
// Warm up, N1
//

static void testWarm(void)
{
  boot(); uiWarm(210, 60); simRun(SEC(1)); CHECK(uiWarmState() == UI_WARM_WAITS && marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && !uiSafeToTouch());
  for (int i = 0; i < 300 && uiWarmState() == UI_WARM_WAITS; i++) simRun(SEC(1));
  CHECK(uiWarmState() == UI_WARM_READY && marlin.nozzle > 205);
  uiWarmEnd(true); simRun(SEC(1)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !uiSafeToTouch());

  uiWarm(200, -1); simRun(SEC(2)); marlin.nozzleTarget = 0; storeCmd("M104 S0\n"); simRun(SEC(12)); CHECK(uiWarmState() == UI_WARM_STOPPED); uiWarmEnd(true);  // somebody else has switched it off
  marlin.nozzle = marlin.bed = 25; simRun(SEC(5)); CHECK(uiSafeToTouch());
  CHECK(uiHeatLog(NOZZLE0, 0) >= 20 && uiHeatLog(NOZZLE0, 0) < 200);
}

//
// Parts, M486
//

static void testParts(void)
{
  boot(); startRemotePrint(); octoFeed = 6000;
  marlinFromHost("M486 T3"); marlinFromHost("M486 S0"); marlinFromHost("M486 AFlower pot"); marlinFromHost("M486 S1"); marlinFromHost("M486 AA name that is much longer than nineteen letters"); marlinFromHost("M486 S2"); marlinFromHost("M486 ACup"); simRun(SEC(3));
  CHECK(uiPartCount() == 3 && !strcmp(uiPartName(0), "Flower pot") && strlen(uiPartName(1)) == 19 && !strcmp(uiPartName(2), "Cup"));
  uiSend("M486 P1"); simRun(SEC(1)); CHECK(uiPartLeftOut(1) && !uiPartLeftOut(0) && marlin.partsOut == 2);
}

//
// 8.2 "defaults": the values in the program are those of config.ini
//

static SETTINGS fromFile; static UI_PREFS prefsFile;

#define EMPTY 0x55  // no value of config.ini is 85. Only the gaps between the fields may still have it

static void compareSettings(const char * when)
{
  const uint8_t * a = (const uint8_t *) &infoSettings, * b = (const uint8_t *) &fromFile;
  for (unsigned i = sizeof(infoSettings.CRC_checksum); i < sizeof(SETTINGS); i++) if (a[i] != b[i] && a[i] != EMPTY) { fails++; printf("FAIL %s: byte %u of infoSettings is %u, config.ini has %u\n", when, i, a[i], b[i]); }
  for (int i = 0; i < 3; i++) CHECK(!memcmp(&uiPrefs.kind[i], &prefsFile.kind[i], sizeof(UI_KINDDATA)));
  for (int i = 0; i < 6; i++) { CHECK(!strcmp(uiPrefs.own[i].name, prefsFile.own[i].name) && !strcmp(uiPrefs.own[i].commands, prefsFile.own[i].commands)); }
}

static void testDefaults(void)
{
  boot(); fromFile = infoSettings; prefsFile = uiPrefs;
  CHECK(fromFile.max_temp[NOZZLE0] == 240 && fromFile.max_temp[BED] == 115 && fromFile.onboard_sd == 0 && fromFile.pause_pos[X_AXIS] == 26 && fromFile.pause_pos[Y_AXIS] == 220);
  CHECK(!strcmp(uiPrefs.kind[0].name, "PLA") && uiPrefs.kind[0].nozzle == 205 && uiPrefs.kind[0].bed == 60 && !strcmp(uiPrefs.kind[1].name, "PETG") && uiPrefs.kind[1].nozzle == 235 && uiPrefs.kind[1].bed == 75 && !strcmp(uiPrefs.kind[2].name, "TPU") && uiPrefs.kind[2].nozzle == 225 && uiPrefs.kind[2].bed == 45);
  CHECK(!strcmp(uiPrefs.own[0].name, "Motors off") && !strcmp(uiPrefs.own[0].commands, "M84") && !strcmp(uiPrefs.own[3].name, "Load settings"));
  for (int i = 0; i < UI_ROW_COUNT; i++)  // and those of the table
    if (screenRow(i) && uiValue[i] != UI_UNKNOWN && !(uiRows[i].flags & F_LOCKED) && uiRows[i].unit != 13 && uiValue[i] != uiRows[i].def) { fails++; printf("FAIL %s: config.ini gives %ld, the table has %d\n", uiRows[i].name, (long) uiValue[i], uiRows[i].def); }

  // "Our normal values" after everything was changed
  for (int i = 0; i < UI_ROW_COUNT; i++) if (screenRow(i) && uiAllowed(i, uiRows[i].min) && strcmp(uiRows[i].code, "@rotated_ui")) { uiSet(i, uiValue[i] == uiRows[i].min ? uiRows[i].max : uiRows[i].min); }
  strcpy(uiPrefs.kind[0].name, "XX"); uiPrefs.own[0].name[0] = 0; uiPrefs.kindIn = 1; strcpy(uiPrefs.slotName[2], "glass"); uiPrefs.motorSeconds = 500; uiPrefs.light = true; simRun(500);
  direct(uiPrefsNormal); compareSettings("normal"); CHECK(uiPrefs.kindIn == 1 && !strcmp(uiPrefs.slotName[2], "glass") && uiPrefs.motorSeconds == 120 && !uiPrefs.light);
  for (int i = 0; i < UI_ROW_COUNT; i++) if (screenRow(i) && uiValue[i] != UI_UNKNOWN && uiRows[i].unit != 13 && !(uiRows[i].flags & F_LOCKED) && uiValue[i] != uiRows[i].def) { fails++; printf("FAIL %s after \"normal\": %ld\n", uiRows[i].name, (long) uiValue[i]); }
}

static void testNoCard(void)  // a new screen without a card has the same values
{
  boot(); fromFile = infoSettings; prefsFile = uiPrefs;
  W25Qxx_EraseSector(FLASH_SIGN_ADDR); W25Qxx_EraseSector(0x200000); W25Qxx_EraseSector(0x201000); memset(&infoSettings, EMPTY, sizeof infoSettings); simCard = simStick = false;
  direct(uiStart); infoSettings.mode = fromFile.mode; compareSettings("without a card");
  int gaps = 0; for (unsigned i = 0; i < sizeof(SETTINGS); i++) gaps += ((uint8_t *) &infoSettings)[i] == EMPTY;
  if (gaps != 11) { fails++; printf("FAIL %d bytes got no value, 11 are gaps in SETTINGS\n", gaps); }
}

static void testScreenRows(void)  // every value of the screen itself, 6.10
{
  boot();
  for (int i = 0; i < UI_ROW_COUNT; i++)
  {
    const UI_ROW * r = &uiRows[i];
    if (!screenRow(i) || uiValue[i] == UI_UNKNOWN || (r->flags & F_LOCKED) || r->unit == 13 || !strcmp(r->code, "@rotated_ui")) continue;
    int32_t before = uiValue[i], v[2] = {r->min, r->max};
    for (int k = 0; k < 2; k++)
    {
      CHECK(uiSet(i, v[k]) == UI_SENT); uiValue[i] = -12345; uiScreenShow();
      if (uiValue[i] != v[k]) { fails++; printf("FAIL %s to %ld: %ld\n", r->name, (long) v[k], (long) uiValue[i]); }
    }
    CHECK(uiSet(i, r->max + 1) == UI_REFUSED); uiSet(i, before); uiScreenShow(); CHECK(uiValue[i] == before);
  }
}

//
// 8.4: the store of the screen and the power
//

static void testPrefs(void)
{
  boot(); simRun(SEC(4));
  uiPrefs.kindIn = 2; strcpy(uiPrefs.slotName[0], "one"); uiPrefsChanged(); simRun(SEC(1)); uiPrefs.kindIn = 0; uiPrefsLoad(); CHECK(uiPrefs.kindIn == UI_KIND_UNKNOWN || uiPrefs.kindIn != 2);  // not yet stored, only 2 s later
  uiPrefs.kindIn = 2; strcpy(uiPrefs.slotName[0], "one"); uiPrefsChanged(); simRun(SEC(3)); uiPrefs.kindIn = 0; uiPrefsLoad(); CHECK(uiPrefs.kindIn == 2 && !strcmp(uiPrefs.slotName[0], "one"));

  // the power goes off at every place of the next writing: either the old or the new values, never dirt
  static uint8_t before[0x2000];
  memcpy(before, simFlash + 0x200000, sizeof before);
  int old = 0, new = 0;
  for (int cut = 0; cut <= 9; cut++)
  {
    memcpy(simFlash + 0x200000, before, sizeof before); uiPrefsLoad(); CHECK(uiPrefs.kindIn == 2);
    strcpy(uiPrefs.slotName[0], "two"); simFlashPages = cut; uiPrefsChanged(); simRun(SEC(3)); simFlashPages = -1;
    memset(&uiPrefs, 0, sizeof uiPrefs); uiPrefsLoad(); CHECK(uiPrefs.kindIn == 2);
    if (!strcmp(uiPrefs.slotName[0], "one")) old++; else if (!strcmp(uiPrefs.slotName[0], "two")) new++; else { fails++; printf("FAIL cut after %d: \"%s\"\n", cut, uiPrefs.slotName[0]); }
  }
  CHECK(old > 3 && new > 0);

  // both damaged: our normal values
  simFlash[0x200010] ^= 0x40; simFlash[0x201010] ^= 0x40; uiPrefsLoad(); CHECK(uiPrefs.kindIn == UI_KIND_UNKNOWN && uiPrefs.kind[0].nozzle == 205 && uiPrefs.motorSeconds == 120);
  uiPrefsChanged(); simRun(SEC(3)); uiPrefs.motorSeconds = 1; uiPrefsLoad(); CHECK(uiPrefs.motorSeconds == 120);

  // never between two lines of a print
  startOwnPrint(); runUntil("G1"); uiPrefs.motorSeconds = 300; uiPrefsChanged(); memcpy(before, simFlash + 0x200000, sizeof before); simRun(SEC(10)); CHECK(!memcmp(before, simFlash + 0x200000, sizeof before));
  CHECK(uiKindFor("PLA") == 0 && uiKindFor("PLA-CF") == 0 && uiKindFor("petg") == 1 && uiKindFor("PLAX") == -1 && uiKindFor("ABS") == -1 && uiKindFor("") == -1);
}

//
// After a connection: what the printer forgets when it starts again, N14
//

static void testWishes(void)
{
  boot(); simRun(SEC(30)); CHECK(marlin.motorTimeout == 120);
  uiSet(row("=M84"), 300); simRun(SEC(1)); CHECK(marlin.motorTimeout == 300);
  marlinRestart(); simRun(SEC(40)); CHECK(marlin.motorTimeout == 300 && !marlinSaw("M84 X"));  // it had 120 again

  marlinSetValue("M420", 'S', 0); infoSettings.auto_load_leveling = 1; marlinRestart(); marlinLogClear(); simRun(SEC(40)); CHECK(marlinSaw("M420 S1"));
  infoSettings.auto_load_leveling = 0; marlinRestart(); marlinLogClear(); simRun(SEC(40)); CHECK(!marlinSaw("M420 S1"));
}

//
// 8.9: the printer with the other board, and with an older firmware
//

static void testBoard2(void)
{
  marlin.board = !SIM_BOARD; bootAway(); marlin.homed = true; CHECK(infoHost.connected);
  table(); CHECK(!boxOpen());
  set("M203 X", 300); uiSave(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_GOOD);
}

static void testOldMarlin(void)
{
  marlin.board = !SIM_BOARD; marlin.old = true; bootAway(); marlin.homed = true; CHECK(infoHost.connected);
  CHECK(readAll(PAGE_S_HEAT) && shown("M710 S") == UI_UNKNOWN && uiSet(row("M710 S"), 100) == UI_REFUSED);
  table(); CHECK(!marlinSaw("M710 S") && !boxOpen());
  set("M203 X", 300); uiSave(); simRun(SEC(1)); CHECK(uiSaveState() == UI_SAVE_GOOD); simRun(SEC(4));

  // its copy goes to this board and back without the motors
  noCopies(); set("M906 X", 600); set("M900 K", 5); uiCopyWrite(); CHECK(copyWait() == UI_COPY_GOOD && strstr(copyFile(COPY), marlinName(!SIM_BOARD))); set("M900 K", 0); set("M906 X", 580);
  uiCopyRead(); CHECK(copyWait() == UI_COPY_GOOD && uiCopyCount(UI_COPY_MOTOR) == 0 && uiCopyRow(row("M906 X")) == UI_COPY_SEND && uiCopyRow(row("M900 K")) == UI_COPY_SEND);
  uiCopyForget(); marlin.board = SIM_BOARD; marlin.old = false; marlin.alive = false; simRun(SEC(40)); marlinRestart(); simRun(SEC(12)); while (boxOpen()) boxOk();
  uiCopyRead(); CHECK(copyWait() == UI_COPY_GOOD && uiCopyRow(row("M906 X")) != UI_COPY_SEND && uiCopyRow(row("M900 K")) == UI_COPY_SEND && !strcmp(uiCopyFrom(), marlinName(!SIM_BOARD))); noCopies();
}

const TEST tests[] = {
  {"table", testTable}, {"words", testWords}, {"busy", testBusy}, {"printing-read", testPrintingRead}, {"save", testSave}, {"mesh", testMesh}, {"copy", testCopy}, {"factory", testFactory}, {"zero", testZero},
  {"job-stop", testJobStop}, {"job-behind", testJobBehind}, {"job-bad", testJobBad}, {"job-stuck", testJobStuck}, {"map-in-file", testMapInFile}, {"foreign-start", testForeign}, {"foreign-move", testForeignMove}, {"edges", testEdges}, {"push", testPush}, {"warm", testWarm}, {"parts", testParts},
  {"defaults", testDefaults}, {"no-card", testNoCard}, {"screen-rows", testScreenRows}, {"prefs", testPrefs}, {"wishes", testWishes}, {"board-2", testBoard2}, {"old-marlin", testOldMarlin}, {0}};
