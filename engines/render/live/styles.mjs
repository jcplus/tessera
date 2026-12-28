// Styles of the live renderer: what a scene with water may look like besides
// true to life. A style is nothing but numbers; every number at its plain
// value leaves the picture as the laws of light make it.
import { HEAD, FRAME } from "./laws.mjs";

// Colours first, then numbers: name and plain value.
const COLORS = {
  waterTint: "#12676b", flatTint: "#087fae", rippleTint: "#ffffff", lineTint: "#7fb0c9", netTint: "#b1f2e4", netCore: "#ffffff", underTint: "#0b3f8f", crustTint: "#6b6f6a",
  glintTint: "#ffffff", foamTint: "#edfffd", sprayTint: "#ffffff", glowTint: "#ff7a2a", coatTint: "#7fae3c", skyTop: "#2a78c2", skyLow: "#bcd6dc", cloudTint: "#ffffff",
  discTint: "#fff4d6", discLow: "#fff4d6", ridgeTint: "#5f7f92", ridgeCap: "#dfe9ee", moteTint: "#ffffff", inkTint: "#10203a",
};
const NUMBERS = {
  water: 0,         // 0: water by the laws alone, 1: with the colour and the numbers below
  clear: 1, absorb: 1, bands: 0, bend: 1, chop: 1, flow: 1,                                   // how much of the bed shows, how fast it fades, steps of the fade, how far waves bend it, fine waves, speed
  ripple: 0, rippleEdge: 0.4, rippleGlow: 0, rippleGrain: 0, rippleReach: 0,                  // steep waves painted in one colour
  lines: 0, lineStep: 0.05, lineTaper: 0, lineEdge: 0,                                        // lines at equal steps of height
  net: 0, netSharp: 24, netGlow: 0.36, netSpread: 6, netScale: 2.86, netJitter: 0.382, netWarp: 1, netRough: 0, netTurn: 0, netBase: 0.32, netPatches: 0.9, netFine: 0,  // the net of light: moving cells, brightest where two meet
  netLift: 0, netCut: 0, netUnder: 0, underDepth: 0.1, netWalls: 0,                           // 0 lies on the bed, 1 on the surface; a hard edge; a second net below; walls that hang down from it
  crust: 0, crustScale: 2, crustRough: 0.5, crustStretch: 0, crustPieces: 0, crustSheen: 0, crustSplit: 1, plates: 0,  // what floats on it
  mirror: 1, glints: 1, foam: 1, foamCut: 0, foamGlow: 0, shore: 0, shorePatches: 0, shoreWaves: 0,
  sprayFlat: 0, spraySize: 1, sprayGlow: 0, sprayCount: 1, sprayCool: 0,
  flatLight: 0, coat: 0, landGrid: 0, glow: 0,                                                // of what stands about: one light and one dark tone, a dusting, glowing lines, light from the water
  sky: 0, clouds: 0.75, cloudCut: 0, puffs: 0, stars: 0, disc: 0, discGlow: 0, discBands: 0, ridge: 0.3, ridgePeak: 0, ridgeHaze: 0.7, ridgeSnow: 0.4,
  motes: 0, moteSize: 1, moteRise: 0, moteGlow: 0,
  exposure: 0,      // 0: as the eye settles
  pixel: 1, palette: 0, dither: 0, outline: 0, paper: 0, halo: 0, filmic: 1, star: 0,         // star: how the sun spreads in the lens
  grain: 1, soak: 1, sparkle: 1,                                                              // of snow: its crystals, the light that goes through it, its glints
};
export const PLAIN = { ...COLORS, ...NUMBERS };
const colors = Object.keys(COLORS), numbers = Object.keys(NUMBERS), rest = numbers.slice(colors.length);
export const STYLE_SIZE = Math.ceil((colors.length * 4 + rest.length) / 4) * 4;
const light = c => typeof c !== "string" ? c : [1, 3, 5].map(i => { const v = parseInt(c.slice(i, i + 2), 16) / 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; });
export function styleOf(given = {}) {
  for (const k in given) if (!(k in PLAIN)) throw new Error("style: no such thing as " + k);
  const s = { ...PLAIN, ...given }, d = new Float32Array(STYLE_SIZE);
  for (const k of numbers) if (!Number.isFinite(s[k])) throw new Error("style: " + k + " is not a number");
  for (const k of colors) if (!(Array.isArray(s[k]) || /^#[0-9a-f]{6}$/i.test(s[k]))) throw new Error("style: " + k + " is not a colour");
  colors.forEach((k, i) => (d.set(light(s[k]), i * 4), d[i * 4 + 3] = s[numbers[i]]));
  rest.forEach((k, i) => d[colors.length * 4 + i] = s[k]);
  return { values: s, data: d };
}
export const STYLE = `
layout(std140) uniform Style {
${colors.map((k, i) => `  vec3 ${k}; float ${numbers[i]};`).join("\n")}
  float ${rest.join(", ")};
} style;
`;

// Ready ones. A flat one shows its colours as they are picked, under a great
// light of about [3, 3, 3].
const DRAWN = { water: 1, sky: 1, flatLight: 1, filmic: 0, exposure: 1, foamCut: 1, sprayFlat: 1, cloudCut: 1, ripple: 1, rippleEdge: 0.03, chop: 0, mirror: 0, shoreWaves: 1, shore: 0.05, coat: 1 };
export const LOOKS = {
  plain: {},
  clear: { water: 1, net: 1 },
  cel: { ...DRAWN, clear: 0, glints: 0, ridgeHaze: 0.35, flatTint: "#1467d8", netLift: 1, netCut: 1, net: 3.2, netSharp: 25, netGlow: 0, netBase: 0, netPatches: 1.15, netScale: 1.55, netWarp: 3.4, netJitter: 0.44, netTint: "#f6fcff",
    netUnder: 1, underDepth: 0.16, underTint: "#0d4fb8", foamTint: "#f6fcff", rippleTint: "#f6fcff", spraySize: 3.4, coatTint: "#69c23f", skyTop: "#1f86ee", skyLow: "#b9ecff", clouds: 0, puffs: 1, ridge: 0.26, ridgeTint: "#5fbf8f", ridgeCap: "#5fbf8f", ridgeSnow: 0, sprayCount: 0.12, rippleReach: -0.6 },
  woodblock: { ...DRAWN, glints: 0, ridgeHaze: 0.8, outline: 1, inkTint: "#14233f", paper: 1, lines: 1, lineTint: "#6f9fc0", lineTaper: 1, lineEdge: 1, bands: 0.24, absorb: 2.6, waterTint: "#12386e", bend: 0, foamTint: "#f7edd3", rippleTint: "#f7edd3", sprayTint: "#f7edd3", spraySize: 1.6, shore: 0.06,
    coat: 0.9, coatTint: "#8a9c63", skyTop: "#4d86a8", skyLow: "#f6e3bb", clouds: 0.85, cloudTint: "#fbeed2", disc: 0.086, discTint: "#dc4a30", discLow: "#e2694a", ridge: 0.85, ridgePeak: 1, ridgeTint: "#4a6d8c", ridgeCap: "#f8efdb", ridgeSnow: 0.55, sprayCount: 0.4, rippleReach: -0.6 },
  pixel: { ...DRAWN, ridgeHaze: 0.12, pixel: 5, palette: 1, dither: 0.2, outline: 0.5, inkTint: "#0f1230", glints: 0.6, waterTint: "#3aa4f2", absorb: 3.4, netLift: 1, netCut: 1, netSharp: 13, net: 1.9, netGlow: 0, netWarp: 2, netScale: 1.7, netTint: "#dff6ff", spraySize: 4, coatTint: "#62a83f",
    skyTop: "#2f86d6", skyLow: "#9adcf8", clouds: 0, puffs: 1, ridgeTint: "#4fa65a", ridgeCap: "#62a83f", ridgeSnow: 0, sprayCount: 0.16, rippleReach: -0.4 },
  seaglow: { water: 1, sky: 1, exposure: 1, netTint: "#6fc4ff", skyTop: "#030817", skyLow: "#12304e", clouds: 0.12, cloudTint: "#5f86b8", stars: 0.9, disc: 0.05, discTint: "#eaf4ff", discLow: "#c4dcf5", discGlow: 2.2, ridge: 0.4, ridgeTint: "#071425", ridgeCap: "#071425", waterTint: "#031a30", absorb: 1.4, net: 0.4, glints: 0.7, glintTint: "#a9d4ff",
    ripple: 0.25, rippleTint: "#1fa2ff", rippleEdge: 0.5, rippleGlow: 3.4, rippleGrain: 0.85, rippleReach: 0.7, foamTint: "#2f9bff", foam: 1.8, foamGlow: 1.6, shore: 0.05, shoreWaves: 0.35, shorePatches: 1, sprayFlat: 0.8, sprayTint: "#35a4ff", sprayGlow: 3, spraySize: 0.85, sprayCool: 1, glow: 1.1, glowTint: "#2d8cff", motes: 0.1, moteTint: "#8fdcff", moteGlow: 3, moteSize: 1.2, halo: 1.1 },
  synthwave: { water: 1, sky: 1, exposure: 1, filmic: 0.25, clear: 0, glints: 0, ridgeHaze: 0.1, flatTint: "#0a0322", netLift: 1, netTint: "#ff1fc0", netCore: "#ffd6f7", net: 1.7, netSharp: 44, netGlow: 0.34, netSpread: 9, netScale: 2.9, netJitter: 0, netWarp: 0, netBase: 1.1, netPatches: 0.3, netTurn: -21, skyTop: "#080220", skyLow: "#8f1f86", clouds: 0, stars: 0.6,
    disc: 0.17, discTint: "#ffd83d", discLow: "#ff1f7a", discGlow: 0.25, discBands: 1, ridge: 0.24, ridgeTint: "#12062e", ridgeCap: "#7a2bd0", ridgeSnow: 0.3, landGrid: 1, glow: 1.3, glowTint: "#ff2bc8", mirror: 1.2, chop: 0, ripple: 0.5, rippleTint: "#19e8ff", rippleGlow: 1.2, rippleEdge: 0.02, rippleReach: 0.2, foamTint: "#19e8ff", foamGlow: 1, foamCut: 1, sprayFlat: 1, sprayTint: "#5ff2ff", sprayGlow: 2.4, spraySize: 1.2, sprayCool: 1, halo: 0.8 },
  lava: { water: 1, sky: 1, exposure: 1, clear: 0, chop: 0, glints: 0, ridgeHaze: 0.45, flatTint: "#3a0c03", flow: 0.3, netLift: 1, netTint: "#ff3603", netCore: "#ffc24e", net: 1.45, netSharp: 30, netGlow: 0.16, netSpread: 4.2, netScale: 1.6, netWarp: 2.6, netBase: 0, netPatches: 2.3, netFine: 0.75, netRough: 0.8, crust: 1, crustTint: "#3b3330", crustScale: 2.9, crustRough: 2, crustSheen: 1.6, plates: 0.6,
    skyTop: "#0e0404", skyLow: "#8f2a0e", clouds: 0.8, cloudTint: "#5c2f28", ridge: 0.95, ridgePeak: 1, ridgeTint: "#1b0a09", ridgeSnow: 0, glow: 2.6, glowTint: "#ff5210", mirror: 0, ripple: 0.8, rippleTint: "#ff8a1f", rippleGlow: 1.2, rippleEdge: 0.5, foamTint: "#ffb03a", foamGlow: 1.6, sprayFlat: 1, sprayTint: "#ff8a24", sprayGlow: 3.4, spraySize: 1.2, sprayCool: 1, motes: 0.7, moteTint: "#ff7a22", moteRise: 0.8, moteGlow: 4, moteSize: 1.4, halo: 0.8 },
  ice: { water: 1, sky: 1, exposure: 1, filmic: 0.55, ridgeHaze: 0.35, flow: 0, chop: 0.1, bend: 0.4, waterTint: "#04202c", absorb: 2.8, netLift: 1, netTint: "#e8f8ff", net: 1.15, netSharp: 120, netGlow: 0, netScale: 1.25, netJitter: 0.5, netWarp: 0.25, netBase: 0.35, netWalls: 1, netFine: 0.6, netRough: 0.45, underDepth: 0.42, underTint: "#c9ecf5", plates: 0.8, crustSplit: 0, crust: 0.24, crustTint: "#ffffff", crustScale: 2.2, crustRough: 1, crustStretch: 0.4,
    coat: 1, coatTint: "#f4faff", skyTop: "#1c62ab", skyLow: "#bcdcf0", clouds: 0.4, ridge: 0.75, ridgeTint: "#4f789c", ridgeCap: "#ffffff", ridgeSnow: 1, motes: 0.9, moteRise: -0.35, moteSize: 1.6, mirror: 0.55 },
  swamp: { water: 1, sky: 1, exposure: 1, ridgeHaze: 0.75, waterTint: "#12160a", absorb: 4.8, flow: 0.35, net: 0.06, chop: 0.5, glints: 0.3, crust: 0.42, crustTint: "#76902a", crustScale: 2.4, crustRough: 0.8, crustPieces: 1, coat: 0.85, coatTint: "#4d6a26", skyTop: "#28443c", skyLow: "#cfcf9f", clouds: 0.4, ridge: 0.45, ridgeTint: "#3f5a40", ridgeCap: "#3f5a40", mirror: 1.15, foamTint: "#c3cc8a", sprayFlat: 0.4, sprayTint: "#9fae5c", motes: 0.3, moteTint: "#f4ff8a", moteGlow: 3.5, moteSize: 1.4, halo: 0.5 },
};

// The sky of a style, as light that comes from the way d. Its disc stands where
// the great light comes from, and the tall peak a little beside it.
export const SKY = `
float skyHeap(vec2 p) { float sum = 0.0, w = 0.5; for (int i = 0; i < 5; ++i) { sum += w * lump(p); p = p * 2.07 + vec2(3.7, 1.9); w *= 0.5; } return sum; }
vec3 starsOf(float turn, float rise) {
  vec3 c = vec3(0.0);
  for (int i = 0; i < 2; ++i) {
    vec2 p = vec2(turn * cos(rise), rise) * (i == 0 ? 34.0 : 71.0); ivec2 k = ivec2(floor(p)) + i * 31; vec2 at = 0.5 + 0.34 * (vec2(hash21(k + 7), hash21(k + 13)) * 2.0 - 1.0); float d = length(fract(p) - at);
    c += mix(vec3(0.72, 0.84, 1.0), vec3(1.0, 0.9, 0.76), hash21(k + 3)) * smoothstep(i == 0 ? 0.9 : 0.8, 1.0, hash21(k)) * (3.2 * exp(-d * d * 340.0) + 0.07 * exp(-d * 13.0));
  }
  float lane = rise - 0.36 - 0.55 * turn; return c + vec3(0.10, 0.15, 0.30) * exp(-lane * lane * 22.0) * smoothstep(0.34, 0.8, skyHeap(vec2(turn, rise) * 5.0 + 3.0));
}
// Height of the land on the horizon, radians; taken on a round, so that it has no seam.
float skyline(float turn) {
  vec2 p = vec2(cos(turn), sin(turn)); float folds = 1.0 - abs(2.0 * lump(p * 6.7 + 4.0) - 1.0), hills = 0.72 * pow(smoothstep(0.1, 0.95, lump(p * 2.6 + 9.0)), 1.4) + 0.24 * folds + 0.07 * lump(p * 24.0) + 0.03 * lump(p * 63.0);
  float side = abs(atan(sin(turn - 0.26), cos(turn - 0.26))), cone = min(0.95, pow(max(0.0, 1.0 - side / 0.66), 1.8) * 1.07) + 0.008 * lump(vec2(turn * 70.0, 2.0));
  return style.ridge * mix(0.03 + 0.2 * hills, max(0.2 * cone, 0.03 * hills), style.ridgePeak);
}
vec4 ridgeOf(float turn, float rise, float haze_) {
  float top = skyline(turn), slope = skyline(turn + 0.012) - top, folds = lump(vec2(turn * 34.0 + rise * 60.0, rise * 30.0)) - 0.5, lit_ = mix(0.74, 1.14, smoothstep(-0.35, 0.35, slope * 90.0 + 1.4 * folds));
  float streak = 0.55 * lump(vec2(turn * 38.0, rise * 7.0)) + 0.3 * lump(vec2(turn * 110.0, rise * 16.0)), reach = rise / max(0.001, style.ridge * 0.2) - (1.0 - style.ridgeSnow) + 0.45 * (streak - 0.42) + 0.3 * smoothstep(0.9, 1.0, style.ridgeSnow);
  vec3 land = mix(style.ridgeTint * lit_, mix(mix(style.ridgeTint, style.ridgeCap, 0.72), style.ridgeCap, max(style.ridgePeak, smoothstep(0.70, 1.12, lit_))), smoothstep(0.0, 0.03, reach) * step(0.001, style.ridgeSnow));
  return vec4(mix(land, style.skyLow, haze_), smoothstep(0.0, 0.0013, top - rise));
}
// Rounds that overlap along the horizon: how much they cover, and their lit part.
vec2 bankOf(float turn, float rise) {
  const float COUNT = 17.0; float wide_ = 2.0 * PI / COUNT, edge = mix(0.05, 0.0025, style.cloudCut); vec2 bank = vec2(0.0);
  for (int i = -1; i <= 1; ++i) {
    float n = floor(turn / wide_) + float(i), mid = (n + 0.5) * wide_; int id = int(mod(n, COUNT)); float big = hash21(ivec2(id, 5)); big *= big;
    for (int j = 0; j < 7; ++j) {
      float a = hash21(ivec2(id, j + 11)), b = hash21(ivec2(id, j + 23)), along = (float(j) - 3.0) / 3.0, r = (0.035 + 0.065 * a * (1.0 - 0.5 * along * along)) * (0.3 + 0.85 * big);
      vec2 d = vec2(turn, rise) - vec2(mid + along * wide_ * 0.62 + 0.03 * (a - 0.5), (0.06 + 0.19 * b * (1.0 - along * along)) * big);
      bank = max(bank, vec2(smoothstep(r, r - edge, length(d)), smoothstep(r, r - edge, length(d - vec2(-0.010, 0.013)))));
    }
  }
  return bank;
}
vec3 skyOf(vec3 d) {
  float turn = atan(d.x * keyWay.z - d.z * keyWay.x, dot(d.xz, keyWay.xz)), rise = asin(clamp(d.y, -1.0, 1.0)), toward = max(0.0, dot(d, keyWay.xyz)); if (dot(keyWay.xz, keyWay.xz) < 1e-6) turn = atan(d.x, -d.z);
  vec3 c = mix(style.skyLow, style.skyTop, 1.0 - exp(-3.4 * max(0.0, d.y)));
  if (style.stars > 0.0) c += style.stars * starsOf(turn, rise) * smoothstep(-0.01, 0.12, rise);
  c += keyColor.rgb / PI * (0.16 * pow(toward, 7.0) + 0.9 * pow(toward, 90.0) + (style.disc > 0.0 ? 0.0 : 14.0 * pow(toward, 1400.0))) * (1.0 - style.flatLight);
  if (style.disc > 0.0) {
    vec2 from = vec2(turn * cos(rise), rise - max(asin(clamp(keyWay.y, -1.0, 1.0)), 0.105)) / style.disc; float r = length(from);
    vec3 face = mix(style.discLow, style.discTint, smoothstep(-0.35, 0.9, from.y)) * (1.0 + style.discGlow); float stripe = step(fract(from.y * 5.5), 0.1 + 0.62 * smoothstep(0.25, -0.95, from.y)) * step(from.y, 0.3);
    c += style.discTint * style.discGlow * (0.34 * exp(-1.7 * max(0.0, r - 1.0)) + 0.05 * exp(-0.4 * max(0.0, r - 1.0))); c = mix(c, face, smoothstep(1.0, 1.0 - 0.0022 / style.disc, r) * (1.0 - stripe * style.discBands));
  }
  float cut = style.cloudCut, puff = skyHeap(d.xz / (max(0.0, d.y) + 0.16) * 1.25), cover = smoothstep(mix(0.43, 0.565, cut), mix(0.72, 0.575, cut), puff) * style.clouds * smoothstep(0.02, mix(0.2, 0.04, cut), d.y);
  c = mix(c, style.cloudTint * mix(style.skyLow * mix(0.85, 1.55, smoothstep(0.5, 0.85, puff)), mix(vec3(0.86), vec3(1.0), step(0.62, puff)), cut), cover);
  if (style.puffs > 0.0) { vec2 bank = bankOf(turn, rise); c = mix(c, style.cloudTint * mix(mix(style.skyLow, style.skyTop, 0.3), vec3(1.0), mix(0.35, 1.0, bank.y)), bank.x * style.puffs); }
  if (style.ridge > 0.0) {
    float low = exp(-max(0.0, rise) * 16.0);
    if (style.ridgePeak < 1.0) { vec4 back = ridgeOf(turn + 2.1, rise * 0.8, style.ridgeHaze * mix(0.55, 1.0, low)); c = mix(c, back.rgb, back.a * (1.0 - style.ridgePeak)); }
    vec4 front = ridgeOf(turn, rise, style.ridgeHaze * low); c = mix(c, front.rgb, front.a);
  }
  return mix(c, style.skyLow * 0.55, smoothstep(0.0, -0.25, d.y));
}`;
export const HEAVEN = `${HEAD}${FRAME}${STYLE}${SKY} uniform vec3 face, side, up_; in vec2 uv; out vec4 o;
void main() { o = vec4(skyOf(normalize(face + side * (uv.x * 2.0 - 1.0) + up_ * (uv.y * 2.0 - 1.0))), 1.0); }`;

// What a style lays on the ground and on what stands about.
export const DRESS = `
vec3 dressed(vec3 c, vec3 p, vec3 n, bool ground) {
  if (style.coat > 0.0) {
    float on = ground ? smoothstep(0.2, 0.3, n.y + 0.03 * sin(p.x * 3.1) * sin(p.z * 2.7)) : smoothstep(0.56, 0.62 + 0.12 * (1.0 - style.flatLight), n.y + 0.09 * sin(p.x * 5.0 + 3.0 * sin(p.z * 3.0)) * sin(p.z * 6.0));
    if (water1.y > 0.5) { vec2 s = stillAt(p.xz); if (s.y > 0.02) on *= smoothstep(0.10, 0.13, p.y - s.x / s.y + 0.03 * sin(p.x * 3.1) * sin(p.z * 2.7) + 0.012 * sin(p.x * 17.0) * sin(p.z * 13.0)); }
    c = mix(c, style.coatTint, style.coat * on);
  }
  return c;
}
vec3 shone(vec3 c, vec3 p, vec3 n, bool ground) {
  vec3 sum = vec3(0.0);
  if (style.glow > 0.0 && water1.y > 0.5) { vec2 s = stillAt(p.xz), t = s.y > 0.02 ? s : stillAt(p.xz + 1.5) + stillAt(p.xz - 1.5); if (t.y > 0.02) sum += (0.75 * c + 0.05) * style.glowTint * style.glow * exp(-2.1 * max(0.0, p.y - t.x / t.y)) * max(0.0, 0.62 - 0.52 * n.y); }
  if (ground && style.landGrid > 0.0) {
    float a = radians(style.netTurn); vec2 q = vec2(cos(a) * p.x - sin(a) * p.z, sin(a) * p.x + cos(a) * p.z) / 0.42, w = fwidth(q), l = smoothstep(0.5 - 1.4 * w - 0.012, vec2(0.5), abs(fract(q) - 0.5));
    sum += style.netTint * style.landGrid * max(l.x, l.y) * exp(-0.10 * distance(p.xz, eye.xz)) * smoothstep(1.2, 0.3, max(w.x, w.y)) * 2.2;
  }
  return sum;
}`;

// What a style paints on water: cells and the net of light between them, lines
// of height, sparks, and what floats.
export const PAINTS = `
vec2 hash2(vec2 p) { ivec2 c = ivec2(p); return vec2(hash21(c), hash21(c + ivec2(57, 113))); }
float net(vec2 p, float t) {
  vec2 g = floor(p), w = p - g, da = vec2(1.0), db = da; float a = 8.0, b = 8.0;
  for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { vec2 cell = vec2(i, j), d = cell + 0.5 + style.netJitter * sin(2.0 * PI * hash2(g + cell) + t * 0.63) - w; float l = dot(d, d); if (l < a) b = a, db = da, a = l, da = d; else if (l < b) b = l, db = d; }
  // Lines on the surface run to the far shore: they stay wider than a point of the picture. Taken from the two middles, their width is even where they fold.
  vec2 lean = da / sqrt(max(a, 1e-6)) - db / sqrt(max(b, 1e-6)); float point_ = abs(dot(lean, dFdx(p))) + abs(dot(lean, dFdy(p)));
  float h = sqrt(b) - sqrt(a), sharp_ = mix(style.netSharp, min(style.netSharp, 0.85 / max(0.0001, point_)), style.netLift); return exp(-sharp_ * h) + style.netGlow * exp(-style.netSpread * h);
}
// Turns, roughens and bends the ground of the cells, so that their edges curve.
vec2 meander(vec2 q, float t) {
  if (style.netTurn != 0.0) { float a = radians(style.netTurn); q = vec2(cos(a) * q.x - sin(a) * q.y, sin(a) * q.x + cos(a) * q.y); }
  if (style.netRough > 0.0) { vec2 seen = 1.0 - smoothstep(vec2(0.012, 0.0045), vec2(0.035, 0.013), vec2(length(fwidth(q)))); q += style.netRough * (0.055 * seen.x * (vec2(lump(q * 11.0), lump(q * 11.0 + 31.0)) - 0.5) + 0.03 * seen.y * (vec2(lump(q * 31.0 + 7.0), lump(q * 31.0 + 53.0)) - 0.5)); }
  return q + style.netWarp * (0.088 * (vec2(lump(3.7 * q - 0.2 * t), lump(4.1 * q + 0.11 * t)) - 0.5) + 0.037 * sin(q.yx * 8.0 + vec2(0.7, -0.54) * t) + 0.012 * sin(q.yx * 16.0 - 0.56 * t));
}
vec2 afloat(float t) { return vec2(0.052, -0.067) * t; }
float netOf(vec2 q, float t) {
  float line = net(q * style.netScale + afloat(t), t) * (style.netBase + style.netPatches * lump(q * 2.0 + 0.19 * t));
  if (style.netFine > 0.0) { vec2 f = q * style.netScale * 2.63 + afloat(t) + 4.7; line = max(line, style.netFine * (1.0 - smoothstep(0.10, 0.34, max(length(dFdx(f)), length(dFdy(f))))) * net(f, t) * 1.5 * smoothstep(0.42, 0.78, lump(q * 1.7 + 9.0))); }
  return line * style.net;
}
float cutAt(float v) { float s = max(0.002, 0.8 * fwidth(v)); return smoothstep(0.5 - s, 0.5 + s, v); }
// The cell a place belongs to, and how far it is from the line about it.
vec3 cellOn(vec2 p, float t) {
  vec2 g = floor(p), w = p - g, near_ = vec2(0.0); float a = 8.0, b = 8.0;
  for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { vec2 cell = vec2(i, j), d = cell + 0.5 + style.netJitter * sin(2.0 * PI * hash2(g + cell) + t * 0.63) - w; float l = dot(d, d); if (l < a) b = a, a = l, near_ = g + cell; else b = min(b, l); }
  return vec3(near_, sqrt(b) - sqrt(a));
}
// Stripes at equal steps of height; slow unevenness bends them where the water is calm. y: the part that faces the light.
vec2 stripes(vec2 x, float h, float t) {
  float v = (h * 1.6 + 0.30 * x.y + 0.05 * x.x + 0.42 * mix(1.0, 0.6, style.lineTaper) * lump(x * vec2(0.75, 1.5) + vec2(0.05, -0.08) * t) + 0.09 * lump(x * vec2(2.7, 5.1) - 0.11 * t)) / style.lineStep, w = fwidth(v);
  float thick = mix(0.36, -0.10 + 0.80 * lump(x * vec2(1.1, 2.9) + 3.0), style.lineTaper), side_ = (fract(v) - 0.5) * 2.0, line = 1.0 - smoothstep(thick, thick + 1.6 * w, abs(side_)), lip = thick - 0.30 * smoothstep(0.05, 0.5, thick);
  return mix(vec2(line, line * smoothstep(lip - 0.8 * w, lip + 0.8 * w, side_)), vec2(0.4, 0.12), smoothstep(0.45, 1.1, w));
}
// Points of light that blink each by itself; too small to be seen they come to their mean.
float sparks(vec2 x, float t) {
  float sum = 0.0;
  for (int i = 0; i < 3; ++i) { vec2 p = x * (i == 0 ? 21.0 : i == 1 ? 43.0 : 88.0) + float(i) * 7.0, k = hash2(floor(p)); float d = length(fract(p) - 0.5 - 0.64 * (k - 0.5)), blink = 0.35 + 0.65 * square(0.5 + 0.5 * sin(t * (1.5 + 3.0 * k.x) + 40.0 * k.y)), s = max(0.16, 1.1 * fwidth(p.x) + 0.6 * fwidth(p.y)); sum += blink * step(0.45, k.y) * mix(3.4 * exp(-d * d / (s * s * 0.4)), 0.42, smoothstep(0.5, 1.4, s)); }
  return sum;
}
float billow(vec2 p) { return 0.5 * lump(p) + 0.27 * lump(p * 2.1 + 5.0) + 0.15 * lump(p * 4.4 + 9.0) + 0.08 * lump(p * 9.1 + 2.0); }
// What floats, lit; a: how much of the water it hides; up: the way it faces.
vec4 crustOn(vec2 x, vec2 slope, float broken, vec3 sun, out vec3 up) {
  if (style.crustStretch > 0.0) x = vec2(0.88 * x.x + 0.48 * x.y, 0.88 * x.y - 0.48 * x.x) * vec2(1.0 - 0.6 * style.crustStretch, 1.0 + 1.2 * style.crustStretch);
  vec2 p = x * style.crustScale, grit = vec2(0.0); float body_ = billow(p), edge = mix(0.86, 0.16, style.crust), pits = 0.0, often = 8.0, share = 1.7;
  float hides = smoothstep(edge - 0.006, edge + 0.016, body_ + 0.12 * lump(p * 7.0) + 0.05 * (lump(p * 41.0) - 0.5) - 0.6 * broken); vec2 rise = vec2(billow(p + vec2(0.12, 0.0)), billow(p + vec2(0.0, 0.12))) - body_;
  for (int i = 0; i < 4; ++i) { vec2 at_ = p * often + 3.0; float seen = 1.0 - smoothstep(0.16, 0.5, fwidth(at_.x) + fwidth(at_.y)), v = lump(at_); grit += seen * share * (vec2(lump(at_ + vec2(0.3, 0.0)), lump(at_ + vec2(0.0, 0.3))) - v); pits += (i < 2 ? 0.5 : 0.18) * mix(0.5, v, seen); often *= 2.6; share *= 0.72; }
  vec3 hue = style.crustTint;
  if (style.crustPieces > 0.0) {
    // Whole pieces come and go, so that the edge of a patch is made of them.
    vec2 q = p * 24.0, g = floor(q), in_ = q - g, off = vec2(0.0), id = g; float least = 9.0;
    for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { vec2 cell = vec2(i, j), k = hash2(g + cell), d = (cell + 0.5 + 0.6 * (k - 0.5) - in_) / (0.27 + 0.35 * k.y * k.y + 0.05 * k.x); if (dot(d, d) < least) least = dot(d, d), off = d, id = g + cell; }
    float size = fwidth(q.x) + fwidth(q.y), far_ = smoothstep(0.32, 0.95, size); vec2 k = hash2(id + 7.0), home = (id + 0.5) / 24.0;
    float piece = smoothstep(edge - 0.01, edge + 0.03, billow(home) + 0.12 * lump(home * 7.0) + 0.16 * (k.x - 0.5) - 0.6 * broken) * (1.0 - smoothstep(1.0 - size, 1.0 + size, sqrt(least)));
    hides = mix(hides, mix(piece, hides * 0.86, far_), style.crustPieces); grit = mix(grit, mix(0.55 * off + 0.5 * (k - 0.5), grit * 0.4, far_), style.crustPieces); hue *= mix(vec3(1.0), mix(vec3(0.62, 0.72, 0.55), vec3(1.32, 1.22, 1.05), k.y), style.crustPieces * (1.0 - 0.7 * far_));
  }
  up = normalize(vec3(-slope.x - style.crustRough * (7.0 * rise.x + grit.x), 1.0, -slope.y - style.crustRough * (7.0 * rise.y + grit.y)));
  return vec4(hue * (0.30 + 0.95 * max(0.0, dot(up, sun))) * mix(1.0, 0.45 + 0.55 * body_ + 0.75 * pits * pits, min(1.0, style.crustRough)), hides);
}`;

// Specks in the air about the eye: embers, snow or fireflies. Each goes round
// in a box that stays where the eye is, but keeps its place in the world.
export const MOTE_V = `${HEAD}${FRAME}${STYLE} out float strong;
void main() {
  int i = gl_VertexID; vec3 h = vec3(hash21(ivec2(i, 1)), hash21(ivec2(i, 2)), hash21(ivec2(i, 3))); vec2 k = vec2(hash21(ivec2(i, 4)), hash21(ivec2(i, 5))); float t = eye.w, up = fract(h.y + t * 0.22 * style.moteRise * (0.55 + 0.9 * k.x)); const vec3 BOX = vec3(8.4, 2.6, 8.4);
  vec3 p = vec3(h.x * BOX.x, 0.0, h.z * BOX.z); p.xz += (0.10 + 0.22 * k.y) * vec2(sin(t * (0.5 + 0.7 * k.x) + h.z * 40.0), cos(t * (0.4 + 0.6 * k.y) + h.x * 40.0)); p.xz = eye.xz + (fract((p.xz - eye.xz) / BOX.xz) - 0.5) * BOX.xz;
  float still_ = 1.0 - smoothstep(0.0, 0.12, abs(style.moteRise)); p.y = eye.y + (up - 0.62) * BOX.y * mix(1.0, 0.6, still_); vec4 c = viewProj * vec4(p, 1.0);
  float blink = mix(1.0, pow(0.5 + 0.5 * sin(t * (0.8 + 1.6 * k.x) + k.y * 50.0), 4.0), still_), fade = smoothstep(0.0, 0.06, up) * (1.0 - smoothstep(mix(0.94, 0.35 + 0.5 * k.x, step(0.001, style.moteRise)), 1.0, up));
  strong = step(k.x * 0.999 + 0.001, style.motes) * blink * mix(fade, 1.0, still_) * smoothstep(0.35, 0.9, c.w); gl_PointSize = max(2.0, screen.y * style.moteSize * (0.007 + 0.009 * k.y * k.y) * proj[1][1] * 0.5 / max(0.2, c.w)); gl_Position = strong > 0.0 ? c : vec4(2.0, 2.0, 2.0, 1.0);
}`;
export const MOTE_F = `${HEAD}${STYLE} in float strong; out vec4 o;
void main() { float s = strong * (1.0 - smoothstep(0.1, 1.0, 2.0 * length(gl_PointCoord - 0.5))); o = vec4(style.moteTint * (1.0 + style.moteGlow) * s, s / (1.0 + style.moteGlow)); }`;

// What is done to the whole picture at the end: larger squares, few colours, a
// pen along edges, paper.
const INKS = ["0f1230", "1b2350", "23396f", "275ca8", "2f86d6", "56b4f0", "9adcf8", "dff6ff", "0b4f66", "0f7f8c", "18b0a6", "4fd8bd", "a8f0d0", "1d4a34", "2f7a3f", "62a83f", "b0d45a", "6b4a35", "a3744a", "d3a463", "f0cf8a", "fbeebc", "3a3f55", "5d6680", "8d99ac", "c2ccd4", "ffffff", "5a1420", "a3261f", "e2461b", "ff8b3d", "fff1d0"];
export const FINISH = `
const vec3 INKS[${INKS.length}] = vec3[](${INKS.map(h => `vec3(${[0, 2, 4].map(i => (parseInt(h.slice(i, i + 2), 16) / 255).toFixed(4)).join(", ")})`).join(", ")});
const float ORDER[16] = float[](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
vec3 shownAs(vec3 c) { c = clamp(c, 0.0, 1.0); return mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
// Depth goes straight across whatever is flat, however steep; it bends only at a fold or an outline, and there a line belongs.
float edgeOf(vec2 u, vec2 r) {
  float c = textureLod(depth, u, 0.0).r, a = textureLod(depth, u + vec2(r.x, 0.0), 0.0).r + textureLod(depth, u - vec2(r.x, 0.0), 0.0).r - 2.0 * c, b = textureLod(depth, u + vec2(0.0, r.y), 0.0).r + textureLod(depth, u - vec2(0.0, r.y), 0.0).r - 2.0 * c;
  return smoothstep(0.05, 0.14, (abs(min(0.0, a)) + abs(min(0.0, b))) / max(1e-6, 1.0 - c)) * step(c, 0.99999);
}
vec2 squared(vec2 u) { vec2 s = max(style.pixel, 1.0) / vec2(textureSize(image, 0)); return style.pixel > 1.0 ? (floor(u / s) + 0.5) * s : u; }
vec3 finished(vec3 c, vec2 u, vec2 raw) {
  vec2 dot_ = 1.0 / vec2(textureSize(image, 0)), cell = max(style.pixel, 1.0) * dot_;
  if (style.outline > 0.0) c = mix(c, shownAs(style.inkTint), style.outline * edgeOf(u, max(cell, 1.6 * dot_ * max(1.0, 0.0014 / dot_.y))));
  if (style.paper > 0.0) {
    vec2 s = raw * vec2(dot_.y / dot_.x, 1.0); float wood = 0.6 * lump(s * vec2(3.0, 150.0) + 2.0 * lump(s * vec2(2.0, 9.0))) + 0.4 * lump(s * vec2(7.0, 420.0)), fibre_ = lump(s * 430.0);
    c = mix(c, vec3(0.96, 0.90, 0.77), style.paper * (0.05 + 0.11 * smoothstep(0.52, 0.95, wood) + 0.13 * smoothstep(0.62, 1.0, fibre_))) * (1.0 - style.paper * 0.05 * lump(s * 260.0));
  }
  if (style.palette > 0.0) {
    ivec2 k = ivec2(mod(floor(raw / cell), 4.0)); vec3 t = c + (ORDER[k.x + 4 * k.y] / 15.0 - 0.5) * 0.2 * style.dither, best = c; float least = 1e9;
    for (int i = 0; i < ${INKS.length}; ++i) { vec3 d = t - INKS[i]; float far_ = dot(d * d, vec3(2.0, 4.0, 3.0)); if (far_ < least) least = far_, best = INKS[i]; }
    c = mix(c, best, style.palette);
  }
  return c;
}
// The sun is far too bright for a lens: it glares over what is near it and spreads into a star along the edges of the stop.
vec3 starred(vec3 c, vec2 u) {
  float open = texelFetch(peek, ivec2(0), 0).r; if (style.star <= 0.0 || open <= 0.0) return c;
  vec2 q = (u - sunAt.xy) * vec2(1.0 / sunAt.z, 1.0); float r = length(q), a = atan(q.y, q.x), points = pow(abs(cos(a * 7.0 + 0.35)), 90.0) * (0.6 + 0.4 * sin(a * 3.0 + 1.0));
  return c + style.star * open * sunHue * (0.62 * exp(-r * 24.0) + 0.05 * exp(-r * 6.0) + 0.22 * points * exp(-r * 13.0) * smoothstep(0.0, 0.02, r));
}`;
// How much of the sun is in sight, so that a branch can put it out.
export const PEEK = `${HEAD} uniform sampler2D depth; uniform vec4 sunAt; out vec4 o;
void main() { float open = 0.0; for (int i = 0; i < 24; ++i) { float a = float(i) * 2.39996, r = sqrt((float(i) + 0.5) / 24.0) * 0.0065; open += step(1.0, textureLod(depth, clamp(sunAt.xy + vec2(cos(a) * sunAt.z, sin(a)) * r, 0.0, 1.0), 0.0).r); } vec2 e = smoothstep(vec2(0.62), vec2(0.5), abs(sunAt.xy - 0.5)); o = vec4(open / 24.0 * e.x * e.y * sunAt.w); }`;
