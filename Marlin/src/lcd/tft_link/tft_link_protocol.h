/**
 * TFT Link protocol, used by both Marlin and the TFT firmware. Keep the two copies identical.
 *
 * A frame is TFT_LINK_START followed by a tft_link_t. Each byte of the tft_link_t is sent as two bytes,
 * high nibble first, with the lower 4 bits always 0 (the same encoding as the ST7920 data).
 *
 * TFT_LINK_START is the "read data" sync byte of the ST7920. Marlin never sends it for the display, and an
 * ST7920 emulator without TFT Link ignores all that follows it. It can't appear in the encoded data,
 * so it always marks the start of a frame.
 */
#pragma once

#include <stdint.h>

#define TFT_LINK_START      0xFE
#define TFT_LINK_VERSION    1
#define TFT_LINK_TEXT_SIZE  68

// Flags
#define TFT_LINK_STATUS_SCREEN  0x0001  // Marlin shows the status screen, not a menu
#define TFT_LINK_PRINTING       0x0002
#define TFT_LINK_PAUSED         0x0004
#define TFT_LINK_HEATING        0x0008  // Waiting for a temperature
#define TFT_LINK_BUSY           0x0010  // Running a command
#define TFT_LINK_WAITING        0x0020  // Waiting for a click
#define TFT_LINK_NOZZLE_IDLE    0x0040  // Heater turned off by a timeout, its target still set
#define TFT_LINK_BED_IDLE       0x0080
#define TFT_LINK_UNHOMED_X      0x0100  // Must be homed. Y and Z are the next bits
#define TFT_LINK_UNTRUSTED_X    0x0800  // Position not reliable, motors were off. Y and Z are the next bits
#define TFT_LINK_STOPPED        0x4000  // Stopped by an error. Marlin ignores all moves
#define TFT_LINK_SD_FILE        0x8000  // A file on the SD card is open

typedef struct __attribute__((packed)) {
  uint8_t  version;                   // TFT_LINK_VERSION
  uint8_t  length;                    // sizeof(tft_link_t)
  uint16_t flags;
  int16_t  nozzle, nozzle_target;     // Degrees C
  int16_t  bed, bed_target;
  int16_t  speed;                     // Percent
  uint8_t  fan;                       // Percent
  uint8_t  progress;                  // Percent
  int32_t  position[3];               // X, Y, Z in 1/100 mm
  uint32_t elapsed, remaining;        // Seconds. Remaining is 0 if not known
  char     text[TFT_LINK_TEXT_SIZE];  // Status message, UTF-8, always ends with 0
  uint16_t crc;                       // CRC of all the bytes above
} tft_link_t;

// CRC-16/XMODEM
static inline uint16_t tft_link_crc(const void * const data, uint16_t count) {
  const uint8_t *p = (const uint8_t *)data;
  uint16_t crc = 0;
  while (count--) {
    crc ^= (uint16_t)(*p++ << 8);
    for (uint8_t i = 0; i < 8; i++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}
