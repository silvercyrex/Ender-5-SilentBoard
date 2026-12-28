// Which page is open, and which one may open
#include "ui_pages.h"
#include "includes.h"
#include "Maintainer.h"
#include "ui_kit.h"
#include "ui_printer.h"

static const struct { void (* page)(void); const char * title; uint8_t level; char rule; } pages[PAGE_COUNT] = {
  #define X(name, title, level, rule, pack) [PAGE_##name] = {page_##name, title, level, rule},
    #include "ui_pagelist.inc"
  #undef X
};

static bool printing(void) { return isPrinting() || infoHost.status != HOST_STATUS_IDLE; }

bool uiShows(uint8_t page) { return page < PAGE_COUNT && infoMenu.menu[infoMenu.cur] == pages[page].page; }

bool uiInStack(uint8_t page)
{
  for (uint8_t i = 0; i <= infoMenu.cur; i++)
    if (infoMenu.menu[i] == pages[page].page) return true;

  return false;
}

void uiOpen(uint8_t page)
{
  if (page < PAGE_COUNT && !uiShows(page) && infoMenu.cur < MAX_MENU_DEPTH - 3) OPEN_MENU(pages[page].page);  // R42, with room for a question and a keyboard
}

const char * uiPageTitle(uint8_t page) { return pages[page].title; }

static bool forHelper(uint8_t page) { return pages[page].level > 0 || page == PAGE_HELPER; }  // the question comes at the door, not one page later

bool uiHelperPage(void)
{
  for (uint8_t i = 0; i < PAGE_COUNT; i++)
    if (infoMenu.menu[infoMenu.cur] == pages[i].page) return forHelper(i);

  return false;
}

void uiGoHome(void)
{
  infoMenu.cur = 0;
  if (isPrinting()) OPEN_MENU(page_PRINT);
}

void uiPageCheck(void)
{
  if (isPrinting()) return;

  for (uint8_t i = 0; i < PAGE_COUNT; i++)
    if (pages[i].rule == 'o' && i != PAGE_PRINT && uiShows(i)) { CLOSE_MENU(); return; }  // PRINT closes itself, it tells how it ended
}

bool uiMayOpen(uint8_t page)
{
  char rule = pages[page].rule;

  // HOME is the lowest page and cannot close
  if (page == PAGE_HOME)
  {
    if (!isPrinting()) return true;
    uiGoHome();
    return false;
  }

  if (page == PAGE_OFF && uiInStack(PAGE_PROBLEM)) return true;  // E8 in a print: PAGE_OFF ends it, after its question

  if ((rule == 'n' && printing()) || (rule == 'o' && !isPrinting()) || (rule == 'p' && printing() && !isPaused()))
  {
    CLOSE_MENU();
    if (rule == 'n') uiNotice(I_INFO_28, C_SUN, "Not while printing");
    return false;
  }

  return !forHelper(page) || maintainerAllowed(pages[page].page);
}

//
// Eight tiles that open other pages
//

static const UI_TILE * hub;
static uint8_t hubId;

static void hubPaint(void)
{
  uiHead(1, pages[hubId].title, true);

  for (uint8_t i = 0; i < 8; i++)
  {
    UI_KIND off = (pages[hub[i].page].rule == 'n' && printing()) ? UI_OFF : 0;

    uiButton(2 + i, 16 + 114 * (i % 4), 56 + 129 * (i / 4), 106, 119, UI_PANEL | UI_COLUMN | off, hub[i].icon, F_SMALL_B, pages[hub[i].page].title);
  }
}

static void hubTap(uint8_t id, UI_EVENT event)
{
  if (id == 1) CLOSE_MENU(); else uiOpen(hub[id - 2].page);
}

static void hubTick(void) { UI_WATCH(printing(), 0, 56, LCD_WIDTH, LCD_HEIGHT - 56); }

void uiHub(uint8_t page, const UI_TILE * tiles)
{
  static const UI_PAGE p = {hubPaint, hubTap, hubTick};

  if (!uiMayOpen(page)) return;

  hub = tiles;
  hubId = page;
  uiRun(&p);
}
