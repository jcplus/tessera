#!/usr/bin/env python3
"""Fits the movements of a face, given as shifts of the points of another mesh,
to the standard human, and packs them.

    python3 tools/face_base.py path/to/data src/body/human.bin src/body/face.bin

`data` holds 3dobjs/base.obj and targets/expression/units. No packages needed.
What it does:
  * bends the space about the standard face onto the other one, held at places
    that both have (corners of the eyes, tip of the nose, lips, chin, ...);
  * reads for each point of the standard face the shift of the nearest place on
    the other surface, upper and lower lip and lid each from its own side;
  * makes the upper lid meet the lower one and pass round the eyeball;
  * brings the line of the teeth and the tongue along.
"""
import heapq
import math
import os
import struct
import sys

PEOPLES = ("african", "asian", "caucasian")
# Name here, name there. A pair is stored for the left side only.
PAIRS = (("lid_close", "eye-left-closure"), ("lid_open", "eye-left-opened-up"), ("squint", "eye-left-slit"), ("brow_down", "eyebrows-left-down"),
         ("brow_outer_up", "eyebrows-left-extern-up"), ("brow_inner_up", "eyebrows-left-inner-up"), ("brow_up", "eyebrows-left-up"),
         ("nostril_wide", "nose-left-dilatation"), ("nostril_up", "nose-left-elevation"))
WHOLE = (("jaw_open", "mouth-open"), ("lips_press", "mouth-compression"), ("corners_up", "mouth-corner-puller"), ("corners_down", "mouth-depression"),
         ("lower_lip_down", "mouth-depression-retraction"), ("lips_up", "mouth-elevation"), ("lips_out", "mouth-eversion"), ("lips_apart", "mouth-parling"),
         ("lips_apart_wide", "mouth-part-later"), ("lips_forward", "mouth-protusion"), ("lips_round", "mouth-pursing"), ("lips_back", "mouth-retraction"),
         ("upper_lip_up", "mouth-upward-retraction"), ("neck_tense", "neck-platysma"), ("nose_wrinkle", "nose-compression"), ("nose_down", "nose-depression"))
# The same places on both, millimetres: standard human, other mesh.
PLACES = (((0, 1569.6, 160.1), (0, 690.9, 168.1)), ((0, 1555.2, 146.0), (0, 678.0, 156.0)), ((0, 1540.9, 148.4), (0, 668.3, 160.2)),
          ((0, 1534.1, 144.8), (0, 660.1, 154.5)), ((0, 1533.5, 144.9), (0, 658.9, 154.8)), ((0, 1527.7, 147.5), (0, 652.7, 156.2)),
          ((0, 1515.5, 141.1), (0, 643.0, 149.1)), ((0, 1501.6, 142.3), (0, 632.7, 149.9)), ((0, 1487.7, 130.0), (0, 616.1, 134.6)),
          ((0, 1477.6, 94.5), (0, 616.9, 103.0)), ((0, 1609.0, 137.0), (0, 732.3, 150.6)), ((0, 1630.0, 138.1), (0, 756.0, 153.4)),
          ((0, 1655.8, 130.1), (0, 785.0, 147.3)), ((0, 1691.8, 98.4), (0, 829.0, 116.7)), ((22.7, 1532.4, 131.1), (25.9, 660.4, 141.5)),
          ((20.5, 1602.7, 123.6), (17.4, 728.4, 139.9)), ((43.8, 1601.2, 119.4), (43.8, 728.6, 134.5)), ((31.5, 1606.8, 127.9), (31.1, 733.2, 141.1)),
          ((32.0, 1598.7, 126.6), (31.1, 723.9, 140.5)), ((30.9, 1604.4, 112.6), (30.8, 728.4, 124.5)))
LIPS = {"upper": 2, "lower": 5}  # of the places, middle of each lip outside
LEAST = 5e-5  # metres; smaller shifts are left out


def add(a, b, k=1.0):
    return (a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def size(a):
    return math.sqrt(dot(a, a))


def unit(a):
    return tuple(x / (size(a) or 1) for x in a)


def read_human(path):
    b = open(path, "rb").read()
    p = 4

    def get(f):
        nonlocal p
        v = struct.unpack_from("<" + f, b, p)
        p += struct.calcsize("<" + f)
        return v

    count = get("3H")
    joints, bones, body, face, hand, tapes = get("6H")
    sheets = get("3H")
    n = count[2]
    names = {}
    for _ in range(joints):
        name = b[p:p + 20].split(b"\0")[0].decode()
        p += 20
        names[name] = get("hh4f")[2:5]
    p += 2 * bones + 4 * bones * bones
    lo, hi = get("3f"), get("3f")
    r = get("%dH" % (3 * n))
    at = [tuple(lo[k] + (hi[k] - lo[k]) * r[3 * i + k] / 65535 for k in range(3)) for i in range(n)]
    mark = get("%dB" % n)
    p += n * (8 + bones) + 4 * body + 3 * n * body
    for modes in (face, hand):
        some = get("H")[0]
        p += 2 * some + 4 * modes + 3 * some * modes
    s = get("%dH" % (3 * sheets[0]))
    return at, mark, [s[i:i + 3] for i in range(0, len(s), 3)], names


def read_other(data):
    at, groups, now = [], {}, None
    with open(os.path.join(data, "3dobjs", "base.obj")) as f:
        for line in f:
            s = line.split()
            if not s:
                continue
            if s[0] == "v":
                at.append(tuple(float(x) * .1 for x in s[1:4]))
            elif s[0] == "g":
                now = groups.setdefault(s[1], [])
            elif s[0] == "f":
                i = [int(x.split("/")[0]) - 1 for x in s[1:]]
                now.extend((i[0], i[k], i[k + 1]) for k in range(1, len(i) - 1))
    return at, groups


def read_unit(data, name):
    """The mean over the three sets, as {point: shift}."""
    out = {}
    for people in PEOPLES:
        with open(os.path.join(data, "targets", "expression", "units", people, name + ".target")) as f:
            for line in f:
                s = line.split()
                if len(s) == 4 and s[0][0] != "#":
                    i = int(s[0])
                    out[i] = add(out.get(i, (0, 0, 0)), tuple(float(x) * .1 for x in s[1:]), 1 / len(PEOPLES))
    return out


def bend(pairs):
    """A smooth map that takes the first of each pair to the second."""
    n = len(pairs)
    m = n + 4
    a = [[0.0] * (m + 3) for _ in range(m)]
    for i, (p, q) in enumerate(pairs):
        for j, (r, _) in enumerate(pairs):
            a[i][j] = size(add(p, r, -1))
        for k, v in enumerate((1.0,) + p):
            a[i][n + k] = a[n + k][i] = v
        a[i][m:] = q
    for i in range(m):
        k = max(range(i, m), key=lambda r: abs(a[r][i]))
        a[i], a[k] = a[k], a[i]
        for r in range(m):
            if r != i and a[r][i]:
                f = a[r][i] / a[i][i]
                a[r] = [x - f * y for x, y in zip(a[r], a[i])]
    w = [[a[i][m + c] / a[i][i] for c in range(3)] for i in range(m)]

    def go(p):
        t = [size(add(p, q, -1)) for q, _ in pairs] + [1.0, *p]
        return tuple(sum(x * row[c] for x, row in zip(t, w)) for c in range(3))

    return go


def lips_of(at, sheet, upper, low, reach=.035):
    """Which lip a point is on: 1 upper, -1 lower, by the shorter way over the skin."""
    links = {}
    for t in sheet:
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            d = size(add(at[a], at[b], -1))
            links.setdefault(a, {})[b] = d
            links.setdefault(b, {})[a] = d
    far = []
    for seed in (upper, low):
        first = min(links, key=lambda i: size(add(at[i], seed, -1)))
        best, heap = {first: 0.0}, [(0.0, first)]
        while heap:
            d, i = heapq.heappop(heap)
            if d > best[i] or d > reach:
                continue
            for j, e in links[i].items():
                if d + e < best.get(j, 1e9):
                    best[j] = d + e
                    heapq.heappush(heap, (d + e, j))
        far.append(best)
    return {i: 1 if far[0].get(i, 1) < far[1].get(i, 1) else -1 for i in set(far[0]) | set(far[1])}


def nearest(p, a, b, c):
    """Shares of the corners in the place of a triangle that is nearest to p."""
    ab, ac, ap = add(b, a, -1), add(c, a, -1), add(p, a, -1)
    d1, d2 = dot(ab, ap), dot(ac, ap)
    if d1 <= 0 and d2 <= 0:
        return 1, 0, 0
    bp = add(p, b, -1)
    d3, d4 = dot(ab, bp), dot(ac, bp)
    if d3 >= 0 and d4 <= d3:
        return 0, 1, 0
    vc = d1 * d4 - d3 * d2
    if vc <= 0 <= d1 and d3 <= 0:
        t = d1 / (d1 - d3)
        return 1 - t, t, 0
    cp = add(p, c, -1)
    d5, d6 = dot(ab, cp), dot(ac, cp)
    if d6 >= 0 and d5 <= d6:
        return 0, 0, 1
    vb = d5 * d2 - d1 * d6
    if vb <= 0 <= d2 and d6 <= 0:
        t = d2 / (d2 - d6)
        return 1 - t, 0, t
    va = d3 * d6 - d5 * d4
    if va <= 0 and d4 >= d3 and d5 >= d6:
        t = (d4 - d3) / ((d4 - d3) + (d5 - d6))
        return 0, 1 - t, t
    s = va + vb + vc
    return va / s, vb / s, vc / s


def line(points, x):
    """Along a run of points in order of x."""
    for a, b in zip(points, points[1:]):
        if x <= b[0]:
            t = max(0.0, (x - a[0]) / max(1e-9, b[0] - a[0]))
            return tuple(a[k] + (b[k] - a[k]) * t for k in range(3))
    return points[-1]


def main():
    data, human, out = sys.argv[1:4]
    at, mark, sheet, joints = read_human(human)
    other, groups = read_other(data)
    mm = lambda p: tuple(x * .001 for x in p)
    both = []
    for p, q in PLACES:
        both.append((mm(p), mm(q)))
        if p[0]:
            both.append(((-p[0] * .001, p[1] * .001, p[2] * .001), (-q[0] * .001, q[1] * .001, q[2] * .001)))
    there, back = bend(both), bend([(q, p) for p, q in both])

    normal = [(0, 0, 0)] * len(at)
    for t in sheet:
        c = cross(add(at[t[1]], at[t[0]], -1), add(at[t[2]], at[t[0]], -1))
        for i in t:
            normal[i] = add(normal[i], c)
    skin = [t for t in groups["body"] if all(other[i][1] > .56 and other[i][2] > -.02 for i in t)]
    # The seam between the lips keeps upper and lower apart on both.
    on = lambda name: PLACES[LIPS[name]]
    here_lips = lips_of(at, [t for t in sheet if at[t[0]][1] > 1.45], mm(on("upper")[0]), mm(on("lower")[0]))
    there_lips = lips_of(other, skin, mm(on("upper")[1]), mm(on("lower")[1]))
    info, by_point = [], {}
    for k, t in enumerate(skin):
        a, b, c = (other[i] for i in t)
        m = tuple((a[j] + b[j] + c[j]) / 3 for j in range(3))
        info.append((unit(cross(add(b, a, -1), add(c, a, -1))), m))
        for i in t:
            by_point.setdefault(i, []).append(k)
    cells = {}
    for i in by_point:
        cells.setdefault(tuple(int(math.floor(x / .01)) for x in other[i]), []).append(i)

    def place(p, n, lip, lid):
        q = there(p)
        key = tuple(int(math.floor(x / .01)) for x in q)
        best = None
        for reach in (1, 2, 4):
            seen = set()
            for dx in range(-reach, reach + 1):
                for dy in range(-reach, reach + 1):
                    for dz in range(-reach, reach + 1):
                        for i in cells.get((key[0] + dx, key[1] + dy, key[2] + dz), ()):
                            seen.update(by_point[i])
            for k in seen:
                m, mid = info[k]
                if dot(m, n) < .1:
                    continue
                if lip and lip * sum(there_lips.get(i, lip) for i in skin[k]) < 0:
                    continue
                if lid and lid * (mid[1] - .7285) < 0:
                    continue
                a, b, c = (other[i] for i in skin[k])
                w = nearest(q, a, b, c)
                d = size(add(q, tuple(a[j] * w[0] + b[j] * w[1] + c[j] * w[2] for j in range(3)), -1))
                if best is None or d < best[0]:
                    best = (d, skin[k], w)
            if best:
                return best
        return None

    # Between the places the map is brought onto the other surface.
    lips = lambda i: here_lips.get(i, 0) if abs(at[i][1] - 1.534) < .02 and abs(at[i][0]) < .0225 else 0
    held = list(both)
    for apart in (.03, .018, .012):
        there = bend(held)
        more = []
        for i, p in enumerate(at):
            if mark[i] & 1 or p[1] < 1.44 or p[2] < 0 or normal[i] == (0, 0, 0) or lips(i) or size(add(p, joints["eye_l"], -1)) < .022:
                continue
            if any(size(add(p, q, -1)) < apart for q, _ in held + more):
                continue
            s = place(p, unit(normal[i]), 0, 0)
            if s and s[0] < .02:
                q = tuple(sum(w * other[j][k] for w, j in zip(s[2], s[1])) for k in range(3))
                more.append((p, q if p[0] else (0.0, q[1], q[2])))
                if p[0]:
                    more.append(((-p[0], p[1], p[2]), (-q[0], q[1], q[2])))
        held += more
    there = bend(held)
    centre = joints["eye_l"]
    some, seats, far = [], [], []
    for i, p in enumerate(at):
        if mark[i] & 1 or p[1] < 1.40 or abs(p[0]) > .11 or p[2] < -.03 or normal[i] == (0, 0, 0):
            continue
        lip = lips(i)
        lid = 0
        if .0205 < p[0] < .0438 and abs(p[1] - 1.603) < .012 and p[2] > .112:
            lid = 1 if p[1] > 1.6027 - .0015 * (p[0] - .0205) / .0233 else -1
        s = place(p, unit(normal[i]), lip, lid)
        if s and s[0] < .02:
            some.append(i), seats.append(s), far.append(s[0])
    far.sort()
    print("points", len(some), "off the other surface, mm: middle %.2f p95 %.2f" % (far[len(far) // 2] * 1e3, far[len(far) * 95 // 100] * 1e3))

    def shifts(unit_):
        return [tuple(sum(w * unit_.get(j, (0, 0, 0))[k] for w, j in zip(s[2], s[1])) for k in range(3)) for s in seats]

    # The edges of the teeth, as a line from right to left, and the tongue whole.
    inner, inner_sheets = [], []
    for g in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue"):
        ids = sorted({i for t in groups[g] for i in t})
        if g != "helper-tongue":
            edge = 1.537 if "upper" in g else 1.529
            ids = [i for i in ids if (back(other[i])[1] - .003 < edge) == ("upper" in g)]
            ids.sort(key=lambda i: math.copysign(.2 - back(other[i])[2], back(other[i])[0]) if abs(back(other[i])[0]) > 1e-3 else 0)
        first = len(inner)
        where = {i: first + k for k, i in enumerate(ids)}
        inner += ids
        inner_sheets.append((first, len(ids), [tuple(where[i] for i in t) for t in groups[g] if all(i in where for i in t)]))
    # The upper teeth show a little below the lip, the lower ones make room.
    drop = [-.003 if k < inner_sheets[2][0] else 0 for k in range(len(inner))]
    inner_at = [add(back(other[i]), (0, d, 0)) for i, d in zip(inner, drop)]

    # The lids: rims in order of x, ends shared.
    edges = {}
    for t in sheet:
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            edges[a, b] = 1
    rim = {a: b for a, b in edges if (b, a) not in edges and not mark[a] & 1 and at[a][1] > 1.58 and not (mark[a] & 128 and mark[b] & 128)}
    rim = sorted(rim, key=lambda i: at[i][0])
    ends = rim[0], rim[-1]
    split = lambda i: at[i][1] - line([at[ends[0]], at[ends[1]]], at[i][0])[1]
    top = [at[i] for i in rim if i in ends or split(i) > 0]
    low = [at[i] for i in rim if i in ends or split(i) < 0]
    ball = [add(p, centre, -1) for p, m in zip(at, mark) if m & 1]

    def clear(p, gap):
        """What moves a place out of the eyeball."""
        d = add(p, centre, -1)
        n = unit(d)
        r = max((size(b) for b in ball if dot(unit(b), n) > .96), default=0) + gap
        return add((0, 0, 0), n, max(0.0, r - size(d)))

    units, arcs = [], None
    for name, file in PAIRS + WHOLE:
        u = read_unit(data, file)
        move = shifts(u)
        ins = [u.get(i, (0, 0, 0)) for i in inner]
        if (name, file) in WHOLE:  # the same on both sides
            for k, i in enumerate(some):
                if mark[i] & 128:
                    move[k] = (0.0, move[k][1], move[k][2])
        if name == "lid_close":
            here = {i: k for k, i in enumerate(some)}
            rim_y = sorted((at[i][0], move[here[i]][1], 0) for i in rim if i not in ends and split(i) > 0 and i in here)
            arcs = []
            for k, i in enumerate(some):
                p, m = at[i], move[k]
                arc = (0, 0, 0)
                if m[1] < -2e-4 and ends[0] is not i and .019 < p[0] < .046:
                    full = min(line(rim_y, p[0])[1], -1e-3)
                    part = min(1.0, max(0.0, m[1] / full))
                    if i in rim:
                        part = 0.0 if i in ends or split(i) < 0 else 1.0
                    need = add(line(low, p[0]), line(top, p[0]), -1)
                    m = (need[0] * part, (need[1] - .0004) * part, need[2] * part)
                    gap = .0012 * part
                    m = add(m, clear(add(p, m), gap))
                    half = add(p, m, .5)
                    arc = clear(half, gap)
                move[k] = m
                arcs.append(arc)
        units.append((name, move, ins))
        print("%-16s most %.1f mm, inside %.1f" % (name, max(map(size, move)) * 1e3, max(map(size, ins)) * 1e3))
    units.append(("lid_arc", arcs, [(0, 0, 0)] * len(inner)))

    keep = [k for k in range(len(some)) if any(size(m[k]) > LEAST for _, m, _ in units)]
    b = bytearray(b"FAC1")
    put = lambda f, *v: b.extend(struct.pack("<" + f, *v))
    put("5H", len(units), len(PAIRS), len(keep), len(inner), len(inner_sheets))
    put("%dH" % len(keep), *(some[k] for k in keep))
    for p in inner_at:
        put("3f", *p)
    for first, n, sheet_ in inner_sheets:
        put("3H", first, n, len(sheet_))
        for t in sheet_:
            put("3H", *t)
    for name, move, ins in units:
        rows = [move[k] for k in keep] + ins
        step = max(max(abs(x) for r in rows for x in r), 1e-6) / 127
        b.extend(name.encode().ljust(16, b"\0"))
        put("f", step)
        for r in rows:
            put("3b", *(round(x / step) for x in r))
    with open(out, "wb") as f:
        f.write(b)
    print("kept", len(keep), "inside", len(inner), "bytes", len(b))


if __name__ == "__main__":
    main()
