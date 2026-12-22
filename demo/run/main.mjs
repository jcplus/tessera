// Draws what the worker reads from the engine. No world state is made here.
import * as THREE from "three";
const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setSize(innerWidth, innerHeight);
document.body.prepend(renderer.domElement);
const bars = document.getElementById("bars"), pen = bars.getContext("2d");
bars.width = innerWidth, bars.height = innerHeight;
const scene = new THREE.Scene(), camera = new THREE.PerspectiveCamera(38, innerWidth / innerHeight, 1, 600);
scene.background = new THREE.Color(0x0b1220);
scene.fog = new THREE.Fog(0x0b1220, 70, 190);
const sky = new THREE.HemisphereLight(0x9bb4d8, 0x1a2233, 1.1), sun = new THREE.DirectionalLight(0x9fb6e8, 0.9);
scene.add(sky, sun);
const lamps = Array.from({ length: 16 }, () => new THREE.PointLight(0xffffff, 0, 20, 2));
scene.add(...lamps);
const TINT = { bug: 0x8a3b2e, burst: 0xe0621c, big: 0x55233f, ice: 0x9fd8ff, corpse: 0x3a2a2a, heavy: 0xd9a63a, rifle: 0x3f9b5a, arc: 0x7a62d9, aid: 0xd8d8d8, shell: 0x222222, orb: 0x55e0ff, shield: 0x4fd0c0,
  rail: 0x55606e, generator: 0xa8782f, tank: 0x6a7c8c, pipe: 0x8a5a3a, lamp: 0x333a44, nest: 0x6a1020 };
const shapes = new Map(), pools = new Map(), scenery = new Map();
const geometry = p => {
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.BufferAttribute(p.positions, 3));
  if (p.normals) g.setAttribute("normal", new THREE.BufferAttribute(p.normals, 3));
  if (p.colors) g.setAttribute("color", new THREE.BufferAttribute(p.colors, 3));
  if (p.indices) g.setIndex(new THREE.BufferAttribute(p.indices, 1));
  return g;
};
const m4 = new THREE.Matrix4(), q = new THREE.Quaternion(), v = new THREE.Vector3(), one = new THREE.Vector3(1, 1, 1);
function pool(name, key) {
  let p = pools.get(name + key);
  if (!p) {
    const material = new THREE.MeshStandardMaterial({ color: TINT[name] ?? 0x888888, roughness: name === "ice" ? 0.15 : 0.7, emissive: name === "orb" ? 0x2288aa : 0 });
    p = new THREE.InstancedMesh(geometry({ ...shapes.get(key), colors: null }), material, name === "bug" || name === "corpse" ? 1200 : 200);
    p.frustumCulled = false;
    scene.add(p); pools.set(name + key, p);
  }
  return p;
}
function show(list) {
  for (const t of list) {
    let o = scenery.get(t.name);
    const count = t.instances ?? 1;
    if (o && (o.geometry.attributes.position.array.length !== t.parts.positions.length || o.userData.room < count)) scene.remove(o), o.geometry.dispose(), o = null;
    if (!o) {
      const mat = t.glows ? new THREE.MeshBasicMaterial({ vertexColors: true, side: THREE.DoubleSide }) : new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.9, side: THREE.DoubleSide });
      o = new THREE.InstancedMesh(geometry(t.parts), mat, Math.ceil(count * 1.5) || 1);
      o.userData.room = Math.ceil(count * 1.5) || 1, o.frustumCulled = false;
      scene.add(o); scenery.set(t.name, o);
    } else {
      for (const [part, name] of [["positions", "position"], ["normals", "normal"], ["colors", "color"]]) if (t.parts[part]) o.geometry.attributes[name].array.set(t.parts[part]), o.geometry.attributes[name].needsUpdate = true;
      o.geometry.setIndex(new THREE.BufferAttribute(t.parts.indices, 1));
    }
    const r = t.parts.instances;
    o.count = count;
    for (let i = 0; i < count; i++) {
      if (r) { const k = i * 17; q.setFromAxisAngle(v.set(0, 1, 0), r[k + 3]); m4.compose(v.set(r[k], r[k + 1], r[k + 2]), q, one.setScalar(r[k + 4])); one.setScalar(1); }
      else m4.identity();
      o.setMatrixAt(i, m4);
    }
    o.instanceMatrix.needsUpdate = true;
  }
}
const lines = new THREE.Group(); scene.add(lines);
// The air about the fires as the engine has it: smoke grey, flame and heat bright.
const soft = () => new THREE.InstancedMesh(new THREE.IcosahedronGeometry(0.6, 0), new THREE.MeshBasicMaterial({ transparent: true, opacity: 0.22, depthWrite: false }), 4000);
const smoke = soft(), flame = soft();
flame.material.blending = THREE.AdditiveBlending, flame.material.opacity = 0.6;
for (const m of [smoke, flame]) m.frustumCulled = false, m.count = 0, scene.add(m);
const tone = new THREE.Color();
function puffs(rows) {
  let s = 0, f = 0;
  for (let i = 0; rows && i < rows.length; i += 7) {
    const [x, y, z, edge, soot, lit, warm] = rows.subarray(i, i + 7);
    m4.compose(v.set(x, y, z), q.identity(), one.setScalar(edge)); one.setScalar(1);
    if (lit > 0 || warm > 250) { if (f < 4000) flame.setMatrixAt(f, m4), flame.setColorAt(f, tone.setRGB(1, Math.min(0.8, warm / 900), 0.1)), f++; }
    else if (s < 4000) smoke.setMatrixAt(s, m4), smoke.setColorAt(s, tone.setScalar(Math.max(0.15, 0.6 - soot))), s++;
  }
  for (const [m, n] of [[smoke, s], [flame, f]]) { m.count = n; m.instanceMatrix.needsUpdate = true; if (m.instanceColor) m.instanceColor.needsUpdate = true; }
}
const LINE = { beam: 0x8fe8ff, sight: 0xff4040, shot: 0xffd27a, pierce: 0xffffff, arc: 0x9a8cff };
const roles = new Map(); let frame = null, before = null, arrived = 0, fps = 0, frames = 0, mark = performance.now();
const worker = new Worker("worker.mjs", { type: "module" });
worker.onmessage = e => {
  const d = e.data;
  if (d.shape) return shapes.set(d.shape.key, d.shape);
  if (d.fixed) return d.fixed.forEach(f => roles.set(f.id, f));
  before = frame, frame = d.frame, arrived = performance.now();
  if (frame.ground) show(frame.ground);
  if (frame.air) show(frame.air);
  puffs(frame.puffs);
  if (frame.sky) {
    const l = frame.sky.light;
    if (l) sun.position.set(...frame.sky.sun).multiplyScalar(100), sun.intensity = 0.4 + (Number(l.sun) || 0), sun.position.y = Math.max(sun.position.y, 25);
  }
  lines.children.forEach(o => o.geometry.dispose()); lines.clear();
  for (const f of frame.fx) {
    if (f.kind === "blast") continue;
    const a = new THREE.Vector3(...f.a), b = new THREE.Vector3(...f.b);
    const pts = f.kind === "arc" ? Array.from({ length: 7 }, (_, i) => a.clone().lerp(b, i / 6).add(v.set((i % 6 ? Math.random() - 0.5 : 0) * 0.4, (i % 6 ? Math.random() - 0.5 : 0) * 0.4, 0))) : [a, b];
    lines.add(new THREE.Line(new THREE.BufferGeometry().setFromPoints(pts), new THREE.LineBasicMaterial({ color: LINE[f.kind] })));
  }
};
const keys = new Set(); let beam = false, auto = true, presses = {};
const send = () => worker.postMessage({ auto, beam, bomb: keys.has("KeyQ"), shield: keys.has("KeyE"),
  move: [(keys.has("KeyD") ? 1 : 0) - (keys.has("KeyA") ? 1 : 0), (keys.has("KeyS") ? 1 : 0) - (keys.has("KeyW") ? 1 : 0)] });
addEventListener("keydown", e => { keys.add(e.code); if (e.code === "Escape") auto = true; else if (/Key[WASDQE]/.test(e.code)) auto = false; send(); });
addEventListener("keyup", e => { keys.delete(e.code); send(); });
addEventListener("mousedown", () => { beam = true; auto = false; send(); });
addEventListener("mouseup", () => { beam = false; send(); });
const caster = new THREE.Raycaster(), pointer = new THREE.Vector2();
addEventListener("mousemove", e => {
  pointer.set(e.clientX / innerWidth * 2 - 1, 1 - e.clientY / innerHeight * 2);
  caster.setFromCamera(pointer, camera);
  worker.postMessage({ mouse: { origin: caster.ray.origin.toArray(), direction: caster.ray.direction.toArray() } });
});
const look = new THREE.Vector3(55, 30, 60); let far = 34;
// Views for checking: ?view=far or ?view=near
const preset = new URLSearchParams(location.search).get("view");
window.__view = preset;
function draw() {
  requestAnimationFrame(draw);
  if (!frame) return;
  const share = Math.min(1, (performance.now() - arrived) / 50);
  const was = new Map(before?.units.map(u => [u[0], u]));
  const used = new Map();
  pen.clearRect(0, 0, bars.width, bars.height);
  let hero = null, crowd = 0;
  const marks = [];
  for (const u of frame.units) {
    const [id, kind, key, x, y, z, qx, qy, qz, qw, hp, max] = u, o = was.get(id);
    v.set(x, y, z); q.set(qx, qy, qz, qw);
    if (o) v.set(o[3] + (x - o[3]) * share, o[4] + (y - o[4]) * share, o[5] + (z - o[5]) * share);
    if (kind === "heavy") hero = v.clone();
    const p = pool(kind, key), i = used.get(p) ?? 0;
    p.setMatrixAt(i, m4.compose(v, q, one)); used.set(p, i + 1);
    if (["heavy", "rifle", "arc", "aid"].includes(kind)) marks.push([v.clone().setY(v.y + 1.4), hp / max]);
  }
  for (const f of frame.still) {
    const [id, x, y, z, qx, qy, qz, qw] = f, info = roles.get(id);
    if (!info) continue;
    const p = pool(info.role, info.key), i = used.get(p) ?? 0;
    p.setMatrixAt(i, m4.compose(v.set(x, y, z), q.set(qx, qy, qz, qw), one)); used.set(p, i + 1);
  }
  for (const p of pools.values()) p.count = used.get(p) ?? 0, p.instanceMatrix.needsUpdate = true;
  if (hero) look.lerp(hero, 0.06);
  for (const u of frame.units) if (u[1] === "bug" && Math.hypot(u[3] - look.x, u[5] - look.z) < 18) crowd++;
  far += ((34 + Math.min(20, crowd / 8)) - far) * 0.02;
  const d = window.__view === "far" ? 90 : window.__view === "near" ? 16 : far;
  camera.position.set(look.x, look.y + d * 0.766, look.z + d * 0.643);
  camera.lookAt(look);
  const L = frame.lamps;
  // The sixteen lamps nearest the middle of the picture.
  for (const l of lamps) l.intensity = 0;
  const near = [];
  for (let i = 0; i < L.length; i += 14) near.push([Math.hypot(L[i] - look.x, L[i + 2] - look.z), i]);
  near.sort((a, b) => a[0] - b[0]).slice(0, 16).forEach(([, i], k) => {
    const l = lamps[k], cast = L[i + 11], peak = Math.max(L[i + 3], L[i + 4], L[i + 5], 1e-3);
    l.position.set(L[i], L[i + 1], L[i + 2]);
    l.color.setRGB(L[i + 3] / peak, L[i + 4] / peak, L[i + 5] / peak);
    l.intensity = cast * 2, l.distance = L[i + 12];
  });
  renderer.render(scene, camera);
  for (const [at, hp] of marks) {
    at.project(camera);
    const x = (at.x + 1) / 2 * innerWidth, y = (1 - at.y) / 2 * innerHeight;
    for (let i = 0; i < 8; i++) { pen.fillStyle = i < Math.ceil(hp * 8) ? "#6f6" : "#522"; pen.fillRect(x - 24 + i * 6, y, 5, 4); }
  }
  frames++;
  const now = performance.now();
  if (now - mark > 1000) fps = frames * 1000 / (now - mark), frames = 0, mark = now;
  const s = frame.stats;
  document.getElementById("hud").textContent = `${(frame.n * 0.05).toFixed(1)} s  单位 ${frame.units.length}  消灭 ${s.killed}  引擎 ${s.mean.toFixed(1)} ms/步  ${fps.toFixed(0)} 帧/秒  ${frame.auto ? "自动演示" : "手动 (Esc 交还)"}${s.win === null ? "" : s.win ? "  胜利" : "  失败"}`;
  window.__stat = { t: frame.n * 0.05, fps, mean: s.mean, units: frame.units.length };
}
draw();
