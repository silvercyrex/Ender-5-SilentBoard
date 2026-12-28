"""listener.py as OctoPrint's plugin sees it: a child process with lines of text. The sensor is a pretend one."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest

import support

import listener
from test_quick import base_for

FILE = os.path.abspath(listener.__file__)
# Change something in the program first, then start it like the real one
CHANGED = """
import sys, os, types
sys.path.insert(0, %r)
sys.argv = ["listener.py"] + sys.argv[1:]
import listener
%s
listener.main()
"""


class Child:
    """The listener as a child process."""

    def __init__(self, folder, mode, axis="X", change=None, wish=(), **more):
        self.baseline = os.path.join(folder, "baseline.json")
        environment = dict(os.environ, VIBRATION_CHECK_PRETEND=json.dumps({"speed": 25, **dict(wish or ())}))
        if wish is None:
            del environment["VIBRATION_CHECK_PRETEND"]
        program = [FILE] if change is None else ["-c", CHANGED % (os.path.dirname(FILE), change)]
        self.process = subprocess.Popen(
            [sys.executable, "-I", "-B", *program, "--mode", mode, "--axis", axis, "--steps-per-mm", "80.00",
             "--baseline", self.baseline], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", env=environment, **more)
        self.guard = threading.Timer(60, self.process.kill)
        self.guard.start()

    def next(self):
        line = self.process.stdout.readline()
        return json.loads(line) if line else None

    def tell(self, text):
        self.process.stdin.write(text + "\n")
        self.process.stdin.flush()

    def begin(self):
        """Wait until it is ready, then say that the shaking began."""
        ready = self.next()
        assert ready["event"] == "ready", ready
        time.sleep(0.1)
        self.tell("begin %.6f" % time.monotonic())
        return ready

    def end(self):
        """Wait for its end. Return (seconds, what it still said, error text)."""
        begin = time.monotonic()
        out = self.process.stdout.read()
        self.process.wait()
        took = time.monotonic() - begin
        errors = self.process.stderr.read()
        self.guard.cancel()
        for pipe in (self.process.stdin, self.process.stdout, self.process.stderr):
            try:
                pipe.close()
            except OSError:
                pass
        return took, [json.loads(line) for line in out.splitlines()], errors


class Case(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.folder, True)

    def store(self, **axes):
        with open(os.path.join(self.folder, "baseline.json"), "w") as file:
            json.dump({"version": 1, "axes": axes}, file)

    def all(self, *args, begin=True, **more):
        """One complete run. Return everything it said."""
        child = Child(self.folder, *args, **more)
        first = [child.begin()] if begin else []
        _, said, errors = child.end()
        self.assertEqual(errors, "")
        return first + said

    def error(self, code, words, said):
        self.assertEqual((said[-1]["event"], said[-1]["code"]), ("error", code), said)
        self.assertIn(words, said[-1]["text"])
        self.assertRegex(said[-1]["text"], r"\A[A-Z0-9/].*[.?]\Z")


class Works(Case):
    def test_calibration_of_both_axes_then_checks(self):
        new = os.path.join(self.folder, "baseline.json.new")
        for axis, frequency in (("X", 45), ("Y", 32)):
            ready, recorded, result = self.all("full", axis, wish={"X": {"frequency": 45}, "Y": {"frequency": 32}})
            self.assertEqual(ready, {"event": "ready", "command": "M495 %s A60 C2 F15 T120 O30 S" % axis,
                                     "duration": 89.98, "rate": 3200, "pretend": True})
            self.assertEqual(recorded, {"event": "recorded"})
            self.assertEqual([result[name] for name in ("event", "ok", "verdict", "note")],
                             ["result", True, "measured", ""])
            self.assertIs(result["simple"], True)
            self.assertLess(abs(result["late"]), 0.05)
            self.assertAlmostEqual(result["frequency"], frequency, delta=0.2)
            self.assertAlmostEqual(result["damping"], 0.06, delta=0.003)
        with open(new) as file:
            self.assertEqual(sorted(json.load(file)["axes"]), ["X", "Y"])
        self.assertEqual(os.listdir(self.folder), ["baseline.json.new"])     # no leftovers, and not yet the real one
        os.replace(new, new[:-4])
        for axis, frequency, verdict in (("X", 45.5, "same"), ("Y", 34.5, "changed"), ("X", 56, "unclear")):
            with self.subTest(axis=axis, frequency=frequency):
                ready, _, result = self.all("quick", axis, wish={"frequency": frequency})
                self.assertRegex(ready["command"], r"\AM495 %s A60 C2 F[\d.]+ T[\d.]+ O20 S\Z" % axis)
                self.assertLess(ready["duration"], 25)
                self.assertEqual((result["verdict"], result["ok"]), (verdict, verdict != "unclear"))
                self.assertAlmostEqual(result["frequency"], 0 if verdict == "unclear" else frequency, delta=0.2)
                self.assertEqual(bool(result["note"]), verdict == "unclear")
                self.assertIsInstance(result["again"], bool)
                self.assertLess(abs(result["late"]), 0.05)

    def test_long_homing(self):
        # Before the start the oldest samples are thrown away again and again
        self.store(X=base_for())
        child = Child(self.folder, "quick", wish={"frequency": 47})
        child.next()
        time.sleep(2.5)         # more than a minute for the listener
        child.tell("what is this\nbegin\nbegin now")            # ignored
        child.tell("begin %.6f" % (time.monotonic() - 0.002))
        said = child.end()[1]
        self.assertEqual(said[-1]["verdict"], "changed", said)
        self.assertAlmostEqual(said[-1]["frequency"], 47, delta=0.2)


class Trouble(Case):
    def test_no_usable_baseline(self):
        path = os.path.join(self.folder, "baseline.json")
        for content in (None, "", "{", "[]", '{"version": 1, "axes": {}}', '{"version": 9, "axes": {}}',
                        '{"version": 1, "axes": {"X": {"frequency": 45}}}'):
            with self.subTest(content=content):
                if content is not None:
                    with open(path, "w") as file:
                        file.write(content)
                self.error("NOBASELINE", "no full calibration", self.all("quick", begin=False))

    def test_sensor(self):
        self.store(X=base_for())
        self.error("NOSENSOR", "No sensor found", self.all("quick", begin=False, wish={"trouble": "nosensor"}))
        self.error("NOISY", "shakes or is noisy", self.all("quick", begin=False, wish={"trouble": "noisy"}))
        self.error("NOSENSOR", "stopped answering", self.all("quick", wish={"trouble": "unplugged"}))

    def test_no_spi_device(self):
        # The real connection. On Windows a part of Linux has to be pretended for it
        self.store(X=base_for())
        change = ("sys.modules.setdefault('fcntl', types.SimpleNamespace(ioctl=None))\n"
                  "os.O_CLOEXEC = getattr(os, 'O_CLOEXEC', 0)\n"
                  "sys.argv += ['--spi', '/dev/spidev9.9']")
        self.error("NOSENSOR", "does not exist. Switch SPI on",
                   self.all("quick", begin=False, change=change, wish=None))

    def test_spi_error_during_the_sweep(self):
        self.store(X=base_for())
        change = """
def broken(self, recording, real=listener.Adxl345.read_new):
    if recording.clock.now() > 1010:
        raise OSError(5, "Input/output error")
    real(self, recording)
listener.Adxl345.read_new = broken"""
        self.error("NOSENSOR", "Input/output error", self.all("quick", change=change))

    def test_unclear(self):
        self.store(X=base_for())
        for trouble, words in (("still", "hardly shakes"), ("turned", "another side"), ("lost", "samples were lost"),
                               ("loose", "")):
            with self.subTest(trouble=trouble):
                result = self.all("quick", wish={"trouble": trouble})[-1]
                self.assertEqual([result[name] for name in ("event", "ok", "verdict", "frequency", "damping")],
                                 ["result", False, "unclear", 0.0, 0.0])
                self.assertIn(words, result["note"])
                self.assertIs(result["again"], trouble != "lost")

    def test_bad_calibration_stores_nothing(self):
        self.error("UNCLEAR", "moves only", self.all("full", wish={"trouble": "still"}))
        self.error("LOST", "samples were lost", self.all("full", wish={"trouble": "lost"}))
        said = self.all("full", wish={"frequency": 60, "damping": 0.02})
        self.error("UNCLEAR", "stronger than the sensor", said)
        self.assertEqual(said[-1]["strength"], 1)
        self.assertEqual(os.listdir(self.folder), [])

    def test_x_and_y_in_the_same_direction(self):
        with open(os.path.join(self.folder, "baseline.json.new"), "w") as file:
            json.dump({"version": 1, "axes": {"Y": base_for()}}, file)
        self.error("UNCLEAR", "same direction", self.all("full"))

    def test_result_cannot_be_stored(self):
        child = Child(self.folder, "full")
        child.begin()
        shutil.rmtree(self.folder)
        self.error("INTERNAL", "could not be stored", child.end()[1])

    def test_mistake_in_the_program(self):
        self.store(X=base_for())
        child = Child(self.folder, "quick", change="listener.quick.check = lambda *all: 1 / 0")
        child.begin()
        _, said, errors = child.end()
        self.error("INTERNAL", "ZeroDivisionError", said)
        self.assertIn("Traceback", errors)
        self.assertEqual(child.process.returncode, 1)


class Ends(Case):
    """It must never stay behind."""

    def setUp(self):
        super().setUp()
        self.store(X=base_for())

    def test_stop_and_closed_stdin(self):
        slow = "listener.quick.check = lambda *all: listener.time.sleep(100)"
        for moment in ("before", "homing", "shaking", "calculating"):
            for how in ("stop", "close"):
                with self.subTest(moment=moment, how=how):
                    child = Child(self.folder, "quick", change=slow, wish={"speed": 2 if moment == "shaking" else 25})
                    if moment == "homing":
                        child.next()
                    elif moment != "before":
                        child.begin()
                        time.sleep(0.3)
                    if moment == "calculating":
                        self.assertEqual(child.next(), {"event": "recorded"})
                    child.tell("stop") if how == "stop" else child.process.stdin.close()
                    took, said, errors = child.end()
                    self.assertLess(took, 3.0)
                    self.assertEqual((said, errors, child.process.returncode), ([], "", 0))

    def test_parent_dies(self):
        # A program in the middle starts the listener and ends at once. Our pipe closes when the listener has ended
        middle = ("import subprocess, sys, os, time\n"
                  "p = subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE)\ntime.sleep(1.5)\nos._exit(0)")
        environment = dict(os.environ, VIBRATION_CHECK_PRETEND="{}")
        begin = time.monotonic()
        done = subprocess.run([sys.executable, "-c", middle, sys.executable, "-I", "-B", FILE, "--mode", "quick",
                               "--axis", "X", "--steps-per-mm", "80", "--baseline",
                               os.path.join(self.folder, "baseline.json")],
                              stdout=subprocess.PIPE, env=environment, timeout=30)
        self.assertEqual(json.loads(done.stdout)["event"], "ready")
        self.assertLess(time.monotonic() - begin, 6.0)

    def test_begin_never_comes(self):
        self.error("INTERNAL", "did not begin", self.all("quick", begin=False, change="listener.WAIT = 5.0"))

    def test_begin_with_a_wrong_time(self):
        child = Child(self.folder, "quick")
        child.next()
        child.tell("begin %.6f" % (time.monotonic() - 60))
        self.error("INTERNAL", "wrong time", child.end()[1])

    def test_stuck_system_call(self):
        change = """
listener.Adxl345.read_new = lambda self, recording: listener.time.sleep(100)
listener.Parent.limit = lambda self, seconds: setattr(self, "_limit", listener.time.monotonic() + 1)"""
        self.error("INTERNAL", "got stuck", self.all("quick", begin=False, change=change))


class KeepTest(unittest.TestCase):
    def test_old_samples_go_and_times_stay(self):
        clock = support.FakeClock()
        sensor = support.FakeSensor(clock)
        driver, recording = support.Adxl345(sensor, clock), support.Recording(clock)
        driver.start()
        sensor.stalls = [(clock.now() + 4.5, 0.05)]
        while clock.now() < 1006:
            driver.read_new(recording)
            if recording.count > 6000:
                recording.keep(3000)
            clock.sleep(0.003)
        samples = recording.samples()
        self.assertTrue(3000 <= len(samples) <= 6050)
        self.assertEqual(len(samples), recording.count)
        self.assertAlmostEqual(samples.time[-1], clock.now(), delta=0.005)
        self.assertAlmostEqual(samples.rate, 3200, delta=5)
        self.assertAlmostEqual(samples.time[-1] - samples.time[0], (len(samples) + samples.lost) / 3200, delta=0.003)


if __name__ == "__main__":
    unittest.main()
