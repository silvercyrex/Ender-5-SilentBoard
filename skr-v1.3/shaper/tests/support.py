"""Shared by the tests."""

import os
import random
import sys
from array import array

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from adxl345 import Adxl345, Recording  # noqa: E402
from simulation import FakeClock, FakeSensor  # noqa: E402


def record(signal, late=0.004, stalls=(), poll=0.003, tail=0.5, sideways=None, **sensor):
    """Let the real driver read a pretend sensor. Return (samples, assumed start of the sweep)."""
    clock = FakeClock()
    fake = FakeSensor(clock, **sensor)
    driver, recording = Adxl345(fake, clock), Recording(clock)
    driver.start()
    begin = clock.now() + 0.3
    fake.play(signal, begin)
    fake.sideways = sideways
    fake.stalls = [(begin + at, length) for at, length in stalls]
    rng = random.Random(2)
    end = begin + len(signal) / fake.rate + tail
    while clock.now() < end:
        driver.read_new(recording)
        clock.sleep(poll * rng.uniform(0.8, 1.6))
    return recording.samples(), begin + late


def quiet(seconds):
    return array("d", bytes(8 * int(seconds * 3200)))
