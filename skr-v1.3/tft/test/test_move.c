// Heat, filament, move. Package P2
#include "tools.h"

// every picture is also a test: no word is cut
static void picture(const char * name) { simPicture(name); const char * cut = seenCut(); if (cut[0]) { fails++; printf("FAIL %s: \"%s\" is cut\n", name, cut); } }
#define simPicture picture

static bool pushed(void) { return strstr(marlinLog(), "G1 E") != NULL; }

static float pushSum(void)  // what went through the nozzle since marlinLogClear()
{
  float sum = 0;
  for (const char * p = marlinLog(); (p = strstr(p, "G1 E")); p += 4) sum += atof(p + 4);
  return sum;
}

static void waitFor(const char * text, int sec) { for (int i = 0; i < sec * 10 && !shows(text); i++) simRun(100); if (!shows(text)) { fails++; printf("FAIL \"%s\" did not come\n", text); } }

//
// WARMUP
//

static void testWarmUp(void)
{
  boot(); openPage(PAGE_WARMUP); simPicture("warmup"); if (!ready(PAGE_WARMUP)) return;
  CHECK(!canTap("Cool down"));
  tapText("PETG"); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 235 && marlin.bedTarget == 75 && uiShows(PAGE_WARMUP) && shows("of 235") && shows("of 75")); simPicture("warmup-warms");
  marlin.fan = 200; simRun(SEC(60)); tapText("PLA"); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 205 && marlin.bedTarget == 60);
  tapText("Cool down"); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !canTap("Cool down"));

  // a third name that is wide
  strcpy(uiPrefs.kind[2].name, "PLA Silk"); uiPrefs.kind[0].colour = 1; uiPrefs.kind[1].colour = 6; goHome(); openPage(PAGE_WARMUP); simPicture("warmup-wide");
}

static void testForgotten(void)  // half an hour without a print or a job
{
  boot(); openPage(PAGE_WARMUP); if (!ready(PAGE_WARMUP)) return;
  tapText("PLA"); simRun(SEC(15 * 60)); marlin.bedTarget = 60; simRun(SEC(14 * 60)); CHECK(marlin.bedTarget == 60);  // Marlin itself has switched the nozzle off
  goHome(); simRun(SEC(2 * 60)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  openPage(PAGE_WARMUP); tapText("PLA"); goHome(); simRun(SEC(120)); startOwnPrint(); simRun(SEC(40 * 60)); CHECK(!isPrinting() || marlin.bedTarget > 0);  // not in a print
}

//
// HEAT
//

static void testHeat(void)
{
  boot(); openPage(PAGE_HEAT); simPicture("heat"); if (!ready(PAGE_HEAT)) return;
  marlin.nozzleTarget = 200; marlin.bedTarget = 60; simRun(SEC(5)); CHECK(shows("200") && shows("60"));  // somebody else

  marlinLogClear(); for (int i = 0; i < 3; i++) touchFast(360, 214); CHECK(shows("215")); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 215 && marlinCount("M104") == 1);  // three taps, one command
  tapId(12); simRun(SEC(4)); CHECK(marlin.bedTarget == 55); tapId(14); simRun(SEC(4)); CHECK(marlin.bedTarget == 0 && marlin.nozzleTarget == 215);
  tapId(13); CHECK(shows("60")); simRun(SEC(4)); CHECK(marlin.bedTarget == 60);  // from "off" to the heat of the filament
  simRun(SEC(40)); simPicture("heat-on");

  tapId(5); CHECK(shows("Nozzle")); simPicture("heat-type"); tapText("1"); tapText("9"); tapText("0"); tapText("Use it"); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 190);
  for (int i = 0; i < 10; i++) tapId(3);
  simRun(SEC(4)); CHECK(marlin.nozzleTarget == 240 && !strstr(marlinLog(), "S245")); simPicture("heat-most");  // the frame, R1
  tapId(4); tapBack(); simRun(SEC(4)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 60);  // the last tap counts, also right before leaving
}

//
// TUNE
//

static void tuneFails(void) { uiPrinterLine("PID Autotune failed! Temperature too high\n"); }

static void startTune(const char * which)
{
  openPage(PAGE_TUNE); simRun(SEC(2)); tapText(which); simRun(200); tapText("Start"); CHECK(boxOpen());
  tapText("Start"); simRun(SEC(1)); CHECK(uiJobRuns() && uiPrinterInUse());  // now the one of the question
}

static void testTune(void)
{
  boot(); openPage(PAGE_TUNE); simRun(SEC(2)); simPicture("tune"); if (!ready(PAGE_TUNE)) return;
  double p = marlinValue("M301", 'P'), i = marlinValue("M301", 'I');
  CHECK(shows("210")); tapId(4); CHECK(shows("205")); for (int k = 0; k < 5; k++) tapId(5);
  CHECK(shows("220") && !shows("225")); tapText("Bed"); CHECK(shows("60")); simPicture("tune-bed"); tapText("Nozzle"); for (int k = 0; k < 2; k++) tapId(4); CHECK(shows("210"));
  marlinLogClear(); tapText("Start"); CHECK(boxOpen() && shows("210") && !marlinSaw("M303")); simPicture("tune-ask"); tapText("Back"); CHECK(uiShows(PAGE_TUNE) && !uiJobRuns());

  startTune("Nozzle"); CHECK(marlinSaw("M303 E0 S210 C5 U1") && marlinSaw("M106 S0")); simRun(SEC(35)); CHECK(canTap("Stop")); simPicture("tune-runs");
  simRun(SEC(60)); CHECK(boxOpen() && shows("22.22") && shows("77.8") && shows("Before")); simPicture("tune-done"); tapText("Keep it"); simRun(SEC(3));
  CHECK(marlinSaw("M500") && marlinStored("M301", 'P') == 22.22 && marlin.nozzleTarget == 0 && !uiJobRuns() && uiShows(PAGE_TUNE) && shows("22.22"));

  marlinSetValue("M301", 'P', p); startTune("Nozzle"); simRun(SEC(95)); CHECK(boxOpen()); marlinLogClear(); tapText("Throw away"); simRun(SEC(3)); CHECK(marlinSaw("M501") && !marlinSaw("M500"));

  // stop, and a failure: nothing stays
  startTune("Bed"); CHECK(marlinSaw("M303 E-1 S60 C5 U1")); simRun(SEC(20)); marlinLogClear(); tapText("Stop"); simRun(SEC(5));
  CHECK(marlinSaw("M108") && marlinSaw("M501") && !marlinSaw("M500") && !uiJobRuns() && marlin.bedTarget == 0 && !boxOpen() && uiShows(PAGE_TUNE));
  startTune("Nozzle"); simRun(SEC(20)); marlinLogClear(); direct(tuneFails); simRun(SEC(5)); CHECK(boxOpen() && shows("It did not work") && shows("too hot") && marlinSaw("M501") && !marlinSaw("M500")); simPicture("tune-failed"); boxOk();
  CHECK(marlin.nozzleTarget == 0 && !uiJobRuns()); (void) i;

  // other changes must not be stored or lost with it, N6
  uiUnsaved = true; simRun(300); tapText("Start"); tapText("Start"); CHECK(shows("Keep your changes?") && !uiJobRuns()); tapText("Save"); simRun(SEC(3)); CHECK(marlinSaw("M303")); marlinLogClear();

  // a print of OctoPrint begins in it
  octoStart(NULL, 0); simRun(SEC(120)); CHECK(!uiJobRuns() && printPage() && !marlinSaw("M501") && !marlinSaw("M500") && !marlinSaw("M104") && !marlinSaw("M140") && !boxOpen());
}

//
// FILMOVE
//

static void toWarm(const char * kind)  // from HOME into the first step
{
  if (marlin.nozzle > 150) { marlin.nozzle = 150; simRun(SEC(5)); }
  goHome(); tapText("Filament"); CHECK(uiShows(PAGE_FILPICK)); marlinLogClear(); tapText(kind); simRun(300); CHECK(uiShows(PAGE_FILMOVE) && shows("Warming up") && uiPrinterInUse());
}

static void testFilament(void)
{
  boot(); marlin.homed = true; if (!ready(PAGE_FILPICK) || !ready(PAGE_FILMOVE)) return;
  uiPrefs.kindIn = 0; marlin.pos[3] = 12.5f; tapText("Filament"); simPicture("filament"); layoutIs("FILPICK", "");
  tapText("PETG"); marlinLogClear(); simRun(SEC(20)); simPicture("filament-warm"); layoutIs("FILMOVE", "1 warm");
  CHECK(marlin.nozzleTarget == 235 && !pushed() && marlin.bedTarget == 0);  // the hotter one of both, nothing moves while it is cold
  waitFor("Pull it out", 120); simPicture("filament-out"); layoutIs("FILMOVE", "2 out"); CHECK(pushSum() == -100 && marlin.nozzle >= 230 && uiPrefs.kindIn == 0);
  marlinLogClear(); tapText("Stuck"); simRun(SEC(2)); CHECK(!canTap("It is out")); simPicture("filament-pulls"); waitFor("Pull it out", 30); CHECK(pushSum() == -50);
  tapText("It is out"); CHECK(uiPrefs.kindIn == UI_KIND_NOTHING && shows("Squeeze the lever")); simPicture("filament-in"); layoutIs("FILMOVE", "3 in");
  tapText("Will not go"); CHECK(boxOpen() && shows("at a slant")); simPicture("filament-tip"); boxOk(); simRun(300); CHECK(shows("Squeeze the lever"));
  marlinLogClear(); tapText("It is in"); CHECK(uiPrefs.kindIn == 1); simRun(SEC(3)); simPicture("filament-goes"); waitFor("only the new colour", 60); simRun(SEC(1)); CHECK(!canTap("A bit more"));
  simRun(SEC(25)); simPicture("filament-colour"); layoutIs("FILMOVE", "4 colour"); CHECK(pushSum() == 100); tapText("A bit more"); simRun(SEC(12)); CHECK(pushSum() == 120);
  tapText("Yes"); simRun(SEC(5)); CHECK(uiShows(PAGE_HOME) && marlin.nozzleTarget == 0 && !uiPrinterInUse() && filmoveResult() == FILMOVE_DONE); simPicture("filament-done");
  CHECK(marlin.maxPush <= 10 && fabsf(marlin.pos[3] - 12.5f) < 0.001f && !marlinSaw("M82") && !marlinSaw("M83") && !marlinSaw("M600") && !marlinSaw("M701") && !marlinSaw("M702") && !marlinSaw("M410"));

  // only out. Then nothing is in: no step for the old one
  tapText("Filament"); tapText("Take it out"); waitFor("Pull it out", 120); simPicture("filament-only-out"); tapText("It is out"); simRun(SEC(1)); CHECK(uiShows(PAGE_HOME) && uiPrefs.kindIn == UI_KIND_NOTHING);
  tapText("Filament"); CHECK(!canTap("Take it out") && shows("Nothing")); simPicture("filament-nothing"); tapText("change"); simPicture("filament-change"); tapText("TPU"); CHECK(uiPrefs.kindIn == 2 && canTap("Take it out"));
  tapText("change"); tapText("Nothing"); marlinLogClear(); tapText("TPU"); waitFor("Squeeze the lever", 120); CHECK(!pushed()); simPicture("filament-first");
  tapText("Stop"); simRun(SEC(5)); CHECK(!uiInStack(PAGE_FILMOVE) && uiShows(PAGE_FILPICK) && marlin.nozzleTarget == 0 && uiPrefs.kindIn == UI_KIND_NOTHING && !pushed());
}

static void testFilamentStop(void)  // in every step
{
  boot(); if (!ready(PAGE_FILPICK) || !ready(PAGE_FILMOVE)) return;
  for (int step = 0; step < 6; step++)
  {
    marlin.relativeE = step & 1; marlin.pos[3] = 7.25f; uiPrefs.kindIn = 0; toWarm("PLA"); simRun(SEC(2));
    if (step == 1) { while (!pushed()) simRun(100); simRun(SEC(4)); }           // it pulls
    if (step >= 2) waitFor("Pull it out", 120);
    if (step >= 3) { tapText("It is out"); simRun(500); }
    if (step >= 4) { tapText("It is in"); simRun(SEC(3)); }
    if (step == 5) { waitFor("only the new colour", 60); simRun(SEC(2)); }
    tapText("Stop"); int parts = marlinCount("G1 E"); simRun(SEC(6)); if (marlinCount("G1 E") > parts) { fails++; printf("FAIL step %d: it goes on after Stop\n", step); }
    if (uiInStack(PAGE_FILMOVE) || uiPrinterInUse() || marlin.nozzleTarget != 0 || fabsf(marlin.pos[3] - 7.25f) > 0.001f || marlin.relativeE != (step & 1)) { fails++; printf("FAIL step %d: not clean after Stop, nozzle %g, E %g\n", step, marlin.nozzleTarget, marlin.pos[3]); }
    CHECK(filmoveResult() == FILMOVE_STOPPED && !marlin.killed && !marlinSaw("M410") && !marlinSaw("M108") && uiPrefs.kindIn == (step < 3 ? 0 : step == 3 ? UI_KIND_NOTHING : 0));
  }
}

static void holdAt(float t, int sec) { for (int i = 0; i < sec * 5; i++) { marlin.nozzle = t; simRun(200); } }

static void testFilamentCold(void)
{
  boot(); if (!ready(PAGE_FILPICK) || !ready(PAGE_FILMOVE)) return;
  toWarm("PLA"); holdAt(30, 75); CHECK(shows("did not get warm") && !pushed()); simPicture("filament-not-warm");
  tapText("Try again"); simRun(SEC(1)); CHECK(shows("Do not touch") && !canTap("Try again")); waitFor("Pull it out", 120);

  // Marlin switches the nozzle off, or somebody else does: the page says it, and goes on where it was
  marlinLogClear(); marlinFromHost("M104 S0"); simRun(SEC(15)); CHECK(shows("switched off") && !pushed()); simPicture("filament-off"); holdAt(100, 3); tapText("Try again"); simRun(SEC(3)); CHECK(marlin.nozzleTarget == 235);
  waitFor("Pull it out", 120); CHECK(!pushed()); tapText("It is out"); CHECK(shows("Squeeze the lever")); tapText("Stop"); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 0);

  // the printer does not tell its lengths: ours
  marlin.mute = true; uiValue[uiRow("M603 U")] = uiValue[uiRow("M603 L")] = UI_UNKNOWN; marlin.mute = false; uiPrefs.kindIn = 0; toWarm("PLA"); waitFor("Pull it out", 120); CHECK(pushSum() == -100); tapText("Stop"); simRun(SEC(5));
}

static void testFilamentForeign(void)  // a print of OctoPrint begins in every step: nothing more goes to the printer
{
  boot(); if (!ready(PAGE_FILPICK) || !ready(PAGE_FILMOVE)) return;
  for (int step = 0; step < 5; step++)
  {
    uiPrefs.kindIn = 0; toWarm("PLA"); simRun(SEC(2));
    if (step == 1) { while (!pushed()) simRun(100); simRun(SEC(3)); }
    if (step >= 2) waitFor("Pull it out", 120);
    if (step >= 3) { tapText("It is out"); simRun(500); }
    if (step == 3) tapText("Will not go");  // with a message on top
    if (step == 4) { tapText("It is in"); simRun(SEC(3)); }
    marlinLogClear(); octoStart(NULL, 0); simRun(SEC(1)); marlinLogClear(); simRun(SEC(8));
    if (!printPage() && !boxOpen()) { fails++; printf("FAIL step %d: no page of the print\n", step); }
    if (pushed() || marlinSaw("M104") || marlinSaw("M140") || marlinSaw("M603") || marlinSaw("G92") || uiWizardOpen()) { fails++; printf("FAIL step %d: something was sent\n%s", step, marlinLog()); }
    while (boxOpen()) boxOk();
    octoPrinting = false; marlinFromHost("M118 P0 A1 action:cancel"); simRun(SEC(12)); marlinFromHost("M104 S0"); simRun(SEC(2)); while (boxOpen()) boxOk();
    goHome(); CHECK(!isPrinting());
  }
  openPage(PAGE_ESTEPS); simRun(SEC(1)); CHECK(uiShows(PAGE_ESTEPS) && shows("Which filament"));  // the rest of the wizard before does not close it
}

static void toPause(void) { pressPause(); for (int i = 0; i < 600 && !isPaused(); i++) simRun(100); simRun(SEC(20)); CHECK(isPaused()); }
static void openInPause(void) { filmoveOpen(1, true); }

static void testFilamentPause(void)  // own print
{
  writeFile("long.gcode", 900, 100000); boot(); if (!ready(PAGE_FILMOVE)) return;
  uiPrefs.kindIn = 0; marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60)); toPause();
  double e = marlin.pos[3]; float x = marlin.pos[0], y = marlin.pos[1], z = marlin.pos[2];
  for (int round = 0; round < 2; round++)
  {
    marlinLogClear(); direct(openInPause); simRun(300); CHECK(uiShows(PAGE_FILMOVE)); waitFor("Pull it out", 120); if (round == 0) simPicture("filament-pause"); CHECK(marlin.nozzleTarget == 235 && marlin.bedTarget == 60);
    if (round == 0) { tapText("Stop"); simRun(SEC(8)); CHECK(filmoveResult() == FILMOVE_STOPPED); uiPrefs.kindIn = 0; }
    else { tapText("It is out"); tapText("It is in"); waitFor("only the new colour", 60); simRun(SEC(22)); tapText("Yes"); simRun(SEC(8)); CHECK(filmoveResult() == FILMOVE_DONE); }
    CHECK(isPaused() && !uiInStack(PAGE_FILMOVE) && marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && fabs(marlin.pos[3] - e) < 0.01 && marlin.pos[0] == x && marlin.pos[1] == y && marlin.pos[2] == z);
    CHECK(!marlinSaw("G28") && !marlinSaw("G27") && !marlinSaw("M410") && !marlinSaw("M84") && !marlinSaw("M104 S0") && !marlinSaw("M140 S0"));
  }
  marlinLogClear(); pressPause(); simRun(SEC(60)); CHECK(!isPaused() && isPrinting() && marlin.maxPush <= 10 && marlinCount("F1800") > 5 && marlin.nozzleTarget == 210);
}

static bool toldBusy(void) { return strstr(portLog(2), "BUSY") != NULL; }

static void testFilamentPiPause(void)  // OctoPrint's print: the Pi never hears "busy", and going on there finds the right E in every step
{
  boot(); if (!ready(PAGE_FILMOVE)) return;
  uiPrefs.kindIn = 0; startRemotePrint(); simRun(SEC(10));
  for (int step = 0; step < 5; step++)
  {
    octoPaused = true; marlinFromHost("M118 P1 A1 action:pause"); for (int i = 0; i < 300 && !isPaused(); i++) simRun(100); simRun(SEC(3)); CHECK(isPaused());
    double e = marlin.pos[3]; uiPrefs.kindIn = 0; marlinLogClear(); direct(openInPause); simRun(SEC(1)); CHECK(uiShows(PAGE_FILMOVE) && !uiPrinterInUse());
    if (step == 1) while (!pushed()) simRun(100);
    if (step >= 2) waitFor("Pull it out", 120);
    if (step >= 3) tapText("It is out");
    if (step == 4) { tapText("It is in"); simRun(SEC(4)); }
    CHECK(!uiPrinterInUse());
    marlinFromHost("M118 P1 A1 action:resume"); marlinFromHost("M104 S210"); int parts = 0; float first = -1000;  
    simRun(SEC(4));  // beforePrintResumed waits for the bed first, and the simulator says "ok" to a move only at its end
    if (fabs(marlin.pos[3] - e) > 0.01) { fails++; printf("FAIL step %d: E was %g, at the end of the warm-up %g\n", step, e, marlin.pos[3]); }
    octoPaused = false;
    for (int i = 0; i < 100; i++) { simRun(100); if (i == 20) parts = marlinCount("G1 E"); if (first < -999 && marlin.pos[3] > e + 0.5) first = marlin.pos[3]; }
    if (fabs(first - e) > 3 || marlinCount("G1 E") > parts) { fails++; printf("FAIL step %d: E was %g, went on with %g\n", step, e, first); }
    CHECK(!uiInStack(PAGE_FILMOVE) && !uiWizardOpen() && !isPaused() && isPrinting() && marlin.nozzleTarget == 210);
  }
  CHECK(!marlinSaw("M410") && !marlinSaw("M104 S0"));
  octoPaused = true; marlinFromHost("M118 P1 A1 action:pause"); simRun(SEC(3)); direct(openInPause); waitFor("Pull it out", 120); marlinFromHost("M118 P0 A1 action:cancel"); octoPrinting = false; marlinLogClear(); simRun(SEC(15)); CHECK(!isPrinting() && !uiWizardOpen() && !uiInStack(PAGE_FILMOVE) && !marlinSaw("M104 S2"));  // cancelled there
}

//
// KINDS, PUSH
//

static void testKinds(void)
{
  boot(); if (!ready(PAGE_KINDS)) return;
  uiPrefs.kindIn = 1; openPage(PAGE_KINDS); simPicture("kinds"); tapText("PETG"); simPicture("kinds-sheet"); CHECK(shows("Name: PETG") && shows("Material: PETG"));
  tapRow("Nozzle: 235\xC2\xB0"); CHECK(shows("Nozzle")); simPicture("kinds-nozzle"); tapId(3); tapText("Use it"); simRun(300); CHECK(uiPrefs.kind[1].nozzle == 240);
  tapRow("Bed: 75\xC2\xB0"); tapText("Use it"); simRun(300); CHECK(uiPrefs.kind[1].bed == 75);
  tapRow("Material: PETG"); simPicture("kinds-material"); tapText("TPU"); simRun(300); CHECK(uiPrefs.kind[1].material == MAT_TPU);
  tapRow("Colour: Green"); simPicture("kinds-colour"); tapText(uiColourNames[2]); simRun(300); CHECK(uiPrefs.kind[1].colour == 2);
  tapRow("Name: PETG"); simPicture("kinds-name"); tapText("Use it"); simRun(300); CHECK(!strcmp(uiPrefs.kind[1].name, "PETG")); tapRow("Words: stronger"); simPicture("kinds-words"); tapText("Use it"); simRun(300);
  tapBack(); simRun(300); CHECK(uiShows(PAGE_KINDS)); simPicture("kinds-after"); tapBack(); CHECK(!uiShows(PAGE_KINDS));
  octoStart(NULL, 0); simRun(SEC(2)); openPage(PAGE_KINDS); CHECK(uiShows(PAGE_KINDS));  // also while printing
}

static void testPush(void)
{
  boot(); if (!ready(PAGE_PUSH)) return;
  marlin.pos[3] = 3; openPage(PAGE_PUSH); simPicture("push"); marlinLogClear(); tapText("Push"); CHECK(shows("Warm it up first") && !pushed()); simPicture("push-ask"); tapText("PLA"); simRun(SEC(20)); CHECK(canTap("Stop") && !canTap("Push") && uiPrinterInUse() && marlin.nozzleTarget == 205); simPicture("push-warms");
  tapText("Stop"); simRun(SEC(4)); CHECK(uiShows(PAGE_PUSH) && marlin.nozzleTarget == 0 && canTap("Push"));
  tapText("Push"); if (shows("Warm it up first")) tapText("PLA"); waitFor("Ready", 120); simPicture("push-ready"); CHECK(!pushed());
  tapText("Push"); simRun(SEC(1)); simPicture("push-moves"); simRun(SEC(5)); CHECK(pushSum() == 10 && marlinSaw("G1 E5 F180") | marlinSaw("G1 E6 F180") && canTap("Pull")); marlinLogClear();
  tapId(3); CHECK(shows("50")); tapText("Pull"); simRun(SEC(5)); tapText("Stop"); simRun(SEC(1)); int n = marlinCount("G1 E"); simRun(SEC(6)); CHECK(n == marlinCount("G1 E") && pushSum() > -30 && canTap("Pull") && marlin.nozzleTarget == 205);
  for (int i = 0; i < 12; i++) { if (i < 4) tapId(2); tapId(5); }
  CHECK(shows("10") && shows("1\xC2\xA0mm")); marlinLogClear(); tapText("Push"); simRun(SEC(2)); CHECK(marlinSaw("G1 E1 F600"));
  tapBack(); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 0 && marlin.pos[3] == 3 && marlin.maxPush <= 10 && !uiPrinterInUse());  // it had been off before

  // it was warm before: it stays
  marlinFromHost("M104 S205"); marlin.nozzle = 205; simRun(SEC(5)); openPage(PAGE_PUSH); tapText("Pull"); simRun(SEC(1)); marlinLogClear(); octoStart(NULL, 0); simRun(SEC(1)); marlinLogClear(); simRun(SEC(8)); CHECK(printPage() && !uiWizardOpen() && !pushed() && !marlinSaw("M104"));
}

//
// ESTEPS
//

static void toLeft(void)  // to the last step
{
  openPage(PAGE_ESTEPS); simRun(SEC(2)); CHECK(shows("Which filament is in?") && !uiPrinterInUse()); simPicture("esteps-kind"); marlinLogClear(); tapText("PETG"); simRun(SEC(3)); CHECK(uiPrinterInUse() && marlin.nozzleTarget == 235 && !pushed());
}

static void testExtruder(void)
{
  boot(); if (!ready(PAGE_ESTEPS)) return;
  marlin.pos[3] = 5; toLeft(); simPicture("esteps-warm"); layoutIs("ESTEPS", "1");
  waitFor("120", 120); simPicture("esteps-mark"); layoutIs("ESTEPS", "2"); CHECK(!pushed()); tapText("Done"); simRun(SEC(35)); simPicture("esteps-push"); layoutIs("ESTEPS", "3");
  waitFor("How far is the mark?", 100); CHECK(pushSum() == 100 && marlin.maxPush <= 10 && marlinSaw("F60")); layoutIs("ESTEPS", "4"); CHECK(shows("93.0 becomes 93.0"));
  for (int i = 0; i < 5; i++) tapId(5); simRun(300); simPicture("esteps-left"); CHECK(shows("22.5") && shows("93.0 becomes 95.4"));  // 9300 / 97.5
  tapText("Use it"); simRun(300); CHECK(shows("Keep your changes?") && marlinValue("M92", 'E') == 95.4 && marlinStored("M92", 'E') == 93); simPicture("esteps-save"); tapText("Save"); simRun(SEC(5));
  CHECK(marlinStored("M92", 'E') == 95.4 && !uiInStack(PAGE_ESTEPS) && marlin.nozzleTarget == 0 && !uiPrinterInUse() && fabsf(marlin.pos[3] - 5) < 0.001f);

  // far away: asked once more
  toLeft(); waitFor("120", 120); tapText("Done"); waitFor("How far is the mark?", 130); for (int i = 0; i < 60; i++) tapId(5);
  CHECK(shows("50.0")); for (int i = 0; i < 40; i++) tapId(5); CHECK(shows("60.0")); tapText("Use it"); CHECK(boxOpen() && shows("15")); simPicture("esteps-much"); tapText("Back"); CHECK(shows("How far is the mark?") && marlinValue("M92", 'E') == 95.4);
  for (int i = 0; i < 130; i++) tapId(4); CHECK(shows("0.0")); tapText("Stop"); simRun(SEC(4)); CHECK(!uiInStack(PAGE_ESTEPS) && marlin.nozzleTarget == 0 && marlinValue("M92", 'E') == 95.4);

  // stop in the other steps, and the start of a print in each
  for (int step = 0; step < 6; step++)
  {
    marlin.pos[3] = 5; toLeft(); if (step % 3 > 0) waitFor("120", 120);
    if (step % 3 == 2) { tapText("Done"); simRun(SEC(20)); }
    if (step < 3) { tapText("Stop"); int n = marlinCount("G1 E"); simRun(SEC(12)); CHECK(n == marlinCount("G1 E") && marlin.nozzleTarget == 0 && !uiInStack(PAGE_ESTEPS) && !marlinSaw("M92 E") && fabsf(marlin.pos[3] - 5) < 0.001f); continue; }
    octoStart(NULL, 0); simRun(SEC(1)); marlinLogClear(); simRun(SEC(8)); CHECK(printPage() && !uiWizardOpen() && !pushed() && !marlinSaw("M104") && !marlinSaw("M92"));
    octoPrinting = false; marlinFromHost("M118 P0 A1 action:cancel"); simRun(SEC(12)); while (boxOpen()) boxOk(); goHome();
  }
}

//
// MOVE
//

static void testMove(void)
{
  boot(); openPage(PAGE_MOVE); simRun(SEC(1)); simPicture("move"); if (!ready(PAGE_MOVE)) return;
  marlinLogClear(); CHECK(shows("Use step 1") && !shows("Home first")); tapText("1"); CHECK(!shows("Use step 1")); tapId(7); simRun(SEC(1)); CHECK(marlinSaw("G1 Z1"));

  tapId(8); simPicture("move-home"); tapText("Everything home"); simRun(SEC(1)); CHECK(uiJobRuns()); simPicture("move-homes"); simRun(SEC(15)); CHECK(uiShows(PAGE_MOVE) && uiHomed() && marlin.homed);
  tapText("10"); static const struct { int id, axis; float way; } k[] = {{3, 0, 10}, {2, 0, -10}, {5, 1, 10}, {4, 1, -10}, {7, 2, 10}, {6, 2, -10}};
  for (int i = 0; i < COUNT(k); i++) { float was = marlin.pos[k[i].axis]; tapId(k[i].id); simRun(SEC(3)); if (fabsf(marlin.pos[k[i].axis] - was - k[i].way) > 0.01f) { fails++; printf("FAIL button %d: %g to %g\n", k[i].id, was, marlin.pos[k[i].axis]); } }
  CHECK(!marlin.relative); simRun(SEC(2)); simPicture("move-known"); char t[20]; sprintf(t, "X\xC2\xA0%.1f", marlin.pos[0]); CHECK(shows(t));

  marlinLogClear(); tapText("Motors off"); simRun(SEC(1)); CHECK(marlinSaw("M84") && uiShows(PAGE_MOVE) && !uiHomed() && canTap("Motors on")); tapText("Motors on"); simRun(SEC(1)); CHECK(marlinSaw("M17") && canTap("Motors off"));
  static const struct { const char * item, * sends; } go[] = {{"Left and right", "G28 X"}, {"Front and back", "G28 Y"}, {"Bed", "G28 Z"}, {"Park at the back", "G27 P2"}};
  for (int i = 0; i < COUNT(go); i++) { marlin.homed = true; if (i > 1) { uiSend("G28"); simRun(SEC(8)); } marlinLogClear(); tapId(8); tapRow(go[i].item); simRun(SEC(15)); CHECK(marlinSaw(go[i].sends) && uiShows(PAGE_MOVE)); }
  uiSend("M84"); simRun(SEC(2)); marlin.homed = false; marlinLogClear(); tapId(8); tapRow("Park at the back"); simRun(SEC(20)); const char * g28 = strstr(marlinLog(), "G28"); CHECK(g28 && strstr(g28, "G27 P2"));  // Marlin parks only when it knows where it is

  marlinLogClear(); tapId(8); tapText("Everything home"); simRun(SEC(1)); tapText("Stop"); simRun(SEC(10)); CHECK(!marlinSaw("M410") && !uiJobRuns() && uiShows(PAGE_MOVE));  // a stop while it homes would halt it
  tapId(8); tapText("Everything home"); simRun(SEC(1)); marlinLogClear(); octoStart(NULL, 0); simRun(SEC(10)); CHECK(printPage() && !uiJobRuns() && !marlinSaw("G1 ") && !marlinSaw("G28"));
}

static void testLight(void)
{
  static const uint8_t p[] = {PAGE_WARMUP, PAGE_HEAT, PAGE_TUNE, PAGE_FILPICK, PAGE_KINDS, PAGE_PUSH, PAGE_MOVE}; char n[40];
  boot(); uiPrefs.light = true; uiSetTheme(true); marlin.homed = true;
  for (int i = 0; i < COUNT(p); i++) { openPage(p[i]); simRun(SEC(2)); sprintf(n, "light-%d", i); simPicture(n); goHome(); }
  if (!ready(PAGE_FILMOVE)) return;
  toWarm("PLA"); simRun(SEC(2)); simPicture("light-filmove"); waitFor("Pull it out", 120); simPicture("light-filmove-2"); tapText("Stop");
}

const TEST tests[] = {{"warm-up", testWarmUp}, {"forgotten", testForgotten}, {"heat", testHeat}, {"tune", testTune}, {"filament", testFilament}, {"filament-stop", testFilamentStop}, {"filament-cold", testFilamentCold},
  {"filament-foreign", testFilamentForeign}, {"filament-pause", testFilamentPause}, {"filament-pi-pause", testFilamentPiPause}, {"kinds", testKinds}, {"push", testPush}, {"extruder", testExtruder}, {"move", testMove}, {"light", testLight}, {0}};
