"""Shows every icon and picture at 1:1 and 3 times as large, dark and light, exactly as the screen mixes them.
   python sheet.py <folder> [name ...]     writes <folder>/icons-*.png and pictures-*.png"""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw, ImageFont
import draw
from art import ART
from icons import ICON
NAMES = 'BG PANEL PANEL2 EDGE TEXT DIM SUN SUNEDGE INK HOT ICE RED WHITE LILAC SHADOW GHOST FILAMENT'.split()
THEMES = dict(dark='0e2a33 184552 22586a 4a8395 f4f8f5 b3d0d6 ffd34d ffd34d 0e2a33 ff9270 8fd6ea d42a2a ffffff cbb6ff 0a2028 1c4a58 6fd08c',
              light='ffffff dfecef c3dbe1 6a8d98 0e2a33 3f626c ffd34d b8860b 0e2a33 c2410c 0b6f8a c62020 ffffff 6a4bc4 b4cdd4 a9c6cd 6fd08c')
to32 = [0, 2, 4, 6, 9, 11, 13, 15, 17, 19, 21, 23, 26, 28, 30, 32]
def c565(h): r, g, b = [int(h[i:i + 2], 16) for i in (0, 2, 4)]; return (r * 31 + 127) // 255, (g * 63 + 127) // 255, (b * 31 + 127) // 255
def mix(a, b, t): return tuple(x + ((y - x) * t >> 5) for x, y in zip(a, b))
def rgb(c): return c[0] * 255 // 31, c[1] * 255 // 63, c[2] * 255 // 31
PAL = {t: dict(zip(NAMES, map(c565, v.split()))) for t, v in THEMES.items()}
def colour(theme, c, pale=False): p = PAL[theme]; a, b, t = draw.tint(c); m = mix(p[a], p[b], t); return mix(m, p['GHOST'], 28) if pale else m
def lay(im, x, y, mask, c, frm=0, to=999):
    px = im.load(); m = mask.load()
    for j in range(max(0, frm), min(mask.size[1], to)):
        for i in range(mask.size[0]):
            v = (m[i, j] * 15 + 127) // 255
            if v: px[x + i, y + j] = mix(px[x + i, y + j], c, to32[v])
def picture(theme, art, back='BG', done=1000):
    n, w, h, f = art[:4]; p = draw.Pic(w, h); f(p); im = Image.new('RGB', (w, h), PAL[theme][back]); line = h - h * done // 1000
    for c, x, y, m in p.done(): lay(im, x, y, m, colour(theme, c, True), 0, line - y); lay(im, x, y, m, colour(theme, c), line - y)
    return im
def real(im): o = Image.new('RGB', im.size); o.putdata([rgb(c) for c in im.get_flattened_data()]); return o
FONT = ImageFont.truetype(draw.HERE + '/fonts/Barlow-Medium.ttf', 16)

if __name__ == '__main__':
    out = sys.argv[1]; only = sys.argv[2:]; os.makedirs(out, exist_ok=True)
    for theme in THEMES:
        bg, ink = rgb(PAL[theme]['BG']), rgb(PAL[theme]['TEXT'])
        todo = [a for a in ART if not only or a[0] in only]
        for part in range(0, len(todo), 6):
            cells = todo[part:part + 6]; W = 3 * 860; rows = [cells[i:i + 3] for i in range(0, len(cells), 3)]; H = sum(max(a[2] for a in r) * 3 + 40 for r in rows)
            s = Image.new('RGB', (W, H), bg); d = ImageDraw.Draw(s); y = 0
            for r in rows:
                for k, a in enumerate(r): im = real(picture(theme, a)); s.paste(im, (k * 860 + 4, y + 28)); s.paste(im.resize((a[1] * 3, a[2] * 3), Image.NEAREST), (k * 860 + 220, y + 28)); d.text((k * 860 + 4, y + 4), '%s %d x %d' % a[:3], font=FONT, fill=ink)
                y += max(a[2] for a in r) * 3 + 40
            s.save('%s/pictures-%s-%d.png' % (out, theme, part // 6 + 1))
        if only and not set(only) & set(ICON) and 'icons' not in only: continue
        names = [n for n in ICON if not set(only) & set(ICON) or n in only]; per = 6; h = 128; s = Image.new('RGB', (per * 330, -(-len(names) // per) * h), bg); d = ImageDraw.Draw(s)
        for i, n in enumerate(names):
            x, y = i % per * 330, i // per * h; d.text((x + 4, y + 2), n, font=FONT, fill=ink); q = x + 4
            for z in (24, 28, 32, 38):
                im = Image.new('RGB', (z, z), PAL[theme]['BG']); lay(im, 0, 0, draw.icon(ICON[n], z), PAL[theme]['TEXT']); im = real(im); s.paste(im, (q, y + 30)); q += z + 6
                if z in (28,): big = im
                if z == 38: big2 = im
            s.paste(big.resize((84, 84), Image.NEAREST), (x + 150, y + 30)); s.paste(big2.resize((76, 76), Image.NEAREST), (x + 240, y + 30))
        s.save('%s/icons-%s.png' % (out, theme))
