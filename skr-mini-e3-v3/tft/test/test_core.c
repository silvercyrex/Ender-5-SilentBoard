// The frame: start, pages, questions, ports, settings file. Package P0
#include "tools.h"

//
// Every page opens
//

static const struct { char rule; uint8_t level; } rules[PAGE_COUNT] = {
  #define X(name, title, level, rule, pack) [PAGE_##name] = {rule, level},
    #include "ui_pagelist.inc"
  #undef X
};

static void openAndShow(uint8_t page)
{
  char name[40];

  if (page == PAGE_PROBLEM) uiShowProblem(9, ""); else openPage(page);
  simRun(300);
  if (!pageOpen(page)) { fails++; printf("FAIL %s does not open\n", pageName(page)); return; }
  sprintf(name, "page-%s", pageName(page)); simPicture(name);
  CHECK(seenAll(NULL) > 0);
}

static void refused(uint8_t page)
{
  void (* before)(void) = infoMenu.menu[infoMenu.cur];

  openPage(page); simRun(300);
  if (uiShows(page)) { fails++; printf("FAIL %s must not open now\n", pageName(page)); }
  CHECK(infoMenu.menu[infoMenu.cur] == before);
}

static void testPages(void)
{
  boot(); marlin.homed = true;
  simPicture("home");

  for (int p = 0; p < PAGE_COUNT; p++)
  {
    if (p == PAGE_HOME || p == PAGE_CONNECT) continue;  // CONNECT closes by itself when the printer answers, see "connect"
    if (rules[p].rule != 'o') openAndShow(p);
    else refused(p);
    goHome();
  }

  startRemotePrint(); octoFeed = 300; CHECK(uiShows(PAGE_WARM));
  for (int p = 0; p < PAGE_COUNT; p++)
  {
    if (p == PAGE_HOME || p == PAGE_CONNECT || p == PAGE_WARM || p == PAGE_PAUSED) continue;  // the last two are only open at their time
    if (rules[p].rule == 'y' || rules[p].rule == 'o') openAndShow(p);
    else refused(p);
    direct(uiGoHome); CHECK(printPage() && infoMenu.cur == 1);
  }

  marlinFromHost("M118 P1 A1 action:pause"); for (int i = 0; i < 120 && !isPaused(); i++) simRun(SEC(1));  // behind its slow moves
  CHECK(isPaused()); openAndShow(PAGE_PAUSED); direct(uiGoHome);
  for (int p = 0; p < PAGE_COUNT; p++) if (rules[p].rule == 'p') { openAndShow(p); direct(uiGoHome); }
}

static void testGates(void)  // the question before every page of the helper, R28 to R30
{
  boot();
  for (int p = 0; p < PAGE_COUNT; p++)
  {
    if (rules[p].level == 0 && p != PAGE_HELPER) continue;
    goHome();                                             // the answer does not count any more
    openPage(PAGE_MORE); CHECK(uiShows(PAGE_MORE));
    simRun(200);
    uint8_t depth = infoMenu.cur;
    // without an answer it does not open
    uiOpen(p); simRun(300);
    CHECK(boxOpen() && shows("This part is for your helper") && shows("Wrong values can damage the printer."));
    if (p == PAGE_HELPER) simPicture("helper-question");
    boxNo(); CHECK(uiShows(PAGE_MORE) && infoMenu.cur == depth);
    uiOpen(p); simRun(300); boxYes(); CHECK(uiShows(p));
    CLOSE_MENU(); uiOpen(p); simRun(300);
    CHECK(uiShows(p) || boxOpen());                       // MORE was on top for a moment: then it asks again
  }
}

//
// Start
//

static void testConnect(void)  // the screen restarts while OctoPrint prints: it may only ask, N14
{
  marlin.homed = true; marlin.nozzle = marlin.nozzleTarget = 210; marlin.bed = marlin.bedTarget = 60; octoPrinting = true;
  simRun(200); CHECK(uiShows(PAGE_CONNECT)); simPicture("connect");
  boot(); simRun(SEC(20));
  for (const char * p = marlinLog(); *p; p = strchr(p, '\n') + 1)
  {
    static const char * const questions[] = {"M115", "M105", "M155", "M154", "M114", "M220", "M221", "M503", "M420", "M106", "M710", "M27"};
    char cmd[40] = ""; int i = 0; sscanf(p, "%*u %*f %30s", cmd);
    while (i < COUNT(questions) && strcmp(cmd, questions[i])) i++;
    if (i == COUNT(questions)) { fails++; printf("FAIL after the start: %s\n", cmd); }
  }
  CHECK(marlinSaw("M115") && !marlinSaw("M106 S") && !marlinSaw("M420 S") && !marlinSaw("M220 S") && !marlinSaw("M221 S"));
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && octoPrinting);
}

static void testNoPrinter(void)
{
  marlin.alive = false; simRun(SEC(30)); CHECK(uiShows(PAGE_CONNECT) && !infoHost.connected);
  CHECK(shows("The printer does not answer")); simPicture("connect-late");
  tapText("For the helper"); CHECK(shows("Terminal")); simPicture("connect-helper"); tapBack(); CHECK(uiShows(PAGE_CONNECT));
  tapText("Try again"); CHECK(shows("Talking to the printer"));
  marlin.alive = true; simRun(SEC(8)); CHECK(infoHost.connected && uiShows(PAGE_HOME));
}

static uint8_t binBefore[4096];

static void testAssets(void)  // a new screen: everything comes from the card
{
  simAssets = false;
  // the fiber of the firmware has not started yet
  boot(); CHECK(uiAssets == UI_ASSETS_OK && getFlashSignStatus(config_sign));
  simPicture("home-installed");

  // the file is not copied again
  memcpy(binBefore, simFlash, sizeof binBefore); CHECK(!uiStoreInstall("SD:") && !memcmp(binBefore, simFlash, sizeof binBefore));

  // damaged: the font in the program, no picture is drawn from bad data
  simFlash[UI_BIN_ADDR + 300001] ^= 0x10; CHECK(uiStoreCheck() == UI_ASSETS_MISSING);
  infoMenu.cur = 0; openPage(PAGE_ASSETS); simRun(300); CHECK(uiShows(PAGE_ASSETS)); simPicture("without-assets");
  CHECK(uiStoreInstall("SD:") && uiAssets == UI_ASSETS_OK);

  // another version is refused, and a good one stays
  simFlash[16] ^= 1; CHECK(uiStoreCheck() == UI_ASSETS_MISSING);
}

static void testNewScreen(void)  // no card and nothing in the chip: our values, no halt
{
  simAssets = simCard = simStick = false;
  simRun(SEC(8)); CHECK(infoHost.connected && uiShows(PAGE_ASSETS));  // it tells what is missing, and "Continue" goes on
  CLOSE_MENU(); simRun(300); CHECK(uiShows(PAGE_HOME));
  CHECK(uiAssets != UI_ASSETS_OK && getFlashSignStatus(config_sign));
  simPicture("new-screen");
}

//
// config.ini and the values inside the program
//

static SETTINGS fromFile;
static STRINGS_STORE stringsFile, strings2;
static PREHEAT_STORE preheatFile, preheat2;
static CUSTOM_GCODES customFile, custom2;
static PRINT_GCODES codesFile, codes2;

static void readStores(STRINGS_STORE * s, PREHEAT_STORE * p, CUSTOM_GCODES * c, PRINT_GCODES * g)
{
  W25Qxx_ReadBuffer((uint8_t *) s, STRINGS_STORE_ADDR, sizeof *s); W25Qxx_ReadBuffer((uint8_t *) p, PREHEAT_STORE_ADDR, sizeof *p);
  W25Qxx_ReadBuffer((uint8_t *) c, CUSTOM_GCODE_ADDR, sizeof *c); W25Qxx_ReadBuffer((uint8_t *) g, PRINT_GCODES_ADDR, sizeof *g);
}

static void testDefaults(void)  // Configuration.h has the values of config.ini
{
  boot();
  fromFile = infoSettings; readStores(&stringsFile, &preheatFile, &customFile, &codesFile);

  initSettings(); infoSettings.mode = MODE_SERIAL_TSC; readStores(&strings2, &preheat2, &custom2, &codes2);

  #define SAME(field) do { if (memcmp(&fromFile.field, &infoSettings.field, sizeof infoSettings.field)) { fails++; printf("FAIL %s: config.ini and Configuration.h differ\n", #field); } } while (0)
  SAME(serial_port); SAME(general_settings); SAME(tx_slots); SAME(tx_delay); SAME(rotated_ui); SAME(ack_notification); SAME(files_sort_by); SAME(filename_extension); SAME(terminal_ack);
  SAME(notification_m117); SAME(prog_source); SAME(hotend_count); SAME(bed_en); SAME(chamber_en); SAME(ext_count); SAME(fan_count); SAME(ctrl_fan_en); SAME(max_temp); SAME(min_ext_temp); SAME(fan_max);
  SAME(machine_size_min); SAME(machine_size_max); SAME(xy_speed); SAME(z_speed); SAME(ext_speed); SAME(auto_load_leveling); SAME(onboard_sd); SAME(m27_refresh_time); SAME(m27_active); SAME(long_filename);
  SAME(pause_retract_len); SAME(resume_purge_len); SAME(pause_pos); SAME(pause_z_raise); SAME(pause_feedrate); SAME(level_edge); SAME(level_z_pos); SAME(level_z_raise); SAME(level_feedrate);
  SAME(sounds); SAME(lcd_brightness); SAME(lcd_idle_brightness); SAME(lcd_idle_time); SAME(lcd_lock_on_idle); SAME(knob_led_color); SAME(knob_led_idle); SAME(send_gcodes); SAME(runout); SAME(auto_shutdown);
  if (memcmp(&fromFile, &infoSettings, sizeof infoSettings)) printf("note: another field of SETTINGS differs, it is not used any more\n");

  for (int i = 0; i < PREHEAT_COUNT; i++) CHECK(!strcmp(preheatFile.preheat_name[i], preheat2.preheat_name[i]) && preheatFile.preheat_hotend[i] == preheat2.preheat_hotend[i] && preheatFile.preheat_bed[i] == preheat2.preheat_bed[i]);
  CHECK(customFile.count == custom2.count && customFile.count == 4);
  for (int i = 0; i < customFile.count; i++) CHECK(!strcmp(customFile.name[i], custom2.name[i]) && !strcmp(customFile.gcode[i], custom2.gcode[i]));
  CHECK(!strcmp(codesFile.start_gcode, codes2.start_gcode) && !strcmp(codesFile.end_gcode, codes2.end_gcode) && !strcmp(codesFile.cancel_gcode, codes2.cancel_gcode));
}

static void checkScript(const char * s)
{
  for (const char * p = s; (p = strchr(p, 'G')); p++)
    if (p[1] == '0' || p[1] == '1')
      for (const char * x = p; *x && *x != '\n'; x++) if (*x == 'X') CHECK(atof(x + 1) >= 16 && atof(x + 1) <= 240);
}

static void testConfig(void)
{
  boot();
  CHECK(!boxOpen());  // no line of config.ini is wrong
  CHECK(infoSettings.serial_port[PORT_1] == 6 && infoSettings.serial_port[PORT_2] == 0 && infoSettings.serial_port[PORT_3] == 6 && infoSettings.serial_port[PORT_4] == 0);
  CHECK(infoSettings.mode == MODE_SERIAL_TSC);
  CHECK(infoSettings.machine_size_min[X_AXIS] == 16 && infoSettings.machine_size_max[X_AXIS] == 240);
  CHECK(infoSettings.machine_size_min[Y_AXIS] == 0 && infoSettings.machine_size_max[Y_AXIS] == 230);
  CHECK(infoSettings.machine_size_min[Z_AXIS] == 0 && infoSettings.machine_size_max[Z_AXIS] == 300);
  for (int i = 0; i < MAX_HOTEND_COUNT; i++) CHECK(infoSettings.max_temp[i] <= 240);
  CHECK(infoSettings.onboard_sd == DISABLED && infoMachineSettings.onboardSD != ENABLED);
  CHECK(infoSettings.pause_pos[X_AXIS] >= 26 && infoSettings.pause_pos[X_AXIS] <= 240 && infoSettings.pause_pos[Y_AXIS] <= 230);
  CHECK(GET_BIT(infoSettings.general_settings, INDEX_EMULATED_M600) == 0 && GET_BIT(infoSettings.general_settings, INDEX_EMULATED_M109_M190) == 0);
  PREHEAT_STORE ph; W25Qxx_ReadBuffer((uint8_t *) &ph, PREHEAT_STORE_ADDR, sizeof ph);
  CHECK(!strcmp(ph.preheat_name[0], "PLA") && !strcmp(ph.preheat_name[1], "PETG") && !strcmp(ph.preheat_name[2], "TPU"));
  for (int i = 0; i < PREHEAT_COUNT; i++) CHECK(ph.preheat_hotend[i] <= 240 && ph.preheat_bed[i] <= 115);
  PRINT_GCODES pg; W25Qxx_ReadBuffer((uint8_t *) &pg, PRINT_GCODES_ADDR, sizeof pg);
  checkScript(pg.start_gcode); checkScript(pg.end_gcode); checkScript(pg.cancel_gcode);
  CHECK(strstr(pg.cancel_gcode, "M104 S0") && strstr(pg.cancel_gcode, "M140 S0") && strstr(pg.cancel_gcode, "G27 P2"));
  CHECK(infoSettings.send_gcodes == (1 << SEND_GCODES_CANCEL_PRINT | 1 << SEND_GCODES_START_PRINT) && !strcmp(pg.start_gcode, "G28 X Y\n"));

  // the same file is not read again, so values changed on the screen stay
  uint32_t sum = uiPrefs.configSum; CHECK(sum != 0);
  infoSettings.lcd_brightness = 3; uiStart(); CHECK(infoSettings.lcd_brightness == 3 && uiPrefs.configSum == sum);
}

//
// Questions and messages
//

static char order[20];
static void left1(void)  { strcat(order, "L"); }
static void right1(void) { strcat(order, "R"); }
static UI_ANSWER answered;
static void askNow(void) { answered = uiAsk(&(UI_ASK) {"Delete Plant pot?", "It cannot be brought back.", "Delete", NULL, "Keep it", UI_REDBUTTON, I_NONE}); }
static void askThree(void) { answered = uiAsk(&(UI_ASK) {"Is the bed empty?", "The sensor taps 100 places. About 12 minutes. The bed is heated for PLA, 60\xC2\xB0.", "Not yet", "Other", "Measure", UI_PANEL, I_WARN_38}); }

static int belowTaps, belowWrong;
static void belowPaint(void) { uiButton(1, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, "Below"); }
static void belowTap(uint8_t id, UI_EVENT event) { belowTaps++; belowWrong += uiBoxShows(); }
static void belowPage(void) { static const UI_PAGE p = {belowPaint, belowTap, NULL}; uiOver(&p); }

static void testFingerGone(void)  // a message comes in the round in which the finger goes up: the button of the page below it is not pressed
{
  boot(); direct(belowPage); tapText("Below"); CHECK(belowTaps == 1 && belowWrong == 0);
  for (int i = 0; i < 120; i++) { simPress(240, 272, 200, i); uiTell(I_NONE, "First", ""); simRun(400); CHECK(boxOpen()); boxOk(); simRun(100); }  // i ms after the finger has gone
  CHECK(belowTaps > 1 && belowTaps < 121 && belowWrong == 0);
  goHome();

  uiMessage(UI_FROM_SCREEN, "Kept"); openPage(PAGE_MESSAGES); CHECK(canTap("Delete all"));
  touchDown(106, 272); uiTell(I_NONE, "First", ""); touchUp(); CHECK(boxOpen() && shows("First") && hasNotification());

  // one message behind another: the finger that closes the first one does not press the second
  uiTell(I_NONE, "Second", ""); boxOk(); simRun(200); CHECK(boxOpen() && shows("Second")); boxOk(); CHECK(!boxOpen() && shows("Kept"));
  for (int i = 0; i < 3; i++) uiTell(I_NONE, "The same", "again");
  simRun(200); boxOk(); CHECK(!boxOpen());
}

static void testDialogs(void)
{
  boot();
  // the waiting question
  direct(askNow); CHECK(boxOpen()); simPicture("ask"); boxYes(); CHECK(answered == UI_ASK_LEFT && uiShows(PAGE_HOME));
  direct(askNow); boxNo(); CHECK(answered == UI_ASK_RIGHT);
  direct(askThree); simPicture("ask-three"); tapText("Other"); CHECK(answered == UI_ASK_MIDDLE);

  // the queue: one after the other, nothing replaces an open one
  UI_ASK q = {"First?", "Text", "Yes", NULL, "No", UI_PANEL, I_NONE};
  uiAskLater(&q, left1, right1); q.question = "Second?"; uiAskLater(&q, left1, right1); uiTell(I_WARN_38, "Third", "Only OK");
  simRun(500); CHECK(shows("First?")); boxYes(); CHECK(shows("Second?")); boxNo(); CHECK(shows("Third")); simPicture("tell"); boxOk(); CHECK(!boxOpen() && !strcmp(order, "LR"));

  // a message comes while a question waits: it stays until the question is answered
  direct(askNow); uiTell(I_NONE, "Later", "x"); simRun(SEC(2)); CHECK(shows("Delete Plant pot?")); boxNo(); CHECK(answered == UI_ASK_RIGHT); simRun(300); CHECK(shows("Later")); boxOk();

  // six at once: four places, the newest one is there
  for (int i = 0; i < 6; i++) { char t[20]; sprintf(t, "Number %d", i); uiTell(I_NONE, t, "x"); }
  simRun(300); int n = 0; while (boxOpen() && n < 10) { n++; if (n == 4) CHECK(shows("Number 5")); boxOk(); simRun(200); } CHECK(n == 4);

  // BTT's own names
  popupReminder(DIALOG_TYPE_ALERT, "Hello", "Two\nlines"); simRun(300); CHECK(shows("Two lines")); boxOk();
  addNotification(DIALOG_TYPE_INFO, "Title", "Kept", false); CHECK(uiUnread() > 0); openPage(PAGE_MESSAGES); CHECK(shows("Kept")); tapText("OK"); CHECK(uiUnread() == 0);
  addToast(DIALOG_TYPE_ERROR, "A short notice"); simPicture("notice"); simRun(SEC(5));

  // a print starts while questions are open: they close, and it is not in the way of the next one
  direct(askNow); startRemotePrint(); CHECK(answered == UI_ASK_CLOSED && printPage());
  uiAskLater(&q, left1, right1); simRun(300); CHECK(boxOpen()); direct(uiGoHome); CHECK(printPage() && !boxOpen());
  uiTell(I_NONE, "Again", "x"); simRun(300); CHECK(shows("Again")); boxOk(); CHECK(printPage());
}

//
// Ports
//

static void testPorts(void)
{
  boot();
  marlinLogClear(); usbLogClear();
  static const char * const bad[] = {"M104 S240\n", "G28\n", "M112\n", "M524\n", "@W M104 S240*00\n", "N1 G28*18\n", "//action:cancel\n", "ok\n", "M118 P0 A1 action:print_start\n"};
  for (unsigned i = 0; i < COUNT(bad); i++) { piRaw(bad[i], strlen(bad[i])); simRun(100); }
  char junk[3000];
  srand(3);
  for (int k = 0; k < 40; k++) { for (int i = 0; i < 400; i++) junk[i] = rand(); piRaw(junk, 400); simRun(50); }
  simRun(SEC(2));
  CHECK(!marlin.killed && !marlinSaw("S240") && !marlinSaw("G28") && !marlinSaw("M524"));
  for (const char * p = marlinLog(); *p; p = strchr(p, '\n') + 1)  // only the screen's own questions
  {
    char cmd[40] = ""; sscanf(p, "%*u %*f %30s", cmd);
    CHECK(!strcmp(cmd, "M105") || !strcmp(cmd, "M154") || !strcmp(cmd, "M155") || !strcmp(cmd, "M220") || !strcmp(cmd, "M221") || !strcmp(cmd, "M114") || !strcmp(cmd, "M108") == 1);
  }

  // over-long lines on the Wi-Fi port, then it still works
  memset(junk, 'A', sizeof junk);
  for (int len = 95; len < 700; len += 5) { junk[len] = '\n'; piRaw(junk, len + 1); junk[len] = 'A'; simRun(20); }
  pi.alive = false;
  piSend("HELLO 1 PI"); simRun(50); piSend("STATE BADPASS"); simRun(50);
  CHECK(wifiInfo->state == WIFI_BADPASS);

  // over-long line on the printer port
  junk[2500] = '\n'; portRaw(0, junk, 2501); simRun(100);
  marlin.nozzle = 77; simRun(SEC(5));
  CHECK(heatGetCurrentTemp(NOZZLE0) > 70);

  // nothing from Marlin goes to the Wi-Fi port
  portLogClear(2);
  marlinFromHost("M118 P0 hello"); marlinFromHost("M118 P1 A1 action:notification Hello"); simRun(SEC(1));
  storeCmd("M118 P0 all\n"); storeCmd("M118 P2 pi\n"); storeCmd("M118 two\n"); Serial_Forward(ALL_PORTS, "all\n"); Serial_Forward(SUP_PORTS, "sup\n"); Serial_Forward(PORT_3, "three\n");
  simRun(SEC(2));
  for (const char * p = portLog(2); *p; p = strchr(p, '\n') + 1) CHECK(!strncmp(p, "@W ", 3));
}

//
// The printer gets busy and is done again while a page is open: the picture stays whole
//

static void testBusyPages(void)
{
  static const uint8_t open[] = {PAGE_HOME, PAGE_MORE, PAGE_NETS, PAGE_HEAT, PAGE_S_SPEED, PAGE_TERMINAL, PAGE_HEIGHT, PAGE_SCREWS};
  static uint16_t before[LCD_HEIGHT][LCD_WIDTH];

  boot(); marlin.homed = true;
  for (unsigned i = 0; i < COUNT(open); i++)
  {
    goHome(); if (open[i] != PAGE_HOME) openPage(open[i]);
    simRun(SEC(6)); CHECK(uiShows(open[i]));
    marlinFromHost("G29"); simRun(SEC(80));
    CHECK(uiShows(open[i]));
    for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) before[y][x] = simPixel(x, y);
    uiDirtyAll(); simRun(300);
    int wrong = 0;
    for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) wrong += simPixel(x, y) != before[y][x];
    if (wrong) { fails++; printf("FAIL %s: %d old pixels\n", pageName(open[i]), wrong); }
  }
}

//
// The knob only wakes the display
//

static void testKnob(void)
{
  extern int simKnob;

  boot(); simRun(SEC(130)); CHECK(simLight < 70);
  simKnob++; simRun(300); CHECK(simLight == 70 && uiShows(PAGE_HOME));
}

//
// Random touches, while the Pi and OctoPrint come and go. SEED=<number> in the environment gives another run,
// NOISE=<n> damages n of 1000 lines between screen and printer
//

static void testRandomTouch(void)
{
  const char * seed = getenv("SEED");
  const char * noise = getenv("NOISE");
  srand(seed ? atoi(seed) : 1);
  disk.on = true; boot(); wire.noise = noise ? atoi(noise) : 0;  // with the program of the Pi that is really installed
  for (int i = 0; i < 2500; i++)
  {
    int x = rand() % LCD_WIDTH, y = rand() % LCD_HEIGHT;
    int page = rand() % 12 ? PAGE_COUNT : rand() % PAGE_COUNT;
    if (page < PAGE_COUNT && page != PAGE_PROMPT) uiOpen(page);  // until every page has its buttons. PROMPT only opens with a question, its button would skip a warm-up
    simTouch(x, y);
    if (rand() % 40 == 0) simRun(rand() % SEC(20));
    if (rand() % 100 == 0) marlinFromHost("G28");
    if (rand() % 150 == 0) pi.alive = !pi.alive;
    if (rand() % 200 == 0) { static const char * const first[] = {"G28"}; octoOnline = true; octoStart(first, 1); }  // as every file does
    if (rand() % 200 == 0) { if (octoAlive) octoDies(); else octoAlive = true; }
    marlin.killed = false;  // Emergency stop
    CHECK(infoMenu.cur < MAX_MENU_DEPTH && marlin.nozzleTarget <= 240 && marlin.bedTarget <= 115);
  }
  wire.noise = 0; octoAlive = octoOnline = true; simRun(SEC(30));
  if (isPrinting()) { direct(abortPrint); simRun(SEC(20)); }
  CHECK(!isPrinting());
}

//
// What pages send
//

static void sendHeat(void)
{
  CHECK(uiTarget(NOZZLE0, 240) && !uiTarget(NOZZLE0, 241) && !uiTarget(BED, 116) && uiTarget(BED, 115) && !uiTarget(NOZZLE0, -1) && !uiTarget(CHAMBER, 20));
}

static void testLimits(void)  // R41, N1, N11
{
  boot(); direct(sendHeat); simRun(SEC(2)); CHECK(marlin.nozzleTarget == 240 && marlin.bedTarget == 115);
  CHECK(!uiSafeToTouch() || marlin.nozzle < 50);
  marlin.nozzleTarget = marlin.bedTarget = 0; marlin.nozzle = 49; marlin.bed = 39; simRun(SEC(4)); CHECK(uiSafeToTouch());
  marlin.nozzle = 62; simRun(SEC(3)); CHECK(!uiSafeToTouch()); marlin.nozzle = 30; marlin.bed = 45; simRun(SEC(3)); CHECK(!uiSafeToTouch());
  marlin.bed = 25; simRun(SEC(4)); CHECK(uiSafeToTouch()); marlin.nozzleTarget = 30; simRun(SEC(4)); CHECK(!uiSafeToTouch());  // it begins to heat
  marlin.nozzleTarget = 0; marlin.nozzle = 25; simRun(SEC(4)); CHECK(uiSafeToTouch()); marlin.alive = false; simRun(SEC(20)); CHECK(!uiSafeToTouch());  // an old report does not count
  CHECK(uiCommandMayBreak("G0 X1") && uiCommandMayBreak("G1 X1") && !uiCommandMayBreak("G10") && !uiCommandMayBreak("G28") && !uiCommandMayBreak("M109 S200") && !uiCommandMayBreak(""));
}

static void testTexts(void)  // help lines and usual names come out of ui.bin
{
  char t[80];

  boot();
  int help = 0, usual = 0, row = 0;
  for (int i = 0; i < UI_ROW_COUNT; i++)
  {
    uiHelp(i, t, sizeof t); CHECK(strlen(t) < 60); help += t[0] != 0;  // some rows need no help
    uiUsual(i, t, sizeof t); CHECK(strlen(t) < 60); usual += t[0] != 0;
    if (!strcmp(uiRows[i].name, "Nozzle P")) row = i;
  }
  CHECK(help > 90 && usual > 80);
  uiHelp(row, t, sizeof t); CHECK(!strcmp(t, "Only for the helper") || strlen(t) > 3); printf("%s | %s", uiRows[row].name, t); uiUsual(row, t, sizeof t); printf(" | %s\n", t); CHECK(strstr(t, "M301"));
  uiUsual(row, t, 4); CHECK(strlen(t) == 3);
}

//
// Faults: every one with the words of Marlin. After a halt nothing is sent, N7
//

static void marlinSays(const char * line) { char t[160]; sprintf(t, "%s\n", line); portRaw(0, t, strlen(t)); simRun(300); }

static void testProblem(void)
{
  static const struct { const char * line, * second, * title; int code; } fault[] = {
    {"Error:Heating failed, system stopped! Heater_ID: E0", "echo:Heating Failed", "The nozzle did not get warm", 1},
    {"Error:Heating failed, system stopped! Heater_ID: bed", "echo:Heating Failed", "The bed did not get warm", 1},
    {"Error:Thermal Runaway, system stopped! Heater_ID: E0", "echo:THERMAL RUNAWAY", "The heat was not right", 2},
    {"Error:Thermal Malfunction, system stopped! Heater_ID: bed", "echo:THERMAL MALFUNCTION", "The heat was not right", 2},
    {"Error:MAXTEMP triggered, system stopped! Heater_ID: E0", "echo:Err: MAXTEMP", "The heat sensor does not work", 3},
    {"Error:MINTEMP triggered, system stopped! Heater_ID: E0", "echo:Err: MINTEMP", "The heat sensor does not work", 3},
    {"echo:Homing Failed", NULL, "The head did not find its start", 4},
    {"echo:Driver error", NULL, "A motor does not answer", 6},
    {"echo:Motor driver not answering", NULL, "A motor does not answer", 6},
    {"echo:M112 Shutdown", NULL, "The printer has stopped", 7},
    {"!! KILL caused by too much inactive time - current command: G28", NULL, "The printer has stopped", 7},
  };

  boot();

  for (unsigned i = 0; i < sizeof fault / sizeof *fault; i++)
  {
    char code[8], name[30];

    if (i % 2) openPage(PAGE_MORE);
    marlin.alive = false;  // it is locked now
    marlinSays(fault[i].line); if (fault[i].second) marlinSays(fault[i].second);
    marlinSays("Error:Printer halted. kill() called!");
    sprintf(code, "E%d", fault[i].code);
    CHECK(!shows("echo:") && !shows("Failed"));  // no notice over the title
    CHECK(uiShows(PAGE_PROBLEM) && shows(fault[i].title) && shows(code) && uiHalted());
    sprintf(name, "problem-%d", i); simPicture(name);

    marlinLogClear(); portLogClear(0);
    storeCmd("M104 S200\n"); simRun(SEC(60));
    CHECK(!strcmp(portLog(0), "") && !strcmp(marlinLog(), ""));
    if (portLog(0)[0]) printf("  sent after the halt: %s\n", portLog(0));
    CHECK(uiShows(PAGE_PROBLEM));  // still there after a minute, nothing covers it

    tapText("For the helper"); CHECK(boxOpen()); boxYes(); CHECK(uiShows(PAGE_SYSTEM)); direct(uiGoHome); simRun(300); CHECK(uiShows(PAGE_PROBLEM));

    marlin.alive = true; marlinSays("start"); simRun(SEC(6)); CHECK(!uiHalted() && uiShows(PAGE_HOME));  // the button on the board
    if (!uiShows(PAGE_HOME)) printf("  after %s: page is not HOME\n", fault[i].line);
  }

  // small ones: "OK", and all goes on
  marlinSays("Error:Probing Failed"); CHECK(shows("The bed could not be measured") && !uiHalted()); simPicture("problem-small"); tapText("OK"); CHECK(uiShows(PAGE_HOME));
  uiShowProblem(9, ""); simRun(300); CHECK(shows("The stick had a fault")); tapText("OK"); CHECK(uiShows(PAGE_HOME));

  // a fault passes an open question, and the question counts as not answered
  answered = UI_ASK_LEFT; direct(askNow); marlin.alive = false; marlinSays("Error:Heating failed, system stopped! Heater_ID: E0"); CHECK(uiShows(PAGE_PROBLEM) && answered == UI_ASK_CLOSED);
  marlin.alive = true; marlinSays("start"); simRun(SEC(6)); CHECK(!uiHalted());

  // names of files are no faults
  marlinSays("echo:Now fresh file: Homing Failed.gcode"); CHECK(!uiShows(PAGE_PROBLEM));
}

// E8: no answer for 30 s while it prints. It closes by itself when the printer answers again
static void testSilent(void)
{
  boot(); startOwnPrint(); runUntil("G1"); marlin.alive = false;
  simRun(SEC(20)); CHECK(!uiShows(PAGE_PROBLEM)); simRun(SEC(20)); CHECK(uiShows(PAGE_PROBLEM) && shows("E8")); simPicture("problem-silent");
  marlin.alive = true; simRun(SEC(20)); CHECK(!uiShows(PAGE_PROBLEM));
}

//
// Questions of Marlin and of the file, 5.10
//

static void ask(const char * text, const char * one, const char * two)
{
  char t[80];

  sprintf(t, "//action:prompt_begin %s", text); marlinSays(t);
  if (one) { sprintf(t, "//action:prompt_button %s", one); marlinSays(t); }
  if (two) { sprintf(t, "//action:prompt_button %s", two); marlinSays(t); }
  marlinSays("//action:prompt_show");
}

static void testPrompt(void)
{
  boot(); startRemotePrint();
  ask("Nozzle Parked", "Continue", NULL); CHECK(uiShows(PAGE_PROMPT) && shows("Change the filament")); simPicture("prompt-park");
  marlinLogClear(); tapText("It is in"); simRun(300); CHECK(marlinSaw("M108") && !uiShows(PAGE_PROMPT));
  ask("Heater Timeout", "Reheat", NULL); CHECK(shows("The nozzle was off to be safe")); simPicture("prompt-cold"); tapText("Warm it up again");
  ask("Paused", "PurgeMore", "Continue"); CHECK(shows("Is only the new colour coming out?")); simPicture("prompt-purge");
  marlinLogClear(); tapText("A bit more"); simRun(300); CHECK(marlinSaw("M876 S0"));
  ask("Paused", "PurgeMore", "Continue"); marlinLogClear(); tapText("Yes"); simRun(300); CHECK(marlinSaw("M876 S1"));
  ask("Turn the knob to the left", "Continue", NULL); CHECK(shows("Turn the knob to the left")); simPicture("prompt-file");
  marlinSays("//action:prompt_end"); CHECK(!uiShows(PAGE_PROMPT) && printPage());  // answered somewhere else
  ask("Resuming", "Dismiss", NULL); CHECK(!uiShows(PAGE_PROMPT));
  // more buttons than there is room for, from a file or a plugin: the first two count
  marlinSays("//action:prompt_begin Which colour now?"); for (int i = 0; i < 6; i++) marlinSays("//action:prompt_button Yellow like the sun 12"); marlinSays("//action:prompt_show"); CHECK(uiShows(PAGE_PROMPT) && shows("Which colour now?")); marlinSays("//action:prompt_end"); CHECK(!uiShows(PAGE_PROMPT));
  ask("Turn the knob to the left", "Continue", NULL); CHECK(uiShows(PAGE_PROMPT)); marlinSays("//action:prompt_end");
}

//
// N15: nothing may wait inside of parseAck(), tick() or end()
//

static UI_ANSWER inTick;
static void waitPaint(void) { uiHead(UI_NONE, "Wait", false); }
static void waitTap(uint8_t id, UI_EVENT e) { }
static void waitTick(void) { inTick = uiAsk(&(UI_ASK) {"Wrong", "", "A", NULL, "B", UI_PANEL, I_NONE}); CLOSE_MENU(); }
static void waitPage(void) { static const UI_PAGE p = {waitPaint, waitTap, waitTick}; uiRun(&p); }
static void openWait(void) { OPEN_MENU(waitPage); }
static void waitEnd(uint8_t how) { inTick = uiAsk(&(UI_ASK) {"Wrong", "", "A", NULL, "B", UI_PANEL, I_NONE}); }
static void wizard(void) { uiWizardBegin(waitEnd); uiWizardEnd(UI_END_DONE); }

static void testAsk(void)
{
  boot(); wrongPlaceExpected = true;
  inTick = UI_ASK_LEFT; direct(openWait); simRun(300); CHECK(inTick == UI_ASK_CLOSED && wrongPlaces == 1 && !boxOpen());
  inTick = UI_ASK_LEFT; direct(wizard); CHECK(inTick == UI_ASK_CLOSED && wrongPlaces == 2 && !uiWizardOpen());
  wrongPlaceExpected = false;
  direct(askNow); CHECK(boxOpen()); boxNo(); CHECK(wrongPlaces == 2 && answered == UI_ASK_RIGHT);

  // the question about changes that are not saved: once, and it goes away with an answer
  uiUnsaved = true; simRun(500); CHECK(shows("Keep your changes?")); simPicture("ask-save"); CHECK(canTap("Save")); tapText("Undo"); simRun(500); CHECK(!boxOpen());
  uiUnsaved = false; simRun(300);
  startRemotePrint(); uiUnsaved = true; simRun(SEC(2)); CHECK(!boxOpen()); uiUnsaved = false;  // never over a print
}

//
// A value from the list to the printer and into its memory, with the buttons of the header
//

static void testEdit(void)
{
  boot(); marlin.homed = true; openPage(PAGE_S_SPEED); simRun(SEC(4)); CHECK(!canTap("Save"));
  marlinLogClear(); tapRow("Travel acceleration"); CHECK(canTap("Use it")); tapText("Type it"); tapText("7"); tapText("0"); tapText("0"); tapText("Use it");
  CHECK(shows("700") && !marlinSaw("M204"));  // only the editor has it
  tapText("Use it"); simRun(SEC(2)); CHECK(marlinSaw("M204 T700") && shows("700") && canTap("Save") && canTap("Undo")); simPicture("edit-changed");
  marlinLogClear(); tapText("Save"); simRun(SEC(5)); CHECK(marlinSaw("M500") && !canTap("Save"));

  // Undo asks first, and the old value comes back
  tapRow("Travel acceleration"); tapText("Type it"); tapText("9"); tapText("0"); tapText("0"); tapText("Use it"); tapText("Use it"); simRun(SEC(2)); CHECK(shows("900"));
  marlinLogClear(); tapText("Undo"); CHECK(shows("Undo all changes since the last save?")); boxNo(); CHECK(!marlinSaw("M501") && shows("900"));
  tapText("Undo"); boxYes(); simRun(SEC(8)); CHECK(marlinSaw("M501") && !canTap("Undo") && shows("700") && !shows("900")); simPicture("edit-undone");

  // Cancel and a value outside of the range send nothing
  marlinLogClear(); tapRow("Travel acceleration"); tapText("Type it"); tapText("9"); CHECK(!canTap("Use it")); tapText("Cancel"); tapText("Cancel"); simRun(SEC(1)); CHECK(!marlinSaw("M204"));
}

const TEST tests[] = {
  {"pages", testPages}, {"gates", testGates}, {"connect", testConnect}, {"no-printer", testNoPrinter}, {"assets", testAssets}, {"new-screen", testNewScreen}, {"config", testConfig}, {"defaults", testDefaults},
  {"dialogs", testDialogs}, {"finger-gone", testFingerGone}, {"problem", testProblem}, {"silent", testSilent}, {"prompt", testPrompt}, {"ask", testAsk}, {"edit", testEdit}, {"ports", testPorts}, {"busy-pages", testBusyPages}, {"knob", testKnob}, {"limits", testLimits}, {"texts", testTexts}, {"random-touch", testRandomTouch}, {0}
};
