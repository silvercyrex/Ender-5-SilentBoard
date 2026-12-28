#!/usr/bin/env python3
"""Makes TFT35/ui.bin (fonts, icons, help texts of the touch screen) and ui_assets.h, ui_art.inc,
ui_builtin.h, ui_corner.h for the firmware.

  python make_ui.py                      writes TFT35/ui.bin here and the headers to ../UI
  python make_ui.py <output folder>      writes everything there

Needs Pillow. The same input gives the same bytes. Everything is 4 bits per pixel (0 to 15 = how much of the colour),
rows start on a byte. The firmware adds the colour, so one icon works in every colour and theme."""
import os, re, struct, sys, zlib, math

sys.dont_write_bytecode = True
src = os.path.dirname(os.path.abspath(__file__))
out = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else src               # ui.bin
inc = out if len(sys.argv) > 1 else os.path.join(src, '..', 'UI')              # headers
sys.path[:0] = [src, os.path.join(src, '..', 'design')]
from PIL import Image, ImageDraw, ImageFont
import draw
from art import ART
from icons import ICON
from pages import ROWS

FORMAT = 1
os.makedirs(out, exist_ok=True)

# ---------------------------------------------------------------- what goes in
ASCII = [chr(c) for c in range(32, 127)]
WIDE = ASCII + [chr(c) for r in ((0xA1, 0x180), (0x1E00, 0x1F00)) for c in range(*r)] + list('–—‘’‚“”„•…€™−✓') + ['\ufffd']
SOME = ASCII + list('°µ×²³±–—’“”…−\ufffd')
DIGITS = list('0123456789 .:,-−+%°/')
#        id        weight size characters
FONTS = [('SMALL',   500, 20, WIDE), ('SMALL_B', 600, 20, WIDE),
         ('BODY',    500, 22, WIDE), ('BODY_B',  600, 22, WIDE),
         ('BIG',     500, 24, WIDE), ('BIG_B',   600, 24, WIDE),   # BIG_B: buttons
         ('TITLE',   600, 27, WIDE), ('VALUE',   700, 28, SOME),
         ('H2',      700, 34, SOME), ('H1',      700, 42, SOME),
         ('NUM',     700, 62, DIGITS), ('HUGE',  700, 88, DIGITS), ('GIANT', 700, 104, DIGITS)]
SIZES = (24, 28, 32, 38)
MORE_SIZES = [('warn', 56), ('wifi', 132), ('spool', 48), ('wifi_off', 132)]
BUILTIN = 22

# ---------------------------------------------------------------- fonts
FILES = {500: 'Barlow-Medium.ttf', 600: 'Barlow-SemiBold.ttf', 700: 'Barlow-Bold.ttf'}
fake_bold = not os.path.exists(os.path.join(src, 'fonts', FILES[700]))
if fake_bold: print('note: fonts/Barlow-Bold.ttf is missing, the bold sizes are made from SemiBold with a thin outline')
Q = 8

def font_file(weight): return os.path.join(src, 'fonts', FILES[600 if weight == 700 and fake_bold else weight])

_cmap = {}
def tables(path):
    if path not in _cmap:
        d = open(path, 'rb').read(); t = {}
        for i in range(struct.unpack('>H', d[4:6])[0]):
            tag, _, o, n = struct.unpack('>4sLLL', d[12 + 16 * i:28 + 16 * i]); t[tag.decode()] = d[o:o + n]
        cm = {}; c = t['cmap']
        for i in range(struct.unpack('>H', c[2:4])[0]):
            s = c[struct.unpack('>L', c[8 + 8 * i:12 + 8 * i])[0]:]
            if struct.unpack('>H', s[:2])[0] != 4: continue
            n = struct.unpack('>H', s[6:8])[0] // 2
            a = lambda k, f='H': struct.unpack('>%d%s' % (n, f), s[k:k + 2 * n])
            end, start, delta, ro = a(14), a(16 + 2 * n), a(16 + 4 * n), a(16 + 6 * n)
            for j in range(n):
                for cp in range(start[j], end[j] + 1):
                    if ro[j] == 0: g = (cp + delta[j]) & 0xFFFF
                    else:
                        p = 16 + 6 * n + 2 * j + ro[j] + 2 * (cp - start[j]); g = struct.unpack('>H', s[p:p + 2])[0]
                        if g: g = (g + delta[j]) & 0xFFFF
                    if g and cp != 0xFFFF: cm[cp] = g
        nh = struct.unpack('>H', t['hhea'][34:36])[0]
        adv = lambda g: struct.unpack('>H', t['hmtx'][4 * min(g, nh - 1):4 * min(g, nh - 1) + 2])[0]
        _cmap[path] = t, cm, adv
    return _cmap[path]

def kerning(path):
    """{(left character, right character): units}, ASCII only, from GPOS pair adjustment"""
    t, cm, _ = tables(path); g = t['GPOS']; u = lambda o: struct.unpack('>H', g[o:o + 2])[0]; s16 = lambda o: struct.unpack('>h', g[o:o + 2])[0]
    fl, ll = u(6), u(8)
    look = {u(fl + 2 + 6 * i + 4) + 0 * 1 + fl for i in range(u(fl)) if g[fl + 2 + 6 * i:fl + 6 + 6 * i] == b'kern'}
    idx = sorted({u(f + 4 + 2 * k) for f in look for k in range(u(f + 2))})
    chars = {cm[ord(c)]: c for c in ASCII if ord(c) in cm}; pairs = {}
    def cover(o):
        if u(o) == 1: return {u(o + 4 + 2 * i): i for i in range(u(o + 2))}
        r = {}
        for i in range(u(o + 2)):
            a, b, k = u(o + 4 + 6 * i), u(o + 6 + 6 * i), u(o + 8 + 6 * i)
            for x in range(a, b + 1): r[x] = k + x - a
        return r
    def classes(o):
        r = {}
        if u(o) == 1:
            for i in range(u(o + 4)): r[u(o + 2) + i] = u(o + 6 + 2 * i)
        else:
            for i in range(u(o + 2)):
                for x in range(u(o + 4 + 6 * i), u(o + 6 + 6 * i) + 1): r[x] = u(o + 8 + 6 * i)
        return r
    for li in idx:
        lo = ll + u(ll + 2 + 2 * li)
        for si in range(u(lo + 4)):
            so = lo + u(lo + 6 + 2 * si); typ = u(lo)
            if typ == 9: typ = u(so + 2); so += struct.unpack('>L', g[so + 4:so + 8])[0]
            if typ != 2: continue
            cov = cover(so + u(so + 2)); v1, v2 = u(so + 4), u(so + 6); n1, n2 = bin(v1).count('1'), bin(v2).count('1')
            xadv = bin(v1 & 3).count('1') if v1 & 4 else None
            if u(so) == 1:
                for gl, ci in cov.items():
                    if gl not in chars: continue
                    ps = so + u(so + 10 + 2 * ci)
                    for k in range(u(ps)):
                        r = ps + 2 + k * 2 * (1 + n1 + n2)
                        if u(r) in chars and xadv is not None: pairs.setdefault((chars[gl], chars[u(r)]), s16(r + 2 + 2 * xadv))
            else:
                c1, c2 = classes(so + u(so + 8)), classes(so + u(so + 10)); m2 = u(so + 14)
                for gl in cov:
                    if gl not in chars: continue
                    for gr, cr in chars.items():
                        r = so + 16 + 2 * (n1 + n2) * (c1.get(gl, 0) * m2 + c2.get(gr, 0))
                        if xadv is not None: pairs.setdefault((chars[gl], cr), s16(r + 2 * xadv))
    return {k: v for k, v in pairs.items() if v}

def pack(m, bits=4):
    w, h = m.size; px = m.tobytes(); top = (1 << bits) - 1; b = bytearray()
    for y in range(h):
        r = [(v * top + 127) // 255 for v in px[y * w:(y + 1) * w]]
        per = 8 // bits; r += [0] * (-len(r) % per)
        for i in range(0, len(r), per):
            v = 0
            for k in range(per): v = v << bits | r[i + k]
            b.append(v)
    return bytes(b)

def glyph(ch, weight, size):
    """mask, left, top (from the baseline, up is negative), advance in 1/16 pixel"""
    path = font_file(weight); _, cm, adv = tables(path)
    if ch == '\ufffd':                                           # the box for a character that the font does not have
        w, h = round(size * .46), round(size * .70); k = max(1, round(size / 13)); m = Image.new('L', (w, h), 255)
        ImageDraw.Draw(m).rectangle((k, k, w - 1 - k, h - 1 - k), fill=0); return m, max(1, round(size * .06)), -h, round((w + size * .12) * 16)
    if ord(ch) not in cm: return None
    f = ImageFont.truetype(path, size * Q); bold = size * Q * .0125 if weight == 700 and fake_bold else 0
    a = (adv(cm[ord(ch)]) * size / 1000 + (2 * bold / Q * .55)) * 16
    pad = 4; W, H = size * 3, size * 2; im = Image.new('L', (W * Q, H * Q), 0); base = round(size * 1.35)
    ImageDraw.Draw(im).text((pad * Q + bold * .55, base * Q), ch, font=f, fill=255, anchor='ls', stroke_width=bold)
    im = im.resize((W, H), Image.BOX)
    im = im.point(lambda v: 0 if v < 9 else round(255 * (v / 255) ** .78)); box = im.getbbox()  # a little stronger: thin light strokes look pale on the screen
    if not box: return Image.new('L', (0, 0)), 0, 0, round(a)
    return im.crop(box), box[0] - pad, box[1] - base, round(a)

# ---------------------------------------------------------------- masks of one colour that belong to one page
def shape(w, h, *polys):
    im = Image.new('L', (w * Q, h * Q), 0)
    for v, p in polys: ImageDraw.Draw(im).polygon([(x * Q, y * Q) for x, y in p], fill=v)
    return im.resize((w, h), Image.BOX)

def smooth(w, h, f): p = draw.Pic(w, h); f(p); return p.done()[0][3] if p.done()[0][3].size == (w, h) else full(p)
def full(p): m = Image.new('L', (p.w, p.h), 0); c, x, y, l = p.done()[0]; m.paste(l, (x, y)); return m
def knob(p):  # a bed screw from above
    p.oval('TEXT', 17, 17, 14)
    for i in range(8): p.oval('TEXT', 17 + 13.2 * math.cos(math.pi * i / 4), 17 + 13.2 * math.sin(math.pi * i / 4), 3.6)
    p.cut('ring', 17, 17, 8.5, 2); p.cut('line', [(13, 17), (21, 17)], 2.4)
MASKS = {  # The order is the order in the file
    'PLATE_206': shape(198, 28, (255, [(0, 28), (28.8, 0), (168.8, 0), (197.7, 28)])),
    'NOZZLE_MARK': shape(26, 36, (255, [(13, 36), (7, 27), (0, 27), (0, 12), (26, 12), (26, 27), (19, 27)]), (255, [(3, 0), (23, 0), (23, 9), (3, 9)])),
    'SHADOW_160': smooth(160, 22, lambda p: p.oval('TEXT', 80, 11, 80, 11)),                       # under the model on the yellow card, UI_MIX(C_SUN, C_INK, 6)
    'PAUSE_BARS': smooth(34, 42, lambda p: p.line('TEXT', 'M6 6V36M28 6V36', 10)),                 # on uiDisc(.., 36, C_TEXT), in C_BG
    'KNOB': smooth(34, 34, knob),                                                                  # on the corners of ART_BED_TOP
    'DOT': smooth(13, 7, lambda p: p.oval('TEXT', 6.5, 3.5, 6.5, 3.5)),                            # point of "Measuring the bed"
    'PROBE': smooth(32, 104, lambda p: p.box('TEXT', 0, 0, 32, 62, 5).box('TEXT', 13.5, 60, 5, 44, 1)),  # its sensor. The tip is at 16, 104
}

# ---------------------------------------------------------------- write
blob = bytearray(64)
def add(b, align=4):
    while len(blob) % align: blob.append(0)
    o = len(blob); blob.extend(b); return o

def rgb(h): return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5))
report = []; kern = {}
for w in (500, 600):
    k = kerning(font_file(w)); n = sum(1 for v in k.values() if v)
    kern[w] = add(bytes((max(-127, min(127, round(k.get((a, b), 0) / 4))) & 255) for a in ASCII for b in ASCII))
    report.append('kerning %d: %d pairs' % (w, n))
kern[700] = kern[600]
fdir = b''
for name, weight, size, chars in FONTS:
    g = []; start = len(blob)
    for c in sorted(set(chars)):
        r = glyph(c, weight, size)
        if r: g.append((ord(c), r))
    ascii_n = sum(1 for cp, _ in g if cp < 127)
    tab = max(r[3] for cp, r in g if chr(cp).isdigit())
    rows = []
    for cp, (m, x, y, a) in g: rows.append(struct.pack('<HHBBbbI', cp, a, m.size[0], m.size[1], x, y, add(pack(m), 1) if m.size[0] else 0))
    t = add(b''.join(rows))
    fdir += struct.pack('<IIHHBBBB', t, kern[weight], len(g), tab, size, 1 if ascii_n == 95 else 0, max(-r[2] for _, r in g if r[0].size[0] and _ < 127), max([r[2] + r[0].size[1] for _, r in g if r[0].size[0] and _ < 127] + [0]))
    report.append('font %-8s %d/%d  %3d characters %7d bytes' % (name, size, weight, len(g), len(blob) - start))
icons = [(n, s) for n in ICON for s in SIZES] + MORE_SIZES
idir = b''; start = len(blob)
def entry(m):
    global idir; idir += struct.pack('<IHH', add(pack(m), 1), *m.size)
for n, s in icons: entry(draw.icon(ICON[n], s))
for m in MASKS.values(): entry(m)
report.append('icons: %d, %d bytes' % (len(icons) + len(MASKS), len(blob) - start)); start = len(blob)
layers, pictures, masks = [], [], 0
for n, w, h, f, what in ART:                                        # a picture is a row of masks, each with its place and its colour
    p = draw.Pic(w, h); f(p); pictures.append((n, w, h, len(layers), masks, what))
    for (a, b, t), x, y, m in p.done():
        for i, j, k, l, q in draw.tiles(m, x, y):
            if q: masks += 1; entry(q)
            layers.append((i, j, k, l, a, b, t if q else t | 128))
report.append('pictures: %d, made of %d areas and %d masks, %d bytes' % (len(ART), len(layers) - masks, masks, len(blob) - start))
places = 'art:%08X' % zlib.crc32(repr((layers, [p[:4] for p in pictures])).encode())   # they stand in the program, so both must fit
colours = re.findall(r'^  C_(\w+),', open(os.path.join(src, '..', 'UI', 'ui.h'), encoding='utf-8').read(), re.M)  # the order of UI_COLOR
places += ':%08X' % zlib.crc32(' '.join(colours).encode())
fo, io = add(fdir), add(idir)
lo = add(b''.join(struct.pack('<7B', i, j, k, l, colours.index(a), colours.index(b), t) for i, j, k, l, a, b, t in layers))  # places and colours of the areas, for ui_art.c
# help lines and usual names of the setting rows: 2 offsets for each row, counted from the beginning of this part, then the texts
usual = lambda r: r[13] + (', ' + r[4].lstrip('=').rstrip('F').strip() if re.match('=?M', r[4]) else '')
# behind them the long texts of the pages, one offset each
WORDS = [l.rstrip('\n').split('|', 1) for l in open(os.path.join(src, 'words.txt'), encoding='utf-8') if l.strip() and l[0] != '#']
for n, t in WORDS: assert len(t.encode()) < 128, n + ' is too long'
hdir, htext = b'', b''
for t in [t for r in ROWS for t in (r[3], usual(r))] + [t for n, t in WORDS]: hdir += struct.pack('<H', 4 * len(ROWS) + 2 * len(WORDS) + len(htext)); htext += t.encode() + b'\0'
assert len(hdir + htext) < 65536
ho = add(hdir + htext); report.append('help texts: %d rows and %d words, %d bytes' % (len(ROWS), len(WORDS), len(hdir + htext)))
helpid = zlib.crc32('\n'.join('|'.join((r[0], r[4], r[2], r[3], r[13])) for r in ROWS).encode())  # the same as UI_HELP_ID of check.py
ids = ' '.join(['format%d' % FORMAT] + ['%s:%d:%d' % f[:3] for f in FONTS] + ['%s:%d' % i for i in icons] + list(MASKS) + [places, 'help:%08X' % helpid, 'words:%08X' % zlib.crc32(repr(WORDS).encode())])
idhash = zlib.crc32(ids.encode())
while len(blob) % 256: blob.append(0xFF)
struct.pack_into('<4sHHIIIIIHH', blob, 0, b'E5UI', FORMAT, 64, len(blob), zlib.crc32(blob[64:]), idhash, fo, io, len(FONTS), len(icons) + len(MASKS) + masks)
struct.pack_into('<I', blob, 36, ho)
struct.pack_into('<I', blob, 40, lo)
struct.pack_into('<I', blob, 60, zlib.crc32(blob[:60]))
os.makedirs(os.path.join(out, 'TFT35'), exist_ok=True)
open(os.path.join(out, 'TFT35', 'ui.bin'), 'wb').write(blob)

with open(os.path.join(inc, 'ui_assets.h'), 'w', newline='\n') as f:
    f.write('// Made by make_ui.py. Do not edit\n#pragma once\n\n#define UI_ASSET_FORMAT %d\n#define UI_ASSET_IDS    0x%08Xu  // changes with every font, icon, size, picture or setting row\n\n' % (FORMAT, idhash))
    f.write('typedef enum\n{\n' + ''.join('  F_%s,%s// Barlow %d, %d px\n' % (n, ' ' * (10 - len(n)), w, s) for n, w, s, _ in FONTS) + '  F_COUNT\n} UI_FONT;\n\n')
    f.write('typedef enum\n{\n  I_NONE = -1,\n' + ''.join('  %s,\n' % ', '.join('I_%s_%d' % (n.upper(), s) for s in SIZES) for n in ICON) + ''.join('  I_%s_%d,\n' % (n.upper(), s) for n, s in MORE_SIZES) + "".join('  I_%s,%s// %d x %d\n' % (n, ' ' * (13 - len(n)), *m.size) for n, m in MASKS.items()) + '  I_LAYERS,  // the masks of the pictures, for uiArt()\n  I_COUNT = I_LAYERS + %d\n} UI_ICON;\n\n' % masks)
    f.write('typedef enum  // pictures for uiArt()\n{\n' + ''.join('  ART_%s,%s// %d x %d  %s\n' % (n, ' ' * (14 - len(n)), w, h, what) for n, w, h, _, _, what in pictures) + '  ART_COUNT\n} UI_ART;\n')
    f.write('\ntypedef enum  // long texts of the pages, assets/words.txt, for uiWord()\n{\n' + ''.join('  W_%s,\n' % n for n, _ in WORDS) + '  W_COUNT\n} UI_WORD;\n')
with open(os.path.join(inc, 'ui_art.inc'), 'w', newline='\n') as f:
    f.write('// Made by make_ui.py. Do not edit. Only for ui_art.c\nstatic const struct { uint8_t w, h; uint16_t first, mask; } art[ART_COUNT + 1] = {\n' + ''.join('  {%d, %d, %d, %d},  // %s\n' % (w, h, k, i, n) for n, w, h, k, i, _ in pictures) + '  {0, 0, %d, %d}\n};\n' % (len(layers), masks))

# the font inside the program: 2 bits per pixel, for the start and for a screen without ui.bin
d = bytearray(); g = []
for c in ASCII:
    m, x, y, a = glyph(c, 600, BUILTIN); g.append('{%d,%d,%d,%d,%d,%d}' % (len(d), a, m.size[0], m.size[1], x, y)); d += pack(m, 2)
with open(os.path.join(inc, 'ui_builtin.h'), 'w', newline='\n') as f:
    f.write('// Made by make_ui.py. Barlow SemiBold, Copyright 2017 The Barlow Project Authors, SIL Open Font License 1.1\n#pragma once\n#define BUILTIN_SIZE %d\n' % BUILTIN)
    f.write('static const struct { uint16_t off; uint16_t adv; uint8_t w, h; int8_t x, y; } builtinGlyph[95] = {\n  ' + ', '.join(g) + '\n};\nstatic const uint8_t builtinData[%d] = {' % len(d))
    f.write(''.join(('\n  ' if i % 24 == 0 else '') + '%d,' % v for i, v in enumerate(d)) + '\n};\n')
report.append('font inside the program: %d bytes' % (len(d) + 95 * 8))
# quarter circles for rounded corners: high nibble = inside the shape, low nibble = inside its 2 pixel border
with open(os.path.join(inc, 'ui_corner.h'), 'w', newline='\n') as f:
    f.write('// Made by make_ui.py\n#pragma once\n')
    def cov(x, y, R, r):  # part of the pixel inside the circle with radius r around (R, R)
        return sum(1 for i in range(8) for j in range(8) if (x + (i + .5) / 8 - R) ** 2 + (y + (j + .5) / 8 - R) ** 2 <= r * r) / 64 if r > 0 else 0
    for R in (6, 8, 12, 14):
        f.write('static const uint8_t corner%d[%d] = {%s};\n' % (R, R * R, ','.join(str(round(cov(x, y, R, R) * 15) << 4 | round(cov(x, y, R, R - 2) * 15)) for y in range(R) for x in range(R))))

print('\n'.join(report)); print('ui.bin %d bytes, ids %08X, crc %08X' % (len(blob), idhash, zlib.crc32(blob[64:])))
