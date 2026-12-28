// What the grime engine lays out, drawn: webs with all their fine threads,
// strings that slime draws from a sole, and acid at work.
import { HEAD, FRAME, ROUND, AIR } from "./laws.mjs";
import { CLEAR, THREAD_F, SILK_F } from "./draw.mjs";

// Rows of pieces lie in two textures, the last state and the one it goes to.
const WIDE = 2048, NEVER = "vec4(0.0, 0.0, -2.0, 1.0)";
const ROWS = `${ROUND}${AIR} out vec3 round; out vec4 haze_; uniform sampler2D past_, now_; uniform float share, old_;
vec4 cell(sampler2D t, int i) { return texelFetch(t, ivec2(i % ${WIDE}, i / ${WIDE}), 0); }
vec4 end_(int row, int k) { vec4 b = cell(now_, row * 2 + k), a = cell(past_, row * 2 + k); if (b.w <= 0.0 || a.w <= 0.0) return b; return mix(a, b, share); }
out vec3 at, run, aside; out float across, cover, stuff;
// A band that faces the eye, never thinner than a point of the picture; what it is thinner than that, it covers less.
void band(vec3 p, vec3 d, float r, float v, float gain) {
  float l = length(d); run = l > 1e-7 ? d / l : vec3(0.0, 1.0, 0.0); aside = normalize(cross(run, eye.xyz - p) + vec3(1e-9, 0.0, 0.0));
  vec4 c = viewProj * vec4(p, 1.0); float dot_ = c.w * 2.0 / (screen.y * length(vec3(viewProj[0][1], viewProj[1][1], viewProj[2][1]))), wide_ = max(r * 1.15, dot_ * 1.25);
  cover = clamp(r * 1.9 / wide_ * gain, 0.0, 1.0); across = v; stuff = old_; at = p + aside * v * wide_; gl_Position = viewProj * vec4(at, 1.0);
  vec3 out_ = normalize(cross(aside, run)); if (dot(out_, eye.xyz - at) < 0.0) out_ = -out_; round = (roundOn(at, vec3(0.0, 1.0, 0.0)) + roundOn(at, out_)) * 0.55, haze_ = plainAir(at);
}`;
export const LINE_V = `${HEAD}${FRAME}precision highp sampler2D; uniform float first, gain; ${ROWS}
void main() {
  int row = int(first) + gl_InstanceID; vec4 a = end_(row, 0), b = end_(row, 1); float k = float(gl_VertexID >> 1);
  band(mix(a.xyz, b.xyz, k), b.xyz - a.xyz, mix(a.w, b.w, k), float(gl_VertexID & 1) * 2.0 - 1.0, gain); if (a.w <= 0.0) gl_Position = ${NEVER};
}`;
// A fine thread sags by what it is longer than the way between its ends, and
// bends the way the web goes; torn off at one end it hangs from the other.
// It is drawn in as many parts as its bend can be seen in.
const partsOf = px => px > 700 ? 5 : px > 260 ? 3 : 2;
export const FINE_V = `${HEAD}${FRAME}precision highp sampler2D; uniform float first, gain, parts; uniform sampler2D fine_; uniform vec3 drift; ${ROWS}
void main() {
  int i = (int(first) + gl_InstanceID) * 2; vec4 f = cell(fine_, i), g = cell(fine_, i + 1); int ra = int(f.x), rb = int(f.z);
  vec4 a0 = end_(ra, 0), a1 = end_(ra, 1), b0 = end_(rb, 0), b1 = end_(rb, 1); bool la = a0.w > 0.0, lb = b0.w > 0.0;
  vec3 p = mix(a0.xyz, a1.xyz, f.y), q = mix(b0.xyz, b1.xyz, f.w); if (!la) { vec3 t = p; p = q; q = t; }
  float d = distance(p, q), rest = g.y, swing = float(gl_InstanceID % 17) * 0.37, wind = length(drift); vec3 pull = normalize(vec3(0.0, -1.0, 0.0) + drift * 2.6 + wind * 0.8 * vec3(sin(eye.w * 5.0 + swing), 0.4 * sin(eye.w * 7.3 + swing * 3.0), cos(eye.w * 4.3 + swing * 2.0)));
  bool torn = !la || !lb || d > rest * 2.2; if (torn) q = p + pull * rest * 0.6, d = rest * 0.6;
  float sag = torn || rest <= d ? 0.0 : d * sqrt(0.375 * (rest / max(d, 1e-6) - 1.0)); if (!torn) sag += min(wind * 0.10, 0.10) * d;
  float u = float(gl_VertexID >> 1) / parts; vec3 w = mix(p, q, u) + pull * 4.0 * u * (1.0 - u) * sag, along = q - p + pull * 4.0 * (1.0 - 2.0 * u) * sag;
  band(w, along, g.x, float(gl_VertexID & 1) * 2.0 - 1.0, gain); if (!la && !lb) gl_Position = ${NEVER};
}`;

export class Silk {
  constructor(live) { this.live = live, this.kinds = [null, null], this.webs = [], this.many = 1; }
  // Whole tables: `which` 1 for grime.threads, 0 for grime.cobwebs; plan is grime.web_rows.
  lay(which, rows, fine, plan) {
    const { live } = this, { gl } = live, old = this.kinds[which], count = rows.length / 9, high = n => Math.max(1, Math.ceil(n * 2 / WIDE));
    for (const t of old ? [...old.at, old.fine] : []) gl.deleteTexture(t);
    const make = n => live.sheet(WIDE, high(n), gl.RGBA32F, { smooth: false }), k = this.kinds[which] = { count, rows: new Float32Array(WIDE * high(count) * 4), at: [make(count), make(count)], on: 0, fine: make(fine.length / 6), last: [], share: 1 };
    this.take(k, rows, 0, count), k.old = rows;
    for (const t of k.at) gl.bindTexture(gl.TEXTURE_2D, t), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, WIDE, t.h, gl.RGBA, gl.FLOAT, k.rows);
    const f = new Float32Array(WIDE * k.fine.h * 4); for (let i = 0, o = 0; i < fine.length; i += 6, o += 8) for (let c = 0; c < 6; ++c) f[o + c] = fine[i + c];
    gl.bindTexture(gl.TEXTURE_2D, k.fine), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, WIDE, k.fine.h, gl.RGBA, gl.FLOAT, f);
    this.webs = this.webs.filter(w => w.which !== which);
    for (let i = 0; i < plan.length; i += 6) if (plan[i + 1] === which) { const w = { which, first: plan[i + 2], count: plan[i + 3], from: plan[i + 4], fines: plan[i + 5], drift: [0, 0, 0], goal: [0, 0, 0], old: rows[plan[i + 2] * 9 + 8] }; this.box(w, k), this.webs.push(w); }
  }
  take(k, rows, first, count, at = first) { for (let i = 0; i < count; ++i) for (let c = 0; c < 8; ++c) k.rows[(first + i) * 8 + c] = rows[(at + i) * 9 + c]; }
  box(w, k) {
    let lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]; const r = k.rows;
    for (let i = w.first * 8, end = i + w.count * 8; i < end; i += 4) if (r[i + 3] > 0) for (let c = 0; c < 3; ++c) { const v = r[i + c]; if (v < lo[c]) lo[c] = v; if (v > hi[c]) hi[c] = v; }
    w.middle = lo.map((v, c) => (v + hi[c]) / 2), w.reach = lo[0] > hi[0] ? 0 : Math.hypot(...lo.map((v, c) => (hi[c] - v) / 2)) + 0.05;
  }
  send(k, tex, first, count) {
    const gl = this.live.gl; gl.bindTexture(gl.TEXTURE_2D, tex);
    for (let i = first * 2, end = i + count * 2; i < end;) { const x = i % WIDE, n = Math.min(WIDE - x, end - i); gl.texSubImage2D(gl.TEXTURE_2D, 0, x, i / WIDE | 0, n, 1, gl.RGBA, gl.FLOAT, k.rows, i * 4), i += n; }
  }
  // The webs that moved, as grime.stirs and grime.stirred give them; dt: s since the last state.
  stir(stirs, rows, dt) {
    const by = [[], []]; let at = 0;
    for (const w of this.webs) w.goal = [0, 0, 0];
    this.find ??= null; if (this.found !== this.webs) this.found = this.webs, this.find = new Map(this.webs.map(w => [w.which + ":" + w.first, w]));
    for (let i = 0; i < stirs.length; i += 3) {
      const [which, first, count] = [stirs[i], stirs[i + 1], stirs[i + 2]], k = this.kinds[which], w = this.find.get(which + ":" + first);
      if (k && w) {
        const go = [0, 0, 0]; let n = 0;
        for (let j = 0; j < count; j += 3) { const o = (first + j) * 8, q = (at + j) * 9; if (k.rows[o + 3] > 0 && rows[q + 3] > 0) { ++n; for (let c = 0; c < 3; ++c) go[c] += rows[q + c] - k.rows[o + c]; } }
        w.goal = go.map(v => n ? Math.max(-1.5, Math.min(1.5, v / n / dt)) : 0);
        this.take(k, rows, first, count, at), this.box(w, k), by[which].push([first, count]);
      }
      at += count;
    }
    this.kinds.forEach((k, which) => {
      if (!k) return;
      // The older texture becomes the newer one: it lacks what moved now and what moved the time before.
      k.on = 1 - k.on; const seen = new Set(by[which].map(([f]) => f));
      for (const [f, n] of [...by[which], ...k.last.filter(([f]) => !seen.has(f))]) this.send(k, k.at[k.on], f, n);
      k.last = by[which], k.share = 0;
    });
  }
  set share(v) { for (const k of this.kinds) if (k) k.share = v; }
  draw(within, eye, values, tall, dt) {
    const { live } = this, { gl } = live, near = []; let all = 0;
    for (const w of this.webs) {
      for (let c = 0; c < 3; ++c) w.drift[c] += (w.goal[c] - w.drift[c]) * (1 - Math.exp(-dt * 5));
      if (!w.reach || !within(w.middle, w.reach)) continue;
      const d = Math.max(0.3, Math.hypot(...w.middle.map((v, c) => v - eye[c])) - w.reach * 0.7), px = w.reach * 2 / d * tall * 0.9;
      if (px < 3) continue;
      // As many as there is room for in the picture; fewer that cover more look the same.
      const n = Math.min(w.fines, Math.ceil(px * 5 * this.many)); all += n, near.push([w, n, partsOf(px)]);
    }
    this.many = Math.min(1, Math.max(0.15, this.many * (all > 240000 ? 0.9 : 1.03))), this.drawn = all;
    // Of each web the lamps that can reach it: the others need not be asked for every point.
    for (const o of near) { const { middle: m, reach: r } = o[0]; o.push(live.shining.flatMap((l, i) => { const to = m.map((v, c) => v - l.at[c]), d = Math.hypot(...to); if (d > l.reach + r) return []; if (l.way && l.beam?.[1] > 0 && d > r) { const c = Math.max(-1, Math.min(1, to.reduce((s, v, k) => s + v * l.way[k], 0) / d)); if (Math.acos(c) - Math.asin(r / d) > l.beam[1]) return []; } return i; })); }
    for (const [name, source] of [["line", LINE_V], ["fine", FINE_V]]) {
      const p = live.program("silk_" + name, source, SILK_F), at = n => p.at.get(n)?.at; gl.bindVertexArray(live.none);
      for (const which of [0, 1]) {
        const k = this.kinds[which]; if (!k) continue;
        live.use(p, { ...values, now_: k.at[k.on], past_: k.at[1 - k.on], share: k.share, fine_: k.fine });
        for (const [w, n, parts, lamps] of near) {
          if (w.which !== which || (name === "fine" && !n)) continue;
          gl.uniform1i(at("nears"), lamps.length + 1); if (lamps.length) gl.uniform1iv(at("near_[0]"), lamps);
          gl.uniform1f(at("old_"), w.old), gl.uniform1f(at("first"), name === "line" ? w.first : w.from), gl.uniform1f(at("gain"), name === "line" ? 1 : Math.min(4, w.fines / n));
          if (name === "fine") gl.uniform3fv(at("drift"), w.drift), gl.uniform1f(at("parts"), parts);
          gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, name === "line" ? 4 : parts * 2 + 2, name === "line" ? w.count : n);
        }
      }
    }
  }
}

// Strings of slime between the ground and a sole, thick at both ends, with a
// neck that thins; parted, each half draws back.
export const PULL_V = `${HEAD}${FRAME} layout(location = 0) in vec4 from; layout(location = 1) in vec4 to_; layout(location = 2) in vec3 more_; uniform vec3 left_, right_;
out vec3 at, run, aside; out float across, cover, stuff;
void main() {
  float u = float(gl_VertexID >> 1) / 16.0, v = float(gl_VertexID & 1) * 2.0 - 1.0; vec3 a = from.xyz, b = to_.xyz + (more_.z > 0.5 ? right_ : left_), d = b - a; float l = length(d);
  float lean = 4.0 * u * (1.0 - u) * 0.05 * l * (fract(from.x * 91.7) - 0.3); vec3 p = mix(a, b, u) - vec3(0.0, lean, 0.0);
  float r = from.w * (to_.w + (1.0 - to_.w) * pow(abs(2.0 * u - 1.0), 1.6) + 1.6 * exp(-u * l / 0.012) + 1.1 * exp(-(1.0 - u) * l / 0.010)) * (1.0 - 0.6 * more_.x); if (more_.x > 0.0) r *= smoothstep(more_.x * 0.55, more_.x * 0.55 + 0.10, abs(u - 0.55));
  run = l > 1e-6 ? d / l : vec3(0.0, 1.0, 0.0); aside = normalize(cross(run, eye.xyz - p) + vec3(1e-9, 0.0, 0.0)); vec4 c = viewProj * vec4(p, 1.0);
  float dot_ = c.w * 2.0 / (screen.y * length(vec3(viewProj[0][1], viewProj[1][1], viewProj[2][1]))), wide_ = r > 1e-5 ? max(r, dot_ * 0.9) : 0.0; cover = clamp(r * 1.6 / max(wide_, 1e-6), 0.0, 1.0); across = v; stuff = 1.0;
  at = p + aside * v * wide_; gl_Position = from.w <= 0.0 || l > 1.2 ? ${NEVER} : viewProj * vec4(at, 1.0);
}`;

// Acid that flies: round, heavy, glowing yellow and green where light goes through.
export const SPIT_V = `${HEAD}${FRAME} layout(location = 0) in vec3 at0; layout(location = 1) in vec3 speed; layout(location = 2) in float size; uniform float ago; out vec2 q; out vec3 at, side, up;
void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; q = c; vec3 p = at0 - speed * ago, to = normalize(eye.xyz - p); float v = length(speed); vec3 way = v > 0.05 ? speed / v : vec3(0.0, 1.0, 0.0);
  side = normalize(cross(to, way) + vec3(1e-6, 0.0, 0.0)), up = cross(side, to) * (dot(cross(side, to), way) < 0.0 ? -1.0 : 1.0); float r = max(size, 0.004) * (1.0 + 0.10 * sin(eye.w * 23.0 + size * 900.0));
  at = p + side * c.x * r * 1.08 + up * c.y * (r * 1.08 + min(v * 0.02, r * 1.4)); gl_Position = size > 0.0 ? viewProj * vec4(at, 1.0) : ${NEVER}; }`;
export const SPIT_F = `${CLEAR} in vec2 q; in vec3 at, side, up;
void main() {
  vec2 w = q + 0.16 * (vec2(lump(q * 2.3 + at.xz * 3.0 + eye.w * 3.0), lump(q * 2.3 + 9.0 + at.zy * 3.0)) - 0.5); float r = dot(w, w); if (r > 0.92) discard;
  vec3 view = normalize(eye.xyz - at), n = normalize(side * w.x + up * w.y + view * sqrt(1.0 - r)); float key = keyFast(at), rim = 0.03 + 0.97 * pow(1.0 - max(dot(n, view), 0.0), 5.0);
  Surface s = Surface(at, n, view, vec3(0.40, 0.55, 0.05), 0.12, 0.0, 0.0, 0.6, 2, vec3(0.0)); vec3 room_ = roundOn(at, n) + roundOn(at, -n) * 0.7;
  vec3 c = vec3(0.46, 0.62, 0.07) * (room_ + keyColor.rgb * key * 0.3) + mirrored(reflect(-view, n), 0.1) * rim + lit(s, keyWay.xyz, 0.05) * keyColor.rgb * key + lampsOn(s, 0.0); vec4 f = plainAir(at);
  o = vec4(c * f.a + f.rgb, 0.94 * smoothstep(0.92, 0.70, r));
}`;
// Bubbles in it: thin skins that swell, thin out at the top and burst.
export const BUBBLE_V = `${HEAD}${FRAME} layout(location = 0) in vec4 ball; layout(location = 1) in float age; out vec2 q; out vec3 at, side, up; out float grown;
void main() { q = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; grown = age; float r = ball.w * smoothstep(0.0, 0.35, age + 0.08) * (age > 0.93 ? 1.25 : 1.0); vec3 p = ball.xyz + vec3(0.0, r * 0.25, 0.0), to = normalize(eye.xyz - p);
  side = normalize(cross(vec3(0.0, 1.0, 0.0), to) + vec3(1e-6, 0.0, 0.0)), up = cross(to, side); at = p + (side * q.x + up * q.y) * r + to * r * 0.5; gl_Position = viewProj * vec4(at, 1.0); }`;
export const BUBBLE_F = `${CLEAR} in vec2 q; in vec3 at, side, up; in float grown;
void main() {
  float r = dot(q, q); if (r > 1.0) discard; vec3 view = normalize(eye.xyz - at), n = normalize(side * q.x + up * q.y + view * sqrt(1.0 - r)); if (n.y < -0.25) discard;
  float nv = max(dot(n, view), 0.0), rim = pow(1.0 - nv, 2.5), key = keyFast(at); vec3 back = texture(behind, gl_FragCoord.xy * screen.zw + (viewProj * vec4(n, 0.0)).xy * 0.012 * rim).rgb;
  Surface s = Surface(at, n, view, vec3(0.3, 0.4, 0.05), 0.07, 0.0, 0.0, 0.7, 2, vec3(0.0)); vec3 skin = vec3(0.50, 0.62, 0.12) * (roundOn(at, n) + keyColor.rgb * key * 0.25);
  vec3 c = mix(back * vec3(0.93, 1.0, 0.72), skin, 0.16 + 0.60 * rim) + mirrored(reflect(-view, n), 0.05) * (0.04 + 0.96 * pow(1.0 - nv, 5.0)) + lit(s, keyWay.xyz, 0.05) * keyColor.rgb * key + lampsOn(s, 0.0);
  float a = grown > 0.93 ? rim * 0.8 : 1.0; o = vec4(c, a * smoothstep(1.0, 0.88, r));
}`;
// Fumes: soft, lit by the room, thin where they meet what is solid.
export const FUME_V = `${HEAD}${FRAME} layout(location = 0) in vec4 ball; layout(location = 1) in float thick; out vec2 q; out vec3 at; out float much, size;
void main() { q = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; much = thick; size = ball.w; vec3 to = normalize(eye.xyz - ball.xyz), side = normalize(cross(vec3(0.0, 1.0, 0.0), to) + vec3(1e-6, 0.0, 0.0)); at = ball.xyz + (side * q.x + cross(to, side) * q.y) * ball.w * 1.5; gl_Position = thick > 0.0 ? viewProj * vec4(at, 1.0) : ${NEVER}; }`;
export const FUME_F = `${CLEAR} in vec2 q; in vec3 at; in float much, size;
void main() {
  float r = dot(q, q); if (r > 1.0) discard; vec3 view = normalize(eye.xyz - at); vec2 u = at.xy * 3.1 + at.z * vec2(1.7, 2.3); float t = eye.w, wisp = heap(u + vec2(0.13 * t, -0.42 * t)) * 0.65 + heap(u * 2.3 + vec2(-0.2 * t, -0.7 * t)) * 0.35;
  vec3 solid = placeOf(gl_FragCoord.xy * screen.zw, texture(depth, gl_FragCoord.xy * screen.zw).r); float soft = smoothstep(0.0, 0.35 * size + 0.05, distance(solid, eye.xyz) - distance(at, eye.xyz)) * smoothstep(0.3, 1.0, distance(at, eye.xyz));
  float edge = pow(1.0 - r, 1.2), a = much * edge * smoothstep(0.62 - 0.30 * edge, 0.92 - 0.22 * edge, wisp + 0.12) * soft * 0.6, key = keyFast(at); Surface s = Surface(at, view, view, vec3(0.62, 0.68, 0.46), 0.9, 0.0, 0.0, 0.0, 0, vec3(0.0));
  vec3 c = vec3(0.66, 0.72, 0.48) * (roundOn(at, vec3(0.0, 1.0, 0.0)) + keyColor.rgb * key * 0.20) + lampsOn(s, 0.0); vec4 f = plainAir(at); o = vec4(c * f.a + f.rgb, a);
}`;

const KINDS = [["pulls", PULL_V, THREAD_F, 34], ["bubbles", BUBBLE_V, BUBBLE_F, 4], ["spit", SPIT_V, SPIT_F, 4], ["fumes", FUME_V, FUME_F, 4]];

export class Acid {
  constructor(live) { this.live = live, this.sets = new Map(), this.eaten = live.sheet(1, 1, live.gl.RG32F), this.at = [0, 0, 0, 0], this.ago = 0, this.soles = [[0, 0, 0], [0, 0, 0]]; }
  // A piece of grime.acid: the cells from [i, j], so many each way.
  ground([x, z, cell, n], [i, j, wide, deep], values) {
    const { live } = this, { gl } = live; if (this.eaten.w !== n) this.eaten = live.sheet(n, n, gl.RG32F), gl.bindTexture(gl.TEXTURE_2D, this.eaten), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, n, n, gl.RG, gl.FLOAT, new Float32Array(n * n * 2));
    gl.bindTexture(gl.TEXTURE_2D, this.eaten), gl.texSubImage2D(gl.TEXTURE_2D, 0, i, j, wide, deep, gl.RG, gl.FLOAT, values), this.at = [x, z, 1 / (cell * n), n];
  }
  // Rows of numbers, `sizes` of them for each place in the shader.
  put(name, values, sizes) {
    const gl = this.live.gl, each = sizes.reduce((a, b) => a + b); let s = this.sets.get(name);
    if (!s) { s = { vao: gl.createVertexArray(), id: gl.createBuffer(), count: 0 }, this.sets.set(name, s), gl.bindVertexArray(s.vao), gl.bindBuffer(gl.ARRAY_BUFFER, s.id); let off = 0; sizes.forEach((c, at) => { gl.enableVertexAttribArray(at), gl.vertexAttribPointer(at, c, gl.FLOAT, false, each * 4, off), gl.vertexAttribDivisor(at, 1), off += c * 4; }), gl.bindVertexArray(null); }
    gl.bindBuffer(gl.ARRAY_BUFFER, s.id), gl.bufferData(gl.ARRAY_BUFFER, values, gl.DYNAMIC_DRAW), s.count = values.length / each;
  }
  // Each kind once without a row to show, see Live.warm().
  warm(values) {
    const { live } = this, { gl } = live;
    for (const [name, v, f, points] of KINDS) live.use(live.program(name, v, f), values), gl.bindVertexArray(this.sets.get(name)?.vao ?? live.none), gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, points, 1);
  }
  draw(values) {
    const { live } = this, { gl } = live;
    for (const [name, v, f, points] of KINDS) {
      const s = this.sets.get(name); if (!s?.count) continue;
      live.use(live.program(name, v, f), { ...values, ago: this.ago, left_: this.soles[0], right_: this.soles[1] }), gl.bindVertexArray(s.vao), gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, points, s.count);
    }
    gl.bindVertexArray(null);
  }
}
