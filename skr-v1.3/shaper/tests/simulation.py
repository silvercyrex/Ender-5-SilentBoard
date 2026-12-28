"""A pretend printer, sensor and clock, so that everything can run on any PC.

  FakeClock     time that only moves when somebody waits
  Mechanics     motor -> belt spring and damping -> head -> sensor
  FakeSensor    the ADXL345 at the level of its SPI registers
  FakeMarlin    the printer at the level of its serial lines

The sweep here is a separate copy of Marlin's C++ code, written block by block.
It is not taken from sweep.py. test_sweep.py compares the two, and compares
both with numbers from the compiled firmware.
"""

import math
import random
import struct
from array import array


class FakeClock:
    def __init__(self):
        self.time = 1000.0
        self.alarms = []            # (time, function): for example Ctrl+C at a certain moment

    def now(self):
        return self.time

    def sleep(self, seconds):
        self.time += seconds
        while self.alarms and self.alarms[0][0] <= self.time:
            self.alarms.pop(0)[1]()

    def at(self, time, function):
        self.alarms.append((time, function))
        self.alarms.sort(key=lambda alarm: alarm[0])


# --- Marlin's sweep, following resonance_generator.cpp line by line ----------

def _f(value):
    return struct.unpack("f", struct.pack("f", value))[0]


def leftovers(rng):
    """What an earlier test may have left in Marlin: it forgets neither its last position nor the part of a step."""
    return rng.uniform(-0.05, 0.05), rng.random()


def marlin_blocks(A, C, F, T, O, steps_per_mm=80.0, before=(0.0, 0.0)):
    """Yield (duration in s, steps with sign, frequency, phase in 1/65536 rad) for each block. before: leftovers()."""
    PI = _f(math.pi)
    F2FP = lambda x: int(_f(_f(x * 65536) + 0.5))
    F2FPQ = lambda x: int(_f(_f(x * 268435456) + 0.5))
    TAU, HALF = F2FP(_f(2 * PI)), F2FP(PI)
    amplitude_precalc = F2FP(_f(_f(_f(C * _f(A)) * 0.25) / _f(PI * PI)))
    current, highest, phase = F2FP(F), F2FP(T), 0
    freq_mul_inc = F2FPQ(_f(2 ** _f(_f(0.001) / _f(O))) - 1)
    phase_inc = F2FPQ(_f(_f(2 * PI) * _f(0.001)))
    prev_pos, step_accumulator = before
    while True:
        current += (current * freq_mul_inc + (1 << 27)) >> 28
        if current > highest:
            return
        phase += (current * phase_inc) >> 28
        if phase >= TAU:
            phase -= TAU
        r = phase - TAU if phase > HALF else phase
        poly = 65536 - ((6640 * ((r * r) >> 16)) >> 16)
        amplitude = amplitude_precalc * 65536 // current
        pos = ((((amplitude * r) >> 16) * poly) >> 16) / 65536
        step_accumulator += (pos - prev_pos) * steps_per_mm
        prev_pos = pos
        delta = math.floor(step_accumulator)
        step_accumulator -= delta
        n = abs(delta)
        rate = int(_f(max(n, 1) / _f(0.001)))
        yield max(n, 1) * (25000000 // rate) / 25e6, delta, current / 65536, phase


# --- Mechanics ---------------------------------------------------------------

class Mode:
    """One spring with a weight. share: how much of the head's motion it carries."""

    def __init__(self, frequency, damping, share=1.0):
        # frequency is the damped one, the one you would see in a print
        self.damped = 2 * math.pi * frequency
        self.natural = self.damped / math.sqrt(1 - damping ** 2)
        self.decay = damping * self.natural
        self.share = share
        self.u = self.v = 0.0

    def matrix(self, dt):
        s, c, e = math.sin(self.damped * dt), math.cos(self.damped * dt), math.exp(-self.decay * dt)
        q = self.decay / self.damped
        return (e * (c + q * s), e * s / self.damped,
                -e * s * self.natural ** 2 / self.damped, e * (c - q * s))


def head_acceleration(blocks, modes, rate=3200.0, tail=1.0, offset=0.0):
    """Acceleration of the head in g at every sample time after the start of the sweep.

    The motor runs in straight lines between Marlin's points (the driver smooths
    the single steps). So its speed jumps at every point, and in between each
    spring swings freely, which can be computed exactly.
    """
    period = 1.0 / rate
    whole = [mode.matrix(period) for mode in modes]
    out = array("d")
    t_sample, t_block, speed = offset, 0.0, 0.0

    def swing(dt, matrices=None):
        for number, mode in enumerate(modes):
            a, b, c, d = matrices[number] if matrices else mode.matrix(dt)
            mode.u, mode.v = a * mode.u + b * mode.v, c * mode.u + d * mode.v

    def take():
        total = 0.0
        for mode in modes:
            total -= mode.share * (mode.natural ** 2 * mode.u + 2 * mode.decay * mode.v)
        out.append(total / 9806.65)

    for duration, steps, _, _ in blocks:
        new = steps / 80.0 / duration
        for mode in modes:
            mode.v -= new - speed
        speed = new
        now, end = t_block, t_block + duration
        while t_sample < end:
            swing(t_sample - now)
            take()
            now = t_sample
            t_sample += period
        swing(end - now)
        t_block = end
    for mode in modes:
        mode.v += speed
    swing(t_sample - t_block)
    for _ in range(int(tail * rate)):
        take()
        swing(period, whole)
    return out


def sweep_acceleration(modes, A=60, C=2, F=15, T=120, O=30, rate=3200.0, offset=0.0, before=(0.0, 0.0)):
    return head_acceleration(marlin_blocks(A, C, F, T, O, before=before), modes, rate, offset=offset)


def ringing_after_corner(modes, frequency=None, damping=0.0):
    """Largest swing after a sudden change of speed, with Marlin's ZV shaper (or without it).
    Step by step in time, so not the formula that analysis.py uses."""
    k = math.exp(-damping * math.pi / math.sqrt(1 - damping ** 2)) if frequency else 0.0
    pushes = [(0.0, 1 / (1 + k)), (0.5 / frequency, k / (1 + k))] if frequency else [(0.0, 1.0)]
    largest = 0.0
    for i in range(1500):
        t = pushes[-1][0] + i * 1e-4
        largest = max(largest, abs(sum(
            size * mode.share / mode.damped * math.exp(-mode.decay * (t - at)) * math.sin(mode.damped * (t - at))
            for mode in modes for at, size in pushes)))
    return largest


def rattle(signal, grip=0.6, gap=0.02, soft=1.0, rate=3200.0, seed=1):
    """A sensor that is not screwed down: it slides when shaken harder than "grip" (g)
    and bangs against its holder at the end of the play "gap" (mm). soft < 1: weaker bangs."""
    rng = random.Random(seed)
    out, dt = array("d"), 1.0 / rate
    x = v = 0.0                         # sensor against head, mm and mm/s
    for a in signal:
        friction = max(-grip, min(grip, a)) if v == 0.0 else math.copysign(grip, -v)
        v_new = v + (friction - a) * 9806.65 * dt
        if v != 0.0 and v_new * v < 0.0:
            v_new = 0.0
        felt = friction
        x += v_new * dt
        if abs(x) > gap:
            x = math.copysign(gap, x)
            bounce = -v_new * rng.uniform(0.2, 0.5)
            felt += soft * (bounce - v_new) / dt / 9806.65
            v_new = bounce
        v = v_new
        out.append(felt)
    return out


# --- Sensor ------------------------------------------------------------------

class FakeSensor:
    """An ADXL345 behind exchange(), with its registers and its buffer of 32 samples."""

    IDS = {"adxl345": {0x00: 0xE5}, "lis3dh": {0x0F: 0x33}, "lis2dw12": {0x0F: 0x44}, "none": {}}

    def __init__(self, clock, chip="adxl345", noise=0.02, direction=(1.0, 0.0, 0.0),
                 gravity=(0.05, -0.1, 1.0), rate=3200.0, seed=7, idle_level=0x00):
        self.clock, self.chip, self.noise, self.direction = clock, chip, noise, direction
        self.gravity, self.rate, self.idle_level = gravity, rate, idle_level
        self.rng = random.Random(seed)
        self.registers = dict(self.IDS[chip])
        self.signal, self.signal_start = array("d"), 0.0    # shaking of the head, in g
        self.begin, self.taken = clock.now(), 0
        self.overrun = False
        self.sideways = None        # (signal, direction): the head rocks across the axis
        self.fans = []              # (turns per second, (g, g, g)): what a fan does to the three axes
        self.unplugged = False
        self.stalls = []            # (time, seconds): the Pi does something else
        self.deaf = False           # the data wire to the sensor is broken
        self.frozen = False

    def play(self, signal, start, direction=None):
        self.signal, self.signal_start = signal, start
        self.direction = direction or self.direction

    def _made(self):
        return int((self.clock.now() - self.begin) * self.rate)

    def _sample(self, number):
        k = int((self.begin + number / self.rate - self.signal_start) * self.rate + 0.5)
        a = self.signal[k] if 0 <= k < len(self.signal) else 0.0
        values = []
        side, turn = self.sideways or ((), (0, 0, 0))
        b = side[k] if 0 <= k < len(side) else 0.0
        still = self.gravity
        for turns, shake in self.fans:
            # A fan's speed wanders a little
            c = math.sin(2 * math.pi * turns * (number / self.rate) + 3 * math.sin(0.9 * number / self.rate + turns))
            still = [g + c * s for g, s in zip(still, shake)]
        for g, d, e in zip(still, self.direction, turn):
            v = g + d * a + e * b + (0.0 if self.frozen else self.rng.gauss(0.0, self.noise))
            values.append(max(-4096, min(4095, round(v / 0.0039))))
        return struct.pack("<hhh", *values)

    def exchange(self, *messages):
        out = b""
        while self.stalls and self.clock.now() >= self.stalls[0][0]:
            self.clock.sleep(self.stalls.pop(0)[1])
        for message in messages:
            out += self._one(message)
        self.clock.sleep(0.00005 * len(messages))
        return out

    def _one(self, message):
        silent = bytes([self.idle_level]) * len(message)
        if self.unplugged or self.chip == "none":
            return silent
        register = message[0] & 0x3F
        if not message[0] & 0x80:
            if not self.deaf and self.chip == "adxl345":
                self.registers[register] = message[1]
                if register == 0x38 and message[1] == 0:
                    self.taken = self._made()
            return silent
        if self.chip == "adxl345" and self.registers.get(0x2D):
            waiting = self._made() - self.taken
            if waiting > 32:
                self.overrun = True
                self.taken += waiting - 32
                waiting = 32
            if register == 0x39:
                return bytes((0, waiting))
            if register == 0x30:
                return bytes((0, 0x80 | self.overrun))
            if register == 0x32:
                self.overrun = False
                data = self._sample(self.taken)
                self.taken += 1
                return b"\0" + data
        return bytes([0] + [self.registers.get(register + i, 0) for i in range(len(message) - 1)])

    def close(self):
        pass


# --- Printer -----------------------------------------------------------------

class FakeMarlin:
    """Marlin's answers as in the source, and the time that its actions take."""

    HOMING = 40.0

    def __init__(self, clock, sensor=None, modes=None, seed=5):
        self.clock, self.sensor = clock, sensor
        # How the sensor sits on the head: the directions of X and Y on its own axes
        self.directions = {"X": (0.6, 0.0, 0.8), "Y": (0.0, 1.0, 0.0)}
        self.modes = modes or {"X": lambda: [Mode(45, 0.06)], "Y": lambda: [Mode(32, 0.08)]}
        self.rng = random.Random(seed)
        self.queue, self.out = [], []       # out: (time, bytes)
        self.buffer = b""
        self.busy_until = None
        self.testing, self.test_end = None, 0.0
        self.targets, self.now_temp = {"T": 0.0, "B": 0.0}, {"T": 22.0, "B": 21.0}
        self.shaper = {"X": [0.0, 0.15], "Y": [0.0, 0.15]}
        self.saved = None
        self.motors = True
        self.leveling = True
        self.homed_after_test = True
        self.dead = self.gone = self.mute = self.crashed = False
        self.knows_m495 = True
        self.start_fails = False            # the test does not start although Marlin says ok
        self.ignore = set()                 # commands that get no answer and do nothing
        self.noise = False
        self.reports = 2.0                  # the screen keeps asking for temperature reports
        self.next_report = clock.now()
        self.commands = []
        self.cache = {}

    # The port, as the program sees it

    def write(self, data):
        if self.gone:
            raise OSError(5, "gone")
        self.advance()
        self.buffer += data
        *lines, self.buffer = self.buffer.split(b"\n")
        for line in lines:
            line = line.decode().strip()
            if not line:
                continue
            self.commands.append(line)
            if line == "M112" and "M112" not in self.ignore:        # the emergency parser
                self.testing, self.queue, self.busy_until, self.dead = None, [], None, True
                self.targets = {"T": 0.0, "B": 0.0}
                self.motors = False
                self.say("echo:M112 Shutdown", "Error:Printer halted. kill() called!")
            elif not self.dead:
                self.queue.append(line)
        self.advance()

    def read(self):
        if self.gone:
            raise OSError(5, "gone")
        self.advance()
        ready = b""
        while self.out and self.out[0][0] <= self.clock.now():
            ready += self.out.pop(0)[1]
        return ready

    def close(self):
        pass

    def say(self, *lines, delay=0.002):
        for line in lines:
            data = line.encode() + b"\n"
            if self.noise and self.rng.random() < 0.3:
                data = self.rng.choice([b"\xff\x00\x80garbage\n", b"\r\n", b"//action:prompt_end\n",
                                        b"echo:ok? not really\n", b" T:22.1 /0.0"]) + (b"\n" + data)
            # USB cuts lines into pieces
            cut = self.rng.randrange(len(data)) if self.noise else 0
            for piece in (data[:cut], data[cut:]):
                if piece:
                    self.out.append((self.clock.now() + delay, piece))

    # Time

    def advance(self):
        now = self.clock.now()
        if self.testing and now >= self.test_end:
            self.testing = None
        if self.dead or self.mute:
            self.queue = []
            return
        if self.reports and now >= self.next_report:
            self.next_report = now + self.reports
            self.say(" " + self.temperature_text())
        while True:
            if self.busy_until is not None:
                if now < self.busy_until:
                    if now >= self.next_busy:
                        self.next_busy += 2.0
                        self.say("echo:busy: processing")
                    return
                done, self.busy_until = self.after, None
                done()
            if not self.queue:
                return
            self.run(self.queue.pop(0))

    def later(self, seconds, action):
        self.busy_until, self.after = self.clock.now() + seconds, action
        self.next_busy = self.clock.now() + 2.0

    def temperature_text(self):
        return "T:%.4f /%.4f B:%.4f /%.4f @:0 B@:0" % (
            self.now_temp["T"], self.targets["T"], self.now_temp["B"], self.targets["B"])

    # Commands

    def run(self, line):
        word, *rest = line.split()
        values = {part[0]: part[1:] for part in rest}
        if word in self.ignore:
            return
        if word == "M118":
            self.say(line[5:], "ok")
        elif word == "M115":
            self.say("FIRMWARE_NAME:Marlin bugfix-2.1.3 (Dec 27 2026) SOURCE_CODE_URL:example "
                     "PROTOCOL_VERSION:1.0 MACHINE_TYPE:Ender-5 KINEMATICS:Cartesian EXTRUDER_COUNT:1",
                     "Cap:EEPROM:1", "Cap:EMERGENCY_PARSER:1", "ok")
        elif word == "M105":
            self.say("ok " + self.temperature_text())
        elif word == "M92":
            self.say("echo:  M92 X80.0000 Y80.0000 Z800.0000 E93.0000", "ok")
        elif word == "M593":
            if not values:
                self.say("echo:; Input Shaping:")
                for axis in "XY":
                    self.say("echo:  M593 %s F%.4f D%.4f" % (axis, *self.shaper[axis]))
            else:
                axis = "X" if "X" in values else "Y"
                self.shaper[axis] = [float(values["F"]), float(values["D"])]
            self.say("ok")
        elif word == "M500":
            self.saved = {axis: list(v) for axis, v in self.shaper.items()}
            self.say("echo:Settings Stored (1021 bytes; crc 12345)", "ok")
        elif word in ("M104", "M140"):
            self.targets["T" if word == "M104" else "B"] = float(values["S"])
            self.say("ok")
        elif word == "M84":
            self.motors = False
            self.say("ok")
        elif word == "G28":
            self.later(12.0, self.homed)
        elif word in ("M495", "M496") and not self.knows_m495:
            self.say('echo:Unknown command: "%s"' % line, "ok")
        elif word == "M495":
            self.m495(values)
        elif word == "M496":
            self.say("Resonance Test aborted." if self.testing else "No active Resonance Test to abort.", "ok")
            if self.testing and self.sensor:
                self.sensor.play(array("d"), 0.0)
            self.testing = None
        else:
            self.say("ok")

    def homed(self):
        self.motors = self.leveling = self.homed_after_test = True
        self.say("X:240.0000 Y:230.0000 Z:5.0000 E:0.0000 Count X:19200 Y:18400 Z:4000", "ok")

    def m495(self, values):
        if not values:
            self.say("echo:M495 Resonance Test", "  Axis: " + (self.testing or "-"),
                     "  Freq Range (F..T): 5.0000 .. 100.0000 Hz", "  Octave Duration (O): 40.0000 s",
                     "  Accel/Hz (A): 60.0000", "ok")
            return
        axis = "X" if "X" in values else "Y"
        numbers = [float(values[name]) for name in "ACFTO"]
        self.say("%s-axis selected for Resonance Test" % axis, "Starting Resonance Test")

        def begin():
            self.leveling = self.homed_after_test = False
            self.motors = True
            self.say("ok", delay=0.004)
            if self.start_fails:
                return
            key = (axis, *numbers)
            if key not in self.cache:
                blocks = list(marlin_blocks(*numbers))
                self.cache[key] = (sum(b[0] for b in blocks), head_acceleration(blocks, self.modes[axis]()))
            length, signal = self.cache[key]
            self.testing, self.test_end = axis, self.clock.now() + length
            if self.sensor:
                self.sensor.play(signal, self.clock.now(), self.directions[axis])
        self.later(self.HOMING, begin)
