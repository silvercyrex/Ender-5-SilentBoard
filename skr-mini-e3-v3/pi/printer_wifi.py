#!/usr/bin/env python3
"""Wi-Fi setup from the printer's touch screen.

Speaks the @W protocol (docs/PROTOCOL.md) on the GPIO serial port of a
Raspberry Pi. It joins Wi-Fi networks through NetworkManager's D-Bus API,
keeps OctoPrint from starting a print while the screen prints, passes the
vibration calibration on to OctoPrint's plugin, and shuts the Pi down when asked.

The parts are kept apart:
  1. Protocol        lines in and out, no hardware
  2. JoinLogic       what to do when joining works or fails, no hardware
  3. OctoPrint, PrintGuard   one print at a time
     Calibration     the vibration calibration in OctoPrint's plugin
  4. Service         connects the parts and answers the screen
  5. NetworkManager  the real Wi-Fi backend (needs Linux and python3-jeepney)
  6. Start-up        serial port, power off, command line

Rule for the whole file: a password, a network name or an API key is never
logged and never part of an exception text.
"""

import argparse
import collections
import glob
import http.client
import json
import logging
import os
import queue
import re
import signal
import socket
import sys
import threading
import time
import traceback
import uuid

log = logging.getLogger("printer-wifi")


# --------------------------------------------------------------------------
# 1. Protocol
# --------------------------------------------------------------------------

MAX_FROM_SCREEN = 220   # bytes, with the newline
MAX_TO_SCREEN = 98      # bytes, with the newline
MAX_NETWORKS = 20

OPEN, PASSWORD, UNSUPPORTED = 0, 1, 2   # the <security> field

STATE_WORDS = ("OFF", "IDLE", "JOINING", "OK", "BADPASS", "NOTFOUND",
               "NOADDR", "FAIL", "BUSY", "BYE")

_SIMPLE_WORDS = (b"SCAN", b"STATUS", b"FORGET", b"BUSY", b"FREE", b"POWEROFF")
_HEX_PAIRS = re.compile(rb"(?:[0-9A-F]{2})+\Z")
_CHECKSUM = re.compile(rb"[0-9A-F]{2}\Z")
_PRINTABLE = re.compile(rb"[\x20-\x7E]{8,63}\Z")
_RAW_KEY = re.compile(rb"[0-9A-Fa-f]{64}\Z")


class Secret:
    """A password that does not show up when it is printed or logged."""

    def __init__(self, data):
        self._data = bytearray(data)

    def text(self):
        return self._data.decode("ascii")

    def clear(self):
        """Overwrite our copy. Python and D-Bus may still hold short-lived ones."""
        wipe(self._data)

    def __repr__(self):
        return "<hidden>"

    __str__ = __repr__


def wipe(buffer):
    buffer[:] = bytes(len(buffer))


class Command:
    """One valid line from the screen."""

    def __init__(self, word, ssid=None, password=None, wish=None):
        self.word = word
        self.wish = wish            # "", "START" or "STOP", only for SHAPE
        self.ssid = ssid            # bytes, only for JOIN
        self.password = password    # Secret, or None for an open network

    def __repr__(self):
        return "<Command %s>" % self.word


def checksum(data):
    value = 0
    for byte in data:
        value ^= byte
    return value


def build_line(word, *fields):
    """Build one line for the screen, with checksum and newline."""
    body = " ".join(("@W", word) + tuple(str(f) for f in fields)).encode("ascii")
    line = body + b"*%02X\n" % checksum(body)
    if b"*" in body or b"\n" in body or len(line) > MAX_TO_SCREEN:
        raise ValueError("line cannot be sent")
    return line


def to_hex(data):
    return bytes(data).hex().upper()


class LineReader:
    """Collects bytes into lines. Drops lines that are too long."""

    def __init__(self, limit=MAX_FROM_SCREEN):
        self._limit = limit
        self._buffer = bytearray()
        self._too_long = False

    def feed(self, data):
        """Add received bytes. Returns the finished lines, without newline."""
        lines = []
        for byte in data:
            if byte == 0x0A:
                if not self._too_long:
                    if self._buffer.endswith(b"\r"):
                        self._buffer.pop()
                    lines.append(bytearray(self._buffer))
                self.reset()
            elif self._too_long:
                pass
            elif len(self._buffer) >= self._limit - 1:
                self.reset()
                self._too_long = True
            else:
                self._buffer.append(byte)
        return lines

    def reset(self):
        wipe(self._buffer)
        self._buffer.clear()
        self._too_long = False


def parse_line(line):
    """Return a Command, or None for anything that is not exactly right."""
    if len(line) < 7 or line[-3:-2] != b"*":
        return None
    body, given, args = line[:-3], line[-2:], []
    try:
        if (b"*" in body or not _CHECKSUM.match(given)
                or checksum(body) != int(given, 16)
                or not body.startswith(b"@W ")):
            return None
        fields = body[3:].split(b" ")
        word, args = bytes(fields[0]), fields[1:]
        if word == b"HELLO":
            return Command("HELLO") if args == [b"1"] else None
        if word in _SIMPLE_WORDS:
            return Command(word.decode()) if not args else None
        if word == b"JOIN" and len(args) == 2:
            return _parse_join(*args)
        if word == b"SHAPE" and args in ([], [b"START"], [b"STOP"]):
            return Command("SHAPE", wish=b"".join(args).decode())
        return None
    finally:
        for part in [body] + args:
            wipe(part)


def _parse_join(name_hex, password_hex):
    if not _HEX_PAIRS.match(name_hex) or len(name_hex) > 64:
        return None
    ssid = bytes.fromhex(name_hex.decode())
    if password_hex == b"-":
        return Command("JOIN", ssid, None)
    if not _HEX_PAIRS.match(password_hex) or len(password_hex) > 128:
        return None
    raw = bytearray.fromhex(password_hex.decode())
    good = _PRINTABLE.match(raw) or _RAW_KEY.match(raw)
    secret = Secret(raw) if good else None
    wipe(raw)
    return Command("JOIN", ssid, secret) if secret else None


# --------------------------------------------------------------------------
# 2. Join logic
# --------------------------------------------------------------------------

Network = collections.namedtuple("Network", "ssid signal security")
Link = collections.namedtuple("Link", "state ssid ip")      # state: a STATE word
Outcome = collections.namedtuple("Outcome", "word ip")      # word: a STATE word


class BackendError(Exception):
    """A Wi-Fi call failed. Holds only a short fixed text or a D-Bus error name."""


class Backend:
    """What JoinLogic needs from the Wi-Fi system.

    A profile is an opaque id. All methods may raise BackendError.
    """

    def status(self):
        """Return a Link. Must answer within about 1.5 s."""
        raise NotImplementedError

    def scan(self, timeout, cancel):
        """Look for networks. Return a list of Network, in any order."""
        raise NotImplementedError

    def networks(self):
        """Return the networks already known, without a new scan."""
        raise NotImplementedError

    def saved(self):
        """Return all saved Wi-Fi profiles. The one in use, or used last, is first."""
        raise NotImplementedError

    def activate(self, profile):
        """Start connecting to a saved profile. Do not wait."""
        raise NotImplementedError

    def delete(self, profile):
        raise NotImplementedError

    def start(self, ssid, password, hidden):
        """Start joining with a new profile kept in RAM. Return an Attempt."""
        raise NotImplementedError

    def flush(self):
        """Wait until saved and deleted profiles have really reached the card."""
        raise NotImplementedError


class Attempt:
    """One running try to join a network."""

    profile = None      # id of the new profile
    has_link = False    # True once the password was accepted

    def wait(self, timeout):
        """Return an Outcome, or None if nothing was decided in time."""
        raise NotImplementedError

    def save(self):
        """Write the profile to disk."""
        raise NotImplementedError

    def drop(self):
        """Remove the profile again."""
        raise NotImplementedError

    def close(self):
        """Free resources. Must not raise."""


def strongest_first(networks):
    """Each name once, with its strongest signal. No hidden names."""
    best = {}
    for net in networks:
        if not net.ssid.strip(b"\0") or len(net.ssid) > 32:
            continue
        if net.ssid not in best or net.signal > best[net.ssid].signal:
            best[net.ssid] = net
    return sorted(best.values(), key=lambda net: -net.signal)


class JoinLogic:
    JOIN_LIMIT = 34.0       # s, leaves time to save and answer within 40 s
    FIND_LIMIT = 8.0        # s of the JOIN_LIMIT for a scan before joining
    RESTORE_LIMIT = 30.0    # s to watch the old network come back
    RECONNECT_AFTER = 120.0
    RECONNECT_EVERY = 300.0

    def __init__(self, backend, clock=time.monotonic, wait=threading.Event.wait):
        self.backend = backend
        self.clock = clock
        self.wait = wait            # function(event, seconds), replaced in tests
        self.last_failure = None    # shown by STATUS until something works
        self._reconnect_at = None

    # -- status and list ----------------------------------------------------------

    def link(self):
        """The current state, with the last failure if we are not connected."""
        try:
            link = self.backend.status()
        except BackendError as err:
            log.warning("Wi-Fi status not available: %s", err)
            return Link("OFF", None, None)
        if link.state == "OK":
            self.last_failure = None
        elif link.state != "OFF" and self.last_failure:
            return Link(self.last_failure, None, None)
        return link

    def scan(self, timeout, cancel):
        try:
            return strongest_first(self.backend.scan(timeout, cancel))[:MAX_NETWORKS]
        except BackendError as err:
            log.warning("scan failed: %s", err)
            return []

    # -- joining ------------------------------------------------------------

    def join(self, ssid, password, report, cancel):
        """Try a network. Calls report(word, ip) once, unless cancelled.

        The old profile stays saved until the new network has an address and
        is saved itself. If joining fails, the old network is started again.
        The power may go off right after "OK": the new profile is on the card
        before the old one is deleted, so one of them always survives.
        """
        deadline = self.clock() + self.JOIN_LIMIT
        attempt, outcome, old, started = None, Outcome("FAIL", None), None, False
        try:
            old = next(iter(self.backend.saved()), None)
            seen = self._find(ssid, cancel)
            wrong = self._mismatch(seen, password)
            if wrong:
                outcome = Outcome(wrong, None)
            elif not cancel.is_set():
                started = True
                attempt = self.backend.start(
                    ssid, password.text() if password else None, hidden=seen is None)
                outcome = self._follow(attempt, deadline, seen, cancel)
                if outcome.word == "OK":
                    attempt.save()
        except BackendError as err:
            log.warning("join failed: %s", err)
            outcome = Outcome("FAIL", None)
        finally:
            if password:
                password.clear()

        try:
            if cancel.is_set() and outcome.word != "OK":    # the Pi is stopping
                if attempt:
                    self._drop(attempt)
                return
            log.info("join finished: %s", outcome.word)
            if outcome.word == "OK":
                self.last_failure = None
                report("OK", outcome.ip)
                self.backend.flush()    # can be slow, so only after the answer
                self._delete_all(keep=attempt.profile)
                self.backend.flush()
            else:
                self.last_failure = outcome.word
                report(outcome.word, None)
                if attempt:
                    self._drop(attempt)
                if started:
                    self._restore(old, cancel, check_first=attempt is None)
        finally:
            if attempt:
                attempt.close()

    def _find(self, ssid, cancel):
        for look in (self.backend.networks,
                     lambda: self.backend.scan(self.FIND_LIMIT, cancel)):
            try:
                for net in strongest_first(look()):
                    if net.ssid == ssid:
                        return net
            except BackendError as err:
                log.info("looking for the network: %s", err)
            if cancel.is_set():
                break
        return None

    @staticmethod
    def _mismatch(seen, password):
        """A result we can tell without trying, or None."""
        if seen is None:
            return None
        if seen.security == UNSUPPORTED:
            return "FAIL"
        if seen.security == PASSWORD and password is None:
            return "BADPASS"
        if seen.security == OPEN and password is not None:
            return "FAIL"       # do not trust an open twin of a locked network
        return None

    def _follow(self, attempt, deadline, seen, cancel):
        while not cancel.is_set():
            left = deadline - self.clock()
            if left <= 0:
                if attempt.has_link:
                    return Outcome("NOADDR", None)
                return Outcome("FAIL" if seen else "NOTFOUND", None)
            outcome = attempt.wait(min(left, 0.5))
            if outcome:
                return outcome
        return Outcome("FAIL", None)

    @staticmethod
    def _drop(attempt):
        try:
            attempt.drop()
        except BackendError as err:
            log.warning("could not remove the failed profile: %s", err)

    def _restore(self, old, cancel, check_first=False):
        """Go back to the old network and watch until it works."""
        if old is None:
            return
        try:
            if check_first and self.backend.status().state == "OK":
                return      # we never left it
            self.backend.activate(old)
            end = self.clock() + self.RESTORE_LIMIT
            while self.clock() < end and not self.wait(cancel, 0.5):
                if self.backend.status().state == "OK":
                    self.last_failure = None
                    log.info("back on the old network")
                    return
        except BackendError as err:
            log.warning("could not go back to the old network: %s", err)

    # -- saved networks -----------------------------------------------------

    def _delete_all(self, keep=None):
        """Delete every saved Wi-Fi profile except one. True if all are gone."""
        try:
            for profile in self.backend.saved():
                if profile != keep:
                    try:
                        self.backend.delete(profile)
                    except BackendError as err:
                        log.warning("could not remove a Wi-Fi profile: %s", err)
            return all(p == keep for p in self.backend.saved())
        except BackendError as err:
            log.warning("could not list the Wi-Fi profiles: %s", err)
            return False

    def forget(self):
        self.last_failure = None
        return "IDLE" if self._delete_all() else "FAIL"

    def keep_connected(self):
        """Call this now and then when idle.

        NetworkManager stops retrying a saved network after some failures, for
        example when the router restarts at a bad moment. Start it again.
        """
        now = self.clock()
        try:
            if self.backend.status().state != "IDLE":
                self._reconnect_at = None
            elif self._reconnect_at is None:
                self._reconnect_at = now + self.RECONNECT_AFTER
            elif now >= self._reconnect_at:
                self._reconnect_at = now + self.RECONNECT_EVERY
                profiles = self.backend.saved()
                if profiles:
                    log.info("not connected, trying the saved network again")
                    self.backend.activate(profiles[0])
        except BackendError as err:
            log.debug("reconnect check failed: %s", err)


# --------------------------------------------------------------------------
# 3. OctoPrint: one print at a time
# --------------------------------------------------------------------------

# What OctoPrint is doing. DOWN: not running or still starting, so no print.
DOWN, CLOSED, CONNECTING, READY, PRINTING, DENIED, UNSURE = (
    "down", "closed", "connecting", "ready", "printing", "denied", "unsure")

# Beginnings of OctoPrint's state texts, in lower case.
_STATE_TEXTS = (
    (("offline", "closed", "error"), CLOSED),
    (("detecting", "connecting", "opening"), CONNECTING),
    (("operational",), READY),
    (("starting", "printing", "pausing", "paused", "resuming", "cancelling",
      "finishing", "sending", "transferring"), PRINTING),
)


class OctoPrintError(Exception):
    """A request failed. The text never holds the key."""


class OctoPrint:
    """The few calls we need from OctoPrint's local REST API."""

    def __init__(self, key_file, host="127.0.0.1", port=5000):
        self.key_file = key_file
        self.host, self.port = host, port

    def _key(self):
        try:
            with open(self.key_file, encoding="ascii") as file:
                key = file.read().strip()
        except (OSError, UnicodeError):
            key = ""
        return key if re.fullmatch(r"[A-Za-z0-9_\-]{8,200}", key) else ""

    def request(self, method, path, body=None, timeout=5.0):
        """Return (status, data). Status 0 means nobody is listening."""
        headers = {"X-Api-Key": self._key(), "Content-Type": "application/json",
                   "X-OctoPrint-Api-Version": "2.0.0"}
        conn = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        try:
            conn.request(method, path, json.dumps(body) if body is not None else None,
                         headers)
            reply = conn.getresponse()
            raw = reply.read(2000000)
        except ConnectionRefusedError:
            return 0, {}
        except (OSError, http.client.HTTPException) as err:
            raise OctoPrintError(type(err).__name__) from None
        finally:
            conn.close()
        try:
            data = json.loads(raw) if raw else {}
        except ValueError:
            data = {}
        return reply.status, data if isinstance(data, dict) else {}

    def _connection(self, timeout):
        status, data = self.request("GET", "/api/connection", timeout=timeout)
        current = data.get("current")
        text = current.get("state") if isinstance(current, dict) else None
        if status in (0, 502, 503):
            return DOWN, data
        if status in (401, 403):
            return DENIED, data
        if status == 200 and isinstance(text, str):
            for starts, state in _STATE_TEXTS:
                if text.lower().startswith(starts):
                    return state, data
        return UNSURE, data

    def state(self, timeout=5.0):
        try:
            return self._connection(timeout)[0]
        except OctoPrintError:
            return UNSURE

    def _command(self, body, timeout):
        status, _ = self.request("POST", "/api/connection", body, timeout)
        if status != 204:
            raise OctoPrintError("HTTP %d" % status)

    def disconnect(self):
        # OctoPrint first empties its send queue, which can take 10 s.
        self._command({"command": "disconnect"}, timeout=12.0)

    def connect(self):
        """Connect with the port and speed saved in OctoPrint."""
        _, data = self._connection(5.0)
        current, options = data.get("current") or {}, data.get("options") or {}
        if str(current.get("state", "")).lower().startswith("error"):
            self.disconnect()       # an "Error" connection must be closed first
        body = {"command": "connect"}
        if "connectors" in options:     # OctoPrint 2.0 and newer
            preferred = options.get("preferredConnector") or {}
            body["connector"] = preferred.get("connector") or "serial"
            body["parameters"] = preferred.get("parameters") or {}
        self._command(body, timeout=12.0)


class PrintGuard:
    """Keeps OctoPrint away from the printer while the screen prints.

    While held, OctoPrint is disconnected from the printer. It then still
    stores uploads but cannot start them. This is checked again every two
    seconds, so it also holds after OctoPrint restarts or somebody presses
    Connect. Afterwards OctoPrint is always connected again, whoever
    disconnected it: the screen may do that too, when OctoPrint starts a print
    of its own. A small file in RAM remembers that, in case this service
    restarts.
    """

    HOLD = 60.0             # s without BUSY until the hold ends
    CHECK_HELD = 2.0
    CHECK_OWED = 10.0

    def __init__(self, octoprint, flag_file=None, clock=time.monotonic):
        self.octoprint = octoprint
        self.flag_file = flag_file
        self.clock = clock
        self._lock = threading.Lock()
        self._wake = threading.Event()
        self._held_until = None
        self._last_seen = None
        self._last_problem = None
        self.owes_connect = bool(flag_file and os.path.exists(flag_file))
        if self.owes_connect:       # we were restarted during a hold
            self._held_until = self.clock() + self.HOLD

    def busy(self):
        with self._lock:
            if self._held_until is None:
                log.info("the screen is printing, holding OctoPrint")
            self._held_until = self.clock() + self.HOLD
        self._wake.set()

    def free(self):
        with self._lock:
            if self._held_until is not None:
                log.info("the screen has finished printing")
            self._held_until = None
        self._wake.set()

    def held(self):
        with self._lock:
            if self._held_until is not None and self.clock() >= self._held_until:
                log.info("no word from the screen for 60 s, releasing OctoPrint")
                self._held_until = None
            return self._held_until is not None

    def _set_owed(self, value):
        self.owes_connect = value
        self._write_flag(value)

    def _write_flag(self, value):
        if not self.flag_file or value == os.path.exists(self.flag_file):
            return
        try:
            if value:
                with open(self.flag_file, "w"):
                    pass
            else:
                os.remove(self.flag_file)
        except OSError as err:
            log.warning("cannot update the hold file: %s", type(err).__name__)

    def tick(self):
        """Do one step. Safe to call at any time."""
        held = self.held()
        if not held and not self.owes_connect:
            return
        state = self.octoprint.state()
        if state != self._last_seen:
            self._last_seen = state
            if state == DENIED:
                log.error("OctoPrint refuses the API key. See the README, step 7.")
            else:
                log.info("OctoPrint is %s", state)
        try:
            if held:
                self._set_owed(True)
                if state in (CONNECTING, READY, PRINTING, UNSURE):
                    if state == PRINTING:
                        log.warning("OctoPrint started a print too, stopping it")
                    self.octoprint.disconnect()
            elif state in (READY, PRINTING):
                self._set_owed(False)
            elif state == CLOSED and not self.held():
                self.octoprint.connect()
                # A restart of this service must not start a new hold now.
                self._write_flag(False)
            self._last_problem = None
        except OctoPrintError as err:
            if str(err) != self._last_problem:
                self._last_problem = str(err)
                log.warning("OctoPrint did not accept the request: %s", err)

    def run(self, stop):
        while not stop.is_set():
            if self.held():
                wait = self.CHECK_HELD
            else:
                wait = self.CHECK_OWED if self.owes_connect else 60.0
            self._wake.wait(wait)
            self._wake.clear()
            run_safely(self.tick)

    def wake(self):
        self._wake.set()


class Calibration:
    """Passes the screen's wishes on to OctoPrint's plugin "vibration_check".

    The screen asks once per second and wants each answer within 2 seconds, so
    this has its own thread. The plugin does the work and knows the state.
    """

    PATH = "/api/plugin/vibration_check"
    TIMEOUT = 1.5           # s
    KEEP = 60.0             # s to show why a START was refused here
    PATIENCE = 10.0         # s to repeat the last answer if OctoPrint is slow

    STATES = ("NONE", "IDLE", "HOMING", "SHAKING", "THINKING", "SAVING",
              "DONE", "FAILED", "STOPPED")
    ACTIVE = ("HOMING", "SHAKING", "THINKING", "SAVING")

    def __init__(self, octoprint, guard, answer, clock=time.monotonic):
        self.octoprint = octoprint
        self.guard = guard
        self.answer = answer        # function(state, axis, percent, x, y, code)
        self.clock = clock
        self._wishes = queue.Queue()
        self._last = None           # (time, fields) of the last good answer
        self._refused = None        # the same for a START that never got to the plugin
        self._last_problem = None

    # -- questions from the screen ------------------------------------------

    def wish(self, wish):
        """Called for each line. Never waits."""
        if wish or self._wishes.empty():    # one waiting answer is enough
            self._wishes.put(wish)

    def run(self, stop):
        while not stop.is_set():
            self.run_one(timeout=15.0)

    def run_one(self, timeout=0.0):
        try:
            wish = self._wishes.get(timeout=timeout) if timeout \
                else self._wishes.get_nowait()
        except queue.Empty:
            return False
        if wish is not None:
            fields = []
            if not run_safely(lambda: fields.extend(self.ask(wish))):
                fields = self._none("NOOCTO")
            self.answer(*fields)
        return True

    def wake(self):
        self._wishes.put(None)

    # -- the plugin ---------------------------------------------------------

    @staticmethod
    def _none(code):
        return ["NONE", "-", 0, 0, 0, code]

    def _failed(self, code):
        fields = ["FAILED", "-", 0, 0, 0, code]
        self._refused = self.clock(), fields
        return fields

    def ask(self, wish):
        """Return the fields of the answer line."""
        if wish == "START":
            self._refused = None
            if self.guard.held():       # the screen prints from its own stick
                return self._failed("PRINTING")
        if wish:
            status, data = self._request("POST", {"command": wish.lower()})
        else:
            status, data = self._request("GET")
        if status == 200 and data.get("state") in self.STATES:
            fields = self._fields(data)
            self._last = self.clock(), fields
            if fields[0] in self.ACTIVE or wish:
                self._refused = None
            if self._refused and self.clock() - self._refused[0] < self.KEEP:
                return self._refused[1]
            return fields
        if status in (200, 400, 404):   # OctoPrint runs, but without the plugin
            return self._failed("NOPLUGIN") if wish == "START" else self._none("NOPLUGIN")
        if status is None and self._last and self.clock() - self._last[0] < self.PATIENCE:
            return self._last[1]        # it is only slow. It calculates, for example
        return self._none("NOOCTO")

    def _request(self, method, body=None):
        """Return (status, data). Status None: no answer in time."""
        try:
            status, data = self.octoprint.request(method, self.PATH, body, timeout=self.TIMEOUT)
            problem = None if status in (200, 400, 404) else "HTTP %d" % status
        except OctoPrintError as err:
            status, data, problem = None, {}, str(err)
        if problem != self._last_problem:
            self._last_problem = problem
            if problem:
                log.warning("the vibration plugin gave no answer: %s", problem)
        return status, data

    def _fields(self, data):
        def number(name, factor, most):
            value = data.get(name)
            good = isinstance(value, (int, float)) and 0 <= value * factor <= most
            return int(round(value * factor)) if good else 0

        def word(name, pattern):
            value = data.get(name)
            return value if isinstance(value, str) and re.fullmatch(pattern, value) else "-"

        return [data["state"], word("axis", "[XY]"), number("percent", 1, 100),
                number("x", 10, 9999), number("y", 10, 9999), word("code", "[A-Z]{1,12}")]

    def active(self):
        """True if a calibration runs. Raises OctoPrintError if that is not known."""
        status, data = self.octoprint.request("GET", self.PATH, timeout=self.TIMEOUT)
        return status == 200 and data.get("state") in self.ACTIVE


def run_safely(function, *args):
    """Run it and log a crash by type and line only, never the message."""
    try:
        function(*args)
        return True
    except Exception as err:    # noqa: a thread must not die
        frame = traceback.extract_tb(err.__traceback__)[-1]
        log.error("unexpected %s in %s line %d", type(err).__name__,
                  frame.name, frame.lineno)
        return False


# --------------------------------------------------------------------------
# 4. Service
# --------------------------------------------------------------------------

class Service:
    """Answers the screen. Quick words at once, slow ones on a worker thread."""

    SCAN_LIMIT = 13.0       # s, the list must be finished within 15 s
    AP_PAUSE = 0.020
    POWER_CHECK = 1.6       # s, POWEROFF must be answered within 2 s

    def __init__(self, port, logic, guard, octoprint, power_off, host_name,
                 sleep=time.sleep, clock=time.monotonic):
        self.port = port
        self.logic = logic
        self.guard = guard
        self.octoprint = octoprint
        self.power_off = power_off      # function, shuts the Pi down
        self.host_name = host_name      # function, returns "ender5.local"
        self.sleep = sleep
        self.calibration = Calibration(octoprint, guard,
                                       lambda *fields: self.send("SHAPE", *fields),
                                       clock)
        self.reader = LineReader()
        self._write_lock = threading.RLock()
        self._jobs = queue.Queue()
        self._cancel = threading.Event()    # belongs to the newest job
        self._scanning = False
        self._joining = False
        self._closing = False
        self._power_check = False

    # -- sending ------------------------------------------------------------

    def send(self, word, *fields, cancel=None):
        """Send one line, unless the job it belongs to was cancelled."""
        with self._write_lock:
            if self._closing or (cancel is not None and cancel.is_set()):
                return False
            self.port.write(build_line(word, *fields))
            return True

    def _send_ok(self, ssid, ip):
        name = self.host_name()
        with self._write_lock:      # keep the four lines together
            self.send("STATE", "OK")
            self.send("SSID", to_hex(ssid))
            self.send("IP", ip)
            self.send("NAME", name)

    # -- receiving ----------------------------------------------------------

    def receive(self, data):
        """Give received bytes to the service."""
        for line in self.reader.feed(data):
            command = parse_line(line)
            wipe(line)
            if command and not self._closing:
                run_safely(self.handle, command)

    def handle(self, command):
        word = command.word
        if word == "HELLO":
            self.send("HELLO", 1, "PI")
        elif word == "STATUS":
            self._answer_status()
        elif word == "BUSY":
            self.guard.busy()
        elif word == "FREE":
            self.guard.free()
        elif word == "POWEROFF":
            self._start_power_off()
        elif word == "SHAPE":
            self.calibration.wish(command.wish)
        else:
            self._start_job(command)

    def _answer_status(self):
        if self._joining:
            self.send("STATE", "JOINING")
            return
        link = self.logic.link()
        with self._write_lock:
            if self._joining:
                self.send("STATE", "JOINING")
            elif link.state == "OK":
                self._send_ok(link.ssid, link.ip)
            else:
                self.send("STATE", link.state)

    def _start_job(self, command):
        word = command.word
        with self._write_lock:
            if self._joining:
                self.send("STATE", "BUSY")
                if command.password:
                    command.password.clear()
                return
            if word == "SCAN" and self._scanning:
                return      # the running scan will answer
            self._cancel.set()          # stop a scan or a wait for the old network
            self._cancel = threading.Event()
            self._scanning = word == "SCAN"
            if word == "JOIN":
                self._joining = True
                self.send("STATE", "JOINING")
            log.info("%s from the screen", word)
            self._jobs.put((command, self._cancel))

    # -- slow jobs ----------------------------------------------------------

    def run_worker(self, stop):
        while not stop.is_set():
            self.run_job(timeout=15.0)

    def run_job(self, timeout=0.0):
        """Do one waiting job, or look after the connection if there is none."""
        try:
            command, cancel = self._jobs.get(timeout=timeout) if timeout \
                else self._jobs.get_nowait()
        except queue.Empty:
            run_safely(self.logic.keep_connected)
            return False
        if command is None:
            return False
        work = {"SCAN": self._scan, "JOIN": self._join, "FORGET": self._forget}
        if not run_safely(work[command.word], command, cancel):
            self._after_crash(command, cancel)
        return True

    def stop_worker(self):
        self._cancel.set()
        self._jobs.put((None, None))

    def _after_crash(self, command, cancel):
        if command.word == "SCAN":
            self._finish_scan(cancel, 0)
        elif command.word == "JOIN" and self._joining:
            self._report("FAIL", None, command)
        elif command.word == "FORGET":
            self.send("STATE", "FAIL", cancel=cancel)

    def _scan(self, command, cancel):
        networks = self.logic.scan(self.SCAN_LIMIT, cancel)
        for number, net in enumerate(networks):
            signal_percent = max(0, min(100, int(net.signal)))
            if not self.send("AP", number, signal_percent, net.security,
                             to_hex(net.ssid), cancel=cancel):
                return
            self.sleep(self.AP_PAUSE)
        self._finish_scan(cancel, len(networks))

    def _finish_scan(self, cancel, count):
        with self._write_lock:
            if self.send("END", count, cancel=cancel):
                self._scanning = False

    def _join(self, command, cancel):
        self.logic.join(command.ssid, command.password,
                        lambda word, ip: self._report(word, ip, command), cancel)

    def _report(self, word, ip, command):
        with self._write_lock:
            self._joining = False
            if word == "OK":
                self._send_ok(command.ssid, ip)
            else:
                self.send("STATE", word)

    def _forget(self, command, cancel):
        self.send("STATE", self.logic.forget(), cancel=cancel)
        self.logic.backend.flush()

    # -- power off ----------------------------------------------------------

    def _start_power_off(self):
        if self._power_check:
            return
        self._power_check = True
        threading.Thread(target=run_safely, args=(self._power_off,),
                         name="power", daemon=True).start()

    def _power_off(self):
        try:
            answer = []

            def look():
                state = self.octoprint.state(self.POWER_CHECK)
                if state == READY and self.calibration.active():
                    state = "calibrating"
                answer.append(state)

            check = threading.Thread(target=run_safely, args=(look,), daemon=True)
            check.start()
            check.join(self.POWER_CHECK)
            state = answer[0] if answer else UNSURE
            # If we cannot tell whether OctoPrint prints, do not switch it off.
            if state not in (DOWN, CLOSED, CONNECTING, READY):
                log.info("power off refused, OctoPrint is %s", state)
                self.send("STATE", "BUSY")
                return
            with self._write_lock:
                self.send("STATE", "BYE")
                self._closing = True
            self._cancel.set()
            log.info("power off")
            self.sleep(0.2)     # let the answer leave the serial port
            if not run_safely(self.power_off):
                self._closing = self._joining = self._scanning = False
        finally:
            self._power_check = False


# --------------------------------------------------------------------------
# 5. NetworkManager backend
# --------------------------------------------------------------------------

NM = "org.freedesktop.NetworkManager"
NM_PATH = "/org/freedesktop/NetworkManager"
SETTINGS_PATH = NM_PATH + "/Settings"
IF_SETTINGS = NM + ".Settings"
IF_PROFILE = NM + ".Settings.Connection"
IF_DEVICE = NM + ".Device"
IF_WIFI = NM + ".Device.Wireless"
IF_AP = NM + ".AccessPoint"
IF_ACTIVE = NM + ".Connection.Active"
IF_IP4 = NM + ".IP4Config"
WIFI_TYPE = "802-11-wireless"
NO_PATH = "/"

DEVICE_IS_WIFI = 2
DEV_UNMANAGED, DEV_UNAVAILABLE, DEV_DISCONNECTED, DEV_PREPARE = 10, 20, 30, 40
DEV_NEED_AUTH, DEV_IP_CONFIG, DEV_ACTIVATED = 60, 70, 100
DEV_DEACTIVATING, DEV_FAILED = 110, 120
ACTIVE_UP, ACTIVE_DOWN = 2, 4

REASON_NO_SECRETS, REASON_SUPPLICANT_DISCONNECT, REASON_NEW_ACTIVATION = 7, 8, 60
REASON_WORDS = {
    REASON_NO_SECRETS: "BADPASS",
    53: "NOTFOUND",                     # SSID not found
    5: "NOADDR", 6: "NOADDR",           # IP configuration not available / expired
    15: "NOADDR", 16: "NOADDR", 17: "NOADDR",   # DHCP failed
    64: "NOADDR",                       # address already in use
}

KEY_PSK, KEY_OWE_TRANSITION, KEY_ANY = 0x0100, 0x1000, 0xFF00
AP_PRIVACY = 0x1
PROFILE_EXTERNAL = 0x08     # made by another program, not a saved network


def security_from_flags(flags, wpa, rsn):
    """Turn NetworkManager's access point flags into the <security> field."""
    keys = wpa | rsn
    if keys & KEY_PSK:
        return PASSWORD
    if keys & KEY_ANY & ~KEY_OWE_TRANSITION:
        return UNSUPPORTED      # company login, WPA3 only, or OWE
    if keys & KEY_OWE_TRANSITION:
        return OPEN             # open, with an encrypted twin
    if flags & AP_PRIVACY or keys:
        return UNSUPPORTED      # WEP or something unknown
    return OPEN


def outcome_from_change(new, reason, has_password, started):
    """Turn one device state change into an Outcome word, or None.

    started: the device has begun with our profile. Before that, changes
    still belong to the old connection.
    """
    if new == DEV_FAILED:
        word = REASON_WORDS.get(reason, "FAIL")
        return "FAIL" if word == "BADPASS" and not has_password else word
    if new == DEV_NEED_AUTH and reason == REASON_SUPPLICANT_DISCONNECT and has_password:
        return "BADPASS"        # the router ended the handshake
    if new == DEV_ACTIVATED and started:
        return "OK"
    if started and new in (DEV_UNMANAGED, DEV_UNAVAILABLE, DEV_DISCONNECTED,
                           DEV_DEACTIVATING):
        return "FAIL"           # somebody stopped it
    return None


def new_profile(ssid, password, hidden, profile_uuid):
    """The settings for a new network, in D-Bus form: name: (type, value)."""
    profile = {
        "connection": {
            "id": ("s", "printer-wifi"),
            "uuid": ("s", profile_uuid),
            "type": ("s", WIFI_TYPE),
            "autoconnect": ("b", True),
            "autoconnect-retries": ("i", 0),    # keep trying
        },
        WIFI_TYPE: {
            "ssid": ("ay", bytes(ssid)),
            "mode": ("s", "infrastructure"),
            "hidden": ("b", bool(hidden)),
            "powersave": ("u", 2),              # off: steadier uploads
        },
        # The screen and OrcaSlicer need an IPv4 address, so insist on one.
        "ipv4": {"method": ("s", "auto"), "may-fail": ("b", False)},
        "ipv6": {"method": ("s", "auto")},
    }
    if password is not None:
        profile[WIFI_TYPE + "-security"] = {
            "key-mgmt": ("s", "wpa-psk"), "psk": ("s", password)}
    return profile


class SystemBus:
    """Small helper around one jeepney connection to the system bus."""

    def __init__(self):
        import jeepney
        from jeepney.io.blocking import open_dbus_connection
        self.jeepney = jeepney
        try:
            self.conn = open_dbus_connection(bus="SYSTEM", auth_timeout=2.0)
        except Exception:
            raise BackendError("no D-Bus connection") from None

    def call(self, service, path, interface, method, signature=None, args=(),
             timeout=3.0):
        """Call a method and return the reply as a tuple.

        Errors carry only the D-Bus error name. The original exception could
        hold the arguments, and with them the password.
        """
        jeepney = self.jeepney
        try:
            address = jeepney.DBusAddress(path, bus_name=service, interface=interface)
            message = jeepney.new_method_call(address, method, signature, args)
            reply = self.conn.send_and_get_reply(message, timeout=timeout)
        except Exception as err:
            raise BackendError("%s: %s" % (method, type(err).__name__)) from None
        if reply.header.message_type == jeepney.MessageType.error:
            name = reply.header.fields.get(jeepney.HeaderFields.error_name, "error")
            raise BackendError("%s: %s" % (method, name))
        return reply.body

    def close(self):
        try:
            self.conn.close()
        except Exception:
            pass


class NetworkManager(Backend):
    """Talks to NetworkManager. Every thread gets its own bus connection."""

    def __init__(self, bus_factory=SystemBus, clock=time.monotonic, sleep=time.sleep):
        self.bus_factory = bus_factory
        self.clock, self.sleep = clock, sleep
        self._local = threading.local()

    # -- D-Bus --------------------------------------------------------------

    def _call(self, path, interface, method, signature=None, args=(), timeout=3.0):
        limit = getattr(self._local, "deadline", None)
        if limit is not None:
            timeout = min(timeout, limit - self.clock())
            if timeout <= 0:
                raise BackendError("too slow")
        bus = getattr(self._local, "bus", None)
        if bus is None:
            bus = self._local.bus = self.bus_factory()
        try:
            return bus.call(NM, path, interface, method, signature, args, timeout)
        except BackendError as err:
            if ": org." not in str(err):    # not a normal D-Bus error reply
                bus.close()
                self._local.bus = None
            raise

    def _get(self, path, interface, name):
        reply = self._call(path, "org.freedesktop.DBus.Properties", "Get", "ss",
                           (interface, name))
        return reply[0][1]

    def _get_all(self, path, interface):
        reply = self._call(path, "org.freedesktop.DBus.Properties", "GetAll", "s",
                           (interface,))
        return {name: value for name, (_, value) in reply[0].items()}

    # -- device -------------------------------------------------------------

    def device(self):
        for path in self._call(NM_PATH, NM, "GetDevices")[0]:
            if self._get(path, IF_DEVICE, "DeviceType") == DEVICE_IS_WIFI:
                return path
        raise BackendError("no Wi-Fi device")

    def _enable_radio(self):
        if not self._get(NM_PATH, NM, "WirelessEnabled"):
            log.info("switching Wi-Fi on")
            self._call(NM_PATH, "org.freedesktop.DBus.Properties", "Set", "ssv",
                       (NM, "WirelessEnabled", ("b", True)))
            self.sleep(2.0)

    def status(self):
        self._local.deadline = self.clock() + 1.5
        try:
            general = self._get_all(NM_PATH, NM)
            if not (general.get("WirelessEnabled") and
                    general.get("WirelessHardwareEnabled")):
                return Link("OFF", None, None)
            props = self._get_all(self.device(), IF_DEVICE)
            state = props["State"]
            if state <= DEV_UNMANAGED:
                return Link("OFF", None, None)
            if DEV_PREPARE <= state < DEV_ACTIVATED:
                return Link("JOINING", None, None)
            if state != DEV_ACTIVATED:
                return Link("IDLE", None, None)
            ip = self._address(props["Ip4Config"])
            if not ip:
                return Link("NOADDR", None, None)
            profile = self._get(props["ActiveConnection"], IF_ACTIVE, "Connection")
            settings = self._call(profile, IF_PROFILE, "GetSettings")[0]
            return Link("OK", bytes(settings[WIFI_TYPE]["ssid"][1]), ip)
        except KeyError:
            raise BackendError("unexpected answer") from None
        finally:
            self._local.deadline = None

    def _address(self, config):
        if config == NO_PATH:
            return None
        for entry in self._get(config, IF_IP4, "AddressData"):
            if "address" in entry:
                return entry["address"][1]
        return None

    # -- networks -----------------------------------------------------------

    def scan(self, timeout, cancel):
        end = self.clock() + timeout
        self._enable_radio()
        device = self.device()
        before = self._get(device, IF_WIFI, "LastScan")
        try:
            self._call(device, IF_WIFI, "RequestScan", "a{sv}", ({},))
        except BackendError as err:
            # Refused right after another scan, or while one is running.
            log.info("no new scan: %s", err)
            end = min(end, self.clock() + 4.0)
        while self.clock() < end and not cancel.is_set():
            if self._get(device, IF_WIFI, "LastScan") != before:
                break
            self.sleep(0.3)
        return self.networks()

    def networks(self):
        found = []
        for path in self._call(self.device(), IF_WIFI, "GetAllAccessPoints")[0]:
            try:
                ap = self._get_all(path, IF_AP)
                found.append(Network(
                    bytes(ap["Ssid"]), ap["Strength"],
                    security_from_flags(ap["Flags"], ap["WpaFlags"], ap["RsnFlags"])))
            except (BackendError, KeyError):
                continue        # it has just disappeared
        return found

    # -- saved profiles -----------------------------------------------------

    def saved(self):
        active = None
        try:
            connection = self._get(self.device(), IF_DEVICE, "ActiveConnection")
            if connection != NO_PATH:
                active = self._get(connection, IF_ACTIVE, "Connection")
        except BackendError:
            pass
        found = []
        for path in self._call(SETTINGS_PATH, IF_SETTINGS, "ListConnections")[0]:
            try:
                settings = self._call(path, IF_PROFILE, "GetSettings")[0]
                general = settings["connection"]
                if general["type"][1] != WIFI_TYPE:
                    continue
                if self._get(path, IF_PROFILE, "Flags") & PROFILE_EXTERNAL:
                    continue
            except (BackendError, KeyError):
                continue        # it has just been removed
            last_used = general.get("timestamp", ("t", 0))[1]
            found.append((path != active, -last_used, path))
        return [path for _, _, path in sorted(found)]

    def activate(self, profile):
        self._call(NM_PATH, NM, "ActivateConnection", "ooo",
                   (profile, self.device(), NO_PATH), timeout=5.0)

    def delete(self, profile):
        self._call(profile, IF_PROFILE, "Delete", timeout=5.0)

    def delete_uuid(self, profile_uuid):
        path = self._call(SETTINGS_PATH, IF_SETTINGS, "GetConnectionByUuid", "s",
                          (profile_uuid,))[0]
        self.delete(path)

    def flush(self):
        # NetworkManager does not force a new profile file onto the card itself.
        os.sync()

    # -- joining ------------------------------------------------------------

    def start(self, ssid, password, hidden):
        self._enable_radio()
        return NetworkManagerAttempt(self, self.device(), ssid, password, hidden)


class NetworkManagerAttempt(Attempt):
    """Follows one activation by the device's StateChanged signals."""

    def __init__(self, manager, device, ssid, password, hidden):
        self.manager = manager
        self.device = device
        self.uuid = str(uuid.uuid4())
        self._has_password = password is not None
        self._started = False
        self._changes = collections.deque()
        self._last_check = manager.clock()
        self.bus = manager.bus_factory()    # own connection, for the signals
        try:
            self._listen()
            reply = self.bus.call(
                NM, NM_PATH, NM, "AddAndActivateConnection2",
                "a{sa{sv}}ooa{sv}",
                (new_profile(ssid, password, hidden, self.uuid), device, NO_PATH,
                 {"persist": ("s", "memory")}), timeout=8.0)
            self.profile, self._active = reply[0], reply[1]
        except BackendError:
            # It may exist all the same, for example after a time-out.
            try:
                manager.delete_uuid(self.uuid)
            except BackendError:
                pass
            self.close()
            raise

    def _listen(self):
        rule = {"type": "signal", "interface": IF_DEVICE, "member": "StateChanged",
                "path": self.device}
        match = self.bus.jeepney.MatchRule
        self.bus.conn.filter(match(**rule), queue=self._changes)
        self.bus.call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                      "org.freedesktop.DBus", "AddMatch", "s",
                      (match(sender=NM, **rule).serialise(),))

    def wait(self, timeout):
        end = self.manager.clock() + timeout
        while True:
            left = end - self.manager.clock()
            if not self._changes:
                if left <= 0:
                    return self._check_active()
                try:
                    self.bus.conn.recv_messages(timeout=left)
                except TimeoutError:
                    pass
                except Exception as err:
                    raise BackendError("signals: " + type(err).__name__) from None
                continue
            new, _old, reason = self._changes.popleft().body
            if reason == REASON_NEW_ACTIVATION:
                self._started = False   # the old connection makes room for ours
                continue
            if DEV_PREPARE <= new < DEV_ACTIVATED:
                self._started = True
            if new >= DEV_IP_CONFIG and new < DEV_ACTIVATED:
                self.has_link = True
            word = outcome_from_change(new, reason, self._has_password, self._started)
            if word == "OK":
                if self.manager._get(self._active, IF_ACTIVE, "State") == ACTIVE_UP:
                    return self._joined()
            elif word:
                log.info("NetworkManager state %d, reason %d", new, reason)
                return Outcome(word, None)

    def _joined(self):
        ip = self.manager._address(
            self.manager._get(self._active, IF_ACTIVE, "Ip4Config"))
        return Outcome("OK", ip) if ip else Outcome("NOADDR", None)

    def _check_active(self):
        """Every two seconds: ask, in case a signal was missed."""
        now = self.manager.clock()
        if now - self._last_check < 2.0:
            return None
        self._last_check = now
        try:
            state = self.manager._get(self._active, IF_ACTIVE, "State")
        except BackendError as err:
            if "Unknown" in str(err):       # the activation is gone
                return Outcome("FAIL", None)
            raise
        if state == ACTIVE_UP:
            return self._joined()
        return Outcome("FAIL", None) if state == ACTIVE_DOWN else None

    def save(self):
        self.manager._call(self.profile, IF_PROFILE, "Save", timeout=4.0)

    def drop(self):
        self.manager.delete(self.profile)

    def close(self):
        self.bus.close()


# --------------------------------------------------------------------------
# 6. Start-up
# --------------------------------------------------------------------------

def host_name():
    """The name other computers can use, for example ender5.local."""
    name = ""
    try:
        bus = SystemBus()
        try:    # Avahi knows it best: it adds a number if the name is taken
            name = bus.call("org.freedesktop.Avahi", "/", "org.freedesktop.Avahi.Server",
                            "GetHostNameFqdn", timeout=0.5)[0]
        finally:
            bus.close()
    except (BackendError, ImportError):
        pass
    if not re.fullmatch(r"[A-Za-z0-9.\-]{1,80}", name):
        name = re.sub(r"[^A-Za-z0-9\-]", "", socket.gethostname().split(".")[0])[:63]
        name += ".local"
    return name


def power_off():
    """Ask systemd-logind for a normal shutdown."""
    bus = SystemBus()
    try:
        bus.call("org.freedesktop.login1", "/org/freedesktop/login1",
                 "org.freedesktop.login1.Manager", "PowerOff", "b", (False,),
                 timeout=10.0)
    finally:
        bus.close()


class SerialPort:
    """The GPIO serial port. Opens it again after an error."""

    def __init__(self, device):
        import serial
        self._serial_module = serial
        self.device = device
        self._port = None
        self._reported = False

    def _open(self):
        if self._port is None:
            self._port = self._serial_module.Serial(
                self.device, 115200, timeout=0.2, write_timeout=2.0, exclusive=True)
            self._reported = False
            log.info("serial port open")
        return self._port

    def _failed(self, err):
        if not self._reported:
            log.error("serial port problem: %s", type(err).__name__)
            self._reported = True
        port, self._port = self._port, None
        try:
            if port:
                port.close()
        except Exception:
            pass

    def read(self):
        try:
            port = self._open()
            return port.read(max(1, min(port.in_waiting, 256)))
        except (OSError, TypeError) as err:     # SerialException is an OSError
            self._failed(err)
            time.sleep(2.0)
            return b""

    def write(self, data):
        port = self._port
        if port is None:
            return
        try:
            port.write(data)
            port.flush()
        except (OSError, TypeError) as err:
            self._failed(err)


def find_printer_ports(dev="/dev"):
    """The printer's USB port, by its lasting name if possible. Best one first.

    /dev/ttyACM0 can become ttyACM1 after a bad moment on the cable. The name
    under by-id stays the same as long as it is the same printer board.
    """
    found = [path for path in sorted(glob.glob(dev + "/serial/by-id/*"))
             if "ttyACM" in os.path.basename(os.path.realpath(path))]
    marlin = [path for path in found if "marlin" in path.lower()]
    return marlin or found or sorted(glob.glob(dev + "/ttyACM*"))


def check(octoprint, device):
    """Print a short self-test for the technician. Returns the exit code."""
    good = True

    def show(name, passed, text):
        nonlocal good
        good = good and passed
        print("%-4s %-15s %s" % ("ok" if passed else "BAD", name, text))

    try:
        manager = NetworkManager()
        link = manager.status()
        show("NetworkManager", True, "Wi-Fi state %s" % link.state)
        show("Wi-Fi", link.state != "OFF", "switched on" if link.state != "OFF"
             else "off: is the Wi-Fi country set?")
        print("     saved Wi-Fi profiles: %d" % len(manager.saved()))
    except ImportError:
        show("python3-jeepney", False, "not installed")
    except BackendError as err:
        show("NetworkManager", False, str(err))
    target = os.path.realpath(device)
    show("serial port", os.path.exists(target) and "AMA" in target,
         "%s is %s, it should be /dev/ttyAMA0 after a restart" % (device, target))
    ports = find_printer_ports()
    show("printer (USB)", bool(ports), ports[0] if ports
         else "not found. Is the printer on and the cable in?")
    state = octoprint.state()
    show("OctoPrint", state in (CLOSED, CONNECTING, READY, PRINTING), {
        DOWN: "is not running",
        DENIED: "refuses the API key",
        UNSURE: "gave no clear answer",
    }.get(state, "answers, state: " + state))
    if state in (CLOSED, CONNECTING, READY, PRINTING):
        fields = Calibration(octoprint, PrintGuard(octoprint), None).ask("")
        print("     vibration check: %s" % {
            "NOPLUGIN": "not installed", "NOSENSOR": "installed, but the sensor port is off",
        }.get(fields[-1], "installed"))
    return 0 if good else 1


def main():
    parser = argparse.ArgumentParser(description="Wi-Fi setup from the printer screen")
    parser.add_argument("--device", default="/dev/serial0")
    parser.add_argument("--key-file", default="/etc/printer-wifi/octoprint.key")
    parser.add_argument("--run-dir", default="/run/printer-wifi")
    parser.add_argument("--check", action="store_true", help="run a self-test and stop")
    args = parser.parse_args()
    logging.basicConfig(stream=sys.stderr, level=logging.INFO,
                        format="%(levelname)s %(message)s")

    octoprint = OctoPrint(args.key_file)
    if args.check:
        return check(octoprint, args.device)
    import jeepney  # noqa: F401  stop here with a clear message if it is missing

    flag = os.path.join(args.run_dir, "reconnect") if os.path.isdir(args.run_dir) else None
    guard = PrintGuard(octoprint, flag)
    port = SerialPort(args.device)
    service = Service(port, JoinLogic(NetworkManager()), guard, octoprint,
                      power_off, host_name)

    stop = threading.Event()
    for number in (signal.SIGTERM, signal.SIGINT):
        signal.signal(number, lambda *_: stop.set())
    threads = [threading.Thread(target=service.run_worker, args=(stop,), daemon=True),
               threading.Thread(target=guard.run, args=(stop,), daemon=True),
               threading.Thread(target=service.calibration.run, args=(stop,), daemon=True)]
    for thread in threads:
        thread.start()
    log.info("ready")
    while not stop.is_set():
        service.receive(port.read())
    service.stop_worker()
    service.calibration.wake()
    guard.wake()
    for thread in threads:
        thread.join(3.0)
    return 0


if __name__ == "__main__":
    sys.exit(main())
