// Snow in the live renderer. Things marked `snow` are looked at from above in
// two windows about the eye; on these maps it is worked out how far the sun
// gets, how much snow it has to go through to come out on the other side, and
// how much of the sky each place sees. The light then spreads inside the snow
// before it is drawn. Close by the surface is a heap of crystals.
import { HEAD, FRAME, THING, SHADE, ROUND, AIR } from "./laws.mjs";
import { STYLE } from "./styles.mjs";
import * as M from "./math.mjs";
import { STEP } from "./sheets.mjs";

const TILE = 0.30, LARGE = 0.81, CLODS = 1.1, ACROSS = 200, LEVELS = 8, KINDS = 6, LAIN = 60, ROOM = 0.0019 * Math.sqrt(KINDS);
const WINDOWS = [[6, 768], [96, 768]];  // metres, cells

const dice = seed => () => { seed = seed + 0x6d2b79f5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };

// ------------------------------------------------ shapes of crystals, as bare triangles
const prism = (r0, r1, long, lying) => {
  const p = [], at = (k, r, y) => { const a = k * Math.PI / 3, v = [Math.cos(a) * r, y, Math.sin(a) * r]; return lying ? [v[1], v[0], v[2]] : v; };
  for (let k = 0; k < 6; ++k) { const a = at(k, r0, long / 2), b = at(k + 1, r0, long / 2), c = at(k, r1, -long / 2), d = at(k + 1, r1, -long / 2); p.push(...a, ...b, ...c, ...b, ...d, ...c, ...at(0, 0, long / 2), ...b, ...a, ...at(0, 0, -long / 2), ...c, ...d); }
  return p;
};
const plainStar = () => {
  const p = [], bar = (x0, z0, x1, z1, w) => { const l = Math.hypot(x1 - x0, z1 - z0), nx = -(z1 - z0) / l * w, nz = (x1 - x0) / l * w; p.push(x0 + nx, 0, z0 + nz, x0 - nx, 0, z0 - nz, x1, 0, z1); };
  for (let i = 0; i < 6; ++i) { const a = i * Math.PI / 3, c = Math.cos(a), s = Math.sin(a); bar(0, 0, c, s, 0.13); for (const [along, long] of [[0.45, 0.38], [0.7, 0.24]]) for (const e of [-1, 1]) { const b = a + e * Math.PI / 3; bar(c * along, s * along, c * along + Math.cos(b) * long, s * along + Math.sin(b) * long, 0.07); } }
  return p;
};
const block = () => { const p = [], v = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]].map((a, i) => a.map(c => c * (0.8 + 0.07 * i))); for (const [a, b, c] of [[0, 2, 4], [2, 1, 4], [1, 3, 4], [3, 0, 4], [2, 0, 5], [1, 2, 5], [3, 1, 5], [0, 3, 5]]) p.push(...v[a], ...v[b], ...v[c]); return p; };
// Up to six arms, each a thin blade with a ridge and pairs of branches that get shorter toward its tip. Few land whole.
const star = (random, arms) => {
  const p = [], pairs = 2 + Math.floor(random() * 4), longest = 0.30 + 0.30 * random(), first = 0.22 + 0.2 * random(), thick = 0.035 + 0.03 * random(), core = 0.10 + 0.18 * random();
  const blade = (x0, z0, x1, z1, w) => { const dx = x1 - x0, dz = z1 - z0, l = Math.hypot(dx, dz), nx = -dz / l * w, nz = dx / l * w, mx = x0 + dx * 0.7, mz = z0 + dz * 0.7; for (const s of [1, -1]) p.push(x0, 0.012, z0, x0 + nx * s, 0, z0 + nz * s, mx + nx * s * 0.9, 0, mz + nz * s * 0.9, x0, 0.012, z0, mx + nx * s * 0.9, 0, mz + nz * s * 0.9, x1, 0.004, z1); };
  for (let i = 0; i < arms; ++i) {
    const a = i * Math.PI / 3, c = Math.cos(a), s = Math.sin(a), b = a + Math.PI / 3; blade(0, 0, c, s, thick), p.push(0, 0.014, 0, c * core, 0.004, s * core, Math.cos(b) * core, 0.004, Math.sin(b) * core);
    for (let k = 0; k < pairs; ++k) { const along = first + (1 - first) * (k + 0.3) / pairs, long = longest * (1 - along * 0.75) * (0.8 + 0.4 * Math.sin(k * 2.1 + pairs)); for (const e of [-1, 1]) { const d = a + e * Math.PI / 3; blade(c * along, s * along, c * along + Math.cos(d) * long, s * along + Math.sin(d) * long, thick * 0.72); } }
  }
  return p;
};
// A plate with a raised rim and ribs.
const plate = random => { const p = [], inner = 0.55 + 0.2 * random(), at = (a, r, y) => [Math.cos(a) * r, y, Math.sin(a) * r]; for (let i = 0; i < 6; ++i) { const a = i * Math.PI / 3, b = a + Math.PI / 3, r = inner * 0.72; p.push(...at(0, 0, 0.02), ...at(a, r, 0), ...at(b, r, 0), ...at(a, r, 0), ...at(a, 0.8, 0.09), ...at(b, 0.8, 0.09), ...at(a, r, 0), ...at(b, 0.8, 0.09), ...at(b, r, 0), ...at(a, 0.8, 0.09), ...at(a, 0.92, 0), ...at(b, 0.92, 0), ...at(a, 0.8, 0.09), ...at(b, 0.92, 0), ...at(b, 0.8, 0.09)); } return p; };

// ------------------------------------------------ tiles
const CRYSTAL_V = `${HEAD} layout(location = 0) in vec3 position; layout(location = 1) in vec4 put; layout(location = 2) in vec3 turn; out vec3 at;
void main() {  // put: place, size; turn: tilt, heading, tilt
  vec3 p = position * put.w, c = cos(turn), s = sin(turn); p = vec3(p.x * c.z - p.y * s.z, p.x * s.z + p.y * c.z, p.z); p = vec3(p.x, p.y * c.x - p.z * s.x, p.y * s.x + p.z * c.x); p = vec3(p.x * c.y + p.z * s.y, p.y, p.z * c.y - p.x * s.y);
  at = p + put.xyz; gl_Position = vec4(at.x * 2.0, at.z * 2.0, -at.y * 8.0, 1.0);
}`;
const CRYSTAL_F = `${HEAD} in vec3 at; out vec4 o; void main() { vec3 n = normalize(cross(dFdx(at), dFdy(at))); if (n.y < 0.0) n = -n; o = vec4(n.xz * 0.5 + 0.5, clamp(at.y * 16.0 + 0.5, 0.0, 1.0), 1.0); }`;
// Clumps of some millimetres to some centimetres, heaped on each other: how they tip the surface.
const CLOD_F = `${HEAD} in vec2 uv; out vec4 o;
float pile(vec2 p, int n, int salt) {
  p *= float(n); ivec2 c0 = ivec2(floor(p)); float top = 0.0;
  for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
    ivec2 c = c0 + ivec2(x, y), k = (c % n + n) % n + salt; vec2 mid = vec2(c) + 0.1 + 0.8 * vec2(hash21(k), hash21(k + 1009)); float r = 0.24 + 0.62 * square(hash21(k + 2003)), a = 2.0 * PI * hash21(k + 3001), tall = 0.35 + 0.65 * hash21(k + 4001), slant = 0.5 * (hash21(k + 5003) - 0.5);
    vec2 d = mat2(cos(a), -sin(a), sin(a), cos(a)) * (p - mid); d.x *= 0.7 + 0.6 * hash21(k + 6007);
    // Most are broken blocks with corners and a slanted top, a few are round.
    float block_ = smoothstep(0.0, 0.16, 1.0 - max(abs(d.x), abs(d.y)) / (r * 0.86)) * (0.82 + slant * (d.x + d.y) / r), ball = pow(max(0.0, 1.0 - dot(d, d) / (r * r)), 0.42); top = max(top, tall * r * (hash21(k + 7001) < 0.7 ? block_ : ball));
  }
  return top;
}
float heapOf(vec2 p) { return 0.62 * pile(p, 22, 0) + 0.34 * pile(p + 0.37, 47, 91) + 0.19 * pile(p + 0.11, 103, 517) + 0.10 * pile(p, 219, 41); }
void main() { float e = 1.0 / 1024.0, h = heapOf(uv); o = vec4(vec2(heapOf(uv + vec2(e, 0.0)), heapOf(uv + vec2(0.0, e))) - h, 0.0, 1.0) * 1024.0 / 1.1 * 0.03; }`;

// ------------------------------------------------ maps
const HEIGHT_V = `${HEAD}${THING} uniform vec4 area; layout(location = 0) in vec3 position; layout(location = 4) in vec3 position1; out float high;
void main() { vec3 p = (model * vec4(mix(position, position1, mix_.x), 1.0)).xyz; high = p.y; gl_Position = vec4((p.xz - area.xy) / area.z * 2.0, clamp(-(p.y - area.w) / 400.0, -1.0, 1.0), 1.0); }`;
const HEIGHT_F = `${HEAD} in float high; out vec4 o; void main() { o = vec4(high); }`;
// How deep light gets into fresh snow before it has gone every way, m.
const SOAK = "0.0028";
const LIGHT_F = `${HEAD} uniform sampler2D heights; uniform vec4 area; uniform vec3 sun; in vec2 uv; out vec4 o;  // area: middle, size, cell
float high(vec2 u, float reach) { return textureLod(heights, u, max(0.0, log2(reach / area.w))).r; }
void main() {
  // From each place toward the sun: how much of it gets past, how much snow light would have to cross, how high the shadow reaches above.
  float cell = area.w, here = textureLod(heights, uv, 0.0).r, flat_ = max(length(sun.xz), 1e-3), climb = sun.y / flat_, open = 1.0, snow_ = 0.0, reaches = -1.0, last = 0.0, lastAt = 0.0, squarely = 1.0, t = cell * 1.2; vec2 to = sun.xz / flat_; bool outside = false;
  for (int i = 0; i < 44; ++i) {
    float step_ = max(cell * 0.8, t * 0.115); vec2 u = uv + to * t / area.z; if (any(greaterThan(abs(u - 0.5), vec2(0.5)))) break;
    float over = high(u, t * 0.05) - (here + t * climb); open = min(open, 1.0 - smoothstep(-t * 0.0085 - 0.001, t * 0.0085 + 0.002, over)); reaches = max(reaches, over);
    // Light glows through the snow right here; once it has crossed open air, more snow only bars it. How squarely the sun meets the far side decides how much gets in.
    if (over < -0.001 && !outside) { float falls = (last - over) / (t - lastAt); squarely = falls / sqrt(1.0 + falls * falls); outside = true; }
    last = over; lastAt = t; snow_ += step_ * smoothstep(0.0, 0.006, over) * (outside ? 40.0 : 1.0); if (i == 0 && outside) snow_ = 0.0; t += step_;
  }
  snow_ = (snow_ + ${SOAK}) / clamp(squarely, 0.004, 1.0) - ${SOAK};
  float sky = 0.0;  // of the sky, eight ways to the horizon
  for (int i = 0; i < 8; ++i) { float a = (float(i) + 0.5 * ign(gl_FragCoord.xy)) * 0.785398, horizon = 0.0, far_ = cell * 1.6; vec2 w = vec2(cos(a), sin(a)); for (int j = 0; j < 6; ++j) { float rise = high(uv + w * far_ / area.z, far_ * 0.3) - here; horizon = max(horizon, rise / sqrt(rise * rise + far_ * far_)); far_ *= 2.15; } sky += 1.0 - horizon; }
  o = vec4(open, min(snow_, 100.0), max(0.0, reaches), sky / 8.0);
}`;
const ARRIVE_F = `${HEAD} uniform sampler2D heights, lights; uniform vec4 area; uniform vec3 sun; uniform float soak; in vec2 uv; out vec4 o;
void main() {
  vec4 l = texture(lights, uv); vec2 e = vec2(area.w / area.z, 0.0); vec2 s = vec2(texture(heights, uv + e).r - texture(heights, uv - e).r, texture(heights, uv + e.yx).r - texture(heights, uv - e.yx).r) / (2.0 * area.w);
  // Snow scatters so well that twice the snow passes about half; ice takes a little red out along the way, seen only after some centimetres.
  float lands = max(0.0, dot(normalize(vec3(-s.x, 1.0, -s.y)), sun)) * l.r; o = vec4(lands + soak * 0.0056 / (l.g + ${SOAK}) * exp(-l.g * vec3(9.0, 4.0, 0.0)) * smoothstep(0.0, 0.010, l.g), l.a);
}`;
// Light wanders inside the snow before it comes out.
const WANDER_F = `${HEAD} uniform sampler2D arrived; uniform vec4 area; in vec2 uv; out vec4 o;
vec4 soft(float level) { vec2 n = vec2(textureSize(arrived, int(level))), q = uv * n - 0.5, f = fract(q); f = f * f * (3.0 - 2.0 * f); return textureLod(arrived, (floor(q) + f + 0.5) / n, level); }
void main() { o = soft(max(0.0, log2(0.006 / area.w))) * 0.7 + soft(max(0.0, log2(0.022 / area.w))) * 0.3; }`;

// How any shader looks up the snow at a place. The sharp map wins where it reaches.
const MAPS = `uniform vec4 nearArea, farArea; uniform sampler2D nearHigh, farHigh, nearLight, farLight, nearGlow, farGlow;
vec2 inNear(vec2 p) { return (p - nearArea.xy) / nearArea.z + 0.5; } vec2 inFar(vec2 p) { return (p - farArea.xy) / farArea.z + 0.5; }
float nearly(vec2 p) { vec2 e = abs(p - nearArea.xy) / nearArea.z * 2.0; return 1.0 - smoothstep(0.88, 0.97, max(e.x, e.y)); }
float mapped(vec2 p) { vec2 e = abs(p - farArea.xy) / farArea.z * 2.0; return 1.0 - smoothstep(0.90, 0.99, max(e.x, e.y)); }
vec4 lightOf(vec2 p) { return mix(vec4(1.0, 0.0, 0.0, 1.0), mix(textureLod(farLight, inFar(p), 0.0), textureLod(nearLight, inNear(p), 0.0), nearly(p)), mapped(p)); }
vec4 glowOf(vec2 p, float lands) { return mix(vec4(vec3(lands), 1.0), mix(textureLod(farGlow, inFar(p), 0.0), textureLod(nearGlow, inNear(p), 0.0), nearly(p)), mapped(p)); }
float highOf(vec2 p, float gap) { return mix(textureLod(farHigh, inFar(p), max(0.0, log2(gap / farArea.w))).r, textureLod(nearHigh, inNear(p), max(0.0, log2(gap / nearArea.w))).r, nearly(p)); }`;

// In the sheets: the crust of clumps and crystals, laid on from three sides.
export const CRUST = `uniform sampler2D crystals, clods;
vec3 crustOf(vec2 p, float rough) {
  const mat2 T = mat2(0.8, 0.6, -0.6, 0.8); vec2 dx = dFdx(p), dy = dFdy(p), q = T * p, qx = T * dx, qy = T * dy;
  vec2 lumps = textureGrad(clods, p / ${CLODS.toFixed(2)}, dx / ${CLODS.toFixed(2)}, dy / ${CLODS.toFixed(2)}).xy * (0.085 + 0.42 * rough) + textureGrad(clods, q / 0.41, qx / 0.41, qy / 0.41).xy * (0.05 + 0.28 * rough);
  vec4 ice = textureGrad(crystals, p / ${TILE.toFixed(2)}, dx / ${TILE.toFixed(2)}, dy / ${TILE.toFixed(2)}), more_ = textureGrad(crystals, q / ${LARGE.toFixed(2)}, qx / ${LARGE.toFixed(2)}, qy / ${LARGE.toFixed(2)});
  // From farther off crystals blur into an even surface, but real snow stays grainy: the smaller they get the more each counts.
  float keep = clamp(sqrt(max(length(dx), length(dy)) / ${TILE.toFixed(2)} * 1024.0), 1.0, 2.6);
  return vec3(lumps - (ice.xy * 2.0 - 1.0) * 0.46 * keep - (more_.xy * 2.0 - 1.0) * (0.10 + 0.30 * rough) * keep, mix(ice.z, more_.z, 0.15 + 0.3 * rough));
}
void snowed(inout Matter m, vec3 p, vec3 n, float away, float share) {
  vec3 w = pow(abs(n), vec3(5.0)) * vec3(1.0, 1.6, 1.0), tip = vec3(0.0); w /= w.x + w.y + w.z; float pits = 0.0, rough = 1.0 - smoothstep(0.72, 0.97, n.y); vec3 c;
  c = crustOf(p.xz, rough); tip += w.y * vec3(c.x, 0.0, c.y); pits += w.y * c.z; c = crustOf(p.zy, rough); tip += w.x * vec3(0.0, c.y, c.x); pits += w.x * c.z; c = crustOf(p.xy, rough); tip += w.z * vec3(c.x, c.y, 0.0); pits += w.z * c.z;
  float close = smoothstep(0.95, 0.35, away), patchy = 0.62 + 0.55 * smoothstep(0.3, 0.75, heap(p.xz * 0.9 + 11.0));
  m.n = normalize(mix(m.n, normalize(n - tip * style.grain * patchy * (1.0 + 0.35 * close)), share)); pits = mix(1.0, mix(0.50 + 0.84 * pits, 0.40 + 1.02 * pits, close), style.grain * 0.85 * patchy);
  m.color = mix(m.color, vec3(0.91, 0.94, 0.97), share); m.rough = mix(m.rough, 0.85, share); m.metal *= 1.0 - share; m.sheen *= 1.0 - share; m.spec = mix(m.spec, 0.2, share); m.hole = mix(m.hole, clamp(pits * 0.72, 0.0, 1.0), share);
}`;

// The great light and the sky on snow, added to what the lamps give it.
const FROST_F = `${HEAD}${FRAME}${STYLE}${SHADE}${ROUND}${MAPS} uniform sampler2D s0, s1, s2, depth, corners, airs; in vec2 uv; out vec4 o;
void main() {
  float d = texture(depth, uv).r; vec4 g1 = texture(s1, uv); if (d >= 1.0 || int(g1.w) != 6) discard;
  vec4 q = invViewProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0); vec3 p = q.xyz / q.w, view = normalize(eye.xyz - p), n = unocta(g1.xy), sun = keyWay.xyz, sunny = keyColor.rgb / PI; float spin = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)) * 2.0 * PI;
  vec4 l = lightOf(p.xz); float covered = nearly(p.xz) * mapped(p.xz), key = keyAt(p, n, spin), far_ = keyFast(p + sun * 0.7); l.r *= key; l.r *= smoothstep(0.10, 0.30, l.a);
  // What soaks through to the shaded side has lost its red on the way. Of what bars the sun only things that are not this snow count.
  float lands = max(0.0, dot(n, sun)) * l.r; vec4 g = glowOf(p.xz, lands); vec3 soaked = g.rgb * mix(vec3(0.60, 0.78, 1.38), vec3(1.0), min(1.0, l.r * 2.0)) * far_ * mix(key, 1.0, covered);
  vec3 arrives = mix(vec3(lands), soaked, vec3(0.50, 0.56, 0.64) * min(style.soak, 1.0)) * (0.90 + 1.25 * pow(max(0.0, dot(-view, sun)), 4.0));
  // Between walls of snow light goes back and forth; each time it loses a little red first. Down in a hollow only the blue overhead is left.
  l.a *= mix(1.0, texture(corners, uv).x, 0.6); vec3 keeps = vec3(0.68, 0.80, 0.91), open = vec3(l.a) / (1.0 - keeps * (1.0 - l.a)), fromSky = roundOn(p, normalize(mix(vec3(0.0, 1.0, 0.0), n, smoothstep(0.15, 0.85, l.a)))) * open;
  vec4 t = texture(s0, uv); o = vec4((arrives * sunny + fromSky) * texture(s2, uv).z / 0.72 * t.rgb * t.rgb * texture(airs, uv).a, 0.0);
}`;

// Every glint is one face of a crystal that mirrors the sun into the lens. A
// crystal's place and tilt follow from the number of its square.
const RAINBOW = `vec3 rainbow(float x) { return clamp(1.5 - abs(4.0 * x - vec3(1.0, 2.0, 3.0)), 0.0, 1.0); }
uint seed_; float next_() { seed_ = seed_ * 747796405u + 2891336453u; uint w = ((seed_ >> ((seed_ >> 28u) + 4u)) ^ seed_) * 277803737u; return float((w >> 22u) ^ w) / 4294967295.0; }
void seedOf(ivec2 c, int salt) { seed_ = uint(c.x) * 374761393u + uint(c.y) * 668265263u + uint(salt) * 2246822519u; next_(); }`;
const GLINT_V = `${HEAD}${FRAME}${STYLE}${SHADE}${MAPS}${RAINBOW} uniform sampler2D s1, depth; uniform vec2 ahead; flat out vec3 hue; flat out float disc, prism;
void main() {
  gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0; const int N = ${ACROSS}; int count = N * N, level = gl_VertexID / count, i = gl_VertexID % count;
  // Each set of squares lies twice as far off as the last, with squares twice as wide: glints are as close together in the picture near and far.
  float reach = 0.22 * exp2(float(level)), size = 2.7 * reach / float(N); ivec2 cell = ivec2(i % N, i / N) - N / 2 + ivec2(floor((eye.xz + ahead * reach * 1.05) / size)); seedOf(cell, level);
  float r0 = next_(), r1 = next_(); vec2 p = (vec2(cell) + vec2(r0, r1)) * size; if (mapped(p) <= 0.0) return; vec3 at = vec3(p.x, highOf(p, 0.008) + 0.002, p.y), view_ = eye.xyz - at; float away = length(view_), k = log2(away / reach); view_ /= away; if (next_() > min(k + 0.5, 1.5 - k) * exp2(-1.6 * k)) return;
  // Only where the picture shows snow, and nothing before it.
  vec4 c = viewProj * vec4(at, 1.0); vec2 u = c.xy / c.w * 0.5 + 0.5; if (c.w <= 0.0 || any(greaterThan(abs(u - 0.5), vec2(0.5)))) return; vec4 g = textureLod(s1, u, 0.0); if (int(g.w) != 6 || c.w > proj[3][2] / (textureLod(depth, u, 0.0).r * 2.0 - 1.0 + proj[2][2]) + 0.02 + away * 0.004) return;
  float e = mix(farArea.w, nearArea.w * 2.0, step(0.5, nearly(p))); vec3 up = normalize(vec3(highOf(p - vec2(e, 0.0), e) - highOf(p + vec2(e, 0.0), e), 2.0 * e, highOf(p - vec2(0.0, e), e) - highOf(p + vec2(0.0, e), e))), aim = normalize(keyWay.xyz + view_); float lined = 0.0;
  for (int f = 0; f < 5; ++f) { float a = 2.0 * PI * next_(), y = next_() * 2.0 - 1.0; vec2 s = sqrt(1.0 - y * y) * vec2(cos(a), sin(a)); lined = max(lined, dot(normalize(up * 1.35 + vec3(s.x, y, s.y)), aim)); }
  float flash = smoothstep(0.990, 1.0, lined); if (flash <= 0.0) return;
  // Only in the sun; tips of crystals still catch it just inside the edge of a shadow.
  vec4 l = lightOf(p); float lit_ = max(l.r, 0.6 * smoothstep(0.014, 0.002, l.b) * smoothstep(0.02, 0.10, glowOf(p, 0.0).g)) * keyFast(at + keyWay.xyz * 0.15), luck = next_();
  // A few blaze, most barely show.
  float strength = (0.030 + 0.10 * luck + 0.9 * pow(luck, 6.0) + 5.0 * pow(luck, 18.0)) * clamp(3.2 / away, 0.25, 1.0), dot_ = 1.7 * screen.y * proj[1][1] * 0.5 / 1850.0; disc = max(dot_ * (0.8 + 0.9 * pow(luck, 6.0)), 1.0); float area = disc / dot_;
  hue = keyColor.rgb / PI * vec3(0.215, 0.275, 0.36) * 95.0 * strength * flash * lit_ * style.sparkle / (0.35 + 0.65 * area * area) * exp(-air.x * away); prism = next_() < 0.28 ? 1.0 : 0.0;
  // Some light goes through the ice instead and splits into colours.
  if (prism > 0.0) hue *= mix(vec3(1.0), 2.1 * rainbow(fract(next_() + (1.0 - lined) / 0.010)), 0.62); if (max(hue.r, max(hue.g, hue.b)) < 0.005 * max(keyColor.r, 1e-6)) return;
  gl_Position = c; gl_Position.xy += misc.yz * c.w; gl_PointSize = disc + 1.5;
}`;
const GLINT_F = `${HEAD}${RAINBOW} flat in vec3 hue; flat in float disc, prism; out vec4 o;
void main() { vec2 q = (gl_PointCoord - 0.5) * (disc + 1.5); float r = length(q), e = disc * 0.5, body_ = disc < 5.0 ? exp(-3.0 * r * r / (e * e + 0.4)) * 1.6 : smoothstep(e + 0.6, e - 0.6, r) * (0.72 + 0.5 * smoothstep(0.55, 1.0, r / e)); o = vec4(hue * (prism > 0.0 && disc > 5.0 ? mix(vec3(1.0), 2.0 * rainbow(q.y / disc + 0.5), 0.55) : vec3(1.0)) * body_, 1.0); }`;

// Crystals that lie on the snow, a few millimetres wide, about the spot the lens looks at.
const LAIN_V = `${HEAD}${FRAME}${STYLE}${MAPS}${RAINBOW} uniform sampler2D s1; uniform vec4 spot; layout(location = 0) in vec3 position; out vec3 at; flat out float luck, bright;  // spot: place, how near, kind
void main() {
  gl_Position = vec4(2.0, 2.0, 2.0, 1.0); const int N = ${LAIN}; const float ROOM = ${ROOM.toFixed(6)}; int kind = int(spot.w); ivec2 cell = ivec2(gl_InstanceID % N, gl_InstanceID / N) - N / 2 + ivec2(floor(spot.xy / ROOM)); seedOf(cell, kind + 97); float r0 = next_(), r1 = next_(); vec2 p = (vec2(cell) + vec2(r0, r1)) * ROOM; luck = next_();
  if (luck < smoothstep(0.45, 1.0, length(p - spot.xy) / (float(N) * ROOM * 0.5)) || ((kind == 0 || kind == 4) && luck > 0.42)) return;
  float size = (0.0007 + 0.0029 * pow(next_(), 4.0)) * spot.z * style.grain, e = nearArea.w * 2.0, y = highOf(p, 0.004); if (kind == 4) size *= 0.62; vec4 c = viewProj * vec4(p.x, y, p.y, 1.0); if (int(textureLod(s1, c.xy / c.w * 0.5 + 0.5, 0.0).w) != 6) return;
  r0 = next_(), r1 = next_(); vec3 up = normalize(normalize(vec3(highOf(p - vec2(e, 0.0), e) - highOf(p + vec2(e, 0.0), e), 2.0 * e, highOf(p - vec2(0.0, e), e) - highOf(p + vec2(0.0, e), e))) + (vec3(r0, 0.5, r1) - 0.5) * 2.3), side_ = normalize(cross(up, vec3(0.0, 0.1, 1.0))), on = cross(side_, up); float a = next_() * 2.0 * PI;
  vec3 q = vec3(position.x * cos(a) - position.z * sin(a), position.y, position.x * sin(a) + position.z * cos(a)) * size; at = vec3(p.x, y + size * (0.25 + 0.5 * next_()), p.y) + side_ * q.x + up * q.y + on * q.z; bright = next_();
  gl_Position = viewProj * vec4(at, 1.0); gl_Position.xy += misc.yz * gl_Position.w;
}`;
const LAIN_F = `${HEAD}${FRAME}${STYLE}${SHADE}${ROUND}${MAPS} in vec3 at; flat in float luck, bright; out vec4 o;
void main() {
  vec3 n = normalize(cross(dFdx(at), dFdy(at))), view_ = normalize(eye.xyz - at), sun = keyWay.xyz, sunny = keyColor.rgb / PI; if (dot(n, view_) < 0.0) n = -n;
  // Where the snow slopes away from the sun only those that stand up catch it.
  vec4 l = lightOf(at.xz); float shaded = l.b, up_ = at.y - highOf(at.xz, 0.004), lit_ = max(smoothstep(-0.001, 0.004, up_ - shaded), smoothstep(0.62, 0.80, bright) * smoothstep(-0.018, 0.018, up_ + 0.010 - shaded)) * keyFast(at + sun * 0.7);
  float slant = pow(max(0.0, 1.0 - abs(dot(n, view_))), 2.5), lines_ = pow(max(0.0, dot(reflect(-view_, n), sun)), 180.0), onward = pow(max(0.0, dot(-view_, sun)), 3.0); vec3 r = reflect(-view_, vec3(n.x, abs(n.y), n.z)); r.y = max(r.y, 0.75 * (1.0 - lit_));
  vec3 c = sunny * lit_ * (0.06 + 0.72 * abs(dot(n, sun)) + 0.50 * onward) + roundOn(at, n) * 1.7 * 0.6 + mirrored(normalize(r), 0.1) * (0.15 + 0.9 * slant); c += sunny * lit_ * lines_ * (0.8 + 14.0 * style.sparkle) * mix(vec3(1.0), 0.5 + 0.5 * cos(2.0 * PI * (bright * 3.0 + vec3(0.0, 0.33, 0.67))), 0.35);
  o = vec4(c * 0.8 * (0.66 + 0.66 * bright), clamp(0.34 + 0.5 * slant + lines_ + 0.3 * bright, 0.0, 1.0));
}`;

export class Snow {
  constructor(live) { this.live = live, this.stamp = 0, this.none = live.sheet(1, 1, live.gl.RGBA8); }
  get on() { return this.live.things.some(t => t.snow > 0 && !t.hidden); }
  tiles() { return { crystals: this.crystals ?? this.none, clods: this.clods ?? this.none }; }
  // Tiles and maps are made when there is snow for the first time.
  make() {
    const { live } = this, { gl } = live, n = 1024, mips = f => live.sheet(n, n, f, { levels: 11, wrap: true }), random = dice(7);
    this.crystals = mips(gl.RGBA8), this.clods = mips(gl.RG16F);
    const deep = live.sheet(n, n, gl.DEPTH_COMPONENT24), to = live.target([this.crystals], deep); live.into(to), gl.clearColor(0.5, 0.5, 0.3, 1), gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT), gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.depthFunc(gl.LEQUAL), gl.disable(gl.CULL_FACE), live.use(live.program("crystal", CRYSTAL_V, CRYSTAL_F));
    // What hangs over an edge is put on the other side too, so that the tile repeats.
    for (const [shape, count, small, large] of [[prism(1, 1, 0.16), 2600, 0.0036, 0.0100], [plainStar(), 1900, 0.0055, 0.0130], [prism(0.13, 0.10, 2, true), 2400, 0.0040, 0.0100], [block(), 5200, 0.0016, 0.0042]]) {
      const put = []; for (let i = 0; i < count; ++i) { const x = random() - 0.5, z = random() - 0.5, y = (random() - 0.5) * 0.022, s = small + (large - small) * random() ** 2.2, turn = [(random() - 0.5) * 2.1, random() * 6.283, (random() - 0.5) * 2.1]; for (const dx of [0, x > 0 ? -1 : 1]) for (const dz of [0, z > 0 ? -1 : 1]) if (Math.abs(x + dx) < 0.52 && Math.abs(z + dz) < 0.52) put.push(x + dx, y, z + dz, s, ...turn); }
      const g = this.shape(shape), id = gl.createBuffer(); gl.bindVertexArray(g.vao), gl.bindBuffer(gl.ARRAY_BUFFER, id), gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(put), gl.STATIC_DRAW); for (const [at, c, off] of [[1, 4, 0], [2, 3, 16]]) gl.enableVertexAttribArray(at), gl.vertexAttribPointer(at, c, gl.FLOAT, false, 28, off), gl.vertexAttribDivisor(at, 1);
      gl.drawArraysInstanced(gl.TRIANGLES, 0, g.count, put.length / 7), gl.bindVertexArray(null), gl.deleteBuffer(id), gl.deleteBuffer(g.id), gl.deleteVertexArray(g.vao);
    }
    gl.deleteFramebuffer(to.id), gl.deleteTexture(deep); const flat = live.target([this.clods]); live.pass("clods", CLOD_F, flat, {}), gl.deleteFramebuffer(flat.id);
    for (const t of [this.crystals, this.clods]) { gl.bindTexture(t.kind, t), gl.generateMipmap(t.kind); if (live.fine) gl.texParameterf(t.kind, live.fine.TEXTURE_MAX_ANISOTROPY_EXT, 8); }
    this.maps = WINDOWS.map(([size, cells]) => { const s = (f, levels = 1) => live.sheet(cells, cells, f, { levels }), m = { size, cells, cell: size / cells, high: s(gl.R32F, 8), deep: s(gl.DEPTH_COMPONENT24), light: s(gl.RGBA16F), arrived: s(gl.RGBA16F, 8), glow: s(gl.RGBA16F), told: "" }; return Object.assign(m, { toHigh: live.target([m.high], m.deep), toLight: live.target([m.light]), toArrived: live.target([m.arrived]), toGlow: live.target([m.glow]) }); });
    const shapes = dice(31); this.lain = [star(shapes, 6), star(shapes, 2), star(shapes, 3), star(shapes, 1), plate(shapes), prism(0.055, 0.045, 1.9, true)].map(p => this.shape(p));
  }
  shape(p) { const { gl } = this.live, vao = gl.createVertexArray(), id = gl.createBuffer(); gl.bindVertexArray(vao), gl.bindBuffer(gl.ARRAY_BUFFER, id), gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(p), gl.STATIC_DRAW), gl.enableVertexAttribArray(0), gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0), gl.bindVertexArray(null); return { vao, id, count: p.length / 3 }; }
  // The maps anew where the eye, the sun or the snow has moved; needs lay() before it.
  look(eye, to, way) {
    if (!this.on) return; if (!this.maps) this.make();
    const { live } = this, { gl } = live, soak = live.styled.values.soak, list = live.things.filter(t => t.snow > 0 && !t.hidden && t.geom.count), ahead = M.sub(to, eye), l = Math.hypot(ahead[0], ahead[2]) || 1, sun = way.map(v => v.toFixed(3)).join();
    this.maps.forEach((m, k) => {
      const off = Math.min(l, m.size * 0.36), step = m.size / 16, x = Math.round((eye[0] + ahead[0] / l * off) / step) * step, z = Math.round((eye[2] + ahead[2] / l * off) / step) * step, told = [x, z, sun, soak, this.stamp].join(); if (told === m.told) return;
      m.told = told, m.area = [x, z, m.size, m.cell]; const values = { area: m.area, sun: way, soak, heights: m.high, lights: m.light, arrived: m.arrived };
      live.into(m.toHigh), gl.clearBufferfv(gl.COLOR, 0, [eye[1] - 60, 0, 0, 0]), gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.depthFunc(gl.LEQUAL), gl.clear(gl.DEPTH_BUFFER_BIT), live.use(live.program("snowhigh", HEIGHT_V, HEIGHT_F), { area: [x, z, m.size, eye[1]] });
      for (const t of list) gl.disable(gl.CULL_FACE), gl.bindBufferRange(gl.UNIFORM_BUFFER, 1, live.thingBuffer, t.index * 256, 224), gl.bindVertexArray(t.geom.vao), this.whole(t);
      gl.bindVertexArray(null), gl.bindTexture(gl.TEXTURE_2D, m.high), gl.generateMipmap(gl.TEXTURE_2D);
      live.pass("snowlight", LIGHT_F, m.toLight, values), live.pass("snowarrive", ARRIVE_F, m.toArrived, values), gl.bindTexture(gl.TEXTURE_2D, m.arrived), gl.generateMipmap(gl.TEXTURE_2D), live.pass("snowwander", WANDER_F, m.toGlow, values);
    });
  }
  // A mesh in pieces has coarser sets of indices behind the finest: only that one is drawn.
  whole(t) { const { gl } = this.live, p = t.geom.pieces; if (!p) return gl.drawElements(gl.TRIANGLES, t.geom.count, gl.UNSIGNED_INT, 0); for (let i = 0; i < p.rows.length; i += p.each) { const from = p.rows[i + 4], to = p.rows[i + 3 + STEP]; if (to > from) gl.drawElements(gl.TRIANGLES, to - from, gl.UNSIGNED_INT, from * 4); } }
  read() { const [a, b] = this.maps; return { nearArea: a.area, farArea: b.area, nearHigh: a.high, farHigh: b.high, nearLight: a.light, farLight: b.light, nearGlow: a.glow, farGlow: b.glow }; }
  // Its light, its glints and the crystals that lie on it, into the lit picture.
  draw(to, eye, spot, sheets, about) {
    if (!this.on) return; const { live } = this, { gl } = live, v = { ...sheets, ...about, ...this.read(), corners: live.corners[0].colors[0], airs: live.airs.colors[0] }, ahead = M.sub(spot, eye), l = Math.hypot(ahead[0], ahead[2]) || 1, s = live.styled.values;
    gl.enable(gl.BLEND), gl.blendFunc(gl.ONE, gl.ONE), live.pass("frost", FROST_F, to, v);
    if (s.sparkle > 0) live.use(live.program("glint", GLINT_V, GLINT_F), { ...v, ahead: [ahead[0] / l, ahead[2] / l] }), gl.bindVertexArray(live.none), gl.drawArrays(gl.POINTS, 0, ACROSS * ACROSS * LEVELS);
    const away = M.len(ahead), near = Math.min(1, Math.max(0, (1.6 - away) / 0.5));
    if (near > 0 && s.grain > 0) {
      gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE); this.lain.forEach((g, k) => { live.use(live.program("lain", LAIN_V, LAIN_F), { ...v, spot: [spot[0], spot[2], near * near * (3 - 2 * near), k] }), gl.bindVertexArray(g.vao), gl.drawArraysInstanced(gl.TRIANGLES, 0, g.count, LAIN * LAIN); });
    }
    gl.bindVertexArray(null), gl.disable(gl.BLEND);
  }
}
