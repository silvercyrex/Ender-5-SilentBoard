// The names that BTT's backend wants from its old menus, and the start of the screen. See design/parts/8.md
#include "ui_glue.h"
#include "includes.h"
#include "GPIO_Init.h"
#include "boot.h"
#include "Maintainer.h"
#include "PrintGuard.h"
#include "Vibration.h"
#include "WiFiPort.h"
#include "Pictures.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_printer.h"
#include "ui_store.h"
#include "ui_inside.h"

//
// Start
//

static char badLine[60];
static uint8_t badCount = 0;

void uiConfigProblem(const char * line)
{
  if (badCount == 0) strncpy_no_pad(badLine, line, sizeof(badLine));
  if (badCount < 255) badCount++;
}

static uint32_t fileSum(const char * path)
{ // to see if config.ini is another one than the last time. 0: no file
  FIL f;
  UINT n;
  uint8_t buf[256];
  uint32_t sum = 2166136261u;

  if (f_open(&f, path, FA_OPEN_EXISTING | FA_READ) != FR_OK) return 0;

  while (f_read(&f, buf, sizeof(buf), &n) == FR_OK && n)
    for (UINT i = 0; i < n; i++) sum = (sum ^ buf[i]) * 16777619u;

  f_close(&f);
  return sum ? sum : 1;
}

#define GET_FULL_PATH(to, root, name) snprintf(to, sizeof(to), "%s/%s", root, name)

static void renameFile(const char * from, const char * to)
{
  if (!f_file_exists(from)) return;
  if (f_file_exists(to)) f_unlink(to);
  f_rename(from, to);
}

// the loader of the screen installs the .bin file at every start as long as it has this name
static void renameFirmware(const char * root)
{
  char from[100], to[100];

  GET_FULL_PATH(from, root, FILE_ADMIN_MODE);
  if (f_file_exists(from)) return;

  GET_FULL_PATH(from, root, FIRMWARE_NAME ".bin");
  GET_FULL_PATH(to, root, FIRMWARE_NAME ".CUR");
  renameFile(from, to);

  GET_FULL_PATH(from, root, FIRMWARE_NAME_SHORT ".NEW");
  GET_FULL_PATH(to, root, FIRMWARE_NAME ".bin");
  renameFile(from, to);
}

// a file "reset.txt" on the card brings back our normal values and asks for the touch calibration
static void resetByFile(const char * root)
{
  char path[100], done[100];

  GET_FULL_PATH(path, root, TFT_RESET_FILE);
  GET_FULL_PATH(done, root, TFT_RESET_FILE ".DONE");
  if (!f_file_exists(path)) return;

  initSettings();
  LCD_RefreshDirection(infoSettings.rotated_ui);
  TS_Calibrate();
  storePara();
  renameFile(path, done);
}

static void setSign(void)
{
  uint32_t sign[sign_count];

  W25Qxx_ReadBuffer((uint8_t *) sign, FLASH_SIGN_ADDR, sizeof(sign));
  sign[config_sign] = CONFIG_CHECK_SIGN;
  W25Qxx_EraseSector(FLASH_SIGN_ADDR);
  Delay_ms(100);  // give the chip time to settle
  W25Qxx_WriteBuffer((uint8_t *) sign, FLASH_SIGN_ADDR, sizeof(sign));
}

void uiStart(void)
{
  const char * root = NULL;

  strcpy(infoFile.path, "?:");
  uiPrefsLoad();
  uiSetTheme(uiPrefs.light);
  uiStoreCheck();

  // a new or strange chip: our normal values. They are the same as in config.ini
  if (!getFlashSignStatus(config_sign))
  {
    initSettings();
    storePara();
    setSign();
    uiPrefsFromFile();
    uiPrefs.configSum = 0;
  }

  uiPrinterStart();

  if (mountSDCard())
    root = SD_ROOT_DIR;
  #ifdef USB_FLASH_DRIVE_SUPPORT
    else if (mountUSBDisk())
      root = USB_ROOT_DIR;
  #endif

  if (root == NULL) return;

  char path[100];

  uiStoreInstall(root);

  // values that were changed on the screen stay, as long as the file is the same
  GET_FULL_PATH(path, root, CONFIG_FILE_PATH);

  uint32_t sum = fileSum(path);

  if (sum && sum != uiPrefs.configSum && getConfigFromFile(path))
  {
    setSign();
    uiPrefs.configSum = sum;
    uiPrefsFromFile();
  }

  renameFirmware(root);
  resetByFile(root);
}

void uiBegin(void)
{
  infoSettings.mode = MODE_SERIAL_TSC;  // there is no other one any more

  Serial_Init(ALL_PORTS);

  infoMenu.menu[0] = page_HOME;
  infoMenu.menu[1] = page_CONNECT;
  infoMenu.menu[2] = page_ASSETS;
  infoMenu.cur = (uiAssets == UI_ASSETS_OK) ? 1 : 2;

  if (badCount)
  {
    static char text[140];

    snprintf(text, sizeof(text), "This line cannot be used: %s", badLine);
    uiTell(I_WARN_38, "Look at config.ini", text);
  }
}

//
// Main loop
//

void uiBackLoop(void)
{
  wifiPortLoop();
  vibrationLoop();
  printGuardLoop();
  maintainerLoop();
  uiPrinterTask();
  uiPrefsTask();
  uiHeatForgotten();
  picTask();
}

//
// The knob does nothing, but turning or pressing it wakes the display
//

static uint8_t knobState(void) { return GPIO_GetLevel(LCD_ENCA_PIN) | GPIO_GetLevel(LCD_ENCB_PIN) << 1 | GPIO_GetLevel(LCD_BTN_PIN) << 2; }

void uiKnobInit(void)
{
  GPIO_InitSet(LCD_ENCA_PIN, MGPIO_MODE_IPU, 0);
  GPIO_InitSet(LCD_ENCB_PIN, MGPIO_MODE_IPU, 0);
  GPIO_InitSet(LCD_BTN_PIN, MGPIO_MODE_IPU, 0);
}

bool LCD_Enc_CheckState(void)
{
  static uint8_t last = 0xFF;
  uint8_t now = knobState();
  bool moved = (last != 0xFF && now != last);

  last = now;
  return moved;
}

void LCD_Enc_CheckSteps(void) {}

//
// Touch calibration
//

static uint16_t crossX, crossY;
static uint8_t crossState;

static void crossPaint(void)
{
  static const char * const text[3] = {"Press the middle of the cross", "Thank you", "That was not exact. Once more"};

  uiText(0, 200, LCD_WIDTH, UI_CENTER, F_BIG_B, crossState == 2 ? C_HOT : C_TEXT, text[crossState]);
  if (crossState) return;
  uiFill(crossX - 14, crossY - 1, 29, 3, C_TEXT);
  uiFill(crossX - 1, crossY - 14, 3, 29, C_TEXT);
}

void uiCrossPage(uint16_t x, uint16_t y, uint8_t state)
{
  crossX = x; crossY = y; crossState = state;
  uiNotice(I_NONE, C_TEXT, "");  // it would cover the first cross
  uiPaintOnce(crossPaint, 0, LCD_HEIGHT);
}

void uiAdjustTouch(void)
{
  TS_Calibrate();
  uiBehind(true);
  while (TS_IsPressed()) loopProcess();  // the finger that is still on the last cross must not press what comes now
  uiBehind(false);
}

void GUI_Clear(uint16_t color)
{ // LCD_Init() makes the display dark before the backlight goes on
  LCD_SetWindow(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1);
  for (uint32_t i = 0; i < (uint32_t) LCD_WIDTH * LCD_HEIGHT; i++) LCD_WR_16BITS_DATA(color);
}

//
// Prints
//

// N16: a print before this one, a wizard or somebody at the computer may have left something else
void uiBeforeOwnPrint(void)
{
  mustStoreCmd("G90\n");
  mustStoreCmd("M82\n");
  mustStoreCmd("M211 S1\n");  // the head stays inside
  mustStoreCmd("M85 S0\n");   // the printer does not halt by itself after a time without a command
}

static void showPrint(void)
{
  uiPrintBegins();
  uiPartsForget();
  clearInfoFile();  // frees the list of files
  coordinateSetAxisActual(Z_AXIS, 0);
  coordinateSetAxisTarget(Z_AXIS, 0);
  setTimeFromSlicer(false);

  infoMenu.cur = 0;  // over HOME. Everything else closes
  OPEN_MENU(page_PRINT);
}

// from the stick, infoFile holds the path
void startPrinting(void)
{
  if (startPrint())
    showPrint();
  else
    exitFolder();  // takes the file name out of the path, so that the folder can be read again
}

// the Pi, over the printer's own messages
void startPrintingFromRemoteHost(const char * filename)
{
  if (!startPrintFromRemoteHost(filename)) return;

  printGuardRemoteStarted();
  uiForeignStart();  // N12: jobs and wizards end, nothing of them goes to the printer any more
  showPrint();
}

float uiFilamentSteps(void)
{
  static uint8_t row = 0;

  if (strcmp(uiRows[row].code, "M92 E") != 0)
    for (row = 0; row < UI_ROW_COUNT - 1 && strcmp(uiRows[row].code, "M92 E") != 0; row++);

  return (uiValue[row] == UI_UNKNOWN || uiValue[row] <= 0 ? uiRows[row].def : uiValue[row]) / 10.0f;  // one decimal
}

//
// What the printer told about itself, for ABOUT
//

char uiFirmware[64] = "", uiMachine[32] = "";

void infoSetFirmwareName(char * name, uint8_t length) { strncpy_no_pad(uiFirmware, name, MIN(sizeof(uiFirmware), length + 1)); }
void infoSetMachineType(char * name, uint8_t length)  { strncpy_no_pad(uiMachine, name, MIN(sizeof(uiMachine), length + 1)); }

//
// The few words that the backend takes from BTT's list of texts
//

const char * textSelect(uint16_t index)
{
  static const struct { uint16_t label; const char * text; } words[] = {
    {LABEL_CONFIRM, "OK"},
    {LABEL_CANCEL, "Back"},
    {LABEL_RESUME, "Go on"},
    {LABEL_PAUSE, "Paused"},
    {LABEL_BUSY, "The printer is busy"},
    {LABEL_SCREEN_INFO, "One moment"},
    {LABEL_WARNING, "Please look"},
    {LABEL_TFT_SD_READ_ERROR, "The card cannot be read"},
    {LABEL_TFT_USB_READ_ERROR, "The stick cannot be read"},
    {LABEL_PROCESS_ABORTED, "The print was stopped."},
    {LABEL_TIMEOUT_REACHED, "This takes too long."},
    {LABEL_DESIRED_TEMPLOW, "The nozzle is too cold for this."},
    {LABEL_WAIT_HEAT_UP, "Please wait until it is warm."},
    {LABEL_TFT_SD_INSERTED, "The card is in"},
    {LABEL_TFT_SD_REMOVED, "The card is out"},
    {LABEL_TFT_USB_INSERTED, "The USB stick is in"},
    {LABEL_TFT_USB_REMOVED, "The USB stick is out"},
  };

  for (uint8_t i = 0; i < COUNT(words); i++)
    if (words[i].label == index) return words[i].text;

  return "";
}

// the old menus had a line for these. "Not connected" is the page CONNECT now
void setReminderMsg(int16_t index, SYS_STATUS status)
{
  if (status == SYS_STATUS_VOL_CHANGE) uiNotice(I_USB_28, C_TEXT, textSelect(index));
}

void statusSetMsg(const char * title, const char * text) {}  // its place was on the old main page
