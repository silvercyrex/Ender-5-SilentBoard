// The jobs of the bed, for PageHeight.c and PageMesh.c. A job is one word: each letter is a command, see bedNext() in PageMesh.c
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_kit.h"
#include "ui_printer.h"

typedef struct
{
  const char * title, * text;
  const char * plan;            // "?" first: asks whether the map is in use, so that it can be put back. "!" first: has no Stop, only for short ones that put things back
  const char * back;            // what puts everything back after Stop or a fault. NULL: nothing
  void (* draw)(void);          // NULL, or a drawing of 206 x 170
  void (* done)(uint8_t how);   // NULL, or called at the end, on every way out
} BED_JOB;

bool bedStart(const BED_JOB * job, const char * command, int16_t nozzle, int16_t bed);  // command: letter "C". Heat -1: leave it as it is. false: the printer is busy, it was said
void bedBack(const char * plan);        // a job that puts things back. It has no Stop
void bedArt(void);                      // the sensor taps the bed
UI_ANSWER bedEmpty(const char * text, const char * other, const char * go);  // "Is the bed empty?"
void bedTell(UI_ICON icon, const char * title, const char * format, int32_t value);        // a message with a number in 0.001 mm for its %s
extern int32_t bedValue;                // what the printer has worked out, 0.001 mm
extern int16_t bedCorner[4];            // letters "5678": the four corners, 0.001 mm

// ---- PageHeight.c
extern const uint8_t corner[4][2];
extern const char * const cornerName[];
// is the map in use? 1, 0 or UI_UNKNOWN: nothing has moved yet, so nothing has to be put back
extern int32_t mapOn;
void bedBusy(void);
