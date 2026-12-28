# Wi-Fi setup link (@W, version 1)

The touch screen uses this link to set up Wi-Fi on the Raspberry Pi and to calibrate the vibrations. It runs between the screen's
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
| `BUSY` | A print from the screen's SD card or USB stick is running. Repeated every 10 s |
| `FREE` | That print has ended |
| `POWEROFF` | Shut the Pi down safely |
| `SHAPE` | How is the vibration calibration doing? Asked once per second while its page is open |
| `SHAPE START` | Start a full calibration |
| `SHAPE STOP` | Stop it |

## Pi to screen

| Line | Meaning |
| --- | --- |
| `HELLO 1 <type>` | `PI` or `ESP32` |
| `AP <n> <signal> <security> <name>` | `n` 0 to 19, strongest first, each name once. Signal 0 to 100. Security 0 open, 1 password, 2 not supported |
| `END <count>` | End of the list |
| `STATE <word>` | `OFF` `IDLE` `JOINING` `OK` `BADPASS` `NOTFOUND` `NOADDR` `FAIL` `BUSY` `BYE` |
| `SSID <name>`, `IP <address>`, `NAME <host>` | Follow `STATE OK`, in this order. `NAME` is plain text, for example `ender5.local` |
| `SHAPE <state> <axis> <percent> <x> <y> <code>` | The answer to all three `SHAPE` words, see below |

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
- While the screen prints (after `BUSY`), `START` is answered with `FAILED ... PRINTING`.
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

## Examples

```
@W HELLO 1*64
@W JOIN 486F6D65 70617373776F726431*4D
@W SHAPE START*18
```
