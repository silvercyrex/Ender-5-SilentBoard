"""The work of the vibration check: talks to Marlin through OctoPrint, and to the listener at the sensor.

This file does not import OctoPrint, so it can be tested on any PC.

  Checker     one per OctoPrint. Starts and stops runs, knows what to show
  Run         one quick check or one full calibration, in its own thread
  Console     commands to Marlin and its answers
  Listener    the child process that records and calculates (listener.py)

How the start of the shaking is found. Marlin works on one command at a time and answers "ok" to each, in order.
M495 prints "Starting Resonance Test", then homes, then starts the sweep and says "ok". While it homes, Marlin
cannot answer anything else on this port. So the first "ok" after "Starting Resonance Test" belongs to M495, also
if OctoPrint asks for the temperatures all the time. That "ok" gets its time in OctoPrint's reading thread, as the
first thing after the line was read.

Nothing here may wait in a thread of OctoPrint. The hooks only look, put things into queues, and return.
"""

import json
import logging
import os
import queue
import re
import subprocess
import threading
import time

MARKER = "M118 vibration-check quick"
STOP_LINE = "vibration-check stop"      # the touch screen sends this over the printer: M118 P2 vibration-check stop
TAGS = frozenset(("source:plugin", "plugin:vibration_check"))

NOZZLE_WARM, BED_WARM = 50.0, 45.0      # degrees. The same limits as in measure_shaping.py
SAME = 0.03                             # up to here two frequencies count as the same one. As in shaper/quick.py
KEEP = 60.0                             # s. So long DONE, FAILED and STOPPED are shown
RESTING = ("IDLE", "DONE", "FAILED", "STOPPED")

# M495 has set the direction pins of X and Y behind Marlin's back. Marlin writes them again only when a move goes
# another way than the last one before the test, and we do not know which way that was. So go a little to and fro.
# Without this the first moves by hand could go the wrong way, up to the frame. Marlin does not ask for homing first.
# G4: a move that comes right behind M496 could get lost.
TURN_BACK = ("G4 P100", "G91", "G1 X0.4 Y0.4 F600", "G1 X-0.4 Y-0.4 F600", "G90")

_NUMBER = r"(-?\d+(?:\.\d+)?)"
_COMMAND = re.compile(r"M495 ([XY])(?: [ACFTO]\d+(?:\.\d+)?)+ S\Z")
_BLOCKED = re.compile(r"G\d+|M(?:17|18|84|104|109|140|190|495|50[0-2]|593|600)\Z")


class Stopped(Exception):
    """Somebody wants the run to end: Stop, Pause, or a print that begins."""


class Trouble(Exception):
    """The run cannot go on. code: a word for the screen. text: for a person. strength: try again with this one."""

    def __init__(self, code, text, strength=None):
        super().__init__(text)
        self.code, self.text, self.strength = code, text, strength


class Gone(Trouble):
    """The printer cannot be reached any more."""

    def __init__(self, text):
        super().__init__("PRINTER", text)


def is_marker(command):
    return " ".join(command.split()) == MARKER


class Console:
    """Marlin, through OctoPrint's connection.

    To know which lines answer a question, an echo is sent behind it (M118). All answers come before the echo.
    """

    SILENCE = 20.0      # s without any line. Marlin and OctoPrint talk every 2 s, also while homing

    _number = 0

    def __init__(self, comm, look):
        self.comm, self.look = comm, look
        self.lines = queue.SimpleQueue()
        self.gone = False           # True: do not try to clean up

    def hear(self, line, when):
        """Called by OctoPrint's reading thread."""
        self.lines.put((when, line))

    def send(self, text):
        # A new set each time, because OctoPrint may add to it
        self.comm.sendCommand(text, tags=set(TAGS))

    def echo(self):
        """Send an echo. Return the text that will come back."""
        Console._number += 1
        text = "vibration-%d" % Console._number
        self.send("M118 " + text)
        return text

    def read(self, limit):
        """All lines as (time, text), and (time, "") every 50 ms without one. Ends after the limit."""
        begin = heard = time.monotonic()
        while True:
            now = time.monotonic()
            if self.comm.isClosedOrError():
                self._lost("The connection to the printer is gone.")
            if now - heard > self.SILENCE:
                self._lost("The printer does not answer.")
            if now - begin > limit:
                return
            self.look()
            try:
                when, line = self.lines.get(timeout=0.05)
            except queue.Empty:
                yield now, ""
                continue
            heard = time.monotonic()
            line = line.strip()
            if line == "start" or re.search(r"Printer halted|kill\(\) called", line, re.I):
                self._lost("The printer has stopped or restarted.")
            if line:
                yield when, line

    def _lost(self, text):
        self.gone = True
        raise Gone(text)

    def ask(self, text, limit=60.0):
        """Send a command, return all lines that came until it was finished."""
        if text:
            self.send(text)
        end, reply = self.echo(), []
        for _, line in self.read(limit):
            if line == end:
                return reply
            if line:
                reply.append(line)
        raise Trouble("PRINTER", "The printer did not answer in time.")

    # Questions

    def numbers(self, text, pattern, names):
        """{name: (number, ...)} from the answer. pattern: finds a name and its numbers."""
        found = {name: tuple(map(float, rest)) for name, *rest in
                 re.findall(pattern, "\n".join(self.ask(text)))}
        if not set(names) <= set(found):
            raise Trouble("PRINTER", "The printer's answer to %s was not understood." % text)
        return found

    def shaping(self):
        """{"X": (frequency, damping), "Y": ...} as set now"""
        return self.numbers("M593", r"M593 ([XY]) F%s D%s" % (_NUMBER, _NUMBER), "XY")

    def set_shaping(self, axis, frequency, damping):
        self.send("M593 %s F%.2f D%.3f" % (axis, frequency, damping))
        now = self.shaping()[axis]
        if not same_values(now, (frequency, damping)):
            raise Trouble("PRINTER", "The printer did not take the values for %s." % axis)

    def steps(self):
        found = re.search(r"M92 X%s Y%s" % (_NUMBER, _NUMBER), "\n".join(self.ask("M92")))
        if not found:
            raise Trouble("PRINTER", "The printer's answer to M92 was not understood.")
        return {"X": float(found[1]), "Y": float(found[2])}

    def temperatures(self):
        return self.numbers("M105", r"\b([TB]):\s*%s\s*/\s*%s" % (_NUMBER, _NUMBER), "TB")

    def leveling(self):
        """True or False, or None if Marlin does not say."""
        found = re.search(r"Bed Leveling (ON|OFF)", "\n".join(self.ask("M420")), re.I)
        return found and found[1].upper() == "ON"

    def testing(self):
        """The axis that Marlin shakes right now, or "-"."""
        found = re.search(r"Axis:\s*([-XYZ])", "\n".join(self.ask("M495")))
        return found[1] if found else "-"

    def tell(self, text):
        """A short line on the touch screen. It shows about 34 letters."""
        self.send("M118 P1 A1 action:notification " + text)


def same_values(a, b):
    return abs(a[0] - b[0]) <= 0.02 and abs(a[1] - b[1]) <= 0.002


def heater_is_on(temperatures):
    """temperatures: pairs (now, target, limit)"""
    return any(target > 0 or now > limit for now, target, limit in temperatures)


def others_heat(temperatures):
    """A heater has a target. temperatures: from Console.temperatures()"""
    return any(temperatures[name][1] > 0 for name in "TB")


class Listener:
    """The child process for one axis. See "The listener" in docs/PROTOCOL.md."""

    CODES = {"NOSENSOR": "NOSENSOR", "NOISY": "UNCLEAR", "UNCLEAR": "UNCLEAR", "LOST": "LOST"}

    def __init__(self, command, log):
        self.log = log
        self.events = queue.SimpleQueue()
        self.seen = {}
        # Its error messages go where OctoPrint's own go: the system log
        self.child = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.thread = threading.Thread(target=self._read, name="vibration listener", daemon=True)
        self.thread.start()

    def _read(self):
        try:
            for raw in self.child.stdout:
                try:
                    event = json.loads(raw)
                    name = event["event"]
                except (ValueError, KeyError, TypeError):
                    self.log.warning("The listener said something strange: %r", raw[:200])
                    continue
                self.events.put((name, event))
        except (OSError, ValueError):
            pass                        # closed by close()
        self.events.put(("end", {}))

    def look(self):
        """Take in what the child has said. Raises Trouble if it has given up."""
        while True:
            try:
                name, event = self.events.get_nowait()
            except queue.Empty:
                break
            self.seen[name] = event
        if "error" in self.seen:
            error = self.seen["error"]
            raise Trouble(self.CODES.get(error.get("code"), "INTERNAL"),
                          str(error.get("text") or "The measurement failed."), error.get("strength"))
        if "end" in self.seen and "result" not in self.seen:
            raise Trouble("INTERNAL", "The measuring program ended without a result.")

    def tell(self, text):
        try:
            self.child.stdin.write(text.encode("ascii") + b"\n")
            self.child.stdin.flush()
        except (OSError, ValueError):
            pass                        # it has ended. look() finds out why

    def close(self):
        """End it, whatever it does. Never raises."""
        try:
            self.tell("stop")
            try:
                self.child.stdin.close()
            except OSError:
                pass
            try:
                self.child.wait(3.0)
            except subprocess.TimeoutExpired:
                self.child.kill()
                self.child.wait(3.0)
            self.thread.join(1.0)
            self.child.stdout.close()
        except Exception:
            self.log.exception("The measuring program could not be ended")


class Progress:
    """What is shown: state, axis and percent. The percent follow the clock inside each step."""

    def __init__(self):
        self.show("IDLE")

    def show(self, state, axis="-", begin=0.0, end=0.0, seconds=1.0, code="", text=""):
        # One assignment, so that a reader in another thread never sees a mixture
        self.now = (state, axis, begin, end, seconds, code, text, time.monotonic())

    def read(self):
        state, axis, begin, end, seconds, code, text, since = self.now
        passed = time.monotonic() - since
        if state in RESTING and passed > KEEP:
            state, axis, begin, end, code, text = "IDLE", "-", 0, 0, "", ""
        percent = begin + (end - begin) * min(1.0, passed / max(seconds, 0.1))
        return {"state": state, "axis": axis, "percent": int(percent), "code": code, "text": text}


class Files:
    """The baseline for the listener, and the M593 values this plugin has set.

    values.json: {"saved": {"X": [frequency, damping], ...}, "live": {...}}
      saved   the result of the last full calibration. It belongs to the baseline
      live    set by a quick check. Every M500 stores it in the printer too, for example that of "Save" on the
              touch screen. So the printer's own value is not always the calibrated one
    """

    def __init__(self, folder):
        self.baseline = os.path.join(folder, "baseline.json")
        self.new = self.baseline + ".new"
        self._values = os.path.join(folder, "values.json")
        self._curves = None, {"X": "", "Y": ""}     # (time of the file, what it says)

    def values(self):
        result = {"saved": {}, "live": {}}
        try:
            with open(self._values, encoding="ascii") as file:
                data = json.load(file)
            for kind in result:
                for axis in "XY":
                    if axis in data.get(kind, {}):
                        frequency, damping = data[kind][axis]
                        result[kind][axis] = (float(frequency), float(damping))
        except (OSError, ValueError, TypeError, AttributeError):
            pass
        return result

    def store(self, saved, live):
        with open(self._values + ".new", "w", encoding="ascii") as file:
            json.dump({"saved": saved, "live": live}, file)
            file.flush()
            os.fsync(file.fileno())
        os.replace(self._values + ".new", self._values)

    def curves(self):
        """{"X": 80 hex digits, or "" if there is none}. The screen draws them. Only read again if the file is a new one."""
        try:
            now = os.stat(self.baseline).st_mtime_ns
        except OSError:
            now = None
        if now != self._curves[0]:
            curves = {}
            try:
                with open(self.baseline, encoding="utf-8") as file:
                    axes = json.load(file)["axes"]
            except (OSError, ValueError, TypeError, KeyError):
                axes = None
            for axis in "XY":
                data = axes.get(axis) if isinstance(axes, dict) else None
                curve = data.get("curve") if isinstance(data, dict) else None
                curves[axis] = curve if isinstance(curve, str) and re.fullmatch("[0-9A-F]{80}", curve) else ""
            self._curves = now, curves
        return self._curves[1] if now else {"X": "", "Y": ""}

    def drop_new(self):
        try:
            os.remove(self.new)
        except FileNotFoundError:
            pass

    def accept_new(self):
        os.replace(self.new, self.baseline)


class Run:
    """One quick check or one full calibration."""

    READY = 40.0            # s for the listener to start and to test the sensor
    HOMING = 240.0
    THINKING = {"quick": 60.0, "full": 440.0}
    QUICK_LIMIT = 360.0     # s. Marlin cools the nozzle down after 10 minutes without filament
    MARGIN = 1.0            # s. Marlin's clock may be a little slower than ours
    ASK, EARLY = 5.0, 2.0   # s. Ask this often if it still shakes, but not in the last moments
    HEATING = 1800.0        # s that the line before the marker (M109) may take

    def __init__(self, checker, comm, mode):
        self.checker, self.comm, self.mode = checker, comm, mode
        self.files, self.log = checker.files, checker.log
        self.console = Console(comm, self._look)
        self.listener = None
        self.stop_wanted = threading.Event()
        self.guarded = True         # False: an ending is being cleaned up, or values are being saved
        self.deadline = None
        self.dirty = False          # from the first M495 until the head is homed or its motors are off
        self.changed = False        # the printer's saved values may differ from before
        self.testing = False        # Marlin may be shaking, or about to
        self.again = True           # False: a new full calibration would not make this unclear result better
        self.simple = True          # False: the quick check will often be unclear on this printer
        self.thread = threading.Thread(target=self._run, name="vibration check", daemon=True)

    # -- what may end a run -------------------------------------------------

    def _look(self):
        """Called many times per second while we wait. Raises if we have to end."""
        if not self.guarded:
            return
        if self.stop_wanted.is_set():
            raise Stopped("stopped")
        if self.mode == "full":
            if self.comm.isBusy():
                raise Stopped("a print begins")
        elif not self.comm.isPrinting() or self.comm.isPausing() or self.comm.isCancelling():
            raise Stopped("the print was paused or stopped")
        if self.deadline and time.monotonic() > self.deadline:
            raise Trouble("UNCLEAR", "The check took too long.")
        if self.listener:
            self.listener.look()

    # -- the run ------------------------------------------------------------

    def _run(self):
        try:
            (self._quick if self.mode == "quick" else self._full)()
        except Exception:
            self.log.exception("Unexpected error in the vibration check")
        finally:                    # whatever happened: the print must go on
            self.checker.finished(self)

    def _unexpected(self):
        """A mistake in this program. Clean up like after any other trouble."""
        self.log.exception("Unexpected error in the vibration check")
        return Trouble("INTERNAL", "Unexpected error. See OctoPrint's log.")

    def _measure(self, axis, steps, begin=0, end=0, strength=None):
        """Shake one axis. Return the listener's result. begin, end: percent for the screen."""
        show, share = self.checker.progress.show, (end - begin) / 10.0
        quick = self.mode == "quick"
        if not quick:
            show("HOMING", axis, begin, begin + 3 * share, 50.0)
        try:
            self.listener = Listener(self.checker.listener_command(self.mode, axis, steps, strength), self.log)
        except OSError as err:
            raise Trouble("INTERNAL", "The measuring program could not start: %s." % err.strerror) from None
        try:
            self._wait_for("ready", self.READY)
            ready = self.listener.seen["ready"]
            command, duration = str(ready.get("command")), float(ready.get("duration") or 0)
            match = _COMMAND.match(command)
            if not match or match[1] != axis or not 0 < duration < 200:
                raise Trouble("INTERNAL", "The measuring program wanted a wrong command.")
            if not quick:
                self._must_be_alone()
            begun = self._start_sweep(command)
            self.listener.tell("begin %.6f" % begun)
            if not quick:
                show("SHAKING", axis, begin + 3 * share, begin + 8 * share, duration)
            self._wait_while_shaking(axis, begun + duration)
            self._wait_until(begun + duration + self.MARGIN)
            for _ in range(5):
                if self.console.testing() == "-":
                    self.testing = False
                    break
                self._wait_until(time.monotonic() + self.MARGIN)
            else:
                raise Trouble("PRINTER", "The test runs longer than it should.")
            if not quick:
                show("THINKING", axis, begin + 8 * share, end, 45.0)
            self._wait_for("result", self.THINKING[self.mode])
            return self._checked(self.listener.seen["result"])
        finally:
            listener, self.listener = self.listener, None
            listener.tell("stop")
            try:
                if self.testing and not self.console.gone:
                    self._stop_shaking()
            finally:
                listener.close()

    def _start_sweep(self, command):
        """Return the time when Marlin began to shake."""
        self.dirty = self.testing = True
        self.console.send(command)
        end, started = self.console.echo(), False
        for when, line in self.console.read(self.HOMING):
            if "Starting Resonance Test" in line:
                started = True
            elif started and line.startswith("ok"):
                return when
            elif line == end:       # Marlin has gone on without a test, or its "ok" got lost
                break
        raise Trouble("PRINTER", "The printer did not start the test.")

    def _wait_while_shaking(self, axis, end):
        """The touch screen can end the shaking too, on its own port, and we do not see that. Do not go on then."""
        while True:
            now = self.console.testing()
            if now == "-" and time.monotonic() < end - self.EARLY:
                self.testing = False
                raise Stopped("the shaking was ended at the printer")
            if now not in (axis, "-"):
                raise Trouble("PRINTER", "The printer did not start the test.")
            if time.monotonic() + self.ASK > end:
                return
            self._wait_until(time.monotonic() + self.ASK)

    def _must_be_alone(self):
        """The heaters were off at the start, and OctoPrint does not send such commands now. So if one is on, the touch
        screen has given us up and prints by itself. OctoPrint does not know about that."""
        if others_heat(self.console.temperatures()):
            raise Stopped("somebody else uses the printer")

    def _wait_for(self, event, limit):
        for _ in self.console.read(limit):
            if event in self.listener.seen:
                return
        raise Trouble("INTERNAL", "The measuring program did not answer in time.")

    def _wait_until(self, moment):
        for _ in self.console.read(max(0.0, moment - time.monotonic())):
            pass

    def _checked(self, result):
        verdicts = ("measured",) if self.mode == "full" else ("same", "changed", "unclear")
        verdict = result.get("verdict")
        self.again = result.get("again") is not False
        self.simple = self.simple and result.get("simple") is not False
        self.log.info("The listener's result: %s", result)
        if not result.get("ok") or verdict not in verdicts or verdict == "unclear":
            raise Trouble("UNCLEAR", str(result.get("note") or "The result is not clear."))
        frequency, damping = float(result["frequency"]), float(result["damping"])
        if not (15.0 <= frequency <= 200.0 and 0.0 <= damping < 0.9):
            raise Trouble("UNCLEAR", "The result makes no sense.")
        if result.get("note"):
            self.log.info("Note: %s", result["note"])
        return verdict, frequency, damping

    # -- endings ------------------------------------------------------------

    def _stop_shaking(self):
        """M496. While Marlin homes it gets to this only after the homing. Then the test ends in its first moment."""
        self.guarded, before = False, self.guarded
        try:
            self.console.send("M496")
            self.console.ask("", self.HOMING)
            self.testing = False
        except Trouble as err:
            self.log.warning("The shaking could not be stopped: %s It ends by itself.", err.text)
            raise
        finally:
            self.guarded = before

    def _leave_unhomed(self):
        """Marlin does not know what the test has done to X and Y. Without motors it does not park before a homing.
        It still moves if somebody asks for it, so the direction pins must be right."""
        if self.dirty:
            going_on = self.mode == "quick" and self.comm.isPrinting() and not (
                self.comm.isPausing() or self.comm.isCancelling())
            if not going_on:            # else G28 comes next in the file. That does the same
                for text in TURN_BACK:
                    self.console.send(text)
                # G90 also counts for the extruder. OctoPrint 1.x does not tell; our files are relative
                self.console.send("M83" if getattr(self.comm, "_relativeExtruderRequested", True) else "M82")
            self.console.ask("M84 X Y")
            self.dirty = False

    # -- quick check --------------------------------------------------------

    def _quick(self):
        try:
            say, notes = self._quick_check()
        except Gone as err:
            self.log.warning("Vibration check: %s", err.text)
            return
        except Stopped as err:
            say, notes = "Vibration check stopped", [str(err)]
        except Trouble as err:
            say, notes = "Vibration check skipped", [err.text]
        except Exception:
            say, notes = "Vibration check skipped", [self._unexpected().text]
        self.guarded = False
        try:
            self._leave_unhomed()
            self.console.tell(say)
        except Trouble as err:
            notes.append(err.text)
        self.log.info("%s. %s", say, " ".join(notes))

    def _quick_check(self):
        """Return (text for the screen, [sentences for the log])."""
        missing = self.checker.missing()
        if missing:
            raise Trouble(*missing)
        if not os.path.exists(self.files.baseline):
            return "No check: calibrate first", ["There is no full calibration yet. Start one on the touch screen."]
        self.console.ask("", self.HEATING)      # behind everything that OctoPrint has sent before
        self.deadline = time.monotonic() + self.QUICK_LIMIT
        before = self.console.shaping()
        if not before["X"][0] and not before["Y"][0]:
            return "No check: shaping is off", ["M593 is set to 0 for both axes."]
        steps, calibrated = self.console.steps(), self.files.values()["saved"]
        if set(calibrated) != set("XY"):
            return "No check: calibrate first", ["The values of the last full calibration are lost."]
        usual = self._usual(before)
        wanted, notes, unclear, changed, again = dict(usual), [], [], [], False
        self.console.tell("Vibration check, please wait")
        try:
            for axis in "XY":
                if not before[axis][0]:
                    continue
                try:
                    verdict, frequency, damping = self._measure(axis, steps[axis])
                except Trouble as err:
                    if err.code != "UNCLEAR":
                        raise
                    unclear.append(axis)
                    again = again or self.again
                    notes.append("%s: %s" % (axis, err.text))
                    continue
                notes.append("%s: %.2f Hz, %s." % (axis, frequency, verdict))
                if verdict == "changed":
                    wanted[axis] = (frequency, damping)
                    changed.append(axis)
                elif abs(usual[axis][0] / calibrated[axis][0] - 1.0) > SAME:
                    # "same" means: as in the full calibration. So that value is right, whoever has set another one
                    notes.append("But the printer had %.2f Hz." % usual[axis][0])
                    wanted[axis] = calibrated[axis]
                    changed.append(axis)
        finally:
            if not self.console.gone:
                self._apply(wanted, before, usual)
                live = {axis: wanted[axis] for axis in changed if not same_values(wanted[axis], calibrated[axis])}
                try:
                    self.files.store(calibrated, live)
                except OSError as err:
                    self.log.warning("The values could not be noted: %s", err)
        if unclear and changed:
            return "Vibrations: adjusted %s, %s unclear" % (changed[0], unclear[0]), notes
        if unclear:
            return "Unclear: do a full calibration" if again else "Vibrations: not sure, no change", notes
        if changed:
            return "Vibrations: adjusted " + " and ".join(changed), notes
        return "Vibrations: all good", notes

    def _usual(self, before):
        """The values to go back to. before: what the printer has. What a quick check has set is only for a while."""
        values = self.files.values()
        return {axis: values["saved"][axis] if axis in values["live"] and axis in values["saved"]
                and same_values(before[axis], values["live"][axis]) else before[axis] for axis in "XY"}

    def _apply(self, wanted, before, usual):
        """Set M593 where needed, and only for now: no M500."""
        guarded, self.guarded = self.guarded, False
        try:
            for axis in "XY":
                if not same_values(wanted[axis], before[axis]):
                    try:
                        self.console.set_shaping(axis, *wanted[axis])
                    except Trouble:
                        self.console.send("M593 %s F%.2f D%.3f" % ((axis,) + usual[axis]))
                        raise
        finally:
            self.guarded = guarded

    # -- full calibration ---------------------------------------------------

    def _full(self):
        show, results = self.checker.progress.show, {}
        ending = ("DONE", "", "The new values are saved.", "Calibration done")
        try:
            self._full_calibration(results)
            if not self.simple:
                ending = ("DONE", "NOQUICK", ending[2] + " But the quick check before a print will often be unsure on "
                          "this printer, because it does not swing like a simple spring.", ending[3])
        except Stopped as err:
            ending = ("STOPPED", "", "Stopped: %s." % err, "Calibration stopped")
        except Trouble as err:
            ending = ("FAILED", err.code, err.text, "Calibration failed")
        except Exception:
            err = self._unexpected()
            ending = ("FAILED", err.code, err.text, "Calibration failed")
        if ending[0] != "DONE":
            ending = (ending[0], ending[1], ending[2] + (
                " The printer's values may be new. Calibrate again." if self.changed else
                " Nothing was changed."), ending[3])
        self.guarded = False
        try:
            if not self.console.gone and not self.comm.isClosedOrError():
                if others_heat(self.console.temperatures()):
                    self.log.warning("Somebody else uses the printer, so its motors stay as they are.")
                else:
                    self._leave_unhomed()
                self.console.tell(ending[3])
                self.console.ask("")
        except Trouble as err:
            self.log.warning("After the calibration: %s", err.text)
        self.log.info("Full calibration: %s %s", ending[0], ending[2])
        percent = 100 if ending[0] == "DONE" else 0
        show(ending[0], begin=percent, end=percent, code=ending[1], text=ending[2])

    def _full_calibration(self, results):
        self.files.drop_new()
        now = self.console.temperatures()
        if heater_is_on([now["T"] + (NOZZLE_WARM,), now["B"] + (BED_WARM,)]):
            raise Trouble("HOT", "Nozzle or bed is on or still warm.")
        before, steps, leveling = self.console.shaping(), self.console.steps(), self.console.leveling()
        self.console.tell("Calibration: keep away")
        for number, axis in enumerate("XY"):
            part = steps[axis], 2 + 45 * number, 47 + 45 * number
            try:
                _, frequency, damping = self._measure(axis, *part)
            except Trouble as err:
                if err.strength != 1:
                    raise
                self.log.info("%s Again, but weaker.", err.text)
                _, frequency, damping = self._measure(axis, *part, strength=1)
            results[axis] = (frequency, damping)
        self._must_be_alone()
        self.checker.progress.show("SAVING", "-", 92, 99, 25.0)
        if not os.path.exists(self.files.new):
            raise Trouble("INTERNAL", "The measuring program left no data for later checks.")
        # First home and switch the bed mesh on again, as it was before. M500 also saves if it is on.
        self.console.ask("G28 X Y", self.HOMING)
        self.dirty = False
        if leveling is not None:
            self.console.ask("M420 S%d" % leveling)
        self._look()
        self.guarded = False            # from here to the end in one go. It takes a second or two
        self._save(results, self._usual(before))
        self.files.accept_new()
        self.files.store(results, {})

    def _save(self, results, usual):
        saving, self.changed = False, True
        try:
            for axis in "XY":
                self.console.set_shaping(axis, *results[axis])
            saving = True
            reply = "\n".join(self.console.ask("M500"))
            if "Error" in reply or "Stored" not in reply:
                raise Trouble("PRINTER", "The printer did not confirm that it saved the values.")
        except Gone:
            raise
        except Trouble:
            for axis in "XY":
                self.console.set_shaping(axis, *usual[axis])
            if saving:                  # the new values may be stored already
                self.console.ask("M500")
            self.changed = False
            raise


class Checker:
    """The one object behind the plugin."""

    NUDGE = 1.0     # s

    def __init__(self, folder, listener, python="/usr/bin/python3", spi="/dev/spidev0.0", log=None):
        self.files = Files(folder)
        self.listener, self.python, self.spi = listener, python, spi
        self.log = log or logging.getLogger(__name__)
        self.progress = Progress()
        self.comm = None            # OctoPrint's newest connection
        self._run = None
        self._lock = threading.Lock()   # held only for a moment, never while calling OctoPrint

    # -- called by OctoPrint's threads --------------------------------------

    def received(self, comm, line):
        """Every line from the printer."""
        when = time.monotonic()
        self.comm = comm
        run = self._run
        if run and run.comm is comm and line:
            if run.mode == "full" and line.strip() == STOP_LINE:
                run.stop_wanted.set()       # the screen cannot reach us in the usual way. Remember it until it counts
            run.console.hear(line, when)

    def queuing(self, comm, command, gcode, tags):
        """Every command before OctoPrint sends it. Return True to swallow it."""
        tags = tags or ()
        if gcode == "M118" and "source:file" in tags and is_marker(command):
            self._start_quick(comm)
            return True
        run = self._run
        if run and run.mode == "full" and gcode and "plugin:vibration_check" not in tags and _BLOCKED.match(gcode):
            self.log.info("Not sent during the calibration: %s", command)
            return True
        return False

    def before_disconnect(self):
        """Commands to send before OctoPrint lets go of the printer, or None."""
        run = self._run
        if not run:
            return None
        run.stop_wanted.set()           # it must not start another test now
        return ["M496", *TURN_BACK, "M84 X Y"] if run.dirty else None

    # -- starting and ending ------------------------------------------------

    def _claim(self, comm, mode):
        run = Run(self, comm, mode)
        with self._lock:
            if self._run:
                return None
            self._run = run
        return run

    def _release(self, run):
        # In this order: the lines that follow must not meet a run that is over.
        # The hold belongs to the connection, so it is taken back there and not on a newer one.
        with self._lock:
            self._run = None
        run.comm.set_job_on_hold(False)

    def finished(self, run):
        """The last thing a run does, in every case."""
        self._release(run)
        # OctoPrint now sends M400 for a Pause or Stop. If Marlin's "ok" is faster than OctoPrint's own threads,
        # OctoPrint waits forever for a next one. During a print this cannot happen, but now the head stands still.
        for _ in range(3):
            time.sleep(self.NUDGE)
            if self._run or not (run.comm.isPausing() or run.comm.isCancelling()):
                return
            run.comm.sendCommand("M105", force=True, tags=set(TAGS))

    def _launch(self, run):
        try:
            run.thread.start()
        except RuntimeError:            # no memory for a thread
            self.log.exception("The vibration check could not start")
            self._release(run)
            return False
        return True

    def _start_quick(self, comm):
        """In a thread of OctoPrint that holds its sending locks, so never wait long here."""
        run = self._claim(comm, "quick")
        if not run:
            self.log.warning("Vibration check skipped: another one is running")
            return
        for _ in range(20):
            if comm.set_job_on_hold(True, blocking=False):
                self._launch(run)
                return
            time.sleep(0.002)
        with self._lock:
            self._run = None
        self.log.warning("Vibration check skipped: OctoPrint could not hold the print")

    def missing(self):
        """(code, sentence) if this Pi cannot measure, else None"""
        if not os.path.exists(self.listener):
            return "NOSENSOR", "The measuring program is not installed."
        if not os.path.exists(self.spi):
            return "NOSENSOR", "The sensor port (SPI) is off."
        return None

    def start(self, temperatures=None):
        """Start a full calibration. temperatures: OctoPrint's newest ones, for a quick no. Return the status."""
        comm, run = self.comm, self._run
        if run and run.mode == "full":
            return self.status()
        refusal = self.missing()
        if refusal:
            return self._refuse(*refusal)
        if comm is None or not comm.isOperational():
            return self._refuse("PRINTER", "OctoPrint is not connected to the printer.")
        if heater_is_on(temperatures or []) and not comm.isBusy():
            return self._refuse("HOT", "Nozzle or bed is on or still warm.")
        run = None if comm.isBusy() else self._claim(comm, "full")
        if not run:
            return self._refuse("PRINTING", "A print is running.")
        # The hold also keeps back a print that somebody starts meanwhile, from its very first line
        if not comm.set_job_on_hold(True):
            with self._lock:
                self._run = None
            return self._refuse("INTERNAL", "OctoPrint could not be held.")
        if comm.isBusy():
            self._release(run)
            return self._refuse("PRINTING", "A print is running.")
        self.log.info("Full calibration starts")
        self.progress.show("HOMING", "X", 0, 2, 5.0)
        if not self._launch(run):
            return self._refuse("INTERNAL", "The calibration could not start.")
        return self.status()

    def _refuse(self, code, text):
        self.log.info("No calibration: %s", text)
        self.progress.show("FAILED", code=code, text=text)
        return self.status()

    def stop(self):
        """End a full calibration. The status changes when the printer stands still."""
        run = self._run
        if run and run.mode == "full":
            run.stop_wanted.set()
        return self.status()

    def shut_down(self):
        run = self._run
        if run:
            run.stop_wanted.set()
            run.thread.join(8.0)

    # -- questions ----------------------------------------------------------

    def status(self):
        status = self.progress.read()
        if status["state"] == "IDLE":
            problem = self.missing()
            if not problem and (self.comm is None or not self.comm.isOperational()):
                problem = "NOPRINTER", "OctoPrint is not connected to the printer."
            if problem:
                status.update(state="NONE", code=problem[0], text=problem[1])
        saved, curves = self.files.values()["saved"], self.files.curves()
        for name, axis in (("x", "X"), ("y", "Y")):
            status[name] = saved[axis][0] if axis in saved else None
            status["curve_" + name] = curves[axis]
        return status

    def listener_command(self, mode, axis, steps, strength=None):
        more = ["--strength", str(strength)] if strength else []
        return [self.python, "-I", self.listener, "--mode", mode, "--axis", axis, "--steps-per-mm", "%.2f" % steps,
                "--baseline", self.files.baseline, "--spi", self.spi] + more
