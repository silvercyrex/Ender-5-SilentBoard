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
