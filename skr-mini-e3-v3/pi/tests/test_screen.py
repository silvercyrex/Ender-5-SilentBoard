"""Files and pictures on their whole way, in real time (about a minute): a G-code file with pictures, OctoPrint's web
address, the service, the wires, and the touch screen's own C code up to its flash chip.

Needs a C compiler, see screen_code.py. Pretended: OctoPrint (fake_octoprint.py), the flash chip and the main loop
of the screen (screen/screen.c). Also old and new programs together.
"""

import base64
import ctypes
import queue
import random
import threading
import time
import unittest

from fake_octoprint import FakeOctoPrintServer, model, pictures_in
from fakes import FakeBackend, pw
import screen_code
from screen_code import MS, SEND, WIPE, ZIG, Io

STATES = "STARTING OFF KEY NOPRINTER HELD READY PRINTING PAUSED ENDING OLD SILENT".split()     # PI_STATE
RESULTS = "WAIT DONE GONE BUSY NOPRINTERLINK NOOCTO FAIL NOANSWER".split()                      # PI_RESULT
NONE, WAITS, LOADING, READY = range(4)                                                          # PIC_STATE


class File(ctypes.Structure):           # PI_FILE
    _fields_ = [("id", ctypes.c_uint32), ("minutes", ctypes.c_uint16), ("material", ctypes.c_char * 7),
                ("name", ctypes.c_char * 31)]


class Live(ctypes.Structure):           # PI_LIVE
    _fields_ = [("state", ctypes.c_int), ("wifi", ctypes.c_int), ("clock", ctypes.c_int16), ("weekday", ctypes.c_uint8),
                ("rev", ctypes.c_uint16), ("job", ctypes.c_uint32), ("percent", ctypes.c_uint8), ("minutes", ctypes.c_int16)]


class Head(ctypes.Structure):           # UI_PICHEAD
    _fields_ = [("magic", ctypes.c_uint32), ("key", ctypes.c_uint32), ("age", ctypes.c_uint32), ("w", ctypes.c_uint8),
                ("h", ctypes.c_uint8), ("kind", ctypes.c_uint8), ("unused", ctypes.c_uint8), ("color", ctypes.c_uint16 * 15),
                ("alpha", ctypes.c_uint8 * 15), ("end", ctypes.c_uint8 * 3)]


def gcode(name):
    """The first lines of a file as OrcaSlicer writes them with our settings: a QOI for the stick, a PNG for the Pi."""
    png, text = base64.b64encode(model(name)).decode(), "; HEADER_BLOCK_START\n; THUMBNAIL_BLOCK_START\n"
    for word, size, data in (("_QOI", "176x176", "cW9pZg=="), ("", "300x300", png)):
        text += "\n;\n; thumbnail%s begin %s %d\n%s; thumbnail%s end\n" % (word, size, len(data), "".join(
            "; %s\n" % data[i:i + 78] for i in range(0, len(data), 78)), word)
    return text + "; THUMBNAIL_BLOCK_END\nG28\n"


class OldService(pw.Service):
    """The program from before: it drops these words."""

    def handle(self, command):
        if command.word.encode() not in pw._FILE_WORDS:
            super().handle(command)


@unittest.skipUnless(ZIG, "set ZIG to the path of zig.exe to test the screen's code too")
class Screen(unittest.TestCase):
    SPEED = 115200 / 10     # bytes in a second

    def setUp(self):
        self.octo = FakeOctoPrintServer()
        self.addCleanup(self.octo.close)
        self.lose = lambda line: [line]         # what the wires make of a line, in both directions
        self.said, self.jump = [], 1 - time.monotonic()     # the screen has just been switched on

    def begin(self, service=pw.Service, new_screen=True, curves=False):
        client = self.octo.client()
        backend = FakeBackend(time.monotonic, {})
        backend.active = backend.add_saved(b"Home", "password1")
        guard = pw.PrintGuard(client)
        self.service = service(self, pw.JoinLogic(backend), guard, client, lambda: None, lambda: "ender5.local")
        self.stop, self.to_screen = threading.Event(), queue.Queue()
        for work in (*self.service.files.loops(), guard.run, self.service.run_worker):
            threading.Thread(target=work, args=(self.stop,), daemon=True).start()
        self.addCleanup(self.end)

        self.code = screen_code.load(screen_code.PICTURES, curves)
        self.io = Io(MS(self.ms), SEND(self.send), WIPE(lambda: True))
        dirt = bytes(random.Random(5).randbytes(256))
        self.code.screenStart(ctypes.byref(self.io), self.io.ms, dirt)
        if not new_screen:
            self.code = screen_code.load([*screen_code.LINK, screen_code.VIBRATION[-1]])
            self.code.wifiLinkInit(ctypes.byref(self.io))
            self.code.screenRound = self.code.wifiLinkTick
        self.live = Live.in_dll(self.code, "piLive")
        self.wait(lambda: self.code.wifiLinkContact() == 2, 20)

    def end(self):
        self.stop.set()
        self.service.stop_worker()
        self.service.files.wake()
        self.service.guard.wake()

    def ms(self):
        return int((time.monotonic() + self.jump) * 1000) & 0xFFFFFFFF

    def send(self, line):
        """From the screen to the Pi."""
        self.said.append(line[3:-4].decode())
        for part in self.lose(line):
            self.service.receive(part)

    def write(self, data):
        """The service's serial port. It takes as long as the real wire."""
        time.sleep(len(data) / self.SPEED)
        for part in self.lose(data):
            self.to_screen.put(part)

    def round(self):
        while not self.to_screen.empty():
            line = self.to_screen.get()
            self.code.wifiLinkReceive(line, len(line))
        self.code.screenRound()
        time.sleep(0.002)

    def wait(self, until, limit=10.0):
        end = time.monotonic() + limit
        while not until():
            self.assertLess(time.monotonic(), end, "too long")
            self.round()

    def state(self):
        return STATES[self.live.state]

    def files(self, first=0, count=3):
        ready = ctypes.c_bool.in_dll(self.code, "piFilesReady")
        self.code.piWantFiles(first, count)
        self.wait(lambda: ready.value)
        return [(f.id, f.minutes, f.material.decode(), f.name.decode())
                for f in (File * 4).in_dll(self.code, "piFiles") if f.id]

    def picture(self, ident, size, limit=20.0):
        """Return (width, height, palette, numbers) out of the flash chip, or None if there is no picture."""
        head, pixels, state = Head(), (ctypes.c_uint8 * 40000)(), [LOADING]

        def there():
            state[0] = self.code.screenPicture(ctypes.c_uint32(ident), ctypes.c_char(size.encode()), ctypes.byref(head), pixels)
            return state[0] in (READY, NONE)
        self.wait(there, limit)
        if state[0] == NONE:
            return None
        self.assertEqual((head.key, chr(head.kind)), (ident, size))
        colours = [(c, a) for c, a in zip(head.color, head.alpha)]
        return head.w, head.h, colours, list(pixels[:head.w * head.h])

    def check_picture(self, name, ident, size):
        width, height, palette, numbers = pw.picture.unpack(pw.picture.make(model(name), size))
        found = self.picture(ident, size)
        self.assertIsNotNone(found)
        self.assertEqual(found[:2], (width, height))
        self.assertEqual(found[2][:len(palette)], palette)
        self.assertEqual(found[3], numbers)
        self.assertEqual(self.code.screenMistakes(), 0)

    def add(self, path, name, date):
        return int(self.octo.add(path, date, pictures=pictures_in(gcode(name)) if name else None), 16)

    # -- the tests --------------------------------------------------------------

    def test_list_pictures_print_delete(self):
        pot = self.add("Plant_pot_PLA_2h10m.gcode", "pot", 3)
        stand = self.add("T\u00fcrstopper_PETG_1h5m.gcode", "stand", 2)
        plain = self.add("old/clip.gcode", None, 1)
        self.begin()
        self.wait(lambda: self.state() == "READY")
        self.assertEqual((self.live.wifi, self.live.clock, self.live.job, self.live.minutes), (1, -1, 0, -1))
        self.assertEqual(self.files(), [(pot, 130, "PLA", "Plant pot"), (stand, 65, "PETG", "T\u00fcrstopper"),
                                        (plain, 0, "", "clip")])
        for name, ident in (("pot", pot), ("stand", stand)):
            for size in "SL":
                self.check_picture(name, ident, size)
        self.assertIsNone(self.picture(plain, "S"))
        asked = len([line for line in self.said if line.startswith("GET")])
        self.check_picture("pot", pot, "L")             # from its own flash chip, without the Pi
        self.assertEqual(len([line for line in self.said if line.startswith("GET")]), asked)

        self.code.piStart.restype = ctypes.c_bool
        self.assertTrue(self.code.piStart(ctypes.c_uint32(stand)))
        self.wait(lambda: self.code.piResult())
        self.assertEqual(RESULTS[self.code.piResult()], "DONE")
        self.assertEqual(self.octo.job, "T\u00fcrstopper_PETG_1h5m.gcode")
        self.octo.state, self.octo.completion, self.octo.left = "Printing", 41.9, 1800
        self.wait(lambda: self.live.percent)
        self.assertEqual((self.state(), self.live.job, self.live.percent, self.live.minutes), ("PRINTING", stand, 41, 30))
        self.assertTrue(self.code.piDelete(ctypes.c_uint32(stand)))
        self.wait(lambda: self.code.piResult())
        self.assertEqual(RESULTS[self.code.piResult()], "BUSY")

        self.octo.state, self.octo.job = "Operational", None
        self.assertTrue(self.code.piDelete(ctypes.c_uint32(plain)))
        self.wait(lambda: self.code.piResult())
        self.assertEqual(RESULTS[self.code.piResult()], "DONE")
        total = ctypes.c_int16.in_dll(self.code, "piFilesTotal")
        self.wait(lambda: total.value == 2)             # the list came again by itself
        self.assertEqual(len(self.files()), 2)

    def test_bad_wires(self):
        """One line in eight gets lost, comes twice or is damaged. It takes longer, but nothing wrong is shown."""
        dice = random.Random(8)

        def lose(line):
            what = dice.randrange(24)
            if what == 0:
                return []
            if what == 1:
                return [line, line]
            if what == 2:
                damaged = bytearray(line)
                damaged[dice.randrange(len(line) - 1)] ^= 1 << dice.randrange(7)
                return [bytes(damaged)]
            return [line]
        pot, hook = self.add("pot.gcode", "pot", 3), self.add("hook.gcode", "hook", 2)
        self.lose = lose
        self.begin()
        self.wait(lambda: self.state() == "READY", 30)
        self.assertEqual([f[0] for f in self.files()], [pot, hook])
        for name, ident in (("pot", pot), ("hook", hook)):
            for size in "SL":
                self.check_picture(name, ident, size)

    def test_a_picture_that_is_wrong_although_every_line_is_right(self):
        """Two pictures mixed, for example. The sum over all bytes tells it."""
        ident = self.add("pot.gcode", "pot", 3)
        self.begin()
        self.wait(lambda: self.state() == "READY")
        wrong = [True]

        def swap(line):
            if wrong[0] and line.startswith(b"@W PIX 600 "):
                data = bytearray(base64.b64decode(line[11:-4]))
                data[30] ^= 0x10
                return [pw.build_line("PIX", 600, base64.b64encode(data).decode())]
            return [line]
        self.lose = swap
        for size in "SL":
            if self.picture(ident, size) is not None:       # so it must have come again by now, and not be the wrong one
                self.fail("a wrong picture is shown")
        wrong[0] = False
        self.code.picWantNothing()
        self.check_picture("pot", ident, "S")

    def test_one_page_after_the_other(self):
        """Somebody turns the pages faster than the pictures come."""
        idents = [self.add("p%d.gcode" % n, "stand" if n % 2 else "hook", 100 - n) for n in range(6)]
        self.begin()
        self.wait(lambda: self.state() == "READY")
        for ident in idents[:5]:
            self.code.screenPicture(ctypes.c_uint32(ident), ctypes.c_char(b"L"), ctypes.byref(Head()), (ctypes.c_uint8 * 40000)())
            begin = time.monotonic()
            self.wait(lambda: time.monotonic() - begin > 0.25)
        self.check_picture("stand", idents[5], "L")
        self.check_picture("stand", idents[3], "L")

    def test_curves(self):
        self.octo.plugin.status = lambda: {"state": "IDLE", "curve_x": bytes(range(40)).hex().upper(), "curve_y": ""}
        self.begin(curves=True)
        self.wait(lambda: self.state() == "READY")
        self.code.piWantCurves()
        ready = (ctypes.c_bool * 2).in_dll(self.code, "piCurveReady")
        self.wait(lambda: ready[0])
        self.assertEqual(bytes((ctypes.c_uint8 * 40).in_dll(self.code, "piCurve")), bytes(range(40)))
        self.wait(lambda: "CURVE Y" in self.said)
        self.assertFalse(ready[1])

    def test_new_screen_and_old_pi(self):
        self.begin(OldService)
        for _ in range(3):
            self.jump += 3
            begin = time.monotonic()
            self.wait(lambda: time.monotonic() - begin > 0.3)
        self.wait(lambda: self.state() == "OLD", 20)
        self.assertEqual(self.live.wifi, 1)                 # it still knows this from STATUS
        self.assertEqual({line.split()[0] for line in self.said} - {"HELLO", "STATUS"}, {"LIVE"})
        self.service.__class__ = pw.Service                 # an update
        self.jump += 61
        self.wait(lambda: self.state() == "READY")

    def test_old_screen_and_new_pi(self):
        """The old one never asks LIVE. So OctoPrint is left alone, as before."""
        self.add("pot.gcode", "pot", 3)
        self.begin(new_screen=False)
        self.code.wifiLinkSetBusy(True)
        for _ in range(20):
            self.jump += 1
            self.round()
            time.sleep(0.05)
        self.assertLessEqual({line.split()[0] for line in self.said}, {"HELLO", "STATUS", "BUSY"})
        self.wait(lambda: self.octo.state == "Offline")
        self.code.wifiLinkSetBusy(False)
        self.wait(lambda: self.octo.state == "Operational")
        self.assertEqual({line.split("?")[0] for line in self.octo.requests}, {"GET /api/connection", "POST /api/connection"})


if __name__ == "__main__":
    unittest.main()
