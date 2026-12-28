"""One session over a real socket, in real time, byte by byte (about 15 s)."""

import socket
import threading
import time
import unittest
from unittest import mock

import fake_service
from fakes import line, join_text, pw


class Link(unittest.TestCase):
    def setUp(self):
        self.screen, pi = socket.socketpair()
        self.addCleanup(self.screen.close)
        self.addCleanup(pi.close)
        self.screen.settimeout(45)
        self.stop = threading.Event()
        self.thread = threading.Thread(
            target=fake_service.serve, args=(fake_service.SocketPort(pi), self.stop))
        made = fake_service.Octo
        patch = mock.patch.object(fake_service, "Octo", lambda: setattr(self, "octo", made()) or self.octo)
        patch.start()
        self.addCleanup(patch.stop)
        self.thread.start()
        self.file = self.screen.makefile("rb")
        self.addCleanup(self.file.close)

    def say(self, text):
        for value in line(text):
            self.screen.sendall(bytes([value]))
        self.said = time.monotonic()

    def hear(self, limit):
        raw = self.file.readline()
        self.assertLess(time.monotonic() - self.said, limit)
        body = raw[:-4]
        self.assertEqual(b"%02X" % pw.checksum(body), raw[-3:-1])
        return body.decode()[3:]

    def test_session(self):
        self.say("HELLO 1")
        self.assertEqual(self.hear(2), "HELLO 1 PI")
        self.say("SCAN")
        time.sleep(0.2)
        self.say("STATUS")          # answered while the scan is running
        self.assertEqual(self.hear(2), "STATE IDLE")
        self.assertEqual([self.hear(15).split()[0] for _ in range(6)], ["AP"] * 5 + ["END"])
        self.say(join_text("Home", "wrong-password"))
        self.assertEqual(self.hear(1), "STATE JOINING")
        self.assertEqual(self.hear(40), "STATE BADPASS")
        self.say(join_text("Home", "password1"))
        self.assertEqual(self.hear(1), "STATE JOINING")
        self.assertEqual([self.hear(40) for _ in range(4)], [
            "STATE OK", "SSID 486F6D65", "IP 192.168.1.77", "NAME ender5.local"])
        self.say("SHAPE")
        self.assertEqual(self.hear(2), "SHAPE IDLE - 0 0 0 -")
        self.say("SHAPE START")
        self.assertEqual(self.hear(2), "SHAPE HOMING X 0 0 0 -")
        self.say("SHAPE STOP")
        self.assertEqual(self.hear(2), "SHAPE STOPPED - 0 0 0 -")
        self.say("LIVE")
        self.assertRegex(self.hear(2), "^LIVE (-|[1-7][0-9]{4}) [01] [A-Z]+ ([0-9A-F]{4}|-) - 0 -$")
        self.say("LIST 0 1")
        file = self.hear(2).split()
        self.assertEqual((file[0], file[1], file[3:5]), ("FILE", "0", ["130", "PLA"]))
        self.assertTrue(self.hear(2).startswith("LIST 0 1 6 "))
        for _ in range(100):
            self.say("PIC %s S" % file[2])
            word = self.hear(2).split()
            if word[3] == "READY":
                break
            time.sleep(0.05)
        self.assertEqual(word[3:5], ["READY", "1500"])
        self.say("GET %s S 1440" % file[2])
        self.assertTrue(self.hear(2).startswith("PIX 1440 "))
        self.say("START %s 1" % file[2])
        self.assertEqual(self.hear(12), "START %s 1 OK" % file[2])
        self.say("LIVE")
        self.assertIn(" PRINTING ", self.hear(2))
        self.say("DELETE " + file[2])
        self.assertEqual(self.hear(5), "DELETE %s BUSY" % file[2])
        self.say("POWEROFF")
        self.assertEqual(self.hear(2), "STATE BUSY")
        self.octo.job = None            # that print has ended
        self.say("FORGET")
        self.assertEqual(self.hear(5), "STATE IDLE")
        self.say("POWEROFF")
        self.assertEqual(self.hear(2), "STATE BYE")
        self.screen.shutdown(socket.SHUT_WR)
        self.thread.join(10)
        self.assertFalse(self.thread.is_alive())


if __name__ == "__main__":
    unittest.main()
