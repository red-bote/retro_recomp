"""Load a machine definition (machine.py) from MACHINE_DIR (default: cwd).

machine.py provides:
  ROMDIR, CPUS, SETS, chips(set, cpu=None), ref_path(root, set, romfile)
  GFX, PROMS, GFX_CHIPS, palette_rgb(tables)   (optional; tooling/gfx/SPEC.md)
  EQUATE_FILES  list of .inc paths (relative to machine dir) parsed for symbols
  IO_RANGES     list of (start, end_exclusive) where equates replace numbers
  MODULE_INCLUDE  include line text emitted in generated modules
The loaded module gets ROOT = absolute machine directory.
"""
import importlib.util, os


def load():
    root = os.path.abspath(os.environ.get("MACHINE_DIR", os.getcwd()))
    path = os.path.join(root, "machine.py")
    if not os.path.exists(path):
        raise SystemExit("machine.py not found in %s (set MACHINE_DIR)" % root)
    spec = importlib.util.spec_from_file_location("machine", path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.ROOT = root
    return m
