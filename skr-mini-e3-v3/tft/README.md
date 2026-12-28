# Screen firmware for the SKR Mini E3 V3.0 setup

BTT's touch firmware for the TFT35-E3 V3.0 with a simple main menu, a Wi-Fi screen for the Raspberry Pi, "Turn off", and
safer Stop and Pause. The messages between the screen and the Pi are in `../docs/PROTOCOL.md`.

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

## Test

`python test/run.py <patched BTT folder> <zig.exe> <work folder> [test names]`

It needs Python and the Zig compiler on Windows. The pictures of all screens go to `<work folder>/out`, and
`python test/pictures.py <work folder>/out` makes PNG files from them. The test
`random-touch` taps at random. Set `SEED` to a number for another run. A test on the PC is no test on the printer: after an
update, try Stop, Pause and "Turn off" once while you stand next to it.
