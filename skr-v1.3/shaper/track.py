"""What a spring really does during one sweep, calculated through the whole time of it.

  Track           one sweep: how a spring of any frequency and damping swings in it
  Fit             lays one such spring over the measured curve
  Several         the same with more springs, and with a motor that did not begin on a whole step

The short formula in analysis.py is good enough to find springs. But it treats every tone as if it had always been
there. A slow spring with little damping swings on for seconds, while the tone has already moved away. Then the
formula is several percent wrong. Here the swinging is calculated in steps of 10 ms from standstill on, driven by the
real steps that Marlin makes.
"""

import cmath
import copy
import math
from operator import mul

from sweep import G

BINS = 100              # per second
WINDOW = 50             # bins, so half a second
HOP = 10                # bins between two points of the curve


def solve(rows, right):
    """Linear equations, by elimination. Changes its arguments."""
    n = len(right)
    for i in range(n):
        best = max(range(i, n), key=lambda j: abs(rows[j][i]))
        rows[i], rows[best], right[i], right[best] = rows[best], rows[i], right[best], right[i]
        if rows[i][i] == 0.0:
            raise ZeroDivisionError
        for j in range(i + 1, n):
            factor = rows[j][i] / rows[i][i]
            if factor:
                for k in range(i, n):
                    rows[j][k] -= factor * rows[i][k]
                right[j] -= factor * right[i]
    for i in reversed(range(n)):
        right[i] = (right[i] - sum(rows[i][k] * right[k] for k in range(i + 1, n))) / rows[i][i]
    return right


class Track:
    """What a spring does during one sweep, in the same points as analysis.listen()."""

    def __init__(self, sweep, number):
        """number: samples in every bin. A gap in the data is then also a gap here."""
        self.grow = math.log(2) / sweep.octave
        self.omega = [2 * math.pi * sweep.frequency_at((n + 0.5) / BINS) for n in range(len(number))]
        self.hann = [0.5 - 0.5 * math.cos(2.0 * math.pi * (j + 0.5) / WINDOW) for j in range(WINDOW)]
        self.firsts = range(0, len(number) - WINDOW + 1, HOP)
        self.weights = []
        for first in self.firsts:
            row = [w * number[first + j] for j, w in enumerate(self.hann)]
            total = sum(row) or 1.0
            self.weights.append([w / total for w in row])
        self.sweep, self._turns = sweep, []
        self._start_with(0.0)

    def _start_with(self, rest):
        self.push = self._pushes(self.sweep, len(self.omega), rest)
        self.motor = self._smooth(self.push)

    def after(self, rest):
        """The same, but Marlin had this part of a step left over from the test before."""
        other = copy.copy(self)
        other._start_with(rest)
        return other

    def _pushes(self, sweep, count, rest):
        """The motor's real acceleration at the driven tone, compared with Sweep.drive().

        Marlin rounds to whole steps and whole microseconds. That changes the strength by up to 5 %,
        so it would look like a small resonance. The speed jumps between two blocks. These jumps are
        the acceleration.
        """
        if not self._turns:                 # the same for every rest
            begin = turn = 0.0
            for end, cycle in zip(sweep.time, sweep.cycle):
                angle = 2 * math.pi * (turn % 1.0)
                self._turns.append((min(count, int(begin * BINS)), math.cos(angle), math.sin(angle),
                                    1.0 / sweep.steps_per_mm / (end - begin)))
                begin, turn = end, cycle
        real, imag, speed = [0.0] * (count + 1), [0.0] * (count + 1), 0.0
        for (n, co, si, scale), steps in zip(self._turns, sweep.steps(rest)):
            new = steps * scale
            real[n] += (new - speed) * co
            imag[n] -= (new - speed) * si
            speed = new
        scale = 2.0 * BINS / sum(self.hann) / G
        points = []
        for first in self.firsts:
            a = sum(w * real[first + j] for j, w in enumerate(self.hann))
            b = sum(w * imag[first + j] for j, w in enumerate(self.hann))
            f = sweep.frequency_at((first + WINDOW / 2) / BINS)
            points.append(complex(a, b) * scale / (1j * sweep.drive(f)))
        out = []
        for n in range(count):
            part = (n + 0.5 - WINDOW / 2) / HOP
            i = max(0, min(len(points) - 2, int(part)))
            part = max(0.0, min(1.0, part - i))
            out.append(points[i] * (1 - part) + points[i + 1] * part)
        return out

    def _smooth(self, values):
        return [sum(map(mul, row, values[first:first + WINDOW]))
                for first, row in zip(self.firsts, self.weights)]

    def spring(self, natural, damping):
        """Head against motor for one spring, one number per point."""
        w = 2 * math.pi * natural
        pole = complex(-damping * w, w * math.sqrt(1 - damping ** 2))
        part = (2 * damping * w * pole + w * w) / (pole - pole.conjugate())
        slow, fast = pole - self.grow, pole.conjugate() - self.grow
        other, half, exp = part.conjugate(), 0.5 / BINS, cmath.exp
        swing, out = 0j, []
        for omega, push in zip(self.omega, self.push):
            rate = slow - 1j * omega
            rest = -part * push / rate              # where the swinging would settle at this tone
            step = exp(rate * half)
            middle = rest + (swing - rest) * step
            swing = rest + (middle - rest) * step
            out.append(middle - other * push / (fast - 1j * omega))
        return self._smooth(out)


class Fit:
    """One spring, a stiff part and a start time, laid over the measured curve."""

    def __init__(self, track, freq, value, fixed, use):
        """fixed: what the other, known springs do. use: which points are good."""
        self.track, self.fixed, self.use = track, fixed, use
        self.rows = [(freq[i], value[i], fixed[i], track.motor[i], 1.0 / (0.2 + abs(value[i]))) for i in use]
        self.error, self.numbers = 1e9, None

    def _spring(self, natural, damping):
        curve = self.track.spring(natural, damping)
        return [curve[i] for i in self.use]

    def _judge(self, numbers):
        a, b, share, stiff, late = numbers
        curve, total, misses = self._spring(math.exp(a), math.exp(b)), 0.0, []
        for (f, v, o, m, w), h in zip(self.rows, curve):
            miss = (v - (stiff * m + o + share * h) * cmath.exp(-2j * math.pi * f * late)) * w
            misses.append(miss)
            total += miss.real ** 2 + miss.imag ** 2
        return math.sqrt(total / len(misses)), curve, misses

    def judge(self, numbers):
        """The relative error with these numbers."""
        return self._judge(numbers)[0]

    def begin(self, natural, damping, latest):
        """The best start time and strength for this spring. Return (error, numbers) or None."""
        curve = self._spring(natural, damping)
        turned = [(2 * math.pi * f, abs(t), cmath.phase(t)) for f, t in (
            (f, v * (o + h).conjugate() * w * w) for (f, v, o, m, w), h in zip(self.rows[::2], curve[::2]))]
        cos, step = math.cos, 0.0015
        late = step * max(range(-round(latest / step), round(latest / step) + 1),
                          key=lambda k: sum([size * cos(omega * k * step + phase) for omega, size, phase in turned]))
        a = b = c = d = e = 0.0
        for (f, v, o, m, w), h in zip(self.rows, curve):
            g = (v * cmath.exp(2j * math.pi * f * late) - o) * w
            h, m = h * w, m * w
            a += abs(h) ** 2
            b += (h * m.conjugate()).real
            c += abs(m) ** 2
            d += (g * h.conjugate()).real
            e += (g * m.conjugate()).real
        det = a * c - b * b
        if det <= 1e-12 * a * c:
            return None
        numbers = [math.log(natural), math.log(damping), (d * c - e * b) / det, (a * e - b * d) / det, late]
        return self._judge(numbers)[0], numbers

    def improve(self, numbers, rounds=20):
        """Change all numbers a little until the curve fits best (Levenberg-Marquardt)."""
        size, brake = len(numbers), 1e-3
        error, curve, misses = self._judge(numbers)
        for _ in range(rounds):
            a, b, share, stiff, late = numbers
            step = 1e-4
            by_a = self._spring(math.exp(a + step), math.exp(b))
            by_b = self._spring(math.exp(a), math.exp(b + step))
            square, right = [[0.0] * size for _ in range(size)], [0.0] * size
            for (f, v, o, m, w), h, ha, hb, miss in zip(self.rows, curve, by_a, by_b, misses):
                turn = cmath.exp(-2j * math.pi * f * late) * w
                row = ((ha - h) * share / step * turn, (hb - h) * share / step * turn, h * turn, m * turn,
                       -2j * math.pi * f * (stiff * m + o + share * h) * turn)
                for i, x in enumerate(row):
                    right[i] += x.real * miss.real + x.imag * miss.imag
                    for j, y in enumerate(row):
                        square[i][j] += x.real * y.real + x.imag * y.imag
            before = error
            for _ in range(8):
                try:
                    change = solve([[v * (1 + brake) if i == j else v for j, v in enumerate(line)]
                                    for i, line in enumerate(square)], right[:])
                except ZeroDivisionError:
                    break
                trial = [p + q for p, q in zip(numbers, change)]
                trial[0] = min(max(trial[0], math.log(5.0)), math.log(400.0))
                trial[1] = min(max(trial[1], math.log(0.003)), math.log(0.7))
                judged = self._judge(trial)
                if judged[0] < error:
                    numbers, (error, curve, misses), brake = trial, judged, brake * 0.2
                    break
                brake *= 6
            if error > 0.9999 * before:
                break
        if error < self.error:
            self.error, self.numbers = error, numbers
        return self

    def curve(self):
        """What the head does in every point, against the motor. Without the error of the start time."""
        a, b, share, stiff, _ = self.numbers
        return [stiff * m + o + share * h for m, o, h in
                zip(self.track.motor, self.fixed, self.track.spring(math.exp(a), math.exp(b)))]


class Several:
    """The measured curve and the springs we know, to find out more about the first one."""

    CLEAN = 0.01        # relative error of the curve. With more it is worth to look for the leftover of a step

    def __init__(self, track, freq, value, use, others):
        """use: which points are good. others: (natural frequency, damping, share) of the springs that do not change."""
        self.track, self.freq, self.value, self.use, self.others = track, freq, value, use, others

    def fit(self, rest=0.0):
        """A Fit for the first spring. rest: see Track.after()."""
        track = self.track.after(rest) if rest else self.track
        fixed = [0j] * len(self.freq)
        for natural, damping, share in self.others:
            fixed = [a + share * b for a, b in zip(fixed, track.spring(natural, damping))]
        return Fit(track, self.freq, self.value, fixed, self.use)

    def leftover(self, fit):
        """fit: the best one so far. Return a better one, if Marlin has begun with a part of a step.

        With small movements (high tones, little strength) the whole steps then come in quite another pattern.
        """
        if fit.error > self.CLEAN:
            _, rest = min((self.fit(i / 8).judge(fit.numbers), i / 8) for i in range(1, 8))
            other = self.fit(rest).improve(fit.numbers)
            if other.error < 0.8 * fit.error:
                return other
        return fit
