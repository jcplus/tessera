"""Waves that a ship leaves behind it on deep water."""
import cmath
import math

from stage import KEEL, SHIP, Measure, open_sea, record


def hold(w, b, speed):
    """One tick under way at a speed, straight ahead."""
    now = record(w, "physics.bodies")[0]
    w.call("physics.impulse", id=b["id"], impulse=[-now["mass"] * now["velocity"][0] * .3, 0, now["mass"] * (speed - now["velocity"][2]) * .3])
    w.tick(.05)


def wake(depth, speed=6, n=321, device="auto"):
    """Waves behind a blunt float held at a speed: length of those that follow it, m, and half the angle within which the
    highest lie, degrees."""
    with open_sea(n, depth, device=device) as w:
        w.call("weather.set", wind_speed=0)
        b = w.call("physics.add", size=[9, 2, 9], density=300, position=[n // 2, -.2, 30], velocity=[0, 0, speed], **KEEL)
        ticks, seen, sum_up = int((n - 75) / speed / .05), 0, {}
        for t in range(ticks):
            hold(w, b, speed)
            if t < ticks - 200 or t % 10:
                continue
            # What stays with the ship is its wake; the rest cancels out.
            d, _ = w.channel("hydro.depth")
            x0, _, z0 = record(w, "physics.bodies")[0]["position"]
            x0, z0, seen = round(x0), round(z0), seen + 1
            for back in range(20, 116):
                row = (z0 - back) * n + x0
                for o in range(-60, 61):
                    sum_up[o, back] = sum_up.get((o, back), 0) + d[row + o] - depth
    up = lambda x, back: sum_up[x, back] / seen
    # The strongest length in a band along the middle.
    line = [sum(up(i, back) for i in range(-8, 9)) / 17 for back in range(25, 116)]
    mean = sum(line) / len(line)
    faded = [(v - mean) * math.sin(math.pi * (i + .5) / len(line)) ** 2 for i, v in enumerate(line)]
    strength = lambda long: abs(sum(v * cmath.exp(-2j * math.pi * i / long) for i, v in enumerate(faded)))
    long = max((8 + .25 * i for i in range(130)), key=strength)
    # Clear of the waves that follow in its track, the straight line out from the ship along which the waves are strongest, each spot over one of their lengths.
    half = max(3, round(.4 * 2 * math.pi * speed ** 2 / 9.81))
    power = {}
    for back in range(20 + half, 116 - half, 2):
        for o in range(61):
            power[o, back] = math.sqrt(sum(up(way * o, z) ** 2 for way in (-1, 1) for z in range(back - half, back + half + 1)))
    backs = sorted({b for _, b in power if b >= 36})
    def along(angle, start):
        total = 0
        for b in backs:
            o = start + b * math.tan(math.radians(angle))
            k = int(o)
            if not 0 <= k < 60:
                return 0
            total += power[k, b] * (k + 1 - o) + power[k + 1, b] * (o - k)
        return total
    angle, _ = max(((a / 4, c) for a in range(52, 121) for c in range(-4, 9)), key=lambda t: along(*t))
    return long, angle


def ripples(speed=6, n=161):
    """Waves of 2 or 3 m from 28 to 40 m behind the middle of a ship, m rms: what the grid makes of its stern."""
    with open_sea(n, 14, device="auto") as w:
        w.call("weather.set", wind_speed=0)
        b = w.call("physics.add", shape="convex", points=SHIP, position=[n // 2, -.2, 30], velocity=[0, 0, speed], **KEEL)
        total, count = 0, 0
        for t in range(300):
            hold(w, b, speed)
            if t < 200 or t % 10:
                continue
            d, _ = w.channel("hydro.depth")
            x0, _, z0 = record(w, "physics.bodies")[0]["position"]
            for z in range(round(z0) - 40, round(z0) - 27):
                for x in range(round(x0) - 5, round(x0) + 6):
                    k = z * n + x
                    total, count = total + (d[k] - .25 * (d[k - n] + d[k + n] + d[k - 1] + d[k + 1])) ** 2, count + 1
    return math.sqrt(total / count)


def measure():
    out = []
    for depth, speed in ((14, 6), (25, 5)):
        long, angle = wake(depth, speed)
        out += [Measure(f"length of the waves at {speed} m/s in {depth} m, against deep water", long / (2 * math.pi * speed ** 2 / 9.81), least=.9, most=1.1),
                Measure(f"half angle of the wake at {speed} m/s in {depth} m, degrees", angle, least=17.5, most=21.5)]
    return out + [Measure("ripples astern of a ship, m rms", ripples(), most=.03)]
