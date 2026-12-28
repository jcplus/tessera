import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { runInNewContext, Script } from "node:vm";
import { RELAY, TOUR } from "./scene.mjs";
import { mountCampaign } from "./campaign.mjs";

const packed = readFileSync(new URL("../mistborne-depths.html", import.meta.url), "utf8");
const part = id => Buffer.from(packed.match(new RegExp(`id="m-${id}">([^<]+)</script>`))[1], "base64");
const mist = part("mist").toString();
assert.equal(mist, readFileSync(new URL("./mistborne.fragment", import.meta.url), "utf8"));
assert.equal(part("campaign").toString(), readFileSync(new URL("./campaign.mjs", import.meta.url), "utf8"));
assert.ok(WebAssembly.validate(part("wasm")));
for (const [,, program] of mist.matchAll(/<script([^>]*)>([\s\S]*?)<\/script>/g))
	new Script(program);

const route = mist.split("// mistborne/route.mjs")[1].split("// mistborne/mist.js")[0];
const { start, interact, tick, stations, move } = runInNewContext(route + "\n({ start, interact, tick, stations, move })");
const state = start();
assert.equal(interact(state), "far");
for (const [index, station] of stations.entries()) {
	const paths = [
		[[0, -14]],
		[[0, -16], [40, -16]],
		[[41, -16], [41, -57]],
		[[42, -59], [2, -59]],
	];
	for (const [x, z] of paths[index]) {
		for (let i = 0; i < 500 && Math.hypot(x - state.x, z - state.z) > 0.12; ++i)
			move(state, Math.max(-0.12, Math.min(0.12, x - state.x)), Math.max(-0.12, Math.min(0.12, z - state.z)));
	}
	assert.ok(Math.hypot(station.x - state.x, station.z - state.z) <= 3.4, station.name);
	if (index === 3) {
		assert.equal(interact(state), "won");
		break;
	}
	assert.equal(interact(state), "listen");
	for (let hit = 0; hit <= index; ++hit) {
		const period = 2.55 - index * 0.32;
		tick(state, period * (hit === 0 ? 0.72 : 1));
		assert.equal(interact(state), hit === index ? "linked" : "hit");
	}
}
const timed = start();
tick(timed, 210);
assert.equal(timed.mode, "lost");

const events = new Map();
const nodes  = new Map();
const frame  = { contentWindow: {}, focus() {}, remove() { this.removed = true; } };
const doc = {
	getElementById(id) {
		if (!nodes.has(id))
			nodes.set(id, { hidden: true, style: {}, addEventListener: (_, fn) => events.set(id, fn) });
		return nodes.get(id);
	},
	createElement: () => frame,
	body: { append() {} },
};
const host = {
	addEventListener: (name, fn) => events.set(name, fn),
	removeEventListener: name => events.delete(name),
};
let boots = 0;
const mission = mountCampaign(mist, () => ++boots, doc, host);
for (const code of ["Digit1","Digit1","Numpad0","Digit0","Numpad1","Digit0"]) {
	assert.ok(mission.selectWeapon({code}));
	assert.equal(host.weaponDrawn,code.endsWith("1"));
}
assert.ok(!mission.selectWeapon({code:"Digit1",metaKey:true}));
assert.ok(!mission.selectWeapon({code:"Digit1",repeat:true}));
assert.equal(host.weaponDrawn,false);
const relay = (message, source = frame.contentWindow) => events.get("message")?.({ data: { mistRelay: message }, source });
relay("ready", {});
mission.interact();
assert.equal(boots, 0);
relay("lit");
mission.interact();
assert.equal(boots, 0);
relay("ready");
relay("search");
mission.interact();
assert.equal(boots, 0);
relay("lit");
relay("ready");
events.get("mission-action")();
relay("enter");
mission.interact();
assert.equal(boots, 1);
assert.ok(frame.removed);
assert.equal(nodes.get("world").hidden, false);
mission.updateRelay([RELAY.x, 30, RELAY.z], 0, RELAY);
assert.ok(nodes.get("mission-action").hidden);
const point = TOUR.find(([x, z]) => Math.hypot(x - RELAY.x, z - RELAY.z) < RELAY.reach);
assert.ok(point, "relay must be reachable from the existing tour");
mission.updateRelay([point[0], RELAY.y, point[1]], 0, RELAY);
assert.equal(nodes.get("mission-action").hidden, false);
events.get("mission-action")();
assert.match(nodes.get("objective").textContent, /回传成功/);
assert.ok(nodes.get("mission-action").hidden);
console.log("Packed WASM, original Mistborne route, descent gate and return signal passed.");

const compiled = [];
const bootSource = packed.match(/<script type="module">([\s\S]*?)<\/script>/)[1]
	.replace('await import(url(text("campaign")))', '({ mountCampaign: (_mist, boot) => boot() })')
	.replace("await import(url(main));", "parseMain(main);");
const controls = new Map();
await runInNewContext(`(async () => {${bootSource}\nawait globalThis.depths;})()`, {
	Blob,
	Response,
	DecompressionStream,
	TextDecoder,
	atob,
	requestAnimationFrame: callback => callback(),
	URL: {
		createObjectURL(parts) {
			const i = compiled.push(parts);
			return `blob:test/${i}`;
		},
	},
	document: {
		getElementById(id) {
			if (id.startsWith("m-"))
				return { textContent: part(id.slice(2)).toString("base64") };
			if (!controls.has(id))
				controls.set(id, {});
			return controls.get(id);
		},
	},
	parseMain: source => {
		assert.equal((source.match(/start\("blob:test\//g) ?? []).length, 3);
	},
});
assert.notEqual(controls.get("stage")?.textContent, "加载失败", controls.get("detail")?.textContent);
assert.equal(compiled.length, 14);
for (const worker of compiled.slice(-3))
	new Script(await worker.text());
console.log("Packed boot linked all three workers and their generated scripts compile.");

// Exercise the input code shipped in each floor without a pointer-lock API.
const lower = part("main").toString();
assert.equal(lower,readFileSync(new URL("./main.mjs",import.meta.url),"utf8"));
for (const upper of [true,false]) {
	const handlers = {};
	const canvas = { addEventListener(type, fn) { handlers["on"+type] = fn; } };
	const state = {
		canvas, c2: canvas, gestures: new Map(), view: {yaw: 0,pitch: 0}, drag: null,
		desired: 0, tilt: 0, paused: false, nearby: true, s2: {mode: "walk"},
		wake() {}, clamp: Math.min, act() { taps++; },
	};
	let taps = 0;
	const code = upper
		? mist.slice(mist.indexOf("const free = () => !paused"),mist.indexOf("  function walk(dt2)"))
		: lower.slice(lower.indexOf("function endDrag("),lower.indexOf('canvas.addEventListener("wheel"'));
	runInNewContext(code,state);
	const yaw = () => upper ? state.desired : state.view.yaw;
	const send = (type,x,buttons,button = 0) => (upper ? canvas : handlers)["onpointer"+type]({
		pointerType: "mouse", pointerId: 1, clientX: x, clientY: 10, timeStamp: x, button, buttons,
	});
	send("move",5,0);
	send("down",5,2,2);
	send("move",20,2);
	assert.equal(yaw(),0);
	send("down",25,1);
	send("move",55,1);
	const moved = yaw();
	assert.ok(Math.abs(moved) > 0);
	send("up",55,0);
	send("move",65,0);
	assert.equal(yaw(),moved);
	assert.equal(taps,0);
	send("down",70,1);
	send("leave",80,1);
	send("move",100,1);
	assert.equal(yaw(),moved);
	send("down",105,1);
	send("up",105,0);
	assert.equal(taps,upper ? 1 : 0);
}
console.log("Mouse: left drag, release, leave, hover, right button and station click passed.");
