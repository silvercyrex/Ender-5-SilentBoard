"""Reads QR codes like a phone does, written from the standard and not from qr.c: finds the marks, takes the mask from the format bits,
walks over the data and proves the error correction. run.py gives it what link.exe prints: "QR <text>" and 25 lines of 0 and 1."""
import sys

def log_tables():
    exp, x = [], 1
    for _ in range(255):
        exp.append(x); x <<= 1
        if x & 256: x ^= 0x11D
    return exp, {v: i for i, v in enumerate(exp)}
EXP, LOG = log_tables()

def read(rows):
    n = len(rows); m = [[c == '1' for c in r] for r in rows]                      # m[y][x]
    assert n == 25 and all(len(r) == n for r in m), 'size'
    big = ['1111111', '1000001', '1011101', '1011101', '1011101', '1000001', '1111111']
    for x, y in ((0, 0), (n - 7, 0), (0, n - 7)):
        assert [r[x:x + 7] for r in rows[y:y + 7]] == big, 'corner mark'
        for i in range(-1, 8):                                                   # the light border
            for a, b in ((x + i, y - 1), (x + i, y + 7), (x - 1, y + i), (x + 7, y + i)):
                if 0 <= a < n and 0 <= b < n: assert not m[b][a], 'border of a mark'
    assert [r[16:21] for r in rows[16:21]] == ['11111', '10001', '10101', '10001', '11111'], 'small mark'
    assert all(m[6][i] == (i % 2 == 0) and m[i][6] == (i % 2 == 0) for i in range(8, n - 8)), 'lines of dots'
    assert m[n - 8][8], 'dark point'
    # format: 15 bits, twice. First bit is the highest one
    one = [(0, 8), (1, 8), (2, 8), (3, 8), (4, 8), (5, 8), (7, 8), (8, 8), (8, 7), (8, 5), (8, 4), (8, 3), (8, 2), (8, 1), (8, 0)]
    two = [(8, n - 1 - i) for i in range(7)] + [(n - 8 + i, 8) for i in range(8)]
    f = [int(''.join('1' if m[y][x] else '0' for x, y in p), 2) for p in (one, two)]
    assert f[0] == f[1], 'the two copies of the format differ'
    f = f[0] ^ 0b101010000010010; rest = f
    for i in range(14, 9, -1):
        if rest >> i & 1: rest ^= 0b10100110111 << i - 10
    assert rest == 0, 'format bits'
    level, mask = f >> 13, f >> 10 & 7
    assert level == 0, 'not level M'
    flip = [lambda i, j: (i + j) % 2 == 0, lambda i, j: i % 2 == 0, lambda i, j: j % 3 == 0, lambda i, j: (i + j) % 3 == 0, lambda i, j: (i // 2 + j // 3) % 2 == 0,
            lambda i, j: i * j % 2 + i * j % 3 == 0, lambda i, j: (i * j % 2 + i * j % 3) % 2 == 0, lambda i, j: ((i + j) % 2 + i * j % 3) % 2 == 0][mask]
    fixed = lambda x, y: (x < 9 and y < 9) or (x >= n - 8 and y < 9) or (x < 9 and y >= n - 8) or x == 6 or y == 6 or (16 <= x < 21 and 16 <= y < 21)
    bits, x, up = [], n - 1, True
    while x > 0:
        if x == 6: x -= 1
        for y in (range(n - 1, -1, -1) if up else range(n)):
            for a in (x, x - 1):
                if not fixed(a, y): bits.append(m[y][a] ^ flip(y, a))
        x -= 2; up = not up
    assert len(bits) == 359, len(bits)
    assert not any(bits[352:]), 'last points'
    code = [int(''.join('1' if b else '0' for b in bits[i:i + 8]), 2) for i in range(0, 352, 8)]
    for k in range(16):                                                          # every one of the 16 sums must be 0
        s = 0
        for c in code: s = (EXP[(LOG[s] + k) % 255] if s else 0) ^ c
        assert s == 0, 'error correction'
    b = ''.join('%08d' % int(bin(c)[2:]) for c in code[:28])
    assert b[:4] == '0100', 'kind'
    size = int(b[4:12], 2); text = bytes(int(b[12 + 8 * i:20 + 8 * i], 2) for i in range(size)); rest = b[12 + 8 * size:]
    assert rest[:4] == '0000', 'end'
    fill = rest[4:]; assert all(int(fill[i:i + 8], 2) == (0xEC, 0x11)[i // 8 % 2] for i in range(0, len(fill), 8)), 'filling'
    return text.decode('ascii')

if __name__ == '__main__':
    lines = sys.stdin.read().split('\n'); n = 0
    for i, l in enumerate(lines):
        if not l.startswith('QR '): continue
        got = read([r.strip() for r in lines[i + 1:i + 26]]); n += 1
        if got != l[3:].strip(): sys.exit('FAIL the QR code says "%s", not "%s"' % (got, l[3:]))
    if not n: sys.exit('FAIL no QR code')
    print('QR codes read back: %d, all right' % n)
