// Pictures of the models in the free part of the picture flash. From the Pi (through PiLink.c) or out of a file on the stick.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { PIC_NONE, PIC_WAITS, PIC_LOADING, PIC_READY } PIC_STATE;  // NONE: this file has no picture. WAITS: nobody has asked for it yet
void picWantPi(uint32_t id, char size);                             // the pages ask here, in every round if they like. One picture at a time: the last one asked for
void picWantStick(const char * path, uint32_t fileKey, char size);
void picWantNothing(void);                                          // the page closes
PIC_STATE picState(uint32_t id, char size, uint8_t * slot);
uint32_t picStickKey(const char * path);                            // key of a file on the stick, from name, size and date. 0: not there
void picName(const char * path, char * out, uint8_t size);          // "0:/Plant_pot_PLA_2h10m.gcode" -> "Plant pot"
void picParts(const char * path, char * name, uint8_t size, char * filament, uint16_t * minutes);  // the same, and "PLA" (7 bytes) and 130. Both stay as they are if the name does not tell them
void picTask(void);                                                 // in the main loop, at most 4 KB or 10 ms
// Called by PiLink.c only, see piWantPicture() in PiLink.h. "Not wanted any more" is false from picBegin() and picData()
bool picBegin(uint32_t id, char size, uint16_t w, uint16_t h, uint32_t bytes, uint32_t crc);  // false: does not fit. w and h stand in the picture too, they are not used
bool picData(uint32_t id, uint16_t part, const uint8_t * data, uint8_t count);                // part: number of the piece of 60 bytes. false: not now, or another one is missing before it
void picEnd(uint32_t id, bool good);
