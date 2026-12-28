// The files, the pictures and the running print of the simulated Pi: docs/PROTOCOL.md, "Files and the running print".
// Off at the start: then it is a Pi with an old program that does not know these words
#include "includes.h"
#include "sim.h"
#undef printf

SIM_DISK disk = {.clock = 14 * 60 + 5, .weekday = 3, .wifi = true, .rev = 0x7F3A, .minutes = -1};

static struct { uint32_t id; char size; int bytes; unsigned sum; uint8_t data[14000]; } made;

static unsigned crc16(const uint8_t * d, int n)
{
  unsigned c = 0xFFFF;
  while (n--) { c ^= *d++ << 8; for (int k = 0; k < 8; k++) c = (c & 0x8000 ? c << 1 ^ 0x1021 : c << 1) & 0xFFFF; }
  return c;
}

static SIM_FILE * fileOf(uint32_t id) { for (int i = 0; i < disk.count; i++) if (disk.file[i].id == id) return &disk.file[i]; return NULL; }

static const char * stateNow(void)
{
  if (disk.state) return disk.state;
  if (!octoAlive) return "OFF";
  if (!octoOnline) return "NOPRINTER";
  return octoPrinting ? octoPaused ? "PAUSED" : "PRINTING" : "READY";
}

static void fileLine(uint32_t ms, int pos, const SIM_FILE * f)
{
  char s[128]; int n = sprintf(s, "FILE %d %08X %d %s ", pos, (unsigned) f->id, f->minutes, f->material[0] ? f->material : "-");
  for (const char * p = f->name; *p; p++) n += sprintf(s + n, "%02X", (uint8_t) *p);
  piLater(ms, s);
}

static bool makePicture(const SIM_FILE * f, char size)
{ // assets/models/<picture>-S.pic
  char path[80]; if (made.id == f->id && made.size == size) return true;
  sprintf(path, "files/%s-%c.pic", f->picture, size);
  FILE * h = fopen(path, "rb"); if (!h) { printf("FAIL no picture %s\n", path); exit(1); }
  made.bytes = fread(made.data, 1, sizeof made.data, h); fclose(h);
  made.id = f->id; made.size = size; made.sum = crc16(made.data, made.bytes);
  return true;
}

void simDiskLine(const char * l)
{
  char s[128], size; unsigned id, first, count, n; SIM_FILE * f;

  if (!disk.on) return;
  if (!strcmp(l, "LIVE"))
  {
    char clock[8] = "-", rev[8] = "-", job[12] = "-", left[8] = "-";
    if (disk.clock >= 0) { int m = disk.clock + OS_GetTimeMs() / 60000; sprintf(clock, "%d%02d%02d", (disk.weekday - 1 + m / 1440) % 7 + 1, m / 60 % 24, m % 60); }
    if (disk.rev >= 0) sprintf(rev, "%04X", disk.rev);
    if (disk.job) sprintf(job, "%08X", (unsigned) disk.job);
    if (disk.minutes >= 0) sprintf(left, "%d", disk.minutes);
    disk.lives++;
    sprintf(s, "LIVE %s %d %s %s %s %d %s", clock, disk.wifi, stateNow(), rev, job, disk.percent, left); piLater(20, s);
  }
  else if (sscanf(l, "LIST %u %u", &first, &count) == 2)
  {
    int sent = 0; disk.lists++;
    for (; disk.rev >= 0 && sent < (int) count && (int) first + sent < disk.count; sent++) fileLine(30 + 20 * sent, sent, &disk.file[first + sent]);
    if (disk.rev >= 0) sprintf(s, "LIST %u %d %d %04X", first, sent, disk.count, disk.rev); else sprintf(s, "LIST %u 0 - -", first);
    piLater(30 + 20 * sent, s);
  }
  else if (sscanf(l, "FILE %8X", &id) == 1)
  {
    if ((f = fileOf(id))) fileLine(30, 0, f); else { sprintf(s, "FILE 0 %08X 0 - -", id); piLater(30, s); }
  }
  else if (sscanf(l, "PIC %8X %c", &id, &size) == 2)
  {
    f = fileOf(id); disk.pics++;
    if (!f) sprintf(s, "PIC %08X %c GONE 0 0", id, size);
    else if (!f->picture) sprintf(s, "PIC %08X %c NONE 0 0", id, size);
    else if (disk.picWaits > 0) { disk.picWaits--; sprintf(s, "PIC %08X %c WAIT 0 0", id, size); }
    else { makePicture(f, size); sprintf(s, "PIC %08X %c READY %d %04X", id, size, made.bytes, made.sum ^ (disk.badSums > 0 ? 1 : 0)); if (disk.badSums > 0) disk.badSums--; }
    piLater(50, s);
  }
  else if (sscanf(l, "GET %8X %c %u", &id, &size, &n) == 3)
  {
    f = fileOf(id); disk.gets++;
    if (!f || !f->picture) { sprintf(s, "PIC %08X %c GONE 0 0", id, size); piLater(5, s); return; }
    makePicture(f, size);
    if (n % 60) { printf("FAIL %s\n", l); exit(1); }
    for (int k = 0; k < 4 && (int) n < made.bytes; k++, n += 60)
    {
      static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
      int left = made.bytes - n, all = left < 60 ? left : 60, at = sprintf(s, "PIX %u ", n);
      for (int i = 0; i < all; i += 3)
      {
        const uint8_t * d = made.data + n + i; unsigned v = d[0] << 16 | (i + 1 < all ? d[1] << 8 : 0) | (i + 2 < all ? d[2] : 0);
        s[at++] = abc[v >> 18]; s[at++] = abc[v >> 12 & 63]; s[at++] = i + 1 < all ? abc[v >> 6 & 63] : '='; s[at++] = i + 2 < all ? abc[v & 63] : '=';
      }
      s[at] = 0;
      if (disk.lostParts > 0 && rand() % 3 == 0) disk.lostParts--; else piLater(5 + 9 * k, s);
    }
  }
  else if (sscanf(l, "START %8X %u", &id, &n) == 2)
  {
    static unsigned lastId, lastNumber = 99999; static char last[16];
    if (id != lastId || n != lastNumber)
    {
      lastId = id; lastNumber = n; disk.starts++;
      strcpy(last, disk.startWord ? disk.startWord : !fileOf(id) ? "GONE" : !strcmp(stateNow(), "READY") ? "OK" : "BUSY");
      if (!strcmp(last, "OK")) { static const char * const lines[] = {"M140 S60", "M104 S210", "G28", "M190 S60", "M109 S210", "G1 Z0.2 F600"}; disk.job = id; octoStart(lines, 6); }
    }
    if (disk.lostAnswers > 0) { disk.lostAnswers--; return; }
    sprintf(s, "START %08X %u %s", id, n, last); piLater(800, s);
  }
  else if (sscanf(l, "DELETE %8X", &id) == 1)
  {
    f = fileOf(id); disk.deletes++;
    sprintf(s, "DELETE %08X %s", id, disk.deleteWord ? disk.deleteWord : f ? "OK" : "GONE");
    if (f && !disk.deleteWord) { memmove(f, f + 1, (disk.file + --disk.count - f) * sizeof *f); disk.rev = (disk.rev + 1) & 0xFFFF; }
    if (disk.lostAnswers > 0) { disk.lostAnswers--; return; }
    piLater(200, s);
  }
  else if (!strncmp(l, "CURVE ", 6))
  {
    sprintf(s, "CURVE %c %s", l[6], disk.curve[l[6] - 'X'] ? disk.curve[l[6] - 'X'] : "-"); piLater(60, s);
  }
  else if (strcmp(l, "BUSY") && strcmp(l, "FREE")) { printf("FAIL word of the screen that is not in the protocol: %s\n", l); exit(1); }
}
