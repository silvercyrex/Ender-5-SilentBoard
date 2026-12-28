"""How reliable is the quick check? Many random printers, each with a full calibration and several later checks.

  python3 quick_statistics.py --printers 60 --first 1 --processes 6 --save numbers.jsonl

This is no unit test, it takes some minutes. The limits in quick.py come from it. Every printer has one spring, or
a second one that the full calibration accepts, any sensor direction, and fans. Between calibration and check the
frequency moves by up to 20 % and the damping changes too (belts, warm printer). Then come the bad cases.
"""

import argparse
import json
import math
import multiprocessing
import random
import sys
from array import array

from support import FakeClock, FakeSensor

import quick
from adxl345 import Adxl345, Recording
from analysis import analyze, ringing_left
from simulation import Mode, head_acceleration, leftovers, marlin_blocks, rattle
from sweep import Sweep


def direction(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        size = math.sqrt(sum(a * a for a in v))
        if 0.2 < size < 1:
            return [a / size for a in v]


def turned(v, axis, degrees):
    """v turned around the axis."""
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    dot = sum(a * b for a, b in zip(v, axis))
    cross = (axis[1] * v[2] - axis[2] * v[1], axis[2] * v[0] - axis[0] * v[2], axis[0] * v[1] - axis[1] * v[0])
    return [c * a + s * b + (1 - c) * dot * k for a, b, k in zip(v, cross, axis)]


def shake(rng, sweep, modes, fans, along, gravity, rate, late, noise, change=None, sideways=None, stalls=()):
    """One sweep. Return (samples at rest, samples, assumed start)."""
    springs = [Mode(*mode) for mode in modes]
    for spring in springs:                  # still swinging from the move to the middle
        spring.u = rng.uniform(-1, 1) * 500 / spring.natural ** 2
        spring.v = rng.uniform(-1, 1) * 500 / spring.natural
    blocks = list(marlin_blocks(sweep.accel, sweep.correction, sweep.start, sweep.end, sweep.octave,
                                before=leftovers(rng)))
    signal = head_acceleration(blocks, springs, rate, tail=0.5)
    if change:
        signal = change(signal)
    clock = FakeClock()
    sensor = FakeSensor(clock, noise=noise, direction=along, gravity=gravity, rate=rate, seed=rng.random())
    sensor.fans = fans
    if sideways:
        side = Mode(*sideways[0])
        plain = head_acceleration(blocks, [Mode(1500, 0.3)], rate, tail=0.5)
        sensor.sideways = (array("d", [a - b for a, b in zip(
            head_acceleration(blocks, [side], rate, tail=0.5), plain)]), sideways[1])
    driver, recording = Adxl345(sensor, clock), Recording(clock)
    driver.start()

    def read(seconds):
        end = clock.now() + seconds
        while clock.now() < end:
            driver.read_new(recording)
            clock.sleep(0.003 * rng.uniform(0.8, 1.6))
        return recording.samples()
    calm = read(0.6)
    recording.clear()
    begin = clock.now() + 0.3
    sensor.play(signal, begin)
    sensor.stalls = [(begin + at, length) for at, length in stalls]
    return calm, read(0.3 + sweep.duration + 0.5), begin + late


class Printer:
    """A random printer after its full calibration (base is None if the calibration was refused)."""

    def __init__(self, seed):
        rng = self.rng = random.Random(seed)
        self.seed = seed
        self.frequency = math.exp(rng.uniform(math.log(25), math.log(80)))
        self.damping = math.exp(rng.uniform(math.log(0.02), math.log(0.15)))
        share = 1.0
        self.modes = []
        if rng.random() < 0.5:
            share = rng.uniform(0.7, 0.95)
            factor = rng.choice([rng.uniform(0.4, 0.75), rng.uniform(1.4, 2.5)])
            self.modes = [(self.frequency * factor, rng.uniform(0.03, 0.12), 1 - share)]
        self.modes.insert(0, (self.frequency, self.damping, share))
        self.along, down = direction(rng), direction(rng)
        self.gravity = [1.0 * a + rng.uniform(-0.04, 0.04) for a in down]
        self.down = down
        self.rate = 3200 * rng.uniform(0.97, 1.03)
        self.sideways = None
        if rng.random() < 0.4:
            self.sideways = ((self.frequency * rng.uniform(0.6, 1.6), rng.uniform(0.03, 0.1)),
                             [rng.uniform(0.05, 0.4) * v for v in direction(rng)])
        self.correction = 2
        self.base = None
        for self.correction in (2, 1):          # as the README says: weaker if it is too strong
            sweep = Sweep(60, self.correction)
            calm, samples, start = shake(rng, sweep, self.modes, [], self.along, self.gravity, self.rate,
                                         rng.uniform(0, 0.02), 0.008, sideways=self.sideways)
            result = analyze("X", samples, sweep, start)
            if not any("stronger" in text for text in result.refusals):
                break
        if result.ok:
            self.base = json.loads(json.dumps(quick.reference(result, samples, start, quick.rest(calm)[0])))
        self.refused = result.refusals

    def fans(self):
        """The hot end's fan and the part fan. A bad one shakes the head with 0.15 g."""
        rng = self.rng
        return [(turns, [rng.uniform(0.01, 0.15) * v for v in direction(rng)])
                for turns in (rng.uniform(70, 150), rng.uniform(60, 130))]

    def check(self, kind):
        """One quick check. Return a dictionary with the truth and with everything measured."""
        rng = self.rng
        shift, softer = 1 + rng.uniform(-0.2, 0.2), rng.uniform(0.7, 1.5)
        if kind == "small":
            shift = 1 + rng.uniform(-0.05, 0.05)
        along, gravity, change, stalls, factor = self.along, self.gravity, None, [], 1.0
        modes = list(self.modes)
        seen = {}
        if kind == "turned":
            degrees, axis = rng.choice((-1, 1)) * rng.uniform(20, 180), direction(rng)
            along, gravity = turned(along, axis, degrees), turned(gravity, axis, degrees)
            seen["degrees"] = degrees
        elif kind == "turned flat":             # around the vertical: gravity shows nothing
            degrees = rng.choice((-1, 1)) * rng.uniform(20, 180)
            along = turned(along, self.down, degrees)
            seen["degrees"] = degrees
        elif kind == "second":
            other, size = rng.choice((rng.uniform(0.75, 0.93), rng.uniform(1.07, 1.35))), rng.uniform(0.15, 0.5)
            f, d, s = modes[0]
            modes[0] = (f, d, s * (1 - size))
            modes.append((f * other, math.exp(rng.uniform(math.log(0.03), math.log(0.12))), s * size))
            seen.update(other=other, size=size)
        elif kind == "rattle":
            grip, gap, soft = rng.uniform(0.2, 0.8), math.exp(rng.uniform(-4, -1.5)), rng.uniform(0.2, 1)
            change = lambda signal: rattle(signal, grip, gap, soft, seed=1)
            seen.update(grip=grip, gap=gap, soft=soft)
        elif kind == "outside":
            shift = rng.choice((rng.uniform(0.45, 0.78), rng.uniform(1.22, 1.9)))
        elif kind == "nothing":
            factor = rng.choice((0.0, rng.uniform(0, 0.3)))
            change = lambda signal: array("d", [factor * v for v in signal])
        elif kind == "lost":
            stalls = sorted((rng.uniform(0, 17), rng.uniform(0.05, 1.5)) for _ in range(rng.randint(1, 8)))
        modes[0] = (modes[0][0] * shift, min(0.2, max(0.015, modes[0][1] * softer)), modes[0][2])
        if kind in ("", "small") and len(modes) > 1:     # the other spring moves too, not always the same way
            f, d, s = modes[1]
            modes[1] = f * (1 + rng.choice((1, 0.5, 0)) * (shift - 1)), d * rng.uniform(0.7, 1.5), s
        sweep = quick.quick_sweep(self.base, 80.0)
        calm, samples, start = shake(rng, sweep, modes, self.fans(), along, gravity, self.rate,
                                     rng.uniform(-0.1, 0.1), rng.uniform(0.005, 0.02), change, self.sideways, stalls)
        gravity, noise = quick.rest(calm)
        got = quick.check(self.base, samples, sweep, start, gravity, noise)
        seen.update(seed=self.seed, kind=kind, f0=self.base["frequency"], true=modes[0][0], damping=modes[0][1],
                    verdict=got.verdict, f=got.frequency, d=got.damping, note=got.note, seen=got.seen,
                    base_error=self.base["error"], modes=len(self.modes))
        if got.verdict != "unclear" and kind not in ("nothing", "rattle"):
            # What counts in the end: the part of the ringing that stays in the print
            springs = [Mode(*mode) for mode in modes]
            for spring, mode in zip(springs, modes):
                spring.frequency, spring.damping = mode[:2]
                spring.natural /= 2 * math.pi
            seen["left_old"] = ringing_left(springs, self.base["frequency"], self.base["damping"])
            seen["left"] = ringing_left(springs, got.frequency, got.damping) if got.verdict == "changed" else (
                seen["left_old"])
            seen["left_best"] = ringing_left(springs, *modes[0][:2])
        return seen


KINDS = ["", "", "", "", "small", "small", "turned", "turned flat", "second", "second", "rattle", "outside",
         "nothing", "lost"]


def work(job):
    seed, quick.LOWER, quick.UPPER, quick.OCTAVE = job
    printer = Printer(seed)
    if not printer.base:
        return seed, printer.refused, []
    return seed, None, [printer.check(kind) for kind in KINDS]


def report(cases, refused):
    print("%d printers calibrated, %d refused by the full calibration" % (
        len({case["seed"] for case in cases}), refused))
    names = {"": "shift up to 20 %", "small": "shift up to 5 %"}
    print("%-18s %5s %6s %8s %8s   wrong value" % ("case", "count", "same", "changed", "unclear"))
    for kind in dict.fromkeys(KINDS):
        group = [case for case in cases if case["kind"] == kind]
        count = lambda verdict: sum(case["verdict"] == verdict for case in group)
        # Wrong: the frequency that will be used is more than 5 % away from the real one
        used = [abs((case["f0"] if case["verdict"] == "same" else case["f"]) / case["true"] - 1)
                for case in group if case["verdict"] != "unclear"]
        print("%-18s %5d %6d %8d %8d   %d over 5 %%, worst %.1f %%" % (
            names.get(kind, kind), len(group), count("same"), count("changed"), count("unclear"),
            sum(u > 0.05 for u in used), 100 * max(used, default=0)))
    good = [case for case in cases if case["kind"] in names]
    clear = [case for case in good if case["verdict"] != "unclear"]
    errors = sorted(abs(case["f"] / case["true"] - 1) for case in clear)
    dampings = sorted(abs(case["d"] / case["damping"] - 1) for case in clear)
    pick = lambda values, part: 100 * values[min(len(values) - 1, int(part * len(values)))]
    if clear:
        print("Good cases with an answer: error of the frequency %.2f %% (middle), %.2f %% (95 of 100), %.2f %% (worst)"
              % (pick(errors, 0.5), pick(errors, 0.95), 100 * errors[-1]))
        print("                           error of the damping   %.1f %% (middle), %.1f %% (95 of 100), %.1f %% (worst)"
              % (pick(dampings, 0.5), pick(dampings, 0.95), 100 * dampings[-1]))
    judged = [case for case in cases if "left" in case]
    if judged:
        worse = [case for case in judged if case["verdict"] == "changed" and case["left"] > case["left_old"] + 0.03]
        print("Ringing that stays: worst %.0f %% more than possible. New values worse than the old ones: %d"
              % (100 * max(case["left"] - case["left_best"] for case in judged), len(worse)))
    warned = [case for case in good if case["base_error"] > quick.WORST]
    print("Good cases, unclear: %d of %d on printers with a warning at the calibration, %d of %d on the others" % (
        sum(c["verdict"] == "unclear" for c in warned), len(warned),
        sum(c["verdict"] == "unclear" for c in good if c not in warned), len(good) - len(warned)))
    moved = lambda case: abs(case["true"] / case["f0"] - 1)
    inside = [case for case in good if moved(case) < 0.025]
    believed = [case for case in good if 0.035 < moved(case) < 0.145]
    print('Moved less than 2.5 %%: %d, of these "changed" %d, "unclear" %d' % (
        len(inside), sum(c["verdict"] == "changed" for c in inside), sum(c["verdict"] == "unclear" for c in inside)))
    print('Moved 3.5 to 14.5 %%: %d, of these "same" %d, "unclear" %d' % (
        len(believed), sum(c["verdict"] == "same" for c in believed), sum(c["verdict"] == "unclear" for c in believed)))


def main():
    parser = argparse.ArgumentParser(description="How reliable is the quick check?")
    parser.add_argument("--printers", type=int, default=24)
    parser.add_argument("--first", type=int, default=1, help="first random number")
    parser.add_argument("--processes", type=int, default=6)
    parser.add_argument("--save", metavar="FILE", help="write all numbers, one JSON object per line")
    parser.add_argument("--sweep", type=float, nargs=3, metavar=("LOWER", "UPPER", "OCTAVE"),
                        default=(quick.LOWER, quick.UPPER, quick.OCTAVE), help="try another sweep")
    args = parser.parse_args()
    cases, refused = [], 0
    jobs = [(seed, *args.sweep) for seed in range(args.first, args.first + args.printers)]
    with multiprocessing.Pool(args.processes) as pool:
        for _, reasons, found in pool.imap_unordered(work, jobs):
            refused += bool(reasons)
            cases += found
    if args.save:
        with open(args.save, "w", encoding="utf-8") as file:
            file.writelines(json.dumps(case) + "\n" for case in cases)
    report(cases, refused)


if __name__ == "__main__":
    main()
