"""The real parts of the vibration check together: OctoPrint's plugin over its web address, the listener as a child
process, the service, and the touch screen's own C code.

  python -m unittest test_joined.Quick        half a minute
  python -m unittest test_joined.Full         a bit more than a minute. Can run at the same time

"Full" needs a C compiler: set the environment variable ZIG to the path of zig.exe. Without it, it is skipped.

Pretended: the printer (fake_marlin.py), OctoPrint, the sensor (../../shaper/tests/pretend.py), and the wires. Marlin's
sweeps have the right length, but everything runs SPEED times faster. The file that is printed begins with the start G-code
from the OrcaSlicer presets, changed by the OrcaSlicer plugin.
"""

import concurrent.futures
import ctypes
import http.server
import importlib.util
import json
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

from fake_marlin import FakeMarlin
from fake_service import RealClock
from fakes import FakeBackend, pw
from vibration_rig import Rig, check, load_plugin, logging

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "shaper"))
from sweep import Sweep  # noqa: E402

SPEED = 25              # of the shaking
SCREEN_SPEED = 4        # of the screen's clock
KEY = "0123456789abcdef"
GOOD = {"X": {"frequency": 45}, "Y": {"frequency": 38, "damping": 0.08}}
OLD = {"X": [40.0, 0.1], "Y": [35.0, 0.1]}      # what FakeMarlin has at the start
PATCHES = []


class Listener(check.Listener):
    """The real one. Only the length of the sweep is shorter, and the pretend sensor hears of its task."""

    lock = threading.Lock()

    def __init__(self, command, log):
        folder = os.path.dirname(command[command.index("--baseline") + 1])
        with open(os.path.join(folder, "pretend.json")) as file, self.lock:
            os.environ["VIBRATION_CHECK_PRETEND"] = file.read()
            super().__init__(command, log)

    def look(self):
        super().look()
        ready = self.seen.get("ready", {"real": 1})
        if "real" not in ready:
            ready["real"], ready["duration"] = ready["duration"], ready["duration"] / SPEED


def setUpModule():
    PATCHES.extend([
        mock.patch.object(check, "Listener", Listener),
        mock.patch.object(check.Console, "SILENCE", 5.0),
        mock.patch.multiple(check.Run, READY=30.0, HOMING=15.0, THINKING={"quick": 30.0, "full": 60.0},
                            ASK=0.2, EARLY=0.1, MARGIN=0.1)])
    for patch in PATCHES:
        patch.start()


def tearDownModule():
    while PATCHES:
        PATCHES.pop().stop()


# -- the pretended surroundings ------------------------------------------------

class Marlin(FakeMarlin):
    def _do(self, text, word):
        if word == "M495" and text.endswith(" S"):
            a, c, f, t, o = [float(part[1:]) for part in text.split()[2:-1]]
            assert 5 <= f < t <= 200 and 20 <= o <= 60 and 1 <= c <= 8, text     # else Marlin keeps the old value
            self.SWEEP = Sweep(a, int(c), f, t, o).duration / SPEED
        super()._do(text, word)


class Hooks:
    """OctoPrint's plugin manager: it knows only what __init__.py has registered."""

    def __init__(self, module):
        self.hooks = module.__plugin_hooks__

    def received(self, comm, line):
        self.hooks["octoprint.comm.protocol.gcode.received"][0](comm, line)

    def queuing(self, comm, command, gcode, tags):
        return self.hooks["octoprint.comm.protocol.gcode.queuing"](
            comm, "queuing", command, None, gcode, subcode=None, tags=tags) == (None,)

    def before_disconnect(self):
        found = self.hooks["octoprint.comm.protocol.scripts"](None, "gcode", "beforePrinterDisconnected")
        return found and found[0]


class Web(http.server.BaseHTTPRequestHandler):
    """OctoPrint's web server."""

    def do_GET(self):
        self.answer(None)

    def do_POST(self):
        self.answer(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))

    def answer(self, body):
        world, status, data = self.server.world, 200, None
        if self.headers["X-Api-Key"] != KEY:
            status = 403
        elif self.path == "/api/plugin/vibration_check":
            data = world.plugin.on_api_command(body["command"], body) if body else world.plugin.on_api_get(self)
        elif body is None:
            comm = world.comm
            data = {"options": {}, "current": {"state": "Paused" if comm.isPaused() else "Printing" if comm.isBusy() else
                                               "Operational" if comm.isOperational() else "Offline"}}
        else:
            status = 204
            world.comm.close() if body["command"] == "disconnect" else world.connect()
        raw = json.dumps(data).encode() if data is not None else b""
        try:
            self.send_response(status)
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)
        except OSError:
            pass                    # the service did not wait

    def log_message(self, *args):
        pass


class World(Rig):
    """Everything together, once. Many of them can run at the same time."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.folder, self.spi = folder.name, os.path.join(folder.name, "spi")
        for name, text in (("spi", ""), ("key", KEY)):
            with open(os.path.join(self.folder, name), "w") as file:
                file.write(text)
        self.pretend()
        self.marlin = Marlin()
        self.port, self.comm, self.screen = 0, None, None
        self.start_octoprint()
        self.addCleanup(self.stop_octoprint)
        self.cable = True           # the three wires between screen and Pi
        self.start_service()
        self.addCleanup(self.stop_service)
        self.addCleanup(setattr, self.marlin, "dead", True)

    # OctoPrint

    def start_octoprint(self):
        self.checker = check.Checker(self.folder, os.path.join(ROOT, "shaper", "listener.py"), sys.executable, self.spi,
                                     logging.getLogger("vibration-test"))
        with Listener.lock:
            module, self.plugin = load_plugin(self.checker, self.folder)
        self.hooks = Hooks(module)
        self.plugin._printer.get_current_temperatures.side_effect = lambda: dict(zip(("tool0", "bed"), (
            {"actual": now, "target": target} for now, target in zip(*[iter(self.marlin._heat())] * 2))))
        self.connect()
        self.web = http.server.ThreadingHTTPServer(("127.0.0.1", self.port), Web)
        self.web.world, self.port = self, self.web.server_port
        threading.Thread(target=self.web.serve_forever, args=(0.05,), daemon=True).start()

    def stop_octoprint(self):
        self.plugin.on_shutdown()
        self.comm.close()
        self.web.shutdown()
        self.web.server_close()

    def connect(self):
        self.comm = self.comm_type(self.marlin, self.hooks, self.file())
        self.wait(lambda: self.checker.comm is self.comm)
        return self.comm

    # the service

    def start_service(self):
        octoprint = pw.OctoPrint(os.path.join(self.folder, "key"), port=self.port)
        guard = pw.PrintGuard(octoprint, os.path.join(self.folder, "reconnect"))
        self.service = pw.Service(self, pw.JoinLogic(FakeBackend(RealClock(), {})), guard, octoprint, lambda: None,
                                  lambda: "ender5.local")
        self.service_stop = threading.Event()
        for work in (self.service.run_worker, guard.run, self.service.calibration.run):
            threading.Thread(target=work, args=(self.service_stop,), daemon=True).start()

    def stop_service(self):
        self.service_stop.set()
        self.service.port = mock.Mock()
        self.service.stop_worker()
        self.service.calibration.wake()
        self.service.guard.wake()

    def write(self, data):
        """The service's serial port."""
        if self.cable and self.screen:
            self.screen.inbox.put(data)

    # what the tests need

    def pretend(self, **wish):
        with open(os.path.join(self.folder, "pretend.json"), "w") as file:
            json.dump({"speed": SPEED, **GOOD, **wish}, file)

    def calibrated(self):
        """As after a good full calibration."""
        for name, data in good_calibration().items():
            with open(os.path.join(self.folder, name), "wb") as file:
                file.write(data)
        values = {axis: list(pair) for axis, pair in self.checker.files.values()["saved"].items()}
        self.marlin.shaping, self.marlin.stored = dict(values), dict(values)
        self.new = values

    def file(self):
        return sliced_file()

    def phase(self, name):
        """Is this going on? For example "shaking X"."""
        what, _, axis = name.partition(" ")
        shaken = [sweep[0] for sweep in self.marlin.sweeps]
        if what == "heating":
            return "M109 S150" in self.marlin.sent()
        if what == "homing":
            return bool(self.sent("M495 " + axis)) and axis not in shaken
        if what == "shaking":
            return self.marlin.shaking() == axis
        if what == "thinking":
            return axis in shaken and self.marlin.shaking() == "-"
        return bool(self.sent("M593 X F", "M593 Y F"))      # "saving"

    def reach(self, name):
        self.wait(lambda: self.phase(name), 60)
        if name != "saving":
            time.sleep(0.05)

    def print(self):
        self.comm.startPrint()
        self.print_finished()
        self.check_print()

    def print_finished(self):
        self.wait(lambda: self.comm.isOperational() and not self.comm.isBusy(), 60)
        self.check_free()

    def check_print(self):
        """The whole file was printed, in order, except for the marker."""
        self.wait(lambda: self.file()[-1] in self.marlin.sent())    # sent, but maybe still on its way
        sent = self.marlin.sent()
        self.assertNotIn(check.MARKER, sent)
        begin = sent.index("M220 S100")
        rest = iter(sent[begin:])
        for line in self.file():
            if line != check.MARKER:
                self.assertIn(line, rest)

    def check_saved(self, values):
        """What the printer has saved, what it uses and what the quick check compares with belong together."""
        self.assertEqual(self.marlin.stored, values)
        self.assertEqual(self.marlin.shaping, values)
        if values is OLD:
            self.assertFalse(os.path.exists(self.checker.files.baseline))
        else:
            with open(self.checker.files.baseline) as file:
                axes = json.load(file)["axes"]
            for axis in "XY":
                self.assertAlmostEqual(self.marlin.stored[axis][0], GOOD[axis]["frequency"], delta=0.2)
                self.assertIn(axis, axes)
        self.assertEqual(self.marlin.shaking(), "-")


def sliced_file():
    """The start G-code of the preset as OrcaSlicer's plugin leaves it, without comments as OctoPrint sends it."""
    if not hasattr(sliced_file, "lines"):
        folder = os.path.join(ROOT, "orcaslicer")
        spec = importlib.util.spec_from_file_location("orca_vibration", os.path.join(folder, "vibration_check.py"))
        plugin = importlib.util.module_from_spec(spec)
        with mock.patch.object(sys, "path", [os.path.join(folder, "tests", "fake")] + sys.path):
            spec.loader.exec_module(plugin)
        with open(os.path.join(folder, "presets", "Ender 5 Touch 0.4 nozzle.json"), encoding="utf-8") as file:
            text = json.load(file)["machine_start_gcode"]
        text = text.replace("[bed_temperature_initial_layer_single]", "60").replace(
            "[nozzle_temperature_initial_layer]", "210") + "\nG1 X50 Y50 E1\nM104 S0\nM140 S0\n"
        with tempfile.TemporaryDirectory() as temporary:
            path = os.path.join(temporary, "cube.gcode")
            with open(path, "w", encoding="utf-8") as file:
                file.write(text)
            assert plugin.add_marker(path)
            with open(path, encoding="utf-8") as file:
                lines = [line.split(";")[0].strip() for line in file]
        sliced_file.lines = [line for line in lines if line]
        assert sliced_file.lines.count(check.MARKER) == 1
    return list(sliced_file.lines)


def good_calibration(lock=threading.Lock()):
    """The files that a full calibration leaves. Done once."""
    with lock:
        if not hasattr(good_calibration, "files"):
            world = World()
            world.setUp()
            try:
                world.checker.start()
                world.wait(lambda: world.checker.status()["state"] in check.RESTING, 60)
                world.assertEqual(world.checker.status()["state"], "DONE")
                files = {}
                for name in ("baseline.json", "values.json"):
                    with open(os.path.join(world.folder, name), "rb") as file:
                        files[name] = file.read()
                good_calibration.files = files
            finally:
                world.doCleanups()
    return good_calibration.files


class Together(unittest.TestCase):
    def together(self, function, cases):
        """Call function(world, case) for each case, several at the same time, each in its own world."""
        def one(case):
            world = World()
            try:
                world.setUp()
                function(world, case)
            finally:
                world.doCleanups()
        with concurrent.futures.ThreadPoolExecutor(8) as pool:
            jobs = [(case, pool.submit(one, case)) for case in cases]
        for case, job in jobs:
            with self.subTest(case):
                job.result()


# -- the quick check -----------------------------------------------------------

PHASES = ["%s %s" % (what, axis) for axis in "XY" for what in ("homing", "shaking", "thinking")]


class Quick(Together):
    def test_answers(self):
        cases = {
            "same": ({"X": {"frequency": 45.4}}, "Vibrations: all good", 2),
            "changed": ({"Y": {"frequency": 35, "damping": 0.08}}, "Vibrations: adjusted Y", 2),
            "unclear": ({"X": {"frequency": 30}}, "Unclear: do a full calibration", 2),
            "sensor turned": ({"trouble": "turned"}, "Unclear: do a full calibration", 2),
            "samples lost": ({"X": {"trouble": "lost"}}, "Vibrations: not sure, no change", 2),
            "never quiet": ({"trouble": "noisy"}, "Unclear: do a full calibration", 0),
            "no sensor": ({"trouble": "nosensor"}, "Vibration check skipped", 0),
            "sensor falls off": ({"X": {"trouble": "unplugged"}}, "Vibration check skipped", 1),
            "no baseline": ({}, "No check: calibrate first", 0),
            "baseline is broken": ({}, "Vibration check skipped", 0),
            "SPI is off": ({}, "Vibration check skipped", 0),
        }

        def run(world, case):
            wish, message, sweeps = cases[case]
            world.calibrated()
            world.pretend(**wish)
            if case == "no baseline":
                os.remove(world.checker.files.baseline)
            if case == "baseline is broken":
                with open(world.checker.files.baseline, "w") as file:
                    file.write('{"version": 1, "axes"')
            if case == "SPI is off":
                os.remove(world.spi)
            world.print()
            self.assertEqual((world.told()[-1], len(world.marlin.sweeps)), (message, sweeps))
            self.assertEqual(world.sent("M500"), [])
            if case != "changed":
                self.assertEqual(world.marlin.shaping, world.new)
                return
            self.assertAlmostEqual(world.marlin.shaping["Y"][0], 35, delta=0.2)
            self.assertEqual(world.marlin.shaping["X"], world.new["X"])
            # The next print finds the old value again
            world.pretend()
            world.comm.close()
            world.connect()
            world.marlin.commands.clear()
            world.print()
            self.assertEqual(world.told()[-1], "Vibrations: all good")
            world.check_saved(world.new)
        self.together(run, cases)

    def test_cancel_and_pause(self):
        def run(world, case):
            what, phase = case
            world.calibrated()
            world.pretend(Y={"frequency": 35, "damping": 0.08})     # so that there is something to set
            world.comm.startPrint()
            world.reach(phase)
            begin, sweeps = time.monotonic(), len(world.marlin.sweeps)
            if what == "cancel":
                world.comm.cancelPrint()
                world.print_finished()
                self.assertEqual((world.marlin.nozzle, world.marlin.bed), (0, 0))
                if phase != "saving":
                    self.assertNotIn("G28", world.marlin.sent())
            else:
                world.comm.setPause(True)
                world.wait(world.comm.isPaused)
                world.check_free()
                self.assertEqual(world.marlin.shaking(), "-")
                world.comm.setPause(False)
                world.print_finished()
                world.check_print()
            self.assertLess(time.monotonic() - begin, 6)
            self.assertEqual(world.marlin.stored, world.new)
            if case == ("pause", "heating"):        # the check had not begun, so it comes after "Resume"
                self.assertEqual(len(world.marlin.sweeps), 2)
                return
            self.assertLessEqual(len(world.marlin.sweeps), sweeps + ("homing" in phase))
            self.assertEqual(world.marlin.shaping["X"], world.new["X"])
            if phase != "saving":       # there it may have been just too late
                self.assertEqual(world.marlin.shaping, world.new)
        self.together(run, [(what, phase) for phase in ["heating"] + PHASES + ["saving"]
                            for what in ("cancel", "pause")])

    def test_the_connection_ends(self):
        def run(world, case):
            how, phase = case
            world.calibrated()
            world.comm.startPrint()
            world.reach(phase)
            if how == "disconnect":
                world.comm.close()
                world.wait(lambda: "M84 X Y" in world.marlin.sent())
                self.assertEqual(world.marlin.shaking(), "-")
            else:
                world.marlin.say("start")
            world.wait(lambda: world.checker._run is None)
            self.assertFalse(world.comm.job_on_hold)
        self.together(run, [(how, phase) for how in ("disconnect", "reset") for phase in PHASES[:3]])


# -- the touch screen ----------------------------------------------------------

# The enums of Vibration.h and WiFiLink.h, in their order
STATES = "CLOSED ASK STARTING RUNNING STOPPING ENDED".split()
ENDS = "DONE STOPPED FAILED NOSTART INTERRUPTED SILENT".split()
CODES = "- NOPLUGIN NOOCTO NOPRINTER NOSENSOR HOT PRINTING UNCLEAR LOST PRINTER NOQUICK INTERNAL".split()
SEND, MS, WIPE, CALL = (ctypes.CFUNCTYPE(None, ctypes.c_char_p), ctypes.CFUNCTYPE(ctypes.c_uint32),
                        ctypes.CFUNCTYPE(ctypes.c_bool), ctypes.CFUNCTYPE(None))


class Io(ctypes.Structure):             # WIFI_LINK_IO
    _fields_ = [("ms", MS), ("send", SEND), ("wipe", WIPE)]


class Input(ctypes.Structure):          # VIBRATION_INPUT
    _fields_ = [("now", ctypes.c_uint32), ("printing", ctypes.c_bool), ("empty", ctypes.c_bool)]


class Result(ctypes.Structure):         # VIBRATION_RESULT
    _fields_ = [("end", ctypes.c_int), ("code", ctypes.c_int), ("x", ctypes.c_uint16), ("y", ctypes.c_uint16),
                ("late", ctypes.c_bool)]


ZIG = os.environ.get("ZIG") or shutil.which("zig")


def screen_code(lock=threading.Lock()):
    """WiFiLink.c and Vibration.c as a library. A new copy each time, because they keep their state in themselves."""
    with lock:
        if not hasattr(screen_code, "folder"):
            screen_code.folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
            screen_code.count = 0
            source = os.path.join(ROOT, "tft", "WiFi")
            target = ["-target", "x86_64-windows-gnu"] if os.name == "nt" else ["-fPIC"]
            subprocess.run([ZIG, "cc", *target, "-shared", "-O1", "-Wall", "-Werror", "-o",
                            os.path.join(screen_code.folder.name, "screen"),
                            os.path.join(source, "WiFiLink.c"), os.path.join(source, "Vibration.c")], check=True)
        screen_code.count += 1
        path = os.path.join(screen_code.folder.name, "screen%d.dll" % screen_code.count)
        shutil.copy(os.path.join(screen_code.folder.name, "screen"), path)
        return ctypes.CDLL(path)


class Screen:
    """The page "Vibration test". The C code decides, this only connects it."""

    def __init__(self, world):
        self.world, self.code = world, screen_code()
        self.code.vibrationEnd.restype = ctypes.POINTER(Result)
        self.inbox, self.lock, self.stop = queue.Queue(), threading.RLock(), threading.Event()
        self.jump, self.printing, self.waiting = 0.0, False, 0
        self.freed = 0              # how often it has stopped the printer by itself
        self.io = Io(MS(self.ms), SEND(self.send), WIPE(lambda: True))
        self.free = CALL(self.free_printer)
        self.code.wifiLinkInit(ctypes.byref(self.io))
        world.screen, world.marlin.to_screen = self, self.hear_marlin
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()
        world.addCleanup(self.end)

    def end(self):
        self.stop.set()
        self.thread.join(5)

    def ms(self):
        return int((time.monotonic() * SCREEN_SPEED + self.jump) * 1000) & 0xFFFFFFFF

    def send(self, line):
        if self.world.cable:
            self.world.service.receive(line)

    def free_printer(self):
        """What freePrinter() in VibrationMenu.c does."""
        lines = ("M118 P2 vibration-check stop", "M496", *check.TURN_BACK, "M84 X Y")
        self.freed += 1
        self.waiting = len(lines)
        for line in lines:
            self.world.marlin.from_screen(line)

    def hear_marlin(self, line):
        if line == "ok":
            self.waiting -= 1
        if line == "//action:print_start":
            self.printing = True

    def run(self):
        while not self.stop.wait(0.005):
            if self.printing and not self.world.comm.isBusy():
                self.printing = False
            with self.lock:
                while not self.inbox.empty():
                    line = self.inbox.get()
                    self.code.wifiLinkReceive(line, len(line))
                self.code.wifiLinkTick()
                self.code.vibrationStep(ctypes.byref(Input(self.ms(), self.printing, self.waiting <= 0)))

    def press(self, name):
        with self.lock:
            getattr(self.code, "vibration" + name)(*([self.free] if name == "Open" else []))

    def state(self):
        with self.lock:
            return STATES[self.code.vibrationState()]

    def result(self):
        """(how it ended, code, True if the printer may have new values)"""
        self.world.wait(lambda: self.state() in ("ENDED", "CLOSED"), 60)
        with self.lock:
            found = self.code.vibrationEnd().contents
            self.x, self.y = found.x, found.y
            return ENDS[found.end], CODES[found.code], found.late

    def begin(self, phase=None):
        self.press("Open")
        self.world.wait(lambda: self.code.wifiLinkShapeLink() == 1)
        self.press("Start")
        if phase:
            self.world.reach(phase)
            self.world.wait(lambda: self.state() != "STARTING")


@unittest.skipUnless(ZIG, "set ZIG to the path of zig.exe to test the screen's code too")
class Full(Together):
    def test_good_and_then_a_check(self):
        def run(world, case):
            if case == "swings a lot":      # too strong for the sensor, so X is measured again with half the strength
                world.pretend(X={"frequency": 45, "damping": 0.015})
            screen = Screen(world)
            screen.begin("shaking Y")
            if case == "service restarts":
                world.stop_service()
                world.start_service()
            self.assertEqual(screen.result()[0], "DONE")
            world.check_free()
            self.assertEqual([sweep[0] for sweep in world.marlin.sweeps], ["X", "X", "Y"] if "lot" in case else ["X", "Y"])
            self.assertEqual((screen.x, screen.y), tuple(int(round(world.marlin.stored[a][0] * 10)) for a in "XY"))
            self.assertEqual(screen.freed, 0)
            world.check_saved(world.marlin.shaping)
            self.assertTrue(world.marlin.stored_leveling)
            screen.press("Close")
            world.print()
            self.assertEqual(world.told()[-1], "Vibrations: all good")
        self.together(run, ["good", "swings a lot", "service restarts"])

    def test_bad(self):
        cases = {
            "no sensor": ({"trouble": "nosensor"}, "NOSENSOR"),
            "sensor falls off": ({"Y": {"trouble": "unplugged"}}, "NOSENSOR"),
            "never quiet": ({"trouble": "noisy"}, "UNCLEAR"),
            "nothing moves": ({"trouble": "still"}, "UNCLEAR"),
            "sensor turns": ({"Y": {"frequency": 38, "trouble": "turned"}}, "UNCLEAR"),
            "samples lost": ({"X": {"trouble": "lost"}}, "LOST"),
            "heater is on": ({}, "HOT"),
            "a print has just begun": ({}, "PRINTING"),
            "the screen prints": ({}, "PRINTING"),
            "saving fails": ({}, "PRINTER"),
        }

        def run(world, case):
            wish, code = cases[case]
            world.pretend(**wish)
            screen = Screen(world)
            if case == "heater is on":
                world.marlin.nozzle = 200.0
            if case == "saving fails":
                world.marlin.broken.add("M500")
            if case == "a print has just begun":
                world.marlin.to_screen = lambda line: None      # the screen does not know it yet
                world.comm.startPrint()
            if case == "the screen prints":                     # its page would not open, but Start must do no harm
                screen.code.wifiLinkSetBusy(True)
                world.wait(lambda: not world.comm.isOperational())
            screen.begin()
            self.assertEqual(screen.result()[:2], ("FAILED", code))
            if case == "the screen prints":
                screen.code.wifiLinkSetBusy(False)
                world.wait(lambda: world.comm.isOperational())
            world.print_finished()
            world.check_saved(OLD)
        self.together(run, cases)

    def test_stop(self):
        def run(world, phase):
            screen = Screen(world)
            screen.begin(phase)
            if phase == "thinking Y":
                time.sleep(0.5)             # so that the screen knows how far it is
            screen.press("Stop")
            end, _, late = screen.result()
            world.check_free()
            self.assertEqual(screen.freed, 0)
            if end == "DONE":               # pressed when it was saving already
                self.assertEqual(phase, "saving")
                world.check_saved(world.marlin.shaping)
            else:
                self.assertEqual((end, late), ("STOPPED", False))       # "Nothing was changed"
                world.check_saved(OLD)
        self.together(run, PHASES + ["saving"])

    def test_a_print_begins(self):
        """"Upload and print" in OrcaSlicer: an orderly end, the page closes, then the whole print."""
        def run(world, phase):
            screen = Screen(world)
            screen.begin(phase)
            world.comm.startPrint()
            world.wait(lambda: screen.state() == "CLOSED", 30)
            world.print_finished()
            world.check_print()
            sent = world.marlin.sent()
            if "M500" in sent:
                self.assertEqual(phase, "saving")
                self.assertLess(sent.index("M500"), sent.index("M220 S100"))
            else:
                self.assertIn("No check: calibrate first", world.told())
                world.check_saved(OLD)
            self.assertEqual(screen.freed, 0)
        self.together(run, PHASES + ["saving"])

    def test_the_wires_are_cut_and_somebody_presses_stop(self):
        """The Pi does not know it and works on. Only the printer's own cable is left to tell it."""
        def run(world, phase):
            screen = Screen(world)
            screen.begin(phase)
            world.cable = False
            sweeps = len(world.marlin.sweeps) + phase.startswith("homing")
            screen.press("Stop")
            self.assertEqual((screen.result()[0], screen.freed), ("STOPPED", 1))
            world.wait(lambda: world.checker._run is None)
            time.sleep(0.5)
            self.assertEqual(world.checker.status()["state"], "STOPPED")
            self.assertEqual(len(world.marlin.sweeps), sweeps)
            self.assertEqual((world.sent("G28", "M593 ", "M500"), world.marlin.turned), ([], False))
            world.check_free()
            world.check_saved(OLD)
        self.together(run, PHASES)

    def test_something_is_cut(self):
        def run(world, case):
            screen = Screen(world)
            screen.begin("shaking X")
            if case.startswith("wires"):
                world.cable = False
                if case == "wires, then Stop":
                    screen.press("Stop")
                    self.assertEqual(screen.result()[0], "STOPPED")
                else:
                    screen.jump += 121
                    self.assertEqual(screen.result()[0], "SILENT")
                self.assertEqual(screen.freed, 1)
            elif case == "OctoPrint restarts":
                world.stop_octoprint()
                world.start_octoprint()
                self.assertIn(screen.result()[0], ("STOPPED", "INTERRUPTED"))
            else:
                world.comm.close() if case == "disconnect" else world.marlin.say("start")
                self.assertIn(screen.result()[:2], (("STOPPED", "-"), ("FAILED", "PRINTER")))
            world.wait(lambda: world.checker._run is None)
            self.assertEqual(len(world.marlin.sweeps), 1)       # Y must not begin
            world.wait(lambda: world.marlin.shaking() == "-")
            world.check_saved(OLD)
        self.together(run, ["wires, then Stop", "wires", "OctoPrint restarts", "disconnect", "reset"])


if __name__ == "__main__":
    unittest.main()
