// The fast way from the flash chip to memory: SPI3 with DMA, 15 MHz. Same channel as lcd_dma.c, which is not used any more
#include "ui_store.h"
#include "ui.h"
#include "includes.h"
#include "spi.h"

static void simple(uint32_t addr, uint8_t * p, uint32_t n)
{
  W25Qxx_SPI_CS_Set(0);
  W25Qxx_SPI_Read_Write_Byte(CMD_READ_DATA);
  W25Qxx_SPI_Read_Write_Byte(addr >> 16);
  W25Qxx_SPI_Read_Write_Byte(addr >> 8);
  W25Qxx_SPI_Read_Write_Byte(addr);
  while (n--) *p++ = W25Qxx_SPI_Read_Write_Byte(W25QXX_DUMMY_BYTE);
  W25Qxx_SPI_CS_Set(1);
}

void uiFlashRead(uint32_t addr, void * buf, uint32_t n)
{
  uiStats.reads++;
  uiStats.bytes += n;

  if (n < 16) { simple(addr, buf, n); return; }

  W25Qxx_SPI_CS_Set(0);
  W25Qxx_SPI_Read_Write_Byte(CMD_READ_DATA);
  W25Qxx_SPI_Read_Write_Byte(addr >> 16);
  W25Qxx_SPI_Read_Write_Byte(addr >> 8);
  W25Qxx_SPI_Read_Write_Byte(addr);

  DMA1->LIFCR = 0x3F;
  DMA1_Stream0->PAR = (uint32_t) &SPI3->DR;
  DMA1_Stream0->M0AR = (uint32_t) buf;
  DMA1_Stream0->NDTR = n;
  DMA1_Stream0->CR = 0u << 25 | 1u << 16 | 1u << 10;  // channel 0, bytes, memory address counts up
  SPI3->CR1 &= ~(1u << 6);
  SPI3->CR2 |= 1;
  SPI3->CR1 |= 1u << 10;                                // receive only: the clock runs until the SPI is switched off
  DMA1_Stream0->CR |= 1;
  SPI3->CR1 |= 1u << 6;

  while ((DMA1->LISR & 1u << 5) == 0);

  DMA1_Stream0->CR &= ~1u;
  DMA1->LIFCR = 0x3F;
  W25Qxx_SPI_CS_Set(1);
  SPI_Protocol_Init(W25Qxx_SPI, W25Qxx_SPEED);          // stops the clock and sets everything back, as in lcd_dma.c
}
