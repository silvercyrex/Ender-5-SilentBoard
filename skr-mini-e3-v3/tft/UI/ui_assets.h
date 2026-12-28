// Made by make_ui.py. Do not edit
#pragma once

#define UI_ASSET_FORMAT 1
#define UI_ASSET_IDS    0x975B1EFAu  // changes with every font, icon, size, picture or setting row

typedef enum
{
  F_SMALL,     // Barlow 500, 20 px
  F_SMALL_B,   // Barlow 600, 20 px
  F_BODY,      // Barlow 500, 22 px
  F_BODY_B,    // Barlow 600, 22 px
  F_BIG,       // Barlow 500, 24 px
  F_BIG_B,     // Barlow 600, 24 px
  F_TITLE,     // Barlow 600, 27 px
  F_VALUE,     // Barlow 700, 28 px
  F_H2,        // Barlow 700, 34 px
  F_H1,        // Barlow 700, 42 px
  F_NUM,       // Barlow 700, 62 px
  F_HUGE,      // Barlow 700, 88 px
  F_GIANT,     // Barlow 700, 104 px
  F_COUNT
} UI_FONT;

typedef enum
{
  I_NONE = -1,
  I_BACK_24, I_BACK_28, I_BACK_32, I_BACK_38,
  I_NEXT_24, I_NEXT_28, I_NEXT_32, I_NEXT_38,
  I_UP_24, I_UP_28, I_UP_32, I_UP_38,
  I_DOWN_24, I_DOWN_28, I_DOWN_32, I_DOWN_38,
  I_LEFT_24, I_LEFT_28, I_LEFT_32, I_LEFT_38,
  I_RIGHT_24, I_RIGHT_28, I_RIGHT_32, I_RIGHT_38,
  I_WIFI_24, I_WIFI_28, I_WIFI_32, I_WIFI_38,
  I_PAUSE_24, I_PAUSE_28, I_PAUSE_32, I_PAUSE_38,
  I_STOP_24, I_STOP_28, I_STOP_32, I_STOP_38,
  I_CHECK_24, I_CHECK_28, I_CHECK_32, I_CHECK_38,
  I_SPOOL_24, I_SPOOL_28, I_SPOOL_32, I_SPOOL_38,
  I_MORE_24, I_MORE_28, I_MORE_32, I_MORE_38,
  I_TUNE_24, I_TUNE_28, I_TUNE_32, I_TUNE_38,
  I_USB_24, I_USB_28, I_USB_32, I_USB_38,
  I_SUN_24, I_SUN_28, I_SUN_32, I_SUN_38,
  I_POWER_24, I_POWER_28, I_POWER_32, I_POWER_38,
  I_HELP_24, I_HELP_28, I_HELP_32, I_HELP_38,
  I_HEAT_24, I_HEAT_28, I_HEAT_32, I_HEAT_38,
  I_LOCK_24, I_LOCK_28, I_LOCK_32, I_LOCK_38,
  I_EYE_24, I_EYE_28, I_EYE_32, I_EYE_38,
  I_SHIFT_24, I_SHIFT_28, I_SHIFT_32, I_SHIFT_38,
  I_ERASE_24, I_ERASE_28, I_ERASE_32, I_ERASE_38,
  I_HOME_24, I_HOME_28, I_HOME_32, I_HOME_38,
  I_MOVE_24, I_MOVE_28, I_MOVE_32, I_MOVE_38,
  I_GRID_24, I_GRID_28, I_GRID_32, I_GRID_38,
  I_GAP_24, I_GAP_28, I_GAP_32, I_GAP_38,
  I_WAVE_24, I_WAVE_28, I_WAVE_32, I_WAVE_38,
  I_CHART_24, I_CHART_28, I_CHART_32, I_CHART_38,
  I_REDO_24, I_REDO_28, I_REDO_32, I_REDO_38,
  I_PLAY_24, I_PLAY_28, I_PLAY_32, I_PLAY_38,
  I_INFO_24, I_INFO_28, I_INFO_32, I_INFO_38,
  I_DROP_24, I_DROP_28, I_DROP_32, I_DROP_38,
  I_WARN_24, I_WARN_28, I_WARN_32, I_WARN_38,
  I_TRASH_24, I_TRASH_28, I_TRASH_32, I_TRASH_38,
  I_PLUS_24, I_PLUS_28, I_PLUS_32, I_PLUS_38,
  I_MINUS_24, I_MINUS_28, I_MINUS_32, I_MINUS_38,
  I_UNDO_24, I_UNDO_28, I_UNDO_32, I_UNDO_38,
  I_GEAR_24, I_GEAR_28, I_GEAR_32, I_GEAR_38,
  I_BED_24, I_BED_28, I_BED_32, I_BED_38,
  I_WIFI_OFF_24, I_WIFI_OFF_28, I_WIFI_OFF_32, I_WIFI_OFF_38,
  I_CARD_24, I_CARD_28, I_CARD_32, I_CARD_38,
  I_SCREW_24, I_SCREW_28, I_SCREW_32, I_SCREW_38,
  I_MOTOR_24, I_MOTOR_28, I_MOTOR_32, I_MOTOR_38,
  I_LIST_24, I_LIST_28, I_LIST_32, I_LIST_38,
  I_SAVE_24, I_SAVE_28, I_SAVE_32, I_SAVE_38,
  I_SENSOR_24, I_SENSOR_28, I_SENSOR_32, I_SENSOR_38,
  I_SPEED_24, I_SPEED_28, I_SPEED_32, I_SPEED_38,
  I_SCREEN_24, I_SCREEN_28, I_SCREEN_32, I_SCREEN_38,
  I_CABLE_24, I_CABLE_28, I_CABLE_32, I_CABLE_38,
  I_SWITCH_24, I_SWITCH_28, I_SWITCH_32, I_SWITCH_38,
  I_TERMINAL_24, I_TERMINAL_28, I_TERMINAL_32, I_TERMINAL_38,
  I_MESSAGE_24, I_MESSAGE_28, I_MESSAGE_32, I_MESSAGE_38,
  I_LAYERS_24, I_LAYERS_28, I_LAYERS_32, I_LAYERS_38,
  I_POINT_24, I_POINT_28, I_POINT_32, I_POINT_38,
  I_STAR_24, I_STAR_28, I_STAR_32, I_STAR_38,
  I_FOLDER_24, I_FOLDER_28, I_FOLDER_32, I_FOLDER_38,
  I_FAN_24, I_FAN_28, I_FAN_32, I_FAN_38,
  I_COOL_24, I_COOL_28, I_COOL_32, I_COOL_38,
  I_EDIT_24, I_EDIT_28, I_EDIT_32, I_EDIT_38,
  I_COMPUTER_24, I_COMPUTER_28, I_COMPUTER_32, I_COMPUTER_38,
  I_CLOCK_24, I_CLOCK_28, I_CLOCK_32, I_CLOCK_38,
  I_CIRCLES_24, I_CIRCLES_28, I_CIRCLES_32, I_CIRCLES_38,
  I_NOZZLE_24, I_NOZZLE_28, I_NOZZLE_32, I_NOZZLE_38,
  I_EYE_OFF_24, I_EYE_OFF_28, I_EYE_OFF_32, I_EYE_OFF_38,
  I_COUNTER_24, I_COUNTER_28, I_COUNTER_32, I_COUNTER_38,
  I_KEY_24, I_KEY_28, I_KEY_32, I_KEY_38,
  I_PAPER_24, I_PAPER_28, I_PAPER_32, I_PAPER_38,
  I_SEND_24, I_SEND_28, I_SEND_32, I_SEND_38,
  I_WARN_56,
  I_WIFI_132,
  I_SPOOL_48,
  I_WIFI_OFF_132,
  I_PLATE_206,    // 198 x 28
  I_NOZZLE_MARK,  // 26 x 36
  I_SHADOW_160,   // 160 x 22
  I_PAUSE_BARS,   // 34 x 42
  I_KNOB,         // 34 x 34
  I_DOT,          // 13 x 7
  I_PROBE,        // 32 x 104
  I_LAYERS,  // the masks of the pictures, for uiArt()
  I_COUNT = I_LAYERS + 354
} UI_ICON;

typedef enum  // pictures for uiArt()
{
  ART_MODEL,         // 130 x 144  any print, for a file without a picture. As high as the picture, so it can fill from below
  ART_MODEL_S,       // 80 x 88  the same, small, for the cards of FILES and STICK
  ART_FIRST_FAR,     // 142 x 84  first layer: nozzle too far
  ART_FIRST_GOOD,    // 142 x 84  first layer: good
  ART_FIRST_CLOSE,   // 142 x 84  first layer: nozzle too close
  ART_FIL_WARM,      // 206 x 148  filament 1: the nozzle gets warm
  ART_FIL_OUT,       // 206 x 148  filament 2: pull the old one out
  ART_FIL_IN,        // 206 x 148  filament 3: squeeze the lever, push the new one in
  ART_FIL_COLOUR,    // 206 x 148  filament 4: does the new colour come out?
  ART_SPOOL_BIG,     // 206 x 148  which filament is in?
  ART_MARK,          // 206 x 148  measure the extruder: mark 120 mm above the head
  ART_PUSH,          // 206 x 148  measure the extruder: 100 mm are pushed in
  ART_HEIGHT_READY,  // 206 x 148  nozzle height 1: clean nozzle, empty bed, sheet of paper
  ART_HEIGHT_HOME,   // 206 x 148  nozzle height 2: the head finds its start
  ART_HEIGHT_PAPER,  // 150 x 96  nozzle height 3: paper to and fro under the nozzle
  ART_HEIGHT_CHECK,  // 206 x 148  nozzle height 4: is it right?
  ART_BED_TOP,       // 144 x 164  the bed from above. Put I_KNOB on its corners, see README
  ART_BED_SIDE,      // 206 x 170  the empty bed of "Measuring the bed". Use uiArtMeasuring(), it draws the points and the sensor
  ART_SHAKE_X,       // 206 x 148  vibration test: left and right
  ART_SHAKE_Y,       // 206 x 148  vibration test: front and back
  ART_PRINTER,       // 206 x 148  the printer, for the start. Pale (done 0): the printer is off or silent
  ART_SWITCH,        // 196 x 236  you can switch off now
  ART_SPOOL,         // 58 x 58  card Filament of HOME, in the colour of the filament
  ART_SPOOL_S,       // 48 x 48  cards of FILPICK and rows of KINDS
  ART_STICK,         // 206 x 148  put the USB stick into the screen
  ART_SEND,          // 206 x 148  send a print from the computer
  ART_MESSAGE,       // 120 x 104  message, or no messages
  ART_PROBLEM,       // 120 x 112  something is wrong
  ART_FOLDER,        // 88 x 72  a folder on the stick
  ART_COUNT
} UI_ART;

typedef enum  // long texts of the pages, assets/words.txt, for uiWord()
{
  W_WIFI_STOPPED,
  W_WIFI_STARTING,
  W_WIFI_SILENT,
  W_WIFI_SEARCH,
  W_WIFI_FAILED,
  W_WIFI_NOTHING,
  W_WIFI_NOWHERE,
  W_WIFI_ADDRESS,
  W_WIFI_JOIN,
  W_WIFI_BADPASS,
  W_WIFI_NOTFOUND,
  W_WIFI_NOADDR,
  W_WIFI_BUSY,
  W_WIFI_WRONG,
  W_WIFI_NONE,
  W_WIFI_PHONE,
  W_WIFI_RETYPE,
  W_WIFI_KIND,
  W_VIB_NOPLUGIN,
  W_VIB_NOOCTO,
  W_VIB_NOPRINTER,
  W_VIB_NOSENSOR,
  W_VIB_HOT,
  W_VIB_PRINTING,
  W_VIB_UNCLEAR,
  W_VIB_LOST,
  W_VIB_PRINTER,
  W_VIB_INTERNAL,
  W_VIB_WAIT,
  W_VIB_STARTING,
  W_VIB_SILENT,
  W_VIB_OLD,
  W_VIB_WHY,
  W_VIB_GOOD,
  W_VIB_UNSURE,
  W_VIB_STOPPED,
  W_VIB_LATE,
  W_VIB_NOSTART,
  W_VIB_RESTARTED,
  W_VIB_ENDED,
  W_HAND_NOT,
  W_HAND_UNKNOWN,
  W_HAND_PRESS,
  W_HAND_AGAIN,
  W_COUNT
} UI_WORD;
