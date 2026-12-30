// The waters that every style draws. Metres and seconds; x runs right, z towards the eye.
import { soft, forcesAt as forces, forceDepth, viewOf } from "./forces.mjs";

export { forceDepth, viewOf };
// The bands of an edge drive waves that run away from it.
export const forcesAt = (s, t, dt) => { const f = forces(s, t + (s.swell ? 60 : 0), dt); for (const b of f.bands) b[8] *= -1; return f; };
export const FRAME = .05;

const { sin, cos, exp, hypot, min, max, abs, floor, sqrt, PI, atan2 } = Math;
const mix = (a, b, t) => a + (b - a) * t;
const hash = (x, z) => { const s = sin(x * 127.1 + z * 311.7) * 43758.5453; return s - floor(s); };
function noise(x, z) {
	const i = floor(x), j = floor(z), f = x - i, g = z - j, u = f * f * (3 - 2 * f), v = g * g * (3 - 2 * g);
	return mix(mix(hash(i, j), hash(i + 1, j), u), mix(hash(i, j + 1), hash(i + 1, j + 1), u), v) * 2 - 1;
}
const rough = (x, z) => .55 * noise(x, z) + .28 * noise(2.1 * x + 7, 2.1 * z) + .17 * noise(4.3 * x, 4.3 * z + 5);
const crag = (x, z) => 1 - abs(noise(x, z)) * 1.2 - .5 * abs(noise(2.3 * x + 4, 2.3 * z)) - .25 * abs(noise(5 * x, 5 * z + 9));
const blend = (a, b, t) => a.map((v, i) => mix(v, b[i], t));
const grain = (c, x, z, k) => c.map(v => v * (1 + k * rough(x, z)));

// A stack of rock with a broken top, benches and steep sides; r its foot, h its height.
function stack(x, z, u, v, r, h, seed) {
	const a = atan2(z - v, x - u), d = hypot(x - u, z - v) / (r * (1 + .16 * sin(2 * a + seed) + .11 * sin(3 * a + 2 * seed) + .10 * noise(x / r * 2.4 + seed, z / r * 2.4)));
	if (d > 1.8) return -1e3;
	const side = 1 - soft(.50, 1.02, d), y = h * (side * (.80 + .20 * crag((x + seed * 9) / r * 1.5, z / r * 1.5)) + .12 * (1 - d)) + .5 * rough(x * 1.1, z * 1.1), step = h * .19, k = y / step, f = k - floor(k);
	return mix(y, (floor(k) + soft(.25, .85, f)) * step, .62) - max(0, d - 1) * h * 1.1;
}

const SAND = [.60, .47, .31], WET = [.30, .23, .15], ROCK = [.20, .175, .15], PALE = [.36, .31, .25], MUD = [.17, .125, .08], GRASS = [.13, .20, .05], GRAVEL = [.30, .27, .22];
const rocky = (y, x, z, k = 1) => grain(blend(ROCK, PALE, soft(-.35, .55, noise(x * .05 * k, z * .05 * k + y * .9 * k) + .5 * sin(y * 2.6 * k))), x * 1.3 * k, z * 1.3 * k, .35);

const LIGHTS = {
	day: { sun: [-.52, .60, -.35], sun_color: [1.12, 1.0, .82], sky: [.50, .63, .86], fog: [.64, .75, .84], up: [.09, .25, .60], low: [.62, .77, .90], glow: 1.1, mood: [0, 0] },
	shade: { sun: [-.45, .78, .42], sun_color: [1.05, .97, .80], sky: [.48, .60, .76], fog: [.60, .72, .76], up: [.12, .30, .62], low: [.62, .76, .84], glow: .8, mood: [0, 0] },
	dusk: { sun: [-.20, .155, -.96], sun_color: [1.20, .56, .24], sky: [.38, .36, .48], fog: [.74, .48, .40], up: [.11, .16, .38], low: [1.0, .56, .32], glow: 3, mood: [1, 0] },
	storm: { sun: [-.35, .55, -.75], sun_color: [.34, .35, .34], sky: [.40, .46, .50], fog: [.40, .46, .49], up: [.13, .17, .21], low: [.50, .56, .57], glow: .7, mood: [0, 1] },
};

const all = [
	{
		id: "cove", name: "礁石海湾", light: "day", span: 76, nodes: 161, sea: true, deep: 2.6, ridge: [.075, 2.1, 5.3, .22], wind: 4,
		eye: { to: [37, 1.0, 14], far: 42, yaw: -10, pitch: 12, fov: 40 }, manning: .025,
		// a beach in the front left, stacks in the surf; the sea comes from the back right
		bed: (x, z) => {
			const shore = 47 - .20 * x + 3.2 * sin(x * .13 + 1) + 1.5 * noise(x * .12, 2), up = z - shore;
			let y = up > 0 ? min(2.6 + .2 * noise(x * .2, z * .2), .085 * up) : max(-4.6, .078 * up - .0007 * up * up);
			y += .10 * rough(x * .35, z * .35) + .025 * sin(up * 1.1 + 2 * noise(x * .1, z * .1));
			for (const [u, v, r, h, s] of [[24, 19, 6.6, 9.4, 1.2], [33.5, 15.5, 4.0, 5.2, 3.1], [51, 26.5, 3.4, 2.5, 5.2], [16, 27, 3.0, 2.2, 2.2], [43, 35, 1.9, 1.1, 4.4], [59, 11, 4.4, 4.2, .4], [28.5, 31, 1.6, 1.0, 7.1], [4, 21, 6.4, 7.5, 6.0]]) y = max(y, stack(x, z, u, v, r, h + 2, s) - 2);
			return y;
		},
		color: (y, x, z) => { const shore = 47 - .20 * x + 3.2 * sin(x * .13 + 1) + 1.5 * noise(x * .12, 2), up = z - shore, sand = up > 0 ? .085 * up : max(-4.6, .078 * up - .0007 * up * up); return y > sand + .45 ? y > 6.4 && noise(x * .3, z * .3) > -.5 ? grain(GRASS, x, z, .3) : rocky(y, x, z) : grain(SAND, x * .9, z * .9, .16); },
		bands: [{ side: "north", wide: 9, wave: [.80, 6.4, .10] }], swell: [[.75, 6.4, .10, 1, 0]],
	},
	{
		id: "beach", name: "沙滩涌浪", light: "day", span: 64, nodes: 161, sea: true, deep: 1.7, ridge: [.05, 3.1, 1.2, .30], wind: 3,
		eye: { to: [31, .2, 25], far: 30, yaw: 38, pitch: 13, fov: 42 }, manning: .02,
		bed: (x, z) => { const up = z - 38 - 2.4 * sin(x * .11 + .4) - 1.2 * sin(x * .27); return min(2.4, max(-3.6, .072 * up)) - .30 * exp(-(((up + 13) / 4) ** 2)) + .28 * exp(-(((up + 20) / 4) ** 2)) + .05 * rough(x * .4, z * .4); },
		color: (y, x, z) => grain(SAND, x, z, .15), bands: [{ side: "north", wide: 8, wave: [.70, 6.8, .07] }], swell: [[.65, 6.8, .07, 1, 0]],
	},
	{
		id: "storm", name: "风暴外海", haze: .5, light: "storm", span: 620, nodes: 161, sea: true, deep: 30, ridge: [0, 1, 0, 0], wind: 24, heading: 1.28, rain: true,
		eye: { to: [310, 6, 250], far: 150, yaw: -14, pitch: 4.5, fov: 44 },
		bed: () => -60, color: () => MUD,
		swell: [[5.4, 10.5, .10, 1, 0], [3.0, 8.4, .42, 1, 1.7], [2.0, 7.2, -.5, 1, 4.1], [1.0, 6.0, .9, 1, 2.6]],
		bands: [{ side: "north", wide: 100, wave: [6.4, 10.5, .10] }, { side: "west", wide: 70, wave: [3.0, 8.4, .06] }, { side: "east", wide: 60, wave: [1.6, 8.1, .05] }, { side: "south", wide: 60, wave: [0, 1, 0] }],
	},
	{
		id: "island", name: "环礁小岛", light: "day", span: 260, nodes: 161, sea: true, deep: 5, ridge: [.035, 2.6, 7.7, .30], wind: 5,
		eye: { to: [130, 2, 126], far: 150, yaw: -24, pitch: 13, fov: 38 },
		bed: (x, z) => { const a = atan2(z - 120, x - 128), d = hypot(x - 128, z - 120) / (1 + .15 * sin(2 * a + .7) + .10 * sin(3 * a) + .06 * noise(x * .05, z * .05)); const hill = d < 40 ? 3.4 * (1 - (d / 40) ** 2) + 17 * max(0, 1 - hypot(x - 121, z - 113) / 22) ** 1.4 * (.75 + .35 * crag(x * .06, z * .06)) + .4 * rough(x * .09, z * .09) : max(-13, -.075 * (d - 40) - .0012 * (d - 40) ** 2); const ring = abs(d - 72 - 4 * noise(x * .03, z * .03)); return max(hill, -.55 - 5 * soft(.55, .05, abs(a - 1.2)) - .10 * max(0, ring - 3) ** 1.35 + .35 * rough(x * .12, z * .12)); },
		color: (y, x, z) => y > 9 ? rocky(y, x * .5, z * .5, .5) : y > 1.7 + .5 * noise(x * .1, z * .1) ? grain(GRASS, x * .25, z * .25, .5) : grain(SAND, x * .3, z * .3, .16),
		bands: [{ side: "north", wide: 26, wave: [.9, 8.5, .03] }, { side: "west", wide: 22, wave: [.35, 7, .02] }, { side: "south", wide: 20, wave: [0, 1, 0] }, { side: "east", wide: 20, wave: [0, 1, 0] }], swell: [[.85, 8.5, .03, 1, 0], [.3, 7, 1, .02, 1]],
	},
	{
		id: "falls", name: "山溪跌水", lead: 9, light: "shade", span: 26, nodes: 161, deep: .45, ridge: [.16, 1.5, 2.2, .1], wind: 0,
		eye: { to: [12.7, 1.0, 11.5], far: 13.5, yaw: 9, pitch: 20, fov: 46 }, manning: .035,
		bed: (x, z) => { const mid = 13 + 1.9 * sin(z * .30 + .5), s = z < 6 ? 0 : z < 11.4 ? 1 : z < 17 ? 2 : 3, at = [0, 6, 11.4, 17][s], half = 2.5 + .7 * noise(z * .4, 2), off = abs(x - mid);
			const fall = soft(5.4, 6.5, z) + soft(10.8, 11.9, z) + soft(16.4, 17.5, z), even = max(0, min(3.6, (z - 1.5) / 5.6)); let y = 2.9 - mix(fall, even, soft(half + .4, half + 3, off)) - .30 * soft(at + .2, at + 1.2, z) * (s ? 1 - soft(at + 1.6, at + 4.2, z) : 0) * soft(half + 1, half, off) + .07 * rough(x * 1.3, z * 1.3) + 1.25 * soft(half, half + 1.5, off) + .22 * max(0, off - half - 1.5) + .34 * crag(x * .33, z * .33) * soft(half + .3, half + 2.4, off);
			for (const [u, v, r, h] of [[11.7, 8.4, .75, .75], [14.6, 9.2, .5, .5], [13.2, 13.6, .6, .55], [10.9, 14.5, .85, .85], [14.1, 15.2, .45, .4], [12.2, 5.6, .5, .5], [12.6, 18.4, .6, .6], [10.6, 19.4, .8, .7], [15.6, 12.0, .9, 1.1], [10.0, 10.6, 1.0, 1.2]]) y = max(y, y - .5 + stack(x, z, u, v, r * 1.5, h * .8 + .5, u));
			return y; },
		color: (y, x, z) => { const off = abs(x - 13 - 1.9 * sin(z * .30 + .5)); return blend(rocky(y * 2, x * 2, z * 2, 2), grain(GRASS, x * 1.5, z * 1.5, .45), soft(3.4, 4.6, off + .8 * noise(x, z))); },
		fill: (x, z) => abs(x - 13 - 1.9 * sin(z * .30 + .5)) < 2.3 ? .16 : 0, source: { x: 13.8, z: 1.4, r: 1.7, rate: 6 }, bands: [{ side: "south", wide: 1.2, drain: 1 }],
	},
	{
		id: "pond", name: "池塘涟漪", light: "shade", span: 16, nodes: 161, deep: .5, lift: 2.4, ridge: [.20, 1.7, 4.2, .05], wind: 0, closed: true,
		eye: { to: [8, 0, 7], far: 8.6, yaw: 12, pitch: 17, fov: 46 },
		bed: (x, z) => { x *= 1.375, z *= 1.375; const d = hypot((x - 11) * .84, z - 10.5) / (6.6 + .9 * sin(2 * atan2(z - 10.5, x - 11) + 1) + .5 * noise(x * .7, z * .7)); let y = min(1.4, -1.35 + 1.62 * min(d, 1.8) ** 2.1) + .06 * rough(x, z) + .25 * max(0, d - 1.25); for (const [u, v, r, h] of [[6.4, 7.0, 1.3, 1.0], [15.8, 6.4, 1.0, .7], [8.4, 5.2, .7, .5], [14.6, 13.4, .8, .45]]) y = max(y, stack(x, z, u, v, r, h + 1.2, v) - 1.2); return y / 1.375; },
		color: (y, x, z) => { x *= 1.375, z *= 1.375; return y > -.3 && [[6.4, 7.0, 1.5], [15.8, 6.4, 1.2], [8.4, 5.2, .9], [14.6, 13.4, 1]].some(([u, v, r]) => hypot(x - u, z - v) < r) ? rocky(y * 2, x * 2, z * 2, 2) : blend(MUD, grain(GRASS, x * 1.3, z * 1.3, .45), soft(.05, .35, y + .1 * noise(x * 2, z * 2))); },
		taps: t => t % 1.1 < FRAME * .99 ? [[5 + 6 * hash(floor(t / 1.1), 3), 5 + 5 * hash(5, floor(t / 1.1)), .40, .22]] : [],
	},
	{
		id: "dusk", name: "落日湖面", haze: .16, light: "dusk", span: 150, nodes: 161, sea: true, deep: 3, lift: 1.5, ridge: [.13, 1.9, 9.3, .10], wind: 3.4,
		eye: { to: [75, 1, 84], far: 46, yaw: 4, pitch: 7, fov: 46 },
		bed: (x, z) => { let y = -4 + .3 * rough(x * .15, z * .15); for (const [u, v, r, h, s] of [[52, 52, 10, 5, 1.4], [38, 60, 6, 2.4, 3], [104, 40, 13, 6.5, 5.5], [96, 78, 2.8, 1.2, 2.5], [59, 88, 1.8, .8, 4]]) y = max(y, stack(x, z, u, v, r, h + 4, s) - 4); return y; },
		color: (y, x, z) => y > 2.6 ? grain(GRASS, x * .5, z * .5, .4) : rocky(y, x, z, .6),
		bands: [{ side: "north", wide: 16, wave: [.09, 3.6, .06] }, { side: "west", wide: 14, wave: [.05, 2.9, .05] }, { side: "south", wide: 14, wave: [0, 1, 0] }, { side: "east", wide: 14, wave: [0, 1, 0] }],
	},
];
export const SCENES = all.map(s => ({ rate: 1, heading: .6, manning: .02, bands: [], holes: [], taps: () => [], ...s }));

// Depth and speed at the start, on the nodes of the engine.
export function startOf(s) {
	const n = s.nodes, h = s.span / (n - 1), bed = new Float32Array(n * n), depth = new Float32Array(n * n), speed = new Float32Array(2 * n * n);
	for (let j = 0, k = 0; j < n; ++j) for (let i = 0; i < n; ++i, ++k) {
		const x = i * h, z = j * h; let up = 0, u = 0, v = 0;
		bed[k] = s.bed(x, z);
		for (const [a, T, dx, dz, phase] of s.swell ?? []) {
			const deep = max(.05, -bed[k]), w = 2 * PI / T, q = w * w / 9.81 / sqrt(Math.tanh(w * w / 9.81 * deep)), l = hypot(dx, dz), e = a * soft(.2, 2.5, deep) * sin(q * (x * dx + z * dz) / l + phase), c = w / q / deep;
			up += e, u += e * c * dx / l, v += e * c * dz / l;
		}
		depth[k] = s.fill ? s.fill(x, z) : max(0, up - bed[k]);
		if (depth[k] > 0) speed[2 * k] = u, speed[2 * k + 1] = v;
	}
	return { bed, depth, speed };
}

// A mesh of the bed, fine over the water and wider and wider beyond it.
function terrainOf(s, inner, outer) {
	const m = inner + 2 * outer, line = i => { const k = i - outer; return k < 0 ? -s.span * 3 * (-k / outer) ** 2.2 : k > inner ? s.span * (1 + 3 * ((k - inner) / outer) ** 2.2) : k / inner * s.span; };
	const w = m + 1, at = Array.from({ length: w }, (_, i) => line(i)), y = new Float32Array(w * w), positions = new Float32Array(w * w * 3), normals = new Float32Array(w * w * 3), colors = new Float32Array(w * w * 3), indices = new Uint32Array(m * m * 6);
	for (let j = 0, k = 0; j < w; ++j) for (let i = 0; i < w; ++i, ++k) y[k] = s.bed(at[i], at[j]);
	for (let j = 0, k = 0, q = 0; j < w; ++j) for (let i = 0; i < w; ++i, ++k) {
		const a = max(0, i - 1), b = min(m, i + 1), c = max(0, j - 1), d = min(m, j + 1), gx = (y[j * w + b] - y[j * w + a]) / (at[b] - at[a]), gz = (y[d * w + i] - y[c * w + i]) / (at[d] - at[c]), l = hypot(gx, 1, gz);
		positions.set([at[i], y[k], at[j]], 3 * k), normals.set([-gx / l, 1 / l, -gz / l], 3 * k), colors.set(s.color(y[k], at[i], at[j]), 3 * k);
		if (i < m && j < m) indices.set([k, k + w, k + 1, k + 1, k + w, k + w + 1], q), q += 6;
	}
	return { positions, normals, colors, indices };
}

export function lookOf(s) {
	const m = 256, bed = new Float32Array(m * m * 4);
	for (let j = 0, k = 0; j < m; ++j) for (let i = 0; i < m; ++i, ++k) { const x = (i + .5) / m * s.span, z = (j + .5) / m * s.span; bed.set([...s.color(s.bed(x, z), x, z), 1], 4 * k); }
	const L = LIGHTS[s.light], l = hypot(...L.sun), sun = L.sun.map(v => v / l), wide = 384, tall = 192, sky = new Float32Array(wide * tall * 4);
	for (let j = 0; j < tall; ++j) for (let i = 0; i < wide; ++i) {
		const a = ((i + .5) / wide - .5) * 2 * PI, e = (j + .5) / tall * PI / 2, r = [cos(e) * sin(a), sin(e), cos(e) * cos(a)], t = (1 - r[1]) ** 3.2;
		const near = max(0, r[0] * sun[0] + r[1] * sun[1] + r[2] * sun[2]), halo = L.glow * (.18 * near ** 24 + .10 * near ** 5 + 1.6 * near ** 900);
		const u = r[0] / (r[1] + .22) * 1.5 + 3, v = r[2] / (r[1] + .22) * 1.5, thick = soft(-.05, .5, rough(u, v) + .5 * rough(u * 3.1, v * 3.1)) * soft(.015, .16, r[1]);
		for (let c = 0; c < 3; ++c) { const clear = mix(L.up[c], L.low[c], t) + halo * L.sun_color[c]; sky[4 * (j * wide + i) + c] = s.light === "storm" ? clear * (1 - .55 * thick) : mix(clear, L.low[c] * .72 + L.sun_color[c] * (.24 + .5 * near ** 3), .62 * thick); }
		sky[4 * (j * wide + i) + 3] = 1;
	}
	return { light: { ...L, sun }, sky, skySize: [wide, tall], bed, grid: m, terrain: terrainOf(s, 384, 32), facets: terrainOf(s, 60, 12) };
}
