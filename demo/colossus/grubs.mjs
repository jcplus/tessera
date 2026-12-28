// Runs the living forms: each goes through its motion here on its own spot, in
// a world of its own, so that the page can set its skin on the body that
// carries it in the other one. Only those in sight are worked out.
import { createTessera } from "../../build/wasm/host.mjs";
import { packedPlaces, packedWays, coarserOf } from "../../engines/render/live/sheets.mjs";

const T = await createTessera(), w = T.open("world", { size: 17 }), DT = 1 / 15;
let known = [], want = [], n = 0, spent = 0, state = null, film = null, films = 0;
onmessage = e => {
  if (e.data.forms) {
    // The engine makes a form as fine as it is seen: the eye is at the origin,
    // and each stands as far from it, for its size, as it is to be seen from.
    known = e.data.forms.map((f, i) => {
      const far = f.fine === 0 ? 2 : f.fine === 1 ? 6 : 20, at = [f.length * far, 0, i * 1e-4];
      return { key: f.id, unit: Math.max(1, f.length * 1.3), id: w.call("fauna.embody", { position: at, body: f.body, vigor: f.vigor, pace: f.pace ?? 1, hold: f.hold ?? "middle", ...(f.clip ? { clip: f.clip } : {}), ...(f.slime ? { slime: f.slime } : {}), ...(f.firm ? { firm: f.firm, ...(f.rest ? { rest: f.rest } : {}), ...(f.floor ? { floor: f.floor } : {}) } : {}) }).id, at, film: -1, sent: false };
    });
    w.tick(DT), present();
    step();
  }
  if (e.data.want) want = e.data.want;
  if (e.data.state) state = e.data.state;
  if (e.data.film) film = e.data.film, ++films;
};
postMessage({ ready: true });
// How thick slime lies on one now, as the world has worked it out.
const CELLS = 576;
function slimeOf(f) {
  if (!film || f.film === films) return {};
  f.film = films;
  for (let i = 0; i < film.length; i += CELLS * 3) if (film[i] === f.key) return { film: { full: film[i + 1], deep: Array.from({ length: CELLS }, (_, k) => film[i + k * 3 + 2]) } };
  return {};
}
const names = new Map(), worked = new Set();
function present(only) {
  for (const m of w.call("present", { engines: ["fauna"], eye: [0, 0, 0], ...(only ? { meshes: only } : {}) }).meshes) if (!m.name.endsWith("_works")) names.set(+m.name.match(/form_(\d+)/)[1], m.name); else worked.add(m.name);
}
function step() {
  const t0 = performance.now();
  w.tick(DT), ++n;
  // What each does is settled in the world: here it is only given its skin.
  if (state) for (const f of known) { const s = state[f.key]; if (s && (want.includes(f.key) || !f.sent)) w.call("fauna.embody", { id: f.id, clip: s.clip, phase: s.phase, ...(s.down ? { down: s.down } : {}), ...(s.floor ? { floor: s.floor } : {}), ...(s.strain || f.strained ? { strain: s.strain ?? [0, 0, 0] } : {}), ...slimeOf(f) }), f.strained = !!s.strain; }
  const shown = known.filter(f => want.includes(f.key) || !f.sent), out = [], move = [];
  if (shown.length) present(shown.flatMap(f => { const n = names.get(f.id); return worked.has(n + "_works") ? [n, n + "_works"] : [n]; }));
  for (const f of shown) {
    const name = names.get(f.id), take = part => { const v = w.view(name, part).values.slice(); return move.push(v.buffer), v; };
    // Held by its head it goes about that: by how much the engine set it aside.
    const place = w.view(name, "instances").values, by = [0, 1, 2].map(k => place[k] - f.at[k]), positions = take("posed");
    if (Math.hypot(...by) > 1e-3) for (let i = 0; i < positions.length; ++i) positions[i] += by[i % 3];
    const pack = (positions, normals) => { const p = { unit: f.unit, positions: packedPlaces(positions, f.unit), normals: packedWays(normals) }; return move.push(p.positions.buffer, p.normals.buffer), p; };
    out.push({ id: f.key, ...pack(positions, w.view(name, "posed_normals").values), ...(f.sent ? {} : { rest: positions }), ...(w.view(name, "film")?.count ? { film: take("film") } : {}), ...(f.sent ? {} : { colors: take("colors"), ...coarserOf(positions, w.view(name, "posed_normals").values, take("indices")) }) });
    // The machinery in it is a skin of its own on the same joints.
    if (worked.has(name + "_works")) {
      const inner = name + "_works", get = part => { const v = w.view(inner, part).values.slice(); return move.push(v.buffer), v; };
      out.at(-1).works = { ...pack(w.view(inner, "posed").values, w.view(inner, "posed_normals").values), ...(f.sent ? {} : { colors: get("colors"), materials: get("materials"), charge: get("charge"), ...coarserOf(w.view(inner, "posed").values, w.view(inner, "posed_normals").values, get("indices")) }) };
    }
    f.sent = true;
  }
  const took = performance.now() - t0;
  spent += (took - spent) * 0.05;
  postMessage({ skins: out, ms: spent }, move);
  setTimeout(step, Math.max(0, DT * 1000 - took));
}
