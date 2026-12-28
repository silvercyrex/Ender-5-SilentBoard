"""The slicer's picture of a model becomes a small picture with 15 colours for the touch screen.

  make(png, size)     the bytes for the screen, as docs/PROTOCOL.md describes them. size: "S" or "L"
  Source(png)         the same in two steps, if both sizes are wanted
  unpack(data)        what the screen does with them, for the tests

A picture in a file comes from outside, and the service runs as root. So it is read here in plain Python and not by a
C library, with limits for everything. Whatever is wrong with it: ValueError.
"""

import struct
import zlib

BOXES = {"S": (112, 96), "L": (176, 150)}   # the largest width and height
MAX_SIDE, MAX_PNG = 600, 400000             # points, bytes
COLOURS = 15                # and number 0, which is transparent
MANY = 1500                 # different colours. With more of them it would take too long on a Pi
RUNS, FLAT = 1, 2           # the two ways to pack
EMPTY = 24                  # alpha up to here does not count as a part of the model


def make(png, size):
    return Source(png).make(size)


class Source:
    """The picture of one file."""

    def __init__(self, png):
        try:
            self.image = _read_png(png)
        except (struct.error, zlib.error, IndexError) as err:
            raise ValueError("damaged png") from err
        self.part = _used_part(*self.image)

    def make(self, size):
        width, height, pixels = _fit(self.image[2], self.part, BOXES[size])
        return _pack(width, height, *_to_palette(pixels))


# -- PNG -----------------------------------------------------------------------

def _read_png(data):
    """Return (width, height, rows of RGBA). Only what slicers write: 8 bit, RGB or RGBA, not interlaced."""
    if data[:8] != b"\x89PNG\r\n\x1a\n" or len(data) > MAX_PNG:
        raise ValueError("no png, or too large")
    pos, packed, head = 8, bytearray(), None
    while pos + 12 <= len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if len(body) != length:
            raise ValueError("cut off")
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            packed += body
        elif kind == b"IEND":
            break
        pos += 12 + length
    if not head:
        raise ValueError("no size")
    width, height, depth, colour, _, _, laced = head
    if not (0 < width <= MAX_SIDE and 0 < height <= MAX_SIDE) or depth != 8 or colour not in (2, 6) or laced:
        raise ValueError("unusual png")
    step = 4 if colour == 6 else 3
    stride = width * step
    want = (stride + 1) * height
    raw = zlib.decompressobj().decompress(bytes(packed), want)      # never more than this
    if len(raw) != want:
        raise ValueError("wrong length")

    rows, above = [], bytearray(stride)
    for start in range(0, want, stride + 1):
        above = _unfilter(raw[start], bytearray(raw[start + 1:start + 1 + stride]), above, step)
        rows.append(above)
    if step == 3:
        rows = [bytearray(b"".join(bytes(row[i:i + 3]) + b"\xff" for i in range(0, stride, 3))) for row in rows]
    return width, height, rows


def _unfilter(kind, line, above, step):
    """PNG stores each row as the difference to its neighbours, in one of five ways."""
    if kind == 1:
        for i in range(step, len(line)):
            line[i] = (line[i] + line[i - step]) & 255
    elif kind == 2:
        line = bytearray([(a + b) & 255 for a, b in zip(line, above)])
    elif kind == 3:
        for i in range(len(line)):
            line[i] = (line[i] + (((line[i - step] if i >= step else 0) + above[i]) >> 1)) & 255
    elif kind == 4:
        for i in range(len(line)):
            a, b, c = (line[i - step], above[i], above[i - step]) if i >= step else (0, above[i], 0)
            pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
            line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
    elif kind:
        raise ValueError("bad filter")
    return line


# -- size ----------------------------------------------------------------------

def _used_part(width, height, rows):
    """Without the empty border: (left, right, top, bottom). So the height of the picture is that of the model."""
    used = [y for y, row in enumerate(rows) if max(row[3::4]) > EMPTY]
    if not used:
        raise ValueError("empty picture")
    top, bottom = used[0], used[-1] + 1
    columns = [x for x in range(width) if any(row[x * 4 + 3] > EMPTY for row in rows[top:bottom])]
    return columns[0], columns[-1] + 1, top, bottom


def _shares(count, first, last):
    """For each of count new points: which old ones it covers, and how much of it each of them gets."""
    step = (last - first) / count
    for i in range(count):
        a, b = first + i * step, first + (i + 1) * step
        yield [(n, (min(n + 1, b) - max(n, a)) / step) for n in range(int(a), min(last, int(b - 1e-9) + 1))]


def _fit(rows, part, box):
    """Shrink the part to the box. Return (width, height, rows of [red, green, blue, alpha])."""
    left, right, top, bottom = part
    scale = min(1.0, box[0] / (right - left), box[1] / (bottom - top))      # never larger: that looks blurred
    width, height = max(1, round((right - left) * scale)), max(1, round((bottom - top) * scale))
    across = list(_shares(width, left, right))
    small = {y: [[sum(rows[y][n * 4 + c] * share for n, share in point) for point in across] for c in range(4)]
             for y in range(top, bottom)}
    return width, height, [[[sum(small[n][c][x] * share for n, share in line) for c in range(4)]
                            for x in range(width)] for line in _shares(height, top, bottom)]


# -- colours -------------------------------------------------------------------

def _keys(pixels, mask):
    """The colour of each point, a little coarser. None: transparent.

    OrcaSlicer's colours are already multiplied with alpha. Without dividing it out again the edge would be dark on a
    light page. Rounding comes first: 147.9999 and 148 are one colour, else a flat area gets a pattern of dots.
    """
    for line in pixels:
        for red, green, blue, alpha in line:
            if alpha < 20:
                yield None
                continue
            key = tuple(min(255, int(v * 255 / alpha + .5)) & mask for v in (red, green, blue))
            yield key + (255 if alpha > 235 else int(alpha + .5) & 0xE0,)


def _to_palette(pixels):
    """Return (palette of (red, green, blue, alpha), number of the colour for each point). Number 0 is transparent."""
    for mask in (0xFC, 0xF8, 0xF0, 0xE0):
        keys, counts = list(_keys(pixels, mask)), {}
        for key in keys:
            if key:
                counts[key] = counts.get(key, 0) + 1
        if len(counts) <= MANY:
            break
    if not counts:
        raise ValueError("empty picture")

    def mean(group):
        n = sum(counts[k] for k in group)
        return tuple(round(sum(k[c] * counts[k] for k in group) / n) for c in range(4))

    palette = [mean(group) for group in _groups(counts)]
    for _ in range(4):                      # move each colour to the middle of what is nearest to it
        groups = [[] for _ in palette]
        for key in counts:
            groups[_nearest(palette, key)].append(key)
        palette = [mean(group) for group in groups if group]
    palette.sort(key=lambda p: (p[3], sum(p[:3])))
    number = {key: _nearest(palette, key) + 1 for key in counts}
    return palette, [number[key] if key else 0 for key in keys]


def _groups(counts):
    """Cut the colours in two at their middle, again and again, always where they differ most."""
    groups = [list(counts)]
    while len(groups) < COLOURS:
        best = None
        for group in groups:
            for c in range(4) if len(group) > 1 else ():
                values = [key[c] for key in group]
                score = (max(values) - min(values)) * sum(counts[key] for key in group) ** 0.5
                if best is None or score > best[0]:
                    best = score, group, c
        if best is None:
            break
        _, group, c = best
        groups.remove(group)
        group.sort(key=lambda key: key[c])
        half, count = sum(counts[key] for key in group) / 2, 0
        for cut, key in enumerate(group[:-1], 1):
            count += counts[key]
            if count >= half:
                break
        groups += [group[:cut], group[cut:]]
    return groups


def _nearest(palette, key):
    r, g, b, a = key
    return min(range(len(palette)), key=lambda i: (palette[i][0] - r) ** 2 + (palette[i][1] - g) ** 2
               + (palette[i][2] - b) ** 2 + 2 * (palette[i][3] - a) ** 2)


# -- the bytes for the screen --------------------------------------------------

def _pack(width, height, palette, numbers):
    head = bytes((width, height, len(palette))) + b"".join(
        struct.pack(">HB", (r >> 3) << 11 | (g >> 2) << 5 | b >> 3, a) for r, g, b, a in palette)
    runs, i = bytearray(), 0
    while i < len(numbers):
        count = 1
        while i + count < len(numbers) and numbers[i + count] == numbers[i] and count < 271:
            count += 1
        if count < 16:
            runs.append(numbers[i] << 4 | count - 1)
        else:
            runs += bytes((numbers[i] << 4 | 15, count - 16))
        i += count
    if len(runs) <= (len(numbers) + 1) // 2:
        return bytes([RUNS]) + head + runs
    pairs = numbers + [0]
    return bytes([FLAT]) + head + bytes(pairs[i] << 4 | pairs[i + 1] for i in range(0, len(numbers), 2))


def unpack(data):
    """Return (width, height, palette of (RGB565, alpha), number of the colour for each point)."""
    kind, width, height, count = data[:4]
    start = 4 + 3 * count
    palette = [struct.unpack(">HB", data[i:i + 3]) for i in range(4, start, 3)]
    numbers, i = [], start
    while i < len(data):
        value, low = data[i] >> 4, data[i] & 15
        i += 1
        if kind == FLAT:
            numbers += [value, low]
        else:
            if low == 15:
                low += data[i]
                i += 1
            numbers += [value] * (low + 1)
    if kind == FLAT:
        numbers = numbers[:width * height]
    if kind not in (RUNS, FLAT) or len(numbers) != width * height or max(numbers) > count:
        raise ValueError("not a picture")
    return width, height, palette, numbers
