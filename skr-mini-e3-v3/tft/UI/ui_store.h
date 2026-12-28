// The picture file TFT35/ui.bin and the flash chip. Map of the chip (8 MB):
//   0x000000  ui.bin, at most 1 MB
//   0x100000  slots for print pictures, 16 kB each (64 slots up to 0x200000)
//   0x200000  free
//   0x4D0000  BTT: signs, 0x4E7000 .. 0x4F2FFF: values of config.ini. Not touched, the addresses stay as they are
//   0x500000  free (3 MB)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define UI_BIN_ADDR   0x000000
#define UI_BIN_MAX    0x100000
#define UI_PIC_ADDR   0x100000
#define UI_PIC_SIZE   0x4000
#define UI_PIC_COUNT  64
#define UI_BIN_FILE   "TFT35/ui.bin"

typedef enum
{
  UI_ASSETS_OK,
  UI_ASSETS_MISSING,  // nothing or something damaged in the chip
  UI_ASSETS_OLD       // a whole ui.bin, but for another firmware
} UI_ASSETS;

UI_ASSETS uiStoreCheck(void);           // reads and checks the chip, about 0.4 s. Without good assets all texts use the font in the program
bool uiStoreInstall(const char * root); // copies ui.bin from the SD card if it is another one than the one in the chip. true: chip has changed
void uiFlashRead(uint32_t addr, void * buf, uint32_t len);

// a print picture. Its key is the id of the Pi (32 bit) or a checksum of the USB file's name, size and date
#define UI_PIC_MAGIC  0x32434950  // "PIC2"
typedef struct { uint32_t magic, key, age; uint8_t w, h, kind, unused; uint16_t color[15]; uint8_t alpha[15], end[3]; } UI_PICHEAD;  // 64 bytes

uint8_t uiPicFind(uint32_t key, uint8_t kind);         // UI_PIC_COUNT: not there. kind: small or large one of the same print
void uiPicErase(uint8_t slot, uint8_t sector);         // sector 0 to 3, 45 ms each: call it once per round of the main loop before uiPicBegin()
uint8_t uiPicOldest(void);                             // the slot to use next: an empty one, or the one that was written first
bool uiPicBegin(uint8_t slot, uint32_t key, uint8_t kind, uint8_t w, uint8_t h, const uint16_t * color, const uint8_t * alpha, uint8_t colors);
bool uiPicRun(uint8_t color, uint32_t count);          // the next pixels, row by row. 0: transparent. false: more than w*h, or a wrong number
bool uiPicEnd(void);                                   // only now the slot is valid. false: pixels are missing

// used by ui.c
typedef struct { uint32_t glyphs, kern; uint16_t count, digit; uint8_t size, ascii, up, down; } UI_FONTDATA;  // digit: widest digit, 1/16 pixel
extern UI_ASSETS uiAssets;
extern UI_FONTDATA uiFonts[];
extern uint32_t uiIconDir, uiLayerDir;
