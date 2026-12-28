| Key | What happens |
| --- | --- |
| `M27_always_active`, `M27_refresh_time` | Only for prints from that card |
| `btt_mini_ups`, `fil_runout`, `fil_runout_distance`, `fil_runout_inverted`, `fil_runout_nc`, `fil_runout_noise_threshold`, `heated_chamber`, `pl_recovery_home`, `pl_recovery_z_raise`, `ps_active_high`, `ps_auto_shutdown`, `touchmi_sensor`, `z_steppers_alignment` | Not in this printer: no such part |
| `cancel_gcode_enabled` | S_PRINT After Stop, locked |
| `command_checksum` | Always on: each line has a number and a sum, else a lost line stops the print, 8.10 |
| `controller_fan` | The case fan rows ask the printer, S_HEAT |
| `custom_gcode_1`, `custom_gcode_2`, `custom_gcode_3`, `custom_gcode_4`, `custom_label_1`, `custom_label_2`, `custom_label_3`, `custom_label_4` | OWN buttons (1 to 6; 7 to 15 were empty) |
| `default_mode` | The screen has only its touch pages, the copy of the old display is gone |
| `emulated_m109_m190` | Off: the printer waits itself |
| `emulated_m600` | Off: the printer does it itself |
| `end_gcode`, `end_gcode_enabled` | Off: the end is in the file |
| `event_led` | Lights of the screen in the colour of the heat. The knob light stays (SCREEN), the changing goes with LED_Event.c |
| `ext_count`, `fan_count`, `heated_bed`, `hotend_count`, `inverted_axis` | Fact about this printer, the same for both boards. In config.ini, not on the screen |
| `ext_speed` | PUSH Speed |
| `fan_max` | Always 255 |
| `fan_speed_percentage` | Always percent |
| `files_list_mode` | Always cards with pictures |
| `knob_led_idle` | The knob light goes dim with the display |
| `language` | English only, 1.10 |
| `layer_disp_type` | Number and height are both in STATUS |
| `led_always_on`, `led_color`, `neopixel_pixels` | Not in this printer: no such part (light strip) |
| `level_edge_distance` | Corners are in ui_frame.h, 6.3 |
| `level_feedrate` | Fixed 100 mm/s, 6.3 |
| `level_z_pos` | Paper height 0, 6.3 |
| `level_z_raise` | Fixed 5 mm between corners, 6.3 |
| `list_border_color`, `list_button_bg_color`, `menu_background_color`, `menu_font_color`, `reminder_font_color`, `status_font_color`, `status_screen`, `status_xyz_bg_color`, `terminal_color_scheme`, `title_background_color` | Look of the old pages of BTT, gone with them. The new colours: SCREEN Colours |
| `long_filename` | Asked from the printer |
| `marlin_background_color`, `marlin_font_color`, `marlin_fullscreen`, `marlin_show_title`, `marlin_title`, `marlin_type`, `serial_always_on` | Only for that copy |
| `max_temp` | S_PRINT Heat limits, locked |
| `mesh_max_color`, `mesh_min_color` | Fixed colours of 4.10 |
| `min_temp` | S_PRINT Coldest for filament |
| `notification_m117` | Texts of M117 are always shown as a notice |
| `onboard_sd` | Stays 0, see card_print in 2.2 |
| `pause_feedrate` | S_PRINT Pause: speeds |
| `pause_pos` | S_PRINT Pause: place |
| `pause_retract` | S_PRINT Pause: pull back, push after |
| `persistent_info` | Pages show what they need |
| `pl_recovery` | Not in this printer: no such part. A print cannot be continued after a power cut |
| `preheat_name_1`, `preheat_name_2`, `preheat_name_3`, `preheat_name_4`, `preheat_name_5`, `preheat_name_6`, `preheat_temp_1`, `preheat_temp_2`, `preheat_temp_3`, `preheat_temp_4`, `preheat_temp_5`, `preheat_temp_6` | KINDS (1 to 3; 4 to 6 are gone) |
| `probing_z_offset` | "Set it with paper" always measures from the switching point, 6.1 |
| `probing_z_raise` | Fixed 10 mm, 6.1 |
| `prog_disp_type` | Always percent, minutes and the time when it is ready |
| `ps_auto_shutdown_temp` | OFF waits for 50 degrees |
| `serial_port` | CABLE Speed, ports, locked |
| `size_max`, `size_min` | S_PRINT Print space, locked |
| `start_gcode_enabled` | S_PRINT Before a print, locked |
| `xy_speed` | S_PRINT Move page: X and Y |
| `z_speed` | S_PRINT Move page: bed |
