"""The presets are up to date and differ from the ones in ../../../orcaslicer only where they should.

    python test_presets.py
"""
import json
import sys
import unittest
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent))
import make_presets  # noqa: E402

MACHINE = "Ender 5 Touch 0.4 nozzle"


def read(folder):
    return {path.stem: json.loads(path.read_text(encoding="utf-8")) for path in folder.glob("*.json")}


class Presets(unittest.TestCase):
    def setUp(self):
        self.new = read(HERE.parent / "presets")
        self.old = read(make_presets.SOURCE)

    def test_up_to_date(self):
        self.assertEqual([path.name for path, data in make_presets.build().items() if not make_presets.same(path, data)], [])
        self.assertEqual(len(self.new), len(self.old))

    def test_names(self):
        for name, preset in self.new.items():
            self.assertEqual(preset["name"], name)
            self.assertNotIn("Ender 5 BLTouch", json.dumps(preset))
            if preset["type"] == "machine":
                self.assertEqual(name, MACHINE)
                self.assertIn(preset["default_print_profile"], self.new)
                self.assertIn(preset["default_filament_profile"][0], self.new)
            else:
                self.assertEqual(preset["compatible_printers"], [MACHINE])

    def test_only_these_settings_differ(self):
        named = {"name", "printer_settings_id", "print_settings_id", "filament_settings_id", "compatible_printers",
                 "printer_model", "default_print_profile", "default_filament_profile"}
        changed = {"machine": {"machine_start_gcode", "printer_notes", "thumbnails"},
                   "process": {"slicing_pipeline_plugin", "exclude_object"},
                   "filament": {"filament_id"}}
        for name, old in self.old.items():
            new = self.new[name.replace("Ender 5 BLTouch", "Ender 5 Touch")]
            differ = {key for key in old.keys() | new.keys() if old.get(key) != new.get(key)}
            self.assertEqual(differ - named, changed[old["type"]], name)

    def test_start_gcode(self):
        machine = self.new[MACHINE]
        lines = machine["machine_start_gcode"].split("\n")
        at = lines.index("; VIBRATION_CHECK_HERE")
        self.assertTrue(lines[at - 1].startswith("M109 S150"))
        self.assertTrue(lines[at + 1].startswith("G28"))
        self.assertTrue(lines[at + 2].startswith("M420 S1"))

    def test_pictures_and_parts(self):
        """tft/UI/Pictures.c wants the 176 x 176 QOI, pi/printer_wifi.py the 300 x 300 PNG."""
        self.assertEqual(self.new[MACHINE]["thumbnails"], "176x176/QOI, 300x300/PNG")
        for preset in self.new.values():
            if preset["type"] == "process":
                self.assertEqual(preset["exclude_object"], "1")

    def test_the_plugin_is_named_right(self):
        plugin = (HERE.parent / "vibration_check.py").read_text(encoding="utf-8")
        self.assertIn('ANCHOR = b"%s"' % make_presets.ANCHOR, plugin)
        self.assertIn('return "%s"' % make_presets.PLUGIN, plugin)
        for preset in self.new.values():
            self.assertNotIn("plugins", preset)  # it would stop slicing on a PC without the plugin
            if preset["type"] == "process":
                self.assertEqual(preset["slicing_pipeline_plugin"], ["Vibration check"])

    def test_filament_numbers_are_new(self):
        ids = [preset["filament_id"] for presets in (self.old, self.new) for preset in presets.values()
               if preset["type"] == "filament"]
        self.assertEqual(len(set(ids)), 6)

    def test_zip(self):
        with zipfile.ZipFile(HERE.parent / make_presets.ZIP_NAME) as archive:
            self.assertEqual({name[:-5]: json.loads(archive.read(name)) for name in archive.namelist()}, self.new)

    def test_changed_start_gcode_is_noticed(self):
        for start in ("G28", "M109 S150\nM420 S1\nG28", "M109 S150\nG28\nM109 S150\nG28"):
            with self.assertRaises(SystemExit):
                make_presets.with_anchor(start)


if __name__ == "__main__":
    unittest.main()
