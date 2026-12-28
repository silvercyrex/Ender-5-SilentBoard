# Icons and pictures of the touch screen

Everything here ends up in `TFT35/ui.bin` for the SD card of the screen. `python make_ui.py` makes it together with
`UI/ui_assets.h`, `ui_art.inc`, `ui_builtin.h` and `ui_corner.h`. Firmware and `ui.bin` must be of the same run.

| File | What it is |
| --- | --- |
| `icons.py` | the line icons as SVG paths in a field of 24 |
| `art.py` | the pictures, one function each |
| `draw.py` | the drawing tools for both |
| `sheet.py` | shows all of them: `python sheet.py <folder>` writes pictures at 1:1 and 3 times as large, dark and light. **Look at it after every change** |
| `make_models.py`, `models/` | example prints for the tests, not for the firmware: `.png` as from OrcaSlicer, `.qoi` and `.gcode` for the stick, `-S.pic` and `-L.pic` as the Pi sends them |
| `../test/test_assets.py`, `test_art.c` | checks: files fit together, old `ui.bin` is refused, every picture stays in its place |

## Pictures: `uiArt(x, y, ART_...)`

They stand free on the page (C_BG). **No dark box behind them**, also where `layouts.py` shows one: that box is only the place.
x, y is the left upper corner. They follow the theme and the colour of the filament.

| Picture | Size | Where | x, y |
| --- | --- | --- | --- |
| `ART_MODEL` | 130 x 144 | HOME, READY, WARM, PRINT, DONE, PAUSED, STOPPED, STOPASK: file without a picture | centred, bottom where the bottom of a real picture is |
| `ART_MODEL_S` | 80 x 88 | FILES, STICK: card of a file without a picture | centred in the card, done 0 (pale) |
| `ART_FIRST_FAR`, `_GOOD`, `_CLOSE` | 142 x 84 | FIRST | 16, 169, 322, y 58 |
| `ART_FIL_WARM`, `_OUT`, `_IN`, `_COLOUR` | 206 x 148 | FILMOVE step 1 to 4. `_WARM` also ESTEPS 1 while it heats | 16, 78 |
| `ART_SPOOL_BIG` | 206 x 148 | ESTEPS 1, choosing the kind | 16, 78 |
| `ART_MARK`, `ART_PUSH` | 206 x 148 | ESTEPS 2, 3 | 16, 78 |
| `ART_HEIGHT_READY`, `_HOME`, `_CHECK` | 206 x 148 | HEIGHT step 1, 2, 4 | 16, 78 |
| `ART_HEIGHT_PAPER` | 150 x 96 | HEIGHT step 3, SCREWS with paper | 16, 76 |
| `ART_BED_TOP` | 144 x 164 | SCREWS | 168, 60 |
| `ART_SHAKE_X`, `ART_SHAKE_Y` | 206 x 148 | VIB while it shakes left and right, front and back | 16, 78 |
| `ART_PRINTER` | 206 x 148 | CONNECT (after 20 s without an answer: pale), ABOUT | |
| `ART_SWITCH` | 196 x 236 | OFF, "You can switch off now" | 260, 42 |
| `ART_SPOOL` | 58 x 58 | HOME, card Filament | 270, 79 |
| `ART_SPOOL_S` | 48 x 48 | FILPICK, KINDS, in the colour of the kind | FILPICK: card + 47, 68 |
| `ART_STICK` | 206 x 148 | STICK without a stick | |
| `ART_SEND` | 206 x 148 | FILES, "Nothing sent yet" | |
| `ART_MESSAGE` | 120 x 104 | MESSAGES without a message | |
| `ART_PROBLEM` | 120 x 112 | where there is room for more than `I_WARN_56` | |
| `ART_FOLDER` | 88 x 72 | STICK, card of a folder | centred |

- `uiArtPart(x, y, art, done, filament)`: `done` 0 to 1000 as in `uiPic()`, rows below it are in colour and the others pale, 0 is all pale.
  `filament`: `C_FILAMENT` or the colour of a kind. White on the white page and black on the dark one are made visible.
- `uiArtLine(art, y, done)`: y of that border, for the yellow line. `uiArtSize()`: width and height.
- `uiArtMeasuring(16, 56, done, all)`: WARM while the bed is measured, 206 x 170. 25 points stand for all of them, the sensor stands on the one it measures. `all` 4: only the four corners (SCREWS). As drawing of a job: `draw()` in `UI_JOB`.
- Without `ui.bin` nothing is drawn. The words must be enough.

## Masks: `uiIcon(x, y, I_..., colour)`

| Mask | Size | For |
| --- | --- | --- |
| `I_PLATE_206` | 198 x 28 | bed below a model, C_SHADOW |
| `I_NOZZLE_MARK` | 26 x 36 | on the progress line, C_TEXT |
| `I_SHADOW_160` | 160 x 22 | below the model on the yellow card, `UI_MIX(C_SUN, C_INK, 6)`. HOME: 52, 244 |
| `I_PAUSE_BARS` | 34 x 42 | PAUSED: `uiDisc(cx, cy, 36, C_TEXT)`, then this in C_BG at cx - 17, cy - 21 |
| `I_KNOB` | 34 x 34 | the four screws on `ART_BED_TOP`: + 8 or + 102 in x, + 8 or + 122 in y. C_ICE good, C_HOT to turn, C_DIM not known |
| `I_DOT`, `I_PROBE` | 13 x 7, 32 x 104 | used by `uiArtMeasuring()` |
| `I_WARN_56`, `I_WIFI_132`, `I_WIFI_OFF_132`, `I_SPOOL_48` | square | PROBLEM, JOIN, no Wi-Fi, one colour spool |

## Icons: `I_<NAME>_<24, 28, 32 or 38>`

24 in rows and in the header, 28 in buttons, 32 back arrow, 38 on tiles. Each size is fitted to the pixels on its own, so do not scale.

| For | Names |
| --- | --- |
| Going around | back next up down left right home more list |
| Doing | check plus minus undo redo play pause stop trash edit save send drop erase shift eye eye_off power lock key |
| Printing | spool usb folder computer clock paper circles layers |
| Heat | heat cool fan nozzle sun |
| Moving | move motor speed point |
| Bed | bed grid gap sensor screw |
| Settings | gear tune help star switch screen cable card chart counter wave terminal |
| Messages | message info warn wifi wifi_off |

Tiles, one picture for each. HELPER: bed, gap, wave, move, chart, tune, gear, info. BED: grid, screw, sensor, circles, point, layers, help, tune.
SETTINGS: heat, spool, speed, move, motor, play, star, save. SYSTEM: info, counter, switch, card, screen, message, terminal, redo.

## Style

Flat, calm, few parts. Lines 3 pixels, borders of the bed 2, arrows 5. Straight edges on whole pixels: a line of 3 or 5 pixels has its middle on .5.
No slanted lines close beside each other, they look torn. Only colours of the theme, `shade()` for light and dark sides. Signs on C_ICE and C_HOT in C_BG.
