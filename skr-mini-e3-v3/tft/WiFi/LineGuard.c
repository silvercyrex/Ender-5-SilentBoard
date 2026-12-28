#include "LineGuard.h"
#include "includes.h"
#include "ui_kit.h"
#include "ui_printer.h"

#define PAST      20      // kept lines. More than "Lines at once" can have on the way
#define LONGEST   80      // Marlin takes 95 characters, with number and sum
#define ASK_MS    3000    // so long without "ok" or "busy": ask. While a command runs, "busy" comes every 2 s
#define MARK_MS   10000
#define DEAD_MS   15000
#define END_MS    300000  // the nozzle stands on the print: heaters off
#define TELL_MS   600000

static CMD past[PAST];

static struct  // together, that makes the program smaller
{
  uint32_t number;  // of the last line
  uint32_t wanted;  // the printer has asked for this line
  uint32_t far;     // ... but it is far from ours. Once can be damaged digits
  uint32_t unknown; // it did not know this one
  uint32_t signTime, goodTime, markTime, markStep, toldTime;
  uint8_t asks;     // ... and the "ok" that belongs to it has not come yet. ODD: it has said two different numbers
  bool repairs;     // an "ok" does not count until the mark "@<number>" has come back: then everything before it has been done
  bool known;       // the printer has the last line
  bool counts;      // it has taken one of our lines since it began to count
} g;

enum { ASKS_NOT, ASKS, ASKS_ODD };

static void put(uint32_t n, const char * gcode)
{
  char text[CMD_MAX_SIZE + 20];

  sprintf(text, "N%lu %.*s", (unsigned long) n, (int) strcspn(gcode, "\r\n"), gcode);
  sprintf(strchr(text, '\0'), "*%u\n", getCmdChecksum(text));
  Serial_Put(SERIAL_PORT, text);
}

static void next(const char * gcode)
{
  char * to = past[++g.number % PAST];

  strncpy_no_pad(to, gcode, CMD_MAX_SIZE);
  g.known = false;
  put(g.number, to);
}

void lineSend(char * gcode, bool hadNumber)
{
  if (hadNumber) gcode[strcspn(gcode, "*\n")] = '\n';
  if (strncmp(gcode, "M110", 4) == 0) gcode = "M105\n";  // a file or a person sets the number: it is ours, the printer would ask for old lines again

  // too long for a number, or Marlin would drop a part of it and the sum would be wrong. Without a number it takes everything.
  // "M110" in a text: with a number Marlin would take it for the command
  if (!infoHost.connected || strlen(gcode) > LONGEST || strpbrk(gcode, ";\\") || strstr(gcode, "M110"))
    Serial_Put(SERIAL_PORT, gcode);
  else
    next(gcode);
}

// The printer has said which line it wants
static void repair(void)
{
  uint32_t now = OS_GetTimeMs();
  bool far = g.number + 1 - g.wanted > PAST || (g.counts && g.wanted == 1);  // it, or the screen, has started again and counts from another number

  // a number that is damaged and believed would let a command run twice: ask again at once
  if (g.asks == ASKS_ODD || (far && g.far != g.wanted))
  {
    g.asks = ASKS_NOT;
    g.far = g.wanted;
    g.signTime = now - ASK_MS;
    return;
  }

  g.asks = ASKS_NOT;

  if (g.wanted == g.number + 1)  // it has everything. The command still runs, or its "ok" got lost
  {
    bool again = g.known;

    g.known = true;
    g.goodTime = now;
    uiPrinterLine("ok\n");  // for a job this is a sign of life
    if (!again) return;     // it may come in a moment, or "busy"
  }
  else
  {
    if (far)
    {
      uiPrinterAgain();  // nobody has seen its "start"
      put(g.number - 1, "M110");
      g.wanted = g.number;
    }

    for (; g.wanted <= g.number; g.wanted++) put(g.wanted, past[g.wanted % PAST]);

    if (g.unknown != g.number && (g.toldTime == 0 || now - g.toldTime >= TELL_MS))
    {
      g.toldTime = now;
      uiMessage(UI_FROM_SCREEN, "A line to the printer was sent again");
    }
  }

  if (g.repairs && now - g.markTime < g.markStep) return;  // the mark waits in the printer. Not too many of them, its queue is short

  CMD mark;

  g.repairs = true;
  g.markTime = now;
  g.markStep *= 2;
  sprintf(mark, "M118 P1 @%lu\n", (unsigned long) g.number + 1);
  next(mark);
}

bool lineAnswer(char * line)
{
  uint32_t now = OS_GetTimeMs();
  const char * last = strstr(line, "Last Line: ");

  if (last || strncmp(line, "Resend:", 7) == 0)  // both say it, so one of them may get lost
  {
    uint32_t wanted = last ? strtol(last + 11, NULL, 10) + 1 : strtol(line + 7, NULL, 10);

    g.asks = (g.asks && wanted != g.wanted) ? ASKS_ODD : ASKS;
    g.wanted = wanted;
    return true;
  }

  if (line[0] == '@' && g.repairs)
  {
    if (strtol(line + 1, NULL, 10) == g.number)
    {
      g.repairs = false;
      infoHost.tx_count = 1;  // only the "ok" of the mark is still open
      infoHost.tx_slots = 0;
    }

    return true;
  }

  if (strncmp(line, "ok", 2) != 0)
  {
    const char * unknown = strstr(line, "Unknown command: \"");

    if (unknown && !strchr("GMT", unknown[18]) && g.unknown != g.number)  // our line has lost its "N". Only once: it may be a real one
    {
      g.wanted = g.unknown = g.number;
      g.asks = ASKS;
      return true;
    }

    if (g.known && strstr(line, "busy:")) g.signTime = g.goodTime = now;  // else it can be a command of OctoPrint, and ours is lost
    return false;
  }

  if (g.asks)
  {
    repair();
    return true;
  }

  if (!g.repairs)
  {
    g.signTime = g.goodTime = now;
    g.markStep = MARK_MS;
    g.counts = true;
    return false;
  }

  if (line[2] != ' ') return true;

  memmove(line, line + 3, strlen(line + 2));  // "ok T:20 ...": the temperatures count
  return false;
}

void lineHeatersOff(void)
{
  Serial_Put(SERIAL_PORT, "\nM104 S0\nM140 S0\n");  // without a number: it takes them if only the way back is broken
  clearCmdQueue();
  uiTarget(NOZZLE0, 0);  // when it answers again
  uiTarget(BED, 0);
}

void lineTask(void)
{
  uint32_t now = OS_GetTimeMs();

  if (uiHalted()) g.asks = g.repairs = false;  // the "ok" after M999 is not for a repair

  if (uiHalted() || (infoHost.tx_count == 0 && !g.repairs))
  {
    g.signTime = g.goodTime = now;
    return;
  }

  if (now - g.goodTime >= END_MS && isPrintingFromTFT())
  {
    uiPrintLost("The printer did not answer for 5\xC2\xA0minutes. The nozzle may stand on the object.");
    lineHeatersOff();
  }

  if (now - g.signTime < ASK_MS) return;

  // a number that is always wrong: the printer says which one it wants, also while a command runs, and does nothing.
  // The line end in front finishes a line that has lost its own
  g.signTime = now;
  Serial_Put(SERIAL_PORT, "\nN99999999\n");
}

bool lineRepairs(void) { return g.repairs; }
bool lineDead(void)    { return OS_GetTimeMs() - g.goodTime >= DEAD_MS; }

void lineForget(bool (* keep)(const char * gcode))
{
  for (uint8_t i = 0; i < PAST; i++)
    if (!keep || !keep(past[i])) strcpy(past[i], "M105");

  g.markTime = OS_GetTimeMs() - (g.markStep = MARK_MS);  // the mark may be one of them: the next question brings a new one
}

void lineReset(void)
{
  g.asks = g.repairs = g.counts = false;
  g.number = 0;
  g.markStep = MARK_MS;
}
