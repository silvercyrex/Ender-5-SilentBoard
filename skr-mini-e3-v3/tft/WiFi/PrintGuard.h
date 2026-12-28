#ifndef _PRINT_GUARD_H_
#define _PRINT_GUARD_H_

// Safety additions around BTT's print handling

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define STOP_TIMEOUT_MS       10000            // Stop waits this long for the other side, then the screen stops on its own
#define STILL_TIMEOUT_MS      (5 * 60000UL)    // a print from the Pi that does not move for this long may be dead
#define STILL_MAX_GAP_MS      8000             // longest time between two position reports that still counts
#define PARK_WAIT_MS          (5 * 60000UL)    // the answer to M496 comes after the printer's present work. Later it is not about this stop
#define TEMP_FRESH_MS         15000            // a temperature older than this is unknown
#define WORKING_MS            3000             // the printer works if it moved or was busy in this time
#define REFUSE_WAIT_MS        3000             // time for the last commands from the Pi after a refused print
#define PAUSE_MOTOR_SEC       (4 * 3600)       // motors stay on this long during a pause

void printGuardLoop(void);          // called in loopBackEnd()
void printGuardTempSeen(void);      // called for every temperature report
void printGuardPositionSeen(void);  // called for every position report
void printGuardBusySeen(void);      // called for every "busy" message
bool printGuardTempIsFresh(void);
bool printGuardPrinterWorks(void);  // "true" if the printer moves or is busy, no matter who started it

// Stop
void printGuardStopBegin(void);
void printGuardStopEnd(void);
bool printGuardStops(void);         // "true" while a print is being stopped: no other question now
void printGuardForceStop(void);     // no answer in time: heaters off and park, without the other side
void printGuardStopAnswer(bool shaking);  // called for the printer's answer to M496. "true": it was shaking for a vibration check
void printGuardFreeHead(void);      // after M496: make moves by hand safe again, X and Y motors off
void printGuardCheckSeen(void);     // called when OctoPrint tells about a vibration check
void printGuardRemoteStarted(void); // a print from the Pi begins: what was asked about the one before is over
bool printGuardForeignEnd(void);    // "true": this cancel or end message is not about the running print, ignore it

// Where the running own print has sent the nozzle
void printGuardStarted(void);       // a print starts: nothing is known yet
void printGuardOwnGcode(uint16_t code);  // called for every G-code number the screen sends
void printGuardAxisSent(uint8_t axis);   // called for every axis value in a move or G92
bool printGuardPositionKnown(void); // "true" if the print has set X, Y and Z since the last homing, so the nozzle can go away and come back

// Pause and resume of the screen's own prints
void printGuardPaused(void);        // remember the temperatures and keep the motors on
void printGuardOwnTarget(uint8_t index, int16_t temp);  // called for every target temperature the screen sends
bool printGuardReheat(void);        // heat up again and wait. "true" if the nozzle will be hot enough to extrude
void printGuardPausedTargets(int16_t * nozzle, int16_t * bed);  // what it will heat to again
bool printGuardHolds(void);         // "true": send nothing from the file yet, no pause and no resume

// A print from the Pi was announced while the screen is printing: disconnect OctoPrint, then repair what it changed
void printGuardRefuseRemotePrint(void);

#ifdef __cplusplus
}
#endif

#endif
