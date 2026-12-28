// Turns a texture as the engine tells it, eight numbers to a point, into the
// bytes the live renderer keeps: colour and height, slope, roughness and metal.
export function sheetsOf(v) {
  const n = v.length / 8, a = new Uint8Array(n * 4), b = new Uint8Array(n * 4), byte = x => Math.max(0, Math.min(255, Math.round(x * 255)));
  for (let i = 0; i < n; ++i) { for (let c = 0; c < 3; ++c) a[i * 4 + c] = byte(Math.sqrt(v[i * 8 + c])); a[i * 4 + 3] = byte(v[i * 8 + 3]), b[i * 4] = byte(0.5 + v[i * 8 + 4] * 0.25), b[i * 4 + 1] = byte(0.5 + v[i * 8 + 5] * 0.25), b[i * 4 + 2] = byte(v[i * 8 + 6]), b[i * 4 + 3] = byte(v[i * 8 + 7]); }
  return { a, b };
}
// The same for the wear of a surface, nine numbers to a cell of grime.wear.
export function wearOf(v, cells, size, under) {
  const n = cells * cells, a = new Uint8Array(n * 4), b = new Uint8Array(n * 4), byte = x => Math.max(0, Math.min(255, Math.round(x * 255)));
  for (let i = 0; i < n; ++i) { const k = i * 9; a[i * 4] = byte(v[k]), a[i * 4 + 1] = byte(v[k + 1]), a[i * 4 + 2] = byte((v[k + 2] * cells / size + 1) / 4), a[i * 4 + 3] = byte(v[k + 3]); for (let c = 0; c < 4; ++c) b[i * 4 + c] = byte(v[k + 4 + c]); }
  return { cells, size, under, a, b };
}

// Relief for figures made of points, cell by cell, as live.cast() takes it: the
// way each point faces and how far it stands out, from the outline, the dark
// lines drawn inside it and, by `shade`, how light it is painted. Points just
// outside the outline carry on what is next to them, so that its rim is clean.
export function reliefOf(pixels, w, h, [cw, ch], { round = 14, line = 5, dark = 34, shade = 0.004, steep = 0.55 } = {}) {
  const out = new Uint8Array(w * h * 4), n = cw * ch, a = new Uint8Array(n), light = new Float32Array(n), near = [1, -1, cw, -cw, cw + 1, cw - 1, 1 - cw, -cw - 1];
  const inside = (x, y) => x >= 0 && y >= 0 && x < cw && y < ch, far = src => {
    const d = new Float32Array(n), step = (i, x, y, dx, dy, k) => { const v = inside(x + dx, y + dy) ? d[i + dx + dy * cw] : 0; if (v + k < d[i]) d[i] = v + k; };
    for (let i = 0; i < n; ++i) d[i] = src(i) ? 0 : 99;
    for (let y = 0; y < ch; ++y) for (let x = 0; x < cw; ++x) { const i = y * cw + x; step(i, x, y, -1, 0, 1), step(i, x, y, 0, -1, 1), step(i, x, y, -1, -1, 1.41), step(i, x, y, 1, -1, 1.41); }
    for (let y = ch - 1; y >= 0; --y) for (let x = cw - 1; x >= 0; --x) { const i = y * cw + x; step(i, x, y, 1, 0, 1), step(i, x, y, 0, 1, 1), step(i, x, y, 1, 1, 1.41), step(i, x, y, -1, 1, 1.41); }
    return d;
  }, dome = (d, r) => r * Math.sqrt(1 - (1 - Math.min(d / r, 1)) ** 2), full = round * 0.95 + line * 0.5 + 255 * shade;
  for (let Y = 0; Y + ch <= h; Y += ch) for (let X = 0; X + cw <= w; X += cw) {
    let any = false; for (let i = 0; i < n; ++i) { const k = ((Y + Math.floor(i / cw)) * w + X + i % cw) * 4; a[i] = pixels[k + 3] > 127 ? 1 : 0, any ||= !!a[i], light[i] = pixels[k] * 0.3 + pixels[k + 1] * 0.59 + pixels[k + 2] * 0.11; }
    if (!any) continue;
    const rim = far(i => !a[i]), pen = far(i => !a[i] || light[i] < dark); let up = Float32Array.from(a, (v, i) => v ? dome(rim[i], round) * 0.95 + dome(pen[i], line) * 0.5 + light[i] * shade : 0);
    for (let r = 0; r < 2; ++r) { const was = up; up = was.slice(); for (let y = 0; y < ch; ++y) for (let x = 0; x < cw; ++x) { const i = y * cw + x; if (!a[i]) continue; let s = 0, m = 0; for (let q = -1; q < 2; ++q) for (let p = -1; p < 2; ++p) if (inside(x + p, y + q) && a[i + q * cw + p]) { const k = (2 - Math.abs(p)) * (2 - Math.abs(q)); s += was[i + q * cw + p] * k, m += k; } up[i] = s / m; } }
    for (let y = 0; y < ch; ++y) for (let x = 0; x < cw; ++x) {
      let i = y * cw + x; if (!a[i]) { const k = near.find(k => inside(x + Math.round(k - Math.round(k / cw) * cw), y + Math.round(k / cw)) && a[i + k]); if (k === undefined) continue; i += k; }
      const sx = i % cw, sy = Math.floor(i / cw), at = (dx, dy) => inside(sx + dx, sy + dy) ? up[i + dx + dy * cw] : 0, nx = (at(-1, 0) - at(1, 0)) * steep, ny = (at(0, 1) - at(0, -1)) * steep, l = Math.hypot(nx, ny, 1), o = ((Y + y) * w + X + x) * 4;
      out[o] = Math.round((nx / l * 0.5 + 0.5) * 255), out[o + 1] = Math.round((ny / l * 0.5 + 0.5) * 255), out[o + 2] = Math.round((0.5 / l + 0.5) * 255), out[o + 3] = Math.round(Math.min(1, up[i] / full) * 255);
    }
  }
  return out;
}

// Skins on the move, in half the room: places as shares of `unit` metres in 16
// bits, directions in 10 bits each way. live.mesh() and live.next() take them
// in place of plain numbers, together with `unit`.
export function packedPlaces(p, unit) {
  const n = p.length / 3, out = new Int16Array(n * 4), k = 32767 / unit;
  for (let i = 0, a = 0, b = 0; i < n; ++i, a += 3, b += 4) out[b] = Math.round(p[a] * k), out[b + 1] = Math.round(p[a + 1] * k), out[b + 2] = Math.round(p[a + 2] * k);
  return out;
}
export function packedWays(d) {
  const n = d.length / 3, out = new Int32Array(n);
  for (let i = 0, a = 0; i < n; ++i, a += 3) out[i] = (Math.round(d[a] * 511) & 1023) | (Math.round(d[a + 1] * 511) & 1023) << 10 | (Math.round(d[a + 2] * 511) & 1023) << 20;
  return out;
}

// Meshes in pieces and in several degrees of fineness, for live.mesh() to take
// as `pieces`, so that only what is in sight is drawn, and no finer than it
// shows. Small parts that hang together stay together, large ones are cut where
// cells of room meet. What lies in the same cell makes a piece, its largest
// parts first, so that from far off the first few of them are enough. For each
// of `grids`, in metres, corners that lie in one cell of it and face the same
// way are drawn as one: places stay as they are, only the indices are others.
// Gives the indices, how many of them make the whole mesh at its finest, and
// `rows` of `each` numbers a piece: middle, reach, then for each degree the
// first index and up to where the parts go that are as large as each of SIZES.
export const SIZES = [8, 2, 1, 0.5, 0.25, 0.12, 0.06, 0.03, 0.015, 0], STEP = 1 + SIZES.length;
const hash = (a, b, c) => { const h = (Math.imul(a, 73856093) ^ Math.imul(b, 19349663) ^ Math.imul(c, 83492791)) >>> 0; return h ^ h >>> 15; };
// For each corner the first one that is the same by three whole numbers.
function firsts(n, key) {
  let wide = 1; while (wide < n * 2) wide *= 2;
  const table = new Int32Array(wide).fill(-1), out = new Int32Array(n), keys = new Int32Array(n * 3), k = [0, 0, 0];
  for (let i = 0; i < n; ++i) {
    key(i, k), keys[i * 3] = k[0], keys[i * 3 + 1] = k[1], keys[i * 3 + 2] = k[2]; let h = hash(...k) & (wide - 1);
    for (; table[h] >= 0; h = (h + 1) & (wide - 1)) { const j = table[h] * 3; if (keys[j] === keys[i * 3] && keys[j + 1] === keys[i * 3 + 1] && keys[j + 2] === keys[i * 3 + 2]) break; }
    if (table[h] < 0) table[h] = i; out[i] = table[h];
  }
  return out;
}
const alike = (p, normals, grid) => firsts(p.length / 3, (i, k) => {
  const x = normals[i * 3], y = normals[i * 3 + 1], z = normals[i * 3 + 2], [a, b, c] = [Math.abs(x), Math.abs(y), Math.abs(z)], side = a > b && a > c ? x > 0 ? 0 : 1 : b > c ? y > 0 ? 2 : 3 : z > 0 ? 4 : 5;
  for (let c = 0; c < 3; ++c) k[c] = Math.floor(p[i * 3 + c] / grid); k[0] = k[0] * 6 + side;
});
// cells: lists of parts {size, count} that lie one after another in `fine`.
function lodsOf(cells, fine, positions, normals, grids) {
  const each = 4 + STEP * (1 + grids.length), rows = new Float32Array(cells.length * each), out = [fine]; let end = fine.length;
  cells.forEach((c, i) => {
    const row = i * each + 4; rows.set([...c.lo.map((v, k) => (v + c.hi[k]) / 2), Math.hypot(...c.lo.map((v, k) => c.hi[k] - v)) / 2], row - 4), rows.fill(c.parts[0].at, row, row + STEP);
    for (const p of c.parts) for (let l = SIZES.findIndex(s => p.size >= s); l < SIZES.length; ++l) rows[row + 1 + l] = p.at + p.count;
  });
  grids.forEach((grid, g) => {
    const same = alike(positions, normals, grid), some = new Uint32Array(fine.length); let n = 0;
    cells.forEach((c, i) => {
      const row = i * each + 4 + STEP * (g + 1), start = n; rows.fill(end + n, row, row + STEP);
      for (const p of c.parts) {
        for (let k = p.at; k < p.at + p.count; k += 3) { const a = same[fine[k]], b = same[fine[k + 1]], d = same[fine[k + 2]]; if (a !== b && b !== d && a !== d) some[n++] = a, some[n++] = b, some[n++] = d; }
        for (let l = SIZES.findIndex(s => p.size >= s); l < SIZES.length; ++l) rows[row + 1 + l] = end + n;
      }
      // Hardly fewer: the finer one does as well.
      const was = row - STEP; if (n - start > 0.85 * (rows[was + STEP - 1] - rows[was])) rows.copyWithin(row, was, was + STEP), n = start;
    });
    out.push(some.subarray(0, n)), end += n;
  });
  const indices = new Uint32Array(end); let at = 0; for (const o of out) indices.set(o, at), at += o.length;
  return { indices, pieces: { rows, each, grids: [0, ...grids], count: fine.length } };
}
export function piecesOf(positions, normals, indices, { cell = 32, grids = [0.02, 0.05, 0.12, 0.3] } = {}) {
  const n = positions.length / 3, bits = new Int32Array(positions.buffer, positions.byteOffset, n * 3), up = firsts(n, (i, k) => { k[0] = bits[i * 3], k[1] = bits[i * 3 + 1], k[2] = bits[i * 3 + 2]; });
  const root = i => { while (up[i] !== i) up[i] = up[up[i]], i = up[i]; return i; };
  for (let i = 0; i < indices.length; i += 3) { const a = root(indices[i]); up[root(indices[i + 1])] = a, up[root(indices[i + 2])] = a; }
  const parts = new Map();
  for (let i = 0; i < indices.length; i += 3) {
    const r = root(indices[i]); let p = parts.get(r); if (!p) parts.set(r, p = { lo: [1e9, 1e9, 1e9], hi: [-1e9, -1e9, -1e9], count: 0 }); p.count += 3;
    for (let k = 0; k < 3; ++k) for (let c = 0, v = indices[i + k] * 3; c < 3; ++c) { const x = positions[v + c]; if (x < p.lo[c]) p.lo[c] = x; if (x > p.hi[c]) p.hi[c] = x; }
  }
  // What is longer than a cell would make its neighbours seem in sight: such go by themselves, with those as long.
  const cells = new Map(), into = (lo, hi, size) => {
    const by = cell * Math.max(1, 2 ** Math.ceil(Math.log2(Math.max(1e-3, 2 * size / cell)))), key = by + ":" + lo.map((v, c) => Math.floor((v + hi[c]) / 2 / by)).join();
    let c = cells.get(key); if (!c) cells.set(key, c = { parts: [], whole: null, lo: [1e9, 1e9, 1e9], hi: [-1e9, -1e9, -1e9] });
    for (let k = 0; k < 3; ++k) c.lo[k] = Math.min(c.lo[k], lo[k]), c.hi[k] = Math.max(c.hi[k], hi[k]);
    return c;
  };
  for (const p of parts.values()) if ((p.size = Math.hypot(...p.lo.map((v, c) => p.hi[c] - v)) / 2) <= cell / 4) into(p.lo, p.hi, p.size).parts.push(p); else p.cut = true;
  const of = new Array(indices.length / 3);
  for (let i = 0; i < indices.length; i += 3) {
    let p = parts.get(root(indices[i]));
    if (p.cut) {
      const [a, b, c] = [indices[i] * 3, indices[i + 1] * 3, indices[i + 2] * 3], lo = [0, 1, 2].map(k => Math.min(positions[a + k], positions[b + k], positions[c + k])), hi = [0, 1, 2].map(k => Math.max(positions[a + k], positions[b + k], positions[c + k]));
      const home = into(lo, hi, Math.hypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]) / 2);
      if (!home.whole) home.parts.push(home.whole = { size: SIZES[0], count: 0 });
      p = home.whole, p.count += 3;
    }
    of[i / 3] = p;
  }
  const all = [...cells.values()], fine = new Uint32Array(indices.length); let at = 0;
  for (const c of all) { c.parts.sort((a, b) => b.size - a.size); for (const p of c.parts) p.at = p.put = at, at += p.count; }
  for (let i = 0; i < indices.length; i += 3) { const p = of[i / 3]; fine[p.put++] = indices[i], fine[p.put++] = indices[i + 1], fine[p.put++] = indices[i + 2]; }
  return lodsOf(all, fine, positions, normals, grids);
}
// The same for a skin that bends: all of it is one piece, wherever it goes, and
// its grids go by how long its sides are.
export function coarserOf(positions, normals, indices, times = [1.2, 2.4, 5, 10]) {
  let sum = 0, n = 0; for (let i = 0; i < indices.length; i += 33) { const a = indices[i - i % 3] * 3, b = indices[i - i % 3 + 1] * 3; sum += Math.hypot(positions[a] - positions[b], positions[a + 1] - positions[b + 1], positions[a + 2] - positions[b + 2]), ++n; }
  const o = lodsOf([{ parts: [{ size: SIZES[0], at: 0, count: indices.length }], lo: [0, 0, 0], hi: [0, 0, 0] }], indices, positions, normals, times.map(t => t * sum / Math.max(1, n)));
  return o.pieces.whole = true, o;
}
