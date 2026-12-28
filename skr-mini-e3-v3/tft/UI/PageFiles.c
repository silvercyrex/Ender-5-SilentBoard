// The two lists of prints, FILES and STICK, and READY, the question before a print begins. See design/parts/5.md, 5.4 and 5.5
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "ui_store.h"
#include "includes.h"
#include "PageFilament.h"
#include "PiLink.h"
#include "Pictures.h"
#include "PrintGuard.h"

#define NBSP "\xC2\xA0"
#define CARDS 3

typedef struct { PI_FILE f; uint8_t slot, pic; bool folder; } ENTRY;  // f.id 0: no card here. pic: PIC_STATE

enum { V_CARDS, V_LOADING, V_STARTING, V_SILENT, V_OFF, V_KEY, V_OLD, V_EMPTY, V_NOSTICK, V_BADSTICK, V_NOPRINTS, V_NOPRINTSHERE, V_NOWIFI };  // what a list shows

static struct { ENTRY item[CARDS]; int16_t page, pages; uint8_t view; } list;
static PI_FILE file;           // of READY
static bool onStick;           // the list that is open, and where the file of READY is
static bool backAgain = false; // READY has closed: the list opens where it was
static uint8_t look;           // STICK: 1 and 2: show that it takes a moment, then read the folder

static void minutesText(char * out, uint8_t size, uint16_t m)
{
  if (m < 60) snprintf(out, size, "%d" NBSP "min", m);
  else if (m % 60 == 0) snprintf(out, size, "%d" NBSP "h", m / 60);
  else snprintf(out, size, "%d" NBSP "h %d" NBSP "min", m / 60, m % 60);
}

//
// FILES and STICK: three cards
//

enum { LIST_BACK = 1, LIST_BEFORE, LIST_NEXT, LIST_OTHER, LIST_CARD };

static void cardPaint(uint8_t i)
{
  const ENTRY * t = &list.item[i];
  int16_t x = 16 + i * 153, w, h;
  char text[20];

  if (list.view == V_LOADING)
  {
    uiBox(x, 56, 142, 174, 14, C_PANEL, C_EDGE);
    uiBox(x + 25, 72, 92, 84, 12, C_PANEL2, C_PANEL2);
    uiText(x, 190, 142, UI_CENTER, F_BODY_B, C_DIM, "...");
    return;
  }
  if (!t->f.id) return;

  uiCard(LIST_CARD + i, x, 56, 142, 174, UI_PANEL);

  // everything stands on the same line
  if (t->folder) uiArt(x + 27, 78, ART_FOLDER);
  else if (t->pic == PIC_READY && uiPicSize(t->slot, &w, &h)) uiPic(t->slot, x + (142 - w) / 2, 158 - h, 1000);
  else if (t->pic == PIC_NONE) uiArtPart(x + 31, 67, ART_MODEL_S, 0, C_FILAMENT);
  else uiBox(x + 25, 72, 92, 84, 12, C_PANEL2, C_PANEL2);  // it comes

  UI_FONT font = uiTextWidth(F_BODY_B, t->f.name) <= 130 ? F_BODY_B : F_SMALL_B;
  bool two = uiTextWidth(font, t->f.name) > 130 && strchr(t->f.name, ' ');

  uiTextBox(x + 6, two ? 178 : t->folder ? 198 : 189, 130, 20, 2, UI_CENTER, font, C_TEXT, t->f.name);
  if (!t->f.minutes) return;
  minutesText(text, sizeof(text), t->f.minutes);
  uiText(x + 8, two ? 219 : 215, 126, UI_CENTER, F_SMALL, C_DIM, text);
}

static void messagePaint(void)
{
  static const struct { const char * title, * text; int8_t art; } words[] = {
    [V_STARTING] = {"The Wi-Fi part is starting", "This takes about 2" NBSP "minutes.", -1},
    [V_SILENT] = {"The Wi-Fi part does not answer", "You can print from a USB stick.", -1},
    [V_OFF] = {"Your prints cannot be shown now", "You can print from a USB stick.", -1},  // the Wi-Fi works, only OctoPrint does not
    [V_KEY] = {"Your prints cannot be shown now", "You can print from a USB stick.", -1},
    [V_OLD] = {"The Wi-Fi part needs an update", "Your helper must update the Wi-Fi part.", -1},
    [V_EMPTY] = {"Nothing sent yet", "On the computer press Upload in OrcaSlicer, or use a USB stick.", ART_SEND},
    [V_NOSTICK] = {"No USB stick", "Put the USB stick into the side of the screen.", ART_STICK},
    [V_BADSTICK] = {"This stick cannot be read", "Use one with FAT32.", ART_STICK},
    [V_NOPRINTS] = {"No prints on this stick", "Save one on it with OrcaSlicer.", ART_STICK},
    [V_NOPRINTSHERE] = {"No prints in this folder", "", -1},
    [V_NOWIFI] = {"There is no Wi-Fi", "Press More, then Wi-Fi. Or use a USB stick.", -1}};
  __typeof__(words[0]) * m = &words[list.view];

  if (m->art >= 0) uiArt(16, 72, m->art);
  else if (list.view == V_NOPRINTSHERE) uiArt(75, 104, ART_FOLDER);
  else uiIcon(53, 78, list.view == V_STARTING ? I_WIFI_132 : I_WIFI_OFF_132, C_DIM);

  int16_t y = list.view == V_KEY ? 80 : 94;
  uint8_t lines = uiTextBox(238, y, 226, 28, 2, UI_LEFT, F_BIG_B, C_TEXT, m->title);

  uiTextBox(238, y + 4 + lines * 28, 226, 26, 4, UI_LEFT, F_BODY, C_DIM, m->text);
  if (list.view == V_KEY) uiTextBox(238, 202, 226, 22, 2, UI_LEFT, F_SMALL, C_DIM, "For the helper: the key of OctoPrint is wrong");
}

static void listPaint(void)
{
  bool noPi = list.view >= V_STARTING && list.view <= V_OLD;
  const char * title = uiPageTitle(onStick ? PAGE_STICK : PAGE_FILES), * folder = strrchr(infoFile.path, '/');

  uiHead(LIST_BACK, onStick && folder ? folder + 1 : title, true);

  if (list.view > V_LOADING) messagePaint();
  else for (uint8_t i = 0; i < CARDS; i++) cardPaint(i);

  if (list.view <= V_LOADING && list.pages > 1)
  {
    uiButton(LIST_BEFORE, 16, 240, 72, 64, UI_PANEL | UI_REPEAT | (list.page ? 0 : UI_OFF), I_LEFT_28, F_BIG_B, NULL);
    uiButton(LIST_NEXT, 98, 240, 72, 64, UI_PANEL | UI_REPEAT | (list.page < list.pages - 1 ? 0 : UI_OFF), I_RIGHT_28, F_BIG_B, NULL);
    uiTextF(182, 279, 98, UI_LEFT, F_BODY, C_DIM, "%d of %d", list.page + 1, list.pages);
  }

  // without the Pi the stick is the only way
  if (onStick) uiButton(LIST_OTHER, 286, 240, 178, 64, UI_PANEL, I_COMPUTER_28, F_BIG_B, "Computer");
  else uiButton(LIST_OTHER, noPi ? 16 : 286, 240, noPi ? 448 : 178, 64, noPi ? UI_SUN : UI_PANEL, I_USB_28, F_BIG_B, "USB stick");
}

// a folder or a file of the stick, by its number: its path is in infoFile until exitFolder()
static bool enter(uint16_t n) { return enterFolder(n < infoFile.folderCount ? getFoldername(n) : getFilename(n - infoFile.folderCount)); }

static void stickPage(void)
{
  memset(list.item, 0, sizeof(list.item));

  for (uint8_t i = 0; i < CARDS; i++)
  {
    ENTRY * t = &list.item[i];
    uint16_t n = list.page * CARDS + i;

    if (n >= infoFile.folderCount + infoFile.fileCount || !enter(n)) continue;

    t->folder = n < infoFile.folderCount;
    t->f.id = t->folder ? 1 : picStickKey(infoFile.path);
    if (t->folder && strlen(infoFile.path) < MAX_PATH_LEN - 1) strcat(infoFile.path, ".");  // the name ends at the last point
    picParts(infoFile.path, t->f.name, sizeof(t->f.name), t->f.material, &t->f.minutes);
    if (t->folder) t->f.minutes = 0;
    exitFolder();
  }
}

static void turnTo(int16_t page)
{
  list.page = page;
  if (onStick) stickPage();
  else { list.view = V_LOADING; piWantFiles(page * CARDS, CARDS); }
  uiDirtyAll();
}

static void listTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case LIST_BACK:
      if (!onStick || isRootFolder()) { CLOSE_MENU(); return; }
      exitFolder();
      break;

    case LIST_BEFORE:
    case LIST_NEXT:
      turnTo(list.page + (id == LIST_NEXT ? 1 : -1));
      return;

    case LIST_OTHER:
      if (!onStick) { uiOpen(PAGE_STICK); return; }
      CLOSE_MENU();
      if (!uiShows(PAGE_FILES)) uiOpen(PAGE_FILES);
      return;

    default:
      id -= LIST_CARD;
      if (onStick && !enter(list.page * CARDS + id)) return;
      if (list.item[id].folder) break;
      file = list.item[id].f;
      uiOpen(PAGE_READY);
      return;
  }

  // another folder
  list.page = 0;
  look = 1;
}

static void stickTick(void)
{
  bool there = volumeExists(FS_TFT_USB);

  if (!there && list.view != V_NOSTICK)
  {
    clearInfoFile();
    memset(&list, 0, sizeof(list));
    list.view = V_NOSTICK;
    look = 0;
  }
  if (there && list.view == V_NOSTICK) { resetInfoFile(); look = 1; }
  if (!look) return;

  list.view = V_LOADING;
  if (look++ == 1) return;  // now this is painted, and reading the stick takes a moment

  look = 0;
  if ((isRootFolder() && !mountFS()) || !scanPrintFiles()) { list.view = V_BADSTICK; return; }

  uint16_t all = infoFile.folderCount + infoFile.fileCount;

  list.pages = (all + CARDS - 1) / CARDS;
  list.view = all ? V_CARDS : isRootFolder() ? V_NOPRINTS : V_NOPRINTSHERE;
  turnTo(MIN(list.page, MAX(list.pages - 1, 0)));
}

static void filesTick(void)
{
  uint8_t n = 0;

  static const uint8_t instead[] = {[PI_STARTING] = V_STARTING, [PI_OFF] = V_OFF, [PI_KEY] = V_KEY, [PI_OLD] = V_OLD, [PI_SILENT] = V_SILENT};  // of the list. The others: 0

  if (instead[piLive.state]) { list.view = instead[piLive.state]; return; }

  if (!piFilesReady || piFilesTotal < 0)
  { // the cards stay while the Pi looks for something new
    if (list.view != V_CARDS) list.view = V_LOADING;
    return;
  }

  list.pages = (piFilesTotal + CARDS - 1) / CARDS;
  if (list.pages == 0) { list.view = piLive.wifi == WIFI_GOOD ? V_EMPTY : V_NOWIFI; return; }
  if (list.page >= list.pages) { turnTo(list.pages - 1); return; }  // some are gone

  list.view = V_CARDS;
  for (; n < CARDS; n++)
  {
    ENTRY * t = &list.item[n];

    memset(t, 0, sizeof(ENTRY));
    if (list.page * CARDS + n < piFilesTotal) t->f = piFiles[n];
  }
}

static void listTick(void)
{
  __typeof__(list) before = list;
  bool asked = false;

  if (onStick) stickTick(); else filesTick();

  // the pictures come one after the other
  for (uint8_t i = 0; i < CARDS && list.view == V_CARDS; i++)
  {
    ENTRY * t = &list.item[i];

    if (!t->f.id || t->folder) continue;
    t->pic = picState(t->f.id, 'S', &t->slot);
    if (t->pic == PIC_WAITS && !asked)
    {
      if (!onStick) picWantPi(t->f.id, 'S');
      else if (enter(list.page * CARDS + i)) { picWantStick(infoFile.path, t->f.id, 'S'); exitFolder(); }
    }
    asked |= (t->pic == PIC_WAITS || t->pic == PIC_LOADING);
  }

  if (list.view != before.view || list.pages != before.pages) uiDirtyAll();
  for (uint8_t i = 0; i < CARDS; i++)
    if (memcmp(&list.item[i], &before.item[i], sizeof(ENTRY))) uiDirty(16 + i * 153, 56, 142, 174);
}

static void runList(uint8_t page)
{
  static const UI_PAGE p = {listPaint, listTap, listTick};
  bool stick = (page == PAGE_STICK);

  if (!uiMayOpen(page)) return;

  // the same place again after READY
  int16_t first = (backAgain && onStick == stick) ? list.page : 0;

  if (stick && !(backAgain && onStick)) { infoFile.source = FS_TFT_USB; resetInfoFile(); }
  backAgain = false;
  onStick = stick;
  memset(&list, 0, sizeof(list));
  list.page = first;
  list.view = V_LOADING;
  look = stick;
  if (!stick) piWantFiles(first * CARDS, CARDS);

  uiRun(&p);

  if (stick) clearInfoFile(); else piWantFiles(0, 0);
  picWantNothing();
}

void page_FILES(void) { runList(PAGE_FILES); }
void page_STICK(void) { runList(PAGE_STICK); }

//
// READY: "Is the bed empty?"
//

#define WARM_MINUTES 7       // until the first layer: getting warm, measuring. The slicer does not count it
#define SEND_MS      50000   // PiLink.c asks 3 times and gives up after 45 s
#define BEGIN_MS     20000   // it has said yes, now the print must begin

enum { READY_BACK = 1, READY_DELETE, READY_NOTYET, READY_YES };
enum { FIL_RIGHT, FIL_OTHER, FIL_NOKIND, FIL_UNSAID };
enum { DO_NOTHING, DO_START, DO_STARTED, DO_DELETE };

static struct { const char * why; int16_t clock; uint8_t slot, pic, filament, doing; int8_t kindIn; } ask;  // why: it cannot be printed now
static const char * said;     // what went wrong with it
static uint32_t since;
static const char again[] = "It did not start. Try again.";
static bool gone;             // the file is not the same any more, or the path was cut

static const UI_KINDDATA * kindIn(void) { return uiPrefs.kindIn >= 0 && uiPrefs.kindIn < 3 ? &uiPrefs.kind[uiPrefs.kindIn] : NULL; }

static uint8_t filamentFits(void)
{
  int8_t need = uiKindFor(file.material);

  if (!file.material[0] || file.material[0] == '-') return FIL_UNSAID;
  if (need < 0) return FIL_NOKIND;
  return kindIn() && kindIn()->material == uiPrefs.kind[need].material ? FIL_RIGHT : FIL_OTHER;
}

static const char * whyNot(void)  // NULL: it can be printed
{
  static const char busy[] = "The printer is busy. One" NBSP "moment.";

  if (said) return said;
  if (!infoHost.connected || uiHalted()) return "The printer does not answer.";
  if (printGuardPrinterWorks() || uiJobRuns() || uiWizardOpen() || infoHost.status != HOST_STATUS_IDLE) return busy;
  if (onStick) return volumeExists(FS_TFT_USB) ? NULL : "The USB stick is out.";

  switch (piLive.state)
  {
    case PI_READY:     return NULL;
    case PI_NOPRINTER: return "OctoPrint is not connected to the printer.";
    case PI_HELD:      return "The Wi-Fi part comes back, one moment.";
    case PI_PRINTING:
    case PI_PAUSED:
    case PI_ENDING:    return busy;
    default:           return "The Wi-Fi part is not ready.";
  }
}

static bool mayPrint(void) { return !gone && (!ask.why || ask.why == said) && ask.filament != FIL_NOKIND; }

static void readyRead(void)
{
  if (onStick) picWantStick(infoFile.path, file.id, 'L'); else picWantPi(file.id, 'L');
  ask.pic = picState(file.id, 'L', &ask.slot);
  ask.clock = piLive.clock;
  ask.kindIn = uiPrefs.kindIn;
  ask.filament = filamentFits();
  ask.why = whyNot();
}

static void readyWhen(char * out, uint8_t size)
{
  uint32_t t = ask.clock + file.minutes + WARM_MINUTES;
  uint8_t later = t / 1440;

  t %= 1440;
  if (later == 0) snprintf(out, size, "Ready at about %d:%02d", (int) t / 60, (int) t % 60);
  else if (later == 1) snprintf(out, size, "Tomorrow about %d:%02d", (int) t / 60, (int) t % 60);
  else snprintf(out, size, "Ready in about %d days", later);
}

static void readyPaint(void)
{
  char text[64];
  int16_t y = 88;
  UI_COL color = C_HOT;

  if (ask.doing) uiHead(UI_NONE, file.name, true);
  else uiHeadIcon(READY_BACK, file.name, READY_DELETE, I_TRASH_28);

  uiModel(16, 56, 206, 170, ask.slot, ask.pic == PIC_READY || ask.pic == PIC_NONE ? 1000 : 0);

  if (file.minutes)
  {
    minutesText(text, sizeof(text), file.minutes);
    uiText(238, y, 226, UI_LEFT, F_VALUE, C_TEXT, text);
    if (ask.clock >= 0)
    {
      readyWhen(text, sizeof(text));
      uiText(238, 116, 226, UI_LEFT, F_BODY, C_DIM, text);
    }
    y = ask.clock >= 0 ? 146 : 118;
  }

  const UI_KINDDATA * in = kindIn();

  static const char * const needs[] = {[FIL_RIGHT] = "Right filament: %s", [FIL_OTHER] = "Put in %s first", [FIL_NOKIND] = "This print needs %s. Ask your helper."};

  if (ask.filament == FIL_RIGHT) color = C_ICE;
  if (ask.filament == FIL_UNSAID)
  {
    color = C_TEXT;
    snprintf(text, sizeof(text), in ? "Is the right filament in? %s is in the printer." : "Is the right filament in?", in ? in->name : "");
  }
  else if (ask.filament == FIL_OTHER && uiPrefs.kindIn == UI_KIND_UNKNOWN)
  {
    color = C_TEXT;
    snprintf(text, sizeof(text), "This print needs %s", file.material);
  }
  else snprintf(text, sizeof(text), needs[ask.filament], file.material);

  if (ask.filament != FIL_UNSAID || !ask.why) uiTextBox(238, y, 226, 25, 2, UI_LEFT, F_BODY_B, color, text);

  if (ask.doing)
  {
    uiText(16, 268, 448, UI_CENTER, F_BIG, C_DIM, ask.doing == DO_DELETE ? "Deleting it" : "Sending it to the printer");
    for (uint8_t i = 0; i < 3; i++) uiDisc(212 + i * 28, 294, 6, i == (OS_GetTimeMs() - since) / 500 % 3 ? C_SUN : C_PANEL2);
    return;
  }

  // there is nothing to ask if it cannot be printed
  if (ask.why) uiTextBox(238, 196, 226, 23, 2, UI_LEFT, F_SMALL_B, ask.why == said ? C_HOT : C_TEXT, ask.why);
  else if (mayPrint()) uiText(238, 222, 226, UI_LEFT, F_VALUE, C_TEXT, "Is the bed empty?");

  uiButton(READY_NOTYET, 16, 240, 180, 64, UI_PANEL, I_NONE, F_BIG_B, "Not yet");
  uiButton(READY_YES, 212, 240, 252, 64, UI_SUN | (mayPrint() ? 0 : UI_OFF), I_NONE, F_BIG_B, "Yes, print it");
}

static void readyDo(uint8_t what)
{
  ask.doing = what;
  since = OS_GetTimeMs();
  uiDirtyAll();
}

static bool filamentIsIn(void)  // true: go on
{
  if (ask.filament != FIL_OTHER) return true;

  UI_ANSWER a = filamentAsk(uiKindFor(file.material), file.material);

  if (a == UI_ASK_RIGHT) uiOpen(PAGE_FILPICK);
  return a == UI_ASK_LEFT;
}

static void yes(void)
{
  said = NULL;
  if (!filamentIsIn() || !uiSettleChanges()) return;

  readyRead();  // the questions may have taken a while
  if (!uiShows(PAGE_READY) || !mayPrint()) return;

  if (!onStick)
  {
    if (piStart(file.id)) readyDo(DO_START); else said = again;
    return;
  }

  infoFile.source = FS_TFT_USB;
  startPrinting();
  if (isPrinting()) return;

  gone = true;  // and the path is that of the folder again
  CLOSE_MENU();
  uiTell(I_WARN_38, "It did not start", "The file on the stick cannot be read.");
}

static void askDelete(void)
{
  char question[45];

  snprintf(question, sizeof(question), "Delete %s?", file.name);
  if (uiAsk(&(UI_ASK) {question, "It cannot be brought back.", "Delete", NULL, "Keep it", UI_REDBUTTON, I_TRASH_38}) != UI_ASK_LEFT) return;

  if (onStick ? f_unlink(infoFile.path) == FR_OK : piDelete(file.id))
  {
    if (onStick) CLOSE_MENU(); else readyDo(DO_DELETE);
  }
  else said = "It was not deleted. Try again.";
}

static void readyTap(uint8_t id, UI_EVENT event)
{
  if (id == READY_YES) yes();
  else if (id == READY_DELETE) askDelete();
  else CLOSE_MENU();
}

static void answerRead(void)  // of the Pi
{
  static const char busy[] = "The printer is busy.";
  PI_RESULT r = piResult();
  bool late = OS_GetTimeMs() - since > (ask.doing == DO_STARTED ? BEGIN_MS : SEND_MS);

  UI_WATCH((OS_GetTimeMs() - since) / 500, 204, 286, 72, 16);

  if (ask.doing == DO_STARTED || r == PI_WAIT)
  { // when it has begun, PRINT opens by itself
    if (!late) return;
    r = PI_NOANSWER;
  }
  else if (r == PI_DONE && ask.doing == DO_START) { readyDo(DO_STARTED); return; }

  if (ask.doing == DO_DELETE)
  {
    if (r == PI_DONE || r == PI_GONE) { CLOSE_MENU(); return; }
    said = (r == PI_BUSY) ? busy : "It was not deleted. Try again.";
  }
  else
  {
    said = r == PI_GONE ? "This file has changed. Choose it again." : r == PI_BUSY ? busy : r == PI_NOANSWER ? "No answer. Look at the printer." : again;
    gone = (r == PI_GONE);
  }
  ask.doing = DO_NOTHING;
}

static void readyTick(void)
{
  __typeof__(ask) before = ask;

  if (ask.doing) answerRead();
  readyRead();

  if (ask.pic != before.pic || ask.slot != before.slot) uiDirty(16, 56, 206, 170);
  if (ask.why != before.why || ask.clock != before.clock || ask.kindIn != before.kindIn || ask.doing != before.doing) uiDirtyAll();
}

void page_READY(void)
{
  static const UI_PAGE p = {readyPaint, readyTap, readyTick};

  if (!uiMayOpen(PAGE_READY)) return;

  said = NULL;
  gone = false;
  memset(&ask, 0, sizeof(ask));
  if (!file.name[0]) strcpy(file.name, "Print");
  readyRead();
  uiRun(&p);
  picWantNothing();

  if (isPrinting() || uiInStack(PAGE_READY)) return;  // something lies over it, and it comes back
  if (onStick && !gone) exitFolder();
  backAgain = uiShows(onStick ? PAGE_STICK : PAGE_FILES);
}
