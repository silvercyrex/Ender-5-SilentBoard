// The settings, the EEPROM, the bed map and the long commands of the simulated Marlin.
// Every answer has the form of the source: gcode/config, gcode/calibrate, gcode/probe, feature/bedlevel/ubl, module/settings.cpp
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "sim_settings.h"
#include "os_timer.h"

#define NOW os_counter.ms
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

static int port;  // where the running command came from. Marlin answers only there
static void out(const char * format, ...)
{
  char s[400]; va_list a;
  va_start(a, format); vsnprintf(s, sizeof s, format, a); va_end(a);
  if (port == 1 && !marlin.mute) portRaw(0, s, strlen(s));
}
static void all(const char * s) { portRaw(0, s, strlen(s)); }

static bool has(const char * l, char k) { return strchr(l + 1, k) != NULL; }
static double val(const char * l, char k, double d) { const char * p = strchr(l + 1, k); return p && strchr("-.0123456789", p[1]) && p[1] ? atof(p + 1) : d; }

//
// Values. A name is the code and its letter. Defaults: Configuration.h and Configuration_adv.h with marlin/changes.txt
//

typedef struct { const char * code; char letter; double def, now, stored; } VALUE;
static VALUE values[] = {
  {"M200", 'S', 0}, {"M200", 'D', 1.75}, {"M92", 'X', 80}, {"M92", 'Y', 80}, {"M92", 'Z', 800}, {"M92", 'E', 93},
  {"M203", 'X', 500}, {"M203", 'Y', 500}, {"M203", 'Z', 5}, {"M203", 'E', 25}, {"M201", 'X', 500}, {"M201", 'Y', 500}, {"M201", 'Z', 100}, {"M201", 'E', 5000},
  {"M204", 'P', 500}, {"M204", 'R', 500}, {"M204", 'T', 500}, {"M205", 'B', 20000}, {"M205", 'S', 0}, {"M205", 'T', 0}, {"M205", 'J', 0.08},
  {"M206", 'X', 0}, {"M206", 'Y', 0}, {"M206", 'Z', 0}, {"M420", 'S', 0}, {"M420", 'Z', 10},
  {"M301", 'P', 21.73}, {"M301", 'I', 1.54}, {"M301", 'D', 76.55}, {"M304", 'P', 462.1}, {"M304", 'I', 85.47}, {"M304", 'D', 624.59},
  {"M710", 'S', 255}, {"M710", 'I', 0}, {"M710", 'A', 1}, {"M710", 'D', 60}, {"M207", 'S', 1}, {"M207", 'F', 2700}, {"M207", 'Z', 0}, {"M208", 'S', 0}, {"M208", 'F', 480},
  {"M210", 'X', 1200}, {"M210", 'Y', 1200}, {"M210", 'Z', 240}, {"M851", 'X', -42}, {"M851", 'Y', -5}, {"M851", 'Z', -2.1}, {"M852", 'I', 0},
  {"M906", 'X', 580}, {"M906", 'Y', 650}, {"M906", 'Z', 580}, {"M906", 'E', 650}, {"M569", 'X', 1}, {"M569", 'Y', 1}, {"M569", 'Z', 1}, {"M569", 'E', 0},
  {"M593X", 'F', 0}, {"M593X", 'D', 0.15}, {"M593Y", 'F', 0}, {"M593Y", 'D', 0.15}, {"M86", 'B', 60}, {"M86", 'E', 0}, {"M86", 'S', 600}, {"M86", 'T', 100},
  {"M900", 'K', 0}, {"M603", 'L', 50}, {"M603", 'U', 100},
};
static double * value(const char * code, char letter)
{
  for (unsigned i = 0; i < COUNT(values); i++) if (!strcmp(values[i].code, code) && values[i].letter == letter) return &values[i].now;
  printf("FAIL the simulated printer has no %s %c\n", code, letter); exit(1);
}
double marlinValue(const char * code, char letter) { return *value(code, letter); }
double marlinStored(const char * code, char letter) { return ((VALUE *) ((char *) value(code, letter) - offsetof(VALUE, now)))->stored; }
void marlinSetValue(const char * code, char letter, double v) { *value(code, letter) = v; }

// not in the EEPROM
static int chop[4][3];  // O P S of X Y Z E
static double coldest, inactive; bool simEdges;
static void stopLong(void);

// the reports of M503, in its order. %: value of the letter before it, f: four digits as with SERIAL_FLOAT_PRECISION 4, i: whole, s: six digits
static const struct { const char * code, * heading, * text; } reports[] = {
  {"M200", "Filament settings", "  M200 S%i D%f"}, {"M92", "Steps per unit", "  M92 X%f Y%f Z%f E%f"}, {"M203", "Max feedrates (units/s)", "  M203 X%f Y%f Z%f E%f"},
  {"M201", "Max Acceleration (units/s2)", "  M201 X%f Y%f Z%f E%f"}, {"M204", "Acceleration (units/s2) (P<print-accel> R<retract-accel> T<travel-accel>)", "  M204 P%f R%f T%f"},
  {"M205", "Advanced (B<min_segment_time_us> S<min_feedrate> T<min_travel_feedrate> J<junc_dev>)", "  M205 B%f S%f T%f J%f"},
  {"M206", "Home offset", "  M206 X%f Y%f Z%f"}, {"M420", "Unified Bed Leveling", "  M420 S%i Z%f ; Leveling "}, {"M145", "Material heatup parameters", ""},
  {"M301", "Hotend PID", "  M301 P%f I%f D%f"}, {"M304", "Bed PID", "  M304 P%f I%f D%f"}, {"M710", "Controller Fan", "  M710 S%i I%i A%i D%i"},
  {"M207", "Retract (S<length> F<feedrate> Z<lift>)", "  M207 S%f F%f Z%f"}, {"M208", "Recover (S<length> F<feedrate>)", "  M208 S%f F%f"},
  {"M210", "Homing Feedrate", "  M210 X%f Y%f Z%f"}, {"M851", "Z-Probe Offset", "  M851 X%f Y%f Z%f ; (mm)"}, {"M852", "Skew Factor", "  M852 I%s ; XY"},
  {"M906", "Stepper driver current", ""}, {"M569", "Driver stepping mode", ""}, {"M593X", "Input Shaping", "  M593 X F%f D%f"}, {"M593Y", NULL, "  M593 Y F%f D%f"},
  {"M86", "Hotend Idle Timeout", "  M86 B%i E%i S%i T%i"}, {"M900", "Linear Advance", "  M900 K%f"}, {"M603", "Filament load/unload", "  M603 L%f U%f ; (mm)"},
};

static bool onBoard(const char * code)  // an older firmware does not have them
{
  static const char * const later[] = {"M710", "M210", "M495", "M496"};
  for (int i = 0; marlin.old && i < 4; i++) if (!strncmp(code, later[i], 4)) return false;
  return true;
}

// full: with "echo:" and headings, as M503 does it. The single questions and "M503 S0" are without
static void report(int k, bool full)
{
  const char * code = reports[k].code, * e = full ? "echo:" : "", * p = reports[k].text; char s[200] = ""; int n = 0;
  if (!onBoard(code)) return;
  if (full && reports[k].heading) out("echo:; %s%s:\n", reports[k].heading, !strcmp(code, "M200") && !*value("M200", 'S') ? ": (Disabled)" : "");
  if (!strcmp(code, "M145")) { out("%s  M145 S0 H200 B60 F255\n%s  M145 S1 H240 B80 F255\n", e, e); return; }
  if (!strcmp(code, "M906")) { out("%s  M906 X%.0f Y%.0f Z%.0f\n%s  M906 T0 E%.0f\n", e, *value(code, 'X'), *value(code, 'Y'), *value(code, 'Z'), e, *value(code, 'E')); return; }
  if (!strcmp(code, "M569"))
  { // only the quiet ones
    for (const char * a = "XYZ"; *a; a++) if (*value(code, *a)) n += sprintf(s + n, " %c", *a);
    if (n) out("%s  M569 S1%s\n", e, s);
    if (*value(code, 'E')) out("%s  M569 S1 T0 E\n", e);
    return;
  }
  for (; *p; p++)
  {
    if (*p != '%') { s[n++] = *p; s[n] = 0; continue; }
    double v = *value(code, p[-1]); p++;
    n += sprintf(s + n, *p == 'f' ? "%.4f" : *p == 's' ? "%.6f" : "%.0f", v);
  }
  if (!strcmp(code, "M420")) strcat(s, *value(code, 'S') ? "ON" : "OFF");
  if (!strcmp(code, "M710")) sprintf(s + n, " ; (%.0f%% %.0f%%)", floor(*value(code, 'S') * 100 / 255), floor(*value(code, 'I') * 100 / 255));
  out("%s%s\n", e, s);
}

//
// Bed map and EEPROM
//

float simMesh[10][10], simSlots[SIM_SLOTS][10][10]; int simSlot = -1; static int storedSlot = -1;

static bool meshValid(void) { for (int i = 0; i < 100; i++) if (isnan(simMesh[i / 10][i % 10])) return false; return true; }
static void meshState(void)
{
  if (port == 1) out("Unified Bed Leveling System v1.01 %sactive\n\n", *value("M420", 'S') ? "" : "in");
  out("echo:Active Mesh Slot %d\necho:EEPROM can hold %d meshes.\n\n", simSlot, SIM_SLOTS);
}
static void reportAll(bool full)
{
  const char * e = full ? "echo:" : "";
  if (full) out("echo:; Linear Units:\n");
  out("%s  G21 ; (mm)\n", e);
  if (full) out("echo:; Temperature Units:\n");
  out("%s  M149 C ; Units in Celsius\n", e);
  for (int i = 0; i < (int) COUNT(reports); i++)
  { // another source has another order
    int k = marlin.old ? (int) COUNT(reports) - 1 - i : i;
    report(k, full);
    if (full && !strcmp(reports[k].code, "M420")) { out("\n"); meshState(); }
  }
}

// what is on the card in its own slot, and the place of G60
static struct { const char * file, * name; bool gone; } card[3];
static bool mounted, placeThere; static float placeAt[3]; static bool counted;
static void cardNew(void)
{
  static const char * const f[3][2] = {{"PLANTP~1.GCO", "Plant pot.gcode"}, {"HOOK.GCO", NULL}, {"PARTS/CLIP~1.GCO", "Parts/Clip for the cable.gcode"}};
  for (int i = 0; i < 3; i++) { card[i].file = f[i][0]; card[i].name = f[i][1]; card[i].gone = false; }
  mounted = !marlin.noCard;
}

static void load(void)
{
  for (unsigned i = 0; i < COUNT(values); i++) values[i].now = values[i].stored;
  simSlot = storedSlot;
  if (simSlot >= 0) memcpy(simMesh, simSlots[simSlot], sizeof simMesh); else memset(simMesh, 0, sizeof simMesh);
}

void settingsReset(void)
{
  for (unsigned i = 0; i < COUNT(values); i++) values[i].stored = values[i].now = values[i].def;
  cardNew(); counted = true;
  memset(simSlots, 0, sizeof simSlots); storedSlot = -1; load();
}

void settingsStart(void)  // Marlin starts: everything that was not saved is gone
{
  load();
  for (int i = 0; i < 4; i++) { chop[i][0] = 4; chop[i][1] = 2; chop[i][2] = 1; }
  mounted = !marlin.noCard; placeThere = false; marlin.debug = 0;
  coldest = 170; inactive = 0; simEdges = true; stopLong();
}

//
// Commands that take long
//

typedef enum { L_NONE, L_TILT, L_PROBE, L_G26, L_M303, L_M48, L_G30, L_HOME } LONG;
static LONG what; static int step, steps, longPort, bedPid, saveIt; static uint32_t stepAt, tempAt;
static bool userStop;

static void begin(LONG w, int count, uint32_t first) { what = w; step = 0; steps = count; stepAt = NOW + first; longPort = port; userStop = false; tempAt = NOW; }

static void stopLong(void) { what = L_NONE; }
bool settingsBusy(void) { return what != L_NONE; }
bool settingsProbing(void) { return what == L_PROBE || what == L_TILT || what == L_M48 || what == L_G30 || what == L_HOME; }
void settingsM108(void) { if (marlin.deafM108) return; if (what == L_PROBE || what == L_G26 || what == L_M303) userStop = true; }  // marlin.patch

static bool onlyEmpty;  // G29 P1 C
static bool noTap(int k) { return (k == 11 && marlin.badPoint) || (k >= 20 && k < 20 + marlin.badPoints); }
static bool skips(int k) { return k % 10 == 9 || (onlyEmpty && !isnan(simMesh[k % 10][k / 10])); }  // the last column is out of reach
static float bump(int i, int j) { return 0.05f * sinf(i * 0.7f) - 0.04f * cosf(j * 0.6f); }

bool settingsTick(void)  // true: the command has ended just now
{
  if (what == L_NONE) return false;
  port = longPort;

  if (what == L_M303 && NOW - tempAt >= 2000) { char s[100]; tempAt = NOW; sprintf(s, " T:%.2f /0.00 B:%.2f /0.00 @:127 B@:0 W:?\n", marlin.nozzle, marlin.bed); all(s); }
  if (userStop)
  {
    if (what == L_PROBE) out("\nMesh only partially populated.\n\n");
    if (what == L_M303 || what == L_G26) marlin.nozzleTarget = marlin.bedTarget = 0;
    what = L_NONE; return true;
  }
  if (NOW < stepAt) return false;

  stepAt = NOW + (what == L_PROBE && marlin.tapTime ? marlin.tapTime * 1000 : 600);
  switch (what)
  {
    case L_PROBE:
      if (step > 0) { int k = step - 1; if (noTap(k)) out("Error:Probing Failed\n"); else simMesh[k % 10][k / 10] = bump(k % 10, k / 10); }
      marlin.homed = true;
      while (step < steps && skips(step)) step++;
      if (step < steps) { out("Probing mesh point %d/%d.\n", ++step, steps); return false; }
      break;
    case L_TILT:
      if (marlin.badPoint && step > 0) { out("Error:Probing Failed\n"); out(steps == 3 ? "?Error probing point. Aborting operation.\n" : "Could not complete LSF!\n"); break; }
      if (step < steps) { step++; out(steps == 3 ? "Tilting mesh (%d/3)\n" : "Tilting mesh point %d/%d\n\n", step, steps); return false; }
      for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] += 0.01f * (i / 10);  // the bed hangs to the right
      break;
    case L_G26: if (++step < steps) return false; break;
    case L_M303:
      if (++step < steps)
      {
        out(" bias: 92 d: 92 min: %.2f max: %.2f\n", marlin.nozzle - 1, marlin.nozzle + 1);
        if (step > 2) out(" Ku: 36.23 Tu: 28.12\n Classic PID\n Kp: 21.74 Ki: 1.55 Kd: 76.42\n");
        stepAt = NOW + 15000; return false;
      }
      out("PID Autotune finished! Put the last Kp, Ki and Kd constants from below into Configuration.h\n");
      out(bedPid ? "#define DEFAULT_bedKp 100.10\n#define DEFAULT_bedKi 19.20\n#define DEFAULT_bedKd 340.30\n" : "#define DEFAULT_Kp 22.22\n#define DEFAULT_Ki 1.66\n#define DEFAULT_Kd 77.77\n");
      if (saveIt) { const char * c = bedPid ? "M304" : "M301"; *value(c, 'P') = bedPid ? 100.1 : 22.22; *value(c, 'I') = bedPid ? 19.2 : 1.66; *value(c, 'D') = bedPid ? 340.3 : 77.77; }
      marlin.nozzleTarget = marlin.bedTarget = 0;
      break;
    case L_M48:
      if (step == 0) out("Positioning the probe...\n");
      if (step > 0) out("%d of %d: z: %.3f \n", step, steps, 0.001 * (step % 3));
      if (++step <= steps) return false;
      out("Finished!\nMean: 0.001000 Min: 0.000 Max: 0.002 Range: 0.002\nStandard Deviation: %.6f\n\n", marlin.probeSpread > 0 ? marlin.probeSpread : 0.000816);
      break;
    case L_G30: out("Bed X:%.2f Y:%.2f Z:%.3f\n", marlin.pos[0], marlin.pos[1], 0.02 + marlin.corner[marlin.pos[1] < 115 ? marlin.pos[0] > 115 : 3 - (marlin.pos[0] > 115)]); out("X:%.2f Y:%.2f Z:%.2f E:%.2f Count X:0 Y:0 Z:0\n", marlin.pos[0], marlin.pos[1], marlin.pos[2], marlin.pos[3]); break;
    case L_HOME: marlin.homed = true; break;
    default: break;
  }
  what = L_NONE;
  return true;
}

//
// Commands
//

static void g29(const char * l)
{
  if (has(l, 'J')) { int n = val(l, 'J', 0); begin(L_TILT, n > 1 ? n * n : 3, 1000); return; }

  int p = has(l, 'P') ? (int) val(l, 'P', 0) : -1;

  if (has(l, 'P') && simSlot < 0) { simSlot = 0; out("Default storage slot 0 selected.\n"); }
  if (has(l, 'A')) { if (meshValid()) *value("M420", 'S') = 1; }
  if (has(l, 'D')) *value("M420", 'S') = 0;

  if (p == 0) { memset(simMesh, 0, sizeof simMesh); simSlot = -1; *value("M420", 'S') = 0; out("Mesh zeroed.\n"); }
  if (p == 1)
  {
    *value("M420", 'S') = 0;
    onlyEmpty = has(l, 'C');
    if (!onlyEmpty) { for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] = NAN; out("Mesh invalidated. Probing mesh.\n"); }
    marlin.probed++; begin(L_PROBE, 100, marlin.homed ? 1000 : 6000);
  }
  if (p == 3) for (int j = 0; j < 10; j++) for (int i = 0; i < 10; i++) if (isnan(simMesh[i][j])) simMesh[i][j] = i > 0 && !isnan(simMesh[i - 1][j]) ? simMesh[i - 1][j] : 0;
  if (p == 5)
  {
    double sum = 0; int n = 0;
    for (int i = 0; i < 100; i++) if (!isnan(simMesh[i / 10][i % 10])) { sum += simMesh[i / 10][i % 10]; n++; }
    out("# of samples: %d\nMean Mesh Height: %.6f\nStandard Deviation: 0.041000\n", n, sum / n);
    if (has(l, 'C')) for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] -= sum / n;
  }
  if (p == 6) for (int i = 0; i < 100; i++) simMesh[i / 10][i % 10] += val(l, 'C', 0);

  if (has(l, 'L') || has(l, 'S'))
  {
    char k = has(l, 'L') ? 'L' : 'S'; int slot = val(l, k, simSlot);
    if (slot < 0 || slot >= SIM_SLOTS) { out("?Invalid storage slot. (0..%d)\n", SIM_SLOTS - 1); return; }
    if (marlin.eepromBad) { out("echo:Error writing to EEPROM!\n"); return; }
    if (k == 'L') memcpy(simMesh, simSlots[slot], sizeof simMesh); else memcpy(simSlots[slot], simMesh, sizeof simMesh);
    simSlot = slot;
    out(k == 'L' ? "Mesh loaded from slot %d\nDone.\n" : "Mesh saved in slot %d\nDone.\n", slot);
  }

  if (has(l, 'T'))
  {
    out("\nBed Topography Report for CSV:\n\n");
    for (int j = 9; j >= 0; j--)
      for (int i = 0; i < 10; i++)
      {
        if (isnan(simMesh[i][j])) out("NAN"); else out("%.3f", simMesh[i][j]);
        out(i < 9 ? "\t" : "\n");
      }
    out("\n");
  }
}

void settingsBaby(float z) { *value("M851", 'Z') += z; }
void settingsHomed(void) { marlin.baby = 0; if (meshValid()) *value("M420", 'S') = 1; }
static void homeFirst(void) { out("echo:Home XYZ First\n"); }
static void where(void) { out("X:%.2f Y:%.2f Z:%.2f E:%.2f Count X:0 Y:0 Z:0\n", marlin.pos[0], marlin.pos[1], marlin.pos[2], marlin.pos[3]); }

static void m919(const char * l)
{
  static const char names[] = "XYZE"; bool any = false;
  int o = val(l, 'O', 4), p = val(l, 'P', 2), s = val(l, 'S', 1);

  if (has(l, 'O') && (o < 1 || o > 15)) { out("?O out of range (1..15).\n"); return; }
  if (has(l, 'P') && (p < -3 || p > 12)) { out("?P out of range (-3..12).\n"); return; }
  if (has(l, 'S') && (s < 1 || s > 8)) { out("?S out of range (1..8).\n"); return; }
  for (int i = 0; i < 4; i++) any |= has(l, names[i]);
  if (!has(l, 'O') && !has(l, 'P') && !has(l, 'S'))
  {
    for (int i = 0; i < 4; i++) if (!any || has(l, names[i])) out("%c%s chopper .toff: %d .hend: %d .hstrt: %d\n", names[i], i == 3 ? "0" : "", chop[i][0], chop[i][1], chop[i][2]);
    return;
  }
  for (int i = 0; i < 4; i++) if (!any || has(l, names[i])) { chop[i][0] = o; chop[i][1] = p; chop[i][2] = s; }  // those that were not named get their defaults
}
int marlinChopper(int axis, int which) { return chop[axis][which]; }

static bool setValues(const char * code, const char * l)
{
  bool any = false;
  if (marlin.stubborn) return strpbrk(l + 4, "0123456789") != NULL && strpbrk(l + 4, "XYZEPRTSDBJFKLUIA") != NULL;
  for (unsigned i = 0; i < COUNT(values); i++)
    if (!strcmp(values[i].code, code) && has(l, values[i].letter)) { values[i].now = val(l, values[i].letter, 0); any = true; }
  return any;
}

// all commands that the real firmware for this printer knows: "nm firmware.elf", GcodeSuite::
static const char known[] = " 17 18 20 21 22 23 24 25 26 27 28 29 30 31 32 33 48 73 75 76 77 78 80 81 82 83 84 85 86 87 92 104 105 106 107 108 109 110 111 112 113 114 115 117 118 119 120 121 122 125 140 145 149 154 155 190 200 201 203 204 205 206 207 208 210 211 220 221 280 290 300 301 302 303 304 400 401 402 410 420 421 428 486 495 496 500 501 502 503 504 524 569 593 600 603 701 702 710 808 820 851 852 876 900 906 919 928 997 999 ";

static int percent[2] = {100, 100};  // M220, M221

bool settingsRun(const char * l, int from)
{
  char code[16]; int n = atoi(l + 1);

  port = from;
  sprintf(code, "%c%d", *l, n);

  if (*l == 'G') switch (n)
  {
    case 26: marlin.nozzleTarget = val(l, 'H', 200); marlin.bedTarget = val(l, 'B', 60); begin(L_G26, 100, 5000); return true;
    case 29: if (l[2] && l[3] && l[4]) { g29(l); return true; } return false;
    case 30: if (!marlin.homed) homeFirst(); else if (has(l, 'X') && val(l, 'X', 0) - *value("M851", 'X') > 240) out("Z Probe Past Bed\n"); else { for (int i = 0; i < 2; i++) if (has(l, "XY"[i])) marlin.pos[i] = val(l, "XY"[i], 0); *value("M420", 'S') = 0; begin(L_G30, 1, 3000); } return true;
    case 60:
      if (!has(l, 'S') && !has(l, 'D') && !placeThere) { out("No Saved Positions\n"); return true; }
      if (has(l, 'D')) { placeThere = false; out("Saved position #0: DELETED\n"); return true; }
      if (has(l, 'S')) { placeThere = true; memcpy(placeAt, marlin.pos, sizeof placeAt); }
      out("Saved position #0: X:%.2f Y:%.2f Z:%.2f E:0.00\n", placeAt[0], placeAt[1], placeAt[2]); return true;
    case 61: if (placeThere) { for (int i = 0; i < 3; i++) if (has(l, "XYZ"[i])) marlin.pos[i] = placeAt[i]; where(); } return true;
    case 42:
      if (!marlin.homed) { homeFirst(); return true; }
      if (val(l, 'I', 0) > 9 || val(l, 'J', 0) > 9) out("Error:Mesh point out of range\n");
      else { marlin.pos[0] = 20 + val(l, 'I', 0) * 200 / 9; marlin.pos[1] = 20 + val(l, 'J', 0) * 190 / 9; }
      return true;
  }
  if (*l != 'M') return false;

  char number[16]; sprintf(number, " %d ", n);
  if (!strstr(known, number) || !onBoard(code)) { out("echo:Unknown command: \"%s\"\n", l); return true; }

  switch (n)
  {
    case 500:
      if (marlin.eepromBad) { out("echo:Error writing to EEPROM!\n"); return true; }
      for (unsigned i = 0; i < COUNT(values); i++) values[i].stored = values[i].now;
      storedSlot = simSlot; marlin.saves++;
      out("echo:Settings Stored (791 bytes; crc 12345)\n");
      if (simSlot >= 0) { memcpy(simSlots[simSlot], simMesh, sizeof simMesh); out("Mesh saved in slot %d\n", simSlot); }
      return true;
    case 501:
      if (marlin.eepromBad) { out("echo:EEPROM CRC mismatch - (stored) 1 != 2 (calculated)!\n"); return true; }
      load(); out("echo:V89 stored settings retrieved (791 bytes; crc 12345)\n"); meshState();
      if (simSlot >= 0) out("Mesh %d loaded from storage.\n", simSlot);
      reportAll(true); return true;
    case 502:
      for (unsigned i = 0; i < COUNT(values); i++) values[i].now = values[i].def;
      memset(simMesh, 0, sizeof simMesh); simSlot = -1;
      out("echo:Hardcoded Default Settings Loaded\n"); return true;
    case 503: reportAll(!(has(l, 'S') && val(l, 'S', 1) == 0)); return true;
    case 420:
    {
      bool on = has(l, 'S') ? val(l, 'S', 0) != 0 : *value("M420", 'S') != 0;
      if (has(l, 'S') && !on) *value("M420", 'S') = 0;
      if (on && !meshValid()) out("echo:Invalid mesh.\n");  // then Z is left out too
      else { if (has(l, 'Z')) *value("M420", 'Z') = val(l, 'Z', 0); *value("M420", 'S') = on; }
      if (on && !*value("M420", 'S')) out("Error:Failed to enable Bed Leveling\n");
    }
      out("echo:Bed Leveling %s\n", *value("M420", 'S') ? "ON" : "OFF");
      if (*value("M420", 'Z')) out("echo:Fade Height %.4f\n", *value("M420", 'Z')); else out("echo:Fade Height OFF\n");
      return true;
    case 421:
    {
      int i = val(l, 'I', -1), j = val(l, 'J', -1);
      if (!has(l, 'I') || !has(l, 'J') || !(has(l, 'Z') || has(l, 'Q') || has(l, 'N'))) { out("Error:M421 incorrect parameter usage\n"); return true; }
      if (i < 0 || i > 9 || j < 0 || j > 9) { out("Error:Mesh point out of range\n"); return true; }
      if (has(l, 'N')) simMesh[i][j] = NAN; else if (has(l, 'Q')) simMesh[i][j] += val(l, 'Q', 0); else simMesh[i][j] = val(l, 'Z', 0);
      return true;
    }
    case 593:
      if (!l[4]) { for (int k = 0; k < (int) COUNT(reports); k++) if (!strncmp(reports[k].code, "M593", 4)) report(k, false); return true; }
      if (has(l, 'F') && val(l, 'F', 0) != 0 && val(l, 'F', 0) < 16.0) { out("?Frequency (F) must be greater than 16 or 0 to disable.\n"); return true; }
      if (has(l, 'X') || !has(l, 'Y')) setValues("M593X", l);
      if (has(l, 'Y') || !has(l, 'X')) setValues("M593Y", l);
      return true;
    case 851:
      if (has(l, 'Z') && fabs(val(l, 'Z', 0)) > 20) { out("?Z out of range (-20 to 20).\n"); return true; }
      break;
    case 205:
      if (has(l, 'J') && (val(l, 'J', 0) < 0.01 || val(l, 'J', 0) > 0.3)) { out("?J out of range (0.01 to 0.3)\n"); return true; }
      break;
    case 852: if (has(l, 'I') && fabs(val(l, 'I', 0)) > 0.1) { out("min_skew_factor: -0.1 max_skew_factor: 0.1\n"); return true; } break;
    case 206: if (setValues("M206", l)) { where(); return true; } break;
    case 428:
      if (!marlin.homed) { homeFirst(); return true; }
      {
        static const float home[3] = {243, 243, 0}; double d[3];  // X and Y have their switches at the far end
        for (int i = 0; i < 3; i++)
        {
          d[i] = home[i] - marlin.pos[i];
          if (fabs(d[i]) > 20 && i < 2) d[i] = -marlin.pos[i];
          if (fabs(d[i]) > 20) { out("Error:Too far from MIN/MAX\n"); return true; }
        }
        for (int i = 0; i < 3; i++) *value("M206", "XYZ"[i]) = d[i];
        where();
      }
      return true;
    case 569:
      if (!has(l, 'S')) { for (const char * a = "XYZE"; *a; a++) out("%c%s driver mode:\t%s\n", *a, *a == 'E' ? "0" : "", *value("M569", *a) ? "stealthChop" : "spreadCycle"); return true; }
      for (const char * a = "XYZE"; *a; a++) if (strchr(l + 5, *a)) *value("M569", *a) = val(l, 'S', 0) != 0;
      return true;
    case 906:
      if (setValues("M906", l)) return true;
      for (const char * a = "XYZE"; *a; a++) out("%c%s driver current: %.0f\n", *a, *a == 'E' ? "0" : "", *value("M906", *a));
      return true;
    case 900: if (setValues("M900", l)) return true; out("echo:Advance K=%.4f\n", *value("M900", 'K')); return true;
    case 919: m919(l); return true;
    case 302:
      if (has(l, 'S')) coldest = val(l, 'S', 170);
      else out("echo:Cold extrudes are %sabled (min temp %.0fC)\n", coldest ? "dis" : "en", coldest);
      return true;
    case 85: if (has(l, 'S')) inactive = val(l, 'S', 0); else out("Inactivity timeout %.0f s.\n", inactive); return true;
    case 211:
      if (has(l, 'S')) simEdges = val(l, 'S', 1) != 0;
      else out("  M211 S%d ; %s\n  Min:  X0.00 Y0.00 Z0.00   Max:  X240.00 Y230.00 Z300.00\n", simEdges, simEdges ? "ON" : "OFF");
      return true;
    case 220: case 221: if (has(l, 'S')) percent[n - 220] = val(l, 'S', 100); else out(n == 220 ? "echo:FR:%d%%\n" : "echo:E0 Flow: %d%%\n", percent[n - 220]); return true;
    case 48:
      if (!marlin.homed) { homeFirst(); return true; }
      out("M48 Z-Probe Repeatability Test\n"); begin(L_M48, val(l, 'P', 10), 2000); return true;
    case 119:
      out("Reporting endstop status\n");
      for (int i = 0; i < 3; i++) out("%s: %s\n", i == 0 ? "x_max" : i == 1 ? "y_max" : marlin.old ? "z_min" : "z_probe", marlin.pressed[i] ? "TRIGGERED" : "open");
      return true;
    case 20:
      if (!mounted) { out("echo:No media\n"); return true; }
      out("Begin file list\n");
      for (int i = 0; i < 3; i++) if (!card[i].gone) out(card[i].name ? "%s 123456 %s\n" : "%s 123456\n", card[i].file, card[i].name);
      out("End file list\n"); return true;
    case 21: mounted = !marlin.noCard; out(mounted ? "echo:SD card ok\n" : "echo:No SD card\n"); return true;
    case 22: if (mounted) out("echo:SD card released\n"); mounted = false; return true;
    case 30:
      for (int i = 0; mounted && i < 3; i++) if (!card[i].gone && !strcmp(card[i].file, l + 4)) { card[i].gone = true; out("File deleted:%s\n", card[i].file); return true; }
      out("Deletion failed, File: %s.\n", l + 4); return true;
    case 81: marlin.nozzleTarget = marlin.bedTarget = marlin.fan = 0; return true;
    case 111:
    {
      static const char * const word[] = {"ECHO", "INFO", "ERRORS", "DRYRUN", "COMMUNICATION"}; char s[80] = "";
      if (has(l, 'S')) marlin.debug = val(l, 'S', 0);
      for (int i = 0; i < 5; i++) if (marlin.debug >> i & 1) { if (s[0]) strcat(s, ","); strcat(s, word[i]); }
      out("echo:DEBUG:%s\n", s[0] ? s : "off"); return true;
    }
    case 122:
      out("\t\tX\tY\tZ\tE\nEnabled\t\tfalse\tfalse\tfalse\tfalse\nSet current\t580\t650\t580\t650\n");
      for (int i = 0; i < 4; i++) out("Testing %c connection... %s\n", "XYZE"[i], marlin.chipsDead >> i & 1 ? "Error: All LOW" : "OK");
      return true;
    case 504: out(marlin.eepromBad ? "echo:EEPROM CRC mismatch - (stored) 1 != 2 (calculated)!\n" : "echo:EEPROM OK\n"); return true;
    case 997: marlin.restarts++; marlinRestart(); return true;
    case 999: if (!has(l, 'S')) out("Resend: 1\n"); return true;
    case 303:
      out("PID Autotune start\n"); bedPid = val(l, 'E', 0) < 0; saveIt = has(l, 'U');
      if (bedPid) marlin.bedTarget = val(l, 'S', 70); else marlin.nozzleTarget = val(l, 'S', 150);
      begin(L_M303, val(l, 'C', 5), 15000); return true;
    case 486:
      if (has(l, 'A')) { char s[128]; snprintf(s, sizeof s, "Part %d %s\n", marlin.part, strchr(l, 'A') + 1); all(s); }
      else if (has(l, 'T')) { marlin.part = -1; marlin.partsOut = 0; }
      else if (has(l, 'S')) marlin.part = val(l, 'S', -1);
      else if (has(l, 'P')) marlin.partsOut |= 1u << (int) val(l, 'P', 0);
      else if (has(l, 'U')) marlin.partsOut &= ~(1u << (int) val(l, 'U', 0));
      else if (has(l, 'C') && marlin.part >= 0) marlin.partsOut |= 1u << marlin.part;
      return true;
    case 78:
      if (has(l, 'S')) { counted = false; return true; }
      if (!counted) { out("Stats: Prints: 0, Finished: 0, Failed: 0\nStats: Total time: 0s, Longest job: 0s\nStats: Filament used: 0.0m\n"); return true; }
      out("echo:Stats: Prints: 12, Finished: 10, Failed: 2\necho:Stats: Total time: 1d 2h 3m 4s, Longest job: 5h 6m 7s\necho:Stats: Filament used: 123.4m\n"); return true;
  }

  for (int k = 0; k < (int) COUNT(reports); k++)
  {
    if (strcmp(reports[k].code, code) || !reports[k].text[0]) continue;
    if (!setValues(code, l)) report(k, false);
    return true;
  }
  return false;  // sim_printer.c knows it, or it is quiet
}
