"""Ships and shot at sea: what a salvo costs, what it hits, ships that leave the map, lightning over water, and
what the host is told of numbers and booms."""
import math

from stage import KEEL, SHIP, Measure, lean, open_sea, record, turned

from tessera import Tessera


def shot(w, position, velocity, radius=.16):
    return w.call("physics.add", shape="sphere", radius=radius, material="metal", position=position, velocity=velocity)["id"]


def fleet(w):
    for i in range(7):
        w.call("physics.add", shape="convex", points=SHIP, position=[24 + 36 * (i % 4), -.2, 40 + 50 * (i // 4)], **KEEL)


def salvo():
    """Time the bodies take with ten shells in the air against that without."""
    spent = []
    for shells in (0, 10):
        with open_sea(161, 10) as w:
            fleet(w)
            w.call("simulate", seconds=2, dt=.05)
            each = []
            for _ in range(12):
                ids = [shot(w, [10 + 14 * i, 30, 20], [0, 5, 55]) for i in range(shells)]
                each.append(w.call("simulate", seconds=.05, dt=.05)["tick_ms"]["physics"])
                for i in ids:
                    w.call("physics.remove", id=i)
            spent.append(min(each))
    print("  7 ships %.2f ms, with 10 shells %.2f ms" % tuple(spent))
    return spent[1] / spent[0]


def unmoved():
    """How far a shell that flies past at a distance shifts the way of a ship, m."""
    ways = []
    for shell in (False, True):
        with open_sea(97, 10) as w:
            w.call("physics.add", shape="convex", points=SHIP, position=[30, -.2, 30], velocity=[0, 0, 5], **KEEL)
            if shell:
                shot(w, [80, 40, 20], [0, 10, 40])
            w.call("simulate", seconds=1.5, dt=.05)
            ways.append(record(w, "physics.bodies")[0]["position"])
    return math.dist(*ways)


def struck():
    """Shells of many speeds fired at the side of a ship: how many do not strike it, how far the worst blow is told
    from the plank, m, and how many come out on the other side."""
    missed = through = 0
    worst = 0
    for speed in (20, 55, 90, 200, 400, 800):
        for z in (28, 32, 35):
            with open_sea(65, 10) as w:
                b = w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 32], **KEEL)["id"]
                ball = shot(w, [24, .6, z], [speed, 9.81 * 5 / speed / 2, 0])
                hit = None
                for _ in range(16):
                    w.tick(.05)
                    if "physics.contacts" in w.call("record")["records"]:
                        hit = next((c for c in record(w, "physics.contacts") if {c["body"], c["id"]} == {b, ball} and c["with"] == "body"), None)
                    if hit:
                        break
                missed += hit is None
                bodies = {o["id"]: o for o in record(w, "physics.bodies")}
                through += bodies[ball]["position"][0] > 32
                if hit:
                    # The side stands 2.4 to 2.75 m off the middle at this height.
                    worst = max(worst, 32 - 2.75 - hit["point"][0], hit["point"][0] - 32 + 2.2)
    return missed, worst, through


def beyond(kind, seconds=60):
    """A ship that sails off the map: how far beyond, m; its lowest place, m; its greatest lean, degrees."""
    with open_sea(65, 14, kind) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 40], velocity=[0, 0, 6], **KEEL)
        w.call("physics.force", id=b["id"], force=[0, 0, b["mass"] * .5], turns=True)
        low, leant = 0, 0
        for _ in range(seconds):
            w.call("simulate", seconds=1, dt=.05)
            b = record(w, "physics.bodies")[0]
            low, leant = min(low, b["position"][1]), max(leant, lean(b))
        return b["position"][2] - 64, low, leant


def lightning():
    """How far lightning ends from the surface of the sea, and from the ground of an island, m."""
    n, out = 65, []
    with Tessera(size=n, seed=1) as w:
        w.call("channel", name="terrain.height", values=[max(-10, 6 - .6 * math.hypot(x - 48, z - 32)) for z in range(n) for x in range(n)])
        w.call("hydro.fill", x=5, z=5, level=0)
        w.call("weather.set", wind_speed=12)
        w.call("simulate", seconds=1, dt=.05)
        for x, water in ((12, True), (48, False)):
            top = w.call("world.sample", points=[[x, 32]])["points"][0]
            told = w.call("weather.strike", x=x, z=32)["foot"][1]
            out.append(abs(told - top[1 if water else 0]))
    return out


def numbers():
    """How often a number comes back after its body has gone, also in a world loaded from a save."""
    with Tessera(size=33, seed=1) as w, Tessera(size=33, seed=1) as again:
        add = lambda of: of.call("physics.add", position=[16, 5, 16])["id"]  # noqa: E731
        seen = []
        for _ in range(3):
            seen.append(add(w))
            w.call("physics.remove", id=seen[-1])
        again.call("load", data=w.call("save"))
        loaded = add(again)
        seen.append(add(w))
        return len(seen) - len(set(seen)) + (loaded in seen[:3])


def booms():
    """The widest a boom told is off what drives best, radians, and whether it lies to leeward in every wind."""
    off, lee = 0, True
    with open_sea(65, 10) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 32], sail={"area": 60}, **KEEL)["id"]
        for degrees in (60, 100, 150, -60, -100, -150):  # off the bow, from port above 0; the bow points to +z
            a = math.radians(degrees)
            w.call("weather.set", wind_speed=10, wind_dir=math.atan2(-math.cos(a), -math.sin(a)))
            w.tick(.05)
            s = record(w, "physics.bodies")[0]["sail"]
            boom = s.get("boom", 9)
            best = max(abs(a) - math.asin(.25), abs(a) / 2)
            off = max(off, abs(abs(boom) - min(best, math.pi / 2)))
            lee = lee and boom * degrees < 0  # wind from port swings it to starboard
        w.call("physics.sail", id=b, trim=.6)
        w.tick(.05)
        off = max(off, abs(abs(record(w, "physics.bodies")[0]["sail"].get("boom", 9)) - .6))
    return off, lee


def measure():
    missed, worst, through = struck()
    water, land = lightning()
    off, lee = booms()
    out = [
        Measure("time of the bodies with ten shells against without", salvo(), most=1.5),
        Measure("shift of a ship by a shell that passes far off, m", unmoved(), most=0),
        Measure("shells at 20 to 800 m/s that miss a ship they are fired at", missed, most=0),
        Measure("shells that come out on the other side", through, most=0),
        Measure("blow told off the side of the ship, m", worst, most=.4),
        Measure("lightning off the surface of the sea, m", water, most=.1),
        Measure("lightning off the ground of an island, m", land, most=.1),
        Measure("numbers of bodies used twice", numbers(), most=0),
        Measure("boom off its best, radians", off, most=.1),
        Measure("booms to leeward", lee, least=1),
    ]
    for kind in ("sea", "wall"):
        far, low, leant = beyond(kind)
        out += [
            Measure("way beyond the map, %s, m" % kind, far, least=60),
            Measure("lowest beyond the map, %s, m" % kind, low, least=-2),
            Measure("lean beyond the map, %s, degrees" % kind, leant, most=35),
        ]
    return out
