// FILES, STICK, READY and the pictures of the models, from the Pi and out of the files on the stick. Package P1
#include "tools.h"
#include <direct.h>
#include <io.h>

static char dir[60];

static void copyTo(const char * from, const char * to)  // from assets/models, into the stick of this test
{
  char a[80], b[200]; static uint8_t d[70000];
  sprintf(a, "files/%s", from); FILE * f = fopen(a, "rb"); if (!f) { printf("FAIL no file %s\n", a); exit(1); }
  int n = fread(d, 1, sizeof d, f); fclose(f);
  sprintf(b, "%s/%s", dir, to); f = fopen(b, "wb"); fwrite(d, 1, n, f); fclose(f);
}

static void emptyDir(const char * path)
{
  char p[300]; struct _finddata_t d; sprintf(p, "%s/*", path);
  intptr_t h = _findfirst(p, &d); if (h == -1) return;
  do { if (d.name[0] == '.') continue; sprintf(p, "%s/%s", path, d.name); if (d.attrib & _A_SUBDIR) { emptyDir(p); _rmdir(p); } else remove(p); } while (!_findnext(h, &d));
  _findclose(h);
}

static void newStick(const char * name)  // an empty stick
{
  sprintf(dir, "stick-%s", name); _mkdir(dir); emptyDir(dir); simStickDir = dir;
}

static void models(void)
{
  copyTo("pot.gcode", "1_Plant_pot_PLA_2h10m.gcode"); copyTo("stand.gcode", "2_Phone_stand_PETG_1h35m.gcode"); copyTo("hook.gcode", "3_Door_hook_ABS_28m.gcode");
}

static void theDisk(void)  // the files on the Pi
{
  disk.on = true;
  disk.count = 5;
  disk.file[0] = (SIM_FILE) {0x11AA22BB, 130, "PLA", "Plant pot", "pot"};
  disk.file[1] = (SIM_FILE) {0x22AA22BB, 95, "PETG", "Phone stand", "stand"};
  disk.file[2] = (SIM_FILE) {0x33AA22BB, 28, "ABS", "Door hook", "hook"};
  disk.file[3] = (SIM_FILE) {0x44AA22BB, 0, "", "Holder for the cable of a pump", NULL};
  disk.file[4] = (SIM_FILE) {0x55AA22BB, 1510, "PLA", "Halterung", "stand"};
}

static void openPrint(void) { goHome(); tapText("Print"); simRun(SEC(4)); }

static int count(int x0, int y0, int x1, int y1, bool (* is)(int, int, int))
{
  int n = 0;
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { int p = simPixel(x, y); n += is(p >> 11, p >> 6 & 31, p & 31); }
  return n;
}
static bool green(int r, int g, int b) { return g > 14 && g > r + 3 && g > b + 3; }
static bool pink(int r, int g, int b) { return r > 17 && r > g + 5 && r > b + 2; }
static bool grey(int r, int g, int b) { return r > 13 && g > 13 && abs(r - g) < 4 && b >= r; }

//
// Pictures
//

typedef struct { int w, h; uint8_t px[150][176][4]; } SHOT;

static void shotOf(uint8_t slot, SHOT * s)  // back out of the flash
{
  UI_PICHEAD h; memcpy(&h, simFlash + UI_PIC_ADDR + slot * UI_PIC_SIZE, sizeof h); s->w = h.w; s->h = h.h;
  for (int y = 0; y < h.h; y++) for (int x = 0; x < h.w; x++)
  {
    int b = simFlash[UI_PIC_ADDR + slot * UI_PIC_SIZE + sizeof h + y * ((h.w + 1) / 2) + x / 2], c = x & 1 ? b & 15 : b >> 4; uint8_t * p = s->px[y][x];
    memset(p, 0, 4); if (c) { int v = h.color[c - 1]; p[0] = (v >> 11) * 255 / 31; p[1] = (v >> 5 & 63) * 255 / 63; p[2] = (v & 31) * 255 / 31; p[3] = h.alpha[c - 1]; }
  }
}

static double differ(const SHOT * a, const SHOT * b)  // mean difference on the dark page, 0 to 255
{
  double sum = 0; int n = 0;
  for (int y = 0; y < a->h && y < b->h; y++) for (int x = 0; x < a->w && x < b->w; x++) for (int c = 0; c < 3; c++, n++)
    sum += fabs(a->px[y][x][c] * a->px[y][x][3] / 255. - b->px[y][x][c] * b->px[y][x][3] / 255.);
  return sum / n;
}

static uint8_t load(const char * path, char size, PIC_STATE want)  // as a page does it. The slot
{
  uint8_t slot; uint32_t key = picStickKey(path), t = OS_GetTimeMs(); PIC_STATE s;
  do { picWantStick(path, key, size); s = picState(key, size, &slot); simRun(20); } while ((s == PIC_WAITS || s == PIC_LOADING) && OS_GetTimeMs() - t < SEC(20));
  if (s != want) { fails++; printf("FAIL %s %c: state %d and not %d\n", path, size, s, want); }
  return slot;
}

static void testPictures(void)  // the same file on the stick and on the Pi gives the same picture
{
  static const char * const name[] = {"pot", "stand", "hook"}; static SHOT a, b; char t[60];
  newStick("pictures"); boot();
  for (int i = 0; i < 3; i++) for (const char * size = "SL"; *size; size++)
  {
    sprintf(t, "%s.gcode", name[i]); copyTo(t, t);
    sprintf(t, "U:/%s.gcode", name[i]); uint8_t stick = load(t, *size, PIC_READY); shotOf(stick, &a);
    sprintf(t, "%s-%c.pic", name[i], *size); putPicture(t, 77 + i, *size); shotOf(uiPicFind(77 + i, *size), &b);
    printf("  %s %c: %d x %d, from the Pi %d x %d, difference %.1f\n", name[i], *size, a.w, a.h, b.w, b.h, differ(&a, &b));
    CHECK(a.w <= (*size == 'L' ? 176 : 112) && a.h <= (*size == 'L' ? 150 : 96));
    if (*size == 'S') CHECK(abs(a.w - b.w) <= 2 && abs(a.h - b.h) <= 2 && differ(&a, &b) < 12);  // L is a little smaller: the file has only 176 points
    CHECK(a.w > 40 && a.h > 60);
  }
}

static void testBroken(void)  // nothing of this may stop the screen or show rubbish
{
  static char whole[70000]; static const char head[] = "; thumbnail_QOI begin 176x176 7980\n";
  newStick("broken"); boot();
  FILE * f = fopen("files/pot.gcode", "rb"); int n = fread(whole, 1, sizeof whole - 1, f); fclose(f); whole[n] = 0;
  char * at = strstr(whole, "; thumbnail_QOI begin "), * data = strchr(at, '\n') + 1, * end = strstr(data, "; thumbnail_QOI end");

  #define FILE_(name) char path[200]; sprintf(path, "%s/" name, dir); f = fopen(path, "wb")
  { FILE_("cut.g"); fwrite(whole, 1, data - whole + 3000, f); fclose(f); load("U:/cut.g", 'S', PIC_NONE); }
  { FILE_("short.g"); fwrite(whole, 1, data - whole + 3000, f); fprintf(f, "\n; thumbnail_QOI end\nG28\n"); fclose(f); load("U:/short.g", 'L', PIC_NONE); }
  { FILE_("letters.g"); fwrite(whole, 1, data - whole + 800, f); fprintf(f, "!?$"); fwrite(data + 803, 1, end - data, f); fclose(f); load("U:/letters.g", 'S', PIC_NONE); }
  { FILE_("none.g"); for (int i = 0; i < 9000; i++) fprintf(f, "G1 X%d Y2\n", i); fclose(f); load("U:/none.g", 'S', PIC_NONE); }
  { FILE_("late.g"); for (int i = 0; i < 9000; i++) fprintf(f, "G1 X%d Y2\n", i); fwrite(at, 1, end - at, f); fclose(f); load("U:/late.g", 'S', PIC_NONE); }  // behind the first 64 KB
  { FILE_("empty.g"); fclose(f); load("U:/empty.g", 'S', PIC_NONE); }
  { FILE_("png.g"); fprintf(f, "; thumbnail begin 300x300 40\n; iVBORw0KGgoAAAANSUhEUgAAASwAAAEsCAYAAAB5\n"); fwrite(at, 1, n - (at - whole), f); fclose(f); load("U:/png.g", 'S', PIC_READY); }  // another picture stands before it
  { FILE_("windows.g"); for (char * p = whole; *p; p++) { if (*p == '\n') fputc('\r', f); fputc(*p, f); } fclose(f); load("U:/windows.g", 'S', PIC_READY); }
  // 300 x 300 and 48 x 48: in Base64 "qoif" 0 0 1 2C 0 0 1 2C 4 0
  { FILE_("large.g"); fprintf(f, "%s; cW9pZgAAASwAAAEsBADAwMDAwMDAwMDAwMDAwMDA\n", head); fclose(f); load("U:/large.g", 'S', PIC_NONE); }
  { FILE_("small.g"); fprintf(f, "%s; cW9pZgAAADAAAAAwBADAwMDAwMDAwMDAwMDAwMDA\n", head); fclose(f); load("U:/small.g", 'S', PIC_NONE); }
  { FILE_("blank.g"); fprintf(f, "%s; cW9pZgAAALAAAACwBAAA", head); for (int i = 0; i < 200; i++) fprintf(f, "/f39%s", i % 19 == 18 ? "\n; " : ""); fclose(f); load("U:/blank.g", 'S', PIC_NONE); }  // nothing on it
  load("U:/not-there.g", 'S', PIC_WAITS);  // key 0

  // random changes: only "no picture" or some picture, and always an end
  srand(7);
  for (int k = 0; k < 60; k++)
  {
    char p[60]; sprintf(p, "%s/r%d.g", dir, k); f = fopen(p, "wb"); int len = end - whole;
    for (int i = 0; i < len; i++) fputc(whole + i > data && rand() % 2000 == 0 ? "AZaz09+/=\n;"[rand() % 11] : whole[i], f);
    fclose(f); sprintf(p, "U:/r%d.g", k); uint8_t slot; uint32_t key = picStickKey(p), t = OS_GetTimeMs(); PIC_STATE s;
    do { picWantStick(p, key, 'L'); s = picState(key, 'L', &slot); simRun(20); } while (s != PIC_NONE && s != PIC_READY && OS_GetTimeMs() - t < SEC(20));
    CHECK(s == PIC_NONE || s == PIC_READY);
    remove(p + 0);
  }
}

static bool sees(int card, bool (* is)(int, int, int)) { return count(18 + card * 153, 60, 156 + card * 153, 160, is) > 900; }

static void testMany(void)  // more files than places in the flash
{
  char t[60];
  newStick("many"); boot(); piCut = true;
  for (int i = 0; i < 70; i++) { sprintf(t, "Part_%02d_PLA_%dm.gcode", i, i + 1); copyTo(i % 3 == 0 ? "pot.gcode" : i % 3 == 1 ? "stand.gcode" : "hook.gcode", t); }
  openPage(PAGE_STICK); simRun(SEC(3));
  for (int p = 0; ; p++)
  {
    simRun(SEC(3)); sprintf(t, "%d of 24", p + 1); CHECK(shows(t));
    CHECK(sees(0, green)); if (p < 23) CHECK(sees(1, pink) && sees(2, grey));
    if (p == 23) break;
    tapId(3);
  }
  for (int p = 23; p > 0; p--) tapId(2);
  simRun(SEC(6)); CHECK(shows("Part 00") && shows("1 of 24")); CHECK(sees(0, green) && sees(1, pink) && sees(2, grey));
  simPicture("stick-many");
}

static void testPi(void)  // on the wire: late, damaged, lost, none
{
  static SHOT a, b;
  theDisk(); boot(); disk.picWaits = 3; disk.badSums = 2; disk.lostParts = 6; srand(3); simRun(SEC(8));
  openPrint(); simRun(SEC(14)); if (!ready(PAGE_FILES)) return;
  simPicture("files"); CHECK(sees(0, green) && sees(1, pink) && sees(2, grey));
  for (int i = 0; i < 3; i++)
  {
    static const char * const f[] = {"pot-S.pic", "stand-S.pic", "hook-S.pic"};
    uint8_t slot = uiPicFind(disk.file[i].id, 'S'); CHECK(slot < UI_PIC_COUNT); shotOf(slot, &a);
    putPicture(f[i], 99, 'S'); shotOf(uiPicFind(99, 'S'), &b); CHECK(a.w == b.w && a.h == b.h && differ(&a, &b) == 0); uiPicErase(uiPicFind(99, 'S'), 0);
  }
  int asked = disk.pics; tapId(3); simRun(SEC(4)); simPicture("files-2"); CHECK(shows("2 of 2") && shows("25") && shows("Halterung")); CHECK(sees(1, pink));
  asked = disk.pics; tapId(2); simRun(SEC(2)); CHECK(disk.pics == asked && sees(0, green));  // from the flash, nothing is asked again
  // Marlin and the page do not wait for a picture: it is closed in the middle of one
  disk.file[0].id++; disk.rev++; goHome(); simRun(SEC(1)); openPrint(); goHome(); simRun(SEC(5)); openPrint(); simRun(SEC(3)); CHECK(sees(0, green));
}

//
// The lists
//

static void testFiles(void)
{
  newStick("files"); models();
  disk.on = true; boot(); simRun(SEC(8));
  disk.wifi = false; simRun(SEC(7)); openPrint(); CHECK(uiShows(PAGE_FILES) && shows("There is no Wi-Fi") && shows("Press More, then Wi-Fi") && !shows("Nothing sent yet") && canTap("USB stick") && !seenCut()[0]); simPicture("files-no-wifi"); disk.wifi = true; simRun(SEC(7)); goHome();
  openPrint(); CHECK(uiShows(PAGE_FILES)); CHECK(shows("Nothing sent yet") && shows("press Upload in OrcaSlicer") && canTap("USB stick") && !shows(" of ")); simPicture("files-empty");
  theDisk(); disk.rev++; simRun(SEC(12)); uiSetTheme(1); uiDirtyAll(); simPicture("files-light"); uiSetTheme(0); uiDirtyAll(); simPicture("files-cards");
  CHECK(shows("Plant pot") && shows("2\xC2\xA0h 10\xC2\xA0min") && shows("28\xC2\xA0min") && shows("Door hook") && shows("1 of 2") && canTap("USB stick")); CHECK(!seenCut()[0]);

  // what the Pi can say
  static const struct { const char * word, * text; const char * picture; } at[] = {{"STARTING", "is starting", "files-starting"}, {"OFF", "cannot be shown now", "files-off"}, {"KEY", "the key of OctoPrint is wrong", "files-key"}};
  for (int i = 0; i < COUNT(at); i++) { disk.state = at[i].word; simRun(SEC(7)); CHECK(shows(at[i].text) && canTap("USB stick") && !shows("Plant pot") && !shows("1 of") && !seenCut()[0]); simPicture(at[i].picture); }
  disk.state = "NOPRINTER"; simRun(SEC(7)); CHECK(shows("Plant pot")); disk.state = "HELD"; simRun(SEC(7)); CHECK(shows("Plant pot"));
  disk.state = NULL; simRun(SEC(7));

  // the last page disappears
  tapId(3); simRun(SEC(1)); CHECK(shows("2 of 2")); disk.count = 2; disk.rev++; simRun(SEC(12)); CHECK(shows("Plant pot") && shows("Phone stand") && !shows(" of ")); simPicture("files-two");
  disk.rev = -1; simRun(SEC(6)); CHECK(uiShows(PAGE_FILES)); disk.rev = 0x7000; simRun(SEC(7)); CHECK(shows("Plant pot"));

  // to the stick and back
  tapText("USB stick"); simRun(SEC(5)); CHECK(uiShows(PAGE_STICK) && shows("On the USB stick") && shows("1 Plant pot") && shows("2 Phone stand")); simPicture("stick");
  tapText("Computer"); simRun(300); CHECK(uiShows(PAGE_FILES)); tapBack(); CHECK(uiShows(PAGE_HOME));

  // an old Pi
  disk.on = false; simRun(SEC(40)); goHome(); direct(page_FILES); simRun(SEC(2));
}

static void testOldPi(void)
{
  newStick("old-pi"); simStick = false; boot(); simRun(SEC(40)); tapText("Print"); simRun(SEC(2));
  CHECK(uiShows(PAGE_FILES) && shows("must update the Wi-Fi part") && canTap("USB stick")); simPicture("files-old");
  goHome(); simStick = true; simRun(SEC(1)); tapText("Print"); simRun(SEC(2)); CHECK(uiShows(PAGE_STICK));  // the stick is the only way
  tapText("Computer"); CHECK(uiShows(PAGE_FILES)); tapText("USB stick"); CHECK(uiShows(PAGE_STICK)); CHECK(infoMenu.cur <= 2);
}

static void testStick(void)
{
  char t[200];
  newStick("stick"); simStick = false; boot();
  openPage(PAGE_STICK); simRun(SEC(1)); CHECK(shows("Put the USB stick into the side of the screen") && canTap("Computer")); simPicture("stick-none");
  simStick = true; simStickBad = true; simRun(SEC(2)); CHECK(shows("Use one with FAT32")); simPicture("stick-bad");
  simStick = false; simStickBad = false; simRun(SEC(1)); simStick = true; simRun(SEC(2)); CHECK(shows("No prints on this stick")); simPicture("stick-empty");

  models(); sprintf(t, "%s/Toys", dir); _mkdir(t); sprintf(t, "%s/Old.things_2", dir); _mkdir(t); copyTo("hook.gcode", "Toys/A_long_name_for_a_small_hook_PLA_1h.gcode"); copyTo("test.gcode", "Toys/plain.gcode"); copyTo("pot-S.pic", "x.png");
  tapBack(); openPage(PAGE_STICK); simRun(SEC(4)); simPicture("stick-folders");
  CHECK(shows("Old.things 2") && shows("Toys") && shows("1 Plant pot") && shows("1 of 2") && !shows("x"));
  tapText("Toys"); simRun(SEC(4)); CHECK(shows("Toys") && shows("plain") && shows("A long name for a small hook") && !shows("Plant pot") && !shows(" of ")); uiSetTheme(1); uiDirtyAll(); simPicture("stick-light"); uiSetTheme(0); uiDirtyAll(); simPicture("stick-in-folder");
  tapText("A long name for a small hook"); simRun(SEC(3)); CHECK(uiShows(PAGE_READY) && shows("1\xC2\xA0h")); tapText("Not yet"); simRun(SEC(3)); CHECK(uiShows(PAGE_STICK) && shows("plain"));  // the same folder again
  tapBack(); simRun(SEC(3)); CHECK(uiShows(PAGE_STICK) && shows("Old.things 2")); tapText("Old.things 2"); simRun(SEC(1)); CHECK(shows("No prints in this folder")); simPicture("stick-folder-empty");
  tapBack(); simRun(SEC(1)); tapId(3); simRun(SEC(2)); CHECK(shows("2 of 2") && shows("3 Door hook")); tapText("2 Phone stand"); tapText("Not yet"); simRun(SEC(1)); CHECK(shows("2 of 2"));
  simStick = false; simRun(SEC(1)); CHECK(shows("Put the USB stick")); tapBack(); CHECK(uiShows(PAGE_HOME));
}

//
// READY
//

static void choose(const char * name) { openPrint(); tapText(name); simRun(SEC(4)); CHECK(uiShows(PAGE_READY)); }

static void testReady(void)
{
  theDisk(); disk.clock = -1; boot(); if (!ready(PAGE_READY)) return;
  uiPrefs.kindIn = 0; simRun(SEC(8)); choose("Plant pot"); CHECK(shows("2\xC2\xA0h 10") && !shows("about") && shows("Right filament")); simPicture("ready-no-clock"); goHome(); disk.clock = 845; simRun(SEC(8));
  choose("Plant pot"); CHECK(shows("Is the bed empty?") && shows("2\xC2\xA0h 10\xC2\xA0min") && shows("Ready at about 16:2") && shows("Right filament: PLA") && canTap("Yes, print it")); layoutIs("READY", ""); simPicture("ready");
  CHECK(count(20, 60, 218, 222, green) > 5000);
  uiSetTheme(1); uiDirtyAll(); simPicture("ready-light"); uiSetTheme(0); tapText("Not yet"); CHECK(uiShows(PAGE_FILES));

  // wrong filament: asks, and can go to the change
  disk.file[1].minutes = 730; disk.rev++; simRun(SEC(12));
  choose("Phone stand"); CHECK(shows("Put in PETG first") && shows("12\xC2\xA0h 10\xC2\xA0min")); simPicture("ready-wrong"); marlinLogClear();
  tapText("Yes, print it"); CHECK(shows("Is PETG in the printer?") && shows("The screen remembers PLA.") && canTap("Yes, it is in") && !shows("It is right")); simPicture("ready-filament"); boxNo(); simRun(300); CHECK(uiShows(PAGE_FILPICK) && !disk.starts);
  goHome();

  disk.file[0].minutes = 730; disk.file[0].material = "PETG"; disk.rev++; simRun(SEC(12)); choose("Plant pot"); layoutIs("READY", "long, wrong filament"); goHome(); disk.file[0].minutes = 130; disk.file[0].material = "PLA"; disk.rev++; simRun(SEC(12));

  // a material that nobody has set up: it cannot be started
  choose("Door hook"); CHECK(shows("This print needs ABS. Ask your helper.") && !canTap("Yes, print it") && canTap("Not yet") && !shows("Is the bed empty?") && !seenCut()[0]); simPicture("ready-abs"); goHome();

  // nothing known, no picture
  disk.file[3].name = "Plant pot"; disk.rev++; simRun(SEC(12)); openPrint(); tapId(3); simRun(SEC(2)); tapText("Plant pot"); simRun(SEC(2));
  CHECK(shows("Is the right filament in? PLA is in the printer.") && !shows("Ready") && canTap("Yes, print it")); layoutIs("READY", "nothing known"); simPicture("ready-unknown"); goHome();
  uiPrefs.kindIn = UI_KIND_UNKNOWN; choose("Phone stand"); CHECK(shows("This print needs PETG") && canTap("Yes, print it")); tapText("Yes, print it"); CHECK(shows("Is PETG in the printer?")); boxNo(); goHome();
  uiPrefs.kindIn = UI_KIND_NOTHING; choose("Phone stand"); tapText("Yes, print it"); CHECK(shows("The screen remembers that none is in.")); boxNo(); goHome(); uiPrefs.kindIn = 0;

  // another day, no clock
  disk.clock = 23 * 60; simRun(SEC(8)); choose("Phone stand"); CHECK(shows("Tomorrow about 11:") && !seenCut()[0]); simPicture("ready-tomorrow"); goHome(); disk.clock = 800;

  // not now, and why
  static const struct { const char * word, * text; } at[] = {{"NOPRINTER", "OctoPrint is not connected to the printer"}, {"HELD", "The Wi-Fi part comes back, one moment"}, {"OFF", "The Wi-Fi part is not ready"}, {"PRINTING", "The printer is busy"}};
  for (int i = 0; i < COUNT(at); i++) { disk.state = NULL; simRun(SEC(7)); choose("Plant pot"); disk.state = at[i].word; simRun(SEC(7)); if (!uiShows(PAGE_READY)) continue; CHECK(shows(at[i].text) && !canTap("Yes, print it") && !shows("Is the bed empty?") && !seenCut()[0]); char n[30]; sprintf(n, "ready-not-%d", i); simPicture(n); CHECK(!seenCut()[0]); }
  disk.state = NULL; simRun(SEC(7)); CHECK(canTap("Yes, print it"));
  for (int i = 0; i < 4; i++) { marlinFromHost("G1 X50"); marlinFromHost("G1 X100"); simRun(300); }  // somebody moves it from the computer
  CHECK(disk.starts == 0);
}

static void ok(void) { simRun(300); if (boxOpen()) boxOk(); }

static void testStart(void)  // each answer of the Pi
{
  static const struct { const char * word, * text; bool again; } at[] = {{"GONE", "This file has changed. Choose it again.", false}, {"BUSY", "The printer is busy.", true}, {"NOPRINTER", "It did not start. Try again.", true}, {"NOOCTO", "It did not start. Try again.", true}, {"FAIL", "It did not start. Try again.", true}};
  theDisk(); boot(); uiPrefs.kindIn = 0; marlin.homed = true; simRun(SEC(8));
  for (int i = 0; i < COUNT(at); i++)
  {
    choose("Plant pot"); disk.startWord = at[i].word; tapText("Yes, print it"); CHECK(shows("Sending it to the printer") && !shows("Yes, print it")); if (!i) simPicture("ready-sending");
    simRun(SEC(2)); CHECK(shows(at[i].text) && canTap("Yes, print it") == at[i].again && !isPrinting() && !seenCut()[0]); if (!i) simPicture("ready-changed"); goHome();
  }
  CHECK(disk.starts == COUNT(at));

  // no answer at all
  choose("Plant pot"); disk.startWord = "FAIL"; disk.lostAnswers = 9; tapText("Yes, print it"); simRun(SEC(15)); CHECK(shows("Sending it")); simRun(SEC(35)); CHECK(shows("No answer. Look at the printer.") && !isPrinting()); disk.lostAnswers = 0; goHome();

  // the answer is lost, but it prints
  choose("Plant pot"); disk.startWord = NULL; disk.lostAnswers = 9; int n = disk.starts; tapText("Yes, print it"); simRun(SEC(6)); CHECK(isPrintingFromRemoteHost() && printPage() && disk.starts == n + 1); disk.lostAnswers = 0;
  pressStop(); simRun(SEC(15)); CHECK(!isPrinting()); octoPrinting = false; disk.job = 0; goHome(); simRun(SEC(10)); ok();
}

static void testStartPi(void)  // from the list to the end, with the picture on every page
{
  theDisk(); boot(); uiPrefs.kindIn = 1; marlin.homed = true; simRun(SEC(9)); CHECK(count(20, 110, 240, 260, green) > 3000); simPicture("home-pi");
  choose("Plant pot"); CHECK(shows("Put in PLA first")); tapText("Yes, print it"); boxYes();
  CHECK(uiPrefs.kindIn == 0); simRun(SEC(6)); CHECK(isPrintingFromRemoteHost() && printPage() && disk.starts == 1);
  disk.percent = 60; disk.minutes = 49; marlin.nozzle = 210; marlin.bed = 60; simRun(SEC(20));
  if (!uiShows(PAGE_PRINT)) direct(uiGoHome);
  simRun(SEC(6)); if (!ready(PAGE_PRINT)) return;
  int last = 0;
  for (int p = 20; p <= 100; p += 20) { char t[80]; sprintf(t, "echo: M73 Progress: %d%%; Time left: %dm;\n", p, 100 - p); portRaw(0, t, strlen(t)); simRun(SEC(1)); if (!uiShows(PAGE_PRINT)) direct(uiGoHome); simRun(300);
    int low = count(20, 60, 218, 222, green); CHECK(low >= last); last = low; if (p == 60) { simPicture("print-pi"); CHECK(count(20, 60, 218, 100, green) < 60 && count(20, 150, 218, 215, green) > 2500); } }
  CHECK(last > 5000);
}

static void testNoFilament(void)  // the old one is out, the new one never went in: "Go on" does not print in the air
{
  static const char * const how[] = {"stop, then put it in", "it is in after all"};
  theDisk(); boot(); marlin.homed = true; octoFeed = 1500; simRun(SEC(8));
  for (int i = 0; i < 2; i++)
  {
    uiPrefs.kindIn = 0; startRemotePrint(); toPrint(); pressPause(); for (int k = 0; k < 60 && !isPaused(); k++) simRun(SEC(1));
    tapText("Filament"); for (int k = 0; k < 200 && !canTap("It is out"); k++) simRun(SEC(1)); tapText("It is out"); tapText("Stop"); simRun(SEC(2)); CHECK(uiShows(PAGE_PAUSED) && uiPrefs.kindIn == UI_KIND_NOTHING);
    printf("  %s\n", how[i]); tapText("Go on"); simRun(300); CHECK(boxOpen() && shows("Is PLA in the printer?") && shows("The screen remembers that none is in.") && isPaused() && !seenCut()[0]); if (!boxOpen()) return;
    if (i) { boxYes(); simRun(SEC(3)); CHECK(!isPaused() && uiPrefs.kindIn == 0 && !uiWizardOpen()); }
    else
    {
      simPicture("paused-no-filament"); boxNo(); simRun(SEC(1)); CHECK(uiShows(PAGE_FILMOVE) && isPaused()); for (int k = 0; k < 200 && !canTap("It is in"); k++) simRun(SEC(1)); CHECK(!shows("It is out")); tapText("It is in");
      for (int k = 0; k < 90 && !canTap("Yes"); k++) simRun(SEC(1)); tapText("Yes"); simRun(SEC(2)); CHECK(uiShows(PAGE_PAUSED) && uiPrefs.kindIn == 0); tapText("Go on"); simRun(SEC(3)); CHECK(!isPaused() && !boxOpen());
    }
    pressStop(); simRun(SEC(20)); while (boxOpen()) boxOk(); goHome(); simRun(SEC(6));
  }
}

static void testChangeFirst(void)  // the question before the print, "Change filament": afterwards the same file is there again
{
  theDisk(); boot(); marlin.homed = true; uiPrefs.kindIn = 0; simRun(SEC(8)); choose("Phone stand"); tapText("Yes, print it"); boxNo(); simRun(300); CHECK(uiShows(PAGE_FILPICK)); tapText("PETG");
  for (int k = 0; k < 200 && !canTap("It is out"); k++) simRun(SEC(1)); tapText("It is out"); tapText("It is in"); for (int k = 0; k < 90 && !canTap("Yes"); k++) simRun(SEC(1)); simRun(SEC(20)); tapText("Yes"); simRun(SEC(2));
  CHECK(uiShows(PAGE_READY) && shows("Phone stand") && shows("Right filament: PETG") && canTap("Yes, print it") && marlin.nozzleTarget == 0); simPicture("ready-changed-filament"); tapText("Yes, print it"); simRun(SEC(6)); CHECK(isPrinting() && disk.starts == 1);
}

static void testStartStick(void)
{
  newStick("start"); models(); boot(); piCut = true; uiPrefs.kindIn = 1;
  // long enough for a look at it
  char p[200]; sprintf(p, "%s/2_Phone_stand_PETG_1h35m.gcode", dir); FILE * f = fopen(p, "ab"); fprintf(f, "G90\nM82\nG92 E0\nM73 P50 R40\n"); for (int i = 0; i < 300; i++) fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i); fclose(f);
  marlin.nozzle = 205; marlin.bed = 58;
  goHome(); openPage(PAGE_STICK); simRun(SEC(4)); tapText("2 Phone stand"); simRun(SEC(4)); CHECK(uiShows(PAGE_READY) && shows("Right filament: PETG") && canTap("Yes, print it")); simPicture("ready-stick"); CHECK(count(20, 60, 218, 222, pink) > 3000);
  marlinLogClear(); tapText("Yes, print it"); simRun(SEC(1)); CHECK(isPrintingFromTFT() && printPage() && strstr(infoFile.path, "Phone_stand"));
  for (int i = 0; i < 90 && updatePrintProgress() < 50; i++) simRun(SEC(1));
  simRun(SEC(3)); if (!uiShows(PAGE_PRINT)) direct(uiGoHome);
  simRun(SEC(3)); if (ready(PAGE_PRINT)) { simPicture("print-stick"); CHECK(shows("2 Phone stand") && count(20, 160, 218, 215, pink) > 1000 && count(20, 60, 218, 110, pink) < 100); }
  CHECK(marlinSaw("M211 S1") && marlinSaw("G28")); CHECK(isPrinting()); pressStop(); simRun(SEC(20)); CHECK(!isPrinting()); goHome(); ok();

  // a file that cannot be opened any more, and an empty one
  openPage(PAGE_STICK); simRun(SEC(4)); tapText("1 Plant pot"); simRun(SEC(3)); uiPrefs.kindIn = 0; simRun(SEC(1)); sprintf(p, "%s/1_Plant_pot_PLA_2h10m.gcode", dir); remove(p); tapText("Yes, print it"); simRun(300);
  CHECK(!isPrinting() && boxOpen() && shows("The file on the stick cannot be read.")); simPicture("start-failed"); boxOk(); CHECK(uiShows(PAGE_STICK)); simRun(SEC(2)); CHECK(shows("2 Phone stand") && !shows("1 Plant pot"));
  // the stick is pulled out before "Yes"
  tapText("2 Phone stand"); simRun(SEC(2)); simStick = false; simRun(SEC(1)); CHECK(shows("The USB stick is out.") && !canTap("Yes, print it")); simPicture("ready-stick-out");
}

static void testDelete(void)
{
  newStick("delete"); models(); theDisk(); boot(); uiPrefs.kindIn = 0; simRun(SEC(8));
  choose("Plant pot"); tapId(2); CHECK(boxOpen() && shows("Delete Plant pot?") && shows("It cannot be brought back.")); simPicture("delete"); boxNo(); CHECK(uiShows(PAGE_READY) && !disk.deletes);
  disk.deleteWord = "BUSY"; tapId(2); boxYes(); simRun(SEC(2)); CHECK(disk.count == 5 && uiShows(PAGE_READY) && shows("The printer is busy."));
  disk.deleteWord = "FAIL"; tapId(2); boxYes(); simRun(SEC(2)); CHECK(shows("It was not deleted. Try again.") && canTap("Yes, print it"));
  disk.deleteWord = NULL; tapId(2); boxYes(); simRun(SEC(2)); CHECK(disk.count == 4 && uiShows(PAGE_FILES)); simRun(SEC(12)); CHECK(!shows("Plant pot") && shows("Phone stand")); CHECK(disk.starts == 0);
  goHome(); openPage(PAGE_STICK); simRun(SEC(3)); tapText("1 Plant pot"); simRun(SEC(1)); tapId(2); boxNo(); tapId(2); boxYes(); simRun(SEC(2)); CHECK(uiShows(PAGE_STICK) && !shows("1 Plant pot") && shows("2 Phone stand"));
  char p[200]; sprintf(p, "%s/1_Plant_pot_PLA_2h10m.gcode", dir); CHECK(_access(p, 0) != 0); sprintf(p, "%s/2_Phone_stand_PETG_1h35m.gcode", dir); CHECK(_access(p, 0) == 0);
}

static void testForeign(void)  // a print from the Pi begins while these pages are open
{
  newStick("foreign"); models(); boot(); marlin.homed = true;
  openPage(PAGE_STICK); simRun(SEC(3)); tapText("1 Plant pot"); simRun(500); uiPrefs.kindIn = 1; simRun(300); tapText("Yes, print it"); CHECK(boxOpen());
  startRemotePrint(); CHECK(!boxOpen() && !isPrintingFromTFT()); pressStop(); simRun(SEC(20)); CHECK(!isPrinting()); goHome(); ok();
  openPage(PAGE_STICK); simRun(SEC(3)); CHECK(shows("1 Plant pot") && shows("3 Door hook"));  // its path is right again
}

static void testParts(void)
{
  static const struct { const char * path, * name, * material; int minutes; } at[] = {{"U:/Plant_pot_PLA_2h10m.gcode", "Plant pot", "PLA", 130}, {"U:/x_PETG_1d2h5m.gcode", "x", "PETG", 1565}, {"U:/x_ABS_12m30s.g", "x", "ABS", 12}, {"U:/x_2h.gcode", "x 2h", "", 0}, {"U:/x_PLA_99999999h.gcode", "x", "PLA", 9999}};
  for (int i = 0; i < COUNT(at); i++) { char n[31], m[7] = ""; uint16_t t = 0; picParts(at[i].path, n, sizeof n, m, &t); if (strcmp(n, at[i].name) || strcmp(m, at[i].material) || t != at[i].minutes) { fails++; printf("FAIL %s: %s, %s, %d\n", at[i].path, n, m, t); } }
}

const TEST tests[] = {{"pictures", testPictures}, {"broken", testBroken}, {"many", testMany}, {"pi", testPi}, {"lists", testFiles}, {"old-pi", testOldPi}, {"stick", testStick}, {"ready", testReady}, {"start", testStart}, {"start-pi", testStartPi}, {"no-filament", testNoFilament}, {"change-first", testChangeFirst},
  {"start-stick", testStartStick}, {"delete", testDelete}, {"foreign", testForeign}, {"parts", testParts}, {0}};
