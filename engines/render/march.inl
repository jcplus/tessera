// The march through the cloud voxels, written once in the language the CPU and
// Metal compilers share. clouds.comp is its twin for Vulkan.
CLOUD_MARCH(
struct Sample { float dense; float sun; float up; float clear; };

static inline float3 three(constant float* p) { return float3(p[0], p[1], p[2]); }
static inline int wrapped(int i, int n) { i = i % n; return i < 0 ? i + n : i; }

static inline Sample voxel(constant Air& a, device const uint* cells, float3 p) {
  int n = int(a.grid[0]), up = int(a.grid[1]);
  float gx = (p.x - a.tile[0]) / a.tile[2] * a.grid[0] - .5f;
  float gz = (p.z - a.tile[1]) / a.tile[2] * a.grid[0] - .5f;
  float gy = clamp((p.y - a.tile[3]) / a.form[0] * a.grid[1] - .5f, 0.f, a.grid[1] - 1.001f);
  float fx = floor(gx), fy = floor(gy), fz = floor(gz);
  float tx = gx - fx, ty = gy - fy, tz = gz - fz;
  int x0 = wrapped(int(fx), n), z0 = wrapped(int(fz), n), y0 = int(fy);
  int x1 = x0 + 1 == n ? 0 : x0 + 1, z1 = z0 + 1 == n ? 0 : z0 + 1;
  Sample s;
  s.dense = 0; s.sun = 0; s.up = 0;
  s.clear = float(cells[(y0 * n + z0) * n + x0] >> 24);
  if (s.clear > 2) return s;
  for (int k = 0; k < 8; ++k) {
    int x = (k & 1) != 0 ? x1 : x0, y = (k & 2) != 0 ? min(y0 + 1, up - 1) : y0, z = (k & 4) != 0 ? z1 : z0;
    float w = ((k & 1) != 0 ? tx : 1 - tx) * ((k & 2) != 0 ? ty : 1 - ty) * ((k & 4) != 0 ? tz : 1 - tz) / 255;
    uint c = cells[(y * n + z) * n + x];
    s.dense += w * float(c & 255u);
    s.sun += w * float((c >> 8) & 255u);
    s.up += w * float((c >> 16) & 255u);
  }
  // Depths are stored as roots, to keep thin cloud exact.
  s.sun = s.sun * s.sun * 256;
  s.up = s.up * s.up * 256;
  return s;
}

static inline float lumps(constant Air& a, device const uint* noise, float3 p) {
  int n = int(a.grid[2]);
  p = p * a.grid[2];
  float fx = floor(p.x), fy = floor(p.y), fz = floor(p.z);
  float tx = p.x - fx, ty = p.y - fy, tz = p.z - fz;
  int x0 = wrapped(int(fx), n), y0 = wrapped(int(fy), n), z0 = wrapped(int(fz), n);
  int x1 = x0 + 1 == n ? 0 : x0 + 1, y1 = y0 + 1 == n ? 0 : y0 + 1, z1 = z0 + 1 == n ? 0 : z0 + 1;
  float v = 0;
  for (int k = 0; k < 8; ++k) {
    int x = (k & 1) != 0 ? x1 : x0, y = (k & 2) != 0 ? y1 : y0, z = (k & 4) != 0 ? z1 : z0;
    v += ((k & 1) != 0 ? tx : 1 - tx) * ((k & 2) != 0 ? ty : 1 - ty) * ((k & 4) != 0 ? tz : 1 - tz) * float(noise[(y * n + z) * n + x]);
  }
  return v / 255;
}

// Noise eats into the thin rim of a cloud and leaves its core. Ice is smooth.
static inline float eroded(constant Air& a, device const uint* noise, float3 p, float dense) {
  if (dense <= 0) return 0;
  if (dense > .996f) return 1;
  float3 q = float3(p.x - a.tile[0], p.y - a.tile[3], p.z - a.tile[1]) * (1 / a.form[3]);
  float eaten = a.form[2] * (1 - .62f * lumps(a, noise, q) - .38f * lumps(a, noise, q * 3.1f));
  eaten = eaten * (1 - .85f * smoothstep(a.sun[3] - .12f, a.sun[3] + .04f, (p.y - a.tile[3]) / a.form[0]));
  return clamp((dense - eaten) / (1 - eaten), 0.f, 1.f);
}
static inline float dense_at(constant Air& a, device const uint* cells, device const uint* noise, float3 p) {
  if (p.y < a.tile[3] || p.y > a.tile[3] + a.form[0]) return 0;
  return eroded(a, noise, p, voxel(a, cells, p).dense);
}

static inline float lobe(float mu, float g) { return (1 - g * g) / pow(max(1 + g * g - 2 * g * mu, 1e-4f), 1.5f); }

// Metres a ray may go on when the nearest cloud is `clear` voxels off.
static inline float free_path(constant Air& a, float3 ray, float clear) {
  float across = max(abs(ray.x), abs(ray.z)) * a.grid[0] / a.tile[2], up = abs(ray.y) * a.grid[1] / a.form[0];
  return (clear - 2) / max(max(across, up), 1e-6f);
}

// Light of the cloud towards the eye, and the share of the sky it hides.
static inline float4 march(constant Air& a, device const uint* cells, device const uint* noise, uint pixel) {
  float px = float(pixel % uint(a.view[0])) + .5f, py = float(pixel / uint(a.view[0])) + .5f;
  float3 eye = three(a.eye), sun = three(a.sun);
  float3 ray = normalize(three(a.look) + three(a.side) * (px / a.view[0] * 2 - 1) + three(a.rise) * (1 - py / a.view[1] * 2));
  if (ray.y < .004f) return float4(0, 0, 0, 0);
  float t = max(0.f, (a.tile[3] - eye.y) / ray.y), end = (a.tile[3] + a.form[0] - eye.y) / ray.y;
  float level = sqrt(ray.x * ray.x + ray.z * ray.z), haze = exp(-t * level / a.view[2]);
  if (end <= t || haze < .01f) return float4(0, 0, 0, 0);
  end = min(end, t + 30000);
  float mu = dot(ray, sun);
  float first = min(.45f * mix(lobe(mu, .75f), lobe(mu, -.15f), .4f), 3.2f), second = .35f * mix(lobe(mu, .4f), lobe(mu, -.08f), .4f);
  // Steps grow with distance, as a pixel does.
  float least = clamp(a.form[0] / a.grid[1] * .5f, 10.f, 40.f), jitter = 52.9829189f * fract(dot(float2(px, py), float2(.06711056f, .00583715f)));
  jitter = fract(jitter);
  t += jitter * max(least, t * .006f);
  float3 gained = float3(0, 0, 0);
  float left = 1;
  int most = int(a.grid[3]);
  for (int i = 0; i < most && t < end && left > .02f; ++i) {
    float3 p = eye + ray * t;
    float ds = max(least, t * .006f) * (2 - left);  // coarser where little still shows
    Sample s = voxel(a, cells, p);
    if (s.clear > 2) {
      t += max(ds, free_path(a, ray, s.clear));
      continue;
    }
    float d = eroded(a, noise, p, s.dense);
    if (d > .004f) {
      // Near the point the cloud is looked up in full, so that small lumps
      // shade each other; farther off the voxels have the sum.
      float near = dense_at(a, cells, noise, p + sun * 18) * 36 + dense_at(a, cells, noise, p + sun * 66) * 60;
      float3 q = p + sun * 96;
      float beyond = q.y < a.tile[3] + a.form[0] ? voxel(a, cells, q).sun : 0;
      float deep = near * a.form[1] + beyond, high = clamp((p.y - a.tile[3]) / a.form[0], 0.f, 1.f);
      float direct = first * exp(-deep) + second * exp(-.3f * deep) + .7f / (1 + .1125f * deep);
      float3 light = three(a.sun_color) * (.62f * direct) + three(a.sky) * (.07f + .48f / (1 + .1125f * s.up));
      // What lies in a hollow of the underside gets less from the ground.
      if (high < .4f) light = light + three(a.ground) * (.14f * (1 - 2.5f * high) * (1 - .8f * dense_at(a, cells, noise, p - float3(0, a.form[0] * .03f, 0))));
      // A flash lights the cloud from within, less through more of it.
      float3 off = p - three(a.flash);
      light = light + float3(.75f, .85f, 1.f) * (a.flash[3] / (1 + dot(off, off) / 360000.f));
      float kept = exp(-d * a.form[1] * ds);
      gained = gained + light * (left * (1 - kept));
      left *= kept;
    }
    t += ds;
  }
  float hidden = clamp((1 - left) / .98f, 0.f, 1.f);
  return float4(gained.x, gained.y, gained.z, 0) * (haze * hidden / max(1 - left, 1e-4f)) + float4(0, 0, 0, hidden * haze);
}

// Depth of cloud along the sun over a point of the cloud base.
static inline float depth_towards_sun(constant Air& a, device const uint* cells, device const uint* noise, float3 p) {
  float3 sun = three(a.sun);
  float most = a.form[0] / sun.y, ds = max(most / 64, 15.f), t = ds * .5f, sum = 0;
  for (int i = 0; i < 96 && t < most; ++i) {
    float3 q = p + sun * t;
    Sample s = voxel(a, cells, q);
    if (s.clear > 2) {
      t += max(ds, free_path(a, sun, s.clear));
      continue;
    }
    sum += eroded(a, noise, q, s.dense) * ds;
    t += ds;
  }
  return sum * a.form[1];
}
)
