"""Positions and words of the pages that have their own drawing. One list for the programmers, the check and the pictures.
  python layouts.py     checks everything, writes layouts.md, layouts.txt (for layoutIs() in the tests) and layout/*.png
Text is measured with the real font, the bold sizes with the outline of make_ui.py. y of a text is its base line."""
import math, os, re, sys
H = os.path.dirname(os.path.abspath(__file__)); A = os.path.join(os.path.dirname(H), 'assets')
sys.path[:0] = [H, A]; sys.dont_write_bytecode = True
from PIL import Image, ImageDraw, ImageFont
SZ = {'SMALL': (0, 20), 'SMALL_B': (1, 20), 'BODY': (0, 22), 'BODY_B': (1, 22), 'BIG': (0, 24), 'BIG_B': (1, 24), 'TITLE': (1, 27), 'VALUE': (2, 28), 'H2': (2, 34), 'H1': (2, 42), 'NUM': (2, 62), 'HUGE': (2, 88), 'GIANT': (2, 104)}
TTF = lambda b, s: ImageFont.truetype(A + '/fonts/Barlow-%s.ttf' % ('SemiBold' if b else 'Medium'), s)
BIGF = {k: TTF(b, 1000) for k, (b, s) in SZ.items()}
def width(f, t): b, s = SZ[f]; return BIGF[f].getlength(t) * s / 1000 + (len(t) * 2 * s * .0125 * .55 if b == 2 else 0)
def wrap(f, t, w):
    out = []
    for par in t.split('\n'):
        c = ''
        for x in re.sub(r'(\d) (min|mm|h|°)', '\\1\u00a0\\2', par).split(' '):
            n = (c + ' ' + x).strip()
            if width(f, n) <= w or not c: c = n
            else: out.append(c); c = x
        out.append(c)
    return out
COL = dict(BG='#0e2a33', PANEL='#17424f', PANEL2='#22586a', EDGE='#4a8395', TEXT='#f4f8f5', DIM='#b3d0d6', SUN='#ffd34d', INK='#0e2a33', HOT='#ff9270', ICE='#8fd6ea', RED='#d42a2a', WHITE='#ffffff', LILAC='#cbb6ff', SHADOW='#0a2028', GHOST='#2b5560', FIL='#6fd08c')
KIND = dict(panel=('PANEL', 'EDGE', 'TEXT'), sun=('SUN', 'SUN', 'INK'), red=('RED', 'RED', 'WHITE'), pick=('TEXT', 'TEXT', 'BG'), plain=(None, None, 'TEXT'), off=('BG', 'PANEL2', 'EDGE'))
from icons import ICON
def flatten(d):
    T = re.findall(r'[a-zA-Z]|-?\d*\.?\d+', d); i = 0; c = None; x = y = sx = sy = 0; out = []; cur = []
    def n():
        nonlocal i; v = float(T[i]); i += 1; return v
    while i < len(T):
        if re.match('[a-zA-Z]', T[i]): c = T[i]; i += 1
        if c in 'Zz': cur.append((sx, sy)); x, y = sx, sy; continue
        r = c.islower(); k = c.lower()
        if k == 'm':
            a, b = n(), n(); x, y = (x + a, y + b) if r else (a, b); cur = [(x, y)]; out.append(cur); sx, sy = x, y; c = 'l' if r else 'L'
        elif k == 'l': a, b = n(), n(); x, y = (x + a, y + b) if r else (a, b); cur.append((x, y))
        elif k == 'h': a = n(); x = x + a if r else a; cur.append((x, y))
        elif k == 'v': a = n(); y = y + a if r else a; cur.append((x, y))
        elif k in 'cs':
            p = [n() for _ in range(6 if k == 'c' else 4)]
            if k == 's': p = [0 if r else x, 0 if r else y] + p
            q = [(p[j] + (x if r else 0), p[j + 1] + (y if r else 0)) for j in (0, 2, 4)]
            for s in range(1, 9):
                t = s / 8; u = 1 - t; cur.append(tuple(u**3 * (x, y)[m] + 3*u*u*t*q[0][m] + 3*u*t*t*q[1][m] + t**3*q[2][m] for m in (0, 1)))
            x, y = q[2]
        elif k == 'a':
            rx, ry, _, la, sw, a, b = [n() for _ in range(7)]; ex, ey = (x + a, y + b) if r else (a, b)
            dx, dy = (x - ex) / 2, (y - ey) / 2; f = max(0, rx*rx*ry*ry - rx*rx*dy*dy - ry*ry*dx*dx) / max(1e-9, rx*rx*dy*dy + ry*ry*dx*dx); f = math.sqrt(f) * (-1 if la == sw else 1)
            cx, cy = f*rx*dy/ry, -f*ry*dx/rx; t0 = math.atan2((dy - cy)/ry, (dx - cx)/rx); t1 = math.atan2((-dy - cy)/ry, (-dx - cx)/rx); d_ = t1 - t0
            if sw and d_ < 0: d_ += 2*math.pi
            if not sw and d_ > 0: d_ -= 2*math.pi
            for s in range(1, 17): t = t0 + d_*s/16; cur.append(((x + ex)/2 + cx + rx*math.cos(t), (y + ey)/2 + cy + ry*math.sin(t)))
            x, y = ex, ey
    return out
Z = 2
class Page:
    def __init__(s, pid, state, suns=1, stop=False):
        s.pid, s.state, s.suns, s.stop = pid, state, suns, stop; s.bad = []; s.touch = []; s.texts = []; s.rows = []; s.out = []; s.sun = 0
        s.im = Image.new('RGB', (480*Z, 320*Z), COL['BG']); s.d = ImageDraw.Draw(s.im); PAGES.append(s)
    def need(s, ok, *t):
        if not ok: s.bad.append(' '.join(map(str, t)))
    def _text(s, x, base, f, col, t):
        b, z = SZ[f]; s.d.text((x*Z, base*Z), t, font=TTF(b, z*Z), fill=COL[col], anchor='ls', stroke_width=round(z*.0125*Z) if b == 2 else 0, stroke_fill=COL[col])
    def icon(s, x, y, n, size, col='TEXT', table=True):
        lines, _, over = ICON[n].partition('|')
        for p, wide, c in [(p, 2.2, COL[col]) for p in flatten(lines)] + [(p, w, c) for w, c in ((5, COL['BG']), (2.2, COL[col])) for p in flatten(over)]:
            p = [((x + a*size/24)*Z, (y + b*size/24)*Z) for a, b in p]; w = max(1, round(wide*size/24*Z))
            s.d.line(p, fill=c, width=w, joint='curve')
            for a, b in (p[0], p[-1]): s.d.ellipse((a - w/2, b - w/2, a + w/2, b + w/2), fill=c)
        if table: s.rows.append(('icon %s %d' % (n, size), '%d, %d' % (x, y), 'C_' + col, ''))
    def box(s, x, y, w, h, fill, edge=None, r=12, what=None):
        s.d.rounded_rectangle((x*Z, y*Z, (x + w)*Z - 1, (y + h)*Z - 1), r*Z, fill=COL.get(fill), outline=COL.get(edge), width=2*Z if edge else 0)
        if what: s.rows.append((what, '%d, %d, %d, %d' % (x, y, w, h), 'C_%s' % fill, ''))
    def area(s, x, y, w, h, what, label=''):
        s.out.append(('b', x, y, w, h, label)); s.need(y < 56 or (x >= 16 and x + w <= 464), what, 'nearer than 16 px to the edge')
        s.need(w >= 56 and h >= 48, what, 'touch area too small', w, h); s.need(x >= 0 and y >= 0 and x + w <= 480 and y + h <= 320, what, 'outside')
        for a in s.touch: s.need(x >= a[0] + a[2] or a[0] >= x + w or y >= a[1] + a[3] or a[1] >= y + h, what, 'over', a[4])
        s.touch.append((x, y, w, h, what))
    def line(s, a, base, n, size, t, col, one=True):
        if one: s.out.append(('t', a, base, n, size, t))
        s.need(base < 56 or col == 'WHITE' or (a >= 16 and a + n <= 464.5), '"%s" nearer than 16 px to the edge' % t)
    def head(s, title, back=True, right='14:05', wifi=True, lost=False):
        if back: s.area(0, 0, 72, 56, 'back'); s.icon(14, 12, 'back', 32, table=False)
        e = 462
        if right == 'save': s.b('Undo', 304, 4, 76, 48, 'panel', f='BODY_B'); s.b('Save', 388, 4, 76, 48, 'sun', f='BODY_B', main=False); e = 304
        elif right in ICON: s.b('', 408, 4, 56, 48, 'panel', right); e = 408
        elif right: e -= width('BODY', '00:00' if ':' in right else right); s._text(e, 37, 'BODY', 'DIM', right); e -= 10
        if lost: e -= 24; s.icon(e, 16, 'wifi_off', 24, 'HOT', False); s.area(int(e) - 20, 0, 64, 54, 'Wi-Fi'); s.rows.append(('crossed Wi-Fi mark, touchable, opens Wi-Fi', '%d, 0, 64, 54' % (e - 20), 'C_HOT', '')); e -= 24
        elif wifi and right not in ICON and right != 'save': e -= 24; s.icon(e, 16, 'wifi', 24, 'DIM', False); e -= 10
        x = 60 if back else 18; s.t(title, x, 39, int(e - x) - (6 if right == 'save' or right in ICON else 0), 'TITLE', what='title')
    def t(s, t, x, base, w, f, col='TEXT', al='l', what='text', free=False):
        n = width(f, t); s.need(w == 0 or n <= w + .5, '"%s" F_%s %d px in %d' % (t, f, n, w)); a = x if al == 'l' or not w else x + (w - n)/2 if al == 'c' else x + w - n
        if t and what != 'none': s.line(a, base, n, SZ[f][1], t, col)
        s._text(a, base, f, col, t); z = SZ[f][1]; r = (a, base - z*.72, a + n, base + (z*.2 if re.search('[gjpqy,]', t) else 0), t)
        if not free:
            for q in s.texts: s.need(r[0] >= q[2] or q[0] >= r[2] or r[1] >= q[3] or q[1] >= r[3], '"%s" over "%s"' % (t, q[4]))
        s.need(r[2] <= 480 and r[3] <= 320, '"%s" leaves the display' % t)
        if what != 'part': s.texts.append(r); s.rows.append((what, '%d, %d%s' % (x, base, ', w %d %s' % (w, dict(l='left', c='centre', r='right')[al]) if w else ''), 'F_%s C_%s' % (f, col), t))
        return a + n
    def p(s, t, x, base, w, step, lines, f, col='TEXT', al='l'):
        L = wrap(f, t, w); s.out += [('t', x, base, w, SZ[f][1], t.replace('\n', ' '))] if t else []; s.need(len(L) <= lines, '"%s" F_%s needs %d lines, %d allowed' % (t, f, len(L), lines))
        for i, l in enumerate(L):
            n = width(f, l); s.need(n <= w, 'word too wide', l); s.line(x if al == 'l' else x + (w - n)/2, base + i*step, n, SZ[f][1], l, col, False); s._text(x if al == 'l' else x + (w - n)/2, base + i*step, f, col, l); z = SZ[f][1]; a = x if al == 'l' else x + (w - n)/2; r = (a, base + i*step - z*.72, a + n, base + i*step + z*.1, l)
            for q in s.texts: s.need(r[0] >= q[2] or q[0] >= r[2] or r[1] >= q[3] or q[1] >= r[3], '"%s" over "%s"' % (l, q[4]))
            for a_ in s.touch: s.need(r[0] >= a_[0] + a_[2] or a_[0] >= r[2] or r[1] >= a_[1] + a_[3] or a_[1] >= r[3], '"%s" over button %s' % (l, a_[4]))
            s.need(r[3] <= 320, '"%s" leaves the display' % l); s.texts.append(r)
        s.rows.append(('text, %d lines, step %d' % (lines, step), '%d, %d, w %d' % (x, base, w), 'F_%s C_%s' % (f, col), t)); return len(L)
    def b(s, label, x, y, w, h, kind='panel', icon=None, f='BIG_B', main=True, isz=28, pal=None):
        s.area(x, y, w, h, label or icon, label)
        for a, base, n, _, t in [o[1:] for o in s.out if o[0] == 't']: s.need(not (y - 8 < base <= y and a < x + w and x < a + n), '"%s" less than 8 px above button %s' % (t, label))
        for q in s.texts: s.need(x >= q[2] or q[0] >= x + w or y >= q[3] or q[1] >= y + h, 'button %s over "%s"' % (label, q[4]))
        fill, edge, ink = KIND[kind]; s.sun += kind == 'sun' and main; s.box(x, y, w, h, pal or fill, edge)
        g = (isz + 10) if icon and label else isz if icon else 0; room = w - 28 - g if label else w; n = width(f, label)
        if n > room and f == 'BIG_B': f = 'BODY_B'; n = width(f, label)
        s.need(not label or n <= w - 18 - g, 'button "%s" F_%s %d px in %d' % (label, f, n, w - 18 - g)); a = x + (w - n - g)/2
        if icon: s.icon(a, y + (h - isz)/2, icon, isz, ink, False)
        if label: s._text(a + g, y + h/2 + SZ[f][1]*.36, f, ink, label)
        s.rows.append(('button %s%s' % (dict(panel='', sun='yellow', red='red', pick='chosen', plain='plain', off='pale')[kind], ', icon ' + icon if icon else ''), '%d, %d, %d, %d' % (x, y, w, h), 'F_' + f, label))
    # a word has the same icon everywhere: Stop, and "yes, it is done"
    def ic(s, t): return 'stop' if t in ('Stop', 'Stop it') else 'check' if t in ('It is in', 'It is out', 'It rubs', 'Yes, save', 'Done') else None
    def two(s, l, r, lk='panel', rk='sun'): s.b(l, 16, 240, 180, 64, lk, s.ic(l)); s.b(r, 212, 240, 252, 64, rk, s.ic(r))
    def three(s, a, b, c, k=('panel', 'panel', 'sun'), ic=None):
        ic = ic or [s.ic(t) for t in (a, b, c)]; s.b(a, 16, 240, 150, 64, k[0], ic[0]); s.b(b, 176, 240, 150, 64, k[1], ic[1]); s.b(c, 336, 240, 128, 64, k[2], ic[2])
    def card(s, x, y, w, h, what, kind='panel', label=''): s.area(x, y, w, h, what, label); s.box(x, y, w, h, KIND[kind][0], KIND[kind][1], 14); s.sun += kind == 'sun'; s.rows.append(('card ' + what, '%d, %d, %d, %d' % (x, y, w, h), kind, ''))
    def model(s, x, y, w, h, done=1.0, what='picture', line=True):
        cx = x + w/2; top, bot = y + h*.12, y + h*.9; k = w*.34; P = [(cx - k, top), (cx + k, top), (cx + k*.66, bot), (cx - k*.66, bot)]
        s.d.polygon([((a)*Z, (b)*Z) for a, b in ((x + w*.05, y + h), (x + w*.18, y + h*.8), (x + w*.82, y + h*.8), (x + w*.95, y + h))], fill=COL['SHADOW'])
        s.d.polygon([(a*Z, b*Z) for a, b in P], fill=COL['GHOST']); m = Image.new('L', s.im.size, 0); q = ImageDraw.Draw(m); q.polygon([(a*Z, b*Z) for a, b in P], fill=255); c = bot - (bot - top)*done; q.rectangle((0, 0, 480*Z, c*Z), fill=0); s.im.paste(COL['FIL'], None, m)
        if 0 < done < 1 and line: s.d.rectangle(((x + 6)*Z, (c - 1)*Z, (x + w - 6)*Z, (c + 2)*Z), fill=COL['SUN'])
        s.rows.append((what, '%d, %d, %d, %d' % (x, y, w, h), '', ''))
    def bar(s, x, y, w, h, k, col='SUN'): s.box(x, y, w, h, 'PANEL2', None, h//2); s.box(x, y, max(h, int(w*k)), h, col, None, h//2); s.rows.append(('bar', '%d, %d, %d, %d' % (x, y, w, h), 'C_' + col, ''))
    def steps(s, n, now): 
        w = (448 - 6*(n - 1))/n
        for i in range(n): s.box(16 + i*(w + 6), 58, w, 8, 'ICE' if i < now else 'SUN' if i == now else 'PANEL2', None, 4)
        s.rows.append(('step bar, %d parts' % n, '16, 58, 448, 8', 'gap 6', ''))
    def row(s, i, name, help, value='', kind=None, n=4, action=False, wide=False):
        w = 448 if n <= 4 else 384; y = 56 + 62*i; dim = kind == 'off'; s.area(16, y, w, 56, name); s.box(16, y, w, 56, 'BG' if dim else 'PANEL', 'PANEL2' if dim else 'EDGE', 12)
        s.t(name, 30, y + 24, w - 28 - 24 if action else 218, 'BODY_B', 'DIM' if dim else 'TEXT', what='part'); s.t(help, 30, y + 47, w - 28 - (24 if action else 0), 'SMALL', 'DIM', what='part')
        if action: s.icon(16 + w - 36, y + 16, 'next', 24, 'DIM', False)
        elif kind == 'switch': s.box(16 + w - 66, y + 8, 52, 24, 'ICE', None, 12); s.d.ellipse(((16 + w - 38)*Z, (y + 11)*Z, (16 + w - 20)*Z, (y + 29)*Z), fill=COL['INK']); s.t(value, 16 + w - 110, y + 27, 38, 'BODY_B', 'ICE', 'r', what='part')
        else: s.t(value, 16 + w - 14 - 134, y + 24, 134, 'BODY_B', 'DIM' if dim else 'TEXT', 'r', what='part')
        s.rows.append(('row', '16, %d, %d, 56' % (y, w), '4.3', '%s | %s | %s' % (name, value, help)))
    def arrows(s, k, n):
        s.b('', 408, 56, 56, 98, 'panel' if k > 1 else 'off', 'up'); s.t('%d of %d' % (k, n), 404, 186, 64, 'SMALL', 'DIM', 'c'); s.b('', 408, 206, 56, 98, 'panel' if k < n else 'off', 'down')
    def end(s):
        s.need(s.sun == s.suns, 'yellow buttons', s.sun, 'instead of', s.suns); s.need(not s.stop or any('top' in a[4] for a in s.touch), 'no Stop')
        os.makedirs(H + '/layout', exist_ok=True); s.im.resize((480, 320), Image.LANCZOS).save(H + '/layout/%s.png' % s.name())
    def name(s): return (s.pid + ('-' + s.state.replace(' ', '-').replace(',', '').replace('%', '').replace(':', '-') if s.state else '')).lower()
PAGES = []
P = Page
# ------------------------------------------------------------------ printing
def printing(state, title, big, unit, ready, pct, below=False, line=True):
    g = P('PRINT', state, stop=True); g.head(title, back=False); g.model(16, 56, 206, 170, pct/100)
    if below: g.t(big, 238, 122, 226, 'HUGE' if width('HUGE', big) <= 226 else 'NUM'); g.t(unit, 240, 149, 224, 'BIG')
    else: e = g.t(big, 238, 128, 0, 'HUGE'); g.t(unit, int(e) + 9, 128, 464 - int(e) - 9, 'TITLE' if width('TITLE', unit) <= 464 - e - 9 else 'BIG')
    if ready: g.t(ready, 238, 176, 226, 'BIG' if width('BIG', ready) <= 226 else 'BODY', 'DIM')
    g.bar(238, 187, 226, 14, pct/100)
    if unit != '% done': g.t('%d %% done' % pct, 238, 226, 226, 'BODY', 'DIM')
    g.three('Pause', 'Adjust', 'Stop', ('sun', 'panel', 'panel'), ('pause', 'tune', 'stop'))
printing('49 min', 'Plant pot', '49', 'min left', 'Ready at 16:22', 62)
printing('99 min', 'Plant pot', '99', 'min left', 'Ready at 17:12', 40)
printing('2:35', 'Plant pot', '2:35', 'hours left', 'Ready at 18:40', 35, True)
printing('12:35', 'Plant pot', '12:35', 'hours left', 'Ready tomorrow 4:08', 8, True)
printing('25:10', 'Plant pot', '25:10', 'hours left', 'Ready tomorrow 16:43', 2, True)
printing('100 percent', 'Plant pot', '100', '% done', 'Nearly ready', 100)
printing('time unknown', 'Plant pot', '7', '% done', '', 7)
g = P('ADJUST', '', suns=0, stop=True); g.head('Adjust')
for i, (n, v, a) in enumerate((('Speed', '100 %', ''), ('Nozzle heat', '210°', 'now 209°'), ('Cooling fan', '100 %', ''))):
    y = 58 + 60*i; g.t(n, 16, y + (26 if a else 36), 180, 'BIG_B')
    if a: g.t(a, 16, y + 49, 180, 'SMALL', 'HOT')
    g.b('', 200, y, 76, 54, 'panel', 'minus'); g.t(v, 280, y + 37, 104, 'VALUE', al='c'); g.b('', 388, y, 76, 54, 'panel', 'plus')
g.three('More', 'Normal', 'Stop', ('panel',)*3, (None, None, 'stop'))
g = P('STATUS', '', suns=0, stop=True); g.head('What it does now')
for i, (n, v, c) in enumerate((('Nozzle', '209° of 210°', 'HOT'), ('Bed', '60° of 60°', 'HOT'), ('Cooling fan', '100 %', 'TEXT'), ('Speed, flow', '100 %, 100 %', 'TEXT'), ('Height', '12.40 mm', 'TEXT'), ('Layer', '62 of 148', 'TEXT'), ('Place', 'X 112  Y 115', 'TEXT'))): g.t(n, 16, 78 + 25*i, 180, 'BODY', 'DIM'); g.t(v, 200, 78 + 25*i, 264, 'BODY_B', c)
g.b('Change', 16, 240, 310, 64); g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
def partlist(state, names):
    g = P('PART', state, suns=0, stop=True); g.head('Leave out a part')
    g.row(0, 'The one it prints now', 'Plant pot 2' if names else 'Stops only this part, the others go on', action=True, n=4)
    if names:
        for i, (n, h, v) in enumerate((('Plant pot 1', 'Is printed', ''), ('Plant pot 2', 'Is printed now', ''))): g.row(i + 1, n, h, action=True)
        g.b('', 16, 248, 72, 56, 'off', 'up'); g.t('1 of 3', 96, 283, 90, 'BODY', 'DIM', 'c'); g.b('', 194, 248, 72, 56, 'panel', 'down')
    else: g.row(1, 'Print it again', 'The part that was left out last', '', 'off', action=True); g.row(2, 'By number', 'For the helper. The numbers stand in the file', action=True); g.p('Look which part it works on, then press the first one.', 16, 268, 300, 25, 2, 'BODY', 'DIM')
    g.b('Stop', 336, 248 if names else 240, 128, 56 if names else 64, 'panel', 'stop')
partlist('names', True); partlist('no names', False)
def ask(pid, state, q, text, l, r, lk='panel', rk='sun', m=None, icon=None, suns=1, stop=False):
    g = P(pid, state, suns=suns, stop=stop); x = 16
    if icon: x = 68
    n = len(wrap('H2', q, 464 - x)); k = len(wrap('BIG', text, 448)) if text else 0; y = 100 if n + k <= 2 else 86 if n + k == 3 else 70  # a short one stands lower
    if icon: g.icon(16, y - 31, icon, 38, 'HOT')
    g.p(q, x, y, 464 - x, 40, 2, 'H2'); g.p(text, 16, y + 40*n + 6, 448, 30, 5 - n, 'BIG', 'DIM')
    if m: g.three(l, m, r, (lk, 'panel', rk))
    elif l: g.two(l, r, lk, rk)
    else: g.b(r, 16, 240, 448, 64, rk)
g = P('STOPASK', '', stop=True); g.model(12, 40, 180, 170, .62); g.p('Stop this print?', 200, 86, 264, 40, 2, 'H2'); g.p('It stays unfinished. You cannot go on with it later.', 200, 126, 264, 30, 3, 'BIG', 'DIM'); g.two('Stop it', 'Keep printing', 'red')
def stopping(state, text, late):
    g = P('STOPPED', state, suns=0, stop=False); g.head('Stopping', back=False); g.model(16, 56, 206, 170, .62, line=False); g.p(text, 238, 92, 226, 28, 5, 'BIG')
    if late: g.b('Emergency stop', 16, 240, 448, 64, 'red')
stopping('first 3 s', 'It stops and moves the head away. This can take 10 seconds.', False)
stopping('after 3 s', 'Still moving? Switch the printer off at its switch, or press this:', True)
def done(pid, state, title, a, b, but, col='TEXT', num='52°'):
    g = P(pid, state); g.head(title, back=False); g.model(16, 56, 206, 170, 1 if pid == 'DONE' else .62, line=False)
    if num: g.t('Let the bed cool', 238, 74, 226, 'BODY_B'); e = g.t(num, 238, 136, 0, 'NUM', 'HOT'); g.t('wait for 35°', int(e) + 9, 136, 464 - int(e) - 9, 'BODY', 'DIM')
    else: g.p('Take it off now', 238, 112, 226, 34, 2, 'VALUE', 'ICE')
    g.p(a, 238, 164, 226, 24, 2, 'SMALL_B', 'HOT' if '°' in a else 'ICE')
    if b: g.t(b, 238, 220, 226, 'BODY', 'DIM')
    g.b(but, 16, 240, 448, 64, 'sun')
done('DONE', 'warm', 'Your print is ready', 'Do not touch the nozzle.\nIt has 168°', 'It took 2 h 14 min', 'I took it off')
done('DONE', 'cool', 'Your print is ready', 'Cool, safe to touch', 'It took 12 h 14 min', 'I took it off', num='')
done('STOPPED', 'cooling', 'Print stopped', 'Do not touch the nozzle.\nIt has 168°', '', 'The bed is empty now')
def paused(state, text, l='Go on'):
    g = P('PAUSED', state, suns=1 if l else 0, stop=True); g.head('Paused' if l else 'Going on', back=False); g.model(16, 56, 206, 170, .62)
    g.p('The nozzle waits at the back.', 238, 80, 226, 28, 2, 'BIG_B'); g.p(text, 238, 138, 226, 26, 3, 'BODY', 'DIM'); g.t('Nozzle 98°, bed 60°', 238, 226, 226, 'BODY_B', 'HOT')
    if l: g.three(l, 'Filament', 'Stop', ('sun', 'panel', 'panel'), (None, None, 'stop'))
    else: g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
paused('', 'The bed stays warm. Going on takes 3 min.'); paused('after 10 min', 'The nozzle is off to be safe. Going on takes 3 min.'); paused('going on', 'It gets warm again. Then it goes on by itself.', '')
g = P('WARM', '', suns=0, stop=True); g.head('Starts in about 3 min', back=False); g.model(16, 56, 206, 170, 0)
for i, (n, a, b, k, c) in enumerate((('Nozzle', 146, 210, .69, 'HOT'), ('Bed', 48, 60, .8, 'LILAC'))): y = 82 + 50*i; g.t(n, 238, y, 90, 'BODY_B'); g.t('%d° of %d°' % (a, b), 330, y, 134, 'BODY', 'DIM', 'r'); g.bar(238, y + 10, 226, 14, k, c)
g.t('Step 1 of 2: warming up', 238, 188, 226, 'SMALL_B'); g.t('Then: the first layer', 238, 214, 226, 'SMALL', 'DIM')
g.p('Hot, do not touch. No movement now is normal.', 16, 264, 180, 23, 3, 'SMALL', 'DIM'); g.b('Adjust', 206, 240, 120, 64, 'panel'); g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
g = P('WARM', 'measuring', suns=0, stop=True); g.head('Measuring the bed', back=False); g.box(16, 56, 206, 170, 'SHADOW', None, 14, 'drawing of the sensor, 10 x 10 points fill up'); g.p('A small pin taps the bed in many places. That is normal. Keep your hands out.', 238, 82, 226, 27, 5, 'BODY'); g.t('12 of 100', 238, 222, 226, 'BODY_B'); g.p('Step 2 of 3. Then it prints.', 16, 264, 300, 25, 2, 'BODY', 'DIM'); g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
g = P('WARM', 'shaking', suns=0, stop=True); g.head('Short shake test', back=False); g.box(16, 66, 206, 148, 'SHADOW', None, 14, 'drawing of the shaking head'); g.p('It gets loud for a moment. That is normal. Keep your hands out.', 238, 82, 226, 27, 5, 'BODY'); g.p('Step 2 of 3. Then it prints.', 16, 264, 300, 25, 2, 'BODY', 'DIM'); g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
g = P('FIRST', '', stop=True); g.head('First layer', back=False)
for i, (n, c) in enumerate((('Too far', 'DIM'), ('Good', 'ICE'), ('Too close', 'DIM'))): x = 16 + 153*i; g.box(x, 58, 142, 84, 'SHADOW', None, 14, 'drawing %s, not touchable, no border' % n); g.t(n, x, 166, 142, 'BODY_B', c, 'c')
g.b('Closer', 16, 180, 150, 52); g.t('-0.05 mm', 170, 215, 140, 'VALUE', al='c'); g.b('Away', 314, 180, 150, 52)
g.p('Like the middle? Do nothing.', 16, 268, 170, 25, 2, 'BODY', 'DIM'); g.b('Stop', 200, 240, 128, 64, 'panel', 'stop'); g.b('Good', 336, 240, 128, 64, 'sun')
# ------------------------------------------------------------------ files, home
def ready(state, tm, at, fil, col):
    g = P('READY', state); g.head('Plant pot', right='trash'); g.model(16, 56, 206, 170, 1)
    if tm: g.t(tm, 238, 88, 226, 'VALUE'); g.t(at, 238, 116, 226, 'BODY', 'DIM')
    g.p(fil, 238, 146 if tm else 88, 226, 25, 2, 'BODY_B', col); g.t('Is the bed empty?', 238, 222, 226, 'VALUE'); g.two('Not yet', 'Yes, print it')
ready('', '2 h 10 min', 'Ready at about 16:22', 'Right filament: PLA', 'ICE'); ready('long, wrong filament', '12 h 10 min', 'Ready at about 10:20', 'Put in PETG first', 'HOT'); ready('nothing known', '', '', 'Is the right filament in? PLA is in the printer.', 'TEXT')
def home(state, lost):
    g = P('HOME', state); g.head('Ready to print', back=False, lost=lost); g.card(16, 56, 232, 218, 'Print', 'sun'); g.t('Print', 34, 104, 130, 'H1', 'INK'); g.t('1 new', 150, 98, 80, 'SMALL_B', 'INK', 'r'); g.model(52, 116, 160, 146, 1, 'picture: newest file that was not printed yet, else the neutral model')
    g.card(258, 56, 206, 104, 'Filament'); g.icon(284, 88, 'spool', 38); g.t('Filament', 344, 104, 114, 'BIG_B'); g.t('PETG is in', 344, 131, 114, 'BODY', 'DIM'); g.card(258, 170, 206, 104, 'More'); g.icon(284, 203, 'more', 38); g.t('More', 344, 231, 90, 'BIG_B')
    x = 18 + width('BODY', 'Nozzle '); g.t('Nozzle', 18, 304, 0, 'BODY', 'DIM'); g.t('24°', x, 304, 50, 'BODY', 'DIM'); g.t('Bed', x + 46, 304, 0, 'BODY', 'DIM'); g.t('23°', x + 46 + width('BODY', 'Bed '), 304, 50, 'BODY', 'DIM'); g.t('Cool, safe to touch', 254, 304, 208, 'BODY_B', 'ICE', 'r')
home('', False); home('wifi lost', True)
g = P('MORE', 'message', suns=0); g.head('More')
for n, ic, x, y, w, f, tx in (('Wi-Fi', 'wifi', 16, 56, 143, 'BODY_B', 0), ('Warm up', 'heat', 169, 56, 142, 'BODY_B', 0), ('Brightness', 'sun', 321, 56, 143, 'BODY_B', 0), ('For the helper', 'help', 16, 156, 143, 'SMALL_B', 0), ('Turn off', 'power', 169, 156, 295, 'TITLE', 1)):
    n_ = width(f, n); g.card(x, y, w, 90, n, label=n)
    if tx: g.icon(x + (w - 54 - n_)/2, y + 26, ic, 38); g.t(n, x + (w - 54 - n_)/2 + 54, y + 55, 0, f, what='none')
    else: g.icon(x + (w - 38)/2, y + 10, ic, 38); g.t(n, x, y + 76, w, f, al='c', what='none')
g.b('1 message, read it', 16, 256, 448, 50, 'panel', 'info')
g = P('MESSAGES', ''); g.head('Messages', right='15:48')  # only one that is too long can be pressed and has a border and an arrow
for i, (t, a, x) in enumerate((('14:05', 'The printer', 'The head did not find its start. E4'), ('13:40', 'Wi-Fi', 'The Wi-Fi part does not answer.'), ('09:12', 'The screen', 'Cooled down to be safe. This one h'))):
    y = 56 + 58*i; long = i == 2; w = 384
    if long: g.area(16, y, w, 52, 'long message')
    g.box(16, y, w, 52, 'PANEL', 'EDGE' if long else None, 12, 'message' + (', too long: a button' if long else '')); g.t(t, 28, y + 22, 60, 'SMALL', 'DIM'); g.t(a, 92, y + 22, 200, 'SMALL_B', 'DIM'); g.t(x + '...' if long else x, 28, y + 44, w - 60 if long else w - 24, 'SMALL')
    if long: g.icon(16 + w - 36, y + 14, 'next', 24, 'DIM')
g.b('', 408, 56, 56, 70, 'off', 'up'); g.t('1 of 3', 404, 146, 60, 'SMALL', 'DIM', 'c'); g.b('', 408, 154, 56, 70, 'panel', 'down'); g.two('Delete all', 'OK')
def problem(code, title, text, then, last, small=False):
    g = P('PROBLEM', code); g.box(0, 0, 480, 96, 'RED', None, 0, 'red band'); g.icon(18, 20, 'warn', 56, 'WHITE'); n = len(wrap('H2', title, 376)); g.p(title, 90, 60 if n == 1 else 42, 376, 38, 2, 'H2', 'WHITE')
    g.p(text, 16, 124, 448, 28, 2, 'BIG')
    if then: g.t(then, 16, 190, 448, 'BIG')
    e = g.t(last, 16, 218, 0, 'BIG'); g.t(code, e, 218, 60, 'BIG_B')
    if small: g.b('OK', 16, 240, 448, 64, 'sun')
    else: g.b('For the helper', 16, 240, 180, 64); g.b('Turn off', 212, 240, 252, 64, 'sun', 'power')
HOT = 'The heaters are off now. The nozzle may still be hot, do not touch it.'; CALL = 'Turn the printer off and call your helper.'
problem('E1', 'The nozzle did not get warm', HOT, CALL, 'Tell them: '); problem('E3', 'The heat sensor does not work', HOT, CALL, 'Tell them: ')
problem('E4', 'The head did not find its start', 'Is something in the way? Turn the printer off, take it away, turn it on again.', 'The heaters are off now.', 'Code: ')
problem('E5', 'The bed could not be measured', 'Look at the small pin beside the nozzle.', '', 'Code: ', True)
problem('E8', 'The printer does not answer', 'The nozzle may be hot, do not touch it.', CALL, 'Tell them: '); problem('E9', 'The stick had a fault', 'The print has ended. Try another stick.', '', 'Code: ', True)
# ------------------------------------------------------------------ filament, heat
g = P('FILPICK', '', suns=0); g.head('Which one goes in?')
for i, (n, d) in enumerate((('PLA', 'the normal one'), ('PETG', 'stronger'), ('TPU', 'bends'))): x = 16 + 153*i; g.card(x, 56, 142, 164, n); g.icon(x + 47, 68, 'spool', 48); g.t(n, x, 158, 142, 'H2', al='c'); g.t(d, x, 194, 142, 'SMALL', 'DIM', 'c')
g.card(16, 236, 268, 68, 'In the printer now'); g.t('In the printer now', 30, 262, 180, 'SMALL', 'DIM'); g.t('PLA', 30, 290, 150, 'BIG_B'); g.t('change', 200, 290, 72, 'SMALL_B', 'ICE', 'r'); g.b('Take it out', 294, 236, 170, 68)
def wizard(pid, state, title, n, now, text, buts, extra=None, stop=True, lines=4):
    g = P(pid, state, suns=1 if buts and buts[-1] not in ('Stop',) else 0, stop=stop); g.head(title, back=False); g.steps(n, now); g.box(16, 78, 206, 148, 'SHADOW', None, 14, 'drawing of the step'); g.p(text, 238, 98, 226, 29, lines, 'BIG')
    if extra: g.t(extra, 238, 224, 226, 'VALUE', 'HOT')
    if len(buts) == 3: g.three(*buts, k=('panel', 'panel', 'sun'))
    elif len(buts) == 2: g.two(*buts)
    else: g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
    return g
wizard('FILMOVE', '1 warm', 'Warming up', 4, 0, 'Do not touch the nozzle.', ['Stop'], '142° of 235°'); wizard('FILMOVE', '2 out', 'Take the old one out', 4, 1, 'Pull it out of the head now.', ['Stop', 'Stuck', 'It is out'])
wizard('FILMOVE', '3 in', 'Put the new one in', 4, 2, 'Squeeze the lever. Push it down until it stops.', ['Stop', 'Will not go', 'It is in']); wizard('FILMOVE', '4 colour', 'Look at the colour', 4, 3, 'Is only the new colour coming out?', ['Stop', 'A bit more', 'Yes'])
wizard('ESTEPS', '1', 'Warming up', 4, 0, 'Do not touch the nozzle.', ['Stop'], '142° of 235°'); wizard('ESTEPS', '2', 'Make a mark', 4, 1, 'On the filament, 120 mm above the head.', ['Stop', 'Done']); wizard('ESTEPS', '3', 'Pushing 100 mm', 4, 2, 'This takes 100 seconds.', ['Stop'], '35 mm')
g = P('ESTEPS', '4', stop=True); g.head('How far is the mark?', back=False); g.steps(4, 3); g.t('Millimetres from the head to the mark', 16, 98, 448, 'BODY', 'DIM'); g.b('', 16, 112, 120, 64, 'panel', 'minus'); g.box(144, 112, 192, 64, 'SHADOW', None, 12, 'field'); g.t('20.0', 144, 156, 192, 'H2', al='c'); g.b('', 344, 112, 120, 64, 'panel', 'plus'); g.t('93.0 becomes 95.4', 16, 212, 448, 'BODY_B', al='c'); g.two('Stop', 'Use it')
# ------------------------------------------------------------------ bed
def bedmap(state, flat, have=True):
    g = P('MAP', state); g.head('Bed map', right='Map 1, in use' if have else 'No map', wifi=False)
    for j in range(5):
        for i in range(5): v = [3, 1, -2, -4, 6][(i + j) % 5]; g.d.rounded_rectangle(((16 + 50*i)*Z, (56 + 50*j)*Z, (62 + 50*i)*Z, (102 + 50*j)*Z), 6*Z, fill='#e9f3f0' if have and abs(v) < 3 else '#ffb35c' if have and v > 0 else '#58b6d3' if have else COL['PANEL'])
    g.rows.append(('map, 5 x 5 fields of 46, gap 4', '16, 56, 246, 246', '4.10', ''))
    if not have: g.t('Not measured yet', 286, 100, 178, 'BODY_B'); g.b('Measure', 286, 240, 178, 64, 'sun'); return
    g.icon(286, 60, 'check' if flat else 'warn', 28, 'ICE' if flat else 'HOT'); g.t('Flat' if flat else 'Not flat', 324, 87, 140, 'H2'); g.t('0.12 mm' if flat else '0.46 mm', 286, 120, 178, 'VALUE', 'DIM' if flat else 'HOT'); g.t('from low to high', 286, 144, 178, 'SMALL', 'DIM')
    if flat: g.p('Yellow is high, blue is low. 10 is 0.1 mm.', 286, 176, 178, 23, 3, 'SMALL', 'DIM')
    else: g.b('Bed screws', 286, 168, 178, 60)
    g.b('Measure again', 286, 240, 178, 64, 'sun')
bedmap('flat', True); bedmap('not flat', False); bedmap('none', True, False)
g = P('SCREWS', ''); g.head('Bed screws'); g.box(168, 60, 144, 164, 'SHADOW', 'EDGE', 14, 'drawing of the bed from above'); 
for (x, y, n, v, c, al) in ((16, 96, 'Back left', '1/4 turn', 'HOT', 'l'), (320, 96, 'Back right', 'OK', 'ICE', 'r'), (16, 196, 'Front left', 'OK', 'ICE', 'l'), (320, 196, 'Front right', '1/8 turn', 'HOT', 'r')): g.t(n, x, y - 22, 144, 'SMALL', 'DIM', al); g.t(v, x, y + 6, 144, 'VALUE', c, al); (g.t('tighten' if v[2] == '4' else 'loosen', x, y + 30, 144, 'BODY_B', c, al) if v != 'OK' else None)
g.b('With paper', 16, 240, 150, 64); g.b('', 176, 240, 72, 64, 'panel', 'gear'); g.b('Measure again', 258, 240, 206, 64, 'sun')
g = P('SCREWS', 'new'); g.head('Bed screws'); g.box(168, 60, 144, 164, 'SHADOW', 'EDGE', 14, 'drawing of the bed from above'); g.p('Not measured\nyet', 176, 134, 125, 22, 2, 'SMALL', 'DIM', 'c')
for x, y, n, al in ((16, 74, 'Back left', 'l'), (320, 74, 'Back right', 'r'), (16, 174, 'Front left', 'l'), (320, 174, 'Front right', 'r')): g.t(n, x, y, 144, 'SMALL', 'DIM', al)
g.b('With paper', 16, 240, 150, 64); g.b('', 176, 240, 72, 64, 'panel', 'gear'); g.b('Measure', 258, 240, 206, 64, 'sun')
g = P('HEIGHT', ''); g.head('Nozzle height'); g.t('-2.10 mm', 16, 118, 448, 'H1', al='c'); g.p('How far the nozzle is below the point where the sensor switches.', 16, 158, 448, 28, 2, 'BIG', 'DIM', 'c'); g.two('Type it', 'Set it with paper')
wizard('HEIGHT', '1', 'Get ready', 4, 0, 'Clean the nozzle. Empty the bed. Take a sheet of normal paper.', ['Stop', 'Go on']); wizard('HEIGHT', '2', 'It finds its start', 4, 1, 'Keep your hands out.', ['Stop'])
g = P('HEIGHT', '3 paper', stop=True); g.head('Paper under the nozzle', back=False); g.steps(4, 2); g.box(16, 76, 150, 96, 'SHADOW', None, 14, 'drawing'); g.p('Keep sliding the paper. Press Closer until it rubs.', 182, 96, 282, 27, 2, 'BIG'); g.t('New number', 182, 146, 170, 'SMALL', 'DIM'); g.t('-2.15 mm', 182, 172, 170, 'VALUE'); g.t('Step in mm', 334, 172, 130, 'SMALL', 'DIM', 'r')
for i, (n, k) in enumerate((('1', 'panel'), ('0.1', 'pick'), ('0.05', 'panel'))): g.b(n, 16 + 100*i, 180, 92, 52, k)
g.b('It rubs', 316, 180, 148, 52, 'panel', 'check'); g.b('Stop', 16, 240, 128, 64, 'panel', 'stop'); g.b('Away', 154, 240, 150, 64); g.b('Closer', 314, 240, 150, 64, 'sun')
wizard('HEIGHT', '4', 'Is it right?', 4, 3, 'The paper just rubs? The new number is -2.25 mm.', ['Not yet', 'Yes, save'], stop=False)
g = P('MESHTEST', ''); g.head('Test print')
for i, (n, k) in enumerate((('PLA', 'pick'), ('PETG', 'panel'), ('TPU', 'panel'))): g.b(n, 16 + 153*i, 56, 142, 52, k, 'check' if k == 'pick' else None)
for i, (n, v) in enumerate((('Thickness', '0.20 mm'), ('Nozzle size', '0.40 mm'))): y = 118 + 58*i; g.t(n, 16, y + 34, 180, 'BIG_B'); g.b('', 200, y, 76, 52, 'panel', 'minus'); g.t(v, 280, y + 36, 104, 'BIG_B', al='c'); g.b('', 388, y, 76, 52, 'panel', 'plus')
g.t('Circles all over the bed', 16, 278, 230, 'BODY', 'DIM'); g.b('Start', 258, 240, 206, 64, 'sun')
g = P('SLOTS', '', suns=0); g.head('Stored maps')
for i, (n, h) in enumerate((('Map 1, PLA', 'In use'), ('Map 2, PETG', 'Stored'), ('Map 3', 'Empty'), ('Map 4', 'Empty'))): g.row(i, n, h, action=True, n=7)
g.arrows(1, 2)
g = P('POINTS', '', suns=0); g.head('Each point', right='save')
g.box(16, 56, 238, 238, 'SHADOW', None, 6, 'map, 10 x 10 fields of 22, gap 2'); g.area(16, 56, 238, 238, 'map'); g.card(270, 56, 194, 64, 'point'); g.t('Back left', 282, 80, 170, 'SMALL', 'DIM'); g.t('+0.04', 282, 110, 120, 'VALUE'); g.icon(428, 76, 'more', 24)
for n, x, y in (('left', 270, 128), ('right', 372, 128), ('up', 270, 182), ('down', 372, 182)): g.b('', x, y, 92, 48, 'panel', n)
g.b('Lower', 270, 240, 92, 64, f='BODY_B'); g.b('Higher', 372, 240, 92, 64, f='BODY_B')
# ------------------------------------------------------------------ settings
g = P('S_SPEED', 'list'); g.suns = 0; g.head('Speed', right='save')
for i, (n, h, v) in enumerate((('Print acceleration', 'Top acceleration limits it. Files set it too', '20000 mm/s²'), ('Travel acceleration', 'Top acceleration limits it. Files set it too', '500 mm/s²'), ('Retract acceleration', 'For pulling the filament back', '500 mm/s²'), ('Corner limit', 'Higher is faster, with more shaking', '0.08 mm'))): g.row(i, n, h, v, n=19)
g.arrows(1, 5)
g = P('S_HEAT', 'not in this printer', suns=0); g.head('Heat')
for i, (n, h, v, k) in enumerate((('Cooling fan', 'Air on the plastic', '0 %', None), ('Case fan', 'This printer does not report it', '-', 'off'), ('Case fan at rest', 'This printer does not report it', '-', 'off'), ('Case fan runs on', 'This printer does not report it', '-', 'off'))): g.row(i, n, h, v, k, n=17)
g.arrows(1, 5)
g = P('EDIT', ''); g.head('Top accel. filament'); g.t('No file can go above it', 16, 76, 448, 'BODY', 'DIM'); g.b('', 16, 86, 120, 64, 'panel', 'minus'); g.box(144, 86, 192, 64, 'SHADOW', None, 12, 'field'); g.t('20000', 144, 119, 192, 'H2', al='c'); g.t('mm/s²', 144, 144, 192, 'SMALL', 'DIM', 'c'); g.b('', 344, 86, 120, 64, 'panel', 'plus')
g.t('100 to 20000', 16, 171, 200, 'SMALL', 'DIM'); g.t('Max acceleration E, M201 E', 216, 171, 248, 'SMALL', 'DIM', 'r'); g.b('Type it', 16, 180, 219, 50); g.b('Normal: 5000', 245, 180, 219, 50); g.two('Cancel', 'Use it')
def sheet(state, title, items, chosen, page=None):
    g = P('SHEET', state, suns=0); g.head(title); n = len(items)
    for i, t in enumerate(items[:4]):
        w = 448 if n <= 4 and not page else 384; k = 'pick' if i == chosen else 'panel'; y = 56 + 62*i; g.area(16, y, w, 56, t); g.box(16, y, w, 56, KIND[k][0], KIND[k][1]); g.t(t, 32, y + 37, w - 70, 'BIG_B', KIND[k][2], what='choice')
        if k == 'pick': g.icon(16 + w - 42, y + 14, 'check', 28, 'BG')
    if page: g.arrows(*page)
sheet('4', 'Files on the stick', ['Newest first', 'Oldest first', 'A to Z', 'Z to A'], 0); sheet('8, page 2', 'Goes dim after', ['1 minute', '2 minutes', '5 minutes', '10 minutes'], 1, (2, 2))
g = P('SHEET', 'colours', suns=0); g.head('Colour of the filament')
for i, (n, c) in enumerate((('Green', '#6fd08c'), ('White', '#f4f8f5'), ('Black', '#30363a'), ('Grey', '#9aa5a8'), ('Red', '#e0524a'), ('Blue', '#4a86e0'), ('Yellow', '#ffd34d'), ('Orange', '#ff9a3d'))): x = 16 + 114*(i % 4); y = 56 + 126*(i // 4); g.area(x, y, 106, 122, n); g.box(x, y, 106, 122, KIND['pick' if i == 0 else 'panel'][0], KIND['pick' if i == 0 else 'panel'][1], 14); g.d.ellipse(((x + 25)*Z, (y + 18)*Z, (x + 81)*Z, (y + 74)*Z), fill=c, outline=COL['EDGE'], width=2*Z); g.t(n, x, y + 104, 106, 'BODY_B', 'BG' if i == 0 else 'TEXT', 'c')
g = P('BRIGHT', ''); g.head('Brightness')
for i, (n, a, v) in enumerate((('Now', '', '70 %'), ('When idle', '', '40 %'))): y = 72 + 74*i; g.t(n, 16, y + 38, 180, 'BIG_B'); g.b('', 200, y, 76, 58, 'panel', 'minus'); g.t(v, 280, y + 39, 104, 'VALUE', al='c'); g.b('', 388, y, 76, 58, 'panel', 'plus')
g.b('Good', 16, 240, 448, 64, 'sun')
ask('ASK', 'change', 'Change "Steps X"?', 'From 80 to 81. Changes the size of prints.', 'Change it', 'Back'); ask('ASK', 'expert', 'Nozzle P', 'Only change this if you know why.', 'Continue', 'Back', icon='warn'); ask('ASK', 'helper', 'This part is for your helper', 'Wrong values can damage the printer.', 'Continue', 'Back', icon='warn')
ask('ASK', 'factory', 'Back to factory values?', 'The nozzle height and the bed map are kept. Make a copy first.', 'Do it', 'Back', 'red', m='Copy first', icon='warn'); ask('ASK', 'emergency', 'Stop everything now?', 'The printer must be switched off and on afterwards.', 'Stop now', 'Back', 'red', icon='warn'); ask('ASK', 'delete', 'Delete Plant pot?', 'It cannot be brought back.', 'Delete', 'Keep it', 'red'); ask('ASK', 'filament', 'Is PETG in the printer?', 'The screen remembers PLA.', 'Yes, it is in', 'Change filament')
ask('ASK', 'measure for', 'Is the bed empty?', 'The sensor taps 100 places. About 12 minutes. The bed is heated for PLA, 60°.', 'Not yet', 'Measure', m='Other'); ask('ASK', 'turn off', 'Turn off the printer?', 'Then wait until this screen says that it is safe.', 'Back', 'Turn off')
def work(state, title, text, prog, bar=None, stop=True, draw=False):
    g = P('WORK', state, suns=0, stop=stop); g.head(title, back=False)
    if draw: g.box(16, 56, 206, 170, 'SHADOW', None, 14, 'drawing, draw()'); g.p(text, 238, 84, 226, 29, 4, 'BIG'); g.t(prog, 238, 214, 226, 'BODY_B')
    else:
        g.p(text, 16, 92, 448, 30, 3, 'BIG'); g.t(prog, 16, 186, 448, 'BODY_B')
        if bar is not None: g.bar(16, 204, 448, 16, bar)
    g.b('Emergency stop', 16, 240, 220, 64)
    if stop: g.b('Stop', 336, 240, 128, 64, 'panel', 'stop')
work('', 'Test job', 'It does something long.', 'About 3 min left', .12); work('no bar', 'Test job', 'It does something long.', 'Running for 0:05')
work('with a drawing', 'Measuring the corners', 'A small pin taps the bed. Keep your hands out.', '1 of 4', draw=True)
work('homing, stop pressed', 'Stopping', 'It finds its start first. Then it stops.', 'Running for 0:03', stop=False)
g = P('RESTART', '', suns=0); g.head('Stop and restart')
for i, (n, h) in enumerate((('Emergency stop', 'All off at once. Then switch it off'), ('Skip the waiting', 'Goes on without the heat'), ('Stop all moves', 'The head stops where it is'), ('Everything off', 'Heaters, fan and motors'))): g.row(i, n, h, action=True, n=6)
g.arrows(1, 2)
def write():
    """also called by check.py, so that the tests never compare with old drawings"""
    md = []
    for g in PAGES:
        md += ['', '**%s%s** (`layout/%s.png`)' % (g.pid, ', ' + g.state if g.state else '', g.name()), '', '| What | x, y, w, h or x, base, w | Font, colour | Words |', '| --- | --- | --- | --- |'] + ['| %s | %s | %s | %s |' % (r[0], r[1], r[2], r[3].replace('|', '/')) for r in g.rows]
    open(H + '/layouts.md', 'w', encoding='utf8', newline='\n').write('# Positions and words, made by layouts.py\n' + '\n'.join(md) + '\n')
    # for layoutIs(): b x y w h label, t x base w size words
    open(H + '/layouts.txt', 'w', encoding='utf8', newline='\n').write(''.join('= %s|%s\n' % (g.pid, g.state) + ''.join('%s %d %d %d %d %s\n' % (o[0], round(o[1]), round(o[2]), round(o[3]), round(o[4]), o[5]) for o in g.out) for g in PAGES))
if __name__ == '__main__':
    bad = 0
    for g in PAGES:
        g.end(); bad += len(g.bad)
        for b in g.bad: print('  -', g.name() + ':', b)
    write()
    print('layouts: %d drawings of %d pages, %d texts and buttons measured, problems %d' % (len(PAGES), len({g.pid for g in PAGES}), sum(len(g.rows) for g in PAGES), bad)); sys.exit(bad > 0)
