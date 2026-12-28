"""Looks at the files for the cards before somebody copies them. build.ps1 runs it at the end.
   python cards.py <folder with Screen and Printer>     a folder that is not there is left out
The screen: exactly one firmware, config.ini, and a whole ui.bin that this firmware accepts. The printer: firmware.bin. Both: the program fits into the chip.
"""
import glob, os, struct, sys, zlib

bad = []
def need(ok, text):
    print('   %s %s' % ('ok  ' if ok else 'BAD ', text))
    if not ok: bad.append(text)

def program(data, ram, start, most, name):
    stack, reset = struct.unpack('<II', data[:8])  # the first two numbers of every program for these chips
    need(stack >> 24 == ram and start <= reset < start + len(data), '%s is a program for the address %X' % (name, start))
    need(len(data) <= most, '%s: %d of %d bytes' % (name, len(data), most))

if len(sys.argv) != 2: sys.exit(__doc__)
folder = sys.argv[1]
screen, printer = folder + '/Screen', folder + '/Printer'
if os.path.isdir(screen):
    found = glob.glob(screen + '/BIGTREE*.bin')
    need(len(found) == 1, 'one firmware in Screen')
    need(os.path.exists(screen + '/config.ini'), 'config.ini')
    pictures = open(screen + '/TFT35/ui.bin', 'rb').read()
    magic, form, head, size, crc, ids = struct.unpack('<4sHHIII', pictures[:20])
    need(magic == b'E5UI' and size == len(pictures) and crc == zlib.crc32(pictures[head:]), 'ui.bin is whole, %d bytes' % size)
    for f in found:
        data = open(f, 'rb').read()
        program(data, 0x20, 0x8008000, 224000, os.path.basename(f))
        need(data.count(struct.pack('<I', ids)) >= 1, 'ui.bin %08X and the firmware belong together' % ids)
if os.path.isdir(printer):
    # LPC1768 of the SKR V1.3: behind its start program of 16 KB, before the 32 KB for the settings
    program(open(printer + '/firmware.bin', 'rb').read(), 0x10, 0x4000, (512 - 16 - 32) * 1024, 'firmware.bin')
sys.exit(bool(bad))
