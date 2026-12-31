"""A ship of a fine hull in still water and in waves: how it comes to rest, how it follows the slope of the sea, and
what of the sea is told to be on its deck."""
import math
from statistics import mean

from stage import Measure, open_sea, record, turned

LENGTH, WIDTH, HEIGHT = 19, 5.4, 3.6
# Along the hull from the stern, how wide it is at the deck and at the bottom.
RIBS = ((-.5, .78, .34), (-.2, 1, .55), (.2, .94, .5), (.4, .55, .2), (.5, .08, .04))
HULL = [[s * WIDTH / 2 * wide, y * HEIGHT, z * LENGTH] for z, top, low in RIBS for y, wide in ((-.5, low), (.5, top)) for s in (-1, 1)]
FINS = {"keel": 60, "streamline": .9, "ballast": 1.2}


def launch(w, **kw):
    return w.call("physics.add", shape="convex", points=HULL, **FINS, **kw)["id"]


def pitch(b):
    return math.degrees(math.asin(turned(b["rotation"], [0, 0, 1])[1]))


def calmed():
    """Degrees that a ship still pitches half a minute after a push on the bow, in still water."""
    with open_sea(97, 14) as w:
        ship = launch(w, position=[48, -.43, 48])
        w.call("simulate", seconds=8, dt=.05)
        w.call("physics.impulse", id=ship, impulse=[0, -110000, 0], point=[48, 0, 56])
        seen = []
        for _ in range(800):
            w.tick(.05)
            seen.append(pitch(record(w, "physics.bodies")[0]))
        swing = lambda part: (max(part) - min(part)) / 2  # noqa: E731
        return swing(seen[:80]), swing(seen[600:])


def agree(a, b):
    p, q = mean(a), mean(b)
    return sum((x - p) * (y - q) for x, y in zip(a, b)) / math.sqrt(sum((x - p) ** 2 for x in a) * sum((y - q) ** 2 for y in b))


def in_the_calm(device):
    """A ship pushed at a steady 4 m/s through still water: how far the sea about it leaves its level, m, and how
    fast the ship ends up. Its waves must not tower up astern and carry it off."""
    with open_sea(97, 14, device=device) as w:
        w.call("weather.set", wind_speed=0)
        ship = launch(w, position=[48, -.43, 20], velocity=[0, 0, 4])
        w.call("physics.force", id=ship, force=[0, 0, 14000], turns=True)
        w.call("simulate", seconds=3, dt=.05)
        far = 0
        for _ in range(15):
            w.call("simulate", seconds=.6, dt=.05)
            draught = w.channel("physics.hull")[0][::2]
            far = max(far, max(abs(d + p - 14) for d, p in zip(w.channel("hydro.depth")[0], draught)))
        return far, record(w, "physics.bodies")[0]["velocity"][2]


def aboard(w):
    records = w.call("record")["records"]
    return {r["body"]: r for r in record(w, "hydro.washes")} if "hydro.washes" in records else {}


def under_way(degrees):
    """Sailing at an angle to a swell: agreement of the pitch with the slope of the sea, at the best lag up to a
    second, and the share of the time that water is told on deck."""
    a, n = math.radians(degrees), 129
    with open_sea(n, 14) as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=1.2, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=14, dt=.05)
        ship = launch(w, position=[64 - 20 * math.sin(a), -.2, 64 - 35 * math.cos(a)], rotation=[0, math.sin(a / 2), 0, math.cos(a / 2)],
                      velocity=[4 * math.sin(a), 0, 4 * math.cos(a)])
        w.call("physics.force", id=ship, force=[0, 0, 14000], turns=True)
        w.call("simulate", seconds=4, dt=.05)
        swings, slopes, wet = [], [], 0
        for _ in range(300):
            w.tick(.05)
            b = record(w, "physics.bodies")[0]
            (x, _, z), ahead, side = b["position"], turned(b["rotation"], [0, 0, 1]), turned(b["rotation"], [1, 0, 0])
            at = [(k, [x + ahead[0] * k + side[0] * o, z + ahead[2] * k + side[2] * o]) for k in range(-9, 10, 2) for o in (-4.5, 4.5)]
            level = [p[1] for p in w.call("world.sample", points=[p for _, p in at])["points"]]
            if None in level:
                break
            swings.append(pitch(b)), slopes.append(sum(k * y for (k, _), y in zip(at, level)))
            wet += bool(aboard(w))
        return max(agree(swings[lag:], slopes[:len(slopes) - lag]) for lag in range(0, 21, 2)), wet / len(swings)


def wash_trials():
    """Rough seas and three low ships, with the poses used when the sea was worked out."""
    with open_sea(97, 14) as w:
        w.call("weather.set", wind_speed=14, wind_dir=math.pi / 2)
        w.call("hydro.swell", height=3.4, period=7, direction=math.pi / 2)
        w.call("simulate", seconds=14, dt=.05)
        for turn in range(6):
            for i in range(3):
                launch(w, position=[20 + 28 * i, -.9, 28 + 20 * i + 2 * turn], rotation=[0, math.sin(turn * .5), 0, math.cos(turn * .5)])
            for _ in range(24):
                before = record(w, "physics.bodies")
                w.tick(.05)
                yield w, before, aboard(w)
            w.call("physics.reset")


def told():
    """Ships set low on a rough sea: moments at which water stands more than a decimetre over a deck, and how
    many of them are not told."""
    over = missed = 0
    for w, before, wet in wash_trials():
        for b in before:
            at = [[p + q for p, q in zip(b["position"], turned(b["rotation"], [s * WIDTH / 2 * .9 * wide, HEIGHT / 2, z * LENGTH * .98]))]
                  for z, wide, _ in RIBS[:4] for s in (-1, 0, 1)]
            sea = [p[1] for p in w.call("world.sample", points=[[p[0], p[2]] for p in at])["points"]]
            if max(y - p[1] for y, p in zip(sea, at) if y is not None) > .1:
                over += 1
                missed += b["id"] not in wet
    return over, missed


def runs_off():
    """A ship whose bow is pushed under and let go: the most water left on its deck, m3, and the share of that still
    there ten seconds later."""
    with open_sea(65, 14) as w:
        ship = launch(w, position=[32, -.43, 32])
        w.call("simulate", seconds=6, dt=.05)
        w.call("physics.force", id=ship, force=[0, -600000, 0], at=[0, 0, 7])
        w.call("simulate", seconds=3, dt=.05)
        w.call("physics.force", id=ship, force=[0, 0, 0])
        held = []
        for _ in range(200):
            w.tick(.05)
            held.append(record(w, "physics.bodies")[0].get("aboard", 0))
        return max(held), held[-1] / max(max(held), 1e-9)


def measure():
    first, late = calmed()
    over, missed = told()
    most, rest = runs_off()
    out = [
        Measure("pitch at first after a push on the bow, degrees", first, least=.8),
        Measure("pitch half a minute later against that", late / first, most=.15),
        Measure("moments with the sea over a deck", over, least=3),
        Measure("of these not told", missed, most=0),
        Measure("water left on deck when the bow comes up, m3", most, least=5, most=40),
        Measure("share of it still there ten seconds later", rest, most=.3),
    ]
    for device in ("cpu", "auto"):
        far, pace = in_the_calm(device)
        out += [
            Measure("height of a ship's own waves in still water, %s, m" % device, far, most=1.1),
            Measure("speed it keeps there, %s, m/s" % device, pace, least=3.2, most=4.5),
        ]
    for degrees in (0, 90, 180):
        same, wet = under_way(degrees)
        out += [
            Measure("pitch with the slope of the sea, %d degrees off the swell" % degrees, same, least=.8),
            Measure("time with water told on deck, %d degrees off" % degrees, wet, most=.05),
        ]
    return out
