// Run with Node, Playwright and Chrome: snow and the styles of water in the
// live renderer. The light on snow against rays followed one by one, glints
// that show only in the sun, light through a wall of snow, water that shows
// what the engine tells of it, and colours of a flat style as they are picked.
// OUT=<folder> keeps the pictures.
import { createRequire } from "node:module";
import { execSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import assert from "node:assert/strict";

const need = createRequire(import.meta.url), { chromium } = (() => { try { return need("playwright"); } catch { return need(execSync("npm root -g").toString().trim() + "/playwright"); } })();
const browser = await chromium.launch({ channel: "chrome", headless: true, args: ["--use-angle=metal", "--enable-gpu"] });
try {
  const page = await browser.newPage({ viewport: { width: 960, height: 540 } }), wrong = [];
  page.on("pageerror", e => wrong.push(e.message)), page.on("console", m => { if (["error", "warning"].includes(m.type())) wrong.push(m.text()); });
  await page.route("http://looks.test/**", r => { const f = new URL(r.request().url()).pathname; r.fulfill(f === "/" ? { contentType: "text/html", body: "<body style='margin:0'><canvas id=c width=960 height=540></canvas>" } : { contentType: "text/javascript", body: readFileSync(new URL("../engines/render/live" + f, import.meta.url)) }); });
  await page.goto("http://looks.test/");
  const keep = async name => { if (process.env.OUT) writeFileSync(`${process.env.OUT}/${name}.png`, Buffer.from((await page.evaluate(() => T.picture())).split(",")[1], "base64")); };
  await page.evaluate(async () => {
    const { Live } = await import("/live.mjs"), { LOOKS } = await import("/styles.mjs"), M = await import("/math.mjs");
    const live = new Live(document.getElementById("c")), grey = new Uint8Array(16).fill(128); live.textures({ plain: { size: 2, span: 1, relief: 0, a: grey, b: grey } });
    const field = (n, size, high, tone) => {  // a square of ground about the middle
      const p = [], m = [], c = [], q = [], e = size / n; for (let j = 0; j <= n; ++j) for (let i = 0; i <= n; ++i) { const x = i * e - size / 2, z = j * e - size / 2; p.push(x, high(x, z), z), m.push(...M.unit([high(x - e, z) - high(x + e, z), 2 * e, high(x, z - e) - high(x, z + e)])), c.push(...tone(x, z)); if (i < n && j < n) { const k = j * (n + 1) + i; q.push(k, k + n + 1, k + 1, k + 1, k + n + 1, k + n + 2); } }
      return live.mesh({ positions: new Float32Array(p), normals: new Float32Array(m), colors: new Float32Array(c), indices: new Uint32Array(q) });
    };
    const read = t => { const gl = live.gl, id = gl.createFramebuffer(), v = new Float32Array(t.w * t.h * 4); gl.bindFramebuffer(gl.FRAMEBUFFER, id), gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, t, 0), gl.readPixels(0, 0, t.w, t.h, gl.RGBA, gl.FLOAT, v), gl.deleteFramebuffer(id); return v; };
    const sky = { thick: 0.0004, half: 60, foot: 0, color: [0.30, 0.42, 0.62], glare: 0.3 }; let last = null;
    const shoot = (o, n = 24) => { last = o, live.lastViewProj = null, live.frames = 100; for (let i = 0; i < n; ++i) live.frame({ near: 0.05, far: 400, air: sky, time: 3 + i / 60, focus: M.len(M.sub(o.to, o.eye)), ...o }); };
    globalThis.T = { live, LOOKS, M, field, read, shoot, picture: () => { shoot(last, 1); return live.canvas.toDataURL("image/png"); } };
  });

  // A trench as deep as a boot, across the way of a low sun.
  const snow = await page.evaluate(() => {
    const { live, M, field, read, shoot } = T, high = (x, z) => -0.16 * (1 - Math.min(1, Math.max(0, (Math.abs(x) - 0.14) / 0.05))) + 0.10 * Math.sin(x * 0.7) * Math.cos(z * 0.5) * Math.min(1, Math.max(0, Math.abs(x) - 0.5)), way = M.unit([0.8, 0.42, 0.1]);
    live.look = { ...live.look, shutter: 0, grain: 0, lens: [0, 0, 9] };
    const ground = live.add({ geom: field(480, 12, high, () => [0.9, 0.93, 0.97]), kind: "ground", snow: 1, rough: 0.9, metal: 0 }), key = { way, color: [9, 8.4, 7.4], soft: 0.005 };
    shoot({ eye: [-0.9, 0.75, 1.6], to: [0, -0.05, 0], fov: 0.7, key });
    // The shadow in the near map against a ray over the ground from the middle of each cell.
    const near = live.snow.maps[0], l = read(near.light), n = near.cells; let count = 0, dark = 0, off = 0, glow = 0;
    for (let j = 40; j < n - 40; j += 5) for (let i = 40; i < n - 40; i += 5) {
      const at = (u, v) => [near.area[0] + ((u + 0.5) / n - 0.5) * near.size, near.area[1] + ((v + 0.5) / n - 0.5) * near.size], shut = (x, z) => { const y = high(x, z) + 0.002; for (let t = 0.01; t < 1.4; t += 0.004) if (high(x + way[0] * t, z + way[2] * t) > y + way[1] * t) return true; return false; };
      const [x, z] = at(i, j); if (Math.max(Math.abs(x), Math.abs(z)) > 4) continue; const is = shut(x, z), e = 0.03; ++count, dark += is; if (l[(j * n + i) * 4] < 0.5 !== is && [[e, 0], [-e, 0], [0, e], [0, -e]].every(d => shut(x + d[0], z + d[1]) === is)) ++off;
    }
    const pass = soak => { live.style = { soak, sparkle: 0 }, shoot({ eye: [0.05, 0.6, 0.35], to: [0.16, -0.08, 0], fov: 0.5, key }, 4); return read(live.lit.colors[0]); }, a = pass(1), b = pass(0), sum = v => { let s = [0, 0, 0]; for (let i = 0; i < v.length; ++i) if (i % 4 < 3) s[i % 4] += v[i]; return s; }; const more = sum(a).map((v, k) => v - sum(b)[k]);
    // Glints: in the sun, and none when nothing but the sky shines.
    const glints = (key, sparkle) => { live.style = { sparkle }; shoot({ eye: [-1.6, 0.9, 1.2], to: [0.6, 0, -0.4], fov: 0.8, key }, 2); return read(live.lit.colors[0]); }, lots = key => { const a = glints(key, 1), b = glints(key, 0); let k = 0; for (let i = 0; i < a.length; i += 4) if (a[i + 1] > b[i + 1] * 1.3 + 1e-3) ++k; return k; };
    const out = { count, dark, off, more, sunny: lots(key), gray: lots({ ...key, color: [0, 0, 0] }) }; live.style = {}; return out;
  });
  assert.ok(snow.count > 5000 && snow.dark > 200 && snow.off <= snow.dark * 0.02, "shadow on snow: " + JSON.stringify(snow));
  assert.ok(snow.more.every(v => v > 0), "light comes through the wall: " + snow.more), assert.ok(snow.sunny > 100 && snow.gray === 0, "glints: " + [snow.sunny, snow.gray]);
  for (const [name, eye, to] of [["snow", [-1.6, 0.75, 1.6], [0, -0.05, 0]], ["snow-against", [-2.4, 0.5, 0.4], [0.6, 0, 0]], ["snow-close", [-0.08, 0.22, 0.30], [0.12, -0.02, 0.05]]]) await page.evaluate(([eye, to]) => T.shoot({ eye, to, fov: 0.75, key: { way: T.M.unit([0.8, 0.42, 0.1]), color: [9, 8.4, 7.4], soft: 0.005 } }, 60), [eye, to]), await keep(name);

  // A pool in a hollow, with waves, foam and a sheet of water in the air as the engine would tell them.
  await page.evaluate(() => {
    const { live, M, field } = T; for (const t of [...live.things]) live.remove(t);
    const n = 32, high = (x, z) => { const r = Math.hypot(x, z); return r < 5.5 ? -0.9 * (1 - (r / 5.5) ** 2) : 0.35 * (1 - Math.exp(-(r - 5.5) * 0.7)); };
    const ground = live.add({ geom: field(240, 30, high, (x, z) => high(x, z) > 0 ? [0.42, 0.34, 0.2] : [0.45, 0.38, 0.24]), kind: "ground", rough: 0.9, metal: 0 }); live.stand(ground, [16, 0, 16], [0, 0, 0, 1]);
    const still = new Float32Array(n * n), bed = new Float32Array(n * n); for (let j = 0; j < n; ++j) for (let i = 0; i < n; ++i) { const x = i - 15.5, z = j - 15.5; bed[j * n + i] = high(x, z), still[j * n + i] = Math.hypot(x, z) < 7.5 ? -0.05 : -1e6; } live.pools(n, still, bed), live.pools(n, still, bed);
    const c = 192, cell = 0.05, waves = new Float32Array(c * c * 2), gleam = new Float32Array(c * c * 2); for (let j = 0; j < c; ++j) for (let i = 0; i < c; ++i) { const x = (i - c / 2) * cell, z = (j - c / 2) * cell, r = Math.hypot(x, z), k = (j * c + i) * 2, ring = Math.exp(-(((r - 1.3) / 0.35) ** 2)); waves[k] = 0.05 * Math.cos((r - 1.3) * 9) * ring, waves[k + 1] = 0.5; gleam[k] = 1 + 1.6 * Math.cos((r - 1.3) * 9) * ring, gleam[k + 1] = 0.9 * Math.exp(-(((r - 0.5) / 0.3) ** 2)); }
    const veil = new Float32Array(17 * 192 * 7); for (let j = 0; j < 17; ++j) for (let i = 0; i < 192; ++i) { const a = i / 192 * 2 * Math.PI, u = 1 - j / 16, r = 0.35 + 0.22 * u * u, y = -0.05 + 0.45 * u * (0.8 + 0.2 * Math.sin(a * 9)); veil.set([16 + Math.cos(a) * r, y, 16 + Math.sin(a) * r, Math.cos(a) * 0.9, -0.4, Math.sin(a) * 0.9, 1.2 - u * (0.9 + 0.5 * Math.sin(a * 13))], (j * 192 + i) * 7); }
    const drops = new Float32Array(60 * 7); for (let i = 0; i < 60; ++i) { const a = i * 2.4, r = 0.4 + (i % 7) * 0.09; drops.set([16 + Math.cos(a) * r, 0.3 + (i % 11) * 0.06, 16 + Math.sin(a) * r, Math.cos(a), 1, Math.sin(a), 0.008 + (i % 5) * 0.003], i * 7); }
    const window_ = [16 - c / 2 * cell, 16 - c / 2 * cell, cell, c]; Object.assign(T, { told: () => live.waves(window_, waves, gleam), mute: () => live.waves(window_, waves), fly: () => (live.sheetsInAir(veil), live.spray(drops)), land: () => (live.sheetsInAir(new Float32Array(0)), live.spray(new Float32Array(0))) });
    T.water = { eye: [16, 1.9, 21.5], to: [16, 0, 15.5], fov: 0.8, key: { way: M.unit([-0.35, 0.55, -0.75]), color: [3, 2.9, 2.7], soft: 0.005 } };
  });
  const water = await page.evaluate(() => {
    const { live, read, shoot, water } = T, now = () => (shoot(water, 2), read(live.lit.colors[0])), far = (a, b) => { let k = 0; for (let i = 0; i < a.length; i += 4) if (Math.abs(a[i + 1] - b[i + 1]) > 0.05 * (a[i + 1] + 0.05)) ++k; return k; }; T.land(), T.mute(); const without = now(); T.told(); const told = now(); T.fly(); const flying = now();
    // Unknown and broken numbers are refused, and what was there stays.
    let refused = 0; for (const bad of [{ nothing: 1 }, { net: "a" }, { waterTint: "blue" }]) { live.style = { net: 2 }; try { live.style = bad; } catch { refused += live.style.net === 2; } } live.style = {};
    return { told: far(without, told), flying: far(told, flying), refused };
  });
  assert.ok(water.told > 2000, "what the engine tells of its waves shows: " + water.told), assert.ok(water.flying > 2000, "sheets in the air show: " + water.flying), assert.equal(water.refused, 3);
  await keep("water-plain");
  const looks = await page.evaluate(() => Object.keys(T.LOOKS)), seen = {};
  for (const name of looks.slice(1)) { seen[name] = await page.evaluate(name => { const { live, shoot, water } = T; live.style = T.LOOKS[name]; shoot(water, 60); shoot(water, 1); const gl = live.gl, v = new Uint8Array(4), W = live.canvas.width, H = live.canvas.height, all = new Uint8Array(W * H * 4); gl.bindFramebuffer(gl.FRAMEBUFFER, null), gl.readPixels(0, 0, W, H, gl.RGBA, gl.UNSIGNED_BYTE, all); const hues = new Map(); for (let i = 0; i < all.length; i += 4) { const k = all[i] << 16 | all[i + 1] << 8 | all[i + 2]; hues.set(k, (hues.get(k) ?? 0) + 1); } return { hues: hues.size, most: [...hues].sort((a, b) => b[1] - a[1]).slice(0, 3).map(([k, n]) => [k.toString(16).padStart(6, "0"), n]) }; }, name), await keep("water-" + name); }
  assert.ok(seen.pixel.hues <= 32, "thirty-two colours: " + seen.pixel.hues);
  const near = (a, b) => [0, 2, 4].every(i => Math.abs(parseInt(a.slice(i, i + 2), 16) - parseInt(b.slice(i, i + 2), 16)) <= 4);
  assert.ok(seen.cel.most.some(([c]) => near(c, "1467d8")), "a flat colour is shown as it is picked: " + JSON.stringify(seen.cel.most));
  assert.deepEqual(wrong, []);
  console.log("ok", JSON.stringify({ snow, water, seen: Object.fromEntries(Object.entries(seen).map(([k, v]) => [k, v.hues])) }));
} finally { await browser.close(); }
