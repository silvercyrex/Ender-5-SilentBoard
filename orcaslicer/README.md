# OrcaSlicer settings for this Ender 5

For the Ender 5 with BLTouch, direct extruder, original hotend and this project's firmware.

## Import (once)

1. In OrcaSlicer, open **File > Import > Import Configs...**
2. Choose **Ender 5 BLTouch - OrcaSlicer presets.zip**. It should say 7 configs were imported.
3. As printer, choose **Ender 5 BLTouch 0.4 nozzle**, not the built-in "Creality Ender-5".
   The built-in one pulls the filament back much too far for your extruder.
   If the zip gives trouble, import all the files in the `presets` folder instead.

## What to choose

| Quality | Use it for |
| --- | --- |
| 0.20mm Standard | Almost everything. Start here. |
| 0.12mm Fine | Small or curved parts. Takes much longer. |
| 0.28mm Draft | Quick test parts. |

| Filament | Nozzle | Bed |
| --- | --- | --- |
| PLA | 205 (first layer 210) | 60 |
| PETG | 230 (first layer 235) | 75 |
| TPU 95A (flexible) | 220 (first layer 225) | 45 |

**Never set the nozzle above 240.** The plastic tube inside this hotend goes bad and gives off fumes.

## Before the first print

- Make a bed mesh on the printer once and save it (Store Settings). Each print uses the saved mesh.
  Without one, the print still runs, but uneven spots in the bed are not corrected.
- Stay near the printer for the first print. Watch the purge line at the front left. If the
  nozzle misses the bed or touches a clip, stop the print.

## Tune in this order

The tests are in OrcaSlicer's **Calibration** menu. Change one thing at a time.

1. **First layer.** Print a flat square and adjust the Z offset on the printer. Lines should touch
   and be slightly flat. Gaps: go lower. Rough or see-through: go higher. Then Store Settings.
2. **Temperature.** Print the temperature tower and use the best-looking temperature.
   For PETG, first change the test's start temperature from 250 to 240.
3. **Flow ratio.** Run the test and pick the smoothest square. Save the result in the filament.
4. **Retraction** (how far filament is pulled back, to stop strings). It starts at 1.0 mm.
   Try 0.6 to 1.5 mm. Do not go above 2 mm.
5. Skip "Pressure advance" for now. It is off until you measure your own value.

## Good to know

- Gaps beside the walls in the preview? Check the list of line types there. If **Inner wall** is
  hidden, the preview shows gaps that are not in the print.
- Leave **Exclude objects** off (Process settings, Others), unless the printer has the firmware with
  the color status screen. Older ones can skip a whole object if its name has a capital C, like "Cube".
- The printing area is 214 x 220 x 299 mm. It starts 16 mm from the left, because the BLTouch touches
  the left side of the frame at X15.
  Models wider than about 190 mm can touch the purge line on the left.
- PETG can stick too hard to bare glass; use glue stick. ABS is left out: it needs more heat.

## Assumed, please check

- The nozzle is 0.4 mm and the filament is 1.75 mm.
- The bed clips do not reach 16 mm in from the left edge, between 40 and 140 mm from the front.
- The front left corner of the bed is close to position 0, 0.
