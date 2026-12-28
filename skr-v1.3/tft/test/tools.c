#include "tools.h"

void uiSeenAll(void);  // ui.c, only with UI_TEST


int fails = 0;

//
// The page that is open
//

static SEEN seen[200];
static int seenCount;

static SEEN * add(int16_t x, int16_t y, int16_t w, int16_t h)
{
  if (seenCount == COUNT(seen)) { printf("FAIL more than %d things on one page\n", (int) COUNT(seen)); exit(1); }
  SEEN * s = &seen[seenCount++];
  *s = (SEEN) {x, y, w, h};
  return s;
}

void uiSeenText(int16_t x, int16_t y, int16_t w, int16_t h, const char * text)
{ // the real minus of uiNumberShow() is a "-" for the tests
  char * to = add(x, y, w, h)->text;

  for (int n = 0; *text && n < sizeof seen[0].text - 1; n++)
    if (!strncmp(text, "\xE2\x88\x92", 3)) { to[n] = '-'; text += 3; } else { to[n] = *text == '\n' ? ' ' : *text; text++; }
}

void uiSeenPicture(int16_t x, int16_t y, int16_t w, int16_t h) { add(x, y, w, h)->picture = true; }

// a text that ended with "..." because its place is too small
static char cutText[120];
void uiSeenCut(const char * text) { snprintf(cutText, sizeof cutText, "%s", text); }
const char * seenCut(void)
{
  cutText[0] = 0; uiDirtyAll(); simRun(300);
  return cutText;
}

void uiSeenButton(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, uint8_t kind)
{
  SEEN * s = add(x, y, w, h);
  s->id = id; s->pale = (kind & UI_OFF) != 0; s->yellow = (kind & UI_STYLE) == UI_SUN; s->button = true;
}

int seenAll(const SEEN ** list) { seenCount = 0; uiSeenAll(); if (list) *list = seen; return seenCount; }

static SEEN * findText(const char * text, bool part)
{
  seenAll(NULL);
  for (int i = 0; i < seenCount; i++)
    if (!seen[i].button && !seen[i].picture && (part ? strstr(seen[i].text, text) != NULL : !strcmp(seen[i].text, text))) return &seen[i];
  return NULL;
}

bool shows(const char * part) { return findText(part, true) != NULL; }

static SEEN * buttonAt(int x, int y)
{ // the last one lies on top
  SEEN * b = NULL;
  for (int i = 0; i < seenCount; i++)
    if (seen[i].button && x >= seen[i].x && x < seen[i].x + seen[i].w && y >= seen[i].y && y < seen[i].y + seen[i].h) b = &seen[i];
  return b;
}

static SEEN * buttonOf(const char * text)
{
  SEEN * t = findText(text, false);
  SEEN * b = t ? buttonAt(t->x + t->w / 2, t->y + t->h / 2) : NULL;

  for (int i = 0; t && !b && i < seenCount; i++)  // the same word may stand on the page too, like "Good" of FIRST
    if (!seen[i].button && !strcmp(seen[i].text, text)) b = buttonAt(seen[i].x + seen[i].w / 2, seen[i].y + seen[i].h / 2);
  return b;
}

bool canTap(const char * text) { SEEN * b = buttonOf(text); return b && !b->pale; }

static void listPage(void)
{
  printf("  on the page:");
  for (int i = 0; i < seenCount; i++) if (!seen[i].button && !seen[i].picture) printf(" [%s]", seen[i].text);
  printf("\n");
}

static void tapButton(SEEN * b, const char * what)
{
  if (!b || b->pale) { fails++; printf("FAIL %s \"%s\"\n", b ? "pale button" : "no button", what); listPage(); return; }
  simTouch(b->x + b->w / 2, b->y + b->h / 2);
}

void tapText(const char * text) { tapButton(buttonOf(text), text); }

void tapId(uint8_t id)
{
  char what[20];
  SEEN * b = NULL;

  sprintf(what, "number %d", id);
  seenAll(NULL);
  for (int i = 0; i < seenCount; i++) if (seen[i].button && seen[i].id == id) b = &seen[i];
  tapButton(b, what);
}

void tapRow(const char * name)
{ // the arrow "down" of a list is at 408, 206, see 4.3
  for (int i = 0; i < 12 && !buttonOf(name); i++)
  {
    SEEN * down = buttonAt(436, 255);
    if (!down || down->pale) break;
    simTouch(436, 255);
  }
  tapText(name);
}

void tapBack(void) { seenAll(NULL); tapButton(buttonAt(36, 28), "arrow back"); }

void pressCrosses(void)
{
  static const int at[4][2] = {{40, 40}, {440, 40}, {440, 280}, {240, 160}};  // TS_Calibrate(), and its check in the middle
  for (int i = 0; i < 4; i++) simTouch(at[i][0], at[i][1]);
  simRun(1500);
}

void touchFast(int x, int y) { simPress(x, y, 60, 60); }

const char * uiKeyRow(uint8_t layer, uint8_t row);  // ui_keys.c
static bool hasKey(char c) { const SEEN * s; int n = seenAll(&s); for (int i = 0; i < n; i++) if (s[i].button && s[i].id == (uint8_t) c) return true; return false; }
void typeText(const char * text)  // on the keyboard, with the keys for the other letters and signs
{
  for (; *text; text++)
  {
    int want = 0, now = hasKey('q') ? 0 : hasKey('Q') ? 1 : hasKey('1') ? 2 : hasKey('$') ? 3 : -1;
    if (now < 0) { fails++; printf("FAIL no keyboard for \"%s\"\n", text); return; }
    for (int l = 0; l < 4; l++) for (int r = 0; r < 3; r++) if (strchr(uiKeyRow(l, r), *text)) want = l;
    if (!hasKey(*text) && now / 2 != want / 2) { tapId(4); now = want / 2 * 2; }
    if (!hasKey(*text) && now != want) tapId(3);
    tapId(*text);
  }
}

void simPicture(const char * name) { simRun(100); simSavePicture(name); }

void putPicture(const char * file, uint32_t key, char size)
{ // the form is in PI.md, section 7
  char path[60]; uint8_t d[16384], slot = uiPicOldest(), alpha[15]; uint16_t color[15];

  sprintf(path, "files/%s", file);
  FILE * f = fopen(path, "rb"); if (!f) { printf("FAIL no picture %s\n", path); exit(1); }
  int n = fread(d, 1, sizeof d, f), c = d[3], k = 4 + 3 * c, left = d[1] * d[2]; bool good; fclose(f);

  for (int i = 0; i < c; i++) { color[i] = d[4 + 3 * i] << 8 | d[5 + 3 * i]; alpha[i] = d[6 + 3 * i]; }
  for (int i = 0; i < 4; i++) uiPicErase(slot, i);
  good = uiPicBegin(slot, key, size, d[1], d[2], color, alpha, c);
  while (good && left > 0 && k < n)
  {
    int run = 1, one = d[0] == 1 ? d[k] >> 4 : left & 1 ? d[k] & 15 : d[k] >> 4;
    if (d[0] == 1) { run = (d[k] & 15) + 1; if (run == 16) run = 16 + d[++k]; k++; } else if (left & 1) k++;
    good = uiPicRun(one, run); left -= run;
  }
  if (!good || !uiPicEnd()) { fails++; printf("FAIL %s does not go into the flash\n", file); }
}

static const struct { const char * name, * pack; void (* fn)(void); } pages[PAGE_COUNT] = {
  #define X(name, title, level, rule, pack) [PAGE_##name] = {#name, #pack, page_##name},
    #include "ui_pagelist.inc"
  #undef X
};

const char * pageName(uint8_t page) { return pages[page].name; }
const char * pagePack(uint8_t page) { return pages[page].pack; }

void goHome(void) { infoMenu.cur = 0; simRun(500); }

static void (* directFn)(void);
static void directMenu(void) { CLOSE_MENU(); directFn(); }
void direct(void (* fn)(void)) { directFn = fn; if (infoMenu.cur >= MAX_MENU_DEPTH - 1) infoMenu.cur = 0; OPEN_MENU(directMenu); simRun(520); }

static uint8_t wanted;
static void openWanted(void) { uiOpen(wanted); }

bool pageOpen(uint8_t page)
{
  if (uiShows(page)) return true;
  for (int i = 0; i < PAGE_COUNT; i++) if (uiShows(i)) return false;
  return uiInStack(page) && !(boxOpen() && shows("OK"));
}

void openPage(uint8_t page)
{
  wanted = page;
  direct(openWanted);
  if (boxOpen() && shows("This part is for your helper")) boxYes();
}

//
// Questions and messages
//

bool boxOpen(void) { return uiBoxShows(); }
static void needBox(void) { if (!boxOpen()) { fails++; printf("FAIL no question is open\n"); } }
void boxYes(void) { needBox(); if (boxOpen()) tapId(1); }
void boxNo(void)  { needBox(); if (boxOpen()) tapId(3); }
void boxOk(void)  { needBox(); if (boxOpen()) { CHECK(shows("OK")); tapId(3); } }

//
// The page and its drawing. run.py copies design/layouts.txt, made by layouts.py
//

static bool near(int a, int b) { return a - b <= 2 && b - a <= 2; }

void layoutIs(const char * page, const char * state)
{
  FILE * f = fopen("layouts.txt", "r");
  char line[200], name[80], one[4], text[130]; bool mine = false, found = false, used[COUNT(seen)] = {0};
  int x, y, w, h, before = fails;

  if (!f) { fails++; printf("FAIL there is no layouts.txt\n"); return; }
  snprintf(name, sizeof name, "= %s|%s\n", page, state);
  simRun(100); seenAll(NULL);

  while (fgets(line, sizeof line, f))
  {
    if (line[0] == '=') { mine = !strcmp(line, name); found |= mine; continue; }
    text[0] = 0;
    if (!mine || sscanf(line, "%1s %d %d %d %d %129[^\n]", one, &x, &y, &w, &h, text) < 5) continue;

    bool have = false;

    for (int i = 0; i < seenCount && !have; i++)
    {
      SEEN * s = &seen[i];

      if (used[i] || s->picture || s->button != (one[0] == 'b')) continue;
      if (one[0] == 'b') have = near(s->x, x) && near(s->y, y) && near(s->w, w) && near(s->h, h);
      else
      { // a number may be another one: then only the line and the place have to be the same
        bool number = strpbrk(text, "0123456789") != NULL;
        int n = strlen(text); if (n > 3 && !strcmp(text + n - 3, "...")) { if (!strncmp(text, s->text, n - 3)) strcpy(text, s->text); }  // the program cuts it while it draws

        have = near(s->y + s->h * 3 / 4, y) && near(s->h, h) && (number ? s->x < x + w && x < s->x + s->w : near(s->x, x) && !strcmp(s->text, text));
      }
      used[i] |= have;
    }

    if (have && one[0] == 'b' && text[0] && !strpbrk(text, "0123456789")) have = buttonAt(x + w / 2, y + h / 2) == buttonOf(text);
    if (!have) { fails++; printf("FAIL %s %s: not as in layouts.py: %s", page, state, line); }
  }
  fclose(f);

  if (!found) { fails++; printf("FAIL layouts.py has no drawing \"%s\" \"%s\"\n", page, state); return; }
  for (int i = 0; i < seenCount; i++)
  { // the other way round: nothing on the page that is not in the drawing
    SEEN * s = &seen[i], * b = buttonAt(s->x + s->w / 2, s->y + s->h / 2);

    if (used[i] || s->picture || (s->button ? s->id >= UI_ID_HEAD : !s->text[0] || (b && b != s && b->y >= 56))) continue;
    if (!s->button && s->y < 56 && s->x > 298) continue;  // clock
    if (!strcmp(page, "MAP") && s->x < 262 && s->y > 56) continue;  // the numbers of the bed map
    fails++; printf("FAIL %s %s: not in layouts.py: %s %d %d %d %d %s\n", page, state, s->button ? "button" : "text", s->x, s->button ? s->y : s->y + s->h * 3 / 4, s->w, s->h, s->text);
  }
  if (fails == before) printf("DRAWING %s|%s\n", page, state); else listPage();
}

// Opens a page only to look if it opens here, and goes back. Nothing happens if it is on top already
bool ready(uint8_t page)
{
  if (pageOpen(page)) return true;

  uint8_t depth = infoMenu.cur;

  openPage(page);
  if (!pageOpen(page)) { printf("FAIL %s does not open here\n", pages[page].name); fails++; return false; }

  infoMenu.cur = depth;
  simRun(200);
  return true;
}

//
// Daily work
//

void boot(void)
{
  if (pi.state == NULL) pi = (SIM_PI){.alive = true, .state = "IDLE", .joinResult = "OK", .joinTime = 6000, .apCount = 10};
  simRun(SEC(8));
  CHECK(infoHost.connected);
  CHECK(uiShows(PAGE_HOME));
}

const char * printFile = "U:test.gcode";

static const char * testName = "";

FILE * newFile(const char * name)
{ // the tests run at the same time, so each one has its own files
  static char stick[100];
  char path[100];

  snprintf(stick, sizeof stick, "U:%s-%s", testName, name); printFile = stick;
  snprintf(path, sizeof path, "files/%s", stick + 2);
  FILE * f = fopen(path, "wb");
  if (!f) { printf("FAIL cannot write %s\n", path); exit(1); }
  return f;
}

void writeFile(const char * name, int lines, int m0At)
{
  FILE * f = newFile(name);
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n");
  for (int i = 0; i < lines; i++) { if (i == m0At) fprintf(f, "M0\n"); fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i); }
  fclose(f);
}

bool printPage(void) { return uiShows(PAGE_PRINT) || uiShows(PAGE_WARM) || uiShows(PAGE_FIRST) || uiShows(PAGE_PAUSED); }

void startOwnPrint(void)
{ // the way through the list of the stick has its own test in test_print.c
  strcpy(infoFile.path, printFile); infoFile.source = FS_TFT_USB;
  direct(startPrinting);
  simRun(SEC(2));
  CHECK(isPrintingFromTFT() && printPage());
}

void startRemotePrint(void)
{
  marlinFromHost("M104 S210"); marlinFromHost("M140 S60"); marlin.nozzle = 210; marlin.bed = 60;
  octoPrinting = true;
  marlinFromHost("M118 P0 A1 action:print_start");
  simRun(SEC(3));
  CHECK(isPrintingFromRemoteHost() && printPage());
}

static uint8_t printPageNow(void) { static const uint8_t p[] = {PAGE_PRINT, PAGE_WARM, PAGE_FIRST, PAGE_PAUSED}; for (int i = 0; i < 4; i++) if (uiShows(p[i])) return p[i]; return PAGE_COUNT; }

void pressStop(void)
{
  uint8_t page = printPageNow();

  if (page == PAGE_COUNT) { fails++; printf("FAIL Stop: no page of a print is open\n"); return; }
  if (!ready(page)) { direct(abortPrint); return; }
  tapText("Stop"); CHECK(uiShows(PAGE_STOPASK));
  if (!ready(PAGE_STOPASK)) { CLOSE_MENU(); simRun(200); direct(abortPrint); return; }
  simPicture("stop-question");
  tapText("Stop it");
}

void toPrint(void)
{
  for (int i = 0; i < 2000 && !uiShows(PAGE_PRINT); i++) { if (uiShows(PAGE_FIRST)) tapText("Good"); else simRun(200); }
  CHECK(uiShows(PAGE_PRINT));
}

static void pauseOrGoOn(void)
{ // what the button does
  if (!getHostDialog() && !getPrintRunout()) pausePrint(!isPaused(), PAUSE_NORMAL);
}

void pressPause(void)
{
  uint8_t page = printPageNow();

  if (page == PAGE_COUNT) { fails++; printf("FAIL Pause: no page of a print is open\n"); return; }
  if (!ready(page)) { direct(pauseOrGoOn); return; }
  if (page == PAGE_WARM) { direct(pauseOrGoOn); return; }  // it has no Pause: as if the file or OctoPrint pauses
  if (page == PAGE_FIRST) tapText("Good");

  const char * label = isPaused() ? "Go on" : "Pause";
  if (canTap(label)) tapText(label);  // pale while the print cannot be paused: then nothing happens, as before
}

void runUntil(const char * command) { for (int i = 0; i < 30000 && !marlinSaw(command); i++) simRun(20); CHECK(marlinSaw(command)); }

int main(void)
{
  int argc = __argc;
  char ** argv = __argv;

  setvbuf(stdout, NULL, _IONBF, 0);
  for (const TEST * t = tests; t->name; t++)
  {
    if (argc > 1 && !strcmp(argv[1], "list")) puts(t->name);
    else if (argc > 1 && !strcmp(argv[1], t->name)) { testName = t->name; simStart(t->fn); printf("%u s simulated, %d failed\n", OS_GetTimeMs() / 1000, fails); exit(fails != 0); }
  }
  return 0;
}

// ui_dialog.c calls it when something waits for an answer where nothing may wait, N15. A test that wants this sets the flag before
bool wrongPlaceExpected = false;
int wrongPlaces = 0;
void simWrongPlace(const char * what)
{
  wrongPlaces++;
  if (!wrongPlaceExpected) { printf("FAIL %s is called where nothing may wait\n", what); exit(1); }
}

bool notice(const char * part) { return strstr(uiNoticeText(), part) != NULL; }
