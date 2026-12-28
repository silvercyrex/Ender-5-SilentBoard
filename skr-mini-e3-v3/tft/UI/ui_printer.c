// Everything between the pages and the printer: values, questions, save, heat, moves, map. Jobs: ui_jobs.c. Settings on the
// stick: ui_copy.c. See design/parts/3.md and 7.md
#include "ui_printer.h"
#include "includes.h"
#include "Maintainer.h"
#include "PiLink.h"
#include "LineGuard.h"
#include "PrintGuard.h"
#include "Vibration.h"
#include "ui_frame.h"
#include "ui_kit.h"
#include "ui_pages.h"
#include "ui_prefs.h"
#include "ui_inside.h"
#include "SettingsTable.inc"

_Static_assert(UI_ROWS == UI_ROW_COUNT, "UI_ROW_COUNT in ui_printer.h must be the number of rows of design/pages.py");

#define QUIET_MS   10000            // so long without a sign of life: no answer
#define FRESH_MS   (10 * 60000UL)   // while something prints, younger values are shown without a new question

static uint32_t now(void) { return OS_GetTimeMs(); }
static bool starts(const char * s, const char * with) { return strncmp(s, with, strlen(with)) == 0; }

//
// The values. Whole numbers: shown value x 10^decimals
//

int32_t uiValue[UI_ROW_COUNT];
bool uiUnsaved = false, uiMapChanged = false;

static int32_t * into = uiValue;      // or a list of its own, while a copy from the stick is read
static bool mapHalf = false;          // the map in the printer is only half measured, N10
static bool mapCut = false;           // ... and the last measuring was stopped, so a map that is stored now is a half one too
static int8_t meshSlot = -1;
static int32_t forgotten = 0;         // M85, wanted minutes. Off while a wizard, a job or an own print runs, N16
static bool forgottenHeld = false;

static const int32_t TEN[] = {1, 10, 100, 1000, 10000};
static const uint16_t FACTOR[] = {1, 60, 1000, 255};  // 255: 100 % = 255

static int32_t divide(int32_t a, int32_t b) { return (a >= 0 ? a + b / 2 : a - b / 2) / b; }

// the row with this code
uint8_t uiRow(const char * code)
{
  uint8_t i = 0;

  while (i < UI_ROW_COUNT - 1 && strcmp(uiRows[i].code, code) != 0) i++;
  return i;
}

// " X-12.3456" behind the beginning of a line -> value x 10^4
static bool number(const char * line, char letter, int32_t * out)
{
  for (; *line && *line != ';'; line++)
  {
    if (line[0] != ' ' || line[1] != letter) continue;

    const char * p = line + 2;
    bool minus = (*p == '-'), any = false;
    int32_t v = 0;
    int8_t dec = -1;

    if (*p == '-' || *p == '+') p++;

    for (; (*p >= '0' && *p <= '9') || (*p == '.' && dec < 0); p++)
    {
      if (*p == '.') { dec = 0; continue; }
      if (dec == 4) continue;
      if (v > 20000000) return false;
      any = true;
      v = v * 10 + *p - '0';
      if (dec >= 0) dec++;
    }

    if (!any) return false;

    for (dec = MAX(dec, 0); dec < 4; dec++)
    {
      if (v > 200000000) return false;
      v *= 10;
    }

    *out = minus ? -v : v;
    return true;
  }

  return false;
}

static int32_t whole(const char * p)  // "-12abc" -> -12
{
  bool minus = (*p == '-');
  int32_t n = 0;

  if (minus) p++;
  for (; *p >= '0' && *p <= '9' && n < 1000000; p++) n = n * 10 + *p - '0';
  return minus ? -n : n;
}

static int32_t toShown(const UI_ROW * r, int32_t v)  // v x 10^4 of the command -> shown x 10^decimals
{
  uint8_t dec = r->scale & 15, f = r->scale >> 4;

  if (f == 3) return divide(v / 100, 255);  // only whole percents
  return divide(v, FACTOR[f] * (TEN[4] / TEN[dec]));
}

// One line of the printer, or of a copy on the stick. true: it is about a value of the table
bool uiTakeLine(const char * s)
{
  char k[24];
  bool taken = false;

  if (starts(s, "echo:")) s += 5;
  while (*s == ' ') s++;

  if (starts(s, "Advance K="))  // the answer to M900 alone
  {
    snprintf(k, sizeof(k), "M900 K%s", s + 10);
    s = k;
  }
  else if (starts(s, "Cold extrudes "))
  {
    const char * p = strstr(s, "(min temp ");

    if (p) into[uiRow("=COLD")] = whole(p + 10);
    return true;
  }
  else if (starts(s, "Inactivity timeout "))
  {
    if (!forgottenHeld) { into[uiRow("=M85")] = whole(s + 19) / 60; if (into == uiValue) forgotten = into[uiRow("=M85")]; }
    return true;
  }

  bool chip = strstr(s, " chopper ") != NULL, begin = starts(s, "G21 ;");

  if (s[0] != 'M' && !chip && !begin) return false;

  for (uint8_t i = 0; i < UI_ROW_COUNT; i++)
  {
    const UI_ROW * r = &uiRows[i];
    const char * c = r->code;
    int32_t v;

    if (c[0] == 'M')
    {
      uint8_t n = strlen(c) - 2;  // "M593 X F": the beginning is "M593 X", the letter F

      if (!strncmp(s, c, n) && s[n] == ' ')
      {
        taken = true;
        if (number(s + n, c[n + 1], &v)) into[i] = toShown(r, v);
      }
    }
    else if (starts(c, "=M569 "))
    { // only the quiet motors are named: "M569 S1 X Y Z". "G21" is the first line of every M503: all four off. After that the named ones go on, never off, because the filament motor has a line of its own
      char letter[3] = {' ', c[6], '\0'};

      if (begin) into[i] = 0;
      if (starts(s, "M569 S1 ") && strstr(s + 7, letter)) into[i] = 1;
      taken |= starts(s, "M569 ");
    }
    else if (chip && starts(c, "=M919 ") && s[0] == c[6])  // "X chopper .toff: 4 .hend: 2 .hstrt: 1"
    {
      const char * key = c[7] == 'O' ? ".toff: " : c[7] == 'P' ? ".hend: " : ".hstrt: ";
      const char * p = strstr(s, key);

      if (p) into[i] = whole(p + strlen(key));
      taken = true;
    }
  }

  return taken;
}

void uiTakeInto(int32_t * list) { into = list ? list : uiValue; }

static char * put(char * o, const UI_ROW * r, int32_t v)  // the value as the command wants it
{
  uint8_t dec = r->scale & 15, f = r->scale >> 4;

  if (f == 3) v = divide(v * 255, 100); else v *= FACTOR[f];
  if (v < 0) { *o++ = '-'; v = -v; }

  o += sprintf(o, "%ld", (long) (v / TEN[dec]));

  if (dec)
  {
    *o++ = '.';
    for (int8_t k = dec; k-- > 0; ) *o++ = '0' + v % TEN[dec] / TEN[k] % 10;
    *o = '\0';
  }

  return o;
}

// The command for a value, without a line end, at most 60 characters. "" if the printer has not told what must go with it
void uiCommand(char * o, uint8_t row, int32_t v)
{
  const UI_ROW * r = &uiRows[row];
  const char * c = r->code;

  *o = '\0';

  if (c[0] == 'M')
  {
    uint8_t n = strlen(c) - 1;

    o = put(o + sprintf(o, "%s", c), r, v);

    if (r->flags & F_GROUP)  // values that Marlin would set to something else if they were missing
      for (uint8_t k = 0; k < UI_ROW_COUNT; k++)
        if (k != row && uiValue[k] != UI_UNKNOWN && !strncmp(uiRows[k].code, c, n) && !uiRows[k].code[n + 1])
          o = put(o + sprintf(o, " %c", uiRows[k].code[n]), &uiRows[k], uiValue[k]);
  }
  else if (starts(c, "=M569 ")) sprintf(o, "M569 S%ld %c", (long) v, c[6]);
  else if (starts(c, "=M919 "))
  {
    char * begin = o;

    o += sprintf(o, "M919");
    for (uint8_t k = 0; k < UI_ROW_COUNT; k++)
    {
      if (strncmp(uiRows[k].code, c, 7) != 0) continue;
      if (k != row && uiValue[k] == UI_UNKNOWN) { *begin = '\0'; return; }  // one alone sets the other two back
      o += sprintf(o, " %c%ld", uiRows[k].code[7], (long) (k == row ? v : uiValue[k]));
    }
    sprintf(o, " %c", c[6]);
  }
  else if (!strcmp(c, "=COLD"))  sprintf(o, "M302 S%ld", (long) v);
  else if (!strcmp(c, "=M84"))   sprintf(o, "M84 S%ld", (long) v);
  else if (!strcmp(c, "=M85"))   sprintf(o, "M85 S%ld", (long) v * 60);
  else if (!strcmp(c, "=FAN"))   sprintf(o, "M106 S%ld", (long) divide(v * 255, 100));
  else if (!strcmp(c, "=SHIFT")) put(o + sprintf(o, "G29 P6 C"), r, v);
}

// "M851 X-42.0 Y-5.0 Z-2.10"
void uiCommandXyz(char * o, const char * code, const int32_t v[3])
{
  o += sprintf(o, "%s", code);

  for (uint8_t i = 0; i < 3; i++)
  {
    char name[8];

    sprintf(name, "%s %c", code, 'X' + i);
    o = put(o + sprintf(o, " %c", 'X' + i), &uiRows[uiRow(name)], v[i]);
  }
}

bool uiAllowed(uint8_t row, int32_t v)
{
  const UI_ROW * r = &uiRows[row];

  return !(r->flags & F_LOCKED) && ((v == 0 && (r->flags & F_ZERO)) || (v >= r->min && v <= r->max));
}

// "0 or 20 to 100": below 20 comes 0, above 0 comes 20
int32_t uiStepped(uint8_t row, int32_t v, int32_t by)
{
  const UI_ROW * r = &uiRows[row];

  if (r->flags & F_ZERO)
  {
    if (v == 0) return by > 0 ? r->min : 0;
    if (by < 0 && v <= r->min) return 0;
  }

  v += by * r->step;
  return v < r->min ? r->min : v > r->max ? r->max : v;
}

//
// The values of the screen itself, rows with "@"
//

typedef enum { AS_BYTE, AS_WORD, AS_FLOAT, AS_BIT, AS_LIGHT, AS_TEXTS } AS;

static const struct { const char * name; void * at; uint8_t as, bit; } screen[] = {
  {"auto_load_leveling", &infoSettings.auto_load_leveling, AS_BYTE, 0},
  {"pause_retract_len", &infoSettings.pause_retract_len, AS_FLOAT, 0},
  {"resume_purge_len", &infoSettings.resume_purge_len, AS_FLOAT, 0},
  {"pause_z_raise", &infoSettings.pause_z_raise, AS_FLOAT, 0},
  {"pause_feed_e", &infoSettings.pause_feedrate[FEEDRATE_E], AS_WORD, 0},
  {"pause_pos_x", &infoSettings.pause_pos[X_AXIS], AS_FLOAT, 0},
  {"pause_pos_y", &infoSettings.pause_pos[Y_AXIS], AS_FLOAT, 0},
  {"pause_feed_xy", &infoSettings.pause_feedrate[FEEDRATE_XY], AS_WORD, 0},
  {"pause_feed_z", &infoSettings.pause_feedrate[FEEDRATE_Z], AS_WORD, 0},
  {"speed_xy", &infoSettings.xy_speed[1], AS_WORD, 0},
  {"speed_z", &infoSettings.z_speed[1], AS_WORD, 0},
  {"min_ext_temp", &infoSettings.min_ext_temp, AS_WORD, 0},
  {"prog_source", &infoSettings.prog_source, AS_BYTE, 0},
  {"lcd_brightness", &infoSettings.lcd_brightness, AS_LIGHT, 0},
  {"lcd_idle_brightness", &infoSettings.lcd_idle_brightness, AS_LIGHT, 0},
  {"lcd_idle_time", &infoSettings.lcd_idle_time, AS_BYTE, 0},
  {"lcd_lock_on_idle", &infoSettings.lcd_lock_on_idle, AS_BYTE, 0},
  {"theme", &uiPrefs.light, AS_BYTE, 0},
  {"knob_led_color", &infoSettings.knob_led_color, AS_BYTE, 0},
  {"touch_sound", &infoSettings.sounds, AS_BIT, SOUND_TYPE_TOUCH},
  {"toast_sound", &infoSettings.sounds, AS_BIT, SOUND_TYPE_TOAST},
  {"alert_sound", &infoSettings.sounds, AS_BIT, SOUND_TYPE_ALERT},
  {"heater_sound", &infoSettings.sounds, AS_BIT, SOUND_TYPE_HEATER},
  {"ack_notification", &infoSettings.ack_notification, AS_TEXTS, 0},
  {"files_sort_by", &infoSettings.files_sort_by, AS_BYTE, 0},
  {"filename_extension", &infoSettings.filename_extension, AS_BYTE, 0},
  {"rotated_ui", &infoSettings.rotated_ui, AS_BYTE, 0},
  {"advanced_ok", &infoSettings.general_settings, AS_BIT, INDEX_ADVANCED_OK},
  {"tx_slots", &infoSettings.tx_slots, AS_BYTE, 0},
  {"tx_delay", &infoSettings.tx_delay, AS_BYTE, 0},
  {"tx_prefetch", &infoSettings.general_settings, AS_BIT, INDEX_TX_PREFETCH},
  {"file_comment_parsing", &infoSettings.general_settings, AS_BIT, INDEX_FILE_COMMENT_PARSING},
  {"terminal_ack", &infoSettings.terminal_ack, AS_BYTE, 0},
};

static int32_t screenGet(uint8_t k, const UI_ROW * r)
{
  uint8_t byte = *(uint8_t *) screen[k].at;

  switch (screen[k].as)
  {
    case AS_WORD:  return toShown(r, *(uint16_t *) screen[k].at * 10000);
    case AS_FLOAT: return (int32_t) (*(float *) screen[k].at * TEN[r->scale & 15] + 0.5f);
    case AS_BIT:   return GET_BIT(byte, screen[k].bit);
    case AS_LIGHT: return lcd_brightness[MIN(byte, LCD_BRIGHTNESS_COUNT - 1)];
    case AS_TEXTS: return byte != 0;
    default:       return byte;
  }
}

static void screenPut(uint8_t k, const UI_ROW * r, int32_t v)
{
  uint8_t * byte = screen[k].at;

  switch (screen[k].as)
  {
    case AS_WORD:  *(uint16_t *) screen[k].at = v * FACTOR[r->scale >> 4]; break;
    case AS_FLOAT: *(float *) screen[k].at = (float) v / TEN[r->scale & 15]; break;
    case AS_BIT:   SET_BIT_VALUE(*byte, screen[k].bit, v); break;
    case AS_LIGHT: *byte = v / 10 + 1; break;  // steps of BTT: 0, 5, 10, 20 ... 100
    case AS_TEXTS: *byte = v ? 2 : 0; break;   // 2: a notice over the header
    default:       *byte = v; break;
  }
}

static int8_t screenIndex(const UI_ROW * r)
{
  for (uint8_t k = 0; k < COUNT(screen); k++) if (!strcmp(r->code + 1, screen[k].name)) return k;
  return -1;
}

// all values that need no question
void uiScreenShow(void)
{
  for (uint8_t i = 0; i < UI_ROW_COUNT; i++)
  {
    if (uiRows[i].code[0] != '@') continue;

    int8_t k = screenIndex(&uiRows[i]);

    uiValue[i] = k < 0 ? 0 : screenGet(k, &uiRows[i]);  // below 0: only a row that says "fixed"
  }

  uiValue[uiRow("=M84")] = uiPrefs.motorSeconds;
  uiValue[uiRow("=SHIFT")] = 0;
}

static void screenSet(uint8_t row, int32_t v)
{
  int8_t k = screenIndex(&uiRows[row]);
  void * at = screen[k].at;

  screenPut(k, &uiRows[row], v);
  uiValue[row] = v;
  uiPrefsChanged();

  if (at == &infoSettings.lcd_brightness) LCD_SET_BRIGHTNESS(lcd_brightness[infoSettings.lcd_brightness]);
  else if (at == &uiPrefs.light) uiSetTheme(v);
  else if (at == &infoSettings.knob_led_color) Knob_LED_SetColor(knob_led_colors[v], infoSettings.neopixel_pixels);
  else if (at == &infoSettings.rotated_ui)
  {
    LCD_RefreshDirection(v);
    uiAdjustTouch();  // the old numbers belong to the other way round
  }

  uiDirtyAll();
}

//
// Marks: "M118 P1 ui <n>" behind a question. When the line "ui <n>" comes back, all answers are there. n goes up, so an old
// answer is never taken for a new one
//

static uint8_t lastMark = 0, waits[UI_MARKS];  // waits: number of the open mark, 0: none
static uint32_t lastSign = 0, lastBusy = 0;    // last sign of life, last "busy". Temperatures do not count, they come by themselves
static bool everBusy = false, lineIsOurs = false;
static bool wishSent = false;                  // our own wishes were sent since the printer has started, see wishTask()
static uint32_t wishSince;
static bool pushAnswer = false;                // a position came, for uiPush()

uint8_t uiFree(void) { return getCmdQueueFree(); }

bool uiMark(UI_MARKFOR who)
{
  if (!storeCmd("M118 P1 ui %u\n", lastMark % 255 + 1)) return false;

  lastMark = waits[who] = lastMark % 255 + 1;
  lastSign = now();
  return true;
}

bool uiMarkOpen(UI_MARKFOR who) { return waits[who] != 0; }
void uiMarkForget(UI_MARKFOR who) { waits[who] = 0; }

bool uiMarkWaits(UI_MARKFOR who)
{
  char line[20];

  sprintf(line, "M118 P1 ui %u\n", waits[who]);
  return waits[who] && isEnqueuedCmd(line);
}

uint32_t uiQuiet(void) { return now() - lastSign; }

// everything has been answered, but not the mark: it got lost on the wire
static bool markLost(UI_MARKFOR who) { return waits[who] && isIdleCmdQueue() && uiQuiet() > 2000; }

// then it is sent once more. If that does not help either, the printer keeps its answers for itself
static void markTask(void)
{
  static uint8_t again[UI_MARKS];

  for (uint8_t who = 0; who < UI_MARKS; who++)
    if (markLost(who) && waits[who] != again[who] && uiMark(who)) again[who] = lastMark;
}

//
// Sending. The pages use only this
//

// what a command changes in the printer, also when a page or a job sends it as text
void uiSentNote(const char * g)
{
  if (starts(g, "M421") || starts(g, "G29 J") || (starts(g, "G29 P") && !(g[5] == '5' && !strchr(g, 'C')))) uiMapChanged = uiUnsaved = true;
  else if (starts(g, "M290 P0") || starts(g, "M420 S")) return;  // wizards: only for a while, they put it back
  else if (starts(g, "M290") || starts(g, "M428") || starts(g, "M303") || starts(g, "M502")) uiUnsaved = true;
  else if (g[0] == 'M' && strchr(g, ' ') && !starts(g, "M211"))
    for (uint8_t i = 0; i < UI_ROW_COUNT; i++)
    {
      const char * c = uiRows[i].code;
      uint8_t n = strcspn(c, " ");

      if (starts(c, "=M569")) { c++; n--; }
      if (c[0] == 'M' && !strncmp(g, c, n) && g[n] == ' ') { uiUnsaved = true; break; }
    }
}

static void full(void) { uiNotice(I_INFO_28, C_SUN, "The printer is busy. Try again."); }

UI_RESULT uiSend(const char * gcode)
{
  bool end = gcode[0] && gcode[strlen(gcode) - 1] == '\n';

  if (uiHalted()) return UI_REFUSED;
  if (uiFree() == 0) { full(); return UI_FULL; }

  storeCmd(end ? "%s" : "%s\n", gcode);
  uiSentNote(gcode);
  return UI_SENT;
}

static uint8_t setRow = 0;
static int32_t setValue;
static uint32_t fanTime = 0;

UI_RESULT uiSet(uint8_t row, int32_t v)
{
  const UI_ROW * r = &uiRows[row];
  const char * c = r->code;
  char command[64], question[8] = "";

  if (row >= UI_ROW_COUNT || !uiAllowed(row, v) || ((r->flags & F_NOPRINT) && isPrinting())) return UI_REFUSED;
  if (c[0] == '@') { screenSet(row, v); return UI_SENT; }
  if (uiValue[row] == UI_UNKNOWN) return UI_REFUSED;  // this printer does not have it, or the page has not read it yet

  uiCommand(command, row, v);
  if (uiHalted() || !command[0]) return UI_REFUSED;

  if (!strcmp(c, "=FAN"))
  { // BTT's loop sends it, at most a few times in a second, also while + is held
    fanSetTargetSpeed(0, divide(v * 255, 100));
    fanTime = now();
    uiValue[row] = v;
    return UI_SENT;
  }

  // only the code of this value is asked, without values. These three answer in another form when they are asked alone
  if (starts(c, "M906") || starts(c, "=M569") || starts(c, "M420")) strcpy(question, "M503");
  else if (!strcmp(c, "=COLD")) strcpy(question, "M302");
  else if (c[0] == 'M' || c[1] == 'M') snprintf(question, sizeof(question), "%.*s", (int) strcspn(c + (c[0] == '='), " "), c + (c[0] == '='));
  if (!strcmp(c, "=M84")) question[0] = '\0';  // cannot be asked

  if (uiFree() < 3) { full(); return UI_FULL; }

  storeCmd("%s\n", command);
  if (c[0] == '=') { if (starts(c, "=M569")) uiUnsaved = true; else if (!strcmp(c, "=SHIFT")) uiMapChanged = uiUnsaved = true; }
  else if (!starts(c, "M211")) uiUnsaved = true;

  if (!strcmp(c, "=M84")) { uiPrefs.motorSeconds = v; uiPrefsChanged(); }
  if (!strcmp(c, "=M85")) { forgotten = v; forgottenHeld = false; }
  if (strcmp(c, "=SHIFT") != 0) uiValue[row] = v;  // until the answer comes, so that holding + goes on from here

  if (question[0])
  {
    setRow = row;
    setValue = v;
    storeCmd("%s\n", question);
    uiMark(UI_MARK_SET);
  }

  return UI_SENT;
}

static void setAnswered(void)
{
  const UI_ROW * r = &uiRows[setRow];
  char text[50];

  if (uiValue[setRow] == setValue || uiValue[setRow] == UI_UNKNOWN) return;

  strcpy(text, "The printer kept ");
  uiNumberText(text + strlen(text), sizeof(text) - strlen(text), uiValue[setRow], r->scale & 15, r->unit < 12 ? uiUnits[r->unit] : "");
  uiNotice(I_INFO_28, C_SUN, text);
}

//
// Reading a page
//

static uint8_t readPage, askedPage;
static UI_READ readState = UI_READ_NONE;
static bool readWaits = false, askedAll = false;  // waits: for a place in the queue, or for the end of the question before
static uint32_t allTime = 0, partTime = 0;        // last M503, last question for the single codes of a page
static uint8_t partPage = 0xFF;

static bool isFresh(uint32_t time) { return time && now() - time < FRESH_MS; }

static uint8_t questions(uint8_t page, char list[][8], uint8_t most)
{
  uint8_t n = 0;
  bool any = false;

  for (uint8_t i = 0; i < UI_ROW_COUNT; i++)
  {
    const char * c = uiRows[i].code;
    char q[8];

    if (uiRows[i].page != page || c[0] == '@' || !strcmp(c, "=FAN") || !strcmp(c, "=M84") || !strcmp(c, "=SHIFT")) continue;
    any = true;

    if (!strcmp(c, "=COLD")) strcpy(q, "M302");
    else snprintf(q, sizeof(q), "%.*s", (int) strcspn(c + (c[0] == '='), " "), c + (c[0] == '='));

    bool own = c[0] == '=' && !starts(c, "=M569");  // not in M503

    if (starts(c, "M211")) own = true;
    if (!own && !isPrinting()) strcpy(q, "M503");
    else if (!own && (starts(c, "M906") || starts(c, "=M569") || starts(c, "M420"))) continue;  // only in M503, and that is too long for now

    uint8_t k = 0;

    while (k < n && strcmp(list[k], q) != 0) k++;
    if (k == n && n < most) strcpy(list[n++], q);
  }

  return any ? n : 0;
}

static void readAsk(void)
{
  char list[8][8];
  uint8_t n = questions(readPage, list, COUNT(list));

  if (waits[UI_MARK_READ] || uiFree() < n + 1) return;  // uiPrinterTask() tries again

  readWaits = askedAll = false;
  askedPage = readPage;
  for (uint8_t i = 0; i < n; i++)
  {
    storeCmd("%s\n", list[i]);
    askedAll |= !strcmp(list[i], "M503");
  }
  uiMark(UI_MARK_READ);
}

void uiRead(uint8_t page)
{
  char list[8][8];

  uiScreenShow();
  readPage = page;
  if (markLost(UI_MARK_READ)) waits[UI_MARK_READ] = 0;

  if (questions(page, list, COUNT(list)) == 0 || (isPrinting() && (isFresh(allTime) || (partPage == page && isFresh(partTime)))))
  {
    readState = UI_READ_DONE;
    return;
  }

  readState = UI_READ_RUNS;
  lastSign = now();
  readWaits = !(waits[UI_MARK_READ] && askedPage == page);  // the question for this page is on its way: only wait
  if (readWaits) readAsk();
}

void uiReadEnd(void)
{
  readState = UI_READ_NONE;
  readWaits = false;
}

UI_READ uiReadState(void) { return readState; }

static void readAnswered(void)
{
  if (askedAll) allTime = now(); else { partTime = now(); partPage = askedPage; }
  if (!readWaits && readState != UI_READ_NONE) readState = UI_READ_DONE;
}

static void readTask(void)
{
  if (readState == UI_READ_NONE || readState == UI_READ_DONE) return;

  if (readWaits) readAsk();
  if (uiQuiet() >= QUIET_MS) readState = UI_READ_SILENT;
  else readState = (readWaits || (everBusy && now() - lastBusy < 3000)) ? UI_READ_WAITS : UI_READ_RUNS;
}

static bool (* listener)(const char *) = NULL;

void uiListen(bool (* line)(const char * text)) { listener = line; }

//
// Save and undo
//

static UI_SAVE saveState = UI_SAVE_IDLE;
static bool saveStored = false, saveFailed = false, undoing = false;

UI_SAVE uiSaveState(void) { return saveState; }

static void notSaved(void)
{
  saveState = UI_SAVE_BAD;
  uiTell(I_WARN_38, undoing ? "Not undone" : "Not saved", undoing ? "The printer could not read its values. Try again." : "The printer could not store the values. Try again.");
}

static bool maySave(uint8_t places)
{
  if (saveState == UI_SAVE_RUNS || uiJobRuns() || isPrinting() || uiHalted()) return false;
  if (uiFree() < places) { full(); return false; }

  saveStored = saveFailed = false;
  return true;
}

void uiSave(void)
{
  if (mapHalf)
  {
    saveState = UI_SAVE_BAD;
    uiTell(I_WARN_38, "Not saved", "The bed map is only half measured. Measure it again or load a stored one first.");
    return;
  }

  if (!maySave(3)) return;

  undoing = false;
  saveState = UI_SAVE_RUNS;
  if (uiMapChanged) storeCmd("G29 S%d\n", MAX(meshSlot, 0));  // it may have no place yet, and "G29 P0" makes Marlin forget the place
  storeCmd("M500\n");
  uiMark(UI_MARK_SAVE);
}

void uiUndo(void)
{
  if (!maySave(3)) return;

  undoing = true;
  saveState = UI_SAVE_RUNS;
  storeCmd("M501\n");
  if (uiMapChanged && meshSlot >= 0) storeCmd("G29 L%d\n", meshSlot);
  uiMark(UI_MARK_SAVE);
}

static void saveAnswered(void)
{
  if (saveFailed || (!undoing && !saveStored)) { notSaved(); return; }

  saveState = UI_SAVE_GOOD;
  uiUnsaved = uiMapChanged = false;
  uiNotice(I_CHECK_28, C_ICE, undoing ? "Undone" : "Saved");
}

//
// Bed map
//

static int16_t mesh[FRAME_MESH_N][FRAME_MESH_N];
static bool meshKnown = false;
static int8_t meshRow = -1;  // the next line of the table, the back of the bed comes first. -1: no table comes

void uiMeshRead(void)
{
  if (waits[UI_MARK_MESH] && !markLost(UI_MARK_MESH)) return;
  if (uiFree() < 2) { full(); return; }

  storeCmd("G29 T1\n");
  uiMark(UI_MARK_MESH);
}

#define POINTS (FRAME_MESH_N * FRAME_MESH_N)
static int16_t * point(uint8_t k) { return &mesh[k / FRAME_MESH_N][k % FRAME_MESH_N]; }

const int16_t (* uiMesh(void))[10] { return meshKnown ? (const int16_t (*)[10]) mesh : NULL; }
int8_t uiMeshSlot(void) { return meshSlot; }

static bool meshLine(const char * s)
{
  if (starts(s, "Bed Topography Report")) { meshRow = FRAME_MESH_N - 1; return true; }
  if (meshRow < 0 || !strchr(s, '\t')) return false;

  for (uint8_t i = 0; i < FRAME_MESH_N; i++)
  {
    char part[14] = " Z";
    int32_t v;
    uint8_t n = strcspn(s, "\t\r\n");

    while (*s == ' ') { s++; n--; }
    strncpy_no_pad(part + 2, s, MIN(n + 1, sizeof(part) - 2));
    mesh[i][meshRow] = number(part, 'Z', &v) ? divide(v, 10) : UI_NOPOINT;
    s += n;
    if (*s == '\t') s++;
  }

  if (--meshRow >= 0) return true;

  // only zeros: Marlin makes such a map after factory values and in a new printer. It is not a map
  bool zeros = true;

  for (uint8_t k = 0; k < POINTS; k++) if (*point(k) != 0) zeros = false;
  if (zeros) for (uint8_t k = 0; k < POINTS; k++) *point(k) = UI_NOPOINT;
  meshKnown = true;
  return true;
}

// 13 bytes hold 104 bits: 100 points, and the last bit says that there is a note at all
static uint8_t * workedNote(int8_t slot) { return uiPrefs.slotWorked[slot < 0 || slot >= (int8_t) COUNT(uiPrefs.slotWorked) ? 0 : slot]; }

void uiMeshNote(int8_t slot)
{
  uint8_t * note = workedNote(slot);

  memset(note, 0, sizeof(uiPrefs.slotWorked[0]));
  note[12] = 0x80;
  for (uint8_t k = 0; k < POINTS; k++) if (*point(k) == UI_NOPOINT) note[k / 8] |= 1 << k % 8;
  uiPrefsChanged();
}

bool uiMeshMeasured(uint8_t i, uint8_t j)
{
  const uint8_t * note = workedNote(meshSlot);
  uint8_t k = i * FRAME_MESH_N + j;

  // a map without a note: the sensor does not reach the last columns
  if (!(note[12] & 0x80))
  {
    int32_t place = uiValue[uiRow("M851 X")];

    return (FRAME_MESH_X0 + i * (FRAME_MESH_X1 - FRAME_MESH_X0) / (FRAME_MESH_N - 1)) * 10 <= FRAME_X_MAX * 10 + (place == UI_UNKNOWN ? FRAME_SENSOR_X * 10 : place);
  }

  return !(note[k / 8] >> k % 8 & 1);
}

//
// Parts of the print, M486
//

static char partNames[32][20];
static uint8_t partCount = 0;
static uint32_t partsOut = 0;
static int8_t partNow = -1;

uint8_t uiPartCount(void)               { return partCount; }
const char * uiPartName(uint8_t part)   { return part < partCount ? partNames[part] : ""; }
bool uiPartLeftOut(uint8_t part)        { return part < 32 && (partsOut >> part & 1); }
int8_t uiPartNow(void)                  { return partNow; }

void uiPartsForget(void)
{
  partCount = partsOut = 0;
  partNow = -1;
}

static void partLine(const char * s)  // "Part 2 Plant pot", our own answer in Marlin
{
  int32_t n = whole(s);

  while (*s && *s != ' ') s++;
  if (*s == ' ') s++;
  if (n < 0 || n >= (int32_t) COUNT(partNames)) return;

  while (partCount <= n) partNames[partCount++][0] = '\0';
  strncpy_no_pad(partNames[n], s, MIN(sizeof(partNames[0]), strcspn(s, "\r\n") + 1));
}

// every M486 that the screen sends, from the file or from PART
void uiPartSent(const char * gcode)
{
  const char * p = gcode + 4;

  while (*p == ' ') p++;

  int32_t n = whole(p + 1);

  if (*p == 'S') partNow = n < 32 ? n : -1;
  else if (*p == 'P' && n >= 0 && n < 32) partsOut |= 1UL << n;
  else if (*p == 'U' && n >= 0 && n < 32) partsOut &= ~(1UL << n);
  else if (*p == 'C' && partNow >= 0) partsOut |= 1UL << partNow;
  else if (*p == 'T') partsOut = 0;
}

//
// Every line of the printer, called at the top of parseAck(). It only looks, BTT gets the line too
//

static void restarted(void)
{
  for (uint8_t i = 0; i < UI_ROW_COUNT; i++) if (uiRows[i].code[0] != '@') uiValue[i] = UI_UNKNOWN;

  memset(waits, 0, sizeof(waits));
  uiUnsaved = uiMapChanged = mapHalf = mapCut = meshKnown = forgottenHeld = false;
  allTime = partTime = 0;
  forgotten = 0;
  meshSlot = meshRow = -1;
  saveState = UI_SAVE_IDLE;
  if (readState != UI_READ_NONE) readWaits = true;
  wishSent = false;
  wishSince = now();
  lineReset();
  uiScreenShow();
}

void uiPrinterStart(void) { restarted(); }

void uiPrintLost(const char * why)
{
  clearCmdQueue();
  setPrintAbort();  // sends nothing
  uiTell(I_WARN_38, "The print has ended", why);
}

// it does not know its position any more, and the file would go on without homing
void uiPrinterAgain(void)
{
  if (isPrintingFromTFT()) uiPrintLost("The printer has started again. The nozzle may stand on the object.");
}

static void answered(uint8_t mark)
{
  for (uint8_t who = 0; mark && who < UI_MARKS; who++)
  {
    if (waits[who] != mark) continue;

    waits[who] = 0;
    if (who == UI_MARK_READ) readAnswered();
    if (who == UI_MARK_SET) setAnswered();
    if (who == UI_MARK_SAVE) saveAnswered();
  }
}

bool uiLineIsOurs(void) { return lineIsOurs; }

void uiPrinterLine(const char * line)
{
  bool error = starts(line, "Error:");

  lineIsOurs = false;
  uiDialogLine(line);

  if (strstr(line, "T:") && strchr(line, '@'))  // a temperature. While the printer waits for heat it comes with "W:"
  {
    if (strstr(line, " W:")) lastSign = now();
    return;
  }
  if (starts(line, "X:")) { pushAnswer = true; return; }
  if (starts(line, "//")) return;

  lastSign = now();
  if (starts(line, "ok")) return;

  if (strstr(line, "busy:"))
  {
    lastBusy = lastSign;
    everBusy = true;
    return;
  }

  if (starts(line, "ui "))
  {
    lineIsOurs = true;
    answered(whole(line + 3));
    return;
  }

  if (!strncmp(line, "start\n", 6) || !strcmp(line, "start") || (strstr(line, "Reset") && (strstr(line, "External") || strstr(line, "Software") || strstr(line, "Watchdog") || strstr(line, "Brown out"))))
  {
    uiHaltEnd();
    uiJobOver(UI_END_HALTED);
    uiWizardEnd(UI_END_HALTED);
    uiPrinterAgain();
    restarted();
    return;
  }

  // answers to a question of ours need no message on the screen. A fault always gets one, except when a job counts it itself
  if (!error)
    for (uint8_t who = 0; who < UI_MARKS; who++) lineIsOurs |= waits[who] != 0;

  if (listener)
  {
    lineIsOurs |= !error;
    if (!listener(line)) listener = NULL;
  }

  if (uiJobLine(line)) lineIsOurs = true;
  uiCopyLine(line);

  const char * s = starts(line, "echo:") ? line + 5 : line;

  if (starts(s, "Settings Stored"))                     { saveStored = true; uiUnsaved = uiMapChanged = false; }
  else if (strstr(s, "Error writing to EEPROM") || (undoing && strstr(s, "EEPROM") && (error || strstr(s, "mismatch")))) saveFailed = true;
  else if (starts(s, "Active Mesh Slot "))              { int32_t n = whole(s + 17); if (n >= 0 || !uiMapChanged) meshSlot = n; }  // deleted, but not saved: Save needs the old place
  else if (starts(s, "Default storage slot "))          meshSlot = whole(s + 21);
  else if (starts(s, "Mesh saved in slot "))            { meshSlot = whole(s + 19); uiMapChanged = false; if (!mapCut) mapHalf = false; }
  else if (starts(s, "Mesh loaded from slot "))         { meshSlot = whole(s + 22); uiMapChanged = mapHalf = mapCut = false; }
  else if (starts(s, "Mesh invalidated"))               { mapHalf = true; mapCut = false; }
  else if (starts(s, "Mesh only partially"))            mapHalf = mapCut = true;
  else if (starts(s, "Mesh zeroed"))                    mapHalf = mapCut = false;
  else if (starts(s, "Hardcoded Default"))              { meshSlot = -1; meshKnown = false; }
  else if (starts(s, "PID Autotune finished"))          uiUnsaved = true;
  else if (starts(s, "Part "))                          { lineIsOurs = true; partLine(s + 5); }
  else if (!meshLine(s) && uiTakeLine(s))               lineIsOurs = !error;
}

void uiMapWhole(void) { mapHalf = mapCut = false; }  // ui_jobs.c: G29 P1 has ended by itself

//
// Heat
//

// R41: no other function sends a target
bool uiTarget(uint8_t heater, int16_t degrees)
{
  if (heater != NOZZLE0 && heater != BED) return false;
  if (degrees < 0 || degrees > (heater == BED ? FRAME_MAX_BED : FRAME_MAX_NOZZLE)) return false;

  heatSetTargetTemp(heater, degrees, FROM_GUI);
  return true;
}

// N1: only a fresh report counts, and nothing may begin to heat
bool uiSafeToTouch(void)
{
  return printGuardTempIsFresh() && heatGetCurrentTemp(NOZZLE0) < 50 && heatGetCurrentTemp(BED) < 40 &&
         heatGetTargetTemp(NOZZLE0) == 0 && heatGetTargetTemp(BED) == 0;
}

#define RISE_MS     60000  // so long without 3 degrees more: something is wrong
#define RISE        3
#define TAKEN_MS    8000   // time for the command to get to the printer and for the first report with the new target

static struct { int16_t goal, from, before; uint32_t since; } warm[2];  // nozzle and bed. goal -1: not asked. before: its target before uiWarm()
static UI_WARM warmState = UI_WARM_OFF;
static uint32_t warmStart;

static uint8_t warmHeater(uint8_t i) { return i ? BED : NOZZLE0; }

void uiWarm(int16_t nozzle, int16_t bed)
{
  int16_t goals[2] = {nozzle, bed};
  bool again = (warmState != UI_WARM_OFF);  // a second call, "Try again" or another heat: what was before stays

  for (uint8_t i = 0; i < 2; i++)
  {
    uint8_t h = warmHeater(i);

    if (!again) warm[i].before = heatGetTargetTemp(h);
    warm[i].goal = (goals[i] >= 0 && uiTarget(h, goals[i])) ? goals[i] : -1;
    warm[i].from = heatGetCurrentTemp(h);
    warm[i].since = now();
  }

  warmStart = now();
  warmState = (warm[0].goal == nozzle && warm[1].goal == bed) ? UI_WARM_WAITS : UI_WARM_FAILED;  // failed: above 240 or 115
}

UI_WARM uiWarmState(void) { return warmState; }

void uiWarmEnd(bool off)
{
  // N12: nothing goes to the printer while somebody else prints
  if (off && warmState != UI_WARM_OFF && !uiHalted() && (!isPrinting() || isPaused()))
    for (uint8_t i = 0; i < 2; i++)
      if (warm[i].goal > 0 && warm[i].before == 0) uiTarget(warmHeater(i), 0);

  warmState = UI_WARM_OFF;
}

static void warmTask(void)
{
  bool ready = printGuardTempIsFresh();

  if (warmState != UI_WARM_WAITS && warmState != UI_WARM_READY) return;

  for (uint8_t i = 0; i < 2; i++)
  {
    int16_t is = heatGetCurrentTemp(warmHeater(i)), goal = warm[i].goal;

    if (goal < 0) continue;

    // somebody else, or Marlin after 10 minutes without filament, has changed it
    if (now() - warmStart > TAKEN_MS && heatGetTargetTemp(warmHeater(i)) != goal) { warmState = UI_WARM_STOPPED; return; }
    if (is >= goal - (i ? 2 : 3)) continue;

    ready = false;
    if (is >= warm[i].from + RISE || warmState == UI_WARM_READY) { warm[i].from = is; warm[i].since = now(); }
    else if (now() - warm[i].since >= RISE_MS) { warmState = UI_WARM_FAILED; return; }
  }

  warmState = ready ? UI_WARM_READY : UI_WARM_WAITS;
}

#define LOG_COUNT 112

static int16_t heatLog[2][LOG_COUNT];
static uint8_t logNext = 0;

int16_t uiHeatLog(uint8_t heater, uint8_t ago)
{
  if (ago >= LOG_COUNT) return -1;
  return heatLog[heater == BED][(logNext + 2 * LOG_COUNT - 1 - ago) % LOG_COUNT] - 1;  // stored + 1, so that 0 is "none"
}

static void logTask(void)
{
  static uint32_t last = 0;

  if (now() - last < 2000) return;

  last = now();
  for (uint8_t i = 0; i < 2; i++) heatLog[i][logNext] = printGuardTempIsFresh() ? heatGetCurrentTemp(warmHeater(i)) + 1 : 0;
  logNext = (logNext + 1) % LOG_COUNT;
}

// what the paused print wants. Marlin switches the heat off after 10 minutes, so it is remembered at the beginning of the pause
static int16_t pausedNozzle = -1, pausedBed = -1;

bool uiPausedTargets(int16_t * nozzle, int16_t * bed)
{
  if (!isPaused() || pausedNozzle < 0) return false;

  *nozzle = pausedNozzle;
  *bed = pausedBed;
  if (isPrintingFromTFT()) printGuardPausedTargets(nozzle, bed);
  return true;
}

static void pauseTask(void)
{
  if (!isPaused()) pausedNozzle = pausedBed = -1;
  else if (pausedNozzle < 0) { pausedNozzle = heatGetTargetTemp(NOZZLE0); pausedBed = heatGetTargetTemp(BED); }
}

//
// Moves and filament
//

bool uiHomed(void) { return coordinateIsKnown(); }

// N3: one block, so G91 never stays alone
bool uiMove(char axis, int32_t hundredths, uint16_t feed)
{
  uint32_t a = ABS(hundredths);

  if (axis < 'X' || axis > 'Z' || a == 0 || a > FRAME_Z_MAX * 100 || feed == 0) return false;
  if (uiHalted() || isPrinting() || uiJobRuns() || uiFree() < 3) return false;

  storeCmd("G91\n");
  storeCmd("G1 %c%s%lu.%02lu F%u\n", axis, hundredths < 0 ? "-" : "", (unsigned long) (a / 100), (unsigned long) (a % 100), feed);
  storeCmd("G90\n");
  return true;
}

static float pushOld;       // E of the paused print
static bool pushing = false;
static bool pushAsked;      // the printer has not told its E yet

bool uiPushBegin(void)
{
  if (uiHalted() || (isPrinting() && !isPaused())) return false;

  // for a print from the stick we know the exact value ourselves, all others are asked
  pushAsked = !isPrintingFromTFT();
  if (pushAsked && !storeCmd("M114\n")) return false;
  if (!pushAsked) pushOld = coordinateGetAxisTarget(E_AXIS);
  pushAnswer = false;
  return pushing = true;
}

bool uiPush(int8_t mm, uint16_t feed)
{
  int32_t cold = uiValue[uiRow("=COLD")], coldest = MAX(180, infoSettings.min_ext_temp);

  if (!pushing || mm == 0 || ABS(mm) > 10 || feed == 0 || uiHalted() || (isPrinting() && !isPaused())) return false;
  if (!printGuardTempIsFresh() || heatGetCurrentTemp(NOZZLE0) < MAX(coldest, cold)) return false;  // R43
  if (uiFree() < 3) return false;

  if (pushAsked)
  {
    if (!pushAnswer) return false;  // the page tries again
    pushOld = coordinateGetAxisActual(E_AXIS);
    pushAsked = false;
  }

  int32_t old = pushOld * 1000 + (pushOld < 0 ? -0.5f : 0.5f);

  // N5: right with M82 and with M83, and E is put back after every part
  storeCmd("G92 E0\n");
  storeCmd("G1 E%d F%u\n", mm, feed);
  storeCmd("G92 E%s%ld.%03ld\n", old < 0 ? "-" : "", (long) (ABS(old) / 1000), (long) (ABS(old) % 1000));
  return true;
}

void uiPushEnd(void) { pushing = false; }

// N13: what the Pi is told as "busy". Never during a print of OctoPrint, the Pi would take OctoPrint off its own print
bool uiPrinterInUse(void)
{
  if (isPrintingFromTFT()) return true;

  return !isPrinting() && (uiJobRuns() || uiWizardOpen());
}

// N11: M410 while the head homes or taps is a halt
bool uiCommandMayBreak(const char * running)
{
  return running[0] == 'G' && (running[1] == '0' || running[1] == '1') && (running[2] == ' ' || running[2] == '\0');
}

//
// A print of OctoPrint begins, called inside of parseAck(). N12: nothing of the screen goes to the printer any more
//

static uint8_t firstMode;  // 'G' 90 or 91, whichever comes first in the queue

static bool keep(const char * gcode)
{
  if (!firstMode && (starts(gcode, "G90") || starts(gcode, "G91"))) firstMode = gcode[2];

  static const char * const questions[] = {"M105", "M114", "M115", "M154", "M155", "M27", "M220\n", "M221\n"};  // BTT waits for these to be sent

  for (uint8_t i = 0; i < COUNT(questions); i++) if (starts(gcode, questions[i])) return true;

  return false;
}

static void edgesOn(void)
{
  uint8_t row = uiRow("M211 S");

  if (uiValue[row] == 0 && storeCmd("M211 S1\n")) uiValue[row] = 1;
}

void uiForeignStart(void)
{
  // the first line of a block for a move is gone already: the last one must follow, or the print would begin with relative moves
  uiJobOver(UI_END_FOREIGN);
  uiWizardEnd(UI_END_FOREIGN);

  firstMode = 0;
  keepCmds(keep);
  if (firstMode == '0') storeCmd("G90\n");

  memset(waits, 0, sizeof(waits));
  if (saveState == UI_SAVE_RUNS) saveState = UI_SAVE_IDLE;
  if (readState != UI_READ_NONE) readWaits = true;
  pushing = false;
  uiWarmEnd(false);
  uiPartsForget();
  edgesOn();
}

//
// Our own wishes: only when it is known that nothing prints, N14
//

static bool nothingPrints(uint32_t sinceConnect)
{
  if (isPrinting() || infoHost.status != HOST_STATUS_IDLE || uiPrinterInUse() || printGuardPrinterWorks() || vibrationIsBusy()) return false;

  switch (piLive.state)
  {
    case PI_READY:
    case PI_NOPRINTER:
    case PI_HELD:     return true;
    case PI_PRINTING:
    case PI_PAUSED:
    case PI_ENDING:   return false;
    default:          return now() - sinceConnect >= 20000 && printGuardTempIsFresh() && heatGetTargetTemp(NOZZLE0) == 0 && heatGetTargetTemp(BED) == 0;
  }
}

static void wishTask(void)
{
  static bool was = false;

  if (infoHost.connected != was)
  {
    was = infoHost.connected;
    wishSince = now();
    wishSent = false;
  }

  if (wishSent || !was || uiHalted() || uiFree() < 2 || !nothingPrints(wishSince)) return;

  wishSent = true;
  storeCmd("M84 S%u\n", uiPrefs.motorSeconds);
  if (infoSettings.auto_load_leveling) storeCmd("M420 S1\n");
}

// A print of OctoPrint that began before the screen did (its reset button, a short drop of its supply), or whose "print_start" got
// lost. As long as the screen does not know it, every page opens in the middle of the print, and a job there would tell the Pi
// "busy", which takes OctoPrint off its own print
// The other way round: OctoPrint has ended its print, but its message got lost, or it came before the screen was awake. Only with
// cold targets: if OctoPrint has died in the middle, "Is it still printing?" comes and switches the heaters off
#define LATE_MS 20000  // LIVE can be some seconds old: the print has just ended or begun then

static void lateTask(void)
{
  static bool awake = false;  // it has seen how things are at least once
  static bool nearly;         // it was nearly ready the last time
  static uint32_t since;
  bool known = isPrinting(), ready = (piLive.state == PI_READY), paused = (piLive.state == PI_PAUSED), runs = paused || piLive.state == PI_PRINTING;

  if (known || ready) awake = true;
  if (runs) nearly = piLive.percent >= 95;
  if (known ? !ready || !isPrintingFromRemoteHost() || printGuardStops() || printGuardPrinterWorks() || heatGetTargetTemp(NOZZLE0) || heatGetTargetTemp(BED) : !runs || uiHalted() || !printGuardTempIsFresh()) { since = now(); return; }
  if (awake && now() - since < LATE_MS) return;

  if (known)
  { // sends nothing
    if (nearly) endPrint(); else setPrintAbort();
    return;
  }

  startPrintingFromRemoteHost(NULL);
  if (paused) setPrintPause(HOST_STATUS_PAUSING, PAUSE_EXTERNAL);
}

// N16. M85 stops the printer after a time without a command, so not while somebody works at it or a print waits
static void guardTask(void)
{
  bool works = uiJobRuns() || uiWizardOpen() || isPrintingFromTFT() || isPaused();

  if (uiHalted() || !infoHost.connected) return;
  if (!maintainerIsOpen()) edgesOn();

  if (works && forgotten && !forgottenHeld)      { if (storeCmd("M85 S0\n")) forgottenHeld = true; }
  else if (forgottenHeld && !works && !isPrinting()) { if (storeCmd("M85 S%ld\n", (long) forgotten * 60)) forgottenHeld = false; }
}

//
// In the main loop
//

void uiPrinterTask(void)
{
  static uint32_t last = 0;

  readTask();
  markTask();
  uiJobTask();
  uiCopyTask();

  if (now() - last < 100) return;

  last = now();
  if (now() - fanTime > 1500) uiValue[uiRow("=FAN")] = divide(fanGetCurrentSpeed(0) * 100, 255);  // what was sent last, also by the file
  if (saveState == UI_SAVE_RUNS && uiQuiet() >= QUIET_MS) { waits[UI_MARK_SAVE] = 0; notSaved(); }
  warmTask();
  logTask();
  pauseTask();
  lateTask();
  wishTask();
  guardTask();
}
