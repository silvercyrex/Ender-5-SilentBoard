#include "PiLink.h"
#include <string.h>
#include "Pictures.h"
#include "WiFiLink.h"

#define LIVE_MS        5000
#define LIVE_BUSY_MS   30000   // during a print of the screen
#define LIVE_OLD_MS    60000   // a Pi with an old program may get a new one
#define LIVE_MISSES    3
#define REST_MS        5000    // after a question that was never answered
#define PIC_WAIT_MS    1000
#define PIC_WAITS      30
#define PART           60      // bytes in one line
#define BLOCK          240     // bytes for one question

PI_LIVE piLive = {PI_STARTING, WIFI_NEVER, -1, 0, 0, 0, 0, -1};
PI_FILE piFiles[4];
int16_t piFilesTotal = -1;
bool piFilesReady = false;
uint8_t piCurve[2][PI_CURVE_N];
bool piCurveReady[2];

static struct
{
  uint32_t asked, first, clockTime;  // first: the first question that was not answered
  int32_t rev;                       // -1: not known
  PI_STATE told, state;              // state, wifi: what was worked out last
  PI_WIFI wifi;
  uint8_t missed;
  bool on, open, contact, known, old, wifiOk, wasSetUp, clockKnown;
} live;

typedef enum { Q_NONE, Q_START, Q_DELETE, Q_FILE, Q_LIST, Q_PIC, Q_GET, Q_CURVE, Q_REST } QUESTION;  // REST: a picture that nobody wants any more may still come

static const struct { const char * word; uint16_t wait; uint8_t tries; } questions[] = {
  {"", 0, 0}, {"START ", 15000, 3}, {"DELETE ", 8000, 3}, {"FILE ", WIFI_ANSWER_MS, 3}, {"LIST ", WIFI_ANSWER_MS, 3}, {"PIC ", WIFI_ANSWER_MS, 3},
  {"GET ", 300, 5}, {"CURVE ", WIFI_ANSWER_MS, 3}, {"", 500, 1}};

static struct { QUESTION what; uint8_t tries; uint32_t sent, restSince; bool rest; } q;

static struct { uint16_t first; uint8_t count, haveCount, got; uint16_t haveFirst; int32_t haveRev; uint32_t file; PI_FILE fresh[4]; } list;
static struct { uint32_t id, time; uint16_t bytes, crc, sum, next, until; char size; uint8_t waits, wrong; bool begun, opened; } pic;  // next: first byte that is missing
static struct { uint32_t id; uint16_t n; QUESTION what; PI_RESULT result; } act = {.result = PI_DONE};
static uint8_t curveAsk = 0;  // one bit for each axis

static __attribute__((noinline)) uint32_t now(void) { return wifiLinkMs(); }

static bool answers(void) { return live.contact && live.known && live.missed < LIVE_MISSES; }

//
// Lines to the Pi
//

static char * putId(char * p, uint32_t id)
{
  for (int8_t i = 28; i >= 0; i -= 4) *p++ = "0123456789ABCDEF"[id >> i & 15];
  return p;
}

static char * putNumber(char * p, uint16_t v)
{
  if (v >= 10) p = putNumber(p, v / 10);
  *p++ = '0' + v % 10;
  return p;
}

static void ask(QUESTION what)
{
  char line[32], * p = line + strlen(strcpy(line, questions[what].word));

  switch (what)
  {
    case Q_START:  p = putId(p, act.id); *p++ = ' '; p = putNumber(p, act.n); break;
    case Q_DELETE: p = putId(p, act.id); break;
    case Q_FILE:   p = putId(p, list.file); break;
    case Q_LIST:   p = putNumber(p, list.first); *p++ = ' '; p = putNumber(p, list.count); list.got = 0; break;
    case Q_CURVE:  if (PI_CURVES) *p++ = curveAsk & 1 ? 'X' : 'Y'; break;
    default:
      p = putId(p, pic.id); *p++ = ' '; *p++ = pic.size;
      if (what == Q_GET) { *p++ = ' '; p = putNumber(p, pic.next); pic.until = pic.next + BLOCK; }
  }
  *p = '\0';

  if (q.what != what) q.tries = 0;
  q.what = what;
  q.tries++;
  q.sent = now();
  wifiLinkSend(line);
}

static void picOver(bool good)
{
  uint32_t id = pic.id;

  pic.id = 0;
  picEnd(id, good);
}

static void giveUp(void)
{
  QUESTION what = q.what;

  q.what = Q_NONE;
  if (what == Q_START || what == Q_DELETE) act.result = PI_NOANSWER;
  else if (what == Q_PIC || what == Q_GET) picOver(false);
  else if (what == Q_CURVE) curveAsk = 0;
  else if (what != Q_REST) { q.rest = true; q.restSince = now(); }
}

//
// What the pages want
//

void piWantFiles(uint16_t first, uint8_t count)
{
  if (count > 4) count = 4;
  if (count) list.file = 0;
  if (list.first == first && list.count == count) return;

  list.first = first;
  list.count = count;
  if (q.what == Q_LIST) q.what = Q_NONE;
  if (count && answers() && (list.haveFirst != first || list.haveCount != count))
  {
    piFilesReady = false;
    list.haveCount = 0;  // or the page that comes back to the old place would wait for ever: nothing would be asked
  }
}

void piWantFile(uint32_t id)
{
  list.count = list.haveCount = 0;
  list.file = id;
  if (q.what == Q_LIST || q.what == Q_FILE) q.what = Q_NONE;
  if (answers()) piFilesReady = false;
}

void piWantPicture(uint32_t id, char size)
{
  if (id == pic.id && (id == 0 || size == pic.size)) return;

  if (q.what == Q_GET) q.what = Q_REST;  // its lines do not say to which picture they belong
  if (q.what == Q_PIC) q.what = Q_NONE;
  pic.id = id;
  pic.size = size;
  pic.waits = pic.wrong = 0;
  pic.begun = false;
  pic.time = now() - PIC_WAIT_MS;
}

void piWantCurves(void) { curveAsk = 3; }

static bool wish(QUESTION what, uint32_t id)
{
  if (act.result == PI_WAIT || !answers()) return false;

  if (what == Q_START) act.n = (act.n + 1 + now() % 5000) % 10000;  // never the one before, also not after a restart of the screen
  act.what = what;
  act.id = id;
  act.result = PI_WAIT;
  return true;
}

bool piStart(uint32_t id)  { return wish(Q_START, id); }
bool piDelete(uint32_t id) { return wish(Q_DELETE, id); }
PI_RESULT piResult(void)   { return act.result; }

//
// Time goes by
//

void piLinkStart(bool wasSetUp)
{
  memset(&live, 0, sizeof(live));
  live.on = true;
  live.rev = list.haveRev = -1;
  live.wasSetUp = wasSetUp;
}

bool piLinkSearches(void) { return live.on; }
bool piLinkUnsure(void)   { return live.known && live.missed > 0; }

static void liveTick(uint32_t t)
{
  bool contact = wifiLinkContact() == WIFI_CONTACT_OK && wifiInfo->state != WIFI_BYE;

  if (contact && !live.contact)
  { // maybe with another program than before
    live.known = live.old = live.open = false;
    live.missed = 0;
    live.asked = t - LIVE_OLD_MS;
  }
  live.contact = contact;

  if (live.open && t - live.asked >= WIFI_ANSWER_MS)
  {
    live.open = false;
    if (live.missed++ == 0) live.first = live.asked;
    if (live.missed > 100) live.missed = 100;
    if (!live.known && live.missed >= 2 && t - wifiLinkHeard() <= t - live.first) live.old = true;  // it answers, but not this
  }

  uint32_t pause = live.old ? LIVE_OLD_MS : live.missed ? 0 : wifiLinkIsBusy() ? LIVE_BUSY_MS : LIVE_MS;

  if (contact && !live.open && t - live.asked >= pause && wifiInfo->task != WIFI_TASK_JOIN)  // the line with the password leaves the buffer first
  {
    live.open = true;
    live.asked = t;
    wifiLinkSend("LIVE");
  }

  // the clock goes on by itself between two answers
  while (live.clockKnown && t - live.clockTime >= 60000)
  {
    live.clockTime += 60000;
    if (++piLive.clock < 1440) continue;
    piLive.clock = 0;
    piLive.weekday = piLive.weekday % 7 + 1;
  }

  // what the pages see. Only a change is written
  bool good = answers();
  PI_STATE state = good ? live.told : contact && live.old ? PI_OLD : live.missed >= LIVE_MISSES || wifiLinkContact() == WIFI_CONTACT_SILENT ? PI_SILENT : PI_STARTING;
  bool online = good ? live.wifiOk : live.old && contact && wifiInfo->state == WIFI_CONNECTED;

  if (online) live.wasSetUp = true;
  else if (wifiInfo->lastTask == WIFI_TASK_FORGET && wifiInfo->state == WIFI_IDLE) live.wasSetUp = false;

  PI_WIFI wifi = online ? WIFI_GOOD : live.wasSetUp && state != PI_STARTING ? WIFI_LOST : WIFI_NEVER;

  if (wifi != live.wifi) piLive.wifi = live.wifi = wifi;
  if (state != live.state)
  {
    piLive.state = live.state = state;
    if (!good) piLive.minutes = -1;  // they would stand still
  }
}

void piLinkTick(void)
{
  uint32_t t = now();

  liveTick(t);

  if (!answers())
  {
    if (act.result == PI_WAIT) act.result = PI_NOANSWER;
    if (pic.id) picOver(false);
    q.what = Q_NONE;
    return;
  }

  if (q.what != Q_NONE)
  {
    if (t - q.sent < questions[q.what].wait) return;
    if (q.tries < questions[q.what].tries) ask(q.what); else giveUp();
    return;
  }

  if (q.rest && t - q.restSince >= REST_MS) q.rest = false;

  if (act.result == PI_WAIT) ask(act.what);
  else if (list.file && !piFilesReady && !q.rest) ask(Q_FILE);
  else if (list.count && !q.rest && (list.haveFirst != list.first || list.haveCount != list.count || list.haveRev != live.rev)) ask(Q_LIST);
  else if (pic.id && pic.begun) ask(Q_GET);
  else if (pic.id && t - pic.time >= PIC_WAIT_MS) ask(Q_PIC);
  else if (PI_CURVES && curveAsk) ask(Q_CURVE);
}

//
// Lines from the Pi
//

// What stands in the fields behind the word. Small letters may also be "-", nothing is known then
//   0 to 6: a number up to maxOf[]    m: up to 9999    t: up to 999
//   I: 8 digits, not all 0    j: 8 digits    h: 4 digits    c: weekday and time, "31405"    S: text, looked at later
enum { L_LIVE, L_FILE, L_LIST, L_PIC, L_PIX, L_START, L_DELETE, L_CURVE, L_COUNT };
static const char words[L_COUNT][7] = {"LIVE", "FILE", "LIST", "PIC", "PIX", "START", "DELETE", "CURVE"};
static const char formats[L_COUNT][8] = {"c0Shj3m", "1I5SS", "42th", "ISS6S", "6S", "I5S", "IS", "SS"};
static const uint16_t maxOf[] = {1, 3, 4, 100, 999, 9999, 13249};

static uint32_t v[9];     // the values
static bool known[9];     // false: "-"

static __attribute__((noinline)) bool isNothing(const char * s) { return s[0] == '-' && s[1] == '\0'; }

static bool readHex(const char * s, uint8_t digits, uint32_t * value)
{
  if (strlen(s) != digits) return false;
  for (*value = 0; *s; s++)
  {
    uint8_t d = *s - '0';

    if (d > 9) d = *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 16;
    if (d > 15) return false;
    *value = *value << 4 | d;
  }
  return true;
}

static bool readField(char kind, const char * s, uint8_t i)
{
  uint16_t number;

  v[i] = 0;
  known[i] = !(kind >= 'a' && isNothing(s));
  if (kind == 'S' || !known[i]) return true;

  if (kind == 'c')
  {
    if (!readHex(s, 5, &v[i])) return false;

    uint16_t t = v[i];  // the digits are those of the time

    v[0] = (t >> 12) * 600 + (t >> 8 & 15) * 60 + (t >> 4 & 15) * 10 + (t & 15);
    return v[i] >> 16 >= 1 && v[i] >> 16 <= 7 && t < 0x2400 && (t & 0x0F00) < 0x0A00 && (t & 0xF0) < 0x60 && (t & 15) < 10;
  }

  if (kind == 'h') return readHex(s, 4, &v[i]);
  if (kind == 'j' || kind == 'I') return readHex(s, 8, &v[i]) && (v[i] || kind == 'j');
  if (!wifiLinkNumber(s, kind == 'm' ? 9999 : kind == 't' ? 999 : maxOf[kind - '0'], &number)) return false;
  v[i] = number;
  return true;
}

static uint8_t wordOf(const char * s, const char * list)  // number in a list "ONE TWO ". Not in it: the one behind the last
{
  uint8_t i = 0, n = strlen(s);

  for (; *list; i++)
  {
    const char * end = strchr(list, ' ');

    if (end - list == n && !memcmp(list, s, n)) break;
    list = end + 1;
  }
  return i;
}

static void gotLive(char ** f)
{
  uint8_t state = wordOf(f[3], "STARTING OFF KEY NOPRINTER HELD READY PRINTING PAUSED ENDING ");  // as PI_STATE

  if (known[1])
  { // a Pi that has forgotten the time does not make the screen forget it
    piLive.clock = v[0];
    piLive.weekday = v[1] >> 16;
    live.clockTime = now();
    live.clockKnown = true;
  }

  live.state = live.told = piLive.state = state < 9 ? (PI_STATE) state : PI_OFF;
  live.wifiOk = v[2];
  live.rev = known[4] ? (int32_t) v[4] : -1;
  live.known = true;
  live.old = live.open = false;
  live.missed = 0;
  piLive.rev = v[4];
  piLive.job = v[5];
  piLive.percent = v[6];
  piLive.minutes = known[7] ? (int16_t) v[7] : -1;
}

static bool gotFile(char ** f)
{
  PI_FILE file = {v[2], v[3]};
  uint8_t n = strlen(f[4]);
  bool gone = isNothing(f[5]);

  if (!isNothing(f[4]))
  {
    if (n > 6) return false;
    for (uint8_t i = 0; i < n; i++) if (!((f[4][i] >= 'A' && f[4][i] <= 'Z') || (f[4][i] >= '0' && f[4][i] <= '9'))) return false;
    strcpy(file.material, f[4]);
  }

  n = strlen(f[5]);
  if (!gone && (n < 2 || n > 60 || (n & 1))) return false;
  for (uint8_t i = 0; !gone && i < n; i += 2)
    if (!wifiLinkHex(f[5] + i, (uint8_t *) &file.name[i / 2]) || (uint8_t) file.name[i / 2] < 0x20) return false;

  if (q.what == Q_LIST && !gone)
  {
    list.fresh[v[1]] = file;
    list.got |= 1 << v[1];
  }
  else if (q.what == Q_FILE && file.id == list.file)
  {
    q.what = Q_NONE;
    piFilesReady = !gone;
    if (gone) list.file = 0; else piFiles[0] = file;
  }
  return true;
}

static void gotList(void)
{
  uint8_t got = list.got, sent = v[2];

  if (q.what != Q_LIST) return;
  list.got = 0;
  // the answer to a question before this one: ours comes next. A line was lost: asks again after the time
  if (v[1] != list.first || got != (1 << sent) - 1 || sent > list.count) return;

  q.what = Q_NONE;
  memset(piFiles, 0, sizeof(piFiles));
  memcpy(piFiles, list.fresh, sent * sizeof(PI_FILE));
  piFilesTotal = known[3] ? (int16_t) v[3] : -1;
  piFilesReady = known[3];
  list.haveFirst = v[1];
  list.haveCount = list.count;
  list.haveRev = live.rev = known[4] ? (int32_t) v[4] : -1;
}

static bool gotPic(char ** f)
{
  uint8_t state = wordOf(f[3], "READY WAIT ");
  uint32_t crc;

  if (state == 0 && (v[4] < 8 || !readHex(f[5], 4, &crc))) return false;
  if (v[1] != pic.id || f[2][0] != pic.size || (q.what != Q_PIC && q.what != Q_GET)) return true;

  q.what = Q_NONE;
  pic.begun = (state == 0);
  pic.time = now();

  if (state == 0)
  {
    pic.bytes = v[4];
    pic.crc = crc;
    pic.sum = 0xFFFF;
    pic.next = 0;
    pic.opened = false;
  }
  else if (state > 1 || ++pic.waits >= PIC_WAITS) picOver(false);
  return true;
}

static uint8_t decode(const char * s, uint8_t * out)  // Base64
{
  uint8_t n = 0, have = 0;
  uint16_t bits = 0;

  for (; *s && *s != '='; s++)
  {
    char c = *s;
    uint8_t six = c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= 'A' && c <= 'Z' ? c - 'A' : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : 64;

    if (six > 63) return 0;
    bits = bits << 6 | six;
    have += 6;
    if (have < 8) continue;
    have -= 8;
    if (n < PART) out[n] = bits >> have;
    n++;
  }
  return n;
}

static void gotPix(char ** f)
{
  uint8_t data[PART];
  uint16_t at = v[1], n = pic.bytes - at;

  if (q.what == Q_REST) q.sent = now();
  if (q.what != Q_GET || at != pic.next) return;  // twice, or one before it was lost
  if (n > PART) n = PART;
  if (decode(f[2], data) != n) return;

  if (!pic.opened && !picBegin(pic.id, pic.size, data[1], data[2], pic.bytes, pic.crc))
  {
    q.what = Q_NONE;
    picOver(false);
    return;
  }

  pic.opened = true;
  q.sent = now();
  if (!picData(pic.id, at / PART, data, n)) return;  // it is not ready for it, so it comes again

  for (uint8_t i = 0; i < n; i++)
  {
    pic.sum ^= data[i] << 8;
    for (uint8_t k = 0; k < 8; k++) pic.sum = pic.sum << 1 ^ (pic.sum & 0x8000 ? 0x1021 : 0);
  }

  pic.next += n;
  q.tries = 1;
  if (pic.next < pic.until && pic.next < pic.bytes) return;

  q.what = Q_NONE;  // the next block
  if (pic.next < pic.bytes) return;
  if (pic.sum != pic.crc && ++pic.wrong < 3) pic.begun = false;  // noise that no checksum of a line has found: all of it once more
  else picOver(pic.sum == pic.crc);
}

static void gotAct(QUESTION what, const char * word)
{
  if (act.result != PI_WAIT || act.what != what || v[1] != act.id || (what == Q_START && v[2] != act.n)) return;

  act.result = (PI_RESULT) (PI_DONE + wordOf(word, "OK GONE BUSY NOPRINTER NOOCTO "));  // as PI_RESULT, from PI_DONE on
  if (what == Q_DELETE && act.result == PI_GONE) act.result = PI_DONE;
  if (q.what == what) q.what = Q_NONE;
  live.asked -= LIVE_BUSY_MS;  // look at once what has changed
}

static bool gotCurve(char ** f)
{
  uint8_t a = f[1][0] - 'X', heights[PI_CURVE_N];

  if (a > 1 || f[1][1] || (!isNothing(f[2]) && strlen(f[2]) != 2 * PI_CURVE_N)) return false;
  piCurveReady[a] = !isNothing(f[2]);
  if (piCurveReady[a])
  {
    for (uint8_t i = 0; i < PI_CURVE_N; i++) if (!wifiLinkHex(f[2] + 2 * i, &heights[i])) return false;
    memcpy(piCurve[a], heights, PI_CURVE_N);
  }

  curveAsk &= ~(1 << a);
  if (q.what == Q_CURVE) q.what = Q_NONE;
  return true;
}

bool piLinkWord(char ** f, uint8_t count)
{
  uint8_t w = 0;

  while (strcmp(f[0], words[w]) != 0) if (++w == L_COUNT) return false;
  if (!live.on || count != strnlen(formats[w], 8) + 1) return false;
  for (uint8_t i = 1; i < count; i++) if (!readField(formats[w][i - 1], f[i], i)) return false;

  switch (w)
  {
    case L_LIVE:   gotLive(f); break;
    case L_FILE:   return gotFile(f);
    case L_LIST:   gotList(); break;
    case L_PIC:    return gotPic(f);
    case L_PIX:    gotPix(f); break;
    case L_START:  gotAct(Q_START, f[3]); break;
    case L_DELETE: gotAct(Q_DELETE, f[2]); break;
    default:       return PI_CURVES && gotCurve(f);
  }
  return true;
}
