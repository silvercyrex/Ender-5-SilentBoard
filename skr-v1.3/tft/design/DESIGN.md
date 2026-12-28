# The touch interface: how it is made

Screen: BTT TFT35-E3 V3.0, 480 x 320. Printers: Ender 5 with SKR Mini E3 V3.0 (built first, branch `skr-mini-e3-v3-tft35-e3-v3`) and with SKR V1.3 + TMC2209 (this branch). This file decides. If the code must differ, change this file in the same commit.

Short names: `E/`, `OPT`, `FUN`, `ENG` and `PI` are papers from the planning. They are not in this repository; what counts from them stands here or in `../docs/PROTOCOL.md`. `R12` = safety rule 12, section 7. Marlin paths are below `Marlin/src/`. Page names in capitals (HOME) are the ids of section 2.

**Data, not prose.** Pages, setting rows and the place of every option stand in `tft/design/pages.py`. `check.py` compares them with `options.json` and with the functions in the built printer firmware, and makes `SettingsTable.inc` and the tables below. `layouts.py` holds x, y, w, h, font and words of the pages with their own drawing, measures them with the real font and draws them (`tft/design/layout/*.png`, list in `layouts.md`). The headers that the packages share are real files in `tft/UI/`. Change these, never the tables. `make.py` joins everything to this file.

**What has been tried:** the check (2.5), every page and every row of the settings with a simulated printer, OctoPrint and Pi (10), and both programs built for the real processors (8.5, 8.8). **Nothing here ran on a printer or a screen.** Section 11 lists what must be tried there.

## 1. Principles

1. **The daily user comes first.** Outside "For the helper": one question per page, at most 3 choices (MORE has 5), at most 25 words (a fault may have 30), no abbreviations except mm and °. No G-code, no "mesh", "offset", "PID".
2. **The helper gets everything**, sorted by what a person wants to do. Each value has a plain name, one line of help, limits, our normal value, and an obvious Save and Undo.
3. **Never "cool" while it is hot or unknown.** "Cool, safe to touch" needs both: nozzle below 50 and bed below 40, from a report not older than 10 s (`printGuardTempIsFresh()`). Unknown reads "Temperature unknown".
4. **One yellow button per page**, at the bottom right. In a question the **safe answer is yellow and right, the dangerous one is left**, red if it destroys or stops something, else plain. This has no exception: "Stop it / Keep printing", "Delete / Keep it", "Change it / Back", "Continue / Back". If the person has asked for the thing and it does no harm (Print, Measure, Turn off), going on is the yellow one. HOME has its yellow card, PRINT and PAUSED have yellow left because Stop always stays at the right, as drawn. Pages without a main action have no yellow button (list in `layouts.py`).
5. **Stop is on every page that can be on top while a print, a job or a wizard runs**, except the pages for the helper and the lists of choices, which close with one tap back. A test looks for it. After "Stop it" the emergency stop appears by itself if the end takes longer than 3 s. It is also the first row of RESTART and on every WORK page.
6. **Tell what happens now and what comes next.** Every wait of more than 2 s has a text and a time or a bar.
7. **Nothing is lost silently.** Changed but not saved values show "Undo" and "Save" in the header of every settings page. Leaving the helper area asks.
8. **Same measures everywhere** (section 4): 480 x 320, 16 px at the sides, 10 px between cards, touch areas at least 56 x 48. The keyboard keys (43 x 51 with 3 px gaps, the gaps count as key) are the only exception, as drawn.
9. **Numbers come from the printer.** The screen never shows its own guess as a printer value. What the printer does not report is pale, shows "-" and "This printer does not report it", and cannot be changed. This is also how one firmware serves both boards.
10. **English only.** The fonts hold all Latin letters for names of files and networks. The language choice of BTT goes.

**Where this design leaves the approved drawings** (all in one place, so nobody is surprised):

| Page | Difference | Why |
| --- | --- | --- |
| WARM | the two bars with "146° of 210°" stay as drawn. The step is a line of text, and "Adjust" is a button with a word | the steps were asked for, a button with only a picture was not understood |
| FIRST | Stop added, the three drawings have no border | the page can stay open for 10 minutes; a border looks like a button |
| PRINT | from 100 minutes on "2:35" stands alone, "hours left" below it | does not fit beside it |
| READY | "about" only at the time of day | does not fit with "12 h 10 min" |
| PAUSED | after 10 minutes another second sentence | the nozzle is off then |
| VIB | "Test again" instead of "Save" | the test saves by itself |
| FILPICK | title "Which one goes in?", "In the printer now" is a field that can be touched | the drawn title is 21 px too wide beside clock and Wi-Fi mark |
| MORE | smaller tiles while a message waits, then the button "1 message, read it" | the person must be able to read it |

## 2. Site map

### 2.1 Pages

Level counts from "For the helper": 1, 2, 3. "While printing: no" means: the page function itself refuses with the notice "Not while printing" and closes (R28, R30). Each page function starts with `if (!uiMayOpen(PAGE_X)) return;`, which knows level, printing rule and the helper question.

| Page | Title | From | Level | Package | While printing | Content |
| --- | --- | --- | --- | --- | --- | --- |
| ASSETS | One thing is missing | - | 0 | P0 | yes | Start without a usable ui.bin |
| CONNECT | Starting | - | 0 | P0 | no | Until the printer answers. After 20 s: what to check |
| HOME | Ready to print | - | 0 | P0 | no | Print, Filament, More, temperatures, "Cool, safe to touch" |
| MORE | More | HOME | 0 | P0 | no | Wi-Fi, Warm up, Brightness, For the helper, Turn off, "1 message, read it" |
| PROMPT | (text of the printer) | - | 0 | P0 | yes | Questions of Marlin and of the file (M0, M600, prompts) |
| PROBLEM | The printer has stopped | - | 0 | P0 | yes | After kill, thermal error or 30 s without an answer in a print |
| MESSAGES | Messages | MORE | 0 | P0 | yes | The last 10 messages. Also a tile in SYSTEM |
| FILES | Sent from the computer | HOME | 0 | P1 | no | Three cards with picture, name, time. Pages, USB stick |
| STICK | On the USB stick | FILES | 0 | P1 | no | The same cards for the stick |
| READY | (name of the file) | FILES | 0 | P1 | no | Large picture, time, filament, "Is the bed empty?" |
| WARM | Starts in about 3 min | READY | 0 | P1 | only then | Steps: warm up, measure, start. Pale picture |
| FIRST | First layer | WARM | 0 | P1 | only then | Three drawings, Closer, Away, Stop, Good |
| PRINT | (name of the file) | WARM | 0 | P1 | only then | Picture filled from below, percent, minutes, ready at |
| ADJUST | Adjust | PRINT | 0 | P1 | only then | Speed, nozzle heat, cooling fan, More, Normal, Stop |
| ADJUST2 | More to adjust | ADJUST | 0 | P1 | only then | Rows, see 3.3 |
| STATUS | What it does now | ADJUST2 | 0 | P1 | yes | Real and wanted heat, fan, speed, flow, height, layer, place. Only to read |
| PART | Leave out a part | ADJUST2 | 0 | P1 | only then | The part being printed now, or a name. Print it again |
| STOPASK | Stop the print? | PRINT | 0 | P1 | only then | Stop it, Keep printing |
| STOPPED | Print stopped | STOPASK | 0 | P1 | no | Stopping (after 3 s with emergency stop), then: let it cool, The bed is empty now |
| PAUSED | Paused | PRINT | 0 | P1 | only then | Go on, Filament, Stop |
| DONE | Your print is ready | PRINT | 0 | P1 | no | Let the bed cool, how long it took, I took it off |
| WARMUP | Warm up | MORE | 0 | P2 | no | One card for each filament, Cool down |
| FILPICK | Which one goes in? | HOME | 0 | P2 | no | Three cards, what is in the printer now, Take it out |
| FILMOVE | (name of the step) | FILPICK | 0 | P2 | only in a pause | Four steps: warm, out, in, colour |
| NETS | Choose your Wi-Fi | MORE | 0 | P5 | no | Networks, up and down, other name |
| PASS | Password for (name) | NETS | 0 | P5 | no | Keyboard |
| JOIN | Connecting | PASS | 0 | P5 | no | Waiting, or what went wrong |
| ONLINE | Connected | MORE | 0 | P5 | no | QR code, address, Other Wi-Fi |
| OFF | Turn off | MORE | 0 | P5 | no | Question, waiting for 50 degrees, You can switch off now |
| BRIGHT | Brightness | MORE | 0 | P4 | yes | Now, when idle |
| HELPER | For the helper | MORE | 0 | P4 | yes | Bed, Nozzle height, Vibration, Move, Heating, Tune heaters, Settings, System |
| BED | Bed | HELPER | 1 | P3 | no | Bed map, Bed screws, Height sensor, Test print, Each point, Stored maps, Map tools, Map settings |
| MAP | Bed map | BED | 2 | P3 | no | 5 x 5 fields, "Flat" or "Not flat", Measure again |
| SCREWS | Bed screws | BED | 2 | P3 | no | Four corners with turns, Measure, With paper |
| SENSOR | Height sensor | BED | 2 | P3 | no | Rows: pin, self test, reset, repeat test, its place |
| MESHTEST | Test print | BED | 2 | P3 | no | Filament, thickness, nozzle size, Start |
| POINTS | Each point | BED | 2 | P3 | no | 10 x 10 fields, arrows, higher, lower, go there |
| SLOTS | Stored maps | BED | 2 | P3 | no | 7 places with name, Load, Store |
| MAPTOOLS | Map tools | BED | 2 | P3 | no | Rows, see 3.3 |
| MAPSET | Map settings | BED | 2 | P3 | no | Use the map, fade height, shift |
| HEIGHT | Nozzle height | HELPER | 1 | P3 | no | The number, Set it with paper, Change the number |
| VIB | Vibration test | HELPER | 1 | P5 | no | Two results, chart, Test again, By hand |
| SHAPE | Vibration by hand | VIB | 2 | P5 | no | Four values, shake left-right, shake front-back |
| MOVE | Move | HELPER | 1 | P2 | no | Arrows, step, home, motors, park, position |
| HEAT | Heating | HELPER | 1 | P2 | no | Chart, nozzle, bed |
| TUNE | Tune heaters | HELPER | 1 | P2 | no | Nozzle, bed, temperature, Start |
| SETTINGS | Settings | HELPER | 1 | P4 | yes | Heat, Filament, Speed, Axes, Motors, Print and pause, Own buttons, Save |
| S_HEAT | Heat | SETTINGS | 2 | P4 | yes | Rows, see 3.2 |
| S_FIL | Filament | SETTINGS | 2 | P4 | yes | Rows, and: Filament kinds, Push or pull, Measure the extruder |
| KINDS | Filament kinds | S_FIL | 3 | P2 | yes | Name, material, words, nozzle, bed, colour of three kinds |
| PUSH | Push or pull | S_FIL | 3 | P2 | no | Length, speed, Push, Pull |
| ESTEPS | Measure the extruder | S_FIL | 3 | P2 | no | Four steps |
| S_SPEED | Speed | SETTINGS | 2 | P4 | yes | Rows, see 3.2 |
| S_AXES | Axes | SETTINGS | 2 | P4 | no | Rows, and: Set zero here, Remember this place |
| S_MOTOR | Motors | SETTINGS | 2 | P4 | no | Rows, and: Check the motor chips, Chip timing |
| CHOP | Chip timing | S_MOTOR | 3 | P4 | no | Rows, see 3.2 |
| S_PRINT | Print and pause | SETTINGS | 2 | P4 | no | Rows, see 3.2 |
| OWN | Own buttons | SETTINGS | 2 | P4 | no | Six buttons, Change |
| SAVE | Save and undo | SETTINGS | 2 | P4 | no | Rows, see 3.3 |
| SYSTEM | System | HELPER | 1 | P4 | yes | About, Counters, Switches, Card, Screen, Messages, Terminal, Restart |
| ABOUT | About | SYSTEM | 2 | P4 | yes | Printer, versions, limits, address |
| STATS | Counters | SYSTEM | 2 | P4 | yes | Prints, hours, filament, Set to zero |
| SWITCHES | Switches | SYSTEM | 2 | P4 | no | Three switches, live |
| CARD | Card slot | SYSTEM | 2 | P4 | no | Files, delete, take out, put in. No printing from it, see 2.2 |
| SCREEN | Screen | SYSTEM | 2 | P4 | yes | Rows, and: Adjust the touch, Cable |
| CABLE | Cable | SCREEN | 3 | P4 | no | Rows for the link to the printer |
| TERMINAL | Terminal | SYSTEM | 2 | P4 | no | Answers, keyboard, Debug |
| RESTART | Stop and restart | SYSTEM | 2 | P4 | yes | Emergency stop first, then the rows of 3.3 |

`STATUS` is new: during a print it is the only place with all real numbers, and it changes nothing. MESSAGES is open to everybody.

In capitals but no pages: EDIT (one value), PAD (number pad), KEYS (keyboard), ASK (question), SHEET (list of choices), WORK (a running job). They are components, section 4.

**The question before the helper area** (at the door of HELPER, and before every page below it, R28): "This part is for your helper." / "Wrong values can damage the printer." Buttons "Continue" (plain, left) and **Back**. The answer counts until HOME, MORE, PRINT, WARM, PAUSED or DONE is on top again (R29). `Maintainer.c` keeps its logic, with these new names.

**From a running print** the helper area is reached by Adjust > More > For the helper. Pages with "yes" work, rows with the flag N are pale.

**Depth.** Longest way: HOME, MORE, HELPER, SETTINGS, S_FIL, ESTEPS, KEYS, ASK = 8. The stack holds 16 (R42).

**Pages open by themselves** in these cases only: PRINT or WARM (a print starts, from any source), PROMPT, PROBLEM, FIRST (once per print), DONE and STOPPED, OFF (while it waits, nothing else opens except a print, R27).

### 2.2 Place of every option that is not a row of a table

| Option | Page | Where | Also on |
| --- | --- | --- | --- |
| nozzle_temp | HEAT | row Nozzle | ADJUST |
| preheat | WARMUP | cards |  |
| cooldown | WARMUP | button Cool down | HEAT |
| pid_tune_nozzle | TUNE | choice Nozzle |  |
| pid_tune_bed | TUNE | choice Bed |  |
| fil_load | FILMOVE | steps 3 and 4 | PAUSED |
| fil_unload | FILMOVE | step 2 | PAUSED |
| fil_change | FILMOVE | all steps. M600 of a file: PROMPT | PAUSED |
| home_all | MOVE | the house in the middle: Everything home |  |
| home_axis | MOVE | the house: Left and right, Front and back, Bed |  |
| move_axis | MOVE | arrows |  |
| motors_off | MOVE | button Motors off |  |
| motors_on | MOVE | the same place, after it: Motors on |  |
| park | MOVE | the house: Park at the back |  |
| mesh_goto | POINTS | behind the point: Go there, To the paper |  |
| speed_pct | ADJUST | row Speed |  |
| pause | PRINT | button Pause | PAUSED |
| stop | STOPASK | button Stop it |  |
| progress | PRINT | percent, minutes |  |
| mesh_measure | MAP | button Measure |  |
| mesh_view | MAP | fields | POINTS |
| mesh_point | POINTS | Lower, Higher |  |
| mesh_slot | SLOTS | rows |  |
| mesh_test | MESHTEST | button Start |  |
| probe_wizard | HEIGHT | button Set it with paper |  |
| screws_paper | SCREWS | button With paper |  |
| screws_probe | SCREWS | button Measure |  |
| resonance_stop | SHAPE | while it shakes: button Stop | VIB |
| stats | STATS | lines |  |
| stats_reset | STATS | button Set to zero |  |
| about | ABOUT | lines |  |
| macro_run | OWN | buttons |  |
| macro_edit | OWN | button Change |  |
| switches | SWITCHES | lines |  |
| debug_flags | TERMINAL | button Debug |  |
| terminal | TERMINAL | page |  |
| bed_temp | HEAT | row Bed | ADJUST2, STATUS |
| position | MOVE | header | STATUS |
| print_time | DONE | line "It took" |  |

Rows with an arrow stand in 3.3.

**Not a menu option** (all five stay possible in TERMINAL):

| Option | Reason |
| --- | --- |
| nozzle_clean | There is no brush. G12 would wipe over the bed from X30 Y30 to X100 Y60 and could hit a print or a clip. Terminal only. Comes back with a brush: one line in OWN buttons |
| mesh_pattern | A test for programmers: G29 Q1 adds 10 mm to points and can press the nozzle into the bed. Terminal only |
| endstops_on | Without effect in normal use, and with the BLTouch it can stop a move in the air. Terminal only |
| card_print | A print from the card inside the printer has no protection by the screen: today it is refused, and the rules R1 to R20 (stop that always ends, pause, dead line, one print at a time) are not made for it. The Wi-Fi link would report "free". The card can be read, deleted and taken out; to print, copy the file to the USB stick or send it by Wi-Fi. TERMINAL keeps M23 and M24 |
| end_loops | M808 K ends repeats of a file on that card only (feature/repeat.cpp goes back in the open file of the card), so without printing from it there is nothing to end. Terminal only |

The 21 entries `not_a_menu_option` of `options.json` (moves inside files, line numbers, answers to prompts...) keep the reasons given there.

**Switched off in Marlin, and what this design does:**

| Option | Decision |
| --- | --- |
| Case fan `M710`, homing speed `M210` | **Switched on** in `marlin/changes.txt`. Rows in S_HEAT and S_SPEED |
| Bed screw helper `G35` | Stays off. The screen measures with `G30` and does the sum itself, so the thread and the direction can be corrected on the screen, and it works on every board |
| Own buttons in the printer `M810` to `M814` kept in EEPROM | Stays off. The screen keeps the buttons with their names. `M810` works in TERMINAL |
| Quiet until this speed, motor chip watch, belt play, twisted X rail, homing strength, zigzag limit | Stay off (`on-optional` in `OPT`). They change how every print behaves or can stop one, and need tests on the real printer first. Each would be a few rows in `pages.py` later, no new code |
| All others | Off for the reasons in `OPT`: no hardware, or replaced by a page of this screen |

### 2.3 Values of the screen that go, and why

Every key of `config.ini` has a row (`@` in 3.2) or stands here. `check.py` reads the file and stops if one is missing.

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

### 2.4 The letters behind the commands

`check.py` also compares the letters that Marlin's functions read (taken from the source after the preprocessor, kept in `letters.json`, 215 letters of the 99 functions that have a place; `M1004`, B H S, is read in `ubl.cpp` and not sent by the screen) with the rows and with this table. A letter without a place needs a reason. "TERMINAL" means: it works there and only there.

| Code | Letters |
| --- | --- |
| `G26` | B: bed of the chosen kind; H: nozzle of the chosen kind; L: MESHTEST Thickness; S: MESHTEST Nozzle size; C: order of the circles, no use; D: would print without the map; F: filament 1.75, from M200; K: heaters are switched off by the screen; O: drop at the start: Marlin value 0.3 mm; P: fixed 5 mm at the start; Q: retraction: Marlin value; R: fixed: all circles; U: start in random order, no use; X: start point, no use; Y: start point, no use |
| `G27` | P: fixed 2: lifts, then goes to the back. The other ways differ only in the height |
| `G28` | axes: MOVE; H: position report for a host; L: map on or off afterwards: MAPSET; O: "only if needed", used by the jobs; R: lift before: Marlin value is the safe one |
| `G29` | A: MAPSET Use the bed map; C: Measure missing points, Centre the map, Shift; D: switch off: M420 S0 in MAPSET; E: pin in after every point: slower, no use; F: M420 Z in MAPSET; I: delete points: POINTS, M421 N; J: Quick check, 2 to 9 or three points; L: SLOTS; N: three point version of J: choice "3 points"; P: all steps of 6.2. P2 and P4 need the knob of a Marlin display: "To the paper" in POINTS does the same; Q: mesh_pattern, not shown; R: P4 only; S: SLOTS; T: reading the map; U: Measure edges first; V: more text, TERMINAL; X: start point of P1, no use; Y: start point of P1, no use |
| `G30` | X: SCREWS corners; Y: SCREWS corners; E: pin stays in between: Marlin value |
| `G42` | I: POINTS; J: POINTS; F: fixed 100 mm/s; P: aims with the sensor instead of the nozzle, no use |
| `G60` | S: one place, number 0; D: S_AXES Forget it; Q: older form of G61 |
| `G61` | axes: all axes but the filament; S: one place, number 0; F: fixed 50 mm/s |
| `M17` | axes: all at once, MOVE |
| `M18` | axes: all at once, MOVE; S: S_AXES Motors off after |
| `M84` | axes: all at once, MOVE; S: S_AXES Motors off after |
| `M20` | L: long names, used by CARD |
| `M27` | S: reports of a print from the card, not shown; C: the same |
| `M32` | P: not shown, card_print; S: not shown, card_print |
| `M48` | P: SENSOR Repeat test, 4 to 50; X: middle of the bed; Y: middle of the bed; V: text for the bar; L: moves between the taps, TERMINAL; S: moves between the taps, TERMINAL; E: pin in after each tap, TERMINAL |
| `M73` | P: comes from the file; R: comes from the file |
| `M78` | S: STATS Set to zero |
| `M104` | S: HEAT, ADJUST, WARMUP; R: as S, waits; B: ADJUST2 Hotter when fast; F: ADJUST2 Hotter when fast. The stored S, B and F of M503 are only the start values for files that send "M104 F" alone: TERMINAL |
| `M106` | A: preset number, no use; P: one fan, number 0; S: S_HEAT Cooling fan |
| `M107` | P: one fan, number 0 |
| `M109` | S: the screen waits itself, 6; R: the same |
| `M111` | S: TERMINAL Debug |
| `M114` | D: TERMINAL; E: TERMINAL |
| `M122` | axes: all four at once; I: TERMINAL; V: TERMINAL |
| `M125` | L: the screen does the pause itself, S_PRINT; X: S_PRINT; Y: S_PRINT; Z: S_PRINT |
| `M140` | S: HEAT; R: as S |
| `M190` | S: the screen waits itself, 6; R: the same |
| `M154` | S: reports are switched by the screen |
| `M155` | S: reports are switched by the screen |
| `M200` | T: Only one nozzle: always 0 |
| `M201` | T: Only one nozzle: always 0 |
| `M203` | T: Only one nozzle: always 0 |
| `M204` | S: old form of P and T |
| `M207` | W: second nozzle only |
| `M208` | W: second nozzle only; R: second nozzle only |
| `M220` | S: ADJUST Speed; B: remember the speed, used by files; R: the same |
| `M221` | S: ADJUST2 Plastic flow |
| `M280` | P: one servo, number 0; S: SENSOR: 60, 120, 130, 140, 150, 160. 10 and 90 are Pin out, Pin in |
| `M290` | X: only Z is moved; Z: FIRST; S: old form of Z; P: HEIGHT with P0; R: sum back to 0: HEIGHT does it with G28 |
| `M302` | P: would allow cold pushing without a limit: not offered, the motor grinds the plastic. TERMINAL |
| `M303` | E: TUNE Nozzle, Bed; S: TUNE At; C: fixed 5 rounds; U: always kept or thrown away afterwards |
| `M401` | R: pin stays out |
| `M402` | R: pin stays in |
| `M420` | L: SLOTS; C: MAPTOOLS Centre the map; T: reading; V: reading |
| `M421` | I: POINTS; J: POINTS; Q: POINTS Lower, Higher; Z: POINTS Set to a number; N: POINTS Delete this point; C: nearest point: the screen knows the point |
| `M486` | A: names from the file, PART; C: PART The one it prints now; P: PART; U: PART Print it again; S: comes from the file; T: comes from the file |
| `M495` | axes: SHAPE, one at a time; A: SHAPE Strength; C: SHAPE Hold each tone; F: SHAPE From; T: SHAPE Up to; O: SHAPE Time for an octave; G: time ruler in the air for a print-like test, TERMINAL; S: starts it |
| `M503` | S: without the notes, 6.9 |
| `M600` | axes: S_PRINT place; B: beeps; E: S_PRINT; L: S_FIL Load length; U: S_FIL Unload length; R: heat to go on: the print has it; X: S_PRINT; Y: S_PRINT; Z: S_PRINT |
| `M603` | T: Only one nozzle: always 0 |
| `M701` | L: S_FIL Load length; Z: not used, 6.5 |
| `M702` | U: S_FIL Unload length; Z: not used, 6.5 |
| `M852` | J: only with a full skew table; K: only with a full skew table; S: old form of I |
| `M710` | R: back to the fixed values: Factory values |
| `M876` | S: PROMPT |
| `M997` | S: one board |
| `M999` | S: S1 keeps the lines that wait, else the printer asks for them again |

### 2.5 Output of the check

`py/python.exe tft/design/check.py`:

```
options in options.json            117
  as rows of the settings table    38  (78 rows, one for each axis or part)
  as a row with an arrow           35  (48 rows)
  as a button, line or page        39
  not shown, with a reason         5  (nozzle_clean, mesh_pattern, endstops_on, card_print, end_loops)
options switched on by this design 2  (m710, m210), 7 rows
values of the screen itself        39 rows
pages 68, deepest level 3, tiles: HELPER 8, BED 8, SETTINGS 8, SYSTEM 8
G and M functions in firmware.elf  125: with a place 101, with a reason 24, lost 0
letters read by those functions    223: 158 with a place or reason in PARAMS, the others in rows
keys of config.ini                 126: 25 as rows, 101 with a place or reason in KEYS
pages of rows: ADJUST2 2, BRIGHT 1, SENSOR 3, MAPTOOLS 2, MAPSET 1, HEIGHT 1, SHAPE 2, S_HEAT 5, S_FIL 4, S_SPEED 5, S_AXES 4, S_MOTOR 3, CHOP 4, S_PRINT 4, SAVE 2, CARD 1, SCREEN 4, CABLE 2, RESTART 2
layouts: 80 drawings of 32 pages, 679 texts and buttons, problems 0
per page: PRINT 2, ADJUST 1, ADJUST2 4, STOPASK 1, DONE 1, WARMUP 2, FILMOVE 3, MAP 2, SCREWS 2, SENSOR 5, MESHTEST 1, POINTS 2, SLOTS 1, MAPTOOLS 7, MAPSET 3, HEIGHT 2, SHAPE 5, MOVE 7, HEAT 2, TUNE 2, S_HEAT 7, S_FIL 9, S_SPEED 9, S_AXES 8, S_MOTOR 3, CHOP 1, OWN 2, SAVE 5, ABOUT 1, STATS 2, SWITCHES 1, CARD 3, TERMINAL 2, RESTART 6
problems 0
```

It stops with an error if: an option has no page or two; an axis has no row; a limit is wider than in `options.json`, or a normal value differs; the case fan could stand still (N8), `M86 E` is not locked at 0, homing Z is above 4 mm/s, a zero shift lets the head reach the frame; a letter of a command or a key of `config.ini` has neither place nor reason; an option that needs a question has none, or one that must not change while printing is not locked; a row would send `M104`, `M109`, `M140`, `M190`, `M112` or `M997`; a hub has more than 8 tiles or a page is deeper than level 3; a text, button, tile, title or usual name is wider than its place, two touch areas lie over each other or are smaller than 56 x 48, a page has the wrong number of yellow buttons or no Stop (all measured with the real font); a G or M function in `firmware.elf` has neither a page nor a reason.

## 3. Settings from one table

### 3.1 The row

```c
typedef struct { const char * name, * code; int16_t min, max, step, def; uint8_t unit, scale, flags, page; } UI_ROW;  // 20 bytes
```

- `code`: the last letter is the value, the text before it is how the printer's line begins. `"M203 X"` reads ` X500.0000` from a line that begins with `M203`, and sends `M203 X500`. `"M593 X F"` begins with `M593 X`, letter `F`.
- `=` in front: needs its own reader or command (`M569`, `M919`, `M302`, `M84`, `M85`, fan, shift). `@`: a value of the screen, no printer.
- Values are whole numbers: shown value x 10^decimals. No float.
- `scale`: decimals (low 4 bits) and factor (high 4 bits): 1, 60 (shown mm/s or minutes, sent mm/min or seconds), 1000 (ms to µs), 100 % = 255.
- Flags: **C** asks before it is sent. **N** pale while something prints. **G** the printer needs all values of this line together (`M200`, `M919`). **X** "Only change this if you know why." **L** shown, never sent. **Z** 0 is allowed besides the range: "0 or 20 to 100". Plus goes from 0 to 20, minus from 20 to 0, the number pad refuses 0.5 to 19.5. **B** (not in the tables) begins a new page of the list.
- `uiAllowed(row, value)` is the only gate: editor, number pad and the copy from the stick ask it.
- The help line and the usual name ("Junction deviation, M205 J") are not in the program. `check.py` writes them into `ui.bin` (8.3), read with `uiHelp()` and `uiUsual()`. Without `ui.bin` they are missing, the rest works. `UI_HELP_ID` is a checksum over page, code, name, help and usual name of all rows **in their order** and is part of `UI_ASSET_IDS`: a `ui.bin` with two rows swapped does not fit any more, and ASSETS says so.

### 3.2 The rows

Order: the rows with an arrow first (3.3), then what people change, then the values that belong together on one page of four, and flag X last. No list has more than 5 pages; between the arrows stands "2 of 5".

**BRIGHT, "Brightness"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Now |  | `lcd_brightness` | % | 10 to 100, 10 | 70 | - |  |
| When idle | Stays bright during a question | `lcd_idle_brightness` | % | 10 to 100, 10 | 40 | - |  |

**SENSOR, "Height sensor"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Sensor place X | From the nozzle. Minus is left | `M851 X` | mm | -60 to 60, 0.5 | -42 | CN | probe_xy |
| Sensor place Y | From the nozzle. Minus is front | `M851 Y` | mm | -60 to 60, 0.5 | -5 | CN | probe_xy |

**MAPSET, "Map settings"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Use the bed map | Homing switches it on again | `M420 S` |  | off / on | off | N | mesh_on |
| Fades out until | From this height no correction. 0: never | `M420 Z` | mm | 0 to 30, 1 | 10 | N | fade_height |
| Shift the whole map | Plus: nozzle further from the bed | `G29 P6 C` | mm | -0.5 to 0.5, 0.01 | 0 | CN | mesh_shift |
| Map on at the start | Switched on when the screen connects | `auto_load_leveling` |  | off / on | off | - |  |

**HEIGHT, "Nozzle height"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Nozzle height | More minus: nozzle closer to the bed | `M851 Z` | mm | -4 to 0, 0.01 | -2.1 | CN | probe_z |

**SHAPE, "Vibration by hand"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Calm X | Left and right. 0 is off | `M593 X F` | Hz | 0 or 20 to 100, 0.5 | 0 | NZ | shaper_x |
| Calm Y | Front and back. 0 is off | `M593 Y F` | Hz | 0 or 20 to 100, 0.5 | 0 | NZ | shaper_y |
| Damping X | Leave it if you did not measure | `M593 X D` |  | 0 to 0.5, 0.01 | 0.15 | NX | shaper_damp |
| Damping Y | Leave it if you did not measure | `M593 Y D` |  | 0 to 0.5, 0.01 | 0.15 | NX | shaper_damp |

**S_HEAT, "Heat"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Cooling fan | Air on the plastic | `M106 S` % | % | 0 to 100, 5 | 0 | - | part_fan |
| Case fan | Cools the motor chips while motors run | `M710 S` % | % | 50 to 100, 5 | 100 | - | m710 |
| Case fan at rest | When all motors are off | `M710 I` % | % | 0 to 100, 5 | 0 | - | m710 |
| Case fan runs on | After the last movement | `M710 D` | s | 10 to 600, 10 | 60 | - | m710 |
| Case fan by itself | Off could overheat the motor chips | `M710 A` |  | - | on | L | m710 |
| Coldest for pushing | The motor grinds the plastic if it is colder | `M302 S` | ° | 170 to 200, 5 | 170 | CNX | cold_extrude |
| Forgotten heat after | Then the nozzle goes off. 0 is never | `M86 S` x60 | min | 0 to 30, 1 | 10 | C | idle_time |
| Forgotten: only above | A colder nozzle does not count | `M86 T` | ° | 50 to 170, 5 | 100 | C | idle_temps |
| Forgotten: bed to | Keeps a paused print stuck | `M86 B` | ° | 0 to 80, 5 | 60 | C | idle_temps |
| Forgotten: nozzle to | Always 0, else the bed never goes off | `M86 E` | ° | - | 0 | L | idle_temps |
| Nozzle P | How strongly the nozzle heater reacts | `M301 P` |  | 1 to 200, 0.1 | 21.73 | CNX | pid_nozzle |
| Nozzle I | How it corrects a lasting error | `M301 I` |  | 0.01 to 50, 0.01 | 1.54 | CNX | pid_nozzle |
| Nozzle D | How it brakes before the goal | `M301 D` |  | 0 to 1000, 1 | 76.6 | CNX | pid_nozzle |
| Bed P | How strongly the bed heater reacts | `M304 P` |  | 1 to 1000, 1 | 462.1 | CNX | pid_bed |
| Bed I | How it corrects a lasting error | `M304 I` |  | 0.1 to 500, 0.1 | 85.5 | CNX | pid_bed |
| Bed D | How it brakes before the goal | `M304 D` |  | 0 to 5000, 1 | 625 | CNX | pid_bed |

**S_FIL, "Filament"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Pressure advance | Sharper corners. 0 is off | `M900 K` |  | 0 to 2, 0.01 | 0 | - | advance_k |
| Load length | How far new filament goes in fast | `M603 L` | mm | 0 to 200, 5 | 50 | - | fil_load_len |
| Unload length | How far old filament comes out | `M603 U` | mm | 0 to 200, 5 | 100 | - | fil_unload_len |
| Filament thickness | Almost always 1.75 | `M200 D` | mm | 1.6 to 1.9, 0.01 | 1.75 | GN | fil_diameter |
| Retract length | For files with printer retraction | `M207 S` | mm | 0 to 5, 0.1 | 1 | N | fw_retract |
| Retract speed | How fast it pulls back | `M207 F` x60 | mm/s | 10 to 60, 1 | 45 | N | fw_retract |
| Lift while retracted | Nozzle goes up a little | `M207 Z` | mm | 0 to 2, 0.1 | 0 | N | fw_retract |
| Extra after retract | A little more or less plastic | `M208 S` | mm | -0.5 to 0.5, 0.01 | 0 | N | fw_recover |
| Speed after retract | How fast it pushes again | `M208 F` x60 | mm/s | 5 to 60, 1 | 8 | N | fw_recover |
| Files count volume | Only for files made that way | `M200 S` |  | off / on | off | GNX | volumetric |

**S_SPEED, "Speed"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Print acceleration | Top acceleration limits it. Files set it too | `M204 P` | mm/s² | 100 to 6000, 100 | 500 | - | accel_print |
| Travel acceleration | Top acceleration limits it. Files set it too | `M204 T` | mm/s² | 100 to 6000, 100 | 500 | - | accel_travel |
| Retract acceleration | For pulling the filament back | `M204 R` | mm/s² | 100 to 5000, 100 | 500 | - | accel_retract |
| Corner limit | Higher is faster, with more shaking | `M205 J` | mm | 0.01 to 0.3, 0.01 | 0.08 | - | junction_dev |
| Top speed X | Left and right | `M203 X` | mm/s | 50 to 600, 10 | 500 | N | max_speed |
| Top speed Y | Front and back | `M203 Y` | mm/s | 50 to 600, 10 | 500 | N | max_speed |
| Top speed Z | Bed up and down | `M203 Z` | mm/s | 1 to 10, 0.5 | 5 | N | max_speed |
| Top speed filament |  | `M203 E` | mm/s | 5 to 50, 1 | 25 | N | max_speed |
| Top acceleration X | No file can go above it | `M201 X` | mm/s² | 100 to 6000, 100 | 500 | N | max_accel |
| Top acceleration Y | No file can go above it | `M201 Y` | mm/s² | 100 to 6000, 100 | 500 | N | max_accel |
| Top acceleration Z | No file can go above it | `M201 Z` | mm/s² | 10 to 200, 10 | 100 | N | max_accel |
| Top accel. filament | No file can go above it | `M201 E` | mm/s² | 100 to 20000, 100 | 5000 | N | max_accel |
| Homing speed X | How fast it goes to the switch | `M210 X` x60 | mm/s | 10 to 50, 1 | 20 | N | m210 |
| Homing speed Y | How fast it goes to the switch | `M210 Y` x60 | mm/s | 10 to 50, 1 | 20 | N | m210 |
| Homing speed Z | Faster can press the nozzle into the bed | `M210 Z` x60 | mm/s | 2 to 4, 1 | 4 | CNX | m210 |
| Lowest print speed | 0 is no limit | `M205 S` | mm/s | 0 to 10, 1 | 0 | X | min_speeds |
| Lowest travel speed | 0 is no limit | `M205 T` | mm/s | 0 to 10, 1 | 0 | X | min_speeds |
| Shortest move | Slows down very short moves | `M205 B` x1000 | ms | 0 to 50, 1 | 20 | X | min_segment |

**S_AXES, "Axes"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Zero shift X | Small only: the edges stay as they are | `M206 X` | mm | -2 to 0.5, 0.1 | 0 | CN | home_offset |
| Zero shift Y | Small only: the edges stay as they are | `M206 Y` | mm | -2 to 2, 0.1 | 0 | CN | home_offset |
| Motors off after | After the last movement. 0 is never | `M84 S` | s | 0 to 3600, 30 | 120 | N | motor_timeout |
| Stop if forgotten | The printer halts. Then switch off and on | `M85 S` x60 | min | 0 or 30 to 120, 5 | 0 | CNXZ | kill_timeout |
| Steps X | For 1 mm. Changes the size of prints | `M92 X` |  | 40 to 200, 0.01 | 80 | CNX | steps |
| Steps Y | For 1 mm. Changes the size of prints | `M92 Y` |  | 40 to 200, 0.01 | 80 | CNX | steps |
| Steps Z | For 1 mm. Changes the height of prints | `M92 Z` |  | 200 to 1600, 0.1 | 800 | CNX | steps |
| Steps filament | Use "Measure the extruder" for this | `M92 E` |  | 50 to 1000, 0.1 | 93 | CN | steps |
| Square correction | Only if square parts come out slanted | `M852 I` |  | -0.05 to 0.05, 0.0001 | 0 | NX | skew |
| Zero shift Z | Better use "Nozzle height" | `M206 Z` | mm | -2 to 2, 0.05 | 0 | CNX | home_offset |
| Stop at the edges | On again when you leave these pages | `M211 S` |  | off / on | on | CNX | soft_limits |

**S_MOTOR, "Motors"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Strength X | Too much makes motor and chip hot | `M906 X` | mA | 300 to 800, 10 | 580 | CN | motor_current |
| Strength Y | Too much makes motor and chip hot | `M906 Y` | mA | 300 to 800, 10 | 650 | CN | motor_current |
| Strength Z | Too much makes motor and chip hot | `M906 Z` | mA | 300 to 800, 10 | 580 | CN | motor_current |
| Strength filament | Too much makes motor and chip hot | `M906 E` | mA | 300 to 800, 10 | 650 | CN | motor_current |
| Quiet X | Off: louder, a little stronger | `M569 S{v} X` |  | off / on | on | N | stealthchop |
| Quiet Y | Off: louder, a little stronger | `M569 S{v} Y` |  | off / on | on | N | stealthchop |
| Quiet Z | Off: louder, a little stronger | `M569 S{v} Z` |  | off / on | on | N | stealthchop |
| Quiet filament | On can lose steps with pressure advance | `M569 S{v} E` |  | off / on | off | NX | stealthchop |

**CHOP, "Chip timing"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| X off time | Lost when the printer is switched off | `M919 O{v} .. X` |  | 1 to 15, 1 | 4 | CNGX | chopper |
| X end | Lost when the printer is switched off | `M919 P{v} .. X` |  | -3 to 12, 1 | 2 | CNGX | chopper |
| X start | Lost when the printer is switched off | `M919 S{v} .. X` |  | 1 to 8, 1 | 1 | CNGX | chopper |
| Y off time | Lost when the printer is switched off | `M919 O{v} .. Y` |  | 1 to 15, 1 | 4 | CNGX | chopper |
| Y end | Lost when the printer is switched off | `M919 P{v} .. Y` |  | -3 to 12, 1 | 2 | CNGX | chopper |
| Y start | Lost when the printer is switched off | `M919 S{v} .. Y` |  | 1 to 8, 1 | 1 | CNGX | chopper |
| Z off time | Lost when the printer is switched off | `M919 O{v} .. Z` |  | 1 to 15, 1 | 4 | CNGX | chopper |
| Z end | Lost when the printer is switched off | `M919 P{v} .. Z` |  | -3 to 12, 1 | 2 | CNGX | chopper |
| Z start | Lost when the printer is switched off | `M919 S{v} .. Z` |  | 1 to 8, 1 | 1 | CNGX | chopper |
| Filament off time | Lost when the printer is switched off | `M919 O{v} .. E` |  | 1 to 15, 1 | 4 | CNGX | chopper |
| Filament end | Lost when the printer is switched off | `M919 P{v} .. E` |  | -3 to 12, 1 | 2 | CNGX | chopper |
| Filament start | Lost when the printer is switched off | `M919 S{v} .. E` |  | 1 to 8, 1 | 1 | CNGX | chopper |

**S_PRINT, "Print and pause"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Pause: pull back | So it does not drip | `pause_retract_len` | mm | 0 to 5, 0.5 | 2 | - |  |
| Pause: push after | Fills the nozzle again | `resume_purge_len` | mm | 0 to 20, 1 | 6 | - |  |
| Pause: lift | The bed goes down by this | `pause_z_raise` | mm | 5 to 50, 5 | 10 | - |  |
| Pause: push speed |  | `pause_feed_e` x60 | mm/s | 1 to 10, 1 | 5 | - |  |
| Pause: place X | Below 26 the sensor hits the frame | `pause_pos_x` | mm | 26 to 240, 1 | 26 | - |  |
| Pause: place Y |  | `pause_pos_y` | mm | 0 to 230, 5 | 220 | - |  |
| Pause: head speed |  | `pause_feed_xy` x60 | mm/s | 20 to 150, 10 | 100 | - |  |
| Pause: bed speed |  | `pause_feed_z` x60 | mm/s | 1 to 10, 1 | 5 | - |  |
| Move page: X and Y | Speed of the arrows | `speed_xy` x60 | mm/s | 5 to 100, 5 | 50 | - |  |
| Move page: bed | Speed of the arrows | `speed_z` x60 | mm/s | 1 to 10, 1 | 5 | - |  |
| Coldest for filament | Below this the screen does not push | `min_ext_temp` | ° | 180 to 220, 5 | 180 | - |  |
| Minutes left from | The file, or guessed from what is done | `prog_source` |  | file, guess | guess | - |  |
| Before a print | Homes left, right, front and back | `start_gcode` | locked | - | - | L |  |
| After Stop | Heaters off, then park | `cancel_gcode` | locked | - | - | L |  |
| Heat limits | Nozzle 240°, bed 115° | `max_temp` | locked | - | - | L |  |
| Print space | X 16 to 240, Y 0 to 230, Z 0 to 300 | `machine_size` | locked | - | - | L |  |

**SCREEN, "Screen"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Goes dim after |  | `lcd_idle_time` |  | off, 5 s, 10 s, 30 s, 1 min, 2 min, 5 min, 10 min | 2 min | - |  |
| First touch only wakes | Avoids presses by mistake | `lcd_lock_on_idle` |  | off / on | off | - |  |
| Colours |  | `theme` |  | dark, light | dark | - |  |
| Light of the knob |  | `knob_led_color` |  | off, white, red, orange, yellow, green, blue, indigo, violet | off | - |  |
| Click sound | When you touch a button | `touch_sound` |  | off / on | on | - |  |
| Message sound |  | `toast_sound` |  | off / on | on | - |  |
| Warning sound | Better leave it on | `alert_sound` |  | off / on | on | - |  |
| Warm and cold sound | When nozzle or bed is ready | `heater_sound` |  | off / on | on | - |  |
| Printer texts | Show short notes of the printer | `ack_notification` |  | off / on | on | - |  |
| Files on the stick |  | `files_sort_by` |  | newest, oldest, A to Z, Z to A | newest | - |  |
| Show .gcode | At the end of the names | `filename_extension` |  | off / on | on | - |  |
| Upside down | Then adjust the touch again | `rotated_ui` |  | off / on | off | CN |  |

**CABLE, "Cable"**

| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Many lines at once | Needs a printer that counts free places | `advanced_ok` |  | off / on | off | X |  |
| Lines at once |  | `tx_slots` |  | 1 to 16, 1 | 2 | X |  |
| Rest between lines |  | `tx_delay` | ms | 0 to 50, 1 | 0 | X |  |
| Read ahead |  | `tx_prefetch` |  | off / on | off | X |  |
| Read notes in files | For time and filament from the stick | `file_comment_parsing` |  | off / on | on | X |  |
| Show ok lines | In Terminal, also the regular heat reports | `terminal_ack` |  | off / on | off | - |  |
| Speed, ports | 115200, printer 1, Pi 3 | `ports` | locked | - | - | L |  |

Notes on the limits, all checked in Marlin's source:

- **Zero shift** (`M206 X Y`): after homing the place is `base_home_pos + home_offset` (`module/motion.cpp:2982`), but the soft limits do not move with it. With +1 the head could go to 15, where it touches the frame. So X only from -2 to +0.5, Y from -2 to +2. `check.py` tests the sum with the limits.
- **Case fan:** `controllerfan.cpp` uses only "at rest" when A is 0. So A is locked at 1 and shown. If somebody has switched it off in the TERMINAL, the row shows "off" in C_HOT.
- **Forgotten: nozzle to** is locked at 0: in `hotend_idle.cpp` a target above 0 clears the timer that switches the bed off after 2 hours (added by our own `marlin.patch`).
- **Homing speed Z** at most 4 mm/s: this is also the first approach of the sensor. More only after it was tried on the printer.
- **Stop if forgotten** (`M85`) ends in `kill()` (`MarlinCore.cpp:474`), also in a pause. The question says: "The printer halts and must be switched off and on, in a pause too." The screen sends `M85 S0` when a wizard, a pause or an own print begins and the wanted value again at the end.
- **Motors off after:** kept in the store of the screen. `PrintGuard.c` has 120 s in two places today and takes `uiMotorSeconds()` instead. Sent after each connection when nothing prints.
- **Stop at the edges:** `M211 S1` is sent when the helper area closes (R29) and before every start of a print from this screen. While it is off, all headers of the helper pages show "Edges off" in C_HOT instead of the clock.

### 3.3 Rows with an arrow

Name and help are measured like the others. Flags as above.

| Page | Row | Help | Does | Flags | Option |
| --- | --- | --- | --- | --- | --- |
| S_FIL | Filament kinds | Names, heat and colour | opens KINDS | - | preheat_edit |
| S_FIL | Push or pull | - | opens PUSH | N | extrude |
| S_FIL | Measure the extruder | Finds the steps for the filament | opens ESTEPS (M92 E) | N | - |
| S_AXES | Set zero here | At most 2 mm from the old one | M428, then M206 is read and checked, 3.6 | CN | home_offset_here |
| S_AXES | Remember this place | Remember, go back, forget | SHEET: G60 S0. G61 S0 F3000 (asks, homed only). G60 D0 | N | save_place |
| S_MOTOR | Check the motor chips | - | M122, "OK" or "No answer", Details | N | driver_check |
| S_MOTOR | Chip timing | For people who tune motor chips | opens CHOP | N | - |
| SENSOR | Pin out | The small pin comes out | M401 R1 | N | probe_out |
| SENSOR | Pin in | - | M402 R1 | N | probe_in |
| SENSOR | Self test | The pin moves until you stop it | M280 P0 S120, end: M280 P0 S160 | N | bltouch_cmds |
| SENSOR | Reset | When its light blinks | M280 P0 S160 | N | - |
| SENSOR | More sensor modes | For another make of sensor | SHEET: M280 P0 S60, S130, S140, S150 (the last three ask) | NC | - |
| SENSOR | Repeat test | Taps one place, shows the spread | 6.8 | N | probe_test |
| SHAPE | Shake left and right | Takes 3 minutes and is loud | M495 X, 6.7 | CN | resonance_test |
| SHAPE | Shake front and back | Takes 3 minutes and is loud | M495 Y, 6.7 | CN | - |
| SCREEN | Adjust the touch | Press three points | BTT touch calibration | N | - |
| SCREEN | Cable | How it talks to the printer | opens CABLE | N | - |
| SCREEN | Our normal values | Sets all values of the screen back | all rows with @ and the prefs of 8.4 | CN | - |
| MAPTOOLS | Quick check | Taps a few places, tilts the map | G29 J<n>, n is asked: 2 to 9 on a side, or 0 for three points | CN | mesh_tilt |
| MAPTOOLS | Measure without watching | It saves, and the heat goes off | 6.2, the steps of Measure again, never M1004 | CN | mesh_wizard |
| MAPTOOLS | Measure missing points | Only the points without a value | G29 P1 C | CN | mesh_continue |
| MAPTOOLS | Measure edges first | The same map, other order | G29 P1 U | CN | mesh_edges |
| MAPTOOLS | Fill the gaps | Works them out from the others | G29 P3 | N | mesh_fill |
| MAPTOOLS | Centre the map | Keeps the shape, sets the middle to 0 | G29 P5 C0 | CN | mesh_center |
| MAPTOOLS | Delete the map | The stored copy stays until you save | G29 P0 | CN | mesh_delete |
| ADJUST2 | Bed heat | Real and wanted heat of the bed | EDIT with "now 60°", M140 S | - | - |
| ADJUST2 | Plastic flow | More or less plastic, 100 % is normal | EDIT 75 to 125, M221 S | - | flow_pct |
| ADJUST2 | First layer height | Moves the nozzle closer or away now | opens FIRST, M290 Z | - | babystep |
| ADJUST2 | Hotter when fast | More heat when much plastic flows | SHEET off, 10°, 20°, 5.8 | - | autotemp |
| ADJUST2 | Leave out a part | When one of several went wrong | opens PART | - | cancel_object |
| ADJUST2 | What it does now | All numbers of this print | opens STATUS | - | - |
| ADJUST2 | For the helper | Settings | opens HELPER | - | - |
| SAVE | Save now | Keeps your changes in the printer | M500, 3.6 | N | save |
| SAVE | Undo my changes | Back to what was saved last | M501, 3.6 | CN | load |
| SAVE | Copy to the stick | For after an update | 6.9 | N | - |
| SAVE | Load from the stick | Asks before it starts | 6.9 | CN | - |
| SAVE | Factory values | Height and map are kept | M502 with repairs, 6.9 | CN | factory |
| SAVE | Show all values | - | M503 | N | show_all |
| SAVE | Check the memory | - | M504 | N | eeprom_check |
| RESTART | Emergency stop | All off at once. Then switch it off | M112 | C | emergency |
| RESTART | Skip the waiting | Goes on without the heat | M108 | C | skip_wait |
| RESTART | Stop all moves | The head stops where it is | M410, refused while it homes, 4.11 | CN | quickstop |
| RESTART | Everything off | Heaters, fan and motors | M81, M104 S0, M140 S0, M107, M84 | CN | all_off |
| RESTART | Go on after an error | Only if the reason is gone | M999 S1 | CN | recover |
| RESTART | Restart the printer board | Like off and on | M997 | CN | fw_update |
| CARD | Files on the card | Look and delete. To print, use a stick | M20 L as SHEET, one of them: M30 (asks) | N | card_list card_delete |
| CARD | Take the card out | - | M22 | N | card_mount |
| CARD | Card is in again | - | M21 | N | - |

### 3.4 Reading

`ui_printer.c` gets **every** line of the printer: one call `uiPrinterLine(ack_cache)` at the top of `parseAck()` in `API/Mainboard_AckHandler.c`, before BTT looks at it. It only looks; BTT gets the line too.

1. A settings page opens: `uiRead(page)` sends one `M503`. The other rows need their own question: S_AXES also asks `M85` and `M211`, S_HEAT `M302`, CHOP `M919`. Then `M118 P1 ui <n>`; when the line `ui <n>` comes back, all answers are there. `n` counts 1 to 255, so an old answer is never taken for the new one. The page is painted after the end mark, not between two lines.
2. **Waiting.** Values show "..." and cannot be opened. The time runs **only while the printer is quiet**: a line `busy:` (every 2 s, `HOST_KEEPALIVE`), a command of ours in front of the question, or a line of another command sets it back. While it is busy the page says "The printer is busy, please wait" (`UI_READ_WAITS`). After 10 s of silence: "No answer from the printer" with "Try again".
3. **One reading at a time.** While the mark of the last one is still open, "Try again" only waits on, it sends nothing. When the page closes (`uiReadEnd()`), nothing more is asked; lines that still come are taken into the values without painting.
4. Everything goes out through `uiSend()`, which uses `storeCmd()`: if BTT's queue of 20 is full, it returns `UI_FULL` and the notice "The printer is busy. Try again." appears. Nothing is dropped silently and nothing waits inside a page.
5. A row without a value after the end mark: pale, "-", "This printer does not report it".
6. After a change only that code is asked, without values (`M203`). `M906`, `M569` and `M420` answer in another form when asked alone, so `M503` is sent for them. `M900` alone answers `Advance K=`, the reader knows it.
7. The value on the page is always what the printer answered. If it differs from what was sent, notice "The printer kept <value>".
8. While something prints, only single codes are asked, never `M503` (3 KB on the same wire). Values read less than 10 min ago are shown at once.
9. **Quiet mode:** `M503` names only the motors for which it is on, the filament motor on a line of its own (`M569 S1 T0 E`). So `G21`, the first line of every `M503`, sets all four to off, and an `M569` line only switches on.
10. `M84 S` and the fan cannot be asked. The fan is what was sent last, by the screen or by the file. `M106` reports count too, both boards have them (`REPORT_FAN_CHANGE`).
11. `M104 S.. B.. F..` in `M503` looks like a command. It is **never** sent back (it would heat the nozzle). It has no row; `check.py` refuses one.
12. `uiSet()` refuses a row that has no value: this printer does not have it, or nobody has read it yet. So a wizard calls `uiRead()` before it changes a value.
13. When the printer starts again (`start`, or `... Reset`), all its values are forgotten and a job or a wizard ends with `UI_END_HALTED`.

**After a connection only questions are sent**: `M115` and `M155 S2`. Today `Settings.c` also sends `M503 S0`, `G90` and `M82` after each answer to `M115`, and `AckHandler.c:421-430` two more: after a restart of the screen in the middle of a print from the Pi, `G90` and `M82` would change that print. They go. `G90` and `M82` are sent only before the first line of an own print. Our own wishes (`M84 S`, "Map on at the start") are sent when it is known that nothing prints: the Pi has said so, or it has been silent for 20 s and no temperature goal is set.

### 3.5 Tried on the PC

`test/test_data.c` against `test/sim_settings.c`: every row at its lowest and highest value, one step, and one too much, on both boards. Also: quiet mode with one and with all four motors off, "0 or 20 to 100" with the steps between, locked rows are never sent. In a copy from the stick "Quiet X off" comes back, `M906 X3000` and a frequency of 10 are left out, `M104`, `M997`, `M500` and a locked row send nothing, and another board gets no motor values.

### 3.6 Save and undo

- `uiUnsaved` is set by each change of a row that `M500` keeps, by `M290`, `M428`, PID tuning and by every change of the bed map. It is cleared by the answer `Settings Stored`, or by `M501`, or when the printer restarts.
- **Save** sends `M500`. Our Marlin also stores the map in use into its place with it (`UBL_SAVE_ACTIVE_ON_M500`, `settings.cpp:1976`). If a changed map has no place yet, `G29 S0` goes first. Answer `Settings Stored`: notice "Saved" (ice, check). `Error writing to EEPROM`: "Not saved" / "The printer could not store the values. Try again."
- **Save never runs while the map is half measured** (N10). After a stopped measurement the old map is loaded first, 6.2.
- **Undo** asks "Undo all changes since the last save?" / "Undo them" left, **Keep them**. Then `M501` and, if the map was changed, `G29 L<slot>`. Then the page is read again.
- **"Set zero here"**: ask, `M428`, then `M206` is read. A value outside the limits of the zero shift is taken back at once with the old values: "This is too far. The head must stand within 2 mm of the place." `M428` itself allows 20 mm, and it sets **X, Y and Z** (`M206_M428.cpp`). Z always gets its old value back, its place is the nozzle height. So it needs the bed near the nozzle: more than 20 mm away it refuses everything. `uiZeroHere()` does all this as a job without Stop.
- Values that `M500` does not keep: the help line or the question says so (`M302`, `M85`, `M211`, `M919`, the fan). They are not counted as unsaved.
- Going from HELPER back to MORE with unsaved values: "Keep your changes?" with "Undo" and **Save**.
- While something prints, Save and Undo are pale. When the print has ended: if only the first layer height was changed, `M500` is sent without a question; else the question above comes when HOME opens.
- Values of the screen (`@`) are stored 2 s after the last change.

## 4. Components

File `UI/ui_kit.c`, header `tft/UI/ui_kit.h` (whole text in 9.2). Pages with their own drawing: `layouts.py`; its numbers are the contract, the tables here are the common part. All of them are called in `paint()`. Colours are the names of `ui.h`. The engine API of `ENG` section 8 stays; additions are in 4.12.

### 4.1 States of everything that can be touched

| State | Look |
| --- | --- |
| normal | `UI_PANEL`: C_PANEL, border C_EDGE 2 px, text C_TEXT. `UI_SUN`: C_SUN, text C_INK. `UI_REDBUTTON`: C_RED, text C_WHITE |
| pressed | fill C_PANEL2 **and border C_TEXT** (keys, rows, tiles, + and - too: the two fills are nearly the same), or the darker yellow and red that `look()` makes. At least 90 ms |
| chosen | `UI_PICK`: field C_TEXT (white), text C_BG (dark), check mark. As drawn and as in the engine. Never colour alone |
| disabled | `UI_OFF`: box pale, words half pale, no reaction. In a row of a list only the box is pale and all words are C_DIM: one wants to read them. If the reason is not obvious, the text says it |
| waiting | "..." in place of the value |

Click sound on every accepted touch. A touch on a pale button makes no sound.

### 4.2 Measures

| Element | x, y, w, h | Text |
| --- | --- | --- |
| Header | 0, 0, 480, 56 | title F_TITLE, base 39, x 18 or 60 behind the back arrow. Right: Wi-Fi mark, clock F_BODY C_DIM. Title at most 306 px with back arrow, 348 without |
| Header with one button (trash, Forget) | 408, 4, 56, 48 | no clock, no mark. Title at most 342 px (`uiHeadIcon`) |
| Header with a text (Map 1, in use) | right side at 462 | no clock, no mark (`uiHeadText`) |
| Wi-Fi mark | plain C_DIM: connected. None: never set up. **Crossed, C_HOT: was set up, does not answer.** Then it is a touch area 64 x 54 and opens the Wi-Fi page |  |
| Header with changes | Undo 304, 4, 76, 48 plain. Save 388, 4, 76, 48 yellow | clock and mark are hidden, title at most 238 px |
| Content | 16, 56, 448, 174 | |
| Bottom row | y 240, h 64 | F_BIG_B |
| ... two buttons | left 16, w 180. right 212, w 252 | |
| ... three buttons | 16, w 150. 176, w 150. 336, w 128 | with icon 28 |
| ... text and one button | text 16, w 304. button 336, w 128 | F_BODY C_DIM, 2 lines, step 25 |
| ... one button | 16, w 448 | |
| Three cards | x 16, 169, 322, y 56, w 143, h 174 | name F_BIG_B or F_BODY_B |
| Tiles 3 x 2 (MORE) | x 16, 169, 321, y 56, 185, w 143, h 119. Last: 169, 185, 295, 119 | icon 38, F_BODY_B |
| Tiles 4 x 2 (hubs) | x 16, 130, 244, 358, y 56, 185, w 106, h 119 | icon 38, F_SMALL_B, 2 lines |
| Picture and text | picture box 16, 56, 206, 170. text from x 238 | |

**Words on buttons.** F_BIG_B if the word (with icon and gap) is at most w - 28, else F_BODY_B if it is at most w - 20. `uiButton()` chooses. `layouts.py` and the layout test measure every word; one that does not fit is an error, never "...". A number and its unit are joined by a no-break space (U+00A0), so "3 min" is never broken; the engine must draw it like a space.

**Margins.** Everything below the header stays inside x 16 to 464 (not the keyboard and the red band of PROBLEM), and the base line of a text is at least 8 px above a button below it. The layout test checks both.

**Icons on buttons** are the same for the same word everywhere: `I_STOP_28` on every "Stop", `I_CHECK_28` on "It is in", "It is out", "It rubs", "Yes, save", "Done". The others of a bottom row have none.

**In the light theme** yellow on white is only for large areas with a border. Bars, cursors (3 px wide) and the step that is on now are C_SUNEDGE; `uiBar()` and `uiSteps()` do it by themselves.

**Titles have no full stop**, also a question or message that is one sentence ("The bed is level"). The text below it has one. A number that is shown has a real minus (`uiNumberShow()`), a command has "-" (`uiNumberText()`).

Corner radius: buttons 12, cards and tiles 14, keys 8. Border 2.

### 4.3 List rows

- Up to 4 rows: x 16, w 448. More: x 16, w 384 and the arrows. y = 56 + 62 i, h 56, 4 rows on a page. A row with flag B begins a new page, so values that belong together stand together.
- Arrows: up 408, 56, 56, 98. "2 of 5" F_SMALL C_DIM, centre 404 to 468, base 186. Down 408, 206, 56, 98. Pale at the ends. They turn one page; held down they go on turning. The page of a list is remembered until the helper area closes.
- Line 1: name F_BODY_B, x + 14, base y + 24, at most 218 px. Value F_BODY_B, right side x + w - 14, at most 134 px.
- Line 2: help F_SMALL C_DIM, x + 14, base y + 47, over the whole width of the row.
- Switch: box x + w - 66, y + 5, 52 x 24, radius 12. On: C_ICE, knob right, "on" left of it. Off: C_PANEL2, knob left, "off". A tap anywhere on the row switches.
- Choice: value is the word. Tap opens SHEET.
- Row with an arrow: I_NEXT_24 at the right. Locked row (L): I_LOCK_24 in line 1 and "fixed", or its value if the printer reports one. Its box is pale, its words are not: it is there to be read.
- Row that is not reported: value "-", help "This printer does not report it", box pale, words C_DIM.

`uiListPage()` is the whole body of such a page: header, rows, arrows, save, editing.

### 4.4 Editor of one value (EDIT)

| Element | Place |
| --- | --- |
| Header | name of the row, back = cancel |
| Help | 16, base 76, w 448, F_BODY C_DIM |
| Minus, plus | 16 and 344, y 86, w 120, h 64, `UI_REPEAT` |
| Value | box 144, 86, 192, 64. Number F_H2, centre, base 119. **Unit below it**, F_SMALL C_DIM, base 144 ("210°" stands alone, base 130): "20000" and "mm/s²" do not fit side by side |
| Range | 16, base 171, F_SMALL C_DIM: "100 to 6000", "0 or 20 to 100" |
| Usual name | right side at 464, base 171, F_SMALL C_DIM: "Junction deviation, M205 J" |
| "Type it" | 16, 180, 219, 50. Opens PAD |
| "Normal: 500" | 245, 180, 219, 50. Sets our normal value, sends nothing. Pale while it is the value |
| Cancel, Use it | bottom row, two buttons |

Holding + or - for 2 s makes steps of 10. "Use it" sends one command (and asks before it if flag C). Text of that question: `Change "<name>"?` / `From <old> to <new>. <help>.` / "Change it", **Back**. Flag X opens first with `<name>` / "Only change this if you know why." / "Continue", **Back**. It is asked once per visit of the list.


### 4.5 Number pad (PAD)

Left: field 16, 56, 218, 56 (C_SHADOW, F_H2). Range below, base 140, F_BODY C_DIM. "Minus" 16, 168, 218, 56 only if the range goes below 0. Cancel 16, 240, 104, 64. Use it (yellow) 130, 240, 104, 64.
Right: keys x 250 + 74 c, w 66, y 56 + 64 r, h 56 (they end with the buttons at the left, at 304): `1 2 3 / 4 5 6 / 7 8 9 / . 0 erase`. The point is missing if there are no decimals.
Out of range: "Use it" is pale and the range turns C_HOT. At most 8 characters.
A number that is too long for 32 bits is refused. It must never come out as a small one that is allowed.

### 4.6 Keyboard (KEYS)

As drawn: header 48. Field 6, 48, 468, 48, with "Show" / "Hide" on the right for passwords (hidden at the start). Keys h 51, gap 3, rows at y 101, 155, 209, 263. Rows `qwertyuiop`, `asdfghjkl`, `shift zxcvbnm erase`, `123 . space - OK`. All keys 44 wide, step 47. "123" shows digits and the signs `@#&_/:;,!?+=*()'"`, the key at the left of the third row then shows the rest of ASCII. There is always one copy of the text, and it is wiped on every way out. OK has the word of its page: "Connect", "Use it", "Send". `TextInput.c` keeps its logic: what may be typed, the limits, wiping of a password (R39), closing when a print starts.

`bool uiTypeText(const char * title, const char * ok, char * text, uint8_t size, bool secret);`

### 4.7 Stepper line (ADJUST, HEAT, BRIGHT, MESHTEST, PUSH)

Height 52 to 58, step at least height + 6. Name F_BIG_B x 16, at most 180 px. With a real value (heat): "now 209°" F_SMALL C_HOT below the name. Minus x 200, w 76. Value 280, w 104, centre, F_VALUE. Plus 388, w 76. Both `UI_REPEAT`. It acts at once. Sending waits until 300 ms after the last tap.

### 4.8 Question, message, choice

**ASK** covers the whole page (no header). Icon 38 in front of the question if it is a warning. Question F_H2, 2 lines, step 40. Base 70 with 4 or 5 lines of question and text together, 86 with 3, 100 with fewer: a short one does not hang at the top. Text F_BIG, first base 6 + 40 below the last line of the question, step 30, at most 4 lines. Bottom row with one, two or three buttons. The order of the buttons is principle 4.

- `uiAsk()` waits and runs `loopProcess()`. It may be called **only from `tap()`**. From `tick()`, from a function that gets a line of the printer (`uiPrinterLine`, `line()`, `parseAck`) or from `end()` it is forbidden: `loopProcess()` would enter `parseAck()` a second time while it still holds the first line. In the simulator it stops the test there (`simWrongPlace()`). In the printer it does not ask and gives back "closed". `uiMayWait()` tells it, `uiBehind()` marks functions that run behind something else.
- It gives back left, right, middle, or closed (a print began, a fault, closed from outside). Closed does nothing.
- `uiAskLater()` does not wait. It puts question and two functions into the queue, they are called from the main loop. All callers in the backend use it.
- `uiTell()`: one button "OK", same queue.
- The same question (words and functions) is only once in the queue. `uiAskDrop(left)` takes back the questions whose left button calls `left`, also an open one: **who asks about something that can end by itself must take it back then**, or the answer hits the next print.

One queue of 4 for all boxes: nothing replaces an open box (today a second one does, `FUN` 12.10). Kill and temperature errors pass everything. BTT's `popupReminder`, `popupDialog`, `addToast`, `addNotification` become thin calls of `uiTell` and `uiAskLater` in `ui_dialog.c`, so the backend is not touched.

**Notice**: `uiNotice()`, 4 s over the header. Never on PROBLEM. For good news and small things. Never for something that must be answered.

**SHEET**: rows of h 56 at y 56 + 62 i, chosen one as `UI_PICK`, no bottom row, back arrow = nothing chosen. Up to 4: w 448. 5 to 10: w 384 with the arrows of 4.3, opened at the page of the chosen one. **Colours of a filament** (8): tiles 4 x 2 with a disc and the name (`uiSheetColour`). The light of the knob has 9 words and is a normal SHEET with three pages.

### 4.9 Progress, steps, chart

- Bar: `uiBar`, h 16, 448 wide, C_PANEL2 with C_SUN (progress), C_HOT (heat).
- **Wizard**, the same for all: the title in the header is the step ("Take the old one out"), no back arrow. Bar 16, 58, 448, 8, gap 6: done C_ICE, now C_SUN, later C_PANEL2. Drawing 16, 78, 206, 148. Text F_BIG from x 238, base 98, step 29, 4 lines. A number F_VALUE at base 224. Bottom: "Stop" left, one more or none, the yellow one right; only Stop: 336, w 128.
- Chart (HEAT): 16, 56, 448, 124. 112 values, one every 2 s, 4 px apart. 0 to 260°. Lines 4 px: nozzle C_HOT, bed C_LILAC. Goals as thin lines in the same colour, 40 % mixed with the background. Labels 100 and 200, F_SMALL C_DIM. The log has whole degrees: only for drawing each point becomes (a + 2b + c) / 4 with its neighbours, the first and the newest stay. Drawn by `uiHeatChart()` in `ui_kit.c`: the labels stand at the left, so the newest 99 values are shown, from x 56 to 452.

### 4.10 Bed map

- MAP: fields 5 x 5 from x 16, y 56, each 46, gap 4, radius 6, number F_SMALL_B in 0.01 mm. A field is the mean of 2 x 2 measured points. Back of the bed is on top, left is left.
- POINTS: 10 x 10 from x 16, y 56, each 22, gap 2, no numbers. A tap takes the nearest one. The chosen one has a white border.
- Colour: mean = `#e9f3f0`, high to `#ffb35c`, low to `#58b6d3`, full at 0.08 mm from the mean, in 8 equal steps of 0.01 mm. Mixed with 8 bits for each colour and only then made 16 bit, else neighbours look greenish or pink. Point without a value: C_PANEL with a dot. Point that was worked out, not measured: dotted border. `uiMeshMeasured()` knows it: the measuring job reads the map after `G29 P1` and before `G29 P3` and remembers the empty ones (100 bits for each place, in the store). For a map without that note it takes the reach of the sensor: columns with x above 240 + sensor X (198), that is only the last one, X 220. All rows are reached.
- A map with only zeros is no map: after factory values or in a new printer Marlin has it and calls it valid. The page says "Not measured yet".

`void uiMap(int16_t x, int16_t y, uint8_t fields, uint8_t size, uint8_t gap, const int16_t z[10][10], int8_t markI, int8_t markJ);`

### 4.11 Jobs (WORK)

Everything that needs several commands runs through one small engine in `ui_jobs.c`. It sends the next command only when the last one is done, so it always knows which command runs and can always stop. The structure is `UI_JOB` in 9.2.

- After each command `M118 P1 ui <n>` (after moves `M400` first). When `ui <n>` comes back, the next one goes. An answer or `busy:` at least every 30 s, else PROBLEM E8.
- **Before a move** (`G0`, `G1`) the job first waits for one more `ui <n>`: a `G28` that OctoPrint has sent may still run in front of it, and `M410` would break that.
- A command that still waits in BTT's queue when Stop is pressed is taken out, the printer never gets it.
- `progress()` may write the text over the bar ("12 of 100"). Without it the time left is worked out from the bar ("Less than a minute left", "About 3 min left"), or the time so far is shown ("Running for 0:05").
- `draw()`: a drawing of 206 x 170 at 16, 56. The text stands beside it then (x 238, base 84, step 29, 4 lines), the progress text at 238, base 214, and there is no bar. Everything that measures uses it with `uiArtMeasuring(16, 56, done, all)`; `all` 4 shows the four corners.
- `uiJobFail()` from `next()`: what the job needs is not there. Say why with `uiTell()` first.
- **The place where a job works must not depend on what was sent before:** `G90` stands before the first `G1` of each job. The engine does not add it, it would change a paused print.
- A job that needs a value of the printer asks for it in its own first step (`M503`) and takes only that answer. What a page has read before may be old or not there yet.
- `title` NULL: no page of its own. The wizard shows the text and calls `uiJobStop()` itself.
- `more()`: for a command that goes on behind its "ok" (`M495`, 6.7). The job waits until it says false.
- A line that begins with `Error:` ends the job with its text, except the ones the job accepts.
- Page: header with the title, no back arrow. Text F_BIG. Progress text F_BODY_B base 186, bar 16, 204. Bottom: "Emergency stop" 16, w 220, and "Stop" 336, w 128. The display stays bright.
- `uiAsk` "Stop everything now?" / "The printer must be switched off and on afterwards." / "Stop now" red, **Back**. Then `sendEmergencyCmd("M112\n")`.

**Stop**, by the command that runs now:

| Command that runs | What is sent | Text |
| --- | --- | --- |
| `G0`, `G1`, and nothing else, and only until its `M400` has answered (its end mark is still in our queue). After that another command may run | `M410`, no next command | "One moment, please." |
| **what homes or taps and has no stop of its own**: `G28`, `G29 J`, `G30`, `M48`, `M401`, `M402`, `M495` until its "ok", and everything that is not in this table | nothing. The next command is held back | `G28`, `M495`: "It finds its start first. Then it stops." Others: "It finishes this step first." |
| `G29 P1`, `G26`, `M303`, `M109`, `M190` | `M108`, **again every 2 s** until the end mark comes: one that arrives before the command has begun would be lost | "One moment, please." |
| `M495` behind its "ok" | `M496`, 6.7 | "One moment, please." |

`M410` while Marlin homes is a halt: the move ends, no switch is pressed, and `VALIDATE_HOMING_ENDSTOPS` (on, `Configuration.h:2507`) calls `kill("Homing failed")`. So `uiCommandMayBreak()` is a list of what is allowed (`G0`, `G1`), not of what is forbidden. After 20 s without the end: "It does not stop" / "Use the emergency stop, or switch the printer off." / "Emergency stop" red, **Wait**. Not while it homes (up to 60 s). It stands there once and goes away with the job.

**"Stop all moves"** in RESTART: pale during a print (there STOPASK is the way, which keeps the order of R1 to R5), asks first, and is refused with "It finds its start first" while something homes.

**end(how)** is called once, on every way out:

| how | What `end()` may send |
| --- | --- |
| `UI_END_DONE`, `UI_END_STOPPED`, `UI_END_FAILED` | everything it needs: `G90`, heaters off that the job switched on, pin in (`M402 R1`), map as before |
| `UI_END_FOREIGN` (a print of OctoPrint has begun) | **nothing to the printer.** No heater, no `G92`, no `G28`, no move, no `M84`. The commands of the job that still wait in BTT's queue are taken out, the state of the screen is set back. The start of every file homes, heats and sets E itself. Two exceptions are sent by the frame, not by `end()`: `M211 S1` if the edges were off, and `G90` if the last line of a block `G91`, `G1`, `G90` was still waiting |
| `UI_END_HALTED` | nothing |

**The Pi is told "busy" for the whole time**: `WiFiPort.c:46` gets `uiPrinterInUse()` instead of `isPrintingFromTFT()`: own print, job, or a wizard between `uiWizardBegin()` and `uiWizardEnd()`. **Not while a print of OctoPrint is running or paused**: a change of filament in its pause (FILMOVE over PAUSED) must not say "busy", or the Pi would take OctoPrint off its own print. Then the Pi takes OctoPrint off the printer within about 2 s, so a print from the computer cannot start into a wizard. `UI_END_FOREIGN` is for the 2 s before that and for a Pi with an old program. The shake test of the Pi itself (VIB) does not count, it needs OctoPrint. **Price:** after a job OctoPrint needs up to 30 s to come back. READY then says "The Wi-Fi part comes back, one moment" and "Yes, print it" is pale until `NOPRINTER` or `HELD` ends.

### 4.12 Additions to `ui.h`

| Function | Why |
| --- | --- |
| `uiHelp()`, `uiUsual()` | help line and usual name from `ui.bin` |
| `uiButton()` | F_BODY_B when F_BIG_B does not fit, 4.2 |
| `uiText()`, `uiTextBox()` | U+00A0 is as wide as a space and no place to break |
| `bool uiMayOpen(uint8_t page)` | level, printing, helper question |
| `uiSeenAll()`, `uiSeenText()`, `uiSeenButton()`, `uiSeenPicture()` | only in the tests (`UI_TEST`): what stands on the page now |
| `uiHead()` | hides the clock and shows Undo / Save when the page has rows and `uiUnsaved` is set |
| `uiStepPage(title, count, now, art, text)` | the whole step of a wizard as in 4.9: header, bar, drawing, text |
| `uiTwo(leftId, leftIcon, left, rightId, rightIcon, right)`, `uiStopButton(id)` | the two bottom rows of 4.9 |
| `uiNumberShow()` | `uiNumberText()` with a real minus, for `paint()` |
| `uiAskDrop(left)`, `uiJobFail()` | 4.8, 4.11 |
| `uiRound(page)` | one round of a page in somebody's own waiting loop: only for Stop (5.9) |
| `uiPic()`, `uiModel()` | no colour "behind" any more: the soft edge is mixed with what was drawn below it |
| `bool uiSettleChanges()` | N6, before a wizard that ends with `M500`: "Keep your changes?" "Undo", **Save**. False: there are still changes, so do not begin. Only from `tap()` |
| `uiRow(code)`, `uiCommand(out, row, value)` | public now (`ui_printer.h`): row of a command, and the command for a value |
| `uiPageCheck()` | called by the engine after each `tick()`: closes a page that is only for a print when nothing prints any more |
| `UI_ICON` additions | I_WIFI_OFF (two arcs and one long stroke), I_UNDO, I_CARD, I_BED, I_SCREW, I_MOTOR, I_LIST, I_SAVE, I_TRASH, I_PLUS, I_MINUS in all four sizes, one drawing style (stroke 2.4 on 24) |
| art | filament path (4 steps), power switch, nozzle and paper, probe with pin, bed with four corners, first layer (3), neutral model, empty stick. In `ART` of `make_ui.py` |

The rotary knob does nothing except wake the display. Its light keeps all 9 choices (row in SCREEN), so `Knob_LED.c` stays; only the change of colour with the heat goes (2.3). `LCD_Encoder.c` is not compiled.

## 5. Pages: layout, words, states

All words below are final. `<...>` is filled in. Buttons are named from left to right, **bold** is the yellow one. For 32 pages positions, fonts and words are in `layouts.py` (74 drawings, looked at one by one); where this text and `layouts.py` differ, `layouts.py` counts. Pages that only have rows need no more than sections 3 and 4.

### 5.1 Start

**ASSETS** (drawn with the font inside the program). Icon warn 56 at 16, 24. "One thing is missing" F_H2. Missing: "The pictures of this screen are not there. Put in the SD card of the screen, then switch the printer off and on." Old: "The pictures do not fit this program. ..." Button **Continue**.

**CONNECT**. Title "Starting". Centre: name "Ender 5" F_H1, moving dots, "Talking to the printer". After 20 s: "The printer does not answer" / "Is its cable plugged into the screen? Then switch the printer off and on." Bottom: "For the helper" 180 (opens ABOUT, TERMINAL, SCREEN only), **Try again**. It closes by itself when the printer answers.

### 5.2 HOME

```
+------------------------------------------------+
| Ready to print                    (wifi) 14:05 |  56
| +------------------------+  +----------------+ |
| |        (picture)       |  | (spool) Filament| |  104
| |                        |  |         PLA is in| |
| |   ->   Print           |  +----------------+ |
| |        yellow 232x218  |  | (...)   More   | |  104
| +------------------------+  +----------------+ |
|  Nozzle 24°   Bed 23°      Cool, safe to touch |  base 304
+------------------------------------------------+
```

| State | What changes |
| --- | --- |
| hot or cooling | footer right "Hot, do not touch" C_HOT, numbers C_HOT |
| temperature unknown | footer "Temperature unknown" C_DIM |
| filament unknown | "Filament" alone |
| picture on the Print card | the newest file **that was not printed yet**. None: the neutral model. Never the one that was just taken off |
| new file since the last visit | on the Print card "1 new" F_SMALL_B |
| a message waits | dot C_HOT on More; MORE has the button "1 message, read it" |
| Wi-Fi was set up, but the Pi does not answer | crossed mark C_HOT, a tap opens ONLINE or NETS |
| job or OctoPrint works | title "The printer is working", Print pale |
| connection lost | CONNECT opens |

Print opens FILES if the Pi answers, else STICK if a stick is in, else FILES with its message.

### 5.3 MORE

Tiles: Wi-Fi, Warm up, Brightness / For the helper, Turn off (295 wide). All in C_PANEL: MORE has no main action. **While a message waits** the tiles are 90 high and the button "1 message, read it" (or "3 messages, read them") stands below, 16, 256, 448, 50.

**MESSAGES** is open to everybody, without the question. Three on a page: time, who says it ("The printer", "Wi-Fi", "The screen"), text in our words with its code. "Delete all" (plain), **OK**. One whose text is too wide has a border and I_NEXT_24 and opens as `uiTell`. The others have no border and cannot be pressed. The raw line of the printer stands in TERMINAL. After it was opened the messages count as read. SYSTEM has the same page as a tile.

### 5.4 FILES and STICK

Three cards. Card: picture S in 131 x 88 at the top, name F_BODY_B (2 lines, step 22), minutes F_SMALL C_DIM "2 h 10 min". Bottom row: left arrow 72, right arrow 72, "1 of 4" F_BODY C_DIM at x 176, "USB stick" 286, w 178 (on STICK: "Computer"). Tap on a card opens READY. A folder on the stick is a card with a folder and its name; the back arrow goes up one folder.

| State | Text on the page |
| --- | --- |
| loading | cards with "..." and a grey field, then text, then the pictures one by one |
| no picture in the file | neutral model in C_GHOST |
| nothing there | "Nothing sent yet." / "On the computer press Upload in OrcaSlicer, or use a USB stick." |
| nothing there, and the Pi is in no network | "There is no Wi-Fi" / "Press More, then Wi-Fi. Or use a USB stick." |
| Pi is starting (`STARTING`, no contact yet) | "The Wi-Fi part is starting. This takes about 2 minutes." It tries again by itself |
| silent | "The Wi-Fi part does not answer. You can print from a USB stick." |
| `OFF` (the Wi-Fi works, OctoPrint does not) | "Your prints cannot be shown now. You can print from a USB stick." |
| `KEY` | the same, and "For the helper: the key of OctoPrint is wrong" F_SMALL |
| `NOPRINTER` | files are shown. READY: "OctoPrint is not connected to the printer" and **Yes, print it** pale |
| `HELD` right after a job or a print of this screen | files are shown. READY: "The Wi-Fi part comes back, one moment", Yes pale, up to 30 s |
| Pi too old | "The Wi-Fi part needs an update" / "Your helper must update the Wi-Fi part." |
| no stick | "Put the USB stick into the side of the screen." with the drawing |
| stick not readable | "This stick cannot be read. Use one with FAT32." |
| no G-code on it | "No prints on this stick" / "Save one on it with OrcaSlicer." In a folder: "No prints in this folder" |

A message has its drawing at the left, the first sentence as title from x 238. Without the Pi the stick is the only way: then "USB stick" is yellow and 448 wide. With one page there are no arrows. A picture that is still coming is a grey field, a name that is too wide for F_BODY_B takes F_SMALL_B, then two lines. After READY the list opens at the same page and folder.

### 5.5 READY

Title: name of the file, one line, at most 342 px (trash button at the right). Left: picture L in 206 x 170. Right from x 238: "2 h 10 min" F_VALUE base 88 without an icon; "Ready at about 16:22" F_BODY C_DIM base 116; filament F_BODY_B base 146; question "Is the bed empty?" F_VALUE base 222. Bottom: "Not yet" 180, **Yes, print it**.

- Filament: "Right filament: PLA" (C_ICE). "Put in PETG first" (C_HOT). A material that none of the three kinds has: "This print needs ABS. Ask your helper." (C_HOT), Yes is pale; the helper sets a kind to this material. **The file does not say it:** "Is the right filament in? PLA is in the printer."
- The time is not known: both lines are left out, the filament moves up to base 88. No "unknown".
- Wrong filament, or the screen does not know what is in: after "Yes": "Is PETG in the printer?" / "The screen remembers PLA." (or "... that none is in.", or "The screen does not know what is in it.") / "Yes, it is in", **Change filament**. The change comes back to this page with the same file.
- Bed or nozzle still hot from another print: nothing special.
- Trash icon 56 x 48 at 408, 4 in the header: ASK "Delete <name>?" / "It cannot be brought back." / "Delete" red 180, **Keep it**.
- After "Yes, print it" from the Pi: text at the bottom "Sending it to the printer" up to 15 s. Answers: `GONE` "This file has changed. Choose it again." `BUSY` "The printer is busy." `NOPRINTER`, `NOOCTO`, `FAIL` "It did not start. Try again." No answer: "No answer. Look at the printer."
- A running job, a stick that is out, the Pi not ready: Yes is pale, and the reason stands **in the place of the question**, there is no room below it. Unsaved values: "Yes" first asks "Keep your changes?" (`uiSettleChanges()`), so nobody is stuck here.
- The time of day counts 7 minutes for warming up and measuring. Next day: "Tomorrow about 11:19", later: "Ready in about 2 days".
- While it is sent there is no button and no way back (a few seconds, at most 45 s without an answer), so nothing else can begin meanwhile. If "Yes, it is in" is pressed for the filament, the screen remembers it.

### 5.6 WARM

Title "Starts in about 3 min" (from the slower of nozzle and bed: missing degrees / measured degrees per second, at least 1 min; first 20 s: "It is getting warm"). Left pale picture. Right **the two bars as drawn**: "Nozzle" and "146° of 210°" with a bar C_HOT, "Bed" and "48° of 60°" with a bar C_LILAC. Below: "Step 1 of 2: warming up" F_SMALL_B, "Then: the first layer" F_SMALL. Whether the file measures the bed or shakes is only known when it does it (a print from the Pi cannot be looked at before): that page says "Step 2 of 3", and after it this one says "Step 3 of 3: warming up".
Bottom: "Hot, do not touch. No movement now is normal." F_SMALL, 3 lines, w 180. "Adjust" 206, w 120. "Stop" 336, w 128.
- While the bed is measured (`Probing mesh point` lines or `G29` sent): title "Measuring the bed", drawing of the probe, "A small pin taps the bed in many places. That is normal. Keep your hands out.", fields that fill up, "12 of 100".
- The quick vibration check (its message "Vibration check, about 1 minute"): title "Short shake test", drawing of the shaking head, "It gets loud for a moment. That is normal. Keep your hands out."
- Below its goal and no rise of 2° in 3 min, or longer than 15 min: the text at the bottom becomes "It takes longer than usual. Stop it and call your helper if this stays." The page does not judge: Marlin switches off by itself on a real fault, then PROBLEM E1 opens.

### 5.7 FIRST

Three drawings 142 x 84 at y 58 **without a border**, they are no buttons; below them "Too far", "Good" (C_ICE), "Too close". Row y 180, h 52: "Closer" 16, w 150; "-0.05 mm" F_VALUE in the middle; "Away" 314, w 150. Bottom: "Like the middle? Do nothing." 16, w 170; **"Stop" 200, w 128** (opens STOPASK); **Good** 336, w 128.
Each tap `M290 Z-0.05` or `M290 Z0.05`, at most 0.5 mm in sum per print; at the end notice "More is not possible here. Call your helper." The number is the sum of this print. Opens once per print when E moves and Z is at most 0.6; goes away with "Good", at Z above 1, or after 10 min.

### 5.8 PRINT

Picture 206 x 170 with the line at the progress. Right from x 238, w 226:

| Time left | Large | Beside or below | Ready |
| --- | --- | --- | --- |
| up to 99 min | "49" F_HUGE base 128 | "min left" F_TITLE beside it | "Ready at 16:22" F_BIG C_DIM base 176 |
| from 100 min | "2:35", "12:35", "25:10" F_HUGE alone, base 122 (widest 210 px; wider than 226: F_NUM) | "hours left" F_BIG **below**, base 149 | another day: "Ready tomorrow 10:20" or "Ready Wed 22:50", F_BODY if F_BIG is too wide |
| not known | "62" F_HUGE | "% done" F_TITLE | left out |
| 100 % | "100" F_HUGE | "% done", F_BIG because F_TITLE is too wide | "Nearly ready" |

Bar 238, 187, 226, 14. "62 % done" F_BODY base 226, not when the large number is the percentage. Bottom: **Pause** 150, "Adjust" 150, "Stop" 128.

| State | |
| --- | --- |
| no picture | neutral model, filled the same way |
| no clock (Pi has no time) | the line "Ready at" is missing |
| pausing (up to 60 s) | Pause pale, title "Pausing". Then Pause can be pressed again |
| the print ends below another page | PRINT opens STOPPED or DONE, whatever is open above it |
| progress near 100 % | the nozzle over the line is left out where it would stand on the title |
| checking (`printGuardHolds`) | "One moment, please" |
| Pi lost, print from the Pi | everything stays, minutes from `M73` |
| message `M117` or notification | notice |
| dim | wakes with the first touch, which counts only if "First touch only wakes" is off |

**ADJUST**: stepper lines "Speed" 50 to 200 % step 5 (`M220 S`), "Nozzle heat" ±5°, 180 to 240 (`M104 S`) with **"now 209°"** below the name, "Cooling fan" step 10 % (`M106 S`). The loops of BTT send speed and fan, at most twice in a second. Bottom: "More", "Normal", "Stop". Normal: 100 %, flow 100 %, the file's own temperature and fan (last ones it sent), notice "Back to normal".
**ADJUST2** rows: 3.3. Bed heat opens EDIT, 0 to 115, with the real heat in the help line: "It is 60° now". Hotter when fast: off / up to 10° / up to 20° (`M104 S<goal> B<goal + n, at most 240> F2`; off: `M104 S<goal>`), "Ends when the file sets a new heat".
**STATUS** "What it does now", only to read, once a second: Nozzle "209° of 210°", Bed, Cooling fan, Speed and flow, Height (Z from `M154`), Layer "62 of 148" (from the notes in the file or `M73`; unknown: "-"), Place. Bottom "Change" (back to ADJUST) and "Stop". So the number of the layer and the height have their place (`layer_disp_type`).
**PART.** The numbers of the parts cannot be seen in OrcaSlicer, so the page works with names. OrcaSlicer writes `M486 S<n>`, `M486 A<name>` for every part at the start of the file (`GCode.cpp:11614-11620`); our Marlin has thrown the name away. With a small change (8.5) it tells every port `Part <n> <name>`. The screen keeps up to 32 names of 17 letters (576 bytes) and forgets them when a print starts.
- With names: rows "The one it prints now" + its name, then one row for each part, "Is printed", "Is printed now" or "Left out". Tap on one: "Leave out Plant pot 1?" / "The others go on." / "Leave it out", **Keep it** (`M486 P<n>`). Tap on one that is left out: "Print it again?" (`M486 U<n>`).
- Without names (old Marlin, other slicer): only "The one it prints now" (`M486 C`) and, after it, "Print it again" (`M486 U` with the number that was active then).
- Only one part, or no marks in the file: "This print has only one part. Use Stop." Names that are the same get "(2)".
- Without names there is also the row "By number", "For the helper. The numbers stand in the file": question of the helper area, then the number pad 0 to 31, then "Leave out part 3?" (`M486 P3`).

### 5.9 Stop, pause, end

**STOPASK**: picture 180 wide at x 12, the words from x 200. "Stop this print?" F_H2. "It stays unfinished. You cannot go on with it later." Bottom: "Stop it" red 180, **Keep printing**. No answer for 60 s: closes.
**While it stops** (`uiStopRound()` in `PagePrint.c`, done): title "Stopping", picture 16, 56, words from x 238. "It stops and moves the head away. This can take 10 seconds." without a button. **After 3 s without the end:** "Still moving? Switch the printer off at its switch, or press this:" and **"Emergency stop"** (red, 448 wide). A tap changes the same page to "Stop everything now?" / "The printer must be switched off and on afterwards." / "Stop now" red, **Back**. Then "Everything is stopped. Switch the printer off at its switch." It is not a second question over the page, so R5 ("no other question while it stops") stays true. The wait keeps its own loop (R2) in `Printing.c`; that loop draws the page and reads its buttons with `uiRound()`. **page_STOPPED does not run in this time and has no emergency stop**: it opens when the print has ended. A finger that lies on the glass when the button comes does not press it. Nothing of the order of R1 to R5 changes, `M112` goes past the queue.
**STOPPED**: title "Print stopped", "Let the bed cool", "52°" F_NUM C_HOT and "wait for 35°", "Do not touch the nozzle. It has 168°", button **The bed is empty now** (one button). At 35° and below: "Clear the bed" F_VALUE C_ICE, "Cool, safe to touch" (not while the nozzle is hot). No fresh report: "The printer does not answer. It may still be hot." instead of all numbers, also on DONE. If the head was not parked (own print, stopped in the warm-up): "The head has not moved." F_SMALL base 212. What the guard did, if the other side was dead: "OctoPrint did not answer. The screen has switched the heaters off."
**PAUSED**: "The nozzle waits at the back." (or "The head stays where it is." in warm-up). "The bed stays warm. Going on takes 3 min." ("a moment" while both are still warm). After 10 min **instead of it**: "The nozzle is off to be safe. Going on takes 3 min." ("The heaters are off ..." when the bed is off too) The bed really stays warm: `M86 E` is locked at 0 and `M85` is 0 in a pause (3.2). Always at base 226: **"Nozzle 98°, bed 60°"** F_BODY_B, C_HOT while the nozzle has 50° or the bed 40° or more. Bottom: **Go on** 150, "Filament" 150, "Stop" 128. Going on: title "Going on", "It gets warm again. Then it goes on by itself.", the same temperatures, only Stop.
Filament here opens FILMOVE directly with the filament of this print, and comes back to PAUSED. If the old one came out and no new one went in ("Nothing" is stored), "Go on" asks "Is PLA in the printer?" as READY does: "Yes, it is in" goes on, **Change filament** opens the steps. So it does not print in the air.
**A print that the screen did not see begin** (the screen started again in the middle of it, or the line `print_start` got lost): `lateTask()` in `ui_printer.c` takes it over from `LIVE` (`PRINTING` or `PAUSED`), at once after a start of the screen, later after 20 s, because `LIVE` can be a little old when a print has just ended. Until then, about 5 s after the start, the screen does not know it. **And the other way round:** the print is on the screen, but `LIVE` says `READY` for 20 s, both heaters are set to 0 and nothing moves: its end got lost. DONE from 95 %, else STOPPED. Nothing is sent. While a heater is on it stays, then OctoPrint has died in the middle, and "Is it still printing?" asks.
**DONE**: "Your print is ready" title. Picture in full colour. "Let the bed cool" with "52°" **F_NUM** and "wait for 35°". "Do not touch the nozzle. It has 168°" F_SMALL_B C_HOT. Below 35: "Take it off now" F_VALUE C_ICE. "It took 2 h 14 min" (clock of the screen). Button **I took it off**. Nothing moves here.

### 5.10 PROMPT and PROBLEM

**PROMPT**: ASK look. Known texts get our words, others are shown as they are (two lines of 40). It closes when it is answered somewhere else (`//action:prompt_end`). One button sends what BTT sends today, `breakAndContinue()` (`M108`): it also works if the reason is lost.

| Marlin's prompt | Text | Buttons |
| --- | --- | --- |
| "Nozzle Parked" after `M600` | "Change the filament" / "Pull the old one out, put the new one in." | **It is in** (`M108`) |
| "Paused" with Purge More, Continue | "Is only the new colour coming out?" | "A bit more" (`M876 S0`), **Yes** (`M876 S1`) |
| "Heater Timeout" | "The nozzle was off to be safe." | **Warm it up again** |
| "Reheating", "Resuming" | not shown, answered as today | |
| `paused for user`, `M0`, `M1` | the text of the file, or "The file waits for you." | **Go on** (`M108`) |

**PROBLEM**: red band 0, 0, 480, 96 with I_WARN_56. Title F_H2. Text F_BIG: base 124 and 152, then one line at base 190, then the code in its own line at base 218 ("Tell them: " or "Code: " F_BIG, "E1" F_BIG_B), so that it can be read out on the phone. Bottom: "For the helper" 180 (opens SYSTEM: MESSAGES and RESTART are there), **Turn off** (OFF).

<OFF> is "The heaters are off now. The nozzle may still be hot, do not touch it." / "Turn the printer off and call your helper." / "Tell them: ".

| Code | When | Title | Text |
| --- | --- | --- | --- |
| E1 | Heating failed | The nozzle / bed did not get warm | <OFF> E1 |
| E2 | Thermal runaway, malfunction | The heat was not right | <OFF> E2 |
| E3 | MAXTEMP, MINTEMP | The heat sensor does not work | <OFF> E3 |
| E4 | Homing failed | The head did not find its start | "Is something in the way? Turn the printer off, take it away, turn it on again." / "The heaters are off now." / "Code: E4" |
| E5 | Probing failed | The bed could not be measured | Look at the small pin beside the nozzle. / Code: E5. This one is not a stop: **OK** |
| E6 | Motor driver not answering | A motor does not answer | <OFF> E6 |
| E7 | `M112`, `M85`, halted for another reason | The printer has stopped | <OFF> E7 |
| E8 | no answer for 30 s in a print or job | The printer does not answer | "The nozzle may be hot, do not touch it." / "Turn the printer off and call your helper." / "Tell them: E8" |
| E9 | a file could not be read | The stick had a fault | The print has ended. Try another stick. / Code: E9. **OK** |

After a halt nothing is sent any more, except by RESTART ("Go on after an error" `M999 S1` and "Restart the printer board" `M997`). `uiShowProblem()` empties the queue and sets `infoHost.listening_mode`, so BTT throws away what comes later. The halt ends only when the printer shows that it lives: `uiHaltEnd()` is called when Marlin says "start", or at its first "ok" after `M999`. After `kill()` Marlin hears nothing, so the red page comes back and stays. The first reason counts, "Printer halted" behind it changes nothing. PROBLEM comes back to the top by itself as long as the halt lasts. **OFF from this page waits for nothing but the Pi (30 s)**, also with E8, where it switches the heaters off first (8.10): if the heat is not under control, cutting the power is what helps. It says "Smell or smoke? Switch it off." all the time.

### 5.11 WARMUP, FILPICK, NETS, OFF, BRIGHT

**WARMUP**: three cards PLA, PETG, TPU: name F_H2 (F_BIG_B if it is wider than 131 px), "205° / 60°" F_BODY. Tap: heats, card gets the check mark. Below y 240: temperatures with goal, and "Cool down" 336, w 128 (`M104 S0`, `M140 S0`, `M107`), pale when all is off. After 30 min without a print or a job: heaters off, notice "Cooled down to be safe".
**FILPICK**: title "Which one goes in?". Three cards 142 x 164 with spool, name F_H2, the words of the kind F_SMALL ("the normal one", "stronger", "bends"). Below, two touch areas: **field 16, 236, 268, 68**: "In the printer now" F_SMALL C_DIM base 262, "PLA" F_BIG_B base 290, "change" F_SMALL_B C_ICE at the right; it opens SHEET "What is in the printer?" (the three kinds, "Nothing"). **Button "Take it out" 294, 236, 170, 68**, pale when nothing is in.
**NETS, PASS, JOIN, ONLINE**: as drawn; words of `WiFiMenu.c` stay, new ones: names of which no letter can be shown read "Network 3" (`ENG` 6). "Other name" is the last row. "Forget" is a trash button on ONLINE, with the question of today. ONLINE: QR code 25 x 25 at scale 5 on white with at least 4 empty points, "See it on the phone", address F_BODY_B. No QR if there is no address.
**OFF**: question "Turn off the printer?" / "Then wait until this screen says that it is safe." "Back", **Turn off**. Then "Wait, it is still hot": F_GIANT temperature, bar from start to 50, "Do not use the switch yet. About 4 minutes.", "Cancel". Then "The Wi-Fi part is stopping." with seconds, no button. Then "You can switch off now" with the switch and an arrow back. All states, times and rules are in `TurnOff.c` (R21 to R27). No temperature: 15 minutes (R24), with "Smell or smoke? Switch it off." below. From PROBLEM (`fault`): straight to the Pi, see 5.10.
**BRIGHT**: two stepper lines, shown at once on the display. Names "Now" and "When idle". Bottom **Good**.

### 5.12 Helper pages with their own drawing

**List pages** (S_HEAT, S_FIL, S_SPEED, S_AXES, S_MOTOR, CHOP, S_PRINT, MAPSET, SHAPE, SENSOR, SCREEN, CABLE): only rows, all words in 3.2, drawn by `uiListPage()`. States in 3.3.
**KINDS**: three rows with name, "205° / 60°" and a disc in the colour of the plastic. Tap: SHEET with six rows on two pages: "Name" (KEYS, 8 letters), "Material" (SHEET of 10: PLA, PETG, TPU, ABS, ASA, PA, PC, PVA, HIPS, other: **this one is compared with the file**, the name is free), "Words" (KEYS, 16 letters, the second line on the cards), "Nozzle" (EDIT, 180 to 240), "Bed" (EDIT, 0 to 115), "Colour" (tiles). What `; filament_type` calls "PLA-CF" or "PLA+" counts as PLA, "PETG-CF" as PETG: the letters up to the first sign that is not a letter.
**SWITCHES**: `M119` once a second. Rows "Left and right", "Front and back", "Height sensor" with "pressed" (inverted, so it is seen from the side) or "free". Text "Press each one with the finger and watch. The sensor has a better test on the page Bed." No answer for 5 s: "...".
**HELPER, BED, SETTINGS, SYSTEM**: tiles 4 x 2, order as in `pages.py`. SETTINGS shows Save and Undo in the header.
**MAP**: map left 16, 56, 246 x 246. Header right "Map 1, in use", "Map 1, off" or "No map" instead of the clock. Right column from x 286, w 178:

| | Flat (highest minus lowest at most 0.30 mm) | Not flat | No map |
| --- | --- | --- | --- |
| y 60 | check C_ICE, "Flat" F_H2 base 87 | warn C_HOT, "Not flat" F_H2 base 87 | empty fields, "Not measured yet" F_BODY_B base 100 |
| base 120 | "0.12 mm" F_VALUE C_DIM | "0.46 mm" F_VALUE C_HOT | |
| base 144 | "from low to high" F_SMALL | the same | |
| 168 to 228 | "Yellow is high, blue is low. 10 is 0.1 mm." F_SMALL, base 176, step 23 | button "Bed screws" 286, 168, 178, 60 | |
| 240 | **Measure again** 286, 240, 178, 64 | the same | **Measure** |

**POINTS**: map 10 x 10 at 16, 56, fields 22, gap 2. Right column x 270, w 194: place F_BODY base 78 ("Back left", nine names), value F_H2 base 116 "+0.04", with I_MORE_24 beside it. This area (270, 56, 194, 66) opens SHEET: "Go there", "To the paper", "Set to a number" (`M421 I J Z`), "Step 0.05", "Delete this point" (`M421 I J N`, ask). Arrows 92 x 48: left 270, right 372 at y 128; back 270, front 372 at y 182. Bottom: "Lower" 270, "Higher" 372, 92 x 64 at y 240 (`M421 I J Q`, repeat, step 0.01).
**MOVE**: as drawn, header right the position "X 112 Y 115 Z 10" F_BODY C_DIM instead of the clock. Middle of the arrows: home icon, opens SHEET "Go where?": "Everything home" `G28`, "Left and right" `G28 X`, "Front and back" `G28 Y`, "Bed" `G28 Z`, "Park at the back" `G27 P2`. Steps 0.1, 1, 10, 50. "Motors off" `M84`, then it reads "Motors on" `M17`. Before homing the steps 10 and 50 are pale for the bed ("Use step 1"). Not "Home first": on the building day nobody may home before the directions are tried, and 1 mm works.
**HEAT**: chart, two lines Nozzle and Bed with minus, goal, plus, "Off" (as drawn). Tap on the goal opens PAD, 0 to 240 / 0 to 115 (R41).
**HEIGHT**: "-2.10 mm" F_H1, "How far the nozzle is below the sensor's switching point." Buttons: "Type it" 180, **Set it with paper**.
**TUNE**: choice Nozzle / Bed (two cards 219 x 80), stepper line "At" (150 to 220 / 45 to 100, normal 210 / 60), last result line, **Start**.
**SAVE, RESTART, MAPTOOLS**: rows of 3.3. During a print "Emergency stop" and "Skip the waiting" are free, the others pale.
**SCREWS, MESHTEST, SLOTS, HEIGHT, ESTEPS, FILMOVE**: drawings in `layouts.py`, steps in section 6. SCREWS: names and turns at the four corners of the drawing, "With paper" 150, gear 72, **Measure again**. MESHTEST: three kinds, "Thickness" 0.10 to 0.40, "Nozzle size" 0.20 to 0.80, **Start**. SLOTS: rows with an arrow "Map 1, PLA", below it "In use", "Stored" or "Empty".
**TERMINAL**: 8 lines F_SMALL in a dark box, commands in C_ICE, answers in C_TEXT. The last 2 KB are kept, at most 200 lines. Arrows at the right go back by 4 lines; while one reads further up, new lines do not move the text, so there is no "Pause". "Write" (KEYS), "Debug" (SHEET: Echo, Info, Errors, Dry run, Talk, each with "on" or "off", read from `M111`; sends `M111 S<sum>`). Leaving it with the dry run on tells so. Small letters become big ones, because Marlin knows no others; the words of `M117` and `M118` stay. Targets above 240 / 115 are refused. It opens with `M111`, or with the command of the page that opened it: `M503 S0` from SAVE, `M122` from S_MOTOR. Question at the door as today. "Show ok lines" is a row in CABLE. While something prints: refused.
**OWN**: six buttons 142 x 82, an empty one shows a plus. Tap: ASK with the name and the commands, **Do it**. "Change" (white while it is on), then a button: SHEET Name, Commands (KEYS, parts divided by `|`, 90 characters), Empty it. Runs as a job with Stop. At the end it sends `G90` and `M82`; after a Stop or a failure also the heat from before. Commands with a target above 240 / 115 are refused when they are written.
**CARD**: rows "Files on the card" (`M20 L` through `uiListen()`, SHEET "Delete which file?" with at most 40 names, then "Delete <name>?", `M30`), "Take the card out" `M22`, "Card is in again" `M21`. Files are not rows of the page itself: reading the list takes a while and is only wanted for this. To print, one uses the stick or Wi-Fi, the row says so. No card: "No card" / "The slot is on the board inside the printer." Why there is no Print: 2.2.
**STATS**: three boxes Prints, Finished, Not finished; three lines Printing time, Longest print, Filament, in the words of `M78`. Marlin counts by itself, because `PRINTJOB_TIMER_AUTOSTART` is on and every file heats with `M109`. The screen sends no `M75`. "Set to zero" (ASK, `M78 S78`), **OK**.
**ABOUT**: eight lines: printer name, its program and the day it was made (`M115`), program of the screen, Wi-Fi name and address, print space, hottest nozzle and bed.

## 6. Wizards

Common rules. A wizard is a page in the common form of 4.9: the step is the title, drawing left, text right, "Stop" until the last step. It runs between `uiWizardBegin(end)` and `uiWizardEnd(how)`, so the Pi is told "busy" (4.11) and `end()` is called on every way out. Heating is `uiWarm(nozzle, bed)`: it returns at once, the page asks `uiWarmState()` in `tick()` (waits, ready, failed, stopped). It sends `M104`/`M140`, never `M109`/`M190`: so Stop acts at once. Nozzle counts as warm at goal - 3, bed at goal - 2. No rise of 3° in 60 s: failed, "The nozzle did not get warm", "Stop", **Try again**. If a print of OctoPrint begins all the same, the wizard ends with `UI_END_FOREIGN` and **sends nothing**. Before a wizard that ends with `M500`: if other values are unsaved, the question of 3.6 comes first. `M85 S0` at the start if it is not 0, the old value at the end.

| Wizard | Titles of its steps |
| --- | --- |
| HEIGHT | Get ready. It finds its start. Paper under the nozzle. Is it right? |
| FILMOVE | Warming up. Take the old one out. Put the new one in. Look at the colour. Without a new one: the first two |
| ESTEPS | Which filament is in? Make a mark. Pushing 100 mm. How far is the mark? |

### 6.1 Set it with paper (HEIGHT)

| Step | Text | Commands |
| --- | --- | --- |
| 1 Get ready | "Clean the nozzle. Empty the bed. Take a sheet of normal paper." "Stop", **Go on** | read `M851`: Z0 |
| 2 Home | "Keep your hands out." WORK | `M503` (is the map in use? no answer: it ends, nothing has moved), `G28`, `M420 S0`, `G90`, `G1 Z10 F300`, `G1 X112 Y115 F6000`, `G1 Z2 F120` |
| 3 Paper | "Keep sliding the paper. Press Closer until it rubs." "New number" F_SMALL and the new value F_VALUE ("-" until the first step). Row y 180, h 52: "1", "0.1", "0.05" (one is chosen, "Step in mm" above), "It rubs" 316, w 148 (to step 4). Bottom: "Stop", "Away", **Closer**: the bed moves here, so "Higher" and "Lower" would be wrong for one of the two, and there are no arrows | each tap `M290 P0 Z-<step>` |
| 4 Check | "The paper just rubs? The new number is -2.25 mm." "Not yet" (back to 3), **Yes, save** | `M851 Z<new>`, `G90`, `G1 Z10 F300`, `M420 S<as before>`, `M500`, `G28`, `M420 S<as before>` |

- s is the sum of all steps (minus is down). New value = Z0 + 2 + s, shown beside the drawing. Example: Z0 -2.10, s -2.15: the page shows "New number" -2.25 mm.
- `P0` keeps the stored value untouched until step 4. Start 2 mm above the assumed bed, because the old value may be wrong. The step "1 mm" goes away when s is -1 or below.
- Limits: s from +1 to -4, new value from -4 to 0. Outside: "This cannot be right. Is the sensor on the head tight?"
- `M500` stores whether the map is on, so the map is put back **before** it. `G28` switches the map on by itself (`ENABLE_LEVELING_AFTER_G28`), so the last command puts it back again.
- The way out and the saving have no Stop (`UI_STOP_NEVER`), only the emergency stop: else the map would stay as it is.
- While the wizard is open the motors stay on (`M84 S14400`, `PrintGuard.c`): Marlin releases them after 2 minutes without a move. Afterwards the normal time again.
- **Stop:** `G90`, `G1 Z10 F300`, `G28`, `M420 S<as before>`. Nothing stored. After "Get ready" nothing has moved, so nothing is sent. `G28` clears the height that was moved by `M290`.

### 6.2 Measure the bed (MAP, MAPTOOLS)

`uiAsk` "Is the bed empty?" / "The sensor taps 100 places. About 12 minutes. The bed is heated for PLA, 60°." / "Not yet", "Other", **Measure**. The kind is the one in the printer, else PLA. The shape of a bed changes with its heat, so **"Other"** opens SHEET "Heat for the map": the three kinds with their bed heat, "Other heat" (bed 0 to 115, then "Nozzle at the same time" 0 to 200, 0 is cold). B below is the chosen bed heat, H the nozzle or nothing. If the place of the map has no name yet, it gets the name of the kind.

| Job | Commands |
| --- | --- |
| Measure again | `uiWarm(H, B)`, wait, `G28`, `G29 P1`, `G29 T1` (which points are empty: those are "worked out"), `G29 P3`, `G29 T1` (still empty? then `P3` again, at most 3 times), `G29 A`, `G29 S<slot>`, `M500`, heat off, `G27 P2` |
| Measure without watching | **the same commands**, and it ends by itself: heat off, motors off, page "The map is done and saved." |
| Measure missing points | warm, `G28`, `G29 P1 C`, `G29 P3` |
| Measure edges first | warm, `G28`, `G29 P1 U`, then as the first |
| Quick check | SHEET "How many places?": "3 places", 4, 9, 16, 25, 36, 49, 64, 81. Then the heat as above, `G29 T1` (is there a map?), warm, `G28`, `G29 J<n>` (`J0`: three), "The map was tilted by <n> mm at most." |
| Fill the gaps | `G29 P3` |
| Centre the map | `G29 P5 C0`, "It was <mean> mm off." |
| Delete the map | question, `G29 P0`. "The stored copy stays until you save." |

- **`M1004` is not used.** It runs homing, heating, `G29 P1`, `P3`, `S` and `M500` as one command (`ubl.cpp:262-300`). A stop in the middle would let it go on and store a map with holes. "Measure without watching" does the same with single commands, so it can always be stopped before anything is stored.
- Slot: the one in use, else 0. Progress from `Probing mesh point n/100`; time left from the last 10 points. `Error:Probing Failed` is counted, not an end; more than 5: E5.
- The sensor sits 42 mm left of the nozzle, the nozzle goes to 240 at most: 198. The points stand at X 20, 42.2 ... 197.8, **220**. So only the last column (X 220) is not reached, `G29 P3` works it out. In Y all rows are reached (20 to 210). These numbers are in `ui_frame.h`, the sensor place comes from `M851`. POINTS and MAP show worked out points with a dotted border, POINTS also says "Front left, guessed".
- **Stop:** `M108` every 2 s until `ui <n>` comes (4.11), our small change in Marlin ends the loop after the point that is just tapped (8.5). Then, in this order: `G29 L<slot>` (the old map; with no map before: `G29 P0` and `M420 S0`), `M420 S1` if it was on, heat off, `M402 R1`. **Never `G29 S` and never `M500`** before the old map is back (N10): Marlin would store the half map with any `M500`. Without the change in Marlin the page finds out by itself (no end 20 s after `M108`) and offers the emergency stop.
- All four ways to measure (also missing points and edges first) warm up, fill, store and save the same way. Changes made by "Quick check", "Fill the gaps", "Centre the map" and "Delete the map" count as unsaved, Save stores them. "Delete the map" makes Marlin forget the place, so Save sends `G29 S<old place>` before `M500`.
- Before every measuring and before "Quick check" other changes are saved or undone (`uiSettleChanges()`): Stop loads the stored map again, and nothing may be lost with it. After that nothing counts as changed.
- The fade height is not sent: measuring does not change it (`ubl_G29.cpp`), and an old number of the screen could overwrite it. `G29 P3` always goes three times, that costs nothing and needs no reading in between.

**Edit** (POINTS): `M421 I<i> J<j> Q<±0.01>`, reads the map again after 1 s without a tap (`G29 T1`). "Go there": homing if needed, `G1 Z5 F300`, `G42 I J F6000`. "To the paper": `G1 Z0 F120` with the map on. From the first of the two on it is a wizard (the motors stay on, the Pi waits). Leaving or Stop: `G90`, `G1 Z10 F300`, the map on or off as before. A point goes to 2 mm at most.
**Stored maps** (SLOTS): 7 rows (number from `EEPROM can hold <n> meshes`), "Map 1, PLA" with the name from the screen's store, below it "In use", "Stored", "Empty" or "No room for it in this printer". Tap: "Use this one" `G29 L<n>`, `G29 A`; "Store the present map here" (ASK) `G29 S<n>`; "Name".
**Test print** (MESHTEST): filament card, thickness 0.10 to 0.40 (0.20), nozzle size 0.20 to 0.80 (0.40). `G28`, warm (by the screen), `G26 B<bed> H<nozzle> L<thickness> S<size> P5 R100`. Stop `M108` (same change in Marlin); then heaters off, `G1 Z20`, `G27 P2`. After it: "Did every circle stick?" "Bed screws", "Each point", **Yes**.

### 6.3 Bed screws (SCREWS)

Four corners around a drawing of the bed: front left 50,50, front right 190,50, back right 190,180, back left 50,180.
**Measure**: `M503` (is the map in use?), `G28`, `G30 X Y` for the four, in this order, `G27 P2`, `M420 S<as before>`. A corner without its line "Bed X:" ends it: "One corner is missing" / "Front right: the sensor does not reach it. Is its place on the page Sensor right?" Marlin itself only says "Z Probe Past Bed" and goes on. Before the first measuring "Not measured yet" stands on the bed, without dashes at the corners. The first corner is the measure; difference d = z - z1.
Text per corner: |d| up to 0.05 "OK" (ice), else "tighten 1/4 turn" or "loosen 1/8 turn": turns = |d| / pitch, rounded to eighths, at least 1/8. Bed too high: tighten. Pitch 0.7 mm (M4). Both are values of the screen: SHEET on the gear icon: "Pitch 0.7 / 0.8 / 0.5", "Turning is the wrong way round".
After "I turned them", **Measure again**. If the largest d got larger by more than 0.05: ASK "It got worse. Is it the other way round?" "No", **Yes** (stored).
All OK: "The bed is level" and "Now measure the bed map." (opens MAP).
**With paper**: `M503`, `G28`, `M420 S0`, per corner `G90`, `G1 Z5 F300`, `G1 X Y F6000`, `G1 Z0 F120`, "Turn the screw until the paper just rubs." **Next corner**, two rounds. End and Stop: `G90`, `G1 Z10`, `G28`, `M420 S1` if it was on. The motors stay on as in 6.1. `G30` switches the map off too, so Measure restores it the same way, also after Stop: as a small job of its own, because a single command is lost when the queue is full. `M420 S` of a wizard or job is not an unsaved change.

### 6.4 Tune heaters (TUNE)

`uiAsk` "Tune the nozzle at 210°?" / "It gets hot and cools down 5 times. About 6 minutes. The bed must be empty." / "Back", **Start**.
`M106 S0`, `M303 E0 S<t> C5 U1` (bed: `M303 E-1 S<t> C5 U1`, about 20 minutes). Bar: one fifth per `bias:` line. `PID Autotune finished!`: "Done" with old and new P, I, D, "Throw away" `M501`, **Keep it** `M500`. `failed! Temperature too high`, `failed! timeout`: "It did not work" with the reason, nothing kept (`M501`).
**Stop:** `M108`, then `M104 S0`, `M140 S0`, `M501`.

### 6.5 Filament (FILPICK, FILMOVE)

Four steps: Warm, Out, In, Colour. With "Take it out": two steps. From nothing in the printer: without Out.

1. **Warm.** `M104 S<of the hotter of old and new kind>`. "Warming up, 142 of 235°". "Do not touch the nozzle."
2. **Out.** Unload length U from `M603`. "Pulling the old one out." then "Take it out now." "Stop", "Stuck" (once more 10 mm in, 60 mm out), **It is out**.
3. **In.** "Squeeze the lever. Push it down until it stops." "Stop", "Will not go" (`uiTell`: "Cut the end at a slant. Make it straight. Is the old one really out?"), **It is in**. Then L mm.
4. **Colour.** 50 mm in parts. "Is only the new colour coming out?" "Stop", "A bit more" (20 mm), **Yes**.

All pushes: `M114` once gives the old E. Then per part of at most 10 mm one block of three lines, queued only if there are 3 free places: `G92 E0`, `G1 E<mm> F<speed>`, **`G92 E<old>`**. Out: 10 mm slowly (F180) first, then back at F600; in F240; colour F180. This is right in both filament modes (`M82`, `M83`), and because E is put back after **every** part, there is never a wrong E to repair: not at the end, not if somebody presses "resume" in OctoPrint in the middle, and not if a foreign print begins. The screen never sends `M82` or `M83` here (today it does and breaks a print of OctoPrint that uses `M83`).

- Below `min_ext_temp` (180) nothing is pushed (R43), below the printer's own limit neither.
- Remembered: kind in the printer, right after step 3; "Nothing" after step 2.
- End from HOME: `M104 S0`, "The nozzle cools down." End in a pause: temperature of the print again, back to PAUSED.
- **Stop:** no more parts, `M410` only if nothing is paused, then `G92 E<old>`, heater off (not in a pause).
- `M701`, `M702` and `M600` are not used by the screen: they lift Z, cannot be stopped, and ask through OctoPrint. A file's `M600` works through PROMPT.

**The door for P1:** `filmoveOpen(kind, inPause)` opens it over PAUSED. The end in a pause heats to `uiPausedTargets()` and closes; PAUSED is on top again and reads `filmoveResult()` (done, stopped, failed). In a pause it never sends `G28`, `G27`, `M410`, a heater off or `M84`.

### 6.6 Push or pull (PUSH) and Measure the extruder (ESTEPS)

PUSH: lines "Length" 1, 5, 10, 50; "Speed" 1 to 10 mm/s (3). "Pull", **Push**. Not warm: "Warm it up first" with the three kinds. Same commands as 6.5.
ESTEPS:

1. "Filament must be in." Kind, warm.
2. "Make a mark on the filament, 120 mm above the head." **Done**
3. 100 mm in ten parts of 10 at F60, blocks of 6.5. 100 s, bar.
4. "How many mm are left to the mark?" value 0 to 60, step 0.5, normal 20. New = old x 100 / (120 - left). Shown: "93.0 becomes 95.4". **Use it** `M92 E<new>`, then the question of 3.6. More than 15 % change: "This is a lot. Measure again."

### 6.7 Vibration (VIB, SHAPE)

`Vibration.c` stays as it is: states, times, R31 to R37. New is the look: the picture of the shaking head, percent and a bar, "Shaking left and right", "Keep your hands out. Do not switch off.", only Stop. Texts of `VibrationMenu.c` stay, without the line breaks.
Idle page: two cards with the numbers of the last test, "Left, right 52 Hz" and "Front, back 38 Hz", "By hand" 180 (SHAPE), **Test again**. The chart 448 x 112 with the curves (word `CURVE`, 8.6) needs 0.6 KB. It is the first thing to go if space is short (8.8): `PI_CURVES 0` in `PiLink.h`. No values: "Not measured yet". No sensor or no Pi: the reason and "By hand".
The approved drawing has "Save" there. The test saves by itself, so this button became "Test again".
**By hand** (SHAPE, "Shake left and right"): `uiAsk` "Is everything tight?" / "It gets loud for about 3 minutes. Watch when it shakes most." / "Not yet", "Change", **Start**. "Change" opens SHEET: "From" 5 to 50 Hz (5), "Up to" 60 to 200 (100), "Strength" 10 to 60 (60), "Hold each tone" 1 to 8 (5), "Time for double" 20 to 60 s (40).

- One command, because Marlin sets all values back when a test ends: `M495 X F<from> T<to> O<time> A<strength> C<hold> S`. `rtg.start()` homes, goes to the middle and then **returns at once**; the test runs in the background (`stepper.cpp`, `rtg.isActive()`).
- So the job is not finished with the "ok". `more()` stays true for log2(to / from) x time (5 to 100 with 40 s: 173 s) + 5 s. The page shows "about 38 Hz", worked out from the time since the "ok", and the button "Now it is worst", which remembers this number and offers it afterwards as "Calm X". It is pale below 20 and above 100 Hz, because `M593` of this table takes no other number.
- Then `M496`. The only two good answers are `No active Resonance Test to abort.` (it had ended) and `Resonance Test aborted.` (it had not). Anything else, or nothing: E8, then the message "Does it still shake?", which stays until it is pressed and says to switch the printer off.
- **On every way out except FOREIGN and HALTED: `printGuardFreeHead()`** (R3), because a stopped test leaves the head held. After it the printer is not homed; `uiHomed()` is false, MOVE and the wizards home first.
- Stop before the "ok" (it still homes): wait, then `M496`. In `sim_printer.c` the test is a background task with its own clock.

X twist is not offered: it is switched off in Marlin (2.2), the bed map covers it.

### 6.8 Repeat test of the sensor (SENSOR)

ASK "The sensor taps the same place 10 times." (4 to 50.) `M503`, `G28`, `M48 P<n> X112 Y115 V2` (V2: it counts, "3 of 10"), `G27 P2`, the map as before. Result `Standard Deviation`: up to 0.02 "Good", up to 0.05 "Just good enough", above "Not good. Is the sensor tight and clean?" Marlin cannot stop `M48`: after Stop it says "It finishes this step first." and shows no result.

### 6.9 Settings on the stick (SAVE)

Copy: `M503 S0` between two marks, written to `printer-settings.gcode`, first line `; Ender 5 settings, <MACHINE_TYPE from M115>`, "Ender-5 SKR V1.3". No date: the screen does not know it. It is written as `printer-settings.new` and gets its name when it is whole, the old file becomes `printer-settings-old.gcode`. So a full stick or a power cut leaves the last good copy.
Load: the whole file goes through the same reader as the answers of the printer, into a list of its own (`uiCopyRead()`, no waiting in between). **No line of the file is ever sent.** For each row `uiCopyRow()` says: the same already, send it, **outside the limits** (`M906 X3000`), or motor values of another board. Then the page shows what will happen, before anything is sent: "Copy of Ender-5 SKR Mini E3 V3.0. 14 values change." and, if there are any, "2 values are not possible and are left out:" with their names. "Back", **Load it**. The commands are made from the table, one by one, waiting for each. Quiet mode is sent for each of the four motors, on or off, so a loud X comes back too. Locked rows, `M104` and everything else in the file have no effect. Another board: "Motor strength and quiet mode are left out." It counts as unsaved. The bed map is not in it: "Measure the bed afterwards."

Factory values: `uiAsk` "Back to factory values?" / "The nozzle height and the bed map are kept. Make a copy first." / "Do it" red, "Copy first", **Back**. Before: `M503`, from it `M851` and the place of the map in use ("Active Mesh Slot n", `settings.cpp:4186`). `M502` then sets the place to -1 and the map to zeros in memory; the stored copy stays. After it: `M851 X Y Z`, `G29 L<slot>` if there was one, `M420 S1` or `S0` as before. Unsaved until Save. If there was no map, MAP says "Not measured yet" and not "Flat".

## 7. Safety rules and where they live

The code of `PrintGuard.c`, `TurnOff.c` (except `fault`), `Vibration.c`, `WiFiLink.c`, `WiFiPort.c` is **not changed** except for page names, `uiMotorSeconds()` in place of the 120 in `PrintGuard.c` (lines 93 and 395) and `uiPrinterInUse()` in `WiFiPort.c:46`. The pages call it.

| Rules | Page or file | Test (today's name) |
| --- | --- | --- |
| R1 to R5 Stop always ends, no other question meanwhile | STOPASK, STOPPED call `abortPrint()` as today. The emergency stop that appears after 3 s is a state of STOPPED, 5.9. `ui_dialog.c` holds the queue while `printGuardStopBegin()` is active | stop-dead-host, stop-dead-heating, stop-host, stop-slow, stop-race, stop-printer-dead, check-stop* |
| R6, R20 late or double messages | `AckHandler` patch stays | busy, start-twice |
| R7, R8, R9 start, cancel, park | locked rows in S_PRINT, X at least 26 in the row "Pause: place X", defaults in `Configuration.h` patched | config, new: defaults |
| R10 to R16 pause and resume | PAUSED, PRINT (Pause pale while `printGuardHolds()`) | pause*, marlin-pause* |
| R17, R18 two sources | unchanged | busy* |
| R19 "Is it still printing?" | `uiAskLater`: "End the print" red, **Wait** | dead-host-question |
| R21 to R27 Turn off | OFF. After a fault (PROBLEM is open) no waiting for a cool nozzle, only for the Pi. On E8 both heaters go off first, 8.10 | turn-off*, turn-off-fault, silent-off, silent-octo |
| R28 to R30 helper question, refused while printing | `uiMayOpen()` first in every page function | menus, new: gates |
| R31 to R37 vibration | VIB | vibration* |
| R38 to R40 link | unchanged, new words in `PiLink.c` | ports, test_link |
| R39 password | KEYS wipes its field, PASS its copy | keyboard, wifi |
| R41 at most 240 / 115 | PAD limits, HEAT, KINDS, TUNE, MESHTEST, ADJUST, OWN; and once more in `uiTarget()`, the only function that sends a target | random-touch, new: limits |
| R42 page depth 16 | 2.1 | random-touch |
| R43 nothing pushed below 180 | `uiPush()`, the only function that pushes filament | menus, new: cold |

New rules from this design:

| | Rule |
| --- | --- |
| N1 | Nothing says "cool" without a fresh report below 50 (nozzle) and 40 (bed) |
| N2 | No line that came from the printer or from a file on the stick is ever sent. It is read into the table, and commands are made from the table within its limits |
| N3 | A move by hand is one block `G91`, `G1 ...`, `G90`. It is only queued if there are 3 free places, so `G91` never stays alone |
| N4 | Every wizard and job has one `end()`, called on every way out, also when a print starts |
| N5 | `G92 E<old>` behind every part that is pushed, in the same block. No page sends `M82` or `M83`. `G90` and `M82` go out once, before the first line of an own print |
| N6 | `M500` is never sent by a page while other changes are unsaved, except after the question of 3.6 |
| N7 | After a halt nothing is sent and the page never looks normal, until the printer says "start", or "ok" after `M999` |
| N8 | Motor current at most 800 mA. Case fan at least 50 % while motors run **and by itself always on**; both together are tested in `check.py` |
| N9 | Files, notices, prompts and names from outside are drawn as text only, cut to their place, never used as a format string |
| N10 | `M500` is never sent while the map in memory is half measured. After a stop the old map comes back first |
| N11 | `M410` only while `G0` or `G1` runs, never while something homes or taps, never in a print |
| N12 | When a print of OctoPrint begins, nothing of a job or wizard is sent any more, except `M211 S1` if the edges were off |
| N13 | While a job or wizard runs, the Pi is told "busy", but never while a print of OctoPrint runs or is paused |
| N14 | After a connection only questions are sent. Everything else waits until it is known that nothing prints |
| N15 | `uiAsk()`, `uiSheet()`, `uiEdit()` only from `tap()` |
| N16 | `M211 S1` when the helper area closes and before each own print. `M85 S0` in a wizard, a pause and an own print |
| N17 | A print of OctoPrint that the screen did not see begin is taken over from `LIVE`, and one whose end it did not hear is closed, 5.9 |
| N18 | A line that got lost is sent again only when the printer says that it is missing. After Stop never. 5 minutes without an answer in an own print: heaters off, 8.10 |
| N19 | When the printer has started again, not one line of the old print reaches it. The screen says so, 8.10 |

## 8. Files

### 8.1 New folder `tft/UI/` (goes to `TFT/src/User/UI/`)

| File | Content | Owner |
| --- | --- | --- |
| `ui.c`, `ui.h`, `ui_port.c`, `ui_store.c/.h` | engine, from `E/src/` | P0 |
| `ui_art.c`, `ui_art.inc` | pictures of more than one colour, 8.3 | art |
| `ui_assets.h`, `ui_builtin.h`, `ui_corner.h`, `SettingsTable.inc`, `ui_pageids.inc` | made by scripts, in git | P0 |
| `ui_kit.c/.h` | section 4.1 to 4.10 | P0 |
| `ui_keys.c` | KEYS, PAD, from `TextInput.c` | P0 |
| `ui_dialog.c` | ASK, queue, SHEET, PROMPT, PROBLEM, MESSAGES. Replaces `Popup.c`, `Notification.c`, `NotificationMenu.c` with the same function names | P0 |
| `ui_printer.c/.h` | reader and table, copy, unsaved, jobs, warm up, `uiTarget`, `uiPush`, `uiMove`, heat log, names of parts | P0 |
| `ui_prefs.c/.h` | store of 8.4 | P0 |
| `ui_glue.c/.h` | what the backend wants from BTT's menus (`E/size/needed.txt`) and from the files that go now (8.2) | P0 |
| `ui_pages.h` | page ids, all prototypes, `uiMayOpen` | P0 |
| `ui_frame.h` | **the settings file of the printer frame**: corners, centre, reach of the sensor, names. The same for both boards | P0 |
| `PageHome.c` | ASSETS, CONNECT, HOME, MORE | P0 |
| `PageFiles.c` | FILES, STICK, READY | P1 |
| `PagePrint.c` | WARM, FIRST, PRINT, ADJUST, ADJUST2, STATUS, PART, STOPASK, STOPPED, PAUSED, DONE | P1 |
| `Pictures.c/.h` | picture from the Pi and QOI from the stick into the slots. There already: `picState()`, `picStickKey(path)`, `picName(path, out, size)` | P1 |
| `PageFilament.c` | FILPICK, FILMOVE, KINDS, PUSH, ESTEPS | P2 |
| `PageHeat.c`, `PageMove.c` | WARMUP, HEAT, TUNE. MOVE | P2 |
| `PageMesh.c` | BED, MAP, POINTS, SLOTS, MAPTOOLS, MAPSET, MESHTEST | P3 |
| `PageHeight.c` | HEIGHT, SCREWS, SENSOR | P3 |
| `PageSettings.c` | HELPER, SETTINGS, S_*, CHOP, SAVE, BRIGHT, SCREEN, CABLE | P4 |
| `PageSystem.c` | SYSTEM, ABOUT, STATS, SWITCHES, CARD, TERMINAL, RESTART, OWN | P4 |
| `PageWiFi.c`, `qr.c` | NETS, PASS, JOIN, ONLINE | P5 |
| `PageOff.c`, `PageVibration.c` | OFF. VIB, SHAPE | P5 |
| `PiLink.c/.h` | new words: LIVE, LIST, FILE, PIC, GET, START, DELETE, CURVE. No screen code, as `WiFiLink.c`. LIVE also needs the day of the week (1 Monday to 7 Sunday, 0 not known): PRINT writes "Ready Wed 22:50" | P5 |

`tft/WiFi/` has the new `LineGuard` (8.10) and keeps `PrintGuard`, `TurnOff`, `Vibration`, `WiFiLink`, `WiFiPort`, `Maintainer`. Deleted: `SimplePage`, `TextInput`, `TurnOffMenu`, `VibrationMenu`, `WiFiMenu`.

### 8.2 `hooks.patch` and files of BTT

- `platformio.ini`: `-ITFT/src/User/UI`, and in `default_src_filter` of the environment, not compiled any more: `Menu/*`, `API/UI/ListManager.c`, `ListItem.c`, `Numpad.c`, `GUI.c`, `ui_draw.c`, `API/menu.c`, `API/Notification.c`, `Touch_Encoder.c`, `ModeSwitching.c`, `boot.c`, `Language/*`, `ST7920`, `HD44780`, `MarlinMode`, `spi_slave`, `RRF*`, `Json*` (these give the 101 KB of `ENG` section 3), and now also `MachineParameters.c`, `PowerFailed.c`, `LCD_Encoder.c`, `ProbeHeightControl.c`, `LevelingControl.c`, `AddonHardware.c`, `LED_Event.c`, `ProbeOffsetControl.c`, `HomeOffsetControl.c`. `Knob_LED.c` stays.
- **The nine files that go leave 18 names that others call.** Without this table the link stops:

| Name | Called by | Instead |
| --- | --- | --- |
| `FIL_BE_CheckRunout`, `FIL_FE_CheckRunout`, `FIL_PosE_ClearSendingWaiting`, `FIL_SFS_SetAlive` | FlowControl, CmdHandler | calls deleted: there is no filament sensor |
| `PS_ON_On`, `PS_ON_Off` | CmdHandler (`M80`, `M81`) | calls deleted: the printer has no such relay |
| `LCD_Enc_CheckState`, `LCD_Enc_CheckSteps` | LCD_Dimming, FlowControl | one line in `ui_glue.c`: knob turned or pressed wakes the display |
| `LED_CheckEvent` | FlowControl | call deleted |
| `levelingSetProbedPoint` | AckHandler | branch deleted; SCREWS reads `Bed X:` through `uiListen()` |
| `getParameter`, `setParameter` | AckHandler, CmdHandler, `coordinate.c` | the branches for parameters go. `coordinate.c:93` divides by the steps of the filament motor: takes the value of the row "Steps filament" |
| `powerFailedCache`, `powerFailedCreate`, `powerFailedDelete`, `powerFailedInitRestore`, `powerFailedLoad`, `powerFailedSetRestore` | Printing | calls deleted: a print cannot go on after a power cut on this printer |

- `Settings.c`: `setupMachine()` sends nothing any more (today `M503 S0`, `G90`, `M82`), and `AckHandler.c:421-430` only `M115`. `WiFiPort.c:46`: `uiPrinterInUse()`. `PrintGuard.c:93` and `395`: `uiMotorSeconds()`. `Printing.c`: `G90`, `M82`, `M211 S1`, `M85 S0` before the first line of an own print.
- `PrintGuard.h`: new `printGuardStops()`, true while a Stop is carried out. `NORMAL_MOTOR_SEC` is now `uiMotorSeconds()`.
- The start of a print, own or from the Pi, sets the pages back to HOME and PRINT.
- Stay from today: all changes in `AckHandler`, `CmdHandler`, `FlowControl`, `Printing`, `SerialConnection`. Go: all changes in `Menu/*.c` and `API/menu.c`.
- New: `uiPrinterLine()` in `parseAck()`; the branches of `AckHandler` for parameters, UBL texts, PID, `M48`, `M710`, MPC, RepRap, Smoothieware and prints from the board card go; in `config.c` the keys of 2.3 that go; answer to `M73` also for prints from the Pi; `SERIAL_PORT_3_RX_QUEUE_SIZE` 1024; page names of `FUN` 11.6 replaced by `uiShows(PAGE_X)`; start in `HW_Init.c` (`ENG` section 7), no renaming of `TFT35`; `M82` at the end of a print goes.
- Lost lines, 8.10: each line goes out through `lineSend()`, each line of the printer goes through `lineAnswer()` first. BTT's `command_checksum` with its repeat, its handling of "Resend" and `InfoHost_HandleAckTimeout()` go.
- `Fatfs/diskio.c`: a USB stick that is in but does not answer has a time limit, 8.10.
- **Defaults** in `Configuration.h` get the values of our `config.ini` (`FUN` 12.1): port 3 on, 240 / 115, no emulated `M600` and `M109`, start and cancel code on, pause at 26 / 220. The test `defaults` reads both and compares every key. `PARA_SIGN` and the calibration stay.
- `config.ini`: `onboard_sd:0` stays (2.2, card_print), knob colour 0. The colour lines and the menu lines go. Values of the file overwrite changed values of the screen only when the file is a new one (its checksum is kept in the prefs).

### 8.3 Pictures: `tft/assets/`

`make_ui.py` (from `E/src/`), `screens.py` parts with the icon paths, fonts with `OFL.txt`, output `ui.bin`. New: section "help" with all help lines and usual names, and `UI_HELP_ID` (checksum over page, code, name, help of all rows **in their order**, made by `check.py`) in `UI_ASSET_IDS`. Test: two rows change places, the old `ui.bin` is refused. P0 owns script and output. The offset of the section stands at byte 36 of the head. **Pictures of more than one colour** (`art.py`): `uiArt()` and its relatives in `UI/ui_art.c`, names in `UI_ART`, places of all pages in `assets/README.md`. They stand free on the page; the boxes in `layouts.py` show only their place. WARM shows 25 points instead of 100, calmer and easier to see. Checks: `test/test_assets.py`, `test/test_art.c`. `Barlow-Bold.ttf` is used if it is there, else bold is imitated (as in the proof).

`build.ps1` copies the firmware, `config.ini`, `TFT35/ui.bin` to `output/Screen`. Nothing of BTT's theme.

### 8.4 Store of the screen (`ui_prefs`)

W25Q64 at 0x200000 and 0x201000, one 4 KB sector each. Always written into the older one, with number and CRC-32 last. So a power cut keeps the old values.
Content (version 1, about 1.5 KB, structure `UI_PREFS` in 9.2): 3 kinds (name 8, words 16, material, nozzle, bed, colour), kind in the printer, seconds for the motors, which points of each map were worked out, theme, slot names 7 x 12, own buttons 6 x (name 14 + commands 90), pitch, direction, fade height wish, last files key, checksum of `config.ini`, step sizes. A new version reads the old one by its length.
A screen whose saved settings do not fit (`config_sign`) gets our normal values, it never stops at the start.
Normal: PLA 205/60, PETG 235/75, TPU 225/45. Written at most every 2 s, never during a print of the own stick between two reads of the file.
Everything of `infoSettings` stays where BTT keeps it.

### 8.5 Marlin

`marlin/changes.txt`: `set CUSTOM_MACHINE_NAME "Ender-5 SKR V1.3"` (`M115` has no other field that tells the board, the copy of the settings needs it. On the other branch "Ender-5 SKR Mini E3 V3.0"), `on CONTROLLER_FAN_EDITABLE`, `on EDITABLE_HOMING_FEEDRATE`, and `off M73_REPORT_SD_ONLY` after `on M73_REPORT`.
`marlin/marlin.patch`, three small pieces. `apply.py` puts them on the clean source, and the whole firmware was built with it: 204,956 bytes of flash and 24,408 of RAM on the Mini, before 203,664 and 24,388, so +1,292 and +20. On the SKR V1.3: 178,020 of 475,136 and 19,364 of 32,736. Not run on a printer.

1. `gcode/lcd/M73.cpp`: `PORT_REDIRECT(SerialMask::All);` in the report, so the screen gets the minutes of a print from the Pi.
2. **An own mark for "stop"**, `MarlinCore.h`: `static bool user_stop;`, set in `end_waiting()`, which `M108` calls at once through the emergency parser (`feature/e_parser.cpp:210`).
   `feature/bedlevel/ubl/ubl_G29.cpp`, `probe_entire_mesh()`: `marlin.user_stop = false;` before `do {`, and first in the loop
   `if (marlin.user_stop) { SERIAL_ECHOLNPGM("Mesh only partially populated."); probe.stow(); return restore_ubl_active_state(); }`.
   `gcode/bedlevel/G26.cpp`: `marlin.user_stop = false;` after `ui.capture()`, and `if (marlin.user_stop || TERN0(...user_canceled())) goto LEAVE;` in the three places.
      A point that had been marked as "being measured" when it was stopped becomes empty again (`HUGE_VALF` to `NAN`), or the map could never be used.
   The first idea, `heatup_start()`, was wrong: while that flag is set `AutoReportTemp::report()` sends no temperatures (12 minutes without a number on the screen, and the guard of the screen would call them old), and in `G26` nothing would clear it.
3. `gcode/feature/cancel/M486.cpp`: today `if (parser.seen_test('A')) return;`. New: before the return `PORT_REDIRECT(SerialMask::All);` and `SERIAL_ECHOLNPGM("Part ", <active part>, " ", <name>);`. The state of the print does not change.
`M410` needs no change: the screen never sends it while something homes (N11).

**The layout of the settings memory changes** (two new options). After the update Marlin loads factory values. Order for the guide: copy to the stick with the **old** firmware by `M503` in OctoPrint, install, load the copy (its codes are the same), check nozzle height, measure the bed, Save.

### 8.6 Raspberry Pi and OrcaSlicer

- `pi/printer_wifi.py`, new `pi/picture.py`: all of `PI` sections 3 to 7, 11, 12. One change: **the Pi always makes S and L from the 300 x 300 PNG** and ignores QOI.
- New word `CURVE <X|Y>`, answer `CURVE <X|Y> <80 hex>` (89 bytes): 40 heights from 15 to 120 Hz in equal steps, 0 to 255 of the highest. `CURVE X -` if there is none. The full test writes them into its result file, the plugin gives them with its status.
- `docs/PROTOCOL.md`: the eight new words. `HELLO 1` stays.
- `orcaslicer/make_presets.py`, `convert()`: printer `"thumbnails": "176x176/QOI, 300x300/PNG"`, process `"exclude_object": "1"` (marks for PART). Tests that expect the empty value change. The presets of the other branches (`../orcaslicer/`) are not touched. Every computer imports the presets again; files sent before have no picture.
- QOI on the stick: `Pictures.c` looks for `; thumbnail_QOI begin 176x176` in the first 64 KB, reads Base64 as a stream, twice (first border and brightness, then the pixels), 11 steps of brightness with the mean colour of the picture for each, and 4 steps for the soft edge. It makes both sizes from the one picture: L at most 176 x 150, S at most 112 x 96, each pixel shared out by its area, never larger than the original. Key: checksum of name, size, date. One card after the other, 4 KB per round of the main loop.

### 8.7 Guides

`docs/USER-GUIDE.md` for the person who prints, `docs/FIRST-START.md` for the helper (with the order of 8.5 for updates). Their pictures come from the tests: `test/guide_pictures.py`.

### 8.8 Program space

Limit 224,000 bytes of the 229,376 in the chip. **Now, with every page: 223,368 bytes in the finished firmware, 632 in reserve, 46.7 KB of RAM. The next change must first save something.** `build.ps1` and `test/size.py` give the same number; once they were 12 bytes apart, what counts is `build.ps1`. The three options of point 0 below are built in. `test/size.py` links for the real processor with GCC 7.2.1, -Os. **Measured** when PRINT, STOPASK, HEIGHT, SCREWS and four list pages were done: 150,864 bytes, 40.5 KB of RAM.

| Real page, measured | Bytes |
| --- | ---: |
| S_SPEED, a list (edit, save and undo are in the kit) | about 20. Its rows are 20 bytes each and count for P0 |
| PRINT, drawn, all states | 1,620 |
| STOPASK, a question with a picture | 570 |
| the page while it stops, with its emergency stop | 560 |
| HEIGHT, wizard of 4 steps with 3 jobs | about 2,600 |
| SCREWS, a drawing, a job with Stop and a wizard with paper | about 2,700 |
| shared by HEIGHT and SCREWS: the job "Moving away", words | 810 |
| `Pictures.c`: which picture is there, name out of the file name | 510 |

So a wizard costs 2 to 3 KB, a drawn page 1 to 2 KB, a list nothing. The words are about a quarter of that.

| Part | Bytes now |
| --- | ---: |
| BTT, what is left of it | 66,419 |
| Wi-Fi, guards, engine | 28,426 |
| P0: kit, keys, dialogs, printer and table, jobs, parts, prefs, glue, 7 pages | 50,187 |
| P1 | 23,375 |
| P2 | 12,649 |
| P3 | 15,310 |
| P4 | 12,438 |
| P5 | 15,009 |

The rest are tables of the compiler. `test/size.py` fails above 224,000, and when a package grows by more than a few hundred bytes. It needs another work folder than `run.py`.

RAM: at most 3 KB fixed per package, P0 6 KB, 16 KB together; the start uses 34,772 bytes of 96 KB.

Taken out of BTT's part, because nothing on our screen reaches it: a computer behind the screen that reads or writes the USB stick (`M20`, `M23`, `M24`, `M28` to `M30` with the mark of the screen), and prints from the card slot inside the printer (`mygcodefs.c`). CARD still reads and deletes there.
Later also, from `AckHandler.c`: the size of the bed out of `M115` (`work:`), the steps of the motor out of `M114 D` (`Count E:`) and the messages of RepRap firmware. Nobody used these values.

Already saved: 4.5 KB of zeros in `vfs.c`, `sscanf()` for one line in `Printing.c`, and 2.9 KB: the places and colours of the drawings are in `ui.bin` now. 0.7 KB in `config.c`: keys of the same kind share one piece of code. Old and new were compared with two files, one good and one full of wrong values: the same settings.

**If it does not fit**, decided now, in this order:

0. Done, costs nothing: `-fno-move-loop-invariants -fno-schedule-insns2 -fno-inline-small-functions` in `build_flags` (built in, in `hooks.patch`). `-flto` would give 5 to 8 KB, but it threw the interrupt functions out of the program. Do not use it.
1. Curve and `CURVE` in VIB, the two numbers stay (0.6 KB). 2. Chart in HEAT, the numbers stay (0.8 KB). 3. CABLE only in `config.ini` (0.6 KB). 4. CARD (1.5 KB, the slot is inside the printer). 5. CHOP only in TERMINAL (almost nothing: it is a list). 6. Light colours (0.3 KB). 1 and 2 cost no option. What goes stays in the coverage list with the reason "TERMINAL only, no space".
7. Only if that is not enough: the 5,376 bytes between the limit and the end of the chip. They are really there (`stm32f2xxxC_0x8000_iap.ld`), but then nothing is left for later repairs.

### 8.9 What differs on the SKR V1.3

The screen (`UI/`, `WiFi/`, `hooks.patch`), `ui.bin`, the Pi's service, its plugin and the speeds in the presets are **the same**, byte for byte. Own values have only: `marlin/`, `TIMER_RATE` in `shaper/sweep.py`, names (first line of `config.ini`, OctoPrint's printer profile, notes of the presets), `test/cards.py`, `build.ps1` and the guides. No page asks for the name of the board; ABOUT only shows it.

| Point | Mini E3 V3.0 | SKR V1.3 | How the screen copes |
| --- | --- | --- | --- |
| Port to the screen | `SERIAL_PORT 2` | `SERIAL_PORT 0` | `M118 P1` is the first port on both |
| Fans | FAN1 nozzle, from 50 C; FAN2 case | nozzle fan always on, no output is left for it; case fan on HE1 (P2_04) | `M710` in `M503`, else pale: "This printer does not report it". No page switches the nozzle fan |
| Motors | drivers on the board | plug-in TMC2209, UART jumper needed | `M906`, `M569` in `M503`, `M122` |
| Shake test | timer of the motors 2 MHz | 25 MHz | Not at all: the Pi calculates the same sweep as Marlin, so `TIMER_RATE` must fit. A wrong one ends in "unclear" or in a wrong number. Compared with the program code of the built firmware |
| Older firmware without `M210`, `M710`, `M495` | possible | possible | pale rows; `M496` answers "Unknown command", VIB and SHAPE say "This printer cannot do the test yet" |
| Settings memory | own chip | in the flash of the processor: motors and interrupts stand still while it is written | `marlin.patch` waits for the end of all moves before `M500` and `G29 S`. The screen sends one line at a time and waits for "ok" |
| Name on USB | `MARLIN_STM32G0B1RE` | `Marlin_USB_Device` | both programs on the Pi look for "marlin" |
| Card slot | on the board | on the board | `Cap:SDCARD`. Read and delete only, on both |
| Restart `M997` | restarts | restarts | same page, CONNECT waits |
| Print statistics | saved every hour | after a print only | same page |
| Speeds and curves | S-curve and step smoothing off, probe 3 mm/s, for its BLTouch problem | on, 4 mm/s | no page |
| Settings copy | | | board name in the first line, 6.9 |

Each board has its own branch with a complete folder. A change in `UI/`, `WiFi/`, `hooks.patch`, `assets/`, `design/`, `test/`, `pi/` or `shaper/` belongs into both. Motor directions are a first guess here. Both are built, none was tried on a printer. The Creality 4.2.7 is not touched.

### 8.10 Lost lines between screen and printer

**The fault it is for.** BTT sends a line and waits for its "ok". If the line or the "ok" got lost, nothing was sent any more: the print stood still with a hot nozzle on it, for ever. BTT's own help for that waits 15 s without **any** line, but the temperatures come every 2 s by themselves.

**What to do depends on what got lost.** The line: send it again. Leaving it out is wrong for `G28`, `M109`, `G92`, `G90` and each move in Z. Only the "ok": do **not** send it again, or `G91` moves and `G1 E` with `M83` come twice. The screen cannot see the difference, the printer can: Marlin counts lines that have a number.

`WiFi/LineGuard.c`:

1. **Each line has a number and a sum**, `N12 G28*18`, always. Marlin refuses a damaged one and one that is too early (`Last Line: 11`, `Resend: 12`, `ok`), and says nothing about one that it has already. The last 20 lines are kept.
2. **Question.** 3 s without "ok" and without a sign of life: `N99999999`. This number is always wrong, so Marlin does nothing and says which line it wants, also while a command runs. `busy:` is a sign of life only after the printer has said once that it has our line: before that it can belong to a command of OctoPrint. Temperatures, fan and place never are.
3. **The printer wants an older line:** all from this one on go again, in order.
   **It has everything:** the command still runs, or its "ok" is gone. The second time a mark goes behind it, `M118 P1 @<number>`.
4. After a repair the "ok"s cannot be counted any more. So none counts until the mark `@<number>` comes back: then everything before it is done, and it goes on.
5. **A number far from ours** (one of the two has started again, or the digits were damaged on the way): believed only when the same number comes twice. Until then the screen asks again at once. Then `M110` sets it.
   **In an own print it means that the printer has started again:** it does not know its place and its heat any more. The print ends with the box "The print has ended", and no line of it follows. The same happens at "start" and at a line that ends with "Reset", so it is enough if one of the three arrives.
   `Last Line` and `Resend` are compared: if they do not fit together, the answer was damaged, and the screen asks again.
6. **Stop** and an emptied queue: the kept lines become `M105`, so no line of the print is repeated after Stop.
7. **No answer for 30 s:** page E8 as before, now also when only our wire is broken and temperatures still come. It closes by itself, and the print goes on.
8. **No answer for 5 minutes in an own print:** the print is given up, and both heaters are switched off, blindly at once and again when the printer answers. The box "The print has ended" says why and that the nozzle may stand on the object, then comes STOPPED. If the wire to the printer is really off, this cannot arrive. Then `HOTEND_IDLE` in Marlin switches the nozzle off after 10 minutes without filament, and the bed two hours later.

9. **`M110` of a file or of a person** goes out as `M105`: the numbers belong to the screen. Else a file that begins with `M110 N0` would never get past its first line.
10. **"Turn off" on E8:** Marlin runs on and keeps its heat, other than after a halt. So both heaters are switched off past the queue, blindly at once and again when the last page comes, and an own print is given up. Not in a print of OctoPrint: it may still run well and only the screen does not hear it, then the Pi refuses. The question comes first, and "Back" changes nothing.
11. **After a halt** nothing is asked or repaired, so the "ok" after `M999` counts.

A repair shows no window. A command that Marlin does not know is no lost line and gives no message. MESSAGES gets "A line to the printer was sent again", at most every 10 minutes: seen often, the cable is bad.

**Why not BTT's `command_checksum`:** it keeps one line only, sets the number with `M110` when that is not the one, and so drops the command. It has no answer to a line or "ok" that is gone without a word, and it opens windows. Its row in CABLE is gone, because the numbers cannot be switched off any more (2.3). `advanced_ok` still works, several lines may be on the way.

**Without a number** go: what is sent before the connection, lines above 80 characters (Marlin takes 96 with number and sum), and lines with `;` or `\` (Marlin cuts there, the sum would be wrong). A lost one of these is left out after 6 s. Also `M108`, `M112`, `M410`, `M876` past the queue: `M108` and `M410` are repeated by the job, the others come from a button and can be pressed again.

**What cannot be repaired:** messages that the printer sends by itself, only once, for example the question of `M600`, and a value in the list of `M503` that is damaged and still looks like a value.

**USB stick.** BTT waits without a limit for a stick that is in but does not answer. The whole screen stands still then, also Stop. Now one transfer has 3 s. Then the stick is found again as if it had been pulled out and put in (up to 8 s), and the same piece is read again. After about 10 s, at most 14, it is a read error as before: the print is stopped with its message. Tried on the PC against a made-up stick, not on a real one.

## 9. Work packages and shared headers

### 9.1 Packages

The files were written in six packages. The names are still used: `test/size.py` gives each one a limit, `pages.py` says which page belongs to which.

| Package | Files | Pages |
| --- | --- | --- |
| **P0** frame | all of 8.1 with P0, `hooks.patch`, `config.ini`, `assets/`, `design/` | ASSETS, CONNECT, HOME, MORE, PROMPT, PROBLEM, MESSAGES |
| **P1** print | `PageFiles.c`, `PagePrint.c`, `Pictures.*` | FILES, STICK, READY, WARM, FIRST, PRINT, ADJUST, ADJUST2, STATUS, PART, STOPASK, STOPPED, PAUSED, DONE |
| **P2** heat, filament, move | `PageHeat.c`, `PageFilament.c`, `PageMove.c` | WARMUP, HEAT, TUNE, FILPICK, FILMOVE, KINDS, PUSH, ESTEPS, MOVE |
| **P3** bed | `PageMesh.c`, `PageHeight.c` | BED, MAP, POINTS, SLOTS, MAPTOOLS, MAPSET, MESHTEST, HEIGHT, SCREWS, SENSOR |
| **P4** settings | `PageSettings.c`, `PageSystem.c` | HELPER, SETTINGS, S_*, CHOP, SAVE, BRIGHT, SCREEN, CABLE, SYSTEM, ABOUT, STATS, SWITCHES, CARD, TERMINAL, RESTART, OWN |
| **P5** link | `PageWiFi.c`, `qr.c`, `PageOff.c`, `PageVibration.c`, `PiLink.*` | NETS, PASS, JOIN, ONLINE, OFF, VIB, SHAPE |

### 9.2 The shared headers

They are real files in `tft/UI/` and are pasted here by `make.py`. The start list of pages is `ui_pagelist.inc` (from `pages.py`).

`ui_printer.h` (P0):

```c
// Everything between the pages and the printer.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

// ---- table of settings
typedef struct { const char * name, * code; int16_t min, max, step, def; uint8_t unit, scale, flags, page; } UI_ROW;  // 20 bytes
enum { F_CONFIRM = 1, F_NOPRINT = 2, F_GROUP = 4, F_EXPERT = 8, F_LOCKED = 16, F_ZERO = 32, F_NEWPAGE = 64 };
#define UI_ROW_COUNT 123
#define UI_UNKNOWN INT32_MIN
extern const UI_ROW uiRows[UI_ROW_COUNT];
extern int32_t uiValue[UI_ROW_COUNT];             // shown value x 10^decimals, UI_UNKNOWN: not in this printer or not read yet
extern bool uiUnsaved, uiMapChanged;
uint8_t uiRow(const char * code);                 // "M92 E" -> its row
void uiCommand(char * out, uint8_t row, int32_t value);  // the command for a value, for the steps of a job. 64 bytes, no line end
const char * uiUnit(uint8_t row);                 // "mm/s". "T": on or off. "dark/light": the words of a choice
bool uiAllowed(uint8_t row, int32_t value);       // the only gate for editor, pad and copy
int32_t uiStepped(uint8_t row, int32_t value, int32_t by);
void uiPrinterLine(const char * line);            // first line of parseAck()
bool uiLineIsOurs(void);                          // AckHandler: this line answers a question of ours, no message for it
void uiPartSent(const char * gcode);              // CmdHandler: every M486 that goes out

typedef enum { UI_READ_NONE, UI_READ_WAITS, UI_READ_RUNS, UI_READ_DONE, UI_READ_SILENT } UI_READ;  // WAITS: the printer is busy with a long command
void uiRead(uint8_t page);                        // asks for the rows of a page. A second call while one runs does nothing
void uiReadEnd(void);                             // the page closes: the answer is dropped, nothing more is asked
UI_READ uiReadState(void);
typedef enum { UI_SENT, UI_FULL, UI_REFUSED } UI_RESULT;  // FULL: no place in the queue, notice "The printer is busy. Try again."
UI_RESULT uiSend(const char * gcode);             // one line into the queue of BTT (storeCmd), says when it is full. The pages use only this one
UI_RESULT uiSet(uint8_t row, int32_t value);     // REFUSED: outside of the limits, not now, or its value was not read yet
void uiListen(bool (* line)(const char * text));  // one page at a time gets all lines, for M119, M122, M20. NULL, or line() gives false: end

// ---- heat
bool uiTarget(uint8_t heater, int16_t degrees);   // the only way to a target. false: above 240 / 115
typedef enum { UI_WARM_OFF, UI_WARM_WAITS, UI_WARM_READY, UI_WARM_FAILED, UI_WARM_STOPPED } UI_WARM;
void uiWarm(int16_t nozzle, int16_t bed);         // -1: leave it. Returns at once, the state is asked in tick()
UI_WARM uiWarmState(void);
void uiWarmEnd(bool off);                         // off: the heaters that uiWarm() switched on go off
bool uiSafeToTouch(void);                         // fresh report, nozzle below 50, bed below 40
int16_t uiHeatLog(uint8_t heater, uint8_t ago);   // 112 values, one every 2 s, 0 is the newest. -1: none
bool uiPausedTargets(int16_t * nozzle, int16_t * bed);  // of the print that is paused

// ---- moves and filament
bool uiHomed(void);
bool uiMove(char axis, int32_t hundredths, uint16_t feed);  // one block G91, G1, G90. false: no 3 free places, or not allowed
bool uiPushBegin(void);                           // asks the printer for its E. Until the answer is there uiPush() gives false: try again
bool uiPush(int8_t mm, uint16_t feed);            // the only way to push filament, one block G92 E0, G1 E, G92 E<old>. false: colder than allowed, or no 3 free places
void uiPushEnd(void);                             // forgets the old E. Nothing to send: uiPush() puts E back after every part
bool uiCommandMayBreak(const char * running);     // true only for G0 and G1: M410 is allowed. While anything homes or probes it is a halt

// ---- one job at a time, 4.11
enum { UI_END_DONE, UI_END_STOPPED, UI_END_FAILED, UI_END_FOREIGN, UI_END_HALTED };  // FOREIGN and HALTED: send nothing, only set the screen back
typedef enum { UI_STOP_NEXT, UI_STOP_MOVE, UI_STOP_M108, UI_STOP_M496, UI_STOP_NEVER } UI_STOPHOW;
typedef struct
{
  const char * title, * text;
  const char * (* next)(uint8_t step);            // one command, NULL: finished. May look at values that were read before
  bool (* line)(const char * text);               // every answer. false: it went wrong
  bool (* more)(void);                            // NULL, or true while a command goes on behind its "ok" (M495)
  void (* end)(uint8_t how);                      // always called, once
  uint16_t (* permille)(void);                    // NULL: only a moving time
  UI_STOPHOW stop;
  void (* progress)(char * text, uint8_t size);   // NULL, or "12 of 100, about 10 min" over the bar
  void (* draw)(void);                            // NULL, or a drawing of 206 x 170 at 16, 56. The text stands beside it then, and there is no bar
} UI_JOB;
// title NULL: no page of its own, the wizard that starts it shows the text and has Stop itself (uiJobStop()).
// What Stop sends is found out from the command that runs, 4.11. "stop" only says what is not possible: UI_STOP_NEXT sends nothing,
// UI_STOP_NEVER has no Stop at all. line() gets a line "Error:" too, true then means: I know it, go on. NULL or false: the job has failed.
// After M495 end() has to call printGuardFreeHead(), except for FOREIGN and HALTED
void uiJobFail(void);                             // from next(): what the job needs is not there. Say why with uiTell(). It ends with UI_END_FAILED
void uiJobStop(void);                             // what Stop does. end(UI_END_STOPPED) comes when the command that runs has ended
bool uiJobStopping(void);
const char * uiJobStopText(void);                 // "It finds its start first. Then it stops."
bool uiJobStart(const UI_JOB * job);              // false: something prints or another job runs
bool uiJobRuns(void);
const char * uiJobCommand(void);                  // the one that runs now, "" if none
bool uiPrinterInUse(void);                        // own print, job or wizard: what WiFiPort tells the Pi as BUSY. false while a print of OctoPrint runs or is paused, or the Pi would cut it off

// ---- save, map, parts, faults
typedef enum { UI_SAVE_IDLE, UI_SAVE_RUNS, UI_SAVE_GOOD, UI_SAVE_BAD } UI_SAVE;
void uiSave(void);
void uiUndo(void);
UI_SAVE uiSaveState(void);
#define UI_NOPOINT INT16_MIN
void uiMeshRead(void);                            // G29 T1
const int16_t (* uiMesh(void))[10];               // [column][row], 0.001 mm. NULL: not read yet. All UI_NOPOINT: there is no map (Marlin has only zeros)
bool uiMeshMeasured(uint8_t i, uint8_t j);        // false: worked out from its neighbours
void uiMeshNote(int8_t slot);                     // between G29 P1 and G29 P3, after uiMeshRead(): remembers which points are empty now
int8_t uiMeshSlot(void);                          // -1: none

// ---- settings on the stick, factory values, zero place: 6.9 and 3.6
typedef enum { UI_COPY_IDLE, UI_COPY_RUNS, UI_COPY_GOOD, UI_COPY_NOSTICK, UI_COPY_NOFILE, UI_COPY_BAD } UI_COPY;
void uiCopyWrite(void);                           // values of the printer -> printer-settings.gcode on the stick
void uiCopyRead(void);                            // reads the file. Nothing is sent. After it: what would happen
UI_COPY uiCopyState(void);                        // of both
typedef enum { UI_COPY_SAME, UI_COPY_SEND, UI_COPY_OUTSIDE, UI_COPY_MOTOR } UI_COPYROW;  // outside: not possible, left out. motor: of another board, left out
UI_COPYROW uiCopyRow(uint8_t row);
uint8_t uiCopyCount(UI_COPYROW what);
const char * uiCopyFrom(void);                    // "SKR Mini E3 V3.0" of the first line, "" if it has none
bool uiCopyLoad(void);                            // sends the rows of UI_COPY_SEND, one after the other, as a job. It counts as unsaved
void uiCopyForget(void);                          // the page closes
bool uiFactory(void);                             // M502 as a job, nozzle height and map are kept. Ask before it
bool uiZeroHere(void);                            // M428 as a job, checked and taken back if it is too far. Ask before it

// ---- parts of the print
uint8_t uiPartCount(void);                        // names of M486, at most 32
const char * uiPartName(uint8_t part);
bool uiPartLeftOut(uint8_t part);
int8_t uiPartNow(void);                           // -1: none, or not known (a print of OctoPrint)
void uiShowProblem(uint8_t code, const char * text);  // 1 to 9, see 5.10. text: the printer's own words, or ""
bool uiHalted(void);                              // N7: the printer has stopped. Nothing goes to it any more, the queue is thrown away
void uiHaltEnd(void);                             // the printer has started again: from now on commands go out
void uiPrintLost(const char * why);               // an own print cannot go on. Sends nothing, says it with a message
void uiPrinterAgain(void);                        // the printer has started again: ends an own print
extern bool uiHaltAsks;                           // M999 was sent: the first "ok" ends the halt. After a full halt none comes
```

`ui_kit.h` (P0):

```c
// Parts that every page uses, section 4. All drawing functions are called in paint().
#pragma once
#include <stddef.h>
#include "ui.h"

// ---- question. The safe answer is yellow and right, the dangerous one red (or plain) and left. Everywhere
typedef struct { const char * question, * text, * left, * middle, * right; UI_KIND leftKind; UI_ICON icon; } UI_ASK;  // middle NULL: two buttons. left NULL: one
typedef enum { UI_ASK_LEFT, UI_ASK_RIGHT, UI_ASK_MIDDLE, UI_ASK_CLOSED } UI_ANSWER;  // CLOSED: a print began, a fault, or closed from outside
extern const UI_ASK uiAskChanges, uiAskHelper;  // two that come from more than one place
UI_ANSWER uiAsk(const UI_ASK * ask);   // waits and runs loopProcess(). ONLY from tap(): never from tick(), line(), end() or a function that parseAck() calls
void uiAskLater(const UI_ASK * ask, void (* left)(void), void (* right)(void));  // does not wait, copies the texts, from everywhere. In the queue of 4. The same question twice stands there once
void uiAskDrop(void (* left)(void));   // closes and forgets the questions whose left button calls this: what they ask about is over
void uiTell(UI_ICON icon, const char * title, const char * text);                // one button "OK", does not wait, same queue
bool uiBoxShows(void);  // a question or a message is on top

// ---- a page over the page that is open, like the editor and the keyboard. Returns when its tap() has called CLOSE_MENU(), or when
// something closes everything. Messages may come on top of it and go again. Only from tap(). false: no place
bool uiOver(const UI_PAGE * page);

// ---- the last 10 messages, for MESSAGES
typedef enum { UI_FROM_PRINTER, UI_FROM_WIFI, UI_FROM_SCREEN } UI_FROM;
void uiMessage(UI_FROM from, const char * text);  // only writes it down, with the time
uint8_t uiUnread(void);
void uiDialogLine(const char * line);  // every line of the printer: finds faults (5.10) and the end of a question. Called by uiPrinterLine()

// ---- choice of one: up to 10 words, or up to 8 colours as tiles. -1: nothing chosen. Only from tap()
int8_t uiSheet(const char * title, const char * const * items, uint8_t count, int8_t chosen);
extern const char * const uiColourNames[8];  // of filament
extern const UI_COL uiColours[8];
int8_t uiSheetColour(const char * title, const char * const * items, const UI_COL * colours, uint8_t count, int8_t chosen);

// ---- values. Only from tap()
bool uiEdit(uint8_t row);  // a row of the table. true: sent
bool uiNumber(const char * title, const char * help, const char * unit, uint8_t dec, int32_t min, int32_t max, int32_t step, int32_t normal, int32_t * value);
bool uiPad(const char * title, const char * unit, uint8_t dec, int32_t min, int32_t max, bool zeroToo, int32_t * value);
bool uiTypeText(const char * title, const char * ok, char * text, uint8_t size, bool secret);

// ---- lists
typedef struct { const char * name, * help; uint8_t flags; void (* open)(void); } UI_ACTION;  // rows with an arrow, in front of the rows of the table. flags as UI_ROW: F_NOPRINT, F_CONFIRM
typedef struct { uint8_t page; const UI_ACTION * actions; uint8_t actionCount; } UI_LIST;
void uiListPage(const UI_LIST * list);  // body of a page function: header, rows, arrows, undo and save, editing, everything

extern uint8_t uiListRow;  // the row with an arrow that was tapped, for its open(): several rows can share one function
void uiListForget(void);  // the lists begin at their first page again

// ---- the arrows of a list with more than one page: buttons 2 and 3 at x 408, rows are 384 wide then. For lists that are no table
void uiArrows(uint8_t page, uint8_t pages);
bool uiTurn(uint8_t id, UI_EVENT event, uint8_t * page, uint8_t pages);  // from tap(). true: *page is another one now

// ---- pieces
void uiNumberText(char * out, uint8_t size, int32_t value, uint8_t dec, const char * unit);  // "0.08 mm", "210°". unit "": only the number. For commands
void uiNumberShow(char * out, uint8_t size, int32_t value, uint8_t dec, const char * unit);  // the same with a real minus, for paint(). Two bytes longer
void uiStepper(uint8_t idMinus, uint8_t idPlus, int16_t y, int16_t h, const char * name, const char * now, const char * value);  // now NULL, or "now 209°" below the name
// uiButton() with F_BIG_B and uiText() with four arguments instead of seven to nine: each call needs 20 bytes less of the program.
// The place is one number: x, y, w below 512, h in steps of 4 up to 124. For uiSay() y is the base line and h is 0
#define UI_AT(x, y, w, h)       ((uint32_t) (x) | (uint32_t) (y) << 9 | (uint32_t) (w) << 18 | (uint32_t) ((h) / 4) << 27)
#define UI_WITH(icon)           ((uint32_t) ((icon) + 1) << 8)          // | behind the kind
#define UI_IN(font)             ((uint32_t) ((font) ^ F_BIG_B) << 28)   // | behind the kind: another font than F_BIG_B
#define UI_AS(align, font, color) ((align) | (font) << 4 | (color) << 8)  // color: only a C_...
void uiPut(uint8_t id, uint32_t at, uint32_t kind, const char * label);   // uiPut(1, UI_AT(16, 240, 128, 64), UI_PANEL | UI_WITH(I_STOP_28), "Stop")
void uiSay(uint32_t at, uint32_t as, const char * text);                  // uiSay(UI_AT(16, 90, 448, 0), UI_AS(UI_LEFT, F_BODY, C_DIM), "Text")
void uiLines(uint32_t at, uint32_t as, const char * text);                // uiTextBox() in the same way: up to 4 lines, their distance is the usual one of the font
void uiSteps(uint8_t count, uint8_t now);  // bar of a wizard at y 58
void uiStepPage(const char * title, uint8_t count, uint8_t now, UI_ART art, const char * text);  // step of a wizard, 4.9: header, bar, drawing at the left, text at the right
void uiTwo(uint8_t leftId, UI_ICON leftIcon, const char * left, uint8_t rightId, UI_ICON rightIcon, const char * right);  // bottom row, the right one is yellow. I_STOP_28 for every "Stop", I_CHECK_28 for "It is in", "Yes, save". Else I_NONE
void uiStopButton(uint8_t id);  // "Stop" at its place, 336, 240
void uiHeadIcon(uint8_t backId, const char * title, uint8_t id, UI_ICON icon);  // header with a button at 408 instead of clock and Wi-Fi mark
void uiHeadText(uint8_t backId, const char * title, const char * right);        // header with a text instead of them
void uiMap(int16_t x, int16_t y, uint8_t fields, uint8_t size, uint8_t gap, const int16_t (* z)[10], int8_t markI, int8_t markJ);
void uiModel(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t slot, uint16_t done);  // the picture, or the neutral drawing if the slot is empty
void uiHeatChart(void);  // the last 4 minutes of nozzle and bed with their goals, 16, 56, 448, 124. Dirty it when uiHeatLog() has a new value, every 2 s
void uiHelp(uint8_t row, char * out, uint8_t size);   // help line from ui.bin
void uiUsual(uint8_t row, char * out, uint8_t size);  // "Junction deviation, M205 J" from ui.bin
const char * uiWord(uint8_t word);                    // a long text of a page from ui.bin, W_... of assets/words.txt. Good until the next call: not for uiAsk(). uiTell() copies it

// ---- a wizard or anything else that moves or heats on a page of its own. Between begin and end the Pi is told "busy"
// end() is called once on every way out. how: UI_END_ of ui_printer.h
void uiWizardBegin(void (* end)(uint8_t how));
void uiWizardEnd(uint8_t how);
bool uiWizardOpen(void);
bool uiSettleChanges(void);  // before a wizard that ends with M500, N6: asks what to do with other changes. false: they are still there. Only from tap()
void uiWizardWatch(void);  // in the main loop: a print of OctoPrint has begun
```

`ui_prefs.h` (P0):

```c
// What the screen itself remembers, 8.4. Two sectors in the picture flash, the older one is written.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { MAT_PLA, MAT_PETG, MAT_TPU, MAT_ABS, MAT_ASA, MAT_PA, MAT_PC, MAT_PVA, MAT_HIPS, MAT_OTHER } UI_MATERIAL;  // what the slicer writes, for the check before a print
typedef struct { char name[9], words[17]; uint8_t material; int16_t nozzle, bed; uint8_t colour; } UI_KINDDATA;
enum { UI_KIND_UNKNOWN = -2, UI_KIND_NOTHING = -1 };
typedef struct
{
  UI_KINDDATA kind[3];
  int8_t kindIn;                 // 0 to 2, UI_KIND_NOTHING, UI_KIND_UNKNOWN
  bool light;
  char slotName[7][13];
  uint8_t slotWorked[7][13];     // one bit for each point that was worked out, not measured, 4.10
  struct { char name[15], commands[91]; } own[6];
  uint8_t screwPitch;            // 0.01 mm
  bool screwOther;               // turns the other way
  uint8_t fade;                  // mm, sent after a new map
  uint16_t motorSeconds;         // M84 S, wanted. PrintGuard puts it back after a pause, and it is sent after each connection
  uint32_t lastFile, configSum;
} UI_PREFS;
extern UI_PREFS uiPrefs;
void uiPrefsLoad(void);          // at the start. Nothing usable: our normal values
void uiPrefsChanged(void);       // after each change, stored 2 s later
void uiPrefsTask(void);          // in loopBackEnd()
void uiPrefsNormal(void);        // "Our normal values" on SCREEN: all rows with @, the kinds, the own buttons and the values here. Not: filament in the printer, maps, last file
void uiPrefsFromFile(void);      // ui_glue.c: kinds and own buttons from the lines of a new config.ini
uint16_t uiMotorSeconds(void);   // for PrintGuard.c, which has 120 in two places today
int8_t uiKindFor(const char * material);          // "PLA" of a file -> 0 to 2, -1: none of the three kinds is of this material
const char * uiMaterialName(uint8_t material);
```

`ui_pages.h` (P0; the doors belong to the package named there):

```c
// Page numbers, page functions and the few doors between the packages.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "ui_pageids.inc"   // made by check.py: enum PAGE_HOME ..., void page_HOME(void); ...
bool uiMayOpen(uint8_t page);     // first line of every page function: level, printing rule, question for the helper
void uiOpen(uint8_t page);        // OPEN_MENU() of its function
bool uiInStack(uint8_t page);     // open, but maybe under another page
bool uiShows(uint8_t page);       // is it on top? For the backend instead of MENU_IS()
void uiGoHome(void);              // closes everything above HOME, or above PRINT while something prints
const char * uiPageTitle(uint8_t page);
bool uiHelperPage(void);          // a page of the helper area is on top

// A page of eight tiles 4 x 2: HELPER, BED, SETTINGS, SYSTEM. Each opens its page and has its title. The whole body of the page function
typedef struct { uint8_t page; int16_t icon; } UI_TILE;
void uiHub(uint8_t page, const UI_TILE tiles[8]);

typedef enum { FILMOVE_RUNS, FILMOVE_DONE, FILMOVE_STOPPED, FILMOVE_FAILED } FILMOVE_RESULT;
void filmoveOpen(int8_t kind, bool inPause);      // P2, for P1. kind -1: only take it out. In a pause: heats to the print's own value at the end, sends no G28, no G27, no heater off
FILMOVE_RESULT filmoveResult(void);               // PAUSED looks at it when it is on top again
void firstOpen(bool later);                       // P1. later: opened by ADJUST2, the text says "Changes the height now"
void uiHeatForgotten(void);                       // P2, for the main loop. Heaters from WARMUP and HEAT go off after half an hour without a print or a job
bool printSays(const char * text);                // P1, for addToast(): a status message that WARM or PART shows itself, so no notice over the title
void pushWarmAsk(void);                           // P2: "Warm it up first" with the three kinds
void terminalAsk(const char * gcode);             // P4: opens TERMINAL and sends this, so one sees the whole answer
void uiGood(const char * text);                    // P4: a notice with a check mark
bool uiSure(const char * question, const char * text, const char * yes, uint8_t kind);  // "Back" is right and yellow
bool uiQuestion(const char * gcode, bool (* line)(const char * text));  // P4: one command that moves nothing, waits until all its answers have come. false: none came. Only from tap()
```

`ui_frame.h` (P0, the settings file of the frame):

```c
// The settings file of the printer frame: an Ender 5 with BLTouch. The same for the SKR Mini E3 V3.0 and the SKR V1.3.
// A value that the printer reports (sensor place, soft limits, number of maps) is read from it. These are only for before that.
#pragma once
#define FRAME_X_MIN          16   // the head touches the frame at 15
#define FRAME_X_MAX         240
#define FRAME_Y_MIN           0
#define FRAME_Y_MAX         230
#define FRAME_Z_MAX         300
#define FRAME_PARK_X_MIN     26   // R9: further left the sensor touches the frame
#define FRAME_CENTRE_X      112
#define FRAME_CENTRE_Y      115
#define FRAME_SENSOR_X      -42   // M851, from the nozzle
#define FRAME_SENSOR_Y       -5
#define FRAME_MESH_N         10   // points in one direction, GRID_MAX_POINTS_X
#define FRAME_MESH_X0        20   // MESH_MIN_X. Columns 22.2 apart: 20, 42.2 ... 197.8, 220
#define FRAME_MESH_X1       220
#define FRAME_MESH_Y0        20
#define FRAME_MESH_Y1       210
#define FRAME_SENSOR_MARGIN  20   // PROBING_MARGIN
#define FRAME_CORNERS       {{50, 50}, {190, 50}, {190, 180}, {50, 180}}  // front left, front right, back right, back left: nozzle and sensor reach them
#define FRAME_SCREW_PITCH    70   // 0.01 mm, M4. Can be changed on the page
#define FRAME_ZERO_X_PLUS     5   // 0.1 mm. How far "Set zero here" may go to plus before the head can touch the frame
#define FRAME_ZERO_MINUS    -20
#define FRAME_ZERO_Y_PLUS    20
#define FRAME_MAX_NOZZLE    240
#define FRAME_MAX_BED       115
#define FRAME_NAMES         {"Back left", "Back", "Back right", "Left", "Middle", "Right", "Front left", "Front", "Front right"}
```

`PiLink.h` (P5):

```c
// The words of the link for files, pictures and the running print: docs/PROTOCOL.md. No screen code here
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { PI_STARTING, PI_OFF, PI_KEY, PI_NOPRINTER, PI_HELD, PI_READY, PI_PRINTING, PI_PAUSED, PI_ENDING, PI_OLD, PI_SILENT } PI_STATE;
typedef enum { WIFI_NEVER, WIFI_GOOD, WIFI_LOST } PI_WIFI;                // for the mark in the header: none, plain, crossed
typedef struct { uint32_t id; uint16_t minutes; char material[7], name[31]; } PI_FILE;
typedef struct { PI_STATE state; PI_WIFI wifi; int16_t clock; uint8_t weekday; uint16_t rev; uint32_t job; uint8_t percent; int16_t minutes; } PI_LIVE;  // clock (minutes of the day), minutes: -1 unknown. weekday: 1 Monday to 7 Sunday, 0 unknown
extern PI_LIVE piLive;
void piWantFiles(uint16_t first, uint8_t count);   // answer in piFiles. count 0: nobody looks. Asks again by itself when the list has changed
extern PI_FILE piFiles[4];
extern int16_t piFilesTotal;                       // -1: not known yet
extern bool piFilesReady;                          // piFiles[] has what was wanted last
void piWantFile(uint32_t id);                      // for the running print, answer in piFiles[0]
// 'S' or 'L', id 0: stop. Calls picBegin(), picData() and picEnd() of Pictures.h. picData() gets every byte of the picture in the right order, also
// its head and its colours, part 0, 1, 2... of 60 bytes. false: not now, the same part comes again after 0.3 s (5 times). picEnd() comes once for
// each picture that was wanted and not stopped. good: every byte was given to picData(), and the sum over all of them is right. After a wrong sum
// everything comes once more, beginning with picBegin(). false also when the file has none, or the Pi does not answer
void piWantPicture(uint32_t id, char size);
bool piStart(uint32_t id);                         // false: the Pi does not answer now, or the last one is not done
bool piDelete(uint32_t id);
typedef enum { PI_WAIT, PI_DONE, PI_GONE, PI_BUSY, PI_NOPRINTERLINK, PI_NOOCTO, PI_FAIL, PI_NOANSWER } PI_RESULT;
PI_RESULT piResult(void);                          // of the last START or DELETE

// ---- the curves of the vibration test. 0: only the two numbers are shown, the program is 0.6 KB smaller (DESIGN.md 8.8, the first thing to go)
#define PI_CURVES 1
#define PI_CURVE_N 40                              // heights from 15 to 120 Hz
extern uint8_t piCurve[2][PI_CURVE_N];             // X, Y
extern bool piCurveReady[2];
void piWantCurves(void);                           // asks for both once

// ---- WiFiPort.c and WiFiLink.c
void piLinkStart(bool wasSetUp);                   // wasSetUp: this printer had Wi-Fi before, so a Pi that is missing is worth a mark
void piLinkTick(void);
bool piLinkWord(char ** field, uint8_t count);     // a good line from the Pi, field[0] is its word. false: not one of these
bool piLinkSearches(void);                         // keep looking for a Pi that does not answer
bool piLinkUnsure(void);                           // it did not answer the last question
```

`Pictures.h` (P1):

```c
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
```

### 9.3 Coverage

**Coverage test** `test/coverage.py [firmware.elf] [options.json] [--marlin <folder>]`, part of `run.py` (without the firmware: point 2 then uses `design/firmware-codes.txt`) and of `build.ps1` after the Marlin build:

1. all of `check.py`, with the letters of the commands and the keys of `config.ini`
2. every G and M function in `firmware.elf` (`nm`, `GcodeSuite::...`) has a place or a reason
3. every option name in `Configuration*.h` that is on and is not on in `test/options-known.txt` is listed: a new option must first get a place, then `coverage.py --learn`
4. in the simulator: opens every page of `pages.py`, reads what stands on it (`seenAll()` of `test/tools.h`), and compares: every row name, every row with an arrow (`ACTIONS`) and every control of `PLACES` must really be there, and a tap on it must send something or open its page. This is `test/test_cover.c`, `run.py` gives it the list.

So an option that is compiled into Marlin and has no place stops the build.

## 10. Tests

`test_screen.c` is split: each package has its own file with its own list; `run.py` runs them in parallel, at most 4 processes. `ready(PAGE_X)` in a test opens the page for a moment: the test fails if it does not open here.

**Tools** (P0): `tapText("Pause")` finds the label on the page and taps its middle, fails if it is missing or pale. `tapRow("Top speed X")`. `shows("text")`. `tapId()`. `simPicture()`. They read what the paint function of the page draws (`UI_TEST` in `ui.c`). `boxYes()` is the left button of a question, `boxNo()` the yellow right one. `layoutIs("HEIGHT", "3 paper")` compares the open page with its drawing in `layouts.py`: places within 2 px, the same words, the same buttons, nothing more and nothing less; of a text with a number only the place counts. `run.py` lists the drawings of pages that no test has compared: that list must be empty. All checks on `marlinLog`, `usbLog`, `portLog(2)`, `marlin.*` stay word for word. They are the safety net; a check may only become stricter.

**Whole ways** (`test_walk.c`): `wifi`, `stick`, `filament`, `bed`, `helper` go through the program like a person. Only what stands on the page is tapped, every step makes a picture `walk-<way>-<number>-<name>.png`, and the test ends at the first step where the way is lost.

| Old scenarios | Go to |
| --- | --- |
| config, ports, menus, busy-pages, random-touch | `test_core.c` (P0) |
| stop-*, pause*, busy*, marlin-pause*, start-twice, dead-host-question, check* | `test_print.c` (P1) |
| Heat, Preheat, Filament, Move parts of menus | `test_move.c` (P2) |
| leveling part of menus | `test_bed.c` (P3) |
| technical pages, Terminal | `test_settings.c` (P4) |
| keyboard, wifi*, turn-off*, vibration* | `test_wifi.c` (P5) |

New:

| Test | Checks | Package |
| --- | --- | --- |
| layout | every page, both themes, with and without `ui.bin`, longest texts and numbers: no text cut that is not a name, no text outside its box or over another, no two touch areas over each other, each at least 56 x 48, inside x 16 to 464, a base line at least 8 px above a button, one yellow button (none or two only where `layouts.py` says so), the safe answer right, **Stop on every page that can be on top while a print, a job or a wizard runs**. Positions and words equal to `layouts.py`. PRINT with 49 min, 99 min, 2:35, 12:35, 25:10, 100 %, no time; MAP flat, not flat, none; READY 12 h 10 min | P0 |
| assets | two rows of `pages.py` change places: the old `ui.bin` is refused | P0 |
| strips | 300 random parts of each page painted alone are equal to the whole page | P0 |
| defaults | `Configuration.h` = `config.ini`, also after "Our normal values" | P0 |
| table | with the simulated printer: each row lowest, highest, wrong answer, no answer, not reported; "0 or 20 to 100"; quiet mode with one and four motors off | P0 |
| busy | S_SPEED opened during a `M190` of 5 minutes: "please wait", no error, one `M503` only, "Try again" sends nothing, page closed and opened again; BTT's queue full: notice, nothing lost silently | P0 |
| connect | the screen restarts during a print from the Pi: only questions reach the printer (`M115`, `M155`), no `G90`, `M82`, `M503`, `M84`. Then a pause of 2 hours: the motor time is the wanted one | P0 |
| job-stop | **every job, Stop in every step**: no `M410` while the simulator homes or taps; `M108` that comes too early is sent again; the emergency stop appears | P0, all |
| shake | `M495` as a background task: page stays for the calculated time, both good answers to `M496`, a wrong one, Stop while it homes; the head is free afterwards and must home | P0, P5 |
| edges | `M211 S1` goes out when the helper area closes and before a start; the mark in the header | P0 |
| ask | `uiAsk()` from `tick()`, `line()`, `end()` or `parseAck()` stops the test | P0 |
| gates | each page: called without the question, while printing, in a pause, after a halt | P0 |
| dialogs | question over every page, 5 boxes at once, kill during a box, print starts during a box | P0 |
| problem | each of E1 to E9 with Marlin's real text; nothing is sent afterwards | P0 |
| foreign-start | a print from the Pi starts on every page and in every step of every wizard and job: `end(UI_END_FOREIGN)` ran once, **not one command reaches the printer afterwards** except `M211 S1`, PRINT is open. Before that: the Pi was told "busy" as soon as the wizard began, "free" when it ended. **FILMOVE in a pause of a print from the Pi: "busy" is never sent**, and "resume" in OctoPrint in each of its steps finds the right E | all |
| late-screen, late-paused | the screen starts in the middle of a print of OctoPrint, running and paused: PRINT is there after 5 s, no page of rule n opens, the Pi is never told "busy". A lost `print_start`. After Stop an old `LIVE` does not bring the print back | P1, done |
| late-end | the end of a print of OctoPrint got lost, or came while the screen started: closed after 20 s, nothing sent. Not in a warm-up, not in a pause, not while a heater is on | P1, done |
| no-filament, change-first | "Go on" with nothing in; the change from READY comes back to the same file | P1, done |
| turn-off-fault | from E1 and E8: no 15 minutes | P5, done |
| cool | temperatures old, unknown, 49/50/51, bed 39/40: words of HOME, DONE, STOPPED, OFF | P1 |
| pictures | QOI: whole, cut, wrong size, wrong Base64, none; Pi: broken CRC, lost and double lines; 65 files | P1 |
| first-layer | sum limit, `M500` only after the print and only if nothing else is unsaved | P1 |
| start | each answer of `START`, no answer, print starts all the same | P1 |
| filament | each step, stop in each, cold, no `M603`, pause and back, E old value right in both modes | P2 |
| extruder, tune | sums, limits, more than 15 %, failed, stop | P2 |
| height | sum, example of 6.1, limits, stop at each step stores nothing | P3, done |
| map-kept, relative, motors-stay, corner-missing | the map is in use again although the page did not know it, although others fill the queue, although somebody else changed it; `G91` from outside; five minutes at one screw; a corner that the sensor does not reach | P3, done |
| job-stuck, dead-host-once | a question stands there once and goes away with its reason, never into the next print | P0, P1, done |
| screws | table of d to words, wrong direction, one corner fails | P3 |
| map | 100 lines, empty points and which are marked as worked out, chosen heat, 7 places, edit; **stop at point 40: the old map is loaded, and neither `G29 S` nor `M500` was sent**, with and without the change in Marlin; only zeros: "Not measured yet" | P3 |
| parts | names from the file, 1, 2 and 33 parts, same names, old Marlin without names, print it again | P1 |
| stop-late | the printer goes on after "Stop it": after 3 s the emergency stop, its question, the end comes while it is open | P1, done |
| paused | temperatures always there, the second sentence after 10 minutes, filament and back | P1 |
| copy | write, power cut while writing, load, other board, foreign lines, `M104` never sent, `M906 X3000` shown and left out, Quiet X off survives copy, factory values and load; factory values keep height and map | P4 |
| own | 90 characters, `|`, too hot, stop | P4 |
| boards | every test runs with the board of its own folder (`run.py` reads the name from `marlin/changes.txt`); `data/board-2` and `settings/system-other` with the other one; `data/old-marlin`, `settings/rows-old` and `settings/system-old` with an older firmware (no `M495`, `M710`, `M210`, answers in another order) | P0, P4 |
| lost | in `test_lost.c`: one line, its "ok", one byte, its number, its line end is lost at 14 places of a print (`M190`, `M109`, `G28`, `G92`, `M82`, moves, `M104 S0` ...): the printer does each command once and in order, no window, less than 9 s longer. The same twice and three times, with Marlin's own answer lost, with 2 of 100 lines damaged both ways, with several lines on the way. In a pause of an hour, `M600`, the bed map, a settings page, saving. Stop and emergency stop in the gap. No false alarm: 10 minutes of warm-up, an hour of `M600`, a minute of silence for each point of the map. Restart of one side. A wire off for 20 s, 45 s and 5 minutes. `NOISE=10` for `random-touch`. **The printer starts again** in `M109`, `G28`, a layer and a pause, with "start", with "External Reset" and with both lost: no line of the print follows, heaters 0, the box, STOPPED, the next print works. **"Turn off" on E8** and "Back", with each wire off, in an own print, a change of filament and a print of OctoPrint. `M110` as the first line of a file. Damaged digits in `Resend` and `Last Line`. Stop while the mark is lost. `M999` while a line is missing. Commands that Marlin does not know | engine |
| pi | `PI` section 12 | P5 |

Marlin: `marlin/` builds; a test in `Marlin/tests` is not possible for the probing loop, so pieces 2 and 3 of 8.5 are tried on the printer. They compile.

## 11. Open until it is tried on the real things

Not decided by reading, and with what happens if it is different:

1. Speed and look of the engine on the display (`ENG` section 9), real touch areas with a finger.
2. `M108` stops `G29 P1` and `G26` with our change. If not: "Emergency stop" is offered.
3. Thread of the bed screws (0.7 mm) and the direction: the page asks and corrects itself.
4. "Hotter when fast" factor 2: chosen from the formula, not tried. Off at the start.
5. Times: bed map 12 minutes, tuning 6 and 20 minutes: from `OPT` or estimated. The pages measure and show the real rest.
6. Reading QOI from the stick: time not known. The page works meanwhile.
7. Pi: times for pictures, clock file, `PI` section 13.
8. Size: measured, 8.8.
9. Whether lines of `M73` on all ports disturb OctoPrint: expected no.
10. After the first Marlin update with new options the memory is empty: guide in 8.5.
11. Homing Z faster than 4 mm/s, and whether a zero shift of -2 mm presses the switches too far: small steps on the printer.
12. How long OctoPrint really needs to come back after a job (calculated: up to 30 s).
13. Whether "about 38 Hz" during the shake test is close enough: the time begins with the "ok".
14. Lost lines and the USB stick, 8.10: pull the wire of the screen for 5 seconds in a small print (it must go on by itself), and look into MESSAGES after some long prints for "sent again".

## 12. Decided on purpose

Things that somebody may miss or wonder about, with the reason.

1. **Zero shift ±few mm.** To plus only 0.5 mm in X, not a few: the head touches the frame at 15 and the soft limit is 16 (`Configuration.h:2014`), and it moves with the shift. To minus 2 mm.
2. **Print from the card in the printer.** Not protected but **left out**, with the reason in 2.2: `onboard_sd` stays 0. Protecting it fully means writing R1 to R20 a second time for a print that runs in the printer, for a slot that is inside the case. This is one of two options that the screen can no longer start (the other is `M808 K`, which only makes sense with it). The owner can decide otherwise, see 11 and the open questions.
3. **"Measure without watching" with `M1004`.** The command is not sent at all, the page does the same steps. So the option has its button and cannot store a half map.
4. **Numbers of parts for the helper.** Only shown when the file gave no names. With names nobody needs them.
5. **Group headings in long lists.** Not made. Every page of a list is one group of at most four rows, "2 of 5" stands between the arrows, a held arrow turns on, and the place is remembered. A heading would take a row on every page.
6. **Temperature S, B, F stored by Marlin (`M104`).** No page. They only matter for a file that sends `M104 F` alone. Reason in 2.4.
7. **`M302 P1`, sensor modes 130, 140, 150, order of points in `G26`.** The sensor modes have a row now ("More sensor modes", each asks). `M302 P1` stays out, it lets the motor grind the plastic. The rest has no use for a person, reasons in 2.4.
8. **"Busy" for the Pi during a wizard costs time:** OctoPrint needs up to 30 s afterwards. Accepted, because the other way a print can start into a moving head. READY says so.
