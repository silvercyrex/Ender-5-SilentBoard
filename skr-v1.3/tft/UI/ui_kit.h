// Parts that every page uses, section 4. All drawing functions are called in paint().
#pragma once
#include <stddef.h>
#include "ui.h"

// ---- question. The safe answer is yellow and right, the dangerous one red (or plain) and left. Everywhere
typedef struct { const char * question, * text, * left, * middle, * right; UI_KIND leftKind; UI_ICON icon; } UI_ASK;  // middle NULL: two buttons. left NULL: one
typedef enum { UI_ASK_LEFT, UI_ASK_RIGHT, UI_ASK_MIDDLE, UI_ASK_CLOSED } UI_ANSWER;  // CLOSED: a print began, a fault, or closed from outside
extern const UI_ASK uiAskChanges, uiAskHelper;  // two that come from more than one place
UI_ANSWER uiAsk(const UI_ASK * ask);   // waits and runs loopProcess(). ONLY from tap(): never from tick(), line(), end() or a function that parseAck() calls
void uiAskLater(const UI_ASK * ask, void (* left)(void), void (* right)(void));  // does not wait, copies the texts, from everywhere. In the queue of 4. The same question twice stands there once
void uiAskDrop(void (* left)(void));   // closes and forgets the questions whose left button calls this: what they ask about is over
void uiTell(UI_ICON icon, const char * title, const char * text);                // one button "OK", does not wait, same queue
bool uiBoxShows(void);  // a question or a message is on top

// ---- a page over the page that is open, like the editor and the keyboard. Returns when its tap() has called CLOSE_MENU(), or when
// something closes everything. Messages may come on top of it and go again. Only from tap(). false: no place
bool uiOver(const UI_PAGE * page);

// ---- the last 10 messages, for MESSAGES
typedef enum { UI_FROM_PRINTER, UI_FROM_WIFI, UI_FROM_SCREEN } UI_FROM;
void uiMessage(UI_FROM from, const char * text);  // only writes it down, with the time
uint8_t uiUnread(void);
void uiDialogLine(const char * line);  // every line of the printer: finds faults (5.10) and the end of a question. Called by uiPrinterLine()

// ---- choice of one: up to 10 words, or up to 8 colours as tiles. -1: nothing chosen. Only from tap()
int8_t uiSheet(const char * title, const char * const * items, uint8_t count, int8_t chosen);
extern const char * const uiColourNames[8];  // of filament
extern const UI_COL uiColours[8];
int8_t uiSheetColour(const char * title, const char * const * items, const UI_COL * colours, uint8_t count, int8_t chosen);

// ---- values. Only from tap()
bool uiEdit(uint8_t row);  // a row of the table. true: sent
bool uiNumber(const char * title, const char * help, const char * unit, uint8_t dec, int32_t min, int32_t max, int32_t step, int32_t normal, int32_t * value);
bool uiPad(const char * title, const char * unit, uint8_t dec, int32_t min, int32_t max, bool zeroToo, int32_t * value);
bool uiTypeText(const char * title, const char * ok, char * text, uint8_t size, bool secret);

// ---- lists
typedef struct { const char * name, * help; uint8_t flags; void (* open)(void); } UI_ACTION;  // rows with an arrow, in front of the rows of the table. flags as UI_ROW: F_NOPRINT, F_CONFIRM
typedef struct { uint8_t page; const UI_ACTION * actions; uint8_t actionCount; } UI_LIST;
void uiListPage(const UI_LIST * list);  // body of a page function: header, rows, arrows, undo and save, editing, everything

extern uint8_t uiListRow;  // the row with an arrow that was tapped, for its open(): several rows can share one function
void uiListForget(void);  // the lists begin at their first page again

// ---- the arrows of a list with more than one page: buttons 2 and 3 at x 408, rows are 384 wide then. For lists that are no table
void uiArrows(uint8_t page, uint8_t pages);
bool uiTurn(uint8_t id, UI_EVENT event, uint8_t * page, uint8_t pages);  // from tap(). true: *page is another one now

// ---- pieces
void uiNumberText(char * out, uint8_t size, int32_t value, uint8_t dec, const char * unit);  // "0.08 mm", "210°". unit "": only the number. For commands
void uiNumberShow(char * out, uint8_t size, int32_t value, uint8_t dec, const char * unit);  // the same with a real minus, for paint(). Two bytes longer
void uiStepper(uint8_t idMinus, uint8_t idPlus, int16_t y, int16_t h, const char * name, const char * now, const char * value);  // now NULL, or "now 209°" below the name
// uiButton() with F_BIG_B and uiText() with four arguments instead of seven to nine: each call needs 20 bytes less of the program.
// The place is one number: x, y, w below 512, h in steps of 4 up to 124. For uiSay() y is the base line and h is 0
#define UI_AT(x, y, w, h)       ((uint32_t) (x) | (uint32_t) (y) << 9 | (uint32_t) (w) << 18 | (uint32_t) ((h) / 4) << 27)
#define UI_WITH(icon)           ((uint32_t) ((icon) + 1) << 8)          // | behind the kind
#define UI_IN(font)             ((uint32_t) ((font) ^ F_BIG_B) << 28)   // | behind the kind: another font than F_BIG_B
#define UI_AS(align, font, color) ((align) | (font) << 4 | (color) << 8)  // color: only a C_...
void uiPut(uint8_t id, uint32_t at, uint32_t kind, const char * label);   // uiPut(1, UI_AT(16, 240, 128, 64), UI_PANEL | UI_WITH(I_STOP_28), "Stop")
void uiSay(uint32_t at, uint32_t as, const char * text);                  // uiSay(UI_AT(16, 90, 448, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), "Text")
void uiLines(uint32_t at, uint32_t as, const char * text);                // uiTextBox() in the same way: up to 4 lines, their distance is the usual one of the font
void uiSteps(uint8_t count, uint8_t now);  // bar of a wizard at y 58
void uiStepPage(const char * title, uint8_t count, uint8_t now, UI_ART art, const char * text);  // step of a wizard, 4.9: header, bar, drawing at the left, text at the right
void uiTwo(uint8_t leftId, UI_ICON leftIcon, const char * left, uint8_t rightId, UI_ICON rightIcon, const char * right);  // bottom row, the right one is yellow. I_STOP_28 for every "Stop", I_CHECK_28 for "It is in", "Yes, save". Else I_NONE
void uiStopButton(uint8_t id);  // "Stop" at its place, 336, 240
void uiHeadIcon(uint8_t backId, const char * title, uint8_t id, UI_ICON icon);  // header with a button at 408 instead of clock and Wi-Fi mark
void uiHeadText(uint8_t backId, const char * title, const char * right);        // header with a text instead of them
void uiMap(int16_t x, int16_t y, uint8_t fields, uint8_t size, uint8_t gap, const int16_t (* z)[10], int8_t markI, int8_t markJ);
void uiModel(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t slot, uint16_t done);  // the picture, or the neutral drawing if the slot is empty
void uiHeatChart(void);  // the last 4 minutes of nozzle and bed with their goals, 16, 56, 448, 124. Dirty it when uiHeatLog() has a new value, every 2 s
void uiHelp(uint8_t row, char * out, uint8_t size);   // help line from ui.bin
void uiUsual(uint8_t row, char * out, uint8_t size);  // "Junction deviation, M205 J" from ui.bin
const char * uiWord(uint8_t word);                    // a long text of a page from ui.bin, W_... of assets/words.txt. Good until the next call: not for uiAsk(). uiTell() copies it

// ---- a wizard or anything else that moves or heats on a page of its own. Between begin and end the Pi is told "busy"
// end() is called once on every way out. how: UI_END_ of ui_printer.h
void uiWizardBegin(void (* end)(uint8_t how));
void uiWizardEnd(uint8_t how);
bool uiWizardOpen(void);
bool uiSettleChanges(void);  // before a wizard that ends with M500, N6: asks what to do with other changes. false: they are still there. Only from tap()
void uiWizardWatch(void);  // in the main loop: a print of OctoPrint has begun
