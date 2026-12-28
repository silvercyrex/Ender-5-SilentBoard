// The words of the link for files, pictures and the running print: docs/PROTOCOL.md. No screen code here
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { PI_STARTING, PI_OFF, PI_KEY, PI_NOPRINTER, PI_HELD, PI_READY, PI_PRINTING, PI_PAUSED, PI_ENDING, PI_OLD, PI_SILENT } PI_STATE;
typedef enum { WIFI_NEVER, WIFI_GOOD, WIFI_LOST } PI_WIFI;                // for the mark in the header: none, plain, crossed
typedef struct { uint32_t id; uint16_t minutes; char material[7], name[31]; } PI_FILE;
typedef struct { PI_STATE state; PI_WIFI wifi; int16_t clock; uint8_t weekday; uint16_t rev; uint32_t job; uint8_t percent; int16_t minutes; } PI_LIVE;  // clock (minutes of the day), minutes: -1 unknown. weekday: 1 Monday to 7 Sunday, 0 unknown
extern PI_LIVE piLive;
void piWantFiles(uint16_t first, uint8_t count);   // answer in piFiles. count 0: nobody looks. Asks again by itself when the list has changed
extern PI_FILE piFiles[4];
extern int16_t piFilesTotal;                       // -1: not known yet
extern bool piFilesReady;                          // piFiles[] has what was wanted last
void piWantFile(uint32_t id);                      // for the running print, answer in piFiles[0]
// 'S' or 'L', id 0: stop. Calls picBegin(), picData() and picEnd() of Pictures.h. picData() gets every byte of the picture in the right order, also
// its head and its colours, part 0, 1, 2... of 60 bytes. false: not now, the same part comes again after 0.3 s (5 times). picEnd() comes once for
// each picture that was wanted and not stopped. good: every byte was given to picData(), and the sum over all of them is right. After a wrong sum
// everything comes once more, beginning with picBegin(). false also when the file has none, or the Pi does not answer
void piWantPicture(uint32_t id, char size);
bool piStart(uint32_t id);                         // false: the Pi does not answer now, or the last one is not done
bool piDelete(uint32_t id);
typedef enum { PI_WAIT, PI_DONE, PI_GONE, PI_BUSY, PI_NOPRINTERLINK, PI_NOOCTO, PI_FAIL, PI_NOANSWER } PI_RESULT;
PI_RESULT piResult(void);                          // of the last START or DELETE

// ---- the curves of the vibration test. 0: only the two numbers are shown, the program is 0.6 KB smaller (DESIGN.md 8.8, the first thing to go)
#define PI_CURVES 1
#define PI_CURVE_N 40                              // heights from 15 to 120 Hz
extern uint8_t piCurve[2][PI_CURVE_N];             // X, Y
extern bool piCurveReady[2];
void piWantCurves(void);                           // asks for both once

// ---- WiFiPort.c and WiFiLink.c
void piLinkStart(bool wasSetUp);                   // wasSetUp: this printer had Wi-Fi before, so a Pi that is missing is worth a mark
void piLinkTick(void);
bool piLinkWord(char ** field, uint8_t count);     // a good line from the Pi, field[0] is its word. false: not one of these
bool piLinkSearches(void);                         // keep looking for a Pi that does not answer
bool piLinkUnsure(void);                           // it did not answer the last question
