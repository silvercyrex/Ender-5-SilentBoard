// Same interface and same buffers as BTT's Serial.h, but the bytes go to the simulated Marlin and Pi
#pragma once
#include <stdint.h>
#include "variants.h"
#include "uart.h"
typedef struct
{
  char * cache;
  uint32_t cacheSize;
  volatile uint32_t wIndex;
  volatile uint32_t rIndex;
  volatile uint32_t flag;
  volatile uint32_t timestamp;
} DMA_CIRCULAR_BUFFER;
extern DMA_CIRCULAR_BUFFER dmaL1DataRX[_UART_CNT];
extern DMA_CIRCULAR_BUFFER dmaL1DataTX[_UART_CNT];
extern uint32_t simRxW[_UART_CNT];
void Serial_Config(uint8_t port, uint32_t cacheSizeRX, uint32_t cacheSizeTX, uint32_t baudrate);
void Serial_DeConfig(uint8_t port);
static inline uint32_t Serial_GetReadingIndexRX(uint8_t port) { return dmaL1DataRX[port].rIndex; }
static inline uint32_t Serial_GetWritingIndexRX(uint8_t port) { return simRxW[port]; }
static inline uint32_t Serial_GetTimestampTX(uint8_t port) { return dmaL1DataTX[port].timestamp; }
void Serial_Put(uint8_t port, const char * msg);
