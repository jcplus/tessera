import { expression } from "./expression.mjs";
import { carryRig } from "./carry.mjs";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { runDoll } from "./doll.mjs";

const parts = await runDoll(true);
const panels = parts.filter(p => p.fabric);
const names = parts.map(p => p.name);
assert.equal(new Set(names).size,parts.length);
assert.deepEqual(new Set(panels.map(p => p.fabric)),new Set(["jersey","denim","leather"]));
assert.ok(!names.some(n=>/receiver|sheath|cutter|pauldron/.test(n)));
for (const name of ["face.sclera","face.cilia","face.teeth","face.tongue","face.cavity","face.form","face.amber","roots","headband","fringe","face.neck","collar.1","jacket.zip","jacket.hem0","holster","emitter","trousers.L.loopLow","trousers.L.loopTop","trousers.R.cargo","trousers.R.seam0","glove.L.dart0","boot.R.lace2","sole.L.1"])
	assert.ok(names.includes(name),name);
for (const part of parts) {
	assert.equal(part.positions.length,part.normals.length);
	assert.equal(part.positions.length,part.colors.length);
	assert.ok(part.positions.every(Number.isFinite));
	assert.ok(part.indices.every(i => i < part.positions.length/3));
	assert.ok(part.normals.every(Number.isFinite),part.name);
}
assert.ok(!names.includes("people.hair"));
assert.ok(!names.some(name=>name.startsWith("braid.")));
assert.ok(parts.find(p=>p.name==="face.amber").colors.some((v,i,c)=>i%3===0 && v>.8 && c[i+1]>.4 && c[i+2]<.3));
const crown = parts.find(p=>p.name==="face.form").positions;
const heights = crown.filter((_,i)=>i%3===1);
assert.ok(Math.max(...heights)>1.26 && Math.max(...heights)<1.34 && Math.min(...heights)>1,"head bind axes");
const source = readFileSync(new URL("mistborne.fragment",import.meta.url),"utf8");
const section = (a,b) => source.slice(source.indexOf(a),source.indexOf(b,source.indexOf(a)));
const code = section("  var __defProp","  // mistborne/ink.js")
	+ section("  // mistborne/motion.mjs","  // mistborne/walker.js")
	+ section("function walker(scene2)", "  // mistborne/water.js")
	+ "\nwalker(new three_module_min_exports.Scene())";
const parent = {explorerParts:parts,carryRig,expression};
const rig = runInNewContext(code,{parent,console,TextDecoder,TextEncoder,URL,Blob,performance});
const meshes = rig.root.children.filter(m => m.isSkinnedMesh);
assert.equal(meshes.length,parts.length);
for (const mesh of meshes) {
	if (/^(face\.|fringe$|roots$|headband$)/.test(mesh.name))
		assert.ok(mesh.material.isMeshBasicMaterial && !mesh.material.transparent,mesh.name);
	else
		assert.ok(mesh.material.isMeshStandardMaterial,mesh.name);
}
const coords = name=>meshes.find(m=>m.name===name).geometry.attributes.position.array.slice();
assert.ok(!names.includes("face.lids") && !names.includes("face.lips"));
const skin = parts.find(p=>p.name==="face.form");
const neutral = coords(skin.name);
assert.equal(skin.channel,"Blink+Speak");
assert.equal(skin.morph.length,2*neutral.length);
// A single connected surface, including all vertices moved by either key.
const links = Array.from({length:neutral.length/3},()=>[]);
for (let j=0;j<skin.indices.length;j+=3) {
	const [a,b,c] = skin.indices.subarray(j,j+3);
	links[a].push(b,c);
	links[b].push(a,c);
	links[c].push(a,b);
}
const seen = new Set([0]);
for (const v of seen)
	for (const id of links[v]) seen.add(id);
assert.equal(seen.size,links.length);
rig.pose(2.7,.03,0,false);
const blink = coords(skin.name);
parent.depths = {speech:.1};
rig.pose(3,.03,0,false);
const talk = coords(skin.name);
rig.pose(2.7,.03,0,false);
const both = coords(skin.name);
assert.notDeepEqual(blink,neutral);
assert.notDeepEqual(talk,neutral);
assert.ok(both.every((v,i)=>Math.abs(v-blink[i]-talk[i]+neutral[i])<1e-6));
parent.depths.speech = 2.4;
rig.pose(3.1,.03,0,false);
assert.deepEqual(coords(skin.name),neutral);
console.log("Continuous face:",seen.size,"connected vertices; blink, speech, combined and reset passed.");
const sample = () => {
	rig.root.updateMatrixWorld(true);
	const mesh = meshes.find(m => m.name === "boot.L.1");
	mesh.skeleton.update();
	return mesh.getVertexPosition(0,rig.root.position.clone()).toArray();
};
const weapon = meshes.find(m=>m.name==="emitter").geometry.attributes.position;
const seated = weapon.array.slice();
parent.weaponDrawn = true;
rig.pose(.4,.4,0,false);
assert.ok(weapon.array[1] > seated[1]+.1);
rig.pose(.7,.3,0,false);
assert.ok(weapon.array.every(Number.isFinite));
assert.notDeepEqual(weapon.array,seated);
parent.weaponDrawn = false;
rig.pose(1.4,.7,0,false);
assert.ok(weapon.array.every((x,i)=>Math.abs(x-seated[i])<1e-5));
const idle = sample();
rig.pose(.1,.1,.45,true);
assert.notDeepEqual(sample(),idle);
assert.ok(rig.jump());
rig.pose(.26,.16,.72,true);
rig.pose(.42,.16,.72,true);
assert.ok(rig.airborne);
assert.ok(sample().every(Number.isFinite));
console.log("Upper gait and jump:",parts.length,"independent meshes,",meshes[0].skeleton.bones.length,"drivers");
const timeout = globalThis.setTimeout;
let next;
globalThis.setTimeout = fn => { next = fn; };
let frame;
globalThis.postMessage = data => { frame = data; };
await runDoll();
const face = frame.parts.find(p=>p.name.endsWith(".face.form"));
assert.equal(face.film.length,face.positions.length/3);
assert.ok(face.film.every(value=>value===-1));
assert.ok(!frame.parts.find(p=>p.name.endsWith(".jacket.1")).film);
const home = frame.parts.find(p => p.name.endsWith(".jacket.1")).positions;
for (const [i,clip] of ["run","roll_left","roll_right","roll_ahead","backstep"].entries()) {
	globalThis.onmessage({data:{clip,once:i+1,eye:[0,1,3],air:[0,0]}});
	next();
	const mount = frame.parts.find(p => p.name.endsWith(".jacket.1"));
	assert.ok(mount.positions.every(Number.isFinite),clip);
	assert.notDeepEqual(mount.positions,home);
	assert.equal(frame.parts.length,parts.length);
}
console.log("Lower WASM: run, left/right/forward roll, backstep, jacket deformation passed.");

for (const hair of [1,0]) {
	globalThis.onmessage({data:{clip:"idle",hair,eye:[0,1,3],air:[0,0]}});
	next();
	assert.equal(frame.parts.some(p=>p.name.endsWith(".headband")),hair===0);
	assert.ok(frame.parts.some(p=>p.name.endsWith(".face.form") && p.indices?.length));
}
globalThis.setTimeout = timeout;
const drawn = await runDoll(true,1);
for (const name of ["holster","emitter","fingers.L"]) {
	const a = parts.find(p=>p.name===name).positions;
	const b = drawn.find(p=>p.name===name).positions;
	if (name==="holster")
		assert.deepEqual(a,b);
	else
		assert.notDeepEqual(a,b);
}
console.log("Draw, clearance, return and independent thigh socket passed.");
