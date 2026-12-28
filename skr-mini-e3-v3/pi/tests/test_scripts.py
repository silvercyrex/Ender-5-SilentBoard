"""The OctoPrint scripts and the program that loads them."""

import copy
import http.server
import json
import os
import re
import sys
import tempfile
import threading
import unittest
from unittest import mock

from fakes import pw

FOLDER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "octoprint")
sys.path.insert(0, FOLDER)

import load_settings  # noqa: E402

try:
    import jinja2       # OctoPrint's template engine, used if it is installed
except ImportError:
    jinja2 = None


class Attributes(dict):
    __getattr__ = dict.get


def render_small(text, context):
    """Understands just the set / if / else / endif and {{ }} that our scripts use."""
    code, level = ["out = []"], 0
    for line in text.splitlines():
        tag = re.fullmatch(r"\{% (set|if|else|endif) ?(.*?) ?%\}", line.strip())
        if tag is None:
            parts = re.split(r"\{\{ (.*?) \}\}", line)
            shown = " + ".join(repr(p) if i % 2 == 0 else "str(%s)" % p
                               for i, p in enumerate(parts))
            code.append("    " * level + "out.append(%s)" % shown)
        elif tag[1] == "set":
            code.append("    " * level + to_python(tag[2]))
        elif tag[1] == "if":
            code.append("    " * level + "if %s:" % to_python(tag[2]))
            level += 1
            code.append("    " * level + "pass")
        elif tag[1] == "else":
            code.append("    " * (level - 1) + "else:")
        else:
            level -= 1
    assert level == 0
    names = {"out": None}
    names.update({k: to_attributes(v) for k, v in context.items()})
    exec("\n".join(code), names)
    return "\n".join(names["out"])


def to_python(text):
    return text.replace("is not none", "is not None").replace("is none", "is None")


def to_attributes(value):
    if isinstance(value, dict):
        return Attributes({k: to_attributes(v) for k, v in value.items()})
    return value


def render(name, **context):
    with open(os.path.join(FOLDER, "scripts", name), encoding="ascii") as file:
        text = file.read()
    real = jinja2.Template(text).render(**copy.deepcopy(context)) if jinja2 else None
    result = render_small(text, context)
    if jinja2:
        assert commands(real) == commands(result)
    return commands(result)


def commands(text):
    lines = (line.split(";")[0].strip() for line in text.splitlines())
    return [line for line in lines if line]


class position:
    """Like OctoPrint's PositionRecord."""

    def __init__(self, **values):
        self.reset()
        self.__dict__.update(values)

    def reset(self):
        self.__dict__.update(dict.fromkeys("xyzeft"))


HOT = {0: {"actual": 214.8, "target": 215.0}, "b": {"actual": 60.0, "target": 60.0}}
COLD = {0: {"actual": 22.0, "target": 0.0}, "b": {"actual": 22.0, "target": 0.0}}
PLACE = {"x": 100.5, "y": 90.0, "z": 12.4, "e": 33.1, "f": 3000}


def here():
    return position(**PLACE)


class Scripts(unittest.TestCase):
    def test_pause(self):
        self.assertEqual(
            render("afterPrintPaused", pause_position=here(), last_temperature=HOT,
                   relative_extruder_requested=True),
            ["M83", "G1 E-2 F1800", "G27 P2"])
        self.assertIn("M82", render(
            "afterPrintPaused", pause_position=here(), last_temperature=HOT,
            relative_extruder_requested=False))

    def test_pause_when_cold_or_without_a_position(self):
        self.assertEqual(
            render("afterPrintPaused", pause_position=here(), last_temperature=COLD,
                   relative_extruder_requested=True), ["G27 P2"])
        # Without a known position we could not come back, so do not move.
        self.assertEqual(
            render("afterPrintPaused", pause_position=position(), last_temperature=HOT,
                   relative_extruder_requested=True), [])

    def test_resume(self):
        self.assertEqual(
            render("beforePrintResumed", pause_position=here(), pause_temperature=HOT,
                   last_temperature=COLD, relative_extruder_requested=True),
            ["M118 P1 A1 action:resume",
             "M140 S60.0", "M104 S215.0", "M190 S60.0", "M109 S215.0",
             "M83", "G1 E8 F200", "G1 E-1 F1800", "G90", "G1 X100.5 Y90.0 F6000",
             "G1 Z12.4 F300", "M83", "G1 E1 F1800", "M83",
             "G92 E33.1", "G1 F3000"])

    def test_resume_restores_an_absolute_extruder(self):
        lines = render("beforePrintResumed", pause_position=here(), pause_temperature=HOT,
                       last_temperature=COLD, relative_extruder_requested=False)
        self.assertEqual(lines[-3:], ["M82", "G92 E33.1", "G1 F3000"])
        self.assertLess(lines.index("G90"), lines.index("M82"))     # G90 also sets E

    def test_resume_without_a_position_never_goes_on_cold(self):
        """OctoPrint has then not stored the temperatures of this pause either."""
        older = {0: {"actual": 250.0, "target": 250.0}, "b": {"actual": 90.0, "target": 90.0}}
        for stored in ({}, older):
            # Marlin has switched the nozzle off, and the right temperature is not known
            for now in (COLD, {}, {0: {"actual": None, "target": None}},
                        {0: {"actual": 60.0, "target": 0.0}, "b": HOT["b"]}):
                self.assertEqual(
                    render("beforePrintResumed", pause_position=position(),
                           pause_temperature=stored, last_temperature=now,
                           relative_extruder_requested=True), ["@cancel"])
            # still hot: go on with what is set now. The head has not moved.
            self.assertEqual(
                render("beforePrintResumed", pause_position=position(),
                       pause_temperature=stored, last_temperature=HOT,
                       relative_extruder_requested=True),
                ["M118 P1 A1 action:resume",
                 "M140 S60.0", "M104 S215.0", "M190 S60.0", "M109 S215.0"])

    def test_resume_in_the_warm_up_before_the_nozzle_is_on(self):
        for target in (0.0, None):
            stored = {0: {"actual": 22.0, "target": target}, "b": HOT["b"]}
            lines = render("beforePrintResumed", pause_position=here(), pause_temperature=stored,
                           last_temperature=stored, relative_extruder_requested=True)
            self.assertEqual(lines[1:3], ["M140 S60.0", "M190 S60.0"])
            self.assertFalse([l for l in lines if l.startswith(("M104", "M109", "G1 E", "@"))])

    def test_stop_during_the_warm_up_of_a_resume(self):
        """OctoPrint still sends the rest of the script. Keep that short and harmless."""
        lines = render("beforePrintResumed", pause_position=here(), pause_temperature=HOT,
                       last_temperature=COLD, relative_extruder_requested=True)
        waits = [i for i, l in enumerate(lines) if l.startswith(("M190", "M109"))]
        self.assertLess(lines.index("M104 S215.0"), waits[0])
        self.assertLess(lines.index("M140 S60.0"), waits[0])
        back = next(i for i, l in enumerate(lines) if l.startswith("G1 X"))
        self.assertGreater(back, waits[-1])
        self.assertLess(lines.index("G1 E8 F200"), back)        # primed while parked
        self.assertFalse([l for l in lines[back:] if l.startswith("G1 E") and l != "G1 E1 F1800"])

    def test_start_has_no_slow_line(self):
        """OctoPrint would forget a Pause pressed while a slow line of this script runs."""
        self.assertEqual(render("beforePrintStarted"),
                         ["M118 P1 A1 action:print_start", "M84 S14400"])

    def test_marlin_does_not_park_from_an_old_position(self):
        """Without this option G27 trusts X and Y after the motors were off."""
        path = os.path.join(FOLDER, "..", "..", "marlin", "changes.txt")
        with open(path, encoding="utf-8") as file:
            self.assertRegex(
                file.read(), r"(?m)^on\s+HOME_AFTER_DEACTIVATE\s*$",
                "marlin/changes.txt needs the line 'on  HOME_AFTER_DEACTIVATE' in the part "
                "[Configuration.h]. Until then Stop in the warm-up can push the head into the frame.")

    def test_position_of_an_older_pause_is_not_used_again(self):
        """OctoPrint stores no position when Marlin pauses by itself (M600, M125)."""
        place = here()
        arguments = dict(pause_position=place, pause_temperature=HOT, last_temperature=HOT,
                         relative_extruder_requested=True)
        self.assertIn("G1 X100.5 Y90.0 F6000", render("beforePrintResumed", **arguments))
        again = render("beforePrintResumed", **arguments)
        self.assertFalse([l for l in again if l.startswith("G")], again)

    def motor_seconds(self, *names):
        """The motor time-out after these scripts, in this order."""
        seconds = None
        for name in names:
            for line in render(name, pause_position=here(), pause_temperature=HOT,
                               last_temperature=HOT, relative_extruder_requested=True):
                if line.startswith("M84 S"):
                    seconds = int(line[5:])
        return seconds

    def test_motors_stay_on_in_a_pause_and_not_for_ever(self):
        start, pause, resume = "beforePrintStarted", "afterPrintPaused", "beforePrintResumed"
        for before in ((start, pause), (start, pause, resume, pause)):
            self.assertEqual(self.motor_seconds(*before), 4 * 3600)
            for end in ("afterPrintDone", "afterPrintCancelled"):
                self.assertEqual(self.motor_seconds(*before, end), 120)
        self.assertEqual(self.motor_seconds(start, "afterPrintDone"), 120)

    def test_stop_right_after_pause(self):
        """OctoPrint then runs the pause script behind the stop script."""
        self.assertEqual(self.motor_seconds(
            "beforePrintStarted", "afterPrintCancelled", "afterPrintPaused"), 120)
        late = render("afterPrintPaused", pause_position=here(), last_temperature=HOT,
                      relative_extruder_requested=True)
        self.assertFalse([l for l in late if l.startswith(("M104", "M109", "M140", "M190"))])

    def test_done(self):
        self.assertEqual(render("afterPrintDone"), ["M84 S120"])

    def test_pause_waits_long_enough_for_the_position(self):
        """Marlin reports it only when all planned moves are done."""
        with open(os.path.join(FOLDER, "settings.json"), encoding="ascii") as file:
            settings = json.load(file)
        waits = {settings["plugins"]["serial_connector"]["timeout"]["positionLogWait"],
                 settings["serial"]["timeoutPositionLogWait"]}
        self.assertEqual(len(waits), 1)
        moves, longest, slowest = 16, 330, 10       # BLOCK_BUFFER_SIZE, bed diagonal, mm/s
        self.assertGreater(waits.pop(), 1.5 * moves * longest / slowest)

    def test_filament_is_not_lost_or_gained(self):
        """2 mm go back at pause. Resume gives them back plus 6 mm to prime."""
        lines = render("afterPrintPaused", pause_position=here(), last_temperature=HOT,
                       relative_extruder_requested=True)
        lines += render("beforePrintResumed", pause_position=here(), pause_temperature=HOT,
                        last_temperature=COLD, relative_extruder_requested=True)
        moves = [float(m[1]) for m in (re.match(r"G1 E(-?\d+)", l) for l in lines) if m]
        self.assertEqual(sum(moves), 6)

    def test_cancel(self):
        for temperature, middle in ((HOT, ["M83", "G1 E-2 F1800"]), (COLD, []), ({}, [])):
            self.assertEqual(
                render("afterPrintCancelled", last_temperature=temperature),
                ["M104 S0", "M140 S0"] + middle + ["G27 P2", "M107", "M84 S120", "M84 X Y E"])

    def test_marlin_park_point_is_inside_the_safe_area(self):
        """G27 uses the park point of the firmware. Check the configuration."""
        root = os.path.join(FOLDER, "..", "..", "..")
        paths = [p for p in (os.path.join(root, "skr-mini-e3-v3", "marlin", "Configuration.h"),
                             os.path.join(root, "Marlin", "Configuration.h"))
                 if os.path.exists(p)]
        self.assertTrue(paths)
        for path in paths:
            with open(path, encoding="utf-8") as file:
                text = file.read()
            value = {}
            for name in ("X_MIN_POS", "Y_MIN_POS", "Y_BED_SIZE", "X_MAX_POS", "Z_MAX_POS"):
                value[name] = int(re.search(r"^#define %s\s+(\d+)" % name, text, re.M)[1])
            value["Y_MAX_POS"] = value["Y_BED_SIZE"]
            point = re.search(r"^\s*#define NOZZLE_PARK_POINT \{(.*?)\}", text, re.M)[1]
            x, y, z = (eval(part, {}, value) for part in point.split(","))
            self.assertTrue(26 <= x <= 240 and 0 <= y <= 230 and z == 20, (path, x, y, z))
            self.assertEqual(value["Z_MAX_POS"], 300)
            self.assertRegex(text, r"(?m)^#define NOZZLE_PARK_FEATURE")


LASTING_PORT = "/dev/serial/by-id/usb-STMicroelectronics_MARLIN_STM32G0B1RE_CDC_in_FS_Mode_1-if00"


class FakeSettings(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def _answer(self, status, data=None):
        raw = b"" if data is None else json.dumps(data).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):
        self._answer(200, {
            "/api/settings": self.server.settings, "/api/printerprofiles/_default":
            self.server.profile, "/api/connection": {
                "current": {"state": self.server.state}, "options": {}}}[self.path])

    def _write(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        self.server.writes.append((self.path, body))
        if self.path == "/api/connection":
            return self._answer(self.server.connect_status)
        target = self.server.settings
        if "profile" in self.path:
            target, body = self.server.profile, body["profile"]
        merge(target, body)
        self._answer(200, target)

    do_POST = do_PATCH = _write


def merge(target, source):
    for key, value in source.items():
        if isinstance(value, dict) and isinstance(target.get(key), dict):
            merge(target[key], value)
        else:
            target[key] = value


class Loading(unittest.TestCase):
    def setUp(self):
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FakeSettings)
        self.server.settings = {
            "plugins": {"btt_touch_support": {"serial_port_nr": 0, "progress_from_time": False},
                        "serial_connector": {"logPositionOnPause": False, "log": False,
                                             "additionalPorts": [],
                                             "timeout": {"positionLogWait": 10.0, "sdStatus": 1.0}}},
            "scripts": {"gcode": {"afterPrintCancelled": "M84\nold line"}}}
        self.server.profile = {"name": "Default", "volume": {"width": 200}}
        self.server.state, self.server.writes = "Offline", []
        self.server.connect_status = 204
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        key = os.path.join(folder.name, "key")
        with open(key, "w") as file:
            file.write("DummyApiKey0123456789")
        self.client = pw.OctoPrint(key, port=self.server.server_port)
        self.shown = []
        self.ports = [LASTING_PORT]

    def load(self, answer=True, port=None):
        self.shown = []
        with mock.patch.object(pw, "find_printer_ports", lambda: self.ports):
            return load_settings.load(self.client, lambda: answer, self.shown.append, port)

    def connections(self):
        return [body for path, body in self.server.writes if path == "/api/connection"]

    def test_only_shows_without_a_yes(self):
        before = copy.deepcopy(self.server.settings)
        self.assertFalse(self.load(answer=False))
        self.assertEqual(self.server.settings, before)
        self.assertEqual(self.server.writes, [])
        text = "\n".join(self.shown)
        self.assertIn("old line", text)
        self.assertIn("plugins.btt_touch_support.serial_port_nr: 0 -> 1", text)

    def test_loads_and_is_quiet_the_second_time(self):
        self.assertTrue(self.load())
        self.assertEqual(self.server.settings["plugins"]["btt_touch_support"]["serial_port_nr"], 1)
        self.assertEqual(self.server.profile["volume"]["width"], 240)
        self.assertEqual(self.server.settings["plugins"]["serial_connector"]["timeout"],
                         {"positionLogWait": 900, "sdStatus": 1.0})
        self.assertEqual(self.connections(), [{
            "command": "connect", "connector": "serial", "port": LASTING_PORT,
            "baudrate": 115200, "save": True, "autoconnect": True,
            "parameters": {"port": LASTING_PORT, "baudrate": 115200}}])
        # OctoPrint only accepts a port from its list, so the list must have it first
        self.assertEqual([path for path, _ in self.server.writes].index("/api/settings"), 0)
        self.assertEqual(
            self.server.settings["plugins"]["serial_connector"]["additionalPorts"],
            ["/dev/serial/by-id/*"])
        self.assertEqual(sorted(self.server.settings["scripts"]["gcode"]),
                         ["afterPrintCancelled", "afterPrintDone", "afterPrintPaused",
                          "beforePrintResumed", "beforePrintStarted"])
        self.assertNotIn("serial", self.server.settings)    # unknown parts are left out
        self.assertTrue(self.load())
        self.assertEqual(len(self.shown), 1, self.shown)    # only the connection

    def test_missing_plugin_and_missing_printer_are_reported(self):
        del self.server.settings["plugins"]["btt_touch_support"]
        self.assertFalse(self.load())
        self.assertIn("NOT INSTALLED", "\n".join(self.shown))
        self.server.connect_status = 412
        self.assertFalse(self.load())
        self.assertIn("USB port could not be saved", "\n".join(self.shown))

    def test_no_port_or_too_many(self):
        for ports, text in (([], "NOT FOUND"), (["/dev/ttyACM0", "/dev/ttyACM1"], "MORE THAN ONE")):
            self.ports = ports
            self.assertFalse(self.load())
            self.assertIn(text, "\n".join(self.shown))
            self.assertEqual(self.connections(), [])
        self.assertTrue(self.load(port="/dev/ttyACM1"))
        self.assertEqual(self.connections()[0]["port"], "/dev/ttyACM1")

    def test_missing_pause_setting_is_reported(self):
        connector = self.server.settings["plugins"]["serial_connector"]
        del connector["timeout"]["positionLogWait"]
        self.assertFalse(self.load())
        self.assertIn("how long Pause waits", "\n".join(self.shown))
        # OctoPrint 1 has both settings in another place
        self.server.settings["serial"] = {"logPositionOnPause": False,
                                          "timeoutPositionLogWait": 10.0}
        self.assertTrue(self.load())
        self.assertEqual(self.server.settings["serial"]["timeoutPositionLogWait"], 900)

    def test_not_during_a_print(self):
        self.server.state = "Printing"
        with self.assertRaises(load_settings.Problem):
            self.load()


if __name__ == "__main__":
    unittest.main()
