// What the files of BTT call instead of their old menus. The pages do not need this file
#pragma once
#include <stdbool.h>
#include <stdint.h>

void uiStart(void);                          // HW_Init(): pictures, settings file and signs. The font in the program works from here on
void uiBegin(void);                          // HW_Init(), at its end: serial ports and first page
void uiKnobInit(void);
void uiBackLoop(void);                       // loopBackEnd(): everything of our own that goes on behind every page
void uiConfigProblem(const char * line);     // config.c: a line of config.ini cannot be used
void uiCrossPage(uint16_t x, uint16_t y, uint8_t state);  // Touch_Screen.c, calibration. 0: a cross at x, y. 1: it went well. 2: once more
void uiBeforeOwnPrint(void);                 // Printing.c: before the first line of a print from the stick
void uiStopRound(void);                      // Printing.c: again and again while Stop waits for the end of the print. In PagePrint.c
void uiStopOver(void);                       // PrintGuard.c: that waiting is over
void uiPrintBegins(void);                   // a new print: PRINT begins with the warm-up
float uiFilamentSteps(void);                 // coordinate.c: steps for one mm of filament
