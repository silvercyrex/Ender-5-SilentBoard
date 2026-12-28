#!/usr/bin/env python3
"""Measures the ringing of the printer's head and suggests values for M593.

Run it on the Raspberry Pi, with the ADXL345 on the print head:

  sudo python3 measure_shaping.py --check-sensor     only test the sensor, nothing moves
  sudo python3 measure_shaping.py                    measure X and Y
  python3 measure_shaping.py --replay FILE.csv.gz    look at an old measurement again

See README.md first. The printer homes and shakes.
"""

import argparse
import datetime
import gc
import gzip
import json
import os
import signal
import sys
from array import array

from adxl345 import Adxl345, Recording, Samples, SensorError, SpiDevice, check_still
from analysis import analyze, check_pair
from chart import draw
from printer import (Clock, OctoPrint, OctoPrintError, Printer, PrinterError, SerialPort,
                     find_port, users_of)
from sweep import Sweep

SCREEN_FLAG = "/run/printer-wifi/reconnect"     # exists while the touch screen prints
NOZZLE_WARM, BED_WARM = 50.0, 45.0


class Problem(Exception):
    """A reason to stop, in words for the user."""


class Interrupted(BaseException):
    """Ctrl+C, a closed terminal or a shutdown."""


# --- What a test replaces ----------------------------------------------------

class System:
    """The connections to the outside world."""

    clock = Clock()

    def say(self, text=""):
        try:
            print(text, flush=True)
        except (OSError, ValueError):
            pass                # the terminal is gone. Stopping the printer matters more

    def ask(self, question, idle=None):
        """Ask on the terminal. idle() is called while the user thinks."""
        import select
        self.say(question)
        while not select.select([sys.stdin], [], [], 0.05)[0]:
            if idle:
                idle()
        return sys.stdin.readline().strip()

    def open_bus(self, args):
        return SpiDevice(args.spi, args.spi_speed)

    def open_port(self, path):
        return SerialPort(path)

    def find_port(self):
        return find_port()

    def users_of(self, path):
        return users_of(path)

    def octoprint(self, args):
        return OctoPrint(args.key_file, self.clock)

    def screen_prints(self):
        return os.path.exists(SCREEN_FLAG)

    def hurry(self, on):
        """Ask Linux to serve us before other programs while we record. Works only as root."""
        (gc.disable if on else gc.enable)()
        try:
            os.sched_setscheduler(0, os.SCHED_FIFO if on else os.SCHED_OTHER, os.sched_param(5 if on else 0))
        except (AttributeError, OSError):
            pass

    def on_signal(self, handler):
        for name in ("SIGINT", "SIGTERM", "SIGHUP"):
            if hasattr(signal, name):
                signal.signal(getattr(signal, name), handler)


# --- Files -------------------------------------------------------------------

def save_samples(path, samples, sweep, axis, start):
    """Raw counts with times. Time 0 is Marlin's "ok", when the sweep begins."""
    head = {"axis": axis, "accel": sweep.accel, "correction": sweep.correction, "start": sweep.start,
            "end": sweep.end, "octave": sweep.octave, "steps_per_mm": sweep.steps_per_mm,
            "period": samples.period, "lost": samples.lost, "jitter": samples.jitter,
            "broken": samples.broken, "g_per_count": 0.0039}
    with gzip.open(path, "wt", compresslevel=3, encoding="ascii", newline="\n") as file:
        file.write("# %s\ntime_s,x,y,z\n" % json.dumps(head))
        file.writelines("%.6f,%d,%d,%d\n" % (t - start, a, b, c)
                        for t, a, b, c in zip(samples.time, samples.x, samples.y, samples.z))


def load_samples(path):
    """Return (axis, samples, sweep). The sweep starts at time 0."""
    with gzip.open(path, "rt", encoding="ascii") as file:
        head = json.loads(file.readline()[2:])
        file.readline()
        time, x, y, z = array("d"), array("h"), array("h"), array("h")
        for line in file:
            t, a, b, c = line.split(",")
            time.append(float(t))
            x.append(int(a))
            y.append(int(b))
            z.append(int(c))
    sweep = Sweep(head["accel"], head["correction"], head["start"], head["end"], head["octave"],
                  head["steps_per_mm"])
    return head["axis"], Samples(x, y, z, time, head["period"], head["lost"], head["jitter"],
                                 head["broken"]), sweep


def give_to_user(path):
    """With sudo, new files belong to root. Hand them to the person who typed it."""
    if hasattr(os, "chown") and os.environ.get("SUDO_UID", "").isdigit():
        os.chown(path, int(os.environ["SUDO_UID"]), int(os.environ.get("SUDO_GID", "-1")))


# --- The measurement ---------------------------------------------------------

class Measurement:
    def __init__(self, args, system):
        self.args, self.system, self.clock, self.say = args, system, system.clock, system.say
        self.sensor = self.printer = self.port = self.octoprint = None
        self.dirty = False              # True from the first M495 until the head is homed again
        self.homing = False
        self.stopping = False
        self.reconnect_by_hand = False
        self.lost = False               # True: the printer must be switched off and on
        self.longest = 0.0
        self.folder = self.log = None

    # Ctrl+C and friends

    def interrupt(self, *_):
        if not self.stopping:
            self.stopping = True
            raise Interrupted
        # A second time, while we wait for the printer: do not wait any longer.
        # No exception here, so nothing can keep the rest of the clean-up from running.
        if self.dirty and self.printer:
            self.emergency()

    def emergency(self):
        self.lost = True
        try:
            self.printer.emergency()
        except Exception:
            pass

    # Steps

    def check_sensor(self, seconds):
        self.sensor = Adxl345(self.system.open_bus(self.args), self.clock)
        self.sensor.start()
        recording = Recording(self.clock)
        self.system.hurry(True)
        try:
            self.clock.sleep(0.02)
            self.sensor.read_new(recording)     # the first samples may be from before
            recording.clear()
            end = self.clock.now() + seconds
            while self.clock.now() < end:
                self.sensor.read_new(recording)
                self.clock.sleep(0.003)
        finally:
            self.system.hurry(False)
        samples = recording.samples()
        gravity, noise = check_still(samples)
        self.say("Sensor: ADXL345, %.0f samples per second, %d lost, gravity %.2f g, noise %.3f g."
                 % (samples.rate, samples.lost, gravity, noise))
        if samples.lost > 0.005 * len(samples):
            self.say("NOTE: the Pi is a little too slow right now. Close OctoPrint's page and other programs.")

    def take_port(self):
        if self.system.screen_prints():
            raise Problem("the touch screen is printing, or was until a minute ago. Try again later")
        self.octoprint = self.system.octoprint(self.args)
        state = self.octoprint.state()
        if state == "printing":
            raise Problem("OctoPrint is printing or paused")
        if state in ("open", "opening"):
            self.say("Disconnecting OctoPrint from the printer. It is connected again at the end.")
            self.octoprint.disconnect()
        path = self.args.port or self.system.find_port()
        users = self.system.users_of(path)
        if users:
            self.system.ask("The printer's port is in use by: %s.\nOpen OctoPrint's page, press Disconnect "
                            "(Connection, top left), then press Enter here." % ", ".join(users))
            users = self.system.users_of(path)
            if users:
                raise Problem("the printer's port is still in use by: %s" % ", ".join(users))
            self.reconnect_by_hand = True
        self.port = self.system.open_port(path)
        self.printer = Printer(self.port, self.clock, self.write_log)

    def check_printer(self):
        self.printer.connect()
        axis = self.printer.test_axis()
        if axis is None:
            raise Problem("this firmware does not know M495, so it is older than this program. Build and flash "
                          "the present one. See the README, 'Firmware'")
        self.current = self.printer.shaping()
        self.steps = self.printer.steps_per_mm()
        temperatures = self.printer.temperatures()
        for name, limit, words in (("T", NOZZLE_WARM, "nozzle"), ("B", BED_WARM, "bed")):
            now, target = temperatures[name]
            if target > 0:
                raise Problem("the %s is switched on (%.0f). Is somebody printing? Switch it off first"
                              % (words, target))
            if now > limit:
                answer = self.system.ask("The %s is still warm (%.0f degrees). It may ooze or burn. "
                                         "Type warm to go on anyway:" % (words, now), self.drain)
                if answer != "warm":
                    raise Problem("let it cool down first")

    def drain(self):
        """Read and forget. Otherwise Marlin would wait for us one day."""
        while self.printer.line() is not None:
            pass

    def confirm(self, sweeps):
        total = sum(sweep.duration for sweep in sweeps.values()) + 60 * len(sweeps)
        self.say("""
WARNING: the printer moves by itself now, for about %d minutes.
  - It homes X, Y and Z, goes to the middle and shakes the head, first slowly, then fast. It is loud.
  - Nobody prints, also not from the touch screen. Do not touch the screen until the end.
  - The bed is empty, the filament cannot catch, no tools lie in the printer.
  - The sensor is screwed on. Its cable reaches the back right corner without pulling.
  - Sensor, screws, plug and cable are at least 5 mm higher than the nozzle tip, and nothing hangs near the
    BLTouch. Otherwise homing presses them onto the bed, and Ctrl+C does not stop homing.
Ctrl+C stops the shaking at any time. In real danger, use the printer's power switch.""" % round(total / 60))
        if self.system.ask("Type yes to start:", self.drain) != "yes":
            raise Problem("nothing was moved")
        # Time has passed. Look again.
        for now, target in self.printer.temperatures().values():
            if target > 0:
                raise Problem("a heater was switched on meanwhile")

    def shake(self, axis, sweep):
        """One sweep. Return (samples, start time)."""
        recording = Recording(self.clock)
        self.sensor.start()
        self.clock.sleep(0.02)

        def listen():
            self.sensor.read_new(recording)
            if not start and recording.count > 6400:
                recording.clear()           # homing is not interesting

        start = None
        self.say("%s: homing ..." % axis)
        self.system.hurry(True)
        try:
            self.dirty = self.homing = True
            # Marlin homes, goes to the middle, starts the sweep and says "ok", all in this order
            self.printer.command(sweep.command(axis), silence=15.0, limit=240.0, idle=listen)
            start = self.clock.now()
            self.homing = False
            self.say("%s: shaking for %.0f seconds" % (axis, sweep.duration))
            self.printer.send("M495")       # is it really running?
            running, said = None, 0
            end = start + sweep.duration + 1.0
            while self.clock.now() < end:
                listen()
                line = self.printer.line()
                if line and "Axis:" in line:
                    running = line.split("Axis:")[1].strip()
                    if running != axis:
                        raise Problem("Marlin did not start the test. Run this program again")
                passed = self.clock.now() - start
                if running is None and passed > 5.0:
                    raise PrinterError("the printer does not answer during the test")
                if passed > said + 15 and passed < sweep.duration:
                    said += 15
                    self.say("   %3.0f Hz" % sweep.frequency_at(passed))
                self.clock.sleep(0.003)
            if self.printer.test_axis() != "-":
                raise Problem("the test runs longer than it should")
        finally:
            self.system.hurry(False)
        self.sensor.stop()
        return recording.samples(), start

    def stop(self):
        """Stop the shaking after a problem, whatever it was. Never raises an Exception."""
        self.say("Stopping ... (Ctrl+C again: emergency stop)")
        if self.homing:
            self.say("Marlin finishes the homing first. That can take a minute.")
        try:
            how = self.printer.stop_shaking()
            text = {"stopped": "The printer stands still. The motors of X and Y are off, the heaters too.",
                    "motors off": "The motors of X and Y are off, so the head stands still. Marlin itself "
                                  "may count on for up to two minutes. Then switch the printer off and on.",
                    "emergency": "Emergency stop sent (M112). Switch the printer off and on.",
                    }[how]
            if how == "emergency":
                self.lost = True
            else:
                text += "\nPress Home on the screen before you move anything."
            self.say(text)
        except Exception as err:
            if not isinstance(err, PrinterError):       # not the printer's fault. It may still listen
                self.emergency()
            self.lost = True
            self.say("The printer takes no more commands: %s.\nSwitch it off and on, at once if it still "
                     "shakes. The shaking ends by itself after %.0f seconds at the latest."
                     % (str(err) or type(err).__name__, self.longest))
        finally:
            self.dirty = False          # not earlier: a second Ctrl+C looks at it

    # Everything

    def run(self):
        args = self.args
        accel, correction = 60.0 * min(1.0, args.strength), max(1, int(args.strength))
        code = 1
        try:
            self.check_sensor(10.0 if args.check_sensor else 3.0)
            if args.check_sensor:
                return 0
            self.take_port()
            self.check_printer()
            sweeps = {axis: Sweep(accel, correction, end=args.to, steps_per_mm=self.steps[axis])
                      for axis in args.axes}
            self.longest = max(sweep.duration for sweep in sweeps.values())
            self.confirm(sweeps)
            self.make_folder()
            results = []
            for axis, sweep in sweeps.items():
                samples, start = self.shake(axis, sweep)
                self.say("%s: calculating ..." % axis)
                path = os.path.join(self.folder, axis + ".csv.gz")
                save_samples(path, samples, sweep, axis, start)
                give_to_user(path)
                results.append(analyze(axis, samples, sweep, start))
            # Marlin does not know that the test turned its direction pins. Homing sets them
            # right, and it switches the bed mesh on again, which M495 had switched off.
            self.homing = True
            self.printer.command("G28 X Y", silence=15.0, limit=120.0)
            self.dirty = self.homing = False
            check_pair(results)
            report(results, self.current, self.say)
            self.save_chart(results)
            code = self.offer([result for result in results if result.ok])
        except (Problem, PrinterError, SensorError, OctoPrintError, OSError) as err:
            self.finish_early(str(err))
        except Interrupted:
            self.finish_early("interrupted")
        except BaseException as err:        # a mistake in this program, no memory left, ...
            self.finish_early("unexpected error (%s)" % type(err).__name__)
            raise
        finally:
            self.stopping = True
            if self.dirty:                  # Ctrl+C came in the middle of the lines above
                self.stop()
            self.clean_up()
        return code

    def finish_early(self, reason):
        self.stopping = True
        self.say("\nSTOPPED: %s%s" % (reason, "" if reason.endswith(".") else "."))
        if self.dirty:
            self.stop()

    def clean_up(self):
        for action in (lambda: self.sensor and self.sensor.stop(), lambda: self.port and self.port.close(),
                       lambda: self.log and self.log.close()):
            try:
                action()
            except Exception:
                pass
        connected = None
        if self.octoprint and self.octoprint.disconnected:
            self.say("Connecting OctoPrint to the printer again ...")
            try:
                connected = self.octoprint.give_back(wait=not self.lost)
            except Exception:
                connected = False
        if self.lost:
            self.say("Switch the printer off and on. Then press Connect on OctoPrint's page.")
        elif connected:
            self.say("OctoPrint is connected to the printer again.")
        elif connected is False:
            self.say("OctoPrint could not be connected again. Press Connect on its page.")
        elif self.reconnect_by_hand:
            self.say("Press Connect on OctoPrint's page now.")

    def offer(self, good):
        """Ask, then set and save. Return the exit code."""
        if not good:
            self.say("\nNothing was changed. Fix what is named above and run this again.")
            return 2
        self.say("\nThese commands would set the new values:")
        for result in good:
            self.say("  M593 %s F%.2f D%.3f" % (result.axis, result.frequency, result.damping))
        self.say("  M500   (saves these and all other current settings)")
        if self.system.ask("Type yes to do that now:", self.drain) != "yes":
            self.say("Nothing was changed.")
            return 0
        saving = False
        try:
            for result in good:
                self.printer.set_shaping(result.axis, result.frequency, result.damping)
            saving = True
            self.printer.save()
        except BaseException:
            self.stopping = True
            self.say("Something went wrong. Putting the old values back.")
            try:
                self.printer.synchronize()      # skip answers that come late
                for result in good:
                    self.printer.set_shaping(result.axis, *self.current[result.axis])
                if saving:                      # the new values may be stored already
                    self.printer.save()
                self.say("The old values are set%s again." % (" and saved" if saving else ""))
            except Exception as err:
                self.say("That did not work: %s.\nThe new values may be set%s. To switch the shaper off, send "
                         "M593 F0, then M500." % (err, " and stored" if saving else ""))
            raise
        self.say("Set and saved. To undo: M593 F0, then M500.")
        return 0

    # Files

    def make_folder(self):
        name = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
        self.folder = os.path.join(self.args.out, name)
        while os.path.exists(self.folder):
            self.folder += "b"
        os.makedirs(self.folder)
        give_to_user(self.args.out)
        give_to_user(self.folder)
        path = os.path.join(self.folder, "printer.log")
        self.log = open(path, "w", encoding="utf-8")
        give_to_user(path)

    def write_log(self, text):
        """Never raises. A full SD card must not keep a command from the printer."""
        if self.log:
            try:
                self.log.write("%.3f %s\n" % (self.clock.now(), text))
            except (OSError, ValueError):
                self.log = None

    def save_chart(self, results):
        path = os.path.join(self.folder, "result.svg")
        with open(path, "w", encoding="utf-8") as file:
            file.write(draw(results, self.current))
        give_to_user(path)
        self.say("\nChart and raw data: %s" % os.path.abspath(self.folder))


def report(results, current, say):
    say("")
    for result in results:
        now = current.get(result.axis)
        old = "" if not now else "   now set: %s" % ("off" if not now[0] else "%.2f Hz, damping %.3f" % now)
        if result.ok:
            say("%s: ringing at %.2f Hz, damping %.3f%s" % (result.axis, result.frequency, result.damping, old))
        else:
            say("%s: NO usable result.%s" % (result.axis, old))
            for reason in result.refusals:
                say("   - " + reason[0].upper() + reason[1:])
        for note in result.notes:
            say("   Note: " + note)


def replay(path, say):
    axis, samples, sweep = load_samples(path)
    result = analyze(axis, samples, sweep, 0.0)
    report([result], {}, say)
    if result.response:
        name = path.replace(".csv.gz", "") + "-replay.svg"
        with open(name, "w", encoding="utf-8") as file:
            file.write(draw([result], {}))
        say("Chart: " + name)
    return 0 if result.ok else 2


def parse(argv):
    parser = argparse.ArgumentParser(description="Measure the ringing of the print head and suggest M593 values.")
    parser.add_argument("--check-sensor", action="store_true", help="only test the sensor, nothing moves")
    parser.add_argument("--axes", choices=("X", "Y", "XY"), default="XY", help="what to measure (default: XY)")
    parser.add_argument("--strength", type=float, choices=(0.5, 1, 2, 3, 4), default=2,
                        help="how hard to shake (default: 2)")
    parser.add_argument("--to", type=float, default=120.0, metavar="HZ", help="end of the sweep, 60 to 200")
    parser.add_argument("--port", help="the printer's port, if it is not found by itself")
    parser.add_argument("--spi", default="/dev/spidev0.0", help="the sensor (default: /dev/spidev0.0)")
    parser.add_argument("--spi-speed", type=int, default=2000000, metavar="HZ")
    parser.add_argument("--key-file", default="/etc/printer-wifi/octoprint.key", help="OctoPrint API key")
    parser.add_argument("--out", default="results", help="folder for charts and raw data")
    parser.add_argument("--replay", metavar="FILE", help="calculate again from a saved .csv.gz file")
    args = parser.parse_args(argv)
    if not 60 <= args.to <= 200:
        parser.error("--to must be 60 to 200")
    return args


def main(argv=None, system=None):
    args, system = parse(argv), system or System()
    if args.replay:
        return replay(args.replay, system.say)
    measurement = Measurement(args, system)
    system.on_signal(measurement.interrupt)
    return measurement.run()


if __name__ == "__main__":
    sys.exit(main())
