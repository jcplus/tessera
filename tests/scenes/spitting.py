"""Larvae that are come near to: what they spit reaches who stands still, misses who steps aside, and eats the ground."""
import math

from stage import Measure, record
from tessera import Tessera

STEP = 1 / 15


def yard():
    w = Tessera(size=64)
    w.__enter__()
    w.call("terrain.reset", size=64)
    w.call("weather.set", wind_speed=0, rain=0)
    return w


def meet(steps_aside, seconds=6):
    """One small larva and somebody 1.9 m off: (s until it spat, s it worked itself up, times hit, balance of the acid, m3 eaten)."""
    w = yard()
    grub = w.call("physics.add", shape="capsule", radius=.22, height=.7, position=[30, .3, 30], rotation=[math.sqrt(.5), 0, 0, math.sqrt(.5)])["id"]
    w.call("fauna.embody", of=grub, body={"preset": "giant_grub", "params": {"length": 1.2}}, roam=.7)
    who = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[31.9, .7, 30])["id"]
    w.call("grime.window", x=31, z=30, size=20)
    w.call("fauna.provoke", at=who, reach=1, rest=100)
    roused = spat = None
    hits = 0
    for i in range(int(seconds / STEP)):
        t = i * STEP
        away = steps_aside and spat is not None and t - spat < .55
        w.call("physics.walk", bodies=[who], velocity=[0, 3.8 if away else 0], accel=40)
        w.tick(STEP)
        mood = record(w, "fauna.forms")[0]["mood"]
        roused = t if roused is None and mood == "roused" else roused
        spat = t if spat is None and mood == "spits" else spat
        if "grime.burns" in [r if isinstance(r, str) else r["name"] for r in w.call("record")["records"]]:
            hits += sum(b["body"] == who for b in record(w, "grime.burns"))
    s = w.call("grime.stats")
    lost = abs(s["acid_came_m3"] - s["acid_flying_m3"] - s["acid_lying_m3"] - s["acid_used_m3"] - s["acid_elsewhere_m3"]) / max(s["acid_came_m3"], 1e-9)
    w.__exit__(None, None, None)
    return spat, spat - roused, hits, lost, s["eaten_m3"], s["acid_came_m3"]


def great():
    """A great one that hangs above: how far below its mouth the acid is thrown, and how much of it."""
    w = yard()
    body = w.call("physics.add", shape="capsule", radius=5, height=20, position=[32, 24, 32], pinned=True)["id"]
    w.call("fauna.embody", of=body, body={"preset": "giant_grub", "params": {"length": 30}})
    who = w.call("physics.add", shape="capsule", radius=.2, height=.92, upright=True, position=[35, .7, 32])["id"]
    w.call("grime.window", x=32, z=32, size=40)
    w.call("fauna.provoke", at=who)
    down = 0
    for _ in range(int(9 / STEP)):
        w.tick(STEP)
        if "fauna.spits" in [r if isinstance(r, str) else r["name"] for r in w.call("record")["records"]]:
            down = min([down] + [s["velocity"][1] for s in record(w, "fauna.spits")])
    came = w.call("grime.stats")["acid_came_m3"]
    w.__exit__(None, None, None)
    return down, came


def measure():
    spat, worked, hits, lost, eaten, small = meet(False)
    _, _, missed, _, _, _ = meet(True)
    down, much = great()
    return [
        Measure("a small larva works itself up before it spits, s", worked, least=.8, most=2.5),
        Measure("drops that hit somebody who stands still", hits, least=1),
        Measure("of those, the share that hits who steps aside", missed / max(hits, 1), most=.34),
        Measure("acid unaccounted for, share", lost, most=1e-4),
        Measure("ground eaten by one spit, litres", eaten * 1000, least=.1, most=20),
        Measure("a great one spits downward, m/s", down, most=-2),
        Measure("and as much more as it is greater, times", much / small, least=50),
    ]
