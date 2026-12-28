| Page | Title | From | Level | Package | While printing | Content |
| --- | --- | --- | --- | --- | --- | --- |
| ASSETS | One thing is missing | - | 0 | P0 | yes | Start without a usable ui.bin |
| CONNECT | Starting | - | 0 | P0 | no | Until the printer answers. After 20 s: what to check |
| HOME | Ready to print | - | 0 | P0 | no | Print, Filament, More, temperatures, "Cool, safe to touch" |
| MORE | More | HOME | 0 | P0 | no | Wi-Fi, Warm up, Brightness, For the helper, Turn off, "1 message, read it" |
| PROMPT | (text of the printer) | - | 0 | P0 | yes | Questions of Marlin and of the file (M0, M600, prompts) |
| PROBLEM | The printer has stopped | - | 0 | P0 | yes | After kill, thermal error or 30 s without an answer in a print |
| MESSAGES | Messages | MORE | 0 | P0 | yes | The last 10 messages. Also a tile in SYSTEM |
| FILES | Sent from the computer | HOME | 0 | P1 | no | Three cards with picture, name, time. Pages, USB stick |
| STICK | On the USB stick | FILES | 0 | P1 | no | The same cards for the stick |
| READY | (name of the file) | FILES | 0 | P1 | no | Large picture, time, filament, "Is the bed empty?" |
| WARM | Starts in about 3 min | READY | 0 | P1 | only then | Steps: warm up, measure, start. Pale picture |
| FIRST | First layer | WARM | 0 | P1 | only then | Three drawings, Closer, Away, Stop, Good |
| PRINT | (name of the file) | WARM | 0 | P1 | only then | Picture filled from below, percent, minutes, ready at |
| ADJUST | Adjust | PRINT | 0 | P1 | only then | Speed, nozzle heat, cooling fan, More, Normal, Stop |
| ADJUST2 | More to adjust | ADJUST | 0 | P1 | only then | Rows, see 3.3 |
| STATUS | What it does now | ADJUST2 | 0 | P1 | yes | Real and wanted heat, fan, speed, flow, height, layer, place. Only to read |
| PART | Leave out a part | ADJUST2 | 0 | P1 | only then | The part being printed now, or a name. Print it again |
| STOPASK | Stop the print? | PRINT | 0 | P1 | only then | Stop it, Keep printing |
| STOPPED | Print stopped | STOPASK | 0 | P1 | no | Stopping (after 3 s with emergency stop), then: let it cool, The bed is empty now |
| PAUSED | Paused | PRINT | 0 | P1 | only then | Go on, Filament, Stop |
| DONE | Your print is ready | PRINT | 0 | P1 | no | Let the bed cool, how long it took, I took it off |
| WARMUP | Warm up | MORE | 0 | P2 | no | One card for each filament, Cool down |
| FILPICK | Which one goes in? | HOME | 0 | P2 | no | Three cards, what is in the printer now, Take it out |
| FILMOVE | (name of the step) | FILPICK | 0 | P2 | only in a pause | Four steps: warm, out, in, colour |
| NETS | Choose your Wi-Fi | MORE | 0 | P5 | no | Networks, up and down, other name |
| PASS | Password for (name) | NETS | 0 | P5 | no | Keyboard |
| JOIN | Connecting | PASS | 0 | P5 | no | Waiting, or what went wrong |
| ONLINE | Connected | MORE | 0 | P5 | no | QR code, address, Other Wi-Fi |
| OFF | Turn off | MORE | 0 | P5 | no | Question, waiting for 50 degrees, You can switch off now |
| BRIGHT | Brightness | MORE | 0 | P4 | yes | Now, when idle |
| HELPER | For the helper | MORE | 0 | P4 | yes | Bed, Nozzle height, Vibration, Move, Heating, Tune heaters, Settings, System |
| BED | Bed | HELPER | 1 | P3 | no | Bed map, Bed screws, Height sensor, Test print, Each point, Stored maps, Map tools, Map settings |
| MAP | Bed map | BED | 2 | P3 | no | 5 x 5 fields, "Flat" or "Not flat", Measure again |
| SCREWS | Bed screws | BED | 2 | P3 | no | Four corners with turns, Measure, With paper |
| SENSOR | Height sensor | BED | 2 | P3 | no | Rows: pin, self test, reset, repeat test, its place |
| MESHTEST | Test print | BED | 2 | P3 | no | Filament, thickness, nozzle size, Start |
| POINTS | Each point | BED | 2 | P3 | no | 10 x 10 fields, arrows, higher, lower, go there |
| SLOTS | Stored maps | BED | 2 | P3 | no | 7 places with name, Load, Store |
| MAPTOOLS | Map tools | BED | 2 | P3 | no | Rows, see 3.3 |
| MAPSET | Map settings | BED | 2 | P3 | no | Use the map, fade height, shift |
| HEIGHT | Nozzle height | HELPER | 1 | P3 | no | The number, Set it with paper, Change the number |
| VIB | Vibration test | HELPER | 1 | P5 | no | Two results, chart, Test again, By hand |
| SHAPE | Vibration by hand | VIB | 2 | P5 | no | Four values, shake left-right, shake front-back |
| MOVE | Move | HELPER | 1 | P2 | no | Arrows, step, home, motors, park, position |
| HEAT | Heating | HELPER | 1 | P2 | no | Chart, nozzle, bed |
| TUNE | Tune heaters | HELPER | 1 | P2 | no | Nozzle, bed, temperature, Start |
| SETTINGS | Settings | HELPER | 1 | P4 | yes | Heat, Filament, Speed, Axes, Motors, Print and pause, Own buttons, Save |
| S_HEAT | Heat | SETTINGS | 2 | P4 | yes | Rows, see 3.2 |
| S_FIL | Filament | SETTINGS | 2 | P4 | yes | Rows, and: Filament kinds, Push or pull, Measure the extruder |
| KINDS | Filament kinds | S_FIL | 3 | P2 | yes | Name, material, words, nozzle, bed, colour of three kinds |
| PUSH | Push or pull | S_FIL | 3 | P2 | no | Length, speed, Push, Pull |
| ESTEPS | Measure the extruder | S_FIL | 3 | P2 | no | Four steps |
| S_SPEED | Speed | SETTINGS | 2 | P4 | yes | Rows, see 3.2 |
| S_AXES | Axes | SETTINGS | 2 | P4 | no | Rows, and: Set zero here, Remember this place |
| S_MOTOR | Motors | SETTINGS | 2 | P4 | no | Rows, and: Check the motor chips, Chip timing |
| CHOP | Chip timing | S_MOTOR | 3 | P4 | no | Rows, see 3.2 |
| S_PRINT | Print and pause | SETTINGS | 2 | P4 | no | Rows, see 3.2 |
| OWN | Own buttons | SETTINGS | 2 | P4 | no | Six buttons, Change |
| SAVE | Save and undo | SETTINGS | 2 | P4 | no | Rows, see 3.3 |
| SYSTEM | System | HELPER | 1 | P4 | yes | About, Counters, Switches, Card, Screen, Messages, Terminal, Restart |
| ABOUT | About | SYSTEM | 2 | P4 | yes | Printer, versions, limits, address |
| STATS | Counters | SYSTEM | 2 | P4 | yes | Prints, hours, filament, Set to zero |
| SWITCHES | Switches | SYSTEM | 2 | P4 | no | Three switches, live |
| CARD | Card slot | SYSTEM | 2 | P4 | no | Files, delete, take out, put in. No printing from it, see 2.2 |
| SCREEN | Screen | SYSTEM | 2 | P4 | yes | Rows, and: Adjust the touch, Cable |
| CABLE | Cable | SCREEN | 3 | P4 | no | Rows for the link to the printer |
| TERMINAL | Terminal | SYSTEM | 2 | P4 | no | Answers, keyboard, Debug |
| RESTART | Stop and restart | SYSTEM | 2 | P4 | yes | Emergency stop first, then the rows of 3.3 |
