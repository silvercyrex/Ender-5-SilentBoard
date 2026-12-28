"""From one sweep to a resonance frequency and a damping ratio.

  1. respond()  listens only to the tone that Marlin drives at each moment.
                Overtones, gravity and other noise have another frequency and
                average out. The result is "how much stronger than the motor
                does the head shake", for every frequency.
  2. springs_together()  lays the curve of springs with a weight and damping over
                it: one for each resonance, also for those that make no clear peak.
  3. analyze()  does both, finds the exact start time, chooses the resonance that
                rings most in a print, and judges the result.

The curve of a spring here is a short formula. track.py calculates it through the whole sweep instead, for springs that
swing on so long that the formula is not good enough.
"""

import cmath
import math
from array import array

import adxl345
from track import BINS, HOP, WINDOW, Several, Track, solve

# Limits for a result we are willing to suggest
LOWEST = 20.0           # Hz. SHAPING_MIN_FREQ in Configuration_adv.h: Marlin's memory is sized for it
DAMPING = (0.012, 0.30)
MOST_LEFT = 0.30        # part of the ringing that may stay because of other resonances
EARLY = 1.25            # times the first frequency. Up to there the head should simply follow the motor
FOLLOW = 0.7, 1.4       # head against motor at very low frequency. The chip itself may be 10 % off
WORST = 0.12            # relative error of the calculated curve
ROUGH = 0.015           # from here on it is worth to calculate the curve through the whole sweep, which takes a while
EARLY_TURN = math.radians(40)       # phase error at the start of the sweep. Good springs: below 5 degrees


class Response:
    """One point per 0.1 s: frequency, strength against the motor, and more."""

    def __init__(self):
        self.freq, self.value, self.coverage, self.purity = [], [], [], []
        self.number = []                    # samples in each bin
        self.across = []                    # shaking at right angles to the motor's direction
        self.direction = (0.0, 0.0, 0.0)    # of the motor's movement, on the sensor's axes

    @property
    def size(self):
        return [abs(v) for v in self.value]


def listen(samples, sweep, start):
    """Compare the sensor with the motor's tone, for the sensor's three axes separately.

    start: when the sweep began, on the samples' clock. Return (points, samples in each bin). A point is
    (frequency, three complex numbers in g or None, coverage, power of everything).
    """
    count = int(sweep.duration * BINS)
    sums = [array("d", bytes(8 * count)) for _ in range(6)]
    number, *power = [array("d", bytes(8 * count)) for _ in range(7)]
    time, x, y, z = samples.time, samples.x, samples.y, samples.z
    ends, cycle = sweep.time, sweep.cycle
    last_block = len(ends) - 1

    inside = [i for i in range(len(time)) if 0.0 <= time[i] - start < sweep.duration]
    if len(inside) < 100:
        raise ValueError("no samples during the sweep")
    means = [sum(axis[i] for i in inside) / len(inside) for axis in (x, y, z)]
    mx, my, mz = means

    # Average 4 samples first: it removes the finest noise and saves the Pi work.
    k, limit = 0, 3.5 * samples.period
    i, stop = inside[0], inside[-1] - 3
    xc, xs, yc, ys, zc, zs = sums
    xx, yy, zz, xy, xz, yz = power
    while i < stop:
        if not time[i + 3] - time[i] < limit:       # a gap inside, or no time known
            i += 1
            continue
        t = (time[i] + time[i + 3]) / 2 - start
        a = (x[i] + x[i + 1] + x[i + 2] + x[i + 3]) / 4 - mx
        b = (y[i] + y[i + 1] + y[i + 2] + y[i + 3]) / 4 - my
        c = (z[i] + z[i + 1] + z[i + 2] + z[i + 3]) / 4 - mz
        i += 4
        while k < last_block and ends[k] < t:
            k += 1
        # The phase between the last two points of Marlin's curve
        if k:
            part = (t - ends[k - 1]) / (ends[k] - ends[k - 1])
            turn = cycle[k - 1] + part * (cycle[k] - cycle[k - 1])
        else:
            turn = cycle[0] * t / ends[0]
        angle = 2.0 * math.pi * (turn % 1.0)
        co, si = math.cos(angle), math.sin(angle)
        n = int(t * BINS)
        if 0 <= n < count:
            xc[n] += a * co
            xs[n] -= a * si
            yc[n] += b * co
            ys[n] -= b * si
            zc[n] += c * co
            zs[n] -= c * si
            number[n] += 1.0
            xx[n] += a * a
            yy[n] += b * b
            zz[n] += c * c
            xy[n] += a * b
            xz[n] += a * c
            yz[n] += b * c

    hann = [0.5 - 0.5 * math.cos(2.0 * math.pi * (j + 0.5) / WINDOW) for j in range(WINDOW)]
    full = sum(hann) / BINS / (4 * samples.period)      # what a window without gaps holds
    points = []
    for first in range(0, count - WINDOW + 1, HOP):
        span = range(first, first + WINDOW)
        weight = sum(w * number[n] for w, n in zip(hann, span))
        f = sweep.frequency_at((first + WINDOW / 2) / BINS)
        if weight <= 0.1 * full:
            points.append((f, None, weight / full, None))
            continue
        q = math.pi * f * samples.period                # the average of 4 weakens high tones a little
        scale = 2.0 / weight * adxl345.SCALE * 4 * math.sin(q) / math.sin(4 * q)
        vector = [complex(sum(w * sums[2 * j][n] for w, n in zip(hann, span)),
                          sum(w * sums[2 * j + 1][n] for w, n in zip(hann, span))) for j in range(3)]
        total = [sum(w * part[n] for w, n in zip(hann, span)) * scale ** 2 * weight / 2.0 for part in power]
        points.append((f, [v * scale for v in vector], weight / full, total))
    return points, number


def respond(samples, sweep, start):
    """Compare the head with the motor. start: when the sweep began, on the samples' clock."""
    points, number = listen(samples, sweep, start)

    # The sensor may sit at any angle. Find the direction in which the motor moves it.
    # Only the slow start of the sweep shows that: there the head follows the motor. Later
    # it may rock sideways or up and down, even more than along the axis.
    good = [p for p in points if p[1] and p[2] > 0.8]
    early = [p for p in good if p[0] < EARLY * sweep.start]
    if len(early) < 10:
        early = good
    matrix = [[sum((p[1][r] * p[1][c].conjugate()).real for p in early) for c in range(3)] for r in range(3)]
    axis = [max(range(3), key=lambda j: matrix[j][j]) == j and 1.0 or 0.1 for j in range(3)]
    for _ in range(60):
        axis = [sum(m * v for m, v in zip(row, axis)) for row in matrix]
        length = math.sqrt(sum(v * v for v in axis)) or 1.0
        axis = [v / length for v in axis]
    result = along(points, sweep, axis)
    result.number = number
    return result


def along(points, sweep, axis):
    """The part of listen()'s points in one direction, compared with the motor. Return a Response."""
    result = Response()
    result.direction = tuple(axis)
    p, q, r = axis
    parts = p * p, q * q, r * r, 2 * p * q, 2 * p * r, 2 * q * r
    for f, vector, coverage, total in points:
        result.freq.append(f)
        # 1j: Marlin moves along a sine, and the acceleration is minus that sine
        part = sum(v * a for v, a in zip(vector, axis)) if vector else 0j
        rest = sum(abs(v - part * a) ** 2 for v, a in zip(vector, axis)) if vector else 0.0
        result.value.append(part / (1j * sweep.drive(f)))
        result.across.append(math.sqrt(rest) / sweep.drive(f))
        result.coverage.append(min(coverage, 1.0))
        # The part of all shaking along the axis that belongs to the tone
        everything = sum(t * q for t, q in zip(total, parts)) if total else 0.0
        result.purity.append(abs(part) ** 2 / everything if everything > 0.0 else 0.0)
    return result


def spring(f, natural, damping, octave):
    """Head against motor for a weight on a spring: 1 at low frequency, high at resonance.

    octave: seconds per octave of the sweep. The swinging needs time to build up,
    so during a sweep the peak comes a little late. The second part of the sum is
    that effect. Without it the result would be up to 1 % too high.
    """
    w, s = 2 * math.pi * natural, 2j * math.pi * f
    k = 2 * damping * w
    n, q, dq = w * w + k * s, s * s + k * s + w * w, 2 * s + k
    value = n / q
    curve = (-2 * k * dq - 2 * n + 2 * n * dq * dq / q) / (q * q)
    return value + 0.5 * s * math.log(2) / octave * curve


class Spring:
    """One resonance. share: how much of the head's motion belongs to it (1: all of it)."""

    def __init__(self, natural, damping, share, octave):
        self.natural, self.damping, self.share, self.octave = natural, damping, share, octave

    @property
    def frequency(self):
        """The frequency of the ringing itself. It is what Marlin's F stands for."""
        return self.natural * math.sqrt(1.0 - self.damping ** 2)

    @property
    def ringing(self):
        """How far the head swings after a corner, in relative terms.

        This is not the height of the peak. A slow, well damped spring makes a low
        peak, but it swings far. The speed jumps at a corner, so the distance is
        the share divided by the frequency.
        """
        return abs(self.share) / self.frequency

    def shape(self, f):
        """The bare spring curve, with its phase."""
        return spring(f, self.natural, self.damping, self.octave)


def fit(freq, size, peak, octave):
    """Lay one spring curve over the high point with this index. Phase does not matter here.

    Return (Spring, (first, last point used)).
    """
    top = size[peak]
    low = high = peak
    while low > 0 and size[low - 1] > 0.35 * top:
        low -= 1
    while high < len(size) - 1 and size[high + 1] > 0.35 * top:
        high += 1
    step = max(1, (high - low) // 150)
    points = [(freq[i], size[i] ** 2) for i in range(low, high + 1, step) if size[i] > 0]

    def attempt(natural, damping):
        """Best gain and tilt for this spring, and how badly it still fits."""
        a = b = c = d = e = 0.0
        rows = []
        for f, y in points:
            g = abs(spring(f, natural, damping, octave)) ** 2 / y
            h = g * (f / natural) ** 2
            rows.append((g, h))
            a += g * g
            b += g * h
            c += h * h
            d += g
            e += h
        det = a * c - b * b
        if det <= 1e-9 * a * c:
            return 1e9, 0.0, 0.0
        gain, tilt = (d * c - e * b) / det, (a * e - b * d) / det
        if gain <= 0.0:
            gain, tilt = 0.0, e / c
        error = sum((gain * g + tilt * h - 1.0) ** 2 for g, h in rows) / len(rows)
        return error, gain, tilt

    center, spread = [math.log(freq[peak]), math.log(0.07)], [0.12, math.log(8.0)]
    best = None
    for _ in range(9):
        for i in range(-4, 5):
            for j in range(-4, 5):
                p, q = center[0] + spread[0] * i / 4, center[1] + spread[1] * j / 4
                got = attempt(math.exp(p), min(math.exp(q), 0.7))
                if best is None or got[0] < best[0][0]:
                    best = got, p, q
        center = [best[1], best[2]]
        spread = [s * 0.5 for s in spread]
    (_, gain, tilt), p, q = best
    return Spring(math.exp(p), min(math.exp(q), 0.7), math.sqrt(max(0.0, gain + tilt)), octave), (low, high)


class Model:
    """Several springs side by side: what they do together, for strength and phase.

    The rest of the head's motion ("stiff") follows the motor directly. "late" is
    a small remaining error of the start time in seconds.
    """

    FREQUENCY, DAMPING = (6.0, 400.0), (0.004, 0.7)

    def __init__(self, springs, stiff=0.0, late=0.0):
        self.springs, self.stiff, self.late = springs, stiff, late
        self.error = 1e9            # relative, over the whole sweep
        self.exact = None           # the better curve from track.py, if it was needed

    def value(self, f):
        return ((self.stiff + sum(s.share * s.shape(f) for s in self.springs))
                * cmath.exp(-2j * math.pi * f * self.late))

    def curve(self, freq):
        """The best curve we have, without the error of the start time. freq: that of every point."""
        return self.exact or [self.stiff + sum(s.share * s.shape(f) for s in self.springs) for f in freq]

    def _numbers(self):
        return [n for s in self.springs for n in (math.log(s.natural), math.log(s.damping), s.share)] + [
            self.stiff, self.late]

    def _from(self, numbers, octave):
        limit = lambda n, low, high: math.exp(max(math.log(low), min(math.log(high), n)))
        return Model([Spring(limit(numbers[i], *self.FREQUENCY), limit(numbers[i + 1], *self.DAMPING),
                             numbers[i + 2], octave) for i in range(0, len(numbers) - 2, 3)], *numbers[-2:])

    def _judge(self, points):
        self.error = math.sqrt(sum(abs((v - self.value(f)) * w) ** 2 for f, v, w in points) / len(points))
        return self

    @staticmethod
    def shares(springs, points, delays):
        """Keep the frequencies and dampings. Find the best shares, and the best of these delays."""
        octave = springs[0].octave
        rows = [[s.shape(f) * w for s in springs] + [complex(w)] for f, _, w in points]
        size, best = len(springs) + 1, None
        square = [[sum((row[i] * row[j].conjugate()).real for row in rows) for j in range(size)] for i in range(size)]
        for late in delays:
            goal = [v * w * cmath.exp(2j * math.pi * f * late) for f, v, w in points]
            right = [sum((row[i].conjugate() * g).real for row, g in zip(rows, goal)) for i in range(size)]
            try:
                share = solve([line[:] for line in square], right)
            except ZeroDivisionError:
                continue
            miss = sum(abs(g - sum(part * h for part, h in zip(share, row))) ** 2 for row, g in zip(rows, goal))
            if best is None or miss < best[0]:
                best = miss, share, late
        if best is None:
            return Model(springs)
        _, share, late = best
        return Model([Spring(s.natural, s.damping, part, octave) for s, part in zip(springs, share)],
                     share[-1], late)

    def improve(self, points, rounds):
        """Change all numbers a little until the curve fits best (Levenberg-Marquardt)."""
        best, octave, brake = self._judge(points), self.springs[0].octave, 1e-3
        size = len(self._numbers())
        for _ in range(rounds):
            numbers = best._numbers()
            square, right = [[0.0] * size for _ in range(size)], [0.0] * size
            for f, v, w in points:
                turn = cmath.exp(-2j * math.pi * f * best.late)
                total, row = complex(best.stiff), []
                for s in best.springs:
                    h, step = s.shape(f), 1e-5
                    total += s.share * h
                    row += [s.share * (spring(f, s.natural * (1 + step), s.damping, octave) - h) / step * turn,
                            s.share * (spring(f, s.natural, s.damping * (1 + step), octave) - h) / step * turn,
                            h * turn]
                row += [turn, -2j * math.pi * f * total * turn]
                miss = v - total * turn
                w *= w
                for i, x in enumerate(row):
                    right[i] += w * (x.real * miss.real + x.imag * miss.imag)
                    line = square[i]
                    for j in range(i + 1):
                        line[j] += w * (x.real * row[j].real + x.imag * row[j].imag)
            for i in range(size):
                for j in range(i):
                    square[j][i] = square[i][j]
            before = best.error
            for _ in range(8):
                try:
                    change = solve([[v * (1 + brake) + 1e-12 if i == j else v for j, v in enumerate(line)]
                                     for i, line in enumerate(square)], right[:])
                except ZeroDivisionError:
                    break
                trial = self._from([a + b for a, b in zip(numbers, change)], octave)._judge(points)
                if trial.error < best.error:
                    best, brake = trial, brake * 0.2
                    break
                brake *= 6
            if best.error > 0.999 * before:
                break
        return best


def exactly(response, track, model):
    """Calculate the spring that rings most through the whole sweep. Return the better Model, this one or a new one."""
    main, *others = sorted(model.springs, key=lambda s: -s.ringing)
    use = [i for i in range(15, len(response.freq), 2) if response.coverage[i] > 0.8]   # not the sudden start
    if len(use) < 40 or main.damping >= 0.5:
        return model
    several = Several(track, response.freq, response.value, use, [(s.natural, s.damping, s.share) for s in others])
    fit = several.leftover(several.fit().improve(
        [math.log(main.natural), math.log(main.damping), main.share, model.stiff, model.late]))
    if fit.error >= model.error:
        return model
    a, b, share, stiff, late = fit.numbers
    better = Model([Spring(math.exp(a), math.exp(b), share, main.octave)] + others, stiff, late)
    better.error, better.exact = fit.error, fit.curve()
    return better


def one_spring(model, points):
    """Two springs at nearly the same frequency that pull against each other are only one, which the short formula
    does not describe well. Return (Model, True if there was such a pair)."""
    for a in model.springs:
        pair = [b for b in model.springs if abs(math.log(b.natural / a.natural)) < 0.12]
        if min(b.share for b in pair) < 0 < max(b.share for b in pair):
            rest, big = [b for b in model.springs if b not in pair], max(pair, key=lambda b: abs(b.share))
            tries = [Model(rest + [Spring(big.natural, part * big.damping, sum(b.share for b in pair), big.octave)],
                           model.stiff, model.late).improve(points, 25) for part in (1.0, 0.6)]
            return min(tries, key=lambda m: m.error), True
    return model, False


def springs_together(response, sweep, start, tops, delay):
    """Fit all springs at once, and look for springs that make no peak of their own.

    start, tops: the springs of the separate peaks, and where the peaks are. A well damped spring can hide in the
    slope of another one, and a spring outside the sweep shows only its tail.
    delay: the start time was already moved by this much. With several springs that
    can be wrong, so we also try without it.
    """
    octave = sweep.octave
    index = [i for i in range(len(response.freq)) if response.coverage[i] > 0.8]
    points = [(response.freq[i], response.value[i], 1.0 / (0.2 + abs(response.value[i]))) for i in index[::3]]
    if len(points) < 40:
        return Model(start)
    # The sensor may be mounted either way round, and springs may move against each other.
    # So try all signs and some delays before the fine work.
    delays = [base + 0.002 * i for base in {0.0, -delay if abs(delay) < 0.1 else 0.0} for i in range(-6, 7)]
    sharp = [Spring(s.natural if s.damping < 0.15 else f, min(s.damping, 0.06), 1.0, octave)
             for s, f in zip(start, tops)]
    model = min((Model.shares(springs, points[::2], delays).improve(points, 25) for springs in (start, sharp)),
                key=lambda m: m.error)
    low, high = points[0][0], points[-1][0]
    # Before we look for more springs: does this one only swing on for longer than the short formula can tell?
    track = Track(sweep, response.number) if model.error > ROUGH else None
    if track and len(model.springs) == 1:
        model = exactly(response, track, model)
    while len(model.springs) < 4 and model.error > 0.02:
        tries = []
        for natural in [0.75 * low, 1.3 * high] + [low * (high / low) ** (i / 6) for i in range(1, 6)]:
            more = model.springs + [Spring(natural, 0.1, 0.0, octave)]
            tries.append(Model.shares(more, points[::2], delays + [model.late]).improve(points[::2], 5))
        found = min(tries, key=lambda t: t.error).improve(points, 25)
        found, pair = one_spring(found, points)
        if found.error > 0.7 * model.error:
            break
        model = found
        if pair:
            break
    if track and not model.exact:
        model = exactly(response, track, model)
    if sum(s.share for s in model.springs) + model.stiff < 0:
        model.stiff = -model.stiff
        for s in model.springs:
            s.share = -s.share
        response.value[:] = [-v for v in response.value]
        model.exact = model.exact and [-v for v in model.exact]
    return model


def ringing_left(springs, frequency, damping):
    """The part of the ringing that Marlin's ZV shaper leaves. 0: none, 1: all of it.

    Calculated for a sudden change of speed. Marlin sends each step in two parts,
    the second one half a swing later. See set_shaping_damping_ratio() and
    set_shaping_frequency() in src/module/stepper.cpp.
    """
    k = math.exp(-damping * math.pi / math.sqrt(1.0 - damping ** 2))

    def largest(pushes):
        """The largest distance from the resting place after the last push."""
        waves = []
        for s in springs:
            w, decay = 2 * math.pi * s.frequency, 2 * math.pi * s.damping * s.natural
            turn = (1j * w - decay)
            waves.append((turn, s.share / w * sum(part * cmath.exp(turn * (pushes[-1][0] - when))
                                                  for when, part in pushes)))
        step = 1.0 / 32 / max(s.frequency for s in springs)
        return max(abs(sum(size * cmath.exp(turn * step * i) for turn, size in waves).imag)
                   for i in range(int(1.0 / min(s.frequency for s in springs) / step) + 1))
    return largest([(0.0, 1.0 / (1.0 + k)), (0.5 / frequency, k / (1.0 + k))]) / (largest([(0.0, 1.0)]) or 1.0)


class Result:
    """What one sweep says. "refusals" empty means: good enough to use."""

    def __init__(self, axis, sweep):
        self.axis, self.sweep = axis, sweep
        self.refusals, self.notes = [], []
        self.response = self.model = None
        self.springs = []           # the one that rings most in a print comes first
        self.fit = None             # that first one
        self.left = 0.0             # part of the ringing that will stay
        self.delay = 0.0            # how much later than expected the sweep began
        self.window = (0, 0)

    @property
    def ok(self):
        return not self.refusals

    @property
    def frequency(self):
        return self.fit.frequency

    @property
    def damping(self):
        return self.fit.damping


def find_peaks(freq, size):
    """Separate high points: (index, size), strongest first.

    A high point counts if the curve drops by a fifth on both sides before it
    rises above it.
    """
    smooth = [sum(size[max(0, i - 1):i + 2]) / len(size[max(0, i - 1):i + 2]) for i in range(len(size))]
    peaks = []
    for i in range(1, len(smooth) - 1):
        if not smooth[i - 1] < smooth[i] >= smooth[i + 1]:
            continue
        separate = True
        for step in (-1, 1):
            j = i
            while 0 <= j < len(smooth) and smooth[i] >= smooth[j] > 0.8 * smooth[i]:
                j += step
            if not 0 <= j < len(smooth) or smooth[j] > smooth[i]:
                separate = False
        if separate:
            peaks.append((i, size[i]))
    return sorted(peaks, key=lambda peak: -peak[1])


def _phase_line(response, window, shape):
    """Compare the phase with a calculated curve. Return (delay in s, remaining error in rad).

    A sweep that began later than we think turns the phase more and more with
    rising frequency. That is a straight line, and its slope is the delay.
    """
    last, points = None, []
    for i in range(window[0], window[1] + 1):
        if response.coverage[i] < 0.8:
            continue
        angle = cmath.phase(response.value[i] / shape(response.freq[i]))
        if last is not None:
            angle += 2 * math.pi * round((last - angle) / (2 * math.pi))
        last = angle
        points.append((response.freq[i], angle))
    if len(points) < 5:
        return 0.0, math.pi         # nothing to compare
    f0 = sum(f for f, _ in points) / len(points)
    a0 = sum(a for _, a in points) / len(points)
    slope = sum((f - f0) * (a - a0) for f, a in points) / sum((f - f0) ** 2 for f, _ in points)
    error = math.sqrt(sum((a - a0 - slope * (f - f0)) ** 2 for f, a in points) / len(points))
    return -slope / (2 * math.pi), error


def analyze(axis, samples, sweep, start):
    """Do everything for one axis. start: about when the sweep began, on the samples' clock."""
    result = Result(axis, sweep)
    refuse = result.refusals.append
    problem = samples.problem()
    if problem:
        refuse(problem + ".")
        return result
    clipped = sum(1 for i, t in enumerate(samples.time) if 0 <= t - start <= sweep.duration
                  and max(abs(samples.x[i]), abs(samples.y[i]), abs(samples.z[i])) >= adxl345.CLIPPED)

    for _ in range(4):
        try:
            moved = result.delay        # the response below belongs to this start time
            response = result.response = respond(samples, sweep, start + moved)
        except ValueError as err:
            refuse(str(err) + ".")
            return result
        freq, size = response.freq, response.size
        highest = max(range(len(size)), key=size.__getitem__)
        peaks = [i for i, s in find_peaks(freq, size) if s > 0.08 * size[highest]][:3]
        clear = bool(peaks) and size[highest] >= 1.6
        found, window = fit(freq, size, peaks[0] if peaks else highest, sweep.octave)
        late, _ = _phase_line(response, window, found.shape)
        if not abs(result.delay + late) < 2.0:
            break
        result.delay += late
        if abs(late) < 0.003:
            break

    model = result.model = springs_together(
        response, sweep,
        [found] + [fit(freq, size, i, sweep.octave)[0] for i in peaks[1:]],
        [freq[i] for i in peaks or [highest]], moved)
    result.delay = moved + model.late
    result.springs = sorted(model.springs, key=lambda s: -s.ringing)
    fitted = result.fit = result.springs[0]
    # The part of the curve that belongs to the chosen spring
    top = min(range(len(freq)), key=lambda i: abs(freq[i] - fitted.frequency))
    low = high = top
    while low > 0 and size[low - 1] > 0.35 * size[top]:
        low -= 1
    while high < len(size) - 1 and size[high + 1] > 0.35 * size[top]:
        high += 1
    result.window = low, high

    if clipped:
        refuse("the shaking was stronger than the sensor can measure (%d samples at 16 g). "
               "Run again with half the --strength." % clipped)
    early = [i for i in range(len(freq)) if freq[i] < EARLY * sweep.start and response.coverage[i] > 0.8]
    middle = lambda values: sorted(values)[len(values) // 2] if values else 0.0
    trusted = model.error < WORST
    # How much of the motor's movement reaches the head: 1, if all is well
    follow = (model.stiff + sum(s.share for s in model.springs) if trusted else
              middle([size[i] / abs(found.shape(freq[i])) for i in early]))
    turned = cmath.phase(sum(response.value[i] / model.value(freq[i]) for i in early) or 1.0)
    if (trusted and follow > 0.5 and fitted.frequency < sweep.start
            or middle([size[i] for i in early]) > 0.3 and (
                abs(turned) > EARLY_TURN or not clear and highest in early[:len(early) // 2])):
        # Above its resonance a spring moves against the motor. So the tail of a slow spring can be seen.
        refuse("the main resonance is below %g Hz, where the test starts. A belt is probably loose, or the "
               "head has play." % sweep.start)
        return result
    if clear and trusted and fitted.frequency < LOWEST:
        refuse("the resonance is at %.1f Hz. Marlin's shaper is set up for %g Hz and more. A belt is "
               "probably loose, or the head has play." % (fitted.frequency, LOWEST))
        return result
    if follow < FOLLOW[0]:
        refuse("the head moves only %.0f %% of what the motor should do. Check that the sensor is screwed "
               "to the head, that the belt is tight and that the right motor moved." % (100 * follow))
        if follow < 0.5:
            return result       # everything else would only be about noise
    elif follow > FOLLOW[1]:
        refuse("the head moves %.1f times as much as the motor, even at low frequency. "
               "Is the sensor loose, or on a flexible part?" % follow)
    if not clear:
        refuse("there is no clear resonance between %g and %g Hz." % (sweep.start, sweep.end))
        return result
    if fitted.frequency > 0.92 * sweep.end:
        refuse("the resonance is at the upper end of the sweep. Run again with a higher --to.")
    elif not DAMPING[0] <= fitted.damping <= DAMPING[1]:
        refuse("a damping of %.3f is not believable (normal: %g to %g)." % ((fitted.damping,) + DAMPING))
    result.left = ringing_left(result.springs, fitted.frequency, fitted.damping)
    others = [s for s in result.springs[1:] if s.ringing > 0.1 * fitted.ringing]
    names = ", ".join("%.0f Hz" % s.frequency for s in others)
    if result.left > MOST_LEFT or result.left > 0.1 and others and others[0].ringing > 0.5 * fitted.ringing:
        refuse("there is more than one resonance: %.0f Hz, %s. Marlin can only cancel one per axis, and about "
               "%.0f %% of the ringing would stay. Check for a loose sensor, a loose belt or loose screws."
               % (fitted.frequency, names, 100 * result.left))
    elif others:
        result.notes.append("There is a weaker second resonance at %s. About %.0f %% of the ringing will stay."
                            % (names, 100 * result.left))
    side = max(range(len(freq)), key=response.across.__getitem__)
    if response.across[side] > 0.5 * size[top]:
        result.notes.append("At %.0f Hz the head rocks across the axis, %.0f times as much as the motor moves. M593 "
                            "does not help against that. Check the head's screws and wheels, and the sensor's "
                            "screws." % (freq[side], response.across[side]))
    if min(response.coverage[low:high + 1]) < 0.7:
        refuse("samples are missing right at the resonance. Run again. Do not use OctoPrint's page meanwhile.")
    purity = middle([p for p, s in zip(response.purity[low:high + 1], size[low:high + 1]) if s > 0.7 * size[top]])
    if purity < 0.85:
        refuse("only %.0f %% of the shaking belongs to the tone the motor makes. Something rattles: "
               "check the sensor's screws, the cable and the belts." % (100 * purity))
    if not trusted:
        refuse("the curve does not look like simple resonances (%.0f %% off). "
               "Check for a loose sensor, belts and screws." % (100 * model.error))
    _, phase_error = _phase_line(response, result.window, model.value)
    if phase_error > 0.4 or abs(result.delay) > 0.5:
        refuse("the shaking does not follow the motor's rhythm (phase %.1f rad off, start %.2f s off). "
               "The USB link or the firmware may differ from what this program expects."
               % (phase_error, result.delay))
    if samples.lost:
        result.notes.append("%d samples were lost (%.2f %%). They were left out."
                            % (samples.lost, 100.0 * samples.lost / (len(samples) + samples.lost)))
    result.purity, result.phase_error, result.follow = purity, phase_error, follow
    return result


def check_pair(results):
    """X and Y are at right angles. Refuse both if the sensor saw something else."""
    if len(results) != 2 or not all(result.response and result.fit for result in results):
        return
    a, b = (result.response.direction for result in results)
    angle = math.degrees(math.acos(min(1.0, abs(sum(p * q for p, q in zip(a, b))))))
    if angle < 70:
        for result in results:
            result.refusals.append("the sensor saw X and Y shake at %.0f degrees to each other instead of 90. "
                                   "Is the sensor or the head loose?" % angle)
