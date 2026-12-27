# TFT Link, the screen's side

The color status screen for a BTT TFT35-E3 V3.0 in Marlin mode. The printer's side is in `Marlin/src/lcd/tft_link`.

| Here | Goes to (in BTT's source) |
| --- | --- |
| `TFT_Link/` | `TFT/src/User/TFT_Link/` |
| `hooks.patch` | small changes to BTT's own files, and the smoother menus |
| `make_assets.py` | not needed to build. It makes the fonts and icons in `TFT_Link_Assets.h` |

## Build it again

You only need this to change the screen's look, or to move to a newer BTT version. A new Marlin doesn't need it.

1. Get BTT's source: `https://github.com/bigtreetech/BIGTREETECH-TouchScreenFirmware`, commit `3c46b69`.
2. Copy the folder `TFT_Link` to `TFT/src/User/`.
3. In BTT's folder, run `git apply <path to>/hooks.patch`.
4. Build the environment `BIGTREE_TFT35_E3_V3_0` with PlatformIO.

With a newer BTT version, `hooks.patch` may need small corrections. The folder should not.

## If the two sides don't match

`tft_link_protocol.h` must be the same on both sides. If it isn't, or if one side doesn't have TFT Link, the screen
shows Marlin's own status screen, so the printer always stays usable.

The font is Barlow Semi Condensed, SIL Open Font License 1.1 (see `OFL.txt`).
