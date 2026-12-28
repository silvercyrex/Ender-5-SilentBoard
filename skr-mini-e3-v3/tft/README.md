# Screen firmware for the SKR Mini E3 V3.0 setup

BTT's touch firmware for the TFT35-E3 V3.0 with a simple main menu, a Wi-Fi screen for the Raspberry Pi, "Turn off", a
vibration test, and safer Stop and Pause. The messages between the screen and the Pi are in `../docs/PROTOCOL.md`.

| Here | What it is |
| --- | --- |
| `WiFi/` | the new source files, they go to `TFT/src/User/WiFi/` |
| `hooks.patch` | small changes to BTT's own files |
| `config.ini` | the settings. Lines changed for this printer have a `# >>` comment |
| `test/` | tests on a PC with a simulated printer, OctoPrint and Pi |

## Build

1. Get BTT's source: `https://github.com/bigtreetech/BIGTREETECH-TouchScreenFirmware`, commit `3c46b69`.
2. Copy the folder `WiFi` to `TFT/src/User/`.
3. In BTT's folder, run `git apply <path to>/hooks.patch`.
4. Build the environment `BIGTREE_TFT35_E3_V3_0` with PlatformIO.

## Install

Put the firmware `.bin`, `config.ini` and the folder `TFT35` (icons and fonts) on the screen's SD card and switch the
printer on. `../build.ps1` collects them in `../output/Screen`. `config.ini` is needed: it turns
on the port to the Pi. It also makes the printer home X and Y before every print from the screen, and turns the heaters off
after Stop. Saved settings, touch calibration, icons and fonts keep their format.

## Pause

Pause lifts the nozzle and parks it at the back left. Resume heats up again if needed and goes back. During the warm-up,
until the file has homed the printer and sent the first moves, Pause only stops: the nozzle stays where it is, because the
screen does not know its position yet.

## Vibration test

Menu > Settings > (question for the maintainer) > Machine > Vibration. It measures how the printer vibrates and saves the
result, so corners print cleaner. The bed must be empty and the printer cold. It takes about 7 minutes.

The Pi does the work. The screen starts it, shows how far it is, and has a Stop button. Meanwhile the page cannot be left
and the display stays bright. A print that starts from OctoPrint goes first and ends the test.

If the Pi stops answering, the screen ends the test itself. First it sends `M118 P2 vibration-check stop`. Marlin passes this on
to OctoPrint, in case only the wires between screen and Pi are cut. Then `M496` ends the shaking. The test has turned the direction
pins of X and Y without Marlin knowing it, so the head goes 0.4 mm to and fro: that makes Marlin write them again. Last,
`M84 X Y` switches the motors off. Marlin then does not park the head before the next homing, but it still moves if you use the *Move*
page.

The quick check at the start of a print from OctoPrint has no page. Its messages show for 3 seconds at the top of the
printing page (`M118 P1 A1 action:notification <text>`, at most 34 characters). The one that comes before the shaking
starts with "Vibration": from this word the screen knows that Marlin may have lost the position. Stop and Pause work
as always. If OctoPrint does not react to Stop, the screen ends the check with `M496` and does not park the head.

## Test

`python test/run.py <patched BTT folder> <zig.exe> <work folder> [test names]`

It needs Python and the Zig compiler on Windows. The pictures of all screens go to `<work folder>/out`, and
`python test/pictures.py <work folder>/out` makes PNG files from them. The test
`random-touch` taps at random. `vibration-random` does that on the vibration page, with lost lines and restarts of the Pi.
Set `SEED` to a number for another run. A test on the PC is no test on the printer: after an
update, try Stop, Pause, "Turn off" and Stop in a vibration test once while you stand next to it.
