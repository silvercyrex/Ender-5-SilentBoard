# OrcaSlicer for the Ender 5 with the touch screen

Settings for this printer, and a check box **Quick vibration check** like the ones for Bambu Lab and Snapmaker printers.
For OrcaSlicer 2.5.5 or newer. Do this once on every computer.

## 1. Install the check box

1. In OrcaSlicer open the menu at the top left and choose **Plugins**.
2. Click the small arrow next to **Install plugin**, then **Install local plugin**. Choose `vibration_check.py` from this folder.
3. Tick **Activate** in the row "Vibration check". Close the window.
4. Open the **Prepare** tab. The box is below the 3D view. From now on it is there each time OrcaSlicer starts.

You can drag it to another side by its title.

## 2. Import the settings

1. Choose **File > Import > Import Configs...**
2. Choose **Ender 5 Touch - OrcaSlicer presets.zip**. It should say that 7 configs were imported.
3. As printer choose **Ender 5 Touch 0.4 nozzle**. Do not use "Ender 5 BLTouch": it is for the old board and has no
   vibration check.
4. Connect it to the printer, see [../pi/README.md](../pi/README.md#10-set-up-orcaslicer).

Qualities, filaments, first print and fine tuning are the same as in
[../../orcaslicer/README.md](../../orcaslicer/README.md). **Never set the nozzle above 240.**

**Import them again whenever this project was updated, and slice older files again.** Since the newest version the settings do two more things in
each file:

- **Two small pictures of the model.** The printer's screen shows them in its list and while it prints. Files from before have none, they print all the same.
- **Marks for each part on the plate** ("Exclude objects"). So one part that has come loose can be left out while the others go on: *Adjust > More > Leave out a part*.

## The check box

- **Ticked** (as at the start): the printer first heats up, then shakes the head for a short time, then prints. This adds
  2 to 3 minutes. OrcaSlicer's own time does not include them.
- **Not ticked:** the print starts as usual.
- OrcaSlicer remembers your choice. It counts at the moment you press **Print**, **Upload and print** or **Export**.
  You need not slice again after a change.

The check needs the sensor on the print head and **one full calibration**, started on the printer's screen: *More > For the helper >
Vibration test*.
Without them, or if something is unclear, the printer skips the check, says so, and prints with the saved values.

## What is different from Bambu Lab

| Bambu Lab | Here |
| --- | --- |
| The box is in the window that opens when you send a print | The box is always there, below the 3D view |
| The printer gets the choice together with the print | The choice is written into the file. Printing the same file again does the same again |

Both have the full calibration on the screen of the printer.

A file on a USB stick in the screen always prints without the check, ticked or not.

## If something is wrong

| You see | Do this |
| --- | --- |
| The box is gone | Press the space bar, type `vibration`, and choose **Show the vibration check box**. Or start OrcaSlicer again |
| It is ticked, but the printer does not check | Is the printer **Ender 5 Touch** and the quality one of the three "... - Ender 5 Touch"? If yes, look at the message on the printer |
| "Plugins required by the current preset are not activated" | Click **Activate Now** |
| "Local plugins required by the current preset are missing", and Slice is gray | Install `vibration_check.py` again. Or empty **Slicing Pipeline Plugin** in the process settings, page **Others** (Advanced), and save |

## For the helper

- **A computer without the plugin** can use these settings and slice normally. The line `; VIBRATION_CHECK_HERE` then stays
  in the file as a comment, so there is no check. But once a quality was imported or saved while the plugin was active, OrcaSlicer
  notes the plugin in it. After that it does not slice when the plugin is missing.
- **Own qualities:** make them from one of the three, then the check still works. In others, enter `Vibration check` as
  Slicing Pipeline Plugin.
- **How it works:** the start G-code has the line `; VIBRATION_CHECK_HERE` between `M109 S150` and `G28`. For each file that
  is saved or sent, the plugin changes it to `M118 vibration-check quick`. OctoPrint sees that line and does the check. If
  the plugin has a problem, the file stays as it was and the export goes on. The reason is in OrcaSlicer's log.
- The preview shows the G-code before this change.
- **Settings are made by a program.** Change them in `../../orcaslicer/presets`, then run `python make_presets.py`.
  Only the names, the line above, the plugin, the notes, the pictures (`thumbnails`) and the marks (`exclude_object`) differ. The
  pictures must stay `176x176/QOI, 300x300/PNG`: the screen reads the first one from a USB stick, the Pi the second one.
- **Tests:** `python tests/test_plugin.py`, `python tests/test_presets.py` and
  `python tests/test_orca.py "path of orca-slicer.exe"`.

> **Not tested yet:** the pictures (the command line of OrcaSlicer makes none, so look for `thumbnail_QOI begin 176x176` and
> `thumbnail begin 300x300` at the top of an exported file), the box and the change of the file inside the running OrcaSlicer. Tested on a PC: the plugin with
> a pretend OrcaSlicer, and slicing with the real one. After installing, export one file with the box ticked and one
> without, open both in a text editor and look for `M118 vibration-check quick`.
