"""The sweep: compared with the compiled firmware and with a second copy of the C++ code."""

import unittest

import support  # noqa: F401  (finds the program's folder)
from simulation import marlin_blocks
from sweep import Sweep, block_ticks, TAU_FP

# From a build of this firmware (STM32G0B1RE_btt, GCC 12.3). Its machine code for
# exp2f() and generate_resonance_block() ran in a small ARM interpreter on the PC.
FIRMWARE_GROWTH = {20: 9312, 25: 7456, 30: 6208, 35: 5312, 40: 4640, 45: 4128, 50: 3712, 55: 3392, 60: 3104}
# M495 A60 C2 F15 T120 O30: block, frequency * 65536, phase * 65536, timer ticks since the start
FIRMWARE_POINTS = (
    (4321, 1086408, 72320, 8649432), (13321, 1337735, 5290, 26660760),
    (22321, 1647214, 91055, 44672080), (31321, 2028311, 279479, 62683418),
    (40321, 2497576, 131456, 80694814), (49321, 3075466, 249374, 98706188),
    (58321, 3787012, 47498, 116717600), (67321, 4663288, 107923, 134729064),
    (76321, 5742272, 75293, 152740462), (85321, 7070898, 342106, 170752268))


class SweepTest(unittest.TestCase):
    def test_same_as_compiled_firmware(self):
        for octave, growth in FIRMWARE_GROWTH.items():
            self.assertEqual(Sweep(start=15, end=16, octave=octave).growth_fp, growth)
        sweep = Sweep()
        self.assertEqual(len(sweep.time), 89920)
        for block, freq, phase, ticks in FIRMWARE_POINTS:
            self.assertEqual(sweep.freq[block], freq / 65536)
            self.assertEqual(round(sweep.cycle[block] % 1 * TAU_FP), phase)
            self.assertAlmostEqual(sweep.time[block], ticks / 2e6, places=9)

    def test_same_as_second_copy(self):
        for args in ((60, 2, 15, 120, 30), (60, 5, 5, 100, 40), (30, 1, 15, 60, 20)):
            sweep = Sweep(*args)
            time, moved = 0.0, list(sweep.steps())
            for k, (duration, steps, freq, phase) in enumerate(marlin_blocks(*args)):
                time += duration
                self.assertEqual((moved[k], sweep.freq[k]), (steps, freq))
                self.assertEqual(round(sweep.cycle[k] % 1 * TAU_FP) % TAU_FP, phase)
            self.assertAlmostEqual(sweep.duration, time, places=6)
            self.assertEqual(k + 1, len(sweep.time))

    def test_blocks_are_not_exactly_1_ms(self):
        self.assertEqual([block_ticks(n) for n in (0, 1, 2, 3, 7)], [2002, 2002, 2000, 1998, 1995])

    def test_small_movements(self):
        self.assertLess(Sweep(correction=4).stroke, 0.5)        # mm from the middle of the bed


if __name__ == "__main__":
    unittest.main()
