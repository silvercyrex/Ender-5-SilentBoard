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
