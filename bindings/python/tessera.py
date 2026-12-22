"""Tessera for Python: a thin ctypes layer over the C ABI.

Works in plain Python, Blender, Houdini, Maya, 3ds Max and Cinema 4D
scripting, notebooks and agent tool servers. No dependencies.

    from tessera import Tessera
    with Tessera(size=257, seed=7) as w:
        w.call("terrain.generate", amplitude=14, island=True)
        w.call("hydro.rain", depth=0.2)
        w.call("hydro.simulate", seconds=30)
        w.export("out/world.zip", profile="godot")

Open a single branch engine with Tessera(engine="hydro") and call its ops
without a prefix: w.call("pour", x=10, z=10).
"""

import ctypes
import json
import os
import sys

__all__ = ["Tessera", "TesseraError", "library_path"]


class TesseraError(RuntimeError):
    pass


def library_path(name="tessera"):
    """Find the shared library: TESSERA_LIBRARY, then build/, then the system."""
    env = os.environ.get("TESSERA_LIBRARY")
    if env:
        return env
    ext = {"darwin": ".dylib", "win32": ".dll"}.get(sys.platform, ".so")
    prefix = "" if sys.platform == "win32" else "lib"
    here = os.path.dirname(os.path.abspath(__file__))
    for folder in (os.path.join(here, "..", "..", "build"), here):
        candidate = os.path.join(folder, prefix + name + ext)
        if os.path.exists(candidate):
            return os.path.abspath(candidate)
    return prefix + name + ext


def _load(path):
    lib = ctypes.CDLL(path)
    lib.ts_version.restype = ctypes.c_char_p
    lib.ts_open.restype = ctypes.c_void_p
    lib.ts_open.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_void_p)]
    lib.ts_close.argtypes = [ctypes.c_void_p]
    lib.ts_call.restype = ctypes.c_void_p
    lib.ts_call.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
    lib.ts_tick.restype = ctypes.c_int
    lib.ts_tick.argtypes = [ctypes.c_void_p, ctypes.c_double]
    lib.ts_channel.restype = ctypes.POINTER(ctypes.c_float)
    lib.ts_channel.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int)]
    lib.ts_view.restype = ctypes.c_int
    lib.ts_view.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p]
    lib.ts_free.argtypes = [ctypes.c_void_p]
    return lib


class _Rows(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("count", ctypes.c_int), ("comps", ctypes.c_int), ("version", ctypes.c_uint)]


class Tessera:
    """One host: the world engine, or one branch engine on its own."""

    def __init__(self, engine="world", library=None, **options):
        # The full library hosts every engine; pass library=library_path("tessera_hydro")
        # (or another branch) to load a single-engine build.
        self._lib = _load(library or library_path())
        error = ctypes.c_void_p()
        self._host = self._lib.ts_open(engine.encode(), json.dumps(options).encode(), ctypes.byref(error))
        if not self._host:
            message = ctypes.cast(error, ctypes.c_char_p).value.decode() if error.value else "open failed"
            if error.value:
                self._lib.ts_free(error)
            raise TesseraError(message)
        self.engine = engine

    def call(self, op, args=None, **kwargs):
        """Run an operation; returns its result or raises TesseraError."""
        payload = dict(args or {}, **kwargs)
        raw = self._lib.ts_call(self._host, op.encode(), json.dumps(payload).encode())
        try:
            reply = json.loads(ctypes.cast(raw, ctypes.c_char_p).value.decode())
        finally:
            self._lib.ts_free(raw)
        if not reply.get("ok"):
            raise TesseraError(reply.get("error", "failed"))
        self.notes = reply.get("notes", [])
        return reply["result"]

    def tick(self, dt):
        """Realtime step; True while something is still moving."""
        return bool(self._lib.ts_tick(self._host, dt))

    def channel(self, name):
        """Zero-copy view of a grid channel as a ctypes float array, plus (size, comps)."""
        n, comps = ctypes.c_int(), ctypes.c_int()
        ptr = self._lib.ts_channel(self._host, name.encode(), ctypes.byref(n), ctypes.byref(comps))
        if not ptr:
            raise TesseraError("no channel " + name)
        count = n.value * n.value * comps.value
        return (ctypes.c_float * count).from_address(ctypes.addressof(ptr.contents)), (n.value, comps.value)

    def view(self, name, part=None):
        """Zero-copy rows of a list that call("present") laid out, e.g. ("water", "positions"),
        or of a table such as "physics.poses": (ctypes array, (count, comps, version)), None without one."""
        rows = _Rows()
        if not self._lib.ts_view(self._host, name.encode(), part.encode() if part else None, ctypes.byref(rows)):
            return None
        kind = ctypes.c_uint32 if part in ("indices", "ids") else ctypes.c_float
        count = rows.count * rows.comps
        return (kind * count).from_address(rows.data) if count else (kind * 0)(), (rows.count, rows.comps, rows.version)

    def describe(self):
        return self.call("describe")

    def export(self, out=None, **options):
        if out:
            options["out"] = out
        return self.call("export", options)

    def run(self, steps):
        """Execute a recipe (world engine only)."""
        return self.call("run", steps=steps)

    def close(self):
        if self._host:
            self._lib.ts_close(self._host)
            self._host = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass

    @property
    def version(self):
        return self._lib.ts_version().decode()
