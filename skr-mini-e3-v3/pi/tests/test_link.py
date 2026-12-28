"""One session over a real socket, in real time, byte by byte (about 15 s)."""

import socket
import threading
import time
import unittest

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
        self.say("FORGET")
        self.assertEqual(self.hear(5), "STATE IDLE")
        self.say("POWEROFF")
        self.assertEqual(self.hear(2), "STATE BYE")
        self.screen.shutdown(socket.SHUT_WR)
        self.thread.join(10)
        self.assertFalse(self.thread.is_alive())


if __name__ == "__main__":
    unittest.main()
