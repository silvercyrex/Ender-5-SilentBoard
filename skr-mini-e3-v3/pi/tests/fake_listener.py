"""Stands in for shaper/listener.py: follows contract 1, without a sensor and much faster.

What it does comes from "behaviour.json" next to the baseline file: {"X": {...}, "Y": {...}} with
  verdict, frequency, damping     the result
  error                           a code: give up instead, at the moment "when": "ready", "begin" or "result"
  simple, again                   false: see "The listener" in docs/PROTOCOL.md
  too strong                      ask for a second try with --strength 1
  hang                            never answer after this moment, also not to "stop"
  think                           seconds before the result
  command, junk, crash            a wrong command, strange text on stdout, end without a word
"""

import json
import os
import sys
import threading
import time

DURATION = 0.4


def main():
    given = dict(zip(sys.argv[1::2], sys.argv[2::2]))
    axis, baseline = given["--axis"], given["--baseline"]
    folder = os.path.dirname(baseline)
    with open(os.path.join(folder, "behaviour.json")) as file:
        todo = json.load(file).get(axis, {})
    if todo.get("too strong") and given.get("--strength") != "1":
        todo.update(error="UNCLEAR", when="result")
    words, stop = [], threading.Event()

    def listen():
        for line in sys.stdin:
            words.append(line.split())
            if words[-1] == ["stop"]:
                break
        if not todo.get("hang"):
            stop.set()

    def say(**event):
        print(json.dumps(event), flush=True)

    def reached(moment):
        if todo.get("hang") == moment:
            time.sleep(30)
        if todo.get("crash") == moment:
            os._exit(3)
        if todo.get("error") and todo.get("when", "ready") == moment:
            say(event="error", code=todo["error"], text="Pretended trouble.",
                **({"strength": 1} if todo.get("too strong") else {}))
            os._exit(0)

    threading.Thread(target=listen, daemon=True).start()
    if todo.get("junk"):
        print("Warning: something\n[1]\n{\"no\": 1}", flush=True)
    reached("ready")
    say(event="ready", duration=DURATION, rate=3200,
        command=todo.get("command", "M495 %s A60 C2 F30 T60 O20 S" % axis))
    while not any(word[0] == "begin" for word in words):
        if stop.wait(0.005):
            return
    with open(os.path.join(folder, "begun-" + axis), "w") as file:
        file.write(next(word[1] for word in words if word[0] == "begin"))
    reached("begin")
    if stop.wait(DURATION):
        return
    say(event="recorded")
    reached("result")
    if stop.wait(todo.get("think", 0.05)):
        return
    verdict = todo.get("verdict", "measured" if given["--mode"] == "full" else "same")
    if given["--mode"] == "full":
        with open(baseline + ".new", "a") as file:
            file.write(axis)
    say(event="result", ok=verdict != "unclear", verdict=verdict, frequency=todo.get("frequency", 45.0),
        damping=todo.get("damping", 0.06), note="",
        **{name: todo[name] for name in ("simple", "again") if name in todo})


if __name__ == "__main__":
    main()
