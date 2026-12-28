# Link between screen and Pi (@W, version 1)

> Tested on a PC, with the real code of both sides. Not yet over real wires.

The touch screen uses this link to set up Wi-Fi on the Raspberry Pi, to calibrate the vibrations, and to show and print the
files that were sent from the computer. It runs between the screen's
**UART3** connector (port P3) and the Pi's GPIO14/15: 115200 baud, 8N1, 3.3 V. It never carries G-code.

## Line format

`@W <WORD> [fields]*HH` and a newline (`\n`; a `\r` before it is ignored).

- One space between fields.
- `HH`: two uppercase hex digits, the XOR of every byte before the `*`.
- Network names and passwords are sent as uppercase hex, two digits per byte.
- Longest line, with the newline: 98 bytes from the Pi, 220 bytes from the screen.
- Both sides silently drop a line that is malformed, too long or has a wrong checksum.
- The screen never passes anything from this port to Marlin, and never forwards Marlin's messages to it.

## Screen to Pi

| Line | Meaning |
| --- | --- |
| `HELLO 1` | Are you there? |
| `SCAN` | List the networks |
| `STATUS` | Send the current state |
| `JOIN <name> <password>` | Join. `-` as the password means an open network |
| `FORGET` | Remove the saved network |
| `BUSY` | The screen uses the printer: a print from its USB stick, or a job of its own that moves or heats (measuring the bed, changing filament, tuning). Never while OctoPrint prints or is paused. Repeated every 10 s |
| `FREE` | That has ended |
| `POWEROFF` | Shut the Pi down safely |
| `SHAPE` | How is the vibration calibration doing? Asked once per second while its page is open |
| `SHAPE START` | Start a full calibration |
| `SHAPE STOP` | Stop it |
| `LIVE` | How are things? Every 5 s, during a print from the USB stick every 30 s |
| `LIST <first> <count>` | Files from position `first` (0 to 999), `count` 1 to 4 |
| `FILE <id>` | One file, for the running print |
| `PIC <id> <size>` | Is there a picture? `size`: `S` or `L` |
| `GET <id> <size> <offset>` | The next block of it. `offset` is a multiple of 60 |
| `START <id> <n>` | Print it. `n` 0 to 9999: a new number for each press of the button, the same one when repeated |
| `DELETE <id>` | Delete it |
| `CURVE <axis>` | The curve of the last full calibration. `axis`: `X` or `Y` |

## Pi to screen

| Line | Meaning |
| --- | --- |
| `HELLO 1 <type>` | `PI` or `ESP32` |
| `AP <n> <signal> <security> <name>` | `n` 0 to 19, strongest first, each name once. Signal 0 to 100. Security 0 open, 1 password, 2 not supported |
| `END <count>` | End of the list |
| `STATE <word>` | `OFF` `IDLE` `JOINING` `OK` `BADPASS` `NOTFOUND` `NOADDR` `FAIL` `BUSY` `BYE` |
| `SSID <name>`, `IP <address>`, `NAME <host>` | Follow `STATE OK`, in this order. `NAME` is plain text, for example `ender5.local` |
| `SHAPE <state> <axis> <percent> <x> <y> <code>` | The answer to all three `SHAPE` words, see below |
| `LIVE <clock> <wifi> <state> <rev> <job> <percent> <minutes>` | See "Files and the running print" for this line and the next ones |
| `FILE <pos> <id> <minutes> <material> <name>` | One file |
| `LIST <first> <sent> <total> <rev>` | End of the list |
| `PIC <id> <size> <word> <bytes> <crc>` | Is there a picture |
| `PIX <offset> <data>` | A piece of the picture |
| `START <id> <n> <word>` | What became of it |
| `DELETE <id> <word>` | The same |
| `CURVE <axis> <heights>` | The curve |

## Rules

- `HELLO`, `STATUS`, `BUSY`, `FREE` and `POWEROFF` are answered within 2 s (`BUSY` and `FREE` with nothing).
- `SCAN` finishes within 15 s. The Pi waits 20 ms between `AP` lines.
- `JOIN` is answered at once with `STATE JOINING`, then with one final state within 40 s. The screen gives up after 45 s.
- `STATE OK` means the Pi has joined and has an address. If joining fails, the Pi goes back to the old network and keeps it.
- The Pi only speaks when asked, except for the final state after `JOIN`.
- `STATE BUSY` answers a `SCAN`, `JOIN` or `FORGET` while a `JOIN` is running, and a `POWEROFF` while OctoPrint is
  printing or calibrating.
- After `BUSY` the Pi must not let OctoPrint start a print, until `FREE` or until 60 s pass without another `BUSY`.
- A print that OctoPrint starts anyway is refused by the screen with `action:disconnect` over USB. The Pi connects
  OctoPrint to the printer again after `FREE`, or after 60 s without `BUSY`.
- `FORGET` is answered with `STATE IDLE`, or `STATE FAIL` if something is left. A failed `SCAN` answers `END 0`.
- `STATUS` during a `JOIN` answers `STATE JOINING`, and afterwards how it ended. The Pi can also answer `JOINING`
  while it reconnects by itself; then the screen asks again.
- A `JOIN` with a wrong length is dropped without an answer, so the screen checks the lengths first.
- After `STATE BYE` the Pi shuts down.
- Name: 1 to 32 bytes. Password: 8 to 63 printable ASCII characters, or exactly 64 hex digits. Both sides check this.
- The password is never sent back, logged or stored in the screen. Both sides clear their copies after use.

## The vibration calibration (`SHAPE`)

Every `SHAPE` line gets one answer within 2 s. If several are waiting, plain `SHAPE` questions share one answer. A Pi
with an older program does not answer at all.

- `state`: `NONE` `IDLE` `HOMING` `SHAKING` `THINKING` `SAVING` `DONE` `FAILED` `STOPPED`
- `axis`: `X`, `Y` or `-`
- `percent`: 0 to 100, of the whole calibration. It can go back once per axis: after "too strong for the sensor" the
  axis is measured again with less strength.
- `x`, `y`: the values of the last full calibration in tenths of Hz (`451` is 45.1 Hz), `0` if there is none
- `code`: one word, or `-`

| State | Codes |
| --- | --- |
| `NONE`: it cannot be used | `NOPLUGIN` OctoPrint has no plugin. `NOOCTO` OctoPrint does not run, does not answer or refuses the key. `NOPRINTER` OctoPrint is not connected to the printer. `NOSENSOR` SPI is off or the program is missing |
| `FAILED` | `NOSENSOR` `HOT` (a heater is on, the nozzle above 50 or the bed above 45 degrees) `PRINTING` `UNCLEAR` `LOST` (samples got lost) `PRINTER` `NOPLUGIN` `INTERNAL` |
| `DONE` | `-`, or `NOQUICK`: the values are good and saved, but the quick check before a print will often be unsure on this printer |

A side that does not know a code must not fail because of it. The screen shows an unknown one like `INTERNAL` after `FAILED`, and
ignores it after `DONE`.

- `SHAPE START` is answered with the new state: usually `HOMING X`, or `FAILED` with the reason. If OctoPrint does not
  run at all, the answer is `NONE ... NOOCTO`.
- While the screen prints or works (after `BUSY`), `START` is answered with `FAILED ... PRINTING`.
- `SHAPE STOP` is answered at once, but the state only changes when the printer stands still. Marlin always finishes
  its homing first, and that can take a minute.
- `DONE`, `FAILED` and `STOPPED` are shown for 60 s, then the state is `IDLE` again. `STOPPED` also means that no value was
  changed. A `STOP` that comes after the saving has begun has no effect, and the end is `DONE` or `FAILED`.
- If the Pi does not answer, the screen ends the calibration itself. It sends to Marlin: `M118 P2 vibration-check stop`, `M496`,
  `G4 P100`, `G91`, `G1 X0.4 Y0.4 F600`, `G1 X-0.4 Y-0.4 F600`, `G90`, `M84 X Y`. Marlin passes the first line on to OctoPrint. The plugin
  then ends a full calibration (`STOPPED`), also while it calculates. The small moves make Marlin write the direction pins again
  that the test has turned.
- The plugin asks Marlin every 5 s if it still shakes. If not, it ends too, and in a quick check the print goes on.
- If OctoPrint is slow, the Pi repeats its last answer for up to 10 s, then it says `NONE ... NOOCTO`.
- A print that OctoPrint starts during a calibration waits until the calibration has ended (`STOPPED`), then it runs.
- The quick check before a print is not shown here. It speaks through `//action:notification Vibration...`.

### Behind it: OctoPrint's plugin

`GET /api/plugin/vibration_check` returns
`{"state": "SHAKING", "axis": "X", "percent": 40, "x": 45.1, "y": null, "code": "", "text": "for people"}`.
`POST` with `{"command": "start"}` or `{"command": "stop"}` returns the same, with the new state. It needs an API key
or user with the right "Control".

**Quick check.** The line `M118 vibration-check quick` in a file that OctoPrint prints starts it. The plugin swallows
this line. Anywhere else it only prints a text. The next moving command in the file must be `G28`, then `M420 S1`.

### Behind the plugin: the listener

`python3 -I listener.py --mode quick|full --axis X|Y --steps-per-mm 80.00 --baseline FILE [--spi DEVICE] [--strength 1]`,
one process per axis. It never talks to the printer. One JSON object per line on stdout:

| Line | Meaning |
| --- | --- |
| `{"event":"ready","command":"M495 X A60 C2 F30 T60 O20 S","duration":15.3,"rate":3200}` | The sensor works and is recording. Send this command now |
| `{"event":"recorded"}` | The sweep is over |
| `{"event":"result","ok":true,"verdict":"same","frequency":45.07,"damping":0.061,"note":""}` | `measured`, `same`, `changed` or `unclear`. More fields below |
| `{"event":"error","code":"NOSENSOR","text":"A sentence."}` | `NOSENSOR` `NOBASELINE` `NOISY` `LOST` `UNCLEAR` `INTERNAL`. `"strength":1` in it means: try again with `--strength 1` |

More fields in `result`: `late`, the error of the start time that was found in the data, in seconds. In the mode `full` also `simple`: false
if the quick check will often be unsure. In the mode `quick` also `again`: false if a new full calibration would not help.

On stdin it takes `begin <time>`, the `time.monotonic()` when Marlin's `ok` to `M495` arrived, and `stop`. The end of
stdin means stop. In the mode `full` it writes `FILE.new`. The plugin renames it to `FILE` after `M500` has worked.

## Files and the running print

Eight words that came later: `LIVE` `LIST` `FILE` `PIC` `GET` `START` `DELETE` `CURVE`. `HELLO 1` stays. A Pi with an older
program does not answer them at all, and an older screen never asks them. Numbers have no leading zeros, except the clock.

- `<id>`: 8 uppercase hex digits, the first 8 of SHA-256 over path, date and size of the file. A changed file gets a new id.
  The screen never sees a path. Never `00000000`.
- `<rev>`: 4 uppercase hex digits. Changes when anything in the list of files changes. `-`: the list is not known yet.
- `<name>`: 1 to 30 bytes of UTF-8 as uppercase hex, no byte below 20, only U+0020 to 7E and U+00A0 to 17F.

### `LIVE`

`@W LIVE 31405 1 PRINTING 7F3A 1A2B3C4D 42 95*HH`, 8 fields with the word, at most 52 bytes. Answered within 0.2 s, from memory.

| Field | Values |
| --- | --- |
| `clock` | 5 digits: the weekday (1 Monday to 7 Sunday), then hours and minutes. `31405` is Wednesday 14:05, local time. `-` until the Pi has got the time from the internet since it was switched on |
| `wifi` | `1` connected, `0` not |
| `state` | See below |
| `rev` | See above |
| `job` | Id of the file that prints or is paused, or `-`. Also `-` as long as the list of the Pi does not have it (just after "Upload and print"), so the screen never asks for a file that the Pi cannot find. The Pi reads its list again at once then |
| `percent` | 0 to 100 |
| `minutes` | Minutes left, 0 to 9999, or `-` if unknown |

| State | Meaning |
| --- | --- |
| `STARTING` | OctoPrint does not answer, and the Pi runs for less than 5 minutes |
| `OFF` | It does not answer later than that. The screen treats an unknown word like `OFF` |
| `KEY` | OctoPrint refuses the key |
| `NOPRINTER` | OctoPrint is not connected to the printer |
| `HELD` | OctoPrint is kept away because the screen prints (`BUSY`). Files can be looked at, not started |
| `READY` | Can print |
| `PRINTING` `PAUSED` | Also while it starts, pauses or goes on |
| `ENDING` | Cancelling or finishing |

If OctoPrint is only slow, the last answer is repeated for 10 s. The Pi asks OctoPrint only while `LIVE` came in the last 60 s.

### `LIST` and `FILE`

- `LIST 0 3` is answered with up to 3 `FILE` lines and one `LIST` line at the end, 20 ms between lines, within 2 s. Newest first.
- `pos`: 0 to 3, the place inside this answer. `minutes`: 0 to 9999, 0 is unknown. `material`: 1 to 6 of `A-Z 0-9`, or `-`.
- `sent`: number of `FILE` lines of this answer. `total`: 0 to 999, or `-` if the list is not known.
- `FILE <id>` is answered with one `FILE 0 <id> ...`. Unknown id: `FILE 0 <id> 0 - -`, the only case where the name is `-`.
- The longest `FILE` line has 95 bytes.

### `PIC` and `GET`

- Two sizes: `S` at most 112 x 96, `L` at most 176 x 150 points. The empty border is cut off. Never larger than the original.
- `word`: `READY`, `WAIT` (is being made, ask again in 1 s), `NONE` (the file has no picture), `GONE` (no such file).
  `bytes` 1 to 13249 and `crc` 4 uppercase hex digits. Unless `READY` both are `0`.
- `crc` is CRC-16/CCITT-FALSE over all bytes of the picture: polynomial 1021, start FFFF, `123456789` gives 29B1.
- `GET` is answered at once with up to 4 `PIX` lines, for `offset`, `offset` + 60 and so on. Each has 60 bytes, the last one of the
  picture fewer, as Base64 with `=` at the end. At most 97 bytes. No pause between the lines.
- If the picture is not there (any more), `GET` is answered with the `PIC` line. An `offset` at or behind the end, or one that is
  no multiple of 60, is dropped.
- The screen asks again from the first missing byte when 0.3 s pass without a line.

The picture, all numbers with the high byte first:

| Bytes | Content |
| --- | --- |
| 0 | Kind. 1: runs. 2: flat. The Pi takes the shorter one |
| 1, 2, 3 | Width, height, number of colours (1 to 15) |
| 3 per colour | RGB565 (2 bytes), alpha (1 byte, 255 is solid) |
| Rest, kind 1 | Runs over all points, row by row. High half: colour, 0 is transparent. Low half: length - 1. If it is 15, one byte follows: length = 16 + byte |
| Rest, kind 2 | 4 bits per point, the first one in the high half, no gaps between rows |

### `START` and `DELETE`

- `START` is answered within 12 s with one `word`: `OK` (it prints), `GONE` (no such file, or changed), `BUSY` (something prints or
  calibrates, or the screen prints), `NOPRINTER`, `NOOCTO` (OctoPrint does not run or refuses the key), `FAIL`.
- The same `id` and `n` within 60 s: the Pi gives its answer again, or none while it still works on it. It never starts twice.
- The Pi looks at everything again before it starts, also at `BUSY`. The screen asks "Is the bed empty?" before.
- `DELETE` is answered within 5 s: `OK` `GONE` `BUSY` (it prints) `NOOCTO` `FAIL`. Deleting is final. The screen asks first.
- The screen asks one of `LIST` `FILE` `PIC` `GET` `START` `DELETE` `CURVE` at a time. `LIVE`, `BUSY` and `SHAPE` may come between.

### `CURVE`

`CURVE X <heights>`: 80 uppercase hex digits, 40 heights of 00 to FF. The first is the shaking at 15 Hz, the last at 120 Hz, in
equal steps (2.69 Hz). `FF` is the highest one of this axis. `CURVE X -` if there is no calibration yet or the plugin does not have it.
95 bytes. Answered within 2 s.

The full test writes the heights into its result file, and the plugin gives them with its status as `"curve_x"` and `"curve_y"`,
each the same 80 digits or `""`.

## Examples

```
@W HELLO 1*64
@W JOIN 486F6D65 70617373776F726431*4D
@W SHAPE START*18
@W LIVE*21
@W LIVE 31405 1 READY 7F3A - 0 -*7B
@W GET 1A2B3C4D S 240*24
```
