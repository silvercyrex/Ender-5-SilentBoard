"""The printer (Marlin over USB) and OctoPrint, which normally owns that USB port."""

import errno
import glob
import http.client
import json
import os
import re
import time
from collections import deque


class PrinterError(Exception):
    """The printer did something unexpected. The text says what."""


class PrinterGone(PrinterError):
    """The printer cannot take commands any more."""


class Clock:
    now = staticmethod(time.monotonic)
    sleep = staticmethod(time.sleep)


# --- The USB port ------------------------------------------------------------

def find_port():
    """The printer's port. Its name comes from the board and does not change."""
    found = [path for path in glob.glob("/dev/serial/by-id/*") if re.search("marlin|STM32G0B1", path, re.I)]
    if len(found) == 1:
        return found[0]
    raise PrinterError(
        "no printer found on USB. Is it switched on and the cable in?" if not found else
        "more than one printer found. Choose one with --port: " + " ".join(found))


def users_of(path):
    """Other programs that have this port open. Needs root to see all of them."""
    real, users = os.path.realpath(path), []
    for link in glob.glob("/proc/[0-9]*/fd/*"):
        try:
            if os.readlink(link) == real:
                pid = link.split("/")[2]
                if int(pid) != os.getpid():
                    with open("/proc/%s/comm" % pid, encoding="utf-8", errors="replace") as file:
                        users.append("%s (%s)" % (file.read().strip(), pid))
        except OSError:
            pass                # the program ended meanwhile
    return sorted(set(users))


class SerialPort:
    """The USB serial port, for this program alone. Reading never waits."""

    def __init__(self, path):
        import fcntl
        import select
        import termios
        import tty
        self._select = select.select
        try:
            self._fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_CLOEXEC)
        except OSError as err:
            if err.errno == errno.EBUSY:
                raise PrinterError("another program uses the printer's port") from None
            raise PrinterError("cannot open %s: %s" % (path, err.strerror)) from None
        try:
            fcntl.flock(self._fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            os.close(self._fd)
            raise PrinterError("another program uses the printer's port") from None
        fcntl.ioctl(self._fd, termios.TIOCEXCL)     # from now on nobody else can open it
        tty.setraw(self._fd)
        mode = termios.tcgetattr(self._fd)
        mode[2] = (mode[2] | termios.CLOCAL | termios.CREAD) & ~termios.HUPCL
        mode[4] = mode[5] = termios.B115200         # USB ignores the speed
        termios.tcsetattr(self._fd, termios.TCSANOW, mode)
        termios.tcflush(self._fd, termios.TCIOFLUSH)
        self._release = lambda: fcntl.ioctl(self._fd, termios.TIOCNXCL)

    def read(self):
        try:
            data = os.read(self._fd, 4096)
        except BlockingIOError:
            return b""
        if not data:
            raise OSError(errno.EIO, "the USB connection is gone")
        return data

    def write(self, data):
        while data:
            if not self._select([], [self._fd], [], 2.0)[1]:
                raise OSError(errno.EIO, "the printer does not take commands")
            data = data[os.write(self._fd, data):]

    def close(self):
        try:
            self._release()
        except OSError:
            pass
        os.close(self._fd)


# --- Marlin ------------------------------------------------------------------

_NUMBER = r"(-?\d+(?:\.\d+)?)"


class Printer:
    def __init__(self, port, clock, log=None):
        self.port, self.clock, self.log = port, clock, log or (lambda text: None)
        self._rest = b""
        self._lines = deque()

    # Reading and writing

    def line(self):
        """The next complete line from the printer, or None. Never waits."""
        if not self._lines:
            try:
                self._rest += self.port.read()
            except OSError:
                raise PrinterGone("the USB connection to the printer is gone") from None
            *lines, self._rest = self._rest.replace(b"\r", b"\n").split(b"\n")
            self._rest = self._rest[-1000:]
            for line in lines:
                line = line.decode("ascii", "replace").strip()
                if line:
                    self.log("< " + line)
                    self._lines.append(line)
        if not self._lines:
            return None
        line = self._lines.popleft()
        if re.search(r"Printer halted|kill\(\) called", line, re.I):
            raise PrinterGone("Marlin has stopped with an error (%s)" % line)
        if line == "start":
            raise PrinterGone("the printer has restarted by itself")
        return line

    def send(self, text):
        self.log("> " + text.strip())
        try:
            self.port.write(text.encode("ascii") + b"\n")
        except OSError:
            raise PrinterGone("the USB connection to the printer is gone") from None

    def command(self, text, silence=6.0, limit=300.0, idle=None):
        """Send one command and wait for its "ok". Return all lines up to it.

        silence: seconds without any line. While Marlin works on a long command
        it says "busy" every 2 seconds. idle() is called all the time.
        """
        self.send(text)
        reply = []
        if not self._wait_for(r"^ok\b", silence, limit, idle, reply):
            raise PrinterError("the printer does not answer to %s" % text)
        return reply

    def _wait_for(self, pattern, silence, limit, idle=None, reply=None):
        begin = heard = self.clock.now()
        while self.clock.now() - heard < silence and self.clock.now() - begin < limit:
            line = self.line()
            if line is None:
                if idle:
                    idle()
                self.clock.sleep(0.003)
                continue
            heard = self.clock.now()
            if reply is not None:
                reply.append(line)
            if re.search(pattern, line):
                return line
        return None

    def connect(self):
        """Skip old output, then ask who is there."""
        self.synchronize()
        # The screen may switch these reports on again. command() copes with that.
        self.command("M155 S0")
        self.command("M154 S0")
        if "FIRMWARE_NAME:Marlin" not in " ".join(self.command("M115")):
            raise PrinterError("this is not a Marlin printer")

    def synchronize(self):
        """Skip all answers to earlier commands, also those that are still to come."""
        self.send("\nM118 shaper-sync")        # the empty line ends a half-sent one
        if not self._wait_for(r"shaper-sync$", 15.0, 30.0) or not self._wait_for(r"^ok\b", 5.0, 5.0):
            raise PrinterError("the printer does not answer. Is it switched on?")

    # Questions

    def temperatures(self):
        """Return {"T": (now, target), "B": (now, target)} for nozzle and bed."""
        found = {name: (float(now), float(target)) for name, now, target in
                 re.findall(r"\b([TB]):\s*%s\s*/\s*%s" % (_NUMBER, _NUMBER), " ".join(self.command("M105")))}
        if set(found) != {"T", "B"}:
            raise PrinterError("the printer does not tell its temperatures")
        return found

    def test_axis(self):
        """The axis of the running test, "-" if none runs, None if M495 is unknown."""
        reply = self.command("M495")
        for line in reply:
            if "Unknown command" in line:
                return None
            found = re.search(r"Axis:\s*([-XYZ])", line)
            if found:
                return found[1]
        raise PrinterError("the answer to M495 is not understood")

    def steps_per_mm(self):
        for line in self.command("M92"):
            found = re.search(r"M92 X%s Y%s" % (_NUMBER, _NUMBER), line)
            if found:
                return {"X": float(found[1]), "Y": float(found[2])}
        raise PrinterError("the answer to M92 is not understood")

    def shaping(self):
        """Current M593 values: {"X": (frequency, damping), "Y": ...}"""
        reply = self.command("M593")
        found = {axis: (float(f), float(d)) for axis, f, d in
                 re.findall(r"M593 ([XY]) F%s D%s" % (_NUMBER, _NUMBER), "\n".join(reply))}
        if set(found) != {"X", "Y"}:
            raise PrinterError("this Marlin has no input shaping for X and Y (M593)")
        return found

    def set_shaping(self, axis, frequency, damping):
        self.command("M593 %s F%.2f D%.3f" % (axis, frequency, damping), limit=60.0)
        now = self.shaping()[axis]
        if abs(now[0] - frequency) > 0.02 or abs(now[1] - damping) > 0.002:
            raise PrinterError("Marlin did not take the values for %s" % axis)

    def save(self):
        reply = " ".join(self.command("M500", silence=15.0))
        if "Error" in reply or "Stored" not in reply:
            raise PrinterError("Marlin did not confirm that it saved the values")

    # Stopping

    def settle(self):
        """Let late answers to earlier commands pass."""
        self._wait_for(r"$^", 0.3, 2.0)

    def stop_shaking(self, homing_limit=180.0):
        """End the test whatever state it is in. Return what had to be done.

        "stopped"     M496 was enough. The motors of X and Y are off now
        "motors off"  M496 had no effect, so the motors were switched off
        "emergency"   nothing else worked: M112, Marlin has shut itself down

        If homing still runs, Marlin gets to M496 only after it. That ends the
        test in its first moment.
        """
        try:
            for _ in range(2):
                self.send("\nM496")         # the empty line ends a half-sent one
                line = self._wait_for(r"aborted|to abort|Unknown command", 5.0, homing_limit)
                if line and "Unknown" not in line:
                    self._motors_and_heaters_off()
                    return "stopped"
                if line:
                    break
            self.send("M84 X Y")
            if self._wait_for(r"^ok\b", 5.0, 30.0):
                self._motors_and_heaters_off()
                return "motors off"
        except PrinterGone:
            raise
        except PrinterError:
            pass
        self.emergency()
        return "emergency"

    def _motors_and_heaters_off(self):
        self.settle()
        for text in ("M84 X Y", "M104 S0", "M140 S0"):
            self.command(text, silence=5.0, limit=30.0)

    def emergency(self):
        self.send("\nM112")


# --- OctoPrint ---------------------------------------------------------------

class OctoPrintError(Exception):
    pass


class OctoPrint:
    """Asks OctoPrint to let go of the printer, and to take it back."""

    def __init__(self, key_file, clock, host="127.0.0.1", port=5000):
        self.clock, self.host, self.port = clock, host, port
        self.disconnected = False       # True: we owe it a "connect"
        try:
            with open(key_file, encoding="ascii") as file:
                self._key = file.read().strip()
        except (OSError, UnicodeError):
            self._key = ""

    def request(self, method, body=None, timeout=15.0):
        """Return (HTTP status, answer). Status 0: OctoPrint does not run."""
        connection = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        try:
            connection.request(method, "/api/connection", json.dumps(body) if body else None,
                               {"X-Api-Key": self._key, "Content-Type": "application/json"})
            reply = connection.getresponse()
            raw = reply.read(2000000)
        except ConnectionRefusedError:
            return 0, {}
        except (OSError, http.client.HTTPException) as err:
            raise OctoPrintError("OctoPrint does not answer (%s)" % type(err).__name__) from None
        finally:
            connection.close()
        try:
            answer = json.loads(raw) if raw else {}
        except ValueError:
            answer = {}
        return reply.status, answer if isinstance(answer, dict) else {}

    def state(self):
        """"down", "closed", "opening", "open", "printing" or "unknown"."""
        if not self._key:
            return "unknown"
        status, answer = self.request("GET")
        if status in (0, 502, 503):
            return "down"
        text = str((answer.get("current") or {}).get("state", "")).lower()
        if status != 200 or not text:
            return "unknown"
        if text.startswith(("offline", "closed", "error")):
            return "closed"
        if text.startswith(("connecting", "opening", "detecting")):
            return "opening"
        if text.startswith("operational"):
            return "open"
        return "printing"       # also paused, pausing, resuming, starting, sending a file

    def disconnect(self):
        self.disconnected = True        # first: if the answer gets lost, we still give it back
        status, _ = self.request("POST", {"command": "disconnect"})
        if status != 204:
            self.disconnected = False
            raise OctoPrintError("OctoPrint refused to disconnect (HTTP %d)" % status)
        for _ in range(40):
            if self.state() in ("closed", "down"):
                return
            self.clock.sleep(0.5)
        raise OctoPrintError("OctoPrint did not disconnect")

    def give_back(self, wait=True):
        """Connect OctoPrint again if we disconnected it. Return True if it is connected.

        OctoPrint says "204" when it begins to connect. wait: look if it really gets there.
        """
        if not self.disconnected:
            return True
        for _ in range(3):
            try:
                _, answer = self.request("GET")
                options = answer.get("options") or {}
                body = {"command": "connect"}
                if "connectors" in options:         # OctoPrint 2.0 and newer
                    preferred = options.get("preferredConnector") or {}
                    body["connector"] = preferred.get("connector") or "serial"
                    body["parameters"] = preferred.get("parameters") or {}
                status, _ = self.request("POST", body)
                if status == 204:
                    self.disconnected = False
                    return wait and self._comes_back()
            except OctoPrintError:
                pass
            self.clock.sleep(2.0)
        return False

    def _comes_back(self):
        for _ in range(40):
            self.clock.sleep(0.5)
            try:
                if self.state() in ("open", "printing"):
                    return True
            except OctoPrintError:
                pass                # it is busy. Ask again
        return False
