// What the screen itself remembers, 8.4. Two sectors in the picture flash, the older one is written.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { MAT_PLA, MAT_PETG, MAT_TPU, MAT_ABS, MAT_ASA, MAT_PA, MAT_PC, MAT_PVA, MAT_HIPS, MAT_OTHER } UI_MATERIAL;  // what the slicer writes, for the check before a print
typedef struct { char name[9], words[17]; uint8_t material; int16_t nozzle, bed; uint8_t colour; } UI_KINDDATA;
enum { UI_KIND_UNKNOWN = -2, UI_KIND_NOTHING = -1 };
typedef struct
{
  UI_KINDDATA kind[3];
  int8_t kindIn;                 // 0 to 2, UI_KIND_NOTHING, UI_KIND_UNKNOWN
  bool light;
  char slotName[7][13];
  uint8_t slotWorked[7][13];     // one bit for each point that was worked out, not measured, 4.10
  struct { char name[15], commands[91]; } own[6];
  uint8_t screwPitch;            // 0.01 mm
  bool screwOther;               // turns the other way
  uint8_t fade;                  // mm, sent after a new map
  uint16_t motorSeconds;         // M84 S, wanted. PrintGuard puts it back after a pause, and it is sent after each connection
  uint32_t lastFile, configSum;
} UI_PREFS;
extern UI_PREFS uiPrefs;
void uiPrefsLoad(void);          // at the start. Nothing usable: our normal values
void uiPrefsChanged(void);       // after each change, stored 2 s later
void uiPrefsTask(void);          // in loopBackEnd()
void uiPrefsNormal(void);        // "Our normal values" on SCREEN: all rows with @, the kinds, the own buttons and the values here. Not: filament in the printer, maps, last file
void uiPrefsFromFile(void);      // ui_glue.c: kinds and own buttons from the lines of a new config.ini
uint16_t uiMotorSeconds(void);   // for PrintGuard.c, which has 120 in two places today
int8_t uiKindFor(const char * material);          // "PLA" of a file -> 0 to 2, -1: none of the three kinds is of this material
const char * uiMaterialName(uint8_t material);
