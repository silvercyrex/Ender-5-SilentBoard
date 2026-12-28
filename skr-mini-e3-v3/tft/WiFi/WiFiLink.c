#include "WiFiLink.h"
#include <string.h>

#define MAX_FIELDS 6

static WIFI_INFO info;
const WIFI_INFO * const wifiInfo = &info;

static const WIFI_LINK_IO * io = NULL;
static uint32_t taskTime = 0;      // when the running task was sent
static uint32_t lastPoll = 0;      // when HELLO or STATUS was last sent
static uint32_t lastBusy = 0;      // when BUSY was last sent
static uint8_t tries = 0;
static uint8_t missed = 0;         // unanswered questions in a row
static bool inContact = false;
static bool sentAnything = false;
static bool joiningSeen = false;
static bool watching = false;
static bool isBusy = false;
static bool wipePending = false;

static const char * const stateWords[] = {"", "OFF", "IDLE", "JOINING", "OK", "BADPASS", "NOTFOUND", "NOADDR", "FAIL", "BUSY", "BYE"};

void wifiLinkErase(void * data, uint16_t len)
{
  volatile uint8_t * p = data;

  while (len--) *p++ = 0;
}

static bool isHex(char c)  // uppercase only
{
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

static uint8_t hexValue(char c)
{
  return (c <= '9') ? c - '0' : c - 'A' + 10;
}

static char * putHex(char * p, uint8_t b)
{
  static const char digits[] = "0123456789ABCDEF";

  *p++ = digits[b >> 4];
  *p++ = digits[b & 0x0F];
  return p;
}

// send "@W <word> [name] [password]*HH". The name and the password are sent as hex
static void sendLine(const char * word, const char * name, const char * password)
{
  char line[WIFI_MAX_LINE_TX + 1];
  char * p = line;
  uint8_t sum = 0;

  *p++ = '@'; *p++ = 'W'; *p++ = ' ';
  while (*word) *p++ = *word++;

  if (name)
  {
    *p++ = ' ';
    while (*name) p = putHex(p, *name++);
    *p++ = ' ';
    if (*password == '\0') *p++ = '-';
    while (*password) p = putHex(p, *password++);
  }

  for (char * q = line; q < p; q++) sum ^= (uint8_t) *q;

  *p++ = '*';
  p = putHex(p, sum);
  *p++ = '\n';
  *p = '\0';

  io->send(line);
  wifiLinkErase(line, sizeof(line));
}

static void startTask(WIFI_TASK task)
{
  info.task = task;
  taskTime = io->getMs();

  if (task == WIFI_TASK_HELLO || task == WIFI_TASK_STATUS)
  {
    lastPoll = taskTime;
    sentAnything = true;
  }
  else
  {
    info.lastTask = task;
    info.result = WIFI_RESULT_NONE;
    info.revision++;
  }
}

static void endTask(WIFI_RESULT result)
{
  if (info.task != WIFI_TASK_HELLO && info.task != WIFI_TASK_STATUS)
    info.result = result;

  info.task = WIFI_TASK_NONE;
  info.revision++;
}

static void noAnswer(void)
{
  if (missed < 255) missed++;

  // one lost line is no reason to alarm anybody
  if (missed >= 2 || (info.task > WIFI_TASK_STATUS && info.task != WIFI_TASK_JOIN))
    inContact = false;

  // only the answer was lost, the Pi may well be joining. The next STATUS tells how it ended, see handleState()
  if (info.task == WIFI_TASK_JOIN)
    info.state = WIFI_JOINING;

  endTask(WIFI_RESULT_SILENT);
}

void wifiLinkInit(const WIFI_LINK_IO * linkIo)
{
  io = linkIo;
  memset(&info, 0, sizeof(info));
  taskTime = lastPoll = lastBusy = 0;
  tries = missed = 0;
  inContact = sentAnything = joiningSeen = watching = isBusy = wipePending = false;
}

WIFI_CONTACT wifiLinkContact(void)
{
  if (inContact) return WIFI_CONTACT_OK;

  return (io->getMs() < WIFI_STARTUP_MS) ? WIFI_CONTACT_STARTING : WIFI_CONTACT_SILENT;
}

void wifiLinkWatch(bool on)
{
  watching = on;
}

void wifiLinkTick(void)
{
  if (!io) return;

  uint32_t now = io->getMs();
  uint32_t waited = now - taskTime;

  if (wipePending && io->wipe())
    wipePending = false;

  if (isBusy && now - lastBusy >= WIFI_BUSY_MS)
  {
    lastBusy = now;
    sendLine("BUSY", NULL, NULL);
  }

  switch (info.task)
  {
    case WIFI_TASK_NONE:
    {
      // ask again and again until the Pi has started, later only while somebody looks at a Wi-Fi screen
      bool wanted = watching || (!inContact && now < WIFI_STARTUP_MS);
      uint32_t pause = (inContact && info.state != WIFI_JOINING && missed == 0) ? WIFI_POLL_MS : WIFI_RETRY_MS;

      if (wanted && info.state != WIFI_BYE && (!sentAnything || now - lastPoll >= pause))
      {
        startTask(inContact ? WIFI_TASK_STATUS : WIFI_TASK_HELLO);
        sendLine(inContact ? "STATUS" : "HELLO 1", NULL, NULL);
      }
      break;
    }

    case WIFI_TASK_HELLO:
    case WIFI_TASK_STATUS:
      if (waited >= WIFI_ANSWER_MS) noAnswer();
      break;

    case WIFI_TASK_SCAN:
      if (waited >= WIFI_SCAN_MS) noAnswer();
      break;

    case WIFI_TASK_JOIN:
      if (waited >= (joiningSeen ? WIFI_JOIN_MS : WIFI_JOINING_MS)) noAnswer();
      break;

    case WIFI_TASK_FORGET:
      if (waited >= WIFI_FORGET_MS) noAnswer();
      break;

    case WIFI_TASK_POWEROFF:
      if (waited >= WIFI_ANSWER_MS)
      {
        if (++tries < WIFI_POWEROFF_TRIES)
        {
          taskTime = now;
          sendLine("POWEROFF", NULL, NULL);
        }
        else
        {
          noAnswer();
        }
      }
      break;
  }
}

bool wifiLinkValidName(const char * name)
{
  size_t len = strlen(name);

  return len >= 1 && len <= WIFI_NAME_LEN;
}

bool wifiLinkValidPassword(const char * password)
{
  size_t len = strlen(password);

  if (len < 8 || len > 64) return false;

  for (size_t i = 0; i < len; i++)
  {
    char c = password[i];

    if (c < 0x20 || c > 0x7E) return false;
    if (len == 64 && !isHex(c) && !(c >= 'a' && c <= 'f')) return false;
  }

  return true;
}

// HELLO and STATUS may be replaced by a request from the user, everything else must end first
static bool canStart(void)
{
  return io && info.task <= WIFI_TASK_STATUS;
}

bool wifiLinkScan(void)
{
  if (!canStart()) return false;

  info.apCount = 0;
  startTask(WIFI_TASK_SCAN);
  sendLine("SCAN", NULL, NULL);
  return true;
}

bool wifiLinkJoin(const char * name, const char * password)
{
  if (!canStart() || !wifiLinkValidName(name)) return false;
  if (*password && !wifiLinkValidPassword(password)) return false;

  joiningSeen = false;
  info.joinState = WIFI_JOINING;
  info.ssid[0] = info.ip[0] = info.host[0] = '\0';
  startTask(WIFI_TASK_JOIN);
  sendLine("JOIN", name, password);
  wipePending = true;  // the send buffer still holds the password
  return true;
}

bool wifiLinkForget(void)
{
  if (!canStart()) return false;

  startTask(WIFI_TASK_FORGET);
  sendLine("FORGET", NULL, NULL);
  return true;
}

bool wifiLinkPowerOff(void)
{
  if (!io) return false;

  tries = 0;
  startTask(WIFI_TASK_POWEROFF);  // replaces whatever is running
  sendLine("POWEROFF", NULL, NULL);
  return true;
}

void wifiLinkSetBusy(bool busy)
{
  if (!io || busy == isBusy) return;

  isBusy = busy;
  lastBusy = io->getMs();
  sendLine(busy ? "BUSY" : "FREE", NULL, NULL);
}

void wifiLinkClearResult(void)
{
  info.result = WIFI_RESULT_NONE;
  info.lastTask = WIFI_TASK_NONE;
}

static bool readNumber(const char * s, uint8_t max, uint8_t * value)
{
  uint16_t v = 0;
  uint8_t digits = 0;

  for (; *s; s++)
  {
    if (*s < '0' || *s > '9' || ++digits > 3) return false;
    v = v * 10 + (*s - '0');
  }

  if (digits == 0 || v > max) return false;

  *value = v;
  return true;
}

static bool readName(const char * hex, char * name)
{
  size_t len = strlen(hex);

  if (len < 2 || len > WIFI_NAME_LEN * 2 || (len & 1)) return false;

  for (size_t i = 0; i < len; i += 2)
  {
    if (!isHex(hex[i]) || !isHex(hex[i + 1])) return false;

    char c = (hexValue(hex[i]) << 4) | hexValue(hex[i + 1]);

    if (c == '\0') return false;
    name[i / 2] = c;
  }

  name[len / 2] = '\0';
  return true;
}

static bool validIp(const char * s)
{
  if (strlen(s) > WIFI_IP_LEN) return false;

  for (uint8_t part = 0; part < 4; part++)
  {
    uint16_t v = 0;
    uint8_t digits = 0;

    for (; *s >= '0' && *s <= '9' && digits < 4; s++, digits++) v = v * 10 + (*s - '0');

    if (digits == 0 || digits > 3 || v > 255) return false;
    if (*s != (part < 3 ? '.' : '\0')) return false;
    if (part < 3) s++;
  }

  return true;
}

static bool validHost(const char * s)
{
  size_t len = strlen(s);

  if (len == 0 || len > WIFI_HOST_LEN) return false;

  for (; *s; s++)
  {
    char c = *s;

    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '.')) return false;
  }

  return true;
}

static void handleAp(uint8_t signal, uint8_t security, const char * name)
{
  if (info.task != WIFI_TASK_SCAN || info.apCount >= WIFI_MAX_APS) return;

  for (uint8_t i = 0; i < info.apCount; i++)
    if (strcmp(info.ap[i].name, name) == 0) return;

  strcpy(info.ap[info.apCount].name, name);
  info.ap[info.apCount].signal = signal;
  info.ap[info.apCount].security = security;
  info.apCount++;
}

static void handleState(WIFI_STATE state)
{
  // an answer to an older STATUS can still arrive after a new request was sent
  bool settled = io->getMs() - taskTime >= 2000;

  if (state == WIFI_BUSY)
  {
    if (info.task > WIFI_TASK_STATUS)
    {
      if (info.task == WIFI_TASK_JOIN) info.joinState = WIFI_BUSY;
      endTask(WIFI_RESULT_REFUSED);
    }
    else if (info.task != WIFI_TASK_NONE)
    {
      endTask(WIFI_RESULT_DONE);
    }
    return;  // it says nothing about the Wi-Fi itself
  }

  // the end of a JOIN whose own answer was lost
  if (info.lastTask == WIFI_TASK_JOIN && info.result == WIFI_RESULT_SILENT && state != WIFI_JOINING)
  {
    info.joinState = (state == WIFI_IDLE || state == WIFI_OFF) ? WIFI_FAIL : state;
    info.result = (state == WIFI_CONNECTED) ? WIFI_RESULT_DONE : WIFI_RESULT_FAILED;
  }

  if (info.state != state) info.revision++;
  info.state = state;
  if (state != WIFI_CONNECTED)
    info.ssid[0] = info.ip[0] = info.host[0] = '\0';

  switch (info.task)
  {
    case WIFI_TASK_STATUS:
      endTask(WIFI_RESULT_DONE);
      break;

    case WIFI_TASK_SCAN:
      if (state == WIFI_OFF || state == WIFI_FAIL) endTask(WIFI_RESULT_FAILED);
      break;

    case WIFI_TASK_JOIN:
      if (state == WIFI_JOINING)
        joiningSeen = true;
      else if (state == WIFI_CONNECTED && (joiningSeen || settled))
      {
        info.joinState = state;
        endTask(WIFI_RESULT_DONE);
      }
      else if ((state >= WIFI_BADPASS && state <= WIFI_FAIL) || state == WIFI_OFF)
      {
        info.joinState = state;
        endTask(WIFI_RESULT_FAILED);
      }
      break;

    case WIFI_TASK_FORGET:
      if (state == WIFI_IDLE || state == WIFI_OFF)
        endTask(WIFI_RESULT_DONE);
      else if (state == WIFI_FAIL || (state == WIFI_CONNECTED && settled))
        endTask(WIFI_RESULT_FAILED);
      break;

    case WIFI_TASK_POWEROFF:
      if (state == WIFI_BYE) endTask(WIFI_RESULT_DONE);
      break;

    default:
      break;
  }
}

void wifiLinkReceive(const char * line, uint16_t len)
{
  char buf[WIFI_MAX_LINE_RX + 1];
  char * field[MAX_FIELDS];
  uint8_t count = 0;
  uint8_t sum = 0;

  if (!io || len == 0 || len > WIFI_MAX_LINE_RX) return;

  memcpy(buf, line, len);
  if (buf[len - 1] == '\n') len--;
  if (len > 0 && buf[len - 1] == '\r') len--;
  if (len < 7) return;  // "@W X*HH"

  // checksum
  len -= 3;
  if (buf[len] != '*' || !isHex(buf[len + 1]) || !isHex(buf[len + 2])) return;

  for (uint16_t i = 0; i < len; i++)
  {
    if (buf[i] < 0x20 || buf[i] > 0x7E || buf[i] == '*') return;
    sum ^= (uint8_t) buf[i];
  }

  if (sum != ((hexValue(buf[len + 1]) << 4) | hexValue(buf[len + 2]))) return;
  buf[len] = '\0';

  // split into fields, with exactly one space between them
  if (memcmp(buf, "@W ", 3) != 0) return;

  for (char * p = buf + 3; p; )
  {
    char * end = strchr(p, ' ');

    if (*p == ' ' || *p == '\0' || count == MAX_FIELDS) return;

    field[count++] = p;
    if (end) *end++ = '\0';
    p = end;
  }

  // the words
  const char * word = field[0];

  if (strcmp(word, "HELLO") == 0)
  {
    if (count != 3 || strcmp(field[1], "1") != 0) return;
    if (strcmp(field[2], "PI") != 0 && strcmp(field[2], "ESP32") != 0) return;

    if (info.task <= WIFI_TASK_HELLO)  // also after a late answer
    {
      info.task = WIFI_TASK_NONE;
      startTask(WIFI_TASK_STATUS);
      sendLine("STATUS", NULL, NULL);
    }
  }
  else if (strcmp(word, "AP") == 0)
  {
    uint8_t n, signal, security;
    char name[WIFI_NAME_LEN + 1];

    if (count != 5 || !readNumber(field[1], WIFI_MAX_APS - 1, &n) || !readNumber(field[2], 100, &signal)
        || !readNumber(field[3], 2, &security) || !readName(field[4], name)) return;

    handleAp(signal, security, name);
  }
  else if (strcmp(word, "END") == 0)
  {
    uint8_t n;

    if (count != 2 || !readNumber(field[1], WIFI_MAX_APS, &n)) return;

    if (info.task == WIFI_TASK_SCAN) endTask(WIFI_RESULT_DONE);
  }
  else if (strcmp(word, "STATE") == 0)
  {
    uint8_t state = WIFI_OFF;

    if (count != 2) return;
    while (state <= WIFI_BYE && strcmp(field[1], stateWords[state]) != 0) state++;
    if (state > WIFI_BYE) return;

    handleState((WIFI_STATE) state);
  }
  else if (strcmp(word, "SSID") == 0)
  {
    char name[WIFI_NAME_LEN + 1];

    if (count != 2 || !readName(field[1], name)) return;

    if (info.state == WIFI_CONNECTED && strcmp(info.ssid, name) != 0)
    {
      strcpy(info.ssid, name);
      info.revision++;
    }
  }
  else if (strcmp(word, "IP") == 0)
  {
    if (count != 2 || !validIp(field[1])) return;

    if (info.state == WIFI_CONNECTED && strcmp(info.ip, field[1]) != 0)
    {
      strcpy(info.ip, field[1]);
      info.revision++;
    }
  }
  else if (strcmp(word, "NAME") == 0)
  {
    if (count != 2 || !validHost(field[1])) return;

    if (info.state == WIFI_CONNECTED && strcmp(info.host, field[1]) != 0)
    {
      strcpy(info.host, field[1]);
      info.revision++;
    }
  }
  else
  {
    return;  // unknown word
  }

  missed = 0;

  if (!inContact)
  {
    inContact = true;
    info.revision++;
  }
}
