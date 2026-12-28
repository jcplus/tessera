// The laws of light of the live renderer, for every shader that needs them.
// What each does is said once here and used for whatever is in the scene.
export const HEAD = `#version 300 es
precision highp float; precision highp int; precision highp sampler2D; precision highp sampler3D; precision highp samplerCube; precision highp sampler2DArray;
const float PI = 3.14159265;
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float square(float x) { return x * x; }
vec2 octa(vec3 n) { n /= abs(n.x) + abs(n.y) + abs(n.z); vec2 o = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0); return o; }
vec3 unocta(vec2 o) { vec3 n = vec3(o, 1.0 - abs(o.x) - abs(o.y)); float t = max(-n.z, 0.0); n.x += n.x >= 0.0 ? -t : t; n.y += n.y >= 0.0 ? -t : t; return normalize(n); }
float hash21(ivec2 p) { uint h = uint(p.x) * 374761393u + uint(p.y) * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return float((h ^ (h >> 16)) & 0xffffffu) / 16777215.0; }
float lump(vec2 p) { vec2 i = floor(p), f = p - i; ivec2 c = ivec2(i); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash21(c), hash21(c + ivec2(1, 0)), f.x), mix(hash21(c + ivec2(0, 1)), hash21(c + ivec2(1, 1)), f.x), f.y); }
float heap(vec2 p) { return 0.5 * lump(p) + 0.27 * lump(p * 2.1 + 7.0) + 0.15 * lump(p * 4.3 + 3.0) + 0.08 * lump(p * 9.1); }
// Share of its light that a beam sends off at the cosine c from its middle, as the engine has it.
float beam(float c, float hot, float spill) { if (spill <= 0.0) return 1.0; float a = acos(clamp(c, -1.0, 1.0)), e = clamp((spill - a) / (spill * 0.12), 0.0, 1.0); return 0.95 * exp2(-a * a / (hot * hot)) + 0.05 * e * e * (3.0 - 2.0 * e); }
// The light that runs through a body with every breath, at a place so far from its source.
float breath(float beat, float far) { return 0.1 + 0.9 * square(0.5 + 0.5 * cos(2.0 * PI * (beat - 0.6 * far))); }
// The unevenness of the bed, as the water engine has it.
float relief(vec2 p) { return 0.075 * (lump(p * 0.55) - 0.5) + 0.032 * (lump(p * 1.7 + vec2(19.0, 7.0)) - 0.5) + 0.012 * (lump(p * 5.3 + vec2(3.0, 41.0)) - 0.5); }
`;

// Uniforms all shaders of a frame share.
export const FRAME = `
layout(std140) uniform Frame {
  mat4 view, proj, viewProj, invViewProj, lastViewProj, shade[3];
  vec4 eye, keyWay, keyColor, air, airColor, room0, room1, screen, wide, misc, water0, water1;
  vec4 lampAt[24], lampColor[24], lampFace[24];
  mat4 lampShade[4];
  vec4 lampWay[24];
};
// lampWay: the way a beam points, for one that is not round; lampFace: x half angle of its middle, y of the whole, radians, 0 for a round one, z which table holds what stands in its light, from 1, 0 for none, w its size.
// eye.w time; keyWay.w softness; air: thickness, height it halves in, foot, glare; screen: size, 1/size;
// wide: half sizes of the three maps, frame; misc: lamps, jitter x y, exposure of the last frame; water0: window x z cell cells; water1: grid cells, on, how far it has come to its next state, whether it is told what light its waves gather
`;

// What a thing brings of its own.
export const THING = `
layout(std140) uniform Thing { mat4 model, lastModel; vec4 tint, how, more, mix_, worn, pulse; };
// tint.a emission; how: texture layer or -1, kind, roughness and metal of its own or -1; more: texture span, relief, texture strength, whether dust lies on it; mix_: between, was between, flat, second layer; worn: the layer of its wear and what is under its skin, the same for what lies on top, -1 for none; pulse: where in its breath it is, 0..1, how bright its light is, half its width for a clear one, how much of it is snow where it is white
`;

// Reflection: GGX with height-correlated Smith, Schlick, and the energy that a
// single bounce leaves out given back.
export const BRDF = `
float ggx(float nh, float a) { float d = nh * nh * (a * a - 1.0) + 1.0; return a * a / (PI * d * d); }
float smith(float nv, float nl, float a) { float a2 = a * a; return 0.5 / (nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2) + 1e-5); }
vec3 schlick(vec3 f0, float c) { return f0 + (1.0 - f0) * pow(1.0 - c, 5.0); }
vec2 split(float rough, float nv) { vec4 r = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04); float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y; return vec2(-1.04, 1.04) * a + r.zw; }
struct Surface { vec3 at, n, view, color; float rough, metal, sheen, spec; int kind; vec3 along; };
vec3 f0of(Surface s) { return mix(vec3(0.08 * s.spec), s.color, s.metal); }
// Hair as a fibre: light off its scales, light through it once, and light that
// went in, came back off its far wall and out again. Each lies along the fibre
// as a bell of area one, tilted by the scales, and about it by its own spread.
float bell(float x, float wide) { return exp(-0.5 * square(x / wide)) / (wide * 2.5066283); }
float glance(float c) { return 0.0465 + 0.9535 * pow(clamp(1.0 - c, 0.0, 1.0), 5.0); }
vec3 fibre(Surface s, vec3 l) {
  float ti = dot(s.along, l), tr = dot(s.along, s.view), ci = sqrt(max(1.0 - ti * ti, 0.0)), cr = sqrt(max(1.0 - tr * tr, 0.0)), cd = max(sqrt(clamp(0.5 + 0.5 * (ci * cr + ti * tr), 0.0, 1.0)), 0.05);
  vec3 lp = l - s.along * ti, vp = s.view - s.along * tr; float cp = clamp(dot(lp, vp) / sqrt(dot(lp, lp) * dot(vp, vp) + 1e-6), -1.0, 1.0), half_ = sqrt(clamp(0.5 + 0.5 * cp, 0.0, 1.0));
  float b = square(s.rough), sum = ti + tr; const float TILT = 0.035; vec3 c = clamp(s.color, 0.002, 0.98);
  float r = bell(sum + 2.0 * TILT, b) * 0.25 * half_ * glance(cd);
  float a = 1.0 / (1.19 / cd + 0.36 * cd), h = clamp((1.0 + a * (0.6 - 0.8 * cp)) * half_, -1.0, 1.0), in_ = 1.0 - glance(cd * sqrt(max(1.0 - h * h, 0.0)));
  vec3 tt = bell(sum - TILT, 0.5 * b) * in_ * in_ * pow(c, vec3(sqrt(max(1.0 - h * h * a * a, 0.0)) * 0.5 / cd)) * exp(-3.65 * cp - 3.98);
  float back = glance(cd * 0.5); vec3 trt = bell(sum - 4.0 * TILT, 2.0 * b) * square(1.0 - back) * back * pow(c, vec3(0.8 / cd)) * exp(17.0 * cp - 16.78);
  // Light that has gone from hair to hair comes from all sides, the more coloured the more of them it met.
  vec3 many = sqrt(c) * c * (max(dot(s.n, l), 0.0) + 1.0) / (4.0 * PI) * (0.35 + 0.65 * ci);
  return (r * s.spec * 2.0 + tt + trt) * max(ci, 0.0) + many;
}
// As drawn: lit or not, with one narrow edge between.
float drawnTone(float nl) { return smoothstep(-0.02, 0.12, nl); }
vec3 lit(Surface s, vec3 l, float size) {
  float nl = dot(s.n, l), nv = max(dot(s.n, s.view), 1e-3);
  if (s.kind == 1) return fibre(s, l);
  // Figures made of points: matt, and light goes a little way round them.
  if (s.kind == 5) return s.color * clamp((nl + 0.3) / 1.3, 0.0, 1.0) / PI;
  if (s.kind == 4) return s.color * drawnTone(nl) / PI + s.color * 0.35 * pow(1.0 - nv, 4.0) * smoothstep(-0.2, 0.6, nl);
  float soft = s.kind == 2 ? 0.35 : 0.0;
  vec3 through = vec3(0.0);
  // Skin and silk let a little of the light round the edge and through.
  if (soft > 0.0) through = s.color * s.color * vec3(1.0, 0.62, 0.42) * max(0.0, (nl + soft) / square(1.0 + soft) - max(nl, 0.0)) / PI;
  if (nl <= 0.0) return through;
  vec3 h = normalize(l + s.view); float nh = max(dot(s.n, h), 0.0), vh = max(dot(s.view, h), 0.0), a = max(s.rough * s.rough, 0.003), wide = min(1.0, a + size * 0.5);
  vec3 f0 = f0of(s), f = schlick(f0, vh); float d = ggx(nh, wide) * square(a / wide) + 0.0;
  vec2 ab = split(s.rough, nv); float once = ab.x + ab.y; vec3 more = 1.0 + f0 * (1.0 / max(once, 0.2) - 1.0);
  vec3 spec = d * smith(nv, nl, a) * f * more, diff = s.color * (1.0 - s.metal) * (1.0 - f) / PI;
  vec3 fuzz = mix(vec3(1.0), s.color, 0.5) * s.sheen * 0.25 * pow(1.0 - vh, 3.0) / PI;
  return (diff + spec + fuzz) * nl + through;
}`;

// Shadows of the great light in three maps, each softer the farther what
// casts them is, and of the nearest lamps in one sheet.
export const SHADE = `
uniform sampler2DArray keyMap; uniform highp sampler2DArrayShadow keyTest; uniform highp sampler2DArray lampTable;  // keyMap: the three maps of the great light, in a fourth layer those of four lamps, and in a fifth the outlines of figures, eight to a row; lampTable: distances by directions of each lamp that stays, as render.lampshades gives them; keyTest: keyMap again, asked at each point whether it is open, between four of its cells
const vec2 DISC[16] = vec2[](vec2(-0.94, -0.40), vec2(0.95, -0.77), vec2(-0.09, -0.93), vec2(0.34, 0.29), vec2(-0.92, 0.46), vec2(-0.82, -0.88), vec2(-0.38, 0.28), vec2(0.97, 0.76), vec2(0.44, -0.98), vec2(0.54, -0.47), vec2(-0.26, -0.42), vec2(0.79, 0.19), vec2(-0.24, 1.0), vec2(-0.81, 0.91), vec2(0.20, 0.79), vec2(0.14, -0.14));
float keyIn(int k, vec3 p, float spin, float soft) {
  vec3 q = (shade[k] * vec4(p, 1.0)).xyz * 0.5 + 0.5;
  float half_ = wide[k], deep = 2.0 * 900.0, texel = 1.0 / 2048.0, ref = q.z, bias = 0.00004 + texel * half_ * 1.2 / deep;
  mat2 turn = mat2(cos(spin), sin(spin), -sin(spin), cos(spin));
  float reach = clamp(soft * 26.0 / half_, texel * 2.0, 0.05), sum = 0.0, n = 0.0;
  for (int i = 0; i < 8; ++i) { float d = texture(keyMap, vec3(q.xy + turn * DISC[i * 2] * reach, k)).r; if (d < ref - bias) sum += d, n += 1.0; }
  if (n < 0.5) return 1.0;
  float gap = (ref - sum / n) * deep, r = clamp(gap * soft / (2.0 * half_), texel * 1.1, reach), open = 0.0;
  for (int i = 0; i < 24; ++i) { float w = sqrt((float(i) + fract(spin * 5.37)) / 24.0), a = float(i) * 2.399963; open += texture(keyTest, vec4(q.xy + turn * vec2(cos(a), sin(a)) * w * r, k, ref - bias * (1.0 + r * 900.0))); }
  return open / 24.0;
}
float keyAt(vec3 p, vec3 n, float spin) {
  for (int k = 0; k < 3; ++k) {
    vec3 at = p + n * (wide[k] * 2.0 / 2048.0 * 1.6 + 0.004), q = abs((shade[k] * vec4(at, 1.0)).xyz);
    float edge = max(q.x, q.y); if (edge > 0.96 || q.z > 1.0) continue;
    float a = keyIn(k, at, spin, keyWay.w);
    if (k < 2 && edge > 0.86) { vec3 to = p + n * (wide[k + 1] * 2.0 / 2048.0 * 1.6 + 0.004); a = mix(a, keyIn(k + 1, to, spin, keyWay.w), (edge - 0.86) * 10.0); }
    return a;
  }
  return 1.0;
}
float keyFast(vec3 p) { for (int k = 1; k < 3; ++k) { vec3 q = (shade[k] * vec4(p, 1.0)).xyz; if (max(abs(q.x), abs(q.y)) < 0.98) { q = q * 0.5 + 0.5; return step(q.z - 0.0006, texture(keyMap, vec3(q.xy, k)).r); } } return 1.0; }
float tableAt(int i, vec3 p, vec3 n_) {
  vec3 o = p - lampAt[i].xyz; o += n_ * vec3(0.03 + 0.0065 * length(o.xz), 0.03, 0.03 + 0.0065 * length(o.xz)); ivec3 n = textureSize(lampTable, 0); float away = length(o.xz); int along = int(away / lampAt[i].w * float(n.x)), k = int(lampFace[i].z) - 1;
  if (along >= n.x) return 1.0;
  float turn = atan(o.z, o.x + (away < 1e-6 ? 1e-6 : 0.0)) * float(n.y) / (2.0 * PI) + float(n.y) - 0.5, way = floor(turn), soft = 0.02 + 0.004 * away;
  ivec3 ka = ivec3(along, int(way) % n.y, k), kb = ivec3(along, (int(way) + 1) % n.y, k); vec2 ca = texelFetch(lampTable, ka, 0).rg, cb = texelFetch(lampTable, kb, 0).rg; bool more = along < n.x - 1;
  float a = more && away > ca.y + 0.01 ? texelFetch(lampTable, ka + ivec3(1, 0, 0), 0).r : ca.x, b = more && away > cb.y + 0.01 ? texelFetch(lampTable, kb + ivec3(1, 0, 0), 0).r : cb.x;
  return mix(smoothstep(-soft, 0.0, o.y - a * away), smoothstep(-soft, 0.0, o.y - b * away), turn - way);
}
float lampShadeAt(int i, vec3 p, vec3 n, float spin) {
  if (lampFace[i].z > 0.0) return tableAt(i, p, n);
  if (i > 3) return 1.0;
  vec4 c = lampShade[i] * vec4(p + n * 0.03, 1.0); if (c.w < 0.05) return 1.0;
  vec3 q = c.xyz / c.w; if (max(abs(q.x), abs(q.y)) > 0.98) return 1.0; q = q * 0.5 + 0.5;
  vec2 tile = vec2(i & 1, i >> 1) * 0.5; float open = 0.0; mat2 turn = mat2(cos(spin), sin(spin), -sin(spin), cos(spin));
  for (int k = 0; k < 8; ++k) { vec2 u = clamp(q.xy + turn * DISC[k * 2] * 0.0035, 0.002, 0.998) * 0.5 + tile; open += step(q.z - 0.0009 / c.w, texture(keyMap, vec3(u, 3.0)).r); }
  return open / 8.0;
}`;

// Light from all round: a picture of the place in high range, softened for
// each roughness, and how much of it reaches in from each side.
export const ROUND = `
uniform samplerCube round_, soft_; uniform sampler3D vis0, vis1;
vec3 cellOf(vec3 p) { vec3 q = (p - room0.xyz) / room1.xyz; return vec3(q.x, q.z, q.y); }
float beyond(vec3 q) { vec3 d = max(abs(q - 0.5) - 0.485, 0.0); return smoothstep(0.0, 0.015, max(d.x, max(d.y, d.z))); }
float openTo(vec3 p, vec3 n) {
  vec3 q = cellOf(p + n * 1.1), a = texture(vis0, q).rgb, b = texture(vis1, q).rgb, s = n * n;
  float got = dot(s, vec3(n.x > 0.0 ? a.x : a.y, n.y > 0.0 ? a.z : b.x, n.z > 0.0 ? b.y : b.z));
  return mix(clamp(got * 1.6, 0.0, 1.0), 0.7, beyond(q));
}
float openAir(vec3 p) { vec3 q = cellOf(p); return mix(textureLod(vis0, q, 1.0).z, 0.8, beyond(q)); }
vec3 roundOn(vec3 p, vec3 n) { return textureLod(soft_, n, 0.0).rgb * mix(0.66, 1.0, openTo(p, n)); }
vec3 mirrored(vec3 r, float rough) { return textureLod(round_, r, rough * (1.7 - 0.7 * rough) * 5.0).rgb; }
`;

// The air: haze that thins with height, lit by the great light where it gets
// in and by the lamps.
export const AIR = `
float haze(vec3 a, vec3 b) { float h = air.y, m = exp(-max(min(a.y, b.y) - air.z, -200.0) / h), dy = abs(b.y - a.y), len = distance(a, b); return air.x * len * m * (dy > 0.01 ? h / dy * (1.0 - exp(-dy / h)) : 1.0); }
vec4 plainAir(vec3 p) { float gone = exp(-haze(eye.xyz, p)); return vec4(airColor.rgb * (1.0 - gone) * mix(0.35, 1.0, openAir(mix(eye.xyz, p, 0.6))), gone); }
`;

// What flat figures keep from a light. Seen from there each stands as a card
// with the outline it has in the picture now, however thin it is, and is as
// deep as its girth for a light from above. Toward the ground the card turns
// back to how it stands in the picture, so that a shadow starts at the very
// feet that are seen. No figure shades itself.
const FOLK = `
layout(std140) uniform Folk { vec4 folkAt[32], folkHow[32]; uvec4 folkBy[6], folkAll; };
// folkAt: foot, half width; folkHow: height, how much of it is below the foot, girth; folkBy: bits for each lamp of who stands in its reach; folkAll: bits of all, how many
int folkSelf = -1;
float folkOn(uint some, vec3 p, vec3 light, bool great, float size, float spin) {
  if (some == 0u) return 1.0;
  float open = 1.0, len = great ? 1.0 : distance(light, p); vec3 to = great ? light : light - p; mat2 turn = mat2(cos(spin), sin(spin), -sin(spin), cos(spin));
  for (int i = 0; i < int(folkAll.y); ++i) {
    if ((some >> uint(i) & 1u) == 0u || i == folkSelf) continue;
    vec3 foot = folkAt[i].xyz; vec4 how_ = folkHow[i]; float half_ = folkAt[i].w, shut = 0.0;
    vec2 w = great ? light.xz : light.xz - foot.xz; float d = length(w);
    if (d > 1e-3) {
      w /= d; vec2 right = vec2(view[0][0], view[2][0]), side = vec2(w.y, -w.x); if (dot(side, right) < 0.0) side = -side;
      float ahead = dot(foot.xz - p.xz, w), run = max(dot(to.xz, w), 1e-5), t = ahead / run, slim = 1.0; vec2 u;
      bool by = ahead + half_ > 0.0 && abs(dot(p.xz + to.xz * t - foot.xz, side)) < half_ + 0.5;
      for (int k = 0; by && k < 8; ++k) { vec3 h = p + to * t; float up = smoothstep(0.0, 0.4 * how_.x, h.y - foot.y); slim = mix(max(dot(side, right), 0.35), 1.0, up); u = vec2(dot(h.xz - foot.xz, side) / slim, h.y - foot.y + how_.y); if (k < 7) t = mix(t, (ahead + clamp(u.x, -half_, half_) * dot(right, w) * (1.0 - up)) / run, 0.5); }  // by halves, or it swings about
      if (by && t > 0.0 && (great || t < 0.999)) {
        float r = clamp(size * len * t / (great ? 1.0 : 1.0 - t), 0.004, 0.35);
        if (abs(u.x) < half_ + r / slim && u.y > -r && u.y < how_.x + r) for (int k = 0; k < 8; ++k) {
          vec2 c = (u + turn * DISC[k * 2] * r / vec2(slim, 1.0)) / vec2(2.0 * half_, how_.x) + vec2(0.5, 0.0); if (min(c.x, c.y) <= 0.0 || max(c.x, c.y) >= 1.0) continue;
          shut += texture(keyMap, vec3((vec2(i & 7, i >> 3) + c) * 0.125, 4.0)).r < 0.5 ? 0.125 : 0.0;
        }
      }
    }
    float t = (foot.y + 0.62 * (how_.x - how_.y) - p.y) / max(to.y, 1e-5);
    if (t > 0.0 && (great || t < 0.999)) { float r = clamp(size * len * t / (great ? 1.0 : 1.0 - t), 0.004, 0.35); shut = max(shut, 1.0 - smoothstep(max(how_.z - r, 0.0), how_.z + r, length(p.xz + to.xz * t - foot.xz))); }
    open *= 1.0 - shut; if (open < 0.01) return 0.0;
  }
  return open;
}`;
export const LAMPS = `${FOLK}
vec3 lampsOn(Surface s, float spin) {
  vec3 sum = vec3(0.0);
  for (int i = 0; i < int(misc.x); ++i) {
    vec3 to = lampAt[i].xyz - s.at; float d2 = dot(to, to), r = lampAt[i].w; if (d2 > r * r) continue;
    float d = sqrt(d2), size = lampFace[i].w; vec3 l = to / d; float fade = 1.0 - square(d2 / (r * r)); if (lampFace[i].y > 0.0) { fade *= sqrt(beam(-dot(l, lampWay[i].xyz), lampFace[i].x, lampFace[i].y)); if (fade < 0.004) continue; }
    vec3 got = lit(s, l, size / max(d, size)); if (max(got.r, max(got.g, got.b)) <= 0.0) continue;
    sum += got * lampColor[i].rgb * PI * fade * fade / (d2 + size * size) * lampShadeAt(i, s.at, s.n, spin) * folkOn(folkBy[i >> 2][i & 3], s.at, lampAt[i].xyz, false, size, spin);
  }
  return sum;
}`;

// Along a ray through what is in the picture; where it meets something: u, v, how sure.
export const TRACE = `
float farOf(float d) { return proj[3][2] / (d * 2.0 - 1.0 + proj[2][2]); }
vec4 trace(vec3 p, vec3 way, float shift, int steps) {
  float away = distance(p, eye.xyz), len = min(away * 1.6 + 6.0, 220.0); vec4 a = viewProj * vec4(p, 1.0), b = viewProj * vec4(p + way * len, 1.0);
  if (b.w < 0.1) { float t = (a.w - 0.1) / (a.w - b.w); b = mix(a, b, t); }
  float before = 0.0; vec4 none = vec4(0.0);
  for (int i = 0; i < steps; ++i) {
    float t = (float(i) + 0.2 + shift) / float(steps); t *= t; vec4 c = mix(a, b, t); vec2 u = c.xy / c.w * 0.5 + 0.5; if (any(lessThan(u, vec2(0.0))) || any(greaterThan(u, vec2(1.0)))) return none;
    float s = farOf(textureLod(depth, u, 0.0).r), gap = c.w - s, thick = abs(mix(a, b, t).w - mix(a, b, before).w) * 1.5 + 0.02 * c.w + 0.05;
    if (gap > 0.0) { if (gap < thick) {
      float lo = before, hi = t; for (int k = 0; k < 5; ++k) { float m = 0.5 * (lo + hi); vec4 e = mix(a, b, m); if (e.w > farOf(textureLod(depth, e.xy / e.w * 0.5 + 0.5, 0.0).r)) hi = m; else lo = m; }
      vec4 e = mix(a, b, hi); u = e.xy / e.w * 0.5 + 0.5; vec2 rim = smoothstep(vec2(0.0), vec2(0.09), u) * smoothstep(vec2(0.0), vec2(0.09), 1.0 - u); return vec4(u, rim.x * rim.y * (1.0 - t * t * 0.6), 1.0); } }
    before = t;
  }
  return none;
}`;

export const QUAD = `#version 300 es
out vec2 uv; void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }`;
