// The screen firmware on a PC: real BTT and Wi-Fi sources, simulated display, touch, Marlin and Raspberry Pi
#pragma once
#include <stdbool.h>
#include <stdint.h>

// control
void simStart(void (* test)(void));            // runs the test beside the firmware
void simRun(uint32_t ms);                      // let the firmware run
void simTouch(int x, int y);                   // tap
void simPress(int x, int y, int ms, int pause);
void touchDown(int x, int y);                  // the finger stays until touchUp()
void touchUp(void);
bool simSavePicture(const char * name);        // out/<name>.ppm
uint16_t simPixel(int x, int y);
extern bool simInTest;
extern bool simAssets;                         // set before simStart(). false: a new screen, the flash chip is empty
extern bool simCard, simStick;                 // SD card and USB stick are in
extern const char * simStickDir;               // folder of the PC that is the stick, "files"
extern bool simStickBad;                       // it cannot be read
extern bool simFlashFull;                      // true: the power is off, nothing more is written into the chip
extern int simFlashPages;                      // after so many pages the power goes off, -1: never
extern uint8_t * simFlash;                     // the flash chip
extern char simRenamed[200];                   // the last f_rename()
extern int simWriteFull;                       // the stick takes so many bytes more, -1: no end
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
  int board;            // 0: SKR Mini E3 V3.0, 1: SKR V1.3. At the start the one of this folder, see run.py. Set it before boot()
  bool old;             // an older firmware: no M210, M710, M495 and M496, answers in another order, another word for the sensor. Set it before boot()
  bool eepromBad;       // M500 and M501 answer with their errors
  bool badPoint;        // point 1, 1 of the bed cannot be measured
  int badPoints;        // the first ones of the third row cannot be measured
  float probeSpread;    // of M48, 0: 0.0008
  bool deafM108;        // an old Marlin: a stop does not end the measuring of the bed
  bool deafM410;        // a stop does not work
  bool stubborn;        // takes no new values
  bool mute;            // its reports do not arrive, only "ok"
  bool deaf;            // reads nothing for now, everything waits
  int saves, probed;    // number of M500, G29 P1
  int tapTime;          // seconds for each point of the bed map, and no other line meanwhile, no "busy" and no temperatures. 0: 1 s
  int part;             // M486 S
  uint32_t partsOut;    // M486 P
  int afterKill;        // lines that came after the halt
  float baby;           // M290 since the last G28
  float corner[4];      // height of the bed for G30: front left, front right, back right, back left
  bool pressed[3];      // switches of M119: X, Y, sensor
  int debug;            // M111 S
  int chipsDead;        // M122, one bit for each of X, Y, Z, E
  bool noCard;          // nothing is in the slot on its board
  int restarts;         // number of M997
} SIM_MARLIN;
extern SIM_MARLIN marlin;
void marlinReset(void);
const char * marlinName(int board);            // MACHINE_TYPE of M115
void marlinRestart(void);                      // the reset button: what was not saved is gone
double marlinValue(const char * code, char letter);   // "M203", 'X': as Marlin has it now. Calm: "M593X", 'F'
double marlinStored(const char * code, char letter);  // in its EEPROM
void marlinSetValue(const char * code, char letter, double v);
int marlinChopper(int axis, int which);        // X Y Z E, O P S
#define SIM_SLOTS 4
extern float simMesh[10][10], simSlots[SIM_SLOTS][10][10];
extern int simSlot;
extern bool simEdges;                          // M211 S
bool marlinShakes(void);
void marlinFromHost(const char * line);        // a command from OctoPrint over USB
const char * marlinLog(void);                  // every command from the screen: "<ms> <nozzle> <command>"
void marlinLogClear(void);
bool marlinSaw(const char * command);
int marlinCount(const char * text);
int marlinHostBacklog(void);

// The wire between screen and printer. Marlin looks at the numbers and sums as its queue.cpp does it
typedef enum { LOSE_LINE, LOSE_OK, HURT_LINE, HURT_NUMBER, LOSE_END } SIM_LOSS;  // the line, its "ok", one byte is another one, its "N" is missing, its line end is missing
typedef struct
{
  const char * lose;        // the next line of the screen with this text in it ("G28"), NULL: none
  SIM_LOSS how;
  int skip, times;          // after so many of these lines, and so often
  const char * loseAnswer;  // the next line of the printer with this text gets lost
  const char * instead;     // ... and this one comes in its place: damaged digits
  int noise;                // so many of 1000 lines are damaged, in both directions. Messages (//action) and commands without a number are not
  bool whole;               // ... they are lost
  bool cut, cutBack;        // the wire to the printer, the wire back
  bool okWaits;             // the loss of an "ok" was ordered
  int done, asked, twice;   // lines lost or damaged, "Resend" of Marlin, lines that Marlin had already
} SIM_WIRE;
extern SIM_WIRE wire;
void wireLose(const char * line, SIM_LOSS how);
void wireCount(uint32_t last);                 // Marlin has had this number last: the screen alone has started again

// simulated OctoPrint with its touch screen plugin
extern bool octoAlive, octoPrinting;
extern int octoFeed;                           // speed of its moves, mm/min
extern bool octoOnline;                        // connected to the printer
extern bool octoPaused;
extern int octoCheck;                          // quick vibration check of its plugin: 0 none, 1 and 2 axis X and Y
void octoDies(void);                            // its program has crashed: the print is gone, also when it runs again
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
void piLater(uint32_t ms, const char * body);  // the same after some time

// its files and pictures, sim_files.c. on: false is a Pi with an old program
typedef struct { uint32_t id; int minutes; const char * material, * name, * picture; } SIM_FILE;  // picture: "pot", see assets/models. NULL: the file has none
typedef struct
{
  bool on, wifi;
  const char * state;       // word of LIVE. NULL: what OctoPrint does
  int clock, weekday;       // minutes of the day at the start of the test, -1: it does not know the time
  int rev, count; SIM_FILE file[20];  // rev -1: the list is not known yet. Change it when you change the files
  uint32_t job; int percent, minutes;
  const char * startWord, * deleteWord;  // NULL: it does it, if it can
  int picWaits, badSums, lostParts, lostAnswers;  // so many times
  const char * curve[2];    // 80 digits, NULL: none
  int lives, lists, pics, gets, starts, deletes;  // questions that came
} SIM_DISK;
extern SIM_DISK disk;
void simDiskLine(const char * line);
void piRaw(const char * bytes, int len);
void portRaw(int port, const char * bytes, int len);
const char * portLog(int port);                // everything the screen sent on this port
void portLogClear(int port);
