"""The full calibration, and the plugin's connection to OctoPrint (about a minute)."""

import os
import time
import unittest
from unittest import mock

from fake_marlin import FILE
from vibration_rig import SAVED, Rig, check, load_plugin

GOOD = {"x": {"frequency": 45.1, "damping": 0.061, "think": 0.3},
        "y": {"frequency": 38.2, "damping": 0.052, "think": 0.3}}


class Full(Rig):
    def setUp(self):
        super().setUp()
        self.behave(**GOOD)

    def finish(self):
        self.wait(lambda: self.checker.status()["state"] in ("DONE", "FAILED", "STOPPED", "NONE"))
        self.check_free()
        return self.checker.status()

    def unchanged(self):
        self.assertEqual(self.marlin.shaping, {"X": [40.0, 0.1], "Y": [35.0, 0.1]})
        self.assertEqual(self.marlin.stored, {"X": [40.0, 0.1], "Y": [35.0, 0.1]})
        self.assertEqual(self.checker.status()["x"], None)
        self.assertFalse(os.path.exists(self.checker.files.baseline))

    def test_curves(self):
        """The screen draws them. A damaged file or one from before must do no harm."""
        path, digits = self.checker.files.baseline, "0123456789ABCDEF" * 5
        for number, (text, wanted) in enumerate((
                ('{"axes": {"X": {"curve": "%s"}, "Y": {"curve": "%s"}}}' % (digits, digits[::-1]), (digits, digits[::-1])),
                ('{"axes": {"X": {"frequency": 45}, "Y": {"curve": "%s"}}}' % digits, ("", digits)),
                ('{"axes": {"X": {"curve": "0G"}, "Y": {"curve": 5}}}', ("", "")), ('{"axes": [1]}', ("", "")),
                ('[]', ("", "")), ('{"axes"', ("", "")), ('{"axes": {"X": 7}}', ("", "")))):
            with open(path, "w") as file:
                file.write(text)
            os.utime(path, (number + 1, number + 1))
            status = self.checker.status()
            self.assertEqual((status["curve_x"], status["curve_y"]), wanted, text)
        with open(path, "w") as file:
            file.write('{"axes": {"X": {"curve": "%s"}}}' % digits)
        with mock.patch.object(check.json, "load", side_effect=AssertionError):
            os.utime(path, (7, 7))
            self.checker.status()               # not read again: the file has the same time
        os.remove(path)
        self.assertEqual(self.checker.status()["curve_x"], "")

    def phase(self):
        status = self.checker.status()      # one look: state and axis must belong together
        return status["state"], status["axis"]

    def move_by_hand(self):
        """On the screen's page "Move", with X and Y not homed. The head must go where the person wants."""
        before = len(self.marlin.sent())
        for text in ("G91", "G1 X-10 F3000", "G1 Y-10 F3000", "G90", "M400"):
            self.marlin.from_screen(text)
        self.wait(lambda: "M400" in self.marlin.sent()[before:])
        self.assertEqual(self.marlin.dangers, [])

    def test_good(self):
        self.assertEqual(self.checker.status(), {"state": "IDLE", "axis": "-", "percent": 0, "code": "", "text": "",
                                                 "x": None, "y": None, "curve_x": "", "curve_y": ""})
        self.assertEqual(self.checker.start()["state"], "HOMING")
        self.assertEqual(self.checker.start()["state"], "HOMING")       # a second START changes nothing
        seen = []
        while True:
            status = self.checker.status()
            if status["state"] in check.RESTING:
                break
            if not seen or seen[-1][:2] != (status["state"], status["axis"]):
                seen.append((status["state"], status["axis"], status["percent"]))
            time.sleep(0.01)
        self.assertEqual([s[:2] for s in seen], [
            ("HOMING", "X"), ("SHAKING", "X"), ("THINKING", "X"),
            ("HOMING", "Y"), ("SHAKING", "Y"), ("THINKING", "Y"), ("SAVING", "-")])
        self.assertEqual([s[2] for s in seen], sorted(s[2] for s in seen))
        status = self.finish()
        self.assertEqual((status["state"], status["percent"], status["x"], status["y"]), ("DONE", 100, 45.1, 38.2))
        self.assertEqual(self.marlin.stored, {"X": [45.1, 0.061], "Y": [38.2, 0.052]})
        self.assertTrue(self.marlin.stored_leveling)    # M495 had switched it off
        self.assertTrue(self.marlin.homed)
        self.assertEqual(self.sent("G28", "M420 S", "M593 ", "M500", "M104", "M140"), [
            "G28 X Y", "M420 S1", "M593 X F45.10 D0.061", "M593 Y F38.20 D0.052", "M500"])
        with open(self.checker.files.baseline) as file:
            self.assertEqual(file.read(), "XY")
        self.assertFalse(os.path.exists(self.checker.files.new))
        with mock.patch.object(check, "KEEP", -1.0):
            self.assertEqual(self.checker.status()["state"], "IDLE")
        for axis, begin, _ in self.marlin.sweeps:
            self.assertLess(abs(self.begun(axis) - begin), 0.1)
        # and now a quick check works
        self.behave()
        self.comm.startPrint()
        self.print_finished()
        self.assertEqual(len(self.marlin.sweeps), 4)

    def test_mesh_stays_off_if_it_was_off(self):
        self.marlin.leveling = False
        self.checker.start()
        self.assertEqual(self.finish()["state"], "DONE")
        self.assertFalse(self.marlin.stored_leveling)

    def test_bad_results_change_nothing(self):
        for axis, case, code in (("x", {"error": "NOSENSOR"}, "NOSENSOR"), ("y", {"error": "NOISY"}, "UNCLEAR"),
                                 ("y", {"verdict": "unclear"}, "UNCLEAR"), ("x", {"crash": "begin"}, "INTERNAL"),
                                 ("y", {"error": "LOST", "when": "result"}, "LOST")):
            with self.subTest(str(case)):
                self.setUp()
                self.behave(**dict(GOOD, **{axis: case}))
                self.checker.start()
                status = self.finish()
                self.assertEqual((status["state"], status["code"]), ("FAILED", code))
                self.assertIn("Nothing was changed", status["text"])
                self.unchanged()
                self.assertEqual(self.marlin.shaking(), "-")
                if self.marlin.sweeps:
                    self.assertFalse(self.marlin.homed)
                    self.move_by_hand()

    def test_again_but_weaker(self):
        self.behave(x=dict(GOOD["x"], **{"too strong": True}), y=GOOD["y"])
        self.checker.start()
        self.assertEqual(self.finish()["state"], "DONE")
        self.assertEqual([s[0] for s in self.marlin.sweeps], ["X", "X", "Y"])

    def test_old_baseline_survives_a_bad_run(self):
        self.have_baseline()
        self.behave(y={"verdict": "unclear"})
        self.checker.start()
        self.assertEqual(self.finish()["x"], SAVED["X"][0])
        with open(self.checker.files.baseline) as file:
            self.assertEqual(file.read(), "old")

    def test_a_value_only_for_now_is_not_saved_by_a_failure(self):
        """A quick check had set 43.2 for a while. The calibration cannot save, but its M500 may work all the same."""
        self.have_baseline()
        self.checker.files.store(SAVED, {"X": (43.2, 0.06)})
        self.marlin.shaping["X"] = [43.2, 0.06]
        self.marlin.broken.add("M500")
        self.checker.start()
        status = self.finish()
        self.assertEqual((status["state"], status["code"]), ("FAILED", "PRINTER"))
        self.assertEqual(self.marlin.stored, {"X": [40.0, 0.1], "Y": [35.0, 0.1]})

    def test_this_printer_is_no_simple_spring(self):
        self.behave(x=GOOD["x"], y=dict(GOOD["y"], simple=False))
        self.checker.start()
        status = self.finish()
        self.assertEqual((status["state"], status["code"], status["x"]), ("DONE", "NOQUICK", 45.1))
        self.assertIn("quick check", status["text"])

    def test_saving_fails(self):
        self.marlin.broken.add("M500")
        self.checker.start()
        status = self.finish()
        self.assertEqual((status["state"], status["code"]), ("FAILED", "PRINTER"))
        self.unchanged()

    def test_refused_at_once(self):
        def heater(): self.marlin.nozzle = 200.0
        def warm(): self.marlin.warm = 47.0
        def no_port(): os.remove(self.spi)
        for prepare, code in ((heater, "HOT"), (warm, "HOT"), (no_port, "NOSENSOR")):
            with self.subTest(code):
                self.setUp()
                prepare()
                self.checker.start()
                self.assertEqual(self.finish()["code"], code)
                self.assertEqual(self.marlin.sweeps, [])
        self.setUp()
        status = self.checker.start([(30.0, 0.0, 50.0), (30.0, 60.0, 45.0)])      # what OctoPrint knows already
        self.assertEqual((status["state"], status["code"]), ("FAILED", "HOT"))
        self.comm.close()
        status = self.checker.start()
        self.assertEqual((status["state"], status["code"]), ("FAILED", "PRINTER"))
        with mock.patch.object(check, "KEEP", -1.0):
            self.assertEqual(self.checker.status()["code"], "NOPRINTER")

    def test_refused_while_printing(self):
        self.have_baseline()
        self.comm.startPrint()
        for ready in (lambda: self.comm.isPrinting(), lambda: self.marlin.shaking() == "X"):
            self.wait(ready)
            status = self.checker.start()
            self.assertEqual((status["state"], status["code"]), ("FAILED", "PRINTING"))
        self.checker.stop()                 # is only for the full calibration
        self.print_finished()
        self.assertEqual(len(self.marlin.sweeps), 2)

    def at(self, moment):
        self.checker.start()
        axis = moment[-1]
        if moment.startswith("thinking"):
            self.wait(lambda: self.phase() == ("THINKING", axis))
            time.sleep(0.05)
        elif axis in "XY":                  # "homing X", "shaking Y"
            self.wait(lambda: self.sent("M495 " + axis))
            if moment.startswith("shaking"):
                self.wait(lambda: self.marlin.shaking() == axis)
        elif moment == "homing":
            self.wait(lambda: self.sent("M495 Y"))
        elif moment == "saving":
            self.wait(lambda: self.sent("M593 X"))
        else:
            self.wait(lambda: self.marlin.shaking() == "Y")
            time.sleep(0.05)

    def test_stop(self):
        for moment in ("homing", "shaking"):
            with self.subTest(moment):
                self.setUp()
                self.at(moment)
                self.checker.stop()
                self.assertEqual(self.finish()["state"], "STOPPED")
                self.unchanged()
                self.assertEqual(self.marlin.shaking(), "-")
                self.assertFalse(self.marlin.homed)

    def test_stop_comes_over_the_printer(self):
        """The wires between screen and Pi are dead. The screen does what freePrinter() in PageVibration.c does."""
        for moment, sweeps in (("homing X", 1), ("shaking X", 1), ("thinking X", 1),
                               ("homing Y", 2), ("shaking Y", 2), ("thinking Y", 2)):
            with self.subTest(moment):
                self.setUp()
                self.at(moment)
                for text in ("M118 P2 vibration-check stop", "M496", *check.TURN_BACK, "M84 X Y"):
                    self.marlin.from_screen(text)
                self.assertEqual(self.finish()["state"], "STOPPED")
                self.assertEqual(len(self.marlin.sweeps), sweeps)
                self.assertEqual(self.sent("G28", "M593 ", "M500"), [])
                self.assertEqual(self.marlin.shaking(), "-")
                self.unchanged()
                self.move_by_hand()

    def test_the_screen_prints_meanwhile(self):
        """It has given us up and prints from its USB stick. OctoPrint does not know. Hands off, in every phase."""
        for moment, sweeps, more in (("thinking X", 1, {}), ("thinking Y", 2, {}),
                                     ("thinking Y", 2, {"verdict": "unclear"})):
            with self.subTest(moment, **more):
                self.setUp()
                self.behave(x=GOOD["x"], y=dict(GOOD["y"], **more))
                self.at(moment)
                for text in ("M140 S60", "M104 S200"):
                    self.marlin.from_screen(text)
                self.wait(lambda: "M104 S200" in self.marlin.sent())
                begin = len(self.marlin.sent())
                status = self.finish()
                self.assertEqual(status["state"], "FAILED" if more else "STOPPED", status)
                self.assertEqual([text for text in self.marlin.sent()[begin:]       # questions and texts do no harm
                                  if text not in ("M105", "M495") and not text.startswith("M118")], [])
                self.assertEqual((self.marlin.nozzle, self.marlin.bed), (200, 60))
                self.assertEqual(len(self.marlin.sweeps), sweeps)
                self.unchanged()

    def test_the_screen_ends_the_shaking_itself(self):
        """With M496 on its own port. X would give a good value all the same, but Y must not begin."""
        self.checker.start()
        self.wait(lambda: self.marlin.shaking() == "X")
        self.marlin.from_screen("M496")
        self.marlin.from_screen("M84 X Y")
        status = self.finish()
        self.assertEqual(status["state"], "STOPPED")
        self.assertEqual(len(self.marlin.sweeps), 1)
        self.unchanged()

    def test_a_print_begins(self):
        """"Upload and print" during the calibration: first an orderly end, then the whole print."""
        for moment in ("homing", "shaking", "saving"):
            with self.subTest(moment):
                self.setUp()
                self.at(moment)
                self.comm.startPrint()
                self.print_finished()
                sent = self.marlin.sent()
                begin, lines = sent.index("M190 S60"), [t for t in FILE if t != check.MARKER]
                self.assertEqual([t for t in sent if t in lines][-len(lines):], lines)
                self.assertEqual(sent.count("M190 S60"), 1)
                if moment == "saving":
                    self.assertLess(sent.index("M500"), begin)
                    self.assertEqual(self.checker.status()["state"], "DONE")
                else:
                    self.assertLess(sent.index("M496"), sent.index("M84 X Y"))
                    self.assertLess(sent.index("M84 X Y"), begin)
                    self.assertEqual(self.checker.status()["state"], "STOPPED")

    def test_commands_of_others_wait_outside(self):
        self.at("shaking")
        for text in ("G28", "G1 X10", "M109 S200", "M84", "M500"):
            self.comm.sendCommand(text, tags={"source:api"})
        self.comm.sendCommand("M105", tags={"source:api"})
        self.assertEqual(self.finish()["state"], "DONE")
        for text in ("G28", "G1 X10", "M109 S200", "M84"):
            self.assertNotIn(text, self.marlin.sent())
        self.assertEqual(self.marlin.sent().count("M500"), 1)

    def test_the_connection_ends(self):
        self.at("shaking")
        self.comm.close()
        status = self.finish()
        self.assertIn(status["state"], ("STOPPED", "FAILED"))
        self.assertEqual(self.marlin.shaking(), "-")

    def test_shut_down(self):
        self.at("shaking")
        self.checker.shut_down()
        self.assertEqual(self.checker.status()["state"], "STOPPED")
        self.check_free()


class Plugin(Rig):
    """__init__.py, with small stand-ins for OctoPrint and Flask."""

    def load(self, allowed=True):
        return load_plugin(self.checker, self.folder, allowed)

    def test_api(self):
        module, plugin = self.load()
        self.assertTrue(plugin.is_api_protected())
        self.assertEqual(plugin.on_api_get(None)["state"], "IDLE")
        self.assertEqual(plugin.on_api_command("start", {})["state"], "HOMING")
        plugin.on_api_command("stop", {})
        self.wait(lambda: plugin.on_api_get(None)["state"] == "STOPPED")
        plugin._printer.get_current_temperatures.return_value["bed"] = {"actual": 58.0, "target": 0.0}
        self.assertEqual(plugin.on_api_command("start", {})["code"], "HOT")

    def test_not_for_everybody(self):
        _, plugin = self.load(allowed=False)
        with self.assertRaises(PermissionError):
            plugin.on_api_command("start", {})
        self.assertIsNone(self.checker._run)

    def test_hooks(self):
        module, plugin = self.load()
        hooks = module.__plugin_hooks__
        received, order = hooks["octoprint.comm.protocol.gcode.received"]
        self.assertEqual((received(self.comm, "ok\n"), order), ("ok\n", 1))
        queuing = hooks["octoprint.comm.protocol.gcode.queuing"]
        self.assertIsNone(queuing(self.comm, "queuing", "G28", None, "G28", subcode=None, tags={"source:file"}))
        script = hooks["octoprint.comm.protocol.scripts"]
        self.assertIsNone(script(self.comm, "gcode", "beforePrinterDisconnected"))
        self.assertEqual(queuing(self.comm, "queuing", check.MARKER, None, "M118", subcode=None,
                                 tags={"source:file"}), (None,))
        self.wait(lambda: self.checker._run is None)        # it is not printing, so the check ends at once
        self.checker.start()
        self.wait(lambda: self.marlin.shaking() == "X")
        self.assertIsNone(script(self.comm, "gcode", "afterPrintDone"))
        self.assertEqual(script(self.comm, "gcode", "beforePrinterDisconnected"),
                         (["M496", *check.TURN_BACK, "M84 X Y"], None))
        self.wait(lambda: self.checker._run is None)


if __name__ == "__main__":
    unittest.main()
