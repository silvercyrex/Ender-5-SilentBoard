"""The real service with invented networks, for testing a screen on a PC.

  python fake_service.py            wait on TCP 127.0.0.1:5333
  python fake_service.py --serial COM5      use a 3.3 V USB-serial adapter

Networks: Home and Bad router (password: password1), Cafe (open),
Office (not supported). Bad router gives no address. No real Wi-Fi is touched.
A vibration calibration (SHAPE) takes 24 seconds and always ends well.
OctoPrint has six invented files. A print that was started ends after two minutes.
"""

import argparse
import logging
import os
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fake_octoprint import FakeOctoPrintServer, example_files  # noqa: E402
from fakes import FakeBackend, pw  # noqa: E402

WORLD = {
    b"Home": {"password": "password1", "signal": 82},
    b"Cafe": {"signal": 55},
    b"Office": {"signal": 48, "security": pw.UNSUPPORTED},
    b"Bad router": {"password": "password1", "signal": 35, "problem": "noaddr"},
    "Caf\u00e9 \u7f51".encode(): {"password": "password1", "signal": 20},
}


class RealClock:
    def __call__(self):
        return time.monotonic()

    def sleep(self, seconds):
        time.sleep(seconds)


class SocketPort:
    def __init__(self, connection):
        self.connection = connection

    def write(self, data):
        self.connection.sendall(data)

    def read(self):
        return self.connection.recv(256)


class Octo(FakeOctoPrintServer):
    """With a print that goes on by itself."""

    LENGTH = 120.0          # s
    begun = None

    def answer(self, method, url, body, etag):
        if self.job and self.begun is None and self.busy():
            self.begun = time.monotonic()
        if self.begun is not None:
            passed = time.monotonic() - self.begun
            self.completion, self.left = 100 * passed / self.LENGTH, self.LENGTH - passed
            self.state = "Starting" if passed < 1 else "Printing"
            if passed >= self.LENGTH or not self.job:
                self.begun, self.state, self.completion, self.left = None, "Operational", 100, 0
        return super().answer(method, url, body, etag)


def make_service(port, octo):
    clock = RealClock()
    octoprint = octo.client()
    guard = pw.PrintGuard(octoprint)
    return pw.Service(port, pw.JoinLogic(FakeBackend(clock, WORLD)), guard, octoprint,
                      lambda: print("the Pi would shut down now"), lambda: "ender5.local"), guard


def serve(port, stop):
    octo = Octo()
    example_files(octo)
    service, guard = make_service(port, octo)
    for work in service.files.loops():
        threading.Thread(target=work, args=(stop,), daemon=True).start()
    threading.Thread(target=service.run_worker, args=(stop,), daemon=True).start()
    threading.Thread(target=guard.run, args=(stop,), daemon=True).start()
    threading.Thread(target=service.calibration.run, args=(stop,), daemon=True).start()
    while not stop.is_set():
        data = port.read()
        if not data and isinstance(port, SocketPort):
            break
        service.receive(data)
    stop.set()
    service.stop_worker()
    service.calibration.wake()
    service.files.wake()
    octo.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial")
    parser.add_argument("--port", type=int, default=5333)
    args = parser.parse_args()
    logging.basicConfig(stream=sys.stderr, level=logging.INFO)
    if args.serial:
        serve(pw.SerialPort(args.serial), threading.Event())
    with socket.create_server(("127.0.0.1", args.port)) as server:
        print("waiting on 127.0.0.1:%d" % args.port, flush=True)
        while True:
            connection, _ = server.accept()
            with connection:
                serve(SocketPort(connection), threading.Event())


if __name__ == "__main__":
    main()
