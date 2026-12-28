// Questions, messages and faults. The names of BTT's Popup.c and Notification.c stay, so the backend does not change
#include "ui_kit.h"
#include "includes.h"
#include "PiLink.h"
#include "LineGuard.h"
#include "PrintGuard.h"
#include "ui_pages.h"
#include "ui_printer.h"

//
// The page of a question
//

enum { ASK_LEFT = 1, ASK_MIDDLE, ASK_RIGHT };

static UI_ASK shown;
static UI_ANSWER answer;

static void askPaint(void)
{
  // count the lines first: a short question stands a little lower, so that it does not hang at the top
  int16_t x = shown.icon == I_NONE ? 16 : 68;
  uint8_t lines = uiTextBox(x, -999, 464 - x, 40, 2, UI_LEFT, F_H2, C_TEXT, shown.question);
  uint8_t more = uiTextBox(16, -999, 448, 30, 5 - lines, UI_LEFT, F_BIG, C_DIM, shown.text);
  int16_t y = lines + more <= 2 ? 100 : lines + more == 3 ? 86 : 70;

  if (shown.icon != I_NONE) uiIcon(16, y - 31, shown.icon, shown.icon == I_CHECK_38 ? C_ICE : C_HOT);
  uiTextBox(x, y, 464 - x, 40, 2, UI_LEFT, F_H2, C_TEXT, shown.question);
  uiTextBox(16, y + 6 + 40 * lines, 448, 30, 5 - lines, UI_LEFT, F_BIG, C_DIM, shown.text);

  if (shown.middle)
  {
    uiButton(ASK_LEFT, 16, 240, 150, 64, shown.leftKind, I_NONE, F_BIG_B, shown.left);
    uiButton(ASK_MIDDLE, 176, 240, 150, 64, UI_PANEL, I_NONE, F_BIG_B, shown.middle);
    uiButton(ASK_RIGHT, 336, 240, 128, 64, UI_SUN, I_NONE, F_BIG_B, shown.right);
  }
  else if (shown.left)
  {
    uiButton(ASK_LEFT, 16, 240, 180, 64, shown.leftKind, I_NONE, F_BIG_B, shown.left);
    uiButton(ASK_RIGHT, 212, 240, 252, 64, UI_SUN, I_NONE, F_BIG_B, shown.right);
  }
  else uiButton(ASK_RIGHT, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, shown.right);
}

static void askTap(uint8_t id, UI_EVENT event)
{
  answer = (id == ASK_LEFT) ? UI_ASK_LEFT : (id == ASK_MIDDLE) ? UI_ASK_MIDDLE : UI_ASK_RIGHT;
  CLOSE_MENU();
}

static void askTick(void) { if (shown.left) LCD_WAKE(); }  // a question stays bright, a message may go dim

static const UI_PAGE askPage = {askPaint, askTap, askTick};

static int8_t placeInStack(void (* menu)(void))
{
  int8_t i = infoMenu.cur;

  while (i >= 0 && infoMenu.menu[i] != menu) i--;
  return i;
}

static void takeFromStack(void (* menu)(void))
{
  int8_t i = placeInStack(menu);

  if (i < 0) return;
  for (; i < infoMenu.cur; i++) infoMenu.menu[i] = infoMenu.menu[i + 1];
  infoMenu.cur--;
}

// N15: loopProcess() inside of parseAck() would take a second line while the first one is still in use
static bool wrongPlace(const char * what)
{
  if (uiMayWait()) return false;

  #ifdef UI_TEST
    extern void simWrongPlace(const char * what);
    simWrongPlace(what);  // stops the test
  #else
    (void) what;
  #endif
  return true;
}

static void overMenu(void) { CLOSE_MENU(); }  // only a mark on the stack, uiOver() itself draws

bool uiOver(const UI_PAGE * page)
{
  if (wrongPlace("a page over a page") || infoMenu.cur >= MAX_MENU_DEPTH - 2) return false;

  OPEN_MENU(overMenu);

  uint8_t depth = infoMenu.cur;
  bool covered = false;

  while (infoMenu.cur >= depth && infoMenu.menu[depth] == overMenu)
  {
    if (infoMenu.cur > depth)
    { // a message or a question came on top, the page goes on after it. Not after a fault that led to the pages of the helper: they may have used the same memory
      covered |= uiHelperPage();
      (*infoMenu.menu[infoMenu.cur])();
    }
    else if (covered) { CLOSE_MENU(); return false; }
    else uiRun(page);
  }

  return true;
}

//
// A question that waits. Only from tap()
//

static bool asking = false;

static void askMenu(void) { CLOSE_MENU(); }

UI_ANSWER uiAsk(const UI_ASK * ask)
{
  if (wrongPlace("uiAsk()") || asking || infoMenu.cur >= MAX_MENU_DEPTH - 1) return UI_ASK_CLOSED;

  shown = *ask;
  answer = UI_ASK_CLOSED;
  asking = true;
  uiNotice(I_NONE, C_TEXT, "");  // it could cover the question
  OPEN_MENU(askMenu);
  uiRun(&askPage);          // returns after a tap, or when another page has come on top
  takeFromStack(askMenu);
  asking = false;

  return answer;
}

//
// Questions and messages that do not wait: a queue of 4. Nothing replaces an open one
//

typedef struct { char question[48], text[160], left[20], right[20]; UI_KIND leftKind; UI_ICON icon; void (* onLeft)(void), (* onRight)(void); } BOX;

static BOX box[4];
static uint8_t boxes = 0;
static bool boxOpen = false, promptWaits = false;
static bool boxGone = false;  // one was closed in this round. The next one waits a round, so the page is always painted anew for it
static uint8_t problem = 0;  // code of the fault, 0: none
static bool problemWaits = false, halted = false;

static void dropBox(void)
{
  boxOpen = false;
  boxGone = true;
  boxes--;
  memmove(&box[0], &box[1], boxes * sizeof(BOX));
}

static void boxMenu(void)
{
  BOX * b = &box[0];

  if (!boxOpen) { CLOSE_MENU(); return; }

  shown = (UI_ASK) {b->question, b->text, b->left[0] ? b->left : NULL, NULL, b->right, b->leftKind, b->icon};
  answer = UI_ASK_CLOSED;
  uiRun(&askPage);

  if (answer == UI_ASK_CLOSED) return;  // another page is on top. If the whole stack was closed, loopPopup() notices it

  void (* call)(void) = (answer == UI_ASK_LEFT) ? b->onLeft : b->onRight;

  dropBox();
  takeFromStack(boxMenu);  // before the answer opens its page: on a full stack that page would lie behind the end
  if (call) call();
}

bool uiBoxShows(void)
{
  return (boxOpen && infoMenu.menu[infoMenu.cur] == boxMenu) || (asking && infoMenu.menu[infoMenu.cur] == askMenu);
}

static void putText(char * to, const char * from, uint8_t size)
{
  strncpy_no_pad(to, from ? from : "", size);
}

void uiAskLater(const UI_ASK * ask, void (* left)(void), void (* right)(void))
{
  // the same question again, open or waiting: once is enough. An answer to an old copy would hit what runs by then
  for (uint8_t i = 0; i < boxes; i++)
    if (box[i].onLeft == left && box[i].onRight == right && !strncmp(box[i].question, ask->question, sizeof(box[i].question) - 1)
        && !strncmp(box[i].text, ask->text ? ask->text : "", sizeof(box[i].text) - 1)) return;

  if (boxes == COUNT(box)) boxes--;  // full: the newest one counts more than the one before it

  BOX * b = &box[boxes++];

  putText(b->question, ask->question, sizeof(b->question));
  putText(b->text, ask->text, sizeof(b->text));
  putText(b->left, ask->left, sizeof(b->left));
  putText(b->right, ask->right, sizeof(b->right));
  b->leftKind = ask->leftKind; b->icon = ask->icon;
  b->onLeft = left; b->onRight = right;
}

// what they ask about is over: they close, also an open one. left: what their left button calls
void uiAskDrop(void (* left)(void))
{
  uint8_t keep = 0;

  for (uint8_t i = 0; i < boxes; i++)
  {
    if (box[i].onLeft != left)
    {
      if (keep != i) box[keep] = box[i];
      keep++;
    }
    else if (i == 0 && boxOpen)
    {
      takeFromStack(boxMenu);
      boxOpen = false;
      boxGone = true;
    }
  }
  boxes = keep;
}

void uiTell(UI_ICON icon, const char * title, const char * text)
{
  uiAskLater(&(UI_ASK) {title, text, NULL, NULL, "OK", UI_PANEL, icon}, NULL, NULL);
}

//
// The last messages, for MESSAGES
//

typedef struct { char text[70]; uint8_t from; int16_t clock; } MESSAGE;

static MESSAGE messages[10];  // the oldest one first
static uint8_t messageCount = 0, unread = 0, messageTop = 0;

void uiMessage(UI_FROM from, const char * text)
{
  if (messageCount == COUNT(messages)) memmove(&messages[0], &messages[1], --messageCount * sizeof(MESSAGE));

  MESSAGE * m = &messages[messageCount++];

  putText(m->text, text, sizeof(m->text));
  m->from = from;
  m->clock = piLive.clock;
  if (unread < messageCount) unread++;
}

uint8_t uiUnread(void) { return unread; }

bool hasNotification(void)   { return messageCount != 0; }
void clearNotification(void) { messageCount = unread = 0; }

enum { MSG_BACK = 1, MSG_UP, MSG_DOWN, MSG_DELETE, MSG_GOOD, MSG_FIRST = 10 };

static void messagesPaint(void)
{
  static const char * const from[] = {"The printer", "Wi-Fi", "The screen"};
  uint8_t pages = (messageCount + 2) / 3;

  uiHead(MSG_BACK, "Messages", true);

  if (messageCount == 0)
  {
    uiText(16, 150, 448, UI_CENTER, F_BIG, C_DIM, "No messages");
  }

  for (uint8_t i = 0; i < 3 && messageTop * 3 + i < messageCount; i++)
  {
    const MESSAGE * m = &messages[messageCount - 1 - messageTop * 3 - i];
    int16_t y = 56 + 58 * i, w = pages > 1 ? 384 : 448, x = 28;
    bool more = uiTextWidth(F_SMALL, m->text) > w - 24;

    // only one that is too long can be pressed, and only that one looks like a button
    if (more)
    {
      uiButton(MSG_FIRST + i, 16, y, w, 52, UI_PANEL, I_NONE, F_BIG_B, NULL);
      uiIcon(16 + w - 36, y + 14, I_NEXT_24, C_DIM);
    }
    else uiBox(16, y, w, 52, 12, C_PANEL, C_PANEL);

    if (m->clock >= 0) { uiTextF(x, y + 22, 56, UI_LEFT | UI_TABULAR, F_SMALL, C_DIM, "%02d:%02d", m->clock / 60 % 24, m->clock % 60); x += 64; }
    uiText(x, y + 22, 200, UI_LEFT, F_SMALL_B, C_DIM, from[m->from]);
    uiText(28, y + 44, more ? w - 60 : w - 24, UI_LEFT, F_SMALL, C_TEXT, m->text);
  }

  if (pages > 1)
  {
    uiButton(MSG_UP, 408, 56, 56, 70, UI_PANEL | (messageTop ? 0 : UI_OFF), I_UP_28, F_BIG_B, NULL);
    uiTextF(404, 146, 60, UI_CENTER, F_SMALL, C_DIM, "%d of %d", messageTop + 1, pages);
    uiButton(MSG_DOWN, 408, 154, 56, 70, UI_PANEL | (messageTop + 1 < pages ? 0 : UI_OFF), I_DOWN_28, F_BIG_B, NULL);
  }

  uiButton(MSG_DELETE, 16, 240, 180, 64, UI_PANEL | (messageCount ? 0 : UI_OFF), I_NONE, F_BIG_B, "Delete all");
  uiButton(MSG_GOOD, 212, 240, 252, 64, UI_SUN, I_NONE, F_BIG_B, "OK");
}

static void messagesTap(uint8_t id, UI_EVENT event)
{
  switch (id)
  {
    case MSG_BACK:
    case MSG_GOOD: CLOSE_MENU(); return;
    case MSG_UP:   messageTop--; break;
    case MSG_DOWN: messageTop++; break;
    case MSG_DELETE: clearNotification(); messageTop = 0; break;
    default:  // the whole text of a long one
    {
      static const char * const title[] = {"The printer says", "The Wi-Fi part says", "The screen says"};
      const MESSAGE * m = &messages[messageCount - 1 - messageTop * 3 - (id - MSG_FIRST)];

      uiTell(I_NONE, title[m->from], m->text);
      return;
    }
  }
  uiDirtyAll();
}

static void messagesTick(void)
{
  static uint8_t seen = 0;

  if (unread || seen != messageCount) uiDirtyAll();
  seen = messageCount;
  unread = 0;
}

void page_MESSAGES(void)
{
  static const UI_PAGE p = {messagesPaint, messagesTap, messagesTick};

  if (!uiMayOpen(PAGE_MESSAGES)) return;

  messageTop = 0;
  uiRun(&p);
}

//
// Faults
//

// text: at most two lines. then: one line, before the last one. The code stands in the last line, so that it can be read out
typedef struct { const char * title, * text, * then; } FAULT;

#define HOT_TEXT "The heaters are off now. The nozzle may still be hot, do not touch it."
#define OFF_TEXT "Turn the printer off and call your helper."

static const FAULT faults[] = {
  {"The nozzle did not get warm", HOT_TEXT, OFF_TEXT},
  {"The heat was not right", HOT_TEXT, OFF_TEXT},
  {"The heat sensor does not work", HOT_TEXT, OFF_TEXT},
  {"The head did not find its start", "Is something in the way? Turn the printer off, take it away, turn it on again.", "The heaters are off now."},
  {"The bed could not be measured", "Look at the small pin beside the nozzle.", ""},
  {"A motor does not answer", HOT_TEXT, OFF_TEXT},
  {"The printer has stopped", HOT_TEXT, OFF_TEXT},
  {"The printer does not answer", "The nozzle may be hot, do not touch it.", OFF_TEXT},
  {"The stick had a fault", "The print has ended. Try another stick.", ""},
};

static bool bedFault = false;

static bool isHalt(uint8_t code)  { return code >= 1 && code <= 7 && code != 5; }
static bool isSmall(uint8_t code) { return code == 5 || code == 9; }  // goes on after "OK"

static bool isHelper(uint8_t code) { return code != 4 && !isSmall(code); }  // the text sends the person to the helper

static const char * faultTitle(void) { return problem == 1 && bedFault ? "The bed did not get warm" : faults[problem - 1].title; }

bool uiHaltAsks = false;

bool uiHalted(void) { return halted; }

void uiHaltEnd(void)
{
  halted = false;
  infoHost.listening_mode = false;
}

void uiShowProblem(uint8_t code, const char * text)
{
  if (code < 1 || code > COUNT(faults)) return;

  if (isHalt(code))
  { // the first reason counts, "Printer halted" comes behind it
    if (halted) return;

    halted = true;
    uiHaltAsks = false;
    clearCmdQueue();
    infoHost.listening_mode = true;       // N7: what comes into the queue from now on is thrown away
    bedFault = strstr(text, "bed") != NULL;
    if (isPrinting()) setPrintAbort();    // sends nothing
    if (uiWizardOpen()) uiWizardEnd(UI_END_HALTED);
  }
  else if (problem == code || halted) return;

  problem = code;
  problemWaits = true;

  char line[70];

  snprintf(line, sizeof(line), "%s. E%d", faultTitle(), code);
  uiMessage(code == 9 ? UI_FROM_SCREEN : UI_FROM_PRINTER, line);
}

// which fault the words of Marlin are. 0: none of these
static uint8_t faultOf(const char * text)
{
  static const struct { const char * words; uint8_t code; } known[] = {
    {"Heating failed", 1}, {"Heating Failed", 1}, {"Thermal Runaway", 2}, {"THERMAL RUNAWAY", 2}, {"Thermal Malfunction", 2}, {"TEMP MALFUNCTION", 2},
    {"MAXTEMP", 3}, {"MINTEMP", 3}, {"Homing Failed", 4}, {"Probing Failed", 5}, {"Driver error", 6}, {"Motor driver not answering", 6}, {"Printer halted", 7}, {"!! KILL caused", 7}, {"Printer stopped due to errors", 7}};

  for (uint8_t i = 0; i < COUNT(known); i++)
    if (strstr(text, known[i].words)) return known[i].code;

  return 0;
}

static uint32_t silentSince = 0;

static void closePrompt(void);

void uiDialogLine(const char * line)
{
  if (strstr(line, "//action:prompt_end")) closePrompt();
  if (halted && (strncmp(line, "start", 5) == 0 || strstr(line, " Reset") || (uiHaltAsks && strncmp(line, "ok", 2) == 0))) uiHaltEnd();  // Marlin has started again, or goes on
  if (strncmp(line, "Error:", 6) != 0 && strncmp(line, "echo:", 5) != 0) return;
  if (strncmp(line, "echo:Now ", 9) == 0) return;  // the name of a file

  uint8_t code = faultOf(line);

  if (code == 5 && (uiJobRuns() || uiWizardOpen())) return;  // they count it and go on
  if (code) uiShowProblem(code, line);
}

enum { PROBLEM_HELPER = 1, PROBLEM_RIGHT };

static void problemPaint(void)
{
  if (problem == 0) return;

  const char * title = faultTitle();
  bool small = isSmall(problem);
  // one line or two, the band stays
  bool two = uiTextWidth(F_H2, title) > 376;

  uiFill(0, 0, LCD_WIDTH, 96, C_RED);
  uiIcon(18, 20, I_WARN_56, C_WHITE);
  uiTextBox(90, two ? 42 : 60, 376, 38, 2, UI_LEFT, F_H2, C_WHITE, title);

  const FAULT * p = &faults[problem - 1];
  const char * tell = isHelper(problem) ? "Tell them: " : "Code: ";  // the helper is called, or not

  uiTextBox(16, 124, 448, 28, 2, UI_LEFT, F_BIG, C_TEXT, p->text);
  uiText(16, 190, 448, UI_LEFT, F_BIG, C_TEXT, p->then);
  uiText(16, 218, 200, UI_LEFT, F_BIG, C_TEXT, tell);
  uiTextF(16 + uiTextWidth(F_BIG, tell), 218, 60, UI_LEFT, F_BIG_B, C_TEXT, "E%d", problem);

  if (small)
  {
    uiButton(PROBLEM_RIGHT, 16, 240, 448, 64, UI_SUN, I_NONE, F_BIG_B, "OK");
  }
  else
  {
    uiButton(PROBLEM_HELPER, 16, 240, 180, 64, UI_PANEL, I_NONE, F_BIG_B, "For the helper");
    uiButton(PROBLEM_RIGHT, 212, 240, 252, 64, UI_SUN, I_POWER_28, F_BIG_B, "Turn off");
  }
}

static void problemClose(void)
{
  if (isHalt(problem)) infoMenu.cur = 0;  // what was open before the fault is over
  else CLOSE_MENU();
  problem = 0;
}

static void problemTap(uint8_t id, UI_EVENT event)
{
  if (id == PROBLEM_HELPER) uiOpen(PAGE_SYSTEM);  // messages, terminal and restart are there
  else if (isSmall(problem)) problemClose();
  else uiOpen(PAGE_OFF);
}

static bool answers(void) { return printGuardTempIsFresh() && !lineDead(); }  // a cut wire to the printer still lets its temperatures through

static void problemTick(void)
{
  LCD_WAKE();
  // the printer has started again, or it answers after all
  if (isHalt(problem) && !halted) problemClose();
  else if (problem == 8 && answers()) problemClose();
}

void page_PROBLEM(void)
{
  static const UI_PAGE p = {problemPaint, problemTap, problemTick};

  if (!uiMayOpen(PAGE_PROBLEM)) return;
  if (problem == 0) { CLOSE_MENU(); return; }

  uiRun(&p);
}

// E8. The temperatures come every 2 s and count as fresh for 15 s, so after 15 s more nothing was heard for 30 s. The same for "ok"
static void watchSilence(void)
{
  if (halted || answers() || !(isPrinting() || uiJobRuns() || uiWizardOpen()))
    silentSince = OS_GetTimeMs();
  else if (OS_GetTimeMs() - silentSince >= 15000 && problem != 8)
    uiShowProblem(8, "");
}

//
// Questions of Marlin and of the file
//

static UI_ASK prompt = {"The printer waits for you", "Go on when you are ready.", NULL, NULL, "Go on", UI_PANEL, I_NONE};
static char promptText[48], promptButton[2][20];
static void (* promptLeft)(void), (* promptRight)(void) = breakAndContinue;

static void closePrompt(void)
{
  promptWaits = false;
  takeFromStack(page_PROMPT);
}

static void promptTap(uint8_t id, UI_EVENT event)
{
  void (* call)(void) = (id == ASK_LEFT) ? promptLeft : promptRight;

  CLOSE_MENU();
  if (call) call();
}

static void promptTick(void) { LCD_WAKE(); }

void page_PROMPT(void)
{
  static const UI_PAGE p = {askPaint, promptTap, promptTick};

  if (!uiMayOpen(PAGE_PROMPT)) return;

  shown = prompt;
  uiRun(&p);
}

// our words for the questions that we know
static void showPrompt(const char * text, const char * one, const char * two, void (* first)(void), void (* second)(void))
{
  static const struct { const char * words; UI_ASK ask; } known[] = {
    {"Nozzle Parked",  {"Change the filament", "Pull the old one out, put the new one in.", NULL, NULL, "It is in", UI_PANEL, I_NONE}},
    {"Load Filament",  {"Change the filament", "Pull the old one out, put the new one in.", NULL, NULL, "It is in", UI_PANEL, I_NONE}},
    {"Heater Timeout", {"The nozzle was off to be safe", "It must get warm again. Do not touch it.", NULL, NULL, "Warm it up again", UI_PANEL, I_NONE}},
    {"Reheat",         {"The nozzle is warm again", "Is the new filament in?", NULL, NULL, "It is in", UI_PANEL, I_NONE}},
    {"M0 Stop",        {"The file waits for you", "Go on when you are ready.", NULL, NULL, "Go on", UI_PANEL, I_NONE}},
    {"M1 Stop",        {"The file waits for you", "Go on when you are ready.", NULL, NULL, "Go on", UI_PANEL, I_NONE}},
    {"Paused for user", {"The printer waits for you", "Go on when you are ready.", NULL, NULL, "Go on", UI_PANEL, I_NONE}},
  };

  if (!strcmp(one, "Dismiss")) return;  // only says that it pauses or goes on, the screen shows that itself

  promptLeft = NULL;
  promptRight = first;

  if (two[0])
  {
    putText(promptText, text, sizeof(promptText));
    putText(promptButton[0], one, sizeof(promptButton[0]));
    putText(promptButton[1], two, sizeof(promptButton[1]));
    prompt = (UI_ASK) {promptText, "", promptButton[0], NULL, promptButton[1], UI_PANEL, I_NONE};
    if (strstr(one, "Purge")) prompt = (UI_ASK) {"Is only the new colour coming out?", "", "A bit more", NULL, "Yes", UI_PANEL, I_NONE};
    promptLeft = first;
    promptRight = second;
  }
  else
  {
    uint8_t i = 0;

    while (i < COUNT(known) && !strstr(text, known[i].words)) i++;

    if (i < COUNT(known)) prompt = known[i].ask;
    else
    { // the text of the file
      putText(promptText, text, sizeof(promptText));
      prompt = (UI_ASK) {promptText, "Go on when you are ready.", NULL, NULL, "Go on", UI_PANEL, I_NONE};
    }
  }

  promptWaits = true;
}

//
// What waits comes on top. In the main loop, so nothing here may wait
//

void loopPopup(void)
{
  watchSilence();
  uiWizardWatch();
  if (halted) infoHost.listening_mode = true;  // BTT ends it when the connection times out
  if (halted && placeInStack(page_PROBLEM) < 0) problemWaits = true;  // N7: after a halt the screen never looks normal
  if (!halted && !problemWaits && placeInStack(page_PROBLEM) < 0) problem = 0;  // everything was closed

  if (problemWaits)
  { // a fault passes everything, also a question. Behind a page of its own it comes to the top again
    problemWaits = false;
    takeFromStack(page_PROBLEM);
    if (isHalt(problem) && boxes) { takeFromStack(boxMenu); boxOpen = false; boxes = 0; boxGone = true; }  // also the waiting ones: they would cover the fault
    if (infoMenu.cur >= MAX_MENU_DEPTH - 2) infoMenu.cur = 0;
    uiNotice(I_NONE, C_TEXT, "");  // it would cover the title
    OPEN_MENU(page_PROBLEM);
    return;
  }

  if (boxOpen && placeInStack(boxMenu) < 0) dropBox();
  if (boxGone) { boxGone = false; return; }
  if (boxOpen || asking || printGuardStops() || infoMenu.cur >= MAX_MENU_DEPTH - 1) return;

  if (promptWaits && !uiHalted())
  {
    promptWaits = false;
    takeFromStack(page_PROMPT);
    LCD_WAKE();
    OPEN_MENU(page_PROMPT);
    return;
  }

  if (boxes == 0) return;

  boxOpen = true;
  uiNotice(I_NONE, C_TEXT, "");
  LCD_WAKE();
  OPEN_MENU(boxMenu);
}

//
// BTT's names. Its texts have line breaks for its own big letters, here they become spaces
//

static char popTitle[48], popText[160], popOk[20], popCancel[20];

static void plainText(char * to, const char * from, uint8_t size)
{
  putText(to, from, size);
  for (char * p = to; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
  for (size_t n = strlen(to); n && to[n - 1] == ' '; ) to[--n] = '\0';
}

void _setDialogTitleStr(const char * s)      { plainText(popTitle, s, sizeof(popTitle)); }
void _setDialogMsgStr(const char * s)        { plainText(popText, s, sizeof(popText)); }
void _setDialogOkTextStr(const char * s)     { plainText(popOk, s, sizeof(popOk)); }
void _setDialogCancelTextStr(const char * s) { plainText(popCancel, s, sizeof(popCancel)); }
void _setDialogTitleLabel(int16_t i)         { _setDialogTitleStr(textSelect(i)); }
void _setDialogMsgLabel(int16_t i)           { _setDialogMsgStr(textSelect(i)); }
void _setDialogOkTextLabel(int16_t i)        { _setDialogOkTextStr(textSelect(i)); }
void _setDialogCancelTextLabel(int16_t i)    { _setDialogCancelTextStr(textSelect(i)); }

// "ok" does something, "cancel" is the safe answer: left and right
void showDialog(DIALOG_TYPE type, void (* ok)(void), void (* cancel)(void), void (* loop)(void))
{
  bool bad = (type == DIALOG_TYPE_ALERT || type == DIALOG_TYPE_ERROR);
  UI_ASK ask = {popTitle, popText, popOk, NULL, popCancel, bad ? UI_REDBUTTON : UI_PANEL, bad ? I_WARN_38 : I_NONE};

  if (!strcmp(popTitle, "Action command") || !strcmp(popTitle, "Message") || !strcmp(popTitle, "Printer is Paused"))  // AckHandler.c, prompts
  {
    showPrompt(popText, popOk, popCancel, ok, cancel);
  }
  else if (type == DIALOG_TYPE_ERROR && (!strcmp(popTitle, textSelect(LABEL_TFT_USB_READ_ERROR)) || !strcmp(popTitle, textSelect(LABEL_TFT_SD_READ_ERROR))))
  {
    uiShowProblem(9, "");
  }
  else if (popCancel[0])
  {
    uiAskLater(&ask, ok, cancel);
  }
  else
  {
    ask.left = NULL;
    ask.right = popOk[0] ? popOk : "OK";
    uiAskLater(&ask, NULL, ok);
  }
}

void addToast(DIALOG_TYPE type, const char * text)
{
  char line[64];
  bool bad = (type == DIALOG_TYPE_ALERT || type == DIALOG_TYPE_ERROR);

  if (faultOf(text)) return;  // shown as a fault
  if (strncmp(text, "echo:", 5) == 0) text += 5;
  while (*text == ' ') text++;
  if (printSays(text)) return;
  if (strncmp(text, "remote ", 7) == 0) return;  // our own "remote cancel", "remote pause" and "remote resume" to OctoPrint come back from the printer

  plainText(line, text, sizeof(line));
  BUZZER_PLAY(bad ? SOUND_ERROR : type == DIALOG_TYPE_SUCCESS ? SOUND_SUCCESS : SOUND_TOAST);
  uiNotice(bad ? I_WARN_28 : I_INFO_28, bad ? C_HOT : C_SUN, line);
}

void addNotification(DIALOG_TYPE type, const char * title, const char * text, bool draw)
{
  char line[160];
  bool bad = (type == DIALOG_TYPE_ALERT || type == DIALOG_TYPE_ERROR), fromPrinter = !strcmp(title, "Error:") || !strcmp(title, "echo:");

  if (fromPrinter && faultOf(text))
  { // uiDialogLine() has seen the same line. Once more does no harm, and a fault must never depend on one call
    if (faultOf(text) != 5) uiShowProblem(faultOf(text), text);
    return;
  }

  plainText(line, text, sizeof(line));
  if (!strcmp(title, "ACK timed out")) { fromPrinter = true; putText(line, "It did not answer for 15 seconds.", sizeof(line)); }

  uiMessage(fromPrinter ? UI_FROM_PRINTER : UI_FROM_SCREEN, line);
  if (draw) uiTell(bad ? I_WARN_38 : I_NONE, fromPrinter ? (bad ? "The printer reports a fault" : "The printer says") : title, line);
}
