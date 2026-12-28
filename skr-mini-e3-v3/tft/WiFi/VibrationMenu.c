#include "Vibration.h"
#include "includes.h"
#include "Maintainer.h"
#include "PrintGuard.h"
#include "SimplePage.h"

// for the case that the Pi does not do it. It may still be alive and calculate, and only its wires to the screen are dead.
// So the first line goes to OctoPrint's plugin over the printer and its USB cable. Else it would go on with the next axis
static void freePrinter(void)
{
  storeCmd("M118 P2 vibration-check stop\n");
  storeCmd("M496\n");
  printGuardFreeHead();
}

void vibrationLoop(void)
{
  VIBRATION_INPUT in = {OS_GetTimeMs(), isPrinting() || infoHost.status != HOST_STATUS_IDLE, !isNotEmptyCmdQueue() && !isPendingCmd()};

  vibrationStep(&in);

  if (vibrationIsBusy()) LCD_WAKE();  // also behind a message box
}

void vibrationAsk(void)
{
  if (isPrinting() || infoHost.status != HOST_STATUS_IDLE)
    addToast(DIALOG_TYPE_ERROR, "Not while printing");
  else
    OPEN_MENU(menuVibration);
}

static const char * codeText(SHAPE_CODE code)
{
  switch (code)
  {
    case SHAPE_CODE_NOPLUGIN:
      return "OctoPrint lacks the plugin for this\ntest. Run the installer on the\nRaspberry Pi again.";

    case SHAPE_CODE_NOOCTO:
      return "OctoPrint is not ready.\nWait 2 minutes. If this stays,\nswitch the printer off and on.";

    case SHAPE_CODE_NOPRINTER:
      return "The Raspberry Pi does not reach the\nprinter. Check the USB cable, then\nswitch the printer off and on.";

    case SHAPE_CODE_NOSENSOR:
      return "The sensor on the head is silent.\nSwitch the printer off and check\nthe sensor's cable and plug.";

    case SHAPE_CODE_HOT:
      return "The printer is still hot.\nSwitch the heaters off, wait until\nit is cold, then try again.";

    case SHAPE_CODE_PRINTING:
      return "A print is running.\nWait until it has ended,\nthen try again.";

    case SHAPE_CODE_UNCLEAR:
      return "The result is not clear.\nCheck that belts, head and sensor\nare tight, then try again.";

    case SHAPE_CODE_LOST:
      return "The sensor's data had gaps.\nCheck its cable, close OctoPrint's\nweb page, then try again.";

    case SHAPE_CODE_PRINTER:
      return "The printer reported a problem.\nSwitch it off and on, then try again.";

    default:
      return "Something went wrong. Try again.\nIf it happens again, switch the\nprinter off and on.";
  }
}

// before a test. Returns "true" if it can start
static bool askText(char * text)
{
  const SHAPE_INFO * shape = &wifiInfo->shape;

  switch (wifiLinkShapeLink())
  {
    case SHAPE_LINK_WAIT:
      strcpy(text, "One moment, please");
      return false;

    case SHAPE_LINK_STARTING:
      strcpy(text, "The Wi-Fi part is starting,\nplease wait");
      return false;

    case SHAPE_LINK_SILENT:
      strcpy(text, "The Wi-Fi part is not answering.\nIt measures the vibrations, so the\ntest is not possible now.");
      return false;

    case SHAPE_LINK_OLD:
      strcpy(text, "The program on the Raspberry Pi is\ntoo old for this test. Run the new\ninstaller on it.");
      return false;

    default:
      break;
  }

  if (shape->state == SHAPE_NONE)
  {
    strcpy(text, codeText(shape->code));
    return false;
  }

  strcpy(text, "\tIs the bed empty?\nThe head shakes and gets loud,\nabout 7 minutes. Stay nearby.\nThen corners print cleaner.\n");

  if (shape->x && shape->y)
    sprintf(strchr(text, '\0'), "Now set: X %u.%u Hz, Y %u.%u Hz", shape->x / 10, shape->x % 10, shape->y / 10, shape->y % 10);
  else
    strcat(text, "Not measured yet.");

  return true;
}

static void runText(char * text)
{
  const SHAPE_INFO * shape = &wifiInfo->shape;
  const char * what;

  if (vibrationState() == VIBRATION_STOPPING)
  {
    strcpy(text, "\tStopping, please wait\nIf the head is going to its start\nposition, it gets there first.");
    return;
  }

  if (vibrationState() == VIBRATION_STARTING)
  {
    strcpy(text, "\tOne moment, please\nThe test begins.\nKeep your hands away.");
    return;
  }

  if (vibrationInDoubt())
  {
    strcpy(text, "\tPlease wait\nThe Wi-Fi part is not answering.\nThe printer may still shake.\nPress Stop, or wait.");
    return;
  }

  switch (shape->state)
  {
    case SHAPE_HOMING:   what = "Going to the start position"; break;
    case SHAPE_SHAKING:  what = (shape->axis == 'Y') ? "Shaking front and back" : "Shaking left and right"; break;
    case SHAPE_THINKING: what = "Calculating"; break;
    default:             what = "Saving"; break;
  }

  sprintf(text, "%s\n\t%u %%\nKeep your hands away.\nDo not switch off.", what, shape->percent);
}

static void endText(char * text)
{
  const VIBRATION_RESULT * result = vibrationEnd();

  switch (result->end)
  {
    case VIBRATION_END_DONE:
      sprintf(text, "\tX %u.%u Hz\n\tY %u.%u Hz\nMeasured and saved.\n%s",
              result->x / 10, result->x % 10, result->y / 10, result->y % 10,
              result->code == SHAPE_CODE_NOQUICK ? "The short check before a print will\noften be unsure on this printer."
                                                 : "Corners print cleaner from now on.");
      break;

    case VIBRATION_END_STOPPED:
      strcpy(text, result->late ? "\tStopped\nIt was almost done, so the printer\nmay have new values.\nPlease do the test again."
                                : "\tStopped\nNothing was changed.");
      break;

    case VIBRATION_END_FAILED:
      strcpy(text, codeText(result->code));

      if (result->code == SHAPE_CODE_HOT)
        sprintf(strchr(text, '\0'), "\nNozzle %d C, bed %d C", heatGetCurrentTemp(NOZZLE0), heatGetCurrentTemp(BED));
      break;

    case VIBRATION_END_NOSTART:
      strcpy(text, "The test did not begin.\nTry again.");
      break;

    case VIBRATION_END_INTERRUPTED:
      strcpy(text, "The Wi-Fi part has restarted, so the\ntest was ended. Wait 2 minutes,\nthen try again.");
      break;

    case VIBRATION_END_SILENT:
      strcpy(text, "The Wi-Fi part is not answering, so\nthe test was ended. Switch the\nprinter off and on, then try again.");
      break;
  }
}

static bool pageIsInStack(void)
{
  for (uint8_t i = 0; i <= infoMenu.cur; i++)
    if (infoMenu.menu[i] == menuVibration) return true;

  return false;
}

void menuVibration(void)
{
  static const char * const askButtons[] = {"Start", "Back"};
  static const char * const waitButtons[] = {NULL, "Back"};
  static const char * const stopButton[] = {"Stop"};
  static const char * const endButtons[] = {"Done", "Again"};

  const char * const * shown = NULL;
  bool first = true;
  char text[200];

  if (!maintainerAllowed(menuVibration)) return;

  vibrationOpen(freePrinter);

  while (MENU_IS(menuVibration))
  {
    VIBRATION_STATE state = vibrationState();
    const char * const * buttons;

    if (state == VIBRATION_CLOSED)
    {
      CLOSE_MENU();
      break;
    }

    if (state == VIBRATION_ASK)
    {
      buttons = askText(text) ? askButtons : waitButtons;
    }
    else if (state == VIBRATION_ENDED)
    {
      endText(text);
      buttons = endButtons;
    }
    else
    {
      runText(text);
      buttons = (state == VIBRATION_STOPPING) ? NULL : stopButton;
    }

    if (first || buttons != shown)
    {
      pageOpen("Vibration test", buttons, buttons == NULL ? 0 : buttons == stopButton ? 1 : 2, NULL);
      shown = buttons;
      first = false;
    }

    pageSetText(text);

    switch (pageGetKey())
    {
      case PAGE_BUTTON_0:
        if (buttons == askButtons)
        {
          vibrationStart();
        }
        else if (buttons == stopButton)
        {
          vibrationStop();
        }
        else if (buttons == endButtons)
        {
          vibrationClose();
          CLOSE_MENU();
        }
        break;

      case PAGE_BUTTON_1:
        if (state == VIBRATION_ENDED)
        {
          vibrationAgain();
        }
        else if (state == VIBRATION_ASK)
        {
          vibrationClose();
          CLOSE_MENU();
        }
        break;

      default:
        break;
    }

    loopProcess();
  }

  if (!pageIsInStack()) vibrationClose();  // another page took its place
}
