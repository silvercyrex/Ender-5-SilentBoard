#ifndef _VIBRATION_H_
#define _VIBRATION_H_

// The vibration test (full calibration of the input shaping). The Pi does the work, see docs/PROTOCOL.md.
// This decides what the page shows. No screen code in here

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "WiFiLink.h"

#define VIBRATION_SILENT_MS  (2 * 60000UL)  // the Pi may be silent this long during a test. One axis shakes for 90 seconds at most
#define VIBRATION_DOUBT_MS   20000          // during the calculation OctoPrint may be too slow for one answer, this is no restart yet
#define VIBRATION_ANSWER_MS  4000           // after Stop, wait this long for the Pi. Then the screen stops the printer itself
#define VIBRATION_PATIENT_MS 90000          // the same if the Pi answers, but the test goes on. Homing takes some time
#define VIBRATION_FREE_MS    90000          // the printer may need this long for these commands, while it is homing

typedef enum
{
  VIBRATION_CLOSED = 0,
  VIBRATION_ASK,       // the page is open, nothing runs
  VIBRATION_STARTING,
  VIBRATION_RUNNING,
  VIBRATION_STOPPING,
  VIBRATION_ENDED,     // see vibrationEnd()
} VIBRATION_STATE;

typedef enum
{
  VIBRATION_END_DONE = 0,
  VIBRATION_END_STOPPED,
  VIBRATION_END_FAILED,       // see "code"
  VIBRATION_END_NOSTART,      // it did not begin
  VIBRATION_END_INTERRUPTED,  // the Pi has restarted
  VIBRATION_END_SILENT,       // the Pi does not answer any more
} VIBRATION_END;

typedef struct
{
  VIBRATION_END end;
  SHAPE_CODE code;
  uint16_t x, y;       // tenths of Hz
  bool late;           // it had begun to save, or was about to, and the Pi did not tell how it ended: the printer may have new values
} VIBRATION_RESULT;

typedef struct
{
  uint32_t now;        // milliseconds
  bool printing;       // any print, from any source
  bool queueEmpty;     // the printer has taken all commands of the screen
} VIBRATION_INPUT;

// "freePrinter" is called when the Pi may not do it: end the shaking, X and Y motors off
void vibrationOpen(void (* freePrinter)(void));
void vibrationClose(void);        // also ends a test
void vibrationStart(void);
void vibrationStop(void);
void vibrationAgain(void);
VIBRATION_STATE vibrationStep(const VIBRATION_INPUT * in);
VIBRATION_STATE vibrationState(void);
bool vibrationInDoubt(void);      // "true": the Pi does not tell how the running test goes
bool vibrationIsBusy(void);       // a test is running, nothing else may start
const VIBRATION_RESULT * vibrationEnd(void);

// in VibrationMenu.c
void vibrationAsk(void);          // open the page, if nothing prints
void menuVibration(void);
void vibrationLoop(void);         // called in loopBackEnd()

#ifdef __cplusplus
}
#endif

#endif
