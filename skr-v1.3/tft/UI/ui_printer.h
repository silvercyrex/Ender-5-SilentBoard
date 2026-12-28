// Everything between the pages and the printer.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

// ---- table of settings
typedef struct { const char * name, * code; int16_t min, max, step, def; uint8_t unit, scale, flags, page; } UI_ROW;  // 20 bytes
enum { F_CONFIRM = 1, F_NOPRINT = 2, F_GROUP = 4, F_EXPERT = 8, F_LOCKED = 16, F_ZERO = 32, F_NEWPAGE = 64 };
#define UI_ROW_COUNT 123
#define UI_UNKNOWN INT32_MIN
extern const UI_ROW uiRows[UI_ROW_COUNT];
extern int32_t uiValue[UI_ROW_COUNT];             // shown value x 10^decimals, UI_UNKNOWN: not in this printer or not read yet
extern bool uiUnsaved, uiMapChanged;
uint8_t uiRow(const char * code);                 // "M92 E" -> its row
void uiCommand(char * out, uint8_t row, int32_t value);  // the command for a value, for the steps of a job. 64 bytes, no line end
const char * uiUnit(uint8_t row);                 // "mm/s". "T": on or off. "dark/light": the words of a choice
bool uiAllowed(uint8_t row, int32_t value);       // the only gate for editor, pad and copy
int32_t uiStepped(uint8_t row, int32_t value, int32_t by);
void uiPrinterLine(const char * line);            // first line of parseAck()
bool uiLineIsOurs(void);                          // AckHandler: this line answers a question of ours, no message for it
void uiPartSent(const char * gcode);              // CmdHandler: every M486 that goes out

typedef enum { UI_READ_NONE, UI_READ_WAITS, UI_READ_RUNS, UI_READ_DONE, UI_READ_SILENT } UI_READ;  // WAITS: the printer is busy with a long command
void uiRead(uint8_t page);                        // asks for the rows of a page. A second call while one runs does nothing
void uiReadEnd(void);                             // the page closes: the answer is dropped, nothing more is asked
UI_READ uiReadState(void);
typedef enum { UI_SENT, UI_FULL, UI_REFUSED } UI_RESULT;  // FULL: no place in the queue, notice "The printer is busy. Try again."
UI_RESULT uiSend(const char * gcode);             // one line into the queue of BTT (storeCmd), says when it is full. The pages use only this one
UI_RESULT uiSet(uint8_t row, int32_t value);     // REFUSED: outside of the limits, not now, or its value was not read yet
void uiListen(bool (* line)(const char * text));  // one page at a time gets all lines, for M119, M122, M20. NULL, or line() gives false: end

// ---- heat
bool uiTarget(uint8_t heater, int16_t degrees);   // the only way to a target. false: above 240 / 115
typedef enum { UI_WARM_OFF, UI_WARM_WAITS, UI_WARM_READY, UI_WARM_FAILED, UI_WARM_STOPPED } UI_WARM;
void uiWarm(int16_t nozzle, int16_t bed);         // -1: leave it. Returns at once, the state is asked in tick()
UI_WARM uiWarmState(void);
void uiWarmEnd(bool off);                         // off: the heaters that uiWarm() switched on go off
bool uiSafeToTouch(void);                         // fresh report, nozzle below 50, bed below 40
int16_t uiHeatLog(uint8_t heater, uint8_t ago);   // 112 values, one every 2 s, 0 is the newest. -1: none
bool uiPausedTargets(int16_t * nozzle, int16_t * bed);  // of the print that is paused

// ---- moves and filament
bool uiHomed(void);
bool uiMove(char axis, int32_t hundredths, uint16_t feed);  // one block G91, G1, G90. false: no 3 free places, or not allowed
bool uiPushBegin(void);                           // asks the printer for its E. Until the answer is there uiPush() gives false: try again
bool uiPush(int8_t mm, uint16_t feed);            // the only way to push filament, one block G92 E0, G1 E, G92 E<old>. false: colder than allowed, or no 3 free places
void uiPushEnd(void);                             // forgets the old E. Nothing to send: uiPush() puts E back after every part
bool uiCommandMayBreak(const char * running);     // true only for G0 and G1: M410 is allowed. While anything homes or probes it is a halt

// ---- one job at a time, 4.11
enum { UI_END_DONE, UI_END_STOPPED, UI_END_FAILED, UI_END_FOREIGN, UI_END_HALTED };  // FOREIGN and HALTED: send nothing, only set the screen back
typedef enum { UI_STOP_NEXT, UI_STOP_MOVE, UI_STOP_M108, UI_STOP_M496, UI_STOP_NEVER } UI_STOPHOW;
typedef struct
{
  const char * title, * text;
  const char * (* next)(uint8_t step);            // one command, NULL: finished. May look at values that were read before
  bool (* line)(const char * text);               // every answer. false: it went wrong
  bool (* more)(void);                            // NULL, or true while a command goes on behind its "ok" (M495)
  void (* end)(uint8_t how);                      // always called, once
  uint16_t (* permille)(void);                    // NULL: only a moving time
  UI_STOPHOW stop;
  void (* progress)(char * text, uint8_t size);   // NULL, or "12 of 100, about 10 min" over the bar
  void (* draw)(void);                            // NULL, or a drawing of 206 x 170 at 16, 56. The text stands beside it then, and there is no bar
} UI_JOB;
// title NULL: no page of its own, the wizard that starts it shows the text and has Stop itself (uiJobStop()).
// What Stop sends is found out from the command that runs, 4.11. "stop" only says what is not possible: UI_STOP_NEXT sends nothing,
// UI_STOP_NEVER has no Stop at all. line() gets a line "Error:" too, true then means: I know it, go on. NULL or false: the job has failed.
// After M495 end() has to call printGuardFreeHead(), except for FOREIGN and HALTED
void uiJobFail(void);                             // from next(): what the job needs is not there. Say why with uiTell(). It ends with UI_END_FAILED
void uiJobStop(void);                             // what Stop does. end(UI_END_STOPPED) comes when the command that runs has ended
bool uiJobStopping(void);
const char * uiJobStopText(void);                 // "It finds its start first. Then it stops."
bool uiJobStart(const UI_JOB * job);              // false: something prints or another job runs
bool uiJobRuns(void);
const char * uiJobCommand(void);                  // the one that runs now, "" if none
bool uiPrinterInUse(void);                        // own print, job or wizard: what WiFiPort tells the Pi as BUSY. false while a print of OctoPrint runs or is paused, or the Pi would cut it off

// ---- save, map, parts, faults
typedef enum { UI_SAVE_IDLE, UI_SAVE_RUNS, UI_SAVE_GOOD, UI_SAVE_BAD } UI_SAVE;
void uiSave(void);
void uiUndo(void);
UI_SAVE uiSaveState(void);
#define UI_NOPOINT INT16_MIN
void uiMeshRead(void);                            // G29 T1
const int16_t (* uiMesh(void))[10];               // [column][row], 0.001 mm. NULL: not read yet. All UI_NOPOINT: there is no map (Marlin has only zeros)
bool uiMeshMeasured(uint8_t i, uint8_t j);        // false: worked out from its neighbours
void uiMeshNote(int8_t slot);                     // between G29 P1 and G29 P3, after uiMeshRead(): remembers which points are empty now
int8_t uiMeshSlot(void);                          // -1: none

// ---- settings on the stick, factory values, zero place: 6.9 and 3.6
typedef enum { UI_COPY_IDLE, UI_COPY_RUNS, UI_COPY_GOOD, UI_COPY_NOSTICK, UI_COPY_NOFILE, UI_COPY_BAD } UI_COPY;
void uiCopyWrite(void);                           // values of the printer -> printer-settings.gcode on the stick
void uiCopyRead(void);                            // reads the file. Nothing is sent. After it: what would happen
UI_COPY uiCopyState(void);                        // of both
typedef enum { UI_COPY_SAME, UI_COPY_SEND, UI_COPY_OUTSIDE, UI_COPY_MOTOR } UI_COPYROW;  // outside: not possible, left out. motor: of another board, left out
UI_COPYROW uiCopyRow(uint8_t row);
uint8_t uiCopyCount(UI_COPYROW what);
const char * uiCopyFrom(void);                    // "SKR Mini E3 V3.0" of the first line, "" if it has none
bool uiCopyLoad(void);                            // sends the rows of UI_COPY_SEND, one after the other, as a job. It counts as unsaved
void uiCopyForget(void);                          // the page closes
bool uiFactory(void);                             // M502 as a job, nozzle height and map are kept. Ask before it
bool uiZeroHere(void);                            // M428 as a job, checked and taken back if it is too far. Ask before it

// ---- parts of the print
uint8_t uiPartCount(void);                        // names of M486, at most 32
const char * uiPartName(uint8_t part);
bool uiPartLeftOut(uint8_t part);
int8_t uiPartNow(void);                           // -1: none, or not known (a print of OctoPrint)
void uiShowProblem(uint8_t code, const char * text);  // 1 to 9, see 5.10. text: the printer's own words, or ""
bool uiHalted(void);                              // N7: the printer has stopped. Nothing goes to it any more, the queue is thrown away
void uiHaltEnd(void);                             // the printer has started again: from now on commands go out
void uiPrintLost(const char * why);               // an own print cannot go on. Sends nothing, says it with a message
void uiPrinterAgain(void);                        // the printer has started again: ends an own print
extern bool uiHaltAsks;                           // M999 was sent: the first "ok" ends the halt. After a full halt none comes
