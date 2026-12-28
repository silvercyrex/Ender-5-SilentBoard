// Drawing for the touch screen: anti-aliased text, tinted icons, rounded buttons, pictures. No flicker: every pixel
// is composed in RAM first and goes to the display once.
//
// A page has one paint function. It draws the WHOLE page, always in the same way, from the current values. The engine calls it
// several times, for one strip of the changed area at a time, and everything outside is skipped quickly. The same function also
// answers "which button is under the finger", so each position stands in one place only. Hence the rules for paint functions:
//   - no side effects, no waiting, no sending, no static counters, no loopProcess()
//   - draw from back to front. The page is already filled with C_BG
//   - y of a text is its base line. With a font of size s, text looks centred on a line c when base = c + 0.36 s (capitals)
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui_assets.h"  // UI_FONT (F_...) and UI_ICON (I_...), made by make_ui.py

// ---------------------------------------------------------------------------------------------------- colours
typedef enum
{
  C_BG,        // page
  C_PANEL,     // button, card
  C_PANEL2,    // pressed button, empty part of a bar, special keys
  C_EDGE,      // border of buttons and cards
  C_TEXT,      // main text
  C_DIM,       // second text
  C_SUN,       // the one main button of a page
  C_SUNEDGE,
  C_INK,       // text on C_SUN and on C_ICE
  C_HOT,       // hot parts, heating
  C_ICE,       // cool, safe, done
  C_RED,       // stop, fault
  C_WHITE,     // text on C_RED
  C_LILAC,     // second line of a chart (bed)
  C_SHADOW,    // print bed under a picture, input field
  C_GHOST,     // part of the model that is not printed yet
  C_FILAMENT,  // colour of the filament, see uiSetFilament()
  C_COUNT
} UI_COLOR;

#define UI_RGB(r, g, b) (0x10000u | ((r) * 31u + 127) / 255 << 11 | ((g) * 63u + 127) / 255 << 5 | ((b) * 31u + 127) / 255)  // a fixed colour, only for data (bed map)
#define UI_MIX(a, b, t) uiMix(a, b, t)                                                    // t: 0 = a, 32 = b
typedef uint32_t UI_COL;                                                                  // a UI_COLOR or UI_RGB()

void   uiSetTheme(bool light);         // the next paint uses it, the caller redraws with uiDirtyAll()
void   uiSetFilament(UI_COL color);
UI_COL uiMix(UI_COL a, UI_COL b, uint8_t t);

// ---------------------------------------------------------------------------------------------------- pages
#define UI_NONE 0  // no button. Own numbers start at 1

typedef enum
{
  UI_TAP,      // the finger went up on the button
  UI_REPEATED  // still held, every 120 ms after 500 ms. Only for buttons with UI_REPEAT
} UI_EVENT;

typedef struct
{
  void (* paint)(void);
  void (* tap)(uint8_t id, UI_EVENT event);  // may open and close menus, send G-code etc.
  void (* tick)(void);                       // in every round of the main loop. Compares values, calls uiDirty(). May be NULL
} UI_PAGE;

void uiRun(const UI_PAGE * page);    // body of a BTT menu function: returns when another menu is on top of infoMenu
bool uiMayWait(void);                // false inside of tick(), of the main loop and of end(): nothing may wait for an answer there
void uiBehind(bool begin);           // true before, false after a call that must not wait
void uiDirty(int16_t x, int16_t y, int16_t w, int16_t h);
void uiDirtyId(uint8_t id);          // the rectangle of a button
void uiDirtyAll(void);
void uiPaintOnce(void (* paint)(void), int16_t y, int16_t h);  // draws a part of the display outside of a page: start, calibration, Stop
void uiRound(const UI_PAGE * page);  // one round of drawing and touch for a page without a menu, in somebody's own waiting loop (Stop). NULL: it is over
void uiFlush(void);                  // paints what is dirty now. uiRun() does it, only long work outside of a page needs it
void uiNotice(UI_ICON icon, UI_COL color, const char * text);  // for 4 s over the header, on every page

// repaints a part of the page when a number changes. For tick(): UI_WATCH(heatGetCurrentTemp(BED), 218, 160, 258, 34);
#define UI_WATCH(value, x, y, w, h) do{ static int32_t seen_ = INT32_MIN; int32_t now_ = (int32_t)(value); \
                                        if (now_ != seen_) { seen_ = now_; uiDirty(x, y, w, h); } }while(0)

// ---------------------------------------------------------------------------------------------------- drawing, only in paint()
void uiFill(int16_t x, int16_t y, int16_t w, int16_t h, UI_COL color);
void uiBox(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t radius, UI_COL fill, UI_COL edge);  // radius 0, 6, 8, 12, 14, border 2
void uiDisc(int16_t cx, int16_t cy, uint8_t r, UI_COL color);                  // centre between the pixels cx-1 and cx
void uiRing(int16_t cx, int16_t cy, uint8_t r, uint8_t thick, UI_COL color);
void uiBar(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t permille, UI_COL color);  // h 12 or 16 (round ends) or any (square)
void uiCurve(int16_t x, const int16_t * y16, uint16_t n, uint8_t step, uint8_t thick, UI_COL color);  // y in 1/16 pixel, a point every step pixels
void uiBits(int16_t x, int16_t y, uint8_t n, uint8_t scale, const uint8_t * rows, UI_COL color);      // QR code, n x n, bit 7 first, rows of (n+7)/8 bytes
void uiIcon(int16_t x, int16_t y, UI_ICON icon, UI_COL color);
void uiIconRows(int16_t x, int16_t y, UI_ICON icon, int16_t w, int16_t h, int16_t from, int16_t to, UI_COL color);  // for ui_art.c

// pictures of more than one colour, see UI_ART in ui_assets.h and assets/README.md. x, y: the left upper corner. No box behind them
void uiArt(int16_t x, int16_t y, UI_ART art);
void uiArtPart(int16_t x, int16_t y, UI_ART art, uint16_t done, UI_COL filament);  // done as in uiPic(): rows below it in colour, the others pale. filament: C_FILAMENT or the colour of a kind
int16_t uiArtLine(UI_ART art, int16_t y, uint16_t done);                           // y of the border between the two parts
void uiArtSize(UI_ART art, int16_t * w, int16_t * h);
void uiArtMeasuring(int16_t x, int16_t y, uint16_t done, uint16_t all);            // 206 x 170: the sensor taps the bed, done of all points. all 4: the corners, as SCREWS goes

typedef enum { UI_LEFT, UI_CENTER, UI_RIGHT, UI_TABULAR = 4 } UI_ALIGN;  // | UI_TABULAR: all digits equally wide, for changing numbers

int16_t uiTextWidth(UI_FONT font, const char * text);
// one line inside x .. x+w. Too long: ends with "...". w 0: as long as it is. Give w where you can: texts
// beside the changed area then cost nothing. For the x after a text use uiTextWidth()
void uiText(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT font, UI_COL color, const char * text);
void uiTextF(int16_t x, int16_t base, int16_t w, UI_ALIGN align, UI_FONT font, UI_COL color, const char * format, ...);
// breaks at spaces and \n. base: first line, step: distance of the lines. Returns the number of lines (also when nothing is drawn)
uint8_t uiTextBox(int16_t x, int16_t base, int16_t w, uint8_t step, uint8_t maxLines, UI_ALIGN align, UI_FONT font, UI_COL color, const char * text);

// ---------------------------------------------------------------------------------------------------- buttons
typedef enum
{
  UI_PANEL, UI_PANEL2, UI_SUN, UI_REDBUTTON, UI_PICK, UI_PLAIN,  // UI_PICK: the chosen one of several. UI_PLAIN: no box
  UI_STYLE = 0x0F,
  UI_COLUMN = 0x10,  // icon above the text
  UI_OFF = 0x20,     // pale, cannot be pressed
  UI_REPEAT = 0x40,  // repeats while it is held
  UI_KEY = 0x80      // small corners, for the keyboard
} UI_KIND;

void uiButton(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_KIND kind, UI_ICON icon, UI_FONT font, const char * label);
void uiCard(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h, UI_KIND kind);  // empty button, the page draws the content
UI_COL uiCardColor(uint8_t id, UI_KIND kind);  // its fill now (pressed or not), for uiMix()
void uiTouch(uint8_t id, int16_t x, int16_t y, int16_t w, int16_t h);  // touch area without a picture
bool uiPressed(uint8_t id);
extern int16_t uiTouchX, uiTouchY;  // where the finger went down. For tap() of an area with many places, like the bed map
void uiHead(uint8_t backId, const char * title, bool status);  // back button (UI_NONE: none), title, Wi-Fi and clock, or Undo and Save
void uiHeadTitle(uint8_t backId, const char * title, int16_t right);  // only back button and title, as far as right. The page draws the rest

// what the header shows comes from the page code (ui_kit.c). The engine repaints the header when it changes
enum { UI_ID_HEAD = 250, UI_ID_UNDO = UI_ID_HEAD, UI_ID_SAVE, UI_ID_WIFI };  // buttons of the header. Pages use 1 to 249
enum { UI_WIFI_NONE, UI_WIFI_GOOD, UI_WIFI_LOST };
enum { UI_SAVE_NONE, UI_SAVE_SHOWN, UI_SAVE_PALE };
typedef struct { int16_t clock; uint8_t wifi, save; } UI_HEADSTATE;  // clock: minutes of the day, -1 unknown
UI_HEADSTATE uiHeadState(void);
void uiHeadTap(uint8_t id);
void uiPageCheck(void);  // ui_pages.c, after each tick(): closes the pages of a print when nothing prints any more

// ---------------------------------------------------------------------------------------------------- pictures of prints
// 15 colours with transparency, 4 bits per pixel, no empty border, in the free part of the flash chip, see ui_store.h.
// So the height of the picture is the height of the model
bool uiPicSize(uint8_t slot, int16_t * w, int16_t * h);  // false: empty slot, draw something neutral
// done: rows below this part (per mille of the height) are in colour, the others pale. 1000: all in colour.
// Its soft edge is mixed with what was drawn below it
void uiPic(uint8_t slot, int16_t x, int16_t y, uint16_t done);
int16_t uiPicLine(uint8_t slot, int16_t y, uint16_t done);  // y of the border between the two parts

// ---------------------------------------------------------------------------------------------------- for measuring
typedef struct { uint32_t reads, bytes, pixels, windows, blend, paints; } UI_STATS;
extern UI_STATS uiStats;
