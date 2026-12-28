"""ADXL345 acceleration sensor on the Raspberry Pi's SPI pins.

  SpiDevice   the Linux SPI device, without extra packages
  Adxl345     the chip: check, settings, reading its buffer
  Recording   the samples with their times, including gaps

The chip makes 3200 samples per second and buffers only 32 of them, 10 ms. If
the Pi is late, the chip drops the oldest ones and sets its "overrun" bit. The
time of every sample comes from the Pi's clock, so a gap does not move the
samples after it.
"""

import ctypes
import gc
import os
import struct
from array import array

RATE = 3200.0
SCALE = 0.0039              # g per count, the same in all ranges ("full resolution")
CLIPPED = 4090              # counts, just below the 16 g limit of 4095

DEVICE_ID, BW_RATE, POWER_CTL, INT_ENABLE = 0x00, 0x2C, 0x2D, 0x2E
INT_SOURCE, DATA_FORMAT, DATA, FIFO_CTL, FIFO_STATUS = 0x30, 0x31, 0x32, 0x38, 0x39
READ, MULTIPLE = 0x80, 0x40
CHIP_ID = 0xE5
SETTINGS = ((BW_RATE, 0x0F),            # 3200 Hz, normal power
            (DATA_FORMAT, 0x0B),        # full resolution, 16 g, four wires
            (INT_ENABLE, 0x00),
            (FIFO_CTL, 0x80))           # stream: keep the newest 32 samples

# Other chips answer at another register. Only used to name them.
OTHER_CHIPS = {
    (0x00, 0xE6): "an ADXL346", (0x00, 0xEA): "an ICM-20948",
    (0x0F, 0x33): "a LIS3DH", (0x0F, 0x44): "a LIS2DW12",
    (0x0F, 0x69): "an LSM6DS3", (0x0F, 0x6A): "an LSM6DS3TR-C or similar", (0x0F, 0x6C): "an LSM6DSO",
    (0x75, 0x68): "an MPU-6000/6050", (0x75, 0x70): "an MPU-6500", (0x75, 0x71): "an MPU-9250",
}


def hurry(on):
    """Ask Linux to serve us before other programs while we record. Needs root or systemd's LimitRTPRIO.
    Goes on without it."""
    (gc.disable if on else gc.enable)()
    try:
        os.sched_setscheduler(0, os.SCHED_FIFO if on else os.SCHED_OTHER, os.sched_param(5 if on else 0))
    except (AttributeError, OSError):
        pass


class SensorError(Exception):
    """The sensor cannot be used. The text says what to check."""


class NoisyError(SensorError):
    """The sensor works, but it is not quiet although nothing moves."""


class SpiDevice:
    """/dev/spidevX.Y. Needs only the kernel driver, not the package "spidev"."""

    # From linux/spi/spidev.h. The numbers are the same on 32 and 64 bit ARM.
    _TRANSFER = struct.Struct("<QQIIHBBBBBB")
    _WRITE_MODE, _WRITE_BITS, _WRITE_SPEED = 0x40016B01, 0x40016B03, 0x40046B04

    def __init__(self, path, speed):
        import fcntl
        self._ioctl = fcntl.ioctl
        self.speed = speed
        self._ready = {}
        try:
            self._fd = os.open(path, os.O_RDWR | os.O_CLOEXEC)
        except FileNotFoundError:
            raise SensorError("%s does not exist. Switch SPI on: "
                              "sudo raspi-config nonint do_spi 0, then restart the Pi." % path) from None
        except PermissionError:
            raise SensorError("no permission for %s. Run this with sudo." % path) from None
        self._ioctl(self._fd, self._WRITE_MODE, struct.pack("B", 3))
        self._ioctl(self._fd, self._WRITE_BITS, struct.pack("B", 8))
        self._ioctl(self._fd, self._WRITE_SPEED, struct.pack("<I", speed))

    def exchange(self, *messages):
        """Send the messages one after the other. Return all received bytes in one piece.

        The select line goes up between them, as the chip needs. One system call
        for all of them is what makes 3200 samples per second possible in Python.
        """
        lengths = tuple(map(len, messages))
        if lengths not in self._ready:
            size = sum(lengths)
            tx, rx = ctypes.create_string_buffer(size), ctypes.create_string_buffer(size)
            table, offset = b"", 0
            for number, length in enumerate(lengths, 1):
                last = number == len(lengths)       # a 1 in the last one would keep it selected
                table += self._TRANSFER.pack(ctypes.addressof(tx) + offset, ctypes.addressof(rx) + offset,
                                             length, self.speed, 5, 8, 0 if last else 1, 0, 0, 0, 0)
                offset += length
            request = 0x40006B00 | len(table) << 16
            self._ready[lengths] = tx, rx, bytearray(table), request
        tx, rx, table, request = self._ready[lengths]
        tx[:] = b"".join(messages)
        self._ioctl(self._fd, request, table)
        return rx.raw

    def close(self):
        os.close(self._fd)


class Adxl345:
    def __init__(self, bus, clock):
        self.bus, self.clock = bus, clock

    def _read(self, register):
        return self.bus.exchange(bytes((READ | register, 0)))[1]

    def _write(self, register, value):
        self.bus.exchange(bytes((register, value)))

    def start(self):
        """Check that this is an ADXL345 and start it."""
        seen = [self._read(DEVICE_ID) for _ in range(5)]
        if seen != [CHIP_ID] * 5:
            raise SensorError(self._explain(seen))
        self._write(POWER_CTL, 0x00)
        self._write(FIFO_CTL, 0x00)                 # empties the buffer
        for register, value in SETTINGS:
            self._write(register, value)
        for register, value in SETTINGS:
            if self._read(register) != value:
                raise SensorError("the sensor answers but does not take settings. "
                                  "Check the wire from Pi pin 19 to SDA (also called SDI).")
        self._write(POWER_CTL, 0x08)                # measure

    def stop(self):
        self._write(POWER_CTL, 0x00)

    def _explain(self, seen):
        if CHIP_ID in seen:
            return ("the sensor answers only sometimes. Check all six wires, use shorter ones, "
                    "or try --spi-speed 1000000 to see if the cable is the reason.")
        for (register, value), name in OTHER_CHIPS.items():
            if self._read(register) == value and self._read(register) == value:
                return ("this looks like %s, not an ADXL345. This program only knows the ADXL345 "
                        "and the ADXL343. See the README, 'Another sensor'." % name)
        if set(seen) <= {0x00, 0xFF}:
            return ("no sensor found. Check the six wires, above all 3.3 V, GND and CS. "
                    "Is SDO on Pi pin 21 and SDA on pin 19?")
        return ("unknown chip (it answers %s instead of E5). See the README, 'Another sensor'."
                % " ".join("%02X" % value for value in seen))

    _STATUS = (bytes((READ | DEVICE_ID, 0)), bytes((READ | INT_SOURCE, 0)), bytes((READ | FIFO_STATUS, 0)))
    _SAMPLE = bytes((READ | MULTIPLE | DATA, 0, 0, 0, 0, 0, 0))

    def read_new(self, recording):
        """Move everything in the chip's buffer to the recording. Call this every few ms."""
        before = self.clock.now()
        status = self.bus.exchange(*self._STATUS)
        after = self.clock.now()
        chip, overrun, count = status[1], status[3] & 0x01, status[5] & 0x3F
        if chip != CHIP_ID or count > 33:
            recording.bad_status += 1
            if recording.bad_status >= 5:
                raise SensorError("the sensor stopped answering. Check its wires and plug.")
            return
        recording.bad_status = 0
        data = self.bus.exchange(*(self._SAMPLE,) * count) if count else b""
        recording.add(before, after, count, bool(overrun), data)


class Recording:
    """Samples as they came from the chip, plus what is needed to give them times."""

    SILENCE = 0.25          # seconds without samples that mean "broken"

    def __init__(self, clock):
        self.clock = clock
        self.bad_status = 0
        self.clear()

    def clear(self):
        """Forget everything. The next sample is the first one."""
        self._data = []
        self._polls = []            # (time or None, samples up to here, starts after a gap)
        self.count = 0
        self.overruns = 0
        self._last_new = self.clock.now()
        self._last_poll = None

    def keep(self, count):
        """Forget the oldest samples, but keep at least this many. For a long wait."""
        first = 0
        while first < len(self._polls) and self.count - self._polls[first][1] >= count:
            first += 1
        if first:
            gone = self._polls[first - 1][1]
            del self._data[:first]
            self._polls = [(when, index - gone, gap and i > 0)
                           for i, (when, index, gap) in enumerate(self._polls[first:])]
            self.count -= gone

    def add(self, before, after, count, overrun, data):
        if count:
            self._last_new = after
        elif after - self._last_new > self.SILENCE:
            raise SensorError("the sensor sends no new samples. Check its wires and plug.")
        # A long pause between two polls also lost samples, whatever the bit says.
        gap = overrun or (self._last_poll is not None and after - self._last_poll > 33 / RATE)
        self._last_poll = after
        if gap and self.count:
            self.overruns += 1
        if not count:
            return
        self._data.append(data)
        self.count += count
        # Linux may have paused us between the two clock readings. Such a time is useless.
        when = (before + after) / 2 if after - before < 0.001 else None
        self._polls.append((when, self.count, gap and self.count > count))

    def samples(self):
        """Return a Samples object with a time for every sample."""
        x, y, z = array("h"), array("h"), array("h")
        broken = 0
        for data in self._data:
            for a, b, c in struct.iter_unpack("<xhhh", data):
                x.append(a)
                y.append(b)
                z.append(c)
                if not (-4096 <= a <= 4095 and -4096 <= b <= 4095 and -4096 <= c <= 4095):
                    broken += 1     # impossible for this chip: a bad cable
        pieces, start, end, points = [], 0, 0, []
        for when, index, gap in self._polls:
            if gap:
                pieces.append((start, end, points))
                start, points = end, []
            if when is not None:
                points.append((index - 1, when))
            end = index
        if self._polls:
            pieces.append((start, self.count, points))
        return Samples(x, y, z, *self._times(pieces), broken=broken)

    def _times(self, pieces):
        """Fit one straight line per piece without gaps, all with the same slope.

        The chip's own clock may be some percent off, but it is steady.
        """
        top = bottom = 0.0
        centers = []
        for start, end, points in pieces:
            if points:
                i0 = sum(i for i, _ in points) / len(points)
                t0 = sum(t for _, t in points) / len(points)
                top += sum((i - i0) * (t - t0) for i, t in points)
                bottom += sum((i - i0) ** 2 for i, _ in points)
                centers.append((i0, t0))
            else:
                centers.append(None)
        period = top / bottom if bottom else 1.0 / RATE
        times, lost, jitter = array("d"), 0, 0.0
        for (start, end, points), center in zip(pieces, centers):
            if center is None:              # no usable clock reading: leave these out
                times.extend([float("nan")] * (end - start))
                continue
            # A sample is on average half a period old when we see it.
            zero = center[1] - period / 2 - center[0] * period
            jitter = max([jitter] + [abs(t - period / 2 - zero - i * period) for i, t in points])
            if len(times) and zero + start * period > times[-1]:
                lost += max(0, round((zero + start * period - times[-1]) / period) - 1)
            times.extend([zero + i * period for i in range(start, end)])
        return times, period, lost, jitter


class Samples:
    """Raw counts with times. Also what a saved file contains."""

    def __init__(self, x, y, z, time, period, lost, jitter, broken=0):
        self.x, self.y, self.z, self.time = x, y, z, time
        self.period, self.lost, self.jitter, self.broken = period, lost, jitter, broken

    def __len__(self):
        return len(self.x)

    @property
    def rate(self):
        return 1.0 / self.period

    def problem(self):
        """What is wrong with the data itself, or None."""
        if len(self) < 100:
            return "the sensor sent almost nothing"
        if self.broken > 3:
            return ("%d impossible values. The cable is bad or too long, or lies next to a motor cable"
                    % self.broken)
        if not 0.9 * RATE < self.rate < 1.1 * RATE:
            return "the sensor makes %.0f samples per second instead of 3200" % self.rate
        if self.jitter > 0.010:
            return "the times of the samples are not steady. Is something else keeping the Pi busy?"
        if self.lost > 0.05 * len(self):
            return ("%.0f %% of the samples were lost. Something else keeps the Pi busy"
                    % (100.0 * self.lost / (self.lost + len(self))))
        return None


def check_still(samples, loudest=0.15):
    """Self-test with the printer standing still. Return (gravity in g, noise in g)."""
    problem = samples.problem()
    if problem:
        raise SensorError(problem + ".")
    n = len(samples)
    mean, spread = [], []
    for axis in (samples.x, samples.y, samples.z):
        m = sum(axis) / n
        mean.append(m * SCALE)
        spread.append((sum((v - m) ** 2 for v in axis) / n) ** 0.5 * SCALE)
    gravity = sum(m * m for m in mean) ** 0.5
    noise = max(spread)
    if noise == 0.0:
        raise SensorError("the sensor repeats the same value. Disconnect its 3.3 V for a moment and try again.")
    if noise > loudest:
        raise NoisyError("the sensor shakes or is noisy while the printer stands still (%.2f g). "
                          "Is something running or is a wire loose?" % noise)
    if not 0.7 < gravity < 1.3:     # the chip may be off by up to 0.25 g
        raise SensorError("the sensor measures %.2f g while standing still, but it must be about 1 g. "
                          "The sensor or its wiring is bad." % gravity)
    return gravity, noise
