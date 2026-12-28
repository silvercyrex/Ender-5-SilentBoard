"""The words of the vibration calibration between the screen, the service and OctoPrint's plugin."""

import unittest

from fakes import Rig, pw


class Shape(unittest.TestCase):
    def setUp(self):
        self.rig = Rig()
        self.octoprint = self.rig.octoprint

    def ask(self, text="SHAPE"):
        lines = self.rig.ask(text)
        self.assertEqual(len(lines), 1, lines)
        return lines[0]

    def answer(self, status=200, **data):
        self.octoprint.reply = status, data

    def test_a_calibration(self):
        self.assertEqual(self.ask(), "SHAPE IDLE - 0 0 0 -")
        self.assertEqual(self.ask("SHAPE START"), "SHAPE HOMING X 0 0 0 -")
        self.rig.clock.sleep(6)
        self.assertEqual(self.ask(), "SHAPE SHAKING X 25 0 0 -")
        self.rig.clock.sleep(30)
        self.assertEqual(self.ask(), "SHAPE DONE - 100 451 382 -")
        self.ask("SHAPE START")
        self.assertEqual(self.ask("SHAPE STOP"), "SHAPE STOPPED - 0 451 382 -")

    def test_cannot_be_used(self):
        for reply, code in (((0, {}), "NOOCTO"), ((503, {}), "NOOCTO"), ((403, {}), "NOOCTO"), ((500, {}), "NOOCTO"),
                            ((404, {}), "NOPLUGIN"), ((200, {}), "NOPLUGIN"),
                            (pw.OctoPrintError("timeout"), "NOOCTO")):
            self.octoprint.reply = reply
            self.assertEqual(self.ask(), "SHAPE NONE - 0 0 0 " + code)
        self.answer(400)
        self.assertEqual(self.ask("SHAPE START"), "SHAPE FAILED - 0 0 0 NOPLUGIN")
        self.answer(0)
        self.assertEqual(self.ask("SHAPE START"), "SHAPE NONE - 0 0 0 NOOCTO")
        self.answer(state="NONE", axis="-", percent=0, x=45.1, y=None, code="NOPRINTER")
        self.assertEqual(self.ask(), "SHAPE NONE - 0 451 0 NOPRINTER")

    def test_strange_data_never_breaks_the_line(self):
        self.answer(state="SHAKING", axis="X Y", percent=1000, x="45", y=-3, code="a*b\n")
        self.assertEqual(self.ask(), "SHAPE SHAKING - 0 0 0 -")
        self.answer(state="SHAKING", axis=["X"], percent=float("nan"), x=float("inf"), y=45.06, code=5)
        self.assertEqual(self.ask(), "SHAPE SHAKING - 0 0 451 -")

    def test_a_slow_octoprint(self):
        """While it calculates, one answer may be late. The screen must not see a wrong end."""
        self.ask("SHAPE START")
        self.octoprint.reply = pw.OctoPrintError("timeout")
        self.rig.clock.sleep(5)
        self.assertEqual(self.ask(), "SHAPE HOMING X 0 0 0 -")
        self.rig.clock.sleep(6)
        self.assertEqual(self.ask(), "SHAPE NONE - 0 0 0 NOOCTO")

    def test_not_while_the_screen_prints(self):
        self.rig.say("BUSY")
        self.assertEqual(self.ask("SHAPE START"), "SHAPE FAILED - 0 0 0 PRINTING")
        self.assertIsNone(self.octoprint.plugin.begun)
        self.assertEqual(self.ask(), "SHAPE FAILED - 0 0 0 PRINTING")      # so that somebody can read it
        self.rig.clock.sleep(61)
        self.assertEqual(self.ask(), "SHAPE IDLE - 0 0 0 -")
        self.rig.say("BUSY")
        self.ask("SHAPE START")
        self.rig.say("FREE")
        self.assertEqual(self.ask("SHAPE START"), "SHAPE HOMING X 0 0 0 -")

    def test_many_questions_get_one_answer(self):
        for _ in range(5):
            self.rig.say("SHAPE")
        self.assertEqual(len(self.rig.ask("SHAPE")), 1)

    def test_no_power_off_during_a_calibration(self):
        self.ask("SHAPE START")
        self.assertEqual(self.power_off(), ["STATE BUSY"])
        self.octoprint.reply = pw.OctoPrintError("timeout")         # not known, so better not
        self.assertEqual(self.power_off(), ["STATE BUSY"])
        self.octoprint.reply = None
        self.ask("SHAPE STOP")
        self.assertEqual(self.power_off(), ["STATE BYE"])
        self.assertEqual(self.rig.power, ["off"])

    def power_off(self):
        self.rig.service._power_off()       # without its thread
        return self.rig.port.take()


if __name__ == "__main__":
    unittest.main()
