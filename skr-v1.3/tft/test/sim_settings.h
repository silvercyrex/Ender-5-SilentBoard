// Between sim_printer.c and sim_settings.c
#pragma once
#include <stdbool.h>

void settingsReset(void);                      // a new EEPROM
void settingsStart(void);                      // Marlin starts
bool settingsRun(const char * line, int port); // true: done, or a long command has begun
void settingsBaby(float z);                    // M290 without P0 changes M851 Z too, BABYSTEP_ZPROBE_OFFSET
void settingsHomed(void);  // G28 is done: the map is on again, ENABLE_LEVELING_AFTER_G28
bool settingsBusy(void);                       // a long command runs
bool settingsProbing(void);                    // M410 would stop the printer for good now
bool settingsTick(void);
void settingsM108(void);
