"""Makes the example prints of the approved drawings (plant pot, phone stand, door hook) as test pictures, in assets/models:
  <name>.png       300 x 300 with transparent ground, what OrcaSlicer writes for the Pi
  <name>-L.pic, <name>-S.pic   what the Pi sends (design PI section 7: large at most 176 x 150, small at most 112 x 96)
  <name>.qoi       176 x 176, what the screen reads on the stick
  <name>.gcode     the start of a file with this picture, as OrcaSlicer writes it
  python make_models.py <file picture.py that packs for the Pi>

Not needed for the firmware. The .pic files are only made if picture.py is given. The other files need nothing but Pillow."""
import base64, importlib.util, math, os, struct, sys
sys.dont_write_bytecode = True
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__)); OUT = HERE + '/models'
LIGHT = (-.55, -.45, .70); LIGHT = [c / math.sqrt(sum(c * c for c in LIGHT)) for c in LIGHT]
rgb = lambda h: tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))
mix = lambda a, b, t: tuple(x + (y - x) * t for x, y in zip(a, b))
dot = lambda a, b: sum(x * y for x, y in zip(a, b))

def normal(q):
    n = [0, 0, 0]
    for a, b in zip(q, q[1:] + q[:1]):
        n[0] += (a[1] - b[1]) * (a[2] + b[2]); n[1] += (a[2] - b[2]) * (a[0] + b[0]); n[2] += (a[0] - b[0]) * (a[1] + b[1])
    m = math.sqrt(dot(n, n)) or 1; return [c / m for c in n]

def pot():
    n = 14; ring = []; faces = []
    for k, (z, r) in enumerate([(0, .60), (.22, .69), (.48, .79), (.76, .89), (1.02, .97), (1.10, 1.0), (1.14, 1.10), (1.40, 1.13)]):
        t = math.pi / n * min(k, 5); ring.append([(r * math.cos(2 * math.pi * i / n + t), r * math.sin(2 * math.pi * i / n + t), z) for i in range(n)])
    for k in range(7):
        for i in range(n):
            a, b, c, d = ring[k][i], ring[k][(i + 1) % n], ring[k + 1][(i + 1) % n], ring[k + 1][i]
            faces += [([a, b, d], 0), ([b, c, d], 0)] if k < 5 else [([a, b, c, d], 0)]
    top = ring[-1]; inner = [(x * .87, y * .87, z) for x, y, z in top]; deep = [(x * .80, y * .80, z - .42) for x, y, z in top]
    for i in range(n): j = (i + 1) % n; faces += [([top[i], top[j], inner[j], inner[i]], 0), ([inner[i], inner[j], deep[j], deep[i]], .35)]
    return faces + [(deep, .55)]

def push(p, w):
    f, b = [(x, -w / 2, z) for x, z in p], [(x, w / 2, z) for x, z in p]; n = len(p)
    return [([f[(i + 1) % n], f[i], b[i], b[(i + 1) % n]], 0) for i in range(n)] + [(f, 0)]

def arc(r, a, b): return [(.05 + r * math.cos(math.radians(a + (b - a) * i / 12)), .62 + r * math.sin(math.radians(a + (b - a) * i / 12))) for i in range(13)]

THINGS = {
    'pot': ('Plant pot', '#6fd08c', 28, 22, pot()),
    'stand': ('Phone stand', '#ffa9b8', 30, 20, push([(-1.0, 0), (.95, 0), (.95, .16), (.10, .16), (.62, 1.42), (.44, 1.48), (-.18, .16), (-.62, .16), (-.62, .42), (-.80, .42), (-1.0, .30)], 1.15)),
    'hook': ('Door hook', '#e8eef0', 34, 18, push([(-.57, 1.75)] + arc(.62, 180, 372) + arc(.40, 372, 180) + [(-.35, 1.75)], .55))}

def render(size, colour, az, el, faces, Q=6):
    a, e = math.radians(az), math.radians(el); right = (math.cos(a), math.sin(a), 0); fwd = (-math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), -math.sin(e)); up = (-math.sin(a) * math.sin(e), math.cos(a) * math.sin(e), math.cos(e))
    dark, colour = rgb('#0b3a3a'), rgb(colour); dark = mix(colour, dark, .80); out = []
    for q, shade in faces:
        n = normal(q)
        if dot(n, fwd) >= -1e-6: continue
        l = max(0, dot(n, LIGHT)); c = mix(dark, colour, .42 + .58 * min(1, l * 1.35)); c = mix(c, (255, 255, 255), max(0, l - .74) * .9); c = mix(c, dark, shade)
        out.append((sum(dot(v, fwd) for v in q) / len(q), [(dot(v, right), -dot(v, up)) for v in q], tuple(round(v) for v in c)))
    out.sort(key=lambda f: (len(f[1]) > 4 and len(faces) < 60, -f[0]))      # the front plate hides everything behind it
    xs, ys = [x for f in out for x, _ in f[1]], [y for f in out for _, y in f[1]]; k = size * Q * .86 / max(max(xs) - min(xs), max(ys) - min(ys)); mx, my = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    im = Image.new('RGB', (size * Q,) * 2, colour); m = Image.new('L', im.size, 0); d, e = ImageDraw.Draw(im), ImageDraw.Draw(m)
    for _, p, c in out:
        p = [((x - mx) * k + size * Q / 2, (y - my) * k + size * Q / 2) for x, y in p]; d.polygon(p, fill=c, outline=c, width=2); e.polygon(p, fill=255)
    # like OrcaSlicer's own pictures: at the edge the colour is already multiplied with how much of the pixel is covered
    w = [Image.composite(ch, Image.new('L', im.size, 0), m).resize((size, size), Image.BOX) for ch in im.split()]
    return Image.merge('RGBA', w + [m.resize((size, size), Image.BOX)])

def qoi(im):
    w, h = im.size; px = list(zip(*[iter(im.tobytes())] * 4)); out = bytearray(b'qoif' + struct.pack('>IIBB', w, h, 4, 0)); seen = [(0, 0, 0, 0)] * 64; last = (0, 0, 0, 255); run = 0
    for i, p in enumerate(px):
        if p == last:
            run += 1
            if run == 62 or i == len(px) - 1: out.append(0xC0 | run - 1); run = 0
            continue
        if run: out.append(0xC0 | run - 1); run = 0
        r, g, b, a = p; n = (r * 3 + g * 5 + b * 7 + a * 11) % 64; s = lambda v: (v + 128) % 256 - 128
        if seen[n] == p: out.append(n)
        else:
            seen[n] = p; dr, dg, db = s(r - last[0]), s(g - last[1]), s(b - last[2])
            if a != last[3]: out += bytes((255,) + p)
            elif all(-2 <= v <= 1 for v in (dr, dg, db)): out.append(0x40 | dr + 2 << 4 | dg + 2 << 2 | db + 2)
            elif -32 <= dg <= 31 and -8 <= dr - dg <= 7 and -8 <= db - dg <= 7: out += bytes((0x80 | dg + 32, dr - dg + 8 << 4 | db - dg + 8))
            else: out += bytes((254, r, g, b))
        last = p
    return bytes(out + bytes(7) + b'\1')

if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); pack = None
    if len(sys.argv) > 1: spec = importlib.util.spec_from_file_location('picture', sys.argv[1]); pack = importlib.util.module_from_spec(spec); spec.loader.exec_module(pack)
    for name, (title, colour, az, el, faces) in THINGS.items():
        render(300, colour, az, el, faces).save('%s/%s.png' % (OUT, name), optimize=True)
        q = qoi(render(176, colour, az, el, faces)); open('%s/%s.qoi' % (OUT, name), 'wb').write(q); t = base64.b64encode(q).decode()
        with open('%s/%s.gcode' % (OUT, name), 'w', newline='\n') as f:
            f.write('; HEADER_BLOCK_START\n; generated by OrcaSlicer\n; total layer number: 148\n; HEADER_BLOCK_END\n\n; THUMBNAIL_BLOCK_START\n\n;\n; thumbnail_QOI begin 176x176 %d\n' % len(t))
            f.write(''.join('; %s\n' % t[i:i + 78] for i in range(0, len(t), 78)) + '; thumbnail_QOI end\n; THUMBNAIL_BLOCK_END\n\nM140 S60\nM104 S210\nG28\nG1 X60 Y60 Z0.2 F1800\n; filament_type = PLA\n')
        if pack:
            for s in 'SL': open('%s/%s-%s.pic' % (OUT, name, s), 'wb').write(pack.make(open('%s/%s.png' % (OUT, name), 'rb').read(), s))
        print(name, {f: os.path.getsize(OUT + '/' + f) for f in sorted(os.listdir(OUT)) if f.startswith(name)})
