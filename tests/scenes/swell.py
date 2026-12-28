"""Waves as they are drawn, and what floats among them."""
import math
from statistics import mean, median

from stage import KEEL, SHIP, Measure, drawn_water, lean, open_sea, record, turned


def front_profiles():
    """Crests along the wave direction, with crest-to-foot height and slopes before filtering."""
    n = 97
    with open_sea(n, 6) as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=3, period=6, direction=math.pi / 2)
        w.call("simulate", seconds=16, dt=.05)
        for _ in range(12):
            w.call("simulate", seconds=.6, dt=.05)
            line = [(z, y) for x, y, z in drawn_water(w) if abs(x - 48) < .4]
            for i in range(12, len(line) - 12):
                y = line[i][1]
                if y < max(p[1] for p in line[i - 8:i + 9]):
                    continue
                foot = min(range(i, min(len(line), i + 12)), key=lambda j: line[j][1])
                height = y - line[foot][1]
                if height <= 0:
                    continue
                steep = max(math.atan2(line[j][1] - line[j + 1][1], line[j + 1][0] - line[j][0]) for j in range(i, foot))
                back = line[i - 8]
                back_angle = math.degrees(math.atan2(y - back[1], line[i][0] - back[0]))
                lap = max(line[j][0] - line[j + 1][0] for j in range(i - 1, foot))
                yield height, math.degrees(steep), back_angle, lap


def steep_fronts(profiles):
    return [(face, back, lap) for height, face, back, lap in profiles if height >= 1 and face >= 35]


def fronts():
    """Steep waves along their way: front, front/back ratio, overhang share and distance."""
    faces, backs, laps = zip(*steep_fronts(front_profiles()))
    return median(faces), median(faces) / max(1e-6, median(backs)), mean(v > 0 for v in laps), max(laps)


def riding():
    """A ship in the swell: agreement of its pitch with the slope of the water, its greatest lean, and
    how high the drawn sea stands over the floor within its hull."""
    n, pitch, slope, most, over = 97, [], [], 0, -9
    with open_sea(n, 9) as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=2, period=6, direction=math.pi / 2)
        w.call("physics.add", shape="convex", points=SHIP, density=300, position=[48, -.2, 45], **KEEL)
        floor = min(p[1] for p in record(w, "physics.bodies")[0]["points"])
        w.call("simulate", seconds=10, dt=.05)
        for t in range(160):
            w.tick(.05)
            b = record(w, "physics.bodies")[0]
            most = max(most, lean(b))
            d, _ = w.channel("hydro.depth")
            z = round(b["position"][2])
            level = lambda j: mean(d[j * n + x] for x in (43, 53)) - 9
            if 12 < z < n - 12:
                pitch.append(turned(b["rotation"], [0, 0, 1])[1]), slope.append((level(z + 10) - level(z - 10)) / 20)
            if t % 20 == 0:
                x0, y0, z0 = b["position"]
                mast, bow = turned(b["rotation"], [0, 1, 0]), turned(b["rotation"], [0, 0, 1])
                side = turned(b["rotation"], [1, 0, 0])
                for x, y, zz in drawn_water(w):
                    r = [x - x0, y - y0, zz - z0]
                    along, out, up = (sum(p * q for p, q in zip(r, a)) for a in (bow, side, mast))
                    if abs(along) < 7 and abs(out) < 1.1:  # well inside the sides
                        over = max(over, up - floor)
    a, c = mean(pitch), mean(slope)
    agree = sum((p - a) * (s - c) for p, s in zip(pitch, slope)) / math.sqrt(sum((p - a) ** 2 for p in pitch) * sum((s - c) ** 2 for s in slope))
    return agree, most, over


def small():
    """Lean in degrees of a crate just too small to count as a hull; ripple in metres from a block of stone;
    metres that a gale drives a falling crate downwind in three seconds."""
    with open_sea(49, 6) as w:
        w.call("hydro.swell", height=1.5, period=5, direction=math.pi / 2)
        for x, side in ((14, 2.4), (34, 2.6)):
            w.call("physics.add", size=[side, 1, side], position=[x, .2, 24])
        most = [0, 0]
        w.call("simulate", seconds=8, dt=.05)
        for _ in range(160):
            w.tick(.05)
            most = [max(m, lean(b)) for m, b in zip(most, record(w, "physics.bodies"))]
    with open_sea(49, 6) as w:
        w.call("physics.add", size=[2, 2, 2], position=[24, 8, 24], material="stone")
        ripple = 0
        for _ in range(50):
            w.tick(.05)
            ripple = max(ripple, max(abs(v - 6) for v in w.channel("hydro.depth")[0]))
    with open_sea(49, 6) as w:  # through the air, as waves carry a float along by themselves
        w.call("weather.set", wind_speed=20, wind_dir=0)
        w.call("physics.add", material="wood", position=[24, 60, 24])
        w.call("simulate", seconds=3, dt=.05)
        x, _, _ = record(w, "physics.bodies")[0]["position"]
    return most[0] / most[1], ripple, x - 24


def measure():
    face, ratio, over, lip = fronts()
    agree, most, within = riding()
    crate, ripple, blown = small()
    return [
        Measure("slope of the face of a steep wave, degrees", face, least=45),
        Measure("face against back", ratio, least=3),
        Measure("steep waves whose lip hangs over, share", over, least=.5),
        Measure("farthest that a lip hangs over, m", lip, least=.15),
        Measure("pitch of a ship with the slope of the water, correlation", agree, least=.6),
        Measure("greatest lean of a ship, degrees", most, most=35),
        Measure("drawn sea within the hull, m over its floor", within, most=.5),
        Measure("lean of a small crate against one a little larger", crate, least=.6),
        Measure("ripple from 16 t of stone, m", ripple, least=.05),
        Measure("drift of a crate that falls through a gale, m", blown, least=.3),
    ]
