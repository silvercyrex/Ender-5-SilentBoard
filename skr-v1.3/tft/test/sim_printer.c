// Simulated Marlin, OctoPrint and Wi-Fi service. Only what the tests need
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "sim_settings.h"
#include "os_timer.h"

#define NOW os_counter.ms
bool isPrinting(void);  // the screen

SIM_MARLIN marlin;
SIM_PI pi;
bool octoAlive = true, octoPrinting = false, octoOnline = true, octoPaused = false;
int octoCheck = 0; static uint32_t octoCheckAt = 0;

typedef struct { char line[128]; int port; } JOB;
static JOB queue[64]; static int qCount = 0;
static char rx[2][256]; static int rxLen[2];
static char * mlog, * ulog;
static bool busy, waitNozzle, waitBed, waitUser, userAsked; static uint32_t busyUntil, lastBusyMsg, lastExtrude, printed;  // printed: the screen printed then
static bool okOpen, homing, moving; static float moveFrom[4]; static uint32_t moveStart;  // okOpen: the "ok" comes when the command has ended
static bool longOk;
static int tempReport, posReport; static uint32_t lastTemp, lastPos;
static double feed = 1500;
static char octoLines[40][64]; static int octoLineCount = 0, octoLine = 0;
static int octoStep = 0; int octoFeed = 6000; static uint32_t octoCancelAt = 0; static bool octoCancelling = false;

//
// The wire between screen and printer. SIM_WIRE says what gets lost on it
//

SIM_WIRE wire;
static uint32_t lastN;    // the last line number that came from the screen
static bool okLost;       // the next "ok" is the one that gets lost
static uint32_t chance = 1;
static bool dice(int perMille) { chance = chance * 1103515245 + 12345; return perMille && (int) ((chance >> 16) % 1000) < perMille; }

static void hurt(char * s, int len)  // one byte is another one now, or is missing
{
  int i = chance >> 8 & 0xFFFF; i %= len;
  if (chance >> 24 & 1) s[i] ^= 4; else memmove(s + i, s + i + 1, len - i);
}

static void tft(const char * s)
{
  char t[600]; bool ok = !strncmp(s, "ok", 2);

  while (strlen(s) > 1 && strchr(s, '\n') && strchr(s, '\n')[1]) { int n = strchr(s, '\n') + 1 - s; memcpy(t, s, n); t[n] = 0; tft(t); s += n; }  // line by line
  if (ok && okLost) { okLost = false; wire.done++; return; }
  if (wire.loseAnswer && strstr(s, wire.loseAnswer)) { wire.loseAnswer = NULL; wire.done++; if (wire.instead) portRaw(0, wire.instead, strlen(wire.instead)); wire.instead = NULL; return; }
  if (wire.cutBack) return;
  strcpy(t, s);
  if (wire.noise && dice(wire.noise) && !strstr(s, "//action")) { wire.done++; if (wire.whole) return; hurt(t, strlen(t)); }
  portRaw(0, t, strlen(t));
}

void wireLose(const char * line, SIM_LOSS how) { wire.lose = line; wire.how = how; wire.skip = 0; wire.times = 1; }
void wireCount(uint32_t n) { lastN = n; }
static void wireStart(uint32_t seed) { memset(&wire, 0, sizeof wire); lastN = 0; okLost = false; chance = seed; }
const char * marlinLog(void) { return mlog; }
void marlinLogClear(void) { mlog[0] = 0; }
const char * usbLog(void) { return ulog; }
void usbLogClear(void) { ulog[0] = 0; }
int marlinHostBacklog(void) { int n = 0; for (int i = 0; i < qCount; i++) n += queue[i].port == 2; return n; }
int marlinCount(const char * t) { int n = 0; for (const char * p = mlog; (p = strstr(p, t)); p++) n++; return n; }
bool marlinSaw(const char * t) { return marlinCount(t) > 0; }

bool marlinShakes(void) { return NOW >= marlin.shakeStart && NOW < marlin.shakeEnd; }

const char * marlinName(int board) { return board ? "Ender-5 SKR V1.3" : "Ender-5 SKR Mini E3 V3.0"; }

void marlinReset(void)
{
  mlog = calloc(1, 1 << 22); ulog = calloc(1, 1 << 20);
  memset(&marlin, 0, sizeof marlin);
  wireStart(1);
  marlin.alive = true; marlin.nozzle = marlin.bed = 25; marlin.motorTimeout = 120; marlin.lowZ = 999; marlin.part = -1; marlin.board = SIM_BOARD;
  settingsReset(); settingsStart();
}

static void marlinKill(const char * why)
{
  char s[200];
  sprintf(s, "%sError:Printer halted. kill() called!\n", why); tft(s);
  marlin.killed = true; marlin.nozzleTarget = marlin.bedTarget = 0;
}

void marlinRestart(void)
{
  lastN = 0; okLost = false;
  qCount = 0; busy = waitNozzle = waitBed = waitUser = okOpen = homing = moving = longOk = false; busyUntil = printed = 0; tempReport = posReport = 0; rxLen[0] = 0;
  marlin.alive = true; marlin.killed = marlin.homed = marlin.relative = marlin.relativeE = false; marlin.nozzleTarget = marlin.bedTarget = 0; marlin.motorTimeout = 120; marlin.fan = 0;
  marlin.shakeEnd = 0; marlin.afterKill = 0; marlin.part = -1; marlin.partsOut = 0;
  settingsStart();
  tft("start\n External Reset\necho:Marlin bugfix-2.1.x\necho:V89 stored settings retrieved (791 bytes; crc 12345)\n");
}

static void octoScript(const char * const * lines, int count)
{
  octoLine = octoLineCount = 0;
  for (int i = 0; i < count; i++) strcpy(octoLines[octoLineCount++], lines[i]);
}

void octoStart(const char * const * lines, int count)
{
  static const char * const start[] = {"M118 P1 A1 action:print_start", "M84 S14400"};  // pi/octoprint/scripts/beforePrintStarted
  octoScript(start, 2);
  for (int i = 0; i < count; i++) strcpy(octoLines[octoLineCount++], lines[i]);
  octoPrinting = true; marlin.relativeE = false;  // as every file says at its start. The cancel script has left M83, and E would double with each line
}

void octoDies(void)
{
  octoAlive = octoPrinting = octoPaused = octoCancelling = false; octoCancelAt = 0; octoCheck = 0; octoLine = octoLineCount = 0;
}

static int shapeStep = -1;
static void shapeEnd(const char * word, const char * code);

static void hostFreesHead(void)  // as OctoPrint's plugin does it, see TURN_BACK in its check.py
{
  static const char * const lines[] = {"M496", "G4 P100", "G91", "G1 X0.4 Y0.4 F600", "G1 X-0.4 Y-0.4 F600", "G90", "M83", "M84 X Y"};
  for (int i = 0; i < 8; i++) marlinFromHost(lines[i]);
}

static void octoEndCheck(void)  // as its plugin must do it
{
  if (octoCheck) hostFreesHead();
  octoCheck = 0;
}

static void toUsb(const char * s)
{
  strcat(ulog, s);
  if (!octoAlive || !octoOnline) return;
  if (!strcmp(s, "vibration-check stop\n") && shapeStep >= 0) { hostFreesHead(); shapeEnd("STOPPED", "-"); }
  if (strstr(s, "//action:disconnect")) { octoOnline = octoPrinting = false; octoLineCount = 0; }  // no cancel script
  if (strstr(s, "//action:notification remote cancel") || strstr(s, "//action:cancel"))
    if (octoPrinting) { octoEndCheck(); octoPrinting = octoPaused = false; octoLineCount = 0; octoCancelAt = NOW + 200; octoCancelling = true; }
  if (octoPrinting && strstr(s, "//action:notification remote pause")) { octoEndCheck(); octoPaused = true; marlinFromHost("M118 P1 A1 action:pause"); }
  if (octoPrinting && strstr(s, "//action:notification remote resume")) { octoPaused = false; marlinFromHost("M118 P1 A1 action:resume"); }
}

static void addJob(const char * line, int port)
{
  if (qCount == 64) { printf("FAIL Marlin queue overflow\n"); exit(1); }
  strncpy(queue[qCount].line, line, 127); queue[qCount++].port = port;
}
void marlinFromHost(const char * line) { addJob(line, 2); }

static void lineError(const char * why)  // gcode_line_error() in Marlin's queue.cpp
{
  char s[100];
  wire.asked++;
  sprintf(s, "Error:%s, Last Line: %u\n", why, lastN); tft(s);
  sprintf(s, "Resend: %u\n", lastN + 1); tft(s);
  tft("ok\n");
}

// Marlin's get_serial_commands(): numbers and sums. false: this line is not run. What stays in l is the command alone
static bool lineTaken(char * l)
{
  char * star, * to = l;

  if (strlen(l) > 95) { if (*l == 'N') { printf("FAIL Marlin cuts this line: %s\n", l); exit(1); } l[95] = 0; }  // MAX_CMD_SIZE
  if (*l != 'N') return true;

  bool m110 = strstr(l, "M110") != NULL; char * n2 = m110 ? strchr(l + 4, 'N') : NULL;
  uint32_t n = strtoul(n2 ? n2 + 1 : l + 1, NULL, 10);

  if (n != lastN + 1 && !m110)
  {
    if (n + 1 == lastN || n == lastN) { wire.twice++; return false; }  // Marlin says nothing at all then
    lineError("Line Number is not Last Line Number+1"); return false;
  }

  if (!wire.noise && (strchr(l, ';') || strchr(l, '\\'))) { printf("FAIL Marlin drops a part of this line, its sum is wrong then: %s\n", l); exit(1); }
  star = strrchr(l, '*');
  if (!star) { lineError("No Checksum with line number"); return false; }

  uint8_t sum = 0;
  for (char * p = l; p < star; p++) sum ^= *p;
  if (atoi(star + 1) != sum) { lineError("checksum mismatch"); return false; }

  lastN = n; *star = 0;
  for (l++; *l >= '0' && *l <= '9'; l++) {}
  while (*l == ' ') l++;
  memmove(to, l, strlen(l) + 1);
  return true;
}

void marlinByte(char c)
{
  if (c != '\n') { if (rxLen[0] < 255) rx[0][rxLen[0]++] = c; return; }
  rx[0][rxLen[0]] = 0;
  if (!marlin.alive) { rxLen[0] = 0; return; }
  if (wire.lose && strstr(rx[0], wire.lose))
  { // one line, or its "ok"
    if (wire.skip-- > 0) {}
    else
    {
      int how = wire.how;
      if (--wire.times <= 0) wire.lose = NULL;
      wire.skip = 0;
      if (how == LOSE_OK) okLost = wire.okWaits = true;
      else
      {
        wire.done++;
        if (how == LOSE_LINE) { rxLen[0] = 0; return; }
        if (how == LOSE_END) return;  // the next line comes right behind it
        if (how == HURT_LINE) rx[0][rxLen[0] / 2] ^= 1;
        if (how == HURT_NUMBER) memmove(rx[0], rx[0] + 1, rxLen[0]--);
      }
    }
  }
  if (wire.cut) { rxLen[0] = 0; return; }
  if (rxLen[0] && wire.noise && dice(wire.noise) && rx[0][0] == 'N') { wire.done++; if (wire.whole) { rxLen[0] = 0; return; } hurt(rx[0], rxLen[0]); }
  rxLen[0] = 0;
  if (rx[0][0] == 0) return;
  if (!marlin.killed && !lineTaken(rx[0])) return;
  if (!strncmp(rx[0], "@W", 2)) { printf("FAIL Wi-Fi line reached Marlin\n"); exit(1); }
  if (marlin.killed) { marlin.afterKill++; return; }
  if (!strncmp(rx[0], "M108", 4)) { waitNozzle = waitBed = waitUser = false; settingsM108(); }  // emergency parser
  if (!strncmp(rx[0], "M112", 4)) { marlinKill(""); return; }
  if (!strncmp(rx[0], "M410", 4))
  {
    if (settingsProbing() || (homing && NOW < busyUntil)) { printf("FAIL M410 while it homes or probes\n"); marlinKill("echo:Homing Failed\n"); return; }
    if (moving && NOW < busyUntil && !marlin.deafM410)
    { // it stands somewhere on its way now
      float part = (float) (NOW - moveStart) / (busyUntil - moveStart);
      for (int i = 0; i < 4; i++) marlin.pos[i] = moveFrom[i] + (marlin.pos[i] - moveFrom[i]) * part;
      busyUntil = NOW;
    }
  }
  addJob(rx[0], 1);
}

static float val(const char * l, char k, float d) { const char * p = strchr(l + 1, k); return p ? atof(p + 1) : d; }
static bool has(const char * l, char k) { return strchr(l + 1, k) != NULL; }

static void tempLine(char * s, const char * pre)
{
  sprintf(s, "%sT:%.2f /%.2f B:%.2f /%.2f @:0 B@:0\n", pre, marlin.nozzle, marlin.nozzleTarget, marlin.bed, marlin.bedTarget);
}
static void posLine(char * s) { sprintf(s, "X:%.2f Y:%.2f Z:%.2f E:%.2f Count X:0 Y:0 Z:0\n", marlin.pos[0], marlin.pos[1], marlin.pos[2], marlin.pos[3]); }

static void run(JOB * j)
{
  const char * l = j->line; char s[256]; int n = atoi(l + 1);
  if (!strchr("GMT", *l)) { if (j->port == 1) { sprintf(s, "echo:Unknown command: \"%.100s\"\n", l); tft(s); tft("ok\n"); } return; }
  bool okSent = false;
  if (j->port == 1) sprintf(mlog + strlen(mlog), "%u %.0f %s\n", NOW, marlin.nozzle, l);
  if (*l == 'G' && n == 27 && marlin.homed && marlin.shaken) { printf("FAIL parking without homing after M495: %s port %d\n", l, j->port); }
  if (*l == 'G' && n == 28) { marlin.turned = marlin.shaken = false; marlin.last[0] = marlin.last[1] = true; }
  if (*l == 'G' && n == 4) marlin.justAborted = false;
  if (*l == 'G' && n <= 1 && (has(l, 'X') || has(l, 'Y')) && !marlin.justAborted)
  {
    bool way[2]; float far = 0;
    for (int i = 0; i < 2; i++)
    {
      float by = !has(l, "XY"[i]) ? 0 : val(l, "XY"[i], 0) - (marlin.relative ? 0 : marlin.pos[i]);
      way[i] = by > 0; far = fmaxf(far, fabsf(by));
    }
    if (way[0] != marlin.last[0] || way[1] != marlin.last[1]) marlin.turned = false;
    marlin.last[0] = way[0]; marlin.last[1] = way[1];
    if (marlin.turned && far > 0.5f) { printf("FAIL this move may go the wrong way: %s\n", l); }
  }

  homing = moving = false;
  if (*l == 'M' && n == 600 && j->port == 1)
  {
    tft("//action:prompt_begin Nozzle Parked\n//action:prompt_button Continue\n//action:prompt_show\n");
    waitUser = userAsked = busy = marlin.blockedByOwnWait = true; return;
  }
  if (settingsRun(l, j->port)) { if (settingsBusy()) longOk = j->port == 1; else if (j->port == 1) tft("ok\n"); return; }

  if (*l == 'G' && l[1] >= '0' && l[1] <= '9' && n <= 1)
  {
    float to[4]; double d = 0; const char * k = "XYZE";
    for (int i = 0; i < 4; i++)
    {
      bool rel = (i == 3) ? marlin.relativeE : marlin.relative;
      to[i] = has(l, k[i]) ? val(l, k[i], 0) + (rel ? marlin.pos[i] : 0) : marlin.pos[i];
      if (i < 3 && marlin.homed && simEdges) { static const float edge[3] = {240, 230, 300}; to[i] = fminf(fmaxf(to[i], 0), edge[i]); }  // soft endstops
      d += (to[i] - marlin.pos[i]) * (to[i] - marlin.pos[i]);
      if (i == 3 && to[i] != marlin.pos[i])
      {
        marlin.maxPush = fmaxf(marlin.maxPush, fabsf(to[i] - marlin.pos[i]));
        lastExtrude = NOW;
        if (marlin.nozzle < 170 && j->port == 1) { printf("FAIL cold extrusion: %s at %.0f\n", l, marlin.nozzle); }
      }
      if (i == 2 && to[i] != marlin.pos[i]) marlin.lowZ = fminf(marlin.lowZ, to[i]);
      moveFrom[i] = marlin.pos[i];
      marlin.pos[i] = to[i];
    }
    if (has(l, 'F')) feed = val(l, 'F', feed);
    moving = true; moveStart = NOW;
    busyUntil = NOW + (uint32_t) (sqrt(d) / (feed / 60) * 1000);
  }
  else if (*l == 'G' && n == 28 && has(l, 'X')) { marlin.pos[0] = 240; marlin.pos[1] = 230; marlin.pos[2] += 5; busyUntil = NOW + 5000; }
  else if (*l == 'G' && n == 28) { marlin.homed = true; marlin.pos[0] = 128; marlin.pos[1] = 115; marlin.pos[2] = 10; settingsHomed(); busyUntil = NOW + 5000; }
  else if (*l == 'G' && n == 29) busyUntil = NOW + 60000;
  else if (*l == 'G' && n == 27) { if (marlin.homed) { marlin.pos[0] = 26; marlin.pos[1] = 220; marlin.pos[2] += 20; busyUntil = NOW + 2000; } else tft("echo:Home XYZ first\n"); }
  else if (*l == 'G' && n == 4) busyUntil = NOW + (uint32_t) (val(l, 'S', 0) * 1000 + val(l, 'P', 0));
  else if (*l == 'G' && n == 90) marlin.relative = marlin.relativeE = false;
  else if (*l == 'G' && n == 91) marlin.relative = marlin.relativeE = true;
  else if (*l == 'G' && n == 92) { if (has(l, 'E')) marlin.pos[3] = val(l, 'E', 0); }
  else if (*l == 'M') switch (n)
  {
    case 110: { const char * p = strchr(l + 1, 'N'); if (p) lastN = atoi(p + 1); else { sprintf(s, "Line: %u\n", lastN); if (j->port == 1) tft(s); } break; }
    case 82: marlin.relativeE = false; break;
    case 83: marlin.relativeE = true; break;
    case 495:  // homes, says "ok" and shakes in the background
      if (!has(l, 'S')) break;
      marlin.tests++;
      marlin.homed = true; marlin.pos[0] = 128; marlin.pos[1] = 115; marlin.pos[2] = 10; marlin.turned = marlin.shaken = true;
      marlin.last[0] = marlin.last[1] = false;  // from the probe's place to the middle
      busyUntil = marlin.shakeStart = NOW + 20000; marlin.shakeEnd = marlin.shakeStart + (strstr(l, "T120") ? 90000 : strstr(l, "T60 O20") ? 15000 : (uint32_t) (1000 * val(l, 'O', 40) * log2f(val(l, 'T', 100) / val(l, 'F', 5))));
      break;
    case 496:
      if (marlinShakes()) { marlin.aborted++; marlin.justAborted = true; }
      if (j->port == 1 && !marlin.mute) tft(marlinShakes() ? "Resonance Test aborted.\n" : "No active Resonance Test to abort.\n");
      marlin.shakeEnd = 0;
      break;
    case 84: if (has(l, 'X')) marlin.homed = false; if (has(l, 'S')) marlin.motorTimeout = val(l, 'S', 0); if (has(l, 'X')) marlin.motorsOff = true; break;
    case 290: marlin.baby += fminf(fmaxf(val(l, 'Z', 0), -2), 2); settingsBaby(strstr(l, " P0") ? 0 : val(l, 'Z', 0));
      if (strstr(l, " P0") ? isPrinting() : !printed || NOW - printed > 60000) printf("FAIL %s: only the first layer of a print may change M851 with it\n", l);  // the wizard for the height puts it back. 60 s: it can wait behind G28 and run when the print has just been stopped. M851 is read behind it
      break;
    case 106: marlin.fan = val(l, 'S', 255); break;
    case 107: marlin.fan = 0; break;
    case 104: marlin.nozzleTarget = val(l, 'S', 0); break;
    case 140: marlin.bedTarget = val(l, 'S', 0); break;
    case 109: marlin.nozzleTarget = val(l, 'S', 0); waitNozzle = true; break;
    case 190: marlin.bedTarget = val(l, 'S', 0); waitBed = true; break;
    case 105: tempLine(s, "ok "); if (j->port == 1) tft(s); okSent = true; break;
    case 114: posLine(s); if (j->port == 1) tft(s); break;
    case 154: posReport = val(l, 'S', 0); break;
    case 155: tempReport = val(l, 'S', 0); break;
    case 115:
      if (j->port == 1)
        tft("FIRMWARE_NAME:Marlin 2.1.3 (Dec 28 2026 10:11:12) SOURCE_CODE_URL:github.com/MarlinFirmware/Marlin PROTOCOL_VERSION:1.0 MACHINE_TYPE:"),
        tft(marlinName(marlin.board)),
        tft(" KINEMATICS:Cartesian EXTRUDER_COUNT:1 UUID:0\n"
            "Cap:EEPROM:1\nCap:AUTOREPORT_POS:1\nCap:AUTOREPORT_TEMP:1\nCap:AUTOLEVEL:1\nCap:Z_PROBE:1\nCap:LEVELING_DATA:1\nCap:BUILD_PERCENT:1\n"
            "Cap:EMERGENCY_PARSER:1\nCap:HOST_ACTION_COMMANDS:1\nCap:PROMPT_SUPPORT:1\nCap:SDCARD:0\n");
      break;
    case 118:
    {
      const char * p = l + 5; int port = 1; bool a = false;
      while ((p[0] == 'A' || p[0] == 'P') && p[1] >= '0' && p[1] <= '9') { if (*p == 'P') port = p[1] - '0'; else a = true; p += 2; while (*p == ' ') p++; }
      sprintf(s, "%s%s\n", a ? "//" : "", p);
      if (port < 2) tft(s);
      if (port != 1) toUsb(s);
      break;
    }
  }
  homing = *l == 'G' && n == 28;
  if (*l == 'M' && n == 495) homing = true;
  if (!moving && busyUntil > NOW && !okSent && j->port == 1) { okOpen = true; return; }  // only for moves the "ok" comes at once
  if (!okSent && j->port == 1 && !waitNozzle && !waitBed) tft("ok\n");
  if (waitNozzle || waitBed) { busy = true; marlin.blockedByOwnWait = j->port == 1; }
}

void marlinTick(void)
{
  if (isPrinting()) printed = NOW;
  if (!marlin.alive || marlin.killed || marlin.deaf) return;

  if (NOW % 100 == 0)
  {
    float * t[2] = {&marlin.nozzle, &marlin.bed}; float g[2] = {marlin.nozzleTarget, marlin.bedTarget};
    for (int i = 0; i < 2; i++)
    {
      float want = g[i] < 25 ? 25 : g[i];
      if (*t[i] < want) *t[i] = fminf(want, *t[i] + (i ? .1f : .3f)); else *t[i] = fmaxf(want, *t[i] - (i ? .03f : .1f));
    }
  }

  // heaters off after 10 minutes without filament movement
  if (marlin.nozzle < 100 || busy) lastExtrude = NOW;
  if (NOW - lastExtrude >= 600000) { marlin.nozzleTarget = marlin.bedTarget = 0; lastExtrude = NOW; }

  char s[256];
  bool hush = marlin.tapTime && settingsProbing();  // Marlin's autoreport_paused
  if (tempReport && !hush && NOW - lastTemp >= (uint32_t) tempReport * 1000) { lastTemp = NOW; tempLine(s, ""); tft(s); }
  if (posReport && !hush && NOW - lastPos >= (uint32_t) posReport * 1000) { lastPos = NOW; posLine(s); tft(s); }

  if (octoCancelling && !octoCancelAt && octoLine >= octoLineCount && marlinHostBacklog() == 0) octoCancelling = false;
  if (octoCancelAt && NOW >= octoCancelAt)
  {
    static const char * const cancel[] = {"M118 P0 A1 action:cancel", "M104 S0", "M140 S0", "M83", "G1 E-2 F1800", "G27 P2", "M107", "M84 S120", "M84 X Y E"};  // plugin, afterPrintCancelled
    octoCancelAt = 0;
    octoScript(cancel, 9);
  }
  if (octoAlive && octoOnline && octoCheck && NOW >= octoCheckAt)
  {
    static const char * const axis[] = {"X", "Y"};
    if (octoCheck < 2) { sprintf(s, "M495 %s A60 C2 F30 T60 O20 S", axis[octoCheck++]); marlinFromHost(s); octoCheckAt = NOW + 36000; }
    else { marlinFromHost("M118 P1 A1 action:notification Vibration check: values are good"); octoCheck = 0; }
  }
  if (octoCheck || octoPaused)
  {
  }
  else if (octoAlive && octoOnline && octoLine < octoLineCount)
  {
    if (marlinHostBacklog() == 0 && !strcmp(octoLines[octoLine], "M118 vibration-check quick"))  // the plugin takes this line out and holds the print
    {
      octoLine++; octoCheck = 1; octoCheckAt = NOW + 36000;
      marlinFromHost("M118 P1 A1 action:notification Vibration check, about 1 minute"); marlinFromHost("M495 X A60 C2 F30 T60 O20 S");
    }
    else if (marlinHostBacklog() == 0) marlinFromHost(octoLines[octoLine++]);
  }
  else if (octoAlive && octoOnline && octoPrinting && marlinHostBacklog() < 3)
  {
    sprintf(s, "G1 X%d Y%d E%.2f F%d", 60 + octoStep % 2 * 10, 60 + octoStep / 2 % 2 * 10, marlin.pos[3] + 1, octoFeed);
    octoStep++; marlinFromHost(s);
  }

  if (busy)
  {
    if (NOW - lastBusyMsg >= 2000) { lastBusyMsg = NOW; tft(waitUser ? "echo:busy: paused for user\n" : "echo:busy: processing\n"); }
    if (waitNozzle && marlin.nozzle >= marlin.nozzleTarget - 1) waitNozzle = false;
    if (waitBed && marlin.bed >= marlin.bedTarget - 1) waitBed = false;
    if (waitNozzle || waitBed || waitUser) return;
    busy = false;
    if (userAsked) { userAsked = false; tft("//action:prompt_begin Resuming\n//action:prompt_show\n"); }
    if (marlin.blockedByOwnWait) tft("ok\n");
  }
  if (settingsBusy())
  {
    if (!hush && NOW - lastBusyMsg >= 2000) { lastBusyMsg = NOW; tft("echo:busy: processing\n"); }
    if (settingsTick() && longOk) { longOk = false; tft("ok\n"); }
    return;
  }
  if (NOW < busyUntil)
  {
    if (NOW - lastBusyMsg >= 2000) { lastBusyMsg = NOW; tft("echo:busy: processing\n"); }
    return;
  }
  if (okOpen) { okOpen = false; tft("ok\n"); }
  if (qCount && marlinShakes() && queue[0].line[0] == 'G' && atoi(queue[0].line + 1) <= 29) return;  // moves wait for the end of the test
  if (qCount) { JOB j = queue[0]; memmove(queue, queue + 1, --qCount * sizeof(JOB)); run(&j); }
}

//
// Wi-Fi service
//

typedef struct { uint32_t at; char text[128]; } ANSWER;
int piNoise = 0;  // damages so many lines from the Pi
static ANSWER answers[64]; static int aCount; static uint32_t joinEnd = 0;

static void later(uint32_t ms, const char * text) { answers[aCount].at = NOW + ms; strcpy(answers[aCount++].text, text); }
void piLater(uint32_t ms, const char * text) { later(ms, text); }

void piRaw(const char * b, int n) { portRaw(2, b, n); }
void piSend(const char * body)
{
  char s[256]; unsigned char x = 0;
  sprintf(s, "@W %s", body);
  for (char * p = s; *p; p++) x ^= *p;
  sprintf(s + strlen(s), "*%02X\n", x);
  piRaw(s, strlen(s));
}

static void stateAnswer(uint32_t ms)
{
  if (NOW + ms < joinEnd) { later(ms, "STATE JOINING"); return; }
  char s[64]; sprintf(s, "STATE %s", pi.state); later(ms, s);
  if (!strcmp(pi.state, "OK")) { later(ms + 5, "SSID 486F6D65204E6574"); later(ms + 10, "IP 192.168.178.23"); later(ms + 15, "NAME ender5.local"); }
}

// the vibration test, as OctoPrint's plugin does it
SIM_SHAPE shape;
int piDeaf = 0;
bool piCut = false;
static const struct { const char * state; char axis; int ms, percent; const char * gcode; } steps[] = {
  {"HOMING", 'X', 21000, 0, "M495 X A60 C2 F15 T120 O30 S"}, {"SHAKING", 'X', 90000, 6, NULL}, {"THINKING", 'X', 20000, 40, NULL},
  {"HOMING", 'Y', 21000, 48, "M495 Y A60 C2 F15 T120 O30 S"}, {"SHAKING", 'Y', 90000, 54, NULL}, {"THINKING", 'Y', 20000, 88, NULL},
  {"HOMING", '-', 6000, 95, "G28 X Y"}, {"SAVING", '-', 5000, 98, "M500"}};
static const char * shapeWord = "IDLE", * shapeCode = "-"; static uint32_t shapeAt = 0, shapeIdleAt = 0;
const char * piShapeState(void) { return shapeWord; }

static void shapeEnd(const char * word, const char * code) { shapeStep = -1; shapeWord = word; shapeCode = code; shapeIdleAt = NOW + 60000; }
static void shapeTo(int step) { shapeStep = step; shapeAt = NOW; shapeWord = steps[step].state; if (steps[step].gcode) marlinFromHost(steps[step].gcode); }
void piRestart(void) { pi.alive = false; aCount = 0; shapeStep = -1; shapeWord = "IDLE"; shapeCode = "-"; }

static void shapeTick(void)
{
  if (shapeStep < 0 || !pi.alive || NOW - shapeAt < (uint32_t) steps[shapeStep].ms) return;
  if (shape.end && shapeStep == 5) { marlinFromHost("G28 X Y"); shapeEnd("FAILED", shape.end); }
  else if (octoPrinting) { hostFreesHead(); shapeEnd("STOPPED", "-"); }  // the real plugin sees this at once, but the screen must not rely on it
  else if (shapeStep < 7) shapeTo(shapeStep + 1);
  else { shape.x = 451; shape.y = 382; shapeEnd("DONE", shape.notSimple ? "NOQUICK" : "-"); }
}

static void shapeAnswer(void)
{
  char s[100]; int percent = 0; char axis = '-';
  if (shape.none) { sprintf(s, "SHAPE NONE - 0 %d %d %s", shape.x, shape.y, shape.none); later(150, s); return; }
  if (shapeStep < 0 && NOW > shapeIdleAt) { shapeWord = "IDLE"; shapeCode = "-"; }
  if (shapeStep >= 0)
  {
    int next = shapeStep < 7 ? steps[shapeStep + 1].percent : 100;
    percent = steps[shapeStep].percent + (next - steps[shapeStep].percent) * (int) (NOW - shapeAt) / steps[shapeStep].ms; axis = steps[shapeStep].axis;
    if (percent > 100) percent = 100;
  }
  sprintf(s, "SHAPE %s %c %d %d %d %s", shapeWord, axis, percent, shape.x, shape.y, shapeCode); later(150, s);
}

static void shapeCommand(const char * l)
{
  if (shape.old) return;
  if (!strcmp(l, "SHAPE")) { shapeAnswer(); return; }
  if (!strcmp(l, "SHAPE STOP"))
  {
    shape.stops++;
    if (shapeStep >= 0) { hostFreesHead(); shapeEnd("STOPPED", "-"); }
    shapeAnswer(); return;
  }
  shape.starts++;
  if (shape.lazy) shapeAnswer();
  if (shapeStep >= 0) {}
  else if (shape.refuse) shapeEnd("FAILED", shape.refuse);
  else if (octoPrinting || octoCancelling) shapeEnd("FAILED", "PRINTING");
  else if (marlin.nozzle > 50 || marlin.nozzleTarget > 0 || marlin.bedTarget > 0) shapeEnd("FAILED", "HOT");
  else shapeTo(0);
  if (!shape.lazy) shapeAnswer();
}

void piByte(char c)
{
  if (c != '\n') { if (rxLen[1] < 255) rx[1][rxLen[1]++] = c; return; }
  char * l = rx[1]; l[rxLen[1]] = 0; int len = rxLen[1]; rxLen[1] = 0;
  unsigned char x = 0; char sum[4];
  if (len + 1 > 220) { printf("FAIL line to the Pi is too long\n"); exit(1); }
  for (int i = 0; i < len - 3; i++) x ^= l[i];
  sprintf(sum, "*%02X", x);
  if (strncmp(l, "@W ", 3) || strcmp(l + len - 3, sum)) { printf("FAIL bad line to the Pi: %s\n", l); exit(1); }
  if (!pi.alive) return;
  if (piCut) return;
  if (!disk.on && !strcmp(l, "@W LIVE*21")) return;  // an old program. It does not count as a lost line
  if (piDeaf > 0) { piDeaf--; return; }
  l += 3; l[len - 6] = 0;

  if (!strncmp(l, "SHAPE", 5)) { shapeCommand(l); return; }
  if (!strcmp(l, "HELLO 1")) later(50, "HELLO 1 PI");
  else if (!strcmp(l, "STATUS")) stateAnswer(50);
  else if (!strcmp(l, "SCAN"))
  {
    static const char * const names[] = {"486F6D65204E6574", "467269747A21426F782037353930", "43616665", "4C6F6E67657374204E6574776F726B204E616D65205468617420466974732121",
                                         "4F6C64576570", "C3BC6265726E65747A", "4E6574203037", "4E6574203038", "4E6574203039", "4E6574203130"};
    for (int i = 0; i < pi.apCount && i < 10; i++)
    {
      char s[128]; sprintf(s, "AP %d %d %d %s", i, 95 - i * 10, i == 2 ? 0 : i == 4 ? 2 : 1, names[i]); later(3000 + i * 20, s);
    }
    char s[20]; sprintf(s, "END %d", pi.apCount); later(3000 + pi.apCount * 20, s);
  }
  else if (!strncmp(l, "JOIN ", 5))
  {
    char s[64]; later(20, "STATE JOINING"); joinEnd = NOW + pi.joinTime; sprintf(s, "STATE %s", pi.joinResult);
    if (!strcmp(pi.joinResult, "OK")) { pi.state = "OK"; stateAnswer(pi.joinTime); } else later(pi.joinTime, s);
  }
  else if (!strcmp(l, "FORGET")) { pi.state = "IDLE"; later(500, "STATE IDLE"); }
  else if (!strcmp(l, "POWEROFF")) { if (pi.printing) later(50, "STATE BUSY"); else { later(100, "STATE BYE"); } }
  else simDiskLine(l);
}

void piTick(void)
{
  shapeTick();
  for (int i = 0; i < aCount; i++)
    if (NOW >= answers[i].at)
    {
      char t[128]; strcpy(t, answers[i].text);
      memmove(answers + i, answers + i + 1, (--aCount - i) * sizeof(ANSWER));
      if (pi.alive && piNoise > 0) { piNoise--; piRaw("x", 1); }
      if (pi.alive && !piCut) piSend(t);
      if (!strcmp(t, "STATE BYE")) pi.alive = false;
      i--;
    }
}
