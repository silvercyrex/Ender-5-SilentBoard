#ifndef _TURN_OFF_H_
#define _TURN_OFF_H_

// Decides when the printer may be switched off. No screen code in here

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define TURN_OFF_TEMP       50                // the nozzle must be colder than this
#define TURN_OFF_BLIND_MS   (15 * 60000UL)    // waiting time if the temperature is not known
#define TURN_OFF_BLIND_FROM 20000             // the temperature may be missing this long before that time counts
#define TURN_OFF_REPEAT_MS  5000              // time between two "heaters off" commands if something heats again
#define TURN_OFF_PI_MS      30000             // the Pi needs this long to shut down
#define TURN_OFF_CHECK_MS   8000              // look this long for a print that the screen does not know

typedef enum
{
  TURN_OFF_NONE = 0,
  TURN_OFF_REFUSED,  // a print is running
  TURN_OFF_CHECKING, // the heaters are on. Does the printer work for somebody else?
  TURN_OFF_COOLING,
  TURN_OFF_BLIND,    // cooling, but the printer does not tell its temperature
  TURN_OFF_ASKING,   // POWEROFF was sent
  TURN_OFF_WAITING,  // the Pi is shutting down
  TURN_OFF_DONE,
} TURN_OFF_STATE;

typedef struct
{
  uint32_t now;        // milliseconds
  bool printing;       // any print, from any source, also a paused one
  bool tempKnown;      // the temperature is fresh
  int16_t nozzle;      // nozzle temperature
  bool heating;        // the nozzle or the bed has a target
  bool working;        // the printer moves or is busy
  bool fault;          // the red page of a fault is open: no waiting for a cool nozzle, only for the Pi
} TURN_OFF_INPUT;

// "heatersOff" is called when the heaters must go off
TURN_OFF_STATE turnOffStart(const TURN_OFF_INPUT * in, void (* heatersOff)(void));
TURN_OFF_STATE turnOffStep(const TURN_OFF_INPUT * in);
uint16_t turnOffSecondsLeft(uint32_t now);  // for TURN_OFF_BLIND and TURN_OFF_WAITING
void turnOffCancel(void);

// in UI/PageOff.c
void turnOffLoop(void);  // called in wifiPortLoop()

#ifdef __cplusplus
}
#endif

#endif
