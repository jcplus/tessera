#!/usr/bin/env python3
"""Lays out the desert beside the highway with the terrain and sand engines.

One sample a metre. The road is graded level, the berms are ridges of the same
ground, and every heap is sand poured until it rests at its own slope.

    python3 tools/bake-desert.py [--look FILE.png]      needs numpy; with --look also pillow
"""
import base64, gzip, json, sys
from pathlib import Path

import numpy as np

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / "bindings/python"))
from tessera import Tessera  # noqa: E402

# Metres in the page: x along the road, z towards the aircraft, the road at 0.
SIZE, WEST, NORTH = 385, -120, -290


def main():
    w = Tessera(engine="world", size=SIZE, seed=1991, device="cpu")
    at = lambda x, z: (x - WEST, z - NORTH)
    line = lambda z, wave, step=8, x0=-118, x1=262, k=.05: [at(x, z + wave * np.sin(x * k + z) + .4 * wave * np.sin(x * k * 2.7)) for x in range(x0, x1, step)]
    w.call("terrain.reset", size=SIZE, height=0)
    w.call("terrain.generate", amplitude=1.5, scale=74, octaves=6)
    w.call("terrain.erode", droplets=26000, strength=.35)
    # What the dozers pushed up, and the tracks along it.
    w.call("terrain.route", tool="ridge", path=line(-43, 1.6), radius=5, soft=.6, amount=.75)
    w.call("terrain.route", tool="ridge", path=line(-58, 2.4), radius=7, soft=.8, amount=.5)
    w.call("terrain.route", tool="channel", path=line(-31, .8), radius=2, soft=.6, amount=-.22)
    w.call("terrain.route", tool="ridge", path=line(-93, .7, x0=60), radius=5, soft=.5, amount=.85)
    w.call("terrain.route", tool="channel", path=line(-86, .6, x0=60), radius=2, soft=.6, amount=-.25)
    w.call("terrain.route", tool="channel", path=line(20.5, .9), radius=2, soft=.7, amount=-.55)
    w.call("terrain.region", tool="level", path=[at(x, z) for x, z in [(-119, -11.5), (263, -11.5), (263, 16.5), (-119, 16.5)]], target=-.22, radius=3, soft=.5)
    w.call("terrain.region", tool="level", path=[at(x, z) for x, z in [(143, -95), (157, -95), (157, -86), (143, -86)]], target=.8, radius=3, soft=.6)
    w.call("sand.lay", where="all", depth=3)
    heaps = [(7.5, -24, 1.2, .8), (30, 21, 7, 1.6), (-9, 23, 9, 1.8), (55, 24, 6, 1.4), (137.5, -97, 15, 1.4), (133, -98.5, 6, 1), (142.4, -99, 3, .9),
             (162, -101, 5, 1.2), (118, -99, 11, 1.4), (150, -60, 6, 1.6), (139, -52, 4, 1.4), (168, -66, 7, 1.5), (91, -30, 5, 1.2)]
    for x, z, volume, radius in heaps:
        X, Z = at(x, z)
        w.call("sand.pour", x=X, z=Z, volume=volume, radius=radius, moisture=.12)
    w.call("sand.simulate", until="settled", max_seconds=60)
    z, x = np.mgrid[0:SIZE, 0:SIZE]
    points = np.stack([x.ravel(), z.ravel()], 1).tolist()
    got = w.call("terrain.sample", points=points)
    rows = got if isinstance(got, list) else next(v for v in got.values() if isinstance(v, list))
    h = np.array([r if isinstance(r, (int, float)) else r.get("height", r.get("y")) if isinstance(r, dict) else r[-1] for r in rows], "f4").reshape(SIZE, SIZE)
    # Millimetres, each as its step from the one before.
    mm = np.round(h * 1000).astype("<i2")
    d = mm.copy()
    d[:, 1:] = mm[:, 1:] - mm[:, :-1]
    # Low bytes apart from high ones: they pack far better.
    data = gzip.compress(np.frombuffer(d.tobytes(), "u1").reshape(-1, 2).T.tobytes(), 9, mtime=0)
    out = {"size": SIZE, "west": WEST, "north": NORTH, "data": base64.b64encode(data).decode()}
    (here.parent / "data/desert.json").write_text(json.dumps(out, separators=(",", ":")))
    print(f"heights {h.min():.2f} .. {h.max():.2f} m, {len(out['data']) / 1e3:.0f} kB; road {h[290 - 8:290 + 14, 20:360].min():.2f} .. {h[290 - 8:290 + 14, 20:360].max():.2f}")
    if "--look" in sys.argv:
        from PIL import Image
        gx, gz = np.gradient(h, axis=1), np.gradient(h, axis=0)
        Image.fromarray(np.clip(128 + 260 * (gx + gz), 0, 255).astype("u1")).resize((770, 770)).save(sys.argv[sys.argv.index("--look") + 1])


main()
