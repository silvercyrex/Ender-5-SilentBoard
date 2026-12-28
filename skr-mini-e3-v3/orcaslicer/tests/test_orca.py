"""Slice a cube with the real OrcaSlicer 2.5.5 and these presets, then run the plugin on the result.

    python test_orca.py "C:/.../orca-slicer.exe"

Uses its own settings folder. An OrcaSlicer that is open is not touched. The command line of OrcaSlicer does not
load plugins, so this shows two things: slicing works on a PC without the plugin, and the plugin finds its line
in real G-code. For the plugin it uses the pretend "orca" module. The command line does not make the pictures of the
model either ("thumbnails"), only the window of OrcaSlicer does. So here only the setting itself can be checked.
"""
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
PRESETS = HERE.parent / "presets"
MACHINE = "Ender 5 Touch 0.4 nozzle"
JOBS = [("0.20mm Standard", "PLA"), ("0.12mm Fine", "PETG"), ("0.28mm Draft", "TPU 95A")]
EXE = os.environ.get("ORCA_EXE", "")


def cube(path, size=20.0):
    corners = [(x * size, y * size, z * size) for z in (0, 1) for y in (0, 1) for x in (0, 1)]
    sides = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    triangles = [t for a, b, c, d in sides for t in ((a, b, c), (a, c, d))]
    with open(path, "wb") as file:
        file.write(bytes(80) + struct.pack("<I", len(triangles)))
        for triangle in triangles:
            file.write(struct.pack("<3f", 0, 0, 0))
            for corner in triangle:
                file.write(struct.pack("<3f", *corners[corner]))
            file.write(b"\0\0")


def slice_cube(folder, process, filament):
    out = folder / (process + " " + filament)
    data, temp = out / "data", out / "temp"
    data.mkdir(parents=True)
    temp.mkdir()
    preset = lambda name: str(PRESETS / (name + ".json"))  # noqa: E731
    run = subprocess.run(
        [EXE, "--datadir", str(data), "--outputdir", str(out), "--export-settings", str(out / "settings.json"),
         "--load-settings", preset(MACHINE) + ";" + preset(process + " - Ender 5 Touch"),
         "--load-filaments", preset(filament + " - Ender 5 Touch"), "--slice", "0", str(folder / "cube.stl")],
        env=dict(os.environ, TMP=str(temp), TEMP=str(temp)), capture_output=True, timeout=300)
    return run, out


class RealOrca(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        folder = Path(cls.folder.name)
        cube(folder / "cube.stl")
        with ThreadPoolExecutor(len(JOBS)) as pool:
            cls.results = dict(zip(JOBS, pool.map(lambda job: slice_cube(folder, *job), JOBS)))

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def gcode(self, job):
        return (self.results[job][1] / "plate_1.gcode").read_bytes()

    def test_slicing_works(self):
        for job, (run, out) in self.results.items():
            with self.subTest(job):
                self.assertEqual(run.returncode, 0, run.stdout[-500:] + run.stderr[-500:])
                self.assertGreater(len(self.gcode(job)), 50000)

    def test_presets_were_loaded(self):
        for (process, filament), (run, out) in self.results.items():
            with self.subTest(process):
                used = json.loads((out / "settings.json").read_text(encoding="utf-8"))
                self.assertEqual(used["printer_settings_id"], MACHINE)
                self.assertEqual(used["print_settings_id"], process + " - Ender 5 Touch")
                self.assertEqual(used["filament_settings_id"], [filament + " - Ender 5 Touch"])
                self.assertEqual(used["slicing_pipeline_plugin"], ["Vibration check"])
                self.assertIn("\n; VIBRATION_CHECK_HERE\n", used["machine_start_gcode"])

    def test_place_in_the_gcode(self):
        for job in JOBS:
            with self.subTest(job):
                lines = self.gcode(job).decode("utf-8").splitlines()
                self.assertEqual(lines.count("; VIBRATION_CHECK_HERE"), 1)
                at = lines.index("; VIBRATION_CHECK_HERE")
                self.assertTrue(lines[at - 1].startswith("M109 S150"))
                self.assertTrue(lines[at + 1].startswith("G28"))
                self.assertTrue(lines[at + 2].startswith("M420 S1"))
                commands = [line for line in lines[:at] if line and not line.startswith(";")]
                self.assertFalse([line for line in commands if line.startswith(("G0", "G1", "G28"))])

    def test_marks_for_the_parts(self):
        """The screen's page "Leave out a part" needs M486 with a name, and each part must also end."""
        for job in JOBS:
            with self.subTest(job):
                lines = self.gcode(job).decode("utf-8").splitlines()
                names = [line for line in lines if line.startswith("M486 A")]
                self.assertEqual(len(names), 1)
                self.assertIn("cube", names[0])
                marks = [line for line in lines if line.startswith("M486 S")]
                self.assertEqual(marks[-1], "M486 S-1")
                self.assertEqual(marks[::2], ["M486 S0"] * (len(marks) // 2))
                self.assertGreater(len(marks), 100)      # twice in each layer
                self.assertIn("; thumbnails = 176x176/QOI, 300x300/PNG", lines)

    def test_plugin_with_this_gcode(self):
        sys.dont_write_bytecode = True
        sys.path.insert(0, str(HERE))
        import test_plugin
        orca = test_plugin.orca
        for ticked in (True, False):
            orca.stored.clear()
            check = test_plugin.load()[1]
            check.set_ticked(ticked)
            for job in JOBS:
                with self.subTest(job, ticked=ticked):
                    before = self.gcode(job)
                    path = self.results[job][1] / "plate_1.gcode.pp"  # the name OrcaSlicer gives the copy
                    path.write_bytes(before)
                    orca.run(check, orca.context(test_plugin.POST, str(path)))
                    marker = b"\nM118 vibration-check quick\n"
                    wanted = before.replace(b"\n; VIBRATION_CHECK_HERE\n", marker) if ticked else before
                    self.assertEqual(path.read_bytes(), wanted)
                    self.assertEqual(path.read_bytes().count(marker), int(ticked))


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        EXE = sys.argv.pop(1)
    if not EXE:
        sys.exit("Please give the path of orca-slicer.exe")
    unittest.main()
