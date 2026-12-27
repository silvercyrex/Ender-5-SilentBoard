/**
 * TFT Link - See tft_link.h
 */
#include "../../inc/MarlinConfig.h"

#if ENABLED(TFT_LINK)

#if !(HAS_MARLINUI_U8GLIB && IS_U8GLIB_ST7920)
  #error "TFT_LINK requires an ST7920 graphical display, such as CR10_STOCKDISPLAY."
#elif DISABLED(ARDUINO_ARCH_STM32)
  #error "TFT_LINK is only for boards using the STM32 HAL."
#elif !HAS_HOTEND
  #error "TFT_LINK requires a hotend."
#endif

#include "tft_link_protocol.h"
#include "../dogm/u8g/ultralcd_st7920_u8glib_rrd_AVR.h"
#include "../marlinui.h"
#include "../../MarlinCore.h"
#include "../../gcode/gcode.h"
#include "../../module/fans.h"
#include "../../module/motion.h"
#include "../../module/planner.h"
#include "../../module/printcounter.h"
#include "../../module/temperature.h"
#include "../../sd/cardreader.h"

#define TFT_LINK_INTERVAL   500 // (ms) Time between frames. The TFT waits up to 2500 ms.
#define TFT_LINK_FASTEST    100 // (ms) Time between frames while the speed is being changed with the knob
#define TFT_LINK_LATEST    1500 // (ms) Maximum delay when the planner is short of moves
#define TFT_LINK_MIN_MOVES   10 // (ms) Moves the planner must have. A frame takes about 3.5 ms.
#define TFT_LINK_MENU_WAIT  100 // (ms) Time to draw a menu before telling the TFT to show it...
#define TFT_LINK_MENU_MAX   600 // (ms) ...extended up to this, if it is still being drawn

static_assert(sizeof(tft_link_t) == 106, "Unexpected size of tft_link_t. Also change TFT_LINK_VERSION, in both firmwares.");

static void tft_link_send(const tft_link_t &frame) {
  const uint8_t *data = (const uint8_t *)&frame;
  ST7920_CS();
  ST7920_SWSPI_SND_8BIT(TFT_LINK_START); U8G_DELAY();
  for (uint8_t i = 0; i < sizeof(frame); ++i) ST7920_WRITE_BYTE(data[i]);
  ST7920_NCS();
}

void tft_link_update() {
  static bool was_status = false;
  static millis_t change_ms = 0, next_ms = 0, sent_ms = 0;
  static int16_t sent_speed = 0;

  if (marlin.is(MF_INITIALIZING)) return;

  const bool is_status = ui.on_status_screen();
  const millis_t ms = millis();

  // Show the status screen at once, but give Marlin time to draw a menu, or the old picture would flash
  if (is_status != was_status) {
    was_status = is_status;
    change_ms = ms;
    next_ms = is_status ? ms : ms + TFT_LINK_MENU_WAIT;
  }

  // Follow the knob without delay
  const bool is_new_speed = is_status && motion.feedrate_percentage != sent_speed && ELAPSED(ms, sent_ms, TFT_LINK_FASTEST);

  if (PENDING(ms, next_ms) && !is_new_speed) return;
  if (!is_status && ui.drawing_screen && PENDING(ms, change_ms, TFT_LINK_MENU_MAX)) return;

  // Don't delay the moves if there are only a few short ones left
  const uint16_t moves_ms = planner.block_buffer_runtime();
  if (moves_ms && moves_ms < TFT_LINK_MIN_MOVES && PENDING(ms, sent_ms, TFT_LINK_LATEST)) return;

  next_ms = ms + TFT_LINK_INTERVAL;
  sent_ms = ms;
  sent_speed = motion.feedrate_percentage;

  // After a finished print from the SD card, opening a menu clears the progress. Do the same after all other prints.
  #if ENABLED(SET_PROGRESS_PERCENT)
    if (!is_status && !marlin.printJobOngoing() && !marlin.printingIsPaused() && ui.get_progress_percent() > 0)
      ui.set_progress(0);
  #endif

  tft_link_t frame{};
  frame.version = TFT_LINK_VERSION;
  frame.length = sizeof(frame);

  uint16_t flags = 0;
  if (is_status) flags |= TFT_LINK_STATUS_SCREEN;
  if (marlin.printingIsActive()) flags |= TFT_LINK_PRINTING;
  if (marlin.printingIsPaused()) flags |= TFT_LINK_PAUSED;
  if (marlin.is_heating()) flags |= TFT_LINK_HEATING;
  if (marlin.isStopped()) flags |= TFT_LINK_STOPPED;
  #if HAS_MEDIA
    if (card.isFileOpen()) flags |= TFT_LINK_SD_FILE;
  #endif
  #if ENABLED(HOST_KEEPALIVE_FEATURE)
    if (gcode.busy_state != GcodeSuite::NOT_BUSY) flags |= TFT_LINK_BUSY;
  #endif
  #if HAS_RESUME_CONTINUE
    if (marlin.wait_for_user) flags |= TFT_LINK_WAITING;
  #endif

  frame.nozzle = thermalManager.wholeDegHotend(0);
  frame.nozzle_target = thermalManager.degTargetHotend(0);
  #if HEATER_IDLE_HANDLER
    if (thermalManager.heater_idle[0].timed_out) flags |= TFT_LINK_NOZZLE_IDLE;
  #endif

  #if HAS_HEATED_BED
    frame.bed = thermalManager.wholeDegBed();
    frame.bed_target = thermalManager.degTargetBed();
    #if HEATER_IDLE_HANDLER
      if (thermalManager.heater_idle[thermalManager.IDLE_INDEX_BED].timed_out) flags |= TFT_LINK_BED_IDLE;
    #endif
  #endif

  #if HAS_FAN
    frame.fan = fans[0].speed_pct();
  #endif

  frame.speed = motion.feedrate_percentage;

  const xyz_pos_t pos = motion.position.asLogical();
  for (uint8_t i = 0; i < 3; ++i) {
    const AxisEnum axis = AxisEnum(X_AXIS + i);
    frame.position[i] = LROUND(pos[axis] * 100);
    if (motion.axis_should_home(axis)) flags |= TFT_LINK_UNHOMED_X << i;
    if (!motion.axis_is_trusted(axis)) flags |= TFT_LINK_UNTRUSTED_X << i;
  }

  #if HAS_PRINT_PROGRESS
    frame.progress = ui.get_progress_percent();
    #if ANY(SHOW_REMAINING_TIME, SET_PROGRESS_MANUALLY)
      if (marlin.printJobOngoing()) frame.remaining = ui.get_remaining_time();
    #endif
  #endif
  frame.elapsed = print_job_timer.duration();

  strlcpy(frame.text, &ui.status_message, sizeof(frame.text));

  frame.flags = flags;
  frame.crc = tft_link_crc(&frame, sizeof(frame) - sizeof(frame.crc));

  tft_link_send(frame);
}

#endif // TFT_LINK
