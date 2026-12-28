#include "PrintGuard.h"
#include "includes.h"
#include "ui_glue.h"
#include "ui_kit.h"
#include "ui_prefs.h"
#include "ui_printer.h"

static uint32_t tempTime = 0;
static bool tempKnown = false;

static bool stopping = false;
static bool parkPending = false;     // a forced stop waits for the answer to M496
static uint32_t parkTime = 0;
static bool shaken = false;          // a vibration check has moved X and Y behind Marlin's back
static float shakenE = 0;            // position of the filament at that time

static int16_t ownNozzle = -1;       // last targets the own print has sent, -1: none yet
static int16_t ownBed = -1;
static uint8_t axesSent = 0;         // one bit for X, Y and Z

static int16_t pausedNozzle = 0;
static int16_t pausedBed = 0;
static bool pausePending = false;    // commands from before the pause are still in the queue
static bool resuming = false;
static bool longMotorTime = false;

static bool refusing = false;        // a print from the Pi was refused, the own print waits
static bool sendDisconnect = false;
static bool disconnectDone = false;
static uint32_t disconnectTime = 0;

static uint32_t workTime = 0;        // when the printer last moved or was busy
static bool workKnown = false;

static float lastPos[TOTAL_AXIS];
static uint32_t posTime = 0;
static uint32_t stillTime = 0;       // how long the print from the Pi has not moved
static bool posKnown = false;
static bool stuckAsked = false;      // the question about the print that stands still is about the one that runs now

static bool queueIsDone(void)
{
  return !isNotEmptyCmdQueue() && !isPendingCmd();
}

void printGuardTempSeen(void)
{
  tempTime = OS_GetTimeMs();
  tempKnown = true;
}

bool printGuardTempIsFresh(void)
{
  return infoHost.connected && tempKnown && OS_GetTimeMs() - tempTime < TEMP_FRESH_MS;
}

void printGuardBusySeen(void)
{
  workTime = OS_GetTimeMs();
  workKnown = true;
}

bool printGuardPrinterWorks(void)
{
  return workKnown && OS_GetTimeMs() - workTime < WORKING_MS;
}

//
// "Is it still printing?"
//

static void endStuckPrint(void)
{
  bool same = stuckAsked && isPrintingFromRemoteHost() && !stopping;

  stuckAsked = false;
  if (same) abortPrint();
}

static void waitForStuck(void) { stuckAsked = false; }

// it goes on, or it has ended: an answer now could end the next print
static void forgetStuck(void)
{
  stillTime = 0;
  if (!stuckAsked) return;

  stuckAsked = false;
  uiAskDrop(endStuckPrint);
}

void printGuardRemoteStarted(void)
{
  forgetStuck();
  longMotorTime = false;  // OctoPrint's script sets its own time
}

//
// Stop
//

void printGuardStopBegin(void)
{
  stopping = true;
  forgetStuck();  // no question about a dead host while it is being stopped
}

bool printGuardStops(void) { return stopping; }

void printGuardStopEnd(void)
{
  stopping = false;
  uiStopOver();
}

void printGuardForceStop(void)
{
  bool remote = isPrintingFromRemoteHost();
  bool printerBusy = !queueIsDone();

  setPrintAbort();

  if (remote)
  {
    parkPending = true;
    parkTime = OS_GetTimeMs();
    mustStoreCmd("M118 P2 A1 action:cancel\n");  // OctoPrint stops on this even without its plugin
    mustStoreCmd("M104 S0\n");
    mustStoreCmd("M140 S0\n");
    mustStoreCmd("M107\n");
    mustStoreCmd("M84 S%d\n", uiMotorSeconds());  // OctoPrint's start script has set a long time
    mustStoreCmd("M496\n");                      // it may have died in the middle of a vibration check, see below
  }

  if (remote && !printerBusy)
  {
    popupReminder(DIALOG_TYPE_ALERT, "Print stopped", "The Wi-Fi part does not answer any more.");
  }
  else
  {
    popupReminder(DIALOG_TYPE_ALERT, "Print stopped", "The printer still finishes its last step.");
  }
}

// The vibration test has moved X and Y and set their direction pins behind Marlin's back. Marlin writes these pins again
// only when a move goes another way than the last one before the test, so go a little to and fro. Else the first moves by
// hand could go the wrong way, up to the frame: Marlin does not ask for homing before a move, only before parking (G27).
// That is what M84 is for. G4: a move that comes right behind M496 could get lost
void printGuardFreeHead(void)
{
  mustStoreCmd("G4 P100\n");
  mustStoreCmd("G91\n");
  mustStoreCmd("G1 X0.4 Y0.4 F600\n");
  mustStoreCmd("G1 X-0.4 Y-0.4 F600\n");
  mustStoreCmd("G90\n");
  mustStoreCmd("M84 X Y\n");
}

void printGuardStopAnswer(bool shaking)
{
  bool wanted = parkPending && OS_GetTimeMs() - parkTime < PARK_WAIT_MS;

  parkPending = false;

  if (!wanted) return;

  if (shaking || shaken)
    printGuardFreeHead();
  else
    mustStoreCmd("G27 P2\n");  // lift and park. Marlin refuses this if it is not homed

  shaken = false;
}

void printGuardCheckSeen(void)
{
  shaken = true;
  shakenE = coordinateGetAxisActual(E_AXIS);
}

bool printGuardForeignEnd(void)
{
  return isPrintingFromTFT() && !stopping;
}

//
// Position of the own print
//

void printGuardStarted(void)
{
  axesSent = 0;
  ownNozzle = ownBed = -1;
}

void printGuardOwnGcode(uint16_t code)
{
  if (code >= 27 && code <= 30)  // park, home, probe: the nozzle is somewhere else now, only the next moves tell where
    axesSent = 0;
}

void printGuardAxisSent(uint8_t axis)
{
  if (axis <= Z_AXIS && !coordinateGetRelative())
    axesSent |= 1 << axis;
}

bool printGuardPositionKnown(void)
{
  return coordinateIsKnown() && axesSent == (1 << X_AXIS | 1 << Y_AXIS | 1 << Z_AXIS);
}

//
// Pause and resume
//

static void rememberTargets(void)
{
  // a temperature report may still show the old target right after a new one was sent
  pausedNozzle = (ownNozzle >= 0) ? ownNozzle : heatGetTargetTemp(heatGetCurrentHotend());
  pausedBed = (ownBed >= 0) ? ownBed : heatGetTargetTemp(BED);
}

// Marlin's own changes (heaters off after 10 minutes) and those from the Pi do not come through here
void printGuardOwnTarget(uint8_t index, int16_t temp)
{
  if (!isPrintingFromTFT()) return;

  if (index == BED)
    ownBed = temp;
  else if (index == heatGetCurrentHotend())
    ownNozzle = temp;

  if (!isPaused() && !refusing) return;
  if (temp == 0 && isPaused() && !pausePending) return;  // switched off by hand during a pause: resume heats again

  if (index == BED)
    pausedBed = temp;
  else if (index == heatGetCurrentHotend())
    pausedNozzle = temp;
}

void printGuardPausedTargets(int16_t * nozzle, int16_t * bed)
{
  *nozzle = pausedNozzle;
  *bed = pausedBed;
}

void printGuardPaused(void)
{
  rememberTargets();
  pausePending = true;

  // without this Marlin releases X and Y after 2 minutes and the print could shift
  mustStoreCmd("M84 S%d\n", PAUSE_MOTOR_SEC);
  longMotorTime = true;
}

bool printGuardReheat(void)
{
  uint8_t nozzle = heatGetCurrentHotend();
  bool nozzleLow = pausedNozzle > 0 && (heatGetTargetTemp(nozzle) != pausedNozzle || heatGetCurrentTemp(nozzle) < pausedNozzle - NOZZLE_TEMP_LAG);
  bool bedLow = pausedBed > 0 && (heatGetTargetTemp(BED) != pausedBed || heatGetCurrentTemp(BED) < pausedBed - NOZZLE_TEMP_LAG);

  pausePending = false;
  resuming = true;

  if (nozzleLow || bedLow)
  {
    // the printer itself must wait, otherwise the moves behind these commands would start cold
    SET_BIT_OFF(infoSettings.general_settings, INDEX_EMULATED_M109_M190);

    if (pausedBed > 0) mustStoreCmd("M140 S%d\n", pausedBed);
    if (pausedNozzle > 0) mustStoreCmd("M104 S%d\n", pausedNozzle);
    if (pausedBed > 0) mustStoreCmd("M190 S%d\n", pausedBed);
    if (pausedNozzle > 0) mustStoreCmd("M109 S%d\n", pausedNozzle);

    addToast(DIALOG_TYPE_INFO, "Heating again, please wait");
  }

  bool canExtrude = pausedNozzle > infoSettings.min_ext_temp || heatGetCurrentTemp(nozzle) > infoSettings.min_ext_temp;

  pausedNozzle = pausedBed = 0;

  return canExtrude;
}

bool printGuardHolds(void)
{
  return resuming || refusing || stopping;
}

//
// Prints from the Pi
//

void printGuardRefuseRemotePrint(void)
{
  infoHost.status = HOST_STATUS_IDLE;

  if (!refusing && !isPaused())
    rememberTargets();

  refusing = sendDisconnect = true;
  disconnectDone = false;
  longMotorTime = true;  // OctoPrint's scripts change this time

  popupReminder(DIALOG_TYPE_ALERT, "Printer is in use", "A print from Wi-Fi was\nstopped. This print goes on.\nSend the other one later.");
}

// OctoPrint may have run its start script and sent the first lines of its file
static void repairOwnPrint(void)
{
  COORDINATE at;
  bool relative = coordinateGetRelative();
  bool relativeE = coordinateGetRelativeExtruder();

  coordinateGetAll(&at);

  if (isPaused())  // resume heats again
  {
    mustStoreCmd("M84 S%d\n", PAUSE_MOTOR_SEC);
  }
  else
  {
    mustStoreCmd("M140 S%d\n", pausedBed);
    mustStoreCmd("M104 S%d\n", pausedNozzle);
    printGuardReheat();
  }

  if (printGuardPositionKnown())  // during a pause this is the parking position, or the last point before an M0
  {
    mustStoreCmd("G90\n");
    mustStoreCmd("G1 X%.3f Y%.3f F%d\n", at.axis[X_AXIS], at.axis[Y_AXIS], infoSettings.pause_feedrate[FEEDRATE_XY]);
    mustStoreCmd("G1 Z%.3f F%d\n", at.axis[Z_AXIS], infoSettings.pause_feedrate[FEEDRATE_Z]);
  }

  mustStoreCmd("G92 E%.5f\n", at.axis[E_AXIS]);
  mustStoreCmd("G1 F%d\n", at.feedrate);

  mustStoreCmd(relative ? "G91\n" : "G90\n");
  mustStoreCmd(relativeE ? "M83\n" : "M82\n");
}

static void checkRefusal(void)
{
  // the cancel action would make OctoPrint run its cancel script (heaters off, park) in the middle of the own print
  if (sendDisconnect && storeCmd("M118 P2 A1 action:disconnect\n"))
    sendDisconnect = false;

  if (!refusing) return;

  if (!isPrintingFromTFT())  // stopped meanwhile, this has cleared the queue
  {
    refusing = false;
    sendDisconnect = true;
  }
  else if (sendDisconnect || !queueIsDone())
  {
    return;
  }
  else if (!disconnectDone)
  {
    disconnectDone = true;
    disconnectTime = OS_GetTimeMs();
  }
  else if (OS_GetTimeMs() - disconnectTime >= REFUSE_WAIT_MS)
  {
    refusing = false;
    repairOwnPrint();
  }
}

void printGuardPositionSeen(void)
{
  uint32_t now = OS_GetTimeMs();
  bool inTime = posKnown && now - posTime <= STILL_MAX_GAP_MS;
  bool moved = false;

  for (uint8_t i = 0; i < TOTAL_AXIS; i++)
  {
    float pos = coordinateGetAxisActual(i);

    if (pos != lastPos[i]) moved = true;
    lastPos[i] = pos;
  }

  if (ABS(coordinateGetAxisActual(E_AXIS) - shakenE) > 1)  // it prints, so it has homed after the check
    shaken = false;

  bool heating = heatGetCurrentTemp(NOZZLE0) < heatGetTargetTemp(NOZZLE0) - 10 || heatGetCurrentTemp(BED) < heatGetTargetTemp(BED) - 5;

  if (moved && inTime)
    printGuardBusySeen();

  if (moved || heating || isPaused() || !isPrintingFromRemoteHost())
    forgetStuck();
  else if (inTime)
    stillTime += now - posTime;

  posTime = now;
  posKnown = true;
}

static void checkRemotePrint(void)
{
  static uint32_t lastQuery = 0;

  if (!isPrintingFromRemoteHost() || stopping)
  {
    forgetStuck();
    return;
  }

  // the Printing menu asks for the position itself, other menus do not
  if (OS_GetTimeMs() - posTime >= 5000 && OS_GetTimeMs() - lastQuery >= 5000)
  {
    lastQuery = OS_GetTimeMs();
    coordinateQuery(MS_TO_SEC(2000));
  }

  if (stillTime >= STILL_TIMEOUT_MS)
  {
    stillTime = 0;  // ask again after the same time
    stuckAsked = true;
    uiAskLater(&(UI_ASK) {"Is it still printing?", "The printer has not moved for 5 minutes. The Wi-Fi part may have stopped. End this print?",
                          "End print", NULL, "Wait", UI_REDBUTTON, I_WARN_38}, endStuckPrint, waitForStuck);
  }
}

void printGuardLoop(void)
{
  if (pausePending && queueIsDone())
    pausePending = false;

  if (resuming && (!isPrinting() || queueIsDone()))
    resuming = false;

  // a wizard with a job: the person then turns a screw or pushes paper, longer than the 2 minutes after which Marlin releases the motors
  bool wizard = uiWizardOpen();

  if (wizard && uiJobRuns() && !isPrinting() && !longMotorTime && storeCmd("M84 S%d\n", PAUSE_MOTOR_SEC))
    longMotorTime = true;

  if (longMotorTime && !refusing && !wizard && (!isPrinting() || !isPaused()) && storeCmd("M84 S%d\n", uiMotorSeconds()))
    longMotorTime = false;

  checkRefusal();
  checkRemotePrint();
}
