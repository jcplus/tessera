import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import { createTessera } from '../../build/wasm/host.mjs';
const [before, after, test] = process.argv.slice(2);
const builds = [before, after];
if (!before || !after || (test && test !== "--joint"))
	throw new Error("usage: node tools/a2-physics/verify-boxes.mjs BEFORE.wasm AFTER.wasm [--joint]");
const engines = await Promise.all(builds.map(path => createTessera({ wasmBinary: readFileSync(path) })));
const angle = a => [0, Math.sin(a/2), 0, Math.cos(a/2)];
function exercise(eng, turn, joint) {
	const world = eng.open('world', {size:65,seed:7,device:"cpu"});
	try {
		world.call("channel",{name:"terrain.height",fill:0});
		world.call("physics.add",{size:[1.4,5,3],position:[31,3,32],rotation:angle(turn),pinned:true});
		const moving = world.call("physics.add", {
			size: [1.4, 1, 1.2], position: [joint ? 29.65 : 27, 3.2, 31.4],
			rotation: angle(turn + .21), velocity: joint ? [2, 0, 1] : [8, 0, .2],
		});
		if (joint)
			world.call("physics.constrain", { type: "hinge", a: moving.id, anchor: [28.8, 3.2, 31.4], axis: [0, 1, 0] });
		const trace=[];
		for(let i=0;i<35;i++){
			world.tick(.025);
			const bodies=world.call("record",{name:"physics.bodies"}).value;
			const rows=world.call("record").records;
			const contacts=rows.includes("physics.contacts") ? world.call("record",{name:"physics.contacts"}).value : [];
			trace.push({bodies,contacts});
		}
		return trace;
	} finally { world.close(); }
}
const checks = [];
const joint = test === "--joint";
for (const yaw of joint ? [.26] : [0, .26, .91, Math.PI / 2]) {
	const [old, next] = engines.map(e => exercise(e, yaw, joint));
	assert.deepEqual(next,old);
	const c=next.flatMap(x=>x.contacts).filter(x=>x.with==="body");
	assert(c.length>0);
	const turns = new Set(next.map(x => JSON.stringify(x.bodies[1].rotation))).size;
	if (joint) assert(turns > 1);
	checks.push({ yaw, joint, steps: next.length, contacts: c.length, rotationSamples: turns, matches: true });
}
console.log(JSON.stringify(checks));
