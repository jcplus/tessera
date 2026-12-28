"""Snow and still water that things meet: how a body that ploughs snow is slowed and what it throws up, what a tree
lets fall when it is struck, and what a stone that falls into a pool leaves of waves, light and foam."""
import math

from stage import Measure, record

from tessera import Tessera, TesseraError


def told(w, name):
    """A record that is there only once something has happened."""
    try:
        return record(w, name)
    except TesseraError:
        return None


def winter(w):
    w.call("terrain.reset", height=2)
    w.call("weather.reset", day_of_year=20, hour=10, time_scale=0)
    w.call("weather.set", temperature=-8, rain=.8, wind_speed=1)
    w.call("weather.advance", hours=20)
    w.call("weather.set", rain=0)
    w.call("effects.reset")
    w.tick(1 / 60)


def ploughed():
    """How many patches of snow a thrown ball ploughs, most lumps in the air, and how far it lies from where the snow bears it."""
    with Tessera(size=65, seed=5) as w:
        winter(w)
        ball = w.call("physics.add", shape="sphere", radius=.3, position=[24, 2.6, 32.5], mass=60)["id"]
        w.call("physics.impulse", id=ball, impulse=[300, 0, 0])
        most = 0
        for _ in range(300):
            w.tick(1 / 60)
            most = max(most, (told(w, "effects.snow") or {}).get("flying", 0))
        x, y, z = w.view("physics.poses")[0][1:4]
        firm = w.channel("terrain.firm")[0][round(z) * 65 + round(x)]
        return w.call("terrain.stats")["ploughed"], most, abs(y - .3 - firm)


def struck():
    """Falls of snow from a spruce that a ball hits, and those from one it only passes."""
    out = []
    for z in (32, 38):
        with Tessera(size=65, seed=5) as w:
            winter(w)
            w.call("flora.plant", points=[[32, 32]], kind="spruce", size=8)
            ball = w.call("physics.add", shape="sphere", radius=.4, position=[29, 4, z], mass=80)["id"]
            w.call("physics.impulse", id=ball, impulse=[900, 0, 0])
            falls = 0
            for _ in range(120):
                w.tick(1 / 60)
                falls += len(told(w, "flora.shed") or [])
            out.append(falls)
    return out


def fallen():
    """How far the light on the bed is from what came in, the brightest spot, the most foam, and the share of the waves
    still there after eight seconds."""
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
        off = bright = foam = high = late = 0
        for k in range(480):
            w.tick(1 / 60)
            if k % 6:
                continue
            (up, shape), (gleam, _) = w.view("hydro.ripples"), w.view("hydro.gleam")
            up, sun, white = up[::shape[1]], gleam[::2], gleam[1::2]
            off, bright, foam = max(off, abs(sum(sun) / len(sun) - 1)), max(bright, max(sun)), max(foam, max(white))
            late = math.sqrt(sum(v * v for v in up) / len(up))
            high = max(high, late)
        return off, bright, foam, late / high


def measure():
    pushed, lumps, off = ploughed()
    hit, passed = struck()
    lost, bright, foam, left = fallen()
    return [
        Measure("patches of snow that a thrown ball ploughs", pushed, least=8),
        Measure("lumps it throws up at most", lumps, least=200),
        Measure("from where the snow bears it to where it lies, m", off, most=.05),
        Measure("falls from a spruce that is struck", hit, least=8),
        Measure("falls from one that is passed by", passed, most=0),
        Measure("light on the bed made or lost", lost, most=.02),
        Measure("brightest spot that the waves gather, times flat water", bright, least=1.5),
        Measure("most foam where the stone fell", foam, least=.2, most=1),
        Measure("share of the waves left after eight seconds", left, most=.3),
    ]
