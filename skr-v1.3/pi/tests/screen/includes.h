// Stands in for BTT's includes.h, so that the screen's own Pictures.c and ui_store.c can be compiled for the PC alone
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#define LCD_WIDTH  480
#define LCD_HEIGHT 320
#define MIN(a, b)  ((a) < (b) ? (a) : (b))
#define MAX(a, b)  ((a) > (b) ? (a) : (b))
#define NOBEYOND(low, v, high) MAX(low, MIN(v, high))
#define COUNT(a)   (sizeof(a) / sizeof((a)[0]))
uint32_t OS_GetTimeMs(void);
void strncpy_no_pad(char * to, const char * from, size_t size);
void W25Qxx_WritePage(uint8_t * b, uint32_t a, uint16_t n);
void W25Qxx_ReadBuffer(uint8_t * b, uint32_t a, uint16_t n);
void W25Qxx_EraseSector(uint32_t a);
