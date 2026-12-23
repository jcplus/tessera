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


def mossy(latitude):
    """Moss on the north wall of a house, m2, and how much damper a bank is than dry land."""
    with flat(65) as w:
        w.call("planet.anchor", latitude=latitude, climate="temperate")
        w.call("settlement.place", mode="single", type="house", x=44, z=32, yaw=0)
        w.call("terrain.brush", tool="lower", x=10, z=32, radius=8, amount=4)
        w.call("hydro.fill", x=10, z=32, level=-.3)
        w.call("flora.moss", cover=.6, kind="cushion_moss")
        damp = w.channel("flora.moss")[0][2::6]
        name = next(m["name"] for m in w.call("present", engines=["settlement"])["meshes"] if "mossy" in m["name"])
        at, facing, colors, tris = (list(w.view(name, part)[0]) for part in ("positions", "normals", "colors", "indices"))
        grown = 0
        for f in range(0, len(tris), 3):
            a, b, c = (at[i * 3:i * 3 + 3] for i in tris[f:f + 3])
            u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
            n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
            area, out = math.hypot(*n), sum(facing[i * 3 + 2] for i in tris[f:f + 3]) / 3
            red, green, blue = (sum(colors[i * 3 + k] for i in tris[f:f + 3]) for k in range(3))
            if out < -.8 and area * .9 < abs(n[2]) and green > red * 1.05 and green > blue * 1.2:
                grown += area / 2
        return grown, max(damp) - damp[60 * 65 + 60]


def creepers():
    """Share of climbers that rise 2.5 m on buildings of many kinds, and how far any blade strays from the lot of its house, m."""
    risen, astray, kinds = 0, 0, ("house", "barn", "chapel", "shop", "apartment", "tower", "keep", "wall")
    for kind in kinds:
        with flat(65) as w:
            w.call("settlement.place", mode="single", type=kind, x=32, z=32, yaw=.4)
            b = record(w, "settlement.sites")[0]
            c, s = math.cos(b["yaw"]), math.sin(b["yaw"])
            u, v = -b["w"] / 4, -b["d"] / 2 - .3  # by the back wall
            w.call("flora.climb", points=[[b["x"] + c * u + s * v, b["z"] - s * u + c * v]], length=7)
            high = 0
            for m in w.call("present", engines=["settlement"])["meshes"]:
                if ".climber." not in m["name"]:
                    continue
                at = list(w.view(m["name"], "positions")[0])
                high = max(high, max(at[1::3]))
                for x, z in zip(at[::3], at[2::3]):
                    x, z = x - b["x"], z - b["z"]
                    astray = max(astray, abs(c * x - s * z) - b["w"] / 2, abs(s * x + c * z) - b["d"] / 2)
            risen += high > 2.5
            if high <= 2.5:
                print("  climber on", kind, "came to", round(high, 2), "m")
    return risen / len(kinds), astray


def measure():
    rise, stray = creepers()
    (dark, bank), (sunny, _) = mossy(50), mossy(-50)
    beside, within = flood()
    wall, ground = rays()
    return [
        Measure("flood beside a house, m", beside, least=.1),
        Measure("flood within its walls, m", within, most=.02),
        Measure("a ray finds the wall of a house", wall, least=1),
        Measure("a ray finds the ground", ground, least=1),
        Measure("way past a crate, m from its middle", obstacle(), least=1.5),
        Measure("speed a ball keeps that hits a person, share", struck(), most=.9),
        Measure("moss on a north wall in the north against one in the south", dark / sunny, least=1.1),
        Measure("damper on a bank than on dry land", bank, least=.15),
        Measure("climbers that rise on buildings of eight kinds, share", rise, least=1),
        Measure("farthest a climber strays from its house, m", stray, most=.8),
        Measure("wooden crate left by a fire, share", burnt(), most=.9, gap="C9"),
    ]
