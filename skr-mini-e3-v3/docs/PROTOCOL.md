# Wi-Fi setup link (@W, version 1)

The touch screen uses this link to set up Wi-Fi on the Raspberry Pi. It runs between the screen's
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

## Pi to screen

| Line | Meaning |
| --- | --- |
| `HELLO 1 <type>` | `PI` or `ESP32` |
| `AP <n> <signal> <security> <name>` | `n` 0 to 19, strongest first, each name once. Signal 0 to 100. Security 0 open, 1 password, 2 not supported |
| `END <count>` | End of the list |
| `STATE <word>` | `OFF` `IDLE` `JOINING` `OK` `BADPASS` `NOTFOUND` `NOADDR` `FAIL` `BUSY` `BYE` |
| `SSID <name>`, `IP <address>`, `NAME <host>` | Follow `STATE OK`, in this order. `NAME` is plain text, for example `ender5.local` |

## Rules

- `HELLO`, `STATUS`, `BUSY`, `FREE` and `POWEROFF` are answered within 2 s (`BUSY` and `FREE` with nothing).
- `SCAN` finishes within 15 s. The Pi waits 20 ms between `AP` lines.
- `JOIN` is answered at once with `STATE JOINING`, then with one final state within 40 s. The screen gives up after 45 s.
- `STATE OK` means the Pi has joined and has an address. If joining fails, the Pi goes back to the old network and keeps it.
- The Pi only speaks when asked, except for the final state after `JOIN`.
- `STATE BUSY` answers a `SCAN`, `JOIN` or `FORGET` while a `JOIN` is running, and a `POWEROFF` while OctoPrint is printing.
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

## Examples

```
@W HELLO 1*64
@W JOIN 486F6D65 70617373776F726431*4D
```
