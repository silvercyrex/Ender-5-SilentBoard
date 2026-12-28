# Wiring the SKR V1.3 in the Ender 5

> **Not tried on a real printer yet.** Plugs, pins and jumpers come from the maker's drawings, the pins of the old board from a drawing
> that is not official. Measure where this guide says so, and stop if something is different.

For the person who builds the printer. Read it to the end before you start.

The order of everything:

1. Steps 1 to 7 of [../pi/README.md](../pi/README.md), with the Pi on a table and its own power supply
2. The chapter "Before you take the old board out" of [FIRST-START.md](FIRST-START.md): a number to write down, and the two cards with the
   firmware
3. Sections 1 to 6 here
4. Steps 1 to 7 of FIRST-START.md
5. Sections 7 and 8 here, with steps 8 to 11 of the Pi guide. The first full vibration calibration is part of step 11
6. Steps 8 and 9 of FIRST-START.md, then steps 12 and 13 of the Pi guide

First read the print on the board: it must say **BIGTREETECH SKR V1.3**, and the big chip **LPC1768**. The SKR V1.4 and the SKR Mini are
different boards and need other firmware.

You need four **BTT TMC2209 V1.2** motor drivers with heat sinks, and a small 24 V fan that blows on them.

## 1. Safety first

1. Switch the printer off, **pull the mains plug**, and wait 5 minutes. Unplug USB and the Pi too.
2. Never touch the power supply's **L, N and earth** screws. Put its cover back before you plug it in.
3. Take photos of the old board and **label every plug** before you pull it.
4. Never plug a driver, a motor or the BLTouch in or out while the printer has power.
5. You need a multimeter. If something does not match this guide, stop.

"Left", "right" and "top" below: hold the board with the **motor sockets at the top** and the USB socket and SD card at the bottom.

```
 +-----------------------------------------------------------------------+
 | +24V-    [ X ]     [ Y ]     [ Z ]     [ E0 ]    ( E1 )               |
 | (hotend                                                               |
 |  fan)    driver X  driver Y  driver Z  driver E0  (empty)             |
 |                                                                       |
 | FAN  -        XUART YUART         ZUART E0UART  (E1UART)     ( EXP2 ) |
 |      +             SERVOS                XST YST ZST E0S E1S          |
 | HE1  -                                                                |
 |      +        INT +5V USB                     X-   (X+)               |
 | HE0  -                                                       ( EXP1 ) |
 |      +                                        Y-   (Y+)               |
 | H-BED -                                                               |
 |       +                                      (Z-)   Z+                |
 | POWER +                                                               |
 |       -  fuses   [USB]  [SD card]   TFT      (TH1)  TH0  TB   RESET   |
 +-----------------------------------------------------------------------+
   ( ) stays empty. AUX-1, the box with 8 pins below TFT, stays empty too
```

## 2. Jumpers and drivers, before anything is connected

| Jumper | Setting |
| --- | --- |
| The block of 3 x 4 pins under each driver | **Remove all** |
| XUART, YUART, ZUART, E0UART | **One jumper on each.** Without it the firmware cannot reach the driver, and the printer stops with a red page |
| XST, YST, ZST, E0S, E1S | **Remove all.** Left in, a switch may not work and the head hits the frame |
| INT / +5V / USB (3 pins) | **On INT and +5V.** On USB, the Pi would power the board when the printer is off |
| BOOT | Stays empty |

The drivers go into **X, Y, Z and E0**. E1 stays empty.

- The corner marked **EN** on the driver goes to the corner marked **EN** on the board: bottom left in each place. Check it twice: a driver
  the wrong way round is destroyed at once, and the board can be too.
- The driver must sit fully down in its socket. If its extra pins (DIAG) keep it up, stop.
- Stick a heat sink on each one. It must not touch the pins.

## 3. Power and heaters

Measure plus and minus. Do not trust wire colors.

| From | To | Watch out |
| --- | --- | --- |
| 24 V supply | POWER: upper screw +, lower screw - | The order is **opposite** to H-BED right above it. The board has no protection against a swap. Measure first |
| Hotend heater | HE0 | Either way round. Not HE1 |
| Nozzle sensor | TH0 | Either way round. Not TH1, beside it |
| Bed sensor | TB | Either way round |
| Bed heater | H-BED, or a MOSFET module | See below |

Use ferrules on the thick wires, pull on every one, and tighten them again after the first heat-up.

### The bed

The maker allows up to 144 W on the board. Measure the bed's resistance when it is cold and disconnected:
**watts = 576 / ohms**.

- **4 ohms or more:** connect it to H-BED.
- **Less than 4 ohms** is more than 144 W: use an external MOSFET module with its own fuse.

```
supply +  ->  fuse  ->  module power in +      module bed out  ->  bed
supply -  ------------> module power in -
H-BED lower screw (+) and upper screw (-)  ---> module control input
```

Put the fuse close to the supply. Take the next size above the bed's current (24 / ohms), and never more than
the wire allows. Use wire that is at least as thick as the bed's own.

## 4. Fans (all 24 V)

| Fan | To | Watch out |
| --- | --- | --- |
| Hotend fan | **+12/24V-**, the 2-pin socket at the top left | Plus on the left. **It runs as long as the printer is on.** This board has no output left that could switch it. It had screws before, so it needs a new 2-pin plug |
| Part cooling fan | FAN | Upper pin -, lower pin + |
| Case fan, blowing **on the four drivers** | **HE1** | Upper screw -, lower screw +. It runs while the motors are on. *Settings* on the screen changes its speed |

A swapped fan does not turn. The hotend fan on the wrong place overheats the hotend. FIRST-START.md tests both.

## 5. Motors and switches

| From | To | Watch out |
| --- | --- | --- |
| X, Y, Z, extruder motors | X, Y, Z, E0 | The two left pins must be one coil and the two right pins the other: the meter shows a few ohms in each pair and nothing between them. If not, the wires in the plug must change places |
| X switch | **X-** | Only on **G** and **S**, the two lower pins. On V and G it shorts the 5 V |
| Y switch | **Y-** | Only on **G** and **S** |
| Old Z switch | Not used | |

The printer homes to the right and the back. The switches still go into X- and Y-: the firmware knows.

### BLTouch

On the SKR it needs two plugs, and the order is different. **You must move the wires.** The old 5-pin plug does not fit anywhere.

| Creality 4.2.7 socket | Wire | SKR V1.3 |
| --- | --- | --- |
| Pin 1 | Probe signal | **Z+**, pin S |
| Pin 2 | Probe ground | **Z+**, pin G |
| Pin 3 | Servo signal | **SERVOS**, P2.0 |
| Pin 4 | +5 V | **SERVOS**, 5V |
| Pin 5 | Ground | **SERVOS**, GND, the **middle** pin |

The board does not print the order at SERVOS. So check it:

1. Leave the BLTouch unplugged, switch on, and measure SERVOS: the middle pin is GND. The pin with 5 V against it is **5V**, the last
   one is the servo signal.
2. Switch off. Follow each wire to the BLTouch. Its red wire must meet the 5V pin, and nothing may be on pin V of Z+.

## 6. Touch screen

One cable, from the board's 5 pins **TFT** to the screen's **RS232** connector. Remove the ribbon cable; EXP1, EXP2 and AUX-1
stay empty.

| Board TFT, from left to right | Screen RS232 |
| --- | --- |
| Pin 5 5V | +5V |
| Pin 4 GND | GND |
| Pin 3 TX (T0) | RX2 |
| Pin 2 RX (R0) | TX2 |
| Pin 1 RESET | Leave it out, so the screen's reset button cannot restart the printer |

The screen's plug, **seen from the back of the screen with the USB and SD side on the left**, from left to right:

| RS232 (right side, below SWD) | RESET | RX2 | TX2 | GND | +5V |
| --- | --- | --- | --- | --- | --- |

**Not into SWD, FIL-DET, UART4 or PS-ON, they look the same.** SWD sits directly above RS232. There the plug puts 5 V on the reset pin
of the processor.

**Connect only the board's end now.** The plug at the screen stays loose until its 5 V are measured, in step 2 of
[FIRST-START.md](FIRST-START.md#2-load-the-firmware).

The names are printed on the **back** of the board. The TFT pins have no key: check the 5V and GND ends twice. RX and TX must cross, and
nobody has checked yet if the cable that comes with the screen does that. If the screen says "The printer does not answer", switch off
and swap only those two wires.

## 7. Raspberry Pi 3A+

**Only after steps 1 to 7 of [FIRST-START.md](FIRST-START.md).** The Pi can start a print, so motor directions, switches
and BLTouch must be checked before. Connect the three thin wires only in step 9 of the Pi guide.

- **USB cable** from the Pi's large USB port to the board's square USB socket (type B).
- **Three thin wires** to the screen's **UART3** connector, with a 1 kOhm resistor in both signal wires:

| Pi | Screen UART3 |
| --- | --- |
| Pin 8 (TX) | RX3 |
| Pin 10 (RX) | TX3 |
| Pin 6 (GND) | GND |

  Seen from the back of the screen with the USB and SD side on the left, UART3 is the first plug at the bottom left. From left to
  right: **TX3, RX3, GND**. FIL-DET next to it, UART4 and PS-ON look the same: FIL-DET and PS-ON have 3.3 V on the first pin.

- Measure the screen's TX3 pin against GND before you connect it: about 3.3 V, never 5 V.
- **Power:** a fixed 24 V to 5 V converter, at least 3 A, on the printer's supply, with a fuse, into the Pi's
  micro-USB power socket. Then the Pi starts and stops with the printer. Measure 5.0 to 5.2 V **before** you
  connect the Pi. Never power the Pi from the printer board or the screen.

## 8. Vibration sensor

An ADXL345 board on the print head, with six wires to the **Pi**, not to the printer board. It measures how the head swings, so that
corners print cleaner. **It stays on for good**, because the check before a print needs it. Without it the printer works too, only
without this check.

Do this in step 9 of the Pi guide, together with the three thin wires, with **everything switched off**. Follow steps 1
and 2 of [../shaper/README.md](../shaper/README.md). The most important points:

- Screwed tightly to the metal head plate, away from the heater, and at least 5 mm **higher than the nozzle**.
- Stranded, flexible wires, tied to the head right next to the sensor and again at the frame.
- Only 3.3 V. Pins 6, 8 and 10 of the Pi belong to the screen.

| Sensor | Pi pin |
| --- | --- |
| VCC (3V3) | 17 |
| SDA (SDI) | 19 |
| SDO | 21 |
| SCL (SCLK) | 23 |
| CS | 24 |
| GND | 25 |

- Move the head by hand to all corners, with the bed at the top and at the bottom. Nothing may pull or touch.

The first **Everything home** (page Move) after that: stay at the power switch and watch that only the BLTouch pin touches the bed.

After section 6, go to [FIRST-START.md](FIRST-START.md). For sections 7 and 8, go on with step 8 of
[../pi/README.md](../pi/README.md).
