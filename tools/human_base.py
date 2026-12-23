#!/usr/bin/env python3
"""Packs a parametric human (template, identity modes, skin weights) into the
compact base the body module builds people from.

    python3 tools/human_base.py weights.npz src/body/human.bin

Needs numpy. What it does:
  * keeps the skin and the outside of the eyes, drops teeth, tongue and sockets;
  * makes the shape and its modes symmetrical and stores the left half (+X);
  * finds the modes of the symmetrical body again and keeps as many as the
    error allows;
  * stores the change of a bone's length as one number per vertex: how much of
    the bone lies before it;
  * thins the mesh by collapsing edges onto vertices that stay, in mirrored
    pairs, so each level uses the first vertices of the one above it;
  * lays tape measures round the body as points on edges of the mesh.
"""
import heapq
import struct
import sys

import numpy as np

LEVELS = (9000, 3000, 800)
BODY_P95, FACE_P95 = .003, .001
FLIP = np.array([-1.0, 1, 1])
BONES = ["spine", "spine2", "chest", "neck", "head", "clavicle", "upperarm", "forearm", "hand", "thigh", "shin", "foot", "toe"]
PLAIN = {"hips": "pelvis", "spine_1": "spine", "spine_2": "spine2", "spine_3": "chest", "neck": "neck", "head": "head"}
SIDED = {"eye": "eye", "shoulder": "clavicle", "arm": "upperarm", "elbow": "forearm", "hand": "hand", "leg": "thigh", "knee": "shin",
         "foot": "foot", "toe_base": "toe"}


def rename(n):
    if n in PLAIN:
        return PLAIN[n]
    side, rest = n.split("_", 1)
    tail = "_l" if side == "left" else "_r"
    if "_twist_" in rest:
        limb, k = rest.split("_twist_")
        return SIDED[limb] + "_twist" + k + tail
    if rest.startswith("hand_"):
        return rest[5:].replace("_", "") + tail
    return SIDED[rest] + tail


def thin(pos, tris, mirror, weight, extra, goals):
    """Collapses edges onto kept vertices, a mirrored pair at a time. Returns
    the triangles at each goal and the order in which vertices went."""
    n = len(pos)
    P = [tuple(map(float, p)) for p in pos]
    mid = mirror == np.arange(n)
    side = np.where(mid, 0, np.sign(pos[:, 0])).astype(int)
    ring = [set() for _ in range(n)]
    face = {}
    for f, t in enumerate(tris):
        t = tuple(int(i) for i in t)
        face[f] = t
        for i in t:
            ring[i].add(f)
    p = pos[tris]
    nrm = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    area = np.linalg.norm(nrm, axis=1)
    nrm /= np.maximum(area, 1e-15)[:, None]
    q = np.zeros((n, 4, 4))
    plane = np.concatenate([nrm, -(nrm * p[:, 0]).sum(1)[:, None]], 1)
    k = plane[:, :, None] * plane[:, None, :] * (area / 2)[:, None, None]
    for c in range(3):
        np.add.at(q, tris[:, c], k)
    # Open edges are held by planes that stand on them.
    edges = {}
    for f, t in face.items():
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            edges.setdefault((min(a, b), max(a, b)), []).append(f)
    rim = np.zeros(n, bool)
    for (a, b), fs in edges.items():
        if len(fs) == 1:
            rim[a] = rim[b] = True
            e = pos[b] - pos[a]
            m = np.cross(e, nrm[fs[0]])
            m /= max(np.linalg.norm(m), 1e-12)
            h = np.append(m, -m @ pos[a])
            h = np.outer(h, h) * (e @ e) * 20
            q[a] += h
            q[b] += h
    Q = [a.reshape(-1).tolist() for a in q]
    W = weight.tolist()
    ex = extra
    gone = [False] * n
    stamp = [0] * n

    def around(v):
        s = set()
        for f in ring[v]:
            s.update(face[f])
        s.discard(v)
        return s

    def cost(u, v):
        x, y, z = P[v]
        a = Q[u]
        e = (a[0] * x * x + 2 * a[1] * x * y + 2 * a[2] * x * z + 2 * a[3] * x + a[5] * y * y + 2 * a[6] * y * z + 2 * a[7] * y +
             a[10] * z * z + 2 * a[11] * z + a[15])
        d = (P[u][0] - x) ** 2 + (P[u][1] - y) ** 2 + (P[u][2] - z) ** 2
        w = ex[u] - ex[v]
        return max(e, 0) * W[u] + d * d * .02 * W[u] + float(w @ w) * d * 2e-3 * W[u]

    def allowed(u, v):
        if mirror[u] == v:
            return False
        if side[u] == 0:
            return side[v] == 0
        if side[v] not in (0, side[u]):
            return False
        return not (rim[u] and not rim[v])

    heap = []

    def push(u):
        if gone[u] or side[u] < 0:
            return
        best = None
        for v in around(u):
            if allowed(u, v):
                c = cost(u, v)
                if best is None or c < best[0]:
                    best = (c, v)
        if best:
            heapq.heappush(heap, (best[0], u, best[1], stamp[u]))

    def fits(u, v):
        shared = around(u) & around(v)
        both = [f for f in ring[u] if v in face[f]]
        if len(shared) != len(both) or not both:
            return False
        pv = P[v]
        for f in ring[u]:
            t = face[f]
            if v in t:
                continue
            a, b, c = (P[i] for i in t)
            x, y, z = (pv if i == u else P[i] for i in t)

            def n3(a, b, c):
                e = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
                g = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
                return (e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0])

            s, r = n3(a, b, c), n3(x, y, z)
            ls, lr = sum(i * i for i in s) ** .5, sum(i * i for i in r) ** .5
            if lr < 1e-9 or sum(i * j for i, j in zip(s, r)) < .3 * ls * lr:
                return False
            # No slivers.
            longest = max(sum((i - j) ** 2 for i, j in zip(g, h)) for g, h in ((x, y), (y, z), (z, x)))
            if lr / longest < .06:
                return False
        return True

    def collapse(u, v):
        for f in list(ring[u]):
            t = face[f]
            if v in t:
                for i in t:
                    ring[i].discard(f)
                del face[f]
            else:
                face[f] = tuple(v if i == u else i for i in t)
                ring[v].add(f)
        ring[u].clear()
        gone[u] = True
        Q[v] = [a + b for a, b in zip(Q[u], Q[v])]
        W[v] = max(W[v], W[u] * .5)

    alive = sum(1 for v in range(n) if ring[v])
    for v in range(n):
        if ring[v]:
            push(v)
    out, order = [], []
    for goal in goals:
        while alive > goal and heap:
            c, u, v, s = heapq.heappop(heap)
            if gone[u] or s != stamp[u] or gone[v]:
                continue
            if not fits(u, v):
                # Try the next best neighbour once the surroundings change.
                rest = sorted((cost(u, w), w) for w in around(u) if allowed(u, w) and w != v)
                for c2, w in rest:
                    if c2 > c * 1.0001 and fits(u, w):
                        heapq.heappush(heap, (c2, u, w, stamp[u]))
                        break
                continue
            near = around(u) | {v}
            collapse(u, v)
            alive -= 1
            order.append(u)
            if side[u] != 0:
                mu, mv = int(mirror[u]), int(mirror[v])
                near |= around(mu) | {mv}
                collapse(mu, mv)
                alive -= 1
                order.append(mu)
            for w in near:
                w = w if side[w] >= 0 else int(mirror[w])
                stamp[w] += 1
                push(w)
        out.append(np.array(sorted(face.values()), dtype=np.int64))
    return out, order


def main():
    d = np.load(sys.argv[1])
    names = [str(a) for a in d["identity_names"]]
    group = {str(a): b > .5 for a, b in zip(d["vertex_group_names"], d["vertex_groups"])}
    mirror = d["mirror_indices"]
    V0 = d["template_vertex_positions"].astype(float)
    V = (V0 + V0[mirror] * FLIP) / 2
    nv = len(V)
    own = mirror == np.arange(nv)

    # Joints: the control joints that carry skin or have children, then the
    # helpers that spread a twist along a limb.
    cn = [str(a) for a in d["joint_names"]]
    rn = [str(a) for a in d["deformation_rig/joint_names"]]
    Wd = d["deformation_rig/skinning_weights"].astype(float)
    swap = lambda s: s.replace("left", "#").replace("right", "left").replace("#", "right")
    mj = [rn.index(swap(a)) for a in rn]
    Wd = (Wd + Wd[mj][:, mirror]) / 2
    cj = [cn.index(swap(a)) for a in cn]
    J = d["template_joint_positions"].astype(float)
    J = (J + J[cj] * FLIP) / 2
    par = d["joint_parent_indices"]
    joints = []  # name, parent, position, driver, fraction
    for i, a in enumerate(cn):
        if a.endswith("_4") and Wd[i].max() < 1e-3:
            continue
        joints.append([rename(a), rename(cn[par[i]]) if par[i] >= 0 else "", J[i], "", 0.0])
    rows = {j[0]: Wd[rn.index(cn[i])] for i, j in ((cn.index(a), b) for a in cn for b in joints if b[0] == rename(a))}
    helpers = []
    drv, frac = d["deformation_rig/twist_driver_indices"], d["deformation_rig/twist_fractions"]
    ctl = d["deformation_rig/control_joint_indices"]
    for i in range(len(cn), len(rn)):
        c, r = cn[ctl[i]], cn[drv[i]]
        f = float(frac[i]) - (1 if ctl[i] == drv[i] else 0)
        helpers.append([rename(rn[i]), rename(c), J[ctl[i]], rename(r), f])
        rows[rename(rn[i])] = Wd[i]
    for a in ("left_arm", "right_arm", "left_leg", "right_leg"):
        limb = rename(a)
        t = limb[:-2] + "_twist0" + limb[-2:]
        helpers.append([t, limb, J[cn.index(a)], limb, -1.0])
        rows[t], rows[limb] = rows[limb], np.zeros(nv)
    joints += helpers
    index = {j[0]: i for i, j in enumerate(joints)}
    W = np.stack([rows[j[0]] for j in joints])

    # Modes: symmetrical, found again, as many as the error asks for.
    B = d["vertex_identity_basis"].astype(float)
    keep = group["skin"] & ~group["eye_sockets"] & ~group["mouth_sock"] | group["eye_exteriors"]
    keep = keep & keep[mirror]
    T = d["triangles"].astype(int)
    T = T[keep[T].all(1)]
    area = np.zeros(nv)
    p = V[T]
    a = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) / 6
    for c in range(3):
        np.add.at(area, T[:, c], a)

    def modes(prefix, where, goal):
        k = [i for i, a in enumerate(names) if a.startswith(prefix)]
        b = (B[k] + B[k][:, mirror] * FLIP) / 2
        r = np.sqrt(area)[None, :, None]
        u, s, vt = np.linalg.svd((b * r).reshape(len(k), -1), full_matrices=False)
        full = np.einsum("ij,jvc->ivc", u.T, b)
        full *= np.where(full[:, area > 0].sum((1, 2)) < 0, -1, 1)[:, None, None]
        for n in range(1, len(k) + 1):
            left = np.sqrt((full[n:] ** 2).sum((0, 2)))[where]
            if np.percentile(left, 95) <= goal:
                break
        print(prefix, "modes", n, "of", len(k), "p95 left mm %.2f" % (np.percentile(left, 95) * 1000))
        return full[:n], full

    skin = keep & group["skin"]
    body, body_all = modes("body_", skin, BODY_P95 * .93)
    face, face_all = modes("face_", skin & group["hockey_mask"], FACE_P95 * .93)
    hand, _ = modes("hand_", skin & group["left_hand"], .0008)

    # How much of each bone lies before a vertex; the left side's bones only.
    along = np.zeros((len(BONES), nv))
    for i, b in enumerate(BONES):
        full = next(a for a in cn if rename(a) in (b, b + "_l"))
        k = names.index("skel_" + full)
        c = cn.index(full)
        L = d["template_joint_positions"][c] - d["template_joint_positions"][par[c]]
        plant = d["joint_identity_basis"][k][0]
        along[i] = np.clip(((B[k] - plant) @ L) / (L @ L), 0, 1)
        if b in PLAIN.values():
            along[i] = (along[i] + along[i][mirror]) / 2

    # Thinning. Faces, hands and eyes keep more.
    weight = np.ones(nv)
    weight[group["head"]] = 3
    weight[group["hockey_mask"]] = 14
    for g in ("nose_region", "upper_lip_region", "lower_lip_region", "left_orbital_region", "right_orbital_region"):
        weight[group[g]] = 40
    weight[group["ears"]] = 6
    weight[group["left_hand"] | group["right_hand"]] = 5
    weight[group["eyes"]] = 60
    levels, _ = thin(V, T, mirror, weight, W.T, LEVELS)
    used = [np.unique(t) for t in levels]
    left = [set(u[(own[u]) | (V[u, 0] > 0)]) for u in used]
    order = sorted(left[2]) + sorted(left[1] - left[2]) + sorted(left[0] - left[1])
    at = {v: i for i, v in enumerate(order)}
    H = np.array(order)
    counts = [len(left[2]), len(left[1]), len(left[0])]
    print("vertices", [len(u) for u in used], "triangles", [len(t) for t in levels])
    sheets = []
    for t in levels:
        t = t[[all(int(i) in at for i in f) for f in t]]
        sheets.append(np.array([[at[int(i)] for i in f] for f in t], dtype=np.uint16))
        assert len(t) * 2 == len(levels[len(sheets) - 1])

    # Tape measures on the finest level.
    fine = sheets[0].astype(int)
    P = V[H]
    arm = sum(W[i][H] for i, j in enumerate(joints) if j[0].endswith(("_l", "_r")) and j[0].startswith(("upperarm", "forearm", "hand", "thumb", "index", "middle", "ring", "pinky")))
    leg = sum(W[i][H] for i, j in enumerate(joints) if j[0].startswith(("thigh", "shin", "foot", "toe")))
    eye = group["eyes"][H]
    jp = {j[0]: j[2] for j in joints}

    def tape(origin, normal, ok):
        """Points where a plane cuts the left half, as (a, b, t) on edges."""
        s = (P - origin) @ normal
        pts = {}
        for f in fine:
            if not ok[f].all():
                continue
            for a, b in ((f[0], f[1]), (f[1], f[2]), (f[2], f[0])):
                a, b = min(a, b), max(a, b)
                if (s[a] < 0) != (s[b] < 0):
                    pts[(a, b)] = s[a] / (s[a] - s[b])
        return [(a, b, t) for (a, b), t in pts.items()]

    up = np.array([0, 1.0, 0])

    def limb(a, b, t):
        o = jp[a] + (jp[b] - jp[a]) * t
        n = jp[b] - jp[a]
        return o, n / np.linalg.norm(n)

    trunk = (arm < .5) & ~eye
    legs = (leg > .3) & (P[:, 0] > .0)
    arms = arm > .5
    tapes = [
        ("neck", tape(jp["neck"] + (jp["head"] - jp["neck"]) * .45, (jp["head"] - jp["neck"]) / np.linalg.norm(jp["head"] - jp["neck"]), trunk), 1),
        ("chest", tape(np.array([0, 1.262, 0]), up, trunk), 1),
        ("under", tape(np.array([0, 1.195, 0]), up, trunk), 1),
        ("waist", tape(np.array([0, 1.055, 0]), up, trunk), 1),
        ("hip", tape(np.array([0, .885, 0]), up, trunk), 1),
        ("head", tape(np.array([0, 1.648, .0]), np.array([0, .985, -.17]), trunk), 1),
        ("thigh", tape(*limb("thigh_l", "shin_l", .22), legs), 0),
        ("knee", tape(*limb("thigh_l", "shin_l", .97), legs), 0),
        ("calf", tape(*limb("shin_l", "foot_l", .30), legs), 0),
        ("ankle", tape(*limb("shin_l", "foot_l", .84), legs), 0),
        ("arm", tape(*limb("upperarm_l", "forearm_l", .52), arms), 0),
        ("forearm", tape(*limb("forearm_l", "hand_l", .22), arms), 0),
        ("wrist", tape(*limb("forearm_l", "hand_l", .93), arms), 0),
    ]
    for n, pts, half in tapes:
        q = np.array([P[a] * (1 - t) + P[b] * t for a, b, t in pts])
        print("  tape %-8s %3d points" % (n, len(q)), "extent cm", np.round(np.ptp(q, axis=0) * 100, 1))

    # Skeleton prior: how the bones' lengths vary together.
    M = d["skeletal_pca_mapping"]
    sk = [a[5:] for a in names if a.startswith("skel_")]
    pick = np.zeros((len(BONES), len(sk)))
    for i, b in enumerate(BONES):
        hit = [k for k, a in enumerate(sk) if rename(a) in (b, b + "_l", b + "_r")]
        pick[i, hit] = 1 / len(hit)
    C = pick @ (M.T @ M) @ pick.T
    prior = np.linalg.cholesky(C + np.eye(len(BONES)) * 1e-8)

    # Regions that are painted: 1 eye, 2 lip, 4 brow zone, 8 ear.
    paint = group["eyes"] * 1 + (group["upper_lip"] | group["lower_lip"]) * 2 + (group["left_brow_region"]) * 4 + group["ears"] * 8

    out = bytearray(b"HUM1")
    put = lambda fmt, *a: out.extend(struct.pack("<" + fmt, *a))
    put("8H", *counts, len(joints), len(BONES), len(body), len(face), len(hand))
    put("4H", len(tapes), *[len(s) for s in sheets])
    for n, parent, pos, driver, f in joints:
        out.extend(n.encode().ljust(20, b"\0"))
        put("hh3ff", index.get(parent, -1), index.get(driver, -1), *pos, f)
    for i, b in enumerate(BONES):
        put("H", index.get(b, index.get(b + "_l")))
    out.extend(prior.astype("<f4").tobytes())
    lo, hi = P.min(0), P.max(0)
    put("6f", *lo, *hi)
    out.extend(np.round((P - lo) / (hi - lo) * 65535).astype("<u2").tobytes())
    out.extend((own[H].astype(np.uint8) * 128 | paint[H].astype(np.uint8)).tobytes())
    w = W[:, H].T
    top = np.argsort(-w, 1)[:, :4]
    tw = np.take_along_axis(w, top, 1)
    tw /= tw.sum(1, keepdims=True)
    q8 = np.round(tw * 255).astype(int)
    q8[:, 0] += 255 - q8.sum(1)
    out.extend(top.astype(np.uint8).tobytes())
    out.extend(q8.astype(np.uint8).tobytes())
    out.extend(np.round(along[:, H] * 255).astype(np.uint8).tobytes())

    def store(b, ids):
        s = np.abs(b[:, ids]).max((1, 2)) / 127
        out.extend(s.astype("<f4").tobytes())
        q = np.round(b[:, ids] / s[:, None, None]).astype(np.int8)
        out.extend(q.tobytes())
        return q * s[:, None, None]

    back = store(body, H)
    err = np.sqrt((((back - body[:, H]) ** 2).sum((0, 2))) + (body_all[len(body):][:, H] ** 2).sum((0, 2)))
    print("body error mm p95 %.2f max %.2f" % (np.percentile(err, 95) * 1000, err.max() * 1000))
    # Face and hand modes only where they act.
    for b, all_, zone, tell in ((face, face_all, None, "face"), (hand, hand, None, "hand")):
        reach = np.sqrt((b[:, H] ** 2).sum((0, 2)))
        ids = np.nonzero(reach > 1e-4)[0]
        put("H", len(ids))
        out.extend(ids.astype("<u2").tobytes())
        back = store(b, H[ids])
        err = np.sqrt(((back - b[:, H[ids]]) ** 2).sum((0, 2)) + (all_[len(b):][:, H[ids]] ** 2).sum((0, 2)))
        f = group["hockey_mask"][H[ids]] if tell == "face" else np.ones(len(ids), bool)
        print(tell, "vertices", len(ids), "error mm p95 %.2f max %.2f" % (np.percentile(err[f], 95) * 1000, err[f].max() * 1000))
    for s in sheets:
        out.extend(s.astype("<u2").tobytes())
    for n, pts, half in tapes:
        out.extend(n.encode().ljust(8, b"\0"))
        put("HH", len(pts), half)
        for a, b, t in pts:
            put("HHf", a, b, t)
    open(sys.argv[2], "wb").write(out)
    print("bytes", len(out))



if __name__ == "__main__":
    main()
