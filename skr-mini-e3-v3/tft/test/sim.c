#include "includes.h"
#include "sim.h"
#undef printf

// the firmware and the test run in turns, as two "fibers"
__declspec(dllimport) void * __stdcall ConvertThreadToFiber(void *);
__declspec(dllimport) void * __stdcall CreateFiber(uint32_t, void (__stdcall *)(void *), void *);
__declspec(dllimport) void __stdcall SwitchToFiber(void *);
__declspec(dllimport) void * __stdcall SetUnhandledExceptionFilter(void *);
__declspec(dllimport) int __stdcall SymInitialize(void *, const char *, int);
__declspec(dllimport) int __stdcall SymFromAddr(void *, uint64_t, uint64_t *, void *);

static void printName(uint32_t address)
{
  static struct { uint32_t size, type; uint64_t r[2]; uint32_t index, len; uint64_t base; uint32_t flags; uint64_t value, addr; uint32_t reg, scope, tag, nameLen, maxLen; char name[200]; } sym;
  uint64_t offset = 0;

  sym.size = 88;
  sym.maxLen = 199;
  if (SymFromAddr((void *) -1, address, &offset, &sym)) printf("  %s + %u\n", sym.name, (unsigned) offset);
}

static long __stdcall onCrash(uint32_t ** info)  // {record, context}
{
  uint32_t * ebp = (uint32_t *) info[1][45];

  printf("FAIL crash, code %08X, at:\n", info[0][0]);
  SymInitialize((void *) -1, NULL, 1);
  printName(info[0][3]);
  for (int i = 0; i < 12 && ebp && (uint32_t) ebp > 0x10000; i++, ebp = (uint32_t *) ebp[0]) printName(ebp[1]);
  exit(1);
}

bool simInTest = false;
OS_COUNTER os_counter = {0, 0};
static void * testFiber, * fwFiber;
static uint32_t runUntil = 0;
static uint16_t frame[LCD_HEIGHT][LCD_WIDTH];
static int winX0, winY0, winX1, winY1, winX, winY;
static uint8_t flash[0x1000000];
static int touchX = 0, touchY = 0;
static bool touching = false;

void marlinTick(void);
void piTick(void);
void TS_CheckPress(void);

//
// Display and flash memory
//

void LCD_SetWindow(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey)
{
  winX = winX0 = sx; winY = winY0 = sy; winX1 = ex; winY1 = ey;
}

void simLcdData(uint16_t color)
{
  if (winX >= 0 && winX < LCD_WIDTH && winY >= 0 && winY < LCD_HEIGHT) frame[winY][winX] = color;
  if (++winX > winX1) { winX = winX0; if (++winY > winY1) winY = winY0; }
}

void lcd_frame_display(uint16_t sx, uint16_t sy, uint16_t w, uint16_t h, uint32_t addr)
{
  LCD_SetWindow(sx, sy, sx + w - 1, sy + h - 1);
  for (uint32_t i = 0; i < (uint32_t) w * h; i++, addr += 2) simLcdData(flash[addr] << 8 | flash[addr + 1]);
}

bool simSavePicture(const char * name)
{
  char path[200];
  sprintf(path, "out/%s.ppm", name);
  FILE * f = fopen(path, "wb");
  if (!f) return false;
  fprintf(f, "P6 %d %d 255\n", LCD_WIDTH, LCD_HEIGHT);
  for (int y = 0; y < LCD_HEIGHT; y++)
    for (int x = 0; x < LCD_WIDTH; x++)
    {
      uint16_t c = frame[y][x];
      fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f);
    }
  fclose(f);
  return true;
}

uint16_t simPixel(int x, int y) { return frame[y][x]; }

static uint32_t spiAddr; static int spiPos;
uint8_t W25Qxx_SPI_Read_Write_Byte(uint8_t d)
{
  int p = spiPos++;
  if (p == 0) { spiAddr = 0; return 0; }
  if (p < 4) { spiAddr = spiAddr << 8 | d; return 0; }
  return flash[spiAddr++ & 0xFFFFFF];
}
void W25Qxx_SPI_CS_Set(uint8_t level) { spiPos = 0; }
void W25Qxx_Init(void) {}
void W25Qxx_WritePage(uint8_t * b, uint32_t a, uint16_t n) { memcpy(flash + a, b, n); }
void W25Qxx_WriteBuffer(uint8_t * b, uint32_t a, uint16_t n) { memcpy(flash + a, b, n); }
void W25Qxx_ReadBuffer(uint8_t * b, uint32_t a, uint16_t n) { memcpy(b, flash + a, n); }
void W25Qxx_EraseSector(uint32_t a) { memset(flash + a, 0xFF, 4096); }
void W25Qxx_EraseBlock(uint32_t a) {}
void W25Qxx_EraseBulk(void) {}
uint32_t W25Qxx_ReadID(void) { return 0; }
uint32_t W25Qxx_ReadCapacity(void) { return sizeof(flash); }
void HAL_FlashRead(uint8_t * d, uint32_t n) { memset(d, 0xFF, n); }
void HAL_FlashWrite(uint8_t * d, uint32_t n) {}

//
// Time, touch
//

uint8_t XPT2046_Read_Pen(void) { return touching ? LOW : HIGH; }
uint16_t XPT2046_Repeated_Compare_AD(uint8_t cmd) { return cmd == 0xD0 ? touchX : touchY; }
void XPT2046_Init(void) {}

static void pumpTx(void);

static void oneMs(void)
{
  os_counter.ms++;
  if (os_counter.ms % 1000 == 0) { os_counter.sec++; updatePrintTime(); }
  pumpTx();
  marlinTick();
  piTick();
  TS_CheckPress();

}

static void yieldToTest(void)
{
  if (os_counter.ms >= runUntil) { simInTest = true; SwitchToFiber(testFiber); simInTest = false; }
}

void Delay_init(void) {}
void Delay_ms(uint16_t ms) { while (ms--) oneMs(); }
void Delay_us(uint32_t us) {}

// called in every round of BTT's background loop: 1 ms goes by
void USB_LoopProcess(void) { oneMs(); yieldToTest(); }
void USB_Init(void) {}
uint8_t USBH_USR_Inserted(void) { return 1; }
uint8_t SD_CD_Inserted(void) { return 0; }

void simRun(uint32_t ms) { runUntil = os_counter.ms + ms; SwitchToFiber(fwFiber); }

void simPress(int x, int y, int ms, int pause)
{
  touchX = x; touchY = y; touching = true; simRun(ms); touching = false; simRun(pause);
}
void simTouch(int x, int y) { simPress(x, y, 120, 400); }

void simKey(int icon) { simTouch(60 + icon % 4 * 120, 100 + icon / 4 * 130); }

//
// Serial ports
//

DMA_CIRCULAR_BUFFER dmaL1DataRX[_UART_CNT], dmaL1DataTX[_UART_CNT];
uint32_t simRxW[_UART_CNT];
static char * portLogs[_UART_CNT]; static int portLogLen[_UART_CNT];
static double txCredit[_UART_CNT];
void marlinByte(char c);
void piByte(char c);
static const int physical[4] = {_USART2, _USART1, _USART3, _UART4};

void Serial_Config(uint8_t p, uint32_t rx, uint32_t tx, uint32_t baud)
{
  free(dmaL1DataRX[p].cache); free(dmaL1DataTX[p].cache);
  memset(&dmaL1DataRX[p], 0, sizeof dmaL1DataRX[p]); memset(&dmaL1DataTX[p], 0, sizeof dmaL1DataTX[p]);
  dmaL1DataRX[p].cache = calloc(1, rx); dmaL1DataRX[p].cacheSize = rx;
  dmaL1DataTX[p].cache = calloc(1, tx); dmaL1DataTX[p].cacheSize = tx;
  simRxW[p] = 0;
}
void Serial_DeConfig(uint8_t p) { memset(&dmaL1DataRX[p], 0, sizeof dmaL1DataRX[p]); memset(&dmaL1DataTX[p], 0, sizeof dmaL1DataTX[p]); }

static void pumpPort(int p, double bytes)
{
  DMA_CIRCULAR_BUFFER * b = &dmaL1DataTX[p];
  if (!b->cacheSize) return;
  txCredit[p] += bytes;
  while (txCredit[p] >= 1 && b->rIndex != b->wIndex)
  {
    char c = b->cache[b->rIndex];
    b->rIndex = (b->rIndex + 1) % b->cacheSize;
    b->timestamp = os_counter.ms;
    txCredit[p] -= 1;
    if (!portLogs[p]) portLogs[p] = calloc(1, 1 << 22);
    if (portLogLen[p] < (1 << 22) - 1) portLogs[p][portLogLen[p]++] = c;
    if (p == _USART2) marlinByte(c);
    if (p == _USART3) piByte(c);
  }
  if (b->rIndex == b->wIndex) txCredit[p] = 0;
}
static void pumpTx(void) { for (int i = 0; i < _UART_CNT; i++) pumpPort(i, 11.52); }

void Serial_Put(uint8_t p, const char * msg)
{
  DMA_CIRCULAR_BUFFER * b = &dmaL1DataTX[p];
  if (!b->cacheSize) { printf("FAIL Serial_Put on a closed port %d\n", p); exit(1); }
  b->timestamp = os_counter.ms;
  for (; *msg; msg++)
  {
    while ((b->wIndex + 1) % b->cacheSize == b->rIndex) pumpPort(p, 1);  // waits for space, like the real one
    b->cache[b->wIndex] = *msg;
    b->wIndex = (b->wIndex + 1) % b->cacheSize;
  }
}

void portRaw(int port, const char * bytes, int len)
{
  int p = physical[port];
  DMA_CIRCULAR_BUFFER * b = &dmaL1DataRX[p];
  if (!b->cacheSize) return;
  for (int i = 0; i < len; i++) { b->cache[simRxW[p]] = bytes[i]; simRxW[p] = (simRxW[p] + 1) % b->cacheSize; }
}
const char * portLog(int port) { char * s = portLogs[physical[port]]; return s ? s : ""; }
void portLogClear(int port) { int p = physical[port]; if (portLogs[p]) memset(portLogs[p], 0, portLogLen[p]); portLogLen[p] = 0; }

//
// Files: folder "files" is the USB stick, "config.ini" is on the SD card
//

static FILE * hostFile[8];
static FILE * hf(FIL * f) { return hostFile[f->obj.id & 7]; }
FRESULT f_open(FIL * f, const TCHAR * path, BYTE mode)
{
  char p[600];
  const char * name = strchr(path, ':') ? strchr(path, ':') + 1 : path;
  while (*name == '/') name++;
  sprintf(p, "%s%s", strstr(path, "config") ? "" : "files/", name);
  if (mode & FA_WRITE) return FR_NO_FILE;
  FILE * h = fopen(p, "rb");
  if (!h) return FR_NO_FILE;
  memset(f, 0, sizeof *f);
  for (int i = 0; i < 8; i++) if (!hostFile[i]) { hostFile[i] = h; f->obj.id = i; break; }
  fseek(h, 0, SEEK_END); f->obj.objsize = ftell(h); fseek(h, 0, SEEK_SET);
  return FR_OK;
}
FRESULT f_close(FIL * f) { if (hf(f)) fclose(hf(f)); hostFile[f->obj.id & 7] = NULL; return FR_OK; }
FRESULT f_read(FIL * f, void * b, UINT n, UINT * br) { *br = fread(b, 1, n, hf(f)); f->fptr += *br; return FR_OK; }
FRESULT f_lseek(FIL * f, FSIZE_t p) { fseek(hf(f), p, SEEK_SET); f->fptr = p; return FR_OK; }
FRESULT f_write(FIL * f, const void * b, UINT n, UINT * bw) { *bw = 0; return FR_DENIED; }
FRESULT f_sync(FIL * f) { return FR_OK; }
FRESULT f_unlink(const TCHAR * p) { return FR_NO_FILE; }
FRESULT f_rename(const TCHAR * a, const TCHAR * b) { return FR_NO_FILE; }
FRESULT f_mkdir(const TCHAR * p) { return FR_DENIED; }
FRESULT f_stat(const TCHAR * p, FILINFO * i) { return FR_NO_FILE; }
FRESULT f_opendir(DIR * d, const TCHAR * p) { return FR_NO_PATH; }
FRESULT f_closedir(DIR * d) { return FR_OK; }
FRESULT f_readdir(DIR * d, FILINFO * i) { return FR_NO_FILE; }
TCHAR * f_gets(TCHAR * b, int n, FIL * f) { return NULL; }
bool mountSDCard(void) { return true; }
bool mountUSBDisk(void) { return true; }
bool scanPrintFilesFatFs(void) { addFile(true, "vase.gcode", NULL); addFile(true, "test.gcode", NULL); return true; }
bool f_file_exists(const char * p) { return strstr(p, "config") != NULL; }
bool f_dir_exists(const char * p) { return false; }
bool f_remove_full_dir(const char * p) { return true; }

//
// Start
//

static void __stdcall fwMain(void * x)
{
  FILE * f = fopen("flash.bin", "rb");
  if (!f || fread(flash, 1, sizeof flash, f) < 0x700000) { printf("FAIL flash.bin\n"); exit(1); }
  fclose(f);

  initSettings();
  TS_CalPara[0] = TS_CalPara[4] = TS_CalPara[6] = 1;
  TS_CalPara[1] = TS_CalPara[2] = TS_CalPara[3] = TS_CalPara[5] = 0;
  resetConfig();
  uint32_t t = os_counter.ms;
  if (!getConfigFromFile("config.ini") || os_counter.ms - t > 4000)  // BTT shows every wrong line for 5 s
    printf("FAIL config.ini has a problem\n");
  initMachineSettings();
  infoSettings.terminal_ack = 0;
  Mode_Switch();

  for (;;) (*infoMenu.menu[infoMenu.cur])();
}

static void (* testFn)(void);
void simStart(void (* test)(void))
{
  testFn = test;
  SetUnhandledExceptionFilter(onCrash);
  testFiber = ConvertThreadToFiber(NULL);
  fwFiber = CreateFiber(4 << 20, fwMain, NULL);
  marlinReset();
  test();
}
