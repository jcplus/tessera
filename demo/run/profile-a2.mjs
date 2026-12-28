// Wraps the packed demo for measurement only; no inputs or simulation rules are replaced.
import { execFileSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath, pathToFileURL } from "node:url";
import { resolve } from "node:path";

const [out, mode] = process.argv.slice(2);
const probePhysics = mode === "--physics" || mode === "--physics-tail";
const captureState = mode === "--physics-state" || mode === "--physics-tail";
const byPhysics = probePhysics || mode === "--physics-control" || captureState;
if (!out || (mode && mode !== "--engines" && !byPhysics))
	throw new Error("usage: node demo/run/profile-a2.mjs build/exams/swarm-a2-profile.html [--engines|--physics|--physics-control|--physics-state|--physics-tail]");
const byEngine = mode === "--engines" || byPhysics;
const path = new URL(out, new URL("../../", import.meta.url));
execFileSync(process.execPath, [fileURLToPath(new URL("pack.mjs", import.meta.url)), out], { stdio: "inherit" });
let html = readFileSync(path, "utf8");
function replace(source, from, to) {
  const index = source.indexOf(from);
  if (index < 0 || source.indexOf(from, index + from.length) >= 0) throw new Error("expected one match: " + from);
  return source.slice(0, index) + to + source.slice(index + from.length);
}
function embedded(name, edit) {
	html = html.replace(new RegExp('(<script type="text/plain" id="m-' + name + '">)([^<]+)'), (_, tag, bytes) =>
		tag + edit(Buffer.from(bytes, "base64")).toString("base64"));
}
function instrument(name, edit) {
	embedded(name, bytes => Buffer.from(edit(bytes.toString())));
}
const wasmDir = process.env.TESSERA_A2_WASM_DIR;
if (probePhysics || (byPhysics && wasmDir)) {
	const build = wasmDir ? pathToFileURL(resolve(wasmDir) + "/") : new URL("../../build/exams/a2-physics-wasm/", import.meta.url);
	embedded("engine", () => readFileSync(new URL("tessera.mjs", build)));
	embedded("wasm", () => readFileSync(new URL("tessera.wasm", build)));
}
if (byEngine) {
	// Single steps through the engine's existing timing operation, in the baseline window and the existing third wave.
	instrument("game", source => replace(source, "      w.tick(DT);", `      if (timing?.breakdown) {
		const step = w.call("world.simulate", { seconds: DT, dt: DT });
		if (step.ticks !== 1) throw new Error("expected one timed tick");
		timing.engines = step.tick_ms;
	} else w.tick(DT);`));
}
if (captureState) {
	instrument("game", source => replace(source, "      if (timing) timing.tick = performance.now() - t0;", `      if (timing) timing.tick = performance.now() - t0;
      if (timing?.engines) {
        const names = w.call("record").records;
        timing.contacts = names.includes("physics.contacts") ? w.call("record", { name: "physics.contacts" }).value : null;
        const state = JSON.stringify(w.call("record", { name: "physics.bodies" }).value);
        let hi = 0x811c9dc5, lo = 0x9e3779b9;
        for (let i = 0; i < state.length; i++) {
          const ch = state.charCodeAt(i);
          hi = Math.imul(hi ^ ch, 16777619);
          lo = Math.imul(lo ^ ch, 2246822519);
        }
        timing.stateHash = [state.length, hi >>> 0, lo >>> 0];
      }`));
}

instrument("worker", source => {
	const timing = byPhysics ? "{ breakdown: g.tick >= 382 && g.tick < 545 }"
		: byEngine ? "{ breakdown: (g.tick >= 382 && g.tick < 545) || (g.tick >= 960 && g.tick < 1600) }" : "{}";
	source = replace(source, "  g.step(act);", `  const timing = ${timing}; g.step(act, timing);`);
	return replace(source, "  postMessage({ frame: { n,", `  const bugs = units.reduce((count, u) => count + Number(["bug", "big", "burst"].includes(u[1])), 0);
  const fire = timing.engines && bugs >= 300 && w.call("record").records.includes("fire.fires")
    ? w.call("record", { name: "fire.fires" }).value?.map(({ kind, detail, out }) => ({ kind, detail, out }))
    : undefined;
  ${byPhysics ? `let poseHash, phases;
  if (timing.engines && bugs >= 300) {
    const poses = w.view("physics.poses").values;
    const bits = new Uint32Array(poses.buffer, poses.byteOffset, poses.length);
    poseHash = 2166136261;
    for (const value of bits) poseHash = Math.imul(poseHash ^ value, 16777619) >>> 0;
    ${probePhysics ? 'phases = w.call("record", { name: "physics.a2_timing" }).value;' : ""}
  }` : ""}
  postMessage({ frame: { n, bugs, coreTick: timing.tick, engines: timing.engines, fire,${byPhysics ? " phases, poseHash," : ""}${captureState ? " contacts: timing.contacts, stateHash: timing.stateHash," : ""}`);
});
instrument("main", source => {
  source = replace(source, "worker.onmessage = e => {", `const gl = renderer.getContext(), debug = gl.getExtension("WEBGL_debug_renderer_info");
const profile = window.__a2Profile = { steps: [], draws: [], last: null,
  renderer: debug ? gl.getParameter(debug.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER) };
const inFront = () => document.visibilityState === "visible" && document.hasFocus();
worker.onmessage = e => {`);
  source = replace(source, "  before = frame, frame = d.frame, arrived = performance.now();", `  before = frame, frame = d.frame, arrived = performance.now();
  profile.last = { n: frame.n, bugs: frame.bugs, front: inFront() };
  if (frame.bugs >= 300${byEngine ? " && frame.engines" : ""}) profile.steps.push([arrived, frame.n, frame.bugs, frame.coreTick, frame.stats.engine, profile.last.front${byEngine ? ", frame.engines, frame.fire ?? []" : ""}${byPhysics ? ", frame.phases, frame.poseHash" : ""}${captureState ? ", frame.stateHash, frame.contacts" : ""}]);`);
  if (byEngine) return source;
  return replace(source, "  const now = performance.now();", `  const now = performance.now();
  if (frame.bugs >= 300) profile.draws.push([now, frame.n, inFront()]);`);
});
writeFileSync(path, html);
