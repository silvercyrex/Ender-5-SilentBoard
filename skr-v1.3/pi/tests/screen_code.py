"""The touch screen's own C code as a library for the tests. Needs a C compiler: the environment variable ZIG with the
path of zig.exe. Without it these tests are skipped."""

import ctypes
import os
import re
import shutil
import subprocess
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
TFT = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tft")
ZIG = os.environ.get("ZIG") or shutil.which("zig")

LINK = ["WiFi/WiFiLink.c", "UI/PiLink.c"]
# With the vibration page, and without the code for pictures
VIBRATION = LINK + ["WiFi/Vibration.c", os.path.join(HERE, "screen", "no_pictures.c")]
PICTURES = LINK + ["UI/Pictures.c", "UI/ui_store.c", os.path.join(HERE, "screen", "screen.c")]

SEND, MS, WIPE = (ctypes.CFUNCTYPE(None, ctypes.c_char_p), ctypes.CFUNCTYPE(ctypes.c_uint32),
                  ctypes.CFUNCTYPE(ctypes.c_bool))
_lock, _built = threading.Lock(), {}


class Io(ctypes.Structure):             # WIFI_LINK_IO
    _fields_ = [("ms", MS), ("send", SEND), ("wipe", WIPE)]


def _with_curves(folder):
    """PiLink.c with PI_CURVES switched on. It is off in the screen to save space, but the code is there."""
    for name in ("PiLink.c", "PiLink.h"):
        with open(os.path.join(TFT, "UI", name), encoding="utf-8") as file:
            text = re.sub(r"(#define PI_CURVES) \d", r"\1 1", file.read())
        with open(os.path.join(folder, name), "w", encoding="utf-8") as file:
            file.write(text)
    return os.path.join(folder, "PiLink.c")


def load(files, curves=False):
    """The library. A new copy each time, because the C code keeps its state in itself."""
    with _lock:
        key = (*files, curves)
        if key not in _built:
            folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
            target = ["-target", "x86_64-windows-gnu"] if os.name == "nt" else ["-fPIC"]
            strict = ["-Wall", "-Werror"] if files is VIBRATION else ["-w"]
            paths = [os.path.join(TFT, name) for name in files]      # a full path stays as it is
            if curves:
                paths[files.index("UI/PiLink.c")] = _with_curves(folder.name)
            subprocess.run([ZIG, "cc", *target, "-shared", "-O1", *strict, "-I", os.path.join(HERE, "screen"),
                            "-I", os.path.join(TFT, "UI"), "-I", os.path.join(TFT, "WiFi"),
                            "-o", os.path.join(folder.name, "screen"), *paths], check=True)
            _built[key] = [folder, 0]
        _built[key][1] += 1
        folder, number = _built[key]
        path = os.path.join(folder.name, "screen%d.dll" % number)
        shutil.copy(os.path.join(folder.name, "screen"), path)
        return ctypes.CDLL(path)
