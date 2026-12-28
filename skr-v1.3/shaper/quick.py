"""The quick check before a print: does the axis still ring as in the last full calibration?

  reference()     what a full calibration leaves for later checks ("the baseline")
  quick_sweep()   a short sweep around the known frequency
  check()         compares the two and says "same", "changed" or "unclear"

The short sweep has no slow start in which the head simply follows the motor. So the sensor's direction, the
weaker springs and the strength come from the full calibration, and only one spring is searched. Because so much
is known, everything that does not fit is noticed. A wrong value would be worse than none: in doubt it is "unclear".

The sweep also goes through the tones faster than the full one. The simple formula in analysis.py is not exact
enough then, above all for slow springs. So track.py calculates the swinging of the spring through the whole sweep.
"""

import cmath
import math

import adxl345
from analysis import along, listen
from sweep import Sweep
from track import BINS, HOP, Several, Track

# The sweep. Chosen with tests/quick_statistics.py. A wider one is more often unclear, because it meets other
# springs. A narrower one overlooks a second spring and then gives wrong values.
LOWER, UPPER = 0.75, 1.35       # times the known frequency
OCTAVE = 20.0                   # seconds per octave. Marlin allows 20 to 60

SAME = 0.03                     # up to here nothing has to be changed
CHANGED = 0.15                  # up to here we believe a new value

# Limits for a clear result
LATEST = 0.300                  # s. Largest error of the start time that we accept
FAR = 1.0                       # s. So far we look, only to name the real reason if nothing fits
TILTED = 8.0                    # degrees between gravity now and then. The chip's own error is below 1
TURNED = 12.0                   # degrees between the direction of the shaking now and then
WEAK, STRENGTH = 0.5, (0.8, 1.3)    # of the shaking, against the full calibration
SHARE, STIFF = (0.75, 1.3), 0.30    # of the one spring, and of what follows the motor directly
WORST = 0.05                    # relative error of the calculated curve. The most important limit. Good springs: 0.005,
                                # with a lot of friction 0.03. From 0.07 on wrong values slip through
PURE = 0.85                     # part of the shaking that belongs to the tone, without the fans
COVERED = 0.40                  # part of the samples that must have arrived around the resonance. The gaps are left out
                                # correctly. adxl345.py refuses more than 5 % lost samples in all
DAMPING = 0.010, 0.35

AGAIN = "Run a full calibration."

HEIGHTS, FROM, TO = 40, 15.0, 120.0     # the curve on the touch screen, docs/PROTOCOL.md, CURVE


def simple(base):
    """False: this axis does not swing like a simple spring. The check will often be unclear, now and later."""
    return base["error"] <= WORST


def quick_sweep(base, steps_per_mm):
    f = base["frequency"]
    return Sweep(base["accel"], base["correction"], round(LOWER * f, 1), min(200.0, round(UPPER * f, 1)), OCTAVE,
                 steps_per_mm)


def valid(base):
    """Raise ValueError if this is not what reference() makes. A damaged file must not move the printer."""
    numbers = [base["frequency"], base["damping"], base["stiff"], base["accel"], base["correction"],
               *base["direction"], *base["pattern"], *base["gravity"], *(v for s in base["springs"] for v in s)]
    if not (all(isinstance(v, (int, float)) and math.isfinite(v) for v in numbers)
            and 15 <= base["frequency"] <= 180 and 0.005 < base["damping"] < 0.5
            and 0 < base["accel"] <= 60 and base["correction"] in (1, 2, 3, 4)
            and base["springs"] and all(len(s) == 3 and s[0] > 1 and 0 < s[1] < 1 for s in base["springs"])
            and abs(base["springs"][0][2]) > 0.01
            and all(len(base[name]) == 3 and any(base[name]) for name in ("direction", "pattern", "gravity"))):
        raise ValueError("not a baseline")


def rest(samples):
    """Gravity in g on the sensor's axes, and the noise (a table of products), while nothing moves."""
    n = len(samples)
    mean = [sum(axis) / n for axis in (samples.x, samples.y, samples.z)]
    noise = [[0.0] * 3 for _ in range(3)]
    for row in zip(samples.x, samples.y, samples.z):
        a = [v - m for v, m in zip(row, mean)]
        for i in range(3):
            for j in range(3):
                noise[i][j] += a[i] * a[j]
    scale = adxl345.SCALE
    return [m * scale for m in mean], [[v * scale * scale / n for v in line] for line in noise]


def pattern(points, sweep, model):
    """In which direction the head swings with this curve, on the sensor's axes, against the motor.

    model: the curve, one number per point (None: leave out). At the resonance the head may also rock a little
    sideways. That belongs to the printer, so this is compared with the same number from the calibration.
    """
    top, bottom = [0j] * 3, 0.0
    for (f, vector, coverage, _), m in zip(points, model):
        if vector and coverage > 0.8 and m is not None:
            bottom += abs(m) ** 2
            for i in range(3):
                top[i] += vector[i] / (1j * sweep.drive(f)) * m.conjugate()
    return [v.real / (bottom or 1.0) for v in top]


def angle(a, b):
    """Degrees between two directions. A turn by 180 degrees counts."""
    size = math.sqrt(sum(v * v for v in a) * sum(v * v for v in b))
    return math.degrees(math.acos(max(-1.0, min(1.0, sum(p * q for p, q in zip(a, b)) / size)))) if size else 180.0


def heights(response):
    """The measured curve for the touch screen: 80 hex digits, 40 heights in equal steps of frequency. FF is the highest.

    Each one is the highest point around its frequency, so that a narrow resonance does not get lost between two.
    """
    step = (TO - FROM) / (HEIGHTS - 1)
    found = [0.0] * HEIGHTS
    for f, size, coverage in zip(response.freq, response.size, response.coverage):
        place = round((f - FROM) / step)
        if 0 <= place < HEIGHTS and coverage >= 0.5:
            found[place] = max(found[place], size)
    for i in range(1, HEIGHTS):             # where samples are missing, go on as before
        found[i] = found[i] or found[i - 1]
    top = max(found)
    return "".join("%02X" % round(255 * v / top) for v in found) if top else ""


def reference(result, samples, start, gravity):
    """What the quick check needs from a full calibration, and the curve. result: from analysis.analyze()."""
    sweep, model, fit = result.sweep, result.model, result.fit
    points, _ = listen(samples, sweep, start + result.delay)
    low, high = LOWER * fit.frequency, UPPER * fit.frequency
    # Without model.late, because result.delay contains it already
    curve = [v if low < p[0] < high else None for p, v in zip(points, model.curve([p[0] for p in points]))]
    swing = pattern(points, sweep, curve)
    direction = result.response.direction
    if sum(a * b for a, b in zip(direction, swing)) < 0:
        direction = tuple(-v for v in direction)
    misses = [abs((v - m) / (0.2 + abs(v))) ** 2
              for v, m in zip(along(points, sweep, direction).value, curve) if m is not None]
    return {
        "frequency": fit.frequency, "damping": fit.damping,
        "springs": [[s.natural, s.damping, s.share] for s in result.springs], "stiff": model.stiff,
        "error": math.sqrt(sum(misses) / max(1, len(misses))), "direction": list(direction), "pattern": swing,
        "gravity": list(gravity), "accel": sweep.accel, "correction": sweep.correction,
        "steps_per_mm": sweep.steps_per_mm, "curve": heights(result.response)}


class Verdict:
    """What the check says. note: one line for people, if it is unclear."""

    def __init__(self):
        self.verdict, self.note = "unclear", ""
        self.again = True           # if it is unclear: a new full calibration may help
        self.frequency = self.damping = 0.0
        self.seen = {}              # the numbers behind the decision


def measure(result, base, samples, sweep, start):
    """Find the spring and write it into result. No decision yet."""
    found = follow(base, samples, sweep, start, LATEST)
    if found["fit"].error > WORST:
        # Is it only the start time? Then say so, and not that something is loose
        later = follow(base, samples, sweep, start, FAR)
        if later["fit"].error <= WORST:
            found = later
    vars(result).update(found)
    numbers = result.fit.numbers
    result.natural, result.damping = math.exp(numbers[0]), math.exp(numbers[1])
    result.frequency = result.natural * math.sqrt(1 - result.damping ** 2)
    result.share, result.stiff, result.error = numbers[2], numbers[3], result.fit.error
    use = set(result.fit.use)
    result.pattern = pattern(result.points, sweep, [v if i in use else None for i, v in enumerate(result.fit.curve())])


def follow(base, samples, sweep, start, latest):
    """Lay the spring over the curve. latest: how wrong the start time may be."""
    springs = base["springs"]
    known, damping = springs[0][:2]
    # The head still swings a little from the move to the middle, and from the sudden start
    skip = min(1.5, max(0.3, 3.0 / (2 * math.pi * known * damping)))
    late, numbers = 0.0, None
    for _ in range(3):
        points, number = listen(samples, sweep, start + late)
        response = along(points, sweep, base["direction"])
        first = math.ceil(skip * BINS / HOP)
        use = [i for i in range(first, len(points)) if response.coverage[i] > 0.8]
        if len(use) < 40:
            raise ValueError("too few points")
        several = Several(Track(sweep, number), response.freq, response.value, use, springs[1:])
        fit = several.fit()
        if numbers is None:
            top = response.freq[max(use, key=lambda i: abs(response.value[i]))]
            tries = [fit.begin(f, d, latest) for f in [top] + [known * (0.80 + 0.06 * i) for i in range(8)]
                     for d in ((damping, 0.5 * damping, min(0.5, 2 * damping)) if f == top else (damping,))]
            for error, numbers in sorted((t for t in tries if t), key=lambda t: t[0])[:3]:
                fit.improve(numbers)
        else:
            fit.improve(numbers[:4] + [0.0])
        numbers = fit.numbers
        late += numbers[4]
        if abs(numbers[4]) < 0.0015:
            break
    return {"fit": several.leftover(fit), "response": response, "points": points, "first": first, "late": late}


def believe(base, result):
    """Decide. Return a reason why the result is unclear, or None. The numbers are in result.seen."""
    seen = result.seen
    if abs(result.late) > LATEST:       # this counts first. With a wrong time everything else looks wrong too
        return "The start time is wrong by %.2f s. Something else keeps the Pi busy" % abs(result.late)
    sideways = seen["across"] > max(1.0, 2 * seen["peak"])
    if seen["strength"] < WEAK and not sideways:
        return "The head hardly shakes. Check the sensor's screws, the belt and the motor's plug"
    if seen["pattern"] > TURNED or sideways:
        return "The sensor feels the shaking from another side than in the full calibration. Is it loose?"
    if not STRENGTH[0] <= seen["strength"] <= STRENGTH[1]:
        return "The head shakes %.1f times as much as in the full calibration. Is the sensor loose?" % seen["strength"]
    if seen["purity"] < PURE:
        return "Something rattles. Check the sensor's screws, the cable and the belts"
    if seen["error"] > WORST:
        return "The shaking looks different than in the full calibration. Something may be loose"
    if not SHARE[0] <= seen["share"] <= SHARE[1] or abs(seen["stiff"]) > STIFF:
        return "The shaking does not fit the full calibration"
    if not DAMPING[0] <= result.damping <= DAMPING[1]:
        return "The damping is not believable"
    if seen["covered"] < COVERED:
        return "Too many samples are missing. Something else keeps the Pi busy"
    if abs(result.frequency / base["frequency"] - 1.0) > CHANGED:
        return "The ringing moved a lot, from %.0f to %.0f Hz" % (base["frequency"], result.frequency)
    return None


def check(base, samples, sweep, start, gravity, noise):
    """Everything for one quick check. gravity, noise: from rest(), measured just before. Return a Verdict."""
    result = Verdict()
    _check(result, base, samples, sweep, start, gravity, noise)
    if result.verdict == "unclear":
        result.again = result.again and simple(base)
        if result.again:
            result.note += " " + AGAIN
    return result


def _check(result, base, samples, sweep, start, gravity, noise):
    problem = samples.problem()
    if problem:
        result.note, result.again = problem[0].upper() + problem[1:] + ".", False
        return
    result.seen["gravity"] = angle(gravity, base["gravity"])
    if result.seen["gravity"] > TILTED:
        result.note = "The sensor sits differently than in the full calibration."
        return
    if any(0 <= t - start <= sweep.duration and max(abs(a), abs(b), abs(c)) >= adxl345.CLIPPED
           for t, a, b, c in zip(samples.time, samples.x, samples.y, samples.z)):
        result.note = "The shaking was stronger than the sensor can measure."
        return
    try:
        measure(result, base, samples, sweep, start)
    except (ValueError, ZeroDivisionError, OverflowError):
        result.note, result.again = "Too many samples are missing, or they make no sense.", False
        return

    response, use, axis = result.response, result.fit.use, base["direction"]
    peak = max(response.size[i] for i in use)
    top = [i for i in use if response.size[i] > 0.7 * peak]
    # Fans shake too. That was measured before, and is not the head's fault
    fans = sum(noise[i][j] * axis[i] * axis[j] for i in range(3) for j in range(3))
    pure = []
    for i in top:
        mine = (response.size[i] * sweep.drive(response.freq[i])) ** 2 / 2
        pure.append(mine / max(mine, mine / max(response.purity[i], 1e-6) - fans))
    # Data must not be missing where the ringing is: a third of the height is enough to see the whole peak
    wide = max(0.06, 2 * result.damping) * result.frequency
    near = [i for i in range(result.first, len(response.freq)) if abs(response.freq[i] - result.frequency) < wide]
    covered = min([response.coverage[i] for i in near] + [len(use) / (len(response.freq) - result.first)])
    size = lambda v: math.sqrt(sum(a * a for a in v))
    ratio = result.share / base["springs"][0][2]
    result.seen.update(
        error=result.fit.error, share=ratio, stiff=result.stiff - base["stiff"],
        pattern=angle(result.pattern, base["pattern"]), strength=ratio * size(result.pattern) / size(base["pattern"]),
        purity=sorted(pure)[len(pure) // 2], covered=covered, late=result.late,
        peak=peak, across=max(response.across[i] for i in use))
    reason = believe(base, result)
    if reason:
        result.note = reason + ("" if reason.endswith("?") else ".")
        result.again = "Pi busy" not in reason      # then the numbers belong to the Pi, not to the printer
    else:
        result.verdict = "same" if abs(result.frequency / base["frequency"] - 1.0) <= SAME else "changed"
