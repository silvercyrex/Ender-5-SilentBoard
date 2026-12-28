"""The quick check: a print must always go on, whatever happens (about a minute)."""

import os
import time
import unittest

from fake_marlin import FILE
from vibration_rig import SAVED, Rig, check


class Quick(Rig):
    def setUp(self):
        super().setUp()
        self.have_baseline()

    def print(self):
        self.comm.startPrint()
        self.print_finished()
        self.check_print()

    def check_print(self):
        """The whole file was printed, in order, except for the marker."""
        self.wait(lambda: FILE[-1] in self.marlin.sent())       # OctoPrint has sent it, but it may still be on its way
        sent = self.marlin.sent()
        self.assertNotIn(check.MARKER, sent)
        rest = iter(sent)
        for line in FILE:
            if line != check.MARKER:
                self.assertIn(line, rest)

    def test_same_changes_nothing(self):
        self.print()
        self.assertEqual([s[0] for s in self.marlin.sweeps], ["X", "Y"])
        self.assertEqual(self.sent("M593 ", "M500", "M104", "M140"), ["M104 S0", "M140 S0"])
        self.assertEqual(self.marlin.shaping["X"], [40.0, 0.1])
        self.assertEqual(self.told(), ["Vibration check, please wait", "Vibrations: all good"])
        # Motors off before the file goes on with its own homing
        sent = self.sent("M495 X", "M495 Y", "M84 X", "M109", "G28", "M420 S")
        self.assertEqual(sent, ["M109 S150", "M495 X A60 C2 F30 T60 O20 S", "M495 Y A60 C2 F30 T60 O20 S",
                                "M84 X Y", "G28", "M420 S1"])

    def test_start_time_is_right(self):
        """Never early, and late only by the few milliseconds that the threads need."""
        self.print()
        for axis, begin, _ in self.marlin.sweeps:
            self.assertGreaterEqual(self.begun(axis), begin - 0.001)
            self.assertLess(self.begun(axis) - begin, 0.1)

    def test_changed_is_set_live_and_goes_back_later(self):
        self.behave(x={"verdict": "changed", "frequency": 43.21, "damping": 0.055})
        self.print()
        self.assertEqual(self.marlin.shaping, {"X": [43.21, 0.055], "Y": [35.0, 0.1]})
        self.assertEqual(self.sent("M500"), [])
        self.assertIn("Vibrations: adjusted X", self.told())
        self.assertEqual(self.checker.status()["x"], 40.0)          # the saved one
        # The next print measures the same as the full calibration, or nothing clear: back to the saved value
        self.comm.close()
        self.marlin.commands.clear()
        self.behave(x={"verdict": "unclear"})
        self.connect()
        self.print()
        self.assertEqual(self.marlin.shaping["X"], [40.0, 0.1])
        self.assertIn("Unclear: do a full calibration", self.told())

    def again(self, **behaviour):
        """The next print, with a new connection."""
        self.comm.close()
        self.marlin.commands.clear()
        self.behave(**behaviour)
        self.connect()
        self.print()

    def test_a_value_only_for_now_got_into_the_printers_memory(self):
        self.behave(x={"verdict": "changed", "frequency": 45.5, "damping": 0.06})
        self.print()
        self.marlin.from_screen("M500")             # "Save" on the screen's Babystep page also stores M593
        self.wait(lambda: self.marlin.stored["X"] == [45.5, 0.06])
        self.again()                                # the belt is repaired: as in the calibration
        self.assertEqual(self.marlin.shaping["X"], [40.0, 0.1])
        self.marlin.shaping = {axis: list(v) for axis, v in self.marlin.stored.items()}     # off and on
        self.again()
        self.assertEqual(self.marlin.shaping["X"], [40.0, 0.1])
        self.assertEqual(self.told()[-1], "Vibrations: adjusted X")
        self.assertEqual(self.checker.status()["x"], 40.0)

    def test_values_from_somebody_else(self):
        """For example from measure_shaping.py. They stay, unless the measurement clearly says something else."""
        for value, verdict, after, message in (
                (50.0, "same", 40.0, "Vibrations: adjusted X"), (40.9, "same", 40.9, "Vibrations: all good"),
                (50.0, "unclear", 50.0, "Unclear: do a full calibration")):
            with self.subTest(value=value, verdict=verdict):
                self.setUp()
                self.behave(x={"verdict": verdict})
                self.marlin.shaping["X"] = [value, 0.1]
                self.print()
                self.assertEqual(self.marlin.shaping["X"], [after, 0.1])
                self.assertEqual(self.told()[-1], message)
                self.assertEqual(self.checker.files.values(), {"saved": SAVED, "live": {}})

    def test_one_axis_unclear(self):
        self.behave(x={"verdict": "unclear"}, y={"verdict": "changed", "frequency": 33.0})
        self.print()
        self.assertEqual(self.marlin.shaping, {"X": [40.0, 0.1], "Y": [33.0, 0.06]})
        self.assertEqual(self.told()[-1], "Vibrations: adjusted Y, X unclear")

    def test_a_calibration_would_not_help(self):
        self.behave(x={"verdict": "unclear", "again": False})
        self.print()
        self.assertEqual(self.told()[-1], "Vibrations: not sure, no change")

    def test_nothing_to_compare_or_no_sensor(self):
        def no_baseline(): os.remove(self.checker.files.baseline)
        def no_port(): os.remove(self.spi)
        def no_program(): self.checker.listener += "x"
        def no_python(): self.checker.python += "x"
        def no_values(): self.checker.files.store({}, {})
        def shaping_off(): self.marlin.shaping = {"X": [0.0, 0.1], "Y": [0.0, 0.1]}
        for prepare in (no_baseline, no_port, no_program, no_python, no_values, shaping_off):
            with self.subTest(prepare.__name__):
                self.setUp()
                prepare()
                self.print()
                self.assertEqual(self.marlin.sweeps, [])
                self.assertEqual(len([t for t in self.told() if "please" not in t]), 1)

    def test_the_listener_gives_up(self):
        for case in ({"error": "NOSENSOR"}, {"error": "NOBASELINE"}, {"crash": "ready"}, {"command": "M112"},
                     {"command": "M495 Y A60 S"}, {"error": "LOST", "when": "begin"}, {"crash": "begin"},
                     {"error": "UNCLEAR", "when": "result"}, {"frequency": 5}, {"damping": float("nan")},
                     {"junk": True}, {"verdict": "measured"}):
            with self.subTest(str(case)):
                self.setUp()
                self.behave(x=case)
                self.print()
                self.assertEqual(self.marlin.shaping, {"X": [40.0, 0.1], "Y": [35.0, 0.1]})
                self.assertNotIn("M112", self.marlin.sent())

    def test_the_listener_hangs(self):
        for moment in ("ready", "result"):
            with self.subTest(moment):
                self.setUp()
                self.behave(x={"hang": moment})
                self.addCleanup(setattr, check.Run, "READY", check.Run.READY)
                check.Run.READY = 1.0
                self.print()

    def test_the_check_takes_too_long(self):
        self.addCleanup(setattr, check.Run, "QUICK_LIMIT", check.Run.QUICK_LIMIT)
        check.Run.QUICK_LIMIT, self.marlin.HOMING = 1.5, 3.0
        self.print()
        self.assertIn("M496", self.marlin.sent())

    def test_marlin_does_not_start_or_the_ok_is_lost(self):
        for problem in ("no start", "lost ok"):
            with self.subTest(problem):
                self.setUp()
                self.marlin.broken.add(problem)
                self.comm.startPrint()
                if problem == "lost ok":        # OctoPrint then asks again after a while. Here: at once
                    self.wait(lambda: self.marlin.sweeps)
                    time.sleep(0.1)
                    self.marlin.broken.clear()
                    self.marlin.say("ok")
                self.print_finished()
                self.check_print()

    def test_a_value_is_not_taken(self):
        self.behave(x={"verdict": "changed", "frequency": 43.0})
        self.marlin.broken.add("M593")
        self.print()
        self.assertIn("M593 X F40.00 D0.100", self.marlin.sent())

    def test_an_error_in_the_plugin(self):
        self.checker.files.values = lambda: 1 / 0
        self.print()
        self.assertIn("Vibration check skipped", self.told())

    def test_octoprint_cannot_hold_the_job(self):
        self.comm.never_hold = True
        self.print()
        self.assertEqual(self.marlin.sweeps, [])

    # -- people --------------------------------------------------------------

    def at(self, moment):
        """Start a print and wait for a moment of the check."""
        self.comm.startPrint()
        if moment == "heating":
            self.wait(lambda: "M109 S150" in self.marlin.sent())
        elif moment == "homing":
            self.wait(lambda: self.sent("M495 X"))
        else:
            self.wait(lambda: self.marlin.shaking() == "X")
            time.sleep(0.05)

    def test_cancel(self):
        for moment in ("heating", "homing", "shaking"):
            with self.subTest(moment):
                self.setUp()
                self.at(moment)
                begin = time.monotonic()
                self.comm.cancelPrint()
                self.print_finished()
                self.assertLess(time.monotonic() - begin, 1.5)
                self.assertEqual(self.marlin.shaking(), "-")
                self.assertNotIn("G28", self.marlin.sent())
                sent = self.sent("M496", "M84 X Y", "G27", "M104 S0")
                if moment != "heating":     # still, then motors off, then OctoPrint's own script
                    self.assertEqual(sent, ["M496", "M84 X Y", "M104 S0", "G27 P2", "M84 X Y E"])
                self.assertEqual(self.marlin.nozzle, 0)

    def test_pause_and_resume(self):
        for moment in ("homing", "shaking"):
            with self.subTest(moment):
                self.setUp()
                self.at(moment)
                self.comm.setPause(True)
                self.wait(self.comm.isPaused)
                self.check_free()
                self.assertEqual(self.marlin.shaking(), "-")
                self.assertFalse(self.marlin.homed)         # so Marlin's parking refuses to move
                self.assertFalse(self.marlin.turned)        # but somebody may move the head by hand
                self.assertTrue(self.marlin.relative_e)     # as the file wants it
                self.comm.setPause(False)
                self.print_finished()
                self.check_print()
                self.assertEqual(len(self.marlin.sweeps), 1)

    def test_pause_when_octoprint_misses_the_ok(self):
        self.comm.race = True
        self.at("shaking")
        self.comm.setPause(True)
        self.wait(self.comm.isPaused)
        self.assertFalse(self.comm.race)

    def test_the_screen_ends_the_shaking_itself(self):
        self.at("shaking")
        self.marlin.from_screen("M496")
        self.print_finished()
        self.check_print()
        self.assertEqual(len(self.marlin.sweeps), 1)
        self.assertEqual(self.marlin.shaping, {"X": [40.0, 0.1], "Y": [35.0, 0.1]})
        self.assertIn("Vibration check stopped", self.told())

    def test_the_connection_ends(self):
        self.at("shaking")
        self.comm.close()                   # somebody presses Disconnect
        self.wait(lambda: self.checker._run is None)
        self.wait(lambda: "M84 X Y" in self.marlin.sent())
        self.assertEqual(self.marlin.shaking(), "-")
        self.assertFalse(self.comm.job_on_hold)

    def test_the_printer_dies(self):
        for how in ("Error:Printer halted. kill() called!", "start", None):
            with self.subTest(how):
                self.setUp()
                self.at("shaking")
                if how:
                    self.marlin.say(how)
                else:
                    self.marlin.broken.add("silent")
                self.wait(lambda: self.checker._run is None)
                self.assertFalse(self.comm.job_on_hold)

    def test_only_the_line_of_a_file_counts(self):
        self.comm.sendCommand(check.MARKER)
        time.sleep(0.3)
        self.assertIn(check.MARKER, self.marlin.sent())     # typed by somebody: just a text
        self.assertIsNone(self.checker._run)
        self.assertTrue(check.is_marker("M118  vibration-check quick "))
        for text in ("M118 vibration-check", "M118 vibration-check quicker", "M118 E1 vibration-check quick"):
            self.assertFalse(check.is_marker(text))


if __name__ == "__main__":
    unittest.main()
