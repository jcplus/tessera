"""A rider in the weather: the cape goes by the air that passes it, not by the speed over the ground."""
import math

from stage import Measure, record

from tessera import Tessera


def cape(speed, wind, toward):
    """How far the hem of a cape is behind the rider and above the ground, m. `toward`: 1 the wind blows the way they
    ride, -1 against them."""
    with Tessera(size=193) as w:
        w.call("weather.set", wind_speed=wind, wind_dir=0 if toward > 0 else math.pi, rain=0)
        w.call("fauna.ride", path=[[10, 96], [182, 96]], speed=speed, mane=False, cloth=[{"kind": "cape"}])
        behind = height = 0
        for k in range(240):
            w.tick(1 / 60)
            if k < 120 or k % 10:
                continue
            w.call("present", engines=["fauna"])
            points, (_, comps, _) = w.view("fauna.cloth", "positions")
            me = record(w, "fauna.riders")[0]
            hem = [points[i * comps:i * comps + 3] for i in range(58 * 39, 59 * 39)]
            behind += (me["x"] - sum(p[0] for p in hem) / 39) / 12
            height += (sum(p[1] for p in hem) / 39 - me["y"]) / 12
        return behind, height


def measure():
    calm, along, against = cape(9, 0, 1), cape(9, 9, 1), cape(4, 5, -1)
    print("  hem behind and up: calm %.2f %.2f, wind along %.2f %.2f, slow against the wind %.2f %.2f" % (*calm, *along, *against))
    return [
        Measure("rise of the hem at 9 m/s in calm air over that with a wind of 9 m/s along, m", calm[1] - along[1], least=.3),
        Measure("height of the hem at 4 m/s against 5 m/s of wind over that at 9 m/s in calm air, m", against[1] - calm[1], least=-.25, most=.25),
    ]
