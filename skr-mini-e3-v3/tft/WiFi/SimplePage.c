#include "SimplePage.h"
#include "includes.h"

#define BUTTON_H   58
#define BUTTON_Y   (LCD_HEIGHT - BUTTON_H - 4)
#define BODY_Y     (TITLE_END_Y + 4)
#define ROW_H      ((BUTTON_Y - BODY_Y - 4) / PAGE_ROWS)
#define TEXT_LEN   200
#define LINE_GAP   6

static GUI_RECT keyRect[PAGE_ROWS + PAGE_BUTTONS];
static const char * buttonText[PAGE_BUTTONS];
static char shownText[TEXT_LEN];
static const char * titleText = NULL;
static void (* rowDraw)(uint8_t row, const GUI_RECT * rect, bool pressed) = NULL;

static void drawKey(uint8_t index, uint8_t pressed)
{
  if (index < PAGE_ROWS)
  {
    if (rowDraw) rowDraw(index, &keyRect[index], pressed);
  }
  else if (index < PAGE_ROWS + PAGE_BUTTONS && buttonText[index - PAGE_ROWS])
  {
    const GUI_RECT * r = &keyRect[index];
    const BUTTON button = {{r->x0, r->y0, r->x1, r->y1}, (const uint8_t *) buttonText[index - PAGE_ROWS], 6, 1,
                           GRAY, WHITE, MAT_DARKSLATE, WHITE, WHITE, MAT_BLUE};

    GUI_DrawButton(&button, pressed);
  }

  GUI_RestoreColorDefault();
}

// also called by BTT's code, to wipe the "busy" dot
static void drawTitle(void)
{
  GUI_FillRectColor(0, 0, LCD_WIDTH, TITLE_END_Y, infoSettings.title_bg_color);
  GUI_SetColor(infoSettings.font_color);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);
  GUI_DispLenString(10, (TITLE_END_Y - BYTE_HEIGHT) / 2, (const uint8_t *) titleText, LCD_WIDTH - 20, true);
  GUI_RestoreColorDefault();
}

void pageOpen(const char * title, const char * const * buttons, uint8_t count,
              void (* drawRow)(uint8_t row, const GUI_RECT * rect, bool pressed))
{
  titleText = title;
  rowDraw = drawRow;
  shownText[0] = '\0';

  for (uint8_t i = 0; i < PAGE_ROWS; i++)
  {
    // rows that are not there get an empty rectangle outside of the screen
    if (drawRow)
      keyRect[i] = (GUI_RECT){6, BODY_Y + i * ROW_H, LCD_WIDTH - 6, BODY_Y + (i + 1) * ROW_H - 3};
    else
      keyRect[i] = (GUI_RECT){-1, -1, -1, -1};
  }

  for (uint8_t i = 0; i < PAGE_BUTTONS; i++)
  {
    uint16_t width = LCD_WIDTH / (count ? count : 1);

    buttonText[i] = (i < count) ? buttons[i] : NULL;

    if (buttonText[i])
      keyRect[PAGE_ROWS + i] = (GUI_RECT){i * width + 5, BUTTON_Y, (i + 1) * width - 5, BUTTON_Y + BUTTON_H};
    else
      keyRect[PAGE_ROWS + i] = (GUI_RECT){-1, -1, -1, -1};
  }

  setMenu(MENU_TYPE_FULLSCREEN, NULL, COUNT(keyRect), keyRect, drawKey, drawTitle);
  GUI_RestoreColorDefault();
  GUI_Clear(infoSettings.bg_color);

  drawTitle();

  for (uint8_t i = 0; i < COUNT(keyRect); i++)
  {
    drawKey(i, 0);
  }
}

void pageSetText(const char * text)
{
  if (strcmp(text, shownText) == 0) return;

  strncpy_no_pad(shownText, text, TEXT_LEN);

  // total height
  uint16_t height = 0;

  for (const char * p = shownText; p; p = strchr(p, '\n'))
  {
    if (*p == '\n') p++;
    height += (*p == '\t' ? LARGE_BYTE_HEIGHT : BYTE_HEIGHT) + LINE_GAP;
  }

  uint16_t y = BODY_Y + (BUTTON_Y - BODY_Y - height) / 2;

  GUI_RestoreColorDefault();
  GUI_ClearRect(0, BODY_Y, LCD_WIDTH, BUTTON_Y - 2);
  GUI_SetTextMode(GUI_TEXTMODE_TRANS);

  for (const char * p = shownText; p; )
  {
    char line[TEXT_LEN];
    const char * end = strchr(p, '\n');
    uint16_t len = end ? end - p : strlen(p);
    bool large = (*p == '\t');

    if (large)
    {
      p++;
      len--;
    }

    memcpy(line, p, len);
    line[len] = '\0';

    if (large) setFontSize(FONT_SIZE_LARGE);
    if (large && GUI_StrPixelWidth((uint8_t *) line) > LCD_WIDTH - 12) setFontSize(FONT_SIZE_NORMAL);

    uint16_t width = GUI_StrPixelWidth((uint8_t *) line);
    uint16_t x = (width < LCD_WIDTH - 12) ? (LCD_WIDTH - width) / 2 : 6;

    GUI_DispLenString(x, y, (const uint8_t *) line, LCD_WIDTH - 12, true);
    setFontSize(FONT_SIZE_NORMAL);

    y += (large ? LARGE_BYTE_HEIGHT : BYTE_HEIGHT) + LINE_GAP;
    p = end ? end + 1 : NULL;
  }

  GUI_RestoreColorDefault();
}

const char * pageGetText(void)
{
  return shownText;
}

uint16_t pageGetKey(void)
{
  uint16_t key = KEY_GetValue(COUNT(keyRect), keyRect);

  return (key < COUNT(keyRect)) ? key : PAGE_NO_KEY;
}
