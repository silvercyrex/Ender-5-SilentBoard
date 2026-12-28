#include "Maintainer.h"
#include "includes.h"
#include "ui_kit.h"
#include "ui_pages.h"

static bool allowed = false;
static void (* wantedMenu)(void) = NULL;

const UI_ASK uiAskHelper = {"This part is for your helper", "Wrong values can damage the printer.", "Continue", NULL, "Back", UI_PANEL, I_WARN_38};

static void openWanted(void)
{
  allowed = true;
  OPEN_MENU(wantedMenu);
}

bool maintainerAllowed(void (* menu)(void))
{
  if (allowed) return true;

  wantedMenu = menu;
  CLOSE_MENU();

  uiAskLater(&uiAskHelper, openWanted, NULL);
  loopPopup();  // open it now, without showing the page below for a moment

  return false;
}

bool maintainerIsOpen(void) { return allowed; }

void maintainerLoop(void)
{
  if (uiShows(PAGE_HOME) || uiShows(PAGE_MORE) || uiShows(PAGE_PRINT) || uiShows(PAGE_WARM) || uiShows(PAGE_PAUSED) || uiShows(PAGE_DONE))
    allowed = false;
}
