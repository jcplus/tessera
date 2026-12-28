"""Rebuild only instrumented fallback physics objects, leaving the normal WASM build untouched."""
import argparse
import shlex
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NORMAL = ROOT / "build/wasm"

# Source remains unchanged; only the separate profiling build sees these timers.
HOOKS = {
	"physics": [
		("  bool tick(Context& ctx, double dt) override {\n    Bodies bodies = read(ctx);",
		 "  bool tick(Context& ctx, double dt) override {\n    probe::Tick timer(ctx);\n"
		 "    Bodies bodies = [&] { probe::Scope s(probe::state_read); return read(ctx); }();"),
		("    if (active || !resting || settling) write(ctx,bodies);\n    press(ctx,top,bodies);\n    tell(ctx,splashes);",
		 "    if (active || !resting || settling) { probe::Scope s(probe::state_write); write(ctx,bodies); }\n"
		 "    { probe::Scope s(probe::state_publish); press(ctx,top,bodies); tell(ctx,splashes); }"),
	],
	"simulation": [
		("static bool ground(GroundGrid& land, Body& b, Meetings& meetings) {",
		 "static bool ground(GroundGrid& land, Body& b, Meetings& meetings) {\n  probe::SampleScope geometry(probe::ground_test);"),
		("  meetings.meet(b,floor,resolve",
		 "  geometry.finish();\n  meetings.meet(b,floor,resolve"),
		("    // Sweep-and-prune broadphase along X.",
		 "    { probe::Scope timing(probe::broad);\n    // Sweep-and-prune broadphase along X."),
		("    for (int pass = 0; pass < 4; ++pass) {",
		 "    }\n    for (int pass = 0; pass < 4; ++pass) {\n      probe::Scope timing(probe::collision_work);"),
		("          b.velocity = b.velocity*std::exp(-b.mat.friction*h);",
		 "          probe::SampleScope timing(probe::impulse);\n          b.velocity = b.velocity*std::exp(-b.mat.friction*h);"),
		("      // Along the row one way and then the other,",
		 "      probe::Scope constraints(probe::joints);\n      // Along the row one way and then the other,"),
	],
	"collision": [
		("void collide(Body& a, Body& b, Meetings& meetings, V* apart, BoxAxes* box) {",
		 "void collide(Body& a, Body& b, Meetings& meetings, V* apart, BoxAxes* box) {\n  probe::SampleScope geometry(probe::shape_test);"),
		("return collide(b,a,meetings,apart);",
		 "{ geometry.finish(); return collide(b,a,meetings,apart); }", 2),
		("  meetings.meet(a,b,resolve",
		 "  geometry.finish();\n  meetings.meet(a,b,resolve"),
		("static void edges(const Body& a, const Body& b, V& sum, int& count) {",
		 "static void edges(const Body& a, const Body& b, V& sum, int& count) {\n  probe::SampleScope clipping(probe::box_edges);"),
		("Meetings::Blow resolve(Body& a, Body& b, V n, V point, double depth) {",
		 "Meetings::Blow resolve(Body& a, Body& b, V n, V point, double depth) {\n  probe::SampleScope timing(probe::impulse);"),
	],
	"contacts": [
		("void Meetings::meet(int body, With with, int id, const Blow& blow, double into) {",
		 "void Meetings::meet(int body, With with, int id, const Blow& blow, double into) {\n  probe::SampleScope timing(probe::contact_update);"),
		("void Meetings::step(const Bodies& bodies, double dt) {",
		 "void Meetings::step(const Bodies& bodies, double dt) {\n  probe::Scope timing(probe::contact_age);"),
	],
}

GROUND_COUNTERS = [
	("class GroundGrid {", """class GroundGrid {
	Context& observed;
	unsigned face_hits = 0, face_misses = 0;
"""),
	("explicit GroundGrid(const Context& ctx) : heights(", "explicit GroundGrid(Context& ctx) : observed(ctx), heights("),
	("	}()), n(ctx.n) {}", """	}()), n(ctx.n) {}

	~GroundGrid() {
		Json data = Json::object();
		data["face_hits"] = face_hits, data["face_misses"] = face_misses;
		observed.records["physics.a2_ground"] = std::move(data);
	}"""),
	("if (face.key != key) {", "if (face.key != key) {\n			++face_misses;"),
	("face = {key, up*(1/length(up))};\n		}", "face = {key, up*(1/length(up))};\n		} else ++face_hits;"),
]

TAIL_COUNTERS = [
	("  GroundGrid land(ctx);", """  GroundGrid land(ctx);
  struct Load {
    Context& ctx;
    int broad_sweeps = 0, ccd_sweeps = 0, max_parts = 1;
    size_t pairs = 0, ccd_pairs = 0, ground_checks = 0, ccd_ground = 0, ccd_bodies = 0;
    ~Load() {
      Json r = Json::object();
      r["sweeps"] = broad_sweeps, r["ccd_sweeps"] = ccd_sweeps, r["max_parts"] = max_parts;
      r["pairs"] = pairs, r["ccd_pairs"] = ccd_pairs, r["ccd_bodies"] = ccd_bodies;
      r["ground"] = ground_checks, r["ccd_ground"] = ccd_ground;
      ctx.records["physics.a2_timing"] = std::move(r);
    }
  } load{ctx};
  bool ccd_pass = false;"""),
	("  const auto advance = [&](double h, const std::vector<size_t>& moving, bool ccd_only) {", """  const auto advance = [&](double h, const std::vector<size_t>& moving, bool ccd_only) {
    ++load.broad_sweeps;
    load.ccd_sweeps += ccd_pass;"""),
	("    for (int pass = 0; pass < 4; ++pass) {", """    load.pairs += pairs.size();
    if (ccd_pass) load.ccd_pairs += pairs.size();
    for (int pass = 0; pass < 4; ++pass) {"""),
	("        const bool grounded = ground(land,b,meetings);", """        ++load.ground_checks;
        load.ccd_ground += ccd_pass;
        const bool grounded = ground(land,b,meetings);"""),
	("      moves = fast;", """      ccd_pass = true;
      load.max_parts = std::max(load.max_parts, parts);
      load.ccd_bodies += std::count(fast.begin(), fast.end(), 1);
      moves = fast;"""),
	("      meetings.within(0);", """      meetings.within(0);
      ccd_pass = false;"""),
]


def build(out, changed, relink, replacements, ground_counts, tail_counts):
	out.mkdir(parents=True, exist_ok=True)
	flags = NORMAL / "CMakeFiles/tessera_engine_physics.dir/flags.make"
	cxx_flags = {}
	for line in flags.read_text().splitlines():
		if line.startswith("CXX_"):
			key, _, value = line.partition("=")
			cxx_flags[key.strip()] = shlex.split(value)
	args = sum((cxx_flags["CXX_" + k] for k in ("FLAGS", "DEFINES", "INCLUDES")), [])
	if any("TESSERA_WITH_JOLT" in arg for arg in args):
		raise RuntimeError("A2 timing requires the fallback physics build")
	link = shlex.split((NORMAL / "CMakeFiles/tessera_web.dir/link.txt").read_text())
	objects_arg, = [v for v in link if v.startswith("@")]
	objects = shlex.split((NORMAL / objects_arg[1:]).read_text())
	sources = ({} if relink else {"simulation": GROUND_COUNTERS} if ground_counts
		else {"simulation": TAIL_COUNTERS} if tail_counts else {stem: [] for stem in changed} if changed else HOOKS)
	for stem, hooks in sources.items():
		source = ROOT / "engines/physics" / (stem + ".cpp")
		body = ('#include "timing.hpp"\n' if hooks and not (ground_counts or tail_counts) else "") + source.read_text()
		for old, new, *matches in hooks:
			if body.count(old) != (matches[0] if matches else 1):
				raise RuntimeError(f"{source}: expected one probe location for {old}")
			body = body.replace(old, new)
		patched = out / source.name
		patched.write_text(body)
		obj = out / (stem + ".cpp.o")
		subprocess.run([link[0], *args, "-I", str(Path(__file__).resolve().parent), "-c", str(patched), "-o", str(obj)],
		               cwd=NORMAL, check=True)
		index, = [i for i, path in enumerate(objects) if path.endswith("/engines/physics/" + obj.name)]
		objects[index] = str(obj)
	for obj in replacements:
		index, = [i for i, path in enumerate(objects) if path.endswith("/engines/physics/" + obj.name)]
		objects[index] = str(obj.resolve(strict=True))
	rsp = out / "objects.rsp"
	rsp.write_text(" ".join('"' + p.replace('"', '\\"') + '"' for p in objects))
	link[link.index(objects_arg)] = "@" + str(rsp)
	link[link.index("-o") + 1] = str(out / "tessera.mjs")
	subprocess.run(link, cwd=NORMAL, check=True)


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("out", type=Path)
	group = parser.add_mutually_exclusive_group()
	group.add_argument("--unprobed", nargs="+", choices=tuple(HOOKS), help="replace only these objects, without diagnostic timers")
	group.add_argument("--relink", action="store_true", help="link unchanged build objects for a matched control")
	group.add_argument("--ground-counts", action="store_true", help="count terrain cache lookups without collecting timings")
	group.add_argument("--tail-counts", action="store_true", help="count regular and continuous-collision work")
	parser.add_argument("--object", type=Path, action="append", default=[], help="use a previously saved physics object in a matched build")
	args = parser.parse_args()
	build(args.out.resolve(), args.unprobed, args.relink, args.object, args.ground_counts, args.tail_counts)
