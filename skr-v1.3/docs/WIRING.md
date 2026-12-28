# Wiring the SKR V1.3 in the Ender 5

**Draft: not tried on a real printer yet.**

For the person who builds the printer. Take photos of the old board and label every wire before you start.

## 1. Safety first

1. Switch the printer off, **pull the mains plug**, and wait 5 minutes. Unplug USB and the Pi too.
2. Never touch the power supply's **L, N and earth** screws. Put its cover back before you plug it in.
3. Never plug a driver, motor or the BLTouch in or out while the printer has power.
4. You need a multimeter. If a step does not match what you see, stop.

## 2. Jumpers, before anything is connected

| Jumper | Setting |
| --- | --- |
| The 3 x 4 pin block under each driver | **Remove all** |
| XUART, YUART, ZUART, E0UART | **One jumper on each** |
| XST, YST, ZST, E0S, E1S | **Remove all.** Left in, an endstop may not trigger |
| 5V select | **INT / +5V**, not USB |

## 3. Drivers (4 x TMC2209 V1.2)

- Fit them in X, Y, Z and E0. E1 stays empty.
- The corner marked **EN** on the driver goes to the corner marked **EN** on the board. Check it twice: a driver
  the wrong way round is destroyed at once, and the board can be too.
- The driver must sit fully down in its socket. If its extra DIAG pins keep it up, stop.
- Stick a heat sink on each one. It must not touch the pins.

## 4. Power, heaters, fans

Measure plus and minus with the meter. Do not trust wire colors.

| From | To on the SKR | Watch out |
| --- | --- | --- |
| 24 V supply | POWER + and - | The order is **opposite** to the bed terminal next to it. The board has no protection against a swap |
| Hotend heater | HE0 | Either way round |
| Hotend sensor | TH0 | Not TH1. Either way round |
| Bed sensor | TB | Either way round |
| Part cooling fan | FAN | Plus to + |
| Hotend fan | 12/24V fan header (always on) | Plus to +. It needs a 2-pin plug |
| New fan that blows on the drivers (24 V) | HE1 | Plus to +. It runs while the motors are on |
| Bed heater | See below | |

### The bed

The maker allows up to 144 W on the board. Measure the bed's resistance when it is cold and disconnected:
**watts = 576 / ohms**. Under 4 ohms is more than 144 W and needs an external MOSFET module.

```
supply +  ->  fuse  ->  module power in +      module bed out  ->  bed
supply -  ------------> module power in -
SKR H-BED + and -  ---> module control input (check + and -)
```

- Put the fuse close to the supply. Take the next size above the measured current (24 / ohms), and never more
  than the wire allows.
- Use wire that is at least as thick as the bed's own, with ferrules. Pull on every screw connection.

## 5. Motors and switches

| From | To on the SKR | Watch out |
| --- | --- | --- |
| X, Y, Z, extruder motors | X, Y, Z, E0 | Pins 1-2 and pins 3-4 must each be one coil: the meter shows a few ohms |
| X switch | Socket **X-** | Only on **G** and **S**. On V and G it shorts the 5 V |
| Y switch | Socket **Y-** | Only on **G** and **S** |
| Old Z switch | Not used | |

The printer homes to the right and the back. The switches still go in X- and Y-: the firmware knows.

### BLTouch

The order on the SKR is different from the Creality board. **You must move the pins in the plug.**

| Creality 4.2.7 socket | Wire | SKR V1.3 |
| --- | --- | --- |
| Pin 1 | Probe signal | **Z+**, pin S |
| Pin 2 | Probe ground | **Z+**, pin G |
| Pin 3 | Servo signal | **SERVOS**, P2.0 |
| Pin 4 | +5 V | **SERVOS**, 5V |
| Pin 5 | Ground | **SERVOS**, GND (the middle pin) |

The table comes from a drawing that is not official. Follow each wire to the BLTouch, and measure 5 V and
ground on the empty SERVOS header before you plug the probe in.

## 6. Touch screen

One cable, from the SKR's **TFT** connector to the screen's **RS232** connector. Remove the ribbon cable.

| SKR TFT | Screen RS232 |
| --- | --- |
| RESET | RESET |
| RX | TX |
| TX | RX |
| GND | GND |
| +5V | +5V |

RX and TX must cross. If the screen says "No printer attached", check this first.

## 7. Raspberry Pi 3A+

- **USB cable** from the Pi's large USB port to the SKR's USB socket.
- **Three thin wires** to the screen's **UART3** connector, with a 1 kOhm resistor in both signal wires.
  Do the software setup in `../pi/README.md` first.

| Pi | Screen UART3 |
| --- | --- |
| Pin 8 (TX) | RX3 |
| Pin 10 (RX) | TX3 |
| Pin 6 (GND) | GND |

- **Power:** a fixed 24 V to 5 V converter, at least 3 A, on the printer's supply, with a fuse. Then the Pi
  starts and stops with the printer. Measure 5.0 to 5.2 V **before** you connect the Pi. It goes into the
  Pi's micro-USB socket. Never power the Pi from the SKR or the screen.
- Measure the screen's TX3 pin against GND before you connect it: it must be about 3.3 V, never 5 V.

Next: [FIRST-START.md](FIRST-START.md).
