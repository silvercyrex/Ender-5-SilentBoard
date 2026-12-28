# Builds the content of the screen's flash chip (fonts and icons) from BTT's own update files
import glob, os, re, struct, sys

user, theme, out = sys.argv[1:4]
size = 0x1000000
flash = bytearray(b'\xff' * size)

LOGO, UNI, ASCII, LARGE, F816 = 0x4B000, 0x480000, 0x1000, 0x3000, 0x1000
word = LOGO
byte = word + UNI
large = byte + ASCII
f816 = large + LARGE
custom = f816 + F816 + 0x1000 + 0x16000 + 0x1000 + 0x1000 + 0x5000
icon0 = custom + 0x5000

def put(addr, data):
    flash[addr:addr + len(data)] = data

def bmp(path):
    d = open(path, 'rb').read()
    off, = struct.unpack_from('<I', d, 10)
    w, h = struct.unpack_from('<ii', d, 18)
    bits, = struct.unpack_from('<H', d, 28)
    n = bits // 8
    row = (w * n + 3) // 4 * 4
    o = bytearray(struct.pack('<HH', w, abs(h)))
    for y in range(abs(h)):
        r = off + row * (h - 1 - y if h > 0 else y)
        for x in range(w):
            b, g, rr = d[r + x * n:r + x * n + 3]
            o += struct.pack('>H', (rr >> 3) << 11 | (g >> 2) << 5 | b >> 3)
    return bytes(o)

font = os.path.join(theme, 'font')
for name, addr in (('word_unicode.fon', word), ('byte_ascii.fon', byte), ('large_byte_ascii.fon', large), ('8x16_byte_ascii.fon', f816)):
    put(addr, open(os.path.join(font, name), 'rb').read())

icons = re.findall(r'^X_ICON *\((\w+)\)', open(os.path.join(user, 'API/icon_list.inc')).read(), re.M)
files = {os.path.splitext(os.path.basename(p))[0].lower(): p for p in glob.glob(os.path.join(theme, 'bmp', '*.bmp'))}
missing = [n for n in icons if n.lower() not in files]
for i, n in enumerate(icons):
    if n.lower() in files:
        put(icon0 + i * 0x5000, bmp(files[n.lower()]))
put(0, bmp(files['logo']))
if 'infobox' in files:
    put(icon0 + (len(icons) + 1) * 0x5000, bmp(files['infobox']))
if missing:
    print('no picture for', missing)
open(out, 'wb').write(flash)
