// Keyboard, Wi-Fi, turn off, vibration test. Package P5.
// The checks on the logs are the safety net: they may only become stricter
#include "tools.h"
#include "os_timer.h"
#include "qr.h"

//
// Keyboard (ui_keys.c, package P0)
//

static char typed[130];
static bool typedOk, typedEnd, typedHidden;
static uint8_t typedSize;
static void typeNow(void) { typedEnd = false; typedOk = uiTypeText("Test", "OK", typed, typedSize, typedHidden); typedEnd = true; }
static bool openKeys(void) { direct(typeNow); if (typedEnd) printf("SKIP P0 KEYS\n"); return !typedEnd; }  // the stand-in is back at once

static void testKeyboard(void)
{
  boot();
  // every character with touches
  char all[100]; for (int c = 0; c < 95; c++) all[c] = 0x20 + c;
  all[95] = 0;
  typedSize = 121; typedHidden = false; typed[0] = 0;
  if (!openKeys()) return;
  typeText(all);
  simPicture("keyboard-long-text");
  CHECK(typed[0] == 0);  // only OK gives the text back
  tapText("OK");
  CHECK(typedOk && strcmp(typed, all) == 0 && uiShows(PAGE_HOME));

  // limit, erase, back
  typedSize = 6; typed[0] = 0;
  openKeys();
  simPicture("keyboard-name");
  typeText("abcdefg");
  CHECK(shows("abcde") && !shows("abcdef"));
  simTouch(444, 234); simTouch(444, 234);
  CHECK(shows("abc") && !shows("abcd"));
  tapBack();
  CHECK(!typedOk && typed[0] == 0 && typed[1] == 0 && typed[4] == 0);

  // hidden
  typedSize = 65; typedHidden = true;
  openKeys();
  typeText("Secret-1");
  simPicture("keyboard-hidden"); CHECK(!shows("Secret-1"));
  tapText("Show");
  simPicture("keyboard-shown"); CHECK(shows("Secret-1"));

  // a message on top does not lose the text
  uiTell(I_NONE, "Hello", "Message");
  simRun(200); boxOk();
  CHECK(shows("Secret-1"));
  simPicture("keyboard-after-box");
  // a print from the Pi takes over
  octoPrinting = true; marlinFromHost("M118 P0 A1 action:print_start"); simRun(SEC(1));
  CHECK(printPage() && !typedOk && typed[0] == 0 && typed[7] == 0);
}

//
// Wi-Fi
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

static void scan(void) { goHome(); openPage(PAGE_NETS); simRun(100); CHECK(shows("Looking around")); simRun(SEC(4)); }

static void join(const char * name, const char * password)
{
  tapRow(name);
  if (password[0]) { typeText(password); tapText("Connect"); }
}

static void forget(void) { openPage(PAGE_ONLINE); tapId(5); simPicture("wifi-forget-question"); boxYes(); }

static const char * openName(void)
{
  for (int i = 0; i < wifiInfo->apCount; i++) if (wifiInfo->ap[i].security == 0) return wifiInfo->ap[i].name;
  fails++; printf("FAIL no open network\n"); return "";
}

static void testWifi(void)
{
  boot();
  scan(); CHECK(wifiInfo->apCount == 10); simPicture("wifi-list");

  // a password that is too short is not sent
  tapRow(wifiInfo->ap[0].name); typeText("short"); tapText("Connect"); simPicture("wifi-password-short"); CHECK(strstr(portLog(2), "JOIN") == NULL && shows("8 or more characters"));
  tapBack(); CHECK(uiShows(PAGE_NETS) && shows("Home Net"));  // the list is still there, no second search
  CHECK(!wifiLinkValidPassword("short") && !wifiLinkJoin("Home Net", "short") && strstr(portLog(2), "JOIN") == NULL);

  strcpy(typed, "shorter-1"); CHECK(memoryHas("shorter-", "1")); memset(typed, 0, sizeof typed);  // the search works
  CHECK(!strcmp(wifiInfo->ap[0].name, "Home Net")); join("Home Net", "shorter-1");
  CHECK(strstr(portLog(2), "JOIN 486F6D65204E6574 73686F727465722D31*") != NULL);
  simPicture("wifi-connecting");
  for (uint32_t i = 0; i < dmaL1DataTX[_USART3].cacheSize; i++) CHECK(dmaL1DataTX[_USART3].cache[i] == 0);  // send buffer is cleared
  CHECK(!memoryHas("shorter-", "1"));  // no variable of the firmware still has the password
  simRun(SEC(7));
  simPicture("wifi-connected");
  CHECK(!strcmp(wifiInfo->host, "ender5.local"));

  forget(); simRun(SEC(2));
  CHECK(strstr(portLog(2), "FORGET") != NULL && wifiInfo->state == WIFI_IDLE);

  // errors
  static const char * const ends[] = {"BADPASS", "NOTFOUND", "NOADDR", "FAIL"};
  for (int i = 0; i < 4; i++)
  {
    pi.joinResult = ends[i];
    scan(); join(openName(), "");  // open network, no question
    simRun(SEC(7));
    char n[40]; sprintf(n, "wifi-end-%s", ends[i]); simPicture(n);
    simRun(SEC(30));     // the message stays
    CHECK(wifiInfo->result == WIFI_RESULT_FAILED);
  }

  // a network by name
  pi.joinResult = "OK"; scan();
  tapRow("Other name"); typeText("My Net"); simPicture("wifi-other-name"); tapText("Next"); CHECK(boxOpen()); simPicture("wifi-other-password"); boxYes();  // no password: open network
  CHECK(strstr(portLog(2), "JOIN 4D79204E6574 -*") != NULL);
  simRun(SEC(7)); goHome();

  // the Pi dies while it is connected
  pi.alive = false; openPage(PAGE_NETS);
  simRun(SEC(300));
  CHECK(wifiLinkContact() == WIFI_CONTACT_SILENT);
  simPicture("wifi-silent");
  pi.alive = true; simRun(SEC(10));
  CHECK(wifiLinkContact() == WIFI_CONTACT_OK);
}

static void joinOpenNetwork(bool lostLine)
{
  scan(); piNoise = lostLine; join(openName(), ""); CHECK(wifiInfo->task == WIFI_TASK_JOIN);
}

static void testWifiLostLine(void)  // the join works, but an answer gets lost
{
  boot(); pi.joinTime = 15000;
  joinOpenNetwork(true);                              // damages "STATE JOINING"
  simRun(SEC(8)); simPicture("wifi-lost-joining");
  CHECK(wifiInfo->result != WIFI_RESULT_FAILED && wifiInfo->state == WIFI_JOINING);
  simRun(SEC(30)); simPicture("wifi-lost-1");
  CHECK(wifiInfo->state == WIFI_CONNECTED && wifiInfo->joinState == WIFI_CONNECTED && wifiInfo->result == WIFI_RESULT_DONE);

  joinOpenNetwork(false); simRun(SEC(10));                            // the final state does not arrive
  pi.alive = false; simRun(SEC(6)); pi.alive = true; simRun(SEC(60)); simPicture("wifi-lost-2");
  CHECK(wifiInfo->state == WIFI_CONNECTED && wifiInfo->joinState == WIFI_CONNECTED && !strcmp(wifiInfo->ip, "192.168.178.23"));
}

static void testWifiStarting(void)
{
  pi = (SIM_PI){.alive = false, .state = "OK", .joinResult = "OK", .joinTime = 5000, .apCount = 0};
  boot();
  openPage(PAGE_NETS);
  simRun(SEC(2)); simPicture("wifi-starting"); CHECK(wifiLinkContact() == WIFI_CONTACT_STARTING);
  simRun(SEC(60));
  pi.alive = true; simRun(SEC(7));
  CHECK(wifiInfo->state == WIFI_CONNECTED && !strcmp(wifiInfo->ip, "192.168.178.23"));
  scan(); simPicture("wifi-no-networks"); CHECK(wifiInfo->apCount == 0 && wifiInfo->result == WIFI_RESULT_DONE);
  pi.alive = false; scan(); simRun(SEC(20)); simPicture("wifi-search-silent"); CHECK(wifiInfo->result == WIFI_RESULT_SILENT);
}

//
// Turn off
//

static void turnOff(void) { openPage(PAGE_OFF); tapText("Turn off"); }

static void testTurnOff(void)
{
  boot(); marlin.nozzle = 200; marlin.nozzleTarget = 200; marlin.bedTarget = 60; simRun(SEC(5));
  openPage(PAGE_OFF); simPicture("turn-off-question"); tapText("Back"); CHECK(!uiInStack(PAGE_OFF) && marlin.nozzleTarget == 200);
  turnOff(); CHECK(uiShows(PAGE_OFF)); simRun(SEC(12));
  CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0);
  simPicture("turn-off-cooling");
  marlinFromHost("M104 S150"); simRun(SEC(12)); CHECK(marlin.nozzleTarget == 0);  // something heats again
  simRun(SEC(60)); CHECK(strstr(portLog(2), "POWEROFF") == NULL);
  tapText("Cancel"); CHECK(!uiInStack(PAGE_OFF));
  turnOff(); simRun(SEC(5));
  float at = 0;
  for (int i = 0; i < 6000 && !strstr(portLog(2), "POWEROFF"); i++) { simRun(100); at = marlin.nozzle; }
  CHECK(at < 50 && at > 45);
  simRun(SEC(1)); simPicture("turn-off-waiting");
  simTouch(240, 285); CHECK(uiShows(PAGE_OFF));                               // no way back while the Pi stops
  simRun(SEC(20)); simPicture("turn-off-waiting-2");
  simRun(SEC(12)); simPicture("turn-off-done");
  simTouch(240, 285); goHome(); openPage(PAGE_NETS); simRun(SEC(1)); simPicture("wifi-stopped");
}

static void testTurnOffHidden(void)  // OctoPrint prints, but the screen has not seen the start
{
  boot(); marlin.homed = true; pi.printing = true;
  marlin.nozzle = marlin.nozzleTarget = 210; marlin.bed = marlin.bedTarget = 60; octoPrinting = true; simRun(SEC(20));
  CHECK(!isPrinting());
  marlin.fan = 200; turnOff(); simRun(SEC(20)); simPicture("turn-off-working");
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 60 && marlin.fan == 200);  // nothing was touched
  boxOk(); CHECK(!uiInStack(PAGE_OFF));

  octoFeed = 20; simRun(SEC(60)); turnOff(); simRun(SEC(20));            // very slow moves
  CHECK(marlin.nozzleTarget == 210); boxOk();
  octoPrinting = false; octoFeed = 6000; simRun(SEC(120));

  marlinFromHost("M190 S90"); simRun(SEC(5)); turnOff(); simRun(SEC(20)); // it warms up, nothing moves
  CHECK(marlin.nozzleTarget == 210 && marlin.bedTarget == 90); boxOk(); CHECK(!uiInStack(PAGE_OFF));

  simRun(SEC(300)); marlin.nozzleTarget = 200; simRun(SEC(5));                       // only preheated
  turnOff(); simRun(SEC(2)); simPicture("turn-off-checking"); CHECK(marlin.nozzleTarget == 200);
  simRun(SEC(10)); CHECK(marlin.nozzleTarget == 0 && marlin.bedTarget == 0 && marlin.fan == 255 && uiShows(PAGE_OFF));
  startRemotePrint(); simRun(SEC(2)); CHECK(marlin.fan == 0 && marlin.nozzleTarget == 210);  // a print starts: its page opens, the cooling fan goes off
}

static void testTurnOffFault(void)  // heat that is not under control: cutting the power is what helps, so nobody may have to wait for a cool nozzle
{
  static const char * const says[] = {"Error:Heating Failed, system stopped! Heater_ID: E0\n", "Error:Printer halted. kill() called!\n"};
  boot(); marlin.nozzle = marlin.nozzleTarget = 230; simRun(SEC(5)); for (int i = 0; i < 2; i++) portRaw(0, says[i], strlen(says[i])); marlin.killed = true; simRun(SEC(1)); CHECK(uiShows(PAGE_PROBLEM)); marlin.afterKill = 0;
  tapText("Turn off"); simPicture("turn-off-fault-question"); tapText("Turn off"); simRun(SEC(2)); CHECK(uiShows(PAGE_OFF) && strstr(portLog(2), "POWEROFF") && shows("Switch it off") && !seenCut()[0]); simPicture("turn-off-fault");
  for (int i = 0; i < 40 && !shows("You can switch off now"); i++) simRun(SEC(1)); CHECK(shows("You can switch off now") && !shows("is cool") && marlin.afterKill == 0); simPicture("turn-off-fault-done");
  tapBack(); simRun(SEC(1)); CHECK(uiHalted() && uiShows(PAGE_PROBLEM));  // N7

  // only the wire to the screen: E8 says the same
  marlinRestart(); simRun(SEC(12)); while (boxOpen()) boxOk(); goHome(); startRemotePrint(); marlin.mute = marlin.deaf = true; simRun(SEC(40)); CHECK(uiShows(PAGE_PROBLEM) && shows("E8") && !uiHalted());
  tapText("Turn off"); tapText("Turn off"); simRun(SEC(2)); CHECK(uiShows(PAGE_OFF) && shows("Switch it off") && !shows("minutes"));
}

static void testTurnOffOther(void)
{
  boot();
  pi.printing = true;  // OctoPrint prints, but the screen does not know it
  turnOff(); simRun(SEC(2)); simPicture("turn-off-refused"); boxOk(); CHECK(!uiInStack(PAGE_OFF));
  pi.alive = false;    // no answer
  turnOff(); simRun(SEC(9)); CHECK(uiShows(PAGE_OFF)); simRun(SEC(35)); simPicture("turn-off-done-no-pi");
  goHome();
  marlin.nozzle = 180; simRun(SEC(5)); marlin.alive = false;  // the printer does not answer
  turnOff(); simRun(SEC(60)); if (boxOpen()) boxOk();
  simRun(SEC(2)); simPicture("turn-off-no-temperature");
  CHECK(turnOffSecondsLeft(OS_GetTimeMs()) > 600 && shows("Do not use the switch yet") && shows("Smell or smoke? Switch it off.") && !seenCut()[0]);
  goHome(); simRun(SEC(1)); CHECK(uiShows(PAGE_HOME) && shows("Temperature unknown") && !seenCut()[0]); simPicture("home-no-temperature");
  marlin.alive = true; simRun(SEC(20));
  infoMenu.cur = 0; simRun(SEC(1)); pi.printing = false; marlin.nozzle = 205; marlin.homed = true;
  startRemotePrint();
  openPage(PAGE_OFF); CHECK(!uiShows(PAGE_OFF) && printPage() && isPrinting());
}

//
// Vibration test
//

static const char * startText(void) { return shows("Start the test") ? "Start the test" : "Test again"; }
static bool hasStart(void)          { return canTap(startText()); }
static bool noStart(void)           { return !shows("Start the test") && !shows("Test again"); }
static void tapStart(void)          { tapText(startText()); CHECK(boxOpen() && shows("Is the bed empty?") && !vibrationIsBusy()); boxNo(); }  // the yellow button is "Start"

// the main button: Start, or Done at the end. Nothing if it is not possible now
static void keyLeft(void)      { if (vibrationState() == VIBRATION_ENDED) tapText("Done"); else if (hasStart()) tapStart(); }
static void keyRight(void)     { if (vibrationState() == VIBRATION_ENDED) tapText("Again"); else tapBack(); }
static void keyStop(void)      { tapText("Stop"); }
static void startAndStop(void) { tapStart(); tapText("Stop"); }  // at once, before the Pi has answered
static void randomKey(void)    { simTouch(rand() % LCD_WIDTH, rand() % 3 ? 285 : rand() % LCD_HEIGHT); }

static void openVibration(void) { goHome(); openPage(PAGE_VIB); CHECK(uiShows(PAGE_VIB)); simRun(500); }
static void leftIt(void) { CHECK(!uiInStack(PAGE_VIB) && vibrationState() == VIBRATION_CLOSED); goHome(); }
static void waitFor(const char * state, char axis) { for (int i = 0; i < 5000 && (strcmp(piShapeState(), state) || (axis && wifiInfo->shape.axis != axis)); i++) simRun(100); CHECK(!strcmp(piShapeState(), state)); simRun(1500); }
static void waitEnd(void) { for (int i = 0; i < 5000 && vibrationIsBusy(); i++) simRun(100); CHECK(vibrationState() == VIBRATION_ENDED); simRun(500); }
static VIBRATION_END ended(void) { CHECK(vibrationState() == VIBRATION_ENDED); return vibrationEnd()->end; }

static void testVibration(void)
{
  boot(); openVibration();
  simPicture("vibration-ask"); CHECK(shows("Not measured yet"));
  CHECK(!shape.starts);
  simRun(SEC(130)); CHECK(simLight == 40 && uiShows(PAGE_VIB)); simTouch(10, 200); CHECK(simLight == 70);  // here it dims off
  keyRight(); leftIt(); portLogClear(2); simRun(SEC(30)); CHECK(!strstr(portLog(2), "SHAPE"));             // quiet while it is closed

  openVibration(); marlinLogClear(); keyLeft(); simRun(SEC(2)); simPicture("vibration-homing"); CHECK(vibrationState() == VIBRATION_RUNNING);
  waitFor("SHAKING", 'X'); simPicture("vibration-shaking-x"); CHECK(marlinShakes());
  // nothing leads away from here
  for (int i = 0; i < 100; i++) { int x = rand() % LCD_WIDTH, y = rand() % 236; simTouch(x, y); CHECK(uiShows(PAGE_VIB) && vibrationIsBusy()); }
  simRun(SEC(20)); waitFor("SHAKING", 'Y'); simPicture("vibration-shaking-y");
  waitFor("THINKING", 'Y'); simPicture("vibration-thinking");
  waitFor("SAVING", 0); simPicture("vibration-saving");
  CHECK(simLight == 70);  // nobody touched it for more than 2 minutes
  waitEnd(); simPicture("vibration-done");
  CHECK(ended() == VIBRATION_END_DONE && vibrationEnd()->x == 451 && vibrationEnd()->y == 382 && shows("45.1") && shows("38.2"));
  CHECK(!marlinSaw("M496") && !marlinSaw("M84") && shape.starts == 1 && shape.stops == 0);  // the screen itself sends nothing to the printer
  simRun(SEC(90)); CHECK(ended() == VIBRATION_END_DONE && !strcmp(piShapeState(), "IDLE"));  // the Pi forgets the result, the page does not
  keyRight(); simPicture("vibration-again"); CHECK(vibrationState() == VIBRATION_ASK && shows("45.1 Hz") && shows("38.2 Hz"));
  keyRight(); leftIt();
}

static void testVibrationFailed(void)
{
  static const char * const codes[] = {"NOPLUGIN", "NOOCTO", "NOPRINTER", "NOSENSOR", "HOT", "PRINTING", "UNCLEAR", "LOST", "PRINTER", "INTERNAL", "NEWWORD"};
  char name[60];
  boot();
  for (unsigned i = 0; i < COUNT(codes); i++)  // refused, or not possible at all
  {
    shape.refuse = codes[i]; openVibration(); keyLeft(); simRun(SEC(2));
    CHECK(ended() == VIBRATION_END_FAILED && !strcmp(piShapeState(), "FAILED"));
    sprintf(name, "vibration-failed-%s", codes[i]); simPicture(name); CHECK(shows(".") && noStart());
    keyRight(); CHECK(vibrationState() == VIBRATION_ASK && hasStart()); shape.refuse = NULL;
    shape.none = codes[i]; simRun(SEC(2)); CHECK(noStart());
    if (i == 0) simPicture("vibration-not-possible");
    keyLeft(); CHECK(vibrationState() == VIBRATION_ASK);  // no Start
    shape.none = NULL; keyRight(); leftIt();
  }

  int before = shape.starts;
  marlin.nozzle = marlin.nozzleTarget = 180; openVibration(); keyLeft(); simRun(SEC(6)); simPicture("vibration-hot"); CHECK(ended() == VIBRATION_END_FAILED && shows("Nozzle 180\xC2\xB0"));
  marlin.nozzle = 25; marlin.nozzleTarget = 0; simRun(SEC(6)); CHECK(shows("Nozzle 25\xC2\xB0"));

  shape.end = "UNCLEAR"; keyRight(); keyLeft(); simRun(SEC(3)); CHECK(vibrationState() == VIBRATION_RUNNING); waitEnd(); CHECK(ended() == VIBRATION_END_FAILED && shows("not clear"));
  CHECK(shape.starts == before + 2 && !marlinSaw("M496"));
  keyLeft(); leftIt();
}

static void testVibrationStop(void)
{
  boot(); shape.x = 400; shape.y = 300;
  static const struct { const char * state; char axis; } at[] = {{"HOMING", 'X'}, {"SHAKING", 'X'}, {"THINKING", 'X'}, {"HOMING", 'Y'}, {"SHAKING", 'Y'}, {"SAVING", 0}};
  for (unsigned i = 0; i < COUNT(at); i++)
  {
    openVibration(); keyLeft(); waitFor(at[i].state, at[i].axis); int aborted = marlin.aborted; bool shook = marlinShakes();
    keyStop(); simRun(SEC(1));
    CHECK(ended() == VIBRATION_END_STOPPED && !strcmp(piShapeState(), "STOPPED") && shape.x == 400 && !marlinShakes() && marlin.aborted == aborted + shook);
    if (i == 0) simPicture("vibration-stopped");
    CHECK(shows("Nothing was changed"));  // also at the end: the Pi says "STOPPED" only if that is true
    CHECK(!marlinSaw("M496") && !marlinSaw("M84 X"));  // the Pi did it. "M84 S120" is the wish of the screen after a start
    simRun(SEC(30)); CHECK(!marlinShakes());
    keyLeft(); leftIt();
  }

  // Stop at once, before the Pi has answered
  int starts = shape.starts, stops = shape.stops;
  openVibration(); startAndStop(); simRun(SEC(3));
  CHECK(ended() == VIBRATION_END_STOPPED && shape.starts == starts + 1 && shape.stops == stops + 1 && !strcmp(piShapeState(), "STOPPED"));
  keyLeft(); leftIt();

  // the line with STOP gets lost
  openVibration(); keyLeft(); waitFor("SHAKING", 'X'); piDeaf = 1; keyStop(); simPicture("vibration-stopping"); simRun(SEC(6)); CHECK(ended() == VIBRATION_END_STOPPED && !strcmp(piShapeState(), "STOPPED") && !marlinShakes());
  keyLeft(); leftIt();
}

static void testVibrationNoise(void)  // lines get lost in both directions, START is not repeated without looking
{
  boot(); openVibration();
  for (int i = 1; i <= 3; i++)
  {
    int starts = shape.starts;
    piNoise = i; keyLeft(); simRun(SEC(9)); CHECK(vibrationState() == VIBRATION_RUNNING && shape.starts == starts + 1);  // only the answers were lost
    keyStop(); simRun(SEC(2)); keyRight(); CHECK(vibrationState() == VIBRATION_ASK);
    starts = shape.starts; piDeaf = i; keyLeft(); simRun(SEC(11)); CHECK(vibrationState() == VIBRATION_RUNNING && shape.starts == starts + 1);
    keyStop(); simRun(SEC(2)); keyRight();
  }
  shape.lazy = true; keyLeft(); simRun(SEC(2)); CHECK(vibrationState() == VIBRATION_RUNNING);  // the first answer is still "STOPPED"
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
  keyLeft(); leftIt();
}

static void testVibrationSilent(void)
{
  // the Pi starts together with the printer
  pi = (SIM_PI){.alive = false, .state = "OK", .joinResult = "OK", .joinTime = 5000, .apCount = 0};
  boot(); openVibration(); simRun(SEC(6)); simPicture("vibration-pi-starting"); keyLeft(); CHECK(vibrationState() == VIBRATION_ASK);
  pi.alive = true; shape.none = "NOOCTO"; simRun(SEC(6)); CHECK(shows("OctoPrint is not ready")); shape.none = NULL; simRun(SEC(2)); CHECK(hasStart());
  pi.alive = false; simRun(SEC(15)); CHECK(noStart()); simRun(SEC(300)); simPicture("vibration-silent"); keyLeft(); CHECK(vibrationState() == VIBRATION_ASK);
  pi.alive = true; simRun(SEC(8)); CHECK(hasStart());

  // no answer from the moment of Start
  pi.alive = false; keyLeft(); simRun(SEC(20)); CHECK(ended() == VIBRATION_END_SILENT); simPicture("vibration-ended-silent");
  keyLeft(); leftIt();
  int starts = shape.starts; pi.alive = true; simRun(SEC(30)); CHECK(shape.starts == starts && shape.stops > 0);  // no late START, but a STOP to be sure
}

static void testVibrationOld(void)  // an old program on the Pi
{
  shape.old = true; boot(); openVibration(); simPicture("vibration-wait"); simRun(SEC(6)); simPicture("vibration-old-pi"); CHECK(shows("too old")); keyLeft(); CHECK(vibrationState() == VIBRATION_ASK);
  keyRight(); leftIt(); simRun(SEC(1)); CHECK(wifiLinkContact() == WIFI_CONTACT_OK);
  shape.old = false; openVibration(); simRun(SEC(1)); CHECK(hasStart()); keyRight(); leftIt();
}

static void testVibrationPiDies(void)
{
  boot(); openVibration();
  // it is silent for a while, then it goes on
  keyLeft(); waitFor("SHAKING", 'X'); pi.alive = false; simRun(SEC(15)); simPicture("vibration-in-doubt"); CHECK(vibrationState() == VIBRATION_RUNNING);
  pi.alive = true; simRun(SEC(8)); CHECK(vibrationState() == VIBRATION_RUNNING && shows("%") && !marlinSaw("M496"));

  // it is dead, the user presses Stop: the screen ends the shaking itself
  pi.alive = false; simRun(SEC(10)); CHECK(marlinShakes()); keyStop(); simRun(SEC(5)); CHECK(!marlinShakes());
  simRun(SEC(2)); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlin.homed && !marlin.turned);
  simPicture("vibration-stopped-alone"); keyLeft(); leftIt(); piRestart(); pi.alive = true; simRun(SEC(20));

  // the same while it saves: nobody can tell what the printer has now
  openVibration(); keyLeft(); waitFor("SAVING", 0); simRun(SEC(1)); pi.alive = false; keyStop(); simRun(SEC(7)); CHECK(ended() == VIBRATION_END_STOPPED && shows("may have new values")); simPicture("vibration-stopped-late");
  keyLeft(); leftIt(); piRestart(); pi.alive = true; simRun(SEC(20));

  // the same while it is homing: Marlin takes M496 only after that
  openVibration(); keyLeft(); simRun(SEC(5)); pi.alive = false; marlinLogClear(); keyStop(); simRun(SEC(6)); CHECK(vibrationState() == VIBRATION_STOPPING);
  waitEnd(); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlinShakes()); simRun(SEC(30)); CHECK(!marlinShakes());
  keyLeft(); leftIt(); piRestart(); pi.alive = true; simRun(SEC(20));

  // it is dead and nobody presses Stop
  openVibration(); keyLeft(); waitFor("SHAKING", 'X'); pi.alive = false; marlinLogClear(); simRun(SEC(110)); CHECK(vibrationState() == VIBRATION_RUNNING && !marlinShakes());
  waitEnd(); CHECK(ended() == VIBRATION_END_SILENT && marlinSaw("M84 X Y")); keyLeft(); leftIt(); piRestart(); pi.alive = true; simRun(SEC(20));

  // it starts again in the middle
  openVibration(); keyLeft(); waitFor("SHAKING", 'X'); marlinLogClear(); piRestart(); simRun(SEC(35)); CHECK(vibrationState() == VIBRATION_RUNNING);
  pi.alive = true; shape.none = "NOOCTO"; simRun(SEC(10)); shape.none = NULL; waitEnd();
  CHECK(ended() == VIBRATION_END_INTERRUPTED && marlinSaw("M496") && marlinSaw("M84 X Y") && !marlinShakes()); simPicture("vibration-interrupted");
  keyRight(); CHECK(vibrationState() == VIBRATION_ASK);

  // OctoPrint is too slow for some answers while it calculates
  keyLeft(); waitFor("THINKING", 'X'); marlinLogClear(); shape.none = "NOOCTO"; simRun(SEC(12)); CHECK(vibrationState() == VIBRATION_RUNNING); shape.none = NULL; simRun(SEC(2)); CHECK(shows("%"));
  waitEnd(); CHECK(ended() == VIBRATION_END_DONE && !marlinSaw("M496")); keyLeft(); leftIt();
}

static void testVibrationCut(void)  // the Pi lives and goes on, only its wires to the screen are dead
{
  static const struct { const char * state; char axis; } at[] = {{"SHAKING", 'X'}, {"THINKING", 'X'}, {"HOMING", 'Y'}, {"THINKING", 'Y'}};
  boot();
  for (unsigned i = 0; i < COUNT(at); i++)
  {
    openVibration(); keyLeft(); waitFor(at[i].state, at[i].axis); piCut = true; int tests = marlin.tests; marlinLogClear();
    keyStop(); waitEnd(); CHECK(ended() == VIBRATION_END_STOPPED && marlinSaw("M118 P2 vibration-check stop"));
    simRun(SEC(120)); CHECK(!strcmp(piShapeState(), "STOPPED") && marlin.tests == tests && !marlinShakes() && !marlin.turned && !marlin.homed);  // no Y after X, no saving
    piCut = false; keyLeft(); leftIt(); simRun(SEC(10));
  }
}

static void testVibrationNotSimple(void)
{
  boot(); shape.notSimple = true; openVibration(); keyLeft(); waitEnd(); simPicture("vibration-done-not-simple");
  CHECK(ended() == VIBRATION_END_DONE && shows("45.1") && shows("often unsure")); keyLeft(); leftIt();
}

static void testVibrationBoxes(void)  // message boxes over the page
{
  boot(); openVibration(); popupReminder(DIALOG_TYPE_INFO, "Hello", "Message"); simRun(200); boxOk(); CHECK(uiShows(PAGE_VIB) && hasStart());
  keyLeft(); waitFor("SHAKING", 'X');
  portRaw(0, "Error:Something that is no halt\n", 32); simRun(500); CHECK(boxOpen()); simPicture("vibration-printer-error");
  simRun(SEC(130)); CHECK(simLight != 40);  // stays bright behind the box
  shape.end = "PRINTER"; simRun(SEC(200)); CHECK(boxOpen()); boxOk(); CHECK(uiShows(PAGE_VIB) && ended() == VIBRATION_END_FAILED && shows("reported a problem"));
  shape.end = NULL; keyRight();
  portRaw(0, "echo:Unknown command: \"M999\"\n", 29); portRaw(0, "//action:notification Hello there\n", 34); simRun(SEC(1)); CHECK(uiShows(PAGE_VIB));
  marlinFromHost("G29"); simRun(SEC(80)); CHECK(uiShows(PAGE_VIB)); keyLeft(); waitFor("SHAKING", 'X'); keyStop(); simRun(SEC(2)); keyLeft(); CHECK(uiShows(PAGE_HOME));
}

static void testVibrationPrint(void)  // OctoPrint starts a print meanwhile
{
  boot(); openVibration(); keyLeft(); waitFor("SHAKING", 'X');
  static const char * const lines[] = {"M82", "M140 S60", "M104 S210", "G28", "M190 S60", "M109 S210"};
  marlin.nozzle = 205; marlin.bed = 58; marlinLogClear(); octoStart(lines, COUNT(lines)); simRun(SEC(3));
  CHECK(printPage() && isPrintingFromRemoteHost() && !strcmp(piShapeState(), "STOPPED") && !marlinShakes() && !marlinSaw("M84 X Y"));
  simRun(SEC(60)); CHECK(octoPrinting && marlin.pos[3] > 3);
  openPage(PAGE_VIB); CHECK(!uiShows(PAGE_VIB) && printPage() && vibrationState() == VIBRATION_CLOSED);  // not while it prints
  simPicture("vibration-not-while-printing");
  pressStop(); simRun(SEC(8)); CHECK(!isPrinting() && !octoPrinting);

  // with a box in between, and with only the question on the screen
  infoMenu.cur = 0; simRun(SEC(120)); marlin.nozzle = marlin.bed = 25; simRun(SEC(5)); openVibration(); octoStart(lines, 1); simRun(SEC(2)); CHECK(printPage() && vibrationState() == VIBRATION_CLOSED);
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
    if (boxOpen()) { if (shows("OK") || rand() % 2) boxNo(); else boxYes(); }
    if (isPrinting()) { octoAlive = octoOnline = true; direct(abortPrint); do simRun(SEC(15)); while (marlinShakes()); }  // a print right after a restart of the Pi waits for the shaking
    if (!uiShows(PAGE_VIB))
    {
      CHECK(!vibrationIsBusy());
      infoMenu.cur = 0; simRun(500); marlin.nozzle = marlin.bed = 25; marlin.nozzleTarget = marlin.bedTarget = 0; openPage(PAGE_VIB); simRun(SEC(2));
    }
    if (!vibrationIsBusy() || (rand() % 10 == 0 && i / 100 % 3 != 2)) randomKey();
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
// The test by hand, page SHAPE
//

static void openHand(void) { goHome(); openPage(PAGE_SHAPE); CHECK(uiShows(PAGE_SHAPE)); simRun(1500); }
static void startHand(const char * row) { tapRow(row); CHECK(boxOpen() && shows("Is everything tight?") && shows("3 minutes")); boxNo(); }  // yellow is "Start"
static void untilShakes(void) { for (int i = 0; i < 600 && !marlinShakes(); i++) simRun(100); simRun(1000); CHECK(marlinShakes()); }
static int toneShown(void) { const SEEN * s; int n = seenAll(&s); for (int i = 0; i < n; i++) if (!s[i].button && strstr(s[i].text, " Hz")) return atoi(s[i].text); return -1; }
static int toneReal(void) { return lroundf(5 * powf(2, (os_counter.ms - marlin.shakeStart) / 40000.0f)); }
static void headIsFree(void) { simRun(SEC(1)); CHECK(!marlinShakes() && !marlin.homed && !marlin.turned && marlinSaw("M84 X Y") && !uiPrinterInUse() && !printGuardStops()); }

static void testHand(void)
{
  boot(); openHand(); simPicture("hand-list");
  tapRow("Shake left and right"); simPicture("hand-question"); CHECK(boxOpen() && !uiJobRuns()); boxYes(); CHECK(uiShows(PAGE_SHAPE) && !marlin.tests);  // not yet

  // other values, then back at the question
  tapRow("Shake left and right"); tapText("Change"); simPicture("hand-change"); CHECK(shows("Up to: 100 Hz") && shows("Hold each tone: 5"));
  tapRow("Strength: 60"); simPicture("hand-strength"); tapId(3); tapBack(); CHECK(boxOpen()); boxYes();

  // the whole test
  marlinLogClear(); startHand("Shake left and right"); simRun(SEC(1)); simPicture("hand-homing"); CHECK(uiJobRuns() && uiPrinterInUse() && marlinSaw("M495 X F5 T100 O40 A60 C5 S") && !canTap("Now it is worst"));
  untilShakes(); int worst = 0;
  for (int i = 0; i < 165; i++)
  { // it tells the tone that Marlin makes now
    int now = toneShown(); if (abs(now - toneReal()) > 1) { CHECK(abs(now - toneReal()) <= 1); break; }
    if (now >= 38 && !worst) { simPicture("hand-shaking"); worst = toneShown(); tapText("Now it is worst"); simPicture("hand-worst"); CHECK(shows("Worst at 38 Hz")); }
    simRun(SEC(1));
  }
  CHECK(!marlinSaw("M496") && marlinShakes());
  for (int i = 0; i < 300 && uiJobRuns(); i++) simRun(100);
  CHECK(marlin.aborted == 0 && marlinSaw("M496") && boxOpen() && shows("Calm 38 Hz")); simPicture("hand-calm"); headIsFree();
  boxNo(); simRun(SEC(2)); CHECK(uiShows(PAGE_SHAPE) && marlinValue("M593X", 'F') == 38 && marlinValue("M593Y", 'F') == 0 && uiUnsaved); simPicture("hand-list-after");

  // a tone that cannot be calmed
  marlinLogClear(); startHand("Shake front and back"); untilShakes(); CHECK(marlinSaw("M495 Y F5") && !canTap("Now it is worst") && shows("20 to 100 Hz")); simPicture("hand-front"); tapText("Stop"); simPicture("hand-stopping"); simRun(SEC(3));
  CHECK(!boxOpen() && marlin.aborted == 1 && marlinValue("M593Y", 'F') == 0); headIsFree();
}

static void testHandStop(void)
{
  boot(); openHand();
  // while it homes: Marlin does not listen, so the stop comes after that
  marlinLogClear(); startHand("Shake left and right"); simRun(SEC(2)); tapText("Stop"); simRun(SEC(4)); CHECK(uiJobStopping() && shows("finds its start first") && canTap("Emergency stop")); simPicture("hand-stop-homing");
  tapText("Emergency stop"); CHECK(boxOpen()); boxNo(); CHECK(uiJobRuns());
  for (int i = 0; i < 400 && uiJobRuns(); i++) simRun(100);
  CHECK(marlinSaw("M496") && marlin.aborted == 1 && uiShows(PAGE_SHAPE) && !boxOpen()); headIsFree();
  // directly after Start, nothing is sent yet or just now
  startHand("Shake left and right"); tapText("Stop"); for (int i = 0; i < 400 && uiJobRuns(); i++) simRun(100); simRun(SEC(1)); CHECK(!marlinShakes() && !uiJobRuns() && uiShows(PAGE_SHAPE)); simRun(SEC(30)); CHECK(!marlinShakes());
  // in the last seconds, when it has ended by itself
  int before = marlin.aborted; startHand("Shake left and right"); untilShakes(); while (marlinShakes()) simRun(500); simRun(SEC(1)); tapText("Stop"); simRun(SEC(2)); CHECK(!uiJobRuns() && marlin.aborted == before && !uiHalted()); headIsFree();

  // everything closes: the test ends all the same
  marlinLogClear(); startHand("Shake left and right"); untilShakes(); goHome(); simRun(SEC(3)); CHECK(!uiJobRuns() && marlinSaw("M496") && !boxOpen()); headIsFree();
  // a message on top of it: the test goes on, and its page is there again
  openHand(); startHand("Shake left and right"); untilShakes(); popupReminder(DIALOG_TYPE_INFO, "Hello", "Message"); simRun(200); boxOk(); CHECK(uiJobRuns() && canTap("Stop")); tapText("Stop"); simRun(SEC(3)); CHECK(!uiJobRuns()); headIsFree();

  // this printer does not know it
  startHand("Shake left and right"); simRun(SEC(1)); portRaw(0, "echo:Unknown command: \"M495 X F5 T100 O40 A60 C5 S\"\n", 52); for (int i = 0; i < 600 && uiJobRuns(); i++) simRun(100);
  simRun(300); CHECK(!uiJobRuns() && boxOpen() && shows("does not have this test")); boxOk(); simRun(SEC(20)); CHECK(!marlinShakes());

  // no answer to M496: nobody knows if it still shakes
  openHand(); startHand("Shake left and right"); untilShakes(); marlin.mute = true; tapText("Stop"); simRun(SEC(40)); simPicture("hand-no-answer"); CHECK(!uiJobRuns() && boxOpen() && shows("Does it still shake?") && marlinSaw("M496")); boxOk();
}

static void testHandForeign(void)  // a print of OctoPrint begins meanwhile
{
  boot(); openHand(); startHand("Shake left and right"); untilShakes(); marlinLogClear();
  startRemotePrint(); simRun(SEC(2)); CHECK(!uiJobRuns() && printPage() && !marlinSaw("M84 X Y"));  // its motors stay on
}

//
// A Pi with the new program
//

static void testNewPi(void)
{
  char curve[2][81];
  for (int i = 0; i < 40; i++)
  { // two peaks, at 45 and 38 Hz
    float hz = 15 + i * 105 / 39.0f;
    sprintf(curve[0] + 2 * i, "%02X", (int) (255 / (1 + powf((hz - 45) / 5, 2)))); sprintf(curve[1] + 2 * i, "%02X", (int) (200 / (1 + powf((hz - 38) / 7, 2)) + 40 / (1 + powf((hz - 80) / 6, 2))));
  }
  disk.on = true; disk.curve[0] = curve[0]; disk.curve[1] = curve[1]; boot(); pi.state = "OK"; shape.x = 451; shape.y = 382; simRun(SEC(8));
  CHECK(piLive.state == PI_READY && piLive.wifi == WIFI_GOOD && piLive.weekday == 3 && shows("14:0"));  // the clock in the header
  openVibration(); simRun(SEC(1)); simPicture("vibration-chart"); CHECK(shows("45.1 Hz") && canTap("Test again") && (!PI_CURVES || (piCurveReady[0] && piCurveReady[1] && shows("40"))));
  uiSetTheme(true); uiDirtyAll(); simPicture("vibration-chart-light"); uiSetTheme(false);
  keyLeft(); waitFor("SHAKING", 'X'); waitEnd(); simRun(SEC(1)); simPicture("vibration-done-chart"); CHECK((!PI_CURVES || piCurveReady[0]) && shows("Measured and saved")); keyLeft(); leftIt();
  disk.curve[1] = NULL; openVibration(); piWantCurves(); simRun(SEC(1)); CHECK(!piCurveReady[1] && shows("38.2 Hz")); simPicture("vibration-one-curve"); keyRight(); leftIt();

  // the page with the QR code: every point as the code has it, light and dark
  uint8_t rows[4 * QR_SIZE]; CHECK(qrMake("http://192.168.178.23", rows));
  for (int light = 0; light < 2; light++)
  {
    uiSetTheme(light); openPage(PAGE_ONLINE); simRun(300); simPicture(light ? "online-light" : "online"); CHECK(shows("ender5.local") && shows("or 192.168.178.23") && shows("Home Net"));
    int wrong = 0; uint16_t white = simPixel(30, 70);
    for (int y = -4; y < QR_SIZE + 4; y++) for (int x = -4; x < QR_SIZE + 4; x++)
      wrong += (simPixel(42 + 5 * x, 83 + 5 * y) != white) != (x >= 0 && y >= 0 && x < QR_SIZE && y < QR_SIZE && (rows[4 * y + x / 8] & 0x80 >> x % 8));
    CHECK(white == 0xFFFF && wrong == 0); goHome();
  }
  uiSetTheme(false);

  // from the list back to it, and to another network
  openPage(PAGE_ONLINE); tapText("Other Wi-Fi"); simRun(SEC(4)); CHECK(uiShows(PAGE_NETS) && !uiInStack(PAGE_ONLINE) && shows("Connected")); simPicture("wifi-list-connected"); tapRow("Home Net"); CHECK(uiShows(PAGE_ONLINE) && !uiInStack(PAGE_NETS)); tapText("Done"); CHECK(uiShows(PAGE_HOME));
  // back to the last page of the list, with a name that no letter can be read of
  pi.joinResult = "BADPASS"; scan(); tapRow("Net 07"); typeText("wrong-password"); tapText("Connect"); simRun(SEC(8)); CHECK(uiShows(PAGE_JOIN) && shows("Wrong password")); tapText("Type it again"); CHECK(!uiShows(PAGE_JOIN) && uiInStack(PAGE_PASS) && shows("Password for Net 07")); simPicture("wifi-password");
  tapBack(); CHECK(uiShows(PAGE_NETS)); goHome();
  // the Wi-Fi is lost: the page says so and the mark is crossed
  pi.state = "IDLE"; disk.wifi = false; openPage(PAGE_ONLINE); simRun(SEC(15)); simPicture("online-lost"); CHECK(shows("Not connected") && piLive.wifi == WIFI_LOST); tapText("Choose a Wi-Fi"); CHECK(uiShows(PAGE_NETS));
}

const TEST tests[] = {
  {"keyboard", testKeyboard}, {"wifi", testWifi}, {"wifi-starting", testWifiStarting}, {"wifi-lost-line", testWifiLostLine},
  {"turn-off", testTurnOff}, {"turn-off-other", testTurnOffOther}, {"turn-off-fault", testTurnOffFault}, {"turn-off-hidden", testTurnOffHidden}, {"vibration", testVibration},
  {"vibration-failed", testVibrationFailed}, {"vibration-stop", testVibrationStop}, {"vibration-noise", testVibrationNoise},
  {"vibration-silent", testVibrationSilent}, {"vibration-old-pi", testVibrationOld}, {"vibration-pi-dies", testVibrationPiDies},
  {"vibration-cut", testVibrationCut}, {"vibration-not-simple", testVibrationNotSimple}, {"vibration-boxes", testVibrationBoxes},
  {"vibration-print", testVibrationPrint}, {"vibration-random", testVibrationRandom},
  {"hand", testHand}, {"hand-stop", testHandStop}, {"hand-foreign", testHandForeign}, {"new-pi", testNewPi}, {0}
};
