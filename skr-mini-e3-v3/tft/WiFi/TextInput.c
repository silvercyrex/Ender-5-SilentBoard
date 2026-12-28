#include "TextInput.h"
#include "includes.h"
#include "WiFiLink.h"

#define KEY_W      48
#define KEY_H      57
#define WIDE_W     72
#define KEYS_Y     (LCD_HEIGHT - 2 - 4 * KEY_H)
#define FIELD_Y    40
#define FIELD_H    46
#define MAX_KEYS   40
#define FIELD_LEN  34  // characters that fit into the text field

// codes of the other keys, characters use their own code
enum
{
  K_PAGE_ABC = 1,
  K_PAGE_UPPER,
  K_PAGE_NUMBERS,
  K_PAGE_SYMBOLS,
  K_DELETE,
  K_SHOW,
  K_CANCEL,
  K_OK,
};

typedef struct
{
  const char * row[3];
  uint8_t left;    // key at the left of the third row
  uint8_t bottom;  // key at the left of the bottom row
} KEY_PAGE;

// together every character from 0x20 to 0x7E, each exactly once (Space has its own key)
static const KEY_PAGE pages[TEXT_INPUT_PAGES] = {
  {{"qwertyuiop", "asdfghjkl", "zxcvbnm"}, K_PAGE_UPPER,   K_PAGE_NUMBERS},
  {{"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}, K_PAGE_ABC,     K_PAGE_NUMBERS},
  {{"1234567890", "-_.,!?@&/:", "#*+=;()"}, K_PAGE_SYMBOLS, K_PAGE_ABC},
  {{"\"'`$%^~|\\", "<>[]{}",    ""},        K_PAGE_NUMBERS, K_PAGE_ABC},
};

static GUI_RECT keyRect[MAX_KEYS];
static uint8_t keyCode[MAX_KEYS];
static uint8_t keyCount = 0;
static bool shown = true;
static const char * titleText = NULL;

void textInputPageChars(uint8_t page, char * chars)
{
  chars[0] = '\0';

  for (uint8_t i = 0; i < 3; i++)
  {
    strcat(chars, pages[page].row[i]);
  }
}

static void addKey(uint8_t code, int16_t x, uint8_t row, int16_t width)
{
  int16_t y = KEYS_Y + row * KEY_H;

  keyRect[keyCount] = (GUI_RECT){x, y, x + width, y + KEY_H};
  keyCode[keyCount++] = code;
}

static void drawKey(uint8_t index, uint8_t pressed)
{
  if (index >= keyCount) return;

  uint8_t code = keyCode[index];
  char one[2] = {code, '\0'};
  const char * text = one;
  uint16_t color = (code > ' ') ? DARKGRAY : MAT_DARKSLATE;

  switch (code)
  {
    case K_PAGE_ABC:     text = "abc"; break;
    case K_PAGE_UPPER:   text = "ABC"; break;
    case K_PAGE_NUMBERS: text = "123"; break;
    case K_PAGE_SYMBOLS: text = "%$^"; break;
    case K_DELETE:       text = "Del"; break;
    case K_SHOW:         text = shown ? "Hide" : "Show"; break;
    case ' ':            text = "Space"; break;
    case K_CANCEL:       text = "Cancel"; color = MAT_RED; break;
    case K_OK:           text = "OK"; color = MAT_GREEN; break;
  }

  const GUI_RECT r = {keyRect[index].x0 + 2, keyRect[index].y0 + 2, keyRect[index].x1 - 2, keyRect[index].y1 - 2};

  GUI_FillRectColor(r.x0, r.y0, r.x1, r.y1, pressed ? MAT_BLUE : color);
  GUI_SetColor(WHITE);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);

  if (text == one)
  {
    setFontSize(FONT_SIZE_LARGE);
    GUI_DispString((r.x0 + r.x1 - GUI_StrPixelWidth((uint8_t *) text)) / 2, (r.y0 + r.y1 - LARGE_BYTE_HEIGHT) / 2, (const uint8_t *) text);
    setFontSize(FONT_SIZE_NORMAL);
  }
  else
  {
    GUI_DispString((r.x0 + r.x1 - GUI_StrPixelWidth((uint8_t *) text)) / 2, (r.y0 + r.y1 - BYTE_HEIGHT) / 2, (const uint8_t *) text);
  }

  GUI_RestoreColorDefault();
}

// also called by BTT's code, to wipe the "busy" dot
static void drawTitle(void)
{
  GUI_FillRectColor(0, 0, LCD_WIDTH, FIELD_Y - 4, infoSettings.title_bg_color);
  GUI_SetColor(infoSettings.font_color);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);
  GUI_DispLenString(10, (FIELD_Y - 4 - BYTE_HEIGHT) / 2, (const uint8_t *) titleText, LCD_WIDTH - 20, true);
  GUI_RestoreColorDefault();
}

static void openPage(const KEY_PAGE * page, bool canHide)
{
  keyCount = 0;

  for (uint8_t row = 0; row < 3; row++)
  {
    uint8_t len = strlen(page->row[row]);
    int16_t x = (LCD_WIDTH - len * KEY_W) / 2;

    for (uint8_t i = 0; i < len; i++, x += KEY_W)
    {
      addKey(page->row[row][i], x, row, KEY_W);
    }
  }

  addKey(page->left, 0, 2, WIDE_W);
  addKey(K_DELETE, LCD_WIDTH - WIDE_W, 2, WIDE_W);

  addKey(page->bottom, 0, 3, WIDE_W);
  if (canHide) addKey(K_SHOW, WIDE_W, 3, WIDE_W);
  addKey(' ', WIDE_W * (canHide ? 2 : 1), 3, LCD_WIDTH - WIDE_W * (canHide ? 2 : 1) - 192);
  addKey(K_CANCEL, LCD_WIDTH - 192, 3, 96);
  addKey(K_OK, LCD_WIDTH - 96, 3, 96);

  setMenu(MENU_TYPE_FULLSCREEN, NULL, keyCount, keyRect, drawKey, drawTitle);
  GUI_FillRectColor(0, KEYS_Y, LCD_WIDTH, LCD_HEIGHT, infoSettings.bg_color);

  for (uint8_t i = 0; i < keyCount; i++)
  {
    drawKey(i, 0);
  }
}

// draw the end of the text and how many characters it has
static void drawField(const char * buf)
{
  char text[FIELD_LEN + 2];
  uint8_t len = strlen(buf);
  uint8_t start = (len > FIELD_LEN) ? len - FIELD_LEN : 0;
  uint8_t n = 0;

  for (uint8_t i = start; i < len; i++) text[n++] = shown ? buf[i] : '*';
  text[n++] = '_';  // cursor
  text[n] = '\0';

  GUI_FillRectColor(4, FIELD_Y, LCD_WIDTH - 4, FIELD_Y + FIELD_H, WHITE);
  GUI_SetColor(BLACK);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);
  GUI_DispString(10, FIELD_Y + (FIELD_H - BYTE_HEIGHT) / 2, (const uint8_t *) text);

  wifiLinkErase(text, sizeof(text));
  sprintf(text, "%u", len);
  GUI_SetColor(GRAY);
  GUI_DispStringRight(LCD_WIDTH - 10, FIELD_Y + (FIELD_H - BYTE_HEIGHT) / 2, (const uint8_t *) text);
  GUI_RestoreColorDefault();
}

static void drawAll(const char * title, const char * buf, const KEY_PAGE * page, bool canHide)
{
  GUI_RestoreColorDefault();
  GUI_Clear(infoSettings.bg_color);
  titleText = title;
  drawTitle();
  drawField(buf);
  openPage(page, canHide);
}

bool textInput(const char * title, char * buf, uint8_t maxLen, bool hidden)
{
  const uint8_t menuIndex = infoMenu.cur;
  const FP_MENU menu = infoMenu.menu[menuIndex];
  const KEY_PAGE * page = &pages[0];

  shown = !hidden;
  drawAll(title, buf, page, hidden);

  for (;;)
  {
    uint16_t key = KEY_GetValue(keyCount, keyRect);

    if (key < keyCount)
    {
      uint8_t code = keyCode[key];
      uint8_t len = strlen(buf);

      switch (code)
      {
        case K_PAGE_ABC:
        case K_PAGE_UPPER:
        case K_PAGE_NUMBERS:
        case K_PAGE_SYMBOLS:
          page = &pages[code - K_PAGE_ABC];
          openPage(page, hidden);
          break;

        case K_DELETE:
          if (len > 0) buf[len - 1] = '\0';
          drawField(buf);
          break;

        case K_SHOW:
          shown = !shown;
          drawKey(key, 0);
          drawField(buf);
          break;

        case K_CANCEL:
          wifiLinkErase(buf, maxLen + 1);
          return false;

        case K_OK:
          return true;

        default:
          if (len < maxLen)
          {
            buf[len] = code;
            buf[len + 1] = '\0';
            drawField(buf);
          }
          break;
      }
    }

    loopProcess();

    // a message box has opened on top: show it, then go on typing
    if (infoMenu.cur == menuIndex + 1 && infoMenu.menu[menuIndex] == menu)
    {
      (*infoMenu.menu[infoMenu.cur])();

      if (infoMenu.cur == menuIndex && infoMenu.menu[menuIndex] == menu)
        drawAll(title, buf, page, hidden);
    }

    if (infoMenu.cur != menuIndex || infoMenu.menu[menuIndex] != menu)  // another screen has taken over
    {
      wifiLinkErase(buf, maxLen + 1);
      return false;
    }
  }
}
