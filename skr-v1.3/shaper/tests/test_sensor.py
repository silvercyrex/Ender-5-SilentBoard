"""The ADXL345 driver against a pretend chip."""

import math
import unittest

from support import quiet, record

import adxl345
from adxl345 import Adxl345, Recording, SensorError, check_still
from simulation import FakeClock, FakeSensor


class Start(unittest.TestCase):
    def fails(self, words, **settings):
        clock = FakeClock()
        sensor = FakeSensor(clock, **{k: v for k, v in settings.items() if k != "deaf"})
        sensor.deaf = settings.get("deaf", False)
        with self.assertRaises(SensorError) as caught:
            Adxl345(sensor, clock).start()
        self.assertIn(words, str(caught.exception))

    def test_no_sensor(self):
        self.fails("no sensor found", chip="none")
        self.fails("no sensor found", chip="none", idle_level=0xFF)

    def test_wrong_chip(self):
        self.fails("LIS3DH", chip="lis3dh")
        self.fails("LIS2DW12", chip="lis2dw12")

    def test_settings_do_not_arrive(self):
        self.fails("does not take settings", deaf=True)


class Reading(unittest.TestCase):
    def test_nothing_lost(self):
        samples, _ = record(quiet(5))
        self.assertEqual((samples.lost, samples.broken), (0, 0))
        self.assertAlmostEqual(samples.rate, 3200, delta=2)
        self.assertLess(samples.jitter, 0.001)
        gravity, noise = check_still(samples)
        self.assertAlmostEqual(gravity, 1.006, delta=0.01)
        self.assertAlmostEqual(noise, 0.02, delta=0.003)

    def test_chip_clock_is_off(self):
        samples, _ = record(quiet(5), rate=3090.0)
        self.assertAlmostEqual(samples.rate, 3090, delta=2)
        self.assertIsNone(samples.problem())

    def test_lost_samples_leave_a_gap_and_later_times_stay_right(self):
        # A step in the signal 4 s after two pauses must be found at the right time
        signal = quiet(6)
        for i in range(4 * 3200, len(signal)):
            signal[i] = 2.0
        samples, start = record(signal, late=0.0, stalls=((1.0, 0.05), (2.0, 0.2)))
        self.assertGreater(samples.lost, (0.05 + 0.2) * 3200 - 2 * 32 - 2)
        self.assertAlmostEqual(len(samples) + samples.lost, (samples.time[-1] - samples.time[0]) * 3200, delta=3)
        step = next(t for t, x in zip(samples.time, samples.x) if x * adxl345.SCALE > 1.0)
        self.assertAlmostEqual(step - start, 4.0, delta=0.001)

    def test_unplugged_while_recording(self):
        for level in (0x00, 0xFF):
            clock = FakeClock()
            sensor = FakeSensor(clock, idle_level=level)
            driver, recording = Adxl345(sensor, clock), Recording(clock)
            driver.start()
            for _ in range(100):
                driver.read_new(recording)
                clock.sleep(0.003)
            sensor.unplugged = True
            begin = clock.now()
            with self.assertRaises(SensorError):
                while clock.now() < begin + 5:
                    driver.read_new(recording)
                    clock.sleep(0.003)
            self.assertLess(clock.now() - begin, 0.5)


class StandingStill(unittest.TestCase):
    def test_bad_sensors(self):
        for words, settings in (("must be about 1 g", {"gravity": (0, 0, 0.3)}),
                                ("must be about 1 g", {"gravity": (0, 1.0, 1.2)}),
                                ("shakes or is noisy", {"noise": 0.3}),
                                ("repeats the same value", {"noise": 0.0})):
            with self.assertRaises(SensorError) as caught:
                check_still(record(quiet(1), **settings)[0])
            self.assertIn(words, str(caught.exception))

    def test_sensor_at_any_angle(self):
        a = math.sqrt(1 / 3)
        self.assertAlmostEqual(check_still(record(quiet(1), gravity=(a, -a, a))[0])[0], 1.0, delta=0.01)


if __name__ == "__main__":
    unittest.main()
