// The player's side: keys, the eye, and handing what the workers send to the
// live renderer of the engine.
import { Live } from "../../engines/render/live/live.mjs";
import { DT, TOUR, LIGHT, ROOM, HAIR, TORCH, RELAY } from "./scene.mjs";

const $ = id => document.getElementById(id), canvas = $("view"), query = new URLSearchParams(location.search);
const started = performance.now();
// Stage weights express work, not elapsed time. Only completed items advance the bar.
const stages = [
	["引擎",0,"初始化渲染器"], ["地面",4,"生成地形"], ["巨构",7,"搭建建筑结构"],
	["茧",10,"生成巨茧"], ["设备",13,"装配设备"], ["放置",16,"放置物理对象"],
	["生物",18,"绑定生物"], ["绳索",21,"连接绳索"], ["积水",24,"模拟积水"],
	["蛛丝与粘液",29,"生成蛛丝与粘液"], ["形体",35,"构建场景网格"],
	["材质",45,"生成材质贴图"], ["岁月",59,"烘焙表面老化"], ["传输",68,"传输场景数据"],
	["上传",70,"上传场景资源"], ["同步",74,"同步首帧"], ["烘焙",77,"烘焙环境遮蔽"],
	["首帧",99,"绘制首帧"], ["完成",100,"场景就绪"]
];
let stopped = false, bake, pending, fence, uploaded = false, primed = false;
function progress(key, done = 0, total = 0, detail = "") {
	if (stopped)
		return;
	const i = stages.findIndex(row => row[0] === key);
	if (i < 0)
		return;
	const [,start,title] = stages[i];
	const end = stages[i+1]?.[1] ?? 100;
	const percent = Math.floor(start+(total ? done/total : 0)*(end-start));
	$("stage").textContent = i === stages.length-1 ? "完成" : "阶段 "+(i+1)+" / "+(stages.length-1);
	$("say").textContent = title;
	$("percent").textContent = $("bar").style.width = percent+"%";
	$("track").setAttribute("aria-valuenow",percent);
	$("detail").textContent = detail+(total ? "　"+done+" / "+total : "");
}
function clock() {
	if (stopped || count)
		return;
	$("elapsed").textContent = ((performance.now() - started)/1000).toFixed(1)+" 秒";
	$("workers").textContent = ["世界 "+(frame?"就绪":"加载中"), "人物 "+(skins.size?"就绪":"加载中"), "生物 "+(hatched===true?"已启动":"启动中"), "绳索 "+(ropes.size?"就绪":"等待中")].join("　·　");
	requestAnimationFrame(clock);
}
const fail = e => {
	stopped = true;
	$("cover").removeAttribute("aria-hidden");
	$("cover").style.opacity = 1;
	$("stage").textContent = "加载失败";
	$("detail").textContent = e.message ?? String(e);
	throw e;
};
progress("引擎",0,0,"初始化 WebGL 2 与模拟引擎");
canvas.addEventListener("webglcontextlost", () => fail(new Error("图形上下文已丢失，请刷新页面")));
function bakeBatch() {
	const gl = live.gl;
	if (!bake) {
		bake = live.encloseSteps(ROOM.from, ROOM.size, ROOM.cells, t => (t.at[1]-t.far < 325 && t.role !== "dark") || t.role === "concrete", 3);
		progress("烘焙",0,0,"准备采样网格 "+ROOM.cells.join(" × "));
		return;
	}
	if (fence) {
		const status = gl.clientWaitSync(fence,0,0);
		if (status === gl.TIMEOUT_EXPIRED)
			return;
		gl.deleteSync(fence);
		fence = null;
		if (status === gl.WAIT_FAILED)
			throw new Error("无法确认 GPU 烘焙进度");
		progress("烘焙",pending.value.done,pending.value.total,"已完成采样方向");
		if (pending.done) {
			baked = true;
			last = performance.now();
			return;
		}
	}
	pending = bake.next();
	fence = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE,0);
	if (!fence)
		throw new Error("无法创建 GPU 同步点");
	gl.flush();
}
let live;
try { live = new Live(canvas); } catch (e) { fail(e); }
// Pale and even: bright enough to see by, with no sun in it.
Object.assign(live.look, { exposure: [0.055, 0.5, 14], corner: 1 });
const world = new Worker("worker.mjs", { type: "module" }), doll = new Worker("doll.mjs", { type: "module" }), brood = new Worker("grubs.mjs", { type: "module" });
const bodies = new Map(), add = (a, b, k = 1) => a.map((v, i) => v + b[i] * k), sub = (a, b) => a.map((v, i) => v - b[i]), size3 = a => Math.hypot(...a);
let stepMs = DT * 1000;
let pace = [], frame = null, before = null, came = 0;

// What each surface of the place is made of.
const cold = [0.80, 0.93, 1], warm = [1, 0.62, 0.30];
const MADE = {
  concrete: { dusty: true, sheet: "concrete", color: [0.92, 0.95, 0.93] }, dark: { dusty: true, sheet: "concrete", color: [0.55, 0.57, 0.57] }, above: { dusty: true, sheet: "concrete", color: [0.7, 0.73, 0.73], casts: false },
  steel: { dusty: true, sheet: "steel" }, rust: { dusty: true, sheet: "rust" }, rusted: { dusty: true, sheet: "rust", color: [0.8, 0.86, 0.9] }, lamp: { sheet: "steel", glow: 0 },
  fitted_steel: { dusty: true, sheet: "steel" }, fitted_rust: { dusty: true, sheet: "rust" }, fitted_paint: { dusty: true, sheet: "concrete", color: [0.42, 0.47, 0.46] },
  glow: { color: cold, glow: 70, casts: false, rough: 0.9 }, aglow: { color: cold, glow: 70, casts: false, rough: 0.9 }, ember: { color: warm, glow: 7, casts: false, rough: 0.9 },
};

// ------------------------------------------------ living forms
// What is heavy goes to the graphics card a little with each picture, so that
// none has to wait for it. The newest for a key takes the place of what still waits.
const waiting = new Map(), MUCH = 1.1e6; let turnNo = 0;
const later = (key, todo, bytes, whole) => waiting.set(key, { todo, bytes, whole });
function hand() { let sum = 0; for (const [key, { todo, bytes }] of waiting) { if (sum && sum + bytes > MUCH && waiting.size < 90) break; waiting.delete(key), todo(), sum += bytes; } }
const alive = new Map(), GRUBS = 1 / 15, MOST = 190000;
let broodMs = 0, asked = "", hatched = false; const ropes = new Map();
function settle(forms) {
  for (const f of forms) alive.set(f.id, { bell: f.body.preset === "bio_jellyfish", kind: f.body.preset, length: f.length, thing: null, works: null, came: 0 });
  const send = () => brood.postMessage({ forms: forms.map(f => ({ ...f, fine: f.body.preset === "silk_egg" ? f.length > 8 ? 1 : 0 : f.body.preset === "gull" ? 2 : /whale/.test(f.body.preset) ? f.length > 200 ? 0 : 1 : f.length > 49 && f.length < 53 ? 0 : f.length < 5 ? 2 : 1 })) });
  if (hatched === true) send(); else hatched = send;
}
brood.onmessage = ({ data }) => {
  if (data.ready) { if (hatched) hatched(); hatched = true; return; }
  broodMs = data.ms;
  for (const s of data.skins) {
    const f = alive.get(s.id);
    if (!f.thing) {
      // A soft thing keeps its first shape, so that its surface moves with it.
      const parts = { positions: s.positions, normals: s.normals, colors: s.colors, indices: s.indices, pieces: s.pieces, film: s.film, tangents: s.rest, unit: s.unit, positions1: s.positions, normals1: s.normals };
      f.thing = live.add({ geom: live.mesh(parts), reach: f.length * 0.62, two: true, ...(/whale/.test(f.kind) ? { sheet: "silk", kind: "soft", color: [1.7, 1.7, 1.7], span: f.length > 200 ? 26 : f.length * 0.1, slope: 0.9 } : f.kind === "gull" || f.kind === "silk_egg" ? {} : f.bell ? { clear: "gel", kind: "soft", color: [0.80, 0.90, 0.86], wide: f.length / 2, casts: false } : { sheet: "silk", kind: "soft", color: [1.12, 1.17, 1.24], span: f.length > 10 ? 5 : 0.9, slope: 1.1 }) });
      f.thing.hidden = !bodies.has(s.id) && !frame, bodies.set(s.id, f.thing);
      if (s.works) f.works = live.add({ geom: live.mesh({ ...s.works, positions1: s.works.positions, normals1: s.works.normals }), reach: f.length * 0.62, two: true }), f.works.hidden = true;
      f.came = performance.now();
    } else later("skin" + s.id, () => { live.next(f.thing, s); if (s.works) live.next(f.works, s.works); f.came = performance.now(); }, s.positions.byteLength + s.normals.byteLength + (s.film?.byteLength ?? 0));
  }
};
function tend(now) {
  // Those in sight stir, the nearest for their size first, as many as there is time for.
  const ahead = [Math.sin(view.yaw), 0, Math.cos(view.yaw)], near = [];
  for (const [id, f] of alive) {
    if (!f.thing) continue;
    f.thing.between = Math.min(1, (now - f.came) / (GRUBS * 1000));
    if (f.works) f.works.between = f.thing.between, f.works.was = f.thing.was, f.works.model.set(f.thing.model), f.works.hidden = f.thing.hidden;
    const m = f.thing.model, to = sub([m[12], m[13], m[14]], eyeAt), d = size3(to), out = eyeWay[0] * to[0] + eyeWay[1] * to[1] + eyeWay[2] * to[2];
    if (d < f.length || out > d * 0.45 - f.length * 0.6) near.push([d / f.length, id, f.thing.geom.count / 6]);
  }
  near.sort((a, b) => a[0] - b[0]);
  let left = MOST;
  const want = near.filter(([, , n]) => (left -= n) > 0).map(([, id]) => id), key = want.join();
  if (key !== asked) brood.postMessage({ want }), asked = key;
}

// ------------------------------------------------ the place
let baked = false, foams = new Map();
const paintedFrame = () => new Promise(resolve => requestAnimationFrame(resolve));
async function setup({ shapes, forms, ground, textures, worn, still, land, pace: p }) {
  pace = p, live.textures(textures), live.worn(worn), settle(forms);
  for (const g of ground) live.stand(live.add({ geom: live.mesh({ ...g.parts, colors: new Float32Array(g.parts.positions.length).fill(1) }), sheet: "concrete", top: "floor", kind: "ground", dusty: true, color: [0.95, 0.97, 0.95], near: false }), [0, 0, 0]);
  const n = Math.round(Math.sqrt(land.length)); live.pools(n, still ?? new Float32Array(land.length).fill(-1e6), land);
  live.middle = [130, 120, 120];
	// Water is ready before yielding, so incoming world frames can update it.
	for (const [i,s] of shapes.entries()) {
		if (i%48 === 0) {
			progress("上传",i,shapes.length,"场景网格");
			await paintedFrame();
			if (stopped)
				return;
		}
    const n = s.positions.length, t = live.add({ geom: live.mesh({ positions: s.positions, indices: s.indices, colors: s.colors ?? new Float32Array(n).fill(1), ...(s.normals ? { normals: s.normals } : {}), pieces: s.pieces }), flat: !s.normals, two: true, ...MADE[s.role] });
    live.stand(t, [0, 0, 0]), s.id && (bodies.set(s.id, t), t.owner = s.id), t.role = s.role;
  }

}
world.onmessage = async ({ data }) => {
  if (data.say) progress(data.say,data.done,data.total,data.detail);
  if (data.start) try {
		progress("上传",0,0,data.start.shapes.length+" 组网格");
		await setup(data.start);
		uploaded = true;
		progress("同步",0,0,"等待世界、人物与绳索数据");
	} catch (e) { fail(e); }
  if (data.frame) {
		const received = performance.now();
		if (frame && received - came < 250)
			stepMs += (Math.max(DT * 1000, received - came) - stepMs) * 0.2;
		before = frame ?? data.frame;
		frame  = data.frame;
		came   = received;
    for (const f of [before, frame]) f.rows ??= new Map(Array.from({ length: f.poses.length / 15 }, (_, i) => [f.poses[i * 15], i * 15 + 1]));
    if (frame.water) flow(frame.water);
    if (frame.still) live.pools(live.water.n, frame.still);
    if (frame.waves) live.waves(frame.waves.window, frame.waves.values, frame.waves.gleam), live.sheetsInAir(frame.waves.film);
    if (frame.living) brood.postMessage({ state: frame.living });
    const { marks, film, slime, webs, stirs, stirred, acid, pulls, bubbles, fumes, acid_drops } = frame.grime, threads = { slime };
    if (film) brood.postMessage({ film });
    for (const [name, rows] of Object.entries(threads)) if (rows) live.threads(name, rows), strung.set(name, came);
    if (marks) { live.marks(marks.window, []); for (const box of marks.boxes) later("marks" + ++turnNo, () => live.marks(marks.window, [box], true), box[4].byteLength); }
    if (webs) webs.kinds.forEach((k, which) => k && live.silk.lay(which, k.rows, k.fine, webs.plan));
    else live.silk.stir(stirs ?? [], stirred, DT);
    if (acid) live.acid.ground(acid.window, acid.box, acid.values);
    if (pulls) live.acid.put("pulls", pulls, [4, 4, 3]);
    if (bubbles) live.acid.put("bubbles", bubbles, [4, 1]);
    if (fumes) live.acid.put("fumes", fumes, [4, 1]);
    if (acid_drops) live.acid.put("spit", acid_drops, [3, 3, 1]);
    if (frame.burns) sting = 1;
    beware(frame.spits);
    for (const s of frame.strands) {
      const t = ropes.get(s.name), held = waiting.get(s.name)?.whole;
      // What only comes with a new make must not be lost with a state that was never drawn.
      if (held && !s.indices) s.indices = held.indices, s.colors = held.colors, s.materials = held.materials;
      if (t) later(s.name, () => { live.next(t, s), t.came = performance.now(); }, s.positions.byteLength + s.normals.byteLength, s.indices && s); else ropes.set(s.name, live.add({ geom: live.mesh({ ...s, positions1: s.positions, normals1: s.normals }), reach: 1e4, two: true, ...(s.name === "physics.feelers" ? { kind: "soft", clear: "gel", glow: 0.5 } : {}) }));
    }
  }
};
world.onerror = doll.onerror = brood.onerror = e => fail(e);
function flow(list) {
  for (const [name, t] of foams) if (!list.some(m => m.name === name)) live.remove(t), live.drop(t.geom), foams.delete(name);
  for (const { name, parts } of list) {
    if (!parts.indices?.length) continue;
    const old = foams.get(name), geom = live.mesh(parts);
    if (old) live.drop(old.geom), old.geom = geom; else foams.set(name, live.add({ geom, clear: "foam", two: true })), live.stand(foams.get(name), [0, 0, 0]);
  }
}
const strung = new Map(); const skins = new Map();
let dollMs = 0, dollCame = 0, soles = null, sting = 0;
doll.onmessage = ({ data }) => {
  if (data.soles) soles = data.soles;
  dollMs = data.ms, dollCame = performance.now();
  // Near by and far off she has a mesh of another name: only what came now is hers.
  for (const [name, t] of skins) t.hidden = !data.parts.some(p => p.name === name);
  for (const { name, ...p } of data.parts) {
    const t = skins.get(name);
    if (t && p.indices && name === "people.cloth") p.tangents = p.positions;
    if (t) live.next(t, p);
    else if (p.indices) {
      const cloth = name === "people.cloth", hair = name.startsWith("people.hair");
      skins.set(name, live.add({ geom: live.mesh({ ...p, ...(cloth ? { tangents: p.positions } : {}), positions1: p.positions, normals1: p.normals }), reach: 1.6, two: true, near: true, ...(hair ? name === "people.hair" ? { kind: "hair", rough: 0.42 } : { kind: "drawn" } : cloth ? { kind: "soft", sheet: "knit", color: [1.5, 1.5, 1.5], fine: 0, slope: 0.7 } : {}) }));
    }
  }
};

// ------------------------------------------------ the player
const keys = new Set(), view = { yaw: 0, pitch: 0.1, far: 6 };
const LENS = 58 / 180 * Math.PI;
let auto = false, leg = 0, drag = null, heading = Math.PI, count = 0, spot = [129, 0, 240], eyeAt = [129, 1, 246], eyeWay = [0, 0, -1];
addEventListener("keydown", e => {
	if (e.code === "KeyV" && !e.repeat && !e.metaKey && !e.altKey && !e.ctrlKey)
		globalThis.depths.speak();
	if (globalThis.depths.selectWeapon(e))
		return;
	if (e.code === "KeyE" && !e.repeat) {
		globalThis.depths.interact();
		return;
	}
  keys.add(e.code);
  if (e.code === "Space") { e.preventDefault(); if (!e.repeat && !auto) spring(); return; }
  if (e.code === "Escape") auto = true, leg = nearest();
  else if (e.code === "KeyH" && !e.repeat) hair = (hair + 1) % HAIR.length;
  else if (/^(Key[WASD]|Arrow)/.test(e.code)) auto = false, $("keys").style.opacity = 0, e.preventDefault();
	if (!e.repeat && !auto && count) steer(0);
});
addEventListener("keyup", e => {
	if (keys.delete(e.code) && !auto && count) steer(0);
});
addEventListener("blur", () => {
	keys.clear();
	drag = null;
	if (!auto && count) steer(0);
});
function endDrag(event) {
	if (drag?.pointerId === event.pointerId)
		drag = null;
}
canvas.addEventListener("pointerdown", event => {
	if (event.button !== 0 || drag)
		return;
	if (event.pointerType !== "mouse")
		canvas.setPointerCapture(event.pointerId);
	drag = event;
});
canvas.addEventListener("pointermove", event => {
	if (drag?.pointerId !== event.pointerId)
		return;
	if (event.pointerType === "mouse" && !(event.buttons & 1))
		return endDrag(event);
	view.yaw   -= (event.clientX - drag.clientX) * .004;
	view.pitch  = Math.max(-.75, Math.min(1.35, view.pitch + (drag.clientY - event.clientY) * .004));
	drag        = event;
});
canvas.addEventListener("pointerleave", event => {
	if (event.pointerType === "mouse")
		endDrag(event);
});
for (const type of ["pointerup", "pointercancel", "lostpointercapture"])
	canvas.addEventListener(type, endDrag);
canvas.addEventListener("wheel", e => (view.far = Math.max(1.6, Math.min(16, view.far * Math.exp(e.deltaY * 0.001))), e.preventDefault()), { passive: false });
const away = p => Math.hypot(p[0] - spot[0], p[1] - spot[2]), nearest = () => TOUR.reduce((best, p, i) => away(p) < away(TOUR[best]) ? i : best, 0);
const turnTo = (a, b, s) => a + Math.atan2(Math.sin(b - a), Math.cos(b - a)) * s;
// Out of the way: with a side key over that shoulder, ahead over the head, back in one leap.
// She keeps her face to where the eye looks; how far she gets the world tells.
let dodge = null, dodges = 0;
const DODGES = { roll_left: [0.52, 3.8, 0.74], roll_right: [0.52, 3.8, 0.74], roll_ahead: [0.52, 3.8, 0.74], backstep: [0.42, 3.4, 0.6] };  // s she moves for, m/s, s of the clip
function spring(clip, dir, face) {
  const now = performance.now();
  if (dodge && now < dodge.until + 60) return;
  if (!clip) {
    const on = (...k) => k.some(c => keys.has(c)), left = on("KeyA", "ArrowLeft"), right = on("KeyD", "ArrowRight"), c = Math.cos(view.yaw), s = Math.sin(view.yaw);
    if (left !== right) clip = left ? "roll_left" : "roll_right", dir = left ? [-c, s] : [c, -s];
    else if (on("KeyW", "ArrowUp")) clip = "roll_ahead", dir = [-s, -c];
    else if (on("KeyS", "ArrowDown")) clip = "backstep", dir = [s, c];
    else return;
    face = Math.atan2(-s, -c);
  }
  const [seconds, speed, whole] = DODGES[clip];
  dodge = { clip, face, until: now + whole * 1000, n: ++dodges }, world.postMessage({ dodge: { dir, seconds, speed } });
}
// On her own way she looks out for herself: when a small one spits at her she rolls aside.
function beware(spits) {
  if (!auto || !count) return;
  for (const [body, x, y, z, vx, , vz] of spits) {
    const f = alive.get(body), d = Math.hypot(x - spot[0], z - spot[2]), v = Math.hypot(vx, vz);
    if (!f || f.length > 8 || d > 6 || v < 0.5) continue;
    const face = Math.atan2(x - spot[0], z - spot[2]), left = [Math.cos(face), -Math.sin(face)], t = TOUR[leg] ?? [spot[0], spot[2]], side = left[0] * (t[0] - spot[0]) + left[1] * (t[1] - spot[2]) > 0;
    return spring(side ? "roll_left" : "roll_right", side ? left : left.map(v => -v), face);
  }
}
let sent = "", said = "", hair = 0, intent = [0, 0];
function steer(dt) {
  let dir = [0, 0], fast = 0;
  if (auto) {
    const t = TOUR[leg];
    if (t) {
      const dx = t[0] - spot[0], dz = t[1] - spot[2], d = Math.hypot(dx, dz);
      if (d < 0.8) ++leg;
      dir = [dx / d, dz / d], fast = t[2];
      if (!drag) view.yaw = turnTo(view.yaw, t[3], 1 - Math.exp(-dt * 0.7)), view.pitch += (t[4] - view.pitch) * (1 - Math.exp(-dt * 0.7)), view.far += (t[5] - view.far) * (1 - Math.exp(-dt * 0.5));
    }
  } else {
    const on = (...k) => k.some(c => keys.has(c)) ? 1 : 0, x = on("KeyD", "ArrowRight") - on("KeyA", "ArrowLeft"), z = on("KeyS", "ArrowDown") - on("KeyW", "ArrowUp"), l = Math.hypot(x, z);
    if (l) {
      const c = Math.cos(view.yaw), s = Math.sin(view.yaw);
      dir = [(x * c + z * s) / l, (z * c - x * s) / l], fast = keys.has("ShiftLeft") || keys.has("ShiftRight") ? 3 : keys.has("ControlLeft") ? 1 : 2;
    }
  }
  intent = dir;
  const input = { dir: dir.map(v => +v.toFixed(3)), pace: fast, manual: !auto }, now = JSON.stringify(input);
  if (now !== sent) world.postMessage({ input }), sent = now;
}

// ------------------------------------------------ each picture
const ratio = () => Math.min(devicePixelRatio, +(query.get("ratio") ?? 1));
const size = () => (canvas.width = Math.max(2, Math.round(innerWidth * ratio())), canvas.height = Math.max(2, Math.round(innerHeight * ratio())));
addEventListener("resize", size), size();
const LAMP = 19;
// The torch goes with her shoulder; where she looks it points, as far as she can turn. Its light is as the engine has it, bad contact and all.
let torch = null, aim = null;
function shine(dt, stride) {
  if (!torch) return [];
  const c = Math.cos(heading), s = Math.sin(heading), side = Math.atan2(Math.sin(Math.atan2(eyeWay[0], eyeWay[2]) - heading), Math.cos(Math.atan2(eyeWay[0], eyeWay[2]) - heading));
  const near = Math.abs(side) < 1.9, turn = heading + (near ? Math.max(-0.9, Math.min(0.9, side)) : 0), tilt = near ? Math.max(-0.45, Math.min(0.75, Math.asin(eyeWay[1]) + 0.04)) : 0;
  // Her stride shakes it a little.
  const t = performance.now() / 1000 * 2 * Math.PI, want = [turn + 0.012 * stride * Math.sin(t * 0.95), tilt - 0.07 + 0.014 * stride * Math.sin(t * 1.9)];
  aim = aim ? [turnTo(aim[0], want[0], 1 - Math.exp(-dt * 7)), aim[1] + (want[1] - aim[1]) * (1 - Math.exp(-dt * 7))] : want;
  const [x, y, z] = TORCH.at, way = [Math.sin(aim[0]) * Math.cos(aim[1]), Math.sin(aim[1]), Math.cos(aim[0]) * Math.cos(aim[1])];
  return [{ ...torch, at: [spot[0] + x * c + z * s, spot[1] + y, spot[2] - x * s + z * c], way, beam: TORCH.lamp.beam.map(v => v / 180 * Math.PI), cast: TORCH.lamp.cast * torch.burns, size: 0.02 }];
}
function lamps() {
  const L = frame.lamps, all = [];
  for (let i = 0; i < L.length; i += LAMP) {
    const l = L.subarray(i, i + LAMP), most = Math.max(l[3], l[4], l[5], 1e-3), at = [l[0], l[1], l[2]], carrier = bodies.get(l[13]);
    if (carrier && frame.lampPoses) {
      // It hangs in what moves: as far from its middle as the engine had it.
      const q = frame.lampPoses, k = frame.rows.get(l[13]); if (k !== undefined) for (let c = 0; c < 3; ++c) at[c] += carrier.model[12 + c] - q[k + c];
      if (carrier.role === "lamp") carrier.glow = 9, carrier.layer = -1, carrier.color = [l[3] / most, l[4] / most, l[5] / most];
    }
    if (l[11] > 0) all.push({ at, color: [l[3] / most, l[4] / most, l[5] / most], cast: l[11] * (carrier?.clear ? 0.25 : 0.5), reach: l[12], size: Math.max(0.15, l[9]), id: l[13] });
    if (l[18] > 0 && l[13] === frame.her) torch = all.pop(), torch.burns = most;
    else if (alive.get(l[13])?.shines) all.at(-1).cast *= alive.get(l[13]).shines;
  }
  return all;
}
let last = performance.now(), fps = 60, clear = 6, free = null, scale = +(query.get("scale") ?? 0);
// Follow the measured displacement, not the requested speed. Allow at most half
// a step of horizontal lead while moving; never predict through a stop or turn.
function follow(dt, ageMs) {
	const a = before.girl, b = frame.girl;
	const dx = b[0] - a[0], dz = b[2] - a[2];
	if (!count || frame.her !== before.her || Math.hypot(dx, dz) > 3 || ageMs > 250)
		return b.slice(0, 3);

	const forward = dx * intent[0] + dz * intent[1] > 0 && dx * b[3] + dz * b[5] > 0;
	const phase   = Math.min(forward ? 1.5 : 1, 0.55 + ageMs / stepMs);
	const blend   = 1 - Math.exp(-dt * 30);
	return [0, 1, 2].map(k => {
		const fraction = k === 1 ? Math.min(1, phase) : phase;
		const target   = a[k] + (b[k] - a[k]) * fraction;
		return spot[k] + (target - spot[k]) * blend;
	});
}
function draw(now) {
  requestAnimationFrame(draw);
  if (stopped || !uploaded || !frame || !ropes.size || !skins.size || !live.sheetA) return;
  const dt = Math.min(0.1, (now - last) / 1000), share = Math.min(1, (performance.now() - came) / (DT * 1000));
  hand(); const took = now - last;
  last = now, fps += (1 / Math.max(dt, 1e-3) - fps) * 0.04;
  // Between the last two states of the world.
  for (const [id, t] of bodies) {
    const a = before.rows.get(id), b = frame.rows.get(id);
    if (b === undefined) continue;
    const q = frame.poses, from = a === undefined ? q : before.poses, i = a ?? b;
    live.stand(t, [0, 1, 2].map(k => from[i + k] + (q[b + k] - from[i + k]) * share), q.subarray(b + 3, b + 7)), t.hidden = false;
  }
  // Those that go their own way, and the breath of what is part machine.
  for (const [id, f] of alive) {
    const a = before.living[id], b = frame.living[id];
    if (!b || !f.thing) continue;
    if (b.at) {
      const mid = k => (a?.[k] ?? b[k]).map((v, i) => v + (b[k][i] - v) * share), z = mid("ahead"), y = mid("up"), x = [y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]];
      f.thing.model.set([...x, 0, ...y, 0, ...z, 0, ...mid("at"), 1]), f.thing.hidden = false;
    }
    if (b.breath) {
      const beat = (b.beat + (share - 1) * DT / b.breath + 1) % 1;
      for (const t of [f.thing, f.works]) if (t) t.beat = beat, t.power = f.bell ? 5 : f.kind === "silk_egg" ? 1.6 : 2.6;
      f.shines = 0.1 + 0.9 * (0.5 + 0.5 * Math.cos(2 * Math.PI * beat)) ** 2;
    }
  }
  for (const t of ropes.values()) t.between = Math.min(1, (performance.now() - (t.came ?? 0)) / (DT * 2000));
  for (const [name, t] of live.strung) t.share = strung.get(name) === came ? share : 1;
	if (!baked) {
		try { bakeBatch(); } catch (e) { fail(e); }
		return;
	}
	if (!primed) {
		progress("首帧",0,0,"准备光照、阴影和水面");
		primed = true;
		return;
	}
	const g1 = frame.girl;
	spot = follow(dt, Math.max(0, now - came));
	if (count)
		globalThis.depths.updateRelay(g1, view.yaw, RELAY);
  tend(performance.now()), steer(dt);
  // She faces the way she goes and strides at the pace the engine gives her.
  const speed = Math.hypot(g1[3], g1[5]);
  const springs = dodge && now < dodge.until ? dodge : null;
  if (springs) heading = turnTo(heading, springs.face, 1 - Math.exp(-dt * 30));
  else if (speed > 0.35) heading = turnTo(heading, Math.atan2(g1[3], g1[5]), 1 - Math.exp(-dt * (auto ? 9 : 20)));
  const gait = speed < 0.35 ? 0 : pace.reduce((best, p, i) => i && Math.abs(p.speed - speed) < Math.abs(pace[best].speed - speed) ? i : best, 1);
  const c = Math.cos(heading), s = Math.sin(heading), [wx, wz] = frame.wind, from = sub(eyeAt, spot), off = size3(from), ask = { hair, speech:globalThis.depths.speech, draw:!!globalThis.weaponDrawn, eye: [from[0] * c - from[2] * s, from[1], from[0] * s + from[2] * c].map(v => Math.round(v / off * 4) / 4 * (off < 3.6 ? 3 : off < 12 ? 7 : 16)), clip: springs ? springs.clip : pace[gait].clip, once: springs ? springs.n : 0, air: [+(wx * c - wz * s).toFixed(1), +(wx * s + wz * c - pace[gait].speed).toFixed(1)] }, asks = JSON.stringify(ask);
  if (asks !== said) doll.postMessage(ask), said = asks;
  for (const t of skins.values()) live.stand(t, spot, [0, Math.sin(heading / 2), 0, Math.cos(heading / 2)]), t.between = Math.min(1, (performance.now() - dollCame) * 30 / 1000);

  // The eye stands behind her, a little to her right, as near as walls leave room.
  const ey = view.yaw, ep = view.pitch, back = [Math.sin(ey) * Math.cos(ep), -Math.sin(ep), Math.cos(ey) * Math.cos(ep)], pivot = [spot[0] + Math.cos(ey) * 0.42, spot[1] + 1.08, spot[2] - Math.sin(ey) * 0.42];
  // Looking up from far back, it stays just over the floor and she is small under what she sees.
  const stand = back.map(v => v * view.far); stand[1] = Math.max(stand[1], 0.32 - 1.08);
  const far = size3(stand), way = stand.map(v => v / far);
  // Where her soles are in the world; strings of slime go with them between two states of it.
  const feet = soles?.map(([x, y, z]) => [spot[0] + x * c + z * s, spot[1] + y, spot[2] - x * s + z * c]);
  live.acid.soles = [0, 1].map(k => feet && frame.soles ? sub(feet[k], frame.soles[k]) : [0, 0, 0]);
  world.postMessage({ eye: { from: pivot, way, far, at: eyeAt, pixel: 2 * Math.tan(LENS / 2) / live.h }, ...(feet ? { feet } : {}) });
  sting *= Math.exp(-dt * 1.6), $("sting").style.opacity = sting > 0.01 ? sting * 0.55 : 0;
  const room = Math.min(far, frame.clear ?? far);
  clear += (room - clear) * (room < clear ? 1 - Math.exp(-dt * 18) : 1 - Math.exp(-dt * 3));
  eyeAt = add(pivot, way, clear); let to = sub(eyeAt, back);
  if (free) eyeAt = free.from, to = free.to;
  eyeWay = sub(to, eyeAt), eyeWay = eyeWay.map(v => v / size3(sub(to, eyeAt)));
  live.silk.share = share, live.acid.ago = Math.max(0, DT - (performance.now() - came) / 1000);
  live.spray(frame.drops, Math.max(0, DT - (performance.now() - came) / 1000));
  // As many points as this machine draws in time; the picture over time fills in the rest.
  if (scale) live.scale = scale; else live.keepUp(took);
  try {
    live.frame({ eye: eyeAt, to, fov: LENS, near: 0.12, far: 5000, time: now / 1000 % 1000, dt, lamps: [...lamps(), ...shine(dt, Math.min(2, speed))], focus: Math.max(2, size3(sub(eyeAt, add(spot, [0, 1, 0])))),
      key: { way: LIGHT, color: [0.034, 0.041, 0.039], soft: 0.075 }, air: { thick: 0.0021, half: 700, foot: 0, color: [0.0030, 0.0040, 0.0037], glare: 0.35 } });
  } catch (e) { fail(e); }
	if (!count) {
		progress("完成",0,0,"首帧已绘制");
		$("cover").style.opacity = 0;
		$("cover").setAttribute("aria-hidden","true");
	}
  if (++count % 20 === 0) $("hud").textContent = `${fps.toFixed(0)} fps · 画面 ${(live.scale * 100).toFixed(0)}% · 世界 ${frame.ms.toFixed(0)} ms / ${(DT * 1000).toFixed(0)} · 人物 ${dollMs.toFixed(0)} ms / 33 · 巨茧 ${broodMs.toFixed(0)} ms / 67`;
}
requestAnimationFrame(draw);
// For looking at the place from anywhere while checking it.
globalThis.colossus = { live, view, free: (from, to) => free = from && { from, to }, get spot() { return spot; }, get frame() { return frame; }, get leg() { return leg; }, set leg(v) { leg = v; }, get fps() { return fps; }, get doll() { return dollMs; }, get brood() { return broodMs; }, alive, skins, bodies };
requestAnimationFrame(clock);
