# Ender 5 with BTT SKR Mini E3 V3.0 and touch screen

Firmware and guides for an Ender 5 with a **BTT SKR Mini E3 V3.0**, a **BTT TFT35-E3 V3.0** as touch screen and a Raspberry Pi 3A+.

> **Not tried on a real printer yet.** Everything ran only on a PC with simulated parts.

**Start with [docs/WIRING.md](docs/WIRING.md).** Its first lines give the order of everything.

Build only with `build.ps1` in this folder (`skr-mini-e3-v3\build.ps1`), not in the main folder: the settings there are for the old Creality board. The
result is in `output`, with a README for the cards.

| Folder | What is in it |
| --- | --- |
| `docs` | [WIRING.md](docs/WIRING.md), [FIRST-START.md](docs/FIRST-START.md) for the helper, [USER-GUIDE.md](docs/USER-GUIDE.md) for the person who prints, [PROTOCOL.md](docs/PROTOCOL.md) between screen and Pi |
| `marlin` | What is different from the Marlin in the main folder: options and a patch |
| `tft` | The [screen firmware](tft/README.md): pages, pictures, design, tests |
| `pi` | The [Raspberry Pi](pi/README.md): Wi-Fi from the screen, pictures of the files, OctoPrint plugin |
| `shaper` | The [vibration test](shaper/README.md) |
| `orcaslicer` | [Settings and check box for OrcaSlicer](orcaslicer/README.md) |

## Origin and licences

- Printer: [Marlin](https://github.com/MarlinFirmware/Marlin) 2.1.3, GPLv3.
- Screen: [BIGTREETECH-TouchScreenFirmware](https://github.com/bigtreetech/BIGTREETECH-TouchScreenFirmware), commit 3c46b69, GPLv3. `build.ps1` gets it and
  applies `tft/hooks.patch`.
- Letters: Barlow, SIL Open Font License 1.1, [text](tft/assets/fonts/OFL.txt).
- Everything else in this folder: GPLv3, [text](../LICENSE).

Whoever passes the finished firmware on must also pass on this source. `build.ps1` puts both licences into `output\Licences`.
