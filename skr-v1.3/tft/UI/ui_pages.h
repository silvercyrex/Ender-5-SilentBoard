// Page numbers, page functions and the few doors between the packages.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "ui_pageids.inc"   // made by check.py: enum PAGE_HOME ..., void page_HOME(void); ...
bool uiMayOpen(uint8_t page);     // first line of every page function: level, printing rule, question for the helper
void uiOpen(uint8_t page);        // OPEN_MENU() of its function
bool uiInStack(uint8_t page);     // open, but maybe under another page
bool uiShows(uint8_t page);       // is it on top? For the backend instead of MENU_IS()
void uiGoHome(void);              // closes everything above HOME, or above PRINT while something prints
const char * uiPageTitle(uint8_t page);
bool uiHelperPage(void);          // a page of the helper area is on top

// A page of eight tiles 4 x 2: HELPER, BED, SETTINGS, SYSTEM. Each opens its page and has its title. The whole body of the page function
typedef struct { uint8_t page; int16_t icon; } UI_TILE;
void uiHub(uint8_t page, const UI_TILE tiles[8]);

typedef enum { FILMOVE_RUNS, FILMOVE_DONE, FILMOVE_STOPPED, FILMOVE_FAILED } FILMOVE_RESULT;
void filmoveOpen(int8_t kind, bool inPause);      // P2, for P1. kind -1: only take it out. In a pause: heats to the print's own value at the end, sends no G28, no G27, no heater off
FILMOVE_RESULT filmoveResult(void);               // PAUSED looks at it when it is on top again
void firstOpen(bool later);                       // P1. later: opened by ADJUST2, the text says "Changes the height now"
void uiHeatForgotten(void);                       // P2, for the main loop. Heaters from WARMUP and HEAT go off after half an hour without a print or a job
bool printSays(const char * text);                // P1, for addToast(): a status message that WARM or PART shows itself, so no notice over the title
void pushWarmAsk(void);                           // P2: "Warm it up first" with the three kinds
void terminalAsk(const char * gcode);             // P4: opens TERMINAL and sends this, so one sees the whole answer
void uiGood(const char * text);                    // P4: a notice with a check mark
bool uiSure(const char * question, const char * text, const char * yes, uint8_t kind);  // "Back" is right and yellow
bool uiQuestion(const char * gcode, bool (* line)(const char * text));  // P4: one command that moves nothing, waits until all its answers have come. false: none came. Only from tap()
