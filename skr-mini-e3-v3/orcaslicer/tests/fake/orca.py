"""A small stand-in for the module "orca" inside OrcaSlicer 2.5.5, only what vibration_check.py uses.

Made from src/slic3r/plugin of tag v2.5.5: names, argument names and rules (settings are JSON text and belong to
one part, results have a status, files outside of the G-code folder are forbidden while a part runs).
"""
import enum
import json
import os
import sys
import types

registered = []      # classes given to register_capability()
package = None       # class with @orca.plugin
stored = {}          # settings by name of the part, like orca_plugins/config.json
panels = []          # every panel that was opened
can_save = True
allowed_folder = None


class PluginResult(enum.Enum):
    Success = 0
    Skipped = 1
    RecoverableError = 2
    FatalError = 3


class ExecutionResult:
    def __init__(self, status, message=""):
        self.status, self.message = status, message

    @staticmethod
    def success(message="", data=""):
        return ExecutionResult(PluginResult.Success, message)


class PythonPluginBase:
    def get_config(self):
        return json.dumps(stored.get(self.get_name(), {}))

    def save_config(self, config):
        value = json.loads(config)
        if can_save:
            stored[self.get_name()] = value
        return can_save

    def on_load(self):
        pass

    def on_unload(self):
        pass


class base:
    pass


def plugin(cls):
    global package
    if not issubclass(cls, base):
        raise TypeError("@orca.plugin needs a class from orca.base")
    package = cls
    return cls


def register_capability(cls):
    if not issubclass(cls, PythonPluginBase):
        raise ValueError("Registered class must inherit from a PluginCapability base")
    registered.append(cls)


class Panel:
    def __init__(self, options):
        self.options, self.opened, self.shown, self.posts = options, True, 0, []

    def is_open(self):
        return self.opened

    def show(self):
        self.shown += 1

    def post(self, data):
        self.posts.append(json.loads(json.dumps(data)))

    def user_closes(self):
        self.opened = False
        self.options["on_close"]()

    def page_sends(self, data):
        self.options["on_message"](data)
        return self.posts[-1]


def create_dock_panel(html, title="OrcaSlicer", width=320, height=480, on_message=None, on_close=None, dock="right"):
    if dock not in ("left", "right", "bottom", "float"):
        raise ValueError(dock)
    panels.append(Panel(dict(html=html, title=title, on_message=on_message, on_close=on_close)))
    return panels[-1]


STEPS = ("posSlice posPerimeters posEstimateCurledExtrusions posPrepareInfill posInfill posIroning posContouring "
         "posSupportMaterial posDetectOverhangsForLift posSimplifyPath psWipeTower psSkirtBrim psGCodePostProcess")
Step = enum.Enum("Step", STEPS, start=0)

slicing = types.SimpleNamespace(Step=Step, SlicingPipelineCapabilityBase=type("S", (PythonPluginBase,), {}))
script = types.SimpleNamespace(ScriptPluginCapabilityBase=type("C", (PythonPluginBase,), {}))
host = types.SimpleNamespace(ui=types.SimpleNamespace(create_dock_panel=create_dock_panel))


def context(step, path=""):
    """What execute() gets. At psGCodePostProcess print and object are None and gcode_path is set."""
    return types.SimpleNamespace(step=step, gcode_path=path, host="OctoPrint", output_name="cube.gcode",
                                 print=None, object=None)


def run(part, ctx):
    """Call execute() as OrcaSlicer does, with its file rule: only the folder of the G-code may be used."""
    global allowed_folder
    allowed_folder = os.path.dirname(ctx.gcode_path) or "nowhere"
    try:
        return part.execute(ctx)
    finally:
        allowed_folder = None


def file_rule(event, args):
    if allowed_folder is None or event not in ("open", "os.rename", "os.remove"):
        return
    for path in args[:2] if event == "os.rename" else args[:1]:
        path = os.path.abspath(path)
        if os.path.dirname(path) != os.path.abspath(allowed_folder) and not path.startswith(sys.base_prefix):
            raise PermissionError("not allowed for a plugin: " + path)


sys.addaudithook(file_rule)
