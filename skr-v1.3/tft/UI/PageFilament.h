// What the pages about heat, filament and moving share. Package P2
#pragma once
#include "ui.h"
#include "ui_kit.h"

void kindCard(uint8_t id, uint8_t kind, int16_t y, bool pick, UI_FONT font, const char * below);  // 142 x 164, one of three beside each other
void kindHeat(char * out, uint8_t size, uint8_t kind);                                            // "205° / 60°"
UI_ANSWER filamentAsk(int8_t kind, const char * name);                                            // "Is PLA in the printer?" LEFT: yes, and from now on the screen knows it. Only from tap()
void busy(void);                                                                                  // a notice
void flowForget(void);                                                                            // for the main loop
void heatText(char * out, uint8_t size, int16_t is, int16_t goal);                                // "142° of 235°", or "24°" when it is off
