# Raspberry Pi 3A+ for the Ender 5 (SKR Mini E3 V3.0)

This guide is for the person who sets the printer up. It goes from a blank SD card to the first print
and takes one evening. The daily user needs none of it.

What the Pi does:

- **OctoPrint** receives files from OrcaSlicer and prints them over USB.
- **printer-wifi**, our small service, answers the touch screen over three wires. It joins Wi-Fi
  networks, keeps OctoPrint quiet while the screen prints from a USB stick, and shuts the Pi down.

> **Not tested on a real Pi yet.** The logic was tested on a PC with stand-ins. Do every test in
> step 11 before you hand the printer over. See [What is not confirmed](#what-is-not-confirmed).

## You need

- Raspberry Pi 3 Model A+. It has 512 MB of memory, so install only the one OctoPrint plugin named below.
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

### 3. Copy this folder to the Pi

On your PC, in the folder `skr-mini-e3-v3`:

```
scp -r pi pi@ender5.local:printer-pi
```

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
wires to the screen. Switch on again and run the installer once more. It ends with a self-test. No
line may say `BAD`.

### 10. Set up OrcaSlicer

Do this on every computer that will be used:

- *File > Import > Import Configs*: choose `Ender 5 BLTouch - OrcaSlicer presets.zip` from the folder `orcaslicer` of
  this project. As printer choose **Ender 5 BLTouch 0.4 nozzle**, not the built-in "Creality Ender-5". See
  [../../orcaslicer/README.md](../../orcaslicer/README.md).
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

### 12. Make the spare card, before any home Wi-Fi is saved

1. Finish all other work first, also step 8 of [../docs/FIRST-START.md](../docs/FIRST-START.md) and the measurement in
   [../shaper/README.md](../shaper/README.md). Both need the Pi on the network. After this step it is offline.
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
| `tests/` | Tests that run on any PC with Python 3.10 or newer: `cd tests`, then `python -m unittest` |
| `tests/fake_service.py` | The service with invented networks, for testing the screen without a Pi |

To undo the setup: `sudo systemctl disable --now printer-wifi`, copy the three `.before-printer-wifi` files
back, delete `/etc/systemd/journald.conf.d/90-printer-wifi.conf`, `/opt/printer-wifi` and
`/etc/printer-wifi`, and restart.

## What is not confirmed

Checked in official documentation or source code, but never run on a Pi:

- the name of the printer's USB port. The parts of it come from our own firmware build
- the calls to NetworkManager (source 1.42.4, the generation in Debian 12), python3-jeepney (0.8 and 0.9),
  OctoPrint 2.0.3, OctoPi 1.1.0, raspi-config and the plugin 0.3.3
- the scripts. They were only tested with a small stand-in for OctoPrint's template engine, and their order
  with OctoPrint 2.0.3's own printer code and a simulated printer
- the limits in `printer-wifi.service`. If the service does not start, the log names the reason.

Open questions:

- NetworkManager reports a wrong password as "no secrets". Some routers may cause another error, so a wrong
  password can show up as *Could not connect*.
- How long the Pi needs from power-on until it answers the screen. Measure it for the user guide.
- Whether the Pi 3A+ can join WPA3-only networks. They are treated as not supported.
- Raspberry Pi OS 13 (Debian 13) stores networks through another tool (netplan). OctoPi 1.1.0 does not.
- OctoPrint 1.x: the service also speaks its older API, but only OctoPrint 2.0.3 was checked closely.
