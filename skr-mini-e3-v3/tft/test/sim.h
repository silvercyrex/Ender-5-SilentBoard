// The screen firmware on a PC: real BTT and Wi-Fi sources, simulated display, touch, Marlin and Raspberry Pi
#pragma once
#include <stdbool.h>
#include <stdint.h>

// control
void simStart(void (* test)(void));            // runs the test beside the firmware
void simRun(uint32_t ms);                      // let the firmware run
void simTouch(int x, int y);                   // tap
void simPress(int x, int y, int ms, int pause);
void simKey(int icon);                         // tap one of the 8 icons (0 to 7)
bool simSavePicture(const char * name);        // out/<name>.ppm
uint16_t simPixel(int x, int y);
extern bool simInTest;
extern int simLight;                           // brightness of the display, in percent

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
  uint32_t shakeStart, shakeEnd;  // M495, after its homing
  bool turned;          // M495 has set the direction pins behind Marlin's back, nothing has set them again since then
  bool shaken;          // no homing since M495
  bool last[2];         // the way X and Y went last, as Marlin knows it. Only a move with another pair writes the pins
  bool justAborted;     // M496 came just now, the next move can get lost
  int tests;            // number of M495
  int aborted;          // number of tests that M496 ended
} SIM_MARLIN;
extern SIM_MARLIN marlin;
void marlinReset(void);
bool marlinShakes(void);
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
extern bool octoPaused;
extern int octoCheck;                          // quick vibration check of its plugin: 0 none, 1 and 2 axis X and Y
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

// its answers about the vibration test
typedef struct
{
  bool old;                 // a program without this question
  const char * none;        // code for NONE
  const char * refuse;      // code for FAILED right after START
  const char * end;         // code for FAILED at the end
  bool lazy;                // tells the old state once more after START
  bool notSimple;           // DONE comes with NOQUICK
  int x, y;                 // saved values
  int starts, stops;        // number of commands that came
} SIM_SHAPE;
extern SIM_SHAPE shape;
extern int piDeaf;                             // so many lines to the Pi get lost
extern bool piCut;                             // the wires to the Pi are cut. The Pi itself goes on
void piRestart(void);                          // the Pi starts again and forgets the test
const char * piShapeState(void);
extern int piNoise;                            // damages so many lines from the Pi
void piSend(const char * body);                // adds "@W " and the checksum
void piRaw(const char * bytes, int len);
void portRaw(int port, const char * bytes, int len);
const char * portLog(int port);                // everything the screen sent on this port
void portLogClear(int port);
