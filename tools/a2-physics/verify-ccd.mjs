import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createTessera } from "../../build/wasm/host.mjs";

const inputs = process.argv.slice(2);
assert.equal(inputs.length, 2, "usage: node tools/a2-physics/verify-ccd.mjs BEFORE.wasm AFTER.wasm");
const engines = await Promise.all(inputs.map(path => {
	const module = new WebAssembly.Module(readFileSync(path));
	return createTessera({ instantiateWasm(imports, ready) {
		const instance = new WebAssembly.Instance(module, imports);
		ready(instance, module);
		return instance.exports;
	} });
}));

function trace(engine, target) {
	const w = engine.open("world", { size: 65, seed: 7, device: "cpu" });
	try {
		w.call("channel", { name: "terrain.height", fill: 0 });
		// Repeated x bounds exercise order ties; these fixtures remain outside the probe's path.
		for (let i = 0; i < 14; ++i)
			w.call("physics.add", { position: [24 + (i % 3), 4, 35 + i], size: [1,1,1], pinned: true });
		if (target === "body")
			w.call("physics.add", { position: [31, 5, 20], size: [1, 3, 3], pinned: true });
		const hit = w.call("physics.add", { shape: "sphere", radius: .12,
			position: target === "ground" ? [25, 5, 20] : [18, 5, 20],
			velocity: target === "ground" ? [4, -45, 0] : [56, 0, 0] }).id;
		const steps = [];
		for (let n = 0; n < 10; ++n) {
			w.tick(.05);
			const names = w.call("record").records;
			steps.push({ bodies: w.call("record", { name: "physics.bodies" }).value,
				contacts: names.includes("physics.contacts") ? w.call("record", { name: "physics.contacts" }).value : [] });
		}
		return { hit, steps };
	} finally {
		w.close();
	}
}

for (const target of ["air", "body", "ground"]) {
	const [before, after] = engines.map(e => trace(e, target));
	assert.deepEqual(after, before);
	const contacts = after.steps.flatMap(s => s.contacts).filter(c => c.body === after.hit || c.id === after.hit);
	assert(target === "air" ? contacts.length === 0 : contacts.some(c => c.with === target));
	console.log(JSON.stringify({ target, steps: after.steps.length, contacts: contacts.length, exactMatch: true }));
}
