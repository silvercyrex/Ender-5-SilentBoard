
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
