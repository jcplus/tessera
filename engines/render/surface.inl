// Water on surfaces, mist over the land, sun shadows and the light that
// surfaces send to the eye, written once in the language the CPU and Metal
// compilers share. The part of raster.comp between the marks is
// its twin for Vulkan; tests/run.py compares them.
// `q` is the table laid out in around.hpp; `sunmap` the cascades of the sun's
// shadow: a head of four (cascades, samples per side, share of a cascade over
// which it passes into the next, 0), four cascades of sixteen (rows x, y and z
// as in a depth map, then samples per side, metres per sample, 0, metres from
// depth 0 to 1), then the depths of each cascade in turn.
SURFACE_LAWS(
static inline float lattice(int x, int y, int z) {
  uint h = uint(x) * 1597334677u ^ uint(y) * 3812015801u ^ uint(z) * 2654435761u;
  h = (h ^ (h >> 15)) * 2246822519u;
  h ^= h >> 13;
  return float(h >> 8) / 16777216.f;
}
// Smooth noise, 0..1, a lump to a unit.
static inline float lumpy(float3 p) {
  float fx = floor(p.x), fy = floor(p.y), fz = floor(p.z);
  float tx = p.x - fx, ty = p.y - fy, tz = p.z - fz;
  int x = int(fx), y = int(fy), z = int(fz);
  tx = tx * tx * (3 - 2 * tx);
  ty = ty * ty * (3 - 2 * ty);
  tz = tz * tz * (3 - 2 * tz);
  float a = mix(mix(lattice(x, y, z), lattice(x + 1, y, z), tx), mix(lattice(x, y + 1, z), lattice(x + 1, y + 1, z), tx), ty);
  float b = mix(mix(lattice(x, y, z + 1), lattice(x + 1, y, z + 1), tx), mix(lattice(x, y + 1, z + 1), lattice(x + 1, y + 1, z + 1), tx), ty);
  return mix(a, b, tz);
}
static inline float forward(float mu, float g) { return (1 - g * g) / pow(max(1 + g * g - 2 * g * mu, 1e-4f), 1.5f); }

// Light, and the share of what lies behind that still shows, of mist along
// `len` metres of a ray.
static inline float4 mist(device const float* q, float3 eye, float3 ray, float len, float3 sun) {
  int n = int(q[4]);
  if (n == 0) return float4(0, 0, 0, 1);
  float high = q[6] + 7.5f, from = 0, to = len;
  if (ray.y > 1e-5f) to = min(to, (high - eye.y) / ray.y);
  else if (eye.y > high) {
    if (ray.y > -1e-5f) return float4(0, 0, 0, 1);
    from = (high - eye.y) / ray.y;
  }
  // It thins out past the edge of the land.
  float wide = (q[4] - 1) * q[5], rim = 9;
  for (int i = 0; i < 2; ++i) {
    float o = i == 0 ? eye.x : eye.z, d = i == 0 ? ray.x : ray.z;
    if (abs(d) < 1e-6f) {
      if (o < -rim || o > wide + rim) return float4(0, 0, 0, 1);
      continue;
    }
    float a = (-rim - o) / d, b = (wide + rim - o) / d;
    from = max(from, min(a, b));
    to = min(to, max(a, b));
  }
  if (to <= from) return float4(0, 0, 0, 1);
  float3 gained = float3(0, 0, 0);
  float left = 1, lobe = .26f + .06f * min(forward(dot(ray, sun), .6f), 8.f);
  for (int i = 0; i < 20 && left > .01f; ++i) {
    float u = (float(i) + .5f) / 20;
    float3 p = eye + ray * (from + (to - from) * u * u);
    float step = (to - from) * 2 * u / 20;
    float gx = clamp(p.x / q[5], 0.f, q[4] - 1.001f), gz = clamp(p.z / q[5], 0.f, q[4] - 1.001f);
    int cx = int(gx), cz = int(gz), k = int(q[7]) + (cz * n + cx) * 4;
    float tx = gx - float(cx), tz = gz - float(cz);
    float a = (1 - tx) * (1 - tz), b = tx * (1 - tz), c = (1 - tx) * tz, d = tx * tz;
    int m = k + n * 4;
    float top = q[k] * a + q[k + 4] * b + q[m] * c + q[m + 4] * d;
    float thick = q[k + 1] * a + q[k + 5] * b + q[m + 1] * c + q[m + 5] * d;
    float lit = q[k + 2] * a + q[k + 6] * b + q[m + 2] * c + q[m + 6] * d;
    float land = q[k + 3] * a + q[k + 7] * b + q[m + 3] * c + q[m + 7] * d;
    if (thick <= 0 || p.y > top + 7.5f) continue;
    float out_x = max(max(-p.x, p.x - wide), 0.f), out_z = max(max(-p.z, p.z - wide), 0.f);
    thick = thick * (1 - smoothstep(0.f, rim, sqrt(out_x * out_x + out_z * out_z))) * smoothstep(-4.f, -1.f, p.y - land);
    // Its upper side is heaped by the air that drags over it. It lies in broad
    // pools, deeper and thinner by turns, and frays where it is thin.
    float3 s = float3(p.x - q[11], p.y * 2.2f, p.z - q[12]);
    float pool = lumpy(s * .0105f), lump = .65f * lumpy(s * .036f) + .35f * lumpy(s * .12f);
    float below = top + (lump - .5f) * 5 + (pool - .4f) * min(.6f * max(top - land, 0.f), 9.f) - p.y;
    float dense = thick * smoothstep(-.8f, 1.8f, below) * (.4f + 1.2f * lump) * (.75f + .6f * smoothstep(.25f, .75f, pool + .35f * (lump - .5f)));
    if (dense <= 0) continue;
    float over = dense * max(below, 0.f), tau = over / max(sun.y, .2f);
    float direct = lit * lobe * (.6f * exp(-tau) + .4f * exp(-.25f * tau)), soft = .45f + .55f * exp(-.3f * over);
    float kept = exp(-dense * step);
    gained = gained + (float3(q[8], q[9], q[10]) * soft + float3(q[24], q[25], q[26]) * direct) * (left * (1 - kept));
    left *= kept;
  }
  return float4(gained.x, gained.y, gained.z, left);
}

// The open sky in a direction.
static inline float3 sky_seen(device const float* q, float3 r) {
  int w = int(q[1]), h = int(q[2]);
  float x = atan2(r.z, r.x) * .15915494f * q[1], y = sqrt(clamp(r.y, 0.f, 1.f)) * (q[2] - 1.001f);
  if (x < 0) x += q[1];
  int x0 = min(int(x), w - 1), y0 = int(y), x1 = x0 + 1 == w ? 0 : x0 + 1;
  float tx = x - float(x0), ty = y - float(y0);
  int a = int(q[3]) + (y0 * w + x0) * 3, b = int(q[3]) + (y0 * w + x1) * 3, up = w * 3;
  if (y0 + 1 == h) up = 0;
  float3 low = float3(q[a], q[a + 1], q[a + 2]) * (1 - tx) + float3(q[b], q[b + 1], q[b + 2]) * tx;
  float3 top = float3(q[a + up], q[a + up + 1], q[a + up + 2]) * (1 - tx) + float3(q[b + up], q[b + up + 1], q[b + up + 2]) * tx;
  return low * (1 - ty) + top * ty;
}

// Slope of the small waves that the wind raises, and how much slope is left
// out because the waves are finer than `foot` metres. Longer waves are in the
// mesh. Short waves bend round the slope of the ones before.
static inline float3 ripples(device const float* q, float2 p, float foot) {
  float part = sqrt((.002f + .00512f * q[14]) * .28571429f) * (.55f + .9f * lumpy(float3(p.x * .07f, 3, p.y * .07f)));
  float gx = 0, gz = 0, lost = 0, k = 2.1f;
  for (int i = 0; i < 7; ++i) {
    float turn = q[15] + 1.1f * sin(float(i) * 2.4f + 1), x = cos(turn), z = sin(turn);
    float seen = exp(-k * k * foot * foot * .36f), s = part * cos(k * (p.x * x + p.y * z) - q[16 + i]);
    gx += x * s * seen;
    gz += z * s * seen;
    lost += part * part * .5f * (1 - seen * seen);
    p = p + float2(x, z) * (s * seen * 1.8f / k);
    k *= 1.6f;
  }
  return float3(gx, gz, lost);
}

// Slope of the rings that drops make. Each patch of water takes one drop
// after another, every time in another place.
static inline float2 rings(device const float* q, float2 p, float foot) {
  float2 sum = float2(0, 0);
  if (q[23] <= 0 || foot > .06f) return sum;
  float wide = .42f;
  for (int s = 0; s < 2; ++s) {
    float gx = floor(p.x / wide), gz = floor(p.y / wide);
    int x = int(gx), z = int(gz);
    float beat = q[28] * 1.5f + lattice(x, 71 + s, z);
    int drop = int(floor(beat));
    float age = beat - floor(beat);
    if (lattice(x, drop * 4 + s, z) < .25f + .75f * q[23]) {
      float dx = p.x / wide - gx - .3f - .4f * lattice(x, drop * 4 + 2, z + s * 57);
      float dz = p.y / wide - gz - .3f - .4f * lattice(x + s * 57, drop * 4 + 3, z);
      float far = sqrt(dx * dx + dz * dz) + 1e-4f, off = far - .3f * sqrt(age);
      float tall = .5f * sin(60 * off) * exp(-off * off * 240) * smoothstep(0.f, .08f, age) * (1 - smoothstep(.35f, 1.f, age)) * (1 - foot / .06f);
      sum = sum + float2(dx / far, dz / far) * tall;
    }
    wide = .27f;
  }
  return sum;
}

// Whether a ray from a surface meets something, looked up in the map of the
// scene from above. x: 1 free .. 0 blocked; y: height of the occluder above the surface.
static inline float2 clear_way(constant float* m, device const float* depth, float3 p, float3 r) {
  int size = int(m[12]);
  if (size == 0) return float2(1, 0);
  float t = .6f, open = 1, peak = 0;
  for (int i = 0; i < 20 && open > 0; ++i) {
    float3 w = p + r * t;
    float x = m[0] * w.x + m[1] * w.y + m[2] * w.z + m[3], y = m[4] * w.x + m[5] * w.y + m[6] * w.z + m[7];
    float z = m[8] * w.x + m[9] * w.y + m[10] * w.z + m[11];
    if (x < 0 || y < 0 || x >= m[12] || y >= m[12] || z < 0) return float2(open, peak);
    // The edge of what is far is soft, as ripples blur it.
    float under = (z - depth[int(y) * size + int(x)]) * m[15] - .25f - m[13];
    if (under > 0) peak = max(peak, (w.y - p.y) + under);
    open = min(open, max(1 - smoothstep(0.f, .12f * t, under), smoothstep(40.f, 80.f, t)));
    t *= 1.3f;
  }
  return float2(open, peak);
}

// Whether a straight line from `p` to `target` clears buildings/walls in the overhead map.
static inline float lamp_clear(constant float* m, device const float* depth, float3 p, float3 target) {
  int size = int(m[12]);
  if (size == 0) return 1;
  float dx = target.x - p.x, dz = target.z - p.z;
  if (dx * dx + dz * dz < 3.24f) return 1;  // right beneath the lamp or on its own wall
  float open = 1;
  for (int s = 1; s <= 4 && open > .02f; ++s) {
    float t = .2f + .15f * float(s);  // 0.35, 0.50, 0.65, 0.80 — clears both ends
    float3 w = p + (target - p) * t;
    float x = m[0] * w.x + m[1] * w.y + m[2] * w.z + m[3], y = m[4] * w.x + m[5] * w.y + m[6] * w.z + m[7];
    float z = m[8] * w.x + m[9] * w.y + m[10] * w.z + m[11];
    if (x < 0 || y < 0 || x >= m[12] || y >= m[12] || z < 0) continue;
    float under = (z - depth[int(y) * size + int(x)]) * m[15] - .65f - m[13];
    if (under > 0) open = min(open, 1 - smoothstep(0.f, .6f, under));
  }
  return open;
}

// Share of its light that a beam sends off at the cosine c from its middle: a
// bright middle and a weak even light about it that ends at `spill`.
static inline float sends(float c, float hot, float spill) {
  if (spill <= 0) return 1;
  float a = acos(clamp(c, -1.f, 1.f)), e = clamp((spill - a) / (spill * .12f), 0.f, 1.f);
  return .95f * exp2(-a * a / (hot * hot)) + .05f * e * e * (3 - 2 * e);
}

// Whether the light of a lamp at `lp` gets to a point, from the table of what
// stands about it, between the two nearest of its directions.
static inline float table_clear(device const float* q, int at, float3 p, float3 n, float3 lp, float reach) {
  float x = p.x - lp.x, z = p.z - lp.z, away = sqrt(x * x + z * z);
  // Off the surface, and off one that stands by as much as two directions lie apart.
  float off = .03f + .0065f * away, y = p.y + n.y * .03f - lp.y;
  x = x + n.x * off, z = z + n.z * off, away = sqrt(x * x + z * z);
  int along = int(away / reach * 128);
  if (along >= 128) return 1;
  float turn = atan2(z, x) * 162.9746617f + 1023.5f, way = floor(turn), soft = .02f + .004f * away;
  int a = int(way) % 1024, b = (a + 1) % 1024;
  int ka = at + (a * 128 + along) * 2, kb = at + (b * 128 + along) * 2;
  if (along < 127 && away > q[ka + 1] + .01f) ka = ka + 2;
  if (along < 127 && away > q[kb + 1] + .01f) kb = kb + 2;
  float over_a = y - q[ka] * away, over_b = y - q[kb] * away;
  return mix(smoothstep(-soft, 0.f, over_a), smoothstep(-soft, 0.f, over_b), turn - way);
}

// Whether a point lies in the room that holds the light of a lamp.
static inline bool in_room(device const float* r, float3 p) {
  float x = p.x - r[0], y = p.y - r[1], z = p.z - r[2];
  return abs(r[6] * x - r[7] * z) <= r[3] && abs(y) <= r[4] && abs(r[7] * x + r[6] * z) <= r[5];
}

// Light of the lamps about a point on what lies there, occluded by walls in the overhead map.
static inline float3 lamplight(device const float* q, constant float* m, device const float* depth, float3 p, float3 n) {
  float3 sum = float3(0, 0, 0);
  int wide = int(q[29]);
  if (wide == 0) return sum;
  int x = int(floor(p.x / q[30])), z = int(floor(p.z / q[30]));
  if (x < 0 || z < 0 || x >= wide || z >= wide) return sum;
  int cell = int(q[31]) + (z * wide + x) * 16;
  float3 p0 = p + n * .25f;
  for (int i = 0; i < 16; ++i) {
    int k = int(q[cell + i]);
    if (k == 0) return sum;
    float3 lp = float3(q[k], q[k + 1], q[k + 2]);
    float3 to = lp - p;
    float d = dot(to, to), reach = q[k + 3] * q[k + 3];
    if (d >= reach) continue;
    float far = sqrt(d + .01f), fade = 1 - d * d / (reach * reach);
    float3 face = float3(q[k + 7], q[k + 8], q[k + 9]);
    float gets = max((dot(n, to) / far + .12f) / 1.12f, 0.f);
    if (dot(face, face) > .5f) gets = gets * max(-dot(face, to) / far, 0.f);
    if (q[k + 14] > 0) gets = gets * sends(-(q[k + 10] * to.x + q[k + 11] * to.y + q[k + 12] * to.z) / far, q[k + 13], q[k + 14]);
    if (gets <= 0) continue;
    float vis = 1;
    if (q[k + 18] > 0 && !in_room(q + k + 15, p)) continue;
    if (q[k + 23] > 0) vis = table_clear(q, int(q[k + 23]), p, n, lp, q[k + 3]);
    else if (q[k + 18] <= 0 && d > 1.5f) vis = lamp_clear(m, depth, p0, lp);
    sum = sum + float3(q[k + 4], q[k + 5], q[k + 6]) * (gets * vis * fade * fade / (d + .5f));
  }
  return sum;
}

// What the water on a surface mirrors, and the share of the surface's own
// light that is left. `film` as in Mesh; `view` points to the eye, `beam` is
// the sunlight that gets here, `dark` the look of what hides the sky.
static inline float4 shine(device const float* q, constant float* m, device const float* depth, float3 p, float3 n, float3 view, float away, float film,
                           float3 sun, float3 beam, float3 dark) {
  if (film < .02f || q[0] == 0) return float4(0, 0, 0, 1);
  float smooth_part = 1, rough = 0, amount = 1, own = 1;
  float foot = away * q[27] / sqrt(max(dot(n, view), .05f));
  float3 wave = ripples(q, float2(p.x, p.z), foot);
  float2 drops = rings(q, float2(p.x, p.z), foot);
  if (film > 1.5f) {
    amount = min(1.f, (film - 1.5f) * 2);
    rough = wave.z + q[23] * .01f;
  } else {
    // On paving water gathers where it lies lowest; elsewhere it only coats
    // the grains.
    float low = .62f * lumpy(float3(p.x * .55f, 11, p.z * .55f)) + .38f * lumpy(float3(p.x * 1.9f, 17, p.z * 1.9f));
    smooth_part = smoothstep(.0f, .10f, film - .42f - low) * smoothstep(.985f, .997f, n.y);
    wave = wave * (.12f * smooth_part);
    drops = drops * smooth_part;
    amount = mix(film * .4f, 1.f, smooth_part);
    rough = mix(.09f, .0005f + q[23] * .004f, smooth_part);
    own = 1 - .35f * smooth_part;
  }
  float3 w = normalize(n + float3(-wave.x - drops.x, 0, -wave.y - drops.y));
  float facing = clamp(dot(w, view) + .35f * sqrt(rough), .02f, 1.f);
  float back = amount * (.02f + .98f * pow(1 - facing, 5.f) * (1 - min(sqrt(rough), .35f)));
  float3 r = w * (2 * dot(w, view)) - view;
  // Where the waves are too fine to see, the faces turned to the eye mirror
  // a higher part of the sky.
  // Faces turned away mirror other waves, which are darker.
  float sees = .4f + .6f * smoothstep(-.14f, .04f, r.y), lift = .02f + .5f * rough;
  r.y = .5f * (r.y + sqrt(r.y * r.y + lift)) + .5f * sqrt(rough);
  r = normalize(r);
  float2 cw = clear_way(m, depth, p, r);
  float open = cw.x * sees;
  float3 sky_r = sky_seen(q, r);
  float3 refl_land = dark * mix(.75f, 1.35f, smoothstep(0.f, 14.f, cw.y)) + sky_r * (.14f * smoothstep(2.f, 18.f, cw.y));
  float3 light = (sky_r * open + refl_land * (1 - open)) * back;
  float up = dot(w, sun);
  if (up > 0) {
    float3 h = normalize(sun + view);
    float c = clamp(dot(w, h), 0.f, 1.f), a = .0012f + 2 * rough, e = 1 - c * c + a * c * c;
    light = light + beam * (amount * (.02f + .98f * pow(1 - clamp(dot(view, h), 0.f, 1.f), 5.f)) * min(8.f, a / (4 * e * e * max(max(up, dot(w, view)), .1f))));
  }
  // Specular reflections of nearby streetlights and lit windows on wet roads and water.
  int lwide = int(q[29]);
  if (lwide > 0 && amount > .05f) {
    int lx = int(floor(p.x / q[30])), lz = int(floor(p.z / q[30]));
    if (lx >= 0 && lz >= 0 && lx < lwide && lz < lwide) {
      int lcell = int(q[31]) + (lz * lwide + lx) * 16;
      float3 p0 = p + n * .2f;
      for (int i = 0; i < 16; ++i) {
        int k = int(q[lcell + i]);
        if (k == 0) break;
        float3 lp = float3(q[k], q[k + 1], q[k + 2]);
        float3 to = lp - p;
        float d = dot(to, to), reach = q[k + 3] * q[k + 3];
        if (d >= reach || to.y <= .1f) continue;
        float far = sqrt(d + .01f), fade = 1 - d * d / (reach * reach);
        float3 ldir = to * (1.f / far);
        float lup = dot(w, ldir);
        if (lup <= 0) continue;
        float3 h = normalize(ldir + view);
        float c = clamp(dot(w, h), 0.f, 1.f), a = .006f + 2 * rough, e = 1 - c * c + a * c * c;
        float spec = amount * (.02f + .98f * pow(1 - clamp(dot(view, h), 0.f, 1.f), 5.f)) * min(6.f, a / (4 * e * e * max(max(lup, dot(w, view)), .1f)));
        if (q[k + 14] > 0) spec = spec * sends(-(q[k + 10] * to.x + q[k + 11] * to.y + q[k + 12] * to.z) / far, q[k + 13], q[k + 14]);
        if (spec < .002f) continue;
        if (q[k + 18] > 0 && !in_room(q + k + 15, p)) continue;
        float vis = 1;
        if (q[k + 23] > 0) vis = table_clear(q, int(q[k + 23]), p, n, lp, q[k + 3]);
        else if (q[k + 18] <= 0 && d > 1.5f) vis = lamp_clear(m, depth, p0, lp);
        light = light + float3(q[k + 4], q[k + 5], q[k + 6]) * (spec * vis * fade * fade / (d + .5f));
      }
    }
  }
  return float4(light.x, light.y, light.z, own * (1 - back));
}
// Where a point falls in cascade k: texel x, texel y, depth.
static inline float3 in_cascade(device const float* sunmap, int k, float3 p) {
  int b = 4 + 16 * k;
  return float3(sunmap[b] * p.x + sunmap[b + 1] * p.y + sunmap[b + 2] * p.z + sunmap[b + 3],
                sunmap[b + 4] * p.x + sunmap[b + 5] * p.y + sunmap[b + 6] * p.z + sunmap[b + 7],
                sunmap[b + 8] * p.x + sunmap[b + 9] * p.y + sunmap[b + 10] * p.z + sunmap[b + 11]);
}
// How far inside cascade k a point lies: 1 at its middle, 0 where its filter
// would reach past the rim.
static inline float inside(device const float* sunmap, int k, float3 p) {
  float3 t = in_cascade(sunmap, k, p);
  float half_side = sunmap[1] * .5f;
  return 1 - max(abs(t.x - half_side), abs(t.y - half_side)) / (half_side - 6);
}
// Share of the sun reaching a point by cascade k: sixteen depth tests, smoothed
// over three texels. The point is moved off the surface by two texels and in
// depth by half of one, so that the far cascades do not stripe lit ground.
static inline float cascade_lit(device const float* sunmap, int k, float3 p, float3 n) {
  int size = int(sunmap[1]), b = 4 + 16 * k, at = 68 + k * size * size;
  float texel = sunmap[b + 13];
  float3 t = in_cascade(sunmap, k, p + n * (2 * texel));
  float z = t.z - .5f * texel / sunmap[b + 15];
  float gx = floor(t.x - .5f), gy = floor(t.y - .5f), tx = t.x - .5f - gx, ty = t.y - .5f - gy;
  float lit = 0;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      int x = int(gx) + i - 1, y = int(gy) + j - 1;
      float wx = i == 0 ? 1 - tx : i == 3 ? tx : 1, wy = j == 0 ? 1 - ty : j == 3 ? ty : 1;
      if (x < 0 || y < 0 || x >= size || y >= size || z <= sunmap[at + y * size + x]) lit += wx * wy;
    }
  return lit / 9;
}
// Share of the sun reaching a point. The nearest cascade that holds it is
// used; near its rim it passes into the next one.
static inline float sunlit(device const float* sunmap, float3 p, float3 n) {
  int count = int(sunmap[0]);
  for (int k = 0; k < count; ++k) {
    if (k == count - 1) return cascade_lit(sunmap, k, p, n);
    float e = inside(sunmap, k, p);
    if (e <= 0) continue;
    float lit = cascade_lit(sunmap, k, p, n);
    if (e >= sunmap[2]) return lit;
    return mix(cascade_lit(sunmap, k + 1, p, n), lit, e / sunmap[2]);
  }
  return 1;
}
// Whether the sun reaches a point, one test in the nearest cascade that holds
// it, two texels above the point.
static inline float sun_at(device const float* sunmap, float3 p) {
  int count = int(sunmap[0]), k = 0;
  if (count == 0) return 1;
  while (k + 1 < count && inside(sunmap, k, p) <= 0) ++k;
  int size = int(sunmap[1]), at = 68 + k * size * size;
  float3 t = in_cascade(sunmap, k, p + float3(0, 2 * sunmap[4 + 16 * k + 13], 0));
  int x = int(floor(t.x)), y = int(floor(t.y));
  return x < 0 || y < 0 || x >= size || y >= size || t.z <= sunmap[at + y * size + x] ? 1.f : 0.f;
}
// Share of the sun on the ground close by, from four steps away, read from the
// map of the scene from above (`m`, `depth`). Ground that stands over the place
// is passed over: its sunny top faces away.
static inline float glow(constant float* m, device const float* depth, device const float* sunmap, float3 p, float3 n) {
  int size = int(m[12]);
  if (size == 0 || int(sunmap[0]) == 0) return .5f;  // not known
  float texel = m[13];
  float3 at = p + n * (1.5f * texel);
  float qx = m[0] * at.x + m[1] * at.y + m[2] * at.z + m[3], qy = m[4] * at.x + m[5] * at.y + m[6] * at.z + m[7];
  float qz = m[8] * at.x + m[9] * at.y + m[10] * at.z + m[11];
  float sum = 0, known = 0;
  for (int k = 0; k < 4; ++k) {
    float dx = k == 0 ? 2.f : k == 1 ? -2.f : 0.f, dz = k == 2 ? 2.f : k == 3 ? -2.f : 0.f;
    int x = int(floor(qx + dx / texel)), y = int(floor(qy + dz / texel));
    if (x < 0 || y < 0 || x >= size || y >= size) continue;
    float deep = depth[y * size + x];
    if (deep >= 1) continue;  // nothing there
    float rise = (qz - deep) * m[15], below = 1 - smoothstep(1.f, 3.f, rise);
    sum += sun_at(sunmap, float3(p.x + dx, at.y + rise + .05f, p.z + dz)) * below;
    known += below;
  }
  return known > .01f ? sum / known : 0;
}

// Materials: `mat` holds roughness, metal, sheen and specular, 0..1 each.
// Roughness is perceptual (its square is the width of the microfacet lobe);
// metal turns the colour into the colour of the reflection; sheen is the grey
// rim of cloth, fur and dust, as rough as the surface; specular is the
// strength of the reflection of a dielectric with index of refraction 1.5.
// With no specular, no metal and no sheen a surface reflects as plain matte.
static inline float pow5(float x) {
  float y = x * x;
  return y * y * x;
}
// Directional albedo of sheen of colour 1, from the table at q[13].
static inline float sheen_albedo(device const float* q, float c, float rough) {
  int at = int(q[13]);
  if (at == 0) return 0;
  float x = sqrt(clamp(c, 0.f, 1.f)) * 31, y = clamp(rough, 0.f, 1.f) * 31;
  int i = min(int(x), 30), j = min(int(y), 30);
  float fx = x - float(i), fy = y - float(j);
  int a = at + j * 32 + i;
  return mix(mix(q[a], q[a + 1], fx), mix(q[a + 32], q[a + 33], fx), fy);
}
// Share of the light that the reflection of a dielectric with 4% at normal
// incidence takes, as a weight on its strength at grazing minus that at normal
// incidence.
static inline float fresnel_fit(float c, float alpha) {
  float a2 = alpha * alpha, edge = pow5(1 - c), span = c + 3.5f * alpha;
  return edge * span / (span + a2 * (12 + 38 * (edge + alpha)));
}
static inline float charlie_l(float x, float alpha) {
  float t = (1 - alpha) * (1 - alpha);
  return mix(21.5473f, 25.3245f, t) / (1 + mix(3.82987f, 3.32435f, t) * pow(x, mix(.19823f, .16801f, t))) + mix(-1.97760f, -1.27393f, t) * x +
         mix(-4.32054f, -4.85967f, t);
}
static inline float charlie_lambda(float c, float alpha) {
  return abs(c) < .5f ? exp(charlie_l(c, alpha)) : exp(2 * charlie_l(.5f, alpha) - charlie_l(1 - c, alpha));
}
// Light a surface sends towards `v` of what falls on it from `l`, as a share of
// that light when it falls square on: pi times the BRDF times the cosine.
// Microfacets with the GGX distribution and height-correlated Smith masking;
// the matte part keeps what the reflection leaves; sheen with the Charlie
// distribution.
static inline float3 reflected(device const float* q, float3 pigment, float4 mat, float3 n, float3 v, float3 l) {
  float nl = clamp(dot(n, l), 0.f, 1.f);
  if (nl <= 0) return float3(0, 0, 0);
  float nv = max(dot(n, v), .001f);
  float3 h = normalize(l + v);
  float nh = clamp(dot(n, h), 0.f, 1.f), lh = clamp(dot(h, l), 0.f, 1.f), nh2 = nh * nh;
  float r = max(.072f, mat.x), alpha = r * r, a2 = alpha * alpha;
  float s = (1 - nh2) + nh2 * a2, d = a2 / (3.14159265f * s * s);
  float masking = .5f / max(.00001f, nl * sqrt(nv * nv * (1 - a2) + a2) + nv * sqrt(nl * nl * (1 - a2) + a2));
  float f0 = .04f * mat.w, w = pow5(1 - lh);
  float3 fr = mix(float3(1, 1, 1) * (f0 + (mat.w - f0) * w), pigment + (float3(1, 1, 1) - pigment) * w, mat.y);
  float left = (1 - f0) - (mat.w - f0) * fresnel_fit(min(nl, nv), alpha);
  float3 base = pigment * ((1 - mat.y) * left / 3.14159265f) + fr * (masking * d);
  if (mat.z > 0) {
    float inv = 1 / alpha;
    float sd = (2 + inv) * pow(max(0.f, 1 - nh2), inv * .5f) / 6.28318531f;
    float light = pow(charlie_lambda(nl, alpha), 1 + 2 * pow(1 - nl, 8.f));
    float sv = 1 / ((1 + charlie_lambda(nv, alpha) + light) * 4 * nv);
    float ev = sheen_albedo(q, nv, mat.x), el = sheen_albedo(q, nl, mat.x);
    float sheen = sd * sv / max(1.f, max(ev, el)) / max(nl, 1e-5f);
    base = float3(1, 1, 1) * (mat.z * sheen) + base * max(0.f, min(1 - mat.z * ev, 1 - mat.z * el));
  }
  return base * (nl * 3.14159265f);
}
// Light of a surface: its colour `pigment`, material `mat`, normal `n`, way to
// the eye `v`. `beam` is the sunlight falling square on it from `sun`; `sky`
// and `thrown` the light from the open sky and from what hides it, of which
// `sees` is open; `lamps` what lamps cast on it.
static inline float3 surface_light(device const float* q, float3 pigment, float4 mat, float3 n, float3 v, float3 sun, float3 beam, float3 sky, float3 thrown,
                                   float sees, float3 lamps) {
  float nv = max(dot(n, v), .001f), r = max(.072f, mat.x), alpha = r * r, f0 = .04f * mat.w;
  float kept = (1 - mat.y) * ((1 - f0) - (mat.w - f0) * fresnel_fit(nv, alpha));
  float up = (n.y * .5f + .5f) * sees;
  float3 ambient = (sky * up + thrown * (1 - up)) * .62f;
  float3 c = pigment * (ambient + lamps) * kept;
  if (mat.y > 0 || mat.w > 0) {
    // What lies in the mirror direction, weighed over the lobe.
    float3 m = n * (2 * dot(n, v)) - v;
    float um = (m.y * .5f + .5f) * sees;
    float3 seen = (sky * um + thrown * (1 - um)) * .62f;
    float ax = -min(mat.x, 1.f) + 1, ay = -.0275f * mat.x + .0425f, az = -.572f * mat.x + 1.04f, aw = .022f * mat.x - .04f;
    float k = min(ax * ax, exp2(-9.28f * nv)) * ax + ay, ea = -1.04f * k + az, eb = 1.04f * k + aw;
    float3 fr = mix(float3(f0, f0, f0), pigment, mat.y);
    c = c + seen * (fr * ea + float3(1, 1, 1) * (mix(mat.w, 1.f, mat.y) * eb));
  }
  if (mat.z > 0) {
    float e = sheen_albedo(q, nv, mat.x);
    c = c * max(0.f, 1 - mat.z * e) + ambient * (mat.z * e);
  }
  return c + reflected(q, pigment, mat, n, v, sun) * beam;
}

// Loose dry matter: sand that the wind has combed, snow that it has pressed.
// A fold is a train of ripples, x its height and y its slope along the wind:
// long and hollow to windward, short and steep to leeward. `blur` is how far
// a pixel reaches in radians; the crests round off with it.
static inline float2 fold(float phase, float blur) {
  float s = sin(phase), c = cos(phase), soft = blur * blur, crest = sqrt(1.005f - c + soft);
  return float2(sqrt(.82f + soft) - crest - .37f * s, -.5f * s / crest - .37f * c);
}
// The normal of the ground at p with the ripples too small for its mesh, and
// how much lighter or darker they leave it. `loose` is the share of such matter,
// `snow` how much of it is snow. The wind forms them across itself; where it
// turns, crests of two neighbouring directions run into each other and fork.
static inline float4 combed(device const float* q, float3 p, float3 n, float3 view, float away, float loose, float snow) {
  float foot = away * q[27] / sqrt(max(dot(n, view), .05f));
  float broad = 1 - smoothstep(.10f, .42f, foot), fine = 1 - smoothstep(.012f, .055f, foot);
  // On a steep face the grains slide, and nothing is combed into it.
  float much = loose * smoothstep(.72f, .86f, n.y);
  if (much * broad <= 0) return float4(n.x, n.y, n.z, 0);
  float part = .39269908f, turn = q[15] / part + .5f, near = floor(turn);
  float bank = lumpy(p * .37f) - .5f, bow = lumpy(p * .83f + float3(17, 5, 31)) - .5f, curl = lumpy(p * 2.9f) - .5f;
  float share = smoothstep(-.12f, .12f, (turn - near - .5f) * 1.3f + bow * .9f + curl * .25f);
  float ax = cos((near - .5f) * part), az = sin((near - .5f) * part), bx = cos((near + .5f) * part), bz = sin((near + .5f) * part);
  // Part of what snow sends back comes off single crystals, see glitter.
  float dx = mix(ax, bx, share), dz = mix(az, bz, share), sx = 0, sz = 0, tone = -.16f * snow;
  // Folds of a metre and more under all.
  float2 drift = fold(2.3f * ((ax + bx) * p.x + (az + bz) * p.z) + 7 * bank + 3 * bow, 4.6f * foot);
  float lies = broad * (.35f + .65f * smoothstep(-.2f, .2f, bank)) * mix(.10f, .07f, snow);
  sx += lies * drift.y * dx;
  sz += lies * drift.y * dz;
  tone += lies * .55f * drift.x;
  if (fine > 0) {
    // Ripples a hand wide, two trains of them mixed as waves are.
    float warp = 5.5f * bow + 2.6f * curl, one = 41 * (ax * p.x + az * p.z) + warp, two = 41 * (bx * p.x + bz * p.z) + warp + 3 * bank;
    float c = mix(cos(one), cos(two), share), s = mix(sin(one), sin(two), share), power = c * c + s * s, even = 1 / sqrt(.008f + .992f * power);
    float soft = 1681 * foot * foot, crest = sqrt(max(1.006f - c * even, 0.f) + soft);
    float rip = fine * (.35f + .65f * power) * (.45f + .55f * smoothstep(-.3f, .15f, bank + .5f * curl)) * (1 - .94f * snow);
    float slope = rip * .27f * (-.5f * s * even / crest - .34f * c * even);
    sx += slope * dx;
    sz += slope * dz;
    tone += rip * .085f * (sqrt(.82f + soft) - crest - .34f * s * even);
    // Grains, finer than which all runs into one.
    float bits = 1 - smoothstep(.002f, .012f, foot);
    if (bits > 0) tone += bits * mix(.16f, .05f, snow) * (lumpy(p * 210.f) - .5f + .6f * (lumpy(p * 97.f) - .5f));
  }
  float keep = much / sqrt(1 + 2.8f * (sx * sx + sz * sz));
  float3 up = normalize(float3(n.x - sx * keep * n.y, n.y, n.z - sz * keep * n.y));
  return float4(up.x, up.y, up.z, tone * much);
}
// Light that the faces of ice crystals throw at the eye, for sunlight of one:
// each cell holds one crystal, turned its own way for good, so that single
// ones light up and go out as the eye moves. A spot smaller than a pixel is
// spread over it and as much weaker.
static inline float crystals(float3 p, float3 middle, float cells, float foot) {
  float wide = foot * cells;
  if (wide >= .8f) return 0;
  // Askew, or level ground could run along the walls of the cells.
  float x = p.x * cells, y = (p.y + .31f * p.x + .17f * p.z) * cells, z = p.z * cells, fx = floor(x), fy = floor(y), fz = floor(z);
  float a = lattice(int(fx), int(fy), int(fz)), b = fract(a * 409.f), c = fract(a * 6229.f), d = fract(a * 91127.f);
  float3 off = float3(x - fx - .5f - .43f * (b - .5f), y - fy - .5f - .43f * (c - .5f), z - fz - .5f - .43f * (a - .5f));
  float3 face = float3(a - .5f, b - .5f, c - .5f);
  float turned = abs(dot(face, middle)) / sqrt(max(dot(face, face), 1e-6f)), size = .132f + .097f * d, area = size * size;
  float spread = min(.078f, area + .55f * wide * wide), spot = 1 - smoothstep(0, spread, dot(off, off));
  spot *= mix(.28f + 2.16f * spot * spot, 1, smoothstep(.04f, .2f, wide));
  return pow(turned, 21.f) * spot * area / spread * (1 - smoothstep(.4f, .8f, wide));
}
// `cloud` is the share of sunlight let down; what comes through cloud is spread
// out and makes no sparks.
static inline float glitter(device const float* q, float3 p, float3 n, float3 view, float3 sun, float away, float cloud) {
  float foot = away * q[27] / sqrt(max(dot(n, view), .05f));
  float3 middle = normalize(view + sun);
  // From farther off only the greater crystals tell; sizes pass into each other.
  float level = clamp(log(.25f / max(foot, 1e-6f)) * 1.442695f, 1.f, 7.5f), whole = floor(level), cells = exp2(whole);
  float far = 1 - smoothstep(.03f, .16f, foot);
  return 40 * far * smoothstep(.55f, .95f, cloud) * sqrt(max(0.f, dot(n, sun))) * mix(crystals(p, middle, cells, foot), crystals(p, middle, cells * 2, foot), level - whole);
}
// How much of loose matter of a colour is snow: sand holds back the blue.
static inline float snowy(float3 own) { return smoothstep(.55f, .8f, own.z / max(own.x, 1e-3f)); }
)
