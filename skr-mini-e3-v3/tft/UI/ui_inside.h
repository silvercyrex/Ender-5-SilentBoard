// Only for ui_printer.c, ui_jobs.c, ui_copy.c, ui_prefs.c and ui_glue.c. The pages do not need this file
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_printer.h"

typedef enum { UI_MARK_READ, UI_MARK_SET, UI_MARK_SAVE, UI_MARK_MESH, UI_MARK_JOB, UI_MARK_COPY, UI_MARKS } UI_MARKFOR;
bool uiMark(UI_MARKFOR who);            // puts "M118 P1 ui <n>" behind the question
bool uiMarkOpen(UI_MARKFOR who);        // its line has not come back yet
bool uiMarkWaits(UI_MARKFOR who);       // it is not even sent: the command in front of it still runs
void uiMarkForget(UI_MARKFOR who);
uint32_t uiQuiet(void);                 // milliseconds since the last sign of life. Temperatures do not count
uint8_t uiFree(void);                   // free places in the queue to the printer

bool uiTakeLine(const char * line);     // reads one line into the values
void uiTakeInto(int32_t * list);        // from now on into this list. NULL: into uiValue again
void uiCommandXyz(char * out, const char * code, const int32_t v[3]);  // code "M851" or "M206"
void uiSentNote(const char * gcode);
void uiMapWhole(void);

void uiAdjustTouch(void);               // the calibration, from a page. Ends when the finger is up again
void uiScreenShow(void);                // rows with @: from infoSettings and uiPrefs
void uiPrinterStart(void);              // uiStart(): nothing is known about the printer
void uiPrinterTask(void);               // uiBackLoop()
void uiForeignStart(void);              // a print of OctoPrint begins
void uiPartsForget(void);

bool uiJobLine(const char * line);      // true: the job knows this line, no message on the screen
void uiJobTask(void);
void uiJobOver(uint8_t how);             // UI_END_FOREIGN or UI_END_HALTED: ends at once, sends nothing

void uiCopyLine(const char * line);
void uiCopyTask(void);
