"""Hull and water: what a ship under way does to the sea, and the sea to its course."""
import math
from statistics import median

from stage import KEEL, SHIP, Measure, open_sea, record, turned


def bow_wave(depth, speed=6):
    """Metres the water stands higher just ahead of the stem, the middle value over a second and a half."""
    n, seen = 97, []
    with open_sea(n, depth) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[48, -.2, 20], **KEEL)
        for t in range(130):
            gone = record(w, "physics.bodies")[0]["velocity"][2]
            w.call("physics.impulse", id=b["id"], impulse=[0, 0, b["mass"] * (speed - gone) * .3])
            w.tick(.05)
            if t < 100:
                continue
            d, _ = w.channel("hydro.depth")
            hull, _ = w.channel("physics.hull")
            z = round(record(w, "physics.bodies")[0]["position"][2])
            seen.append(max(d[j * n + i] - depth for j in range(z + 7, min(n, z + 16)) for i in range(42, 55) if not hull[2 * (j * n + i)]))
    return sorted(seen)[len(seen) // 2]


def turning(helm=.6, area=8, **fins):
    """Under helm, with the push of a sail that holds: the median angle between heading and course, degrees, and the
    width of the circle in lengths."""
    with open_sea(161, 10) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[60, -.2, 70], velocity=[0, 0, 6], rudder={"area": area}, **fins)
        w.call("physics.force", id=b["id"], force=[0, 0, 30000], turns=True)
        w.call("physics.rudder", id=b["id"], angle=helm)
        slip, xs, spent, was = [], [], 0, 0
        for t in range(900):
            w.tick(.05)
            b = record(w, "physics.bodies")[0]
            ahead, side, v = turned(b["rotation"], [0, 0, 1]), turned(b["rotation"], [1, 0, 0]), b["velocity"]
            heading = math.atan2(ahead[0], ahead[2])
            spent += math.remainder(heading - was, math.tau)
            was = heading
            xs.append(b["position"][0])
            if t > 60:
                slip.append(abs(math.degrees(math.atan2(sum(p * q for p, q in zip(side, v)), sum(p * q for p, q in zip(ahead, v))))))
            if abs(spent) > math.pi:
                break
        # Half a turn takes it across the whole circle.
        return median(slip), (max(xs) - min(xs)) / 20 if abs(spent) > math.pi else 99


def straight():
    """Degrees that a ship set off its course a little has turned after half a minute with the rudder amidships."""
    with open_sea(161, 10) as w:
        b = w.call("physics.add", shape="convex", points=SHIP, position=[80, -.2, 12], velocity=[0, 0, 4], spin=[0, .02, 0], rudder={"area": 8}, **KEEL)
        w.call("physics.force", id=b["id"], force=[0, 0, 20000], turns=True)
        w.call("simulate", seconds=25, dt=.05)
        ahead = turned(record(w, "physics.bodies")[0]["rotation"], [0, 0, 1])
        return abs(math.degrees(math.atan2(ahead[0], ahead[2])))


def volume():
    """Share of the water lost or won while a ship crosses a basin."""
    with open_sea(65, 5, "wall") as w:
        d, _ = w.channel("hydro.depth")
        before = sum(d)
        w.call("physics.add", shape="convex", points=SHIP, position=[32, -.2, 16], velocity=[0, 0, 6], **KEEL)
        w.call("simulate", seconds=20, dt=.05)
        d, _ = w.channel("hydro.depth")
        return abs(sum(d) / before - 1)


def measure():
    slip, circle = turning(**KEEL)
    adrift, _ = turning()
    return [
        Measure("bow wave in 5 m of water, m", bow_wave(5), least=.5),
        Measure("bow wave in 14 m of water, m", bow_wave(14), least=.25),
        Measure("slip under full helm, degrees", slip, most=12),
        Measure("slip without a keel against that with one", adrift / slip, least=1.3),
        Measure("turning circle, lengths", circle, least=2, most=5),
        Measure("angle off its course without helm, degrees", straight(), most=3),
        Measure("water lost in a closed basin, share", volume(), most=.001),
    ]
