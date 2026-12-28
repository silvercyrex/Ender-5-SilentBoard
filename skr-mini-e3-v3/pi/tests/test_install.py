"""Runs install.sh in a folder that looks like a Raspberry Pi.

System commands are replaced by small stand-ins that write down their calls.
This checks the script's logic and that a second run changes nothing. It does
not prove that it works on a real Pi.
"""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GIT_BASH = r"C:\Program Files\Git\bin\bash.exe"
BASH = GIT_BASH if os.path.exists(GIT_BASH) else shutil.which("bash")

STUB = r'''#!/bin/bash
name=$(basename "$0")
printf '%s\n' "$name $*" >> "$PRINTER_WIFI_TEST_ROOT/calls"
state=$PRINTER_WIFI_TEST_ROOT/state
case "$name $*" in
  "systemctl is-active"*) exit 0 ;;
  "systemctl cat"*) [ -e "$PRINTER_WIFI_TEST_ROOT/units/$3" ] ;;
  "systemctl cat "*) exit 1 ;;
  "systemctl is-enabled"*) cat "$state/$2" 2>/dev/null ;;
  "systemctl mask"*) echo masked > "$state/$2" ;;
  "systemctl enable"*) echo enabled > "$state/$2" ;;
  "systemctl show"*) echo 1000 ;;
  "getent passwd"*) echo "pi:x:1000:1000::/home/pi:/bin/bash" ;;
  "id -nG"*) cat "$state/groups" ;;
  "usermod -aG spi"*) echo "pi dialout spi" > "$state/groups" ;;
  "raspi-config nonint get_spi"*) cat "$state/spi" 2>/dev/null || echo 1 ;;
  "raspi-config nonint do_spi 0"*) echo 0 > "$state/spi"
     echo "dtparam=spi=on" >> "$PRINTER_WIFI_TEST_ROOT/boot/firmware/config.txt" ;;
  "raspi-config nonint get_wifi_country"*) cat "$state/country" 2>/dev/null ;;
  "raspi-config nonint do_wifi_country"*) echo "$3" > "$state/country"
     sed -i "s/$/ cfg80211.ieee80211_regdom=$3/" "$PRINTER_WIFI_TEST_ROOT/boot/firmware/cmdline.txt" ;;
  "raspi-config nonint do_hostname"*) echo "$3" > "$PRINTER_WIFI_TEST_ROOT/etc/hostname" ;;
  "dpkg -s"*) [ -e "$state/pkg-$2" ] && echo "Status: install ok installed" ;;
  "apt-get install"*) for p in "$@"; do touch "$state/pkg-$p"; done ;;
esac
'''

KEY = "DummyApiKey0123456789"
PLUGIN = "home/pi/.octoprint/plugins/vibration_check"
DROP_IN = "etc/systemd/system/octoprint.service.d/90-vibration-check.conf"


@unittest.skipUnless(BASH, "needs bash")
class Install(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = folder.name
        for name in ("units", "state", "bin", "home/pi/.octoprint/logs"):
            os.makedirs(os.path.join(self.root, name))
        self.put("proc/device-tree/model", "Raspberry Pi 3 Model A Plus Rev 1.0\0")
        self.put("proc/cmdline", "console=serial0,115200 root=x")
        self.put("etc/os-release", 'ID=debian\nVERSION_ID="12"\n')
        self.put("etc/hostname", "octopi\n")
        self.put("etc/fstab", "PARTUUID=1-02 / ext4 defaults,noatime 0 1\n")
        self.put("usr/share/zoneinfo/iso3166.tab", "# codes\nDE\tGermany\nUS\tUnited States\n")
        self.put("boot/firmware/config.txt", "dtparam=audio=on\n[pi4]\narm_boost=1\n")
        self.put("boot/firmware/cmdline.txt",
                 "console=serial0,115200 console=tty1 root=PARTUUID=1-02 rootwait\n")
        self.put("boot/firmware/wifi.nmconnection",
                 "[wifi]\nssid=Workshop\n[wifi-security]\npsk=workshop-secret\n")
        self.put("etc/NetworkManager/system-connections/wifi.nmconnection", "[wifi]\n")
        for unit in ("copy-network-manager-config@wlan0.service", "hciuart.service"):
            self.put("units/" + unit, "")
        self.put("state/groups", "pi dialout\n")
        for name in ("systemctl", "getent", "raspi-config", "dpkg", "apt-get", "python3", "id", "usermod", "chown"):
            self.put("bin/" + name, STUB)
            os.chmod(os.path.join(self.root, "bin", name), 0o755)

    def put(self, name, text):
        path = os.path.join(self.root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", newline="\n") as file:
            file.write(text)

    def get(self, name):
        with open(os.path.join(self.root, name), newline="") as file:
            return file.read()

    def run_script(self, *options, answers="", folder=HERE):
        self.put("calls", "")
        root = self.root.replace("\\", "/")
        env = dict(os.environ, PRINTER_WIFI_TEST_ROOT=root)
        script = 'PATH="$(cd "$PRINTER_WIFI_TEST_ROOT/bin" && pwd):$PATH"; exec bash "$0" "$@"'
        result = subprocess.run(
            [BASH, "-c", script, folder.replace("\\", "/") + "/install.sh", *options],
            input=answers.encode(), env=env, capture_output=True, timeout=120)
        return result.returncode, (result.stdout + result.stderr).decode()

    def files(self):
        found = {}
        for folder, _, names in os.walk(self.root):
            for name in names:
                path = os.path.relpath(os.path.join(folder, name), self.root)
                if path != "calls":
                    with open(os.path.join(folder, name), "rb") as file:
                        found[path] = file.read()
        return found

    def test_dry_run_changes_nothing(self):
        before = self.files()
        code, text = self.run_script("--dry-run")
        self.assertEqual(code, 0, text)
        self.assertEqual(self.files(), before)
        for part in ("python3-jeepney", "from octopi to ender5", "Bluetooth off",
                     "country is not set", "SPI on", "group spi", "plugins/vibration_check/check.py",
                     "/opt/printer-shaper/listener.py", "logs in RAM", "password from the boot"):
            self.assertIn(part, text)

    def test_no_means_no(self):
        before = self.files()
        code, text = self.run_script(answers="us\n\n%s\nn\n" % KEY)
        self.assertEqual(code, 1, text)
        self.assertEqual(self.files(), before)

    def test_full_run_and_second_run(self):
        # From a copy with "shaper" inside, as the README says. Nobody changes it during the test.
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        copy, skip = os.path.join(folder.name, "printer-pi"), shutil.ignore_patterns("tests", "__pycache__")
        shutil.copytree(HERE, copy, ignore=skip)
        shutil.copytree(os.path.join(os.path.dirname(HERE), "shaper"), os.path.join(copy, "shaper"), ignore=skip)
        code, text = self.run_script(answers="us\n\n%s\ny\n" % KEY, folder=copy)
        self.assertEqual(code, 0, text)
        self.assertNotIn(KEY, text)
        self.assertNotIn(KEY, self.get("calls"))        # never on a command line
        self.assertEqual(self.get("etc/printer-wifi/octoprint.key"), KEY + "\n")
        self.assertEqual(self.get("boot/firmware/cmdline.txt"),
                         "console=tty1 root=PARTUUID=1-02 rootwait "
                         "cfg80211.ieee80211_regdom=US\n")
        self.assertTrue(self.get("boot/firmware/config.txt").endswith(
            "arm_boost=1\ndtparam=spi=on\n# BEGIN printer-wifi\n[all]\nenable_uart=1\n"
            "dtoverlay=disable-bt\n# END printer-wifi\n"))
        self.assertIn("console=serial0", self.get("boot/firmware/cmdline.txt.before-printer-wifi"))
        self.assertEqual(self.get("etc/hostname"), "ender5\n")
        self.assertNotIn("workshop-secret", self.get("boot/firmware/wifi.nmconnection"))
        self.assertIn("/home/pi/.octoprint/logs tmpfs", self.get("etc/fstab"))
        self.assertTrue(self.get("etc/fstab").startswith("PARTUUID=1-02 / ext4"))
        self.assertIn("sudo reboot", text)
        for unit in ("copy-network-manager-config@wlan0.service", "hciuart.service",
                     "serial-getty@ttyAMA0.service"):
            self.assertEqual(self.get("state/" + unit), "masked\n")
        for name in ("printer_wifi.py", "picture.py"):
            with open(os.path.join(HERE, name), "rb") as ours:
                with open(os.path.join(self.root, "opt/printer-wifi", name), "rb") as file:
                    self.assertEqual(file.read(), ours.read())
        # As the service starts it: "-I" does not look for picture.py by itself
        run = subprocess.run([sys.executable, "-I", os.path.join(self.root, "opt/printer-wifi/printer_wifi.py"), "--help"],
                             capture_output=True, text=True, cwd=self.root)
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(        # the loader needs all of them
            sorted(os.listdir(os.path.join(self.root, "opt/printer-wifi/octoprint/scripts"))),
            sorted(os.listdir(os.path.join(HERE, "octoprint", "scripts"))))

        # the vibration check
        self.assertIn("usermod -aG spi pi", self.get("calls"))
        self.assertIn("chown -R 1000:1000", self.get("calls"))
        self.assertIn("[Service]\nLimitRTPRIO=10\n", self.get(DROP_IN))
        for ours, installed in ((os.path.join(copy, "octoprint", "plugins", "vibration_check"), PLUGIN),
                                (os.path.join(copy, "shaper"), "opt/printer-shaper")):
            names = sorted(name for name in os.listdir(ours) if name.endswith(".py"))
            self.assertEqual(sorted(os.listdir(os.path.join(self.root, installed))), names)
            for name in names:
                with open(os.path.join(ours, name), "rb") as file:
                    self.assertEqual(self.get(installed + "/" + name).encode(), file.read())

        before = self.files()
        code, text = self.run_script(answers="\n\n\n", folder=copy)
        self.assertEqual(code, 0, text)
        self.assertIn("none, everything is already set up", text)
        self.assertEqual(self.files(), before)

    def test_without_the_vibration_check(self):
        code, text = self.run_script("--yes", "--country", "DE", "--no-vibration")
        self.assertEqual(code, 0, text)
        self.assertNotIn("vibration", text)
        for name in (DROP_IN, PLUGIN, "opt/printer-shaper", "state/spi"):
            self.assertFalse(os.path.exists(os.path.join(self.root, name)), name)
        # Add it later, on a Pi that has its serial port already
        self.put("proc/cmdline", "root=x")
        os.makedirs(os.path.join(self.root, "dev"))
        self.put("bin/readlink", "#!/bin/bash\necho /dev/ttyAMA0\n")
        os.chmod(os.path.join(self.root, "bin", "readlink"), 0o755)
        code, text = self.run_script("--yes", "--country", "DE")
        self.assertEqual(code, 0, text)
        self.assertIn("sudo systemctl restart octoprint", text)
        self.assertTrue(self.get("boot/firmware/config.txt").endswith("disable-bt\n# END printer-wifi\n"))
        code, text = self.run_script("--yes", "--country", "DE")
        self.assertIn("none, everything is already set up", text)
        self.assertNotIn("restart octoprint", text)

    def test_vibration_check_without_octoprint_or_program(self):
        shutil.rmtree(os.path.join(self.root, "home"))
        code, text = self.run_script("--yes", "--country", "DE")
        self.assertEqual(code, 0, text)
        self.assertIn("vibration check is left out", text)
        self.assertFalse(os.path.exists(os.path.join(self.root, "opt/printer-shaper")))
        # Only the folder "pi" was copied to the Pi
        copy = os.path.join(self.root, "only-pi")
        shutil.copytree(HERE, copy, ignore=shutil.ignore_patterns("tests", "__pycache__"))
        before = self.files()
        code, text = self.run_script("--yes", "--country", "DE", folder=copy)
        self.assertEqual(code, 1)
        self.assertIn("folder 'shaper' is missing", text)
        self.assertEqual(self.files(), before)

    def test_new_folder_was_copied_into_the_old_one(self):
        """What scp does if printer-pi is still there from last time: old pi, new pi in it, new shaper."""
        old = os.path.join(self.root, "printer-pi")
        for folder in (old, os.path.join(old, "pi")):
            shutil.copytree(HERE, folder, ignore=shutil.ignore_patterns("tests", "__pycache__"))
        shutil.copytree(os.path.join(os.path.dirname(HERE), "shaper"), os.path.join(old, "shaper"),
                        ignore=shutil.ignore_patterns("tests", "__pycache__"))
        before = self.files()
        for options in (("--dry-run",), ("--yes", "--country", "DE")):
            code, text = self.run_script(*options, folder=old)
            self.assertEqual(code, 1)
            self.assertIn("second installer", text)
            self.assertEqual(self.files(), before)

    def test_unfinished_wifi_file_is_not_thrown_away(self):
        os.remove(os.path.join(self.root, "etc/NetworkManager/system-connections/wifi.nmconnection"))
        code, text = self.run_script("--yes", "--country", "DE")
        self.assertEqual(code, 0, text)
        self.assertIn("not saved yet", text)
        self.assertIn("workshop-secret", self.get("boot/firmware/wifi.nmconnection"))
        # OctoPi must still be able to save it at the next start
        unit = "state/copy-network-manager-config@wlan0.service"
        self.assertFalse(os.path.exists(os.path.join(self.root, unit)))
        self.put("etc/NetworkManager/system-connections/wifi.nmconnection", "[wifi]\n")
        code, text = self.run_script("--yes", "--country", "DE")
        self.assertEqual(code, 0, text)
        self.assertEqual(self.get(unit), "masked\n")
        self.assertNotIn("workshop-secret", self.get("boot/firmware/wifi.nmconnection"))

    def test_wrong_machine_or_input(self):
        cases = {
            "made for a Raspberry Pi 3A+": lambda: self.put(
                "proc/device-tree/model", "Raspberry Pi 5 Model B Rev 1.0"),
            "Debian 12": lambda: self.put("etc/os-release", 'VERSION_ID="11"\n'),
        }
        for message, prepare in cases.items():
            self.setUp()
            prepare()
            before = self.files()
            code, text = self.run_script("--yes", "--country", "US")
            self.assertEqual(code, 1)
            self.assertIn(message, text)
            self.assertEqual(self.files(), before)
        self.setUp()
        for options in (("--country", "XX"), ("--country", "USA"), ("--country",), ("--what",),
                        (), ("--country", "US", "--hostname", "My Printer")):
            code, text = self.run_script("--yes", *options)
            self.assertEqual(code, 1, options)
            self.assertIn("STOPPED", text, options)


if __name__ == "__main__":
    unittest.main()
