"""The whole program with a pretend printer, sensor and user. Time is pretend too."""

import contextlib
import io
import os
import shutil
import tempfile
import unittest
import unittest.mock
import xml.dom.minidom

from support import FakeClock, FakeSensor

import measure_shaping
from printer import OctoPrint, OctoPrintError, PrinterError
from simulation import FakeMarlin, Mode


class FakeOctoPrint(OctoPrint):
    """The real logic, with a pretend web answer."""

    def __init__(self, clock, text="Operational", key="secret"):
        self.clock, self.text, self._key = clock, text, key
        self.disconnected = False
        self.posts = []

    def request(self, method, body=None, timeout=15.0):
        if self.text is None:
            return 0, {}
        if method == "GET":
            return 200, {"current": {"state": self.text}, "options": {
                "connectors": [], "preferredConnector": {"connector": "serial", "parameters": {"port": "x"}}}}
        self.posts.append(body)
        self.text = {"disconnect": "Offline", "connect": "Operational"}[body["command"]]
        return 204, {}


class FakeSystem:
    def __init__(self, case, answers=("yes", "yes"), octoprint="Operational", **sensor):
        self.clock = FakeClock()
        self.sensor = FakeSensor(self.clock, **sensor)
        self.marlin = FakeMarlin(self.clock, self.sensor)
        self.web = FakeOctoPrint(self.clock, octoprint)
        self.answers, self.questions, self.text = list(answers), [], []
        self.users, self.flag, self.hurried = [], False, False
        self.handler = None
        self.at_question = {}
        self.port_closed = 0
        real_close = self.marlin.close

        def close():
            self.port_closed += 1
            real_close()
        self.marlin.close = close

    def say(self, text=""):
        self.text.append(text)

    def ask(self, question, idle=None):
        self.say(question)
        self.questions.append(question)
        action = self.at_question.get(len(self.questions))
        if action:
            action()
        if idle:
            idle()
        self.clock.sleep(5)
        return self.answers.pop(0) if self.answers else ""

    def open_bus(self, args):
        return self.sensor

    def open_port(self, path):
        return self.marlin

    def find_port(self):
        return "/dev/serial/by-id/fake"

    def users_of(self, path):
        return self.users.pop(0) if self.users else []

    def octoprint(self, args):
        return self.web

    def screen_prints(self):
        return self.flag

    def hurry(self, on):
        self.hurried = on

    def on_signal(self, handler):
        self.handler = handler

    @property
    def all(self):
        return "\n".join(self.text)


class Case(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.folder, True)

    def go(self, system, *options):
        code = measure_shaping.main(["--out", self.folder, "--to", "60", *options], system)
        self.assertFalse(system.hurried)
        return code

    def files(self):
        return sorted(name for _, _, names in os.walk(self.folder) for name in names)

    def assertSafe(self, system):
        """The printer stands still, everything is off, and OctoPrint has its printer back."""
        marlin = system.marlin
        marlin.advance()
        system.clock.sleep(100)
        marlin.advance()
        self.assertIsNone(marlin.testing)
        self.assertEqual(marlin.targets, {"T": 0.0, "B": 0.0})
        self.assertTrue(marlin.homed_after_test or not marlin.motors)
        self.assertEqual(system.web.text, "Operational")
        self.assertEqual(system.port_closed, 1 if marlin.commands else 0)
        if marlin.dead:
            self.assertNotIn("connected to the printer again", system.all)
            self.assertIn("Switch the printer off and on. Then press Connect", system.all)
        elif system.web.posts:
            self.assertIn("OctoPrint is connected to the printer again", system.all)


class Works(Case):
    def test_both_axes(self):
        system = FakeSystem(self)
        self.assertEqual(self.go(system), 0, system.all)
        x, y = system.marlin.saved["X"], system.marlin.saved["Y"]
        self.assertAlmostEqual(x[0], 45, delta=0.25)
        self.assertAlmostEqual(x[1], 0.06, delta=0.006)
        self.assertAlmostEqual(y[0], 32, delta=0.2)
        self.assertAlmostEqual(y[1], 0.08, delta=0.008)
        self.assertSafe(system)
        self.assertTrue(system.marlin.leveling)
        self.assertEqual(system.web.posts[-1], {"command": "connect", "connector": "serial",
                                                "parameters": {"port": "x"}})
        self.assertEqual(self.files(), ["X.csv.gz", "Y.csv.gz", "printer.log", "result.svg"])
        # Nothing moves before the user has typed yes
        commands = system.marlin.commands
        first = next(i for i, c in enumerate(commands) if c.startswith(("M495 ", "G")))
        self.assertIn("M105", commands[first - 1])
        # The chart is valid, and the raw data gives the same result again
        for folder, _, names in os.walk(self.folder):
            for name in names:
                path = os.path.join(folder, name)
                if name == "result.svg":
                    xml.dom.minidom.parse(path)
                if name == "X.csv.gz":
                    again = []
                    with contextlib.redirect_stdout(io.StringIO()) as out:
                        self.assertEqual(measure_shaping.main(["--replay", path]), 0)
                    again = out.getvalue()
                    self.assertIn("ringing at %.2f Hz" % x[0], again)

    def test_noisy_serial_lines(self):
        system = FakeSystem(self)
        system.marlin.noise = True
        system.marlin.reports = 0.7
        self.assertEqual(self.go(system, "--axes", "X"), 0, system.all)
        self.assertAlmostEqual(system.marlin.saved["X"][0], 45, delta=0.25)
        self.assertEqual(system.marlin.saved["Y"], [0.0, 0.15])
        self.assertSafe(system)

    def test_answer_no_changes_nothing(self):
        system = FakeSystem(self, answers=("yes", "no"))
        system.marlin.shaper["X"] = [50.0, 0.1]
        self.assertEqual(self.go(system, "--axes", "X"), 0)
        self.assertIsNone(system.marlin.saved)
        self.assertEqual(system.marlin.shaper["X"], [50.0, 0.1])
        self.assertIn("now set: 50.00 Hz", system.all)
        self.assertSafe(system)

    def test_only_the_good_axis_is_offered(self):
        system = FakeSystem(self)
        system.marlin.modes["Y"] = lambda: [Mode(25, 0.05, 0.6), Mode(48, 0.05, 0.6)]
        self.assertEqual(self.go(system), 0)
        self.assertEqual(system.marlin.saved["Y"], [0.0, 0.15])
        self.assertAlmostEqual(system.marlin.saved["X"][0], 45, delta=0.25)
        self.assertIn("Y: NO usable result", system.all)

    def test_sensor_that_sees_both_axes_in_one_direction(self):
        system = FakeSystem(self)
        system.marlin.directions["Y"] = system.marlin.directions["X"]
        self.assertEqual(self.go(system), 2)
        self.assertIn("instead of 90", system.all)
        self.assertIsNone(system.marlin.saved)

    def test_check_sensor_does_not_touch_the_printer(self):
        system = FakeSystem(self, octoprint="Printing")
        self.assertEqual(self.go(system, "--check-sensor"), 0)
        self.assertEqual((system.marlin.commands, system.web.posts, self.files()), ([], [], []))


class NotStarted(Case):
    """Everything that must stop the program before the printer moves."""

    def refused(self, words, system):
        self.assertEqual(self.go(system), 1)
        self.assertIn(words, system.all)
        self.assertFalse([c for c in system.marlin.commands if c.startswith(("M495 ", "G"))])
        return system

    def test_sensor_problems_come_first(self):
        for words, settings in (("no sensor found", {"chip": "none"}), ("LIS3DH", {"chip": "lis3dh"}),
                                ("about 1 g", {"gravity": (0, 0, 0)})):
            system = self.refused(words, FakeSystem(self, **settings))
            self.assertEqual(system.web.posts, [])      # OctoPrint was not disturbed

    def test_somebody_prints(self):
        for text in ("Printing", "Paused", "Pausing", "Printing from SD"):
            self.assertEqual(self.refused("OctoPrint is printing", FakeSystem(self, octoprint=text)).web.posts, [])
        system = FakeSystem(self)
        system.flag = True
        self.assertEqual(self.refused("touch screen is printing", system).web.posts, [])

    def test_heaters(self):
        system = FakeSystem(self)
        system.marlin.targets["B"] = 60.0
        self.refused("bed is switched on", system)
        self.assertEqual(system.marlin.targets["B"], 60.0)      # not our business
        system = FakeSystem(self, answers=("no",))
        system.marlin.now_temp["T"] = 120.0
        self.refused("cool down", system)
        system = FakeSystem(self)
        system.at_question[1] = lambda: system.marlin.targets.update(T=200.0)
        self.refused("meanwhile", system)

    def test_user_does_not_type_yes(self):
        for answer in ("", "y", "YES!", "no"):
            system = self.refused("nothing was moved", FakeSystem(self, answers=(answer,)))
            self.assertSafe(system)

    def test_firmware_without_m495(self):
        system = FakeSystem(self)
        system.marlin.knows_m495 = False
        self.assertSafe(self.refused("does not know M495", system))

    def test_printer_is_off_or_silent(self):
        system = FakeSystem(self)
        system.marlin.mute = True
        self.refused("does not answer", system)
        self.assertEqual(system.web.text, "Operational")
        system = FakeSystem(self)
        system.marlin.gone = True
        self.refused("is gone", system)
        self.assertEqual(system.web.text, "Operational")

    def test_port_in_use(self):
        system = FakeSystem(self, octoprint="Operational", answers=("",))
        system.web._key = ""
        system.users = [["python (12)"], ["python (12)"]]
        self.refused("still in use", system)
        self.assertEqual(system.web.posts, [])

    def test_without_a_key_the_user_disconnects(self):
        system = FakeSystem(self, answers=("", "no"))
        system.web._key = ""
        system.users = [["python (12)"]]
        self.refused("nothing was moved", system)
        self.assertIn("press Disconnect", system.all)
        self.assertIn("Press Connect on OctoPrint's page now", system.all)

    def test_octoprint_offline_before_stays_offline(self):
        system = self.refused("nothing was moved", FakeSystem(self, answers=("no",), octoprint="Offline"))
        self.assertEqual(system.web.posts, [])


class Stopped(Case):
    """Trouble at every stage. In the end the printer stands still."""

    def interrupt_at(self, system, seconds):
        system.clock.at(system.clock.now() + seconds, lambda: system.handler())

    def test_ctrl_c_at_any_moment(self):
        # 0-3 s sensor test, 3 s printer check, 8 s question, 8-48 s homing, 48-108 s shaking, then homing
        for seconds in (0.01, 1.0, 3.05, 3.2, 9.0, 30.0, 47.9, 48.4, 48.6, 49.0, 60.0, 90.0, 107.0, 108.7, 109.5,
                        115.0, 121.0):
            with self.subTest(seconds=seconds):
                system = FakeSystem(self)
                self.interrupt_at(system, seconds)
                self.assertEqual(self.go(system, "--axes", "X"), 1, system.all)
                self.assertIn("STOPPED: interrupted", system.all)
                self.assertSafe(system)
                self.assertIsNone(system.marlin.saved)

    def test_ctrl_c_while_setting_puts_old_values_back(self):
        system = FakeSystem(self)
        system.marlin.shaper["X"] = [50.0, 0.1]
        original = system.marlin.run

        def run(line):
            original(line)
            if line.startswith("M593 X F4"):
                system.clock.alarms.append((system.clock.now(), system.handler))
        system.marlin.run = run
        self.assertEqual(self.go(system, "--axes", "X"), 1)
        self.assertEqual(system.marlin.shaper["X"], [50.0, 0.1])
        self.assertIsNone(system.marlin.saved)
        self.assertSafe(system)

    def test_trouble_after_m500_puts_the_old_values_into_the_eeprom_too(self):
        for trouble in ("ctrl-c", "answer late", "answer lost"):
            with self.subTest(trouble=trouble):
                system = FakeSystem(self)
                marlin = system.marlin
                marlin.shaper["X"] = [50.0, 0.1]
                original, count = marlin.run, []

                def run(line):
                    if line == "M500" and not count:
                        count.append(line)
                        if trouble == "ctrl-c":
                            original(line)
                            system.clock.alarms.append((system.clock.now(), system.handler))
                        else:
                            marlin.saved = {axis: list(v) for axis, v in marlin.shaper.items()}
                            if trouble == "answer late":
                                marlin.say("echo:Settings Stored (1021 bytes; crc 12345)", "ok", delay=15.5)
                    else:
                        original(line)
                marlin.run = run
                self.assertEqual(self.go(system, "--axes", "X"), 1, system.all)
                self.assertEqual(marlin.shaper["X"], [50.0, 0.1])
                self.assertEqual(marlin.saved["X"], [50.0, 0.1])
                self.assertIn("The old values are set and saved again", system.all)
                self.assertSafe(system)

    def test_old_values_cannot_be_put_back(self):
        system = FakeSystem(self)
        original = system.marlin.run

        def run(line):
            original(line)
            if line == "M500":
                system.marlin.mute = True
                system.marlin.out.clear()
        system.marlin.run = run
        self.assertEqual(self.go(system, "--axes", "X"), 1)
        self.assertIn("may be set and stored", system.all)
        self.assertIn("M593 F0, then M500", system.all)

    def test_unexpected_error_while_shaking(self):
        for error in (MemoryError, RuntimeError, ValueError):
            with self.subTest(error=error):
                system = FakeSystem(self)
                original = system.sensor.exchange

                def exchange(*messages):
                    if system.clock.now() > 1070:       # from now on for ever, also while cleaning up
                        raise error("x")
                    return original(*messages)
                system.sensor.exchange = exchange
                with self.assertRaises(error):
                    self.go(system)
                self.assertFalse(system.hurried)
                self.assertIn("M496", system.marlin.commands)
                self.assertLess(system.clock.now(), 1080)
                self.assertIn("unexpected error (%s)" % error.__name__, system.all)
                self.assertSafe(system)

    def test_unexpected_error_while_stopping(self):
        system = FakeSystem(self)
        self.interrupt_at(system, 60.0)
        real = measure_shaping.Printer.stop_shaking
        self.addCleanup(setattr, measure_shaping.Printer, "stop_shaking", real)

        def broken(printer):
            raise MemoryError
        measure_shaping.Printer.stop_shaking = broken
        self.assertEqual(self.go(system), 1)
        self.assertTrue(system.marlin.dead)             # M112 as the last resort
        self.assertSafe(system)

    def test_ctrl_c_right_after_another_problem(self):
        system = FakeSystem(self)
        system.clock.at(1070, lambda: setattr(system.sensor, "unplugged", True))
        real = measure_shaping.Measurement.finish_early
        self.addCleanup(setattr, measure_shaping.Measurement, "finish_early", real)

        def finish_early(measurement, reason):
            measurement.interrupt()                     # before the first line of the real one
        measure_shaping.Measurement.finish_early = finish_early
        with self.assertRaises(measure_shaping.Interrupted):
            self.go(system)
        self.assertIn("M496", system.marlin.commands)
        self.assertSafe(system)

    def test_sd_card_full(self):
        class Full:
            def write(self, text):
                raise OSError(28, "No space left on device")
            close = flush = lambda self: (_ for _ in ()).throw(OSError(28, "No space left on device"))

        # One Ctrl+C must stop the shaking, two must reach Marlin as M112, although the log cannot be written
        for presses in (1, 2):
            system = FakeSystem(self)
            made = []
            real = measure_shaping.Measurement.make_folder

            def make_folder(measurement):
                real(measurement)
                measurement.log.close()
                measurement.log = Full()
                made.append(measurement)
            with unittest.mock.patch.object(measure_shaping.Measurement, "make_folder", make_folder):
                self.interrupt_at(system, 60.0 if presses == 1 else 20.0)
                if presses == 2:
                    self.interrupt_at(system, 25.0)
                self.assertEqual(self.go(system), 1)
            self.assertTrue(made)
            self.assertIn("M496", system.marlin.commands)
            self.assertEqual(system.marlin.dead, presses == 2)
            self.assertSafe(system)

    def test_twice_ctrl_c_is_an_emergency_stop(self):
        system = FakeSystem(self)
        self.interrupt_at(system, 20.0)         # homing cannot be stopped by M496
        self.interrupt_at(system, 25.0)
        self.assertEqual(self.go(system), 1)
        self.assertTrue(system.marlin.dead)
        self.assertLess(system.clock.now(), 1000 + 30)
        self.assertIn("Switch it off and on", system.all)
        self.assertSafe(system)

    def test_sensor_dies_while_shaking(self):
        for change in ({"unplugged": True}, {"unplugged": True, "idle_level": 0xFF}):
            system = FakeSystem(self)
            system.clock.at(1070, lambda: system.sensor.__dict__.update(change))
            self.assertEqual(self.go(system), 1)
            self.assertIn("M496", system.marlin.commands)
            self.assertLess(system.clock.now(), 1075)
            self.assertSafe(system)

    def test_sensor_dies_while_homing(self):
        system = FakeSystem(self)
        system.clock.at(1020, lambda: setattr(system.sensor, "unplugged", True))
        self.assertEqual(self.go(system), 1)
        self.assertSafe(system)

    def test_m496_does_not_work(self):
        system = FakeSystem(self)
        system.marlin.ignore = {"M496"}
        self.interrupt_at(system, 60.0)
        self.assertEqual(self.go(system), 1)
        self.assertFalse(system.marlin.motors)
        self.assertIn("so the head stands still", system.all)

    def test_nothing_but_m112_works(self):
        system = FakeSystem(self)
        system.marlin.ignore = {"M496", "M84"}
        self.interrupt_at(system, 60.0)
        self.assertEqual(self.go(system), 1)
        self.assertTrue(system.marlin.dead)
        self.assertSafe(system)

    def test_usb_cable_falls_out(self):
        system = FakeSystem(self)
        system.clock.at(1070, lambda: setattr(system.marlin, "gone", True))
        self.assertEqual(self.go(system), 1)
        self.assertIn("ends by itself after", system.all)
        self.assertEqual(system.web.text, "Operational")

    def test_marlin_crashes_or_stops(self):
        system = FakeSystem(self)
        system.clock.at(1070, lambda: system.marlin.say("start"))
        self.assertEqual(self.go(system), 1)
        self.assertIn("restarted by itself", system.all)
        system = FakeSystem(self)
        system.clock.at(1020, lambda: system.marlin.say("Error:Printer halted. kill() called!"))
        self.assertEqual(self.go(system), 1)
        self.assertIn("stopped with an error", system.all)

    def test_marlin_goes_silent_while_shaking(self):
        system = FakeSystem(self)
        system.clock.at(1049.5, lambda: setattr(system.marlin, "mute", True))
        self.assertEqual(self.go(system), 1)
        self.assertIn("M112", system.marlin.commands)

    def test_test_does_not_start(self):
        system = FakeSystem(self)
        system.marlin.start_fails = True
        self.assertEqual(self.go(system), 1)
        self.assertIn("did not start the test", system.all)
        self.assertSafe(system)

    def test_octoprint_refuses(self):
        system = FakeSystem(self)

        def refuse(method, body=None, timeout=15.0):
            return (200, {"current": {"state": "Operational"}}) if method == "GET" else (409, {})
        system.web.request = refuse
        self.assertEqual(self.go(system), 1)
        self.assertIn("refused to disconnect", system.all)
        self.assertEqual(system.marlin.commands, [])

    def test_octoprint_does_not_come_back(self):
        system = FakeSystem(self, answers=("no",))
        real = system.web.request

        def request(method, body=None, timeout=15.0):
            if body and body["command"] == "connect":
                raise OctoPrintError("no answer")
            return real(method, body, timeout)
        system.web.request = request
        self.assertEqual(self.go(system), 1)
        self.assertIn("Press Connect on its page", system.all)

    def test_octoprint_says_yes_but_does_not_connect(self):
        for later, words in (("Offline after error", "could not be connected again"),
                             ("Opening serial connection", "could not be connected again")):
            system = FakeSystem(self, answers=("no",))
            real = system.web.request

            def request(method, body=None, timeout=15.0):
                reply = real(method, body, timeout)
                if body and body["command"] == "connect":
                    system.web.text = later
                return reply
            system.web.request = request
            self.assertEqual(self.go(system), 1)
            self.assertIn(words, system.all)
            self.assertNotIn("OctoPrint is connected", system.all)

    def test_octoprint_needs_some_seconds_to_connect(self):
        system = FakeSystem(self, answers=("no",))
        real = system.web.request

        def request(method, body=None, timeout=15.0):
            reply = real(method, body, timeout)
            if body and body["command"] == "connect":
                system.web.text = "Detecting serial connection"
                system.clock.at(system.clock.now() + 8, lambda: setattr(system.web, "text", "Operational"))
            return reply
        system.web.request = request
        self.assertEqual(self.go(system), 1)
        self.assertSafe(system)


class Values(unittest.TestCase):
    def test_marlin_must_confirm_the_values(self):
        from printer import Printer
        clock = FakeClock()
        marlin = FakeMarlin(clock)
        printer = Printer(marlin, clock)
        printer.connect()
        printer.set_shaping("X", 45.12, 0.061)
        self.assertEqual(printer.shaping()["X"], (45.12, 0.061))
        original = marlin.run
        marlin.run = lambda line: original(line if not line.startswith("M593 X F") else "M593 X F0 D0.1")
        with self.assertRaises(PrinterError):
            printer.set_shaping("X", 50, 0.05)


if __name__ == "__main__":
    unittest.main()
