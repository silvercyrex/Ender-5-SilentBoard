// What a person types or sets: editor of one value, number pad, keyboard. See design/parts/4.md
#include "ui_kit.h"
#include "includes.h"
#include "WiFiLink.h"
#include "ui_pages.h"
#include "ui_printer.h"

//
// Editor of one value
//

typedef struct { const char * title, * help, * unit; char usual[64]; uint8_t dec; int32_t min, max, step, normal, value; bool zeroToo; int16_t row; } NUMBER;

static NUMBER * num;
static uint8_t repeats;  // how long plus or minus is held
static bool good;        // "Use it"

enum { K_BACK = 1, K_MINUS, K_PLUS, K_TYPE, K_NORMAL, K_CANCEL, K_USE };

// "20" instead of "20.0"
static void shortNumber(char * out, uint8_t size, int32_t v, uint8_t dec)
{
  for (; dec && v % 10 == 0; dec--) v /= 10;
  uiNumberShow(out, size, v, dec, "");
}

static void rangeText(char * out, uint8_t size, int32_t min, int32_t max, bool zeroToo, uint8_t dec)
{
  char a[16], b[16];

  shortNumber(a, sizeof(a), min, dec);
  shortNumber(b, sizeof(b), max, dec);
  snprintf(out, size, "%s%s to %s", zeroToo && min > 0 ? "0 or " : "", a, b);
}

static bool inside(int32_t v, int32_t min, int32_t max, bool zeroToo) { return (v >= min && v <= max) || (zeroToo && v == 0); }

static void editPaint(void)
{
  char t[48];

  uiHead(K_BACK, num->title, true);
  uiText(16, 76, 448, UI_LEFT, F_BODY, C_DIM, num->help);

  uiButton(K_MINUS, 16, 86, 120, 64, UI_PANEL | UI_REPEAT, I_MINUS_32, F_BIG_B, NULL);
  uiBox(144, 86, 192, 64, 12, C_SHADOW, C_SHADOW);
  uiNumberShow(t, sizeof(t), num->value, num->dec, strcmp(num->unit, "\xC2\xB0") ? "" : num->unit);
  uiText(144, num->unit[0] && num->unit[0] != '\xC2' ? 119 : 130, 192, UI_CENTER | UI_TABULAR, F_H2, C_TEXT, t);
  if (num->unit[0] != '\xC2') uiText(144, 144, 192, UI_CENTER, F_SMALL, C_DIM, num->unit);
  uiButton(K_PLUS, 344, 86, 120, 64, UI_PANEL | UI_REPEAT, I_PLUS_32, F_BIG_B, NULL);

  rangeText(t, sizeof(t), num->min, num->max, num->zeroToo, num->dec);
  uiText(16, 171, 200, UI_LEFT, F_SMALL, C_DIM, t);
  uiText(180, 171, 284, UI_RIGHT, F_SMALL, C_DIM, num->usual);

  char normal[24];

  uiButton(K_TYPE, 16, 180, 219, 50, UI_PANEL, I_NONE, F_BODY_B, "Type it");
  shortNumber(normal, sizeof(normal), num->normal, num->dec);
  snprintf(t, sizeof(t), "Normal: %s", normal);
  uiButton(K_NORMAL, 245, 180, 219, 50, UI_PANEL | (num->value == num->normal ? UI_OFF : 0), I_NONE, F_BODY_B, t);

  uiButton(K_CANCEL, 16, 240, 180, 64, UI_PANEL, I_NONE, F_BIG_B, "Cancel");
  uiButton(K_USE, 212, 240, 252, 64, UI_SUN, I_NONE, F_BIG_B, "Use it");
}

static int32_t stepped(int32_t v, int32_t by)
{
  if (num->row >= 0) return uiStepped(num->row, v, by / num->step);  // it counts in steps

  int32_t to = v + by;

  if (num->zeroToo && num->min > 0)
  { // from 0 to the lowest value and back, nothing between them
    if (by > 0 && v == 0) return num->min;
    if (by < 0 && to < num->min) return v > num->min ? num->min : 0;
  }
  return NOBEYOND(num->min, to, num->max);
}

static void editTap(uint8_t id, UI_EVENT event)
{
  int32_t before = num->value;

  if (event == UI_TAP) repeats = 0;
  else if (repeats < 100) repeats++;

  switch (id)
  {
    case K_MINUS:
    case K_PLUS:
    {
      int32_t by = num->step * (repeats > 12 ? 10 : 1);  // held for 2 s: it goes faster

      num->value = stepped(num->value, id == K_PLUS ? by : -by);
      break;
    }
    case K_TYPE:   uiPad(num->title, num->unit, num->dec, num->min, num->max, num->zeroToo, &num->value); break;
    case K_NORMAL: num->value = num->normal; break;
    case K_USE:    good = true; CLOSE_MENU(); return;
    default:       CLOSE_MENU(); return;
  }

  if (num->value == before) return;
  uiDirty(144, 86, 192, 64);
  uiDirtyId(K_NORMAL);
}

static bool edit(NUMBER * n, int32_t * value)
{
  static const UI_PAGE p = {editPaint, editTap, NULL};
  NUMBER * before = num;

  num = n;
  good = false;
  repeats = 0;

  bool done = uiOver(&p) && good;

  good = false;  // not for an editor below this one
  num = before;
  if (done) *value = n->value;
  return done;
}

bool uiEditNumber(uint8_t row, const char * help, int32_t * value)
{
  const UI_ROW * r = &uiRows[row];
  NUMBER n = {r->name, help, uiUnit(row), "", r->scale & 15, r->min, r->max, r->step, r->def, *value, r->flags & F_ZERO, row};

  uiUsual(row, n.usual, sizeof(n.usual));
  return edit(&n, value);
}

bool uiNumber(const char * title, const char * help, const char * unit, uint8_t dec, int32_t min, int32_t max, int32_t step, int32_t normal, int32_t * value)
{
  NUMBER n = {title, help, unit, "", dec, min, max, step, normal, *value, false, -1};

  return edit(&n, value);
}

//
// Number pad
//

typedef struct { const char * title, * unit; char text[10]; uint8_t dec; int32_t min, max, old; bool zeroToo, minus; } PAD;

static PAD * pad;
enum { PAD_BACK = 1, PAD_CANCEL, PAD_USE, PAD_MINUS, PAD_KEY = 10 };

// true: a number that is allowed
static bool padValue(int32_t * v)
{
  int32_t n = 0;
  uint8_t after = 0;
  bool point = false, digit = false;

  for (const char * p = pad->text; *p; p++)
  {
    if (*p == '.') { point = true; continue; }
    n = n * 10 + *p - '0';
    digit = true;
    if (point) after++;
  }
  for (; after < pad->dec; after++)
  {
    if (n > INT32_MAX / 10) return false;  // 8 digits and 2 more do not fit. It must not come out as a small number
    n *= 10;
  }

  *v = pad->minus ? -n : n;
  return digit && inside(*v, pad->min, pad->max, pad->zeroToo);
}

static void padPaint(void)
{
  char t[48];
  int32_t v;
  bool ok = padValue(&v), typed = pad->text[0] || pad->minus;
  int16_t unitW = uiTextWidth(F_SMALL, pad->unit);

  uiHead(PAD_BACK, pad->title, true);

  // what is typed, before that the old value in pale
  uiBox(16, 56, 218, 56, 12, C_SHADOW, typed && !ok && pad->text[0] ? C_HOT : C_EDGE);
  if (typed) snprintf(t, sizeof(t), "%s%s", pad->minus ? "\xE2\x88\x92" : "", pad->text);
  else uiNumberShow(t, sizeof(t), pad->old, pad->dec, "");
  uiText(30, 96, 190 - unitW - 8, UI_LEFT, F_H2, typed ? C_TEXT : C_EDGE, t);
  if (typed) uiFill(32 + uiTextWidth(F_H2, t), 69, 3, 30, C_SUNEDGE);
  uiText(16, 92, 204, UI_RIGHT, F_SMALL, C_DIM, pad->unit);

  rangeText(t, sizeof(t), pad->min, pad->max, pad->zeroToo, pad->dec);
  uiText(18, 140, 216, UI_LEFT, F_BODY, typed && !ok && pad->text[0] ? C_HOT : C_DIM, t);

  if (pad->min < 0) uiButton(PAD_MINUS, 16, 168, 218, 56, pad->minus ? UI_PICK : UI_PANEL, I_NONE, F_BIG_B, "Minus");
  uiButton(PAD_CANCEL, 16, 240, 104, 64, UI_PANEL, I_NONE, F_BIG_B, "Cancel");
  uiButton(PAD_USE, 130, 240, 104, 64, UI_SUN | (ok ? 0 : UI_OFF), I_NONE, F_BIG_B, "Use it");

  static const char keys[] = "123456789.0<";

  for (uint8_t i = 0; i < 12; i++)
  {
    int16_t x = 250 + 74 * (i % 3), y = 56 + 64 * (i / 3);
    char one[2] = {keys[i], '\0'};

    if (keys[i] == '.' && pad->dec == 0) continue;
    if (keys[i] == '<') uiButton(PAD_KEY + i, x, y, 66, 56, UI_PANEL2 | UI_REPEAT | (typed ? 0 : UI_OFF), I_ERASE_28, F_VALUE, NULL);
    else uiButton(PAD_KEY + i, x, y, 66, 56, UI_PANEL, I_NONE, F_VALUE, one);
  }
}

static void padTap(uint8_t id, UI_EVENT event)
{
  uint8_t len = strlen(pad->text);
  char * point = strchr(pad->text, '.');

  switch (id)
  {
    case PAD_BACK:
    case PAD_CANCEL: CLOSE_MENU(); return;
    case PAD_USE:    good = true; CLOSE_MENU(); return;
    case PAD_MINUS:  pad->minus = !pad->minus; break;
    case PAD_KEY + 11:
      if (len) pad->text[len - 1] = '\0'; else pad->minus = false;
      break;
    case PAD_KEY + 9:
      if (!point && len < 7) strcat(pad->text, len ? "." : "0.");
      break;
    default:
    {
      char c = (id == PAD_KEY + 10) ? '0' : '1' + id - PAD_KEY;

      if (len >= 8 || (point && strlen(point) > pad->dec)) return;
      if (len == 1 && pad->text[0] == '0') len = 0;  // no 007
      pad->text[len] = c;
      pad->text[len + 1] = '\0';
    }
  }

  uiDirty(16, 56, 218, 248);
  uiDirtyId(PAD_KEY + 11);
}

bool uiPad(const char * title, const char * unit, uint8_t dec, int32_t min, int32_t max, bool zeroToo, int32_t * value)
{
  static const UI_PAGE p = {padPaint, padTap, NULL};
  PAD mine = {title, unit, "", dec, min, max, *value, zeroToo, max <= 0 && min < 0}, * before = pad;
  int32_t v = 0;

  pad = &mine;
  good = false;

  bool done = uiOver(&p) && good && padValue(&v);

  good = false;  // it was about the pad, not about the editor below
  pad = before;
  if (done) *value = v;
  return done;
}

//
// Keyboard. Together the four layers have every character from 0x21 to 0x7E, "." and "-" stand below on every one
//

typedef struct { const char * row[3]; } KEYLAYER;

static const KEYLAYER layers[4] = {
  {{"qwertyuiop", "asdfghjkl", "zxcvbnm"}},
  {{"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}},
  {{"1234567890", "@#&_/:;,!?", "+=*()'\""}},
  {{"$%^~`|\\", "<>[]{}", ""}},
};

enum { TYPE_BACK = 1, TYPE_SHOW, TYPE_LAYER, TYPE_LETTERS, TYPE_ERASE, TYPE_OK };  // the others have the code of their character, from ' ' on

#define TEXT_MAX 100

static struct { const char * title, * ok; char text[TEXT_MAX]; uint8_t size, layer; bool secret, hidden; } keys;

const char * uiKeyRow(uint8_t layer, uint8_t row) { return layers[layer].row[row]; }  // for the test

static void fieldPaint(void)
{
  int16_t w = keys.secret ? 362 : 468;
  char t[TEXT_MAX + 4];
  const char * from = keys.text;

  uiBox(6, 48, w, 48, 8, C_SHADOW, C_TEXT);

  if (keys.hidden)
  {
    uint8_t n = strlen(keys.text);

    // dots, drawn here: 3 bytes each would not fit into the text
    for (uint8_t i = 0, show = MIN(n, 24); i < show; i++) uiDisc(26 + i * 13, 72, 4, C_TEXT);
    uiFill(22 + MIN(n, 24) * 13, 60, 3, 25, C_SUNEDGE);
    return;
  }

  // the end is what the person types now
  while (*from && uiTextWidth(F_BIG_B, from) > w - 34) from++;
  snprintf(t, sizeof(t), "%s", from);
  uiText(22, 81, w - 30, UI_LEFT, F_BIG_B, C_TEXT, t);

  int16_t x = 23 + uiTextWidth(F_BIG_B, t);
  uint8_t len = strlen(keys.text);

  if (len && keys.text[len - 1] == ' ') x += 2;
  uiFill(x, 60, 3, 25, C_SUNEDGE);
  wifiLinkErase(t, sizeof(t));
}

// width in units of 1/20 key, so that the rows end at the same place
static void keysPaint(void)
{
  const KEYLAYER * k = &layers[keys.layer];

  uiTouch(TYPE_BACK, 0, 0, 72, 48);
  if (uiPressed(TYPE_BACK)) uiBox(4, 2, 52, 42, 12, C_PANEL2, C_PANEL2);
  uiIcon(14, 8, I_BACK_32, C_TEXT);
  uiText(60, 34, 402, UI_LEFT, F_TITLE, C_TEXT, keys.title);

  fieldPaint();
  if (keys.secret)
  { // the eye stays where it is when the word changes
    uiButton(TYPE_SHOW, 372, 48, 102, 48, UI_PLAIN, I_NONE, F_BODY_B, NULL);
    uiIcon(380, 58, I_EYE_28, C_TEXT);
    uiText(416, 80, 56, UI_LEFT, F_BODY_B, C_TEXT, keys.hidden ? "Show" : "Hide");
  }

  for (uint8_t r = 0; r < 3; r++)
  {
    uint8_t n = strlen(k->row[r]);
    int16_t y = 101 + 54 * r, x = (r == 2) ? 77 : (LCD_WIDTH - (n * 47 - 3)) / 2;

    for (uint8_t i = 0; i < n; i++)
    {
      char one[2] = {k->row[r][i], '\0'};

      // the first row ends at 474, 44 wide, the others stand in the middle
      uiButton(k->row[r][i], x + i * 47, y, 44, 51, UI_PANEL | UI_KEY, I_NONE, F_TITLE, one);
    }
  }

  // left of the third row: capital letters, or the other signs
  uiButton(TYPE_LAYER, 6, 209, 68, 51, (keys.layer == 1 ? UI_PICK : UI_PANEL2) | UI_KEY, keys.layer < 2 ? I_SHIFT_28 : I_NONE, F_BODY_B, keys.layer < 2 ? NULL : keys.layer == 2 ? "$%<" : "@#&");
  uiButton(TYPE_ERASE, 406, 209, 68, 51, UI_PANEL2 | UI_KEY | UI_REPEAT | (keys.text[0] ? 0 : UI_OFF), I_ERASE_28, F_BODY_B, NULL);

  uiButton(TYPE_LETTERS, 6, 263, 68, 51, UI_PANEL2 | UI_KEY, I_NONE, F_BODY_B, keys.layer < 2 ? "123" : "abc");
  uiButton('.', 77, 263, 44, 51, UI_PANEL | UI_KEY, I_NONE, F_TITLE, ".");
  uiButton(' ', 124, 263, 184, 51, UI_PANEL | UI_KEY, I_NONE, F_BODY_B, "space");
  uiButton('-', 311, 263, 44, 51, UI_PANEL | UI_KEY, I_NONE, F_TITLE, "-");
  uiButton(TYPE_OK, 358, 263, 116, 51, UI_SUN | UI_KEY | (keys.secret && !keys.text[0] ? UI_OFF : 0), I_NONE, F_BIG_B, keys.ok);
}

static void keysTap(uint8_t id, UI_EVENT event)
{
  uint8_t len = strlen(keys.text);

  switch (id)
  {
    case TYPE_BACK:    CLOSE_MENU(); return;
    case TYPE_OK:      good = true; CLOSE_MENU(); return;
    case TYPE_SHOW:    keys.hidden = !keys.hidden; uiDirty(6, 48, 468, 48); return;
    case TYPE_LAYER:   keys.layer ^= 1; uiDirty(0, 98, LCD_WIDTH, 222); return;
    case TYPE_LETTERS: keys.layer = keys.layer < 2 ? 2 : 0; uiDirty(0, 98, LCD_WIDTH, 222); return;

    case TYPE_ERASE:
      if (len) do len--; while (len && ((uint8_t) keys.text[len] & 0xC0) == 0x80);  // a whole letter, also of a name from outside
      keys.text[len] = '\0';
      break;

    default:
      if (id < ' ' || len + 1 >= keys.size) return;
      keys.text[len] = id;
      keys.text[len + 1] = '\0';
  }

  uiDirty(6, 48, 468, 48);
  uiDirtyId(TYPE_ERASE);
  uiDirtyId(TYPE_OK);
}

bool uiTypeText(const char * title, const char * ok, char * text, uint8_t size, bool secret)
{
  static const UI_PAGE p = {keysPaint, keysTap, NULL};
  static bool open = false;

  if (open) return false;  // only one: it holds the only copy of a password

  open = true;
  keys.title = title; keys.ok = ok; keys.size = MIN(size, TEXT_MAX); keys.layer = 0;
  keys.secret = keys.hidden = secret;
  strncpy_no_pad(keys.text, text, keys.size);
  good = false;

  bool done = uiOver(&p) && good;

  if (done) strcpy(text, keys.text);
  else if (secret) wifiLinkErase(text, size);
  wifiLinkErase(text + strlen(text), size - strlen(text));  // and nothing old behind the end
  wifiLinkErase(keys.text, sizeof(keys.text));  // R39: also when a print starts while it is open
  good = open = false;
  return done;
}
