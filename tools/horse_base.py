#!/usr/bin/env python3
"""Makes the standard horse from a scanned animation of a ridden one: the bare
animal, a skeleton, skin weights, and two pieces of motion.

    python3 tools/horse_base.py ridden.glb src/body/horse.bin

Needs numpy, scipy, scikit-image, Pillow. Takes a few minutes on two threads.
What it does:
  * tells the horse from rider, tack, mane and tail by colour and place;
  * closes what they covered: a smooth solid is fitted to the skin that is
    seen, to its mirror image, and loosely to the inside of pad, boots and
    bridle; what was guessed is then drawn taut between what was seen;
  * thins it in mirrored pairs to three levels;
  * spreads each bone's hold over the surface by diffusion;
  * finds the turns of the joints that bring the skin to where it is in every
    frame, straightens the fore legs under the elbow for the rest pose, and
    stores one stride of the canter and the jump.
"""
import io
import json
import struct
import sys
import time

import numpy as np
import scipy.sparse as sp
from matplotlib.path import Path
from PIL import Image
from scipy.ndimage import gaussian_filter
from scipy.sparse.csgraph import connected_components
from scipy.sparse.linalg import cg, splu
from scipy.spatial import cKDTree
from scipy.spatial.transform import Rotation
from skimage.measure import marching_cubes

from human_base import thin

LEVELS = [8000, 2800, 800]
HEIGHT = 1.6             # metres at the withers
WIDE = .05
GROUND = -.690           # of the scan
STRIDE, JUMP = (41, 55), (15, 41)  # frames
FLIP = np.array([-1.0, 1, 1])

# name, parent, joint; end, reach: which part of the flesh is its own.
MIDDLE = [
    ("pelvis", None, (0, .100, -.360), (0, .06, -.40), (0, .05, -.20), .15),
    ("spine", "pelvis", (0, .0508, -.1259), (0, 0, -.16), (0, -.02, .06), .19),
    ("chest", "spine", (0, .1314, .0198), (0, -.01, .09), (0, .02, .36), .17),
    ("neck", "chest", (0, .0815, .4009), None, (0, .23, .52), .11),
    ("neck2", "neck", (0, .2013, .5898), None, (0, .40, .65), .08),
    ("head", "neck2", (0, .4327, .6125), None, (0, .19, .88), .07),
    ("tail1", "pelvis", (0, .155, -.50), None, None, 0),
    ("tail2", "tail1", (0, .120, -.555), None, None, 0),
    ("tail3", "tail2", (0, .050, -.595), None, None, 0)]
SIDE = [
    ("ear", "head", (.0487, .4388, .6902), None, (.062, .53, .702), .022),
    ("scapula", "chest", (.0926, .1770, .3809), (.108, .12, .33), (.135, -.06, .46), .075),
    ("upperarm", "scapula", (.1436, -.0559, .4629), None, (.13, -.155, .335), .07),
    ("forearm", "upperarm", (.1285, -.1498, .3256), None, (.09, -.42, .255), .045),
    ("cannonf", "forearm", (.0919, -.4338, .2737), None, (.075, -.605, .22), .03),
    ("pasternf", "cannonf", (.0721, -.6078, .2241), None, (.075, -.645, .275), .026),
    ("hooff", "pasternf", (.0717, -.6527, .2396), None, (.075, -.675, .32), .03),
    ("thigh", "pelvis", (.1017, .0776, -.3682), (.11, 0, -.36), (.14, -.10, -.27), .095),
    ("gaskin", "thigh", (.1325, -.0943, -.2765), None, (.13, -.35, -.49), .055),
    ("cannonh", "gaskin", (.1283, -.3291, -.4971), None, (.125, -.59, -.50), .035),
    ("pasternh", "cannonh", (.1259, -.5721, -.4756), None, (.12, -.645, -.455), .028),
    ("hoofh", "pasternh", (.1195, -.6029, -.4354), None, (.12, -.68, -.41), .03)]
# The left legs of the scan at rest: joint and next joint as (y, z).
LEFT = {"scapula_l": ((.17, .30), (-.06, .50)), "upperarm_l": ((-.06, .50), (-.195, .485)), "forearm_l": ((-.195, .485), (-.395, .675)),
        "cannonf_l": ((-.395, .675), (-.535, .815)), "pasternf_l": ((-.535, .815), (-.565, .89)), "hooff_l": ((-.565, .89), (-.56, .95)),
        "thigh_l": ((.07, -.35), (-.12, -.33)), "gaskin_l": ((-.12, -.33), (-.28, -.615)), "cannonh_l": ((-.28, -.615), (-.505, -.645)),
        "pasternh_l": ((-.505, -.645), (-.51, -.73)), "hoofh_l": ((-.51, -.73), (-.55, -.80))}


def say(*a):
    print("%6.1fs" % (time.time() - START), *a, flush=True)


# ---------------------------------------------------------------- the scan

def read(path):
    raw = open(path, "rb").read()
    n = struct.unpack("<I", raw[12:16])[0]
    doc, blob = json.loads(raw[20:20 + n]), raw[28 + n:]
    kinds = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
    wide = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}

    def table(i):
        a = doc["accessors"][i]
        v = doc["bufferViews"][a["bufferView"]]
        t, k = np.dtype(kinds[a["componentType"]]), wide[a["type"]]
        at, step = v.get("byteOffset", 0) + a.get("byteOffset", 0), v.get("byteStride", 0) or t.itemsize * k
        b = np.frombuffer(blob, "u1")
        r = np.lib.stride_tricks.as_strided(b[at:], (a["count"], t.itemsize * k), (step, 1)).copy().view(t)
        if a.get("normalized"):
            r = r / float(np.iinfo(t).max)
        return r.astype(float) if t.kind == "f" else r

    p = doc["meshes"][0]["primitives"][0]
    A = p["attributes"]
    skin = doc["skins"][0]
    back = table(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
    nodes = doc["nodes"]
    parent = {c: i for i, x in enumerate(nodes) for c in x.get("children", [])}
    anim = doc["animations"][0]
    tracks = {}
    for c in anim["channels"]:
        s = anim["samplers"][c["sampler"]]
        tracks[c["target"]["node"], c["target"]["path"]] = table(s["input"])[:, 0], table(s["output"])
    times = max((t for t, _ in tracks.values()), key=len)

    def local(i, t):
        x = nodes[i]
        if "matrix" in x:
            return np.array(x["matrix"], float).reshape(4, 4).T

        def get(path, rest):
            if (i, path) in tracks:
                at, v = tracks[i, path]
                return np.array([np.interp(t, at, v[:, k]) for k in range(v.shape[1])])
            return np.array(x.get(path, rest), float)
        M = np.eye(4)
        M[:3, :3] = Rotation.from_quat(get("rotation", [0, 0, 0, 1])).as_matrix() * get("scale", [1, 1, 1])
        M[:3, 3] = get("translation", [0, 0, 0])
        return M

    def world(t):
        done = {}

        def of(i):
            if i not in done:
                done[i] = (of(parent[i]) if i in parent else np.eye(4)) @ local(i, t)
            return done[i]
        return np.stack([of(j) for j in skin["joints"]]) @ back

    P, uv = table(A["POSITION"]), table(A["TEXCOORD_0"]) % 1
    v = doc["bufferViews"][doc["images"][1]["bufferView"]]
    o = v.get("byteOffset", 0)
    im = np.asarray(Image.open(io.BytesIO(blob[o:o + v["byteLength"]])).convert("RGB"))
    h, w = im.shape[:2]
    colour = im[np.clip((uv[:, 1] * h).astype(int), 0, h - 1), np.clip((uv[:, 0] * w).astype(int), 0, w - 1)] / 255.
    ids, weights, full = table(A["JOINTS_0"]), table(A["WEIGHTS_0"]), np.c_[P, np.ones(len(P))]

    def frame(f):
        M = world(times[f])
        return sum(weights[:, k:k + 1] * np.einsum("nij,nj->ni", M[ids[:, k]], full)[:, :3] for k in range(4))
    return P, table(p["indices"]).reshape(-1, 3).astype(int), colour, frame, len(times)


def bare(P, T, colour):
    """Triangles of the horse's own skin; vertices of mane and tail."""
    x, y, z = P.T
    lum, sat = colour.mean(1), colour.max(1) - colour.min(1)
    inside = lambda pts: Path(np.array(pts)).contains_points(np.c_[z, y])
    # Rider, saddle and pad; the leg and girth under them.
    bad = inside([(-.135, .9), (-.135, .17), (-.075, .115), (-.07, .02), (-.03, -.02), (.10, -.045), (.095, -.215), (.17, -.20), (.18, -.3),
                  (.24, -.3), (.24, -.03), (.33, 0), (.36, .06), (.35, .17), (.325, .24), (.33, .9)])
    # Dark or coloured: straps, boots, bonnet, bit.
    hoof = (y < -.455) & (z < -.3) | (y < -.60) | ((z > .84) & (y < -.5))
    eye = (y > .34) & (y < .40) & (z > .73) & (z < .80)
    nose = (z > .855) & (y < .25)
    bad |= (lum < np.where((z > .62) & (y > .12), .27, .30)) & ~hoof & ~nose & ~eye
    bad |= (sat > .24) & ~hoof & ~nose
    bad |= (z > .17) & (z < .275) & (y < -.49) & (y > -.655) & (x < 0) & (lum < .45)
    bad |= (z > .765) & (z < .85) & (y > .165) & (y < .245) & (np.abs(x - .012) > .047)
    bad |= (y < -.243) & (np.abs(x) < .04) & (z > -.1)
    mane = inside([(.30, .24), (.345, .268), (.42, .325), (.50, .385), (.55, .435), (.60, .475), (.655, .51), (.70, .7), (.2, .7), (.2, .24)])
    tail = inside([(-1.1, .4), (-.47, .4), (-.47, .185), (-.497, .125), (-.515, .12), (-.53, -.06), (-.545, -.2), (-.7, -.21), (-.7, -.6), (-1.1, -.6)])
    tail &= (y > -.36) & ~((x > .05) & (y < -.225) & (z > -.72)) & (np.abs(x) < .11)
    bad |= mane | tail
    # One ring more: colours bleed at seams, which split vertices.
    _, weld = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_inverse=True)
    weld = weld.ravel()
    E = weld[np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])]
    n = weld.max() + 1
    b = np.zeros(n, bool)
    np.logical_or.at(b, weld, bad)
    q = b.copy()
    np.logical_or.at(q, E[:, 0], b[E[:, 1]])
    np.logical_or.at(q, E[:, 1], b[E[:, 0]])
    keep = ~q[weld][T].any(1)
    K = weld[T[keep]]
    e = np.concatenate([K[:, [0, 1]], K[:, [1, 2]]])
    _, lab = connected_components(sp.coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (n, n)), False)
    size = np.bincount(lab[K[:, 0]], minlength=n)
    return keep & (size[lab[weld[T[:, 0]]]] > 60), mane, tail


# ----------------------------------------------------------- the whole skin

def solid(P, T, colour, keep, mane, tail, h=.006):
    """A closed surface through what is seen, symmetrical, the +X half."""
    A = P[T]
    x, y, z = A.mean(1).T
    lum = colour[T].mean((1, 2))
    N = np.cross(A[:, 1] - A[:, 0], A[:, 2] - A[:, 0])
    area = np.linalg.norm(N, axis=1) / 2
    N /= np.maximum(2 * area, 1e-12)[:, None]
    W, inset = keep.astype(float), np.zeros(len(T))
    hidden = ~keep & ~mane[T].any(1) & ~tail[T].any(1)

    def guide(where, deep, weight):  # tack lies this far off the skin
        m = where & hidden
        W[m], inset[m] = weight, deep
    rings = (np.abs(x) > .047) & (z > .765) & (z < .85) & (y > .16) & (y < .25)
    rein = (z < .76) & (y < .232) | (z < .66) & (y < .27)
    guide((z > .645) & (y > .12) & (z < .93) & ~rings & ~rein, .004, .5)
    guide((z > .63) & (z < .76) & (y > .40), .003, .7)
    guide((x < 0) & (z > .17) & (z < .28) & (y < -.47) & (y > -.655), .008, .5)
    guide((lum < .33) & (y > -.02) & (y < .13) & ((z > -.07) & (z < .09) | (z > .27) & (z < .345)) & (np.abs(N[:, 0]) > .4) & (N[:, 0] * x > 0), .016, .35)
    # The right side stands; the left only helps where the right is covered.
    left = x > 0
    W[left & ((y < .02) & (z < -.18) | (y < .16) & (z > .28) & (z < .62))] = 0
    W[left] *= .25
    W[(np.abs(x) > .03) & (z > .6) & (z < .68) & (y < .235)] = 0
    rng = np.random.default_rng(3)
    i = np.repeat(np.arange(len(T)), np.maximum(1, np.ceil(area / (h * h) * 6)).astype(int) * (W > 0))
    count = np.bincount(i, minlength=len(T))
    r = rng.random((len(i), 2))
    f = r.sum(1) > 1
    r[f] = 1 - r[f]
    Q = A[i, 0] + (A[i, 1] - A[i, 0]) * r[:, :1] + (A[i, 2] - A[i, 0]) * r[:, 1:] - N[i] * inset[i][:, None]
    parts = [(Q, N[i], W[i] * area[i] / count[i])]

    def ridge(line, half, weight):  # the back under the saddle, the crest under the mane
        line = np.array(line)
        k = np.linspace(0, len(line) - 1, 400)
        zz, yy = (np.interp(k, range(len(line)), line[:, c]) for c in (0, 1))
        t = np.gradient(np.c_[zz, yy], axis=0)
        t /= np.linalg.norm(t, axis=1)[:, None]
        o, m = [], []
        for th in np.linspace(-1.1, 1.1, 9):
            o.append(np.c_[half * np.sin(th) / np.sin(1.1) + 0 * zz, yy - half * .55 * (1 - np.cos(th)), zz])
            m.append(np.c_[np.sin(th) + 0 * zz, np.cos(th) * t[:, 0], -np.cos(th) * t[:, 1]])
        long = np.linalg.norm(np.diff(np.c_[zz, yy], axis=0), axis=1).sum()
        o = np.concatenate(o)
        parts.append((o, np.concatenate(m), np.full(len(o), weight * long * 2.3 * half / len(o))))
    ridge([(-.13, .180), (-.05, .177), (.04, .177), (.12, .187), (.20, .209), (.265, .232), (.32, .243), (.37, .262)], .045, .8)
    ridge([(.37, .262), (.42, .312), (.47, .352), (.52, .396), (.56, .434), (.60, .466), (.64, .488)], .014, .9)
    Q, M, w = (np.concatenate(a) for a in zip(*parts))
    Q, M, w = np.concatenate([Q, Q * FLIP]), np.concatenate([M, M * FLIP]), np.r_[w, w]

    # Screened: the gradient follows the normals, the value is 1/2 on the skin.
    lo = np.array([-.25, -.74, -.60])
    n = np.ceil((np.array([.25, .60, 1.0]) - lo) / h).astype(int) + 1
    lo[0] = -(n[0] - 1) * h / 2
    g = (Q - lo) / h
    b = np.floor(g).astype(int)
    fr = g - b
    V = np.zeros((3,) + tuple(n))
    rows, cols, vals = [], [], []
    for k in range(8):
        o = np.array([k & 1, k >> 1 & 1, k >> 2 & 1])
        ww = np.prod(np.where(o, fr, 1 - fr), 1)
        j = b + o
        for a in range(3):
            np.add.at(V[a], tuple(j.T), ww * w * M[:, a] / h ** 3)
        rows.append(np.arange(len(Q))), cols.append(np.ravel_multi_index(j.T, n)), vals.append(ww * np.sqrt(w))
    div = sum(np.gradient(gaussian_filter(V[a], .7), h, axis=a) for a in range(3))
    S = sp.csr_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), (len(Q), int(np.prod(n))))
    L = None
    for a in range(3):
        m = n[a]
        I = [sp.identity(k) for k in n]
        I[a] = sp.diags([np.r_[1, 2 * np.ones(m - 2), 1], -np.ones(m - 1), -np.ones(m - 1)], [0, 1, -1])
        K = sp.kron(sp.kron(I[0], I[1]), I[2])
        L = K if L is None else L + K
    alpha = 4 / h
    B = L.tocsr() * h + alpha * (S.T @ S) + sp.identity(L.shape[0]) * 1e-6 * h
    f, info = cg(B, div.ravel() * h ** 3 + alpha * (S.T @ (np.sqrt(w) * .5)), rtol=1e-5, maxiter=3000, M=sp.diags(1 / B.diagonal()))
    assert info == 0
    level = np.average(S @ f / np.sqrt(w), weights=w)
    f = f.reshape(n)
    v, t, _, _ = marching_cubes((f + f[::-1]) / 2, level)
    v = v * h + lo
    e = np.r_[t[:, :2], t[:, 1:]]
    _, lab = connected_components(sp.coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (len(v),) * 2), False)
    t = t[lab[t[:, 0]] == np.bincount(lab).argmax()]
    if (v[t[:, 0]] * np.cross(v[t[:, 1]], v[t[:, 2]])).sum() < 0:
        t = t[:, ::-1]
    t = t[v[t][:, :, 0].mean(1) > 0]
    u, i = np.unique(t, return_inverse=True)
    v = v[u]
    v[:, 0] = np.maximum(v[:, 0], 0)
    return v, i.reshape(-1, 3)


def fair(v, t, P, T, keep):
    """Draws what was only guessed taut; gives the whole skin and its mirror map."""
    H = len(v)
    c = P[T].mean(1)
    seen = keep & (~(c[:, 0] >= 0) | ~((c[:, 1] < .02) & (c[:, 2] < -.18) | (c[:, 1] < .16) & (c[:, 2] > .28) & (c[:, 2] < .62)))
    r = np.random.default_rng(0).dirichlet((1, 1, 1), (seen.sum(), 6))
    q = np.einsum("nkc,ncd->nkd", r, P[T[seen]]).reshape(-1, 3)
    q[:, 0] = np.abs(q[:, 0])
    x, y, z = v.T
    ear = (y > .462) & (z > .64) & (z < .75) & (x > .02)
    free = cKDTree(q).query(v)[0] > .0045
    free |= (z > .275) & (z < .36) & (y > -.12) & (y < .12) & (x > .09)
    free |= (z > -.09) & (z < .30) & (y > -.05) & (y < .19) & (x > .05)
    free |= (z > .31) & (z < .40) & (y > .20) & (y < .31)
    free |= (z > .45) & (z < .62) & (y < .10) & (y > -.16) & (x < .045)
    free |= (z > .76) & (z < .855) & (y > .13) & (y < .26) & (x > .03)
    e = np.unique(np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1), axis=0)
    A = sp.coo_matrix((np.ones(len(e) * 2), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (H, H)).tocsr()
    f = (free & ~ear).astype(float)
    for _ in range(2):
        f = ((A @ f) > 0).astype(float)
    free = np.where((f > 0) & ~ear)[0]
    # The other half is this one mirrored: neighbours off the middle count twice.
    on = np.abs(x) < 1e-6
    R, C = A.nonzero()
    AA = sp.csr_matrix((np.where(on[R] & ~on[C], 2., 1.), (R, C)), (H, H))
    deg = np.asarray(AA.sum(1)).ravel()
    L = sp.identity(H) - sp.diags(1 / deg) @ AA
    mu = np.full(H, 2e-5)
    mu[(z < .30) & (z > .15) & (y < -.44) & (y > -.665)] = 4e-3
    mu[(z > .62) & (y > .12)] = 6e-5
    o = v.copy()
    for a in range(3):
        B = (L.T @ sp.diags(np.where(on, 0. if a == 0 else .5, 1.)) @ L).tocsr()
        g = free if a else free[~on[free]]
        rest = np.setdiff1d(np.arange(H), g)
        o[g, a] = splu((B[g][:, g] + sp.diags(mu[g])).tocsc()).solve(-(B[g][:, rest] @ o[rest, a]) + mu[g] * v[g, a])
    o[on, 0] = 0
    o[:, 0] = np.maximum(o[:, 0], 0)
    for k in range(4):  # the steps of the grid
        m = AA @ o / deg[:, None]
        m[on, 0] = 0
        o += (.5 if k % 2 == 0 else -.52) * np.where(ear, .5, 1.)[:, None] * (m - o)
    o[:, 0] = np.where(on, 0, np.maximum(o[:, 0], 2e-4))  # each side stays on its side
    off = np.where(~on)[0]
    other = np.arange(H)
    other[off] = H + np.arange(len(off))
    return np.r_[o, o[off] * FLIP], np.r_[t, other[t][:, ::-1]], np.r_[other, off]


# ------------------------------------------------------------ the skeleton

def skeleton():
    rows = [m for m in MIDDLE]
    for s in "lr":
        for n, p, j, a, b, r in SIDE:
            f = (lambda q: None if q is None else (q if s == "l" else (-q[0], q[1], q[2])))
            rows.append((n + "_" + s, p + "_" + s if any(p == q[0] for q in SIDE) else p, f(j), f(a), f(b), r))
    names = [r[0] for r in rows]
    parent = np.array([names.index(r[1]) if r[1] else -1 for r in rows])
    twin = np.array([names.index(n[:-1] + ("r" if n[-1] == "l" else "l")) if n[-2:] in ("_l", "_r") else i for i, n in enumerate(names)])
    return names, parent, twin, np.array([r[2] for r in rows], float), rows


def hold(V, T, mirror, names, twin, rows):
    n, nb = len(V), len(names)
    D, reach = np.full((n, nb), 1e3), np.array([r[5] for r in rows])
    for b, (name, _, j, a, e, r) in enumerate(rows):
        if not r:
            continue
        a, e = np.array(a or j, float), np.array(e, float)
        k = np.clip((V - a) @ (e - a) / ((e - a) @ (e - a)), 0, 1)
        D[:, b] = np.linalg.norm(V - a - k[:, None] * (e - a), axis=1) / r
        if name[-2:] in ("_l", "_r"):
            D[V[:, 0] * (1 if name[-1] == "l" else -1) < -1e-6, b] = 1e3
    near = D.argmin(1)
    far = np.clip(reach[near] * .75, .02, WIDE)  # stout bones hold their flesh as firmly as thin ones
    e = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1), axis=0)
    w = 1 / np.maximum(np.linalg.norm(V[e[:, 0]] - V[e[:, 1]], axis=1), 1e-3)
    A = sp.csr_matrix((np.r_[w, w], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (n, n))
    size = np.linalg.norm(np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]), axis=1) / 6
    H = np.bincount(T.ravel(), np.repeat(size, 3), n) * .55 / far ** 2 * 45 * np.interp(V[:, 1], [-.655, -.61, -.30], [40, 6, 1])
    lu = splu((sp.diags(np.asarray(A.sum(1)).ravel()) - A + sp.diags(H)).tocsc())
    W = np.stack([lu.solve(H * (near == b)) if (near == b).any() else np.zeros(n) for b in range(nb)], 1)
    W = (W + W[mirror][:, twin]) / 2
    W = np.maximum(W - np.sort(W, 1)[:, -5:-4], 0)  # four bones at most, without a jump where one drops out
    W /= W.sum(1)[:, None]
    W[W < .01] = 0
    return W / W.sum(1)[:, None]


class Figure:
    def __init__(self, parent, J):
        self.parent, self.J, self.n = parent, J, len(J)
        self.under = np.zeros((self.n, self.n), bool)
        for i in range(self.n):
            j = i
            while j >= 0:
                self.under[j, i] = True
                j = parent[j]

    def world(self, R, t):
        G, o = np.zeros((self.n, 3, 3)), np.zeros((self.n, 3))
        for i, p in enumerate(self.parent):
            G[i] = R[i] if p < 0 else G[p] @ R[i]
            o[i] = self.J[i] + t if p < 0 else o[p] + G[p] @ (self.J[i] - self.J[p])
        return G, o

    def bend(self, v, w, G, o):
        X = np.einsum("bij,nbj->nbi", G, v[:, None] - self.J[None]) + o[None]
        return X, np.einsum("nb,nbi->ni", w, X)

    def solve(self, v, w, goal, R, t, stiff, rounds, reg, rest=None):
        """Turns of the joints that bring v to goal; `stiff` holds them to `rest`."""
        rest = R if rest is None else rest
        for _ in range(rounds):
            G, o = self.world(R, t)
            X, x = self.bend(v, w, G, o)
            r = goal - x
            c = 1 / np.sqrt(1 + (np.linalg.norm(r, axis=1) / .004) ** 2)  # least mean distance
            c /= c.mean()
            K = np.zeros((len(v), 3, self.n * 3 + 3))
            SW, SX = w @ self.under.T, np.einsum("jb,nbi->nji", self.under.astype(float), w[:, :, None] * X)
            for j, p in enumerate(self.parent):
                arm = SX[:, j] - SW[:, j:j + 1] * o[j]
                g = G[p] if p >= 0 else np.eye(3)
                for a in range(3):
                    K[:, :, j * 3 + a] = np.cross(g[:, a], arm)
            K[:, :, -3:] = np.eye(3)
            A = np.einsum("nia,n,nib->ab", K, c, K, optimize=True) / len(v)
            g = np.einsum("nia,n,ni->a", K, c, r, optimize=True) / len(v)
            off = np.concatenate([Rotation.from_matrix(np.einsum("nij,nkj->nik", rest, R)).as_rotvec().ravel(), np.zeros(3)])
            la = np.r_[stiff.ravel() * reg * .01, 0, 0, 0]
            d = np.linalg.solve(A + np.diag(la + 1e-9), g + la * off)
            turn = d[:-3].reshape(-1, 3)
            turn *= np.minimum(1, .4 / np.maximum(np.linalg.norm(turn, axis=1, keepdims=True), 1e-9))
            R, t = np.einsum("nij,njk->nik", Rotation.from_rotvec(turn).as_matrix(), R), t + d[-3:]
            if np.abs(d).max() < 1e-4:
                break
        return R, t


def motion(P, T, colour, keep, mid, frame, frames, V, W, names, parent, J):
    fig = Figure(parent, J)
    nb, at = len(names), names.index
    stiff = np.ones((nb, 3))
    for i, n in enumerate(names):
        if n in ("spine", "chest"):
            stiff[i] = 1.5, 3, 3
        elif n.startswith("scapula") or n == "neck":
            stiff[i] = 1, 2, 2
        elif n.startswith("tail"):
            stiff[i] = 50
        elif n.startswith(("forearm", "cannon", "pastern", "hoof", "gaskin")):
            stiff[i] = 1, 4, 4
    # What is known of the skin in every frame, and the pad as a loose guide.
    own = np.unique(T[keep])
    x, y, z = P.T
    pad = (colour.mean(1) < .33) & (y > -.02) & (y < .14) & ((z > -.07) & (z < .10) | (z > .26) & (z < .345)) & (np.abs(x) > .12) & (np.abs(x) < .215)
    ids = np.r_[own, np.setdiff1d(np.where(pad)[0], own)]
    loose = np.arange(len(ids)) >= len(own)
    src = P[ids]
    R = np.stack([np.eye(3)] * nb)
    G = {}
    ang = lambda a, b: np.arctan2(b[1] - a[1], b[0] - a[0])
    ends = {**{names[parent[i]]: J[i] for i in range(nb) if parent[i] >= 0 and names[i][-2:] == "_l"}}
    for n, (a, b) in LEFT.items():
        i = at(n)
        e = ends.get(n, J[i] + (0, -.0223, .0804) if n == "hooff_l" else J[i] + (0, -.0771, .0254))
        G[i] = Rotation.from_euler("x", ang(a, b) - ang(J[i][1:], e[1:])).as_matrix()
    for i in G:
        R[i] = G.get(parent[i], np.eye(3)).T @ G[i]
    first, t = R.copy(), np.zeros(3)
    for k in range(6):
        g, o = fig.world(R, t)
        far, i = cKDTree(fig.bend(V, W, g, o)[1]).query(src)
        s = np.where(far < (.05 if k < 2 else .02))[0]
        s = np.random.default_rng(k).choice(s, min(5000, len(s)), False)
        R, t = fig.solve(V[i[s]], W[i[s]], src[s], R, t, stiff, 5, .05, first)
    g, o = fig.world(R, t)
    far, i = cKDTree(fig.bend(V, W, g, o)[1]).query(src)
    ok = (far < .012) | loose & (far < .05)
    w, ids, loose = W[i[ok]], ids[ok], loose[ok]
    M = np.einsum("nb,bij->nij", w, g)
    v = np.linalg.solve(M, (src[ok] - np.einsum("nb,bi->ni", w, o - np.einsum("bij,bj->bi", g, J)))[..., None])[..., 0]
    rng = np.random.default_rng(1)
    a = np.where(loose)[0]
    pick = np.r_[rng.choice(np.where(~loose)[0], 3300, False), rng.choice(a, min(900, len(a)), False)]
    Rs, ts, err = [], [], []
    for f in range(frames):
        q = frame(f)[ids]
        q[:, 0] -= mid[ids]
        R, t = fig.solve(v[pick], w[pick], q[pick], R, t, stiff, 25 if f == 0 else 10, 2e-4)
        g, o = fig.world(R, t)
        err.append(np.linalg.norm(fig.bend(v, w, g, o)[1] - q, axis=1)[~loose])
        Rs.append(R), ts.append(t)
    err = np.array(err) * HEIGHT / (.245 - GROUND) * 100
    say("motion error cm: mean %.2f, worst frame %.2f, p95 %.2f" % (err.mean(), err.mean(1).max(), np.percentile(err, 95)))
    return np.array(Rs), np.array(ts), fig


def main():
    P, T, colour, frame, frames = read(sys.argv[1])
    keep, mane, tail = bare(P, T, colour)
    say("skin", keep.sum(), "of", len(T), "triangles")
    mid = np.interp(P[:, 2], [-.2, .6], [.002, .012])  # it leans a little
    P = P - np.c_[mid, 0 * mid, 0 * mid]
    v, t = solid(P, T, colour, keep, mane, tail)
    V, F, mirror = fair(v, t, P, T, keep)
    say("closed", len(V), "vertices")
    names, parent, twin, J, rows = skeleton()
    W = hold(V, F, mirror, names, twin, rows)
    Rs, ts, fig = motion(P, T, colour, keep, mid, frame, frames, V, W, names, parent, J)

    # The fore legs of the scan are behind the elbow: stand them under it.
    nb, at = len(names), names.index
    G0 = np.stack([np.eye(3)] * nb)
    for s in "lr":
        G0[at("forearm_" + s)] = Rotation.from_euler("x", -9, degrees=True).as_matrix()
        G0[at("cannonf_" + s)] = Rotation.from_euler("x", -14, degrees=True).as_matrix()
    R0 = np.stack([G0[i] if p < 0 else G0[p].T @ G0[i] for i, p in enumerate(parent)])
    g, o = fig.world(R0, np.zeros(3))
    V = fig.bend(V, W, g, o)[1]
    Rs = np.stack([np.stack([(np.eye(3) if p < 0 else G0[p]) @ R[i] @ G0[i].T for i, p in enumerate(parent)]) for R in Rs])
    x, y, z = np.abs(V[:, 0]), V[:, 1], V[:, 2]
    fore, hind = V[(z > .1) & (y < -.5), 1].min(), V[(z < -.1) & (y < -.5), 1].min()
    withers = y[(x < .004) & (z > .30) & (z < .36)].max()
    size = HEIGHT / (withers - hind)
    say("fore hoof %.3f hind %.3f withers %.3f scale %.4f" % (fore, hind, withers, size))
    move = lambda q: (q - (0, hind, -.05)) * size
    V, J = move(V), move(o)
    V[mirror == np.arange(len(V)), 0] = 0

    # Eyes, muzzle, ears and feet keep more.
    keepw = np.ones(len(V))
    keepw[(z > .64) & (y > .12)] = 2.2
    keepw[(y > .34) & (y < .41) & (z > .72) & (z < .81)] = 6
    keepw[(z > .85) & (y > .1)] = 4
    keepw[(y > .455) & (z > .64)] = 3
    keepw[y < -.5] = 1.8
    levels, _ = thin(V, F, mirror, keepw, W, LEVELS)
    own = mirror == np.arange(len(V))
    used = [np.unique(a) for a in levels]
    left = [set(u[own[u] | (V[u, 0] > 0)]) for u in used]
    order = sorted(left[2]) + sorted(left[1] - left[2]) + sorted(left[0] - left[1])
    slot = np.full(len(V), -1)
    slot[order] = np.arange(len(order))
    sheets = []
    for a in levels:
        a = a[~own[a].all(1)]  # folded flat in the middle: two that cancel
        half = a[(slot[a] >= 0).all(1)]
        assert len(half) * 2 == len(a)
        sheets.append(slot[half])
    H = np.array(order)
    say("vertices", [len(u) for u in used], "triangles", [len(a) for a in levels])

    out = bytearray(b"HRS1")
    put = lambda fmt, *a: out.extend(struct.pack("<" + fmt, *a))
    put("4H", len(left[2]), len(left[1]), len(left[0]), nb)
    put("3H", *[len(s) for s in sheets])
    for n, p, j in zip(names, parent, J):
        out.extend(n.encode().ljust(12, b"\0"))
        put("h3f", p, *j)
    p = V[H]
    lo, hi = p.min(0), p.max(0)
    put("6f", *lo, *hi)
    out.extend(np.round((p - lo) / (hi - lo) * 65535).astype("<u2").tobytes())
    out.extend(own[H].astype(np.uint8).tobytes())
    top = np.argsort(-W[H], 1)[:, :4]
    q = np.round(np.take_along_axis(W[H], top, 1) * 255).astype(int)
    q[:, 0] += 255 - q.sum(1)
    out.extend(top.astype(np.uint8).tobytes())
    out.extend(q.astype(np.uint8).tobytes())
    for s in sheets:
        out.extend(s.astype("<u2").tobytes())
    for a, b in (STRIDE, JUMP):
        turn = Rotation.from_matrix(Rs[a:b + 1].reshape(-1, 3, 3)).as_quat()
        put("H", b + 1 - a)
        out.extend((ts[a:b + 1] * size).astype("<f4").tobytes())
        out.extend(np.round(turn * 32767).astype("<i2").tobytes())
    open(sys.argv[2], "wb").write(out)
    say("bytes", len(out))


START = time.time()
if __name__ == "__main__":
    main()
