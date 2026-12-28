"""What the tests of the vibration check share: the plugin's work with a pretend printer, OctoPrint and sensor."""

import importlib
import json
import logging
import os
import sys
import tempfile
import time
import types
import unittest
from unittest import mock

PLUGINS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "octoprint", "plugins")
sys.path.insert(0, os.path.join(PLUGINS, "vibration_check"))

import check  # noqa: E402
from fake_marlin import FILE, FakeComm, FakeMarlin  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SAVED = {"X": (40.0, 0.1), "Y": (35.0, 0.1)}        # what FakeMarlin has at the start

check.Run.READY, check.Run.HOMING, check.Run.MARGIN = 8.0, 4.0, 0.1
check.Run.ASK, check.Run.EARLY = 0.1, 0.15
check.Run.THINKING = {"quick": 3.0, "full": 3.0}
check.Console.SILENCE = 1.5
logging.getLogger("vibration-test").addHandler(logging.NullHandler())
logging.getLogger("vibration-test").propagate = "-v" in sys.argv


def load_plugin(checker, folder, allowed=True):
    """Return (module, plugin) of __init__.py, with small stand-ins for OctoPrint and Flask."""
    octoprint = types.ModuleType("octoprint")
    octoprint.plugin = types.ModuleType("octoprint.plugin")
    octoprint.plugin.SimpleApiPlugin = type("SimpleApiPlugin", (), {})
    octoprint.plugin.ShutdownPlugin = type("ShutdownPlugin", (), {})
    permissions = types.ModuleType("octoprint.access.permissions")
    permissions.Permissions = types.SimpleNamespace(CONTROL=types.SimpleNamespace(can=lambda: allowed))
    flask = types.ModuleType("flask")
    flask.jsonify = lambda data: json.loads(json.dumps(data))
    flask.abort = mock.Mock(side_effect=PermissionError)
    fakes = {"octoprint": octoprint, "octoprint.plugin": octoprint.plugin, "flask": flask,
             "octoprint.access": types.ModuleType("octoprint.access"), "octoprint.access.permissions": permissions}
    for name in ("vibration_check", "vibration_check.check"):
        sys.modules.pop(name, None)
    with mock.patch.dict(sys.modules, fakes), mock.patch.object(sys, "path", [PLUGINS] + sys.path):
        module = importlib.import_module("vibration_check")
    plugin = module.__plugin_implementation__
    plugin._logger, plugin._printer = checker.log, mock.Mock()
    plugin._printer.get_current_temperatures.return_value = {
        "tool0": {"actual": 21.0, "target": 0.0}, "bed": {"actual": None, "target": None}}
    plugin.get_plugin_data_folder = lambda: folder
    plugin.initialize()
    plugin.checker = checker
    return module, plugin


class Rig(unittest.TestCase):
    comm_type = FakeComm        # another one can be put here to use OctoPrint's own code

    def setUp(self):
        folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.folder = folder.name
        self.spi = os.path.join(self.folder, "spi")
        open(self.spi, "w").close()
        self.marlin = FakeMarlin()
        self.checker = check.Checker(self.folder, os.path.join(HERE, "fake_listener.py"), sys.executable, self.spi,
                                     logging.getLogger("vibration-test"))
        self.behave()
        self.comm = self.connect()
        self.addCleanup(self.end)

    def end(self):
        self.comm.close()
        self.marlin.dead = True

    def connect(self, file=FILE):
        self.comm = self.comm_type(self.marlin, self.checker, file)
        self.wait(lambda: self.checker.comm is self.comm)
        return self.comm

    def behave(self, x=None, y=None):
        with open(os.path.join(self.folder, "behaviour.json"), "w") as file:
            json.dump({"X": x or {}, "Y": y or {}}, file)

    def have_baseline(self):
        with open(self.checker.files.baseline, "w") as file:
            file.write("old")
        self.checker.files.store(SAVED, {})

    def wait(self, condition, limit=15.0):
        end = time.monotonic() + limit
        while not condition():
            if time.monotonic() > end:
                self.fail("waited too long. Commands: %s, status: %s" % (self.marlin.sent(), self.checker.status()))
            time.sleep(0.005)

    def sent(self, *starts):
        """The commands Marlin got, without questions. Only those with these beginnings, if given."""
        return [text for text in self.marlin.sent()
                if (text.startswith(starts) if starts else not text.startswith(("M105", "M118 vib", "M155", "M115")))]

    def told(self):
        return [text.split("notification ")[1] for text in self.sent("M118 P1 A1 action:notification")]

    def begun(self, axis):
        """The start time that the listener got"""
        with open(os.path.join(self.folder, "begun-" + axis)) as file:
            return float(file.read())

    def check_free(self):
        """No run and no hold is left, and nothing dangerous has happened."""
        self.wait(lambda: self.checker._run is None and not self.comm.job_on_hold)
        self.assertEqual(self.marlin.dangers, [])
        for text in self.told():
            self.assertLessEqual(len(text), 34, text)       # the screen shows no more

    def print_finished(self):
        self.wait(lambda: self.comm.isOperational() and not self.comm.isBusy())
        self.check_free()
