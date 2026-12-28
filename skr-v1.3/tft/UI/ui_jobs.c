// One job at a time: several commands, one after the other, with Stop in each of them. See design/parts/4.md, 4.11
#include "ui_printer.h"
#include "includes.h"
#include "PrintGuard.h"
#include "ui_inside.h"
#include "ui_kit.h"
#include "ui_pages.h"

#define ANSWER_MS  30000  // an answer or "busy" at least this often
#define AGAIN_MS   2000   // M108 that comes before the command has begun would be lost, so again and again
#define STUCK_MS   20000  // Stop was pressed, and the end does not come
#define STUCK_MS2  60000  // ... while something runs that cannot be stopped

typedef enum { P_NEXT, P_FRONT, P_SEND, P_RUNS, P_MORE, P_BREAK } PHASE;

static const UI_JOB * job = NULL;
static PHASE phase;
static uint8_t step;
static char command[CMD_MAX_SIZE - 1];
static bool stopping, failed, broken, half;       // broken: M496 was answered. half: the command said itself that it did not finish
static uint32_t started, stopTime, sentTime, askTime;

static uint32_t now(void) { return OS_GetTimeMs(); }
static bool starts(const char * s, const char * with) { return strncmp(s, with, strlen(with)) == 0; }

bool uiJobRuns(void)          { return job != NULL; }
bool uiJobStopping(void)      { return job && stopping; }
const char * uiJobCommand(void) { return job && phase >= P_RUNS ? command : ""; }

//
// What stops which command. Everything that is not in this list ends by itself, and the next one is held back
//

typedef enum { BY_NOTHING, BY_M410, BY_M108, BY_M496 } STOPBY;

static STOPBY stopBy(void)
{
  static const char * const waiting[] = {"G29 P1", "G26", "M303", "M109", "M190"};

  if (job->stop == UI_STOP_NEXT || job->stop == UI_STOP_NEVER) return BY_NOTHING;
  if (starts(command, "M495")) return phase == P_MORE ? BY_M496 : BY_NOTHING;  // until its "ok" it homes
  if (uiCommandMayBreak(command)) return uiMarkWaits(UI_MARK_JOB) ? BY_M410 : BY_NOTHING;  // the mark is sent when M400 has ended: then a G28 of OctoPrint may run

  for (uint8_t i = 0; i < COUNT(waiting); i++) if (starts(command, waiting[i])) return BY_M108;

  return BY_NOTHING;
}

const char * uiJobStopText(void)
{
  if (!job || stopBy() != BY_NOTHING) return "One moment, please.";
  if (starts(command, "G28") || starts(command, "M495")) return "It finds its start first. Then it stops.";
  return "It finishes this step first.";
}

//
// The page
//

enum { WORK_EMERGENCY = 1, WORK_STOP };

static struct { uint16_t bar; char text[40]; } shown;

static void look(void)
{
  uint32_t s = (now() - started) / 1000;

  shown.bar = job->permille ? MIN(job->permille(), 1000) : 0;
  shown.text[0] = '\0';

  if (job->progress) job->progress(shown.text, sizeof(shown.text));
  else if (!job->permille) snprintf(shown.text, sizeof(shown.text), "Running for %lu:%02lu", (unsigned long) (s / 60), (unsigned long) (s % 60));
  else if (shown.bar >= 50 && s >= 20)
  {
    uint32_t left = s * (1000 - shown.bar) / shown.bar;

    if (left > 60) snprintf(shown.text, sizeof(shown.text), "About %lu\xC2\xA0min left", (unsigned long) (left + 59) / 60);
    else strcpy(shown.text, "Less than a minute left");
  }
}

static void workPaint(void)
{
  if (!job) return;

  uiHead(UI_NONE, stopping ? "Stopping" : job->title, false);

  const char * text = stopping ? uiJobStopText() : job->text;

  if (job->draw)
  {
    job->draw();
    uiTextBox(238, 84, 226, 29, 4, UI_LEFT, F_BIG, C_TEXT, text);
    uiText(238, 214, 226, UI_LEFT | UI_TABULAR, F_BODY_B, C_TEXT, shown.text);
  }
  else
  {
    uiTextBox(16, 92, 448, 30, 3, UI_LEFT, F_BIG, C_TEXT, text);
    uiText(16, 186, 448, UI_LEFT | UI_TABULAR, F_BODY_B, C_TEXT, shown.text);
    if (job->permille) uiBar(16, 204, 448, 16, shown.bar, C_SUN);
  }

  uiButton(WORK_EMERGENCY, 16, 240, 220, 64, UI_PANEL, I_NONE, F_BIG_B, "Emergency stop");
  if (!stopping && job->stop != UI_STOP_NEVER) uiButton(WORK_STOP, 336, 240, 128, 64, UI_PANEL, I_STOP_28, F_BIG_B, "Stop");
}

static void emergency(void) { sendEmergencyCmd("M112\n"); }

static void workTap(uint8_t id, UI_EVENT event)
{
  static const UI_ASK ask = {"Stop everything now?", "The printer must be switched off and on afterwards.", "Stop now", NULL, "Back", UI_REDBUTTON, I_WARN_38};

  if (!job) return;
  if (id == WORK_STOP) { uiJobStop(); return; }

  if (uiAsk(&ask) == UI_ASK_LEFT)
    emergency();
}

static void workTick(void)
{
  static uint32_t last = 0;
  static bool was = false;

  LCD_WAKE();
  if (!job) return;

  if (was != stopping) { was = stopping; uiDirtyAll(); }
  if (now() - last < 250) return;

  uint16_t bar = shown.bar;
  char text[sizeof(shown.text)];

  last = now();
  strcpy(text, shown.text);
  look();
  if (bar != shown.bar || strcmp(text, shown.text) != 0) uiDirty(16, job->draw ? 56 : 160, 448, job->draw ? 180 : 64);
}

static void workMenu(void)
{
  static const UI_PAGE p = {workPaint, workTap, workTick};

  if (!job || !job->title) { CLOSE_MENU(); return; }
  uiRun(&p);
}

static void closePage(void)
{
  int8_t i = infoMenu.cur;

  while (i > 0 && infoMenu.menu[i] != workMenu) i--;
  if (i <= 0) return;

  for (; i < infoMenu.cur; i++) infoMenu.menu[i] = infoMenu.menu[i + 1];
  infoMenu.cur--;
}

//
// The engine
//

bool uiJobStart(const UI_JOB * j)
{
  if (job || uiHalted() || !infoHost.connected || (isPrinting() && !isPaused()) || printGuardStops() || uiSaveState() == UI_SAVE_RUNS) return false;
  if (j->title && infoMenu.cur >= MAX_MENU_DEPTH - 3) return false;

  job = j;
  phase = P_NEXT;
  step = 0;
  command[0] = '\0';
  stopping = failed = false;
  started = now();
  look();
  if (j->title) OPEN_MENU(workMenu);
  return true;
}

static void emergencyStuck(void) { if (uiJobStopping()) emergency(); }  // the answer may come after the end

static void finish(uint8_t how)
{
  const UI_JOB * j = job;

  uiAskDrop(emergencyStuck);

  uiMarkForget(UI_MARK_JOB);
  closePage();
  job = NULL;  // before end(), so that end() may start the next one
  if (j->end) j->end(how);
}

void uiJobStop(void)
{
  if (!job || stopping || job->stop == UI_STOP_NEVER) return;

  stopping = true;
  stopTime = askTime = now();
  sentTime = stopTime - AGAIN_MS;  // at once
}

void uiJobOver(uint8_t how) { if (job) finish(how); }

static void fail(void)
{
  failed = true;
  if (stopping) return;

  stopping = true;  // the command may go on for minutes
  stopTime = askTime = now();
  sentTime = stopTime - AGAIN_MS;
}

void uiJobFail(void) { if (job) fail(); }

bool uiJobLine(const char * line)
{
  if (!job || phase < P_RUNS) return false;

  if (phase == P_BREAK && (starts(line, "Resonance Test aborted") || strstr(line, "Resonance Test to abort"))) broken = true;
  if (starts(line, "Mesh only partially")) half = true;

  bool good = !job->line || job->line(line);

  if (starts(line, "Error:"))
  {
    if (job->line && good) return true;
    fail();
    return false;  // with its text on the screen
  }

  if (!good) fail();
  return true;
}

static void askStuck(void)
{
  static const UI_ASK ask = {"It does not stop", "Use the emergency stop, or switch the printer off.", "Emergency stop", NULL, "Wait", UI_REDBUTTON, I_WARN_38};

  uiAskLater(&ask, emergencyStuck, NULL);
}

// what is sent again and again until the command ends
static void stopRound(void)
{
  STOPBY by = stopBy();

  if (now() - askTime >= (by == BY_NOTHING ? STUCK_MS2 : STUCK_MS))
  {
    askTime = now();
    askStuck();
  }

  if (now() - sentTime < AGAIN_MS || by == BY_NOTHING) return;

  sentTime = now();
  if (by == BY_M410) sendEmergencyCmd("M410\n");
  if (by == BY_M108) sendEmergencyCmd("M108\n");
}

static bool notMine(const char * gcode)  // which commands stay in the queue
{
  return !starts(gcode, command) && strcmp(gcode, "M400\n") != 0 && !starts(gcode, "M118 P1 ui ");
}

void uiJobTask(void)
{
  if (!job) return;
  if (uiHalted()) { finish(UI_END_HALTED); return; }  // nothing is sent any more

  switch (phase)
  {
    case P_NEXT:
    {
      if (failed || stopping) { finish(failed ? UI_END_FAILED : UI_END_STOPPED); return; }

      const char * next = job->next(step);

      if (failed) { finish(UI_END_FAILED); return; }
      if (!next) { finish(UI_END_DONE); return; }
      strncpy_no_pad(command, next, sizeof(command));
      phase = P_SEND;
      if (uiCommandMayBreak(command) && uiMark(UI_MARK_JOB)) phase = P_FRONT;
      else if (uiCommandMayBreak(command)) phase = P_NEXT;  // no place in the queue, asks again
      break;
    }

    case P_FRONT:  // N11: a G28 of OctoPrint may still run in front of our move, and Stop would send M410 into it. So the move waits
      if (failed || stopping) { uiMarkForget(UI_MARK_JOB); finish(failed ? UI_END_FAILED : UI_END_STOPPED); return; }
      if (!uiMarkOpen(UI_MARK_JOB)) phase = P_SEND;
      else if (uiQuiet() >= ANSWER_MS) { uiShowProblem(8, ""); finish(UI_END_FAILED); }
      break;

    case P_SEND:
      if (failed || stopping) { finish(failed ? UI_END_FAILED : UI_END_STOPPED); return; }
      if (uiFree() < 3) break;

      half = false;
      storeCmd("%s\n", command);
      uiSentNote(command);
      if (starts(command, "G0") || starts(command, "G1") || starts(command, "G42")) storeCmd("M400\n");  // "ok" comes when the move begins
      uiMark(UI_MARK_JOB);
      phase = P_RUNS;
      break;

    case P_RUNS:
      if (!uiMarkOpen(UI_MARK_JOB))
      {
        if (starts(command, "G29 P1") && !half) uiMapWhole();
        phase = (job->more && !failed && job->more()) ? P_MORE : P_NEXT;
        step++;
        break;
      }

      if (stopping)
      {
        char line[sizeof(command) + 1];

        sprintf(line, "%s\n", command);
        if (isEnqueuedCmd(line))  // not even sent yet
        {
          keepCmds(notMine);
          finish(failed ? UI_END_FAILED : UI_END_STOPPED);
          return;
        }
        stopRound();
      }

      if (uiQuiet() >= ANSWER_MS)
      {
        if (printGuardTempIsFresh()) uiTell(I_WARN_38, "That did not work", "The printer did not answer this command.");
        else uiShowProblem(8, "");
        finish(UI_END_FAILED);
      }
      break;

    case P_MORE:
      if (stopping && starts(command, "M495"))
      {
        if (uiFree() == 0) break;
        broken = false;
        storeCmd("M496\n");
        sentTime = now();
        phase = P_BREAK;
      }
      else if (stopping || !job->more()) phase = P_NEXT;
      break;

    case P_BREAK:
      if (broken) phase = P_NEXT;
      else if (now() - sentTime >= ANSWER_MS)
      {
        uiShowProblem(8, "");
        finish(UI_END_FAILED);
      }
      break;
  }
}
