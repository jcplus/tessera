"""Things that meet on land: water and walls, people and what lies or rolls in their way, fire and wood."""
import math

from stage import Measure, record

from tessera import Tessera


def flat(n, **kw):
    w = Tessera(size=n, seed=2, **kw)
    w.call("channel", name="terrain.height", fill=0)
    return w


def flood():
    """Depth of a flood beside a house and within its walls, m."""
    n = 65
    with flat(n) as w:
        w.call("settlement.place", mode="single", type="house", x=32, z=32)
        w.call("hydro.edge", side="all", kind="wall")
        w.call("channel", name="hydro.depth", values=[1.0 if x < 20 else 0.0 for z in range(n) for x in range(n)])
        w.call("simulate", seconds=30, dt=.05)
        d, _ = w.channel("hydro.depth")
        return d[32 * n + 24], d[32 * n + 32]


def rays():
    """Does a ray find the wall of a house, and the ground?"""
    with flat(65) as w:
        w.call("settlement.place", mode="single", type="house", x=32, z=32)
        return [float(w.call("world.raycast", origin=o, direction=d).get("kind") == kind) for o, d, kind in (([32, 1.5, 5], [0, 0, 1], "building"), ([10, 5, 10], [0, -1, 0], "ground"))]


def obstacle():
    """How near a way across a place passes to the middle of a crate that lies on it, m."""
    with flat(49) as w:
        w.call("physics.add", size=[3, 2, 3], position=[24, 1, 24], material="stone")
        w.call("simulate", seconds=1, dt=.05)
        way = w.call("navigation.path", **{"from": [8, 24], "to": [40, 24]})["points"]
        return min(math.hypot(x - 24, z - 24) for x, y, z in way)


def struck():
    """Share of its speed a ball keeps on a line through a person, against one that meets nobody."""
    def run(there):
        with flat(49) as w:
            if there:
                w.call("people.spawn", x=24, z=24)
                x, _, z = record(w, "people.agents")[0][:3]
            else:
                x, z = 24, 24
            w.call("physics.add", shape="sphere", radius=.4, material="metal", position=[x, 1, z - 4], velocity=[0, 0, 30])
            w.call("simulate", seconds=.3, dt=.05)
            return math.hypot(*record(w, "physics.bodies")[0]["velocity"])
    return run(True) / run(False)


def burnt():
    """Share of a wooden crate that is left after two minutes on a fire."""
    with flat(33) as w:
        b = w.call("physics.add", size=[.5, .5, .5], position=[16, .3, 16])
        w.call("fire.light", x=16, z=16)
        w.call("simulate", seconds=20, dt=.1)
        left = record(w, "physics.bodies")
        return left[0]["mass"] / b["mass"] if left else 0


def measure():
    beside, within = flood()
    wall, ground = rays()
    return [
        Measure("flood beside a house, m", beside, least=.1),
        Measure("flood within its walls, m", within, most=.02),
        Measure("a ray finds the wall of a house", wall, least=1),
        Measure("a ray finds the ground", ground, least=1),
        Measure("way past a crate, m from its middle", obstacle(), least=1.5),
        Measure("speed a ball keeps that hits a person, share", struck(), most=.9),
        Measure("wooden crate left by a fire, share", burnt(), most=.9, gap="C9"),
    ]
