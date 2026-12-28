"""The quick check: right values, "same" and "changed", and all the cases in which it must say "unclear".

quick_statistics.py does the same with many random printers.
"""

import copy
import json
import random
import unittest
from array import array

from support import record

import quick
from analysis import analyze
from quick_statistics import shake, turned
from simulation import rattle, sweep_acceleration, Mode
from sweep import Sweep

SIDE, DOWN = (0.6, 0.0, 0.8), (0.05, -0.1, 1.0)
FANS = [(97.0, (0.05, 0.02, 0.08)), (61.0, (0.03, 0.08, 0.02))]


def base_for(frequency=45.0, damping=0.06, *others):
    """What a perfect full calibration would store."""
    natural = frequency / (1 - damping ** 2) ** 0.5
    share = 1.0 - sum(other[2] for other in others)
    return {"frequency": frequency, "damping": damping, "springs": [[natural, damping, share], *map(list, others)],
            "stiff": 0.0, "error": 0.0, "direction": SIDE, "pattern": SIDE, "gravity": DOWN, "accel": 60.0,
            "correction": 2, "steps_per_mm": 80.0}


def times(part):
    return lambda signal: array("d", [part * v for v in signal])


def calibrated(modes, correction=2, seed=3, side=SIDE):
    """The whole way: full sweep, analysis, stored as JSON. Return (result, base)."""
    sweep = Sweep(correction=correction)
    calm, samples, start = shake(random.Random(seed), sweep, modes, (), side, DOWN, 3150.0, 0.004, 0.01)
    result = analyze("X", samples, sweep, start)
    base = json.loads(json.dumps(quick.reference(result, samples, start, quick.rest(calm)[0])))
    quick.valid(base)
    return result, base


def check(base, modes, late=0.01, fans=(), side=SIDE, down=DOWN, noise=0.01, seed=1, **more):
    sweep = quick.quick_sweep(base, 80.0)
    calm, samples, start = shake(random.Random(seed), sweep, modes, fans, side, down, 3200.0, late, noise, **more)
    return quick.check(base, samples, sweep, start, *quick.rest(calm))


class Curve(unittest.TestCase):
    """What the touch screen draws after a full calibration."""

    def heights(self, *modes):
        curve = calibrated(modes)[1]["curve"]
        self.assertRegex(curve, "^[0-9A-F]{80}$")
        return list(bytes.fromhex(curve))

    def test_the_peak_is_at_its_frequency(self):
        for frequency, damping in ((25, 0.06), (38, 0.08), (45, 0.03), (52, 0.06), (90, 0.05)):
            heights = self.heights((frequency, damping))
            top = heights.index(255)
            self.assertAlmostEqual(15 + top * 105 / 39, frequency, delta=1.5)
            self.assertIn(heights.count(255), (1, 2))       # two if the peak is between two of the 40
            self.assertTrue(all(a <= b + 3 for a, b in zip(heights[:top], heights[1:top + 1])))
            self.assertTrue(all(a >= b - 3 for a, b in zip(heights[top:], heights[top + 1:])))
            self.assertAlmostEqual(heights[0] / 255, 2 * damping / (1 - (15 / frequency) ** 2), delta=0.05)

    def test_missing_samples_and_nothing(self):
        response = lambda size, coverage: type("R", (), {"freq": [15 + n / 10 for n in range(1051)],  # noqa: E731
                                                         "size": [size] * 1051, "coverage": coverage})
        gap = [0.0 if 400 < n < 600 else 1.0 for n in range(1051)]
        self.assertEqual(quick.heights(response(2.5, gap)), "FF" * 40)
        self.assertEqual(quick.heights(response(0.0, gap)), "")
        self.assertEqual(quick.heights(response(1.0, [0.0] * 1051)), "")


class Clear(unittest.TestCase):
    def verdict(self, result, verdict, frequency, damping):
        self.assertEqual((result.verdict, result.note), (verdict, ""))
        self.assertAlmostEqual(result.frequency, frequency, delta=0.005 * frequency)
        self.assertAlmostEqual(result.damping, damping, delta=0.08 * damping)

    def test_same(self):
        for frequency, damping in ((25, 0.03), (32, 0.15), (45, 0.06), (80, 0.08)):
            for change in (0.975, 1.0, 1.025):
                with self.subTest(frequency=frequency, damping=damping, change=change):
                    self.verdict(check(base_for(frequency, damping), [(frequency * change, damping)]),
                                 "same", frequency * change, damping)

    def test_changed(self):
        for frequency, damping in ((25, 0.05), (45, 0.12), (75, 0.06)):
            for change, softer in ((0.86, 1.5), (0.96, 0.7), (1.04, 1.5), (1.14, 0.7)):
                with self.subTest(frequency=frequency, damping=damping, change=change):
                    self.verdict(check(base_for(frequency, damping), [(frequency * change, damping * softer)]),
                                 "changed", frequency * change, damping * softer)

    def test_start_time_wrong(self):
        for late in (-0.28, -0.12, 0.03, 0.2, 0.28):
            with self.subTest(late=late):
                result = check(base_for(), [(48, 0.06)], late=late)
                self.verdict(result, "changed", 48, 0.06)
                self.assertAlmostEqual(result.seen["late"], -late, delta=0.003)

    def test_fans_and_noise(self):
        self.verdict(check(base_for(), [(47, 0.08)], fans=FANS, noise=0.05), "changed", 47, 0.08)

    def test_short_gaps(self):
        self.verdict(check(base_for(), [(47, 0.06)], stalls=[(i + 0.3, 0.03) for i in range(16)]), "changed", 47, 0.06)

    def test_one_longer_gap_near_the_resonance(self):
        for at in (6.5, 7.5, 8.5, 9.5):
            with self.subTest(at=at):
                self.verdict(check(base_for(), [(47, 0.06)], stalls=[(at, 0.1), (at + 3, 0.1)]), "changed", 47, 0.06)

    def test_known_second_spring(self):
        base = base_for(40, 0.06, [80.0, 0.05, 0.2])
        self.verdict(check(base, [(42, 0.06, 0.8), (80, 0.05, 0.2)]), "changed", 42, 0.06)

    def test_after_a_real_calibration(self):
        modes = [(38, 0.05, 0.85), (70, 0.06, 0.15)]
        result, base = calibrated(modes, side=[-v for v in SIDE])
        self.assertEqual(result.refusals, [])
        self.assertLess(base["error"], 0.03)
        # The sensor may be mounted either way round. The stored direction is the real one, with its sign
        self.assertLess(quick.angle(base["direction"], [-v for v in SIDE]), 2)
        for frequency, verdict in ((38, "same"), (41, "changed")):
            self.verdict(check(base, [(frequency, 0.05, 0.85), modes[1]], side=[-v for v in SIDE]),
                         verdict, frequency, 0.05)


    def test_slow_with_very_light_damping(self):
        for number, (frequency, damping) in enumerate(((24, 0.017), (28, 0.02), (33, 0.017))):
            modes = [(frequency, damping)]
            _, base = calibrated(modes, seed=number)
            self.assertTrue(quick.simple(base), base["error"])
            with self.subTest(frequency=frequency, damping=damping):
                self.verdict(check(base, modes, seed=number), "same", frequency, damping)

    def test_little_strength_after_other_tests(self):
        """The motor makes only a few steps for each swing, and Marlin begins with a leftover part of a step."""
        for number, (frequency, damping) in enumerate(((50, 0.03), (60, 0.02), (70, 0.03), (80, 0.04))):
            _, base = calibrated([(frequency, damping)], correction=1, seed=number)
            for seed in range(3):
                with self.subTest(frequency=frequency, seed=seed):
                    result = check(base, [(frequency * 1.05, damping)], seed=seed)
                    self.assertEqual((result.verdict, result.note), ("changed", ""), result.seen)
                    self.assertAlmostEqual(result.frequency, 1.05 * frequency, delta=0.01 * frequency)


class Unclear(unittest.TestCase):
    def unclear(self, words, result):
        self.assertEqual(result.verdict, "unclear", result.seen)
        self.assertIn(words, result.note)
        self.assertNotIn("?.", result.note)

    def test_moved_too_far(self):
        for frequency in (30, 37, 53, 58, 75):
            with self.subTest(frequency=frequency):
                self.assertEqual(check(base_for(), [(frequency, 0.06)]).verdict, "unclear")
        self.unclear("from 45 to 53 Hz", check(base_for(), [(53, 0.06)]))

    def test_sensor_turned(self):
        for axis, degrees in (((1, 0, 0), 15), ((0, 1, 0), 90), ((1, 0, 0), 180)):
            with self.subTest(axis=axis, degrees=degrees):
                self.unclear("sits differently", check(base_for(), [(45, 0.06)], side=turned(SIDE, axis, degrees),
                                                       down=turned(DOWN, axis, degrees)))

    def test_sensor_turned_around_the_vertical(self):
        # Gravity does not show it
        for degrees in (25, 90, 180):
            with self.subTest(degrees=degrees):
                self.unclear("from another side",
                             check(base_for(), [(45, 0.06)], side=turned(SIDE, (0, 0, 1), degrees)))

    def test_second_resonance(self):
        for modes in ([(42, 0.05, 0.6), (50, 0.05, 0.4)], [(45, 0.06, 0.7), (56, 0.05, 0.3)],
                      [(45, 0.06, 0.5), (45 * 1.1, 0.03, 0.5)]):
            with self.subTest(modes=modes):
                self.assertEqual(check(base_for(), modes).verdict, "unclear")

    def test_rattle(self):
        for grip, gap, soft in ((0.3, 0.1, 1.0), (0.5, 0.05, 0.25), (0.8, 0.02, 0.5)):
            with self.subTest(grip=grip):
                self.assertEqual(check(base_for(), [(45, 0.06)], change=lambda signal: rattle(signal, grip, gap, soft)
                                       ).verdict, "unclear")

    def test_nothing_or_little_shakes(self):
        for part in (0.0, 0.1, 0.4):
            with self.subTest(part=part):
                self.unclear("hardly shakes", check(base_for(), [(45, 0.06)], fans=FANS, change=times(part)))

    def test_shakes_too_much(self):
        self.unclear("1.5 times", check(base_for(), [(45, 0.06)], change=times(1.5)))
        self.unclear("stronger than the sensor", check(base_for(), [(48, 0.015)]))

    def test_samples_missing(self):
        self.unclear("missing", check(base_for(), [(45, 0.06)], stalls=[(7.8, 0.7)]))      # at the resonance
        self.unclear("lost", check(base_for(), [(45, 0.06)], stalls=[(i * 0.5, 0.2) for i in range(30)]))
        self.unclear("missing", check(base_for(), [(45, 0.06)], late=30.0))                # none at all

    def test_start_time_very_wrong(self):
        """Then the start time is the reason, not a loose part. A new calibration would not help."""
        for late in (-0.5, 0.35, 0.6):
            with self.subTest(late=late):
                result = check(base_for(), [(45, 0.06)], late=late)
                self.unclear("start time is wrong by %.2f s" % abs(late), result)
                self.assertFalse(result.again)
                self.assertNotIn(quick.AGAIN, result.note)

    def test_when_a_calibration_would_help(self):
        turned_away = turned(SIDE, (0, 0, 1), 90)
        result = check(base_for(), [(45, 0.06)], side=turned_away)
        self.assertTrue(result.again)
        self.assertTrue(result.note.endswith(quick.AGAIN), result.note)
        # The calibration itself did not fit well. The next one will not fit better
        result = check(dict(base_for(), error=0.09), [(45, 0.06)], side=turned_away)
        self.assertEqual((result.verdict, result.again), ("unclear", False))
        self.assertNotIn(quick.AGAIN, result.note)
        self.assertFalse(check(base_for(), [(45, 0.06)], stalls=[(i * 0.5, 0.2) for i in range(30)]).again)

    def test_other_sweep_than_expected(self):
        base = base_for()
        sweep = quick.quick_sweep(base, 80.0)
        for wrong in ({"O": 21}, {"F": sweep.start + 1}, {"C": 1}):
            with self.subTest(wrong=wrong):
                numbers = {"F": sweep.start, "T": sweep.end, "O": 20, **wrong}
                samples, start = record(sweep_acceleration([Mode(45, 0.06)], **numbers), direction=SIDE)
                result = quick.check(base, samples, sweep, start, DOWN, [[0.0] * 3] * 3)
                self.assertEqual(result.verdict, "unclear", result.seen)


class Small(unittest.TestCase):
    def test_sweep_fits_marlin(self):
        for frequency in (20.0, 33.33, 45.07, 80.0, 110.0):
            sweep = quick.quick_sweep(base_for(frequency), 80.0)
            self.assertGreaterEqual(sweep.start, 5)
            self.assertLessEqual(sweep.end, 200)
            self.assertGreaterEqual(sweep.octave, 20)
            self.assertLess(sweep.duration, 25)
            self.assertRegex(sweep.command("X"), r"\AM495 X A60 C2 F\d+(\.\d)? T\d+(\.\d)? O20 S\Z")

    def test_damaged_baseline(self):
        good = base_for()
        quick.valid(good)
        for name, value in (("frequency", 500), ("frequency", "45"), ("frequency", float("nan")), ("damping", 0),
                            ("accel", 900), ("correction", 8), ("springs", []), ("springs", [[45, 0.06]]),
                            ("direction", [0, 0, 0]), ("pattern", [1, 0]), ("gravity", None)):
            with self.subTest(name=name, value=value):
                bad = copy.deepcopy(good)
                bad[name] = value
                with self.assertRaises((ValueError, TypeError)):
                    quick.valid(bad)


if __name__ == "__main__":
    unittest.main()
