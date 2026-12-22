"""One surface of the water: as it is drawn, as it is asked for and as it floats things."""
import base64
import json
import math
import random
import struct

from stage import KEEL, SHIP, Measure, lean, open_sea, record, turned


def drawn(w):
    """Triangles of the water as an importer gets them."""
    files = w.call("export", formats=["glb"])["files"]
    data = base64.b64decode(next(f for f in files if f["path"].endswith(".glb"))["base64"])
    size = struct.unpack("<I", data[12:16])[0]
    doc, binary = json.loads(data[20:20 + size]), data[28 + size:]
    part = next(m for m in doc["meshes"] if m["name"] == "water")["primitives"][0]

    def read(index, form, wide):
        a = doc["accessors"][index]
        view = doc["bufferViews"][a["bufferView"]]
        return struct.unpack_from("<%d%s" % (a["count"] * wide, {5126: "f", 5125: "I", 5123: "H"}[a["componentType"]]), binary, view.get("byteOffset", 0) + a.get("byteOffset", 0))
    p, i = read(part["attributes"]["POSITION"], "f", 3), read(part["indices"], "I", 1)
    points = list(zip(p[::3], p[1::3], p[2::3]))
    return [tuple(points[k] for k in i[t:t + 3]) for t in range(0, len(i), 3)]


class Heights:
    """The topmost of some triangles over a point."""

    def __init__(self, triangles):
        self.cells = {}
        for t in triangles:
            xs, zs = [p[0] for p in t], [p[2] for p in t]
            for x in range(math.floor(min(xs)), math.floor(max(xs)) + 1):
                for z in range(math.floor(min(zs)), math.floor(max(zs)) + 1):
                    self.cells.setdefault((x, z), []).append(t)

    def at(self, x, z):
        best = None
        for a, b, c in self.cells.get((math.floor(x), math.floor(z)), ()):
            det = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])
            if abs(det) < 1e-12:
                continue
            u = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / det
            v = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / det
            if u >= -1e-6 and v >= -1e-6 and u + v <= 1 + 1e-6:
                y = a[1] + (b[1] - a[1]) * u + (c[1] - a[1]) * v
                best = y if best is None else max(best, y)
        return best


def sides(points):
    """Planes of a convex body as (normal, reach)."""
    out = []
    n = len(points)
    for i in range(n):
        for j in range(i + 1, n):
            for k in range(j + 1, n):
                u, v = ([points[q][c] - points[i][c] for c in range(3)] for q in (j, k))
                w = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
                size = math.hypot(*w)
                if size < 1e-9:
                    continue
                for s in (1 / size, -1 / size):
                    normal = [c * s for c in w]
                    reach = sum(a * b for a, b in zip(normal, points[i]))
                    if all(sum(a * b for a, b in zip(normal, p)) <= reach + 1e-6 for p in points):
                        out.append((normal, reach))
    return out


def depth_in(body, planes, p):
    """Metres that a point lies within a body, below 0 outside."""
    r = [a - b for a, b in zip(p, body["position"])]
    x, y, z, q = body["rotation"]
    local = turned([-x, -y, -z, q], r)
    return min(reach - sum(a * b for a, b in zip(normal, local)) for normal, reach in planes)


def same():
    """Greatest difference over 10000 points of a stormy sea between what is drawn, what a sample tells
    and where rays from above end, and the greatest lean of a boat on wind waves alone."""
    chance = random.Random(5)
    with open_sea(97, 6) as w:
        w.call("weather.set", wind_speed=16, wind_dir=1)
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=14, dt=.05)
        points = [[chance.uniform(6, 90), chance.uniform(6, 90)] for _ in range(10000)]
        seen, told = Heights(drawn(w)), w.call("world.sample", points=points)["points"]
        hits = w.call("world.raycast", rays=[[x, 40, z, 0, -1, 0] for x, z in points], of=["water"])["hits"]
        off = max(max(abs(seen.at(x, z) - t[1]), abs(h[4] - t[1])) for (x, z), t, h in zip(points, told, hits))
    with open_sea(65, 6) as w:
        w.call("weather.set", wind_speed=14, wind_dir=1)
        w.call("physics.add", size=[2, .8, 4], position=[32, .1, 32])
        most = 0
        for t in range(200):
            w.tick(.05)
            if t > 60:
                most = max(most, lean(record(w, "physics.bodies")[0]))
    return off, most


def aboard(swell, material):
    """A ship of some matter at sea: how far the drawn water reaches into it, how far the water beside it is from what a
    sample tells (a gap counts as 9), the deepest trough along its sides in still water, m, and whether
    water comes aboard, as recorded and as drawn."""
    chance = random.Random(7)
    within, off, trough, wet, over = 0, 0, 0, False, 0
    with open_sea(97, 9) as w:
        w.call("weather.set", wind_speed=0)
        if swell:
            w.call("hydro.swell", height=swell, period=7, direction=math.pi / 2)
        w.call("physics.add", shape="convex", points=SHIP, material=material, position=[48, 0, 48], **KEEL)
        w.call("simulate", seconds=9 if swell else 18, dt=.05)
        for _ in range(4):
            w.call("simulate", seconds=.7, dt=.05)
            sea, b = drawn(w), record(w, "physics.bodies")[0]
            planes = sides(b["points"])
            x0, y0, z0 = b["position"]
            near = [t for t in sea if any(abs(p[0] - x0) < 5 and abs(p[2] - z0) < 12 for p in t)]
            for _ in range(12500):
                t = near[chance.randrange(len(near))]
                u, v = chance.random(), chance.random()
                if u + v > 1:
                    u, v = 1 - u, 1 - v
                within = max(within, depth_in(b, planes, [t[0][c] + (t[1][c] - t[0][c]) * u + (t[2][c] - t[0][c]) * v for c in range(3)]))
            spots = [[x0 + chance.uniform(-4, 4), z0 + chance.uniform(-11, 11)] for _ in range(3000)]
            seen = Heights(near)
            up = turned(b["rotation"], [0, 1, 0])
            deck = max(p[1] for p in b["points"])
            for (x, z), t in zip(spots, w.call("world.sample", points=spots)["points"]):
                inside = depth_in(b, planes, [x, t[1], z])
                if inside > -.01:
                    continue
                y = seen.at(x, z)
                off = max(off, 9 if y is None else abs(y - t[1]))
                if inside > -1:
                    trough = max(trough, -t[1])
                high = sum(a * c for a, c in zip((x - x0, t[1] - y0, z - z0), up)) - deck
                if high > 0 and depth_in(b, planes, [x - up[0] * (high + .05), t[1] - up[1] * (high + .05), z - up[2] * (high + .05)]) > 0:
                    over += 1
            wet |= "hydro.washes" in w.call("record")["records"]
    return within, off, trough, wet, over


def shot():
    """Metres between where a ray meets a breaking wave and the drawn wave it meets, at most."""
    chance, most, met = random.Random(3), 0, 0
    with open_sea(97, 6) as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=16, dt=.05)
        for _ in range(4):
            w.call("simulate", seconds=1.3, dt=.05)
            sea = drawn(w)
            for _ in range(12):
                x, y = chance.uniform(20, 76), chance.uniform(.8, 2.4)
                h = w.call("world.raycast", origin=[x, y, 90], direction=[0, -.01, -1], of=["water"])
                best = 1e9
                for a, b, c in sea:
                    if min(a[0], b[0], c[0]) > x or max(a[0], b[0], c[0]) < x:
                        continue
                    det = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])
                    nx = (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1])
                    ny, nz = -det, (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
                    along = -.01 * ny - nz
                    if abs(along) < 1e-12:
                        continue
                    t = ((a[0] - x) * nx + (a[1] - y) * ny + (a[2] - 90) * nz) / along
                    p = (x, y - .01 * t, 90 - t)
                    n = (nx, ny, nz)
                    if t > 0 and all((q[1] - o[1]) * (p[2] - o[2]) * n[0] - (q[2] - o[2]) * (p[1] - o[1]) * n[0]
                                     + (q[2] - o[2]) * (p[0] - o[0]) * n[1] - (q[0] - o[0]) * (p[2] - o[2]) * n[1]
                                     + (q[0] - o[0]) * (p[1] - o[1]) * n[2] - (q[1] - o[1]) * (p[0] - o[0]) * n[2] >= -1e-7 for o, q in ((a, b), (b, c), (c, a))):
                        best = min(best, t)
                if h["hit"] or best < 1e8:
                    met += 1
                    # The direction is made a unit vector; the drawn way runs one metre along z.
                    most = max(most, abs((90 - h["point"][2]) - best) if h["hit"] and best < 1e8 else 9)
    return most, met


def bob():
    """The most that one crest rises or falls within a twentieth of a second, m."""
    n, last, most = 97, [], 0
    with open_sea(n, 6) as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=16, dt=.05)
        for _ in range(200):
            w.tick(.05)
            d, _ = w.channel("hydro.depth")
            try:
                s, _ = w.channel("hydro.surface")
            except Exception:  # nothing breaks
                s = [0] * (n * n * 4)
            y = [d[z * n + 48] + s[(z * n + 48) * 4 + 1] - 6 for z in range(n)]
            tops = [(z + s[(z * n + 48) * 4 + 2], y[z]) for z in range(12, 85) if y[z] > 1 and y[z] == max(y[z - 6:z + 7])]
            for z, high in tops:
                was = [p for p in last if -.6 < z - p[0] < 1.6]
                if was:
                    most = max(most, abs(high - min(was, key=lambda p: abs(z - p[0] - .4))[1]))
            last = tops
    return most


def measure():
    off, rolling = same()
    within, gap, trough, wet, over = aboard(0, "wood")
    stormy = aboard(3, "ice")
    shot_off, met = shot()
    return [
        Measure("drawn sea, sample and ray over 10000 points, m apart", off, most=.001),
        Measure("lean of a boat on wind waves, degrees", rolling, least=2),
        Measure("still water: drawn within a ship, m", within, most=.002),
        Measure("still water: drawn beside a ship against a sample, m", gap, most=.002),
        Measure("still water: trough along the sides of a ship, m", trough, most=.05),
        Measure("still water aboard", wet + over, most=0),
        Measure("storm: drawn within a deep-laden ship, m", stormy[0], most=.002),
        Measure("storm: drawn beside a deep-laden ship against a sample, m", stormy[1], most=.002),
        Measure("storm: water aboard a deep-laden ship, on record", stormy[3], least=1),
        Measure("storm: water aboard a deep-laden ship, places drawn", stormy[4], least=20),
        Measure("shots at breaking waves, m from the drawn wave", shot_off, most=.1),
        Measure("shots that meet a wave", met, least=30),
        Measure("a crest from one step to the next, m", bob(), most=.3),
    ]
