import io
import logging
import threading
import unittest

from fakes import Rig, join_text, pw

DUMMY = "Dummy-Pa55 word!"


def world():
    return {
        b"Home": {"password": "home-password", "signal": 40},
        b"New": {"password": DUMMY, "signal": 70},
        b"Cafe": {"signal": 20},
        b"Office": {"security": pw.UNSUPPORTED, "signal": 60},
        b"Attic": {"password": DUMMY, "hidden": True},
        b"Dead router": {"password": DUMMY, "problem": "noaddr"},
        b"Broken": {"password": DUMMY, "problem": "stuck"},
        b"Slow": {"password": DUMMY, "problem": "slow"},
    }


OLD = ["STATE OK", "SSID " + pw.to_hex(b"Home"), "IP 192.168.1.20", "NAME ender5.local"]


class Base(unittest.TestCase):
    def setUp(self):
        self.rig = Rig(world())
        self.backend = self.rig.backend
        self.old = self.backend.add_saved(b"Home", "home-password", active=True)
        self.output = io.StringIO()
        self.handler = logging.StreamHandler(self.output)
        pw.log.addHandler(self.handler)
        pw.log.setLevel(logging.DEBUG)
        pw.log.propagate = False

    def tearDown(self):
        pw.log.removeHandler(self.handler)
        text = self.output.getvalue()
        for secret in (DUMMY, "home-password", pw.to_hex(DUMMY.encode()), "Dummy"):
            self.assertNotIn(secret, text)

    def join(self, name, password=DUMMY):
        start = self.rig.clock()
        self.finished = None
        original = self.rig.service._report

        def report(*args):
            self.finished = self.rig.clock() - start
            original(*args)
        self.rig.service._report = report
        answer = self.rig.ask(join_text(name, password))
        self.rig.service._report = original
        return answer

    def assertBackHome(self):
        """The old network is saved, in use, and the failed one is gone."""
        self.assertEqual(self.backend.ssids(), [b"Home"])
        self.assertEqual(self.backend.active, self.old)
        self.assertEqual(self.rig.ask("STATUS"), OLD)


class Joining(Base):
    def test_success(self):
        self.assertEqual(self.join("New"), [
            "STATE JOINING", "STATE OK", "SSID " + pw.to_hex(b"New"),
            "IP 192.168.1.77", "NAME ender5.local"])
        profile, = self.backend.profiles.values()       # the old one is gone
        self.assertEqual(profile, {"ssid": b"New", "password": DUMMY, "disk": True})
        self.assertTrue(self.backend.attempt.closed)
        self.assertEqual(self.rig.ask("STATUS")[0], "STATE OK")

    def test_old_profile_stays_until_the_new_one_has_an_address(self):
        seen = []
        self.backend.during_wait = lambda: seen.append(
            (self.old in self.backend.profiles,
             self.backend.profiles[self.backend.attempt.profile]["disk"]))
        self.join("New")
        self.assertTrue(seen)
        self.assertEqual(set(seen), {(True, False)})

    def test_power_cut_right_after_connected(self):
        """At every moment at least one whole profile is on the card."""
        answers = []
        flush = self.backend.flush

        def note():
            answers.append(self.rig.port.take())
            flush()
        self.backend.flush = note
        self.join("New")
        self.assertIn("STATE OK", answers[0])       # the card may be slow, so answer first
        self.assertGreaterEqual(len(self.backend.card_history), 4)
        self.assertNotIn(set(), self.backend.card_history)
        self.assertEqual(self.backend.card, {self.backend.attempt.profile})
        self.assertEqual(self.backend.log[-1], ("flush",))

    def test_open_network(self):
        self.assertEqual(self.join("Cafe", None)[1], "STATE OK")

    def test_hidden_network(self):
        self.assertEqual(self.join("Attic")[1], "STATE OK")
        self.assertIn(("start", True), self.backend.log)

    def test_wrong_password(self):
        self.assertEqual(self.join("New", "wrong-password"),
                         ["STATE JOINING", "STATE BADPASS"])
        self.assertBackHome()

    def test_not_found(self):
        self.assertEqual(self.join("Gone"), ["STATE JOINING", "STATE NOTFOUND"])
        self.assertLess(self.finished, 40)
        self.assertBackHome()

    def test_no_address(self):
        self.assertEqual(self.join("Dead router"), ["STATE JOINING", "STATE NOADDR"])
        self.assertLess(self.finished, 40)
        self.assertBackHome()

    def test_timeout(self):
        self.assertEqual(self.join("Broken"), ["STATE JOINING", "STATE FAIL"])
        self.assertLess(self.finished, 40)
        self.assertBackHome()

    def test_slow_network_still_works(self):
        self.assertEqual(self.join("Slow")[1], "STATE OK")
        self.assertLess(self.finished, 40)

    def test_same_network_with_a_new_password(self):
        self.backend.world[b"Home"]["password"] = DUMMY
        self.backend.active = None
        self.assertEqual(self.join("Home")[1], "STATE OK")
        profile, = self.backend.profiles.values()
        self.assertEqual(profile["password"], DUMMY)

    def test_results_known_without_leaving_the_old_network(self):
        self.assertEqual(self.join("New", None)[1], "STATE BADPASS")
        self.assertEqual(self.join("Office")[1], "STATE FAIL")
        self.assertEqual(self.join("Cafe", DUMMY)[1], "STATE FAIL")
        self.assertEqual(self.backend.log, [])
        self.assertBackHome()

    def test_profile_cannot_be_saved(self):
        self.backend.fail.add("save")
        self.assertEqual(self.join("New"), ["STATE JOINING", "STATE FAIL"])
        self.assertBackHome()

    def test_join_cannot_start(self):
        self.backend.fail.add("start")
        self.assertEqual(self.join("New"), ["STATE JOINING", "STATE FAIL"])
        self.assertEqual(self.backend.log, [])      # never left the old network
        self.assertBackHome()

    def test_everything_fails(self):
        self.backend.fail |= {"networks", "scan", "saved", "start", "activate", "delete"}
        self.assertEqual(self.join("New"), ["STATE JOINING", "STATE FAIL"])

    def test_failure_without_an_old_network_is_remembered(self):
        self.backend.delete(self.old)
        self.join("New", "wrong-password")
        self.assertEqual(self.rig.ask("STATUS"), ["STATE BADPASS"])
        self.assertEqual(self.backend.profiles, {})

    def test_old_network_gone_too(self):
        del self.backend.world[b"Home"]
        self.backend.active = None
        self.assertEqual(self.join("New", "wrong-password")[1], "STATE BADPASS")
        self.assertEqual(self.backend.ssids(), [b"Home"])       # still saved
        self.assertEqual(self.rig.ask("STATUS"), ["STATE BADPASS"])

    def test_crash_is_reported_without_the_password(self):
        def crash(*_args, **_kwargs):
            raise RuntimeError("psk=" + DUMMY)
        self.backend.start = crash
        self.assertEqual(self.join("New"), ["STATE JOINING", "STATE FAIL"])
        self.assertIn("unexpected RuntimeError", self.output.getvalue())
        self.assertEqual(self.join("New"), ["STATE JOINING", "STATE FAIL"])

    def test_busy_while_joining(self):
        answers = []

        def ask():
            if not answers:
                for word in ("SCAN", "FORGET", join_text("Cafe", None), "STATUS", "HELLO 1"):
                    self.rig.say(word)
                answers.extend(self.rig.port.take())
        self.backend.during_wait = ask
        final = self.join("New")
        self.assertEqual(answers, ["STATE JOINING", "STATE BUSY", "STATE BUSY",
                                   "STATE BUSY", "STATE JOINING", "HELLO 1 PI"])
        self.assertEqual(final[0], "STATE OK")
        self.assertEqual(len(final), 4)

    def test_new_join_during_the_way_back(self):
        """After a wrong password the user tries again at once."""
        wait, done = self.rig.logic.wait, []

        def wait_and_retry(event, seconds):
            if not done:
                done.append(self.rig.port.take())
                self.backend.active = None
                self.rig.say(join_text("New", DUMMY))
            return wait(event, seconds)
        self.rig.logic.wait = wait_and_retry
        answer = self.join("New", "wrong-password")
        self.assertEqual(done, [["STATE JOINING", "STATE BADPASS"]])
        self.assertEqual(answer[:2], ["STATE JOINING", "STATE OK"])
        self.assertEqual(self.backend.ssids(), [b"New"])


class Listing(Base):
    def test_scan(self):
        self.backend.world[b"\0\0"] = {"signal": 99}
        self.assertEqual(self.rig.ask("SCAN"), [
            "AP 0 70 1 " + pw.to_hex(b"New"),
            "AP 1 60 2 " + pw.to_hex(b"Office"),
            "AP 2 50 1 " + pw.to_hex(b"Dead router"),
            "AP 3 50 1 " + pw.to_hex(b"Broken"),
            "AP 4 50 1 " + pw.to_hex(b"Slow"),
            "AP 5 40 1 " + pw.to_hex(b"Home"),
            "AP 6 20 0 " + pw.to_hex(b"Cafe"),
            "END 7"])

    def test_twenty_at_most_and_each_name_once(self):
        nets = [pw.Network(b"N%d" % (i % 30), i, 1) for i in range(90)]
        self.backend.networks = lambda: nets
        start = self.rig.clock()
        answer = self.rig.ask("SCAN")
        self.assertEqual(len(answer), 21)
        self.assertEqual(answer[0], "AP 0 89 1 " + pw.to_hex(b"N29"))
        self.assertEqual(answer[-1], "END 20")
        self.assertEqual(len({a.split()[-1] for a in answer[:-1]}), 20)
        self.assertLess(self.rig.clock() - start, 15)

    def test_failed_scan_still_ends(self):
        self.backend.fail.add("scan")
        self.assertEqual(self.rig.ask("SCAN"), ["END 0"])

    def test_second_scan_is_answered_once(self):
        self.rig.say("SCAN")
        self.assertEqual(self.rig.ask("SCAN").count("END 7"), 1)
        self.assertEqual(self.rig.ask("SCAN")[-1], "END 7")

    def test_join_stops_a_scan(self):
        self.rig.say("SCAN")
        answer = self.rig.ask(join_text("Cafe", None))
        self.assertEqual(answer[:2], ["STATE JOINING", "STATE OK"])
        self.assertFalse([a for a in answer if a.startswith(("AP", "END"))])
        self.assertEqual(self.rig.ask("SCAN")[-1], "END 7")


class Other(Base):
    def test_hello_and_status(self):
        self.assertEqual(self.rig.ask("HELLO 1"), ["HELLO 1 PI"])
        self.assertEqual(self.rig.ask("STATUS"), OLD)
        self.backend.active = None
        self.assertEqual(self.rig.ask("STATUS"), ["STATE IDLE"])
        self.backend.radio = False
        self.assertEqual(self.rig.ask("STATUS"), ["STATE OFF"])
        self.backend.fail.add("status")
        self.assertEqual(self.rig.ask("STATUS"), ["STATE OFF"])

    def test_forget_removes_every_profile(self):
        self.backend.add_saved(b"From the card", "written while preparing")
        self.assertEqual(self.rig.ask("FORGET"), ["STATE IDLE"])
        self.assertEqual(self.backend.log[-1], ("flush",))
        self.assertEqual(self.backend.profiles, {})
        self.assertEqual(self.rig.ask("STATUS"), ["STATE IDLE"])

    def test_forget_is_honest_if_a_profile_stays(self):
        self.backend.locked.add(self.old)
        self.backend.add_saved(b"Other", "other-password")
        self.assertEqual(self.rig.ask("FORGET"), ["STATE FAIL"])
        self.assertEqual(self.backend.ssids(), [b"Home"])

    def test_profile_from_the_card_is_replaced_by_a_join(self):
        self.backend.add_saved(b"From the card", "written while preparing")
        self.join("New")
        self.assertEqual(self.backend.ssids(), [b"New"])

    def test_silent_on_noise(self):
        self.rig.service.receive(b"start\necho:Marlin 2.1.3\nok\n@W SCAN*00\n" + bytes(300))
        self.assertEqual(self.rig.ask("BUSY"), [])
        self.assertEqual(self.rig.ask("FREE"), [])

    def test_saved_network_is_started_again_when_idle(self):
        self.backend.active = None
        for _ in range(4):
            self.rig.service.run_job()
            self.rig.clock.sleep(35)
        self.assertEqual(self.backend.log, [])
        self.rig.service.run_job()
        self.assertEqual(self.backend.log, [("activate", self.old)])


class PowerOff(Base):
    def power_off(self, state):
        self.rig.octoprint.now = state
        self.rig.say("POWEROFF")
        for thread in threading.enumerate():
            if thread.name == "power":
                thread.join(5)
        return self.rig.port.take()

    def test_every_octoprint_state(self):
        for state in (pw.PRINTING, pw.UNSURE, pw.DENIED):
            self.assertEqual(self.power_off(state), ["STATE BUSY"], state)
        self.assertEqual(self.rig.power, [])
        for state in (pw.READY, pw.CLOSED, pw.CONNECTING, pw.DOWN):
            self.setUp()
            self.assertEqual(self.power_off(state), ["STATE BYE"], state)
            self.assertEqual(self.rig.power, ["off"])

    def test_octoprint_hangs(self):
        release = threading.Event()
        self.rig.octoprint.state = lambda timeout: release.wait(10) and pw.READY
        self.assertEqual(self.power_off(pw.READY), ["STATE BUSY"])
        release.set()
        self.assertEqual(self.rig.power, [])

    def test_nothing_is_sent_after_bye(self):
        self.backend.during_wait = lambda: self.answers.extend(self.power_off(pw.READY))
        self.answers = []
        self.assertEqual(self.join("New"), [])
        self.assertEqual(self.answers, ["STATE JOINING", "STATE BYE"])
        self.assertEqual(self.rig.ask("STATUS"), [])
        self.assertEqual(self.backend.ssids(), [b"Home"])


class Threads(Base):
    def test_real_threads(self):
        """The same work with a real worker thread, and questions in between."""
        stop = threading.Event()
        worker = threading.Thread(target=self.rig.service.run_worker, args=(stop,))
        worker.start()
        try:
            for _ in range(50):
                self.rig.say("SCAN")
                self.rig.say(join_text("New", DUMMY))
                self.rig.say("HELLO 1")
                self.rig.say("STATUS")
                deadline = threading.Event()
                while self.rig.service._joining and not deadline.wait(0.001):
                    pass
        finally:
            stop.set()
            self.rig.service.stop_worker()
            worker.join(10)
        self.assertFalse(worker.is_alive())
        lines = self.rig.port.take()
        self.assertEqual(lines.count("HELLO 1 PI"), 50)
        self.assertGreaterEqual(lines.count("STATE OK"), 50)
        self.assertEqual(self.backend.ssids(), [b"New"])


if __name__ == "__main__":
    unittest.main()
