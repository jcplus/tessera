import { SCENES, FRAME, viewOf } from "./scenes.mjs";
import { STYLES } from "./styles.mjs";
import { createPainter } from "./painter.mjs";

const $ = s => document.querySelector(s), make = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const THUMB = [224, 126], WALL = [560, 350], PIXELS = 1.9e6, AHEAD = 3;
const stage = $("#stage"), wall = $("#wall"), strip = $("#strip"), hint = $("#hint");
const asked = new URLSearchParams(location.hash.slice(1)), manual = asked.has("manual");
let scene = SCENES.find(s => s.id === asked.get("scene")) ?? SCENES[0], style = STYLES.find(s => s.id === asked.get("style")) ?? STYLES[0];
let playing = !matchMedia("(prefers-reduced-motion: reduce)").matches, many = false, painter, worker, frames = [], waiting = 0, film = 0, turn = 0, tilt = 0, drag = null, thumbs = [], drawn = {}, view, size = [0, 0], stale = true, pace = 1, run = 0;

const fail = text => { hint.className = "bad", hint.textContent = "无法运行：" + text; };
const remember = () => { if (!manual) history.replaceState(null, "", `#scene=${scene.id}&style=${style.id}`); };

const tiles = STYLES.map(s => {
	const small = make("canvas", { width: THUMB[0], height: THUMB[1] }), pick = make("button", { type: "button", role: "option", title: s.note }, small, make("span", { textContent: s.name })), big = make("button", { type: "button" }, make("span", { textContent: s.name }));
	pick.onclick = () => choose(s), big.onclick = () => { look(false), choose(s); };
	strip.append(pick), wall.append(big);
	return { s, small: small.getContext("2d"), pick, big };
});
const waters = SCENES.map(s => { const b = make("button", { type: "button", textContent: s.name }); b.onclick = () => s !== scene && open(s); $("#scenes").append(b); return [s, b]; });

function choose(s) {
	style = s, stale = true, $("#label h2").textContent = s.name, $("#label p").textContent = s.note;
	for (const t of tiles) { t.pick.setAttribute("aria-selected", String(t.s === s)), t.pick.tabIndex = t.s === s ? 0 : -1; if (t.s === s) t.pick.scrollIntoView({ block: "nearest", inline: "nearest" }); }
	remember();
}
function look(all) { many = all, stale = true, document.body.classList.toggle("wall", all), wall.hidden = !all, $("#all").setAttribute("aria-pressed", String(all)), fit(); }
function fit() {
	if (!painter) return;
	const w = stage.clientWidth, h = stage.clientHeight, dense = Math.min(devicePixelRatio || 1, 2), k = Math.min(dense, Math.sqrt(PIXELS / Math.max(1, w * h))), c = painter.gpu.canvas;
	const W = Math.max(2, Math.round(w * (many ? dense : k))), H = Math.max(2, Math.round(h * (many ? dense : k)));
	if (c.width !== W || c.height !== H) c.width = W, c.height = H;
	size = [W, H], stale = true, painter.forget([many ? WALL.join("x") : size.join("x"), THUMB.join("x")]);
}
// The place of the eye: the scene's own, with what the hand has added.
function aim() {
	const drift = playing && !manual ? Math.sin(film * .11) * 1.6 : 0, e = scene.eye;
	const from = (pitch, far) => {
		const v = viewOf({ ...scene, eye: { ...e, yaw: e.yaw + turn + drift, pitch, far } }); v.fog = (scene.haze ?? .10) / 32;
		// A narrow window keeps the width of the scene, not its height.
		const narrow = 1.25 / (size[0] / size[1]); if (!many && narrow > 1) v.fov = 2 * Math.atan(Math.tan(v.fov / 2) * Math.min(1.7, narrow));
		return v;
	};
	view = from(Math.max(4, e.pitch + tilt), e.far), view.steep = from(Math.min(80, 56 + tilt), Math.min(e.far * 1.5, scene.span * .8));
}
function open(s) {
	scene = s, ++run, frames = [], film = 0, waiting = 1, turn = tilt = 0, thumbs = [...STYLES], drawn = {}, stale = true;
	hint.className = "", hint.textContent = "载入中";
	for (const [x, b] of waters) b.setAttribute("aria-pressed", String(x === s));
	remember();
	// The page shows the word first, then builds.
	setTimeout(() => {
		if (scene !== s) return;
		try {
			painter?.end(), painter = null;
			const canvas = make("canvas", { width: 2, height: 2, ariaLabel: s.name });
			canvas.addEventListener("webglcontextlost", () => painter?.gpu.canvas === canvas && fail("显卡上下文丢失，请刷新页面。"));
			stage.replaceChildren(canvas), painter = createPainter(canvas, s), fit();
			worker.postMessage({ run, id: s.id, wasm: globalThis.engineBytes, lead: Number(asked.get("lead") ?? s.lead ?? 3) });
		} catch (e) { fail(e.message); }
	}, 30);
}

worker = new Worker(globalThis.workerUrl);
worker.onerror = e => fail(e.message || "后台线程未能启动");
worker.onmessage = ({ data }) => {
	if (data.error) return fail(data.error);
	if (data.run !== run) return;  // of the water before this one
	--waiting; if (data.ms === 0) { frames = [data], film = data.time; } else if (frames.length) frames.push(data);
	if (hint.textContent) hint.textContent = "";
	pace += ((data.ms || 0) / 1000 / FRAME - pace) * .1;
};
const need = () => { while (frames.length && frames.length + waiting < AHEAD + 1) worker.postMessage({}), ++waiting; };

function draw(dt) {
	const [a, b] = [frames[0], frames[1] ?? frames[0]];
	painter.show(a, b, b === a ? 0 : (film - a.time) / (b.time - a.time), dt), aim();
	const due = (s, slow) => !s.hold && !slow || drawn[s.id] === undefined || film - drawn[s.id] >= 1 / Math.min(s.hold ?? 60, slow ?? 60) - .004 || film < drawn[s.id];
	if (many) {
		// In turn, so that eighteen pictures cost about what four do.
		const seen = tiles.filter(t => { const r = t.big.getBoundingClientRect(), m = wall.getBoundingClientRect(); t.rect = [r.left - m.left, m.bottom - r.bottom, r.width, r.height]; return r.bottom > m.top && r.top < m.bottom; });
		seen.filter(t => stale || due(t.s, 10)).sort((x, y) => (drawn[x.s.id] ?? -1) - (drawn[y.s.id] ?? -1)).slice(0, stale ? 18 : 4).forEach(t => { painter.paint(t.s.id, ...WALL, view), drawn[t.s.id] = film; });
		const k = size[0] / stage.clientWidth; painter.wipe();
		for (const t of seen) painter.hang(t.s.id, ...WALL, ...t.rect.map(v => Math.round(v * k)));
	} else {
		if (stale || drag || due(style)) painter.paint(style.id, ...size, view), drawn[style.id] = film;
		painter.hang(style.id, ...size);
		if (thumbs.length && !stale) { const s = thumbs.shift(), t = tiles.find(t => t.s === s); painter.paint(s.id, ...THUMB, view), t.small.putImageData(painter.take(s.id, ...THUMB), 0, 0); }
	}
	stale = false;
}
let last = 0;
function beat(now) {
	requestAnimationFrame(beat);
	const real = Math.min(.1, (now - last) / 1000); last = now;
	if (!painter || !frames.length || document.hidden || manual) return;
	need();
	// The film never outruns the engine: a heavy water runs slower, and evenly.
	const end = frames.at(-1).time, rate = Math.min(1, .97 / Math.max(.97, pace)), dt = playing ? Math.max(0, Math.min(real * rate * scene.rate, end - film)) : 0;
	film += dt;
	while (frames.length > 1 && frames[1].time <= film) frames.shift();
	if (dt || stale || drag || thumbs.length) try { draw(dt); } catch (e) { fail(e.message), painter = null; }
}

const label = () => $("#play").textContent = playing ? "暂停" : "播放";
$("#play").onclick = () => { playing = !playing, label(); };
$("#all").onclick = () => look(!many);
$("#bare").onclick = () => { document.body.classList.add("bare"), fit(), stage.focus({ preventScroll: true }), $("#hint").className = "", hint.textContent = "按 Esc 或双击返回", setTimeout(() => { if (hint.textContent.startsWith("按 Esc")) hint.textContent = ""; }, 1600); };
const dress = () => { document.body.classList.remove("bare"), fit(); };
stage.ondblclick = dress;
stage.onpointerdown = e => { drag = [e.clientX, e.clientY, turn, tilt], stage.setPointerCapture(e.pointerId); };
stage.onpointermove = e => { if (drag) turn = Math.max(-32, Math.min(32, drag[2] - (e.clientX - drag[0]) * .09)), tilt = Math.max(-8, Math.min(22, drag[3] + (e.clientY - drag[1]) * .07)); };
stage.onpointerup = stage.onpointercancel = () => { drag = null; };
addEventListener("keydown", e => {
	if (e.metaKey || e.ctrlKey || e.altKey) return;
	const step = { ArrowRight: 1, ArrowLeft: -1 }[e.key];
	if (step && !many) e.preventDefault(), choose(STYLES[(STYLES.indexOf(style) + step + STYLES.length) % STYLES.length]), strip.contains(document.activeElement) && tiles.find(t => t.s === style).pick.focus();
	else if (e.key === "Escape") document.body.classList.contains("bare") ? dress() : many && look(false);
	else if (e.key === " " && !e.target.closest("button")) e.preventDefault(), $("#play").click();
});
new ResizeObserver(fit).observe(stage);
wall.addEventListener("scroll", () => { stale = many; }, { passive: true });
label(), choose(style), open(scene), requestAnimationFrame(beat);

// For checks: put a style of the present water on the canvas and tell what it cost.
globalThis.show = async (id, all = false) => { while (!frames.length) await new Promise(r => setTimeout(r, 50)); if (id) choose(STYLES.find(s => s.id === id)); if (all !== many) look(all); stale = true; const from = performance.now(); draw(.02), painter.check(); return { scene: scene.id, style: style.id, time: film, pace, size, ms: performance.now() - from }; };
globalThis.state = () => ({ film, pace, frames: frames.length, waiting, hint: hint.textContent });
