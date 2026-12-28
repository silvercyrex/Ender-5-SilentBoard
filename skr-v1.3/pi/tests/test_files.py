"""LIVE, LIST, FILE, PIC, GET, START, DELETE and CURVE, with a pretended OctoPrint behind a real web address."""

import base64
import binascii
import contextlib
import io
import logging
import threading
import time
import unittest
from unittest import mock

from fake_octoprint import KEY, FakeOctoPrintServer, model, pictures_in
from fakes import FakeBackend, FakeClock, FakePort, line, pw


class Rig:
    """The service without its threads: each step is done when the test says so."""

    def __init__(self, test, old=False):
        self.clock, self.port = FakeClock(), FakePort()
        self.octo = FakeOctoPrintServer(self.clock, old)
        test.addCleanup(self.octo.close)
        self.backend = FakeBackend(self.clock, {})
        self.backend.active = self.backend.add_saved(b"Home", "password1")
        client = self.octo.client()
        self.guard = pw.PrintGuard(client, None, self.clock)
        self.service = pw.Service(self.port, pw.JoinLogic(self.backend, self.clock, self.clock.wait), self.guard, client,
                                  lambda: None, lambda: "ender5.local", sleep=self.clock.sleep, clock=self.clock)
        self.files = self.service.files
        self.files.FIRST = self.files.LIST_WAIT = 0
        self.files.clock_text, self.up = lambda: "31405", 1000.0
        self.files.uptime = lambda: self.up

    def say(self, text):
        self.service.receive(line(text))

    def work(self):
        """What the three threads would do now."""
        self.files.look()
        while self.files.tidy() == 0.0:
            pass
        while self.files.run_one():
            pass

    def ask(self, text):
        self.say(text)
        self.work()
        return self.port.take()

    def live(self):
        """LIVE, after OctoPrint has been asked."""
        self.say("LIVE")
        self.work()
        self.port.take()
        self.say("LIVE")
        answer, = self.port.take()
        return answer

    def fetch(self, test, ident, size):
        """A picture, as the screen gets it."""
        self.ask("PIC %s %s" % (ident, size))
        word = self.ask("PIC %s %s" % (ident, size))[0].split()
        test.assertEqual(word[:4], ["PIC", ident, size, "READY"])
        data = b""
        while len(data) < int(word[4]):
            lines = self.ask("GET %s %s %d" % (ident, size, len(data)))
            test.assertTrue(1 <= len(lines) <= 4)
            for item in lines:
                kind, offset, text = item.split()
                test.assertEqual((kind, int(offset)), ("PIX", len(data)))
                data += base64.b64decode(text, validate=True)
        test.assertEqual("%04X" % binascii.crc_hqx(data, 0xFFFF), word[5])
        return data

    def later(self, seconds):
        """The screen asks LIVE every 5 s."""
        for _ in range(int(seconds // 5)):
            self.clock.sleep(5)
            self.ask("LIVE")


class Case(unittest.TestCase):
    def setUp(self):
        self.rig = Rig(self)
        self.octo = self.rig.octo

    def rev(self):
        return self.rig.files._shelf.rev


class Live(Case):
    def test_states(self):
        ident = self.octo.add("Plant_pot_PLA_2h10m.gcode")
        self.assertRegex(self.rig.live(), "^LIVE 31405 1 READY [0-9A-F]{4} - 0 -$")
        rev = self.rev()
        self.octo.job, self.octo.completion, self.octo.left = "Plant_pot_PLA_2h10m.gcode", 42.7, 5641
        for text, word in (("Starting", "PRINTING"), ("Printing", "PRINTING"), ("Pausing", "PAUSED"), ("Paused", "PAUSED"),
                           ("Resuming", "PRINTING"), ("Cancelling", "ENDING"), ("Finishing", "ENDING")):
            self.octo.state = text
            self.rig.clock.sleep(5)
            self.assertEqual(self.rig.live(), "LIVE 31405 1 %s %s %s 42 95" % (word, rev, ident), text)
        for text, word in (("Offline", "NOPRINTER"), ("Error", "NOPRINTER"), ("Connecting", "NOPRINTER"), ("Operational", "READY")):
            self.octo.state = text
            self.rig.clock.sleep(5)
            self.assertEqual(self.rig.live(), "LIVE 31405 1 %s %s - 0 -" % (word, rev), text)

    def test_strange_numbers(self):
        self.octo.add("a.gcode")
        self.octo.job, self.octo.state = "a.gcode", "Printing"
        for completion, left, end in ((None, None, "0 -"), (0.99, 0, "0 0"), (100.0, 1, "100 1"), (250, 10 ** 9, "100 9999"),
                                      ("40", "x", "0 -"), (-1, -5, "0 -"), (True, True, "0 -")):
            self.octo.completion, self.octo.left = completion, left
            self.rig.clock.sleep(5)
            self.assertTrue(self.rig.live().endswith(" " + end), (completion, left))

    def test_a_print_that_is_no_file_here(self):
        """From the printer's own card, or something that OctoPrint does not name."""
        self.octo.state = "Printing from SD"
        self.assertRegex(self.rig.live(), " PRINTING [0-9A-F]{4} - 0 -$")

    def test_no_id_before_the_list_is_known(self):
        """The screen would ask for a name and a picture, get "no such file", and not ask again."""
        ident = self.octo.add("a.gcode", 77, 88)
        self.octo.job, self.octo.state = "a.gcode", "Printing"
        self.rig.say("LIVE")
        self.rig.files.look()
        self.rig.port.take()
        self.rig.say("LIVE")
        self.assertEqual(self.rig.port.take(), ["LIVE 31405 1 PRINTING - - 0 -"])
        self.rig.work()
        self.assertRegex(self.rig.live(), " PRINTING [0-9A-F]{4} %s 0 -$" % ident)

    def test_upload_and_print(self):
        """The file is newer than our list. That is read at once then, and only once if the file never comes."""
        self.octo.add("a.gcode", 77, 88)
        self.octo.job, self.octo.state = "a.gcode", "Printing"
        self.rig.later(10)              # while something prints, the list is only read every 60 s
        ident = self.octo.add("new.gcode", 99, 88, {"300x300": model("pot")})
        self.octo.job = "new.gcode"
        self.rig.clock.sleep(5)
        self.rig.say("LIVE")
        self.rig.files.look()
        self.rig.port.take()
        self.rig.say("LIVE")
        self.assertRegex(self.rig.port.take()[0], " PRINTING [0-9A-F]{4} - 0 -$")
        self.rig.work()
        self.assertRegex(self.rig.live(), " PRINTING [0-9A-F]{4} %s 0 -$" % ident)
        self.assertEqual(self.rig.ask("FILE " + ident), ["FILE 0 %s 0 - 6E6577" % ident])
        self.assertIn(" READY ", self.rig.ask("PIC %s L" % ident)[0] + self.rig.ask("PIC %s L" % ident)[0])
        self.octo.add("bad\x07name.gcode", 100)
        self.octo.job = "bad\x07name.gcode"
        self.rig.later(30)
        before = self.octo.count(pw.LIST_PATH)
        self.rig.later(30)
        self.assertLessEqual(self.octo.count(pw.LIST_PATH) - before, 1)
        self.assertRegex(self.rig.live(), " PRINTING [0-9A-F]{4} - 0 -$")

    def test_octoprint_starts_or_is_off(self):
        self.octo.status = 503
        for up, word in ((20, "STARTING"), (299, "STARTING"), (301, "OFF"), (None, "STARTING")):
            self.rig.up = up
            self.rig.clock.sleep(5)
            self.assertEqual(self.rig.live(), "LIVE 31405 1 %s - - 0 -" % word)
        self.rig.later(300)
        self.assertEqual(self.rig.live(), "LIVE 31405 1 OFF - - 0 -")
        self.octo.status = 403
        self.rig.clock.sleep(5)
        self.assertEqual(self.rig.live(), "LIVE 31405 1 KEY - - 0 -")

    def test_only_slow(self):
        self.rig.live()
        self.octo.status = 500          # no clear answer
        self.rig.clock.sleep(5)
        self.assertIn(" READY ", self.rig.live())
        self.rig.clock.sleep(6)
        self.assertIn(" OFF ", self.rig.live())
        self.octo.status = 0
        self.rig.clock.sleep(5)
        self.assertIn(" READY ", self.rig.live())

    def test_the_screen_prints(self):
        self.rig.live()
        self.rig.say("BUSY")
        self.assertIn(" HELD ", self.rig.live())
        self.octo.add("a.gcode")
        self.rig.clock.sleep(10)
        self.rig.live()
        self.assertEqual(len(self.rig.ask("LIST 0 3")), 2)
        self.rig.say("FREE")
        self.assertIn(" READY ", self.rig.live())

    def test_wifi(self):
        self.rig.live()
        self.rig.backend.active = None
        self.rig.clock.sleep(5)
        self.assertIn(" 1 READY", self.rig.live())      # only looked at every 15 s
        self.rig.clock.sleep(10)
        self.assertIn(" 0 READY", self.rig.live())
        self.rig.backend.fail.add("status")
        self.rig.clock.sleep(15)
        self.assertIn(" 0 READY", self.rig.live())
        self.rig.backend.fail.clear()
        self.rig.backend.active = self.rig.backend.order[0]
        self.rig.service._report("OK", "192.168.1.20", mock.Mock(ssid=b"Home"))    # a JOIN has worked
        self.assertIn(" 1 READY", self.rig.live())

    def test_the_first_answer_after_a_silence(self):
        """Nothing old is told as new. And nobody asks OctoPrint while the screen does not ask."""
        self.assertIn(" READY ", self.rig.live())
        self.rig.clock.sleep(61)
        asked = len(self.octo.requests)
        self.assertGreater(self.rig.files.look(), 60)
        self.assertGreater(self.rig.files.tidy(), 60)
        self.assertEqual(len(self.octo.requests), asked)
        self.octo.state = "Printing"
        self.rig.say("LIVE")
        self.assertRegex(self.rig.port.take()[0], " STARTING [0-9A-F]{4} - 0 -$")
        self.rig.work()
        self.rig.say("LIVE")
        self.assertIn(" PRINTING ", self.rig.port.take()[0])

    def test_how_often_octoprint_is_asked(self):
        self.octo.add("a.gcode", pictures={"300x300": model("pot")})
        self.rig.later(60)
        self.assertEqual(self.octo.count("/api/job"), 12)
        self.assertIn(self.octo.count(pw.LIST_PATH), (6, 7))
        self.assertEqual(self.octo.answers.count(304), self.octo.count(pw.LIST_PATH) - 1)      # it has not changed
        self.octo.job, self.octo.state = "a.gcode", "Printing"
        self.rig.later(10)
        before = self.octo.count(pw.LIST_PATH)
        self.rig.later(60)
        self.assertEqual(self.octo.count(pw.LIST_PATH) - before, 1)     # a print needs the Pi more
        self.rig.ask("LIST 0 3")
        self.rig.later(30)
        self.assertGreaterEqual(self.octo.count(pw.LIST_PATH) - before, 3)

    def test_the_clock(self):
        when = time.struct_time((2026, 12, 30, 14, 5, 9, 2, 364, 0))       # a Wednesday
        with mock.patch.object(pw.time, "localtime", lambda: when):
            with mock.patch.object(pw.os.path, "exists", lambda path: True):
                self.assertEqual(pw.clock_text(), "31405")
            self.assertEqual(pw.clock_text(), "-")          # the time is not known yet
        self.rig.files.clock_text = lambda: "-"
        self.assertTrue(self.rig.live().startswith("LIVE - 1 READY "))


class Lists(Case):
    def files(self, count):
        return [self.octo.add("part_%d.gcode" % n, 1000 + n) for n in range(count)][::-1]

    def test_newest_first(self):
        self.octo.add("old_PLA_12m.gcode", 100)
        self.octo.add("folder/deep/new_PETG_1d2h5m.gcode", 300)
        self.octo.add("folder/middle.gcode", 200, seconds=61)
        self.octo.add("model.stl", 999)
        self.octo.add("folder/.hidden.gcode", 998)
        self.octo.add("bad\x07name.gcode", 997)
        self.rig.live()
        a, b, c = (pw.file_id(*key, 5000) for key in (("folder/deep/new_PETG_1d2h5m.gcode", 300),
                                                      ("folder/middle.gcode", 200), ("old_PLA_12m.gcode", 100)))
        self.assertEqual(self.rig.ask("LIST 0 3"), [
            "FILE 0 %s 1565 PETG 6E6577" % a, "FILE 1 %s 2 - 6D6964646C65" % b, "FILE 2 %s 12 PLA 6F6C64" % c,
            "LIST 0 3 3 " + self.rev()])
        self.assertEqual(self.rig.ask("LIST 2 4"), ["FILE 0 %s 12 PLA 6F6C64" % c, "LIST 2 1 3 " + self.rev()])
        self.assertEqual(self.rig.ask("LIST 999 1"), ["LIST 999 0 3 " + self.rev()])
        self.assertEqual(self.rig.ask("FILE " + b), ["FILE 0 %s 2 - 6D6964646C65" % b])
        self.assertEqual(self.rig.ask("FILE 12345678"), ["FILE 0 12345678 0 - -"])

    def test_not_known_is_not_empty(self):
        self.octo.status = 503
        self.assertEqual(self.rig.ask("LIST 0 3"), ["LIST 0 0 - -"])
        self.rig.ask("LIVE")
        self.assertEqual(self.rig.ask("LIST 0 3"), ["LIST 0 0 - -"])
        self.assertEqual(self.rig.ask("PIC 12345678 S"), ["PIC 12345678 S WAIT 0 0"])
        self.assertEqual(self.rig.ask("FILE 12345678"), ["FILE 0 12345678 0 - -"])
        self.octo.status = 0
        self.rig.later(10)
        self.assertEqual(self.rig.ask("LIST 0 3"), ["LIST 0 0 0 " + self.rev()])

    def test_changes_are_seen(self):
        self.files(2)
        self.rig.live()
        first = self.rev()
        self.rig.later(20)
        self.assertEqual(self.rev(), first)
        self.octo.add("part_1.gcode", 5000)         # sent again
        self.rig.later(10)
        second = self.rev()
        self.octo.files["part_1.gcode"]["seconds"] = 600        # OctoPrint has looked at it
        self.rig.later(10)
        self.assertEqual(len({first, second, self.rev()}), 3)
        self.assertIn(" %s " % self.rev(), self.rig.live())

    def test_an_answer_that_is_too_long_or_damaged(self):
        self.files(3)
        self.rig.live()
        with mock.patch.object(pw, "MAX_LIST", 100):
            self.octo.files.pop("part_0.gcode")
            self.rig.later(10)
            self.assertEqual(self.rig.ask("LIST 0 3"), ["LIST 0 0 - -"])
            self.assertIn(" READY - ", self.rig.live())
        self.rig.later(10)
        self.assertEqual(len(self.rig.ask("LIST 0 3")), 3)
        with mock.patch.object(self.octo, "answer", lambda *_: (200, b'{"files": 5}', None)):
            self.rig.files._look_at_list()
        with mock.patch.object(self.octo, "answer", lambda *_: (200, b'[', None)):
            self.rig.files._look_at_list()
        self.assertEqual(len(self.rig.ask("LIST 0 3")), 3)      # the old one is better than none

    def test_more_than_999(self):
        idents = self.files(1010)
        self.rig.live()
        self.assertEqual(self.rig.ask("LIST 998 4"), ["FILE 0 %s 0 - 70617274203131" % idents[998],
                                                      "LIST 998 1 999 " + self.rev()])
        self.assertIn(idents[1005], self.rig.ask("FILE " + idents[1005])[0])

    def test_one_answer_for_the_same_question(self):
        self.files(1)
        self.rig.live()
        for _ in range(4):
            self.rig.say("LIST 0 3")
        self.assertEqual(len(self.rig.ask("LIST 0 3")), 2)
        begin = self.rig.clock()
        self.rig.ask("LIST 0 3")
        self.assertAlmostEqual(self.rig.clock() - begin, 0.02)

    def test_longest_lines(self):
        """Nothing is longer than PROTOCOL.md says, whatever OctoPrint has."""
        self.octo.add("x" * 200 + "_" + "PETGCF" + "_99d.gcode", 10 ** 12, 10 ** 15, {"300x300": model("pot")})
        self.rig.live()
        entry, = self.rig.files._shelf.files
        self.assertEqual((len(entry.name), entry.minutes), (30, 9999))
        self.rig.files.online, self.octo.job, self.octo.state = True, entry.path, "Printing"
        self.octo.completion, self.octo.left = 100, 10 ** 8
        self.rig.clock.sleep(5)
        lengths = [len(self.rig.live()), *map(len, self.rig.ask("LIST 0 1")), *map(len, self.rig.ask("PIC %s L" % entry.id)),
                   *map(len, self.rig.ask("GET %s L 0" % entry.id))]
        self.assertEqual(lengths[1], 95 - 7)                    # "@W ", checksum and newline are 7
        self.assertLessEqual(max(lengths), pw.MAX_TO_SCREEN - 7)


class Names(unittest.TestCase):
    def test_orca_names(self):
        for text, wanted in {
                "Plant_pot_PLA_2h10m.gcode": ("Plant pot", "PLA", 130),
                "Cube_PETG_1d2h5m.GCODE": ("Cube", "PETG", 1565), "Cube_TPU_12m30s.gco": ("Cube", "TPU", 12),
                "Cube_PLA_45s.g": ("Cube", "PLA", 1), "a_b_PLA_1h": ("a b", "PLA", 60),
                "Cube_PLA_big.gcode": ("Cube PLA big", "", 0), "Cube_pla_1h.gcode": ("Cube pla 1h", "", 0),
                "_PLA_1h.gcode": ("PLA 1h", "", 0), "PLA_1h.gcode": ("PLA 1h", "", 0), "v1.2.gcode": ("v1.2", "", 0),
                "Cube_TOOLONG_1h.gcode": ("Cube TOOLONG 1h", "", 0), ".gcode": ("Print", "", 0), "___.gcode": ("Print", "", 0),
                "two  words .gcode": ("two words", "", 0)}.items():
            self.assertEqual(pw.read_file_name(text), wanted, text)

    def test_letters(self):
        for text, wanted in {
                "Haken f\u00fcr T\u00fcr": "Haken f\u00fcr T\u00fcr", "Tu\u0308r": "T\u00fcr", "\u0141\u00f3d\u017a": "\u0141\u00f3d\u017a",
                "Re\u0219i\u021ba": "Resita", "\u7f51 ok": "? ok", "a\u200bb\tc\x07": "abc", "it\u2019s 3\u20134": "it's 3-4",
                "\U0001f600": "?", "\ufb01n": "fn", "\ud800x": "x"}.items():
            self.assertEqual(pw.screen_name(text), wanted, ascii(text))
        for count in range(1, 60):
            name = pw.screen_name("\u00fc" * count + "x")
            self.assertLessEqual(len(name.encode()), 30)
            self.assertEqual(name.endswith("..."), 2 * count + 1 > 30)

    def test_strange_entries(self):
        good = {"type": "machinecode", "path": "a.gcode", "date": 1, "size": 2}
        self.assertEqual(pw.read_entry(good).name, "a")
        for change in ({"type": "folder"}, {"origin": "sdcard"}, {"path": "../a.gcode"}, {"path": "a//b.gcode"}, {"path": "/a.gcode"},
                       {"path": "x/.thumbs/a.gcode"}, {"path": None}, {"date": None}, {"size": "2"}, {"path": "a\n.gcode"}):
            self.assertIsNone(pw.read_entry({**good, **change}), change)
        for change in ({"gcodeAnalysis": []}, {"gcodeAnalysis": {"estimatedPrintTime": "x"}}, {"refs": 5},
                       {"gcodeAnalysis": {"estimatedPrintTime": float("nan")}}, {"refs": {"thumbnail_x": 1}}, {"display": 7}):
            self.assertEqual(pw.read_entry({**good, **change})[4:], ("a", 0, "", ()))
        self.assertIsNone(pw.read_entry("text"))

    def test_the_picture_that_is_used(self):
        for sizes, wanted in ((((176, 176), (300, 300)), (300, 300)), (((48, 48), (400, 400)), (400, 400)), (((48, 48), (32, 32)), (48, 48)),
                              (((176, 176),), (176, 176)), (((800, 800),), None), (((800, 800), (16, 16)), (16, 16)), ((), None), (((0, 5),), None)):
            self.assertEqual(pw.best_picture(sizes), wanted)


class Pictures(Case):
    def setUp(self):
        super().setUp()
        self.ident = self.octo.add("pot.gcode", 900, pictures={"176x176": b"", "300x300": model("pot")})

    def fetch(self, ident, size):
        return self.rig.fetch(self, ident, size)

    def test_the_sum_is_the_one_of_the_contract(self):
        self.assertEqual(binascii.crc_hqx(b"123456789", 0xFFFF), 0x29B1)

    def test_both_sizes(self):
        self.rig.live()
        for size in "SL":
            self.assertEqual(self.fetch(self.ident, size), pw.picture.make(model("pot"), size))
        self.assertEqual(self.octo.count("/downloads/thumbs"), 1)       # read once for both
        self.assertIn("GET /downloads/thumbs/local/pot.gcode?size=300x300", self.octo.requests)

    def test_wait_then_ready(self):
        for number in range(12):
            self.octo.add("n%d.gcode" % number, 2000 + number)
        self.rig.live()
        self.rig.say("PIC %s S" % self.ident)
        self.assertEqual(self.rig.port.take(), ["PIC %s S WAIT 0 0" % self.ident])
        self.rig.work()
        self.assertIn(" READY ", self.rig.ask("PIC %s S" % self.ident)[0])
        self.rig.say("PIC %s L" % self.ident)           # made as well, because somebody has looked at the small one
        self.assertIn(" READY ", self.rig.port.take()[0])

    def test_made_in_advance(self):
        idents = [self.octo.add("a%d.gcode" % n, 2000 + n, pictures={"300x300": model("hook")}) for n in range(8)]
        self.rig.live()
        for ident in idents[2:]:
            self.rig.say("PIC %s S" % ident)
            self.assertIn(" READY ", self.rig.port.take()[0])
        self.assertEqual(len(self.rig.files._pictures), 6 + 5)
        self.assertGreater(self.rig.files.tidy(), 1)        # and then it rests
        self.octo.state, self.octo.job = "Printing", "a1.gcode"
        self.rig.clock.sleep(5)
        self.rig.live()
        self.octo.add("new.gcode", 5000, pictures={"300x300": model("pot")})
        self.rig.later(60)
        self.assertNotIn("new.gcode", " ".join(self.octo.requests[-5:]))        # not during a print
        self.fetch(idents[1], "L")                          # but always what the screen wants

    def test_not_too_many_are_kept(self):
        idents = [self.octo.add("a%d.gcode" % n, 2000 + n, pictures={"300x300": model("hook")}) for n in range(75)]
        with mock.patch.object(pw.picture.Source, "make", lambda _, size: size.encode() * 100), \
                mock.patch.object(pw.picture, "Source", type("S", (), {"__init__": lambda *_: None, "make": lambda _, size: b"x"})):
            self.rig.live()
            for ident in idents:
                self.rig.ask("PIC %s S" % ident)
                self.rig.ask("PIC %s L" % ident)
        kept = list(self.rig.files._pictures)
        self.assertLessEqual(len([k for k in kept if k[1] == "S"]), 60)
        self.assertLessEqual(len([k for k in kept if k[1] == "L"]), 6)
        self.assertIn((idents[-1], "L"), kept)

    def test_none_and_gone(self):
        plain = self.octo.add("plain.gcode")
        broken = self.octo.add("broken.gcode", pictures={"300x300": model("pot")[:3000]})
        huge = self.octo.add("huge.gcode", pictures={"300x300": bytes(pw.picture.MAX_PNG + 1)})
        self.rig.live()
        for ident, word in ((plain, "NONE"), (broken, "NONE"), (huge, "NONE"), ("12345678", "GONE")):
            self.rig.ask("PIC %s S" % ident)
            self.assertEqual(self.rig.ask("PIC %s S" % ident), ["PIC %s S %s 0 0" % (ident, word)])
            self.assertEqual(self.rig.ask("GET %s S 0" % ident), ["PIC %s S %s 0 0" % (ident, word)])
        count = self.octo.count("/downloads/thumbs/local/broken")
        self.rig.later(60)
        self.assertEqual(self.octo.count("/downloads/thumbs/local/broken"), count)     # it will not get better
        self.fetch(self.ident, "S")
        del self.octo.files["pot.gcode"]
        self.rig.later(10)
        self.assertEqual(self.rig.ask("PIC %s S" % self.ident), ["PIC %s S GONE 0 0" % self.ident])

    def test_octoprint_fails_for_a_while(self):
        self.rig.ask("LIVE")
        self.rig.files._pictures.clear()
        self.rig.files._source = None
        self.octo.status = 500
        self.assertIn(" WAIT ", self.rig.ask("PIC %s S" % self.ident)[0])
        self.assertIn(" WAIT ", self.rig.ask("PIC %s S" % self.ident)[0])
        self.octo.status = 0
        self.rig.later(30)
        self.assertIn(" READY ", self.rig.ask("PIC %s S" % self.ident)[0])

    def test_octoprint_is_slow_once(self):
        """The screen asks for 30 s, so the next try must come well before."""
        self.rig.ask("LIVE")
        self.rig.files._pictures.clear()
        self.rig.files._source = None
        self.octo.status = 500
        self.assertIn(" WAIT ", self.rig.ask("PIC %s L" % self.ident)[0])
        self.octo.status = 0
        for second in range(29):
            self.rig.clock.sleep(1)
            if " READY " in self.rig.ask("PIC %s L" % self.ident)[0]:
                break
        self.assertLess(second, 12)

    def test_offsets(self):
        self.rig.live()
        data = self.fetch(self.ident, "S")
        for offset in (1, 59, 61, 13200, 99999, len(data) // 60 * 60 + 60):
            self.assertEqual(self.rig.ask("GET %s S %d" % (self.ident, offset)), [], offset)
        last = self.rig.ask("GET %s S %d" % (self.ident, (len(data) - 1) // 60 * 60))
        self.assertEqual(len(last), 1)
        self.assertEqual(base64.b64decode(last[0].split()[2]), data[(len(data) - 1) // 60 * 60:])

    def test_the_self_test_tells_about_the_version(self):
        for old, wanted in ((False, "ok   pictures        OctoPrint 2.0.3"), (True, "BAD  pictures        OctoPrint 1.11.0 has none")):
            octo = FakeOctoPrintServer(old=old)
            self.addCleanup(octo.close)
            text = io.StringIO()
            with contextlib.redirect_stdout(text):
                pw.check(octo.client(), "/dev/serial0")
            self.assertIn(wanted, text.getvalue())

    def test_octoprint_1_11(self):
        """It has no such address. Everything else works."""
        self.rig = Rig(self, old=True)
        ident = self.rig.octo.add("pot_PLA_5m.gcode", pictures={"300x300": model("pot")})
        self.rig.live()
        self.assertEqual(self.rig.ask("PIC %s S" % ident), ["PIC %s S NONE 0 0" % ident])
        self.assertEqual(self.rig.ask("START %s 1" % ident), ["START %s 1 OK" % ident])


class Start(Case):
    def setUp(self):
        super().setUp()
        self.ident = self.octo.add("a b/caf\u00e9 100%?#_PLA_5m.gcode")
        self.rig.live()

    def start(self, number=1, ident=None):
        ident = ident or self.ident
        begin = self.rig.clock()
        answer, = self.rig.ask("START %s %d" % (ident, number))
        self.assertLessEqual(self.rig.clock() - begin, 12)
        self.assertEqual(answer.split()[:3], ["START", ident, str(number)])
        return answer.split()[3]

    def posts(self):
        return self.octo.count("POST /api/files")

    def test_ok(self):
        self.assertEqual(self.start(), "OK")
        self.assertEqual((self.octo.job, self.posts()), ("a b/caf\u00e9 100%?#_PLA_5m.gcode", 1))
        self.rig.say("LIVE")
        self.assertIn(" PRINTING %s %s 0 -" % (self.rev(), self.ident), self.rig.port.take()[0])

    def test_every_refusal(self):
        def held(): self.rig.guard.busy()
        def calibrates(): self.octo.plugin.command("start")
        cases = {
            "the screen prints": (held, "BUSY"), "calibrates": (calibrates, "BUSY"),
            "the Pi is being switched off": (lambda: setattr(self.rig.service, "_power_check", True), "BUSY"),
            "prints": (lambda: setattr(self.octo, "state", "Printing"), "BUSY"),
            "paused": (lambda: setattr(self.octo, "state", "Paused"), "BUSY"),
            "no printer": (lambda: setattr(self.octo, "state", "Offline"), "NOPRINTER"),
            "connecting": (lambda: setattr(self.octo, "state", "Connecting"), "NOPRINTER"),
            "OctoPrint starts": (lambda: setattr(self.octo, "status", 503), "NOOCTO"),
            "key": (lambda: setattr(self.octo, "status", 403), "NOOCTO"),
            "no clear answer": (lambda: setattr(self.octo, "status", 500), "FAIL"),
            "deleted": (lambda: self.octo.files.clear(), "GONE"),
            "sent again": (lambda: self.octo.files["a b/caf\u00e9 100%?#_PLA_5m.gcode"].update(date=1001), "GONE"),
            "other size": (lambda: self.octo.files["a b/caf\u00e9 100%?#_PLA_5m.gcode"].update(size=1), "GONE"),
        }
        for name, (change, word) in cases.items():
            with self.subTest(name):
                self.setUp()
                change()
                self.assertEqual(self.start(), word)
                self.assertEqual(self.posts(), 0)
        self.setUp()
        self.assertEqual(self.start(ident="12345678"), "GONE")

    def test_yes_but_nothing_begins(self):
        self.octo.ignores_start = True
        self.assertEqual(self.start(), "FAIL")
        self.assertEqual(self.posts(), 1)

    def test_something_happens_in_between(self):
        """At each step on the way, and never two prints."""
        def when(method, part, change):
            def before(m, path):
                if m == method and part in path:
                    self.octo.before = None
                    change()
            self.octo.before = before
        for method, part, change, word, posts in (
                ("GET", "vibration_check", self.rig_busy, "BUSY", 0),
                ("POST", "/api/files", lambda: setattr(self.octo, "state", "Printing"), "BUSY", 1),
                ("POST", "/api/files", lambda: self.octo.files.clear(), "GONE", 1),
                ("POST", "/api/files", lambda: setattr(self.octo, "status", 500), "FAIL", 1)):
            with self.subTest(part, word=word):
                self.setUp()
                when(method, part, change)
                self.assertEqual(self.start(), word)
                self.assertEqual(self.posts(), posts)

    def rig_busy(self):
        self.rig.guard.busy()

    def test_no_answer_from_the_plugin(self):
        with mock.patch.object(self.rig.service.calibration, "active", side_effect=pw.OctoPrintError("timeout")):
            self.assertEqual(self.start(), "FAIL")
        self.assertEqual(self.posts(), 0)

    def test_the_answer_to_the_start_is_lost(self):
        """OctoPrint is slow, but the print has begun."""
        request = self.rig.files.octoprint.request

        def slow(method, path, body=None, timeout=5.0):
            found = request(method, path, body, timeout)
            if method == "POST":
                raise pw.OctoPrintError("timeout")
            return found
        with mock.patch.object(self.rig.files.octoprint, "request", slow):
            self.assertEqual(self.start(), "OK")

    def test_repeated(self):
        """The screen repeats the line if it hears nothing. One press of the button is one print."""
        self.rig.say("START %s 7" % self.ident)
        self.rig.say("START %s 7" % self.ident)         # still being worked on: no answer
        self.assertEqual(self.rig.port.take(), [])
        self.assertEqual(self.rig.ask("START %s 7" % self.ident), ["START %s 7 OK" % self.ident])
        self.octo.state = "Operational"                 # that print has ended already
        for _ in range(5):
            self.rig.clock.sleep(20)
            self.assertEqual(self.start(7), "OK")
        self.assertEqual(self.posts(), 1)
        self.assertEqual(self.start(8), "OK")           # pressed again
        self.assertEqual(self.posts(), 2)
        self.assertEqual(self.start(8, "12345678"), "GONE")

    def test_a_refusal_is_repeated_too(self):
        self.rig.guard.busy()
        self.assertEqual(self.start(3), "BUSY")
        self.rig.guard.free()
        self.assertEqual(self.start(3), "BUSY")
        self.assertEqual(self.start(4), "OK")

    def test_two_files_with_one_id(self):
        shelf = self.rig.files._shelf
        self.rig.files._shelf = pw.make_shelf([shelf.files[0], shelf.files[0]._replace(path="other.gcode")])
        self.assertEqual(self.start(), "GONE")
        self.assertEqual(self.rig.ask("DELETE " + self.ident), ["DELETE %s GONE" % self.ident])

    def test_no_power_off_while_it_starts(self):
        answers = []

        def before(method, path):
            if method == "POST":
                self.octo.before = None
                self.rig.service._power_off()
                answers.extend(self.rig.port.take())
        self.octo.before = before
        self.assertEqual(self.start(), "OK")
        self.assertEqual(answers, ["STATE BUSY"])

    def test_an_unexpected_mistake_is_still_answered(self):
        with mock.patch.object(self.rig.files, "start", side_effect=ZeroDivisionError), mock.patch.object(pw.log, "error"):
            self.assertEqual(self.start(), "FAIL")
        self.assertFalse(self.rig.files.starting)


class Delete(Case):
    def setUp(self):
        super().setUp()
        self.ident = self.octo.add("a/b.gcode", 5)
        self.other = self.octo.add("c.gcode", 4)
        self.rig.live()

    def delete(self):
        answer, = self.rig.ask("DELETE " + self.ident)
        return answer.split()[2]

    def test_ok(self):
        first = self.rev()
        self.rig.say("DELETE " + self.ident)
        while self.rig.files.run_one():
            pass
        self.assertEqual(self.rig.port.take(), ["DELETE %s OK" % self.ident])
        self.rig.say("LIVE")            # at once, without a new list from OctoPrint
        self.assertNotIn(first, self.rig.port.take()[0])
        self.assertEqual(self.rig.ask("LIST 0 3")[-1], "LIST 0 1 1 " + self.rev())
        self.assertEqual(list(self.octo.files), ["c.gcode"])
        self.assertEqual(self.delete(), "GONE")

    def test_refusals(self):
        def prints(): self.octo.job, self.octo.state = "a/b.gcode", "Printing"
        for name, change, word in (("prints", prints, "BUSY"), ("off", lambda: setattr(self.octo, "status", 503), "NOOCTO"),
                                   ("key", lambda: setattr(self.octo, "status", 403), "NOOCTO"),
                                   ("strange", lambda: setattr(self.octo, "status", 500), "FAIL"),
                                   ("sent again", lambda: self.octo.files["a/b.gcode"].update(date=6), "GONE")):
            with self.subTest(name):
                self.setUp()
                change()
                self.assertEqual(self.delete(), word)
                self.assertIn("a/b.gcode", self.octo.files)

    def test_while_the_screen_prints(self):
        self.rig.guard.busy()
        self.assertEqual(self.delete(), "OK")


class Curve(Case):
    def test_curve(self):
        digits = "0123456789ABCDEF" * 5
        self.assertEqual(self.rig.ask("CURVE X"), ["CURVE X -"])        # a plugin that does not have it
        status = self.octo.plugin.status
        with mock.patch.object(self.octo.plugin, "status", lambda: {**status(), "curve_x": digits, "curve_y": ""}):
            self.assertEqual(self.rig.ask("CURVE X"), ["CURVE X " + digits])
            self.assertEqual(self.rig.ask("CURVE Y"), ["CURVE Y -"])
        with mock.patch.object(self.rig.files.octoprint, "request", side_effect=pw.OctoPrintError("timeout")):
            self.assertEqual(self.rig.ask("CURVE X"), ["CURVE X " + digits])        # only slow
        for bad in (digits[1:], digits.lower(), 5, digits + "0", digits[:-1] + "*"):
            with mock.patch.object(self.octo.plugin, "status", lambda: {**status(), "curve_x": bad}):
                self.assertEqual(self.rig.ask("CURVE X"), ["CURVE X -"])


class Whole(unittest.TestCase):
    def test_from_the_gcode_to_the_screen(self):
        """A file as OrcaSlicer writes it, with two pictures. Only the PNG is used."""
        png = base64.b64encode(model("stand")).decode()
        gcode = "; HEADER_BLOCK_START\n; THUMBNAIL_BLOCK_START\n"
        for word, size, text in (("_QOI", "176x176", "cW9pZg=="), ("", "300x300", png)):
            gcode += "\n;\n; thumbnail%s begin %s %d\n%s; thumbnail%s end\n" % (word, size, len(text), "".join(
                "; %s\n" % text[i:i + 78] for i in range(0, len(text), 78)), word)
        found = pictures_in(gcode + "; THUMBNAIL_BLOCK_END\nG28\n")
        self.assertEqual(sorted(found), ["176x176", "300x300"])
        rig = Rig(self)
        ident = rig.octo.add("Phone_stand_PETG_1h5m.gcode", pictures=found)
        rig.live()
        self.assertIn("FILE 0 %s 65 PETG %s" % (ident, "Phone stand".encode().hex().upper()), rig.ask("LIST 0 3"))
        self.assertEqual(rig.fetch(self, ident, "L"), pw.picture.make(model("stand"), "L"))

    def test_nothing_private_is_logged(self):
        output = io.StringIO()
        handler = logging.StreamHandler(output)
        pw.log.addHandler(handler)
        self.addCleanup(pw.log.removeHandler, handler)
        level = pw.log.level
        self.addCleanup(pw.log.setLevel, level)
        pw.log.setLevel(logging.DEBUG)
        rig = Rig(self)
        ident = rig.octo.add("secret_present.gcode", pictures={"300x300": b"broken"})
        rig.live()
        for text in ("PIC %s S", "START %s 1", "DELETE %s", "FILE %s"):
            rig.ask(text % ident)
        rig.octo.status = 500
        rig.ask("START %s 2" % ident)
        self.assertIn("START: OK", output.getvalue())
        self.assertIn("DELETE: BUSY", output.getvalue())
        for private in ("secret", "present", ident, KEY, "api/files"):
            self.assertNotIn(private, output.getvalue())

    def test_threads(self):
        """All together in real time: nothing is asked before the first LIVE, and the answers come fast."""
        with FakeOctoPrintServer() as octo:
            octo.add("pot_PLA_5m.gcode", pictures={"300x300": model("pot")})
            port, client = FakePort(), octo.client()
            service = pw.Service(port, pw.JoinLogic(FakeBackend(time.monotonic, {})), pw.PrintGuard(client), client,
                                 lambda: None, lambda: "ender5.local")
            stop = threading.Event()
            threads = [threading.Thread(target=work, args=(stop,), daemon=True) for work in service.files.loops()]
            for thread in threads:
                thread.start()
            time.sleep(0.2)
            self.assertEqual(octo.requests, [])

            def ask(text, limit, wait_for="\n"):
                begin = time.monotonic()
                service.receive(line(text))
                while wait_for.encode() not in port.data and time.monotonic() - begin < limit:
                    time.sleep(0.005)
                self.assertLess(time.monotonic() - begin, limit)
                return port.take()
            answer, = ask("LIVE", 0.4)
            self.assertRegex(answer, "^LIVE (-|[1-7][0-9]{4}) 0 (READY|STARTING) ")
            files = ask("LIST 0 3", 2, "LIST ")
            self.assertEqual(len(files), 2)
            ident = files[0].split()[2]
            for _ in range(100):
                word = ask("PIC %s L" % ident, 0.3)[0].split()[3]
                if word == "READY":
                    break
                time.sleep(0.05)
            self.assertEqual(word, "READY")
            self.assertEqual(len(ask("GET %s L 0" % ident, 0.3)), 4)
            self.assertEqual(ask("START %s 1" % ident, 5), ["START %s 1 OK" % ident])
            self.assertIn(" PRINTING ", ask("LIVE", 0.3)[0])
            stop.set()
            service.files.wake()
            for thread in threads:
                thread.join(5)
                self.assertFalse(thread.is_alive())


if __name__ == "__main__":
    unittest.main()
