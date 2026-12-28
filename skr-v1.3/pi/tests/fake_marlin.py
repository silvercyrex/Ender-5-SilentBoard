"""A pretend Marlin on a serial port, and a small copy of how OctoPrint talks to it.

FakeMarlin works on one command at a time, like the real one, and says "ok" after each. M495 homes first (with
"busy" lines) and says "ok" when the sweep begins. All times are much shorter. It writes down every command and
everything that would be dangerous on a real printer. The touch screen has its own port, but the same line of commands.

FakeComm repeats what matters from OctoPrint's serial_comm.py (same in 1.11.7 and 2.0.3): the hold on the job, the
three queues, which locks are held in the hooks, and that Pause and Cancel put their commands into the job queue,
which the hold blocks. The scenarios in test_vibration.py also ran with OctoPrint's own files.
"""

import collections
import queue
import re
import threading
import time


class FakeMarlin:
    HOMING, SWEEP, HEATING = 0.25, 0.4, 0.2

    def __init__(self):
        self.commands = []              # (time, text)
        self.dangers = []
        self.shaping = {"X": [40.0, 0.1], "Y": [35.0, 0.1]}
        self.stored = {"X": [40.0, 0.1], "Y": [35.0, 0.1]}
        self.stored_leveling = None
        self.leveling, self.homed = True, True
        self.place, self.relative, self.relative_e = {"X": 240.0, "Y": 230.0}, False, False
        # Which way X and Y went last, as Marlin knows it. Only a move with another pair writes the direction pins.
        # turned: the pins may say something else
        self.last, self.turned = (True, True), False
        self.aborted = False            # M496 came just now. The next move can get lost
        self.nozzle = self.bed = 0.0
        self.warm = 20.0                # what is measured when the heaters are off
        self.sweep = None               # (axis, begin, end)
        self.sweeps = []                # (axis, begin), of all
        self.dead = False
        self.broken = set()             # "M500", "M593", "silent", "no start", "lost ok"
        self.on_command = lambda text: None
        self.to_screen = lambda line: None
        self._in, self._out = queue.Queue(), queue.Queue()
        self._port = "octoprint"        # where the present command came from. The answers go back there
        for target in (self._work, self._report):
            threading.Thread(target=target, daemon=True).start()

    # the serial port

    def write(self, data):
        self._in.put(("octoprint", data.decode()))
        return len(data)

    def from_screen(self, text):
        self._in.put(("screen", text))

    def readline(self):
        try:
            return self._out.get(timeout=0.3).encode()
        except queue.Empty:
            return b""

    def close(self):
        self._out.put("")

    def say(self, text):
        if not self.dead and "silent" not in self.broken:
            self._out.put(text + "\n")

    def answer(self, text):
        (self.say if self._port == "octoprint" else self.to_screen)(text)

    # Marlin

    def sent(self):
        return [text for _, text in self.commands]

    def shaking(self):
        sweep = self.sweep
        return sweep[0] if sweep and time.monotonic() < sweep[2] else "-"

    def _report(self):
        while not self.dead:
            time.sleep(0.1)
            self.say("T:%.1f /%.1f B:%.1f /%.1f @:0 B@:0" % self._heat())

    def _heat(self):
        return max(self.nozzle, self.warm), self.nozzle, max(self.bed, self.warm), self.bed

    def _busy(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end and not self.dead:
            time.sleep(0.05)
            self.say("echo:busy: processing")

    def _work(self):
        while not self.dead:
            self._port, text = self._in.get()
            text = re.sub(r"^N\d+ |\*\d+$", "", text.strip()).strip()
            if not text:
                continue
            time.sleep(0.003)           # the way over USB. Without it OctoPrint's own threads can lose a race
            self.commands.append((time.monotonic(), text))
            self.on_command(text)
            self._do(text, text.split()[0])
            if text.startswith("M495") and "lost ok" in self.broken:
                continue
            if text.split()[0] != "M105":
                self.answer("ok")

    def _move(self, text):
        way = {name: float(number) for name, number in re.findall(r"([XY])(-?\d+(?:\.\d+)?)", text)}
        if not way or self.aborted:
            return
        if not self.relative:
            way = {name: number - self.place[name] for name, number in way.items()}
        now = tuple(way.get(name, 0.0) > 0 for name in "XY")
        if now != self.last:
            self.last, self.turned = now, False
        if self.turned and max(map(abs, way.values())) > 0.5:
            self.dangers.append("%s may go the wrong way" % text)
        for name, number in way.items():
            self.place[name] += number

    def _do(self, text, word):
        values = {name: float(number) for name, number in re.findall(r"([FDS])(-?\d+(?:\.\d+)?)", text)}
        if word in ("G0", "G1", "G27", "G28", "M190", "M109") and self.shaking() != "-":
            self.dangers.append("%s while shaking" % text)
        if word in ("G0", "G1"):
            self._move(text)
        if word in ("G90", "G91"):
            self.relative = self.relative_e = word == "G91"
        if word in ("M82", "M83"):
            self.relative_e = word == "M83"
        if word == "G4":
            self.aborted = False
        if word == "M495" and "S" in text.split():
            axis = text.split()[1]
            self.answer("%s-axis selected for Resonance Test" % axis)
            if "no start" in self.broken:
                self.answer("?End Frequency must be greater than Start Frequency")
                return
            self.answer("Starting Resonance Test")
            self.leveling = False
            self._busy(self.HOMING)
            self.homed = self.turned = True
            self.place, self.last = {"X": 128.0, "Y": 115.0}, (False, False)    # from the probe's place to the middle
            now = time.monotonic()
            self.sweep = (axis, now, now + self.SWEEP)
            self.sweeps.append(self.sweep)
        elif word == "M495":
            self.answer("echo:M495 Resonance Test")
            self.answer("  Axis: " + self.shaking())
        elif word == "M496":
            self.aborted = self.shaking() != "-"
            self.answer("Resonance Test aborted." if self.aborted else "No active Resonance Test to abort.")
            self.sweep = None
        elif text.startswith("M118 P1 A1 "):
            self.to_screen("//" + text[11:])
        elif text.startswith("M118 P2 "):
            self.say(text[8:])
        elif word == "M118":
            self.answer(text[5:])
        elif word == "M593" and len(text) > 4:
            if "M593" not in self.broken:
                self.shaping[text[5]] = [values["F"], values["D"]]
        elif word == "M593":
            self.answer("echo:  M593 X F%.4f D%.4f" % tuple(self.shaping["X"]))
            self.answer("echo:  M593 Y F%.4f D%.4f" % tuple(self.shaping["Y"]))
        elif word == "M92":
            self.answer("echo:  M92 X80.0000 Y80.0000 Z800.0000 E93.0000")
        elif word == "M500":
            self.stored = {axis: list(v) for axis, v in self.shaping.items()}
            self.stored_leveling = self.leveling
            self.answer("Error:EEPROM" if "M500" in self.broken else "echo:Settings Stored (980 bytes; crc 1234)")
        elif word == "M420":
            if "S" in values:
                self.leveling = bool(values["S"])
            self.answer("echo:Bed Leveling " + ("ON" if self.leveling else "OFF"))
        elif word == "G28":
            self._busy(self.HOMING)
            self.homed, self.turned, self.leveling = True, False, True
            self.place, self.last = {"X": 240.0, "Y": 230.0}, (True, True)
        elif word == "M84" and "X" in text:
            self.homed = False          # G27 now refuses. All other moves still go, and the pins stay as they are
        elif word == "M105":
            self.answer("ok T:%.1f /%.1f B:%.1f /%.1f @:0 B@:0" % self._heat())
        elif word == "M115":
            for line in ("FIRMWARE_NAME:Marlin 2.1.3 EXTRUDER_COUNT:1", "Cap:AUTOREPORT_TEMP:1", "Cap:EMERGENCY_PARSER:1",
                         "Cap:BUSY_PROTOCOL:1", "Cap:AUTOREPORT_POS:1"):
                self.answer(line)
        elif word == "M114":
            self.answer("X:117.00 Y:110.00 Z:10.00 E:0.00 Count X:0 Y:0 Z:0")
        elif word in ("M104", "M109"):
            self.nozzle = values["S"]
        elif word in ("M140", "M190"):
            self.bed = values["S"]
        if word in ("M109", "M190"):
            self._busy(self.HEATING)


FILE = ["G90", "M83", "M190 S60", "M109 S150", "M118 vibration-check quick", "G28", "M420 S1",
        "G1 X10 Y10 F3000", "G1 X20 Y20", "M104 S0", "M140 S0"]
SCRIPTS = {
    "beforePrintStarted": ["M118 P1 A1 action:print_start", "M84 S14400"],
    "afterPrintPaused": ["G27 P2"],
    "beforePrintResumed": ["G90"],
    "afterPrintCancelled": ["M104 S0", "M140 S0", "G27 P2", "M84 X Y E"],
}


class FakeComm:
    """OctoPrint's MachineCom, as far as the plugin can notice."""

    def __init__(self, marlin, checker, file=FILE):
        self.serial, self.checker, self.file = marlin, checker, list(file)
        self.state = "OPERATIONAL"
        self.sending, self.job_lock, self.hold_lock = threading.RLock(), threading.RLock(), threading.RLock()
        self.hold = 0
        self.never_hold = False
        self.race = False           # True: the "ok" to M400 comes too early for OctoPrint
        self.send_queue, self.job_queue = queue.Queue(), collections.deque()
        self.clear = threading.Semaphore(1)
        for target in (self._monitor, self._send_loop):
            threading.Thread(target=target, daemon=True).start()

    # states

    def isOperational(self): return self.state not in ("CLOSED", "CLOSED_WITH_ERROR")
    def isClosedOrError(self): return not self.isOperational()
    def isPrinting(self): return self.state in ("STARTING", "PRINTING", "PAUSING", "RESUMING", "CANCELLING")
    def isPausing(self): return self.state == "PAUSING"
    def isCancelling(self): return self.state == "CANCELLING"
    def isPaused(self): return self.state == "PAUSED"
    def isBusy(self): return self.isPrinting() or self.isPaused()

    # the hold

    @property
    def job_on_hold(self):
        return self.hold > 0

    def set_job_on_hold(self, value, blocking=True):
        if self.never_hold or not self.hold_lock.acquire(blocking=blocking):
            return False
        try:
            self.hold = max(0, self.hold + (1 if value else -1))
        finally:
            self.hold_lock.release()
        if not self.hold:
            self._continue()
        return True

    # sending

    def sendCommand(self, cmd, part_of_job=False, force=False, tags=None):
        if part_of_job:
            self.job_queue.append((cmd, (tags or set()) | {"source:job"}))
            return True
        return self._send(cmd, tags or set())

    def _send(self, cmd, tags):
        with self.sending:
            if callable(cmd):
                self.send_queue.put(cmd)
                return True
            if self.checker.queuing(self, cmd, cmd.split()[0], tags):
                return False
            self.send_queue.put(cmd)
            return True

    def _continue(self):
        while self.isOperational() and self.send_queue.empty():
            if self.job_on_hold:
                return
            if self.job_queue:
                if self._send(*self.job_queue.popleft()):
                    return
            elif self.state in ("STARTING", "PRINTING"):
                with self.job_lock:
                    if self.job_on_hold or self.state not in ("STARTING", "PRINTING"):
                        return
                    if not self.file:
                        self.sendCommand(lambda: self._to("OPERATIONAL"), part_of_job=True)
                    elif self._send(self.file.pop(0), {"source:file", "filepos:1"}):
                        return
            else:
                return

    def _to(self, state):
        self.state = state

    def _send_loop(self):
        while self.isOperational():
            try:
                cmd = self.send_queue.get(timeout=0.1)
            except queue.Empty:
                continue
            if callable(cmd):
                cmd()
                self._continue()
                continue
            while not self.clear.acquire(timeout=0.1):
                if not self.isOperational():
                    return
            self.last = cmd
            self.serial.write(cmd.encode() + b"\n")

    def _monitor(self):
        while self.isOperational():
            line = self.serial.readline().decode()
            self.checker.received(self, line)
            if line.startswith("ok"):
                self.clear.release()
                if self.race and self.last == "M400":
                    self.race = False
                else:
                    self._continue()
            elif "Printer halted" in line:
                self._to("CLOSED_WITH_ERROR")

    # what people do

    def _script(self, name):
        for cmd in SCRIPTS[name]:
            self.sendCommand(cmd, part_of_job=True, tags={"source:script"})

    def startPrint(self):
        with self.job_lock:
            self._to("STARTING")
            self._script("beforePrintStarted")
            self.sendCommand(lambda: self._to("PRINTING"), part_of_job=True)
            self._continue()

    def cancelPrint(self):
        with self.job_lock:
            self._to("CANCELLING")
            self.file.clear()
            self.sendCommand("M108")
            self.sendCommand("M400", part_of_job=True)
            self._script("afterPrintCancelled")
            self.sendCommand(lambda: self._to("OPERATIONAL"), part_of_job=True)
            self._continue()

    def setPause(self, pause):
        with self.job_lock:
            self._to("PAUSING" if pause else "RESUMING")
            if pause:
                self.sendCommand("M400", part_of_job=True)
            self._script("afterPrintPaused" if pause else "beforePrintResumed")
            self.sendCommand(lambda: self._to("PAUSED" if pause else "PRINTING"), part_of_job=True)
            self._continue()

    def close(self):
        for cmd in self.checker.before_disconnect() or ():
            self.sendCommand(cmd, tags={"plugin:vibration_check"})
        end = time.monotonic() + 1.0
        while not self.send_queue.empty() and time.monotonic() < end:
            time.sleep(0.01)
        time.sleep(0.02)
        self._to("CLOSED")
        self.serial.close()
