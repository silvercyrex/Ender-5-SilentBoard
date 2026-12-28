"""The NetworkManager backend against a fake D-Bus.

This checks our calls, their D-Bus types and how we read the answers. It does
not prove that a real NetworkManager behaves the same way.
"""

import io
import logging
import threading
import traceback
import types
import unittest
from unittest import mock

from fakes import FakeClock, join_text, line, FakePort, FakeOctoPrint, pw

DUMMY = "Dummy-Pa55 word!"
DEV, AP1, AP2 = "/dev/wlan", "/ap/1", "/ap/2"


def fits(signature, value):
    """Check a value against one D-Bus type the way jeepney needs it."""
    rest = _fits(signature, value)
    assert rest == "", "extra signature " + rest


def _fits(sig, value):
    head = sig[0]
    if head == "a":
        if sig[1] == "{":
            assert isinstance(value, dict), value
            for key, item in value.items():
                rest = _fits(sig[3:], item)
                _fits(sig[2], key)
            if not value:
                rest = _skip(sig[3:])
            assert rest[0] == "}"
            return rest[1:]
        if sig[1] == "y":
            assert isinstance(value, bytes)
            return sig[2:]
        assert isinstance(value, list)
        return _skip(sig[1:])
    if head == "v":
        fits(*value)
        return sig[1:]
    kind = {"s": str, "o": str, "b": bool, "u": int, "i": int, "y": int, "x": int}[head]
    assert isinstance(value, kind), (head, value)
    if head == "o":
        assert value.startswith("/")
    return sig[1:]


def _skip(sig):
    if sig[0] == "a":
        return _skip(sig[1:])
    if sig[0] == "{":
        rest = _skip(_skip(sig[1:]))
        return rest[1:]
    return sig[1:]


def split_types(sig):
    out = []
    while sig:
        rest = _skip(sig)
        out.append(sig[:len(sig) - len(rest)])
        sig = rest
    return out


class MatchRule:
    def __init__(self, **fields):
        self.fields = fields

    def serialise(self):
        return ",".join("%s='%s'" % item for item in self.fields.items())


class World:
    """The state of the fake NetworkManager."""

    def __init__(self, clock):
        self.clock = clock
        self.calls = []
        self.radio = True
        self.scans_allowed = True
        self.signals = []       # (seconds after the start, new, reason)
        self.start_error = None
        self.queue = None
        self.profiles = {"/p/1": ["Home", pw.WIFI_TYPE, 0, 500],
                         "/p/2": ["Card", pw.WIFI_TYPE, 0, 900],
                         "/p/3": ["Cable", "802-3-ethernet", 0, 0],
                         "/p/4": ["Other program", pw.WIFI_TYPE, 8, 0]}
        self.active = {"/a/1": ["/p/1", 2]}
        self.device = {"DeviceType": 2, "State": 100, "ActiveConnection": "/a/1",
                       "Ip4Config": "/ip/1"}
        self.aps = {AP1: (b"Home", 70, 1, 0, 0x188), AP2: (b"Cafe", 30, 0, 0, 0)}
        self.last_scan = 5
        self.addresses = [{"address": ("s", "192.168.1.20"), "prefix": ("u", 24)}]

    def prop(self, path, interface, name):
        if path == pw.NM_PATH:
            return {"WirelessEnabled": self.radio, "WirelessHardwareEnabled": True}[name]
        if path == DEV and name == "LastScan":
            return self.last_scan
        if path == DEV:
            return self.device[name]
        if path == "/dev/eth":
            return {"DeviceType": 1}[name]
        if path in self.aps:
            keys = ("Ssid", "Strength", "Flags", "WpaFlags", "RsnFlags")
            return dict(zip(keys, self.aps[path]))[name]
        if path in self.active:
            return {"Connection": self.active[path][0], "State": self.active[path][1],
                    "Ip4Config": "/ip/2"}[name]
        if path in self.profiles:
            return {"Flags": self.profiles[path][2]}[name]
        if path.startswith("/ip/"):
            return self.addresses
        raise pw.BackendError("Get: org.freedesktop.DBus.Error.UnknownObject")

    def props(self, path):
        names = {pw.NM_PATH: ("WirelessEnabled", "WirelessHardwareEnabled"),
                 DEV: tuple(self.device)}.get(
                     path, ("Ssid", "Strength", "Flags", "WpaFlags", "RsnFlags"))
        return {n: ("v", self.prop(path, None, n)) for n in names}


class FakeBus:
    """Stands in for pw.SystemBus."""

    jeepney = types.SimpleNamespace(MatchRule=MatchRule)

    def __init__(self, world):
        self.world = world
        self.conn = self
        self.closed = False

    def filter(self, rule, queue):
        assert rule.fields["path"] == DEV
        self.world.queue = queue

    def recv_messages(self, timeout):
        world = self.world
        if world.signals and world.clock() + timeout >= world.signals[0][0]:
            when, new, reason = world.signals.pop(0)
            world.clock.now = max(world.clock.now, when)
            if new == 100:
                world.active["/a/2"][1] = 2
            world.queue.append(types.SimpleNamespace(body=(new, 0, reason)))
            return
        world.clock.sleep(timeout)
        raise TimeoutError

    def close(self):
        self.closed = True

    def call(self, service, path, interface, method, signature=None, args=(), timeout=3.0):
        for one, value in zip(split_types(signature or ""), args):
            fits(one, value)
        assert len(split_types(signature or "")) == len(args)
        world = self.world
        world.calls.append(method)
        if method == "Get":
            return (("v", world.prop(path, *args)),)
        if method == "GetAll":
            return (world.props(path),)
        if method == "Set":
            world.radio = args[2][1]
            return ()
        if method == "GetDevices":
            return (["/dev/eth", DEV],)
        if method == "GetAllAccessPoints":
            return (list(world.aps) + ["/ap/gone"],)
        if method == "RequestScan":
            if not world.scans_allowed:
                raise pw.BackendError("RequestScan: org.freedesktop.NetworkManager.Device.NotAllowed")
            world.last_scan += 1
            return ()
        if method == "ListConnections":
            return (list(world.profiles),)
        if method == "GetSettings":
            name, kind, _flags, used = world.profiles[path]
            return ({"connection": {"type": ("s", kind), "timestamp": ("t", used)},
                     pw.WIFI_TYPE: {"ssid": ("ay", name.encode())}},)
        if method == "Delete":
            del world.profiles[path]
            return ()
        if method == "AddMatch":
            assert "sender='org.freedesktop.NetworkManager'" in args[0]
            return ()
        if method == "AddAndActivateConnection2":
            if world.start_error:
                raise pw.BackendError("AddAndActivateConnection2: " + world.start_error)
            world.sent = args
            world.profiles["/p/9"] = [args[0][pw.WIFI_TYPE]["ssid"][1].decode(),
                                      pw.WIFI_TYPE, 1, 0]
            world.active["/a/2"] = ["/p/9", 1]
            now = world.clock()
            world.signals = [(now + t, new, reason) for t, new, reason in world.signals]
            return ("/p/9", "/a/2", {})
        if method == "GetConnectionByUuid":
            raise pw.BackendError("GetConnectionByUuid: org.freedesktop.NetworkManager.Settings.InvalidConnection")
        if method in ("Save", "ActivateConnection"):
            world.calls.append((method, path if method == "Save" else args[0]))
            return ()
        raise AssertionError(method)


LEAVE = [(0.0, 110, 60), (0.1, 30, 60)]     # the old connection goes down
LINK = LEAVE + [(0.2, 40, 0), (0.3, 50, 0), (0.4, 60, 0), (0.5, 50, 0), (2.0, 70, 0)]


class Backend(unittest.TestCase):
    def setUp(self):
        self.clock = FakeClock()
        self.world = World(self.clock)
        self.manager = pw.NetworkManager(lambda: FakeBus(self.world), self.clock,
                                         self.clock.sleep)
        self.never = threading.Event()

    def test_status(self):
        self.assertEqual(self.manager.status(), pw.Link("OK", b"Home", "192.168.1.20"))
        for state, word in ((10, "OFF"), (20, "IDLE"), (30, "IDLE"), (50, "JOINING"),
                            (70, "JOINING"), (120, "IDLE")):
            self.world.device["State"] = state
            self.assertEqual(self.manager.status().state, word)
        self.world.device["State"] = 100
        self.world.addresses = []
        self.assertEqual(self.manager.status().state, "NOADDR")
        self.world.radio = False
        self.assertEqual(self.manager.status().state, "OFF")

    def test_status_gives_up_in_time(self):
        call = FakeBus.call

        def slow(*args, **kwargs):
            self.clock.sleep(0.4)
            return call(*args, **kwargs)
        FakeBus.call = slow
        try:
            start = self.clock()
            with self.assertRaises(pw.BackendError):
                self.manager.status()
            self.assertLess(self.clock() - start, 2.0)
        finally:
            FakeBus.call = call
        self.manager.status()       # the limit is gone again

    def test_scan(self):
        self.assertEqual(sorted(self.manager.scan(13, self.never)), [
            pw.Network(b"Cafe", 30, pw.OPEN), pw.Network(b"Home", 70, pw.PASSWORD)])
        self.world.scans_allowed = False
        start = self.clock()
        self.assertEqual(len(self.manager.scan(13, self.never)), 2)
        self.assertLess(self.clock() - start, 5)

    def test_scan_switches_wifi_on(self):
        self.world.radio = False
        self.manager.scan(13, self.never)
        self.assertTrue(self.world.radio)

    def test_security(self):
        for flags, wpa, rsn, expected in (
                (0, 0, 0, pw.OPEN), (1, 0, 0, pw.UNSUPPORTED),          # WEP
                (1, 0x144, 0, pw.PASSWORD), (1, 0, 0x188, pw.PASSWORD),
                (1, 0, 0x588, pw.PASSWORD),                             # WPA2 and WPA3
                (1, 0, 0x488, pw.UNSUPPORTED), (1, 0, 0x288, pw.UNSUPPORTED),
                (1, 0, 0x888, pw.UNSUPPORTED), (0, 0, 0x1000, pw.OPEN),
                (1, 0, 0x88, pw.UNSUPPORTED)):
            self.assertEqual(pw.security_from_flags(flags, wpa, rsn), expected,
                             (flags, wpa, rsn))

    def test_saved_profiles(self):
        """Wi-Fi only, active first, and not those of another program."""
        self.assertEqual(self.manager.saved(), ["/p/1", "/p/2"])
        self.world.device["ActiveConnection"] = "/"
        self.assertEqual(self.manager.saved(), ["/p/2", "/p/1"])


class WholeJoin(unittest.TestCase):
    """Screen line in, answer out, with the real backend code in between."""

    def setUp(self):
        self.clock = FakeClock()
        self.world = World(self.clock)
        # Windows has no os.sync
        sync = mock.patch.object(pw.os, "sync", lambda: self.world.calls.append("sync"),
                                 create=True)
        sync.start()
        self.addCleanup(sync.stop)
        manager = pw.NetworkManager(lambda: FakeBus(self.world), self.clock, self.clock.sleep)
        self.port = FakePort()
        octoprint = FakeOctoPrint()
        self.service = pw.Service(
            self.port, pw.JoinLogic(manager, self.clock, self.clock.wait),
            pw.PrintGuard(octoprint), octoprint, None, lambda: "ender5.local",
            self.clock.sleep)
        self.output = io.StringIO()
        handler = logging.StreamHandler(self.output)
        pw.log.addHandler(handler)
        pw.log.setLevel(logging.DEBUG)
        pw.log.propagate = False
        self.addCleanup(pw.log.removeHandler, handler)

    def join(self, signals, name="Home", password=DUMMY):
        self.world.signals = list(signals)
        start = self.clock()
        self.service.receive(line(join_text(name, password)))
        self.service.run_job()
        self.spent = self.clock() - start
        self.assertNotIn("Dummy", self.output.getvalue())
        self.assertNotIn(name, self.output.getvalue())
        return self.port.take()[1:]

    def test_success(self):
        self.assertEqual(self.join(LINK + [(3.0, 80, 0), (3.1, 90, 0), (3.2, 100, 0)])[0],
                         "STATE OK")
        profile, device, where, options = self.world.sent
        self.assertEqual((device, where, options), (DEV, "/", {"persist": ("s", "memory")}))
        self.assertEqual(profile[pw.WIFI_TYPE + "-security"],
                         {"key-mgmt": ("s", "wpa-psk"), "psk": ("s", DUMMY)})
        self.assertEqual(profile[pw.WIFI_TYPE]["hidden"], ("b", False))
        calls = self.world.calls
        self.assertIn(("Save", "/p/9"), calls)
        steps = [c for c in calls if c in ("sync", "Delete", ("Save", "/p/9"))]
        self.assertEqual(steps, [("Save", "/p/9"), "sync", "Delete", "Delete", "sync"])
        self.assertEqual(sorted(self.world.profiles), ["/p/3", "/p/4", "/p/9"])

    def test_open_network_has_no_security_part(self):
        self.join(LINK + [(3.0, 100, 0)], "Cafe", None)
        self.assertNotIn(pw.WIFI_TYPE + "-security", self.world.sent[0])

    def failed(self, word, *signals, **kwargs):
        self.assertEqual(self.join(signals, **kwargs), ["STATE " + word])
        self.assertEqual(sorted(self.world.profiles), ["/p/1", "/p/2", "/p/3", "/p/4"])
        self.assertNotIn("Save", self.world.calls)
        self.assertIn(("ActivateConnection", "/p/1"), self.world.calls)

    def test_wrong_password(self):
        self.failed("BADPASS", *LINK[:-1], (5.0, 60, 8), (5.1, 120, 7))

    def test_wrong_password_seen_only_at_the_end(self):
        self.failed("BADPASS", *LINK[:-1], (25.0, 120, 7))

    def test_not_found(self):
        self.failed("NOTFOUND", *LEAVE, (0.2, 40, 0), (0.3, 50, 0), (25.3, 120, 53),
                    name="Elsewhere")

    def test_no_dhcp_answer(self):
        self.failed("NOADDR", *LINK)            # still waiting when our time is over
        self.setUp()
        self.failed("NOADDR", *LINK, (20.0, 120, 5))

    def test_other_failures(self):
        self.failed("FAIL", *LINK[:-1], (4.0, 120, 10))
        self.setUp()
        self.failed("FAIL", *LINK[:-1], (4.0, 110, 39), (4.1, 30, 39))
        self.setUp()
        self.failed("FAIL", *LINK[:-1])         # nothing happens any more

    def test_late_signals_of_the_old_connection(self):
        """The old network was itself still connecting when we started."""
        early = [(0.0, 70, 0), (0.0, 100, 0)]
        world_state = FakeBus.recv_messages

        def keep_inactive(bus, timeout):
            world_state(bus, timeout)
            if self.clock() < 1003:
                self.world.active["/a/2"][1] = 1
        FakeBus.recv_messages = keep_inactive
        try:
            self.assertEqual(
                self.join(early + LINK + [(4.0, 100, 0)])[0], "STATE OK")
            self.assertGreaterEqual(self.spent, 4)      # not fooled by the old one
        finally:
            FakeBus.recv_messages = world_state

    def test_networkmanager_refuses(self):
        self.world.start_error = "org.freedesktop.NetworkManager.Failed"
        self.assertEqual(self.join([]), ["STATE FAIL"])
        self.assertEqual(sorted(self.world.profiles), ["/p/1", "/p/2", "/p/3", "/p/4"])

    def test_forget_keeps_cable_and_foreign_profiles(self):
        self.service.receive(line("FORGET"))
        self.service.run_job()
        self.assertEqual(self.port.take(), ["STATE IDLE"])
        self.assertEqual(self.world.calls[-1], "sync")
        self.assertEqual(sorted(self.world.profiles), ["/p/3", "/p/4"])


class BusErrors(unittest.TestCase):
    """pw.SystemBus must not let arguments into its error texts."""

    def error_text(self, send):
        bus = pw.SystemBus.__new__(pw.SystemBus)
        bus.jeepney = types.SimpleNamespace(
            DBusAddress=lambda *a, **k: None,
            MessageType=types.SimpleNamespace(error=3),
            HeaderFields=types.SimpleNamespace(error_name=4),
            new_method_call=lambda *args: args)
        bus.conn = types.SimpleNamespace(send_and_get_reply=send)
        with self.assertRaises(pw.BackendError) as caught:
            bus.call("a", "/b", "c", "Method", "s", (DUMMY,))
        self.assertIsNone(caught.exception.__cause__)
        text = "".join(traceback.format_exception(caught.exception))
        self.assertNotIn("Dummy", text)
        return str(caught.exception)

    def test_exception(self):
        def crash(message, timeout):
            raise TypeError("Not suitable: %r" % (message,))
        self.assertEqual(self.error_text(crash), "Method: TypeError")

    def test_error_reply(self):
        header = types.SimpleNamespace(message_type=3, fields={4: "org.x.Bad"})
        reply = types.SimpleNamespace(header=header, body=(DUMMY,))
        self.assertEqual(self.error_text(lambda message, timeout: reply),
                         "Method: org.x.Bad")


if __name__ == "__main__":
    unittest.main()
