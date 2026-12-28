// Tests for WiFiLink.c, PiLink.c, TurnOff.c, Vibration.c and qr.c: no screen, no hardware
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "TurnOff.h"
#include "Vibration.h"
#include "WiFiLink.h"
#include "PiLink.h"
#include "Pictures.h"
#include "qr.h"

static uint32_t now = 0;
static char sent[1 << 16];
static char txBuffer[256];
static bool txBusy = false;
static int checks = 0, fails = 0;

#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static uint32_t getMs(void) { return now; }
static void send(const char * l) { strcat(sent, l); strcpy(txBuffer, l); }
static bool wipe(void) { if (txBusy) return false; memset(txBuffer, 0, sizeof txBuffer); return true; }
static const WIFI_LINK_IO io = {getMs, send, wipe};

static void raw(const char * s) { wifiLinkReceive(s, strlen(s)); }
static void line(char * out, const char * body)
{
  unsigned char x = 0;
  sprintf(out, "@W %s", body);
  for (char * p = out; *p; p++) x ^= (unsigned char) *p;
  sprintf(out + strlen(out), "*%02X\n", x);
}
static void say(const char * body) { char s[400]; line(s, body); raw(s); }
static void run(uint32_t ms) { while (ms--) { now++; wifiLinkTick(); } }
static bool was(const char * body) { char s[400]; line(s, body); return strstr(sent, s) != NULL; }
static int count(const char * t) { int n = 0; for (const char * p = sent; (p = strstr(p, t)); p++) n++; return n; }
static void fresh(void) { now = 0; sent[0] = 0; txBusy = false; memset(txBuffer, 0, sizeof txBuffer); wifiLinkInit(&io); }
static void contact(void) { fresh(); run(1); say("HELLO 1 PI"); say("STATE IDLE"); sent[0] = 0; }

static void testExamples(void)
{
  fresh();
  run(1);
  CHECK(strcmp(sent, "@W HELLO 1*64\n") == 0);
  contact();
  CHECK(wifiLinkJoin("Home", "password1"));
  CHECK(strcmp(sent, "@W JOIN 486F6D65 70617373776F726431*4D\n") == 0);
}

static void testStart(void)
{
  fresh();
  run(1);
  CHECK(wifiLinkContact() == WIFI_CONTACT_STARTING);
  run(60000);
  CHECK(count("HELLO") >= 11 && count("HELLO") <= 14);  // keeps trying
  CHECK(wifiLinkContact() == WIFI_CONTACT_STARTING);
  say("HELLO 1 PI");
  CHECK(wifiLinkContact() == WIFI_CONTACT_OK);
  fresh();
  run(WIFI_STARTUP_MS + 10);
  CHECK(wifiLinkContact() == WIFI_CONTACT_SILENT);
  sent[0] = 0;
  run(60000);
  CHECK(sent[0] == 0);  // quiet later...
  wifiLinkWatch(true);
  run(20000);
  CHECK(count("HELLO") >= 3);  // ...but it asks while a Wi-Fi screen is open
  say("HELLO 1 ESP32");
  CHECK(was("STATUS"));
  say("STATE OK");
  CHECK(wifiLinkContact() == WIFI_CONTACT_OK && wifiInfo->state == WIFI_CONNECTED);
  // one lost answer is no alarm, two are
  run(WIFI_POLL_MS + WIFI_ANSWER_MS + 10);
  CHECK(wifiLinkContact() == WIFI_CONTACT_OK);
  run(WIFI_POLL_MS + WIFI_ANSWER_MS + 10);
  CHECK(wifiLinkContact() == WIFI_CONTACT_SILENT);
}

static void testBadLines(void)
{
  contact();
  WIFI_INFO before = *wifiInfo;
  char s[400];

  static const char * const bad[] = {
    "", "\n", "\r\n", "*", "@W \n", "@W HELLO 1 PI\n", "@W HELLO 1 PI*\n", "@W HELLO 1 PI*0\n", "ok\n", "G28\n", "M104 S240\n",
    "@W HELLO 1 PI*00\n", "@X STATE OK*4C\n", "//action:cancel\n",
  };
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) raw(bad[i]);

  static const char * const badBody[] = {
    "STATE", "STATE ", "STATE  OK", " STATE OK", "STATE OK ", "STATE ok", "STATE OKAY", "STATE OK 1", "state OK", "HELLO", "HELLO 2 PI", "HELLO 1", "HELLO 1 PC",
    "AP", "END", "END x", "END 21", "END -1", "STAT\x01 OK", "STATE OK*", "A B C D E F G H", "NAME a b", "IP 1.2.3", "IP 1.2.3.4.5", "IP 1.2.3.256",
    "SSID 4", "SSID 6g", "SSID 6a", "SSID 00", "IP", "SSID",
  };
  for (unsigned i = 0; i < sizeof badBody / sizeof *badBody; i++) say(badBody[i]);

  line(s, "STATE OK");                    // wrong checksums
  for (int i = 0; i < 256; i++)
  {
    char t[400]; strcpy(t, s);
    char hex[3]; sprintf(hex, "%02X", i);
    if (!memcmp(hex, s + strlen(s) - 3, 2)) continue;
    memcpy(t + strlen(t) - 3, hex, 2);
    raw(t);
  }
  for (size_t cut = 1; cut < strlen(s) - 1; cut++) wifiLinkReceive(s, cut);  // cut lines
  for (size_t cut = 1; cut < strlen(s); cut++) raw(s + cut);
  char lower[400]; strcpy(lower, "@W STATE FAIL"); unsigned char x = 0; for (char * p = lower; *p; p++) x ^= *p;
  sprintf(lower + strlen(lower), "*%02x\n", x); if (strpbrk(lower + 13, "abcdef")) raw(lower);
  wifiLinkReceive("@W STATE\0OK*00\n", 15);
  CHECK(memcmp(&before, wifiInfo, sizeof before) == 0);

  raw("@W STATE OK*4B\r\n"); line(s, "STATE OK"); s[strlen(s) - 1] = 0; strcat(s, "\r\n"); raw(s);
  CHECK(wifiInfo->state == WIFI_CONNECTED);  // "\r" is ignored
}

static void testLongLines(void)
{
  // a NAME line of exactly 98 bytes is not valid (host too long), but must do no harm. AP with a 32 byte name is the longest useful line
  contact();
  CHECK(wifiLinkScan());
  char body[400] = "AP 19 100 2 "; for (int i = 0; i < 32; i++) strcat(body, "41");
  char s[400]; line(s, body);
  CHECK(strlen(s) <= WIFI_MAX_LINE_RX);
  raw(s);
  CHECK(wifiInfo->apCount == 1 && strlen(wifiInfo->ap[0].name) == 32 && wifiInfo->ap[0].security == 2 && wifiInfo->ap[0].signal == 100);
  strcat(body, "41"); say(body);  // 33 bytes
  CHECK(wifiInfo->apCount == 1);
  say("END 1"); say("STATE OK");
  for (int n = 1; n < 300; n++)
  {
    strcpy(body, "NAME "); memset(body + 5, 'a', n); body[5 + n] = 0;
    line(s, body); raw(s);
    CHECK((strlen(wifiInfo->host) == (size_t) n) == (n <= WIFI_HOST_LEN));
  }
  static char big[70000]; memset(big, 'A', sizeof big - 1); memcpy(big, "@W ", 3); wifiLinkReceive(big, 65535);
}

static void testRandom(void)
{
  srand(1);
  contact();
  wifiLinkScan();
  static const char * const words[] = {"@W ", "HELLO", "AP ", "END ", "STATE ", "OK", "SSID ", "IP ", "NAME ", " ", "1", "*", "4A", "\r", "\n", "\xff", "BYE"};
  for (int i = 0; i < 400000; i++)
  {
    char s[300]; int n;
    if (i & 1) { n = rand() % 299 + 1; for (int k = 0; k < n; k++) s[k] = rand(); }
    else { s[0] = 0; for (int k = rand() % 12; k >= 0; k--) strcat(s, words[rand() % 17]); n = strlen(s); }
    wifiLinkReceive(s, n);
    // valid checksum, random body
    if (i % 4 == 0) { char b[100]; int m = rand() % 80; for (int k = 0; k < m; k++) b[k] = 0x20 + rand() % 95; b[m] = 0; char t[200]; line(t, b); if (memcmp(t + 3, "STATE BYE", 9)) raw(t); }
  }
  CHECK(wifiInfo->apCount == 0 && wifiInfo->state == WIFI_IDLE);
}

static void testScan(void)
{
  contact();
  CHECK(wifiLinkScan() && was("SCAN"));
  CHECK(!wifiLinkScan() && !wifiLinkJoin("Home", "password1"));  // one after the other
  say("STATE IDLE");  // late answer to STATUS does not end the scan
  say("AP 0 90 1 486F6D65"); say("AP 1 80 0 43616665"); say("AP 2 70 1 486F6D65");
  CHECK(wifiInfo->result == WIFI_RESULT_NONE);
  say("END 3");
  CHECK(wifiInfo->result == WIFI_RESULT_DONE && wifiInfo->apCount == 2 && !strcmp(wifiInfo->ap[1].name, "Cafe") && wifiInfo->ap[1].security == 0);
  say("AP 3 70 1 4142");  // not asked for
  CHECK(wifiInfo->apCount == 2);
  CHECK(wifiLinkScan());
  CHECK(wifiInfo->apCount == 0);
  say("STATE BUSY");
  CHECK(wifiInfo->result == WIFI_RESULT_REFUSED && wifiInfo->task == WIFI_TASK_NONE);
  CHECK(wifiLinkScan());
  char s[60];
  for (int i = 0; i < 20; i++) { sprintf(s, "AP %d 50 1 41%02X", i, 65 + i); say(s); }
  sprintf(s, "AP 19 50 1 4242"); say(s);
  CHECK(wifiInfo->apCount == 20);
  run(WIFI_SCAN_MS + 5);
  CHECK(wifiInfo->result == WIFI_RESULT_SILENT);
}

static void testJoin(void)
{
  static const struct { const char * word; WIFI_STATE state; } ends[] = {{"BADPASS", WIFI_BADPASS}, {"NOTFOUND", WIFI_NOTFOUND}, {"NOADDR", WIFI_NOADDR}, {"FAIL", WIFI_FAIL}};
  char s[60];
  for (int i = 0; i < 4; i++)
  {
    contact(); wifiLinkJoin("Home", "password1"); say("STATE JOINING"); run(39000);
    CHECK(wifiInfo->task == WIFI_TASK_JOIN && was("JOIN 486F6D65 70617373776F726431"));
    sprintf(s, "STATE %s", ends[i].word); say(s);
    CHECK(wifiInfo->result == WIFI_RESULT_FAILED && wifiInfo->joinState == ends[i].state);
  }
  contact(); wifiLinkJoin("Home", "password1");
  say("STATE OK");  // answer to an older STATUS
  CHECK(wifiInfo->task == WIFI_TASK_JOIN);
  say("STATE JOINING"); say("STATE OK"); say("SSID 486F6D65"); say("IP 10.0.0.7"); say("NAME ender5.local");
  CHECK(wifiInfo->result == WIFI_RESULT_DONE && !strcmp(wifiInfo->ssid, "Home") && !strcmp(wifiInfo->ip, "10.0.0.7") && !strcmp(wifiInfo->host, "ender5.local"));
  contact(); wifiLinkJoin("Home", "password1"); say("STATE BUSY");
  CHECK(wifiInfo->result == WIFI_RESULT_REFUSED);
  contact(); wifiLinkJoin("Home", "password1"); say("STATE JOINING"); run(44900);
  CHECK(wifiInfo->result == WIFI_RESULT_NONE); run(200); CHECK(wifiInfo->result == WIFI_RESULT_SILENT);
  contact(); wifiLinkJoin("Home", "password1"); run(5100); CHECK(wifiInfo->result == WIFI_RESULT_SILENT);

  // only an answer was lost: ask again, and believe the new answer
  static const struct { const char * word; WIFI_STATE join; WIFI_RESULT result; } later[] = {
    {"OK", WIFI_CONNECTED, WIFI_RESULT_DONE}, {"BADPASS", WIFI_BADPASS, WIFI_RESULT_FAILED}, {"NOTFOUND", WIFI_NOTFOUND, WIFI_RESULT_FAILED},
    {"IDLE", WIFI_FAIL, WIFI_RESULT_FAILED}, {"OFF", WIFI_FAIL, WIFI_RESULT_FAILED}};
  for (int i = 0; i < 5; i++)
  {
    contact(); wifiLinkWatch(true); wifiLinkJoin("Home", "password1"); sent[0] = 0; run(5200);
    CHECK(wifiInfo->result == WIFI_RESULT_SILENT && wifiInfo->state == WIFI_JOINING && wifiLinkContact() == WIFI_CONTACT_OK && was("STATUS"));
    say("STATE JOINING"); run(6000); CHECK(wifiInfo->state == WIFI_JOINING && count("STATUS") == 2);
    sprintf(s, "STATE %s", later[i].word); say(s);
    CHECK(wifiInfo->joinState == later[i].join && wifiInfo->result == later[i].result);
  }
  // the Pi has really gone
  contact(); wifiLinkWatch(true); wifiLinkJoin("Home", "password1"); run(WIFI_STARTUP_MS); CHECK(wifiLinkContact() == WIFI_CONTACT_SILENT);
  contact(); CHECK(wifiLinkJoin("Cafe", "") && strstr(sent, "JOIN 43616665 -*"));
}

static void testPassword(void)
{
  char p[80] = "", n[80] = "";
  CHECK(!wifiLinkValidPassword("1234567") && wifiLinkValidPassword("12345678") && !wifiLinkValidPassword("1234567\xe4") && !wifiLinkValidPassword("1234567\t"));
  memset(p, 'z', 63); CHECK(wifiLinkValidPassword(p));
  memset(p, 'z', 64); CHECK(!wifiLinkValidPassword(p));
  memset(p, 'a', 64); CHECK(wifiLinkValidPassword(p));
  p[64] = 'a'; CHECK(!wifiLinkValidPassword(p));
  memset(n, 'n', 32); CHECK(wifiLinkValidName(n) && !wifiLinkValidName("")); n[32] = 'n'; CHECK(!wifiLinkValidName(n));

  // longest line
  contact(); n[32] = 0; p[64] = 0; CHECK(wifiLinkJoin(n, p)); CHECK(strlen(sent) == 205 && strlen(sent) <= WIFI_MAX_LINE_TX);

  // the send buffer is cleared, but only after sending has ended
  contact(); txBusy = true; wifiLinkJoin("Home", "password1"); run(30);
  CHECK(strstr(txBuffer, "70617373776F726431") != NULL);
  txBusy = false; run(2);
  for (unsigned i = 0; i < sizeof txBuffer; i++) CHECK(txBuffer[i] == 0);
  // no copy in the link's own data
  const char * d = (const char *) wifiInfo;
  for (size_t i = 0; i + 9 < sizeof *wifiInfo; i++) if (!memcmp(d + i, "password1", 9)) CHECK(false);
}

static void testBusy(void)
{
  contact();
  wifiLinkSetBusy(true); CHECK(was("BUSY") && count("BUSY") == 1);
  for (int i = 0; i < 6; i++) { run(10000); wifiLinkSetBusy(true); }
  CHECK(count("BUSY") == 7 && count("FREE") == 0);
  wifiLinkSetBusy(false); run(60000);
  CHECK(count("BUSY") == 7 && count("FREE") == 1);
  fresh(); wifiLinkSetBusy(true); run(WIFI_STARTUP_MS + 100000); CHECK(count("BUSY") == 41);  // also without any answer
  now = 0xFFFFFFFF - 25000; wifiLinkInit(&io); sent[0] = 0; wifiLinkSetBusy(true); run(60000); CHECK(count("BUSY") == 7);  // time wraps around after 49 days
}

static int offCount = 0;
static void off(void) { offCount++; }
static TURN_OFF_INPUT in;
static TURN_OFF_STATE go(uint32_t ms) { TURN_OFF_STATE s = TURN_OFF_NONE; while (ms--) { now++; wifiLinkTick(); in.now = now; s = turnOffStep(&in); } return s; }
static void cold(void) { in = (TURN_OFF_INPUT){.now = now, .tempKnown = true, .nozzle = 25}; offCount = 0; }

static void testTurnOff(void)
{
  contact(); cold(); in.printing = true; CHECK(turnOffStart(&in, off) == TURN_OFF_REFUSED && offCount == 0 && sent[0] == 0);

  contact(); cold(); in.nozzle = 210; CHECK(turnOffStart(&in, off) == TURN_OFF_COOLING && offCount == 1);
  CHECK(go(300000) == TURN_OFF_COOLING && count("POWEROFF") == 0);
  in.nozzle = 50; CHECK(go(100) == TURN_OFF_COOLING);
  in.nozzle = 49; CHECK(go(1) == TURN_OFF_ASKING && was("POWEROFF"));
  say("STATE BYE"); CHECK(go(1) == TURN_OFF_WAITING);
  CHECK(go(29990) == TURN_OFF_WAITING); CHECK(turnOffSecondsLeft(now) == 1); CHECK(go(20) == TURN_OFF_DONE); CHECK(count("POWEROFF") == 1);

  // something heats again
  contact(); cold(); in.nozzle = 210; turnOffStart(&in, off); in.heating = true; go(20001); CHECK(offCount == 5);
  in.nozzle = 30; CHECK(go(10) == TURN_OFF_COOLING);

  // heaters on: first look if somebody else prints
  contact(); cold(); in.nozzle = 210; in.heating = true; CHECK(turnOffStart(&in, off) == TURN_OFF_CHECKING);
  CHECK(go(3000) == TURN_OFF_CHECKING && offCount == 0); in.working = true; CHECK(go(1) == TURN_OFF_REFUSED && offCount == 0);
  contact(); cold(); in.nozzle = 210; in.heating = true; turnOffStart(&in, off);
  CHECK(go(TURN_OFF_CHECK_MS - 10) == TURN_OFF_CHECKING && offCount == 0); CHECK(go(20) == TURN_OFF_COOLING && offCount == 1);
  in.heating = false; in.working = true; CHECK(go(1000) == TURN_OFF_COOLING);  // moving alone is no print
  in.heating = true; CHECK(go(1) == TURN_OFF_REFUSED && count("POWEROFF") == 0);
  contact(); cold(); in.tempKnown = false; in.heating = false; CHECK(turnOffStart(&in, off) == TURN_OFF_COOLING && offCount == 1);

  // a print starts meanwhile
  contact(); cold(); in.nozzle = 210; turnOffStart(&in, off); go(1000); in.printing = true; CHECK(go(1) == TURN_OFF_REFUSED && count("POWEROFF") == 0);
  contact(); cold(); turnOffStart(&in, off); go(1); say("STATE BUSY"); CHECK(go(1) == TURN_OFF_REFUSED);

  // no Pi at all, after the start time
  fresh(); run(WIFI_STARTUP_MS + 1); cold(); turnOffStart(&in, off); CHECK(go(7000) == TURN_OFF_ASKING); CHECK(go(1000) == TURN_OFF_DONE);
  // the Pi was there but does not answer now, or may still be starting: wait
  contact(); cold(); turnOffStart(&in, off); CHECK(go(8000) == TURN_OFF_WAITING && count("POWEROFF") == 3); CHECK(go(30000) == TURN_OFF_DONE);
  fresh(); run(1000); cold(); turnOffStart(&in, off); CHECK(go(8000) == TURN_OFF_WAITING);

  // a fault: only the Pi gets its time
  contact(); cold(); in.tempKnown = false; in.fault = true; turnOffStart(&in, off); CHECK(go(1) == TURN_OFF_ASKING && was("POWEROFF") && offCount == 0); say("STATE BYE"); CHECK(go(29990) == TURN_OFF_WAITING && go(20) == TURN_OFF_DONE && offCount == 0);
  contact(); cold(); in.nozzle = 210; turnOffStart(&in, off); go(5000); in.fault = true; CHECK(go(1) == TURN_OFF_ASKING);  // it comes while the nozzle cools down
  contact(); cold(); in.printing = in.fault = true; CHECK(turnOffStart(&in, off) == TURN_OFF_REFUSED);
  // no temperature: a long wait, never "switch off" early
  contact(); cold(); in.tempKnown = false; turnOffStart(&in, off); CHECK(go(20010) == TURN_OFF_BLIND);
  CHECK(go(TURN_OFF_BLIND_MS - 100) == TURN_OFF_BLIND && count("POWEROFF") == 0); CHECK(go(200) == TURN_OFF_ASKING);
  contact(); cold(); in.tempKnown = false; turnOffStart(&in, off); go(20010); in.tempKnown = true; in.nozzle = 200; CHECK(go(5) == TURN_OFF_COOLING);
}

static void testShapeLine(void)
{
  contact();
  CHECK(wifiInfo->shape.state == SHAPE_UNKNOWN);
  say("SHAPE SHAKING X 40 451 382 -");
  CHECK(wifiInfo->shape.state == SHAPE_SHAKING && wifiInfo->shape.axis == 'X' && wifiInfo->shape.percent == 40 && wifiInfo->shape.x == 451 && wifiInfo->shape.y == 382 && wifiInfo->shape.code == SHAPE_CODE_NONE);
  SHAPE_INFO before = wifiInfo->shape;
  static const char * const bad[] = {
    "SHAPE", "SHAPE IDLE", "SHAPE IDLE - 0 0 0", "SHAPE IDLE - 0 0 0 - -", "SHAPE idle - 0 0 0 -", "SHAPE WORKING - 0 0 0 -", "SHAPE IDLE Z 0 0 0 -", "SHAPE IDLE XY 0 0 0 -", "SHAPE IDLE - 101 0 0 -", "SHAPE IDLE - -1 0 0 -",
    "SHAPE IDLE - 0 45.1 0 -", "SHAPE IDLE - 0 0 10000 -", "SHAPE IDLE - x 0 0 -", "SHAPE  IDLE - 0 0 0 -", "SHAPE IDLE - 0 0 0 ", "SHAPE  - 0 0 0 -", "SHAPE START", "SHAPE STOP", "SHAPE IDLE - 0 None 0 -", "SHAPE IDLE - 0 00000 0 -"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) { say(bad[i]); CHECK(!memcmp(&before, &wifiInfo->shape, sizeof before)); }
  raw("@W SHAPE IDLE - 0 0 0 -*00\n"); CHECK(!memcmp(&before, &wifiInfo->shape, sizeof before));
  static const char * const codes[] = {"-", "NOPLUGIN", "NOOCTO", "NOPRINTER", "NOSENSOR", "HOT", "PRINTING", "UNCLEAR", "LOST", "PRINTER", "NOQUICK", "INTERNAL"};
  char s[80];
  for (int i = 0; i <= SHAPE_CODE_INTERNAL; i++) { sprintf(s, "SHAPE FAILED - 100 0 0 %s", codes[i]); say(s); CHECK(wifiInfo->shape.code == (SHAPE_CODE) i && wifiInfo->shape.state == SHAPE_FAILED); }
  say("SHAPE NONE - 0 0 0 SOMETHINGNEW"); CHECK(wifiInfo->shape.code == SHAPE_CODE_INTERNAL && wifiInfo->shape.state == SHAPE_NONE);
}

static void testShapeLink(void)
{
  // nothing is asked while the page is closed. Open: once per second, one question after the other
  contact(); run(20000); CHECK(count("SHAPE") == 0);
  wifiLinkShapeWatch(true); run(1); CHECK(strstr(sent, "@W SHAPE*") && wifiLinkShapeLink() == SHAPE_LINK_WAIT);
  sent[0] = 0; for (int i = 0; i < 10; i++) { say("SHAPE IDLE - 0 0 0 -"); run(1000); } CHECK(count("SHAPE") == 10 && wifiLinkShapeLink() == SHAPE_LINK_OK);
  // one or two lost answers are no alarm
  run(5200); CHECK(wifiLinkShapeLink() == SHAPE_LINK_OK && was("STATUS")); run(5000); CHECK(wifiLinkShapeLink() == SHAPE_LINK_STARTING); run(WIFI_STARTUP_MS); CHECK(wifiLinkShapeLink() == SHAPE_LINK_SILENT);
  say("SHAPE IDLE - 0 0 0 -"); CHECK(wifiLinkShapeLink() == SHAPE_LINK_OK);
  wifiLinkShapeWatch(false); run(1000); sent[0] = 0; run(60000); CHECK(count("SHAPE") == 0);

  // a Pi without this question: it still answers STATUS
  contact(); wifiLinkShapeWatch(true); run(1);
  uint32_t t = now; while (wifiLinkShapeLink() != SHAPE_LINK_OLD && now - t < 60000) { sent[0] = 0; run(50); if (was("STATUS")) say("STATE IDLE"); }
  CHECK(now - t >= 4000 && now - t <= 6000);
  // a Pi that has just started and knows it: not "old", even though the first questions were lost
  fresh(); wifiLinkShapeWatch(true); run(6000); CHECK(wifiLinkShapeLink() == SHAPE_LINK_STARTING); say("HELLO 1 PI"); say("STATE IDLE"); CHECK(wifiLinkShapeLink() != SHAPE_LINK_OLD); say("SHAPE IDLE - 0 0 0 -"); CHECK(wifiLinkShapeLink() == SHAPE_LINK_OK);

  // START: once, and again only after looking
  contact(); wifiLinkShapeWatch(true); run(1); say("SHAPE DONE - 100 451 382 -"); sent[0] = 0; wifiLinkShapeStart(); run(5); CHECK(was("SHAPE START") && wifiLinkShapeStarting());
  run(WIFI_ANSWER_MS + 1000); CHECK(count("START") == 1 && was("SHAPE")); say("SHAPE HOMING X 0 0 0 -"); run(5000); CHECK(count("START") == 1 && !wifiLinkShapeStarting() && wifiLinkShapeRuns());
  contact(); wifiLinkShapeWatch(true); run(1); say("SHAPE IDLE - 0 0 0 -"); sent[0] = 0; wifiLinkShapeStart(); run(WIFI_ANSWER_MS + 1100); say("SHAPE IDLE - 0 0 0 -"); run(5); CHECK(count("START") == 2);
  run(60000); CHECK(!wifiLinkShapeStarting() && count("START") == 2); sent[0] = 0; say("SHAPE IDLE - 0 0 0 -"); run(5000); CHECK(count("START") == 0);  // never late

  // an open question comes first, its answer is not the answer to START
  contact(); wifiLinkShapeWatch(true); run(1); wifiLinkShapeStart(); run(5); CHECK(count("START") == 0); say("SHAPE FAILED - 0 0 0 HOT"); CHECK(wifiLinkShapeStarting()); run(5); CHECK(count("START") == 1);
  say("SHAPE IDLE - 0 0 0 -"); CHECK(wifiLinkShapeStarting()); run(1100); say("SHAPE HOMING X 0 0 0 -"); CHECK(!wifiLinkShapeStarting());

  // STOP goes out at once and is repeated until it has ended
  sent[0] = 0; run(1000); CHECK(count("SHAPE") == 1); wifiLinkShapeStop(); CHECK(was("SHAPE STOP") && wifiLinkShapeStopping());
  say("SHAPE HOMING X 1 0 0 -"); CHECK(wifiLinkShapeStopping()); for (int i = 0; i < 20; i++) { run(1000); say("SHAPE HOMING X 1 0 0 -"); }
  CHECK(count("STOP") >= 6 && count("STOP") <= 9); wifiLinkShapeWatch(false); run(3000); say("SHAPE STOPPED - 0 0 0 -"); CHECK(!wifiLinkShapeStopping()); run(1000); sent[0] = 0; run(20000); CHECK(count("SHAPE") == 0);
  // the answer to the question before STOP says "STOPPED" from an older test: it does not count
  wifiLinkShapeWatch(true); run(1); wifiLinkShapeStop(); say("SHAPE STOPPED - 0 0 0 -"); CHECK(wifiLinkShapeStopping()); say("SHAPE STOPPED - 0 0 0 -"); CHECK(!wifiLinkShapeStopping());
  wifiLinkShapeStop(); sent[0] = 0; run(SHAPE_STOP_MS + 60000); CHECK(!wifiLinkShapeStopping() && count("STOP") > 60 && count("STOP") < 75);  // no answer at all: not forever

  // time wraps around after 49 days
  now = 0xFFFFFFFF - 5000; wifiLinkInit(&io); wifiLinkShapeWatch(true); run(1); say("SHAPE IDLE - 0 0 0 -"); wifiLinkShapeStart(); run(5); say("SHAPE HOMING X 0 0 0 -"); sent[0] = 0;
  for (int i = 0; i < 20; i++) { run(1000); say("SHAPE HOMING X 0 0 0 -"); } CHECK(count("SHAPE") == 20 && wifiLinkShapeSilence() == 0 && wifiLinkShapeLink() == SHAPE_LINK_OK);
}

static int freeCount = 0;
static void freeIt(void) { freeCount++; }
static VIBRATION_INPUT vin;
static VIBRATION_STATE vib(uint32_t ms) { VIBRATION_STATE s = vibrationState(); while (ms--) { now++; wifiLinkTick(); vin.now = now; s = vibrationStep(&vin); } return s; }
static VIBRATION_STATE vibSaying(int seconds, const char * line) { while (seconds--) { vib(1000); say(line); } return vib(1); }
static void vibRunning(void)
{
  vibrationClose(); contact(); vin = (VIBRATION_INPUT){.queueEmpty = true}; freeCount = 0; vibrationOpen(freeIt); vib(1); say("SHAPE IDLE - 0 0 0 -"); CHECK(vib(1) == VIBRATION_ASK);
  vibrationStart(); vib(5); CHECK(vibrationState() == VIBRATION_STARTING); say("SHAPE HOMING X 0 0 0 -"); CHECK(vib(1) == VIBRATION_RUNNING && vibrationIsBusy()); sent[0] = 0;
}
static VIBRATION_END vibEnd(void) { CHECK(vibrationState() == VIBRATION_ENDED && !vibrationIsBusy()); return vibrationEnd()->end; }

static void testVibrationRules(void)
{
  vibRunning(); vibSaying(100, "SHAPE SHAKING X 40 0 0 -"); vib(1000); say("SHAPE DONE - 100 451 382 -"); vib(1); CHECK(vibEnd() == VIBRATION_END_DONE && vibrationEnd()->x == 451);
  vib(1000); say("SHAPE IDLE - 0 1 2 -"); vib(1); CHECK(vibEnd() == VIBRATION_END_DONE && vibrationEnd()->x == 451 && freeCount == 0);  // the result stays
  vibrationStart(); CHECK(vibrationState() == VIBRATION_ENDED); vibrationAgain(); CHECK(vibrationState() == VIBRATION_ASK);
  vibRunning(); say("SHAPE FAILED - 0 0 0 LOST"); vib(1); CHECK(vibEnd() == VIBRATION_END_FAILED && vibrationEnd()->code == SHAPE_CODE_LOST && freeCount == 0);

  // it does not begin
  vibRunning(); say("SHAPE STOPPED - 0 0 0 -"); vib(1); vibrationAgain(); vibrationStart(); vib(2000); say("SHAPE IDLE - 0 0 0 -"); CHECK(vibSaying(7, "SHAPE IDLE - 0 0 0 -") == VIBRATION_STARTING); vibSaying(3, "SHAPE IDLE - 0 0 0 -"); CHECK(vibEnd() == VIBRATION_END_NOSTART);

  // OctoPrint was too slow to confirm the start: STOP goes out to be sure, and if it runs all the same the page has its Stop button again
  vibRunning(); say("SHAPE STOPPED - 0 0 0 -"); vib(1); vibrationAgain(); vibrationStart(); vib(2000); say("SHAPE STOPPED - 0 0 0 -"); vib(5); say("SHAPE NONE - 0 0 0 NOOCTO"); vib(2); CHECK(vibEnd() == VIBRATION_END_FAILED && was("SHAPE STOP") && freeCount == 1);
  vib(500); say("SHAPE FAILED - 0 0 0 PRINTER"); vib(1500); CHECK(vibrationState() == VIBRATION_ENDED); say("SHAPE SHAKING X 10 0 0 -"); CHECK(vib(1) == VIBRATION_RUNNING);

  // the Pi is silent: with Stop, and without
  vibRunning(); vib(1500); vibrationStop(); vib(1); CHECK(vibrationState() == VIBRATION_STOPPING && was("SHAPE STOP") && freeCount == 0); vib(3000); CHECK(freeCount == 0); vin.queueEmpty = false; vib(2000); CHECK(freeCount == 1); vib(20000); CHECK(vibrationState() == VIBRATION_STOPPING);
  vin.queueEmpty = true; vib(1); CHECK(vibEnd() == VIBRATION_END_STOPPED && freeCount == 1);
  vibRunning(); vib(VIBRATION_SILENT_MS - 2000); CHECK(vibrationState() == VIBRATION_RUNNING && vibrationInDoubt() && freeCount == 0); vib(3000); CHECK(vibEnd() == VIBRATION_END_SILENT && freeCount == 1 && was("SHAPE STOP"));

  // it answers, but the test does not end
  vibRunning(); vibrationStop(); vibSaying(60, "SHAPE HOMING X 1 0 0 -"); CHECK(vibrationState() == VIBRATION_STOPPING && freeCount == 0); vibSaying(35, "SHAPE HOMING X 1 0 0 -"); CHECK(vibEnd() == VIBRATION_END_STOPPED && freeCount == 1);
  // it was done just before Stop arrived
  vibRunning(); vibrationStop(); vib(1); say("SHAPE DONE - 100 451 382 -"); vib(1); CHECK(vibEnd() == VIBRATION_END_DONE);

  // Stop during the last part: only without an answer it is not clear what the printer has now
  vibRunning(); vibSaying(1, "SHAPE THINKING Y 90 0 0 -"); vibrationStop(); vib(1); say("SHAPE STOPPED - 0 0 0 -"); vib(1); CHECK(vibEnd() == VIBRATION_END_STOPPED && !vibrationEnd()->late);
  vibRunning(); vibSaying(1, "SHAPE SAVING - 95 0 0 -"); vibrationStop(); vib(9000); CHECK(vibEnd() == VIBRATION_END_STOPPED && vibrationEnd()->late);

  // restart of the Pi, or only a slow OctoPrint
  vibRunning(); vibSaying(15, "SHAPE NONE - 0 0 0 NOOCTO"); CHECK(vibrationState() == VIBRATION_RUNNING && vibrationInDoubt()); vibSaying(1, "SHAPE THINKING X 40 0 0 -"); CHECK(vibrationState() == VIBRATION_RUNNING && !vibrationInDoubt() && freeCount == 0);
  vibSaying(22, "SHAPE IDLE - 0 0 0 -"); CHECK(vibEnd() == VIBRATION_END_INTERRUPTED && freeCount == 1);
  // OctoPrint does not answer for a long time: STOP is repeated until it is back
  vibRunning(); vibSaying(22, "SHAPE NONE - 0 0 0 NOOCTO"); CHECK(vibEnd() == VIBRATION_END_INTERRUPTED && freeCount == 1); vibSaying(10, "SHAPE NONE - 0 0 0 NOOCTO"); CHECK(count("STOP") >= 4 && wifiLinkShapeStopping()); say("SHAPE STOPPED - 0 0 0 -"); CHECK(!wifiLinkShapeStopping());
  // Stop while OctoPrint does not know it
  vibRunning(); vibSaying(2, "SHAPE NONE - 0 0 0 NOOCTO"); vibrationStop(); vibSaying(7, "SHAPE NONE - 0 0 0 NOOCTO"); CHECK(vibEnd() == VIBRATION_END_STOPPED && freeCount == 1 && count("STOP") >= 2);

  // a print begins
  vibRunning(); vin.printing = true; vib(1); CHECK(vibrationState() == VIBRATION_CLOSED && was("SHAPE STOP") && freeCount == 0);
  // page opened while a test runs that was started somewhere else
  vibrationClose(); contact(); vin.printing = false; vibrationOpen(freeIt); vib(1); say("SHAPE SHAKING Y 60 0 0 -"); CHECK(vib(1) == VIBRATION_RUNNING); vibrationClose(); CHECK(was("SHAPE STOP"));
}

//
// PiLink.c: files, pictures, the running print
//

static struct { int begins, ends, last; bool good, refuse, later; uint32_t id; uint16_t w, h; uint8_t data[14000]; int got; } got;
bool picBegin(uint32_t id, char size, uint16_t w, uint16_t h, uint32_t bytes, uint32_t crc) { (void) size; (void) bytes; (void) crc; got.begins++; got.id = id; got.w = w; got.h = h; got.got = 0; got.last = -1; return !got.refuse; }
bool picData(uint32_t id, uint16_t part, const uint8_t * d, uint8_t n)
{
  (void) id;
  if (got.later) { got.later = false; return false; }
  CHECK(part == got.last + 1 && part * 60 == got.got); got.last = part;
  memcpy(got.data + got.got, d, n); got.got += n;
  return true;
}
void picEnd(uint32_t id, bool good) { (void) id; got.ends++; got.good = good; }

static void piRun(uint32_t ms) { while (ms--) { now++; wifiLinkTick(); piLinkTick(); } }
static int answerLive = 0;  // piRun2() answers every question LIVE with this line
static const char * liveLine = "LIVE 31405 1 READY 7F3A - 0 -";
static void piRun2(uint32_t ms)
{
  while (ms--)
  {
    int n = count("@W LIVE*");
    piRun(1);
    if (count("@W LIVE*") > n && answerLive) say(liveLine);
  }
}
static void piFresh(bool before) { fresh(); piLive = (PI_LIVE) {PI_STARTING, WIFI_NEVER, -1, 0, 0, 0, 0, -1}; piLinkStart(before); answerLive = 0; liveLine = "LIVE 31405 1 READY 7F3A - 0 -"; memset(&got, 0, sizeof got); piWantFiles(0, 0); piWantFile(0); piWantPicture(0, 'S'); }
static void piContact(void) { piFresh(false); piRun(1); say("HELLO 1 PI"); say("STATE OK"); piRun(1); answerLive = 1; say(liveLine); piRun2(10); sent[0] = 0; }

static void testLive(void)
{
  piFresh(false); piRun(1);
  CHECK(piLive.state == PI_STARTING && piLive.wifi == WIFI_NEVER && piLive.clock == -1 && !was("LIVE"));
  say("HELLO 1 PI"); piRun(1); CHECK(was("LIVE") && count("LIVE") == 1);
  say("LIVE 31405 1 PRINTING 7F3A 1A2B3C4D 42 95");
  CHECK(piLive.state == PI_PRINTING && piLive.wifi == WIFI_NEVER && piLive.clock == 845 && piLive.weekday == 3 && piLive.rev == 0x7F3A && piLive.job == 0x1A2B3C4D && piLive.percent == 42 && piLive.minutes == 95);
  piRun(1); CHECK(piLive.wifi == WIFI_GOOD);
  piRun(4000); CHECK(count("LIVE") == 1); piRun(1100); CHECK(count("LIVE") == 2);

  // every word, and one that nobody knows
  static const char * const words[] = {"STARTING", "OFF", "KEY", "NOPRINTER", "HELD", "READY", "PRINTING", "PAUSED", "ENDING", "NEWWORD"};
  for (int i = 0; i < 10; i++) { char s[100]; sprintf(s, "LIVE - 0 %s - - 0 -", words[i]); say(s); piRun(1); CHECK(piLive.state == (i < 9 ? (PI_STATE) i : PI_OFF) && piLive.job == 0 && piLive.minutes == -1 && piLive.wifi == (i ? WIFI_LOST : WIFI_NEVER)); }  // no alarm while it starts
  CHECK(piLive.clock == 845);  // it has forgotten the time, we have not

  // what is wrong changes nothing
  say("LIVE 31405 1 READY 7F3A 1A2B3C4D 42 95"); PI_LIVE before = piLive;
  static const char * const bad[] = {"LIVE", "LIVE 01405 1 READY 7F3A - 0 -", "LIVE 81405 1 READY 7F3A - 0 -", "LIVE 32405 1 READY 7F3A - 0 -", "LIVE 31460 1 READY 7F3A - 0 -", "LIVE 1405 1 READY 7F3A - 0 -", "LIVE 31405 2 READY 7F3A - 0 -",
    "LIVE 31405 1 READY 7f3a - 0 -", "LIVE 31405 1 READY 7F3 - 0 -", "LIVE 31405 1 READY 7F3A 1A2B3C4 0 -", "LIVE 31405 1 READY 7F3A - 101 -", "LIVE 31405 1 READY 7F3A - 0 10000", "LIVE 31405 1 READY 7F3A - 0", "LIVE 31405 1 READY 7F3A - 0 - -", "LIVE 31405 1 READY 7F3A 1A2B3C4G 0 -"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) { say(bad[i]); CHECK(memcmp(&before, &piLive, sizeof before) == 0); }

  // the longest one
  say("LIVE 72359 1 NOPRINTER FFFF FFFFFFFF 100 9999"); CHECK(piLive.clock == 1439 && piLive.weekday == 7 && piLive.minutes == 9999);

  // the clock goes on, over midnight, from Sunday to Monday. Also without the Pi
  piRun(59000); CHECK(piLive.clock == 1439); piRun(2000); CHECK(piLive.clock == 0 && piLive.weekday == 1);
  piRun(60 * 60000); CHECK(piLive.clock == 60 && piLive.weekday == 1);

  // silence: one lost line is no alarm, three are. Then it is searched for, also much later
  piContact(); answerLive = 0; piRun(5000 + 2 * WIFI_ANSWER_MS); CHECK(piLive.state == PI_READY); piRun(WIFI_ANSWER_MS + 5000); CHECK(piLive.state == PI_STARTING || piLive.state == PI_SILENT);
  piRun(WIFI_STARTUP_MS); CHECK(piLive.state == PI_SILENT && piLive.wifi == WIFI_LOST && wifiLinkContact() == WIFI_CONTACT_SILENT);
  sent[0] = 0; piRun(60000); CHECK(count("HELLO") >= 10 && count("LIVE") == 0);
  say("HELLO 1 PI"); piRun(2); CHECK(was("LIVE")); say("LIVE - 1 READY - - 0 -"); piRun(1); CHECK(piLive.state == PI_READY && piLive.wifi == WIFI_GOOD);

  // no Pi at all: no mark in a printer that never had Wi-Fi, a crossed one in a printer that had it, but not while the Pi may still start
  for (int had = 0; had < 2; had++) { piFresh(had); piRun(100000); CHECK(piLive.wifi == WIFI_NEVER && piLive.state == PI_STARTING); piRun(WIFI_STARTUP_MS); CHECK(piLive.wifi == (had ? WIFI_LOST : WIFI_NEVER) && piLive.state == PI_SILENT); }

  // an old program: it answers everything else. It is asked again once in a minute
  piFresh(false); piRun(1); say("HELLO 1 PI"); piRun(50); say("STATE OK"); piRun(2 * WIFI_ANSWER_MS + 100); CHECK(piLive.state == PI_OLD && piLive.wifi == WIFI_GOOD && count("LIVE") == 2);
  piWantFiles(0, 3); piRun(50000); CHECK(count("LIVE") == 2 && count("LIST") == 0 && !piStart(1) && !piDelete(1)); piRun(15000); CHECK(count("LIVE") == 3); say(liveLine); piRun(5); CHECK(piLive.state == PI_READY && was("LIST 0 3"));

  // while the screen prints it asks less
  piContact(); wifiLinkSetBusy(true); piRun2(60000); CHECK(count("LIVE") >= 2 && count("LIVE") <= 3); wifiLinkSetBusy(false);
  // forgotten Wi-Fi: no mark
  piContact(); CHECK(wifiLinkForget()); say("STATE IDLE"); liveLine = "LIVE - 0 READY 7F3A - 0 -"; piRun2(6000); CHECK(piLive.wifi == WIFI_NEVER);
  // after BYE nothing is asked
  piContact(); wifiLinkPowerOff(); say("STATE BYE"); sent[0] = 0; piRun(30000); CHECK(count("LIVE") == 0 && piLive.state != PI_READY);
}

static void files3(void) { say("FILE 0 11111111 130 PLA 506C616E7420706F74"); say("FILE 1 22222222 0 - 486F6F6B"); say("FILE 2 33333333 9999 PETG 5374616E64"); }

static void testFiles(void)
{
  piContact(); piWantFiles(0, 3); CHECK(!piFilesReady); piRun(2); CHECK(was("LIST 0 3")); files3(); CHECK(!piFilesReady); say("LIST 0 3 12 7F3A");
  CHECK(piFilesReady && piFilesTotal == 12 && piFiles[0].id == 0x11111111 && piFiles[0].minutes == 130 && !strcmp(piFiles[0].name, "Plant pot") && !strcmp(piFiles[0].material, "PLA") && !piFiles[1].material[0] && piFiles[2].minutes == 9999 && piFiles[3].id == 0);
  sent[0] = 0; piWantFiles(0, 3); piRun2(30000); CHECK(count("LIST") == 0 && piFilesReady);  // nothing has changed
  liveLine = "LIVE 31405 1 READY 7F3B - 0 -"; piRun2(5100); CHECK(count("LIST") == 1 && piFilesReady);  // a new file. The old ones stay on the page meanwhile
  say("FILE 0 44444444 1 PLA 41"); say("LIST 0 1 1 7F3B"); CHECK(piFilesReady && piFilesTotal == 1 && piFiles[0].id == 0x44444444 && piFiles[1].id == 0);

  // turned to another page before the answer: the late one does not count
  sent[0] = 0; piWantFiles(3, 3); piRun(1); piWantFiles(6, 3); piRun(1); CHECK(was("LIST 3 3") && was("LIST 6 3")); files3(); say("LIST 3 3 12 7F3B"); CHECK(!piFilesReady);
  say("FILE 0 55555555 1 PLA 42"); say("LIST 6 1 7 7F3B"); CHECK(piFilesReady && piFiles[0].id == 0x55555555 && piFilesTotal == 7);

  // a lost line: asked again. Three times, then a rest
  sent[0] = 0; piWantFiles(0, 3); piRun(1); say("FILE 0 11111111 130 PLA 41"); say("FILE 2 33333333 1 PLA 43"); say("LIST 0 3 3 7F3B"); CHECK(!piFilesReady); piRun2(2600); CHECK(count("LIST") == 2); files3(); say("LIST 0 3 3 7F3B"); CHECK(piFilesReady);
  sent[0] = 0; piWantFiles(1, 3); piRun2(7600); CHECK(count("LIST") == 3); piRun2(4500); CHECK(count("LIST") == 3); piRun2(1000); CHECK(count("LIST") == 4);
  // none, and not known yet
  say("LIST 1 0 0 7F3B"); CHECK(piFilesReady && piFilesTotal == 0);
  liveLine = "LIVE - 1 READY - - 0 -"; piContact(); liveLine = "LIVE - 1 READY - - 0 -"; piRun2(5100); piWantFiles(0, 3); piRun(2); say("LIST 0 0 - -"); CHECK(!piFilesReady && piFilesTotal == -1);
  sent[0] = 0; piRun2(20000); CHECK(count("LIST") == 0); liveLine = "LIVE - 1 READY 0001 - 0 -"; piRun2(5100); CHECK(count("LIST") == 1);
  piWantFiles(0, 0);

  // bad lines
  piContact(); piWantFiles(0, 1); piRun(1);
  static const char * const bad[] = {"FILE 4 11111111 1 PLA 41", "FILE 0 11111111 10000 PLA 41", "FILE 0 1111111 1 PLA 41", "FILE 0 11111111 1 pla 41", "FILE 0 11111111 1 PLASTIC 41", "FILE 0 11111111 1 PLA 4", "FILE 0 11111111 1 PLA 1F", "FILE 0 11111111 1 PLA 4142434445464748494A4B4C4D4E4F505152535455565758595A41424344454647", "FILE 0 00000000 1 PLA 41", "FILE 0 11111111 1 PLA 4x", "FILE 0 11111111 1 PLA"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) { say(bad[i]); say("LIST 0 1 1 7F3A"); CHECK(!piFilesReady); }
  char longest[120] = "FILE 3 FFFFFFFF 9999 ABCDEF "; for (int i = 0; i < 30; i++) strcat(longest, "7E"); char l[140]; line(l, longest); CHECK(strlen(l) == 95);

  // one file, for the running print
  piWantFile(0x1A2B3C4D); piRun(1); CHECK(was("FILE 1A2B3C4D")); say("FILE 0 11111111 1 PLA 41"); CHECK(!piFilesReady); say("FILE 0 1A2B3C4D 60 PLA 506F74"); CHECK(piFilesReady && !strcmp(piFiles[0].name, "Pot") && piFiles[0].id == 0x1A2B3C4D);
  sent[0] = 0; piRun2(20000); CHECK(count("FILE") == 0); piWantFile(0x99999999); piRun(1); say("FILE 0 99999999 0 - -"); CHECK(!piFilesReady); piRun2(20000); CHECK(count("FILE") == 1);
  piWantFiles(0, 1); piRun(1); CHECK(was("LIST 0 1"));  // the list is asked again after that
}

static uint8_t picture[14000]; static int pictureSize;
static void giveBlock(int from, int lose)
{ // what the Pi answers to GET. lose: a bit for each line that gets lost
  static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  for (int k = 0; k < 4 && from < pictureSize; k++, from += 60)
  {
    char s[120]; int n = pictureSize - from < 60 ? pictureSize - from : 60, at = sprintf(s, "PIX %d ", from);
    for (int i = 0; i < n; i += 3)
    {
      const uint8_t * d = picture + from + i; unsigned v = d[0] << 16 | (i + 1 < n ? d[1] << 8 : 0) | (i + 2 < n ? d[2] : 0);
      s[at++] = abc[v >> 18]; s[at++] = abc[v >> 12 & 63]; s[at++] = i + 1 < n ? abc[v >> 6 & 63] : '='; s[at++] = i + 2 < n ? abc[v & 63] : '=';
    }
    s[at] = 0; char l[140]; line(l, s); CHECK(strlen(l) <= WIFI_MAX_LINE_RX);
    if (!(lose >> k & 1)) say(s);
  }
}

static int askedFor(void) { const char * p = sent, * last = NULL; while ((p = strstr(p, "@W GET "))) { last = p; p++; } return last ? atoi(last + 18) : -1; }

static void giveAll(int loseEvery)
{
  for (int i = 0; i < 60000 && !got.ends; i++)
  {
    int n = count("@W GET "); piRun2(1);
    if (count("@W GET ") > n) giveBlock(askedFor(), loseEvery && rand() % loseEvery == 0 ? rand() % 16 : 0);
  }
}

static char readyLine[60];
static void beginPicture(int bytes, char size)
{
  piContact(); pictureSize = bytes; for (int i = 0; i < bytes; i++) picture[i] = rand(); picture[0] = 1; picture[1] = 100; picture[2] = 90; picture[3] = 15;
  unsigned crc = 0xFFFF; for (int i = 0; i < bytes; i++) { crc ^= picture[i] << 8; for (int k = 0; k < 8; k++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF; }
  char s[60]; piWantPicture(0xAABBCCDD, size); piRun(1); sprintf(s, "PIC AABBCCDD %c", size); CHECK(was(s)); sprintf(s, "PIC AABBCCDD %c READY %d %04X", size, bytes, crc); say(s); strcpy(readyLine, s);
}

static void testPictures(void)
{
  static const int sizes[] = {8, 59, 60, 61, 240, 241, 480, 1500, 13249};
  for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++)
  {
    beginPicture(sizes[i], 'S'); giveAll(0);
    CHECK(got.begins == 1 && got.ends == 1 && got.good && got.got == sizes[i] && !memcmp(got.data, picture, sizes[i]) && got.w == 100 && got.h == 90 && count("@W GET ") == (sizes[i] + 239) / 240);
    sent[0] = 0; piRun2(3000); CHECK(!count("PIC") && !count("GET"));
  }
  for (int i = 0; i < 20; i++) { beginPicture(13249, 'L'); giveAll(5); CHECK(got.ends == 1 && got.good && !memcmp(got.data, picture, 13249)); }  // lines get lost
  // twice the same lines
  beginPicture(300, 'S'); piRun(1); giveBlock(0, 0); giveBlock(0, 0); piRun(1); giveBlock(240, 0); giveBlock(240, 0); CHECK(got.good && got.got == 300);
  // the flash is not ready for the first one: it comes again
  beginPicture(300, 'S'); got.later = true; piRun(1); giveBlock(0, 14); CHECK(got.got == 0); piRun2(350); CHECK(count("GET") == 2); giveBlock(0, 0); piRun(1); giveBlock(240, 0); CHECK(got.good && got.begins == 1);
  // no answer: 5 times, then the neutral drawing
  beginPicture(300, 'S'); piRun2(2000); CHECK(count("GET") == 5 && got.ends == 1 && !got.good);
  // a wrong sum: all of it again, three times at most
  for (int bad = 1; bad <= 3; bad++)
  {
    beginPicture(300, 'S'); picture[70] ^= 1;
    for (int i = 0; i < 3 && !got.ends; i++) { if (i == bad) picture[70] ^= 1; if (i) { piRun2(1100); CHECK(was("PIC AABBCCDD S")); say(readyLine); } piRun(1); giveBlock(0, 0); piRun(1); giveBlock(240, 0); piRun(1); sent[0] = 0; }
    CHECK(got.ends == 1 && got.good == (bad < 3) && got.begins == (bad < 3 ? bad + 1 : 3));
  }
  // not wanted
  beginPicture(300, 'L'); got.refuse = true; piRun(1); giveBlock(0, 0); CHECK(got.ends == 1 && !got.good);
  // none, gone, being made
  piContact(); piWantPicture(5, 'S'); piRun(1); say("PIC 00000005 S NONE 0 0"); CHECK(got.ends == 1 && !got.good); piWantPicture(5, 'L'); piRun(1); say("PIC 00000005 S GONE 0 0"); CHECK(got.ends == 1); say("PIC 00000005 L GONE 0 0"); CHECK(got.ends == 2);
  sent[0] = 0; piWantPicture(6, 'S'); piRun(1); for (int i = 0; i < 40 && got.ends == 2; i++) { say("PIC 00000006 S WAIT 0 0"); piRun2(1001); } CHECK(got.ends == 3 && !got.good && count("PIC 00000006") == 30);
  // another one is wanted in the middle: what is still coming is not taken for it
  beginPicture(600, 'S'); piRun(1); giveBlock(0, 0); piRun(1); giveBlock(240, 14); sent[0] = 0; piWantPicture(7, 'L'); piRun2(400); CHECK(!count("PIC")); giveBlock(300, 0); piRun2(400); CHECK(!count("PIC")); piRun2(200); CHECK(was("PIC 00000007 L")); CHECK(got.got == 300 && got.ends == 0);
  // the Pi goes away
  beginPicture(600, 'S'); piRun(1); giveBlock(0, 0); answerLive = 0; piRun(30000); CHECK(got.ends == 1 && !got.good);
  // gone in the middle, and damaged text
  beginPicture(600, 'S'); piRun(1); giveBlock(0, 0); piRun(1); say("PIC AABBCCDD S GONE 0 0"); CHECK(got.ends == 1 && !got.good);
  beginPicture(600, 'S'); piRun(1); say("PIX 0 AAAA"); say("PIX 0 !!!!"); say("PIX 14000 AAAA"); say("PIX 0"); CHECK(got.got == 0 && got.ends == 0);
  // the longest lines from the screen
  beginPicture(13249, 'L'); giveAll(0); const char * p = sent; while ((p = strstr(p, "@W GET "))) { CHECK(strcspn(p, "\n") + 1 <= 27); p++; }
}

static int startNumber(void) { const char * p = strstr(sent, "@W START "); return p ? atoi(p + 18) : -1; }

static void testActs(void)
{
  static const struct { const char * word; PI_RESULT start, delete; } answers[] = {{"OK", PI_DONE, PI_DONE}, {"GONE", PI_GONE, PI_DONE}, {"BUSY", PI_BUSY, PI_BUSY}, {"NOPRINTER", PI_NOPRINTERLINK, PI_NOPRINTERLINK}, {"NOOCTO", PI_NOOCTO, PI_NOOCTO}, {"FAIL", PI_FAIL, PI_FAIL}, {"SOMETHING", PI_FAIL, PI_FAIL}};
  char s[80]; int before = -1;
  for (unsigned i = 0; i < sizeof answers / sizeof *answers; i++)
  {
    piContact(); CHECK(piStart(0x1A2B3C4D) && piResult() == PI_WAIT && !piStart(1) && !piDelete(1)); piRun(1); int n = startNumber(); CHECK(n >= 0 && n <= 9999 && n != before); before = n;
    sprintf(s, "START 1A2B3C4D %d %s", (n + 1) % 10000, answers[i].word); say(s); sprintf(s, "START 1A2B3C4E %d %s", n, answers[i].word); say(s); CHECK(piResult() == PI_WAIT);  // about another press of the button
    sprintf(s, "START 1A2B3C4D %d %s", n, answers[i].word); say(s); CHECK(piResult() == answers[i].start);
    CHECK(piDelete(0x1A2B3C4D)); piRun(1); CHECK(was("DELETE 1A2B3C4D")); sprintf(s, "DELETE 1A2B3C4D %s", answers[i].word); say(s); CHECK(piResult() == answers[i].delete);
  }
  // the answer is lost: the same number again, three times. Then "no answer", and the next press has another number
  piContact(); CHECK(piStart(7)); piRun2(1); int n = startNumber(); sprintf(s, "START 00000007 %d", n); piRun2(14000); CHECK(count("START") == 1); piRun2(31500); CHECK(count("START") == 3 && piResult() == PI_NOANSWER);
  char l[100]; line(l, s); CHECK(count(l) == 3); sent[0] = 0; CHECK(piStart(7)); piRun(1); CHECK(startNumber() != n && startNumber() >= 0);
  // the Pi dies: not 45 seconds
  answerLive = 0; piRun(14900); CHECK(piResult() == PI_NOANSWER && !piStart(8));
  // it waits for the question that is open, a picture goes on afterwards
  beginPicture(600, 'S'); piRun(1); CHECK(piStart(9)); piRun(1); CHECK(!count("START")); giveBlock(0, 0); piRun(1); CHECK(count("START") == 1 && count("GET") == 1); sprintf(s, "START 00000009 %d OK", startNumber()); say(s); giveAll(0); CHECK(got.good);
  // the curves
  if (!PI_CURVES) return;
  char c[200] = "CURVE X "; for (int i = 0; i < 40; i++) sprintf(c + strlen(c), "%02X", i * 6); line(l, c); CHECK(strlen(l) == 95);
  piContact(); piWantCurves(); piRun(1); CHECK(was("CURVE X")); say(c); piRun(1); CHECK(was("CURVE Y") && piCurveReady[0] && piCurve[0][39] == 234); say("CURVE Y -"); CHECK(!piCurveReady[1]);
  sent[0] = 0; piRun2(10000); CHECK(!count("CURVE")); piWantCurves(); piRun2(9000); CHECK(count("CURVE X") == 3 && !count("CURVE Y"));  // the plugin or the Pi does not know it
  say("CURVE Z -"); say("CURVE XY -"); say("CURVE X 00"); CHECK(piCurveReady[0]);
}

static void testPiRandom(void)
{ // nonsense and old answers in any order: nothing may crash, no line may be too long, and it always finds back
  static const char * const some[] = {"LIVE 31405 1 READY 7F3A - 0 -", "LIVE - 0 HELD - - 0 -", "FILE 0 11111111 130 PLA 41", "FILE 3 11111111 130 PLA 41", "LIST 0 1 5 7F3A", "LIST 0 4 9 7F3B", "LIST 3 0 0 -", "PIC AABBCCDD S READY 13249 FFFF", "PIC AABBCCDD S WAIT 0 0", "PIC AABBCCDD L NONE 0 0", "START 00000007 5 OK",
    "DELETE 00000007 OK", "CURVE X -", "STATE OK", "STATE IDLE", "HELLO 1 PI", "SHAPE IDLE - 0 0 0 -"};
  piContact();
  for (int i = 0; i < 30000; i++)
  {
    if (rand() % 3 == 0) say(some[rand() % (sizeof some / sizeof *some)]);
    if (rand() % 20 == 0) piWantFiles(rand() % 4, rand() % 5);
    if (rand() % 20 == 0) { piWantPicture(rand() % 3 ? 0xAABBCCDD : 0, rand() % 2 ? 'S' : 'L'); }
    if (rand() % 40 == 0) piWantFile(rand() % 2 ? 0x11111111 : 0);
    if (rand() % 40 == 0) piStart(7); if (rand() % 40 == 0) piDelete(7);
    if (rand() % 100 == 0) piWantCurves();
    if (rand() % 4 == 0) { char s[100]; pictureSize = 13249; sprintf(s, "PIX %d ", rand() % 5 * 60); for (int k = rand() % 81; k > 0; k--) strcat(s, "A"); got.last = -1; got.got = 0; say(s); }
    piRun(rand() % 300); got.last = piLive.rev ? got.last : got.last; if (strlen(sent) > 50000) sent[0] = 0;
  }
}

static void printQr(void)
{ // for qr_check.py, which reads it like a phone
  static const char * const texts[] = {"http://192.168.1.50", "http://10.0.0.7", "http://255.255.255.255", "http://192.168.178.23", "a", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"};
  uint8_t r[4 * QR_SIZE];
  for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++)
  {
    CHECK(qrMake(texts[i], r)); printf("QR %s\n", texts[i]);
    for (int y = 0; y < QR_SIZE; y++) { for (int x = 0; x < QR_SIZE; x++) putchar(r[4 * y + x / 8] & 0x80 >> x % 8 ? '1' : '0'); putchar('\n'); }
  }
  CHECK(!qrMake("", r) && !qrMake("ABCDEFGHIJKLMNOPQRSTUVWXYZ1", r));
}

int main(void)
{
  testExamples(); testStart(); testBadLines(); testLongLines(); testRandom(); testScan(); testJoin(); testPassword(); testBusy(); testTurnOff(); testShapeLine(); testShapeLink(); testVibrationRules();
  testLive(); testFiles(); testPictures(); testActs(); testPiRandom(); printQr();
  printf("protocol, files, turn-off and vibration rules: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
