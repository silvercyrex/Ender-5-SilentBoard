# First start of the SKR V1.3

**Draft: not tried on a real printer yet.**

For the person who builds the printer. Do the steps in this order, and keep a hand near the power switch.
**Do not press Home before step 4 is done.**

Before you take the old board out, write down the BLTouch **Probe Z offset** from its menu.

## 1. Look and measure, no power

- All of WIRING.md is done, and the jumpers and drivers are checked by a second person or a photo.
- No short between POWER + and -.

## 2. Load the firmware

1. Screen: copy everything in `output/Screen` to an SD card, put it in the **screen**, switch on, wait.
2. SKR: copy `output/Printer/firmware.bin` to a microSD card, put it in the **SKR**, switch on.
   The file is called `FIRMWARE.CUR` afterwards. That means it worked.

If you smell or see anything odd, or a driver gets hot within seconds, switch off.

## 3. Check without moving

Open **Terminal** on the screen (in the settings for the person who maintains the printer), or in OctoPrint.

| Send | You want to see |
| --- | --- |
| `M122` | X, Y, Z and E all `OK`. If not, a UART jumper or driver is wrong. The printer also stops by itself with "Motor driver not answering" |
| `M105` | Nozzle and bed both at room temperature |
| `M119` | `x_max` and `y_max` **open**. Press each switch by hand and send it again: **TRIGGERED** |
| `M280 P0 S10`, then `M280 P0 S90` | The BLTouch pin goes out, then in |

With the BLTouch pin out, push it up gently and check that it reacts.

## 4. Motor directions

Push the head to the middle by hand with the power off, and put the bed about halfway. Then use the **Move**
page with 10 mm steps:

| Button | Must move |
| --- | --- |
| X+ | Head to the **right** |
| Y+ | Head to the **back** |
| Z+ | Bed **down**, away from the nozzle |

Wrong way? Change that axis in `marlin/changes.txt` (`INVERT_X_DIR` and so on), build again and load it again.
Test the extruder later, with the nozzle at 200: **Load** must pull filament in.

## 5. Home

1. Press **Home X**, then **Home Y**. Press the switch by hand while it moves: it must stop. Then let it run.
2. Press **Home Z** with the bed well below the nozzle. When the BLTouch pin comes out, touch it with a
   finger: the bed must stop. Then let it run.
3. Move X slowly to the left. It must stop at 16, with a small gap between the BLTouch and the frame.

## 6. Heat

1. Nozzle to 50, then bed to 40. The right one must get warm, and only that one.
2. The hotend fan must blow all the time. The driver fan must run while the motors are on.
3. Tune the heaters. Each takes some minutes:

```
M303 E0 S210 C8 U1
M303 E-1 S60 C8 U1
M500
```

## 7. Probe offset and mesh

1. Set the Probe Z offset you wrote down, for example `M851 Z-2.10`, then `M500`. Fine-tune it with paper.
2. Measure the bed while it is warm:

```
M190 S60
G28
G29 P1
G29 P3
G29 P3
G29 S0
G29 A
M500
```

## 8. Safety tests, before anyone else uses it

- Unplug the Pi's USB cable during a print from the Pi and press **Stop**: heaters off within about 10 s.
- Pause a print for more than 10 minutes, then resume: it must heat up again before it moves.
- **Turn off** with a hot nozzle: it must wait until the nozzle is cool.
- Start a print on the screen's USB stick, then send one from OrcaSlicer: the second one must not start.

Then print the calibration cube, and stay with it.
