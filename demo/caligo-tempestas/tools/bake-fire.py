#!/usr/bin/env python3
"""Works out the fires of the demo with the fire engine and packs them for the page.

Each is a run of boxes of air: smoke, heat and flame. The engine lights slow
fires only, so a blast is begun by laying a cloud of hot fuel into its saved
state; burning, swelling, rising and curling are then the engine's.

    python3 tools/bake-fire.py [name ...]      needs numpy; with --look DIR also pillow
"""
import base64, gzip, json, sys, time
from pathlib import Path

import numpy as np

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / "bindings/python"))
from tessera import Tessera  # noqa: E402

SMOKE, HEAT, FUEL, BURN = 4, 5, 6, 7


class Air:
    """One fire in still ground, its air open to change between steps."""

    def __init__(self, kw, wind=0.0, smoke=1.0, seconds=0.0, detail=2.0, radius=1.0):
        self.w = Tessera(engine="world", size=129, seed=4, device="auto")
        self.w.call("weather.set", wind_speed=wind, wind_dir=0, rain=0, cloud=1)
        self.w.call("fire.light", kind="blaze", x=64, z=64, y=0, kw=kw, radius=radius, smoke=smoke, seconds=seconds, detail=detail)
        self.w.call("fire.simulate", seconds=0.02)

    def _plume(self, o):
        if isinstance(o, dict):
            if "air" in o:
                return o
            o = list(o.values())
        for v in o if isinstance(o, list) else ():
            if (found := self._plume(v)) is not None:
                return found
        return None

    def read(self):
        self.state = self.w.call("save")
        p = self.plume = self._plume(self.state)
        nx, ny, nz = (int(v) for v in p["cells"])
        self.cell, self.at = p["cell"], p["at"]
        self.a = np.frombuffer(base64.b64decode(p["air"]), "<f4").reshape(nz, ny, nx, 8).copy()
        z, y, x = np.mgrid[0:nz, 0:ny, 0:nx]
        self.x, self.y, self.z = ((g + .5) * self.cell + o - c for g, o, c in ((x, self.at[0], 64), (y, self.at[1], 0), (z, self.at[2], 64)))
        return self.a

    def write(self):
        open_ = self.a[..., 3:4] < .5
        self.a[..., [0, 1, 2, 4, 5, 6, 7]] *= open_
        self.plume["air"] = base64.b64encode(self.a.astype("<f4").tobytes()).decode()
        self.plume["fastest"] = float(max(1, np.abs(self.a[..., :3]).max()))
        self.w.call("load", data=self.state)

    def run(self, seconds):
        self.w.call("fire.simulate", seconds=seconds)
        return self.read()


def lumps(air, seed, count, spread, size, squash=.7):
    """A cloud of overlapping balls, 1 inside, soft at the rim."""
    rng = np.random.default_rng(seed)
    out = np.zeros(air.x.shape, "f4")
    for i in range(count):
        turn, r, up = rng.uniform(0, 2 * np.pi), spread * np.sqrt(rng.uniform(0, 1)), rng.uniform(.1, 1)
        c, s = (r * np.cos(turn), up * spread * squash + .4, r * np.sin(turn)), size * rng.uniform(.6, 1.25)
        d = np.sqrt((air.x - c[0]) ** 2 + (air.y - c[1]) ** 2 + (air.z - c[2]) ** 2)
        out = np.maximum(out, np.clip((s - d) / (.45 * s) + .5, 0, 1))
    return out


def noise(air, seed, metres):
    """Smooth random numbers, -1 to 1, that change over so many metres."""
    rng = np.random.default_rng(seed)
    at = [g / metres + 64 for g in (air.z, air.y, air.x)]
    low = [np.floor(v).astype(int) for v in at]
    f = [v - i for v, i in zip(at, low)]
    f = [v * v * (3 - 2 * v) for v in f]
    table = rng.uniform(-1, 1, (32, 32, 32)).astype("f4")
    out = 0
    for e in range(8):
        part = 1
        for k in range(3):
            part = part * (f[k] if e >> k & 1 else 1 - f[k])
        out = out + part * table[tuple((low[k] + (e >> k & 1)) % 32 for k in range(3))]
    return out


def frames(air, times, each=None):
    """Runs through the times and takes the air at each: smoke in 1/m, heat, flame."""
    out, now = [], 0.0
    for to in times:
        while now < to - 1e-6:
            step = min(to - now, .1 if each else 1.0)
            if each:
                air.read(), each(air, now), air.write()
            air.run(step)
            now += step
        a = air.read()
        assert np.isfinite(a).all(), "the flow broke down"
        out.append(a[..., [SMOKE, HEAT, BURN]].copy())
    return np.array(out)


def burst():
    # 20 MW sets cells of half a metre; the light under it goes out at once.
    air = Air(20000, seconds=.02, smoke=6)
    air.read()
    ball = lumps(air, 5, 15, 1.9, 1.25)
    r = np.sqrt(air.x ** 2 + air.y ** 2 + air.z ** 2) + 1e-3
    ragged = np.clip(1 + .9 * noise(air, 1, 1.1) + .6 * noise(air, 2, .6), .05, 2.4)
    air.a[..., FUEL] = 7600 * ball * ragged
    air.a[..., HEAT] = .7 * ball
    air.a[..., SMOKE] = 1.1 * ball * ragged
    # Thrown outwards, faster in some directions than in others.
    streak = 1 + .55 * noise(air, 3, 1.6)
    for i, g in enumerate((air.x, air.y, air.z)):
        air.a[..., i] += ball * (12 * g / r * streak + 9 * noise(air, 10 + i, 1.7) + 6 * noise(air, 20 + i, .8))
    air.write()
    times = np.concatenate([np.arange(1, 13) * .06, .72 + np.arange(1, 25) * .16])

    def stir(air, now):
        # The air about a blast is not still: gusts of a metre or three keep breaking the cloud up.
        hot = np.clip(air.a[..., HEAT] * 4, 0, 1)
        for i in range(3):
            air.a[..., i] += hot * 1.5 * noise(air, 60 + i + 3 * int(now * 10), 2.6)

    return air, times, frames(air, times, stir)


def jet():
    air = Air(9000, seconds=.02, smoke=6)

    def feed(air, now):
        power = np.clip(now / .15, .4, 1) * np.clip((3.3 - now) / 1.6, 0, 1)
        gust = 1 + .25 * np.sin(now * 23) + .2 * np.sin(now * 37 + 1)
        core = np.clip(1.5 - np.sqrt(air.x ** 2 + air.z ** 2) / .6, 0, 1) * (air.y < 1.8)
        air.a[..., FUEL] += 2600 * core * power * gust
        air.a[..., HEAT] = np.maximum(air.a[..., HEAT], .7 * core * (power > .05))
        air.a[..., 1] = np.maximum(air.a[..., 1], 21 * core * power * gust)
        air.a[..., SMOKE] += .3 * core * power
        # What leaves a hatch is torn from the start.
        near = np.clip(1.6 - np.sqrt(air.x ** 2 + air.z ** 2) / 2.4, 0, 1) * (air.y < 14) * power
        for i in (0, 2):
            air.a[..., i] += near * 6 * noise(air, 40 + i + int(now * 20) * 3, 1.5)
        air.a[..., 1] += near * 5 * noise(air, 41 + int(now * 20) * 3, 1.2)

    times = np.arange(1, 33) * .15
    return air, times, frames(air, times, feed)


def wreck():
    air = Air(9000, wind=7, smoke=9, radius=1.7)
    air.run(14)
    times = np.arange(1, 41) * .1
    out = frames(air, times)
    # The last second runs into what went before the first, so that it can go round.
    n = 10
    for i in range(n):
        s = (i + 1) / (n + 1)
        out[-n + i] = out[-n + i] * (1 - s) + out[i] * s
    return air, times[n:] - times[n - 1], out[n:]


def dust():
    """A small shell in dry ground: earth thrown up in a crown, next to no fire."""
    air = Air(20000, seconds=.02, smoke=6)
    air.read()
    heap = lumps(air, 11, 12, 1.5, .95, .5)
    ragged = np.clip(1 + .9 * noise(air, 31, 1.0) + .6 * noise(air, 32, .6), .05, 2.4)
    air.a[..., FUEL] = 0
    air.a[..., HEAT] = .10 * heap
    air.a[..., SMOKE] = 1.5 * heap * ragged
    r = np.sqrt(air.x ** 2 + air.z ** 2) + 1e-3
    streak = np.clip(1 + .9 * noise(air, 33, 1.3), .15, 2.2)
    for i, g in ((0, air.x / r), (2, air.z / r)):
        air.a[..., i] += heap * (7 * g * streak + 5 * noise(air, 40 + i, 1.4))
    air.a[..., 1] += heap * (17 * streak + 6 * noise(air, 41, .9))
    air.write()
    times = np.concatenate([np.arange(1, 13) * .06, .72 + np.arange(1, 21) * .2])

    def stir(air, now):
        thick = np.clip(air.a[..., SMOKE] * 8, 0, 1)
        for i in range(3):
            air.a[..., i] += thick * .9 * noise(air, 90 + i + 3 * int(now * 10), 2.2)

    return air, times, frames(air, times, stir)


# The last is for the desert; the page keeps it apart from the fires of the valley.
KINDS = {"burst": burst, "jet": jet, "wreck": wreck, "dust": dust}


def pack(name, air, times, a, most=(64, 80, 56)):
    """Cuts the box to where something is and thins it to at most so many cells."""
    # One gram of smoke takes 8.7 m2 out of a beam.
    dark, heat, flame = a[..., 0] * 8.7, a[..., 1], a[..., 2]
    seen = (dark > .02).any(0) | (heat > .02).any(0)
    seen[:, 0] = True
    span = []
    for axis in range(3):
        hit = np.where(seen.any(tuple(i for i in range(3) if i != axis)))[0]
        span.append((max(0, hit[0] - 1), min(seen.shape[axis], hit[-1] + 2)))
    span[1] = (int(np.argmax(air.y[0, :, 0] > 0)), span[1][1])
    box = tuple(slice(*s) for s in span)
    lo = [float((air.x[0, 0], air.y[0, :, 0], air.z[:, 0, 0])[i][span[2 - i][0]] - air.cell / 2) for i in range(3)]
    n = [span[2][1] - span[2][0], span[1][1] - span[1][0], span[0][1] - span[0][0]]
    size = [v * air.cell for v in n]
    to = [int(min(v, m)) for v, m in zip(n, most)]

    def fit(v):
        v = v[(slice(None),) + box]
        for axis, (have, want) in zip((3, 2, 1), zip(n, to)):
            if want < have:
                at = (np.arange(want) + .5) * have / want - .5
                i = np.clip(np.floor(at).astype(int), 0, have - 2)
                f = (at - i).reshape([-1 if k == axis else 1 for k in range(4)])
                v = np.take(v, i, axis) * (1 - f) + np.take(v, i + 1, axis) * f
        return v

    def bytes_of(v, low=0):
        b = np.clip(np.round(v * 255), 0, 255).astype("u1")
        return np.where(b <= low, 0, b)

    # Square roots keep thin smoke and dim flame apart from none.
    parts = [bytes_of(np.sqrt(np.clip(fit(dark) / 40, 0, 1)), 5), bytes_of(fit(heat) / .8, 3), bytes_of(np.sqrt(np.clip(fit(flame) / 1500, 0, 1)), 5)]
    # What stays the same from one box to the next packs to almost nothing.
    planes = []
    for p in parts:
        p = p & 0xfc
        d = p.copy()
        d[1:] = p[1:] - p[:-1]
        planes.append(d)
    data = gzip.compress(np.stack(planes).tobytes(), 9, mtime=0)
    return {"cells": to, "at": [round(v, 3) for v in lo], "size": [round(float(v), 3) for v in size], "times": [round(float(t), 3) for t in times],
            "dark": 40, "heat": .8, "flame": 1500, "data": base64.b64encode(data).decode()}, parts


def look(folder, name, parts, times):
    from PIL import Image
    pick = np.linspace(0, len(times) - 1, 10).astype(int)
    row = []
    for i in pick:
        smoke, heat, flame = (p[i].astype("f4") / 255 for p in parts)
        depth = np.exp(-np.cumsum(smoke ** 2 * 6, 0))
        hot = (heat ** 2 * depth).sum(0) * .5
        grey = (smoke ** 2 * 6 * depth).sum(0) * .35
        im = np.stack([grey + hot, grey + hot * .5, grey + hot * .15], -1)[::-1]
        row.append(np.pad(im, ((1, 1), (1, 1), (0, 0)), constant_values=.5))
    im = Image.fromarray((np.clip(np.concatenate(row, 1), 0, 1) * 255).astype("u1"))
    im.resize((im.width * 3, im.height * 3), Image.BICUBIC).save(Path(folder) / f"{name}.png")


def main():
    args = sys.argv[1:]
    folder = args.pop(args.index("--look") + 1) if "--look" in args else None
    names = [a for a in args if a != "--look"] or list(KINDS)
    data = here.parent / "data"
    data.mkdir(exist_ok=True)
    for name in names:
        began = time.time()
        air, times, a = KINDS[name]()
        k, parts = pack(name, air, times, a)
        print(name, k["cells"], "x", len(times), "at", k["at"], "size", k["size"], f"{len(k['data']) / 1e6:.2f} MB, smoke {a[..., 0].max() * 8.7:.1f}/m, heat {a[..., 1].max():.2f}, flame {a[..., 2].max():.0f}, {time.time() - began:.0f} s", flush=True)
        if folder:
            look(folder, name, parts, times)
        # A file for each, so that they can be worked out side by side.
        (data / f"{'desert' if name == 'dust' else 'fire'}-{name}.json").write_text(json.dumps(k, separators=(",", ":")))


main()
