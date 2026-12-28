// Always version 2 (25 x 25), level M, mask 0. That is enough for "http://192.168.178.123" and needs no tables.
#include "qr.h"
#include <string.h>

// what is the same in every code: the four marks, the two lines of dots, and "level M, mask 0" with its own error correction.
// test/qr_check.py reads all of it back
static const uint8_t same[4 * QR_SIZE] = {
  0xFE, 0x00, 0x3F, 0x80, 0x82, 0x80, 0x20, 0x80, 0xBA, 0x00, 0x2E, 0x80, 0xBA, 0x00, 0x2E, 0x80, 0xBA, 0x80, 0x2E, 0x80,
  0x82, 0x00, 0x20, 0x80, 0xFE, 0xAA, 0xBF, 0x80, 0x00, 0x00, 0x00, 0x00, 0xAA, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0xF8, 0x00, 0x00, 0x80, 0x88, 0x00, 0xFE, 0x00, 0xA8, 0x00, 0x82, 0x00, 0x88, 0x00,
  0xBA, 0x80, 0xF8, 0x00, 0xBA, 0x00, 0x00, 0x00, 0xBA, 0x80, 0x00, 0x00, 0x82, 0x00, 0x00, 0x00, 0xFE, 0x80, 0x00, 0x00};

static bool isSame(int8_t x, int8_t y) { return x == 6 || y == 6 || (y < 9 && (x < 9 || x > 16)) || (x < 9 && y > 16) || (x > 15 && x < 21 && y > 15 && y < 21); }

static uint8_t mul(uint8_t a, uint8_t b)  // in the field of the error correction
{
  uint8_t r = 0;

  for (; b; b >>= 1)
  {
    if (b & 1) r ^= a;
    a = a << 1 ^ (a & 0x80 ? 0x1D : 0);
  }
  return r;
}

bool qrMake(const char * text, uint8_t rows[4 * QR_SIZE])
{
  static const uint8_t gen[16] = {59, 13, 104, 189, 68, 209, 30, 8, 163, 65, 41, 229, 98, 50, 36, 59};
  uint8_t code[45] = {0};  // 28 bytes of data, 16 of error correction, and one empty for the last points
  size_t len = strlen(text);

  if (len == 0 || len > QR_TEXT) return false;

  // 4 bits: kind (bytes), 8 bits: length, the text, 4 bits zero, padding
  code[0] = 0x40 | len >> 4;
  code[1] = len << 4;
  for (uint8_t i = 0; i < len; i++)
  {
    code[i + 1] |= (uint8_t) text[i] >> 4;
    code[i + 2] |= (uint8_t) text[i] << 4;
  }
  for (uint8_t i = len + 2; i < 28; i++) code[i] = (i - len) & 1 ? 0x11 : 0xEC;

  for (uint8_t i = 0; i < 28; i++)
  {
    uint8_t f = code[i] ^ code[28];

    memmove(code + 28, code + 29, 16);
    for (uint8_t j = 0; j < 16; j++) code[28 + j] ^= mul(gen[j], f);
  }

  memcpy(rows, same, sizeof(same));

  // the data goes up and down in pairs of columns, from the right
  uint16_t n = 0;

  for (int8_t right = QR_SIZE - 1; right >= 1; right -= 2)
  {
    if (right == 6) right = 5;
    for (int8_t v = 0; v < QR_SIZE; v++)
      for (int8_t x = right; x > right - 2; x--)
      {
        int8_t y = (right + 1) & 2 ? v : QR_SIZE - 1 - v;

        if (isSame(x, y)) continue;
        if ((code[n >> 3] >> (7 - (n & 7)) & 1) != !((x + y) & 1)) rows[4 * y + x / 8] |= 0x80 >> x % 8;
        n++;
      }
  }
  return true;
}
