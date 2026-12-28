#!/usr/bin/env python3
"""Make the OrcaSlicer presets of this printer from the ones in ../../orcaslicer/presets.

    python make_presets.py           write presets/ and the zip file
    python make_presets.py --check   only tell if they are out of date

Speeds, temperatures and so on are changed there, never here. Only the differences of this printer are below.
"""
import argparse
import hashlib
import io
import json
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent.parent / "orcaslicer" / "presets"
OLD, NEW = "Ender 5 BLTouch", "Ender 5 Touch"
ZIP_NAME = NEW + " - OrcaSlicer presets.zip"

ANCHOR = "; VIBRATION_CHECK_HERE"
PLUGIN = "Vibration check"  # get_name() in vibration_check.py
# Pictures of the model in each file. The screen reads the first one from a USB stick, the Pi makes its own from the second
THUMBNAILS = "176x176/QOI, 300x300/PNG"
NOTES = ("Creality Ender 5, BTT SKR Mini E3 V3.0 board with TMC2209 drivers, Marlin 2.1.3, BTT TFT35 touch screen, "
         "Raspberry Pi with OctoPrint, BLTouch with a saved bed mesh, direct extruder plate, original hotend: "
         "never above 240 C. The line VIBRATION_CHECK_HERE in the start G-code belongs to the plugin "
         "\"Vibration check\". Keep it between M109 S150 and G28.")


def with_anchor(start_gcode):
    """Put the anchor between the warm nozzle and the homing. The G28 and M420 after it repair what the check changes."""
    lines = start_gcode.split("\n")
    warm = [i for i, line in enumerate(lines) if line.split(";")[0].strip() == "M109 S150"]
    if len(warm) != 1 or lines[warm[0] + 1].split()[0] != "G28":
        raise SystemExit("The start G-code has no single M109 S150 with G28 in the next line. Please check make_presets.py.")
    lines.insert(warm[0] + 1, ANCHOR)
    return "\n".join(lines)


def convert(text):
    # The printer's name is in the preset names, in compatible_printers, in the defaults and in the printer model
    preset = json.loads(text.replace(OLD, NEW))
    kind = preset["type"]
    if kind == "machine":
        preset["machine_start_gcode"] = with_anchor(preset["machine_start_gcode"])
        preset["printer_notes"] = NOTES
        preset["thumbnails"] = THUMBNAILS
    elif kind == "process":
        # No "plugins" entry on purpose. With it, OrcaSlicer refuses to slice on a PC without the plugin.
        preset["slicing_pipeline_plugin"] = [PLUGIN]
        # Marks where each part begins and ends (M486), so that the screen can leave out a part that has come loose
        preset["exclude_object"] = "1"
    elif kind == "filament":
        # OrcaSlicer's own way to make the number of a new filament
        preset["filament_id"] = "P" + hashlib.md5(preset["name"].encode()).hexdigest()[:7]
    return preset


def build():
    """Return {path: content} of all files."""
    presets = [convert(path.read_text(encoding="utf-8")) for path in SOURCE.glob("*.json")]
    order = ["machine", "process", "filament"]
    presets.sort(key=lambda preset: (order.index(preset["type"]), preset["name"]))
    if not presets:
        raise SystemExit("No presets in %s" % SOURCE)

    files = {}
    memory = io.BytesIO()
    with zipfile.ZipFile(memory, "w") as archive:
        for preset in presets:
            name = preset["name"] + ".json"
            content = (json.dumps(preset, indent=4, ensure_ascii=False) + "\n").encode("utf-8")
            files[HERE / "presets" / name] = content
            # Fixed date, so the same presets always give the same zip
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, content)
    files[HERE / ZIP_NAME] = memory.getvalue()
    return files


def zip_content(data):
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        return [(name, archive.read(name)) for name in archive.namelist()]


def same(path, content):
    if not path.is_file():
        return False
    old = path.read_bytes()
    if path.suffix == ".zip":  # another Python can compress in another way
        return zip_content(old) == zip_content(content)
    return old.replace(b"\r\n", b"\n") == content


def main():
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("--check", action="store_true", help="only tell if the files are out of date")
    check = options.parse_args().check

    files = build()
    old = [path for path, content in files.items() if not same(path, content)]
    extra = [path for path in (HERE / "presets").glob("*.json") if path not in files]
    if check:
        for path in old + extra:
            print("Out of date:", path.name)
        return 1 if old or extra else 0

    (HERE / "presets").mkdir(exist_ok=True)
    for path in extra:
        path.unlink()
    for path in old:
        path.write_bytes(files[path])
    print("%d files, %d changed, %d removed" % (len(files), len(old), len(extra)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
