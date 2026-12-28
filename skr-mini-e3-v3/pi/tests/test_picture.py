"""The small pictures for the screen, and what happens with broken ones."""

import os
import random
import struct
import unittest
import zlib

from fake_octoprint import MODELS, model
from fakes import pw

picture = pw.picture


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def png(width, height, rows, colour=6, depth=8, laced=0):
    """rows: bytes with the filter number in front of each row"""
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, colour, 0, 0, laced))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def plain(width, height, point):
    """point(x, y) gives red, green, blue, alpha"""
    return png(width, height, b"".join(b"\0" + bytes(v for x in range(width) for v in point(x, y)) for y in range(height)))


class Pictures(unittest.TestCase):
    def test_example_prints(self):
        """The same bytes as the example pictures that the tests of the screen use."""
        for name in ("pot", "stand", "hook"):
            for size, (most_wide, most_high) in picture.BOXES.items():
                with self.subTest(name, size=size):
                    data = picture.make(model(name), size)
                    with open(os.path.join(MODELS, "%s-%s.pic" % (name, size)), "rb") as file:
                        self.assertEqual(data, file.read())
                    width, height, palette, numbers = picture.unpack(data)
                    self.assertTrue(width == most_wide or height == most_high)
                    self.assertLessEqual((width, height), (most_wide, most_high))
                    self.assertEqual(len(palette), 15)
                    self.assertTrue(any(numbers[:width]) and any(numbers[-width:]))      # no empty border

    def test_a_flat_area_has_one_colour(self):
        """Shrinking gives 147.9999 beside 148.0. That was a pattern of dots."""
        for colour in ((148, 100, 52), (111, 208, 140), (3, 4, 251)):
            data = picture.make(plain(290, 251, lambda x, y: colour + (255,)), "L")
            _, _, palette, numbers = picture.unpack(data)
            self.assertEqual((len(palette), set(numbers)), (1, {1}))
            self.assertEqual(palette[0][1], 255)

    def test_dark_edges_are_bright_again(self):
        """OrcaSlicer multiplies the colour with alpha."""
        def point(x, y):
            alpha = 128 if x < 20 else 255
            return 200 * alpha // 255, 100 * alpha // 255, 40 * alpha // 255, alpha
        _, _, palette, numbers = picture.unpack(picture.make(plain(100, 90, point), "S"))
        (edge, soft), (inside, solid) = palette
        self.assertEqual((numbers[0], numbers[50], soft, solid), (1, 2, 128, 255))
        for shift, bits in ((11, 31), (5, 63), (0, 31)):
            self.assertAlmostEqual(edge >> shift & bits, inside >> shift & bits, delta=1)

    def test_never_made_larger(self):
        width, height, _, _ = picture.unpack(picture.make(
            plain(60, 60, lambda x, y: (9, 9, 9, 255 if 10 <= x < 40 and 5 <= y < 45 else 0)), "L"))
        self.assertEqual((width, height), (30, 40))
        width, height, _, _ = picture.unpack(picture.make(
            plain(600, 2, lambda x, y: (9, 9, 9, 255)), "S"))
        self.assertEqual((width, height), (112, 1))

    def test_the_worst_one_fits(self):
        """Noise does not get shorter with runs, so it is stored flat. PROTOCOL.md: at most 13249 bytes."""
        dice = random.Random(1)
        noise = [bytes(dice.randrange(0, 256, 8) for _ in range(3)) for _ in range(5000)]
        data = plain(352, 300, lambda x, y: tuple(noise[dice.randrange(5000)]) + (255,))
        large, small = picture.make(data, "L"), picture.make(data, "S")
        self.assertEqual((large[0], len(large), picture.unpack(large)[:2]), (picture.FLAT, 13249, (176, 150)))
        self.assertEqual(len(small), 4 + 45 + 112 * 95 // 2)
        odd = picture.make(plain(33, 33, lambda x, y: tuple(noise[dice.randrange(5000)]) + (255,)), "S")
        self.assertEqual((odd[0], len(picture.unpack(odd)[3])), (picture.FLAT, 33 * 33))

    def test_all_filters_and_no_alpha(self):
        """Each row is stored in another of PNG's five ways. All give the same picture."""
        dice = random.Random(2)
        for step, colour in ((4, 6), (3, 2)):
            rows = [bytes(255 if step == 4 and i % 4 == 3 else dice.randrange(256) for i in range(40 * step)) for _ in range(30)]
            packed, above = b"", bytes(40 * step)
            for number, row in enumerate(rows):
                kind = number % 5
                packed += bytes([kind])
                for i, value in enumerate(row):
                    a, b, c = (row[i - step] if i >= step else 0), above[i], (above[i - step] if i >= step else 0)
                    pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                    guess = (0, a, b, (a + b) // 2, a if pa <= pb and pa <= pc else b if pb <= pc else c)[kind]
                    packed += bytes([(value - guess) & 255])
                above = row
            want = png(40, 30, b"".join(b"\0" + row for row in rows), colour)
            self.assertEqual(picture._read_png(png(40, 30, packed, colour)), picture._read_png(want))

    def test_runs_of_every_length(self):
        for length in (1, 15, 16, 17, 270, 271, 272, 542, 543):
            numbers = [1] * length + [0] * (560 - length)
            data = picture._pack(56, 10, [(8, 16, 24, 255)], numbers)
            self.assertEqual(data[0], picture.RUNS)
            self.assertEqual(picture.unpack(data)[3], numbers)

    def test_broken_and_dangerous_ones(self):
        good = model("pot")
        size = struct.pack(">IIBBBBB", 100, 100, 8, 6, 0, 0, 0)
        head = b"\x89PNG\r\n\x1a\n"
        bad = {
            "empty": b"", "text": b"<html>not found</html>", "a JPEG": b"\xff\xd8\xff\xe0" + good[4:],
            "cut in the middle": good[:len(good) // 2], "only the head": good[:33],
            "too many bytes": good[:-12] + chunk(b"tEXt", bytes(picture.MAX_PNG)) + good[-12:],
            "too large": plain(601, 1, lambda x, y: (1, 1, 1, 255)), "no size": png(0, 0, b""),
            "16 bit": png(10, 10, bytes(810), 6, 16), "palette": png(10, 10, bytes(110), 3), "laced": png(10, 10, bytes(410), 6, 8, 1),
            "huge": head + chunk(b"IHDR", struct.pack(">IIBBBBB", 2 ** 31, 2 ** 31, 8, 6, 0, 0, 0)) + chunk(b"IEND", b""),
            "too few points": png(100, 100, bytes(500)),
            "no size at all": head + chunk(b"IDAT", zlib.compress(bytes(100))) + chunk(b"IEND", b""),
            "short head": head + chunk(b"IHDR", size[:9]) + chunk(b"IEND", b""),
            "no zlib": head + chunk(b"IHDR", size) + chunk(b"IDAT", b"12345678") + chunk(b"IEND", b""),
            "unknown filter": png(1, 1, b"\x07\1\1\1\xff"), "all transparent": plain(100, 100, lambda x, y: (0, 0, 0, 0)),
        }
        for name, data in bad.items():
            with self.subTest(name), self.assertRaises(ValueError):
                picture.make(data, "S")

    def test_a_bomb_does_not_fill_the_memory(self):
        """A small file that would become 200 MB. Only as much as the picture needs is unpacked."""
        pack = zlib.compressobj()
        packed = b"".join(pack.compress(bytes(10 ** 6)) for _ in range(200)) + pack.flush()
        bomb = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 100, 100, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", packed) + chunk(b"IEND", b""))
        self.assertLess(len(bomb), picture.MAX_PNG)
        import tracemalloc
        tracemalloc.start()
        self.assertEqual(picture.unpack(picture.make(bomb, "S"))[:2], (96, 96))
        self.assertLess(tracemalloc.get_traced_memory()[1], 10 ** 7)
        tracemalloc.stop()

    def test_random_damage_never_does_more_than_refuse(self):
        dice, good = random.Random(3), model("hook")
        for _ in range(60):
            data = bytearray(good)
            for _ in range(dice.randrange(1, 4)):
                data[dice.randrange(len(data))] = dice.randrange(256)
            try:
                data = picture.make(bytes(data), "S")
            except ValueError:
                continue
            picture.unpack(data)


if __name__ == "__main__":
    unittest.main()
