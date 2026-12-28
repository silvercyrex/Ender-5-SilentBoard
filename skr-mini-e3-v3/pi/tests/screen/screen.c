// The parts around PiLink.c, Pictures.c and ui_store.c: the flash chip, the time, and what a page of the screen does
#include "includes.h"
#include "ui.h"
#include "ui_store.h"
#include "Pictures.h"
#include "PiLink.h"
#include "WiFiLink.h"

static uint8_t flash[0x500000];
static uint32_t mistakes;
static uint32_t (*clockOf)(void);

uint32_t OS_GetTimeMs(void) { return clockOf(); }
void strncpy_no_pad(char * to, const char * from, size_t size) { snprintf(to, size, "%s", from); }

void W25Qxx_WritePage(uint8_t * b, uint32_t a, uint16_t n)
{
  if (a % 256 + n > 256 || a + n > sizeof(flash)) { mistakes++; return; }
  for (; n; n--, b++, a++)
  { // a chip like this can only turn ones into zeros
    if ((flash[a] & *b) != *b) mistakes++;
    flash[a] &= *b;
  }
}

void W25Qxx_ReadBuffer(uint8_t * b, uint32_t a, uint16_t n) { memcpy(b, flash + a, n); }
void W25Qxx_EraseSector(uint32_t a) { memset(flash + (a & ~4095u), 0xFF, 4096); }

// ui_store.c can also paint its own progress. Not here
void uiFlashRead(uint32_t a, void * b, uint32_t n) { memcpy(b, flash + a, n); }
void uiPaintOnce(void (*paint)(void), int16_t y, int16_t h) { (void) paint; (void) y; (void) h; }

// ---- for Python

void screenStart(const WIFI_LINK_IO * io, uint32_t (*ms)(void), const uint8_t * dirt)
{ // dirt: 256 bytes that are in the whole chip before
  clockOf = ms;
  for (uint32_t i = 0; i < sizeof(flash); i++) flash[i] = dirt[i & 255];
  wifiLinkInit(io);
  piLinkStart(true);
}

void screenRound(void) { wifiLinkTick(); piLinkTick(); picTask(); }  // one round of the main loop

uint32_t screenMistakes(void) { return mistakes; }

int screenPicture(uint32_t id, char size, UI_PICHEAD * head, uint8_t * pixels)
{ // asks for it as a page does. When it is there: its head, and one byte for each pixel. Return PIC_STATE
  uint8_t slot;

  picWantPi(id, size);
  PIC_STATE state = picState(id, size, &slot);
  if (state != PIC_READY) return state;

  uint32_t a = UI_PIC_ADDR + slot * UI_PIC_SIZE;
  uiFlashRead(a, head, sizeof(*head));
  a += sizeof(*head);

  for (uint8_t y = 0; y < head->h; y++, a += (head->w + 1) / 2)
    for (uint8_t x = 0; x < head->w; x++) *pixels++ = x & 1 ? flash[a + x / 2] & 15 : flash[a + x / 2] >> 4;

  return state;
}
