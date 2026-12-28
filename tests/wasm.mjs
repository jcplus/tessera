import assert from "node:assert/strict";
import { dirname, join } from "node:path";
import { pathToFileURL } from "node:url";

const { createTessera } = await import(pathToFileURL(process.argv[2]));
const api = await createTessera();
assert.throws(() => api.open("world", { device: "gpu" }), /gpu requested/);
const world = api.open("world", { size: 33 });
try {
  assert.equal(world.call("devices").in_use, "cpu");
  assert.throws(() => world.call("world.load_engine", {path: "external.so"}), /WebAssembly/);
  world.call("physics.add", { position: [16, 4, 16] });
  assert(world.tick(0.05));
  const height = world.channel("terrain.height");
  assert.equal(height.size, 33);
  assert.equal(height.values.length, 33 * 33 * height.comps);
  height.values[5] = 2.5;
  assert.equal(world.channel("terrain.height").values[5], 2.5);
  assert.equal(world.channel("no.such"), null);
  // A volley: a thousand rays in one call.
  const rays = Array.from({ length: 1000 }, (_, i) => [i % 32, 9, (i * 7) % 32, .3, -1, .2]);
  world.call("world.raycast", { rays });
  const spent = [];
  for (let i = 0; i < 9; ++i) {
    const start = performance.now();
    const { hits, kinds } = world.call("world.raycast", { rays });
    spent.push(performance.now() - start);
    assert.equal(hits.length, 1000);
    assert(["ground", "body"].includes(kinds[hits[40][0]]));
  }
  console.log("1000 rays: " + spent.sort((a, b) => a - b)[4].toFixed(2) + " ms");
  const opts  = { out: "/map", formats: ["package"], incremental: true };
  const first = world.call("export", opts);
  assert.deepEqual(first.skipped, []);
  assert.equal(world.call("export", opts).skipped.length, first.files.length);
  const saved = world.call("save");
  world.call("physics.reset");
  world.call("load", { data: saved });
  assert.equal(world.call("physics.stats").total, 1);
  assert(world.call("export", { formats: ["obj"] }).files.some(f => f.path === "scene.obj"));
} finally {
  world.close();
}
assert.throws(() => world.tick(0.05), /closed/);

// Six ships in a rough sea.
const hull = [];
for (const [z, top, keel] of [[-.5, .78, .34], [-.2, 1, .55], [.2, .94, .5], [.4, .55, .2], [.5, .08, .04]])
  for (const [y, wide] of [[-.5, keel], [.5, top]]) for (const side of [-1, 1]) hull.push([side * 2.7 * wide, y * 3.6, z * 19]);
const sea = api.open("world", { size: 193 });
sea.call("channel", { name: "terrain.height", fill: -14 });
sea.call("hydro.fill", { x: 96, z: 96, level: 0 });
sea.call("hydro.edge", { side: "all", kind: "sea", level: 0 });
sea.call("weather.set", { wind_speed: 14, wind_dir: 1.2, rain: .6 });
sea.call("hydro.swell", { height: 2, period: 7, direction: 1.5 });
for (let i = 0; i < 6; ++i) sea.call("physics.add", { shape: "convex", points: hull, keel: 60, ballast: 1.2, streamline: .9, position: [30 + 25 * i, -.4, 60], velocity: [0, 0, 3] });
function median(times, work) {
  const spent = Array.from({ length: times }, () => { const start = performance.now(); work(); return performance.now() - start; });
  return spent.sort((a, b) => a - b)[times >> 1];
}
median(20, () => sea.tick(.05));
const step = Math.min(...[0, 1, 2].map(() => median(15, () => sea.tick(.05))));
console.log("six ships at sea, 193 m: " + step.toFixed(1) + " ms a step");
assert(step < 18, step);  // with room for a busy machine

// Only what is asked for, as numbers and not as text.
const shown = median(5, () => { sea.tick(.05), sea.call("present", { engines: ["hydro"] }); }) - step;
sea.call("present", { engines: ["weather"], meshes: ["raindrop"] });
const drops = sea.view("raindrop", "instances"), faces = sea.view("water", "indices");
assert(drops.count > 100 && drops.comps === 21 && drops.values instanceof Float32Array);
assert(faces.values instanceof Uint32Array && faces.values.length > 193 * 193 * 5);
console.log("the sea to draw: " + shown.toFixed(1) + " ms");
assert(shown < 20, shown);
assert.equal(sea.view("physics.poses").count, 6);
assert.equal(sea.view("water", "nothing"), null);

// The layer for three.js, on stand-ins that hold the numbers only.
class Attribute { constructor(array, comps) { this.array = array, this.itemSize = comps, this.needsUpdate = false; } }
class Geometry {
  attributes = {};
  index = null;
  getAttribute(name) { return this.attributes[name]; }
  setAttribute(name, a) { this.attributes[name] = a; }
  setIndex(a) { this.index = a; }
  dispose() {}
}
class Thing { constructor(geometry, material) { this.geometry = geometry, this.material = material, this.matrix = { elements: new Array(16).fill(0) }; } }
const THREE = {
  BufferAttribute: Attribute, InstancedBufferAttribute: Attribute, BufferGeometry: Geometry, Mesh: Thing,
  Group: class { children = new Set(); add(o) { this.children.add(o); } remove(o) { this.children.delete(o); } },
  InstancedMesh: class extends Thing {
    constructor(g, m, room) { super(g, m), this.instanceMatrix = new Attribute(new Float32Array(room * 16), 16); }
    dispose() {}
  }
};
const { createView, LAMP } = await import(pathToFileURL(join(dirname(process.argv[2]), "three.mjs")));
const view = createView(THREE, sea, { material: told => told.name });
const find = name => [...view.group.children].find(o => o.material === name);
view.update();
const water = find("water"), rain = find("raindrop"), body = find("physics");
assert.equal(rain.count, sea.view("raindrop", "instances").count);
const before = body.geometry.getAttribute("position").array.slice(), index = body.geometry.index;
sea.tick(.05), view.update();
const after = sea.view("physics", "positions").values.slice(), at = body.geometry.getAttribute("position").array;
assert.deepEqual(at, after);
assert.equal(body.geometry.index, index);  // no need to lay it anew
view.blend(0);
before.forEach((v, i) => assert(Math.abs(at[i] - v) < 1e-5));
// The sea too starts from where each vertex was, though the hulls now cut it elsewhere.
const level = sea.view("water", "positions").values.slice();
const low = water.geometry.getAttribute("position").array.slice();
assert(low.some((v, i) => Math.abs(v - level[i]) > .02) && low.every((v, i) => Math.abs(v - level[i]) < 1.5));
view.blend(.5);
at.forEach((v, i) => assert(Math.abs(v - (before[i] + after[i]) / 2) < 1e-4));
// A lamp on a ship goes with it, blended the same way.
const ship = sea.call("record", { name: "physics.bodies" }).value[0].id;
sea.call("physics.lamp", { id: ship, at: [0, 4, 0] });
view.update({ engines: ["physics"] });
const hung = view.lamps.slice(0, 3);
sea.tick(.05), view.update({ engines: ["physics"] });
const gone = view.lamps.slice(0, 3);
assert(view.lamps.length === LAMP && view.lamps[13] === ship);
assert.deepEqual([...gone], [...sea.view("", "lamps").values.slice(0, 3)]);
view.blend(0);
assert(Math.hypot(...hung.map((v, i) => v - gone[i])) > 1e-4 && hung.every((v, i) => Math.abs(view.lamps[i] - v) < 1e-5));
// A pitched and rolled one is drawn where its mounts are told to be, half way
// between two turns too. At the middle of the map the ground does not curve away.
const fly = place => sea.call("render.submit", { clear: true, crafts: [{ craft: "missile", x: 96, y: 50, z: 96, scale: 2, ...place }] }).crafts[0].mounts[0];
const nozzle = m => { const e = find("craft.0").instanceMatrix.array, p = m.at.map((v, i) => (v - [96, 50, 96][i]) / 2); return [0, 1, 2].map(r => e[r] * p[0] + e[r + 4] * p[1] + e[r + 8] * p[2] + e[r + 12]); };
const close = (a, b) => a.forEach((v, i) => assert(Math.abs(v - b[i]) < 1e-4, `${a} is not ${b}`));
const flat = fly({});
view.update({ engines: ["render"] }), close(nozzle(flat), flat.at);
const up = fly({ yaw: 30, pitch: 80, roll: 45 });
view.update({ engines: ["render"] }), close(nozzle(flat), up.at);
const far = fly({ yaw: 30, pitch: 100, roll: 45 }), mid = fly({ yaw: 30, pitch: 90, roll: 45 });
fly({ yaw: 30, pitch: 100, roll: 45 }), view.update({ engines: ["render"] }), close(nozzle(flat), far.at);
view.blend(.5), close(nozzle(flat), mid.at);
sea.call("render.clear");
view.update({ engines: ["render"] });
sea.call("weather.set", { rain: 0 });
view.update({ engines: ["weather"] });
assert.equal(find("raindrop"), undefined);
assert.equal(find("water"), water);
sea.close();

// Meshes in pieces: at its finest every triangle is there once, each coarser
// degree has fewer and only corners of the mesh, and parts go by their size.
const { piecesOf, coarserOf, STEP } = await import("../engines/render/live/sheets.mjs");
{
  const positions = [], normals = [], indices = [];
  // Balls, large and small, strewn over a wide floor, and one bar longer than any cell.
  const ball = (x, y, z, r) => { const n = 12, first = positions.length / 3;
    for (let j = 0; j <= n; ++j) for (let i = 0; i < n; ++i) { const a = j * Math.PI / n, b = i * 2 * Math.PI / n, w = [Math.sin(a) * Math.cos(b), Math.cos(a), Math.sin(a) * Math.sin(b)]; positions.push(x + r * w[0], y + r * w[1], z + r * w[2]), normals.push(...w); }
    for (let j = 0; j < n; ++j) for (let i = 0; i < n; ++i) { const p = first + j * n + i, q = first + j * n + (i + 1) % n; indices.push(p, q, p + n, q, q + n, p + n); } };
  for (let i = 0; i < 40; ++i) ball(i % 8 * 25, 1, Math.floor(i / 8) * 25, i % 2 ? .2 : 3);
  const first = positions.length / 3; positions.push(0, 0, 0, 300, 0, 0, 300, .1, 0), normals.push(0, 0, 1, 0, 0, 1, 0, 0, 1), indices.push(first, first + 1, first + 2);
  const P = new Float32Array(positions), N = new Float32Array(normals), I = new Uint32Array(indices), { indices: out, pieces } = piecesOf(P, N, I, { grids: [.05, .5] });
  const sorted = a => Array.from({ length: a.length / 3 }, (_, i) => a.slice(i * 3, i * 3 + 3).join()).sort();
  assert.equal(pieces.count, I.length), assert.deepEqual(sorted(out.slice(0, pieces.count)), sorted(I));
  const sum = [0, 0, 0]; let all = 0;
  for (let i = 0; i < pieces.rows.length; i += pieces.each) {
    const [x, y, z, r] = pieces.rows.slice(i, i + 4);
    for (const g of [0, 1, 2]) {
      const row = pieces.rows.slice(i + 4 + g * STEP, i + 4 + (g + 1) * STEP), end = row[STEP - 1]; sum[g] += end - row[0], g || (all += end - row[0]);
      assert(row.every((v, k) => !k || v >= row[k - 1]), "larger parts come first");
      for (let k = row[0]; k < end; ++k) { const v = out[k] * 3; assert(Math.hypot(P[v] - x, P[v + 1] - y, P[v + 2] - z) <= r + (g ? 1 : 1e-3), "a piece holds what it draws"); }
    }
  }
  assert.equal(all, I.length), assert(sum[1] < sum[0] && sum[2] < sum[1] * .8);
  const skin = coarserOf(P, N, I); assert(skin.pieces.whole && skin.pieces.count === I.length), assert.deepEqual([...skin.indices.slice(0, I.length)], [...I]);
}
