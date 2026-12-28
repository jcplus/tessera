// Runs her body and clothes. The people engine takes no orders where to walk,
// so she goes through her stride on the spot here, in the air that streams
// past her: the wind less her own speed. That is the same to cloth and hair.
import { createTessera } from "../../build/wasm/host.mjs";
import { expression } from "./expression.mjs";
import { GIRL, HAIR } from "./scene.mjs";

import { explorer } from "./explorer.mjs";

export async function runDoll(snapshot = false, reviewDraw = 0) {
const suits = new Map();
const T = await createTessera(), w = T.open("world", { size: 17 }), DT = 1 / 30;
w.call("people.looks", { bodies: [GIRL] });
w.call("people.spawn", { x: 8, z: 8, count: 1 });
w.call("people.hold", { person: 0, clip: "idle", yaw: 0 });

w.call("people.groom", { person: 0, ...HAIR[0] });
const at = (r => (r.value ?? r)[0])(w.call("record", { name: "people.agents" }));

const makes = new Map();
// Where her soles are: the lowest places of her skin as she stands, left and right.
const under = new Map();
function solesOf(name, rest, posed) {
  if (!under.has(name + rest.length)) under.set(name + rest.length, [1, -1].map(side => { const all = []; for (let i = 0; i < rest.length; i += 3) if (rest[i + 1] < 0.03 && rest[i] * side > 0.01) all.push(i); return all; }));
  const both = under.get(name + rest.length); if (both.some(all => all.length < 4)) return null;
  return both.map(all => { const at = [0, 0, 0]; for (const i of all) at[0] += posed[i], at[1] += posed[i + 1] - rest[i + 1], at[2] += posed[i + 2]; return at.map(v => +(v / all.length).toFixed(4)); });
}
let soles = null, turn = 0;
let want = { clip: "idle", air: [0, 0], eye: [0, 1, 3] }, clip = "idle", air = "", spent = 0, n = 0;
let hair = 0, draw = 0, standing = 1;
if (!snapshot) globalThis.onmessage = e => { want = e.data; if ((want.hair ?? 0) !== hair) w.call("people.groom", { person: 0, ...HAIR[hair = want.hair] }), makes.delete("people.hair"), makes.delete("people.hair_drawn"), makes.clear(); };
function step() {
  const t0 = performance.now();
  // What she does once, she does from its beginning each time.
  if (want.clip !== clip || (want.once ?? 0) !== turn) turn = want.once ?? 0, w.call("people.hold", { person: 0, clip: clip = want.clip, yaw: 0, ...(turn ? { once: true } : {}) });
  const [x, z] = want.air, now = x.toFixed(1) + "," + z.toFixed(1);
  if (now !== air) w.call("weather.set", { wind_speed: Math.hypot(x, z), wind_dir: Math.atan2(z, x), rain: 0 }), air = now;
  w.tick(DT), ++n;
  const parts = [];
  for (const m of w.call("present", { engines: ["people"], eye: [at[0],at[1]+1,at[2]+3] }).meshes) {
		if (!hair && m.name.startsWith("people.hair"))
			continue;
    const read = p => m.parts[p] ? w.view(m.name, p).values.slice() : null;
    const loose = m.instances === undefined, positions = m.moves ? w.view(m.name, "posed").values.slice() : read("positions");
    if (loose) for (let i = 0; i < positions.length; ++i) positions[i] -= at[i % 3];
		const body = m.moves && m.name.startsWith("person_");
		const rest = body ? read("positions") : null;
		if (body)
			soles = solesOf(m.name, rest, positions) ?? soles;
    const make = positions.length + "", whole = makes.get(m.name) !== make; makes.set(m.name, make);
    parts.push({ name: m.name, positions, normals: m.moves ? w.view(m.name, "posed_normals").values.slice() : read("normals"),
      ...(m.name === "people.hair" ? { tangents: read("tangents") } : {}), ...(whole ? { colors: read("colors"), materials: read("materials"), indices: read("indices") } : {}) });
		if (body) {
			const p = parts.pop();
			if (!suits.has(m.name))
				suits.set(m.name, explorer(rest,p.indices));
			const target = want.draw ? 1 : 0;
			draw = snapshot ? reviewDraw : draw+Math.max(-DT/.68,Math.min(DT/.68,target-draw));
			standing += Math.max(-DT/.16,Math.min(DT/.16,(clip==="idle"?1:0)-standing));
			const pieces = suits.get(m.name)(p,snapshot,draw,hair,snapshot?{}:expression(n*DT,want.speech),standing);
			for (const piece of pieces) {
				if (!snapshot)
					piece.name = m.name + "." + piece.name;
				parts.push(piece);
			}
		}
	}
	if (snapshot) {
		w.close();
		return parts;
	}
  spent += (performance.now() - t0 - spent) * 0.05;
	// These mesh slices belong to this pose only. Keep the cached face colours and film.
	const transfer = [];
	for (const { positions, normals, tangents } of parts) {
		for (const data of [positions, normals, tangents])
			if (data) transfer.push(data.buffer);
	}
	postMessage({ parts, soles, n, ms: spent }, transfer);
  setTimeout(step, Math.max(0, DT * 1000 - (performance.now() - t0)));
}
return step();
}
