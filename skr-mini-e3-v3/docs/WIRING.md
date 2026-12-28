# Wiring the SKR Mini E3 V3.0 in the Ender 5

> **Not tried on a real printer yet.** Plugs, pins and jumpers come from the makers' drawings. Measure where this guide says so, and
> stop if something is different.

For the person who builds the printer. Read it to the end before you start.

The order of everything:

1. Steps 1 to 7 of [../pi/README.md](../pi/README.md), with the Pi on a table and its own power supply
2. The chapter "Before you take the old board out" of [FIRST-START.md](FIRST-START.md): a number to write down, and the two cards with the
   firmware
3. Sections 1 to 6 here
4. Steps 1 to 7 of FIRST-START.md
5. Sections 7 and 8 here, with steps 8 to 11 of the Pi guide. The first full vibration calibration is part of step 11
6. Steps 8 and 9 of FIRST-START.md, then steps 12 and 13 of the Pi guide

First read the print on the board: it must say **V3.0** (chip STM32G0B1 or STM32G0B0). A **V3.0.1** is a
different board and needs other firmware.

## 1. Safety first

1. Switch the printer off, **pull the mains plug**, and wait 5 minutes. Unplug USB and the Pi too.
2. Never touch the power supply's **L, N and earth** screws. Put its cover back before you plug it in.
3. Take photos of the old board and **label every plug**. The new board has many equal 2-pin sockets in a
   row, and a sensor or switch in a fan socket gets 24 V.
4. Never plug a motor or the BLTouch in or out while the printer has power.
5. You need a multimeter. If something does not match this guide, stop.

"Left" and "right" below: hold the board with the **motor sockets at the top** and USB and SD card on the right.

## 2. Jumpers, before anything is connected

| Jumper | Setting |
| --- | --- |
| X-DIAG, Y-DIAG, Z-DIAG, E0-DIAG | **Remove all.** Left in, a switch may not work and the head hits the frame |
| USB_5V (also printed SW_USB) | **Remove.** Otherwise the Pi powers the board when the printer is off |
| Neo-PWR1 (3 pins) | **Fit on center + right.** Without it the screen and the BLTouch have no power |
| VIN and VOUT (2 x 2 pins each) | **Keep empty, always.** VIN is 24 V |

## 3. Power and heaters

Measure plus and minus. Do not trust wire colors.

| From | To | Watch out |
| --- | --- | --- |
| 24 V supply | POWER: upper screw +, lower screw - | No protection against a swap. Measure first |
| Hotend heater | E0 screws | Either way round |
| Nozzle sensor | TH0 | Either way round |
| Bed sensor | THB | Either way round |
| Bed heater | HB screws, or a MOSFET module | See below |

Use ferrules on the thick wires, pull on every one, and tighten them again after the first heat-up.

### The bed

The maker gives no limit for the bed output, so this guide stays on the careful side. Measure the bed's
resistance when it is cold and disconnected.

- **2.4 ohms or more** (about 240 W or less): connect it to HB.
- **Less than 2.4 ohms:** use an external MOSFET module with its own fuse.

```
supply +  ->  fuse  ->  module power in +      module bed out  ->  bed
supply -  ------------> module power in -
HB right (+) and left (-)  ---> module control input
```

Put the fuse close to the supply. Take the next size above the bed's current (24 / ohms), and never more than
the wire allows.

## 4. Fans (all 24 V, plus on the left with the key slots up)

| Fan | To | Watch out |
| --- | --- | --- |
| Hotend fan | **FAN1** | It had screws before, so it needs a new 2-pin plug. It now starts at 50 C |
| Part cooling fan | FAN0 | The old plug should fit |
| Case fan | FAN2 | The old plug should fit. It must blow on the motor drivers' heat sink |

The hotend fan on the wrong socket overheats the hotend. FIRST-START.md tests it.

## 5. Motors and switches

| From | To | Watch out |
| --- | --- | --- |
| X, Y, extruder motors | XM, YM, EM | The plugs go in turned by half a turn compared with the old board |
| Z motor | ZAM or ZBM | Both are the same |
| X switch, Y switch | X-STOP, Y-STOP | Either way round |
| Old Z switch | Not used | |

### BLTouch

The 5-pin plug should move to **Z-PROBE** unchanged. This was compared on drawings only, so check it:

1. Leave the BLTouch unplugged, switch on, and measure the empty Z-PROBE socket. Key slots down, from left to
   right: signal, GND, servo, **5V**, GND.
2. Switch off. The red wire of the BLTouch must meet the 5V pin. If it does not, stop.

## 6. Touch screen

One cable, from the board's **TFT** pins to the screen's **RS232** connector. Remove the ribbon cable; EXP1
stays empty.

| Board TFT | Screen RS232 |
| --- | --- |
| Pin 1 RESET | Leave it out, so the screen's reset button cannot restart the printer |
| Pin 2 RX2 | TX2 |
| Pin 3 TX2 | RX2 |
| Pin 4 GND | GND |
| Pin 5 5V | +5V |

The screen's plug, **seen from the back of the screen with the USB and SD side on the left**, from left to right:

| RS232 (right side, below SWD) | RESET | RX2 | TX2 | GND | +5V |
| --- | --- | --- | --- | --- | --- |

**Not into SWD, FIL-DET, UART4 or PS-ON, they look the same.** SWD sits directly above RS232. There the plug puts 5 V on the reset pin
of the processor.

**Connect only the board's end now.** The plug at the screen stays loose until its 5 V are measured, in step 2 of
[FIRST-START.md](FIRST-START.md#2-load-the-firmware).

The TFT pins have no key: check the 5V and GND ends twice. Sources disagree about RX and TX in the cable that
comes with the screen. If the screen says "The printer does not answer", switch off and swap only those two wires.

## 7. Raspberry Pi 3A+

**Only after steps 1 to 7 of [FIRST-START.md](FIRST-START.md).** The Pi can start a print, so motor directions, switches
and BLTouch must be checked before. Connect the three thin wires only in step 9 of the Pi guide.

- **USB cable** from the Pi's large USB port to the board's Micro-USB socket.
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

An ADXL345 board on the print head, with six wires to the Pi. It measures how the head swings, so that corners print
cleaner. **It stays on for good**, because the check before a print needs it. Without it the printer works too, only
without this check.

Do this in step 9 of the Pi guide, together with the three thin wires, with **everything switched off**. Follow steps 1
and 2 of [../shaper/README.md](../shaper/README.md). The most important points:

- Screwed tightly to the metal head plate, away from the heater, and at least 5 mm **higher than the nozzle**.
- Stranded, flexible wires, tied to the head right next to the sensor and again at the frame.
- Only 3.3 V. The six wires go to pins 17, 19, 21, 23, 24 and 25 of the Pi. Pins 6, 8 and 10 belong to the screen.
- Move the head by hand to all corners, with the bed at the top and at the bottom. Nothing may pull or touch.

The first **Everything home** (page Move) after that: stay at the power switch and watch that only the BLTouch pin touches the bed.

After section 6, go to [FIRST-START.md](FIRST-START.md). For sections 7 and 8, go on with step 8 of
[../pi/README.md](../pi/README.md).
