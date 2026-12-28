// Bed map, screws, sensor, nozzle height. Package P3
#include "tools.h"
#include "ui_inside.h"

static void makeMap(void) { for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] = 0.01f * (i % 7); marlinSetValue("M420", 'S', 1); }

// opens the page and goes to the step with the paper
static void toPaper(void)
{
  openPage(PAGE_HEIGHT); simRun(SEC(3)); CHECK(shows("-2.10")); marlinLogClear();
  tapText("Set it with paper"); CHECK(shows("Get ready") && uiPrinterInUse() && !marlinLog()[0]); simPicture("height-ready"); layoutIs("HEIGHT", "1");
  tapText("Go on"); simRun(SEC(1)); simPicture("height-homes"); CHECK(shows("It finds its start") && canTap("Stop")); layoutIs("HEIGHT", "2");
  simRun(SEC(20)); CHECK(shows("Paper under the nozzle") && marlin.pos[0] == 112 && marlin.pos[1] == 115 && marlin.pos[2] == 2);
}

static bool nothingStored(void) { return !marlinSaw("M500") && !marlinSaw("M851 Z") && marlinValue("M851", 'Z') == -2.1; }

static void testHeight(void)
{
  boot(); if (!ready(PAGE_HEIGHT)) return;
  makeMap(); openPage(PAGE_HEIGHT); simRun(SEC(2)); simPicture("height"); layoutIs("HEIGHT", ""); goHome();
  toPaper(); simPicture("height-paper"); CHECK(marlinValue("M420", 'S') == 0);
  tapText("1"); tapText("Closer"); CHECK(shows("-1.10") && !canTap("1"));       // -2.10 from before, + 2 where the nozzle begins, - 1. The big step is gone near the bed
  for (int i = 0; i < 11; i++) tapText("Closer");
  tapText("0.05"); tapText("Closer"); simRun(SEC(1)); CHECK(shows("New number") && shows("-2.25") && fabsf(marlin.baby + 2.15f) < 0.001f && !uiUnsaved); simPicture("height-paper-2"); layoutIs("HEIGHT", "3 paper");
  tapText("It rubs"); CHECK(shows("Is it right?") && shows("-2.25") && nothingStored()); simPicture("height-right"); layoutIs("HEIGHT", "4");
  tapText("Not yet"); CHECK(shows("-2.25")); tapText("Away"); tapText("Closer"); tapText("It rubs"); tapText("Yes, save"); CHECK(canTap("Emergency stop") && !shows("Stop it")); simPicture("height-saving");
  simRun(SEC(20)); CHECK(uiShows(PAGE_HEIGHT) && shows("-2.25") && !uiUnsaved && !uiPrinterInUse());
  CHECK(marlinStored("M851", 'Z') == -2.25 && marlinValue("M420", 'S') == 1 && marlinStored("M420", 'S') == 1 && marlin.baby == 0 && marlin.homed);

  // other changes must not slip into the memory with it, N6
  uiUnsaved = true; simRun(300); tapText("Set it with paper"); CHECK(shows("Keep your changes?")); tapText("Undo"); simRun(SEC(2)); CHECK(marlinSaw("M501") && shows("Get ready")); tapText("Stop");
  CHECK(shows("Set it with paper") && !uiJobRuns());  // nothing has moved, so nothing moves back
}

static void testHeightStop(void)  // in every step: nothing is stored, the head goes up, the map is on again
{
  boot(); if (!ready(PAGE_HEIGHT)) return;
  makeMap();
  for (int step = 0; step < 3; step++)
  {
    if (step == 0)
    { // while it homes: Marlin may not be interrupted there
      openPage(PAGE_HEIGHT); simRun(SEC(3)); marlinLogClear(); tapText("Set it with paper"); tapText("Go on"); simRun(SEC(2)); tapText("Stop"); CHECK(shows("Stopping") && shows("It finds its start first")); simPicture("height-stopping");
      CHECK(!marlinSaw("M410"));
    }
    else
    {
      toPaper(); if (step == 1) tapText("Closer"); else { tapText("Closer"); tapText("It rubs"); tapText("Not yet"); }
      tapText("Stop"); simPicture("height-away"); CHECK(canTap("Emergency stop"));
    }
    simRun(SEC(25)); CHECK(uiShows(PAGE_HEIGHT) && shows("Set it with paper") && nothingStored() && !uiUnsaved && !uiPrinterInUse());
    CHECK(marlinValue("M420", 'S') == 1 && marlin.pos[2] == 10 && marlin.baby == 0 && marlinSaw("G1 Z10")); goHome();
  }
}

static void testHeightEdges(void)
{
  boot(); if (!ready(PAGE_HEIGHT)) return;
  toPaper(); int before = marlinCount("M290");
  for (int i = 0; i < 10; i++) tapText("Away"); 
  CHECK(shows("0.90") && !boxOpen()); tapText("Away"); CHECK(boxOpen()); simPicture("height-limit"); boxOk(); CHECK(shows("Paper under the nozzle") && marlinCount("M290") == before + 10);
  tapText("It rubs"); CHECK(boxOpen() && !shows("Is it right?")); boxOk();  // the sensor would be over the nozzle
  tapText("1"); tapText("Closer"); tapText("Closer"); for (int i = 0; i < 40 && !boxOpen(); i++) { tapText("Closer"); simRun(100); }
  CHECK(boxOpen()); boxOk(); simRun(SEC(1)); CHECK(marlin.baby >= -3.901f);

  // the printer cannot store it
  marlin.eepromBad = true; tapText("Away"); tapText("It rubs"); tapText("Yes, save"); simRun(SEC(30)); CHECK(boxOpen() && shows("Not saved")); boxOk();
  CHECK(shows("Set it with paper") && uiUnsaved && canTap("Save")); marlin.eepromBad = false; goHome(); if (boxOpen()) boxYes(); simRun(SEC(3));

  // a print of OctoPrint begins in the middle: nothing of the wizard goes to the printer any more
  openPage(PAGE_HEIGHT); simRun(SEC(3)); tapText("Set it with paper"); tapText("Go on"); simRun(SEC(20)); CHECK(shows("Paper under the nozzle")); marlinLogClear(); octoStart(NULL, 0); simRun(SEC(2)); CHECK(printPage() && !uiWizardOpen()); simRun(SEC(5));
  CHECK(!marlinSaw("G1 Z10 F300") && !marlinSaw("M420") && !marlinSaw("M851 Z") && !marlinSaw("G28\n"));
}

//
// Bed screws
//

static void corners(float a, float b, float c) { marlin.corner[1] = a; marlin.corner[2] = b; marlin.corner[3] = c; }

static void testScrews(void)
{
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); marlinSetValue("M420", 'S', 1); corners(-0.10f, 0.02f, 0.18f); openPage(PAGE_SCREWS); simRun(SEC(3)); simPicture("screws-new"); layoutIs("SCREWS", "new"); marlinLogClear();
  tapText("Measure"); simRun(SEC(8)); CHECK(shows("of 4") && canTap("Stop") && canTap("Emergency stop")); simPicture("screws-measuring"); layoutIs("WORK", "with a drawing");
  simRun(SEC(20)); CHECK(uiShows(PAGE_SCREWS) && shows("OK") && shows("1/8 turn") && shows("loosen") && shows("1/4 turn") && shows("tighten") && !boxOpen()); simPicture("screws"); layoutIs("SCREWS", "");
  const char * at = marlinLog(); static const char * const order[] = {"G28", "G30 X50 Y50", "G30 X190 Y50", "G30 X190 Y180", "G30 X50 Y180", "G27 P2", "M420 S1"};
  for (int i = 0; i < COUNT(order); i++) { const char * p = strstr(at, order[i]); if (!p) { fails++; printf("FAIL %s is missing\n", order[i]); break; } at = p; }
  CHECK(marlinValue("M420", 'S') == 1);

  // it got worse: the other way round
  corners(-0.3f, 0.02f, 0.4f); tapText("Measure again"); simRun(SEC(28)); CHECK(boxOpen() && shows("It got worse")); tapText("Yes"); CHECK(uiPrefs.screwOther && shows("loosen")); simPicture("screws-other");
  corners(0.01f, -0.03f, 0.04f); tapText("Measure again"); simRun(SEC(28)); CHECK(boxOpen() && shows("The bed is level")); simPicture("screws-level"); tapText("Later"); CHECK(shows("OK") && !shows("turn"));

  // Stop between two corners: the next one is not measured
  marlinLogClear(); tapText("Measure again"); simRun(SEC(9)); tapText("Stop"); CHECK(shows("It finishes this step first.")); simRun(SEC(10)); CHECK(uiShows(PAGE_SCREWS) && canTap("Measure") && !marlinSaw("Y180") && !marlinSaw("M410")); simPicture("screws-stopped");
  CHECK(marlinValue("M420", 'S') == 1);
}

static void testScrewsPaper(void)
{
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); openPage(PAGE_SCREWS); simRun(SEC(3)); marlinLogClear(); tapText("With paper"); simRun(SEC(1)); CHECK(uiPrinterInUse() && canTap("Stop")); simPicture("screws-paper-moves");
  static const char * const names[] = {"Front left", "Front right", "Back right", "Back left"};
  for (int i = 0; i < 8; i++)
  {
    simRun(SEC(25)); CHECK(shows(names[i & 3]) && marlin.pos[2] == 0 && shows(i < 4 ? "Round 1 of 2" : "Round 2 of 2")); if (i == 1) simPicture("screws-paper");
    if (i < 7) tapText("Next corner");
  }
  CHECK(marlinCount(" G28\n") == 1); tapText("Done"); simRun(SEC(25)); CHECK(canTap("Measure") && marlin.pos[2] == 10 && marlinValue("M420", 'S') == 1 && !uiPrinterInUse());

  tapText("With paper"); simRun(SEC(30)); marlinLogClear(); tapText("Stop"); simRun(SEC(25)); CHECK(canTap("Measure") && marlinSaw("G1 Z10") && marlinValue("M420", 'S') == 1);
}

//
// The bed map is used again after everything, also if the page did not know before whether it is in use
//

static bool fillQueue(const char * line) { while (uiFree() > 0) storeCmd("G4 P300\n"); return true; }  // with every line of the printer

static void testMapKept(void)
{
  // the printer is busy for some seconds and has not answered yet when the person presses
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); marlinFromHost("G4 S6"); simRun(300); openPage(PAGE_SCREWS); CHECK(uiValue[uiRow("M420 S")] == UI_UNKNOWN); marlinLogClear(); tapText("Measure"); simRun(SEC(50));
  CHECK(!uiJobRuns() && shows("The bed is level") && marlinValue("M420", 'S') == 1 && marlinSaw("M420 S1")); boxYes(); CHECK(shows("OK")); goHome();

  // somebody else has switched it off since the page has read it: it stays off
  openPage(PAGE_SCREWS); simRun(SEC(2)); marlinSetValue("M420", 'S', 0); tapText("Measure"); simRun(SEC(50)); CHECK(!uiJobRuns() && marlinValue("M420", 'S') == 0); boxYes(); makeMap(); goHome();

  // Stop, and somebody else fills the queue all the time
  openPage(PAGE_SCREWS); simRun(SEC(2)); tapText("Measure"); simRun(SEC(9)); CHECK(marlinValue("M420", 'S') == 0); tapText("Stop");
  uiListen(fillQueue); for (int i = 0; i < 3000 && uiJobStopping(); i++) simRun(5);
  simRun(SEC(1)); uiListen(NULL); simRun(SEC(25)); CHECK(!uiJobRuns() && marlinValue("M420", 'S') == 1); goHome();

  // the printer never tells: nothing moves
  marlin.mute = true; openPage(PAGE_SCREWS); simRun(SEC(1)); marlinLogClear(); tapText("Measure"); simRun(SEC(40)); CHECK(!uiJobRuns() && !marlinSaw("G28") && !marlinSaw("G30")); while (boxOpen()) boxOk(); goHome();
  openPage(PAGE_SCREWS); marlinLogClear(); tapText("With paper"); simRun(SEC(40)); CHECK(!uiWizardOpen() && !uiJobRuns() && !marlinSaw("G28") && !marlinSaw("G1 ")); marlin.mute = false; while (boxOpen()) boxOk(); goHome();
}

static void testMapKeptHeight(void)  // M500 stores whether the map is in use, so here a wrong answer would stay for ever
{
  boot(); if (!ready(PAGE_HEIGHT)) return;
  makeMap(); openPage(PAGE_HEIGHT); simRun(SEC(3)); uiValue[uiRow("M420 S")] = UI_UNKNOWN;
  tapText("Set it with paper"); tapText("Go on"); simRun(SEC(22)); CHECK(shows("Paper under the nozzle")); for (int i = 0; i < 20; i++) tapText("Closer"); tapText("It rubs"); tapText("Yes, save"); simRun(SEC(25));
  CHECK(!uiJobRuns() && marlinValue("M420", 'S') == 1 && marlinStored("M420", 'S') == 1);
}

static void testRelative(void)  // somebody has left G91: the wizard must not take its places as distances
{
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); marlinFromHost("G91"); simRun(500); openPage(PAGE_SCREWS); simRun(SEC(2)); tapText("With paper"); simRun(SEC(30)); CHECK(!marlin.relative && marlin.pos[0] == 50 && marlin.pos[1] == 50 && marlin.pos[2] == 0);
  marlinFromHost("G91"); simRun(500); tapText("Next corner"); simRun(SEC(15)); CHECK(marlin.pos[0] == 190 && marlin.pos[1] == 50 && marlin.pos[2] == 0);
  marlinFromHost("G91"); simRun(500); tapText("Stop"); simRun(SEC(25)); CHECK(marlin.pos[2] == 10 && !uiJobRuns()); goHome();

  marlinFromHost("G91"); simRun(500); toPaper(); marlinFromHost("G91"); simRun(500); for (int i = 0; i < 20; i++) tapText("Closer"); tapText("It rubs"); marlinLogClear(); tapText("Yes, save"); simRun(SEC(25));
  const char * g90 = strstr(marlinLog(), "G90"), * up = strstr(marlinLog(), "G1 Z10"); CHECK(g90 && up && g90 < up && !uiJobRuns());
}

static void testMotorsStay(void)  // Marlin releases the motors after 2 minutes without a move. The person may need longer for a screw
{
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); openPage(PAGE_SCREWS); simRun(SEC(2)); tapText("With paper"); simRun(SEC(25)); CHECK(shows("Front left") && marlin.motorTimeout == PAUSE_MOTOR_SEC);
  simRun(SEC(300)); CHECK(shows("Front left") && marlin.homed); tapText("Stop"); simRun(SEC(25)); CHECK(marlin.motorTimeout == NORMAL_MOTOR_SEC); goHome();
  toPaper(); CHECK(marlin.motorTimeout == PAUSE_MOTOR_SEC); goHome(); simRun(SEC(25)); CHECK(!uiWizardOpen() && marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void testCornerMissing(void)  // the sensor does not reach a corner: Marlin says so and goes on. It must not look good
{
  boot(); if (!ready(PAGE_SCREWS)) return;
  makeMap(); corners(-0.3f, 0.3f, 0.4f); marlinSetValue("M851", 'X', -55); openPage(PAGE_SCREWS); simRun(SEC(3)); marlinLogClear(); tapText("Measure"); simRun(SEC(40));
  CHECK(boxOpen() && shows("One corner is missing") && shows("Front right")); simPicture("screws-missing"); boxOk(); CHECK(canTap("Measure") && !shows("OK") && !shows("turn") && !uiJobRuns() && marlinValue("M420", 'S') == 1);
}

//
// The bed map
//

static void undo(void) { tapText("Undo"); if (boxOpen()) tapText("Undo them"); }

static void row(const char * name)  // a list remembers its page: back to the first one
{
  seenAll(NULL); for (int i = 0; i < 3 && !shows("1 of ") && shows(" of "); i++) simTouch(436, 105);
  tapRow(name);
}

static float meshWas[10][10];
static void keepMesh(void) { memcpy(meshWas, simMesh, sizeof meshWas); }
static bool meshSame(void) { for (int i = 0; i < 100; i++) if (fabsf(simMesh[i / 10][i % 10] - meshWas[i / 10][i % 10]) > 0.0005f) return false; return true; }
static bool noHeat(void) { return marlin.nozzleTarget == 0 && marlin.bedTarget == 0; }

static bool inOrder(const char * const * order, int count)
{
  const char * at = marlinLog();
  for (int i = 0; i < count; i++) { const char * p = strstr(at, order[i]); if (!p) { printf("FAIL %s is missing or too early\n", order[i]); return false; } at = p + strlen(order[i]); }
  return true;
}

// the printer has a map in its place 1, stored and in use
static void storedMap(void) { makeMap(); marlinFromHost("G29 S0"); simRun(500); marlinFromHost("M500"); simRun(500); marlinLogClear(); keepMesh(); }

static void waitJob(int seconds) { for (int i = 0; i < seconds && uiJobRuns(); i++) simRun(SEC(1)); CHECK(!uiJobRuns()); simRun(SEC(1)); }
static void waitPoint(const char * text) { for (int i = 0; i < 3000 && !shows(text); i++) simRun(200); CHECK(shows(text)); }

static void testMapLook(void)  // three states of the page. Looking at it moves nothing
{
  boot(); openPage(PAGE_BED); simPicture("bed"); if (!ready(PAGE_BED) || !ready(PAGE_MAP)) return;
  goHome(); marlinLogClear(); openPage(PAGE_MAP); simRun(SEC(2)); CHECK(shows("Not measured yet") && canTap("Measure")); simPicture("map-none"); layoutIs("MAP", "none"); goHome();

  storedMap(); openPage(PAGE_MAP); CHECK(!shows("Flat") || shows("Map 1, in use")); simRun(SEC(2)); CHECK(shows("Flat") && shows("0.06") && shows("Map 1, in use")); simPicture("map-flat"); layoutIs("MAP", "flat"); goHome();
  for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] = 0.06f * (i / 10) - 0.03f * (i % 10) + 0.004f; marlinSetValue("M420", 'S', 0);
  openPage(PAGE_MAP); simRun(SEC(2)); CHECK(shows("Not flat") && shows("0.81") && shows("Map 1, off")); simPicture("map-not-flat"); layoutIs("MAP", "not flat"); CHECK(!marlinSaw("G28") && !marlinSaw("G29 P") && !marlinSaw("G29 A") && !marlinSaw("M420 S"));
  tapText("Bed screws"); CHECK(uiShows(PAGE_SCREWS)); tapBack(); CHECK(uiShows(PAGE_MAP)); goHome();

  // the light theme
  uiSetTheme(true); openPage(PAGE_MAP); simRun(SEC(2)); simPicture("map-light"); goHome(); openPage(PAGE_POINTS); simRun(SEC(2)); simPicture("points-light"); goHome(); openPage(PAGE_MESHTEST); simPicture("meshtest-light"); goHome();
}

static void askMeasure(void) { openPage(PAGE_MAP); simRun(SEC(2)); tapText(canTap("Measure") ? "Measure" : "Measure again"); CHECK(boxOpen()); tapText("Measure"); }

static void testMeasure(void)
{
  boot(); if (!ready(PAGE_MAP)) return;
  storedMap(); marlin.badPoint = true; openPage(PAGE_MAP); simRun(SEC(2)); marlinLogClear();
  tapText("Measure again"); CHECK(boxOpen() && shows("for PLA, 60") && shows("100 places")); simPicture("measure-ask"); layoutIs("ASK", "measure for"); tapText("Not yet"); CHECK(!uiJobRuns() && !marlinSaw("G28"));

  // another heat: a sheet with the three kinds, or own numbers
  tapText("Measure again"); tapText("Other"); simPicture("measure-heat"); CHECK(shows("Heat for the map") && shows("PLA, 60")); tapText("PETG, 75\xC2\xB0"); CHECK(boxOpen() && shows("for PETG, 75")); tapText("Not yet");

  tapText("Measure again"); tapText("Measure"); simRun(SEC(3)); simPicture("measure-warm"); CHECK(shows("Measuring the bed") && shows("It gets warm first") && canTap("Stop") && canTap("Emergency stop") && marlin.bedTarget == 60 && !marlinSaw("G29 P1"));
  waitPoint("41 of 100"); CHECK(shows("min left") && marlin.bedTarget == 60); simPicture("measure-41");
  waitJob(200); CHECK(uiShows(PAGE_MAP) && !boxOpen() && shows("Flat") && noHeat() && !uiUnsaved && marlin.saves == 2); simPicture("measure-done");
  static const char * const order[] = {"M503", "M140 S60", "G28", "G29 P1\n", "G29 T1", "G29 P3", "G29 P3", "G29 P3", "G29 T1", "G29 A", "G29 S0", "M500", "G27 P2"}; if (!inOrder(order, COUNT(order))) { fails++; printf("%s", marlinLog()); }
  CHECK(marlinValue("M420", 'S') == 1 && marlinStored("M420", 'S') == 1 && memcmp(simSlots[0], simMesh, sizeof simMesh) == 0 && !meshSame());
  CHECK(!strcmp(uiPrefs.slotName[0], "PLA"));

  // what the sensor did not reach is worked out, and stays so after the screen has started again: the last column and the point that failed
  for (int k = 0; k < 100; k++) CHECK(uiMeshMeasured(k / 10, k % 10) == (k / 10 < 9 && k != 11));
  goHome(); openPage(PAGE_MAP); simRun(SEC(2)); CHECK(!uiMeshMeasured(9, 4) && !uiMeshMeasured(1, 1) && uiMeshMeasured(1, 2));
}

static void testMeasureHeat(void)  // own numbers, and the heat that does not come
{
  boot(); if (!ready(PAGE_MAP)) return;
  openPage(PAGE_MAP); simRun(SEC(2)); tapText("Measure"); tapText("Other"); tapText("Other heat"); CHECK(shows("Heat of the bed")); simPicture("measure-pad"); tapText("5"); tapText("0"); tapText("Use it"); CHECK(shows("Nozzle at the same time")); tapText("1"); tapText("5"); tapText("0"); tapText("Use it");
  CHECK(boxOpen() && shows("heated to 50")); tapText("Measure"); simRun(SEC(2)); CHECK(marlin.bedTarget == 50 && marlin.nozzleTarget == 150); simPicture("measure-warm-2");

  // Stop while it gets warm: there was no map before, and there is none now
  tapText("Stop"); waitJob(40); CHECK(noHeat() && uiShows(PAGE_MAP) && shows("Not measured yet") && !marlinSaw("G29 P1") && !marlinSaw("M500") && !marlinSaw("G29 S") && marlinValue("M420", 'S') == 0); goHome();

  // somebody turns the heat off meanwhile
  askMeasure(); simRun(SEC(2)); marlinLogClear(); marlinFromHost("M140 S0"); waitJob(60); CHECK(boxOpen() && shows("It did not get warm") && !marlinSaw("G29 P1")); simPicture("measure-cold"); boxOk(); CHECK(noHeat());
}

static void testMeasureStop(void)
{
  boot(); if (!ready(PAGE_MAP)) return;
  for (int old = 0; old < 2; old++)
  {
    marlin.deafM108 = old; storedMap(); CHECK(meshSame()); askMeasure(); waitPoint("41 of 100"); simRun(200); marlinLogClear(); int saves = marlin.saves;
    tapText("Stop"); CHECK(!canTap("Stop")); if (old) simPicture("measure-stopping");
    if (old) { simRun(SEC(25)); CHECK(uiJobRuns()); CHECK(shows("It does not stop") && canTap("Emergency stop")); simPicture("measure-stop-old"); tapText("Wait"); }  // it goes on to the end of this command, and then it is over
    waitJob(120); CHECK(meshSame() && marlinValue("M420", 'S') == 1 && noHeat() && !uiUnsaved && marlin.saves == saves && !marlinSaw("M500") && !marlinSaw("G29 S") && !marlinSaw("G29 P3") && marlinSaw("G29 L0") && marlinSaw("M402 R1"));
    CHECK(marlinCount("M108") > (old ? 5 : 0) && uiShows(PAGE_MAP) && shows("Flat") && shows("0.06")); goHome();
  }

  // with changes that are not saved: first the question, or Stop would throw them away with the half map
  marlin.deafM108 = false; openPage(PAGE_MAP); simRun(SEC(2)); uiUnsaved = true; simRun(300); tapText("Measure again"); tapText("Measure"); CHECK(shows("Keep your changes?")); simPicture("measure-changes"); tapText("Save"); simRun(SEC(2)); CHECK(marlinSaw("M500") && uiJobRuns());
  // the print of somebody else ends it, and nothing more comes from the screen
  waitPoint("5 of 100"); tapText("Stop"); waitJob(60); goHome();

  // no map before
  marlinFromHost("G29 P0"); simRun(500); marlinFromHost("M500"); simRun(500); askMeasure(); waitPoint("12 of 100"); marlinLogClear(); tapText("Stop"); waitJob(60);
  CHECK(marlinSaw("G29 P0") && !marlinSaw("M500") && !marlinSaw("G29 S") && !uiUnsaved && noHeat() && marlinValue("M420", 'S') == 0 && shows("Not measured yet")); goHome();

  // more than five places without an answer: the sensor is broken
  storedMap(); marlin.badPoints = 5; askMeasure(); waitPoint("41 of 100"); waitJob(150); CHECK(!boxOpen() && uiShows(PAGE_MAP)); goHome();
  storedMap(); marlin.badPoints = 6; askMeasure(); waitJob(400); CHECK(shows("could not be measured") && noHeat() && meshSame() && marlinValue("M420", 'S') == 1); simPicture("measure-broken"); while (boxOpen()) tapId(3); goHome();
}

static void testMeasureForeign(void)  // OctoPrint starts, or the printer halts, while the bed is measured. Nothing goes out any more
{
  boot(); if (!ready(PAGE_MAP)) return;
  storedMap(); askMeasure(); waitPoint("21 of 100"); marlinLogClear(); octoStart(NULL, 0); simRun(SEC(120)); CHECK(!uiJobRuns() && !marlinSaw("M500") && !marlinSaw("G29") && !marlinSaw("M420") && !marlinSaw("M104 S0") && !marlinSaw("M140 S0"));
}

//
// MAPTOOLS
//

static void tool(const char * name) { openPage(PAGE_MAPTOOLS); simRun(SEC(1)); marlinLogClear(); row(name); }

static void testMapTools(void)
{
  boot(); if (!ready(PAGE_MAPTOOLS)) return;
  // nothing there to work with: it says so
  tool("Centre the map"); waitJob(20); CHECK(boxOpen() && shows("There is no map here") && !marlinSaw("G29 P5")); simPicture("maptools-none"); boxOk(); CHECK(!uiUnsaved); goHome();

  storedMap(); openPage(PAGE_MAPTOOLS); simPicture("maptools"); goHome();
  tool("Centre the map"); waitJob(20); CHECK(boxOpen() && shows("0.030") && marlinSaw("G29 P5 C0") && uiUnsaved); simPicture("maptools-centre"); boxOk(); CHECK(fabsf(simMesh[0][0] + 0.0297f) < 0.001f);
  undo(); simRun(SEC(2)); CHECK(meshSame() && !uiUnsaved); goHome();

  simMesh[3][3] = simMesh[3][4] = NAN; tool("Fill the gaps"); waitJob(20); CHECK(marlinSaw("G29 P3") && !isnan(simMesh[3][3]) && !isnan(simMesh[3][4]) && uiUnsaved); CHECK(!marlinSaw("M500")); undo(); simRun(SEC(2)); goHome();

  tool("Delete the map"); CHECK(boxOpen()); simPicture("maptools-delete"); tapText("Keep it"); CHECK(!marlinSaw("G29 P0")); row("Delete the map"); tapText("Delete"); waitJob(20); CHECK(marlinSaw("G29 P0") && uiUnsaved && simSlots[0][1][1] > 0.005f); undo(); simRun(SEC(2)); CHECK(meshSame() && simSlot == 0); goHome();
  tool("Delete the map"); tapText("Delete"); waitJob(20); tapText("Save"); simRun(SEC(3)); CHECK(!uiUnsaved && simSlots[0][1][1] == 0); marlinFromHost("M501"); simRun(SEC(1)); CHECK(simMesh[1][1] == 0); goHome();
}

static void testMeasureMore(void)
{
  boot(); if (!ready(PAGE_MAPTOOLS)) return;
  storedMap(); tool("Measure without watching"); CHECK(shows("100 places")); tapText("Measure"); waitJob(400); CHECK(boxOpen() && shows("The map is done and saved") && noHeat() && marlinSaw("M84") && marlinSaw("M500")); simPicture("measure-alone"); boxOk(); goHome();

  simMesh[2][2] = simMesh[2][3] = NAN; keepMesh(); tool("Measure missing points"); CHECK(shows("without a value")); tapText("Measure"); waitJob(200); CHECK(marlinSaw("G29 P1 C") && simMesh[2][2] == simMesh[2][2] && fabsf(simMesh[0][5] - meshWas[0][5]) < 0.0005f && marlinSaw("M500")); goHome();
  tool("Measure edges first"); tapText("Measure"); waitPoint("Measuring the bed"); waitPoint(" of 100"); CHECK(marlinSaw("G29 P1 U")); tapText("Stop"); waitJob(60); CHECK(!marlinSaw("M500")); goHome();
}

static void testTilt(void)
{
  boot(); if (!ready(PAGE_MAPTOOLS)) return;
  tool("Quick check"); tapText("3 places"); tapText("Measure"); waitJob(60); CHECK(boxOpen() && shows("There is no map here") && !marlinSaw("G28") && noHeat()); boxOk(); goHome();

  storedMap(); tool("Quick check"); CHECK(shows("How many places?")); simPicture("tilt-sheet"); tapText("9 places"); CHECK(shows("taps 9 places")); tapText("Measure"); waitPoint("4 of 9"); simPicture("tilt-4"); waitJob(60);
  CHECK(boxOpen() && shows("The map fits again") && shows("0.09") && marlinSaw("G29 J3") && uiUnsaved && !marlinSaw("M500") && noHeat() && marlinValue("M420", 'S') == 1); simPicture("tilt-done"); boxOk(); undo(); simRun(SEC(2)); CHECK(meshSame()); goHome();

  // the sensor fails: the map stays as it was
  marlin.badPoint = true; tool("Quick check"); tapText("3 places"); tapText("Measure"); waitJob(90); CHECK(boxOpen() && shows("Everything is put back") && meshSame() && marlinSaw("G29 J0") && noHeat() && !uiUnsaved && marlinValue("M420", 'S') == 1); simPicture("tilt-failed"); boxOk(); marlin.badPoint = false; goHome();

  // Stop: Marlin does not listen here, so it ends with this command
  tool("Quick check"); row("16 places"); tapText("Measure"); waitPoint("3 of 16"); tapText("Stop"); CHECK(shows("Stopping")); simPicture("tilt-stopping"); waitJob(60); CHECK(meshSame() && !boxOpen() && !uiUnsaved && noHeat() && marlinValue("M420", 'S') == 1);
}

//
// POINTS
//

static void testPoints(void)
{
  boot(); if (!ready(PAGE_POINTS)) return;
  storedMap(); openPage(PAGE_POINTS); simRun(SEC(2)); simPicture("points"); marlinLogClear();
  simTouch(16 + 24 * 2 + 11, 56 + 24 * (9 - 7) + 11); CHECK(shows("Back left") && shows("+0.06")); simPicture("points-2-7");                          // I2 J7
  tapText("Higher"); tapText("Higher"); tapText("Lower"); CHECK(shows("+0.07") && uiUnsaved && marlinSaw("M421 I2 J7 Q0.01") && marlinSaw("M421 I2 J7 Q-0.01")); simRun(SEC(2)); CHECK(fabsf(simMesh[2][7] - 0.07f) < 0.0005f && marlinSaw("G29 T1") && shows("+0.07"));
  for (int i = 0; i < 2; i++) tapId(4);  // to the edge
  CHECK(shows("Back left")); tapId(6); tapId(6); simPicture("points-corner"); layoutIs("POINTS", "");

  // the sheet
  tapId(3); simPicture("points-sheet"); CHECK(shows("This point")); tapText("Step 0.05"); marlinLogClear(); tapText("Lower"); CHECK(marlinSaw("Q-0.05")); tapId(3); tapText("Step 0.01");
  tapId(3); tapText("Set to a number"); CHECK(shows("Height of this point")); tapText("1"); tapText("Use it"); simRun(SEC(2)); CHECK(simMesh[0][9] == 1.0f && shows("+1.00"));
  tapId(3); row("Delete this point"); CHECK(boxOpen()); simPicture("points-delete"); tapText("Keep it"); CHECK(simMesh[0][9] == 1.0f); tapId(3); row("Delete this point"); tapText("Delete"); simRun(SEC(2)); CHECK(isnan(simMesh[0][9]) && shows("None") && !canTap("Lower")); simPicture("points-none");
  undo(); simRun(SEC(3)); CHECK(meshSame() && !uiUnsaved && shows("+0.02")); simPicture("points-undo");

  // not over 2 mm
  tapId(3); tapText("Set to a number"); tapText("2"); tapText("Use it"); simRun(SEC(2)); marlinLogClear(); tapText("Higher"); CHECK(!marlinSaw("M421") && shows("+2.00")); tapText("Lower"); CHECK(marlinSaw("M421")); simRun(SEC(2)); undo(); simRun(SEC(2));

  // a worked-out point says so
  uiPrefs.slotWorked[0][12] = 0x80; uiPrefs.slotWorked[0][0] |= 1; simRun(SEC(4)); simTouch(22, 56 + 24 * 9 + 10); CHECK(shows("Front left, guessed")); simPicture("points-guessed");
}

static void testPointsGo(void)  // the nozzle over the point, with a sheet of paper
{
  boot(); if (!ready(PAGE_POINTS)) return;
  storedMap(); openPage(PAGE_POINTS); simRun(SEC(2)); marlinLogClear(); tapId(3); tapText("To the paper"); simRun(SEC(1)); simPicture("points-going"); waitJob(40);
  static const char * const order[] = {"G28", "M420 S1", "G90", "G1 Z5", "G42 I4 J4 F6000", "G1 Z0"}; CHECK(inOrder(order, COUNT(order)));
  CHECK(uiShows(PAGE_POINTS) && uiPrinterInUse() && marlin.motorTimeout == PAUSE_MOTOR_SEC && marlin.pos[2] == 0 && fabsf(marlin.pos[0] - 108.9f) < 0.2f); simPicture("points-paper");
  marlinLogClear(); tapText("Higher"); tapId(5); tapId(3); tapText("Go there"); waitJob(40); CHECK(!marlinSaw("G28") && marlinSaw("G42 I5 J4") && marlin.pos[2] == 5 && uiPrinterInUse());
  marlinLogClear(); tapBack(); if (boxOpen()) tapText("Save"); waitJob(30); CHECK(marlin.pos[2] == 10 && !uiPrinterInUse() && marlinValue("M420", 'S') == 1 && marlin.motorTimeout == NORMAL_MOTOR_SEC); goHome();

  // the map was off: it is off again
  marlinSetValue("M420", 'S', 0); openPage(PAGE_POINTS); simRun(SEC(2)); tapId(3); tapText("Go there"); waitJob(40); CHECK(marlinValue("M420", 'S') == 1); goHome(); waitJob(30); CHECK(marlinValue("M420", 'S') == 0 && !uiPrinterInUse());

  // Stop on the way
  openPage(PAGE_POINTS); simRun(SEC(2)); marlinFromHost("M84"); marlin.homed = false; simRun(500); tapId(3); tapText("To the paper"); simRun(SEC(2)); tapText("Stop"); waitJob(40); CHECK(!uiPrinterInUse() && marlinValue("M420", 'S') == 0 && marlin.pos[2] == 10 && uiShows(PAGE_POINTS)); goHome();

  // the print of somebody else
  openPage(PAGE_POINTS); simRun(SEC(2)); tapId(3); tapText("Go there"); waitJob(40); marlinLogClear(); octoStart(NULL, 0); simRun(SEC(3)); CHECK(!uiWizardOpen() && !marlinSaw("G1 Z10 F300") && !marlinSaw("M420"));
}

//
// SLOTS
//

static void testSlots(void)
{
  boot(); if (!ready(PAGE_SLOTS)) return;
  storedMap(); openPage(PAGE_SLOTS); simRun(SEC(2)); simPicture("slots"); CHECK(shows("In use") && shows("Empty"));
  row("Map 2"); CHECK(shows("Use this one")); simPicture("slots-sheet"); tapText("Name"); simPicture("slots-type"); tapText("p"); tapText("Use it"); CHECK(shows("Map 2, p")); simPicture("slots-named");

  marlinLogClear(); row("Map 2, p"); tapText("Store the present map here"); CHECK(boxOpen()); tapText("Back"); CHECK(!marlinSaw("G29 S")); row("Map 2, p"); tapText("Store the present map here"); tapText("Store it"); waitJob(20);
  CHECK(marlinSaw("G29 S1") && simSlot == 1 && memcmp(simSlots[1], simMesh, sizeof simMesh) == 0 && uiUnsaved); simPicture("slots-stored"); tapText("Save"); simRun(SEC(2)); CHECK(!uiUnsaved);
  strcpy(uiPrefs.slotName[0], "PLA"); strcpy(uiPrefs.slotName[1], "PETG"); goHome(); openPage(PAGE_SLOTS); simRun(SEC(2)); simPicture("slots-two");
  row("Map 1, PLA"); marlinLogClear(); tapText("Use this one"); waitJob(20); CHECK(marlinSaw("G29 L0") && marlinSaw("G29 A") && simSlot == 0 && uiUnsaved); undo(); simRun(SEC(2)); CHECK(simSlot == 1);
  row("Map 1, PLA"); tapText("Use this one"); waitJob(20); tapText("Save"); simRun(SEC(3)); layoutIs("SLOTS", ""); row("Map 2, PETG"); tapText("Use this one"); waitJob(20); tapText("Save"); simRun(SEC(2)); CHECK(simSlot == 1 && !uiUnsaved);

  // an empty place: the map from before comes back
  keepMesh(); for (int i = 0; i < 100; i++) simSlots[2][i / 10][i % 10] = NAN;
  row("Map 3"); tapText("Use this one"); waitJob(30); CHECK(boxOpen() && meshSame() && simSlot == 1 && marlinValue("M420", 'S') == 1); simPicture("slots-empty"); boxOk();

  // this printer has only four
  marlinLogClear(); row("Map 6"); CHECK(!shows("Use this one") && !marlinSaw("G29"));
}

//
// MESHTEST
//

static void testMeshTest(void)
{
  boot(); if (!ready(PAGE_MESHTEST)) return;
  storedMap(); openPage(PAGE_MESHTEST); simRun(SEC(1)); simPicture("meshtest"); layoutIs("MESHTEST", "");
  for (int i = 0; i < 12; i++) tapId(4);
  CHECK(shows("0.40")); for (int i = 0; i < 12; i++) tapId(3);
  CHECK(shows("0.10")); tapId(4); tapId(4); for (int i = 0; i < 12; i++) tapId(5);
  CHECK(!shows("0.15") && shows("0.20")); for (int i = 0; i < 20; i++) tapId(6);
  CHECK(shows("0.80")); for (int i = 0; i < 8; i++) tapId(5);
  CHECK(shows("0.40")); simPicture("meshtest-edges");
  marlinLogClear(); tapText("Start"); CHECK(boxOpen() && shows("must be in the printer")); simPicture("meshtest-ask"); tapText("Not yet"); CHECK(!marlinSaw("G28")); tapText("Start"); tapText("Start"); simRun(SEC(5)); simPicture("meshtest-warm");
  runUntil("G26 B60 H205 L0.20 S0.40 P5 R100"); simRun(SEC(3)); simPicture("meshtest-prints"); waitJob(150);
  CHECK(boxOpen() && shows("Did every circle stick?") && noHeat() && marlinSaw("G27 P2") && marlinValue("M420", 'S') == 1); simPicture("meshtest-stick"); tapText("Each point"); CHECK(uiShows(PAGE_POINTS)); tapBack(); CHECK(uiShows(PAGE_MESHTEST) && !boxOpen());

  marlinLogClear(); tapText("Start"); tapText("Start"); runUntil("G26"); simRun(SEC(8)); tapText("Stop"); simPicture("meshtest-stopping"); waitJob(60); CHECK(noHeat() && !boxOpen() && marlinSaw("M108") && marlinSaw("G27 P2") && uiShows(PAGE_MESHTEST) && marlinValue("M420", 'S') == 1); goHome();
}

//
// SENSOR
//

static void testSensor(void)
{
  boot(); if (!ready(PAGE_SENSOR)) return;
  storedMap(); openPage(PAGE_SENSOR); simRun(SEC(2)); simPicture("sensor"); marlinLogClear();
  row("Pin out"); CHECK(marlinSaw("M401 R1")); row("Pin in"); CHECK(marlinSaw("M402 R1")); row("Reset"); CHECK(marlinSaw("M280 P0 S160"));
  row("Self test"); simRun(SEC(20)); CHECK(uiJobRuns() && marlinSaw("M280 P0 S120") && canTap("Stop")); simPicture("sensor-self"); marlinLogClear(); tapText("Stop"); waitJob(10); CHECK(marlinSaw("M280 P0 S160") && uiShows(PAGE_SENSOR));

  row("More sensor modes"); simPicture("sensor-modes"); marlinLogClear(); tapText("Switch mode"); CHECK(marlinSaw("M280 P0 S60"));
  row("More sensor modes"); tapText("5 volt mode"); CHECK(boxOpen() && !marlinSaw("S140")); simPicture("sensor-danger"); tapText("Back"); CHECK(!marlinSaw("S140")); row("More sensor modes"); tapText("Open drain mode"); tapText("Set it"); CHECK(marlinSaw("M280 P0 S150"));

  row("Repeat test"); CHECK(shows("10 times")); simPicture("sensor-ask"); tapText("Other"); simPicture("sensor-times"); tapText("5"); tapText("Use it"); CHECK(shows("5 times")); marlinLogClear(); tapText("Start"); waitPoint("3 of 5"); simPicture("sensor-repeat"); waitJob(60);
  CHECK(boxOpen() && shows("Good") && shows("0.001") && marlinSaw("M48 P5 X112 Y115 V2") && marlinValue("M420", 'S') == 1 && marlinSaw("G27 P2")); simPicture("sensor-good"); boxOk();
  marlin.probeSpread = 0.08f; row("Repeat test"); tapText("Start"); waitJob(90); CHECK(boxOpen() && shows("Not good") && shows("0.08")); simPicture("sensor-bad"); boxOk();
  marlin.probeSpread = 0.03f; row("Repeat test"); tapText("Start"); simRun(SEC(12)); tapText("Stop"); waitJob(60); CHECK(!boxOpen() && marlinValue("M420", 'S') == 1);
  row("Repeat test"); tapText("Start"); waitJob(90); CHECK(shows("Just good enough")); boxOk();
}

static void testMapSet(void)
{
  boot(); if (!ready(PAGE_MAPSET)) return;
  storedMap(); openPage(PAGE_MAPSET); simRun(SEC(2)); simPicture("mapset");
}

static void testBedFull(void)  // the queue is full when the button is pressed: it says so, and works later
{
  boot(); if (!ready(PAGE_MAP)) return;
  storedMap(); openPage(PAGE_POINTS); simRun(SEC(2)); marlin.deaf = true; for (int i = 0; i < 5; i++) { while (uiFree() > 0) storeCmd("G4 P1\n"); simRun(200); }
  CHECK(shows("+0.02")); tapText("Higher"); CHECK(shows("+0.02") && !uiUnsaved); simPicture("points-full"); marlin.deaf = false; simRun(SEC(3)); CHECK(meshSame());
}

const TEST tests[] = {{"map-kept", testMapKept}, {"map-kept-height", testMapKeptHeight}, {"relative", testRelative}, {"motors-stay", testMotorsStay}, {"corner-missing", testCornerMissing}, {"height", testHeight}, {"height-stop", testHeightStop}, {"height-edges", testHeightEdges}, {"screws", testScrews}, {"screws-paper", testScrewsPaper}, {"map-look", testMapLook}, {"measure", testMeasure}, {"measure-heat", testMeasureHeat}, {"measure-stop", testMeasureStop}, {"measure-foreign", testMeasureForeign}, {"maptools", testMapTools}, {"measure-more", testMeasureMore}, {"tilt", testTilt}, {"points", testPoints}, {"points-go", testPointsGo}, {"slots", testSlots}, {"meshtest", testMeshTest}, {"sensor", testSensor}, {"mapset", testMapSet}, {"full", testBedFull}, {0}};
