import os
import random
import unittest

from fakes import line, join_text, pw


def parse(raw):
    lines = pw.LineReader().feed(raw)
    return [pw.parse_line(item) for item in lines]


class Lines(unittest.TestCase):
    def test_examples_from_the_contract(self):
        self.assertEqual(line("HELLO 1"), b"@W HELLO 1*64\n")
        raw = b"@W JOIN 486F6D65 70617373776F726431*4D\n"
        command, = parse(raw)
        self.assertEqual((command.word, command.ssid), ("JOIN", b"Home"))
        self.assertEqual(command.password.text(), "password1")
        # Read the examples from the contract itself, so both stay the same.
        path = os.path.join(os.path.dirname(__file__), "..", "..", "docs", "PROTOCOL.md")
        with open(path, encoding="utf-8") as file:
            examples = [l.strip() for l in file if l.startswith("@W ")]
        self.assertGreaterEqual(len(examples), 5)
        for example in examples:
            words = example[3:-3].split()
            if words[0] == "LIVE" and len(words) > 1:       # that is an answer
                self.assertEqual(pw.build_line(*words).decode(), example + "\n")
                continue
            self.assertIsNotNone(parse(example.encode() + b"\n")[0], example)

    def test_all_simple_words(self):
        for word in ("SCAN", "STATUS", "FORGET", "BUSY", "FREE", "POWEROFF"):
            self.assertEqual(parse(line(word))[0].word, word)

    def test_shape(self):
        for text, wish in (("SHAPE", ""), ("SHAPE START", "START"), ("SHAPE STOP", "STOP")):
            command, = parse(line(text))
            self.assertEqual((command.word, command.wish), ("SHAPE", wish))

    def test_files_and_pictures(self):
        for text, args in {
                "LIVE": (), "LIST 0 1": (0, 1), "LIST 999 4": (999, 4), "FILE 1A2B3C4D": ("1A2B3C4D",),
                "PIC 12345678 S": ("12345678", "S"), "GET 00012345 L 13200": ("00012345", "L", 13200),
                "START FFFFFFFF 9999": ("FFFFFFFF", 9999), "DELETE 00000000": ("00000000",), "CURVE X": ("X",),
                "CURVE Y": ("Y",)}.items():
            command, = parse(line(text))
            self.assertEqual((command.word, command.args), (text.split()[0], args))
        for text in ("LIVE ", "LIVE 1", "LIST", "LIST 0", "LIST 0 0", "LIST 0 5", "LIST 1000 1", "LIST 00 1", "LIST -1 1",
                     "LIST 0 1 ", "LIST  0 1", "FILE", "FILE 1a2b3c4d", "FILE 1A2B3C4", "FILE 1A2B3C4DE", "FILE 1A2B3C4D 1",
                     "PIC 1A2B3C4D", "PIC 1A2B3C4D M", "PIC 1A2B3C4D s", "GET 1A2B3C4D S", "GET 1A2B3C4D S 060",
                     "GET 1A2B3C4D S 100000", "START 1A2B3C4D", "START 1A2B3C4D 10000", "START ../../etc 1", "START 1A2B3C4D +1",
                     "DELETE", "DELETE a.gcode", "DELETE 1A2B3C4D 1", "CURVE", "CURVE Z", "CURVE XY", "PIX 0 AAAA"):
            self.assertEqual(parse(line(text)), [None], text)

    def test_carriage_return_is_ignored(self):
        self.assertEqual(parse(b"@W HELLO 1*64\r\n")[0].word, "HELLO")
        self.assertIsNone(parse(b"@W HELLO 1*64\r\r\n")[0])

    def test_byte_by_byte(self):
        reader, found = pw.LineReader(), []
        for value in line(join_text("My net", "secret pass")) + line("STATUS"):
            found += [pw.parse_line(l) for l in reader.feed(bytes([value]))]
        self.assertEqual([c.word for c in found], ["JOIN", "STATUS"])
        self.assertEqual(found[0].password.text(), "secret pass")

    def test_malformed_lines(self):
        def signed(body):
            return body + b"*%02X\n" % pw.checksum(body)
        bad = {
            "empty": b"\n",
            "only checksum": b"*00\n",
            "no checksum": b"@W HELLO 1\n",
            "wrong checksum": b"@W HELLO 1*65\n",
            "lower-case checksum": b"@W JOIN 486F6D65 70617373776F726431*4d\n",
            "short checksum": b"@W HELLO 1*6\n",
            "text after checksum": b"@W HELLO 1*64 \n",
            "two stars": signed(b"@W HELLO 1*64"),
            "text before": signed(b"x@W HELLO 1"),
            "other tag": signed(b"@X HELLO 1"),
            "lower-case tag": signed(b"@w HELLO 1"),
            "lower-case word": signed(b"@W hello 1"),
            "unknown word": signed(b"@W REBOOT"),
            "word of the Pi": signed(b"@W STATE OK"),
            "no word": signed(b"@W "),
            "other version": signed(b"@W HELLO 2"),
            "no version": signed(b"@W HELLO"),
            "extra field": signed(b"@W STATUS 1"),
            "two spaces": signed(b"@W  STATUS"),
            "space at the end": signed(b"@W STATUS "),
            "zero byte": signed(b"@W STATUS\0"),
            "SHAPE, other wish": signed(b"@W SHAPE GO"),
            "SHAPE, two wishes": signed(b"@W SHAPE START STOP"),
            "SHAPE, lower case": signed(b"@W SHAPE start"),
            "JOIN without fields": signed(b"@W JOIN"),
            "JOIN without password": signed(b"@W JOIN 41"),
            "JOIN, three fields": signed(b"@W JOIN 41 - -"),
            "JOIN, empty name": signed(b"@W JOIN  -"),
            "JOIN, odd digits": signed(b"@W JOIN 414 -"),
            "JOIN, lower-case hex": signed(b"@W JOIN 4a -"),
            "JOIN, not hex": signed(b"@W JOIN 4G -"),
            "JOIN, long name": signed(b"@W JOIN " + b"41" * 33 + b" -"),
            "JOIN, 7 characters": signed(b"@W JOIN 41 " + b"42" * 7),
            "JOIN, 64 not hex": signed(b"@W JOIN 41 " + b"5A" * 64),
            "JOIN, 65 characters": signed(b"@W JOIN 41 " + b"41" * 65),
            "JOIN, control character": signed(b"@W JOIN 41 " + b"42" * 8 + b"0A"),
            "JOIN, not ASCII": signed(b"@W JOIN 41 " + b"42" * 8 + b"C3A9"),
            "G-code": b"ok T:200.0 /200.0 B:60.0 /60.0\n",
        }
        for name, raw in bad.items():
            with self.subTest(name):
                self.assertEqual(parse(raw), [None])
                # The next good line must still work.
                self.assertEqual([c and c.word for c in parse(raw + line("SCAN"))],
                                 [None, "SCAN"])

    def test_good_names_and_passwords(self):
        names = [b"A", b"x" * 32, b"two words", b'q"uo\'te\\back*star',
                 "Caf\u00e9 \u7f51".encode(), bytes(range(1, 33))]
        for name in names:
            self.assertEqual(parse(line(join_text(name, None)))[0].ssid, name)
        for secret in ["12345678", "x" * 63, "aB" * 32, "~ !*\\\"'#;", " " * 8]:
            self.assertEqual(
                parse(line(join_text("n", secret)))[0].password.text(), secret)

    def test_longest_lines(self):
        longest = line(join_text(b"\xff" * 32, "a" * 64))
        self.assertLessEqual(len(longest), pw.MAX_FROM_SCREEN)
        self.assertIsNotNone(parse(longest)[0])
        self.assertLessEqual(
            len(pw.build_line("AP", 19, 100, 2, pw.to_hex(b"\xff" * 32))), pw.MAX_TO_SCREEN)
        with self.assertRaises(ValueError):
            pw.build_line("NAME", "x" * 95)
        with self.assertRaises(ValueError):
            pw.build_line("NAME", "a*b")

    def test_too_long_line_is_dropped_and_the_next_one_works(self):
        for length in (219, 220, 500, 100000):
            raw = b"x" * length + b"\n" + line("SCAN")
            found = [c and c.word for c in parse(raw)]
            self.assertEqual(found, ([None] if length == 219 else []) + ["SCAN"])

    def test_random_bytes_never_crash_or_match(self):
        rng = random.Random(1)
        reader = pw.LineReader()
        for _ in range(300):
            for item in reader.feed(rng.randbytes(200)):
                self.assertIsNone(pw.parse_line(item))
        reader.feed(b"\n")
        self.assertEqual(pw.parse_line(reader.feed(line("SCAN"))[0]).word, "SCAN")

    def test_one_flipped_bit_is_always_noticed(self):
        good = line(join_text("Home", "password1"))
        for index in range(len(good) - 1):
            for bit in range(8):
                raw = bytearray(good)
                raw[index] ^= 1 << bit
                self.assertFalse(any(parse(bytes(raw))), (index, bit))

    def test_secret_is_never_printed(self):
        command = parse(line(join_text("Home", "dummy-secret")))[0]
        shown = "%r %s %s" % (command, command.password, vars(command))
        self.assertNotIn("dummy", shown)
        command.password.clear()
        self.assertNotIn("dummy", command.password.text())


if __name__ == "__main__":
    unittest.main()
