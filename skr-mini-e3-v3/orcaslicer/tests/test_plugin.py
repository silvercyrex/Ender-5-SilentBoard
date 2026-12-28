"""The plugin with a pretend "orca" module. No OrcaSlicer needed.

    python test_plugin.py

The best Python for it is the one inside OrcaSlicer (folder "python" of the program).
"""
import importlib.util
import os
import sys
import tempfile
import time
import tracemalloc
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE / "fake"))
import orca  # noqa: E402

START = b"; name = K\xc3\xa4fer \xff\nM109 S150 ; wait\n"
REST = (b"G28 ; home\nM420 S1\nG1 X1 E.1\n"
        b"; machine_start_gcode = M109 S150\\n; VIBRATION_CHECK_HERE\\nG28\n")
ANCHOR = b"; VIBRATION_CHECK_HERE\n"
MARKER = b"M118 vibration-check quick\n"
POST = orca.Step.psGCodePostProcess


def load():
    """Load the plugin as OrcaSlicer does at its start. The settings in orca.stored stay."""
    orca.registered.clear()
    orca.panels.clear()
    orca.can_save = True
    spec = importlib.util.spec_from_file_location("vibration_check", HERE.parent / "vibration_check.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    orca.package().register_capabilities()
    parts = [cls() for cls in orca.registered]
    for part in parts:
        part.on_load()
    return module, parts[0], parts[1]


class Case(unittest.TestCase):
    def setUp(self):
        orca.stored.clear()
        self.module, self.check, self.show = load()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        # A name as in "Upload and print", in a folder with other letters
        self.folder = Path(folder.name) / "Bjørn 网"
        self.folder.mkdir()
        self.file = self.folder / ".OrcaSlicer.upload.1a2b-3c4d"

    def export(self, data):
        self.file.write_bytes(data)
        result = orca.run(self.check, orca.context(POST, str(self.file)))
        self.assertIs(result.status, orca.PluginResult.Success)
        self.assertEqual(os.listdir(self.folder), [self.file.name], "a file was left over")
        return self.file.read_bytes(), result.message


class GCode(Case):
    def test_ticked(self):
        data, message = self.export(START + ANCHOR + REST)
        self.assertEqual(data, START + MARKER + REST)
        self.assertEqual(message, "quick check added")

    def test_not_ticked(self):
        self.check.set_ticked(False)
        data, message = self.export(START + ANCHOR + REST)
        self.assertEqual(data, START + ANCHOR + REST)
        self.assertIn("not ticked", message)

    def test_no_anchor(self):
        # Also not the text inside the settings at the end of the file
        data, message = self.export(START + REST)
        self.assertEqual(data, START + REST)
        self.assertIn("no place", message)

    def test_twice_on_the_same_file(self):
        once, _ = self.export(START + ANCHOR + REST)
        twice, _ = self.export(once)
        self.assertEqual(twice, once)

    def test_save_and_then_send(self):
        # Two copies of the same G-code, with a change of the box between them
        self.assertIn(MARKER, self.export(START + ANCHOR + REST)[0])
        self.check.set_ticked(False)
        self.assertNotIn(MARKER, self.export(START + ANCHOR + REST)[0])

    def test_line_ends_stay(self):
        windows = (START + ANCHOR + REST).replace(b"\n", b"\r\n")
        self.assertEqual(self.export(windows)[0], windows.replace(ANCHOR[:-1] + b"\r", MARKER[:-1] + b"\r"))

    def test_odd_files(self):
        for data in (b"", b"\n", b"G28", b"\x00\xff\xfe"):
            self.assertEqual(self.export(data)[0], data)
        self.assertEqual(self.export(ANCHOR[:-1])[0], MARKER[:-1])
        self.assertEqual(self.export(ANCHOR + ANCHOR)[0], MARKER + ANCHOR)

    def test_similar_lines_are_not_the_anchor(self):
        data = b"; VIBRATION_CHECK_HERE_NOT\n;VIBRATION_CHECK_HERE\nG28 ; VIBRATION_CHECK_HERE\n"
        self.assertEqual(self.export(data)[0], data)

    def test_other_steps_do_nothing(self):
        with mock.patch.object(self.module, "add_marker", side_effect=AssertionError):
            for step in orca.Step:
                if step is not POST:
                    self.assertEqual(self.check.execute(orca.context(step)).message, "")


class Problems(Case):
    """The export must go on with the unchanged file."""

    def expect_unchanged(self):
        data, message = self.export(START + ANCHOR + REST)
        self.assertEqual(data, START + ANCHOR + REST)
        self.assertIn("because of an error", message)

    def test_disk_full(self):
        with mock.patch.object(self.module.shutil, "copyfileobj", side_effect=OSError(28, "No space left on device")):
            self.expect_unchanged()

    def test_file_stays_locked(self):
        with mock.patch.object(self.module.os, "replace", side_effect=PermissionError(13, "in use")), \
                mock.patch.object(self.module.time, "sleep") as sleep:
            self.expect_unchanged()
        self.assertEqual(sleep.call_count, 3)

    def test_file_is_locked_for_a_moment(self):
        real, calls = os.replace, []

        def replace(*names):
            calls.append(names)
            if len(calls) < 3:
                raise PermissionError(13, "in use")
            return real(*names)
        with mock.patch.object(self.module.os, "replace", replace), mock.patch.object(self.module.time, "sleep"):
            self.assertIn(MARKER, self.export(START + ANCHOR + REST)[0])

    def test_settings_unreadable(self):
        with mock.patch.object(self.check, "get_config", side_effect=RuntimeError):
            self.expect_unchanged()

    def test_missing_file(self):
        for path in ("", str(self.folder / "none")):
            result = orca.run(self.check, orca.context(POST, path))
            self.assertIs(result.status, orca.PluginResult.Success)


class Box(Case):
    def test_opens_at_the_start_and_is_ticked(self):
        self.assertEqual(len(orca.panels), 1)
        self.assertEqual(orca.panels[0].page_sends({"command": "get"}), {"ticked": True, "problem": ""})

    def test_remembered_after_a_restart(self):
        for ticked in (False, True):
            self.assertEqual(orca.panels[0].page_sends({"command": "set", "ticked": ticked})["ticked"], ticked)
            self.module, self.check, self.show = load()
            self.assertEqual(orca.panels[0].page_sends({"command": "get"})["ticked"], ticked)
            self.assertEqual(MARKER in self.export(START + ANCHOR + REST)[0], ticked)

    def test_saving_fails(self):
        orca.can_save = False
        answer = orca.panels[0].page_sends({"command": "set", "ticked": False})
        self.assertTrue(answer["ticked"])
        self.assertIn("could not be saved", answer["problem"])

    def test_open_again(self):
        self.show.execute()
        self.assertEqual((len(orca.panels), orca.panels[0].shown), (1, 1))
        orca.panels[0].user_closes()
        self.assertIs(self.show.execute().status, orca.PluginResult.Success)
        self.assertEqual(len(orca.panels), 2)

    def test_works_without_a_panel(self):
        with mock.patch.object(orca.host.ui, "create_dock_panel", side_effect=RuntimeError("no window")):
            self.module, self.check, self.show = load()
        self.assertIn(MARKER, self.export(START + ANCHOR + REST)[0])

    def test_odd_settings(self):
        for config, ticked in (({}, True), ([], True), ({"quick_check": None}, True), ({"quick_check": False}, False)):
            orca.stored[self.check.get_name()] = config
            self.assertEqual(self.check.ticked(), ticked, config)


class BigFile(Case):
    def test_100_mb(self):
        block = b"G1 X100.123 Y100.456 E.01234\n" * 35000
        for anchor in (ANCHOR, b""):
            with open(self.file, "wb") as file:
                file.write(START + anchor)
                for _ in range(100):
                    file.write(block)
                file.write(REST)
            size = self.file.stat().st_size
            tracemalloc.start()
            begin = time.monotonic()
            result = orca.run(self.check, orca.context(POST, str(self.file)))
            seconds, memory = time.monotonic() - begin, tracemalloc.get_traced_memory()[1]
            tracemalloc.stop()
            print("%d MB, %s: %.1f s, %.1f MB of memory" % (size // 10**6, result.message, seconds, memory / 1e6))
            self.assertLess(memory, 5e6)
            self.assertEqual(self.file.stat().st_size, size + (len(MARKER) - len(ANCHOR) if anchor else 0))
            with open(self.file, "rb") as file:
                self.assertEqual(file.read(len(START + MARKER)).endswith(MARKER), bool(anchor))


if __name__ == "__main__":
    unittest.main()
