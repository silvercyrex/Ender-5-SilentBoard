#include "WiFiPort.h"
#include "includes.h"
#include "WiFiLink.h"
#include "PiLink.h"
#include "TurnOff.h"
#include "ui_prefs.h"
#include "ui_printer.h"

#define WIFI_UART SERIAL_PORT_3

static uint32_t portGetMs(void)
{
  return OS_GetTimeMs();
}

static void portSend(const char * line)
{
  if (dmaL1DataTX[WIFI_UART].cacheSize != 0)  // port is on
    Serial_Put(WIFI_UART, line);
}

// overwrite the send buffer once everything has left, it held a password
static bool portWipe(void)
{
  DMA_CIRCULAR_BUFFER * tx = &dmaL1DataTX[WIFI_UART];

  if (tx->cacheSize == 0) return true;
  if (tx->rIndex != tx->wIndex) return false;  // still sending

  wifiLinkErase(tx->cache, tx->cacheSize);
  return true;
}

static const WIFI_LINK_IO linkIo = {portGetMs, portSend, portWipe};
static bool started = false;

void wifiPortReceive(const char * line, uint16_t len)
{
  if (started) wifiLinkReceive(line, len);
}

void wifiPortLoop(void)
{
  if (!started)
  {
    wifiLinkInit(&linkIo);
    piLinkStart(uiPrefs.lastFile != 0);  // it has shown files of the Pi before
    started = true;
  }

  wifiLinkSetBusy(uiPrinterInUse());  // an own print, also while paused, or a job of the screen
  wifiLinkTick();
  piLinkTick();
  turnOffLoop();
}
