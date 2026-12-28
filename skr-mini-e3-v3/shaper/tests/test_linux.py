"""The parts that talk to Linux itself. Most of them are skipped on Windows, so run this on the Pi."""

import ctypes
import os
import struct
import sys
import time
import unittest

import support  # noqa: F401

import adxl345
import printer
from adxl345 import Adxl345, Recording
from measure_shaping import System
from simulation import FakeClock, FakeSensor


@unittest.skipUnless(sys.platform.startswith("linux"), "needs Linux")
class SerialPortTest(unittest.TestCase):
    def setUp(self):
        import pty
        self.master, slave = pty.openpty()
        self.path = os.ttyname(slave)
        self.port = printer.SerialPort(self.path)
        os.close(slave)

    def test_bytes_pass_unchanged(self):
        self.assertEqual(self.port.read(), b"")             # does not wait
        self.port.write(b"M105\n")
        self.assertEqual(os.read(self.master, 100), b"M105\n")
        os.write(self.master, b"ok T:20\r\n\x03\x13\xff")
        time.sleep(0.05)
        self.assertEqual(self.port.read(), b"ok T:20\r\n\x03\x13\xff")

    def test_nobody_else_can_use_it(self):
        with self.assertRaises(printer.PrinterError) as caught:
            printer.SerialPort(self.path)
        self.assertIn("another program", str(caught.exception))
        self.port.close()
        printer.SerialPort(self.path).close()

    def test_cable_out(self):
        os.close(self.master)
        time.sleep(0.05)
        with self.assertRaises(OSError):
            self.port.read()

    def test_other_users_are_found(self):
        import subprocess
        child = subprocess.Popen([sys.executable, "-c", "import sys,time; f = open(sys.argv[1], 'rb', 0); "
                                  "print('open', flush=True); time.sleep(20)", "/dev/null"],
                                 stdout=subprocess.PIPE)
        try:
            child.stdout.readline()
            self.assertTrue(any("(%d)" % child.pid in user for user in printer.users_of("/dev/null")))
            self.assertFalse(any("(%d)" % os.getpid() in user for user in printer.users_of("/dev/null")))
        finally:
            child.kill()
            child.wait()
            child.stdout.close()


class SpiDeviceTest(unittest.TestCase):
    """The system call is caught and answered by the pretend chip, through the same memory.
    This part also runs on Windows."""

    def test_messages_in_one_call(self):
        clock = FakeClock()
        chip = FakeSensor(clock)
        bus = object.__new__(adxl345.SpiDevice)
        bus._fd, bus.speed, bus._ready = 3, 2000000, {}
        calls = []

        def ioctl(fd, request, table):
            count, rest = divmod(len(table), 32)
            self.assertEqual((rest, request), (0, 1 << 30 | len(table) << 16 | ord("k") << 8))
            for number in range(count):
                tx, rx, length, speed, delay, bits, change, *_ = struct.unpack_from(
                    "<QQIIHBBBBBB", table, number * 32)
                self.assertEqual((speed, delay, bits, change), (2000000, 5, 8, int(number < count - 1)))
                ctypes.memmove(rx, chip.exchange(ctypes.string_at(tx, length)), length)
            calls.append(count)
        bus._ioctl = ioctl
        driver, recording = Adxl345(bus, clock), Recording(clock)
        driver.start()
        for _ in range(300):
            driver.read_new(recording)
            clock.sleep(0.003)
        samples = recording.samples()
        self.assertIsNone(samples.problem())
        self.assertEqual(samples.lost, 0)
        self.assertGreater(max(calls), 8)


@unittest.skipUnless(sys.platform.startswith("linux"), "needs Linux")
class TerminalTest(unittest.TestCase):
    def test_question(self):
        read, write = os.pipe()
        os.write(write, b"yes\n")
        os.close(write)
        old, sys.stdin = sys.stdin, os.fdopen(read)
        try:
            system = System()
            system.say = lambda text="": None
            self.assertEqual(system.ask("?"), "yes")
            self.assertEqual(system.ask("?"), "")           # a closed terminal is not a yes
        finally:
            sys.stdin.close()
            sys.stdin = old


if __name__ == "__main__":
    unittest.main()
