// Small vectors and matrices (column by column) for the live renderer and its hosts.
export const add = (a, b, k = 1) => [a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k];
export const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
export const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
export const len = a => Math.hypot(a[0], a[1], a[2]);
export const unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
export const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const same = () => new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
export function times(a, b, out = new Float32Array(16)) {
  for (let c = 0; c < 4; ++c) for (let r = 0; r < 4; ++r) { let s = 0; for (let k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k]; out[c * 4 + r] = s; }
  return out;
}
export function look(eye, to, up = [0, 1, 0]) {
  const z = unit(sub(eye, to)), x = unit(cross(Math.abs(dot(z, up)) > 0.9995 ? [1, 0, 0] : up, z)), y = cross(z, x);
  return new Float64Array([x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, -dot(x, eye), -dot(y, eye), -dot(z, eye), 1]);
}
export function lens(fov, ratio, near, far) { const f = 1 / Math.tan(fov / 2); return new Float64Array([f / ratio, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]); }
export const flat = (half, near, far) => new Float64Array([1 / half, 0, 0, 0, 0, 1 / half, 0, 0, 0, 0, -2 / (far - near), 0, 0, 0, -(far + near) / (far - near), 1]);
export function inverse(m) {
  const a = Array.from({ length: 4 }, (_, r) => [m[r], m[4 + r], m[8 + r], m[12 + r], +(r === 0), +(r === 1), +(r === 2), +(r === 3)]);
  for (let c = 0; c < 4; ++c) {
    let p = c; for (let r = c + 1; r < 4; ++r) if (Math.abs(a[r][c]) > Math.abs(a[p][c])) p = r;
    [a[c], a[p]] = [a[p], a[c]]; const d = a[c][c]; for (let k = 0; k < 8; ++k) a[c][k] /= d;
    for (let r = 0; r < 4; ++r) if (r !== c) { const f = a[r][c]; for (let k = 0; k < 8; ++k) a[r][k] -= f * a[c][k]; }
  }
  const o = new Float64Array(16); for (let r = 0; r < 4; ++r) for (let c = 0; c < 4; ++c) o[c * 4 + r] = a[r][c + 4]; return o;
}
// Place, turn as a quaternion x y z w.
export function stand(out, p, q = [0, 0, 0, 1]) {
  const [x, y, z, w] = q;
  out[0] = 1 - 2 * (y * y + z * z), out[1] = 2 * (x * y + z * w), out[2] = 2 * (x * z - y * w), out[3] = 0;
  out[4] = 2 * (x * y - z * w), out[5] = 1 - 2 * (x * x + z * z), out[6] = 2 * (y * z + x * w), out[7] = 0;
  out[8] = 2 * (x * z + y * w), out[9] = 2 * (y * z - x * w), out[10] = 1 - 2 * (x * x + y * y), out[11] = 0;
  out[12] = p[0], out[13] = p[1], out[14] = p[2], out[15] = 1;
  return out;
}
export const planes = m => [0, 1, 2].flatMap(r => [1, -1].map(s => { const p = [0, 1, 2, 3].map(c => m[c * 4 + 3] + s * m[c * 4 + r]), l = Math.hypot(p[0], p[1], p[2]); return p.map(v => v / l); }));
export const within = (all, p, r) => all.every(q => q[0] * p[0] + q[1] * p[1] + q[2] * p[2] + q[3] > -r);
