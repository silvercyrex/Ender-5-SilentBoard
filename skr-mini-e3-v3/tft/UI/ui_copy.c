// Settings on the stick, factory values and the zero place. See design/parts/6.md, 6.9, and 3.6
#include "ui_printer.h"
#include "includes.h"
#include "ff.h"
#include "ui_inside.h"
#include "ui_kit.h"

#define COPY_FILE USB_ROOT_DIR "/printer-settings.gcode"
#define COPY_OLD  USB_ROOT_DIR "/printer-settings-old.gcode"
#define COPY_NEW  USB_ROOT_DIR "/printer-settings.new"  // gets its name when it is whole: a power cut leaves the last one as it was
#define COPY_HEAD "; Ender 5 settings, "

extern char uiMachine[32];  // ui_glue.c, name of the printer with its board, from M115

typedef struct { FIL file; uint8_t lines; bool bad; } WRITE;  // only while it is needed, a FIL is big

static UI_COPY state = UI_COPY_IDLE;
static WRITE * out = NULL;
static int32_t * want = NULL;   // the values of the file
static bool reading = false;
static char from[32];

static bool starts(const char * s, const char * with) { return strncmp(s, with, strlen(with)) == 0; }

UI_COPY uiCopyState(void) { return state; }
const char * uiCopyFrom(void) { return from; }

void uiCopyForget(void)
{
  free(want);
  want = NULL;
  if (state != UI_COPY_RUNS) state = UI_COPY_IDLE;
}

static bool begin(void)
{
  if (state == UI_COPY_RUNS || uiJobRuns() || isPrinting() || uiHalted()) return false;

  uiCopyForget();
  if (mountUSBDisk()) return true;

  state = UI_COPY_NOSTICK;
  return false;
}

//
// Printer -> stick
//

static void putLine(const char * text)
{
  UINT n = strlen(text), done = 0;

  if (f_write(&out->file, text, n, &done) != FR_OK || done != n) out->bad = true;
}

void uiCopyWrite(void)
{
  if (!begin()) return;

  state = UI_COPY_BAD;
  if (uiFree() < 2) return;

  out = malloc(sizeof(WRITE));
  if (!out) return;

  if (f_open(&out->file, COPY_NEW, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) { free(out); out = NULL; return; }

  out->lines = 0;
  out->bad = false;
  putLine(COPY_HEAD);
  putLine(uiMachine);
  putLine("\n");

  storeCmd("M503 S0\n");
  uiMark(UI_MARK_COPY);
  state = UI_COPY_RUNS;
}

void uiCopyLine(const char * line)
{
  if (!out) return;

  while (*line == ' ') line++;
  if ((line[0] != 'M' && line[0] != 'G') || line[1] < '0' || line[1] > '9') return;  // "Mesh ...", "Unified ..."

  putLine("  ");
  putLine(line);
  if (!strchr(line, '\n')) putLine("\n");
  if (out->lines < 255) out->lines++;
}

static void writeEnd(bool answered)
{
  bool good = answered && !out->bad && out->lines >= 10;

  if (f_close(&out->file) != FR_OK) good = false;
  free(out);
  out = NULL;

  if (good)
  {
    if (f_file_exists(COPY_FILE))
    {
      f_unlink(COPY_OLD);
      good = f_rename(COPY_FILE, COPY_OLD) == FR_OK;
    }
    if (good) good = f_rename(COPY_NEW, COPY_FILE) == FR_OK;
  }
  else f_unlink(COPY_NEW);

  state = good ? UI_COPY_GOOD : UI_COPY_BAD;
}

//
// Stick -> list. N2: no line of the file is ever sent, commands are made from the table within its limits
//

void uiCopyRead(void)
{
  if (!begin()) return;
  if (!f_file_exists(COPY_FILE)) { state = UI_COPY_NOFILE; return; }

  state = UI_COPY_BAD;
  if (uiFree() < 2) return;

  want = malloc(UI_ROW_COUNT * sizeof(int32_t));
  if (!want) return;

  storeCmd("M503\n");  // what the printer has now
  uiMark(UI_MARK_COPY);
  reading = true;
  state = UI_COPY_RUNS;
}

static void readFile(void)
{
  FIL f;
  UINT n;
  char part[64], line[128];
  uint8_t len = 0;
  bool first = true, any = false;

  reading = false;
  state = UI_COPY_BAD;
  from[0] = '\0';
  for (uint8_t i = 0; i < UI_ROW_COUNT; i++) want[i] = UI_UNKNOWN;

  if (f_open(&f, COPY_FILE, FA_OPEN_EXISTING | FA_READ) != FR_OK) { free(want); want = NULL; return; }

  uiTakeInto(want);

  while (f_read(&f, part, sizeof(part), &n) == FR_OK && n)
  {
    for (UINT i = 0; i < n; i++)
    {
      if (part[i] != '\n' && part[i] != '\r')
      {
        if (len < sizeof(line) - 1) line[len++] = part[i];
        if (part[i] != '\0') continue;
      }

      line[len] = '\0';
      len = 0;
      if (first && starts(line, COPY_HEAD)) strncpy_no_pad(from, line + strlen(COPY_HEAD), sizeof(from));
      first = false;
      any |= uiTakeLine(line);
    }
  }

  line[len] = '\0';
  any |= uiTakeLine(line);  // the last line may have no end

  uiTakeInto(NULL);
  f_close(&f);
  if (any) state = UI_COPY_GOOD;
}

UI_COPYROW uiCopyRow(uint8_t row)
{
  const char * c = uiRows[row].code;
  bool motor = starts(c, "M906") || starts(c, "=M569");

  if (!want || want[row] == UI_UNKNOWN || want[row] == uiValue[row] || uiValue[row] == UI_UNKNOWN) return UI_COPY_SAME;
  if ((c[0] != 'M' && !motor) || (uiRows[row].flags & F_LOCKED) || starts(c, "M420 S") || starts(c, "M211")) return UI_COPY_SAME;  // the map is not in the file
  if (motor && from[0] && strcmp(from, uiMachine) != 0) return UI_COPY_MOTOR;

  return uiAllowed(row, want[row]) ? UI_COPY_SEND : UI_COPY_OUTSIDE;
}

uint8_t uiCopyCount(UI_COPYROW what)
{
  uint8_t n = 0;

  for (uint8_t i = 0; i < UI_ROW_COUNT; i++) n += uiCopyRow(i) == what;
  return n;
}

void uiCopyTask(void)
{
  if (state != UI_COPY_RUNS) return;

  bool open = uiMarkOpen(UI_MARK_COPY);

  if (open && uiQuiet() < 10000 && !uiHalted()) return;

  uiMarkForget(UI_MARK_COPY);
  if (out) writeEnd(!open);
  else if (reading && !open) readFile();
  else { reading = false; state = UI_COPY_BAD; }
}

//
// The jobs
//

static char command[64];  // the one that next() gives back
static uint8_t row, total, done;
static bool lastSent;

static uint16_t loadBar(void) { return total ? done * 1000 / total : 0; }
static void loadText(char * text, uint8_t size) { snprintf(text, size, "%u of %u", MIN(done + 1, total), total); }

static const char * loadNext(uint8_t step)
{
  for (; row < UI_ROW_COUNT; row++)
  {
    if (uiCopyRow(row) != UI_COPY_SEND) continue;

    done++;
    uiCommand(command, row, want[row]);
    uiValue[row] = want[row];  // the values that go together with it are made from this list
    return command;
  }

  if (lastSent) return NULL;
  lastSent = true;
  return "M503";  // what it has really taken
}

static void loadEnd(uint8_t how)
{
  uiCopyForget();
  if (how == UI_END_DONE) uiNotice(I_CHECK_28, C_ICE, "Loaded. Not saved yet");
}

bool uiCopyLoad(void)
{
  static const UI_JOB job = {"Loading the copy", "The values go to the printer.", loadNext, NULL, NULL, loadEnd, loadBar, UI_STOP_NEXT, loadText};

  if (!want || state != UI_COPY_GOOD) return false;

  row = done = 0;
  lastSent = false;
  total = uiCopyCount(UI_COPY_SEND);
  return uiJobStart(&job);
}

// M502 sets the nozzle height to the value in the program, and the map in use to nothing. Both are put back
static int32_t keptX, keptY, keptZ, keptOn;
static int8_t keptSlot;
static bool jobGood, tooFar;

static const char * factoryNext(uint8_t step)
{
  uint8_t x = uiRow("M851 X"), y = uiRow("M851 Y"), z = uiRow("M851 Z");

  switch (step)
  {
    case 0: return "M503";
    case 1:
      keptX = uiValue[x]; keptY = uiValue[y]; keptZ = uiValue[z];
      keptOn = uiValue[uiRow("M420 S")];
      keptSlot = uiMeshSlot();
      if (keptX == UI_UNKNOWN || keptY == UI_UNKNOWN || keptZ == UI_UNKNOWN) return NULL;  // without them nothing is changed
      jobGood = true;
      return "M502";
    case 2:
      uiCommandXyz(command, "M851", (const int32_t []) {keptX, keptY, keptZ});
      return command;
    case 3:
      if (keptSlot < 0) return "M420 S0";
      snprintf(command, sizeof(command), "G29 L%d", keptSlot);
      return command;
    case 4: return keptOn == 1 && keptSlot >= 0 ? "M420 S1" : "M420 S0";
    case 5: return "M503";
    default: return NULL;
  }
}

static void factoryEnd(uint8_t how)
{
  if (how == UI_END_DONE && jobGood) uiNotice(I_CHECK_28, C_ICE, "Factory values. Not saved yet");
  else if (how == UI_END_DONE || how == UI_END_FAILED) uiTell(I_WARN_38, "That did not work", jobGood ? "Look at the nozzle height before the next print." : "The printer did not tell its values. Nothing was changed.");
}

static void forget(const char * code)  // so that an old value is not taken for the answer
{
  char name[8];

  for (char a = 'X'; a <= 'Z'; a++)
  {
    sprintf(name, "%s %c", code, a);
    uiValue[uiRow(name)] = UI_UNKNOWN;
  }
}

bool uiFactory(void)
{
  // no Stop: between M502 and M851 the nozzle height would be a wrong one. It takes a second
  static const UI_JOB job = {"Factory values", "One moment.", factoryNext, NULL, NULL, factoryEnd, NULL, UI_STOP_NEVER, NULL};

  jobGood = false;
  if (!uiJobStart(&job)) return false;
  forget("M851");
  return true;
}

static bool zeroLine(const char * line)
{
  if (starts(line, "Error:Too far")) { tooFar = true; return true; }
  return !starts(line, "Error:");
}

static const char * zeroNext(uint8_t step)
{
  uint8_t x = uiRow("M206 X"), y = uiRow("M206 Y"), z = uiRow("M206 Z");

  switch (step)
  {
    case 0: return "M206";
    case 1:
      keptX = uiValue[x]; keptY = uiValue[y]; keptZ = uiValue[z];
      if (keptX == UI_UNKNOWN || keptY == UI_UNKNOWN || keptZ == UI_UNKNOWN) return NULL;
      jobGood = true;
      return "M428";
    case 2: return "M206";
    case 3:
      // M428 takes the height of the bed too, but the nozzle height has its own page. So Z always gets its old value back
      if (!uiAllowed(x, uiValue[x]) || !uiAllowed(y, uiValue[y])) tooFar = true;
      uiCommandXyz(command, "M206", (const int32_t []) {tooFar ? keptX : uiValue[x], tooFar ? keptY : uiValue[y], keptZ});
      return command;
    case 4: return "M206";
    default: return NULL;
  }
}

static void zeroEnd(uint8_t how)
{
  if (how == UI_END_DONE && tooFar) uiTell(I_WARN_38, "This is too far", "The head must stand within 2 mm of the place.");
  else if (how == UI_END_DONE && jobGood) uiNotice(I_CHECK_28, C_ICE, "This is zero now. Not saved yet");
  else if (how == UI_END_DONE || how == UI_END_FAILED) uiTell(I_WARN_38, "That did not work", "The zero place is as before.");
}

bool uiZeroHere(void)
{
  static const UI_JOB job = {"Set zero here", "One moment.", zeroNext, zeroLine, NULL, zeroEnd, NULL, UI_STOP_NEVER, NULL};

  if (!uiHomed()) { uiNotice(I_INFO_28, C_SUN, "Home first"); return false; }

  jobGood = tooFar = false;
  if (!uiJobStart(&job)) return false;
  forget("M206");
  return true;
}
