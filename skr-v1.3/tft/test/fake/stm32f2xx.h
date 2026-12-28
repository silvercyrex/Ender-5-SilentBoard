// Stand-in for the chip headers, only for the tests on a PC
#pragma once
#include <stdint.h>
#include <string.h>
typedef struct { uint32_t x; } USART_TypeDef, DMA_Stream_TypeDef, GPIO_TypeDef, TIM_TypeDef;
typedef struct { uint32_t SYSCLK_Frequency, HCLK_Frequency, PCLK1_Frequency, PCLK2_Frequency; } RCC_ClocksTypeDef;
typedef enum { RESET = 0, SET = 1 } FlagStatus;
typedef enum { DISABLE = 0, ENABLE = 1 } FunctionalState;
#define HIGH 1
#define LOW 0
#define __disable_irq()
#define __enable_irq()
#define NVIC_SystemReset()
