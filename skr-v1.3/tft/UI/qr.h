// QR code for a short address. No screen code here
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define QR_SIZE 25
#define QR_TEXT 26                                   // longest text
bool qrMake(const char * text, uint8_t rows[4 * QR_SIZE]);  // for uiBits(): 4 bytes for a row, bit 7 first, 1 is dark. Leave 4 light points around it
