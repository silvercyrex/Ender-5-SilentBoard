#include "TurnOff.h"
#include "includes.h"
#include "PrintGuard.h"
#include "SimplePage.h"

static void readInput(TURN_OFF_INPUT * in)
{
  in->now = OS_GetTimeMs();
  in->printing = isPrinting() || infoHost.status != HOST_STATUS_IDLE;
  in->tempKnown = printGuardTempIsFresh();
  in->nozzle = heatGetCurrentTemp(NOZZLE0);
  in->heating = in->tempKnown && (heatGetTargetTemp(NOZZLE0) > 0 || heatGetTargetTemp(BED) > 0);
  in->working = printGuardPrinterWorks();
}

static bool fanOn = false;

static void heatersOff(void)
{
  storeCmd("M104 S0\n");
  storeCmd("M140 S0\n");
  fanOn = storeCmd("M106 S255\n");  // the part fan cools the nozzle too
}

// a fan that somebody else has switched on stays on
static void fanOff(void)
{
  if (fanOn) storeCmd("M107\n");
  fanOn = false;
}

static void refuse(void)
{
  if (!isPrinting() && printGuardPrinterWorks())
  {
    popupReminder(DIALOG_TYPE_ALERT, "Not possible now", "The printer is still working.\nWait until it has ended,\nthen try again.");
  }
  else
  {
    popupReminder(DIALOG_TYPE_ALERT, "Not possible now", "A print is running.\nStop it, or wait until it\nhas ended.");
  }
}

static void begin(void)
{
  TURN_OFF_INPUT in;

  readInput(&in);

  if (turnOffStart(&in, heatersOff) == TURN_OFF_REFUSED)
    refuse();
  else
    OPEN_MENU(menuTurnOff);
}

void turnOffAsk(void)
{
  TURN_OFF_INPUT in;

  readInput(&in);

  if (in.printing)
    refuse();
  else
    popupDialog(DIALOG_TYPE_QUESTION, "Turn off", "Turn off the printer?\nThen wait until the screen\nsays that it is safe.",
                "Turn off", "Back", begin, NULL, NULL);
}

void menuTurnOff(void)
{
  static const char * const cancelButton[] = {"Do not turn off"};
  static const char * const backButton[] = {"Back"};

  TURN_OFF_STATE shown = TURN_OFF_NONE;
  bool first = true;
  char text[120];

  while (MENU_IS(menuTurnOff))
  {
    TURN_OFF_INPUT in;

    readInput(&in);

    TURN_OFF_STATE state = turnOffStep(&in);

    if (state == TURN_OFF_NONE || state == TURN_OFF_REFUSED)
    {
      CLOSE_MENU();
      fanOff();
      if (state == TURN_OFF_REFUSED) refuse();
      turnOffCancel();
      return;
    }

    if (first || state != shown)
    {
      if (state == TURN_OFF_ASKING) fanOff();

      if (state == TURN_OFF_CHECKING || state == TURN_OFF_COOLING || state == TURN_OFF_BLIND)
        pageOpen("Turn off", cancelButton, 1, NULL);
      else
        pageOpen("Turn off", backButton, (state == TURN_OFF_DONE) ? 1 : 0, NULL);

      first = false;
      shown = state;
      LCD_WAKE();
    }

    switch (state)
    {
      case TURN_OFF_CHECKING:
        coordinateQuery(MS_TO_SEC(2000));
        strcpy(text, "\tPlease wait\nDo not switch off yet.\nIs the printer still working?");
        break;

      case TURN_OFF_COOLING:
        sprintf(text, "\tCooling, please wait\nDo not switch off yet.\nNozzle: %d C, waiting for %d C", in.nozzle, TURN_OFF_TEMP);
        break;

      case TURN_OFF_BLIND:
        sprintf(text, "\tCooling, please wait\nDo not switch off yet.\nThe temperature is not known.\nReady in %u minutes",
                (turnOffSecondsLeft(in.now) + 59) / 60);
        break;

      case TURN_OFF_ASKING:
        strcpy(text, "\tPlease wait\nDo not switch off yet.\nThe Wi-Fi part is told to stop.");
        break;

      case TURN_OFF_WAITING:
        sprintf(text, "\tPlease wait\nDo not switch off yet.\nThe Wi-Fi part is stopping.\nReady in %u seconds", turnOffSecondsLeft(in.now));
        break;

      default:
        strcpy(text, "\tYou can switch off now\nUse the switch on the printer.");
        break;
    }

    pageSetText(text);

    if (pageGetKey() == PAGE_BUTTON_0 && state != TURN_OFF_ASKING && state != TURN_OFF_WAITING)
    {
      fanOff();
      turnOffCancel();
      CLOSE_MENU();
      return;
    }

    loopProcess();
  }

  if (isPrinting())  // a print from the Pi has started and opened its own screen
  {
    fanOff();
    turnOffCancel();
  }
}
