// The steps over the whole picture: how much a corner is closed in, mirrors,
// the lit air, light itself, and what an eye and a lens make of it.
import { HEAD, FRAME, BRDF, SHADE, ROUND, AIR, LAMPS, TRACE } from "./laws.mjs";
import { STYLE, SKY, FINISH } from "./styles.mjs";

const SHEET = `uniform sampler2D s0, s1, s2, s3, depth; in vec2 uv;
vec3 placeAt(vec2 u, float d) { vec4 p = invViewProj * vec4(u * 2.0 - 1.0, d * 2.0 - 1.0, 1.0); return p.xyz / p.w; }
vec3 wayAt(vec2 u) { return unocta(texture(s1, u).xy); }
`;

// Closed corners at the size of a hand to that of a room: along six lines from
// each point the highest thing on either side leaves so much of the round open.
export const CORNERS = `${HEAD}${FRAME}${SHEET} out vec4 o;
void main() {
  float d = texture(depth, uv).r; if (d >= 1.0) { o = vec4(1.0); return; }
  vec3 p = placeAt(uv, d), v = normalize(eye.xyz - p); float away = distance(eye.xyz, p);
  vec4 g = texture(s1, uv); bool hair = abs(g.w - 1.45) < 0.5; vec3 n = hair ? v : unocta(g.xy); p += n * away * 0.0015;
  float r = clamp(away * 0.10, 0.35, 3.0), sight = min(r * proj[1][1] / away * 0.5, 0.22), spin = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)), shift = fract(spin * 7.31 + 0.5), sum = 0.0;
  for (int k = 0; k < 3; ++k) {
    float a = (float(k) + spin) * PI / 3.0; vec2 w = vec2(cos(a), sin(a)); vec3 wv = normalize((vec4(w, 0.0, 0.0) * view).xyz), side = normalize(cross(wv, v)), tan_ = normalize(wv - v * dot(wv, v));
    vec3 pn = n - side * dot(n, side); float ln = length(pn), cn = clamp(dot(pn, v) / max(ln, 1e-4), -1.0, 1.0), at = sign(dot(pn, tan_)) * acos(cn); vec2 h = vec2(-1.0);
    for (int s = 0; s < 2; ++s) for (int j = 0; j < 5; ++j) {
      float t = (float(j) + shift) / 5.0; vec2 u = uv + (s == 0 ? -1.0 : 1.0) * w * vec2(screen.y / screen.x, 1.0) * max(t * t * sight, float(j + 1) * 1.5 * screen.w); vec3 q = placeAt(u, textureLod(depth, u, 0.0).r) - p; float l = length(q), fall = clamp(1.5 - l / r * 1.5, 0.0, 1.0);
      h[s] = max(h[s], mix(-1.0, dot(q, v) / max(l, 1e-4), fall)); }
    vec2 b = vec2(-acos(clamp(h.x, -1.0, 1.0)), acos(clamp(h.y, -1.0, 1.0))); b = at + clamp(b - at, vec2(-PI / 2.0), vec2(PI / 2.0));
    vec2 arc = 0.25 * (-cos(2.0 * b - at) + cn + 2.0 * b * sin(at)); sum += ln * (arc.x + arc.y);
  }
  o = vec4(mix(clamp(sum / 3.0, 0.0, 1.0), 1.0, smoothstep(300.0, 600.0, away)), away, 0.0, 1.0);
}`;
export const CALM = `${HEAD} uniform sampler2D image; uniform vec2 step_; in vec2 uv; out vec4 o;
void main() { vec4 c = texture(image, uv); float sum = c.x, w = 1.0; for (int i = -3; i <= 3; ++i) if (i != 0) { vec4 q = texture(image, uv + step_ * float(i)); float k = exp(-float(i * i) / 8.0) * exp(-abs(q.y - c.y) / (0.04 * c.y + 0.02)); sum += q.x * k; w += k; } o = vec4(sum / w, c.yzw); }`;

// Mirrors: the ray a surface throws back, a little spread by how rough it is, looked up in the last picture.
export const MIRROR = `${HEAD}${FRAME}${SHEET}${TRACE} uniform sampler2D last; out vec4 o;
void main() {
  float d = texture(depth, uv).r; vec4 g = texture(s1, uv); o = vec4(0.0); if (d >= 1.0 || g.z > 0.62 || (g.w > 0.95 && g.w < 1.95)) return;
  vec3 p = placeAt(uv, d), v = normalize(eye.xyz - p), n = unocta(g.xy); float a = g.z * g.z, t = mod(wide.w, 32.0);
  float x = ign(gl_FragCoord.xy + 5.588238 * t), y = ign(gl_FragCoord.yx + 9.31 + 3.17 * t) * 2.0 * PI, c = sqrt((1.0 - x * 0.7) / (1.0 + (a * a - 1.0) * x * 0.7)), s = sqrt(1.0 - c * c);
  vec3 e = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0))), h = normalize(e * s * cos(y) + cross(n, e) * s * sin(y) + n * c), r = reflect(-v, h); if (dot(r, n) < 0.02) r = reflect(-v, n);
  vec4 m = trace(p + n * (0.01 + 0.002 * distance(p, eye.xyz)), r, ign(gl_FragCoord.xy + 2.7 * t), 20); if (m.z <= 0.0) return;
  vec4 q = lastViewProj * vec4(placeAt(m.xy, texture(depth, m.xy).r), 1.0); vec2 u = q.xy / q.w * 0.5 + 0.5; if (any(lessThan(u, vec2(0.0))) || any(greaterThan(u, vec2(1.0)))) return;
  float k = m.z * smoothstep(0.62, 0.45, g.z); o = vec4(min(texture(last, u).rgb, vec3(20.0)) * k, k);
}`;

// The air between: at steps along each line of sight, what of the great light
// and of the lamps falls there and comes this way.
export const AIRS = `${HEAD}${FRAME}${SHEET}${SHADE}${ROUND}${AIR} out vec4 o;
float forward(float c, float g) { return (1.0 - g * g) / (4.0 * PI * pow(1.0 + g * g - 2.0 * g * c, 1.5)); }
void main() {
  float d = texture(depth, uv).r; vec3 p = placeAt(uv, d), way = p - eye.xyz; float len = min(length(way), 2600.0), left = 1.0, before = 0.0, shift = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)); way = normalize(way); vec3 sum = vec3(0.0);
  float glare = mix(0.6, 4.0 * PI * forward(dot(way, keyWay.xyz), 0.55), air.w);
  for (int i = 0; i < 28; ++i) {
    float u = (float(i) + 1.0) / 28.0, t = len * u * u * u * 0.6 + len * u * u * 0.4, s = mix(before, t, shift); vec3 q = eye.xyz + way * s; float gone = exp(-haze(eye.xyz + way * before, eye.xyz + way * t));
    // Drifts in it, wider than she is tall.
    vec3 light = airColor.rgb * mix(0.30, 1.0, openAir(q)) + keyColor.rgb * 0.017 * glare * keyFast(q) * exp(-s * 0.0012);
    sum += left * (1.0 - gone) * light; left *= gone; before = t; if (left < 0.004) break;
  }
  for (int i = 0; i < int(misc.x); ++i) {
    vec3 to = lampAt[i].xyz - eye.xyz; float b = dot(to, way), h = sqrt(max(dot(to, to) - b * b, 0.03)), r = lampAt[i].w; if (h > r || b < -r) continue;
    if (lampFace[i].y > 0.0) {
      // A beam is walked through where the ray is inside its cone: what stands in it throws its shadow through the air.
      float far = min(len, b + r), from = max(0.0, b - r), step_ = (far - from) / 20.0;
      for (int k = 0; k < 20 && far > from; ++k) {
        // Closer steps near the lamp, where the light is.
        float u = (float(k) + shift) / 20.0 * 2.0 - 1.0, mid = clamp(b, from, far), s = u < 0.0 ? mix(mid, from, u * u) : mix(mid, far, u * u), wide_ = 2.0 * abs(u) * (u < 0.0 ? mid - from : far - mid) / 10.0;
        vec3 q = eye.xyz + way * s, l = lampAt[i].xyz - q; float d2 = dot(l, l), d = sqrt(d2) + 1e-4, on = beam(-dot(l, lampWay[i].xyz) / d, lampFace[i].x, lampFace[i].y); if (on < 0.004 || d2 > r * r) continue;
        // More of it goes on ahead than back: dust in the air is brightest against the light.
        sum += lampColor[i].rgb * on * PI * 2.2 * forward(dot(way, l) / d, 0.45) * square(1.0 - square(d2 / (r * r))) / (d2 + 0.09) * lampShadeAt(i, q, vec3(0.0), shift * 6.28) * wide_ * air.w * 0.02 * exp(-air.x * s);
      }
      continue;
    }
    // Of a lamp's glow only what its light reaches: looked for at places that share it evenly.
    float a0 = -atan(b / h), a1 = atan((len - b) / h), open_ = 1.0; if (lampFace[i].z > 0.0 || i < 4) { open_ = 0.0; for (int k = 0; k < 8; ++k) open_ += lampShadeAt(i, eye.xyz + way * max(b + h * tan(mix(a0, a1, (float(k) + shift) / 8.0)), 0.0), vec3(0.0), shift * 6.28); open_ /= 8.0; }
    sum += lampColor[i].rgb * open_ * (a1 - a0) / h * smoothstep(r, r * 0.2, h) * air.x * 0.5 * exp(-air.x * max(b, 0.0));
  }
  o = vec4(sum, left);
}`;

export const LIGHT = `${HEAD}${FRAME}${STYLE}${SKY}${SHEET}${BRDF}${SHADE}${ROUND}${AIR}${LAMPS} uniform sampler2D corners, mirrors, airs; out vec4 o;
uniform sampler2D hairDepth;
uniform mat4 hairMatrix;
uniform float hairWeight;
float hairVisibility(vec3 p) {
	if (hairWeight <= 0.)
		return 1.;
	vec3 q = (hairMatrix*vec4(p,1.)).xyz*.5+.5;
	if (any(greaterThan(abs(q-.5),vec3(.49))))
		return 1.;
	// Estimate blocker separation first. Contact edges stay crisp while
	// distant locks cast a softer, lighter penumbra. Depth spans one metre.
	float separation = 0., blockers = 0.;
	for (int i=0; i<8; ++i) {
		float gap = q.z-textureLod(hairDepth,q.xy+.003*DISC[2*i],0.).r;
		if (gap > .0005 && gap < .14) {
			separation += gap;
			blockers += 1.;
		}
	}
	float radius = clamp(.0015+.13*separation/max(1.,blockers),.0015,.012);
	float covered = 0.;
	for (int k=0;k<16;k++) {
		float gap = q.z-textureLod(hairDepth,q.xy+radius*DISC[k],0.).r;
		covered += smoothstep(.0005,.002,gap)*(1.-smoothstep(.018,.108,gap));
	}
	return 1.-.52*hairWeight*covered/16.;
}
// How much of the light gets as far as here through the hair before it.
vec3 through(vec3 p, vec3 color) {
  if (hairWeight <= 0.0) return vec3(1.0);
  vec3 q = (hairMatrix * vec4(p, 1.0)).xyz * 0.5 + 0.5; if (max(max(abs(q.x - 0.5), abs(q.y - 0.5)), abs(q.z - 0.5)) > 0.49) return vec3(1.0);
  float deep = 0.0; for (int i = 0; i < 8; ++i) deep += clamp(q.z - textureLod(hairDepth, q.xy + 0.006 * DISC[2 * i], 0.0).r - 0.002, 0.0, 0.12); deep /= 8.0;
  return mix(vec3(1.0), exp(-deep * mix(vec3(75.0), vec3(28.0), sqrt(color))), hairWeight);
}
// Whether drawn hair hangs just before a place on the face: its shade falls a
// finger down and lies there with a clean edge, wherever the light is.
float underFringe(vec3 p, vec3 view, float away) {
  float shade = 0.0; for (int i = 0; i < 4; ++i) { vec4 c = viewProj * vec4(p + vec3(0.0, 0.006 + 0.0022 * float(i), 0.0), 1.0); vec2 u = c.xy / c.w * 0.5 + 0.5; if (int(textureLod(s1, u, 0.0).w) != 4) continue; float gap = away - distance(placeAt(u, textureLod(depth, u, 0.0).r), eye.xyz); shade += step(-0.004, gap) * step(gap, 0.09) * 0.25; } return shade;
}
// The pen: a line where drawn hair ends or one lock lies over another.
float inked(vec3 p, float away) {
  float r = clamp(0.0011 * proj[1][1] * screen.y * 0.5 / away, 0.6, 2.4), line = 0.0;
  for (int i = 0; i < 8; ++i) { float a = float(i) * 0.7853982; vec2 u = uv + vec2(cos(a), sin(a)) * r * screen.zw; float z = textureLod(depth, u, 0.0).r, gap = z >= 1.0 ? 1.0 : distance(placeAt(u, z), eye.xyz) - away; bool same = int(textureLod(s1, u, 0.0).w) == 4; line += same ? smoothstep(0.005, 0.014, gap) * 0.7 : step(0.0, gap); }
  return smoothstep(0.5, 2.5, line);
}
// How far the great light is cut off by small things close by, that no map holds.
float touch(vec3 p, vec3 n, float away) {
  float len = clamp(away * 0.05, 0.10, 1.6), shift = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)); vec4 a = viewProj * vec4(p + n * away * 0.002, 1.0), b = viewProj * vec4(p + n * away * 0.002 + keyWay.xyz * len, 1.0);
  for (int i = 0; i < 12; ++i) { float t = (float(i) + shift) / 12.0; vec4 c = mix(a, b, t); vec2 u = c.xy / c.w * 0.5 + 0.5; float s = proj[3][2] / (textureLod(depth, u, 0.0).r * 2.0 - 1.0 + proj[2][2]), gap = c.w - s; if (gap > 0.0012 * c.w && gap < len * 0.35 && int(textureLod(s1, u, 0.0).w) != 5) return smoothstep(0.75, 1.0, t); }  // figures throw shadows by their outline
  return 1.0;
}
// From half the size, taken only from what is as far off: which four places, and how much of each.
ivec2 fourAt[4]; vec4 fourOf;
void four(float z) {
  vec2 size = vec2(textureSize(corners, 0)), u = uv * size - 0.5, f = fract(u); ivec2 c = ivec2(floor(u));
  for (int k = 0; k < 4; ++k) { fourAt[k] = clamp(c + ivec2(k & 1, k >> 1), ivec2(0), ivec2(size) - 1); float zi = texelFetch(corners, fourAt[k], 0).y, m = ((k & 1) == 1 ? f.x : 1.0 - f.x) * ((k >> 1) == 1 ? f.y : 1.0 - f.y); fourOf[k] = (m + 0.02) / (0.02 + abs(zi - z) / z); }
  fourOf /= fourOf.x + fourOf.y + fourOf.z + fourOf.w;
}
vec4 near4(sampler2D sheet) { return fourOf.x * texelFetch(sheet, fourAt[0], 0) + fourOf.y * texelFetch(sheet, fourAt[1], 0) + fourOf.z * texelFetch(sheet, fourAt[2], 0) + fourOf.w * texelFetch(sheet, fourAt[3], 0); }
void main() {
  float d = texture(depth, uv).r; vec4 g0 = texture(s0, uv), g1 = texture(s1, uv), g2 = texture(s2, uv); vec3 p = placeAt(uv, d); float away = distance(p, eye.xyz); vec3 c = texture(s3, uv).rgb; four(away); vec3 own_ = c;
  if (d >= 1.0 && style.sky > 0.0) c = skyOf(normalize(p - eye.xyz));
  if (d < 1.0) {
    Surface s; s.at = p; s.view = normalize(eye.xyz - p); s.kind = int(g1.w); s.color = g0.rgb * g0.rgb; s.metal = g0.a; s.rough = clamp(g1.z, 0.045, 1.0); s.spec = fract(g1.w) / 0.9; s.sheen = max(g2.w, 0.0); s.along = unocta(g1.xy); s.n = s.along;
    if (s.kind == 1) { vec3 f = s.view + vec3(0.0, 0.25, 0.0); s.n = normalize(f - s.along * dot(f, s.along) + 1e-5); }
    if (s.kind == 5) folkSelf = int(g2.w + 0.5), s.sheen = 0.0;
    float spin = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)) * 2.0 * PI, corner = near4(corners).x * g2.z, nv = max(dot(s.n, s.view), 1e-3);
    float facing = dot(s.n, keyWay.xyz), key = 0.0; vec3 past = vec3(1.0);
    // Hair shades itself by how much of it the light has to go through; others shade it as they do all else.
    if (s.kind == 1) { key = keyAt(p + keyWay.xyz * 0.16, keyWay.xyz, spin); past = through(p, s.color); }
    else if (s.kind == 4) key = keyAt(p + keyWay.xyz * 0.16, keyWay.xyz, spin);
    else { key = facing > (s.kind == 0 ? 0.0 : -0.6) ? keyAt(p, s.n, spin) : 0.0; if (key > 0.0 && away < 60.0) key *= touch(p, s.n, away); }
    if (key > 0.0) key *= folkOn(folkAll.x, p, keyWay.xyz, true, keyWay.w, spin);
    bool snow = s.kind == 6;  // what the great light and the sky give snow is worked out by a law of its own
    c += (snow ? vec3(0.0) : lit(s, keyWay.xyz, keyWay.w * 2.0) * keyColor.rgb * key * past) + lampsOn(s, spin);
    vec3 f0 = f0of(s); vec2 ab = split(s.rough, nv); vec3 back = f0 * ab.x + ab.y, more = 1.0 + f0 * (1.0 / max(ab.x + ab.y, 0.2) - 1.0);
    // Light goes back and forth in a corner of a bright thing, so that it is less dark.
    vec3 a = s.color, bounce = max(vec3(corner), ((corner * (2.0404 * a - 0.3324) + (-4.7951 * a + 0.6417)) * corner + (2.7552 * a + 0.6903)) * corner);
    vec3 r = reflect(-s.view, s.n); float open = openTo(p, normalize(r + s.n)); float shut = clamp(pow(nv + corner, exp2(-16.0 * s.rough - 1.0)) - 1.0 + corner, 0.0, 1.0) * mix(0.18, 1.0, open);
    vec4 m = near4(mirrors); vec3 seen = mirrored(r, s.rough) * shut * (1.0 - m.a) + m.rgb;
    if (s.kind == 1) { back *= 0.35 * min(1.0, s.spec * 4.0); }
    if (s.kind == 4) {
      // Drawn hair: light from all round in two tones, its shade cooler; the ring; the edge; the pen.
      vec3 up = vec3(0.0, 1.0, 0.0), fill = 0.45 * roundOn(p, up) + 0.35 * roundOn(p, s.view) + 0.20 * roundOn(p, -up), over = normalize(up + s.view * 0.6);
      float tone = drawnTone(dot(s.n, over) - 0.30) * mix(0.7, 1.0, smoothstep(0.25, 0.7, corner));
      vec3 all_ = c + fill * s.color * mix(vec3(0.56, 0.52, 0.62), vec3(1.04), tone);
      vec3 flow = normalize(s.n * s.n.y - up + 1e-4); float x = dot(flow, normalize(up * 0.36 + s.view + 0.12 * keyWay.xyz)) + (s.rough - 0.50) * 0.62;
      float ring = smoothstep(-0.105, -0.075, x) * (1.0 - smoothstep(0.02, 0.09, x)) * smoothstep(0.1, 0.25, s.spec) * smoothstep(0.05, 0.35, nv);
      vec3 shine = mix(s.color / max(max(s.color.r, max(s.color.g, s.color.b)), 0.05), vec3(1.0), 0.45), light_ = c / max(s.color, vec3(0.02)) * 0.4 + fill;
      all_ += light_ * shine * ring * 0.42 * mix(0.55, 1.0, tone) + fill * s.color * 0.9 * pow(1.0 - nv, 4.0);
      c = all_ * mix(vec3(1.0), vec3(0.26, 0.20, 0.22), inked(p, away) * (1.0 - smoothstep(6.0, 14.0, away)));
    } else c += (snow ? 0.0 : 1.0) * s.color * (1.0 - s.metal) * (1.0 - back) * roundOn(p, s.n) * bounce * (s.kind == 1 ? mix(vec3(1.0), past, 0.5) : vec3(1.0)) + seen * back * more + s.sheen * 0.10 * pow(1.0 - nv, 3.0) * roundOn(p, s.n) * corner;
		// Painted features already contain modelling. Use broad, scene-coloured
		// fill rather than projecting the horizon of the light probe onto the nose.
		if (g2.w < 0.0) {
			vec3 up = vec3(0.,1.,0.);
			vec3 fill = .45*roundOn(p,up) + .35*roundOn(p,s.view) + .20*roundOn(p,-up);
			float visibility = hairVisibility(p) * mix(.72,1.,smoothstep(.18,.90,corner));
			// Keep bounce light in the shadow; never stamp the shadow on albedo.
			float wrap = smoothstep(-.35,.35,dot(s.n,keyWay.xyz));
			vec3 diffuse = s.color*fill*(.94+.06*dot(s.n,up))*mix(1.,visibility,.62+.38*wrap);
			if (hairWeight > 0.) diffuse *= mix(vec3(1.),vec3(.84,.70,.70),underFringe(p,s.view,away)*hairWeight);
			c = mix(c,diffuse,-.86*g2.w);
		}
		if (style.flatLight > 0.0) c = mix(c, own_ + s.color * mix(0.58, 1.0, smoothstep(0.10, 0.16, max(facing, 0.0) * key)), style.flatLight);
  }
  vec4 f = near4(airs); o = vec4(min(c * f.a + f.rgb, vec3(200.0)), 1.0);
}`;

// Over time: each frame looks from a slightly other place within a pixel, and
// what was there before is brought along, unless it no longer fits.
export const TIME = `${HEAD}${FRAME} uniform sampler2D image, last, moved, depth; uniform float fresh; in vec2 uv; out vec4 o;
vec3 ycc(vec3 c) { return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25))); }
vec3 rgb(vec3 c) { float t = c.x - c.z; return vec3(t + c.y, c.x + c.z, t - c.y); }
vec3 tame(vec3 c) { return c / (1.0 + dot(c, vec3(0.25, 0.5, 0.25))); } vec3 wild(vec3 c) { return c / max(1.0 - dot(c, vec3(0.25, 0.5, 0.25)), 1e-3); }
vec3 sharp(vec2 u) { vec2 s = screen.xy, p = u * s, c = floor(p - 0.5) + 0.5, f = p - c, w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2, a = (c - 1.0) / s, b = (c + w2 / w12) / s, d = (c + 2.0) / s;
  vec4 r = vec4(texture(last, vec2(b.x, a.y)).rgb, 1.0) * w12.x * w0.y + vec4(texture(last, vec2(a.x, b.y)).rgb, 1.0) * w0.x * w12.y + vec4(texture(last, b).rgb, 1.0) * w12.x * w12.y + vec4(texture(last, vec2(d.x, b.y)).rgb, 1.0) * w3.x * w12.y + vec4(texture(last, vec2(b.x, d.y)).rgb, 1.0) * w12.x * w3.y; return max(r.rgb / r.a, 0.0); }
void main() {
  ivec2 c = ivec2(gl_FragCoord.xy), best = c, most = ivec2(screen.xy) - 1; float nearest = 2.0; vec3 mean = vec3(0.0), sq = vec3(0.0), now = vec3(0.0), lo = vec3(1e9), hi = vec3(-1e9); float all = 0.0;
  for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { ivec2 q = clamp(c + ivec2(i, j), ivec2(0), most); float z = texelFetch(depth, q, 0).r; if (z < nearest) nearest = z, best = q; vec3 t = ycc(tame(texelFetch(image, q, 0).rgb)); mean += t; sq += t * t; vec2 e = vec2(i, j) + misc.yz * screen.xy * 0.5; float w = exp(-2.3 * dot(e, e)); now += t * w; all += w; lo = min(lo, t); hi = max(hi, t); }
  now /= all; mean /= 9.0; vec3 dev = sqrt(max(sq / 9.0 - mean * mean, 0.0));
  vec2 v; if (nearest >= 1.0) { vec4 p = invViewProj * vec4(uv * 2.0 - 1.0, 1.0, 1.0), q = lastViewProj * p; v = uv - (q.xy / q.w * 0.5 + 0.5); } else v = texelFetch(moved, best, 0).xy;
  vec2 u = uv - v; if (fresh > 0.5 || any(lessThan(u, vec2(0.0))) || any(greaterThan(u, vec2(1.0)))) { o = vec4(wild(rgb(now)), 1.0); return; }
  vec3 was = ycc(tame(sharp(u))); float fast = length(v * screen.xy); vec3 r = dev * mix(1.35, 0.9, clamp(fast * 0.1, 0.0, 1.0)) + 1e-4, d = was - mean, k = abs(d / r); float m = max(k.x, max(k.y, k.z)); if (m > 1.0) was = mean + d / m; was = clamp(was, lo, hi);
  float share = mix(0.07, 0.16, clamp(fast * 0.06, 0.0, 1.0)); o = vec4(wild(rgb(mix(was, now, share))), 1.0);
}`;

// How fast the fastest thing in each tile goes.
export const TILES = `${HEAD} uniform sampler2D moved; out vec4 o; void main() { ivec2 c = ivec2(gl_FragCoord.xy) * 20; vec2 v = vec2(0.0); float m = 0.0; ivec2 s = textureSize(moved, 0) - 1; for (int j = 0; j < 20; j += 2) for (int i = 0; i < 20; i += 2) { vec2 q = texelFetch(moved, min(c + ivec2(i, j), s), 0).xy; float l = dot(q, q); if (l > m) m = l, v = q; } o = vec4(v, 0.0, 1.0); }`;
// What moves while the shutter is open is drawn out along its way.
export const SHUTTER = `${HEAD}${FRAME} uniform sampler2D image, moved, tiles, depth; uniform float open; in vec2 uv; out vec4 o;
float farOf(vec2 u) { return proj[3][2] / (textureLod(depth, u, 0.0).r * 2.0 - 1.0 + proj[2][2]); }
void main() {
  ivec2 t = ivec2(gl_FragCoord.xy / 20.0), s = textureSize(tiles, 0) - 1; vec2 v = vec2(0.0); for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { vec2 q = texelFetch(tiles, clamp(t + ivec2(i, j), ivec2(0), s), 0).xy; if (dot(q, q) > dot(v, v)) v = q; }
  v *= open; float px = length(v * screen.xy); vec3 c = texture(image, uv).rgb; if (px < 0.8) { o = vec4(c, 1.0); return; } v *= min(1.0, 26.0 / px);
  float z = farOf(uv), own = length(texture(moved, uv).xy * open * screen.xy), shift = ign(gl_FragCoord.xy + 5.588238 * mod(wide.w, 32.0)) - 0.5, w = 1.0; vec3 sum = c;
  for (int i = 0; i < 11; ++i) { float k = (float(i) + 0.5 + shift) / 11.0 - 0.5; vec2 u = uv + v * k; float zi = farOf(u), vi = length(texture(moved, u).xy * open * screen.xy), at = abs(k) * px, f = clamp(1.0 + (z - zi) / (0.03 * z), 0.0, 1.0), b = clamp(1.0 - (z - zi) / (0.03 * z), 0.0, 1.0), m = f * smoothstep(at * 0.8, at * 1.2 + 0.5, vi) + b * smoothstep(at * 0.8, at * 1.2 + 0.5, own); sum += m * texture(image, u).rgb; w += m; }
  o = vec4(sum / w, 1.0);
}`;
// A lens is sharp at one distance only; a tilted one also only in a band across
// the picture. What lies before and what lies behind are blurred apart: the
// near spreads over all, the far never takes in what stands sharp before it.
// lens: distance, strength and most, points; tilt: middle of the band, half of what is sharp of it, half of where it ends, share of the most.
const BLUR = `uniform sampler2D depth; uniform vec3 lens; uniform vec4 tilt;
float blur(vec2 u) {
  float z = proj[3][2] / (textureLod(depth, u, 0.0).r * 2.0 - 1.0 + proj[2][2]), a = clamp(lens.y * (z - lens.x) / z, -lens.z, lens.z), v = u.y - tilt.x, t = tilt.w > 0.0 ? smoothstep(tilt.y, tilt.z, abs(v)) * tilt.w * lens.z : 0.0;
  return abs(a) >= t ? a : (abs(a) > 0.5 ? sign(a) : sign(v)) * t;
}`;
export const APART = `${HEAD}${FRAME}${BLUR} uniform sampler2D image; layout(location = 0) out vec4 behind; layout(location = 1) out vec4 before;
void main() {
  vec4 f = vec4(0.0), n = vec4(0.0); float fw = 0.0, nw = 0.0; ivec2 most = textureSize(image, 0) - 1;
  for (int k = 0; k < 4; ++k) { ivec2 c = min(ivec2(gl_FragCoord.xy) * 2 + ivec2(k & 1, k >> 1), most); float b = blur((vec2(c) + 0.5) * screen.zw); vec3 t = texelFetch(image, c, 0).rgb;
    if (b > 0.5) f = vec4(f.rgb + t, max(f.a, b * 0.5)), fw += 1.0; else if (b < -0.5) n = vec4(n.rgb + t, max(n.a, -b * 0.5)), nw += 1.0; }
  behind = vec4(f.rgb / max(fw, 1.0), f.a); before = vec4(n.rgb / max(nw, 1.0), n.a);
}`;
export const NEARMOST = `${HEAD} uniform sampler2D before; out vec4 o;
void main() { ivec2 c = ivec2(gl_FragCoord.xy) * 16, s = textureSize(before, 0) - 1; float m = 0.0; for (int j = 0; j < 16; ++j) for (int i = 0; i < 16; ++i) m = max(m, texelFetch(before, min(c + ivec2(i, j), s), 0).a); o = vec4(m, 0.0, 0.0, 1.0); }`;
export const SPREAD = `${HEAD} uniform sampler2D behind, before, most; uniform float tries; layout(location = 0) out vec4 far_; layout(location = 1) out vec4 near_;
void main() {
  ivec2 c = ivec2(gl_FragCoord.xy), s = textureSize(behind, 0) - 1, ts = textureSize(most, 0) - 1; vec4 own = texelFetch(behind, c, 0); far_ = near_ = vec4(0.0); int N = int(tries);
  if (own.a > 0.0) { vec3 sum = own.rgb; float w = 1.0; for (int i = 0; i < N; ++i) { float r = sqrt((float(i) + 0.5) / float(N)) * own.a, a = float(i) * 2.399963; vec4 q = texelFetch(behind, clamp(c + ivec2(round(vec2(cos(a), sin(a)) * r)), ivec2(0), s), 0); float m = q.a > 0.0 ? smoothstep(r - 1.0, r, q.a) : 0.0; sum += q.rgb * m; w += m; } far_ = vec4(sum / w, 1.0); }
  float reach = 0.0; for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) reach = max(reach, texelFetch(most, clamp(c / 16 + ivec2(i, j), ivec2(0), ts), 0).r); if (reach <= 0.0) return;
  // Each point before the sharp distance gives itself out over its own round; together they cover so much of what is behind.
  vec4 sum = vec4(0.0); for (int i = 0; i < N; ++i) { float r = sqrt((float(i) + 0.5) / float(N)) * reach, a = float(i) * 2.399963; vec4 q = texelFetch(before, clamp(c + ivec2(round(vec2(cos(a), sin(a)) * r)), ivec2(0), s), 0); if (q.a > 0.0) sum += vec4(q.rgb, 1.0) * smoothstep(r - 1.0, r, q.a) * smoothstep(0.25, 1.0, q.a) * min(square(reach / q.a), 12.0) / float(N); }
  near_ = sum / max(sum.a, 1.0);
}`;
export const LENS = `${HEAD}${FRAME}${BLUR} uniform sampler2D image, far_, near_; in vec2 uv; out vec4 o;
void main() { vec3 c = texture(image, uv).rgb; vec4 f = texture(far_, uv), n = texture(near_, uv); if (f.a > 0.0) c = mix(c, f.rgb / f.a, smoothstep(0.5, 2.0, blur(uv))); o = vec4(c * (1.0 - n.a) + n.rgb, 1.0); }`;

export const DOWN = `${HEAD} uniform sampler2D image; uniform float first; in vec2 uv; out vec4 o; vec3 at(vec2 e) { vec3 c = texture(image, uv + e / vec2(textureSize(image, 0))).rgb; return first > 0.5 ? c / (1.0 + max(c.r, max(c.g, c.b)) * 0.12) : c; }
void main() { vec3 a = at(vec2(0.0)) * 0.125; a += (at(vec2(-2.0, -2.0)) + at(vec2(2.0, -2.0)) + at(vec2(-2.0, 2.0)) + at(vec2(2.0, 2.0))) * 0.03125; a += (at(vec2(0.0, -2.0)) + at(vec2(-2.0, 0.0)) + at(vec2(2.0, 0.0)) + at(vec2(0.0, 2.0))) * 0.0625; a += (at(vec2(-1.0, -1.0)) + at(vec2(1.0, -1.0)) + at(vec2(-1.0, 1.0)) + at(vec2(1.0, 1.0))) * 0.125; o = vec4(a, 1.0); }`;
export const UP = `${HEAD} uniform sampler2D image; in vec2 uv; out vec4 o; void main() { vec2 s = 1.0 / vec2(textureSize(image, 0)); vec3 c = texture(image, uv).rgb * 0.25; for (int k = 0; k < 4; ++k) { vec2 e = vec2((k & 1) * 2 - 1, (k >> 1) * 2 - 1); c += texture(image, uv + e * s).rgb * 0.0625 + texture(image, uv + (k < 2 ? vec2(float(k) * 2.0 - 1.0, 0.0) : vec2(0.0, float(k) * 2.0 - 5.0)) * s).rgb * 0.125; } o = vec4(c, 0.62); }`;
export const METER = `${HEAD} uniform sampler2D image, was; uniform float share; uniform vec3 range; out vec4 o;
void main() { float s = 0.0, w = 0.0; ivec2 n = textureSize(image, 0); for (int j = 0; j < 12; ++j) for (int i = 0; i < 16; ++i) { vec2 u = (vec2(i, j) + 0.5) / vec2(16.0, 12.0); float k = exp(-2.2 * dot(u - 0.5, u - 0.5)); s += k * log(0.0008 + dot(textureLod(image, u, 0.0).rgb, vec3(0.2126, 0.7152, 0.0722))); w += k; }
  float want = clamp(range.x / exp(s / w), range.y, range.z), old = texelFetch(was, ivec2(0), 0).r; o = vec4(old > 0.0 ? exp(mix(log(old), log(want), share)) : want); }`;

// Film: a soft shoulder and foot that keep the hue of bright things from
// breaking, a cold cast in the dark and a warm one in the light, grain.
export const FILM = `${HEAD}${STYLE} uniform sampler2D image, soft, eye_, depth, peek; uniform vec4 look, sunAt; uniform vec3 sunHue; in vec2 uv; out vec4 o;
${FINISH}
vec3 film(vec3 c) {
  c = mat3(0.842479, 0.0423283, 0.0423757, 0.0784336, 0.878469, 0.0784336, 0.0792237, 0.0791661, 0.879142) * c; c = clamp((log2(max(c, 1e-10)) + 12.47393) / 16.5, 0.0, 1.0); vec3 a = c * c, b = a * a;
  c = 15.5 * b * a - 40.14 * b * c + 31.96 * b - 6.868 * a * c + 0.4298 * a + 0.1191 * c - 0.00232;
  float l = dot(c, vec3(0.2126, 0.7152, 0.0722)); c = pow(max(c, 0.0), vec3(1.22)) * 1.04; l = pow(max(l, 0.0), 1.22) * 1.04; c = l + (c - l) * 1.18;
  c = mat3(1.19688, -0.0528969, -0.0529716, -0.0980209, 1.1519, -0.0980434, -0.0990297, -0.0989612, 1.15107) * c; return clamp(c, 0.0, 1.0);
}
void main() {
  vec2 raw = uv, u = squared(uv), p = u - 0.5; float edge = dot(p, p); vec2 off = p * edge * 0.0035; vec2 s = 1.0 / vec2(textureSize(image, 0)); vec3 c = vec3(texture(image, u + off).r, texture(image, u).g, texture(image, u - off).b);
  vec3 round = (texture(image, u + vec2(s.x, 0.0)).rgb + texture(image, u - vec2(s.x, 0.0)).rgb + texture(image, u + vec2(0.0, s.y)).rgb + texture(image, u - vec2(0.0, s.y)).rgb) * 0.25; vec3 crisp = c / (1.0 + c) - round / (1.0 + round); c = max(c * (1.0 + clamp(crisp * 1.4, -0.25, 0.25) * style.filmic), 0.0);
  c = mix(c, texture(soft, u).rgb, look.x * style.filmic); c = starred(c, u) * texelFetch(eye_, ivec2(0), 0).r * (1.0 - 0.75 * edge * look.y * style.filmic); c += style.halo * 0.28 * max(texture(soft, u).rgb * texelFetch(eye_, ivec2(0), 0).r - 0.35, 0.0); vec3 picked = c; c = film(c);
  float l = dot(c, vec3(0.3, 0.59, 0.11)); c *= mix(vec3(0.94, 1.01, 1.035), vec3(1.015, 1.0, 0.97), smoothstep(0.0, 0.7, l));
  c = finished(mix(shownAs(picked), c, style.filmic), u, raw);
  o = vec4(c + (ign(gl_FragCoord.xy + look.w * 3.7) - 0.5) * mix(look.z, 1.0 / 255.0, l) * style.filmic, 1.0);
}`;

// The picture of the surroundings, softened for each roughness and for matt things.
export const SOFTEN = `${HEAD} uniform samplerCube image; uniform vec3 face, up_, side; uniform vec2 rough; in vec2 uv; out vec4 o;
void main() { vec3 n = normalize(face + side * (uv.x * 2.0 - 1.0) + up_ * (uv.y * 2.0 - 1.0)), e = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0))), t = cross(n, e); vec3 sum = vec3(0.0); float w = 0.0, a = rough.x * rough.x; const int N = 40;
  for (int i = 0; i < N; ++i) { float x = (float(i) + 0.5) / float(N), y = float(i) * 2.399963, c, m; vec3 l;
    if (rough.y > 0.5) { c = sqrt(1.0 - x); l = normalize((e * cos(y) + t * sin(y)) * sqrt(x) + n * c); m = 1.0; }
    else { c = sqrt((1.0 - x) / (1.0 + (a * a - 1.0) * x)); vec3 h = normalize((e * cos(y) + t * sin(y)) * sqrt(1.0 - c * c) + n * c); l = reflect(-n, h); m = max(dot(n, l), 0.0); }
    if (m > 0.0) { sum += min(textureLod(image, l, rough.y > 0.5 ? 4.0 : 1.0 + 4.0 * rough.x).rgb, vec3(60.0)) * m; w += m; } }
  o = vec4(sum / max(w, 1e-3), 1.0); }`;

export const CELLS = `${HEAD} uniform sampler2D map; uniform mat4 matrix; uniform float layer; uniform vec3 gain, from, size; in vec2 uv; out vec4 o;
void main() { vec3 q = (matrix * vec4(from + vec3(uv.x, layer, uv.y) * size, 1.0)).xyz * 0.5 + 0.5; float open = 0.0; for (int i = 0; i < 4; ++i) open += step(q.z - 0.0015, texture(map, q.xy + (vec2(i & 1, i >> 1) - 0.5) / 1024.0).r); o = vec4(gain * open * 0.25, 0.0); }`;
export const COPY = `${HEAD} uniform sampler2D image; in vec2 uv; out vec4 o; void main() { o = texture(image, uv); }`;
