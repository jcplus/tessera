"""What waves leave on a beach: how the sand looks from the last swash up to where none came."""
from stage import Measure
from tessera import Tessera

N, ROW = 97, 60


def beach():
    w = Tessera(size=N, seed=4)
    w.call("planet.configure", tide=0, ocean_current=[0, 0])
    w.call("channel", name="terrain.height", values=[max(-2.5, (x - 60) / 14) for z in range(N) for x in range(N)])
    w.call("channel", name="sand.depth", values=[1.0] * (N * N))
    w.call("hydro.edge", side="west", kind="sea", level=0)
    w.call("hydro.fill", x=5, z=48, level=0)
    w.call("hydro.swell", height=2, period=7)
    return w


def light(w, name, x):
    """Red of what is drawn at a place of the row."""
    at, (count, _, _) = w.view(name, "positions")
    near = min(range(count), key=lambda i: (at[i * 3] - x) ** 2 + (at[i * 3 + 2] - ROW) ** 2)
    return w.view(name, "colors")[0][near * 3]


def measure():
    with beach() as w:
        w.call("hydro.simulate", seconds=20)
        reach, foam = 0, []
        for _ in range(28):
            w.call("hydro.simulate", seconds=.5)
            deep = w.channel("hydro.depth")[0]
            edge = max(x for x in range(40, N) if deep[ROW * N + x] > .015)
            reach = max(reach, edge)
            drawn = [m["name"] for m in w.call("present", engines=["hydro"])["meshes"]]
            at, (count, _, _) = w.view("water.suds", "positions") if "water.suds" in drawn else ((), (0, 0, 0))
            foam.append(any(edge - 4 < at[i * 3] and abs(at[i * 3 + 2] - ROW) < 5 for i in range(count)))
        w.call("hydro.swell", height=0)
        w.call("hydro.simulate", seconds=25)
        w.call("present")
        deep = w.channel("hydro.depth")[0]
        edge = max(x for x in range(40, N) if deep[ROW * N + x] > .015)
        dry, left, under = light(w, "terrain", reach + 4), light(w, "terrain", edge + 1), light(w, "water", edge)
        return [# A wave comes every 7 s and its foam lasts 3.4 s or more.
                Measure("time with threads of foam drawn along the edge, share", sum(foam) / len(foam), least=.5),
                Measure("sand that the water has just left against dry sand, brightness", left / dry, least=.2, most=.6),
                Measure("water at its edge against the wet sand beside it, brightness", under / left, least=.6, most=1.5)]
