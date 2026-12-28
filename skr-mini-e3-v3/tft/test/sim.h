// The screen firmware on a PC: real BTT and Wi-Fi sources, simulated display, touch, Marlin and Raspberry Pi
#pragma once
#include <stdbool.h>
#include <stdint.h>

// control
void simStart(void (* test)(void));            // runs the test beside the firmware
void simRun(uint32_t ms);                      // let the firmware run
void simTouch(int x, int y);                   // tap
void simKey(int icon);                         // tap one of the 8 icons (0 to 7)
bool simSavePicture(const char * name);        // out/<name>.ppm
uint16_t simPixel(int x, int y);
extern bool simInTest;

// simulated Marlin
typedef struct
{
  bool alive, homed;
  float nozzle, bed, nozzleTarget, bedTarget;
  float pos[4];
  bool relative, relativeE;
  int motorTimeout;     // from M84 S
  int fan;
  bool motorsOff;       // M84 with axis names
  float maxPush;        // longest single filament move
  float lowZ;           // lowest Z of any move
  bool blockedByOwnWait;
  bool killed;
} SIM_MARLIN;
extern SIM_MARLIN marlin;
void marlinReset(void);
void marlinFromHost(const char * line);        // a command from OctoPrint over USB
const char * marlinLog(void);                  // every command from the screen: "<ms> <nozzle> <command>"
void marlinLogClear(void);
bool marlinSaw(const char * command);
int marlinCount(const char * text);
int marlinHostBacklog(void);

// simulated OctoPrint with its touch screen plugin
extern bool octoAlive, octoPrinting;
extern int octoFeed;                           // speed of its moves, mm/min
extern bool octoOnline;                        // connected to the printer
void octoStart(const char * const * lines, int count);  // a real print start: message, start script, then these lines
const char * usbLog(void);                     // what Marlin sent to the Pi over USB
void usbLogClear(void);

// simulated Wi-Fi service on the Pi
typedef struct
{
  bool alive;
  const char * state;       // answer to STATUS
  const char * joinResult;  // final answer to JOIN
  uint32_t joinTime;
  int apCount;
  bool printing;            // answers POWEROFF with BUSY
} SIM_PI;
extern SIM_PI pi;
extern bool piNoise;                           // damages the next line from the Pi
void piSend(const char * body);                // adds "@W " and the checksum
void piRaw(const char * bytes, int len);
void portRaw(int port, const char * bytes, int len);
const char * portLog(int port);                // everything the screen sent on this port
void portLogClear(int port);
