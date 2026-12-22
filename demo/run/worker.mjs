import {createTessera} from "../../build/wasm/host.mjs";
import {createGame, DT} from "./game.mjs";
const T = await createTessera();
const w = T.open("world");
const g = createGame(w);
// Each kind of body as the engine draws it, taken alone at the origin.
const shapes = new Map(), shelf = T.open("world");
function shape(body) {
  const key = body.shape + JSON.stringify(body.size ?? body.radius ?? body.points) + body.material;
  if (!shapes.has(key)) {
    shelf.call("physics.reset");
    const { id, mass, quiet, sleeping, velocity, spin, rotation, position, ...a } = body;
    shelf.call("physics.add", { ...a, height: body.height, position: [0, 0, 0] });
    shelf.call("present", { engines: ["physics"] });
    const part = n => shelf.view("physics", n).values.slice();
    shapes.set(key, { key, positions: part("positions"), normals: part("normals"), colors: part("colors"), indices: part("indices") });
    postMessage({ shape: shapes.get(key) });
  }
  return key;
}
const kindKey = new Map();
function keyOf(u) {
  const name = u.kind + (u.was ?? "");
  if (!kindKey.has(name)) {
    const r = w.call("record", { name: "physics.bodies" });
    const b = (r.value ?? r).find(b => b.id === u.id);
    kindKey.set(name, shape(b));
  }
  return kindKey.get(name);
}
{
  const r = w.call("record", { name: "physics.bodies" }), fixed = new Map(g.scene.fixed.map(f => [f.id, f.role]));
  const list = [];
  for (const b of r.value ?? r) if (fixed.has(b.id)) list.push({ id: b.id, role: fixed.get(b.id), key: shape(b) });
  postMessage({ fixed: list });
}
function meshes(engines, only) {
  const r = w.call("present", { engines, ...(only ? { meshes: only } : {}) });
  return r.meshes.filter(m => m.engine !== "physics").map(m => {
    const out = { name: m.name, glows: m.glows, instances: m.instances, parts: {} };
    for (const p of ["positions", "normals", "colors", "indices", "instances"]) if (m.parts[p]) out.parts[p] = w.view(m.name, p).values.slice();
    return out;
  });
}
let input = {}, mouse = null, spent = [];
onmessage = e => { if (e.data.mouse) mouse = e.data.mouse; else input = e.data; };
function step() {
  const t0 = performance.now();
  const act = { ...input };
  if (mouse && g.auto === false) {
    const h = w.call("world.raycast", { origin: mouse.origin, direction: mouse.direction, of: ["ground"] });
    if (h.hit) act.aim = [h.point[0], h.point[1] + 0.2, h.point[2]];
  }
  g.step(act);
  const engine = performance.now() - t0;
  spent.push(engine); if (spent.length > 100) spent.shift();
  const n = g.tick;
  const scenery = {};
  if (n % 40 === 1) scenery.ground = meshes(["terrain", "settlement"]);
  if (n % 2 === 0) scenery.air = meshes(["weather", "fire"]);
  const units = [];
  for (const u of g.units.values()) {
    const s = g.poses().get(u.id);
    units.push([u.id, u.kind, keyOf(u), ...s.p, ...s.q, u.hp, u.max, u.was ?? null]);
  }
  const lamps = w.view("", "lamps")?.values.slice() ?? new Float32Array(0);
  const sky = n % 20 === 1 ? w.call("weather.state") : null;
  const still = g.scene.fixed.map(f => { const s = g.poses().get(f.id); return s && [f.id, ...s.p, ...s.q]; }).filter(Boolean);
  postMessage({ frame: { n, still, units, fx: g.fx.map(f => ({ ...f })), lamps, sky, auto: g.auto, ...scenery,
    puffs: w.view("fire.puffs")?.values.slice() ?? null,
    stats: { killed: g.stats.killed, fell: g.stats.fell, win: g.stats.win, engine, mean: spent.reduce((a, b) => a + b, 0) / spent.length } } });
  setTimeout(step, Math.max(0, DT * 1000 - (performance.now() - t0)));
}
step();
