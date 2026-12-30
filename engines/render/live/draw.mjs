// The shaders that draw things: into the sheets that light is worked out on,
// into shadow maps, into the picture of the surroundings, and what is clear.
import { HEAD, FRAME, THING, BRDF, SHADE, ROUND, AIR, LAMPS, TRACE } from "./laws.mjs";
import { STYLE, DRESS, PAINTS } from "./styles.mjs";
import { CRUST } from "./snow.mjs";

const STRAND = `
// A hair thinner than a pixel is drawn a pixel wide and covers but a share of
// it: that share of its pixels is kept, others from frame to frame.
float strand(inout vec3 w, vec3 n, vec3 run, float sheen) {
  if (how.y < 0.5 || how.y > 1.5) return 1.0;
  vec3 look = eye.xyz - w, aside = cross(run, look); float far_ = length(look), pixel = far_ / (proj[1][1] * screen.y), own = sheen * 0.0016379; if (own >= pixel || sheen >= 0.295) return 1.0;
  w += normalize(aside + vec3(1e-7)) * sign(dot(n, aside)) * (pixel - own); return clamp(own / pixel, 0.02, 1.0);
}`, KEEP = `
bool gone(float share, float lot) { return share < 0.999 && fract(ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 64.0)) + lot) >= share; }`;
export const VERTEX = `${HEAD}${FRAME}${THING}${STRAND}
layout(location = 0) in vec3 position; layout(location = 1) in vec3 normal; layout(location = 2) in vec3 color; layout(location = 3) in vec4 matter;
layout(location = 4) in vec3 position1; layout(location = 5) in vec3 normal1; layout(location = 6) in vec3 tangent; layout(location = 7) in float film; layout(location = 8) in vec2 charge;
invariant gl_Position;
out vec3 at, facing, tone, along, own; out vec4 stuff, here, was; out float coat, light, share; flat out float lot;
void main() {
  light = charge.x > 0.0 ? charge.x * pulse.y * breath(pulse.x, charge.y) : 0.0;
  vec3 p = mix(position, position1, mix_.x), q = mix(position, position1, mix_.y);
  vec4 w = model * vec4(p, 1.0); share = strand(w.xyz, normal, tangent, matter.z); lot = fract(float(gl_VertexID / 32) * 0.618034); at = w.xyz; own = how.y > 1.5 && how.y < 2.5 ? tangent : p; facing = mat3(model) * mix(normal, normal1, mix_.x); along = mat3(model) * tangent; tone = color; stuff = matter; coat = film;
  here = viewProj * w; was = lastViewProj * (lastModel * vec4(q, 1.0)); gl_Position = here; gl_Position.xy += misc.yz * here.w;
}`;

// Colour, slope and roughness of a thing. Textures lie on it from three sides
// at two scales, so that no pattern is seen from afar and nothing blurs near.
export const MATTER = `
uniform sampler2DArray sheetA, sheetB; uniform sampler2D still, marked, acid; uniform vec3 poolGrid; uniform vec4 markAt, acidAt;
// Acid on the ground, m deep, and how much of the ground it has eaten away; its rim is ragged.
vec2 acidOn(vec2 g) { vec2 u = (g - acidAt.xy) * acidAt.z; if (acidAt.w < 0.5 || min(u.x, u.y) < 0.0 || max(u.x, u.y) > 1.0) return vec2(0.0); return textureLod(acid, u + 0.035 * acidAt.z * (vec2(lump(g * 11.0), lump(g * 11.0 + 31.0)) - 0.5) * 2.0, 0.0).rg; }
float pit(vec2 g) { float e = acidOn(g).y; return e * (0.75 + 0.5 * lump(g * 17.0)) + min(e, 0.02) * 0.8 * (lump(g * 43.0) - 0.5); }
vec2 stillAt(vec2 p) { vec4 s = textureLod(still, ((p - poolGrid.xy) / poolGrid.z + 0.5) / water1.x, 0.0); return mix(s.xy, s.zw, water1.z); }
struct Matter { vec3 color, n; float rough, metal, sheen, spec, hole; };
// Two pieces of a texture that cross over along lines without any order, so that it is not seen to repeat.
struct Pieces { vec2 a, b; float k; };
Pieces pieces(vec2 u, float often, vec2 grid) { float l = (0.72 * lump(u * often) + 0.28 * lump(u * often * 3.7 + 5.0)) * 9.0, i = floor(l); ivec2 c = ivec2(int(i), 3);
  return Pieces(floor(vec2(hash21(c), hash21(c + ivec2(0, 7))) * grid) / grid, floor(vec2(hash21(c + ivec2(1, 0)), hash21(c + ivec2(1, 7))) * grid) / grid, smoothstep(0.34, 0.66, l - i)); }
vec4 pick(sampler2DArray t, Pieces p, vec2 u, float layer, vec2 dx, vec2 dy) { vec4 a = vec4(0.0), b = vec4(0.0); if (p.k < 0.998) a = textureGrad(t, vec3(u + p.a, layer), dx, dy); if (p.k > 0.002) b = textureGrad(t, vec3(u + p.b, layer), dx, dy); return mix(a, b, p.k); }
uniform sampler2DArray wearA, wearB; uniform vec4 wearAt;
// u: in lengths of the texture; m: the same place in metres; years: its wear, and the layer of what is under its skin.
void side(int layer, vec2 u, vec2 m, vec2 years, float away, out vec3 c, out vec4 b, out float h) {
  vec2 dx = dFdx(u), dy = dFdy(u); Pieces p = pieces(u, 0.31, vec2(4.0, 8.0));
  vec4 a = pick(sheetA, p, u, float(layer), dx, dy); b = pick(sheetB, p, u, float(layer), dx, dy); c = a.rgb * a.rgb; h = a.a;
  if (years.x < 0.0) return;
  // What the grime engine worked out for this surface, as worn_texture lays it on.
  float one = wearAt[int(years.x)]; vec2 v = m * one, vx = dFdx(m) * one, vy = dFdy(m) * one; Pieces q = pieces(v, 0.83, vec2(512.0));
  vec4 w = pick(wearA, q, v, years.x, vx, vy), z = pick(wearB, q, v, years.x, vx, vy);
  float on = w.x, fine = a.a; vec2 lean = vec2(0.0);
  if (w.x < 0.995) {
    vec2 t = m * 0.5; vec4 ua = textureGrad(sheetA, vec3(t, years.y), dFdx(t), dFdy(t)), ub = textureGrad(sheetB, vec3(t, years.y), dFdx(t), dFdy(t));
    on = smoothstep(0.40, 0.60, w.x + (a.a - 0.66) * 0.8 + (ua.a - 0.4) * 0.5 * w.y + 0.22 * (lump(m * 3.1) - 0.5));
    if (away < 70.0 && on > 0.01 && on < 0.99) { float e = 0.004; lean = vec2(pick(wearA, q, v + vec2(e, 0.0), years.x, vx, vy).x - w.x, pick(wearA, q, v + vec2(0.0, e), years.x, vx, vy).x - w.x) * 0.9 * (1.0 - away / 70.0); }
    c = mix(ua.rgb * ua.rgb, c, on); b = mix(ub, b, on); h = mix(ua.a * 0.6 + 0.26 - 0.2 * w.y, h, on); fine = mix(ua.a, a.a, on);
  }
  float bare = 1.0 - on, gap = (w.z * 4.0 - 1.0) / (one * 512.0), wide = max(0.012, length(vec2(length(dFdx(m)), length(dFdy(m)))) * 0.8), split = (1.0 - smoothstep(0.0, wide, gap + 0.05 * (lump(m * 5.0) - 0.5) * min(1.0, 40.0 * w.z))) * min(1.0, 0.03 / wide + 0.25);
  float low = clamp(1.25 - fine, 0.0, 1.0), dirt = clamp(w.w * (0.55 + 0.9 * low), 0.0, 1.0), red = clamp(z.x * (0.6 + 0.7 * low), 0.0, 1.0), lime = smoothstep(0.08, 0.75, z.y * (0.6 + 0.8 * fine)), moss = smoothstep(0.16, 0.50, z.z * (0.35 + 1.1 * low) - 0.1 * a.a);
  c = mix(c, c * 0.30, dirt * 0.85); c = mix(c, vec3(0.13, 0.048, 0.018) + vec3(0.10, 0.045, 0.01) * fine, red * 0.8); c = mix(c, vec3(0.46, 0.45, 0.42), lime * 0.55); c = mix(c, vec3(0.05, 0.062, 0.03) + vec3(0.03, 0.035, 0.0) * fine, moss * 0.8);
  c *= (1.0 - 0.40 * z.w * (0.4 + 0.6 * bare)) * (1.0 - 0.8 * split); h -= 0.35 * split;
  b.z = clamp(mix(b.z, 0.92, max(max(dirt * 0.6, red), max(lime * 0.7, moss))) - 0.22 * z.w * (1.0 - moss), 0.05, 1.0); b.w *= (1.0 - dirt) * (1.0 - red); b.xy += lean;
}
Matter matterOf(vec3 p, vec3 world, vec3 n, vec3 colour, vec4 stuff, float away, bool ground) {
  // Where acid has eaten the ground, what is seen lies deeper: down along the look until it meets the bottom of the pit.
  vec2 sour = ground ? acidOn(world.xz) : vec2(0.0); float sunk = 0.0;
  if (sour.y > 0.002 || (ground && acidAt.w > 0.5 && acidOn(world.xz + vec2(0.1)).y + acidOn(world.xz - vec2(0.1)).y > 0.002)) {
    vec3 look = normalize(world - eye.xyz); look /= max(-look.y, 0.16); float d = 0.0, was_ = 0.0, step_ = 0.24 / 14.0;
    if (away < 40.0) for (int i = 0; i < 14; ++i) { float bottom = max(pit(world.xz + look.xz * d) - acidOn(world.xz + look.xz * d).x, 0.0); if (d >= bottom) break; was_ = d; d += step_; }
    float far_ = d; for (int i = 0; i < 4 && far_ > 0.0; ++i) { float mid = (was_ + far_) * 0.5; if (mid >= max(pit(world.xz + look.xz * mid) - acidOn(world.xz + look.xz * mid).x, 0.0)) far_ = mid; else was_ = mid; }
    sunk = far_; vec3 by = vec3(look.x, 0.0, look.z) * sunk; p += by; world += by; sour = acidOn(world.xz);
  }  Matter m; m.color = colour * tint.rgb; m.n = n; m.rough = how.z >= 0.0 ? how.z : stuff.x; m.metal = how.w >= 0.0 ? how.w : stuff.y; m.sheen = stuff.z; m.spec = stuff.w; m.hole = 1.0;
  if (how.x >= 0.0) {
    vec3 a = abs(n); a = pow(a, vec3(6.0)); a /= a.x + a.y + a.z; int layer = int(how.x); vec3 c = vec3(0.0), lean = vec3(0.0); float rough = 0.0, metal = 0.0, h = 0.0, close = more.z;
    vec3 c1; vec4 b1; float h1; vec2 d;
    if (a.x > 0.02) { side(layer, p.zy * vec2(1.0, -1.0) / more.x, p.zy * vec2(1.0, -1.0), worn.xy, away, c1, b1, h1); d = (b1.xy - 0.5) * 4.0; c += a.x * c1; lean += a.x * vec3(0.0, d.y, -d.x); rough += a.x * b1.z; metal += a.x * b1.w; h += a.x * h1; }
    if (a.y > 0.02) { side(mix_.w >= 0.0 ? int(mix_.w) : layer, p.xz / (mix_.w >= 0.0 ? 6.0 : more.x), p.xz, mix_.w >= 0.0 ? worn.zw : worn.xy, away, c1, b1, h1); d = (b1.xy - 0.5) * 4.0; c += a.y * c1; lean += a.y * vec3(-d.x, 0.0, -d.y); rough += a.y * b1.z; metal += a.y * b1.w; h += a.y * h1; }
    if (a.z > 0.02) { side(layer, p.xy * vec2(1.0, -1.0) / more.x, p.xy * vec2(1.0, -1.0), worn.xy, away, c1, b1, h1); d = (b1.xy - 0.5) * 4.0; c += a.z * c1; lean += a.z * vec3(-d.x, d.y, 0.0); rough += a.z * b1.z; metal += a.z * b1.w; h += a.z * h1; }
    // Near by, its grain once more much finer.
    float nearer = more.y * (1.0 - smoothstep(4.0, 14.0, away));
    if (nearer > 0.01) { vec2 u = (a.x > 0.5 ? p.zy : a.y > 0.5 ? p.xz : p.xy) / more.x * 5.3; int fl = a.y > 0.5 && mix_.w >= 0.0 ? int(mix_.w) : layer; vec4 f = texture(sheetB, vec3(u, fl)); float g = texture(sheetA, vec3(u, fl)).a; vec2 e = (f.xy - 0.5) * 4.0 * nearer * 0.55; lean += a.x > 0.5 ? vec3(0.0, -e.y, -e.x) : a.y > 0.5 ? vec3(-e.x, 0.0, -e.y) : vec3(-e.x, -e.y, 0.0); c *= 1.0 + nearer * (g - 0.6) * 0.7; }
    m.n = normalize(n + (lean - n * dot(lean, n)) * close);
    m.color = tint.rgb * colour * c; m.rough = rough; m.metal = metal; m.spec = 0.5; m.sheen = 0.0; m.hole = mix(1.0, smoothstep(0.1, 0.62, h), 0.75);
    if (how.y < 0.5) {
      // Over the whole height of a wall: pours of different years.
      float big = heap(world.xz * 0.045 + world.y * 0.031); m.color *= mix(vec3(0.74, 0.76, 0.75), vec3(1.16, 1.14, 1.08), big);
    }
  }
  // Where slime lies on the ground, and where the dust was swept off it.
  vec2 mark = vec2(0.0), mu = (world.xz - markAt.xy) * markAt.z, mr = world.xz * markAt.z; float inside = markAt.z > 0.0 ? smoothstep(0.0, 0.03, min(min(mu.x, mu.y), min(1.0 - mu.x, 1.0 - mu.y))) : 0.0;
  if (ground && inside > 0.0) mark = textureLod(marked, mr, 0.0).rg * inside * smoothstep(0.55, 0.85, n.y);  // not on what rises steeply from it
  float dusty = 0.0;
  if (more.w > 0.5 && markAt.w > 0.0) {
    // It lies on all that faces up, in drifts and thin places, and hangs a little on what stands.
    float up = smoothstep(0.3, 0.92, n.y), drift = heap(world.xz * 0.42 + world.y * 0.7), fine = lump(world.xz * 9.0 + world.y * 5.0), side_ = heap(vec2(world.x + world.z, world.y * 1.6) * 0.55);
    dusty = markAt.w * mix(0.55 * smoothstep(0.50, 0.80, side_), 0.35 + 0.95 * smoothstep(0.22, 0.66, drift), up) * (0.80 + 0.35 * fine);
    if (ground) dusty *= 1.0 - 0.94 * smoothstep(0.15, 0.75, mark.y + 0.35 * (fine - 0.5));
    dusty = clamp(dusty, 0.0, 0.96);
  }
  if (ground) {
    float e = 0.06; vec2 g = world.xz; float r = relief(g); m.n = normalize(m.n - vec3(relief(g + vec2(e, 0.0)) - r, 0.0, relief(g + vec2(0.0, e)) - r) / e * n.y);
    // Damp about the pools, and dark where it has only just dried.
    if (water1.y > 0.5) { vec2 s = stillAt(g); if (s.y > 0.02) { float up = world.y + r - s.x / s.y, wet = 1.0 - smoothstep(0.0, 0.07 + 0.05 * lump(g * 2.3), up); wet *= smoothstep(0.02, 0.5, s.y) * smoothstep(0.6, 0.9, n.y); dusty *= 1.0 - wet; m.color *= 1.0 - 0.55 * wet; m.rough = mix(m.rough, 0.16 + 0.25 * m.rough, wet); m.n = normalize(mix(m.n, n, wet * 0.45)); } }
  }
  if (dusty > 0.0) {
    m.color = mix(m.color, vec3(0.33, 0.31, 0.27) * (0.86 + 0.28 * lump(world.xz * 2.7 + world.y)), dusty * 0.86); m.rough = mix(m.rough, 0.97, dusty); m.metal *= 1.0 - dusty; m.sheen = mix(m.sheen, 0.30, dusty); m.n = normalize(mix(m.n, n, dusty * 0.7)); m.hole = mix(m.hole, 1.0, dusty * 0.7);
  }
  if (mark.x > 0.0002) {
    // Slime: thick and cloudy, sallow, with a swollen rim, strings drawn out in it and bubbles caught in it. It is seen on, not through.
    vec2 g = world.xz; float t = mark.x * (0.45 + 1.1 * lump(g * 6.0)), film = smoothstep(0.0006, 0.0013, t), q = 0.03, e = 0.07 * markAt.z;
    vec2 d = vec2(textureLod(marked, mr + vec2(e, 0.0), 0.0).r - textureLod(marked, mr - vec2(e, 0.0), 0.0).r, textureLod(marked, mr + vec2(0.0, e), 0.0).r - textureLod(marked, mr - vec2(0.0, e), 0.0).r) / 0.14;
    // Its rim stands up as high as it will, whatever lies behind it.
    d *= 1.0 + 9.0 * exp(-max(t - 0.0006, 0.0) / 0.0016);
    d += 0.030 * vec2(lump(g * 7.0 + vec2(q, 0.0)) - lump(g * 7.0 - vec2(q, 0.0)), lump(g * 7.0 + vec2(0.0, q)) - lump(g * 7.0 - vec2(0.0, q))) / (2.0 * q);
    float thick = 1.0 - exp(-t * 420.0), cloud = heap(g * 3.1 + vec2(lump(g * 1.3), lump(g * 1.3 + 7.0)) * 2.0), strand = smoothstep(0.80, 0.97, 1.0 - abs(2.0 * lump(g * vec2(3.0, 19.0) + 4.0 * lump(g * 1.7)) - 1.0)) * smoothstep(0.35, 0.7, lump(g * 2.1 + 5.0));
    vec3 body_ = mix(vec3(0.30, 0.285, 0.085), vec3(0.50, 0.485, 0.20), cloud) + 0.10 * strand;
    // Bubbles: a few to a hand's breadth, each a ring that is bright on one side.
    float ring = 0.0; vec2 dome = vec2(0.0);
    if (away < 16.0) for (int k = 0; k < 2; ++k) { float s_ = k == 0 ? 15.0 : 34.0; vec2 c = g * s_ + float(k) * 13.7, i_ = floor(c); ivec2 h_ = ivec2(i_); float r_ = 0.12 + 0.26 * hash21(h_ + 5); if (hash21(h_) < 0.30) { vec2 o_ = c - i_ - 0.5 - 0.22 * (vec2(hash21(h_ + 11), hash21(h_ + 17)) - 0.5); float l_ = length(o_) / r_; if (l_ < 1.0) ring = max(ring, smoothstep(0.55, 0.9, l_) * smoothstep(1.0, 0.92, l_)), dome += o_ / r_ * 0.9 * (1.0 - smoothstep(0.85, 1.0, l_)); } }
    float close_ = smoothstep(16.0, 8.0, away) * smoothstep(0.0012, 0.0022, t); body_ += 0.16 * ring * close_;
    m.color = mix(m.color, mix(m.color * vec3(0.66, 0.63, 0.36), body_, clamp(0.35 + thick, 0.0, 0.97)), film); m.rough = mix(m.rough, 0.20 + 0.10 * cloud, film); m.spec = mix(m.spec, 0.42, film); m.sheen *= 1.0 - film; m.metal *= 1.0 - film; m.hole = mix(m.hole, 1.0, film);
    m.n = normalize(mix(m.n, normalize(n - vec3(d.x, 0.0, d.y) * 4.0 + vec3(dome.x, 0.0, dome.y) * close_ * 0.55), film * 0.95));
  }
  if (sour.x > 0.00015 || sour.y > 0.0015) {
    // The pit: raw, pocked and scorched, and the acid that stands and seethes in it.
    vec2 g = world.xz; float e = 0.045, h0 = pit(g), eaten = smoothstep(0.0015, 0.012, sour.y), wet = smoothstep(0.00025, 0.0011, sour.x * (0.6 + 0.8 * lump(g * 13.0)));
    vec2 d = vec2(pit(g + vec2(e, 0.0)) - pit(g - vec2(e, 0.0)), pit(g + vec2(0.0, e)) - pit(g - vec2(0.0, e))) / (2.0 * e);
    vec3 raw = mix(vec3(0.115, 0.10, 0.065), vec3(0.27, 0.25, 0.16), smoothstep(0.3, 0.75, lump(g * 23.0) * 0.6 + lump(g * 61.0) * 0.4));
    float scorch = smoothstep(0.0, 0.004, sour.y) * (1.0 - smoothstep(0.008, 0.035, sour.y)); m.color = mix(m.color, raw, eaten * 0.9) * (1.0 - 0.6 * scorch); m.rough = mix(m.rough, 0.62, eaten); m.metal *= 1.0 - eaten;
    m.n = normalize(mix(m.n, normalize(vec3(d.x, 1.0, d.y)), eaten)); m.hole = min(m.hole, mix(1.0, clamp(1.0 - 3.2 * max(h0 - 0.5 * (pit(g + 0.12) + pit(g - 0.12)), 0.0) - 1.6 * sunk, 0.35, 1.0), eaten));
    float t_ = eye.w, w_ = 0.035; vec2 b = g * 9.0, m1 = vec2(0.7 * t_, -0.5 * t_), m2 = vec2(-0.6 * t_, 0.9 * t_); vec2 boil = vec2(lump(b + m1 + vec2(0.7, 0.0)) - lump(b + m1 - vec2(0.7, 0.0)) + lump(b * 1.9 + m2 + vec2(0.7, 0.0)) - lump(b * 1.9 + m2 - vec2(0.7, 0.0)), lump(b + m1 + vec2(0.0, 0.7)) - lump(b + m1 - vec2(0.0, 0.7)) + lump(b * 1.9 + m2 + vec2(0.0, 0.7)) - lump(b * 1.9 + m2 - vec2(0.0, 0.7)));
    float foam_ = smoothstep(0.62, 0.80, lump(b * 1.6 + m1 * 1.4)) * 0.6; m.color = mix(m.color, mix(mix(m.color, vec3(0.40, 0.52, 0.035), clamp(0.35 + sour.x * 160.0, 0.0, 0.92)), vec3(0.62, 0.68, 0.30), foam_), wet); m.rough = mix(m.rough, 0.10 + 0.3 * foam_, wet); m.spec = mix(m.spec, 0.55, wet); m.sheen *= 1.0 - wet;
    m.n = normalize(mix(m.n, normalize(vec3(-boil.x * 0.30, 1.0, -boil.y * 0.30)), wet * 0.9)); m.hole = mix(m.hole, 1.0, wet * 0.6);
  }
  return m;
}`;

// First only how far off all is, so that what is hidden costs nothing after.
export const AHEAD = `${HEAD}${FRAME}${THING}${STRAND}
layout(location = 0) in vec3 position; layout(location = 1) in vec3 normal; layout(location = 3) in vec4 matter; layout(location = 4) in vec3 position1; layout(location = 6) in vec3 tangent; invariant gl_Position;
layout(location = 7) in float film;
out float coat, share; flat out float lot;
void main() {
  coat = film;
  vec3 p = mix(position, position1, mix_.x);
  vec4 w = model * vec4(p, 1.0); share = strand(w.xyz, normal, tangent, matter.z); lot = fract(float(gl_VertexID / 32) * 0.618034); vec4 here = viewProj * w; gl_Position = here; gl_Position.xy += misc.yz * here.w;
}`;

// Negative film values encode painted surfaces, back-face ink and the lip arc.
const COVERAGE = `
void checkCoverage(float mark) {
	// A rejected outline or lip fragment must not occlude the skin underneath.
	if ((abs(mark+3.) < .25 && !gl_FrontFacing) || (mark < -4. && abs(mark+6.) > .623))
		discard;
}`;
export const PAINT = `${COVERAGE}
vec3 painted(vec3 color, float mark) {
	if (mark > -.5)
		return color;
	checkCoverage(mark);
	vec3 a = fract(gl_FragCoord.xyx*vec3(.1031,.103,.0973));
	a += dot(a,a.yzx+33.33);
	float paper = fract((a.x+a.y)*a.z)-.5;
	return pow(max(vec3(0.),pow(color,vec3(1./2.2))+paper*(mark == -1. ? .023 : .014)),vec3(2.2));
}`;

export const AHEAD_F = `${HEAD}${COVERAGE}${FRAME}${KEEP}
in float coat, share; flat in float lot;
void main() { checkCoverage(coat); if (gone(share, lot)) discard; }`;

export const SHEETS = `${HEAD}${PAINT}${FRAME}${THING}${STYLE}${MATTER}${DRESS}${CRUST}${KEEP}
in vec3 at, facing, tone, along, own; in vec4 stuff, here, was; in float coat, light, share; flat in float lot;
layout(location = 0) out vec4 o0; layout(location = 1) out vec4 o1; layout(location = 2) out vec4 o2; layout(location = 3) out vec4 o3;
void main() {
  if (gone(share, lot)) discard;
  vec3 n = mix_.z > 0.5 ? normalize(cross(dFdx(at), dFdy(at))) : normalize(facing), view = normalize(eye.xyz - at);
  if (mix_.z > 0.5 ? dot(n, view) < 0.0 : !gl_FrontFacing && how.y != 1.0 && how.y != 4.0) n = -n;
  int kind = int(how.y + 0.5);
  Matter m = matterOf(kind >= 2 ? own : at, at, n, tone, stuff, distance(eye.xyz, at), kind == 3);
  if (coat < -.5)
    m.color = painted(m.color,coat);
  float white = pulse.w > 0.0 ? pulse.w * smoothstep(0.34, 0.50, tone.b * tint.b) : 0.0; if (white > 0.0) { snowed(m, at, n, distance(eye.xyz, at), white); if (white > 0.5) kind = 6; }
  if (kind == 0 || kind == 3) m.color = dressed(m.color, at, n, kind == 3);
  if (kind == 2 && coat > 0.01) {
    // Slime over it: it fills the small folds, is clear where it is thin and yellow where it is thick.
    vec3 g = own * (6.0 / more.x); float t = coat + 0.20 * (lump(g.xy + g.z) + lump(g.yz * 2.3 + g.x) * 0.5 - 0.75), film = smoothstep(0.13, 0.25, t);
    m.color = mix(m.color, mix(m.color * vec3(0.86, 0.85, 0.79), vec3(0.53, 0.51, 0.32), 0.7 * smoothstep(0.25, 0.9, t)), film); m.rough = mix(m.rough, 0.06, film); m.spec = mix(m.spec, 1.0, film); m.sheen *= 1.0 - film; vec2 q = g.xy * 1.7 + g.z * 1.1, e_ = vec2(0.05, 0.0); vec3 wavy = vec3(lump(q + e_) - lump(q - e_), lump(q + e_.yx) - lump(q - e_.yx), lump(q.yx + 9.0 + e_) - lump(q.yx + 9.0 - e_)) * 1.6;
    m.n = normalize(mix(m.n, normalize(n + wavy * 0.55), film * 0.9)); m.hole = mix(m.hole, 1.0, film * 0.6);
  }
  // Slopes too fine for a pixel make it rougher instead of making it sparkle.
  vec3 dx = dFdx(m.n), dy = dFdy(m.n); if (kind != 4) m.rough = sqrt(sqrt(clamp(pow(m.rough, 4.0) + min(0.35 * (dot(dx, dx) + dot(dy, dy)), 0.18), 0.0, 1.0)));
  vec3 keep = kind == 1 ? normalize(along) : m.n;
  o0 = vec4(sqrt(clamp(m.color, 0.0, 1.0)), m.metal);
  o1 = vec4(octa(keep), m.rough, m.spec * 0.9 + float(kind == 3 ? 0 : kind));
  vec2 a = here.xy / here.w, b = was.xy / was.w; o2 = vec4((a - b) * 0.5, m.hole, coat < -.5 ? -clamp(-2.*coat-1.,0.,1.) : m.sheen);
  o3 = vec4(tone * tint.rgb * tint.a, 1.0); if (tint.a <= 0.0) o3.rgb = vec3(0.0); o3.rgb += tone * light; if (kind == 0 || kind == 3) o3.rgb += shone(m.color, at, m.n, kind == 3);
}`;

export const DEPTH_V = `${HEAD}${THING} uniform mat4 to;
layout(location = 0) in vec3 position; layout(location = 4) in vec3 position1;
layout(location = 7) in float film;
out float coat;
void main() { coat = film; gl_Position = to * (model * vec4(mix(position, position1, mix_.x), 1.0)); }`;
export const DEPTH_F = `${HEAD}${COVERAGE}
in float coat;
void main() { checkCoverage(coat); }`;

// What the surroundings look like from one place, simply lit.
export const ROUND_V = `${HEAD}${THING} uniform mat4 to;
layout(location = 0) in vec3 position; layout(location = 1) in vec3 normal; layout(location = 2) in vec3 color; layout(location = 4) in vec3 position1; layout(location = 5) in vec3 normal1;
out vec3 at, facing, tone;
void main() { vec4 w = model * vec4(mix(position, position1, mix_.x), 1.0); at = w.xyz; facing = mat3(model) * mix(normal, normal1, mix_.x); tone = color; gl_Position = to * w; }`;
export const ROUND_F = `${HEAD}${FRAME}${THING}${ROUND}${AIR}
uniform sampler2DArray keyMap, sheetA; uniform vec3 from;
in vec3 at, facing, tone; out vec4 o;
void main() {
  vec3 n = mix_.z > 0.5 ? normalize(cross(dFdx(at), dFdy(at))) : normalize(facing); if (dot(n, from - at) < 0.0) n = -n;
  vec3 c = tone * tint.rgb; if (how.x >= 0.0) { vec4 t = textureLod(sheetA, vec3(0.5, 0.5, how.x), 20.0); c *= t.rgb * t.rgb; }
  vec3 q = (shade[2] * vec4(at + n, 1.0)).xyz * 0.5 + 0.5; float key = max(abs(q.x - 0.5), abs(q.y - 0.5)) < 0.49 ? step(q.z - 0.001, texture(keyMap, vec3(q.xy, 2)).r) : 1.0;
  vec3 e = keyColor.rgb * max(dot(n, keyWay.xyz), 0.0) * key + roundOn(at, n) * PI;
  for (int i = 0; i < int(misc.x); ++i) { vec3 t = lampAt[i].xyz - at; float d = dot(t, t), r = lampAt[i].w; if (d < r * r) e += lampColor[i].rgb * PI * max(dot(n, t) / sqrt(d), 0.0) * square(1.0 - square(d / (r * r))) / (d + 0.2); }
  vec3 l = c * e / PI + tone * tint.rgb * tint.a; float gone = exp(-haze(from, at)); o = vec4(mix(airColor.rgb * mix(0.35, 1.0, openAir(at)), l, gone), 1.0);
}`;

// Clear things, after all that is solid: they bend and tint what is behind.
export const CLEAR = `${HEAD}${FRAME}${THING}${STYLE}${BRDF}${SHADE}${ROUND}${AIR}${LAMPS}
uniform sampler2D behind, depth; out vec4 o;
vec3 placeOf(vec2 u, float d) { vec4 p = invViewProj * vec4(u * 2.0 - 1.0, d * 2.0 - 1.0, 1.0); return p.xyz / p.w; }
`;
// Bells: thin wet skin, bright at its rim, ribs that glow from the heart.
export const GEL = `${CLEAR}
in vec3 at, facing, tone, along, own; in vec4 stuff, here, was; in float coat;
void main() {
  vec3 view = normalize(eye.xyz - at), n = normalize(facing); if (dot(n, view) < 0.0) n = -n;
  float nv = dot(n, view), rim = 1.0 - nv, rib = smoothstep(0.35, 0.75, tone.r), core = smoothstep(0.35, 0.6, tone.r - tone.b);
  Surface s = Surface(at, n, view, tone * 0.8, 0.28, 0.0, 0.0, 0.5, 2, vec3(0.0));
  float key = keyFast(at); vec3 through = keyColor.rgb * key * (0.10 + 0.25 * pow(max(dot(-view, keyWay.xyz), 0.0), 4.0));
  vec3 c = tone * (roundOn(at, n) + roundOn(at, -n) * 0.8 + through) + lit(s, keyWay.xyz, 0.1) * keyColor.rgb * key * 0.6;
  c += mirrored(reflect(-view, n), 0.25) * (0.03 + 0.97 * pow(rim, 5.0)) * 0.7 + vec3(1.0, 0.84, 0.5) * tint.a * (0.04 + 0.9 * core + 0.07 * rib);
  // Flesh lit from within by the machinery under it, as that breathes.
  if (pulse.z > 0.0) { float out_ = length(own.xz) / pulse.z; c += vec3(1.0, 0.80, 0.46) * pulse.y * breath(pulse.x, out_) * (0.10 * rib + 0.030 + 0.30 * exp(-out_ * out_ * 18.0)) ; }
  vec2 u = gl_FragCoord.xy * screen.zw; vec3 back = texture(behind, u + (view.x * n.zx - view.z * n.xz) * vec2(0.012, 0.0) + vec2(0.0, n.y * 0.008)).rgb;
  float a = pulse.z > 0.0 ? clamp(0.035 + 0.20 * rib + 0.34 * rim * rim * rim, 0.0, 1.0) : clamp(0.12 + 0.55 * rib + 0.45 * rim * rim + core, 0.0, 1.0); vec4 f = plainAir(at);
  o = vec4(mix(back * mix(vec3(1.0), tone, 0.35), c * f.a + f.rgb, a), 1.0);
}`;
// Flying water: foam and drops of a fall.
export const FOAM = `${CLEAR}
in vec3 at, facing, tone, along, own; in vec4 stuff, here, was; in float coat;
void main() {
  vec3 view = normalize(eye.xyz - at), n = normalize(facing); if (dot(n, view) < 0.0) n = -n; float key = keyFast(at), rim = pow(1.0 - max(dot(n, view), 0.0), 5.0);
  vec3 c = vec3(0.86, 0.92, 0.92) * (roundOn(at, n) + keyColor.rgb * key * (0.12 + 0.20 * max(dot(n, keyWay.xyz), 0.0) + 0.3 * pow(max(dot(-view, keyWay.xyz), 0.0), 6.0))) + mirrored(reflect(-view, n), 0.1) * (0.03 + 0.9 * rim);
  vec4 f = plainAir(at); vec3 back = texture(behind, gl_FragCoord.xy * screen.zw + n.xy * 0.01).rgb; o = vec4(mix(back, c * f.a + f.rgb, 0.55), 1.0);
}`;

// Standing water: a sheet over the bed. Its rim is where the bed comes
// through; near it the surface curls up, as water does. What is under it is
// bent aside and loses its light by the way it goes through.
export const POOL_V = `${HEAD}${FRAME}
uniform sampler2D still, ripple; uniform vec3 poolGrid; uniform vec4 patch_; out vec3 at; out vec4 here; layout(location = 0) in vec2 corner;
vec2 stillAt(vec2 p) { vec4 s = textureLod(still, ((p - poolGrid.xy) / poolGrid.z + 0.5) / water1.x, 0.0); return mix(s.xy, s.zw, water1.z); }
void main() {
  vec2 p = patch_.xy + corner * patch_.zw; vec2 s = stillAt(p); // Extend the last wet elevation over dry corners. The fragment mask
	// cuts the shore; no triangle should descend to a missing-data sentinel.
	if (s.y <= 0.02) {
		vec2 e = vec2(0.5 * poolGrid.z, 0.0);
		s = stillAt(p + e) + stillAt(p - e) + stillAt(p + e.yx) + stillAt(p - e.yx);
	}
	float y = s.x / max(s.y, 1e-6);
  if (water0.w > 0.5) { vec2 u = (p - water0.xy) / (water0.z * water0.w); if (all(greaterThan(u, vec2(0.0))) && all(lessThan(u, vec2(1.0)))) y += textureLod(ripple, u, 0.0).x; }
  at = vec3(p.x, y, p.y); here = viewProj * vec4(at, 1.0); gl_Position = here; gl_Position.xy += misc.yz * here.w;
}`;
export const POOL_F = `${CLEAR}
${TRACE}${PAINTS}
uniform sampler2D still, gleam, ripple, ground, marked, acid; uniform vec3 poolGrid; uniform vec4 markAt, acidAt; in vec3 at; in vec4 here;
float bed(vec2 p) { return texture(ground, ((p - poolGrid.xy) / poolGrid.z + 0.5) / water1.x).r + relief(p); }
vec2 stillAt(vec2 p) { vec4 s = textureLod(still, ((p - poolGrid.xy) / poolGrid.z + 0.5) / water1.x, 0.0); return mix(s.xy, s.zw, water1.z); }
// What its waves gather on the bed, 1 under flat water, and the foam on it.
vec2 gleamAt(vec2 p) { vec2 u = (p - water0.xy) / (water0.z * water0.w), e = min(u, 1.0 - u); return water1.w > 0.5 ? mix(vec2(1.0, 0.0), texture(gleam, u).xy, smoothstep(0.0, 0.06, min(e.x, e.y))) : vec2(1.0, 0.0); }
float swell(vec2 p) { vec2 u = (p - water0.xy) / (water0.z * water0.w); vec2 e = min(u, 1.0 - u); return water0.w > 0.5 && min(e.x, e.y) > 0.0 ? texture(ripple, u).x * smoothstep(0.0, 0.06, min(e.x, e.y)) : 0.0; }
void main() {
  vec2 s = stillAt(at.xz); if (s.y < 0.02) discard;
  // Hidden by what stands before it, but not by the coarse skin of the bed: where that comes through is told by its fine shape.
  vec2 here2 = gl_FragCoord.xy * screen.zw; float zs = texture(depth, here2).r; if (zs < gl_FragCoord.z) { vec3 f = placeOf(here2, zs); if (f.y > at.y + 0.2 || f.y > texture(ground, ((f.xz - poolGrid.xy) / poolGrid.z + 0.5) / water1.x).r + 0.025) discard; }
  float top = s.x / s.y, deep = top + swell(at.xz) - bed(at.xz); if (deep < 0.0008) discard;
  float e = 0.05; vec2 g = at.xz;
  // Waves of the engine, a breath of wind on it, and the curl at its rim.
  vec2 slope = vec2(swell(g + vec2(e, 0.0)) - swell(g - vec2(e, 0.0)), swell(g + vec2(0.0, e)) - swell(g - vec2(0.0, e))) / (2.0 * e);
  float t = eye.w * style.flow; vec2 w1 = g * 1.9 + vec2(t * 0.21, -t * 0.13), w2 = g * 4.7 + vec2(-t * 0.17, t * 0.24); float q = 0.05;
  slope += 0.010 * style.chop * smoothstep(0.0, 0.05, deep) * (vec2(lump(w1 + vec2(q, 0.0)) - lump(w1 - vec2(q, 0.0)), lump(w1 + vec2(0.0, q)) - lump(w1 - vec2(0.0, q))) / (2.0 * q) + 0.6 * vec2(lump(w2 + vec2(q, 0.0)) - lump(w2 - vec2(q, 0.0)), lump(w2 + vec2(0.0, q)) - lump(w2 - vec2(0.0, q))) / (2.0 * q));
  vec2 out_ = vec2(bed(g + vec2(e, 0.0)) - bed(g - vec2(e, 0.0)), bed(g + vec2(0.0, e)) - bed(g - vec2(0.0, e))); float curl = exp(-deep / 0.006); if (length(out_) > 1e-5) slope -= normalize(out_) * curl * 0.75;
  float froth0 = gleamAt(g).y, steep0 = length(slope), wavy = swell(g); vec2 on_ = g + 0.35 * slope, cell = vec2(0.0); if (style.water > 0.0) { if (froth0 > 0.0) slope += 0.39 * froth0 * (vec2(lump(g * 63.0 + t * 1.28), lump(g * 48.0 - t * 1.16)) - 0.5); if (style.plates > 0.0) cell = cellOn(meander(on_, t) * style.netScale + afloat(t), t).xy, slope += 0.13 * style.plates * (hash2(cell + 3.0) - 0.5); }
  vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y)), view = normalize(eye.xyz - at); float nv = max(dot(n, view), 0.02), f = 0.02 + 0.98 * pow(1.0 - nv, 5.0);
  // Down through it to the bed.
  vec3 in_ = refract(-view, style.bend == 1.0 ? n : normalize(mix(vec3(0.0, 1.0, 0.0), n, style.bend)), 1.0 / 1.33); vec3 hit = at + in_ * (deep / max(-in_.y, 0.2)); vec4 c = viewProj * vec4(hit, 1.0); vec2 u = c.xy / c.w * 0.5 + 0.5 + misc.yz * 0.5, own = gl_FragCoord.xy * screen.zw;
  float z = texture(depth, u).r; vec3 there = placeOf(u, z); if (there.y > at.y + 0.02) { u = own; there = placeOf(u, texture(depth, u).r); }
  float way = deep / max(-in_.y, 0.2) * 1.0, light = deep, key = keyAt(at, n, 0.0);
  vec3 lost = exp(-(way + light) * vec3(5.2, 2.6, 3.0) * 1.15), haze_ = (roundOn(at, vec3(0.0, 1.0, 0.0)) + keyColor.rgb * key * 0.22) * vec3(0.045, 0.085, 0.075);
  // Waves gather the light on the bed.
  float bend = (swell(hit.xz + vec2(0.09, 0.0)) + swell(hit.xz - vec2(0.09, 0.0)) + swell(hit.xz + vec2(0.0, 0.09)) + swell(hit.xz - vec2(0.0, 0.09)) - 4.0 * swell(hit.xz)) / 0.0081;
  float gather = clamp(1.0 - bend * deep * 0.6, 0.55, 2.2); if (water1.w > 0.5) { vec3 fall = refract(-keyWay.xyz, vec3(0.0, 1.0, 0.0), 1.0 / 1.33); gather = 1.0 + (gleamAt(hit.xz - fall.xz / max(-fall.y, 0.2) * deep).x - 1.0) * 0.8 * key; }
  vec3 under = textureLod(behind, u, 0.0).rgb * gather * lost + haze_ * (1.0 - lost);
  // Paint is as bright as the place is, or as it is picked where the exposure is fixed.
  float paint = style.exposure > 0.0 ? 1.0 : dot(roundOn(at, vec3(0.0, 1.0, 0.0)) + keyColor.rgb * key * max(keyWay.y, 0.0) / PI, vec3(0.2126, 0.7152, 0.0722)), covered = 0.0; vec3 up2 = vec3(0.0, 1.0, 0.0);
  if (style.water > 0.0) {
    float far_ = min(way, 3.0), lap = smoothstep(0.0, 0.42, far_); if (style.bands > 0.0) far_ = (floor(far_ / style.bands) + 0.5) * style.bands; vec3 left = exp(-far_ * style.absorb * vec3(2.96, 1.1, 0.84)), base = textureLod(behind, u, 0.0).rgb * gather;
    vec2 q2 = meander(mix(hit.xz + vec2(keyWay.x, keyWay.z) / max(keyWay.y, 0.2) * 0.75 * deep, on_, style.netLift), t); float focused = style.net > 0.0 ? netOf(q2, t) : 0.0;
    base += (base + vec3(0.15, 0.26, 0.23) * paint) * 2.0 * style.netTint * focused * lap * (1.0 - style.netLift) * mix(0.2, 1.0, key);
    vec3 col = base * left + style.waterTint * paint * mix(vec3(0.333, 0.350, 0.384), vec3(1.0), 0.45 + 0.46 * lump(0.68 * q2)) * (1.0 - left); col = mix(style.flatTint * paint, col, style.clear);
    if (style.lines > 0.0) { vec2 band = stripes(g + 0.2 * slope, wavy, t); col = mix(mix(col, style.lineTint * paint, style.lines * band.x), style.foamTint * paint, style.lines * style.lineEdge * band.y); }
    if (style.plates > 0.0) col *= mix(1.0, 0.62 + 0.76 * hash2(cell).x, style.plates);
    vec2 lean = -view.xz / max(0.3, view.y) * style.underDepth;
    if (style.netWalls > 0.0) {
      // Down along the bent look: where it comes into another cell it has gone through a wall, and how near each side was tells how deep.
      vec3 a_ = cellOn(meander(on_, t) * style.netScale + afloat(t), t); vec2 bent = in_.xz / max(0.3, -in_.y) * style.underDepth; float wall = 0.0;
      for (int i = 1; i <= 6; ++i) { vec3 b_ = cellOn(meander(on_ + bent * float(i) / 6.0, t) * style.netScale + afloat(t), t); if (any(notEqual(a_.xy, b_.xy))) { float down = (float(i) - 1.0 + a_.z / max(0.0001, a_.z + b_.z)) / 6.0; vec2 k = on_ + bent * down; wall = square(1.0 - down) * (0.35 + 0.65 * lump(vec2(dot(k, vec2(23.0, 17.0)), down * 3.0)) * (0.6 + 0.8 * lump(k * 61.0 + down * 9.0))); break; } a_ = b_; }
      col = mix(col, style.underTint * paint, style.netWalls * wall);
    }
    if (style.netUnder > 0.0) { float second = netOf(meander(on_ + lean, t), t); col = mix(col, style.underTint * paint, style.netUnder * mix(min(1.0, second), cutAt(second), style.netCut)); }
    // Lines on the surface are paint up to their full strength and light beyond it.
    float line = focused * style.netLift, painted_ = mix(min(1.0, line), cutAt(line), style.netCut);
    if (style.crust > 0.0) { vec4 top_ = crustOn(mix(on_, g, style.crustPieces) + afloat(t) / style.netScale, slope, smoothstep(0.02, 0.5, froth0) + smoothstep(0.5, 1.4, steep0), keyWay.xyz, up2); covered = top_.a * (1.0 - min(1.0, 1.6 * painted_) * style.crustSplit); painted_ *= 1.0 - covered; col = mix(col, top_.rgb * paint, covered); }
    vec3 ink = mix(style.netTint, style.netCore, smoothstep(0.6, 2.2, line) * (1.0 - style.netCut)) * paint; col = mix(col, ink, painted_) + 0.6 * ink * max(0.0, line - 1.0) * (1.0 - style.netCut) * (1.0 - covered);
    if (style.crustSheen > 0.0) { vec3 r2 = reflect(-view, up2); float graze = 1.0 - max(0.0, dot(view, up2)); col += covered * style.crustSheen * mirrored(r2, 0.3) * (0.06 + 0.94 * graze * graze * graze) * smoothstep(-0.05, 0.2, r2.y); }
    under = mix(under, col, style.water);
  }
  vec3 up = reflect(-view, n); up.y = abs(up.y) + 0.001; vec4 r = trace(at + n * 0.01, up, ign(gl_FragCoord.xy + 5.588 * wide.w), 26); if (r.z > 0.0) r = vec4(textureLod(behind, r.xy, 0.0).rgb, r.z);
  vec3 seen = mix(mirrored(up, 0.05) * mix(0.35, 1.0, openAir(at)), r.rgb, r.a);
  Surface s1 = Surface(at, n, view, vec3(0.0), 0.06, 0.0, 0.0, 0.25, 0, vec3(0.0)); vec3 shine = lit(s1, keyWay.xyz, keyWay.w) * keyColor.rgb * key + lampsOn(s1, 0.0);
  vec4 fog = plainAir(at); f = min(1.0, f * style.mirror) * (1.0 - covered); shine *= style.glints * style.glintTint * (1.0 - covered); vec3 full = under * (1.0 - f) + (seen * f + shine) * fog.a + fog.rgb * f;
  if (style.water > 0.0 || froth0 > 0.0) {
    // Foam: what broke or fell in leaves air in the water for a while.
    float grain_ = lump(g * 62.0 + 0.56 * t), fleck = lump(g * 139.0 - 0.28 * t), steep = smoothstep(0.17, 0.91, steep0), froth = froth0 * (0.38 + 0.36 * steep) + 0.11 * steep * smoothstep(0.002, 0.068, wavy), much = froth * style.foam;
    float foam_ = mix(clamp(much * smoothstep(0.62, 1.05, 0.30 * grain_ + 0.57 * fleck + 0.37 * lump(g * 97.0 + t * 0.72) + 0.15 * steep) * 1.6, 0.0, 0.89), smoothstep(0.15, 0.18, much), style.foamCut), stroke = 3.5 * fwidth(much), inked_ = smoothstep(0.15 - stroke, 0.15 - 0.6 * stroke, much), wob = 0.35 * (lump(g * 5.0 + 0.5 * t) - 0.5);
    if (style.shore > 0.0) { float some = mix(1.0, smoothstep(0.40, 0.74, lump(g * 1.3 + 3.0) + 0.3 * (lump(g * 5.0 + 0.12 * t) - 0.5)), style.shorePatches), low = at.y - placeOf(here2, zs).y, b_ = low / style.shore + wob, w_ = fwidth(b_); foam_ = max(foam_, some * (1.0 - smoothstep(mix(0.8, 0.1, style.shorePatches), 1.0, low / max(0.001, style.shore * (0.35 + 0.65 * some)) + wob))); inked_ = max(inked_, 1.0 - smoothstep(1.0 + 2.0 * w_, 1.0 + 3.5 * w_, b_)); }
    if (style.shoreWaves > 0.0) {
      // Each line starts out in deep water, thins and breaks as it comes near the land.
      float d_ = deep + 0.05 * (lump(g * 2.3 + 0.1 * t) - 0.5), near_ = 1.0 - smoothstep(0.16, 0.42, d_), w_ = 0.17 * near_ * near_ * smoothstep(0.22, 0.5, lump(g * 3.1 - 0.07 * t) + 0.3 * near_), e_ = fwidth(d_ / 0.15) + 0.01; foam_ = max(foam_, style.shoreWaves * (1.0 - smoothstep(w_ - e_, w_ + e_, abs(fract(d_ / 0.15 + 0.11 * t) - 0.5))) * step(0.004, w_));
    }
    if (style.rippleGrain > 0.0) foam_ *= mix(1.0, min(1.2, 0.10 + 0.9 * sparks(g * 1.3 + 5.0, t)), 0.85 * style.rippleGrain);
    if (style.ripple > 0.0 || style.rippleGlow > 0.0) { float ramp = mix(max(0.002, 1.5 * fwidth(steep0)), style.rippleEdge, smoothstep(0.03, 0.10, style.rippleEdge)), least = mix(0.14, 0.025, style.rippleReach), go = smoothstep(least, least + ramp * mix(1.0, 0.5, style.rippleReach), steep0); if (style.rippleGrain > 0.0) go *= mix(1.0, 0.2 + sparks(g, t), style.rippleGrain); full = mix(full, style.rippleTint * paint, style.ripple * min(1.0, go)) + style.rippleTint * paint * style.rippleGlow * go; }
    if (style.outline > 0.0) full = mix(full, style.inkTint * paint, style.outline * inked_);
    full = mix(full, style.foamTint * paint * fog.a + fog.rgb, foam_) + style.foamTint * paint * style.foamGlow * (foam_ + 0.25 * froth);
  }
  // Slime floats on it, and where acid has opened the ground the water has gone.
  vec2 mu = (at.xz - markAt.xy) * markAt.z; float slime = markAt.z > 0.0 && min(min(mu.x, mu.y), min(1.0 - mu.x, 1.0 - mu.y)) > 0.0 ? textureLod(marked, at.xz * markAt.z, 0.0).r * (0.45 + 1.1 * lump(at.xz * 6.0)) : 0.0;
  vec2 au = (at.xz - acidAt.xy) * acidAt.z; vec2 sour = acidAt.w > 0.5 && min(min(au.x, au.y), min(1.0 - au.x, 1.0 - au.y)) > 0.0 ? textureLod(acid, au, 0.0).rg : vec2(0.0);
  o = vec4(full, smoothstep(0.0008, 0.0035, deep) * (1.0 - smoothstep(0.0006, 0.0013, slime)) * (1.0 - smoothstep(0.0005, 0.003, max(sour.x, sour.y))));
}`;

// Threads: each piece a band that faces the eye, never thinner than a point of
// the picture; what it is thinner than that, it covers less. Silk glints along
// its length; slime is a clear round string.
export const THREAD_V = `${HEAD}${FRAME} layout(location = 0) in vec4 a0; layout(location = 1) in vec4 b0; layout(location = 2) in float make; layout(location = 3) in vec4 a1; layout(location = 4) in vec4 b1; uniform float share;
out vec3 at, run, aside; out float across, cover, stuff;
void main() {
  vec4 a = mix(a0, a1, share), b = mix(b0, b1, share); if (a1.w <= 0.0) a.w = 0.0; if (b1.w <= 0.0) b.w = 0.0;
  float k = float(gl_VertexID >> 1), v = float(gl_VertexID & 1) * 2.0 - 1.0; vec4 p = mix(a, b, k); vec3 d = b.xyz - a.xyz; float l = length(d); run = l > 1e-7 ? d / l : vec3(0.0, 1.0, 0.0);
  aside = normalize(cross(run, eye.xyz - p.xyz) + vec3(1e-9, 0.0, 0.0)); vec4 c = viewProj * vec4(p.xyz, 1.0);
  float dot_ = c.w * 2.0 / (screen.y * length(vec3(viewProj[0][1], viewProj[1][1], viewProj[2][1]))), wide_ = max(p.w * 1.15, dot_ * 1.5); cover = clamp(p.w * 1.9 / wide_, 0.0, 1.0); across = v; stuff = make;
  at = p.xyz + aside * v * wide_; gl_Position = a.w + b.w <= 0.0 ? vec4(0.0, 0.0, -2.0, 1.0) : viewProj * vec4(at + run * (k - 0.5) * wide_ * 0.3, 1.0);
}`;
// The light from all round and the air change little along a thread: threads of
// silk bring both from their ends (`calm`). What casts edges is asked for at each point.
const thread = calm => `${CLEAR} in vec3 at, run, aside; in float across, cover, stuff; ${calm ? "in vec3 round; in vec4 haze_;" : ""}
// What lamps give a thread: it is so thin that all of its round is seen at once, and one look into the shadow maps is enough.
uniform int nears, near_[24];  // the lamps that reach it, and one more than how many; none told: all
vec3 lampsOnThread(vec3 view, vec3 hue, float tight) {
  vec3 sum = vec3(0.0); float tv = dot(run, view), sv = sqrt(max(0.0, 1.0 - tv * tv));
  int all = nears > 0 ? nears - 1 : int(misc.x);
  for (int k = 0; k < all; ++k) {
    int i = nears > 0 ? near_[k] : k; vec3 to = lampAt[i].xyz - at; float d2 = dot(to, to), r = lampAt[i].w; if (d2 > r * r) continue;
    vec3 l = to / sqrt(d2); float fade = square(1.0 - square(d2 / (r * r))); if (lampFace[i].y > 0.0) { fade *= beam(-dot(l, lampWay[i].xyz), lampFace[i].x, lampFace[i].y); if (fade < 1e-4) continue; }
    if (lampFace[i].z > 0.0) { fade *= tableAt(i, at, vec3(0.0)); if (fade < 1e-4) continue; }
    else if (i < 4) { vec4 c = lampShade[i] * vec4(at, 1.0); vec3 q = c.xyz / max(c.w, 0.05); if (max(abs(q.x), abs(q.y)) < 0.98 && texture(keyMap, vec3((q.xy * 0.5 + 0.5) * 0.5 + vec2(i & 1, i >> 1) * 0.5, 3.0)).r < q.z * 0.5 + 0.5 - 0.0009 / max(c.w, 0.05)) continue; }
    float tl = dot(run, l), sl = sqrt(max(0.0, 1.0 - tl * tl)); sum += (hue * sl * 0.22 + 0.5 * pow(max(0.0, sl * sv - tl * tv), tight)) * lampColor[i].rgb * fade / (d2 + square(lampFace[i].w));
  }
  return sum;
}
void main() {
  float full = cover * smoothstep(1.0, 0.1, abs(across)); ${calm ? "if (full < 0.004) discard;" : ""}
  vec3 view = normalize(eye.xyz - at), out_ = normalize(cross(aside, run)); if (dot(out_, view) < 0.0) out_ = -out_; float key = keyFast(at); vec4 f = ${calm ? "haze_" : "plainAir(at)"};
${calm ? "" : `  if (stuff > 0.95) {
    vec3 n = normalize(aside * across + out_ * sqrt(max(0.0, 1.0 - across * across)) + 1e-6); float nv = max(dot(n, view), 0.02), rim = 0.03 + 0.97 * pow(1.0 - nv, 5.0);
    Surface s = Surface(at, n, view, vec3(0.42, 0.39, 0.24), 0.10, 0.0, 0.0, 0.55, 2, run); vec3 back = texture(behind, gl_FragCoord.xy * screen.zw + (viewProj * vec4(n, 0.0)).xy * vec2(0.02, 0.02) * cover).rgb;
    vec3 c = back * vec3(0.86, 0.83, 0.50) * 0.42 + vec3(0.42, 0.40, 0.17) * (roundOn(at, n) + keyColor.rgb * key * (0.10 + 0.22 * pow(max(dot(-view, keyWay.xyz), 0.0), 3.0))) + mirrored(reflect(-view, n), 0.08) * rim + lit(s, keyWay.xyz, 0.02) * keyColor.rgb * key + lampsOn(s, 0.0);
    o = vec4(c * f.a + f.rgb, cover * smoothstep(1.0, 0.86, abs(across))); return;
  }`}
  float tl = dot(run, keyWay.xyz), tv = dot(run, view), sl = sqrt(max(0.0, 1.0 - tl * tl)), sv = sqrt(max(0.0, 1.0 - tv * tv)), old = stuff / 0.9;
  vec3 hue = mix(vec3(0.80, 0.82, 0.80), vec3(0.34, 0.31, 0.26), old); float glint = pow(max(0.0, sl * sv - tl * tv), mix(40.0, 9.0, old));
  vec3 c = hue * (${calm ? "round" : "(roundOn(at, vec3(0.0, 1.0, 0.0)) + roundOn(at, out_)) * 0.55"} + keyColor.rgb * key * sl * 0.035) + keyColor.rgb * key * glint * mix(0.085, 0.02, old) + lampsOnThread(view, hue, mix(24.0, 7.0, old));
  o = vec4(c * f.a + f.rgb, full * mix(0.92, 0.80, old));
}`;
export const THREAD_F = thread(false), SILK_F = thread(true);

export const DROP_V = `${HEAD}${FRAME}${STYLE} layout(location = 0) in vec3 at0; layout(location = 1) in vec3 speed; layout(location = 2) in float size0; uniform float ago; out vec2 q; out vec3 at;
void main() { float size = hash21(ivec2(floatBitsToInt(size0) >> 4, 3)) <= style.sprayCount ? size0 * style.spraySize : 0.0; vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0 - 1.0; q = c; vec3 p = at0 - speed * ago, to = normalize(eye.xyz - p), run = speed * 0.016, side = normalize(cross(to, length(speed) > 0.05 ? normalize(speed) : vec3(0.0, 1.0, 0.0)));
  at = p + side * c.x * size * 1.3 + (length(speed) > 0.05 ? normalize(speed) : vec3(0.0, 1.0, 0.0)) * c.y * (size * 1.3 + length(run) * 0.5); gl_Position = viewProj * vec4(at, 1.0); }`;
export const DROP_F = `${CLEAR} in vec2 q; in vec3 at;
void main() { float r = dot(q, q); if (r > 1.0) discard; vec3 view = normalize(eye.xyz - at); vec3 up = vec3(0.0, 1.0, 0.0);
  o = vec4(mirrored(normalize(-view + up * (0.6 + q.y * 0.5)), 0.2) * 0.75 + keyColor.rgb * keyFast(at) * 0.35 * smoothstep(0.5, 0.0, length(q - vec2(0.2, 0.3))) + roundOn(at, up) * 0.5, 0.75 * (1.0 - r * r));
  // As paint, or as something that glows and cools from its rim inward.
  if (style.sprayFlat > 0.0 || style.sprayGlow > 0.0) { float paint = style.exposure > 0.0 ? 1.0 : dot(roundOn(at, up) + keyColor.rgb * 0.2, vec3(0.2126, 0.7152, 0.0722)), facing = sqrt(1.0 - r); o.rgb = mix(o.rgb, style.sprayTint * paint * mix(1.0, 0.6 + 0.45 * facing, style.sprayCool), style.sprayFlat) + style.sprayTint * paint * style.sprayGlow * mix(1.0, 0.35 + 0.8 * facing * facing, style.sprayCool); o.a = mix(o.a, smoothstep(1.0, 0.8, r), style.sprayFlat); } }`;

// Sheets of water that a blow throws up, torn where nothing is left of their
// strength. What is behind is seen through them, bent; the wet edge of a tear
// is round and catches the light.
export const VEIL_V = `${HEAD}${FRAME} layout(location = 0) in vec3 position; layout(location = 1) in vec3 normal; layout(location = 2) in float strength; out vec3 at, facing; out vec4 here; out vec2 left;
void main() { at = position; facing = normal; left = vec2(strength, float(gl_VertexID / 192 % 17) / 16.0); here = viewProj * vec4(position, 1.0); gl_Position = here; gl_Position.xy += misc.yz * here.w; }`;
export const VEIL_F = `${CLEAR} in vec3 at, facing; in vec4 here; in vec2 left;
void main() {
  float edge = min(left.x, left.y * 12.0), wide_ = max(0.015, fwidth(edge)); vec2 g = vec2(dFdx(edge), dFdy(edge)); if (edge <= 0.0) discard;
  float rim = 1.0 - smoothstep(0.025, 0.30 + wide_ * 1.08, edge); vec3 view_ = normalize(eye.xyz - at), n = facing / max(0.002, length(facing)); if (dot(n, view_) < 0.0) n = -n;
  vec3 bevel = vec3(g / max(0.0001, length(g)), 0.0) * mat3(view), wrinkle = sin(at.yzx * 126.0 + at.zxy * 37.0) + 0.53 * sin(at.zxy * 214.0 - at.xyz * 67.0); n = normalize(n + 0.166 * wrinkle - 1.33 * rim * bevel);
  float f = clamp(abs(dot(n, view_)), 0.0, 1.0), key = keyFast(at); vec3 r = reflect(-view_, n), round = roundOn(at, vec3(0.0, 1.0, 0.0)); vec2 u = clamp(here.xy / here.w * 0.5 + 0.5 - (mat3(view) * n).xy * (0.038 + 0.052 * rim + 0.019 * (1.0 - f)) / 1.27, 0.002, 0.998);
  vec3 past = textureLod(behind, u, 0.0).rgb, seen = mirrored(r, 0.08), c; float up_ = smoothstep(-0.17, 0.92, r.y), mirror_ = 0.09 + 0.73 * pow(1.0 - f, 2.9), sun = max(0.0, dot(r, keyWay.xyz)), across = abs(dot(n, keyWay.xyz));
  c = mix(past * vec3(0.93, 1.0, 1.0), seen, min(1.0, mirror_ + 0.15 * rim)) + keyColor.rgb / PI * key * (0.44 * pow(sun, 41.0) + 4.5 * pow(sun, 420.0) + vec3(0.46, 0.69, 0.71) * (0.024 + 0.13 * across * across) * (0.34 + 0.66 * up_)) + round * vec3(0.75, 0.94, 1.0) * (0.42 * pow(up_, 5.0) + (0.092 + 0.58 * up_) * rim * rim);
  float paint = style.exposure > 0.0 ? 1.0 : dot(round + keyColor.rgb * 0.2, vec3(0.2126, 0.7152, 0.0722)); c = mix(c, style.sprayTint * paint * mix(1.0, 0.35 + 0.65 * rim, style.sprayCool), style.sprayFlat) + 0.5 * style.sprayTint * paint * style.sprayGlow * mix(1.0, 0.16 + 1.1 * rim * rim + 0.3 * (1.0 - f), style.sprayCool);
  o = vec4(c, mix(mix(0.58, 0.93, min(1.0, mirror_ + rim)), 1.0, style.sprayFlat) * smoothstep(0.0, wide_ * 0.48, edge));
}`;

// Figures made of points, each a card that stands upright and faces the eye.
// `stretch` makes up for what a look from above takes off their height. The
// points stay square and sharp at any size, and their relief gives them depth.
const CARD = `layout(location = 0) in vec4 foot; layout(location = 1) in vec4 last; layout(location = 2) in vec4 cell; layout(location = 3) in vec4 how; layout(location = 4) in vec4 tone;
// foot: place, which it is; last: place before, how it glows; cell: its corner and its size in points, negative for one turned over; how: half width, height, how much of it is below the foot, depth of its relief
vec2 corner() { return vec2(gl_VertexID & 1, gl_VertexID >> 1); }
vec2 pointOf(vec2 c) { return cell.xy + vec2(cell.z < 0.0 ? 1.0 - c.x : c.x, 1.0 - c.y) * abs(cell.zw); }
`;
export const FIGURE_V = `${HEAD}${FRAME}${CARD} uniform float stretch;
out vec3 at; out vec4 here, was; out vec2 dot_; flat out vec4 rim, hue; flat out vec3 own;
void main() {
  vec2 c = corner(); vec3 off = vec3(view[0][0], view[1][0], view[2][0]) * (c.x * 2.0 - 1.0) * how.x + vec3(0.0, (c.y * how.y - how.z) * stretch, 0.0);
  at = foot.xyz + off; here = viewProj * vec4(at, 1.0); was = lastViewProj * vec4(last.xyz + off, 1.0); dot_ = pointOf(c); rim = vec4(cell.xy + 0.5, cell.xy + abs(cell.zw) - 0.5); hue = vec4(tone.rgb, last.w); own = vec3(foot.w, how.w, sign(cell.z));
  gl_Position = here; gl_Position.xy += misc.yz * here.w;
}`;
export const FIGURE_F = `${HEAD}${FRAME} uniform sampler2D points, relief_;
in vec3 at; in vec4 here, was; in vec2 dot_; flat in vec4 rim, hue; flat in vec3 own;
layout(location = 0) out vec4 o0; layout(location = 1) out vec4 o1; layout(location = 2) out vec4 o2; layout(location = 3) out vec4 o3;
void main() {
  vec2 i = floor(dot_ + 0.5), q = clamp(i + clamp((dot_ - i) / max(fwidth(dot_), 1e-4), -0.5, 0.5), rim.xy, rim.zw) / vec2(textureSize(points, 0));
  vec4 t = texture(points, q), m = texture(relief_, q); if (t.a < 0.5) discard;
  vec3 right = vec3(view[0][0], view[1][0], view[2][0]), front = normalize(cross(right, vec3(0.0, 1.0, 0.0))), s = m.xyz * 2.0 - 1.0, n = normalize(right * s.x * own.z + vec3(0.0, s.y, 0.0) + front * max(s.z, 0.05)), c = pow(t.rgb, vec3(2.2)) * hue.rgb;
  // Its place stays on the line of sight and only comes nearer, so that light and what it cuts through see it round.
  vec3 v = normalize(eye.xyz - at); vec4 p = viewProj * vec4(at + v * own.y * m.a / max(dot(v, front), 0.3), 1.0); gl_FragDepth = p.z / p.w * 0.5 + 0.5;
  o0 = vec4(sqrt(clamp(c, 0.0, 1.0)), 0.0); o1 = vec4(octa(n), 0.9, 0.2 + 5.0); o2 = vec4((here.xy / here.w - was.xy / was.w) * 0.5, mix(0.6, 1.0, smoothstep(0.05, 0.6, m.a)), own.x); o3 = vec4(c * hue.a, 1.0);
}`;
// The outlines of those that throw shadows, one to a tile.
export const OUTLINE_V = `${HEAD}${CARD} out vec2 dot_;
void main() { vec2 c = corner(); int i = int(foot.w + 0.5); dot_ = pointOf(c); gl_Position = i < 32 ? vec4((vec2(i & 7, i >> 3) + c) * 0.25 - 1.0, -1.0, 1.0) : vec4(0.0, 0.0, -2.0, 1.0); }`;
export const OUTLINE_F = `${HEAD} uniform sampler2D points; in vec2 dot_;
void main() { if (texelFetch(points, clamp(ivec2(floor(dot_)), ivec2(0), textureSize(points, 0) - 1), 0).a < 0.5) discard; }`;
