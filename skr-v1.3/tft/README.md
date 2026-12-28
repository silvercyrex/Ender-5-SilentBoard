# Screen firmware for the SKR V1.3 setup

BTT's touch firmware for the TFT35-E3 V3.0 with our own interface instead of BTT's menus. The part behind it (talking to the
printer, printing from the USB stick) is BTT's, with safer Stop and Pause. The messages between the screen and the Pi are in `../docs/PROTOCOL.md`.

| Here | What it is |
| --- | --- |
| `UI/` | the interface: drawing, pages, questions. Goes to `TFT/src/User/UI/` |
| `WiFi/` | the Pi, turning off, vibration test, guards for Stop, Pause and lost lines. Goes to `TFT/src/User/WiFi/` |
| `hooks.patch` | changes to BTT's own files. Its menus are not compiled any more |
| `assets/` | letters and icons, `make_ui.py` makes `TFT35/ui.bin` from them |
| `design/` | the plan: `DESIGN.md` is made by `check.py` and `make.py` from the other files there |
| `config.ini` | the settings. Lines changed for this printer have a `# >>` comment |
| `test/` | tests on a PC with a simulated printer, OctoPrint and Pi, and the size of the program |

## Build

`../build.ps1` does all of it. By hand:

1. Get BTT's source: `https://github.com/bigtreetech/BIGTREETECH-TouchScreenFirmware`, commit `3c46b69`.
2. Copy the folders `UI` and `WiFi` to `TFT/src/User/`.
3. In BTT's folder, run `git apply <path to>/hooks.patch`.
4. Build the environment `BIGTREE_TFT35_E3_V3_0` with PlatformIO.

The program may have 224,000 bytes. It is nearly full, see 8.8 in `design/DESIGN.md` before you add something.

## Install

Copy **three things** to an SD card (FAT32, at most 32 GB): the firmware `.bin`, `config.ini`, and the folder `TFT35` with its one file `ui.bin`.
`../build.ps1` puts them together in `../output/Screen`. Switch off, put the card into the screen, switch on.

- `ui.bin` has the letters, icons and help texts. It belongs to exactly this firmware, so always copy both. The screen refuses a wrong one and
  says "One thing is missing". While it copies the right one it shows "Setting up the screen."
- `config.ini` is needed: it turns on the port to the Pi. It also makes the printer home X and Y before every print from the screen, and turns the
  heaters off after Stop. It is read once. Values that were changed on the screen stay, until a `config.ini` with another content comes.
- An empty file `reset.txt` on the card brings back our normal values of the screen and asks for the touch adjustment.
- Saved settings and the touch adjustment keep their format.
- BTT's own icons are overwritten. To go back to BTT's firmware, copy its `.bin`, its `config.ini` and its whole folder `TFT35`.

**Update:** the printer's own settings can be lost when its firmware is new as well. Copy them to a USB stick before, see "Update later" in
`../docs/FIRST-START.md`.

## Pause

Pause lifts the nozzle and parks it at the back left. Resume heats up again if needed and goes back. During the warm-up,
until the file has homed the printer and sent the first moves, Pause only stops: the nozzle stays where it is, because the
screen does not know its position yet.

## Vibration test

More > For the helper > Continue > Vibration test. It measures how the printer vibrates and saves the
result, so corners print cleaner. The bed must be empty and the printer cold. It takes about 7 minutes.

The Pi does the work. The screen starts it, shows how far it is, and has a Stop button. Meanwhile the page cannot be left
and the display stays bright. A print that starts from OctoPrint goes first and ends the test.

If the Pi stops answering, the screen ends the test itself. First it sends `M118 P2 vibration-check stop`. Marlin passes this on
to OctoPrint, in case only the wires between screen and Pi are cut. Then `M496` ends the shaking. The test has turned the direction
pins of X and Y without Marlin knowing it, so the head goes 0.4 mm to and fro: that makes Marlin write them again. Last,
`M84 X Y` switches the motors off. Marlin then does not park the head before the next homing, but it still moves if you use the *Move*
page.

The quick check at the start of a print from OctoPrint has no page of its own. While it shakes, the warm-up page says "Short shake test".
Its messages show for some seconds at the top (`M118 P1 A1 action:notification <text>`, at most 34 characters). The one that comes before the shaking
starts with "Vibration": from this word the screen knows that Marlin may have lost the position. Stop and Pause work
as always. If OctoPrint does not react to Stop, the screen ends the check with `M496` and does not park the head.

## Test

`python test/run.py <clean BTT clone> <zig.exe> <work folder> [what]`

"what" is a test file (`core`, `data`, `cover`, `layout`, `art`, `files`, `print`, `move`, `bed`, `settings`, `wifi`, `link`, `lost`, `walk`) or one test (`print/pause`), nothing
means all. It clones and patches BTT's source by itself. It needs Python and the Zig compiler on Windows. The pictures of all
pages go to `<work folder>/out`. After it, `python test/guide_pictures.py <work folder>` makes the pictures of the guides in `../docs` new.

`data` tests the printer side: all settings, saving, the copy on the stick, Stop in every kind of job, both boards. `cover` opens every page and
taps on everything that `design/pages.py` promises. `walk` goes whole ways like a person, from the first start to the finished print, and makes a
picture of every step. `lost` takes lines, answers and whole wires away between screen and printer, and lets one of them start again.

`python test/coverage.py [firmware.elf]` stops when an option of Marlin has no place on the screen, or when `USER-GUIDE.md` names a button that does
not exist. After a new option has got its place in
`design/pages.py`, run it with `--learn`.

`python test/size.py <clean BTT clone> <bin folder of GCC 7.2.1 for ARM> <work folder>` shows the size of each part and checks the limits.
It needs a work folder of its own, not the one of `run.py`.

`python test/cards.py <output folder>` looks if firmware and `ui.bin` belong together and fit. `build.ps1` runs it at the end.

The simulated printer has the board of this folder: `run.py` reads its name from `../marlin/changes.txt`. Single tests take the other board or an
older printer firmware. The screen program itself is the same for the SKR Mini E3 V3.0, see 8.9 in `design/DESIGN.md`.

The test `core/random-touch` taps at random. `wifi/vibration-random` does that on the vibration page, with lost lines and restarts of
the Pi. Set `SEED` to a number for another run, and `NOISE=10` to damage 10 of 1000 lines to and from the printer.

**Nothing here has run on a real screen yet**, only on a PC with simulated parts. What to look at first is in `../docs/FIRST-START.md`,
"What to watch". Also after an update, try Stop, Pause,
"Turn off" and Stop in a vibration test once while you stand next to it.
