// One canvas, one hydro water and every style that draws it.
import { createGpu } from "../../engines/render/live/water-gpu.mjs";
import { createHydroWater } from "../../engines/render/live/hydro-water.mjs";
import { lookOf, viewOf } from "./scenes.mjs";
import { STYLES, COMMON, FINISH } from "./styles.mjs";

// Lettering and figures for the styles that are printed matter.
const LETTERS = {
	poster(c, w, h) { c.fillStyle = "#000", c.fillRect(0, 0, w, h), c.fillStyle = "#fff", c.textAlign = "center", c.textBaseline = "middle"; c.font = `800 ${h * .56}px "Futura","Avenir Next Condensed","Oswald",sans-serif`, c.letterSpacing = h * .13 + "px", c.fillText("SEE THE WATER", w / 2, h * .40, w * .96); c.font = `500 ${h * .19}px "Futura","Avenir Next",sans-serif`, c.letterSpacing = h * .13 + "px", c.fillText("HYDRO  COAST  ·  NATIONAL  SHORE", w / 2, h * .83, w * .9); },
	postcard(c, w, h) { c.clearRect(0, 0, w, h), c.textBaseline = "alphabetic", c.lineJoin = "round"; const say = (text, font, x, y, fill, edge) => { c.font = font, c.strokeStyle = "#f8efd9", c.lineWidth = edge, c.strokeText(text, x, y), c.fillStyle = fill, c.fillText(text, x, y); }; c.save(), c.rotate(-.035), say("Greetings from", `italic 700 ${h * .27}px "Snell Roundhand","Brush Script MT",cursive`, w * .03, h * .36, "#b3332b", h * .05), say("HYDRO BAY", `900 ${h * .46}px "Rockwell","Georgia",serif`, w * .03, h * .82, "#1d5f86", h * .07), c.restore(); },
	digits(c, w, h) { c.fillStyle = "#000", c.fillRect(0, 0, w, h), c.fillStyle = "#fff", c.textAlign = "center", c.textBaseline = "middle", c.font = `italic 500 ${h * .92}px "Times New Roman",serif`; for (let i = 0; i < 10; ++i) c.fillText(String(i), (i + .5) * w / 12, h * .54); },
};
const SHEETS = { poster: [2048, 256], postcard: [1024, 256], digits: [1536, 192] };

export function createPainter(canvas, scene) {
	const gpu = createGpu(canvas), { gl } = gpu, look = lookOf(scene);
	const water = createHydroWater(gpu, look, viewOf(scene), { n: scene.nodes, bed: scene.bed, wind: scene.wind, heading: scene.heading, rain: Boolean(scene.rain), sea: Boolean(scene.sea), ridge: scene.ridge });
	const made = new Map(), sizes = new Map(), texts = new Map(), half = { format: gl.RGBA16F, linear: true }, finish = gpu.program("Finish", FINISH);
	const key = (w, h) => w + "x" + h;
	const kitOf = (w, h) => { let k = sizes.get(key(w, h)); if (!k) sizes.set(key(w, h), k = { w, h, sheets: {}, pool: new Map(), pictures: new Map() }); return k; };
	const styleOf = id => {
		if (!made.has(id)) {
			const s = STYLES.find(x => x.id === id);
			made.set(id, { ...s, passes: s.passes.map((p, i) => ({ ...p, program: gpu.program(`${id} ${i}`, COMMON + p.code) })) });
		}
		return made.get(id);
	};
	const textOf = kind => {
		if (!kind) return null;
		if (!texts.has(kind)) {
			const [w, h] = SHEETS[kind], c = new OffscreenCanvas(w, h).getContext("2d"), t = gpu.texture(w, h, { format: gl.RGBA8, linear: true, mip: true });
			LETTERS[kind](c, w, h), gl.bindTexture(t.type, t.t), gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true), gl.texSubImage2D(t.type, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, c.canvas), gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false), gpu.mipmaps(t), texts.set(kind, t);
		}
		return texts.get(kind);
	};
	let round = 0, seconds = 0;
	water.reset();
	return {
		gpu, get lost() { return gl.isContextLost(); },
		// The state of the engine between two of its frames.
		show(a, b, f, dt) {
			const mix = name => { const p = a[name], q = b[name]; if (!p || !q || f <= 0) return p; if (f >= 1) return q; const o = new Float32Array(p.length); for (let i = 0; i < o.length; ++i) o[i] = p[i] + (q[i] - p[i]) * f; return o; };
			water.update({ depth: mix("depth"), bed: a.bed, foam: mix("foam"), current: mix("current"), shift: mix("shift"), shore: mix("shore") }, a.L, a.clock, dt), water.settle();
			seconds += dt, ++round;
		},
		// Draws a style into its own picture of a size; `view` may differ from the scene's.
		paint(id, w, h, view) {
			const style = styleOf(id), kit = kitOf(w, h); if (style.steep) view = view.steep;
			const sheet = kit.sheets[`${Boolean(style.facets)}/${Boolean(style.steep)}`] ??= { ...water.sheet(w, h), round: -1 };
			if (sheet.round !== round || sheet.view !== view) sheet.args = water.lay(sheet, view, Boolean(style.facets)), sheet.round = round, sheet.view = view;
			if (!kit.pictures.has(id)) kit.pictures.set(id, gpu.target(w, h, [{ format: gl.RGBA8, linear: true }]));
			const [uC, uN, uW, uA, uX] = sheet.out.tex, args = { ...sheet.args, uC, uN, uW, uA, uX, uPx: h / 900, uSeconds: seconds, uDeep: scene.deep, uLift: scene.lift ?? 1, uSpan: scene.span, uMood: look.light.mood, uText: textOf(style.text) };
			style.passes.forEach((p, i) => {
				const end = i === style.passes.length - 1, k = p.scale ?? 1, W = Math.max(1, Math.round(w * k)), H = Math.max(1, Math.round(h * k)), slot = `${i}/${k}/${Boolean(p.mip)}`;
				if (!end && !kit.pool.has(slot)) kit.pool.set(slot, gpu.target(W, H, [{ ...half, mip: Boolean(p.mip) }]));
				const to = end ? kit.pictures.get(id) : kit.pool.get(slot);
				gpu.run(p.program, to, { ...args, uRes: [W, H] });
				if (!end) { if (p.mip) gpu.mipmaps(to.tex[0]); args.uPrev = to.tex[0], args.uBase ??= to.tex[0]; }
			});
			return kit.pictures.get(id);
		},
		// Puts a picture on the canvas, in pixels from its lower left corner.
		hang(id, w, h, x = 0, y = 0, W = canvas.width, H = canvas.height) {
			const picture = kitOf(w, h).pictures.get(id);
			if (!picture) return;
			gpu.bind(null), gl.viewport(x, y, W, H), gpu.use(finish, { uPrev: picture.tex[0], uRes: [w, h], uRaw: STYLES.find(s => s.id === id).raw ? 1 : 0 }), gl.bindVertexArray(null), gl.drawArrays(gl.TRIANGLES, 0, 3);
		},
		wipe() { gpu.bind(null), gl.clearColor(0, 0, 0, 1), gl.clear(gl.COLOR_BUFFER_BIT), gl.clearColor(0, 0, 0, 0); },
		// A picture as image data for a small canvas of the page.
		take(id, w, h) {
			const picture = kitOf(w, h).pictures.get(id), data = new Uint8ClampedArray(w * h * 4), out = new Uint8ClampedArray(w * h * 4);
			gl.bindFramebuffer(gl.FRAMEBUFFER, picture.f), gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(data.buffer));
			for (let y = 0; y < h; ++y) out.set(data.subarray((h - 1 - y) * w * 4, (h - y) * w * 4), y * w * 4);
			return new ImageData(out, w, h);
		},
		// Sizes no longer in use give their memory back.
		forget(keep) {
			for (const [k, kit] of sizes) if (!keep.includes(k)) {
				const drop = t => { t.tex.forEach(x => gl.deleteTexture(x.t)), gl.deleteFramebuffer(t.f); };
				for (const s of Object.values(kit.sheets)) drop(s.ground), drop(s.out);
				kit.pool.forEach(drop), kit.pictures.forEach(drop), sizes.delete(k);
			}
		},
		check() { const e = gl.getError(); if (e) throw new Error("WebGL " + e); },
		end() { gl.getExtension("WEBGL_lose_context")?.loseContext(); },
	};
}
