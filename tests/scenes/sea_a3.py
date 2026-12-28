"""A3: measure the new samples without changing the sea, ships or wash records."""
import json
import math
from collections import defaultdict
from statistics import median

from deck import HEIGHT, LENGTH, RIBS, WIDTH, wash_trials
from stage import record, turned
from swell import front_profiles, riding, steep_fronts


def deck_probes(body):
	"""Cell centres on the tapered deck, weighted by longitudinal station, not the hull's box."""
	for row in range(13):
		z = (row + .5) / 13 - .5
		for (a, left, _), (b, right, _) in zip(RIBS, RIBS[1:]):
			if a <= z <= b:
				half = WIDTH / 2 * (left + (right - left) * (z - a) / (b - a))
				break
		for col in range(10):
			x = ((col + .5) / 5 - 1) * half
			yield tuple(p + q for p, q in zip(body["position"], turned(body["rotation"], [x, HEIGHT / 2, z * LENGTH])))


def deck_columns(probes, mesh, indices):
	"""Intersections of rendered water triangles and vertical columns through the probes."""
	bins = defaultdict(list)
	depth = [None] * len(probes)
	for i, (x, _, z) in enumerate(probes):
		bins[math.floor(x / 4), math.floor(z / 4)].append(i)
	for j in range(0, len(indices), 3):
		(a, h, b), (c, k, d), (e, m, f) = (mesh[3*i:3*i+3] for i in indices[j:j+3])
		x0, x1, z0, z1 = min(a, c, e), max(a, c, e), min(b, d, f), max(b, d, f)
		for bx in range(math.floor(x0 / 4), math.floor(x1 / 4) + 1):
			for bz in range(math.floor(z0 / 4), math.floor(z1 / 4) + 1):
				for i in bins.get((bx, bz), ()):
					x, y, z = probes[i]
					if not (x0 <= x <= x1 and z0 <= z <= z1):
						continue
					area = (c - a) * (f - b) - (d - b) * (e - a)
					if abs(area) < 1e-12:
						continue
					u = ((x - a) * (f - b) - (z - b) * (e - a)) / area
					v = ((c - a) * (z - b) - (d - b) * (x - a)) / area
					if min(u, v, 1 - u - v) >= -1e-9:
						above = h + u * (k - h) + v * (m - h) - y
						if depth[i] is None or above > depth[i]:
							depth[i] = above
	return depth


def deck_report():
	probes = covered = wet = wet_over_10cm = missed_over_10cm = 0
	unreported = []
	for step, (w, _, washes) in enumerate(wash_trials()):
		bodies = record(w, "physics.bodies")
		w.call("present", engines=["hydro"], meshes=["water"])
		xyz, _ = w.view("water", "positions")
		indices, _ = w.view("water", "indices")
		at = [(b["id"], p) for b in bodies for p in deck_probes(b)]
		probes += len(at)
		for (body, p), depth in zip(at, deck_columns([p for _, p in at], xyz, indices)):
			if depth is None:
				continue
			covered += 1
			if depth > 0:
				wet += 1
				wet_over_10cm += depth > .1
				if body not in washes:
					missed_over_10cm += depth > .1
					unreported.append([step, body, *p, depth])
	return dict(probes=probes, water_intersections=covered, wet=wet, wet_over_10cm=wet_over_10cm,
		missed=len(unreported), missed_over_10cm=missed_over_10cm,
		max_unreported_m=max((row[-1] for row in unreported), default=0),
		unreported_examples=sorted(unreported, key=lambda row: row[-1], reverse=True)[:8])


if __name__ == "__main__":
	pitch, lean, _ = riding()
	print(json.dumps(dict(metric="day_pitch", correlation=pitch, max_lean_deg=lean)), flush=True)
	all_profiles = list(front_profiles())
	steep = steep_fronts(all_profiles)
	print(json.dumps(dict(metric="wave_front", count=len(all_profiles), front_deg=median(r[1] for r in all_profiles),
		back_deg=median(r[2] for r in all_profiles), steep_count=len(steep),
		steep_front_deg=median(r[0] for r in steep))), flush=True)
	print(json.dumps(dict(metric="drawn_deck", **deck_report())), flush=True)
