#include "Maintainer.h"
#include "includes.h"

static bool allowed = false;
static void (* wantedMenu)(void) = NULL;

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

  popupDialog(DIALOG_TYPE_QUESTION, "Settings", "These settings are for the\nperson who maintains the\nprinter. Continue?",
              "Continue", "Back", openWanted, NULL, NULL);
  loopPopup();  // draw it now, without showing the menu below for a moment

  return false;
}

void maintainerLoop(void)
{
  if (MENU_IS(menuStatus) || MENU_IS(menuMain) || MENU_IS(menuPrinting) || MENU_IS(menuMore))
    allowed = false;
}
