#!/usr/bin/env python3
"""Bake and measure finite forward gait transitions on the existing horse."""

import argparse
import copy
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from horse_walk_sample import (
	CONTACT_M, FEET, GAITS, PELVIS_NAME, SampleFile, append_clip, hoof_vertices,
	knee_angle, leg_names, sample, smooth01, solve_leg, tracks, world,
)


RATE = 120
BLEND_NAME = "horse_walk_to_trot_blend"
CONTACT_NAME = "horse_walk_to_trot_contact"
RUN_BLEND_NAME = "horse_walk_trot_run_blend"
RUN_CONTACT_NAME = "horse_walk_trot_run_contact"
RUN_STRIDE_M = 2.0 * 1.6


def runs(mask):
	edges = np.flatnonzero(np.diff(np.r_[False, mask, False]))
	return zip(edges[::2], edges[1::2])


def skinned(pos, linear, offsets, ids, weights, frame, indices=slice(None)):
	j = ids[indices]
	xyz = pos[j, frame] + (linear[j, frame] @ offsets[indices, ..., None])[..., 0]
	return (xyz * weights[indices, :, None]).sum(axis=1)


def phase_clock(walk_period, trot_period):
	cycles = np.linspace(0, 3, 1201)
	fade   = smooth01(cycles - 1)
	period = walk_period + fade * (trot_period - walk_period)
	stride = GAITS["walk"][0] + fade * (GAITS["trot"][0] - GAITS["walk"][0])
	dphase = cycles[1] - cycles[0]
	elapsed = np.r_[0., np.cumsum((period[1:] + period[:-1]) * (.5 * dphase))]
	travel  = np.r_[0., np.cumsum((stride[1:] + stride[:-1]) * (.5 * dphase))]
	times = np.linspace(0, elapsed[-1], round(elapsed[-1] * RATE) + 1)
	return times, np.interp(times, elapsed, cycles), np.interp(times, elapsed, travel), elapsed[400:801:400]


def sides(scene, clip, phase):
	duration = max(float(t[-1]) for t, _ in clip.values())
	return sample(scene, clip, phase * duration)


def fitted_legs(nodes, joints, bind, local, toes, points, rigid, contacts, phase, times, envelope=None):
	translation, q, scale = local
	pos, axes, _ = world(nodes, local)
	out    = q.copy()
	index  = {nodes[j]["name"].split("_", 1)[1]: j for j in joints}
	parent = {c: i for i, node in enumerate(nodes) for c in node.get("children", [])}
	# Leave the clean lead-in and run-out poses unchanged. Slightly overlap
	# the transition so approaching and releasing a plant is continuous.
	if envelope is None:
		envelope = smooth01((phase - .90) / .13) * smooth01((2.12 - phase) / .13)
	for foot in FEET:
		names = leg_names(foot)
		bones = [index[name] for name in names]
		chain = [joints.index(j) for j in bones]
		tip   = bones[-1]
		toe   = points[toes[foot]].mean(axis=0)
		shift = toe - bind[chain[-1]]
		flat  = axes[tip]
		orig  = pos[tip] + flat @ shift
		goal  = orig.copy()
		plant = np.zeros(len(times))
		for start, stop in runs(contacts[foot]):
			if stop - start < 3 or not np.any(envelope[start:stop]):
				continue
			rest = np.arange(start, stop)
			stable = rest[envelope[rest] < .05]
			anchor = np.median(orig[stable if len(stable) else rest], axis=0)
			anchor[1] = toe[1] + .001
			fade = smooth01((times - times[start] + .085) / .085)
			fade *= smooth01((times[stop - 1] + .085 - times) / .085)
			use = fade * envelope
			goal += (anchor - orig) * use[:, None]
			plant = np.maximum(plant, use)
		if foot.startswith("hooff"):
			# A swinging reference may tilt a forefoot during the other
			# clip's support. Level it as it takes the blended plant.
			r = Rotation.from_matrix(flat).as_rotvec()
			flat = Rotation.from_rotvec(r * (1 - .35 * plant[:, None])).as_matrix()
		heel  = points[rigid[foot] & (points[:, 1] < .065)] - toe
		floor = .001 - np.min(flat[:, 1] @ heel.T, axis=1)
		goal[:, 1] += np.maximum(0, floor - goal[:, 1]) * envelope

		links = np.diff(bind[chain], axis=0)
		start = pos[bones[0]]
		turns = axes[bones[:-1]].swapaxes(0, 1).copy()
		mobile = [[.28, .018, .08]] + [[1., .025, .15]] * (len(links) - 2) + [[.32, .01, .05]]
		knee   = names.index("cannonf" + foot[-2:]) if foot.startswith("hooff") else None
		on     = envelope > 0
		fit    = solve_leg(start[on], turns[on], links, goal[on] - flat[on] @ shift, mobile, knee=knee)
		if knee is not None:
			v = (fit @ links[..., None])[..., 0]
			bend = knee_angle(v[:, knee - 1], v[:, knee])
			# Smooth only inside the correction interval, preserving both
			# clip boundaries and the exact planted-foot goals.
			pad = np.pad(bend, 2, mode="edge")
			bend = np.convolve(pad, [1, 2, 3, 2, 1], "valid") / 9
			fit = solve_leg(start[on], fit, links, goal[on] - flat[on] @ shift, mobile, knee=knee, bend_goal=bend)
		above = axes[parent[bones[0]], on]
		for k, j in enumerate(bones):
			r = flat[on] if k == len(links) else fit[:, k]
			out[j, on] = Rotation.from_matrix(above.swapaxes(1, 2) @ r).as_quat()
			above = r
		# Reject a transition that never schedules this foot as support.
		if not np.any(plant):
			raise ValueError(f"no transition support for {foot}")
	return translation, out, scale


def measure(file, name, toes, offsets, ids, weights, contacts, interval):
	clip = tracks(file, name)
	times = next(iter(clip.values()))[0]
	pos, _, linear = world(file.doc["nodes"], sample(file.doc["nodes"], clip, times))
	active = (times >= interval[0]) & (times <= interval[1])
	points, low = {}, 0.
	for i in range(len(times)):
		xyz = skinned(pos, linear, offsets, ids, weights, i)
		if active[i]:
			low = min(low, float(xyz[:, 1].min()))
		for foot, toe in toes.items():
			points.setdefault(foot, []).append(xyz[toe].mean(axis=0))
	result = {}
	for foot, toe in points.items():
		toe = np.asarray(toe)
		worst, worst_height, count, touching = 0., 0., 0, 0
		for start, stop in runs(contacts[foot] & active):
			if stop - start < 3:
				continue
			path = toe[start:stop, (0, 2)]
			worst = max(worst, float(np.linalg.norm(path[:, None] - path[None, :], axis=-1).max()))
			worst_height = max(worst_height, float(toe[start:stop, 1].max()))
			count += stop - start
			y = toe[start:stop, 1]
			touching += np.count_nonzero((y >= -.02) & (y <= CONTACT_M))
		result[foot] = {
			"stance_drift_mm": round(worst * 1000, 2) if count else None,
			"toe_clearance_max_mm": round(worst_height * 1000, 2) if count else None,
			"planned_support_samples": int(count),
			"near_ground_support_fraction": round(touching / count, 3) if count else None,
		}
	return {
		"ground_penetration_mm": round(max(0., -low) * 1000, 2),
		"max_stance_drift_mm": max(r["stance_drift_mm"] for r in result.values() if r["stance_drift_mm"] is not None),
		"feet": result,
	}


def contact_schedule(nodes, first, second, toes, offsets, ids, weights, use_first):
	pa, _, la = world(nodes, first)
	pb, _, lb = world(nodes, second)
	contacts  = {}
	for foot, ix in toes.items():
		ya = np.array([skinned(pa, la, offsets, ids, weights, f, ix)[:, 1].mean() for f in range(len(use_first))])
		yb = np.array([skinned(pb, lb, offsets, ids, weights, f, ix)[:, 1].mean() for f in range(len(use_first))])
		y = np.where(use_first, ya, yb)
		down = (y >= -.02) & (y <= CONTACT_M)
		for start, stop in runs(down):
			if stop - start < 3:
				down[start:stop] = False
		contacts[foot] = down
	return contacts


def blend_poses(a, b, fade, root_joint, travel):
	weight = fade[None, :, None]
	a_q, b_q = a[1], b[1]
	sign = np.where((a_q * b_q).sum(axis=2, keepdims=True) < 0, -1., 1.)
	q    = a_q * (1 - weight) + b_q * sign * weight
	q   /= np.linalg.norm(q, axis=2, keepdims=True)
	t    = a[0] * (1 - weight) + b[0] * weight
	t[root_joint, :, 2] += travel
	return t, q, a[2]


def run_clock(trot_period, run_period):
	cycles = np.linspace(0, 2, 801)
	fade   = smooth01(cycles)
	period = trot_period + fade * (run_period - trot_period)
	stride = GAITS["trot"][0] + fade * (RUN_STRIDE_M - GAITS["trot"][0])
	dp     = cycles[1] - cycles[0]
	elapsed = np.r_[0., np.cumsum((period[1:] + period[:-1]) * (.5 * dp))]
	travel  = np.r_[0., np.cumsum((stride[1:] + stride[:-1]) * (.5 * dp))]
	times   = np.linspace(0, elapsed[-1], round(elapsed[-1] * RATE) + 1)
	return times, np.interp(times, elapsed, cycles), np.interp(times, elapsed, travel), float(elapsed[400])


def period(clip):
	return max(float(t[-1]) for t, _ in clip.values())


def join_speed(times, forward, at):
	# Use the exported piecewise-linear root keys, not the intended speed
	# curve. Report adjacent segments at the boundary (no peak filtering).
	i = int(np.clip(np.searchsorted(times, at - 1e-6), 1, len(times) - 2))
	v = np.diff(forward[i - 1:i + 2]) / np.diff(times[i - 1:i + 2])
	return {
		"before_m_s": round(float(v[0]), 3),
		"after_m_s": round(float(v[1]), 3),
		"adjacent_step_change_m_s": round(float(abs(v[1] - v[0])), 3),
	}


def append_run(file, output, joints, bind, points, toes, rigid, offsets, ids, weights):
	nodes = file.doc["nodes"]
	old   = copy.deepcopy(file.doc)
	blob  = bytes(file.blob)
	base  = tracks(file, CONTACT_NAME)
	walk  = tracks(file, "body.0_walk")
	trot  = tracks(file, PELVIS_NAME)
	run   = tracks(file, "body.0_run")
	root_joint = joints[0]
	base_times, base_root = base[root_joint, "translation"]
	join = float(base_times[-1])
	times, phase, travel, end = run_clock(period(trot), period(run))

	# Continue from the exact Trot phase ending the saved Walk→Trot clip.
	# The native Run is phased so that both references use left hind and
	# right fore near the support-schedule switch.
	a = sides(nodes, trot, (phase + .055) % 1)
	b = sides(nodes, run, (phase + .23) % 1)
	raw = blend_poses(a, b, smooth01(phase), root_joint, travel)
	raw[0][root_joint] += base_root[-1] - raw[0][root_joint, 0]
	contact = contact_schedule(nodes, a, b, toes, offsets, ids, weights, phase < .20)

	# Fade into the new correction after the exact splice. Fully turn it
	# off once the native Run has taken over and a stable cycle is available.
	envelope = smooth01(phase / .13) * smooth01((1.12 - phase) / .13)
	fit = fitted_legs(nodes, joints, bind, raw, toes, points, rigid, contact, phase, times, envelope)
	combined = np.r_[base_times, join + times[1:]]
	file.blob = bytearray(blob)
	for name, local in ((RUN_BLEND_NAME, raw), (RUN_CONTACT_NAME, fit)):
		rot = []
		for j in joints:
			curve = np.vstack((base[j, "rotation"][1], local[1][j, 1:]))
			for f in range(len(base_times), len(curve)):
				if np.dot(curve[f - 1], curve[f]) < 0:
					curve[f] *= -1
			rot.append(curve)
		root = np.vstack((base_root, local[0][root_joint, 1:]))
		append_clip(file, joints, combined, rot, root, name)
	file.write(output)
	result = SampleFile(output)
	if result.doc["animations"][:-2] != old["animations"] or not result.blob.startswith(blob):
		raise RuntimeError("existing animation or mesh data changed")
	for key in ("nodes", "meshes", "skins", "scenes"):
		if result.doc[key] != old[key]:
			raise RuntimeError(f"existing {key} changed")

	base_clock, base_phase, _, first_interval = phase_clock(period(walk), period(trot))
	if not np.allclose(base_clock, base_times, atol=1e-6, rtol=0):
		raise ValueError("expected existing walk-to-trot baked sample")
	previous = contact_schedule(
		nodes, sides(nodes, walk, base_phase % 1), sides(nodes, trot, (base_phase + .055) % 1),
		toes, offsets, ids, weights, base_phase < 1.64,
	)
	previous = {foot: np.r_[flags, np.zeros(len(times) - 1, bool)] for foot, flags in previous.items()}
	contact = {foot: np.r_[np.zeros(len(base_times) - 1, bool), flags] for foot, flags in contact.items()}
	span = (join, join + end)
	final_t, final_root = tracks(result, RUN_CONTACT_NAME)[root_joint, "translation"]
	if not np.array_equal(final_t[:len(base_times)], base_times) or not np.array_equal(final_root[:len(base_times)], base_root):
		raise RuntimeError("existing prefix timing or displacement changed")
	return {
		"duration_s": round(float(final_t[-1]), 4),
		"distance_m": round(float(final_root[-1, 2] - final_root[0, 2]), 4),
		"walk_to_trot_s": [round(float(t), 4) for t in first_interval],
		"trot_to_run_s": [round(t, 4) for t in span],
		"nominal_speeds_m_s": {
			"walk": round(GAITS["walk"][0] / period(walk), 4),
			"trot": round(GAITS["trot"][0] / period(trot), 4),
			"run": round(RUN_STRIDE_M / period(run), 4),
		},
		"speed_continuity": {
			"walk_to_trot_start": join_speed(final_t, final_root[:, 2], first_interval[0]),
			"walk_to_trot_end": join_speed(final_t, final_root[:, 2], first_interval[1]),
			"saved_prefix_to_new_transition": join_speed(final_t, final_root[:, 2], join),
			"trot_to_run_end": join_speed(final_t, final_root[:, 2], span[1]),
		},
		"walk_to_trot_recheck": measure(result, RUN_CONTACT_NAME, toes, offsets, ids, weights, previous, first_interval),
		"trot_to_run_blend": measure(result, RUN_BLEND_NAME, toes, offsets, ids, weights, contact, span),
		"trot_to_run_contact_fit": measure(result, RUN_CONTACT_NAME, toes, offsets, ids, weights, contact, span),
	}


def main():
	p = argparse.ArgumentParser(description=__doc__)
	p.add_argument("horse", type=Path, help="existing horse GLB including native Walk and offline pelvis-phase Trot")
	p.add_argument("output", type=Path)
	p.add_argument("--append-run", action="store_true", help="extend the verified Walk→Trot prefix with native Run")
	args = p.parse_args()
	report_path = args.output.with_suffix(".json")
	if args.output.suffix != ".glb" or args.output.exists() or report_path.exists():
		p.error("choose a new .glb output path")

	file = SampleFile(args.horse)
	doc  = file.doc
	old  = copy.deepcopy(doc)
	blob = bytes(file.blob)
	nodes  = doc["nodes"]
	joints = doc["skins"][0]["joints"]
	mesh   = next(n["mesh"] for n in nodes if n.get("skin") == 0)
	attrs  = doc["meshes"][mesh]["primitives"][0]["attributes"]
	bind, _, _ = world(nodes, sample(nodes, {}, np.zeros(1)))
	bind = bind[joints, 0]
	points  = file.array(attrs["POSITION"])
	skin    = file.array(attrs["JOINTS_0"])
	weights = file.array(attrs["WEIGHTS_0"])
	offsets = points[:, None] - bind[skin]
	ids     = np.asarray(joints)[skin]
	toes    = hoof_vertices(points)
	rigid   = {}
	for foot, landmarks in toes.items():
		tip = next(j for j in joints if nodes[j]["name"].endswith("_" + foot))
		rigid[foot] = (weights * (ids == tip)).sum(axis=1) > .999
		if not rigid[foot][landmarks].all():
			raise ValueError(f"non-rigid toe in {foot}")

	if args.append_run:
		report = append_run(file, args.output, joints, bind, points, toes, rigid, offsets, ids, weights)
		report_path.write_text(json.dumps(report, indent=2) + "\n")
		print(json.dumps(report, indent=2))
		return

	walk  = tracks(file, "body.0_walk")
	trot  = tracks(file, PELVIS_NAME)
	times, phase, travel, interval = phase_clock(
		max(t[-1] for t, _ in walk.values()), max(t[-1] for t, _ in trot.values())
	)
	a = sides(nodes, walk, phase % 1)
	b = sides(nodes, trot, (phase + .055) % 1)
	raw = blend_poses(a, b, smooth01(phase - 1), joints[0], travel)

	# Switch during shared left-fore/right-hind support.
	contacts = contact_schedule(nodes, a, b, toes, offsets, ids, weights, phase < 1.64)

	fit = fitted_legs(nodes, joints, bind, raw, toes, points, rigid, contacts, phase, times)
	file.blob = bytearray(blob)
	for name, local in ((BLEND_NAME, raw), (CONTACT_NAME, fit)):
		rot = local[1][joints].copy()
		for curve in rot:
			for f in range(1, len(curve)):
				if np.dot(curve[f - 1], curve[f]) < 0:
					curve[f] *= -1
		append_clip(file, joints, times, rot, local[0][joints[0]], name)
	file.write(args.output)

	result = SampleFile(args.output)
	for key in ("nodes", "meshes", "skins", "scenes"):
		if result.doc[key] != old[key]:
			raise RuntimeError(f"existing {key} changed")
	if not result.blob.startswith(blob) or result.doc["animations"][:-2] != old["animations"]:
		raise RuntimeError("existing model or clips changed")
	report = {
		"duration_s": round(float(times[-1]), 4),
		"distance_m": round(float(travel[-1]), 4),
		"transition_s": [round(float(t), 4) for t in interval],
		"walk_speed_m_s": round(GAITS["walk"][0] / max(float(t[-1]) for t, _ in walk.values()), 4),
		"trot_speed_m_s": round(GAITS["trot"][0] / max(float(t[-1]) for t, _ in trot.values()), 4),
		"blend": measure(result, BLEND_NAME, toes, offsets, ids, weights, contacts, interval),
		"contact_fit": measure(result, CONTACT_NAME, toes, offsets, ids, weights, contacts, interval),
	}
	report_path.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
