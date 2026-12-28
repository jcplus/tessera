// Runs the world: the place, its water, its air, and the body she moves with.
import { createTessera } from "../../build/wasm/host.mjs";
import { sheetsOf, wearOf, packedWays, piecesOf } from "../../engines/render/live/sheets.mjs";
import { YEARS, build, enter, swim, poses, DT, TALL, GIRL } from "./scene.mjs";

const T = await createTessera(), w = T.open("world");
const say = (say, done = 0, total = 0, detail = "") => postMessage({ say, done, total, detail });
const scene = build(w, say);

// Paces at which her feet do not slip: the metres of one stride over its time.
const PACE = [0, 1.5, 2.7, 4];
const pace = PACE.map(speed => { const m = w.call("people.motion", { body: GIRL, speed }); return { clip: m.clip, speed: speed ? m.stride / m.seconds : 0 }; });

// The bodies as the engine draws them, each taken alone at the origin. What is
// built into the place never moves: it goes over in one piece for each surface.
say("形体");
const shelf = T.open("world", { size: 17 });
const list = w.call("record", { name: "physics.bodies" });
const records = new Map((list.value ?? list).map(b => [b.id, b]));
const built = new Map(), shapes = [];
const lay = (role, body, still) => {
  shelf.call("physics.reset"), shelf.call("physics.add", { ...body, ...(still ? { pinned: true } : { position: [0, 0, 0], rotation: undefined }) });
  shelf.call("present", { engines: ["physics"] });
  const positions = shelf.view("physics", "positions").values, indices = shelf.view("physics", "indices").values;
  if (!still) return { positions: positions.slice(), indices: indices.slice() };
  const all = built.get(role) ?? built.set(role, { positions: [], indices: [] }).get(role), first = all.positions.length / 3;
  for (const v of positions) all.positions.push(v);
  for (const v of indices) all.indices.push(v + first);
};
const shapeCount = scene.ids.length + scene.scenery.length;
const reportShape = i => {
	if (i % 32 === 0 || i === shapeCount)
		say("形体", i, shapeCount, "场景对象");
};
scene.ids.forEach((id, i) => {
	reportShape(i);
  const role = scene.roles[i];
  // Drawn as what lives in it.
  if (role === "grub" || role === "jelly" || role === "none") return;
  const { shape, size, points, radius, height, material, position, rotation } = records.get(id), still = scene.pinned[i] && role !== "lamp", mesh = lay(role, { shape, size, points, radius, height, material, position, rotation }, still);
  if (mesh) shapes.push({ id, role, ...mesh });
});
for (const [i, { role, ...body }] of scene.scenery.entries()) {
	lay(role, body, true);
	reportShape(scene.ids.length+i+1);
}
for (const [role, { positions, indices }] of built) shapes.push({ id: 0, role, positions: new Float32Array(positions), indices: new Uint32Array(indices) });
shelf.close();
// Fittings are drawn as the engine gives them, tinted part by part.
w.call("present", { engines: ["fittings"] });
for (const role of ["steel", "rust", "paint"]) {
  const take = part => w.view("fittings." + role, part)?.values.slice(), colors = take("colors");
  if (!colors) continue;
  const most = [0, 1, 2].map(k => { let v = 0; for (let i = k; i < colors.length; i += 3) v = Math.max(v, colors[i]); return v; });
  const positions = take("positions"), normals = take("normals");
  shapes.push({ id: 0, role: "fitted_" + role, positions, normals, ...piecesOf(positions, normals, take("indices")), colors: colors.map((v, i) => v / most[i % 3]) });
}

function meshes(engines, more = {}) {
  const out = [];
  for (const m of w.call("present", { engines, ...more }).meshes) {
    if (!engines.includes(m.engine)) continue;
    const parts = {};
    for (const p of ["positions", "normals", "colors", "materials", "indices"]) if (m.parts[p]) parts[p] = w.view(m.name, p).values.slice();
    out.push({ name: m.name, engine: m.engine, parts });
  }
  return out;
}

const surfaceLabels = { concrete: "混凝土", floor: "地板", aggregate: "骨料", steel: "钢材", rust: "锈迹", silk: "丝质", knit: "针织物" };
const kinds = Object.keys(surfaceLabels);
const textures = {};
for (const [i, kind] of kinds.entries()) {
	say("材质", i, kinds.length, surfaceLabels[kind] + " · 1024 × 1024");
  const { size, span, relief } = w.call("render.texture", { kind, size: 1024 });
  textures[kind] = { size, span, relief, ...sheetsOf(w.view("render.texture").values) };
}
// Nothing here is made old at a stroke: each surface goes through its years in
// this air, one after another.

const worn = {};
for (const [i, [name, under, years]] of YEARS.entries()) {
	say("岁月", i, YEARS.length, surfaceLabels[name] + " · 模拟 " + years.years + " 年");
  const { id, size, cells } = w.call("grime.wear", years);
  worn[name] = wearOf(w.view("grime.wear").values, cells, size, under), w.call("grime.wear", { id, remove: true });
}
const heights = () => w.channel("terrain.height").values.slice();
// The ropes as the engine lays them, as fine as they are seen; the same ones stay the same mesh.
const ropeMake = new Map();
function ropes(withStrands) {
  const list = w.call("present", { engines: ["physics"], meshes: withStrands ? ["physics.ropes", "physics.feelers", "lamps"] : ["lamps"], ...(eye ? { eye: eye.at, pixel: eye.pixel } : {}) }).meshes.filter(m => m.name === "physics.ropes" || m.name === "physics.feelers");
  lamps = w.view("", "lamps")?.values.slice() ?? lamps, lampPoses = w.view("physics.poses").values.slice();
  return list.map(({ name, parts }) => {
    const take = p => w.view(name, p).values.slice(), make = [parts.indices, parts.colors, parts.materials].join(), whole = make !== ropeMake.get(name);
    ropeMake.set(name, make);
    return { name, positions: take("positions"), normals: packedWays(w.view(name, "normals").values), ...(whole ? { colors: take("colors"), materials: take("materials"), indices: take("indices") } : {}) };
  });
}

let due = performance.now(), costs = null, eye = null, lamps = new Float32Array(0), lampPoses = null, input = { dir: [0, 0], pace: 0 }, dodge = null, feet = null, girl = scene.girl, time = 0, n = 0, spent = 0, clear = null, wind = [0, 0];
onmessage = e => { if (e.data.input) input = e.data.input; if (e.data.eye) eye = e.data.eye; if (e.data.feet) feet = e.data.feet; if (e.data.dodge) dodge = { ...e.data.dodge, left: e.data.dodge.seconds }; };

say("传输");
postMessage({ start: { forms: scene.forms, shapes, textures, worn, still: w.channel("hydro.still")?.values.slice() ?? null, land: heights(), ground: meshes(["terrain"]), pace } });

// Those that crawl about on the floor.
const small = new Set(scene.forms.filter(f => f.rest === null).map(f => f.id));
// How the living forms bend now, and which way slime runs on them as they lie.
function living() {
  const out = {}, all = w.call("record", { name: "fauna.forms" }).value;
  for (const f of all) { const [u, a] = [f.up, f.ahead], l = u[2] * a[0] - u[0] * a[2]; out[f.of || -f.id] = { clip: f.clip, phase: f.phase, ...(f.breath ? { beat: f.beat, breath: f.breath } : {}), ...(f.strain?.some(v => v > 0.004) ? { strain: f.strain.map(v => +v.toFixed(3)) } : {}), ...(f.of ? {} : { at: f.position, ahead: f.ahead, up: f.up }), down: [-l, -u[1], -a[1]].map(v => +v.toFixed(2) || 0), ...(small.has(f.of) ? { floor: +Math.max(0.01, f.position[1]).toFixed(3) } : {}) }; }
  return out;
}
const laid = {};
// A table only when it is another than last time.
const fresh = name => { const v = w.view(name); if (!v || v.version === laid[name]) return null; laid[name] = v.version; return v.values.slice(); };
const values = name => { const v = w.view(name); return v?.count ? v.values.slice() : null; };
// A piece of a table that lies in rows of n cells, two numbers each.
const piece = (all, n, [i, j, wide, deep]) => { const out = new Float32Array(wide * deep * 2); for (let k = 0; k < deep; ++k) out.set(all.subarray(((j + k) * n + i) * 2, ((j + k) * n + i + wide) * 2), k * wide * 2); return out; };
// Webs go over whole once, and then only those that moved; slime, dust and acid on the ground only where they are other than before.
function grime() {
  const out = {}, plan = fresh("grime.web_rows");
  if (plan) out.webs = { plan, kinds: ["grime.cobwebs", "grime.threads"].map(name => values(name) && { rows: values(name), fine: values(name + "_fine") ?? new Float32Array(0) }) };
  else { const stirs = values("grime.stirs"); if (stirs) out.stirs = stirs, out.stirred = values("grime.stirred"); }
  out.slime = fresh("grime.strings"), out.film = n % 15 === 4 ? fresh("grime.film") : null;
  const window = values("grime.window");
  if (window) {
    const boxes = laid.marks ? values("grime.marked") : [0, 0, window[3], window[3]];
    if (boxes) { const all = w.view("grime.marks").values; laid.marks = true, out.marks = { window: Array.from(window), boxes: Array.from({ length: boxes.length / 4 }, (_, k) => { const b = Array.from(boxes.slice(k * 4, k * 4 + 4)); return [...b, piece(all, window[3], b)]; }) }; }
  }
  const box = values("grime.acid_moved");
  if (box) { const at = Array.from(values("grime.acid_window")); out.acid = { window: at, box: Array.from(box), values: piece(w.view("grime.acid").values, at[3], box) }; }
  for (const name of ["pulls", "bubbles", "fumes", "acid_drops"]) { const v = w.view("grime." + name); if (v && (v.count || laid[name])) out[name] = v.values.slice(), laid[name] = v.count > 0; }
  return out;
}
const buffers = (o, all = new Set()) => { if (ArrayBuffer.isView(o)) all.add(o.buffer); else if (o && typeof o === "object") for (const v of Object.values(o)) buffers(v, all); return all; };

const record = name => { try { return w.call("record", { name }).value; } catch { return null; } };
function step() {
  const t0 = performance.now();
  let all = poses(w), me = all.get(girl);
  if (me[1] < -15) w.call("physics.remove", { id: girl }), girl = enter(w, [142, 100]), w.call("hydro.ripples", { follow: girl, size: 14, cell: 0.125 }), w.call("grime.window", { follow: girl, size: 72 }), w.call("fauna.provoke", { at: girl }), all = poses(w), me = all.get(girl);
  if (n % 4 === 0) swim(w, scene.jellies, all, time);
  const speed = pace[input.pace].speed, [dx, dz] = input.dir;
  if (dodge) w.call("physics.walk", { bodies: [girl], velocity: dodge.dir.map(v => v * dodge.speed), accel: 40 }), (dodge.left -= DT) <= 0.01 && (dodge = null);
  else w.call("physics.walk", { bodies: [girl], velocity: [dx * speed, dz * speed], accel: input.manual ? 32 : 9 });
  const soles = feet; if (soles) w.call("grime.feet", { body: girl, left: soles[0], right: soles[1] });
  const t1 = performance.now(), ticks = w.call("world.simulate", { seconds: DT, dt: DT }).tick_ms, t2 = performance.now(); time += DT, ++n;
  me = poses(w).get(girl);
  // How far the eye can stand back before something is in the way.
  if (eye && n % 2) {
    const hit = w.call("world.raycast", { origin: eye.from, direction: eye.way, max_distance: eye.far + 0.4, of: ["ground", "body"], ignore: [girl] });
    clear = hit.hit ? Math.max(0.5, hit.distance - 0.3) : eye.far;
  }
  if (n % 15 === 1) wind = w.call("weather.state").wind;
  // Ropes sway, and lamps change when a bell lights up or fades.
  const t3 = performance.now(), strands = ropes(n % 2), grid = w.view("hydro.window")?.values, drops = w.view("hydro.drops");
  const frame = { n, her: girl, girl: [me[0], me[1] - TALL / 2, me[2], me[7], me[8], me[9]], clear, lamps, lampPoses, poses: w.view("physics.poses").values.slice(), strands, wind, living: living(), grime: grime(), soles, burns: (names => names?.length ?? 0)(record("grime.burns")), spits: (record("fauna.spits") ?? []).map(s => [s.body, ...s.at, ...s.velocity]),
    waves: grid ? { window: Array.from(grid), values: w.view("hydro.ripples").values.slice(), gleam: w.view("hydro.gleam").values.slice(), film: w.view("hydro.film")?.values?.slice() ?? new Float32Array(0) } : null, drops: drops?.count ? drops.values.slice() : new Float32Array(0),
    still: n % 15 === 2 ? w.channel("hydro.still").values.slice() : null, water: n % 3 === 1 ? meshes(["hydro"], { meshes: ["water.fall*", "water.suds"] }) : null, ms: spent, costs };
  postMessage({ frame }, [...buffers(frame)]);
  const t4 = performance.now(), took = t4 - t0; costs = { all: took, orders: t1 - t0, tick: t2 - t1, look: t3 - t2, hand: t4 - t3, ...ticks };
  spent += (took - spent) * 0.05;
  // Each step has its own moment: one that was late does not put off the next.
  due = Math.max(due + DT * 1000, t4 - DT * 1000), setTimeout(step, Math.max(0, due - performance.now()));
}
step();
