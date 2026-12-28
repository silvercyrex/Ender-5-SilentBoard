// What the screen itself remembers, see design/parts/8.md, 8.4
#include "ui_prefs.h"
#include "includes.h"
#include "ui.h"
#include "ui_frame.h"
#include "ui_inside.h"
#include "ui_printer.h"
#include "ui_store.h"

// Two sectors of the picture flash. Always the older one is written, and its number and checksum come last. So the values
// from before are still there if the power goes off in the middle
//   version (2 bytes), size of UI_PREFS (2 bytes), UI_PREFS, number of this writing (4 bytes), CRC-32 of all before it
#define PREFS_ADDR    0x200000
#define PREFS_SECTOR  0x1000
#define PREFS_VERSION 1       // new fields only at the end of UI_PREFS, then older and newer programs can read each other's values
#define PAGE_BYTES    256     // the chip writes at most this much at once

typedef struct { uint16_t version, size; } HEAD;
typedef struct { uint32_t number, crc; } TAIL;

_Static_assert(sizeof(HEAD) + sizeof(UI_PREFS) + sizeof(TAIL) <= PREFS_SECTOR, "UI_PREFS does not fit into one sector");

UI_PREFS uiPrefs;

static uint32_t number = 0;   // of the newest one in the chip
static uint8_t newest = 1;    // its sector
static bool changed = false;
static uint32_t changeTime;

static uint32_t crc32(uint32_t crc, const uint8_t * p, uint32_t n)
{
  for (crc = ~crc; n--; p++)
  {
    crc ^= *p;
    for (uint8_t i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
  }

  return ~crc;
}

//
// Our normal values
//

static void readText(uint32_t addr, char * to, uint8_t size)
{ // one text of BTT's stores, at most as long as our own place for it
  char text[MAX_STRING_LENGTH + 1];

  W25Qxx_ReadBuffer((uint8_t *) text, addr, sizeof(text));
  text[sizeof(text) - 1] = '\0';
  strncpy_no_pad(to, text, size);
}

static void readKinds(void)
{ // names and heat of the first three come from config.ini, or from the values in the program
  static const char * const words[3] = {"the normal one", "stronger", "bends"};

  for (uint8_t i = 0; i < 3; i++)
  {
    UI_KINDDATA * k = &uiPrefs.kind[i];
    uint16_t nozzle, bed;

    readText(PREHEAT_STORE_ADDR + offsetof(PREHEAT_STORE, preheat_name) + i * (MAX_STRING_LENGTH + 1), k->name, sizeof(k->name));
    W25Qxx_ReadBuffer((uint8_t *) &nozzle, PREHEAT_STORE_ADDR + offsetof(PREHEAT_STORE, preheat_hotend) + i * sizeof(nozzle), sizeof(nozzle));
    W25Qxx_ReadBuffer((uint8_t *) &bed, PREHEAT_STORE_ADDR + offsetof(PREHEAT_STORE, preheat_bed) + i * sizeof(bed), sizeof(bed));
    strcpy(k->words, words[i]);
    k->nozzle = MIN(nozzle, FRAME_MAX_NOZZLE);
    k->bed = MIN(bed, FRAME_MAX_BED);
    k->colour = 0;
    k->material = MAT_OTHER;
    for (uint8_t m = 0; m < MAT_OTHER; m++) if (!strcmp(k->name, uiMaterialName(m))) k->material = m;
  }
}

static void readButtons(void)
{ // the lines custom_label and custom_gcode. On the screen the parts of one button are divided by "|"
  uint8_t count;

  memset(uiPrefs.own, 0, sizeof(uiPrefs.own));
  W25Qxx_ReadBuffer(&count, CUSTOM_GCODE_ADDR + offsetof(CUSTOM_GCODES, count), 1);

  for (uint8_t i = 0; i < MIN(count, COUNT(uiPrefs.own)); i++)
  {
    readText(CUSTOM_GCODE_ADDR + offsetof(CUSTOM_GCODES, name) + i * (MAX_GCODE_NAME_LENGTH + 1), uiPrefs.own[i].name, sizeof(uiPrefs.own[i].name));
    readText(CUSTOM_GCODE_ADDR + offsetof(CUSTOM_GCODES, gcode) + i * (MAX_GCODE_LENGTH + 1), uiPrefs.own[i].commands, sizeof(uiPrefs.own[i].commands));

    char * c = uiPrefs.own[i].commands;

    for (char * p = c; *p; p++) if (*p == '\n') *p = '|';
    if (c[0] && c[strlen(c) - 1] == '|') c[strlen(c) - 1] = '\0';
  }
}

void uiPrefsFromFile(void)
{
  readKinds();
  readButtons();
  uiPrefsChanged();
}

// what a person has done stays: which filament is in, the names and notes of the maps, the last file
static void normal(void)
{
  uiPrefs.light = false;
  uiPrefs.screwPitch = FRAME_SCREW_PITCH;
  uiPrefs.screwOther = false;
  uiPrefs.fade = 10;
  uiPrefs.motorSeconds = 120;
}

void uiPrefsNormal(void)
{
  uint8_t rotated = infoSettings.rotated_ui;

  initSettings();  // the touch calibration is not among these
  infoSettings.mode = MODE_SERIAL_TSC;
  infoSettings.rotated_ui = rotated;  // turning the picture needs a new calibration, that is done by its own row
  normal();
  uiPrefsFromFile();
  uiScreenShow();
}

//
// Reading and writing
//

static bool readOne(uint8_t sector, uint32_t * n)
{
  uint32_t addr = PREFS_ADDR + sector * PREFS_SECTOR, crc = 0, left;
  uint8_t part[64];
  HEAD h;
  TAIL t;

  uiFlashRead(addr, &h, sizeof(h));
  if (h.version == 0 || h.version == 0xFFFF || h.size == 0 || h.size > PREFS_SECTOR - sizeof(HEAD) - sizeof(TAIL)) return false;

  left = sizeof(HEAD) + h.size + sizeof(t.number);
  for (uint32_t a = addr; left; )
  {
    uint32_t some = MIN(left, sizeof(part));

    uiFlashRead(a, part, some);
    crc = crc32(crc, part, some);
    a += some;
    left -= some;
  }

  uiFlashRead(addr + sizeof(HEAD) + h.size, &t, sizeof(t));
  *n = t.number;
  return crc == t.crc;
}

void uiPrefsLoad(void)
{
  uint32_t n[2] = {0, 0};
  bool good[2] = {readOne(0, &n[0]), readOne(1, &n[1])};

  changed = false;
  memset(&uiPrefs, 0, sizeof(uiPrefs));
  uiPrefs.kindIn = UI_KIND_UNKNOWN;
  normal();
  readKinds();

  if (!good[0] && !good[1]) { number = 0; newest = 1; return; }

  newest = (good[0] && good[1]) ? (int32_t) (n[1] - n[0]) > 0 : good[1];
  number = n[newest];

  HEAD h;
  uint32_t addr = PREFS_ADDR + newest * PREFS_SECTOR;

  uiFlashRead(addr, &h, sizeof(h));
  uiFlashRead(addr + sizeof(h), &uiPrefs, MIN(h.size, sizeof(uiPrefs)));
}

static void save(void)
{
  uint8_t older = !newest;
  uint32_t addr = PREFS_ADDR + older * PREFS_SECTOR;
  HEAD h = {PREFS_VERSION, sizeof(UI_PREFS)};
  TAIL t = {number + 1, 0};

  t.crc = crc32(crc32(crc32(0, (uint8_t *) &h, sizeof(h)), (uint8_t *) &uiPrefs, sizeof(uiPrefs)), (uint8_t *) &t.number, sizeof(t.number));

  const struct { const uint8_t * from; uint16_t size; } parts[] = {{(uint8_t *) &h, sizeof(h)}, {(uint8_t *) &uiPrefs, sizeof(uiPrefs)}, {(uint8_t *) &t, sizeof(t)}};
  uint8_t page[PAGE_BYTES];
  uint16_t n = 0;

  W25Qxx_EraseSector(addr);

  for (uint8_t i = 0; i < COUNT(parts); i++)
    for (uint16_t k = 0; k < parts[i].size; k++)
    {
      page[n++] = parts[i].from[k];
      if (n < PAGE_BYTES && (i < COUNT(parts) - 1 || k < parts[i].size - 1)) continue;

      W25Qxx_WritePage(page, addr, n);
      addr += n;
      n = 0;
    }

  newest = older;
  number = t.number;
}

void uiPrefsChanged(void)
{
  changed = true;
  changeTime = OS_GetTimeMs();
}

void uiPrefsTask(void)
{
  // erasing takes up to 0.4 s, the values of BTT even longer. A print from the stick must not wait for that
  if (!changed || OS_GetTimeMs() - changeTime < 2000 || (isPrintingFromTFT() && !isPaused())) return;

  changed = false;
  save();
  saveSettings();  // the values that BTT keeps, only if one is different
}

//
// Small questions
//

uint16_t uiMotorSeconds(void) { return uiPrefs.motorSeconds; }

const char * uiMaterialName(uint8_t material)
{
  static const char * const names[] = {"PLA", "PETG", "TPU", "ABS", "ASA", "PA", "PC", "PVA", "HIPS", "other"};

  return names[MIN(material, MAT_OTHER)];
}

// "PLA-CF" and "PLA+" count as PLA: only the letters up to the first other sign
int8_t uiKindFor(const char * material)
{
  uint8_t n = 0;

  while ((material[n] | 32) >= 'a' && (material[n] | 32) <= 'z') n++;

  for (int8_t i = 0; n && i < 3; i++)
  {
    const char * name = uiMaterialName(uiPrefs.kind[i].material);

    if (uiPrefs.kind[i].material != MAT_OTHER && strlen(name) == n && strncasecmp(name, material, n) == 0) return i;
  }

  return -1;
}
