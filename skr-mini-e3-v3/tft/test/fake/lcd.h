#pragma once
#include <stdint.h>
void simLcdData(uint16_t color);
#define LCD_WR_DATA(d) simLcdData(d)
#define LCD_WR_REG(r)
