#pragma once
#include <stdint.h>
void USB_Init(void);
void USB_LoopProcess(void);
uint8_t USBH_USR_Inserted(void);
