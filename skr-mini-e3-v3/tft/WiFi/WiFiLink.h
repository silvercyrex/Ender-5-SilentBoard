#ifndef _WIFI_LINK_H_
#define _WIFI_LINK_H_

// Talks to the Raspberry Pi about Wi-Fi and the vibration test (docs/PROTOCOL.md, "@W" version 1).
// No screen and no hardware code in here, so it can be tested on a PC.

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define WIFI_MAX_LINE_RX    98  // longest line from the Pi, with the newline
#define WIFI_MAX_LINE_TX   220  // longest line to the Pi, with the newline
#define WIFI_MAX_APS        20
#define WIFI_NAME_LEN       32
#define WIFI_PASSWORD_LEN   64
#define WIFI_IP_LEN         15
#define WIFI_HOST_LEN       80

#define WIFI_ANSWER_MS      2500  // the Pi answers within 2 s
#define WIFI_SCAN_MS       16000  // the Pi finishes within 15 s
#define WIFI_JOINING_MS     5000  // "STATE JOINING" comes at once
#define WIFI_JOIN_MS       45000
#define WIFI_FORGET_MS     10000
#define WIFI_RETRY_MS       5000  // time between two attempts to reach the Pi
#define WIFI_POLL_MS       10000  // time between two state checks while a Wi-Fi screen is open
#define WIFI_BUSY_MS       10000  // time between two BUSY messages
#define WIFI_STARTUP_MS (5 * 60000)  // the Pi may need this long to start after power-on
#define WIFI_POWEROFF_TRIES 3

#define SHAPE_POLL_MS       1000  // time between two questions while the page is open
#define SHAPE_START_MS     12000  // try this long to start. Later it would come as a surprise
#define SHAPE_BEGIN_MS      8000  // after a START the Pi may still tell the old state for this long
#define SHAPE_STOP_MS (3 * 60000)  // repeat STOP this long until the Pi says that it has ended

typedef enum
{
  WIFI_UNKNOWN = 0,  // not told yet
  WIFI_OFF,
  WIFI_IDLE,         // no network saved or not connected
  WIFI_JOINING,
  WIFI_CONNECTED,
  WIFI_BADPASS,
  WIFI_NOTFOUND,
  WIFI_NOADDR,
  WIFI_FAIL,
  WIFI_BUSY,
  WIFI_BYE,
} WIFI_STATE;

typedef enum
{
  WIFI_TASK_NONE = 0,
  WIFI_TASK_HELLO,
  WIFI_TASK_STATUS,
  WIFI_TASK_SCAN,
  WIFI_TASK_JOIN,
  WIFI_TASK_FORGET,
  WIFI_TASK_POWEROFF,
} WIFI_TASK;

typedef enum
{
  WIFI_CONTACT_STARTING = 0,  // no answer yet, but the printer was switched on only minutes ago
  WIFI_CONTACT_SILENT,        // no answer
  WIFI_CONTACT_OK,
} WIFI_CONTACT;

typedef enum
{
  WIFI_RESULT_NONE = 0,  // still running, or nothing was asked
  WIFI_RESULT_DONE,
  WIFI_RESULT_REFUSED,   // the Pi answered BUSY
  WIFI_RESULT_FAILED,    // for JOIN, see "state"
  WIFI_RESULT_SILENT,    // no answer in time
} WIFI_RESULT;

typedef struct
{
  char name[WIFI_NAME_LEN + 1];
  uint8_t signal;    // 0 to 100
  uint8_t security;  // 0 open, 1 password, 2 not supported
} WIFI_AP;

// the vibration test
typedef enum
{
  SHAPE_UNKNOWN = 0,  // not told yet
  SHAPE_NONE,         // not possible, "code" says why
  SHAPE_IDLE,
  SHAPE_HOMING,       // from here...
  SHAPE_SHAKING,
  SHAPE_THINKING,
  SHAPE_SAVING,       // ...to here it is running
  SHAPE_DONE,
  SHAPE_FAILED,
  SHAPE_STOPPED,
} SHAPE_STATE;

typedef enum
{
  SHAPE_CODE_NONE = 0,
  SHAPE_CODE_NOPLUGIN,   // OctoPrint does not have the plugin
  SHAPE_CODE_NOOCTO,     // OctoPrint does not run
  SHAPE_CODE_NOPRINTER,  // OctoPrint is not connected to the printer
  SHAPE_CODE_NOSENSOR,
  SHAPE_CODE_HOT,
  SHAPE_CODE_PRINTING,
  SHAPE_CODE_UNCLEAR,
  SHAPE_CODE_LOST,
  SHAPE_CODE_PRINTER,
  SHAPE_CODE_NOQUICK,    // with SHAPE_DONE: the quick check before a print will often be unsure on this printer
  SHAPE_CODE_INTERNAL,   // also every word that is not known here
} SHAPE_CODE;

typedef enum
{
  SHAPE_LINK_WAIT = 0,  // asked, no answer yet
  SHAPE_LINK_OK,
  SHAPE_LINK_STARTING,  // the Pi may still be starting
  SHAPE_LINK_SILENT,
  SHAPE_LINK_OLD,       // the Pi answers, but does not know this question
} SHAPE_LINK;

typedef struct
{
  SHAPE_STATE state;
  SHAPE_CODE code;
  char axis;         // 'X', 'Y' or '-'
  uint8_t percent;   // of the whole test
  uint16_t x, y;     // saved values in tenths of Hz, 0: not known
} SHAPE_INFO;

typedef struct
{
  WIFI_STATE state;       // last state the Pi told
  WIFI_TASK task;         // what is running now
  WIFI_TASK lastTask;     // the task that "result" belongs to
  WIFI_RESULT result;     // how the last SCAN, JOIN, FORGET or POWEROFF ended
  WIFI_STATE joinState;   // how the last JOIN ended
  uint8_t apCount;
  WIFI_AP ap[WIFI_MAX_APS];
  char ssid[WIFI_NAME_LEN + 1];
  char ip[WIFI_IP_LEN + 1];
  char host[WIFI_HOST_LEN + 1];
  SHAPE_INFO shape;       // does not change "revision"
  uint16_t revision;      // changes whenever something above changes
} WIFI_INFO;

typedef struct
{
  uint32_t (* getMs)(void);          // milliseconds since power-on
  void (* send)(const char * line);  // send a line to the Pi
  bool (* wipe)(void);               // clear the send buffer, "false" if it is still in use
} WIFI_LINK_IO;

extern const WIFI_INFO * const wifiInfo;

void wifiLinkInit(const WIFI_LINK_IO * io);
void wifiLinkTick(void);                              // call it often
void wifiLinkReceive(const char * line, uint16_t len);  // one line, len bytes long

WIFI_CONTACT wifiLinkContact(void);
void wifiLinkWatch(bool on);                          // "true" while a Wi-Fi screen is open

// all of these return "false" if the request is not possible now or not valid
bool wifiLinkScan(void);
bool wifiLinkJoin(const char * name, const char * password);  // empty password: open network
bool wifiLinkForget(void);
bool wifiLinkPowerOff(void);

void wifiLinkSetBusy(bool busy);                      // a print from the screen's own SD card or USB stick is running
void wifiLinkClearResult(void);

// the vibration test
void wifiLinkShapeWatch(bool on);                     // "true" while its page is open
SHAPE_LINK wifiLinkShapeLink(void);
uint32_t wifiLinkShapeSilence(void);                  // milliseconds since the last answer
void wifiLinkShapeStart(void);
void wifiLinkShapeStop(void);                         // repeated until the Pi confirms it, also after the page is closed
bool wifiLinkShapeStarting(void);                     // "true" until the answer to a START is clear
bool wifiLinkShapeStopping(void);
bool wifiLinkShapeRuns(void);

bool wifiLinkValidName(const char * name);
bool wifiLinkValidPassword(const char * password);
void wifiLinkErase(void * data, uint16_t len);        // clear memory, never optimized away

// for PiLink.c, the other words on the same wire
uint32_t wifiLinkMs(void);
void wifiLinkSend(const char * words);                // adds "@W " and the checksum
uint32_t wifiLinkHeard(void);                         // when the last good line came
bool wifiLinkIsBusy(void);                            // what wifiLinkSetBusy() told
bool wifiLinkNumber(const char * s, uint16_t max, uint16_t * value);
bool wifiLinkHex(const char * s, uint8_t * byte);     // two digits, uppercase

#ifdef __cplusplus
}
#endif

#endif
