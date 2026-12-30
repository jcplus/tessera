// The hydro engine on its own thread: it sends what its channels hold, a frame at a time.
// One cell of the engine is a metre; other sizes run as models by Froude's law.
import { createTessera } from "../../build/wasm/host.mjs";
import { SCENES, FRAME, startOf, forcesAt, forceDepth } from "./scenes.mjs";

const TICK = 1 / 40;
let run, w, s, N, L, clock, bed, t, due;

function open(runtime, id) {
	s = SCENES.find(x => x.id === id), N = s.nodes, L = s.span / (N - 1), clock = Math.sqrt(L), t = due = 0;
	const start = startOf(s), depth = start.depth.map(v => v / L), motion = new Array(N * N * 4).fill(0);
	bed = start.bed.map(v => v / L);
	for (let k = 0; k < N * N; ++k) for (const [c, on, last] of [[0, 1, k % N === N - 1], [1, N, k >= N * N - N]]) {
		if (last || !(depth[k] > 0) || !(depth[k + on] > 0)) continue;
		const v = (start.speed[2 * k + c] + start.speed[2 * (k + on) + c]) / 2 / clock;
		motion[2 * k + c] = v, motion[2 * (N * N + k) + c] = v * Math.min(depth[k], depth[k + on]);
	}
	w?.close(), w = runtime.open("hydro", { size: N, seed: 7, device: "cpu" });
	for (const [name, comps, values] of [["terrain.height", 1, bed], ["hydro.depth", 1, depth]]) w.call("channel", { name, comps, values: Array.from(values) });
	w.call("edge", { side: "all", kind: "wall" }), w.call("bed", { roughness: Math.min(.3, s.manning * L ** (-1 / 6)) }), w.call("simulate", { seconds: 0 });
	if (s.swell) { const saved = w.call("save"); saved.engines.motion = motion, w.call("load", { data: saved }); }
}

function step() {
	const dt = FRAME * s.rate, f = forcesAt(s, t, dt), d = w.channel("hydro.depth").values;
	for (let j = 0, k = 0; j < N; ++j) for (let i = 0; i < N; ++i, ++k) d[k] = forceDepth(f, s.span, bed[k] * L, d[k] * L, i * L, j * L) / L;
	due += dt / clock;
	const ticks = Math.floor(due / TICK + 1e-9);
	if (ticks) w.call("simulate", { seconds: ticks * TICK }), due -= ticks * TICK;
	t += dt;
}

function send(ms) {
	w.call("surface");
	const out = { run, time: t, ms, L, clock, bed: bed.slice() }, away = [out.bed.buffer];
	for (const [key, name] of [["depth", "hydro.depth"], ["foam", "hydro.foam"], ["current", "hydro.current"], ["shift", "hydro.surface"], ["shore", "hydro.shore"]]) {
		const v = w.channel(name)?.values;
		if (v) out[key] = v.slice(), away.push(out[key].buffer);
	}
	postMessage(out, away);
}

let runtime;
self.onmessage = async ({ data }) => {
	try {
		if (data.id) {
			run = data.run;
			runtime ??= await createTessera({ wasmBinary: data.wasm, locateFile: f => f, instantiateWasm: (imports, done) => { WebAssembly.instantiate(data.wasm, imports).then(r => done(r.instance, r.module), e => postMessage({ error: String(e) })); return {}; } });
			open(runtime, data.id);
			for (let k = 0; k < (data.lead ?? 0) / FRAME; ++k) step();
			send(0);
		} else { const from = performance.now(); step(), send(performance.now() - from); }
	} catch (error) { postMessage({ error: error.stack ?? String(error) }); }
};
