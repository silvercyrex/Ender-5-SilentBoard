// What the tests use to look at the pages and to press on them. A page is never pressed by its position:
//   tapText("Stop"), tapRow("Top speed X"), shows("Plant pot"), simPicture("name")
#pragma once
#include "includes.h"
#include "sim.h"
#include <ctype.h>
#include <math.h>
#undef printf
#include "Maintainer.h"
#include "PrintGuard.h"
#include "TurnOff.h"
#include "Vibration.h"
#include "WiFiLink.h"
#include "PiLink.h"
#include "Pictures.h"
#include "ui.h"
#include "ui_glue.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "ui_store.h"

extern int fails;
#define CHECK(x) do { if (!(x)) { fails++; printf("FAIL %s:%d: %s\n", __FILE_NAME__, __LINE__, #x); } } while (0)
#define SEC(x) ((x) * 1000)
#define NORMAL_MOTOR_SEC 120  // same as DEFAULT_STEPPER_TIMEOUT_SEC in Marlin

typedef struct { const char * name; void (* fn)(void); } TEST;
extern const TEST tests[];                // each test file has one list, the last line is {0}

// ---- the page that is open
typedef struct { int16_t x, y, w, h; uint8_t id; bool pale, yellow, button, picture; char text[120]; } SEEN;
int  seenAll(const SEEN ** list);         // every text and button that the page draws now
const char * seenCut(void);               // paints everything again. A text that did not fit into its place, or ""
bool shows(const char * part);            // a text with this part in it is on the page
void tapText(const char * text);          // taps the button with this text. It must be there and not pale
void tapRow(const char * name);           // the same in a list, looks on the next pages of the list too
void tapId(uint8_t id);                   // for buttons with an icon only
bool canTap(const char * text);           // there and not pale
void tapBack(void);                       // the arrow at the top left
void touchFast(int x, int y);
void pressCrosses(void);                  // the touch calibration: three crosses and one more
void typeText(const char * text);          // on the keyboard, with the keys for the other letters and signs
void simPicture(const char * name);       // out/<name>.png
void putPicture(const char * file, uint32_t key, char size);  // "pot-L.pic" of assets/models into the flash chip, as if it came from the Pi
const char * pageName(uint8_t page);
const char * pagePack(uint8_t page);      // "P1"
void goHome(void);                        // closes everything
bool pageOpen(uint8_t page);              // it is on top, or only a question or the keyboard that belongs to it (OFF, PASS)
void openPage(uint8_t page);              // opens it, says "Continue" to the question for the helper
void direct(void (* fn)(void));           // calls a function of the firmware from its main loop, like a page does in tap()

void layoutIs(const char * page, const char * state);  // compares the open page with its drawing in design/layouts.py: "HEIGHT", "3 paper". "" for no state

// ---- questions and messages
bool boxOpen(void);
void boxYes(void);                        // the left button: do it
void boxNo(void);                         // the right, yellow one: do not
void boxOk(void);                         // the only one

extern bool wrongPlaceExpected;           // a question from tick(), end() or parseAck() stops the test, unless this is set
extern int wrongPlaces;

// ---- pages
bool ready(uint8_t page);                 // can this page be opened now? It is looked at for a moment. false: no, and the test has failed

// ---- daily work, with the buttons of the pages
void boot(void);
extern const char * printFile;            // for startOwnPrint(), "U:test.gcode"
FILE * newFile(const char * name);        // on the stick, only for this test. startOwnPrint() takes it. Close it yourself
void writeFile(const char * name, int lines, int m0At);  // a file of its own for one test: warm-up, then lines with an M0 before line "m0At"
void startOwnPrint(void);
void startRemotePrint(void);              // from OctoPrint
bool printPage(void);                     // a page of the running print is open
void pressStop(void);                     // Stop and Yes
void pressPause(void);                    // Pause or Go on
void toPrint(void);                       // waits until the warm-up is over and says "Good" to the first layer
void runUntil(const char * command);      // until Marlin has got it
const char * uiNoticeText(void);
bool notice(const char * part);           // the notice on the screen holds these words
#define NOTICE(t) do { if (!notice(t)) { fails++; printf("FAIL %s:%d: notice is \"%s\", not \"%s\"\n", __FILE_NAME__, __LINE__, uiNoticeText(), t); } } while (0)
