import http.server
import io
import json
import logging
import os
import tempfile
import threading
import time
import unittest
from unittest import mock

from fakes import FakeClock, FakeOctoPrint, pw


class Guard(unittest.TestCase):
    def setUp(self):
        self.clock = FakeClock()
        self.octoprint = FakeOctoPrint()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.flag = os.path.join(folder.name, "reconnect")
        self.guard = pw.PrintGuard(self.octoprint, self.flag, self.clock)

    def test_nothing_happens_without_busy(self):
        self.guard.tick()
        self.guard.free()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, [])

    def test_busy_then_free(self):
        self.guard.busy()
        self.guard.tick()
        self.guard.busy()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["disconnect"])
        self.assertTrue(os.path.exists(self.flag))
        self.guard.free()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["disconnect", "connect"])
        self.guard.tick()
        self.assertFalse(self.guard.owes_connect)
        self.assertFalse(os.path.exists(self.flag))

    def test_released_after_60_s_without_busy(self):
        self.guard.busy()
        self.guard.tick()
        self.clock.sleep(50)
        self.guard.busy()
        self.clock.sleep(59)
        self.guard.tick()
        self.assertEqual(self.octoprint.now, pw.CLOSED)
        self.clock.sleep(1)
        self.guard.tick()
        self.assertEqual(self.octoprint.now, pw.READY)

    def test_every_state_while_held(self):
        for state, calls in ((pw.CONNECTING, 1), (pw.READY, 1), (pw.PRINTING, 1),
                             (pw.UNSURE, 1), (pw.CLOSED, 0), (pw.DOWN, 0), (pw.DENIED, 0)):
            with self.subTest(state):
                self.setUp()
                self.octoprint.now = state
                self.guard.busy()
                self.guard.tick()
                self.assertEqual(len(self.octoprint.calls), calls)
                self.assertTrue(self.guard.owes_connect)

    def test_octoprint_restarts_during_the_hold(self):
        self.guard.busy()
        self.guard.tick()
        self.octoprint.now = pw.DOWN
        self.guard.tick()
        self.octoprint.now = pw.CONNECTING      # it connects by itself at start
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["disconnect", "disconnect"])

    def test_octoprint_is_down_at_free(self):
        self.guard.busy()
        self.guard.tick()
        self.octoprint.now = pw.DOWN
        self.guard.free()
        self.guard.tick()
        self.assertTrue(self.guard.owes_connect)
        self.octoprint.now = pw.CLOSED
        self.guard.tick()
        self.assertEqual(self.octoprint.calls[-1], "connect")

    def test_failed_requests_are_repeated(self):
        self.octoprint.refuse = True
        self.guard.busy()
        self.guard.tick()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["disconnect"] * 2)
        self.octoprint.now = pw.CLOSED
        self.guard.free()
        self.guard.tick()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls[2:], ["connect"] * 2)
        self.octoprint.refuse = False
        self.guard.tick()
        self.guard.tick()
        self.assertFalse(self.guard.owes_connect)

    def test_a_connection_closed_by_the_screen_comes_back(self):
        """The screen may send "action:disconnect" to refuse a second print."""
        self.octoprint.now = pw.CLOSED
        self.guard.busy()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, [])
        self.guard.free()
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["connect"])

    def test_service_restarts_just_after_the_hold(self):
        """It must not end a print that OctoPrint has started by then."""
        self.guard.busy()
        self.guard.tick()
        self.guard.free()
        self.guard.tick()
        self.octoprint.now = pw.PRINTING
        self.guard = pw.PrintGuard(self.octoprint, self.flag, self.clock)
        self.guard.tick()
        self.assertEqual(self.octoprint.calls, ["disconnect", "connect"])

    def test_service_restarts_during_the_hold(self):
        self.guard.busy()
        self.guard.tick()
        self.guard = pw.PrintGuard(self.octoprint, self.flag, self.clock)
        self.octoprint.now = pw.READY           # somebody pressed Connect
        self.guard.tick()
        self.assertEqual(self.octoprint.now, pw.CLOSED)
        self.clock.sleep(60)
        self.guard.tick()
        self.assertEqual(self.octoprint.now, pw.READY)

    def test_thread_reacts_at_once(self):
        stop = threading.Event()
        thread = threading.Thread(target=self.guard.run, args=(stop,))
        thread.start()
        self.guard.busy()
        for _ in range(200):
            if self.octoprint.calls:
                break
            time.sleep(0.01)
        self.guard.free()
        for _ in range(200):
            if len(self.octoprint.calls) == 2:
                break
            time.sleep(0.01)
        stop.set()
        self.guard.wake()
        thread.join(5)
        self.assertEqual(self.octoprint.calls, ["disconnect", "connect"])


class PrinterPort(unittest.TestCase):
    LASTING = "/dev/serial/by-id/usb-STMicroelectronics_MARLIN_STM32G0B1RE_CDC_in_FS_Mode_1-if00"

    def find(self, links, plain=()):
        """links: name under by-id -> what it points to"""
        def listing(pattern):
            return list(links) if "by-id" in pattern else list(plain)
        with mock.patch.object(pw.glob, "glob", listing), \
                mock.patch.object(pw.os.path, "realpath", lambda path: links[path]):
            return pw.find_printer_ports()

    def test_lasting_name_is_preferred(self):
        self.assertEqual(self.find({self.LASTING: "/dev/ttyACM1"}, ["/dev/ttyACM1"]),
                         [self.LASTING])

    def test_other_devices_are_skipped(self):
        other = "/dev/serial/by-id/usb-Other_adapter-if00-port0"
        modem = "/dev/serial/by-id/usb-Another_modem-if00"
        self.assertEqual(self.find({other: "/dev/ttyUSB0", modem: "/dev/ttyACM0",
                                    self.LASTING: "/dev/ttyACM1"}), [self.LASTING])
        self.assertEqual(self.find({other: "/dev/ttyUSB0", modem: "/dev/ttyACM0"}), [modem])

    def test_without_lasting_names(self):
        self.assertEqual(self.find({}, ["/dev/ttyACM0"]), ["/dev/ttyACM0"])
        self.assertEqual(self.find({}), [])


KEY = "DummyApiKey0123456789"


class FakeServer(http.server.BaseHTTPRequestHandler):
    """Answers /api/connection like OctoPrint 2.0.3 or, with old=True, 1.11."""

    def log_message(self, *_args):
        pass

    def _answer(self, status, data=None):
        raw = b"" if data is None else json.dumps(data).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _refused(self):
        if self.server.status:
            self._answer(self.server.status)
        elif self.headers.get("X-Api-Key") != KEY:
            self._answer(403, {"error": "no"})
        else:
            return False
        return True

    def do_GET(self):
        if self._refused():
            return
        params = {"port": "/dev/ttyACM0", "baudrate": 115200}
        options = {"ports": [], "portPreference": "/dev/ttyACM0"} if self.server.old else {
            "connectors": [], "preferredConnector": {"connector": "serial", "parameters": params}}
        self._answer(200, {"current": {"state": self.server.state}, "options": options})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if self._refused():
            return
        self.server.posts.append(body)
        self._answer(204)


class Client(unittest.TestCase):
    def setUp(self):
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FakeServer)
        self.server.status, self.server.state, self.server.old = 0, "Operational", False
        self.server.posts = []
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.key_file = os.path.join(folder.name, "key")
        self.set_key(KEY + "\n")
        self.client = pw.OctoPrint(self.key_file, port=self.server.server_port)

    def set_key(self, key):
        with open(self.key_file, "w") as file:
            file.write(key)

    def test_states(self):
        for text, state in {
                "Offline": pw.CLOSED, "Offline after error": pw.CLOSED,
                "Offline (Error: no line)": pw.CLOSED, "Error": pw.CLOSED,
                "Detecting serial connection": pw.CONNECTING, "Connecting": pw.CONNECTING,
                "Opening serial connection": pw.CONNECTING, "Operational": pw.READY,
                "Starting": pw.PRINTING, "Printing": pw.PRINTING, "Pausing": pw.PRINTING,
                "Printing from SD": pw.PRINTING, "Paused": pw.PRINTING,
                "Resuming": pw.PRINTING, "Cancelling": pw.PRINTING,
                "Finishing": pw.PRINTING, "Sending file to SD": pw.PRINTING,
                "Transferring file to SD": pw.PRINTING, "Something new": pw.UNSURE}.items():
            self.server.state = text
            self.assertEqual(self.client.state(), state, text)
        for status, state in {503: pw.DOWN, 502: pw.DOWN, 403: pw.DENIED,
                              500: pw.UNSURE, 404: pw.UNSURE}.items():
            self.server.status = status
            self.assertEqual(self.client.state(), state, status)

    def test_not_running(self):
        self.server.shutdown()
        self.server.server_close()
        self.assertEqual(self.client.state(), pw.DOWN)

    def test_commands_for_octoprint_2(self):
        self.client.disconnect()
        self.client.connect()
        self.assertEqual(self.server.posts, [{"command": "disconnect"}, {
            "command": "connect", "connector": "serial",
            "parameters": {"port": "/dev/ttyACM0", "baudrate": 115200}}])

    def test_connect_for_octoprint_1(self):
        self.server.old = True
        self.client.connect()
        self.assertEqual(self.server.posts, [{"command": "connect"}])

    def test_error_state_is_closed_first(self):
        self.server.state = "Error"
        self.client.connect()
        self.assertEqual([p["command"] for p in self.server.posts], ["disconnect", "connect"])

    def test_bad_or_missing_key(self):
        for key in ("", "wrong-key-123456", "two\nlines-of-text", "caf\u00e9-123456"):
            self.set_key(key)
            self.assertEqual(self.client.state(), pw.DENIED)
            with self.assertRaises(pw.OctoPrintError):
                self.client.disconnect()
        os.remove(self.key_file)
        self.assertEqual(self.client.state(), pw.DENIED)

    def test_key_is_not_logged(self):
        output = io.StringIO()
        handler = logging.StreamHandler(output)
        pw.log.addHandler(handler)
        self.addCleanup(pw.log.removeHandler, handler)
        pw.log.propagate = False
        guard = pw.PrintGuard(self.client, None)
        guard.busy()
        self.server.status = 500
        guard.tick()
        self.server.status = 403
        guard.tick()
        self.assertIn("refuses the API key", output.getvalue())
        self.assertNotIn("DummyApiKey", output.getvalue())


if __name__ == "__main__":
    unittest.main()
