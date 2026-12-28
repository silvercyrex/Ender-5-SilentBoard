# Measuring the ringing (input shaping)

After a fast corner the print head swings a little. In the print you see waves next to edges. Marlin can
cancel this if it knows how fast each axis swings (`M593`). This tool measures it: Marlin shakes the head,
a sensor on the head feels the answer, and the Raspberry Pi calculates the values.

There are two ways to use it. Both need the same sensor.

| | Who starts it | What it does |
| --- | --- | --- |
| **Automatic** | The helper, on the touch screen (*More > For the helper > Vibration test*). The quick check: everybody | *Full calibration*: measures both axes and saves the values, about 7 minutes. *Quick check*: a tick in the slicer, before a print, 2 to 3 minutes. OctoPrint's plugin does the work (`../pi`), with `listener.py` from this folder |
| **Command line** | The person who sets the printer up | `measure_shaping.py`: tests the sensor, shows every step, makes a chart and keeps the raw data. For the first time, and when something is unclear |

Steps 1 to 4 are for the person who sets the printer up, once. A new full calibration is needed after mechanical
changes: new belts or belt tension, another hotend, fan or head plate, or if the sensor was moved.

> **Not tested on the real printer yet.** It was tested on a PC with a pretend printer and sensor. Stay next
> to the printer, with a hand near the power switch. See [What is not confirmed](#what-is-not-confirmed).

## Firmware

The printer firmware from `../build.ps1` already contains what the tool needs. Nothing has to be added. If the
tool says "this firmware does not know M495", an older firmware is on the board: build and flash the present one.

Background: in plain Marlin 2.1.3, `M495` only works if another feature (`FT_MOTION`) is on, and stopping a test at
the wrong instant can damage Marlin's acceleration limit. `../marlin/marlin.patch` fixes both.

## You need

- An **ADXL345** board with SPI pins, for example a "GY-291". An ADXL343 works too.
- Six wires, long enough to reach the head in the **back right corner** (about 1 m). Use twisted pairs: each signal
  together with a GND or 3.3 V wire. Keep them away from motor cables. The wires bend with every move, for years.
  So take **stranded, flexible** wire, for example from a soft network *patch* cable. The stiff network cable for walls has
  solid wires and breaks.
- Two M3 screws, or a printed bracket with screws. Tape and glue pads are too soft.
- Cable ties, and a plug with a lock at the sensor (or solder the wires).

## 1. Mount the sensor

The sensor **stays on for good**, also while printing. Otherwise there is no quick check. So:

- **Not too hot.** The chip may get 85 °C at most. Keep it away from the heater block and out of the hot air under the
  bed's edge. After the first long print, touch the board: if you cannot keep the finger on it, move it.
- **Strain relief.** Fix the cable with a cable tie at the head, right next to the sensor, and again at the frame. The plug
  must not carry any force. Let it run along the other head cables, but not twisted together with the motor cable.
- **Look at the cable** now and then. A chafed 3.3 V wire that touches the frame can switch the Pi off, and with it the print.
- Do not turn or move the sensor later. The quick check notices it and says "unclear" until the next full calibration.

Where and how:

- One sensor **on the print head** is enough. On this printer the head moves in X and in Y, the bed only in Z.
- Screw it tightly to the metal head plate, close to the nozzle but away from the heater. Not on a fan
  cover or a cable.
- **Higher than the nozzle.** Sensor board, screws, plug and cable must be at least 5 mm higher than the nozzle
  tip. Nothing may hang near or under the BLTouch pin. Every measurement homes Z, and the probe stops the bed only
  about 2 mm below the nozzle. Anything lower is pressed onto the bed first, and one Ctrl+C does not stop homing.
  Look from the side with the bed a few millimeters below the nozzle.
- Any angle is fine. The tool finds the direction by itself.
- The board's back must not touch metal. Use plastic washers.
- Keep the left side of the head free. The BLTouch already touches the frame at X15.
- Keep 5 mm around the BLTouch free, also when its pin is out, and do not put metal next to it.
- Move the head by hand (motors off) to all corners, with the bed at the top and at the bottom. No cable may pull or
  touch the bed, and nothing may touch the frame.

## 2. Connect the wires

**Switch the Pi off first.** 3.3 V only: 5 V on a signal pin destroys the Pi.

| Sensor | Pi pin | Name on the Pi |
| --- | --- | --- |
| VCC (3V3) | 17 | 3.3 V |
| GND | 25 | GND |
| CS | 24 | GPIO8 (CE0) |
| SDO | 21 | GPIO9 (MISO) |
| SDA (SDI) | 19 | GPIO10 (MOSI) |
| SCL (SCLK) | 23 | GPIO11 (SCLK) |

INT1 and INT2 stay free. The screen's Wi-Fi wires on pins 6, 8 and 10 (GPIO14 and 15) stay where they are.

## 3. Switch SPI on

If you follow [../pi/README.md](../pi/README.md), its installer has done this step. The programs are then in
`/opt/printer-shaper`, so write `cd /opt/printer-shaper` instead of `cd shaper` below. For the command line tool alone, on
the Pi:

```
sudo raspi-config nonint do_spi 0
sudo reboot
```

Copy this folder to the Pi. On your PC, in `skr-v1.3`:

```
scp -r shaper pi@ender5.local:
```

Nothing has to be installed. The tool needs only Python 3.9 or newer, which is part of OctoPi.

## 4. Test the sensor. Nothing moves

```
cd shaper
sudo python3 measure_shaping.py --check-sensor
```

Good: about 3200 samples per second (up to 5 % off is normal), 0 or few lost, gravity about 1 g, noise
clearly below 0.1 g. The message names the wire or setting to check if something is wrong.

## 5. Measure from the command line

This is the way with a chart. For the automatic way, go to [Automatic](#automatic-screen-and-slicer).

Before: nobody prints, nozzle and bed are off and cold, the bed is empty. Then:

```
sudo python3 measure_shaping.py
```

`sudo` is needed for the key of OctoPrint, for the port, and to be served before other programs.

What happens:

1. It tests the sensor again.
2. If OctoPrint is connected, it is disconnected from the printer, because only one program can use the port.
   The tool connects it again at the end, also after an error, and tells you if that did not work. After an
   emergency stop you must switch the printer off and on and press *Connect* yourself. Without the key from the
   Pi setup, the tool asks you to press *Disconnect* and *Connect*.
3. It refuses to go on if OctoPrint or the screen prints, or if a heater is on.
4. It shows a warning. Only the word `yes` starts it.
5. For each axis: homing, then 90 seconds of shaking from 15 to 120 Hz. The head moves less than 0.5 mm.
   It hums, and gets loud at the resonance. Then the Pi calculates, maybe for one or two minutes.
6. It shows the result and asks again before it changes a setting.

**Ctrl+C stops it at any time.** During homing Marlin finishes the homing first. A second Ctrl+C is an
emergency stop (`M112`); then switch the printer off and on. If you close the terminal, that counts as Ctrl+C.
After a normal stop, home the printer. If the Pi or its cable fails, Marlin ends the shaking by itself after 90 seconds at most.

Options: `--axes X`, `--strength 1` (weaker; default 2, up to 4), `--to 180` (higher end).

## 6. Read the result

```
X: ringing at 45.07 Hz, damping 0.060   now set: off
```

- The first number goes to `F`, the damping to `D`. After `yes` the tool sends `M593 X F45.07 D0.060`, the same
  for Y, and `M500`. `M500` also saves any other setting that was changed and not saved before.
- The folder `results/<date>` holds the chart (`result.svg`, open it in a browser), the raw data and the
  printer's messages. In a good chart each axis has one clear peak, and both lines lie on each other.
- With several resonances the tool chooses the one that makes the largest waves in a print. That is not always
  the highest peak: a slow, well damped one looks flat in the chart but swings far. The tool also says how much
  of the ringing will stay.
- Typical for such printers: 25 to 80 Hz, damping 0.03 to 0.15. The heavier axis has the lower number.
- Low numbers (below about 30 Hz) make corners softer. Check the belts first.

The tool gives no value if the measurement is not clear:

| It says | Look at |
| --- | --- |
| The head moves only ... % of what the motor should do | Sensor not on the head, loose belt or pulley |
| More than one resonance | Loose sensor, loose belt, loose screws or wheels. Marlin can cancel only one per axis |
| The head rocks across the axis (a note) | Loose head plate, wheels or sensor. The values are still right for the axis itself |
| X and Y not at 90 degrees | The sensor or the head is loose |
| Something rattles | Sensor screws, cable, fan cover, belts |
| Stronger than the sensor can measure | Run again with `--strength 1`, then `0.5` |
| No clear resonance | The axis is stiff or well damped. Leave the shaper off, or try `--to 180` |
| Below 20 Hz, or below 15 Hz where the test starts | Loose belt. Marlin's memory for the shaper is planned for 20 Hz and more |
| Samples are missing | Close OctoPrint's page and the camera, run again |

## 7. Check with a print

Print a ringing test: a hollow square tower, about 60 mm wide, with letters or notches in the walls, with the
fastest outer wall you use. Print it once with `M593 F0` and once with the new values. The waves after the
corners must get clearly weaker. The settings here limit the acceleration to 500 mm/s², so the waves may be
small already. The shaper helps more if you raise that later.

If something goes wrong while saving, the tool puts the old values back and says so.

**Undo:** send `M593 F0`, then `M500`. That switches the shaper off for both axes.

The sensor and its cable stay on.

The command line tool does **not** store what the quick check needs. So do the full calibration on the touch screen as well,
and always as the last step. The quick check compares with that one.

## Automatic: screen and slicer

**Full calibration**, on the touch screen: *More > For the helper > Vibration test*. Nothing prints, the heaters are off, the bed is empty. It uses the
same sweep, the same calculation and the same limits as the command line tool. Both axes good: the values are set and
saved, and the curves are stored for later checks, also as 40 heights from 15 to 120 Hz that a screen can draw. Otherwise nothing changes and the screen says why. If it does not work, use
the command line tool: it shows more.

**Quick check**, a tick in the slicer. After heating up, the head shakes for about 17 seconds per axis, only around the known
frequency. The answer is one of these:

| Answer | Meaning | What happens |
| --- | --- | --- |
| same | Within 3 % of the calibration | The saved values stay |
| changed | Clear, and 3 to 15 % away | This and later prints use the new value. It is not saved for good |
| unclear | Anything else | Nothing changes. If the screen says so every time, do a full calibration |

A quick check never stops a print. Without a sensor or without a full calibration it is left out.

What the quick check **can** tell:

- if the frequency moved, for example by a belt that got looser. In the tests it was right within 0.3 % in 95 of 100 cases
- that something is wrong with the measurement: sensor turned or loose, cable off, belt off, something rattles, a new second
  resonance, lost samples. All of these end as "unclear". It cannot say for sure which one it is

What it **cannot** tell:

- anything outside its range of tones (about a quarter below to a third above the known frequency). A new resonance far away
  stays unseen, and so does one that makes less than about a tenth of the ringing
- values further away than 15 %. It sees them, but does not trust them
- if the print is good. It knows nothing about extrusion, layers or loose Z parts
- a small turn of the sensor (less than about 10 degrees). That does not disturb the result either
- much about axes that swing in a complicated way, for example with a lot of friction. The full calibration says so. Then the quick
  check is often unsure. The number `error` in the stored calibration tells how much, see
  [../pi/README.md](../pi/README.md#how-good-is-the-calibration)

## Another sensor

The tool checks the chip's identity and names some others.

| Board | What to do |
| --- | --- |
| ADXL343 | Works, same identity and registers |
| ADXL345 with a USB socket (with its own processor) | Does not fit: the Pi 3A+ has one USB port, and the printer needs it |
| ADXL345 with only SDA and SCL | Does not fit: that is I2C, too slow for 3200 samples per second |
| LIS2DW12, LIS3DH | Same wires. They need another version of `adxl345.py`: other registers, 1600 or 1344 samples per second, other scale. The rest of the tool can stay after small changes |
| MPU-6050 | I2C only. Exchange it |

## How it works

**Which frequency, and when.** Marlin counts the sweep in whole numbers, in steps of about 1 ms. `sweep.py`
repeats this exactly, so for each moment we know the tone and its position in the wave. It needs the clock of the board's motor timer for
that: `TIMER_RATE`, 25 MHz on the SKR V1.3. **With the program for another board every measurement is refused or wrong.** So always take the
folder `shaper` from `skr-v1.3`. Marlin homes first and
answers `ok` when the sweep begins. That is the start time, a few thousandths of a second late. The rest is
found from the data: a wrong start turns the wave more and more at higher tones. The tool corrects that and
refuses more than half a second.

**Only that tone counts.** Marlin's movement is not a clean sine: it also contains twice, three times and more
the frequency. A normal spectrum would show false peaks. The tool compares the sensor only with the tone
driven at that moment. Gravity, overtones and noise drop out.

**Result.** The head compared with the motor gives a curve, with strength and phase. The curve of one to four
springs with weights is laid over it. A slow spring with little damping swings on for seconds, longer than this simple curve
expects. So before the tool believes in a second spring, it calculates the first one step by step (`track.py`). That gives frequency, damping and share of each, also for a spring that hides
in the slope of another one or lies below the start of the sweep. The direction of the axis comes from the slow
start of the sweep, where the head follows the motor. So rocking in another direction does not count.

Marlin uses a ZV shaper: a second push after half a swing, `1 / (2 F)`. So `F` must be the frequency of the real, damped swing, and that is what you get. The
present `M593` values do not disturb the test, because Marlin's test moves the motors directly.

**The quick check** has no slow start in which the head follows the motor. So it takes the sensor's direction, the strength and
the weaker springs from the full calibration, and looks for one spring only. It calculates how that spring swings during
this very sweep, step by step from standstill, with the real motor steps of Marlin. It changes frequency, damping, strength
and start time until strength *and* phase fit. The start time may be wrong by up to 0.3 seconds. Marlin also keeps a part of a step
from the test before, and that changes the pattern of the steps. If the fit is not good, it tries eight such parts. Then it compares
everything it knows with the calibration: gravity (turned?), direction, strength, how much of the shaking belongs to the tone,
and above all what is left between curve and data. If more than 5 % is left, the answer is "unclear".

**Lost samples.** The chip stores only 32 samples, 10 ms. The tool reads it every 3 ms or so. If the
Pi is late, the chip says so ("overrun"). Each sample gets its time from the Pi's clock, so a gap stays a gap
and moves nothing. The tool refuses if data is missing at the resonance or if more than 5 % is lost.
A Pi 3A+ should keep up: the wires are busy for less than a quarter of the time. This was not measured. Step 4
shows it.

## Files

| File | Content |
| --- | --- |
| `measure_shaping.py` | The program: order of steps, questions, stopping |
| `adxl345.py` | The sensor |
| `printer.py` | Marlin and OctoPrint |
| `sweep.py` | Marlin's sweep |
| `analysis.py` | From data to values |
| `track.py` | How a spring really swings during one sweep, step by step. For the other two |
| `listener.py` | For OctoPrint's plugin: records and calculates one axis, says the result as JSON. Never talks to the printer |
| `quick.py` | The quick check, and what the full calibration stores for it |
| `chart.py` | The picture |
| `tests/` | `cd tests`, then `python3 -m unittest`. About 8 minutes on a PC, much longer on the Pi. `quick_statistics.py`: the quick check with many random printers. `pretend.py`: a pretend sensor for `listener.py` |

Calculate an old measurement again, also on a PC: `python3 measure_shaping.py --replay results/<date>/X.csv.gz`

Run `python3 -m unittest test_linux` once on the Pi. It tests the parts that a Windows PC skips.

## What is not confirmed

Tested on a PC with invented springs: frequency within 0.5 % and damping within 10 % (15 % below 0.03). With
very light damping above 80 Hz the damping comes out a little high. In 150 random cases with two springs, no
accepted result left more than 30 % of the ringing.

The quick check was tried with 113 invented printers (25 to 80 Hz, damping 0.02 to 0.15, half of them with a second
spring, fans on, start time up to 0.1 seconds wrong, a leftover part of a step in Marlin):

| Case | Checks | Answer |
| --- | --- | --- |
| Moved less than 2.5 % | 173 | 0 times "changed", 7 times "unclear" |
| Moved 3.5 to 14.5 % | 307 | 1 time "same", 19 times "unclear" |
| Sensor turned or rattling, resonance far away, hardly any shaking | 565 | "unclear", except 3 times with the right value |
| A new second resonance close by | 226 | 203 times "unclear". The other 23 values were at most 5.3 % wrong |

Repeat it with `python3 quick_statistics.py --printers 120`.

Not tested, because only the real thing can show it:

- the real sensor on the real pins, and if the Pi keeps up while OctoPrint runs
- the real USB port, and `M495` and `M496` on the real board. The clock was checked with the program code of the built firmware, on a PC
- if `--strength 2` is right for this head: friction can hide weak shaking, and strong shaking can overload
  the sensor
- how many peaks this printer really has. The limits for "unclear" are our choice and may be too strict. If a
  clean chart is refused, use the raw data to find out why
- if the prints get better. Only step 7 shows that
- how often the quick check is "unclear" on this printer. Real belts and wheels are less tidy than invented springs
- how long the Pi calculates. From the PC's time: 5 to 15 seconds for a quick check, half a minute to three minutes for a full one
- if the sensor stands the heat and the cable the bending over months
