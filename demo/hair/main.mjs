// The hair stand: one head, a key light that goes round it, wind, and a turn
// of the head as slow or as sudden as one likes.
import { Live } from "../../engines/render/live/live.mjs";
import { CUTS } from "./scene.mjs";
const $ = id => document.getElementById(id), canvas = $("view"), live = new Live(canvas), query = new URLSearchParams(location.search);
Object.assign(live.look, { exposure: [0.3, 0.2, 12], corner: 1, shutter: 0.2, grain: 0.01 });
const doll = new Worker("worker.mjs", { type: "module" }), skins = new Map();
CUTS.forEach((c, i) => $("cut").add(new Option(c.name, i)));
{ const n = 4, a = new Uint8Array(n * n * 4).fill(255), b = new Uint8Array(n * n * 4).fill(128); live.textures({ plain: { size: n, span: 1, relief: 0, a, b } }); }
// A bare room, light grey, that sends light back from all sides.
{ const n = 24, positions = [], normals = [], colors = [], indices = [];
  const wall = (o, a, b, up, c) => { const at = positions.length / 3; for (let i = 0; i <= n; ++i) for (let j = 0; j <= n; ++j) positions.push(...o.map((v, k) => v + a[k] * i / n + b[k] * j / n)), normals.push(...up), colors.push(...c); for (let i = 0; i < n; ++i) for (let j = 0; j < n; ++j) { const p = at + i * (n + 1) + j; indices.push(p, p + n + 2, p + 1, p, p + n + 1, p + n + 2); } };
  wall([-9, 0, -9], [0, 0, 18], [18, 0, 0], [0, 1, 0], [.30, .31, .32]); for (const [o, a, up] of [[[-9, 0, -9], [18, 0, 0], [0, 0, 1]], [[9, 0, 9], [-18, 0, 0], [0, 0, -1]], [[-9, 0, 9], [0, 0, -18], [1, 0, 0]], [[9, 0, -9], [0, 0, 18], [-1, 0, 0]]]) wall(o, a, [0, 5, 0], up, [.34, .36, .39]);
  live.add({ geom: live.mesh({ positions: new Float32Array(positions), normals: new Float32Array(normals), colors: new Float32Array(colors), indices: new Uint32Array(indices) }), two: true, rough: 0.9, metal: 0, casts: false }); }
const state = { cut: +(query.get("cut") ?? 0), yaw: 0, wind: 0, way: 0, clip: "idle", eye: [0, 1.5, 1] }, view = { yaw: 0.45, pitch: 0.04, far: 0.95, high: 1.47 }; let ms = 0, shown = -1, came = 0;
$("cut").value = state.cut;
doll.onmessage = ({ data }) => {
  ms = data.ms, shown = data.cut, came = performance.now();
  for (const [name, t] of skins) t.hidden = !data.parts.some(p => p.name === name);
  for (const { name, ...p } of data.parts) {
    const t = skins.get(name); if (t) { live.next(t, p); if (p.yaw !== undefined) live.stand(t, [0, 0, 0], [0, Math.sin(p.yaw / 2), 0, Math.cos(p.yaw / 2)]); continue; } if (!p.indices) continue;
    const kind = name === "people.hair" ? { kind: "hair", rough: 0.36 } : name === "people.hair_drawn" ? { kind: "drawn" } : {};
    skins.set(name, live.add({ geom: live.mesh({ ...p, positions1: p.positions, normals1: p.normals }), reach: 1.6, two: true, near: true, ...kind }));
  }
};
let drag = null;
canvas.onpointerdown = e => { drag = [e.clientX, e.clientY], canvas.setPointerCapture(e.pointerId); };
canvas.onpointermove = e => { if (drag) view.yaw -= (e.clientX - drag[0]) * 0.008, view.pitch = Math.max(-0.7, Math.min(1.2, view.pitch + (e.clientY - drag[1]) * 0.006)), drag = [e.clientX, e.clientY]; };
canvas.onpointerup = () => drag = null;
canvas.onwheel = e => { e.preventDefault(), view.far = Math.max(0.45, Math.min(6, view.far * Math.exp(e.deltaY * 0.001))); };
let last = performance.now(), fps = 60;
function draw(now) {
  requestAnimationFrame(draw); const dt = Math.min(0.1, (now - last) / 1000); last = now, fps += (1 / Math.max(dt, 1e-3) - fps) * 0.05;
  canvas.width = innerWidth, canvas.height = innerHeight;
  const c = Math.cos(view.pitch), eye = [Math.sin(view.yaw) * c * view.far, view.high + Math.sin(view.pitch) * view.far, Math.cos(view.yaw) * c * view.far], a = $("light").value * Math.PI / 180;
  state.cut = +$("cut").value, state.wind = +$("wind").value, state.yaw = $("shake").checked ? (Math.floor(now / 1200) % 2 ? 70 : -70) : +$("turn").value, state.eye = eye, doll.postMessage(state);
  for (const t of skins.values()) t.between = Math.min(1, (now - came) / 33.4);
  live.frame({ eye, to: [0, view.high, 0], fov: 32 / 180 * Math.PI, near: 0.05, far: 60, time: now / 1000 % 1000, dt, lamps: [], focus: view.far, key: { way: [Math.sin(a) * 0.75, 0.62, Math.cos(a) * 0.75], color: [1.9, 1.78, 1.62], soft: 0.04 }, air: { thick: 0, half: 100, foot: 0, color: [0.42, 0.47, 0.54], glare: 0 } });
  $("hud").textContent = shown < 0 ? "加载中" : CUTS[shown].name + " · " + fps.toFixed(0) + " fps · 人物与头发 " + ms.toFixed(0) + " ms / 33";
}
live.enclose([-9, 0, -9], [18, 5, 18], [18, 5, 18]);
requestAnimationFrame(draw);
globalThis.stand = { live, view, state, skins, get shown() { return shown; }, get ms() { return ms; } };
