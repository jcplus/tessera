// Run with Node, Playwright and Chrome: figures made of points in the live
// renderer. Their shadows against rays followed one by one through their
// outlines, their points against the picture they come from, and a lens that
// keeps apart what lies before and behind. OUT=<folder> keeps the pictures.
import { createRequire } from "node:module";
import { execSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import assert from "node:assert/strict";

const need = createRequire(import.meta.url), { chromium } = (() => { try { return need("playwright"); } catch { return need(execSync("npm root -g").toString().trim() + "/playwright"); } })();
const browser = await chromium.launch({ channel: "chrome", headless: true, args: ["--use-angle=metal", "--enable-gpu"] });
try {
  const page = await browser.newPage({ viewport: { width: 960, height: 540 } }), wrong = [];
  page.on("pageerror", e => wrong.push(e.message)), page.on("console", m => { if (["error", "warning"].includes(m.type())) wrong.push(m.text()); });
  await page.route("http://figures.test/**", r => { const f = new URL(r.request().url()).pathname; r.fulfill(f === "/" ? { contentType: "text/html", body: "<body style='margin:0'><canvas id=c width=960 height=540></canvas>" } : { contentType: "text/javascript", body: readFileSync(new URL("../engines/render/live" + f, import.meta.url)) }); });
  await page.goto("http://figures.test/");
  await page.evaluate(async () => {
    const { Live } = await import("/live.mjs"), { reliefOf } = await import("/sheets.mjs"), M = await import("/math.mjs");
    const live = new Live(document.getElementById("c")), grey = new Uint8Array(16).fill(128); live.textures({ plain: { size: 2, span: 1, relief: 0, a: grey, b: grey } });
    live.look = { ...live.look, shutter: 0, grain: 0, corner: 0 };
    const box = (lo, hi) => { const p = [], n = [], q = []; for (let a = 0; a < 3; ++a) for (const s of [0, 1]) { const b = (a + 1) % 3, c = (a + 2) % 3, k = p.length / 3; for (const [u, v] of [[0, 0], [1, 0], [1, 1], [0, 1]]) { const at = [0, 0, 0], w = [0, 0, 0]; at[a] = s ? hi[a] : lo[a], at[b] = u ? hi[b] : lo[b], at[c] = v ? hi[c] : lo[c], w[a] = s ? 1 : -1, p.push(...at), n.push(...w); } q.push(...(s ? [k, k + 1, k + 2, k, k + 2, k + 3] : [k, k + 2, k + 1, k, k + 3, k + 2])); } return live.mesh({ positions: new Float32Array(p), normals: new Float32Array(n), indices: new Uint32Array(q) }); };
    // Two cells of 24 by 40 points: one who holds an arm out to the right, and a block. Two rows below the soles are empty.
    const cw = 24, ch = 40, w = cw * 2, h = ch, pixels = new Uint8Array(w * h * 4), dot = 0.045, set = (x, y, c) => pixels.set([...c, 255], (y * w + x) * 4);
    const fill = (x0, y0, x1, y1, c) => { for (let y = y0; y < y1; ++y) for (let x = x0; x < x1; ++x) set(x, y, c); };
    fill(9, 3, 15, 10, [230, 190, 160]), fill(8, 10, 16, 25, [180, 50, 50]), fill(16, 12, 23, 15, [60, 170, 70]), fill(8, 25, 11, 38, [50, 60, 140]), fill(13, 25, 16, 38, [50, 60, 140]), fill(cw + 6, 4, cw + 18, 38, [200, 200, 200]);
    const cast = live.cast({ pixels, relief: reliefOf(pixels, w, h, [cw, ch]), w, h, cell: [cw, ch], dot, foot: 2 });
    const read = t => { const gl = live.gl, id = gl.createFramebuffer(), bytes = t.format === gl.RGBA8, v = new (bytes ? Uint8Array : Float32Array)(t.w * t.h * 4); gl.bindFramebuffer(gl.FRAMEBUFFER, id), gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, t, 0), gl.readPixels(0, 0, t.w, t.h, gl.RGBA, bytes ? gl.UNSIGNED_BYTE : gl.FLOAT, v), gl.deleteFramebuffer(id); return v; };
    const dark = { way: [0.3, 1, 0.2], color: [0, 0, 0], soft: 0.002 }, air = { thick: 0, half: 100, foot: 0, color: [0, 0, 0], glare: 0 };
    globalThis.T = { live, M, box, cast, pixels, w, h, cw, ch, dot, read, dark, air };
  });

  const shadows = await page.evaluate(() => {
    const { live, M, box, cast, pixels, w, cw, ch, dot, read, dark, air } = T, floor = live.add({ geom: box([-20, -1, -20], [20, 0, 20]), rough: 1, metal: 0 });
    const eye = [0, 9, 11], to = [0, 0.5, 0], fov = 0.6, ahead = M.unit(M.sub(to, eye)), right = M.unit(M.cross(ahead, [0, 1, 0]));
    const folk = [{ cast, cell: 0, at: [-1.6, 0, 0] }, { cast, cell: 1, at: [1.2, 0, 0.6] }, { cast, cell: 0, flip: true, at: [0.2, 0, -1.8] }];
    live.figures = folk;
    const tall = ch * dot, below = 2 * dot, half = cw * dot / 2, girth = (tall - below) * 0.13;
    const solid = (f, x, y) => { let i = Math.floor((x / half + 1) / 2 * cw); const j = ch - 1 - Math.floor((y + below) / dot); if (i < 0 || j < 0 || i >= cw || j >= ch) return false; if (f.flip) i = cw - 1 - i; return pixels[(j * w + i + f.cell * cw) * 4 + 3] > 127; };
    // Whether a ray from p on the way `d`, up to `end` of it, meets a figure.
    const shut = (p, d, end, light) => folk.some(f => {
      let n = light ? [light[0] - f.at[0], light[2] - f.at[2]] : [d[0], d[2]]; const l = Math.hypot(...n);
      if (l > 1e-3) {
        // The card: turned to the light above, as it stands in the picture at the ground. Every place where the ray goes through it, found by small steps.
        n = [n[0] / l, n[1] / l]; let s = [n[1], -n[0]]; if (s[0] * right[0] + s[1] * right[2] < 0) s = [-s[0], -s[1]];
        const face = s[0] * right[0] + s[1] * right[2], lean = n[0] * right[0] + n[1] * right[2], at = t => { const q = [0, 1, 2].map(c => p[c] + d[c] * t - f.at[c]), a = Math.min(1, Math.max(0, q[1] / (0.4 * tall))), up = a * a * (3 - 2 * a), x = (q[0] * s[0] + q[2] * s[1]) / (Math.max(face, 0.35) * (1 - up) + up); return [q[0] * n[0] + q[2] * n[1] - Math.max(-half, Math.min(half, x)) * lean * (1 - up), x, q[1]]; };
        const run = d[0] * n[0] + d[2] * n[1], mid = ((f.at[0] - p[0]) * n[0] + (f.at[2] - p[2]) * n[1]) / run, wide = half * Math.abs(lean) / run, lo = Math.max(1e-6, mid - wide), hi = Math.min(end, mid + wide + 1e-6), N = 60;
        if (hi > lo && Math.abs((p[0] + d[0] * mid - f.at[0]) * s[0] + (p[2] + d[2] * mid - f.at[2]) * s[1]) < half) for (let k = 0, was = at(lo); k < N; ++k) { const now = at(lo + (hi - lo) * (k + 1) / N); if (was[0] <= 0 && now[0] >= 0 || was[0] >= 0 && now[0] <= 0) { const z = was[0] / (was[0] - now[0] || 1); if (solid(f, was[1] + (now[1] - was[1]) * z, was[2] + (now[2] - was[2]) * z)) return true; } was = now; }
      }
      const t = (0.62 * (tall - below) - p[1]) / d[1]; return t > 0 && t < end && Math.hypot(p[0] + d[0] * t - f.at[0], p[2] + d[2] * t - f.at[2]) < girth;
    });
    const lights = { great: { key: { way: [0.8, 0.9, 0.35], color: [3, 3, 3], soft: 0.0005 } }, behind: { lamps: [{ at: [-3, 3.2, -4], reach: 16, color: [1, 1, 1], cast: 30, size: 0.0004 }] }, before: { lamps: [{ at: [3.5, 2.6, 4], reach: 16, color: [1, 1, 1], cast: 30, size: 0.0004 }] }, above: { lamps: [{ at: [1.2, 4, 0.6], reach: 16, color: [1, 1, 1], cast: 30, size: 0.0004 }] } }, out = {};
    for (const [name, o] of Object.entries(lights)) {
      const shot = casts => { for (const f of folk) f.casts = casts; live.frames = 100, live.lastViewProj = null; live.frame({ eye, to, fov, near: 0.5, far: 80, key: dark, lamps: [], air, focus: 14, ...o }); return read(live.lit.colors[0]); };
      const open = shot(false), cut = shot(true), kind = read(live.g[1]), W = live.w, H = live.h, inv = live.frameData.slice(48, 64);
      const place = (i, j) => { const x = (i + 0.5) / W * 2 - 1, y = (j + 0.5) / H * 2 - 1, at = z => { const v = [0, 1, 2, 3].map(r => inv[r] * x + inv[4 + r] * y + inv[8 + r] * z + inv[12 + r]); return v.slice(0, 3).map(c => c / v[3]); }, a = at(-1), b = at(1), t = a[1] / (a[1] - b[1]); return [a[0] + (b[0] - a[0]) * t, 0, a[2] + (b[2] - a[2]) * t]; };
      const truth = p => o.key ? shut(p, M.unit(o.key.way), 1e9, null) : shut(p, M.sub(o.lamps[0].at, p), 1, o.lamps[0].at);
      let count = 0, shaded = 0, off = 0; const e = 0.03, ring = Array.from({ length: 16 }, (_, k) => [Math.cos(k * 0.3927) * e, Math.sin(k * 0.3927) * e]);
      for (let j = 0; j < H; j += 2) for (let i = 0; i < W; i += 2) { const k = (j * W + i) * 4; if (Math.floor(kind[k + 3]) === 5 || open[k + 1] < 0.02) continue; const p = place(i, j), is = truth(p), got = cut[k + 1] / open[k + 1] < 0.5; ++count, shaded += is; if (is !== got && ring.every(r => truth([p[0] + r[0], 0, p[2] + r[1]]) === is)) ++off; }
      out[name] = { count, shaded, off };
    }
    // No one darkens himself, whichever light is on.
    live.figures = [folk[1]]; const own = []; for (const o of Object.values(lights)) { const a = []; for (const casts of [false, true]) { folk[1].casts = casts, live.frames = 100, live.lastViewProj = null, live.frame({ eye, to, fov, near: 0.5, far: 80, key: dark, lamps: [], air, focus: 14, ...o }); a.push(read(live.lit.colors[0])); } const kind = read(live.g[1]); let most = 0; for (let k = 0; k < kind.length; k += 4) if (Math.floor(kind[k + 3]) === 5) most = Math.max(most, Math.abs(a[0][k + 1] - a[1][k + 1])); own.push(most); }
    live.remove(floor), live.figures = []; return { out, own };
  });
  for (const [name, { count, shaded, off }] of Object.entries(shadows.out)) assert.ok(shaded > 400 && count > 50000, name + " shows shadows: " + shaded), assert.ok(off <= shaded * 0.002, `${name}: ${off} of ${shaded} are more than 3 cm out`);
  assert.ok(Math.max(...shadows.own) < 1e-3, "a figure darkens itself: " + shadows.own);

  // Every point of the picture is found where it belongs, square, in its own colour; turned over, it is the mirror of it.
  const points = await page.evaluate(() => {
    const { live, cast, pixels, w, cw, ch, dot, read, dark, air } = T, out = [], eye = [0, 1, 6], to = [0, 1, 0], fov = 0.5; live.figures = [{ cast, cell: 0, at: [0, 0, 0] }];
    for (const flip of [false, true]) {
      live.figures[0].flip = flip, live.lastViewProj = null, live.frame({ eye, to, fov, near: 0.5, far: 80, key: dark, lamps: [], air });
      const c = read(live.g[0]), kind = read(live.g[1]), s = live.h / 2 / Math.tan(fov / 2) / 6; let wrong = 0, seen = 0;
      for (let j = 0; j < ch; ++j) for (let i = 0; i < cw; ++i) for (const [u, v] of [[0.2, 0.2], [0.8, 0.8], [0.5, 0.5]]) { const x = (i + u - cw / 2) * dot, y = (ch - j - v - 2) * dot, k = (Math.floor(live.h / 2 + (y - 1) * s) * live.w + Math.floor(live.w / 2 + x * s)) * 4, q = (j * w + (flip ? cw - 1 - i : i)) * 4, is = pixels[q + 3] > 127; ++seen;
        if (is !== (Math.floor(kind[k + 3]) === 5) || (is && [0, 1, 2].some(a => Math.abs((c[k + a] / 255) ** (2 / 2.2) * 255 - pixels[q + a]) > 4))) ++wrong; }
      out.push(wrong / seen);
    }
    live.figures = []; return out;
  });
  assert.ok(points.every(v => v < 0.002), "points out of place: " + points);

  // A dark post at the sharp distance, a bright wall far behind it, a glowing bar close by.
  const lens = await page.evaluate(() => {
    const { live, box, read, dark, air } = T, made = [live.add({ geom: box([-30, -30, -40.5], [30, 30, -40]), color: [0.5, 0.5, 0.5], glow: 2 }), live.add({ geom: box([-0.5, -30, -10.2], [0.5, 30, -10]), color: [0, 0, 0] }), live.add({ geom: box([-30, 0.35, -4.1], [30, 0.6, -4]), color: [1, 0, 0], glow: 3 })];
    const run = look => { Object.assign(live.look, look), live.lastViewProj = null; for (let i = 0; i < 24; ++i) live.frame({ eye: [0, 0, 0], to: [0, 0, -1], fov: 0.6, near: 0.5, far: 80, key: dark, lamps: [], air, focus: [0, 0, -10] }); return [read(live.past[1 - (live.frames & 1)].colors[0]), read(live.focused.colors[0])]; };
    const [raw, soft] = run({ lens: [0, 0.03, 20] }), W = live.w, at = (v, i, j, c = 1) => v[(j * W + i) * 4 + c], y = Math.round(live.h * 0.3); let edge = W >> 1; while (at(raw, edge, y) < 0.5) ++edge;
    let bar = live.h >> 1; while (at(raw, W >> 1, bar, 0) < 1) ++bar;
    const out = { post: Math.max(...[2, 3, 5, 8].map(k => at(soft, edge - k, y))), wall: Math.min(...[3, 5, 8, 12].map(k => at(soft, edge + k, y))), bright: at(raw, edge + 40, y), over: at(soft, W >> 1, bar - 4, 0), under: at(raw, W >> 1, bar - 4, 0), wide: at(soft, W >> 1, bar - 40, 0), sharpAt: live.sharpAt };
    for (const t of made) live.remove(t);
    // Tilted: stripes on a wall at the sharp distance stay in the band and go outside it.
    const stripes = Array.from({ length: 60 }, (_, i) => live.add({ geom: box([-6 + i * 0.2, -6, -10.2], [-5.9 + i * 0.2, 6, -10]), color: [0.5, 0.5, 0.5], glow: 2 })), tilted = run({ lens: [0, 0, 16], tilt: [0.5, 0.12, 0.4, 1] })[1];
    const swing = share => { const j = Math.round(live.h * share); let lo = 1e9, hi = 0; for (let i = W >> 2; i < W * 3 >> 2; ++i) lo = Math.min(lo, at(tilted, i, j)), hi = Math.max(hi, at(tilted, i, j)); return (hi - lo) / (hi + lo); };
    out.middle = swing(0.5), out.top = swing(0.96), out.bottom = swing(0.04); for (const t of stripes) live.remove(t); return out;
  });
  assert.ok(Math.abs(lens.sharpAt - 10) < 1e-6);
  assert.ok(lens.post < 0.03 * lens.bright, "what is behind runs over the sharp edge"), assert.ok(lens.wall > 0.85 * lens.bright, "the sharp thing darkens what is behind it");
  assert.ok(lens.under < 0.05 && lens.over > 0.3 && lens.wide < 0.05, "what is close by spreads over what is sharp, and no farther than its round");
  assert.ok(lens.middle > 0.95 && lens.top < 0.3 && lens.bottom < 0.3, "the band of a tilted lens");

  // The glow of a lamp in the air stops at a wall: with a table of what stands about it, against the light added up in small steps along each line of sight.
  const glow = await page.evaluate(() => {
    const { live, read, dark } = T, along = 128, round = 1024, lamp = { at: [0, 2, 0], reach: 10, color: [1, 0.8, 0.5], cast: 6, size: 0.01 }, wall = 0.6, high = 3.2, table = new Float32Array(along * round * 2);
    // A wall that stands at x = 0.6, without an end to either side, 3.2 high.
    for (let a = 0; a < round; ++a) { const c = Math.cos((a + 0.5) * 2 * Math.PI / round), d = c > 0 ? wall / c : 1e9; for (let b = 0; b < along; ++b) { const k = (a * along + b) * 2, near = b * 10 / along; table[k] = d < near ? (high - 2) / d : -1e6, table[k + 1] = d >= near && d < near + 10 / along ? d : 1e6; } }
    const told = changed => ({ along, round, lamps: [{ at: lamp.at, reach: 10, changed }] }), eye = [0, 5, 14], to = [0, 1.5, 0], fov = 0.6, air = { thick: 0.02, half: 1e6, foot: 0, color: [0, 0, 0], glare: 0 };
    const shot = shade => { live.lastViewProj = null, live.frames = 100; const o = { ...lamp }; if (shade !== undefined) o.shade = shade; live.frame({ eye, to, fov, near: 0.5, far: 60, key: dark, lamps: Array.from({ length: 6 }, (_, i) => i ? { at: [0, 900 + i, 0], reach: 0.1, color: [0, 0, 0], cast: 0, size: 0.01 } : o), air, focus: 14 }); return read(live.airs.colors[0]); };
    live.shades(told(true), new Float32Array(table.length).fill(-1e6)); const open = shot(0); live.shades(told(false), table); const kept = shot(0), first = live.lampTable; live.shades(told(true), table); const cut = shot(0);
    const W = live.airs.w, H = live.airs.h, inv = live.frameData.slice(48, 64), off = []; let least = 1, same = 0; for (let i = 0; i < open.length; ++i) same = Math.max(same, Math.abs(open[i] - kept[i]));
    for (let j = 4; j < H; j += 8) for (let i = 4; i < W; i += 8) {
      const x = (i + 0.5) / W * 2 - 1, y = (j + 0.5) / H * 2 - 1, v = [0, 1, 2, 3].map(r => inv[r] * x + inv[4 + r] * y + inv[8 + r] * 0.5 + inv[12 + r]), way = [0, 1, 2].map(c => v[c] / v[3] - eye[c]), n = Math.hypot(...way), e = lamp.at.map((c, k) => c - eye[k]), b = e.reduce((s, c, k) => s + c * way[k] / n, 0), h = Math.sqrt(Math.max(e.reduce((s, c) => s + c * c, 0) - b * b, 0.03)), k = (j * W + i) * 4;
      if (h > 6 || open[k] < 1e-5) continue; let lit = 0; const a0 = -Math.atan(b / h), a1 = Math.atan((60 - b) / h);
      for (let s = 0; s < 400; ++s) { const t = b + h * Math.tan(a0 + (a1 - a0) * (s + 0.5) / 400), p = eye.map((c, q) => c + way[q] / n * t), f = wall / p[0]; lit += Math.hypot(p[0], p[2]) >= 10 || p[0] <= wall || 2 + (p[1] - 2) * f >= high; }
      off.push(Math.abs(cut[k] / open[k] - lit / 400)), least = Math.min(least, cut[k] / open[k]);
    }
    off.sort((a, b) => a - b); return { points: off.length, mid: off[off.length >> 1], most: off[Math.floor(off.length * 0.95)], least, same, kept: first === live.lampTable };
  });
  assert.ok(glow.kept && glow.same === 0, "only what has changed is sent on"), assert.ok(glow.points > 300 && glow.least < 0.4 && glow.mid < 0.03 && glow.most < 0.14, "a glow behind a wall: " + JSON.stringify(glow));
  // Pictures that come too slowly: fewer points, lamps that go out one after the other, a lens that looks up fewer places; the light in the middle stays.
  const pace = await page.evaluate(() => {
    const { live, box, read, dark, air } = T, floor = live.add({ geom: box([-20, -1, -20], [20, 0, 20]), rough: 1, metal: 0 }), lamps = Array.from({ length: 24 }, (_, i) => ({ at: [0, 1.5, 3 - i * 0.6], reach: 1.6, color: [1, 1, 1], cast: 2, size: 0.01 }));
    live.look.lens = [0, 0.03, 20]; const run = n => { live.lastViewProj = null; for (let i = 0; i < n; ++i) live.frame({ eye: [0, 3, 6], to: [0, 0, 1], fov: 0.7, near: 0.5, far: 80, key: dark, lamps, air, focus: 6 }); const v = read(live.lit.colors[0]); return [v[((live.h >> 1) * live.w + (live.w >> 1)) * 4 + 1], live.w, live.shining.length]; };
    const best = run(2), steps = []; for (let i = 0; i < 400; ++i) { live.keepUp(40); if (i % 10 === 0) steps.push(run(1)[2]); } const least = run(2), error = live.gl.getError();
    live.remove(floor), live.scale = 1, live.most = { lamps: 24, lens: 48 }; return { best, least, steps, error, at: live.pace.at };
  });
  assert.equal(pace.error, 0), assert.equal(pace.best[1], 960), assert.equal(pace.best[2], 24), assert.ok(pace.steps.some(n => n > 8 && n < 24) && Math.min(...pace.steps) === 8, "lamps: " + pace.steps);
  assert.ok(pace.steps.every((n, i) => !i || pace.steps[i - 1] - n <= 5), "not all lamps at once"), assert.ok(Math.abs(pace.least[0] / pace.best[0] - 1) < 0.1 || pace.at === 0, "the light near by stays: " + JSON.stringify(pace));
  assert.deepEqual(wrong, []);
  console.log("Figures:", JSON.stringify({ shadows: shadows.out, points, lens, glow }));
} finally { await browser.close(); }
