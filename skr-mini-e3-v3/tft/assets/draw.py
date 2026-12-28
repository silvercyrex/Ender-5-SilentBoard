"""The drawing tools of make_ui.py: line icons that are sharp at their size, and pictures of several colours.

A picture (art.py) is drawn from back to front. Out of it come as few layers as possible. Each layer is a mask with 16 steps in one
colour of the theme, so the same picture fits the dark and the light theme and every colour of filament."""
import math, os, re
from PIL import Image, ImageChops, ImageDraw, ImageFont

Q = 8                                                     # everything is drawn 8 times as large and then made small
HERE = os.path.dirname(os.path.abspath(__file__))

def flatten(d):
    """SVG path to lists of points"""
    tok = re.findall(r'[A-Za-z]|[-+]?(?:\d*\.\d+|\d+\.?)', d); i = 0; cmd = ''; x = y = sx = sy = 0; lines = []; cur = []; last = None
    def num():
        nonlocal i; i += 1; return float(tok[i - 1])
    while i < len(tok):
        if tok[i].isalpha(): cmd = tok[i]; i += 1
        c, rel = cmd.upper(), cmd.islower()
        if c == 'Z': cur.append((sx, sy)); x, y = sx, sy; last = None; continue
        ox, oy = (x, y) if rel else (0, 0)
        if c == 'M':
            x, y = ox + num(), oy + num(); sx, sy = x, y; cur = [(x, y)]; lines.append(cur); cmd = 'l' if rel else 'L'
        elif c == 'L': x, y = ox + num(), oy + num(); cur.append((x, y))
        elif c == 'H': x = ox + num(); cur.append((x, y))
        elif c == 'V': y = oy + num(); cur.append((x, y))
        elif c in 'CS':
            if c == 'C': x1, y1 = ox + num(), oy + num()
            else: x1, y1 = (2 * x - last[0], 2 * y - last[1]) if last else (x, y)
            x2, y2, x3, y3 = ox + num(), oy + num(), ox + num(), oy + num()
            for k in range(1, 25):
                t = k / 24; u = 1 - t
                cur.append((u**3 * x + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t**3 * x3, u**3 * y + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t**3 * y3))
            x, y, last = x3, y3, (x2, y2); continue
        elif c == 'A':
            rx, ry, rot = num(), num(), num()
            large, sweep = num(), num(); ex, ey = ox + num(), oy + num()
            dx, dy = (x - ex) / 2, (y - ey) / 2; k = dx * dx / rx / rx + dy * dy / ry / ry
            if k > 1: rx *= math.sqrt(k); ry *= math.sqrt(k)
            q = max(0, (rx * rx * ry * ry - rx * rx * dy * dy - ry * ry * dx * dx) / (rx * rx * dy * dy + ry * ry * dx * dx))
            s = (-1 if large == sweep else 1) * math.sqrt(q); cx, cy = s * rx * dy / ry, -s * ry * dx / rx
            a0 = math.atan2((dy - cy) / ry, (dx - cx) / rx); a1 = math.atan2((-dy - cy) / ry, (-dx - cx) / rx); da = a1 - a0
            if sweep and da < 0: da += 2 * math.pi
            if not sweep and da > 0: da -= 2 * math.pi
            mx, my = cx + (x + ex) / 2, cy + (y + ey) / 2; n = max(4, int(abs(da) * max(rx, ry) * 1.5) + 2)
            for k in range(1, n + 1): cur.append((mx + rx * math.cos(a0 + da * k / n), my + ry * math.sin(a0 + da * k / n)))
            x, y = ex, ey
        last = None
    return lines

# ---------------------------------------------------------------- line icons
# size: (pixels of the field of 24, width of the line). In 24 and 28 a line lies on both sides of a pixel border, 2 pixels are full.
# 32 and 38 get an odd field, so the middle is the middle of a pixel and 3 pixels are full
HINT = {24: (24, 2.2), 28: (28, 2.5), 32: (31, 3.0), 38: (37, 3.4)}

def fit(points, axis, k):
    """Moves the straight lines onto the pixels, and everything between them along. Both sides of the middle in the same way"""
    keys = set()
    for l in points:
        for a, b in zip(l, l[1:]):
            if abs(a[axis] - b[axis]) < 1e-6 and abs(a[1 - axis] - b[1 - axis]) >= 1.9: keys.add(round(a[axis], 3))
    mid = 12 * k; out = {}
    for v in sorted(keys):
        d = v * k - mid; r = math.floor(abs(d) + .5); out[v] = mid + math.copysign(r, d)   # the middle itself is on the grid
    ks = sorted(out)
    def f(v):
        if not ks: return v * k
        if v <= ks[0]: return out[ks[0]] + (v - ks[0]) * k
        if v >= ks[-1]: return out[ks[-1]] + (v - ks[-1]) * k
        for a, b in zip(ks, ks[1:]):
            if a <= v <= b: return out[a] + (v - a) / (b - a) * (out[b] - out[a])
    return f

def icon(path, size, w=None):
    """path: SVG lines in a field of 24. What stands behind | lies over the rest with a gap around it"""
    path, _, over = path.partition('|'); lines = flatten(path)
    if size in HINT and w is None:
        px, w = HINT[size]; k = px / 24; fx, fy = fit(lines, 0, k), fit(lines, 1, k); r = w / 2
    else: k = size / 24; r = (w or (1.9 if size > 100 else 2.2)) * k / 2; fx = fy = lambda v: v * k
    m = bytearray(size * size)
    def draw(lines, r, value):
        for l in lines:
            for a, b in zip(l, l[1:]):
                x0, y0, x1, y1 = fx(a[0]), fy(a[1]), fx(b[0]), fy(b[1]); dx, dy = x1 - x0, y1 - y0; n = dx * dx + dy * dy or 1e-9
                for y in range(max(0, int(min(y0, y1) - r - 1)), min(size, int(max(y0, y1) + r + 2))):
                    for x in range(max(0, int(min(x0, x1) - r - 1)), min(size, int(max(x0, x1) + r + 2))):
                        px, py = x + .5, y + .5; t = min(1, max(0, ((px - x0) * dx + (py - y0) * dy) / n))
                        c = min(1, r + .5 - math.hypot(px - x0 - t * dx, py - y0 - t * dy)); i = y * size + x
                        if c > 0: m[i] = max(m[i], round(c * 255)) if value else min(m[i], round((1 - c) * 255))
    draw(lines, r, True)
    if over: draw(flatten(over), r + 1.4 * k, False); draw(flatten(over), r, True)
    return Image.frombytes('L', (size, size), bytes(m))

# ---------------------------------------------------------------- pictures
def shade(c, n):
    """n below 0: darker, above 0: lighter, in 1/32. The colours for it are the same in both themes"""
    return (c, 'INK', -n) if n < 0 else (c, 'WHITE', n) if n else c

def tint(c): return c if isinstance(c, tuple) else (c, c, 0)

class Pic:
    def __init__(s, w, h): s.w, s.h = w, h; s.layers = []; s.k, s.dx, s.dy = 1, 0, 0

    def at(s, dx=0, dy=0, k=1):
        """everything after it is moved and k times as large"""
        s.dx, s.dy, s.k = dx, dy, k; return s

    def _p(s, pts): return [((x * s.k + s.dx) * Q, (y * s.k + s.dy) * Q) for x, y in pts]
    def _new(s): im = Image.new('L', (s.w * Q, s.h * Q), 0); return im, ImageDraw.Draw(im)
    def _small(s, im): return im.resize((s.w, s.h), Image.BOX).point(lambda v: v if v > 8 else 0)

    def _put(s, colour, big):
        """into the last layer of the same colour if nothing lies between, else a new layer"""
        colour = tint(colour); low = s._small(big); i = len(s.layers) - 1
        while i >= 0:
            c, b, l = s.layers[i]
            if c == colour: b = ImageChops.lighter(b, big); s.layers[i] = (c, b, s._small(b)); return
            if ImageChops.multiply(l.point(lambda v: 255 if v else 0), low.point(lambda v: 255 if v else 0)).getbbox(): break
            i -= 1
        s.layers.append((colour, big, low))

    def cut(s, how, *a, **k):
        """takes a shape out of everything below, the page is seen through it"""
        n = s.layers; s.layers = []; getattr(s, how)('BG', *a, **k); hole = ImageChops.invert(s.layers[0][1]); s.layers = []
        for c, b, _ in n: b = ImageChops.multiply(b, hole); s.layers.append((c, b, s._small(b)))
        return s

    def poly(s, colour, pts, grow=0):
        """grow: so much larger on all sides, with round corners"""
        im, d = s._new(); p = s._p(pts); d.polygon(p, fill=255)
        im = ImageChops.darker(im, ImageChops.offset(im, -1, -1)); d = ImageDraw.Draw(im)   # Pillow paints one row and column too much
        if grow: s._stroke(d, p + p[:1], grow * 2 * Q)
        s._put(colour, im); return s

    def _bar(s, d, a, b, r):
        n = math.hypot(b[0] - a[0], b[1] - a[1])
        if n < .01: return
        r -= .5; nx, ny = (b[1] - a[1]) / n * r, (a[0] - b[0]) / n * r
        d.polygon([(round(x - .5 + i * nx, 3), round(y - .5 + i * ny, 3)) for (x, y), i in ((a, 1), (b, 1), (b, -1), (a, -1))], fill=255)

    def _stroke(s, d, p, w, ends=True):
        r = w / 2
        for a, b in zip(p, p[1:]): s._bar(d, a, b, r)
        for x, y in p if ends else p[1:-1]: d.ellipse((x - r, y - r, x + r - 1, y + r - 1), fill=255)

    def line(s, colour, path, w, flat=False):
        """path: SVG text or points. flat: square ends exactly at the end points"""
        im, d = s._new()
        for l in (flatten(path) if isinstance(path, str) else [path]): s._stroke(d, s._p(l), w * s.k * Q, not flat)
        s._put(colour, im); return s

    def box(s, colour, x, y, w, h, r=0, edge=None, ew=3):
        """edge: a border inside of the box, always ew pixels wide"""
        def one(c, i):
            im, d = s._new(); (a, b), (e, f) = s._p([(x, y), (x + w, y + h)])
            if s.k != 1: a, b, e, f = [round(v / Q) * Q for v in (a, b, e, f)]          # also a smaller part has sharp edges
            i *= Q; d.rounded_rectangle((a + i, b + i, e - i - 1, f - i - 1), max(0, r * s.k * Q - i), fill=255); s._put(c, im)
        if edge: one(edge, 0); one(colour, ew)
        else: one(colour, 0)
        return s

    def oval(s, colour, cx, cy, rx, ry=None):
        ry = rx if ry is None else ry; im, d = s._new(); (a, b), (e, f) = s._p([(cx - rx, cy - ry), (cx + rx, cy + ry)]); d.ellipse((a, b, e - 1, f - 1), fill=255); s._put(colour, im); return s

    def ring(s, colour, cx, cy, r, w):
        """r: middle of the line"""
        im, d = s._new()
        for q, v in ((r + w / 2, 255), (r - w / 2, 0)): (a, b), (e, f) = s._p([(cx - q, cy - q), (cx + q, cy + q)]); d.ellipse((a, b, e - 1, f - 1), fill=v)
        s._put(colour, im); return s

    def arrow(s, colour, x0, y0, x1, y1, w=5, head=9, both=False):
        """round line with a head of two strokes at the second point"""
        a = math.atan2(y1 - y0, x1 - x0); im, d = s._new(); s._stroke(d, s._p([(x0, y0), (x1, y1)]), w * s.k * Q)
        for x, y, t in ((x1, y1, a),) + (((x0, y0, a + math.pi),) if both else ()):
            s._stroke(d, s._p([(x - head * math.sqrt(2) * math.cos(t - math.pi / 4), y - head * math.sqrt(2) * math.sin(t - math.pi / 4)), (x, y), (x - head * math.sqrt(2) * math.cos(t + math.pi / 4), y - head * math.sqrt(2) * math.sin(t + math.pi / 4))]), w * s.k * Q)
        s._put(colour, im); return s

    def text(s, colour, x, base, t, size, anchor='ls'):
        im, d = s._new(); (a, b), = s._p([(x, base)]); d.text((a, b), t, font=ImageFont.truetype(HERE + '/fonts/Barlow-SemiBold.ttf', size * s.k * Q), fill=255, anchor=anchor); s._put(colour, im); return s

    def done(s):
        """[(colour, x, y, mask)], cut to what is there"""
        out = []
        for c, _, l in s.layers:
            b = l.getbbox()
            if b: out.append((c, b[0], b[1], l.crop(b)))
        return out

class Space:
    """Looks at things in space from the front right and from above, without perspective. x right, y to the back, z up"""
    def __init__(s, pic, az, el, k, x, y):
        a, e = math.radians(az), math.radians(el); s.pic, s.k, s.x, s.y = pic, k, x, y
        s.right = (math.cos(a), math.sin(a), 0); s.up = (-math.sin(a) * math.sin(e), math.cos(a) * math.sin(e), math.cos(e))
    def p(s, *v): d = lambda w: sum(a * b for a, b in zip(v, w)); return s.x + s.k * d(s.right), s.y - s.k * d(s.up)
    def face(s, colour, *pts, grow=.35): s.pic.poly(colour, [s.p(*v) for v in pts], grow)
    def box(s, colour, x0, y0, z0, x1, y1, z1, top=5, front=0, side=-9):
        s.face(shade(colour, side), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1))
        s.face(shade(colour, front), (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1))
        s.face(shade(colour, top), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1))

def tiles(m, x=0, y=0):
    """Cuts a mask into pieces: full areas (None instead of a mask, the program fills them) and what is left, without the empty parts.
    That is much less to store and to read"""
    b = m.getbbox()
    if not b: return []
    m = m.crop(b); x += b[0]; y += b[1]; w, h = m.size; px = [(v * 15 + 127) // 255 for v in m.tobytes()]; best = (0,)
    if not any(px): return []
    # the largest rectangle that is full everywhere
    high = [0] * w
    for j in range(h):
        for i in range(w): high[i] = high[i] + 1 if px[j * w + i] == 15 else 0
        stack = []
        for i in range(w + 1):
            v = high[i] if i < w else 0; s = i
            while stack and stack[-1][1] >= v:
                s, t = stack.pop()
                if t * (i - s) > best[0]: best = (t * (i - s), s, j - t + 1, i - s, t)
            stack.append((s, v))
    if best[0] >= 1500:
        _, i, j, a, c = best; out = [(x + i, y + j, a, c, None)]
        for q in ((0, 0, w, j), (0, j + c, w, h), (0, j, i, j + c), (i + a, j, w, j + c)):
            if q[2] > q[0] and q[3] > q[1]: out += tiles(m.crop(q), x + q[0], y + q[1])
        return out
    # a wide empty stripe: cut there. Smaller ones would only make the list in the program longer
    rows = [any(px[j * w:(j + 1) * w]) for j in range(h)]; cols = [any(px[i::w]) for i in range(w)]
    for full, n in ((rows, h), (cols, w)):
        i = 0
        while i < n:
            k = i
            while k < n and not full[k]: k += 1
            if k - i >= 14: return (tiles(m.crop((0, 0, w, i)), x, y) + tiles(m.crop((0, k, w, h)), x, y + k)) if full is rows else (tiles(m.crop((0, 0, i, h)), x, y) + tiles(m.crop((k, 0, w, h)), x + k, y))
            i = k + 1
    return [(x, y, w, h, m)]
