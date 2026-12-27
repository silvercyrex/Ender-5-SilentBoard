#include "TFT_Link.h"
#include "includes.h"
#include "GUI.h"
#include "tft_link_protocol.h"

#ifdef TFT_LINK

typedef struct
{
  uint16_t code;    // Unicode
  uint16_t offset;  // first byte in the data
  uint8_t  w, h;
  int8_t   x, y;    // position of the upper left corner, relative to the cursor on the baseline
  uint8_t  advance;
} GLYPH;

typedef struct
{
  const GLYPH *   glyphs;
  const uint8_t * data;
  uint8_t         count;
} FONT;

#include "TFT_Link_Assets.h"

#define RGB(h) ((uint16_t)((((h) >> 8) & 0xF800) | (((h) >> 5) & 0x07E0) | (((h) >> 3) & 0x001F)))

#define COLOR_BG     RGB(0x0B1E3A)
#define COLOR_CARD   RGB(0x152F54)
#define COLOR_LINE   RGB(0x24446F)
#define COLOR_TEXT   RGB(0xE8F4FF)
#define COLOR_MUTED  RGB(0x93ACCB)
#define COLOR_NOZZLE RGB(0xFF9142)
#define COLOR_BED    RGB(0xFF6473)
#define COLOR_FAN    RGB(0x3CC8DC)
#define COLOR_OK     RGB(0x4FD48E)
#define COLOR_ERROR  RGB(0xFF6473)
#define COLOR_WARN   RGB(0xFFC857)

#define TEXT_X       26    // status message
#define TEXT_W       428
#define TEXT_GAP     48    // between the end and the new start of a scrolling message
#define TEXT_HOLD    1500  // in ms, before scrolling
#define TEXT_STEP    50    // in ms, for each 2 pixels

/*** Receiver ***/

static tft_link_t rcvFrame;       // being received
static tft_link_t linkData;       // last valid data
static uint16_t   rcvIndex;       // number of half bytes received
static bool       rcvActive;
static bool       linkOn;         // the last valid data asked for the status screen
static uint32_t   linkTime;       // when it was received

bool TFTLink_ParseRecv(uint8_t val)
{
  if (val == TFT_LINK_START)
  {
    rcvActive = true;
    rcvIndex = 0;

    return true;
  }

  if (!rcvActive)
    return false;

  if (val & 0x0F)  // not encoded data, so the frame was cut. The byte is for the emulated display
  {
    rcvActive = false;

    return false;
  }

  if (rcvIndex >= sizeof(rcvFrame) * 2)  // unknown data, ignore it until the next byte that is not encoded
    return true;

  uint8_t * const data = (uint8_t *)&rcvFrame + rcvIndex / 2;

  if ((rcvIndex & 1) == 0)
    *data = val;
  else
    *data |= val >> 4;

  rcvIndex++;

  if (rcvIndex == 4 && (rcvFrame.version != TFT_LINK_VERSION || rcvFrame.length != sizeof(rcvFrame)))
  {
    rcvIndex = sizeof(rcvFrame) * 2;  // sent by a different version of TFT Link
  }
  else if (rcvIndex == sizeof(rcvFrame) * 2)
  {
    if (tft_link_crc(&rcvFrame, sizeof(rcvFrame) - sizeof(rcvFrame.crc)) == rcvFrame.crc)
    {
      linkData = rcvFrame;
      linkData.text[TFT_LINK_TEXT_SIZE - 1] = 0;
      linkOn = (linkData.flags & TFT_LINK_STATUS_SCREEN) != 0;
      linkTime = OS_GetTimeMs();
    }

    rcvActive = false;
  }

  return true;
}

/*** Drawing. All the functions only draw the part on the current row, so there is no flickering ***/

static uint16_t rowBuf[LCD_WIDTH];
static int16_t  rowY;
static int16_t  clipX0, clipX1;  // clipX1 is excluded

static inline uint16_t blend(uint16_t bg, uint16_t fg, uint8_t alpha)  // alpha is 0 ~ 15
{
  const uint8_t beta = 15 - alpha;
  const uint16_t r = ((bg >> 11) * beta + (fg >> 11) * alpha + 7) / 15;
  const uint16_t g = (((bg >> 5) & 0x3F) * beta + ((fg >> 5) & 0x3F) * alpha + 7) / 15;
  const uint16_t b = ((bg & 0x1F) * beta + (fg & 0x1F) * alpha + 7) / 15;

  return (r << 11) | (g << 5) | b;
}

static void drawFill(int16_t x, int16_t w, uint16_t color)
{
  int16_t end = MIN(x + w, clipX1);

  for (x = MAX(x, clipX0); x < end; x++)
    rowBuf[x] = color;
}

static void drawMask(int16_t x, int16_t y, uint8_t w, uint8_t h, const uint8_t * mask, uint16_t color)
{
  const int16_t line = rowY - y;

  if (line < 0 || line >= h || x >= clipX1 || x + w <= clipX0)
    return;

  mask += line * ((w + 1) / 2);

  for (uint8_t i = 0; i < w; i++)
  {
    const uint8_t alpha = (i & 1) ? mask[i / 2] & 0x0F : mask[i / 2] >> 4;
    const int16_t px = x + i;

    if (alpha != 0 && px >= clipX0 && px < clipX1)
      rowBuf[px] = blend(rowBuf[px], color, alpha);
  }
}

// "corner" is the upper left corner, having "r" x "r" pixels
static void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t r, const uint8_t * corner, uint16_t color)
{
  int16_t line = rowY - y;

  if (line < 0 || line >= h)
    return;

  line = MIN(line, h - 1 - line);

  if (line >= r)
  {
    drawFill(x, w, color);
    return;
  }

  corner += line * ((r + 1) / 2);
  drawFill(x + r, w - 2 * r, color);

  for (uint8_t i = 0; i < r; i++)
  {
    const uint8_t alpha = (i & 1) ? corner[i / 2] & 0x0F : corner[i / 2] >> 4;

    rowBuf[x + i] = blend(rowBuf[x + i], color, alpha);
    rowBuf[x + w - 1 - i] = blend(rowBuf[x + w - 1 - i], color, alpha);
  }
}

static void drawBar(int16_t x, int16_t y, int16_t w, uint8_t h, uint8_t r, const uint8_t * corner, int32_t value, int32_t max, uint16_t color)
{
  int16_t len = 0;

  if (max > 0 && value > 0)
    len = (MIN(value, max) * w + max / 2) / max;

  drawRoundRect(x, y, w, h, r, corner, COLOR_LINE);

  if (len >= h)
    drawRoundRect(x, y, len, h, r, corner, color);
}

// Get the next character of an UTF-8 string, 0 at the end
static uint16_t nextChar(const char ** str)
{
  const uint8_t * s = (const uint8_t *)*str;
  uint16_t code = *s;

  if (code == 0)
    return 0;

  s++;

  if (code >= 0x80)
  {
    uint8_t more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : code >= 0xC0 ? 1 : 0;

    code = more == 1 ? code & 0x1F : 0xFFFF;  // no character above 0x7FF is available

    while (more-- && (*s & 0xC0) == 0x80)
      code = code == 0xFFFF ? code : (code << 6) | (*s & 0x3F), s++;
  }

  *str = (const char *)s;

  return code;
}

static const GLYPH * getGlyph(const FONT * font, uint16_t code)
{
  if (code == '\t')  // the degree symbol of Marlin's display font
    code = 0xB0;

  for (uint8_t retry = 0; retry < 2; retry++)
  {
    const uint16_t index = code - font->glyphs[0].code;  // valid if there are no gaps, as in fontText

    if (index < font->count && font->glyphs[index].code == code)
      return &font->glyphs[index];

    for (uint8_t i = 0; i < font->count; i++)
    {
      if (font->glyphs[i].code == code)
        return &font->glyphs[i];
    }

    code = '?';
  }

  return NULL;
}

static int16_t textWidth(const FONT * font, const char * str)
{
  int16_t w = 0;
  uint16_t code;

  while ((code = nextChar(&str)) != 0)
  {
    const GLYPH * glyph = getGlyph(font, code);

    if (glyph != NULL)
      w += glyph->advance;
  }

  return w;
}

// Draw from x and return the x of the end. "y" is the baseline
static int16_t drawText(const FONT * font, int16_t x, int16_t y, const char * str, uint16_t color)
{
  uint16_t code;

  while ((code = nextChar(&str)) != 0)
  {
    const GLYPH * glyph = getGlyph(font, code);

    if (glyph != NULL)
    {
      drawMask(x + glyph->x, y + glyph->y, glyph->w, glyph->h, font->data + glyph->offset, color);
      x += glyph->advance;
    }
  }

  return x;
}

// Draw up to x and return the x of the start
static int16_t drawTextRight(const FONT * font, int16_t x, int16_t y, const char * str, uint16_t color)
{
  x -= textWidth(font, str);
  drawText(font, x, y, str, color);

  return x;
}

/*** Status screen ***/

// The content of each part of the screen. A part is drawn again only when its content changes

typedef struct
{
  const char * state;
  uint16_t     color;
  bool         sd;       // an SD file is open
} PART_HEADER;

typedef struct
{
  int16_t value, target;
  bool    idle;
} PART_HEATER;

typedef struct
{
  char    text[TFT_LINK_TEXT_SIZE];
  int16_t x;         // of the text
  int16_t x2;        // of its second copy, if it is scrolling
  bool    progress;  // the progress is shown below the text
} PART_MESSAGE;

typedef struct
{
  uint8_t percent;
  char    elapsed[10];
  char    remaining[10];
} PART_PROGRESS;

typedef struct
{
  char     value[3][10];
  uint16_t color[3];
  char     speed[8];
} PART_POSITION;

typedef struct
{
  PART_HEADER   header;
  PART_HEATER   nozzle;
  PART_HEATER   bed;
  PART_HEATER   fan;
  PART_MESSAGE  message;
  PART_PROGRESS progress;
  PART_POSITION position;
} CONTENT;

static CONTENT  next, shown;
static bool     active;                       // the status screen is on the display
static char     scrollText[TFT_LINK_TEXT_SIZE];
static int16_t  scrollWidth;
static uint32_t scrollTime;

static void drawHeader(void)
{
  drawFill(0, LCD_WIDTH, COLOR_BG);
  drawText(&fontLabel, 14, 26, TFT_LINK_TITLE, COLOR_TEXT);

  const int16_t x = drawTextRight(&fontState, 466, 26, next.header.state, next.header.color);

  drawRoundRect(x - 17, 15, 9, 9, 4, corner4, next.header.color);

  if (next.header.sd)
    drawTextRight(&fontState, x - 31, 26, "SD", COLOR_MUTED);
}

static void drawCard(int16_t x, int16_t y, int16_t w, int16_t h)
{
  drawRoundRect(x, y, w, h, 8, corner8, COLOR_CARD);
}

static void drawTile(int16_t x, const PART_HEATER * part, const char * name, const uint8_t * icon, uint16_t color, bool isFan)
{
  const bool on = isFan ? part->value > 0 : part->target > 0;
  const uint16_t onColor = on && !part->idle ? color : COLOR_MUTED;
  char str[12];

  drawFill(0, LCD_WIDTH, COLOR_BG);
  drawCard(x, 40, 148, 108);
  drawMask(x + 11, 50, 26, 26, icon, onColor);
  drawText(&fontSmall, x + 45, 70, name, COLOR_MUTED);

  sprintf(str, "%d", part->value);

  const int16_t end = drawText(&fontTemp, x + 12, 120, str, COLOR_TEXT) + 2;

  if (isFan)
  {
    drawText(&fontUnit, end, 120, "%", COLOR_MUTED);
    drawBar(x + 12, 132, 124, 6, 3, corner3, part->value, 100, color);
  }
  else
  {
    drawText(&fontValue, end, 104, "\xC2\xB0", COLOR_MUTED);

    if (on)
      sprintf(str, "/ %d", part->target);

    drawTextRight(&fontLabel, x + 137, 120, on ? str : "Off", onColor);
    drawBar(x + 12, 132, 124, 6, 3, corner3, part->value, part->target, onColor);
  }
}

static void drawNozzle(void)
{
  drawTile(12, &next.nozzle, "Nozzle", iconNozzle, COLOR_NOZZLE, false);
}

static void drawBed(void)
{
  drawTile(166, &next.bed, "Bed", iconBed, COLOR_BED, false);
}

static void drawFan(void)
{
  drawTile(320, &next.fan, "Fan", iconFan, COLOR_FAN, true);
}

static void drawMessage(void)
{
  const PART_MESSAGE * const part = &next.message;
  const int16_t y = part->progress ? 185 : 212;

  drawFill(0, LCD_WIDTH, COLOR_BG);
  drawCard(12, 156, 456, 96);

  const int16_t oldX0 = clipX0, oldX1 = clipX1;

  clipX0 = TEXT_X;
  clipX1 = TEXT_X + TEXT_W;
  drawText(&fontText, part->x, y, part->text, COLOR_TEXT);

  if (part->x2 != 0)
    drawText(&fontText, part->x2, y, part->text, COLOR_TEXT);

  clipX0 = oldX0;
  clipX1 = oldX1;
}

static void drawProgress(void)
{
  const PART_PROGRESS * const part = &next.progress;
  char str[8];

  drawFill(0, LCD_WIDTH, COLOR_BG);
  drawCard(12, 156, 456, 96);
  drawBar(26, 196, 428, 14, 7, corner7, part->percent, 100, COLOR_OK);

  if (part->percent != 0)  // 0 also means unknown, e.g. printing from USB
  {
    sprintf(str, "%d", part->percent);
    drawText(&fontLabel, drawText(&fontPercent, 26, 240, str, COLOR_TEXT) + 1, 240, "%", COLOR_MUTED);
  }

  drawText(&fontTime, drawText(&fontSmall, 150, 240, "Elapsed ", COLOR_MUTED) + 3, 240, part->elapsed, COLOR_TEXT);

  if (part->remaining[0] != 0)
    drawTextRight(&fontSmall, drawTextRight(&fontTime, 454, 240, part->remaining, COLOR_TEXT) - 8, 240, "Left", COLOR_MUTED);
}

static void drawPosition(void)
{
  drawFill(0, LCD_WIDTH, COLOR_BG);
  drawCard(12, 260, 456, 48);

  for (uint8_t i = 0; i < 3; i++)
  {
    const char name[2] = {'X' + i, 0};

    drawText(&fontLabel, 26 + i * 104, 292, name, COLOR_MUTED);
    drawText(&fontValue, 46 + i * 104, 292, next.position.value[i], next.position.color[i]);
  }

  drawTextRight(&fontValue, 454, 292, next.position.speed, COLOR_TEXT);
  drawTextRight(&fontSmall, 388, 292, "Speed", COLOR_MUTED);
}

// Draw a part of the screen. "y1" and "x1" are excluded
static void drawPart(int16_t x0, int16_t y0, int16_t x1, int16_t y1, void (* draw)(void))
{
  clipX0 = x0;
  clipX1 = x1;

  LCD_SetWindow(x0, y0, x1 - 1, y1 - 1);

  for (rowY = y0; rowY < y1; rowY++)
  {
    draw();

    for (int16_t x = x0; x < x1; x++)
    {
      LCD_WR_16BITS_DATA(rowBuf[x]);
    }
  }
}

static void setTime(char * str, uint32_t seconds)
{
  const uint32_t minutes = MIN(seconds / 60, 999 * 60 + 59);

  if (minutes < 60)
    sprintf(str, "%dm %02ds", (int)minutes, (int)(seconds % 60));
  else
    sprintf(str, "%d:%02d", (int)(minutes / 60), (int)(minutes % 60));
}

static void setPosition(char * str, int32_t value, bool isZ)
{
  const char * sign = "";

  value = MAX(MIN(value, 999999), -999999);

  if (value < 0)
  {
    sign = "-";
    value = -value;
  }

  if (isZ && value < 100000)
    sprintf(str, "%s%d.%02d", sign, (int)(value / 100), (int)(value % 100));
  else
    sprintf(str, "%s%d.%d", sign, (int)(value / 100), (int)(value / 10 % 10));
}

// Marlin is waiting for a temperature. Find out if it is a lower one
static bool isCooling(void)
{
  const int16_t nozzle = linkData.nozzle_target > 0 ? linkData.nozzle - linkData.nozzle_target : 0;
  const int16_t bed = linkData.bed_target > 0 ? linkData.bed - linkData.bed_target : 0;

  return nozzle > -3 && bed > -3 && (nozzle > 5 || bed > 5);  // some margin, for the usual oscillations
}

// Convert the last received data to what has to be on the screen
static void setContent(void)
{
  const uint16_t flags = linkData.flags;
  const bool isJob = (flags & (TFT_LINK_PRINTING | TFT_LINK_PAUSED)) != 0;
  const uint32_t now = OS_GetTimeMs();

  memset(&next, 0, sizeof(next));  // also the padding, the parts are compared as a whole

  next.header.color = COLOR_WARN;
  next.header.sd = (flags & TFT_LINK_SD_FILE) != 0;

  if (flags & TFT_LINK_STOPPED)
  {
    next.header.state = "Stopped";
    next.header.color = COLOR_ERROR;
  }
  else if (flags & TFT_LINK_WAITING)
  {
    next.header.state = "Waiting";
  }
  else if (flags & TFT_LINK_PAUSED)
  {
    next.header.state = "Paused";
  }
  else if (flags & TFT_LINK_HEATING)
  {
    next.header.state = isCooling() ? "Cooling" : "Heating";
  }
  else if (flags & TFT_LINK_PRINTING)
  {
    next.header.state = "Printing";
    next.header.color = COLOR_OK;
  }
  else if (flags & TFT_LINK_BUSY)
  {
    next.header.state = "Busy";
  }
  else if (linkData.progress >= 100)
  {
    next.header.state = "Finished";
    next.header.color = COLOR_OK;
  }
  else
  {
    next.header.state = "Ready";
    next.header.color = COLOR_MUTED;
  }

  next.nozzle.value = linkData.nozzle;
  next.nozzle.target = linkData.nozzle_target;
  next.nozzle.idle = (flags & TFT_LINK_NOZZLE_IDLE) != 0;
  next.bed.value = linkData.bed;
  next.bed.target = linkData.bed_target;
  next.bed.idle = (flags & TFT_LINK_BED_IDLE) != 0;
  next.fan.value = MIN(linkData.fan, 100);

  next.message.progress = isJob || linkData.progress != 0;

  if (next.message.progress)
  {
    next.progress.percent = MIN(linkData.progress, 100);
    setTime(next.progress.elapsed, linkData.elapsed);

    if (isJob && linkData.remaining != 0)
      setTime(next.progress.remaining, linkData.remaining);
  }

  // the message scrolls if it is too long
  strcpy(next.message.text, linkData.text);

  if (strcmp(scrollText, linkData.text) != 0)
  {
    strcpy(scrollText, linkData.text);
    scrollWidth = textWidth(&fontText, scrollText);
    scrollTime = now;
  }

  next.message.x = TEXT_X;

  if (scrollWidth > TEXT_W)
  {
    const uint32_t length = scrollWidth + TEXT_GAP;
    const uint32_t time = (now - scrollTime) % (TEXT_HOLD + length / 2 * TEXT_STEP);

    if (time > TEXT_HOLD)
      next.message.x -= (time - TEXT_HOLD) / TEXT_STEP * 2;

    next.message.x2 = next.message.x + length;
  }
  else if (!next.message.progress)
  {
    next.message.x += TEXT_W / 2 - scrollWidth / 2;
  }

  for (uint8_t i = 0; i < 3; i++)
  {
    const bool unhomed = (flags & (TFT_LINK_UNHOMED_X << i)) != 0;
    const bool untrusted = (flags & (TFT_LINK_UNTRUSTED_X << i)) != 0;

    next.position.color[i] = unhomed || untrusted ? COLOR_MUTED : COLOR_TEXT;

    if (unhomed && (now / 1024) % 2 == 0)  // alternate with the value, as Marlin does
      strcpy(next.position.value[i], "?");
    else
      setPosition(next.position.value[i], linkData.position[i], i == 2);
  }

  sprintf(next.position.speed, "%d%%", linkData.speed);
}

void TFTLink_Init(void)
{
  rcvActive = false;
  linkOn = false;
  active = false;
}

enum
{
  PART_ID_HEADER = 0,
  PART_ID_NOZZLE,
  PART_ID_BED,
  PART_ID_FAN,
  PART_ID_PROGRESS,
  PART_ID_POSITION,
  PART_ID_MESSAGE,  // the last one, because it changes all the time while scrolling
  PART_ID_COUNT
};

#define CHECK_PART(id, part) do{ if (memcmp(&next.part, &shown.part, sizeof(next.part)) != 0) pending |= 1 << id; }while(0)

bool TFTLink_Refresh(void)
{
  static uint8_t pending;  // parts to be drawn, one bit per part

  if (!linkOn || OS_GetTimeMs() - linkTime > TFT_LINK_TIMEOUT || !infoSettings.marlin_fullscreen)
  {
    linkOn = false;

    if (active)
    {
      active = false;
      marlinModeDrawBorders();
      ST7920_SmoothRedraw();
    }

    return false;
  }

  setContent();

  if (!active)
  {
    active = true;
    pending = (1 << PART_ID_COUNT) - 1;
  }

  CHECK_PART(PART_ID_HEADER, header);
  CHECK_PART(PART_ID_NOZZLE, nozzle);
  CHECK_PART(PART_ID_BED, bed);
  CHECK_PART(PART_ID_FAN, fan);
  CHECK_PART(PART_ID_PROGRESS, progress);
  CHECK_PART(PART_ID_POSITION, position);
  CHECK_PART(PART_ID_MESSAGE, message);

  if (!next.message.progress)  // the message uses the space of the progress
    pending &= ~(1 << PART_ID_PROGRESS);

  // Draw only one part each time, so the received data never have to wait for long
  uint8_t id = 0;

  while (id < PART_ID_COUNT && (pending & (1 << id)) == 0)
    id++;

  switch (id)
  {
    case PART_ID_HEADER:
      drawPart(0, 0, LCD_WIDTH, 40, drawHeader);
      shown.header = next.header;
      break;

    case PART_ID_NOZZLE:
      drawPart(0, 40, 163, 152, drawNozzle);
      shown.nozzle = next.nozzle;
      break;

    case PART_ID_BED:
      drawPart(163, 40, 317, 152, drawBed);
      shown.bed = next.bed;
      break;

    case PART_ID_FAN:
      drawPart(317, 40, LCD_WIDTH, 152, drawFan);
      shown.fan = next.fan;
      break;

    case PART_ID_PROGRESS:
      drawPart(0, 194, LCD_WIDTH, 256, drawProgress);
      shown.progress = next.progress;
      break;

    case PART_ID_POSITION:
      drawPart(0, 256, LCD_WIDTH, LCD_HEIGHT, drawPosition);
      shown.position = next.position;
      break;

    case PART_ID_MESSAGE:
      drawPart(0, 152, LCD_WIDTH, next.message.progress ? 194 : 256, drawMessage);

      if (next.message.progress && !shown.message.progress)  // the message was also there
        pending |= 1 << PART_ID_PROGRESS;

      shown.message = next.message;
      break;

    default:  // nothing to draw
      return true;
  }

  pending &= ~(1 << id);

  return true;
}

#endif  // TFT_LINK
