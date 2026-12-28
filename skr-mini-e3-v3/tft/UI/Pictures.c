// Pictures of the models: from the Pi, or out of a G-code file on the stick. Both end as 15 colours in the flash chip (ui_store.h).
// One picture at a time, a small piece in each round of the main loop. PI.md section 7, DESIGN.md 8.6
#include "Pictures.h"
#include "includes.h"
#include "PiLink.h"
#include "ui_store.h"

enum { STEP_IDLE, STEP_FIND, STEP_LOOK, STEP_ERASE, STEP_MAKE, STEP_GET };  // the stick needs the first four, the Pi ERASE and GET

#define FIND_BYTES  0x10000   // the slicer writes the picture at the beginning of the file
#define ROUND_MS    10
#define PART        60        // bytes in one line of the Pi
#define SHADES      11        // of the model itself, and
#define EDGES       4         // for its soft edge
#define WIDE        176       // of the large picture

typedef struct
{
  FIL file;
  uint8_t buf[512];
  char text[23];               // the beginning of a line of the file
  uint8_t len;
  uint32_t start;              // here the picture begins in the file

  // Base64 and QOI
  uint32_t bits;
  uint8_t digits, in[14], have, need, now[4], seen[64][4];

  uint8_t w, h, x, y;          // the picture in the file, and the pixel that comes next
  uint8_t x0, x1, y0, y1;      // the part with something in it, x1 and y1 are the last ones
  uint8_t dw, dh;              // its size on the screen
  uint8_t low, range;          // darkest shade, and how many there are (of 64)
  uint16_t color[SHADES + EDGES];
  union
  {
    uint32_t shade[64][4];                                          // first pass: red, green, blue, number of pixels
    struct { uint16_t line[WIDE][2]; uint32_t sum[WIDE][2]; } row;  // second pass: brightness and how much of it is covered
  };
} READER;

static struct { uint32_t id; uint16_t got, left; uint8_t step, slot, sector, have, need, wait; bool asked, broken; char size; } job;  // asked: PiLink.c knows of it
static READER * reader = NULL;                                                                // only while a file is read
static uint8_t head[4 + 15 * 3];                                                              // of a picture from the Pi
static struct { uint32_t id, time; uint8_t slot; char size; } known[4];                       // where the pictures of this page are
static uint32_t none[4];                                                                      // files without a picture
static uint8_t knownNext, noneNext;

//
// What is there already
//

PIC_STATE picState(uint32_t id, char size, uint8_t * slot)
{ // the pages ask in every round, and to look through the chip takes a millisecond
  __typeof__(known[0]) * k = known;

  while (k < known + COUNT(known) && (k->id != id || k->size != size)) k++;

  if (k == known + COUNT(known))
  {
    k = &known[knownNext++ % COUNT(known)];
    k->id = id;
    k->size = size;
    k->slot = UI_PIC_COUNT;
    k->time = OS_GetTimeMs() - 1000;
  }

  if (k->slot == UI_PIC_COUNT && OS_GetTimeMs() - k->time > 500)
  {
    k->time = OS_GetTimeMs();
    k->slot = uiPicFind(id, size);
  }

  *slot = k->slot;
  if (k->slot < UI_PIC_COUNT) return PIC_READY;
  if (job.step != STEP_IDLE && job.id == id && job.size == size) return PIC_LOADING;
  for (uint8_t i = 0; i < COUNT(none); i++) if (none[i] == id) return PIC_NONE;

  return PIC_WAITS;
}

static uint8_t freeSlot(void)
{ // an empty one, else the picture that was made first. Never one that is on the page now
  UI_PICHEAD h;
  uint32_t low = 0xFFFFFFFF;
  uint8_t best = 0;

  for (uint8_t i = 0; i < UI_PIC_COUNT; i++)
  {
    bool used = false;

    uiFlashRead(UI_PIC_ADDR + i * UI_PIC_SIZE, &h, 16);
    if (h.magic != UI_PIC_MAGIC) return i;
    for (uint8_t n = 0; n < COUNT(known); n++) used |= (known[n].slot == i);
    if (!used && h.age < low) { low = h.age; best = i; }
  }

  return best;
}

static void stop(void)
{
  if (reader)
  {
    f_close(&reader->file);
    free(reader);
    reader = NULL;
  }
  if (job.step != STEP_IDLE && job.asked) piWantPicture(0, 'S');
  job.step = STEP_IDLE;
}

static void ends(bool good)
{
  job.asked = false;
  stop();
  if (!good) none[noneNext++ % COUNT(none)] = job.id;
  for (uint8_t i = 0; i < COUNT(known); i++) if (known[i].id == job.id) known[i].time -= 1000;  // look again at once
}

static bool wanted(uint32_t id, char size)  // true: begin with it
{
  uint8_t slot;

  if (id == 0 || picState(id, size, &slot) != PIC_WAITS) return false;

  stop();
  memset(&job, 0, sizeof(job));
  job.id = id;
  job.size = size;
  return true;
}

static void erase(void)
{
  job.step = STEP_ERASE;
  job.slot = freeSlot();
  job.sector = 0;
}

void picWantPi(uint32_t id, char size) { if (wanted(id, size)) erase(); }

void picWantStick(const char * path, uint32_t fileKey, char size)
{
  if (!wanted(fileKey, size)) return;

  reader = malloc(sizeof(READER));
  if (reader) memset(reader, 0, sizeof(READER));
  if (!reader || f_open(&reader->file, path, FA_OPEN_EXISTING | FA_READ) != FR_OK)
  {
    free(reader);
    reader = NULL;
    ends(false);
  }
  else job.step = STEP_FIND;
}

void picWantNothing(void)
{
  stop();
  memset(none, 0, sizeof(none));  // the next time it may be there
}

static void mostSize(uint8_t * w, uint8_t * h)
{
  *w = (job.size == 'L') ? WIDE : 112;
  *h = (job.size == 'L') ? 150 : 96;
}

//
// From the stick: QOI in Base64, read twice. First the border and the shades, then the pixels
//

static uint8_t bright(const uint8_t * p) { return (p[0] + 2 * p[1] + p[2]) / 4; }

static uint8_t shadeOf(uint8_t light) { return NOBEYOND(0, (light / 4 - reader->low) * SHADES / reader->range, SHADES - 1); }

static uint16_t to16(const uint8_t * c) { return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3; }

static bool lookEnd(void)  // after the first pass: colours and size. false: nothing in it
{
  READER * r = reader;
  uint8_t c[SHADES][3], all[3], high = 63, w, h;
  uint32_t sum[4], total[4] = {0};
  uint16_t dw = r->x1 - r->x0 + 1, dh = r->y1 - r->y0 + 1;

  while (r->low < 63 && !r->shade[r->low][3]) r->low++;
  while (high > r->low && !r->shade[high][3]) high--;
  if (!r->shade[high][3]) return false;
  r->range = high - r->low + 1;

  // each shade is the mean of its pixels. Some are empty, they only come where two others are mixed: like the one before
  for (uint8_t s = 0; s < SHADES; s++)
  {
    memset(sum, 0, sizeof(sum));
    for (uint8_t b = r->low; b <= high; b++)
      if (shadeOf(b * 4) == s)
        for (uint8_t i = 0; i < 4; i++) { sum[i] += r->shade[b][i]; total[i] += r->shade[b][i]; }
    for (uint8_t i = 0; i < 3; i++) c[s][i] = sum[3] ? sum[i] / sum[3] : c[s - 1][i];  // the first one is never empty
  }

  for (uint8_t i = 0; i < 3; i++) all[i] = total[i] / total[3];
  for (uint8_t s = 0; s < SHADES + EDGES; s++) r->color[s] = to16(s < SHADES ? c[s] : all);

  // as large as fits, never larger than it is
  mostSize(&w, &h);
  if (dw > w) { dh = (dh * w + dw / 2) / dw; dw = w; }
  if (dh > h) { dw = (dw * h + dh / 2) / dh; dh = h; }
  r->dw = MAX(dw, 1);
  r->dh = MAX(dh, 1);

  return true;
}

static void again(void)  // to the beginning of the picture
{
  READER * r = reader;

  f_lseek(&r->file, r->start);
  r->digits = r->have = r->x = r->y = 0;
  r->need = sizeof(r->in);
  r->w = 0;
  memset(r->seen, 0, sizeof(r->seen));
  memset(r->now, 0, 3);
  r->now[3] = 255;
}

static bool rowOut(void)  // a row for the screen is complete
{
  READER * r = reader;
  uint32_t area = (r->x1 - r->x0 + 1) * (r->y1 - r->y0 + 1);
  bool good = true;

  for (uint8_t d = 0; d < r->dw; d++)
  {
    uint32_t light = r->row.sum[d][0], solid = r->row.sum[d][1], a = solid / area;

    good &= uiPicRun(a < 20 ? 0 : a > 235 ? 1 + shadeOf(MIN(light * 255 / solid, 255)) : 1 + SHADES + MIN((a - 20) / 54, EDGES - 1), 1);
  }

  memset(r->row.sum, 0, sizeof(r->row.sum));
  return good;
}

static void addRow(uint16_t part)
{
  for (uint8_t d = 0; d < reader->dw; d++)
    for (uint8_t i = 0; i < 2; i++) reader->row.sum[d][i] += (uint32_t) reader->row.line[d][i] * part;
}

// Every pixel of the file is shared out to the pixels of the screen that it covers, at most 2 in each direction
static bool pixel(void)
{
  READER * r = reader;
  bool good = true, inside = r->x >= r->x0 && r->x <= r->x1 && r->y >= r->y0 && r->y <= r->y1;

  if (job.step == STEP_LOOK)
  {
    if (r->now[3] > 24)
    {
      r->x0 = MIN(r->x0, r->x); r->x1 = MAX(r->x1, r->x);
      r->y0 = MIN(r->y0, r->y); r->y1 = r->y;
    }
    if (r->now[3] > 200)
    {
      uint32_t * s = r->shade[bright(r->now) / 4];

      for (uint8_t i = 0; i < 3; i++) s[i] += r->now[i];
      s[3]++;
    }
  }
  else if (inside)
  {
    uint8_t w = r->x1 - r->x0 + 1, h = r->y1 - r->y0 + 1;
    uint16_t a = (r->x - r->x0) * r->dw, d = a / w, part = MIN(w - a % w, r->dw), v[2] = {bright(r->now), r->now[3]};

    for (uint8_t i = 0; i < 2; i++)
    {
      r->row.line[d][i] += v[i] * part;
      if (part < r->dw) r->row.line[d + 1][i] += v[i] * (r->dw - part);
    }

    if (r->x == r->x1)
    {
      uint16_t b = (r->y - r->y0) * r->dh % h;

      part = MIN(h - b, r->dh);
      addRow(part);
      if (b + r->dh >= h) { good = rowOut(); addRow(r->dh - part); }
      memset(r->row.line, 0, sizeof(r->row.line));
    }
  }

  if (++r->x == r->w) { r->x = 0; r->y++; }
  return good;
}

static bool qoiByte(uint8_t b)  // false: this is no picture
{
  READER * r = reader;
  uint8_t * p = r->now, run = 1;

  r->in[r->have++] = b;
  if (r->need) r->need--;
  else r->need = b == 255 ? 4 : b == 254 ? 3 : b >> 6 == 2 ? 1 : 0;
  if (r->need) return true;
  r->have = 0;

  if (!r->w)
  { // the head: "qoif", width, height
    static const uint8_t begins[] = {'q', 'o', 'i', 'f', 0, 0, 0};

    r->w = r->in[7];
    r->h = r->in[11];
    return !memcmp(r->in, begins, 7) && !r->in[8] && !r->in[9] && !r->in[10] && r->w >= 96 && r->h >= 96 && r->h < 255;
  }

  b = r->in[0];
  if (b >= 254) memcpy(p, r->in + 1, b == 255 ? 4 : 3);
  else if (b >> 6 == 0) memcpy(p, r->seen[b], 4);
  else if (b >> 6 == 3) run = (b & 63) + 1;
  else
  { // a little different from the one before
    int8_t g = (b & 63) - 40;

    if (b >> 6 == 1) { p[0] += (b >> 4 & 3) - 2; p[1] += (b >> 2 & 3) - 2; p[2] += (b & 3) - 2; }
    else { p[0] += g + (r->in[1] >> 4); p[1] += g + 8; p[2] += g + (r->in[1] & 15); }
  }

  memcpy(r->seen[(p[0] * 3 + p[1] * 5 + p[2] * 7 + p[3] * 11) & 63], p, 4);
  for (; run && r->y < r->h; run--) if (!pixel()) return false;

  return true;
}

static int8_t digit(char c)  // -1: between the lines, -2: not Base64
{
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return strchr("; \r\n", c) && c ? -1 : -2;
}

static bool find(char c)  // the next letter of the file. true: the picture begins behind it
{
  static const char mark[] = "; thumbnail_QOI begin ";
  READER * r = reader;

  if (c != '\n')
  {
    if (r->len < sizeof(r->text)) r->text[r->len++] = c;
    return false;
  }

  bool found = r->len >= sizeof(mark) - 1 && !memcmp(r->text, mark, sizeof(mark) - 1);

  r->len = 0;
  return found;
}

static void readPiece(void)
{
  READER * r = reader;
  UINT n;
  uint32_t from = f_tell(&r->file);

  if (f_read(&r->file, r->buf, sizeof(r->buf), &n) != FR_OK || n == 0 || (job.step == STEP_FIND && from >= FIND_BYTES)) { ends(false); return; }

  for (UINT i = 0; i < n; i++)
  {
    if (job.step == STEP_FIND)
    {
      if (!find(r->buf[i])) continue;

      r->start = from + i + 1;
      r->x0 = r->y0 = 255;
      again();
      job.step = STEP_LOOK;
      return;
    }

    int8_t d = digit(r->buf[i]);

    if (d == -1) continue;
    if (d < 0) { ends(false); return; }

    r->bits = r->bits << 6 | d;
    if (++r->digits < 4) continue;
    r->digits = 0;

    for (int8_t s = 16; s >= 0; s -= 8)
    {
      if (!qoiByte(r->bits >> s)) { ends(false); return; }
      if (!r->w || r->y < r->h) continue;

      // that was the last pixel
      if (job.step == STEP_MAKE) ends(uiPicEnd());
      else if (lookEnd()) erase();
      else ends(false);
      return;
    }
  }
}

//
// From the Pi. PiLink.c asks, and gives us what comes
//

static void put(uint8_t color, uint16_t count)
{
  if (count > job.left || !uiPicRun(color, count)) job.broken = true;
  job.left -= MIN(count, job.left);
}

static void unpack(uint8_t b)
{
  if (job.have < job.need)
  {
    head[job.have++] = b;
    if (job.have == 4) job.need = 4 + 3 * MIN(b, 15);
    if (job.have < job.need) return;

    uint16_t color[15];
    uint8_t alpha[15], w, h, n = head[3];

    for (uint8_t i = 0; i < n && i < 15; i++)
    {
      color[i] = head[4 + 3 * i] << 8 | head[5 + 3 * i];
      alpha[i] = head[6 + 3 * i];
    }
    mostSize(&w, &h);
    job.left = head[1] * head[2];
    if (head[1] > w || head[2] > h || !uiPicBegin(job.slot, job.id, job.size, head[1], head[2], color, alpha, n)) job.broken = true;
    return;
  }

  if (head[0] == 2)
  { // two pixels in each byte
    put(b >> 4, 1);
    if (job.left) put(b & 15, 1);
  }
  else if (job.wait) { put(job.wait >> 4, 16 + b); job.wait = 0; }
  else if ((b & 15) == 15) job.wait = b;  // a long run, its length follows
  else put(b >> 4, (b & 15) + 1);
}

bool picBegin(uint32_t id, char size, uint16_t w, uint16_t h, uint32_t bytes, uint32_t crc)
{ // PiLink.c checks the sum. After a wrong one this comes again, and the place in the flash has to be empty again
  if (!job.asked || job.step == STEP_IDLE || id != job.id || size != job.size || bytes > UI_PIC_SIZE) return false;
  if (job.got) erase();
  return true;
}

bool picData(uint32_t id, uint16_t part, const uint8_t * data, uint8_t count)
{
  if (job.step != STEP_GET || id != job.id || part * PART > job.got) return false;
  if (part * PART < job.got) return true;  // it came twice

  job.got += count;
  while (count-- && !job.broken) unpack(*data++);
  return true;
}

void picEnd(uint32_t id, bool good)
{
  if (job.asked && job.step != STEP_IDLE && id == job.id) ends(good && !job.broken && uiPicEnd());
}

//
// The main loop
//

static void eraseNext(void)
{
  uint32_t b[64], a = UI_PIC_ADDR + job.slot * UI_PIC_SIZE + job.sector * 0x1000;
  bool blank = true;

  if (job.sector < (job.size == 'L' ? 4 : 2))
  { // often it is blank already: the last file had no picture
    for (uint8_t i = 0; i < 16 && blank; i++)
    {
      uiFlashRead(a + i * sizeof(b), b, sizeof(b));
      for (uint8_t k = 0; k < COUNT(b); k++) blank &= (b[k] == 0xFFFFFFFF);
    }
    if (!blank) uiPicErase(job.slot, job.sector);
    job.sector++;
    return;
  }

  if (reader)
  {
    static const uint8_t edge[EDGES] = {47, 101, 155, 209};
    uint8_t alpha[SHADES + EDGES];

    memset(alpha, 255, SHADES);
    memcpy(alpha + SHADES, edge, EDGES);
    memset(&reader->row, 0, sizeof(reader->row));
    again();
    job.step = STEP_MAKE;
    if (!uiPicBegin(job.slot, job.id, job.size, reader->dw, reader->dh, reader->color, alpha, sizeof(alpha))) ends(false);
    return;
  }

  job.got = job.have = job.wait = job.broken = 0;
  job.need = 4;
  job.step = STEP_GET;
  if (!job.asked) piWantPicture(job.id, job.size);
  job.asked = true;
}

void picTask(void)
{
  uint32_t t = OS_GetTimeMs();

  if (job.step == STEP_ERASE) eraseNext();
  else if (reader)
    for (uint8_t i = 0, step = job.step; i < 8 && job.step == step && OS_GetTimeMs() - t < ROUND_MS; i++) readPiece();
}

//
// Names
//

static const char * tail(const char * path)
{
  const char * a = strrchr(path, '/'), * b = strrchr(path, ':');

  return a ? a + 1 : b ? b + 1 : path;
}

uint32_t picStickKey(const char * path)
{
  FILINFO f;
  uint32_t sum = 2166136261u, more[2];

  if (f_stat(path, &f) != FR_OK) return 0;

  more[0] = f.fsize;
  more[1] = (uint32_t) f.fdate << 16 | f.ftime;
  for (const char * p = tail(path); *p; p++) sum = (sum ^ (uint8_t) *p) * 16777619u;
  for (uint8_t i = 0; i < sizeof(more); i++) sum = (sum ^ ((uint8_t *) more)[i]) * 16777619u;

  return sum ? sum : 1;
}

static const char * back(const char * from, const char * to, char c)  // the last c before "to". NULL: none, or it is the first letter
{
  while (to > from && *to != c) to--;
  return to > from ? to : NULL;
}

static bool only(const char * a, const char * end, const char * letters) { return strspn(a, letters) >= (size_t) (end - a) && end > a; }

static uint16_t minutesOf(const char * p)  // "1d2h5m". Seconds do not count
{
  uint32_t all = 0, n = 0;

  for (; *p != '.' && *p; p++)
  {
    if (*p <= '9') { n = n * 10 + *p - '0'; continue; }
    all += n * (*p == 'd' ? 1440 : *p == 'h' ? 60 : *p == 'm');
    n = 0;
  }

  return MIN(all, 9999);
}

// OrcaSlicer writes <model>_<material>_<time>.gcode. The same rules as in the Pi, PI.md section 6
void picParts(const char * path, char * out, uint8_t size, char * filament, uint16_t * minutes)
{
  const char * name = tail(path), * end = name + strlen(name);

  end = back(name, end, '.') ? back(name, end, '.') : end;

  const char * time = back(name, end, '_'), * material = time ? back(name, time - 1, '_') : NULL;

  // only if both fit, else they belong to the name
  if (material && time[1] >= '0' && time[1] <= '9' && only(time + 1, end, "0123456789dhms") &&
      time - material <= 7 && only(material + 1, time, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"))
  {
    end = material;
    if (filament) snprintf(filament, 7, "%.*s", (int) (time - material - 1), material + 1);
    if (minutes) *minutes = minutesOf(time + 1);
  }

  uint8_t n = MIN(end - name, size - 1);

  while (n < end - name && n > 0 && (name[n] & 0xC0) == 0x80) n--;  // not in the middle of a letter
  for (uint8_t i = 0; i < n; i++) out[i] = name[i] == '_' ? ' ' : name[i];
  out[n] = '\0';
  if (!n) strncpy_no_pad(out, "Print", size);
}

void picName(const char * path, char * out, uint8_t size) { picParts(path, out, size, NULL, NULL); }
