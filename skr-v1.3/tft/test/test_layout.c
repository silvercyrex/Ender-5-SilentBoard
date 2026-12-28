// How the pages look: every page, dark and light, with and without ui.bin. Package P0.
// Positions and words against layouts.py come with the pages, section 10
#include "tools.h"

static const struct { char rule; const char * title; } rules[PAGE_COUNT] = {
  #define X(name, title, level, rule, pack) [PAGE_##name] = {rule, title},
    #include "ui_pagelist.inc"
  #undef X
};

static void bad(uint8_t page, const char * what, const SEEN * a, const SEEN * b)
{
  fails++;
  printf("FAIL %s: %s, [%s] %d,%d %dx%d", pageName(page), what, a->button ? "button" : a->text, a->x, a->y, a->w, a->h);
  if (b) printf(" and [%s] %d,%d %dx%d", b->button ? "button" : b->text, b->x, b->y, b->w, b->h);
  printf("\n");
}

static bool over(const SEEN * a, const SEEN * b) { return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h; }

static void checkPage(uint8_t page)
{
  const SEEN * s;
  int n = seenAll(&s), yellow = 0;

  for (int i = 0; i < n; i++)
  {
    if (s[i].x < 0 || s[i].y < 0 || s[i].x + s[i].w > LCD_WIDTH || s[i].y + s[i].h > LCD_HEIGHT) bad(page, "outside of the display", &s[i], NULL);
    if (s[i].button && (s[i].w < 56 || s[i].h < 48) && page != PAGE_PASS) bad(page, "too small for a finger", &s[i], NULL);  // PASS is the keyboard
    if (s[i].picture) continue;
    // 16 px free at both sides. Not for the header, the keyboard, the red band of a fault and the numbers beside the chart
    if (s[i].y >= 56 && page != PAGE_PASS && (s[i].x < 16 || s[i].x + s[i].w > 464) && !(page == PAGE_PROBLEM && s[i].y < 96) && !(s[i].h == 20 && atoi(s[i].text) >= 100)) bad(page, "too near to the edge", &s[i], NULL);
    yellow += s[i].button && s[i].yellow && !s[i].pale;
    for (int k = i + 1; k < n; k++)
    {
      if (s[k].picture) continue;
      if (s[i].button != s[k].button)
      { // a text and a button below it: 8 px from the base line, so that letters like "g" stay free of it
        const SEEN * t = s[i].button ? &s[k] : &s[i], * b = s[i].button ? &s[i] : &s[k];
        int base = t->y + t->h * 3 / 4;

        if (t->text[0] && t->y >= 48 && page != PAGE_PASS && base > b->y - 8 && base <= b->y + 8 && t->x < b->x + b->w && b->x < t->x + t->w) bad(page, "a text too near above a button", t, b);
        continue;
      }
      if (s[i].button ? over(&s[i], &s[k]) : s[i].text[0] && s[k].text[0] && over(&s[i], &s[k])) bad(page, "one over the other", &s[i], &s[k]);
    }
  }
  // words of our own always fit. Names of files and messages of others may be cut
  const char * cut = seenCut();
  if (cut[0] && page != PAGE_MESSAGES && !strstr(cut, "longer text")) { fails++; printf("FAIL %s: \"%s\" is cut\n", pageName(page), cut); }
  if (yellow > 1) printf("note: %s has %d yellow buttons, layouts.py must say so\n", pageName(page), yellow);
}

static uint16_t whole480[LCD_HEIGHT][LCD_WIDTH];

static int stripsWrong(void)
{
  uiDirtyAll(); simRun(300);
  for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) whole480[y][x] = simPixel(x, y);
  for (int i = 0; i < 40; i++)
  {
    int x = rand() % (LCD_WIDTH - 4), y = rand() % (LCD_HEIGHT - 4);
    uiDirty(x, y, 1 + rand() % (LCD_WIDTH - x), 1 + rand() % (LCD_HEIGHT - y)); simRun(20);
  }
  simRun(100);
  int wrong = 0;
  for (int y = 0; y < LCD_HEIGHT; y++) for (int x = 0; x < LCD_WIDTH; x++) wrong += simPixel(x, y) != whole480[y][x];
  return wrong;
}

static void checkStrips(uint8_t page)  // parts of the page painted alone are equal to the whole page
{
  int wrong = 1;
  for (int i = 0; wrong && i < 3; i++) wrong = stripsWrong();  // a chart may get a new point just then
  if (wrong) { fails++; printf("FAIL %s: %d pixels differ when only a part is painted\n", pageName(page), wrong); }
}

static void every(const char * how, bool strips)
{
  boot(); marlin.homed = true; srand(1);
  for (int light = 0; light < 2; light++)
  {
    uiSetTheme(light); uiDirtyAll();
    for (int p = 0; p < PAGE_COUNT; p++)
    {
      if (p == PAGE_CONNECT || (rules[p].rule != 'y' && rules[p].rule != 'n')) continue;  // the pages of a print need one, see "printing"
      if (p == PAGE_PROBLEM) uiShowProblem(9, ""); else if (p != PAGE_HOME) openPage(p);
      simRun(200); if (!pageOpen(p)) { fails++; printf("FAIL %s does not open\n", pageName(p)); goHome(); continue; }
      char name[60]; sprintf(name, "%s-%s-%s", how, light ? "light" : "dark", pageName(p)); simPicture(name);
      checkPage(p); if (strips) checkStrips(p);
      goHome();
    }
  }
}

static void testPages(void)  { every("look", true); }
static void testNoFiles(void) { simAssets = simCard = simStick = false; simRun(SEC(8)); CLOSE_MENU(); simRun(300); every("look-without", false); }  // only the font inside the program

static void testPrinting(void)
{
  boot(); marlin.homed = true; startRemotePrint(); octoFeed = 300;
  for (int p = 0; p < PAGE_COUNT; p++)
  {
    if (rules[p].rule != 'o' && rules[p].rule != 'y') continue;
    if (p == PAGE_HOME || p == PAGE_CONNECT) continue;
    if (p == PAGE_WARM || p == PAGE_PAUSED) continue;  // they close by themselves now. test_print.c has all their states
    if (p == PAGE_PROBLEM) uiShowProblem(9, ""); else openPage(p);
    simRun(300); if (!pageOpen(p)) { fails++; printf("FAIL %s does not open\n", pageName(p)); }
    checkPage(p); checkStrips(p); direct(uiGoHome);
  }
}

//
// The parts of ui_kit.c and ui_keys.c in all their states. Pictures kit-<name>.png
//

static void picture(const char * name)
{ // both themes, checked like a page
  for (int light = 0; light < 2; light++)
  {
    char file[60];

    uiSetTheme(light); uiDirtyAll(); simRun(100);
    sprintf(file, "kit-%s-%s", name, light ? "light" : "dark"); simPicture(file);
    uint8_t page = strncmp(name, "keys", 4) ? PAGE_HOME : PAGE_PASS;  // keys may be smaller
    checkPage(page); checkStrips(page);
  }
  uiSetTheme(false); uiDirtyAll(); simRun(100);
}

static int8_t chosen;
static int32_t number;
static char text[40];
static bool answer;
static const char * const four[] = {"Newest first", "Oldest first", "A to Z", "Z to A"};
static const char * const nine[] = {"Off", "White", "Red", "Orange", "Yellow", "Green", "Blue", "Indigo", "Violet"};
static void sheet4(void)      { chosen = uiSheet("Files on the stick", four, 4, 0); }
static void sheet9(void)      { chosen = uiSheet("Light of the knob", nine, 9, 5); }
static const char * const eight[] = {"Never", "10 seconds", "20 seconds", "30 seconds", "1 minute", "2 minutes", "5 minutes", "10 minutes"};
static void sheet8(void)      { chosen = uiSheet("Goes dim after", eight, 8, 5); }
static void sheetColour(void) { chosen = uiSheetColour("Colour of the filament", uiColourNames, uiColours, 8, 0); }
static void editSpeed(void)   { answer = uiEdit(number); }
static void numberPage(void)  { number = 200; answer = uiNumber("Heat for the map", "The nozzle at the same time. 0 is cold", "\xC2\xB0", 0, 0, 240, 5, 200, &number); }
static void padPage(void)     { number = -2100; answer = uiPad("Nozzle height", "mm", 2, -400, 0, false, &number); }
static void padZero(void)     { number = 30; answer = uiPad("Slowest corner", "mm/s", 1, 200, 1000, true, &number); }
static void typePassword(void) { strcpy(text, ""); answer = uiTypeText("Password for Upstairs", "Connect", text, 33, true); }
static void typeName(void)    { strcpy(text, "PLA"); answer = uiTypeText("Name", "Use it", text, 9, false); }

static int16_t mapZ[10][10];
static void piecesPaint(void)
{
  uiHeadText(1, "Bed map", "Map 1, in use");
  uiMap(16, 56, 5, 46, 4, mapZ, -1, -1);
  uiButton(2, 286, 240, 178, 64, UI_SUN, I_NONE, F_BIG_B, "Measure again");
}
static void pointsPaint(void)
{
  uiHeadIcon(1, "Each point", 2, I_TRASH_28);
  uiMap(16, 56, 10, 22, 2, mapZ, 3, 6);
}
static void stepsPaint(void)
{
  uiHead(UI_NONE, "Put the new one in", true);
  uiSteps(4, 2);
  uiStepper(3, 4, 78, 54, "Speed", NULL, "100 %");
  uiStepper(5, 6, 138, 54, "Nozzle heat", "now 209\xC2\xB0", "210\xC2\xB0");
  uiButton(7, 336, 240, 128, 64, UI_PANEL, I_STOP_28, F_BIG_B, "Stop");
}
static void modelPaint(void)
{
  uiHead(UI_NONE, "Plant pot", true);
  uiModel(16, 56, 206, 170, UI_PIC_COUNT, 620);
  uiModel(250, 56, 206, 170, UI_PIC_COUNT, 0);
}
static void chartPaint(void) { uiHead(1, "Heating", true); uiHeatChart(); }
static void closeTap(uint8_t id, UI_EVENT e) { CLOSE_MENU(); }
static void run(void (* paint)(void)) { UI_PAGE p = {paint, closeTap, NULL}; uiOver(&p); }
static void pieces(void) { run(piecesPaint); }
static void points(void) { run(pointsPaint); }
static void steps(void)  { run(stepsPaint); }
static void model(void)  { run(modelPaint); }
static void chart(void)  { run(chartPaint); }

static uint8_t rowOf(const char * name) { for (int i = 0; i < UI_ROW_COUNT; i++) if (!strcmp(uiRows[i].name, name)) return i; printf("FAIL no row %s\n", name); fails++; return 0; }

static void testKit(void)
{
  boot(); marlin.homed = true; srand(2);
  piLive.clock = 14 * 60 + 5; piLive.wifi = WIFI_GOOD;
  picture("home");
  uiMessage(UI_FROM_PRINTER, "The head did not find its start. E4"); uiMessage(UI_FROM_WIFI, "The Wi-Fi part does not answer."); simRun(200); picture("home-message");
  marlin.nozzle = 212; marlin.bed = 60; simRun(SEC(4)); CHECK(shows("Hot, do not touch")); picture("home-hot");
  marlin.nozzle = marlin.bed = 25; marlin.nozzleTarget = 205; simRun(SEC(1)); marlin.nozzle = 25; simRun(SEC(3)); simPicture("kit-home-warming-dark");  // the number moves, so no strips here
  marlin.nozzleTarget = 0; marlin.nozzle = 25; simRun(SEC(4)); CHECK(shows("Cool, safe to touch"));
  piLive.wifi = WIFI_LOST; openPage(PAGE_MORE); picture("more-message"); layoutIs("MORE", "message"); tapText("2 messages, read them");
  for (int i = 0; i < 6; i++) uiMessage(UI_FROM_SCREEN, "Cooled down to be safe. This one has a longer text that does not fit into the line");
  uiMessage(UI_FROM_WIFI, "The Wi-Fi part does not answer."); uiMessage(UI_FROM_PRINTER, "The head did not find its start. E4");
  simRun(300); picture("messages"); layoutIs("MESSAGES", "");
  tapId(12); CHECK(boxOpen() && shows("does not fit")); boxOk(); simTouch(200, 82); CHECK(!boxOpen());  // a short one cannot be pressed
  tapText("OK"); goHome(); piLive.wifi = WIFI_GOOD;

  // values as in a real printer
  for (int i = 0; i < UI_ROW_COUNT; i++) uiValue[i] = uiRows[i].def;
  openPage(PAGE_S_SPEED); picture("list"); uiUnsaved = true; simRun(200); picture("list-unsaved"); layoutIs("S_SPEED", "list");
  uiValue[rowOf("Print acceleration")] = UI_UNKNOWN; picture("list-unknown"); uiUnsaved = false;
  simPress(436, 255, 60, 0); simRun(300); CHECK(shows("2 of")); picture("list-2");
  goHome(); openPage(PAGE_S_HEAT); picture("list-heat"); simTouch(436, 255); picture("list-heat-2"); goHome(); openPage(PAGE_S_PRINT); for (int i = 0; i < 3; i++) simTouch(436, 255); picture("list-fixed"); goHome();

  direct(sheet4); picture("sheet"); layoutIs("SHEET", "4"); tapText("A to Z"); CHECK(chosen == 2);
  direct(sheet9); CHECK(shows("2 of 3")); picture("sheet-9"); simTouch(436, 255); tapText("Violet"); CHECK(chosen == 8);
  direct(sheet8); picture("sheet-8"); layoutIs("SHEET", "8, page 2"); tapBack();
  direct(sheetColour); picture("sheet-colour"); layoutIs("SHEET", "colours"); tapText("Grey"); CHECK(chosen == 3);
  direct(sheet4); tapBack(); CHECK(chosen == -1);

  number = rowOf("Print acceleration"); uiValue[number] = 500; direct(editSpeed); picture("edit"); tapText("Type it"); picture("pad"); simTouch(283, 84); simTouch(283, 84); simRun(100); picture("pad-typed"); tapText("Cancel"); CHECK(shows("Use it")); tapText("Cancel"); CHECK(!answer);
  direct(numberPage); picture("edit-heat"); simTouch(404, 126); CHECK(shows("205")); tapText("Use it"); CHECK(answer && number == 205);
  direct(padPage); picture("pad-minus"); tapText("2"); tapText("."); tapText("5"); CHECK(shows("-2.5")); tapText("Use it"); CHECK(answer && number == -250);
  direct(padPage); for (const char * p = "42949673"; *p; p++) tapText((char[]) {*p, 0});  // times 100 it is 4 more than 32 bits hold: not -0.04
  CHECK(!canTap("Use it")); tapText("Cancel"); CHECK(!answer);
  direct(padZero); tapText("5"); CHECK(!canTap("Use it")); picture("pad-wrong"); tapText("Cancel"); CHECK(!answer);

  direct(typePassword); picture("keys-empty"); CHECK(!canTap("Connect"));
  for (const char * p = "sunflower27"; *p; p++) { char one[2] = {*p, 0}; if (*p == '2') tapText("123"); tapText(one); }
  CHECK(!shows("sunflower27")); picture("keys-hidden"); tapText("Show"); CHECK(shows("sunflower27")); tapText("abc"); picture("keys"); tapId(3); picture("keys-capital"); tapId(4); picture("keys-numbers"); tapId(3); picture("keys-signs");
  tapText("Connect"); CHECK(answer && !strcmp(text, "sunflower27"));
  direct(typeName); tapId(5); tapId(5); tapId(5); CHECK(!shows("PLA")); tapBack(); CHECK(!answer && !strcmp(text, "PLA"));

  for (int i = 0; i < 10; i++) for (int j = 0; j < 10; j++) mapZ[i][j] = (i - 4) * 12 - (j - 5) * 9;
  mapZ[0][9] = mapZ[1][9] = mapZ[0][8] = mapZ[1][8] = UI_NOPOINT;
  direct(pieces); picture("map"); tapBack(); direct(points); picture("points"); tapBack();
  direct(steps); picture("steps"); tapText("Stop"); direct(model); picture("model"); goHome();

  // held for 2 s it goes in steps of ten, and stops at the limit
  number = rowOf("Print acceleration"); uiValue[number] = 500; int step = uiRows[number].step;
  direct(editSpeed); simPress(404, 118, 5000, 300); const SEEN * seen; int n = seenAll(&seen), v = 0;
  for (int i = 0; i < n; i++) if (!seen[i].button && atoi(seen[i].text) > 500 && seen[i].y > 80 && seen[i].y < 150) v = atoi(seen[i].text);
  CHECK(v > 500 + 40 * step && v <= uiRows[number].max); simPress(404, 118, 30000, 300); CHECK(shows("6000")); tapText("Normal: 500"); tapText("Cancel"); goHome();

  number = rowOf("Top accel. filament"); uiValue[number] = 5000; direct(editSpeed); picture("edit-wide"); layoutIs("EDIT", ""); tapText("Cancel"); goHome();

  // pressed: the button is seen as pressed while the finger is there
  static const struct { const char * name; uint8_t page; void (* fn)(void); int x, y; } press[] = {{"row", PAGE_S_SPEED, NULL, 200, 84}, {"key", 0, typePassword, 240, 180}, {"plus", 0, steps, 426, 105}, {"tile", PAGE_MORE, NULL, 80, 100}};
  for (int light = 0; light < 2; light++)
    for (int i = 0; i < COUNT(press); i++)
    {
      char file[40]; uiSetTheme(light); if (press[i].fn) direct(press[i].fn); else openPage(press[i].page);
      int edge = 0; touchDown(press[i].x, press[i].y); simRun(100); uint16_t text = uiMix(C_TEXT, C_TEXT, 0); const SEEN * s; int n = seenAll(&s), last = -1;
      for (int k = 0; k < n; k++) if (s[k].button && press[i].x >= s[k].x && press[i].x < s[k].x + s[k].w && press[i].y >= s[k].y && press[i].y < s[k].y + s[k].h) last = k;
      if (last >= 0) edge = simPixel(s[last].x + s[last].w / 2, s[last].y) == text;
      if (!edge) { fails++; printf("FAIL %s: no bright border while it is pressed\n", press[i].name); }
      sprintf(file, "kit-press-%s-%s", press[i].name, light ? "light" : "dark"); simPicture(file); simTouch(2, 318); touchUp(); goHome();
    }
  uiSetTheme(false);
  touchDown(130, 200); simPicture("kit-press-print"); touchUp(); goHome();
  direct(sheet4); touchDown(130, 150); simPicture("kit-press-sheet"); touchUp();
  openPage(PAGE_MORE); touchDown(80, 200); simPicture("kit-press-more"); touchUp(); goHome();

  // 4 minutes of heat
  marlin.nozzle = 25; marlin.nozzleTarget = 205; marlin.bedTarget = 60; simRun(SEC(230)); direct(chart); simPicture("kit-chart"); checkPage(PAGE_HOME); tapBack(); marlin.nozzleTarget = marlin.bedTarget = 0;
}

//
// Questions and faults against their drawings
//

static const UI_ASK * asked;
static void askIt(void) { uiAsk(asked); }

static void testDrawings(void)
{
  static const struct { const char * state; UI_ASK ask; } asks[] = {
    {"change", {"Change \"Steps X\"?", "From 80 to 81. Changes the size of prints.", "Change it", NULL, "Back", UI_PANEL, I_NONE}},
    {"expert", {"Nozzle P", "Only change this if you know why.", "Continue", NULL, "Back", UI_PANEL, I_WARN_38}},
    {"helper", {"This part is for your helper", "Wrong values can damage the printer.", "Continue", NULL, "Back", UI_PANEL, I_WARN_38}},
    {"factory", {"Back to factory values?", "The nozzle height and the bed map are kept. Make a copy first.", "Do it", "Copy first", "Back", UI_REDBUTTON, I_WARN_38}},
    {"emergency", {"Stop everything now?", "The printer must be switched off and on afterwards.", "Stop now", NULL, "Back", UI_REDBUTTON, I_WARN_38}},
    {"delete", {"Delete Plant pot?", "It cannot be brought back.", "Delete", NULL, "Keep it", UI_REDBUTTON, I_NONE}},
    {"filament", {"Is PETG in the printer?", "The screen remembers PLA.", "Yes, it is in", NULL, "Change filament", UI_PANEL, I_NONE}},
    {"measure for", {"Is the bed empty?", "The sensor taps 100 places. About 12 minutes. The bed is heated for PLA, 60\xC2\xB0.", "Not yet", "Other", "Measure", UI_PANEL, I_NONE}},
    {"turn off", {"Turn off the printer?", "Then wait until this screen says that it is safe.", "Back", NULL, "Turn off", UI_PANEL, I_NONE}}};
  static const uint8_t codes[] = {1, 3, 4, 8, 5, 9};

  boot(); marlin.homed = true; srand(3);
  for (int i = 0; i < COUNT(asks); i++) { char name[40]; asked = &asks[i].ask; direct(askIt); sprintf(name, "ask-%s", asks[i].state); picture(name); layoutIs("ASK", asks[i].state); boxNo(); }

  // HOME with a new file and filament
  piLive.clock = 14 * 60 + 5; piLive.wifi = WIFI_GOOD; piFiles[0] = (PI_FILE) {0x77, 130, "PETG", "Plant pot"}; piFilesReady = true; piFilesTotal = 1; uiPrefs.kindIn = 1; goHome(); simRun(300); layoutIs("HOME", "");
  piLive.wifi = WIFI_LOST; simRun(300); layoutIs("HOME", "wifi lost"); picture("home-lost"); piLive.wifi = WIFI_GOOD; piFilesTotal = 0; simRun(300);

  // rows that this printer does not have
  for (int i = 0; i < UI_ROW_COUNT; i++) uiValue[i] = uiRows[i].def;
  openPage(PAGE_S_HEAT); simRun(SEC(2)); for (int i = 0; i < UI_ROW_COUNT; i++) if (!strncmp(uiRows[i].code, "M710", 4)) uiValue[i] = UI_UNKNOWN;
  uiValue[rowOf("Cooling fan")] = 0; uiDirtyAll(); picture("list-missing"); layoutIs("S_HEAT", "not in this printer"); goHome();

  for (int i = 0; i < COUNT(codes); i++)
  {
    char name[40], code[4]; sprintf(code, "E%d", codes[i]); if (codes[i] == 8) { marlin.alive = false; simRun(SEC(17)); } uiShowProblem(codes[i], ""); simRun(300); CHECK(uiShows(PAGE_PROBLEM)); sprintf(name, "problem-%s", code);
    for (int light = 0; light < 2; light++) { char file[50]; uiSetTheme(light); uiDirtyAll(); sprintf(file, "kit-%s-%s", name, light ? "light" : "dark"); simPicture(file); checkPage(PAGE_PROBLEM); }
    uiSetTheme(false); uiDirtyAll(); layoutIs("PROBLEM", code); CHECK(shows(code)); uiHaltEnd(); if (uiShows(PAGE_PROBLEM) && canTap("OK")) tapText("OK"); if (codes[i] == 8) { marlin.alive = true; simRun(SEC(20)); } infoMenu.cur = 0; simRun(600);
  }
}

const TEST tests[] = {{"drawings", testDrawings}, {"pages", testPages}, {"without-files", testNoFiles}, {"printing", testPrinting}, {"kit", testKit}, {0}};
