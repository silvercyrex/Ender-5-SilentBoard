"""Checks assets/TFT35/ui.bin and the headers in UI/ that belong to it. Needs Pillow.
   python test_assets.py <work folder>"""
import hashlib, os, re, struct, subprocess, sys, zlib
sys.dont_write_bytecode = True
H = os.path.dirname(os.path.abspath(__file__)); T = os.path.dirname(H); A = T + '/assets'
if len(sys.argv) != 2: sys.exit(__doc__)
W = os.path.abspath(sys.argv[1]); sys.path[:0] = [T + '/design', A]
import draw
from art import ART
from icons import ICON
from pages import ROWS
bad = 0
def check(ok, what):
    global bad; bad += not ok; print('%-6s %s' % ('ok' if ok else 'FAILED', what))
def make(name, change=''):
    """runs make_ui.py, with another list of rows or pictures if wanted"""
    out = '%s/%s' % (W, name); os.makedirs(out, exist_ok=True)
    code = 'import sys, runpy; sys.dont_write_bytecode = True; sys.path[:0] = [%r, %r]; import pages, art, icons; %s; sys.argv = ["make_ui.py", %r]; runpy.run_path(%r)' % (T + '/design', A, change or 'pass', out, A + '/make_ui.py')
    r = subprocess.run([sys.executable, '-c', code], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode: sys.exit(r.stdout)
    return out
read = lambda p: open(p, 'rb').read()
ids = lambda d: re.search(r'UI_ASSET_IDS\s+(0x[0-9A-F]+)', open(d + '/ui_assets.h').read()).group(1)

a = make('same'); files = ('ui_assets.h', 'ui_art.inc', 'ui_builtin.h', 'ui_corner.h')
check(read(a + '/TFT35/ui.bin') == read(A + '/TFT35/ui.bin'), 'TFT35/ui.bin is what make_ui.py makes now')
for f in files: check(read(a + '/' + f) == read(T + '/UI/' + f), f + ' is what make_ui.py makes now')

d = read(A + '/TFT35/ui.bin'); magic, fmt, hs, size, crc, idh, fo, io, fn, icn = struct.unpack('<4sHHIIIIIHH', d[:32]); help_, = struct.unpack('<I', d[36:40])
check(magic == b'E5UI' and hs == 64 and size == len(d) and zlib.crc32(d[64:]) == crc and zlib.crc32(d[:60]) == struct.unpack('<I', d[60:64])[0], 'head and checksums')
check(len(d) <= 0x100000, '%d of 1048576 bytes' % len(d)); check('0x%08X' % idh == ids(T + '/UI'), 'the ids of the file and of the program are the same')
check(all(o + (w + 1) // 2 * h <= len(d) for o, w, h in struct.iter_unpack('<IHH', d[io:io + 8 * icn])), 'all %d masks lie inside of the file' % icn)

text = lambda o: d[help_ + o:d.index(b'\0', help_ + o)].decode(); at = [struct.unpack('<HH', d[help_ + 4 * i:help_ + 4 * i + 4]) for i in range(len(ROWS))]
check(all(text(at[i][0]) == r[3] and text(at[i][1]).startswith(r[13]) for i, r in enumerate(ROWS)), 'help line and usual name of all %d rows' % len(ROWS))
check(max(len(text(o)) for q in at for o in q) < 64, 'no help text is longer than 63 letters')
hid = zlib.crc32('\n'.join('|'.join((r[0], r[4], r[2], r[3], r[13])) for r in ROWS).encode())
check('0x%08X' % hid in read(T + '/UI/SettingsTable.inc').decode(), 'UI_HELP_ID of SettingsTable.inc belongs to the same rows')

check(ids(make('rows', 'R = pages.ROWS; R[3], R[4] = R[4], R[3]')) != ids(a), 'two rows change places: the old file is refused')
check(ids(make('art', 'P = art.ART; P[3], P[4] = P[4], P[3]')) != ids(a), 'two pictures change places: the old file is refused')
check(ids(make('icon', 'D = icons.ICON; k = list(D); v = D.pop(k[5]); D[k[5]] = v')) != ids(a), 'an icon changes its place: the old file is refused')

for n, w, h, f, _ in ART:
    p = draw.Pic(w, h); f(p); L = p.done()
    if w > 255 or h > 255 or len(L) > 40: check(False, 'picture %s: %d x %d, %d layers' % (n, w, h, len(L)))
    for c, x, y, m in L:                                             # nothing gets lost when a layer is cut into pieces
        from PIL import Image
        q = lambda im: bytes((v * 15 + 127) // 255 for v in im.tobytes()); whole, parts = Image.new('L', (w, h)), Image.new('L', (w, h)); whole.paste(m, (x, y))
        for i, j, k, l, t in draw.tiles(m, x, y): parts.paste(t if t else 255, (i, j, i + k, j + l))
        if q(whole) != q(parts): check(False, 'picture %s: the pieces are not the whole layer' % n)
for n, s in ICON.items():
    for z in (24, 28, 32, 38):
        m = draw.icon(s, z); b = m.getbbox()
        if not b or b[0] < 1 and m.crop((0, 0, 1, z)).getextrema()[1] > 200: check(False, 'icon %s %d is cut at the edge' % (n, z))
print('%d wrong' % bad if bad else 'all good'); sys.exit(bad > 0)
