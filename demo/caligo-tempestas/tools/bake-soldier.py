#!/usr/bin/env python3
"""Dresses a man made by the people engine for the winter and packs him for the page.

The engine gives the body, its bones and how the skin hangs on them. The parka,
its belt and the trousers are laid over that body at the thickness they have,
hang off the hips where nothing is under them, and crease where the joints
bend. Everything is then moved from the stance of the engine to that of the
skeleton in src/06_infantry_props.js.

    python3 tools/bake-soldier.py       needs numpy and scipy
"""
import base64, json, struct, sys, tempfile
from pathlib import Path

import numpy as np
from scipy.ndimage import binary_fill_holes, gaussian_filter, label
from scipy.spatial import cKDTree

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / "bindings/python"))
from tessera import Tessera  # noqa: E402

MAN = dict(sex=0, age=28, height=1.78, weight=.62, muscle=.6, hat=0, pack=0, boots=1, laced=0, sleeve_width=.55, soiled=0, hair=0)


def body():
    with tempfile.TemporaryDirectory() as t, Tessera(engine="render", size=33, seed=1) as w:
        w.call("submit", bodies=[dict(body=dict(preset="man", params=MAN), x=0, y=0, z=0, yaw=0, clip="idle", time=0)])
        w.export(t, formats=["glb"])
        b = (Path(t) / "scene.glb").read_bytes()
    n = struct.unpack("<I", b[12:16])[0]
    g, raw = json.loads(b[20:20 + n]), b[28 + n:]

    def get(i):
        a = g["accessors"][i]
        v = g["bufferViews"][a["bufferView"]]
        k = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        kind = {5126: "<f4", 5123: "<u2", 5125: "<u4", 5121: "u1"}[a["componentType"]]
        return np.frombuffer(raw, kind, a["count"] * k, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, k)

    mesh = next(m for m in g["meshes"] if m["name"].endswith("_skinned"))["primitives"][0]
    a, skin = mesh["attributes"], g["skins"][0]
    names = [g["nodes"][j]["name"].split("_", 1)[1] for j in skin["joints"]]
    heads = [np.linalg.inv(m.reshape(4, 4).T)[:3, 3] for m in get(skin["inverseBindMatrices"])]
    w = get(a["WEIGHTS_0"]).astype("f8")
    w = w / w.sum(1, keepdims=True)
    return get(a["POSITION"]).astype("f8"), get(a["NORMAL"]).astype("f8"), get(mesh["indices"]).reshape(-1, 3).astype(int), w, get(a["JOINTS_0"]), names, dict(zip(names, heads))


# The skeleton of the demo at rest.
BONES = ["pelvis", "lumbar", "chest", "neck"] + [b + s for s in "LR" for b in ("clavicle", "upperArm", "forearm", "hand", "thigh", "shin", "foot")] + ["Lsole2", "Rsole2"]


def goes_to(name):
    side = {"r": "L", "l": "R"}.get(name.rsplit("_", 1)[-1])  # the engine faces the same way, with its right at -x
    part = name.split("_")[0]
    if part in ("pelvis",): return "pelvis"
    if part in ("spine", "spine2"): return "lumbar"
    if part == "chest": return "chest"
    if part in ("neck", "head", "eye"): return "neck"
    if part == "toe": return side + "sole2"
    if part in ("clavicle", "forearm", "hand", "thigh", "shin", "foot"): return part + side
    if part == "upperarm": return "upperArm" + side
    return "hand" + side


def moves(at):
    """How each part of the body goes from one stance to the other: p -> m p + t."""
    out = {}
    up = 1.115
    torso = (np.diag([1.02, up, 1.0]), np.array([0, .86 - .953 * up, -.012]))
    for b in ("pelvis", "lumbar", "chest", "neck", "clavicleL", "clavicleR"):
        out[b] = torso
    for s, e, x in (("L", "_r", -1), ("R", "_l", 1)):
        def along(a, b, to, long_):
            d = at[b + e] - at[a + e]
            have = np.linalg.norm(d)
            d = d / have
            down = np.array([0, -1., 0])
            v, c = np.cross(d, down), d @ down
            k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
            turn = np.eye(3) + k + k @ k / (1 + c)
            m = np.diag([1, long_ / have, 1]) @ turn
            return m, np.array(to) - m @ at[a + e]
        out["upperArm" + s] = along("upperarm", "forearm", [.22 * x, 1.36, 0], .28)
        out["forearm" + s] = along("forearm", "hand", [.22 * x, 1.08, 0], .26)
        out["hand" + s] = out["forearm" + s]
        out["thigh" + s] = along("thigh", "shin", [.11 * x, .86, 0], .42)
        out["shin" + s] = along("shin", "foot", [.11 * x, .44, 0], .41)
        m = np.diag([1.04, .074 / .092, 1.0])
        out["foot" + s] = out[s + "sole2"] = (m, np.array([.11 * x, .03, 0]) - m @ at["foot" + e])
    return out


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def surface(f, lo, h):
    """The nought of a field as a mesh, one point for each cell it passes through."""
    s = binary_fill_holes(f < 0)
    lump, _ = label(s)
    s = lump == np.bincount(lump[lump > 0]).argmax()
    # Two cells that meet at an edge only would share it between four faces: fill one in.
    for _ in range(40):
        fill = np.zeros_like(s)
        for u, w in ((0, 1), (1, 2), (0, 2)):
            a, b = np.roll(s, -1, u), np.roll(s, -1, w)
            c = np.roll(a, -1, w)
            fill |= ~s & ~c & a & b
            fill |= np.roll(s & c & ~a & ~b, 1, u)
        if not fill.any(): break
        s = binary_fill_holes(s | fill)
    f = np.where(s, np.minimum(f, -1e-4), np.maximum(f, 1e-4))
    corner = np.stack([s[i:s.shape[0] - 1 + i, j:s.shape[1] - 1 + j, k:s.shape[2] - 1 + k] for i in (0, 1) for j in (0, 1) for k in (0, 1)])
    cut = corner.any(0) & ~corner.all(0)
    cell = np.argwhere(cut)
    index = np.full(cut.shape, -1)
    index[cut] = np.arange(len(cell))
    total, count = np.zeros((len(cell), 3)), np.zeros(len(cell))
    offs = [np.array(o) for o in np.ndindex(2, 2, 2)]
    for a in offs:
        for axis in range(3):
            if a[axis]: continue
            b = a.copy(); b[axis] = 1
            fa, fb = f[tuple((cell + a).T)], f[tuple((cell + b).T)]
            hit = (fa < 0) != (fb < 0)
            t = fa[hit] / (fa[hit] - fb[hit])
            total[hit] += a + (b - a) * t[:, None]
            count[hit] += 1
    v = lo + (cell + total / count[:, None]) * h
    faces = []
    for axis in range(3):
        u, w = [(1, 2), (2, 0), (0, 1)][axis]
        step = np.eye(3, dtype=int)
        inner = [slice(1, n - 1) for n in f.shape]
        inner[axis] = slice(0, f.shape[axis] - 1)
        here_, next_ = s[tuple(inner)], np.roll(s, -1, axis)[tuple(inner)]
        for flip in (False, True):
            e = np.argwhere(here_ & ~next_ if not flip else ~here_ & next_)
            e = e + np.array([0 if i == axis else 1 for i in range(3)])
            q = [index[tuple((e - d).T)] for d in (step[u] + step[w], step[w], 0 * step[u], step[u])]
            if flip: q = q[::-1]
            faces += [np.stack([q[0], q[1], q[2]], 1), np.stack([q[0], q[2], q[3]], 1)]
    faces = np.concatenate(faces)
    # Evens out the steps of the grid.
    edges = np.unique(np.sort(np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]), 1), axis=0)
    for rate in (.45, -.47, .45, -.47):
        near, n = np.zeros_like(v), np.zeros(len(v))
        for a, b in ((0, 1), (1, 0)):
            np.add.at(near, edges[:, a], v[edges[:, b]]); np.add.at(n, edges[:, a], 1)
        v = v + rate * (near / n[:, None] - v)
    return v, faces


def tidy(v, f):
    """Parts places where two sheets touch in a point, and eases folds that turn over."""
    around = [[] for _ in v]
    for i, t in enumerate(f):
        for a in t: around[a].append(i)
    v, f, of = list(v), f.copy(), list(range(len(v)))
    for a in range(len(around)):
        left = set(around[a]); sheets = []
        while left:
            todo, sheet = [left.pop()], []
            while todo:
                i = todo.pop(); sheet.append(i)
                near = [k for k in left if len(set(f[i]) & set(f[k])) > 1]
                left -= set(near); todo += near
            sheets.append(sheet)
        for sheet in sheets[1:]:
            mid = np.mean([v[b] for i in sheet for b in f[i] if b != a], 0)
            for i in sheet: f[i][f[i] == a] = len(v)
            v.append(v[a] * .8 + mid * .2); of.append(a)
    v = np.array(v)
    for _ in range(60):
        n = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
        at = np.zeros_like(v)
        for k in range(3): np.add.at(at, f[:, k], n)
        bad = (np.einsum("ikj,ij->ik", at[f], n) <= 0).any(1)
        if not bad.any(): break
        for a in np.unique(f[bad]):
            v[a] = v[a] * .5 + .5 * v[np.unique(f[(f == a).any(1)])].mean(0)
    return v, f, np.array(of)


def main():
    p, n, tri, w, j, names, at = body()
    to = np.array([BONES.index(goes_to(k)) for k in names])
    hang = np.zeros((len(p), len(BONES)))
    for c in range(w.shape[1]):
        np.add.at(hang, (np.arange(len(p)), to[j[:, c]]), w[:, c])

    # Close points all over the skin, each with the weights and the way out there.
    a, b, c = p[tri[:, 0]], p[tri[:, 1]], p[tri[:, 2]]
    rng = np.random.default_rng(3)
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 2
    pick = rng.choice(len(tri), 90000, p=area / area.sum())
    r = np.sqrt(rng.uniform(size=(90000, 1))); q = rng.uniform(size=(90000, 1))
    bary = np.concatenate([1 - r, r * (1 - q), r * q], 1)
    blend = lambda x: np.einsum("ij,ijk->ik", bary, x[tri[pick]])
    sp, sn, sw = blend(p), blend(n), blend(hang)
    sn /= np.linalg.norm(sn, axis=1, keepdims=True) + 1e-9
    part = np.array(BONES)[sw.argmax(1)]
    is_ = lambda *k: np.array([any(x.startswith(y) for y in k) for x in part])

    h = .0155
    lo, hi = np.array([-.70, .18, -.26]), np.array([.70, 1.62, .30])
    size = np.ceil((hi - lo) / h).astype(int)
    grid = lo + np.stack(np.meshgrid(*[np.arange(k) for k in size], indexing="ij"), -1) * h
    x, y, z = np.moveaxis(grid, -1, 0)

    def wool(seed, scale):
        r = np.random.default_rng(seed).normal(size=size)
        r = gaussian_filter(r, [max(.01, s / h) for s in scale])
        return r / r.std()

    def over(mask, thick, grid=grid):
        tree = cKDTree(sp[mask])
        d, i = tree.query(grid.reshape(-1, 3), k=4, distance_upper_bound=.16)
        far = ~np.isfinite(d)
        i = np.where(far, 0, i)
        way = grid.reshape(-1, 1, 3) - sp[mask][i]
        side = np.einsum("ijk,ijk->ij", way, sn[mask][i])
        out = np.where(side.mean(1) >= 0, 1, -1) * d[:, 0]
        out[far[:, 0]] = .16
        return out.reshape(grid.shape[:3]) - thick

    # ---- Parka: loose on the chest, drawn in at the belt, hanging to the thighs.
    arm = np.zeros(size); creases = np.zeros(size); sleeve_end = np.full(size, -1.)
    for e in "rl":
        s, k, t = at["upperarm_" + e], at["forearm_" + e], at["hand_" + e]
        for a_, b_, first in ((s, k, 1), (k, t, 0)):
            d = b_ - a_; long_ = np.linalg.norm(d); d /= long_
            along = (grid - a_) @ d
            off = np.linalg.norm(grid - a_ - along[..., None] * d, axis=-1)
            near = smooth(.17, .11, off) * smooth(-.03, .05, along) * smooth(long_ + .05, long_ - .03, along)
            arm = np.maximum(arm, near)
            # Rings of cloth pushed up about the elbow and above the cuff.
            crowd = smooth(.13, .02, long_ - along) if first else np.maximum(smooth(.09, .0, along), .8 * smooth(.1, .03, long_ - along))
            creases += near * crowd * np.sin(along * 150 + 2.2 * wool(20 + first, (.05, .05, .05)))
        d = t - k; d /= np.linalg.norm(d)
        sleeve_end = np.maximum(sleeve_end, np.where((grid - k) @ d > 0, (grid - t) @ d + .012, -1) * (np.sign(x) == np.sign(t[0])) - (np.sign(x) != np.sign(t[0])))
    belt = np.exp(-((y - 1.055) / .035) ** 2)
    bag = np.exp(-((y - 1.13) / .05) ** 2)
    upper = is_("pelvis", "lumbar", "chest", "neck", "clavicle", "upperArm", "forearm", "thigh") & (sp[:, 1] > .90)
    thick = .036 + .012 * bag - .026 * belt - .008 * arm
    coat = over(upper, thick)
    drop = np.clip((1.03 - y) / .32, 0, 1)
    flare = np.sin(np.arctan2(z, x) * 9 + 1.7 * wool(5, (.09, .16, .09))) * drop
    rx, rz = .172 + .048 * drop ** .7 + .009 * flare, .128 + .05 * drop ** .7 + .009 * flare
    rad = np.sqrt((x / rx) ** 2 + ((z - .018) / rz) ** 2)
    skirt = np.where(y < 1.05, (rad - 1) * np.minimum(rx, rz), .16)
    soft = .03
    m = np.clip(.5 + .5 * (skirt - coat) / soft, 0, 1)
    coat = skirt * (1 - m) + coat * m - soft * m * (1 - m)
    coat = gaussian_filter(coat, .8)
    # Long soft folds that hang, small ones where it is drawn in.
    trunk = 1 - arm
    coat -= .0062 * trunk * wool(1, (.028, .085, .028)) + .0035 * wool(2, (.02, .024, .02)) + .0062 * creases
    coat -= .006 * trunk * np.exp(-((y - 1.1) / .05) ** 2) * np.sin(np.arctan2(z, x) * 21 + 2 * wool(6, (.04, .06, .04)))
    hem = .735 + .008 * wool(7, (.07, .07, .07))
    waist = coat.copy()
    coat = np.maximum.reduce([coat, hem - y, y - 1.525 - .25 * z, sleeve_end])
    strap = np.maximum(gaussian_filter(waist, 1.6) - .007, np.abs(y - 1.052) - .024)

    # ---- Trousers: wide, bagging over the shaft of the boot.
    legs = is_("thigh", "shin", "pelvis", "foot") & (sp[:, 1] > .16) & (sp[:, 1] < 1.0)
    bag = np.exp(-((y - .32) / .045) ** 2)
    knee = np.exp(-((y - .5) / .1) ** 2)
    pants = gaussian_filter(over(legs, .019 + .008 * bag - .012 * smooth(.30, .25, y)), .8)
    pants -= .0075 * wool(8, (.03, .045, .03)) * (.6 + knee) + .0055 * (bag + .7 * knee) * np.sin(y * 170 + 2 * np.arctan2(z, np.abs(x) - .1) + 2.4 * wool(9, (.04, .04, .04)))
    pants = np.maximum.reduce([pants, .262 - y, y - .93])
    # Two legs, not one web: parted up to the seat, the inside of each a little round.
    seat = .775
    between = .0105 + 1.4 * (z - .005) ** 2 - np.abs(x)
    pants = np.maximum(pants, np.where(y < seat, between, between - (y - seat) * 1.2))

    move = moves(at)
    ms = np.stack([move[b][0] for b in BONES]); ts = np.stack([move[b][1] for b in BONES])
    tree = cKDTree(sp)

    def settle(v, wt):
        return np.einsum("ij,ijk->ik", wt, np.einsum("jkl,il->ijk", ms, v) + ts)

    def worn(v, mask):
        t = cKDTree(sp[mask])
        d, i = t.query(v, k=24)
        k = 1 / (d + .012) ** 2
        return np.einsum("ij,ijk->ik", k / k.sum(1, keepdims=True), sw[mask][i])

    B = {b: i for i, b in enumerate(BONES)}

    def hung(v, wt):
        """Below the belt the coat goes with the hips and, more and more, with the thighs."""
        low = smooth(1.0, .74, v[:, 1])
        side = smooth(-.07, .07, v[:, 0])
        go = low * np.where(v[:, 2] > 0, .92, .78)
        new = np.zeros_like(wt)
        new[:, B["thighR"]], new[:, B["thighL"]], new[:, B["pelvis"]] = go * side, go * (1 - side), 1 - go
        k = smooth(1.0, .93, v[:, 1])[:, None] * (np.abs(v[:, 0]) < .3)[:, None]
        return wt * (1 - k) + new * k

    def legged(v):
        """Each leg hangs on its own bones alone; the seat between them on the hips."""
        mine = [worn(v, legs & (sp[:, 0] * e > 0)) for e in (-1, 1)]
        for wt, e in zip(mine, "RL"):
            for b in ("thigh", "shin", "foot"): wt[:, B[b + e]] = 0
            wt[:, B[e + "sole2"]] = 0
            wt /= wt.sum(1, keepdims=True)
        wide = .002 + .075 * smooth(seat - .02, seat + .10, v[:, 1])
        right = smooth(-wide, wide, v[:, 0])[:, None]
        wt = mine[0] * (1 - right) + mine[1] * right
        hips = .85 * np.exp(-(v[:, 0] / .045) ** 2) * smooth(seat - .05, seat + .03, v[:, 1])
        wt *= 1 - hips[:, None]
        wt[:, B["pelvis"]] += hips
        return wt

    parts = {}
    for name, field, mask in (("parka", coat, upper), ("belt", strap, upper), ("trousers", pants, legs)):
        v, f = surface(field, lo, h)
        wt = legged(v) if name == "trousers" else hung(v, worn(v, mask))
        parts[name] = (v, f, wt)
    # The boots are the engine's own, closed at the top inside the trousers.
    fine = .0115
    foot = is_("foot", "shin", "Lsole", "Rsole") & (sp[:, 1] < .40)
    end = np.array([.30, .34, .25]); start = np.array([-.30, -.03, -.20])
    shoes = start + np.stack(np.meshgrid(*[np.arange(int(k)) for k in (end - start) / fine], indexing="ij"), -1) * fine
    f = np.maximum(gaussian_filter(over(foot, .003, shoes), .45), shoes[..., 1] - .30)

    def shod(v, e):
        """A boot bends in a band about the ankle and again at the ball of the foot, evenly all round."""
        shaft = smooth(.075, .185, v[:, 1] + .35 * np.minimum(0, v[:, 2] + .053))
        tip = smooth(.045, .125, v[:, 2]) * (1 - shaft)
        wt = np.zeros((len(v), len(BONES)))
        wt[:, B["shin" + e]], wt[:, B[e + "sole2"]], wt[:, B["foot" + e]] = shaft, tip, 1 - shaft - tip
        return wt

    # One at a time: a mesh keeps only its largest body.
    pair = []
    for side in (-1, 1):
        v, t = surface(np.maximum(f, -side * shoes[..., 0] + .004), start, fine)
        pair.append((v, t, shod(v, "L" if side < 0 else "R")))
    parts["boots"] = tuple(np.concatenate([a, b + (len(pair[0][0]) if k == 1 else 0)]) for k, (a, b) in enumerate(zip(*pair)))

    out = {"bones": BONES, "parts": {}}
    for name, (v, f, wt) in parts.items():
        order = np.argsort(-wt, 1)[:, :4]
        four = np.take_along_axis(wt, order, 1)
        four /= four.sum(1, keepdims=True)
        full = np.zeros_like(wt); np.put_along_axis(full, order, four, 1)
        q = settle(v, full)
        q, f, of = tidy(q, f)
        order, four = order[of], four[of]
        eight = np.round(four * 255).astype(int); eight[:, 0] += 255 - eight.sum(1)
        pack = lambda x, kind: base64.b64encode(np.ascontiguousarray(x).astype(kind).tobytes()).decode()
        out["parts"][name] = {"at": pack(np.round(q * 16000), "<i2"), "bone": pack(order, "u1"), "share": pack(eight, "u1"), "faces": pack(f, "<u2")}
        e = np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1)
        n = np.unique(e, axis=0, return_counts=True)[1]
        vol = np.einsum("ij,ij->i", q[f[:, 0]], np.cross(q[f[:, 1]], q[f[:, 2]])).sum() / 6
        print("edges with 1, 3 or more faces:", (n == 1).sum(), (n > 2).sum(), "volume", vol.round(4))
        print(name, len(q), "points", len(f), "triangles", q.min(0).round(3), q.max(0).round(3))
    (here.parent / "data/soldier.json").write_text(json.dumps(out, separators=(",", ":")))
    print(round((here.parent / "data/soldier.json").stat().st_size / 1e6, 2), "MB")


main()
