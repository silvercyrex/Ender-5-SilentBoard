/**
 * TFT Link - Sends the printer's status to a BTT TFT35-E3 V3.0 running the matching firmware (see TFT35/tft-link),
 * over the same cable as the ST7920 display data. The TFT then draws the status screen by itself, in color and at
 * its full resolution. The menus and all the rest of Marlin's display code are not changed.
 *
 * To add it to another Marlin version:
 *  1. Copy the folder "tft_link" to Marlin/src/lcd/
 *  2. Configuration.h: add "#define TFT_LINK" after "#define CR10_STOCKDISPLAY"
 *  3. Marlin/src/lcd/marlinui.cpp: add '#include "tft_link/tft_link.h"' after '#include "marlinui.h"'
 *     and "tft_link_update();" as the first line of MarlinUI::update()
 *
 * Written for Marlin 2.1.3. If it doesn't compile with another version, only tft_link.cpp needs changes.
 * Compare it to lcd/dogm/status_screen_DOGM.cpp of that version, which reads the same values.
 *
 * Marlin can be updated without the TFT: if TFT Link is not there, the TFT shows Marlin's own status screen.
 */
#pragma once

#include "../../inc/MarlinConfigPre.h"

#if ENABLED(TFT_LINK)
  void tft_link_update();
#else
  inline void tft_link_update() {}
#endif
