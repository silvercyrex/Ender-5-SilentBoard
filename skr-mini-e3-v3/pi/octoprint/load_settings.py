#!/usr/bin/env python3
"""Load the start, pause, resume and stop scripts and the settings into OctoPrint.

Shows every change first and asks before it writes. Safe to run again: only
differences are sent. Uses OctoPrint's REST API on this Pi.
"""

import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import printer_wifi  # noqa: E402

SPEED = 115200
PROFILE = "/api/printerprofiles/_default"


class Problem(Exception):
    pass


def ask_octoprint(client, method, path, body=None):
    try:
        status, data = client.request(method, path, body, timeout=20.0)
    except printer_wifi.OctoPrintError as err:
        raise Problem("OctoPrint did not answer (%s)." % err) from None
    if status in (0, 502, 503):
        raise Problem("OctoPrint is not running yet. Wait a minute and try again.")
    if status in (401, 403):
        raise Problem("OctoPrint refuses the API key. It must belong to an administrator.")
    if status not in (200, 204):
        raise Problem("OctoPrint answered HTTP %d to %s %s." % (status, method, path))
    return data


def differences(wanted, current, path=""):
    """Yield (path, old, new). Skips parts that this OctoPrint does not have."""
    for key, value in wanted.items():
        name = path + key
        if isinstance(value, dict):
            if isinstance(current.get(key), dict):
                yield from differences(value, current[key], name + ".")
        elif key in current and current[key] != value:
            yield name, current[key], value


def keep_known(wanted, current):
    """The wanted settings without the parts this OctoPrint does not have."""
    known = {}
    for key, value in wanted.items():
        if isinstance(value, dict):
            if isinstance(current.get(key), dict):
                known[key] = keep_known(value, current[key])
        elif key in current:
            known[key] = value
    return known


def knows_pause_settings(current):
    """True if this OctoPrint has the two settings that Pause depends on.

    They are in the plugin's part in OctoPrint 2 and in "serial" in OctoPrint 1.
    """
    new = (current.get("plugins") or {}).get("serial_connector") or {}
    old = current.get("serial") or {}
    return ("logPositionOnPause" in new and "positionLogWait" in (new.get("timeout") or {})
            or "logPositionOnPause" in old and "timeoutPositionLogWait" in old)


def read_scripts():
    folder = os.path.join(HERE, "scripts")
    scripts = {}
    for name in sorted(os.listdir(folder)):
        with open(os.path.join(folder, name), encoding="ascii") as file:
            scripts[name] = file.read().replace("\r\n", "\n")
    return scripts


def read_json(name):
    with open(os.path.join(HERE, name), encoding="ascii") as file:
        return json.load(file)


def choose_port(wanted, show):
    """The printer's USB port, or None after telling what to do."""
    if wanted:
        return wanted
    ports = printer_wifi.find_printer_ports()
    if not ports:
        show("  NOT FOUND: the printer's USB port, so it cannot be saved.")
        show("  Connect the printer, switch it on and run this again.")
    elif len(ports) > 1:
        show("  MORE THAN ONE USB port looks like the printer:")
        for port in ports:
            show("      " + port)
        show("  Unplug the other device, or add --port with the right one.")
    else:
        return ports[0]
    return None


def load(client, confirm, show=print, port=None):
    """Do the work. Returns True if everything is as it should be."""
    if client.state() == printer_wifi.PRINTING:
        raise Problem("A print is running. Try again when it has finished.")
    current = ask_octoprint(client, "GET", "/api/settings")
    settings, scripts = read_json("settings.json"), read_scripts()
    profile = read_json("printer_profile.json")
    good = True

    old_scripts = (current.get("scripts") or {}).get("gcode") or {}
    new_scripts = {name: text for name, text in scripts.items()
                   if (old_scripts.get(name) or "").strip() != text.strip()}
    for name in new_scripts:
        old = (old_scripts.get(name) or "").strip()
        show("  script %s: %s" % (name, "replace this text:" if old else "new"))
        for text in old.splitlines():
            show("      | " + text)
    changes = list(differences(settings, current))
    old_profile = ask_octoprint(client, "GET", PROFILE)
    changes += [("printer " + name, old, new) for name, old, new in
                differences(profile["profile"], old_profile)]
    for name, old, new in changes:
        show("  %s: %s -> %s" % (name, json.dumps(old), json.dumps(new)))
    port = choose_port(port, show)
    if port:
        show("  connection: %s at %d, connect at start" % (port, SPEED))
    else:
        good = False
    if "btt_touch_support" not in (current.get("plugins") or {}):
        show("  NOT INSTALLED: the plugin 'BTT TFT TouchScreen Support'.")
        show("  Install it in OctoPrint (README, step 6) and run this again.")
        good = False
    if not knows_pause_settings(current):
        show("  NOT FOUND: OctoPrint's setting for how long Pause waits for the position.")
        show("  Without it a pause in long lines does not park the head. This OctoPrint")
        show("  version was not checked with these scripts (README, step 5).")
        good = False

    if not confirm():
        return False
    body = keep_known(settings, current)
    if new_scripts:
        body["scripts"] = {"gcode": new_scripts}
    ask_octoprint(client, "POST", "/api/settings", body)
    ask_octoprint(client, "PATCH", PROFILE, profile)

    if port:
        try:
            ask_octoprint(client, "POST", "/api/connection", {
                "command": "connect", "connector": "serial",
                "parameters": {"port": port, "baudrate": SPEED},    # OctoPrint 2
                "port": port, "baudrate": SPEED,                    # OctoPrint 1
                "save": True, "autoconnect": True})
        except Problem as err:
            show("  The printer's USB port could not be saved. %s" % err)
            show("  Check the cable, switch the printer on and run this again.")
            good = False

    now = ask_octoprint(client, "GET", "/api/settings")
    stored = (now.get("scripts") or {}).get("gcode") or {}
    if list(differences(settings, now)) or any(
            (stored.get(name) or "").strip() != text.strip()
            for name, text in scripts.items()):
        raise Problem("OctoPrint did not keep all settings.")
    return good


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--key-file", default="/etc/printer-wifi/octoprint.key")
    parser.add_argument("--port", help="the printer's USB port, if it is not found by itself")
    parser.add_argument("--yes", action="store_true", help="do not ask")
    parser.add_argument("--dry-run", action="store_true", help="only show the changes")
    args = parser.parse_args()

    def confirm():
        if args.dry_run:
            print("Nothing was changed.")
            return False
        return args.yes or input("Write this to OctoPrint? [y/N] ").strip().lower() == "y"

    try:
        good = load(printer_wifi.OctoPrint(args.key_file), confirm, port=args.port)
    except Problem as err:
        print("Stopped: %s" % err)
        return 1
    if good:
        print("OctoPrint is set up. Restart OctoPrint once.")
    return 0 if good or args.dry_run else 1


if __name__ == "__main__":
    sys.exit(main())
