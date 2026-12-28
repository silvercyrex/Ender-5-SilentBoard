// Whole ways through the program, like a person: only what stands on the page is tapped, nothing is opened from behind.
// Each step makes a picture, out/walk-<way>-<number>-<name>.png
#include "tools.h"
#include <direct.h>

static const char * way; static int steps;
static void begin(const char * name) { way = name; steps = 0; }
static void look(const char * name) { char s[90]; sprintf(s, "walk-%s-%02d-%s", way, ++steps, name); simRun(400); simPicture(s);
  const char * cut = seenCut(); if (cut[0] && !strstr(cut, "Longest Network") && !strstr(cut, "Holder for")) { fails++; printf("FAIL %s: cut off: \"%s\"\n", s, cut); }  // only names that somebody else has given
}

static bool until(const char * text, int sec)  // waits until it stands on the page
{
  for (int i = 0; i < sec * 5; i++) { if (shows(text)) return true; simRun(200); }
  const SEEN * l; int n = seenAll(&l); fails++; printf("FAIL %s, step %d: \"%s\" does not come. On the page:", way, steps, text);
  for (int k = 0; k < n; k++) if (!l[k].button && !l[k].picture) printf(" [%s]", l[k].text);
  printf("\n"); return false;
}
static void lost(int before) { if (fails > before) { look("lost"); printf("lost after step %d\n", steps); exit(1); } }  // everything behind it would fail too
static void press(const char * text) { int n = fails; tapText(text); simRun(400); lost(n); }
static void home(void) { for (int i = 0; i < 9 && !uiShows(PAGE_HOME); i++) { tapBack(); simRun(400); } CHECK(uiShows(PAGE_HOME)); }
static void helper(void) { press("More"); press("For the helper"); if (boxOpen()) boxYes(); simRun(300); CHECK(uiShows(PAGE_HELPER)); }

static void theFiles(void)
{
  disk.on = true; disk.count = 4;
  disk.file[0] = (SIM_FILE) {0x11AA22BB, 130, "PLA", "Plant pot", "pot"};
  disk.file[1] = (SIM_FILE) {0x22AA22BB, 95, "PETG", "Phone stand", "stand"};
  disk.file[2] = (SIM_FILE) {0x33AA22BB, 28, "PLA", "Door hook", "hook"};
  disk.file[3] = (SIM_FILE) {0x44AA22BB, 0, "", "Holder for the cable of a pump", NULL};
}

static void progress(int percent, int minutes)  // OctoPrint sends M73, Marlin tells it to all
{
  char t[80]; sprintf(t, "echo: M73 Progress: %d%%; Time left: %dm;\n", percent, minutes); portRaw(0, t, strlen(t)); disk.percent = percent; disk.minutes = minutes; simRun(SEC(2));
}

static void newFilament(void)  // from the first step to the end
{
  if (!until("Pull it out", 200)) return;
  look("filament-out"); press("It is out"); look("filament-in"); press("It is in"); look("filament-goes"); until("only the new colour", 60); simRun(SEC(25)); look("filament-colour"); press("Yes");
}

static void walkWifi(void)  // a new screen: Wi-Fi, a file from the computer, the whole print with a new filament in the middle
{
  begin("wifi"); theFiles(); simAssets = false; disk.wifi = false; octoFeed = 1500;
  simRun(500); look("start"); boot(); look("home");
  press("More"); look("more"); press("Wi-Fi"); until("Home Net", 15); look("networks"); press("Home Net"); look("password"); typeText("Blue-42 fish"); look("typed"); press("Connect"); look("connecting"); disk.wifi = true;
  until("See it on the phone", 30); look("online"); press("Done"); CHECK(uiShows(PAGE_HOME) || uiShows(PAGE_MORE)); look("after"); home(); simRun(SEC(9)); look("home-again");

  press("Print"); until("Plant pot", 10); simRun(SEC(5)); look("files"); press("Plant pot"); simRun(SEC(4)); look("ready"); CHECK(shows("2\xC2\xA0h 10"));
  press("Yes, print it"); if (boxOpen()) { look("which-filament"); press("Yes, it is in"); }
  look("sending"); until("getting warm", 15); look("warm-1"); simRun(SEC(30)); look("warm-2"); CHECK(uiShows(PAGE_WARM) && canTap("Stop"));
  until("First layer", 900); look("first"); press("Closer"); look("first-closer"); press("Good"); CHECK(uiShows(PAGE_PRINT)); progress(3, 126); look("print-3"); progress(46, 70); look("print-46");

  press("Adjust"); look("adjust"); tapBack(); CHECK(uiShows(PAGE_PRINT));
  press("Pause"); until("Paused", 60); simRun(SEC(3)); look("paused"); press("Filament"); look("filament"); if (uiShows(PAGE_FILPICK)) press("PLA");
  newFilament(); until("Paused", 20); look("paused-again"); press("Go on"); look("going-on"); until("70", 300); look("print-again"); CHECK(uiShows(PAGE_PRINT) && !isPaused());

  progress(100, 0); look("print-100"); octoPrinting = false; disk.job = 0; marlinFromHost("M118 P0 A1 action:print_end"); marlinFromHost("M104 S0"); marlinFromHost("M140 S0"); marlinFromHost("G27 P2"); simRun(SEC(3)); look("done-hot"); CHECK(uiShows(PAGE_DONE));
  until("Take it off now", 1500); look("done"); press("I took it off"); if (boxOpen()) { look("question"); if (canTap("Save")) press("Save"); else boxNo(); } look("home-end"); CHECK(uiShows(PAGE_HOME) && !uiUnsaved);
}

static void walkStick(void)  // the same from the stick, without a Pi. Then a second print that is stopped, warm up, turn off
{
  char a[80], b[80]; static uint8_t d[70000]; static const char * const at[][2] = {{"pot", "Plant_pot_PLA_2h10m"}, {"stand", "Phone_stand_PETG_1h35m"}, {"hook", "Door_hook_PLA_28m"}};
  begin("stick"); _mkdir("stick-walk"); simStickDir = "stick-walk"; pi.alive = false;
  for (int i = 0; i < 3; i++)
  {
    sprintf(a, "files/%s.gcode", at[i][0]); sprintf(b, "stick-walk/%s.gcode", at[i][1]); FILE * f = fopen(a, "rb"); int n = fread(d, 1, sizeof d, f); fclose(f); f = fopen(b, "wb"); fwrite(d, 1, n, f);
    fprintf(f, "\nM140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n"); for (int k = 0; k < 160; k++) { if (k % 8 == 0) fprintf(f, "M73 P%d R%d\n", k * 100 / 160, 130 - k * 130 / 160); fprintf(f, "G1 X%d Y%d Z%.2f E%d F1800\n", 60 + k % 2 * 60, 60 + k / 2 % 2 * 60, 0.2 + k / 40 * 0.6, k); } fclose(f);
  }
  simStick = false; boot(); look("home"); simStick = true; simRun(SEC(1)); look("stick-in"); simRun(SEC(6));
  press("Print"); until("Plant pot", 10); simRun(SEC(6)); look("files"); press("Plant pot"); simRun(SEC(4)); look("ready"); press("Yes, print it"); if (boxOpen()) { look("which-filament"); press("Change filament"); look("choose"); tapBack(); look("back"); press("Yes, print it"); press("Yes, it is in"); }
  look("warm-1"); simRun(SEC(100)); look("warm-2"); until("First layer", 900); look("first"); press("Good"); look("print"); press("Pause"); until("Paused", 60); simRun(SEC(20)); look("paused"); press("Go on"); simRun(SEC(1)); look("going-on"); for (int i = 0; i < 300 && !uiShows(PAGE_PRINT); i++) simRun(200); look("print-2");
  for (int i = 0; i < 900 && isPrinting(); i++) simRun(SEC(1)); simRun(SEC(2)); look("done-hot"); CHECK(uiShows(PAGE_DONE)); until("Take it off now", 1500); look("done"); press("I took it off"); CHECK(uiShows(PAGE_HOME));

  press("Print"); until("Door hook", 10); press("Door hook"); simRun(SEC(3)); press("Yes, print it"); if (boxOpen()) press("Yes, it is in"); simRun(SEC(30)); look("second-warm"); press("Stop"); look("stop-question"); press("Keep printing"); CHECK(isPrinting()); press("Stop"); press("Stop it"); for (int i = 0; i < 200 && isPrinting(); i++) simRun(100); simRun(SEC(4)); look("stopped"); CHECK(uiShows(PAGE_STOPPED));
  until("The bed is empty now", 5); press("The bed is empty now"); CHECK(uiShows(PAGE_HOME)); look("home-hot");

  press("More"); press("Warm up"); look("warm-up"); press("PETG"); simRun(SEC(20)); look("warm-up-petg"); CHECK(marlin.nozzleTarget == 235 && marlin.bedTarget == 75); press("Cool down"); simRun(SEC(4)); look("cool-down"); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0); tapBack(); simRun(300);
  press("Turn off"); look("turn-off"); press("Turn off"); simRun(SEC(2)); look("turn-off-hot"); until("You can switch off now", 2500); look("turn-off-done"); CHECK(marlin.nozzle < 50);
}

static void walkFilament(void)  // the filament of the day, and what one does wrong
{
  begin("filament"); boot(); press("Filament"); look("choose"); press("change"); look("what-is-in"); press("PLA"); look("pla-is-in"); press("PETG"); look("warm"); newFilament(); simRun(SEC(3)); look("end"); CHECK(uiPrefs.kindIn == 1 && marlin.nozzleTarget == 0);
  home(); press("Filament"); press("Take it out"); until("Pull it out", 200); press("Stop"); simRun(SEC(3)); look("stopped"); home();
}

static void walkBed(void)  // the helper: map, screws, height
{
  begin("bed"); boot(); marlin.corner[1] = 0.12f; marlin.corner[3] = -0.2f; press("More"); press("For the helper"); look("question"); boxYes(); look("helper"); press("Bed"); look("bed"); press("Bed map"); simRun(SEC(2)); look("map-none");
  press("Measure"); look("map-question"); press("Measure"); look("map-warm"); until(" of 100", 900); simRun(SEC(20)); look("map-measures"); for (int i = 0; i < 1500 && uiJobRuns(); i++) simRun(SEC(1)); simRun(SEC(3)); look("map"); if (boxOpen()) boxOk(); CHECK(!uiUnsaved && marlin.saves);
  tapBack(); press("Bed screws"); simRun(SEC(2)); look("screws-none"); press("Measure"); simRun(SEC(12)); look("screws-measures"); for (int i = 0; i < 300 && uiJobRuns(); i++) simRun(SEC(1)); simRun(SEC(1)); look("screws");
  press("With paper"); look("paper-1"); for (int i = 0; i < 100 && !canTap("Next corner"); i++) simRun(SEC(1)); look("paper-2"); press("Next corner"); simRun(SEC(8)); look("paper-3"); press("Stop"); simRun(SEC(20)); look("screws-end"); tapBack(); tapBack();
  press("Nozzle height"); simRun(SEC(2)); look("height"); press("Set it with paper"); look("height-1"); press("Go on"); simRun(SEC(2)); look("height-2"); until("Paper under the nozzle", 60); look("height-3"); press("1"); press("Closer"); press("0.1"); for (int i = 0; i < 10; i++) press("Closer"); look("height-3b"); press("It rubs"); look("height-4"); press("Yes, save"); look("height-saves"); until("Set it with paper", 60); look("height-end"); CHECK(!uiUnsaved);
  home();
}

static void walkHelper(void)  // the helper: tune, vibration, a value, the copy, the Terminal
{
  begin("helper"); boot(); helper(); press("Tune heaters"); simRun(SEC(1)); look("tune"); press("Start"); look("tune-question"); press("Start"); simRun(SEC(30)); look("tune-runs"); until("Keep the new values?", 1200); look("tune-done"); press("Keep it"); simRun(SEC(2)); look("tune-end"); tapBack(); simRun(300);
  press("Vibration test"); simRun(SEC(2)); look("vibration"); press("Start the test"); look("vibration-question"); press("Start"); simRun(SEC(5)); look("vibration-hot"); press("Done"); simRun(SEC(900));
  if (uiShows(PAGE_HELPER)) press("Vibration test"); press("Start the test"); press("Start"); simRun(SEC(20)); look("vibration-runs"); for (int i = 0; i < 1500 && !canTap("Done"); i++) simRun(SEC(1)); look("vibration-end"); press("Done"); simRun(300); if (!uiShows(PAGE_HELPER)) tapBack(); simRun(300);
  press("Settings"); look("settings"); press("Speed"); simRun(SEC(3)); look("speed"); press("Print acceleration"); look("edit"); tapText("Type it"); look("pad"); press("6"); press("0"); press("0"); press("Use it"); look("edit-typed"); press("Use it"); simRun(SEC(1)); look("changed"); CHECK(uiUnsaved && marlinValue("M204", 'P') == 600);
  press("Undo"); look("undo-question"); press("Undo them"); simRun(SEC(3)); look("undone"); CHECK(!uiUnsaved && marlinValue("M204", 'P') == 500); press("Print acceleration"); press("Type it"); press("7"); press("0"); press("0"); press("Use it"); press("Use it"); simRun(SEC(1)); tapBack(); look("settings-changed"); press("Save"); simRun(SEC(3)); look("saved"); CHECK(!uiUnsaved && marlinStored("M204", 'P') == 700);
  press("Save and undo"); simRun(SEC(1)); look("save-page"); press("Copy to the stick"); look("copied"); NOTICE("The copy is on the stick"); simRun(SEC(5)); press("Load from the stick"); look("load"); NOTICE("The printer has the same values"); simRun(SEC(5)); tapBack(); tapBack();
  press("System"); look("system"); press("Terminal"); simRun(SEC(1)); look("terminal"); press("Write"); typeText("m114"); look("terminal-keys"); press("Send"); simRun(SEC(1)); look("terminal-answer"); home(); look("home");
}

const TEST tests[] = {{"wifi", walkWifi}, {"stick", walkStick}, {"filament", walkFilament}, {"bed", walkBed}, {"helper", walkHelper}, {0}};
