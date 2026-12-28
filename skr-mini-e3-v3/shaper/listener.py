#!/usr/bin/env python3
"""Listens to the sensor while somebody else lets the printer shake. For the OctoPrint plugin, one axis per call.

  python3 -I listener.py --mode quick|full --axis X|Y --steps-per-mm 80.00 --baseline FILE

It tells what happens on stdout, one JSON object per line: "ready" with the command for the printer, "recorded",
and then "result" or "error". On stdin it takes "begin <time.monotonic() of Marlin's ok>" and "stop". The end of
stdin means stop too, so it cannot outlive its parent.

It never talks to the printer. measure_shaping.py is the program for people.
"""

import argparse
import json
import os
import sys
import threading
import time

# "python3 -I" does not look for our other files by itself
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import quick  # noqa: E402
from adxl345 import Adxl345, NoisyError, Recording, SensorError, SpiDevice, check_still, hurry  # noqa: E402
from analysis import analyze  # noqa: E402
from printer import Clock  # noqa: E402
from sweep import Sweep  # noqa: E402

VERSION = 1                 # of the baseline file
CALM = 0.8                  # s of listening while nothing moves
LOUDEST = {"full": 0.15, "quick": 0.30}     # g of noise. Before a print the fans run
AFTER = 0.5                 # s to listen on after the sweep
WAIT = 300.0                # s. Homing and heating may take this long
CALCULATE = {"full": 420.0, "quick": 55.0}  # s. A little less than the plugin waits
PAIR = 70                   # degrees. X and Y are at right angles, if the sensor sits still


class GiveUp(Exception):
    """An "error" for the parent: a code for programs and a sentence for people."""

    def __init__(self, code, text, **more):
        super().__init__(text)
        self.code, self.more = code, more


class World:
    """The connections to the outside. tests/pretend.py has another one."""

    clock, pretend = Clock(), False

    def open_bus(self, args):
        return SpiDevice(args.spi, 2000000)

    def prepare(self, args, sweep):
        pass

    def began(self, when):
        """The parent's clock is ours: time.monotonic() counts for the whole Pi."""
        return when


def find_world():
    """The real world, or a pretend one if a test asks for it."""
    wish = os.environ.get("VIBRATION_CHECK_PRETEND")
    if not wish:
        return World()
    sys.path.insert(1, os.path.join(sys.path[0], "tests"))
    import pretend
    return pretend.PretendWorld(json.loads(wish))


class Parent:
    """The program that has started us."""

    def __init__(self):
        self.started = None         # what came with "begin"
        self.stopped = False
        self.leave = threading.Event()      # set: nothing has to be cleaned up any more, so stop at once
        self._lock = threading.Lock()
        self._limit = None
        for work in (self._read, self._watch):
            threading.Thread(target=work, daemon=True).start()

    def say(self, **event):
        """Exactly one line. If nobody reads any more, there is no reason to go on."""
        try:
            with self._lock:
                sys.stdout.write(json.dumps(event) + "\n")
                sys.stdout.flush()
        except (OSError, ValueError):
            os._exit(1)

    def _read(self):
        try:
            for line in sys.stdin:
                words = line.split()
                if words[:1] == ["stop"]:
                    break
                if words[:1] == ["begin"] and len(words) == 2:
                    try:
                        self.started = float(words[1])
                    except ValueError:
                        pass
        except (OSError, ValueError):
            pass
        self.stopped = True
        self.leave.wait(2.0)        # let the sensor be switched off. But never wait for long
        os._exit(0)

    def limit(self, seconds):
        """End the program after this time, whatever it does then."""
        self._limit = time.monotonic() + seconds

    def _watch(self):
        """For a system call that never returns, or a calculation without an end."""
        while True:
            time.sleep(0.5)
            if self._limit and time.monotonic() > self._limit:
                self.say(event="error", code="INTERNAL", text="The measuring program got stuck.")
                os._exit(1)


class Stopped(Exception):
    pass


def load_axis(path, axis):
    """The data of one axis from a baseline file, or None."""
    try:
        with open(path, encoding="utf-8") as file:
            data = json.load(file)
        if data["version"] != VERSION:
            return None
        base = data["axes"].get(axis)
        if base is not None:
            quick.valid(base)
        return base
    except (OSError, ValueError, KeyError, TypeError, AttributeError, IndexError):
        return None


def save_axis(path, axis, base):
    """Add one axis to FILE.new. The plugin gives it its real name after M500 has worked."""
    new = path + ".new"
    axes = {name: found for name in "XY" for found in [load_axis(new, name)] if found}
    axes[axis] = base
    part = new + ".part"
    with open(part, "w", encoding="utf-8") as file:
        json.dump({"version": VERSION, "axes": axes}, file, indent=1)
        file.write("\n")
        file.flush()
        os.fsync(file.fileno())
    os.replace(part, new)


class Measurement:
    def __init__(self, args, world, parent):
        self.args, self.world, self.parent, self.clock = args, world, parent, world.clock
        self.sensor = None

    def run(self):
        args = self.args
        base = None
        if args.mode == "quick":
            base = load_axis(args.baseline, args.axis)
            if not base:
                raise GiveUp("NOBASELINE", "There is no full calibration yet for %s." % args.axis)
            sweep = quick.quick_sweep(base, args.steps_per_mm)
        else:
            sweep = Sweep(60.0, 2 if args.strength == 2 else 1, steps_per_mm=args.steps_per_mm)
        self.world.prepare(args, sweep)
        try:
            calm, samples, start = self.record(sweep)
        except NoisyError as err:
            raise GiveUp("NOISY", sentence(err)) from None
        except SensorError as err:
            raise GiveUp("NOSENSOR", sentence(err)) from None
        except OSError as err:
            raise GiveUp("NOSENSOR", "The sensor cannot be read: %s." % (err.strerror or err)) from None
        self.parent.say(event="recorded")
        self.parent.leave.set()             # from here on "stop" ends us at once
        self.parent.limit(CALCULATE[args.mode])
        if hasattr(os, "nice"):
            os.nice(5)                      # OctoPrint and the screen come first
        gravity, noise = quick.rest(calm)
        if args.mode == "quick":
            self.compare(base, samples, sweep, start, gravity, noise)
        else:
            self.calibrate(samples, sweep, start, gravity)

    # The sensor

    def record(self, sweep):
        """Return (samples while nothing moves, samples of the sweep, start of the sweep)."""
        self.parent.limit(20.0)
        self.sensor = Adxl345(self.world.open_bus(self.args), self.clock)
        self.sensor.start()
        hurry(True)
        try:
            recording = Recording(self.clock)
            self.listen(recording, self.after(0.03))
            recording.clear()                   # the first samples may be from before
            self.listen(recording, self.after(CALM))
            calm = recording.samples()
            check_still(calm, LOUDEST[self.args.mode])
            extra = {"pretend": True} if self.world.pretend else {}
            self.parent.limit(WAIT + 10.0)
            self.parent.say(event="ready", command=sweep.command(self.args.axis),
                            duration=round(sweep.duration, 2), rate=round(calm.rate), **extra)
            too_long = self.after(WAIT)
            self.listen(recording, lambda: self.parent.started is not None or too_long(), waiting=True)
            if self.parent.started is None:
                raise GiveUp("INTERNAL", "The shaking did not begin.")
            start = self.world.began(self.parent.started)
            if not -1.0 < self.clock.now() - start < 1.5:
                raise GiveUp("INTERNAL", "The message that the shaking begins came at a wrong time.")
            self.parent.limit(sweep.duration + 20.0)
            self.listen(recording, self.after(start + sweep.duration + AFTER - self.clock.now()))
        finally:
            hurry(False)
            try:
                self.sensor.stop()
            except Exception:
                pass                    # it may be the reason why we are here
        return calm, recording.samples(), start

    def after(self, seconds):
        """A function that says if this time is over."""
        end = self.clock.now() + seconds
        return lambda: self.clock.now() > end

    def listen(self, recording, enough, waiting=False):
        while not enough():
            if self.parent.stopped:
                raise Stopped
            self.sensor.read_new(recording)
            if waiting and recording.count > 16000:
                recording.keep(8000)        # homing is not interesting, but the last seconds may be
            self.clock.sleep(0.003)

    # The two ways to look at the data

    def compare(self, base, samples, sweep, start, gravity, noise):
        found = quick.check(base, samples, sweep, start, gravity, noise)
        clear = found.verdict != "unclear"
        # An unclear number stays here, so that nobody can use it by mistake
        self.parent.say(event="result", ok=clear, verdict=found.verdict,
                        frequency=round(found.frequency, 2) if clear else 0.0,
                        damping=round(found.damping, 3) if clear else 0.0, note=found.note,
                        again=found.again, late=round(found.seen.get("late", 0.0), 3))

    def calibrate(self, samples, sweep, start, gravity):
        args = self.args
        result = analyze(args.axis, samples, sweep, start)
        if result.refusals:
            text = " ".join(map(sentence, result.refusals))
            if "stronger than the sensor" in text and args.strength > 1:
                raise GiveUp("UNCLEAR", "The shaking was stronger than the sensor can measure.", strength=1)
            lost = "were lost" in text or "samples are missing" in text or "no samples" in text
            raise GiveUp("LOST" if lost else "UNCLEAR", text)
        base = quick.reference(result, samples, start, gravity)
        base["measured"] = time.strftime("%Y-%m-%d %H:%M")
        other = load_axis(args.baseline + ".new", "XY".replace(args.axis, ""))
        if other:
            turn = quick.angle(base["direction"], other["direction"])
            if not PAIR <= turn <= 180 - PAIR:
                raise GiveUp("UNCLEAR", "The sensor saw X and Y shake in nearly the same direction. "
                                        "Is the sensor or the head loose?")
        try:
            save_axis(args.baseline, args.axis, base)
        except OSError as err:
            raise GiveUp("INTERNAL", "The result could not be stored: %s." % (err.strerror or err)) from None
        if not quick.simple(base):
            result.notes.append("This axis does not swing like one simple spring. So the quick check before a print "
                                "will often say that it is unclear.")
        self.parent.say(event="result", ok=True, verdict="measured", frequency=round(result.frequency, 2),
                        damping=round(result.damping, 3), note=" ".join(map(sentence, result.notes)),
                        simple=quick.simple(base), late=round(result.delay, 3))


def sentence(text):
    """With a capital letter and one full stop."""
    text = str(text).strip()
    return text[:1].upper() + text[1:] + ("" if text.endswith((".", "?")) else ".")


def parse(argv):
    parser = argparse.ArgumentParser(description="Listen to the sensor for the OctoPrint plugin.")
    parser.add_argument("--mode", choices=("quick", "full"), required=True)
    parser.add_argument("--axis", choices=("X", "Y"), required=True)
    parser.add_argument("--steps-per-mm", type=float, required=True)
    parser.add_argument("--baseline", required=True, metavar="FILE")
    parser.add_argument("--spi", default="/dev/spidev0.0")
    parser.add_argument("--strength", type=int, choices=(1, 2), default=2, help="how hard to shake, only for full")
    args = parser.parse_args(argv)
    if not 1.0 <= args.steps_per_mm <= 10000.0:
        parser.error("--steps-per-mm makes no sense")
    return args


def main(argv=None):
    args = parse(argv)
    parent = Parent()
    code = 0
    try:
        Measurement(args, find_world(), parent).run()
    except Stopped:
        pass
    except GiveUp as err:
        parent.say(event="error", code=err.code, text=str(err), **err.more)
    except BaseException as err:        # a mistake in this program, no memory left, ...
        parent.say(event="error", code="INTERNAL", text="Unexpected error (%s)." % type(err).__name__)
        import traceback
        traceback.print_exc()
        code = 1
    parent.leave.set()
    try:
        sys.stderr.flush()
    except (OSError, ValueError):
        pass
    os._exit(code)                      # do not wait for the thread that reads stdin


if __name__ == "__main__":
    main()
