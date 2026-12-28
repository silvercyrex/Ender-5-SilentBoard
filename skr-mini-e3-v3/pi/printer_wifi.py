#!/usr/bin/env python3
"""Wi-Fi setup from the printer's touch screen.

Speaks the @W protocol (docs/PROTOCOL.md) on the GPIO serial port of a
Raspberry Pi. It joins Wi-Fi networks through NetworkManager's D-Bus API,
keeps OctoPrint from starting a print while the screen prints, passes the
vibration calibration on to OctoPrint's plugin, and shuts the Pi down when asked.
It also shows OctoPrint's files with their pictures and starts and deletes them.

The parts are kept apart:
  1. Protocol        lines in and out, no hardware
  2. JoinLogic       what to do when joining works or fails, no hardware
  3. OctoPrint, PrintGuard   one print at a time
     Calibration     the vibration calibration in OctoPrint's plugin
  4. Files           OctoPrint's files, their pictures (picture.py), the running print
  5. Service         connects the parts and answers the screen
  6. NetworkManager  the real Wi-Fi backend (needs Linux and python3-jeepney)
  7. Start-up        serial port, power off, command line

Rule for the whole file: a password, a network name, an API key or the name
of a file is never logged and never part of an exception text.
"""

import argparse
import base64
import binascii
import collections
import glob
import hashlib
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
import unicodedata
import uuid
from urllib.parse import quote

# "python3 -I" does not look for our other file by itself
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import picture  # noqa: E402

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
_NUMBER = rb"(0|[1-9][0-9]{0,%d})"
_FILE_WORDS = {word: re.compile(rb" ".join((b"",) + fields) + rb"\Z") for word, fields in {
    b"LIVE": (), b"LIST": (_NUMBER % 2, rb"([1-4])"), b"FILE": (rb"([0-9A-F]{8})",),
    b"PIC": (rb"([0-9A-F]{8})", rb"([SL])"), b"GET": (rb"([0-9A-F]{8})", rb"([SL])", _NUMBER % 4),
    b"START": (rb"([0-9A-F]{8})", _NUMBER % 3), b"DELETE": (rb"([0-9A-F]{8})",), b"CURVE": (rb"([XY])",)}.items()}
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

    def __init__(self, word, ssid=None, password=None, wish=None, args=()):
        self.word = word
        self.args = args            # only for the words of _FILE_WORDS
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
        if word in _FILE_WORDS:
            return _parse_file_word(word, body[3 + len(word):])
        return None
    finally:
        for part in [body] + args:
            wipe(part)


def _parse_file_word(word, rest):
    found = _FILE_WORDS[word].match(rest)
    if not found:
        return None
    fields = [field.decode() for field in found.groups()]
    # Numbers have fewer than 6 digits, an id has 8
    return Command(word.decode(), args=tuple(int(f) if f.isdigit() and len(f) < 6 else f for f in fields))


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


class TooLong(OctoPrintError):
    """The answer is longer than we want to read."""


def octoprint_state(status, text):
    """What an answer with a state text means."""
    if status in (0, 502, 503):
        return DOWN
    if status in (401, 403):
        return DENIED
    if status == 200 and isinstance(text, str):
        for starts, state in _STATE_TEXTS:
            if text.lower().startswith(starts):
                return state
    return UNSURE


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

    def fetch(self, method, path, body=None, timeout=5.0, limit=2000000, etag=None):
        """Return (status, bytes, etag). Status 0 means nobody is listening, 304 that it is still the one with this etag."""
        headers = {"X-Api-Key": self._key(), "Content-Type": "application/json",
                   "X-OctoPrint-Api-Version": "2.0.0"}
        if etag:
            headers["If-None-Match"] = etag
        conn = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        try:
            conn.request(method, path, json.dumps(body) if body is not None else None,
                         headers)
            reply = conn.getresponse()
            raw = reply.read(limit + 1)
        except ConnectionRefusedError:
            return 0, b"", None
        except (OSError, http.client.HTTPException) as err:
            raise OctoPrintError(type(err).__name__) from None
        finally:
            conn.close()
        if len(raw) > limit:
            raise TooLong("too long")
        return reply.status, raw, reply.getheader("ETag")

    def request(self, method, path, body=None, timeout=5.0):
        """Return (status, data)."""
        status, raw, _ = self.fetch(method, path, body, timeout)
        try:
            data = json.loads(raw) if raw else {}
        except ValueError:
            data = {}
        return status, data if isinstance(data, dict) else {}

    def _connection(self, timeout):
        status, data = self.request("GET", "/api/connection", timeout=timeout)
        current = data.get("current")
        return octoprint_state(status, current.get("state") if isinstance(current, dict) else None), data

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
        self._curves = {}           # axis: the last answer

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

    def curve(self, axis):
        """The curve of the last full calibration, 80 hex digits, or None. The last good one if OctoPrint is slow."""
        status, data = self._request("GET")
        if status is not None:
            value = data.get("curve_" + axis.lower())
            good = status == 200 and isinstance(value, str) and re.fullmatch("[0-9A-F]{80}", value)
            self._curves[axis] = value if good else None
        return self._curves.get(axis)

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
# 4. The files, their pictures and the running print
# --------------------------------------------------------------------------

LIST_PATH = "/api/files/local?recursive=true"
FILE_PATH = "/api/files/local/"
PICTURE_PATH = "/downloads/thumbs/local/"
MAX_LIST = 4000000          # bytes. With 2 kB for each file enough for 2000 of them
MAX_SHOWN = 999             # files
PIECE, PIECES = 60, 4       # bytes in one PIX line, lines for one GET
CLOCK_IS_RIGHT = "/run/systemd/timesync/synchronized"

# id: what the screen knows. pictures: sizes of the slicer's pictures. material: "" if it is not known
Entry = collections.namedtuple("Entry", "id path date size name minutes material pictures")
# by_id: None for an id that two files have. Nobody can say which one is meant, so none of them is touched
Shelf = collections.namedtuple("Shelf", "files by_id by_path rev")
Job = collections.namedtuple("Job", "state word path id percent minutes time")

_SLICED = re.compile(r"(.+)_([A-Z0-9]{1,6})_([0-9][0-9dhms]*)\Z", re.DOTALL)
_PLAIN = str.maketrans("\u2010\u2011\u2012\u2013\u2014\u2212\u2018\u2019\u201c\u201d", "------''\"\"")


def file_id(path, date, size):
    """A file that has changed gets another one."""
    text = "%s\n%d\n%d" % (path, date, size)
    return hashlib.sha256(text.encode("utf-8", "replace")).hexdigest()[:8].upper().replace("00000000", "00000001")


def screen_name(text):
    """At most 30 bytes, only letters that the screen's fonts have."""
    name = ""
    for char in unicodedata.normalize("NFC", text.replace("_", " ").translate(_PLAIN)):
        if unicodedata.category(char)[0] == "C":
            continue
        for try_it in (char, unicodedata.normalize("NFKD", char)[0], "?"):      # as it is, or without its accent
            if " " <= try_it <= "~" or "\u00a0" <= try_it <= "\u017f":
                name += try_it
                break
    name = " ".join(name.split())
    if len(name.encode()) > 30:
        name = name.encode()[:27].decode("utf-8", "ignore").rstrip() + "..."
    return name or "Print"


def read_file_name(text):
    """OrcaSlicer's names say everything: "Plant_pot_PLA_2h10m.gcode". Return (name, material, minutes)."""
    name, material, minutes = re.sub(r"\.(gcode|gco|g)\Z", "", text, flags=re.IGNORECASE), "", 0
    found = _SLICED.match(name)
    if found:
        name, material, length = found.groups()
        minutes = sum(int(n) * {"d": 1440, "h": 60, "m": 1}[unit] for n, unit in re.findall("([0-9]+)([dhm])", length))
        if not minutes and re.fullmatch("[0-9]+s", length):
            minutes = 1
    return screen_name(name), material, minutes


def whole_number(value, most):
    """An int from 0 to most, or None."""
    good = isinstance(value, (int, float)) and not isinstance(value, bool) and 0 <= value < float("inf")
    return min(int(value), most) if good else None


def read_entry(data):
    """One file from OctoPrint's answer, or None if it is a folder, no G-code or has a strange path."""
    if not isinstance(data, dict) or data.get("type") != "machinecode" or data.get("origin", "local") != "local":
        return None
    path, date, size = data.get("path"), data.get("date"), data.get("size")
    if not (isinstance(path, str) and isinstance(date, int) and isinstance(size, int)):
        return None
    if any(not part or part[0] == "." for part in path.split("/")) or \
            any(unicodedata.category(char) in ("Cc", "Cs") for char in path):
        return None
    shown = data.get("display")
    name, material, minutes = read_file_name(shown if isinstance(shown, str) and shown else path.split("/")[-1])
    if not minutes:
        analysis = data.get("gcodeAnalysis")
        seconds = whole_number(analysis.get("estimatedPrintTime") if isinstance(analysis, dict) else None, 10 ** 9)
        minutes = -(-seconds // 60) if seconds else 0
    refs = data.get("refs")
    sizes = [re.fullmatch("thumbnail_([0-9]{1,4})x([0-9]{1,4})", key) for key in refs] if isinstance(refs, dict) else []
    return Entry(file_id(path, date, size), path, date, size, name, min(minutes, 9999), material,
                 tuple(sorted(tuple(map(int, found.groups())) for found in sizes if found)))


def read_list(data):
    """All G-code files of OctoPrint's answer, newest first, also those in folders. Return a Shelf."""
    entries, folders = [], [data.get("files")]
    while folders:
        for item in folders.pop() or ():
            if isinstance(item, dict) and isinstance(item.get("children"), list):
                folders.append(item["children"])
            else:
                entry = read_entry(item)
                if entry:
                    entries.append(entry)
    return make_shelf(sorted(entries, key=lambda e: (-e.date, e.path)))


def make_shelf(entries):
    by_id = {}
    for entry in entries:
        by_id[entry.id] = None if entry.id in by_id else entry
    shown = entries[:MAX_SHOWN]
    text = repr([(e.id, e.name, e.minutes, e.material, e.pictures) for e in shown])
    return Shelf(entries, by_id, {e.path: e for e in entries},
                 hashlib.sha256(text.encode("utf-8", "replace")).hexdigest()[:4].upper())


def best_picture(sizes):
    """The one to shrink: 300 x 300, or the smallest that is large enough, or else the largest. None: no picture."""
    usable = sorted((s for s in sizes if 0 < min(s) and max(s) <= picture.MAX_SIDE), key=lambda s: s[0] * s[1])
    if (300, 300) in usable:
        return 300, 300
    return next((s for s in usable if min(s) >= max(picture.BOXES["L"])), usable[-1] if usable else None)


def clock_text():
    """Day of the week and time, "31405" is Wednesday 14:05. "-" while the Pi does not know it.

    The Pi has no clock of its own. Until it has asked the internet, it goes on from the moment it was switched off.
    """
    if not os.path.exists(CLOCK_IS_RIGHT):
        return "-"
    now = time.localtime()
    return "%d%02d%02d" % (now.tm_wday + 1, now.tm_hour, now.tm_min)


def uptime():
    """Seconds since the Pi was switched on, or None."""
    try:
        with open("/proc/uptime") as file:
            return float(file.read().split()[0])
    except (OSError, ValueError, IndexError):
        return None


def stay_behind():
    """This thread may wait for everybody else. On Linux the number counts for one thread."""
    try:
        os.setpriority(os.PRIO_PROCESS, threading.get_native_id(), 10)
    except (AttributeError, OSError):
        pass


class Files:
    """Answers LIVE, LIST, FILE, PIC, GET, START, DELETE and CURVE.

    LIVE, PIC and GET are answered at once, from memory. Three threads work behind them:
      run_watch     what does OctoPrint do, is the Wi-Fi there
      run_library   the list of files and their pictures. Slow, and nobody waits for it
      run_worker    everything that has to be answered later
    OctoPrint is only asked while the screen asks. A screen with an old program never does.
    """

    AWAKE = 60.0            # s to go on after the last LIVE
    JOB_EVERY, WIFI_EVERY, LIST_EVERY = 5.0, 15.0, 10.0
    LIST_PRINTING = 60.0    # s. A new list is work for the Pi, and a print needs it more
    PATIENCE = 10.0         # s to repeat what we know if OctoPrint is slow
    STARTING = 300.0        # s after the Pi was switched on in which OctoPrint may still be starting
    FIRST = 0.15            # s to wait for OctoPrint before the first LIVE is answered
    LIST_WAIT = 1.5         # the same before the first LIST
    PAUSE = 0.020           # s between two lines
    SAME_START = 60.0       # s in which a START with the same number is the same press of the button
    START_LIMIT = 11.0      # s for all of it. The screen waits 15 s
    BEGIN_LIMIT = 8.0       # s for OctoPrint to begin
    LATER, SOON = 30.0, 5.0     # s until a picture is tried again that could not be loaded. SOON: the screen waits for it, 30 s
    IN_ADVANCE = 6          # newest files whose pictures are made before somebody asks
    KEPT = {"S": 60, "L": 6}

    def __init__(self, octoprint, guard, calibration, wifi, send, clock=time.monotonic, sleep=time.sleep,
                 clock_text=clock_text, uptime=uptime):
        self.octoprint, self.guard, self.calibration = octoprint, guard, calibration
        self.wifi = wifi            # function, True if the Pi is in a network. May raise BackendError
        self.send = send            # function(word, *fields)
        self.clock, self.sleep = clock, sleep
        self.clock_text, self.uptime = clock_text, uptime
        self.going_off = lambda: False      # replaced by the service: is the Pi about to shut down?
        self.starting = False       # True while we may start a print
        self._born = clock()
        self._lock = threading.Lock()
        self._watch, self._library = threading.Event(), threading.Event()     # wake the two threads
        self._work, self._waiting = queue.Queue(), set()
        # what run_watch has seen
        self._asked = self._woken = None    # last LIVE, and the first one after a long silence
        self._job = None
        self._job_seen, self._job_due, self._wifi_due = threading.Event(), 0.0, 0.0
        self.online = False
        # what run_library has seen
        self._shelf, self._etag = None, None
        self._missed = None         # id of a print for which the list was read again
        self._listed, self._list_time, self._list_now, self._list_asked = threading.Event(), None, False, None
        self._pictures = collections.OrderedDict()      # (id, size): bytes, the one used last at the end
        self._wish = None           # (id, size) the screen waits for
        self._recent = ()           # the last 3 ids whose small picture was wanted. Soon the large one is
        self._bad, self._later = set(), {}      # ids whose picture is broken; id: when to try again
        self._source = None         # (id, picture.Source) of the last one, for its other size
        self._start = None          # [id, number, answer or None, time] of the last START

    def loops(self):
        """For three threads, each with an Event that ends it."""
        return self.run_watch, self.run_library, self.run_worker

    # -- lines from the screen. Called by the thread that reads them, so never wait here -------------

    def handle(self, word, args):
        if word == "LIVE":
            self._answer_live()
        elif word == "PIC":
            self.send("PIC", *args, *self._picture_state(*args))
        elif word == "GET":
            self._answer_get(*args)
        elif word != "START" or self._is_new(*args):
            with self._lock:
                if (word, args) in self._waiting:
                    return              # one answer is enough
                self._waiting.add((word, args))
            self._work.put((word, args))

    def _answer_live(self):
        now = self.clock()
        if self._asked is None or now - self._asked > self.AWAKE:
            # What we know is old. OctoPrint mostly answers at once
            self._job, self._woken, self._job_due, self._wifi_due = None, now, 0.0, 0.0
            self._job_seen.clear()
            self._asked = now
            self._watch.set()
            self._library.set()
            self._job_seen.wait(self.FIRST)
        self._asked = now
        self.send("LIVE", *self.live())

    def live(self):
        """The fields of the answer to LIVE."""
        now, job, shelf = self.clock(), self._job, self._shelf
        fields = [self.clock_text(), int(self.online), None, shelf.rev if shelf else "-", "-", 0, "-"]
        if job is None or job.state == DOWN or now - job.time > self.PATIENCE:
            up = self.uptime()
            new = (now - self._born if up is None else up) < self.STARTING
            just_asked = job is None and self._woken is not None and now - self._woken < self.PATIENCE
            fields[2] = "STARTING" if new or just_asked else "OFF"
        elif job.state == DENIED:
            fields[2] = "KEY"
        elif self.guard.held():
            fields[2] = "HELD"
        elif job.state in (CLOSED, CONNECTING):
            fields[2] = "NOPRINTER"
        elif job.state == READY:
            fields[2] = "READY"
        else:
            # an id that the list does not have yet would get "no such file" for its name and its picture
            known = job.id if shelf and job.id in shelf.by_id else "-"
            fields[2], fields[4], fields[5] = job.word, known, job.percent
            fields[6] = "-" if job.minutes is None else job.minutes
        return fields

    # -- OctoPrint's state ----------------------------------------------------

    def run_watch(self, stop):
        while not stop.is_set():
            wait = [30.0]
            run_safely(lambda: wait.append(self.look()))
            self._watch.wait(wait[-1])
            self._watch.clear()

    def _awake(self):
        return self._asked is not None and self.clock() - self._asked <= self.AWAKE

    def look(self):
        """Do what is due. Return the seconds until the next time."""
        if not self._awake():
            return 3600.0
        if self.clock() >= self._wifi_due:
            self._wifi_due = self.clock() + self.WIFI_EVERY
            try:
                self.online = bool(self.wifi())
            except BackendError:
                self.online = False
        if self.clock() >= self._job_due:   # after the Wi-Fi: live() says STARTING until both are known
            self._job_due = self.clock() + self.JOB_EVERY
            try:
                self._job = self.ask_job()
            except OctoPrintError:
                pass                # live() repeats the last one for a while
            self._job_seen.set()
            ident, shelf = self._job.id if self._job else None, self._shelf
            if ident and ident != self._missed and shelf and ident not in shelf.by_id:
                self._missed = ident        # "Upload and print": newer than our list. Read it now, once
                self._list_again()
        return max(0.05, min(self._job_due, self._wifi_due) - self.clock())

    def wifi_changed(self):
        self._wifi_due = 0.0
        self._watch.set()

    def ask_job(self, timeout=4.0):
        """What OctoPrint does now. Raises OctoPrintError if it gives no clear answer."""
        status, data = self.octoprint.request("GET", "/api/job", timeout=timeout)
        text = data.get("state")
        state = octoprint_state(status, text)
        if state == UNSURE:
            raise OctoPrintError("HTTP %d" % status)
        if state != PRINTING:
            return Job(state, "", None, None, 0, None, self.clock())
        text = text.lower()
        word = "PAUSED" if text.startswith(("pausing", "paused")) else \
            "ENDING" if text.startswith(("cancelling", "finishing")) else "PRINTING"
        job, progress = data.get("job"), data.get("progress")
        file = job.get("file") if isinstance(job, dict) else None
        file, progress = [part if isinstance(part, dict) else {} for part in (file, progress)]
        path, date, size = file.get("path"), file.get("date"), file.get("size")
        ident, shelf = None, self._shelf
        if file.get("origin") != "local" or not isinstance(path, str):
            path = None
        elif shelf and path in shelf.by_path:
            ident = shelf.by_path[path].id
        elif isinstance(date, int) and isinstance(size, int):
            ident = file_id(path, date, size)
        seconds = whole_number(progress.get("printTimeLeft"), 599940)
        return Job(state, word, path, ident, whole_number(progress.get("completion"), 100) or 0,
                   None if seconds is None else -(-seconds // 60), self.clock())

    # -- the list -------------------------------------------------------------

    def run_library(self, stop):
        stay_behind()
        while not stop.is_set():
            wait = [30.0]
            run_safely(lambda: wait.append(self.tidy()))
            self._library.wait(wait[-1])
            self._library.clear()

    def tidy(self):
        """Do one thing: the list or one picture. Return the seconds until the next one."""
        if not self._awake():
            return 3600.0
        if self.clock() >= self._list_due():
            self._look_at_list()
        wanted = self._next_picture()
        if wanted:
            self._make_picture(*wanted)
            return 0.0
        return max(0.05, self._list_due() - self.clock())

    def _printing(self):
        return self._job is not None and self._job.state == PRINTING

    def _list_due(self):
        if self._list_now or self._list_time is None:
            return 0.0
        wanted = self._list_asked is not None and self.clock() - self._list_asked < 30.0
        return self._list_time + (self.LIST_PRINTING if self._printing() and not wanted else self.LIST_EVERY)

    def _look_at_list(self):
        self._list_now, self._list_time = False, self.clock()
        try:
            status, raw, etag = self.octoprint.fetch("GET", LIST_PATH, timeout=20.0, limit=MAX_LIST, etag=self._etag)
        except TooLong:
            log.warning("the list of files is too long")
            self._shelf = self._etag = None         # "not known", and never "no files"
            return
        except OctoPrintError:
            return                  # the old list is better than none
        if status == 200:
            try:
                data = json.loads(raw)
                files = data["files"]
                if not isinstance(files, list):
                    raise TypeError
            except (ValueError, TypeError, KeyError):
                return
            self._shelf, self._etag = read_list(data), etag
            # nothing about files that are gone
            known = self._shelf.by_id
            self._bad &= known.keys()
            self._later = {ident: when for ident, when in self._later.items() if ident in known}
        self._listed.set()

    def _list_again(self):
        self._list_now = True
        self._library.set()

    # -- pictures -------------------------------------------------------------

    def _find_picture(self, ident, size):
        with self._lock:
            found = self._pictures.get((ident, size))
            if found:
                self._pictures.move_to_end((ident, size))
            return found

    def _picture_state(self, ident, size):
        """The last three fields of a PIC line. Orders the picture if it is not there."""
        data, shelf = self._find_picture(ident, size), self._shelf
        entry = shelf.by_id.get(ident) if shelf else None
        if shelf and not entry:
            return "GONE", 0, "0"
        if data:
            return "READY", len(data), "%04X" % binascii.crc_hqx(data, 0xFFFF)     # that is CRC-16/CCITT-FALSE
        if entry and (ident in self._bad or not best_picture(entry.pictures)):
            return "NONE", 0, "0"
        if size == "S" and ident not in self._recent:
            self._recent = (*self._recent, ident)[-3:]
        self._wish = ident, size
        self._library.set()
        return "WAIT", 0, "0"

    def _answer_get(self, ident, size, offset):
        data = self._find_picture(ident, size)
        if not data:
            self.send("PIC", ident, size, *self._picture_state(ident, size))
        elif offset % PIECE == 0:
            for start in range(offset, min(len(data), offset + PIECES * PIECE), PIECE):
                self.send("PIX", start, base64.b64encode(data[start:start + PIECE]).decode())

    def _next_picture(self):
        """(entry, size) of the picture to make now, or None."""
        shelf, wish = self._shelf, self._wish
        if not shelf:
            return None
        order = [wish] if wish else []
        if not self._printing():
            newest = [e.id for e in shelf.files[:self.IN_ADVANCE]]
            order += [(ident, "S") for ident in newest]
            # one place stays free for a wish, or two of them would push each other out again and again
            order += [(ident, "L") for ident in list(dict.fromkeys([*self._recent, *newest]))[:self.KEPT["L"] - 1]]
        now = self.clock()
        for ident, size in order:
            entry = shelf.by_id.get(ident)
            if (entry and (ident, size) not in self._pictures and ident not in self._bad
                    and self._later.get(ident, 0.0) <= now and best_picture(entry.pictures)):
                return entry, size
        return None

    def _make_picture(self, entry, size):
        try:
            if not self._source or self._source[0] != entry.id:
                path = PICTURE_PATH + quote(entry.path) + "?size=%dx%d" % best_picture(entry.pictures)
                status, png, _ = self.octoprint.fetch("GET", path, timeout=5.0, limit=picture.MAX_PNG)
                if status != 200:
                    raise OctoPrintError("HTTP %d" % status)
                self._source = entry.id, picture.Source(png)
            data = self._source[1].make(size)
        except (TooLong, ValueError, MemoryError) as err:
            log.info("a picture cannot be used: %s", type(err).__name__)
            self._bad.add(entry.id)
        except OctoPrintError:
            self._later[entry.id] = self.clock() + (self.SOON if self._wish == (entry.id, size) else self.LATER)
        else:
            with self._lock:
                self._pictures[entry.id, size] = data
                same = [key for key in self._pictures if key[1] == size]
                for key in same[:-self.KEPT[size]]:
                    del self._pictures[key]
        if self._wish == (entry.id, size):
            self._wish = None

    # -- answers that take a while ----------------------------------------------

    def run_worker(self, stop):
        while not stop.is_set():
            self.run_one(timeout=15.0)

    def run_one(self, timeout=0.0):
        try:
            item = self._work.get(timeout=timeout) if timeout else self._work.get_nowait()
        except queue.Empty:
            return False
        if item:
            with self._lock:
                self._waiting.discard(item)
            word, args = item
            run_safely({"LIST": self._answer_list, "FILE": self._answer_file, "START": self._answer_start,
                        "DELETE": self._answer_delete, "CURVE": self._answer_curve}[word], *args)
        return True

    def wake(self):
        """For the end of the program."""
        self._work.put(None)
        self._watch.set()
        self._library.set()

    def _want_shelf(self):
        """The list as we know it. Just after the start it is worth to wait for it a moment."""
        self._list_asked = self.clock()
        self._library.set()
        if not self._shelf and self._awake():
            self._listed.wait(self.LIST_WAIT)
        return self._shelf

    def _send_file(self, number, entry):
        self.send("FILE", number, entry.id, entry.minutes, entry.material or "-", to_hex(entry.name.encode()))

    def _answer_list(self, first, count):
        shelf = self._want_shelf()
        if not shelf:
            self.send("LIST", first, 0, "-", "-")
            return
        shown = shelf.files[:MAX_SHOWN]
        part = shown[first:first + count]
        for number, entry in enumerate(part):
            self._send_file(number, entry)
            self.sleep(self.PAUSE)
        self.send("LIST", first, len(part), len(shown), shelf.rev)

    def _answer_file(self, ident):
        shelf = self._want_shelf()
        entry = shelf.by_id.get(ident) if shelf else None
        if entry:
            self._send_file(0, entry)
        else:
            self.send("FILE", 0, ident, 0, "-", "-")

    def _answer_curve(self, axis):
        self.send("CURVE", axis, self.calibration.curve(axis) or "-")

    # -- start and delete -------------------------------------------------------

    def _is_new(self, ident, number):
        """False: this press of the button is known already. If its answer is known, it is given again."""
        now = self.clock()
        with self._lock:
            last = self._start
            if last and last[:2] == [ident, number] and now - last[3] < self.SAME_START:
                last[3], answer = now, last[2]
            else:
                self._start = [ident, number, None, now]
                return True
        if answer:
            self.send("START", ident, number, answer)
        return False

    def _answer_start(self, ident, number):
        self.starting = True
        answer = ["FAIL"]
        try:
            run_safely(lambda: answer.append(self._try(self.start, ident)))
        finally:
            self.starting = False
        with self._lock:
            if self._start and self._start[:2] == [ident, number]:
                self._start[2] = answer[-1]
        log.info("START: %s", answer[-1])
        self.send("START", ident, number, answer[-1])

    def _answer_delete(self, ident):
        answer = ["FAIL"]
        run_safely(lambda: answer.append(self._try(self.delete, ident)))
        log.info("DELETE: %s", answer[-1])
        self.send("DELETE", ident, answer[-1])

    @staticmethod
    def _try(function, ident):
        try:
            return function(ident)
        except OctoPrintError as err:
            log.info("OctoPrint gave no clear answer: %s", err)
            return "FAIL"

    def _same_file(self, ident, timeout):
        """Look at OctoPrint's own entry again. Return (entry, None), or (None, the answer for the screen).

        So a page that is out of date cannot start or delete another file.
        """
        shelf = self._want_shelf()
        entry = shelf.by_id.get(ident) if shelf else None
        if not entry:
            return None, "GONE"
        status, data = self.octoprint.request("GET", FILE_PATH + quote(entry.path), timeout=timeout)
        now = read_entry(data) if status == 200 else None
        if now and now.id == ident:
            return entry, None
        self._list_again()
        return None, "GONE" if status in (200, 404) else self._refused(status)

    @staticmethod
    def _refused(status):
        return {0: "NOOCTO", 401: "NOOCTO", 403: "NOOCTO", 502: "NOOCTO", 503: "NOOCTO", 404: "GONE",
                409: "BUSY"}.get(status, "FAIL")

    def start(self, ident):
        """Start a print. Return the word for the screen. Everything is looked at again before."""
        end = self.clock() + self.START_LIMIT
        busy = lambda: self.guard.held() or self.going_off()
        if busy():
            return "BUSY"
        entry, no = self._same_file(ident, 2.0)
        if no:
            return no
        state = self.ask_job(2.0).state
        if state != READY:
            return {DOWN: "NOOCTO", DENIED: "NOOCTO", PRINTING: "BUSY"}.get(state, "NOPRINTER")
        if self.calibration.active() or busy():
            return "BUSY"
        try:
            status, _ = self.octoprint.request("POST", FILE_PATH + quote(entry.path),
                                               {"command": "select", "print": True}, timeout=3.0)
            if status != 204:
                return self._refused(status)
        except OctoPrintError:
            pass                    # it may have started all the same
        # OctoPrint says yes even if nothing happens. So look
        end = min(end, self.clock() + self.BEGIN_LIMIT)
        while True:
            try:
                job = self.ask_job(max(0.5, min(2.0, end - self.clock())))
                if job.state == PRINTING and job.path == entry.path:
                    self._job = job         # so that the next LIVE knows it
                    return "OK"
            except OctoPrintError:
                pass
            if self.clock() >= end:
                return "BUSY" if self.guard.held() else "FAIL"
            self.sleep(0.4)

    def delete(self, ident):
        entry, no = self._same_file(ident, 1.5)
        if no:
            return no
        status, _ = self.octoprint.request("DELETE", FILE_PATH + quote(entry.path), timeout=2.5)
        if status != 204:
            return self._refused(status)
        shelf = self._shelf
        if shelf:
            self._shelf = make_shelf([e for e in shelf.files if e.path != entry.path])
        self._etag = None
        self._list_again()
        return "OK"


# --------------------------------------------------------------------------
# 5. Service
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
        self.files = Files(octoprint, guard, self.calibration, lambda: logic.backend.status().state == "OK",
                           self.send, clock, sleep)
        self.files.going_off = lambda: self._power_check or self._closing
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
        elif word.encode() in _FILE_WORDS:
            self.files.handle(word, command.args)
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
            self.files.wifi_changed()
            if word == "OK":
                self._send_ok(command.ssid, ip)
            else:
                self.send("STATE", word)

    def _forget(self, command, cancel):
        self.send("STATE", self.logic.forget(), cancel=cancel)
        self.files.wifi_changed()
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
            if self.files.starting:
                state = "starting a print"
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
# 6. NetworkManager backend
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
# 7. Start-up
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
        try:
            version = str(octoprint.request("GET", "/api/version")[1].get("server"))
            new = int(re.match(r"\d*", version)[0] or 0) >= 2
            show("pictures", new, "OctoPrint %s" % version + ("" if new else
                 " has none, only version 2.0 or newer. See the README, step 5"))
        except OctoPrintError as err:
            show("pictures", False, "OctoPrint does not tell its version: %s" % err)
        fields = Calibration(octoprint, PrintGuard(octoprint), None).ask("")
        print("     vibration check: %s" % {
            "NOPLUGIN": "not installed", "NOSENSOR": "installed, but the sensor port is off",
        }.get(fields[-1], "installed"))
        try:
            files = read_list(octoprint.request("GET", LIST_PATH, timeout=20.0)[1]).files
            print("     files in OctoPrint: %d, with a picture: %d"
                  % (len(files), sum(1 for e in files if best_picture(e.pictures))))
        except OctoPrintError as err:
            print("     files in OctoPrint: %s" % err)
    print("     clock: %s" % ("right" if clock_text() != "-" else "not known yet, so the screen shows none"))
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
    threads += [threading.Thread(target=work, args=(stop,), daemon=True) for work in service.files.loops()]
    for thread in threads:
        thread.start()
    log.info("ready")
    while not stop.is_set():
        service.receive(port.read())
    service.stop_worker()
    service.calibration.wake()
    service.files.wake()
    guard.wake()
    for thread in threads:
        thread.join(3.0)
    return 0


if __name__ == "__main__":
    sys.exit(main())
