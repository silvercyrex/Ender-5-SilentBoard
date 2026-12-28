"""Known springs in, frequency and damping out. And bad cases that must be refused.

"Left" is the part of the ringing that stays with the suggested values.

Limits used here: frequency within 0.5 %, damping within 10 % (15 % below 0.03).
"""

import random
import unittest
from array import array

from support import record

from analysis import analyze, check_pair
from simulation import Mode, leftovers, rattle, ringing_after_corner, sweep_acceleration
from sweep import Sweep

SWEEP = Sweep()
_signals = {}


def signal(*modes, **sweep):
    key = (modes, tuple(sweep.items()))
    if key not in _signals:
        _signals[key] = sweep_acceleration([Mode(*mode) for mode in modes], **sweep)
    return _signals[key]


def measure(shaking, sweep=SWEEP, **settings):
    samples, start = record(shaking, **settings)
    return analyze("X", samples, sweep, start)


class Good(unittest.TestCase):
    def check(self, result, frequency, damping):
        self.assertEqual(result.refusals, [])
        self.assertAlmostEqual(result.frequency, frequency, delta=0.005 * frequency)
        self.assertAlmostEqual(result.damping, damping, delta=damping * (0.15 if damping < 0.03 else 0.10))

    def test_known_springs(self):
        for frequency, damping in ((22, 0.08), (28, 0.05), (38.5, 0.03), (45, 0.06), (45, 0.12), (45, 0.2),
                                   (63, 0.05), (80, 0.08), (105, 0.05)):
            with self.subTest(frequency=frequency, damping=damping):
                self.check(measure(signal((frequency, damping))), frequency, damping)

    def test_light_damping_with_less_strength(self):
        sweep = Sweep(correction=1)
        self.check(measure(signal((40, 0.02), C=1), sweep), 40, 0.02)

    def test_slow_with_very_light_damping(self):
        """Such a spring swings on for seconds. It must come out as one spring, not as two that fight each other."""
        rng = random.Random(9)
        for frequency, damping in ((23, 0.02), (26, 0.017), (29, 0.02), (33, 0.017)):
            with self.subTest(frequency=frequency, damping=damping):
                result = measure(signal((frequency, damping), before=leftovers(rng)))
                self.assertEqual(result.refusals, [])
                self.assertEqual(len(result.springs), 1, result.springs)
                self.assertAlmostEqual(result.frequency, frequency, delta=0.005 * frequency)
                self.assertAlmostEqual(result.damping, damping, delta=0.06 * damping)

    def test_noise(self):
        self.check(measure(signal((45, 0.06)), noise=0.15), 45, 0.06)

    def test_tilted_sensor_and_gravity(self):
        for direction, gravity in (((0.5, -0.7, 0.51), (0.6, 0.3, 0.74)), ((0, 0, -1), (0, 1, 0)),
                                   ((0.58, 0.58, 0.57), (0.58, 0.58, 0.58))):
            with self.subTest(direction=direction):
                self.check(measure(signal((45, 0.06)), direction=direction, gravity=gravity), 45, 0.06)

    def test_chip_clock_off_by_4_percent(self):
        shaking = sweep_acceleration([Mode(45, 0.06)], rate=3072.0)
        self.check(measure(shaking, rate=3072.0), 45, 0.06)

    def test_start_known_only_roughly(self):
        for late in (-0.1, 0.25):
            with self.subTest(late=late):
                result = measure(signal((45, 0.06)), late=late)
                self.check(result, 45, 0.06)
                self.assertAlmostEqual(result.delay, -late, delta=0.003)

    def test_lost_samples(self):
        rng = random.Random(4)
        stalls = [(second + rng.random() * 0.5, rng.uniform(0.015, 0.04)) for second in range(1, 89)]
        result = measure(signal((45, 0.06)), stalls=stalls)
        self.check(result, 45, 0.06)
        self.assertTrue(any("samples were lost" in note for note in result.notes))

    def test_overtones_do_not_count(self):
        # At 40 Hz the second overtone shakes an 80 Hz spring hard. It must not show up at 40 Hz.
        result = measure(signal((80, 0.05)))
        self.check(result, 80, 0.05)
        self.assertTrue(all(abs(spring.share) < 0.03 for spring in result.springs[1:]))

    def test_weak_second_resonance_is_only_a_note(self):
        result = measure(signal((35, 0.05, 0.8), (80, 0.05, 0.25)))
        self.check(result, 35, 0.05)
        self.assertTrue(any("weaker second resonance at 80 Hz" in note for note in result.notes))

    def test_ringing_left_is_told_correctly(self):
        for modes in (((35, 0.05, 0.8), (80, 0.05, 0.25)), ((66, 0.05, 0.8), (34, 0.10, 0.2)),
                      ((45, 0.06, 0.7), (150, 0.03, 0.3)), ((45, 0.06),)):
            with self.subTest(modes=modes):
                result = measure(signal(*modes))
                self.check(result, *modes[0][:2])
                springs = [Mode(*mode) for mode in modes]
                left = (ringing_after_corner(springs, result.frequency, result.damping)
                        / ringing_after_corner(springs))
                self.assertAlmostEqual(result.left, left, delta=0.04)
                self.assertLess(left, 0.3)

    def test_head_rocks_across_the_axis(self):
        # Much stronger at its peak than the real resonance of the axis, but in another direction
        plain = signal((1500, 0.3), C=1)
        for damping, rocking, strength in ((0.08, 70, 0.4), (0.12, 60, 0.4), (0.08, 70, 0.5), (0.08, 32, 0.5)):
            with self.subTest(damping=damping, rocking=rocking, strength=strength):
                side = array("d", [strength * (a - b) for a, b in zip(signal((rocking, 0.03), C=1), plain)])
                result = measure(signal((45, damping), C=1), Sweep(correction=1), sideways=(side, (0, 0, 1)))
                self.check(result, 45, damping)
                self.assertGreater(abs(result.response.direction[0]), 0.98)
                self.assertTrue(any("At %d Hz the head rocks" % rocking in note for note in result.notes)
                                or strength / 0.06 < 0.5 / (2 * damping), result.notes)


class Refused(unittest.TestCase):
    def refused(self, words, result):
        self.assertFalse(result.ok)
        self.assertIn(words, " ".join(result.refusals))

    def test_two_resonances(self):
        self.refused("more than one resonance", measure(signal((35, 0.05, 0.6), (62, 0.05, 0.6))))
        self.refused("more than one resonance", measure(signal((40, 0.05, 0.5), (48, 0.05, 0.5))))

    def test_low_flat_peak_that_rings_more_than_the_high_one(self):
        for low, high in (((28, 0.10, 0.35), (75, 0.03, 0.65)), ((30, 0.12, 0.4), (80, 0.03, 0.6)),
                          ((25, 0.10, 0.3), (65, 0.03, 0.7)), ((22, 0.10, 0.3), (60, 0.03, 0.7))):
            with self.subTest(low=low, high=high):
                result = measure(signal(low, high))
                self.refused("more than one resonance: %d Hz, %d Hz" % (low[0], high[0]), result)
                self.assertAlmostEqual(result.fit.frequency, low[0], delta=0.01 * low[0])

    def test_spring_hidden_in_the_slope(self):
        # 18 Hz makes no peak of its own, but it is most of the ringing
        self.refused("18.1 Hz", measure(signal((18.1, 0.125, 0.3), (77.7, 0.107, 0.7))))

    def test_main_resonance_below_the_sweep(self):
        for modes in (((12, 0.06, 0.8), (45, 0.05, 0.2)), ((13.5, 0.08, 0.8), (74, 0.05, 0.2)),
                      ((12.5, 0.11, 0.8), (50, 0.03, 0.2)), ((14, 0.08, 0.75), (55, 0.05, 0.25)), ((13, 0.06),)):
            with self.subTest(modes=modes):
                self.refused("below 15 Hz", measure(signal(*modes)))

    def test_x_and_y_in_the_same_direction(self):
        for turn, good in (((0, 1, 0), True), ((0.2, 0.98, 0), True), ((0.71, 0.71, 0), False), ((-1, 0, 0), False)):
            pair = [measure(signal((45, 0.06)), direction=turned) for turned in ((1, 0, 0), turn)]
            check_pair(pair)
            self.assertEqual([result.ok for result in pair], [good, good])

    def test_loose_sensor(self):
        self.refused("rattles", measure(rattle(signal((45, 0.06)), grip=0.3, gap=0.1)))
        self.refused("rattles", measure(rattle(signal((45, 0.06)), grip=0.5, gap=0.05, soft=0.25)))

    def test_sensor_not_on_the_head(self):
        self.refused("moves only", measure(array("d", [0.1 * v for v in signal((45, 0.06))])))

    def test_nothing_moves(self):
        self.refused("moves only", measure(array("d", bytes(8 * 90 * 3200))))

    def test_only_noise(self):
        rng = random.Random(1)
        self.refused("moves only", measure(array("d", [rng.gauss(0, 0.5) for _ in range(90 * 3200)])))

    def test_too_strong(self):
        self.refused("stronger than the sensor can measure", measure(signal((60, 0.02))))

    def test_no_resonance(self):
        self.refused("no clear resonance", measure(signal((160, 0.05))))
        self.refused("no clear resonance", measure(signal((45, 0.5))))

    def test_outside_the_limits(self):
        self.refused("set up for 20 Hz", measure(signal((17.5, 0.06))))
        self.refused("upper end", measure(signal((114, 0.05))))

    def test_gap_at_the_resonance(self):
        sweep = SWEEP
        moment = next(t for t, f in zip(sweep.time, sweep.freq) if f > 45)
        self.refused("missing right at the resonance", measure(signal((45, 0.06)), stalls=[(moment - 0.5, 1.0)]))

    def test_other_sweep_than_expected(self):
        shaking = sweep_acceleration([Mode(45, 0.06)], O=31)
        self.assertFalse(measure(shaking).ok)

    def test_start_unknown(self):
        self.refused("rhythm", measure(signal((45, 0.06)), late=0.9))


if __name__ == "__main__":
    unittest.main()
