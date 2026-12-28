# First start of the SKR V1.3

For the person who builds the printer. Do the steps in this order, with a hand near the power switch.

> **Nothing of this has run on a real printer yet.** The programs were built and tested on a PC, with a simulated printer, screen and
> Pi. So your first start is the first real test. A step is only done when you have seen what stands there. If something is
> different, switch off and find the reason before you go on. [What to watch](#what-to-watch) lists what a PC cannot test.

**Do not use the house button on the page Move before step 4 is done.** Nobody else uses the printer before step 9 is done.

The pages for you are behind **More > For the helper > Continue**. If you look for a setting under the name that Marlin or the old
screen uses, [../tft/design/usual-names.md](../tft/design/usual-names.md) says where it is.

<img src="pictures/helper.png" width="300">

## Before you take the old board out

1. Write down the BLTouch **Probe Z offset** from its menu.
2. Make the two cards. The files are in `skr-v1.3\output`, `README.txt` in it says what goes where. If they are missing, make
   them on a Windows PC that has git and PlatformIO (VS Code). In the folder `skr-v1.3`, run:

   ```
   powershell -ExecutionPolicy Bypass -File build.ps1
   ```

   - **Printer board:** `Printer\firmware.bin` on a small microSD card (8 or 16 GB, FAT32).
   - **Screen:** everything from the folder `Screen` on an SD card: the `.bin` file, `config.ini`, and the folder `TFT35` with
     `ui.bin`. Firmware and `ui.bin` belong together, so always copy both.

## 1. Look and measure, no power

- Sections 1 to 6 of [WIRING.md](WIRING.md) are done. The Pi is **not** connected yet. Check the jumpers, the corner EN of every driver and
  every plug once more, better with a second person.
- The meter shows no short between POWER + and -.

## 2. Load the firmware

The board may have firmware for another printer on it, so load this one **before you home anything**.

1. Power off. Put the card into the printer board, then switch on. **The hotend fan must blow at once.** If it does not, if you smell anything odd, or if a driver
   gets hot within seconds, switch off.
   The plug at the screen is still loose. Now measure between its holes for +5V and GND (the order is in
   [section 6 of WIRING.md](WIRING.md#6-touch-screen)): 5 V, with plus on the +5V hole. If not, the plug is the wrong way round at the board, or
   its wires are in another order. Switch off, plug it into **RS232** of the screen, put the screen's card in, and switch on.
2. Printer board: wait half a minute. When you take its card out later, the file on it is called `FIRMWARE.CUR`. That means it worked.
3. Screen: it first loads its firmware, then it says "Setting up the screen. Please leave it on." with a bar, for `ui.bin`. If it shows
   a cross, press its middle, and the same with the next ones.
4. After that the first page comes: **Ready to print**. Switch off, take both cards out and keep them. (To load the board again, copy
   `firmware.bin` to its card once more.)
5. Switch on. Open the **Terminal**: *More > For the helper > Continue > System > Terminal*. Press **Write**, type `M502`, and press
   **Send**. Then the same with `M500`. Now our values are stored in the board.

<img src="pictures/terminal.png" width="300">

| The screen shows | Do this |
| --- | --- |
| Nothing at all, or still the old pages | Power off, card out. Is it FAT32 and at most 32 GB, and are the files directly on it, not in a folder "Screen"? Try another card |
| "One thing is missing" | `ui.bin` is missing or belongs to another firmware. Copy the whole folder `Screen` again |
| "The printer does not answer" | Is the file on the board's card now called `FIRMWARE.CUR`? If yes, see [section 6 of WIRING.md](WIRING.md#6-touch-screen): RX and TX may be the wrong way round |
| The red page "A motor does not answer" (E6) | Switch off. A driver is not fully in its socket, or its UART jumper is missing: [section 2 of WIRING.md](WIRING.md#2-jumpers-and-drivers-before-anything-is-connected) |
| A finger presses beside the buttons | *System > Screen > Adjust the touch*. If you cannot get there: put an empty file with the name `reset.txt` on the card, and start with it. Then the crosses come. All settings of the screen are set back too |

## 3. Check without moving

A red page with a code means that the printer has stopped. Tap **For the helper** on it to look around, but it only works again
after you have switched it off and on.

| Send in the Terminal | You want to see |
| --- | --- |
| `M122` | X, Y, Z and E all `OK`. If not, a UART jumper or a driver is wrong. The red page "A motor does not answer" (E6) comes then too |
| Nothing, look at the first page | Nozzle and bed at room temperature. The Terminal does not show temperatures |
| `M119` | `x_max` and `y_max` **open**. Press each switch by hand and send it again: **TRIGGERED**. The page *System > Switches* shows the same: "free", then "pressed" |
| `M280 P0 S10`, `M280 P0 S60`, then `M119` | The BLTouch pin goes out and `z_probe` is **open**. Push the pin up with a finger and send `M119` again: **TRIGGERED** |
| `M280 P0 S90` | The pin is in |

<img src="pictures/switches.png" width="300">

## 4. Motor directions

With the power off, push the head to the middle. Switch on and open *More > For the helper > Move*. The bed must be some centimetres
below the nozzle.

<img src="pictures/move.png" width="300">

| Step | Arrow | Must move |
| --- | --- | --- |
| **10** | Right | Head to the **right** |
| **10** | Up, in the group of four | Head to the **back** |
| **1**, press it 5 times | Down, at the right side ("Bed") | Bed **down**, away from the nozzle |

As long as the printer does not know where its head is, the bed only moves with the steps 0.1 and 1. "Its place is not known"
at the top is right here.

The directions are a first guess on this board, so one or more of them may be wrong.

Wrong way? Change that axis in `marlin/changes.txt` (`INVERT_X_DIR` and so on), run
`powershell -ExecutionPolicy Bypass -File build.ps1 -What Printer`, and load the new `firmware.bin`.

## 5. Home

First the emergency test. **Touch the switch once, briefly, and never hold it.** The printer then stops with
the red page "The head did not find its start" (E4) or "The printer has stopped" (E7). That is right in this test. **Switch it off and on after every such test**, because
it no longer knows where the head is.

On the page **Move**, the house in the middle asks "Go where?".

1. Head in the middle, choose **Left and right**, and tap the X switch by hand while the head moves. The head must stop, go back
   a little, creep forward 1 cm, and then the printer stops with the red page. Switch off and on.
2. The same with **Front and back**. Switch off and on.
3. **Left and right**, then **Front and back**, without touching anything. Both must run to their switch.
4. With the bed at least 5 cm below the nozzle, choose **Bed**. It finds left, right,
   front and back first, then the head goes to the middle. When the BLTouch pin is out and the bed moves, tap the
   pin. The bed must stop, and a little later the red page comes. Switch off and on. If the bed does not stop, switch
   off at once.
5. **Everything home**, without touching anything. Be ready to switch off.
6. Move the head to the left, with step 10 to about X 30, then with step 1. It must stop at X 16, with a small gap between the BLTouch and the frame.

### Test the BLTouch well

If the BLTouch misses, the nozzle presses into the bed. Its wires were moved to other plugs, and this board was never tried with it, so
test it before anyone else uses the printer:

1. In the Terminal send `G28`, then `M48 P20 X120 Y115` five times: no error, and a deviation under about 0.02.
2. **Everything home** 20 times, some of them with the bed at 60, and watch each one.

One miss is one too many: stop and look for the cause before you go on.

## 6. Heat

1. *For the helper > Heating*: tap "off" in the row **Nozzle** and type 60. Then the bed to 40. Only the right one may get warm.
2. **The hotend fan must blow all the time**, as long as the printer is on. If it does not, switch the heater off at once.
3. The case fan must run while the motors are on, and blow on all four drivers. About a minute after the motors are off it stops.
4. On the first page press **Filament**. Tap **In the printer now** and choose **Nothing**. Then tap **PLA** and follow the steps. At
   "Let go. It goes on by itself now." the filament must go in, not out.
5. *For the helper > Tune heaters*: **Nozzle** at 210, **Start**, and **Keep it** at the end. The same for the **Bed** at 60. The nozzle
   takes about 6 minutes, the bed about 20. Do this before step 7, because the bed is heated there.

<img src="pictures/tune.png" width="300">

## 7. Nozzle height and bed

1. *For the helper > Nozzle height > Type it*: the Probe Z offset that you wrote down, for example -2.10. Then **Set it with paper**.
   It shows each step and saves the number.

   <img src="pictures/height.png" width="300">
2. *For the helper > Bed > Bed screws > Measure*. Turn the screws as it says, then **Measure again**, until the bed is level.

   <img src="pictures/screws.png" width="300">
3. *For the helper > Bed > Bed map > Measure*. The bed gets warm, and the sensor taps 100 places in about 12 minutes. It saves the map by itself.

   <img src="pictures/map.png" width="300">
4. *Settings > Save and undo > Copy to the stick*, with a USB stick in the screen. Now you have a copy of everything but the bed map.

## 8. Pi, Wi-Fi, vibration and safety tests

First connect the Pi and the vibration sensor: sections 7 and 8 of [WIRING.md](WIRING.md), with steps 8 to 11 of
[../pi/README.md](../pi/README.md). They end with the first **full vibration calibration**, started on the screen: *More >
For the helper > Vibration test*.

<img src="pictures/vibration.png" width="300"> <img src="pictures/vibration-done.png" width="300">

| Do | Must happen |
| --- | --- |
| Unplug the Pi's USB cable during a print from the Pi, press **Stop** | Heaters off within about 10 s |
| Pause for more than 10 minutes, then press **Go on** | It heats up again before it moves |
| **Pause** and **Go on** once during the warm-up | It does not move to the bed |
| *More > Turn off* with a hot nozzle | It waits until the nozzle is cool |
| Print from the USB stick, then send a print from OrcaSlicer | The second one does not start, the first goes on |

After any later change at the head, the belts or the sensor, do the full calibration again. If it does not work, or if you
want to see the curves, use the program in [../shaper/README.md](../shaper/README.md), and the calibration on the screen
once more after it.

## 9. First prints, and stay with them

1. Slice a test cube (OrcaSlicer brings one: right-click on the empty plate, **Add Handy models > Orca Cube**) with the settings from [../orcaslicer/README.md](../orcaslicer/README.md) and tick
   **Quick vibration check**. Press **Upload**, and start it **on the screen**.
   - The file must have a picture. Only files that were sliced with the new settings have one, so slice older parts again.
   - The screen should say "Vibrations: all good". If the calibration has ended with a note that the short check will often be
     unsure, "Vibrations: not sure, no change" is normal too.
2. Print the same cube from a USB stick. The picture must be there too, and Pause, Go on and Stop must work.
3. Print something that takes several hours, and look at it often.

Then do steps 12 and 13 of [../pi/README.md](../pi/README.md), and give [USER-GUIDE.md](USER-GUIDE.md) to the person who prints.
Take the line "The printer is new and still being tested" out of it.

## What to watch

A PC cannot show these things. Look at them on purpose, and write down what is different:

| Where | Look at |
| --- | --- |
| Screen | Are colours and direction right? Does it react to a finger at once, also on the keyboard? Does a page stay half drawn? |
| Screen, after "Setting up the screen" | Letters and pictures are clean, also after switching off and on |
| Long prints | The minutes go down, the picture fills, the page never freezes. If it does: a print from the Pi goes on, stop it on OctoPrint's page. A print from the stick stands still on the part with the heaters on, so switch the printer off |
| Pictures from the stick | How long until they are there? The page must work meanwhile |
| **Stop** while it measures the bed or draws the test print | It ends after the present point. If not, press **Emergency stop** |
| Bed screws | Is the direction right ("tighten", "loosen")? It is worked out for M4 screws and was never tried |
| Heating | Nozzle and bed reach their number and stay there within about 2 degrees |
| Case fan and motor drivers | After an hour of printing: put the finger near the four heat sinks (not on them). Each must get air. The printer does not notice a hot driver in a print. If layers are shifted, check the fan and the heat sinks first. E6 only comes when you switch on |
| Case fan, slower | *For the helper > Settings > Heat > Case fan*: with 70 % it must still start and turn by itself |
| 5 V of the board | With the screen bright, a USB stick in it and the BLTouch pin out: at least 4.8 V between 5V and GND of SERVOS. If less, the screen may restart by itself |
| Saving | This board keeps its settings and the bed map inside its big chip. Change a value, press **Save**, switch off and on: is it still there? The map too? |
| Vibration test | Both axes give a number at the first or second try. The Pi has to know this board's clock for it. If it always says that the measurement is not clear, see [../shaper/README.md](../shaper/README.md) |
| Lost lines | *More*, a red dot: "A line to the printer was sent again". Once in a while is fine. Every day: look at the cable between board and screen |
| Reset button of the printer board, in a small print from the stick. Only if you can reach it without touching anything else, else leave this out | The screen says "The print has ended". Nothing moves and both heaters stay off. Switch off and on afterwards |
| The red page E8, if it ever comes | Press **Turn off**. Nozzle and bed must get cold. If they do not within some minutes, use the switch |
| Pi | The self-test in step 9 of its guide says no `BAD`. After switching on, the files are there within about 3 minutes |
| Times | "About 12 minutes", "about 7 minutes" and so on are calculated |

## Update later

**A new `firmware.bin` for the board sets its settings back to factory values, if Marlin's list of settings has changed. The version with the
new touch pages does that.** So always, in this order:

1. **Before the update:** put a USB stick into the screen. *For the helper > Settings > Save and undo > **Copy to the stick***.
   An older version of this project has no such page. There, send `M503` in OctoPrint's terminal and keep the answer as a text.
2. Write down the number on the page **Nozzle height**. The bed map is not in the copy.
3. Run `build.ps1` and make both cards again. New versions of screen, board and Pi belong together, so do all three. The Pi:
   chapter "Update" of [../pi/README.md](../pi/README.md).
4. Load both cards as in step 2 above, but without `M502`.
5. **After the update:** *Save and undo > **Load from the stick***. **Show** tells what will change. Press **Load it**, then **Save** at
   the top. With the text from `M503`: type the values that differ on the pages of *Settings*, then **Save**.
6. Compare **Nozzle height** with your note. Then *Bed > Bed map > Measure*.
7. On every computer: import the OrcaSlicer settings again. Files that were sliced before have no picture. Slice them again.
8. Try **Stop**, **Pause**, **Turn off**, and **Stop** in a vibration test once, while you stand next to the printer.

<img src="pictures/save.png" width="300"> <img src="pictures/load.png" width="300">

What was set on the screen itself (filament kinds, own buttons, brightness) stays there, and so does the touch adjustment. Only if `config.ini` has
changed, its values take the place of those on the screen. The Pi keeps its Wi-Fi, its files and the vibration calibration.

**Back to BTT's own screen firmware:** copy its files and its whole folder `TFT35` to the card, see [../tft/README.md](../tft/README.md).
