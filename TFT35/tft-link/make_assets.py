# Makes TFT_Link_Assets.h (fonts, icons and corners, 4 bits per pixel). Needs Pillow and the two Barlow Semi Condensed fonts.
# usage: python make_assets.py <folder with the .ttf files> <output file>
import sys, math
from PIL import Image, ImageDraw, ImageFont
folder, out = sys.argv[1:3]
ASCII = ''.join(map(chr, range(32, 127)))
STATES = 'Printing Paused Heating Waiting Finished Busy Ready Stopped Cooling SD'
#        name        bold   size  tabular digits  characters
FONTS = [('Temp',    True,  46, True,  '0123456789-'),
         ('Percent', True,  26, True,  '0123456789'),
         ('Value',   True,  24, True,  '0123456789.-?%°'),
         ('Time',    True,  22, True,  '0123456789:ms '),
         ('Label',   True,  20, False, '0123456789-/ %XYZOffEnder-5'),
         ('State',   True,  19, False, STATES),
         ('Small',   False, 19, False, 'NozzleBedFanElapsed LeftSpeed'),
         ('Unit',    False, 24, False, '%'),
         ('Text',    False, 24, False, ASCII + '°')]
lines, total = [], 0
def q(m): return [round(v / 17) for v in m.tobytes()]
def pack(v, w, h):                                     # rows start on a byte
    b = []
    for y in range(h):
        r = v[y * w:(y + 1) * w] + [0] * (w & 1)
        b += [r[i] << 4 | r[i + 1] for i in range(0, len(r), 2)]
    return b
def array(name, b):
    global total
    total += len(b)
    lines.append('static const uint8_t %s[%d] = {' % (name, len(b)))
    for i in range(0, len(b), 24): lines.append('  ' + ','.join('0x%02X' % v for v in b[i:i + 24]) + ',')
    lines.append('};\n')
for name, bold, size, tab, chars in FONTS:
    f = ImageFont.truetype('%s/BarlowSemiCondensed-%s.ttf' % (folder, 'SemiBold' if bold else 'Medium'), size)
    cell = max(math.ceil(f.getlength(c)) for c in '0123456789')
    data, glyphs = [], []
    for c in sorted(set(chars)):
        adv = cell if tab and c.isdigit() else round(f.getlength(c))
        g = Image.new('L', (adv + 8, size * 2), 0)
        ImageDraw.Draw(g).text((4 + (adv - f.getlength(c)) / 2 if tab and c.isdigit() else 4, size + 4), c, font=f, fill=255, anchor='ls')
        g = g.point(lambda v: round(v / 17) * 17)
        box = g.getbbox() or (4, size + 4, 4, size + 4)
        m = g.crop(box); w, h = m.size
        glyphs.append('{%d,%d,%d,%d,%d,%d,%d}' % (ord(c), len(data), w, h, box[0] - 4, box[1] - size - 4, adv))
        if w: data += pack(q(m), w, h)
    array('data%s' % name, data)
    total += 10 * len(glyphs)
    lines.append('static const GLYPH glyphs%s[%d] = {' % (name, len(glyphs)))
    for i in range(0, len(glyphs), 8): lines.append('  ' + ','.join(glyphs[i:i + 8]) + ',')
    lines.append('};\n')
    lines.append('static const FONT font%s = {glyphs%s, data%s, %d};\n' % (name, name, name, len(glyphs)))
Q = 8
p = lambda *a: [v * Q for v in a]
def icon(k):
    m = Image.new('L', (26 * Q, 26 * Q), 0); d = ImageDraw.Draw(m)
    if k == 'Nozzle':
        d.rounded_rectangle(p(6, 2, 20, 8), Q * 1.5, fill=255); d.rectangle(p(8, 10, 18, 14), fill=255)
        d.polygon(p(5, 15.5, 21, 15.5, 15.5, 22, 10.5, 22), fill=255); d.rectangle(p(11.5, 22, 14.5, 24.5), fill=255)
    if k == 'Bed':
        d.rounded_rectangle(p(2, 20, 24, 23.5), Q * 1.5, fill=255)
        for cx in (7, 13, 19):
            for i in range(41):
                y = 3 + i * .35; a = (cx + 1.9 * math.sin((y - 3) / 14 * 2 * math.pi)) * Q, y * Q
                d.ellipse((a[0] - 1.15 * Q, a[1] - 1.15 * Q, a[0] + 1.15 * Q, a[1] + 1.15 * Q), fill=255)
    if k == 'Fan':
        for t in range(4):
            e = Image.new('L', m.size, 0); ImageDraw.Draw(e).ellipse(p(13, 8.2, 24.5, 15.2), fill=255)
            m.paste(255, (0, 0), e.rotate(-t * 90 + 12, center=(13 * Q, 13 * Q)))
        d.ellipse(p(9.6, 9.6, 16.4, 16.4), fill=0); d.ellipse(p(10.8, 10.8, 15.2, 15.2), fill=255)
    return m.resize((26, 26), Image.LANCZOS)
for k in ('Nozzle', 'Bed', 'Fan'): array('icon%s' % k, pack(q(icon(k)), 26, 26))
for w, h, r in ((60, 40, 8), (60, 14, 7), (60, 6, 3), (9, 9, 4)):   # upper left corners, r x r pixels
    m = Image.new('L', (w * 4, h * 4), 0); ImageDraw.Draw(m).rounded_rectangle((0, 0, w * 4 - 1, h * 4 - 1), r * 4, fill=255)
    v = q(m.resize((w, h), Image.LANCZOS))
    for y in range(h):                                             # all the rest must be solid and symmetric
        for x in range(w):
            cx, cy = min(x, w - 1 - x), min(y, h - 1 - y)
            assert v[y * w + x] == (v[cy * w + cx] if cx < r and cy < r else 15), (w, h, r, x, y, v[y * w + x])
    array('corner%d' % r, pack([v[y * w + x] for y in range(r) for x in range(r)], r, r))
open(out, 'w', newline='\n').write('// Made by make_assets.py. Font: Barlow Semi Condensed, Copyright 2017 The Barlow Project Authors, SIL Open Font License 1.1\n'
  '#pragma once\n\n' + '\n'.join(lines))
print('bytes in flash:', total)
