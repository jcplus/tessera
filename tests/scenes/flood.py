"""Water and what is built: a flood that meets houses, walls and the piers of a bridge."""
from stage import Measure, record

from tessera import Tessera

N = 65


def basin(depths, device="cpu", **site):
    """A walled plain with a building in the middle, its front door to the south, and water on it."""
    w = Tessera(size=N, seed=2, device=device)
    w.call("channel", name="terrain.height", fill=0)
    w.call("hydro.edge", side="all", kind="wall")
    w.call("hydro.bed", roughness=.03)
    w.call("settlement.place", **{"mode": "single", "type": "house", "x": 32, "z": 32, "yaw": 0, **site})
    w.call("channel", name="hydro.depth", values=[float(depths(x, z)) for z in range(N) for x in range(N)])
    return w


def inside(w, margin=-.3):
    """Cells within the walls; well within them, or those that they touch as well."""
    s = record(w, "settlement.sites")[0]
    cells = []
    for u, v, wide, deep, *_ in s["wings"]:
        x, z = s["x"] + u, s["z"] + v
        cells += [j * N + i for j in range(N) for i in range(N) if abs(i - x) < wide / 2 + margin and abs(j - z) < deep / 2 + margin]
    return cells


def stream(device="cpu"):
    """A flood runs past a house: how much higher it stands before it than behind it, m; how deep it is within; the
    water lost, share; and the last depths."""
    with basin(lambda x, z: .8 if x < 20 else .02, device) as w:
        total = sum(w.channel("hydro.depth")[0])
        w.call("hydro.simulate", seconds=4)
        s = record(w, "settlement.sites")[0]
        half = max(abs(m[0]) + m[2] / 2 for m in s["wings"])
        d = list(w.channel("hydro.depth")[0])
        front, back = (sum(d[z * N + int(32 + way * (half + 1.6))] for z in range(29, 36)) / 7 for way in (-1, 1))
        return front - back, max(d[k] for k in inside(w)), abs(sum(d) / total - 1), d


def rising():
    """Water that rises about a house, by 5 cm at a time: how high it stands without when the first centimetre is
    within; and how far within and without are apart in the end, when it stands higher than the sill."""
    with basin(lambda x, z: 0) as w:
        cells, house = inside(w), set(inside(w, .01))
        at = None
        for step in range(1, 21):
            d = [v + .05 if k not in house else v for k, v in enumerate(w.channel("hydro.depth")[0])]
            w.call("channel", name="hydro.depth", values=d)
            w.call("hydro.simulate", seconds=8)
            d = w.channel("hydro.depth")[0]
            if at is None and max(d[k] for k in cells) > .01:
                at = d[5 * N + 5]
        w.call("hydro.simulate", seconds=60)
        d = w.channel("hydro.depth")[0]
        return at, abs(sum(d[k] for k in cells) / len(cells) - d[5 * N + 5])


def still():
    """Greatest change of level water that is at rest, unlike without and within, m."""
    with basin(lambda x, z: .25) as w:
        before = list(w.channel("hydro.depth")[0])
        for k in inside(w, .01):
            before[k] = .1
        w.call("channel", name="hydro.depth", values=before)
        w.call("hydro.simulate", seconds=20)
        after = w.channel("hydro.depth")[0]
        return max(abs(a - b) for a, b in zip(after, before))


def rampart():
    """Depth behind a wall that closes the gap in a dike, m, with a flood before it."""
    n = 37
    with Tessera(size=n, seed=2) as w:
        w.call("channel", name="terrain.height", fill=0)
        w.call("hydro.edge", side="all", kind="wall")
        w.call("settlement.place", mode="single", type="wall", x=16, z=18, yaw=90)
        w.call("channel", name="terrain.height", values=[3. if x == 16 and abs(z - 18) > 2 else 0. for z in range(n) for x in range(n)])
        w.call("channel", name="hydro.depth", values=[.8 if x < 12 else 0. for z in range(n) for x in range(n)])
        w.call("hydro.simulate", seconds=20)
        return max(w.channel("hydro.depth")[0][z * n + x] for z in range(n) for x in range(18, n))


def piers():
    """How much higher a river stands before the piers of a bridge than between them, m."""
    n = 97
    with Tessera(size=n, seed=2) as w:
        w.call("channel", name="terrain.height", values=[(0 if 24 <= x <= 72 else 5) - .004 * z for z in range(n) for x in range(n)])
        w.call("channel", name="hydro.depth", values=[2. if 24 <= x <= 72 else 0. for z in range(n) for x in range(n)])
        w.call("settlement.road", **{"class": "street", "path": [[8, 48], [88, 48]]})
        bridge = record(w, "settlement.bridges")[0]
        w.call("hydro.edge", side="north", kind="inflow", rate=300)
        w.call("simulate", seconds=30, dt=.1)
        h, d = w.channel("terrain.height")[0], w.channel("hydro.depth")[0]
        line = lambda z: [h[z * n + x] + d[z * n + x] for x in range(28, 69)]
        return bridge["piers"], max(line(43)) - min(line(48))


def measure():
    rise, within, lost, a = stream()
    sill, apart = rising()
    with Tessera(size=17, device="auto") as probe:
        gpu = probe.call("devices")["in_use"] == "gpu"
    unlike = max(abs(p - q) for p, q in zip(a, stream("gpu")[3])) if gpu else 0
    count, dammed = piers()
    return [
        Measure("flood stands higher before a house than behind it, m", rise, least=.05),
        Measure("depth within while it runs past, m", within, most=.02),
        Measure("water lost, share", lost, most=1e-5),
        Measure("level at which it comes in at the door, m", sill or 99, least=.1, most=.6),
        Measure("within against without once it is over the sill, m", apart, most=.03),
        Measure("change of water at rest on both sides of a wall, m", still(), most=1e-4),
        Measure("depth behind a rampart, m", rampart(), most=1e-4),
        Measure("piers of the bridge", count, least=1),
        Measure("river dammed up by them, m", dammed, least=.03),
        Measure("flood on CPU and GPU, m apart", unlike, most=.02),
    ]
