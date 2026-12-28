# Raspberry Pi 3A+ for the Ender 5 (SKR Mini E3 V3.0)

This guide is for the person who sets the printer up. It goes from a blank SD card to the first print
and takes one evening. The daily user needs none of it.

What the Pi does:

- **OctoPrint** receives files from OrcaSlicer and prints them over USB.
- **printer-wifi**, our small service, answers the touch screen over three wires. It joins Wi-Fi
  networks, keeps OctoPrint quiet while the screen prints from a USB stick, and shuts the Pi down.
- **Vibration check**, our OctoPrint plugin, measures with a sensor on the print head how much the head swings. A
  short check before a print, or a full calibration from the touch screen. See [Vibration check](#vibration-check).

> **Not tested on a real Pi yet.** The logic was tested on a PC with stand-ins. Do every test in
> step 11 before you hand the printer over. See [What is not confirmed](#what-is-not-confirmed).

## You need

- Raspberry Pi 3 Model A+. It has 512 MB of memory, so install only the OctoPrint plugins named below.
- A USB **data** cable from the Pi's USB port (type A) to the printer board (Micro-B). A charging cable
  does not work. The Pi has only this one USB port, and the printer needs it.
- Two good microSD cards of the same size, 16 GB or larger. The second one is the spare.
- A Wi-Fi network for the setup, 2.4 or 5 GHz. The Pi 3A+ has no network socket.
- The printer with its new firmware. For power and cables, see the wiring guide.

**Do not connect the three wires to the screen before step 9.** Until then Linux writes start-up text
to those pins.

## Setup

### 1. Write the card

Use Raspberry Pi Imager. Choose *Other specific-purpose OS > 3D printing > OctoPi > stable* (1.1.0 or
newer). In the settings enter:

- Host name: `ender5`
- Time zone and country
- A user name and a new password. This guide uses the name `pi`.
- **Your own** Wi-Fi. It is removed again in step 12.
- Remote access (SSH): on

### 2. Start the Pi

Put the card in and switch on. The first start takes several minutes. Then, on your PC:

```
ssh pi@ender5.local
```

If the name is not found, look up the Pi's address in your router.

### 3. Copy the folders to the Pi

On your PC, in the folder `skr-mini-e3-v3`:

```
ssh pi@ender5.local rm -rf printer-pi
scp -r pi pi@ender5.local:printer-pi
scp -r shaper pi@ender5.local:printer-pi
```

The first line removes an older copy. Without it, `scp` puts the new folder *into* the old one, and the old program would be
installed again.

`shaper` belongs to the vibration check. Without the sensor on the print head you can leave it out. Then add
`--no-vibration` to both commands in step 8.

### 4. First OctoPrint setup

Open `http://ender5.local` and follow the wizard. Create an administrator account. Skip the questions
about the printer's size, the installer sets them later.

### 5. Update OctoPrint

*Settings > Software Update*. This setup was checked against the source of OctoPrint 2.0.3.

### 6. Install the screen plugin

*Settings > Plugin Manager > Get More*. Search for **BTT TFT TouchScreen Support** and install it. It
shows OctoPrint's progress on the screen and makes the screen's Pause and Stop buttons work.

### 7. Create the API key

Click your name at the top right, then *User Settings > Application Keys*. Generate a key with the name
`printer-wifi` and copy it. Use the administrator account, because the installer also writes settings.

The installer asks for the key and stores it in `/etc/printer-wifi/octoprint.key`. Only root can read
that file. You can delete the key in OctoPrint at any time.

### 8. Run the installer

**Go on only when steps 1 to 7 of [../docs/FIRST-START.md](../docs/FIRST-START.md) are done.** They load the new
firmware and check the motor directions, the switches and the BLTouch. Without them a print can damage the printer.

Do section 7 of [../docs/WIRING.md](../docs/WIRING.md), but not the three thin wires yet. Switch the printer on. Then,
on the Pi:

```
cd printer-pi
sudo bash install.sh --dry-run
sudo bash install.sh
```

The first command only shows the changes. The second one asks for the Wi-Fi country, the name (keep
`ender5`) and the key, shows the changes, and starts only after you type `y`. You can run it again at
any time. It then changes only what is not right yet.

It changes this:

| What | Why |
| --- | --- |
| Packages `python3-serial`, `python3-jeepney`, `avahi-daemon` | Serial port, NetworkManager, the name `ender5.local` |
| Wi-Fi country | Wi-Fi may stay off without it, and some 5 GHz networks are not found |
| `config.txt`, `cmdline.txt` | The serial port goes to the screen. Bluetooth and the Linux console are off |
| `wifi.nmconnection` on the boot partition | OctoPi would bring that network back at every start |
| System and OctoPrint logs | Kept in RAM, less wear on the card |
| `/opt/printer-wifi`, `/etc/printer-wifi` | Our service and the key |
| SPI on, OctoPrint's user in the group `spi` | The vibration sensor |
| `/opt/printer-shaper`, `~/.octoprint/plugins/vibration_check` | The vibration check |
| `octoprint.service.d/90-vibration-check.conf` | Lets the recording be served before other programs. Late reading loses samples |
| OctoPrint | Start, pause, resume, stop and end scripts, a longer wait at pause, printer size, USB port, plugin port 1 |

The installer looks for the printer under `/dev/serial/by-id`. That name starts with
`usb-STMicroelectronics_MARLIN_STM32G0B1RE` and stays the same, while `/dev/ttyACM0` can change its number.
It belongs to one board: after a board swap, run the installer again. If it finds no port or more than one,
it says so. You can then name the port yourself:

```
sudo python3 /opt/printer-wifi/octoprint/load_settings.py --port /dev/ttyACM0
```

The old `config.txt`, `cmdline.txt` and `fstab` stay next to the new ones, with the ending
`.before-printer-wifi`.

### 9. Restart, then connect the screen

```
sudo reboot
```

After the restart, shut the Pi down with `sudo poweroff`, switch everything off and connect the three
wires to the screen. Mount and connect the vibration sensor now too: section 8 of
[../docs/WIRING.md](../docs/WIRING.md). Switch on again and run the installer once more. It ends with a self-test. No
line may say `BAD`.

Then test the sensor. Nothing moves:

```
sudo python3 /opt/printer-shaper/measure_shaping.py --check-sensor
```

What it should say is in step 4 of [../shaper/README.md](../shaper/README.md).

### 10. Set up OrcaSlicer

Do this on every computer that will be used:

- Steps 1 and 2 of [../orcaslicer/README.md](../orcaslicer/README.md): the box *Quick vibration check*, and the settings
  from `Ender 5 Touch - OrcaSlicer presets.zip`. As printer choose **Ender 5 Touch 0.4 nozzle**. "Ender 5 BLTouch" is for the
  old board and never does a vibration check.
- Then open the connection settings of this printer:
- Connection type *Octo/Klipper*
- Address `http://ender5.local`. Use the name, not the number: the number changes with the network.
- API key: create a second key in OctoPrint with the name `orcaslicer`.

### 11. Test

Stay at the printer. Use a small test part, and for test 3 a flat part of at least 150 x 150 mm.

1. **Upload and print** from OrcaSlicer. The screen must switch to the printing page and the
   printer must warm up. When the print has ended, wait 3 minutes: the head must move freely by hand.
2. **Pause** on the screen. The nozzle pulls back 2 mm of filament, the bed moves 20 mm **down**, the
   head goes to X26 Y220. **Resume**: it heats, pushes out filament and goes back to the same spot.
3. **Pause in long lines.** Pause while it fills the first layer of the flat part. The printer first
   finishes the moves it has planned. That can take a minute. Then it must park as in test 2. Wait **more
   than 10 minutes**: Marlin switches the nozzle off. Resume must heat it up again before it goes back.
4. **Stop** on the screen. Heaters off, bed down, head parked. The bed must not sink afterwards.
5. **Pause and stop during the warm-up.** The head must never push against the frame.
   - Switch the printer off and on, start a print, stop it while the bed heats. The head stays.
   - Press *Home*, wait more than 2 minutes and push the head to the front left by hand. Start a print
     and stop it while the bed heats. The head must stay where it is. If it moves, the firmware is the
     wrong one, see [Start, pause and resume](#start-pause-and-resume).
   - Start a print and press *Pause* in the first seconds. After that, nothing may start to heat or move
     until you press *Resume*. Then the print must go on.
   - Pause in long lines as in test 3, and press *Stop* before the head has parked. Both heaters must go
     off. After 3 minutes the head must move freely by hand.
6. **Stop during the warm-up of a resume.** Pause, wait more than 10 minutes, resume, and press *Stop*
   while it heats. Do this once on the screen and once on OctoPrint's page. In the end both heaters must
   be off and the head parked. See [Stop during a resume](#stop-during-a-resume) for what happens before.
7. **Print from a USB stick** in the screen, then press *Upload and print* in OrcaSlicer. OctoPrint shows
   *Offline*. The file is stored but does not start. After the USB print, OctoPrint connects again by
   itself, at the latest after about 90 seconds.
8. Repeat test 7 and restart OctoPrint in the middle (*Restart OctoPrint* in the menu). The USB print must
   go on without a change.
9. **Wi-Fi**: enter a wrong password on purpose. The screen must say so, and the Pi must return to the
   old network. Then join the right network.
10. **Turn off.** During an OctoPrint print the screen must offer no *Turn off*. Then, without a print and with a hot
    nozzle, press *Turn off* twice, and start a print in OctoPrint while the screen says *Cooling*. The screen must
    change to the printing page, and the Pi must stay on. After that print, *Turn off* must shut down the Pi.
11. Switch the printer off and on. The Pi must be back on the network by itself.
12. Search the logs for the password you typed. Put a space before the command, so that it is not saved:
    ` sudo journalctl -b | grep -c 'the password'` must print `0`.

With the sensor on the print head, also test the [vibration check](#vibration-check):

13. **Full calibration** from the screen's menu (*Menu > Settings > Machine > Vibration*), with a cold printer. Watch the first homing with a hand near the power
    switch. At the end the screen must show two frequencies. `M593` in OctoPrint's terminal must show the same ones.
    Then look how well the measurement fits, see [How good is the calibration?](#how-good-is-the-calibration)
14. Start it again and press **Stop** while it shakes. The shaking must end within a second or two. Then, before any homing,
    move X and Y by 10 mm on the screen's *Move* page, with a hand near the power switch. The head must go the way that the
    buttons say.
15. Start it again, and send a print from OrcaSlicer while it shakes. The shaking must end, then the print must start
    from its beginning.
16. **Quick check**: print with the box ticked in OrcaSlicer. After the warm-up the head shakes twice, then the print
    goes on with homing. Print again and press **Pause** while it shakes, then *Resume*. Print again and press **Stop**.
17. Unplug the sensor (Pi switched off) and print with the box ticked. The print must start without the check.

### 12. Make the spare card, before any home Wi-Fi is saved

1. Finish all other work first, also step 8 of [../docs/FIRST-START.md](../docs/FIRST-START.md) and the full vibration
   calibration. The spare card then has its result too. After this step the Pi is offline.
2. On the screen: *Menu > Wi-Fi > Forget*.
3. On the screen: *Menu > Turn off*. Then switch off and take the card out.
4. On your PC, copy the whole card to an image file and write that image to the second card.
5. Start the printer once with the spare card, to see that it works.
6. Label it *Spare card for the printer* and keep it with the printer.

A card stores Wi-Fi passwords as readable text. That is why the spare is made now. Deleted data can
sometimes be recovered from a card, so use a guest network or a phone hotspot for the setup if that
matters to you. Delete the image file on your PC when you are done. It holds the API keys.

### 13. At the printer's new home

1. On the screen: *Menu > Wi-Fi > Networks*, tap the name, type the password.
2. The screen shows *Connected* and `ender5.local`.
3. On each computer: open `http://ender5.local`, then send a real print from OrcaSlicer.
4. If you can, tell the router to always give the Pi the same address.

Do not forward OctoPrint to the internet.

## Update

When this project has changed: do step 3 and step 8 again. When nobody prints, restart OctoPrint once
(`sudo systemctl restart octoprint`). The stored calibration and all settings stay. If the folder `tft` has changed too, also put
the new firmware on the screen, see [../tft/README.md](../tft/README.md).

## If something goes wrong

| Problem | What to do |
| --- | --- |
| Power cut | Switch on and wait 5 minutes. The interrupted print cannot continue, so remove the part |
| No Wi-Fi, but the screen's Wi-Fi page works | Is the router on? Join again on the screen |
| The Wi-Fi page says it is not answering, also after 10 minutes | Let the nozzle cool, switch off, put in the spare card, join the Wi-Fi again |
| No Pi at all | Print from a USB stick in the screen. That works without the Pi |
| OctoPrint stays *Offline* | Is the printer on, and the USB cable in? Press *Connect* in OctoPrint. After a board swap, run the installer again |
| *Resume* stops the print | OctoPrint did not get the position at pause and the nozzle was already off. Going on cold would tear the part off. Start again |
| *Turn off* is always refused | OctoPrint is printing or paused, hangs, or refuses the key |

After using the spare card, make a new one. Sudden power loss can damage a card, so always use *Turn off*
first. Do not switch on the read-only (overlay) mode of Raspberry Pi OS: the Pi would forget new
Wi-Fi networks and uploads at every restart.

For the technician:

```
sudo journalctl -u printer-wifi                          # what the service did since the start
sudo python3 /opt/printer-wifi/printer_wifi.py --check    # self-test
```

The log never contains passwords, network names or keys. It is in RAM and gone after a restart.

## How it works

**Joining.** The Pi has one radio, so the old link is down while a new network is tried. The old
network's *settings* stay saved. The new ones are only in RAM until the Pi has an address, then they are
saved and the old ones are deleted. The old ones are deleted only when the new ones have really reached
the card, so a power cut right after *Connected* does not lose both. If anything fails, the new settings
are removed and the old network is started again. So exactly one network is saved at a time.

**One print at a time.** While the screen prints from a USB stick or SD card it sends `BUSY`. The service then
disconnects OctoPrint from the printer through OctoPrint's own API and checks this every 2 seconds. An
offline OctoPrint stores uploads but cannot start them. It is connected again after `FREE`, or after 60
seconds without `BUSY`, also if the screen or a person had disconnected it. A small gap remains: when OctoPrint restarts, it connects by itself and could
start a print in the seconds before the next check. The service then stops that print by disconnecting.

**Turn off.** The Pi answers `BYE` only if OctoPrint is not printing and not paused. If OctoPrint does not
run at all, that counts as not printing. If it runs but gives no clear answer in time, the answer is `BUSY`.

### Vibration check

First mount, connect and test the sensor (step 9 above). It stays on the print head.

**Full calibration.** From the touch screen's menu. Only when nothing prints and nozzle and bed are cold. It homes and
shakes X, then Y, about 7 minutes in all. Good values are set (`M593`) and saved (`M500`, which also saves all other changed
settings). If anything is unclear, nothing is changed. Do it again after new belts, a new hotend or fan, or if the quick check
often says "Unclear: do a full calibration".

**Quick check.** OrcaSlicer writes the line `M118 vibration-check quick` into the file if its box is ticked. The plugin
sees this line, holds the print and shakes each axis for about 17 seconds around its known frequency. With the
homing before it this takes 2 to 3 minutes. Then the print goes on. The heaters stay as they are.

| The screen says | Meaning |
| --- | --- |
| Vibrations: all good | Less than 3 % different. Nothing was changed |
| Vibrations: adjusted X | A new value is used from this print on, but not saved. It ends when the printer is switched off, or when a later check finds the calibrated value again. Also shown if the printer had another value than the calibrated one, and the measurement says that the calibrated one is right |
| Vibrations: adjusted X, Y unclear | The same for X. Y keeps its value |
| Unclear: do a full calibration | Nothing was changed. The print uses the values from before the check |
| Vibrations: not sure, no change | The same, but a new calibration would not help: the Pi was too busy, or this printer swings in a complicated way, see below |
| No check: calibrate first | There was no full calibration yet |
| No check: shaping is off | Somebody has set `M593 F0` |
| Vibration check skipped | No sensor, or another problem. OctoPrint's log names it |

A quick check never stops a print. Whatever goes wrong, the print goes on with the saved values. Only a lost connection to the
printer ends it, as always.

After `measure_shaping.py` from the folder `shaper`, also run a full calibration on the screen. The quick check compares with
that one. If the printer has another value (more than 3 % away) and the head swings as in the calibration, the check goes back to
the calibrated value. The same helps if a temporary value was saved by accident, for example with *Save* on the screen's Babystep page:
`M500` always saves everything.

#### How good is the calibration?

The quick check compares the head with one simple spring. Friction or loose parts can make the real head swing in another way. The
full calibration knows this. If the fit is worse than 5 %, the screen says *The short check before a print will often be unsure on
this printer*. The new values are good all the same, and corners get cleaner. Only the tick in the slicer has little use then.

After the first calibration, look at the numbers yourself:

```
sudo grep -o '"error": [0-9.]*' ~/.octoprint/data/vibration_check/baseline.json
```

There is one line per axis. In tests on a PC, a healthy printer below 0.03 never got an "unclear". Between 0.03 and 0.05 it was
about 1 check of 13, between 0.05 and 0.08 about half, and above that nearly all. If it is more than 0.05, look for friction first: wheels too tight, a dirty
rail, a cable that pulls. Then calibrate again.

**How it finds the start of the shaking.** The listener must know when Marlin began. Marlin answers `ok` to `M495` at
that moment, but OctoPrint also gets the `ok` of its temperature questions. The plugin waits for the text
"Starting Resonance Test". After it Marlin homes and cannot answer anything else on this port, so the next `ok` is the right
one. The time is taken in OctoPrint's reading thread, as the first thing after a line was read. It can only be late,
never early: about 1 ms for USB, plus the time until Python gets to run. That should be below 20 ms, and maybe 50 to 100 ms if the Pi is
very busy. **This was not measured on a Pi.** On a PC it
was up to 16 ms, and up to 47 ms with three other busy threads in OctoPrint. The calculation finds such a delay in the data and takes it out: up to
0.3 s in the quick check, up to 0.5 s in the full one. More than that gives "unclear", not a wrong value. OctoPrint's log has
the delay of every measurement (`late`), so it can be checked on the real Pi.

**Pause, Stop and other prints.** Pause and Stop (or a print that starts during a calibration) end the shaking at
once with `M496`. While Marlin homes, it finishes that first, up to a minute. Then the head goes 0.4 mm to and fro, and X and Y
are switched off (`M84 X Y`). Both are needed:

- The test has turned the direction pins of X and Y, and Marlin does not know it. It would write them again only when a move goes
  another way than the last one before the test. Until then the head could go the wrong way. The small move to and fro always
  makes it write them.
- After `M84 X Y` Marlin counts as not homed. It still moves if somebody asks for it, but it does not park (`G27`). So the head
  does not park after such a Pause. The homing in the file comes next.

- OctoPrint's hold on the print also blocks its own Pause and Stop. The plugin sees both, cleans up and lets go.
- If the Pi seems dead, the touch screen ends the shaking by itself. Maybe only its wires to the Pi are cut and the plugin works
  on. So the screen also sends `M118 P2 vibration-check stop`. Marlin passes this on over USB, and the plugin stops, in every phase
  of a full calibration.
- Before it shakes the second axis and before it homes and saves, a full calibration asks for the temperatures. If a heater is on,
  somebody else uses the printer, maybe a print from the screen's USB stick. Then it ends and sends nothing that moves or cools.
- During a full calibration, commands from OctoPrint's page that move, heat or save are not sent.
- `M495` switches the bed mesh off. After a calibration the plugin homes and switches it on again **before** `M500`, because
  `M500` also saves whether it is on. In a print, the `G28` and `M420 S1` behind the marker do that.
- If the connection is cut while it shakes, Marlin ends the shaking by itself after 90 seconds at most. Press *Home*
  before you move anything.

For the technician: `grep vibration ~/.octoprint/logs/octoprint.log` shows what each check found, with the
delay of the start time. Remove it: delete
`~/.octoprint/plugins/vibration_check`, `/opt/printer-shaper` and
`/etc/systemd/system/octoprint.service.d/90-vibration-check.conf`, then restart. SPI can stay on.

### Saved networks

*Forget* and a successful join remove **every** Wi-Fi network saved in NetworkManager, also the one
written with Raspberry Pi Imager. Not removed:

- connections that another program made without NetworkManager. NetworkManager only watches those. OctoPi
  has none.
- settings that another program writes again at every start. OctoPi does this with `wifi.nmconnection`, and
  the installer turns it off. Plain Raspberry Pi OS 13 may keep a `network-config` file on the boot
  partition. The installer warns about it. If it holds a Wi-Fi network, remove that part.
- the network cable settings, which are not Wi-Fi.

If a network cannot be removed, the screen gets `FAIL` and not a false "done".

WPA3-only networks and company logins are shown as *not supported*. Mixed WPA2/WPA3 networks work as WPA2.

### Start, pause and resume

**Start.** While the motors are off, somebody can push the head. *Pause* or *Stop* during the next warm-up must
not park from that wrong position. The firmware option `HOME_AFTER_DEACTIVATE` takes care of this: after the
motors were off, Marlin does not park until X and Y are homed again. **The firmware must have this option.**
Do not home in the script `beforePrintStarted` instead. OctoPrint ignores a *Pause* that is pressed while a
slow line of that script runs: the print would go on, and the screen would show *paused*.

**Pause.** OctoPrint asks Marlin for the position. Marlin answers when all planned moves are done, and that
can take a minute with long, slow lines. OctoPrint normally waits 10 seconds and then goes on without a
position, so the head would not park. The installer sets this wait to 15 minutes
(`plugins > serial_connector > timeout > positionLogWait`).

**Resume.** If there is still no position, the head has not moved and OctoPrint does not know the
temperatures of this pause. If the nozzle is still on, the print goes on with the temperatures set now. If
it is off, the script stops the print.

**Motors.** X and Y normally go off after 2 minutes without a move. The start script changes that to 4 hours
(`M84 S14400`), so the head does not lose its place in a pause. The end and stop scripts set 2 minutes again
(`M84 S120`). If OctoPrint loses the printer in the middle of a print, the 4 hours stay until its next print
ends or the printer is switched off. The heaters do not depend on this. Marlin switches the nozzle off after 10 minutes, lowers the bed to 60
and switches it off 2 hours later. After such a long pause the part may be loose, so look before you resume.

**Filament change (`M600`) and a pause in the file (`M125`).** Here Marlin pauses by itself and waits for the
button on the screen. Use only the screen then, not *Resume* on OctoPrint's page. OctoPrint does not know the
position of such a pause. The resume script forgets each position after its use, so it does not go to an old
one. One case is left: a print was stopped while paused, and *Resume* is pressed on the page during a filament
change in the next print.

#### Stop during a resume

Use *Stop* **on the screen**. It ends both warm-up waits. OctoPrint cannot take back lines of the resume
script that it has queued, so the head may still go over the part for a moment. Then the heaters go off
and it parks.

*Cancel* on OctoPrint's page ends only one wait. If it was the bed's, the nozzle first heats up to its
temperature, at most for a minute or two. Then the same happens.

### Park position

Pause and stop use Marlin's own park command `G27 P2`. It raises Z by 20 mm but never past 300, goes to
X26 Y220, and refuses to move before homing. Both values come from `NOZZLE_PARK_POINT` in
`Configuration.h`. Keep that point inside X26 to 240 and Y0 to 230, and never below X16.

## Files

| File | Content |
| --- | --- |
| `printer_wifi.py` | The service |
| `printer-wifi.service` | Starts it with the Pi |
| `install.sh` | The installer |
| `octoprint/` | Scripts, settings and the program that loads them |
| `octoprint/plugins/vibration_check/` | The plugin. `check.py` does the work, `__init__.py` connects it with OctoPrint |
| `tests/` | Tests that run on any PC with Python 3.10 or newer: `cd tests`, then `python -m unittest` |
| `tests/test_joined.py` | Plugin, service, listener, OrcaSlicer's file and the screen's code together. Set `ZIG` to the path of `zig.exe`, or the part with the screen is skipped |
| `tests/fake_service.py` | The service with invented networks, for testing the screen without a Pi |

To undo the setup: `sudo systemctl disable --now printer-wifi`, copy the three `.before-printer-wifi` files
back, delete `/etc/systemd/journald.conf.d/90-printer-wifi.conf`, `/opt/printer-wifi` and
`/etc/printer-wifi`, and restart. For the vibration check, see its own section.

## What is not confirmed

Checked in official documentation or source code, but never run on a Pi:

- the name of the printer's USB port. The parts of it come from our own firmware build
- the calls to NetworkManager (source 1.42.4, the generation in Debian 12), python3-jeepney (0.8 and 0.9),
  OctoPrint 2.0.3, OctoPi 1.1.0, raspi-config and the plugin 0.3.3
- the scripts. They were only tested with a small stand-in for OctoPrint's template engine, and their order
  with OctoPrint 2.0.3's own printer code and a simulated printer
- the vibration check. All its real parts ran together, with OctoPrint 1.11.7's and 2.0.3's own printer code, a pretend
  Marlin and a pretend sensor. Not tried yet: the real Marlin, the real sensor, a Pi, and the plugin loaded in a complete OctoPrint
- the limits in `printer-wifi.service`. If the service does not start, the log names the reason.

Open questions:

- NetworkManager reports a wrong password as "no secrets". Some routers may cause another error, so a wrong
  password can show up as *Could not connect*.
- How long the Pi needs from power-on until it answers the screen. Measure it for the user guide.
- Whether the Pi 3A+ can join WPA3-only networks. They are treated as not supported.
- Raspberry Pi OS 13 (Debian 13) stores networks through another tool (netplan). OctoPi 1.1.0 does not.
- OctoPrint 1.x: the service also speaks its older API, but only OctoPrint 2.0.3 was checked closely.
  **Do not use Pause with 1.x:** it does not tell the scripts if the file uses relative extrusion (`M83`), so they switch to
  absolute (`M82`), and the filament would be wrong after *Resume*. Update to 2.0.3 or newer (step 5).
