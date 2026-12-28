#!/usr/bin/env python3
"""Compare the native, retargeted and foot-planted Walk or Trot on one horse export."""

import argparse
import copy
import json
import struct
import subprocess
from pathlib import Path

import numpy as np
from scipy.interpolate import CubicSpline
from scipy.ndimage import gaussian_filter1d
from scipy.spatial.transform import Rotation, Slerp


SAMPLES = 120
NATIVE_STRIDE_M = 0.97 * 1.6
CONTACT_M = 0.006
SAMPLE_NAME = "horse_walk_retarget_sample"
PLANTED_NAME = "horse_walk_retarget_planted"
DIAGONAL_NAME = "horse_trot_retarget_diagonal"
PELVIS_NAME = "horse_trot_retarget_pelvis_phase"
FEET = ("hooff_l", "hooff_r", "hoofh_l", "hoofh_r")
KNEE_RANGE_DEG = (2., 52.)

# Touchdown phase and support duration, sampled from each authored clip's
# low, backwards-moving portions. Do not replace them with native timing.
GAITS = {
	"walk": (NATIVE_STRIDE_M, {
		"hooff_l": (.98, .47), "hooff_r": (.56, .38),
		"hoofh_l": (.81, .38), "hoofh_r": (.23, .52),
	}),
	"trot": (1.52 * 1.6, {
		"hooff_l": (.59, .30), "hooff_r": (.055, .31),
		"hoofh_l": (.49, .29), "hoofh_r": (.062, .28),
	}),
}
# Equal half-cycle spacing, with the first beat anchored near the source's
# right fore touchdown. Both feet in a diagonal share one support window.
DIAGONAL_WINDOWS = {
	"hooff_l": (.555, .36), "hooff_r": (.055, .36),
	"hoofh_l": (.055, .36), "hoofh_r": (.555, .36),
}
MAX_SLIP_MM = 20
MAX_PENETRATION_MM = 20

# The input has meshopt-compressed animation buffers. Use an already installed
# decoder for this file, without adding a decoder to the engine or repository.
DECODE = """
const fs = require('node:fs');
const { pathToFileURL } = require('node:url');
(async () => {
	const module = await import(pathToFileURL(process.argv[1]).href);
	const decoder = module.MeshoptDecoder ?? module.default;
	const file = fs.readFileSync(process.argv[2]);
	const size = file.readUInt32LE(12);
	const doc = JSON.parse(file.subarray(20, 20 + size));
	const data = Buffer.alloc(doc.buffers[1].byteLength);
	await decoder.ready;
	for (const v of doc.bufferViews) {
		const e = v.extensions.EXT_meshopt_compression;
		const at = 28 + size + e.byteOffset;
		decoder.decodeGltfBuffer(data.subarray(v.byteOffset, v.byteOffset + v.byteLength),
			e.count, e.byteStride, file.subarray(at, at + e.byteLength), e.mode, e.filter);
	}
	process.stdout.write(data);
})().catch(e => { console.error(e); process.exitCode = 1; });
"""


class SampleFile:
	def __init__(self, path, decoder=None):
		raw = path.read_bytes()
		magic, version, size, n, kind = struct.unpack_from("<4sIII4s", raw)
		if (magic, version, size, kind) != (b"glTF", 2, len(raw), b"JSON"):
			raise ValueError("expected a binary glTF 2 file")
		self.doc = json.loads(raw[20:20 + n])
		self.blob = bytearray(raw[28 + n:])
		self.decoded = None
		if decoder is not None:
			self.decoded = subprocess.check_output(
				["node", "-e", DECODE, str(decoder.resolve()), str(path.resolve())]
			)

	def array(self, i):
		a = self.doc["accessors"][i]
		v = self.doc["bufferViews"][a["bufferView"]]
		types = {5122: "<i2", 5123: "<u2", 5126: "<f4"}
		widths = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}
		blob = self.decoded if v["buffer"] == 1 else self.blob
		at = v.get("byteOffset", 0) + a.get("byteOffset", 0)
		x = np.frombuffer(blob, types[a["componentType"]], a["count"] * widths[a["type"]], at)
		x = x.reshape(a["count"], widths[a["type"]])
		if a.get("normalized", False):
			return np.maximum(-1, x / 32767)
		return x

	def add_array(self, data, kind):
		data = np.asarray(data, dtype="<f4")
		views = self.doc["bufferViews"]
		acc   = self.doc["accessors"]
		raw   = data.tobytes()
		views.append({"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(raw)})
		self.blob.extend(raw)
		a = {"bufferView": len(views) - 1, "type": kind, "componentType": 5126, "count": len(data)}
		if kind == "SCALAR":
			a.update(min=[float(data[0])], max=[float(data[-1])])
		acc.append(a)
		return len(acc) - 1

	def write(self, path):
		self.doc["buffers"][0]["byteLength"] = len(self.blob)
		body = json.dumps(self.doc, separators=(",", ":"), allow_nan=False).encode()
		body += b" " * (-len(body) % 4)
		head = struct.pack("<4sIII4s", b"glTF", 2, 28 + len(body) + len(self.blob), len(body), b"JSON")
		path.write_bytes(head + body + struct.pack("<I4s", len(self.blob), b"BIN\0") + self.blob)


def tracks(file, name):
	anim = next(a for a in file.doc["animations"] if a["name"] == name)
	out  = {}
	for c in anim["channels"]:
		s = anim["samplers"][c["sampler"]]
		times = file.array(s["input"]).ravel()
		data  = file.array(s["output"])
		mode  = s.get("interpolation", "LINEAR")
		# Constant scale tracks are identical under STEP and LINEAR. Refuse
		# other modes rather than changing how varying channels are sampled.
		if mode != "LINEAR" and not (mode == "STEP" and np.all(data == data[0])):
			raise ValueError("unexpected interpolation in horse sample")
		out[c["target"]["node"], c["target"]["path"]] = times, data
	return out


def sample(nodes, track, times):
	translation, rotation, scale = [], [], []
	for i, n in enumerate(nodes):
		for out, key, default in (
			(translation, "translation", [0, 0, 0]),
			(rotation, "rotation", [0, 0, 0, 1]),
			(scale, "scale", [1, 1, 1]),
		):
			if (i, key) not in track:
				out.append(np.broadcast_to(np.asarray(n.get(key, default), dtype=float), (len(times), len(default))))
				continue
			t, v = track[i, key]
			clipped = np.clip(times, t[0], t[-1])
			if len(t) == 1:
				out.append(np.broadcast_to(v[0], (len(times), len(v[0]))))
			elif key == "rotation":
				out.append(Slerp(t, Rotation.from_quat(v))(clipped).as_quat())
			else:
				out.append(np.stack([np.interp(clipped, t, col) for col in v.T], axis=1))
	return np.stack(translation), np.stack(rotation), np.stack(scale)


def world(nodes, local):
	t, q, s = local
	parent  = {c: i for i, n in enumerate(nodes) for c in n.get("children", [])}
	rot     = Rotation.from_quat(q.reshape(-1, 4)).as_matrix().reshape(q.shape[:2] + (3, 3))
	pos = np.empty_like(t)
	axes = np.empty_like(rot)
	linear = np.empty_like(rot)
	done = set()

	def place(i):
		if i in done:
			return
		p = parent.get(i)
		m = rot[i] * s[i, :, None, :]
		if p is None:
			pos[i], axes[i], linear[i] = t[i], rot[i], m
		else:
			place(p)
			pos[i]    = pos[p] + (linear[p] @ t[i, :, :, None])[..., 0]
			axes[i]   = axes[p] @ rot[i]
			linear[i] = linear[p] @ m
		done.add(i)

	for i in range(len(nodes)):
		place(i)
	return pos, axes, linear


def transfer(source, target, joints, duration, source_clip="Walk"):
	src = source.doc["nodes"]
	dst = target.doc["nodes"]
	by_name = {n["name"]: i for i, n in enumerate(src)}
	match = {
		"pelvis": "hips", "spine": "spine_2", "chest": "spine_4",
		"neck": "spine_5", "neck2": "spine_6", "head": "head",
		"tail1": "tail_1", "tail2": "tail_2", "tail3": "tail_3",
	}
	for side in ("_l", "_r"):
		match.update({
			a + side: b + side for a, b in (
				("ear", "ear_1"), ("scapula", "front_scapula"),
				("upperarm", "front_humerus"), ("forearm", "front_leg_upper"),
				("cannonf", "front_leg_lower"), ("pasternf", "front_leg_ankle"),
				("hooff", "front_leg_foot"), ("thigh", "back_leg_upper"),
				("gaskin", "back_leg_lower"), ("cannonh", "back_leg_ankle"),
				("pasternh", "back_leg_foot"), ("hoofh", "back_leg_toe"),
			)
		})
	rest_p, rest_r, _ = world(src, sample(src, {}, np.zeros(1)))
	times = np.linspace(0, duration, SAMPLES + 1)
	pos, rot, _ = world(src, sample(src, tracks(source, source_clip), times))
	target_t, _, _ = sample(dst, {}, times)
	# Express each animated source axis in its own bind frame, in world space.
	# The target's rest joint axes are identity; recover its local rotations
	# against the already mapped target parent, without changing bone lengths.
	parent = {c: i for i, n in enumerate(dst) for c in n.get("children", [])}
	basis = {}
	turn = []
	for j in joints:
		i = by_name[match[dst[j]["name"].split("_", 1)[1]]]
		r = rot[i] @ rest_r[i, 0].T
		basis[j] = r
		p = basis.get(parent[j])
		local = r if p is None else np.swapaxes(p, 1, 2) @ r
		turn.append(Rotation.from_matrix(local))
	scale = target_t[joints[0], 0, 1] / rest_p[by_name["hips"], 0, 1]
	root = pos[by_name["hips"]] * scale
	root -= root[:-1].mean(axis=0)
	end_deg = max(np.degrees((r[0].inv() * r[-1]).magnitude()) for r in turn)
	end_mm  = np.linalg.norm(root[-1] - root[0]) * 1000
	if end_deg > 30 or end_mm > 10:
		raise ValueError(f"source is not a closed horse cycle: {end_deg:.2f}° / {end_mm:.1f} mm")

	# Distribute the authored end mismatch over the cycle instead of snapping
	# the last frame or hiding it in the viewer's playback settings.
	phase = times / duration
	blend = phase * phase * (3 - 2 * phase)
	root += blend[:, None] * (root[0] - root[-1])
	rotations = []
	for r in turn:
		correction = (r[0] * r[-1].inv()).as_rotvec()
		q = (Rotation.from_rotvec(blend[:, None] * correction) * r).as_quat()
		for f in range(1, len(q)):
			if np.dot(q[f - 1], q[f]) < 0:
				q[f] *= -1
		q[-1] = q[0] if np.dot(q[-2], q[0]) >= 0 else -q[0]
		rotations.append(q)
	root[-1] = root[0]
	return times, rotations, root + target_t[joints[0]], end_deg, end_mm


def hoof_vertices(points):
	toes = {}
	for foot in FEET:
		left = foot.endswith("_l")
		fore = foot.startswith("hooff")
		p = np.flatnonzero(
			(points[:, 1] < .004) & ((points[:, 0] > 0) == left) & ((points[:, 2] > 0) == fore)
		)
		if len(p) < 3:
			raise ValueError(f"expected three low hoof vertices on {foot}")
		toes[foot] = p[np.argsort(points[p, 2])[-3:]]
	return toes


def smooth01(x):
	x = np.clip(x, 0, 1)
	return x * x * (3 - 2 * x)


def knee_angle(upper, lower):
	# Flexion about X in the sagittal plane, measured at the cannon.
	return np.arctan2(np.cross(upper, lower)[..., 0], np.sum(upper[..., 1:] * lower[..., 1:], axis=-1))


def solve_leg(start, axes, links, goal, mobile, knee=None, bend_goal=None):
	# Solve all frames in world axes. Each turn applies to the downstream
	# chain, preserving all bone lengths. For a front knee, project its pitch
	# onto the legal interval and remove that axis from blocked IK steps.
	eye    = np.eye(3)
	weight = np.asarray(mobile) ** .5
	damp   = .030 ** 2 * eye
	lo, hi = np.radians(KNEE_RANGE_DEG) if bend_goal is None else (bend_goal, bend_goal)

	def segments():
		v = (axes @ links[..., None])[..., 0]
		if knee is not None:
			bend = knee_angle(v[:, knee - 1], v[:, knee])
			fix  = np.clip(bend, lo, hi) - bend
			turn = Rotation.from_rotvec(np.outer(fix, eye[0])).as_matrix()
			axes[:, knee:] = turn[:, None] @ axes[:, knee:]
			v = (axes @ links[..., None])[..., 0]
		return v

	def update(jac, error):
		jt = np.swapaxes(jac, 1, 2)
		return jac @ np.linalg.solve(jt @ jac + damp, error[..., None])

	for _ in range(64 if knee is not None else 40):
		v = segments()
		tips  = start[:, None] + np.cumsum(v, axis=1)
		error = goal - tips[:, -1]
		if np.max(np.linalg.norm(error, axis=1)) < .00015:
			break
		arm = tips[:, -1:] - np.concatenate((start[:, None], tips[:, :-1]), axis=1)
		jac = np.cross(eye[None, None], arm[:, :, None]) * weight[None, :, :, None]
		jac = jac.reshape(len(start), -1, 3)
		dq  = update(jac, error)
		if knee is not None:
			bend = knee_angle(v[:, knee - 1], v[:, knee])
			pitch = dq[:, knee * 3, 0]
			block = ((bend < lo + .001) & (pitch < 0)) | ((bend > hi - .001) & (pitch > 0))
			if np.any(block):
				jac[block, knee * 3] = 0
				dq[block] = update(jac[block], error[block])
		move = dq.reshape(arm.shape) * weight
		size = np.linalg.norm(move, axis=-1, keepdims=True)
		move *= .18 / np.maximum(.18, size)
		for i in range(len(links)):
			turn = Rotation.from_rotvec(move[:, i]).as_matrix()
			axes[:, i:] = turn[:, None] @ axes[:, i:]
	segments()
	return axes


def leg_names(foot):
	side = foot[-2:]
	prefix = ("scapula", "upperarm", "forearm", "cannonf", "pasternf") if foot.startswith("hooff") else (
		"thigh", "gaskin", "cannonh", "pasternh"
	)
	return [name + side for name in prefix] + [foot]


def second_beat_height_offset(stage, height):
	# Lead the existing height curve into the second touchdown. Fade the
	# lead out before the seam and leave the first beat exactly as it was.
	lead = .045 * smooth01((stage - .37) / .13) * (1 - smooth01((stage - .64) / .15))
	curve = CubicSpline(np.r_[stage, 1.], np.r_[height, height[0]], bc_type="periodic")
	return np.where(lead > 0, curve(stage + lead) - height, 0.)


def planted_walk(file, joints, primitive, bind, rotations, root, gait="walk", diagonal=False, pelvis_phase=False):
	nodes  = file.doc["nodes"]
	attrs  = primitive["attributes"]
	points = file.array(attrs["POSITION"])
	ids    = file.array(attrs["JOINTS_0"])
	weight = file.array(attrs["WEIGHTS_0"])
	toes   = hoof_vertices(points)
	index  = {nodes[j]["name"].split("_", 1)[1]: i for i, j in enumerate(joints)}
	parent = {c: i for i, node in enumerate(nodes) for c in node.get("children", [])}
	stage  = np.arange(SAMPLES) / SAMPLES
	stride, windows = GAITS[gait]
	if diagonal:
		# Move each source limb's swing with its stance window. Keep the
		# original body tracks rather than rotating or copying whole poses.
		poses = list(rotations)
		time  = np.linspace(0., 1., SAMPLES + 1)
		for foot, (strike, _) in DIAGONAL_WINDOWS.items():
			phase = (stage + windows[foot][0] - strike) % 1.
			for name in leg_names(foot):
				i = index[name]
				q = Slerp(time, Rotation.from_quat(rotations[i]))(phase).as_quat()
				for f in range(1, len(q)):
					if np.dot(q[f - 1], q[f]) < 0:
						q[f] *= -1
				poses[i] = np.vstack((q, q[0]))
		rotations = poses
		windows = DIAGONAL_WINDOWS
	# A periodic filter removes source sampling corners before solving. Keep
	# copies of the untouched retarget so the before/after can be measured.
	q = np.stack([gaussian_filter1d(r[:-1], 2.1, axis=0, mode="wrap") for r in rotations])
	q /= np.linalg.norm(q, axis=2, keepdims=True)
	lower = gaussian_filter1d(root[:-1], 2.1, axis=0, mode="wrap")
	lower[:, 1] -= .045
	t, a, s = sample(nodes, {}, stage)
	t[joints[0]], a[joints] = lower, q
	pos, axes, _ = world(nodes, (t, a, s))
	height_offset = second_beat_height_offset(stage, lower[:, 1]) if pelvis_phase else None

	for foot, (strike, stance) in windows.items():
		front = foot.startswith("hooff")
		names = leg_names(foot)
		chain = [index[name] for name in names]
		sole = points[toes[foot]]
		tip  = chain[-1]
		if not np.allclose(np.sum(weight[toes[foot]] * (ids[toes[foot]] == tip), axis=1), 1):
			raise ValueError("horse sample requires rigid toe landmarks")
		offset = sole.mean(axis=0) - bind[tip]
		rigid = np.sum(weight * (ids == tip), axis=1) > .999
		heel = points[rigid & (points[:, 1] < .065)] - (bind[tip] + offset)
		start = pos[joints[chain[0]]]
		if height_offset is not None:
			# Translate the chain origin with the pelvis, not its world-space
			# toe anchors or the reference transforms used by the foot roll.
			start = start.copy()
			start[:, 1] += height_offset
		raw   = axes[joints[tip]]
		orig  = pos[joints[tip]] + (raw @ offset)
		u     = (stage - strike) % 1
		swing = np.clip((u - stance) / (1 - stance), 0, 1)
		away  = np.maximum(0, np.minimum(u - stance, 1 - u))
		free  = smooth01(away / .135)
		near  = u < stance

		# In the travelling frame, stance is a single position and swing
		# advances it by one stride. A zero endpoint slope on the step lets
		# the sole enter/exit contact without a longitudinal velocity snap.
		anchor = orig[near].mean(axis=0)
		anchor[2] += (u[near].mean() - stance / 2) * stride
		goal   = orig.copy()
		goal[:, 0] = anchor[0] + free * (orig[:, 0] - anchor[0])
		ease = .65 * smooth01(swing) + .35 * (swing ** 3 * (10 + swing * (-15 + 6 * swing)))
		goal[:, 2] = anchor[2] + stride * (stance / 2 - u + ease)
		angle = Rotation.from_matrix(raw).as_rotvec() * free[:, None]
		if not front:
			# Raise the heel about the planted toes in late support, then
			# unwind after lift-off. Keep the source swing's smaller roll.
			push  = smooth01((u - stance + .08) / .08)
			push *= 1 - smooth01((u - stance) / .10)
			angle *= .35
			angle[:, 0] += np.radians(20) * push
		flat = Rotation.from_rotvec(angle).as_matrix()
		base = float(sole.mean(axis=0)[1]) + .001
		lift = .117 if front else .104
		goal[:, 1] = base + free * lift * np.tanh(np.maximum(orig[:, 1] - base, .060) / lift)
		floor = .001 - np.min(flat[:, 1] @ heel.T, axis=1)
		# Smooth maximum: avoid a new velocity corner when the sole clears.
		diff = goal[:, 1] - floor
		goal[:, 1] = floor + .5 * (diff + np.sqrt(diff ** 2 + .003 ** 2))
		link = np.diff(bind[chain], axis=0)
		# Prefer sagittal flexion to twisting, and give the middle links
		# more freedom than the supported joint and the pastern.
		mobile = [[.28, .018, .08]] + [[1., .025, .15]] * (len(link) - 2) + [[.32, .01, .05]]
		turn = solve_leg(
			start,
			axes[np.asarray(joints)[chain[:-1]]].swapaxes(0, 1).copy(),
			link,
			goal - flat @ offset,
			mobile,
			knee=names.index("cannonf" + foot[-2:]) if front else None,
		)
		if front:
			# Smooth the solved knee over the wrap, then re-fit the toe with
			# that angle fixed. Smoothing the exported tracks directly would
			# make the planted toes slide again.
			knee = names.index("cannonf" + foot[-2:])
			v = (turn @ link[..., None])[..., 0]
			bend = knee_angle(v[:, knee - 1], v[:, knee])
			soft_bend = gaussian_filter1d(bend, 3.5, mode="wrap")
			turn = solve_leg(start, turn, link, goal - flat @ offset, mobile, knee=knee, bend_goal=soft_bend)
		above = axes[parent[joints[chain[0]]]]
		for k, j in enumerate(chain):
			w = flat if k == len(link) else turn[:, k]
			q[j] = Rotation.from_matrix(np.swapaxes(above, 1, 2) @ w).as_quat()
			above = w

	# Use the native tail curves at the same phase. They are local to each
	# joint, so the tail still follows the corrected horse's pelvis.
	native = tracks(file, "body.0_" + gait)
	for tail in ("tail1", "tail2", "tail3"):
		i = index[tail]
		t, r = native[joints[i], "rotation"]
		q[i] = Slerp(t, Rotation.from_quat(r))(stage * t[-1]).as_quat()

	out = []
	for r in q:
		r = np.vstack((r, r[0]))
		for i in range(1, len(r)):
			if np.dot(r[i], r[i - 1]) < 0:
				r[i] *= -1
		out.append(r)
	if height_offset is not None:
		lower[:, 1] += height_offset
	return out, np.vstack((lower, lower[0]))


def append_clip(target, joints, times, rotations, root, name=SAMPLE_NAME):
	inp = target.add_array(times, "SCALAR")
	a   = {"name": name, "channels": [], "samplers": []}
	for node, path, values, kind in [
		*((j, "rotation", q, "VEC4") for j, q in zip(joints, rotations)),
		(joints[0], "translation", root, "VEC3"),
	]:
		out = target.add_array(values, kind)
		a["channels"].append({"sampler": len(a["samplers"]), "target": {"node": node, "path": path}})
		a["samplers"].append({"input": inp, "output": out, "interpolation": "LINEAR"})
	target.doc["animations"].append(a)


def measure(file, name, joints, primitive, bind, frames, stride=NATIVE_STRIDE_M, timing=False):
	track    = tracks(file, name)
	duration = max(float(t[-1]) for t, _ in track.values())
	phase    = np.linspace(0, 1, frames + 1)
	pos, _, linear = world(file.doc["nodes"], sample(file.doc["nodes"], track, phase * duration))
	attrs   = primitive["attributes"]
	points  = file.array(attrs["POSITION"])
	ids     = file.array(attrs["JOINTS_0"])
	weights = file.array(attrs["WEIGHTS_0"])
	coords  = points[:, None, :] - bind[ids]
	floor   = 0.
	steps   = []
	changes = []
	last_step = first_step = None
	# Skin original vertices just as the runtime does. The displacement of all
	# vertices across the seam is measured separately from the hoof drift.
	node_ids = np.asarray(joints)[ids]
	prev = first = None
	toes = hoof_vertices(points)
	feet = {foot: [] for foot in toes}
	for f in range(len(phase)):
		skin = ((linear[node_ids, f] @ coords[..., None])[..., 0] + pos[node_ids, f])
		skin = (skin * weights[..., None]).sum(axis=1)
		floor = min(floor, float(skin[:, 1].min()))
		for foot, ids_ in toes.items():
			feet[foot].append(skin[ids_].mean(axis=0))
		if prev is None:
			first = skin
		else:
			step = skin - prev
			steps.append(float(np.linalg.norm(step, axis=1).max()))
			if last_step is None:
				first_step = step
			else:
				changes.append(float(np.linalg.norm(step - last_step, axis=1).max()))
			last_step = step
		prev = skin
	edge = float(np.linalg.norm(prev - first, axis=1).max())

	by_foot = {}
	contacts = {}
	for foot, values in feet.items():
		xyz = np.asarray(values[:-1] * 2)
		xyz[:, 2] += np.arange(frames * 2) * stride / frames
		mask = (xyz[:, 1] <= CONTACT_M) & (xyz[:, 1] >= -.02)
		worst, count = None, 0
		valid = np.zeros_like(mask)
		start = None
		for i, down in enumerate(np.r_[mask, False]):
			if down and start is None:
				start = i
			if not down and start is not None:
				if i - start >= 3:
					path = xyz[start:i, (0, 2)]
					drift = np.linalg.norm(path[:, None, :] - path[None, :, :], axis=2).max()
					worst = max(worst or 0., float(drift))
					count += i - start
					valid[start:i] = True
				start = None
		contacts[foot] = valid[:frames] | valid[frames:]
		by_foot[foot] = {
			"stance_drift_mm": None if worst is None else round(worst * 1000, 2),
			"contact_fraction": round(count / (2 * frames), 3),
		}
	metrics = {
		"duration_s": round(duration, 6), "ground_penetration_mm": round(max(0., -floor) * 1000, 2),
		"seam_gap_mm": round(edge * 1000, 3), "seam_step_mm": round(steps[-1] * 1000, 2),
		"max_step_mm": round(max(steps) * 1000, 2),
		"seam_step_change_mm": round(float(np.linalg.norm(first_step - last_step, axis=1).max()) * 1000, 2),
		"interior_step_change_p95_mm": round(float(np.percentile(changes, 95)) * 1000, 2),
		"hooves": by_foot,
	}

	if timing:
		lf, rf, lh, rh = (contacts[foot] for foot in FEET)
		metrics["support_timing_percent"] = {
			"same_side_overlap": round(float(((lf & lh) | (rf & rh)).mean() * 100), 2),
			"diagonal_overlap": round(float(((lf & rh) | (rf & lh)).mean() * 100), 2),
			"no_measured_support": round(float((~(lf | rf | lh | rh)).mean() * 100), 2),
			"touchdown_phase": {
				foot: [round(float(i) * 100 / frames, 2)
					for i in np.flatnonzero(down & ~np.roll(down, 1))]
				for foot, down in contacts.items()
			},
		}
	return metrics


def planted_landmarks(file, joints, primitive, frames, name=PLANTED_NAME):
	nodes = file.doc["nodes"]
	track = tracks(file, name)
	dur   = max(float(t[-1]) for t, _ in track.values())
	phase = np.linspace(0, 1, frames + 1)
	pos, axes, _ = world(nodes, sample(nodes, track, phase * dur))
	bind, _, _ = world(nodes, sample(nodes, {}, np.zeros(1)))
	bone = {nodes[j]["name"].split("_", 1)[1]: j for j in joints}
	points = file.array(primitive["attributes"]["POSITION"])
	toes   = hoof_vertices(points)
	out    = {}
	for side in ("_l", "_r"):
		elbow = pos[bone["forearm" + side]]
		knee  = pos[bone["cannonf" + side]]
		ankle = pos[bone["pasternf" + side]]
		bend  = np.degrees(knee_angle(knee - elbow, ankle - knee))
		foot  = "hoofh" + side
		j     = bone[foot]
		r     = axes[j]
		offset = points[toes[foot]].mean(axis=0) - bind[j, 0]
		y      = pos[j, :, 1] + r[:, 1] @ offset
		peak   = int(np.argmax(y))
		on     = (y >= -.020) & (y <= CONTACT_M)
		lift   = np.flatnonzero(on[:-1] & ~on[1:])
		out[side[1:]] = {
			"front_knee_min_deg": round(float(bend.min()), 2),
			"front_knee_max_deg": round(float(bend.max()), 2),
			"front_knee_largest_step_deg": round(float(np.abs(np.diff(bend)).max()), 2),
			"hind_toe_peak_mm": round(float(y[peak] * 1000), 2),
			"hind_toe_peak_phase_percent": round(float(phase[peak] * 100), 2),
			"hind_lift_phase_percent": [round(float(phase[i + 1] * 100), 2) for i in lift],
			"hind_hoof_forward_pitch_before_lift_deg": [
				round(float(np.degrees(np.arctan2(-r[i, 1, 2], r[i, 2, 2]))), 2) for i in lift
			],
		}
	return out


def gates(m):
	return {
		"all_hooves_contact": all(f["stance_drift_mm"] is not None for f in m["hooves"].values()),
		"stance_drift_under_20_mm": all(
			f["stance_drift_mm"] is not None and f["stance_drift_mm"] < MAX_SLIP_MM
			for f in m["hooves"].values()
		),
		"ground_penetration_under_20_mm": m["ground_penetration_mm"] < MAX_PENETRATION_MM,
		"loop_position_closed": m["seam_gap_mm"] < .1,
		"loop_step_change_within_interior_p95":
			m["seam_step_change_mm"] <= m["interior_step_change_p95_mm"],
	}


def diagonal_pairing(m):
	timing = m["support_timing_percent"]
	touch = timing["touchdown_phase"]
	gaps = {}
	for first, second in (("hooff_l", "hoofh_r"), ("hooff_r", "hoofh_l")):
		a, b = touch[first], touch[second]
		gaps[f"{first}__{second}"] = round(abs((a[0] - b[0] + 50) % 100 - 50), 2) if len(a) == len(b) == 1 else None
	return {
		"touchdown_gaps_percent": gaps,
		"both_diagonals_land_within_2_percent": all(value is not None and value <= 2 for value in gaps.values()),
		"diagonal_support_is_predominant": timing["diagonal_overlap"] >= 50 and timing["same_side_overlap"] <= 2,
	}


def second_beat_pelvis(file, name, pelvis, timing):
	t, p = tracks(file, name)[pelvis, "translation"]
	dur  = float(t[-1] - t[0])
	by_foot = timing["touchdown_phase"]
	phase = np.array([by_foot[foot][0] for foot in ("hooff_l", "hoofh_r")]) / 100
	step  = 1 / SAMPLES
	y = lambda at: np.interp(t[0] + ((at % 1) * dur), t, p[:, 1])
	at = y(phase)
	v  = (y(phase + step) - y(phase - step)) / (2 * step * dur)
	return {
		"touchdown_phase_percent": np.round(phase * 100, 2).tolist(),
		"pelvis_at_touchdown_mm": np.round(at * 1000, 2).tolist(),
		"pelvis_vertical_speed_mm_s": np.round(v * 1000, 2).tolist(),
		"descending_at_both_touchdowns": bool(np.all(v < 0)),
	}


def main():
	p = argparse.ArgumentParser(description=__doc__)
	p.add_argument("source", type=Path)
	p.add_argument("horse_export", type=Path)
	p.add_argument("output", type=Path)
	p.add_argument("--gait", choices=GAITS, default="walk")
	p.add_argument("--diagonal", action="store_true", help="also bake a separate diagonal Trot clip")
	p.add_argument("--pelvis-phase", action="store_true", help="also bake a second-beat pelvis timing study")
	p.add_argument("--decoder", required=True, type=Path, help="existing meshopt decoder module")
	args = p.parse_args()
	gait = args.gait
	if args.pelvis_phase and not args.diagonal:
		p.error("--pelvis-phase requires --diagonal")
	if args.diagonal and gait != "trot":
		p.error("--diagonal requires --gait trot")
	stride, _ = GAITS[gait]
	native_name = "body.0_" + gait
	sample_name = f"horse_{gait}_retarget_sample"
	planted_name = f"horse_{gait}_retarget_planted"
	if args.output.exists() or args.output.with_suffix(".json").exists():
		p.error("output GLB and report must not exist")
	if args.output.suffix != ".glb":
		p.error("output must end in .glb")

	source = SampleFile(args.source, args.decoder)
	target = SampleFile(args.horse_export)
	doc    = target.doc
	if len(doc["skins"]) != 1 or {sample_name, planted_name, DIAGONAL_NAME, PELVIS_NAME} & {a["name"] for a in doc["animations"]}:
		p.error("expected the untouched single-horse export")
	joints = doc["skins"][0]["joints"]
	holder = next(n for n in doc["nodes"] if n.get("skin") == 0)
	prim   = doc["meshes"][holder["mesh"]]["primitives"][0]
	bind, _, _ = world(doc["nodes"], sample(doc["nodes"], {}, np.zeros(1)))
	bind = bind[joints, 0]
	if not np.isclose(bind[0, 1], 1.328, atol=.001):
		p.error("expected the standard 1.6 m horse preset")
	duration = max(float(t[-1]) for t, _ in tracks(source, gait.title()).values())
	t, q, root, seam_deg, seam_mm = transfer(source, target, joints, duration, gait.title())
	original = copy.deepcopy(doc)
	old_blob = bytes(target.blob)
	fit_q, fit_root = planted_walk(target, joints, prim, bind, q, root, gait)
	append_clip(target, joints, t, q, root, sample_name)
	append_clip(target, joints, t, fit_q, fit_root, planted_name)
	if args.diagonal:
		dq, dr = planted_walk(target, joints, prim, bind, q, root, gait, diagonal=True)
		append_clip(target, joints, t, dq, dr, DIAGONAL_NAME)
	if args.pelvis_phase:
		pq, pr = planted_walk(target, joints, prim, bind, q, root, gait, diagonal=True, pelvis_phase=True)
		append_clip(target, joints, t, pq, pr, PELVIS_NAME)
	doc["scene"] = next(i for i, scene in enumerate(doc["scenes"]) if scene["name"] == "rigs")
	target.write(args.output)

	result = SampleFile(args.output)
	for key in ("nodes", "meshes", "skins", "scenes"):
		if result.doc[key] != original[key]:
			raise RuntimeError(f"target {key} changed")
	if result.doc["animations"][:len(original["animations"])] != original["animations"] or not result.blob.startswith(old_blob):
		raise RuntimeError("existing animation or mesh data changed")
	baseline = measure(result, native_name, joints, prim, bind, SAMPLES, stride, timing=gait == "trot")
	candidate = measure(result, sample_name, joints, prim, bind, SAMPLES, stride, timing=gait == "trot")
	planted   = measure(result, planted_name, joints, prim, bind, SAMPLES, stride, timing=gait == "trot")
	report = {
		"samples_per_cycle": SAMPLES, "comparison_stride_m": stride,
		"contact_band_mm": [-20, 6], "source_end_joint_deg": round(seam_deg, 4),
		"source_end_root_mm": round(seam_mm, 4),
		f"native_{gait}": baseline, f"retarget_{gait}": candidate,
		"native_gates": gates(baseline), "retarget_gates": gates(candidate),
		f"planted_{gait}": planted, "planted_gates": gates(planted),
		"planted_landmarks": planted_landmarks(result, joints, prim, SAMPLES, planted_name),
	}
	if args.diagonal:
		diagonal = measure(result, DIAGONAL_NAME, joints, prim, bind, SAMPLES, stride, timing=True)
		report.update(
			diagonal_trot=diagonal,
			diagonal_gates=gates(diagonal),
			diagonal_pairing=diagonal_pairing(diagonal),
			diagonal_landmarks=planted_landmarks(result, joints, prim, SAMPLES, DIAGONAL_NAME),
		)
	if args.pelvis_phase:
		amended = measure(result, PELVIS_NAME, joints, prim, bind, SAMPLES, stride, timing=True)
		report.update(
			pelvis_phase_trot=amended,
			pelvis_phase_gates=gates(amended),
			pelvis_phase_pairing=diagonal_pairing(amended),
			pelvis_phase_landmarks=planted_landmarks(result, joints, prim, SAMPLES, PELVIS_NAME),
			second_beat_pelvis={
				"diagonal_baseline": second_beat_pelvis(result, DIAGONAL_NAME, joints[0], diagonal["support_timing_percent"]),
				"height_phase": second_beat_pelvis(result, PELVIS_NAME, joints[0], amended["support_timing_percent"]),
			},
		)
	args.output.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
