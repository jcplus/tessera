import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createTessera } from "../../build/wasm/host.mjs";

const paths = process.argv.slice(2);
assert.equal(paths.length, 2, "usage: node tools/a2-physics/verify-ground.mjs BEFORE.wasm AFTER.wasm");
const from = async path => {
	const wasm = new WebAssembly.Module(readFileSync(path));
	return createTessera({ instantiateWasm(imports, ready) {
		const instance = new WebAssembly.Instance(wasm, imports);
		ready(instance, wasm);
		return instance.exports;
	} });
};
const engines = await Promise.all(paths.map(from));

function groundTrace(engine, edits = true) {
	const size = 33;
	const w = engine.open("world", { size, seed: 7, device: "cpu" });
	try {
		const terrain = Array.from({ length: size * size }, (_, i) => {
			const x = i % size, z = Math.floor(i / size);
			return .03 * x + .06 * z + ((x + 2 * z) % 3 - 1) * .12;
		});
		w.call("terrain.set", { heights: terrain });
		const turn = [0, 0, Math.sin(.16), Math.cos(.16)];
		for (const [position, body] of [
			[[7.4, 2.9, 10.45], { size: [1.1, .8, .9], rotation: turn, velocity: [1.3, 0, 1.05] }],
			[[18.2, 4, 19.8], { size: [4, .8, 3], rotation: turn, velocity: [.4, 0, -.3] }],
			[[.15, 2.6, 5.7], { shape: "sphere", radius: .43, velocity: [-.2, 0, .6] }],
			[[26.5, 4.2, 24.1], { shape: "capsule", height: 1.1, radius: .36, rotation: turn }],
		])
			w.call("physics.add", { position, ...body });
		const trace = [];
		for (let tick = 0; tick < 125; ++tick) {
			if (edits && (tick === 47 || tick === 79))
				w.call("terrain.set", { heights: terrain.map(h => h + (tick === 47 ? -1.4 : .6)) });
			w.tick(.025);
			const keys = w.call("record").records;
			const contacts = keys.includes("physics.contacts") ? w.call("record", { name: "physics.contacts" }).value : [];
			trace.push({ bodies: w.call("record", { name: "physics.bodies" }).value, contacts });
		}
		return trace;
	} finally {
		w.close();
	}
}

const [before, after] = engines.map(engine => groundTrace(engine));
assert.deepEqual(after, before);
const touched = rows => new Set(rows.flatMap(r => r.contacts).filter(c => c.with === "ground").map(c => c.body));
assert.equal(touched(after).size, 4);
const unchanged = groundTrace(engines[1], false);
assert.deepEqual(after.slice(0, 47), unchanged.slice(0, 47));
assert.notDeepEqual(after[90].bodies, unchanged[90].bodies);
console.log(JSON.stringify({ steps: after.length, bodiesWithGroundContact: touched(after).size, terrainEditedAtSteps: [48, 80], exactMatch: true }));
