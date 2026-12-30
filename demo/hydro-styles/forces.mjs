// How a water is driven from outside and seen.
const { sin, cos, exp, hypot, min, max, abs, PI } = Math;
const clamp = (v, a, b) => min(b, max(a, v));
export const soft = (a, b, v) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const SIDES = { south: [0, 1], north: [0, -1], east: [1, 0], west: [-1, 0] };
const G = 9.81;
// What acts between t and t + dt, as plain numbers: 12 for a band, 4 for a tap.
export function forcesAt(s, t, dt) {
	const bands = s.bands.filter(b => t < (b.until ?? Infinity)).map(b => {
		const [a, T, skew] = b.wave ?? [0, 1, 0], w = 2 * PI / T, ramp = soft(0, 1.6 * T, t);
		const rest = (b.rest ?? 0) + (b.fall ? b.fall[0] * soft(0, b.fall[1], t) : 0);
		// amplitude, phase, wave number along the edge, wave number inwards
		return [...SIDES[b.side], b.wide, b.drain === undefined ? 1 : 0, rest, a * ramp * (1 + .28 * sin(w * t * .19)), w * t, skew * w * w / G * 8, w * w / G, b.drain ?? .5, dt, 0];
	});
	const taps = s.taps(t).map(p => [...p]);
	return { bands, taps, holes: s.holes.map(h => [h.x, h.z, h.r, h.drain * dt * 6]), source: s.source ? [s.source.x, s.source.z, s.source.r, s.source.rate * dt / (PI * s.source.r ** 2 * .5)] : null };
}

// The depth of a node after these forces have acted on it.
export function forceDepth(f, span, bed, d, x, z) {
	for (const [sx, sz, wide, holds, rest, a, wt, along, inwards, pull] of f.bands) {
		const off = sx + sz > 0 ? span - (sx ? x : z) : sx ? x : z;
		if (off >= wide) continue;
		const k = 1 - soft(0, wide, off);
		if (holds) {
			const level = rest + a * sin(wt + inwards * off + along * ((sx ? z : x) - span / 2));
			d += .24 * k * (max(0, level - bed) - d);
		} else d *= 1 - pull * k;
	}
	for (const [u, v, r, up] of f.taps) {
		const q = ((x - u) ** 2 + (z - v) ** 2) / (r * r);
		if (q < 9) d += up * (1 - q) * exp(-q) * min(1, d / (.7 * abs(up)));  // no water is made: the sum over the plane is 0
	}
	for (const [u, v, r, pull] of f.holes) d *= 1 - min(.9, pull) * soft(r, .5 * r, hypot(x - u, z - v));
	if (f.source) {
		const [u, v, r, up] = f.source, q = hypot(x - u, z - v) / r;
		if (q < 1) d += up * (1 - q * q);
	}
	return max(0, d);
}

export function viewOf(s) {
	const { to, far, yaw, pitch, fov } = s.eye, a = yaw * PI / 180, p = pitch * PI / 180, back = [cos(p) * sin(a), sin(p), cos(p) * cos(a)];
	const forward = back.map(v => -v), side = [cos(a), 0, -sin(a)], up = [side[1] * forward[2] - side[2] * forward[1], side[2] * forward[0] - side[0] * forward[2], side[0] * forward[1] - side[1] * forward[0]];
	// fog: the drawing law squares distance * density, so a share of the span suits every size
	const thick = { storm: .55, overcast: .22, dusk: .30, indoor: .0 }[s.light] ?? .16;
	return { eye: to.map((v, i) => v + back[i] * far), forward, side, up, fov: fov * PI / 180, scale: s.span / 8, fog: thick / 32 };
}
