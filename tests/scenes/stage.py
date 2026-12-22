"""What the scenes share: measures with their limits, a sea, a ship, the surface as drawn."""
import base64
import json
import math
import struct
from dataclasses import dataclass

from tessera import Tessera

# A hull 20 metres long and 5.5 wide, bow towards +z.
SHIP = [[s * 2.75 * wide * (.55 if y < 0 else 1), y, z] for y in (-1.3, 1.3) for z, wide in ((-10, .75), (0, 1), (6, .8), (10, .05)) for s in (-1, 1)]
KEEL = {"keel": 60, "streamline": .8, "ballast": 1.2}


@dataclass
class Measure:
    what: str
    value: float
    least: float = -math.inf
    most: float = math.inf
    gap: str = ""  # entry of the iteration plan while the limit is not met yet

    def holds(self):
        return self.least <= self.value <= self.most


def judge(measures):
    """Faults: limits broken that are no known gap, and gaps that are closed."""
    out = []
    for m in measures:
        told = "%s: %.3g, wanted %g..%g" % (m.what, m.value, m.least, m.most)
        if m.holds() and m.gap:
            out.append(told + ", holds now: strike out " + m.gap)
        elif not m.holds() and not m.gap:
            out.append(told)
    return out


def record(w, name):
    return w.call("record", name=name)["value"]


def open_sea(n, depth, kind="sea", **kw):
    w = Tessera(size=n, seed=1, **kw)
    w.call("channel", name="terrain.height", fill=-depth)
    w.call("planet.configure", ocean_current=[0, 0], tide=0)
    w.call("hydro.fill", x=5, z=5, level=0)
    w.call("hydro.edge", side="all", kind=kind, **({"level": 0} if kind == "sea" else {}))
    return w


def turned(rotation, v):
    """A vector of the body in the axes of the world."""
    x, y, z, q = rotation
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + q * t[0] + y * t[2] - z * t[1], v[1] + q * t[1] + z * t[0] - x * t[2], v[2] + q * t[2] + x * t[1] - y * t[0]]


def lean(body):
    """Degrees between the mast and the vertical."""
    return math.degrees(math.acos(max(-1, min(1, turned(body["rotation"], [0, 1, 0])[1]))))


def drawn_water(w):
    """Vertices of the water as an importer gets them, in the order of the grid."""
    files = w.call("export", formats=["glb"])["files"]
    data = base64.b64decode(next(f for f in files if f["path"].endswith(".glb"))["base64"])
    size = struct.unpack("<I", data[12:16])[0]
    doc, binary = json.loads(data[20:20 + size]), data[28 + size:]
    mesh = next(m for m in doc["meshes"] if m["name"] == "water")
    a = doc["accessors"][mesh["primitives"][0]["attributes"]["POSITION"]]
    view = doc["bufferViews"][a["bufferView"]]
    at = view.get("byteOffset", 0) + a.get("byteOffset", 0)
    flat = struct.unpack_from("<%df" % (a["count"] * 3), binary, at)
    return list(zip(flat[::3], flat[1::3], flat[2::3]))
