"""OctoPrint's web address with invented files: as in version 2.0.3 or, with old=True, 1.11.

Files, their pictures, one print, and the plugin "vibration_check". Answers were copied from OctoPrint's source
(server/api/files.py, job.py, connection.py and util/tornado.py).
"""

import base64
import hashlib
import http.server
import json
import os
import re
import tempfile
import threading
import time
from urllib.parse import parse_qs, unquote, urlsplit

from fakes import FakePlugin, pw

KEY = "DummyApiKey0123456789"
MODELS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tft", "assets", "models")


def model(name):
    """The PNG with 300 x 300 points of an example print."""
    with open(os.path.join(MODELS, name + ".png"), "rb") as file:
        return file.read()


def pictures_in(gcode):
    """What OctoPrint finds in a file: {"300x300": PNG}. It makes a PNG of a QOI too, but here that has no content."""
    found = {}
    for kind, size, data in re.findall(r"^; thumbnail(_QOI|) begin (\d+x\d+) \d+$(.*?)^; thumbnail\1 end",
                                       gcode.replace("\r", ""), re.MULTILINE | re.DOTALL):
        found[size] = b"" if kind else base64.b64decode(re.sub(r"[;\s]", "", data))
    return found


class FakeOctoPrintServer:
    """with FakeOctoPrintServer() as octo: pw.OctoPrint(octo.key_file, port=octo.port)"""

    def __init__(self, clock=time.monotonic, old=False):
        self.old = old
        self.files = {}             # path: {"display", "date", "size", "seconds", "pictures"}
        self.state = "Operational"  # the text that OctoPrint shows
        self.job = None             # path
        self.completion, self.left = None, None
        self.status = 0             # not 0: every answer
        self.slow = 0.0             # s before every answer
        self.ignores_start = False  # it says yes, but nothing begins
        self.before = None          # function(method, path), called before each answer
        self.plugin = FakePlugin(clock)
        self.requests = []          # "GET /api/job"
        self.answers = []           # the status of each
        folder = self._folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.key_file = os.path.join(folder.name, "key")
        with open(self.key_file, "w") as file:
            file.write(KEY)
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Handler)
        self.server.daemon_threads = True
        self.server.octo = self
        self.port = self.server.server_port
        threading.Thread(target=self.server.serve_forever, args=(0.05,), daemon=True).start()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        self.server.shutdown()
        self.server.server_close()
        self._folder.cleanup()

    def client(self):
        return pw.OctoPrint(self.key_file, port=self.port)

    def add(self, path, date=1000, size=5000, pictures=None, seconds=None, display=None):
        self.files[path] = {"display": display or path.split("/")[-1], "date": date, "size": size, "seconds": seconds,
                            "pictures": pictures or {}}
        return pw.file_id(path, date, size)

    def count(self, text):
        return len([line for line in self.requests if text in line])

    # -- what OctoPrint says --------------------------------------------------

    def entry(self, path):
        file, name = self.files[path], path.split("/")[-1]
        refs = {"resource": "http://x/api/files/local/" + path, "download": "http://x/downloads/files/local/" + path}
        if file["pictures"] and not self.old:
            for size in file["pictures"]:
                refs["thumbnail_" + size] = "http://x/downloads/thumbs/local/%s?size=%s&_cb=1" % (path, size)
            refs["thumbnail"] = "http://x/downloads/thumbs/local/%s?_cb=1" % path
        return {"name": name, "display": file["display"], "path": path, "origin": "local", "user": "somebody",
                "type": "machinecode" if name.endswith((".gcode", ".gco", ".g")) else "model",
                "typePath": [], "date": file["date"], "size": file["size"], "refs": refs, "prints": None,
                "gcodeAnalysis": {"estimatedPrintTime": file["seconds"]} if file["seconds"] else None}

    def tree(self):
        top = []
        for path in self.files:
            place, *names = top, *path.split("/")
            for number, name in enumerate(names[:-1]):
                folder = "/".join(names[:number + 1])
                found = [item for item in place if item["path"] == folder]
                if not found:
                    found = [{"name": name, "display": name, "path": folder, "origin": "local", "type": "folder",
                              "typePath": ["folder"], "date": 1, "size": 1, "children": []}]
                    place += found
                place = found[0]["children"]
            place.append(self.entry(path))
        return top

    def busy(self):
        return self.state.startswith(("Starting", "Printing", "Paus", "Resum", "Cancel", "Finish"))

    def answer(self, method, url, body, etag):
        """Return (status, data or bytes, etag)."""
        address = urlsplit(url)
        path, more = unquote(address.path), parse_qs(address.query)
        if path == "/api/version":
            version = "1.11.0" if self.old else "2.0.3"
            return 200, {"api": "0.1", "server": version, "text": "OctoPrint " + version}, None
        if path == "/api/connection":
            if body:
                self.state = "Offline" if body["command"] == "disconnect" else "Operational"
                return 204, None, None
            return 200, {"current": {"state": self.state}, "options": {}}, None
        if path == "/api/job":
            file = dict.fromkeys(("name", "path", "display", "origin", "size", "date"))
            if self.job:
                file = {key: value for key, value in self.entry(self.job).items() if key in file}
            return 200, {"job": {"file": file, "estimatedPrintTime": None, "user": "somebody"}, "state": self.state,
                         "progress": {"completion": self.completion, "filepos": 1, "printTimeLeft": self.left}}, None
        if path == "/api/plugin/vibration_check":
            return 200, self.plugin.command(body["command"]) if body else self.plugin.status(), None
        if path == "/api/files/local" and method == "GET":
            data = {"files": self.tree() if more.get("recursive") == ["true"] else []}
            now = '"%s"' % hashlib.sha1(json.dumps(data).encode()).hexdigest()
            return (304, None, now) if etag == now else (200, data, now)
        if path.startswith("/api/files/local/"):
            return self.one_file(method, path[len("/api/files/local/"):], body)
        if path.startswith("/downloads/thumbs/local/") and not self.old:
            found = self.files.get(path[len("/downloads/thumbs/local/"):], {}).get("pictures", {})
            data = found.get(more["size"][0]) or next(iter(found.values()), None)
            return (200, data, None) if data is not None else (404, None, None)
        return 404, None, None

    def one_file(self, method, path, body):
        if path not in self.files:
            return 404, None, None
        if method == "GET":
            return 200, self.entry(path), None
        if method == "DELETE":
            if self.busy() and self.job == path:
                return 409, None, None
            if self.job == path:
                self.job = None
            del self.files[path]
            return 204, None, None
        assert body == {"command": "select", "print": True}, body
        if self.busy() or self.state != "Operational":
            return 409, None, None
        if not self.ignores_start:
            self.job, self.state, self.completion, self.left = path, "Starting", 0.0, None
        return 204, None, None


class _Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        octo = self.server.octo
        length = int(self.headers.get("Content-Length") or 0)
        body = json.loads(self.rfile.read(length)) if length else None
        octo.requests.append("%s %s" % (self.command, self.path))
        if octo.before:
            octo.before(self.command, self.path)
        time.sleep(octo.slow)
        etag = None
        if octo.status:
            status, data = octo.status, None
        elif self.headers.get("X-Api-Key") != KEY:
            status, data = 403, {"error": "no"}
        else:
            status, data, etag = octo.answer(self.command, self.path, body, self.headers.get("If-None-Match"))
        octo.answers.append(status)
        raw = b"" if data is None else data if isinstance(data, bytes) else json.dumps(data).encode()
        try:
            self.send_response(status)
            if etag:
                self.send_header("ETag", etag)
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)
        except OSError:
            pass                    # nobody waits any more

    do_POST = do_DELETE = do_GET

    def log_message(self, *_):
        pass


def example_files(octo, now=None):
    """What somebody could have sent. For the simulated screen."""
    now = int(now or time.time())
    for number, (path, name, seconds) in enumerate((
            ("Plant_pot_PLA_2h10m.gcode", "pot", None), ("Phone_stand_PETG_1h5m.gcode", "stand", None),
            ("Haken f\u00fcr die T\u00fcr_PLA_45m12s.gcode", "hook", None), ("parts/Clip.gcode", None, 1500),
            ("A very long name of a part that nobody can read to its end_TPU_1d2h5m.gcode", "hook", None),
            ("old_file.gcode", None, None))):
        octo.add(path, now - 4000 * number, 100000 + number, {"300x300": model(name)} if name else None, seconds)
