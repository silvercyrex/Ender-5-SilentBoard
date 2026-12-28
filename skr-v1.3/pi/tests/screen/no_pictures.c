// For the tests that have nothing to do with pictures: PiLink.c wants to give them to somebody
#include "Pictures.h"
bool picBegin(uint32_t id, char size, uint16_t w, uint16_t h, uint32_t bytes, uint32_t crc) { return false; }
bool picData(uint32_t id, uint16_t part, const uint8_t * data, uint8_t count) { return false; }
void picEnd(uint32_t id, bool good) {}
