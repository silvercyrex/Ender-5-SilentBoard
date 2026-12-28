#include "WiFiMenu.h"
#include "includes.h"
#include "SimplePage.h"
#include "TextInput.h"
#include "WiFiLink.h"

static void menuWiFiList(void);

static uint8_t listPage = 0;

// ASCII and West European letters are shown, "?" stands for everything else
static void readableName(char * out, const char * name)
{
  while (*name)
  {
    uint8_t c = *name++;

    if (c == 0xC3 && ((uint8_t) *name & 0xC0) == 0x80)
    {
      *out++ = c;
      *out++ = *name++;
    }
    else if ((c & 0xC0) != 0x80)  // not a later byte of a character
    {
      *out++ = (c >= 0x20 && c <= 0x7E) ? c : '?';
    }
  }
  *out = '\0';
}

//
// Main Wi-Fi screen
//

static void forgetNetwork(void)
{
  wifiLinkForget();
}

static void askForget(void)
{
  popupDialog(DIALOG_TYPE_QUESTION, "Forget network", "The printer leaves this\nWi-Fi network and forgets\nthe password.",
              "Forget", "Back", forgetNetwork, NULL, NULL);
}

static const char * joinText(WIFI_STATE state)
{
  switch (state)
  {
    case WIFI_BADPASS:  return "Wrong password. Try again.";
    case WIFI_NOTFOUND: return "Network not found.";
    case WIFI_NOADDR:   return "Connected, but no address.\nRestart the router.";
    case WIFI_BUSY:     return "Still connecting.\nPlease wait a minute and try again.";
    case WIFI_OFF:      return "Wi-Fi is off. Try again.";
    default:            return "Could not connect. Try again.";
  }
}

static void wifiText(char * text)
{
  WIFI_CONTACT contact = wifiLinkContact();
  char name[WIFI_NAME_LEN + 1];

  if (wifiInfo->state == WIFI_BYE)
  {
    strcpy(text, "The Wi-Fi part has stopped.\nIt starts again when the printer\nis switched on the next time.");
  }
  else if (wifiInfo->task == WIFI_TASK_JOIN)
  {
    strcpy(text, "Connecting, please wait");
  }
  else if (wifiInfo->task == WIFI_TASK_FORGET)
  {
    strcpy(text, "One moment, please");
  }
  else if (contact == WIFI_CONTACT_STARTING)
  {
    strcpy(text, "Wi-Fi is starting, please wait");
  }
  else if (contact == WIFI_CONTACT_SILENT)
  {
    strcpy(text, "Wi-Fi is not answering.\nYou can still print from a USB stick.");
  }
  else if (wifiInfo->lastTask == WIFI_TASK_JOIN && (wifiInfo->result == WIFI_RESULT_FAILED || wifiInfo->result == WIFI_RESULT_REFUSED))
  {
    strcpy(text, joinText(wifiInfo->joinState));
  }
  else if (wifiInfo->lastTask == WIFI_TASK_FORGET && (wifiInfo->result == WIFI_RESULT_FAILED || wifiInfo->result == WIFI_RESULT_REFUSED))
  {
    strcpy(text, "That did not work. Try again.");
  }
  else switch (wifiInfo->state)
  {
    case WIFI_CONNECTED:
      readableName(name, wifiInfo->ssid);

      if (name[0] == '\0' || wifiInfo->ip[0] == '\0')  // the lines after STATE OK are on their way
        strcpy(text, "Connected");
      else if (wifiInfo->host[0] != '\0')
        sprintf(text, "Connected to %s\nOn your computer or phone, open\n\t%s\nor %s", name, wifiInfo->host, wifiInfo->ip);
      else
        sprintf(text, "Connected to %s\nOn your computer or phone, open\n\t%s", name, wifiInfo->ip);
      break;

    case WIFI_JOINING:
      strcpy(text, "Connecting, please wait");
      break;

    case WIFI_UNKNOWN:
      strcpy(text, "One moment, please");
      break;

    case WIFI_OFF:
      strcpy(text, "Wi-Fi is off. Choose a network.");
      break;

    case WIFI_IDLE:
      strcpy(text, "Not connected. Choose a network.");
      break;

    default:
      strcpy(text, joinText(wifiInfo->state));
      break;
  }
}

void menuWiFi(void)
{
  uint8_t shownButtons = 0xFF;

  wifiLinkWatch(true);

  while (MENU_IS(menuWiFi))
  {
    // networks can only be changed while the Pi answers and nothing is running
    bool canAct = wifiLinkContact() == WIFI_CONTACT_OK && wifiInfo->task <= WIFI_TASK_STATUS
                  && wifiInfo->state != WIFI_JOINING && wifiInfo->state != WIFI_BYE;
    uint8_t showButtons = canAct | (canAct && wifiInfo->state == WIFI_CONNECTED) << 1;

    if (showButtons != shownButtons)
    {
      const char * buttons[] = {"Back", (showButtons & 2) ? "Forget" : NULL, (showButtons & 1) ? "Networks" : NULL};

      pageOpen("Wi-Fi", buttons, 3, NULL);
      shownButtons = showButtons;
    }

    char text[200];

    wifiText(text);
    pageSetText(text);

    switch (pageGetKey())
    {
      case PAGE_BUTTON_0:
        wifiLinkClearResult();
        CLOSE_MENU();
        break;

      case PAGE_BUTTON_1:
        if (canAct) askForget();
        break;

      case PAGE_BUTTON_2:
        if (canAct && wifiLinkScan())
        {
          listPage = 0;
          OPEN_MENU(menuWiFiList);
        }
        break;

      default:
        break;
    }

    loopProcess();
  }

  wifiLinkWatch(false);
}

//
// List of networks
//

static bool isSecure(uint8_t index)
{
  return wifiInfo->ap[index].security == 1;
}

static void drawSignal(int16_t x, int16_t y, uint8_t signal, uint16_t color)
{
  for (uint8_t i = 0; i < 4; i++)  // 4 bars
  {
    int16_t height = 8 + i * 6;

    GUI_FillRectColor(x + i * 9, y - height, x + i * 9 + 6, y, (signal > i * 25) ? color : GRAY);
  }
}

static void drawLock(int16_t x, int16_t y, uint16_t color)
{
  GUI_FillRectColor(x + 3, y, x + 15, y + 3, color);
  GUI_FillRectColor(x + 3, y, x + 6, y + 12, color);
  GUI_FillRectColor(x + 12, y, x + 15, y + 12, color);
  GUI_FillRectColor(x, y + 10, x + 18, y + 24, color);
}

static void drawRow(uint8_t row, const GUI_RECT * r, bool pressed)
{
  uint8_t index = listPage * PAGE_ROWS + row;

  if (index > wifiInfo->apCount) return;

  uint16_t bk = pressed ? MAT_BLUE : DARKGRAY;
  int16_t textY = (r->y0 + r->y1 - BYTE_HEIGHT) / 2;

  GUI_FillRectColor(r->x0, r->y0, r->x1, r->y1, bk);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);
  GUI_SetColor(WHITE);

  if (index == wifiInfo->apCount)  // last entry
  {
    GUI_DispString(r->x0 + 54, textY, (const uint8_t *) "Other network...");
  }
  else
  {
    const WIFI_AP * ap = &wifiInfo->ap[index];
    char name[WIFI_NAME_LEN + 1];
    uint16_t color = (ap->security == 2) ? GRAY : WHITE;

    readableName(name, ap->name);
    drawSignal(r->x0 + 8, r->y1 - 9, ap->signal, color);
    GUI_SetColor(color);
    GUI_DispLenString(r->x0 + 54, textY, (const uint8_t *) name, r->x1 - r->x0 - 54 - 36, true);
    if (ap->security != 0) drawLock(r->x1 - 28, (r->y0 + r->y1 - 24) / 2, color);
  }
}

// ask for the password until it is possible or the user cancels. Returns "true" if the join has started
static bool joinWithPassword(const char * name, bool openAllowed)
{
  char password[WIFI_PASSWORD_LEN + 1] = "";
  const char * title = openAllowed ? "Password (empty if it has none)" : "Password";
  bool joined = false;

  while (textInput(title, password, WIFI_PASSWORD_LEN, true))
  {
    if ((openAllowed && password[0] == '\0') || wifiLinkValidPassword(password))
    {
      joined = wifiLinkJoin(name, password);
      break;
    }

    title = "It has 8 or more characters";
  }

  wifiLinkErase(password, sizeof(password));
  return joined;
}

static void menuWiFiList(void)
{
  static const char * const buttons[] = {"Back", "Search", "Up", "Down"};
  static const char * const waitButtons[] = {"Back"};

  uint16_t shownRevision = 0;
  bool redraw = true;
  bool showsList = false;

  wifiLinkWatch(false);  // the list needs no state checks

  while (MENU_IS(menuWiFiList))
  {
    if (redraw || shownRevision != wifiInfo->revision)
    {
      shownRevision = wifiInfo->revision;
      redraw = false;
      showsList = wifiInfo->task != WIFI_TASK_SCAN;

      if (!showsList)
      {
        pageOpen("Networks", waitButtons, 1, NULL);
        pageSetText("Looking for networks, please wait");
      }
      else if (wifiInfo->lastTask == WIFI_TASK_SCAN && wifiInfo->result != WIFI_RESULT_DONE)
      {
        pageOpen("Networks", buttons, 2, NULL);
        pageSetText(wifiInfo->result == WIFI_RESULT_SILENT ? "Wi-Fi is not answering.\nYou can still print from a USB stick."
                                                          : "The search did not work. Try again.");
        showsList = false;
      }
      else
      {
        pageOpen(wifiInfo->apCount ? "Choose your network" : "No networks found", buttons, wifiInfo->apCount >= PAGE_ROWS ? 4 : 2, drawRow);
      }
    }

    uint16_t key = pageGetKey();
    uint8_t index = listPage * PAGE_ROWS + key;
    const char * joinName = NULL;
    char name[WIFI_NAME_LEN + 1] = "";
    bool joined = false;

    if (key < PAGE_ROWS && showsList && index <= wifiInfo->apCount)
    {
      if (index == wifiInfo->apCount)
      {
        if (textInput("Name of the network", name, WIFI_NAME_LEN, false) && name[0] != '\0')
          joined = joinWithPassword(name, true);
      }
      else if (wifiInfo->ap[index].security == 2)
      {
        popupReminder(DIALOG_TYPE_INFO, "Not possible", "The printer cannot use this\nkind of network. Please\nchoose another one.");
      }
      else
      {
        joinName = wifiInfo->ap[index].name;
        joined = isSecure(index) ? joinWithPassword(joinName, false) : wifiLinkJoin(joinName, "");
      }

      redraw = true;
    }

    // the keyboard may have been closed by another screen
    if (MENU_IS_NOT(menuWiFiList)) return;

    if (joined)
    {
      CLOSE_MENU();
      return;
    }

    switch (key)
    {
      case PAGE_BUTTON_0:
        if (wifiInfo->task != WIFI_TASK_SCAN) wifiLinkClearResult();
        CLOSE_MENU();
        break;

      case PAGE_BUTTON_1:
        if (wifiLinkScan()) listPage = 0;
        redraw = true;
        break;

      case PAGE_BUTTON_2:
        if (listPage > 0)
        {
          listPage--;
          redraw = true;
        }
        break;

      case PAGE_BUTTON_3:
        if ((listPage + 1) * PAGE_ROWS <= wifiInfo->apCount)
        {
          listPage++;
          redraw = true;
        }
        break;

      default:
        break;
    }

    loopProcess();
  }
}
