import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createTessera } from "../../build/wasm/host.mjs";
import { createGame } from "../../demo/run/game.mjs";

const from = async path => {
	const wasm = new WebAssembly.Module(readFileSync(path));
	return createTessera({ instantiateWasm(imports, ready) {
		const instance = new WebAssembly.Instance(wasm, imports);
		ready(instance, wasm);
		return instance.exports;
	} });
};
const engine = await from(process.argv[2]);
const world = engine.open("world");
try {
	const game = createGame(world);
	const counts = {};
	let min = Infinity, max = 0;
	for (let n = 1; n <= 545; ++n) {
		game.step();
		if (n < 383)
			continue;
		const bugs = [...game.units.values()].filter(u => ["bug", "big", "burst"].includes(u.kind)).length;
		min = Math.min(min, bugs);
		max = Math.max(max, bugs);
		const { value } = world.call("record", { name: "physics.a2_ground" });
		for (const [key, count] of Object.entries(value))
			counts[key] = (counts[key] ?? 0) + count;
	}
	assert(min >= 300);
	console.log(JSON.stringify({ ticks: 163, bugs: [min, max], ...counts }, null, 2));
} finally {
	world.close();
}
