#!/usr/bin/env python3
"""Takes the gaits and falls of the people engine for the soldiers of the demo.

For so many moments of each clip: how far every bone has turned from its rest,
as seen from the ground, the height of the hips, and the way the arms point.

    python3 tools/bake-motion.py       needs numpy
"""
import json, struct, sys, tempfile
from pathlib import Path

import numpy as np

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2] / "bindings/python"))
from tessera import Tessera  # noqa: E402

MAN = dict(sex=0, age=28, height=1.78, weight=.62, muscle=.6, hat=0, pack=0, boots=1, laced=1, sleeve_width=.55, soiled=0, hair=0)
TURNS = {"pelvis": "pelvis", "lumbar": "spine2", "chest": "chest", "neck": "neck", "head": "head"}
for s, e in (("L", "_r"), ("R", "_l")):  # the engine has its right at -x
    TURNS.update({k + s: k + e for k in ("thigh", "shin", "foot")})
    TURNS[s + "sole2"] = "toe" + e
CLIPS = {"run": 24, "run3": 24, "walk": 24, "lie": 1, "sit": 1, "roll_left": 19, "roll_right": 19, "roll_ahead": 19}
ONCE = ("roll_left", "roll_right", "roll_ahead")  # gone through from start to end, and where the hips go


def quat(m):
    w = np.sqrt(max(0, 1 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    if w > .05:
        q = [(m[2, 1] - m[1, 2]) / 4 / w, (m[0, 2] - m[2, 0]) / 4 / w, (m[1, 0] - m[0, 1]) / 4 / w, w]
    else:
        v, u = np.linalg.eigh((m + m.T) / 2)
        q = [*u[:, -1], w]
    return np.array(q) / np.linalg.norm(q)


def turn(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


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
    return np.frombuffer(raw, "<f4", a["count"] * k, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, k).astype("f8")


skin, nodes = g["skins"][0], g["nodes"]
name = {j: nodes[j]["name"].split("_", 1)[1] for j in skin["joints"]}
rest = {name[j]: np.linalg.inv(m.reshape(4, 4).T) for j, m in zip(skin["joints"], get(skin["inverseBindMatrices"]))}
parent = {c: i for i, k in enumerate(nodes) for c in k.get("children", [])}


def pose(tracks, at):
    done = {}

    def world(i):
        if i in done: return done[i]
        k = nodes[i]
        v = {"translation": k.get("translation", [0, 0, 0]), "rotation": k.get("rotation", [0, 0, 0, 1]), "scale": k.get("scale", [1, 1, 1])}
        for path, (ts, vs) in tracks.get(i, {}).items():
            j = int(np.clip(np.searchsorted(ts, at) - 1, 0, max(0, len(ts) - 2)))
            f = 0 if len(ts) < 2 else np.clip((at - ts[j]) / (ts[j + 1] - ts[j]), 0, 1)
            a, c = vs[j], vs[min(j + 1, len(vs) - 1)]
            if path == "rotation" and a @ c < 0: c = -c
            v[path] = a * (1 - f) + c * f
        m = np.eye(4)
        q = np.array(v["rotation"], float)
        m[:3, :3] = turn(q / np.linalg.norm(q)) * np.array(v["scale"])
        m[:3, 3] = v["translation"]
        done[i] = world(parent[i]) @ m if i in parent else m
        return done[i]

    return {name[j]: world(j) for j in skin["joints"]}


out = {}
for a in g["animations"]:
    short = a["name"].split("_", 1)[-1]
    if short not in CLIPS or short in out: continue
    tracks = {}
    for c in a["channels"]:
        s = a["samplers"][c["sampler"]]
        if c["target"]["path"] != "weights":
            tracks.setdefault(c["target"]["node"], {})[c["target"]["path"]] = (get(s["input"])[:, 0], get(s["output"]))
    long_ = max(t[0][-1] for k in tracks.values() for t in k.values())
    count, frames, feet = CLIPS[short], [], []
    for i in range(count):
        m = pose(tracks, long_ * i / (count - 1 if short in ONCE else count))
        f = {"y": round(float(m["pelvis"][1, 3] / rest["pelvis"][1, 3]), 4), "turn": {}, "arm": {}}
        if short in ONCE: f["at"] = [round(float(m["pelvis"][k, 3] - rest["pelvis"][k, 3]), 3) for k in (0, 2)]
        for k, e in TURNS.items():
            r = m[e][:3, :3] @ np.linalg.inv(rest[e][:3, :3])
            f["turn"][k] = [round(float(v), 4) for v in quat(r)]
        for s, e in (("L", "_r"), ("R", "_l")):
            p = [m[k + e][:3, 3] for k in ("upperarm", "forearm", "hand")]
            f["arm"][s] = [[round(float(v), 3) for v in (q - o) / np.linalg.norm(q - o)] for o, q in zip(p, p[1:])]
        frames.append(f)
        feet.append([m["foot" + e][:3, 3] - m["pelvis"][:3, 3] * [1, 0, 1] for e in ("_l", "_r")])
    feet = np.array(feet)
    out[short] = {"seconds": round(float(long_), 4), "frames": frames}
    if count > 1 and short not in ONCE:
        # The pace the feet were made for: how fast they go back while they bear.
        go = (np.roll(feet, -1, 0) - np.roll(feet, 1, 0)) / (2 * long_ / count)
        low = feet[..., 1] < feet[..., 1].min() + .02
        out[short]["lands"] = int(np.argmax(low[:, 1] & ~np.roll(low[:, 1], 1)))
        out[short]["pace"] = round(float(-np.median(go[..., 2][low])), 3)
    print(short, out[short]["seconds"], out[short].get("pace"), "hips", [f["y"] for f in frames][:6])
(here.parent / "data/motion.json").write_text(json.dumps(out, separators=(",", ":")))
print(round((here.parent / "data/motion.json").stat().st_size / 1e3), "kB")
