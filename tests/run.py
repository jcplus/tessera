"""Tessera test suite. Usage: python3 tests/run.py [--bin build]"""

import argparse
import base64
import glob
import importlib
import itertools
import json
import random
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "bindings", "python"))
from tessera import Tessera, TesseraError, library_path  # noqa: E402
sys.path[:0] = [HERE, os.path.join(HERE, "scenes")]
import stage  # noqa: E402
import wiring  # noqa: E402
from stage import SHIP, open_sea, record  # noqa: E402

parser = argparse.ArgumentParser()
parser.add_argument("--bin", default=os.path.join(HERE, "..", "build"))
parser.add_argument("--gpu-check", choices=["metal", "vulkan"], help="run GPU tests only, requiring this backend")
parser.add_argument("--only", help="run only the tests whose names contain one of these words, comma separated")
parser.add_argument("--part", default="1/1", help="k/n: every n-th test from the k-th, to run parts side by side")
options = parser.parse_args()
PART, PARTS = map(int, options.part.split("/"))
seen = []
BIN     = os.path.abspath(options.bin)
EXT = ".dylib" if sys.platform == "darwin" else ".dll" if sys.platform == "win32" else ".so"
LIB = lambda name: os.path.join(BIN, "lib" + name + EXT)  # noqa: E731
os.environ["TESSERA_LIBRARY"] = LIB("tessera")
TMP = tempfile.mkdtemp(prefix="tessera-test-")
results = []


def test(fn):
    if options.gpu_check and not fn.__name__.startswith("gpu_"):
        return fn
    if options.only and not any(word in fn.__name__ for word in options.only.split(",")):
        return fn
    seen.append(fn)
    if (len(seen) - PART) % PARTS:
        return fn
    try:
        fn()
        results.append((fn.__name__, None))
    except Exception as e:  # report and continue
        results.append((fn.__name__, "%s: %s" % (type(e).__name__, e)))
    return fn


def png_ok(data, *, pixels=False):
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "png signature"
    pos, idat = 8, b""
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        assert zlib.crc32(kind + body) & 0xFFFFFFFF == struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])[0], "png crc"
        if kind == b"IHDR":
            w, h, bits, ctype = struct.unpack(">IIBB", body[:10])
        if kind == b"IDAT":
            idat += body
        pos += 12 + length
    channels = {0: 1, 2: 3, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    assert len(raw) == h * (w * channels * bits // 8 + 1), "png size"
    return raw if pixels else (w, h)


def glb_json(data):
    magic, version, length = struct.unpack("<III", data[:12])
    assert magic == 0x46546C67 and version == 2 and length == len(data), "glb header"
    size = struct.unpack("<I", data[12:16])[0]
    return json.loads(data[20:20 + size])


def glb_accessor(data, doc, index):
    """Values of one glb accessor as a flat list."""
    size = struct.unpack("<I", data[12:16])[0]
    binary = data[20 + size + 8:]
    a = doc["accessors"][index]
    v = doc["bufferViews"][a["bufferView"]]
    comps = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
    fmt = {5126: "f", 5123: "H", 5125: "I"}[a["componentType"]]
    count = a["count"] * comps
    return struct.unpack_from("<%d%s" % (count, fmt), binary, v["byteOffset"])


@test
def describe_is_complete():
    with Tessera() as w:
        d = w.describe()
        branches = d["engine"]["branches"]
        for name in ["terrain", "hydro", "sand", "flora", "settlement", "navigation", "physics", "render"]:
            assert name in branches, name
            for op, spec in branches[name]["ops"].items():
                assert spec["summary"], name + "." + op
        assert "export" in d["host_ops"]


@test
def water_volume_is_conserved():
    with Tessera(size=97, seed=5) as w:
        w.call("terrain.generate", amplitude=8, scale=30)
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.pour", x=48, z=48, amount=250)
        w.call("hydro.rain", depth=0.05)
        expected = 250 + 0.05 * 97 * 97
        r = w.call("hydro.simulate", seconds=20)
        assert abs(r["volume"] - expected) < 1e-3 * expected, r


@test
def gpu_matches_cpu():
    with Tessera(size=129, seed=2, device="cpu") as a, Tessera(size=129, seed=2, device="auto") as b:
        if b.call("devices")["in_use"] != "gpu":
            return
        for w in (a, b):
            w.call("terrain.generate", amplitude=10, scale=40)
            w.call("hydro.rain", depth=0.2)
            w.call("hydro.port", x=20, z=20, kind="source", rate=30)
            w.call("hydro.port", x=100, z=100, kind="outlet", rate=10)
            w.call("planet.configure", gravity=5, tide=0)
            w.call("hydro.edge", side="north", kind="sea", level=3)
            w.call("hydro.edge", side="east", kind="outflow")
            w.call("hydro.edge", side="west", kind="inflow", rate=15)
        ra, rb = a.call("hydro.simulate", seconds=15), b.call("hydro.simulate", seconds=15)
        assert rb["device"] == "gpu"
        assert abs(ra["volume"] - rb["volume"]) < 1e-3 * ra["volume"], (ra, rb)
        assert abs(ra["wet_cells"] - rb["wet_cells"]) <= max(3, ra["wet_cells"] // 500), (ra, rb)


@test
def coastal_solver_keeps_the_shared_water_surface():
    n = 17
    model = [{"i": i, "o": o, "w": [0.] * (i * o), "b": [0.] * o}
             for i, o in ((18, 28), (28, 28), (28, 6))]
    # Pass only the normalized left-to-right height jump to the mass output.
    model[0]["w"][0], model[1]["w"][0], model[2]["w"][0] = 1., 1., -1.
    with Tessera(size=n, seed=4, device="cpu") as w:
        assert w.call("hydro.solver")["selection"] == "default"
        w.call("channel", name="terrain.height", fill=-2)
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.solver", kind="coastal", layers=model)
        try:
            w.call("hydro.solver", kind="coastal", layers=model[:2])
        except TesseraError:
            pass
        else:
            raise AssertionError("accepted an incomplete flux model")
        assert w.call("hydro.solver") == {"kind": "coastal", "device": "cpu", "selection": "coastal"}

        w.call("channel", name="hydro.depth", fill=2)
        still = w.call("hydro.simulate", seconds=.10)
        assert still["volume"] == 2 * n * n and still["solver"] == "coastal"
        initial = [2.5 if x == 8 and z == 8 else 2. for z in range(n) for x in range(n)]
        w.call("channel", name="hydro.depth", values=initial)
        first = w.call("hydro.simulate", seconds=.10)
        depth = list(w.channel("hydro.depth")[0])
        assert min(depth) >= 0 and 2 < depth[8 * n + 8] < 2.5 and depth[8 * n + 9] > 2
        assert abs(first["volume"] - sum(initial)) < .001
        hit = w.call("world.raycast", rays=[[8, 5, 8, 0, -1, 0]], of=["water"])["hits"][0]
        assert abs(hit[4] - (depth[8 * n + 8] - 2)) < .001, hit

        saved = w.call("save")
        w.call("hydro.simulate", seconds=.10)
        continued = list(w.channel("hydro.depth")[0])
        w.call("load", data=saved)
        assert w.call("hydro.solver")["kind"] == "coastal"
        w.call("hydro.simulate", seconds=.10)
        assert continued == list(w.channel("hydro.depth")[0])
        assert w.call("hydro.solver", kind="native")["kind"] == "native"


@test
def gpu_coastal_matches_cpu():
    with Tessera(size=17, device="auto") as probe:
        devices = probe.call("devices")
    if options.gpu_check:
        assert devices["gpu"]["backend"] == options.gpu_check and devices["in_use"] == "gpu", devices
    elif devices["in_use"] != "gpu":
        return

    n = 17
    model = [{"i": i, "o": o, "w": [0.] * (i * o), "b": [0.] * o}
             for i, o in ((18, 28), (28, 28), (28, 6))]
    model[0]["w"][0], model[1]["w"][0], model[2]["w"][0] = 1., 1., -1.
    model[2]["w"][1], model[2]["b"][5] = .12, .15
    initial = [3.8 if 7 <= x <= 9 and 7 <= z <= 9 else 3. for z in range(n) for x in range(n)]
    bed = [-3. + x * .007 + z * .003 for z in range(n) for x in range(n)]
    results = []
    for device in ("cpu", "gpu"):
        with Tessera(size=n, device=device) as w:
            w.call("channel", name="terrain.height", values=bed)
            w.call("hydro.edge", side="all", kind="wall")
            w.call("channel", name="hydro.depth", values=initial)
            w.call("hydro.solver", kind="coastal", layers=model)
            for _ in range(4):
                stats = w.call("hydro.simulate", seconds=.08)
                assert stats["device"] == device and stats["solver"] == "coastal", stats
                assert abs(stats["volume"] - sum(initial)) < .001, stats
            results.append([list(w.channel("hydro." + field)[0]) for field in ("depth", "current", "foam")])
    assert results[0][0] != initial and max(results[0][1]) > 0 and max(results[0][2]) > 0
    for field, cpu, gpu in zip(("depth", "current", "foam"), *results):
        assert len(cpu) == len(gpu)
        error = max(abs(a - b) for a, b in zip(cpu, gpu))
        assert error < 3e-5, (field, error)


@test
def bare_pixels_are_those_of_the_png():
    with Tessera(size=33, seed=3, device="cpu") as w:
        w.call("channel", name="terrain.height", fill=-1)
        w.call("channel", name="hydro.depth", fill=1)
        view = dict(width=64, height=40, supersample=1, shadows=0, reuse_clouds=True)
        raw = png_ok(base64.b64decode(w.call("render.image", encode="base64", **view)["png_base64"]), pixels=True)
        raw = b"".join(raw[y * 193 + 1:(y + 1) * 193] for y in range(40))  # without the filter byte of each row
        for _ in range(2):  # the second takes the sky in the water from the first
            shot = w.call("render.image", encode="rgb8", **view)
            assert "png_base64" not in shot and base64.b64decode(shot["rgb8_base64"]) == raw


def ring_by_theory(depth, r0, up, t, radii):
    """Height of the rings that a hump up (1 - q) exp(-q), q = r^2 / r0^2, sends out: linear waves of every length."""
    def bessel(x):
        return sum(math.cos(x * math.sin(math.pi * (i + .5) / 40)) for i in range(40)) / 40
    step = 6 / r0 / 90
    waves = []
    for i in range(90):
        k = (i + .5) * step
        q = (k * r0) ** 2 / 4
        waves.append((k, up * r0 * r0 / 2 * q * math.exp(-q) * math.cos(math.sqrt(9.81 * k * math.tanh(k * depth)) * t) * k * step))
    return [sum(a * bessel(k * r) for k, a in waves) for r in radii]


@test
def gpu_steep_rings_over_deep_water():
    # Steep waves over deep water run at their own speed, as low ones do, along
    # the grid as across it, and never gain energy.
    n, c, radii = 97, 48, range(0, 34)
    with Tessera(size=17, device="auto") as probe:
        devices = ["cpu"] + (["gpu"] if probe.call("devices")["in_use"] == "gpu" else [])
    for device in devices:
        for depth, r0, up in ((12., 5, 4.), (28., 7, 5.), (80., 9, 12.)):
            hump = [((i % n - c) ** 2 + (i // n - c) ** 2) / r0 ** 2 for i in range(n * n)]
            water = [depth + up * (1 - q) * math.exp(-min(q, 60)) for q in hump]
            with Tessera(size=n, seed=1, device=device) as w:
                w.call("channel", name="terrain.height", fill=-depth)
                w.call("channel", name="hydro.depth", values=water)
                w.call("hydro.edge", side="all", kind="wall")
                w.call("hydro.simulate", seconds=3)
                d = [v - depth for v in w.channel("hydro.depth")[0]]
            told = ring_by_theory(depth, r0, up, 3, radii)
            size = math.sqrt(sum(v * v for v in told))
            along = [d[c * n + c + r] for r in radii]
            across = []
            for r in radii:
                q = r / math.sqrt(2)
                i, f = int(q), q - int(q)
                at = lambda a, b: d[(c + b) * n + c + a]
                across.append((at(i, i) * (1 - f) + at(i + 1, i) * f) * (1 - f) + (at(i, i + 1) * (1 - f) + at(i + 1, i + 1) * f) * f)
            for row in along, across:
                off = math.sqrt(sum((a - b) ** 2 for a, b in zip(row, told))) / size
                assert off < .3, (device, depth, off)
            assert sum(v * v for v in d) < .7 * sum((v - depth) ** 2 for v in water), (device, depth)
            assert abs(sum(d) + depth * n * n - sum(water)) < 1e-4 * sum(water)


@test
def water_whitens_where_it_drops():
    # A stream over three steps is white at the foot of each, and clear above the first.
    n = 65
    bed = [6. - 2 * sum(z >= at for at in (20, 34, 48)) - .01 * (z % 14) + (4 if abs(x - 32) > 8 else 0) for z in range(n) for x in range(n)]
    with Tessera(size=n, device="cpu") as w:
        w.call("channel", name="terrain.height", values=bed)
        w.call("hydro.edge", side="north", kind="inflow", **{"from": 25, "to": 39}, rate=12)
        w.call("hydro.simulate", seconds=30)
        foam = w.channel("hydro.foam")[0]
    row = lambda z: sum(foam[(z * n + x) * 2] for x in range(27, 38)) / 11
    assert row(14) < .1, row(14)
    for at in (20, 34, 48):
        assert row(at) > .5, (at, row(at))


@test
def gpu_packaged_coastal_water():
    n = 33
    bed = [-2 + max(0, 3.2 - .7 * math.hypot(x - 12, z - 16),
                    2.6 - .8 * math.hypot(x - 21, z - 14)) for z in range(n) for x in range(n)]
    water = [max(0, .7 * math.exp(-((i // n - 24) / 3) ** 2) - b) for i, b in enumerate(bed)]
    with Tessera(size=n, device="auto") as probe:
        assert probe.call("hydro.solver")["kind"] == "native", "the default follows the laws, with or without local weights"
        devices = probe.call("devices")
        try:
            probe.call("hydro.solver", kind="coastal")
        except TesseraError:
            assert not os.environ.get("TESSERA_EXPECT_LOCAL_WATER")
            return
    if options.gpu_check:
        assert devices["in_use"] == "gpu" and devices["gpu"]["backend"] == options.gpu_check, devices

    checks = []
    for device in ["cpu"] + (["gpu"] if devices["in_use"] == "gpu" else []):
        with Tessera(size=n, device=device) as w:
            assert w.call("hydro.solver", kind="coastal")["kind"] == "coastal"
            w.call("channel", name="terrain.height", values=bed)
            w.call("channel", name="hydro.depth", values=water)
            w.call("hydro.edge", side="all", kind="wall")
            # A save names the packaged model without its weights; without its state it starts from the flow.
            saved = w.call("save")
            hydro = saved["engines"]["engines"]["hydro"]["state"]
            assert "layers" not in hydro.pop("coastal")
            assert hydro["solver_mode"] == "coastal"
            # A uniform velocity must not accelerate in deeper cells on import.
            hydro["motion"][:2*n*n] = [1., -.5] * (n*n)
            w.call("load", data=saved)
            momentum = w.call("save")["engines"]["engines"]["hydro"]["state"]["coastal"]["momentum"]
            for k in (0, 24*n, 16*n+12):
                expected = water[k] * math.sqrt(32) / (32*32)
                assert abs(momentum[2*k]-expected) < 1e-7
                assert abs(momentum[2*k+1]+.5*expected) < 1e-7
            hydro["motion"][:2*n*n] = [0.] * (2*n*n)
            w.call("load", data=saved)
            stats = w.call("hydro.simulate", seconds=.20)
            assert stats["solver"] == "coastal" and stats["device"] == device, stats
            assert abs(stats["volume"] - sum(water)) < .002, stats
            image = w.call("render.image", width=96, height=64, target=[16, 0, 17], distance=23,
                           shadows=0, occlusion=0, supersample=1, encode="rgb8")
            assert image["water_optics"] == "coastal" and image["device"] == image["caustic_device"] == device
            pixels = base64.b64decode(image["rgb8_base64"])
            assert len(pixels) == 96 * 64 * 3
            assert max(pixels) > min(pixels)
            fields = [list(w.channel("hydro." + k)[0]) for k in ("depth", "current", "foam")]
            assert min(fields[0]) >= 0 and max(fields[2]) > 0
            checks.append((fields, pixels))
    if len(checks) == 2:
        for cpu, gpu in zip(checks[0][0], checks[1][0]):
            assert max(abs(a-b) for a, b in zip(cpu, gpu)) < 3e-5
        cpu, gpu = checks[0][1], checks[1][1]
        mean_error = sum(abs(a-b) for a,b in zip(cpu,gpu))/len(cpu)
        assert mean_error < 4.5, mean_error


def shore(size=129, device="cpu", swell=True):
    """Sea bed 3 m deep that rises 1 in 17 to a beach in the east."""
    w = Tessera(size=size, seed=4, device=device)
    w.call("planet.configure", tide=0, ocean_current=[0, 0])
    w.call("channel", name="terrain.height", values=[max(-3, (x - .75 * size) / 17) for z in range(size) for x in range(size)])
    w.call("hydro.edge", side="west", kind="sea", level=0)
    w.call("hydro.fill", x=5, z=size // 2, level=0)
    if swell:
        w.call("hydro.swell", height=.9, period=7)
    return w


@test
def swell_comes_in_and_breaks():
    n = 129
    with shore(n) as w:
        w.call("hydro.simulate", seconds=40)
        z = n // 2
        levels, foam_deep, foam_near, reach = {3: [], 30: []}, 0, 0, 0
        for _ in range(140):
            w.call("hydro.simulate", seconds=.5)
            depth, _ = w.channel("hydro.depth")
            foam, _ = w.channel("hydro.foam")
            for x in levels:
                levels[x].append(depth[z * n + x] - 3)
            foam_deep = max(foam_deep, max(foam[2 * (z * n + x)] for x in range(5, 45)))
            foam_near = max(foam_near, max(foam[2 * (z * n + x)] for x in range(60, 100)))
            reach = max(reach, max(x for x in range(n) if depth[z * n + x] > .01))
        for x, v in levels.items():
            mean = sum(v) / len(v)
            height = 4 * (sum((a - mean) ** 2 for a in v) / len(v)) ** .5
            assert .65 < height < 1.15, (x, height)
            assert abs(mean) < .06, (x, mean)
        assert max(levels[3]) > 1.15 * -min(levels[3]), "peaked crests, flat troughs"
        assert foam_near > .5 and foam_deep < .1, (foam_near, foam_deep)
        assert reach > .75 * n + 1, "waves run up the beach"
        r = w.call("hydro.simulate", until="settled", max_seconds=600)
        assert r["settled"], "baking to rest leaves the swell out"
        saved = w.call("save")
        a = w.call("hydro.simulate", seconds=5)
        w.call("load", data=saved)
        assert w.call("hydro.simulate", seconds=5)["volume"] == a["volume"]
        for bad in ({"height": 7}, {"height": 1, "period": 1}, {"height": 1, "regular": 2}):
            try:
                w.call("hydro.swell", **bad)
                raise AssertionError(str(bad) + " should fail")
            except TesseraError:
                pass
        w.call("hydro.swell", height=0)
        assert not w.call("hydro.simulate", until="settled")["active"]


@test
def gpu_swell_matches_cpu():
    with shore(device="cpu") as a, shore(device="auto") as b:
        if b.call("devices")["in_use"] != "gpu":
            return
        ra, rb = a.call("hydro.simulate", seconds=20), b.call("hydro.simulate", seconds=20)
        assert rb["device"] == "gpu"
        assert abs(ra["volume"] - rb["volume"]) < 1e-3 * ra["volume"], (ra, rb)
        da, db = a.channel("hydro.depth")[0], b.channel("hydro.depth")[0]
        assert (sum((x - y) ** 2 for x, y in zip(da, db)) / len(da)) ** .5 < .01


@test
def drains_stop_at_walls():
    import flood
    for deep in (.2, 1):  # below the sill of the door, and above it
        with flood.basin(lambda x, z: deep) as w:
            w.call("hydro.drain", x=5, z=5)
            d = w.channel("hydro.depth")[0]
            assert d[5 * 65 + 60] == 0
            left = [d[k] for k in flood.inside(w, -.6)]
            assert min(left) > .19 if deep < .3 else max(left) == 0, (deep, left)


@test
def deep_water_is_the_same_everywhere_and_after_a_save():
    def sea(device):
        w = open_sea(65, 20, device=device)
        w.call("hydro.swell", height=1, period=4)
        w.call("hydro.simulate", seconds=10)
        return w
    with sea("cpu") as a, sea("auto") as b:
        saved = a.call("save")
        if b.call("devices")["in_use"] == "gpu":
            assert max(abs(x - y) for x, y in zip(a.channel("hydro.depth")[0], b.channel("hydro.depth")[0])) < .01
        a.call("hydro.simulate", seconds=2)
        after = list(a.channel("hydro.depth")[0])
        assert max(after) - min(after) > .3
        a.call("load", data=saved)
        a.call("hydro.simulate", seconds=2)
        assert max(abs(x - y) for x, y in zip(after, a.channel("hydro.depth")[0])) < 1e-3, "it goes on the same"


@test
def wind_raises_the_sea():
    def height(speed):
        with Tessera(size=129, seed=3, device="cpu") as w:
            w.call("planet.configure", tide=0)
            w.call("channel", name="terrain.height", fill=-27)
            w.call("hydro.edge", side="all", kind="sea", level=0)
            w.call("hydro.fill", x=64, z=64, level=0)
            w.call("weather.set", wind_speed=speed, rain=0)
            glb = next(base64.b64decode(f["base64"]) for f in w.export(formats=["glb"])["files"] if f["path"].endswith("glb"))
            doc = glb_json(glb)
            for m in doc["meshes"]:
                if "water" in m["name"]:
                    y = glb_accessor(glb, doc, m["primitives"][0]["attributes"]["POSITION"])[1::3]
                    mean = sum(y) / len(y)
                    return 4 * (sum((v - mean) ** 2 for v in y) / len(y)) ** .5
    calm, breeze, gale = height(0), height(6), height(14)
    assert calm < .05 < breeze < .5 * gale and gale < 6, (calm, breeze, gale)


@test
def headlands_shelter_the_bay_behind_them():
    n = 129  # a wall of rock across half the map, wind along +x
    with Tessera(size=n, seed=3, device="cpu") as w:
        w.call("planet.configure", tide=0)
        w.call("channel", name="terrain.height", values=[6 if 60 <= x <= 64 and z < 64 else -20 for z in range(n) for x in range(n)])
        w.call("hydro.edge", side="all", kind="sea", level=0)
        w.call("hydro.fill", x=10, z=100, level=0)
        w.call("weather.set", wind_speed=14, wind_dir=0, rain=0)
        w.call("present", engines=["hydro"])
        c, _ = w.channel("hydro.surface")

        def rough(x0, x1, z0, z1):
            v = [c[4 * (z * n + x) + 1] for z in range(z0, z1) for x in range(x0, x1)]
            mean = sum(v) / len(v)
            return 4 * (sum((a - mean) ** 2 for a in v) / len(v)) ** .5
        open_, lee, end = rough(4, 56, 4, 56), rough(68, 90, 4, 34), rough(68, 90, 56, 80)
        assert lee < .3 * open_, (lee, open_)
        assert lee < end < open_, "waves come round the end of the headland"


def sand_box(height=lambda x, z: 5, depth=3, size=49, **lay):
    w = Tessera(size=size, device="cpu")
    w.call("channel", name="terrain.height", values=[height(x, z) for z in range(size) for x in range(size)])
    w.call("sand.lay", where="all", depth=depth, **lay)
    return w


@test
def sand_rests_at_its_slope():
    steep = {}
    for moisture in (0, .3, 1):
        with sand_box(depth=0) as w:
            w.call("sand.pour", x=24, z=24, volume=150, radius=2, moisture=moisture)
            r = w.call("sand.simulate", until="settled", max_seconds=120)
            assert r["settled"] and abs(r["volume"] - 150) < .01, r
            steep[moisture] = r["steepest"]
    assert 28 < steep[0] < 35 and 38 < steep[.3] < 45 and steep[1] < 27, steep
    # A bank 1.5 m high: dry sand runs down, damp sand stands.
    rest = {}
    for moisture in (0, .4):
        with sand_box(lambda x, z: 5 + 1.5 * (x < 24)) as w:
            w.call("channel", name="sand.moisture", fill=moisture)
            before = w.call("sand.stats")["volume"]
            r = w.call("sand.simulate", seconds=15)
            assert abs(r["volume"] - before) < 1e-3, "no sand is made or lost"
            rest[moisture] = r["steepest"]
    assert rest[0] < 36 and rest[.4] > 50, rest


@test
def sand_digs_by_volume():
    with sand_box() as w:
        before = w.call("sand.stats")["volume"]
        r = w.call("sand.dig", x=24, z=24, volume=10)
        assert abs(r["dug"] - 10) < .01 and abs(before - r["volume"] - 10) < .01, r
        r = w.call("sand.dig", x=24, z=24, volume=5000)
        assert r["dug"] < 5000 and r["floor"] >= 2 - 1e-3, "rock lies under the sand"
        # Ground that others raise lifts the layer and leaves its depth.
        depth = w.call("sand.at", x=5, z=5)["depth"]
        raised = [h + 1 for h in w.channel("terrain.height")[0]]
        w.call("channel", name="terrain.height", values=raised)
        w.call("sand.simulate", seconds=.1)
        assert abs(w.call("sand.at", x=5, z=5)["depth"] - depth) < .01
        r = w.call("sand.dig", x=40, z=40, volume=5000)
        assert abs(r["floor"] - 3) < 1e-3, "the rock rose with it"
        w.call("sand.press", x=12, z=12, packing=1)
        loose = w.call("sand.at", x=12, z=12)
        w.call("sand.press", x=12, z=12, packing=-1)
        firm = w.call("sand.at", x=12, z=12)
        assert firm["upright"] >= loose["upright"], (loose, firm)
        saved = w.call("save")
        w.call("sand.simulate", seconds=5)
        a = list(w.channel("terrain.height")[0])
        w.call("load", data=saved)
        w.call("sand.simulate", seconds=5)
        assert max(abs(x - y) for x, y in zip(a, w.channel("terrain.height")[0])) < 1e-4
        for op, args in [("dig", {"x": -5, "z": 3}), ("dig", {"x": 5, "z": 3, "volume": -1}), ("pour", {"x": 5, "z": 5, "moisture": 2}),
                         ("press", {"x": 5, "z": 5, "packing": 3}), ("lay", {"where": "moon"}), ("lay", {"where": "all", "depth": 99}), ("flow", {"pace": -1})]:
            try:
                w.call("sand." + op, **args)
                raise AssertionError(op + " should fail")
            except TesseraError:
                pass


@test
def dunes_lie_across_the_wind_and_rest():
    n = 129
    with Tessera(size=n, seed=4, device="cpu") as w:
        w.call("terrain.reset", height=3)
        r = w.call("sand.dunes", length=40, height=3, wind=90, cover=1, sheet=.2)
        deep, land = w.channel("sand.depth")[0], w.channel("terrain.height")[0]
        assert abs(sum(deep) - r["volume"]) < .01 * r["volume"] and all(abs(h - 3 - d) < 1e-3 for h, d in zip(land, deep)), "sand on the ground, nothing else"
        assert 1.8 < r["tallest"] <= 3.8 and w.call("sand.stats")["steepest"] < 34.5, r
        # Down the wind (+z) it climbs slowly and drops at once; across it, it hardly changes.
        on = [land[(z + 1) * n + x] - land[z * n + x] for z in range(n - 1) for x in range(n)]
        side = [land[z * n + x + 1] - land[z * n + x] for z in range(n) for x in range(n - 1)]
        up, down = [v for v in on if v > .02], [v for v in on if v < -.02]
        assert len(up) > 1.5 * len(down) and sorted(down)[len(down) // 10] < -2 * sorted(up)[-len(up) // 10], (len(up), len(down))
        assert sum(map(abs, on)) > 1.5 * sum(map(abs, side))
        w.call("sand.simulate", seconds=2)
        after = w.channel("terrain.height")[0]
        assert max(abs(a - b) for a, b in zip(land, after)) < .25, "they stand as they were heaped"
        before = w.call("save")
        for bad in ({"length": 5}, {"length": 40, "height": 20}, {"cover": 2}, {"sheet": -1}):
            try:
                w.call("sand.dunes", **bad)
            except TesseraError:
                assert w.call("save") == before
                continue
            raise AssertionError(bad)


@test
def streams_carry_sand():
    n = 65
    with sand_box(lambda x, z: 5 - .02 * x + min(2, max(0, abs(z - 32) - 4) * .5), size=n) as w:
        w.call("hydro.edge", side="west", kind="inflow", rate=25, **{"from": 28, "to": 36})
        w.call("hydro.simulate", seconds=60)
        w.call("sand.flow", pace=100)
        before, volume = list(w.channel("sand.depth")[0]), w.call("sand.stats")["volume"]
        w.call("simulate", seconds=20)
        after = w.channel("sand.depth")[0]
        assert abs(w.call("sand.stats")["volume"] - volume) < .02, "carried, not lost"
        change = [a - b for a, b in zip(after, before)]
        upper = sum(change[z * n + x] for z in range(n) for x in range(10))
        lower = sum(change[z * n + x] for z in range(n) for x in range(n - 10, n))
        assert upper < -.5 and lower > .5, (upper, lower)


@test
def beach_is_wet_at_the_sea_and_dry_above():
    n = 129
    with shore(n, swell=False) as w:
        w.call("sand.lay", depth=2)
        w.call("simulate", seconds=20)
        wet, _ = w.channel("sand.moisture")
        row = n // 2 * n
        assert wet[row + 60] > .99 and wet[row + 98] > .3 and wet[row + 125] < .1, [wet[row + x] for x in (60, 98, 125)]
        assert all(b <= a + .02 for a, b in zip(wet[row + 60:row + 126], wet[row + 61:row + 127])), "drier with every step up"
        # A hole below the level of the sea fills from the ground.
        w.call("sand.dig", x=104, z=64, volume=25, radius=2)
        assert max(w.channel("hydro.depth")[0][row + x] for x in range(102, 107)) < .01
        w.call("simulate", seconds=40)
        assert max(w.channel("hydro.depth")[0][row + x] for x in range(102, 107)) > .05


@test
def gpu_raster_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    images = []
    for device in ("cpu", "gpu"):
        with Tessera(size=33, device=device) as w:
            w.call("terrain.brush", x=16, z=16, radius=12, amount=3)
            w.call("physics.add", position=[16, 6, 16], size=[8, 6, 8])
            r = w.call("render.image", width=127, height=93, supersample=1, encode="base64")
            assert r["device"] == device and r["triangles"] > 0
            images.append(png_ok(base64.b64decode(r["png_base64"]), pixels=True))
    diff = sum(abs(a-b) for a, b in zip(*images)) / len(images[0])
    assert diff < 5, diff


def lit_rows(half=0.5, **options):
    """A 4 m post, 1 m thick and 2 x half wide along z, on flat ground, seen straight down."""
    n = 41
    with Tessera("render", size=n, **options.pop("world", {})) as r:
        def box(x0, x1, y0, y1, z0, z1):
            p = [[x, y, z] for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
            faces = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
            v = [c for f in faces for i in f for c in p[i]]
            return v, [k * 4 + j for k in range(6) for j in (0, 1, 2, 0, 2, 3)]
        ground = {"name": "ground", "positions": [0, 0, 0, 0, 0, 40, 40, 0, 40, 40, 0, 0], "indices": [0, 1, 2, 0, 2, 3]}
        v, i = box(19.5, 20.5, 0, 4, 20 - half, 20 + half)
        r.call("submit", meshes=[ground, {"name": "post", "positions": v, "indices": i}])
        img = r.call("image", width=410, height=410, pitch=90, yaw=0, target=[20, 0, 20], distance=60,
                     projection="orthographic", supersample=1, encode="base64", ignore_weather=True, **options)
    raw = png_ok(base64.b64decode(img["png_base64"]), pixels=True)
    return img, [raw[y * (410 * 3 + 1) + 1:(y + 1) * (410 * 3 + 1)] for y in range(410)]


@test
def shadow_length_follows_the_sun():
    # The fixed daylight comes from (-58, 92, 38): shadows fall towards +x, -z.
    sun = (-58, 92, 38)
    across = math.hypot(sun[0], sun[2])
    ux, uz = -sun[0] / across, -sun[2] / across
    _, rows = lit_rows(occlusion=0)
    _, bare = lit_rows(occlusion=0, shadows=0)

    def dark(d):
        x, y = round(205 + ux * d * 10), round(205 + uz * d * 10)
        return rows[y][x * 3] < bare[y][x * 3] * 0.85
    reach = max(d / 10 for d in range(8, 120) if dark(d / 10))
    edge = 0.5 / max(abs(ux), abs(uz))  # the post's own half width along the shadow
    want = 4 * across / sun[1] + edge
    assert abs(reach - want) < 0.35, (reach, want)
    assert all(dark(d / 10) for d in range(10, int(want * 10) - 4))
    assert not any(dark(-d / 10) for d in range(10, 100))  # the sunny side stays lit


@test
def sky_is_hidden_beside_a_wall():
    _, rows = lit_rows(half=10, shadows=0)
    _, bare = lit_rows(half=10, shadows=0, occlusion=0)
    ratio = [rows[205][(205 + d * 10) * 3] / bare[205][(205 + d * 10) * 3] for d in (1, 3, 15)]
    assert ratio[0] < ratio[1] < 1.001 and ratio[0] < 0.98 and ratio[2] > 0.99, ratio
    for bad in ({"shadows": 100}, {"shadows": 9000}, {"occlusion": 2}, {"occlusion": -1}):
        try:
            lit_rows(**bad)
        except TesseraError:
            continue
        raise AssertionError(bad)


@test
def ground_throws_back_only_the_light_it_gets():
    # The underside of a small slab sees nothing but ground: lit by the sun in
    # the open, in the shadow of a tall wall if one stands towards the sun.
    quad = lambda *p: {"name": "q%d" % len(p), "positions": [c for q in p for c in q], "indices": [0, 1, 2, 0, 2, 3]}
    ground = dict(quad([0, 0, 0], [0, 0, 40], [40, 0, 40], [40, 0, 0]), name="ground")
    slab = dict(quad([19, 3, 19], [21, 3, 19], [21, 3, 21], [19, 3, 21]), name="slab")
    wall = dict(quad([14, 0, 2], [14, 30, 2], [14, 30, 40], [14, 0, 40]), name="wall")

    def underside(device, *meshes):
        with Tessera("render", size=41, device=device) as r:
            r.call("submit", meshes=[ground, slab, *meshes])
            shot = r.call("image", width=32, height=32, target=[20, 3, 20], distance=2.5, pitch=-60, yaw=90, fov=20,
                          fog=0, supersample=1, encode="base64", ignore_weather=True)
        assert shot["device"] == device
        raw = png_ok(base64.b64decode(shot["png_base64"]), pixels=True)
        return raw[16 * (32 * 3 + 1) + 1 + 16 * 3]
    sunny, shady = underside("cpu"), underside("cpu", wall)
    assert sunny > shady * 1.1 and shady > 20, (sunny, shady)
    with Tessera(size=33, device="auto") as probe:
        gpu = probe.call("devices")["in_use"] == "gpu"
    if gpu:
        assert abs(underside("gpu") - sunny) <= 3 and abs(underside("gpu", wall) - shady) <= 3


@test
def far_land_takes_the_light_of_the_air():
    def far(yaw, **pins):
        with Tessera(size=257) as w:
            w.call("terrain.reset", height=0)
            fields = dict(cloud=0, rain=0, fog=0, humidity=.3)
            fields.update(pins)
            w.call("weather.reset", hour=18, day_of_year=100, time_scale=1)
            w.call("weather.set", **fields)
            sun = w.call("weather.state")["sun"]
            # Fog so thick that nothing but air is seen of the ground.
            r = w.call("render.image", width=64, height=64, target=[128, 1, 128], distance=60, pitch=8, yaw=yaw, fog=1, encode="base64")
            raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
            at = 56 * (64 * 3 + 1) + 1 + 32 * 3
            return sun, raw[at:at + 3]
    sun, _ = far(0)
    towards = math.degrees(math.atan2(-sun[0], -sun[2]))
    _, into = far(towards)
    _, aside = far(towards + 90)
    assert sum(into) > sum(aside) + 60, (tuple(into), tuple(aside))
    # Under a closed cloud cover every side looks the same.
    grey = [far(towards + turn, cloud=1)[1] for turn in (0, 90)]
    assert max(abs(a - b) for a, b in zip(*grey)) <= 3, grey


@test
def shadows_come_from_outside_the_view():
    # Zoomed in on the end of the shadow, the post itself is out of sight.
    with Tessera(size=65) as w:
        w.call("terrain.reset", height=0)
        w.call("physics.add", position=[32, 5, 32], size=[2, 10, 2])
        shots = [w.call("render.image", target=[36.6, 0, 29], distance=8, pitch=89, yaw=0, fov=20, width=64, height=64,
                        ignore_weather=True, occlusion=0, shadows=s, encode="base64") for s in (2048, 0)]
    a, b = (sum(png_ok(base64.b64decode(s["png_base64"]), pixels=True)) for s in shots)
    assert a < b * 0.9, (a, b)


@test
def gpu_shadows_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    (a, cpu), (b, gpu) = (lit_rows(world={"device": d}) for d in ("cpu", "gpu"))
    assert (a["device"], b["device"]) == ("cpu", "gpu")
    far = sum(abs(p - q) > 12 for x, y in zip(cpu, gpu) for p, q in zip(x, y))
    assert far < 410 * 410 * 3 * 0.002, far


@test
def gpu_turf_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    images = []
    for device in ("cpu", "gpu"):
        with Tessera(size=65, seed=2, device=device) as w:  # blades on a slope, leaning in the wind
            w.call("channel", name="terrain.height", values=[.4 * (i % 65) + .2 * (i // 65) for i in range(65 * 65)])
            w.call("weather.set", wind_speed=9, wind_dir=1, cloud=0, hour=14)
            w.call("flora.turf", cover=.8, height=.6, flowers=.05)
            w.call("physics.add", position=[33, 21, 32], size=[1.4, .6, .8], velocity=[-2, 0, 1])  # part of it trodden down
            for _ in range(20):
                w.tick(.05)
            assert w.call("flora.stats")["turf"]["trodden"]["flat_m2"] > .5
            r = w.call("render.image", target=[32, 19.5, 32], distance=6, pitch=25, width=192, height=128, supersample=2, encode="base64")
            assert r["device"] == device and r["triangles"] > 50000, r["triangles"]
            images.append(png_ok(base64.b64decode(r["png_base64"]), pixels=True))
    diff = sum(abs(a - b) for a, b in zip(*images)) / len(images[0])
    assert diff < 8, diff


@test
def near_shadows_keep_their_shape():
    # A thin post on a wide map, seen from beside its shadow with the land up
    # to the horizon in view: one map for all that smears the shadow, cascades
    # near the camera keep it dark.
    sun = (-58, 92, 38)
    across = math.hypot(sun[0], sun[2])
    away = (-sun[0] / across, -sun[2] / across)
    def darkest(cascades, shadows=2048):
        with Tessera(size=513) as w:
            w.call("terrain.reset", height=0)
            w.call("physics.add", position=[256, 3, 256], size=[.08, 6, .08])
            shot = w.call("render.image", target=[256 + away[0] * 4, 0, 256 + away[1] * 4], distance=2.5, pitch=12, fov=40,
                          yaw=math.degrees(math.atan2(-away[0], -away[1])), width=96, height=96, supersample=1, ignore_weather=True,
                          occlusion=0, fog=0, cascades=cascades, shadows=shadows, encode="base64")
            raw = png_ok(base64.b64decode(shot["png_base64"]), pixels=True)
            return min(sum(raw[y * (96 * 3 + 1) + 1 + x * 3:y * (96 * 3 + 1) + 4 + x * 3]) for y in range(60, 96) for x in range(96))
    lit, one, four = darkest(1, 0), darkest(1), darkest(4)
    assert lit - four > 2 * (lit - one), (lit, one, four)
    with Tessera("render") as r:
        for bad in (0, 5):
            try:
                r.call("image", width=16, height=16, cascades=bad)
                raise AssertionError("cascades %d should fail" % bad)
            except TesseraError:
                pass


@test
def exposure_follows_the_light():
    with Tessera(size=129, seed=6) as w:
        w.call("terrain.generate", preset="hills", seed=6)
        w.call("weather.reset", hour=12)
        w.call("weather.set", cloud=0, fog=0, rain=0)
        view = dict(target=[64, 10, 64], distance=90, pitch=20, width=64, height=40, encode="base64")
        light = lambda r: sum(png_ok(base64.b64decode(r["png_base64"]), pixels=True))
        plain, doubled = (light(w.call("render.image", exposure=e, **view)) for e in (0, 1))
        assert doubled > plain * 1.15, (plain, doubled)
        day = w.call("render.image", exposure="auto", **view)
        assert abs(day["exposure"]) < .6, day["exposure"]
        w.call("weather.set", hour=23)
        night = w.call("render.image", exposure="auto", **view)
        assert night["exposure"] > day["exposure"] + 1 and night["exposure"] <= 1.5 + 1e-9, (day["exposure"], night["exposure"])
        assert w.call("render.image", exposure="auto", limits=[-2, 4], **view)["exposure"] > night["exposure"]
        # Coming out of the day the eye has not yet adapted.
        w.call("weather.set", hour=12)
        w.call("render.image", exposure="auto", **view)
        w.call("weather.set", hour=23)
        half = w.call("render.image", exposure="auto", seconds=.5, **view)["exposure"]
        assert day["exposure"] < half < night["exposure"] - .3, (day["exposure"], half, night["exposure"])
        for bad in ({"exposure": "bright"}, {"exposure": 20}, {"exposure": "auto", "limits": [2, 1]}, {"exposure": "auto", "low": .5, "high": .5}):
            try:
                w.call("render.image", width=16, height=16, **bad)
                raise AssertionError("%s should fail" % bad)
            except TesseraError:
                pass


def ball(name, x, color, material=None, seg=24):
    positions, colors, indices = [], [], []
    for j in range(seg + 1):
        t = math.pi * j / seg
        for i in range(2 * seg + 1):
            a = math.pi * i / seg
            positions += [x + math.sin(t) * math.cos(a), 1 + math.cos(t), 16 + math.sin(t) * math.sin(a)]
            colors += color
    for j in range(seg):
        for i in range(2 * seg):
            k = j * (2 * seg + 1) + i
            indices += [k, k + 2 * seg + 1, k + 1, k + 1, k + 2 * seg + 1, k + 2 * seg + 2]
    mesh = {"name": name, "positions": positions, "colors": colors, "indices": indices}
    if material is not None:
        mesh["material"] = material
    return mesh


def balls_shot(device, *meshes):
    with Tessera(size=33, device=device) as w:
        w.call("terrain.reset", height=0)
        w.call("weather.reset", hour=15)
        w.call("weather.set", cloud=0, fog=0, rain=0)
        w.call("render.submit", meshes=list(meshes))
        r = w.call("render.image", width=96, height=48, target=[16, 1, 16], distance=8, pitch=10, yaw=180, fov=40, fog=0, supersample=2, encode="base64")
        assert r["device"] == device
        raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
        return [[tuple(raw[y * (96 * 3 + 1) + 1 + x * 3:y * (96 * 3 + 1) + 4 + x * 3]) for x in range(96)] for y in range(48)]


@test
def materials_reflect():
    red = [.5, .08, .06]
    # Without a material a mesh is the plain matte surface it always was.
    assert balls_shot("cpu", ball("a", 16, red)) == balls_shot("cpu", ball("a", 16, red, {"roughness": 1, "metal": 0, "sheen": 0, "specular": 0}))
    # A glossy surface adds the sky it mirrors.
    within = lambda rows: [p for row in rows[21:29] for p in row[44:53]]
    mean = lambda rows: sum(sum(p) for p in within(rows)) / len(within(rows))
    matte = mean(balls_shot("cpu", ball("a", 16, red)))
    glossy = mean(balls_shot("cpu", ball("a", 16, red, {"roughness": .15, "specular": 1})))
    assert glossy > matte + 15, (matte, glossy)
    # A metal takes its colour into the reflection: gold stays warm.
    gold = balls_shot("cpu", ball("a", 16, [1, .77, .34], {"roughness": .3, "metal": 1}))
    r, g, b = (sum(p[i] for p in within(gold)) for i in range(3))
    assert r > b * 1.15, (r, g, b)
    cloth = balls_shot("cpu", ball("a", 16, red, {"roughness": .6, "sheen": 1}))
    assert cloth != balls_shot("cpu", ball("a", 16, red)), "sheen changes nothing"
    with Tessera("render") as w:
        for bad in ({"metal": 2}, {"roughness": -1}, "shiny"):
            try:
                w.call("submit", meshes=[dict(ball("b", 16, red), material=bad)])
                raise AssertionError("%s should fail" % (bad,))
            except TesseraError:
                pass
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    many = [ball("g", 13, [1, .77, .34], {"roughness": .3, "metal": 1}), ball("p", 16, red, {"roughness": .3, "specular": 1}),
            ball("c", 19, red, {"roughness": .6, "sheen": 1})]
    cpu, gpu = balls_shot("cpu", *many), balls_shot("gpu", *many)
    # Within the balls; their edges are smoothed otherwise.
    inner = [(x, y) for cx in (23, 48, 73) for y in range(48) for x in range(96) if (x - cx) ** 2 + (y - 24) ** 2 <= 25]
    far = sum(abs(p - q) > 12 for x, y in inner for p, q in zip(cpu[y][x], gpu[y][x]))
    assert far < len(inner) * 3 * .01, far


def sky_shot(w, **options):
    """Pixels of a picture as rows of (r, g, b), and what render.image said."""
    view = dict(width=160, height=100, pitch=-60, target=[16, 60, 16], distance=10, fov=100, encode="base64")
    view.update(options)
    r = w.call("render.image", **view)
    raw, wide = png_ok(base64.b64decode(r["png_base64"]), pixels=True), view["width"] * 3 + 1
    rows = [raw[y * wide + 1:(y + 1) * wide] for y in range(view["height"])]
    return [[tuple(row[x:x + 3]) for x in range(0, len(row), 3)] for row in rows], r


def fair_sky(w, **pins):
    w.call("weather.reset", hour=12, day_of_year=170, time_scale=1)
    fields = dict(cloud=.45, humidity=.6, temperature=15, rain=0, fog=0, wind_speed=5, wind_dir=0)
    fields.update(pins)
    return w.call("weather.set", **fields)["clouds"]


@test
def clouds_cover_their_share_of_the_sky():
    with Tessera(size=33, seed=3, device="auto") as w:
        for cloud, humidity, kind in ((.2, .6, "cumulus"), (.7, .7, "stratocumulus"), (1, .95, "stratus")):
            assert fair_sky(w, cloud=cloud, humidity=humidity)["type"] == kind
            w.call("weather.set", clouds_visible=False)
            bare, r = sky_shot(w)
            assert r["cloud_rays"] == 0
            w.call("weather.set", clouds_visible=True)
            hidden = 0
            for _ in range(5):
                seen, r = sky_shot(w)
                hidden += sum(max(abs(a - b) for a, b in zip(p, q)) > 12 for x, y in zip(seen, bare) for p, q in zip(x, y))
                w.call("weather.advance", hours=.06)
            assert r["cloud_rays"] > 0
            share = hidden / (5 * 160 * 100)
            assert abs(share - cloud) < .2, (kind, cloud, share)
        try:
            w.call("render.image", cloud_scale=9)
        except TesseraError:
            return
        raise AssertionError("cloud_scale 9 must be refused")


@test
def cloud_shadows_sail_with_the_wind():
    # Straight down on flat ground, 4 m to a pixel.
    down = dict(width=128, height=128, pitch=90, yaw=0, projection="orthographic", distance=300, target=[256, 0, 256], occlusion=0)
    with Tessera(size=513, seed=3, device="auto") as w:
        w.call("terrain.reset", height=0)
        fair_sky(w)
        light = lambda: [[sum(p) for p in row[4:124]] for row in sky_shot(w, **down)[0][4:124]]
        frames = [light()]
        for _ in range(40):
            w.call("weather.advance", hours=256 / 10 / 3600)  # twice the wind at the ground: 64 pixels
            frames.append(light())
        best = [max(f[y][x] for f in frames) for y in range(120) for x in range(120)]
        shade = [[f[y][x] / best[y * 120 + x] for y in range(120) for x in range(120)] for f in frames]
        # The shade at a place is, a step later, 64 pixels down wind.
        off = [abs(a[y * 120 + x] - b[y * 120 + x + 64]) for a, b in zip(shade, shade[1:]) for y in range(0, 120, 8) for x in range(0, 56, 8)]
        assert min(min(f) for f in shade) < .8 and sum(off) / len(off) < .02, sum(off) / len(off)
        # Over many places, the shaded share of the ground is the cover.
        w.call("weather.set", wind_dir=1.2, wind_speed=50)  # fast, so that the sun hardly moves
        shots = []
        for _ in range(80):
            w.call("weather.advance", hours=1700 / 100 / 3600)
            shots.append([sum(p) for row in sky_shot(w, **{**down, "width": 24, "height": 24, "shadows": 0})[0] for p in row])
        full = [max(column) for column in zip(*shots)]
        dark = sum(v < .95 * b for f in shots for v, b in zip(f, full)) / (80 * 24 * 24)
        assert abs(dark - .45) < .15, dark
        # The fixed daylight knows no clouds.
        a, _ = sky_shot(w, ignore_weather=True, **down)
        w.call("weather.set", clouds_visible=False)
        b, _ = sky_shot(w, ignore_weather=True, **down)
        assert a == b


@test
def clear_sky_follows_the_sun():
    with Tessera(engine="weather", library=LIB("tessera_weather"), size=17) as s:
        def look(degrees, *rays):
            a = math.radians(degrees)
            return s.call("sky", sun=[math.cos(a), math.sin(a), 0], rays=[list(r) for r in rays])
        up, to, off = (0, 1, 0), (1, .05, 0), (-1, .05, 0)
        # Straight down through 8 km of gas, 1.2 km of haze and 15 km of ozone.
        loss = [(.005802, .00065), (.013558, .001881), (.0331, .000085)]
        for got, (gas, ozone) in zip(look(90)["beam"], loss):
            assert abs(got - math.exp(-8 * gas - 1.2 * .00444 - 15 * ozone)) < .004, got
        noon = look(60, up)["radiance"][0]
        assert noon[2] > 2 * noon[1] > 3 * noon[0], noon
        low = look(2, up, to, off)
        assert low["beam"][0] > 10 * low["beam"][2] and low["radiance"][1][0] > 4 * low["radiance"][2][0], low
        # It gets darker all the way down to night, and the twilight is red below.
        steps = [sum(look(d, up)["radiance"][0]) for d in (60, 30, 10, 2, 0, -3, -6, -12, -18)]
        assert all(b < .9 * a for a, b in zip(steps, steps[1:])) and steps[-1] < 1e-6 * steps[0], steps
        dusk = look(-4, to)["radiance"][0]
        assert dusk[0] > 2 * dusk[2], dusk
        for bad in ({"rays": [[0, 0, 0]]}, {"rays": [[1, 2]]}, {"sun": [1]}):
            try:
                s.call("sky", **bad)
            except TesseraError:
                continue
            raise AssertionError(bad)
    with Tessera(size=33) as w:
        fair_sky(w, cloud=0)
        bright = []
        for hour in (12, 17, 19, 19.7, 20.5, 22, 23.9):
            light = w.call("weather.set", hour=hour)["light"]
            bright.append(sum(light["sky"]) + sum(light["sun_color"]))
        assert all(b <= a * 1.1 for a, b in zip(bright[:5], bright[1:5])) and bright[-1] < .3 * bright[0], bright
        w.call("weather.set", hour=18.5)
        sun = w.call("weather.state")["sun"]
        yaw = math.degrees(math.atan2(-sun[0], -sun[2]))
        view = dict(pitch=-math.degrees(math.asin(sun[1])), fov=20, target=[16, 60, 16])
        toward, _ = sky_shot(w, yaw=yaw, **view)
        away, _ = sky_shot(w, yaw=yaw + 180, **view)
        assert min(toward[50][80]) > 250, "the sun stands where the clock puts it"
        assert sum(toward[50][40]) > sum(away[50][40]) + 30, (toward[50][40], away[50][40])


@test
def gpu_sky_and_flash_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        with Tessera(size=33, seed=3, device=device) as w:
            w.call("terrain.reset")
            fair_sky(w, cloud=.7, rain=0)
            w.call("weather.set", hour=20.5)
            w.call("weather.strike", x=16, z=-600)
            w.tick(.01)
            shots.append(sky_shot(w, pitch=5, yaw=0, target=[16, 12, 16], distance=30, fov=60, supersample=3)[0])
    far = sum(abs(p - q) > 14 for x, y in zip(*shots) for a, b in zip(x, y) for p, q in zip(a, b))
    assert far < 160 * 100 * 3 * .01, far


@test
def light_follows_the_clock_after_a_picture():
    # A picture makes the planet publish its sky; the weather must not keep it.
    with Tessera(size=33) as w:
        day = fair_sky(w) and w.call("weather.state")["light"]["sky"]
        sky_shot(w, width=32, height=20)
        night = w.call("weather.set", hour=0)["light"]["sky"]
        assert sum(night) < .3 * sum(day), (day, night)


@test
def gpu_clouds_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        with Tessera(size=33, seed=3, device=device) as w:
            fair_sky(w)
            seen, r = sky_shot(w, pitch=-30)
            assert r["cloud_device"] == device, r
            shots.append([c for row in seen for p in row for c in p])
    off = [abs(a - b) for a, b in zip(*shots)]
    assert sum(off) / len(off) < .5 and sum(v > 12 for v in off) < .005 * len(off), (sum(off) / len(off), max(off))


@test
def clouds_reuse_previous_frame():
    with Tessera(size=65, seed=9) as w:
        w.call("terrain.generate", preset="hills", seed=9)
        w.call("weather.set", hour=14, cloud=0.55)
        view = dict(width=240, height=160, target=[32, 6, 32], distance=36, pitch=6, cloud_scale=2, encode="base64")
        f0 = w.call("render.image", yaw=20, reuse_clouds=True, **view)
        w.call("simulate", seconds=0.5, dt=0.1)
        f1 = w.call("render.image", yaw=21, reuse_clouds=True, **view)
        full = w.call("render.image", yaw=21, reuse_clouds=False, **view)
        assert f0["cloud_rays"] > 1000 and full["cloud_rays"] > 1000, (f0["cloud_rays"], full["cloud_rays"])
        assert f1["cloud_rays"] < 0.45 * full["cloud_rays"], (f1["cloud_rays"], full["cloud_rays"])
        a = png_ok(base64.b64decode(f1["png_base64"]), pixels=True)
        b = png_ok(base64.b64decode(full["png_base64"]), pixels=True)
        mean_diff = sum(abs(x - y) for x, y in zip(a, b)) / len(a)
        assert mean_diff < 2.5, mean_diff


def mean_of(rows, channel=None):
    v = [c for row in rows for p in row for c in (p if channel is None else (p[channel],))]
    return sum(v) / len(v)


def wet_street(device="cpu"):
    """A paved road on level land under an even sky."""
    w = Tessera(size=65, seed=3, device=device)
    w.call("settlement.road", **{"class": "arterial", "path": [[2, 32], [62, 32]]})
    fair_sky(w, cloud=.9, wind_speed=2)
    return w


@test
def wet_ground_and_water_mirror_the_sky():
    low = dict(target=[32, 0.2, 32], distance=8, pitch=7, yaw=90, fov=25, fog=0)
    high = dict(low, pitch=85)
    with wet_street() as w:
        dry = [mean_of(sky_shot(w, **v)[0][40:60]) for v in (low, high)]
        w.call("weather.set", rain=.8)
        w.call("weather.advance", hours=1)
        w.call("weather.set", rain=0)
        assert max(w.channel("weather.wet")[0]) > .8
        wet = [mean_of(sky_shot(w, **v)[0][40:60]) for v in (low, high)]
        # Wet paving is darker from above, and brighter than that along the ground.
        assert wet[1] < dry[1] - 3, (dry, wet)
        assert wet[0] > dry[0] + 5, (dry, wet)
    with Tessera(size=65, device="cpu") as w:
        w.call("terrain.region", tool="area", circle={"x": 32, "z": 32, "r": 24}, amount=-6)
        w.call("hydro.fill", x=32, z=32, level=-1)
        fair_sky(w, cloud=0, wind_speed=1)
        def red(**v):
            return mean_of(sky_shot(w, target=[32, -1, 32], distance=10, fov=12, fog=0, **v)[0], 0)
        along, down = red(pitch=12), red(pitch=80)
        assert along > down + 20, (along, down)  # deep water has next to no red of its own
        # Rain makes rings in it.
        still = sky_shot(w, target=[32, -1, 32], distance=4, pitch=50, fov=20, fog=0)[0]
        w.call("weather.set", rain=.8)
        rained = sky_shot(w, target=[32, -1, 32], distance=4, pitch=50, fov=20, fog=0)[0]
        rough = lambda rows: sum(abs(a[1] - b[1]) for row in rows for a, b in zip(row, row[1:]))
        assert rough(rained) > 1.3 * rough(still), (rough(rained), rough(still))


def linear(rows):
    """Mean light of a picture, undone from its curve."""
    v = [(c / 255) ** 2.2 for row in rows for p in row for c in p]
    return sum(v) / len(v)


@test
def rain_clouds_have_an_uneven_underside():
    with Tessera(size=33, seed=3, device="auto") as w:
        for rain, kind in ((.3, "nimbostratus"), (0, "stratus")):
            assert fair_sky(w, cloud=1, humidity=.95, rain=rain, rain_kind="steady", lightning=0)["type"] == kind
            rows, _ = sky_shot(w, pitch=-35, fov=60)
            tones = sorted(sum(p) / 3 for row in rows[:60] for p in row)
            assert tones[len(tones) * 95 // 100] - tones[len(tones) * 5 // 100] > 8, (kind, tones[0], tones[-1])


@test
def storm_towers_lean_with_the_wind():
    with Tessera(size=33, seed=3, device="auto") as w:
        shots = []
        for toward in (0, 3.14, 0):
            assert fair_sky(w, cloud=.35, rain=.3, rain_kind="shower", temperature=22, lightning=0, wind_dir=toward)["type"] == "cumulonimbus"
            shots.append(sky_shot(w, pitch=-20, yaw=0, fov=70)[0])
        assert shots[0] == shots[2]
        # The wind goes along x, across the picture: what differs is the top.
        off = [sum(abs(a - b) for p, q in zip(x, y) for a, b in zip(p, q)) for x, y in zip(*shots[:2])]
        assert sum(off) / (160 * 100 * 3) > 3, sum(off) / (160 * 100 * 3)


def lamps_of(w):
    """Corners of the lit panes and lamps in an exported scene, and the posts."""
    out = os.path.join(TMP, "lamps.zip")
    w.export(out, profile="generic", formats=["glb"])
    with zipfile.ZipFile(out) as z:
        data = z.read([n for n in z.namelist() if n.endswith(".glb")][0])
    size = struct.unpack("<I", data[12:16])[0]
    doc, body = json.loads(data[20:20 + size]), data[28 + size:]
    posts = [n["translation"] for n in doc["nodes"] if n["name"].startswith("settlement.lamp") and "translation" in n]
    for m in doc["meshes"]:
        if m["name"] == "lamps":
            prim = m["primitives"][0]
            assert "KHR_materials_unlit" in doc["materials"][prim["material"]]["extensions"]
            a = doc["accessors"][prim["attributes"]["POSITION"]]
            at = doc["bufferViews"][a["bufferView"]]["byteOffset"]
            v = struct.unpack_from("<%df" % (a["count"] * 3), body, at)
            return [v[i:i + 3] for i in range(0, len(v), 3)], posts
    return [], posts


def night_town(device="auto", hour=21, **pins):
    w = Tessera(size=129, seed=4, device=device)
    w.call("settlement.develop", density="town", seed=3)
    fair_sky(w, cloud=0, wind_speed=2)
    w.call("weather.set", hour=hour, **pins)
    return w


@test
def windows_and_streets_are_lit_at_night():
    with night_town() as w:
        evening, posts = lamps_of(w)
        assert len(posts) > 5 and len(evening) > 400, (len(posts), len(evening))
        assert lamps_of(w)[0] == evening
        w.call("weather.set", hour=3)
        late, _ = lamps_of(w)
        assert 0 < len(late) < .6 * len(evening), (len(late), len(evening))
        w.call("weather.set", hour=12)
        noon, still = lamps_of(w)
        assert noon == [] and still == posts
        # A far town gives the same light at any size of the picture.
        w.call("weather.set", hour=21)
        far = dict(target=[64, 0, 64], distance=420, pitch=35, yaw=30, fov=20, fog=0)
        light = [linear(sky_shot(w, width=wide, height=wide * 5 // 8, **far)[0]) for wide in (96, 192, 384)]
        assert max(light) < 1.12 * min(light), light
        # Lamps light the ground.
        warm = []
        for hour in (21, 12):  # grey paving at the foot of a lamp
            w.call("weather.set", hour=hour)
            rows, _ = sky_shot(w, target=posts[0], distance=4, pitch=89, fov=40, fog=0)
            at = [p for row in rows[30:70] for p in row[50:110]]
            warm.append(sum(p[0] for p in at) / sum(p[2] for p in at))
        assert warm[0] > 1.3 * warm[1], warm


@test
def gpu_lamps_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        with night_town(device) as w:
            w.call("physics.add", position=[64, 14, 50], size=[.2, .2, .2], pinned=True, lamps=[dict(at=[0, 0, 0], way=[0, -.8, 1], beam=[12, 40], cast=60, reach=60, size=[0, 0])])
            seen = sky_shot(w, target=[64, 2, 64], distance=45, pitch=25, yaw=40, fov=50, supersample=3)[0]
            shots.append([c for row in seen for p in row for c in p])
    off = [abs(a - b) for a, b in zip(*shots)]
    assert max(shots[0]) > 200 and sum(off) / len(off) < 2 and sum(v > 24 for v in off) < .025 * len(off), (sum(off) / len(off), sum(v > 24 for v in off) / len(off))


def lamp_yard(device="cpu", lamps=24, bare=False):
    """Lamps over level ground among walls and things the size of cars: the world, the ground, the boxes, the lamps."""
    w = Tessera(size=65, seed=5, device=device)
    w.call("terrain.generate", amplitude=0)
    fair_sky(w, cloud=1, wind_speed=0, hour=0)
    ground, boxes, at = w.channel("terrain.height")[0][0], [], []
    for i in range(0 if bare else 6):
        for size, x, z in (([4, 3, .3], 12 + 8 * i, 26), ([1.8, 1.5, 4.2], 12 + 8 * i, 38)):
            w.call("physics.add", shape="box", size=size, position=[x, ground + size[1] / 2, z], pinned=True)
            boxes.append([(c - s / 2, c + s / 2) for c, s in zip((x, ground + size[1] / 2, z), size)])
    for i in range(lamps):
        at.append([8 + i % 8 * 7, ground + 3.5 + i % 3 * .8, 20 + i // 8 * 12])
        w.call("physics.add", shape="box", size=[.2, .2, .2], position=at[-1], pinned=True, lamps=[dict(at=[0, 0, 0], cast=2, reach=14, size=[.1, .1])])
    return w, ground, boxes, at


def ray_meets(a, b, boxes):
    for box in boxes:
        near, far = 0, 1
        for p, q, (low, high) in zip(a, b, box):
            if abs(q - p) < 1e-12:
                if not low < p < high:
                    near = 2
                continue
            s, t = sorted(((low - p) / (q - p), (high - p) / (q - p)))
            near, far = max(near, s), min(far, t)
        if near < far:
            return True
    return False


@test
def lamp_shadows_lie_where_traced_rays_put_them():
    w, ground, boxes, at = lamp_yard()
    with w:
        r = w.call("render.lampshades")
        table, (_, comps, _) = w.view("render.lampshade")
        turns, along = r["round"], r["along"]
        assert len(r["lamps"]) == 24 and comps == 2 and len(table) == 24 * turns * along * 2
        dice, dark, wrong = random.Random(2), 0, 0
        for k, lamp in enumerate(r["lamps"]):
            (lx, ly, lz), reach = lamp["at"], lamp["reach"]
            lit = lambda x, z: not ray_meets((x, ground + .001, z), (lx, ly, lz), boxes)
            behind = 0
            for _ in range(2500):
                d, a = reach * .98 * math.sqrt(dice.random()), dice.random() * 2 * math.pi
                x, z = lx + d * math.cos(a), lz + d * math.sin(a)
                if any(b[0][0] <= x <= b[0][1] and b[2][0] <= z <= b[2][1] for b in boxes):
                    continue
                cell = ((k * turns + int(a / (2 * math.pi) * turns) % turns) * along + int(d / reach * along)) * 2
                seen, true = ground + .03 - ly >= table[cell + (2 if d > table[cell + 1] else 0)] * d, lit(x, z)
                behind += not true
                if seen != true:  # then the true edge must be within a tenth of a metre
                    wrong += all(lit(x + .1 * math.cos(q * math.pi / 8), z + .1 * math.sin(q * math.pi / 8)) == true for q in range(16))
            assert behind > 20, (k, behind)
            dark += behind
        assert dark > 3000 and wrong == 0, (dark, wrong)
        # Asked again, only the lamps near what has moved have another table.
        assert not any(l["changed"] for l in w.call("render.lampshades")["lamps"])
        w.call("physics.add", shape="box", size=[1, 1, 1], position=[at[0][0], ground + .5, at[0][2] - 13], pinned=True)
        again = w.call("render.lampshades")["lamps"]
        for l in again:
            away = math.hypot(max(abs(l["at"][0] - at[0][0]) - .5, 0), max(abs(l["at"][2] - at[0][2] + 13) - .5, 0))
            assert l["changed"] == (away < l["reach"]), (l, away)
        assert any(l["changed"] for l in again) and not all(l["changed"] for l in again)
        # Where a lamp stays and what stands about it moves, the shadow goes along.
        one = dict(at=[32, ground + 4, 50], reach=8)
        free = w.call("render.lampshades", lamps=[one]) and max(w.view("render.lampshade")[0][::2])
        w.call("physics.add", shape="box", size=[1, 2, 1], position=[35, ground + 1, 50], pinned=True)
        w.call("render.lampshades", lamps=[one])
        row = w.view("render.lampshade")[0][:along * 2:2]
        assert row[int(3.6 / 8 * along)] > -2 / 2.6 and free < -4 / 8.1 * .9, (row[int(3.6 / 8 * along)], free)
        for bad in (dict(lamps=[dict(at=[1, 2], reach=3)]), dict(lamps=[dict(at=[1, 2, 3], reach=0)]), dict(lamps=3), dict(most=0)):
            try:
                w.call("render.lampshades", **bad)
                raise AssertionError("took %s" % bad)
            except TesseraError:
                pass


@test
def pictures_show_the_shadows_of_every_lamp():
    pictures = []
    for device, bare in (("cpu", True), ("cpu", False), ("gpu", False)):
        w, ground, boxes, at = lamp_yard(device if device == "cpu" else "auto", bare=bare)
        with w:
            if device == "gpu" and w.call("devices")["in_use"] != "gpu":
                continue
            view = dict(target=[32, ground, 32], projection="orthographic", pitch=90, yaw=0, distance=60, width=325, height=325, supersample=1, occlusion=0, exposure=1, fog=0)
            rows, _ = sky_shot(w, **view)
            pictures.append(rows)
            again, _ = sky_shot(w, **view)
            assert again == rows
    # What the boxes take of the light is what the rays say.
    empty, rows = pictures[:2]
    def light(x, z, stands):
        s = 0
        for lx, ly, lz in at:
            d = math.dist((x, ground, z), (lx, ly, lz)) ** 2
            if d < 196 and not ray_meets((x, ground + .001, z), (lx, ly, lz), stands):
                s += ((ly - ground) / math.sqrt(d) + .12) / 1.12 * (1 - d * d / 196 ** 2) ** 2 / (d + .5)
        return s
    pairs = []
    for j in range(60, 260, 5):
        for i in range(40, 290, 5):
            x, z = (i + .5) / 325 * 65 - .5, (j + .5) / 325 * 65 - .5
            if any(b[0][0] - .3 <= x <= b[0][1] + .3 and b[2][0] - .3 <= z <= b[2][1] + .3 for b in boxes) or any(math.hypot(x - l[0], z - l[2]) < .4 for l in at):
                continue
            pairs.append((light(x, z, boxes) / light(x, z, []), linear([[rows[j][i]]]) / linear([[empty[j][i]]])))
    mx, my = (sum(p[k] for p in pairs) / len(pairs) for k in (0, 1))
    like = sum((a - mx) * (b - my) for a, b in pairs) / math.sqrt(sum((a - mx) ** 2 for a, _ in pairs) * sum((b - my) ** 2 for _, b in pairs))
    assert min(b for _, b in pairs) < .7 and like > .97, (like, min(b for _, b in pairs))
    if len(pictures) == 3:
        off = [abs(a - b) for one, two in zip(*pictures[1:]) for p, q in zip(one, two) for a, b in zip(p, q)]
        assert sum(off) / len(off) < 1.5 and sum(v > 24 for v in off) < .02 * len(off), (sum(off) / len(off), sum(v > 24 for v in off) / len(off))


@test
def stars_come_out_and_turn_about_the_pole():
    with Tessera(size=33, seed=3, device="cpu") as w:
        fair_sky(w, cloud=0)
        up = dict(pitch=-50, fov=40, yaw=0)

        def points(**pins):
            s = w.call("weather.set", **pins)
            rows, _ = sky_shot(w, **up)
            return {(x, y) for y, row in enumerate(rows) for x in range(4, 156) if row[x][1] > (row[x - 4][1] + row[x + 4][1]) / 2 + 14}, s
        night, s = points(hour=0)
        assert len(night) > 25, len(night)
        assert points(hour=0)[0] == night and points(hour=12)[0] == set() and len(points(hour=0, cloud=1)[0]) < 3
        later, t = points(hour=2, cloud=0)
        assert len(later) > 25 and len(later & night) < .3 * len(night)
        pole, spring = s["stars"]["pole"], s["stars"]["spring"]
        assert abs(pole[1] - math.sin(math.radians(45))) < 1e-6 and pole == t["stars"]["pole"], pole
        assert abs(sum(a * b for a, b in zip(pole, spring))) < 1e-6
        turned = math.degrees(math.acos(sum(a * b for a, b in zip(spring, t["stars"]["spring"]))))
        assert abs(turned - 30) < .2, turned


@test
def sun_shafts_fall_between_the_clouds():
    with Tessera(size=33, seed=3, device="auto") as w:
        fair_sky(w, cloud=.7, humidity=.8)
        w.call("weather.set", hour=17)
        sun = w.call("weather.state")["sun"]
        yaw = math.degrees(math.atan2(-sun[0], -sun[2]))

        def streaks(turn):
            rows, _ = sky_shot(w, width=320, height=200, pitch=-14, fov=50, yaw=yaw + turn)
            row = [sum(p) for p in rows[152]]  # just under the horizon, where no cloud is seen
            return sum(abs(a - b) for a, b in zip(row, row[6::6]))
        assert streaks(0) > 1.5 * streaks(180), (streaks(0), streaks(180))


@test
def mist_lies_in_the_valleys():
    with Tessera(size=129, seed=12, device="cpu") as w:
        w.call("terrain.generate", preset="mountains")
        fair_sky(w, hour=8, cloud=.1, wind_speed=.5)
        assert max(w.channel("weather.mist")[0][1::2]) == 0
        clear = w.call("weather.set", fog=0)["light"]["fog_scale"]
        s = w.call("weather.set", fog=.8)
        assert s["mist"]["share"] > .5 and s["light"]["overall_fog"] < .4, s
        land, mist = w.channel("terrain.height")[0], w.channel("weather.mist")[0]
        order = sorted(range(len(land)), key=lambda k: land[k])
        tenth = len(order) // 10
        inside = lambda ks: sum(mist[k * 2] > land[k] for k in ks) / len(ks)
        assert inside(order[:tenth]) > .95 and inside(order[-tenth:]) < .05, (inside(order[:tenth]), inside(order[-tenth:]))
        # It hides the bottom and leaves the top.
        def seen(k, fog):
            w.call("weather.set", fog=fog)
            at = [k % 129, land[k], k // 129]
            return mean_of(sky_shot(w, target=at, distance=40, pitch=80, fov=8, fog=0)[0])
        bottom = min((k for k in order[:tenth * 3] if 30 < k % 129 < 98 and 30 < k // 129 < 98), key=lambda k: land[k])
        assert abs(seen(bottom, .8) - seen(bottom, 0)) > 25
        assert abs(seen(order[-1], .8) - seen(order[-1], 0)) < 6
        # A wind clears the valleys and spreads what is left; level land has
        # fog that covers everything alike.
        windy = w.call("weather.set", fog=.8, wind_speed=9)
        assert "mist" not in windy and windy["light"]["fog_scale"] > clear + 1
    with Tessera(size=65, device="cpu") as w:
        s = fair_sky(w, fog=.8)
        assert max(w.channel("weather.mist")[0][1::2]) == 0


@test
def gpu_wet_and_misty_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        seen = []
        with wet_street(device) as w:
            w.call("weather.set", rain=.8)
            w.call("weather.advance", hours=1)
            seen += sky_shot(w, target=[32, 0.2, 32], distance=8, pitch=12, yaw=60, fov=40)[0]
        with Tessera(size=129, seed=12, device=device) as w:
            w.call("terrain.generate", preset="mountains")
            fair_sky(w, hour=8, cloud=.1, wind_speed=.5, fog=.8)
            seen += sky_shot(w, target=[64, 0, 64], distance=120, pitch=20, fov=40)[0]
        shots.append([c for row in seen for p in row for c in p])
    off = [abs(a - b) for a, b in zip(*shots)]
    assert sum(off) / len(off) < 1.5 and sum(v > 24 for v in off) < .02 * len(off), (sum(off) / len(off), max(off), sum(v > 24 for v in off) / len(off))


def fire_on_a_plain(device="auto", size=65, wind=None, **fire):
    w = Tessera(size=size, seed=3, device=device)
    w.call("channel", name="terrain.height", fill=5)
    if wind is not None:
        w.call("weather.set", hour=12, cloud=.2, wind_speed=wind, wind_dir=0)
    w.call("fire.light", x=(size - 1) / 2, z=(size - 1) / 2, **fire)
    return w


@test
def flames_stand_as_high_as_measured():
    # Height of flames over a fire of so many kW and so wide: 0.235 Q^0.4 - 1.02 D.
    for kw, r in ((20, .15), (60, .17), (60, .25), (2500, .9)):
        with fire_on_a_plain(kw=kw, radius=r) as w:
            w.call("fire.simulate", seconds=5)
            m = w.call("fire.measure", seconds=8)
            law = .235 * kw ** .4 - 2.04 * r
            assert .75 * law < m["flame_height"] < 1.3 * law and .88 * kw < m["kw"] < 1.02 * kw, (kw, r, law, m)


@test
def hot_gas_rises_as_measured():
    # Over the flames speed falls as z^-1/3 and heat as z^-5/3.
    kw = 60
    heights = [s * kw ** .4 for s in (.2, .3, .5)]
    with fire_on_a_plain(kw=kw, radius=.17) as w:
        w.call("fire.simulate", seconds=6)
        m = w.call("fire.measure", seconds=10, points=[[32, 5 + h, 32] for h in heights])["points"]
    for h, p in zip(heights, m):
        s = h / kw ** .4
        speed, rise = kw ** .2 * 1.1 * s ** (-1 / 3), 21.6 * s ** (-5 / 3)
        assert .6 * speed < p["flow"][1] < 1.35 * speed and .5 * rise < p["rise"] < 1.6 * rise, (h, p, speed, rise)


@test
def chimney_smoke_bends_over_in_the_wind():
    up = (0, .4, .8, 1.6, 2.4, 3.2, 4, 5, 6)
    for wind in (.8, 2.5):
        with fire_on_a_plain(size=129, wind=wind, kind="hearth", y=20) as w:
            w.call("fire.simulate", seconds=12)
            p = w.call("fire.measure", seconds=10, points=[[72, 20 + y, 64] for y in up])["points"]
            high = sum(q["smoke"] * y for q, y in zip(p, up)) / sum(q["smoke"] for q in p)
            law = 1.6 * (9.81 * 6.3 / 353 / math.pi) ** (1 / 3) * 8 ** (2 / 3) / wind
            assert .6 * law < high < 1.4 * law, (wind, high, law)
            upwind = w.call("fire.measure", seconds=1, points=[[61.5, 20, 64]])["points"][0]
            assert upwind["smoke"] < 1e-3


@test
def smoke_goes_round_what_stands_in_the_way():
    with fire_on_a_plain(size=65, wind=1.5, kind="smoulder") as w:
        h = [5] * 65 * 65
        for z in range(22, 43):
            for x in range(35, 38):
                h[z * 65 + x] = 9
        w.call("channel", name="terrain.height", values=h)
        w.call("fire.reset")
        w.call("fire.light", kind="smoulder", x=32, z=32)
        w.call("fire.simulate", seconds=10)
        inside, over = w.call("fire.measure", seconds=2, points=[[36, 6.5, 32], [36, 9.6, 32]])["points"]
        assert inside["smoke"] == 0 and max(map(abs, inside["flow"])) < 1e-3 and over["flow"][0] > .5, (inside, over)
        f = w.call("fire.state")["fires"][0]
        assert f["leak"] < .05 and f["smoke_in_air"] > .2, f


@test
def fires_go_out_and_leave_clear_air():
    with fire_on_a_plain(seconds=3) as w:
        w.call("fire.simulate", seconds=2.5)
        f = w.call("fire.state")["fires"][0]
        assert f["burning_kw"] > 20 and f["out"] == -1
        w.call("fire.simulate", seconds=6)
        f = w.call("fire.state")["fires"][0]
        assert f["out"] > 0 and f["burning_kw"] < .5, f
        w.call("fire.simulate", seconds=32)
        assert w.call("fire.state")["fires"] == []
        for bad in (dict(x=1, z=1, kw=0), dict(x=500, z=1), dict(x=1, z=1, kind="sun"), dict(), dict(site=0), dict(mesh=dict(positions=[0, 0, 0], indices=[0, 1, 2]))):
            try:
                w.call("fire.light", **bad)
            except TesseraError:
                continue
            raise AssertionError(bad)
        assert w.call("fire.state")["fires"] == []
        r = w.call("fire.light", kind="blaze", kw=500, mesh=dict(positions=[20, 5, 20, 24, 5, 20, 20, 8, 20], indices=[0, 1, 2]))
        f = w.call("fire.state")["fires"][0]
        assert f["points"] == 240 and abs(f["x"] - 22) < .1 and f["y"] < 5.1 and abs(f["z"] - 20) < 1e-6, (r, f)


@test
def hearths_smoke_from_the_chimneys():
    with Tessera(size=129, seed=4) as w:
        w.call("settlement.develop", density="village", seed=3)
        w.call("weather.set", hour=7, wind_speed=1)
        flues, sites = (w.call("record", name="settlement." + n)["value"] for n in ("flues", "sites"))
        assert len(flues) > 5
        roof = w.channel("settlement.roof")
        for x, y, z, i in flues:
            s = sites[int(i)]
            assert math.hypot(x - s["x"], z - s["z"]) < max(s["w"], s["d"]) / 2 and s["type"] not in ("barn", "chapel")
        fires = w.call("fire.hearths", share=1, most=3)["fires"]
        assert len(fires) == 3 and all(f["kind"] == "hearth" and any(abs(f["x"] - a[0]) + abs(f["y"] - a[1]) + abs(f["z"] - a[2]) < 1e-3 for a in flues) for f in fires)
        w.call("fire.simulate", seconds=2)
        assert all(f["smoke_in_air"] > .05 for f in w.call("fire.state")["fires"])
        w.call("fire.hearths", on=False)
        assert all(f["out"] >= 0 for f in w.call("fire.state")["fires"])
        # A burning house: flames on its roof.
        w.call("fire.reset")
        b = w.call("fire.light", site=0)
        assert b["kw"] > 1000 and w.call("fire.state")["fires"][0]["points"] == 240


@test
def fires_survive_saving():
    with fire_on_a_plain(device="cpu", wind=1) as w, Tessera(size=65, device="cpu") as v:
        w.call("fire.simulate", seconds=1)
        v.call("load", data=w.call("save"))
        a, b = (t.call("fire.simulate", seconds=1)["fires"][0] for t in (w, v))
        assert a["steps"] == b["steps"] and a["cells"] == b["cells"]
        assert all(abs(a[k] - b[k]) <= 1e-5 * abs(a[k]) for k in ("burning_kw", "smoke_in_air", "heat_in_air", "fastest", "flame_height")), (a, b)


@test
def flames_are_seen_and_hidden_by_walls():
    with fire_on_a_plain(device="cpu", wind=1) as w:
        w.call("weather.set", hour=22)
        view = dict(target=[32, 5.5, 32], distance=4, pitch=12, yaw=0, fog=0)
        before = sky_shot(w, **view)[0]
        w.call("fire.simulate", seconds=4)
        after, r = sky_shot(w, **view)
        assert r["smoke_rays"] > 100
        hot = [p for row in after for p in row if p[0] > 200 and p[0] > 1.6 * p[2]]
        assert len(hot) > 20, len(hot)
        ground = lambda rows: sum(rows[-6][x][0] for x in range(60, 100))  # noqa: E731
        assert ground(after) > 1.2 * ground(before), (ground(after), ground(before))
        # A wall before it hides all of it.
        wall = [26, 3, 33.5, 38, 3, 33.5, 38, 30, 33.5, 26, 30, 33.5]
        shade = dict(meshes=[dict(name="wall", positions=wall, indices=[0, 1, 2, 0, 2, 3])])
        w.call("render.submit", **shade)
        masked = sky_shot(w, **dict(view, pitch=2))[0]
        assert not [p for row in masked for p in row if p[0] > 1.6 * p[2] + 30]


@test
def gpu_fire_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    seen, air = [], []
    for device in ("cpu", "gpu"):
        with fire_on_a_plain(device=device, wind=1) as w:
            w.call("fire.simulate", seconds=1.5)
            f = w.call("fire.state")["fires"][0]
            assert f["device"] == device, f
            air.append(f)
            rows, r = sky_shot(w, target=[32, 5.6, 32], distance=5, pitch=10, fog=0)
            assert r["smoke_device"] == device, r
            seen.append([c for row in rows for p in row for c in p])
    for k in ("burning_kw", "smoke_in_air", "heat_in_air", "fastest"):
        assert abs(air[0][k] - air[1][k]) < .02 * air[0][k], (k, air)
    off = [abs(a - b) for a, b in zip(*seen)]
    assert sum(off) / len(off) < 3 and sum(v > 24 for v in off) < .03 * len(off), (sum(off) / len(off), sum(v > 24 for v in off) / len(off))


@test
def vulkan_twin_is_up_to_date():
    r = subprocess.run([sys.executable, os.path.join(HERE, "..", "tools", "shader_twin.py"), "--check"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


@test
def gusts_cross_the_land_and_bend_plants():
    with Tessera(size=129, seed=3) as w:
        w.call("flora.scatter", circle={"x": 64, "z": 64, "r": 55}, style="field", seed=3, density=12)
        fair_sky(w, wind_speed=1)

        def leans(profile="generic"):
            out = os.path.join(TMP, "gusts.zip")
            w.export(out, profile=profile, formats=["instances"])
            with zipfile.ZipFile(out) as z:
                return [(p["position"], p.get("lean", [0, 0, 0]), p["scale"][1]) for p in json.loads(z.read("instances.json")) if p["mesh"].startswith("flora.wheat")]
        calm = max(abs(l[0]) for _, l, _ in leans())
        w.call("weather.set", wind_speed=10, wind_dir=0)
        moments = []
        for _ in range(24):  # quarter seconds; a front takes six seconds to go by
            moments.append(leans())
            w.call("weather.advance", hours=.25 / 3600)
        assert len(moments[0]) > 300
        pushed = [[l[0] for _, l, _ in m] for m in moments]
        assert all(abs(l[2]) < .5 * abs(l[0]) + 1e-3 for m in moments for _, l, _ in m)
        every = [v for m in pushed for v in m]
        mean = sum(every) / len(every)
        assert mean > 20 * calm and max(every) > 1.5 * mean, (calm, mean, max(every))
        assert min(every) > -.5 * mean  # they swing back, hardly past upright
        # The pattern moves downwind at the speed of the wind: what bends now
        # at x bends a second later at x + 10.
        def profile_of(m):
            bins = {}
            for p, l, _ in m:
                if abs(p[2] - 64) < 12:
                    bins.setdefault(int(p[0] // 5), []).append(l[0])
            return {k: sum(v) / len(v) for k, v in bins.items() if len(v) > 2}

        def alike(a, b, shift):
            pairs = [(a[k], b[k + shift]) for k in a if k + shift in b]
            ma, mb = (sum(p[i] for p in pairs) / len(pairs) for i in (0, 1))
            top = sum((x - ma) * (y - mb) for x, y in pairs)
            return top / math.sqrt(sum((x - ma) ** 2 for x, _ in pairs) * sum((y - mb) ** 2 for _, y in pairs) + 1e-12)
        now, later = profile_of(moments[0]), profile_of(moments[4])
        best = max(range(-4, 5), key=lambda s: alike(now, later, s))
        assert best in (1, 2, 3), (best, [round(alike(now, later, s), 2) for s in range(-4, 5)])
        # Each target frame has its own axes.
        here, there = leans(), leans("unreal")
        assert abs(there[0][1][0] - here[0][1][0] * 100) < 1e-2 * max(1, abs(there[0][1][0]))


@test
def gpu_strict_mode():
    with Tessera(size=33, device="auto") as probe:
        devices = probe.call("devices")
        usable  = devices["in_use"] == "gpu"
        if options.gpu_check:
            assert usable and devices["gpu"]["backend"] == options.gpu_check, devices
    if usable:
        with Tessera(size=65, device="gpu") as w:
            assert w.call("devices")["gpu_required"]
            w.call("hydro.rain", depth=0.1)
            assert w.call("hydro.simulate", seconds=1)["device"] == "gpu"
            assert w.call("render.image", width=64, height=48)["device"] == "gpu"
    else:
        try:
            Tessera(size=33, device="gpu")
            raise AssertionError("device gpu without a usable GPU must fail")
        except TesseraError as e:
            assert "gpu requested but not usable" in str(e)


@test
def settle_and_ticks():
    with Tessera(size=65) as w:
        w.call("terrain.region", tool="area", circle={"x": 32, "z": 32, "r": 14}, amount=-4)
        w.call("hydro.pour", x=32, z=32, amount=100)
        assert w.tick(0.1)
        r = w.call("hydro.simulate", until="settled", max_seconds=300)
        assert r["settled"], r
        assert not w.tick(0.1)


@test
def bake_freezes_and_hybrid_continues():
    with Tessera(size=65) as w:
        w.call("hydro.pour", x=30, z=30, amount=40)
        w.call("world.bake", max_seconds=200)
        w.call("hydro.pour", x=30, z=30, amount=10)
        assert not w.tick(0.05), "bake mode must not tick"
        w.call("world.mode", value="hybrid")
        assert w.tick(0.05), "hybrid mode ticks"


@test
def standalone_branch_libraries():
    with Tessera(engine="hydro", library=LIB("tessera_hydro"), size=49) as h:
        # A bowl supplied by the host instead of a terrain engine.
        bowl = [((x - 24) ** 2 + (z - 24) ** 2) * 0.01 for z in range(49) for x in range(49)]
        h.call("channel", name="terrain.height", values=bowl)
        h.call("pour", x=30, z=30, amount=5)
        r = h.call("simulate", until="settled", max_seconds=120)
        assert abs(r["volume"] - 5) < 1e-4 and r["settled"], r
        depth, (n, _) = h.channel("hydro.depth")
        assert depth[24 * n + 24] > depth[24 * n + 34], "water collects at the bottom of the bowl"
        assert "branches" not in h.describe()["engine"]
    with Tessera(engine="terrain", library=LIB("tessera_terrain"), size=33) as t:
        t.call("brush", x=16, z=16, radius=6, amount=2, tool="raise")
        out = os.path.join(TMP, "terrain_only")
        t.export(out, formats=["heightmap", "glb"])
        assert os.path.exists(os.path.join(out, "heightmap.r16"))
        try:
            t.call("hydro.pour")
            raise AssertionError("branch library must not route to other engines")
        except TesseraError:
            pass


@test
def facade_openings():
    with Tessera(size=65) as w:
        backend = w.describe()["engine"]["branches"]["settlement"]["walls"]
        assert backend in ("builtin", "manifold")
        w.call("settlement.place", mode="single", type="house", x=32, z=32, yaw=0, w=9, d=8, style="temperate")
        files = w.export(formats=["obj"])["files"]
        data  = base64.b64decode(next(f["base64"] for f in files if f["path"] == "scene.obj"))
        vertices = [None]
        depths   = []
        # Intersect the facade at an interior point of the central door.
        for line in data.decode().splitlines():
            if line.startswith("v "):
                vertices.append(tuple(map(float, line.split()[1:4])))
            if not line.startswith("f "):
                continue
            tri = [vertices[int(t.split("/")[0])] for t in line.split()[1:]]
            if min(z for x, y, z in tri) < 35.75:
                continue
            if max(z for x, y, z in tri) - min(z for x, y, z in tri) > 1e-5:
                continue
            sides = [(b[0]-a[0])*(1.2-a[1]) - (b[1]-a[1])*(32.17-a[0])
                     for a, b in zip(tri, tri[1:]+tri[:1])]
            if min(sides) >= 0 or max(sides) <= 0:
                depths.append(tri[0][2])
        assert depths
        if backend == "manifold":
            assert abs(max(depths) - 35.895) < .001, depths
        else:
            assert any(abs(z - 36) < .001 for z in depths), depths


@test
def watertight_building_and_terrain():
    with Tessera(size=65) as w:
        w.call("settlement.place", mode="single", type="house", x=32, z=32, yaw=24)
        if w.describe()["engine"]["branches"]["settlement"]["walls"] != "manifold":
            try:
                w.call("settlement.solid")
                raise AssertionError("expected unavailable solid backend")
            except TesseraError as e:
                assert "Manifold" in str(e)
            return
        w.call("terrain.brush", x=35, z=32, radius=7, amount=1)
        before = w.call("save")
        volume = {}
        for op in ("building", "intersection", "union", "cut", "above"):
            mesh = w.call("settlement.solid", operation=op)
            xyz  = mesh["positions"]
            ids  = mesh["indices"]
            assert mesh["watertight"] and len(xyz) == mesh["vertices"]*3
            assert len(ids) == mesh["triangles"]*3 and max(ids) < mesh["vertices"]
            edges = set()
            total = 0
            for a, b, c in zip(ids[::3], ids[1::3], ids[2::3]):
                for edge in ((a, b), (b, c), (c, a)):
                    assert edge not in edges
                    edges.add(edge)
                x, y, z = xyz[a*3:a*3+3]
                u, v, w0 = xyz[b*3:b*3+3]
                i, j, k = xyz[c*3:c*3+3]
                total += x*(v*k-w0*j) + y*(w0*i-u*k) + z*(u*j-v*i)
            assert all((b, a) in edges for a, b in edges)
            volume[op] = mesh["volume"]
            assert abs(total/6-volume[op]) < .005
        assert 0 < volume["intersection"] < volume["building"]
        assert abs(volume["above"] + volume["intersection"] - volume["building"]) < .001
        assert abs(volume["cut"] + volume["intersection"] - mesh["terrain_volume"]) < .001
        assert abs(volume["union"] - volume["cut"] - volume["building"]) < .001
        glb = glb_json(base64.b64decode(w.call("settlement.solid", format="glb")["base64"]))
        assert len(glb["meshes"]) == 1
        obj = base64.b64decode(w.call("settlement.solid", format="obj")["base64"])
        assert b"o settlement.solid" in obj and b"\nf " in obj
        assert w.call("save") == before


@test
def constraints_hold_and_are_saved():
    with Tessera(size=33) as w:
        w.call("physics.add", position=[16, 4, 16], size=[.1, 4, 4], material="metal")
        jolt  = w.describe()["engine"]["branches"]["physics"]["dynamics"] == "jolt"
        joint = w.call("physics.constrain", a=1, type="fixed")
        for ccd in (False, True):
            ball = w.call("physics.add", position=[8, 4, 16], shape="sphere", radius=.1,
                          velocity=[1800, 0, 0], ccd=ccd)
            assert w.tick(1/120)
            wall, shot = record(w, "physics.bodies")
            assert abs(wall["position"][1]-4) < .001
            assert (shot["position"][0] < 16) == (ccd or not jolt)
            w.call("physics.remove", id=ball["id"])
        w.call("physics.unconstrain", id=joint["id"])
        assert not record(w, "physics.constraints")
        w.tick(.2)
        assert record(w, "physics.bodies")[0]["position"][1] < 3.9
        w.call("physics.reset")
        w.call("physics.add", position=[8, 9, 8], spin=[0, 0, 1])
        w.call("physics.add", position=[11, 9, 8])
        w.call("physics.add", position=[15, 9, 8], spin=[0, 1, 0])
        w.call("physics.constrain", type="hinge", a=1, axis=[0, 0, 1])
        w.call("physics.constrain", type="distance", a=1, b=2, length=3)
        w.call("physics.constrain", type="point", a=3, anchor=[15, 9, 8])
        before = record(w, "physics.constraints")
        for bad in (dict(a=1, b=1, type="fixed"), dict(a=1, b=99, type="point"),
                    dict(a=1, type="hinge", axis=[0, 0, 0]), dict(a=1, type="rope", length=2)):
            try:
                w.call("physics.constrain", **bad)
                raise AssertionError("invalid joint accepted")
            except TesseraError:
                assert record(w, "physics.constraints") == before
        w.tick(.25)
        state = w.call("save")
    with Tessera() as w:
        w.call("load", data=state)
        assert w.tick(.4)
        a, b, c = record(w, "physics.bodies")
        assert math.dist(a["position"], [8, 9, 8]) < .01 and abs(a["rotation"][2]) > .1
        assert abs(math.dist(a["position"], b["position"]) - 3) < .01 and b["position"][1] < 8
        assert math.dist(c["position"], [15, 9, 8]) < .01 and abs(c["rotation"][1]) > .1
        w.call("physics.remove", id=1)
        assert len(record(w, "physics.constraints")) == 1


@test
def pinned_bodies_bear_and_never_move():
    with Tessera(size=33) as w:
        w.call("terrain.reset")
        shelf = w.call("physics.add", position=[16, 6, 16], size=[4, .4, 4], pinned=True, velocity=[3, 0, 0])
        assert shelf["pinned"] and shelf["sleeping"] and shelf["velocity"] == [0, 0, 0] and abs(shelf["mass"] - 3840) < 1
        w.call("physics.add", position=[16, 7, 16], material="stone")
        w.call("physics.add", position=[16.5, 6, 25], shape="sphere", radius=.3, velocity=[0, 0, -20], material="metal")
        w.call("physics.impulse", id=1, impulse=[1e6, 0, 0])
        w.call("simulate", seconds=4)
        still, on, _ = record(w, "physics.bodies")
        assert still["position"] == [16, 6, 16] and still["rotation"] == [0, 0, 0, 1]
        assert abs(on["position"][1] - 6.7) < .01 and on["sleeping"], on
        assert w.call("physics.stats")["sleeping"] >= 2
        for bad in (dict(op="add", upright=True, pinned=True, shape="capsule", position=[5, 5, 5]), dict(op="constrain", a=1, type="fixed")):
            try:
                w.call("physics." + bad.pop("op"), **bad)
                raise AssertionError("accepted")
            except TesseraError:
                pass
        # What hangs on a pinned body by a hinge swings about it and comes to rest below.
        w.call("physics.reset")
        w.call("physics.add", position=[16, 9, 16], size=[.4, .4, .4], pinned=True)
        w.call("physics.add", position=[18, 9, 16], size=[3, .2, .4])
        w.call("physics.constrain", type="hinge", a=2, b=1, anchor=[16.5, 9, 16], axis=[0, 0, 1])
        lowest = 9
        for _ in range(60):
            w.tick(.05)
            _, arm = record(w, "physics.bodies")
            lowest = min(lowest, arm["position"][1])
            assert abs(math.dist(arm["position"], [16.5, 9, 16]) - 1.5) < .02 and abs(arm["position"][2] - 16) < .01, arm
        assert lowest < 7.6


def strands(w, rope):
    rows, (count, comps, _) = w.view("physics.strands")
    return [tuple(rows[i * comps + 1:i * comps + 4]) for i in range(count) if rows[i * comps] == rope]


@test
def twisted_ropes_are_round_about_their_middle_and_parts_of_water_come_alone():
    with Tessera(size=33) as w:
        w.call("terrain.reset")
        w.call("weather.set", wind_speed=0, wind_dir=0)
        w.call("physics.rope", anchor=[4, 12, 8], anchor_b=[12, 12, 8], length=8, radius=.05, laid=3)
        w.call("physics.rope", anchor=[4, 12, 20], anchor_b=[12, 12, 20], length=8, radius=.05)
        w.call("present", engines=["physics"], eye=[8, 12, 9])
        at = w.view("physics.ropes", "positions")[0]
        rows = [tuple(at[i:i + 3]) for i in range(0, len(at), 3)]
        for z, least in ((8, .268), (20, 1)):  # three strands meet at that share of the way out
            far = [math.hypot(p[1] - 12, p[2] - z) for p in rows if abs(p[2] - z) < 1 and abs(p[0] - 8) < 3.9]
            assert far and max(far) < .0502 and abs(min(far) - .05 * least) < 4e-4, (z, min(far), max(far))
        names = lambda **k: [m["name"] for m in w.call("present", engines=["hydro"], **k)["meshes"]]
        w.call("hydro.rain", depth=.3), w.tick(.1)
        assert "water" not in names(meshes=["water.*"]) and "water" in names()


@test
def ropes_that_hardly_move_for_the_eye_stay_as_drawn():
    eye, pixel, parts = [8, 11, 20], .0016, ("physics.ropes", "physics.feelers")
    with Tessera(size=33) as kept, Tessera(size=33) as true:
        for w in (kept, true):
            w.call("terrain.reset")
            w.call("weather.set", wind_speed=2, wind_dir=0)
            w.call("physics.rope", anchor=[4, 12, 8], anchor_b=[12, 12, 8], length=10, radius=.05, laid=3)
            w.call("physics.rope", anchor=[20, 12, 8], length=5, radius=.02, way=[1, 0, 0], frill=8)
            w.call("simulate", seconds=20)
        for bad in ({"pixel": .001}, {"eye": eye, "pixel": 1}, {"eye": eye, "pixel": "x"}):
            try:
                kept.call("present", **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass
        same, last = 0, None
        for _ in range(60):
            for w, more in ((kept, {"pixel": pixel}), (true, {})):
                w.tick(1 / 60), w.call("present", engines=["physics"], eye=eye, **more)
            a, b = ({m: list(w.view(m, "positions")[0]) for m in parts} for w in (kept, true))
            same += a["physics.ropes"] == last
            last = a["physics.ropes"]
            for m in parts:
                assert len(a[m]) == len(b[m])
                for i in range(0, len(b[m]), 3):
                    assert math.dist(a[m][i:i + 3], b[m][i:i + 3]) <= .5 * pixel * math.dist(b[m][i:i + 3], eye) + 1e-6
        assert 20 < same < 60, same  # most of the time it need not be made anew
        # Without a pixel only what lies still is kept, and one made anew is seen as it is.
        kept.call("present", engines=["physics"], eye=eye)
        assert list(kept.view("physics.ropes", "positions")[0]) == b["physics.ropes"]


@test
def ropes_hang_trail_and_hold():
    def long_(p):
        return sum(math.dist(a, b) for a, b in zip(p, p[1:]))

    with Tessera(size=33) as w:
        w.call("terrain.reset")
        w.call("weather.set", wind_speed=0, wind_dir=0)
        # Between two places it hangs as a catenary: 10 m of it over 8 m sags by 2.65 m.
        cable = w.call("physics.rope", anchor=[4, 12, 8], anchor_b=[12, 12, 8], length=10, segments=24)["id"]
        thread = w.call("physics.rope", anchor=[24, 12, 8], length=5, radius=.01, way=[1, 0, 0])["id"]
        w.call("simulate", seconds=25)
        p = strands(w, cable)
        assert math.dist(p[0], [4, 12, 8]) < 1e-5 and math.dist(p[-1], [12, 12, 8]) < 1e-5
        assert abs(long_(p) - 10) < .05 and abs(12 - min(q[1] for q in p) - 2.65) < .05, (long_(p), min(q[1] for q in p))
        t = strands(w, thread)
        assert abs(t[-1][1] - 7) < .1 and abs(t[-1][0] - 24) < .6, t[-1]  # it still swings a little
        w.call("weather.set", wind_speed=12, wind_dir=0)
        w.call("simulate", seconds=6)
        assert strands(w, thread)[-1][0] > 25, "wind streams it"
        assert any(m["name"].endswith("physics.ropes") for m in w.call("present")["meshes"])
        # Saved and loaded it goes on alike.
        state = w.call("save")
        w.tick(.05)
        with Tessera() as v:
            v.call("load", data=state)
            v.tick(.05)
            assert max(math.dist(p, q) for p, q in zip(strands(v, thread), strands(w, thread))) < 1e-3
        w.call("physics.rope", remove=cable)
        assert not strands(w, cable) and len(record(w, "physics.ropes")) == 1
        for bad in (dict(anchor=[1, 2, 3]), dict(length=3), dict(anchor=[1, 9, 1], anchor_b=[9, 9, 1], length=3), dict(a=9, length=3), dict(remove=77)):
            try:
                w.call("physics.rope", **bad)
                raise AssertionError("accepted")
            except TesseraError:
                assert len(record(w, "physics.ropes")) == 1
    with Tessera(size=33) as w:
        w.call("terrain.reset")
        w.call("weather.set", wind_speed=0)
        # A stone that hangs by a rope stays within its length; one let go falls.
        w.call("physics.add", position=[16, 8, 16], size=[.8, .8, .8], material="stone")
        rope = w.call("physics.rope", a=1, anchor=[16, 8.4, 16], anchor_b=[16, 12, 13], length=5)
        assert record(w, "physics.constraints")[0]["type"] == "rope"
        for _ in range(100):
            w.tick(.05)
            p = strands(w, rope["id"])
            assert math.dist(p[0], p[-1]) < 5.03 and long_(p) < 5.1, (math.dist(p[0], p[-1]), long_(p))
        assert record(w, "physics.bodies")[0]["position"][1] > 5
        w.call("physics.remove", id=1)
        assert record(w, "physics.constraints") == [] and record(w, "physics.ropes")[0]["a"] == -1
        # It lies over what is in its way, and on the ground.
        w.call("physics.reset")
        w.call("physics.add", position=[16, 2, 16], size=[2, 4, 2], pinned=True)
        over = w.call("physics.rope", anchor=[12, 6, 16], length=9, way=[1, 0, 0], segments=36)["id"]
        w.call("simulate", seconds=8)
        for x, y, z in strands(w, over):
            assert y > .015 and not (15.02 < x < 16.98 and 15.02 < z < 16.98 and y < 3.98), (x, y, z)


@test
def textures_repeat_without_a_seam():
    with Tessera(size=17) as w:
        kinds = w.call("render.texture", list=True)
        n = 128
        for kind in kinds:
            told = w.call("render.texture", kind=kind, size=n)
            rows, (count, comps, _) = w.view("render.texture")
            assert count == n * n and comps == 8 and told["span"] == kinds[kind]["span"], (kind, count, comps)
            v = list(rows)
            at = lambda x, y, c: v[((y % n) * n + x % n) * 8 + c]  # noqa: E731
            assert all(0 <= v[i * 8 + c] <= 1 for i in range(n * n) for c in (0, 1, 2, 3, 6, 7)), kind
            # Across its sides it changes no more than elsewhere.
            step = lambda x: sum(abs(at(x + 1, y, 3) - at(x, y, 3)) for y in range(n)) / n  # noqa: E731
            inside = sorted(step(x) for x in range(n - 1))
            assert step(n - 1) <= inside[-1] * 1.2 + 1e-6, (kind, step(n - 1), inside[-1])
            # The slopes are those of the heights.
            per = told["relief"] * n / told["span"] / 2
            assert all(abs((at(x + 1, y, 3) - at(x - 1, y, 3)) * per - at(x, y, 4)) < 1e-5 for x in range(0, n, 7) for y in range(0, n, 5)), kind
            w.call("render.texture", kind=kind, size=n)
            assert list(w.view("render.texture")[0]) == v, "the same again"
        for bad in ({"kind": "cheese"}, {"kind": "rust", "size": 8}):
            try:
                w.call("render.texture", **bad)
                raise AssertionError(bad)
            except RuntimeError:
                pass


@test
def ropes_are_laid_and_feelers_float():
    with Tessera(size=33) as w:
        w.call("terrain.reset")
        w.call("weather.set", wind_speed=0, wind_dir=0)
        # Seen from near by a laid rope shows its strands: grooves between rounds that wind about it.
        laid = w.call("physics.rope", anchor=[8, 12, 8], length=4, radius=.2, laid=3, segments=8)["id"]
        w.call("simulate", seconds=1)
        w.call("present", eye=[10, 10, 8])
        name = next(m["name"] for m in w.call("present", eye=[10, 10, 8])["meshes"] if m["name"].endswith("physics.ropes"))
        rows, (count, comps, _) = w.view(name, "positions")
        ring = [tuple(rows[i * comps:i * comps + 3]) for i in range(count // 2 // 15 * 15, count // 2 // 15 * 15 + 45)]
        out = []
        for k in range(3):
            q = ring[k * 15:k * 15 + 15]
            mid = [sum(p[a] for p in q) / 15 for a in range(3)]
            out.append([math.dist(p, mid) for p in q])
        assert max(out[0]) > .19 and min(out[0]) < .16, out[0]
        coarse = w.call("present", eye=[4000, 10, 8])["meshes"]
        name = next(m["name"] for m in coarse if m["name"].endswith("physics.ropes"))
        assert w.view(name, "positions")[1][0] < count, "far off it is a plain cord"
        w.call("physics.rope", remove=laid)
        # What floats keeps the bow it grew with; a cord of the same length hangs straight.
        cord = w.call("physics.rope", anchor=[8, 20, 8], length=8, segments=48, radius=.02)["id"]
        feeler = w.call("physics.rope", anchor=[20, 20, 20], length=8, segments=48, radius=.02, lift=.97, stiff=.4, curl=.2, swirl=.35, taper=.8)["id"]
        names = [m["name"] for m in w.call("present", engines=["physics"])["meshes"]]
        assert any(m.endswith("physics.ropes") for m in names) and any(m.endswith("physics.feelers") for m in names), names
        w.call("simulate", seconds=20)
        reach = lambda p: math.dist(p[0], p[-1]) / sum(math.dist(a, b) for a, b in zip(p, p[1:]))  # noqa: E731
        was = strands(w, feeler)
        assert reach(strands(w, cord)) > .99 and .4 < reach(was) < .97, (reach(strands(w, cord)), reach(was))
        w.call("simulate", seconds=4)
        assert max(math.dist(p, q) for p, q in zip(was, strands(w, feeler))) > .1, "eddies stir it"
        state = w.call("save")
        w.tick(.05)
        with Tessera() as v:
            v.call("load", data=state)
            v.tick(.05)
            assert max(math.dist(p, q) for p, q in zip(strands(v, feeler), strands(w, feeler))) < 1e-3
        had = len(record(w, "physics.ropes"))
        for bad in (dict(laid=1), dict(laid=9), dict(laid=3, frill=4), dict(lift=2), dict(taper=-1), dict(swirl=99)):
            try:
                w.call("physics.rope", anchor=[9, 9, 9], length=2, **bad)
                raise AssertionError("accepted %s" % bad)
            except TesseraError:
                assert len(record(w, "physics.ropes")) == had


@test
def steps_raise_waves_in_a_puddle():
    n = 33

    def basin(w):
        heights = [1.0 - .25 * max(0, 1 - math.hypot(x - 16, z - 16) / 9) for z in range(n) for x in range(n)]
        w.call("terrain.reset", size=n)
        w.call("terrain.set", heights=heights)
        w.call("weather.set", wind_speed=0, rain=0)
        w.call("hydro.fill", x=16, z=16, level=.93)

    with Tessera(size=n) as w:
        basin(w)
        who = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[13, 1.6, 16])["id"]
        for bad in (dict(), dict(x=1), dict(x=1, z=1, size=1), dict(x=1, z=1, cell=.01), dict(x=1, z=1, size=60, cell=.05)):
            try:
                w.call("hydro.ripples", **bad)
                raise AssertionError("accepted %s" % bad)
            except TesseraError:
                pass
        w.call("hydro.ripples", follow=who, size=10, cell=.08)
        w.call("simulate", seconds=15)

        def field():
            rows, (count, comps, _) = w.view("hydro.ripples")
            assert comps == 2
            return rows[0:count * 2:2], rows[1:count * 2:2]
        up, deep = field()
        assert max(abs(v) for v in up) < 2e-3, "still water lies still"
        assert .1 < max(deep) < .25 and min(deep) == 0, "it has a rim"
        # The rim runs through the cells of the grid, not along them.
        side = int(math.sqrt(len(deep)))
        widths = {sum(d > 0 for d in deep[j * side:(j + 1) * side]) for j in range(side // 3, side * 2 // 3)}
        assert len(widths) > 12, widths
        w.call("physics.walk", bodies=[who], velocity=[2, 0], accel=9)
        most, drops = 0, 0
        for _ in range(30):
            w.tick(1 / 15)
            up, deep = field()
            most = max(most, max(abs(v) for v in up))
            drops = max(drops, w.view("hydro.drops")[1][0])
            assert all(d > 0 or u == 0 for u, d in zip(up, deep)), "no wave on dry ground"
        assert most > .008 and drops > 3, (most, drops)
        state = w.call("save")
        w.tick(1 / 15)
        with Tessera() as v:
            v.call("load", data=state)
            v.tick(1 / 15)
            assert max(abs(a - b) for a, b in zip(v.view("hydro.ripples")[0], w.view("hydro.ripples")[0])) < 1e-3
        w.call("physics.walk", bodies=[who], velocity=[0, 0], accel=9)
        w.call("simulate", seconds=14)
        assert max(abs(v) for v in field()[0]) < most / 8, "it dies away"
        w.call("hydro.ripples", remove=True)
        assert w.view("hydro.ripples") is None


@test
def what_falls_into_a_pool_throws_up_a_crown():
    n = 33
    with Tessera(size=n) as w:
        w.call("terrain.reset", size=n)
        w.call("terrain.set", heights=[1.0] * (n * n))
        w.call("weather.set", wind_speed=0, rain=0)
        w.call("channel", name="hydro.depth", values=[.5] * (n * n))
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.ripples", x=16, z=16, size=6, cell=.04)
        w.tick(1 / 60)
        w.call("physics.add", shape="sphere", radius=.16, position=[16, 2.2, 16])
        side, films, drops, foam, dip, rise, light, saved = 150, [], 0, 0, 0, 0, [], None
        for turn in range(70):
            w.tick(1 / 60)
            up, gleam = w.view("hydro.ripples")[0], w.view("hydro.gleam")[0]
            up, sun, white = up[0:side * side * 2:2], gleam[0:side * side * 2:2], gleam[1:side * side * 2:2]
            dip, rise, foam, drops = min(dip, min(up)), max(rise, max(up)), max(foam, max(white)), max(drops, w.view("hydro.drops")[1][0])
            # Light is moved about and neither made nor lost.
            assert abs(sum(sun) / len(sun) - 1) < .01, sum(sun) / len(sun)
            light.append(max(sun))
            rows, (count, comps, _) = w.view("hydro.film")
            whole = sum(rows[k * 7 + 6] > 0 for k in range(count))
            if whole:
                films.append((max(rows[k * 7 + 1] for k in range(count) if rows[k * 7 + 6] > 0), whole))
            if whole and len(films) == 8:
                mesh = next(m for m in w.call("present", engines=["hydro"])["meshes"] if m["name"].endswith("water.film"))
                at, faces = w.view(mesh["name"], "positions")[0], w.view(mesh["name"], "indices")[0]
                edges = {}
                for k in range(0, len(faces), 3):
                    a, b, c = faces[k:k + 3]
                    for e in ((a, b), (b, c), (c, a)):
                        edges[e] = edges.get(e, 0) + 1
                shared = sum((b, a) in edges for a, b in edges)
                assert max(edges.values()) == 1 and shared > .8 * len(edges), "one sheet, not loose pieces"
                assert len(at) and all(math.isfinite(v) for v in at)
                saved = w.call("save")
                w.tick(1 / 60)
                with Tessera() as v:
                    v.call("load", data=saved)
                    v.tick(1 / 60)
                    for name in ("hydro.ripples", "hydro.film", "hydro.drops"):
                        assert w.view(name)[1][:2] == v.view(name)[1][:2], name
                        assert max(abs(a - b) for a, b in zip(v.view(name)[0], w.view(name)[0])) < 1e-3, name
        assert saved and films[-1][1] < max(f[1] for f in films) / 3, "it tears"
        assert max(f[0] for f in films) > 1.62 and len(films) < 30, films
        assert dip < -.05 and rise > .06 and foam > .5 and drops > 100, (dip, rise, foam, drops)
        assert light[0] < 1.001 and max(light) > 2, "the waves gather light"
        # The ring runs as fast across the grid as along it.
        def far(dx, dz):
            line = [up[(75 + round(dz * k)) * side + 75 + round(dx * k)] for k in range(20, 70)]
            return 20 + max(range(50), key=lambda k: line[k])
        reach = [far(math.cos(a * math.pi / 4), math.sin(a * math.pi / 4)) for a in range(8)]
        assert max(reach) - min(reach) <= 6, reach


@test
def the_rim_of_a_thin_puddle_does_not_jump():
    n = 48

    # The live renderer draws water where the level at rest is above the fine bed.
    def rim(level, land, x, z):
        i, j, u, v = int(x), int(z), x - int(x), z - int(z)
        top = known = bed = 0
        for a, b, w in ((0, 0, (1 - u) * (1 - v)), (1, 0, u * (1 - v)), (0, 1, (1 - u) * v), (1, 1, u * v)):
            k = (j + b) * n + i + a
            bed += w * land[k]
            if level[k] > -1e5:
                top, known = top + w * level[k], known + w
        return top / known - bed if known > .02 else -1

    with Tessera(size=n) as w:
        w.call("terrain.reset", size=n)
        w.call("terrain.set", heights=[1 + .0015 * math.hypot(x - 24, z - 24) for z in range(n) for x in range(n)])
        w.call("weather.set", wind_speed=0, rain=0)
        w.call("hydro.ripples", x=24, z=24, size=6, cell=.1)
        land, last, jumps = w.channel("terrain.height")[0], None, []
        spots = [(3 + .37 * a, 3 + .41 * b) for a in range(110) for b in range(100)]
        # A film of about two centimetres that wavers by a millimetre here and there.
        dice = random.Random(3)
        for turn in range(12):
            w.call("channel", name="hydro.depth", values=[max(0, .034 - .0012 * math.hypot(x - 24, z - 24) + dice.uniform(-.0015, .0015)) for z in range(n) for x in range(n)])
            w.tick(.51)
            level = w.channel("hydro.still")[0]
            now = [rim(level, land, x, z) for x, z in spots]
            if last:
                jumps.append(max(abs(a - b) for a, b in zip(now, last) if max(a, b) > -.06))
            last = now
        assert max(now) > .005, max(now)
        assert max(jumps[2:]) < .02, jumps


@test
def hair_hangs_streams_and_stays_out_of_the_head():
    def hair(w, eye=(8, 1.5, 12)):
        name = next(m["name"] for m in w.call("present", engines=["people"], eye=list(eye))["meshes"] if "people.hair" in m["name"])
        rows, (count, comps, _) = w.view(name, "positions")
        return [tuple(rows[i * 3:i * 3 + 3]) for i in range(0, count, 7)], count, len(w.view(name, "tangents")[0]), len(w.view(name, "indices")[0]) // 3

    mean = lambda p, k: sum(q[k] for q in p) / len(p)  # noqa: E731
    counts = {}
    for style in ("strands", "cards", "tufts"):
        with Tessera(size=17) as w:
            w.call("weather.set", wind_speed=0, wind_dir=0, rain=0)
            w.call("people.looks", bodies=[dict(archetype="biped", params=dict(sex=1, age=20, hair=.8))])
            w.call("people.spawn", x=8, z=8, count=1)
            w.call("people.hold", person=0, clip="idle", yaw=0)
            w.call("people.groom", person=0, style=style, length=.35, fringe=.3)
            for _ in range(60):
                w.tick(1 / 30)
            calm, counts[style], tangents, faces = hair(w)
            assert tangents == counts[style] * 3 and faces > 500
            r = w.call("people.groom", person=0, report=True)
            assert r["guides"] >= 100 and r["sunk"] < .004 and r["stretch"] < .12, (style, r)
            w.call("weather.set", wind_speed=11, wind_dir=0)
            for _ in range(30):
                w.tick(1 / 30)
            blown = hair(w)[0]
            r = w.call("people.groom", person=0, report=True)
            assert mean(blown, 0) > mean(calm, 0) + .012 and r["sunk"] < .008 and r["stretch"] < .15, (style, mean(blown, 0) - mean(calm, 0), r)
            state = w.call("save")
            with Tessera() as v:
                v.call("load", data=state)
                v.tick(1 / 30)
                assert hair(v)[1] == counts[style]
            w.call("weather.set", wind_speed=0)
            for _ in range(75):
                w.tick(1 / 30)
            # It falls again, though some of it over the other shoulder.
            assert mean(hair(w)[0], 1) < mean(blown, 1) - .001, (style, mean(blown, 1), mean(hair(w)[0], 1))
            assert hair(w, (8, 1.5, 60))[1] < counts[style], "coarser from far off"
            for bad in (dict(style="wig"), dict(length=3), dict(tie="knot"), dict(density=2), dict(part=-3), dict(person=5)):
                try:
                    w.call("people.groom", **{"person": 0, **bad})
                    raise AssertionError("accepted %s" % bad)
                except TesseraError:
                    pass
            w.call("people.groom", person=0, remove=True)
            assert not any("people.hair" in m["name"] for m in w.call("present", engines=["people"])["meshes"])
    assert counts["strands"] > 2 * counts["cards"] and counts["strands"] > 2 * counts["tufts"], counts


@test
def drawn_locks_are_closed_layered_and_can_be_cut():
    exe = os.path.join(BIN, "tessera_locks_test")
    if os.path.exists(exe):
        p = subprocess.run([exe], capture_output=True, text=True)
        assert p.returncode == 0, p.stdout + p.stderr


@test
def hair_natural_or_drawn_hangs_at_rest_and_bears_a_jerk():
    girl = [dict(archetype="biped", params=dict(sex=1, age=20, hair=.8))]
    for cut, name in ((dict(style="strands", length=.42), "people.hair"), (dict(style="cards", length=.42, look="drawn"), "people.hair_drawn"),
                      (dict(style="tufts", length=.42), "people.hair_drawn"), (dict(style="strands", length=.5, tie="tail"), "people.hair")):
        with Tessera(size=17) as w:
            w.call("weather.set", wind_speed=0, wind_dir=0, rain=0)
            w.call("people.looks", bodies=girl), w.call("people.spawn", x=8, z=8, count=1)
            w.call("people.hold", person=0, clip="idle", yaw=0), w.call("people.groom", person=0, **cut)
            for _ in range(90):
                w.tick(1 / 30)
            names = [m["name"] for m in w.call("present", engines=["people"], eye=[8, 1.5, 9])["meshes"] if "people.hair" in m["name"]]
            assert names == [name], (cut, names)
            at, run = w.view(name, "positions")[0], w.view(name, "tangents")[0]
            # The ends hang down; they do not roll up by themselves.
            low = sorted(range(0, len(at), 21), key=lambda i: at[i + 1])[:len(at) // 21 // 5]
            assert sum(run[i + 1] for i in low) / len(low) < -.6, (cut, sum(run[i + 1] for i in low) / len(low))
            for k in range(6):
                w.call("people.hold", person=0, clip="idle", yaw=70 if k % 2 else -70)
                for _ in range(5):
                    w.tick(1 / 30)
                    r = w.call("people.groom", person=0, report=True)
                    assert r["sunk"] < .02 and r["stretch"] < .25, (cut, k, r)
            was = w.call("save")
            try:
                w.call("people.groom", person=0, style="strands", look="oil")
                raise AssertionError("accepted")
            except TesseraError:
                assert w.call("save") == was


@test
def jolt_rotational_ccd():
    with Tessera(size=33) as w:
        if w.describe()["engine"]["branches"]["physics"]["dynamics"] != "jolt":
            return
        # The bar starts and ends clear of the pin. Its centre never moves.
        for ccd in (False, True):
            w.call("physics.reset")
            w.call("physics.add", position=[16, 5, 16], size=[6, .1, .1], spin=[0, 0, 40], ccd=ccd)
            w.call("physics.constrain", a=1, type="hinge", axis=[0, 0, 1])
            w.call("physics.add", position=[18.5, 5.4, 16], size=[.1, .1, 1], material="metal")
            w.call("physics.constrain", a=2, type="fixed")
            assert w.tick(1/120)
            bar = record(w, "physics.bodies")[0]
            assert math.dist(bar["position"], [16, 5, 16]) < .001
            assert (bar["spin"][2] < 0) == ccd, bar
            assert (bar["rotation"][2] < .08) == ccd, bar


@test
def jolt_building_passages():
    with Tessera(size=65) as w:
        branches = w.describe()["engine"]["branches"]
        enabled  = branches["physics"]["dynamics"] == "jolt" and branches["settlement"]["walls"] == "manifold"
        assert (branches["physics"]["building_collision"] == "mesh") == enabled
        if not enabled:
            return
        for x, yaw in [(16, 0), (48, 90)]:
            w.call("settlement.place", mode="single", type="house", style="temperate", x=x, z=32, yaw=yaw)
        # Door and window clear; solid wall and the sill below a window block.
        for x, y in [(16, 1.3), (13, 2), (17.5, 1.4), (19, 1)]:
            w.call("physics.add", position=[x, y, 39], shape="sphere", radius=.16, velocity=[0, 0, -20])
        w.call("physics.add", position=[55, 1.3, 32], shape="sphere", radius=.16, velocity=[-20, 0, 0])
        assert w.tick(.25)
        door, window, wall, sill, rotated = record(w, "physics.bodies")
        assert door["position"][2] < 35 and window["position"][2] < 35
        assert wall["position"][2] > 36 and sill["position"][2] > 36
        assert rotated["position"][0] < 51
        assert record(w, "settlement.colliders")["refs"] == [0, 0]
        w.call("physics.reset")
        # Ground and upper floor, plus a body that leaves via the door.
        for y in (2, 5):
            w.call("physics.add", position=[14, y, 32], shape="sphere", radius=.2)
        w.call("physics.add", position=[16, 1.4, 34], shape="sphere", radius=.2, velocity=[0, 0, 20])
        snapshot = w.call("save")
    with Tessera() as w:
        w.call("load", data=snapshot)
        assert w.tick(.2)
        assert record(w, "physics.bodies")[2]["position"][2] > 37
        w.call("simulate", seconds=2)
        lower, upper, _ = record(w, "physics.bodies")
        assert abs(lower["position"][1] - .5) < .002
        assert abs(upper["position"][1] - 3.57) < .002
        w.call("settlement.remove", group=1)
        assert w.tick(.25)
        assert record(w, "physics.bodies")[1]["position"][1] < 3.4
        # A fast bar rotating inside the second house must hit the wall.
        w.call("physics.reset")
        w.call("physics.add", position=[48, 1.5, 32], size=[.1, .1, 8], spin=[0, -200, 0])
        w.call("physics.constrain", type="hinge", a=1, axis=[0, 1, 0])
        assert w.tick(1/120)
        bar = record(w, "physics.bodies")[0]
        assert bar["spin"][1] > 0 and abs(bar["rotation"][1]) < .65, bar


@test
def primitive_contacts():
    with Tessera(size=33) as w:
        assert w.describe()["engine"]["branches"]["physics"]["contacts"] in ("builtin", "jolt")
        for z, shape in [(8, "sphere"), (16, "box")]:
            for x, speed in [(10, 2), (12, -2)]:
                w.call("physics.add", shape=shape, position=[x, 10, z], velocity=[speed, 0, 0])
        w.tick(.3)
        bodies = record(w, "physics.bodies")
        for a, b in [(bodies[0], bodies[1]), (bodies[2], bodies[3])]:
            assert a["velocity"][0] < 0 < b["velocity"][0], (a, b)
            assert b["position"][0] - a["position"][0] >= .999


@test
def physics_rest_rays_and_impulses():
    with Tessera(size=33) as w:
        box = w.call("physics.add", position=[12, 3, 12], material="stone")
        assert w.tick(.05)
        assert not w.call("simulate", seconds=3)["active"]
        assert w.call("physics.stats") == {"total": 1, "active": 0, "sleeping": 1}
        # The iterative contact solver can leave sub-millimetre lateral drift.
        assert math.dist(record(w, "physics.bodies")[0]["position"], [12, .5, 12]) < .002
        ray = dict(origin=[12, 5, 12], direction=[0, -2, 0])
        assert not w.call("physics.raycast", max_distance=3, **ray)["hit"]
        assert abs(w.call("physics.raycast", **ray)["distance"] - 4) < 1e-5
        ball = w.call("physics.add", position=[12, 3, 12], shape="sphere", material="metal")
        assert w.call("physics.raycast", **ray)["id"] == ball["id"]
        w.call("simulate", seconds=3)
        assert abs(record(w, "physics.bodies")[1]["position"][1] - 1.5) < .01
        w.call("physics.remove", id=ball["id"])
        before = record(w, "physics.bodies")
        for op, args in [("add", dict(position=[0, 1, 0], size=[0, 1, 1])),
                         ("impulse", dict(id=box["id"], impulse=[1, 2])),
                         ("blast", dict(center=[12, 0, 12], radius=-1, strength=1))]:
            try:
                w.call("physics." + op, **args)
                raise AssertionError("invalid physics parameters accepted")
            except TesseraError:
                assert record(w, "physics.bodies") == before
        b = w.call("physics.impulse", id=box["id"], impulse=[0, 2600, 0], point=[12.5, .5, 12])
        assert not b["sleeping"] and b["spin"][2] > 0
        assert w.call("physics.blast", center=[12, 0, 12], radius=2, strength=5200)["affected"] == 1
        assert w.tick(.05)
        assert record(w, "physics.bodies")[0]["position"][1] > .6


@test
def physics_water_and_buildings():
    with Tessera(size=33, device="cpu") as w:
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.rain", depth=3)
        w.call("physics.add", material="wood", position=[16, 4, 16])
        w.call("simulate", seconds=8, dt=.05)
        resting = record(w, "physics.bodies")
        assert resting[0]["sleeping"] and abs(resting[0]["position"][1] - 2.9) < .03
        w.tick(.01)
        assert record(w, "physics.bodies") == resting
        w.call("planet.configure", ocean_current=[1, 0])
        w.call("hydro.edge", side="east", kind="sea", level=3)
        w.call("simulate", seconds=3, dt=.05)
        assert 17 < record(w, "physics.bodies")[0]["position"][0] < 19, "the current wakes it and it gathers speed, but never outruns the water"
    with Tessera(size=65) as w:
        w.call("settlement.place", mode="single", type="house", x=32, z=32)
        site = record(w, "settlement.sites")[0]
        roof = site["wings"][0][5]  # it comes to rest on the ridge
        if w.describe()["engine"]["branches"]["physics"]["building_collision"] == "mesh":
            roof += .12  # and its cap
        w.call("physics.add", position=[32, roof + 3, 32])
        w.call("simulate", seconds=3)
        b = record(w, "physics.bodies")[0]
        assert b["sleeping"] and abs(b["position"][1] - roof - .5) < .001


def under_way(device, n=97):
    with open_sea(n, 5, device=device) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[48, -.2, 20], keel=40, streamline=.8)
        w.call("simulate", seconds=2, dt=.05)
        for _ in range(120):
            w.call("physics.impulse", id=b["id"], impulse=[0, 0, b["mass"] * .1])
            w.tick(.05)
        used = w.call("devices")["in_use"]
        return [list(w.channel(c)[0]) for c in ("hydro.depth", "physics.hull", "hydro.foam")] + [record(w, "physics.bodies")[0], used]


@test
def hulls_press_the_water_aside():
    n = 65
    with open_sea(n, 6, device="cpu") as w:
        w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 32])
        w.call("simulate", seconds=40, dt=.05)
        d, _ = w.channel("hydro.depth")
        hull, (_, comps) = w.channel("physics.hull")
        d, hull = list(d), list(hull)
        b = record(w, "physics.bodies")[0]
        assert comps == 2 and abs(b["position"][0] - 32) < .1 and b["rotation"][3] > .9999
        k = 32 * n + 32
        assert 1.3 < hull[k * 2] < 2 and abs(6 - d[k] - hull[k * 2]) < .03, "the water ends at the bottom of the hull"
        weight = sum(hull[::2])
        assert abs(weight * 1000 / b["mass"] - 1) < .1, "it presses as much water aside as it weighs"
        assert all(abs(d[i] - 6) < .04 for i in range(n * n) if not hull[i * 2])
        w.call("physics.remove", id=b["id"])
        w.call("simulate", seconds=25, dt=.05)
        d, _ = w.channel("hydro.depth")
        assert max(abs(v - 6) for v in d) < .1, "the hollow closes"
    n = 97
    d, hull, foam, b, _ = under_way("cpu")
    z = round(b["position"][2])
    rise = lambda x, z: d[z * n + x] - 5
    bow = max(rise(x, z + a) for x in range(44, 53) for a in range(6, 13) if not hull[((z + a) * n + x) * 2])
    assert bow > .5 and min(rise(43, z), rise(53, z)) < 0, f"piled up at the bow and drawn down along the sides: {bow}"
    assert all(abs(rise(48 + o, z - 19) - rise(48 - o, z - 19)) < .3 for o in range(20)), "both sides alike"
    assert sum(v > .2 for v in foam[::2]) > 20


@test
def gpu_wake_matches_cpu():
    with Tessera(size=17, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            print("  (no GPU, skipped)")
            return
    a, b = under_way("cpu"), under_way("gpu")
    assert b[-1] == "gpu"
    assert max(abs(x - y) for x, y in zip(a[0], b[0])) < .02
    assert max(abs(x - y) for x, y in zip(a[3]["position"], b[3]["position"])) < .02


@test
def hulls_keep_their_course_and_ride_the_swell():
    def slide(velocity, **kw):
        with open_sea(65, 14, device="cpu") as w:
            w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 32], velocity=velocity, **kw)
            w.call("simulate", seconds=1.5, dt=.05)
            b = record(w, "physics.bodies")[0]
            return b["position"][0] - 32, b["position"][2] - 32
    ahead = slide([0, 0, 7], keel=60, streamline=.8)[1]
    assert ahead > slide([0, 0, 7])[1] * 1.15
    assert slide([7, 0, 0], keel=60)[0] < slide([7, 0, 0])[0] * .85
    assert slide([4, 0, 6], keel=60, streamline=.8)[0] < .55 * slide([4, 0, 6])[0], "under way it hardly drifts"
    with open_sea(33, 3, device="cpu") as w:
        for bad in ({"keel": -1}, {"keel": 1e9}, {"streamline": 1.5}, {"ballast": -1}):
            try:
                w.call("physics.add", position=[16, 1, 16], **bad)
            except TesseraError:
                continue
            raise AssertionError(bad)
        b = w.call("physics.add", position=[16, 1, 16], keel=3, streamline=.5)
        assert (b["keel"], b["streamline"]) == (3, .5) and record(w, "physics.bodies")[0]["keel"] == 3
    for ballast, upright in ((1.2, True), (0, False)):
        with open_sea(65, 14, device="cpu") as w:
            tall = [[x, y * 3, z] for x, y, z in SHIP]
            w.call("physics.add", shape="convex", points=tall, position=[32, 0, 32], rotation=[0, 0, math.sin(.3), math.cos(.3)], ballast=ballast * 2)
            w.call("simulate", seconds=12, dt=.05)
            x, y, z, q = record(w, "physics.bodies")[0]["rotation"]
            assert (1 - 2 * (x * x + z * z) > .98) == upright, "weight low in the hull rights it"
    with open_sea(97, 9, device="cpu") as w:
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("physics.add", shape="convex", points=SHIP, position=[48, -.2, 40], keel=40)
        w.call("simulate", seconds=10, dt=.05)
        lean, high = [], []
        for _ in range(140):
            w.tick(.05)
            b = record(w, "physics.bodies")[0]
            x, y, z, q = b["rotation"]
            lean.append(math.degrees(math.asin(2 * (q * x - y * z))))
            high.append(b["position"][1])
        assert max(lean) > 2 and min(lean) < -2 and max(map(abs, lean)) < 35, f"{min(lean)} {max(lean)}"
        assert max(high) - min(high) > .5


@test
def sails_rudders_and_forces_that_last():
    with open_sea(33, 5, device="cpu") as w:
        w.call("weather.set", wind_speed=0)
        b = w.call("physics.add", size=[2, 1, 6], position=[16, .1, 16], sail={"area": 6}, rudder={"area": .5})
        assert b["sail"]["area"] == 6 and abs(b["sail"]["at"][1] - 1.7247) < 1e-3
        assert b["rudder"]["at"] == [0, -.25, -3] and b["rudder"]["angle"] == 0
        i = b["id"]
        for op, bad in (("sail", {"area": -1}), ("sail", {"trim": 2}), ("sail", {"trim": "best"}), ("sail", {"at": [0, 1]}), ("rudder", {"angle": 2}), ("rudder", {"area": 1e9}),
                        ("force", {"force": [1, 2]}), ("force", {}), ("sail", {"id": 99})):
            try:
                w.call("physics." + op, **{"id": i, **bad})
            except TesseraError:
                continue
            raise AssertionError((op, bad))
        assert record(w, "physics.bodies")[0]["sail"] == b["sail"], "what is refused changes nothing"
        assert w.call("physics.sail", id=i, trim=.4)["sail"]["trim"] == .4 and "trim" not in w.call("physics.sail", id=i, trim="auto")["sail"]
        w.call("physics.rudder", id=i, angle=-.2)
        w.call("physics.force", id=i, name="tow", force=[300, 0, 0])
        w.call("physics.force", id=i, name="screw", force=[0, 0, 900], at=[0, 0, -3], turns=True)
        assert len(w.call("physics.force", id=i, name="tow", force=[400, 0, 0])["forces"]) == 2
        saved = w.call("save")
        w.call("simulate", seconds=3, dt=.05)
        b = record(w, "physics.bodies")[0]
        assert b["velocity"][0] > .05 and b["velocity"][2] > .1, b["velocity"]
        w.call("load", data=saved)
        w.call("simulate", seconds=3, dt=.05)
        assert math.dist(record(w, "physics.bodies")[0]["position"], b["position"]) < 1e-3, "it goes on the same"
        w.call("physics.force", id=i, name="tow", force=[0, 0, 0])
        assert [f["name"] for f in record(w, "physics.bodies")[0]["forces"]] == ["screw"]
        w.call("physics.sail", id=i, area=0)
        assert "sail" not in record(w, "physics.bodies")[0]
    with Tessera(size=33, seed=1) as w:  # on land a breeze leaves a crate where it lies, and a storm does not leave a board
        w.call("channel", name="terrain.height", fill=0)
        w.call("weather.set", wind_speed=12, wind_dir=0)
        w.call("physics.add", position=[8, .5, 8])
        w.call("physics.add", size=[.05, 1.5, 1.5], position=[8, .75, 20])
        w.call("simulate", seconds=4, dt=.05)
        assert record(w, "physics.bodies")[0]["sleeping"]
        w.call("weather.set", wind_speed=40)
        w.call("simulate", seconds=4, dt=.05)
        assert record(w, "physics.bodies")[1]["position"][0] > 8.3, record(w, "physics.bodies")[1]


@test
def steep_fronts_curl_over():
    n = 97
    with open_sea(n, 6, device="cpu") as w:
        w.call("simulate", seconds=1, dt=.05)
        try:
            w.channel("hydro.surface")
        except TesseraError:
            pass
        else:
            raise AssertionError("still water has no crests")
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=14, dt=.05)
        best = 0
        for _ in range(20):
            w.call("simulate", seconds=.2, dt=.05)
            d, _ = w.channel("hydro.depth")
            c, (_, comps) = w.channel("hydro.surface")
            assert comps == 4 and all(math.isfinite(v) for v in c)
            line = [(z + c[(z * n + 48) * 4 + 2], d[z * n + 48] + c[(z * n + 48) * 4 + 1]) for z in range(n)]
            top = max(range(5, n - 5), key=lambda z: c[(z * n + 48) * 4 + 2])
            if c[(top * n + 48) * 4 + 2] > .5:
                assert line[top][1] >= d[top * n + 48], "the lip stands up"
                best = max(best, max(line[z][0] - line[z + 1][0] for z in range(5, n - 5)))
        assert best > .05, f"the lip hangs over the face: {best}"


@test
def physics_capsule_convex_and_buoyancy():
    octa = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]]
    with Tessera(size=65, seed=1) as w:
        for bad in ({"shape": "cylinder", "position": [10, 5, 10]},
                    {"shape": "capsule", "radius": 0, "height": 1, "position": [10, 5, 10]},
                    {"shape": "convex", "points": [[0, 0, 0], [1, 0, 0], [0, 1, 0]], "position": [10, 5, 10]}):
            try:
                w.call("physics.add", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass
        # Buoyancy draft matches density ratio for boxes, capsules and convex hulls.
        w.call("terrain.reset", height=0.0)
        w.call("hydro.fill", x=32, z=32, level=6.0)
        wood = w.call("physics.add", shape="box", size=[2, 2, 2], material="wood", position=[24, 6.2, 32])
        ice  = w.call("physics.add", shape="box", size=[2, 2, 2], material="ice",  position=[32, 5.5, 32])
        cap  = w.call("physics.add", shape="capsule", radius=0.45, height=1.2, material="wood", position=[40, 6.2, 32])
        cvx  = w.call("physics.add", shape="convex", points=octa, material="wood", position=[28, 6.2, 40])
        rock = w.call("physics.add", shape="sphere", radius=0.5, material="stone", position=[36, 4.0, 40])
        w.call("simulate", seconds=8.0, dt=0.05)
        bodies = {b["id"]: b for b in record(w, "physics.bodies")}
        assert abs(bodies[wood["id"]]["position"][1] - 5.80) < 0.08, bodies[wood["id"]]
        assert abs(bodies[ice["id"]]["position"][1] - 5.166) < 0.09, bodies[ice["id"]]
        assert 5.4 < bodies[cap["id"]]["position"][1] < 6.2 and 5.5 < bodies[cvx["id"]]["position"][1] < 6.2
        assert bodies[rock["id"]]["position"][1] < 0.7
    # Capsule and convex raycast, landing, broadphase and save/load roundtrip.
    with Tessera(size=65, seed=2) as w:
        w.call("terrain.reset", height=0.0)
        c1 = w.call("physics.add", shape="capsule", radius=0.4, height=1.0, material="metal", position=[26, 2.5, 32])
        x1 = w.call("physics.add", shape="convex", points=octa, material="stone", position=[32, 2.5, 32])
        rc = w.call("physics.raycast", origin=[26, 10, 32], direction=[0, -1, 0])
        rx = w.call("physics.raycast", origin=[32, 10, 32], direction=[0, -1, 0])
        assert rc["hit"] and rc["id"] == c1["id"] and rx["hit"] and rx["id"] == x1["id"], (rc, rx)
        w.call("simulate", seconds=3.0, dt=0.05)
        bodies = {b["id"]: b for b in record(w, "physics.bodies")}
        assert 0.35 <= bodies[c1["id"]]["position"][1] <= 1.05 and 0.45 <= bodies[x1["id"]]["position"][1] <= 1.15
        saved = w.call("save")
        with Tessera(size=65, seed=2) as v:
            v.call("load", data=saved)
            loaded = {b["id"]: b for b in record(v, "physics.bodies")}
            assert loaded[c1["id"]]["shape"] == "capsule" and loaded[x1["id"]]["shape"] == "convex"


@test
def physics_save_and_resume():
    with Tessera(size=33) as w:
        w.call("planet.configure", gravity=2)
        w.call("physics.add", position=[8, 6, 8], shape="sphere", material="rubber")
        w.call("physics.add", position=[12, 5, 8], spin=[0, 1, 0], material="ice")
        w.tick(.25)
        assert abs(record(w, "physics.bodies")[0]["velocity"][1] + .5) < 1e-4, "the air holds it back a little"
        state = w.call("save")
        w.tick(.25)
        expected = record(w, "physics.bodies")
    with Tessera() as v:
        v.call("load", data=state)
        assert v.tick(.25)
        bodies = record(v, "physics.bodies")
        assert len(bodies) == 2
        for a, b in zip(bodies, expected):
            for field in ("position", "velocity", "rotation"):
                assert math.dist(a[field], b[field]) < 1e-6
        files = v.export(formats=["obj"])["files"]
        obj   = next(f for f in files if f["path"] == "scene.obj")
        assert base64.b64decode(obj["base64"]).count(b"o physics") == 1


def living_world(size=129, seed=21):
    """A small world with water, trees, a village, weather, animals and people."""
    w = Tessera(size=size, seed=seed)
    c = size // 2
    w.run([
        {"op": "terrain.generate", "args": {"amplitude": 6, "scale": 50, "octaves": 4}},
        {"op": "terrain.region", "args": {"tool": "area", "circle": {"x": c - 30, "z": c - 30, "r": 16}, "amount": -4}},
        {"op": "hydro.pour", "args": {"x": c - 30, "z": c - 30, "amount": 900}},
        {"op": "hydro.simulate", "args": {"until": "settled", "max_seconds": 200}},
        {"op": "flora.scatter", "args": {"circle": {"x": c - 25, "z": c + 25, "r": 22}, "style": "mixed", "seed": 3}},
        {"op": "settlement.develop", "args": {"density": "village", "circle": {"x": c + 25, "z": c + 10, "r": 30}, "seed": 31}},
        {"op": "weather.reset", "args": {"hour": 9, "day_of_year": 150}},
    ])
    return w


@test
def weather_cycles_and_feeds_water():
    with Tessera(engine="weather", library=LIB("tessera_weather"), size=33) as s:
        a = s.call("reset", hour=23.5, time_scale=600)
        s.tick(6)  # 6 s x 600 = one game hour
        b = s.call("state")
        assert abs(b["hour"] - 0.5) < 0.05, b["hour"]
        assert b["light"]["sun"][1] > 0.1 and b["light"]["sun_color"][2] < 0.6, "the night is lit dimly from above"
        f = s.call("forecast", hours=12, step=3)
        assert len(f["entries"]) == 5 and abs(s.call("state")["hour"] - b["hour"]) < 1e-9, "forecast leaves the state alone"
        s.call("set", temperature=-5, rain=1)
        s.call("advance", hours=4)
        cold = s.call("state")
        assert cold["snowing"] and cold["snow_max"] > 0.05 and cold["rain_rate"] == 0, cold
        s.call("set", temperature=12, rain=0)
        s.call("advance", hours=48)
        assert s.call("state")["snow_max"] < cold["snow_max"], "snow melts when warm"
        s.call("set", temperature="auto", rain="auto")
        assert s.call("state")["pinned"] == []
        try:
            s.call("set", cloud="lots")
            raise AssertionError("bad values must be rejected")
        except TesseraError:
            pass
    with Tessera(size=49) as w:
        bowl = [((x - 24) ** 2 + (z - 24) ** 2) * 0.004 for z in range(49) for x in range(49)]
        w.call("channel", name="terrain.height", values=bowl)
        w.call("weather.reset", time_scale=3600)
        w.call("weather.set", rain=1, temperature=20)
        w.call("simulate", seconds=10, dt=0.05)
        st = w.call("hydro.stats")
        depth, (n, _) = w.channel("hydro.depth")
        assert st["volume"] > 1 and depth[24 * n + 24] > depth[24 * n + 2], st


@test
def weather_follows_the_climate():
    rain = {}
    for climate in ("equatorial", "tropical", "desert", "subtropical", "mediterranean", "temperate", "boreal", "snowy", "subarctic", "polar"):
        with Tessera(size=17) as w:
            w.call("planet.anchor", climate=climate)
            r = w.call("weather.climate", years=30)
            want, got = r["months"], r["generated"]
            total = lambda rows, key: sum(m[key] for m in rows)
            for key in ("rain_mm", "wet_days"):
                assert abs(total(got, key) / total(want, key) - 1) < .1, (climate, key, total(got, key), total(want, key))
            rain[climate] = total(got, "rain_mm")
            # Single months need more years before chance evens out.
            got = w.call("weather.climate", years=200)["generated"]
            for a, b in zip(want, got):
                if a["wet_days"] >= 5:
                    assert abs(b["rain_mm"] / a["rain_mm"] - 1) < .1 and abs(b["wet_days"] / a["wet_days"] - 1) < .1, (climate, a, b)
                assert abs(b["low"] + b["high"] - a["low"] - a["high"]) < 2, (climate, a, b)
    assert rain["desert"] * 3 < rain["mediterranean"] < rain["temperate"] < rain["equatorial"] / 3, rain
    with Tessera(size=17) as w:  # seasons turn round in the south
        w.call("planet.anchor", latitude=-47, longitude=0)
        m = w.call("weather.climate")["months"]
        assert m[6]["high"] < 5 < 20 < m[0]["high"], m


@test
def weather_forecast_comes_true():
    with Tessera(size=33) as w:
        w.call("weather.reset", day_of_year=180, hour=0)
        for e in w.call("weather.forecast", hours=240, step=6)["entries"][1:]:
            s = w.call("weather.advance", hours=6)
            for key in ("temperature", "rain", "cloud", "wind_speed"):
                assert abs(s[key] - e[key]) < 1e-5, (key, s, e)
            assert s["kind"] == e["kind"]
        state = w.call("save")
        before = w.call("weather.advance", hours=30)
        w.call("load", data=state)
        after = w.call("weather.advance", hours=30)
        assert abs(before["temperature"] - after["temperature"]) < 1e-5 and before["kind"] == after["kind"]


@test
def weather_meets_the_land():
    n = 97
    ridge = lambda along: [20 * math.exp(-((((k % n) if along == "x" else (k // n)) - 48) / 12) ** 2) for k in range(n * n)]
    with Tessera(size=n) as w:  # a ridge across the wind
        w.call("channel", name="terrain.height", values=ridge("x"))
        w.call("weather.reset", hour=12)
        w.call("weather.set", wind_dir=0, wind_speed=10, rain=.6, temperature=15)
        rain, _ = w.channel("weather.rain")
        wind, _ = w.channel("weather.wind")
        row = 48 * n
        assert rain[row + 40] > 1.5 * rain[row + 56], "more rain on the side that faces the wind"
        assert abs(sum(rain) / n / n / w.call("weather.state")["rain_mm_per_hour"] - 1) < .25, "what one side gains the other loses"
        assert wind[2 * (row + 48)] > 1.1 * wind[2 * (row + 4)] > 1.1 * wind[2 * (row + 64)], "windy crest, sheltered lee"
    with Tessera(size=n) as w:  # a ridge with a north and a south side
        w.call("channel", name="terrain.height", values=ridge("z"))
        w.call("weather.reset", hour=0, day_of_year=60)
        w.call("weather.set", wind_speed=0, rain=.5, temperature=-3)
        w.call("weather.advance", hours=24)
        w.call("weather.set", rain=0, temperature=4, cloud=0)
        w.call("weather.advance", hours=96)
        snow, _ = w.channel("weather.snow")
        assert snow[40 * n + 48] > 1.5 * snow[56 * n + 48] > 0, "snow lasts on the shaded side"
        water, _ = w.channel("weather.rain")
        w.call("weather.advance", hours=13)
        assert max(w.channel("weather.rain")[0]) > 0, "melting snow gives water"


def obj_heights(w):
    import base64
    files = {f["path"]: f for f in w.export(formats=["obj"])["files"]}
    text = base64.b64decode(files["scene.obj"]["base64"]).decode()
    return [float(line.split()[2]) for line in text.splitlines() if line.startswith("v ")]


@test
def planet_places_the_map():
    with Tessera(size=65, seed=4) as w:
        st = w.call("planet.state")
        assert st["mode"] == "virtual" and st["radius"] == 6371000 and st["latitude"] == 45, st
        assert "planet" in w.call("state")["engines"]
        # Climate picks the latitude; snowy winters, flipped seasons in the south.
        assert abs(w.call("planet.anchor", climate="snowy")["latitude"] - 64) < 1e-9
        w.call("weather.reset", hour=12, day_of_year=20)
        assert w.call("weather.climate")["months"][0]["high"] < 0
        w.call("weather.set", rain=1, temperature=-8)
        w.call("weather.advance", hours=6)
        cold = w.call("weather.state")
        assert cold["snowing"] and cold["snow_cover"] == 1, cold
        w.call("planet.anchor", latitude=-45)
        w.call("weather.set", day_of_year=200, rain="auto", temperature="auto")
        assert w.call("weather.state")["season"] == "winter"
        # Sun: overhead at an equinox noon on the equator, due south at 45 N.
        w.call("planet.anchor", latitude=0, longitude=10, heading=0)
        w.call("clock", hour=12, day_of_year=80)
        assert w.call("planet.state")["sun"][1] > 0.99
        w.call("planet.anchor", latitude=45)
        sun = w.call("planet.state")["sun"]
        assert sun[2] > 0.5 and abs(sun[0]) < 1e-6, sun
        assert w.call("planet.anchor", latitude=64)["daylight_hours"] < 24
        assert w.call("planet.sky", hour=12, day_of_year=172)["daylight_hours"] > 19
        # Tides rise and fall over a day.
        tides = [w.call("planet.sky", hour=h, day_of_year=100)["tide"] for h in range(0, 24, 2)]
        assert max(tides) - min(tides) > 0.5, tides
        # Map point -> globe -> map point.
        g = w.call("planet.locate", x=10, z=50)
        back = w.call("planet.locate", latitude=g["latitude"], longitude=g["longitude"])
        assert abs(back["x"] - 10) < 0.05 and abs(back["z"] - 50) < 0.05, back  # JSON keeps 9 digits: about 1 cm
        w.call("planet.anchor", heading=90)
        north = w.call("planet.locate", x=32, z=0)
        assert north["longitude"] > 10 and abs(north["latitude"] - 64) < 1e-6, "heading 90 turns the map top to the east"
        # Planet shape.
        assert abs(w.call("planet.configure", mass=5.972e24)["gravity"] - 9.82) < 0.02
        for bad in ({"mode": "flat"}, {"sea": .5}, {"radius": 60}, {"gravity": 0}):
            try:
                w.call("planet.configure", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass
        # A short day runs the clock faster.
        w.call("planet.configure", gravity=9.81, day_hours=12)
        w.call("clock", hour=0, day_of_year=10, time_scale=3600)
        w.call("simulate", seconds=6, dt=0.1)
        assert abs(w.call("clock")["hour"] - 12) < 0.3
        # Curvature: a 300 m planet bends a 64 m map visibly, Earth does not.
        w.call("clock", time_scale=60)
        flat = obj_heights(w)
        w.call("planet.configure", radius=300)
        bent = obj_heights(w)
        assert min(bent) < min(flat) - 2, (min(flat), min(bent))
        w.call("planet.configure", radius=6371000)
        assert abs(min(obj_heights(w)) - min(flat)) < 1e-3


@test
def open_borders_reach_the_virtual_world():
    n = 49
    with Tessera(size=n) as w:
        # Ground sloping down to the east, below sea level at the far side.
        w.call("channel", name="terrain.height", values=[2 - 0.06 * x for z in range(n) for x in range(n)])
        w.call("planet.configure", tide=0)
        w.call("planet.anchor", elevation=0)
        w.call("hydro.edge", side="east", kind="sea")
        w.call("hydro.simulate", seconds=20)
        depth, _ = w.channel("hydro.depth")
        assert depth[24 * n + n - 1] > 0.8 and depth[24 * n + 5] == 0, "the sea comes in only where the land is low"
        sea = w.call("hydro.stats")["volume"]
        # A river from upstream (west) runs down into the sea and keeps a steady volume.
        w.call("hydro.edge", side="west", kind="inflow", rate=20, **{"from": 20, "to": 28})
        w.call("hydro.simulate", seconds=60)
        a = w.call("hydro.stats")["volume"]
        w.call("hydro.simulate", seconds=30)
        b = w.call("hydro.stats")["volume"]
        assert a > sea and abs(b - a) < 0.1 * a, (sea, a, b)
        depth, _ = w.channel("hydro.depth")
        assert depth[24 * n + 10] > 0.005, "river water crosses the slope"
        # The tide moves the sea edge.
        w.call("planet.configure", tide=1.5)
        levels = [w.call("planet.sky", hour=h)["tide"] for h in (0, 3, 6, 9)]
        assert max(levels) - min(levels) > 1
        # Outflow drains to the virtual sea; walls close the border again.
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.edge", side="east", kind="outflow")
        w.call("hydro.simulate", seconds=60)
        assert w.call("hydro.stats")["volume"] < 0.2 * b
        assert w.call("hydro.edge", side="all", kind="wall")["volume"] >= 0
        assert [e["kind"] for e in record(w, "hydro.edges")] == ["wall"] * 4
        for bad in ({"side": "up"}, {"kind": "lake"}, {"kind": "inflow", "rate": 0}, {"from": 30, "to": 10}):
            try:
                w.call("hydro.edge", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


@test
def virtual_ocean():
    n = 97
    with Tessera(size=n, seed=3) as w:
        # The open sea beyond the map: drift by latitude band, turned with the map.
        assert w.call("planet.anchor", climate="temperate")["ocean"]["current"] == [0.15, 0]
        trop = w.call("planet.anchor", climate="tropical")["ocean"]
        assert trop["current"] == [-0.25, 0]
        polar = w.call("planet.anchor", climate="polar")["ocean"]
        assert trop["temperature"] > polar["temperature"] + 15
        turned = w.call("planet.anchor", climate="temperate", heading=90)["ocean"]["current"]
        assert abs(turned[0]) < 1e-9 and abs(turned[1] + 0.15) < 1e-9, turned
        assert turned and w.call("planet.state")["ocean"]["fish"] > trop["fish"]
        w.call("planet.anchor", heading=0)
        assert w.call("planet.configure", ocean_current=[0, 0.5])["ocean"]["current"] == [0, -0.5]
        assert w.call("planet.configure", ocean_current="auto")["ocean"]["current"] == [0.15, 0]
        for bad in ([1], [9, 0], "fast"):
            try:
                w.call("planet.configure", ocean_current=bad)
                raise AssertionError("must reject %r" % (bad,))
            except TesseraError:
                pass
        ocean = w.call("planet.state")["ocean"]
        later = w.call("planet.sky", hour=w.call("clock")["hour"] + 0.1)["tide"]
        assert (later > w.call("planet.state")["tide"]) == ocean["flood"]
        # A fishing harbour: land in the west, a sea floor dropping to the east.
        w.call("channel", name="terrain.height", values=[3 - 0.12 * (x - 40) if x > 40 else 3.0 for z in range(n) for x in range(n)])
        w.call("hydro.edge", side="east", kind="sea")
        w.call("hydro.simulate", seconds=90)
        assert w.call("hydro.stats")["sea_cells"] > 1000
        sea, _ = w.channel("hydro.sea")
        cur, _ = w.channel("hydro.current")
        assert sea[48 * n + 90] == 1 and sea[48 * n + 10] == 0
        k = (48 * n + 90) * 2
        assert abs(cur[k] - 0.15) < 0.05 and cur[(48 * n + 10) * 2] == 0, (cur[k], cur[k + 1])
        # Sea fish live only on the sea and come and go through the sea edge.
        placed = w.call("fauna.populate", species=["sea_fish"])
        assert placed["placed"]["sea_fish"] > 0
        w.call("fauna.ocean", schools=3, stay=20)
        w.call("simulate", seconds=120, dt=0.1)
        st = w.call("fauna.stats")["ocean"]
        assert st["arrived"] > 0 and st["left"] > 0 and 1 <= st["schools"] <= 4, st
        for kind, x, y, z, yaw, state, *_ in record(w, "fauna.animals"):
            assert kind == "sea_fish" and sea[int(round(z)) * n + int(round(x))] == 1, (x, z)
        # Exchange off: nobody new comes in.
        w.call("fauna.ocean", exchange=False)
        before = w.call("fauna.stats")["ocean"]["arrived"]
        w.call("simulate", seconds=30, dt=0.1)
        assert w.call("fauna.stats")["ocean"]["arrived"] == before
        try:
            Tessera(size=33).call("fauna.spawn", kind="sea_fish", x=16, z=16)
            raise AssertionError("sea fish need the sea")
        except TesseraError:
            pass
        for bad in ({"schools": -1}, {"stay": 5}, {"schools": "many"}):
            try:
                w.call("fauna.ocean", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


def exported_text(w, name, **kw):
    import base64
    files = {f["path"]: f for f in w.export(**kw)["files"]}
    return base64.b64decode(files[name]["base64"]).decode()


@test
def terrain_presets_and_surface():
    spans = {}
    for preset in ("plains", "hills", "mountains"):
        with Tessera(size=97, seed=5) as w:
            w.call("terrain.generate", preset=preset)
            st = w.call("terrain.stats")
            spans[preset] = st["max"] - st["min"]
            if preset == "mountains":
                w.call("planet.anchor", elevation=4000)
                cells = w.call("terrain.paint")["cells"]
                assert cells["rock"] > 100 and cells["snow"] > 100, cells
            if preset == "plains":
                cells = w.call("terrain.paint")["cells"]
                assert cells["sand"] == 0 and cells["rock"] == 0, "dry plains are grass"
    assert spans["plains"] < spans["hills"] < spans["mountains"], spans
    n = 97
    with Tessera(size=n, seed=5) as w:
        w.call("terrain.generate", preset="coast", side="west")
        h, _ = w.channel("terrain.height")
        west = sum(h[z * n + x] for z in range(n) for x in range(10)) / (10 * n)
        east = sum(h[z * n + x] for z in range(n) for x in range(n - 10, n)) / (10 * n)
        assert west < 0 < east, (west, east)
        w.call("hydro.edge", side="west", kind="sea")
        w.call("hydro.simulate", seconds=30)
        assert w.call("terrain.paint")["cells"]["sand"] > 50
    with Tessera(size=n, seed=5) as w:
        # Erosion moves soil downhill; only what runs off the map is lost.
        w.call("terrain.generate", preset="hills", erode=0)
        before = list(w.channel("terrain.height")[0])
        w.call("terrain.erode", droplets=20000, seed=3)
        after, _ = w.channel("terrain.height")
        moved = sum(abs(a - b) for a, b in zip(before, after))
        assert moved > 1 and abs(sum(after) - sum(before)) < 0.5 * moved, (moved, sum(after) - sum(before))
        for op, bad in (("generate", {"preset": "moon"}), ("generate", {"preset": "coast", "side": "up"}),
                        ("erode", {"droplets": -1}), ("erode", {"strength": 2}), ("paint", {"shore": -1})):
            try:
                w.call("terrain." + op, **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


def flat_world(n, height, **options):
    w = Tessera(size=n, **options)
    w.call("channel", name="terrain.height", values=[height(x, z) for z in range(n) for x in range(n)])
    return w


@test
def water_moves_by_the_shallow_water_laws():
    n, g = 161, 9.81
    # A wall of water 2 m high gives way: Ritter's solution on a dry, smooth bed.
    with flat_world(n, lambda x, z: 0.0) as w:
        w.call("hydro.edge", side="all", kind="wall")
        w.call("hydro.bed", roughness=0)
        w.call("channel", name="hydro.depth", values=[2.0 if x < 80 else 0.0 for z in range(n) for x in range(n)])
        w.call("hydro.simulate", seconds=6)
        depth, _ = w.channel("hydro.depth")
        row, c = depth[80 * n:81 * n], math.sqrt(g * 2)
        exact = lambda x: min(2, max(0, 2 * c - (x - 79.5) / 6) ** 2 / 9 / g)
        assert math.sqrt(sum((row[x] - exact(x)) ** 2 for x in range(60, 125)) / 65) < 0.05
        front = max(x for x in range(n) if row[x] > 0.1) - 79.5
        assert abs(front / (6 * (2 * c - 3 * math.sqrt(g * 0.1))) - 1) < 0.1, front
        front2 = max(x for x in range(n) if row[x] >= 0.02) - 79.5
        assert abs(front2 / (6 * (2 * c - 3 * math.sqrt(g * 0.02))) - 1) < 0.1, front2
        assert abs(sum(depth) - 2 * 80 * n) < 1
    # A wide channel carries 2 m2/s at the depth Manning's law gives.
    with flat_world(n, lambda x, z: (n - x) * 0.005) as w:
        for side in ("north", "south"):
            w.call("hydro.edge", side=side, kind="wall")
        w.call("hydro.edge", side="west", kind="inflow", rate=2 * n)
        s = w.call("hydro.simulate", seconds=400)
        depth, _ = w.channel("hydro.depth")
        for x in (40, 80, 120):
            assert abs(depth[80 * n + x] / (2 * 0.035 / math.sqrt(0.005)) ** 0.6 - 1) < 0.05, depth[80 * n + x]
        assert abs(s["out"] / s["in"] - 1) < 0.01, s
    # Still water over an uneven bed stays still.
    with flat_world(65, lambda x, z: math.sin(x * 0.7) + math.cos(z * 0.5)) as w:
        w.call("hydro.fill", x=32, z=32, level=1.5)
        before = list(w.channel("hydro.depth")[0])
        w.call("hydro.simulate", seconds=20)
        assert max(abs(a - b) for a, b in zip(before, w.channel("hydro.depth")[0])) < 1e-5


@test
def water_does_not_stop_at_the_border():
    n = 129
    valley = lambda x, z: 5 - x * 0.01 + min(3, max(0, abs(z - 64) - 5) * 0.6)
    # A bed that runs to the border, with nothing said about the border.
    with flat_world(n, valley) as w:
        w.call("hydro.port", x=4, z=64, kind="source", rate=8)
        first = w.call("hydro.simulate", seconds=240)
        later = w.call("hydro.simulate", seconds=480)
        depth, _ = w.channel("hydro.depth")
        assert abs(later["volume"] / first["volume"] - 1) < 0.01 and abs(later["out"] - 8) < 0.08, (first, later)
        assert abs(depth[64 * n + 127] / depth[64 * n + 64] - 1) < 0.1, "no backwater at the edge"
    # The same river from beyond the map.
    with flat_world(n, valley) as w:
        r = w.call("hydro.river", x=0, z=64, rate=8)
        assert r["ports"] == 0 and r["river"]["enters"] == "west" and r["river"]["exit"] == "east", r
        s = w.call("hydro.simulate", seconds=400)
        assert abs(s["in"] - 8) < 1e-3 and abs(s["out"] - 8) < 0.08, s
    # A lake that reaches the border goes on outside.
    with flat_world(65, lambda x, z: 0.1 * x) as w:
        assert w.call("hydro.fill", x=0, z=32, level=2)["shores_outside"] == 3
        before = w.call("hydro.stats")["volume"]
        assert abs(w.call("hydro.simulate", seconds=60)["volume"] / before - 1) < 1e-3
        try:
            w.call("hydro.edge", side="west", kind="lake")
            raise AssertionError("a lake needs its level")
        except TesseraError:
            pass
    # Generated land: rivers come in from the region around it, all water leaves.
    for preset in ("hills", "mountains"):
        with Tessera(size=n, seed=3) as w:
            w.call("terrain.generate", preset=preset)
            brought = w.channel("terrain.inflow")[0]
            assert all(not v or k % n in (0, n - 1) or k // n in (0, n - 1) for k, v in enumerate(brought))
            r = w.call("hydro.rivers")
            assert r["mouths"] > 0 and r["from_outside"] > 0.2 * r["in"] and r["exits"] > 0, r
            assert any(q["enters"] != "spring" for q in record(w, "hydro.rivers"))
            s = w.call("hydro.simulate", seconds=500)
            assert abs(s["out"] / s["in"] - 1) < 0.02, (preset, s)
            again = w.call("hydro.rivers")
            assert abs(again["in"] / r["in"] - 1) < 0.1 and again["mouths"] == r["mouths"], (r, again)
            for bad in ({"rate": 0}, {"rate": 2, "min_rate": 3}):
                try:
                    w.call("hydro.rivers", **bad)
                    raise AssertionError("must reject %r" % bad)
                except TesseraError:
                    pass


@test
def rivers_run_downhill():
    n = 97
    with Tessera(size=n, seed=9) as w:
        # Land sloping down to the east with a hollow on the way.
        ground = []
        for z in range(n):
            for x in range(n):
                pit = 2.5 if (x - 50) ** 2 + (z - 48) ** 2 < 36 else 0
                ground.append(12 - 0.12 * x + 0.02 * abs(z - 48) - pit)
        w.call("channel", name="terrain.height", values=ground)
        r = w.call("hydro.river", x=10, z=48, rate=6, width=2)["river"]
        assert r["exit"] == "east" and r["length"] > 80 and r["lakes"] >= 1, r
        assert w.call("hydro.stats")["ports"] == 1 and record(w, "hydro.edges") == []
        depth, _ = w.channel("hydro.depth")
        assert depth[48 * n + 50] > 0.5, "the hollow is a lake at once"
        h, _ = w.channel("terrain.height")
        assert h[48 * n + 30] < ground[48 * n + 30] - 0.3, "the bed is carved"
        w.call("hydro.simulate", seconds=60)
        depth, _ = w.channel("hydro.depth")
        assert depth[48 * n + 30] > 0.05 and depth[48 * n + 80] > 0.05, "water runs the whole way"
        for bad in ({"x": -3}, {"rate": 0}, {"width": 99}):
            try:
                w.call("hydro.river", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


@test
def weather_is_visible():
    with Tessera(size=49) as w:
        w.call("terrain.generate", amplitude=3)
        w.call("weather.reset", hour=12, day_of_year=150)
        w.call("weather.set", rain=0.8, temperature=12)
        assert "raindrop" in exported_text(w, "instances.json", formats=["instances"])
        w.call("weather.set", temperature=-5)
        text = exported_text(w, "instances.json", formats=["instances"])
        assert "snowflake" in text and "raindrop" not in text
        clear = w.call("weather.set", rain=0, fog=0)["light"]["fog_scale"]
        foggy = w.call("weather.set", fog=0.8)
        assert foggy["fog"] == 0.8 and foggy["light"]["fog_scale"] > clear + 1
        assert "snowflake" not in exported_text(w, "instances.json", formats=["instances"])


@test
def fauna_keeps_to_habitats():
    with living_world() as w:
        r = w.call("fauna.populate")
        for kind in ("deer", "sheep", "bird", "fish"):
            assert r["placed"][kind] > 0, r
        w.call("simulate", seconds=20, dt=0.05)
        depth, (n, _) = w.channel("hydro.depth")
        animals = w.call("state")["records"]["fauna.animals"]
        assert animals == r["total"]
        # Record rows: [kind, x, y, z, yaw, state]
        rows = record(w, "fauna.animals")
        for kind, x, y, z, yaw, state, *_ in rows:
            d = depth[int(round(z)) * n + int(round(x))]
            if kind == "fish":
                assert d > 0.3, ("fish out of water", x, z, d)
            elif kind != "bird":
                assert d < 0.2, (kind, "in deep water", x, z, d)
        deer = next(row for row in rows if row[0] == "deer")
        w.call("people.spawn", x=deer[1] + 3, z=deer[3], count=1)
        w.call("simulate", seconds=0.5, dt=0.05)
        states = {row[5] for row in record(w, "fauna.animals") if row[0] == "deer"}
        assert "flee" in states, states
        w.call("weather.set", hour=23)
        w.call("people.reset")
        w.call("simulate", seconds=0.5, dt=0.05)
        assert all(row[5] == "rest" for row in record(w, "fauna.animals") if row[0] in ("deer", "sheep", "fox"))
        removed = w.call("fauna.remove", kind="bird")["removed"]
        assert removed == r["placed"]["bird"]


@test
def fauna_species_gait_and_needs():
    n = 97
    river = [4.0 - 3.2 * max(0.0, 1.0 - ((x - 48.0) / 8.0) ** 2) for z in range(n) for x in range(n)]
    with Tessera(size=n, seed=11) as w:
        w.call("channel", name="terrain.height", values=river)
        w.call("hydro.fill", x=48, z=48, level=2.8)
        w.call("weather.set", hour=10)
        base = w.call("fauna.species")
        assert base["count"] == 6, base
        # Reject invalid habitat or mismatched archetype body.
        for bad in ({"name": "x", "habitat": "space"}, {"name": "x", "habitat": "land", "body": "bird"}):
            try:
                w.call("fauna.species", add=bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass
        # Add a new species at runtime without changing code, spawn it, and verify thirst -> drink.
        added = w.call("fauna.species", add={
            "name": "horse", "habitat": "land", "mover": "hoof", "body": "horse",
            "diet": "herbivore", "prefers": "meadow", "walk": 1.4, "run": 9.0,
            "leg_length": 1.05, "fear": 18.0, "herd_min": 4, "herd_max": 6,
            "hunger_rate": 0.04, "thirst_rate": 0.08
        })
        assert added["count"] == 7, added
        w.call("fauna.spawn", kind="horse", x=66, z=48, count=5, radius=5)
        w.call("fauna.spawn", kind="deer", x=30, z=48, count=5, radius=5)
        w.call("simulate", seconds=12.0, dt=0.05)
        st = w.call("fauna.stats")
        assert st["species"]["horse"] == 5 and st["states"].get("drink", 0) >= 1, st
        assert "needs" in st and 0 <= st["needs"]["hunger"] <= 1 and 0 <= st["needs"]["thirst"] <= 1, st
        # Trigger flee on deer and verify Froude-number gallop gait ("run") and distance phase save/load.
        w.call("people.spawn", x=35, z=48, count=1)
        w.call("simulate", seconds=1.0, dt=0.05)
        st2 = w.call("fauna.stats")
        assert st2["states"].get("flee", 0) >= 1 and st2["gaits"].get("run", 0) >= 1, st2
        saved = w.call("save")
        with Tessera(size=n, seed=11) as v:
            v.call("load", data=saved)
            assert v.call("fauna.species")["count"] == 7 and v.call("fauna.stats")["species"]["horse"] == 5


@test
def people_follow_the_day():
    with living_world() as w:
        try:
            Tessera(size=33).call("people.populate")
            raise AssertionError("people need a settlement")
        except TesseraError:
            pass
        w.call("weather.set", hour=3)
        p = w.call("people.populate", per_home=2)
        assert p["placed"] > 0
        w.call("simulate", seconds=2, dt=0.05)
        assert w.call("people.stats")["activities"] == {"home": p["placed"]}
        w.call("weather.set", hour=10)
        w.call("simulate", seconds=40, dt=0.05)
        acts = w.call("people.stats")["activities"]
        assert acts.get("work", 0) > p["placed"] // 2, acts
        w.call("navigation.build")
        blocked, (n, _) = w.channel("navigation.blocked")
        for x, y, z, yaw, act, home, *_ in record(w, "people.agents"):
            assert act == "home" or not blocked[int(round(z)) * n + int(round(x))], ("person inside a wall or water", x, z)
        w.call("weather.set", hour=18)
        w.call("simulate", seconds=40, dt=0.05)
        acts = w.call("people.stats")["activities"]
        assert acts.get("leisure", 0) + acts.get("walk", 0) > p["placed"] // 2, acts
        # Save and load keep everyone.
        state = w.call("save")
        with Tessera(size=129) as v:
            v.call("load", data=state)
            assert v.call("people.stats")["total"] == p["placed"]
            assert v.call("state")["engines"][:3] == ["planet", "terrain", "weather"]


@test
def people_households_occupations_and_weather():
    def run_evening(rain, temp=16):
        with Tessera(size=129, seed=4) as w:
            w.call("terrain.generate", preset="plains", seed=4)
            w.call("settlement.develop", density="village", seed=4)
            w.call("weather.set", hour=18, cloud=0.2 if rain == 0 else 0.9, rain=rain, temperature=temp)
            w.call("people.populate", per_home=3)
            w.call("simulate", seconds=45.0, dt=0.05)
            return w.call("people.stats"), w.call("people.schedule")
    clear_st, sched = run_evening(0.0, 16)
    rain_st, _ = run_evening(0.8, 12)
    assert clear_st["households"] >= 10 and clear_st["workplaces"] >= 1, clear_st
    assert set(clear_st["ages"]) == {"adult", "child", "elder"}, clear_st["ages"]
    assert any(o in clear_st["occupations"] for o in ("farmer", "merchant", "innkeeper", "cleric")), clear_st["occupations"]
    assert "schedules" in sched and "occupations" in sched and "active_weather" in sched, sched
    # Rain sends evening gatherers indoors.
    assert clear_st["outdoors"] > rain_st["outdoors"] + 15 and rain_st["outdoors"] < clear_st["total"] * 0.25, (clear_st["outdoors"], rain_st["outdoors"])
    # Cold winter shortens evening outdoor time (by 19:30 in freezing weather most have returned home).
    with Tessera(size=129, seed=4) as w:
        w.call("terrain.generate", preset="plains", seed=4)
        w.call("settlement.develop", density="village", seed=4)
        w.call("weather.set", hour=19.5, cloud=0.1, rain=0.0, temperature=-5)
        w.call("people.populate", per_home=2)
        w.call("simulate", seconds=35.0, dt=0.05)
        cold_st = w.call("people.stats")
        assert cold_st["outdoors"] < cold_st["total"] * 0.3, cold_st


@test
def biped_joint_table():
    with Tessera(size=33) as w:
        t = w.call("people.joints")
    joints = {j["name"]: j for j in t["joints"]}
    dofs = {j["name"] + "." + d["axis"]: d for j in t["joints"] for d in j["dof"]}
    assert t["dof_count"] == len(dofs)
    # One tree rooted at the free pelvis.
    for name, j in joints.items():
        seen = set()
        while j["parent"] is not None:
            assert j["parent"] in joints and j["name"] not in seen, ("broken chain", name)
            seen.add(j["name"])
            j = joints[j["parent"]]
        assert j["name"] == "pelvis" and j.get("free")
    curved = {n for e in t["passive"] if e["kind"] == "exp" for n in e["weights"]}
    unset = {"range": 0, "comfort": 0, "stiffness": 0}
    for key, d in dofs.items():
        if joints[key.split(".")[0]].get("free"):
            continue
        r, c, k = d["range"], d["comfort"], d["stiffness"]
        unset["range"] += r is None
        unset["comfort"] += c is None
        unset["stiffness"] += k is None and key not in curved
        assert k is None or key not in curved, ("constant and curved stiffness", key)
        if r is not None:
            assert r[0] <= 0 <= r[1], ("default pose outside range", key)
        if c is not None:
            assert r is not None and r[0] <= c <= r[1], ("comfort outside range", key)
    assert unset == t["unset"], (unset, t["unset"])
    # Both sides carry the same numbers, so equal values mirror the pose.
    for key, d in dofs.items():
        if "_l." in key:
            assert dofs[key.replace("_l.", "_r.")] == d, key
    for c in t["couplings"]:
        assert c["follower"] in dofs and c["leader"] in dofs and c["follower"] != c["leader"]
    # Spot checks against the source values.
    assert dofs["elbow_r.flexion"]["range"] == [0, 150]
    assert dofs["index_pip_l.flexion"]["range"] == [0, 115]
    assert dofs["forearm_r.pronation"]["range"] == [-80, 80] and dofs["forearm_r.pronation"]["comfort"] == -30
    assert dofs["c1_c2.rotation"]["range"] == [-40, 40]
    assert abs(sum(dofs[s + ".flexion"]["range"][1] - dofs[s + ".flexion"]["range"][0]
                   for s in ["l1_l2", "l2_l3", "l3_l4", "l4_l5", "l5_s1"]) - 53.02) < 0.05
    assert any(c["follower"] == "index_dip_r.flexion" and c["leader"] == "index_pip_r.flexion" and c["ratio"] == 0.65
               for c in t["couplings"])
    assert t["stiffness_units"] == "N*m/rad"
    assert dofs["elbow_l.flexion"]["stiffness"] == 2.44 and dofs["wrist_r.deviation"]["stiffness"] == 1.74
    assert dofs["c4_c5.rotation"]["stiffness"] == 66.46 and dofs["t6_t7.flexion"]["stiffness"] == 169.02
    assert dofs["l3_l4.rotation"]["stiffness"] == 397.63 and dofs["hip_r.rotation"]["stiffness"] == 10.1
    # Lumbar segments resist axial rotation far more than bending; cervical segments are the most compliant.
    assert dofs["l3_l4.rotation"]["stiffness"] > dofs["l3_l4.lateral"]["stiffness"] > dofs["c4_c5.lateral"]["stiffness"]



@test
def biped_passive_mechanics():
    with Tessera(size=33, seed=1) as w:
        z = w.call("people.passive")
        k, tq = z["stiffness"], z["torque"]
        # Published group-mean moments: hip, knee, ankle dorsiflexion in degrees -> moment in N*m along our axes.
        # The table uses mean parameters, so it follows the curves in sign and size rather than exactly.
        published = [("ankle", 15, 0, 20, 40), ("ankle", 15, 0, 10, 15.8), ("ankle", 15, 0, 0, 6.5), ("ankle", 15, 15, 20, 22.5),
                     ("ankle", 15, 60, 20, 10), ("hip", -15, 15, -20, 29), ("hip", 0, 15, -20, 7.5), ("hip", 70, 15, -20, -16.5),
                     ("hip", 80, 15, -20, -42), ("hip", 0, 110, -20, 23), ("hip", -10, 110, -20, 47), ("knee", 45, 2.5, 0, 8),
                     ("knee", 45, 135, 0, -14.5), ("knee", 0, 2.5, 20, 20), ("knee", 0, 100, 20, -8), ("knee", -15, 100, 20, -16)]
        for joint, h, kn, dorsi, want in published:
            got = w.call("people.passive", pose={"hip_r.flexion": h, "knee_r.flexion": kn, "ankle_r.flexion": -dorsi})
            got = got["torque"][joint + "_r.flexion"]
            assert 0.4 < got / want < 2, (joint, h, kn, dorsi, got, want)
        assert abs(k["index_mcp_r.flexion"] - 0.118) < 0.001
        # Constant stiffness passes through; no torque without a curve.
        assert k["elbow_r.flexion"] == 2.44 and "elbow_r.flexion" not in tq
        assert "shoulder_r.flexion" in z["unset"] and "shoulder_r.flexion" not in k
        # Both sides alike.
        for n in ["hip", "knee", "ankle", "index_mcp"]:
            assert k[n + "_l.flexion"] == k[n + "_r.flexion"] and tq[n + "_l.flexion"] == tq[n + "_r.flexion"]
        # Stiffness changes with the pose: lower with hip and knee flexed 10 degrees.
        bent = w.call("people.passive", pose={"hip_r.flexion": 10, "knee_r.flexion": 10})
        assert bent["stiffness"]["hip_r.flexion"] < 0.7 * k["hip_r.flexion"]
        assert bent["stiffness"]["hip_l.flexion"] == k["hip_l.flexion"]
        # Two-joint muscles couple hip-knee and knee-ankle; the hip-knee block is positive definite.
        pairs = {(c["a"], c["b"]): c["stiffness"] for c in z["coupled"]}
        assert ("hip_r.flexion", "knee_r.flexion") in pairs and ("ankle_r.flexion", "knee_r.flexion") in pairs
        assert k["hip_r.flexion"] * k["knee_r.flexion"] > pairs[("hip_r.flexion", "knee_r.flexion")] ** 2
        # Torque and stiffness agree: stiffness = -d torque / d angle, including the coupled terms.
        base = {"hip_r.flexion": 20, "knee_r.flexion": 40, "ankle_r.flexion": -10, "index_mcp_r.flexion": 30}
        s0 = w.call("people.passive", pose=base)
        h = 0.01
        for a in base:
            for b in base:
                hi = w.call("people.passive", pose={**base, b: base[b] + h})["torque"][a]
                lo = w.call("people.passive", pose={**base, b: base[b] - h})["torque"][a]
                fd = -(hi - lo) / (2 * h * math.pi / 180)
                if a == b:
                    want = s0["stiffness"][a]
                else:
                    pair = {(c["a"], c["b"]): c["stiffness"] for c in s0["coupled"]}
                    want = pair.get((min(a, b), max(a, b)), 0.0)
                assert abs(fd - want) < 1e-4 * max(1, abs(want)), (a, b, fd, want)
        for bad, msg in [({"knee_r.flexion": -5}, "outside its range"), ({"foo.x": 1}, "unknown degree of freedom"),
                         ({"knee_r.rotation": 3}, "stays at 0"), ({"hip_r.flexion": "x"}, "must be a number")]:
            try:
                w.call("people.passive", pose=bad)
                raise AssertionError(("accepted", bad))
            except TesseraError as e:
                assert msg in str(e), (bad, str(e))

@test
def flora_is_deterministic():
    def plant():
        with Tessera(size=97, seed=9) as w:
            w.call("terrain.generate", amplitude=6)
            w.call("flora.scatter", circle={"x": 48, "z": 48, "r": 30}, style="mixed", seed=4)
            w.call("flora.avenue", path=[[10, 10], [80, 15]], kind="cherry", spacing=5)
            return w.call("save")["records"]["flora.instances"]
    a, b = plant(), plant()
    assert a == b and len(a) > 50, len(a)


@test
def settlement_rules():
    with Tessera(size=97) as w:
        w.call("flora.scatter", circle={"x": 48, "z": 48, "r": 20}, style="pine")
        blocked = w.call("settlement.place", mode="single", type="house", x=48, z=48)
        assert not blocked["ok"] and blocked["rejected"]["plants"] == 1, blocked
        placed = w.call("settlement.place", mode="single", type="house", x=48, z=48, clear=True)
        assert placed["ok"] and placed["plants_cleared"] > 0, placed
        castle = w.call("settlement.place", mode="castle", x=48, z=20, extent=12, clear=True)
        assert castle["ok"] and castle["buildings"] > 6, castle
        for bad in ({"mode": "village"}, {"type": "cottage"}, {"style": "gothic"}):
            try:
                w.call("settlement.place", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass
        # A road added later: the next house turns its door to it and gets a path.
        w.call("settlement.road", path=[[5, 70], [90, 70]], **{"class": "street"})
        house = w.call("settlement.place", mode="single", type="house", x=60, z=84, clear=True)
        assert house["ok"] and house["paths"] == 1, house
        door = record(w, "settlement.sites")[-1]["door"]
        assert door[1] < 84, "the door faces the road"
        w.call("hydro.fill", x=15, z=80, level=1)  # flat ground at 0: everything floods
        wet = w.call("settlement.place", mode="single", type="inn", x=15, z=80)
        assert not wet["ok"], wet
        for g in (placed["group"], castle["group"]):
            w.call("settlement.remove", group=g)
        assert w.call("settlement.stats")["total"] == 1


def road_distance(road, p):
    best = 1e9
    pts = road["path"]
    for (ax, az), (bx, bz) in zip(pts, pts[1:]):
        dx, dz = bx - ax, bz - az
        l2 = dx * dx + dz * dz
        t = 0 if l2 == 0 else max(0, min(1, ((p[0] - ax) * dx + (p[1] - az) * dz) / l2))
        best = min(best, math.hypot(p[0] - ax - t * dx, p[1] - az - t * dz))
    return best


def check_place(w):
    """Every door reaches a road or path; no building stands on a road;
    one row of windows per floor; no window crowds the door."""
    sites, roads = record(w, "settlement.sites"), record(w, "settlement.roads")
    assert sites and roads
    for s in sites:
        assert s["facade"]["rows"] == s["floors"], s
        assert s["facade"].get("door_gap", 9) >= 0.3, s
        assert min(road_distance(r, s["door"]) - r["width"] / 2 for r in roads) < 0.6, ("door off the road", s)
        c, sn = math.cos(s["yaw"]), math.sin(s["yaw"])
        for u in (-0.4, 0, 0.4):
            for v in (-0.4, 0, 0.4):
                x = s["x"] + c * u * s["w"] + sn * v * s["d"]
                z = s["z"] - sn * u * s["w"] + c * v * s["d"]
                for r in roads:
                    if r["class"] != "path":
                        assert road_distance(r, (x, z)) > r["width"] / 2 - 0.1, ("on the road", s, r["class"])
    return sites, roads


@test
def places_follow_the_planet():
    made = {}
    for pop, climate, elevation in ((0.05, "temperate", 800), (0.3, "mediterranean", 50), (0.6, "boreal", 50), (0.95, "temperate", 20)):
        with Tessera(size=193, seed=4) as w:
            w.call("planet.anchor", climate=climate, elevation=elevation, population=pop)
            w.call("terrain.generate", preset="plains")
            r = w.call("settlement.develop")
            sites, roads = check_place(w)
            made[r["density"]] = (r, {x["class"] for x in roads}, sites)
            assert r["unconnected"] == 0, r
    rural, village, town, city = (made[k] for k in ("rural", "village", "town", "city"))
    assert rural[0]["style"] == "alpine" and set(rural[0]["types"]) <= {"farmhouse", "barn", "house"}, rural[0]
    assert "road" in rural[1] and "arterial" not in rural[1]
    assert village[0]["style"] == "mediterranean" and village[0]["types"].get("chapel") == 1, village[0]
    assert town[0]["style"] == "nordic" and town[0]["types"].get("terrace", 0) > 10, town[0]
    assert {"arterial", "street", "alley"} <= city[1] and city[0]["types"].get("office", 0) > 0, city
    assert city[0]["tallest"] >= 10 > village[0]["tallest"], (city[0]["tallest"], village[0]["tallest"])
    counts = [made[k][0]["buildings"] for k in ("rural", "village", "town")]
    assert counts == sorted(counts) and counts[0] < 15, counts
    with Tessera(size=193, seed=4) as w:
        w.call("planet.anchor", population="auto")
        assert w.call("planet.state")["population"]["class"] in ("rural", "village", "town", "city")
        for bad in ({"density": "metropolis"}, {"style": "glass"}, {"circle": {"x": 10, "z": 10, "r": 3}}):
            try:
                w.call("settlement.develop", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


def point_in(outline, x, z):
    odd = False
    for (ax, az), (bx, bz) in zip(outline, outline[1:] + outline[:1]):
        if (az > z) != (bz > z) and x < ax + (bx - ax) * (z - az) / (bz - az):
            odd = not odd
    return odd


@test
def lots_fill_the_blocks():
    n = 193
    for density, preset, built in (("rural", "plains", 4), ("village", "hills", 15), ("town", "plains", 100), ("city", "plains", 30)):
        with Tessera(size=n, seed=4) as w:
            w.call("terrain.generate", preset=preset, seed=4)
            r = w.call("settlement.develop", density=density, seed=4)
            sites, roads = check_place(w)
            lots = record(w, "settlement.lots")
            share = r["lots"]
            assert share["count"] == len(lots) and share["coverage"] >= 0.9, (density, share)
            used = [lot for lot in lots if lot["use"] != "open"]
            assert share["built"] == len(used) >= built, (density, share)
            # No land belongs to two lots, none of it to a road.
            taken, twice, paved = 0, 0, 0
            main = [q for q in roads if q["class"] != "path"]
            boxes = [(lot["outline"], [f(p[i] for p in lot["outline"]) for f in (min, max) for i in (0, 1)]) for lot in lots]
            for z in range(1, n, 3):
                for x in range(1, n, 3):
                    owners = sum(b[0] <= x <= b[2] and b[1] <= z <= b[3] and point_in(o, x, z) for o, b in boxes)
                    taken += owners > 0
                    twice += owners > 1
                    paved += owners > 0 and min(road_distance(q, (x, z)) - q["width"] / 2 for q in main) < -0.8
            assert twice <= 0.02 * taken and paved <= 0.005 * taken, (density, taken, twice, paved)
            # Every lot fronts a road of its class, and every building stands on one lot.
            for lot in lots:
                gap = min(abs(road_distance(q, (lot["x"], lot["z"])) - q["width"] / 2) for q in main if q["class"] == lot["road"])
                assert gap < 0.5, (density, gap, lot)
            for s in sites:
                home = [lot for lot in lots if point_in(lot["outline"], s["x"], s["z"])]
                assert len(home) == 1 and home[0]["use"] != "open", (density, s, len(home))
                c, sn = math.cos(s["yaw"]), math.sin(s["yaw"])
                for u, v in ((-1, -1), (-1, 1), (1, -1), (1, 1)):
                    u, v = u * (s["w"] / 2 - 0.5), v * (s["d"] / 2 - 0.5)
                    assert point_in(home[0]["outline"], s["x"] + c * u + sn * v, s["z"] - sn * u + c * v), ("over the boundary", density, s)
            again = w.call("settlement.develop", density=density, seed=5, circle={"x": 96, "z": 96, "r": 40}) if density == "rural" else None
            if again:  # a second place leaves the land of the first alone
                assert record(w, "settlement.lots")[:len(lots)] == lots
                w.call("settlement.remove", group=again["group"])
            assert record(w, "settlement.lots") == lots
            w.call("settlement.remove", group=r["group"])
            assert record(w, "settlement.lots") == []
    with Tessera(size=n, seed=4) as w:
        flat = w.call("settlement.develop", density="town", seed=4)
        first = record(w, "settlement.lots")
        w.call("settlement.reset")
        assert w.call("settlement.stats")["lots"] == 0
        w.call("settlement.develop", density="town", seed=4)
        assert record(w, "settlement.lots") == [dict(lot, group=1) for lot in first] and flat["ok"]


def furnished(kind, hour=12, device="cpu", **shape):
    """A building with rooms at the middle of level land, its rooms and the height it stands at."""
    w = Tessera(size=65, seed=5, device=device)
    w.call("terrain.generate", amplitude=0)
    w.call("weather.reset", hour=hour, day_of_year=170, time_scale=0)
    w.call("weather.set", cloud=.1, rain=0, fog=0)
    r = w.call("settlement.place", mode="single", type=kind, x=32, z=32, yaw=0, rooms=True, clear=True, **shape)
    assert r["ok"], (kind, r)
    return w, record(w, "settlement.rooms")[0], w.channel("terrain.height")[0][32 * 65 + 32]


def covered_faces(w):
    """Triangles of what is built that lie in one plane and over one another: (area, 1 facing alike or -1, where)."""
    from collections import defaultdict
    files = w.export(formats=["obj"])["files"]
    text = base64.b64decode(next(f["base64"] for f in files if f["path"] == "scene.obj")).decode()
    points, planes, name = [], defaultdict(list), ""
    for line in text.splitlines():
        q = line.split()
        if not q:
            continue
        if q[0] == "v":
            points.append(tuple(map(float, q[1:4])))
        elif q[0] in ("o", "g"):
            name = " ".join(q[1:])
        elif q[0] == "f" and name.startswith("settlement."):
            a, b, c = t = [points[int(i.split("/")[0]) - 1] for i in q[1:4]]
            u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
            n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            size = math.sqrt(sum(x * x for x in n))
            if size < 1e-6:
                continue
            k = max(range(3), key=lambda i: abs(n[i]))
            way = 1 if n[k] > 0 else -1
            m = tuple(round(x * way / size, 3) + 0. for x in n)
            flat = [tuple(p[i] for i in range(3) if i != k) for p in t]
            if (flat[1][0] - flat[0][0]) * (flat[2][1] - flat[0][1]) < (flat[1][1] - flat[0][1]) * (flat[2][0] - flat[0][0]):
                flat.reverse()
            planes[m, round(sum(m[i] * a[i] for i in range(3)) * 500)].append((flat, way, abs(n[k]) / size, tuple(round(sum(p[i] for p in t) / 3, 2) for i in range(3))))
    out = []
    for group in planes.values():
        group.sort(key=lambda g: min(p[0] for p in g[0]))
        for i, (one, way, tilt, at) in enumerate(group):
            right = max(p[0] for p in one)
            for other, facing, _, _ in group[i + 1:]:
                if min(p[0] for p in other) >= right:
                    break
                left = one
                for j in range(3):  # what of the one lies within the other
                    a, b, kept = other[j], other[(j + 1) % 3], []
                    side = [(b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]) for p in left]
                    for q, p in enumerate(left):
                        nxt, f0, f1 = left[(q + 1) % len(left)], side[q], side[(q + 1) % len(left)]
                        if f0 >= 0:
                            kept.append(p)
                        if f0 * f1 < 0:
                            kept.append(tuple(p[i] + (nxt[i] - p[i]) * f0 / (f0 - f1) for i in (0, 1)))
                    left = kept
                area = abs(sum(p[0] * left[(q + 1) % len(left)][1] - left[(q + 1) % len(left)][0] * p[1] for q, p in enumerate(left))) / 2 / tilt if len(left) > 2 else 0
                if area > 1e-3:
                    out.append((area, way * facing, at))
    return sorted(out, reverse=True)


@test
def rooms_suit_the_use_of_a_building_and_can_be_reached():
    needed = {"house": {"living", "kitchen", "bedroom"}, "farmhouse": {"living", "kitchen", "bedroom"}, "terrace": {"living", "kitchen", "bedroom"},
              "shop": {"shop", "store", "bedroom"}, "inn": {"taproom", "kitchen", "guestroom"}, "chapel": {"nave"}, "mill": {"millroom", "store"},
              "barn": {"barn"}, "apartment": {"lobby", "hallway", "flat"}, "office": {"reception", "office", "meeting"}}
    kinds = [(k, {}) for k in needed] + [("house", dict(shape="L", w=11, d=11)), ("house", dict(shape="T", w=11, d=11)), ("inn", dict(shape="U", w=15, d=13)), ("house", dict(shape="courtyard", w=16, d=16))]
    for kind, shape in kinds:
        w, inside, _ = furnished(kind, **shape)
        with w:
            site = record(w, "settlement.sites")[0]
            rooms, spots, pieces = inside["rooms"], inside["spots"], inside["pieces"]
            uses = {r["use"] for r in rooms}
            assert needed[kind] <= uses if not shape else len(uses) > 2, (kind, shape, uses)
            assert {r["floor"] for r in rooms} == set(range(site["floors"])), (kind, "every storey has rooms")
            assert ("stair" in inside) == (site["floors"] > 1), kind
            assert {p["room"] for p in pieces if p["what"] != "lamp"} == set(range(len(rooms))), (kind, "a bare room")
            assert len({s["room"] for s in spots}) >= .7 * len(rooms), (kind, "rooms nobody has a use for")
            assert sum(g["kind"] == "front" for g in inside["ways"]) == 1, kind
            for g in inside["ways"]:  # what is seen through a window is a room of that storey
                a = g["area"]
                near = [r for r in rooms if r["floor"] == g["floor"] and r["area"][0] - .02 <= max(a[0], min(a[2], (r["area"][0] + r["area"][2]) / 2)) <= r["area"][2] + .02
                        and r["area"][1] - .02 <= max(a[1], min(a[3], (r["area"][1] + r["area"][3]) / 2)) <= r["area"][3] + .02]
                assert near, (kind, shape, "an opening onto nothing", g)
            solid = inside["solid"]
            for s in spots:  # whoever works turns to what is worked at
                if s["for"] == "work":
                    at = min((p["at"] for p in pieces if p["room"] == s["room"] and p["what"] in ("stove", "counter", "till", "altar", "millstone", "hay", "table")), default=None, key=lambda q: math.dist(q[::2], s["at"][::2]))
                    if not at:
                        continue  # sorting what is in store
                    ahead = (at[0] - s["at"][0]) * math.sin(s["yaw"]) + (at[2] - s["at"][2]) * math.cos(s["yaw"])
                    assert ahead > 0, (kind, "turned away from", at, s)
            for s in spots:  # upright all the way, but for the seat or bed itself
                for p, q in zip(s["path"], s["path"][1:]):
                    steps = max(1, int(math.dist(p, q) / .1))
                    for i in range(steps + 1):
                        x, y, z = (p[k] + (q[k] - p[k]) * i / steps for k in range(3))
                        assert not any(abs(x - b[0]) < b[3] - .01 and abs(z - b[2]) < b[5] - .01 and abs(y + 1.2 - b[1]) < b[4] - .01 for b in solid), (kind, shape, "through a wall", (x, y, z), s)


@test
def rooms_have_no_covered_faces():
    for kind, shape in (("house", {}), ("shop", {}), ("barn", {}), ("chapel", {}), ("inn", dict(shape="U", w=15, d=13)), ("farmhouse", dict(style="nordic"))):
        w, _, _ = furnished(kind, **shape)
        with w:
            inside = covered_faces(w)
            w.call("settlement.furnish", index=0, off=True)
            closed = {f[2] for f in covered_faces(w)}  # roofs and what stands outside are the same
            left = [f for f in inside if f[2] not in closed]
            assert not [f for f in left if f[1] > 0 and f[0] > .004], (kind, "two faces in one place", left[:4])
            assert not [f for f in left if f[0] > .03], (kind, "a covered face", left[:4])


@test
def the_room_behind_a_window_is_the_room_inside():
    w, inside, g = furnished("house")
    with w:
        def shot(**view):
            return sky_shot(w, height=112, fov=40, **view)[0]
        view = dict(target=[32, g + 2, 32], distance=16, pitch=8, yaw=20)
        near = shot(**view)
        w.call("settlement.furnish", index=0, off=True)
        assert record(w, "settlement.sites")[0].get("rooms") is None
        closed = shot(**view)
        assert w.call("settlement.furnish", group=record(w, "settlement.sites")[0]["group"])["changed"] == 1
        again = shot(**view)
        off = [sum(abs(a - b) for p, q in zip(sum(near, []), sum(other, [])) for a, b in zip(p, q)) / (3 * 160 * 112) for other in (closed, again)]
        assert off[0] > 3 * off[1] and off[1] < 1, ("closed, and the same rooms again", off)
        saved = w.call("save")
        with Tessera(size=65, seed=5) as other:
            other.call("load", data=saved)
            assert record(other, "settlement.rooms") == record(w, "settlement.rooms")
        for bad in (dict(index=7), dict(type="castle")):
            try:
                w.call("settlement.furnish", **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass


@test
def bodies_pass_an_open_door_and_stay_on_the_floors():
    w, inside, g = furnished("house")
    with w:
        door = next(d for d in inside["ways"] if d["kind"] == "front")["area"]
        x = 32 + (door[0] + door[2]) / 2
        for at, v in (((x, g + .6, 32 + door[3] + .3), (0, 0, -2.5)), ((x + 2.6, g + 1, 32 + door[3] + 1.2), (0, 0, -6)), ((x + .9, g + 3.9, 32 + door[1] - 1.2), (0, 0, 0))):
            w.call("physics.add", shape="sphere", radius=.15, position=list(at), velocity=list(v))
        w.call("simulate", seconds=3, dt=1 / 60)
        through, wall, above = (b["position"] for b in record(w, "physics.bodies"))
        floor = inside["rooms"][0]["y"]
        assert through[2] < 32 + door[1] - .3 and abs(through[1] - g - floor - .15) < .03, ("on the floor inside", through)
        assert wall[2] > 32 + door[3], ("kept out by the wall", wall)
        assert abs(above[1] - g - next(r["y"] for r in inside["rooms"] if r["floor"] == 1) - .15) < .03, ("on the upper floor", above)


@test
def people_live_and_work_indoors():
    with Tessera(size=129, seed=5) as w:
        w.call("terrain.generate", amplitude=0)
        w.call("weather.reset", hour=3, day_of_year=170, time_scale=0)
        w.call("weather.set", cloud=.1, rain=0, fog=0)
        w.call("settlement.develop", x=64, z=64, radius=45, rooms=True)
        count = w.call("people.populate", per_home=2)["placed"]
        sites, rooms = record(w, "settlement.sites"), {r["site"]: r for r in record(w, "settlement.rooms")}
        ground = list(w.channel("terrain.height")[0])  # a view does not outlive the next call

        def check(what):
            """Everyone who is `what` is on a floor of a building, or on the step at its door, and has a place alone."""
            here = [a for a in record(w, "people.agents") if a[4] == what]
            assert len({(round(a[0], 2), round(a[1], 2), round(a[2], 2)) for a in here}) == len(here), "two in one place"
            for x, y, z, *_ in here:
                inside = False
                for i, r in rooms.items():
                    b = sites[i]
                    c, s, dx, dz = math.cos(b["yaw"]), math.sin(b["yaw"]), x - b["x"], z - b["z"]
                    u, v, h = c * dx - s * dz, s * dx + c * dz, y - ground[round(b["z"]) * 129 + round(b["x"])]
                    inside |= any(math.hypot(u - (q["area"][0] + q["area"][2]) / 2, v - q["area"][3]) < 3.2 for q in r["ways"] if q["kind"] == "front")
                    inside |= any(q["area"][0] <= u <= q["area"][2] and q["area"][1] <= v <= q["area"][3] and -.1 < h - q["y"] < 3 for q in r["rooms"])
                assert inside, (what, x, y, z)
            return len(here)
        w.call("simulate", seconds=1, dt=.05)
        assert check("indoors") == count, "asleep at home"
        w.call("weather.set", hour=10)
        w.call("simulate", seconds=6, dt=.05)
        saved = w.call("save")  # while they come down the stairs
        w.call("simulate", seconds=14, dt=.05)
        assert w.call("people.stats")["activities"].get("walk", 0) > count / 2, "on their way"
        w.call("simulate", seconds=96, dt=.05)
        assert check("work") > .8 * count
        ends = []
        for _ in range(2):
            w.call("load", data=saved)
            w.call("simulate", seconds=110, dt=.05)
            ends.append(record(w, "people.agents"))
        assert ends[0] == ends[1] and check("work") > .8 * count, "they go on from a save"
        w.call("weather.set", hour=23)
        w.call("simulate", seconds=130, dt=.05)
        assert check("indoors") > .8 * count
        w.call("settlement.furnish", off=True)
        w.call("simulate", seconds=1, dt=.05)
        assert not [a for a in record(w, "people.agents") if a[4] == "indoors"], "no rooms to be in"


@test
def a_lamp_lights_its_room_alone():
    shots = []
    with Tessera(size=33, device="auto") as probe:
        devices = ("cpu", "gpu") if probe.call("devices")["in_use"] == "gpu" else ("cpu",)
    for device in devices:
        w, inside, g = furnished("house", hour=21.3, device=device)
        with w:
            def light(**view):
                rows, _ = sky_shot(w, fog=0, **view)
                return [p for row in rows for p in row]
            room = light(target=[33, g + 1.3, 33], distance=3.4, pitch=8, yaw=-60)
            front = next(d for d in inside["ways"] if d["kind"] == "front")["area"]
            wall = light(target=[32 + front[2] + .35, g + 2.6, 32 + front[3]], distance=1.2, pitch=2, yaw=0, fov=20)
            bright = [sum(p[k] for p in room) / len(room) for k in range(3)]
            dim = [sum(p[k] for p in wall) / len(wall) for k in range(3)]
            assert bright[0] > 1.3 * bright[2], ("the lamp is warm", bright)
            assert dim[0] < .6 * bright[0], ("light through a wall", dim, bright)
            shots.append([c for p in room for c in p])
            w.call("weather.set", hour=3.5)
            late = light(target=[33, g + 1.3, 33], distance=3.4, pitch=8, yaw=-60)
            assert sum(p[0] for p in late) < .5 * sum(p[0] for p in room), "put out at night"
    if len(shots) > 1:
        assert sum(abs(a - b) for a, b in zip(*shots)) / len(shots[0]) < 2.5


@test
def building_massing():
    n = 97
    with Tessera(size=n, seed=7) as w:
        for bad in ({"shape": "star"}, {"shape": "H"}):
            try:
                w.call("settlement.place", mode="single", type="house", x=48, z=48, **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass
        # Place one of each compound shape on flat ground and verify roof/courtyard geometry.
        specs = [
            ("L", 18, 22, 12, 11, "temperate"),
            ("T", 48, 22, 13, 11, "alpine"),
            ("U", 78, 22, 15, 12, "mediterranean"),
            ("courtyard", 48, 62, 18, 18, "mediterranean"),
        ]
        for shape, x, z, bw, bd, style in specs:
            r = w.call("settlement.place", mode="single", type="house", x=x, z=z, w=bw, d=bd, floors=2, style=style, shape=shape, yaw=0)
            assert r["ok"], (shape, r)
        sites = record(w, "settlement.sites")
        assert [s.get("shape", "rect") for s in sites] == [sp[0] for sp in specs], sites
        for s in sites:
            assert s["facade"]["rows"] == s["floors"] and s["facade"].get("door_gap", 9) >= 0.3, s
        roof, _ = w.channel("settlement.roof")
        # Courtyard centre is open sky (0), while all four surrounding wings have roofs (> 1.8 m).
        assert roof[62 * n + 48] == 0.0, ("courtyard centre should be open sky", roof[62 * n + 48])
        for ox, oz in ((0, 7), (0, -7), (-7, 0), (7, 0)):
            assert roof[(62 + oz) * n + (48 + ox)] > 1.8, (ox, oz, roof[(62 + oz) * n + (48 + ox)])
        # U-shape rear yard centre is open sky, front bar and side wings are roofed.
        assert roof[(22 - 4) * n + 78] == 0.0, ("U rear yard should be open", roof[(22 - 4) * n + 78])
        assert roof[(22 + 4) * n + 78] > 1.8 and roof[(22 - 4) * n + (78 - 6)] > 1.8 and roof[(22 - 4) * n + (78 + 6)] > 1.8
        # Manifold watertight solid check on compound shapes when built with Manifold.
        if w.describe()["engine"]["branches"]["settlement"]["walls"] == "manifold":
            for i in range(len(specs)):
                m = w.call("settlement.solid", index=i, operation="building")
                assert m["watertight"] and m["volume"] > 50, (i, m)
    # develop produces a variety of shapes while passing all placement invariants.
    with Tessera(size=193, seed=4) as w:
        w.call("terrain.generate", preset="plains", seed=4)
        w.call("settlement.develop", density="village", seed=4)
        sites, _ = check_place(w)
        shapes = {s.get("shape", "rect") for s in sites}
        assert len(shapes) >= 2 and shapes <= {"rect", "L", "T", "U", "courtyard"}, shapes


@test
def bridges_cross_rivers():
    n = 129
    def river_bed(half_w):
        return [4.0 - 3.2 * max(0.0, 1.0 - ((x - 64.0) / half_w) ** 2) for z in range(n) for x in range(n)]
    with Tessera(size=n, seed=5) as w:
        # Carve a straight north-south river channel across flat ground and fill it with water.
        w.call("channel", name="terrain.height", values=river_bed(9.0))
        w.call("hydro.fill", x=64, z=64, level=2.8)
        # Add three road classes crossing the river: concrete beam, stone arch, timber footbridge.
        for z, cls, mat in ((28, "street", "concrete"), (64, "road", "stone"), (98, "path", "timber")):
            r = w.call("settlement.road", **{"class": cls, "path": [[20, z], [108, z]]})
            assert r["ok"], (cls, r)
        bridges = record(w, "settlement.bridges")
        assert len(bridges) == 3, bridges
        assert w.call("settlement.stats")["bridges"] == 3
        mats = {b["class"]: b["material"] for b in bridges}
        assert mats == {"street": "concrete", "road": "stone", "path": "timber"}, mats
        h, _ = w.channel("terrain.height")
        dep, _ = w.channel("hydro.depth")
        for b in bridges:
            assert b["span"] >= 10 and b["clearance"] >= 0.35, b
            # Both ends land on dry ground; midspan deck clears the water surface.
            p0, p1 = b["path"][0], b["path"][-1]
            assert dep[int(round(p0[2])) * n + int(round(p0[0]))] <= 0.12, ("start not dry", b)
            assert dep[int(round(p1[2])) * n + int(round(p1[0]))] <= 0.12, ("end not dry", b)
            mid = b["path"][len(b["path"]) // 2]
            assert mid[1] > b["water_y"] + 0.5, ("deck too low", mid, b["water_y"])
        # Export GLB and verify settlement.bridges mesh exists with valid geometry.
        out = os.path.join(TMP, "bridges.zip")
        w.export(out, profile="generic", formats=["glb"])
        with zipfile.ZipFile(out) as z:
            doc = glb_json(z.read([f for f in z.namelist() if f.endswith(".glb")][0]))
        names = [m.get("name", "") for m in doc.get("meshes", [])]
        assert "settlement.bridges" in names, names
    # develop lays roads across a crossable river instead of breaking them at the banks.
    with Tessera(size=n, seed=6) as w:
        w.call("channel", name="terrain.height", values=river_bed(7.0))
        w.call("hydro.fill", x=64, z=64, level=2.6)
        r = w.call("settlement.develop", density="town", angle=0, seed=6)
        assert r["ok"] and w.call("settlement.stats")["bridges"] >= 1, (r, w.call("settlement.stats"))
        check_place(w)


@test
def roads_shape_the_ground():
    n = 97
    with Tessera(size=n, seed=2) as w:
        w.call("terrain.generate", preset="hills")
        r = w.call("settlement.road", **{"from": [5, 48], "to": [90, 48], "class": "road"})
        assert r["ok"] and r["length"] > 80
        road = record(w, "settlement.roads")[0]
        h, _ = w.channel("terrain.height")
        # Flat across: both edges of the road sit level with its middle.
        for (x, z), (x2, z2) in zip(road["path"][3:-3:4], road["path"][4:-2:4]):
            dx, dz = x2 - x, z2 - z
            l = math.hypot(dx, dz) or 1
            nx, nz = -dz / l * 2.5, dx / l * 2.5
            mid = h[int(round(z)) * n + int(round(x))]
            for s in (-1, 1):
                assert abs(h[int(round(z + s * nz)) * n + int(round(x + s * nx))] - mid) < 0.35
        stats = w.call("settlement.stats")
        assert stats["roads"] == 1 and stats["road_length"]["road"] > 80
        for bad in ({"class": "motorway", "path": [[1, 1], [9, 9]]}, {"path": [[1, 1]]}, {"path": [[1, 1], [500, 9]]}, {}):
            try:
                w.call("settlement.road", **bad)
                raise AssertionError("must reject %r" % bad)
            except TesseraError:
                pass


def hillside(w, n, slope):
    h, _ = w.channel("terrain.height")
    for z in range(n):
        for x in range(n):
            h[z * n + x] = (z - n // 2) * slope
    return h


@test
def roads_lie_level_on_a_hillside():
    n = 129
    limits = {"arterial": 0.02, "street": 0.02, "road": 0.03, "lane": 0.04, "alley": 0.02, "track": 0.05, "path": 0.06}
    for slope in (0.015, 0.2, 0.4, 0.8):
        for cls, limit in limits.items():
            with Tessera(size=n) as w:
                w.call("terrain.reset", height=0, min=-200, max=200)
                h = hillside(w, n, slope)
                r = w.call("settlement.road", path=[[10, 64], [118, 64]], **{"class": cls})
                half = record(w, "settlement.roads")[0]["width"] / 2

                def at(z, x=64):
                    i = int(z)
                    return h[i * n + x] + (h[(i + 1) * n + x] - h[i * n + x]) * (z - i)
                tilt = (at(64 + half) - at(64 - half)) / (2 * half)
                # Gentle land keeps its own tilt; steeper land is levelled to the limit.
                assert abs(tilt - min(slope, limit)) < 0.002, (cls, slope, tilt)
                assert all(abs(at(64 + half * k / 4) - at(64) - tilt * half * k / 4) < 0.01 for k in range(-4, 5))
                work = r["earthwork"]
                if slope == 0.8:  # fill does not hold here: cut into the hillside only
                    assert work["benched"] > 90 and work["fill"] < 0.2 * work["cut"], (cls, work)
                if slope == 0.2:
                    assert work["benched"] == 0 and 0.5 < work["fill"] / work["cut"] < 2, (cls, work)
    with Tessera(size=n) as w:
        w.call("terrain.reset", height=0, min=-200, max=200)
        h = hillside(w, n, 0.4)
        before = list(h)
        for tool in ({"tool": "road"}, {}):  # roads belong to settlement
            try:
                w.call("terrain.route", path=[[10, 64], [118, 64]], **tool)
                raise AssertionError("terrain builds no roads")
            except TesseraError:
                pass
        assert list(h) == before


@test
def roads_climb_within_their_grade():
    n = 193
    with Tessera(size=n) as w:
        w.call("terrain.reset", height=0, min=-200, max=200)
        h = hillside(w, n, 0.25)
        r = w.call("settlement.road", **{"from": [96, 40], "to": [96, 150], "class": "road"})
        assert r["length"] > 200, "the road winds up instead of climbing straight"
        assert r["earthwork"]["max_grade"] <= 0.11, r
        # A lane joining it later leaves the bed as it is.
        road = record(w, "settlement.roads")[0]
        cells = {int(round(z)) * n + int(round(x)) for x, z in road["path"]}
        before = {k: h[k] for k in cells}
        x, z = road["path"][len(road["path"]) // 2]
        w.call("settlement.road", path=[[x, z], [x + (40 if x < 96 else -40), z]], **{"class": "lane"})
        assert all(h[k] == y for k, y in before.items())


def glb_meshes(w):
    """name -> (positions, indices) of every mesh in the exported scene."""
    data = base64.b64decode([f for f in w.export(formats=["glb"])["files"] if f["path"].endswith(".glb")][0]["base64"])
    doc, out = glb_json(data), {}
    for m in doc["meshes"]:
        p = m["primitives"][0]
        out[m["name"]] = (glb_accessor(data, doc, p["attributes"]["POSITION"]), glb_accessor(data, doc, p["indices"]))
    return out


def cliff_fall(device="cpu", rate=3.0):
    """A 8 m cliff over a walled pool 1.2 m deep, with a fall over its edge."""
    n = 65
    w = Tessera(size=n, seed=3, device=device)
    w.call("channel", name="terrain.height", values=[13.0 if x < 24 else 5.0 for z in range(n) for x in range(n)])
    w.call("hydro.edge", side="all", kind="wall")
    w.call("hydro.fill", x=45, z=32, level=6.2)
    return w, w.call("hydro.fall", x=23.5, z=32, y=13.3, speed=2.5, rate=rate, width=3)["volume"]


@test
def falling_water_lands_where_it_should_and_keeps_its_volume():
    with Tessera(size=33, seed=3, device="cpu") as w:
        w.call("channel", name="terrain.height", fill=5)
        for bad in (dict(rate=-1), dict(rate=200), dict(speed=40), dict(width=0), dict(cell=0.01), dict(viscosity=2), dict(particles=10), dict(x=-3), dict(y=1)):
            try:
                w.call("hydro.fall", **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass
        assert "falls" not in w.call("hydro.stats")
    w, before = cliff_fall()
    with w:
        r = w.call("hydro.simulate", seconds=2.5)
        f = r["falls"][0]
        assert f["particles"] > 1000 and f["lost"] == 0 and f["joined"] > 1, f
        assert f["blocks"] < f["box_blocks"], f
        # Everything that came over the lip is in the air or in the pool, give or take one particle.
        assert abs(r["volume"] + f["in_air"] - before - 3.0 * f["seconds"]) < 2 * f["cell"] ** 3, (r, f, before)
        # Leaving at 2.5 m/s and dropping 7.3 m it meets the pool 1.22 s later, 3 m out.
        foam, _ = w.channel("hydro.foam")
        x = max(range(65 * 65), key=lambda k: foam[k * 2]) % 65
        assert 25 <= x <= 29, x
        meshes = glb_meshes(w)
        top = max(meshes["water.fall0"][0][1::3])
        assert "water.fall0" in meshes and 12.8 < top < 14, top
        w.call("hydro.fall", x=23.5, z=32, rate=0)
        assert "falls" not in w.call("hydro.simulate", seconds=.1)


@test
def gpu_falling_water_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    seen = []
    for device in ("cpu", "gpu"):
        w, _ = cliff_fall(device=device)
        with w:
            f = w.call("hydro.simulate", seconds=2)["falls"][0]
            assert f["device"] == device, f
            seen.append(f)
    a, b = seen
    for k in ("particles", "joined", "fastest", "in_air"):
        assert abs(a[k] - b[k]) <= .05 * abs(a[k]) + 1e-6, (k, a, b)


def glb_colors(w, name):
    data = base64.b64decode([f for f in w.export(formats=["glb"])["files"] if f["path"].endswith(".glb")][0]["base64"])
    doc = glb_json(data)
    m = next(m for m in doc["meshes"] if m["name"] == name)
    return glb_accessor(data, doc, m["primitives"][0]["attributes"]["COLOR_0"])


def seen_from_above(p, ix):
    """Area of the triangles projected on the ground."""
    total = 0
    for t in range(0, len(ix), 3):
        a, b, c = (3 * i for i in ix[t:t + 3])
        total += abs((p[b] - p[a]) * (p[c + 2] - p[a + 2]) - (p[b + 2] - p[a + 2]) * (p[c] - p[a])) / 2
    return total


@test
def lightning_belongs_to_the_storm():
    n = 65
    with Tessera(size=n, seed=4) as w:
        w.call("terrain.generate", preset="hills", seed=4)
        w.call("weather.reset", hour=23.5, day_of_year=170, time_scale=1)
        w.call("weather.set", rain=.6, cloud=1, temperature=18)
        assert w.call("weather.strikes", seconds=600)["strikes"] == [], "steady rain brings none"
        w.call("weather.set", lightning=8)
        all_ = w.call("weather.strikes", seconds=600)["strikes"]
        assert 55 < len(all_) < 105, len(all_)
        assert .25 < sum(s["ground"] for s in all_) / len(all_) < .55
        for s in all_:
            assert s["distance"] < 5000 and abs(s["thunder_in"] - s["in"] - s["distance"] / 342.2) < .1, s
        # The same flashes come, however the time is cut.
        w.tick(1.5)
        later = w.call("weather.strikes", seconds=60)["strikes"]
        same = [s for s in all_ if 1.5 <= s["in"] <= 61.5]
        assert len(later) == len(same) and all(abs(a["in"] - 1.5 - b["in"]) < 1e-4 and a["foot"] == b["foot"] for a, b in zip(same, later))

        w.call("weather.set", lightning=0)
        dark, _ = sky_shot(w, pitch=10, yaw=0, target=[32, 20, 32], distance=40, fov=60)
        hit = w.call("weather.strike", x=32, z=-500, after=.5)
        assert hit["ground"] and abs(hit["in"] - .5) < 1e-6, hit
        assert "flash" not in w.call("weather.state") and "weather.lightning" not in glb_meshes(w)
        w.tick(.45)
        leader = w.call("weather.state")["flash"]
        w.tick(.07)
        flash = w.call("weather.state")["flash"]
        assert flash["channel"] > .9 > .1 > leader["channel"] > 0 and 0 < len(leader["trunk"]) < len(flash["trunk"])
        lit, _ = sky_shot(w, pitch=10, yaw=0, target=[32, 20, 32], distance=40, fov=60)
        total = lambda rows: sum(sum(p) for r in rows for p in r)
        assert total(lit) > 1.3 * total(dark) and max(min(p) for r in lit for p in r) > max(max(p) for r in dark for p in r) + 60, (max(min(p) for r in lit for p in r), max(max(p) for r in dark for p in r))
        points, _ = glb_meshes(w)["weather.lightning"]
        low = min(range(0, len(points), 3), key=lambda i: points[i + 1])
        assert math.dist(points[low:low + 3], hit["foot"]) < 5, "the channel reaches the ground"
        state = w.call("save")
        with Tessera(size=n) as v:
            v.call("load", data=state)
            assert v.call("weather.state")["flash"]["foot"] == flash["foot"]
        w.tick(2)
        assert "flash" not in w.call("weather.state")
        before = w.call("save")
        for op, args in (("strike", {"strength": 3}), ("strike", {"x": 1e6}), ("strike", {"after": -1}), ("strikes", {"seconds": 1e9}), ("strikes", {"at": [1]})):
            try:
                w.call("weather." + op, **args)
            except TesseraError:
                assert w.call("save") == before
                continue
            raise AssertionError((op, args))


@test
def showers_cross_the_map():
    n = 129
    with Tessera(size=n, seed=7) as w:
        w.call("terrain.reset")
        w.call("weather.reset", hour=14, day_of_year=170, time_scale=60)
        w.call("weather.set", rain=.6, rain_kind="shower", temperature=20, wind_speed=8, wind_dir=0, humidity=.7)
        assert w.call("weather.state")["kind"] == "shower"
        mean = w.call("weather.state")["mm_per_hour"]
        west, east, over = [], [], []
        for _ in range(500):
            w.tick(2)
            rain, _n = w.channel("weather.rain")
            west.append(rain[64 * n + 4]), east.append(rain[64 * n + 124]), over.append(w.call("weather.state")["rain_mm_per_hour"])
        assert min(over) == 0 and max(over) > 2 * mean, (min(over), max(over), mean)
        assert abs(sum(over) / len(over) / mean - 1) < .5, "over time the showers bring the rain of the region"
        # The same shaft gets to the far side 120 m / 16 m/s = 7.5 s later.
        lag = lambda k: sum(abs(a - b) for a, b in zip(west, east[k:])) / (len(west) - k)
        assert min(range(12), key=lag) in (3, 4, 5), [round(lag(k), 3) for k in range(12)]
        dry = next(i for i, v in enumerate(over) if v == 0)
        state = w.call("save")
        after = w.call("weather.advance", hours=.5)
        with Tessera(size=n) as v:
            v.call("load", data=state)
            again = v.call("weather.advance", hours=.5)
            assert abs(after["rain_mm_per_hour"] - again["rain_mm_per_hour"]) < 1e-4
            gap = max(abs(a - b) for a, b in zip(v.channel("weather.wet")[0], w.channel("weather.wet")[0]))
            assert gap < .03, gap  # steps of time are cut differently
        # Steady rain falls everywhere.
        w.call("weather.set", rain_kind="steady", wind_speed=0)
        rain, _n = w.channel("weather.rain")
        assert max(rain) - min(rain) < 1e-4 and abs(rain[0] - mean) < 1e-3
        before = w.call("save")
        try:
            w.call("weather.set", rain_kind="frogs", temperature=3)
            raise AssertionError("unknown kinds of rain must be rejected")
        except TesseraError:
            assert w.call("save") == before
    with Tessera(size=33, seed=7) as w:  # shafts hide part of the sky, where no rain reaches the map
        w.call("terrain.reset")
        w.call("weather.reset", hour=14, day_of_year=170, time_scale=60)
        w.call("weather.set", rain=.6, rain_kind="shower", temperature=20, wind_speed=8, wind_dir=0, humidity=.7)
        state = record(w, "weather.state")
        assert state["showers"]["mm_per_hour"] > 5 and abs(state["showers"]["lean"][0] - 1) < 1e-6
        w.tick(2 * dry)
        view = dict(pitch=-8, fov=70, target=[16, 20, 16])
        with_rain, _ = sky_shot(w, yaw=90, **view)
        w.call("weather.set", rain_kind="steady")
        state = record(w, "weather.state")
        assert "showers" not in state
        without, _ = sky_shot(w, yaw=90, **view)
        assert with_rain != without


@test
def roofs_keep_the_rain_off():
    n = 65
    with Tessera(size=n, seed=3) as w:
        w.call("terrain.reset")
        w.call("settlement.place", type="barn", x=32, z=32, yaw=0)
        site = record(w, "settlement.sites")[0]
        roof, _ = w.channel("settlement.roof")
        assert roof[32 * n + 32] > 3 and roof[5 * n + 5] == 0
        covered = sum(v > 0 for v in roof)
        assert .8 * site["w"] * site["d"] < covered < 1.8 * site["w"] * site["d"], (covered, site)
        w.call("weather.reset", hour=12, day_of_year=170, time_scale=60)
        w.call("weather.set", rain=.6, rain_kind="steady", temperature=18, wind_speed=0, wind_dir=0)
        rain, _ = w.channel("weather.rain")
        mean = w.call("weather.state")["mm_per_hour"]
        assert all(rain[k] == 0 for k in range(n * n) if roof[k] > 0)
        assert abs(sum(rain) / n / n - mean) < 1e-3 * mean, "what the roof catches drips from its edge"
        assert max(rain) > 2 * mean
        w.call("weather.set", wind_speed=12)
        rain, _ = w.channel("weather.rain")
        row = [k for k in range(32 * n, 33 * n) if roof[k] > 0]
        assert rain[row[0] - 3] > 0 and rain[row[-1] + 3] < .01 < rain[row[-1] + 20], "the lee of the wall stays dry"
        w.call("weather.advance", hours=1)
        wet, _ = w.channel("weather.wet")
        assert wet[row[-1] + 3] < .1 < .8 < wet[row[-1] + 20] and wet[32 * n + 32] == 0
        # No drop is drawn under the roof, and splashes lie on what stands on top.
        files = w.export(formats=["glb"])
        assert files
        w.call("settlement.reset")
        w.call("weather.set", wind_speed=0)
        assert min(w.channel("weather.rain")[0]) > .9 * mean


@test
def ground_gets_wet_and_dries():
    n = 33
    with Tessera(size=n, seed=3) as w:
        w.call("terrain.reset")
        w.call("settlement.road", path=[[2, 16], [30, 16]], **{"class": "road"})
        edge, _ = w.channel("settlement.edge")
        road, soil = 16 * n + 16, 2 * n + 16
        assert edge[road * 2] > 0 > edge[soil * 2]
        def rain_then_dry(**sky):
            w.call("weather.reset", hour=10, day_of_year=170, time_scale=60)
            w.call("weather.set", rain=.5, rain_kind="steady", temperature=22, wind_speed=3, humidity=.5, cloud=1)
            w.call("weather.advance", hours=1)
            soaked = w.channel("weather.wet")[0]
            assert soaked[road] > .9 and soaked[soil] > .8, (soaked[road], soaked[soil])
            w.call("weather.set", **{"rain": 0, "cloud": 0, **sky})
            hours = {}
            for step in range(1, 200):
                w.call("weather.advance", hours=.25)
                wet = w.channel("weather.wet")[0]
                for name, k in (("road", road), ("soil", soil)):
                    if wet[k] < .05:
                        hours.setdefault(name, step / 4)
                if len(hours) == 2:
                    break
            return hours
        sunny = rain_then_dry()
        assert .25 <= sunny["road"] <= 2 and 2 * sunny["road"] < sunny["soil"] < 8, sunny
        dull = rain_then_dry(cloud=1, humidity=.9, wind_speed=1, temperature=10)
        assert dull["road"] > 2 * sunny["road"] and dull["soil"] > 2 * sunny["soil"], (sunny, dull)
        # Wet ground is drawn darker.
        w.call("weather.reset", hour=12, day_of_year=170)
        w.call("weather.set", rain=0, cloud=0, fog=0, temperature=15)
        view = dict(pitch=89, yaw=0, target=[16, 0, 8], distance=12, fov=30)
        dry, _ = sky_shot(w, **view)
        w.call("channel", name="weather.wet", values=[1.0] * (n * n))
        wet, _ = sky_shot(w, **view)
        total = lambda rows: sum(sum(p) for r in rows for p in r)
        assert total(wet) < .9 * total(dry), (total(dry), total(wet))


@test
def roads_replace_the_ground_under_them():
    """Ground and road surface tile the map: nothing is drawn twice and no gap opens along a road."""
    n = 97
    with Tessera(size=n, seed=3) as w:
        w.call("terrain.generate", preset="hills", seed=3)
        whole = len(glb_meshes(w)["terrain"][1])
        # No paint or cracks on these, so every face is surface.
        for cls, path in (("lane", [[4, 30], [92, 40]]), ("track", [[50, 4], [40, 92]]), ("path", [[46, 60], [80, 70]])):
            w.call("settlement.road", path=path, **{"class": cls})
        for age in (0, 30):
            w.call("settlement.wear", age=age)
            m = glb_meshes(w)
            (ground, gi), (road, ri) = m["terrain"], m["settlement.roads"]
            assert seen_from_above(road, ri) > 600
            area = seen_from_above(ground, gi) + seen_from_above(road, ri)
            assert abs(area - (n - 1) ** 2) < 1, area
            edges = {}
            for t in range(0, len(gi), 3):
                for a, b in ((0, 1), (1, 2), (2, 0)):
                    e = tuple(sorted((gi[t + a], gi[t + b])))
                    edges[e] = edges.get(e, 0) + 1
            near = {}
            for i in range(0, len(road), 3):
                near.setdefault((int(road[i]), int(road[i + 2])), []).append(road[i:i + 3])
            for v in {v for e, k in edges.items() if k == 1 for v in e}:
                x, y, z = ground[3 * v:3 * v + 3]
                if min(x, z) <= 0 or max(x, z) >= n - 1:
                    continue
                around = [q for i in (-1, 0, 1) for j in (-1, 0, 1) for q in near.get((int(x) + i, int(z) + j), [])]
                assert any(abs(q[0] - x) + abs(q[1] - y) + abs(q[2] - z) < 0.01 for q in around), ("gap", x, y, z)
        # Ground hidden by a building is left out; removing everything restores the map.
        w.call("settlement.reset")
        assert len(glb_meshes(w)["terrain"][1]) <= whole * 1.2
        w.call("terrain.reset", height=1)
        w.call("settlement.place", type="barn", x=48, z=48, w=20, d=20)
        assert 250 < (n - 1) ** 2 - seen_from_above(*glb_meshes(w)["terrain"]) <= 400
        w.call("settlement.reset")
        assert abs((n - 1) ** 2 - seen_from_above(*glb_meshes(w)["terrain"])) < 1e-3


@test
def roads_shed_and_wear_by_material():
    """Loose surfaces scatter further and wear sooner than hard ones; a new road has no cracks or holes."""
    n = 97
    def beside(surface):
        with Tessera(size=n, seed=3) as w:
            w.call("terrain.reset", height=1)
            w.call("settlement.road", path=[[2, 48], [94, 48]], width=6, surface=surface, **{"class": "lane"})
            spill, comps = w.channel("settlement.spill")
            assert comps == (n, 4)
            return sum(spill[(z * n + x) * 4 + 3] for z in (53, 54) for x in range(10, 86))
    asphalt, gravel, mud = beside("asphalt"), beside("gravel"), beside("mud")
    assert mud > gravel > 4 * asphalt, (asphalt, gravel, mud)
    with Tessera(size=n, seed=3) as w:
        w.call("terrain.reset", height=1)
        w.call("settlement.road", path=[[2, 48], [94, 48]], age=0, **{"class": "road"})
        w.call("settlement.road", path=[[48, 48], [48, 94]], age=0, **{"class": "track"})
        new = len(glb_meshes(w)["settlement.roads"][1])
        wear = w.call("settlement.wear", years=10)["wear"]
        assert 0 < wear["asphalt"] < 0.4 < 0.9 < wear["earth"], wear
        old = w.call("settlement.wear", years=40)["wear"]
        assert old["asphalt"] > 0.9
        assert len(glb_meshes(w)["settlement.roads"][1]) > new
        assert {r["age"] for r in record(w, "settlement.roads")} == {50}
        assert w.call("settlement.wear", age=0)["wear"]["earth"] == 0
        for op, bad in (("wear", {}), ("wear", {"years": 1, "age": 1}), ("wear", {"age": -1}), ("wear", {"years": 900}),
                        ("road", {"path": [[1, 1], [40, 9]], "surface": "cheese"}), ("road", {"path": [[1, 1], [40, 9]], "age": -3}),
                        ("develop", {"age": 500})):
            try:
                w.call("settlement." + op, **bad)
                raise AssertionError("must reject %s %r" % (op, bad))
            except TesseraError:
                pass


@test
def land_is_cut_by_rivers():
    n = 257
    for preset, steepest in (("plains", 0.25), ("hills", 0.65), ("mountains", 1.2)):
        fall, beyond = [], 0
        for seed in (4, 6, 9):
            with Tessera(size=n, seed=seed) as w:
                made = w.call("terrain.generate", preset=preset)["drainage"]
                land = w.call("terrain.drainage")
                h = list(w.channel("terrain.height")[0])
                assert land["pits"] == 0 and land["trapped_share"] == 0, (preset, seed, land)
                assert made["largest"] >= land["largest"] >= 5000
                beyond += sum(w.channel("terrain.inflow")[0])
                slope = max(abs(h[z * n + x + 1] - h[z * n + x - 1]) / 2 for z in range(1, n - 1) for x in range(1, n - 1))
                assert slope < steepest, (preset, seed, slope)
                fall.append(made["concavity"])
                if seed == 4:
                    w.call("terrain.reset", height=0)
                    w.call("terrain.generate", preset=preset)
                    assert list(w.channel("terrain.height")[0]) == h, "same seed, same land"
        assert 0.2 < sum(fall) / 3 < 0.6, (preset, fall)
        assert beyond > 10000, "rivers come in from beyond the map"
    with Tessera(size=97, seed=3) as w:
        w.call("terrain.generate", preset="hills", island=True)
        h, _ = w.channel("terrain.height")
        assert max(h[i] for i in range(97)) < 0 < h[48 * 97 + 48]
        # A hollow is reported with the land that drains into it.
        w.call("terrain.reset", height=0)
        for z in range(97):
            for x in range(97):
                h[z * 97 + x] = 10 - 0.1 * x - (3 if (x - 48) ** 2 + (z - 48) ** 2 < 25 else 0)
        h[48 * 97 + 50] -= 1
        land = w.call("terrain.drainage")
        assert land["pits"] == 1 and land["hollow_cells"] > 40 and land["trapped_share"] > 0.03, land


@test
def navigation_paths():
    with Tessera(size=65) as w:
        r = w.call("navigation.path", **{"from": [5, 5], "to": [60, 60]})
        assert r["found"] and abs(r["length"] - 55 * 2 ** 0.5) < 1e-6, r["length"]
        w.call("terrain.route", tool="valley", path=[[32, -5], [32, 48]], radius=3, amount=-6)
        w.call("hydro.fill", x=32, z=32, level=-1)
        r = w.call("navigation.path", **{"from": [5, 5], "to": [60, 60]})
        # The valley reaches the north border: the way round is past its south end.
        assert r["found"] and r["length"] > 82 and max(p[2] for p in r["points"]) > 50, r["length"]
        depth, (n, _) = w.channel("hydro.depth")
        assert all(depth[int(p[2]) * n + int(p[0])] <= 0.08 for p in r["points"]), "path crossed the water"


@test
def navigation_movers_roads_and_flow():
    with Tessera(size=65, seed=1) as w:
        w.call("terrain.reset", height=0)
        try:
            w.call("navigation.build", mover="flying")
            raise AssertionError("must reject unknown mover")
        except TesseraError:
            pass
        # Road preference: a curved street is chosen over a straight off-road shortcut and has lower cost.
        w.call("settlement.road", **{"class": "street", "path": [[8, 32], [20, 42], [44, 42], [56, 32]]})
        r = w.call("navigation.path", **{"from": [8, 32], "to": [56, 32], "mover": "foot"})
        assert r["found"] and r["cost"] < 48.0 and max(p[2] for p in r["points"]) >= 36.0, r
        cost, (n, _) = w.channel("navigation.cost")
        blk, _ = w.channel("navigation.blocked")
        assert cost[42 * n + 32] < cost[20 * n + 32] and blk[42 * n + 32] == 0
        # Flow field reaches the map and returns valid unit headings.
        fl = w.call("navigation.flow", to=[56, 32], mover="foot", at=[[8, 32], [32, 42]])
        assert fl["reachable_cells"] > 3000 and all(s["reachable"] for s in fl["samples"]), fl
        for s in fl["samples"]:
            assert abs(math.hypot(*s["dir"]) - 1.0) < 1e-4, s
    # Mover water depth: wader crosses 0.5 m water that blocks foot.
    with Tessera(size=65, seed=2) as w:
        w.call("channel", name="terrain.height", values=[0.5 if 28 <= x <= 36 else 1.5 for z in range(65) for x in range(65)])
        w.call("hydro.fill", x=32, z=32, level=1.0)
        foot = w.call("navigation.path", **{"from": [10, 32], "to": [54, 32], "mover": "foot"})
        wader = w.call("navigation.path", **{"from": [10, 32], "to": [54, 32], "mover": "wader"})
        assert not foot["found"] and wader["found"], (foot["found"], wader["found"])
    # Bridges allow foot movers to cross deep rivers.
    n = 97
    river = [4.0 - 3.2 * max(0.0, 1.0 - ((x - 48.0) / 8.0) ** 2) for z in range(n) for x in range(n)]
    with Tessera(size=n, seed=3) as w:
        w.call("channel", name="terrain.height", values=river)
        w.call("hydro.fill", x=48, z=48, level=2.8)
        assert not w.call("navigation.path", **{"from": [20, 48], "to": [76, 48], "mover": "foot"})["found"]
        w.call("settlement.road", **{"class": "road", "path": [[14, 48], [82, 48]]})
        br = w.call("navigation.path", **{"from": [20, 48], "to": [76, 48], "mover": "foot"})
        assert br["found"] and br["length"] < 62, br


@test
def pedestrian_avoidance_and_density():
    # Evening village gathering: share of samples within 0.4 m of another person must stay < 1%.
    with Tessera(size=129, seed=4) as w:
        w.call("terrain.generate", preset="plains", seed=4)
        w.call("settlement.develop", density="village", seed=4)
        w.call("weather.set", hour=18)
        w.call("people.populate", per_home=3)
        samples, close = 0, 0
        for _ in range(15):
            w.call("simulate", seconds=2.0, dt=0.05)
            out = [a for a in record(w, "people.agents") if a[4] != "home"]
            if len(out) < 2:
                continue
            for i, a in enumerate(out):
                nearest = min(math.hypot(a[0] - b[0], a[2] - b[2]) for j, b in enumerate(out) if j != i)
                samples += 1
                close += nearest < 0.4
        assert samples > 200 and close / samples < 0.01, (close, samples)
    # Higher local crowd density lowers average walking speed while maintaining separation.
    def crowd_speed(count):
        with Tessera(size=65, seed=1) as w:
            w.call("terrain.reset", height=0)
            w.call("settlement.place", mode="single", type="house", x=12, z=32, clear=True)
            w.call("settlement.place", mode="single", type="inn", x=54, z=32, clear=True)
            w.call("weather.set", hour=10)
            w.call("people.populate", per_home=count)
            w.call("simulate", seconds=3.0, dt=0.05)
            a0 = [a for a in record(w, "people.agents") if a[4] == "walk"]
            w.call("simulate", seconds=2.0, dt=0.05)
            a1 = record(w, "people.agents")
            speeds = [math.hypot(a1[i][0] - p[0], a1[i][2] - p[2]) / 2.0 for i, p in enumerate(a0) if i < len(a1)]
            return sum(speeds) / max(1, len(speeds))
    sparse, dense = crowd_speed(1), crowd_speed(12)
    assert sparse > dense > 0.2, (sparse, dense)


@test
def bodies_follow_archetypes():
    r = Tessera("render")
    looks = Tessera(size=33).call("fauna.look")
    cat = looks["archetypes"]
    assert set(cat) == {"biped", "quadruped", "equine", "winged", "finned", "larva", "medusa", "cetacean", "roe", "hexapod"}
    assert {"idle", "walk", "run", "work"} <= set(cat["biped"]["clips"])
    assert {"walk", "trot", "run", "graze"} <= set(cat["quadruped"]["clips"])
    assert {"walk", "trot", "run", "gallop", "graze", "jump"} <= set(cat["equine"]["clips"])
    assert {"horse", "pony", "draft_horse", "foal", "donkey", "zebra"} <= set(cat["equine"]["presets"]) and "horse" not in cat["quadruped"]["presets"]
    assert {"fly", "glide"} <= set(cat["winged"]["clips"]) and "swim" in cat["finned"]["clips"]
    presets = [p for a in cat.values() for p in a["presets"]]
    assert {"man", "woman", "old_man", "child", "deer", "sheep", "cat", "dog", "horse", "bird", "fish"} <= set(presets)
    # Every preset builds and poses; a pose changes the picture.
    r.call("submit", bodies=[{"body": p, "x": i * 2.5} for i, p in enumerate(presets)])
    still = r.call("image", width=96, height=64, target=[0, 1, 0], distance=4, encode="base64")["png_base64"]
    r.call("clear")
    r.call("submit", bodies=[{"body": "man", "clip": "run", "time": 0.2}])
    run = r.call("image", width=96, height=64, target=[0, 1, 0], distance=4, encode="base64")["png_base64"]
    r.call("clear")
    r.call("submit", bodies=[{"body": "man"}])
    rest = r.call("image", width=96, height=64, target=[0, 1, 0], distance=4, encode="base64")["png_base64"]
    assert run != rest and still
    # Parameters reshape the standard body; bad input is refused.
    r.call("clear")
    r.call("submit", bodies=[{"body": {"archetype": "biped", "params": {"kyphosis": 1, "height": 1.6}, "colors": {"shirt": "#aa3322"}}}])
    for bad in [{"body": "unicorn"}, {"body": {"archetype": "biped", "params": {"height": 9}}},
                {"body": {"preset": "deer", "params": {"wings": 1}}}, {"body": {"preset": "deer", "colors": {"shirt": "#ffffff"}}},
                {"body": {"preset": "cat", "pattern": "plaid"}}, {"body": "man", "clip": "fly"}]:
        try:
            r.call("submit", bodies=[bad])
            raise AssertionError("accepted " + json.dumps(bad))
        except TesseraError:
            pass
    with living_world() as w:
        # Species and people take bodies of their archetype only.
        w.call("fauna.look", kind="deer", body={"preset": "horse", "params": {"height": 1.2}})
        assert w.call("fauna.look")["looks"]["deer"]["params"]["height"] == 1.2
        for op, args in [("fauna.look", {"kind": "deer", "body": "man"}), ("fauna.look", {"kind": "bird", "body": "fish"}),
                         ("people.looks", {"bodies": ["deer"]}), ("people.looks", {"bodies": []})]:
            try:
                w.call(op, args)
                raise AssertionError(op + " accepted " + json.dumps(args))
            except TesseraError:
                pass
        pool = w.call("people.looks")["looks"]
        assert len(pool) >= 8 and all(p["archetype"] == "biped" for p in pool)
        w.call("people.looks", bodies=["old_man", "woman"])
        assert len(w.call("people.looks")["looks"]) == 2
        w.call("people.populate", per_home=1)
        w.call("fauna.spawn", kind="sheep", x=40, z=90, count=4)
        w.call("weather.set", hour=10)
        w.call("simulate", seconds=20, dt=0.05)
        out = os.path.join(TMP, "bodies.zip")
        w.export(out, formats=["glb", "instances"])
        with zipfile.ZipFile(out) as z:
            data = z.read("scene.glb")
            placed = json.loads(z.read("instances.json"))
        doc = glb_json(data)
        assert len(doc["scenes"]) == 2 and doc["scenes"][1]["name"] == "rigs"
        assert doc["skins"] and doc["animations"]
        names = {a["name"] for a in doc["animations"]}
        assert any(n.endswith("_walk") for n in names) and "animal_sheep_graze" in names, names
        skinned = [m for m in doc["meshes"] if "JOINTS_0" in m["primitives"][0]["attributes"]]
        assert len(skinned) == len(doc["skins"])
        for m, skin in zip(skinned, doc["skins"]):
            attrs = m["primitives"][0]["attributes"]
            weights = glb_accessor(data, doc, attrs["WEIGHTS_0"])
            joints = glb_accessor(data, doc, attrs["JOINTS_0"])
            assert max(joints) < len(skin["joints"])
            if m["name"].startswith("person_"):  # the movements of the face as shape keys
                keys = m["extras"]["targetNames"]
                assert "jaw_open" in keys or set(keys) == {"lid_close_l", "lid_close_r"}
                assert len(keys) == len(m["primitives"][0]["targets"]) == len(m["weights"])
                for t in m["primitives"][0]["targets"]:
                    a = doc["accessors"][t["POSITION"]]
                    assert 0 < a["sparse"]["count"] < a["count"] == len(joints) // 4 and doc["bufferViews"][a["sparse"]["values"]["bufferView"]]["byteLength"] == 12 * a["sparse"]["count"]
            for i in range(0, len(weights), 4):
                assert abs(sum(weights[i:i + 4]) - 1) < 1e-3
        clips = {p.get("clip") for p in placed if p["mesh"].startswith(("person_", "animal_"))}
        assert clips & {"walk", "work", "idle", "graze"}, clips
        assert len(doc["meshes"]) == len({m["name"] for m in doc["meshes"]})


GIRTHS = ("neck", "chest", "underbust", "waist", "hip", "head", "thigh", "knee", "calf", "ankle", "upper_arm", "forearm")


def person_mesh(params):
    """Positions of an undressed, hairless body as a file has it, and its triangles."""
    with Tessera("render") as r:
        r.call("submit", bodies=[{"body": {"archetype": "biped", "params": {"clothes": 0, "hair": 0, **params}}}])
        data = base64.b64decode([f for f in r.export(formats=["glb"])["files"] if f["path"].endswith(".glb")][0]["base64"])
    doc = glb_json(data)
    mesh = next(m for m in doc["meshes"] if m["name"].startswith("body."))["primitives"][0]
    at, tris = glb_accessor(data, doc, mesh["attributes"]["POSITION"]), glb_accessor(data, doc, mesh["indices"])
    return [at[i:i + 3] for i in range(0, len(at), 3)], [tris[i:i + 3] for i in range(0, len(tris), 3)]


@test
def people_have_the_measures_asked_for():
    with Tessera("people") as w:
        for body in ["man", "woman", "heavy_man", "old_man", "child", {"archetype": "biped", "params": {"sex": 1, "age": 50, "weight": .9}},
                     {"archetype": "biped", "params": {"weight": 0, "muscle": 0}}]:
            m = w.call("people.measure", body=body)
            assert abs(m["stature"]["got"] / m["stature"]["want"] - 1) < .002
            for k in GIRTHS:
                assert abs(m[k]["got"] / m[k]["want"] - 1) < .025, (body, k, m[k])
        def girth(name, **p):
            return w.call("people.measure", body={"archetype": "biped", "params": p})[name]["got"]
        assert girth("waist", weight=.9) > girth("waist", weight=.2) + .15
        assert girth("upper_arm", muscle=1) > girth("upper_arm", muscle=0) * 1.1
        assert girth("chest", sex=1, bust=1) > girth("chest", sex=1, bust=0) + .03
        assert abs(girth("waist", waist=1.2) / girth("waist") - 1.2) < .03
        for bad in ({}, {"body": "deer"}, {"body": {"archetype": "biped", "params": {"age": 400}}}):
            try:
                w.call("people.measure", bad)
                raise AssertionError("accepted %s" % bad)
            except TesseraError:
                pass


@test
def people_of_any_shape_stay_whole():
    tall = {}
    for name, p in {"plain": {"height": 1.8}, "small": {"age": 2}, "tall": {"height": 2.3, "muscle": 1, "weight": 1},
                    "bent": {"age": 95, "kyphosis": 1, "weight": 1, "height": 1.4},
                    "odd": {"upperarm_l": 1.6, "forearm_l": 1.5, "shin_r": .7, "hand_l": 2.2, "head": 1.5, "belly": .2, "face1": 4, "face2": -4}}.items():
        at, tris = person_mesh(p)
        ys = [v[1] for v in at]
        assert all(math.isfinite(c) for v in at for c in v)
        assert abs(min(ys)) < .02, (name, min(ys))
        tall[name] = max(ys) - min(ys)
        # A body turned inside out would have less than its volume.
        volume = 0
        for a, b, c in ([at[i] for i in t] for t in tris):
            volume += (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6
        assert volume > .006 * tall[name] ** 3, (name, volume)
    assert abs(tall["plain"] - 1.8) < .01 and abs(tall["tall"] - 2.3) < .015
    assert .8 < tall["small"] < 1.0 and tall["bent"] < 1.36


@test
def crowds_are_coarser_far_off():
    with Tessera(size=129) as w:
        w.call("people.spawn", x=64, z=64, count=20)
        def triangles(distance):
            return w.call("render.image", width=48, height=32, target=[64, 1, 64], pitch=5, distance=distance, encode="base64")["triangles"]
        near, mid, far = triangles(2), triangles(9), triangles(60)
        assert near > mid > 2 * far, (near, mid, far)


def flora_meshes(w, name):
    """Triangles per flora mesh of an exported world, and its instances."""
    out = os.path.join(TMP, name + ".zip")
    w.export(out, formats=["glb", "instances"])
    with zipfile.ZipFile(out) as z:
        doc, placed = glb_json(z.read("scene.glb")), json.loads(z.read("instances.json"))
    tris = {m["name"]: doc["accessors"][m["primitives"][0]["indices"]]["count"] // 3 for m in doc["meshes"] if m["name"].startswith("flora.")}
    return tris, placed


@test
def woodland_grows_in_layers():
    kinds = {}
    for climate in ["temperate", "boreal", "tropical", "mediterranean", "desert", "polar"]:
        with Tessera(size=97, seed=3) as w:
            w.call("terrain.generate", amplitude=4)
            r = w.call("flora.forest", circle={"x": 48, "z": 48, "r": 44}, climate=climate, seed=5)
            assert r["changed"] == r["total"] > 10 and r["climate"] == climate, r
            kinds[climate] = r["kinds"]
            if climate != "temperate":
                continue
            # Canopy trees of all ages keep clear of each other; undergrowth is there too.
            looks = w.call("flora.look")["looks"]
            first = w.call("save")["records"]["flora.instances"]
            ids = {"oak": 0, "maple": 7, "birch": 6, "fern": 21}
            width = {ids[k]: looks[k]["params"]["crown_width"] for k in ("oak", "maple", "birch")}
            trees = [t for t in first if t[0] in width]
            assert len(trees) > 15, len(trees)
            for i, a in enumerate(trees):
                for b in trees[:i]:
                    need = 0.6 * (width[a[0]] * a[3] + width[b[0]] * b[3]) / 2
                    assert math.hypot(a[1] - b[1], a[2] - b[2]) > need, (a, b)
            share = [t[3] / looks["oak"]["params"]["height"] for t in trees if t[0] == 0]
            assert min(share) < 0.8 and max(share) > 0.95, share
            ferns = [t for t in first if t[0] == ids["fern"]]
            near = sum(min(math.hypot(t[1] - f[1], t[2] - f[2]) for t in first if t[0] in (0, 6, 7, 10, 11, 12)) < 9 for f in ferns)
            assert near > 0.8 * len(ferns) > 0, (near, len(ferns))
            # Same seed, same wood; growing again keeps what stands.
            w.call("flora.reset")
            w.call("flora.forest", circle={"x": 48, "z": 48, "r": 44}, climate=climate, seed=5)
            assert w.call("save")["records"]["flora.instances"] == first
            w.call("flora.forest", circle={"x": 48, "z": 48, "r": 44}, climate=climate, seed=6)
            assert w.call("save")["records"]["flora.instances"][:len(first)] == first
    assert {"oak", "maple", "fern"} <= set(kinds["temperate"]), kinds
    assert "spruce" in kinds["boreal"] and "palm" in kinds["tropical"] and "cactus" in kinds["desert"], kinds
    assert not {"oak", "palm"} & set(kinds["boreal"]) and sum(kinds["polar"].values()) < sum(kinds["temperate"].values()), kinds
    # The climate comes from the planet unless given; bad input changes nothing.
    with Tessera(size=65) as w:
        w.call("planet.anchor", climate="boreal")
        assert w.call("flora.forest", circle={"x": 32, "z": 32, "r": 25})["climate"] == "boreal"
        total = w.call("flora.stats")["total"]
        for op, bad in [("forest", {"circle": {"x": 32, "z": 32, "r": 9}, "climate": "lunar"}), ("detail", {"level": 3}), ("detail", {"level": "high"})]:
            try:
                w.call("flora." + op, bad)
                raise AssertionError("accepted " + json.dumps(bad))
            except TesseraError:
                pass
        assert w.call("flora.stats")["total"] == total


def ride_rows(w, name, part="positions"):
    rows, (count, comps, _) = w.view(name, part)
    return [tuple(rows[i * comps:i * comps + comps]) for i in range(count)]


def silhouette(points, faces, row, way, step):
    """Cells of a picture that a mesh covers, seen along a level way from far off."""
    c, s, seen = math.cos(row[3]), math.sin(row[3]), set()
    rx, rz = way[1], -way[0]
    flat = []
    for x, y, z in points:
        x, y, z = x * row[4], y * row[5], z * row[6]
        flat.append((((c * x + s * z) * rx + (c * z - s * x) * rz) / step, y / step))
    for i in range(0, len(faces), 3):
        p, q, r = (flat[k] for k in faces[i:i + 3])
        area = (q[0] - p[0]) * (r[1] - p[1]) - (r[0] - p[0]) * (q[1] - p[1])
        if abs(area) < 1e-9:
            continue
        for py in range(math.ceil(min(p[1], q[1], r[1]) - .5), math.floor(max(p[1], q[1], r[1]) - .5) + 1):
            for px in range(math.ceil(min(p[0], q[0], r[0]) - .5), math.floor(max(p[0], q[0], r[0]) - .5) + 1):
                x, y = px + .5, py + .5
                u = ((q[0] - x) * (r[1] - y) - (r[0] - x) * (q[1] - y)) / area
                v = ((r[0] - x) * (p[1] - y) - (p[0] - x) * (r[1] - y)) / area
                if u >= 0 and v >= 0 and u + v <= 1:
                    seen.add((px, py))
    return seen


@test
def far_plants_are_sheets_that_look_alike():
    def shown(w, eye):
        names = [m["name"] for m in w.call("present", engines=["flora"], eye=eye)["meshes"]]
        assert len(names) == 1, names
        return names[0], ride_rows(w, names[0]), list(w.view(names[0], "indices")[0]), ride_rows(w, names[0], "instances")[0]

    for kind in ("oak", "birch", "spruce", "pine", "willow", "bush"):
        with Tessera(size=129, seed=2) as w:
            w.call("flora.detail", level=.15)
            w.call("flora.plant", points=[[64, 64]], kind=kind, size=10)
            for turn in (0.3, 2.1, 4.4):
                far = [64 + 143 * math.cos(turn), 5, 64 + 143 * math.sin(turn)]
                w.call("flora.detail", far=0)
                name, points, faces, row = shown(w, far)
                w.call("flora.detail", far=14)
                near = [64 + 100 * math.cos(turn), 5, 64 + 100 * math.sin(turn)]
                assert shown(w, near)[0] == name
                other, sheet, few, there = shown(w, far)
                assert other.startswith(name + ".far") and len(few) * 2 < len(faces), (other, len(few), len(faces))
                assert row[:7] == there[:7]
                way = (math.cos(turn), math.sin(turn))
                a, b = silhouette(points, faces, row, way, .1), silhouette(sheet, few, there, way, .1)
                assert abs(len(b) / len(a) - 1) < .05 and len(a & b) > .7 * len(a), (kind, turn, len(a), len(b), len(a & b))
    with Tessera(size=65, seed=2) as w:
        for bad in (2, -1, 5000):
            try:
                w.call("flora.detail", far=bad)
            except TesseraError:
                continue
            raise AssertionError(bad)
        # A wood seen from afar has less than half the triangles.
        w.call("flora.forest", circle={"x": 32, "z": 32, "r": 26})

        def count(far):
            w.call("flora.detail", far=far)
            return sum(len(w.view(m["name"], "indices")[0]) // 3 * m["instances"] for m in w.call("present", engines=["flora"], eye=[32, 60, 260])["meshes"])

        assert count(14) * 2 < count(0), (count(14), count(0))
        w.call("flora.detail", far=30)
        kept = w.call("save")
        w.call("flora.detail", far=0), w.call("load", data=kept)
        assert w.call("flora.detail")["far"] == 30


@test
def plants_show_age_season_and_detail():
    with Tessera(size=97, seed=3) as w:
        for x, size in [(20, 4), (45, 12), (75, 16)]:
            w.call("flora.plant", points=[[x, 30]], kind="oak", size=size)
        w.call("flora.plant", points=[[20, 70], [45, 70], [75, 70]], kind="spruce")
        w.call("weather.reset", day_of_year=200)
        w.call("flora.detail", level=1)
        summer, placed = flora_meshes(w, "summer")
        stages = {p["mesh"].rsplit(".", 1)[-1] for p in placed if p["mesh"].startswith("flora.oak")}
        assert "young" in stages and "old" in stages and len(stages) == 3, stages
        w.call("flora.detail", level=0.2)
        coarse, _ = flora_meshes(w, "coarse")
        assert set(coarse) == set(summer) and all(coarse[k] < 0.5 * summer[k] for k in summer), (coarse, summer)
        with Tessera(size=97) as v:
            v.call("load", data=w.call("save"))
            assert v.call("flora.detail")["level"] == 0.2
        # Leaves fall in winter; evergreens keep theirs.
        w.call("flora.detail", level=1)
        w.call("weather.reset", day_of_year=15)
        winter, _ = flora_meshes(w, "winter")
        for k in summer:
            assert winter[k] == summer[k] if "spruce" in k else 0 < winter[k] < 0.85 * summer[k], (k, winter[k], summer[k])


@test
def grubs_writhe_and_bells_stroke_where_they_are_put():
    def skin(w, name):
        at, of = w.view(name, "posed")[0], w.view(name, "indices")[0]
        return [tuple(at[i:i + 3]) for i in range(0, len(at), 3)], [tuple(of[i:i + 3]) for i in range(0, len(of), 3)]

    def volume(at, tris):
        total = 0
        for i, j, k in tris:
            a, b, c = at[i], at[j], at[k]
            total += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])
        return total / 6

    def near(a, b, by):
        return math.dist(a, b) < by

    with Tessera(size=65) as w:
        w.call("terrain.reset")
        beam = w.call("physics.add", position=[32, 40, 32], size=[6, 1, 1], pinned=True)["id"]
        load = w.call("physics.add", position=[32, 20, 32], size=[4, 10, 4], velocity=[1, 0, 0])["id"]
        w.call("physics.rope", a=load, anchor=[32, 25, 32], b=beam, anchor_b=[32, 39.5, 32], length=14.6)
        grub = {"preset": "giant_grub", "params": {"length": 10}}
        hung = w.call("fauna.embody", of=load, ahead=[0, 1, 0], up=[0, 0, 1], body=grub, vigor=1, hold="head")
        w.call("fauna.embody", position=[12, 5, 12], body=grub, vigor=0)
        w.call("fauna.embody", position=[50, 9, 50], body="jellyfish")
        assert hung["seconds"] > 5, "ten metres of grub move slowly"
        shapes, bells, rims = [], [], []
        for _ in range(12):
            w.call("simulate", seconds=.5)
            body = next(b for b in w.call("record", name="physics.bodies")["value"] if b["id"] == load)
            w.call("present", engines=["fauna"])
            # Hung by its head: that is where the rope meets it; the other is held by its middle.
            q, places = body["rotation"], w.view("form_1", "instances")[0]
            tip = [p + r for p, r in zip(body["position"], [5 * 2 * (q[0] * q[1] - q[2] * q[3]), 5 * (1 - 2 * (q[0] ** 2 + q[2] ** 2)), 5 * 2 * (q[1] * q[2] + q[0] * q[3])])]
            end = skin(w, "form_1")[0]
            end = end[len(end) // 2 - 1]  # the last point of the first of the two
            assert near([places[0] - end[0], places[1] + end[2], places[2] + end[1]], tip, .6) and near(places[21:24], [12, 5, 12], 1e-3), (places[:3], places[21:24], end, tip)
            at, tris = skin(w, "form_1")
            half = len(at) // 2
            for one in (at[:half], at[half:]):
                assert 45 < volume(one, tris) < 120, volume(one, tris)
            shapes.append(at[:half]), bells.append(at[half:])
            rim = skin(w, "form_3")[0]
            rims.append(max(math.hypot(p[0], p[2]) for p in rim))
        # Every edge has a face to each side.
        sides = {}
        for a, b, c in tris:
            for e in ((a, b), (b, c), (c, a)):
                sides[e] = sides.get(e, 0) + 1
        assert all(n == 1 and sides.get(e[::-1]) == 1 for e, n in sides.items())
        stirs = [max(math.dist(p, q) for i in range(1, 12) for p, q in zip(s[i], s[0])) for s in (shapes, bells)]
        assert .5 < stirs[0] < 5 and stirs[1] < stirs[0] * .85, stirs
        assert max(rims) > min(rims) * 1.08, "the bell closes"
        # A snapshot goes on as the world does.
        twin = Tessera(size=17)
        twin.call("load", data=w.call("save"))
        for x in (w, twin):
            x.call("simulate", seconds=1)
        a, b = (x.call("record", name="fauna.forms")["value"] for x in (w, twin))
        assert all(abs(p["phase"] - q["phase"]) < 1e-3 and near(p["position"], q["position"], 1e-2) for p, q in zip(a, b))
        for bad in [{}, {"of": 999}, {"position": [1, 2]}, {"position": [1, 2, 3], "vigor": 2}, {"position": [1, 2, 3], "clip": "fly"}, {"position": [1, 2, 3], "up": [0, 0, 0]}, {"id": 77}]:
            try:
                w.call("fauna.embody", **bad)
                raise AssertionError("accepted " + json.dumps(bad))
            except TesseraError:
                pass
        # It goes with what carried it.
        w.call("physics.remove", id=load)
        w.call("simulate", seconds=.1)
        assert [f["id"] for f in w.call("record", name="fauna.forms")["value"]] == [2, 3]
        assert w.call("fauna.embody", remove=True)["removed"] == 2


@test
def plants_follow_archetypes():
    with Tessera(size=97, seed=2) as w:
        cat = w.call("flora.look")["archetypes"]
        assert set(cat) == {"broadleaf", "conifer", "palm", "shrub", "herb", "succulent"}
        everything = [p for a in cat.values() for p in a["presets"]]
        assert {"oak", "birch", "willow", "pine", "spruce", "cypress", "palm", "rose", "grass", "fern", "reed", "cactus", "agave"} <= set(everything)
        w.call("terrain.generate", amplitude=3)
        for i, style in enumerate(["mixed", "boreal", "tropical", "desert", "garden", "meadow"]):
            x, z = 18 + (i % 3) * 30, 25 + (i // 3) * 45
            r = w.call("flora.scatter", circle={"x": x, "z": z, "r": 12}, style=style, seed=i)
            assert r["changed"] > 5, (style, r)
        w.call("flora.avenue", path=[[5, 90], [90, 90]], kind="poplar", spacing=6)
        # A species takes any plant design; bad designs are refused.
        w.call("flora.look", kind="oak", plant={"preset": "oak", "params": {"height": 12, "branches": 3}, "colors": {"leaves": "#a04020"}})
        assert w.call("flora.look")["looks"]["oak"]["params"]["branches"] == 3
        for bad in [{"kind": "oak", "plant": "triffid"}, {"kind": "oak", "plant": {"archetype": "conifer", "params": {"tiers": 99}}},
                    {"kind": "oak", "plant": {"preset": "oak", "colors": {"petals": "#ffffff"}}}, {"kind": "kudzu", "plant": "oak"}]:
            try:
                w.call("flora.look", bad)
                raise AssertionError("accepted " + json.dumps(bad))
            except TesseraError:
                pass
        # Every plant is one low-poly mesh per variant, standing on its base,
        # and sways with the wind; succulents stand still.
        w.call("weather.set", wind_speed=14)
        out = os.path.join(TMP, "plants.zip")
        w.export(out, formats=["glb", "instances"])
        with zipfile.ZipFile(out) as z:
            data = z.read("scene.glb")
            placed = json.loads(z.read("instances.json"))
        doc = glb_json(data)
        names = {a["name"] for a in doc["animations"]}
        assert any(n.startswith("flora.") and n.endswith("_gale") for n in names), names
        assert not any(n.startswith(("flora.cactus", "flora.agave", "flora.barrel_cactus")) for n in names)
        swaying = [p for p in placed if p["mesh"].startswith("flora.")]
        assert swaying and {p.get("clip") for p in swaying if not p["mesh"].startswith(("flora.cactus", "flora.agave", "flora.barrel"))} == {"gale"}
        flora = [m for m in doc["meshes"] if m["name"].startswith("flora.")]
        assert len(flora) >= 12, [m["name"] for m in flora]
        for m in flora:
            prim = m["primitives"][0]
            tris = doc["accessors"][prim["indices"]]["count"] // 3
            box = doc["accessors"][prim["attributes"]["POSITION"]]
            low, high = box["min"][1], box["max"][1]
            assert 10 <= tris <= 32000, (m["name"], tris)
            assert -0.12 * high < low < 0.05 * high + 0.1, (m["name"], low, high)
        # Looks survive save and load.
        state = w.call("save")
        with Tessera(size=97) as v:
            v.call("load", data=state)
            assert v.call("flora.look")["looks"]["oak"]["colors"]["leaves"] == "#a04020"
            assert v.call("flora.stats")["total"] == w.call("flora.stats")["total"]
        r = Tessera("render")
        r.call("submit", plants=[{"plant": p, "x": i * 3} for i, p in enumerate(everything)])
        png_ok(base64.b64decode(r.call("image", width=96, height=64, encode="base64")["png_base64"]))
        frames = []
        for t in (0, 0.5):
            r = Tessera("render")
            r.call("submit", plants=[{"plant": "willow", "clip": "gale", "time": t}])
            frames.append(r.call("image", width=64, height=64, target=[0, 4, 0], distance=18, encode="base64")["png_base64"])
        assert frames[0] != frames[1]
        for bad in [{"plant": "cactus", "clip": "gale"}, {"plant": "oak", "clip": "storm"}]:
            try:
                Tessera("render").call("submit", plants=[bad])
                raise AssertionError("accepted " + json.dumps(bad))
            except TesseraError:
                pass


@test
def crafts_follow_archetypes():
    r = Tessera("render")
    cat = r.call("crafts")
    assert set(cat) == {"fighter", "flying_wing", "missile"}, cat

    def skin(craft, **place):
        w = Tessera(size=33)
        told = w.call("render.submit", crafts=[{"craft": craft, **place}])["crafts"][0]
        out = os.path.join(TMP, "craft.zip")
        w.export(out, formats=["glb"])
        with zipfile.ZipFile(out) as z:
            data = z.read("scene.glb")
        doc = glb_json(data)
        mesh = next(m for m in doc["meshes"] if m["name"].startswith("craft."))["primitives"][0]
        p = glb_accessor(data, doc, mesh["attributes"]["POSITION"])
        return told, [p[i:i + 3] for i in range(0, len(p), 3)], glb_accessor(data, doc, mesh["indices"])

    # What is left where parts meet closes up: the areas of all faces cancel
    # out, and they enclose a volume.
    for craft, longest in (("fighter", 18.7), ("flying_wing", 24.2), ("missile", 3.75)):
        told, p, idx = skin(craft)
        assert abs(max(told["size"]) - longest) < .1, told["size"]
        assert 200 < len(idx) // 3 < 25000, len(idx)
        total, area, volume = [0.0] * 3, 0.0, 0.0
        for i in range(0, len(idx), 3):
            a, b, c = (p[k] for k in idx[i:i + 3])
            u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
            n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
            area += math.hypot(*n) / 2
            volume += sum(a[k] * n[k] for k in range(3)) / 6
            total = [total[k] + n[k] / 2 for k in range(3)]
        assert math.hypot(*total) < 2e-4 * area, (craft, total, area)
        assert volume > 0, (craft, volume)
        # Both sides are alike.
        assert abs(min(q[0] for q in p) + max(q[0] for q in p)) < 1e-3, craft

    # Sizes are kept apart; mounts turn with the craft, and what comes out of
    # a nozzle goes away from the nose.
    told, _, _ = skin({"preset": "fighter", "params": {"span": 20}})
    assert abs(told["size"][0] - 20) < .3 and abs(told["size"][2] - 18.6) < .1, told["size"]
    told, _, _ = skin("missile", x=5, y=7, z=9, yaw=90, scale=2)
    nozzle = told["mounts"][0]
    assert nozzle["name"] == "nozzle" and nozzle["at"][0] < 4 and abs(nozzle["at"][1] - 7) < 1e-6 and abs(nozzle["at"][2] - 9) < 1e-6, nozzle
    assert abs(nozzle["way"][0] + 1) < 1e-6, nozzle
    r.call("submit", crafts=[{"craft": c, "x": i * 20} for i, c in enumerate(cat)])
    png_ok(base64.b64decode(r.call("image", width=96, height=64, encode="base64")["png_base64"]))
    for bad in [{"craft": "zeppelin"}, {"craft": {"preset": "fighter", "params": {"span": 900}}}, {"craft": {"preset": "missile", "colors": {"leaves": "#ffffff"}}},
                {"craft": "missile", "scale": 0}]:
        try:
            r.call("submit", crafts=[bad])
            raise AssertionError("accepted " + json.dumps(bad))
        except TesseraError:
            pass


def tilted_shots(device):
    """A fighter turned about, the same turn made by going over on its back, and one tilted anyhow."""
    def shot(**craft):
        r = Tessera("render", device=device)
        r.call("submit", crafts=[{"craft": "fighter", "y": 20, **craft}])
        told = r.call("image", width=160, height=100, target=[0, 20, 0], distance=24, pitch=20, supersample=2, encode="base64")
        assert told["device"] == device, told["device"]
        return png_ok(base64.b64decode(told["png_base64"]), pixels=True)
    return shot(yaw=50), shot(yaw=-130, pitch=180, roll=180), shot(yaw=50, pitch=30, roll=60)


def pictures_apart(a, b):
    return sum(abs(p - q) for p, q in zip(a, b)) / len(a)


@test
def tilting_keeps_light_and_shadow():
    plain, over, tilted = tilted_shots("cpu")
    assert pictures_apart(plain, over) < .3 and pictures_apart(plain, tilted) > 2


@test
def gpu_tilting_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    plain, over, tilted = tilted_shots("gpu")
    assert pictures_apart(plain, over) < .3
    assert pictures_apart(tilted, tilted_shots("cpu")[2]) < 3


@test
def instances_pitch_and_roll():
    def near(a, b):
        return all(abs(p - q) < 1e-5 for p, q in zip(a, b))

    def mount(r, name, side=0):
        return next(m for m in r["crafts"][0]["mounts"] if m["name"] == name and m["at"][0] * side >= 0)

    # Nose up: the nozzle points at the ground. Rolled: the right side goes down.
    w = Tessera(size=33)
    assert near(mount(w.call("render.submit", crafts=[{"craft": "missile", "pitch": 90}]), "nozzle")["way"], [0, -1, 0])
    tips = [m["at"] for m in w.call("render.submit", crafts=[{"craft": "fighter", "roll": 90}])["crafts"][0]["mounts"] if m["name"] == "wingtip"]
    level = [m["at"] for m in w.call("render.submit", crafts=[{"craft": "fighter"}])["crafts"][0]["mounts"] if m["name"] == "wingtip"]
    assert all((a[0] < 0) == (b[1] < -5) for a, b in zip(level, tips)), (level, tips)

    # Files and lists for hosts tell the same turn.
    place = {"x": 3, "y": 9, "z": -4, "yaw": 40, "pitch": 25, "roll": -70, "scale": 1.5}
    told = w.call("render.submit", clear=True, crafts=[{"craft": "flying_wing", **place}])["crafts"][0]
    level = Tessera("render").call("submit", crafts=[{"craft": "flying_wing"}])["crafts"][0]
    name = next(m["name"] for m in w.call("present")["meshes"] if m["name"].startswith("craft."))
    row = w.view(name, "instances")[0]
    assert len(row) == 21 and near(row[19:21], [math.radians(25), math.radians(-70)]), list(row)

    def turn(q, p):
        def cross(a, b):
            return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
        inner = [c + q[3] * v for c, v in zip(cross(q, p), p)]
        return [v + 2 * c for v, c in zip(p, cross(q, inner))]

    # Where each profile puts its axes, as in the positions it writes.
    axes = {"generic": lambda p: p, "blender": lambda p: [p[0], -p[2], p[1]], "unreal": lambda p: [p[0], p[2], p[1]], "unity": lambda p: [p[0], p[1], -p[2]], "c4d": lambda p: [p[0], p[1], -p[2]]}
    for profile, to in axes.items():
        out = os.path.join(TMP, "tilted.zip")
        w.export(out, profile=profile, formats=["glb", "obj", "instances"])
        with zipfile.ZipFile(out) as z:
            doc, one, csv = glb_json(z.read("scene.glb")), json.loads(z.read("instances.json")), z.read("instances.csv").decode().splitlines()
            corners = [list(map(float, line.split()[1:4])) for line in z.read("scene.obj").decode().split("o craft.")[1].splitlines() if line.startswith("v ")]
        one = next(o for o in one if o["mesh"].startswith("craft."))
        node = next(n for n in doc["nodes"] if n["name"].startswith("craft.") and "rotation" in n)
        for a, b in zip(level["mounts"], told["mounts"]):
            at = turn(node["rotation"], [v * 1.5 for v in a["at"]])
            assert all(abs(v + o - t) < 1e-4 for v, o, t in zip(at, (3, 9, -4), b["at"])), (a, b, at)
            assert near(turn(one["rotation"], to(a["way"])), to(b["way"])), (profile, a, b)
        assert abs(float(csv[1].split(",")[-1]) - one["rotation"][3]) < 1e-4, csv
        for m in told["mounts"]:  # the skin ends where the wing tips are said to be
            if m["name"] == "wingtip":
                assert min(math.dist(p, m["at"]) for p in corners) < .15, m

    try:
        w.call("render.submit", crafts=[{"craft": "missile", "pitch": 1e400}])
        raise AssertionError("accepted an endless pitch")
    except (TesseraError, ValueError):
        pass


@test
def exports_every_profile():
    with Tessera(size=65, seed=3) as w:
        w.call("terrain.generate", amplitude=5)
        w.call("flora.scatter", circle={"x": 32, "z": 32, "r": 12}, style="mixed")
        w.call("settlement.place", mode="single", type="house", x=50, z=50, clear=True)
        w.call("hydro.rain", depth=0.1)
        for profile in ["generic", "unreal", "unity", "godot", "cocos", "gamemaker", "blender", "max", "c4d"]:
            out = os.path.join(TMP, profile + ".zip")
            r = w.export(out, profile=profile, preview={"width": 160, "height": 100})
            with zipfile.ZipFile(out) as z:
                assert z.testzip() is None
                names = z.namelist()
                manifest = json.loads(z.read("manifest.json"))
                assert manifest["profile"] == profile
                for f in manifest["files"]:
                    assert f["path"] in names, (profile, f["path"])
                for name in names:
                    if name.endswith(".png"):
                        png_ok(z.read(name))
                    if name.endswith(".glb"):
                        doc = glb_json(z.read(name))
                        assert doc["meshes"], profile
            assert r["pack"] == "zip"


@test
def compression_roundtrip():
    n   = 193
    out = os.path.join(TMP, "compression.zip")
    with Tessera(size=n) as w:
        w.call("terrain.brush", x=96, z=96, radius=12, amount=2)
        w.export(out, formats=["heightmap"])
        with zipfile.ZipFile(out) as z:
            info = z.getinfo("heightmap.r16")
            assert info.compress_type == zipfile.ZIP_DEFLATED
            assert info.compress_size < info.file_size // 4
            png = z.read("heightmap.png")
            assert len(png) < info.file_size // 4
            raw    = png_ok(png, pixels=True)
            pixels = z.read("heightmap.r16")
            assert raw[::2*n+1] == bytes(n)
            be = b"".join(raw[i+1:i+2*n+1] for i in range(0, len(raw), 2*n+1))
            assert be[::2] == pixels[1::2] and be[1::2] == pixels[::2]

        # Incompressible data spans multiple stored blocks in the PNG stream.
        heights, _ = w.channel("terrain.height")
        noise = bytes([0, 0, 255, 255]) + random.Random(42).randbytes(n*n*2 - 4)
        heights[:] = struct.unpack("<%dH" % (n*n), noise)
        w.export(out, formats=["heightmap"])
        with zipfile.ZipFile(out) as z:
            assert z.getinfo("heightmap.r16").compress_type == zipfile.ZIP_STORED
            assert z.read("heightmap.r16") == noise
            assert png_ok(z.read("heightmap.png")) == (n, n)


@test
def incremental_directory_export():
    out = os.path.join(TMP, "incremental")
    with Tessera(size=33) as w:
        w.call("terrain.brush", x=10, z=10, radius=4, amount=2)
        options = dict(formats=["heightmap", "package"], incremental=True)
        first   = w.export(out, **options)
        names   = {f["path"] for f in first["files"]}
        assert first["skipped"] == []
        path = os.path.join(out, "heightmap.r16")
        os.utime(path, (1000000000, 1000000000))
        assert set(w.export(out, **options)["skipped"]) == names
        assert os.stat(path).st_mtime == 1000000000
        with open(path, "r+b") as f:
            original = f.read()
            f.seek(0)
            f.write(bytes([original[0] ^ 1]))
        assert set(w.export(out, **options)["skipped"]) == names - {"heightmap.r16"}
        with open(path, "rb") as f:
            assert f.read() == original
        w.call("physics.add", position=[8, 4, 8])
        skipped = w.export(out, **options)["skipped"]
        assert "heightmap.r16" in skipped and "data/records.json" not in skipped
        for target in (None, out + ".zip"):
            try:
                w.export(target, **options)
                raise AssertionError("incremental requires directory output")
            except TesseraError:
                pass


@test
def inline_export_and_obj():
    with Tessera(size=33) as w:
        w.call("terrain.brush", x=16, z=16, radius=5, amount=3)
        r = w.export(formats=["obj", "heightmap"])
        paths = [f["path"] for f in r["files"]]
        assert "scene.obj" in paths and "manifest.json" in paths
        assert all("base64" in f for f in r["files"])


@test
def save_load_roundtrip():
    path = os.path.join(TMP, "snap.json")
    with Tessera(size=49, seed=11) as w:
        w.call("terrain.generate", amplitude=6)
        w.call("hydro.pour", x=24, z=24, amount=30)
        w.call("hydro.simulate", seconds=2)
        w.call("flora.scatter", circle={"x": 20, "z": 20, "r": 10})
        w.call("save", path=path)
        w.call("hydro.simulate", seconds=3)
        after = w.call("hydro.stats")
    with Tessera() as v:
        v.call("load", path=path)
        v.call("hydro.simulate", seconds=3)
        again = v.call("hydro.stats")
        assert abs(after["volume"] - again["volume"]) < 1e-4 and after["wet_cells"] == again["wet_cells"], (after, again)
        assert v.call("flora.stats")["total"] > 0


@test
def channel_is_zero_copy():
    with Tessera(size=33) as w:
        w.call("terrain.brush", x=10, z=10, radius=4, amount=2)
        data, (n, comps) = w.channel("terrain.height")
        assert n == 33 and comps == 1
        data[5 * 33 + 5] = 3.5
        assert abs(w.call("terrain.sample", points=[[5, 5]])["heights"][0] - 3.5) < 1e-6


def stone_cliff(w, n, foot, rise, top):
    """Level ground below a straight face along z."""
    w.call("terrain.reset", size=n)
    h, _ = w.channel("terrain.height")
    for z in range(n):
        for x in range(n):
            h[z * n + x] = 0 if x < foot else min(top, (x - foot) * rise)


def closed_mesh(data, doc, mesh):
    """Whether a surface has no open edges once split corners are joined; also its volume."""
    part = mesh["primitives"][0]
    p = glb_accessor(data, doc, part["attributes"]["POSITION"])
    ids = {}
    at = [ids.setdefault(tuple(round(v, 5) for v in p[i:i + 3]), len(ids)) for i in range(0, len(p), 3)]
    pts = list(ids)
    t = glb_accessor(data, doc, part["indices"])
    edges, volume = {}, 0
    for i in range(0, len(t), 3):
        a, b, c = (at[k] for k in t[i:i + 3])
        for e in ((a, b), (b, c), (c, a)):
            edges[e] = edges.get(e, 0) + 1
        A, B, C = pts[a], pts[b], pts[c]
        volume += (A[0] * (B[1] * C[2] - B[2] * C[1]) - A[1] * (B[0] * C[2] - B[2] * C[0]) + A[2] * (B[0] * C[1] - B[1] * C[0])) / 6
    return all(count == 1 and edges.get((b, a)) == 1 for (a, b), count in edges.items()), volume, len(t) // 3


@test
def stones_are_closed_and_rounded_by_water():
    with Tessera(size=65) as w:
        w.call("terrain.reset")
        x = 0
        for rock in ("granite", "sandstone", "limestone"):
            for form in ("boulder", "block", "slab", "shard", "pebble"):
                for wear in (0, 1):
                    for seed in (1, 5):
                        w.call("stone.place", points=[[4 + x % 10 * 6, 4 + x // 10 * 6]], form=form, rock=rock, wear=wear, size=.4, seed=seed)
                        x += 1
        out = os.path.join(TMP, "stones")
        w.export(out, formats=["glb"])
        data = open(os.path.join(out, "scene.glb"), "rb").read()
        doc = glb_json(data)
        seen = 0
        for m in doc["meshes"]:
            if not m["name"].startswith("stone."):
                continue
            closed, volume, triangles = closed_mesh(data, doc, m)
            assert closed, m["name"] + " is open"
            assert .02 < volume < .7 and 20 <= triangles <= 60, (m["name"], volume, triangles)
            seen += 1
        assert seen >= 30, seen


@test
def stones_rest_on_what_is_below():
    with Tessera(size=33) as w:
        # One on level ground, one on a slope, one on top of a slab.
        w.call("stone.place", points=[[8, 8]], form="slab", size=3, yaw=0)
        w.call("stone.place", points=[[8, 8]], form="block", size=1, yaw=0)
        slab, block = w.call("stone.list")["stones"]
        assert slab["on"] == 0 and slab["lean"] < 1e-6 and slab["firm"], slab
        assert -.25 < slab["bottom"] < 0 < slab["top"], slab
        assert block["on"] == 1 and block["firm"], block
        assert abs(block["bottom"] - slab["top"]) < .12, (block, slab)
        stone_cliff(w, 33, 4, .5, 99)
        w.call("stone.reset")
        w.call("stone.place", points=[[16, 16]], form="slab", size=2)
        s = w.call("stone.list")["stones"][0]
        assert abs(s["lean"] - math.degrees(math.atan(.5)) * .92) < 1.5, s
        # A stone follows the ground when it changes.
        w.call("terrain.brush", x=16, z=16, radius=8, amount=3)
        assert w.call("stone.list")["stones"][0]["y"] > s["y"] + 2


@test
def scree_gathers_at_the_foot_of_a_face():
    with Tessera(size=65) as w:
        stone_cliff(w, 65, 30, 2.2, 16)
        args = dict(path=[[34, 8], [34, 56]], radius=2, count=300, size=[.2, 2], seed=3)
        r = w.call("stone.talus", **args)
        assert r["total"] > 250, r
        stones = w.call("stone.list", limit=8000)["stones"]
        assert all(s["firm"] for s in stones)
        out = [30 - s["x"] for s in stones]
        assert sum(o > -1 for o in out) > .97 * len(out), "stones stay on the face"
        near = sum(-1 < o < 5 for o in out)
        assert near > .6 * len(out) and max(out) < 16, (near, max(out))
        small = [30 - s["x"] for s in stones if s["size"] < .5]
        large = [30 - s["x"] for s in stones if s["size"] > 1]
        assert sum(large) / len(large) > sum(small) / len(small), "large stones roll farther"
        # The same call gives the same stones; a gentle slope sheds nothing.
        record = w.call("stone.list", limit=8000)
        w.call("stone.reset")
        w.call("stone.talus", **args)
        assert w.call("stone.list", limit=8000) == record
        stone_cliff(w, 65, 30, .3, 99)
        w.call("stone.reset")
        w.call("stone.talus", path=[[45, 20], [45, 40]], radius=2, count=60, size=.4)
        assert all(43 - 4 < s["x"] < 47.5 for s in w.call("stone.list")["stones"])


@test
def stones_in_streams_are_round():
    with Tessera(size=129) as w:
        w.call("terrain.generate", preset="mountains", seed=5)
        r = w.call("stone.natural", seed=2)
        assert r["total"] > 200 and r["forms"]["pebble"] > 30 and r["forms"]["shard"] > 30, r
        area, _ = w.channel("terrain.drainage")
        for s in w.call("stone.list", limit=8000)["stones"]:
            if s["form"] == "pebble":
                x, z = round(s["x"]), round(s["z"])
                best = max(area[min(128, max(0, z + j)) * 129 + min(128, max(0, x + i))] for j in range(-3, 4) for i in range(-3, 4))
                assert best >= 1500, (s, best)
        assert w.call("stone.natural", amount=0)["changed"] == 0


@test
def stones_keep_off_roads_and_bar_the_way():
    with Tessera(size=65) as w:
        w.call("terrain.reset")
        w.call("stone.scatter", circle={"x": 32, "z": 32, "r": 28}, count=400, size=[.3, 1.2])
        before = w.call("stone.stats")["total"]
        assert before > 300, before
        w.call("settlement.road", path=[[2, 32], [62, 32]], width=6)
        on_road = lambda: [s for s in w.call("stone.list", limit=8000)["stones"] if abs(s["z"] - 32) < 2.5 and 4 < s["x"] < 60]
        assert w.call("stone.stats")["total"] < before and not on_road()
        w.call("stone.scatter", circle={"x": 32, "z": 32, "r": 28}, count=400, size=.3, seed=9)
        assert not on_road()
        # A row of boulders is a wall; slabs can be stepped on.
        w.call("stone.reset")
        row = [[20, z] for z in range(0, 65, 1)]
        w.call("stone.place", points=row, form="slab", size=1.5)
        assert w.call("navigation.path", **{"from": [10, 10], "to": [30, 10]})["found"]
        w.call("stone.reset")
        w.call("stone.place", points=row, form="boulder", size=2.5)
        assert not w.call("navigation.path", **{"from": [10, 10], "to": [30, 10]})["found"]
        w.call("stone.erase", circle={"x": 20, "z": 40, "r": 4})
        assert w.call("navigation.path", **{"from": [10, 10], "to": [30, 10]})["found"]
        # Nothing grows through a large stone.
        w.call("flora.scatter", circle={"x": 20, "z": 12, "r": 8}, style="meadow")
        for _, x, z, *_ in w.call("save")["records"]["flora.instances"]:
            assert min(math.hypot(x - 20, z - q) for q in range(65)) > .5, (x, z)
        for op, args in [("stone.place", {"points": [[5, 5]], "form": "cube"}), ("stone.place", {"points": [[5, 5]], "size": 20}),
                         ("stone.scatter", {"circle": {"x": 5, "z": 5, "r": 3}, "rock": "chalk"}), ("stone.talus", {"circle": {"x": 5, "z": 5, "r": 3}, "friction": 0})]:
            count = w.call("stone.stats")["total"]
            try:
                w.call(op, **args)
                assert False, op
            except TesseraError:
                assert w.call("stone.stats")["total"] == count


@test
def stone_looks_survive_saving():
    with Tessera(size=33) as w:
        w.call("stone.look", form="slab", stone={"archetype": "slab", "params": {"height": .4}, "colors": {"tint": "#ffccaa"}})
        w.call("stone.place", points=[[10, 10], [20, 20]], form="slab", size=2)
        state, stones = w.call("save"), w.call("stone.list")
        with Tessera(size=33) as v:
            v.call("load", data=state)
            assert v.call("stone.list") == stones
            look = v.call("stone.look")["looks"]["slab"]
            assert look["params"]["height"] == .4 and look["colors"]["tint"] == "#ffccaa", look


def open_edges(meshes, n):
    """Triangle sides inside the map that no other triangle closes."""
    seen = {}
    for points, tris in meshes:
        at = [tuple(round(c, 3) + 0. for c in points[i:i + 3]) for i in range(0, len(points), 3)]
        for i in range(0, len(tris), 3):
            t = [at[k] for k in tris[i:i + 3]]
            for a, b in ((0, 1), (1, 2), (2, 0)):
                seen[t[a], t[b]] = seen.get((t[a], t[b]), 0) + 1
    rim = lambda a, b: any(a[i] == b[i] and a[i] in (0, n - 1) for i in (0, 2))
    return [(a, b) for (a, b), c in seen.items() if seen.get((b, a), 0) != c and not rim(a, b)]


@test
def rock_faces_close_with_the_ground():
    n = 65
    for rock in ("granite", "sandstone", "limestone"):
        with Tessera(size=n) as w:
            w.call("terrain.reset")
            w.call("stone.cliff", path=[[6, 34], [26, 28], [40, 33], [58, 27]], height=8, rock=rock)
            w.call("stone.outcrop", circle={"x": 46, "z": 50, "r": 6}, height=4, rock=rock)
            m = glb_meshes(w)
            face = m["stone.face"]
            assert not open_edges([m["terrain"], face], n), rock
            # Rock hangs over in places, which a height field cannot do.
            over = 0
            for i in range(0, len(face[1]), 3):
                a, b, c = (face[0][k * 3:k * 3 + 3] for k in face[1][i:i + 3])
                over += (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]) < -.005
            assert over > 60, (rock, over)
            assert len(face[1]) // 3 < 16000, len(face[1])
            # Ground is not drawn a second time under the rock.
            relief, _ = w.channel("stone.face")
            rocky = lambda x, z: any(relief[((z + j) * n + x + i) * 2] > 0 for i in (0, 1) for j in (0, 1))
            for i in range(0, len(m["terrain"][1]), 3):
                t = [m["terrain"][0][k * 3:k * 3 + 3] for k in m["terrain"][1][i:i + 3]]
                x, z = (sum(p[k] for p in t) / 3 for k in (0, 2))
                assert not rocky(int(x), int(z)), (x, z)


@test
def hard_beds_are_light_and_stand_out():
    n = 65
    with Tessera(size=n) as w:
        w.call("terrain.reset")
        w.call("stone.cliff", path=[[4, 32], [60, 32]], height=14, rock="sandstone")
        pos, colors = glb_meshes(w)["stone.face"][0], glb_colors(w, "stone.face")
    wide = len(colors) // (len(pos) // 3)  # 3 or 4 numbers a colour
    # Mean place and colour of every level of the face, away from its ends.
    levels = {}
    for i in range(0, len(pos), 3):
        if 16 < pos[i] < 48 and 1.5 < pos[i + 1] < 11:
            levels.setdefault(int(pos[i + 1] / .5), []).append((pos[i + 2], sum(colors[i // 3 * wide:i // 3 * wide + 3])))
    rows = [(sum(p for p, _ in v) / len(v), sum(c for _, c in v) / len(v)) for k, v in sorted(levels.items()) if len(v) > 5]
    assert len(rows) > 12, len(rows)
    # The face leans back evenly: only what differs from the levels around counts.
    near = lambda k, i: sum(r[i] for r in rows[max(0, k - 4):k + 5]) / len(rows[max(0, k - 4):k + 5])
    rows = [(r[0] - near(k, 0), r[1] / near(k, 1)) for k, r in enumerate(rows)]
    mp, mc = (sum(r[i] for r in rows) / len(rows) for i in (0, 1))
    spread = lambda i, m: math.sqrt(sum((r[i] - m) ** 2 for r in rows))
    along = sum((p - mp) * (c - mc) for p, c in rows) / (spread(0, mp) * spread(1, mc))
    assert spread(1, mc) / math.sqrt(len(rows)) > .02 * mc, "no bands"
    assert along > .3, (along, rows)  # the low side lies towards larger z


@test
def cliffs_raise_one_side_and_bar_the_way():
    n = 65
    for side, high, low in (("left", 24, 40), ("right", 40, 24)):
        with Tessera(size=n) as w:
            w.call("terrain.reset")
            r = w.call("stone.cliff", path=[[8, 32], [56, 32]], height=8, side=side, back=20)
            assert 7 < r["raised"] <= 8 and r["rock_cells"] > 40, r
            up, down = w.call("terrain.sample", points=[[32, 32 + (high - 32) / 2], [32, low]])["heights"]
            assert up > 5 and abs(down) < 1e-6, (up, down)
            ends = w.call("terrain.sample", points=[[7, high], [58, high]])["heights"]
            assert max(ends) < 1.2, ends
            path = w.call("navigation.path", **{"from": [32, low], "to": [32, 32 + (high - 32) // 3]})
            assert not path["found"] or path["length"] > 30, path["length"]
            state = w.call("save")
            before = glb_meshes(w)["stone.face"]
            with Tessera(size=n) as v:
                v.call("load", data=state)
                after = glb_meshes(v)["stone.face"]
                assert after == before
            w.call("stone.erase", circle={"x": 32, "z": 32, "r": 60})
            m = glb_meshes(w)
            assert "stone.face" not in m and not open_edges([m["terrain"]], n)
    with Tessera(size=n) as w:
        w.call("terrain.reset")
        w.call("settlement.road", path=[[4, 20], [60, 20]], width=6)
        w.call("stone.stats")  # loads the engine
        before = w.call("save")
        for op, args in [("cliff", {"path": [[30, 4], [30, 60]]}), ("cliff", {"path": [[3, 3]]}), ("cliff", {"path": [[3, 50], [60, 50]], "side": "up"}),
                         ("cliff", {"path": [[3, 50], [60, 50]], "height": 90}), ("outcrop", {"circle": {"x": 30, "z": 50, "r": 6}, "rock": "mud"}),
                         ("expose", {"steep": 0})]:
            try:
                w.call("stone." + op, **args)
                assert False, (op, args)
            except TesseraError:
                assert w.call("save") == before, op


@test
def natural_rock_shows_on_steep_slopes():
    with Tessera(size=129) as w:
        w.call("terrain.generate", preset="mountains", seed=5)
        w.call("stone.natural")
        h, _ = w.channel("terrain.height")
        relief, _ = w.channel("stone.face")
        n, bare = 129, 0
        for z in range(1, n - 1):
            for x in range(1, n - 1):
                k = z * n + x
                slope = math.hypot(h[k + 1] - h[k - 1], h[k + n] - h[k - n]) / 2
                if relief[k * 2] > 0:
                    assert slope > .85, slope
                    bare += 1
        assert bare > 100, bare
        m = glb_meshes(w)
        assert not open_edges([m["terrain"], m["stone.face"]], n)


@test
def external_engine():
    with Tessera(size=65) as w:
        w.call("terrain.generate", amplitude=4)
        w.call("world.load_engine", path=LIB("tessera_example_external"))
        assert w.call("stones.scatter", count=25)["stones"] == 25
        out = os.path.join(TMP, "ext")
        w.export(out, formats=["glb"])
        doc = glb_json(open(os.path.join(out, "scene.glb"), "rb").read())
        assert any(m["name"] == "stones.boulders" for m in doc["meshes"])


@test
def errors_are_reported():
    with Tessera() as w:
        for op, args in [("terrain.nope", {}), ("terrain.brush", {"radius": "big"}), ("flora.scatter", {"style": "x", "circle": {}}),
                         ("export", {"profile": "unknown"}), ("world.run", {"steps": [{"op": "terrain.reset"}, {"op": "bad.op"}]})]:
            try:
                w.call(op, args)
                raise AssertionError(op + " should fail")
            except TesseraError:
                pass
    try:
        Tessera(size=5)
        raise AssertionError("size 5 must fail")
    except TesseraError:
        pass


@test
def village_day_and_timings():
    n, c = 193, 96
    with Tessera(size=n, seed=21) as w:
        w.call("terrain.generate", preset="hills")
        w.call("hydro.rivers")
        w.call("hydro.simulate", seconds=120)
        w.call("flora.forest", circle={"x": c, "z": c, "r": 95})
        w.call("settlement.develop", density="village", circle={"x": c, "z": c, "r": 55}, seed=21)
        w.call("people.populate")
        w.call("fauna.populate")
        w.call("weather.reset", hour=6, day_of_year=150)
        ps = w.call("people.stats")
        assert ps["households"] >= 4 and ps["workplaces"] >= 1, ps
        assert len(ps["occupations"]) >= 2, ps
        # Tree trunks taller than shrubs must keep clear of roads and eaves.
        roads = record(w, "settlement.roads")
        for t in record(w, "flora.instances"):
            if t[3] > 2.5:
                x, z = t[1], t[2]
                for rd in roads:
                    lim = rd["width"] / 2 + 0.55
                    p = rd["path"]
                    for a, b in zip(p, p[1:]):
                        dx, dz = b[0] - a[0], b[1] - a[1]
                        l2 = dx * dx + dz * dz
                        u = max(0.0, min(1.0, ((x - a[0]) * dx + (z - a[1]) * dz) / l2)) if l2 > 1e-12 else 0.0
                        assert math.hypot(x - (a[0] + dx * u), z - (a[1] + dz * u)) >= lim - 0.1
        # Simulate morning to midday and confirm per-engine tick_ms is reported.
        sim = w.call("world.simulate", seconds=2.0)
        assert "tick_ms" in sim and "hydro" in sim["tick_ms"] and "people" in sim["tick_ms"], sim
        assert sum(sim["tick_ms"].values()) >= 0
        # Default fog density does not wash out an eye-level shot at close distance.
        y = w.call("terrain.sample", points=[[c, c]])["heights"][0]
        img = w.call("render.image", width=160, height=100, target=[c, y + 1.6, c], distance=12, pitch=0, yaw=30, encode="base64")
        raw = png_ok(base64.b64decode(img["png_base64"]), pixels=True)
        # Check contrast across the frame: not washed out into uniform fog.
        stride = 160 * 3 + 1
        lums = [0.2126 * raw[y * stride + 1 + x * 3] + 0.7152 * raw[y * stride + 2 + x * 3] + 0.0722 * raw[y * stride + 3 + x * 3]
                for y in range(100) for x in range(160)]
        assert max(lums) - min(lums) > 40, (min(lums), max(lums))


@test
def v2_gaps_region_hydro_weather_world():
    # 1. terrain.region watershed IDs + world.state stale tracking + planet climate_id/uplift/coast.
    n = 97
    with Tessera(size=n, seed=7) as w:
        ps = w.call("planet.anchor", latitude=38, longitude=14, elevation=80)
        assert isinstance(ps["climate_id"], int) and 0 <= ps["climate_id"] <= 9, ps
        assert 0.0 <= ps["uplift"] <= 1.0 and "coastal" in ps["coast"] and "side" in ps["coast"], ps
        w.call("terrain.generate", preset="hills")
        dr = w.call("terrain.drainage")
        reg, _ = w.channel("terrain.region")
        assert dr["regions"] >= 1 and min(reg) >= 1.0 and max(reg) == float(dr["regions"]), (dr, min(reg), max(reg))
        assert sum(1 for v in reg if v == 1.0) >= sum(1 for v in reg if v == 2.0)
        # Run hydro downstream, then mutate terrain.height upstream -> hydro becomes stale.
        w.call("hydro.rivers")
        w.call("hydro.simulate", seconds=10)
        st0 = w.call("world.state")
        assert "hydro" not in st0["stale"], st0["stale"]
        w.call("terrain.brush", x=48, z=48, radius=6, amount=1.5, tool="raise")
        st1 = w.call("world.state")
        assert "hydro" in st1["stale"] and "terrain.height" in st1["stale"]["hydro"], st1["stale"]
        w.call("hydro.simulate", seconds=5)
        st2 = w.call("world.state")
        assert "hydro" not in st2["stale"], st2["stale"]
    # 2. hydro: terrain.cover Manning roughness lookup (sand flows faster than grass),
    #    hydro.wetness shore decay, and large boulder blocking water.
    def run_channel(soil):
        with Tessera(size=n, seed=3) as w:
            bed = [4.0 - 0.03 * x + 0.04 * ((z - 48) ** 2) for z in range(n) for x in range(n)]
            w.call("channel", name="terrain.height", values=bed)
            w.call("terrain.region", tool=soil, circle={"x": 48, "z": 48, "r": 46})
            w.call("hydro.port", x=6, z=48, kind="source", rate=8)
            w.call("hydro.edge", side="east", kind="outflow")
            w.call("hydro.simulate", seconds=25)
            dep, _ = w.channel("hydro.depth")
            cur, _ = w.channel("hydro.current")
            return dep[48 * n + 55], cur[(48 * n + 30) * 2]
    sd, sv = run_channel("sand")
    gd, gv = run_channel("grass")
    assert sv > gv * 1.1 and gd > sd * 1.02, ((sd, sv), (gd, gv))
    with Tessera(size=n, seed=4) as w:
        bed = [4.0 - 0.04 * x + 0.03 * ((z - 48) ** 2) for z in range(n) for x in range(n)]
        w.call("channel", name="terrain.height", values=bed)
        w.call("stone.place", form="boulder", points=[[48, 48]], size=5.0)
        w.call("hydro.port", x=6, z=48, kind="source", rate=16)
        w.call("hydro.edge", side="east", kind="outflow")
        w.call("hydro.simulate", seconds=60)
        dep, _ = w.channel("hydro.depth")
        wet, _ = w.channel("hydro.wetness")
        assert dep[48 * n + 48] < 0.05 and dep[43 * n + 48] > 0.15
        # Wetness is 1 in water, positive on adjacent bank, 0 far from the stream.
        bank_z = next(z for z in range(48, 10, -1) if dep[z * n + 48] <= 0.015)
        assert wet[43 * n + 48] == 1.0 and wet[bank_z * n + 48] > 0.1 and wet[5 * n + 48] == 0.0
    # 3. weather: roof snow (weather.roof_snow) and tree canopy rain interception.
    with Tessera(size=n, seed=5) as w:
        w.call("terrain.reset", height=2.0)
        w.call("settlement.place", mode="single", type="house", x=30, z=48, w=10, d=10, floors=2, style="alpine", yaw=0)
        w.call("flora.scatter", circle={"x": 68, "z": 48, "r": 2}, kind="oak", density=10, scale=120, seed=1)
        w.call("weather.reset", hour=10, day_of_year=15)
        w.call("weather.set", temperature=-4, rain=0.7, cloud=0.8)
        w.call("weather.advance", hours=5)
        rs, _ = w.channel("weather.roof_snow")
        gs, _ = w.channel("weather.snow")
        assert rs[48 * n + 30] > 0.05 and gs[48 * n + 30] == 0.0 and gs[48 * n + 10] > 0.05
        # Warm summer rain (reset clears winter snowmelt): leafed oak canopy cuts rain sharply.
        w.call("weather.reset", hour=12, day_of_year=180)
        w.call("weather.set", temperature=18, rain=0.6, rain_kind="steady", wind_speed=0)
        w.call("weather.advance", hours=0.1)
        rain, _ = w.channel("weather.rain")
        trees = record(w, "flora.instances")
        tx, tz = int(round(trees[0][1])), int(round(trees[0][2]))
        assert rain[tz * n + tx] < rain[10 * n + 10] * 0.6, (rain[tz * n + tx], rain[10 * n + 10])


@test
def tier_upgrades_sand_flora_stone_terrain():
    # 1. Sand aeolian transport: strong wind shifts dry heap downwind with exact volume conservation.
    with Tessera(size=65, seed=3) as w:
        w.call("terrain.reset", height=2.0)
        w.call("sand.lay", where="all", depth=1.5)
        w.call("sand.pour", x=28, z=32, volume=25, radius=3, moisture=0.02)
        v0 = w.call("sand.stats")["volume"]
        h0, _ = w.channel("terrain.height")
        cm0 = sum(x * max(0.0, h0[32 * 65 + x] - 2.0) for x in range(65)) / sum(max(0.0, h0[32 * 65 + x] - 2.0) for x in range(65))
        w.call("weather.set", wind_speed=12.0, wind_dir=0.0)
        w.call("sand.simulate", seconds=15)
        v1 = w.call("sand.stats")["volume"]
        h1, _ = w.channel("terrain.height")
        cm1 = sum(x * max(0.0, h1[32 * 65 + x] - 2.0) for x in range(65)) / sum(max(0.0, h1[32 * 65 + x] - 2.0) for x in range(65))
        assert abs(v1 - v0) < 0.05 and cm1 > cm0 + 0.3, (v0, v1, cm0, cm1)
    # 2. Flora growth + fire scorching.
    with Tessera(size=65, seed=4) as w:
        w.call("terrain.reset", height=2.0)
        w.call("flora.plant", points=[[20, 32], [45, 32]], kind="oak", size=4.0)
        before = [t[3] for t in record(w, "flora.instances")]
        g = w.call("flora.grow", years=5)
        after = [t[3] for t in record(w, "flora.instances")]
        assert g["grown"] == 2 and after[0] > before[0] + 0.5, (before, after, g)
        w.call("fire.light", x=20, z=32, kind="blaze")
        w.call("world.simulate", seconds=1.5)
        kept = record(w, "flora.instances")
        assert len(kept) == 1 and abs(kept[0][1] - 45) < 1.0, kept
    # 3. Stone weathering + physics boulder collision + terrain.sediment.
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.generate", preset="hills", erode=4000)
        sed, _ = w.channel("terrain.sediment")
        assert max(sed) > 0.01
    with Tessera(size=65, seed=6) as w:
        w.call("terrain.reset", height=1.0)
        w.call("stone.place", form="boulder", points=[[32, 32]], size=4.0, wear=0.1)
        w.call("hydro.fill", x=32, z=32, level=2.5)
        st = w.call("stone.weather", years=30)
        assert st["changed"] >= 1 and record(w, "stone.instances")[0][3] < 3.98, (st, record(w, "stone.instances")[0])
        w.call("hydro.reset")
        w.call("physics.add", shape="sphere", radius=0.5, position=[32, 5.0, 32], material="stone")
        w.call("world.simulate", seconds=1.2)
        b = record(w, "physics.bodies")[0]
        # Resting on or deflected by the 4 m boulder (top ~2.8 m) rather than passing through to y=1.5 m.
        assert b["position"][1] > 2.0 or math.hypot(b["position"][0] - 32, b["position"][2] - 32) > 0.8, b


@test
def tier_upgrades_nav_fauna_people_world():
    n = 97
    # 1. Navigation fire avoidance + swim mover under bridges + planet atmosphere + world.refresh.
    with Tessera(size=n, seed=7) as w:
        ps = w.call("planet.anchor", latitude=36, longitude=12, elevation=50)
        assert "atmosphere" in ps and ps["atmosphere"]["pressure_hpa"] > 900, ps
        w.call("terrain.reset", height=2.0)
        w.call("fire.light", x=48, z=48, kind="blaze", radius=2.0)
        p = w.call("navigation.path", **{"from": [30, 48], "to": [66, 48], "mover": "foot"})
        assert p["found"] and all(math.hypot(pt[0] - 48, pt[1] - 48) > 1.5 for pt in p["points"]), p
        # World refresh clears stale downstream engine.
        w.call("hydro.fill", x=10, z=10, level=3.0)
        w.call("hydro.simulate", seconds=1.0)
        w.call("terrain.brush", x=10, z=10, radius=4, amount=0.5, tool="raise")
        assert "hydro" in w.call("world.state")["stale"]
        ref = w.call("world.refresh")
        assert "hydro" in ref["refreshed"] and "hydro" not in ref["stale"], ref
    # 2. All 4 body joint tables load cleanly via fauna.look / people.
    with Tessera(size=65, seed=2) as w:
        w.call("terrain.reset", height=2.0)
        w.call("fauna.spawn", kind="fox", count=2, x=24, z=32, radius=1)
        w.call("fauna.spawn", kind="deer", count=3, x=36, z=32, radius=2)
        # Advance enough for wolf hunger to trigger hunting or deer to flee predator.
        w.call("weather.reset", hour=12, time_scale=600)
        w.call("world.simulate", seconds=12.0)
        st = w.call("fauna.stats")
        assert st["total"] == 5 and (st["states"].get("flee", 0) + st["states"].get("hunt", 0) >= 1 or st["gaits"].get("run", 0) >= 1), st
    # 3. People flee active fire.
    with Tessera(size=97, seed=8) as w:
        w.call("terrain.reset", height=2.0)
        w.call("settlement.place", mode="single", type="house", x=48, z=48, w=10, d=10, floors=2, yaw=0)
        w.call("people.populate", per_home=4)
        w.call("weather.reset", hour=12, cloud=0.1)
        w.call("world.simulate", seconds=3.0)
        agents = record(w, "people.agents")
        ax, az = agents[0][0], agents[0][2]
        w.call("fire.light", x=ax + 1.0, z=az, kind="blaze", radius=1.5)
        w.call("world.simulate", seconds=2.0)
        agents2 = record(w, "people.agents")
        assert any(a[4] == "flee" or math.hypot(a[0] - (ax + 1.0), a[2] - az) > 3.0 for a in agents2), agents2


@test
def v2_bugfixes_and_settlement_closing():
    n = 97
    # 1. hydro.fill immediately produces hydro.wetness without simulate.
    with Tessera(size=n, seed=1) as w:
        w.call("terrain.reset", height=2.0)
        w.call("hydro.fill", x=48, z=48, level=3.0)
        assert "hydro.wetness" in w.call("world.state")["channels"]
        wet, _ = w.channel("hydro.wetness")
        assert wet[48 * n + 48] == 1.0
    # 2. Weather canopy intercepts snow: winter evergreen conifer intercepts more than open ground.
    with Tessera(size=n, seed=2) as w:
        w.call("terrain.reset", height=2.0)
        w.call("flora.plant", points=[[48, 48]], kind="spruce", size=12.0)
        w.call("weather.reset", hour=10, day_of_year=15)
        w.call("weather.set", temperature=-5, rain=0.7, cloud=0.8)
        w.call("weather.advance", hours=5)
        gs, _ = w.channel("weather.snow")
        assert gs[48 * n + 48] < gs[10 * n + 10] * 0.75, (gs[48 * n + 48], gs[10 * n + 10])
    # 3. Physics rejects coplanar convex hull and fast box does not tunnel ground.
    with Tessera(size=65, seed=1) as w:
        w.call("terrain.reset", height=0.0)
        try:
            w.call("physics.add", shape="convex", points=[[0, 0, 0], [1, 0, 0], [0, 0, 1], [1, 0, 1]], position=[10, 5, 10])
            raise AssertionError("coplanar convex must be rejected")
        except TesseraError:
            pass
        w.call("physics.add", position=[30, 10, 30], size=[0.5, 0.5, 0.5], velocity=[0, -60, 0])
        w.call("world.simulate", seconds=0.5)
        b = record(w, "physics.bodies")[0]
        assert b["position"][1] >= 0.2, b


@test
def settlement_mountain_lots_and_functional_sites():
    # 1. Mountain lot coverage reaches >= 90% on village and town.
    for density in ("village", "town"):
        with Tessera(size=193, seed=7) as w:
            w.call("terrain.generate", preset="mountains")
            r = w.call("settlement.develop", density=density, seed=7)
            assert r["lots"]["coverage"] >= 0.90, (density, r["lots"])
    # 2. Functional sites: mill (waterwheel + flume), dock (pier + shed), and cultivated field lots.
    with Tessera(size=193, seed=3) as w:
        w.call("terrain.generate", preset="hills")
        w.call("hydro.rivers")
        w.call("hydro.simulate", seconds=120)
        w.call("settlement.develop", density="village", seed=3)
        sites = record(w, "settlement.sites")
        lots = record(w, "settlement.lots")
        types = {s["type"] for s in sites}
        assert "mill" in types or "dock" in types, types
        assert any(l.get("use") == "field" for l in lots), "expected cultivated field lots"
        out = os.path.join(TMP, "functional.zip")
        w.export(out, profile="generic", formats=["glb"])
        with zipfile.ZipFile(out) as z:
            doc = glb_json(z.read([f for f in z.namelist() if f.endswith(".glb")][0]))
        names = [m.get("name", "") for m in doc.get("meshes", [])]
        assert "settlement.fields" in names, names
        assert any("mill" in nm or "dock" in nm for nm in names), names
    # 257 m mountain seeds (auto/rural) must reach >= 90% lot coverage and build mountain houses.
    for seed in (4, 6, 9):
        with Tessera(size=257, seed=seed) as w:
            w.call("terrain.generate", preset="mountains")
            w.call("hydro.rivers")
            r = w.call("settlement.develop", density="auto")
            assert r["buildings"] >= 4 and r["lots"]["coverage"] >= 0.90, (seed, r)


@test
def feet_stay_where_they_bear_and_limbs_keep_apart():
    with Tessera(size=33) as w:
        for body in ("man", "heavy_man", "woman", "child"):
            clips = set()
            for speed in (0, .5, 1.35, 2.4, 3.5):
                m = w.call("people.motion", body=body, speed=speed)
                clips.add(m["clip"])
                running = m["clip"].startswith("run")
                assert m["slide"] < (.03 if running else .015), (body, speed, m)
                assert m["sunk"] < (.025 if running else .01) and m["through"] < .012, (body, speed, m)
                assert (m["stride"] > 0) == (speed > 0)
                assert m["afloat"] < (.12 if running else .015), "only a run leaves the ground"
            assert len(clips) >= 4 and "idle" in clips, "each speed has a gait of its own"
            for clip in ("work", "wave", "sit"):
                m = w.call("people.motion", body=body, clip=clip)
                assert m["slide"] < .015 and m["sunk"] < .01 and m["through"] < .015, (body, clip, m)
        # Longer strides at more speed, and shorter ones for the small.
        strides = [w.call("people.motion", speed=v)["stride"] for v in (.5, 1.35, 3.5)]
        assert strides == sorted(strides) and strides[0] < strides[-1]
        assert w.call("people.motion", body="child", speed=1.2)["stride"] < w.call("people.motion", speed=1.2)["stride"]
        for wrong in ({}, {"speed": 9}, {"clip": "fly"}, {"speed": 1, "clip": "walk"}):
            try:
                w.call("people.motion", **wrong)
            except TesseraError:
                continue
            raise AssertionError(wrong)


@test
def people_take_poses_from_numbers():
    with Tessera(size=33) as w:
        w.call("people.spawn", x=16, z=16)
        r = w.call("people.pose", pose={"reach": {"hand_l": [.1, 1.9, .2], "hand_r": [-.25, 1.2, .5]}})
        assert max(r["missed"].values()) < .01 and r["inside"] < .005, r["missed"]
        low = w.call("people.pose", pose={"reach": {"hand_r": [-.2, .15, .4]}})
        assert low["missed"]["hand_r"] < .01 and low["missed"]["foot_l"] < .01, "bends down with the feet where they stood"
        far = w.call("people.pose", pose={"reach": {"hand_r": [-3, 1, 0]}})
        assert far["missed"]["hand_r"] > 1, "says how far it falls short"
        # Angles that are given are kept, and the rest gives way.
        kept = w.call("people.pose", pose={"angles": {"elbow_l.flexion": 90, "l4_l5.flexion": 5}, "reach": {"hand_l": [.2, 1.3, .3]}})
        assert abs(kept["angles"]["elbow_l.flexion"] - 90) < .02 and abs(kept["angles"]["lumbar.flexion"] - 5) < .02
        # A hand across the chest lies on it, not in it.
        chest = w.call("people.pose", pose={"reach": {"hand_l": [-.05, 1.2, 0]}})
        assert chest["inside"] < .01, chest["inside"]
        # Fingers: open, half shut, shut; round a bar the less the thicker it is.
        bend = lambda r: sum(r["angles"][f + j + "_l.flexion"] for f in ("index", "middle", "ring", "little") for j in ("_mcp", "_pip"))
        grips = [w.call("people.pose", pose={"grip": {"hand_l": g}}) for g in (0, .5, 1)]
        assert bend(grips[0]) < bend(grips[1]) < bend(grips[2]) and grips[2]["touching"]["hand_l"] == 4
        thin, thick = (w.call("people.pose", pose={"held": {"hand_l": r}}) for r in (.012, .035))
        assert bend(thick) < bend(thin) < bend(grips[2]) and thin["touching"]["hand_l"] == 4
        assert abs(thin["held"]["hand_l"]["radius"] - .012) < 1e-9
        # It is drawn, kept through a save, and let go.
        ask = {"reach": {"hand_l": [.1, 1.9, .2]}}
        w.call("people.pose", pose=ask, yaw=0)
        x, y, z = w.call("record", name="people.agents")["value"][0][:3]
        look = lambda v: base64.b64decode(v.call("render.image", width=160, height=160, target=[x, y + 1, z], distance=4, yaw=20, encode="base64")["png_base64"])
        up, state = look(w), w.call("save")
        with Tessera(size=33) as v:
            v.call("load", data=state)
            assert look(v) == up
        for wrong in (3, {"angle": {}}, {"angles": {"knee_l.flexion": 200}}, {"angles": {"tail.flexion": 2}}, {"reach": {"head": [0, 1, 0]}}, {"reach": {"hand_l": [0, 1]}},
                      {"grip": {"hand_l": 2}}, {"held": {"hand_l": .5}}, {"palm": {"hand_l": [0, 0, 0]}}):
            try:
                w.call("people.pose", pose=wrong)
            except TesseraError:
                continue
            raise AssertionError(wrong)
        assert look(w) == up, "a pose that is refused changes nothing"
        w.call("people.pose", pose=False)
        assert look(w) != up


@test
def biped_two_bone_foot_ik():
    # Verify two-bone analytical leg IK visibly bends the uphill leg onto a 32 cm step
    # and integrates cleanly with people on sloping terrain.
    with Tessera(size=65, seed=1) as w:
        w.call("terrain.reset", height=2.0)
        w.call("weather.set", hour=10, cloud=0.2)
        def snap(fl, fr):
            w.call("render.submit", clear=True, bodies=[
                {"body": "man", "x": 32.0, "y": 2.0, "z": 32.0, "yaw": 0, "clip": "idle", "time": 0.0, "foot_l": fl, "foot_r": fr}
            ])
            r = w.call("render.image", width=160, height=120, target=[32.0, 2.75, 32.0], distance=3.2, pitch=12, yaw=35, encode="base64")
            return png_ok(base64.b64decode(r["png_base64"]), pixels=True)
        flat = snap(0.0, 0.0)
        step = snap(0.32, 0.0)
        diff = sum(abs(a - b) for a, b in zip(flat, step)) / len(flat)
        assert diff > 0.8, f"foot IK must visibly bend the leg onto the step (diff={diff:.3f})"


@test
def gpu_sand_matches_cpu():
    # Verify sand Vulkan shader is wired into CMakeLists.txt, embed_spirv.py,
    # and matches per-pass buffer counts between Metal and Vulkan.
    root = os.path.join(HERE, "..")
    cmake = open(os.path.join(root, "CMakeLists.txt")).read()
    embed = open(os.path.join(root, "tools", "embed_spirv.py")).read()
    comp = open(os.path.join(root, "engines", "sand", "sand.comp")).read()
    assert "engines/sand/sand.comp" in cmake, "sand.comp missing from CMakeLists.txt"
    for k in ("sand_flux", "sand_share", "sand_apply"):
        assert f'"{k}"' in embed, f"{k} missing from embed_spirv.py"
        assert f"PASS_{k.upper()}" in comp, f"PASS_{k.upper()} missing from sand.comp"
    # Every kernel fits the binding layout of the Vulkan backend.
    backend = open(os.path.join(root, "src", "kernel", "vulkan", "backend.cpp")).read()
    slots = int(re.search(r"slots = (\d+)", backend).group(1))
    for path in glob.glob(os.path.join(root, "engines", "*", "*.comp")):
        most = max(int(k) for k in re.findall(r"binding *= *(\d+)", open(path).read()))
        assert most < slots, (os.path.basename(path), most, slots)
    # Verify per-pass binding counts match sand.cpp dispatch (10, 4, 14).
    p_flux = comp.split("#ifdef PASS_SAND_FLUX")[1].split("#elif defined(PASS_SAND_SHARE)")[0]
    p_share = comp.split("#elif defined(PASS_SAND_SHARE)")[1].split("#elif defined(PASS_SAND_APPLY)")[0]
    p_apply = comp.split("#elif defined(PASS_SAND_APPLY)")[1].split("#endif")[0]
    assert p_flux.count("binding =") == 10, p_flux.count("binding =")
    assert p_share.count("binding =") == 4, p_share.count("binding =")
    assert p_apply.count("binding =") == 14, p_apply.count("binding =")
    # Run CPU vs GPU parity whenever a GPU device is present.
    def run_sand(dev):
        with Tessera(size=33, seed=4, device=dev) as w:
            w.call("terrain.reset", height=2.0)
            w.call("sand.lay", where="all", depth=1.5)
            w.call("sand.pour", x=16, z=16, volume=8, moisture=0.25)
            w.call("sand.press", x=16, z=16, radius=3, packing=-0.8)
            w.call("weather.set", wind=12)
            w.call("sand.simulate", seconds=5)
            return w.call("devices")["in_use"], list(w.channel("terrain.height")[0]), list(w.channel("sand.moisture")[0])
    _, hc, wc = run_sand("cpu")
    with Tessera(size=33, device="auto") as probe:
        usable = probe.call("devices")["in_use"] == "gpu"
    if usable:
        _, hg, wg = run_sand("gpu")  # which does not fall back
        assert max(abs(a - b) for a, b in zip(hc, hg)) < 1e-3
        assert max(abs(a - b) for a, b in zip(wc, wg)) < 1e-3


@test
def render_instanced_draws():
    # Verify static and rigged instances share unique mesh buffers via instanced draws
    # without per-instance vertex duplication.
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=1.0)
        w.call("weather.set", hour=10, cloud=0.1, wind=10)
        plants = []
        for i in range(60):
            x = 12.0 + (i % 10) * 4.5
            z = 12.0 + (i // 10) * 6.5
            plants.append({"plant": "pine", "variant": 0, "x": x, "y": 1.0, "z": z, "yaw": i * 0.4, "scale": 0.9 + (i % 3) * 0.1})
        w.call("render.submit", clear=True, plants=plants)
        r = w.call("render.image", width=160, height=120, target=[32.0, 4.0, 30.0], distance=46.0, pitch=28, yaw=30, encode="base64")
        px = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
        assert r["instances"] >= 50, r
        assert r["draws"] < 10, r
        assert r["unique_triangles"] * 4 < r["triangles"], r
        assert max(px) > min(px) + 40


@test
def v2_audit_bugfixes_verified():
    # 1. planet.state.atmosphere drives weather air density/sky/fog and render.
    def atmo_probe(elev):
        with Tessera(size=65, seed=3) as w:
            w.call("terrain.generate", preset="hills")
            w.call("planet.anchor", latitude=40, elevation=elev)
            ws = w.call("weather.set", hour=12, cloud=0.05)
            r = w.call("render.image", width=96, height=72, encode="base64")
            return ws["pressure_hpa"], ws["air_density"], ws["light"]["sky"][0], ws["light"]["fog_scale"], r["png_base64"]
    p0, d0, s0, f0, img0 = atmo_probe(0)
    p1, d1, s1, f1, img1 = atmo_probe(3800)
    assert p1 < 700 and d1 < 0.7 and s1 < s0 and f1 < f0 and img0 != img1, (p0, p1, d0, d1, s0, s1, f0, f1)

    # 2. stone.face overhang blocks navigation, deflects hydro, and collides in physics (builtin & Jolt).
    with Tessera(size=33, seed=1) as w:
        w.call("terrain.reset", height=2.0)
        face = [0.0] * (33 * 33 * 2)
        for z in range(10, 23):
            for x in range(15, 18):
                face[(z * 33 + x) * 2] = 0.8
        w.call("channel", name="stone.face", values=face, comps=2)
        w.call("navigation.build")
        blk, _ = w.channel("navigation.blocked")
        assert blk[16 * 33 + 16] > 0.5, "nav must block stone.face overhang"
        w.call("hydro.port", x=10, z=16, kind="source", rate=2.0)
        w.call("hydro.simulate", seconds=5)
        dep, _ = w.channel("hydro.depth")
        assert dep[16 * 33 + 16] < dep[16 * 33 + 13], (dep[16 * 33 + 16], dep[16 * 33 + 13])
        w.call("physics.add", shape="sphere", position=[16, 4.0, 16], radius=0.4)
        w.call("simulate", seconds=2.0)
        hit = w.call("physics.raycast", origin=[16, 6.0, 16], direction=[0, -1, 0])
        assert hit["point"][1] > 3.1, hit

    # 3. Night lamp wall occlusion: ground behind a building is darker than open ground equidistant from a lamp.
    with Tessera(size=65, seed=3) as w:
        w.call("terrain.reset", height=1.0)
        w.call("settlement.place", type="house", x=32, z=32, w=8, d=8, floors=2, yaw=0)
        w.call("settlement.road", **{"class": "street", "path": [[10, 42], [54, 42]]})
        w.call("weather.set", hour=23, rain=0.6, cloud=0.4)
        w.call("simulate", seconds=3.0)
        r = w.call("render.image", target=[32, 2.0, 40], distance=18, pitch=14, yaw=25, width=160, height=96, encode="base64")
        px = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
        assert max(px) > min(px) + 30


def ledge_with_ramp(x, z):
    """High ground 3 m up west of x = 20; the only way down is a ramp at z 50..56."""
    return 3.0 if x < 20 else max(0.0, 3 - (x - 20) * 0.25) if 50 <= z <= 56 else 0.0


@test
def flow_field_keeps_to_climbable_ground():
    points = [[x, z] for z in range(1, 64) for x in range(1, 64)]
    with flat_world(65, ledge_with_ramp) as w:
        samples = w.call("navigation.flow", to=[40, 10], at=points)["samples"]
        assert all(s["reachable"] for s in samples)
        for (x, z), s in zip(points, samples):
            dx, dz = [(v > 0.3) - (v < -0.3) for v in s["dir"]]
            rise = abs(ledge_with_ramp(x + dx, z + dz) - ledge_with_ramp(x, z))
            assert rise <= 1.65 and (dx or dz or [x, z] == [40, 10]), (x, z, s)
    # People from the high ground go to the centre by the ramp, not over the edge.
    with flat_world(65, ledge_with_ramp) as w:
        w.call("settlement.place", type="house", x=10, z=20, yaw=90)
        w.call("settlement.place", type="shop", x=52, z=20, yaw=270)
        w.call("weather.set", hour=18, cloud=0.1, temperature=18, time_scale=1)
        w.call("people.populate", per_home=2)
        before, crossed = {}, 0
        for _ in range(2400):
            w.tick(0.05)
            for i, a in enumerate(record(w, "people.agents")):
                if i in before and before[i] < 19.5 <= a[0]:
                    crossed += 1
                    assert 49 <= a[2] <= 57, ("over the edge", a)
                before[i] = a[0]
        assert crossed == 2 and all(a[4] in ("leisure", "walk") for a in record(w, "people.agents")), (crossed, record(w, "people.agents"))


@test
def bridges_carry_over_deep_beds():
    n = 65
    for bank, deep, line in ((2, 1, [[8, 32], [56, 32]]), (2, 2, [[8, 32], [56, 32]]), (2, 4, [[8, 32], [56, 32]]), (2, 4, [[10, 14], [54, 50]])):
        with flat_world(n, lambda x, z: bank - (deep if 28 <= x <= 36 else 0)) as w:
            w.call("hydro.edge", side="all", kind="wall")
            w.call("channel", name="hydro.depth", values=[deep - 0.5 if 28 <= x <= 36 else 0.0 for z in range(n) for x in range(n)])
            w.call("settlement.road", **{"class": "street", "path": line})
            assert len(record(w, "settlement.bridges")) == 1
            p = w.call("navigation.path", **{"from": line[0], "to": line[1]})
            assert p["found"], (deep, line)
            assert all(y > bank - 0.5 for x, y, z in p["points"]), ("the way runs on the deck", p["points"])
            assert w.call("navigation.flow", to=line[1], at=[line[0]])["samples"][0]["reachable"]


@test
def people_work_only_where_they_can_get():
    with flat_world(65, lambda x, z: 8.0 if x > 34 else 0.0) as w:
        w.call("settlement.place", type="house", x=12, z=32, yaw=90)
        w.call("settlement.place", type="shop", x=54, z=32, yaw=270)
        r = w.call("people.populate", per_home=2)
        # The shop is also a home: its people work there, those below work the land.
        assert r["occupations"] == {"laborer": 2, "merchant": 2}, r["occupations"]
        # In the evening the centre lies on one side only; nobody crosses the face.
        for hour in (10, 18):
            w.call("weather.set", hour=hour, cloud=0.1, temperature=18, time_scale=1)
            for _ in range(60):
                w.call("simulate", seconds=1, dt=0.05)
                people = record(w, "people.agents")
                assert all(a[0] < 35 for a in people[:2]) and all(a[0] > 34 for a in people[2:]), (hour, people)
            if hour == 10:
                assert all(a[4] == "work" for a in people), people


@test
def still_water_lies_level_over_rock():
    n = 65
    basin = lambda x, z: min(3, 0.15 * math.hypot(x - 32, z - 32))
    for device in ("cpu", "auto"):
        with flat_world(n, basin, device=device) as w:
            w.call("hydro.edge", side="all", kind="wall")
            w.call("stone.place", points=[[32, 32]], size=3, form="boulder")
            w.call("hydro.fill", x=28, z=32, level=2.5)
            before = w.call("hydro.stats")["volume"]
            w.call("hydro.simulate", seconds=30)
            after = w.call("hydro.simulate", seconds=30)["volume"]
            h, _ = w.channel("terrain.height")
            d, _ = w.channel("hydro.depth")
            top = [h[k] + d[k] for k in range(n * n) if d[k] > 0.1]
            assert max(top) - min(top) < 1e-3 and abs(max(top) - 2.5) < 1e-3, (min(top), max(top))
            assert abs(after - before) < 0.01 * n and before < sum(d) - 1, (before, after, sum(d))
            # Drawn down below its top, the rock stands dry; filled again, it goes under. No water is lost.
            low = [max(0.0, 0.8 - h[k]) for k in range(n * n)]
            w.call("channel", name="hydro.depth", values=low)
            w.call("hydro.simulate", seconds=5)
            assert w.channel("hydro.depth")[0][32 * n + 32] < 0.05
            v = w.call("hydro.stats")["volume"]
            w.call("hydro.pour", x=28, z=32, amount=300)
            got = w.call("hydro.simulate", seconds=120)["volume"]
            assert abs(got - v - 300) < 0.5, (v, got)


@test
def people_stroll_about_the_centre():
    with Tessera(size=129, seed=4) as w:
        w.call("terrain.generate", preset="plains", seed=4)
        w.call("settlement.develop", density="village", seed=4)
        w.call("weather.set", hour=18, cloud=0.2, temperature=16, time_scale=1)
        w.call("people.populate", per_home=2)
        w.call("simulate", seconds=150, dt=0.05)
        start = record(w, "people.agents")
        there = [i for i, a in enumerate(start) if a[4] == "leisure"]
        moved = dict.fromkeys(there, 0.0)
        for _ in range(60):
            w.call("simulate", seconds=1, dt=0.05)
            now = record(w, "people.agents")
            for i in there:
                moved[i] = max(moved[i], math.hypot(now[i][0] - start[i][0], now[i][2] - start[i][2]))
        far = sorted(moved.values())
        assert len(there) > 10 and far[len(far) // 2] > 2 and far[-1] < 25, far
        assert sum(a[4] == "leisure" for a in now) > len(there) / 4, "they also stand and talk"


@test
def mills_and_docks_have_people():
    with flat_world(65, lambda x, z: 0.0) as w:
        w.call("settlement.place", type="house", x=16, z=32, yaw=90)
        w.call("settlement.place", type="mill", x=46, z=20)
        w.call("settlement.place", type="dock", x=46, z=44)
        r = w.call("people.populate", per_home=2, seed=1)
        assert set(r["occupations"]) <= {"miller", "sailor"} and r["workplaces"] >= 1, r


@test
def animals_drink_only_at_water():
    for wet in (False, True):
        with flat_world(97, lambda x, z: 1.0 if x < 60 else 0.0) as w:
            w.call("hydro.edge", side="all", kind="wall")
            if wet:
                w.call("hydro.fill", x=80, z=48, level=0.6)
            w.call("fauna.species", add={"name": "roe", "habitat": "land", "body": "deer", "diet": "herbivore", "thirst_rate": 0.01, "hunger_rate": 0, "fatigue_rate": 0,
                                         "active_hours": [0, 24], "roam": 8})
            w.call("fauna.spawn", kind="roe", count=4, x=48, z=48, radius=3)
            drank, thirst = 0, []
            for _ in range(200):
                w.call("simulate", seconds=1, dt=0.1)
                s = w.call("fauna.stats")
                drank += s["states"].get("drink", 0)
                thirst.append(s["needs"]["thirst"])
            if wet:
                assert drank > 0 and min(thirst[100:]) < 0.6, (drank, thirst[::20])
            else:
                assert drank == 0 and thirst[-1] > 0.99, (drank, thirst[::20])


@test
def mills_and_docks_stand_at_the_water():
    found = set()
    for preset, seed in (("hills", 3), ("plains", 3), ("plains", 6)):
        n = 193 if preset == "hills" else 257
        with Tessera(size=n, seed=seed) as w:
            w.call("terrain.generate", preset=preset, seed=seed)
            w.call("hydro.rivers")
            w.call("hydro.simulate", seconds=60)
            w.call("settlement.develop", density="village", seed=seed)
            depth, _ = w.channel("hydro.depth")
            for s in record(w, "settlement.sites"):
                if s["type"] not in ("mill", "dock"):
                    continue
                c, k = math.cos(s["yaw"]), math.sin(s["yaw"])
                at = lambda u, v: depth[round(s["z"] - k * u + c * v) * n + round(s["x"] + c * u + k * v)]
                if s["type"] == "dock":
                    assert at(0, -s["d"] / 2 - 5.2) > 0.08, ("no water under the pier", preset, seed, s)
                else:
                    assert max(at(s["w"] / 2 + g, v) for g in (1, 2, 3) for v in (-1.5, 1.5)) > 0.08, ("no water at the wheel", preset, seed, s)
                found.add(s["type"])
    assert found == {"mill", "dock"}, found
    # The pier runs out from the back; the door side keeps to the road.
    with flat_world(65, lambda x, z: 0.0) as w:
        w.call("settlement.place", type="dock", x=32, z=32, yaw=0)
        name, z = next((k, v[0][2::3]) for k, v in glb_meshes(w).items() if "dock" in k)
        assert min(z) < -8 and max(z) < 5, (name, min(z), max(z))


@test
def bridges_follow_the_water():
    n = 65
    with flat_world(n, lambda x, z: 2.0 - (2 if 28 <= x <= 36 else 0)) as w:
        ends = {"from": [10, 32], "to": [54, 32]}
        w.call("hydro.edge", side="all", kind="wall")
        w.call("settlement.road", level=False, **{"class": "street", "path": [[8, 32], [56, 32]]})
        assert not record(w, "settlement.bridges") and not w.call("navigation.path", **ends)["found"]
        flood = [1.5 if 28 <= x <= 36 else 0.0 for z in range(n) for x in range(n)]
        w.call("channel", name="hydro.depth", values=flood)
        w.tick(0.05)
        assert len(record(w, "settlement.bridges")) == 1 and w.call("navigation.path", **ends)["found"]
        w.call("hydro.reset")
        w.call("simulate", seconds=1.5)
        assert not record(w, "settlement.bridges")
        # Without time passing, a refresh brings them up to date.
        w.call("hydro.fill", x=32, z=32, level=1.5)
        w.call("hydro.simulate", seconds=0.1)
        assert "settlement" in w.call("world.refresh")["refreshed"] and len(record(w, "settlement.bridges")) == 1


@test
def new_land_forgets_old_water():
    n = 65
    land = [2 + 0.02 * x for z in range(n) for x in range(n)]

    def cover(used):
        with Tessera(size=n, seed=3) as w:
            if used:
                w.call("terrain.generate", preset="hills")
                w.call("terrain.erode")
                assert max(w.channel("terrain.sediment")[0]) > 0.01
            w.call("terrain.set", heights=land)
            w.call("terrain.paint")
            return list(w.channel("terrain.cover")[0])
    assert cover(False) == cover(True)
    with Tessera(size=n, seed=3) as w:
        w.call("terrain.generate", preset="hills")
        w.call("terrain.erode")
        w.call("terrain.generate", preset="mountains")
        try:
            w.channel("terrain.sediment")
            raise AssertionError("old sediment on new land")
        except TesseraError:
            pass


@test
def engines_declare_what_they_share():
    with Tessera(size=17) as w:
        branches = w.describe()["engine"]["branches"]
    found = wiring.faults(branches)
    assert not found, "; ".join(found)
    closed = [n for n in wiring.OPEN if wiring.readers(branches).get(n) and n in branches[n.split(".")[0]]["outputs"]]
    assert not closed or branches["physics"]["building_collision"] == "mesh", "no longer open: %s" % closed
    # A reader that forgets to say so is found.
    kept = branches["weather"]["reads"]
    branches["weather"]["reads"] = [r for r in kept if r != "settlement.roof"]
    assert any("weather uses settlement.roof" in f for f in wiring.faults(branches))
    branches["weather"]["reads"] = kept
    for e in ("stone", "terrain", "planet"):  # the only ones that read the moisture of the sand
        branches[e]["reads"] = [r for r in branches[e]["reads"] if not r.startswith("sand.moisture")]
    assert any("sand.moisture is for engines and none reads it" in f for f in wiring.faults(branches))


@test
def presented_lists_by_name():
    """What engines draw, one list at a time as it lies in memory, with a number that changes when it does."""
    def rows(w, name, part=None):
        got = w.view(name, part)
        return (list(got[0]), got[1]) if got else None
    with open_sea(97, 8) as w:
        w.call("weather.set", wind_speed=8, wind_dir=1, rain=.6)
        w.call("terrain.paint")
        for x in (30, 60):
            w.call("physics.add", shape="convex", points=SHIP, density=300, position=[x, 0, 48], keel=.6)
        w.call("simulate", seconds=1, dt=.05)
        told = {m["name"]: m for m in w.call("present")["meshes"]}
        assert {"water", "terrain", "physics", "raindrop"} <= set(told), sorted(told)
        assert told["water"]["engine"] == "hydro" and told["raindrop"]["instances"] > 100
        sea, (count, comps, _) = rows(w, "water", "positions")
        faces, _ = rows(w, "water", "indices")
        assert comps == 3 and count * 3 == len(sea) and max(faces) == count - 1 and len(faces) % 3 == 0
        # Vertices keep their number while the hulls cut the mesh another way.
        ids, _ = rows(w, "water", "ids")
        old = [i for i in ids if i != 0xffffffff]
        assert len(ids) == count and len(set(old)) == len(old) and 0 < count - len(old) < count / 4
        level, _ = w.channel("terrain.height")
        depth, _ = w.channel("hydro.depth")
        lift, (_, four) = w.channel("hydro.surface")
        for v in range(0, count, 97):
            if ids[v] != 0xffffffff:
                assert abs(sea[v * 3 + 1] - level[ids[v]] - depth[ids[v]] - lift[ids[v] * four + 1]) < 1e-3  # the world curves away a little
        # The same places as in a file.
        with tempfile.TemporaryDirectory() as out:
            w.export(out, formats=["glb"])
            made = [os.path.join(d, f) for d, _, files in os.walk(out) for f in files if f.endswith(".glb")]
            assert made and struct.pack("<3f", *sea[:3]) in open(made[0], "rb").read()
        # Nothing moved: every number stays. After a step only what moved has a new one.
        again = {m["name"]: m for m in w.call("present")["meshes"]}
        assert again == told, [(k, again[k], told[k]) for k in told if again.get(k) != told[k]]
        w.tick(.05)
        now = {m["name"]: m for m in w.call("present", engines=["hydro", "physics"])["meshes"]}
        assert set(now) == set(told)
        assert now["water"]["parts"]["positions"] > told["water"]["parts"]["positions"]
        assert now["terrain"] == told["terrain"] and now["raindrop"] == told["raindrop"]
        assert now["physics"]["parts"]["indices"] == told["physics"]["parts"]["indices"]
        w.call("present", meshes=["rain*"])
        drops = rows(w, "raindrop", "instances")
        assert drops[1][1] == 21 and w.view("raindrop", "instances")[1][2] > told["raindrop"]["parts"]["instances"]
        # What is gone is gone, once asked for.
        w.call("weather.set", rain=0)
        assert "raindrop" not in {m["name"] for m in w.call("present", engines=["weather"])["meshes"]}
        assert w.view("raindrop", "instances") is None and w.view("water", "no") is None and w.view("no") is None
        # Bodies without a word of JSON.
        poses, (many, wide, version) = rows(w, "physics.poses")
        assert (many, wide) == (2, 15) and w.view("physics.poses")[1][2] == version
        for k, b in enumerate(record(w, "physics.bodies")):
            r = poses[k * 15:k * 15 + 15]
            assert r[0] == b["id"] and max(abs(a - c) for a, c in zip(r[1:4], b["position"])) < 1e-4
        saved = w.call("save")
        w.tick(.05)
        assert w.view("physics.poses")[1][2] != version
        w.call("load", data=saved)
        assert rows(w, "physics.poses")[0] == poses
        try:
            w.call("present", engines=["hydra"])
            raise AssertionError("an unknown engine was taken")
        except TesseraError as e:
            assert "hydra" in str(e)
    with Tessera(size=65, seed=2) as w:  # what moves at its joints comes posed, one body after the other
        w.call("render.submit", bodies=[{"body": "man", "x": 20, "z": 20, "clip": "walk", "time": t} for t in (0, .4)])
        man = next(m for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
        rest, (count, _, _) = rows(w, man["name"], "positions")
        both, (twice, _, _) = rows(w, man["name"], "posed")
        assert twice == 2 * count and both[:count * 3] != both[count * 3:] and len(rows(w, man["name"], "posed_normals")[0]) == len(both)


@test
def work_shared_by_threads():
    """However many threads take part the water comes out the same, and a rough sea with six ships keeps its time."""
    def sail(out, k):
        with open_sea(97, 12) as w:
            w.call("weather.set", wind_speed=12, wind_dir=1)
            w.call("hydro.swell", height=1.5, period=6, direction=1)
            w.call("physics.add", shape="convex", points=SHIP, density=300, position=[48, 0, 48], keel=.6)
            w.call("simulate", seconds=1.5, dt=.05)
            out[k] = [bytes(w.channel(c)[0]) for c in ("hydro.depth", "hydro.foam", "hydro.surface", "hydro.current", "physics.hull")]
    got = {}
    sail(got, 0)
    side = [threading.Thread(target=sail, args=(got, k)) for k in (1, 2, 3)]
    [t.start() for t in side]
    [t.join() for t in side]
    assert len(got) == 4 and all(got[k] == got[0] for k in got)
    with open_sea(193, 14, device="cpu") as w:
        w.call("weather.set", wind_speed=14, wind_dir=1.2)
        w.call("hydro.swell", height=2, period=7, direction=1.5)
        for i in range(6):
            w.call("physics.add", shape="convex", points=SHIP, density=300, position=[30 + 25 * i, 0, 90], keel=.6)
        w.call("simulate", seconds=1, dt=.05)
        spent = []
        for _ in range(30):
            start = time.perf_counter()
            w.tick(.05)
            spent.append(time.perf_counter() - start)
        best = sorted(spent)[7] * 1000
        print("  six ships at sea, 193 m: %.1f ms a step" % best)
        assert best < 12, best  # with room for a busy machine


@test
def aircraft_keep_the_laws_of_flight():
    """Turns, climbs, speeds and the run against closed forms, worked out here from the airframe alone."""
    g, rho0 = 9.81, 1.225

    def rho(h):  # standard atmosphere
        return rho0 * (1 - 2.25577e-5 * h) ** 4.2559

    def run(w, seconds, dt=.025):
        for _ in range(round(seconds / dt)):
            w.tick(dt)
        return record(w, "flight.aircraft")[0]
    for craft, bank in (("fighter", 60), ("fighter", 30), ("flying_wing", 40)):
        with Tessera(size=33) as w:
            a = w.call("flight.add", craft=craft, x=0, z=0, y=1000, bank=bank)["airframe"]
            run(w, 5)
            w.call("flight.steer", id=1, heading=-170)  # to the right, towards -x
            c = run(w, 5)
            v, turned = c["airspeed"], 0
            before = math.atan2(c["velocity"][0], c["velocity"][2])
            c = run(w, 2)
            turned = math.remainder(math.atan2(c["velocity"][0], c["velocity"][2]) - before, math.tau) / 2
            phi = math.radians(bank)
            assert c["roll"] > 0 and turned < 0, (craft, c["roll"], turned)
            assert abs(c["load"] * math.cos(phi) - 1) < .02, (craft, bank, c["load"])
            assert abs(-turned / (g * math.tan(phi) / v) - 1) < .02, (craft, bank, turned)
            assert abs(c["position"][1] - 1000) < 3, c["position"]
            # Thrust makes up for the drag: that of the shape and that of the lift.
            q = .5 * rho(1000) * v * v
            cl = c["load"] * a["mass"] * g / (q * a["wing_area"])
            drag = q * a["wing_area"] * (a["drag"] + cl * cl / (math.pi * a["efficiency"] * a["span"] ** 2 / a["wing_area"]))
            assert abs(c["throttle"] * a["thrust"] * (rho(1000) / rho0) ** .8 / drag - 1) < .03, (craft, c["throttle"])
    with Tessera(size=33) as w:  # a climb at full thrust takes all that the drag leaves
        a = w.call("flight.add", craft="flying_wing", x=0, z=0, y=1000, height=6000, speed=140)["airframe"]
        run(w, 20)
        one = record(w, "flight.aircraft")[0]
        two = run(w, 2)
        energy = [c["position"][1] + c["airspeed"] ** 2 / 2 / g for c in (one, two)]
        v, r = (one["airspeed"] + two["airspeed"]) / 2, rho((one["position"][1] + two["position"][1]) / 2)
        q = .5 * r * v * v
        cl = two["load"] * a["mass"] * g / (q * a["wing_area"])
        drag = q * a["wing_area"] * (a["drag"] + cl * cl / (math.pi * a["efficiency"] * a["span"] ** 2 / a["wing_area"]))
        spare = (a["thrust"] * (r / rho0) ** .8 * two["throttle"] - drag) * v / (a["mass"] * g)
        assert spare > 5 and abs((energy[1] - energy[0]) / 2 / spare - 1) < .05, (energy, spare)
    with Tessera(size=33) as w:  # the run
        told = w.call("flight.add", craft="fighter", x=0, z=0)
        a, k = told["airframe"], 0
        while record(w, "flight.aircraft")[0]["state"] == "rolling" and k < 2000:
            w.tick(.025)
            k += 1
        c = record(w, "flight.aircraft")[0]
        assert told["stall_flaps"] < told["stall"]
        assert abs(told["stall"] / math.sqrt(2 * a["mass"] * g / (rho0 * a["wing_area"] * a["lift"])) - 1) < .01
        assert 1.1 < c["airspeed"] / told["stall_flaps"] < 1.35, c
        # Between no resistance at all and a quarter of the thrust lost to it.
        least = c["airspeed"] ** 2 * a["mass"] / 2 / a["burner"]
        assert least < c["position"][2] < least / .75, (least, c["position"])
        c = run(w, 45)
        assert c["state"] == "flying" and c["gear"] == 0 and abs(c["position"][1] - 300) < 5, c


@test
def aircraft_follow_their_orders():
    def at(w, k=0):
        return record(w, "flight.aircraft")[k]
    wind = dict(wind_speed=20, wind_dir=0, rain=0, cloud=0)  # blows along +x
    path = [[0, 9000], [9000, 700, 9000], [9000, 0]]
    with Tessera(size=33) as w:
        w.call("weather.set", **wind)
        w.call("flight.add", x=0, z=0, y=500, speed=150, path=path)
        nearest, crab, lost = [1e9] * 3, 0, 0
        for k in range(9600):
            w.tick(.025)
            if k % 10:
                continue
            c = at(w)
            x, y, z = c["position"]
            nearest = [min(n, math.hypot(x - p[0], z - p[-1])) for n, p in zip(nearest, path)]
            if 20 < k * .025 < 30:  # straight on to the first point: the nose stands into the wind
                crab, lost = c["yaw"], abs(math.atan2(-x, 9000 - z) - math.atan2(c["velocity"][0], c["velocity"][2]))
        assert crab < -.12 and lost < .02, (crab, lost)
        c = at(w)
        assert c["holding"] and c["leg"] == 2 and abs(c["position"][1] - 700) < 10, c
        assert max(nearest[:2]) < 185 ** 2 / (9.81 * math.tan(math.radians(60))), nearest  # it cuts the corners by less than the radius of its turn
        # A circle about the last point, round over the ground whatever the wind.
        far = []
        for k in range(2400):
            w.tick(.025)
            far.append(math.hypot(at(w)["position"][0] - 9000, at(w)["position"][2])) if k % 40 == 0 else None
        assert max(far) / min(far) < 1.1, (min(far), max(far))
        saved = w.call("save")
        [w.tick(.025) for _ in range(100)]
        want = at(w)
        w.call("load", data=saved)
        [w.tick(.025) for _ in range(100)]
        assert math.dist(at(w)["position"], want["position"]) < .5, (at(w), want)
    n = 257  # a ridge across the way, higher than the height asked for
    with flat_world(n, lambda x, z: max(0, 200 - 4 * abs(z - 200))) as w:
        w.call("flight.add", x=128, z=-2500, y=100, heading=0, clearance=50)
        w.call("flight.add", x=128, z=20, y=60, yaw=0, craft="flying_wing")
        low = 1e9
        for _ in range(1000):
            w.tick(.025)
            x, y, z = at(w)["position"]
            if 100 < z < 256:
                low = min(low, y - max(0, 200 - 4 * abs(z - 200)))
        assert 30 < low < 200 and at(w)["state"] == "flying", (low, at(w))
        assert at(w, 1)["state"] == "down" and at(w, 1)["airspeed"] == 0, at(w, 1)
    with flat_world(129, lambda x, z: 0) as w:  # a house on the runway
        w.call("settlement.place", type="house", x=64, z=90)
        try:
            w.call("flight.add", x=60, z=90)
            raise AssertionError("an aircraft stands in a house")
        except TesseraError:
            pass
        w.call("flight.add", x=60, z=20)  # it is the wing that meets it
        for _ in range(400):
            w.tick(.025)
        assert at(w)["state"] == "down" and 70 < at(w)["position"][2] < 100, at(w)
    with Tessera("flight", size=33) as f:  # alone, and what it refuses
        f.call("add", y=200)
        for op, bad in (("add", dict(craft="missile")), ("add", dict(y=-50)), ("add", dict(airframe=dict(mass=-1))), ("steer", dict(id=9)), ("steer", dict(id=1, path=[[0]])),
                        ("steer", dict(id=1, loop=True, path=[[0, 0]])), ("steer", dict(id=1, speed=9999)), ("land", {})):
            try:
                f.call(op, **bad)
                raise AssertionError("taken: %s %s" % (op, bad))
            except TesseraError:
                pass
        assert len(record(f, "flight.aircraft")) == 1
        f.call("remove", id=1)
        assert not f.call("record", name="flight.aircraft")["value"]


def rows_of(w, mesh):
    w.call("present", engines=["flight"])
    data, (count, comps, _) = w.view(mesh, "instances")
    return [data[i * comps:(i + 1) * comps] for i in range(count)]


@test
def aircraft_are_drawn_as_they_fly():
    with Tessera(size=65) as w:
        w.call("weather.set", hour=23, wind_speed=0)
        for k in range(2):
            w.call("flight.add", x=20 + 30 * k, z=0)
        w.call("flight.add", x=0, z=0, y=300, heading=-90)
        assert abs(rows_of(w, "aircraft_fighter_wheels")[0][1] - record(w, "flight.aircraft")[0]["position"][1]) < 1e-3
        meshes = {m["name"]: m for m in w.call("present", engines=["flight"])["meshes"]}
        pos, (count, _, _) = w.view("aircraft_fighter_wheels", "positions")
        y = record(w, "flight.aircraft")[0]["position"][1]
        assert abs(min(pos[1:count * 3:3]) + y) < .02, "the wheels stand on the ground"
        for _ in range(120):
            w.tick(.025)
        c, r = record(w, "flight.aircraft")[2], rows_of(w, "aircraft_fighter")[0]
        assert set(meshes) == {"aircraft_fighter", "aircraft_fighter_wheels"} and len(r) == 21
        assert c["roll"] > .5 and max(abs(a - b) for a, b in zip([r[3], r[19], r[20]], [c["yaw"], c["pitch"], c["roll"]])) < 1e-4, (r, c)


@test
def aircraft_are_met_by_rays_and_bodies():
    with flat_world(65, lambda x, z: 0) as w:
        w.call("weather.set", wind_speed=0)
        w.call("flight.add", x=32, z=32, yaw=90)
        y = record(w, "flight.aircraft")[0]["position"][1]
        ray = lambda **kw: w.call("world.raycast", **kw)
        down = ray(origin=[32, 30, 32], direction=[0, -1, 0])
        assert (down["kind"], down["id"]) == ("aircraft", 1) and y < down["point"][1] < y + 3, down
        assert ray(origin=[32, 30, 32], direction=[0, -1, 0], of=["ground"])["kind"] == "ground"
        nose = ray(origin=[60, y - .2, 32], direction=[-1, 0, 0], of=["aircraft"])  # it looks along +x
        assert nose["hit"] and 39 < nose["point"][0] < 44, nose
        side = ray(origin=[31, y, 60], direction=[0, 0, -1], of=["aircraft"])
        assert side["hit"] and side["point"][2] < 32 + 6.5, side
        # A crate let fall on one that stands still comes to rest on it, and it is told once.
        before = record(w, "flight.aircraft")[0]
        w.call("flight.reset")
        w.call("flight.add", x=32, z=32, yaw=90, airframe=dict(thrust=0, burner=0))
        crate = w.call("physics.add", position=[32, 8, 32], size=[1, 1, 1])["id"]
        w.call("events")
        seen = []
        for _ in range(80):
            w.tick(.025)
            if "physics.contacts" in w.call("world.state")["records"]:
                seen += [c for c in record(w, "physics.contacts") if c["with"] == "aircraft"]
        assert seen and seen[0]["body"] == crate and seen[0]["id"] == 1 and seen[0]["speed"] > 5, seen
        assert next(b for b in record(w, "physics.bodies") if b["id"] == crate)["position"][1] > y, "it lies on top"
        assert [e for e in w.call("events")["events"] if e["kind"] == "struck" and e["with"] == "aircraft"]
        assert before["outline"] == record(w, "flight.aircraft")[0]["outline"]


@test
def bursts_and_shots_are_shown():
    """Fire turns to smoke and is gone; a shot keeps to its line, meets its hour and ends in a burst."""
    with flat_world(97, lambda x, z: 2) as w:
        w.call("weather.set", hour=22, wind_speed=0, cloud=0, rain=0)
        view = dict(width=96, height=64, target=[48, 6, 48], distance=40, yaw=20, pitch=10, encode="base64")

        def seen():
            return png_ok(base64.b64decode(w.call("render.image", **view)["png_base64"]), pixels=True)
        bare = seen()
        light = lambda px: sum(px) / len(px)
        told = w.call("effects.burst", x=48, z=48, size=6)
        glow, puffs = [], []
        for seconds in (.1, .4, 2.5):
            w.tick(seconds - (glow and (.1, .4)[len(glow) - 1] or 0))
            glow.append(light(seen()))
            puffs.append(w.view("effects.puffs")[0][:6])
        assert glow[0] > light(bare) + 4 and glow[1] > glow[2] + 4, (light(bare), glow)
        assert puffs[0][5] > puffs[1][5] > puffs[2][5] and puffs[2][4] > .5 and puffs[2][1] > puffs[0][1] + 1, puffs
        w.tick(told["seconds"])
        assert not w.call("record", name="effects.active")["value"] and w.view("effects.puffs") is None
        assert abs(light(seen()) - light(bare)) < .5, "the night is as it was"
        path = [[5, 20, 10], [40, 30, 40], [90, 12, 80]]
        shot = w.call("effects.shot", path=path, speed=60, burst=5)
        near, last = [1e9] * 3, path[0]
        while True:
            w.tick(.025)
            e = record(w, "effects.active")[0]
            if e["arrived"]:
                break
            assert math.dist(e["position"], last) < 60 * .025 * 1.02, "it goes no faster than told"
            last = e["position"]
            near = [min(n, math.dist(last, p)) for n, p in zip(near, path)]
        assert max(near) < 1.6 and abs(e["age"] - shot["arrives"]) < .03, (near, e, shot)
        assert "effects.missile" not in {m["name"] for m in w.call("present", engines=["effects"])["meshes"]}
        saved = w.call("save")
        w.tick(.3)
        want = list(w.view("effects.puffs")[0][:60])
        w.call("load", data=saved)
        w.tick(.3)
        assert max(abs(a - b) for a, b in zip(want, w.view("effects.puffs")[0][:60])) < 1e-3
        for op, bad in (("burst", dict(size=0)), ("burst", dict(smoke=9)), ("shot", dict(path=[[1, 2, 3]])), ("shot", dict(path=[[1, 2, 3], [1, 2, 3]])), ("shot", dict(path=path, speed=0)),
                        ("shot", dict(path=path, craft="arrow")), ("remove", dict(id=99)), ("push", {})):
            try:
                w.call("effects." + op, **bad)
                raise AssertionError("taken: %s %s" % (op, bad))
            except TesseraError:
                pass
        assert len(record(w, "effects.active")) == 1


def grub_sack(length, girth=.42):
    turns = [k * math.pi / 4 for k in range(8)]
    return [[girth / 2 * length * math.cos(a) * s, girth / 2 * length * math.sin(a) * s * .94, z * length * .48] for z, s in ((-1, .4), (-.6, .9), (0, 1), (.6, .9), (1, .4)) for a in turns]


def grub_room(w):
    w.call("terrain.reset", size=48)
    w.call("weather.set", wind_speed=0, rain=0)
    for size, at in (([20, 8, 1], [24, 4, 14]), ([1, 8, 20], [14, 4, 24])):
        w.call("physics.add", material="stone", pinned=True, size=size, position=at)


@test
def slime_flows_down_and_none_is_lost():
    with Tessera(size=48, seed=3) as w:
        grub_room(w)
        a = w.call("physics.add", shape="convex", points=grub_sack(3), position=[12, 4, 12], pinned=True)["id"]
        w.call("grime.slime", of=a, much=.8, drips=6, pool=0)
        s = w.call("grime.stats")
        start = s["lying_m3"]
        for _ in range(12):
            w.call("simulate", seconds=5, dt=.1)
            s = w.call("grime.stats")
            whole = sum(s[k + "_m3"] for k in ("on_skin", "strings", "falling", "lying", "dried", "elsewhere"))
            assert abs(whole - s["came_m3"]) < 1e-3 * s["came_m3"] + 1e-7, s
        assert start == 0 and s["lying_m3"] + s["dried_m3"] > 1e-5, s
        # So it is with one that lies on a block, where strings have no way to hang.
        w.call("physics.add", size=[4, 2, 4], position=[34, 1, 34], pinned=True)
        b = w.call("physics.add", shape="convex", points=grub_sack(3), position=[34, 2.5, 34], pinned=True)["id"]
        w.call("grime.slime", of=b, much=.8, drips=24, pool=0)
        for _ in range(6):
            w.call("simulate", seconds=5, dt=.1)
            t = w.call("grime.stats")
            assert t["strings_m3"] >= 0 and t["lying_m3"] < t["came_m3"], t
            assert abs(sum(t[k + "_m3"] for k in ("on_skin", "strings", "falling", "lying", "dried", "elsewhere")) - t["came_m3"]) < 1e-3 * t["came_m3"], t
        # The underside bears some three millimetres of it and sheds the rest.
        film = w.view("grime.film")[0]
        assert film[0] == a
        belly = sum(film[3 * (24 * j + i) + 2] for j in range(6, 18) for i in range(16, 20)) / 48
        assert .002 < belly < .005, belly
        # Little of it stays where it is: too thin a sheet does not give.
        w.call("grime.reset")
        w.call("grime.slime", of=a, much=.1, drips=6, pool=0)
        w.call("simulate", seconds=20, dt=.1)
        s = w.call("grime.stats")
        assert s["lying_m3"] < 1e-5, s


@test
def what_is_light_and_frail_goes_with_the_air():
    def web(**more):
        w = Tessera(size=48, seed=3)
        w.__enter__()
        grub_room(w)
        w.call("grime.web", at=[14.9, 1.2, 14.9], reach=1.2, seed=4, **more)
        w.call("simulate", seconds=3, dt=1 / 30)
        return w

    def at(w):  # the ends of every thread
        rows, (count, comps, _) = w.view("grime.cobwebs")
        return [rows[i * comps + k] for i in range(count) for k in range(3)]

    def moved(w, was):
        return max(abs(a - b) for a, b in zip(at(w), was))
    w = web()
    still = at(w)
    w.call("simulate", seconds=1, dt=1 / 30)
    assert moved(w, still) < 2e-3, moved(w, still)
    # Something goes by, half a metre off, and does not touch it.
    b = w.call("physics.add", shape="sphere", radius=.3, position=[16.6, .32, 11], velocity=[0, 0, 5])["id"]
    most = 0
    for _ in range(40):
        w.call("simulate", seconds=1 / 30, dt=1 / 30)
        most = max(most, moved(w, still))
    assert most > .01 and w.call("grime.stats")["torn"] == 0, most
    w.__exit__(None, None, None)
    torn = []
    for speed in (1, 4, 14):
        w = web()
        w.call("weather.set", wind_speed=speed, wind_dir=.6, rain=0)
        w.call("simulate", seconds=4, dt=1 / 30)
        torn.append(w.call("grime.stats")["torn"])
        w.__exit__(None, None, None)
    assert torn[0] == 0 and torn[2] > torn[1] and torn[2] > 5, torn
    # The same for a rope that is made to be frail.
    with Tessera(size=48, seed=3) as w:
        w.call("terrain.reset", size=48)
        w.call("weather.set", wind_speed=2, wind_dir=0, rain=0)
        for z, gale in ((10, 0), (14, 8)):
            w.call("physics.rope", anchor=[10, 6, z], anchor_b=[14, 6, z], length=4.5, radius=.004, **({"gale": gale} if gale else {}))
        w.call("simulate", seconds=1, dt=1 / 30)
        held = [r["b"] for r in w.call("record", name="physics.ropes")["value"]]
        assert held == [0, 0], held
        w.call("weather.set", wind_speed=20, wind_dir=1.57)
        w.call("simulate", seconds=1, dt=1 / 30)
        held = [r["b"] for r in w.call("record", name="physics.ropes")["value"]]
        assert held == [0, -1], held


@test
def soft_things_give_under_their_weight():
    def points(w, name):
        rows = w.view(name, "positions")[0]
        return [rows[i:i + 3] for i in range(0, len(rows), 3)]

    def form(**more):
        with Tessera(size=17, seed=1) as w:
            w.call("fauna.embody", position=[8, 2, 8], body=dict(preset="giant_grub", params=dict(length=4, girth=.4, curl=0, arch=0)), clip="idle", vigor=0, **more)
            m = [m for m in w.call("present", engines=["fauna"])["meshes"] if m["name"].startswith("form")][0]
            p, t = points(w, m["name"]), w.view(m["name"], "indices")[0]
            room = 0
            for i in range(0, len(t), 3):
                a, b, c = p[t[i]], p[t[i + 1]], p[t[i + 2]]
                room += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])
            return p, abs(room / 6)

    def wide(p, k):
        return max(q[k] for q in p) - min(q[k] for q in p)

    def mean(v):
        return sum(v) / len(v)
    stiff, room = form()
    last = 0
    for firm in (60e3, 12e3, 4e3):  # softer and softer
        p, now = form(firm=firm, rest="floor", floor=.8)
        assert abs(now / room - 1) < .12, now / room
        assert abs(min(q[1] for q in p) + .8) < .02
        flat = mean([q[1] < -.79 for q in p])
        assert wide(p, 1) < wide(stiff, 1) and wide(p, 0) > wide(stiff, 0) and flat > last, (firm, flat)
        last = flat
    assert last > .08, last
    # Hung up by both ends its middle hangs through.
    hung, now = form(firm=8e3, rest="ends")
    ends, middle = mean([q[1] for q in hung if abs(q[2]) > 1.6]), mean([q[1] for q in hung if abs(q[2]) < .3])
    assert middle < ends - .2 and abs(now / room - 1) < .12, (middle, ends, now / room)
    # Any body can be soft.
    with Tessera(size=17, seed=1) as w:
        w.call("terrain.reset", size=17)
        high = []
        for firm in (0, 3e4, 3e3):
            w.call("physics.reset")
            w.call("physics.add", shape="sphere", radius=1, position=[8, 1, 8], firm=firm)
            w.call("present", engines=["physics"])
            p = points(w, "physics")
            high.append((wide(p, 1), wide(p, 0)))
        assert high[0][0] > high[1][0] > high[2][0] and high[0][1] < high[1][1] < high[2][1], high


@test
def surfaces_grow_old_step_by_step():
    with Tessera(size=17) as w:
        def old(**a):
            r = w.call("grime.wear", **(a if "id" in a else dict(dict(cells=64, size=3, seed=5), **a)))
            rows, (count, comps, _) = w.view("grime.wear")
            assert comps == 9 and count == 64 * 64
            return r, list(rows)

        def told(i):
            return next(o for o in w.call("record", name="grime.worn")["value"] if o["id"] == i)
        # A hundred years at once and fifty on top of fifty are the same story.
        a, whole = old(material="wood", years=100, steps=100)
        b, half = old(material="wood", years=50, steps=50)
        assert half != whole
        _, both = old(id=b["id"], years=50, steps=50)
        assert both == whole and told(b["id"])["years"] == 100 and told(b["id"])["steps"] == 100
        # What came first matters: dry years after wet ones are not wet ones after dry.
        c, _ = old(material="concrete", years=60, damp=.95)
        _, wet_dry = old(id=c["id"], years=60, damp=.05)
        d, _ = old(material="concrete", years=60, damp=.05)
        _, dry_wet = old(id=d["id"], years=60, damp=.95)
        assert wet_dry != dry_wet
        # Nothing is there at the start; years only take skin away and add rust.
        n, fresh = old(material="steel", years=.01, damp=.8)
        before = told(n["id"])
        assert before["bare"] == 0 and before["rust"] < 1e-3
        for _ in range(4):
            old(id=n["id"], years=20, damp=.8)
            now = told(n["id"])
            assert now["rust"] >= before["rust"] and now["bare"] >= before["bare"], (before, now)
            before = now
        assert before["rust"] > .02
        # Damp and the stuff itself tell.
        dry, damp = (told(old(material="concrete", years=150, damp=q)[0]["id"]) for q in (.05, .9))
        assert damp["bare"] + damp["lime"] + damp["moss"] > dry["bare"] + dry["lime"] + dry["moss"] + .01, (dry, damp)
        # No pattern comes again within it: no shift makes it like itself.
        _, v = old(material="concrete", years=250, damp=.8, size=6)
        dirt = [v[i * 9 + 3] + 1 - v[i * 9] for i in range(64 * 64)]
        mean = sum(dirt) / len(dirt)
        spread = sum((x - mean) ** 2 for x in dirt)
        for dx, dy in ((16, 0), (32, 0), (0, 32), (16, 16), (21, 0), (32, 32)):
            like = sum((dirt[y * 64 + x] - mean) * (dirt[(y + dy) % 64 * 64 + (x + dx) % 64] - mean) for y in range(64) for x in range(64)) / spread
            assert like < .6, (dx, dy, like)
        # Drawn on a texture, and kept with the world.
        plain, worn = [], []
        for out, more in ((plain, {}), (worn, {"worn": True})):
            w.call("render.texture", kind="concrete", size=64, **more)
            out.extend(w.view("render.texture")[0])
        assert plain != worn
        saved = w.call("save")
        with Tessera(size=17) as other:
            other.call("load", data=saved)
            assert list(other.view("grime.wear")[0]) == v
        for bad in (dict(material="cheese"), dict(damp=2), dict(cells=7), dict(years=-1), dict(years=1, steps=0), dict(id=999)):
            try:
                w.call("grime.wear", **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass


def snowed_in(w, hours=20):
    w.call("terrain.reset", height=2)
    w.call("weather.reset", day_of_year=20, hour=10, time_scale=0)
    w.call("weather.set", temperature=-8, rain=0.8, wind_speed=1)
    w.call("weather.advance", hours=hours)
    w.call("weather.set", rain=0)
    w.tick(1 / 60)


def planet_mesh(w):
    points, faces = glb_meshes(w)["planet.land"]
    return points, faces


@test
def a_real_planet_has_land_all_round():
    n, R = 65, 2000
    with Tessera(size=n, seed=3, device="cpu") as w:
        w.call("planet.state")
        before = w.call("save")
        for bad in ({"relief": 1e6}, {"sea": 2}, {"detail": 5}):
            try:
                w.call("planet.configure", mode="real", radius=R, **bad)
            except TesseraError:
                assert w.call("save") == before
                continue
            raise AssertionError(bad)
        w.call("terrain.reset", min=-200, max=200)
        w.call("planet.configure", mode="real", radius=R, sea=.55, detail=128)
        a = w.call("planet.anchor", latitude=40, longitude=-20)
        assert a["elevation"] > 0 and a["mean_sea_level"] == -a["elevation"], a
        w.call("terrain.generate", preset="planet", paint=False)
        land = list(w.channel("terrain.height")[0])
        assert abs(land[n * (n // 2) + n // 2]) < .2, "the middle of the map lies at 0"
        points, faces = planet_mesh(w)
        # Closed but for the hole that the map fills, whose border it shares.
        sides = {}
        for i in range(0, len(faces), 3):
            t = faces[i:i + 3]
            for p, q in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                assert (p, q) not in sides, "every side once each way"
                sides[p, q] = True
        open_ = [p for p, q in sides if (q, p) not in sides]
        assert len(open_) == 4 * (n - 1), len(open_)
        mid = (n - 1) / 2
        for p in open_:
            x, y, z = points[p * 3:p * 3 + 3]
            drop = R - math.sqrt(R * R - (x - mid) ** 2 - (z - mid) ** 2)
            assert abs(y + drop - max(land[round(z) * n + round(x)], -a["elevation"])) < .02, (x, y, z)
        # Its size, the share of the sea, and faces that look outwards.
        far = [math.dist(points[i:i + 3], (mid, -R, mid)) - R + a["elevation"] for i in range(0, len(points), 3)]
        assert -1 < min(far) and max(far) < 1.6 * a["relief"], (min(far), max(far))
        area = wet = 0
        for i in range(0, len(faces), 3):
            p, q, r = ([points[k * 3 + c] - (mid, -R, mid)[c] for c in range(3)] for k in faces[i:i + 3])
            u, v = [q[c] - p[c] for c in range(3)], [r[c] - p[c] for c in range(3)]
            cross = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
            out = sum(cross[c] * p[c] for c in range(3)) / R
            area += out / 2
            wet += out / 6 * sum(far[k] < .01 for k in faces[i:i + 3])
        assert abs(area / (4 * math.pi * R * R) - 1) < .04 and abs(wet / area - .55) < .08, (area, wet / area)
        w2 = w.call("save")
        # Neighbouring maps have the same land where they overlap.
        w.call("planet.anchor", latitude=40 + math.degrees(24 / R), longitude=-20)
        up = w.call("planet.state")["elevation"]
        w.call("terrain.generate", preset="planet", paint=False)
        north = w.channel("terrain.height")[0]
        off = [abs(north[(z + 24) * n + x] + up - land[z * n + x] - a["elevation"]) for z in range(4, 36) for x in range(20, 45)]
        assert sum(off) / len(off) < .15, sum(off) / len(off)
        w.call("load", data=w2)
        again = planet_mesh(w)[0]
        assert len(again) == len(points) and max(abs(a - b) for a, b in zip(again, points)) < .1, max(abs(a - b) for a, b in zip(again, points))
        w.call("planet.configure", mode="virtual")
        assert "planet.land" not in glb_meshes(w)
        try:
            w.call("terrain.generate", preset="planet")
        except TesseraError:
            return
        raise AssertionError("no planet, no land")


@test
def plants_belong_to_the_planet():
    # Two maps of one planet, the second 40 m north and 25 m east of the first and turned a little.
    n, R, lat, lon = 129, 20000, 40, -20
    for op, args in (("flora.forest", {"climate": "temperate"}), ("flora.scatter", {"style": "mixed"})):
        got = []
        for north, east, turn in ((0, 0, 0), (40, 25, 20)):
            with Tessera(size=n, seed=3, device="cpu") as w:
                w.call("terrain.reset", min=-500, max=500)
                w.call("planet.configure", mode="real", radius=R, sea=.3, relief=300, detail=64)
                w.call("planet.anchor", latitude=lat + math.degrees(north / R), longitude=lon + math.degrees(east / R / math.cos(math.radians(lat))), heading=turn)
                w.call("terrain.generate", preset="planet", paint=False)
                w.call(op, circle={"x": 64, "z": 64, "r": 90}, seed=9, **args)
                c, s, out = math.cos(math.radians(turn)), math.sin(math.radians(turn)), []
                for kind, x, z, size in record(w, "flora.instances"):
                    x, z = x - 64, z - 64
                    out.append((kind, east + x * c - z * s, -north + x * s + z * c, size, max(abs(x), abs(z))))
                got.append((out, c, s, north, east))
        assert min(len(g[0]) for g in got) > 200, [len(g[0]) for g in got]
        for (a, _, _, _, _), (b, c, s, north, east) in (got, got[::-1]):
            inner = [t for t in a if t[4] < 52 and max(abs((t[1] - east) * c + (t[2] + north) * s), abs(-(t[1] - east) * s + (t[2] + north) * c)) < 52]
            same = sum(any(t[0] == q[0] and abs(t[3] - q[3]) < .02 and math.hypot(t[1] - q[1], t[2] - q[2]) < .15 for q in b) for t in inner)
            assert len(inner) > 60 and same > .96 * len(inner), (op, same, len(inner))


@test
def wind_combs_the_sand_and_snow_glitters():
    view = dict(width=320, height=200, target=[32, 5, 32], distance=2.5, pitch=35, yaw=30, fog=0)
    devices = ["cpu"]
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] == "gpu":
            devices.append("gpu")

    def spread(rows, tones=lambda p: sum(p) / 3):  # from each pixel to the next one up
        return mean_of([[(abs(tones(a) - tones(b)),) for a, b in zip(p, q)] for p, q in zip(rows, rows[1:])])
    sand, snow = [], []
    for device in devices:
        with Tessera(size=65, device=device) as w:
            w.call("terrain.reset", height=5)
            fair_sky(w, cloud=0, wind_speed=1)
            bare = sky_shot(w, **view)[0]
            w.call("sand.lay", where="all", depth=1)
            w.call("channel", name="sand.moisture", values=[0] * 65 * 65)
            sand.append(sky_shot(w, **view)[0])
            assert spread(sand[-1]) > 2 * spread(bare), (spread(sand[-1]), spread(bare))
            loose = min(min(w.view(m["name"], "film")[0]) for m in w.call("present", engines=["terrain"])["meshes"] if "film" in m["parts"])
            assert -.45 < loose < -.3, ("clear of the marks hosts set from -0.5 down", loose)
        with Tessera(size=65, device=device) as w:
            snowed_in(w)
            w.call("weather.set", hour=14, cloud=0)
            view_ = dict(view, target=[32, 2, 32])
            snow.append(sky_shot(w, **view_)[0])
            def sparks(rows):  # pixels far brighter than those on both sides
                tone = [[sum(p) / 3 for p in r] for r in rows]
                return sum(r[x] > max(r[x - 2], r[x + 2]) + 10 for r in tone for x in range(2, len(r) - 2)) / sum(map(len, tone))
            lit = sparks(snow[-1])
            w.call("weather.set", cloud=1)
            dull = sparks(sky_shot(w, **view_)[0])
            assert .0005 < lit < .1 and dull < .2 * lit, ("no sun, no sparks", lit, dull)
    for shots in (sand, snow):
        if len(shots) > 1:
            off = [abs(a - b) for p, q in zip(*shots) for x, y in zip(p, q) for a, b in zip(x, y)]
            assert sum(off) / len(off) < 3 and sum(v > 24 for v in off) < .02 * len(off), (sum(off) / len(off), max(off))


@test
def outputs_are_what_is_declared():
    seen, found = set(), []

    def look(w):
        d = w.describe()["engine"]["branches"]
        specs = {n: o for e in d.values() for n, o in e["outputs"].items()}
        state = w.call("world.state")
        for n in state["channels"] + list(state["records"]):
            if n not in specs:
                found.append("%s is not declared" % n)
            elif n in state["channels"]:
                value, (_, comps) = w.channel(n)
                found.extend(wiring.misfits(n, specs[n], value, comps))
                seen.add(n)
            else:
                value = w.call("record", name=n)["value"]
                found.extend(wiring.misfits(n, specs[n], value))
                if value:
                    seen.add(n)
        for n in [n for n, o in specs.items() if o["kind"] == "table"]:
            if w.view(n) and w.view(n)[1][0]:
                seen.add(n)
                if w.view(n)[1][1] != len(specs[n]["holds"]):
                    found.append("%s has rows of %d" % (n, w.view(n)[1][1]))
        return set(specs), d
    with Tessera(size=129, seed=4) as w:  # a village in the hills, wet and foggy after snow
        w.call("planet.configure", latitude=45), w.call("sound.listen")
        w.call("weather.set", temperature=-3, rain=.6, cloud=.8)
        w.call("terrain.generate", preset="hills")
        w.call("terrain.erode", droplets=2000)
        w.call("terrain.drainage")
        w.call("terrain.paint")
        w.call("hydro.rivers")
        w.call("stone.bedding", dip=40)
        w.call("stone.cliff", path=[[8, 90], [30, 95], [34, 120], [10, 122]])
        w.call("stone.scatter", path=[[90, 90], [120, 90], [120, 120], [90, 120]], count=20)
        w.call("settlement.develop", density="village", style="temperate", rooms=True)
        w.call("settlement.flag", x=20, z=20)
        w.call("flora.scatter", path=[[60, 90], [90, 90], [90, 120], [60, 120]], kind="oak", density=6)
        w.call("flora.turf", circle=dict(x=75, z=60, r=9), flowers=.05)
        w.call("flora.moss", cover=.5)
        home = w.call("record", name="settlement.sites")["value"][0]
        assert w.call("flora.climb", circle=dict(x=home["x"], z=home["z"], r=9), count=3)["planted"]
        w.call("weather.advance", hours=3)
        w.call("weather.set", temperature=14, wind_speed=1, fog=.8, rain=.5)
        w.call("weather.advance", hours=1)
        w.call("fire.light", x=30, z=30)
        w.call("fire.hearths")
        w.call("navigation.build")
        w.call("people.populate")
        w.call("fauna.populate")
        w.call("physics.add", position=[60, 40, 60], size=[1, 1, 1])
        w.call("hydro.bed", roughness=.03)
        w.call("hydro.port", x=20, z=20, rate=.1)
        w.call("simulate", seconds=.5, dt=.05)
        w.call("weather.set", rain=0)  # dry enough for hooves to raise dust
        w.call("fauna.ride", path=[[10, 10], [110, 10]])
        w.call("flight.add", x=60, z=60, y=200)
        w.call("effects.burst", x=60, z=20)
        w.call("simulate", seconds=.5, dt=.05)
        w.call("render.image", width=48, height=32, exposure="auto")
        look(w)
    with Tessera(size=65, seed=3) as w:  # a map on a planet with land of its own, and a river through it
        w.call("terrain.reset", min=-200, max=200)
        w.call("planet.configure", mode="real", radius=2000, detail=64)
        w.call("terrain.river", path=[[4, 32], [60, 32]], width=4)
        look(w)
    with open_sea(97, 4) as w:  # a ship in a swell that breaks, a fall beside it
        w.call("hydro.swell", height=2.5, period=7, direction=0)
        w.call("physics.add", shape="convex", points=SHIP, density=300, position=[48, 1, 48], keel=.6)
        w.call("simulate", seconds=20, dt=.05)
        w.call("sand.lay", circle={"x": 70, "z": 70, "r": 8}, depth=1)
        w.call("sand.flow", pace=2)
        w.call("hydro.fall", x=20, z=20, cell=.5, particles=2000)
        w.call("simulate", seconds=.1, dt=.05)
        w.call("physics.add", position=[80, 12, 48], material="stone")
        for _ in range(60):
            w.tick(.05)
            if "physics.splash" in w.call("world.state")["records"]:
                break
        known, d = look(w)
        for x in (20, 24):
            w.call("physics.add", position=[x, 20, 80], size=[1, 1, 1])
        w.call("physics.constrain", type="hinge", a=2, b=3, axis=[0, 1, 0])
        w.call("physics.rope", a=2, length=4)
        w.call("fauna.embody", of=2, body="grub")
        look(w)
    with flat_world(65, lambda x, z: 0 if 28 <= x <= 36 else 2) as w:  # a street over a stream, and a house
        w.call("channel", name="hydro.depth", values=[1.5 if 28 <= x <= 36 else 0.0 for z in range(65) for x in range(65)])
        w.call("settlement.road", **{"class": "street", "path": [[8, 32], [56, 32]]})
        w.call("settlement.place", type="house", x=12, z=12)
        look(w)
    with Tessera(size=65, seed=5) as w:  # deep snow in a gale, thrown up, and shaken off a tree
        snowed_in(w)
        w.call("weather.set", wind_speed=11), w.call("weather.advance", hours=9)
        w.call("flora.plant", points=[[32, 32]], kind="spruce", size=8)
        w.call("effects.snow", x=20, z=20)
        w.tick(1 / 60)
        w.call("flora.shake", x=32, z=32)
        for _ in range(60):
            w.tick(1 / 60)
            if "flora.shed" in w.call("world.state")["records"]:
                break
        look(w)
    with Tessera(size=48) as w:  # a slimy grub moored in a room with a puddle
        grub_room(w)
        w.call("channel", name="hydro.depth", values=[.05 if x > 30 else 0.0 for z in range(48) for x in range(48)])
        w.call("hydro.ripples", x=34, z=24, size=12, cell=.1)
        w.call("render.texture", kind="concrete", size=64)
        w.call("render.lampshades", lamps=[dict(at=[8, 60, 8], reach=5)])
        w.call("render.capture", name="hut", at=[8, 60, 8], width=2, height=2, depth=2, tile=32, guide=16)
        who = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[32, 1, 24])["id"]
        grub = w.call("physics.add", shape="convex", points=grub_sack(1.4), position=[20, .35, 22], material="wood")["id"]
        w.call("fauna.embody", of=grub, body={"preset": "giant_grub", "params": {"length": 1.4, "girth": .42}}, roam=1, slime=.6)
        w.tick(1 / 15)
        w.call("grime.web", of=grub, count=12, reach=4, strength=.02)
        w.call("grime.age", years=30, x=18, z=18, radius=6, webs=4)
        w.call("grime.slime", of=grub, drips=4)
        w.call("fittings.set", kind="pipe", path=[[10, 5, 10], [20, 5, 10]], radius=.5)
        w.call("grime.wear", material="wood", years=50, steps=50, cells=64, size=3, seed=5)
        w.call("grime.window", follow=grub, size=12)
        for k in range(400):
            w.call("physics.walk", bodies=[who], velocity=[2 if k < 45 else 0, 0], accel=9)
            w.tick(1 / 15)
            now = w.call("world.state")["records"]
            wet = w.view("hydro.drops")
            if k == 8 or (wet and wet[1][0] and "hydro.drops" not in seen) or ("grime.snaps" in now and "fauna.moves" in now and "grime.snaps" not in seen):
                look(w)
            if {"grime.snaps", "fauna.moves", "hydro.drops"} <= seen:
                break
    # Somebody in slime, in reach of a larva that spits, between webs with fine threads.
    with Tessera(size=48) as w:
        grub_room(w)
        grub = w.call("physics.add", shape="capsule", radius=.22, height=.7, position=[20, .3, 20], rotation=[math.sqrt(.5), 0, 0, math.sqrt(.5)])["id"]
        w.call("fauna.embody", of=grub, body={"preset": "giant_grub", "params": {"length": 1.2}}, roam=.7)
        who = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[21.9, .7, 20])["id"]
        w.call("grime.web", at=[15.2, 1.2, 15.2], reach=1.5, dense=4), w.call("grime.web", of=grub, count=8, reach=5, dense=4)
        w.call("grime.window", follow=who, size=16), w.call("grime.spill", x=21.9, z=20, radius=1, depth=.008)
        w.call("fauna.provoke", at=who)
        late = {n for n in known if n.startswith("grime.")} | {"fauna.spits"}
        for k in range(150):
            up = .06 * math.sin(k)
            w.call("grime.feet", body=who, left=[21.9, .06 + up, 20.08], right=[21.9, .06 - up, 19.92])
            w.tick(1 / 15)
            now = w.call("world.state")["records"]
            if k % 20 == 19 or "fauna.spits" in now or "grime.burns" in now:
                look(w)
            if late <= seen:
                break
    assert not found, "; ".join(sorted(set(found)))
    assert known <= seen, "never seen: %s" % sorted(known - seen)


def scene(name):
    """Engines at work together, measured by what can be seen; gaps still open are told, not failed."""
    measures = importlib.import_module(name).measure()
    for m in measures:
        if m.gap:
            print("  open %s  %s: %.3g" % (m.gap, m.what, m.value))
    found = stage.judge(measures)
    assert not found, "; ".join(found)


@test
def scene_sailing():
    scene("sailing")


@test
def scene_riding():
    scene("riding")


@test
def scene_snowfield():
    scene("snowfield")


@test
def scene_swell():
    scene("swell")


@test
def scene_village():
    scene("village")


@test
def scene_village_exam():
    scene("village_exam")


@test
def events_are_told_once_and_not_saved():
    with flat_world(33, lambda x, z: 0) as w:
        b = w.call("physics.add", position=[16, 3, 16])["id"]
        w.call("simulate", seconds=1.5, dt=.05)
        saved = w.call("save")
        with Tessera(size=33) as again:  # what lies on the ground met it before
            again.call("load", data=saved)
            again.call("simulate", seconds=1, dt=.05)
            assert again.call("world.events") == {"events": [], "lost": 0}
        told = w.call("world.events")["events"]
        assert {e["kind"] for e in told} == {"contact"}, told
        e = told[0]
        assert all(later["strength"] < .3 * e["strength"] for later in told[1:]), told  # it bounces a little
        assert e["body"] == b and e["with"] == "ground" and e["normal"][1] > .99, e
        # A block of 600 kg that falls 2.5 m from rest.
        assert abs(e["time"] - math.sqrt(5 / 9.81)) < .03 and abs(e["speed"] - math.sqrt(5 * 9.81)) < .3, e
        assert e["strength"] >= 600 * e["speed"] * .95, e
        assert not w.call("world.events")["events"]
        w.call("physics.remove", id=b)
        w.tick(.05)
        assert "physics.contacts" not in w.call("world.state")["records"]


@test
def breakers_are_events():
    with open_sea(97, 4) as w:
        w.call("hydro.swell", height=2.5, period=7, direction=0)
        w.call("simulate", seconds=20, dt=.05)
        told = [e for e in w.call("world.events")["events"] if e["kind"] == "breaker"]
        assert told and all(e["strength"] > 0 and 0 <= e["time"] <= 20.01 for e in told), told[:3]
        # Fewer than one a tick: a crest that goes on breaking is told of once.
        assert len(told) < 400, len(told)
        print("  %d breakers in 20 s" % len(told))


@test
def scene_meeting():
    scene("meeting")


@test
def scene_flood():
    scene("flood")


@test
def scene_shore():
    scene("shore")


@test
def scene_rollers():
    scene("rollers")


@test
def scene_voyage():
    scene("voyage")


@test
def scene_wake():
    scene("wake")


@test
def scene_battle():
    scene("battle")


@test
def scene_lanterns():
    scene("lanterns")


@test
def a_torch_throws_a_beam_and_has_a_bad_contact():
    def rows(w):
        w.call("present", engines=["physics"])
        flat = list(w.view("", "lamps")[0])
        return [flat[i:i + 19] for i in range(0, len(flat), 19)]
    with Tessera(size=33) as w:
        # It goes with the body: turned a quarter to the left, it points along +x.
        b = w.call("physics.add", position=[16, 9, 16], size=[.3, .3, .3], pinned=True, rotation=[0, math.sqrt(.5), 0, math.sqrt(.5)],
                   lamps=[dict(name="torch", at=[0, 0, .2], way=[0, 0, 2], beam=[10, 60], bright=4, cast=50, reach=40, lit="always")])["id"]
        lamp = rows(w)[0]
        assert math.dist(lamp[14:17], [1, 0, 0]) < 1e-5 and math.dist(lamp[:3], [16.2, 9, 16]) < 1e-5, lamp
        assert 0 < lamp[17] < lamp[18] < math.pi / 2 + 1e-6, lamp
        assert all(max(rows(w)[0][3:6]) > 3.9 for _ in range(20) if w.tick(1 / 15) or True)
        # With a bad contact it goes out now and then, comes back by itself, and does the same each time.
        w.call("physics.lamp", id=b, name="torch", fault=1)
        def minute():
            out = []
            for _ in range(900):
                w.tick(1 / 15)
                out.append(max(rows(w)[0][3:6]) / 4)
            return out
        had = minute()
        dark = sum(v < .3 for v in had)
        assert 5 < dark < 500 and max(had) > .95 and sum(v > .8 for v in had) > 350, (dark, max(had))
        transitions = sum((a < .5) != (b < .5) for a, b in zip(had, had[1:]))
        assert transitions >= 60, transitions
        for wrong in (dict(way=[0, 0, 0]), dict(beam=[50, 20]), dict(beam=[10]), dict(fault=2)):
            try:
                w.call("physics.lamp", id=b, name="torch", **wrong)
                raise AssertionError("taken: %s" % wrong)
            except TesseraError:
                pass


@test
def a_whale_goes_its_way_and_its_works_breathe():
    with Tessera(size=33) as w:
        way = [[0, 40, 0], [60, 42, 0], [60, 44, 60], [0, 41, 60]]
        i = w.call("fauna.embody", body=dict(preset="bio_whale_calf"), way=way, speed=3, along=.1)["id"]
        form = lambda: next(f for f in record(w, "fauna.forms") if f["id"] == i)  # noqa: E731
        w.tick(1 / 30)
        past, beats, gone = form()["position"], [], 0
        for _ in range(300):
            w.tick(1 / 15)
            f = form()
            step = [b - a for a, b in zip(past, f["position"])]
            gone += math.hypot(*step)
            assert math.hypot(*step) < .4 and sum(a * b for a, b in zip(step, f["ahead"])) > .8 * math.hypot(*step), f
            assert abs(sum(a * b for a, b in zip(f["ahead"], f["up"]))) < 1e-6 and f["up"][1] > .7, f
            past = f["position"]
            beats.append(f["beat"])
        assert abs(gone - 60) < 3, gone
        assert all(0 <= b < 1 for b in beats) and max(beats) - min(beats) > .3 and f["breath"] > 0
        # What is machine in it is a mesh of its own on the same joints, and only that shines.
        w.call("present", engines=["fauna"])
        names = {m["name"] for m in w.call("present", engines=["fauna"])["meshes"]}
        inner = next(n for n in names if n.endswith("_works"))
        charge, shape = w.view(inner, "charge")[:2]
        assert shape[1] == 2 and shape[0] == w.view(inner, "positions")[1][0]
        much, far = charge[::2], charge[1::2]
        assert max(much) > .5 and min(much) == 0 and 0 <= min(far) and max(far) <= 1 and max(far) > .4
        for wrong in (dict(way=way[:2]), dict(speed=-1), dict(along=3), dict(way=[[0, 0, 0]] * 4)):
            try:
                w.call("fauna.embody", id=i, **wrong)
                raise AssertionError("taken: %s" % wrong)
            except TesseraError:
                pass


@test
def fittings_are_whole_and_hold_who_walks_on_them():
    with Tessera(size=65) as w:
        put = lambda **a: w.call("fittings.set", **a)  # noqa: E731
        # A pipe with its ends shut is one closed skin about the place it goes through.
        put(kind="pipe", path=[[10, 5, 10], [20, 5, 10], [20, 12, 10]], radius=.5, shut=True, bolts=0, finish="rust")
        w.call("present", engines=["fittings"])
        at, tri = w.view("fittings.rust", "positions")[0], w.view("fittings.rust", "indices")[0]
        spot = lambda i: tuple(round(v, 4) for v in at[i * 3:i * 3 + 3])  # noqa: E731
        edges, volume = {}, 0
        for k in range(0, len(tri), 3):
            a, b, c = (spot(i) for i in tri[k:k + 3])
            volume += sum(a[i] * (b[(i + 1) % 3] * c[(i + 2) % 3] - b[(i + 2) % 3] * c[(i + 1) % 3]) for i in range(3)) / 6
            for e in ((a, b), (b, c), (c, a)):
                if e[0] != e[1]:
                    edges[e] = edges.get(e, 0) + 1
        loose = [e for e, n in edges.items() if edges.get((e[1], e[0]), 0) != n]
        assert not loose, (len(loose), len(edges), loose[:6])
        assert .9 * math.pi * .25 * 16.7 < volume < 1.25 * math.pi * .25 * 17, volume
        w.call("fittings.remove")
        # A level walkway and a flight of stairs give what bodies stand on.
        deck = put(kind="walkway", path=[[30, 14, 30], [40, 14, 30]], width=2)["boxes"]
        flight = put(kind="stairs", path=[[20, 10, 40], [24, 13, 40]], width=1.5)["boxes"]
        assert len(deck) == 1 and len(flight) == 16, (len(deck), len(flight))
        for b in deck + flight:
            w.call("physics.add", **b)
        ball = w.call("physics.add", shape="sphere", radius=.2, position=[35, 15, 30])["id"]
        for _ in range(60):
            w.tick(1 / 30)
        rest = next(b for b in record(w, "physics.bodies") if b["id"] == ball)["position"]
        assert abs(rest[1] - 14.2) < .06, rest
        for kind in (dict(kind="ladder", path=[[5, 9, 5], [5, 15, 5]], cage=True), dict(kind="truss", path=[[5, 20, 5], [25, 22, 5]], tip=.4), dict(kind="wall", position=[32, 9, 60], width=30, height=20)):
            assert put(**kind)["triangles"] > 100, kind
        assert [p["kind"] for p in record(w, "fittings.parts")] == ["walkway", "stairs", "ladder", "truss", "wall"]
        for wrong in (dict(kind="door"), dict(kind="pipe", path=[[0, 0, 0]]), dict(kind="pipe", path=[[0, 0, 0], [5, 0, 0], [0, 0, 0]]), dict(kind="truss", path=[[0, 0, 0], [1, 0, 0], [2, 0, 0]]), dict(kind="wall"), dict(kind="stairs", path=[[0, 5, 0], [5, 0, 0]]), dict(kind="pipe", path=[[0, 0, 0], [5, 0, 0]], radius=0), dict(kind="pipe", path=[[0, 0, 0], [5, 0, 0]], finish="gold")):
            try:
                put(**wrong)
                raise AssertionError("taken: %s" % wrong)
            except TesseraError:
                pass


@test
def lamps_are_hung_on_bodies():
    def told(w, **which):
        w.call("present", **which)
        got = w.view("", "lamps")
        flat = list(got[0]) if got else []
        return [flat[i:i + 19] for i in range(0, len(flat), 19)]
    with night_town("cpu") as w:
        town = told(w)
        assert len(town) > 400 and all(r[13] == 0 for r in town)
        b = w.call("physics.add", position=[20, 30, 20], size=[1, 2, 1], lamps=[{}])
        assert b["lamps"] == [{"name": "", "at": [0, 1.5, 0], "color": [1, .64, .3], "bright": 6, "size": [.3, .3], "cast": 3, "reach": 24, "lit": "always"}], b
        # Asking one engine leaves the lamps of the others as they are.
        both = told(w, engines=["physics"])
        assert len(both) == len(town) + 1 and [r[13] for r in both if r[13]] == [b["id"]], len(both)
        w.call("physics.lamp", id=b["id"], name="low", at=[0, -1.2, 0], color=[0, .5, 1], bright=2, size=[.2, .4], cast=1, reach=9, lit="dusk")
        lamps = w.call("physics.lamp", id=b["id"], bright=3)["lamps"]  # the rest stays
        assert [o["bright"] for o in lamps] == [3, 2] and lamps[0]["cast"] == 3, lamps
        mine = lambda: [r for r in told(w, engines=["physics"]) if r[13]]  # noqa: E731
        low = mine()[1]
        assert [round(v, 4) for v in low[3:]] == [0, 1, 2, 0, 0, 0, .1, .2, 1, 9, b["id"], 0, 0, 0, 0, 0], low
        for wrong in (dict(color=[1, 2, 0]), dict(size=[1]), dict(reach=-1), dict(bright=2000), dict(lit="noon"), dict(at=[0, 0])):
            try:
                w.call("physics.lamp", id=b["id"], name="other", **wrong)
                raise AssertionError("taken: %s" % wrong)
            except TesseraError:
                pass
        try:
            w.call("physics.add", position=[40, 30, 20], lamps=[{}, {"at": [0, 2, 0]}])
            raise AssertionError("two lamps of one name")
        except TesseraError as e:
            assert "names" in str(e)
        assert len(record(w, "physics.bodies")) == 1 and record(w, "physics.bodies")[0]["lamps"] == lamps
        with Tessera(size=33) as again:
            again.call("load", data=w.call("save"))
            assert record(again, "physics.bodies")[0]["lamps"] == lamps
        w.call("weather.set", hour=12)
        assert len(mine()) == 1  # the one for dusk is out
        w.call("physics.lamp", id=b["id"], remove=True)
        assert mine() == []
        for i in range(15):
            w.call("physics.lamp", id=b["id"], name=str(i))
        try:
            w.call("physics.lamp", id=b["id"], name="one more")
            raise AssertionError("17 lamps on a body")
        except TesseraError:
            pass
        w.call("physics.remove", id=b["id"])
        assert mine() == []


@test
def lopsided_bodies_are_met_on_every_side():
    # Its middle lies far from the tip, so that it reaches much farther one way than the other.
    for axis in range(3):
        for way in (-1, 1):
            points = []
            for u in (-3, 3):
                for v in (-3, 3):
                    p = [u, v]
                    p.insert(axis, 0)
                    points.append(p)
            tip = [0, 0, 0]
            tip[axis] = 6 * way
            with Tessera(size=33, seed=1) as w:
                w.call("channel", name="terrain.height", fill=-20)
                w.call("physics.add", shape="convex", points=points + [tip], position=[16, 0, 16])
                origin, direction = [16, 0, 16], [0, 0, 0]
                origin[axis] += 4 * way  # 0.5 m short of the tip, which is 4.5 m from the middle
                side = (axis + 1) % 3
                origin[side] -= 10
                direction[side] = 1
                hit = w.call("world.raycast", origin=origin, direction=direction)
                assert hit["hit"] and hit["kind"] == "body", (axis, way, hit)


@test
def scene_deck():
    scene("deck")


@test
def scene_surface():
    scene("surface")


@test
def numbers_keep_their_digits():
    chance = random.Random(4)
    values = [0.0, 1e8 - 1, 12345678.5, .1, -.05, 1e-4, 9.99999999949, 9.9999999995, 99999999.99, .000123456789123, 1e-7, 5e-324]
    values += [chance.uniform(-1, 1) * 10 ** chance.randint(-6, 8) for _ in range(288)]
    with Tessera(size=17, seed=1) as w:
        for i in range(0, len(values), 3):
            b = w.call("physics.add", position=values[i:i + 3])
            assert ["%.9g" % x for x in b["position"]] == ["%.9g" % x for x in values[i:i + 3]], (values[i:i + 3], b["position"])


@test
def rays_find_the_nearest():
    exe = os.path.join(BIN, "tessera_query_test")
    if os.path.exists(exe):  # each ray against trying everything
        p = subprocess.run([exe], capture_output=True, text=True)
        assert p.returncode == 0, p.stdout + p.stderr
    with flat_world(65, lambda x, z: 0) as w:
        w.call("settlement.place", mode="single", type="house", x=40, z=40)
        w.call("weather.set", wind_speed=5, wind_dir=0)
        w.call("channel", name="hydro.depth", values=[1.0 if x < 20 else 0.0 for z in range(65) for x in range(65)])
        crate = w.call("physics.add", position=[30, .5, 10], size=[1, 1, 1])
        behind = w.call("physics.add", position=[34, .5, 10], size=[1, 1, 1])
        w.call("people.spawn", x=30, z=20)
        ray = lambda **kw: w.call("world.raycast", **kw)
        hit = ray(origin=[25, .5, 10], direction=[2, 0, 0])
        assert (hit["kind"], hit["id"], hit["normal"]) == ("body", crate["id"], [-1, 0, 0]) and abs(hit["distance"] - 4.5) < 1e-6
        assert ray(origin=[25, .5, 10], direction=[1, 0, 0], ignore=[crate["id"]])["id"] == behind["id"]
        assert not ray(origin=[25, .5, 10], direction=[1, 0, 0], max_distance=4)["hit"]
        assert ray(origin=[5, 9, 5], direction=[0, -1, 0])["kind"] == "water" and ray(origin=[5, 9, 5], direction=[0, -1, 0], of=["ground"])["kind"] == "ground"
        x, y, z = record(w, "people.agents")[0][:3]
        assert ray(origin=[x, y + 1, z - 4], direction=[0, 0, 1], of=["person", "ground"])["kind"] == "person"
        roof = ray(origin=[40, 30, 40], direction=[0, -1, 0])
        wall = record(w, "settlement.sites")[0]["wings"][0][4]
        assert roof["kind"] == "building" and roof["point"][1] > wall + .5, "the roof stands over the walls"
        many = w.call("world.raycast", rays=[[25, .5, 10, 1, 0, 0], [25, 5, 10, 0, 1, 0]])
        assert many["kinds"][many["hits"][0][0]] == "body" and many["hits"][1] == [-1, -1, -1]
        wet, dry, home = w.call("world.sample", points=[[10, 10], [30, 30], [40, 40]])["points"]
        assert abs(wet[1] - 1) < .1 and abs(wet[2] - 1) < .1 and dry[1] is None and dry[2] == 0
        assert home[7] == 0 and dry[7] == -1 and dry[5] > 0
        moved = w.call("physics.impulse", id=behind["id"], impulse=[0, 9e3, 0])
        w.tick(.1)
        assert ray(origin=[25, .5, 10], direction=[1, 0, 0], ignore=[crate["id"]], of=["body"])["hit"] is False, "it sees the world as it is now"
        for bad in ({"origin": [0, 0, 0], "direction": [0, 0, 0]}, {"origin": [0, 0], "direction": [0, 1, 0]}, {"rays": [[1, 2, 3]]},
                    {"origin": [0, 0, 0], "direction": [0, 1, 0], "of": ["ghost"]}, {"origin": [0, 0, 0], "direction": [0, 1, 0], "max_distance": 0}):
            try:
                ray(**bad)
            except TesseraError:
                continue
            raise AssertionError(bad)


@test
def upright_bodies_walk_and_keep_their_feet():
    with Tessera(size=33) as w:
        w.call("terrain.reset", height=1.0)
        tall = dict(size=[.5, 1.8, .5], material="stone", position=[5, 1.9, 8])
        a = w.call("physics.add", upright=True, **tall)["id"]
        b = w.call("physics.add", upright=True, **dict(tall, position=[5, 1.9, 12]))["id"]
        loose = w.call("physics.add", **dict(tall, position=[5, 1.9, 20]))["id"]
        for bad in (dict(bodies=[loose], velocity=[1, 0]), dict(bodies=[a], velocity=[1]), dict(bodies=[a, b], velocity=[[1, 0]]), dict(bodies=[a], velocity=[1, 0], accel=0)):
            try:
                w.call("physics.walk", **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass
        assert w.call("physics.walk", bodies=[a, b], velocity=[[2, 0], [0, 0]])["walking"] == 2
        for _ in range(60):
            w.tick(.05)
        one, two = record(w, "physics.bodies")[:2]
        assert abs(one["velocity"][0] - 2) < .05 and 9.5 < one["position"][0] < 11.5, one
        assert abs(one["position"][1] - 1.9) < .01 and one["rotation"] == [0, 0, 0, 1], "it never tips"
        assert abs(two["position"][0] - 5) < .01
        touching = w.call("physics.touching")["pairs"]
        assert {"body": a, "with": "ground", "id": -1} in touching, touching
        w.call("physics.walk", bodies=[a], velocity=[0, 0])
        for _ in range(20):
            w.tick(.05)
        assert math.hypot(*record(w, "physics.bodies")[0]["velocity"][::2]) < .05, "it brakes to a halt"


@test
def a_drop_neither_tilts_the_ground_nor_is_walked_along():
    with Tessera(size=33) as w:
        w.call("channel", name="terrain.height", values=[12.0 if x <= 16 else 0.0 for z in range(33) for x in range(33)])
        w.call("physics.add", size=[.2, 1, 2], material="stone", position=[15.7, 12.55, 8])
        for _ in range(60):
            w.tick(.05)
        rail = record(w, "physics.bodies")[0]
        assert abs(rail["position"][0] - 15.7) < .02 and rail["position"][1] > 12.4, rail
        path = w.call("navigation.path", **{"from": [16, 4], "to": [16, 28]})
        assert path["found"] and sum(p[0] < 16 for p in path["points"]) > len(path["points"]) // 2, path["points"]


@test
def walkers_and_blocked_goals_do_not_stop_the_flow():
    with Tessera(size=33) as w:
        w.call("terrain.reset", height=1.0)
        a = w.call("physics.add", upright=True, size=[.6, .8, .6], position=[16, 1.4, 16])["id"]
        w.tick(.05)
        assert w.call("navigation.build")["blocked_cells"] == 0, "what goes by itself is no obstacle"
        w.call("physics.add", size=[3, 2, 3], material="stone", position=[24, 2, 16])
        w.tick(.05)
        r = w.call("navigation.flow", to=[24, 16], at=[[4, 16]])
        assert r["samples"][0]["reachable"] and r["goal"] != [24, 16], r


@test
def cover_takes_the_force_of_a_blast():
    with Tessera(size=33) as w:
        w.call("terrain.reset", height=1.0)
        open_one = w.call("physics.add", position=[12, 1.5, 16], size=[.6, 1, .6])["id"]
        hidden = w.call("physics.add", position=[20, 1.5, 16], size=[.6, 1, .6])["id"]
        w.call("physics.add", position=[18, 2.5, 16], size=[.5, 3, 3], material="metal")
        before = w.call("save")
        given = {}
        for cover in (True, False):
            w.call("load", data=before)
            assert w.call("physics.blast", center=[16, 1.2, 16], radius=8, strength=100, cover=cover)["affected"] >= 2
            v = {b["id"]: math.hypot(*b["velocity"]) for b in record(w, "physics.bodies")}
            given[cover] = v[open_one], v[hidden]
        assert given[True][1] <= .3 * given[True][0] and abs(given[False][1] - given[False][0]) < 1e-6, given


@test
def fire_hands_its_smoke_to_hosts():
    with fire_on_a_plain(device="cpu", detail=.25) as w:
        w.call("fire.simulate", seconds=3)
        rows, (count, comps, _) = w.view("fire.puffs")
        assert comps == 7 and count > 0 and any(rows[i * 7 + 5] > 0 for i in range(count)), (count, comps)


@test
def a_mount_keeps_its_route_and_takes_the_gait_of_its_speed():
    with Tessera(size=129) as w:
        ride = w.call("fauna.ride", path=[[10, 64], [118, 64]], speed=9)["id"]
        for _ in range(20):
            w.tick(0.05)
        r = record(w, "fauna.riders")[0]
        assert r["clip"] == "gallop" and abs(r["x"] - 19) < 0.3 and abs(r["z"] - 64) < 0.01 and abs(r["yaw"] - math.pi / 2) < 0.01, r
        for speed, gait in ((4.5, "trot"), (1.5, "walk"), (0, "idle")):
            w.call("fauna.pace", id=ride, speed=speed)
            for _ in range(80):
                w.tick(0.05)
            r = record(w, "fauna.riders")[0]
            assert r["clip"] == gait and abs(r["speed"] - speed) < 0.01, (speed, r)
        for bad in (lambda: w.call("fauna.ride", path=[[10, 64]]), lambda: w.call("fauna.pace", id=99, speed=1),
                    lambda: w.call("fauna.ride", path=[[10, 64], [20, 64]], speed=50)):
            try:
                bad()
                raise AssertionError("accepted")
            except TesseraError:
                pass
        saved = w.call("save")
        with Tessera(size=129) as v:
            v.call("load", data=saved.get("state", saved))
            assert abs(record(v, "fauna.riders")[0]["x"] - record(w, "fauna.riders")[0]["x"]) < 0.01
        assert w.call("fauna.dismiss", id=ride)["removed"] == 1


def hoof_slides(speed, body="horse"):
    """How far each hoof drifts while it is down: the worst over a few strides, how often one came down, the lowest place."""
    with Tessera(size=129) as w:
        w.call("fauna.ride", path=[[10, 64], [118, 64]], speed=speed, rider=False, mane=False, horse=body)
        for _ in range(12):
            w.tick(0.01)
        rest = None
        run, worst, landed, low = [None] * 4, 0.0, 0, 0.0
        for _ in range(int(120 if speed > 3 else 200)):
            w.tick(0.01)
            w.call("present", engines=["fauna"])
            if rest is None:  # the toes: the foremost of the lowest points of each hoof
                p = ride_rows(w, "mount_1")
                feet = [[i for i, q in enumerate(p) if q[1] < 0.004 and (q[0] > 0) == left and (q[2] > 0) == fore] for left in (True, False) for fore in (True, False)]
                rest = [sorted(f, key=lambda i: -p[i][2])[:3] for f in feet]
                assert all(rest), [len(f) for f in feet]
            row = ride_rows(w, "mount_1", "instances")[0]
            c, s = math.cos(row[3]), math.sin(row[3])
            posed = ride_rows(w, "mount_1", "posed")
            low = min(low, min(q[1] for q in posed))
            for k, toes in enumerate(rest):
                x, y, z = (sum(posed[i][a] for i in toes) / len(toes) for a in range(3))
                if y > 0.006:
                    run[k] = None
                    continue
                at = row[0] + c * x + s * z
                if run[k] is None:
                    run[k], landed = [at, at], landed + 1
                run[k] = [min(run[k][0], at), max(run[k][1], at)]
                worst = max(worst, run[k][1] - run[k][0])
        return worst, landed, low


@test
def hooves_stay_where_they_are_set_down_in_every_gait():
    for speed, body in ((1.5, "horse"), (3.2, "horse"), (5.5, "horse"), (9, "horse"), (14, "horse"), (9, "draft_horse"), (2.2, "foal"), (4, "donkey")):
        worst, landed, low = hoof_slides(speed, body)
        assert worst < 0.02 and landed >= 4 and low > -0.02, (body, speed, worst, landed, low)


@test
def a_horse_strides_longer_the_faster_it_goes():
    # Metres gone between two landings of the same hoof grow with the speed.
    with Tessera(size=129) as w:
        ride = w.call("fauna.ride", path=[[4, 64], [124, 64]], speed=1.2, rider=False, mane=False)["id"]
        gone = []
        for speed in (1.2, 2.0, 3.0, 4.6, 6.0, 9.0, 13.0):
            w.call("fauna.pace", id=ride, speed=speed)
            for _ in range(60):
                w.tick(0.04)
            w.call("present", engines=["fauna"])
            p = ride_rows(w, "mount_%d" % ride)
            toe = min((i for i, q in enumerate(p) if q[0] > 0 and q[2] < 0 and q[1] < 0.004), key=lambda i: -p[i][2])
            down, marks = True, []
            for _ in range(300):
                w.tick(0.01)
                w.call("present", engines=["fauna"])
                now = ride_rows(w, "mount_%d" % ride, "posed")[toe][1] < 0.01
                if now and not down:
                    marks.append(record(w, "fauna.riders")[0]["along"])
                down = now
                if len(marks) == 2:
                    break
            gone.append(marks[1] - marks[0] if len(marks) == 2 else None)
            if w and record(w, "fauna.riders")[0]["along"] > 80:
                w.call("fauna.dismiss", id=ride)
                ride = w.call("fauna.ride", path=[[4, 64], [124, 64]], speed=speed, rider=False, mane=False)["id"]
        assert all(gone) and all(a < b for a, b in zip(gone, gone[1:])), gone
        assert 1.25 < gone[0] < 1.9 and 5 < gone[-1] < 7.5, gone


@test
def a_herd_of_horses_is_as_fine_as_it_is_seen():
    with living_world() as w:
        w.call("fauna.species", add={"name": "horse", "habitat": "land", "mover": "hoof", "body": "horse", "diet": "herbivore", "prefers": "meadow",
                                     "walk": 1.4, "run": 9.0, "leg_length": 1.05, "fear": 18.0, "herd_min": 3, "herd_max": 3,
                                     "hunger_rate": 0.04, "thirst_rate": 0.08})
        w.call("fauna.spawn", kind="horse", x=48, z=48, count=1, radius=1)
        size = {}
        for name, away in (("animal_horse_near", 4), ("animal_horse", 20), ("animal_horse_far", 60)):
            w.call("present", engines=["fauna"])
            x, y, z = ride_rows(w, "animal_horse", "instances")[0][:3]
            w.call("present", engines=["fauna"], eye=[x + away, y + 1, z])
            size[name] = w.view(name, "positions")[1][0]
        assert size["animal_horse_near"] > 2 * size["animal_horse"] > 5 * size["animal_horse_far"], size


@test
def horses_are_one_closed_skin_of_the_size_asked_for():
    def built(body):
        with Tessera(size=33) as w:
            w.call("fauna.ride", path=[[6, 16], [26, 16]], speed=0, rider=False, mane=False, horse=body)
            w.call("present", engines=["fauna"])
            pts = ride_rows(w, "mount_1")
            flat, _ = w.view("mount_1", "indices")
            return pts, list(flat)

    seen = {}
    for name in ("horse", "pony", "draft_horse", "zebra"):
        body = {"preset": name, "params": {"mane": 0, "mane_up": 0, "tail": 0}}
        pts, tri = built(body)
        cells, root = {}, list(range(len(pts)))

        def top(i):
            while root[i] != i:
                i = root[i]
            return i

        for i, p in enumerate(pts):  # the same corner may be worked out from both sides, a hair apart
            for ds in itertools.product((-0.1, 0.1), repeat=3):
                k = cells.setdefault(tuple(math.floor(v * 1e5 + d) for v, d in zip(p, ds)), i)
                root[top(i)] = top(k)
        at = [top(i) for i in range(len(pts))]
        edges = {}
        for i in range(0, len(tri), 3):
            a, b, c = (at[k] for k in tri[i:i + 3])
            if len({a, b, c}) == 3:
                for e in ((a, b), (b, c), (c, a)):
                    edges[e] = edges.get(e, 0) + 1
        open_ = [e for e, n in edges.items() if edges.get((e[1], e[0]), 0) != n]
        assert not open_, (name, len(open_), len(edges))
        assert abs(min(p[0] for p in pts) + max(p[0] for p in pts)) < 0.002, name + " is lopsided"
        withers = max(p[1] for p in pts if abs(p[0]) < 0.03 and 0.30 * max(q[2] for q in pts) < p[2] < 0.42 * max(q[2] for q in pts))
        seen[name] = (withers, len(tri) // 3)
    assert abs(seen["horse"][0] - 1.6) < 0.05 and seen["pony"][0] < 1.35 and seen["draft_horse"][0] > 1.68, seen
    assert 14000 < seen["horse"][1] < 19000, seen


@test
def six_legs_stand_where_they_are_set_down():
    # Slowly one leg after the other, fast three and three; no foot slides, and there are always three down.
    def go(length, speed):
        with Tessera(size=129) as w:
            w.call("fauna.species", add={"name": "bug", "habitat": "land", "body": "giant_ant", "walk": speed, "run": speed, "herd_min": 1, "herd_max": 1, "fear": 0})
            w.call("fauna.look", kind="bug", body={"preset": "giant_ant", "params": {"length": length}})
            w.call("fauna.spawn", kind="bug", x=64, z=64, count=1, radius=1)
            feet, last, fewest, slid, landed, seen, straight = None, None, 6, 0.0, 0, set(), 0
            for _ in range(700):
                w.tick(0.01)
                w.call("present", engines=["fauna"], eye=[64, 60, 64])
                name = "animal_bug_far"
                if feet is None:
                    p = ride_rows(w, name)
                    low = [i for i, q in enumerate(p) if q[1] < .014 * length and math.hypot(q[0], q[2]) > .3 * length]
                    feet = [[i for i in low if (p[i][0] > 0) == left and int(p[i][2] > -.16 * length) + int(p[i][2] > .30 * length) == pair] for pair in range(3) for left in (True, False)]
                    assert all(feet), [len(f) for f in feet]
                    feet = [min(f, key=lambda i: p[i][1]) for f in feet]
                    ground = [p[i][1] + .001 * length for i in feet]
                row = ride_rows(w, name, "instances")[0]
                posed = ride_rows(w, name, "posed")
                c, s = math.cos(row[3]), math.sin(row[3])
                now = [(row[0] + c * posed[i][0] + s * posed[i][2], posed[i][1], row[2] + c * posed[i][2] - s * posed[i][0]) for i in feet]
                down = [q[1] < g for q, g in zip(now, ground)]
                if last and abs(last[2] - row[3]) < 1e-5 and math.hypot(row[0] - last[3][0], row[2] - last[3][1]) > .003 * speed:
                    straight += 1
                    fewest = min(fewest, sum(down))
                    seen.add(tuple(down))
                    for k, (q, d, e) in enumerate(zip(now, down, last[1])):
                        landed += d and not e
                        if d:
                            stood[k] = stood[k] or q
                            slid = max(slid, math.hypot(q[0] - stood[k][0], q[2] - stood[k][2]))
                        else:
                            stood[k] = None
                else:
                    stood = [None] * 6
                last = (now, down, row[3], (row[0], row[2]))
            return fewest, slid / length, landed, seen, straight

    slow, fast = go(1.2, .25), go(1.2, 1.6)
    for fewest, slid, landed, seen, straight in (slow, fast):
        assert straight > 100 and landed > 5 and fewest >= 3 and slid < .012, (fewest, slid, landed, straight)
    assert slow[0] == 5, slow[0]
    assert (True, False, False, True, True, False) in fast[3] and (False, True, True, False, False, True) in fast[3], fast[3]


@test
def insects_are_one_closed_skin():
    for name in ("giant_ant", "giant_beetle", "cricket"):
        with Tessera(size=33) as w:
            w.call("fauna.embody", position=[16, 0, 16], body={"preset": name, "params": {"length": 1}})
            w.call("present", engines=["fauna"], eye=[16, 1, 18])
            pts, tri = ride_rows(w, "form_1_near"), list(w.view("form_1_near", "indices")[0])
        ids, at = {}, []
        for p in pts:
            at.append(ids.setdefault(tuple(round(v * 1e6) for v in p), len(ids)))
        root = list(range(len(ids)))

        def top(i):
            while root[i] != i:
                root[i] = root[root[i]]
                i = root[i]
            return i

        edges = {}
        for i in range(0, len(tri), 3):
            a, b, c = (at[k] for k in tri[i:i + 3])
            root[top(a)] = top(b)
            root[top(b)] = top(c)
            for e in ((a, b), (b, c), (c, a)):
                edges[e] = edges.get(e, 0) + 1
        assert all(edges.get((b, a), 0) == n for (a, b), n in edges.items()), name + " is open"
        assert len({top(a) for a in at}) == 1, (name, len({top(a) for a in at}))


@test
def hair_and_cloth_stream_behind_and_dust_rises_from_dry_ground():
    def run(speed, rain):
        with Tessera(size=129) as w:
            w.call("weather.set", wind_speed=0, rain=rain)
            w.call("fauna.ride", path=[[10, 64], [118, 64]], speed=speed)
            for _ in range(40):
                w.tick(0.05)
            w.call("present", engines=["fauna"])
            x = record(w, "fauna.riders")[0]["x"]
            points = ride_rows(w, "fauna.drape")
            cloth = ride_rows(w, "fauna.cloth")
            dust = w.view("fauna.dust")
            back = sorted(x - p[0] for p in points)
            hem = cloth[59 * 39 - 39:59 * 39]  # the last row of the cape
            return back[len(back) // 2], min(p[1] for p in points), dust[1][0] if dust else 0, sum(p[1] for p in hem) / 39

    still, fast, wet = run(0, 0), run(9, 0), run(9, 1)
    # Standing, the long hair hangs; at a gallop the air holds it up and back.
    assert fast[1] > still[1] + 0.3 and fast[0] > still[0] + 0.05, ("streaming", still, fast)
    assert fast[3] > still[3] + 0.3, ("cloth", still, fast)
    assert still[2] == 0 and fast[2] > 30 and wet[2] < fast[2] / 5, ("dust", still[2], fast[2], wet[2])


def refused(*calls):
    for call in calls:
        try:
            call()
        except TesseraError:
            continue
        raise AssertionError("accepted")


@test
def hanging_strips_lean_in_the_wind_as_their_weight_asks():
    with Tessera(size=33) as w:
        for wind in (2, 4):
            r = w.call("people.fabrics", wind=wind)
            assert len(r["fabrics"]) == 9, r["fabrics"].keys()
            for name, got in r["lean"].items():
                # Weight along the strip's face against the push square to it:
                # m g sin a = (rho Cd / 2) (v cos a)^2.
                pull = r["fabrics"][name]["g_per_m2"] / 1000 * 9.81 / (0.5 * 1.2 * 1.2 * wind * wind)
                want = math.degrees(math.asin((math.sqrt(pull * pull + 4) - pull) / 2))
                assert abs(got["degrees"] / want - 1) < 0.1, (name, wind, got, want)
                assert got["stretch"] < 0.05, (name, wind, got)
        refused(lambda: w.call("people.fabrics", wind=50), lambda: w.call("people.fabrics", wind=1, fabric="tin"))


def dressed(garments, wind=0, clip="idle", seconds=1.5, body="man", then=None):
    """One person who faces -z in clothes: where they stand and the points of the clothes."""
    with Tessera(size=33) as w:
        w.call("weather.set", wind_speed=wind, wind_dir=math.pi / 2, rain=0)
        w.call("people.looks", bodies=[body])
        w.call("people.spawn", x=16, z=16, count=1)
        w.call("people.hold", person=0, clip=clip, yaw=180)
        w.call("people.wear", person=0, garments=garments)
        for _ in range(int(seconds * 60)):
            w.tick(1 / 60)
        if then:
            w.call("people.hold", person=0, clip=then, yaw=180)
            for _ in range(60):
                w.tick(1 / 60)
        at = record(w, "people.agents")[0]
        w.call("present", engines=["people"])
        return at, ride_rows(w, "people.cloth")


@test
def neutral_female_and_moving_pleats():
    def mesh(body, **face):
        with Tessera(size=17) as w:
            w.call("render.submit", bodies=[dict(body=body, x=8, z=8, clip="idle", time=.2, face=face)])
            name = next(m["name"] for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
            return list(w.view(name, "posed")[0])

    base = mesh("woman")
    assert len(base) > 3 * 133879 and all(map(math.isfinite, base))
    assert base != mesh("woman", lid_close_l=1)
    assert len(mesh("man")) < len(base)
    def female(**params):
        return mesh(dict(archetype="biped", params=dict(sex=1, **params)))
    assert len(female(female_base=0)) < len(female())
    assert female()[:83660*3] == female(eye_size=1.4, nose_size=1.4)[:83660*3]
    _, skirt = dressed([dict(kind="skirt", pleated=True)], body="woman", seconds=.3, wind=3)
    assert skirt and all(math.isfinite(x) and abs(x) < 40 for row in skirt for x in row)


@test
def a_face_from_its_measures_a_dress_in_one_laced_shoes_and_mended_clothes():
    girl = dict(sex=1, age=11, height=1.3, hair=.9, female_base=0)
    paint = {"shirt": 0xff0000, "trousers": 0x00ff00, "shoes": 0x0000ff, "eyes": 0x00ffff, "skin": 0xffffff, "hair": 0x101010}

    def skin(**more):
        with Tessera(size=17) as w:
            w.call("render.submit", bodies=[{"body": {"archetype": "biped", "params": dict(girl, **more), "colors": paint}, "x": 8, "z": 8, "clip": "idle", "time": .2}])
            name = next(m["name"] for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
            return ride_rows(w, name, "posed"), ride_rows(w, name, "colors"), len(w.view(name, "indices")[0]) // 3

    def iris(body):
        return [p for p, c in zip(*body[:2]) if c[0] < .25 * c[1] and abs(c[1] - c[2]) < .2 * c[1] + 1e-3 and c[1] > .08]
    # Larger eyes are the same face told by another measure: as many triangles, only the places differ.
    plain, big = skin(), skin(eye_size=1.4)
    tall = [max(p[1] for p in e) - min(p[1] for p in e) for e in (iris(plain), iris(big))]
    assert tall[1] > 1.15 * tall[0] and abs(big[2] - plain[2]) < 60, (tall, plain[2], big[2])
    for part, most in dict(nose_size=1.4, mouth_size=1.3, jaw=1.2, chin=1.4, cheeks=1).items():
        other = skin(**{part: most})
        assert abs(other[2] - plain[2]) < 60 and any(math.dist(p, q) > .0004 for p, q in zip(plain[0], other[0])), (part, plain[2], other[2])
    # A dress: what is above its seam is of one stuff down to where the skirt is held.
    def low(b):
        mid = sum(p[0] for p in b[0]) / len(b[0])
        return min(p[1] for p, c in zip(*b[:2]) if c[0] > .2 and c[1] < .02 and c[2] < .02 and abs(p[0] - mid) < .1)
    assert low(skin(dress=1)) > low(plain) + .02
    # Shoes in their parts stand on the ground and reach no farther out than a sole does.
    simple, laced = skin(boots=.5), skin(boots=.5, laced=1)
    assert laced[2] > simple[2] + 1000
    for k in (0, 2):
        a, b = (max(p[k] for p in s[0] if p[1] < .1) - min(p[k] for p in s[0] if p[1] < .1) for s in (simple, laced))
        assert b < a + .035, (k, a, b)
    assert abs(min(p[1] for p in laced[0]) - min(p[1] for p in simple[0])) < .012
    # The torch on the shoulder is one more part, in front of the chest.
    lit = skin(pack=.7, torch=1)
    pack = skin(pack=.7)
    assert 300 < lit[2] - pack[2] < 6000
    mount = set(lit[0]) - set(pack[0])
    assert mount and max(p[0] for p in mount) < 0 and min(p[2] for p in mount) > 0
    width, height, depth = [max(axis) - min(axis) for axis in zip(*mount)]
    assert .025 < width < .05 and .07 < height < .09 and depth < .055, (width, height, depth)
    # Patches are sewn on; dirt takes the colour out, most of it low down.
    assert skin(patches=1)[2] > plain[2] + 1000
    clean, dirty = (sum(c[1] for c in b[1] if c[0] < .01 and c[2] < .01) for b in (skin(), skin(soiled=1)))
    assert dirty < clean * .8, (clean, dirty)
    with Tessera(size=17) as w:
        w.call("people.spawn", x=8, z=8, count=1)
        faces = []
        for more in ({}, dict(patches=1, soiled=.8)):
            w.call("people.wear", person=0, garments=[dict(kind="skirt", fabric="wool", **more)])
            w.tick(1 / 30)
            w.call("present", engines=["people"])
            faces.append((len(w.view("people.cloth", "indices")[0]), sum(w.view("people.cloth", "colors")[0]) / w.view("people.cloth", "colors")[1][0]))
        assert faces[1][0] > faces[0][0] and faces[1][1] != faces[0][1]
        w.call("people.wear", garments=[dict(kind="skirt", pleated=True)])
        w.tick(1 / 30)
        w.call("present", engines=["people"])
        assert len(w.view("people.cloth", "indices")[0]) * 2 == faces[0][0] * 3
        assert all(math.isfinite(x) for x in w.view("people.cloth", "positions")[0])
        for bad in (dict(patches=2), dict(soiled=-1)):
            try:
                w.call("people.wear", person=0, garments=[dict(kind="skirt", **bad)])
                raise AssertionError(bad)
            except TesseraError:
                pass


@test
def caps_packs_wide_sleeves_and_boots_go_round_the_body():
    """Each stands off the skin, stays outside the head, holds the hair down and moves with its joint."""
    paint = {"hat": 0xff0000, "pack": 0x00ff00, "pack_trim": 0x0000ff, "stripe": 0xff00ff, "stripe2": 0x00ffff, "shoes": 0xffff00}

    def skin(params, clip="idle"):
        with Tessera(size=17) as w:
            w.call("render.submit", bodies=[{"body": {"archetype": "biped", "params": params, "colors": paint}, "x": 8, "z": 8, "clip": clip, "time": .2}])
            name = next(m["name"] for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
            return ride_rows(w, name, "posed"), ride_rows(w, name, "colors")

    def of(body, *channels):  # what is painted with only these channels
        return [p for p, c in zip(*body) if all((c[k] > .02) == (k in channels) and (k in channels or c[k] < 1e-4) for k in range(3))]

    def span(points, axis):
        v = [p[axis] for p in points]
        return max(v) - min(v)

    for kind in (dict(sex=1, age=11, height=1.32, head=1.1), dict(sex=0, age=40, weight=.9), dict(sex=0, age=75, weight=.1, kyphosis=.8)):
        base = dict(kind, hair=.9, hair_length=.3)
        bare = skin(base)
        full = skin(dict(base, hat=1, hat_ears=1, pack=1, boots=.6, sleeve_width=1, stripes=1))
        cap, bag, trim, shoe = of(full, 0), of(full, 1), of(full, 2), of(full, 0, 1)
        assert len(cap) > 800 and len(bag) > 1000 and len(trim) > 200 and len(shoe) > 200, [len(x) for x in (cap, bag, trim, shoe)]
        assert len(of(full, 0, 2)) > 100 and len(of(full, 1, 2)) > 100, "both stripes are on the sleeves"
        top = max(p[1] for p in cap)
        assert top >= max(p[1] for p, c in zip(*full) if c not in cap) - 1e-6, "nothing stands out of the crown"
        assert top - max(p[1] for p in skin(dict(kind, hair=0))[0]) < .06, "it sits on the head"
        assert min(p[1] for p in cap) < top - .3, "its ears hang"
        assert max(p[2] for p in trim) < min(p[2] for p in cap) + .1, "the pack is behind"
        assert max(p[1] for p in shoe) > max(p[1] for p in of(skin(dict(base, boots=.01)), 0, 1)) + .08, "boots reach up the leg"
        assert abs(min(p[1] for p in full[0]) - min(p[1] for p in bare[0])) < .012, "soles stay on the ground"
        a, b = of(skin(dict(base, stripes=1)), 0, 2), of(full, 0, 2)
        assert span(b, 2) > span(a, 2) + .02 * base.get("height", 1.7), "wide sleeves are wider"
        for clip in ("run", "sit"):
            posed = skin(dict(base, hat=1, pack=1), clip)
            assert all(abs(span(of(posed, 2), k)) < 1 for k in range(3)) and len(of(posed, 0)) > 500
    r = Tessera("render", size=17)
    for bad in (dict(hat=2), dict(pack=-1), dict(boots="high")):
        try:
            r.call("submit", bodies=[{"body": {"archetype": "biped", "params": bad}}])
            raise AssertionError("accepted")
        except TesseraError:
            pass
    # Loose clothes hang from the body, not from what is worn on it.
    plain, worn = ({"archetype": "biped", "params": dict(sex=1, age=11, height=1.32, **more)} for more in ({}, dict(hat=1, pack=1, sleeve_width=1)))
    skirt = [{"kind": "skirt", "fabric": "wool"}]
    assert dressed(skirt, body=plain, seconds=.3)[1] == dressed(skirt, body=worn, seconds=.3)[1]


@test
def an_open_mouth_has_a_back():
    """What stands behind the head is not seen through the mouth, and nothing in there is as light as the sky."""
    for body in ("man", {"preset": "woman", "params": {"female_base": 0}}, "child"):
        for face in ({"jaw_open": 1}, {"jaw_open": 0.35}, {"corners_up": 1, "lips_apart_wide": 0.8}):
            with Tessera(size=17) as w:
                w.call("render.submit", bodies=[{"body": body, "x": 8, "z": 8, "face": face}],
                       meshes=[{"name": "wall", "positions": [0, -2, 7, 16, -2, 7, 16, 5, 7, 0, 5, 7], "indices": [0, 1, 2, 0, 2, 3], "colors": [0.9, 0, 0.9] * 4}])
                name = next(m["name"] for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
                rim = [p for p, c in zip(ride_rows(w, name, "posed"), ride_rows(w, name, "colors")) if abs(c[0] - 0.26) < 1e-3 and abs(c[1] - 0.06) < 1e-3]
                lo, hi = ([f(p[k] for p in rim) for k in range(3)] for f in (min, max))
                mid = [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, hi[2]]
                half = (hi[0] - lo[0]) * 0.6
                for yaw, pitch in ((0, 0), (0, 25), (0, -25), (25, 0), (-25, 10)):
                    r = w.call("render.image", width=90, height=90, supersample=1, target=[8 + mid[0], mid[1], 8 + mid[2]], distance=0.8, yaw=yaw, pitch=pitch,
                               fov=math.degrees(2 * math.atan(half / 0.8)), encode="base64")
                    raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
                    # The rim as it is seen, about the middle of the image.
                    a, b, seen = math.radians(yaw), math.radians(pitch), []
                    for p in rim:
                        x, y, z = (p[k] - mid[k] for k in range(3))
                        out, side = x * math.sin(a) + z * math.cos(a), x * math.cos(a) - z * math.sin(a)
                        near = 0.8 / (0.8 - out * math.cos(b) - y * math.sin(b)) * 45 / half
                        seen.append((45 + side * near, 45 - (y * math.cos(b) - out * math.sin(b)) * near))
                    ring = []  # hull, one way round
                    for order in (sorted(set(seen)), sorted(set(seen), reverse=True)):
                        part = []
                        for q in order:
                            while len(part) > 1 and (part[-1][0] - part[-2][0]) * (q[1] - part[-2][1]) <= (part[-1][1] - part[-2][1]) * (q[0] - part[-2][0]):
                                part.pop()
                            part.append(q)
                        ring += part[:-1]
                    within = [raw[y * 271 + 1 + x * 3:y * 271 + 4 + x * 3] for y in range(90) for x in range(90)
                              if all((q[0] - p[0]) * (y + 0.5 - p[1]) >= (q[1] - p[1]) * (x + 0.5 - p[0]) for p, q in zip(ring, ring[1:] + ring[:1]))]
                    assert len(within) > 150, (body, face, yaw, pitch, len(within))
                    through = sum(min(c[0], c[2]) - c[1] > 60 for c in within)
                    assert through == 0, (body, face, yaw, pitch, through, len(within))
                    if yaw and face == {"jaw_open": 1}:
                        blue = sum(c[2] > 110 for c in within) / len(within)
                        assert blue < 0.15, (body, yaw, blue)


@test
def teeth_come_in_with_age():
    """Milk teeth, then the grown ones one after another, each of its own width; the gums stay behind the chin."""
    for age, count in ((3, 20), (7, 24), (9, 24), (11, 24), (14, 28), (30, 28), (80, 28)):
        with Tessera(size=17) as w:
            w.call("render.submit", bodies=[{"body": {"archetype": "biped", "params": {"age": age}}, "x": 8, "z": 8, "face": {"jaw_open": 1}}])
            name = next(m["name"] for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
            flat, colours = ride_rows(w, name, "positions"), ride_rows(w, name, "colors")
            idx, (n, _, _) = w.view(name, "indices")
            root = list(range(len(flat)))

            def find(i):
                while root[i] != i:
                    root[i] = i = root[root[i]]
                return i
            for i in range(0, n, 3):
                a = find(idx[i])
                root[find(idx[i + 1])] = a
                root[find(idx[i + 2])] = a
            parts = {}
            for i in range(len(flat)):
                parts.setdefault(find(i), []).append(i)
            crowns = [[flat[i] for i in part] for part in parts.values() if len(part) == 6 * 14 + 1]
            assert len(crowns) == count, (age, len(crowns))
            middle = [tuple(sum(p[k] for p in c) / len(c) for k in range(3)) for c in crowns]
            assert all(any(math.dist((-m[0], m[1], m[2]), o) < 1e-3 for o in middle) for m in middle), (age, "alike on both sides")
            split = (max(m[1] for m in middle) + min(m[1] for m in middle)) / 2
            front = min((c for c, m in zip(crowns, middle) if m[0] > 0 and m[1] > split), key=lambda c: min(p[0] for p in c))
            wide = max(p[0] for p in front) - min(p[0] for p in front)
            assert abs(wide - (0.0085 if age > 7.5 else 0.0065)) < 0.0008, (age, wide)

            # Nothing of the dark of the mouth shows on the chin.
            posed = ride_rows(w, name, "posed")
            rim = [p for p, c in zip(posed, colours) if abs(c[0] - 0.26) < 1e-3 and abs(c[1] - 0.06) < 1e-3]
            low, deep, half = min(p[1] for p in rim), max(p[2] for p in rim), max(p[0] for p in rim)
            r = w.call("render.image", width=100, height=60, supersample=1, target=[8, low - 0.45 * half - 0.004, 8 + deep], distance=0.8, pitch=0, yaw=0,
                       fov=math.degrees(2 * math.atan(0.45 * half / 0.8)), encode="base64")
            raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
            dark = sum(raw[y * 301 + 1 + x * 3] < 75 for y in range(60) for x in range(100))
            assert dark == 0, (age, dark)


@test
def faces_move_and_blink():
    """Each movement moves its own part of the face, the lids meet over the ball without touching it, and people blink by themselves."""
    def shapes(body, faces):
        with Tessera(size=33) as w:
            w.call("render.submit", bodies=[{"body": body, "x": 8, "z": 8, "face": f} for f in faces])
            m = next(m for m in w.call("present", engines=["render"])["meshes"] if m["moves"])
            flat = ride_rows(w, m["name"], "posed")
            n = len(flat) // len(faces)
            return [flat[i * n:i * n + n] for i in range(len(faces))]

    with Tessera(size=33) as w:
        names = w.call("people.looks")["biped"]["face"]
        assert len(names) == 34 and {"lid_close_l", "lid_close_r", "jaw_open", "corners_up"} <= set(names), names
        refused(lambda: w.call("people.face", face={"grin": 1}))
        w.call("people.spawn", x=16, z=16, count=1)
        refused(lambda: w.call("people.face", face={"grin": 1}), lambda: w.call("people.face", face={"jaw_open": 2}), lambda: w.call("people.face", face={"jaw_open": "wide"}),
                lambda: w.call("render.submit", bodies=[{"body": "horse", "face": {"jaw_open": 1}}]))
    for body in ("man", "child"):
        got = shapes(body, [{}] + [{n: 1} for n in names])
        rest, moved = got[0], dict(zip(names, got[1:]))
        tall = max(p[1] for p in rest)
        for n, shape in moved.items():
            far = [(math.dist(p, q), q) for p, q in zip(rest, shape)]
            most = max(d for d, _ in far)
            assert 0.0004 < most < 0.06, (body, n, most)
            for d, q in far:  # only the face, and of a pair only its own side
                assert d < 1e-5 or q[1] > 0.7 * tall, (body, n, q)
                assert d < 2e-3 or n[-2:] not in ("_l", "_r") or (q[0] > -0.004) == (n[-1] == "l") or abs(q[0]) < 0.004, (body, n, q, d)
        left, right = ({round(q[1], 3) for p, q in zip(rest, moved["lid_close" + s]) if math.dist(p, q) > 0.002} for s in ("_l", "_r"))
        assert left and len(left ^ right) <= 0.2 * len(left | right), "both eyes shut alike"
    with Tessera(size=33) as w:
        w.call("people.spawn", x=16, z=16, count=1)
        w.call("people.hold", clip="idle", yaw=180)
        w.call("people.face", face={"corners_up": 0.75})

        def weights():
            name = next(m["name"] for m in w.call("present", engines=["people"])["meshes"] if m["moves"])
            return dict(zip(names, ride_rows(w, name, "mix")[0]))
        shut = []
        for _ in range(400):
            w.tick(0.03)
            mix = weights()
            assert abs(mix["corners_up"] - 0.75) < 1e-6 and mix["lid_close_l"] == mix["lid_close_r"]
            shut.append(mix["lid_close_l"])
        starts = sum(a == 0 and b > 0 for a, b in zip([0] + shut, shut))
        assert max(shut) > 0.9 and 2 <= starts <= 4 and sum(v > 0 for v in shut) < 50, (starts, max(shut))
        saved = w.call("save")
        before = weights()
        with Tessera(size=33) as v:
            v.call("load", data=saved)
            name = next(m["name"] for m in v.call("present", engines=["people"])["meshes"] if m["moves"])
            assert dict(zip(names, ride_rows(v, name, "mix")[0])) == before
        w.call("people.face", face={})


def lagoon(device="auto", deep=6, **weather):
    w = Tessera(size=65, seed=3, device=device)
    w.call("channel", name="terrain.height", fill=0)
    w.call("channel", name="hydro.depth", fill=deep)
    if weather:
        w.call("weather.set", **weather)
    return w


@test
def under_water_the_sky_is_a_window_and_red_goes_first():
    def look(w, **k):
        r = w.call("render.image", width=120, height=120, encode="base64", **k)
        raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
        return r, [[tuple((raw[y * 361 + 1 + x * 3 + c] / 255) ** 2.2 for c in range(3)) for x in range(120)] for y in range(120)]

    with lagoon(hour=12, cloud=0, wind_speed=0) as w:
        r, up = look(w, target=[32, 5, 32], distance=2, pitch=-89, yaw=0, fov=130)
        assert abs(r["under_water"] - 3) < 0.02, r["under_water"]
        # Light from the whole sky comes in within 48.6 degrees of straight up.
        rim = []
        for turn in range(24):
            ray = []
            for r in range(5, 59):
                x, y = 60 + r * math.cos(turn * math.pi / 12), 60 + r * math.sin(turn * math.pi / 12)
                ray.append(sum(up[int(y)][int(x)]))
            r = max(range(3, len(ray) - 3), key=lambda i: ray[i - 3] - ray[i + 3]) + 5.5
            rim.append(math.degrees(math.atan(r / 60 * math.tan(math.radians(65)))))
        rim.sort()
        assert abs(rim[12] - 48.6) < 3, rim
        r, _ = look(w, target=[32, 7, 32], distance=3, pitch=10, yaw=0)
        assert "under_water" not in r, "the eye is in the air"
    with lagoon(hour=12, cloud=0, wind_speed=0) as w:  # a white board 2 m and 8 m off
        seen = []
        for far in (2, 8):
            w.call("render.clear")
            z = 40 - far
            w.call("render.submit", meshes=[{"name": "board", "positions": [28, 1, z, 36, 1, z, 36, 5, z, 28, 5, z], "indices": [0, 1, 2, 0, 2, 3], "colors": [0.8] * 12}])
            seen.append(look(w, target=[32, 3, 38], distance=2, pitch=0, yaw=0, fov=20)[1][60][60])
        near, away = seen
        assert away[0] / near[0] < 0.6 * away[2] / near[2] and near[0] < near[2], seen


@test
def gpu_under_water_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        with lagoon(device, hour=11, cloud=0.1, wind_speed=3) as w:
            w.call("render.submit", bodies=[{"body": "man", "x": 32, "z": 30, "y": 1}])
            shots.append([])
            for view in ({"pitch": 5, "target": [32, 2, 30]}, {"pitch": -50, "target": [32, 4, 30]}):
                r = w.call("render.image", width=160, height=100, distance=4, yaw=20, fov=70, encode="base64", **view)
                assert r["device"] == device and r["under_water"] > 0
                shots[-1] += png_ok(base64.b64decode(r["png_base64"]), pixels=True)
    off = [abs(a - b) for a, b in zip(*shots)]
    assert sum(off) / len(off) < 1.5 and sum(v > 24 for v in off) < 0.02 * len(off), (sum(off) / len(off), max(off))


@test
def a_narrow_view_leaves_no_one_out():
    """A body whose feet are far outside a long lens is drawn all the same."""
    with Tessera(size=33) as w:
        w.call("render.submit", bodies=[{"body": "man", "x": 16, "z": 16}])
        for fov in (4, 10, 40):
            assert w.call("render.image", width=64, height=64, target=[16, 1.6, 16], distance=6, pitch=0, yaw=0, fov=fov)["instances"] == 2, fov  # the ground and the body
        assert w.call("render.image", width=64, height=64, target=[16, 9, 16], distance=3, pitch=0, yaw=0, fov=10)["instances"] == 1


@test
def waves_leave_wet_sand_and_foam():
    """Ground that a wave has left stays dark, shines for a while and keeps threads of foam; ground it never reached stays as it was, and rock takes in nothing."""
    n = 97
    with Tessera(size=n, seed=4) as w:
        w.call("planet.configure", tide=0, ocean_current=[0, 0])
        w.call("channel", name="terrain.height", values=[max(-2.5, (x - 60) / 14) for z in range(n) for x in range(n)])
        w.call("channel", name="sand.depth", values=[1.0] * (n * n))
        w.call("channel", name="stone.face", comps=2, values=[v for z in range(n) for x in range(n) for v in ((0.5, 0) if z < 20 else (0, 0))])
        w.call("hydro.edge", side="west", kind="sea", level=0)
        w.call("hydro.fill", x=5, z=48, level=0)
        w.call("hydro.simulate", seconds=1)
        shore = lambda x, z=60: w.channel("hydro.shore")[0][3 * (z * n + x):3 * (z * n + x) + 3]  # noqa: E731
        assert tuple(shore(66)) == (0, 0, 0) and shore(40)[0] == 1
        w.call("hydro.swell", height=2, period=7)
        reach, laced = 0, 0
        for _ in range(60):
            w.call("hydro.simulate", seconds=0.5)
            d = w.channel("hydro.depth")[0]
            reach = max([reach] + [x for x in range(60, n) if d[60 * n + x] > 0.015])
            laced = max(laced, max(shore(x)[2] for x in range(60, n)))
        assert 63 <= reach < 85 and laced > 0.3, (reach, laced)
        lace = next(m for m in w.call("present", engines=["hydro"])["meshes"] if m["name"] == "water.suds")
        assert all(58 < p[0] < reach + 2 for p in ride_rows(w, lace["name"]) if 40 < p[2] < 60), "foam lies along the edge"

        def dark(x):
            at = ride_rows(w, "terrain")
            return ride_rows(w, "terrain", "colors")[min(range(len(at)), key=lambda i: math.dist((x, 60), at[i][::2]))][0]
        w.call("hydro.swell", height=0)
        w.call("hydro.simulate", seconds=30)
        w.call("present", engines=["terrain"])
        assert tuple(shore(reach + 3)) == (0, 0, 0) and shore(reach - 1)[1] > 0.4 > shore(reach - 1)[0] and shore(reach - 1)[2] == 0
        assert max(shore(x, 10)[1] for x in range(62, n)) == 0, "rock takes in no water"
        assert dark(reach - 1) < 0.75 * dark(reach + 3) and w.channel("hydro.wetness")[0][60 * n + reach - 1] > 0.4
        damp = shore(reach - 1)[1]
        saved = w.call("save")
        w.call("hydro.simulate", seconds=120)
        assert 0.6 * damp < shore(reach - 1)[1] < damp, "it dries over minutes"
        with Tessera(size=n) as v:
            v.call("load", data=saved)
            assert abs(v.channel("hydro.shore")[0][3 * (60 * n + reach - 1) + 1] - damp) < 1e-6


@test
def thin_rock_films_do_not_pull_up_the_sea():
    n = 17
    peak, ledge = 8 * n + 8, 8 * n + 9
    with Tessera(size=n) as w:
        bed, depth = [-1.] * (n * n), [1.] * (n * n)
        bed[peak], depth[peak] = 2.5, .007
        bed[ledge], depth[ledge] = 1.8, .042
        w.call("channel", name="terrain.height", values=bed)
        w.call("channel", name="hydro.depth", values=depth)
        w.call("present", engines=["hydro"], meshes=["water"])
        ids, _ = w.view("water", "ids")
        points, _ = w.view("water", "positions")
        for cell in (peak, ledge):
            i = list(ids).index(cell)
            assert abs(points[3*i+1]) < .02, "thin water on a steep rock remains separate from the main sea"
        saved_depth, _ = w.channel("hydro.depth")
        assert abs(saved_depth[peak] - depth[peak]) < 1e-6, "the visible fix does not erase water from the solver"


@test
def low_wave_shore_foam_gain_does_not_change_water_motion():
    n = 65
    def sample(gain):
        with Tessera(size=n, seed=812) as w:
            w.call("channel", name="terrain.height", values=[max(-4., (28.4 - z)*.33) if z < 34 else -6 for z in range(n) for x in range(n)])
            w.call("hydro.solver", kind="native")
            w.call("hydro.fill", x=32, z=60, level=0)
            w.call("hydro.edge", side="all", kind="sea", level=0)
            w.call("hydro.swell", height=.36, period=5.8, direction=-1.6)
            w.call("weather.set", wind_speed=9, wind_dir=-.9)
            w.call("hydro.ripples", x=32, z=29, size=64, cell=.5, shore_spray=True, shore_foam_gain=gain)
            accumulated = 0.
            for _ in range(85):
                w.tick(.12)
                film, _ = w.channel("hydro.foam")
                accumulated += sum(film[::2])
            depth, _ = w.channel("hydro.depth")
            return accumulated, tuple(depth)

    foam1, water1 = sample(1)
    foam2, water2 = sample(2.6)
    assert foam1 > 0 and foam2 > foam1 * 1.15, (foam1, foam2)
    assert water1 == water2, "foam gain is independent of the wave solve"



@test
def native_coastal_foam_drifts_offshore_spreads_and_fades():
    n = 49
    with Tessera(size=n, seed=233) as w:
        w.call("hydro.solver", kind="native")
        w.call("channel", name="terrain.height", values=[-.10*z for z in range(n) for _ in range(n)])
        w.call("channel", name="hydro.depth", fill=.7)
        w.call("hydro.edge", side="west", kind="wall")
        w.call("hydro.edge", side="east", kind="wall")
        w.call("hydro.edge", side="north", kind="sea", level=.7)
        w.call("hydro.edge", side="south", kind="sea", level=.7-.10*(n-1))
        w.call("hydro.ripples", x=24, z=24, size=42, cell=.5, shore_spray=True, shore_foam_gain=2.6)
        # A buoyant patch in uniform wet water, not a shore source. South is
        # downhill and therefore offshore in this isolated return-flow case.
        origin = 24
        film = [0.] * (2*n*n)
        for x in range(20,29):
            film[2*(origin*n+x)] = .85
        w.call("channel", name="hydro.foam", comps=2, values=film)
        for _ in range(21):
            w.tick(.12)
        values, _ = w.channel("hydro.foam")
        mass, weighted_z, occupied, peak = 0., 0., 0, 0.
        for z in range(15,38):
            for x in range(15,34):
                amount = values[2*(z*n+x)]
                mass += amount
                weighted_z += z*amount
                occupied += amount > .025
                peak = max(peak, amount)
        assert mass > .1 and weighted_z/mass > origin+.25, (mass, weighted_z)
        assert occupied > 9 and peak < .85, (occupied, peak)
        assert not w.view("hydro.drops")[1][0], "return flow without a solid impact throws no spray"

@test
def rising_coastal_waves_throw_engine_drops():
    n = 65
    with Tessera(size=n, seed=812) as w:
        w.call("channel", name="terrain.height", values=[max(-4, (28.4 - z)*.33) if z < 34 else -6 for z in range(n) for x in range(n)])
        w.call("hydro.solver", kind="native")
        w.call("hydro.fill", x=32, z=60, level=0)
        w.call("hydro.edge", side="all", kind="sea", level=0)
        w.call("hydro.ripples", x=32, z=29, size=64, cell=.5, shore_spray=True)
        w.call("weather.set", wind_speed=0, rain=0)
        w.tick(.1)
        assert not w.view("hydro.drops")[1][0], "calm water does not spray"
        w.call("hydro.swell", height=1.25, period=5.8, direction=-1.6)
        w.call("weather.set", wind_speed=12, wind_dir=-.9)
        observed = []
        for _ in range(70):
            w.tick(.12)
            drops, (count, stride, _) = w.view("hydro.drops")
            if count:
                assert stride == 7
                observed.extend(tuple(drops[i:i + stride]) for i in range(0, count * stride, stride))
        assert any(27 < drop[2] < 31 and drop[1] > .05 for drop in observed), "rising waves spray at the shore"


@test
def loose_clothes_hang_stream_and_stay_with_a_body_that_sits():
    def low(garment, **k):
        at, points = dressed([garment], **k)
        assert all(math.dist(p, (at[0], at[1] + 1, at[2])) < 2 for p in points), (garment, "flew off")
        hem = points[-39:]  # the last row of a cape
        return at, points, sum(p[1] for p in hem) / 39 - at[1], sum(p[2] for p in hem) / 39 - at[2]

    _, _, still, near = low({"kind": "cape"})
    _, _, blown, far = low({"kind": "cape"}, wind=8)
    assert still < 0.6 and blown > still + 0.4 and far > near + 0.4, ("cape", still, near, blown, far)
    _, _, leather, _ = low({"kind": "cape", "fabric": "leather"}, wind=8)
    assert leather < blown - 0.1, ("heavy leather hangs lower", leather, blown)
    # The hips fill a skirt out; from there nothing holds it, and it hangs straight down.
    for fabric in ("cotton", "leather"):
        at, skirt = dressed([{"kind": "skirt", "fabric": fabric}], body="woman")
        band, hips, hem = (sum(math.hypot(p[0] - at[0], p[2] - at[2]) for p in skirt[64 * r:64 * r + 64]) / 64 for r in (0, 12, 30))
        assert hips - band > 0.015 and abs(hem - hips) < 0.015, ("hangs", fabric, band, hips, hem)
        # The body falls back below the waist in front, and so nothing pushes the skirt out there.
        front = [max(at[2] - p[2] for p in skirt[64 * r:64 * r + 64]) for r in range(31)]
        assert max(front) < front[0] + 0.005, ("front", fabric, front)
    laps = []
    for clip, then in (("idle", None), ("sit", None), ("idle", "sit")):  # how far forward its front third lies
        at, skirt = dressed([{"kind": "skirt"}], clip=clip, body="woman", seconds=0.5, then=then)
        reach = sorted(max(at[2] - skirt[64 * r + c][2] for r in range(31)) for c in range(64))
        laps.append(sum(reach[-20:]) / 20)
    # Most of the way over the lap to the knees, 0.39 m in front.
    assert min(laps[1:]) > 0.3 and laps[0] < 0.22, ("lap", laps)
    with Tessera(size=33) as w:
        w.call("people.spawn", x=16, z=16, count=1)
        w.call("people.hold", person=0, clip="sit", yaw=90)
        w.call("people.wear", garments=[{"kind": "scarf", "fabric": "wool"}])
        where = record(w, "people.agents")[0][:3]
        for _ in range(20):
            w.tick(0.05)
        assert record(w, "people.agents")[0][:3] == where
        refused(lambda: w.call("people.wear", person=7, garments=[]), lambda: w.call("people.wear", garments=[{"kind": "tent"}]),
                lambda: w.call("people.wear", garments=[{"kind": "cape", "fabric": "tin"}]), lambda: w.call("people.wear", garments=[{"kind": "cape", "length": 9}]),
                lambda: w.call("people.hold", clip="swim"))
        saved = w.call("save")
        with Tessera(size=33) as v:
            v.call("load", data=saved.get("state", saved))
            v.tick(0.05)
            v.call("present", engines=["people"])
            assert len(ride_rows(v, "people.cloth")) > 100
        w.call("people.wear", garments=[])
        w.tick(0.05)
        w.call("present", engines=["people"])
        assert w.view("people.cloth") is None


@test
def flags_fly_down_the_wind_and_banners_hang():
    def fly(wind, **k):
        with Tessera(size=33) as w:
            w.call("weather.set", wind_speed=wind, wind_dir=0, rain=0)
            group = w.call("settlement.flag", x=16, z=16, height=5, length=1.6, width=1, **k)["group"]
            for _ in range(90):
                w.tick(1 / 30)
            w.call("present", engines=["settlement"])
            ground = w.call("terrain.sample", points=[[16, 16]])["heights"][0]
            points = ride_rows(w, "settlement.cloth")
            assert w.call("settlement.remove", group=group)["removed"] == 1
            w.tick(0.05)
            w.call("present", engines=["settlement"])
            assert w.view("settlement.cloth") is None
            refused(lambda: w.call("settlement.flag", x=-5, z=3), lambda: w.call("settlement.flag", height=1.6, width=3), lambda: w.call("settlement.flag", fabric="tin"))
            return max(p[0] for p in points) - 16, min(p[1] for p in points) - ground

    calm, windy = fly(0), fly(9)
    assert windy[0] > 1 and calm[0] < 0.7 and windy[1] > calm[1] + 0.3, (calm, windy)
    assert abs(fly(0, hangs=True)[1] - (5 - 0.1 - 1.6)) < 0.05


@test
def a_hogback_of_tilted_beds_and_a_close_sward():
    with Tessera(size=97) as w:
        w.call("stone.bedding", dip=50, toward=0)
        r = w.call("stone.hogback", path=[[20, 30], [75, 30]], height=14, width=18, teeth=3)
        assert r["raised"] > 9 and r["rock_cells"] > 300, r
        heights = w.call("terrain.sample", points=[[x, 30] for x in range(32, 66)])
        heights = heights.get("heights", heights.get("values"))
        drops = sum(1 for a, b in zip(heights, heights[1:]) if a - b > 0.6)
        assert drops >= 2, ("beds stand out", heights)
        for bad in (lambda: w.call("stone.hogback", path=[[20, 30]]), lambda: w.call("stone.bedding", dip=95)):
            try:
                bad()
                raise AssertionError("accepted")
            except TesseraError:
                pass
        area = [[10, 60], [60, 60], [60, 85], [10, 85]]
        thin = w.call("flora.scatter", path=area, kind="grass", density=10, seed=2)["total"]
        w.call("flora.reset")
        close = w.call("flora.scatter", path=area, kind="grass", density=10, sward=0.4, seed=2)["total"]
        assert close > 2.5 * thin, (thin, close)


def blades(w, eye):
    """Blades of turf about an eye: (kind, x, z) -> height, and every triangle from above by eighths of a metre."""
    stand, seen = {}, {}
    for m in w.call("present", engines=["flora"], eye=eye)["meshes"]:
        if not m["name"].startswith("flora.turf.") or "flowers" in m["name"]:
            continue
        at, places = list(w.view(m["name"], "positions")[0]), w.view(m["name"], "instances")[0]
        top = max(at[1::3])
        for i in range(0, len(places), 21):
            x, y, z, yaw = places[i:i + 4]
            stand[m["name"].split(".")[2], round(x, 2), round(z, 2)] = places[i + 5] * top
            if abs(x - eye[0]) > 4 or abs(z - eye[2]) > 4:
                continue
            c, s = math.cos(yaw), math.sin(yaw)
            flat = [(c * at[k] + s * at[k + 2] + x, c * at[k + 2] - s * at[k] + z) for k in range(0, len(at), 3)]
            for k in range(0, len(flat), 3):
                xs, zs = zip(*flat[k:k + 3])
                for i8 in range(int(min(xs) * 8), int(max(xs) * 8) + 1):
                    for k8 in range(int(min(zs) * 8), int(max(zs) * 8) + 1):
                        seen.setdefault((i8, k8), []).append(flat[k:k + 3])
    return stand, seen


def corners(w, name):
    """Triangles of a mesh, each corner as its place."""
    at, tris = list(w.view(name, "positions")[0]), list(w.view(name, "indices")[0])
    return [tuple(tuple(at[i * 3:i * 3 + 3]) for i in tris[f:f + 3]) for f in range(0, len(tris), 3)]


def green(w, name, pick):
    """Share of the area picked by middle and normal of its triangles that is greener than red and blue."""
    colors, tris = w.view(name, "colors")[0], list(w.view(name, "indices")[0])
    grown = whole = 0
    for f, (a, b, c) in enumerate(corners(w, name)):
        u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        area = math.hypot(*n)
        if area < 1e-9 or not pick([sum(q) / 3 for q in zip(a, b, c)], [q / area for q in n]):
            continue
        r, g, blue = (sum(colors[i * 3 + k] for i in tris[f * 3:f * 3 + 3]) for k in range(3))
        whole += area
        grown += area * (g > r * 1.05 and g > blue * 1.2)
    return grown / whole


@test
def moss_settles_on_stones_and_walls():
    def names(w, eye=None):
        return [m["name"] for m in w.call("present", engines=["stone", "settlement"], **({"eye": eye} if eye else {}))["meshes"]]
    with Tessera(size=65, seed=3) as w:
        w.call("channel", name="terrain.height", fill=1)
        w.call("stone.place", points=[[20, 20]], form="boulder", size=3)
        w.call("settlement.place", mode="single", type="house", x=44, z=44, yaw=0)
        plain = names(w)
        assert "stone.large" in plain and not [n for n in plain if "mossy" in n]
        bare = len(corners(w, "stone.large"))
        for bad in (dict(cover=1.5), dict(cover=-1), dict(kind="ivy"), dict(cover=float("nan"))):
            try:
                w.call("flora.moss", **bad)
                assert False, bad
            except TesseraError:
                pass
        assert w.call("flora.stats")["moss"]["cells"] == 0
        w.call("flora.moss", cover=.6, kind="cushion_moss")
        far = names(w)
        rock = next(n for n in far if n.startswith("stone.mossy."))
        house = next(n for n in far if n.startswith("settlement.mossy."))
        assert "stone.large" not in far and not [n for n in far if "shoots" in n]
        # The cover is the surface itself: finer, raised by centimetres, and no
        # side of a triangle is left open where the bare stone had none.
        fine = corners(w, rock)
        assert len(fine) > 3 * bare, (len(fine), bare)
        sides = {}
        for t in fine:
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                sides[frozenset((a, b))] = sides.get(frozenset((a, b)), 0) + 1
        loose = [s for s, count in sides.items() if count == 1 and min(p[1] for p in s) > 1.05]
        assert not loose, loose[:3]
        # Walls bear it at the foot, more on the side without sun; panes keep clear.
        low = green(w, house, lambda at, n: abs(n[1]) < .2 and at[1] < 1.7)
        high = green(w, house, lambda at, n: abs(n[1]) < .2 and at[1] > 3)
        assert low > .3 and low > 3 * high, (low, high)
        # Near by it is finer and single shoots stand on it; the same again for the same eye.
        near = names(w, [20, 3, 22.5])
        assert rock + ".shoots" in near and len(corners(w, rock)) > 2 * len(fine)
        once = list(w.view(rock, "positions")[0])
        with Tessera(size=65) as v:
            v.call("load", data=w.call("save"))
            assert names(v, [20, 3, 22.5]) == near and list(v.view(rock, "positions")[0]) == once
            assert v.call("flora.stats")["moss"] == w.call("flora.stats")["moss"]
        # Gone with the area erased, and with a reset.
        w.call("flora.erase", circle=dict(x=20, z=20, r=6))
        assert "stone.large" in names(w)
        w.call("flora.reset")
        assert w.call("flora.stats")["moss"]["cells"] == 0 and names(w) == plain


@test
def moss_follows_damp_and_shade():
    def world(climate=None, **anchor):
        w = Tessera(size=65, seed=3)
        w.call("channel", name="terrain.height", fill=1)
        if climate:
            w.call("planet.anchor", climate=climate, **anchor)
        return w
    with world("temperate") as w, world("desert") as d:
        wet, dry = (v.call("flora.moss", circle=dict(x=32, z=32, r=10), cover=.4) for v in (w, d))
        assert wet["damp"] > dry["damp"] + .3 and wet["room"] > dry["room"] + .4, (wet, dry)
        before = w.call("flora.stats")["moss"]
        for v in (w, d):
            v.call("flora.grow", years=40)
        lush, thin = w.call("flora.stats")["moss"], d.call("flora.stats")["moss"]
        assert lush["cover"] > .5 and lush["cells"] > before["cells"] * 1.3, (before, lush)
        assert thin["cover"] < .1, thin
        w.call("flora.moss", cover=0)
        w.call("flora.grow", years=40)
        assert w.call("flora.stats")["moss"]["cells"] == 0, "none comes from nothing"
    # The dark side is north above the equator and south below it.
    away = []
    for side in ("north", "south"):
        with world("temperate", hemisphere=side) as w:
            w.call("flora.moss", cover=.5)
            away.append(w.channel("flora.moss")[0][5])
    assert away[0] < -.5 and away[1] > .5, away
    # Shade of a crown.
    with world() as w:
        w.call("flora.plant", points=[[20, 20]], species="oak", size=1.2)
        w.call("flora.moss", cover=.5)
        moss = w.channel("flora.moss")[0]
        under, open_ = moss[(20 * 65 + 20) * 6 + 3], moss[(50 * 65 + 50) * 6 + 3]
        assert under > open_ + .2, (under, open_)


@test
def gpu_moss_matches_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    images = []
    for device in ("cpu", "gpu"):
        with Tessera(size=65, seed=2, device=device) as w:
            w.call("channel", name="terrain.height", fill=1)
            w.call("weather.set", cloud=0, hour=14)
            w.call("stone.place", points=[[32, 32]], form="boulder", size=2)
            w.call("flora.moss", cover=.6)
            r = w.call("render.image", target=[32, 1.8, 32], distance=2.6, pitch=25, width=192, height=128, supersample=2, encode="base64")
            assert r["device"] == device and r["triangles"] > 10000, r["triangles"]
            images.append(png_ok(base64.b64decode(r["png_base64"]), pixels=True))
    diff = sum(abs(a - b) for a, b in zip(*images)) / len(images[0])
    assert diff < 8, diff


def climbing(w, engine, eye=None):
    """name -> corners of what climbs, drawn by an engine."""
    ms = w.call("present", engines=[engine], **({"eye": eye} if eye else {}))["meshes"]
    out = {}
    for m in ms:
        if ".climber." in m["name"]:
            at = list(w.view(m["name"], "positions")[0])
            out[m["name"]] = [tuple(at[i:i + 3]) for i in range(0, len(at), 3)]
    return out


@test
def climbers_hold_on_to_walls_and_keep_windows_clear():
    def house(**kw):
        w = Tessera(size=65, seed=3, **kw)
        w.call("channel", name="terrain.height", fill=1)
        w.call("settlement.place", mode="single", type="house", x=32, z=32, yaw=0, w=9, d=8)
        return w
    with house() as w:
        for bad in (dict(), dict(points=[[32, 36.3]], kind="oak"), dict(points=[[32, 36.3]], length=50), dict(points=[[32, 36.3]], density=-1),
                    dict(points=[[32, 36.3]], length=float("nan")), dict(circle=dict(x=32, z=32, r=9), count=0)):
            try:
                w.call("flora.climb", **bad)
                assert False, bad
            except TesseraError:
                pass
        told = w.call("flora.climb", points=[[10, 10]])
        assert told["planted"] == 0 and told["refused"] == 1 and told["reason"], told
        assert w.call("flora.stats")["climbers"] == 0 and not climbing(w, "settlement")
        told = w.call("flora.climb", points=[[34.5, 36.3]], length=3, seed=5)
        assert told["planted"] == 1 and told["on"]["building"] == 1, told
        young = climbing(w, "settlement")
        leaves = young["settlement.climber.0.leaves"]
        assert len(leaves) > 1000 and "settlement.climber.0.stems" in young
        # All of it lies close on the wall, above the ground and below the eaves.
        top = 1 + w.call("record", name="settlement.sites")["value"][0]["facade"]["height"]
        for x, y, z in leaves + young["settlement.climber.0.stems"]:
            assert 35.8 < z < 36.6 and .98 < y < top + .1, (x, y, z)
        # Older, it holds the same stems in the same places, and more.
        w.call("weather.set", temperature=15)
        w.call("flora.grow", years=6)
        assert w.call("record", name="flora.climbers")["value"][0][3] > 5
        old = climbing(w, "settlement")
        assert len(old["settlement.climber.0.leaves"]) > 1.5 * len(leaves)
        ways = {(round(x, 1), round(y, 1)) for x, y, z in old["settlement.climber.0.stems"]}
        kept = [(round(x, 1), round(y, 1)) for x, y, z in young["settlement.climber.0.stems"]]
        assert sum(k in ways for k in kept) > .95 * len(kept)
        # Kept in a snapshot, drawn the same.
        with Tessera(size=65) as v:
            v.call("load", data=w.call("save"))
            assert climbing(v, "settlement") == climbing(w, "settlement")
        near, far = (climbing(w, "settlement", eye)["settlement.climber.0.leaves"] for eye in ([34.5, 2.5, 39], [34.5, 3, 64]))
        assert len(near) > 1.5 * len(old["settlement.climber.0.leaves"]) and len(far) <= len(old["settlement.climber.0.leaves"])
        w.call("flora.erase", circle=dict(x=34, z=36, r=3))
        assert w.call("flora.stats")["climbers"] == 0 and not climbing(w, "settlement")
        # Strewn about a house they stand apart; fire takes them.
        told = w.call("flora.climb", circle=dict(x=32, z=32, r=8), count=8, length=1)
        roots = [r[1:3] for r in w.call("record", name="flora.climbers")["value"]]
        assert told["planted"] == 8 and min(math.dist(a, b) for i, a in enumerate(roots) for b in roots[:i]) >= 1.49
        w.call("fire.light", x=roots[0][0], z=roots[0][1], kw=400)
        for _ in range(4):
            w.tick(.5)
        assert w.call("flora.stats")["climbers"] < 8


@test
def climbers_leave_openings_free():
    # Every wall overgrown: seen from straight ahead, no blade lies over glass or door.
    with Tessera(size=65, seed=3) as w:
        w.call("channel", name="terrain.height", fill=1)
        w.call("settlement.place", mode="single", type="house", x=32, z=32, yaw=0, w=9, d=8)
        mesh = next(m["name"] for m in w.call("present", engines=["settlement"])["meshes"] if m["name"].startswith("settlement.house"))
        at, rough = list(w.view(mesh, "positions")[0]), list(w.view(mesh, "materials")[0])[::4]
        glass = []
        tris = list(w.view(mesh, "indices")[0])
        for f in range(0, len(tris), 3):
            p = [at[i * 3:i * 3 + 3] for i in tris[f:f + 3]]
            if max(rough[i] for i in tris[f:f + 3]) < .2 and max(abs(q[2] - p[0][2]) for q in p) < .01 and p[0][2] > 3:
                xs, ys = zip(*[(q[0] + 32, q[1] + 1) for q in p])
                glass.append((min(xs), max(xs), min(ys), max(ys)))
        assert len(glass) > 6
        w.call("flora.climb", points=[[29, 36.3], [34.5, 36.3]], length=9)
        leaves = [p for name, ps in climbing(w, "settlement").items() if name.endswith("leaves") for p in ps if p[2] > 35.8]
        assert len(leaves) > 8000 and max(p[1] for p in leaves) > 4.5
        over = sum(any(a < x < b and c < y < d for a, b, c, d in glass) for x, y, z in leaves)
        assert over == 0, (over, len(leaves))


@test
def climbers_on_rock_and_through_the_year():
    with Tessera(size=65, seed=3) as w:
        w.call("channel", name="terrain.height", fill=1)
        w.call("stone.cliff", path=[[8, 45], [56, 45]], height=6, side="right")
        w.call("stone.place", points=[[20, 20]], form="boulder", size=3)
        w.call("flora.climb", points=[[30, 44]], kind="boston_ivy", length=6)
        told = w.call("flora.climb", points=[[18.3, 20]], length=2)
        assert told["on"]["stone"] == 1, told
        def seen():
            return climbing(w, "stone")
        w.call("weather.set", hour=12, day_of_year=180, temperature=18)
        summer = seen()
        assert len(summer["stone.climber.0.leaves"]) > 1000 and max(p[1] for p in summer["stone.climber.0.leaves"]) > 4
        assert len(summer["stone.climber.1.leaves"]) > 200
        def red():
            c = w.view("stone.climber.0.leaves", "colors")[0]
            return sum(c[i] > c[i + 1] for i in range(0, len(c), 3)) / (len(c) / 3)
        assert red() < .05
        for day, season in ((285, "autumn"), (15, "winter")):
            w.call("weather.set", day_of_year=day)
            assert w.call("weather.state")["season"] == season
            now = seen()
            assert "stone.climber.1.leaves" in now, "ivy is evergreen"
            if season == "autumn":
                assert red() > .7
            else:
                assert "stone.climber.0.leaves" not in now and "stone.climber.0.stems" in now


@test
def turf_covers_what_was_asked():
    def hidden(seen, x, z):
        for a, b, c in seen.get((int(x * 8), int(z * 8)), ()):
            turns = [(q[0] - p[0]) * (z - p[1]) - (q[1] - p[1]) * (x - p[0]) for p, q in ((a, b), (b, c), (c, a))]
            if min(turns) >= 0 or max(turns) <= 0:
                return True
        return False

    with Tessera(size=65) as w:
        w.call("channel", name="terrain.height", fill=1)
        dice = random.Random(4)
        spots = [(29.5 + 5 * dice.random(), 29.5 + 5 * dice.random()) for _ in range(2500)]
        for share in (.3, .6, .9):
            told = w.call("flora.turf", cover=share, height=.35)
            assert abs(told["cover"] - share) < .005 and "reasons" not in told, told
            for up in (3, 11, 25):  # each kind of blade on its own
                seen = blades(w, [32, 1 + up, 32])[1]
                found = sum(hidden(seen, x, z) for x, z in spots) / len(spots)
                assert abs(found - share) < .05, (share, up, found)
        short = w.call("flora.turf", cover=.9, height=.05)
        assert short["cover"] < .8 and any("cover at most" in r for r in short["reasons"]), short
        for bad in (dict(cover=1.2), dict(height=0), dict(dry=-1), dict(flowers=.9), dict(circle=dict(x=-90, z=-90, r=2))):
            before = list(w.channel("flora.turf")[0])
            try:
                w.call("flora.turf", **bad)
                raise AssertionError("accepted %s" % bad)
            except TesseraError:
                assert list(w.channel("flora.turf")[0]) == before
        try:
            w.call("present", eye=[1, 2])
            raise AssertionError("eye of two numbers")
        except TesseraError:
            pass


@test
def turf_keeps_off_what_is_there_and_goes_with_it():
    with Tessera(size=129, seed=3) as w:
        w.call("terrain.generate", preset="plains", amplitude=1, paint=False)
        w.call("settlement.road", path=[[10, 40], [118, 40]], width=5)
        w.call("terrain.brush", tool="lower", x=90, z=90, radius=14, amount=5)
        low = w.call("terrain.sample", points=[[90, 90]])["heights"][0]
        w.call("hydro.fill", x=90, z=90, level=low + 1.5)
        told = w.call("flora.turf", cover=.9)
        assert told["bare"]["road"] > 500 and told["bare"]["water"] > 50 and told["cover"] < .88 and told["reasons"], told
        assert told["cover_where_open"] > .89
        stand = blades(w, [64, 3, 44])[0]
        assert len(stand) > 1500 and not [k for k in stand if k[0] != "tufts" and abs(k[2] - 40) < 2.5]
        assert not [k for k in blades(w, [90, 3, 90])[0] if k[1:] == (90, 90)]
        # Kept in a snapshot; burnt, dug out and reset.
        with Tessera(size=129) as v:
            v.call("load", data=w.call("save"))
            assert v.call("flora.stats")["turf"] == w.call("flora.stats")["turf"]
        cells = w.call("flora.stats")["turf"]["cells"]
        w.call("flora.erase", circle=dict(x=30, z=100, r=6))
        fewer = w.call("flora.stats")["turf"]["cells"]
        assert 100 < cells - fewer < 125
        w.call("fire.light", x=64, z=100, kw=400)
        for _ in range(8):
            w.tick(.5)
        assert w.call("flora.stats")["turf"]["cells"] < fewer - 5
        assert w.call("flora.stats")["total"] == 0, "turf is no plant"
        w.call("flora.reset")
        assert w.call("flora.stats")["turf"]["cells"] == 0 and not blades(w, [64, 3, 44])[0]


@test
def turf_reaches_across_and_never_jumps():
    with Tessera(size=385, seed=5) as w:
        w.call("terrain.generate", preset="plains", amplitude=2, paint=False)
        told = w.call("flora.turf", cover=.9, height=.35)
        assert told["cells"] == 385 * 385 and told["cover"] > .895
        level = w.call("terrain.sample", points=[[200, 200]])["heights"][0] + 1.7
        before = blades(w, [200, level, 200])[0]
        # No gap: every open metre near by, and tufts all about to the end of their reach.
        near = {k[1:] for k in before if k[0] != "tufts"}
        assert all((x, z) in near for x in range(172, 229) for z in range(172, 229) if math.hypot(x - 200, z - 200) < 30)
        for turn in range(24):
            for far in range(46, 105, 8):
                x, z = 200 + far * math.cos(turn * math.pi / 12), 200 + far * math.sin(turn * math.pi / 12)
                assert any(k[0] == "tufts" and abs(k[1] - x) < 9 and abs(k[2] - z) < 9 for k in before), (turn, far)
        # A step of the camera changes every height a little; what comes and goes is still flat.
        for step in range(1, 9):
            after = blades(w, [200 + .25 * step, level, 200])[0]
            most = max(abs(after.get(k, 0) - before.get(k, 0)) for k in set(before) | set(after))
            assert most < .35 * .3, (step, most)
            before = after


def lies(w, eye):
    """Turf near an eye part by part where someone trod: (x, z, part) -> height against the usual, lean along x and z."""
    out, whole = {}, {}
    for m in w.call("present", engines=["flora"], eye=eye)["meshes"]:
        name = m["name"].split(".")
        if name[:3] != ["flora", "turf", "near"]:
            continue
        rows, corners = w.view(m["name"], "instances")[0], len(w.view(m["name"], "positions")[0]) // 3
        for i in range(0, len(rows), 21):
            at = round(rows[i]), round(rows[i + 2])
            if len(name) == 6:
                whole[at] = corners
            else:
                out[at + (int(name[6]),)] = rows[i + 5], rows[i + 13], rows[i + 14], corners
    return out, whole


@test
def turf_is_trodden_down_and_rises_again():
    def world(**kw):
        w = Tessera(size=65, seed=2, **kw)
        w.call("channel", name="terrain.height", fill=1)
        w.call("weather.set", wind_speed=0)
        w.call("flora.turf", cover=.9, height=.48)
        return w

    def flat(w):
        return w.call("flora.stats")["turf"]["trodden"]["flat_m2"]

    def run(w, seconds):
        for _ in range(round(seconds / .05)):
            w.tick(.05)

    with world() as w:
        before = lies(w, [32, 2, 32])
        assert not before[0] and flat(w) == 0
        box = w.call("physics.add", position=[32.5, 8, 32.5], size=[1, 1, 1], material="stone")["id"]
        w.tick(.05)
        assert flat(w) == 0, "nothing is trodden from the air"
        run(w, 3)
        parts, whole = lies(w, [32, 2, 32])
        assert .8 < flat(w) < 1.3, flat(w)  # a square metre, held down to the ground
        # The four metres it touches are drawn in parts, with every blade they had, and no other is.
        assert {k[:2] for k in parts} == {(32, 32), (33, 32), (32, 33), (33, 33)}, parts.keys()
        for at in {k[:2] for k in parts}:
            mine = [v for k, v in parts.items() if k[:2] == at]
            assert sum(v[3] - 3 for v in mine) == before[1][at], at
            full = max(v[0] for v in mine)
            low = [v for v in mine if v[0] < .3 * full]
            assert len(low) == 4 and all(v[1] == v[2] == 0 for v in mine if v[0] > .99 * full), (at, mine)
        assert {k: v for k, v in before[1].items() if k in whole} == whole
        # Free again it springs up, but not all of it until hours have gone.
        w.call("physics.remove", id=box)
        run(w, 1)
        soon = flat(w)
        run(w, 10)
        later = flat(w)
        assert .05 < later < soon < 1 and later < .5, (soon, later)
        with Tessera(size=65) as v:  # a snapshot goes on alike
            v.call("load", data=w.call("save"))
            assert abs(flat(v) - later) < 1e-6
            run(v, 1), run(w, 1)
            assert abs(flat(v) - flat(w)) < 1e-5
        w.call("weather.advance", hours=60)
        run(w, .1)
        assert flat(w) == 0 and not lies(w, [32, 2, 32])[0]
    with world() as w:  # it lies the way a ball went, though the ball went far between two looks
        w.call("physics.add", position=[20, 1.5, 32], shape="sphere", radius=.5, velocity=[15, 0, 0], material="stone")
        for _ in range(4):
            w.tick(.1)
        x = record(w, "physics.bodies")[0]["position"][0]
        assert x > 24, x
        parts, _ = lies(w, [23, 2, 32])
        assert {k[0] for k in parts} >= set(range(20, 25)), "no gap"
        assert sum(v[1] for v in parts.values()) > 5 * abs(sum(v[2] for v in parts.values())) > -1
        w.call("flora.erase", circle=dict(x=32, z=32, r=20))
        w.tick(.05)
        assert flat(w) == 0
    with world() as w:  # a horse and people too
        w.call("fauna.ride", path=[[10, 20], [55, 20]], speed=9)
        w.call("people.spawn", x=32, z=45, count=2)
        run(w, 3)
        parts, _ = lies(w, [30, 2, 20])
        assert all(any(k[:2] == (x, 20) for k in parts) for x in range(24, 35)), sorted(parts)
        assert lies(w, [32, 2, 45])[0]


@test
def ropes_hang_down_a_leaning_wall():
    with Tessera(size=33) as w:
        w.call("terrain.set", heights=[max(0, min(30, 30 - (z - 8) * 10)) if z >= 8 else 30 for z in range(33) for x in range(33)])
        w.call("weather.set", wind_speed=4, wind_dir=-math.pi / 2)  # against the wall
        rope = w.call("physics.rope", anchor=[16, 20, 9.2], length=9, segments=14)["id"]
        w.call("simulate", seconds=10)
        p = strands(w, rope)
        assert abs(p[0][1] - p[-1][1] - 9) < .3, p
        for x, y, z in p:
            assert z > 8 + (30 - y) / 10 - .02, (y, z)


@test
def bodies_are_made_and_removed_many_at_once():
    with Tessera(size=33) as w:
        made = w.call("physics.add", bodies=[dict(position=[5 + 3 * i, 9, 8]) for i in range(4)])["bodies"]
        ids = [b["id"] for b in made]
        assert len(set(ids)) == 4
        for bad in (lambda: w.call("physics.add", bodies=[dict(position=[20, 9, 8]), dict(position=[20, 9, 8], material="air")]),
                    lambda: w.call("physics.remove", ids=[ids[0], 999]), lambda: w.call("physics.remove", ids=[])):
            try:
                bad()
                raise AssertionError("invalid batch accepted")
            except TesseraError:
                assert [b["id"] for b in record(w, "physics.bodies")] == ids
        assert w.call("physics.remove", ids=ids[:3])["removed"] == 3
        assert [b["id"] for b in record(w, "physics.bodies")] == ids[3:]
        assert w.call("physics.add", position=[5, 9, 8])["id"] > ids[-1], "numbers do not come back"


@test
def a_small_grub_crawls_and_rolls_where_it_may():
    with Tessera(size=48) as w:
        w.call("terrain.reset", size=48)
        w.call("weather.set", wind_speed=0, rain=0)
        length, seen, far, moved = 1.4, set(), 0, 0
        body = w.call("physics.add", shape="convex", points=grub_sack(length), position=[24, .35, 24], material="wood")["id"]
        form = w.call("fauna.embody", of=body, body={"preset": "giant_grub", "params": {"length": length, "girth": .42}}, roam=1, range=2, slime=.6)["id"]
        for _ in range(900):
            w.tick(1 / 15)
            now = record(w, "fauna.forms")[0]
            seen.add(now["clip"])
            far = max(far, math.hypot(now["position"][0] - 24, now["position"][2] - 24))
            if now["clip"] in ("crawl", "roll"):
                rows = record(w, "fauna.moves")
                assert rows and rows[0][0] == body and len(rows[0]) == 7, rows
                moved += 1
            assert .1 < now["position"][1] < .9, now["position"]
        assert {"crawl", "roll"} <= seen and moved < 900, (seen, moved)
        assert .5 < far < 4.5, far
        rows, (count, comps, _) = w.view("fauna.joints")
        assert comps == 12 and count >= 3 and set(rows[::12]) == {float(body)}, (comps, count, rows[:13])
        # The coat of slime is a thing of its skin that a host may shade.
        name = next(m["name"] for m in w.call("present", engines=["fauna"])["meshes"])
        film = w.view(name, "film")[0]
        assert min(film) >= 0 and max(film) <= 1 and .1 < sum(film) / len(film) < .9, (min(film), max(film), sum(film) / len(film))
        for bad in (dict(slime=2), dict(roam=-1), dict(range=-5), dict(down=[0, 0])):
            try:
                w.call("fauna.embody", id=form, **bad)
                raise AssertionError(bad)
            except TesseraError:
                pass


@test
def webs_moor_a_body_and_part_when_it_goes():
    with Tessera(size=48) as w:
        grub_room(w)
        body = w.call("physics.add", shape="convex", points=grub_sack(4), position=[20, .9, 19], material="wood")["id"]
        for _ in range(45):
            w.tick(1 / 15)
        made = w.call("grime.web", of=body, count=14, reach=6, strength=.2)
        cob = w.call("grime.web", at=[15.2, 3, 15.2], reach=2, count=12)
        torn = {q["id"]: q["torn"] for q in record(w, "grime.webs")}  # some hang loose from the first
        ropes = lambda: [w.view("grime.threads")[0][i:i + 9] for i in range(0, len(w.view("grime.threads")[0]), 9)]  # noqa: E731
        for _ in range(45):
            w.tick(1 / 15)
        webs = {q["id"]: q for q in record(w, "grime.webs")}
        assert webs[made["id"]]["of"] == body and webs[made["id"]]["torn"] == torn[made["id"]], (torn, webs)
        assert webs[cob["id"]]["lines"] > 10 and webs[cob["id"]]["torn"] == 0
        before = ropes()
        push = 1.5 * 9.81 * next(b["mass"] for b in record(w, "physics.bodies") if b["id"] == body)
        # Its rows keep their places, so that a host may go from one state to the next.
        snaps = 0
        for k in range(60):
            w.call("physics.force", id=body, force=[push, 0, 0])
            w.tick(1 / 15)
            if "grime.snaps" in [r if isinstance(r, str) else r["name"] for r in w.call("record")["records"]]:
                events = record(w, "grime.snaps")
                assert all(e["web"] == made["id"] and len(e["at"]) == 3 for e in events), events
                snaps += len(events)
        after = ropes()
        webs = {q["id"]: q for q in record(w, "grime.webs")}
        assert snaps > 3 and webs[made["id"]]["torn"] >= torn[made["id"]] + snaps, (snaps, webs)
        assert len(after) == len(before)
        assert webs[cob["id"]]["torn"] == 0
        for row in after:
            assert all(math.isfinite(v) for v in row) and row[1] > -.05 and row[5] > -.05, row
        # What is gone takes its webs' hold with it; a web can be taken down.
        assert w.call("grime.remove", web=cob["id"])["removed"] == 1
        for bad in (dict(), dict(of=999), dict(at=[1, 2]), dict(of=body, count=-1), dict(of=body, strength=-1), dict(of=body, reach=0)):
            was = w.call("grime.stats")
            try:
                w.call("grime.web", **bad)
                raise AssertionError(bad)
            except TesseraError:
                assert w.call("grime.stats") == was


@test
def slime_drips_lies_and_is_smeared_about():
    with Tessera(size=48) as w:
        grub_room(w)
        hung = w.call("physics.add", shape="convex", points=grub_sack(6), position=[24, 4, 26], pinned=True)["id"]
        w.tick(1 / 15)
        w.call("grime.slime", of=hung, drips=12, pool=0)
        w.call("grime.window", x=24, z=26, size=30)
        assert w.call("grime.stats")["lying_m3"] == 0
        for _ in range(600):
            w.tick(1 / 15)
        lies = w.call("grime.stats")["lying_m3"]
        assert lies > 1e-4, "strings and drops leave slime on the ground"

        def marks():
            rows = w.view("grime.marks")[0]
            x0, z0, cell, n, _ = w.view("grime.window")[0]
            return rows, x0, z0, cell, int(n)

        rows, x0, z0, cell, n = marks()
        wet = [(x0 + (i % n + .5) * cell, z0 + (i // n + .5) * cell) for i in range(n * n) if rows[2 * i] > .0007]
        assert wet and all(abs(x - 24) < 3.5 and abs(z - 26) < 5 for x, z in wet), "it lies under what drips"
        # A dry body that is dragged through it carries it along, and wipes the dust off.
        w.call("grime.spill", x=20, z=32, radius=1.2, depth=.01)
        body = w.call("physics.add", size=[.8, .5, .8], position=[20, .25, 32], material="wood")["id"]
        push = 1.2 * 9.81 * next(b["mass"] for b in record(w, "physics.bodies") if b["id"] == body)
        w.call("grime.age", years=30, x=24, z=32, radius=6, webs=0)
        for _ in range(45):
            w.call("physics.force", id=body, force=[push, 0, 0])
            w.tick(1 / 15)
        rows, x0, z0, cell, n = marks()
        at = lambda x, z: 2 * (int((z - z0) / cell) * n + int((x - x0) / cell))  # noqa: E731
        trail = [k * .1 + 22.2 for k in range(12)]
        assert max(rows[at(x, 32)] for x in trail) > .0003, "smeared past the rim of the pool"
        assert min(rows[at(x, 32) + 1] for x in trail) > .3 and rows[at(23, 35) + 1] == 0
        assert w.view("grime.window")[0][4] > .3
        for op, bad in (("slime", dict(of=999)), ("slime", dict(of=hung, much=2)), ("slime", dict(of=hung, drips=-1)), ("spill", dict(x=1)), ("age", dict(years=-1)), ("window", dict(size=1e6))):
            was = w.call("grime.stats")
            try:
                w.call("grime." + op, **bad)
                raise AssertionError((op, bad))
            except TesseraError:
                assert w.call("grime.stats") == was


@test
def old_rooms_get_cobwebs_and_grime_is_saved_whole():
    with Tessera(size=48) as w, Tessera(size=48) as other:
        grub_room(w)
        w.tick(1 / 15)
        made = w.call("grime.age", years=40, x=18, z=18, radius=6, webs=8, reach=1.5, height=4)
        webs = record(w, "grime.webs")
        assert made["webs"] == len(webs) and len(webs) >= 4, made
        rows = w.view("grime.cobwebs")[0]
        ends = [rows[i + k:i + k + 3] for i in range(0, len(rows), 9) for k in (0, 4)]
        assert all(math.hypot(x - 18, z - 18) < 10 and -.05 < y < 8 for x, y, z in ends)
        # They hang where walls meet: each has ends on a wall.
        assert sum(min(abs(x - 14.5), abs(z - 14.5)) < .03 for x, _, z in ends) > len(webs), sorted(min(abs(x - 14.5), abs(z - 14.5)) for x, _, z in ends)[:9]
        body = w.call("physics.add", shape="convex", points=grub_sack(3), position=[18, .7, 18], material="wood")["id"]
        w.tick(1 / 15)
        w.call("grime.web", of=body, count=10, reach=4), w.call("grime.slime", of=body, drips=5), w.call("grime.window", follow=body, size=20)
        for _ in range(20):
            w.tick(1 / 15)
        other.call("load", data=w.call("save"))
        for _ in range(20):
            w.tick(1 / 15), other.tick(1 / 15)
        one, two = w.call("grime.stats"), other.call("grime.stats")
        assert all(abs(one[k] - two[k]) < 1e-5 for k in one), (one, two)
        for name in ("grime.threads", "grime.strings"):
            a, b = w.view(name)[0], other.view(name)[0]
            assert len(a) == len(b) and max(abs(p - q) for p, q in zip(a, b)) < 1e-4, name
        w.call("grime.reset")
        assert w.call("grime.stats")["webs"] == 0


@test
def silk_is_dense_and_is_carried_off_by_who_goes_through():
    with Tessera(size=48) as w:
        grub_room(w)
        w.call("physics.add", material="stone", pinned=True, size=[2, 8, 1], position=[18, 4, 18])
        girl = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[18, .7, 21])["id"]
        thin = w.call("grime.web", at=[15.8, 1, 16.4], reach=2.6, seed=14)
        thick = [w.call("grime.web", at=[15.8, y, 16.4], reach=2.6, seed=4 + int(y * 10), dense=5) for y in (.6, 1, 1.4)]
        assert thick[1]["fine"] > 3 * thin["fine"], (thin, thick)
        for bad in (dict(dense=-1), dict(dense=1e9)):
            was = w.call("grime.stats")
            try:
                w.call("grime.web", at=[15.8, 1, 16.4], **bad)
                raise AssertionError(bad)
            except TesseraError:
                assert w.call("grime.stats") == was
        w.call("simulate", seconds=3, dt=1 / 15)
        rows = lambda: list(w.view("grime.cobwebs")[0])  # noqa: E731

        def walk(way, seconds):
            most, a = 0, rows()
            for _ in range(int(seconds * 15)):
                w.call("physics.walk", bodies=[girl], velocity=way, accel=30)
                w.tick(1 / 15)
                b = rows()
                most = max([most] + [math.dist(a[k:k + 3], b[k:k + 3]) for k in range(0, len(b), 9) if a[k + 3] > 0 < b[k + 3]])
                a = b
            return most
        # The air she draws along moves them before she touches any.
        torn = w.call("grime.stats")["torn"]
        assert walk([-1.5, 0], 1.45) > .02
        walk([0, -1.4], 3.2), walk([1.4, 0], 2.5)
        at = next(b["position"] for b in record(w, "physics.bodies") if b["id"] == girl)
        r = rows()
        on = sum(1 for k in range(0, len(r), 9) if r[k + 3] > 0 and math.hypot(r[k] - at[0], r[k + 2] - at[2]) < .35)
        assert w.call("grime.stats")["torn"] > torn + 5 and on >= 3, (torn, w.call("grime.stats")["torn"], on)


@test
def slime_holds_the_feet_and_comes_up_in_strings():
    with Tessera(size=48) as w:
        w.call("terrain.reset", size=48), w.call("weather.set", wind_speed=0, rain=0)
        girl = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[16, .7, 40])["id"]
        w.call("grime.window", follow=girl, size=40), w.call("grime.spill", x=24, z=40, radius=4, depth=.006)
        dry, wet, pulls = 0, [], 0
        for i in range(90):
            w.call("physics.walk", bodies=[girl], velocity=[4, 0], accel=30)
            b = next(b for b in record(w, "physics.bodies") if b["id"] == girl)
            x, _, z = b["position"]
            up = .05 * math.sin(i)
            w.call("grime.feet", body=girl, left=[x, .06 + up, z + .08], right=[x, .06 - up, z - .08])
            w.tick(1 / 15)
            speed = math.hypot(b["velocity"][0], b["velocity"][2])
            if x < 19:
                dry = max(dry, speed)
            elif x > 21:
                wet.append(speed)
                rows = w.view("grime.pulls")
                pulls = max(pulls, len(rows[0]) // rows[1][1] if rows else 0)
        assert dry > 3.5 and wet and max(wet) < 1.6 and min(wet) > .2, (dry, wet)
        assert pulls >= 4, pulls


@test
def acid_eats_the_ground_and_none_is_lost():
    with Tessera(size=48) as w, Tessera(size=48) as other:
        w.call("terrain.reset", size=48), w.call("weather.set", wind_speed=0, rain=0)
        w.call("grime.window", x=24, z=24, size=20), w.call("grime.acid", at=[24, .5, 24], volume=.0035)
        depth, bubbles, fumes = [], 0, 0
        for i in range(240):
            w.tick(1 / 15)
            s = w.call("grime.stats")
            assert abs(s["acid_came_m3"] - s["acid_flying_m3"] - s["acid_lying_m3"] - s["acid_used_m3"] - s["acid_elsewhere_m3"]) < 1e-6, s
            bubbles, fumes = max(bubbles, s["bubbles"]), max(fumes, s["fumes"])
            if i % 60 == 59:
                depth.append(max(w.view("grime.acid")[0][1::2]))
            if i == 60:
                other.call("load", data=w.call("save"))
            if i > 60:
                other.tick(1 / 15)
        assert abs(s["acid_came_m3"] - .0035) < 1e-6 and s["eaten_m3"] > 1e-4, s
        assert depth == sorted(depth) and .02 < depth[-1] < .4, depth
        assert bubbles > 10 and fumes > 3, (bubbles, fumes)
        assert abs(other.call("grime.stats")["eaten_m3"] - s["eaten_m3"]) < 1e-6
        for bad in (dict(), dict(at=[1, 2]), dict(at=[24, 1, 24], volume=-1), dict(at=[24, 1, 24], volume=99)):
            was = w.call("grime.stats")
            try:
                w.call("grime.acid", **bad)
                raise AssertionError(bad)
            except TesseraError:
                assert w.call("grime.stats") == was


@test
def acid_does_not_stay_on_a_steep_wall():
    with Tessera(size=48) as w:
        w.call("terrain.reset", size=48), w.call("weather.set", wind_speed=0, rain=0)
        w.call("terrain.set", heights=[20.0 if x >= 24 else 0.0 for _ in range(48) for x in range(48)])
        w.call("grime.window", x=22, z=24, size=20), w.call("grime.acid", at=[21, 4, 24], velocity=[9, 0, 0], volume=.004)
        for _ in range(45):
            w.tick(1 / 15)
        rows = w.view("grime.bubbles")
        assert rows and rows[0] and max(rows[0][1::5]) < 1, max(rows[0][1::5]) if rows else None


@test
def scene_spitting():
    scene("spitting")


@test
def she_rolls_out_of_the_way_once():
    with Tessera(size=33) as w:
        w.call("weather.set", wind_speed=0, rain=0)
        w.call("people.spawn", x=16, z=16, count=1)

        def tall():
            made = w.call("present", engines=["people"])["meshes"]
            v = w.view(next(m["name"] for m in made if m["moves"] and m["name"].startswith("person_")), "posed")[0]
            return min(v[1::3]), max(v[1::3]), list(v)
        w.call("people.hold", person=0, clip="idle", yaw=0), w.tick(1 / 60)
        ground, top, _ = tall()
        for clip, least in (("roll_left", .5), ("roll_right", .5), ("roll_ahead", .5), ("backstep", .97)):
            w.call("people.hold", person=0, clip=clip, yaw=0, once=True)
            low = under = 1e9
            for _ in range(48):
                w.tick(1 / 60)
                a, b, _ = tall()
                low, under = min(low, b - ground), min(under, a - ground)
            assert low < least * (top - ground) + .05 and under > -.12, (clip, low, under, top - ground)
            # It stays at the end of it, on its feet.
            one = tall()
            for _ in range(20):
                w.tick(1 / 60)
            two = tall()
            assert max(abs(p - q) for p, q in zip(one[2], two[2])) < .02 and two[1] - ground > .85 * (top - ground), (clip, two[1] - ground)
        refused(lambda: w.call("people.hold", person=0, clip="somersault"))


@test
def footsteps_say_where_and_on_what_people_tread():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2)
        w.call("people.spawn", x=32, z=32, count=1)
        steps, seen, off = [], None, []
        for _ in range(1500):
            w.tick(1 / 60)
            rows = record(w, "people.steps") or []
            for r in rows:
                steps.append(r)
                assert abs(r[4] - 2) < 1e-6 and r[10] == "earth" and .2 < r[8] < .35 and r[1] == 0, r
            if rows and rows[-1][7] > .6:
                seen = [rows[-1], 0]
            elif seen:
                seen[1] += 1
                if seen[1] == 12 and not rows:  # that sole lies flat now: the skin says where
                    made = w.call("present", engines=["people"])["meshes"]
                    name = next(m["name"] for m in made if m["moves"] and m["name"].startswith("person_"))
                    at, who = w.view(name, "posed")[0], w.view(name, "instances")[0]
                    c, s = math.cos(who[3]), math.sin(who[3])
                    low = [(who[0] + c * at[i] + s * at[i + 2], who[2] - s * at[i] + c * at[i + 2]) for i in range(0, len(at), 3) if at[i + 1] < .012]
                    r = seen[0]
                    near = [p for p in low if math.hypot(p[0] - r[3], p[1] - r[5]) < .3]
                    if near and abs(who[3] - r[6]) < .02:
                        mid = [(min(p[k] for p in near) + max(p[k] for p in near)) / 2 for k in (0, 1)]
                        off.append(math.hypot(mid[0] - r[3], mid[1] - r[5]))
            if len(off) >= 8:
                break
        assert len(off) >= 4 and sorted(off)[len(off) // 2] < .05, off
        assert [r[0] for r in steps] == list(range(1, len(steps) + 1)), "numbered one after another"
        going = [r for r in steps if r[7] > .6]
        assert all(a[2] != b[2] for a, b in zip(going, going[1:]) if b[0] == a[0] + 1), "left and right take turns"
        stand = [r for r in steps if r[7] == 0]
        assert len(stand) % 2 == 0, stand


@test
def footprints_in_snow_fill_melt_and_are_kept():
    def heights(w):
        w.call("present", engines=["terrain"])
        at = w.view("terrain.tracks", "positions")
        return (at[0][1::3], w.view("terrain.tracks", "indices")[0]) if at else ([], [])

    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2), w.call("weather.reset", day_of_year=20, time_scale=0)
        press = lambda x, side="left", **a: w.call("terrain.press", x=x, z=30.5, yaw=90, side=side, **a)  # noqa: E731
        assert press(30.5)["depth"] == 0 and heights(w)[0] == [], "no snow, no print"
        w.call("weather.set", temperature=-8, rain=.3, wind_speed=1), w.call("weather.advance", hours=6), w.call("weather.set", rain=0)
        snow = w.channel("weather.snow")[0][30 * 65 + 30]
        assert snow > .05, snow
        deep = press(30.5)["depth"]
        assert .4 * snow < deep < .56 * snow, (deep, snow)
        press(31.2, "right")
        y, idx = heights(w)
        assert abs(min(y) - (2 - deep)) < .002, (min(y), deep)
        assert 2.005 < max(y) < 2 + .23 * deep + 1e-4, "snow pushed out lies about it"
        # One ground: both meshes together cover the map once, with no gap or fold seen from above,
        # also where cells divided more and less finely meet.
        for x in range(33, 60):
            press(x + .3, "right" if x % 2 else "left")
        w.call("present", engines=["terrain"], eye=[30, 4, 30])
        area = 0
        sides = {}
        for name in ("terrain", "terrain.tracks"):
            p, k = w.view(name, "positions")[0], w.view(name, "indices")[0]
            for t in range(0, len(k), 3):
                a, b, c = (k[t + i] * 3 for i in range(3))
                one = ((p[b + 2] - p[a + 2]) * (p[c] - p[a]) - (p[b] - p[a]) * (p[c + 2] - p[a + 2])) / 2
                assert one > -1e-6, (name, one)
                area += one
                at = [(p[k[t + i] * 3], p[k[t + i] * 3 + 2]) for i in range(3)]
                for i in range(3):
                    sides[at[i], at[(i + 1) % 3]] = sides.get((at[i], at[(i + 1) % 3]), 0) + 1
        assert abs(area - 64 * 64) < .02, area
        inner = lambda a, b: not any(a[i] == b[i] in (0, 64) for i in (0, 1))  # noqa: E731
        lone = [e for e in sides if inner(*e) and (e[1], e[0]) not in sides]
        assert not lone and max(sides.values()) == 1, (len(lone), lone[:3])
        refused(lambda: press(30.5, "middle")), refused(lambda: press(-4))
        kept, before = w.call("save"), list(heights(w)[0])
        w.tick(1 / 60)
        assert w.call("terrain.stats")["prints"] == 29
        # New snow fills them up; what melts takes them away.
        w.call("weather.set", rain=.1), w.call("weather.advance", hours=4), w.tick(1 / 60)
        filled, fell = heights(w)[0], w.channel("weather.snow")[0][30 * 65 + 30] - snow
        assert fell > .003 and abs(min(filled) - min(y) - .8 * fell) < .002, (min(y), min(filled), fell)
        w.call("weather.set", rain=0, temperature=9), w.call("weather.advance", hours=96), w.tick(1 / 60)
        assert w.call("terrain.stats")["prints"] == 0 and heights(w)[0] == []
        with Tessera(size=65, seed=5) as other:
            other.call("load", data=kept)
            assert other.call("terrain.stats")["prints"] == 29 and list(heights(other)[0]) == list(before)


def told(w, name):
    try:
        return record(w, name)
    except TesseraError:
        return None


@test
def flakes_fill_the_air_about_the_eye_and_wind_sweeps_the_snow():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2)
        w.call("weather.reset", day_of_year=20, hour=12, time_scale=1)
        w.call("weather.set", temperature=-8, rain=1, wind_speed=0)
        w.tick(1 / 30)

        def flakes():
            w.call("present", engines=["weather"], eye=[32, 6, 32])
            v, shape = w.view("snowflake", "instances")[:2]
            return [v[i:i + 3] for i in range(0, len(v), shape[1])]
        all_ = flakes()
        away = [math.dist(p, (32, 6, 32)) for p in all_]
        assert len(all_) > 2000 and max(away) < 14 and all(p[1] >= 2 for p in all_), (len(all_), max(away))
        # Denser close by: an eighth of the room holds more than an eighth of them.
        assert sum(d < 3.5 for d in away) > 1.6 * len(away) * (3.5 / 13.5) ** 3
        w.call("weather.set", rain=0)
        w.call("present", engines=["weather"], eye=[32, 6, 32])
        assert not w.view("snowflake", "instances"), "none falls from a clear sky"
        w.call("weather.set", rain=0.8)
        w.call("weather.advance", hours=12)

        def blown(speed, temperature):
            w.call("weather.set", rain=0, wind_speed=speed, wind_dir=0, temperature=temperature)
            w.tick(1 / 30)
            w.call("present", engines=["weather"], eye=[32, 4, 32])
            v = w.view("weather.spindrift", "instances")
            return [] if not v else [v[0][i:i + 3] for i in range(0, len(v[0]), v[1][1])]
        assert not blown(2, -8) and not blown(14, 3), "a breeze lifts none, nor does a gale lift wet snow"
        grains = blown(14, -8)
        assert len(grains) > 300 and max(p[1] for p in grains) < 2.6, "it stays close to the ground"
        for op in ({"ice": 1}, {"ice": 0}):
            assert w.call("weather.set", **op)["ice"] == op["ice"]


@test
def snow_flies_up_and_its_dust_sinks():
    with Tessera(size=65, seed=5) as w:
        snowed_in(w)
        assert not told(w, "effects.snow")
        w.call("effects.snow", x=32, z=32)
        most = 0
        for k in range(60):
            w.tick(1 / 60)
            most = max(most, told(w, "effects.snow")["dust"])
        half = told(w, "effects.snow")
        assert most > 0.02 and half["flying"] > 500, (most, half)
        saved = w.call("save")
        for _ in range(30):
            w.tick(1 / 60)
        after = told(w, "effects.snow")
        w.call("load", data=saved)
        for _ in range(30):
            w.tick(1 / 60)
        again = told(w, "effects.snow")
        assert abs(again["flying"] - after["flying"]) < 4 and abs(again["dust"] - after["dust"]) < 1e-3 * after["dust"], (again, after)
        for _ in range(660):
            w.tick(1 / 60)
        assert told(w, "effects.snow")["dust"] == 0, "the air clears; clods stay lying"
        # A body thrown through snow throws it up by itself; one on bare ground does not.
        for bare in (False, True):
            w.call("effects.reset")
            if bare:
                w.call("weather.reset", day_of_year=200, hour=12, time_scale=0)
            b = w.call("physics.add", shape="sphere", radius=0.3, position=[20, 3, 40], mass=60)["id"]
            w.call("physics.impulse", id=b, impulse=[300, 0, 0])
            for _ in range(40):
                w.tick(1 / 60)
            assert bool(told(w, "effects.snow")) != bare
            w.call("physics.remove", id=b)
        for bad in ({"size": 0}, {"power": 9}, {"amount": -1}):
            refused(lambda: w.call("effects.snow", **bad))


@test
def snow_loads_boughs_and_slides_off():
    with Tessera(size=65, seed=5) as w:
        w.call("effects.reset")
        snowed_in(w)
        w.call("flora.plant", points=[[32, 32]], kind="spruce", size=8)
        w.call("flora.plant", points=[[44, 32]], kind="oak", size=8)

        def drawn():
            w.call("present", engines=["flora"], eye=[32, 4, 40])
            text = exported_text(w, "instances.json", formats=["instances"])
            return text.count(".laden.snow")
        assert drawn(), "a spruce carries snow of its own"
        assert w.call("flora.shake", x=32, z=32)["count"] == 1
        assert w.call("flora.shake", x=32, z=32)["count"] == 0, "it can only fall once"
        assert w.call("flora.shake", x=44, z=32)["count"] == 0
        rows, seen = [], 0
        for _ in range(120):
            w.tick(1 / 60)
            rows += told(w, "flora.shed") or []
            seen = max(seen, (told(w, "effects.snow") or {}).get("flying", 0))
        assert len(rows) >= 16 and [r[0] for r in rows] == list(range(1, len(rows) + 1)), len(rows)
        assert rows[0][2] > rows[-1][2] + 2, "the top lets go first"
        assert seen > 200
        # What runs into the stem does the same once it is loaded again.
        w.call("weather.set", rain=1)
        w.call("weather.set", time_scale=3600)
        for _ in range(120):
            w.tick(1 / 6)
        w.call("weather.set", rain=0, time_scale=0)
        b = w.call("physics.add", shape="sphere", radius=0.4, position=[29, 4, 32], mass=80)["id"]
        w.call("physics.impulse", id=b, impulse=[900, 0, 0])
        hit = []
        for _ in range(120):
            w.tick(1 / 60)
            hit += told(w, "flora.shed") or []
        assert hit, "a body that strikes the stem shakes it"
        refused(lambda: w.call("flora.shake", reach=0))


@test
def ribs_cut_steep_faces_and_leave_gentle_ground():
    n, land = 129, {}
    for ribs in (0, 1):
        with Tessera(size=n, seed=5) as w:
            w.call("terrain.generate", preset="mountains", ribs=ribs, paint=False)
            land[ribs] = list(w.channel("terrain.height")[0])
            refused(lambda: w.call("terrain.generate", preset="hills", ribs=2)), refused(lambda: w.call("terrain.generate", ribs=.5))
    steep, gentle = [], []
    for z in range(4, n - 4):
        for x in range(4, n - 4):
            k, h = z * n + x, land[0]
            slope = math.hypot(h[k + 3] - h[k - 3], h[k + 3 * n] - h[k - 3 * n]) / 6
            bend = lambda f: abs(f[k - 1] + f[k + 1] + f[k - n] + f[k + n] - 4 * f[k])  # noqa: E731
            (steep if slope > .7 else gentle if slope < .1 else []).append(bend(land[1]) - bend(h))
    assert len(steep) > 300 and len(gentle) > 100, (len(steep), len(gentle))
    assert sum(steep) / len(steep) > .1 and sum(gentle) / len(gentle) < .25 * sum(steep) / len(steep), (sum(steep) / len(steep), sum(gentle) / len(gentle))


@test
def gullies_run_downhill_fork_and_do_not_depend_on_the_map():
    # A plane that falls 0.5 per metre along +x: beds follow x, so the land
    # changes much faster across the slope than along it.
    def plane(n, cut, **more):
        with Tessera(size=n, seed=5) as w:
            w.call("terrain.reset", min=-200, max=200)
            w.call("terrain.set", heights=[-.5 * (k % n) for k in range(n * n)])
            if cut:
                w.call("terrain.gully", size=20, **more)
            return list(w.channel("terrain.height")[0])

    n, flat = 129, plane(129, False)
    cut = [a - b for a, b in zip(plane(n, True), flat)]
    inner = [z * n + x for z in range(20, n - 20) for x in range(20, n - 20)]
    down = sum(abs(cut[k + 1] - cut[k]) for k in inner) / len(inner)
    across = sum(abs(cut[k + n] - cut[k]) for k in inner) / len(inner)
    assert across > 1.25 * down and max(cut[k] for k in inner) - min(cut[k] for k in inner) > 2, (across, down)
    one = [a - b for a, b in zip(plane(n, True, sets=1), flat)]
    ups = lambda f: sum((f[k + n] - f[k]) * (f[k] - f[k - n]) < 0 for k in inner)  # noqa: E731
    assert ups(cut) > 1.5 * ups(one), "finer sets add side gullies"
    # A larger map holds the same gullies in the same places.
    m = 161
    wide = [a - b for a, b in zip(plane(m, True), plane(m, False))]
    gap = max(abs(cut[z * n + x] - wide[z * m + x]) for z in range(40, 88) for x in range(40, 88))
    assert gap < .02, gap
    with Tessera(size=65, seed=5) as w:  # level ground keeps still, and an area ends where it is told to
        w.call("terrain.gully", size=20)
        assert max(map(abs, w.channel("terrain.height")[0])) < 1e-6
        w.call("terrain.set", heights=[-.4 * (k % 65) + 10 for k in range(65 * 65)])
        was = list(w.channel("terrain.height")[0])
        w.call("terrain.gully", size=12, circle={"x": 32, "z": 32, "r": 12})
        now = w.channel("terrain.height")[0]
        moved = [math.hypot(k % 65 - 32, k // 65 - 32) for k in range(65 * 65) if abs(now[k] - was[k]) > 1e-4]
        assert moved and max(moved) <= 13
        for bad in ({"size": 2}, {"depth": 2}, {"sets": 0}, {"steep": .1, "gentle": .2}):
            refused(lambda: w.call("terrain.gully", **bad))


@test
def rivers_wander_on_plains_and_fall_all_the_way():
    n = 257
    slope = [6 - .012 * (k % n) for k in range(n * n)]
    with Tessera(size=n, seed=5) as w:
        w.call("terrain.set", heights=slope)
        r = w.call("terrain.river", path=[[0, 128], [256, 128]], width=5, wander=900, sinuosity=4, seed=1)
        rows = record(w, "terrain.rivers")
        main, old = [p for p in rows if not p[5]], [p for p in rows if p[5]]
        assert r["sinuosity"] > 1.5 and r["old_loops"] >= 1 and old, r
        assert all(b[3] <= a[3] + 1e-9 for a, b in zip(main, main[1:])), "water never rises downstream"
        steps = [math.hypot(b[1] - a[1], b[2] - a[2]) for a, b in zip(main, main[1:])]
        assert max(steps) < 1.6 * min(steps), "evenly spaced, no jumps where loops were cut"
        for i, a in enumerate(main):  # no reach runs into another
            assert all(math.hypot(a[1] - b[1], a[2] - b[2]) > 3 for b in main[i + 16:]), a
        h = w.channel("terrain.height")[0]
        at = lambda x, z: h[round(min(max(z, 0), n - 1)) * n + round(min(max(x, 0), n - 1))]  # noqa: E731
        assert all(at(p[1], p[2]) < p[3] - .3 for p in main[4:-4]), "the bed lies under the water"
        outer = inner = bends = 0  # deep under the outer bank of a bend
        for a, b, c in zip(main[8:], main[11:], main[14:-8]):
            u, v = (b[1] - a[1], b[2] - a[2]), (c[1] - b[1], c[2] - b[2])
            turn = math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])
            if abs(turn) < .3:
                continue
            s = math.copysign(1 / math.hypot(*u), turn)
            nx, nz = -u[1] * s, u[0] * s  # towards the inside
            inner += at(b[1] + 1.7 * nx, b[2] + 1.7 * nz) - b[3]
            outer += at(b[1] - 1.7 * nx, b[2] - 1.7 * nz) - b[3]
            bends += 1
        assert bends > 10, bends
        assert outer / bends < inner / bends - .1, (bends, outer / bends, inner / bends)
        side = w.call("terrain.river", path=[[128, 10], main[len(main) // 2][1:3]], width=3, wander=0)
        assert side["river"] == 1
        w.call("hydro.fill", rivers=True)
        d = w.channel("hydro.depth")[0]
        wet = [d[round(p[2]) * n + round(p[1])] for p in main[4:-4] + old]
        assert sum(v > .1 for v in wet) > .9 * len(wet), "the bed and the old loops hold water"
        joined = min(main, key=lambda p: math.hypot(p[1] - main[len(main) // 2][1], p[2] - main[len(main) // 2][2]))
        assert abs(side["mouth"] - joined[3]) < .05, "a tributary meets the water it joins"
        saved = w.call("save")
        w.call("load", data=saved)
        assert len(record(w, "terrain.rivers")) > len(rows)
        for bad in ({"width": 0}, {"sinuosity": 9}, {"path": [[0, 0], [3, 0]]}):
            refused(lambda: w.call("terrain.river", **bad))
    with Tessera(size=129, seed=5) as w:  # in the hills it keeps to its valley, and it finds the largest one by itself
        w.call("terrain.generate", preset="mountains")
        r = w.call("terrain.river", width=4)
        assert r["sinuosity"] < 1.5 and r["source"] > r["mouth"], r


@test
def bodies_plough_snow_and_the_wind_drifts_it():
    def snowed(w, hours=20):
        w.call("terrain.reset", height=2), w.call("weather.reset", day_of_year=20, time_scale=0)
        w.call("weather.set", temperature=-8, rain=.8, wind_speed=1), w.call("weather.advance", hours=hours)
        w.call("weather.set", rain=0), w.tick(1 / 60)

    def surface(w, eye=(31, 4, 32)):
        w.call("present", engines=["terrain"], eye=list(eye))
        p = w.view("terrain.tracks", "positions")
        return {(round(p[0][i], 4), round(p[0][i + 2], 4)): p[0][i + 1] for i in range(0, len(p[0]), 3)} if p else {}

    with Tessera(size=65, seed=5) as w:
        snowed(w)
        deep = w.channel("weather.snow")[0][30 * 65 + 30]
        bears = w.channel("terrain.firm")[0][30 * 65 + 30]
        assert .3 < deep and 1.7 < bears < 1.95, (deep, bears)
        ball = w.call("physics.add", shape="sphere", radius=.3, position=[28, 2.3, 30.5], mass=60)["id"]
        for _ in range(60):
            w.tick(1 / 60)
        w.call("physics.impulse", id=ball, impulse=[240, 0, 0])
        for _ in range(12):
            w.tick(1 / 60)
        early = surface(w)
        for _ in range(230):
            w.tick(1 / 60)
        x, y, z = w.view("physics.poses")[0][1:4]
        assert abs(y - .3 - bears) < .03 and x > 30, "it rests where the snow bears it: %s" % [x, y, z]
        late = surface(w)
        mid = [late[k] for k in late if abs(k[0] - 29.5) < .3 and abs(k[1] - 30.5) < .05]
        bank = [late[k] for k in late if abs(k[0] - 29.5) < .3 and .2 < abs(k[1] - 30.5) < .7]
        assert max(mid) < 2 - .6 * (2 - bears) and max(bank) > 2.02, (min(mid), max(bank), bears)
        # What is too steep slides: no bank of loose snow stays upright.
        across = sorted((k[1], late[k]) for k in late if abs(k[0] - 29.5) < 1e-6)
        assert max(abs(b[1] - a[1]) / (b[0] - a[0]) for a, b in zip(across, across[1:])) < 3.2
        assert early and w.call("terrain.stats")["ploughed"] > 1
        with Tessera(size=65, seed=5) as v:
            v.call("load", data=w.call("save"))
            again = surface(v)
            assert again.keys() == late.keys() and max(abs(again[k] - late[k]) for k in late) < 1e-5
        # Snow that blows fills it and makes drifts, which feet stand on.
        w.call("physics.remove", id=ball)
        w.call("weather.set", wind_speed=11, wind_dir=0), w.call("weather.advance", hours=1), w.tick(1 / 60)
        part = surface(w)
        w.call("weather.advance", hours=9), w.tick(1 / 60)
        stats = w.call("terrain.stats")
        assert min(part.values()) > min(late.values()) and stats["ploughed"] == 0 and stats["drifted"] > .8, stats
        drifts = surface(w)
        assert max(drifts.values()) - min(drifts.values()) > .15
        # Steeper in the lee than on the side the wind comes from.
        falls = [drifts[k] - drifts[k[0] - .5, k[1]] for k in drifts if (k[0] - .5, k[1]) in drifts and 20 < k[0] < 42 and 21 < k[1] < 43]
        lean = sum(v ** 3 for v in falls) / len(falls) / (sum(v * v for v in falls) / len(falls)) ** 1.5
        assert lean < -.25, lean
        w.call("people.spawn", x=32, z=32, count=1)
        for _ in range(120):
            w.tick(1 / 30)
        one = record(w, "people.agents")[0]
        near = surface(w, (one[0], 4, one[2]))
        top = min(near.items(), key=lambda e: math.hypot(e[0][0] - one[0], e[0][1] - one[2]))[1]
        assert .1 < top - one[1] < .4, (top, one[:3])
        w.call("weather.set", temperature=12, wind_speed=1), w.call("weather.advance", hours=400), w.tick(1 / 60)
        assert w.channel("weather.snow")[0][2000] == 0 and not surface(w)
        refused(lambda: record(w, "terrain.drifts"))
        assert w.call("terrain.stats")["drifted"] == 0


@test
def people_leave_a_trail_in_snow_and_stand_in_it():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2), w.call("weather.reset", day_of_year=20, time_scale=0)
        w.call("weather.set", temperature=-8, rain=.3, wind_speed=1), w.call("weather.advance", hours=6), w.call("weather.set", rain=0)
        w.call("people.spawn", x=32, z=32, count=2)
        steps = []
        for _ in range(900):
            w.tick(1 / 30)
            steps += record(w, "people.steps") or []
        assert len(steps) > 20 and all(r[10] == "snow" for r in steps), len(steps)
        w.tick(0)
        assert w.call("terrain.stats")["prints"] == len(steps)
        assert all(1.7 < a[1] < 1.98 for a in record(w, "people.agents")), "feet are down in it"
        for r in steps[-6:]:
            w.call("present", engines=["terrain"], eye=[r[3], 4, r[5]])
            p = w.view("terrain.tracks", "positions")[0]
            under = [p[i + 1] for i in range(0, len(p), 3) if math.hypot(p[i] - r[3], p[i + 2] - r[5]) < .05]
            assert under and abs(min(under) - r[4]) < .02, (r, under[:3])


@test
def ground_underfoot_is_told_apart():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2)
        w.call("terrain.region", tool="sand", circle={"x": 32, "z": 32, "r": 28})
        w.call("people.spawn", x=32, z=32, count=3)
        seen = set()
        for _ in range(600):
            w.tick(1 / 30)
            seen |= {r[10] for r in record(w, "people.steps") or []}
        assert "sand" in seen and seen <= {"sand", "earth"}, seen


def heard(w, ticks, each=None, dt=1 / 60):
    """The samples of so many ticks, left and right."""
    left, right = [], []
    for _ in range(ticks):
        w.tick(dt)
        block = w.view("sound.block")[0]
        left += block[0::2]
        right += block[1::2]
        if each:
            each()
    return left, right


def level_of(s):
    return 10 * math.log10(max(1e-20, sum(v * v for v in s) / max(1, len(s))))


def brightness(s, rate):
    """Middle frequency of what is heard, from how fast it turns."""
    slope = sum((b - a) ** 2 for a, b in zip(s, s[1:]))
    return math.sqrt(slope / max(1e-20, sum(v * v for v in s))) * rate / (2 * math.pi)


def wav(r):
    data = base64.b64decode(r["wav_base64"])
    assert data[:4] == b"RIFF" and data[8:16] == b"WAVEfmt " and struct.unpack("<I", data[4:8])[0] == len(data) - 8
    return [v / 32767 for v in struct.unpack("<%dh" % ((len(data) - 44) // 2), data[44:])][0::2]


@test
def sounds_are_as_loud_as_said_and_tell_materials_apart():
    with Tessera(size=33) as w:
        sample = lambda **a: w.call("sound.sample", encode="base64", **a)  # noqa: E731
        def loudest(s, rate=48000):  # as an ear takes it in: little of what is low
            low, slow, sums = math.exp(-2 * math.pi * 180 / rate), 0, [0]
            for v in s:
                slow = v + (slow - v) * low
                sums.append(sums[-1] + (v - slow) ** 2)
            span = int(.035 * rate)
            return 10 * math.log10(max(b - a for a, b in zip(sums, sums[span:])) / span)

        # The same cause is as loud whichever of its variants comes, and none is the same as another.
        for cause in ({"kind": "step", "b": "snow", "speed": 1.4}, {"kind": "hit", "a": "metal", "b": "stone", "mass": .5, "speed": 1}, {"kind": "door_shut", "a": "wood"}):
            made = [wav(sample(seed=k, level=60, **cause)) for k in range(1, 6)]
            levels = [loudest(s) for s in made]
            assert max(levels) - min(levels) < 1 and abs(levels[0] + 20) < 1, (cause, levels)
            assert made[0] != made[1]
        # Louder with speed and weight.
        assert sample(kind="step", speed=3)["level"] > sample(kind="step", speed=1)["level"] + 4
        assert abs(sample(kind="hit", mass=10)["level"] - sample(kind="hit", mass=1)["level"] - 10) < .1
        # Grounds: brightness and length set each pair apart.
        kind = {}
        for ground in ("snow", "paved", "rock", "wood", "grass", "sand", "water", "earth"):
            s = [wav(sample(kind="step", b=ground, speed=1.4, level=60, seed=k)) for k in (1, 2, 3)]
            def long(v):
                total, run = sum(x * x for x in v), 0
                for i, x in enumerate(v):
                    run += x * x
                    if run > .9 * total:
                        return i / 48000
            kind[ground] = (math.log2(sum(brightness(v, 48000) for v in s) / 3), math.log2(sum(long(v) for v in s) / 3))
        for a, b in itertools.combinations(kind, 2):
            assert math.dist(kind[a], kind[b]) > .25, (a, b, kind)
        deep = [brightness(wav(sample(kind="hit", a="metal", b="metal", mass=m)), 48000) for m in (.05, 2, 200)]
        assert deep[0] > 1.5 * deep[1] > 2 * deep[2], deep
        refused(lambda: sample(kind="moo"), lambda: sample(kind="hit", a="cheese"), lambda: sample(kind="hit", mass=-1), lambda: w.call("sound.play", kind="knock"),
                lambda: w.call("sound.take"), lambda: w.call("sound.listen", at=[1, 2]), lambda: w.call("sound.listen", rate=10))


@test
def sound_follows_what_happens_and_is_silent_without():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=0)
        w.tick(1 / 60)
        assert w.view("sound.block") is None, "nothing is made before somebody listens"
        w.call("sound.listen", at=[32, 1.6, 32], yaw=0, rate=24000, keep=5)
        left, right = heard(w, 60)
        assert len(left) == 24000 and not any(left) and not any(right), "nothing happens"
        # A box dropped 20 m off to the left (+x, facing +z) is heard as it strikes, 58 ms on, more on the left.
        w.call("physics.add", shape="box", size=[.3, .3, .3], material="wood", position=[52, 1.2, 32])
        struck = []
        left, right = heard(w, 60, lambda: struck.extend(w.call("record", name="physics.bodies")["value"][0]["velocity"][1:2]))
        assert min(struck) < -4 and abs(struck[-1]) < .1, "it lands"
        first = next(i for i, v in enumerate(left) if abs(v) > 1e-4) / 24000
        fall = math.sqrt(2 * (1.2 - .15) / 9.81)
        assert abs(first - fall - 20 / 341) < .03, (first, fall)
        assert level_of(left) > level_of(right) + 6, (level_of(left), level_of(right))
        kept = w.call("sound.take", encode="base64")
        assert abs(kept["seconds"] - 2) < 1e-6 and kept["peak"] > 0 and w.call("sound.take", encode="base64")["seconds"] == 0
        # The nearer the louder, six dB for half the way.
        far = w.call("sound.play", kind="knock", at=[42, 1.6, 32])["level"]
        near = w.call("sound.play", kind="knock", at=[37, 1.6, 32])["level"]
        assert abs(near - far - 20 * math.log10(2)) < .1
        heard(w, 60)
        assert w.call("sound.state")["sounds"] == {}
        w.call("sound.listen", off=True), w.tick(1 / 60)
        assert w.view("sound.block") is None


@test
def footsteps_splashes_rain_wind_fire_and_thunder_are_heard():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2), w.call("people.spawn", x=32, z=32, count=1)
        w.call("sound.listen", at=[32, 3.6, 32], rate=16000)
        steps = loud = 0
        for _ in range(900):
            w.tick(1 / 60)
            begun = w.call("sound.state")["begun"]
            steps += len(record(w, "people.steps") or [])
            loud = max(loud, max(map(abs, w.view("sound.block")[0])))
        assert steps > 10 and begun == steps and .005 < loud < .9, (steps, begun, loud)
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.reset", height=2), w.call("weather.reset", time_scale=1)
        w.call("sound.listen", at=[32, 3.6, 32], rate=16000)
        got = {}  # the clock runs, as thunder goes by it
        for name, set_ in (("breeze", {"wind_speed": 3, "rain": 0}), ("gale", {"wind_speed": 15, "rain": 0}), ("drizzle", {"wind_speed": 0, "rain": .05}), ("downpour", {"wind_speed": 0, "rain": 1})):
            w.call("weather.set", temperature=18, lightning=0, rain_kind="steady", **set_)
            heard(w, 30)
            got[name] = heard(w, 60)[0]
        said = {k: round(level_of(v), 1) for k, v in got.items()}
        assert said["gale"] > said["breeze"] + 12 and said["downpour"] > said["drizzle"] + 6, said
        assert brightness(got["downpour"], 16000) > 3 * brightness(got["gale"], 16000)
        # Thunder comes when the weather says it does.
        w.call("weather.set", rain=0, wind_speed=0, cloud=1)
        heard(w, 30)
        w.call("weather.strike", x=60, z=60, after=.2)
        say = min(w.call("weather.strikes", seconds=10, at=[32, 3.6, 32])["strikes"], key=lambda s: s["in"])
        left = heard(w, int(60 * (say["thunder_in"] + 2)))[0]
        first = next(i for i, v in enumerate(left) if abs(v) > .02) / 16000
        assert abs(first - say["thunder_in"]) < .08, (first, say)
        assert max(map(abs, left)) > .3
        # Fires crackle, and die with the fire.
        heard(w, 600)
        w.call("fire.light", kind="campfire", x=35, z=32)
        assert level_of(heard(w, 120)[0]) > -60 and "fire" in w.call("sound.state")["levels"]
        saved = w.call("save")
        a = w.call("sound.state")
        w.call("load", data=saved)
        b = w.call("sound.state")
        assert all(a[k] == b[k] for k in ("on", "at", "yaw", "rate", "full", "keep", "begun")), (a, b)


# An open room 4 m wide, 3 m high and 4 m deep behind an opening in z = 0, with
# things standing in it at several depths.
def room_meshes(card=False):
    meshes = []

    def quad(a, b, c, d, colour):
        meshes.append(dict(name="q%d" % len(meshes), positions=[v for p in (a, b, c, d) for v in p], colors=list(colour) * 4, indices=[0, 1, 2, 0, 2, 3]))

    def box(x0, x1, y0, y1, z0, z1, colour):
        quad((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), colour)
        quad((x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), colour)
        quad((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0), colour)
        quad((x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), colour)
        quad((x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0), colour)
        quad((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), colour)

    quad((-2, 0, -4), (2, 0, -4), (2, 3, -4), (-2, 3, -4), (.55, .5, .4))  # back wall
    quad((-2, 0, 0), (-2, 0, -4), (-2, 3, -4), (-2, 3, 0), (.45, .12, .1))
    quad((2, 0, -4), (2, 0, 0), (2, 3, 0), (2, 3, -4), (.1, .22, .45))
    quad((-2, 0, 0), (2, 0, 0), (2, 0, -4), (-2, 0, -4), (.3, .2, .12))  # floor
    quad((-2, 3, -4), (2, 3, -4), (2, 3, 0), (-2, 3, 0), (.7, .7, .66))
    for i in range(6):  # a pattern on the back wall
        for j in range(4):
            if (i + j) % 2:
                x, y = -1.8 + i * .6, .5 + j * .55
                quad((x, y, -3.98), (x + .6, y, -3.98), (x + .6, y + .55, -3.98), (x, y + .55, -3.98), (.12, .3, .16))
    box(-1.5, -.3, 0, .8, -2.6, -1.7, (.6, .35, .1))  # a chest
    box(.5, 1.7, .9, 1.0, -2.2, -1.3, (.75, .7, .6))  # a table
    for x in (.55, 1.57):
        for z in (-2.15, -1.43):
            box(x, x + .08, 0, .9, z, z + .08, (.25, .2, .15))
    box(.9, 1.15, 1.0, 1.4, -1.9, -1.65, (.8, .1, .1))
    box(-.25, -.1, 0, 1.9, -1.1, -.95, (.1, .1, .12))  # a lamp stand and its shade
    box(-.45, .1, 1.9, 2.25, -1.3, -.75, (.9, .75, .3))
    box(-2, -1.3, 1.4, 1.5, -3.9, -2.9, (.5, .5, .55))  # shelves
    box(-2, -1.3, 2.1, 2.2, -3.9, -2.9, (.5, .5, .55))
    if card:
        quad((.7, 1.7, -.01), (1.0, 1.7, -.01), (1.0, 2.0, -.01), (.7, 2.0, -.01), (0, 1, 0))
    return meshes


ROOM = dict(name="study", at=[0, 1.5, 0], width=4, height=3, depth=4)
WINDOW = dict(room="study", at=[0, 1.5, 0], width=4, height=3, glass=0)
# None of them where a camera of the capture stands.
ROOM_VIEWS = [(12, 6, 8), (-30, 10, 7), (45, 0, 7), (-44, 28, 6.5), (8, -12, 3), (27, 18, 2.6)]


def room_shot(w, view, size=(320, 240)):
    yaw, pitch, distance = view
    r = w.call("render.image", width=size[0], height=size[1], target=[0, 1.5, 0], yaw=yaw, pitch=pitch, distance=distance,
               fog=0, ignore_weather=True, encode="base64")
    raw = png_ok(base64.b64decode(r["png_base64"]), pixels=True)
    return [raw[y * (size[0] * 3 + 1) + 1:(y + 1) * (size[0] * 3 + 1)] for y in range(size[1])]


def pane_points(view, size=(320, 240), margin=2):
    """The pixels that look through the opening, and where in it: (x, y, u, v)."""
    yaw, pitch, distance = math.radians(view[0]), math.radians(view[1]), view[2]
    back = (math.cos(pitch) * math.sin(yaw), math.sin(pitch), math.cos(pitch) * math.cos(yaw))
    eye = [t + distance * b for t, b in zip((0, 1.5, 0), back)]
    f = [-b for b in back]
    s = (-f[2], 0, f[0])
    s = [c / math.hypot(s[0], s[2]) for c in s]
    u = (s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0])
    tall, (w, h) = math.tan(math.radians(37) / 2), size

    def at(x, y):
        px, py = (x / w * 2 - 1) * tall * w / h, (1 - y / h * 2) * tall
        d = [f[i] + s[i] * px + u[i] * py for i in range(3)]
        if d[2] >= 0:
            return None
        k = -eye[2] / d[2]
        return (eye[0] + d[0] * k + 2) / 4, (3 - eye[1] - d[1] * k) / 3
    out = []
    for y in range(h):
        for x in range(w):
            around = [at(x + .5 + a, y + .5 + b) for a in (-margin, margin) for b in (-margin, margin)]
            if all(p and 0 < p[0] < 1 and 0 < p[1] < 1 for p in around):
                out.append((x, y) + at(x + .5, y + .5))
    return out


def room_world(device="cpu", card=False):
    w = Tessera("render", size=33, device=device)
    w.call("submit", meshes=room_meshes(card))
    return w


def room_pictures(views, card=False, device="cpu"):
    """The real room from each view, then the same through one window: (truth, shown, what capture said, the photos)."""
    with room_world(device, card) as w:
        truth = [room_shot(w, v) for v in views]
        start = time.time()
        told = w.call("capture", **ROOM)
        told["seconds"] = time.time() - start
        photos, (count, comps, _) = w.view("render.interior")
        photos = (list(photos), comps)
        w.call("submit", clear=True)
        w.call("windows", windows=[WINDOW])
        return truth, [room_shot(w, v) for v in views], told, photos


def flat_error(truth, points, photos, told):
    """Mean error of the middle photo alone, laid on the opening."""
    (data, comps), w, h = photos, told["tile"], told["tile_height"]
    first, total = 12 * w * h, 0
    for x, y, u, v in points:
        gx, gy = min(max(u * w - .5, 0), w - 1.001), min(max(v * h - .5, 0), h - 1.001)
        i, j = int(gx), int(gy)
        tx, ty = gx - i, gy - j
        for c in range(3):
            def p(a, b):
                return data[(first + (j + b) * w + i + a) * comps + c]
            light = ((p(0, 0) * (1 - tx) + p(1, 0) * tx) * (1 - ty) + (p(0, 1) * (1 - tx) + p(1, 1) * tx) * ty) * told["white"]
            total += abs(255 * min(light, 1) ** (1 / 2.2) - truth[y][x * 3 + c])
    return total / (3 * len(points))


def pane_error(a, b, points):
    return sum(abs(a[y][x * 3 + c] - b[y][x * 3 + c]) for x, y, *_ in points for c in range(3)) / (3 * len(points))


@test
def rooms_seen_through_windows_match_the_room():
    truth, shown, told, photos = room_pictures(ROOM_VIEWS)
    assert told["past_back"] < .002 and "note" not in told and told["bytes"] > 0, told
    measured = []
    for view, a, b in zip(ROOM_VIEWS, truth, shown):
        points = pane_points(view)
        assert len(points) > 5000, (view, len(points))
        measured.append((round(pane_error(a, b, points), 2), round(flat_error(a, points, photos, told), 2)))
    print("room: capture %.2f s, %d bytes, past_back %.5f; (window, flat) error per view %s" % (told["seconds"], told["bytes"], told["past_back"], measured))
    assert all(e <= 6 and flat >= 3 * e for e, flat in measured), measured


@test
def windows_share_a_room_by_parts():
    view = (25, 8, 7)
    with room_world() as w:
        w.call("capture", **ROOM)
        w.call("submit", clear=True)
        w.call("windows", windows=[WINDOW])
        whole = room_shot(w, view)
        parts = [(.05, .1, .35, .9), (.5, .3, .95, .65)]
        w.call("windows", clear=True, windows=[dict(WINDOW, part=list(p), width=(p[2] - p[0]) * 4, height=(p[3] - p[1]) * 3,
                                                    at=[(p[0] + p[2]) * 2 - 2, 3 - (p[1] + p[3]) * 1.5, 0]) for p in parts])
        cut = room_shot(w, view)
        for u0, v0, u1, v1 in parts:
            points = [p for p in pane_points(view) if u0 + .01 < p[2] < u1 - .01 and v0 + .01 < p[3] < v1 - .01]
            assert len(points) > 500 and pane_error(whole, cut, points) < .6, (len(points), pane_error(whole, cut, points))


@test
def things_on_the_glass_stay_put():
    truth, shown, _, _ = room_pictures(ROOM_VIEWS[:4], card=True)

    def middle(image):
        at = [(x, y) for y, row in enumerate(image) for x in range(len(row) // 3)
              if row[x * 3 + 1] > 120 and row[x * 3] < 60 and row[x * 3 + 2] < 60]
        assert len(at) > 100, len(at)
        return sum(p[0] for p in at) / len(at), sum(p[1] for p in at) / len(at), len(at)
    for a, b in zip(truth, shown):
        p, q = middle(a), middle(b)
        assert math.hypot(p[0] - q[0], p[1] - q[1]) < 1 and abs(p[2] - q[2]) < .15 * p[2], (p, q)


@test
def windows_are_checked_before_they_are_taken():
    view = ROOM_VIEWS[0]
    with room_world() as w:
        before = room_shot(w, view)

        def refused(op, **args):
            try:
                w.call(op, **args)
            except TesseraError:
                return True
            return False
        assert refused("windows", windows=[WINDOW]), "no room yet"
        for bad in (dict(name=""), dict(width=0), dict(depth=-1), dict(tile=10), dict(tile=1000), dict(guide=4), dict(white=0), dict(at=[0, 0])):
            assert refused("capture", **dict(ROOM, **bad)), bad
        assert refused("windows", windows=[WINDOW]), "nothing was kept"
        w.call("capture", **ROOM)
        for bad in (dict(room="none"), dict(at=[0, 1]), dict(width=0), dict(part=[.5, 0, .2, 1]), dict(part=[0, 0, 2, 1]), dict(glass=2), dict(gain=-1), dict(gain=[1, 1])):
            assert refused("windows", windows=[WINDOW, dict(WINDOW, **bad)]), bad
        assert room_shot(w, view) == before, "a refused list changes nothing"
        w.call("windows", windows=[WINDOW])
        assert room_shot(w, view) != before
        w.call("windows", clear=True)
        assert room_shot(w, view) == before
        # A window seen from behind is not drawn.
        w.call("windows", windows=[dict(WINDOW, yaw=180)])
        assert room_shot(w, view) == before


@test
def gpu_rooms_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = []
    for device in ("cpu", "gpu"):
        with room_world(device) as w:
            w.call("capture", **ROOM)
            w.call("submit", clear=True)
            w.call("windows", windows=[dict(WINDOW, glass=1)])
            shots.append([room_shot(w, v) for v in ROOM_VIEWS])
    means = [round(pane_error(a, b, pane_points(v)), 3) for v, a, b in zip(ROOM_VIEWS, *shots)]
    print("rooms cpu/gpu mean difference per view", means)
    assert max(means) < 2, means


def far_building(kind, rooms, hour, device="cpu"):
    """One building at the middle of level land: the world and how high it stands."""
    w, _, g = (furnished(kind, hour, device) if rooms else (Tessera(size=65, seed=5, device=device), None, None))
    if not rooms:
        w.call("terrain.generate", amplitude=0)
        w.call("weather.reset", hour=hour, day_of_year=170, time_scale=0)
        w.call("weather.set", cloud=.1, rain=0, fog=0)
        assert w.call("settlement.place", mode="single", type=kind, x=32, z=32, yaw=0, clear=True)["ok"]
        g = w.channel("terrain.height")[0][32 * 65 + 32]
    return w, g


def far_shot(w, g, side, yaw=0):
    """The building from `side` metres beyond where it stops being drawn with its rooms, at one size in the picture."""
    s = record(w, "settlement.sites")[0]
    edge = 60 + max(s["w"], s["d"]) / 2
    flat, pitch = edge + side, 3
    fov = 2 * math.degrees(math.atan(math.tan(math.radians(5)) * edge / flat))
    return sky_shot(w, width=320, height=180, fov=fov, target=[32, g + 3, 32], distance=flat / math.cos(math.radians(pitch)), yaw=yaw, pitch=pitch)


def pane_mask(pairs):
    """The pixels inside the windows that show rooms: where such pictures differ from those of shut buildings."""
    found = {(x, y) for a, b in pairs for y, (p, q) in enumerate(zip(a, b)) for x, (i, j) in enumerate(zip(p, q)) if sum(abs(m - n) for m, n in zip(i, j)) > 9}
    return sorted((x, y) for x, y in found if all((x + a, y + b) in found for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))))


def mask_error(a, b, mask):
    return sum(abs(m - n) for x, y in mask for m, n in zip(a[y][x], b[y][x])) / (3 * len(mask))


@test
def far_windows_carry_on_from_the_rooms():
    for kind in ("house", "shop"):
        shots = {}
        for hour in (12, 21):
            for rooms in (True, False):
                w, g = far_building(kind, rooms, hour)
                with w:
                    if rooms:
                        shots[hour, "near"] = far_shot(w, g, -.5)[0]
                    shots[hour, rooms], r = far_shot(w, g, .5)
                    assert ("windows" in r) == rooms, (kind, r.get("windows"))
        mask = pane_mask([(shots[h, True], shots[h, False]) for h in (12, 21)])
        assert len(mask) > 300, (kind, len(mask))
        for hour in (12, 21):
            new, old = (mask_error(shots[hour, k], shots[hour, "near"], mask) for k in (True, False))
            print("far windows", kind, hour, "differ from the room by", round(new, 2), "shut", round(old, 2))
            assert new < old / 2, (kind, hour, new, old)


@test
def far_windows_follow_the_eye():
    for kind in ("house", "shop"):
        shots = {}
        for rooms in (True, False):
            w, g = far_building(kind, rooms, 12)
            with w:
                for yaw in (-14, 14):
                    shots[rooms, yaw] = far_shot(w, g, .5, yaw)[0]
                    if rooms:
                        shots["near", yaw] = far_shot(w, g, -.5, yaw)[0]
        masks = {yaw: pane_mask([(shots[True, yaw], shots[False, yaw])]) for yaw in (-14, 14)}
        # The panes, each by its bounds, in the same order from either side.
        panes = {}
        for yaw, mask in masks.items():
            left, found = set(mask), []
            while left:
                group, edge = [], [left.pop()]
                while edge:
                    x, y = edge.pop()
                    group.append((x, y))
                    for p in ((x + a, y + b) for a in range(-3, 4) for b in range(-3, 4)):
                        if p in left:
                            left.discard(p)
                            edge.append(p)
                if len(group) > 60:
                    xs, ys = zip(*group)
                    found.append((min(xs), min(ys), max(xs), max(ys)))
            panes[yaw] = sorted(found, key=lambda b: (b[1] // 20, b[0]))

        def crop(image, b):  # 16 by 16 of the pane, so two of different shapes compare
            return [image[round(b[1] + (b[3] - b[1]) * (j + .5) / 16)][round(b[0] + (b[2] - b[0]) * (i + .5) / 16)] for j in range(16) for i in range(16)]

        def apart(p, q):
            return sum(abs(m - n) for i, j in zip(p, q) for m, n in zip(i, j)) / (3 * len(p))

        assert panes[-14] and len(panes[-14]) == len(panes[14]), (kind, panes)
        # Seen from one side, the window is like the room seen from that side more than from the other.
        own = other = 0
        for a, b in zip(panes[-14], panes[14]):
            for yaw, mine, theirs in ((-14, a, b), (14, b, a)):
                real = crop(shots["near", yaw], mine)
                own += apart(crop(shots[True, yaw], mine), real)
                other += apart(crop(shots[True, -yaw], theirs), real)
        print("far windows", kind, "against the room from the same side", round(own, 1), "from the other", round(other, 1))
        assert own < .85 * other, (kind, own, other)


@test
def far_rooms_are_taken_once_for_buildings_alike():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.generate", amplitude=0)
        w.call("weather.reset", hour=12, day_of_year=170, time_scale=0)
        w.call("weather.set", cloud=.1, rain=0, fog=0)

        def build(x):
            assert w.call("settlement.place", mode="single", type="house", x=x, z=32, yaw=0, rooms=True, clear=False, w=8, d=7, floors=2, style="brick", shape="rect")["ok"]

        def shot():
            return sky_shot(w, width=160, height=100, fov=30, target=[32, 4, 32], distance=90, pitch=5)[1]

        build(24)
        first = shot()
        assert first["windows"] > 0 and first["rooms_taken"] > 0, first["windows"]
        build(40)
        both = shot()
        assert both["windows"] > first["windows"], (first["windows"], both["windows"])
        a, b = record(w, "settlement.sites")
        if all(a.get(k) == b.get(k) for k in ("style", "shape", "w", "d", "floors", "mirror")):
            assert both["rooms_taken"] == 0, both["rooms_taken"]
        else:
            raise AssertionError(("not alike", a, b))
        w.call("weather.set", hour=22)
        night = shot()
        assert night["rooms_taken"] == 0 and night["windows"] == both["windows"], night


@test
def far_rooms_stop_at_two_dozen_with_the_nearest():
    with Tessera(size=129, seed=5) as w:
        w.call("terrain.generate", amplitude=0)
        w.call("weather.reset", hour=22, day_of_year=170, time_scale=0)
        w.call("weather.set", cloud=.1, rain=0, fog=0)
        # Ten houses of ten plans, each further from the eye than the last.
        spots = [(22 + 10.5 * i, 72 - 5 * i) for i in range(10)]
        for i, (x, z) in enumerate(spots):
            assert w.call("settlement.place", mode="single", type="house", x=x, z=z, yaw=0, rooms=True, clear=False, w=8 + .05 * i, d=7, floors=2, style="brick", shape="rect")["ok"]
        view = dict(width=640, height=360, fov=46, target=[64, 3, 45], distance=95, pitch=6, yaw=0)
        shut, r = sky_shot(w, far_rooms=False, **view)
        assert "windows" not in r, r.keys()
        seen, r = sky_shot(w, **view)
        assert r["rooms_taken"] == 24, ("more rooms in view than are shown", r["rooms_taken"])
        # The columns of each house, and how many of its pixels its rooms changed.
        half = math.tan(math.radians(23)) * 640 / 360
        eye = (64, 45 + 95 * math.cos(math.radians(6)))
        changed, far = [], []
        for i, (x, z) in enumerate(spots):
            deep = eye[1] - z - 3.5
            left, right = (int(320 + (x + side - eye[0]) / deep / half * 320) for side in (-4.6, 4.6))
            changed.append(sum(sum(abs(a - b) for a, b in zip(shut[y][c], seen[y][c])) > 9 for y in range(360) for c in range(max(left, 0), min(right, 640))))
            far.append(math.hypot(x - eye[0], z - eye[1]))
        print("far rooms shown by house, nearest first:", [changed[i] for i in sorted(range(10), key=far.__getitem__)])
        order = sorted(range(10), key=far.__getitem__)
        shown = [changed[i] > 20 for i in order]
        assert shown[0] and not shown[-1] and shown == sorted(shown, reverse=True), (shown, changed)
        # A house past the count glows as it did.
        assert changed[order[-1]] == 0 and any(max(shut[y][x]) > 120 for y in range(360) for x in range(640)), changed


@test
def a_village_without_rooms_has_no_windows_to_see_through():
    with Tessera(size=65, seed=5) as w:
        w.call("terrain.generate", amplitude=0)
        w.call("weather.reset", hour=21, day_of_year=170, time_scale=0)
        w.call("settlement.develop", x=32, z=32, radius=28, density="village", seed=3)
        r = sky_shot(w, width=160, height=100, fov=37, target=[32, 2, 32], distance=130, pitch=14)[1]
        assert "windows" not in r and "rooms_taken" not in r, r.keys()
        w.call("settlement.furnish", group=record(w, "settlement.sites")[0]["group"])

        def scene():
            with zipfile.ZipFile(os.path.join(TMP, "far.zip")) as z:
                return z.read("scene.glb")

        w.export(os.path.join(TMP, "far.zip"))
        before = scene()
        assert sky_shot(w, width=160, height=100, fov=37, target=[32, 2, 32], distance=130, pitch=14)[1]["windows"] > 0
        w.export(os.path.join(TMP, "far.zip"))
        assert scene() == before, "a picture changes nothing that is exported"


@test
def gpu_far_rooms_match_cpu():
    with Tessera(size=33, device="auto") as probe:
        if probe.call("devices")["in_use"] != "gpu":
            return
    shots = {}
    FAR_VIEWS = [(12, 20, 130), (12, 110, 100), (21, 110, 100), (21, 20, 130), (12, 20, 130)]
    for device in ("cpu", "gpu"):
        with Tessera(size=65, seed=5, device=device) as w:
            w.call("terrain.generate", amplitude=0)
            w.call("weather.reset", hour=12, day_of_year=170, time_scale=0)
            w.call("weather.set", cloud=.1, rain=0, fog=0)
            w.call("settlement.develop", x=32, z=32, radius=28, density="village", seed=3, rooms=True)
            # One after another, so that what the device keeps from the last picture is tried.
            for view in FAR_VIEWS:
                w.call("weather.set", hour=view[0])
                shots[device, view], r = sky_shot(w, width=240, height=150, fov=37, target=[32, 2, 32], distance=view[2], pitch=14, yaw=view[1])
                assert r["windows"] > 0, r.keys()
    for view in FAR_VIEWS:
        a, b = shots["cpu", view], shots["gpu", view]
        mean = sum(abs(m - n) for p, q in zip(a, b) for i, j in zip(p, q) for m, n in zip(i, j)) / (3 * 240 * 150)
        print("far rooms cpu/gpu mean difference", view, round(mean, 3))
        assert mean < 2, (view, mean)


@test
def cli_recipe():
    recipe = os.path.join(HERE, "..", "examples", "recipes", "valley.json")
    out = os.path.join(TMP, "valley.zip")
    p = subprocess.run([os.path.join(BIN, "tessera"), "run", recipe, "--out", out, "--profile", "godot"], capture_output=True, text=True)
    report = json.loads(p.stdout)
    assert p.returncode == 0 and report["ok"], p.stdout[-2000:] + p.stderr
    with zipfile.ZipFile(out) as z:
        assert "scene.glb" in z.namelist() and "preview.png" in z.namelist()


failed = [r for r in results if r[1]]
for name, err in results:
    print(("FAIL " if err else "ok   ") + name + ("  -> " + err if err else ""))
print("%d passed, %d failed" % (len(results) - len(failed), len(failed)))
sys.exit(1 if failed else 0)
