"""Summarize matching A2 browser runs with and without the physics probe."""
import collections
import json
import math
import statistics
import sys
from pathlib import Path

folder = Path(sys.argv[1] if len(sys.argv) > 1 else "build/exams")
mode = sys.argv[2] if len(sys.argv) > 2 else ""
split, clip, sat = mode == "--split", mode == "--clip", mode in ("--sat", "--sat-reverse", "--sat-reuse", "--ground", "--ground-final", "--tail")
probe_suffix = "-split" if split else "-clip" if clip else mode[1:] if sat else ""
control_suffix = "-clip-control" if clip else "-sat-control" if mode == "--sat-reuse" else probe_suffix + "-control" if sat else "-control"
probe, control = [json.loads((folder / f"swarm-a2-physics{s}.json").read_text()) for s in (probe_suffix, control_suffix)]
baseline = json.loads((folder / "swarm-a2-engine-timing.json").read_text())
for run in (probe, control):
	assert run["isolated"] and run["workerIsolated"] and run["visibility"] == "visible" and run["focus"]
	assert not run["errors"] and not run["draws"]
	assert [r[1] for r in run["steps"]] == list(range(383, 546))
	assert [(r[1], r[2]) for r in run["steps"]] == [(r[1], r[2]) for r in baseline["steps"]]
	assert all(r[5] and not r[7] and r[9] is not None for r in run["steps"])
assert [(r[1], r[9]) for r in probe["steps"]] == [(r[1], r[9]) for r in control["steps"]]
assert all(r[8] is None for r in control["steps"])

def stats(values):
	a = sorted(values)
	return dict(mean=round(statistics.mean(a), 4), median=round(statistics.median(a), 4),
		p95=round(a[math.ceil(.95 * len(a)) - 1], 4))


if clip or sat:
	assert all(r[8] is None for r in probe["steps"])
	def performance(run):
		return dict(physics=stats(r[6]["physics"] for r in run["steps"]),
			step=stats(r[3] for r in run["steps"]),
			over_budget=sum(r[3] > 15 for r in run["steps"]))
	result = dict(samples=len(probe["steps"]), pose_hashes_match=True, baseline=performance(control), revised=performance(probe))
	if sat:
		assert len(probe["steps"]) == 163 and all(len(r) == 12 and r[10] for r in probe["steps"])
		assert [(r[10], r[11]) for r in probe["steps"]] == [(r[10], r[11]) for r in control["steps"]]
		result.update(body_record_hashes_match=True, contacts_match=True,
			contact_rows=sum(len(r[11] or []) for r in probe["steps"]),
			steps_reporting_contacts=sum(bool(r[11]) for r in probe["steps"]))
		assert result["contact_rows"] > 0
	(folder / f"swarm-a2-physics{probe_suffix}-summary.json").write_text(json.dumps(result, indent=2) + "\n")
	print(json.dumps(result, indent=2))
	raise SystemExit


raw = [r[8] for r in probe["steps"]]
ops = ("impulse", "contact_update")
detail = ("shape_test", "ground_test", "box_edges") if split else ()
coarse = ("other", "broad", "collision_work", "joints", "contact_age", "state_read", "state_write", "state_publish")
assert all(set(coarse + ops + detail) <= set(r) and min(r[k] for k in coarse) >= 0 for r in raw)


def pool(rows):
	sample = {name: {k: sum(r[name][k] for r in rows) for k in ("count", "sampled", "ms", "clock_ms")} for name in ops + detail}
	direct = {k: sum(r[k] for r in rows) / len(rows) for k in coarse}
	estimated = {k: max(0, v["ms"] - v["clock_ms"]) * v["count"] / (v["sampled"] * len(rows)) for k, v in sample.items()}
	return dict(
		collision=direct["broad"] + direct["collision_work"] - sum(estimated[k] for k in ops),
		solver=direct["joints"] + estimated["impulse"],
		state_sync=sum(direct[k] for k in ("state_read", "state_write", "state_publish")),
		contact_cache=direct["contact_age"] + estimated["contact_update"], other=direct["other"],
	), sample, {k: estimated[k] for k in detail}


# Pool adjacent ticks so an isolated interruption cannot be extrapolated across a whole tick.
blocks = [pool(raw[i:i + 16])[0] for i in range(0, len(raw) - 15, 16)]
groups, counts, split_times = pool(raw)
assert min(groups.values()) >= 0
probed = stats([r[6]["physics"] for r in probe["steps"]])
unprobed = stats([r[6]["physics"] for r in control["steps"]])
result = dict(samples=len(raw), bugs=[min(r[2] for r in probe["steps"]), max(r[2] for r in probe["steps"])],
	pose_hashes_match=True, engine_physics_control=unprobed, engine_physics_probe=probed,
	median_delta_pct=round(100 * (probed["median"] / unprobed["median"] - 1), 3),
	mean_ms=groups, split_estimates_ms=split_times, largest_by_16_tick_block=dict(collections.Counter(max(r, key=r.get) for r in blocks)),
	blocks=blocks, sampling=counts, coarse={k: stats([r[k] for r in raw]) for k in coarse},
	state_sync=stats([sum(r[k] for k in ("state_read", "state_write", "state_publish")) for r in raw]))
(folder / ("swarm-a2-physics-split-summary.json" if split else "swarm-a2-physics-summary.json")).write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps(result, indent=2))
