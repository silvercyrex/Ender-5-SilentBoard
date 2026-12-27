#ifndef _TFT_LINK_H_
#define _TFT_LINK_H_

// TFT Link: Marlin's status screen drawn by the TFT itself, from data Marlin sends on the same cable as the
// ST7920 display data. It needs a Marlin built with TFT_LINK. Without it, or if the data stop, the emulated
// display is shown as usual. The menus always are the ones of the emulated display.

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "ST7920_Emulator.h"

#ifdef ST7920_SMOOTH   // 480x320 displays only
  #define TFT_LINK
#endif

#ifdef TFT_LINK

#define TFT_LINK_TITLE    "Ender-5"  // only characters available in fontLabel (see make_assets.py)
#define TFT_LINK_TIMEOUT  2500       // in ms. Without new data, go back to the emulated display

void TFTLink_Init(void);

// Return true if the byte belongs to TFT Link, so it must not be sent to the emulated display
bool TFTLink_ParseRecv(uint8_t val);

// Draw the next part of the status screen that changed.
// Return false if the emulated display has to be shown instead
bool TFTLink_Refresh(void);

// Implemented by MarlinMode.c. Restore the parts of the screen outside of the emulated display
void marlinModeDrawBorders(void);

#endif  // TFT_LINK

#ifdef __cplusplus
}
#endif

#endif
