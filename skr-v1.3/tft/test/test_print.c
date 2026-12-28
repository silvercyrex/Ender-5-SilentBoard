// Prints: start, pause, stop, two sources, vibration check at the start. Package P1.
// The checks on the logs of the printer are the safety net: they may only become stricter
#include "tools.h"

const char * uiNoticeText(void);  // ui.c, only for tests

static void testStopDead(void)  // the Pi has died during its print
{
  boot(); marlin.homed = true; startRemotePrint();
  octoAlive = false; simRun(SEC(20)); marlin.motorTimeout = 14400;  // from its start script
  marlinLogClear(); usbLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  simRun(SEC(5)); CHECK(isPrinting());
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t <= SEC(11));
  simRun(SEC(5));
  simPicture("stop-no-answer");
  CHECK(marlinSaw("M104 S0") && marlinSaw("M140 S0") && marlinSaw("M107") && marlinSaw("G27 P2"));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.pos[0] == 26 && marlin.pos[1] == 220);
  CHECK(strstr(usbLog(), "//action:cancel") != NULL && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  boxOk();
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  simRun(SEC(2)); simPicture("print-stopped");
  octoAlive = true; marlinFromHost("M118 P0 A1 action:cancel"); simRun(SEC(1));  // a late answer does no harm
  CHECK(!isPrinting());
}

static void testStopDeadHeating(void)  // it died while the printer waits for the heat, not homed
{
  boot(); startRemotePrint();
  octoAlive = false; octoPrinting = false; marlin.nozzle = 30; marlin.homed = false; marlinFromHost("M109 S230"); simRun(SEC(10));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t <= SEC(12));
  simRun(SEC(5));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(marlinSaw("G27 P2") && marlin.pos[0] != 26);  // Marlin refuses to park
}

static void testStopAlive(void)
{
  boot(); marlin.homed = true; startRemotePrint();
  marlinLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(4));
  simRun(SEC(3));
  CHECK(!marlinSaw("G27") && !boxOpen());  // OctoPrint does the rest itself
}

static void testStopSlow(void)  // OctoPrint is fine, but the printer has long moves to finish
{
  boot(); marlin.homed = true; octoFeed = 300; startRemotePrint(); simRun(SEC(5));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  simPicture("stop-slow");
  CHECK(shows("still finishes"));
  simRun(SEC(90)); boxOk();
  CHECK(!octoPrinting && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlinSaw("G27 P2"));  // moves that OctoPrint has sent before may follow
}

static void testStopOwn(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  CHECK(marlin.pos[3] > 5);
  const char * home = strstr(marlinLog(), "G28 X Y"), * heat = strstr(marlinLog(), "M140 S60");
  CHECK(home && heat && home < heat);  // from config.ini: the parking position is right even during the warm-up
  marlinLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(5));
  simRun(SEC(10));
  const char * stop = strstr(marlinLog(), "action:cancel");
  CHECK(stop && !strstr(stop, "F1800"));  // nothing more from the file
  CHECK(marlinSaw("G27 P2") && marlinSaw("M84 X Y E") && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.pos[0] == 26);
  CHECK(!boxOpen());

  // the printer is busy for a minute (bed probing): the screen does not hang
  infoMenu.cur = 0; simRun(SEC(1)); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(20));
  marlinFromHost("G29"); simRun(SEC(2)); t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  simPicture("stop-printer-busy");
  boxOk(); simRun(SEC(70));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testPause(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  pressPause(); simRun(SEC(15));
  CHECK(isPaused() && marlin.pos[0] == 26 && marlin.pos[1] == 220 && marlin.motorTimeout == PAUSE_MOTOR_SEC);
  simPicture("paused");
  COORDINATE at; coordinateGetAll(&at);
  int printed = marlinCount("F1800");
  simRun(SEC(11 * 60));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);  // Marlin's own timeout
  simRun(SEC(20 * 60));
  CHECK(marlin.nozzle < 60 && isPaused());
  marlinLogClear();
  pressPause(); simRun(SEC(5));
  simPicture("resume-heating");
  CHECK(!isPaused());
  pressPause(); simRun(SEC(2));               // Pause while it heats again is refused
  CHECK(!isPaused());
  CHECK(!marlinSaw("G1 "));
  simRun(SEC(180));
  const char * l = marlinLog();
  const char * bed = strstr(l, "M190 S60"), * noz = strstr(l, "M109 S210"), * move = strstr(l, "G1 ");
  CHECK(bed && noz && move && bed < noz && noz < move);
  if (move) { while (move > l && move[-1] != '\n') move--; float temp = 0; sscanf(move, "%*u %f", &temp); CHECK(temp >= 208); }
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  CHECK(marlinCount("F1800") > 10 && printed > 10);
  // no jump: the first printed line follows the last one before the pause
  const char * g92 = strstr(l, "G92 E"); float e = g92 ? atof(g92 + 5) : -1; const char * next = g92 ? strstr(g92, "G1 X") : NULL;
  if (next) { next = strchr(next, 'E'); float step = atof(next + 1) - e; CHECK(step > 0 && step < 3.1f); } else CHECK(false);  // BTT may do one line twice

  // short pause: nothing to heat, no waiting
  marlinLogClear(); pressPause(); simRun(SEC(20)); CHECK(isPaused()); pressPause(); simRun(SEC(10));
  CHECK(!marlinSaw("M109") && !marlinSaw("M190") && marlinCount("F1800") > 2);
  // Stop works while it heats again
  pressPause(); simRun(SEC(20)); CHECK(isPaused()); simRun(SEC(20 * 60)); pressPause(); simRun(SEC(5));
  uint32_t t = OS_GetTimeMs(); pressStop(); while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(5)); simRun(SEC(10)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testPauseFile(void)  // M0 in the file
{
  writeFile("m0.gcode", 300, 20);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(90));
  CHECK(isPaused() && marlin.motorTimeout == PAUSE_MOTOR_SEC);
  boxOk(); simRun(SEC(12 * 60));
  CHECK(marlin.nozzleTarget == 0);  // Marlin's own timeout
  marlinLogClear(); pressPause(); simRun(SEC(120));
  CHECK(!isPaused() && marlin.motorTimeout == NORMAL_MOTOR_SEC && marlinSaw("M109 S210") && marlinCount("F1800") > 10);

  // the user picks another temperature during a pause: resume keeps it
  pressPause(); simRun(SEC(15)); CHECK(isPaused());
  storeCmd("M104 S220\n"); simRun(SEC(60)); storeCmd("M104 S0\n"); simRun(SEC(60)); CHECK(marlin.nozzleTarget == 0);
  pressPause(); simRun(SEC(60)); CHECK(!isPaused() && marlin.nozzleTarget == 220);
}

// a print from the Pi has ended: Marlin knows where it is, the screen does not
static void afterRemotePrint(void)
{
  boot(); marlin.homed = true; marlin.nozzle = 205; marlin.bed = 50;
  marlin.pos[0] = 26; marlin.pos[1] = 220; marlin.pos[2] = 70; marlin.pos[3] = 174;
}

static bool pausedAtOnce;
static void startAndPause(void) { startPrinting(); pausedAtOnce = pausePrint(true, PAUSE_NORMAL); }

static void testPauseWarmUp(void)  // Pause before the file has said where the nozzle is
{
  // while it heats, before the G28 of the file
  afterRemotePrint(); startOwnPrint(); runUntil("M190 S60"); simRun(SEC(2));
  pressPause(); simRun(SEC(1)); CHECK(isPaused());
  simRun(SEC(200)); CHECK(marlin.motorTimeout == PAUSE_MOTOR_SEC && marlin.bed > 58);
  CHECK(!marlinSaw("G1 ") && marlin.lowZ > 900 && marlin.pos[2] >= 70 && marlin.maxPush == 0);  // it stays where it is
  pressPause(); simRun(SEC(2)); CHECK(!isPaused());
  runUntil(" G28\n"); CHECK(!marlinSaw("G1 X") && !marlinSaw("G1 Z") && !marlinSaw("G1 E") && marlin.lowZ > 900);

  // during this G28, before the first move
  pressPause(); simRun(SEC(20)); CHECK(isPaused() && !marlinSaw("G1 X") && !marlinSaw("G1 Z") && marlin.pos[2] == 10);
  pressPause(); simRun(SEC(30)); CHECK(!isPaused() && marlin.lowZ > 0.1f && marlin.maxPush < 3.5f && marlinCount("F1800") > 5);

  // the next print starts from the end of this one, the pause comes at once
  pressStop(); simRun(SEC(20)); storeCmd("G28\n"); storeCmd("G1 X100 Y100 Z50 F6000\n"); simRun(SEC(15)); infoMenu.cur = 0; simRun(SEC(1));
  CHECK(!isPrinting() && marlin.pos[2] == 50); marlinLogClear(); marlin.lowZ = 999; marlin.bed = 40;
  strcpy(infoFile.path, printFile); infoFile.source = FS_TFT_USB; direct(startAndPause);
  CHECK(pausedAtOnce); simRun(SEC(30)); CHECK(isPaused() && marlin.lowZ > 900);
  pressPause(); runUntil(" G28\n"); CHECK(marlin.lowZ > 900);
}

static void testPausePurge(void)  // Pause in the start lines of the OrcaSlicer profile, before their "G92 E0"
{
  static const char start[] = "G90\nM83\nM140 S60\nM104 S150\nM190 S60\nM109 S150\nG28\nM420 S1\nG1 Z10 F300\nG1 X16 Y40 F6000\nM109 S210\nG1 Z0.3 F300\nG92 E0\nG1 Y140 E12 F500\n";
  for (int absolute = 0; absolute < 2; absolute++)
    for (int cold = 0; cold < 2; cold++)
    {
      FILE * f = newFile("orca.gcode");
      fputs(start, f); if (absolute) { fseek(f, 4, SEEK_SET); fputs("M82", f); fseek(f, 0, SEEK_END); }
      for (int i = 0; i < 200; i++) fprintf(f, "G1 X%d Y%d E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, absolute ? 13 + i : 1);
      fclose(f);

      if (!absolute && !cold) afterRemotePrint();
      marlin.pos[3] = 174; marlin.nozzle = cold ? 155 : 205; marlin.bed = 58; marlin.maxPush = 0; marlinLogClear();
      startOwnPrint(); runUntil("G1 X16 Y40"); runUntil("M109 S210"); marlin.lowZ = 999;
      pressPause(); simRun(SEC(60)); CHECK(isPaused() && marlin.pos[0] == 26 && marlin.pos[1] == 220 && marlin.pos[2] == 20 && marlin.lowZ == 20);
      CHECK(marlin.maxPush < 2.1f);
      pressPause(); runUntil("G1 Z10.000"); CHECK(!isPaused() && marlin.maxPush < 6.1f && marlin.lowZ >= 10);
      simRun(SEC(60)); CHECK(marlinCount("F1800") > 5 && marlin.maxPush < 12.1f && marlin.lowZ > 0.25f && marlin.nozzleTarget == 210);
      pressStop(); simRun(SEC(20)); infoMenu.cur = 0; simRun(SEC(1));
    }
}

static void testBusy(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; portLogClear(2);
  startOwnPrint();
  CHECK(strstr(portLog(2), "BUSY*") != NULL);
  simRun(SEC(60));
  int n = 0; for (const char * p = portLog(2); (p = strstr(p, "@W BUSY*")); p++) n++;
  CHECK(n >= 7 && n <= 8);
  CHECK(strstr(portLog(2), "FREE") == NULL);

  // OctoPrint starts a print anyway: it homes X and Y, and the first lines of its file may slip through
  static const char * const other[] = {"G28 X Y", "M83", "M104 S150", "M140 S45", "G91", "M109 S150", "G28", "G1 X10 E5"};
  usbLogClear(); marlinLogClear(); marlin.maxPush = 0;
  octoStart(other, COUNT(other));
  for (int i = 0; i < 100 && !strstr(usbLog(), "//action:disconnect"); i++) simRun(100);
  marlinFromHost("M83"); marlinFromHost("M104 S150"); marlinFromHost("M140 S45"); marlinFromHost("G91");  // were on their way
  simRun(SEC(1)); CHECK(!marlinSaw("F1800") || marlinCount("F1800") < 3);  // the own print waits
  simRun(SEC(20));
  simPicture("remote-print-refused");
  CHECK(strstr(usbLog(), "//action:disconnect") != NULL && strstr(usbLog(), "//action:cancel") == NULL && !octoPrinting);
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && !marlin.motorsOff && !marlin.relative && !marlin.relativeE && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  CHECK(marlin.pos[2] < 5 && marlin.maxPush < 3.5f);   // back at the height of the layer, no blob
  octoOnline = true;
  CHECK(isPrintingFromTFT() && !isAborted());          // OctoPrint's "cancel" does not end this print
  CHECK(infoHost.status == HOST_STATUS_IDLE);
  boxOk();
  marlinFromHost("M118 P0 A1 action:print_end"); simRun(SEC(1)); CHECK(isPrintingFromTFT());
  int before = marlinCount("F1800"); simRun(SEC(10)); CHECK(marlinCount("F1800") > before);

  pressStop(); simRun(SEC(10));
  CHECK(strstr(portLog(2), "@W FREE*") != NULL);
}

static void testRefusePaused(void)  // the own print is paused, then OctoPrint starts one
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  pressPause(); simRun(SEC(15)); CHECK(isPaused());
  static const char * const other[] = {"G28 X Y", "M84 S120", "G92 E0"};
  octoStart(other, COUNT(other)); while (!boxOpen()) simRun(20);
  marlinFromHost("M83"); marlinFromHost("G91"); marlinFromHost("M104 S150"); marlinFromHost("M84 S120"); marlinFromHost("G92 E0"); simRun(SEC(1)); boxOk();
  pressPause(); CHECK(isPaused());  // no resume yet
  simRun(SEC(20));
  CHECK(isPaused() && !octoPrinting && !marlin.relative && !marlin.relativeE);
  simRun(SEC(200)); CHECK(marlin.motorTimeout == PAUSE_MOTOR_SEC);  // X and Y stay on
  marlin.maxPush = 0; marlinLogClear(); pressPause(); simRun(SEC(60));
  CHECK(!isPaused() && marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlinCount("F1800") > 5 && marlin.maxPush < 10 && marlin.motorTimeout == NORMAL_MOTOR_SEC);

  // Stop right after the refusal: OctoPrint is disconnected all the same
  octoOnline = true; usbLogClear(); octoStart(NULL, 0); while (!boxOpen()) simRun(20); boxOk();
  pressStop(); simRun(SEC(30));
  CHECK(!isPrinting() && !octoPrinting && strstr(usbLog(), "//action:disconnect") != NULL && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void testRefuseFilePause(void)  // the same during an M0 in the file. Its lines have no Z
{
  FILE * f = newFile("m0z.gcode");
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\nG1 Z0.2 F300\n");
  for (int i = 1; i < 300; i++) fprintf(f, "%sG1 X%d Y%d E%d F1800\n", i == 20 ? "M0\n" : "", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i);
  fclose(f);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint();
  for (int i = 0; i < 6000 && !isPaused(); i++) simRun(20);
  simRun(SEC(5)); boxOk(); float at[4]; memcpy(at, marlin.pos, sizeof at);
  CHECK(isPaused() && at[2] == 0.2f && at[3] == 19);
  static const char * const other[] = {"G28 X Y", "M84 S120", "M83", "G92 E0"};
  octoStart(other, COUNT(other)); while (!boxOpen()) simRun(20);
  marlinFromHost("G28 X Y"); marlinFromHost("M84 S120"); marlinFromHost("M83"); marlinFromHost("G92 E0"); simRun(SEC(1)); boxOk(); simRun(SEC(30));
  CHECK(isPaused() && !octoPrinting && !memcmp(at, marlin.pos, sizeof at) && marlin.motorTimeout == PAUSE_MOTOR_SEC && !marlin.relativeE);
  marlin.maxPush = 0; marlinLogClear(); pressPause(); simRun(SEC(30));
  CHECK(!isPaused() && marlinCount("F1800") > 5 && marlin.pos[2] == 0.2f && marlin.maxPush < 1.1f && marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void testRefuseWarmUp(void)  // the own print has not moved yet: nothing to go back to
{
  afterRemotePrint(); startOwnPrint(); runUntil("M190 S60");
  static const char * const other[] = {"M104 S150"};
  octoStart(other, 1); while (!boxOpen()) simRun(20);
  boxOk(); runUntil(" G28\n"); CHECK(!marlinSaw("G1 X") && !marlinSaw("G1 Z") && marlin.lowZ > 900);
  simRun(SEC(60)); CHECK(isPrintingFromTFT() && marlinCount("F1800") > 5 && marlin.nozzleTarget == 210 && marlin.lowZ > 0.1f && marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void marlinPause(bool stop)  // Marlin's own pause (M600, M125) in the screen's print, or when nothing prints
{
  writeFile("m600.gcode", 100, -1);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(20)); CHECK(isPrintingFromTFT());
  marlinFromHost("M118 P0 A1 action:paused");
  for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1));  // after the moves in the queue
  CHECK(isPrintingFromTFT() && isPaused());
  if (stop) pressStop();
  marlinFromHost("M118 P0 A1 action:resumed"); marlinFromHost("M118 P0 A1 action:prompt_begin Resuming");
  for (int i = 0; i < 600 && isPrinting(); i++) simRun(SEC(1));
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  marlinFromHost("M118 P0 A1 action:paused"); marlinFromHost("M118 P0 A1 action:resumed"); simRun(SEC(60));  // the last moves end
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  for (int i = 0; i < 3 && boxOpen(); i++) boxOk();
  infoMenu.cur = 0; simRun(SEC(1)); openPage(PAGE_OFF); CHECK(uiShows(PAGE_OFF) || shows("Turn off the printer?"));  // it does not open while the screen thinks that something prints
}

static void testMarlinPause(void) { marlinPause(false); }
static void testMarlinPauseStop(void) { marlinPause(true); }

static void testStartTwice(void)  // OctoPrint's plugin repeats the start message after the warm-up
{
  boot(); marlin.homed = true; startRemotePrint(); simRun(SEC(5)); CHECK(isPrintingFromRemoteHost());
  marlinFromHost("M118 P1 A1 action:print_start"); simRun(SEC(2));
  CHECK(isPrintingFromRemoteHost() && printPage() && !isPaused());
  marlinFromHost("M118 P1 A1 action:pause"); simRun(SEC(2)); CHECK(isPaused());
  marlinFromHost("M118 P1 A1 action:resume"); marlinFromHost("M118 P1 A1 action:resume"); simRun(SEC(2)); CHECK(isPrinting() && !isPaused());
}

static void testStopRace(void)  // Stop just before the question "Is it still printing?" would come
{
  boot(); marlin.homed = true;
  for (int after = 291; after <= 300; after++)
  {
    octoAlive = true; startRemotePrint(); simRun(SEC(30)); octoAlive = false; simRun(SEC(after));
    if (boxOpen()) { CHECK(after >= 299); boxNo(); }
    uint32_t t = OS_GetTimeMs();
    pressStop();
    while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
    CHECK(OS_GetTimeMs() - t < SEC(12));
    simRun(SEC(5)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
    boxOk(); octoPrinting = false; infoMenu.cur = 0; simRun(SEC(2));
  }
}

static void testStopPrinterDead(void)  // Marlin does not answer, a box about that opens during the Stop
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60)); marlin.alive = false; simRun(SEC(7));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  marlin.alive = true; simRun(SEC(60));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

// Stop takes long: after 3 s there is a way to stop everything at once, and it works in the middle of the waiting
static void testStopLate(void)
{
  boot(); marlin.homed = true; startRemotePrint(); octoAlive = false; simRun(SEC(20)); marlinLogClear();
  uint32_t t = OS_GetTimeMs(); pressStop(); CHECK(shows("Stopping") && !shows("Emergency stop")); CHECK(!uiNoticeText()[0]); simPicture("stop-late-1"); layoutIs("STOPPED", "first 3 s");
  while (!shows("Emergency stop") && OS_GetTimeMs() - t < 4600) simRun(50);
  CHECK(isPrinting() && canTap("Emergency stop") && shows("Still moving?")); simPicture("stop-late-2"); layoutIs("STOPPED", "after 3 s");
  tapText("Emergency stop"); CHECK(shows("Stop everything now?")); simPicture("stop-late-3"); tapText("Back"); CHECK(canTap("Emergency stop") && !marlin.killed);
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t <= SEC(11)); simRun(SEC(5)); CHECK(!marlin.killed && marlinSaw("M104 S0") && marlinSaw("M140 S0") && marlinSaw("G27 P2") && marlin.pos[0] == 26);  // R1 to R5 as without a tap
  boxOk(); goHome(); octoPrinting = false; octoAlive = true; simRun(SEC(3));

  // the same with the finger on the glass when the button comes: that touch does not count
  startRemotePrint(); octoAlive = false; simRun(SEC(20)); pressStop(); touchDown(240, 272); simRun(SEC(4)); CHECK(canTap("Emergency stop")); touchUp(); simRun(200); CHECK(canTap("Emergency stop"));
  tapText("Emergency stop"); tapText("Stop now"); simRun(SEC(2)); CHECK(marlin.killed && shows("Tell them: ") && uiShows(PAGE_PROBLEM) && !isPrinting()); simPicture("stop-late-halt");
}

static bool asksStill(void) { return shows("Is it still printing?"); }

static void stands(int seconds) { startRemotePrint(); simRun(SEC(5)); octoAlive = false; simRun(SEC(seconds)); CHECK(boxOpen() && asksStill()); }

static void nextPrint(void) { marlinFromHost("M104 S210"); octoPrinting = true; marlinFromHost("M118 P0 A1 action:print_start"); simRun(SEC(20)); CHECK(isPrinting()); }

static void testDeadHostOnce(void)  // the question is about one print and one time that it stands still
{
  boot(); marlin.homed = true; stands(1900); boxNo(); simRun(600); CHECK(!boxOpen() && isPrinting());  // nobody was there for half an hour: still one question

  // it goes on: the question is gone
  simRun(SEC(320)); CHECK(boxOpen() && asksStill()); octoAlive = true; simRun(SEC(60)); CHECK(!boxOpen() && isPrinting());

  // it ends and the next one begins: nobody can end that one with an old question
  octoAlive = false; simRun(SEC(400)); CHECK(boxOpen()); marlinFromHost("M118 P0 A1 action:print_end"); octoPrinting = false; octoAlive = true; simRun(SEC(20)); CHECK(!isPrinting() && !boxOpen());
  goHome(); nextPrint(); CHECK(!boxOpen());

  // OctoPrint starts again without an end: the question of the print before is gone too
  octoAlive = false; simRun(SEC(400)); CHECK(boxOpen() && asksStill()); octoAlive = true; nextPrint(); CHECK(!boxOpen() && isPrinting());

  // and "End print" does it
  octoAlive = false; simRun(SEC(400)); CHECK(boxOpen()); boxYes(); simRun(SEC(20)); CHECK(!isPrinting() && marlin.nozzleTarget == 0);
}

static void testDeadHost(void)
{
  boot(); marlin.homed = true; startRemotePrint();
  simRun(SEC(10 * 60)); CHECK(printPage());  // it prints, no question
  octoAlive = false;
  simRun(SEC(4 * 60)); CHECK(printPage());
  simRun(SEC(90));
  simPicture("dead-host-question");
  boxNo(); CHECK(isPrinting());
  simRun(SEC(5 * 60 + 20)); boxYes(); simRun(SEC(15));
  CHECK(!isPrinting()); boxOk();
}

//
// The quick vibration check at the start of a print from OctoPrint
//

static const char * const checkLines[] = {"M140 S60", "M104 S150", "M190 S60", "M109 S150", "M118 vibration-check quick", "G28", "M420 S1", "M109 S210"};

static void startCheckedPrint(void)
{
  marlin.nozzle = 149; marlin.bed = 59; marlinLogClear(); octoStart(checkLines, COUNT(checkLines));
  for (int i = 0; i < 600 && !octoCheck; i++) simRun(100);
  CHECK(octoCheck == 1 && printPage());
}

static void testCheck(void)  // it runs through
{
  boot(); startCheckedPrint(); simRun(SEC(1)); simPicture("check-begin");
  simRun(SEC(5)); simPicture("check-homing"); simRun(SEC(20)); CHECK(marlinShakes()); simPicture("check-shaking");
  while (octoCheck) simRun(100);
  simRun(SEC(1)); simPicture("check-end");
  marlin.nozzle = 205; simRun(SEC(60)); CHECK(isPrintingFromRemoteHost() && printPage() && marlin.pos[3] > 3 && marlin.aborted == 0 && !marlinSaw("M496") && !strstr(portLog(2), "SHAPE"));
  simPicture("check-over");
}

static void checkStop(int after)  // Stop, this long after the check began
{
  boot(); startCheckedPrint(); simRun(after); uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(!isPrinting() && OS_GetTimeMs() - t < SEC(12));
  simRun(SEC(60)); if (boxOpen()) boxOk();
  CHECK(!octoPrinting && !octoCheck && !marlinShakes() && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !isPrinting());
}
static void testCheckStopHoming(void) { checkStop(SEC(2)); }
static void testCheckStopLate(void)   { checkStop(SEC(15)); }
static void testCheckStop(void)       { checkStop(SEC(22)); CHECK(marlin.aborted == 1 && marlin.shakeEnd == 0); }

static void testCheckPause(void)
{
  boot(); startCheckedPrint(); simRun(SEC(22)); CHECK(marlinShakes());
  pressPause(); simRun(SEC(1)); CHECK(!marlinShakes() && marlin.aborted == 1 && octoPaused && isPaused() && !octoCheck); simPicture("check-paused");
  simRun(SEC(60)); CHECK(isPaused());
  marlin.nozzle = 205; pressPause(); simRun(SEC(60)); CHECK(!isPaused() && octoPrinting && marlin.pos[3] > 3);
}

static void testCheckPiDies(void)  // Stop while the Pi is dead: the shaking ends, the head does not park, and later moves by hand go the right way
{
  boot(); startCheckedPrint(); simRun(SEC(9)); octoAlive = false;
  marlinLogClear(); pressStop(); CHECK(isPrinting()); simRun(SEC(20));
  CHECK(!isPrinting() && !marlinShakes() && marlin.aborted == 1 && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(!marlinSaw("G27") && marlinSaw("M84 X Y") && !marlin.homed && !marlin.turned && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  boxOk(); simRun(SEC(5)); CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
}

static void testCheckLineOnUsb(void)  // a file with the check from the USB stick: the line does nothing
{
  FILE * f = newFile("check.gcode");
  for (unsigned i = 0; i < COUNT(checkLines); i++) fprintf(f, "%s\n", checkLines[i]);
  fprintf(f, "G90\nM82\nG92 E0\n"); for (int i = 0; i < 200; i++) fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i);
  fclose(f);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  CHECK(isPrintingFromTFT() && printPage() && marlinSaw("M118 vibration-check quick") && marlinCount("F1800") > 5);
}

//
// New: what goes out before an own print, and percent and minutes of a print from the Pi
//

static void testStartOwn(void)  // N16
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; marlinFromHost("G91"); marlinFromHost("M83"); simRun(SEC(1)); marlinLogClear();
  startOwnPrint(); simRun(SEC(20));
  static const char * const first[] = {"G90", "M82", "M211 S1", "M85 S0", "G28 X Y", "M140 S60"};
  const char * at = marlinLog();
  for (int i = 0; i < COUNT(first); i++) { const char * p = strstr(at, first[i]); if (!p) { fails++; printf("FAIL %s is missing or too late\n", first[i]); break; } at = p; }
  CHECK(!marlin.relative && !marlin.relativeE);
}

static void testProgress(void)
{
  boot(); marlin.homed = true; startRemotePrint(); octoFeed = 300;
  portRaw(0, "echo: M73 Progress: 37%; Time left: 95m; Change: 0m;\n", 53); simRun(SEC(1));
  CHECK(updatePrintProgress() == 37 && getPrintRemainingTime() > 95 * 60 - 5 && getPrintRemainingTime() <= 95 * 60);
  portRaw(0, "echo: M73 Progress: 38%;\n", 25); simRun(SEC(1)); CHECK(updatePrintProgress() == 38 && printPage());
}

//
// The page of the running print, 5.8
//

static void m73(int percent, int minutes)
{
  char t[80]; sprintf(t, minutes < 0 ? "echo: M73 Progress: %d%%;\n" : "echo: M73 Progress: %d%%; Time left: %dm;\n", percent, minutes);
  portRaw(0, t, strlen(t)); simRun(SEC(1));
}

static int greens(int y0, int y1)  // how much of the picture is in colour between these rows
{
  int n = 0;
  for (int y = y0; y < y1; y++) for (int x = 20; x < 218; x++) { int p = simPixel(x, y), r = p >> 11, g = (p >> 6) & 31, b = p & 31; n += g > 14 && g > r + 3 && g > b + 3; }
  return n;
}

static void testPage(void)
{
  boot(); marlin.homed = true; octoFeed = 300;
  piLive = (PI_LIVE) {.state = PI_PRINTING, .wifi = WIFI_GOOD, .clock = 15 * 60 + 33, .weekday = 3, .job = 0x1234ABCD, .percent = 7, .minutes = -1};
  piFiles[0] = (PI_FILE) {0x1234ABCD, 130, "PLA", "Plant pot"}; piFilesReady = true; piFilesTotal = 1;
  startRemotePrint(); if (!ready(PAGE_WARM)) return;
  toPrint();

  // no M73 and no minutes: the percent of OctoPrint, large. No picture: the neutral model
  CHECK(shows("Plant pot") && shows("7") && shows("% done") && !shows("7 % done") && !shows("min left") && !shows("Ready")); simPicture("print-no-time"); layoutIs("PRINT", "time unknown");
  putPicture("pot-L.pic", 0x1234ABCD, 'L'); simRun(SEC(1));

  // it fills from below
  int before = 0;
  static const struct { int percent, minutes; const char * big, * unit, * ready; } at[] = {
    {2, 25 * 60 + 10, "25:10", "hours left", "Ready tomorrow 16:43"}, {8, 12 * 60 + 35, "12:35", "hours left", "Ready tomorrow 4:08"}, {35, 155, "2:35", "hours left", "Ready at 18:08"},
    {40, 99, "99", "min left", "Ready at 17:12"}, {62, 49, "49", "min left", "Ready at 16:22"}, {99, 1, "1", "min left", "Ready at 15:34"}, {100, 0, "100", "% done", "Nearly ready"}};
  static const char * const drawing[] = {"25:10", "12:35", "2:35", "99 min", "49 min", NULL, "100 percent"};
  for (int i = 0; i < COUNT(at); i++)
  {
    char done[20], name[30]; sprintf(done, at[i].percent == 100 ? "%% done" : "%d %% done", at[i].percent); sprintf(name, "print-%d", at[i].percent);
    m73(at[i].percent, at[i].minutes); if (!shows(at[i].big) || !shows(at[i].unit) || !shows(at[i].ready) || !shows(done) || seenCut()[0]) { fails++; printf("FAIL %s: %s %s\n", name, at[i].ready, seenCut()); }
    if (drawing[i]) layoutIs("PRINT", drawing[i]);
    simPicture(name); int now = greens(56, 226); CHECK(now >= before); before = now;
  }
  CHECK(before > 5000);
  m73(50, 60 * 60); CHECK(shows("60:00") && shows("Ready Sat 3:33") && !seenCut()[0]);
  piLive.weekday = 0; simRun(300); m73(50, 60 * 60 + 1); CHECK(shows("Ready in 3 days"));
  piLive.clock = -1; simRun(300); CHECK(!shows("Ready") && shows("60:0")); piLive.clock = 933;
  m73(62, 49);

  uiSetTheme(1); uiDirtyAll(); simRun(300); simPicture("print-light"); uiSetTheme(0); uiDirtyAll();

  // the link to the Pi is cut: everything stays
  piLive.state = PI_SILENT; piLive.wifi = WIFI_LOST; simRun(SEC(2)); CHECK(shows("Plant pot") && shows("49")); m73(63, 48); CHECK(shows("48")); piLive.wifi = WIFI_GOOD;

  // Pause: until OctoPrint has done it
  octoFeed = 60; simRun(SEC(1)); tapText("Pause"); simRun(300);
  if (!isPaused()) { CHECK(shows("Pausing") && !canTap("Pause") && canTap("Stop")); simPicture("print-pausing"); }
  for (int i = 0; i < 90 && !isPaused(); i++) simRun(SEC(1));
  CHECK(isPaused() && uiShows(PAGE_PAUSED)); octoFeed = 3000; pressPause(); simRun(SEC(5));
  CHECK(!isPaused() && uiShows(PAGE_PRINT) && canTap("Pause"));

  tapText("Adjust"); CHECK(uiShows(PAGE_ADJUST)); goHome();  // HOME gives the place back to the print
  CHECK(uiShows(PAGE_PRINT)); tapText("Stop"); CHECK(shows("Stop this print?") && isPrinting()); simPicture("print-stop"); layoutIs("STOPASK", ""); tapText("Keep printing"); CHECK(uiShows(PAGE_PRINT) && isPrinting());
  tapText("Stop"); simRun(SEC(61)); CHECK(uiShows(PAGE_PRINT) && isPrinting());  // nobody answers
  tapText("Stop"); tapText("Stop it"); simRun(SEC(15)); CHECK(!isPrinting() && uiShows(PAGE_STOPPED));
  goHome(); CHECK(uiShows(PAGE_HOME));
}

static void testPageOwn(void)  // from the stick: name out of the file, picture by its key, and the end
{
  FILE * f = newFile("Phone_stand_PETG_1h35m.gcode");
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\nM73 P20 R9\n");
  for (int i = 0; i < 40; i++) fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i);
  fclose(f);
  boot(); if (!ready(PAGE_HOME)) return;
  uint32_t key = picStickKey(printFile); CHECK(key); putPicture("stand-L.pic", key, 'L');
  marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); CHECK(uiShows(PAGE_WARM)); simPicture("print-own-warm"); toPrint();
  for (int i = 0; i < 60 && !shows("20 % done"); i++) simRun(SEC(1));
  CHECK(shows("20 % done") && shows("min left")); simPicture("print-own");
  char name[31]; CHECK(strlen(printFile) < 60); picName(printFile, name, sizeof name); CHECK(shows(name) && strstr(name, "Phone stand") && !strstr(name, "PETG"));
  uiOpen(PAGE_ADJUST); simRun(300); CHECK(uiShows(PAGE_ADJUST));  // it ends below another page
  for (int i = 0; i < 300 && isPrinting(); i++) simRun(SEC(1));
  simRun(300); CHECK(!isPrinting() && uiShows(PAGE_DONE) && !uiInStack(PAGE_PRINT));
}

//
// The start of a print, 5.6 and 5.7
//

static void say(const char * text) { char t[120]; sprintf(t, "//action:notification %s\n", text); portRaw(0, t, strlen(t)); simRun(300); }
static bool keepsAt; static float keepNozzle, keepBed;
static void keep(int seconds) { for (int i = 0; i < seconds * 10; i++) { if (keepsAt) { marlin.nozzle = keepNozzle; marlin.bed = keepBed; } simRun(100); } }

static void testWarm(void)
{
  writeFile("cold.gcode", 60, -1); boot(); startOwnPrint(); if (!ready(PAGE_WARM)) return;

  CHECK(uiShows(PAGE_WARM) && shows("It is getting warm") && shows("Nozzle") && shows("Step 1 of 2") && canTap("Adjust") && canTap("Stop") && !uiNoticeText()[0]); simPicture("warm-begin");
  simRun(SEC(45)); CHECK(shows("Starts in about") && !shows("getting warm") && !seenCut()[0]); layoutIs("WARM", ""); simPicture("warm");
  say("E1 Heating..."); CHECK(!uiNoticeText()[0]); say("Bed Heating..."); CHECK(!uiNoticeText()[0]);  // the page shows it, nothing covers the title
  say("Hello"); CHECK(!strcmp(uiNoticeText(), "Hello")); simRun(SEC(5));

  tapText("Adjust"); CHECK(uiShows(PAGE_ADJUST)); tapBack(); CHECK(uiShows(PAGE_WARM));
  tapText("Stop"); CHECK(uiShows(PAGE_STOPASK)); tapText("Keep printing"); CHECK(uiShows(PAGE_WARM) && isPrinting());

  // the file measures the bed
  keepsAt = true; keepNozzle = 146; keepBed = 60; uint32_t since = OS_GetTimeMs();
  say("Probing Point 1/100"); CHECK(shows("1 of 100")); say("Probing Point 12/100"); CHECK(shows("12 of 100") && !uiNoticeText()[0]); layoutIs("WARM", "measuring"); simPicture("warm-measuring");
  keep(21); CHECK(shows("Step 3 of 3: warming up"));

  // the short shake test
  say("Vibration check, about 1 minute"); CHECK(shows("Short shake test") && !uiNoticeText()[0]); layoutIs("WARM", "shaking"); simPicture("warm-shaking");
  say("Vibration check: values are good"); CHECK(!shows("Short shake test") && uiNoticeText()[0]);

  // it does not get warmer
  keep(170 - (OS_GetTimeMs() - since) / 1000); CHECK(!shows("longer than usual")); keep(40); CHECK(shows("longer than usual") && shows("if this stays") && canTap("Stop") && !canTap("Adjust") && !seenCut()[0]); simPicture("warm-slow");
  uiSetTheme(1); uiDirtyAll(); simRun(300); simPicture("warm-slow-light"); uiSetTheme(0); uiDirtyAll();
  keepNozzle = 156; keep(20); CHECK(!shows("longer than usual") && canTap("Adjust"));  // it does
  keepNozzle = 209.5f; keepBed = 59.5f; keep(1); keepsAt = false; marlin.nozzle = 210; marlin.bed = 60;
  for (int i = 0; i < 60 && uiShows(PAGE_WARM); i++) simRun(SEC(1));
  CHECK(uiShows(PAGE_FIRST));

  // Stop in the middle of it, and the printer is off
  pressStop(); simRun(SEC(15)); CHECK(!isPrinting() && uiShows(PAGE_STOPPED) && marlin.nozzleTarget == 0);
}

static void layerFile(const char * name, int low, int high)  // low lines of the first layer, high lines at 2 mm. It also changes a value that must not be stored
{
  FILE * f = newFile(name);
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nM204 P777\nG90\nM82\nG92 E0\n");
  for (int i = 0; i < low + high; i++) fprintf(f, "G1 X%d Y%d Z%s E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i < low ? "0.20" : "2.00", i);
  fclose(f);
}

static void toFirst(void) { marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); for (int i = 0; i < 100 && !uiShows(PAGE_FIRST); i++) simRun(200); CHECK(uiShows(PAGE_FIRST)); }
static void toEnd(void) { for (int i = 0; i < 1200 && isPrinting(); i++) simRun(SEC(1)); CHECK(!isPrinting()); simRun(SEC(12)); }
static bool near2(double a, double b) { return fabs(a - b) < 0.001; }

static void testFirstLayer(void)
{
  layerFile("first.gcode", 40, 20); boot();
  double accel = marlinStored("M204", 'P'); int saves = marlin.saves;

  toFirst(); layoutIs("FIRST", ""); CHECK(shows("0.00") && shows("Like the middle?")); simPicture("first");
  marlinLogClear(); tapText("Closer"); tapText("Closer"); tapText("Closer"); tapText("Away"); simRun(SEC(10));
  CHECK(marlinCount("M290 Z-0.05\n") == 3 && marlinCount("M290 Z0.05\n") == 1 && shows("0.10\xC2\xA0mm") && near2(marlinValue("M851", 'Z'), -2.2) && !uiUnsaved && !uiNoticeText()[0]); simPicture("first-closer");
  for (int i = 0; i < 12; i++) tapText("Closer");
  simRun(SEC(1)); CHECK(shows("0.50\xC2\xA0mm") && near2(marlinValue("M851", 'Z'), -2.6) && marlinCount("M290") == 12 && strstr(uiNoticeText(), "Call your helper")); simPicture("first-most");
  simRun(SEC(5)); for (int i = 0; i < 8; i++) tapText("Away");
  tapText("Stop"); CHECK(uiShows(PAGE_STOPASK)); tapText("Keep printing"); CHECK(uiShows(PAGE_FIRST));
  tapText("Good"); CHECK(uiShows(PAGE_PRINT)); simRun(SEC(5)); CHECK(uiShows(PAGE_PRINT));  // once per print
  CHECK(marlin.saves == saves);

  // the end: only this one value is stored, without a question
  marlinLogClear(); toEnd(); CHECK(uiShows(PAGE_DONE) && marlin.saves == saves + 1 && near2(marlinStored("M851", 'Z'), -2.2) && marlinStored("M204", 'P') == accel && !uiUnsaved);
  CHECK(strstr(marlinLog(), "M501") && strstr(marlinLog(), "M500") && strstr(marlinLog(), "M501") < strstr(marlinLog(), "M500"));
  tapText("I took it off"); simRun(SEC(1)); CHECK(uiShows(PAGE_HOME) && !boxOpen());

  // nothing changed: nothing is stored. It goes away by itself above 1 mm
  toFirst(); for (int i = 0; i < 200 && uiShows(PAGE_FIRST); i++) simRun(SEC(1)); CHECK(uiShows(PAGE_PRINT) && isPrinting()); toEnd(); CHECK(marlin.saves == saves + 1); goHome();

  // Stop keeps it too
  toFirst(); tapText("Away"); simRun(SEC(1)); pressStop(); simRun(SEC(30)); CHECK(uiShows(PAGE_STOPPED) && marlin.saves == saves + 2 && near2(marlinStored("M851", 'Z'), -2.15) && !uiUnsaved); goHome();

  // the page after the print is closed at once: HOME asks
  toFirst(); tapText("Away"); tapText("Good"); while (isPrinting()) simRun(20); simRun(40); CHECK(marlin.saves == saves + 2); infoMenu.cur = 0; simRun(SEC(3));
  CHECK(marlin.saves == saves + 2 && uiUnsaved);
}

static void testFirstOther(void)  // something else is not saved: the question stays the person's
{
  layerFile("first2.gcode", 40, 20); boot();
  int saves = marlin.saves; uiUnsaved = true;
  toFirst(); tapText("Closer"); simRun(SEC(1)); CHECK(uiUnsaved); tapText("Good"); toEnd(); CHECK(uiShows(PAGE_DONE) && marlin.saves == saves && uiUnsaved);
  uiUnsaved = false; goHome();

  // later, out of ADJUST2: it stays open above 1 mm and has the same sum
  toFirst(); tapText("Closer"); tapText("Good"); while (marlin.pos[2] < 1.5f) simRun(SEC(1));
  tapText("Adjust"); tapText("More"); tapRow("First layer height"); CHECK(uiShows(PAGE_FIRST) && shows("Changes the height now") && shows("0.05\xC2\xA0mm")); simPicture("first-later"); simRun(SEC(3)); CHECK(uiShows(PAGE_FIRST));
  tapText("Good"); CHECK(uiShows(PAGE_ADJUST2));

  // the printer stops for good: nothing is sent any more
  marlinSetValue("M851", 'Z', -2.1); portRaw(0, "Error:Printer halted. kill() called!\n", 37); simRun(SEC(5)); CHECK(marlin.saves == saves);
}

//
// ADJUST, ADJUST2, STATUS
//

static void toAdjust(void) { startRemotePrint(); octoFeed = 6000; toPrint(); tapText("Adjust"); CHECK(uiShows(PAGE_ADJUST)); simRun(SEC(3)); marlinLogClear(); }
static void tapLine(int line, bool plus) { tapId(10 + 2 * line + plus); }

static void testAdjust(void)
{
  boot(); marlin.homed = true; if (!ready(PAGE_HOME)) return;
  toAdjust(); if (!ready(PAGE_ADJUST)) return;
  layoutIs("ADJUST", ""); simPicture("adjust");

  // one command after the last tap
  marlinFromHost("M106 S255"); marlin.fan = 255; fanSetCurrentSpeed(0, 255); simRun(SEC(1)); CHECK(shows("now 210") && shows("210\xC2\xB0"));
  for (int i = 0; i < 3; i++) touchFast(426, 85);
  CHECK(shows("115") && marlinCount("M220") <= 1); simRun(SEC(1)); CHECK(marlinSaw("M220 S115") && marlinCount("M220") <= 2);
  tapLine(0, false); simRun(SEC(1)); CHECK(marlinSaw("M220 S110") && shows("110"));
  tapLine(1, true); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 215 && marlinSaw(" S215"));
  tapLine(2, false); tapLine(2, false); simRun(SEC(1)); CHECK(shows("80\xC2\xA0%") && marlinSaw("M106 P0 S204")); simPicture("adjust-changed");

  tapText("Normal"); CHECK(!strcmp(uiNoticeText(), "Back to normal")); simRun(SEC(5));
  CHECK(marlinSaw("M220 S100") && marlinSaw("M221 S100") && marlin.nozzleTarget == 210 && marlin.fan == 255 && shows("210\xC2\xB0"));

  // the file sets new values after ours: Normal leaves them
  tapLine(1, true); tapLine(2, false); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 215); marlinFromHost("M104 S205"); simRun(SEC(3)); fanSetCurrentSpeed(0, 51); marlin.fan = 51;
  tapText("Normal"); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 205 && marlin.fan == 51);

  // limits
  for (int i = 0; i < 12; i++) tapLine(1, true);
  simRun(SEC(5)); CHECK(marlin.nozzleTarget == 240); for (int i = 0; i < 30; i++) tapLine(1, false); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 180);
  for (int i = 0; i < 30; i++) tapLine(0, true); simRun(SEC(1)); CHECK(marlinSaw("M220 S200")); for (int i = 0; i < 40; i++) tapLine(0, false); simRun(SEC(1)); CHECK(marlinSaw("M220 S50"));
  tapText("Normal"); simRun(SEC(5)); CHECK(marlin.nozzleTarget == 205);

  // the last tap counts when the page closes at once
  marlinLogClear(); tapLine(0, true); tapBack(); simRun(SEC(1)); CHECK(uiShows(PAGE_PRINT) && marlinSaw("M220 S105"));

  // the rest
  tapText("Adjust"); tapText("More"); CHECK(uiShows(PAGE_ADJUST2)); simPicture("adjust2"); tapRow("Bed heat"); CHECK(shows("It is 60")); simPicture("adjust-bed"); tapText("Type it"); tapText("7"); tapText("5"); tapText("Use it"); tapText("Use it"); simRun(SEC(1)); CHECK(marlin.bedTarget == 75);
  tapRow("Plastic flow"); CHECK(shows("100")); tapText("Type it"); tapText("1"); tapText("1"); tapText("0"); tapText("Use it"); tapText("Use it"); simRun(SEC(1)); CHECK(marlinSaw("M221 S110"));
  tapRow("Hotter when fast"); CHECK(shows("Up to 20")); simPicture("adjust-hotter"); tapText("Up to 10\xC2\xB0"); simRun(SEC(1)); CHECK(marlinSaw("M104 S205 B215 F2") && !strncmp(uiNoticeText(), "Ends when", 9));
  tapRow("Hotter when fast"); tapText("Off"); simRun(SEC(1)); CHECK(strstr(marlinLog(), "M104 S205\n") != NULL);
  marlinFromHost("M104 S235"); simRun(SEC(3)); tapRow("Hotter when fast"); tapText("Up to 20\xC2\xB0"); simRun(SEC(5)); CHECK(marlinSaw("M104 S235 B240 F2"));  // N1

  setPrintLayerNumber(62); setPrintLayerCount(148); simRun(SEC(5)); tapRow("What it does now"); CHECK(uiShows(PAGE_STATUS) && shows("62 of 148") && shows("205") == false && shows("235")); layoutIs("STATUS", ""); simPicture("status");
  setPrintLayerNumber(0); setPrintLayerCount(0); simRun(300); CHECK(shows("-"));
  tapText("Change"); CHECK(uiShows(PAGE_ADJUST)); tapBack(); CHECK(uiShows(PAGE_PRINT));
  tapText("Adjust"); tapText("Stop"); CHECK(uiShows(PAGE_STOPASK)); tapText("Keep printing"); CHECK(uiShows(PAGE_ADJUST));
  tapText("More"); tapRow("For the helper"); boxYes(); CHECK(uiShows(PAGE_HELPER));
  goHome(); pressStop(); simRun(SEC(15)); CHECK(!isPrinting());
}

//
// PART: 5.8
//

static void toPart(void) { goHome(); tapText("Adjust"); tapText("More"); tapRow("Leave out a part"); CHECK(uiShows(PAGE_PART)); simRun(300); }
static void parts(int count, const char * const * names) { for (int i = 0; i < count; i++) { char t[60]; sprintf(t, "M486 S%d", i); marlinFromHost(t); sprintf(t, "M486 A%s", names ? names[i % 3] : "Box"); marlinFromHost(t); simRun(400); } marlinFromHost("M486 S-1"); simRun(SEC(1)); }
static void partNow(int n) { char t[40]; sprintf(t, "Printing Object %d", n); marlin.part = n; say(t); }

static void testParts(void)
{
  static const char * const names[] = {"Plant pot", "Box", "Plant pot"};
  boot(); marlin.homed = true; if (!ready(PAGE_HOME)) return;
  startRemotePrint(); octoFeed = 6000; toPrint(); toPart(); if (!ready(PAGE_PART)) return;

  CHECK(shows("only one part") && canTap("Stop") && !shows("By number")); simPicture("part-none");  // no marks
  parts(1, names); CHECK(shows("only one part"));
  parts(3, names); CHECK(!uiNoticeText()[0] && shows("Between two parts") && shows("Box") && !shows("only one"));
  partNow(1); CHECK(!uiNoticeText()[0] && shows("Is printed now")); layoutIs("PART", "names"); simPicture("part-names");

  // the one it prints now
  marlinLogClear(); tapText("The one it prints now"); CHECK(shows("Leave out Box?") && shows("The others go on.")); simPicture("part-question"); boxNo(); CHECK(marlin.partsOut == 0);
  tapText("The one it prints now"); boxYes(); simRun(SEC(1)); CHECK(marlin.partsOut == 2 && marlinSaw("M486 P1") && shows("Left out") && !canTap("The one it prints now")); simPicture("part-out");
  tapId(12); CHECK(shows("Print it again?")); boxYes(); simRun(SEC(1));  // its own row
  CHECK(marlin.partsOut == 0 && marlinSaw("M486 U1") && !shows("Left out"));

  // the same name twice, on the second page
  simTouch(230, 276); simRun(300); CHECK(shows("Plant pot (2)") && shows("2 of 2")); simPicture("part-second"); tapText("Plant pot (2)"); CHECK(shows("Leave out Plant pot (2)?")); boxYes(); simRun(SEC(1)); CHECK(marlin.partsOut == 4);
  simTouch(52, 276); simRun(300); CHECK(shows("1 of 2")); goHome();

  // more than the screen remembers
  parts(33, names); toPart(); CHECK(uiPartCount() == 32 && !seenCut()[0]); for (int i = 0; i < 15; i++) simTouch(230, 276); CHECK(shows("11 of 11")); goHome();
  marlinFromHost("M118 P0 A1 action:print_end"); octoPrinting = false; simRun(SEC(3)); goHome();

  // an old Marlin tells no names
  startRemotePrint(); toPrint(); toPart(); CHECK(shows("only one part")); marlin.partsOut = 0; partNow(3); layoutIs("PART", "no names"); simPicture("part-no-names");
  CHECK(!canTap("Print it again")); tapText("The one it prints now"); CHECK(shows("Leave out this part?")); partNow(4); CHECK(boxOpen()); boxYes(); simRun(SEC(1)); CHECK(marlin.partsOut == 8);  // the one of the question, not the next one
  CHECK(canTap("Print it again")); tapText("Print it again"); boxYes(); simRun(SEC(1)); CHECK(marlin.partsOut == 0 && !canTap("Print it again"));
  tapText("By number"); CHECK(shows("This part is for your helper")); boxNo(); CHECK(uiShows(PAGE_PART)); tapText("By number"); boxYes(); CHECK(shows("Number of the part")); simPicture("part-number");
  tapText("3"); tapText("2"); CHECK(!canTap("Use it")); tapText("Cancel"); tapText("By number"); if (shows("This part is for your helper")) boxYes(); tapText("5"); tapText("Use it"); CHECK(shows("Leave out part 5?")); boxYes(); simRun(SEC(1)); CHECK(marlin.partsOut == 32);

  // the print ends behind the question
  tapText("The one it prints now"); CHECK(boxOpen()); marlinLogClear(); marlinFromHost("M118 P0 A1 action:print_end"); octoPrinting = false; simRun(SEC(3)); CHECK(!isPrinting() && !marlinSaw("M486"));
}

//
// PAUSED, STOPPED and DONE: 5.9
//

static void testPaused(void)
{
  boot(); marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(20)); if (!ready(PAGE_PRINT)) return;
  tapText("Pause"); CHECK(uiShows(PAGE_PAUSED)); if (!ready(PAGE_PAUSED)) return;
  simRun(SEC(10)); CHECK(shows("Nozzle 2") && shows("bed 60") && shows("The nozzle waits at") && shows("Going on takes") && shows("a moment")); layoutIs("PAUSED", ""); simPicture("paused-page");
  tapText("Stop"); CHECK(uiShows(PAGE_STOPASK)); tapText("Keep printing"); CHECK(uiShows(PAGE_PAUSED) && isPaused());

  // 10 minutes later the nozzle is off. The temperatures are always there
  marlinFromHost("M104 S0"); simRun(SEC(120)); CHECK(shows("off to be safe") && shows("3\xC2\xA0min") && !shows("stays warm") && shows("Nozzle ") && shows("bed ")); layoutIs("PAUSED", "after 10 min"); simPicture("paused-off");
  marlinFromHost("M140 S0"); marlin.bed = 30; marlin.nozzle = 40; simRun(SEC(3)); CHECK(shows("The heaters are off to be") && shows("Nozzle 3") && !seenCut()[0]); simPicture("paused-cold");
  uiSetTheme(1); uiDirtyAll(); simRun(300); simPicture("paused-light"); uiSetTheme(0); uiDirtyAll();

  // it goes on: warm first, only Stop
  marlinLogClear(); tapText("Go on"); simRun(SEC(3)); CHECK(uiShows(PAGE_PAUSED) && !isPaused() && !canTap("Go on") && canTap("Stop") && shows("It gets warm again") && !marlinSaw("G1 ")); simRun(SEC(5)); layoutIs("PAUSED", "going on"); simPicture("paused-going-on");
  for (int i = 0; i < 600 && uiShows(PAGE_PAUSED); i++) simRun(SEC(1));
  CHECK(uiShows(PAGE_PRINT) && marlinSaw("M109 S210") && marlin.nozzle > 208 && canTap("Pause"));

  // Stop while it goes on
  pressPause(); simRun(SEC(5)); marlinFromHost("M104 S0"); simRun(SEC(60)); tapText("Go on"); simRun(SEC(2)); pressStop(); simRun(SEC(10)); CHECK(!isPrinting() && uiShows(PAGE_STOPPED) && marlin.nozzleTarget == 0); goHome();

  // a pause in the warm-up: the head stays
  marlin.nozzle = 100; startOwnPrint(); CHECK(uiShows(PAGE_WARM)); pressPause(); simRun(SEC(2)); CHECK(uiShows(PAGE_PAUSED) && shows("The head stays where")); simPicture("paused-warm-up");
  tapText("Go on"); simRun(SEC(2)); CHECK(!isPaused()); pressStop(); simRun(SEC(20)); goHome();

  // OctoPrint: Go on until it says so
  marlin.homed = true; startRemotePrint(); toPrint(); pressPause(); for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1)); CHECK(uiShows(PAGE_PAUSED));
  octoAlive = false; tapText("Go on"); simRun(SEC(2)); CHECK(isPaused() && shows("It gets warm again") && !canTap("Go on")); simRun(SEC(301)); CHECK(canTap("Go on") || boxOpen());  // it did not listen: once more
  octoAlive = true; if (boxOpen()) boxNo(); tapText("Go on"); simRun(SEC(3)); CHECK(!isPaused() && uiShows(PAGE_PRINT));

  // Filament, and back
  pressPause(); for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1));
  tapText("Filament"); CHECK(uiShows(PAGE_FILMOVE)); simPicture("paused-filament"); if (!ready(PAGE_FILMOVE)) return;
  tapText("Stop"); for (int i = 0; i < 60 && !uiShows(PAGE_PAUSED); i++) { if (boxOpen()) boxYes(); simRun(SEC(1)); }
  CHECK(uiShows(PAGE_PAUSED) && isPaused() && canTap("Go on"));
}

static void coolIs(float nozzle, float bed, bool hotText, bool take, const char * name)
{
  marlin.nozzle = nozzle; marlin.bed = bed; marlin.nozzleTarget = marlin.bedTarget = 0;
  for (int i = 0; i < 30; i++) { marlin.nozzle = nozzle; marlin.bed = bed; simRun(100); }
  if (shows("Do not touch the nozzle") != hotText || (shows("Take it off now") || shows("Clear the bed")) != take || (shows("safe to touch") && (nozzle >= 50 || bed > 35)) || seenCut()[0]) { fails++; printf("FAIL %s: nozzle %.0f, bed %.0f\n", name, nozzle, bed); }
  simPicture(name);
}

static void testCool(void)  // N1: warm, cold, and a report that is old
{
  writeFile("short.gcode", 6, -1); boot(); if (!ready(PAGE_DONE)) return;
  marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toEnd(); CHECK(uiShows(PAGE_DONE));
  infoPrintSummary.time = 2 * 3600 + 14 * 60; simRun(SEC(1));
  coolIs(168, 52, true, false, "done-warm"); layoutIs("DONE", "warm");
  coolIs(51, 40, true, false, "done-51"); coolIs(50, 39, true, false, "done-50"); coolIs(49, 39, false, false, "done-49"); coolIs(49, 36, false, false, "done-36"); coolIs(49, 35, false, true, "done-35"); coolIs(60, 34, true, true, "done-nozzle-hot");
  coolIs(30, 30, false, true, "done-cool"); layoutIs("DONE", "cool"); CHECK(shows("safe to touch") && shows("It took 2 h 14 min"));
  goHome();

  printFile = "U:test.gcode"; marlin.nozzle = 209; marlin.bed = 59; startOwnPrint(); toPrint(); simRun(SEC(1)); pressStop(); simRun(SEC(20)); CHECK(uiShows(PAGE_STOPPED)); coolIs(168, 52, true, false, "stopped-warm"); layoutIs("STOPPED", "cooling");
  coolIs(30, 30, false, true, "stopped-cool"); uiSetTheme(1); uiDirtyAll(); simRun(300); simPicture("stopped-light"); uiSetTheme(0);
  marlinLogClear(); tapText("The bed is empty now"); simRun(SEC(1)); CHECK(uiShows(PAGE_HOME) && !marlinSaw("G1") && !marlinSaw("G28"));

  // stopped before it knew where it is: the head was not moved away
  startOwnPrint(); CHECK(uiShows(PAGE_WARM)); pressStop(); simRun(SEC(10)); CHECK(uiShows(PAGE_STOPPED) && shows("The head has not moved")); simPicture("stopped-stays");

  // no new report: an old number may not look cool
  marlin.nozzle = marlin.bed = 30; simRun(SEC(3)); marlin.deaf = true; marlin.mute = true; simRun(SEC(20)); if (boxOpen()) boxOk();
  CHECK(uiShows(PAGE_STOPPED) && shows("It may still be hot") && !shows("Clear the bed") && !shows("safe")); simPicture("stopped-silent");
}

static void testNames(void)
{
  static const char * const n[][2] = {{"U:a/Plant_pot_PLA_2h10m.gcode", "Plant pot"}, {"U:Plant_pot.gcode", "Plant pot"}, {"U:box_3_PLA.g", "box 3 PLA"}, {"U:x_ABS_12m30s.gco", "x"}, {"U:_PLA_5m.gcode", " PLA 5m"},
    {"U:Halter_5m.gcode", "Halter 5m"}, {".gcode", ".gcode"}, {"U:A_very_long_name_that_nobody_will_ever_want_to_read_PLA_1d2h5m.gcode", "A very long name that nobody w"}, {"U:123456789012345678901234567890\xC3\xA4.gcode", "123456789012345678901234567890"}, {"U:12345678901234567890123456789\xC3\xA4.gcode", "12345678901234567890123456789"}, {"U:pla_test_v2_2h.gcode", "pla test v2 2h"}, {"", "Print"}};
  for (int i = 0; i < COUNT(n); i++) { char t[31]; picName(n[i][0], t, sizeof t); if (strcmp(t, n[i][1])) { fails++; printf("FAIL %s: \"%s\"\n", n[i][0], t); } }
}

// The screen has started again in the middle of a print of OctoPrint: nobody tells it "print_start" any more
static uint32_t lateBoot(bool paused)  // how long it knows of nothing
{
  uint32_t t = 0;
  pi = (SIM_PI){.alive = true, .state = "CONNECTED", .joinResult = "OK", .joinTime = 6000, .apCount = 3}; disk.on = true; disk.count = 1; disk.file[0] = (SIM_FILE) {0x11AA22BB, 130, "PLA", "Plant pot", "pot"}; disk.job = 0x11AA22BB; disk.percent = 40; disk.minutes = 55;
  marlin.homed = true; marlin.nozzle = marlin.nozzleTarget = 210; marlin.bed = marlin.bedTarget = 60; marlin.pos[2] = 12; octoPrinting = true; octoPaused = paused; octoFeed = 1500;
  for (; t < SEC(30) && !isPrinting(); t += 100) simRun(100);
  printf("  it knows of the print after %.1f s\n", t / 1000.);
  CHECK(isPrintingFromRemoteHost() && t < SEC(12)); simRun(SEC(1)); CHECK(printPage());
  return t;
}

static void testLateScreen(void)
{
  static const uint8_t no[] = {PAGE_WARMUP, PAGE_FILPICK, PAGE_MOVE, PAGE_HEIGHT, PAGE_HEAT, PAGE_PUSH, PAGE_OFF, PAGE_SAVE, PAGE_READY};
  lateBoot(false); simRun(SEC(4));  // until it has asked the printer who it is: before that a page opens and closes only with the next answer
  for (int i = 0; i < COUNT(no); i++) { openPage(no[i]); if (boxOpen()) { fails++; printf("FAIL %s asks something\n", pageName(no[i])); boxNo(); } if (uiInStack(no[i])) { fails++; printf("FAIL %s opens during the print\n", pageName(no[i])); } direct(uiGoHome); }
  CHECK(!uiPrinterInUse() && octoOnline && octoPrinting && !strstr(portLog(2), "BUSY") && !marlinSaw("G28") && !marlinSaw("M104 S") && !marlinSaw("M84"));
  toPrint(); simRun(SEC(8)); CHECK(shows("Plant pot") && shows("40 % done") && !seenCut()[0]); simPicture("print-late");
  pressPause(); for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1)); CHECK(uiShows(PAGE_PAUSED) && octoPaused); tapText("Go on"); simRun(SEC(5)); CHECK(!octoPaused && uiShows(PAGE_PRINT));

  // after Stop the Pi may still say PRINTING for a while: the print does not come back
  pressStop(); disk.state = "PRINTING"; simRun(SEC(12)); disk.state = NULL; disk.job = 0; CHECK(!isPrinting() && !octoPrinting && uiShows(PAGE_STOPPED)); simRun(SEC(60)); CHECK(!isPrinting()); goHome();

  // the line "print_start" gets lost: it notices a little later. Not with a printer that says nothing
  marlinFromHost("M82"); octoPrinting = true; marlin.nozzleTarget = 210; simRun(SEC(10)); CHECK(!isPrinting()); simRun(SEC(30)); CHECK(isPrintingFromRemoteHost() && printPage());
  pressStop(); simRun(SEC(20)); while (boxOpen()) boxOk(); goHome(); simRun(SEC(10)); CHECK(!isPrinting());
  marlin.mute = marlin.deaf = true; simRun(SEC(20)); octoPrinting = true; simRun(SEC(40)); CHECK(!isPrinting());
}

static void remoteCold(void) { static const char * const end[] = {"M104 S0", "M140 S0", "M107"}; for (int i = 0; i < 3; i++) marlinFromHost(end[i]); octoPrinting = false; }

static void testLateEnd(void)  // OctoPrint has ended its print, and the screen has not heard it: LIVE tells it. Nothing is sent to the printer
{
  // the screen starts while the last print has just ended: LIVE is some seconds old
  disk.state = "PRINTING"; lateBoot(false); remoteCold(); simRun(SEC(1)); disk.state = "READY"; marlinLogClear();
  simRun(SEC(15)); CHECK(isPrinting()); simRun(SEC(20)); CHECK(!isPrinting() && uiShows(PAGE_STOPPED) && !boxOpen() && !marlinSaw("M118 P0") && !marlinSaw("M104") && !marlinSaw("G")); goHome();
  disk.state = NULL; simRun(SEC(60)); CHECK(!isPrinting());

  // "print_end" gets lost
  startRemotePrint(); disk.percent = 98; simRun(SEC(20)); remoteCold(); simRun(SEC(50)); CHECK(!isPrinting() && uiShows(PAGE_DONE)); goHome();

  // an old LIVE at the beginning, a long warm-up and a pause end nothing
  disk.state = "READY"; startRemotePrint(); simRun(SEC(10)); disk.state = NULL; simRun(SEC(60)); CHECK(isPrinting());
  pressPause(); for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1)); simRun(SEC(120)); CHECK(isPaused() && isPrinting()); tapText("Go on"); simRun(SEC(5));

  // OctoPrint dies in the middle and runs again without its print. The heaters are on: not silently, the question switches them off
  octoDies(); simRun(SEC(20)); octoAlive = true; simRun(SEC(120)); CHECK(isPrinting() && marlin.nozzleTarget == 210); for (int i = 0; i < 400 && !boxOpen(); i++) simRun(SEC(1)); CHECK(shows("Is it still printing?")); boxYes(); simRun(SEC(60)); CHECK(!isPrinting() && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testLatePaused(void)
{
  lateBoot(true); CHECK(isPaused() && uiShows(PAGE_PAUSED)); simPicture("paused-late");
  tapText("Go on"); simRun(SEC(6)); CHECK(!octoPaused && !isPaused() && isPrinting());
}

const TEST tests[] = {
  {"page", testPage}, {"page-own", testPageOwn}, {"names", testNames},
  {"stop-dead-host", testStopDead}, {"stop-dead-heating", testStopDeadHeating}, {"stop-host", testStopAlive}, {"stop-slow", testStopSlow},
  {"stop-own", testStopOwn}, {"pause", testPause}, {"pause-in-file", testPauseFile}, {"pause-warm-up", testPauseWarmUp},
  {"pause-purge-line", testPausePurge}, {"busy-file-pause", testRefuseFilePause}, {"busy-warm-up", testRefuseWarmUp},
  {"marlin-pause", testMarlinPause}, {"marlin-pause-stop", testMarlinPauseStop}, {"start-twice", testStartTwice}, {"stop-race", testStopRace},
  {"stop-printer-dead", testStopPrinterDead}, {"busy-paused", testRefusePaused}, {"busy", testBusy}, {"dead-host-question", testDeadHost}, {"dead-host-once", testDeadHostOnce}, {"stop-late", testStopLate},
  {"check", testCheck}, {"check-stop-homing", testCheckStopHoming}, {"check-stop-late", testCheckStopLate}, {"check-stop", testCheckStop},
  {"check-pause", testCheckPause}, {"check-pi-dies", testCheckPiDies}, {"check-line-on-usb", testCheckLineOnUsb}, {"start-own", testStartOwn},
  {"progress", testProgress}, {"warm", testWarm}, {"first-layer", testFirstLayer}, {"first-other", testFirstOther}, {"adjust", testAdjust}, {"parts", testParts}, {"paused-page", testPaused}, {"cool", testCool}, {"late-screen", testLateScreen}, {"late-end", testLateEnd}, {"late-paused", testLatePaused}, {0}
};
