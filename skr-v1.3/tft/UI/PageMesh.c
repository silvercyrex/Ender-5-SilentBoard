// The bed map: look at it, measure it, change points, keep several of them, print a test. See design/parts/6.md, 6.2
#include "PageBed.h"
#include "ui_frame.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "includes.h"

static uint32_t now(void) { return OS_GetTimeMs(); }
static bool starts(const char * s, const char * with) { return strncmp(s, with, strlen(with)) == 0; }

//
// The jobs. One job is one word, each letter a command
//

// The bed map was in use before: 1 or 0. Homing switches it on by itself, and G30 off, so every job here asks for it in its first step.
// What the page has read before does not count: a busy printer has not answered yet, and somebody else may have changed it.
// UI_UNKNOWN: nothing has moved yet, so nothing has to be put back
int32_t mapOn = UI_UNKNOWN;

static int32_t * mapUse(void) { return &uiValue[uiRow("M420 S")]; }

static const char * mapBack(void) { return mapOn == UI_UNKNOWN ? NULL : mapOn ? "M420 S1" : "M420 S0"; }

void bedBusy(void) { uiNotice(I_INFO_28, C_SUN, "The printer is busy. Try again."); }

int32_t bedValue;
int16_t bedCorner[4];

static struct
{
  const BED_JOB * job;
  const char * plan;
  int8_t slot;                  // place of the map before the job, -1: none
  int16_t nozzle, bed;
  uint16_t count, all;          // points that were tapped
  uint8_t errors;
  bool warm, forever, told;     // warm: it waits for the heat. forever: until Stop
  uint32_t since;               // the first point
  uint8_t note[sizeof(uiPrefs.slotWorked[0])];
  int16_t corner[4];            // of the map before it is tilted
  char command[44];
} b;

static bool gaps;  // mapRange(): some points have no value

// highest minus lowest point, 0.001 mm. -1: there is no map
static int32_t mapRange(void)
{
  const int16_t * z = (const int16_t *) uiMesh();
  int32_t low = INT16_MAX, high = INT16_MIN;

  gaps = false;
  for (uint8_t k = 0; z && k < 100; k++)
  {
    int16_t v = z[k];

    if (v == UI_NOPOINT) { gaps = true; continue; }
    low = MIN(low, v);
    high = MAX(high, v);
  }

  return high < low ? -1 : high - low;
}

static int16_t mapCorner(uint8_t k) { return uiMesh() ? uiMesh()[k & 1 ? 9 : 0][k & 2 ? 9 : 0] : 0; }

static const char * bedFail(const char * title, const char * text)
{
  uiTell(I_WARN_38, title, text);
  uiJobFail();
  return NULL;
}

// which points were worked out: from the place of a map, or back to it. Not inline, because the compiler writes such a copy out each time
static void __attribute__((noinline)) noteCopy(uint8_t slot, bool back)
{
  uint8_t * note = uiPrefs.slotWorked[slot];

  memcpy(back ? note : b.note, back ? b.note : note, sizeof(b.note));
}

static UI_JOB w;

static const char * bedNext(uint8_t i)
{
  // the letter and its command. One text without a list of pointers: that is smaller
  static const char commands[] = "HG28\0" "TG29 T1\0" "AG29 A\0" "3G29 P3\0" "MM500\0" "KG27 P2\0" "OM84\0" "pM402 R1\0" "9G90\0" "zG1 Z5 F300\0" "uG1 Z10 F300\0"
    "dG1 Z2 F120\0" "PG1 Z0 F120\0" "FM420 S0\0" "rM280 P0 S160\0" "sM280 P0 S120\0";
  static char line[20];
  char c = b.plan[i];
  const char * simple = commands;
  int8_t slot;

  if (i == 1 && b.plan[0] == '?')
  {
    mapOn = *mapUse();
    if (mapOn == UI_UNKNOWN) return bedFail("That did not work", "The printer did not answer. Nothing has moved.");
    b.slot = uiMeshSlot();
    noteCopy(MAX(b.slot, 0), false);
  }
  slot = MAX(b.slot, 0);  // without one Marlin takes the first

  if (b.warm)
  {
    if (uiWarmState() != UI_WARM_READY) return bedFail("It did not get warm", "Try again.");
    b.warm = false;
    w.text = b.job->text;
  }

  switch (c)
  {
    case '?': mapOn = *mapUse() = UI_UNKNOWN; return "M503";
    case 'W':  // bedMore() waits for the heat
      uiWarm(b.nozzle, b.bed);
      b.warm = true;
      w.text = "It gets warm first. Do not touch it.";
      return "G90";
    case 'h': return uiHomed() ? "G90" : "G28";
    case 'b': return mapRange() >= 0 && !gaps ? "M420 S1" : "G90";
    case 'm':
    case 'A':
      if (mapRange() < 0) return bedFail("There is no map here", "Measure the bed first.");
      if (c == 'm') return "G90";
      if (gaps) return bedFail("The map has gaps", "Measure them or fill them.");
      break;
    case 'C':
      for (uint8_t k = 0; k < 4; k++) b.corner[k] = mapCorner(k);
      if (starts(b.command, "G26")) w.progress = NULL;  // it does not tell how far it is: the time so far is shown
      return b.command;
    case 'N': uiMeshNote(slot); return "G29 P3";  // the points that the sensor did not reach
    case 'B': return mapBack();
    case 'L':
      noteCopy(slot, true);
      uiPrefsChanged();
      if (b.slot < 0) return "G29 P0";
      // fall through
    case 'S': snprintf(line, sizeof(line), "G29 %c%d", c, slot); return line;
    case 'x':
    case '5': case '6': case '7': case '8':
    {
      uint8_t k = (c == 'x') ? 4 : c - '5';

      b.all = 4;
      if (b.count < k)
      { // Marlin only says "Z Probe Past Bed" and goes on. Without this the corner would look good
        char text[90];

        snprintf(text, sizeof(text), "%s: the sensor does not reach it. Is its place on the page Sensor right?", cornerName[k - 1]);
        return bedFail("One corner is missing", text);
      }
      if (k == 4) return "G90";
      snprintf(line, sizeof(line), "G30 X%d Y%d", corner[k][0], corner[k][1]);
      return line;
    }
  }

  b.forever = (c == 's');
  while (*simple && *simple != c) simple += strlen(simple) + 1;
  return *simple ? simple + 1 : NULL;
}

static bool bedMore(void) { return b.forever || (b.warm && uiWarmState() == UI_WARM_WAITS); }

// ": 0.0118" -> 12
static int32_t thousandths(const char * s)
{
  float v = (float) strtod((char *) strchr(s, ':') + 1, NULL) * 1000;

  return v + (v < 0 ? -0.5f : 0.5f);
}

// "Probing mesh point 12/100.", "Tilting mesh (1/3)", "3 of 10: z: 0.001"
static bool bedLine(const char * s)
{
  if (starts(s, "Error:Probing Failed"))
  {
    if (++b.errors <= 5) return true;  // the point stays empty and is worked out
    uiShowProblem(5, "");
    return false;
  }

  if (starts(s, "Probing mesh") || starts(s, "Tilting mesh") || (*s <= '9' && strstr(s, " of ")))
  {
    char * end;

    b.count = strtol(s + strcspn(s, "0123456789"), &end, 10);
    b.all = strtol(end + strcspn(end, "0123456789"), NULL, 10);
    if (b.count <= 1) b.since = now();
  }

  if (starts(s, "Bed X:") && b.count < 4) bedCorner[b.count++] = thousandths(strstr(s, "Z:"));  // "Bed X:50.00 Y:50.00 Z:-0.040"

  if (starts(s, "Mean Mesh Height: ") || (b.command[0] == 'M' && starts(s, "Standard Deviation: ")))
    bedValue = thousandths(s);

  if (s[0] != '?' && !strstr(s, "Error") && !strstr(s, "Could not") && !strstr(s, "Unknown command")) return true;
  if (!b.told && b.job->back) uiTell(I_WARN_38, "That did not work", "The printer could not do it. Everything is put back as it was.");
  b.told = true;
  return false;
}

static void bedProgress(char * text, uint8_t size)
{
  text[0] = '\0';

  if (b.warm)
  { // the one that is late
    bool bed = heatGetCurrentTemp(BED) < b.bed - 2;

    snprintf(text, size, "%d\xC2\xB0 of %d\xC2\xB0", heatGetCurrentTemp(bed ? BED : NOZZLE0), bed ? b.bed : b.nozzle > 0 ? b.nozzle : b.bed);
  }
  else if (b.all)
    snprintf(text, size, b.count > 3 && b.all > 4 ? "%d of %d, %d min left" : "%d of %d", b.count, b.all, (int) ((now() - b.since) / MAX(b.count - 1, 1) * (b.all - b.count) / 60000) + 1);
}

void bedArt(void) { uiArtMeasuring(16, 56, b.count, b.all); }

static void bedEnd(uint8_t how)
{
  const BED_JOB * j = b.job;

  uiWarmEnd(how <= UI_END_FAILED);
  if (j->done) j->done(how);
  if (j->back && (how == UI_END_STOPPED || how == UI_END_FAILED) && (mapOn != UI_UNKNOWN || j->plan[0] != '?')) bedBack(j->back);
}

static UI_JOB w = {NULL, NULL, bedNext, bedLine, bedMore, bedEnd};  // the rest comes from the BED_JOB

bool bedStart(const BED_JOB * j, const char * command, int16_t nozzle, int16_t bed)
{
  bool noStop = (j->plan[0] == '!');

  if (uiJobRuns()) { bedBusy(); return false; }

  strcpy(b.command, command);
  b.nozzle = nozzle;
  b.bed = bed;
  b.job = j;
  b.plan = j->plan + noStop;
  b.count = b.all = b.errors = 0;
  b.warm = b.forever = b.told = false;
  if (b.plan[0] == '?') mapOn = UI_UNKNOWN;
  w.title = j->title;
  w.text = j->text;
  w.stop = noStop ? UI_STOP_NEVER : UI_STOP_MOVE;
  w.progress = bedProgress;
  w.draw = j->draw;
  if (uiJobStart(&w)) return true;
  bedBusy();
  return false;
}

// before each job with an "L" the person has saved or undone everything else: so nothing is changed any more
static void backDone(uint8_t how) { if (how == UI_END_DONE && strchr(b.plan, 'L')) uiUnsaved = uiMapChanged = false; }

void bedBack(const char * plan)
{
  static BED_JOB back = {"One moment", "Everything is put back as it was.", NULL, NULL, NULL, backDone};

  back.plan = plan;
  bedStart(&back, "", -1, -1);
}

void bedTell(UI_ICON icon, const char * title, const char * format, int32_t value)
{
  char text[90], n[16];

  uiNumberShow(n, sizeof(n), value, 3, "mm");
  snprintf(text, sizeof(text), format, n);
  uiTell(icon, title, text);
}

UI_ANSWER bedEmpty(const char * text, const char * other, const char * go)
{
  return uiAsk(&(UI_ASK) {"Is the bed empty?", text, "Not yet", other, go, UI_PANEL, I_NONE});
}

static bool __attribute__((noinline)) deleteAsk(const char * question, const char * text)
{
  return uiAsk(&(UI_ASK) {question, text, "Delete", NULL, "Keep it", UI_REDBUTTON, I_TRASH_38}) == UI_ASK_LEFT;
}

//
// Heat for the map: a bed has another shape when it is warm
//

static struct { int8_t kind; int16_t nozzle, bed; } heat;  // kind -1: other heat

static bool heatPad(const char * title, int32_t max, int32_t * value) { return uiPad(title, "\xC2\xB0", 0, 0, max, false, value); }

static void heatOther(void)
{
  char name[3][20];
  const char * items[4] = {name[0], name[1], name[2], "Other heat"};
  int32_t bed = heat.bed, nozzle = 0;

  for (uint8_t i = 0; i < 3; i++) snprintf(name[i], sizeof(name[i]), "%s, %d\xC2\xB0", uiPrefs.kind[i].name, uiPrefs.kind[i].bed);

  int8_t i = uiSheet("Heat for the map", items, 4, heat.kind < 0 ? 3 : heat.kind);

  if (i < 0) return;
  if (i < 3) { heat.bed = uiPrefs.kind[i].bed; heat.nozzle = -1; heat.kind = i; return; }
  if (!heatPad("Heat of the bed", FRAME_MAX_BED, &bed) || !heatPad("Nozzle at the same time", 200, &nozzle)) return;
  heat.bed = bed;
  heat.nozzle = nozzle ? nozzle : -1;
  heat.kind = -1;
}

// asks if the bed is empty and how warm it shall be. what: "The sensor taps 100 places."
static bool heatAsk(const char * what)
{
  heat.kind = MAX(uiPrefs.kindIn, 0);
  heat.bed = uiPrefs.kind[heat.kind].bed;
  heat.nozzle = -1;

  for (;;)
  {
    char text[120];
    bool known = heat.kind >= 0;
    UI_ANSWER a;

    snprintf(text, sizeof(text), "%s The bed is heated %s%s%s%d\xC2\xB0.", what, known ? "for " : "", known ? uiPrefs.kind[heat.kind].name : "to", known ? ", " : " ", heat.bed);
    a = bedEmpty(text, "Other", "Measure");
    if (a != UI_ASK_MIDDLE) return a == UI_ASK_RIGHT && uiSettleChanges();  // N6. And Stop brings the stored map back: nothing may be lost
    heatOther();
  }
}

static void measured(uint8_t how)
{
  char * name = uiPrefs.slotName[MAX(b.slot, 0)];

  if (how != UI_END_DONE) return;

  if (!name[0] && heat.kind >= 0) strcpy(name, uiPrefs.kind[heat.kind].name);
  uiPrefsChanged();
  if (strchr(b.job->plan, 'O')) uiTell(I_NONE, "The map is done and saved", "The heat is off.");
  else uiNotice(I_CHECK_28, C_ICE, "Saved");
}

#define TAPS "A small pin taps the bed. Keep your hands out."
#define PLAN "?WHCTN33TASMK"

static void measure(const char * command, const char * what, bool alone)
{
  static BED_JOB job = {"Measuring the bed", TAPS, NULL, "!LBp", bedArt, measured};

  if (!heatAsk(what)) return;
  job.plan = alone ? PLAN "O" : PLAN;
  bedStart(&job, command, heat.nozzle, heat.bed);
}

#define ALL_POINTS "The sensor taps 100 places. About 12 minutes."

//
// BED and MAP
//

void page_BED(void)
{
  static const UI_TILE tiles[8] = {{PAGE_MAP, I_GRID_38}, {PAGE_SCREWS, I_SCREW_38}, {PAGE_SENSOR, I_SENSOR_38}, {PAGE_MESHTEST, I_CIRCLES_38},
                                   {PAGE_POINTS, I_POINT_38}, {PAGE_SLOTS, I_LAYERS_38}, {PAGE_MAPTOOLS, I_HELP_38}, {PAGE_MAPSET, I_TUNE_38}};
  uiHub(PAGE_BED, tiles);
}

static uint32_t meshAsk = 0;  // when the map must be read again, after points were changed

static void mapRun(const UI_PAGE * page)
{
  uiRead(PAGE_MAPSET);  // is it in use, and its place
  uiMeshRead();
  uiRun(page);
  uiReadEnd();
}

// Paints the page again when the map is another one. Its ten lines come one after the other: only when nothing has changed since the last round
static void mapTick(void)
{
  static uint32_t last, seen;
  static bool unsaved;
  const int16_t * z = (const int16_t *) uiMesh();
  uint32_t sum = (uint32_t) *mapUse() * 16 + uiMeshSlot();

  for (uint8_t k = 0; z && k < 100; k++) sum = sum * 31 + (uint16_t) z[k] + 1;
  if (sum == last && sum != seen) { seen = sum; uiDirtyAll(); }
  last = sum;

  if (unsaved && !uiUnsaved) meshAsk = now();  // Undo
  unsaved = uiUnsaved;
  if (meshAsk && (int32_t) (now() - meshAsk) >= 0) { meshAsk = 0; uiMeshRead(); }
}

enum { MAP_BACK = 1, MAP_SCREWS, MAP_MEASURE };

static void mapPaint(void)
{
  int32_t range = mapRange();
  bool flat = range <= 300;
  char t[24] = "...";

  if (range >= 0) snprintf(t, sizeof(t), "Map %d, %s", MAX(uiMeshSlot(), 0) + 1, *mapUse() == 1 ? "in use" : "off");
  else if (uiMesh()) strcpy(t, "No map");
  if (uiUnsaved) uiHead(MAP_BACK, "Bed map", true); else uiHeadText(MAP_BACK, "Bed map", t);

  uiMap(16, 56, 5, 46, 4, range < 0 ? NULL : uiMesh(), -1, -1);
  uiPut(MAP_MEASURE, UI_AT(286, 240, 178, 64), UI_SUN, range < 0 ? "Measure" : "Measure again");

  if (range < 0)
  {
    uiSay(UI_AT(286, 100, 178, 0), UI_AS(UI_LEFT, F_BODY_B, C_TEXT), uiMesh() ? "Not measured yet" : t);
    return;
  }

  uiIcon(286, 60, flat ? I_CHECK_28 : I_WARN_28, flat ? C_ICE : C_HOT);
  uiSay(UI_AT(324, 87, 140, 0), UI_AS(UI_LEFT, F_H2, C_TEXT), flat ? "Flat" : "Not flat");
  uiNumberShow(t, sizeof(t), (range + 5) / 10, 2, "mm");
  uiSay(UI_AT(286, 120, 178, 0), UI_AS(UI_LEFT, F_VALUE, flat ? C_DIM : C_HOT), t);
  uiSay(UI_AT(286, 144, 178, 0), UI_AS(UI_LEFT, F_SMALL, C_DIM), "from low to high");
  if (flat) uiTextBox(286, 176, 178, 23, 3, UI_LEFT, F_SMALL, C_DIM, "Yellow is high, blue is low. 10 is 0.1 mm.");
  else uiPut(MAP_SCREWS, UI_AT(286, 168, 178, 60), UI_PANEL, "Bed screws");
}

static void mapTap(uint8_t id, UI_EVENT event)
{
  if (id == MAP_BACK) CLOSE_MENU();
  else if (id == MAP_SCREWS) uiOpen(PAGE_SCREWS);
  else measure("G29 P1", ALL_POINTS, false);
}

void page_MAP(void)
{
  static const UI_PAGE p = {mapPaint, mapTap, mapTick};

  if (!uiMayOpen(PAGE_MAP)) return;

  mapRun(&p);
}

//
// POINTS: one point of 10 x 10
//

enum { POINT_BACK = 1, POINT_MAP, POINT_MORE, POINT_LEFT, POINT_RIGHT, POINT_UP, POINT_DOWN, POINT_LOWER, POINT_HIGHER };

static struct { uint8_t i, j, by; } p = {4, 4, 1};  // by: a step in hundredths, 1 or 5

static int16_t * pointAt(void) { return uiMesh() ? (int16_t *) &uiMesh()[p.i][p.j] : NULL; }  // NULL: not read yet

static void pointsPaint(void)
{
  static const char * const names[] = FRAME_NAMES;
  const int16_t * z = pointAt();
  UI_KIND off = !z || *z == UI_NOPOINT ? UI_OFF : 0;
  char t[12] = "+";

  uiHead(POINT_BACK, "Each point", true);
  uiMap(16, 56, 10, 22, 2, uiMesh(), p.i, p.j);
  uiTouch(POINT_MAP, 16, 56, 238, 238);

  uiCard(POINT_MORE, 270, 56, 194, 64, UI_PANEL);
  uiTextF(282, 80, 170, UI_LEFT, F_SMALL, C_DIM, off || uiMeshMeasured(p.i, p.j) ? "%s" : "%s, guessed", names[(p.j > 6 ? 0 : p.j > 2 ? 3 : 6) + (p.i > 6 ? 2 : p.i > 2)]);
  if (off) strcpy(t, z ? "None" : "...");
  else
  {
    int16_t v = (*z + (*z < 0 ? -5 : 5)) / 10;

    uiNumberShow(t + (v > 0), sizeof(t) - 1, v, 2, "");
  }
  uiSay(UI_AT(282, 110, 120, 0), UI_AS(UI_LEFT | UI_TABULAR, F_VALUE, C_TEXT), t);
  uiIcon(428, 84, I_MORE_24, C_DIM);

  for (uint8_t k = 0; k < 4; k++)
  {
    static const int16_t icon[] = {I_LEFT_28, I_RIGHT_28, I_UP_28, I_DOWN_28};
    uint8_t at = k < 2 ? p.i : p.j, end = (k == 1 || k == 2) ? 9 : 0;

    uiPut(POINT_LEFT + k, UI_AT(270 + 102 * (k & 1), 128 + 54 * (k >> 1), 92, 48), UI_PANEL | UI_REPEAT | (at == end ? UI_OFF : 0) | UI_WITH(icon[k]), NULL);
  }
  uiPut(POINT_LOWER, UI_AT(270, 240, 92, 64), UI_PANEL | UI_REPEAT | off | UI_IN(F_BODY_B), "Lower");
  uiPut(POINT_HIGHER, UI_AT(372, 240, 92, 64), UI_PANEL | UI_REPEAT | off | UI_IN(F_BODY_B), "Higher");
}

// how: "Q" adds, "Z" sets, hundredths. "N": no value. The page shows it at once, and asks the printer when the finger rests
static void pointSet(char how, int16_t v)
{
  char line[32];
  int16_t * z = pointAt(), to = how == 'N' ? UI_NOPOINT : v * 10 + (how == 'Q' ? *z : 0);

  if (how == 'Q' && ABS(to) > 2000 && ABS(to) > ABS(*z)) return;  // 2 mm: no bed is like that

  uint8_t n = snprintf(line, sizeof(line), "M421 I%d J%d %c", p.i, p.j, how);

  if (how != 'N') uiNumberText(line + n, sizeof(line) - n, v, 2, "");
  if (uiSend(line) != UI_SENT) return;
  *z = to;
  meshAsk = now() + 1000;
}

// ---- the nozzle over the point. From then on it is a wizard: the motors stay on, and the Pi waits

static void pointsEnd(uint8_t how) { if (how <= UI_END_FAILED && mapOn != UI_UNKNOWN) bedBack("!9uB"); }

static void pointThere(uint8_t how)
{
  if (how != UI_END_DONE) uiWizardEnd(how);
}

static void pointGo(bool paper)
{
  static BED_JOB go = {"Going there", "Keep your hands out.", NULL, NULL, NULL, pointThere};
  bool first = !uiWizardOpen();
  char line[24];

  snprintf(line, sizeof(line), "G42 I%d J%d F6000", p.i, p.j);
  go.plan = (paper ? "?hb9zCP" : "?hb9zC") + !first;  // only once: is the map in use?
  if (bedStart(&go, line, -1, -1) && first) uiWizardBegin(pointsEnd);
}

static void pointMore(void)
{
  const char * items[] = {"Go there", "To the paper", "Set to a number", p.by == 5 ? "Step 0.01" : "Step 0.05", "Delete this point"};
  int8_t i = uiSheet("This point", items, COUNT(items), -1);
  const int16_t * z = pointAt();
  int32_t v = 0;

  if (i == 3) p.by = 6 - p.by;
  if (i == 0 || i == 1) pointGo(i);
  if (i == 2 && z && uiPad("Height of this point", "mm", 2, -200, 200, false, &v)) pointSet('Z', v);
  if (i == 4 && z && deleteAsk("Delete this point?", "Then it counts as not measured.")) pointSet('N', 0);
}

static void pointsTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case POINT_BACK: CLOSE_MENU(); return;
    case POINT_MAP:
      p.i = NOBEYOND(0, (uiTouchX - 16) / 24, 9);
      p.j = 9 - NOBEYOND(0, (uiTouchY - 56) / 24, 9);
      break;
    case POINT_MORE:   pointMore(); break;
    case POINT_LEFT:   p.i--; break;
    case POINT_RIGHT:  p.i++; break;
    case POINT_UP:     p.j++; break;
    case POINT_DOWN:   p.j--; break;
    case POINT_LOWER:  pointSet('Q', -p.by); break;
    case POINT_HIGHER: pointSet('Q', p.by); break;
  }
  uiDirty(12, 52, 452, 252);
}

void page_POINTS(void)
{
  static const UI_PAGE page = {pointsPaint, pointsTap, mapTick};

  if (!uiMayOpen(PAGE_POINTS)) return;

  mapRun(&page);
  if (!uiInStack(PAGE_POINTS)) uiWizardEnd(UI_END_STOPPED);
}

//
// SLOTS: the printer keeps several maps
//

#define SLOTS 7
#define SLOT_FULL 0x40  // in the last byte of slotWorked: a map without a note stands here

static uint8_t slotCount = SLOTS, slotNow;
static char slotTitle[SLOTS][20];
static UI_ACTION slotRow[SLOTS];

static void slotTexts(void)
{
  for (uint8_t i = 0; i < SLOTS; i++)
  {
    snprintf(slotTitle[i], sizeof(slotTitle[i]), "Map %d%s%s", i + 1, uiPrefs.slotName[i][0] ? ", " : "", uiPrefs.slotName[i]);
    slotRow[i].help = i >= slotCount ? "No room for it in this printer" : i == uiMeshSlot() ? "In use" : uiPrefs.slotWorked[i][12] & (0x80 | SLOT_FULL) ? "Stored" : "Empty";
  }
  uiDirtyAll();
}

static bool slotLine(const char * s)
{
  const char * n = strstr(s, "EEPROM can hold ");

  if (n) { slotCount = strtol(n + 16, NULL, 10); slotTexts(); }
  return true;
}

static void slotDone(uint8_t how)
{
  if (how != UI_END_DONE) return;

  if (b.command[4] == 'S') noteCopy(slotNow, true);  // which points were worked out goes with the map
  // both have a map now, also if this screen has not measured it
  uiPrefs.slotWorked[slotNow][12] |= SLOT_FULL;
  uiPrefs.slotWorked[MAX(b.slot, 0)][12] |= SLOT_FULL;
  uiPrefsChanged();
  uiUnsaved = true;  // M500 also stores which one is in use
}

static void slotOpen(void)
{
  static const char * const items[] = {"Use this one", "Store the present map here", "Name"};
  static const BED_JOB load = {"Taking this map", "It is in use from now on.", "?CTA", "!LB", NULL, slotDone}, store = {"Storing the map", "It is in use from now on.", "?TAC", "!B", NULL, slotDone};
  static const UI_ASK over = {"Store the map here?", "The one that was here is gone then.", "Store it", NULL, "Back", UI_PANEL, I_NONE};
  uint8_t i = uiListRow;
  char line[8];

  slotNow = i;
  if (i >= slotCount) return;

  int8_t what = uiSheet(slotTitle[i], items, 3, -1);

  if (what < 0) return;
  if (what == 2)
  {
    if (uiTypeText("Name of this map", "Use it", uiPrefs.slotName[i], sizeof(uiPrefs.slotName[i]), false)) uiPrefsChanged();
    slotTexts();
    return;
  }

  if (what ? uiAsk(&over) != UI_ASK_LEFT : !uiSettleChanges()) return;
  snprintf(line, sizeof(line), "G29 %c%d", what ? 'S' : 'L', i);
  bedStart(what ? &store : &load, line, -1, -1);
}

void page_SLOTS(void)
{
  static const UI_LIST list = {PAGE_SLOTS, slotRow, SLOTS};

  for (uint8_t i = 0; i < SLOTS; i++) slotRow[i] = (UI_ACTION) {slotTitle[i], "", F_NOPRINT, slotOpen};
  slotTexts();
  if (!isPrinting()) { uiListen(slotLine); uiRead(PAGE_MAPSET); }  // which one is in use, and how many there are
  uiListPage(&list);
  uiListen(NULL);
  uiReadEnd();
}

//
// MAPTOOLS
//

static void toolTilted(uint8_t how)
{
  int16_t most = 0;

  if (how != UI_END_DONE) return;

  for (uint8_t k = 0; k < 4; k++) most = MAX(most, ABS(mapCorner(k) - b.corner[k]));
  bedTell(I_NONE, "The map fits again", "The map was tilted by %s at most.", most);
}

static void toolCheck(void)
{
  static const BED_JOB job = {"Checking the bed", TAPS, "?TmWHCTKB", "!LB", bedArt, toolTilted};
  char name[9][12], text[40];
  const char * items[9];

  for (uint8_t i = 0; i < 9; i++)
  {
    snprintf(name[i], sizeof(name[i]), "%d places", i ? (i + 1) * (i + 1) : 3);
    items[i] = name[i];
  }

  int8_t i = uiSheet("How many places?", items, 9, -1);

  if (i < 0) return;
  snprintf(text, sizeof(text), "The sensor taps %s.", items[i]);
  if (!heatAsk(text)) return;
  snprintf(text, sizeof(text), "G29 J%d", i ? i + 1 : 0);
  bedStart(&job, text, heat.nozzle, heat.bed);
}

static void toolAlone(void)   { measure("G29 P1", ALL_POINTS, true); }
static void toolMissing(void) { measure("G29 P1 C", "The sensor taps the places without a value.", false); }
static void toolEdges(void)   { measure("G29 P1 U", ALL_POINTS, false); }

static void toolDone(uint8_t how)
{
  if (how != UI_END_DONE) return;
  if (b.command[5] == '5') bedTell(I_NONE, "The map is centred", "It was %s off.", bedValue);
  else uiNotice(I_CHECK_28, C_ICE, "Done");
}

static void toolRun(const char * command)
{
  static const BED_JOB job = {"One moment", "The printer works it out.", "TmC", NULL, NULL, toolDone};

  bedStart(&job, command, -1, -1);
}

static void toolFill(void)   { toolRun("G29 P3"); }
static void toolCentre(void) { toolRun("G29 P5 C0"); }

static void toolDelete(void)
{
  if (deleteAsk("Delete the map?", "The stored copy stays until you save.")) toolRun("G29 P0");
}

void page_MAPTOOLS(void)
{
  static const UI_ACTION actions[] = {
    {"Quick check", "Taps a few places, tilts the map", F_NOPRINT, toolCheck},
    {"Measure without watching", "It saves, and the heat goes off", F_NOPRINT, toolAlone},
    {"Measure missing points", "Only the points without a value", F_NOPRINT, toolMissing},
    {"Measure edges first", "The same map, other order", F_NOPRINT, toolEdges},
    {"Fill the gaps", "Works them out from the others", F_NOPRINT, toolFill},
    {"Centre the map", "Keeps the shape, sets the middle to 0", F_NOPRINT, toolCentre},
    {"Delete the map", "The stored copy stays until you save", F_NOPRINT, toolDelete}};
  static const UI_LIST list = {PAGE_MAPTOOLS, actions, COUNT(actions)};

  uiListPage(&list);
}

void page_MAPSET(void) { static const UI_LIST list = {PAGE_MAPSET, NULL, 0}; uiListPage(&list); }

//
// MESHTEST: circles all over the bed
//

enum { TEST_BACK = 1, TEST_START, TEST_THIN, TEST_THICK, TEST_SMALL, TEST_LARGE, TEST_KIND };  // THIN and SMALL are odd, see testTap()

static struct { int8_t kind; uint8_t size[2]; bool ask; } t = {-1, {20, 40}, false};  // size: thickness and nozzle, hundredths

static void testPaint(void)
{
  char n[12];

  uiHead(TEST_BACK, "Test print", true);
  for (uint8_t i = 0; i < 3; i++)
    uiPut(TEST_KIND + i, UI_AT(16 + 153 * i, 56, 142, 52), i == t.kind ? UI_PICK | UI_WITH(I_CHECK_28) : UI_PANEL, uiPrefs.kind[i].name);

  for (uint8_t i = 0; i < 2; i++)
  {
    uiNumberShow(n, sizeof(n), t.size[i], 2, "mm");
    uiStepper(TEST_THIN + 2 * i, TEST_THICK + 2 * i, 118 + 58 * i, 52, i ? "Nozzle size" : "Thickness", NULL, n);
  }
  uiSay(UI_AT(16, 278, 230, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), "Circles all over the bed");
  uiPut(TEST_START, UI_AT(258, 240, 206, 64), UI_SUN, "Start");
}

static void testDone(uint8_t how) { t.ask = (how == UI_END_DONE); }

static void testArt(void) { uiArt(47, 60, ART_BED_TOP); }

static void testStart(void)
{
  static const BED_JOB job = {"Test print", "It draws a circle at each point. Look if they stick.", "?HWCKB", "!KB", testArt, testDone};
  const UI_KINDDATA * k = &uiPrefs.kind[t.kind];
  int16_t bed = MAX(k->bed, 40);  // G26 refuses less
  char text[80], thick[8], nozzle[8];

  snprintf(text, sizeof(text), "%s must be in the printer. The nozzle gets %d\xC2\xB0.", k->name, k->nozzle);
  if (bedEmpty(text, NULL, "Start") != UI_ASK_RIGHT) return;

  uiNumberText(thick, sizeof(thick), t.size[0], 2, "");
  uiNumberText(nozzle, sizeof(nozzle), t.size[1], 2, "");
  snprintf(text, sizeof(text), "G26 B%d H%d L%s S%s P5 R100", bed, k->nozzle, thick, nozzle);
  bedStart(&job, text, k->nozzle, bed);
}

static void testTap(uint8_t id, UI_EVENT event)
{
  uint8_t k = id >= TEST_SMALL;

  if (id == TEST_BACK) { CLOSE_MENU(); return; }
  if (id == TEST_START) { testStart(); return; }
  if (id >= TEST_KIND) t.kind = id - TEST_KIND;
  else t.size[k] = NOBEYOND(k ? 20 : 10, t.size[k] + (id & 1 ? -5 : 5), k ? 80 : 40);  // what G26 takes, and what makes sense
  uiDirty(16, 56, 448, 176);
}

void page_MESHTEST(void)
{
  static const UI_PAGE page = {testPaint, testTap, NULL};

  if (!uiMayOpen(PAGE_MESHTEST)) return;

  if (t.kind < 0) t.kind = MAX(uiPrefs.kindIn, 0);

  if (t.ask)
  {
    static const UI_ASK stick = {"Did every circle stick?", "Where one is loose the nozzle is too far from the bed.", "Bed screws", "Each point", "Yes", UI_PANEL, I_NONE};
    UI_ANSWER a = uiAsk(&stick);

    t.ask = false;
    if (a == UI_ASK_LEFT) uiOpen(PAGE_SCREWS);
    if (a == UI_ASK_MIDDLE) uiOpen(PAGE_POINTS);
    if (!uiShows(PAGE_MESHTEST)) return;
  }
  uiRun(&page);
}
