#ifndef _SIMPLE_PAGE_H_
#define _SIMPLE_PAGE_H_

// A plain full screen page: title, a few lines of text or 4 rows, and up to 4 buttons at the bottom

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "GUI.h"

#define PAGE_ROWS     4
#define PAGE_BUTTONS  4
#define PAGE_BUTTON_0 PAGE_ROWS  // pageGetKey() returns 0 to 3 for the rows and 4 to 7 for the buttons
#define PAGE_BUTTON_1 (PAGE_ROWS + 1)
#define PAGE_BUTTON_2 (PAGE_ROWS + 2)
#define PAGE_BUTTON_3 (PAGE_ROWS + 3)
#define PAGE_NO_KEY   0xFFFF

// draw the title and the buttons. A button that is NULL is left out. The text of the title must stay in memory.
// "drawRow" draws one row, it is NULL on a page with text
void pageOpen(const char * title, const char * const * buttons, uint8_t count,
              void (* drawRow)(uint8_t row, const GUI_RECT * rect, bool pressed));

// draw the text, line by line, in the middle. Lines are separated by "\n", a line that starts with "\t" is large.
// Nothing happens if this text is already on the screen
void pageSetText(const char * text);

const char * pageGetText(void);  // for the tests

uint16_t pageGetKey(void);

#ifdef __cplusplus
}
#endif

#endif
