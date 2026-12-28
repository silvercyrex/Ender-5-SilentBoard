#include "Vibration.h"
#include <stddef.h>

static VIBRATION_STATE state = VIBRATION_CLOSED;
static VIBRATION_RESULT result;
static uint32_t stopTime = 0;    // when Stop was pressed
static uint32_t freeTime = 0;    // when the screen stopped the printer itself
static uint32_t doubtTime = 0;   // since when the Pi does not know the running test
static bool late = false;        // see VIBRATION_RESULT
static bool stopPressed = false;
static bool freed = false;
static bool inDoubt = false;
static void (* freePrinterCb)(void) = NULL;

void vibrationOpen(void (* freePrinter)(void))
{
  freePrinterCb = freePrinter;

  if (state != VIBRATION_CLOSED) return;  // a message box was on top

  state = VIBRATION_ASK;
  late = false;
  wifiLinkShapeWatch(true);
}

void vibrationClose(void)
{
  if (vibrationIsBusy() && !wifiLinkShapeStopping()) wifiLinkShapeStop();

  state = VIBRATION_CLOSED;
  stopPressed = inDoubt = false;
  wifiLinkShapeWatch(false);
}

void vibrationStart(void)
{
  if (state != VIBRATION_ASK) return;

  state = VIBRATION_STARTING;
  late = false;
  wifiLinkShapeStart();
}

void vibrationStop(void)
{
  if (state == VIBRATION_STARTING || state == VIBRATION_RUNNING) stopPressed = true;
}

void vibrationAgain(void)
{
  if (state == VIBRATION_ENDED) state = VIBRATION_ASK;
}

static bool isLate(void)
{
  return wifiInfo->shape.state == SHAPE_SAVING || (wifiInfo->shape.state == SHAPE_THINKING && wifiInfo->shape.axis == 'Y');
}

static void endWith(VIBRATION_END end)
{
  inDoubt = false;
  result = (VIBRATION_RESULT){end, wifiInfo->shape.code, wifiInfo->shape.x, wifiInfo->shape.y, late};
  state = VIBRATION_ENDED;
}

static void freePrinter(uint32_t now)
{
  freed = true;
  freeTime = now;
  freePrinterCb();
}

// the Pi told that nothing runs any more
static void endAsTold(uint32_t now)
{
  switch (wifiInfo->shape.state)
  {
    case SHAPE_DONE:    endWith(VIBRATION_END_DONE); break;
    case SHAPE_FAILED:  endWith(VIBRATION_END_FAILED); break;

    case SHAPE_STOPPED:
      late = false;  // the Pi never says this after it has begun to change values
      endWith(VIBRATION_END_STOPPED);
      break;

    default:  // it has forgotten the test. The printer may still shake, and nobody else ends that now
      freePrinter(now);
      if (!wifiLinkShapeStopping()) wifiLinkShapeStop();  // OctoPrint may only be slow, and go on with the next axis later
      endWith(state == VIBRATION_STOPPING ? VIBRATION_END_STOPPED : VIBRATION_END_INTERRUPTED);
      break;
  }
}

VIBRATION_STATE vibrationStep(const VIBRATION_INPUT * in)
{
  if (state == VIBRATION_CLOSED) return state;

  // a print from the Pi goes first. The Pi ends the test, its print may need the motors now
  if (in->printing)
  {
    vibrationClose();
    return state;
  }

  bool answers = wifiLinkShapeLink() == SHAPE_LINK_OK;
  bool runs = wifiLinkShapeRuns();

  if (runs && isLate()) late = true;

  if (stopPressed)
  {
    stopPressed = false;
    stopTime = in->now;
    freed = false;
    state = VIBRATION_STOPPING;
    wifiLinkShapeStop();
    return state;
  }

  switch (state)
  {
    case VIBRATION_ASK:
      if (answers && runs) state = VIBRATION_RUNNING;  // it was started somewhere else
      break;

    case VIBRATION_STARTING:
      if (wifiLinkShapeStarting()) break;

      if (runs)
      {
        state = VIBRATION_RUNNING;
      }
      else if (answers && wifiInfo->shape.state == SHAPE_FAILED)
      {
        endWith(VIBRATION_END_FAILED);
      }
      else
      {
        endWith(!answers ? VIBRATION_END_SILENT : wifiInfo->shape.state == SHAPE_NONE ? VIBRATION_END_FAILED : VIBRATION_END_NOSTART);
        wifiLinkShapeStop();  // START may have arrived all the same, and the Pi may have restarted after that
        freePrinter(in->now);
      }
      break;

    case VIBRATION_RUNNING:
      if (wifiLinkShapeSilence() >= VIBRATION_SILENT_MS)
      {
        wifiLinkShapeStop();
        freePrinter(in->now);
        endWith(VIBRATION_END_SILENT);
      }
      else if (runs)
      {
        inDoubt = false;
      }
      else if (wifiInfo->shape.state >= SHAPE_DONE)
      {
        endAsTold(in->now);
      }
      else if (!inDoubt)
      {
        inDoubt = true;
        doubtTime = in->now;
      }
      else if (in->now - doubtTime >= VIBRATION_DOUBT_MS)
      {
        endAsTold(in->now);
      }
      break;

    case VIBRATION_STOPPING:
      if (!wifiLinkShapeStopping() && !runs)
      {
        endAsTold(in->now);
      }
      else if (!freed)
      {
        uint32_t waited = in->now - stopTime;

        if (waited >= VIBRATION_PATIENT_MS || (waited >= VIBRATION_ANSWER_MS && (!runs || wifiLinkShapeSilence() >= VIBRATION_ANSWER_MS)))
          freePrinter(in->now);
      }
      else if ((in->now - freeTime >= 1000 && in->queueEmpty) || in->now - freeTime >= VIBRATION_FREE_MS)
      {
        endWith(VIBRATION_END_STOPPED);
      }
      break;

    case VIBRATION_ENDED:
      if (answers && runs && !wifiLinkShapeStopping()) state = VIBRATION_RUNNING;  // it goes on all the same, so Stop is needed
      break;

    default:
      break;
  }

  return state;
}

VIBRATION_STATE vibrationState(void)
{
  return state;
}

bool vibrationInDoubt(void)
{
  return inDoubt || wifiLinkShapeLink() != SHAPE_LINK_OK;
}

bool vibrationIsBusy(void)
{
  return state == VIBRATION_STARTING || state == VIBRATION_RUNNING || state == VIBRATION_STOPPING;
}

const VIBRATION_RESULT * vibrationEnd(void)
{
  return &result;
}
