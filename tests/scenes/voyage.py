"""Wind, sail and helm on a ship; and how it takes the ground."""
import math

from stage import KEEL, SHIP, Measure, lean, open_sea, record, turned

from tessera import Tessera

AIR, WATER = 1.2, 1000


def adrift(speed=15, seconds=90):
    """A raft in a steady wind on water too shallow for waves: speed against the balance of the drag of air and
    water, and how far off the way of the wind it goes, degrees."""
    toward = .4
    with open_sea(129, .29, "wall") as w:
        w.call("weather.set", wind_speed=speed, wind_dir=toward)
        w.call("planet.configure", ocean_current=[0, 0])
        w.call("physics.add", size=[1.9, .2, 1.9], position=[20, .02, 40], rotation=[0, -math.sin(toward / 2), 0, math.cos(toward / 2)], material="wood")
        w.call("simulate", seconds=seconds, dt=.05)
        x, _, z = record(w, "physics.bodies")[0]["velocity"]
        ratio = math.sqrt(AIR * 1.1 * .4 / (WATER * 1.45 * .6))
        return math.hypot(x, z) / (speed * (.5 / 10) ** .14 * ratio / (1 + ratio)), math.degrees(math.atan2(z, x) - toward)


def sailing(heading, seconds=40):
    """Speed made good along the bow under sail alone, m/s, `heading` degrees off the way the wind blows."""
    n = 193
    a = math.radians(heading)
    with open_sea(n, 10, device="auto") as w:
        w.call("weather.set", wind_speed=9, wind_dir=math.pi / 2)  # blows towards +z
        q = [0, math.sin(a / 2), 0, math.cos(a / 2)]
        b = w.call("physics.add", shape="convex", points=SHIP, position=[96, -.2, 96], rotation=q, density=300, sail={"area": 200, "at": [0, 8, 0]}, **KEEL)
        w.call("simulate", seconds=seconds, dt=.05)
        b = record(w, "physics.bodies")[0]
        bow = [math.sin(a), 0, math.cos(a)]
        gone = [p - q for p, q in zip(b["position"], [96, 0, 96])]
        return sum(p * q for p, q in zip(gone, bow)) / seconds, b


def under_helm(dt, seconds=20, angle=.5):
    """A lasting push astern and a rudder, set once: the way, sampled each second."""
    with open_sea(161, 10) as w:
        w.call("weather.set", wind_speed=0)
        b = w.call("physics.add", shape="convex", points=SHIP, position=[60, -.2, 50], velocity=[0, 0, 5], rudder={"area": 4, "angle": angle}, **KEEL)
        w.call("physics.force", id=b["id"], force=[0, 0, b["mass"] * .8], at=[0, 0, -9], turns=True)
        way = []
        for _ in range(seconds):
            w.call("simulate", seconds=1, dt=dt)
            way.append(record(w, "physics.bodies")[0]["position"])
        return way


def steady():
    """How far the ways worked in steps of 0.025 and 0.05 s are apart, as a share of their length; and how far the
    ship swings to port and to starboard, m."""
    a, b = under_helm(.025), under_helm(.05)
    long = sum(math.dist(p, q) for p, q in zip(a, a[1:]))
    return max(math.dist(p, q) for p, q in zip(a, b)) / long, b[-1][0] - 60, under_helm(.05, angle=-.5)[-1][0] - 60


def aground():
    """A ship that lies on a slope of 6 degrees: its lean against that of the ground, degrees."""
    n, s = 65, math.tan(math.radians(6))
    with Tessera(size=n, seed=1) as w:
        w.call("channel", name="terrain.height", values=[x * s for z in range(n) for x in range(n)])
        w.call("physics.add", shape="convex", points=SHIP, position=[32, 32 * s + 1.8, 32])
        w.call("simulate", seconds=12, dt=.05)
        b = record(w, "physics.bodies")[0]
        up = turned(b["rotation"], [0, 1, 0])
        k = math.hypot(s, 1)
        return math.degrees(math.acos(min(1, (up[0] * -s + up[1]) / k)))


def beached(turns=10, speeds=10):
    """Boxes run onto a slope at a hundred angles and speeds: how many end upside down, and the deepest corner, m."""
    n, s = 65, math.tan(math.radians(6))
    over, deep = 0, 0
    for i in range(turns):
        with Tessera(size=n, seed=1) as w:
            w.call("channel", name="terrain.height", values=[x * s for z in range(n) for x in range(n)])
            for j in range(speeds):
                yaw, v, way = i * math.pi / turns + .1, .8 * (j + 1), j * 2 * math.pi / speeds
                x, z = 8 + 12 * (j % 5), 16 + 30 * (j // 5)
                w.call("physics.add", size=[2, 1.2, 5], position=[x, x * s + 1.5, z], rotation=[0, math.sin(yaw / 2), 0, math.cos(yaw / 2)],
                       velocity=[v * math.cos(way), 0, v * math.sin(way)])
            w.call("simulate", seconds=6, dt=.05)
            for b in record(w, "physics.bodies"):
                over += lean(b) > 60
                x, y, z = b["position"]
                for c in ((p, q, r) for p in (-1, 1) for q in (-.6, .6) for r in (-2.5, 2.5)):
                    o = turned(b["rotation"], c)
                    deep = max(deep, (x + o[0]) * s - (y + o[1]))
    return over, deep


def measure():
    drift, off = adrift()
    breeze, _ = adrift(4, 240)
    before, b = sailing(0)
    across, c = sailing(90)
    against, _ = sailing(180)
    apart, port, starboard = steady()
    out = [
        Measure("drift of a raft against the balance of wind and water", drift, least=.9, most=1.1),
        Measure("drift in a light breeze, likewise", breeze, least=.9, most=1.1),
        Measure("off the way of the wind, degrees", abs(off), most=5),
        Measure("speed before the wind, m/s", before, least=1),
        Measure("speed with the wind abeam, m/s", across, least=1),
        Measure("lean under sail with the wind abeam, degrees", lean(c), least=1, most=30),
        Measure("way made against the wind, m/s", against, most=0),
        Measure("ways in steps of 25 and 50 ms apart, share", apart, most=.02),
        Measure("port helm swings to port, m", port, least=5),
        Measure("starboard helm swings as far the other way", -starboard / port if port else 0, least=.8, most=1.25),
    ]
    return out + [
        Measure("ship on a slope of 6 degrees, lean off the ground, degrees", aground(), most=2),
        *(Measure(what, v, most=m) for what, v, m in zip(("boats run aground that turn over", "deepest corner in the ground, m"), beached(), (0, .05))),
    ]
