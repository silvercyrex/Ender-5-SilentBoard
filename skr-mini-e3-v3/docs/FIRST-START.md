# First start of the SKR Mini E3 V3.0

**Draft: not tried on a real printer yet.**

For the person who builds the printer. Do the steps in this order, with a hand near the power switch.
**Do not press Home before step 4 is done.**

Before you take the old board out, write down the BLTouch **Probe Z offset** from its menu.

## 1. Look and measure, no power

- Sections 1 to 6 of WIRING.md are done. The Pi is **not** connected yet. Check the jumpers and every plug once more against your photos.
- The meter shows no short between POWER + and -.

## 2. Load the firmware

The board comes with firmware for another printer, so load this one **before you home anything**.

The files are in `skr-mini-e3-v3\output`, in the folders `Printer` and `Screen`. If they are missing, make them on a
Windows PC that has git and PlatformIO (VS Code). In the folder `skr-mini-e3-v3`, run:

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

1. Printer board: copy `Printer\firmware.bin` to a small microSD card (8 or 16 GB, FAT32), put it in the board, and
   switch on. Wait until the red light stops flashing.
2. Screen: copy everything from the `Screen` folder to an SD card, put it in the screen, switch on, and wait.
3. In the screen's Terminal send `M502`, then `M500`.

If you smell anything odd or a part gets hot within seconds, switch off.

## 3. Check without moving

Open **Terminal** on the screen, in the settings for the person who maintains the printer.

| Send | You want to see |
| --- | --- |
| `M122` | X, Y, Z and E all `OK`. If a driver does not answer, the printer also stops with "Motor driver not answering" |
| Nothing, look at the first page | Nozzle and bed at room temperature. The Terminal does not show temperatures |
| `M119` | `x_max` and `y_max` **open**. Press each switch by hand and send it again: **TRIGGERED** |
| `M280 P0 S10`, `M280 P0 S60`, then `M119` | The BLTouch pin goes out and `z_probe` is **open**. Push the pin up with a finger and send `M119` again: **TRIGGERED** |
| `M280 P0 S90` | The pin is in |

## 4. Motor directions

With the power off, push the head to the middle. Switch on and use the **Move** page with 10 mm steps:

| Button | Must move |
| --- | --- |
| X+ | Head to the **right** |
| Y+ | Head to the **back** |
| Z+ | Bed **down**, away from the nozzle |

Wrong way? Change that axis in `marlin/changes.txt` (`INVERT_X_DIR` and so on), run
`powershell -ExecutionPolicy Bypass -File build.ps1 -What Printer`, and load the new `firmware.bin`.

## 5. Home

First the emergency test. **Touch the switch once, briefly, and never hold it.** The printer then stops with
"Homing Failed" or "Printer halted". That is right in this test. **Switch it off and on after every such test**, because
it no longer knows where the head is.

1. Head in the middle, press **Home X**, and tap the X switch by hand while the head moves. The head must stop, go back
   a little, creep forward 1 cm, and then the printer stops with the message. Switch off and on.
2. The same with **Home Y**. Switch off and on.
3. **Home X**, then **Home Y**, without touching anything. Both must run to their switch.
4. With the bed at least 5 cm below the nozzle, press **Home Z**. When the BLTouch pin is out and the bed moves, tap the
   pin. The bed must stop, and a little later the message comes. Switch off and on. If the bed does not stop, switch
   off at once.
5. **Home X**, **Home Y**, then **Home Z**, without touching anything. Be ready to switch off.
6. Move X slowly to the left. It must stop at 16, with a small gap between the BLTouch and the frame.

### Test the BLTouch well

Owners of this board report that the BLTouch sometimes misses, and then the nozzle can press into the bed. The
settings known to cause it are off here, but test it before anyone else uses the printer:

1. Send `G28`, then `M48 P20 X120 Y115` five times: no error, and a deviation under about 0.02.
2. Home all axes 20 times, some of them with the bed at 60, and watch each one.

One miss is one too many: stop and look for the cause before you go on.

## 6. Heat

1. Nozzle to 60, then bed to 40. Only the right one may get warm.
2. **The hotend fan must start at 50 C.** If it does not, switch the heater off at once.
3. The case fan must run while the motors are on.
4. Nozzle to 200, then **Load**: the filament must go in, not out.
5. Tune the heaters. Each takes some minutes:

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

First connect the Pi and the vibration sensor: sections 7 and 8 of [WIRING.md](WIRING.md), with steps 8 to 11 of
[../pi/README.md](../pi/README.md). They end with the first **full vibration calibration**, started on the screen: *Menu >
Settings > Machine > Vibration*.

| Do | Must happen |
| --- | --- |
| Unplug the Pi's USB cable during a print from the Pi, press **Stop** | Heaters off within about 10 s |
| Pause for more than 10 minutes, then resume | It heats up again before it moves |
| Pause and resume once during the warm-up | It does not move to the bed |
| **Turn off** with a hot nozzle | It waits until the nozzle is cool |
| Print from the USB stick, then send a print from OrcaSlicer | The second one does not start, the first goes on |

Then print the calibration cube with **Quick vibration check** ticked in OrcaSlicer, and stay with it. The screen should say
"Vibrations: all good". If the calibration has ended with a note that the short check will often be unsure, "Vibrations: not sure, no
change" is normal too.

After any later change at the head, the belts or the sensor, do the full calibration again. If it does not work, or if you
want to see the curves, use the program in [../shaper/README.md](../shaper/README.md), and the calibration on the screen
once more after it.

Next: steps 12 and 13 of [../pi/README.md](../pi/README.md).
