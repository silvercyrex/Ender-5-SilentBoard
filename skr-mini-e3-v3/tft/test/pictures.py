# Turns the .ppm pictures into .png and puts groups of them on one sheet. Only standard Python
import glob, os, struct, sys, zlib

def read(p):
    d = open(p, 'rb').read()
    head, data = d.split(b'\n', 1)
    _, w, h, _ = head.split()
    return int(w), int(h), data

def write(p, w, h, data):
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    raw = b''.join(b'\0' + data[y * w * 3:(y + 1) * w * 3] for y in range(h))
    open(p, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

folder = sys.argv[1]
if len(sys.argv) == 2:
    for p in glob.glob(folder + '/*.ppm'): write(p[:-3] + 'png', *read(p))
else:  # pictures.py <folder> <sheet.png> <columns> <names...>
    cols, names = int(sys.argv[3]), sys.argv[4:]
    rows = -(-len(names) // cols)
    W, H, G = 480, 320, 8
    w, h = cols * (W + G), rows * (H + G)
    out = bytearray(b'\xff\x00\xff' * (w * h))
    for i, n in enumerate(names):
        _, _, d = read('%s/%s.ppm' % (folder, n))
        for y in range(H):
            o = ((i // cols * (H + G) + y) * w + i % cols * (W + G)) * 3
            out[o:o + W * 3] = d[y * W * 3:(y + 1) * W * 3]
    write(sys.argv[2], w, h, bytes(out))
