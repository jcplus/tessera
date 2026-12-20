// Water on surfaces and mist over the land, written once in the language the
// CPU and Metal compilers share. The part of raster.comp between the marks is
// its twin for Vulkan; tests/run.py compares them.
// `q` is the table laid out in around.hpp.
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
  float high = q[6] + 3, from = 0, to = len;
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
    if (thick <= 0 || p.y > top + 3) continue;
    float out_x = max(max(-p.x, p.x - wide), 0.f), out_z = max(max(-p.z, p.z - wide), 0.f);
    thick = thick * (1 - smoothstep(0.f, rim, sqrt(out_x * out_x + out_z * out_z))) * smoothstep(-4.f, -1.f, p.y - land);
    // Its upper side is heaped by the air that drags over it.
    float3 s = float3(p.x - q[11], p.y * 2.2f, p.z - q[12]);
    float lump = .65f * lumpy(s * .036f) + .35f * lumpy(s * .12f);
    float below = top + (lump - .5f) * 5 - p.y;
    float dense = thick * smoothstep(-.8f, 1.8f, below) * (.4f + 1.2f * lump);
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
// scene from above. 1: free.
static inline float clear_way(constant float* m, device const float* depth, float3 p, float3 r) {
  int size = int(m[12]);
  if (size == 0) return 1;
  float t = .6f, open = 1;
  for (int i = 0; i < 20 && open > 0; ++i) {
    float3 w = p + r * t;
    float x = m[0] * w.x + m[1] * w.y + m[2] * w.z + m[3], y = m[4] * w.x + m[5] * w.y + m[6] * w.z + m[7];
    float z = m[8] * w.x + m[9] * w.y + m[10] * w.z + m[11];
    if (x < 0 || y < 0 || x >= m[12] || y >= m[12] || z < 0) return open;
    // The edge of what is far is soft, as ripples blur it.
    float under = (z - depth[int(y) * size + int(x)]) * m[15] - .25f - m[13];
    open = min(open, max(1 - smoothstep(0.f, .12f * t, under), smoothstep(40.f, 80.f, t)));
    t *= 1.3f;
  }
  return open;
}

// Light of the lamps about a point on what lies there.
static inline float3 lamplight(device const float* q, float3 p, float3 n) {
  float3 sum = float3(0, 0, 0);
  int wide = int(q[29]);
  if (wide == 0) return sum;
  int x = int(floor(p.x / q[30])), z = int(floor(p.z / q[30]));
  if (x < 0 || z < 0 || x >= wide || z >= wide) return sum;
  int cell = int(q[31]) + (z * wide + x) * 16;
  for (int i = 0; i < 16; ++i) {
    int k = int(q[cell + i]);
    if (k == 0) return sum;
    float3 to = float3(q[k] - p.x, q[k + 1] - p.y, q[k + 2] - p.z);
    float d = dot(to, to), reach = q[k + 3] * q[k + 3];
    if (d >= reach) continue;
    float far = sqrt(d + .01f), fade = 1 - d * d / (reach * reach);
    float3 face = float3(q[k + 7], q[k + 8], q[k + 9]);
    float gets = max((dot(n, to) / far + .12f) / 1.12f, 0.f);
    if (dot(face, face) > .5f) gets = gets * max(-dot(face, to) / far, 0.f);
    sum = sum + float3(q[k + 4], q[k + 5], q[k + 6]) * (gets * fade * fade / (d + .5f));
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
  float open = clear_way(m, depth, p, r) * sees;
  float3 light = (sky_seen(q, r) * open + dark * (1 - open)) * back;
  float up = dot(w, sun);
  if (up > 0) {
    float3 h = normalize(sun + view);
    float c = clamp(dot(w, h), 0.f, 1.f), a = .0012f + 2 * rough, e = 1 - c * c + a * c * c;
    light = light + beam * (amount * (.02f + .98f * pow(1 - clamp(dot(view, h), 0.f, 1.f), 5.f)) * min(8.f, a / (4 * e * e * max(max(up, dot(w, view)), .1f))));
  }
  return float4(light.x, light.y, light.z, own * (1 - back));
}
)
