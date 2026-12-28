"""A1 land integration baseline. Only public initial conditions, commands and observations."""

import argparse
import json
import math
import time
from pathlib import Path

from stage import Measure, record
from tessera import Tessera


FIXTURE = json.loads(Path(__file__).with_name("village_a1.json").read_text())
SIZE = FIXTURE["size"]
RIVER = FIXTURE["river"]["x"]
ROAD_Z = FIXTURE["road"]["path"][0][1]
FIRE_XZ = (FIXTURE["fire"]["x"], FIXTURE["fire"]["z"])
STEP = FIXTURE["step_s"]
SAMPLE = FIXTURE["sample_s"]


def foot_path(w):
	return w.call("navigation.path", **FIXTURE["walking_query"])


def cell(x, z):
	return round(z) * SIZE + round(x)


def agents(w):
	return record(w, "people.agents")


def setup(w):
	river = FIXTURE["river"]
	bed = [river["bank_height"] - river["cut"] * max(0., 1. - ((x - RIVER) / river["half_width"]) ** 2) for x in range(SIZE)]
	w.call("terrain.set", heights=bed * SIZE)
	w.call("weather.set", **FIXTURE["day"])
	w.call("hydro.edge", side="all", kind="wall")
	w.call("hydro.fill", x=RIVER, z=ROAD_Z, level=river["initial_level"])
	without = foot_path(w)
	w.call("settlement.road", **FIXTURE["road"])
	with_bridge = foot_path(w)
	for building in FIXTURE["buildings"]:
		w.call("settlement.place", **building)
	population = w.call("people.populate", **FIXTURE["villagers"])
	w.call("physics.add", **FIXTURE["obstacle"])
	return without, with_bridge, population


def run_exam(rain=True):
	with Tessera(size=SIZE, seed=FIXTURE["seed"], device="cpu") as w:
		without, with_bridge, population = setup(w)
		initial_grid = w.channel("hydro.depth")[0]
		midspan_cell = cell(RIVER, ROAD_Z)
		gauge_cell = cell(*FIXTURE["upstream_gauge"])
		initial_depth = float(initial_grid[midspan_cell])
		initial_gauge = float(initial_grid[gauge_cell])
		heights = list(w.channel("terrain.height")[0])
		initial = agents(w)
		last_bank = {i: side for i, row in enumerate(initial) if (side := bank(row[0]))}
		crossed = {"before": set(), "after": set()}
		bridge_samples = 0
		bridge_walkers = set()
		first_crossing = None
		fled = set()
		first_flee = None
		fire_start_distance = {}
		flee_distance_gain = {}
		home_entry = set()
		dry_indoor = set()
		max_rain = 0.
		max_depth = initial_depth
		max_gauge = initial_gauge
		bridge_min_clearance = None
		now = 0.
		hazard_s = FIXTURE["hazard_s"]
		end_s = FIXTURE["end_s"]
		fire_id = None
		before = None
		wall = time.perf_counter()
		for index in range(int(end_s / SAMPLE)):
			if now == hazard_s:
				before = w.call("people.stats")
				fire_start_distance = {i: fire_distance(row) for i, row in enumerate(agents(w))}
				w.call("weather.set", **{**FIXTURE["storm"], "rain": int(rain)})
				w.call("hydro.port", **FIXTURE["inflow"])
				fire_id = w.call("fire.light", **FIXTURE["fire"])["id"]
			w.call("simulate", seconds=SAMPLE, dt=STEP)
			now = (index + 1) * SAMPLE
			hazards = now > hazard_s
			rows = agents(w)
			depths = w.channel("hydro.depth")[0]
			bridges = record(w, "settlement.bridges")
			if hazards:
				max_depth = max(max_depth, depths[midspan_cell])
				max_gauge = max(max_gauge, depths[gauge_cell])
				grid = w.channel("weather.rain")[0]
				max_rain = max(max_rain, float(grid[cell(*FIXTURE["rain_gauge"])]))
				if bridges:
					gap = float(bridges[0]["clearance"])
					bridge_min_clearance = gap if bridge_min_clearance is None else min(bridge_min_clearance, gap)
			for i, row in enumerate(rows):
				x, y, z = row[:3]
				activity = row[4]
				at = bank(x)
				if at:
					if i in last_bank and at != last_bank[i]:
						crossed["after" if hazards else "before"].add(i)
						if first_crossing is None:
							first_crossing = now
					last_bank[i] = at
				if abs(x - RIVER) <= 1 and abs(z - ROAD_Z) <= 3:
					k = cell(x, z)
					if y > heights[k] + depths[k]:
						bridge_samples += 1
						bridge_walkers.add(i)
				if activity == "indoors":
					if not hazards:
						dry_indoor.add(i)
					elif i not in dry_indoor:
						home_entry.add(i)
				if hazards and activity == "flee":
					fled.add(i)
					if first_flee is None:
						first_flee = now
					gain = fire_distance(row) - fire_start_distance[i]
					flee_distance_gain[i] = max(gain, flee_distance_gain.get(i, 0.))
		duration = time.perf_counter() - wall
		after = w.call("people.stats")
		route = foot_path(w)
		points = route["points"]
		crate = record(w, "physics.bodies")[0]["position"]
		crate_clearance = path_clearance(points, crate[0], crate[2]) if route["found"] else None
		clearance_before = path_clearance(with_bridge["points"], FIXTURE["obstacle"]["position"][0], ROAD_Z) if with_bridge["found"] else None
		return {
			"setup": {
				"seed": FIXTURE["seed"], "grid": SIZE, "step_s": STEP, "sample_s": SAMPLE,
				"hazards_start_s": hazard_s, "end_s": end_s,
				"residents": population["total"], "fire_id": fire_id,
				"inflow_m3_s": FIXTURE["inflow"]["rate"], "rain_enabled": rain,
				"foot_path_without_bridge": without["found"], "foot_path_with_bridge": with_bridge["found"],
			},
			"bridge": {
				"pre_hazard_crossers": len(crossed["before"]), "post_hazard_crossers": len(crossed["after"]),
				"unique_midspan_walkers": len(bridge_walkers),
				"midspan_person_samples_above_water": bridge_samples, "first_crossing_s": first_crossing,
				"reported_min_clearance_m": bridge_min_clearance,
			},
			"obstacle": {
				"foot_route_at_end": route["found"],
				"nearest_route_to_crate_center_m": rounded(crate_clearance),
				"route_before_crate_clearance_m": rounded(clearance_before),
			},
			"rain_and_flood": {
				"max_rain_mm_h": rounded(max_rain),
				"upstream_gauge_xz": FIXTURE["upstream_gauge"],
				"upstream_depth_before_m": rounded(initial_gauge), "upstream_depth_peak_m": rounded(max_gauge),
				"midspan_depth_before_m": rounded(initial_depth), "midspan_depth_peak_m": rounded(max_depth),
				"outdoors_before_rain": before["outdoors"], "outdoors_at_end": after["outdoors"],
				"new_indoor_residents": len(home_entry), "end_activities": after["activities"],
			},
			"fire": {
				"residents_seen_fleeing": len(fled), "first_flee_s": first_flee,
				"max_distance_gain_m": rounded(max(flee_distance_gain.values(), default=None)),
			},
			"wall_clock_s": round(duration, 2),
		}


def bank(x):
	return -1 if x <= RIVER - 6 else 1 if x >= RIVER + 6 else 0


def fire_distance(row):
	return math.hypot(row[0] - FIRE_XZ[0], row[2] - FIRE_XZ[1])


def path_clearance(points, x, z):
	# Path points may be simplified; check whole segments, not only vertices.
	nearest = math.inf
	for a, b in zip(points, points[1:]):
		dx, dz = b[0] - a[0], b[2] - a[2]
		length = dx * dx + dz * dz
		s = min(1., max(0., ((x - a[0]) * dx + (z - a[2]) * dz) / length)) if length else 0.
		nearest = min(nearest, math.hypot(x - a[0] - s * dx, z - a[2] - s * dz))
	return nearest if math.isfinite(nearest) else None


def rounded(value):
	return round(value, 3) if value is not None else None


def paired_exam():
	wet = run_exam()
	dry = run_exam(rain=False)
	return {
		"rain_run": wet,
		"no_rain_control": dry,
		"new_indoor_difference": wet["rain_and_flood"]["new_indoor_residents"] - dry["rain_and_flood"]["new_indoor_residents"],
	}


def measure():
	result = paired_exam()
	wet = result["rain_run"]
	setup, bridge = wet["setup"], wet["bridge"]
	rain, fire = wet["rain_and_flood"], wet["fire"]
	return [
		Measure("foot path before bridge exists", float(setup["foot_path_without_bridge"]), most=0),
		Measure("actual villagers on the bridge above water", bridge["unique_midspan_walkers"], least=1),
		Measure("route clearance from crate center, m", wet["obstacle"]["nearest_route_to_crate_center_m"] or 0, least=1.5),
		Measure("water level rise upstream of bridge, m", rain["upstream_depth_peak_m"] - rain["upstream_depth_before_m"], least=.05),
		Measure("new indoor residents compared with no rain", result["new_indoor_difference"], least=1),
		Measure("residents seen fleeing the fire", fire["residents_seen_fleeing"], least=1),
		Measure("distance gained while fleeing, m", fire["max_distance_gain_m"] or 0, least=2),
	]



if __name__ == "__main__":
	p = argparse.ArgumentParser(description=__doc__)
	p.add_argument("--output", type=Path, help="also write raw JSON observations")
	args = p.parse_args()
	data = json.dumps(paired_exam(), indent=2, allow_nan=False)
	if args.output:
		args.output.write_text(data + "\n")
	print(data)
