"""Stand-ins for hardware, NetworkManager and OctoPrint, with a fake clock."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import printer_wifi as pw  # noqa: E402


class FakeClock:
    """Time that only moves when somebody waits."""

    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds

    def wait(self, event, seconds):
        self.now += seconds
        return event.is_set()


class FakePort:
    """Collects what the Pi sends."""

    def __init__(self):
        self.data = b""

    def write(self, data):
        self.data += data

    def take(self):
        """Return the sent lines as text without checksum, and check each one."""
        data, self.data = self.data, b""
        lines = []
        for line in data.splitlines(keepends=True):
            assert line.endswith(b"\n") and len(line) <= pw.MAX_TO_SCREEN
            body, given = line[:-4], line[-3:-1]
            assert line[-4:-3] == b"*" and b"%02X" % pw.checksum(body) == given
            assert body.startswith(b"@W ")
            lines.append(body[3:].decode("ascii"))
        return lines


class FakeBackend(pw.Backend):
    """A small world of networks.

    world maps a name to a dict: password (None = open), signal, and what goes
    wrong: "" or "noaddr" or "stuck" (nothing ever happens) or "slow".
    """

    def __init__(self, clock, world):
        self.clock = clock
        self.world = world
        self.profiles = {}      # id -> dict(ssid, password, disk)
        self.order = []         # ids, last used first
        self.active = None      # id of the profile with an address
        self.radio = True
        self.locked = set()     # profiles that cannot be deleted
        self.fail = set()       # method names that raise BackendError
        self.during_wait = None     # called while joining
        self.log = []
        self.card = set()       # what a power cut would leave on the card, at worst
        self.card_history = []  # the same after every change
        self._next = 1
        self.scans = 0

    def _maybe_fail(self, name):
        if name in self.fail:
            raise pw.BackendError(name + ": org.example.Failed")

    def add_saved(self, ssid, password, active=False):
        profile = self._add(ssid, password, disk=True)
        self.card.add(profile)
        if active:
            self.active = profile
        return profile

    def _add(self, ssid, password, disk):
        profile = "/profile/%d" % self._next
        self._next += 1
        self.profiles[profile] = {"ssid": ssid, "password": password, "disk": disk}
        self.order.insert(0, profile)
        return profile

    def ssids(self):
        return sorted(p["ssid"] for p in self.profiles.values())

    # -- Backend ------------------------------------------------------------

    def status(self):
        self._maybe_fail("status")
        if not self.radio:
            return pw.Link("OFF", None, None)
        if self.active:
            return pw.Link("OK", self.profiles[self.active]["ssid"], "192.168.1.20")
        return pw.Link("IDLE", None, None)

    def networks(self):
        self._maybe_fail("networks")
        return [pw.Network(name, net.get("signal", 50), net.get(
                    "security", pw.OPEN if net.get("password") is None else pw.PASSWORD))
                for name, net in self.world.items() if not net.get("hidden")]

    def scan(self, timeout, cancel):
        self._maybe_fail("scan")
        self.scans += 1
        self.clock.sleep(min(timeout, 3.0))
        return self.networks()

    def saved(self):
        self._maybe_fail("saved")
        first = [self.active] if self.active else []
        return first + [p for p in self.order if p != self.active]

    def activate(self, profile):
        self._maybe_fail("activate")
        self.log.append(("activate", profile))
        saved = self.profiles[profile]
        net = self.world.get(saved["ssid"])
        ok = net and net.get("password") == saved["password"] and not net.get("problem")
        self.active = profile if ok else None

    def delete(self, profile):
        self._maybe_fail("delete")
        if profile in self.locked:
            raise pw.BackendError("Delete: org.example.PermissionDenied")
        self.log.append(("delete", profile))
        del self.profiles[profile]
        self.card.discard(profile)
        self.card_history.append(set(self.card))
        self.order.remove(profile)
        if self.active == profile:
            self.active = None

    def flush(self):
        """Only now a saved profile is safe. A deleted one may go at any time."""
        self.log.append(("flush",))
        self.card = {name for name, p in self.profiles.items() if p["disk"]}
        self.card_history.append(set(self.card))

    def start(self, ssid, password, hidden):
        self._maybe_fail("start")
        self.log.append(("start", hidden))
        self.active = None      # one radio: the old link is down while we try
        return FakeAttempt(self, ssid, password)


class FakeAttempt(pw.Attempt):
    def __init__(self, backend, ssid, password):
        self.backend = backend
        self.ssid, self.password = ssid, password
        self.profile = backend._add(ssid, password, disk=False)
        self.begin = backend.clock()
        self.closed = False
        backend.attempt = self

    def wait(self, timeout):
        backend = self.backend
        backend.clock.sleep(timeout)
        if backend.during_wait:
            backend.during_wait()
        net = backend.world.get(self.ssid)
        problem = net.get("problem", "") if net else ""
        used = backend.clock() - self.begin
        if net is None:
            return pw.Outcome("NOTFOUND", None) if used > 25 else None
        if problem == "stuck":
            return None
        if used < 2:
            return None
        if net.get("password") != self.password:
            return pw.Outcome("BADPASS", None)
        self.has_link = True
        if problem == "noaddr" or (problem == "slow" and used < 30):
            return None
        backend.active = self.profile
        return pw.Outcome("OK", "192.168.1.77")

    def save(self):
        self.backend._maybe_fail("save")
        self.backend.profiles[self.profile]["disk"] = True
        self.backend.card_history.append(set(self.backend.card))

    def drop(self):
        self.backend.delete(self.profile)

    def close(self):
        self.closed = True


class FakePlugin:
    """OctoPrint's plugin "vibration_check": a calibration that ends well, in a few seconds."""

    STEPS = [("HOMING", "X", 3), ("SHAKING", "X", 6), ("THINKING", "X", 2),
             ("HOMING", "Y", 3), ("SHAKING", "Y", 6), ("THINKING", "Y", 2), ("SAVING", "-", 2)]

    def __init__(self, clock):
        self.clock = clock
        self.begun = self.ended = None
        self.x = self.y = None

    def status(self):
        state, axis, percent = self.ended or ("IDLE", "-", 0)
        if self.begun is not None:
            passed, whole = self.clock() - self.begun, sum(step[2] for step in self.STEPS)
            percent = int(100 * passed / whole)
            for state, axis, seconds in self.STEPS:
                if passed < seconds:
                    break
                passed -= seconds
            else:
                self.begun, self.x, self.y = None, 45.07, 38.2
                state, axis, percent = self.ended = ("DONE", "-", 100)
        return {"state": state, "axis": axis, "percent": percent, "x": self.x, "y": self.y,
                "code": "", "text": "for people"}

    def command(self, command):
        if command == "start" and self.begun is None:
            self.begun = self.clock()
        elif command == "stop" and self.begun is not None:
            self.begun, self.ended = None, ("STOPPED", "-", 0)
        return self.status()


class FakeOctoPrint:
    """OctoPrint seen from outside: state, connect, disconnect, and the plugin."""

    def __init__(self, state=pw.READY, clock=None):
        self.now = state
        self.calls = []
        self.refuse = False
        self.plugin = FakePlugin(clock) if clock else None
        self.reply = None       # (status, data) or an exception, instead of the plugin's

    def request(self, method, path, body=None, timeout=5.0):
        assert path == "/api/plugin/vibration_check" and timeout < 2
        if isinstance(self.reply, Exception):
            raise self.reply
        if self.reply or not self.plugin:
            return self.reply or (404 if method == "GET" else 400, {})
        return 200, self.plugin.command(body["command"]) if body else self.plugin.status()

    def state(self, timeout=5.0):
        return self.now

    def disconnect(self):
        self.calls.append("disconnect")
        if self.refuse:
            raise pw.OctoPrintError("HTTP 500")
        self.now = pw.CLOSED

    def connect(self):
        self.calls.append("connect")
        if self.refuse:
            raise pw.OctoPrintError("HTTP 412")
        self.now = pw.READY


class Rig:
    """A complete service with fakes around it."""

    def __init__(self, world=None):
        self.clock = FakeClock()
        self.port = FakePort()
        self.backend = FakeBackend(self.clock, world if world is not None else {})
        self.logic = pw.JoinLogic(self.backend, self.clock, self.clock.wait)
        self.octoprint = FakeOctoPrint(clock=self.clock)
        self.guard = pw.PrintGuard(self.octoprint, None, self.clock)
        self.power = []
        self.service = pw.Service(
            self.port, self.logic, self.guard, self.octoprint,
            lambda: self.power.append("off"), lambda: "ender5.local",
            sleep=self.clock.sleep, clock=self.clock)

    def say(self, text):
        """Send one correct line from the screen."""
        self.service.receive(line(text))

    def ask(self, text):
        """Send a line, do the slow work, return the answer."""
        self.say(text)
        while self.service.run_job() or self.service.calibration.run_one():
            pass
        return self.port.take()


def line(text):
    body = ("@W " + text).encode("ascii")
    return body + b"*%02X\n" % pw.checksum(body)


def join_text(ssid, password):
    ssid = ssid if isinstance(ssid, bytes) else ssid.encode()
    secret = "-" if password is None else pw.to_hex(password.encode())
    return "JOIN %s %s" % (pw.to_hex(ssid), secret)
