// Runs the one who sits: her head is turned, the wind blows, her hair answers.
import { createTessera } from "../../build/wasm/host.mjs";
import { LOOKS, CUTS } from "./scene.mjs";
import { packedPlaces, packedWays } from "../../engines/render/live/sheets.mjs";
import { portrait } from "../colossus/portrait.mjs";
const shadeFace = await portrait(), T = await createTessera(), DT = 1 / 30, w = T.open("world", { size: 17 });
w.call("people.looks", { bodies: LOOKS }), w.call("people.spawn", { x: 8, z: 8, count: 1 });
let want = { cut: 0, yaw: 0, wind: 0, way: 0, clip: "idle", eye: [0, 1.5, 1] }, worn = -1, yaw = 0, air = "", held = "", spent = 0, n = 0;
const at = (r => (r.value ?? r)[0])(w.call("record", { name: "people.agents" })), makes = new Map();
onmessage = e => want = e.data;
function step() {
  const t0 = performance.now();
  if (want.cut !== worn) w.call("people.groom", { person: 0, ...CUTS[worn = want.cut].cut }), makes.clear();
  yaw += Math.max(-22, Math.min(22, want.yaw - yaw)); const pose = want.clip + yaw.toFixed(1); if (pose !== held) w.call("people.hold", { person: 0, clip: want.clip, yaw }), held = pose;
  const now = want.wind.toFixed(1) + "," + want.way.toFixed(2); if (now !== air) w.call("weather.set", { wind_speed: want.wind, wind_dir: want.way, rain: 0 }), air = now;
  w.tick(DT), ++n;
  const parts = [], transfer = [];
  for (const m of w.call("present", { engines: ["people"], eye: want.eye.map((v, k) => at[k] + v) }).meshes) {
    const read = p => m.parts[p] ? w.view(m.name, p).values.slice() : null, p = { name: m.name, positions: m.moves ? w.view(m.name, "posed").values.slice() : read("positions"), normals: m.moves ? w.view(m.name, "posed_normals").values.slice() : read("normals") };
    if (m.instances === undefined) for (let i = 0; i < p.positions.length; ++i) p.positions[i] -= at[i % 3];
    if (m.name === "people.hair") p.tangents = read("tangents");
    if (makes.get(m.name) !== p.positions.length) makes.set(m.name, p.positions.length), Object.assign(p, { colors: read("colors"), materials: read("materials"), indices: read("indices") });
    if (m.moves && m.name.startsWith("person_")) { const a = w.view(m.name, "instances").values[3], c = Math.cos(a), s = Math.sin(a), [x, y, z] = want.eye; p.yaw = a, shadeFace(p, [c * x - s * z, y, c * z + s * x]); }
    p.positions = packedPlaces(p.positions, p.unit = 2.5), p.normals = packedWays(p.normals); if (p.tangents) p.tangents = packedWays(p.tangents);
    parts.push(p); for (const d of [p.positions, p.normals, p.tangents]) if (d) transfer.push(d.buffer);
  }
  spent += (performance.now() - t0 - spent) * (n < 10 ? 0.5 : 0.05);
  postMessage({ parts, cut: worn, n, ms: spent }, transfer), setTimeout(step, Math.max(0, DT * 1000 - (performance.now() - t0)));
}
step();
