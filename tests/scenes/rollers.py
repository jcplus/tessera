"""How far waves carry, and how high they come in."""
import math

from stage import Measure, open_sea

SECONDS = .25


def heights(depth, height, period, spots, n=257, seconds=48):
    """Significant height of waves that travel along +x, at some distances from where they come in, m."""
    out = {x: [] for x in spots}
    with open_sea(n, depth, device="auto") as w:
        w.call("weather.set", wind_speed=0)
        w.call("hydro.swell", height=height, period=period, direction=0, regular=1)
        w.call("hydro.simulate", seconds=(max(spots) + 60) / math.sqrt(9.81 * depth) * 1.6 + 3 * period)
        for _ in range(int(seconds / SECONDS)):
            w.call("hydro.simulate", seconds=SECONDS)
            d, _ = w.channel("hydro.depth")
            for x in spots:
                out[x].append(d[n // 2 * n + x])
    def four_sigma(v):
        m = sum(v) / len(v)
        return 4 * math.sqrt(sum((a - m) ** 2 for a in v) / len(v))
    return [four_sigma(out[x]) for x in spots]


def measure():
    near, far = heights(4, .4, 8, (20, 210))
    out = [Measure("small waves left after 190 m in 4 m of water, share", far / near, least=.95, most=1.05)]
    for depth, height in ((4, 1), (11, 2), (25, 2)):
        got, = heights(depth, height, 8, (20,), n=129)
        out.append(Measure("swell 20 m in, %g m of water, against what is set" % depth, got / height, least=.9, most=1.1))
    return out
