# /// script
# requires-python = ">=3.12"
#
# [tool.orcaslicer.plugin]
# name = "Vibration check"
# description = "Adds a check box: measure the vibrations quickly before each print on the Ender 5 Touch."
# author = "Ender 5 Touch"
# version = "1.0.0"
# ///
"""The check box "Quick vibration check" for the Ender 5 Touch. Written for OrcaSlicer 2.5.5.

The start G-code of the printer preset contains the comment line ANCHOR. When a file is saved or sent to the
printer and the box is ticked, that line becomes MARKER. OctoPrint on the Raspberry Pi sees MARKER in the
running file and does the check there. Without the Pi, M118 only prints a text, so the file is always safe.

Two parts: VibrationCheck changes the G-code and keeps the setting, ShowPanel shows the box.
"""
import json
import os
import shutil
import time

import orca

ANCHOR = b"; VIBRATION_CHECK_HERE"
MARKER = b"M118 vibration-check quick"

PAGE = """
<style>
  body { margin: 0; padding: 10px 14px; font-size: 13px; }
  label { display: flex; align-items: center; gap: 10px; font-size: 17px; font-weight: 600; cursor: pointer; }
  input { width: 26px; height: 26px; margin: 0; flex: none; cursor: pointer; accent-color: var(--orca-accent); }
  p { margin: 5px 0 0; color: var(--orca-muted); }
  #problem { color: #d33; }
</style>
<label><input type="checkbox" id="box" disabled>Quick vibration check</label>
<p>Adds 2 to 3 minutes. Needs the sensor and one full calibration from the printer's screen.</p>
<p id="problem"></p>
<script>
(function () {
  var box = document.getElementById("box");
  // The plugin may not listen yet when the page starts, so ask until it answers.
  var asking = setInterval(ask, 400);
  function ask() { orca.postMessage({ command: "get" }); }
  orca.onMessage(function (state) {
    clearInterval(asking);
    box.disabled = false;
    box.checked = state.ticked;
    document.getElementById("problem").textContent = state.problem;
  });
  box.addEventListener("change", function () {
    orca.postMessage({ command: "set", ticked: box.checked });
  });
  ask();
})();
</script>
"""

# The loaded VibrationCheck. ShowPanel needs it, because OrcaSlicer keeps settings per part.
check = None


def add_marker(path):
    """Replace the first ANCHOR line by MARKER. Return True if the file was changed.

    Bytes, not text: names in the file can have any encoding, and the line ends must stay as they are. The new
    file is written next to the old one and takes its place only when complete, so an error cannot leave half a file.
    """
    new_path = path + ".vibration"
    try:
        with open(path, "rb") as old:
            start = 0
            for line in old:
                if line.rstrip() == ANCHOR:
                    break
                start += len(line)
            else:
                return False
            rest = old.tell()
            old.seek(0)
            with open(new_path, "wb") as new:
                copy_bytes(old, new, start)
                new.write(line.replace(ANCHOR, MARKER, 1))
                old.seek(rest)
                shutil.copyfileobj(old, new, 1 << 20)
        replace_file(new_path, path)
        return True
    except BaseException:
        if os.path.exists(new_path):
            os.remove(new_path)
        raise


def copy_bytes(old, new, count):
    while count:
        block = old.read(min(count, 1 << 20))
        if not block:
            raise EOFError("the file became shorter")
        new.write(block)
        count -= len(block)


def replace_file(new_path, path):
    # A virus scanner can hold a new file open for a moment
    for wait in (0.1, 0.3, 1, None):
        try:
            return os.replace(new_path, path)
        except PermissionError:
            if wait is None:
                raise
            time.sleep(wait)


class VibrationCheck(orca.slicing.SlicingPipelineCapabilityBase):
    # The process presets name this in "Slicing Pipeline Plugin". Keep both the same.
    def get_name(self):
        return "Vibration check"

    def get_default_config(self):
        return {"quick_check": True}

    def on_load(self):
        global check
        check = self

    def on_unload(self):
        global check
        check = None

    def ticked(self):
        config = json.loads(self.get_config())
        return not isinstance(config, dict) or config.get("quick_check") is not False

    def set_ticked(self, ticked):
        return self.save_config(json.dumps({"quick_check": bool(ticked)}))

    def execute(self, ctx):
        # Runs at every step of slicing, and once more for each file that is saved or sent.
        # No orca.host.ui here: OrcaSlicer could freeze.
        if ctx.step != orca.slicing.Step.psGCodePostProcess:
            return orca.ExecutionResult.success()
        try:
            if not self.ticked():
                message = "the box is not ticked, nothing changed"
            elif add_marker(ctx.gcode_path):
                message = "quick check added"
            else:
                message = "this G-code has no place for the check, nothing changed"
        except Exception as error:
            # A print without the check is better than no print
            message = "nothing changed, because of an error: %r" % error
        return orca.ExecutionResult.success(message)


class ShowPanel(orca.script.ScriptPluginCapabilityBase):
    panel = None

    def get_name(self):
        return "Show the vibration check box"

    def on_load(self):
        # OrcaSlicer waits with the panel until its window is there. Without the panel the plugin still works.
        try:
            self.open()
        except Exception as error:
            print("Vibration check: no panel: %r" % error)

    def on_unload(self):
        self.panel = None

    def execute(self):
        self.open()
        return orca.ExecutionResult.success("The box is below the 3D view.")

    def open(self):
        if self.panel is not None and self.panel.is_open():
            self.panel.show()
            return
        self.panel = orca.host.ui.create_dock_panel(
            html=PAGE, title="Vibration check - Ender 5 Touch", width=420, height=100,
            on_message=self.on_message, on_close=self.on_close, dock="bottom")

    def on_message(self, message):
        if self.panel is None or check is None:
            return
        problem = ""
        if message.get("command") == "set" and not check.set_ticked(message.get("ticked")):
            problem = "This could not be saved. Please try again."
        # Always show what is really stored
        self.panel.post({"ticked": check.ticked(), "problem": problem})

    def on_close(self):
        self.panel = None


@orca.plugin
class VibrationCheckPackage(orca.base):
    def register_capabilities(self):
        orca.register_capability(VibrationCheck)
        orca.register_capability(ShowPanel)
