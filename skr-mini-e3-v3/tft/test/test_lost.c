// Lines that get lost between screen and printer, one by one, in both directions. After each loss the printer must have run every
// command once and in the right order. Package engine, design/parts/8.md, 8.10
#include "tools.h"
#include "LineGuard.h"

#define SHOWS(t) do { if (!shows(t)) { fails++; printf("FAIL %s:%d: not on the page: %s\n", __FILE_NAME__, __LINE__, t); } } while (0)

static char wanted[20000];                 // the commands of the file
static bool reheats = false;               // the screen warms up again after a pause

static void lostFile(const char * middle)  // all sorts of commands, no line comes twice
{
  FILE * f = newFile("lost.gcode");
  char * o = wanted;

  o += sprintf(o, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nM420 S1\nG90\nM82\nG92 E0\n");
  for (int i = 0; i < 40; i++) o += sprintf(o, "G1 X%d Y%d Z%.2f E%.2f F6000\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, 0.6 + i / 8 * 0.2, i * 1.5 + 1);
  o += sprintf(o, "G92 E0.5\nM83\nG1 X70 E1.25\nM106 S128\nM486 S0\n");
  for (int i = 0; i < 10; i++) o += sprintf(o, "G1 X%d Y%d E0.%02d\n", 80 + i, 90 - i, 50 + i);
  o += sprintf(o, "%sG91\nG1 Z5\nG90\nM104 S0\nM140 S0\nG1 X26 Y200 F3000\nM107\nG1 X27 Y199\n", middle);
  fputs(wanted, f); fclose(f);
}

static bool inFile(const char * line, int n)  // is it a line of the file?
{
  for (const char * p = wanted; *p; p = strchr(p, '\n') + 1) if (!strncmp(p, line, n) && p[n] == '\n') return true;
  return false;
}

static char * ran(void)  // what the printer has done, without what the screen asks or sets by itself
{
  static char all[40000]; char * o = all;

  for (const char * p = marlinLog(); *p; p = strchr(p, '\n') + 1)
  {
    const char * l = strchr(strchr(p, ' ') + 1, ' ') + 1; int n = strcspn(l, "\n");
    if (o == all && strncmp(l, "M140 S60", 8)) continue;  // G90, M82 and the like, before the first line
    if (reheats && o - all > 60 && n > 7 && (!strncmp(l, "M1", 2) || !strncmp(l, "M190", 4))) { static const char * const heat[] = {"M140 S60", "M190 S60", "M109 S210", "M104 S210"}; bool skip = false; for (int i = 0; i < COUNT(heat); i++) skip |= !strncmp(l, heat[i], n); if (skip) continue; }
    if (inFile(l, n)) o += sprintf(o, "%.*s\n", n, l);
  }
  *o = 0; return all;
}

static void sameAsFile(const char * what)
{
  const char * a = ran(), * b = wanted;

  if (!strcmp(a, b)) return;
  while (*a && *a == *b) { a++; b++; }
  while (a > ran() && a[-1] != '\n') { a--; b--; }
  fails++; printf("FAIL %s: the printer did \"%.*s\", the file has \"%.*s\"\n", what, (int) strcspn(a, "\n"), a, (int) strcspn(b, "\n"), b);
}

static uint32_t printAll(int limit)  // to the end, with no question and no fault on the way. ms
{
  uint32_t start = OS_GetTimeMs();

  marlinLogClear(); startOwnPrint();
  for (int i = 0; i < limit * 5 && isPrinting(); i++)
  {
    if (uiShows(PAGE_FIRST)) tapText("Good"); else simRun(200);
    if (boxOpen() || uiShows(PAGE_PROBLEM)) { fails++; printf("FAIL a window opens: %s\n", pageName(PAGE_PROBLEM)); break; }
  }

  uint32_t time = OS_GetTimeMs() - start;

  if (isPrinting()) { fails++; printf("FAIL the print stands still, last command \"%s\"\n", strrchr(ran(), 'G')); direct(abortPrint); simRun(SEC(20)); }
  else simRun(SEC(15));
  while (boxOpen()) boxOk();
  goHome();
  marlin.nozzle = marlin.bed = 58; marlin.nozzleTarget = marlin.bedTarget = 0;
  return time;
}

static const char * const lines[] = {"M140 S60", "M190", "M109", "G28", "M420 S1", "G90", "M82", "G92 E0", "G1 X60 Y120 Z1.20", "G92 E0.5", "M83", "G1 X83", "M104 S0", "G1 X27"};
static const char * const words[] = {"line lost", "ok lost", "line damaged", "N lost", "line end lost"};

static void each(SIM_LOSS how)  // each sort of command once
{
  boot(); lostFile("");
  uint32_t normal = printAll(400); sameAsFile("nothing lost"); if (wire.asked > 6 || wire.done) { fails++; printf("FAIL asked %d times for nothing\n", wire.asked); }

  for (int i = 0; i < COUNT(lines); i++)
  {
    char what[80]; sprintf(what, "%s, %s", lines[i], words[how]);
    wire.done = 0; wireLose(lines[i], how);
    int before = fails; uint32_t time = printAll(400);
    sameAsFile(what);
    if (wire.done != 1) { fails++; printf("FAIL %s: %d lost\n", what, wire.done); }
    if (time > normal + SEC(9)) { fails++; printf("FAIL %s: takes %u s more\n", what, (unsigned) (time - normal) / 1000); }
    if (fails != before) { printf("  in: %s\n", what); wire.lose = NULL; if (fails > 20) return; }
  }
}

static void testLine(void)    { each(LOSE_LINE); }
static void testOk(void)      { each(LOSE_OK); }
static void testHurt(void)    { each(HURT_LINE); }
static void testNumber(void)  { each(HURT_NUMBER); }
static void testLineEnd(void) { each(LOSE_END); }

static void testTwice(void)  // the same line twice and three times, and also what Marlin says about it
{
  static const char * const says[] = {"Error:", "Resend: ", "ok"};

  boot(); lostFile(""); uint32_t normal = printAll(400);
  for (int how = 0; how <= LOSE_END; how++)
    for (int n = 2; n < 4; n++)
    {
      wireLose("G1 X60 Y120 Z1.20", how); wire.times = n; int before = fails; uint32_t time = printAll(400); sameAsFile("several times"); CHECK(time < normal + SEC(20));
      if (fails != before) printf("  in: %s, %d times, %u s more\n", words[how], n, (unsigned) (time - normal) / 1000);
    }

  for (int i = 0; i < 3; i++)
    for (int how = 0; how <= LOSE_END; how++)
    {
      int before = fails;
      marlinLogClear(); lostFile(""); startOwnPrint(); for (int k = 0; k < 3000 && !marlinSaw("Z1.20 E37"); k++) { if (uiShows(PAGE_FIRST)) tapText("Good"); simRun(100); }
      wireLose("G1 X", how); if (how == LOSE_OK && i == 2) wire.loseAnswer = "echo:"; else { wire.loseAnswer = NULL; for (int k = 0; k < 6000 && !wire.asked; k++) simRun(1); }
      if (i < 2) wire.loseAnswer = says[i];
      for (int k = 0; k < 400 && isPrinting(); k++) { simRun(SEC(1)); if (boxOpen()) { CHECK(!boxOpen()); break; } }
      CHECK(!isPrinting()); if (isPrinting()) direct(abortPrint); simRun(SEC(15)); while (boxOpen()) boxOk(); goHome(); sameAsFile("answer lost");
      if (fails != before) printf("  in: %s, then \"%s\" of the printer\n", words[how], says[i]);
      wire.loseAnswer = NULL; wire.lose = NULL; marlin.nozzle = marlin.bed = 58; marlin.nozzleTarget = marlin.bedTarget = 0; if (fails > 10) return;
    }
}

static void noise(bool whole)  // 2 of 100 lines, in both directions, seen from many starts
{
  boot(); lostFile(""); wire.whole = whole;
  for (int i = 0; i < 8; i++)
  {
    wire.done = 0; wire.noise = 20; printAll(700); wire.noise = 0; char what[40]; sprintf(what, "print %d, %d lost", i, wire.done); sameAsFile(what); CHECK(wire.done > 0); simRun(SEC(12));
    if (fails > 5) return;
  }
}

static void testNoise(void)      { noise(false); }
static void testNoiseWhole(void) { noise(true); }

static void testMany(void)  // CABLE: several lines on the way at the same time
{
  boot(); lostFile(""); SET_BIT_ON(infoSettings.general_settings, INDEX_ADVANCED_OK); infoSettings.tx_slots = 6; InfoHost_UpdateTargetTxSlots(6);
  printAll(400); sameAsFile("nothing lost");
  for (int how = 0; how <= LOSE_END; how++)
    for (int i = 6; i < COUNT(lines); i++) { char what[80]; sprintf(what, "many: %s, %s", lines[i], words[how]); wireLose(lines[i], how); printAll(420); sameAsFile(what); wire.lose = NULL; if (fails > 10) return; }
  wire.noise = 10; printAll(700); wire.noise = 0; sameAsFile("many: noise");
}

static void testLong(void)  // no false alarm: it warms up for 10 minutes, waits for a person for an hour, and stands in a pause for an hour
{
  boot(); lostFile("M600\n"); marlin.nozzle = marlin.bed = 25; marlinLogClear(); startOwnPrint();
  for (int i = 0; i < 600; i++) { marlin.bed = 30; simRun(SEC(1)); CHECK(!boxOpen() && printPage()); if (fails) return; }
  CHECK(marlinCount("M190") == 1 && wire.asked <= 3 && !marlinSaw("M118 P1 @"));

  int asked = wire.asked;
  for (int i = 0; i < 1000 && !uiShows(PAGE_PROMPT); i++) { if (uiShows(PAGE_FIRST)) tapText("Good"); simRun(SEC(1)); }
  SHOWS("Change the filament"); simRun(3600000); SHOWS("Change the filament"); CHECK(wire.asked - asked <= 6 && marlinCount("M600") == 1 && !marlinSaw("M118 P1 @"));
  marlin.nozzle = marlin.nozzleTarget = 210; wireLose("G91", LOSE_LINE); tapText("It is in"); for (int i = 0; i < 100 && isPrinting(); i++) simRun(SEC(1)); CHECK(!isPrinting()); if (isPrinting()) printf("%s", marlinLog() + strlen(marlinLog()) - 600); sameAsFile("after M600"); simRun(SEC(10)); goHome();

  // the "ok" of M600 is the one that gets lost
  marlinLogClear(); marlin.nozzle = 205; marlin.bed = 58; wireLose("M600", LOSE_OK); startOwnPrint(); for (int i = 0; i < 1000 && !uiShows(PAGE_PROMPT); i++) { if (uiShows(PAGE_FIRST)) tapText("Good"); simRun(SEC(1)); }
  tapText("It is in"); for (int i = 0; i < 100 && isPrinting(); i++) simRun(SEC(1)); CHECK(!isPrinting() && wire.done == 2); sameAsFile("ok of M600 lost"); simRun(SEC(10)); goHome();
}

static void testPause(void)  // a line of the pause or of the way back gets lost. An hour between them
{
  static const char * const at[] = {"G92 E", "G1 E", "G1 Z", "G1 X26", "M84 S", "M109", "G1 X", "G1 F"};

  boot(); lostFile("");
  for (int i = 0; i < COUNT(at); i++)
  {
    marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); runUntil("Z1.00 E3"); wire.done = 0;
    if (i < 5) wireLose(at[i], i & 1 ? LOSE_OK : LOSE_LINE);
    pressPause(); for (int k = 0; k < 40 && !(isPaused() && fabsf(marlin.pos[0] - 26) < 1); k++) simRun(SEC(1)); CHECK(isPaused() && fabsf(marlin.pos[0] - 26) < 1 && fabsf(marlin.pos[1] - 220) < 1); simRun(SEC(15)); CHECK(marlin.motorTimeout > 3600);
    float z = marlin.pos[2]; int asked = wire.asked; simRun(i ? SEC(30) : 3600000); CHECK(wire.asked == asked && marlin.pos[2] == z && z > 5 && uiShows(PAGE_PAUSED));
    reheats = i == 0 || i == 5; if (i == 5) { marlin.nozzleTarget = 0; marlin.nozzle = 150; simRun(SEC(4)); }
    if (i >= 5) wireLose(at[i], i & 1 ? LOSE_OK : LOSE_LINE);
    pressPause(); for (int k = 0; k < 400 && isPrinting(); k++) simRun(SEC(1)); CHECK(!isPrinting() && wire.done == 1); sameAsFile(at[i]); if (fails) printf("%d lost, %s\n", wire.done, at[i]); simRun(SEC(15)); while (boxOpen()) boxOk(); goHome(); wire.lose = NULL;
    marlin.nozzleTarget = marlin.bedTarget = 0; if (fails > 6) return;
  }
}

static void testStop(void)  // Stop while the line is missing: it is not sent again, and what was on the way comes once at the most
{
  static const char * const at[] = {"M109", "M190", "G28", "G1 X60 Y120 Z1.20", "G92 E0.5"};

  boot(); lostFile("");
  for (int how = 0; how <= LOSE_END; how++)
    for (int i = 0; i < COUNT(at); i++)
    {
      marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; wire.done = 0; wire.okWaits = false; wireLose(at[i], how); startOwnPrint();
      for (int k = 0; k < 200000 && !wire.done && !wire.okWaits; k++) { if (uiShows(PAGE_FIRST)) tapText("Good"); simRun(1); }
      if (how == LOSE_LINE) simRun(700);
      pressStop(); simRun(SEC(25)); CHECK(!isPrinting() && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);

      char * cancel = strstr(marlinLog(), "action:cancel"); CHECK(cancel); if (!cancel) return;
      while (cancel[-1] != '\n') cancel--;
      *cancel = 0; const char * did = ran();
      if (strncmp(did, wanted, strlen(did)) || (how == LOSE_LINE && strstr(did, at[i]))) { fails++; printf("FAIL %s, %s: not the beginning of the file\n%s", at[i], words[how], did); }
      while (boxOpen()) boxOk();
      goHome(); simRun(SEC(12)); wire.lose = NULL; if (fails > 5) return;
    }
}

static void testEmergency(void)  // while a line is missing, and nothing comes after it
{
  boot(); lostFile(""); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); wireLose("G1 X", LOSE_LINE); while (!wire.done) simRun(20);
  sendEmergencyCmd("M112\n"); simRun(SEC(60)); CHECK(marlin.killed && marlin.afterKill == 0 && uiShows(PAGE_PROBLEM));
}

static void waitJob(int seconds) { for (int i = 0; i < seconds && uiJobRuns(); i++) simRun(SEC(1)); CHECK(!uiJobRuns()); simRun(SEC(1)); }

static void testMap(void)  // the bed is measured with a minute for each point, and Marlin says nothing in between
{
  boot(); marlin.tapTime = 60; openPage(PAGE_MAP); simRun(SEC(2)); marlinLogClear(); marlin.bed = 60; tapText("Measure"); CHECK(boxOpen()); tapText("Measure"); waitJob(8000); CHECK(!boxOpen() && marlinCount("G29 P1") == 1 && marlinSaw("M500") && shows("Flat"));
  int marks = marlinCount("M118 P1 @"); if (marks > 14) { fails++; printf("FAIL %d marks: the queue of the printer has only 16 places\n", marks); }
  goHome(); marlin.tapTime = 0;

  static const char * const at[] = {"M140", "G28", "G29 P1", "G29 T1", "G29 P3", "G29 S0", "M500", "M118 P1 ui"};
  for (int how = 0; how <= LOSE_END; how++)
    for (int i = 0; i < COUNT(at); i++)
    {
      marlin.bed = 60; openPage(PAGE_MAP); simRun(SEC(2)); marlinLogClear(); tapText("Measure again"); int saves = marlin.saves; wireLose(at[i], how); tapText("Measure"); waitJob(260);
      if (boxOpen() || marlin.saves != saves + 1 || marlinCount("G29 P1") != 1 || !shows("Flat") || marlinValue("M420", 'S') != 1) { fails++; printf("FAIL map, %s, %s\n%s", at[i], words[how], marlinLog()); }
      while (boxOpen()) boxOk();
      goHome(); wire.lose = NULL; if (fails > 3) return;
    }

  // the answer of the mark behind a command
  openPage(PAGE_MAP); simRun(SEC(2)); tapText("Measure again"); tapText("Measure"); for (int i = 0; i < 40 && !marlinSaw("G28"); i++) simRun(500); wire.loseAnswer = "ui "; waitJob(260); CHECK(!boxOpen() && shows("Flat")); goHome();
}

static void testJobStop(void)  // Stop in a job while its command is missing
{
  static const char * const at[] = {"M140", "G28", "G29 P1"};

  boot();
  for (int how = 0; how <= LOSE_END; how++)
    for (int i = 0; i < COUNT(at); i++)
    {
      marlin.bed = 40; openPage(PAGE_MAP); simRun(SEC(2)); tapText(canTap("Measure") ? "Measure" : "Measure again"); wire.done = 0; wire.okWaits = false; wireLose(at[i], how); tapText("Measure"); for (int k = 0; k < 4000 && !wire.done && !wire.okWaits && uiJobRuns(); k++) simRun(20);
      simRun(500); tapText("Stop"); waitJob(60); simRun(SEC(20)); CHECK(!uiJobRuns() && marlin.bedTarget == 0 && marlin.nozzleTarget == 0); if (boxOpen()) { fails++; printf("FAIL job stop, %s, %s: a box\n", at[i], words[how]); }
      while (boxOpen()) boxOk();
      goHome(); wire.lose = NULL; if (fails > 3) return;
    }
}

static void testSettings(void)  // reading, setting, saving: the page never says "did not answer"
{
  static const char * const at[] = {"M503", "M203 X", "M203\n", "M118 P1 ui", "M500"};

  boot();
  for (int how = 0; how <= LOSE_END; how++)
    for (int i = 0; i < 4; i++)
    {
      wireLose(i == 2 ? "M118" : at[i], how); openPage(PAGE_S_SPEED); simRun(SEC(9)); CHECK(uiReadState() == UI_READ_DONE && uiValue[uiRow("M203 X")] != UI_UNKNOWN);
      int32_t v = 200 + i; CHECK(uiSet(uiRow("M203 X"), v) == UI_SENT); simRun(SEC(9)); CHECK(uiValue[uiRow("M203 X")] == v && marlinValue("M203", 'X') == v);
      int saves = marlin.saves; if (i == 3) wireLose("M500", how); uiSave(); simRun(SEC(9)); CHECK(uiSaveState() == UI_SAVE_GOOD && marlin.saves == saves + 1 && marlinStored("M203", 'X') == v && !boxOpen());
      if (fails) { printf("  in: %s, %s\n", at[i], words[how]); return; }
      wire.lose = NULL; goHome();
    }

  // one line of the answer, and the mark behind it
  for (int i = 0; i < 2; i++) { wire.loseAnswer = i ? "ui " : "M205"; openPage(PAGE_S_SPEED); simRun(SEC(6)); CHECK(uiReadState() == UI_READ_DONE && !boxOpen()); goHome(); }
}

static void testOther(void)  // OctoPrint warms up for minutes with "busy" all the time. Our line is lost, and does not wait for that
{
  boot(); wireLose("M204 T", LOSE_LINE); marlin.bed = 25; marlinFromHost("M190 S110"); simRun(SEC(3)); CHECK(uiSend("M204 T1234") == UI_SENT); simRun(SEC(1)); CHECK(wire.done == 1);
  simRun(SEC(4)); CHECK(wire.asked == 1);
  simRun(SEC(150)); CHECK(marlinCount("M204 T1234") == 1);
}

static void testStart(void)  // the screen alone starts again: the printer counts from another number. Then the printer alone
{
  wireCount(500); boot(); CHECK(marlinCount("M115") >= 1 && infoMachineSettings.firmwareType == FW_MARLIN); openPage(PAGE_S_SPEED); simRun(SEC(2)); CHECK(uiReadState() == UI_READ_DONE); goHome();
  CHECK(wire.asked <= 2); lostFile(""); printAll(400); sameAsFile("after a start");
  wireCount(0); int asked = wire.asked; CHECK(uiSend("M114") == UI_SENT); simRun(SEC(6)); printAll(400); sameAsFile("the printer has forgotten its number"); CHECK(wire.asked - asked <= 6);  // no temperatures come then, so it is seen before a print. In a print: "restart"
  marlin.alive = false; simRun(SEC(20)); marlinRestart(); simRun(SEC(10)); while (boxOpen()) boxOk(); printAll(400); sameAsFile("after its reset button");

  // a file with numbers and sums of its own, and one that sets the number
  FILE * f = newFile("numbers.gcode"); fputs("M110 N0\nN1 M140 S60*98\nN2 M104 S210*101\nN3 M190 S60*111\n N4 M109 S210*99\nN5 G28*22\nG92 E0\n", f); fclose(f); strcpy(wanted, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG92 E0\n"); printAll(400); sameAsFile("file with numbers");
}

static void testStrange(void)  // lines that Marlin would not take with a number
{
  boot(); marlinLogClear(); char t[120];
  static const char * const s[] = {"M117 one ; two", "M117 back\\slash", "M117 five * three", "M117 123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890", "M117 1234567890123456789012345678901234567890123456789012345678901234567890123", "M117 \xC3\xA4\xC3\xB6"};
  for (int i = 0; i < COUNT(s); i++) { snprintf(t, sizeof t, "%s\n", s[i]); uiSend(t); simRun(SEC(1)); CHECK(isIdleCmdQueue()); snprintf(t, sizeof t, "%.20s", s[i]); if (!marlinSaw(t)) { fails++; printf("FAIL did not arrive: %s\n", s[i]); } }
  CHECK(wire.asked == 0); wireLose("M117 1", LOSE_LINE); snprintf(t, sizeof t, "%s\n", s[3]); uiSend(t); uiSend("M114"); simRun(SEC(12)); CHECK(marlinSaw("M114") && isIdleCmdQueue() && !boxOpen());  // too long for a number: it is left out, and it goes on
}

static void testCut(void)  // a wire comes off
{
  for (int back = 0; back < 2; back++)
  {
    if (!back) { boot(); lostFile(""); }
    marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(1)); bool * wireOff = back ? &wire.cutBack : &wire.cut;

    *wireOff = true; simRun(SEC(20)); CHECK(!boxOpen() && isPrinting()); *wireOff = false; simRun(SEC(6)); CHECK(!uiShows(PAGE_PROBLEM));  // for a moment
    *wireOff = true; simRun(SEC(45)); CHECK(uiShows(PAGE_PROBLEM)); SHOWS("The printer does not answer"); if (!back) simPicture("lost-wire");
    *wireOff = false; simRun(SEC(7)); CHECK(!uiShows(PAGE_PROBLEM) && isPrinting()); for (int i = 0; i < 400 && isPrinting(); i++) simRun(SEC(1)); CHECK(!isPrinting()); sameAsFile("a wire was off"); simRun(SEC(15)); while (boxOpen()) boxOk(); goHome();

    // for a long time: the nozzle stands on the print
    marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(1)); *wireOff = true; simRun(SEC(290)); CHECK(isPrinting() && marlin.nozzleTarget == 210); simRun(SEC(25)); CHECK(!isPrinting() && uiInStack(PAGE_PROBLEM)); SHOWS("The print has ended"); SHOWS("for 5\xC2\xA0minutes"); if (!back) simPicture("lost-five"); boxOk(); CHECK(uiShows(PAGE_PROBLEM));
    if (back) CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);  // the way there is whole
    marlinLogClear(); *wireOff = false; simRun(SEC(20)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !marlinSaw("G1 ") && !uiInStack(PAGE_PROBLEM) && uiShows(PAGE_STOPPED)); SHOWS("Print stopped"); while (boxOpen()) boxOk(); goHome(); simRun(SEC(10));
    if (fails) { printf("  in: %s\n", back ? "the wire back" : "the wire to the printer"); return; }
  }
}

static void testRestart(void)  // the printer board starts again in the middle of a print: it does not know its place any more, so nothing of the file may follow
{
  static const char * const at[] = {"M109", "G28", "Z1.00 E3", "Z1.00 E3"};  // the last one in a pause
  static const char * const lost[] = {NULL, "start", "External"};            // which of its words get lost, 3: both

  boot(); lostFile("");
  for (int how = 0; how < 4; how++)
    for (int i = 0; i < COUNT(at); i++)
    {
      int before = fails;
      marlinLogClear(); marlin.nozzle = i ? 209 : 150; marlin.bed = 59; startOwnPrint(); if (i > 1) toPrint(); runUntil(at[i]); simRun(300); if (i == 3) { pressPause(); simRun(SEC(15)); CHECK(isPaused()); }
      if (how < 3) wire.loseAnswer = lost[how]; else wire.cutBack = true;
      marlinRestart(); wire.cutBack = false; marlinLogClear(); simRun(SEC(20));
      if (i == 3 && how == 3 && isPaused()) { CHECK(!marlinSaw("G1 ")); pressPause(); simRun(SEC(20)); }  // nothing was sent in the pause, so it is seen with "Go on"
      CHECK(!isPrinting() && boxOpen()); SHOWS("The print has ended"); SHOWS("has started again"); if (how == 0 && i == 2) { simPicture("printer-restarts"); CHECK(!seenCut()[0]); }
      boxOk(); CHECK(uiShows(PAGE_STOPPED)); simRun(SEC(60));
      CHECK(!marlinSaw("G1 ") && !marlinSaw("M104 S2") && !marlinSaw("M109") && !marlinSaw("M190") && !marlinSaw("M140 S6") && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !isPrinting());
      if (fails != before) { printf("  in: %s, lost %d\n%.1500s", at[i], how, marlinLog()); if (fails > 6) return; }
      while (boxOpen()) boxOk();
      goHome(); simRun(SEC(10)); wire.loseAnswer = NULL;
    }
  printAll(400); sameAsFile("the next print");

  // a print of OctoPrint: it knows by itself, and nothing goes to the printer
  startRemotePrint(); marlinLogClear(); marlinRestart(); simRun(SEC(5)); CHECK(!boxOpen() && !marlinSaw("M104") && !marlinSaw("G1 "));
}

static void silent(int cut)  // 1: the wire to the printer is off, 2: the wire back, 3: both
{
  wire.cut = cut & 1; wire.cutBack = cut & 2; uiSend("M114"); for (int i = 0; i < 60 && !uiShows(PAGE_PROBLEM); i++) simRun(SEC(1)); CHECK(uiShows(PAGE_PROBLEM) && shows("E8"));
}

static void endsNow(uint8_t how) {}

static void testSilentOff(void)  // "Turn off" on the red page E8: Marlin has not switched the heaters off itself
{
  boot(); lostFile("");
  for (int cut = 1; cut < 4; cut++)
  { // Back: nothing has happened, and the print goes on with the wire
    marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(1)); silent(cut);
    tapText("Turn off"); simRun(500); SHOWS("Turn off the printer?"); tapText("Back"); simRun(SEC(1)); CHECK(uiShows(PAGE_PROBLEM) && isPrinting() && marlin.nozzleTarget == 210);
    wire.cut = wire.cutBack = false; for (int i = 0; i < 400 && isPrinting(); i++) simRun(SEC(1)); CHECK(!isPrinting()); sameAsFile("Turn off, Back"); simRun(SEC(15)); while (boxOpen()) boxOk(); goHome();

    // ... or for ever: the rule of 5 minutes still holds
    marlinLogClear(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(1)); silent(cut); tapText("Turn off"); simRun(500); tapText("Back"); simRun(SEC(300)); CHECK(!isPrinting()); if (cut == 2) CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
    wire.cut = wire.cutBack = false; simRun(SEC(15)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0); while (boxOpen()) boxOk(); goHome(); simRun(SEC(10));

    // Turn off
    for (int own = 1; own >= 0; own--)
    {
      marlin.nozzle = 209; marlin.bed = 59;
      if (own) { startOwnPrint(); toPrint(); simRun(SEC(1)); } else { openPage(PAGE_WARMUP); uiWarm(205, 60); uiWizardBegin(endsNow); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 205); }
      silent(cut); tapText("Turn off"); simRun(500); tapText("Turn off"); simRun(SEC(2)); CHECK(!isPrinting() && uiShows(PAGE_OFF)); if (cut == 2) CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
      marlinLogClear(); if (own) { for (int i = 0; i < 60 && !shows("You can switch off now"); i++) simRun(SEC(1)); SHOWS("You can switch off now"); }
      wire.cut = wire.cutBack = false; simRun(SEC(12)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !marlinSaw("G1 ") && !marlinSaw("M109"));
      if (fails) { printf("  in: wire %d, own %d: %.0f %.0f\n%s", cut, own, marlin.nozzleTarget, marlin.bedTarget, marlinLog()); return; }
      for (int i = 0; i < 60 && !shows("You can switch off now"); i++) simRun(SEC(1)); SHOWS("You can switch off now"); goHome(); uiWarmEnd(false); uiWizardEnd(UI_END_HALTED); simRun(SEC(5)); while (boxOpen()) boxOk(); goHome(); pi.alive = true; simRun(SEC(12)); CHECK(marlin.nozzleTarget == 0);
    }
  }

}

static void testSilentOcto(void)
{
  // OctoPrint prints on, only the screen does not hear it: the Pi refuses, and its print keeps its heat
  disk.on = true; boot(); startRemotePrint(); simRun(SEC(5)); pi.printing = true; silent(3); tapText("Turn off"); simRun(500); tapText("Turn off"); simRun(SEC(5)); CHECK(boxOpen()); SHOWS("Not possible now"); CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60);
  boxOk(); wire.cut = wire.cutBack = false; simRun(SEC(40)); CHECK(isPrintingFromRemoteHost() && marlin.nozzleTarget == 210 && octoPrinting);
  // ... and when it does not print any more: off
  silent(3); octoPrinting = pi.printing = false; tapText("Turn off"); simRun(500); tapText("Turn off"); simRun(SEC(50)); SHOWS("You can switch off now"); wire.cut = wire.cutBack = false; simRun(SEC(12)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testOwnNumbers(void)  // "M110" of a file or of a person as the first thing after switching on: the numbers belong to the screen
{
  FILE * f;

  boot(); f = newFile("m110.gcode"); strcpy(wanted, "M140 S60\nG28\nG91\nG1 Z5 F600\nG1 Z6 F600\nG90\nG92 E0\nG1 X50 Y50 F3000\n"); fprintf(f, "M110 N0\n%s", wanted); fclose(f);
  marlin.nozzle = 210; printAll(100); sameAsFile("M110 N0"); CHECK(!marlinSaw("M110") && wire.asked <= 3);
  static const char * const s[] = {"M110 N5", "M110", "M110 N7 ; x", "M117 M110 N3", "N3 M110 N3*36"};
  for (int i = 0; i < COUNT(s); i++) { int asked = wire.asked; marlinLogClear(); uiSend(s[i]); uiSend("M204 T1234"); simRun(SEC(4)); if (wire.asked != asked || marlinCount("M204 T1234") != 1) { fails++; printf("FAIL %s: asked %d\n%s", s[i], wire.asked - asked, marlinLog()); } }
}

static void testDigits(void)  // the "ok" is lost, and the digits of the answer are damaged: nothing may run twice, not even with G91 and M83
{
  static const struct { const char * lose, * instead; } says[] = {{"Resend: ", "Resend: 1\n"}, {"Resend: ", "Resend: 999\n"}, {"Resend: ", "Resend: 3\n"}, {"Error:", "Error:Line Number is not Last Line Number+1, Last Line: 2\n"}, {"Error:", NULL}, {"Resend: ", NULL}};

  boot(); FILE * f = newFile("digits.gcode"); char * o = wanted;
  o += sprintf(o, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG91\nM83\n"); for (int i = 0; i < 40; i++) o += sprintf(o, "G1 X%d E1.%02d F6000\n", i % 2 ? 5 : -5, i); sprintf(o, "G90\nG1 X10 Y10 F3000\n"); fputs(wanted, f); fclose(f);
  for (int many = 0; many < 2; many++)
  {
    if (many) { SET_BIT_ON(infoSettings.general_settings, INDEX_ADVANCED_OK); infoSettings.tx_slots = 6; InfoHost_UpdateTargetTxSlots(6); }
    for (int i = 0; i < COUNT(says); i++)
      for (int how = LOSE_LINE; how <= LOSE_OK; how++)
      {
        int before = fails; wire.lose = NULL; wireLose("E1.20", how); wire.loseAnswer = says[i].lose; wire.instead = says[i].instead; wire.done = 0; printAll(400); sameAsFile("damaged digits"); CHECK(wire.done == 2);
        if (fails != before) printf("  in: \"%s\" instead of \"%s\", %s, many %d\n", says[i].instead ? says[i].instead : "", says[i].lose, words[how], many);
        wire.loseAnswer = wire.instead = NULL; simRun(SEC(10)); if (fails > 6) return;
      }
  }
}

static void testStopMark(void)  // Stop while a line is repaired and the mark behind it got lost too
{
  boot(); lostFile(""); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); wire.done = 0; wireLose("G1 X", LOSE_LINE); while (!wire.done) simRun(1); while (!wire.asked) simRun(1); wireLose("M118 P1 @", LOSE_LINE); while (wire.done < 2) simRun(1);
  uint32_t t = OS_GetTimeMs(); pressStop(); for (int i = 0; i < 600 && marlin.nozzleTarget > 0; i++) simRun(100); t = OS_GetTimeMs() - t; if (t > SEC(10)) { fails++; printf("FAIL heaters off after %u ms\n", (unsigned) t); }
  CHECK(!isPrinting());
}

static void testHalt(void)  // the printer stops by itself while a line is repaired. The "ok" after M999 ends the red page
{
  boot(); lostFile(""); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); wire.done = 0; wireLose("G1 X", LOSE_LINE); while (!wire.done) simRun(1); wireLose("M118 P1 @", LOSE_LINE); while (wire.done < 2) simRun(1); CHECK(lineRepairs());
  const char * e = "Error:Printer stopped due to errors. Fix the error and use M999 to restart. (Temperature is reset. Set it after restarting)\n"; portRaw(0, e, strlen(e)); simRun(SEC(3)); CHECK(uiHalted() && uiShows(PAGE_PROBLEM) && !isPrinting());
  uiHaltAsks = true; sendEmergencyCmd("M999 S1\n"); simRun(SEC(5)); CHECK(!uiHalted() && !uiInStack(PAGE_PROBLEM)); CHECK(uiSend("M204 T1234") == UI_SENT); simRun(SEC(10)); CHECK(marlinCount("M204 T1234") == 1);
}

static void testUnknown(void)  // commands that Marlin does not know: no line was lost, so MESSAGES does not say it
{
  boot(); FILE * f = newFile("unknown.gcode"); char * o = wanted; o += sprintf(o, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n"); fputs(wanted, f);
  for (int i = 0; i < 20; i++) { fprintf(f, "EXCLUDE_OBJECT_START NAME=part%d\nG1 X%d Y60 E%d F6000\n", i, 60 + i, i); o += sprintf(o, "G1 X%d Y60 E%d F6000\n", 60 + i, i); } fclose(f);
  printAll(400); sameAsFile("unknown commands"); openPage(PAGE_MESSAGES); simRun(500); CHECK(!shows("was sent again"));
}

const TEST tests[] = {{"restart", testRestart}, {"silent-off", testSilentOff}, {"silent-octo", testSilentOcto}, {"own-numbers", testOwnNumbers}, {"digits", testDigits}, {"stop-mark", testStopMark}, {"halt", testHalt}, {"unknown", testUnknown}, {"line", testLine}, {"ok", testOk}, {"damaged", testHurt}, {"number", testNumber}, {"line-end", testLineEnd}, {"twice", testTwice}, {"noise", testNoise}, {"noise-whole", testNoiseWhole}, {"many", testMany},
  {"long", testLong}, {"pause", testPause}, {"stop", testStop}, {"emergency", testEmergency}, {"map", testMap}, {"job-stop", testJobStop}, {"settings", testSettings}, {"other-port", testOther}, {"start", testStart}, {"strange", testStrange}, {"cut", testCut}, {0}};
