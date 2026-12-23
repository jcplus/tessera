"""Things that meet: shells and what they hit, people and what rolls, lies or grazes in their way,
bodies that fall into the water, and what the host is told of it all."""
import math
import random

from stage import KEEL, SHIP, Measure, lean, open_sea, record

from tessera import Tessera


def flat(n, **kw):
    w = Tessera(size=n, seed=2, **kw)
    w.call("channel", name="terrain.height", fill=0)
    return w


def contacts(w):
    return record(w, "physics.contacts") if "physics.contacts" in w.call("record")["records"] else []


def shell(w, position, velocity, radius=.1):
    return w.call("physics.add", shape="sphere", radius=radius, material="metal", position=position, velocity=velocity)["id"]


def first(w, body, steps=60, dt=.05):
    """What a body meets first."""
    for _ in range(steps):
        w.tick(dt)
        mine = [c for c in contacts(w) if body == c["body"] or (c["with"] == "body" and body == c["id"])]
        if mine:
            return min(mine, key=lambda c: c["after"])
    return None


def shells():
    """Share of shells whose first contact is told rightly: ship, water, wall and ground, from slow to very fast."""
    chance, right, total = random.Random(8), 0, 0
    with open_sea(97, 9) as w:
        w.call("weather.set", wind_speed=0)
        ship = w.call("physics.add", shape="convex", points=SHIP, density=300, position=[48, 0, 48], **KEEL)["id"]
        w.call("simulate", seconds=4, dt=.05)
        for speed in (20, 80, 250, 700):
            z = 48 + chance.uniform(-6, 5)
            b = shell(w, [30, .8, z], [speed, 9.81 * .5 * 15.5 / speed, 0])
            c = first(w, b)
            right += bool(c) and c["with"] == "body" and {c["body"], c["id"]} == {ship, b} and c["impulse"] > 0
            w.call("physics.remove", id=b)
            b = shell(w, [20, 6, 10], [0, -speed, 3])
            c = first(w, b)
            right += bool(c) and c["with"] == "water" and abs(c["point"][1]) < .5 and c["normal"][1] > .9
            w.call("physics.remove", id=b)
            total += 2
    with flat(97) as w:
        w.call("settlement.place", mode="single", type="house", x=48, z=48)
        w.call("people.spawn", x=20, z=48)
        for speed in (20, 80, 250, 700):
            for at, way, kind in (([30, 1.5, 48], [speed, 9.81 * .5 * 14 / speed, 0], "building"), ([80, 6, 20], [4, -speed, 0], "ground")):
                b = shell(w, at, way)
                c = first(w, b)
                right += bool(c) and c["with"] == kind and c["impulse"] > 0
                w.call("physics.remove", id=b)
                total += 1
        x, _, z = record(w, "people.agents")[0][:3]
        b = shell(w, [x, 1, z - 5], [0, 0, 250])
        c = first(w, b)
        right += bool(c) and c["with"] == "person" and c["id"] == 0
        return right / (total + 1)


def resting():
    """New contacts of three crates that lie in a stack for ten seconds."""
    with flat(33) as w:
        for y in (.5, 1.5, 2.5):
            w.call("physics.add", position=[16, y, 16])
        w.call("simulate", seconds=2, dt=.05)
        told = 0
        for _ in range(200):
            w.tick(.05)
            told += len(contacts(w))
        return told


def resumed():
    """Whether a world that was saved in the middle tells the same afterwards."""
    def go(w):
        w.call("people.spawn", x=24, z=24)
        w.call("physics.add", position=[24, 9, 20], material="wood")
        shell(w, [10, 5, 24], [14, 0, 0], .4)
        w.call("physics.add", position=[24, 2.5, 20], material="stone")

    def told(w, steps):
        out = []
        for t in range(steps):
            w.tick(.05)
            out += [(t, c) for c in contacts(w)]
        return out
    with flat(49) as a:
        go(a)
        told(a, 14)
        saved = a.call("save")
        w_a = told(a, 60)
        with flat(49) as b:
            b.call("load", data=saved)
            w_b = told(b, 60)
    # A saved number has nine digits, so blows may differ in the last ones.
    who = lambda list: [(t, c["body"], c["with"], c["id"]) for t, c in list]
    return len(w_a) > 2 and who(w_a) == who(w_b) and all(abs(a["impulse"] - b["impulse"]) <= 1e-3 * a["impulse"] + 1e-3 for (_, a), (_, b) in zip(w_a, w_b))


def dodge(speed, off):
    """A ball rolls to where a person would be two seconds on, had they not seen it. Least room between the two, m,
    below 0 when it hits; whether the person was struck; and the room there would have been, had they walked on."""
    def run(aim=None):
        with flat(65) as w:
            w.call("people.spawn", x=32, z=32)
            w.call("simulate", seconds=3, dt=.05)
            if aim:
                w.call("physics.add", shape="sphere", radius=.5, material="ice", position=[aim[0] + off, .5, aim[2] - 2 * speed], velocity=[0, 0, speed])
            way, balls, struck = [], [], False
            for _ in range(70):
                w.tick(.05)
                way.append(record(w, "people.agents")[0])
                if aim:
                    balls.append(record(w, "physics.bodies")[0]["position"])
                struck |= any(c["with"] == "person" for c in contacts(w))
            return way, balls, struck
    def room(way, balls):
        return min(math.hypot(p[0] - q[0], p[2] - q[2]) - .5 - .14 * p[6] for p, q in zip(way, balls))
    alone, _, _ = run()
    way, balls, struck = run(alone[39])
    return room(way, balls), struck, room(alone, balls)


def round_crate():
    """People stroll about a place with crates in it: how deep one comes to stand in a crate, m; and whether a way
    through is open again when the crate is gone."""
    with flat(49) as w:
        for x, z in ((20, 20), (26, 24), (21, 28)):
            w.call("physics.add", size=[2, 2, 2], position=[x, 1, z], material="stone")
        w.call("people.spawn", x=23, z=24, count=12)
        deep = -9
        w.call("simulate", seconds=2, dt=.05)
        for _ in range(400):
            w.tick(.1)
            for p in record(w, "people.agents"):
                for b in record(w, "physics.bodies"):
                    deep = max(deep, min(1 - abs(p[0] - b["position"][0]), 1 - abs(p[2] - b["position"][2])))
        far = lambda: min(math.hypot(x - 26, z - 24) for x, _, z in w.call("navigation.path", **{"from": [23, 24], "to": [40, 24]})["points"])
        before = far()
        w.call("physics.remove", id=2)
        return deep, before, far()


def herd():
    """Least room between people who walk about among cattle and the cattle, m."""
    with flat(65) as w:
        w.call("fauna.species", add={"name": "ox", "habitat": "land", "body": "cow", "mover": "hoof", "diet": "herbivore", "walk": .3, "run": 1, "fear": 0, "roam": 4})
        w.call("fauna.spawn", kind="ox", x=32, z=32, count=8)
        w.call("people.spawn", x=32, z=32, count=8)
        w.call("simulate", seconds=3, dt=.05)
        least = 9
        for _ in range(300):
            w.tick(.1)
            for a in record(w, "fauna.animals"):
                for p in record(w, "people.agents"):
                    dx, dz = p[0] - a[1], p[2] - a[3]
                    along, out = dx * math.sin(a[4]) + dz * math.cos(a[4]), dx * math.cos(a[4]) - dz * math.sin(a[4])
                    least = min(least, math.hypot(max(0, abs(along) - a[6] / 2), max(0, abs(out) - a[7] / 2)))
        return least


def struck():
    """After a ball hits a person: is it told, does the person fall, and get up again?"""
    with flat(49) as w:
        w.call("people.spawn", x=24, z=24)
        x, _, z = record(w, "people.agents")[0][:3]
        shell(w, [x, 1, z - 6], [0, 0, 30], .5)
        told, acts = 0, set()
        for _ in range(240):
            w.tick(.05)
            told += sum(c["with"] == "person" for c in contacts(w))
            acts.add(record(w, "people.agents")[0][4])
        return told, "fallen" in acts, record(w, "people.agents")[0][4] != "fallen"


def fall(height, side=2, material="stone", device="cpu"):
    """Highest wave of a block that falls into a basin, m; the change of the water in it, share; the last depths."""
    with open_sea(65, 6, "wall", device=device) as w:
        w.call("simulate", seconds=.5, dt=.05)
        full = sum(w.channel("hydro.depth")[0])
        w.call("physics.add", size=[side] * 3, position=[32, side / 2 + height, 32], material=material)
        most = 0
        for _ in range(60):
            w.tick(.05)
            most = max(most, max(w.channel("hydro.depth")[0]) - 6)
        d = list(w.channel("hydro.depth")[0])
        return most, abs(sum(d) / full - 1), d


def splashes():
    waves = [fall(h) for h in (.5, 2, 5, 12)]
    grows = min(b[0] - a[0] for a, b in zip(waves, waves[1:]))
    with open_sea(65, 6, "wall") as w:
        w.call("physics.add", size=[2, 1, 2], position=[32, -.1, 32])
        w.call("simulate", seconds=3, dt=.05)
        calm = 0
        for _ in range(60):
            w.tick(.05)
            calm = max(calm, max(abs(v - 6) for v in w.channel("hydro.depth")[0]))
    apart = 0
    with Tessera(size=17) as probe:
        if probe.call("devices")["gpu"]["available"]:
            apart = max(abs(a - b) for a, b in zip(waves[2][2], fall(5, device="gpu")[2]))
    return waves[2][0], grows, max(v[1] for v in waves), calm, apart


def sizes():
    """Greatest lean of crates from 1 to 4 m in the same swell: the greatest step from one size to the next, as a
    share, and the least lean of those up to 2 m against the slope of the water they float on."""
    most, slope = [], 0
    for i in range(31):
        with open_sea(33, 6) as w:
            w.call("weather.set", wind_speed=0)
            w.call("hydro.swell", height=1, period=5, direction=math.pi / 2)
            side = 1 + i / 10
            w.call("physics.add", size=[side, .4, side], position=[16, 0, 16])
            w.call("simulate", seconds=6, dt=.05)
            top = 0
            for _ in range(110):
                w.tick(.05)
                b = record(w, "physics.bodies")[0]
                top = max(top, lean(b))
                if side <= 2:
                    x, _, z = b["position"]
                    a, c = (p[1] for p in w.call("world.sample", points=[[x, z - 1], [x, z + 1]])["points"])
                    slope = max(slope, math.degrees(math.atan(abs(c - a) / 2)))
            most.append(top)
    return max(max(a, b) / min(a, b) - 1 for a, b in zip(most, most[1:])), min(most[:11]) / slope


def track():
    """Turf that lies flat for each metre a horse has gone, m2, and the share of it still seen 20 seconds later."""
    with flat(97) as w:
        w.call("flora.turf", cover=.9, height=.5)
        w.call("fauna.ride", path=[[10, 48], [90, 48]], speed=12)
        w.call("simulate", seconds=4, dt=.05)
        gone = record(w, "fauna.riders")[0]["along"]
        fresh = w.call("flora.stats")["turf"]["trodden"]["flat_m2"]
        w.call("simulate", seconds=20, dt=.05)
        return fresh / gone, w.call("flora.stats")["turf"]["trodden"]["flat_m2"] / fresh


def told():
    """A busy half minute: kinds of events told, whether they come in order and once, and whether a second run tells the same."""
    def run():
        with flat(65) as w:
            w.call("channel", name="terrain.height", values=[-6. if x < 24 else 0. for z in range(65) for x in range(65)])
            w.call("planet.configure", ocean_current=[0, 0], tide=0)
            w.call("hydro.fill", x=5, z=5, level=-.5)
            w.call("settlement.place", mode="single", type="house", x=48, z=20)
            w.call("weather.set", hour=5, wind_speed=0)
            w.call("people.populate", per_home=2)
            w.call("people.spawn", x=40, z=50)
            x, _, z = record(w, "people.agents")[-1][:3]
            w.call("world.events")
            w.call("physics.add", position=[10, 5, 30], material="stone")
            shell(w, [x, 1, z - 6], [0, 0, 30], .4)
            w.call("weather.strike", x=50, z=50, after=1)
            w.call("simulate", seconds=2, dt=.05)
            w.call("weather.set", time_scale=600)
            w.call("simulate", seconds=28, dt=.1)
            w.call("fire.light", x=60, z=60)
            w.call("simulate", seconds=.5, dt=.1)
            out = w.call("world.events")
            assert not w.call("world.events")["events"], "taken once"
            return out["events"]
    a, b = run(), run()
    times = [e["time"] for e in a]
    return len({e["kind"] for e in a} & {"splash", "contact", "struck", "lightning", "fire", "door"}), float(times == sorted(times) and a == b)


def measure():
    least, hit, unseen = zip(*(dodge(s, o) for s, o in ((3, 0), (5, 0), (5, .3), (8, -.2))))
    deep, before, after = round_crate()
    count, falls, rises = struck()
    wave, grows, lost, calm, apart = splashes()
    step, small = sizes()
    tread, lasting = track()
    kinds, order = told()
    return [
        Measure("shells whose first contact is told rightly, share", shells(), least=1),
        Measure("new contacts of a stack at rest", resting(), most=0),
        Measure("contacts are the same after loading", resumed(), least=1),
        Measure("room between a rolling ball and a person, m", min(least), least=0),
        Measure("the same, had the person not seen it, m", max(unseen), most=0),
        Measure("people struck by a ball that rolls up", sum(hit), most=0),
        Measure("people stand in crates, m deep", deep, most=.05),
        Measure("way past a crate, m from its middle", before, least=1),
        Measure("way where the crate was, m from its middle", after, most=.5),
        Measure("room between people and cattle, m", herd(), least=.05),
        Measure("contacts of a ball with a person", count, least=1),
        Measure("who is struck falls, and rises again", falls + rises, least=2),
        Measure("wave of a block that falls 5 m, m", wave, least=.05),
        Measure("wave grows with the height it falls, m", grows, least=.005),
        Measure("water gained or lost by splashes, share", lost, most=1e-6),
        Measure("waves of a crate at rest, m", calm, most=.01),
        Measure("splash on CPU and GPU, m apart", apart, most=.02),
        Measure("lean from one size to the next, share", step, most=.2),
        Measure("lean of a small crate against the slope of the swell", small, least=.6, most=1.5),
        Measure("turf a horse treads down on each metre, m2", tread, least=.15, most=.8),
        Measure("share of it that still lies 20 s later", lasting, least=.2, most=.9),
        Measure("kinds of events told", kinds, least=6),
        Measure("events in order and repeatable", order, least=1),
    ]
