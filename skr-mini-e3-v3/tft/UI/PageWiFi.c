// Choosing a Wi-Fi, its password, and the address of the printer's web page. See design/parts/5.md
#include "ui_kit.h"
#include "ui_pages.h"
#include "includes.h"
#include "WiFiLink.h"
#include "qr.h"

#define SCAN_OLD_MS 300000

static char joinName[WIFI_NAME_LEN + 1];
static uint8_t joinSecurity;  // as in WIFI_AP, OTHER: the name was typed
#define OTHER 3

// Latin letters are shown, "?" stands for everything else. true: at least one letter can be read
static bool readable(char * out, const char * name)
{
  bool any = false;

  while (*name)
  {
    uint8_t c = *name++;

    if (c >= 0xC3 && c <= 0xC5 && ((uint8_t) *name & 0xC0) == 0x80)
    {
      *out++ = c;
      *out++ = *name++;
      any = true;
    }
    else if ((c & 0xC0) != 0x80)  // not a later byte of a letter
    {
      bool good = (c >= 0x20 && c <= 0x7E);

      *out++ = good ? c : '?';
      if (good && c != ' ' && c != '?') any = true;
    }
  }
  *out = '\0';
  return any;
}

static void joinNameText(char * out) { if (!readable(out, joinName)) strcpy(out, "This network"); }

static bool isWifiPage(void) { return uiShows(PAGE_NETS) || uiShows(PAGE_PASS) || uiShows(PAGE_JOIN) || uiShows(PAGE_ONLINE); }

// these pages lead to each other in circles, so only one of them stays below
static void instead(uint8_t page)
{
  while (isWifiPage()) CLOSE_MENU();
  uiOpen(page);
}

//
// One symbol, two texts, three dots: waiting, or what is wrong
//

// the text of each is W_WIFI_... in the same order
enum { S_STOPPED, S_STARTING, S_SILENT, S_SEARCH, S_FAILED, S_MOMENT, S_NOWHERE, S_ADDRESS, S_JOIN, S_BADPASS, S_NOTFOUND, S_NOADDR, S_BUSY, S_WRONG, S_FINE };  // FINE: nothing to say

static uint8_t dots, shown = S_FINE;

static void bigSymbol(uint8_t what)
{
  static const char no[] = "Not connected";
  static const struct { const char * title; uint8_t color; bool off, waits; } symbols[] = {
    [S_STOPPED] = {"It has stopped", C_DIM, true, false},
    [S_STARTING] = {"It is starting", C_DIM, false, true},
    [S_SILENT] = {"No answer", C_HOT, true, false},
    [S_SEARCH] = {"Looking around", C_ICE, false, true},
    [S_FAILED] = {"That did not work", C_DIM, true, false},
    [S_MOMENT] = {"One moment", C_DIM, false, true},
    [S_NOWHERE] = {no, C_DIM, true, false},
    [S_ADDRESS] = {"Connected", C_ICE, false, false},
    [S_JOIN] = {"", C_ICE, false, true},
    [S_BADPASS] = {"Wrong password", C_HOT, true, false},
    [S_NOTFOUND] = {no, C_HOT, true, false},
    [S_NOADDR] = {no, C_HOT, true, false},
    [S_BUSY] = {no, C_HOT, true, false},
    [S_WRONG] = {no, C_HOT, true, false}};
  char name[WIFI_NAME_LEN + 1];
  const char * title = symbols[what].title;
  bool big = true;  // F_H2 has no letters like \xC3\xBC

  if (what == S_JOIN) { joinNameText(name); title = name; }
  for (const char * p = title; *p; p++) if ((uint8_t) *p > 0x7E) big = false;
  if (uiTextWidth(F_H2, title) > 284) big = false;

  uiIcon(24, 72, symbols[what].off ? I_WIFI_OFF_132 : I_WIFI_132, symbols[what].color);
  uiSay(UI_AT(180, 102, 284, 0), big ? UI_AS(UI_LEFT, F_H2, C_TEXT) : UI_AS(UI_LEFT, F_BIG_B, C_TEXT), title);
  uiLines(UI_AT(180, 138, 284, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), uiWord(W_WIFI_STOPPED + what));
  if (symbols[what].waits) for (uint8_t i = 0; i < 3; i++) uiDisc(188 + i * 40, 222, 7, i == dots ? C_TEXT : C_PANEL2);
}

// what is in the way of everything
static uint8_t contact(void)
{
  if (wifiInfo->state == WIFI_BYE) return S_STOPPED;

  WIFI_CONTACT c = wifiLinkContact();

  return c == WIFI_CONTACT_STARTING ? S_STARTING : c == WIFI_CONTACT_SILENT ? S_SILENT : S_FINE;
}

static bool canAct(void) { return contact() == S_FINE && wifiInfo->task <= WIFI_TASK_STATUS; }

// tick() of all of them, "what" is the symbol that they show now
static void watch(uint8_t what)
{
  shown = what;
  dots = OS_GetTimeMs() / 500 % 3;
  UI_WATCH(wifiInfo->revision << 4 | what, 0, 0, LCD_WIDTH, LCD_HEIGHT);
  if (what != S_FINE) UI_WATCH(dots, 180, 214, 96, 16);
}

static void show(const UI_PAGE * page)
{
  shown = S_MOMENT;
  wifiLinkWatch(true);
  uiRun(page);
  wifiLinkWatch(false);
}

//
// NETS: the list
//

enum { ID_BACK = 1, ID_UP, ID_DOWN, ID_SEARCH, ID_FORGET, ID_LEFT, ID_RIGHT, ID_NET = 10 };

static struct { uint32_t time; uint8_t page; bool wants, keep; } nets;  // wants: search as soon as it is possible. keep: back from a password

static void netsForget(void) { if (!uiInStack(PAGE_NETS)) nets.keep = false; }  // the next visit searches again

static bool searching(void) { return nets.wants || wifiInfo->task == WIFI_TASK_SCAN; }
static bool isMine(uint8_t i) { return wifiInfo->state == WIFI_CONNECTED && !strcmp(wifiInfo->ap[i].name, wifiInfo->ssid); }

static void netRow(uint8_t i, int16_t y, int16_t w)
{
  const WIFI_AP * ap = &wifiInfo->ap[i];
  bool other = (i == wifiInfo->apCount), mine = !other && isMine(i);
  UI_COL text = mine ? C_BG : !other && ap->security == 2 ? C_DIM : C_TEXT;
  UI_KIND kind = mine ? UI_PICK : UI_PANEL;
  int16_t x = 32, right = w - 34;
  char name[WIFI_NAME_LEN + 1];

  uiCard(ID_NET + i, 16, y, w, 56, kind);

  if (other)
  {
    strcpy(name, "Other name");
    uiIcon(w - 20, y + 16, I_NEXT_24, C_DIM);
  }
  else
  {
    if (!readable(name, ap->name)) sprintf(name, "Network %u", i + 1);
    for (uint8_t k = 0; k < 4; k++) uiFill(right + k * 9, y + 32 - k * 5, 6, 6 + k * 5, ap->signal > k * 25 ? text : uiMix(uiCardColor(ID_NET + i, kind), text, 9));
    right -= 46;
    if (ap->security && !mine) uiIcon(right + 8, y + 16, I_LOCK_24, text);
  }

  if (mine)
  {
    uiIcon(30, y + 14, I_CHECK_28, C_BG);
    x = 68;
    right -= 80;
    uiSay(UI_AT(right + 8, y + 36, 106, 0), UI_AS(UI_RIGHT, F_BODY_B, C_BG), "Connected");
  }
  uiText(x, y + 37, right - x, UI_LEFT, F_BIG_B, text, name);
}

static uint8_t netPages(void) { return wifiInfo->apCount / 4 + 1; }

static void netsPaint(void)
{
  uint8_t pages = netPages(), n = wifiInfo->apCount;

  if (shown < S_FINE) uiHead(ID_BACK, "Choose your Wi-Fi", true);
  else uiHeadIcon(ID_BACK, "Choose your Wi-Fi", ID_SEARCH, I_REDO_28);

  if (shown == S_FAILED) uiPut(ID_SEARCH, UI_AT(212, 240, 252, 64), UI_SUN | UI_WITH(I_REDO_28), "Search again");
  if (shown < S_FINE) { bigSymbol(shown); return; }

  for (uint8_t i = nets.page * 4; i <= n && i < nets.page * 4 + 4; i++) netRow(i, 56 + 62 * (i % 4), pages > 1 ? 384 : 448);

  if (n == 0) uiLines(UI_AT(32, 156, 416, 0), UI_AS(UI_LEFT, F_BIG, C_DIM), uiWord(W_WIFI_NONE));
  if (pages > 1) uiArrows(nets.page, pages);
}

static void join(const char * password)
{
  wifiLinkClearResult();
  wifiLinkJoin(joinName, password);
}

static void choose(uint8_t i)
{
  char name[WIFI_NAME_LEN + 1] = "";

  if (i > wifiInfo->apCount) return;

  if (i < wifiInfo->apCount && isMine(i)) { instead(PAGE_ONLINE); return; }

  if (i == wifiInfo->apCount)
  {
    if (!uiTypeText("Name of the Wi-Fi", "Next", name, sizeof(name), false) || !name[0]) return;

    static const UI_ASK ask = {"Does it have a password?", "Most have one.", "No", NULL, "Yes", UI_PANEL, I_NONE};
    UI_ANSWER a = uiAsk(&ask);

    if (a == UI_ASK_CLOSED) return;
    joinSecurity = a == UI_ASK_LEFT ? 0 : OTHER;
  }
  else if (wifiInfo->ap[i].security == 2)
  {
    uiTell(I_INFO_38, "Not possible", uiWord(W_WIFI_KIND));
    return;
  }
  else
  {
    strcpy(name, wifiInfo->ap[i].name);
    joinSecurity = wifiInfo->ap[i].security;
  }

  if (!canAct()) return;

  strcpy(joinName, name);
  nets.keep = true;
  if (joinSecurity) uiOpen(PAGE_PASS);
  else { join(""); uiOpen(PAGE_JOIN); }
}

static void netsTap(uint8_t id, UI_EVENT event)
{
  if (id == ID_BACK) CLOSE_MENU();
  else if (id == ID_SEARCH) { nets.wants = true; nets.page = 0; uiDirtyAll(); }
  else if (id >= ID_NET) choose(id - ID_NET);
  else uiTurn(id, event, &nets.page, netPages());
}

static void netsTick(void)
{
  if (nets.wants && canAct() && wifiLinkScan()) { nets.wants = false; nets.time = OS_GetTimeMs(); uiDirtyAll(); }
  if (nets.page >= netPages()) nets.page = 0;

  uint8_t what = contact();

  if (what == S_FINE && searching()) what = S_SEARCH;
  if (what == S_FINE && wifiInfo->lastTask == WIFI_TASK_SCAN && wifiInfo->result != WIFI_RESULT_DONE) what = S_FAILED;
  watch(what);
}

void page_NETS(void)
{
  static const UI_PAGE p = {netsPaint, netsTap, netsTick};

  if (!uiMayOpen(PAGE_NETS)) return;

  if (!nets.keep || OS_GetTimeMs() - nets.time > SCAN_OLD_MS) { nets.wants = true; nets.page = 0; }
  nets.keep = false;

  show(&p);
}

//
// PASS: the keyboard. R39: the password is never kept
//

void page_PASS(void)
{
  char password[WIFI_PASSWORD_LEN + 1] = "", name[WIFI_NAME_LEN + 1], title[WIFI_NAME_LEN + 16];
  bool good = false;

  if (!uiMayOpen(PAGE_PASS)) return;

  joinNameText(name);
  sprintf(title, "Password for %s", name);

  while (!good && uiTypeText(title, "Connect", password, sizeof(password), true))
  {
    good = wifiLinkValidPassword(password);
    strcpy(title, "It has 8 or more characters");
  }

  if (good) join(password);
  wifiLinkErase(password, sizeof(password));

  netsForget();
  if (!uiShows(PAGE_PASS)) return;  // something else came on top
  CLOSE_MENU();
  if (good) uiOpen(PAGE_JOIN);
}

//
// JOIN: waiting, or what went wrong
//

static bool joining(void) { return wifiInfo->task == WIFI_TASK_JOIN || wifiInfo->state == WIFI_JOINING; }

static void joinPaint(void)
{
  uiHead(ID_BACK, shown == S_JOIN ? "Connecting" : "Choose your Wi-Fi", true);
  bigSymbol(shown);

  if (shown == S_JOIN && joinSecurity) uiSay(UI_AT(16, 262, 448, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), uiWord(W_WIFI_RETYPE));
  if (shown > S_JOIN) uiTwo(ID_LEFT, I_NONE, "Other Wi-Fi", ID_RIGHT, I_REDO_28, shown == S_BADPASS ? "Type it again" : "Try again");
}

static void joinTap(uint8_t id, UI_EVENT event)
{
  if (id == ID_BACK || id == ID_LEFT) instead(PAGE_NETS);
  else if (!canAct()) return;
  else if (joinSecurity) { CLOSE_MENU(); uiOpen(PAGE_PASS); }
  else { join(""); uiDirtyAll(); }
}

static void joinTick(void)
{
  if (!joining() && wifiInfo->joinState == WIFI_CONNECTED && wifiInfo->state == WIFI_CONNECTED) { instead(PAGE_ONLINE); return; }

  static const uint8_t ends[] = {[WIFI_BADPASS] = S_BADPASS, [WIFI_NOTFOUND] = S_NOTFOUND, [WIFI_NOADDR] = S_NOADDR, [WIFI_BUSY] = S_BUSY};
  uint8_t what = joining() ? S_JOIN : contact();

  if (what == S_FINE) what = wifiInfo->joinState < sizeof(ends) && ends[wifiInfo->joinState] ? ends[wifiInfo->joinState] : S_WRONG;
  watch(what);
}

void page_JOIN(void)
{
  static const UI_PAGE p = {joinPaint, joinTap, joinTick};

  if (!uiMayOpen(PAGE_JOIN)) return;

  show(&p);
  netsForget();
}

//
// ONLINE: how to get to the web page of the printer
//

static uint8_t qr[4 * QR_SIZE];

static void onlinePaint(void)
{
  char name[WIFI_NAME_LEN + 1], text[24];

  if (shown < S_ADDRESS)
  {
    uiHead(ID_BACK, "Wi-Fi", true);
    bigSymbol(shown);
    if (shown == S_NOWHERE) uiPut(ID_LEFT, UI_AT(212, 240, 252, 64), UI_SUN, "Choose a Wi-Fi");
    return;
  }

  uiHeadIcon(ID_BACK, readable(name, wifiInfo->ssid) ? name : "Connected", ID_FORGET, I_TRASH_28);
  uiTwo(ID_LEFT, I_NONE, "Other Wi-Fi", ID_RIGHT, I_NONE, "Done");
  if (shown == S_ADDRESS) { bigSymbol(shown); return; }

  bool host = wifiInfo->host[0];

  uiBox(16, 57, 174, 174, 12, UI_RGB(255, 255, 255), C_EDGE);
  uiBits(40, 81, QR_SIZE, 5, qr, UI_RGB(15, 42, 51));

  uiSay(UI_AT(208, 82, 256, 0), UI_AS(UI_LEFT, F_BIG_B, C_TEXT), "See it on the phone");
  uiLines(UI_AT(208, 112, 256, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), uiWord(W_WIFI_PHONE));
  sprintf(text, "or %s", wifiInfo->ip);
  uiSay(UI_AT(208, 186, 256, 0), UI_AS(UI_LEFT, F_BIG_B, C_TEXT), host ? wifiInfo->host : wifiInfo->ip);
  if (host) uiSay(UI_AT(208, 218, 256, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), text);
}

static void onlineTap(uint8_t id, UI_EVENT event)
{
  static const UI_ASK ask = {"Forget this Wi-Fi?", "The printer leaves it and forgets the password.", "Forget it", NULL, "Keep it", UI_REDBUTTON, I_NONE};

  if (id == ID_LEFT) instead(PAGE_NETS);
  else if (id != ID_FORGET) CLOSE_MENU();
  else if (uiAsk(&ask) == UI_ASK_LEFT) wifiLinkForget();
}

static void onlineTick(void)
{
  static uint16_t seen;
  char url[8 + WIFI_IP_LEN];
  uint8_t what = contact();

  if (what == S_FINE && (joining() || wifiInfo->state == WIFI_UNKNOWN || wifiInfo->task == WIFI_TASK_FORGET)) what = S_MOMENT;
  if (what == S_FINE && wifiInfo->state != WIFI_CONNECTED) what = S_NOWHERE;
  if (what == S_FINE)
  {
    sprintf(url, "http://%s", wifiInfo->ip);
    if (!wifiInfo->ip[0] || (seen != wifiInfo->revision && !qrMake(url, qr))) what = S_ADDRESS;
    else seen = wifiInfo->revision;
  }
  watch(what);
}

void page_ONLINE(void)
{
  static const UI_PAGE p = {onlinePaint, onlineTap, onlineTick};

  if (!uiMayOpen(PAGE_ONLINE)) return;

  show(&p);
}
