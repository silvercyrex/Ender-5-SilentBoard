"""OctoPrint plugin: a quick vibration check before a print, and a full calibration from the touch screen.

This file only connects OctoPrint with check.py. Works with OctoPrint 1.11 and 2.0.
"""

import flask
import octoprint.plugin
from octoprint.access.permissions import Permissions

from .check import BED_WARM, NOZZLE_WARM, Checker

LISTENER = "/opt/printer-shaper/listener.py"


class VibrationCheckPlugin(octoprint.plugin.SimpleApiPlugin, octoprint.plugin.ShutdownPlugin):
    checker = None

    def initialize(self):
        self.checker = Checker(self.get_plugin_data_folder(), LISTENER, log=self._logger)

    def on_shutdown(self):
        self.checker.shut_down()

    # -- /api/plugin/vibration_check ----------------------------------------

    def is_api_protected(self):
        return True

    def get_api_commands(self):
        return {"start": [], "stop": []}

    def on_api_command(self, command, data):
        if not Permissions.CONTROL.can():
            flask.abort(403)
        if command == "start":
            return flask.jsonify(self.checker.start(self._temperatures()))
        return flask.jsonify(self.checker.stop())

    def on_api_get(self, request):
        return flask.jsonify(self.checker.status())

    def _temperatures(self):
        now = self._printer.get_current_temperatures()
        return [(now[name].get("actual") or 0.0, now[name].get("target") or 0.0, limit)
                for name, limit in (("tool0", NOZZLE_WARM), ("bed", BED_WARM)) if name in now]

    # -- hooks. They run in OctoPrint's own threads -------------------------

    def on_received(self, comm, line, *args, **kwargs):
        self.checker.received(comm, line)
        return line

    def on_queuing(self, comm, phase, cmd, cmd_type, gcode, subcode=None, tags=None, *args, **kwargs):
        return (None,) if self.checker.queuing(comm, cmd, gcode, tags) else None

    def on_script(self, comm, script_type, script_name, *args, **kwargs):
        if script_type == "gcode" and script_name == "beforePrinterDisconnected":
            commands = self.checker.before_disconnect()
            if commands:
                return commands, None
        return None


__plugin_name__ = "Vibration Check"
__plugin_version__ = "1.0.0"
__plugin_description__ = "Checks the vibrations before a print and calibrates input shaping (Marlin M593)"
__plugin_author__ = "Ender 5 project"
__plugin_license__ = "GPLv3"
__plugin_pythoncompat__ = ">=3.7,<4"
__plugin_implementation__ = VibrationCheckPlugin()
__plugin_hooks__ = {
    # The number 1: before other plugins, so the time of each line is as exact as possible
    "octoprint.comm.protocol.gcode.received": (__plugin_implementation__.on_received, 1),
    "octoprint.comm.protocol.gcode.queuing": __plugin_implementation__.on_queuing,
    "octoprint.comm.protocol.scripts": __plugin_implementation__.on_script,
}
