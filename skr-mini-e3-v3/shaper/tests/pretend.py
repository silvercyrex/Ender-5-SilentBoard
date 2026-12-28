"""A pretend sensor for listener.py, so that other programs can be tested with the real listener on any PC.

Only used if the environment variable VIBRATION_CHECK_PRETEND holds a JSON object. All parts are optional:

  {"frequency": 45, "damping": 0.06, "speed": 20, "trouble": "", "X": {...}, "Y": {...}}

  frequency, damping   how the head swings
  speed                how much faster than real time it runs (up to about 30). "duration" stays the real one,
                       but "recorded" comes after duration / speed
  trouble              "nosensor", "noisy" (never quiet), "unplugged" (3 s after the start), "lost" (the Pi is
                       too slow), "still" (nothing moves), "loose" (the sensor rattles), "turned" (by 90 degrees)
  X, Y                 the same words for one axis only

The rest is real: listener.py, the driver, the times and the calculation. "ready" then also has "pretend": true.
"""

import random
import time
from array import array

from simulation import FakeClock, FakeSensor, Mode, leftovers, rattle, sweep_acceleration

SIDES = {"X": (0.6, 0.0, 0.8), "Y": (0.0, 1.0, 0.0)}


class PacedClock(FakeClock):
    """Pretend time that runs "speed" times as fast as the real one, or slower if the PC is busy."""

    def __init__(self, speed):
        super().__init__()
        self.speed = speed
        self.zero = time.monotonic() - self.time / speed

    def sleep(self, seconds):
        super().sleep(seconds)
        ahead = self.time / self.speed - (time.monotonic() - self.zero)
        if ahead > 0.01:
            time.sleep(ahead)
        elif ahead < -0.05:
            self.zero -= ahead          # we cannot keep up. Do not hurry later because of it


class PretendWorld:
    pretend = True

    def __init__(self, wish):
        self.wish = wish
        self.clock = PacedClock(wish.get("speed", 20))
        self.sensor = self.signal = None

    def prepare(self, args, sweep):
        wish = self.wish = {**self.wish, **self.wish.get(args.axis, {})}
        self.axis, self.trouble = args.axis, wish.get("trouble", "")
        self.signal = sweep_acceleration([Mode(wish.get("frequency", 45.0), wish.get("damping", 0.06))],
                                         sweep.accel, sweep.correction, sweep.start, sweep.end, sweep.octave,
                                         before=leftovers(random.Random(args.mode + args.axis)))
        if self.trouble == "still":
            self.signal = array("d", bytes(8 * len(self.signal)))
        if self.trouble == "loose":
            self.signal = rattle(self.signal, grip=0.3, gap=0.1)

    def open_bus(self, args):
        self.sensor = FakeSensor(self.clock, chip="none" if self.trouble == "nosensor" else "adxl345",
                                 noise=0.5 if self.trouble == "noisy" else 0.01)
        return self.sensor

    def began(self, when):
        start = self.clock.now() - max(0.0, time.monotonic() - when)
        side = SIDES["Y" if self.axis == "X" else "X"] if self.trouble == "turned" else SIDES[self.axis]
        self.sensor.play(self.signal, start - 0.004, side)
        if self.trouble == "unplugged":
            self.clock.at(start + 3.0, lambda: setattr(self.sensor, "unplugged", True))
        if self.trouble == "lost":
            self.sensor.stalls = [(start + 1.0 + i * 0.5, 0.3) for i in range(100)]
        return start
