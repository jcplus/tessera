// The march through the cloud voxels, written once in the language the CPU and
// Metal compilers share. The part of clouds.comp between the marks is its twin for
// Vulkan.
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

// Light that has gone from droplet to droplet many times before it leaves a
// cloud: a small network, taught by paths traced through clouds, reads what a
// ray has met. Three groups of four go in, see bounced(); x is sunlight and y
// light of the sky and the ground.
static inline float4 rectified(float4 v) { return float4(max(v.x, 0.f), max(v.y, 0.f), max(v.z, 0.f), max(v.w, 0.f)); }
static inline float2 indirect(float4 f0, float4 f1, float4 f2) {
  float4 a0 = rectified(float4(-1.09779f, -.348178f, -.704458f, -.374953f) + float4(.0674423f, 3.80118f, 2.812f, 4.65962f) * f0.x
      + float4(.584846f, -.634405f, .711132f, -.522824f) * f0.y + float4(1.03f, 1.11329f, 1.14353f, .752546f) * f0.z
      + float4(.0494704f, .0369591f, .0475809f, -.729997f) * f0.w + float4(-.00107728f, .0225456f, -.0437094f, -.302118f) * f1.x
      + float4(-.729063f, .521504f, -.737881f, -.333418f) * f1.y + float4(.0215639f, .0258305f, -.0647182f, .4552f) * f1.z
      + float4(3.48262f, 1.34436f, -.0364419f, -.237044f) * f1.w + float4(-.0757233f, -.0722531f, .381655f, -.157894f) * f2.x
      + float4(.100159f, -.118428f, -.207507f, .341313f) * f2.y + float4(-.219904f, -.0106114f, -.195287f, -.133418f) * f2.z
      + float4(.339323f, -.0885101f, 1.53914f, .0992602f) * f2.w);
  float4 a1 = rectified(float4(-1.40106f, .281243f, .311234f, -2.3158f) + float4(.751594f, 2.00856f, .871491f, -.139106f) * f0.x
      + float4(.523878f, -.488099f, -.779669f, 1.68647f) * f0.y + float4(-.464508f, .557331f, 1.2179f, 2.31195f) * f0.z
      + float4(.618218f, .0597979f, -.0569331f, 1.6819f) * f0.w + float4(-.166156f, -.0138472f, .0812298f, .500055f) * f1.x
      + float4(4.35317f, 2.01837f, 1.50467f, -.355716f) * f1.y + float4(-.173642f, -.0872184f, .0499906f, -.395062f) * f1.z
      + float4(.340385f, .410747f, .50205f, -.308482f) * f1.w + float4(-.406339f, -.0785393f, .174247f, .57143f) * f2.x
      + float4(.46137f, .0306869f, -.210052f, .520908f) * f2.y + float4(1.53235f, .925447f, .323695f, -.643203f) * f2.z
      + float4(-1.67704f, -.664502f, -1.78779f, 1.9395f) * f2.w);
  float4 b0 = rectified(float4(-.285122f, .0294647f, -.151765f, -.206214f) + float4(-.236636f, -.194006f, .132946f, -.479608f) * a0.x
      + float4(-.277636f, .499054f, .415028f, -.330162f) * a0.y + float4(.280625f, .240518f, .183871f, -.453699f) * a0.z
      + float4(.0872347f, -.420459f, .0146281f, -.212987f) * a0.w + float4(-.116055f, -.582887f, .301805f, .140769f) * a1.x
      + float4(-.417771f, .690171f, .100624f, -.374081f) * a1.y + float4(.119279f, -.312274f, .200063f, -.363523f) * a1.z
      + float4(.0183279f, .0985846f, .243848f, -.481879f) * a1.w);
  float4 b1 = rectified(float4(.200901f, -.0602735f, -.208505f, .0253154f) + float4(.316944f, .162663f, .134702f, -.36615f) * a0.x
      + float4(-.419106f, -.260287f, -.356465f, .932521f) * a0.y + float4(-.654172f, .0762942f, .183307f, .342152f) * a0.z
      + float4(1.02407f, .00491754f, -.184179f, -1.02569f) * a0.w + float4(.208484f, .272256f, -.0811536f, -.0980911f) * a1.x
      + float4(-.00930809f, .395869f, -.460797f, .200981f) * a1.y + float4(-.331735f, .0721249f, -.155776f, -.694417f) * a1.z
      + float4(.461325f, .096687f, .145007f, .253654f) * a1.w);
  float4 s = rectified(float4(.243904f, .315497f, 0.f, 0.f) + float4(-.148843f, -.214735f, 0.f, 0.f) * b0.x
      + float4(.277798f, .187509f, 0.f, 0.f) * b0.y + float4(.229957f, -.131518f, 0.f, 0.f) * b0.z
      + float4(-.0380888f, .0368275f, 0.f, 0.f) * b0.w + float4(-.793029f, -.0162793f, 0.f, 0.f) * b1.x
      + float4(-.0885031f, .297115f, 0.f, 0.f) * b1.y + float4(-.155461f, .252921f, 0.f, 0.f) * b1.z
      + float4(.81784f, -.0699907f, 0.f, 0.f) * b1.w);
  return float2(s.x * s.x, s.y * s.y);
}
// What a ray has met on its way, each summed by how much of it still shows:
// how far the sun gets four ways over, and how dense the cloud is there, a
// step towards the sun and a step before; how high in the layer; and the light
// that the cloud overhead lets down.
struct Met { float4 open; float3 dense; float high; float roof; };
static inline float2 bounced(Met m, float shown, float mu, float sunward) {
  float k = 1 / max(shown, 1e-4f), high = m.high * k;
  float3 d = m.dense * k;
  float cover = .19f * d.x + .21f * d.y + .09f * d.z;
  float2 v = indirect(float4(m.open.y * k, m.open.z * k, m.open.w * k * (1 - .42f * cover), .14f + .25f * cover),
                      float4(.48f * d.x, mix(.13f, .86f, high), sqrt(max(0.f, .5f - .5f * mu)), clamp(sunward, .13f, .735f)),
                      float4(.31f * (d.x - d.y), .24f * (d.z - d.x), .32f * (high - .35f), cover));
  return float2(.42f * m.open.x * k + .85f * (.14f + .13f * high) * v.x, (1.35f + .5f * high) * m.roof * k * v.y);
}

// Light of the cloud towards the eye, and the share of the sky it hides.
static inline float4 march(constant Air& a, device const uint* cells, device const uint* noise, uint pixel) {
  float px = float(pixel % uint(a.view[0])) + .5f, py = float(pixel / uint(a.view[0])) + .5f;
  float3 eye = three(a.eye), sun = three(a.sun);
  float3 ray = normalize(three(a.look) + three(a.side) * (px / a.view[0] * 2 - 1) + three(a.rise) * (1 - py / a.view[1] * 2));
  if (ray.y < .004f) return float4(0, 0, 0, 0);
  float mu = dot(ray, sun), jitter = fract(52.9829189f * fract(dot(float2(px, py), float2(.06711056f, .00583715f))));
  float t = max(0.f, (a.tile[3] - eye.y) / ray.y), end = (a.tile[3] + a.form[0] - eye.y) / ray.y;
  float level = sqrt(ray.x * ray.x + ray.z * ray.z), haze = exp(-t * level / a.view[2]);
  if (end <= t || haze < .01f) return float4(0, 0, 0, 0);
  end = min(end, t + 30000);
  float first = min(.45f * mix(lobe(mu, .75f), lobe(mu, -.15f), .4f), 3.2f);
  // Steps grow with distance, as a pixel does.
  float least = clamp(a.form[0] / a.grid[1] * .5f, 10.f, 40.f);
  t += jitter * max(least, t * .006f);
  float3 gained = float3(0, 0, 0);
  // The network was taught on clouds about thirteen free paths deep.
  float left = 1, before = 0, scale = min(1.f, 13 / (a.form[0] * a.form[1]));
  Met met;
  met.open = float4(0, 0, 0, 0);
  met.dense = float3(0, 0, 0);
  met.high = 0; met.roof = 0;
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
    if (d <= .004f) before = 0;
    else {
      // Near the point the cloud is looked up in full, so that small lumps
      // shade each other; farther off the voxels have the sum.
      float next = dense_at(a, cells, noise, p + sun * 66), near = dense_at(a, cells, noise, p + sun * 18) * 36 + next * 60;
      float3 q = p + sun * 96;
      float beyond = q.y < a.tile[3] + a.form[0] ? voxel(a, cells, q).sun : 0;
      float deep = near * a.form[1] + beyond, high = clamp((p.y - a.tile[3]) / a.form[0], 0.f, 1.f);
      float3 light = three(a.sun_color) * (.62f * first * exp(-deep));
      // What lies in a hollow of the underside gets less from the ground.
      if (high < .4f) light = light + three(a.ground) * (.14f * (1 - 2.5f * high) * (1 - .8f * dense_at(a, cells, noise, p - float3(0, a.form[0] * .03f, 0))));
      // A flash lights the cloud from within, less through more of it.
      float3 off = p - three(a.flash);
      light = light + float3(.75f, .85f, 1.f) * (a.flash[3] / (1 + dot(off, off) / 360000.f));
      float kept = exp(-d * a.form[1] * ds);
      float seen = left * (1 - kept), tau = deep * scale;
      gained = gained + light * seen;
      met.open = met.open + float4(exp(-1.64f * tau), 1 / (1 + tau), exp(-.55f * tau), exp(-.34f * tau)) * seen;
      met.dense = met.dense + float3(d, next, before) * seen;
      met.high += high * seen;
      met.roof += seen / (1 + .018f * s.up);
      before = d;
      left *= kept;
    }
    t += ds;
  }
  if (left < 1) {
    float2 b = bounced(met, 1 - left, mu, sun.y);
    gained = gained + (three(a.sun_color) * b.x + three(a.sky) * b.y) * (1 - left);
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
