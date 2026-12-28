"""The pictures of the touch screen: more than one colour, one function each. New ones go to the end of ART.

Signs on C_ICE and C_HOT are C_BG: dark in the dark theme and white in the light one.

Colours are the names of UI_COLOR in ui.h without C_. FILAMENT is the colour of the filament that the page gives.
They stand free on the page (C_BG), no box behind them. Line width 3, border of the bed 2, arrows 5, all as in the approved drawings."""
import math
from draw import Pic, Space, shade

FIL, FILD = 'FILAMENT', shade('FILAMENT', -10)

# ---------------------------------------------------------------- parts that stand in several pictures
def nozzle(p, cx, y, hot='HOT', neck=True):
    """neck and nozzle, 44 high, the tip is at y + 44"""
    if neck: p.box('PANEL2', cx - 24, y, 48, 24, 4, 'DIM')
    p.poly(hot, [(cx - 18, y + 27), (cx + 18, y + 27), (cx + 18, y + 33), (cx + 6, y + 44), (cx - 6, y + 44), (cx - 18, y + 33)])

def head(p, cx, y, hot='HOT', fil=None, lever=True, wheels=True):
    """the head from the front, 94 high. fil: where the filament begins and ends"""
    if lever: p.line('DIM', [(cx - 42, y + 11), (cx - 82, y - 12)], 10)
    p.box('PANEL2', cx - 47, y, 94, 47, 8, 'DIM')
    if wheels:
        for x in (cx - 20, cx + 20): p.oval('DIM', x, y + 23.5, 14.5); p.oval('BG', x, y + 23.5, 11.5)
    if fil: p.box(FIL, cx - 6, fil[0], 12, fil[1] - fil[0])
    nozzle(p, cx, y + 50, hot)

def plate(p, x, y, w=192, h=54, lean=17):
    """the bed, seen as in "Measuring the bed" """
    def q(i, k): return [(x + i + k, y + h - i), (x + w - lean - i + k * .3, y + h - i), (x + w - i - k, y + i), (x + lean + i - k * .3, y + i)]
    p.poly('EDGE', q(0, 0)); p.poly('SHADOW', q(2, .4))

def sparkle(p, x, y, r, c='ICE'):
    q = r * .22; p.poly(c, [(x, y - r), (x + q, y - q), (x + r, y), (x + q, y + q), (x, y + r), (x - q, y + q), (x - r, y), (x - q, y - q)])

# ---------------------------------------------------------------- models
def block(p, k, y):
    """a print that could be anything: a block with cut corners, in facets like the other models"""
    s = Space(p, 26, 24, k, p.w / 2, y); a, c, h, t, i = .5, .17, .86, 1.0, .13
    def ring(a, c): return [(-a + c, -a), (a - c, -a), (a, -a + c), (a, a - c), (a - c, a), (-a + c, a), (-a, a - c), (-a, -a + c)]
    lo, hi = ring(a, c), ring(a - i, c - i * .4)
    tone = {0: 0, 1: -7, 2: -13, 7: 4}
    for n in (2, 7, 1, 0):  # what can be seen from here
        m = (n + 1) % 8; f = tone[n]
        # each face is 1 px larger and lies under the next one: else the page shines through between them as a line of dots
        s.face(shade(FIL, f), (*lo[n], 0), (*lo[m], 0), (*lo[m], h), (*lo[n], h), grow=1)
        s.face(shade(FIL, 5 if n == 1 else f + 5), (*lo[n], h), (*lo[m], h), (*hi[m], t), (*hi[n], t), grow=1)  # the small corner as its neighbour, alone it is only a spot
    s.face(shade(FIL, 9), *[(*q, t) for q in hi])

def model(p): block(p, 107.2, 117.8)
def model_s(p): block(p, 64.8, 71.7)

# ---------------------------------------------------------------- first layer: three lines of plastic, cut through
def first(gap, w, h, dist, tip):
    def f(p):
        p.box('EDGE', 4, 72, 134, 7)
        for i in range(3): p.box(FIL, 71 - w / 2 + (i - 1) * dist, 72 - h, w, h, min(w, h) / 2)
        x = 71 + dist; y = tip; p.box('DIM', x - 13, y - 35, 26, 12, 2); p.poly('DIM', [(x - 13, y - 20), (x + 13, y - 20), (x + 13, y - 12), (x + 5, y), (x - 5, y), (x - 13, y - 12)])
    return f

# ---------------------------------------------------------------- filament
def fil_warm(p):
    head(p, 88, 40, fil=(0, 98))
    p.box('DIM', 158, 10, 26, 98, 13); p.oval('DIM', 171, 117, 22); p.box('BG', 161, 13, 20, 96, 10); p.oval('BG', 171, 117, 19)
    p.oval('HOT', 171, 117, 14); p.box('HOT', 166, 44, 10, 70, 5)
    p.line('DIM', 'M191 32.500h8M191 50.500h8M191 68.500h8', 3)

def fil_out(p):
    head(p, 104, 52); p.box('BG', 98, 55, 12, 41); p.poly(FIL, [(98, 0), (110, 0), (110, 37), (98, 43)]); p.arrow('TEXT', 135.5, 40, 135.5, 7.5)

def fil_in(p):
    head(p, 104, 52, fil=(0, 110)); p.arrow('TEXT', 135.5, 6, 135.5, 38.5); p.arrow('TEXT', 22.5, 5, 22.5, 26.5, head=8)

def fil_colour(p):
    p.box('PANEL2', 69, 2, 68, 34, 5, 'DIM'); p.box(FIL, 97, 2, 12, 31); p.poly('HOT', [(77, 40), (129, 40), (129, 49), (112, 65), (94, 65), (77, 49)])
    def loop(c, y, rx, ry=8): p.line(c, [(103 + rx * math.cos(math.radians(a)), y + ry * math.sin(math.radians(a))) for a in range(0, 361, 6)], 9)
    loop('EDGE', 133, 46); loop('EDGE', 123, 38); loop(FIL, 113, 30); p.line(FIL, 'M103 69V96c0 12 14 9 24 14', 9)

# ---------------------------------------------------------------- measure the extruder
def short_head(p): p.at(116, 80, .72); head(p, 0, 0, fil=(-111, 66), lever=False); p.at()
def mark(p):
    short_head(p); p.box('TEXT', 105, 33, 22, 4, 2)
    p.box('ICE', 72, 34, 24, 3, 1); p.box('ICE', 72, 77, 24, 3, 1); p.arrow('ICE', 84.5, 40, 84.5, 74, 3, 6, True); p.text('TEXT', 68, 64, '120 mm', 20, 'rs')
    a = math.radians(-24); r = lambda u, v: (130 + u * math.cos(a) - v * math.sin(a), 34 + u * math.sin(a) + v * math.cos(a))
    p.poly('TEXT', [r(2, 0), r(15, -6), r(15, 6)]); p.poly('SUN', [r(17, -6), r(56, -6), r(56, 6), r(17, 6)]); p.poly('DIM', [r(58, -6), r(67, -6), r(67, 6), r(58, 6)])
def push(p):
    p.box('EDGE', 105, 9, 22, 4, 2); short_head(p); p.box('TEXT', 105, 60, 22, 4, 2); p.arrow('TEXT', 145.5, 13, 145.5, 60)

# ---------------------------------------------------------------- nozzle height
def height_ready(p):
    plate(p, 6, 90, 194, 56, 18); q = [(58, 137), (122, 137), (132, 105), (68, 105)]; p.poly('WHITE', q)
    p.poly(shade('WHITE', -8), [(70, 129), (110, 129), (110.6, 127), (70.6, 127)]); p.poly(shade('WHITE', -8), [(73, 120), (113, 120), (113.6, 118), (73.6, 118)])
    nozzle(p, 103, 26, 'DIM'); sparkle(p, 146, 34, 13); sparkle(p, 166, 58, 8); sparkle(p, 62, 58, 9)

def height_home(p):
    plate(p, 6, 90, 194, 56, 18); nozzle(p, 118, 24, 'DIM'); p.arrow('TEXT', 80, 38.5, 38, 38.5); p.arrow('TEXT', 172.5, 84, 172.5, 46)  # the head goes to the side, but it is the bed that comes up

def under(p, s):
    """nozzle, paper and bed from the side"""
    p.at(0, 0, s); p.box('EDGE', 3, 81, 144, 9, 2)
    pts = [(20, 77)] + [(100 + 40 * math.sin(math.radians(t)), 77 - 30 * (1 - math.cos(math.radians(t)))) for t in range(0, 66, 3)]
    p.line('EDGE', pts, 6); p.line('WHITE', pts, 3.4); nozzle(p, 58, 30, 'DIM'); p.at()

def height_paper(p): under(p, 1); p.arrow('TEXT', 96, 38.5, 140, 38.5, 5, 8, True)
def height_check(p): under(p, 1.37); p.oval('ICE', 162, 34, 27); p.line('BG', 'M149.500 35l9 9.500 16.500-19', 6)

# ---------------------------------------------------------------- bed
def bed_top(p):
    p.box('SHADOW', 1, 1, 142, 162, 12, 'EDGE', 2)
    for x in (25, 119):
        for y in (25, 139): p.ring('PANEL2', x, y, 18, 2)
    p.text('DIM', 72, 146, 'Front', 20, 'ms')

def bed_side(p): plate(p, 0, 96, 206, 74, 24)

# ---------------------------------------------------------------- vibration test: the sensor is on the head
def sensor_head(p, cx, y):
    head(p, cx, y, 'DIM', lever=False, wheels=False)
    p.box('ICE', cx - 2, 0, 4, y + 10); p.box('ICE', cx - 21, y + 8, 42, 31, 4); p.box('BG', cx - 7, y + 18, 14, 14, 2)
    for i in range(4): p.box('BG', cx - 16 + 10 * i - (i > 1), y + 11, 3, 3, 1)

def shake_x(p):
    plate(p, 6, 98, 194, 48, 15); sensor_head(p, 103, 20)
    for s in (-1, 1): p.arrow('TEXT', 103 + 60 * s, 43.5, 103 + 94 * s, 43.5)

def shake_y(p):
    plate(p, 6, 98, 194, 48, 15); sensor_head(p, 103, 20); p.arrow('TEXT', 164, 66, 182, 18); p.arrow('TEXT', 42, 22, 24, 70)

# ---------------------------------------------------------------- the printer
def printer(p):
    s = Space(p, 28, 15, 97, 103, 130); C = 'DIM'; t = .075; W, D, H, B = .5, .5, 1.13, .19
    def post(x, y): s.box(C, x, y, B, x + t, y + t, H - t, 0, -7, -16)
    post(-W, D - t); post(W - t, D - t)
    s.box(C, -W, D - t, H - t, W, D, H, 0, -7, -16)
    s.box('EDGE', -W, -D, 0, W, D, B, 3, -4, -14)
    s.box('EDGE', -.36, -.36, .36, .36, .36, .41, 8, -4, -14)
    m = Space(p, 28, 15, 97, *s.p(0, 0, .41)); m.box(FIL, -.15, -.15, 0, .15, .15, .30, 7, -2, -12)
    s.box(C, -W, -D + t, H - t, -W + t, D - t, H, 0, -7, -16); s.box(C, W - t, -D + t, H - t, W, D - t, H, 0, -7, -16)
    s.box('EDGE', -W + t, -.03, H - t * .9, W - t, .03, H - t * .1, 3, -4, -14)
    s.box('ICE', -.12, -.14, .84, .12, .02, 1.10, 0, -5, -12)
    x, y = s.p(0, -.06, .84); p.poly('HOT', [(x - 7, y), (x + 7, y), (x + 3, y + 7), (x - 3, y + 7)])
    post(-W, -D); post(W - t, -D); s.box(C, -W, -D, H - t, W, -D + t, H, 0, -7, -16)
    s.face('INK', (-.40, -D, .035), (-.08, -D, .035), (-.08, -D, .155), (-.40, -D, .155)); s.face('SUN', (-.375, -D, .058), (-.25, -D, .058), (-.25, -D, .132), (-.375, -D, .132), grow=0)

def switch(p):
    p.box('SHADOW', 66, 0, 130, 236, 14); p.box('PANEL2', 80, 14, 102, 104, 8); p.box('ICE', 80, 118, 102, 104, 8)
    p.line('DIM', 'M131 46v38', 8); p.ring('BG', 131, 170, 19, 8); p.arrow('TEXT', 6, 170.5, 52, 170.5, 9, 18)

# ---------------------------------------------------------------- things
def spool(p):
    """the spool from the front, for the start page"""
    k = p.w / 58; c = p.w / 2; p.oval(FIL, c, c, 28.5 * k)
    for r in (22, 16.5): p.ring(FILD, c, c, r * k, 2)
    p.oval('PANEL2', c, c, 10.5 * k); p.cut('oval', c, c, 4.6 * k)

def spool_big(p):
    cx, cy, d = 76, 74, 34; R, r = 70, 24; e = .80  # e: how round it looks from the side
    p.line(FIL, 'M112 18C170 14 196 34 196 74V142', 9)
    p.oval('EDGE', cx + d, cy, R * e, R); p.oval('PANEL2', cx + d, cy, R * e - 3, R - 3)
    q = 56; p.oval(FILD, cx + d - 5, cy, q * e, q); p.box(FILD, cx + 4, cy - q, d - 9, 2 * q)
    for i in range(1, 4): x = cx + 3 + i * 6.4; p.line(shade(FIL, -4), [(x + q * e * math.sin(math.radians(t)), cy - q * math.cos(math.radians(t))) for t in range(2, 179, 4)], 3)
    p.oval('EDGE', cx, cy, R * e, R); p.oval('PANEL2', cx, cy, R * e - 3, R - 3)
    p.oval('EDGE', cx, cy, r * e + 3, r + 3); p.oval('BG', cx, cy, r * e, r)
    for t in range(0, 360, 60):
        t = math.radians(t + 30); p.oval('EDGE', cx + 44 * e * math.cos(t), cy + 44 * math.sin(t), 8 * e, 8)

def stick(p):
    p.box('PANEL2', 2, 22, 122, 104, 10, 'DIM'); p.box('BG', 14, 34, 98, 80, 4); p.box('SUN', 20, 40, 44, 58, 4); p.box('EDGE', 70, 40, 36, 26, 4); p.box('EDGE', 70, 72, 36, 26, 4)
    p.box('DIM', 136, 60, 20, 28, 2); p.box('BG', 142, 65, 6, 6); p.box('BG', 142, 77, 6, 6); p.box('ICE', 156, 53, 48, 42, 7); p.arrow('TEXT', 194, 31.5, 144, 31.5)

def send(p):
    p.box('DIM', 26, 6, 154, 106, 10); p.box('BG', 32, 12, 142, 94, 5); p.poly('EDGE', [(6, 120), (200, 120), (190, 136), (16, 136)], 2); p.box('DIM', 82, 118, 42, 6, 3)
    p.arrow('ICE', 103, 90, 103, 32, 9, 18)

def message(p):
    tail = [(30, 70), (56, 70), (30, 95)]; p.box('DIM', 2, 2, 116, 76, 14); p.poly('DIM', tail, 3); p.box('PANEL2', 5, 5, 110, 70, 11); p.poly('PANEL2', tail)
    p.line('TEXT', 'M26 29H94M26 50H70', 6)

def problem(p): p.poly('HOT', [(60, 12), (112, 98), (8, 98)], 7); p.line('BG', 'M60 38V66', 10); p.oval('BG', 60, 84, 6)

def folder(p): p.poly('EDGE', [(4, 8), (32, 8), (40, 17), (84, 17), (84, 60), (4, 60)], 4); p.box('ICE', 0, 26, 88, 46, 6)

# name, width, height, function, what it shows. The order is the order in the file
ART = [
    ('MODEL', 130, 144, model, 'any print, for a file without a picture. As high as the picture, so it can fill from below'),
    ('MODEL_S', 80, 88, model_s, 'the same, small, for the cards of FILES and STICK'),
    ('FIRST_FAR', 142, 84, first(0, 32, 32, 43, 36), 'first layer: nozzle too far'),
    ('FIRST_GOOD', 142, 84, first(0, 42, 22, 42, 48), 'first layer: good'),
    ('FIRST_CLOSE', 142, 84, first(0, 44, 8, 44, 63), 'first layer: nozzle too close'),
    ('FIL_WARM', 206, 148, fil_warm, 'filament 1: the nozzle gets warm'),
    ('FIL_OUT', 206, 148, fil_out, 'filament 2: pull the old one out'),
    ('FIL_IN', 206, 148, fil_in, 'filament 3: squeeze the lever, push the new one in'),
    ('FIL_COLOUR', 206, 148, fil_colour, 'filament 4: does the new colour come out?'),
    ('SPOOL_BIG', 206, 148, spool_big, 'which filament is in?'),
    ('MARK', 206, 148, mark, 'measure the extruder: mark 120 mm above the head'),
    ('PUSH', 206, 148, push, 'measure the extruder: 100 mm are pushed in'),
    ('HEIGHT_READY', 206, 148, height_ready, 'nozzle height 1: clean nozzle, empty bed, sheet of paper'),
    ('HEIGHT_HOME', 206, 148, height_home, 'nozzle height 2: the head finds its start'),
    ('HEIGHT_PAPER', 150, 96, height_paper, 'nozzle height 3: paper to and fro under the nozzle'),
    ('HEIGHT_CHECK', 206, 148, height_check, 'nozzle height 4: is it right?'),
    ('BED_TOP', 144, 164, bed_top, 'the bed from above. Put I_KNOB on its corners, see README'),
    ('BED_SIDE', 206, 170, bed_side, 'the empty bed of "Measuring the bed". Use uiArtMeasuring(), it draws the points and the sensor'),
    ('SHAKE_X', 206, 148, shake_x, 'vibration test: left and right'),
    ('SHAKE_Y', 206, 148, shake_y, 'vibration test: front and back'),
    ('PRINTER', 206, 148, printer, 'the printer, for the start. Pale (done 0): the printer is off or silent'),
    ('SWITCH', 196, 236, switch, 'you can switch off now'),
    ('SPOOL', 58, 58, spool, 'card Filament of HOME, in the colour of the filament'),
    ('SPOOL_S', 48, 48, spool, 'cards of FILPICK and rows of KINDS'),
    ('STICK', 206, 148, stick, 'put the USB stick into the screen'),
    ('SEND', 206, 148, send, 'send a print from the computer'),
    ('MESSAGE', 120, 104, message, 'message, or no messages'),
    ('PROBLEM', 120, 112, problem, 'something is wrong'),
    ('FOLDER', 88, 72, folder, 'a folder on the stick'),
]
