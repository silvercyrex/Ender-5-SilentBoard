"""The sweep that Marlin's M495 makes, computed the same way as the firmware.

Source: Marlin 2.1.3, src/feature/resonance/resonance_generator.cpp and
Stepper::resonance_block_phase_isr() in src/module/stepper.cpp.

Marlin counts in whole numbers, so the real sweep differs from the simple
formula f = F * 2^(t / O), and the phase drifts away by many turns. This file
therefore repeats Marlin's own steps:

  - every "block" is one point of the curve and lasts about 1 ms
  - the frequency grows by a rounded amount in every block
  - a block with n motor steps lasts n * (25000000 // rate) timer ticks
"""

import math
import struct
from array import array
from bisect import bisect_right

TIMER_RATE = 25000000       # STEPPER_TIMER_RATE of the LPC1768 HAL, ticks per second. It belongs to the board: 2000000 on the SKR Mini E3 V3.0
G = 9806.65                 # mm/s^2


def f32(value):
    """Round to the 32 bit float that the firmware uses."""
    return struct.unpack("<f", struct.pack("<f", value))[0]


TS = f32(0.001)                                 # RESONANCE_TS
PI = f32(math.pi)                               # -fsingle-precision-constant
FP_ONE = 1 << 16
FP_Q = 28


def f2fp(value):
    return int(f32(f32(value * 65536.0) + 0.5))


def f2fpq(value):
    return int(f32(f32(value * 268435456.0) + 0.5))


TAU_FP = f2fp(f32(2.0 * PI))
PI_FP = f2fp(PI)
INV_PI2_FP = f2fp(f32(0.101321184))             # 1 / pi^2
PHASE_INC = f2fpq(f32(f32(2.0 * PI) * TS))


def block_ticks(steps):
    """Length of one block in timer ticks, including Marlin's rounding."""
    count = max(steps, 1)
    rate = int(f32(count / TS))
    return count * (TIMER_RATE // rate)


class Sweep:
    """One sweep. Time 0 is the moment Marlin makes the first block.

    self.time[k]    end of block k, in seconds
    self.cycle[k]   phase at that moment, in turns, counted without wrapping
    self.freq[k]    frequency in block k, in Hz
    self.place[k]   where the motor should be after block k, in steps
    """

    def __init__(self, accel=60.0, correction=2, start=15.0, end=120.0, octave=30.0,
                 steps_per_mm=80.0):
        self.accel, self.correction = accel, correction
        self.start, self.end, self.octave = start, end, octave
        self.steps_per_mm = steps_per_mm

        self.growth_fp = f2fpq(f32(2.0 ** f32(TS / f32(octave))) - 1.0)
        amplitude = f2fp(f32(f32(f32(correction * f32(accel)) * 0.25) / f32(PI * PI)))
        freq, last = f2fp(f32(start)), f2fp(f32(end))
        half = 1 << (FP_Q - 1)

        self.time, self.cycle, self.freq, self.place = array("d"), array("d"), array("d"), array("d")
        lengths = [block_ticks(n) for n in range(64)]
        ticks, phase, turns = 0, 0, 0
        position, remainder = 0.0, 0.0
        while True:
            freq += (freq * self.growth_fp + half) >> FP_Q
            if freq > last:
                break
            phase += (freq * PHASE_INC) >> FP_Q
            if phase >= TAU_FP:
                phase -= TAU_FP
                turns += 1
            r = phase - TAU_FP if phase > PI_FP else phase
            window = FP_ONE - ((INV_PI2_FP * ((r * r) >> 16)) >> 16)
            size = amplitude * FP_ONE // freq
            new = ((((size * r) >> 16) * window) >> 16) / 65536.0
            remainder += (new - position) * steps_per_mm
            position = new
            steps = math.floor(remainder)
            remainder -= steps
            ticks += lengths[abs(steps)] if -64 < steps < 64 else block_ticks(abs(steps))
            self.time.append(ticks / TIMER_RATE)
            self.cycle.append(turns + phase / TAU_FP)
            self.freq.append(freq / 65536.0)
            self.place.append(position * steps_per_mm)
        self.duration = self.time[-1]

    def command(self, axis):
        return "M495 %s A%g C%d F%g T%g O%g S" % (
            axis, self.accel, self.correction, self.start, self.end, self.octave)

    def steps(self, rest=0.0):
        """The whole steps in each block, with sign.

        rest: part of a step (0 to 1) that was left over from the test before. Marlin forgets it only when it is
        switched off, so only the first test after that starts with 0.
        """
        last = 0
        for place in self.place:
            now = math.floor(place + rest)
            yield now - last
            last = now

    def frequency_at(self, seconds):
        """The driven frequency at a time after the start."""
        k = bisect_right(self.time, seconds)
        return self.freq[min(k, len(self.freq) - 1)]

    def drive(self, freq):
        """Acceleration of the motor at the driven frequency itself, in g.

        Marlin moves along r * (1 - r^2 / pi^2). That is a sine with overtones:
        in the acceleration, overtone n has 1/n of the strength of the base tone.
        The base tone has 12 / pi^2 of the nominal size. Straight lines between
        points 1 ms apart weaken it a little.
        """
        x = math.pi * freq * TS
        line = (math.sin(x) / x) ** 2
        return self.correction * self.accel * freq * 12.0 / math.pi ** 2 * line / G

    @property
    def stroke(self):
        """Largest distance from the center in mm, at the start of the sweep."""
        return (self.correction * self.accel * 0.25 / math.pi ** 2 / self.start
                * 2.0 * math.pi / 3.0 / math.sqrt(3.0))
