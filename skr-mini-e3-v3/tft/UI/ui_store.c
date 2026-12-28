#include "ui_store.h"
#include "ui.h"
#include "ui_printer.h"
#include "includes.h"
#include "ff.h"

typedef struct
{
  char magic[4];
  uint16_t format, headSize;
  uint32_t size, crc, ids, fonts, icons;
  uint16_t fontCount, iconCount;
  uint32_t unused1;
  uint32_t help;  // help lines and usual names of the setting rows
  uint32_t layers;  // what the pictures are made of
  uint32_t unused[4];
  uint32_t headCrc;
} HEAD;

UI_ASSETS uiAssets = UI_ASSETS_MISSING;
UI_FONTDATA uiFonts[F_COUNT];
uint32_t uiIconDir, uiLayerDir;
static uint32_t helpDir;

static uint32_t crc32(uint32_t crc, const uint8_t * p, uint32_t n)
{ // the usual CRC-32 (zlib), half a byte at a time
  static const uint32_t t[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};

  for (crc = ~crc; n--; p++)
  {
    crc = t[(crc ^ *p) & 15] ^ crc >> 4;
    crc = t[(crc ^ *p >> 4) & 15] ^ crc >> 4;
  }

  return ~crc;
}

static bool headGood(const HEAD * h)
{
  return memcmp(h->magic, "E5UI", 4) == 0 && h->headSize == sizeof(HEAD) && h->size > sizeof(HEAD) && h->size <= UI_BIN_MAX &&
         crc32(0, (const uint8_t *) h, sizeof(HEAD) - 4) == h->headCrc;
}

static bool headFits(const HEAD * h) { return h->format == UI_ASSET_FORMAT && h->ids == UI_ASSET_IDS && h->fontCount == F_COUNT && h->iconCount == I_COUNT; }

UI_ASSETS uiStoreCheck(void)
{
  HEAD h;
  uint8_t buf[512];
  uint32_t crc = 0;

  uiAssets = UI_ASSETS_MISSING;
  uiFlashRead(UI_BIN_ADDR, &h, sizeof(h));

  if (!headGood(&h)) return uiAssets;

  for (uint32_t a = sizeof(HEAD); a < h.size; )
  {
    uint32_t n = MIN(sizeof(buf), h.size - a);

    uiFlashRead(UI_BIN_ADDR + a, buf, n);
    crc = crc32(crc, buf, n);
    a += n;
  }

  if (crc != h.crc) return uiAssets;
  if (!headFits(&h)) return uiAssets = UI_ASSETS_OLD;

  uiFlashRead(UI_BIN_ADDR + h.fonts, uiFonts, sizeof(uiFonts));
  uiIconDir = UI_BIN_ADDR + h.icons;
  uiLayerDir = UI_BIN_ADDR + h.layers;
  helpDir = UI_BIN_ADDR + h.help;

  return uiAssets = UI_ASSETS_OK;
}

// two texts for each row: the help line and the usual name. Behind them the words of the pages
static void readText(uint16_t number, char * out, uint8_t size)
{
  uint16_t at;

  *out = '\0';
  if (uiAssets != UI_ASSETS_OK) return;

  uiFlashRead(helpDir + number * 2, &at, 2);
  uiFlashRead(helpDir + at, out, size);
  out[size - 1] = '\0';
}

void uiHelp(uint8_t row, char * out, uint8_t size)  { readText(row * 2, out, size); }
void uiUsual(uint8_t row, char * out, uint8_t size) { readText(row * 2 + 1, out, size); }

const char * uiWord(uint8_t word)
{
  static char text[128];

  readText(UI_ROW_COUNT * 2 + word, text, sizeof(text));
  return text;
}

static uint16_t percent;

static void installPaint(void)
{
  uiText(18, 130, 0, UI_LEFT, F_BODY_B, C_TEXT, "Setting up the screen.");
  uiText(18, 160, 0, UI_LEFT, F_BODY_B, C_DIM, "Please leave it on.");
  uiBar(18, 190, LCD_WIDTH - 36, 16, percent * 10, C_SUN);
}

bool uiStoreInstall(const char * root)
{
  FIL f;
  UINT n;
  HEAD file, chip;
  char path[40];
  uint8_t buf[512];  // f_read() copies whole sectors straight into it
  uint32_t a = 0;

  snprintf(path, sizeof(path), "%s/%s", root, UI_BIN_FILE);
  if (f_open(&f, path, FA_OPEN_EXISTING | FA_READ) != FR_OK) return false;

  uiFlashRead(UI_BIN_ADDR, &chip, sizeof(chip));

  // take only a whole file that fits to this firmware. A wrong one on the card must not replace a good one
  bool take = f_read(&f, &file, sizeof(file), &n) == FR_OK && n == sizeof(file) && headGood(&file) && headFits(&file) && f_size(&f) == file.size &&
              (uiAssets != UI_ASSETS_OK || memcmp(&file, &chip, sizeof(file)) != 0);

  if (!take || f_lseek(&f, 0) != FR_OK) { f_close(&f); return false; }

  uiAssets = UI_ASSETS_MISSING;  // from here on only the font in the program
  percent = 0;
  uiPaintOnce(installPaint, 0, LCD_HEIGHT);

  while (a < file.size && f_read(&f, buf, sizeof(buf), &n) == FR_OK && n)
  {
    if (a % 0x1000 == 0) W25Qxx_EraseSector(UI_BIN_ADDR + a);

    // the first page stays empty until the end: without it the rest does not count
    if (a == 0) W25Qxx_WritePage(buf + 256, UI_BIN_ADDR + 256, 256);
    else
      for (UINT k = 0; k < n; k += 256) W25Qxx_WritePage(buf + k, UI_BIN_ADDR + a + k, 256);

    a += n;
    if (percent != a * 100 / file.size) { percent = a * 100 / file.size; uiPaintOnce(installPaint, 190, 16); }
  }

  if (a == file.size && f_lseek(&f, 0) == FR_OK && f_read(&f, buf, 256, &n) == FR_OK && n == 256) W25Qxx_WritePage(buf, UI_BIN_ADDR, 256);

  f_close(&f);
  uiStoreCheck();

  return true;
}

//
// Print pictures
//

static struct { UI_PICHEAD head; uint32_t addr, pos, left; uint8_t x, colors; uint8_t page[256]; } pic;  // pos: next half byte

static bool picRead(uint8_t slot, UI_PICHEAD * h)
{
  uiFlashRead(UI_PIC_ADDR + slot * UI_PIC_SIZE, h, 16);
  return h->magic == UI_PIC_MAGIC;
}

uint8_t uiPicFind(uint32_t key, uint8_t kind)
{
  UI_PICHEAD h;
  uint8_t i = 0;

  while (i < UI_PIC_COUNT && !(picRead(i, &h) && h.key == key && h.kind == kind)) i++;
  return i;
}

static uint32_t picNewest(uint8_t * oldest)
{
  UI_PICHEAD h;
  uint32_t low = 0xFFFFFFFF, high = 0;

  for (uint8_t i = 0; i < UI_PIC_COUNT; i++)
  {
    uint32_t age = picRead(i, &h) ? h.age : 0;

    if (age < low) { low = age; *oldest = i; }
    high = MAX(high, age);
  }

  return high;
}

uint8_t uiPicOldest(void) { uint8_t i = 0; picNewest(&i); return i; }

void uiPicErase(uint8_t slot, uint8_t sector)
{
  if (slot < UI_PIC_COUNT && sector < UI_PIC_SIZE / 0x1000) W25Qxx_EraseSector(UI_PIC_ADDR + slot * UI_PIC_SIZE + sector * 0x1000);
}

bool uiPicBegin(uint8_t slot, uint32_t key, uint8_t kind, uint8_t w, uint8_t h, const uint16_t * color, const uint8_t * alpha, uint8_t colors)
{
  uint8_t oldest;

  pic.left = 0;
  if (slot >= UI_PIC_COUNT || w == 0 || h == 0 || colors > 15 || sizeof(UI_PICHEAD) + (w + 1) / 2 * h > UI_PIC_SIZE) return false;

  memset(&pic, 0, sizeof(pic));
  memset(pic.page, 0xFF, sizeof(pic.page));
  pic.head.magic = UI_PIC_MAGIC; pic.head.key = key; pic.head.age = picNewest(&oldest) + 1;
  pic.head.w = w; pic.head.h = h; pic.head.kind = kind;
  memcpy(pic.head.color, color, colors * 2);
  memcpy(pic.head.alpha, alpha, colors);
  pic.addr = UI_PIC_ADDR + slot * UI_PIC_SIZE; pic.pos = sizeof(UI_PICHEAD) * 2; pic.left = w * h; pic.colors = colors;

  return true;
}

static void picPut(uint8_t color)
{
  uint8_t * b = &pic.page[pic.pos / 2 & 255];

  *b = (pic.pos & 1) ? (*b & 0xF0) | color : color << 4 | 15;

  if ((++pic.pos & 511) == 0)
  {
    W25Qxx_WritePage(pic.page, pic.addr + pic.pos / 2 - 256, 256);
    memset(pic.page, 0xFF, sizeof(pic.page));
  }
}

bool uiPicRun(uint8_t color, uint32_t count)
{
  if (color > pic.colors || count > pic.left) return false;

  for (pic.left -= count; count; count--)
  {
    picPut(color);
    if (++pic.x == pic.head.w) { pic.x = 0; if (pic.pos & 1) picPut(0); }  // each row begins with a new byte
  }

  return true;
}

bool uiPicEnd(void)
{
  if (pic.addr == 0 || pic.left) return false;
  if (pic.pos & 511) W25Qxx_WritePage(pic.page, pic.addr + (pic.pos / 2 & ~255u), 256);

  // the head comes last. Its place was written with ones, and those can still become zeros
  W25Qxx_WritePage((uint8_t *) &pic.head, pic.addr, sizeof(UI_PICHEAD));
  pic.addr = 0;

  return true;
}
