// Tests of the whole screen firmware. "screen.exe list" prints their names, "screen.exe <name>" runs one.
// Every picture goes to out/<name>.ppm
#include "includes.h"
#include "sim.h"
#include <math.h>
#undef printf
#include "Maintainer.h"
#include "PrintGuard.h"
#include "SimplePage.h"
#include "TextInput.h"
#include "TurnOff.h"
#include "Vibration.h"
#include "WiFiLink.h"
#include "WiFiMenu.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
#define SEC(x) ((x) * 1000)

static void boot(void)
{
  if (pi.state == NULL) pi = (SIM_PI){.alive = true, .state = "IDLE", .joinResult = "OK", .joinTime = 6000, .apCount = 10};
  simRun(SEC(8));
  CHECK(infoHost.connected);
  CHECK(MENU_IS(menuStatus));
}

static void touchFast(int x, int y) { simPress(x, y, 60, 60); }

static void popupYes(void) { CHECK(MENU_IS(menuDialog)); simTouch(155, 250); }
static void popupNo(void)  { CHECK(MENU_IS(menuDialog)); simTouch(325, 250); }
static void popupOk(void)  { CHECK(MENU_IS(menuDialog)); simTouch(240, 250); }
static void openMain(void) { simKey(4); CHECK(MENU_IS(menuMain)); }

// keys of the keyboard
static void typeKey(int row, int x) { simTouch(x, 90 + row * 57 + 28); }
static void typeChar(char c)
{
  static const char * const rows[4][3] = {{"qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
                                          {"1234567890", "-_.,!?@&/:", "#*+=;()"}, {"\"'`$%^~|\\", "<>[]{}", ""}};
  static int page = 0;
  if (c == 0) { page = 0; return; }
  if (c == ' ') { typeKey(3, 200); return; }
  for (int p = 0; p < 4; p++) for (int r = 0; r < 3; r++)
  {
    const char * at = strchr(rows[p][r], c);
    if (!at) continue;
    int len = strlen(rows[p][r]);
    if (p != page)
    {
      if (page >= 2) { typeKey(3, 36); page = 0; }                    // to abc
      if (p == 1 && page == 0) typeKey(2, 36);
      if (p == 0 && page == 1) typeKey(2, 36);
      if (p >= 2) { typeKey(3, 36); if (p == 3) typeKey(2, 36); }     // to 123, to symbols
      page = p;
    }
    typeKey(r, (480 - len * 48) / 2 + (at - rows[p][r]) * 48 + 24);
    return;
  }
  CHECK(!"character is on no page");
}
static void typeText(const char * s) { typeChar(0); for (; *s; s++) typeChar(*s); }
#define KEY_SHOW()   typeKey(3, 108)
#define KEY_CANCEL() typeKey(3, 336)
#define KEY_DONE()   typeKey(3, 432)

//
// Keyboard
//

static char typed[130];
static bool typedOk;
static uint8_t typedMax;
static bool typedHidden;
static void menuKeys(void) { typedOk = textInput("Test", typed, typedMax, typedHidden); if (MENU_IS(menuKeys)) CLOSE_MENU(); }

static void testKeyboard(void)
{
  // every character exactly once
  int seen[256] = {0};
  char chars[60];
  for (int p = 0; p < TEXT_INPUT_PAGES; p++) { textInputPageChars(p, chars); for (char * c = chars; *c; c++) seen[(uint8_t) *c]++; }
  CHECK(seen[' '] == 0);
  seen[' ']++;  // Space key
  for (int c = 0; c < 256; c++) CHECK(seen[c] == (c >= 0x20 && c <= 0x7E));

  boot();
  // type all of them with touches
  char all[100]; for (int c = 0; c < 95; c++) all[c] = 0x20 + c;
  all[95] = 0;
  typedMax = 120; typedHidden = false; typed[0] = 0;
  OPEN_MENU(menuKeys); simRun(200);
  typeText(all);
  simSavePicture("keyboard-long-text");
  CHECK(strcmp(typed, all) == 0);
  KEY_DONE();
  CHECK(typedOk && strcmp(typed, all) == 0 && MENU_IS(menuStatus));

  // limit, Delete, Cancel
  typedMax = 5; typed[0] = 0;
  OPEN_MENU(menuKeys); simRun(200);
  simSavePicture("keyboard-name");
  typeText("abcdefg");
  CHECK(strcmp(typed, "abcde") == 0);
  typeKey(2, 444); typeKey(2, 444);
  CHECK(strcmp(typed, "abc") == 0);
  typeKey(3, 336);
  CHECK(!typedOk && typed[0] == 0 && typed[1] == 0 && typed[4] == 0);

  // hidden
  typedMax = 64; typedHidden = true;
  OPEN_MENU(menuKeys); simRun(200);
  typeText("Secret-1");
  simSavePicture("keyboard-hidden");
  KEY_SHOW();
  simSavePicture("keyboard-shown");
  CHECK(strcmp(typed, "Secret-1") == 0);
  typeKey(3, 36); typeKey(3, 36); typeKey(2, 36);
  simSavePicture("keyboard-upper");
  typeKey(3, 36); typeKey(2, 36);
  simSavePicture("keyboard-symbols");

  // a message box on top does not lose the text
  popupReminder(DIALOG_TYPE_INFO, "Hello", "Message");
  simRun(200); popupOk();
  CHECK(strcmp(typed, "Secret-1") == 0);
  simSavePicture("keyboard-after-box");
  // a print from the Pi takes over
  octoPrinting = true; marlinFromHost("M118 P0 A1 action:print_start"); simRun(SEC(1));
  CHECK(MENU_IS(menuPrinting) && !typedOk && typed[0] == 0 && typed[7] == 0);
}

//
// Wi-Fi screens
//

extern uint8_t __ImageBase[];

// looks through all global variables of the program
static bool memoryHas(const char * text1, const char * text2)
{
  char want[20];
  sprintf(want, "%s%s", text1, text2);
  uint8_t * pe = __ImageBase + *(uint32_t *) (__ImageBase + 0x3C);
  uint8_t * section = pe + 24 + *(uint16_t *) (pe + 20);
  size_t len = strlen(want);

  for (int n = *(uint16_t *) (pe + 6); n > 0; n--, section += 40)
  {
    if (memcmp(section, ".data", 5) && memcmp(section, ".bss", 4)) continue;
    uint8_t * at = __ImageBase + *(uint32_t *) (section + 12);
    for (uint32_t i = 0; i + len <= *(uint32_t *) (section + 8); i++) if (!memcmp(at + i, want, len)) return true;
  }
  return false;
}

static void testWifi(void)
{
  boot();
  simSavePicture("status");
  openMain();
  simSavePicture("main-menu");
  simKey(4);
  CHECK(MENU_IS(menuWiFi));
  simRun(SEC(1));
  simSavePicture("wifi-not-connected");
  simTouch(400, 285);  // Networks
  simSavePicture("wifi-searching");
  simRun(SEC(4));
  CHECK(wifiInfo->apCount == 10);
  simSavePicture("wifi-list");
  simTouch(420, 285); simSavePicture("wifi-list-2"); simTouch(420, 285); simSavePicture("wifi-list-3");
  simTouch(420, 285);
  simTouch(300, 285); simTouch(300, 285);

  simTouch(200, 65);   // the first network, with a password
  CHECK(portLog(2)[0] != 0);
  typeText("short"); KEY_DONE();
  simSavePicture("wifi-password-short");
  CHECK(strstr(portLog(2), "JOIN") == NULL);
  strcpy(typed, "shorter-1"); CHECK(memoryHas("shorter-", "1")); typed[0] = 0; memset(typed, 0, sizeof typed);  // the search works
  typeText("er-1"); KEY_DONE();
  CHECK(strstr(portLog(2), "JOIN 486F6D65204E6574 73686F727465722D31*") != NULL);
  CHECK(MENU_IS(menuWiFi));
  simSavePicture("wifi-connecting");
  for (uint32_t i = 0; i < dmaL1DataTX[_USART3].cacheSize; i++) CHECK(dmaL1DataTX[_USART3].cache[i] == 0);  // send buffer is cleared
  CHECK(!memoryHas("shorter-", "1"));  // no variable of the firmware still has the password
  simRun(SEC(7));
  simSavePicture("wifi-connected");
  CHECK(!strcmp(wifiInfo->host, "ender5.local"));

  // forget
  simTouch(240, 285); simSavePicture("wifi-forget-question"); popupYes(); simRun(SEC(2));
  CHECK(strstr(portLog(2), "FORGET") != NULL && wifiInfo->state == WIFI_IDLE);

  // errors
  static const char * const ends[] = {"BADPASS", "NOTFOUND", "NOADDR", "FAIL"};
  for (int i = 0; i < 4; i++)
  {
    pi.joinResult = ends[i];
    simTouch(400, 285); simRun(SEC(4));
    simTouch(200, 165);  // open network, no question
    CHECK(MENU_IS(menuWiFi));
    simRun(SEC(7));
    char n[40]; sprintf(n, "wifi-end-%s", ends[i]); simSavePicture(n);
    simRun(SEC(30));     // the message stays
    CHECK(wifiInfo->result == WIFI_RESULT_FAILED);
  }

  // not supported, then a network by name
  pi.joinResult = "OK";
  simTouch(400, 285); simRun(SEC(4)); simTouch(420, 285);
  simTouch(200, 65); simSavePicture("wifi-not-supported"); popupOk();
  CHECK(MENU_IS_NOT(menuWiFi));
  simTouch(420, 285); simTouch(200, 165);  // "Other network..."
  typeText("My Net"); simSavePicture("wifi-other-name"); KEY_DONE();
  simSavePicture("wifi-other-password");
  KEY_DONE();                              // empty: open network
  CHECK(strstr(portLog(2), "JOIN 4D79204E6574 -*") != NULL);
  simRun(SEC(7));
  simTouch(80, 285);
  CHECK(MENU_IS(menuMain));

  // the Pi dies while it is connected
  pi.alive = false;
  simKey(4); simRun(SEC(300));
  CHECK(wifiLinkContact() == WIFI_CONTACT_SILENT);
  simSavePicture("wifi-silent");
  pi.alive = true; simRun(SEC(10));
  CHECK(wifiLinkContact() == WIFI_CONTACT_OK);
}

static void joinOpenNetwork(bool lostLine)
{
  simTouch(400, 285); simRun(SEC(4)); piNoise = lostLine; simTouch(200, 165); CHECK(MENU_IS(menuWiFi) && wifiInfo->task == WIFI_TASK_JOIN);
}

static void testWifiLostLine(void)  // the join works, but an answer gets lost
{
  boot(); openMain(); simKey(4); simRun(SEC(1)); pi.joinTime = 15000;
  joinOpenNetwork(true);                              // damages "STATE JOINING"
  simRun(SEC(8)); simSavePicture("wifi-lost-joining");
  CHECK(wifiInfo->result != WIFI_RESULT_FAILED && wifiInfo->state == WIFI_JOINING);
  simRun(SEC(30)); simSavePicture("wifi-lost-1");
  CHECK(wifiInfo->state == WIFI_CONNECTED && wifiInfo->joinState == WIFI_CONNECTED && wifiInfo->result == WIFI_RESULT_DONE);

  joinOpenNetwork(false); simRun(SEC(10));                            // the final state does not arrive
  pi.alive = false; simRun(SEC(6)); pi.alive = true; simRun(SEC(60)); simSavePicture("wifi-lost-2");
  CHECK(wifiInfo->state == WIFI_CONNECTED && wifiInfo->joinState == WIFI_CONNECTED && !strcmp(wifiInfo->ip, "192.168.178.23"));
}

static void testWifiStarting(void)
{
  pi = (SIM_PI){.alive = false, .state = "OK", .joinResult = "OK", .joinTime = 5000, .apCount = 0};
  boot();
  openMain(); simKey(4); simRun(SEC(2));
  simSavePicture("wifi-starting");
  simRun(SEC(60));
  pi.alive = true; simRun(SEC(7));
  CHECK(wifiInfo->state == WIFI_CONNECTED && !strcmp(wifiInfo->ip, "192.168.178.23"));
  simTouch(400, 285); simRun(SEC(4)); simSavePicture("wifi-no-networks");
  pi.alive = false; simTouch(360, 285); simRun(SEC(20)); simSavePicture("wifi-search-silent");
}

//
// Ports
//

static void testPorts(void)
{
  boot();
  marlinLogClear(); usbLogClear();
  static const char * const bad[] = {"M104 S240\n", "G28\n", "M112\n", "M524\n", "@W M104 S240*00\n", "N1 G28*18\n", "//action:cancel\n", "ok\n", "M118 P0 A1 action:print_start\n"};
  for (unsigned i = 0; i < COUNT(bad); i++) { piRaw(bad[i], strlen(bad[i])); simRun(100); }
  char junk[3000];
  srand(3);
  for (int k = 0; k < 40; k++) { for (int i = 0; i < 400; i++) junk[i] = rand(); piRaw(junk, 400); simRun(50); }
  simRun(SEC(2));
  CHECK(!marlin.killed && !marlinSaw("S240") && !marlinSaw("G28") && !marlinSaw("M524"));
  for (const char * p = marlinLog(); *p; p = strchr(p, '\n') + 1)  // only the screen's own questions
  {
    char cmd[40] = ""; sscanf(p, "%*u %*f %30s", cmd);
    CHECK(!strcmp(cmd, "M105") || !strcmp(cmd, "M154") || !strcmp(cmd, "M155") || !strcmp(cmd, "M220") || !strcmp(cmd, "M221") || !strcmp(cmd, "M114") || !strcmp(cmd, "M108") == 1);
  }

  // over-long lines on the Wi-Fi port, then it still works
  memset(junk, 'A', sizeof junk);
  for (int len = 95; len < 700; len += 5) { junk[len] = '\n'; piRaw(junk, len + 1); junk[len] = 'A'; simRun(20); }
  pi.alive = false;
  piSend("HELLO 1 PI"); simRun(50); piSend("STATE BADPASS"); simRun(50);
  CHECK(wifiInfo->state == WIFI_BADPASS);

  // over-long line on the printer port
  junk[2500] = '\n'; portRaw(0, junk, 2501); simRun(100);
  marlin.nozzle = 77; simRun(SEC(5));
  CHECK(heatGetCurrentTemp(NOZZLE0) > 70);

  // nothing from Marlin goes to the Wi-Fi port
  portLogClear(2);
  marlinFromHost("M118 P0 hello"); marlinFromHost("M118 P1 A1 action:notification Hello"); simRun(SEC(1));
  storeCmd("M118 P0 all\n"); storeCmd("M118 P2 pi\n"); storeCmd("M118 two\n"); Serial_Forward(ALL_PORTS, "all\n"); Serial_Forward(SUP_PORTS, "sup\n"); Serial_Forward(PORT_3, "three\n");
  simRun(SEC(2));
  for (const char * p = portLog(2); *p; p = strchr(p, '\n') + 1) CHECK(!strncmp(p, "@W ", 3));
}

//
// Prints
//

static const char * printFile = "U:test.gcode";

// a file of its own for one test: warm-up, then lines with an M0 before line "m0At"
static void writeFile(const char * name, int lines, int m0At)
{
  char path[60]; sprintf(path, "files/%s", name);
  FILE * f = fopen(path, "wb");
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n");
  for (int i = 0; i < lines; i++) { if (i == m0At) fprintf(f, "M0\n"); fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i); }
  fclose(f);
  sprintf(path, "U:%s", name); printFile = strdup(path);
}

static void startOwnPrint(void)
{
  simKey(7); CHECK(MENU_IS(menuPrint)); simSavePicture("print-source");
  simKey(1); simRun(500);
  if (MENU_IS_NOT(menuPrinting))
  {
    strcpy(infoFile.path, printFile); infoFile.source = FS_TFT_USB; infoMenu.cur = 1; infoMenu.menu[1] = menuMain;
    startPrinting();
  }
  simRun(SEC(2));
  CHECK(isPrintingFromTFT() && MENU_IS(menuPrinting));
}

static void startRemotePrint(void)
{
  marlinFromHost("M104 S210"); marlinFromHost("M140 S60"); marlin.nozzle = 210; marlin.bed = 60;
  octoPrinting = true;
  marlinFromHost("M118 P0 A1 action:print_start");
  simRun(SEC(3));
  CHECK(isPrintingFromRemoteHost() && MENU_IS(menuPrinting));
}

static void pressStop(void) { simKey(7); simSavePicture("stop-question"); popupYes(); }

static void testStopDead(void)  // the Pi has died during its print
{
  boot(); marlin.homed = true; startRemotePrint();
  octoAlive = false; simRun(SEC(20)); marlin.motorTimeout = 14400;  // from its start script
  marlinLogClear(); usbLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  simRun(SEC(5)); CHECK(isPrinting());
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t <= SEC(11));
  simRun(SEC(5));
  simSavePicture("stop-no-answer");
  CHECK(marlinSaw("M104 S0") && marlinSaw("M140 S0") && marlinSaw("M107") && marlinSaw("G27 P2"));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.pos[0] == 26 && marlin.pos[1] == 220);
  CHECK(strstr(usbLog(), "//action:cancel") != NULL && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  popupOk();
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  simRun(SEC(2)); simSavePicture("print-stopped");
  octoAlive = true; marlinFromHost("M118 P0 A1 action:cancel"); simRun(SEC(1));  // a late answer does no harm
  CHECK(!isPrinting());
}

static void testStopDeadHeating(void)  // it died while the printer waits for the heat, not homed
{
  boot(); startRemotePrint();
  octoAlive = false; octoPrinting = false; marlin.nozzle = 30; marlin.homed = false; marlinFromHost("M109 S230"); simRun(SEC(10));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t <= SEC(12));
  simRun(SEC(5));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(marlinSaw("G27 P2") && marlin.pos[0] != 26);  // Marlin refuses to park
}

static void testStopAlive(void)
{
  boot(); marlin.homed = true; startRemotePrint();
  marlinLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(4));
  simRun(SEC(3));
  CHECK(!marlinSaw("G27") && MENU_IS_NOT(menuDialog));  // OctoPrint does the rest itself
}

static void testStopSlow(void)  // OctoPrint is fine, but the printer has long moves to finish
{
  boot(); marlin.homed = true; octoFeed = 300; startRemotePrint(); simRun(SEC(5));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  simSavePicture("stop-slow");
  CHECK(strstr(getDialogMsgStr(), "still finishes") != NULL);
  simRun(SEC(90)); popupOk();
  CHECK(!octoPrinting && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlinSaw("G27 P2"));  // moves that OctoPrint has sent before may follow
}

static void testStopOwn(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  CHECK(marlin.pos[3] > 5);
  const char * home = strstr(marlinLog(), "G28 X Y"), * heat = strstr(marlinLog(), "M140 S60");
  CHECK(home && heat && home < heat);  // from config.ini: the parking position is right even during the warm-up
  marlinLogClear();
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(5));
  simRun(SEC(10));
  const char * stop = strstr(marlinLog(), "action:cancel");
  CHECK(stop && !strstr(stop, "F1800"));  // nothing more from the file
  CHECK(marlinSaw("G27 P2") && marlinSaw("M84 X Y E") && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.pos[0] == 26);
  CHECK(MENU_IS_NOT(menuDialog));

  // the printer is busy for a minute (bed probing): the screen does not hang
  infoMenu.cur = 0; simRun(SEC(1)); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(20));
  marlinFromHost("G29"); simRun(SEC(2)); t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  simSavePicture("stop-printer-busy");
  popupOk(); simRun(SEC(70));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testPause(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  simKey(4); simRun(SEC(15));
  CHECK(isPaused() && marlin.pos[0] == 26 && marlin.pos[1] == 220 && marlin.motorTimeout == PAUSE_MOTOR_SEC);
  simSavePicture("paused");
  COORDINATE at; coordinateGetAll(&at);
  int printed = marlinCount("F1800");
  simRun(SEC(11 * 60));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);  // Marlin's own timeout
  simRun(SEC(20 * 60));
  CHECK(marlin.nozzle < 60 && isPaused());
  marlinLogClear();
  simKey(4); simRun(SEC(5));
  simSavePicture("resume-heating");
  CHECK(!isPaused());
  simKey(4); simRun(SEC(2));               // Pause while it heats again is refused
  CHECK(!isPaused());
  CHECK(!marlinSaw("G1 "));
  simRun(SEC(180));
  const char * l = marlinLog();
  const char * bed = strstr(l, "M190 S60"), * noz = strstr(l, "M109 S210"), * move = strstr(l, "G1 ");
  CHECK(bed && noz && move && bed < noz && noz < move);
  if (move) { while (move > l && move[-1] != '\n') move--; float temp = 0; sscanf(move, "%*u %f", &temp); CHECK(temp >= 208); }
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  CHECK(marlinCount("F1800") > 10 && printed > 10);
  // no jump: the first printed line follows the last one before the pause
  const char * g92 = strstr(l, "G92 E"); float e = g92 ? atof(g92 + 5) : -1; const char * next = g92 ? strstr(g92, "G1 X") : NULL;
  if (next) { next = strchr(next, 'E'); float step = atof(next + 1) - e; CHECK(step > 0 && step < 3.1f); } else CHECK(false);  // BTT may do one line twice

  // short pause: nothing to heat, no waiting
  marlinLogClear(); simKey(4); simRun(SEC(20)); CHECK(isPaused()); simKey(4); simRun(SEC(10));
  CHECK(!marlinSaw("M109") && !marlinSaw("M190") && marlinCount("F1800") > 2);
  // Stop works while it heats again
  simKey(4); simRun(SEC(20)); CHECK(isPaused()); simRun(SEC(20 * 60)); simKey(4); simRun(SEC(5));
  uint32_t t = OS_GetTimeMs(); pressStop(); while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(5)); simRun(SEC(10)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testPauseFile(void)  // M0 in the file
{
  writeFile("m0.gcode", 300, 20);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(90));
  CHECK(isPaused() && marlin.motorTimeout == PAUSE_MOTOR_SEC);
  popupOk(); simRun(SEC(12 * 60));
  CHECK(marlin.nozzleTarget == 0);  // Marlin's own timeout
  marlinLogClear(); simKey(4); simRun(SEC(120));
  CHECK(!isPaused() && marlin.motorTimeout == NORMAL_MOTOR_SEC && marlinSaw("M109 S210") && marlinCount("F1800") > 10);

  // the user picks another temperature during a pause: resume keeps it
  simKey(4); simRun(SEC(15)); CHECK(isPaused());
  storeCmd("M104 S220\n"); simRun(SEC(60)); storeCmd("M104 S0\n"); simRun(SEC(60)); CHECK(marlin.nozzleTarget == 0);
  simKey(4); simRun(SEC(60)); CHECK(!isPaused() && marlin.nozzleTarget == 220);
}

// a print from the Pi has ended: Marlin knows where it is, the screen does not
static void afterRemotePrint(void)
{
  boot(); marlin.homed = true; marlin.nozzle = 205; marlin.bed = 50;
  marlin.pos[0] = 26; marlin.pos[1] = 220; marlin.pos[2] = 70; marlin.pos[3] = 174;
}

static void runUntil(const char * command) { for (int i = 0; i < 30000 && !marlinSaw(command); i++) simRun(20); CHECK(marlinSaw(command)); }

static void testPauseWarmUp(void)  // Pause before the file has said where the nozzle is
{
  // while it heats, before the G28 of the file
  afterRemotePrint(); startOwnPrint(); runUntil("M190 S60"); simRun(SEC(2));
  simKey(4); simRun(SEC(1)); CHECK(isPaused());
  simRun(SEC(200)); CHECK(marlin.motorTimeout == PAUSE_MOTOR_SEC && marlin.bed > 58);
  CHECK(!marlinSaw("G1 ") && marlin.lowZ > 900 && marlin.pos[2] >= 70 && marlin.maxPush == 0);  // it stays where it is
  simKey(4); simRun(SEC(2)); CHECK(!isPaused());
  runUntil(" G28\n"); CHECK(!marlinSaw("G1 X") && !marlinSaw("G1 Z") && !marlinSaw("G1 E") && marlin.lowZ > 900);

  // during this G28, before the first move
  simKey(4); simRun(SEC(20)); CHECK(isPaused() && !marlinSaw("G1 X") && !marlinSaw("G1 Z") && marlin.pos[2] == 10);
  simKey(4); simRun(SEC(30)); CHECK(!isPaused() && marlin.lowZ > 0.1f && marlin.maxPush < 3.5f && marlinCount("F1800") > 5);

  // the next print starts from the end of this one, the pause comes at once
  pressStop(); simRun(SEC(20)); storeCmd("G28\n"); storeCmd("G1 X100 Y100 Z50 F6000\n"); simRun(SEC(15)); infoMenu.cur = 0; simRun(SEC(1));
  CHECK(!isPrinting() && marlin.pos[2] == 50); marlinLogClear(); marlin.lowZ = 999; marlin.bed = 40;
  strcpy(infoFile.path, printFile); infoFile.source = FS_TFT_USB; infoMenu.cur = 1; infoMenu.menu[1] = menuMain; startPrinting();
  CHECK(pausePrint(true, PAUSE_NORMAL)); simRun(SEC(30)); CHECK(isPaused() && marlin.lowZ > 900);
  simKey(4); runUntil(" G28\n"); CHECK(marlin.lowZ > 900);
}

static void testPausePurge(void)  // Pause in the start lines of the OrcaSlicer profile, before their "G92 E0"
{
  static const char start[] = "G90\nM83\nM140 S60\nM104 S150\nM190 S60\nM109 S150\nG28\nM420 S1\nG1 Z10 F300\nG1 X16 Y40 F6000\nM109 S210\nG1 Z0.3 F300\nG92 E0\nG1 Y140 E12 F500\n";
  for (int absolute = 0; absolute < 2; absolute++)
    for (int cold = 0; cold < 2; cold++)
    {
      FILE * f = fopen("files/orca.gcode", "wb");
      fputs(start, f); if (absolute) { fseek(f, 4, SEEK_SET); fputs("M82", f); fseek(f, 0, SEEK_END); }
      for (int i = 0; i < 200; i++) fprintf(f, "G1 X%d Y%d E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, absolute ? 13 + i : 1);
      fclose(f); printFile = "U:orca.gcode";

      if (!absolute && !cold) afterRemotePrint();
      marlin.pos[3] = 174; marlin.nozzle = cold ? 155 : 205; marlin.bed = 58; marlin.maxPush = 0; marlinLogClear();
      startOwnPrint(); runUntil("G1 X16 Y40"); runUntil("M109 S210"); marlin.lowZ = 999;
      simKey(4); simRun(SEC(60)); CHECK(isPaused() && marlin.pos[0] == 26 && marlin.pos[1] == 220 && marlin.pos[2] == 20 && marlin.lowZ == 20);
      CHECK(marlin.maxPush < 2.1f);
      simKey(4); runUntil("G1 Z10.000"); CHECK(!isPaused() && marlin.maxPush < 6.1f && marlin.lowZ >= 10);
      simRun(SEC(60)); CHECK(marlinCount("F1800") > 5 && marlin.maxPush < 12.1f && marlin.lowZ > 0.25f && marlin.nozzleTarget == 210);
      pressStop(); simRun(SEC(20)); infoMenu.cur = 0; simRun(SEC(1));
    }
}

static void testBusy(void)
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; portLogClear(2);
  startOwnPrint();
  CHECK(strstr(portLog(2), "BUSY*") != NULL);
  simRun(SEC(60));
  int n = 0; for (const char * p = portLog(2); (p = strstr(p, "@W BUSY*")); p++) n++;
  CHECK(n >= 7 && n <= 8);
  CHECK(strstr(portLog(2), "FREE") == NULL);

  // OctoPrint starts a print anyway: it homes X and Y, and the first lines of its file may slip through
  static const char * const other[] = {"G28 X Y", "M83", "M104 S150", "M140 S45", "G91", "M109 S150", "G28", "G1 X10 E5"};
  usbLogClear(); marlinLogClear(); marlin.maxPush = 0;
  octoStart(other, COUNT(other));
  for (int i = 0; i < 100 && !strstr(usbLog(), "//action:disconnect"); i++) simRun(100);
  marlinFromHost("M83"); marlinFromHost("M104 S150"); marlinFromHost("M140 S45"); marlinFromHost("G91");  // were on their way
  simRun(SEC(1)); CHECK(!marlinSaw("F1800") || marlinCount("F1800") < 3);  // the own print waits
  simRun(SEC(20));
  simSavePicture("remote-print-refused");
  CHECK(strstr(usbLog(), "//action:disconnect") != NULL && strstr(usbLog(), "//action:cancel") == NULL && !octoPrinting);
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && !marlin.motorsOff && !marlin.relative && !marlin.relativeE && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  CHECK(marlin.pos[2] < 5 && marlin.maxPush < 3.5f);   // back at the height of the layer, no blob
  octoOnline = true;
  CHECK(isPrintingFromTFT() && !isAborted());          // OctoPrint's "cancel" does not end this print
  CHECK(infoHost.status == HOST_STATUS_IDLE);
  popupOk();
  marlinFromHost("M118 P0 A1 action:print_end"); simRun(SEC(1)); CHECK(isPrintingFromTFT());
  int before = marlinCount("F1800"); simRun(SEC(10)); CHECK(marlinCount("F1800") > before);

  pressStop(); simRun(SEC(10));
  CHECK(strstr(portLog(2), "@W FREE*") != NULL);
}

static void testRefusePaused(void)  // the own print is paused, then OctoPrint starts one
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  simKey(4); simRun(SEC(15)); CHECK(isPaused());
  static const char * const other[] = {"G28 X Y", "M84 S120", "G92 E0"};
  octoStart(other, COUNT(other)); while (MENU_IS_NOT(menuDialog)) simRun(20);
  marlinFromHost("M83"); marlinFromHost("G91"); marlinFromHost("M104 S150"); marlinFromHost("M84 S120"); marlinFromHost("G92 E0"); simRun(SEC(1)); popupOk();
  simKey(4); CHECK(isPaused());  // no resume yet
  simRun(SEC(20));
  CHECK(isPaused() && !octoPrinting && !marlin.relative && !marlin.relativeE);
  simRun(SEC(200)); CHECK(marlin.motorTimeout == PAUSE_MOTOR_SEC);  // X and Y stay on
  marlin.maxPush = 0; marlinLogClear(); simKey(4); simRun(SEC(60));
  CHECK(!isPaused() && marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlinCount("F1800") > 5 && marlin.maxPush < 10 && marlin.motorTimeout == NORMAL_MOTOR_SEC);

  // Stop right after the refusal: OctoPrint is disconnected all the same
  octoOnline = true; usbLogClear(); octoStart(NULL, 0); while (MENU_IS_NOT(menuDialog)) simRun(20); popupOk();
  pressStop(); simRun(SEC(30));
  CHECK(!isPrinting() && !octoPrinting && strstr(usbLog(), "//action:disconnect") != NULL && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void testRefuseFilePause(void)  // the same during an M0 in the file. Its lines have no Z
{
  FILE * f = fopen("files/m0z.gcode", "wb");
  fprintf(f, "M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\nG1 Z0.2 F300\n");
  for (int i = 1; i < 300; i++) fprintf(f, "%sG1 X%d Y%d E%d F1800\n", i == 20 ? "M0\n" : "", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i);
  fclose(f); printFile = "U:m0z.gcode";
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint();
  for (int i = 0; i < 6000 && !isPaused(); i++) simRun(20);
  simRun(SEC(5)); popupOk(); float at[4]; memcpy(at, marlin.pos, sizeof at);
  CHECK(isPaused() && at[2] == 0.2f && at[3] == 19);
  static const char * const other[] = {"G28 X Y", "M84 S120", "M83", "G92 E0"};
  octoStart(other, COUNT(other)); while (MENU_IS_NOT(menuDialog)) simRun(20);
  marlinFromHost("G28 X Y"); marlinFromHost("M84 S120"); marlinFromHost("M83"); marlinFromHost("G92 E0"); simRun(SEC(1)); popupOk(); simRun(SEC(30));
  CHECK(isPaused() && !octoPrinting && !memcmp(at, marlin.pos, sizeof at) && marlin.motorTimeout == PAUSE_MOTOR_SEC && !marlin.relativeE);
  marlin.maxPush = 0; marlinLogClear(); simKey(4); simRun(SEC(30));
  CHECK(!isPaused() && marlinCount("F1800") > 5 && marlin.pos[2] == 0.2f && marlin.maxPush < 1.1f && marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void testRefuseWarmUp(void)  // the own print has not moved yet: nothing to go back to
{
  afterRemotePrint(); startOwnPrint(); runUntil("M190 S60");
  static const char * const other[] = {"M104 S150"};
  octoStart(other, 1); while (MENU_IS_NOT(menuDialog)) simRun(20);
  popupOk(); runUntil(" G28\n"); CHECK(!marlinSaw("G1 X") && !marlinSaw("G1 Z") && marlin.lowZ > 900);
  simRun(SEC(60)); CHECK(isPrintingFromTFT() && marlinCount("F1800") > 5 && marlin.nozzleTarget == 210 && marlin.lowZ > 0.1f && marlin.motorTimeout == NORMAL_MOTOR_SEC);
}

static void marlinPause(bool stop)  // Marlin's own pause (M600, M125) in the screen's print, or when nothing prints
{
  writeFile("m600.gcode", 100, -1);
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(20)); CHECK(isPrintingFromTFT());
  marlinFromHost("M118 P0 A1 action:paused");
  for (int i = 0; i < 60 && !isPaused(); i++) simRun(SEC(1));  // after the moves in the queue
  CHECK(isPrintingFromTFT() && isPaused());
  if (stop) pressStop();
  marlinFromHost("M118 P0 A1 action:resumed"); marlinFromHost("M118 P0 A1 action:prompt_begin Resuming");
  for (int i = 0; i < 600 && isPrinting(); i++) simRun(SEC(1));
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  marlinFromHost("M118 P0 A1 action:paused"); marlinFromHost("M118 P0 A1 action:resumed"); simRun(SEC(60));  // the last moves end
  CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
  for (int i = 0; i < 3 && MENU_IS(menuDialog); i++) popupOk();
  infoMenu.cur = 0; simRun(SEC(1)); openMain(); simKey(5); popupYes(); CHECK(MENU_IS(menuTurnOff));
}

static void testMarlinPause(void) { marlinPause(false); }
static void testMarlinPauseStop(void) { marlinPause(true); }

static void testStartTwice(void)  // OctoPrint's plugin repeats the start message after the warm-up
{
  boot(); marlin.homed = true; startRemotePrint(); simRun(SEC(5)); CHECK(isPrintingFromRemoteHost());
  marlinFromHost("M118 P1 A1 action:print_start"); simRun(SEC(2));
  CHECK(isPrintingFromRemoteHost() && MENU_IS(menuPrinting) && !isPaused());
  marlinFromHost("M118 P1 A1 action:pause"); simRun(SEC(2)); CHECK(isPaused());
  marlinFromHost("M118 P1 A1 action:resume"); marlinFromHost("M118 P1 A1 action:resume"); simRun(SEC(2)); CHECK(isPrinting() && !isPaused());
}

static void testStopRace(void)  // Stop just before the question "Is it still printing?" would come
{
  boot(); marlin.homed = true;
  for (int after = 291; after <= 300; after++)
  {
    octoAlive = true; startRemotePrint(); simRun(SEC(30)); octoAlive = false; simRun(SEC(after));
    if (MENU_IS(menuDialog)) { CHECK(after >= 299); popupNo(); }
    uint32_t t = OS_GetTimeMs();
    pressStop();
    while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
    CHECK(OS_GetTimeMs() - t < SEC(12));
    simRun(SEC(5)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
    popupOk(); octoPrinting = false; infoMenu.cur = 0; simRun(SEC(2));
  }
}

static void testStopPrinterDead(void)  // Marlin does not answer, a box about that opens during the Stop
{
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60)); marlin.alive = false; simRun(SEC(7));
  uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(OS_GetTimeMs() - t < SEC(12));
  marlin.alive = true; simRun(SEC(60));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
}

static void testDeadHost(void)
{
  boot(); marlin.homed = true; startRemotePrint();
  simRun(SEC(10 * 60)); CHECK(MENU_IS(menuPrinting));  // it prints, no question
  octoAlive = false;
  simRun(SEC(4 * 60)); CHECK(MENU_IS(menuPrinting));
  simRun(SEC(90));
  simSavePicture("dead-host-question");
  popupNo(); CHECK(isPrinting());
  simRun(SEC(5 * 60 + 20)); popupYes(); simRun(SEC(15));
  CHECK(!isPrinting()); popupOk();
}

//
// Turn off
//

static void testTurnOff(void)
{
  boot(); marlin.nozzle = 200; marlin.nozzleTarget = 200; marlin.bedTarget = 60; simRun(SEC(5));
  openMain(); simKey(5); simSavePicture("turn-off-question"); popupNo(); CHECK(MENU_IS(menuMain) && marlin.nozzleTarget == 200);
  simKey(5); popupYes(); CHECK(MENU_IS(menuTurnOff)); simRun(SEC(12));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  simSavePicture("turn-off-cooling");
  marlinFromHost("M104 S150"); simRun(SEC(12)); CHECK(marlin.nozzleTarget == 0);  // something heats again
  simRun(SEC(60)); CHECK(strstr(portLog(2), "POWEROFF") == NULL);
  simTouch(240, 285); CHECK(MENU_IS(menuMain));                                  // Do not turn off
  simKey(5); popupYes(); simRun(SEC(5));
  float at = 0;
  for (int i = 0; i < 6000 && !strstr(portLog(2), "POWEROFF"); i++) { simRun(100); at = marlin.nozzle; }
  CHECK(at < 50 && at > 45);
  simRun(SEC(1)); simSavePicture("turn-off-waiting");
  simTouch(240, 285); CHECK(MENU_IS(menuTurnOff));                               // no way back while the Pi stops
  simRun(SEC(20)); simSavePicture("turn-off-waiting-2");
  simRun(SEC(12)); simSavePicture("turn-off-done");
  simTouch(240, 285); CHECK(MENU_IS(menuMain));
  simKey(4); simRun(SEC(1)); simSavePicture("wifi-stopped");
}

static void testTurnOffHidden(void)  // OctoPrint prints, but the screen has not seen the start
{
  boot(); marlin.homed = true; pi.printing = true;
  marlin.nozzle = marlin.nozzleTarget = 210; marlin.bed = marlin.bedTarget = 60; octoPrinting = true; simRun(SEC(20));
  CHECK(!isPrinting());
  marlin.fan = 200; openMain(); simKey(5); popupYes(); simRun(SEC(20)); simSavePicture("turn-off-working");
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlin.fan == 200);  // nothing was touched
  popupOk(); CHECK(MENU_IS(menuMain));

  octoFeed = 20; simRun(SEC(60)); simKey(5); popupYes(); simRun(SEC(20));            // very slow moves
  CHECK(marlin.nozzleTarget == 210); popupOk();
  octoPrinting = false; octoFeed = 6000; simRun(SEC(120));

  marlinFromHost("M190 S90"); simRun(SEC(5)); simKey(5); popupYes(); simRun(SEC(20)); // it warms up, nothing moves
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 90); popupOk(); CHECK(MENU_IS(menuMain));

  simRun(SEC(300)); marlin.nozzleTarget = 200; simRun(SEC(5));                       // only preheated
  simKey(5); popupYes(); simRun(SEC(2)); simSavePicture("turn-off-checking"); CHECK(marlin.nozzleTarget == 200);
  simRun(SEC(10)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.fan == 255 && MENU_IS(menuTurnOff));
  startRemotePrint(); simRun(SEC(2)); CHECK(marlin.fan == 0 && marlin.nozzleTarget == 210);  // a print starts: its page opens, the cooling fan goes off
}

//
// The printer gets busy and is done again while a full screen page is open
//

static void busyWhile(const char * page)
{
  marlinFromHost("G29"); simRun(SEC(20));
  uint16_t on = simPixel(LCD_WIDTH - 3, 3);
  simRun(SEC(60));
  uint16_t off = simPixel(LCD_WIDTH - 3, 3);
  char name[60]; sprintf(name, "busy-%s", page); simSavePicture(name);
  if (on == off || off != simPixel(LCD_WIDTH - 20, 3)) { fails++; printf("FAIL busy dot on the page %s: %04X %04X\n", page, on, off); }
}

static void menuNumbers(void) { numPadInt(NULL, 5, 0, false); if (MENU_IS(menuNumbers)) CLOSE_MENU(); }

static void testBusyPages(void)
{
  boot(); marlin.homed = true; openMain();
  simKey(3); simKey(0); simKey(0); simRun(1500); simKey(7); simKey(7); CHECK(MENU_IS(menuMain));  // Home, then Wi-Fi at once
  simKey(4); CHECK(MENU_IS(menuWiFi)); simRun(SEC(20));
  busyWhile("wifi");
  simTouch(400, 285); simRun(SEC(4)); busyWhile("networks");
  simTouch(200, 65); busyWhile("password"); KEY_CANCEL(); simTouch(60, 285); simTouch(60, 285); CHECK(MENU_IS(menuMain));
  marlin.nozzle = 200; simRun(SEC(3)); simKey(5); popupYes(); CHECK(MENU_IS(menuTurnOff)); busyWhile("turn-off"); simTouch(240, 285); CHECK(MENU_IS(menuMain));

  // BTT's own pages without a redraw function
  OPEN_MENU(menuNumbers); simRun(300); marlinFromHost("G29"); simRun(SEC(80)); CHECK(MENU_IS(menuNumbers));
  infoMenu.cur = 1; TS_Sound = true; simRun(500);
}

static void testTurnOffOther(void)
{
  boot();
  pi.printing = true;  // OctoPrint prints, but the screen does not know it
  openMain(); simKey(5); popupYes(); simRun(SEC(2)); simSavePicture("turn-off-refused"); popupOk(); CHECK(MENU_IS(menuMain));
  pi.alive = false;    // no answer
  simKey(5); popupYes(); simRun(SEC(9)); CHECK(MENU_IS(menuTurnOff)); simRun(SEC(35)); simSavePicture("turn-off-done-no-pi");
  simTouch(240, 285); CHECK(MENU_IS(menuMain));
  marlin.nozzle = 180; simRun(SEC(5)); marlin.alive = false;  // the printer does not answer
  simKey(5); popupYes(); simRun(SEC(60)); if (MENU_IS(menuDialog)) popupOk();
  simRun(SEC(2)); simSavePicture("turn-off-no-temperature");
  CHECK(turnOffSecondsLeft(OS_GetTimeMs()) > 600);
  marlin.alive = true; simRun(SEC(20)); simTouch(240, 285);
  infoMenu.cur = 0; simRun(SEC(1)); pi.printing = false; marlin.nozzle = 205; marlin.homed = true;
  startRemotePrint();
  turnOffAsk(); simRun(500); popupOk(); CHECK(MENU_IS(menuPrinting) && isPrinting());
}

//
// Vibration test
//

#define KEY_LEFT()  simTouch(120, 285)
#define KEY_RIGHT() simTouch(360, 285)
#define KEY_STOP()  simTouch(240, 285)

static void picture(const char * name)  // also: every line is complete, longer ones are cut at 37 characters and begin more on the left
{
  simSavePicture(name);
  for (int y = 50; y < 250; y++)
    for (int x = 0; x < 16; x++)
      if (simPixel(x, y) != simPixel(0, 50) || simPixel(LCD_WIDTH - 1 - x, y) != simPixel(0, 50)) { fails++; printf("FAIL the text on %s is too wide\n", name); return; }
}

static void openVibration(void)
{
  if (MENU_IS(menuStatus)) openMain();
  simKey(6); popupYes(); simKey(1); simRun(500); CHECK(MENU_IS(menuMachineSettings));
  simSavePicture("machine-settings"); simKey(6); CHECK(MENU_IS(menuVibration)); simRun(500);
}

static void backToMain(void) { CHECK(MENU_IS(menuMachineSettings)); simKey(7); simKey(7); CHECK(MENU_IS(menuMain)); }
static void waitFor(const char * state, char axis) { for (int i = 0; i < 5000 && (strcmp(piShapeState(), state) || (axis && wifiInfo->shape.axis != axis)); i++) simRun(100); CHECK(!strcmp(piShapeState(), state)); simRun(1500); }
static void waitEnd(void) { for (int i = 0; i < 5000 && vibrationIsBusy(); i++) simRun(100); CHECK(vibrationState() == VIBRATION_ENDED); simRun(500); }
static VIBRATION_END ended(void) { CHECK(vibrationState() == VIBRATION_ENDED); return vibrationEnd()->end; }
static bool textHas(const char * t) { return strstr(pageGetText(), t) != NULL; }

static void testVibration(void)
{
  boot(); openVibration();
  picture("vibration-ask"); CHECK(textHas("Not measured yet"));
  CHECK(!shape.starts);
  simRun(SEC(130)); CHECK(simLight == 40 && MENU_IS(menuVibration)); simTouch(10, 100); CHECK(simLight == 70);  // here it dims off
  KEY_RIGHT(); backToMain(); portLogClear(2); simRun(SEC(30)); CHECK(!strstr(portLog(2), "SHAPE"));             // quiet while it is closed

  openVibration(); marlinLogClear(); KEY_LEFT(); simRun(SEC(2)); picture("vibration-homing"); CHECK(vibrationState() == VIBRATION_RUNNING);
  waitFor("SHAKING", 'X'); picture("vibration-shaking-x"); CHECK(marlinShakes());
  // nothing leads away from here
  for (int i = 0; i < 100; i++) { int x = rand() % LCD_WIDTH, y = rand() % 250; simTouch(x, y); CHECK(MENU_IS(menuVibration) && vibrationIsBusy()); }
  simRun(SEC(20)); waitFor("SHAKING", 'Y'); picture("vibration-shaking-y");
  waitFor("THINKING", 'Y'); picture("vibration-thinking");
  waitFor("SAVING", 0); picture("vibration-saving");
  CHECK(simLight == 70);  // nobody touched it for more than 2 minutes
  waitEnd(); picture("vibration-done");
  CHECK(ended() == VIBRATION_END_DONE && vibrationEnd()->x == 451 && vibrationEnd()->y == 382 && textHas("45.1") && textHas("38.2"));
  CHECK(!marlinSaw("M496") && !marlinSaw("M84") && shape.starts == 1 && shape.stops == 0);  // the screen itself sends nothing to the printer
  simRun(SEC(90)); CHECK(ended() == VIBRATION_END_DONE && !strcmp(piShapeState(), "IDLE"));  // the Pi forgets the result, the page does not
  KEY_RIGHT(); picture("vibration-again"); CHECK(vibrationState() == VIBRATION_ASK && textHas("X 45.1 Hz, Y 38.2 Hz"));
  KEY_RIGHT(); backToMain();
}

static void testVibrationFailed(void)
{
  static const char * const codes[] = {"NOPLUGIN", "NOOCTO", "NOPRINTER", "NOSENSOR", "HOT", "PRINTING", "UNCLEAR", "LOST", "PRINTER", "INTERNAL", "NEWWORD"};
  char name[60];
  boot();
  for (unsigned i = 0; i < COUNT(codes); i++)  // refused, or not possible at all
  {
    shape.refuse = codes[i]; openVibration(); KEY_LEFT(); simRun(SEC(2));
    CHECK(ended() == VIBRATION_END_FAILED && !strcmp(piShapeState(), "FAILED"));
    sprintf(name, "vibration-failed-%s", codes[i]); picture(name); CHECK(textHas(".") && !textHas("Is the bed"));
    KEY_RIGHT(); CHECK(vibrationState() == VIBRATION_ASK && textHas("Is the bed empty?")); shape.refuse = NULL;
    shape.none = codes[i]; simRun(SEC(2)); CHECK(!textHas("Is the bed"));
    if (i == 0) picture("vibration-not-possible");
    KEY_LEFT(); CHECK(vibrationState() == VIBRATION_ASK);  // no Start
    shape.none = NULL; KEY_RIGHT(); backToMain();
  }

  int before = shape.starts;
  marlin.nozzle = marlin.nozzleTarget = 180; openVibration(); KEY_LEFT(); simRun(SEC(6)); picture("vibration-hot"); CHECK(ended() == VIBRATION_END_FAILED && textHas("Nozzle 180 C"));
  marlin.nozzle = 25; marlin.nozzleTarget = 0; simRun(SEC(6)); CHECK(textHas("Nozzle 25 C"));

  shape.end = "UNCLEAR"; KEY_RIGHT(); KEY_LEFT(); simRun(SEC(3)); CHECK(vibrationState() == VIBRATION_RUNNING); waitEnd(); CHECK(ended() == VIBRATION_END_FAILED && textHas("not clear"));
  CHECK(shape.starts == before + 2 && !marlinSaw("M496"));
  KEY_LEFT(); backToMain();
}

static void testVibrationStop(void)
{
  boot(); shape.x = 400; shape.y = 300;
  static const struct { const char * state; char axis; } at[] = {{"HOMING", 'X'}, {"SHAKING", 'X'}, {"THINKING", 'X'}, {"HOMING", 'Y'}, {"SHAKING", 'Y'}, {"SAVING", 0}};
  for (unsigned i = 0; i < COUNT(at); i++)
  {
    openVibration(); KEY_LEFT(); waitFor(at[i].state, at[i].axis); int aborted = marlin.aborted; bool shook = marlinShakes();
    simTouch(240, 285); simRun(SEC(1));
    CHECK(ended() == VIBRATION_END_STOPPED && !strcmp(piShapeState(), "STOPPED") && shape.x == 400 && !marlinShakes() && marlin.aborted == aborted + shook);
    if (i == 0) picture("vibration-stopped");
    CHECK(textHas("Nothing was changed"));  // also at the end: the Pi says "STOPPED" only if that is true
    CHECK(!marlinSaw("M496") && !marlinSaw("M84"));  // the Pi did it
    simRun(SEC(30)); CHECK(!marlinShakes());
    KEY_LEFT(); backToMain();
  }

  // Stop at once, before the Pi has answered
  int starts = shape.starts, stops = shape.stops;
  openVibration(); touchFast(120, 285); touchFast(240, 285); simRun(SEC(3));
  CHECK(ended() == VIBRATION_END_STOPPED && shape.starts == starts + 1 && shape.stops == stops + 1 && !strcmp(piShapeState(), "STOPPED"));
  KEY_LEFT(); backToMain();

  // the line with STOP gets lost
  openVibration(); KEY_LEFT(); waitFor("SHAKING", 'X'); piDeaf = 1; KEY_STOP(); picture("vibration-stopping"); simRun(SEC(6)); CHECK(ended() == VIBRATION_END_STOPPED && !strcmp(piShapeState(), "STOPPED") && !marlinShakes());
  KEY_LEFT(); backToMain();
}

static void testVibrationNoise(void)  // lines get lost in both directions, START is not repeated without looking
{
  boot(); openVibration();
  for (int i = 1; i <= 3; i++)
  {
    int starts = shape.starts;
    piNoise = i; KEY_LEFT(); simRun(SEC(9)); CHECK(vibrationState() == VIBRATION_RUNNING && shape.starts == starts + 1);  // only the answers were lost
    KEY_STOP(); simRun(SEC(2)); KEY_RIGHT(); CHECK(vibrationState() == VIBRATION_ASK);
    starts = shape.starts; piDeaf = i; KEY_LEFT(); simRun(SEC(11)); CHECK(vibrationState() == VIBRATION_RUNNING && shape.starts == starts + 1);
    KEY_STOP(); simRun(SEC(2)); KEY_RIGHT();
  }
  shape.lazy = true; KEY_LEFT(); simRun(SEC(2)); CHECK(vibrationState() == VIBRATION_RUNNING);  // the first answer is still "STOPPED"
  shape.lazy = false;
  // a noisy cable for the whole test
  for (int i = 0; i < 3000 && vibrationIsBusy(); i++)
  {
    if (rand() % 3 == 0) piNoise = 1;
    if (rand() % 6 == 0) piDeaf = 1;
    if (rand() % 5 == 0) { char junk[60]; for (int k = 0; k < 60; k++) junk[k] = rand(); piRaw(junk, rand() % 60); }
    simRun(SEC(1));
  }
  CHECK(ended() == VIBRATION_END_DONE && !marlinSaw("M496"));
  KEY_LEFT(); backToMain();
}

static void testVibrationSilent(void)
{
  // the Pi starts together with the printer
  pi = (SIM_PI){.alive = false, .state = "OK", .joinResult = "OK", .joinTime = 5000, .apCount = 0};
  boot(); openVibration(); simRun(SEC(6)); picture("vibration-pi-starting"); KEY_LEFT(); CHECK(vibrationState() == VIBRATION_ASK);
  pi.alive = true; shape.none = "NOOCTO"; simRun(SEC(6)); CHECK(textHas("OctoPrint is not ready")); shape.none = NULL; simRun(SEC(2)); CHECK(textHas("Is the bed empty?"));
  pi.alive = false; simRun(SEC(15)); CHECK(!textHas("Is the bed")); simRun(SEC(300)); picture("vibration-silent"); KEY_LEFT(); CHECK(vibrationState() == VIBRATION_ASK);
  pi.alive = true; simRun(SEC(8)); CHECK(textHas("Is the bed empty?"));

  // no answer from the moment of Start
  pi.alive = false; KEY_LEFT(); simRun(SEC(20)); CHECK(ended() == VIBRATION_END_SILENT); picture("vibration-ended-silent");
  KEY_LEFT(); backToMain();
  int starts = shape.starts; pi.alive = true; simRun(SEC(30)); CHECK(shape.starts == starts && shape.stops > 0);  // no late START, but a STOP to be sure
}

static void testVibrationOld(void)  // an old program on the Pi
{
  shape.old = true; boot(); openVibration(); picture("vibration-wait"); simRun(SEC(6)); picture("vibration-old-pi"); CHECK(textHas("too old")); KEY_LEFT(); CHECK(vibrationState() == VIBRATION_ASK);
  KEY_RIGHT(); backToMain(); simKey(4); simRun(SEC(1)); CHECK(MENU_IS(menuWiFi) && wifiLinkContact() == WIFI_CONTACT_OK); simTouch(80, 285);
  shape.old = false; openVibration(); simRun(SEC(1)); CHECK(textHas("Is the bed empty?")); KEY_RIGHT(); backToMain();
}

static void testVibrationPiDies(void)
{
  boot(); openVibration();
  // it is silent for a while, then it goes on
  KEY_LEFT(); waitFor("SHAKING", 'X'); pi.alive = false; simRun(SEC(15)); picture("vibration-in-doubt"); CHECK(vibrationState() == VIBRATION_RUNNING);
  pi.alive = true; simRun(SEC(8)); CHECK(vibrationState() == VIBRATION_RUNNING && textHas("%") && !marlinSaw("M496"));

  // it is dead, the user presses Stop: the screen ends the shaking itself
  pi.alive = false; simRun(SEC(10)); CHECK(marlinShakes()); KEY_STOP(); simRun(SEC(5)); CHECK(!marlinShakes());
  simRun(SEC(2)); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlin.homed && !marlin.turned);
  picture("vibration-stopped-alone"); KEY_LEFT(); backToMain(); piRestart(); pi.alive = true; simRun(SEC(20));

  // the same while it saves: nobody can tell what the printer has now
  openVibration(); KEY_LEFT(); waitFor("SAVING", 0); simRun(SEC(1)); pi.alive = false; KEY_STOP(); simRun(SEC(7)); CHECK(ended() == VIBRATION_END_STOPPED && textHas("may have new values")); picture("vibration-stopped-late");
  KEY_LEFT(); backToMain(); piRestart(); pi.alive = true; simRun(SEC(20));

  // the same while it is homing: Marlin takes M496 only after that
  openVibration(); KEY_LEFT(); simRun(SEC(5)); pi.alive = false; marlinLogClear(); KEY_STOP(); simRun(SEC(6)); CHECK(vibrationState() == VIBRATION_STOPPING);
  waitEnd(); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlinShakes()); simRun(SEC(30)); CHECK(!marlinShakes());
  KEY_LEFT(); backToMain(); piRestart(); pi.alive = true; simRun(SEC(20));

  // it is dead and nobody presses Stop
  openVibration(); KEY_LEFT(); waitFor("SHAKING", 'X'); pi.alive = false; marlinLogClear(); simRun(SEC(110)); CHECK(vibrationState() == VIBRATION_RUNNING && !marlinShakes());
  waitEnd(); CHECK(ended() == VIBRATION_END_SILENT && marlinSaw("M84 X Y")); KEY_LEFT(); backToMain(); piRestart(); pi.alive = true; simRun(SEC(20));

  // it starts again in the middle
  openVibration(); KEY_LEFT(); waitFor("SHAKING", 'X'); marlinLogClear(); piRestart(); simRun(SEC(35)); CHECK(vibrationState() == VIBRATION_RUNNING);
  pi.alive = true; shape.none = "NOOCTO"; simRun(SEC(10)); shape.none = NULL; waitEnd();
  CHECK(ended() == VIBRATION_END_INTERRUPTED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlinShakes()); picture("vibration-interrupted");
  KEY_RIGHT(); CHECK(vibrationState() == VIBRATION_ASK);

  // OctoPrint is too slow for some answers while it calculates
  KEY_LEFT(); waitFor("THINKING", 'X'); marlinLogClear(); shape.none = "NOOCTO"; simRun(SEC(12)); CHECK(vibrationState() == VIBRATION_RUNNING); shape.none = NULL; simRun(SEC(2)); CHECK(textHas("%"));
  waitEnd(); CHECK(ended() == VIBRATION_END_DONE && !marlinSaw("M496")); KEY_LEFT(); backToMain();
}

static void testVibrationCut(void)  // the Pi lives and goes on, only its wires to the screen are dead
{
  static const struct { const char * state; char axis; } at[] = {{"SHAKING", 'X'}, {"THINKING", 'X'}, {"HOMING", 'Y'}, {"THINKING", 'Y'}};
  boot();
  for (unsigned i = 0; i < COUNT(at); i++)
  {
    openVibration(); KEY_LEFT(); waitFor(at[i].state, at[i].axis); piCut = true; int tests = marlin.tests; marlinLogClear();
    KEY_STOP(); waitEnd(); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M118 P2 vibration-check stop"));
    simRun(SEC(120)); CHECK(!strcmp(piShapeState(), "STOPPED") && marlin.tests == tests && !marlinShakes() && !marlin.turned && !marlin.homed);  // no Y after X, no saving
    piCut = false; KEY_LEFT(); backToMain(); simRun(SEC(10));
  }
}

static void testVibrationNotSimple(void)
{
  boot(); shape.notSimple = true; openVibration(); KEY_LEFT(); waitEnd(); picture("vibration-done-not-simple");
  CHECK(ended() == VIBRATION_END_DONE && textHas("45.1") && textHas("unsure on this printer")); KEY_LEFT(); backToMain();
}

static void testVibrationBoxes(void)  // message boxes over the page
{
  boot(); openVibration(); popupReminder(DIALOG_TYPE_INFO, "Hello", "Message"); simRun(200); popupOk(); CHECK(MENU_IS(menuVibration) && textHas("Is the bed"));
  KEY_LEFT(); waitFor("SHAKING", 'X');
  portRaw(0, "Error:Thermal Runaway, system stopped!\n", 39); simRun(500); CHECK(MENU_IS(menuDialog)); simSavePicture("vibration-printer-error");
  simRun(SEC(130)); CHECK(simLight != 40);  // stays bright behind the box
  shape.end = "PRINTER"; simRun(SEC(200)); CHECK(MENU_IS(menuDialog)); popupOk(); CHECK(MENU_IS(menuVibration) && ended() == VIBRATION_END_FAILED && textHas("reported a problem"));
  shape.end = NULL; KEY_RIGHT();
  portRaw(0, "echo:Unknown command: \"M999\"\n", 29); portRaw(0, "//action:notification Hello there\n", 34); simRun(SEC(1)); CHECK(MENU_IS(menuVibration));
  busyWhile("vibration"); CHECK(MENU_IS(menuVibration)); KEY_LEFT(); waitFor("SHAKING", 'X'); KEY_STOP(); simRun(SEC(2)); KEY_LEFT(); CHECK(MENU_IS(menuMachineSettings));
}

static void testVibrationPrint(void)  // OctoPrint starts a print meanwhile
{
  boot(); openVibration(); KEY_LEFT(); waitFor("SHAKING", 'X');
  static const char * const lines[] = {"M82", "M140 S60", "M104 S210", "G28", "M190 S60", "M109 S210"};
  marlin.nozzle = 205; marlin.bed = 58; marlinLogClear(); octoStart(lines, COUNT(lines)); simRun(SEC(3));
  CHECK(MENU_IS(menuPrinting) && isPrintingFromRemoteHost() && !strcmp(piShapeState(), "STOPPED") && !marlinShakes() && !marlinSaw("M84 X Y"));
  simRun(SEC(60)); CHECK(octoPrinting && marlin.pos[3] > 3);
  simKey(6); simKey(4); popupYes(); simKey(1); simRun(500); CHECK(MENU_IS(menuMachineSettings)); simKey(6); simRun(300); CHECK(MENU_IS(menuMachineSettings) && toastRunning());  // not while it prints
  simSavePicture("vibration-not-while-printing"); simKey(7); simKey(7); simKey(7); CHECK(MENU_IS(menuPrinting));
  pressStop(); simRun(SEC(8)); CHECK(!isPrinting() && !octoPrinting);

  // with a box in between, and with only the question on the screen
  infoMenu.cur = 0; simRun(SEC(120)); marlin.nozzle = marlin.bed = 25; simRun(SEC(5)); openVibration(); octoStart(lines, 1); simRun(SEC(2)); CHECK(MENU_IS(menuPrinting) && vibrationState() == VIBRATION_CLOSED);
  pressStop(); simRun(SEC(8)); CHECK(!isPrinting());
}

// random touches on this page, while the cable, the Pi and OctoPrint make trouble. Whatever happens: it is busy only
// while the page is there, and it never says "ended" while the printer goes on shaking
static void testVibrationRandom(void)
{
  const char * seed = getenv("SEED");
  static const char * const lines[] = {"M82", "G92 E0", "G28"};
  srand(seed ? atoi(seed) : 1);
  boot();
  int done = 0;
  for (int i = 0; i < 1500; i++)
  {
    if (vibrationState() == VIBRATION_ENDED && vibrationEnd()->end == VIBRATION_END_DONE) done++;
    if (MENU_IS(menuDialog)) popupOk();
    if (isPrinting()) { octoAlive = octoOnline = true; abortPrint(); do simRun(SEC(15)); while (marlinShakes()); }  // a print right after a restart of the Pi waits for the shaking
    if (MENU_IS_NOT(menuVibration))
    {
      CHECK(!vibrationIsBusy());
      infoMenu.cur = 0; simRun(500); marlin.nozzle = marlin.bed = 25; marlin.nozzleTarget = marlin.bedTarget = 0; OPEN_MENU(menuVibration); simRun(300); popupYes(); simRun(SEC(2));
    }
    if (!vibrationIsBusy() || (rand() % 10 == 0 && i / 100 % 3 != 2)) simTouch(rand() % LCD_WIDTH, rand() % 3 ? 285 : rand() % LCD_HEIGHT);
    if (rand() % 3 == 0) simRun(rand() % SEC(60));
    if (i / 100 % 3 == 2) { piNoise = piDeaf = 0; pi.alive = true; shape.none = NULL; continue; }  // some quiet time
    if (rand() % 6 == 0) piNoise = rand() % 6;
    if (rand() % 6 == 0) piDeaf = rand() % 6;
    if (rand() % 20 == 0) piRestart();
    if (rand() % 4 == 0) pi.alive = true;
    if (rand() % 15 == 0) shape.none = shape.none ? NULL : "NOOCTO";
    if (rand() % 60 == 0) octoStart(lines, COUNT(lines));
    if (vibrationState() == VIBRATION_ENDED && pi.alive) { simRun(SEC(20)); CHECK(!marlinShakes() || vibrationState() != VIBRATION_ENDED || marlinHostBacklog()); }  // M496 may wait behind a move of an old print
  }
  CHECK(done > 0);
}

//
// The quick vibration check at the start of a print from OctoPrint
//

static const char * const checkLines[] = {"M140 S60", "M104 S150", "M190 S60", "M109 S150", "M118 vibration-check quick", "G28", "M420 S1", "M109 S210"};

static void startCheckedPrint(void)
{
  marlin.nozzle = 149; marlin.bed = 59; marlinLogClear(); octoStart(checkLines, COUNT(checkLines));
  for (int i = 0; i < 600 && !octoCheck; i++) simRun(100);
  CHECK(octoCheck == 1 && MENU_IS(menuPrinting));
}

static void testCheck(void)  // it runs through
{
  boot(); startCheckedPrint(); simRun(SEC(1)); simSavePicture("check-begin");
  simRun(SEC(5)); simSavePicture("check-homing"); simRun(SEC(20)); CHECK(marlinShakes()); simSavePicture("check-shaking");
  while (octoCheck) simRun(100);
  simRun(SEC(1)); simSavePicture("check-end");
  marlin.nozzle = 205; simRun(SEC(60)); CHECK(isPrintingFromRemoteHost() && MENU_IS(menuPrinting) && marlin.pos[3] > 3 && marlin.aborted == 0 && !marlinSaw("M496") && !strstr(portLog(2), "SHAPE"));
  simSavePicture("check-over");
}

static void checkStop(int after)  // Stop, this long after the check began
{
  boot(); startCheckedPrint(); simRun(after); uint32_t t = OS_GetTimeMs();
  pressStop();
  while (isPrinting() && OS_GetTimeMs() - t < SEC(60)) simRun(100);
  CHECK(!isPrinting() && OS_GetTimeMs() - t < SEC(12));
  simRun(SEC(60)); if (MENU_IS(menuDialog)) popupOk();
  CHECK(!octoPrinting && !octoCheck && !marlinShakes() && marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && !isPrinting());
}
static void testCheckStopHoming(void) { checkStop(SEC(2)); }
static void testCheckStopLate(void)   { checkStop(SEC(15)); }
static void testCheckStop(void)       { checkStop(SEC(22)); CHECK(marlin.aborted == 1 && marlin.shakeEnd == 0); }

static void testCheckPause(void)
{
  boot(); startCheckedPrint(); simRun(SEC(22)); CHECK(marlinShakes());
  simKey(4); simRun(SEC(1)); CHECK(!marlinShakes() && marlin.aborted == 1 && octoPaused && isPaused() && !octoCheck); simSavePicture("check-paused");
  simRun(SEC(60)); CHECK(isPaused());
  marlin.nozzle = 205; simKey(4); simRun(SEC(60)); CHECK(!isPaused() && octoPrinting && marlin.pos[3] > 3);
}

static void testCheckPiDies(void)  // Stop while the Pi is dead: the shaking ends, the head does not park, and later moves by hand go the right way
{
  boot(); startCheckedPrint(); simRun(SEC(9)); octoAlive = false;
  marlinLogClear(); pressStop(); CHECK(isPrinting()); simRun(SEC(20));
  CHECK(!isPrinting() && !marlinShakes() && marlin.aborted == 1 && marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  CHECK(!marlinSaw("G27") && marlinSaw("M84 X Y") && !marlin.homed && !marlin.turned && marlin.motorTimeout == NORMAL_MOTOR_SEC);
  popupOk(); simRun(SEC(5)); CHECK(!isPrinting() && infoHost.status == HOST_STATUS_IDLE);
}

static void testCheckLineOnUsb(void)  // a file with the check from the USB stick: the line does nothing
{
  FILE * f = fopen("files/check.gcode", "wb");
  for (unsigned i = 0; i < COUNT(checkLines); i++) fprintf(f, "%s\n", checkLines[i]);
  fprintf(f, "G90\nM82\nG92 E0\n"); for (int i = 0; i < 200; i++) fprintf(f, "G1 X%d Y%d Z0.60 E%d F1800\n", 60 + i % 2 * 60, 60 + i / 2 % 2 * 60, i);
  fclose(f); printFile = "U:check.gcode";
  boot(); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simRun(SEC(60));
  CHECK(isPrintingFromTFT() && MENU_IS(menuPrinting) && marlinSaw("M118 vibration-check quick") && marlinCount("F1800") > 5);
}

//
// Menus
//

static void testMenus(void)
{
  boot(); openMain();
  simKey(1); CHECK(MENU_IS(menuUnifiedHeat)); simSavePicture("heat"); simKey(0); CHECK(MENU_IS(menuPreheat)); simSavePicture("preheat");
  simKey(1); simRun(SEC(1)); CHECK(marlin.nozzleTarget == 235 && marlin.bedTarget == 75);
  simKey(4); simRun(SEC(1)); CHECK(marlin.nozzleTarget == 235);  // hidden slot does nothing
  simKey(7); simKey(5); simRun(SEC(1)); CHECK(marlin.nozzleTarget == 0); simKey(7);
  simKey(2); CHECK(MENU_IS(menuLoadUnload)); simSavePicture("filament"); simKey(7);
  if (MENU_IS(menuDialog)) popupYes();
  CHECK(MENU_IS(menuMain));
  simKey(3); CHECK(MENU_IS(menuUnifiedMove)); simSavePicture("move"); simKey(5); simKey(6); CHECK(MENU_IS(menuUnifiedMove)); simKey(7);

  // technical settings
  simKey(6); simSavePicture("maintainer-question"); popupNo(); CHECK(MENU_IS(menuMain));
  simKey(6); popupYes(); CHECK(MENU_IS(menuSettings)); simSavePicture("settings");
  simKey(1); simRun(500); CHECK(MENU_IS(menuMachineSettings)); simKey(1); simRun(300); CHECK(MENU_IS(menuTerminal)); simSavePicture("terminal");
  infoMenu.cur = 1; simRun(500); CHECK(MENU_IS(menuMain));
  simKey(6); CHECK(MENU_IS(menuDialog)); popupNo();              // the answer does not count any more

  // every technical menu asks, no matter how it was opened
  void (* const technical[])(void) = {menuSettings, menuTerminal, menuMachineSettings, menuFeatureSettings, menuParameterSettings, menuCustom, menuConnectionSettings, menuScreenSettings, menuVibration};
  for (unsigned i = 0; i < COUNT(technical); i++) { OPEN_MENU(technical[i]); simRun(300); CHECK(MENU_IS(menuDialog)); popupNo(); CHECK(MENU_IS(menuMain)); }

  // the More menu during a print
  infoMenu.cur = 0; simRun(500); marlin.nozzle = 205; marlin.bed = 58; startOwnPrint(); simKey(6); CHECK(MENU_IS(menuMore)); simSavePicture("more");
  simKey(5); CHECK(MENU_IS(menuMore)); simKey(4); CHECK(MENU_IS(menuDialog)); popupNo(); CHECK(MENU_IS(menuMore));
  simKey(4); popupYes(); CHECK(MENU_IS(menuSettings)); simKey(5); CHECK(MENU_IS(menuSettings)); simSavePicture("settings-printing"); simKey(7); CHECK(MENU_IS(menuMore));
  simKey(4); CHECK(MENU_IS(menuDialog)); popupNo(); simKey(7); simSavePicture("printing");
}

//
// Random touches, while the Pi and OctoPrint come and go. SEED=<number> in the environment gives another run
//

static void testRandomTouch(void)
{
  const char * seed = getenv("SEED");
  srand(seed ? atoi(seed) : 1);
  boot();
  for (int i = 0; i < 2500; i++)
  {
    int x = rand() % LCD_WIDTH, y = rand() % LCD_HEIGHT;
    if ((MENU_IS(menuConnectionSettings) || MENU_IS(menuScreenSettings)) && x < 240 && y < 180) y = LCD_HEIGHT - 40;  // "Disconnect" and "Touch adjust" stop everything until the next touch
    simTouch(x, y);
    if (rand() % 40 == 0) simRun(rand() % SEC(20));
    if (rand() % 100 == 0) marlinFromHost("G28");
    if (rand() % 150 == 0) pi.alive = !pi.alive;
    if (rand() % 200 == 0) { octoOnline = true; octoStart(NULL, 0); }
    if (rand() % 200 == 0) octoAlive = !octoAlive;
    marlin.killed = false;  // Emergency stop
    CHECK(infoMenu.cur < MAX_MENU_DEPTH && marlin.nozzleTarget <= 240 && marlin.bedTarget <= 115);
  }
  octoAlive = octoOnline = true; simRun(SEC(30));
  if (isPrinting()) { abortPrint(); simRun(SEC(20)); }
  CHECK(!isPrinting());
}

//
// config.ini
//

static void checkScript(const char * s)
{
  for (const char * p = s; (p = strchr(p, 'G')); p++)
    if (p[1] == '0' || p[1] == '1')
      for (const char * x = p; *x && *x != '\n'; x++) if (*x == 'X') CHECK(atof(x + 1) >= 16 && atof(x + 1) <= 240);
}

static void testConfig(void)
{
  boot();
  CHECK(infoSettings.serial_port[PORT_1] == 6 && infoSettings.serial_port[PORT_2] == 0 && infoSettings.serial_port[PORT_3] == 6 && infoSettings.serial_port[PORT_4] == 0);
  CHECK(infoSettings.mode == MODE_BLOCKED_SERIAL_TSC && infoSettings.status_screen == 1);
  CHECK(infoSettings.machine_size_min[X_AXIS] == 16 && infoSettings.machine_size_max[X_AXIS] == 240);
  CHECK(infoSettings.machine_size_min[Y_AXIS] == 0 && infoSettings.machine_size_max[Y_AXIS] == 230);
  CHECK(infoSettings.machine_size_min[Z_AXIS] == 0 && infoSettings.machine_size_max[Z_AXIS] == 300);
  for (int i = 0; i < MAX_HOTEND_COUNT; i++) CHECK(infoSettings.max_temp[i] <= 240);
  CHECK(infoSettings.onboard_sd == DISABLED && infoMachineSettings.onboardSD != ENABLED);
  CHECK(infoSettings.pause_pos[X_AXIS] >= 26 && infoSettings.pause_pos[X_AXIS] <= 240 && infoSettings.pause_pos[Y_AXIS] <= 230);
  CHECK(GET_BIT(infoSettings.general_settings, INDEX_EMULATED_M600) == 0 && GET_BIT(infoSettings.general_settings, INDEX_EMULATED_M109_M190) == 0);
  PREHEAT_STORE ph; W25Qxx_ReadBuffer((uint8_t *) &ph, PREHEAT_STORE_ADDR, sizeof ph);
  CHECK(!strcmp(ph.preheat_name[0], "PLA") && !strcmp(ph.preheat_name[1], "PETG") && !strcmp(ph.preheat_name[2], "TPU"));
  for (int i = 0; i < PREHEAT_COUNT; i++) CHECK(ph.preheat_hotend[i] <= 240 && ph.preheat_bed[i] <= 115);
  PRINT_GCODES pg; W25Qxx_ReadBuffer((uint8_t *) &pg, PRINT_GCODES_ADDR, sizeof pg);
  checkScript(pg.start_gcode); checkScript(pg.end_gcode); checkScript(pg.cancel_gcode);
  CHECK(strstr(pg.cancel_gcode, "M104 S0") && strstr(pg.cancel_gcode, "M140 S0") && strstr(pg.cancel_gcode, "G27 P2"));
  CHECK(infoSettings.send_gcodes == (1 << SEND_GCODES_CANCEL_PRINT | 1 << SEND_GCODES_START_PRINT) && !strcmp(pg.start_gcode, "G28 X Y\n"));
}

static const struct { const char * name; void (* fn)(void); } tests[] = {
  {"config", testConfig}, {"keyboard", testKeyboard}, {"wifi", testWifi}, {"wifi-starting", testWifiStarting}, {"wifi-lost-line", testWifiLostLine}, {"busy-pages", testBusyPages}, {"ports", testPorts}, {"menus", testMenus},
  {"stop-dead-host", testStopDead}, {"stop-dead-heating", testStopDeadHeating}, {"stop-host", testStopAlive}, {"stop-slow", testStopSlow}, {"stop-own", testStopOwn}, {"pause", testPause}, {"pause-in-file", testPauseFile},
  {"pause-warm-up", testPauseWarmUp}, {"pause-purge-line", testPausePurge}, {"busy-file-pause", testRefuseFilePause}, {"busy-warm-up", testRefuseWarmUp},
  {"marlin-pause", testMarlinPause}, {"marlin-pause-stop", testMarlinPauseStop}, {"start-twice", testStartTwice}, {"stop-race", testStopRace}, {"stop-printer-dead", testStopPrinterDead}, {"busy-paused", testRefusePaused},
  {"busy", testBusy}, {"dead-host-question", testDeadHost}, {"turn-off", testTurnOff}, {"turn-off-other", testTurnOffOther}, {"turn-off-hidden", testTurnOffHidden}, {"random-touch", testRandomTouch},
  {"vibration", testVibration}, {"vibration-failed", testVibrationFailed}, {"vibration-stop", testVibrationStop}, {"vibration-noise", testVibrationNoise}, {"vibration-silent", testVibrationSilent}, {"vibration-old-pi", testVibrationOld}, {"vibration-pi-dies", testVibrationPiDies},
  {"vibration-cut", testVibrationCut}, {"vibration-not-simple", testVibrationNotSimple}, {"vibration-boxes", testVibrationBoxes}, {"vibration-print", testVibrationPrint}, {"vibration-random", testVibrationRandom}, {"check", testCheck}, {"check-stop-homing", testCheckStopHoming}, {"check-stop-late", testCheckStopLate}, {"check-stop", testCheckStop},
  {"check-pause", testCheckPause}, {"check-pi-dies", testCheckPiDies}, {"check-line-on-usb", testCheckLineOnUsb},
};

int main(void)
{
  int argc = __argc;
  char ** argv = __argv;
  setvbuf(stdout, NULL, _IONBF, 0);
  for (unsigned i = 0; i < COUNT(tests); i++)
  {
    if (argc > 1 && !strcmp(argv[1], "list")) puts(tests[i].name);
    else if (argc > 1 && !strcmp(argv[1], tests[i].name)) { simStart(tests[i].fn); printf("%u s simulated, %d failed\n", OS_GetTimeMs() / 1000, fails); exit(fails != 0); }
  }
  return 0;
}
