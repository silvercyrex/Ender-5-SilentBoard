// Tests for WiFiLink.c and TurnOff.c: no screen, no hardware
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "TurnOff.h"
#include "WiFiLink.h"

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

  // no temperature: a long wait, never "switch off" early
  contact(); cold(); in.tempKnown = false; turnOffStart(&in, off); CHECK(go(20010) == TURN_OFF_BLIND);
  CHECK(go(TURN_OFF_BLIND_MS - 100) == TURN_OFF_BLIND && count("POWEROFF") == 0); CHECK(go(200) == TURN_OFF_ASKING);
  contact(); cold(); in.tempKnown = false; turnOffStart(&in, off); go(20010); in.tempKnown = true; in.nozzle = 200; CHECK(go(5) == TURN_OFF_COOLING);
}

int main(void)
{
  testExamples(); testStart(); testBadLines(); testLongLines(); testRandom(); testScan(); testJoin(); testPassword(); testBusy(); testTurnOff();
  printf("protocol and turn-off rules: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
