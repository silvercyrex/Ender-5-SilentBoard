// The printer and the screen as machines: counters, switches, card, terminal, restart, and the own buttons. See design/parts/5.md, 5.12
#include "ui_kit.h"
#include "includes.h"
#include "ui_frame.h"
#include "ui_inside.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "WiFiLink.h"

extern char uiFirmware[64], uiMachine[32];  // ui_glue.c, from M115

// "Back" is right and yellow
bool uiSure(const char * question, const char * text, const char * yes, uint8_t kind)
{
  return uiAsk(&(UI_ASK) {question, text, yes, NULL, "Back", kind, kind == UI_REDBUTTON ? I_WARN_38 : I_NONE}) == UI_ASK_LEFT;
}

void uiGood(const char * text)      { uiNotice(I_CHECK_28, C_ICE, text); }
static void note(const char * text) { uiNotice(I_INFO_28, C_SUN, text); }

static void closeTap(uint8_t id, UI_EVENT event) { CLOSE_MENU(); }

// one line of a page that only shows something
static void line(int16_t base, const char * name, const char * value)
{
  int16_t w = uiTextWidth(F_BODY, name);

  uiText(16, base, w + 1, UI_LEFT, F_BODY, C_DIM, name);
  uiText(28 + w, base, 436 - w, UI_RIGHT, F_BODY_B, C_TEXT, value);
}

void page_SYSTEM(void)
{
  static const UI_TILE tiles[8] = {{PAGE_ABOUT, I_INFO_38}, {PAGE_STATS, I_COUNTER_38}, {PAGE_SWITCHES, I_SWITCH_38}, {PAGE_CARD, I_CARD_38},
                                   {PAGE_SCREEN, I_SCREEN_38}, {PAGE_MESSAGES, I_MESSAGE_38}, {PAGE_TERMINAL, I_TERMINAL_38}, {PAGE_RESTART, I_POWER_38}};

  uiHub(PAGE_SYSTEM, tiles);
}

//
// One question to the printer, as a job without a page: it knows when the answer is complete, and it ends by itself
//

static const char * question;
static bool (* questionLine)(const char * text);
static bool answered;

static const char * questionNext(uint8_t step) { return step ? NULL : question; }
static bool questionTakes(const char * text)   { questionLine(text); return true; }
static void questionEnd(uint8_t how)           { answered = (how == UI_END_DONE); }

bool uiQuestion(const char * gcode, bool (* line)(const char * text))
{
  static const UI_JOB job = {NULL, NULL, questionNext, questionTakes, NULL, questionEnd, NULL, UI_STOP_NEVER, NULL};
  uint32_t start = OS_GetTimeMs();  // 0: told already

  question = gcode;
  questionLine = line;
  answered = false;
  if (!uiJobStart(&job)) { note("Not possible now"); return false; }

  uiBehind(true);
  while (uiJobRuns())
  {
    loopProcess();
    if (start && OS_GetTimeMs() - start > 1000)
    {
      start = 0;
      note("The printer is busy");
      uiFlush();
    }
  }
  uiBehind(false);
  return answered;
}

//
// About
//

#define SPACE   "224 x 230 x 300 mm"
#define HOTTEST "nozzle 240\xC2\xB0, bed 115\xC2\xB0"
_Static_assert(FRAME_X_MAX - FRAME_X_MIN == 224 && FRAME_Y_MAX == 230 && FRAME_Z_MAX == 300 && FRAME_MAX_NOZZLE == 240 && FRAME_MAX_BED == 115, "the words above");

static void aboutPaint(void)
{
  uint8_t n = strcspn(uiFirmware, "(");  // "Marlin 2.1.3 (Dec 28 2026 10:11:12)"
  char text[40];

  uiHead(1, "About", true);

  line(80, "Printer", uiMachine);
  snprintf(text, sizeof(text), "%.*s", n - (uiFirmware[n] != 0), uiFirmware);  // without the space
  line(110, "Its program", text);
  snprintf(text, sizeof(text), "%.11s", uiFirmware[n] ? uiFirmware + n + 1 : "...");
  line(140, "Made on", text);
  line(170, "Program of the screen", STRINGIFY(SOFTWARE_VERSION) ", own pages");
  line(200, "Wi-Fi", wifiInfo->state == WIFI_CONNECTED ? wifiInfo->ssid : "not connected");
  line(230, "Address", wifiInfo->state == WIFI_CONNECTED ? wifiInfo->ip : "-");
  line(260, "Print space", SPACE);
  line(290, "Hottest", HOTTEST);
}

void page_ABOUT(void)
{
  static const UI_PAGE p = {aboutPaint, closeTap, NULL};

  if (uiMayOpen(PAGE_ABOUT)) uiRun(&p);
}

//
// Counters
//

static char stat[6][20];  // in the order of the page

static bool statsLine(const char * text)
{ // "Stats: Prints: 12, Finished: 10, Failed: 2", "Stats: Total time: 1d 2h 3m 4s, Longest job: 5h 6m 7s"
  static const char * const key[] = {"Prints: ", "Finished: ", "Failed: ", "Total time: ", "Longest job: ", "used: "};

  for (uint8_t i = 0; i < 6; i++)
  {
    const char * p = strstr(text, key[i]);

    if (!p) continue;
    p += strlen(key[i]);
    strncpy_no_pad(stat[i], p, MIN(sizeof(stat[i]), strcspn(p, ",\r\n") + 1));
    uiDirtyAll();
  }

  return true;
}

enum { STATS_OK = 1, STATS_ZERO };

static void statsPaint(void)
{
  static const char * const name[] = {"Prints", "Finished", "Not finished", "Printing time", "Longest print", "Filament"};

  uiHead(STATS_OK, "Counters", true);

  for (uint8_t i = 0; i < 6; i++)
  {
    const char * value = stat[i][0] ? stat[i] : "...";
    int16_t x = 16 + 153 * i;

    if (i > 2) { line(89 + 27 * i, name[i], value); continue; }
    uiBox(x, 56, 142, 88, 14, C_PANEL, C_PANEL);
    uiText(x, 104, 142, UI_CENTER, F_H1, C_TEXT, value);
    uiText(x, 131, 142, UI_CENTER, F_SMALL, C_DIM, name[i]);
  }

  uiButton(STATS_ZERO, 16, 240, 180, 64, UI_PANEL | (isPrinting() ? UI_OFF : 0), I_NONE, F_BIG_B, "Set to zero");
  uiButton(STATS_OK, 212, 240, 252, 64, UI_SUN, I_NONE, F_BIG_B, "OK");
}

static void statsTap(uint8_t id, UI_EVENT event)
{
  if (id == STATS_OK) CLOSE_MENU();
  else if (uiSure("Set all counters to zero?", "They cannot be brought back.", "Set to zero", UI_REDBUTTON) && uiSend("M78 S78") == UI_SENT) uiSend("M78");
}

void page_STATS(void)
{
  static const UI_PAGE p = {statsPaint, statsTap, NULL};

  if (!uiMayOpen(PAGE_STATS)) return;

  memset(stat, 0, sizeof(stat));
  uiListen(statsLine);
  uiSend("M78");
  uiRun(&p);
  uiListen(NULL);
}

//
// Switches: M119 again and again
//

static uint8_t pressed[3];  // 0: not known, 1: free, 2: pressed
static bool switchAnswer;   // the last question is answered
static uint32_t switchAsked;

static bool switchLine(const char * text)
{ // "x_max: open", "z_min: TRIGGERED"
  static const char * const key[] = {"x_max: ", "y_max: ", "z_"};

  for (uint8_t i = 0; i < 3; i++)
  {
    if (strncmp(text, key[i], strlen(key[i]))) continue;

    uint8_t now = strstr(text, "TRIGGERED") ? 2 : 1;

    if (now != pressed[i]) uiDirty(16, 56 + 62 * i, 448, 56);
    pressed[i] = now;
    switchAnswer = true;
  }

  return true;
}

static void switchPaint(void)
{
  static const char * const name[] = {"Left and right", "Front and back", "Height sensor"}, * const state[] = {"...", "free", "pressed"};

  uiHead(1, "Switches", true);

  for (uint8_t i = 0; i < 3; i++)
  {
    int16_t y = 56 + 62 * i;
    bool on = pressed[i] == 2;

    uiBox(16, y, 448, 56, 12, on ? C_TEXT : C_PANEL, on ? C_TEXT : C_PANEL);
    uiText(30, y + 37, 260, UI_LEFT, F_BIG_B, on ? C_BG : C_TEXT, name[i]);
    uiText(300, y + 37, 150, UI_RIGHT, F_BIG_B, on ? C_BG : C_DIM, state[pressed[i]]);
  }

  uiTextBox(16, 266, 448, 26, 2, UI_LEFT, F_BODY, C_DIM, "Press each one with the finger and watch. The sensor has a better test on the page Bed.");
}

static void switchTick(void)
{
  uint32_t now = OS_GetTimeMs();

  if (now - switchAsked < (switchAnswer ? 1000 : 5000) || uiFree() < 5) return;

  if (!switchAnswer && pressed[0]) { memset(pressed, 0, sizeof(pressed)); uiDirtyAll(); }  // an old answer says nothing
  switchAsked = now;
  switchAnswer = false;
  uiSend("M119");
}

void page_SWITCHES(void)
{
  static const UI_PAGE p = {switchPaint, closeTap, switchTick};

  if (!uiMayOpen(PAGE_SWITCHES)) return;

  memset(pressed, 0, sizeof(pressed));
  switchAnswer = true;
  switchAsked = 0;
  uiListen(switchLine);
  uiRun(&p);
  uiListen(NULL);
}

//
// Lines of text, for TERMINAL and for the list of CARD. Never both at once
//

static bool termOpen = false;  // the lines of TERMINAL are in the store
static char store[2048];
static uint16_t used;

//
// Card on the board of the printer
//

static bool listing, cardWord;

static bool cardLine(const char * text)
{ // the files between "Begin file list" and "End file list": "PLANTPOT.GCO 123456 Plant pot.gcode", the long name only if it has one
  size_t n = strcspn(text, "\r\n");

  if (strstr(text, "End file")) listing = false;
  if (listing && used + n + 1 <= sizeof(store))
  {
    memcpy(store + used, text, n);
    used += n;
    store[used++] = '\0';
  }
  if (strstr(text, "Begin file")) listing = cardWord = true;
  if (strstr(text, "card ok") || strstr(text, "card released") || strstr(text, "File deleted")) cardWord = true;
  return true;
}

static bool cardAsk(const char * gcode)
{
  used = 0;
  termOpen = listing = cardWord = false;
  return uiQuestion(gcode, cardLine) && cardWord;
}

static void noCard(void) { if (answered) uiTell(I_CARD_38, "No card", "The slot is on the board inside the printer."); }

static void cardFiles(void)
{
  if (!cardAsk("M20 L")) { noCard(); return; }

  const char * items[40], * file[40];
  uint8_t n = 0;

  for (char * p = store, * next; p < store + used && n < COUNT(items); p = next)
  {
    char * size = strchr(p, ' '), * name = size ? strchr(size + 1, ' ') : NULL;

    next = p + strlen(p) + 1;
    if (size) *size = '\0';
    file[n] = p;
    items[n++] = name ? name + 1 : p;
  }
  if (n == 0) { note("The card is empty"); return; }

  int8_t i = uiSheet("Delete which file?", items, n, -1);

  if (i < 0) return;

  char text[48], command[64];

  snprintf(text, sizeof(text), "Delete %.34s?", items[i]);
  snprintf(command, sizeof(command), "M30 %s", file[i]);

  if (!uiSure(text, "It cannot be brought back.", "Delete", UI_REDBUTTON)) return;
  if (cardAsk(command)) uiGood("Deleted");
  else if (answered) uiTell(I_WARN_38, "That did not work", "The file is still on the card.");
}

static void cardDo(const char * gcode, const char * text)
{
  if (cardAsk(gcode)) uiGood(text);
  else noCard();
}

static void cardOut(void) { cardDo("M22", "You can take it out now"); }
static void cardIn(void)  { cardDo("M21", "The card is ready"); }

void page_CARD(void)
{
  static const UI_ACTION actions[] = {
    {"Files on the card", "Look and delete. To print, use a stick", F_NOPRINT, cardFiles},
    {"Take the card out", "", F_NOPRINT, cardOut},
    {"Card is in again", "", F_NOPRINT, cardIn}};
  static const UI_LIST list = {PAGE_CARD, actions, COUNT(actions)};

  uiListPage(&list);
}

//
// Commands that a person has written: TERMINAL and own buttons
//

// Marlin knows only big letters. The words of M117 and M118 stay as they are. "|" begins another command
static void bigLetters(char * text)
{
  bool words = false;

  for (uint8_t n = 0; *text; text++, n++)
  {
    if (*text == '|') words = false;
    if (!words && *text >= 'a' && *text <= 'z') *text -= 32;
    if (n >= 3 && (!strncmp(text - 3, "M117", 4) || !strncmp(text - 3, "M118", 4))) words = true;
  }
}

// R41: not hotter than anywhere else on this screen
static bool tooHot(const char * text)
{
  text = strchr(text, 'M');  // there may be spaces or a line number in front
  if (!text) return false;

  uint16_t code = atoi(text + 1);
  bool bed = code == 140 || code == 190 || (code == 303 && strstr(text, "E-1"));

  if (!bed && code != 104 && code != 109 && code != 303) return false;

  for (text++; *text; text++)
    if ((*text == 'S' || *text == 'R' || *text == 'B') && atoi(text + 1) > (bed ? FRAME_MAX_BED : FRAME_MAX_NOZZLE)) return true;

  return false;
}

static void tellHot(void) { uiTell(I_WARN_38, "This is too hot", "The nozzle may have 240\xC2\xB0 and the bed 115\xC2\xB0 at most."); }

//
// Terminal
//

#define TERM_LINES 8
#define TERM_W     360

enum { TERM_BACK = 1, TERM_UP, TERM_DOWN, TERM_DEBUG, TERM_WRITE };

static uint8_t up;           // so many lines further up than the newest one
static uint8_t debug;        // flags of M111, from its answer
static const char * termFirst = NULL;

static uint8_t lineCount(void)
{
  uint8_t n = 0;

  for (uint16_t i = 0; i < used; i++) n += store[i] == '\n';
  return n;
}

// the first letter says who it comes from: '>' the screen, ' ' the printer
static void putLine(const char * text, uint8_t n, char who)
{
  while (used + n + 2 > sizeof(store) || lineCount() >= 200)
  { // the oldest one goes
    uint16_t old = (char *) memchr(store, '\n', used) - store + 1;

    used -= old;
    memmove(store, store + old, used);
  }

  store[used] = who;
  memcpy(store + used + 1, text, n);
  store[used + n + 1] = '\n';
  used += n + 2;
  if (up) up = MIN(up + 1, MAX(lineCount(), TERM_LINES) - TERM_LINES);  // what one reads stays where it is
}

// every line while this page is open. So none of them comes as a notice too
static bool termLine(const char * text)
{
  static const char * const words[] = {"ECHO", "INFO", "ERRORS", "DRYRUN", "COMM"};

  if (strncmp(text, "echo:DEBUG:", 11)) return true;

  debug = 0;
  for (uint8_t i = 0; i < COUNT(words); i++) debug |= (strstr(text, words[i]) != NULL) << i;
  return true;
}

void terminalCache(const char * text, uint16_t length, SERIAL_PORT_INDEX port, TERMINAL_SRC src)
{
  char part[80];

  if (!strncmp(text, "ui ", 3) || !strncmp(text, "M118 P1 ui ", 11)) return;  // our own marks

  while (length)
  {
    uint8_t n = 0, fit;

    for (; n < sizeof(part) - 1 && n < length && ((uint8_t) text[n] >= ' ' || text[n] == '\t'); n++) part[n] = text[n] == '\t' ? ' ' : text[n];
    if (n == 0) { text++; length--; continue; }  // the end of a line
    part[n] = '\0';

    // as many letters as fit, best up to a space
    for (fit = n; uiTextWidth(F_SMALL, part) > TERM_W; part[fit] = '\0') fit--;
    if (fit < n)
    {
      char * space = strrchr(part + 20, ' ');

      if (space) fit = space - part + 1;
      while ((text[fit] & 0xC0) == 0x80) fit--;  // not inside of a letter of two bytes
    }

    putLine(part, fit, src == SRC_TERMINAL_GCODE ? '>' : ' ');
    text += fit;
    length -= fit;
  }

  uiDirty(16, 56, 448, 176);
}

static void termPaint(void)
{
  uint8_t all = lineCount(), first = MAX(all, TERM_LINES + up) - TERM_LINES - up;
  const char * p = store;

  uiHead(TERM_BACK, "Terminal", true);
  uiBox(16, 56, 384, 176, 12, C_SHADOW, C_SHADOW);

  for (uint8_t i = 0; i < first; i++) p = strchr(p, '\n') + 1;
  for (uint8_t i = 0; i < TERM_LINES && first + i < all; i++)
  {
    uint8_t n = strcspn(p + 1, "\n");

    uiTextF(28, 78 + 21 * i, TERM_W + 8, UI_LEFT, F_SMALL, *p == '>' ? C_ICE : C_TEXT, "%.*s", n, p + 1);
    p += n + 2;
  }

  uiButton(TERM_UP, 408, 56, 56, 84, UI_PANEL | UI_REPEAT | (first ? 0 : UI_OFF), I_UP_28, F_BIG_B, NULL);
  uiButton(TERM_DOWN, 408, 148, 56, 84, UI_PANEL | UI_REPEAT | (up ? 0 : UI_OFF), I_DOWN_28, F_BIG_B, NULL);
  uiTwo(TERM_DEBUG, I_NONE, "Debug", TERM_WRITE, I_NONE, "Write");
}

static void debugSheet(void)
{
  static const char * const words[] = {"Echo", "Info", "Errors", "Dry run, no heat", "Talk"};
  char text[5][40];
  const char * items[5];

  for (uint8_t i = 0; i < 5; i++)
  {
    snprintf(text[i], sizeof(text[i]), "%s: %s", words[i], debug >> i & 1 ? "on" : "off");
    items[i] = text[i];
  }

  int8_t i = uiSheet("Debug", items, 5, -1);

  if (i < 0) return;

  debug ^= 1 << i;
  snprintf(text[0], sizeof(text[0]), "M111 S%u", debug);
  uiSend(text[0]);
}

static void writeCommand(void)
{
  char text[91] = "";

  if (!uiTypeText("Command", "Send", text, sizeof(text), false) || !text[0]) return;

  bigLetters(text);
  up = 0;
  if (tooHot(text)) tellHot();
  else if (!infoHost.connected) note("The printer does not answer");  // it would come out much later, as a surprise
  else if (uiSend(text) == UI_REFUSED) note("The printer has stopped");
}

static void termTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case TERM_BACK:
      CLOSE_MENU();
      if (debug & 8) note("Dry run is on: nothing gets warm");
      break;
    case TERM_UP:    up = MIN(up + 4, lineCount() - TERM_LINES); break;
    case TERM_DOWN:  up = MAX(up, 4) - 4; break;
    case TERM_DEBUG: debugSheet(); break;
    case TERM_WRITE: writeCommand(); break;
  }
  uiDirtyAll();
}

void page_TERMINAL(void)
{
  static const UI_PAGE p = {termPaint, termTap, NULL};

  if (!uiMayOpen(PAGE_TERMINAL)) return;

  if (!termOpen)
  {
    termOpen = true;
    used = up = 0;
    if (infoHost.connected) uiSend(termFirst ? termFirst : "M111");  // tells what is on, and shows that the printer listens
    termFirst = NULL;
  }

  uiListen(termLine);
  uiRun(&p);
  uiListen(NULL);
  termOpen = uiInStack(PAGE_TERMINAL);
}

void terminalAsk(const char * gcode)
{
  termFirst = gcode;
  uiOpen(PAGE_TERMINAL);
}

//
// Stop and restart. All of them ask. Two of them work after a halt too, see 5.10
//

static bool stopped(void)
{
  if (uiHalted()) note("The printer has stopped already");
  return uiHalted();
}

enum { STOP_ALL, STOP_WAIT, STOP_GO_ON, STOP_RESTART };

// straight to the port: after a halt BTT's queue may wait for an "ok" that never comes
static void stopAsk(uint8_t i)
{
  static const struct { const char * question, * text, * yes, * gcode; } ask[] = {
    {"Stop everything now?", "The printer must be switched off and on afterwards.", "Stop now", "M112\n"},
    {"Skip the waiting?", "It goes on without the right heat. Too cold a nozzle cannot push filament.", "Skip it", "M108\n"},
    {"Go on after an error?", "Only if the reason is gone. After a full halt only switching off helps.", "Go on", "M999 S1\n"},  // S1: keeps the lines that wait in the printer, else it asks for them again
    {"Restart the printer board?", "The heaters go off, what is not saved is lost. After a full halt only switching off helps.", "Restart", "M997\n"}};

  if (i < STOP_GO_ON && stopped()) return;
  if (!uiSure(ask[i].question, ask[i].text, ask[i].yes, i == STOP_ALL ? UI_REDBUTTON : UI_PANEL)) return;

  uiHaltAsks = (i == STOP_GO_ON);  // N7: the screen looks normal again only when the printer answers, or starts
  sendEmergencyCmd(ask[i].gcode);
  if (i < STOP_GO_ON) return;
  uiGoHome();
  note("Sent. Wait until the printer answers");
}

static void emergency(void) { stopAsk(STOP_ALL); }
static void skipWait(void)  { stopAsk(STOP_WAIT); }
static void goOn(void)      { stopAsk(STOP_GO_ON); }
static void restart(void)   { stopAsk(STOP_RESTART); }

// N11: M410 while it homes or taps would be a halt. So first a harmless command: when it is answered, nothing of that kind runs
static const char * quickNext(uint8_t step) { return step ? NULL : "M114"; }

static void quickEnd(uint8_t how)
{
  if (how != UI_END_DONE) return;
  sendEmergencyCmd("M410\n");
  uiGood("All moves are stopped");
}

static void quickStop(void)
{
  static const UI_JOB job = {"Stop all moves", "It stops as soon as the printer listens. If it is finding its start, it does that first.", quickNext, NULL, NULL, quickEnd, NULL, UI_STOP_NEXT, NULL};

  if (!stopped() && uiSure("Stop all moves?", "The head stops where it is.", "Stop them", UI_PANEL) && !uiJobStart(&job)) note("Not possible now");
}

static void allOff(void)
{
  if (stopped() || !uiSure("Everything off?", "Heaters, fan and motors. The head must find its start again afterwards.", "All off", UI_PANEL)) return;

  uiTarget(NOZZLE0, 0);
  uiTarget(BED, 0);
  uiSend("M107");
  uiSend("M84");
  uiSend("M81");  // the last one: it waits for the moves and a second more
}

void page_RESTART(void)
{
  static const UI_ACTION actions[] = {
    {"Emergency stop", "All off at once. Then switch it off", F_CONFIRM, emergency},
    {"Skip the waiting", "Goes on without the heat", F_CONFIRM, skipWait},
    {"Stop all moves", "The head stops where it is", F_CONFIRM | F_NOPRINT, quickStop},
    {"Everything off", "Heaters, fan and motors", F_CONFIRM | F_NOPRINT, allOff},
    {"Go on after an error", "Only if the reason is gone", F_CONFIRM | F_NOPRINT, goOn},
    {"Restart the printer board", "Like off and on", F_CONFIRM | F_NOPRINT, restart}};
  static const UI_LIST list = {PAGE_RESTART, actions, COUNT(actions)};

  uiListPage(&list);
}

//
// Own buttons
//

enum { OWN_BACK = 1, OWN_CHANGE, OWN_FIRST };

static bool changing;
static uint8_t own;            // the one that runs
static int16_t ownNozzle, ownBed;
static char ownPart[92];

// one part of "G28|G1 X50 F3000". false: there is none
static bool partOf(const char * commands, uint8_t want, char * out)
{
  for (;; commands++)
  {
    size_t n = strcspn(commands, "|");

    while (*commands == ' ' && n) { commands++; n--; }
    if (n && want-- == 0)
    {
      memcpy(out, commands, n);
      out[n] = '\0';
      return true;
    }
    commands += n;
    if (!*commands) return false;
  }
}

static const char * ownNext(uint8_t step) { return partOf(uiPrefs.own[own].commands, step, ownPart) ? ownPart : NULL; }

static void ownEnd(uint8_t how)
{
  if (how == UI_END_FOREIGN || how == UI_END_HALTED) return;

  // as the printer was before: absolute moves, and after a Stop also the heat
  uiSend("G90");
  uiSend("M82");
  if (how == UI_END_DONE) { uiGood("Done"); return; }

  uiTarget(NOZZLE0, ownNozzle);
  uiTarget(BED, ownBed);
}

static void ownRun(void)
{
  static UI_JOB job = {NULL, "The printer does what this button says. Keep your hands out.", ownNext, NULL, NULL, ownEnd, NULL, UI_STOP_MOVE, NULL};
  const char * name = uiPrefs.own[own].name;
  char question[24];

  job.title = name[0] ? name : "Own button";
  snprintf(question, sizeof(question), "%s?", job.title);
  if (!uiSure(question, uiPrefs.own[own].commands, "Do it", UI_PANEL)) return;

  ownNozzle = heatGetTargetTemp(NOZZLE0);
  ownBed = heatGetTargetTemp(BED);
  if (!uiJobStart(&job)) note("Not possible now");
}

static void typeCommands(uint8_t i)
{
  char text[sizeof(uiPrefs.own[0].commands)], part[sizeof(text)];

  strcpy(text, uiPrefs.own[i].commands);
  if (!uiTypeText("Commands, with | between", "Use it", text, sizeof(text), false)) return;

  bigLetters(text);
  for (uint8_t k = 0; partOf(text, k, part); k++)
    if (tooHot(part)) { tellHot(); return; }

  strcpy(uiPrefs.own[i].commands, text);
  uiPrefsChanged();
}

static void typeName(uint8_t i)
{
  if (uiTypeText("Name of the button", "Use it", uiPrefs.own[i].name, sizeof(uiPrefs.own[i].name), false)) uiPrefsChanged();
}

static void ownChange(uint8_t i)
{
  static const char * const items[] = {"Name", "Commands", "Empty it"};

  if (!uiPrefs.own[i].commands[0])
  { // a new one
    typeCommands(i);
    if (uiPrefs.own[i].commands[0]) typeName(i);
    return;
  }

  int8_t what = uiSheet(uiPrefs.own[i].name[0] ? uiPrefs.own[i].name : "Own button", items, 3, -1);

  if (what == 0) typeName(i);
  if (what == 1) typeCommands(i);
  if (what == 2 && uiSure("Empty this button?", uiPrefs.own[i].commands, "Empty it", UI_PANEL))
  {
    memset(&uiPrefs.own[i], 0, sizeof(uiPrefs.own[i]));
    uiPrefsChanged();
  }
}

static void ownPaint(void)
{
  uiHead(OWN_BACK, "Own buttons", true);

  for (uint8_t i = 0; i < 6; i++)
  {
    bool empty = !uiPrefs.own[i].commands[0];
    const char * name = uiPrefs.own[i].name[0] ? uiPrefs.own[i].name : "Own button";

    uiButton(OWN_FIRST + i, 16 + 153 * (i % 3), 56 + 92 * (i / 3), 142, 82, UI_PANEL | UI_COLUMN, empty ? I_PLUS_28 : I_NONE, F_SMALL_B, empty ? NULL : name);
  }

  uiButton(OWN_CHANGE, 16, 240, 180, 64, changing ? UI_PICK : UI_PANEL, I_EDIT_28, F_BIG_B, "Change");
  uiTextBox(212, changing ? 267 : 280, 252, 26, 2, UI_LEFT, F_BODY, C_DIM, changing ? "Tap the one that you want to change." : "Plus makes a new button.");
}

static void ownTap(uint8_t id, UI_EVENT event)
{
  uint8_t i = id - OWN_FIRST;

  if (id == OWN_BACK) CLOSE_MENU();
  else if (id == OWN_CHANGE) changing = !changing;
  else if (changing || !uiPrefs.own[i].commands[0]) { ownChange(i); changing = false; }
  else { own = i; ownRun(); }
  uiDirtyAll();
}

void page_OWN(void)
{
  static const UI_PAGE p = {ownPaint, ownTap, NULL};

  if (!uiMayOpen(PAGE_OWN)) return;

  uiRun(&p);
  if (!uiInStack(PAGE_OWN)) changing = false;
}
