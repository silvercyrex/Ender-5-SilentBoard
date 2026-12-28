// Point 4 of coverage.py: every row, action and button of design/pages.py must really be on its page, and a tap on it must do something.
// The list is cover.txt, made by coverage.py. What is missing on the page of a package that is not finished yet is listed as "waiting"
#include "tools.h"
#include "ui_inside.h"

const char * uiNoticeText(void);  // ui.c, only for tests

typedef struct { char rule, pack[4], state[8], page[12], kind[10], name[40], code[200], flags[60]; } LINE;
static LINE lines[260]; static int lineCount;

static void readLines(void)
{
  FILE * f = fopen("cover.txt", "rb"); char t[600];
  if (!f) { printf("FAIL cover.txt is not there\n"); exit(1); }
  while (fgets(t, sizeof t, f) && lineCount < COUNT(lines))
  {
    LINE * l = &lines[lineCount++]; char * at[8] = {t}; int n = 1;
    for (char * p = t; *p; p++) if (*p == '|' && n < 8) { *p = 0; at[n++] = p + 1; } else if (*p == '\n') *p = 0;
    if (n < 8) { printf("FAIL cover.txt: %s\n", t); exit(1); }
    l->rule = at[0][0]; snprintf(l->pack, 4, "%s", at[1]); snprintf(l->state, 8, "%s", at[2]); snprintf(l->page, 12, "%s", at[3]); snprintf(l->kind, 10, "%s", at[4]);
    snprintf(l->name, 40, "%s", at[5]); snprintf(l->code, 200, "%s", at[6]); snprintf(l->flags, 60, "%s", at[7]);
  }
  fclose(f);
}

static int pageOf(const char * name) { for (int p = 0; p < PAGE_COUNT; p++) if (!strcmp(pageName(p), name)) return p; return -1; }

static int found, waiting, missing;
static void lost(const LINE * l, const char * why)
{
  if (!strcmp(l->state, "ready")) { fails++; missing++; printf("FAIL %s %s: %s \"%s\" %s\n", l->pack, l->page, l->kind, l->name[0] ? l->name : l->code, why); }
  else { waiting++; printf("WAITING %s %s %s \"%s\"\n", l->pack, l->page, l->kind, l->name[0] ? l->name : l->code); }
}

static bool firstPage(int page)  // of a list, from the beginning
{
  uiListForget(); goHome(); openPage(page); simRun(300);
  if (boxOpen() && shows("Keep your changes?")) { tapText("Undo"); simRun(2000); openPage(page); simRun(300); }  // this test has changed something on the page before
  return pageOpen(page);
}

static bool find(const char * name)
{ // the arrow "down" of a list is where tapRow() has it
  for (int i = 0; i < 8; i++)
  {
    const SEEN * s; int n = seenAll(&s); bool more = false;
    for (int k = 0; k < n; k++) if (!s[k].button && !strcmp(s[k].text, name)) return true;
    for (int k = 0; k < n; k++) if (s[k].button && !s[k].pale && 436 >= s[k].x && 436 < s[k].x + s[k].w && 255 >= s[k].y && 255 < s[k].y + s[k].h) more = true;
    if (!more) return false;
    simTouch(436, 255);
  }
  return false;
}

static void tapLine(const LINE * l)
{
  bool locked = strchr(strchr(l->flags, ' ') ? strrchr(l->flags, ' ') : "", 'L') != NULL && !strcmp(l->kind, "row");
  void (* before)(void) = infoMenu.menu[infoMenu.cur]; uint8_t depth = infoMenu.cur;
  int32_t value = !strcmp(l->kind, "row") ? uiValue[uiRow(l->code)] : 0;

  if (!strcmp(l->page, "BRIGHT"))
  { // two lines with minus and plus. The name itself is not a button
    tapId(strcmp(l->name, "Now") ? 5 : 3);
    if (uiValue[uiRow(l->code)] == value) { fails++; printf("FAIL %s \"%s\": plus changes nothing\n", l->page, l->name); }
    return;
  }
  if (!canTap(l->name) && canTap("Type it")) { tapText("Type it"); if (!shows("Normal")) { fails++; printf("FAIL %s: no editor behind \"Type it\"\n", l->page); } return; }  // HEIGHT: a page for one value
  if (!canTap(l->name)) { if (!locked) { fails++; printf("FAIL %s \"%s\" cannot be tapped\n", l->page, l->name); } return; }
  marlinLogClear(); tapText(l->name);
  if (boxOpen()) { if (shows("Emergency stop") || shows("Stop everything")) { boxNo(); return; } if (!strcmp(l->kind, "row")) { boxYes(); simRun(200); } }
  if (!strcmp(l->code, "BTT touch calibration") || !strcmp(l->code, "@rotated_ui")) pressCrosses();
  simRun(600);

  bool elsewhere = infoMenu.menu[infoMenu.cur] != before || infoMenu.cur != depth || boxOpen();
  bool did = elsewhere || marlinLog()[0] || uiNoticeText()[0] || locked;
  const char * opens = strstr(l->code, "opens ");

  if (!strcmp(l->kind, "action") && opens)
  {
    char name[12]; sscanf(opens + 6, "%11[A-Z0-9_]", name); int to = pageOf(name);
    if (to >= 0 && !uiShows(to)) { fails++; printf("FAIL %s \"%s\" does not open %s\n", l->page, l->name, name); }
  }
  else if (!strcmp(l->kind, "row") && elsewhere && !boxOpen() && !shows(l->name) && !locked) { fails++; printf("FAIL %s \"%s\": the editor shows something else\n", l->page, l->name); }
  else if (!did && l->code[0] != '@') { fails++; printf("FAIL %s \"%s\": a tap does nothing\n", l->page, l->name); }
  else if (!did && uiValue[uiRow(l->code)] == value) { fails++; printf("FAIL %s \"%s\": a tap changes nothing\n", l->page, l->name); }
}

static void cover(char rule)
{
  char last[12] = ""; int page = -1; bool open = false;

  for (int i = 0; i < lineCount; i++)
  {
    const LINE * l = &lines[i];
    if ((rule == 'n') != (l->rule == 'y' || l->rule == 'n') || (rule != 'n' && l->rule != rule)) continue;
    if (strcmp(last, l->page)) { strcpy(last, l->page); page = pageOf(l->page); open = page >= 0 && firstPage(page); }
    if (page < 0) { fails++; printf("FAIL there is no page %s\n", l->page); continue; }
    if (!open) { lost(l, "page does not open"); continue; }
    if (!l->name[0]) { found++; continue; }  // "cards", "lines": there is no word to look for
    if (!pageOpen(page) && !firstPage(page)) { lost(l, "page does not open again"); continue; }
    if (!find(l->name) && !(firstPage(page) && find(l->name))) { lost(l, "is not on the page"); continue; }
    found++;
    if (rule == 'n' && strcmp(l->kind, "control")) { tapLine(l); while (boxOpen()) boxNo(); if (!pageOpen(page)) firstPage(page); }
  }
  printf("COVER %c: %d there, %d waiting, %d missing\n", rule, found, waiting, missing);
}

static void testNormal(void)  { readLines(); boot(); marlin.homed = true; cover('n'); }
static void testPrint(void)   { readLines(); boot(); startRemotePrint(); octoFeed = 300; toPrint(); cover('o'); }
static void testPause(void)   { readLines(); boot(); startRemotePrint(); octoFeed = 6000; marlinFromHost("M118 P1 A1 action:pause"); for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1)); cover('p'); }

const TEST tests[] = {{"normal", testNormal}, {"printing", testPrint}, {"paused", testPause}, {0}};
