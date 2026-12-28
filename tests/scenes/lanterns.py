"""Lamps on ships: where the host is told they are, where the picture shows them, the light they throw on the sea."""
import base64
import math
import struct
import zlib

from stage import KEEL, SHIP, Measure, open_sea, record, turned

BOW, STERN = [1.5, 3.2, 8], [0, 4, -8]


def told(w, **which):
    """Rows of the lamps the host reads."""
    w.call("present", **which)
    got = w.view("", "lamps")
    flat = list(got[0]) if got else []
    width = got[1][1] if got else 1
    return [flat[i:i + width] for i in range(0, len(flat), width)]


def night(n=97):
    w = open_sea(n, 10, device="cpu")
    w.call("weather.reset", hour=23, day_of_year=350, time_scale=1)
    w.call("weather.set", cloud=1, rain=0, fog=0, humidity=.5, wind_speed=9, wind_dir=.8, lightning=0)
    w.call("hydro.swell", height=1.6, period=6, direction=1.57)
    lamps = [{"name": "bow", "at": BOW, "size": [.5, .5]}, {"name": "stern", "at": STERN, "size": [.5, .5], "color": [1, .3, .2], "lit": "dusk"}]
    ships = [w.call("physics.add", shape="convex", points=SHIP, position=[x, -.2, 40], velocity=[0, 0, 4], lamps=lamps, **KEEL)["id"] for x in (30, 66)]
    return w, ships


def off_the_ship(w, rows):
    """Farthest a lamp is told from where its ship holds it, m. The world curves away by less than a millimetre here."""
    bodies = {b["id"]: b for b in record(w, "physics.bodies")}
    worst, k = 0, {}
    for r in rows:
        b, i = bodies[int(r[13])], k.get(r[13], 0)
        k[r[13]] = i + 1
        worst = max(worst, math.dist(r[:3], [p + d for p, d in zip(b["position"], turned(b["rotation"], (BOW, STERN)[i]))]))
    return worst


def pixels(w, wide, high, **look):
    """Rows of (r, g, b)."""
    data = base64.b64decode(w.call("render.image", width=wide, height=high, encode="base64", fog=0, **look)["png_base64"])
    at, packed = 8, b""
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        packed += data[at + 8:at + 8 + size] if kind == b"IDAT" else b""
        at += 12 + size
    raw, row = zlib.decompress(packed), wide * 3 + 1
    return [[tuple(raw[y * row + 1 + x * 3:y * row + 4 + x * 3]) for x in range(wide)] for y in range(high)]


def seen(at, target, distance, pitch, yaw, fov, wide, high):
    """Where a point lies in a picture, in pixels."""
    a, b = math.radians(yaw), math.radians(pitch)
    back = [math.cos(b) * math.sin(a), math.sin(b), math.cos(b) * math.cos(a)]
    d = [p - t - distance * v for p, t, v in zip(at, target, back)]
    side = [math.cos(a), 0, -math.sin(a)]
    up = [-math.sin(b) * math.sin(a), math.cos(b), -math.sin(b) * math.cos(a)]
    dot = lambda u, v: sum(x * y for x, y in zip(u, v))  # noqa: E731
    deep, scale = -dot(d, back), high / 2 / math.tan(math.radians(fov) / 2)
    return wide / 2 + dot(d, side) / deep * scale, high / 2 - dot(d, up) / deep * scale


def measure():
    out = []
    w, ships = night()
    with w:
        worst = 0
        start = told(w, engines=["physics"])
        for _ in range(60):
            w.tick(.05)
            rows = told(w, engines=["physics"])
            worst = max(worst, off_the_ship(w, rows))
        moved = min(math.dist(a[:3], b[:3]) for a, b in zip(start, rows))
        out += [
            Measure("lamps told off their ships, m", worst, most=2e-3),
            Measure("way the lamps have gone, m", moved, least=5),
            Measure("lamps told", len(rows), least=4, most=4),
        ]
        # The picture shows each where the host is told it is.
        look = dict(target=[48, 2, 50], distance=60, pitch=20, yaw=70, fov=50)
        shot = pixels(w, 480, 300, **look)
        gap = 0
        for r in rows:
            x, y = seen(r[:3], wide=480, high=300, **look)
            near = [(sum(shot[j][i]), i, j) for j in range(int(y) - 5, int(y) + 6) for i in range(int(x) - 5, int(x) + 6)]
            top = max(near)[0]
            lit = [(i + .5, j + .5) for v, i, j in near if v > .9 * top]
            gap = max(gap, math.dist((x, y), [sum(c) / len(lit) for c in zip(*lit)]))
        out.append(Measure("lamps in the picture off where the host is told, pixels", gap, most=1.5))
        # The sea about a ship, with its lamps and without.
        r = rows[0]
        close = dict(target=[r[0] + 4, 0, r[2]], distance=14, pitch=60, yaw=90, fov=40)
        light = []
        for lit in ("always", "never"):
            for i in ships:
                for name in ("bow", "stern"):
                    w.call("physics.lamp", id=i, name=name, lit=lit)
            light.append(sum(((c / 255) ** 2.2) for row in pixels(w, 160, 100, **close) for p in row for c in p))
        out += [
            Measure("light on the sea by the lamps against none", light[0] / light[1], least=1.5),
            Measure("lamps told once they are out", len(told(w)), most=0),
        ]
    return out
