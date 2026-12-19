// Cloud voxels: their shape, their light, the march and the shade they cast.
#include "clouds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace tessera::render {
namespace {

// The few names of the shading language the march is written in.
namespace shared {
using uint = uint32_t;
using std::abs, std::exp, std::floor, std::max, std::min, std::pow, std::sqrt;
struct float2 {
  float x, y;
  float2(float a, float b) : x(a), y(b) {}
};
struct float3 {
  float x, y, z;
  float3(float a, float b, float c) : x(a), y(b), z(c) {}
};
struct float4 {
  float x, y, z, w;
  float4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {}
};
inline float3 operator+(float3 a, float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline float3 operator-(float3 a, float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float3 operator*(float3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float4 operator+(float4 a, float4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline float4 operator*(float4 a, float k) { return {a.x * k, a.y * k, a.z * k, a.w * k}; }
inline float dot(float2 a, float2 b) { return a.x * b.x + a.y * b.y; }
inline float dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float3 normalize(float3 a) { return a * (1 / std::sqrt(dot(a, a))); }
inline float clamp(float v, float lo, float hi) { return min(max(v, lo), hi); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float fract(float v) { return v - std::floor(v); }
#define constant const
#define device
#define CLOUD_MARCH(...) __VA_ARGS__
#include "march.inl"
#undef CLOUD_MARCH
#undef constant
#undef device
}  // namespace shared

const std::string& metal() {
  static const std::string source = std::string(R"(
#include <metal_stdlib>
using namespace metal;
struct Air { float eye[4], look[4], side[4], rise[4], sun[4], sun_color[4], sky[4], ground[4], tile[4], form[4], grid[4], view[4], flash[4]; };
)") +
#define CLOUD_MARCH(...) #__VA_ARGS__
#include "march.inl"
#undef CLOUD_MARCH
                                    R"(
kernel void march_clouds(uint id [[thread_position_in_grid]], constant Air& a [[buffer(0)]], device const uint* cells [[buffer(1)]],
                         device const uint* noise [[buffer(2)]], device const uint* pixels [[buffer(3)]], device float4* out [[buffer(4)]]) {
  out[id] = march(a, cells, noise, pixels[id]);
}
)";
  return source;
}

constexpr int kAcross = 192, kUp = 40, kNoise = 64, kReach = 12;

uint32_t mixed(uint32_t a, uint32_t b, uint32_t c, uint32_t seed) {
  uint32_t h = a * 374761393u + b * 668265263u + c * 2147483647u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u, h = (h ^ (h >> 16)) * 2654435761u;
  return h ^ (h >> 15);
}
double unit(uint32_t a, uint32_t b, uint32_t c, uint32_t seed) { return mixed(a, b, c, seed) / 4294967296.0; }

// 1 at scattered points, falling to 0 half way between them; repeats after
// `cells` in each direction.
double billow(double x, double y, double z, int cells, uint32_t seed) {
  const int i = int(std::floor(x)), j = int(std::floor(y)), k = int(std::floor(z));
  double best = 1;
  auto around = [cells](int v) { return uint32_t(((v % cells) + cells) % cells); };
  for (int c = -1; c <= 1; ++c)
    for (int b = -1; b <= 1; ++b)
      for (int a = -1; a <= 1; ++a) {
        const uint32_t h = mixed(around(i + a), around(j + b), around(k + c), seed);
        const double dx = i + a + (h & 1023) / 1023.0 - x, dy = j + b + (h >> 10 & 1023) / 1023.0 - y, dz = k + c + (h >> 20 & 1023) / 1023.0 - z;
        best = std::min(best, dx * dx + dy * dy + dz * dz);
      }
  return 1 - std::sqrt(best);
}

// Rounded lumps in three sizes, repeating in all directions, as bytes.
const std::vector<uint32_t>& lump_noise() {
  static const std::vector<uint32_t> noise = [] {
    const int n = kNoise;
    std::vector<float> v(size_t(n) * n * n);
    float lo = 1e9f, hi = -1e9f;
    size_t at = 0;
    for (int y = 0; y < n; ++y)
      for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x, ++at) {
          double sum = 0, part = .6;
          for (int cells = 4, o = 0; o < 3; ++o, cells *= 2, part *= .5) {
            const double k = double(cells) / n;
            sum += part * billow(x * k, y * k, z * k, cells, uint32_t(o + 1));
          }
          v[at] = float(sum), lo = std::min(lo, v[at]), hi = std::max(hi, v[at]);
        }
    std::vector<uint32_t> out(v.size());
    for (size_t i = 0; i < v.size(); ++i) out[i] = uint32_t(std::lround((v[i] - lo) / (hi - lo) * 255));
    return out;
  }();
  return noise;
}

// Smooth noise over the tile, 0..1 about .5.
double swell(double x, double z, int cells_x, int cells_z, uint32_t seed) {
  const double i = std::floor(x), j = std::floor(z), u = eased(x - i), v = eased(z - j);
  auto g = [&](int a, int b) { return unit(uint32_t(((int(i) + a) % cells_x + cells_x) % cells_x), uint32_t(((int(j) + b) % cells_z + cells_z) % cells_z), 7, seed); };
  return (g(0, 0) * (1 - u) + g(1, 0) * u) * (1 - v) + (g(0, 1) * (1 - u) + g(1, 1) * u) * v;
}

struct Kind {
  const char* name;
  double tile;        // metres before the sky repeats
  int swells_x, swells_z;  // clouds across a tile
  double cells;       // 0 drifts of cloud .. 1 separate round ones
  double rim;         // share of the range of noise over which a cloud rises to full height
  bool heaped;        // flat base and domed top, or a sheet
  double extinction;  // per metre
  double erosion;
  double detail;      // metres to a tile of the rim's lumps
};
const Kind kKinds[] = {
    {"stratus", 9000, 5, 5, 0, .5, false, .03, .25, 900},         {"nimbostratus", 16000, 6, 6, 0, .5, false, .02, .25, 1600},
    {"stratocumulus", 12000, 12, 12, .75, .35, false, .035, .6, 600}, {"altocumulus", 14000, 26, 26, .9, .35, false, .02, .5, 700},
    {"cumulus", 12000, 12, 12, .5, .75, true, .04, .7, 520},       {"cumulonimbus", 36000, 9, 9, .4, .7, true, .025, .7, 1600},
    {"cirrus", 40000, 4, 18, 0, .9, false, .0022, .7, 5000},
};
const Kind& kind_of(const std::string& type) {
  for (const Kind& k : kKinds)
    if (type == k.name) return k;
  return kKinds[2];
}

}  // namespace

void Clouds::build(const std::string& type, double cover, uint32_t seed) {
  const Kind& kind = kind_of(type);
  const int n = kAcross;
  // Strength of the cloud over each column, cut where the wanted share of the
  // sky stays clear.
  std::vector<float> field(size_t(n) * n);
  for (int z = 0, at = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++at) {
      const double u = (x + .5) / n, v = (z + .5) / n;
      double drift = 0, sum = 0, part = 1;
      for (int o = 0, a = kind.swells_x, b = kind.swells_z; o < 4; ++o, a *= 2, b *= 2, part *= .5)
        drift += part * swell(u * a, v * b, a, b, seed + uint32_t(o) * 31), sum += part;
      drift /= sum;
      // Round cells, pulled out of line by the drift.
      const double w = .6 * (drift - .5), round = kind.cells > 0 ? billow(u * kind.swells_x + w, 3.5, v * kind.swells_z - w, kind.swells_x, seed + 99) : 0;
      const double broad = swell(u * 3, v * 3, 3, 3, seed + 5);
      field[size_t(at)] = float(drift * (1 - kind.cells) + kind.cells * round + .25 * broad);
    }
  std::vector<float> sorted = field;
  std::sort(sorted.begin(), sorted.end());
  const double least = sorted.front(), most = sorted.back();
  const double cut = cover >= .995 ? least - 1 : sorted[size_t((1 - cover) * (sorted.size() - 1))], range = std::max(1e-6, (most - least) * kind.rim);

  dense_.assign(size_t(n) * n * kUp, 0);
  const auto& noise = lump_noise();
  Air a = air_;
  a.grid[2] = kNoise;
  const double lump = kind.heaped ? kind.tile / std::round(kind.tile / (2.2 * air_.form[0])) : kind.tile / 6;
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      const double over = (field[size_t(z) * n + x] - cut) / range;
      if (over <= -.12) continue;
      for (int y = 0; y < kUp; ++y) {
        const double h = (y + .5) / kUp;
        const float b = shared::lumps(a, noise.data(), {float((x + .5) / n * kind.tile / lump), float(h * air_.form[0] / lump), float((z + .5) / n * kind.tile / lump)});
        const double s = over + (b - .5) * .2;
        if (s <= 0) continue;
        double d;
        if (kind.heaped) {
          const double top = .16 + .84 * std::sqrt(std::min(1.0, s)) + (b - .55) * .5;
          d = (top - h) / .28 * std::min(1.0, s / .12);
        } else {
          const double swollen = std::min(1.0, s / .3), middle = .45, half = .5 * std::sqrt(swollen) * (.7 + .6 * b);
          d = std::min(1.0, (half - std::fabs(h - middle)) / .12) * std::min(1.0, s / .12);
        }
        dense_[(size_t(y) * n + size_t(z)) * n + x] = float(clamp(d, 0, 1));
      }
    }

  // Voxels to the nearest cloud, counted along the longest axis and no
  // farther than the reach: one axis after the other.
  const size_t size = dense_.size();
  clear_.assign(size, kReach + 1);
  for (size_t i = 0; i < size; ++i)
    if (dense_[i] >= .5f / 255) clear_[i] = 0;
  std::vector<uint8_t> from(size);
  auto spread = [&](int count, size_t stride, bool around) {
    from = clear_;
    const size_t block = stride * size_t(count);
    for (size_t start = 0; start < size; start += block)
      for (int i = 0; i < count; ++i)
        for (int k = -kReach; k <= kReach; ++k) {
          int j = i + k;
          if (around) j = (j + count) % count;
          if (j < 0 || j >= count || k == 0) continue;
          uint8_t* to = &clear_[start + size_t(i) * stride];
          const uint8_t* of = &from[start + size_t(j) * stride];
          const uint8_t off = uint8_t(std::abs(k));
          for (size_t m = 0; m < stride; ++m) to[m] = std::min(to[m], std::max(of[m], off));
        }
  };
  spread(n, 1, true), spread(n, size_t(n), true), spread(kUp, size_t(n) * n, false);
}

// Sums the cloud towards the sun and overhead, one layer after the other from
// the top, each reading the sum of the layer above where the ray comes from.
void Clouds::light() {
  const int n = kAcross;
  const size_t layer = size_t(n) * n;
  const double dy = air_.form[0] / kUp, cell = air_.tile[2] / n, sigma = air_.form[1];
  std::vector<float> sun(dense_.size(), 0), up(dense_.size(), 0);
  auto read = [n](const float* v, double x, double z) {
    const double i = std::floor(x), j = std::floor(z), u = x - i, w = z - j;
    auto at = [n](double k) { return size_t(((int(k) % n) + n) % n); };
    const size_t x0 = at(i), x1 = at(i + 1), z0 = at(j) * size_t(n), z1 = at(j + 1) * size_t(n);
    return (v[z0 + x0] * (1 - u) + v[z0 + x1] * u) * (1 - w) + (v[z1 + x0] * (1 - u) + v[z1 + x1] * u) * w;
  };
  const double sx = air_.sun[0] / air_.sun[1] * dy / cell, sz = air_.sun[2] / air_.sun[1] * dy / cell, path = dy / air_.sun[1] * sigma / 2;
  const double open = dy / cell;  // overhead light comes from a cone
  std::vector<float> above(layer), above_up(layer);
  for (int y = kUp - 1; y >= 0; --y) {
    const float* d = &dense_[size_t(y) * layer];
    const bool last = y == kUp - 1;
    if (!last)
      for (size_t i = 0; i < layer; ++i) {
        const float half = dense_[size_t(y + 1) * layer + i];
        above[i] = sun[size_t(y + 1) * layer + i] + half * float(path);
        above_up[i] = up[size_t(y + 1) * layer + i] + half * float(dy * sigma / 2);
      }
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const size_t i = size_t(z) * n + x;
        double s = 0, u = 0;
        if (!last) {
          s = read(above.data(), x + sx, z + sz);
          u = (read(above_up.data(), x + open, z) + read(above_up.data(), x - open, z) + read(above_up.data(), x, z + open) + read(above_up.data(), x, z - open)) / 4;
        }
        sun[size_t(y) * layer + i] = float(s + d[i] * path), up[size_t(y) * layer + i] = float(u + d[i] * dy * sigma / 2);
      }
  }
  auto byte = [](double v) { return uint32_t(std::lround(clamp(v, 0, 1) * 255)); };
  sent_.reset();
  cells_.resize(dense_.size());
  for (size_t i = 0; i < cells_.size(); ++i)
    cells_[i] = byte(dense_[i]) | byte(std::sqrt(sun[i] / 256)) << 8 | byte(std::sqrt(up[i] / 256)) << 16 | uint32_t(clear_[i]) << 24;
}

void Clouds::prepare(const Context& ctx, const float sun[3], const float sun_color[3], const float sky[3], const float ground[3]) {
  on_ = false;
  auto ws = ctx.records.find("weather.state");
  if (ws == ctx.records.end() || !ws->second.is_object()) return;
  const Json& c = ws->second.get("clouds");
  if (!c.is_object() || !c.flag("visible", true)) return;
  const double cover = std::round(clamp(c.num("cover", 0), 0, 1) * 50) / 50;
  if (cover < .02) return;
  on_ = true;
  const std::string type = c.text("type", "");
  const Kind& kind = kind_of(type);
  const uint32_t seed = uint32_t(c.num("seed", 0));
  auto set = [](float to[4], double x, double y, double z, double w) { to[0] = float(x), to[1] = float(y), to[2] = float(z), to[3] = float(w); };
  // A sun near the horizon would shine through the whole tile.
  const double lift = std::max<double>(sun[1], .08), flat = std::sqrt(std::max(1e-9, (1 - lift * lift) / std::max(1e-9, double(sun[0]) * sun[0] + double(sun[2]) * sun[2])));
  const double level = sun[0] * sun[0] + sun[2] * sun[2] > 1e-9 ? flat : 0;
  set(air_.sun, sun[0] * level, level > 0 ? lift : 1, sun[2] * level, 0);
  set(air_.sun_color, sun_color[0], sun_color[1], sun_color[2], 0), set(air_.sky, sky[0], sky[1], sky[2], 0), set(air_.ground, ground[0], ground[1], ground[2], 0);
  const Json &flash = ws->second.get("flash"), &top = flash.get("top");
  if (flash.is_object() && top.size() == 3) set(air_.flash, top[0].number(), top[1].number(), top[2].number(), .8 * flash.num("cloud", 0));
  else set(air_.flash, 0, 0, 0, 0);
  const Json& gone = c.get("offset");
  const double base = std::max(50.0, c.num("base", 1000)), thick = std::max(50.0, std::round(c.num("thickness", 500) / 50) * 50);
  set(air_.tile, gone.size() == 2 ? std::fmod(gone[0].number(), kind.tile) : 0, gone.size() == 2 ? std::fmod(gone[1].number(), kind.tile) : 0, kind.tile, base);
  set(air_.form, thick, kind.extinction, kind.erosion, kind.detail);
  set(air_.grid, kAcross, kUp, kNoise, 400);
  set(air_.view, 1, 1, base * 10 + 4000, 0);
  const std::string shape = std::string(kind.name) + " " + std::to_string(cover) + " " + std::to_string(thick) + " " + std::to_string(seed);
  const std::string lit = std::to_string(std::round(air_.sun[0] * 50)) + " " + std::to_string(std::round(air_.sun[2] * 50));
  if (shape != shape_) build(kind.name, cover, seed), shape_ = shape, lit_.clear();
  if (lit != lit_) light(), lit_ = lit;
}

size_t Clouds::over(const View& v, const std::vector<float>& rgba, std::vector<float>& behind, bool use_gpu) const {
  const int w = (v.w + v.scale - 1) / v.scale, h = (v.h + v.scale - 1) / v.scale;
  Air air = air_;
  for (int i = 0; i < 3; ++i) {
    // The coarse picture may reach past the fine one by part of a pixel.
    const double wide = double(w * v.scale) / v.w, tall = double(h * v.scale) / v.h;
    air.eye[i] = float(v.eye[i]), air.side[i] = float(v.side[i] * wide), air.rise[i] = float(v.rise[i] * tall);
    air.look[i] = float(v.look[i] + v.side[i] * (wide - 1) - v.rise[i] * (tall - 1));
  }
  air.view[0] = float(w), air.view[1] = float(h);
  // Only blocks that a pixel of open sky will read.
  std::vector<uint8_t> wanted(size_t(w) * h, 0);
  auto spot = [&](int x, int most) {
    const double g = (x + .5) / v.scale - .5, f = std::floor(g);
    return std::array<double, 3>{std::max(0.0, f), std::min(most - 1.0, f + 1), g - f};
  };
  for (int y = 0; y < v.h; ++y) {
    const auto sy = spot(y, h);
    for (int x = 0; x < v.w; ++x) {
      if (rgba[(size_t(y) * v.w + x) * 4 + 3] >= 1) continue;
      const auto sx = spot(x, w);
      for (int k = 0; k < 4; ++k) wanted[size_t(sy[k >> 1]) * w + size_t(sx[k & 1])] = 1;
    }
  }
  // In blocks, so that rays worked on together look at the same cloud.
  std::vector<uint32_t> pixels;
  for (int by = 0; by < h; by += 16)
    for (int bx = 0; bx < w; bx += 16)
      for (int y = by; y < std::min(h, by + 16); ++y)
        for (int x = bx; x < std::min(w, bx + 16); ++x)
          if (wanted[size_t(y) * w + x]) pixels.push_back(uint32_t(y * w + x));
  if (pixels.empty()) return 0;

  const auto& noise = lump_noise();
  std::vector<float> seen(size_t(w) * h * 4, 0);
  if (use_gpu) {
    std::string err;
    static std::shared_ptr<gpu::Program> program;
    if (!program) program = gpu::compile(metal(), &err, "clouds");
    if (!program) throw Error(err);
    auto sent = [](const void* data, size_t bytes) {
      auto b = gpu::buffer(bytes);
      std::memcpy(b->data, data, bytes);
      return b;
    };
    static const auto lumps = sent(noise.data(), noise.size() * 4);
    if (!sent_) sent_ = sent(cells_.data(), cells_.size() * 4);
    auto params = sent(&air, sizeof air);
    auto list = sent(pixels.data(), pixels.size() * 4), out = gpu::buffer(pixels.size() * 16);
    gpu::Batch batch;
    batch.dispatch(*program, "march_clouds", {params.get(), sent_.get(), lumps.get(), list.get(), out.get()}, pixels.size());
    batch.run();
    const float* r = static_cast<const float*>(out->data);
    for (size_t i = 0; i < pixels.size(); ++i) std::copy(r + i * 4, r + i * 4 + 4, &seen[size_t(pixels[i]) * 4]);
  } else {
    for (uint32_t p : pixels) {
      const auto c = shared::march(air, cells_.data(), noise.data(), p);
      float* to = &seen[size_t(p) * 4];
      to[0] = c.x, to[1] = c.y, to[2] = c.z, to[3] = c.w;
    }
  }
  for (int y = 0; y < v.h; ++y) {
    const auto sy = spot(y, h);
    for (int x = 0; x < v.w; ++x) {
      const size_t i = size_t(y) * v.w + x;
      if (rgba[i * 4 + 3] >= 1) continue;
      const auto sx = spot(x, w);
      double c[4] = {0, 0, 0, 0};
      for (int k = 0; k < 4; ++k) {
        const double part = (k & 1 ? sx[2] : 1 - sx[2]) * (k >> 1 ? sy[2] : 1 - sy[2]);
        const float* from = &seen[(size_t(sy[k >> 1]) * w + size_t(sx[k & 1])) * 4];
        for (int j = 0; j < 4; ++j) c[j] += part * from[j];
      }
      for (int j = 0; j < 3; ++j) behind[i * 3 + j] = float(behind[i * 3 + j] * (1 - c[3]) + c[j]);
    }
  }
  return pixels.size();
}

Clouds::Shade Clouds::shade(const double lo[3], const double hi[3]) const {
  Shade s;
  if (!on_ || hi[0] < lo[0]) return s;
  const double base = air_.tile[3], sx = air_.sun[0] / air_.sun[1], sz = air_.sun[2] / air_.sun[1];
  const double low = std::max(0.0, base - hi[1]), far = std::max(0.0, base - lo[1]);
  const double x0 = lo[0] + std::min(sx * low, sx * far), x1 = hi[0] + std::max(sx * low, sx * far);
  const double z0 = lo[2] + std::min(sz * low, sz * far), z1 = hi[2] + std::max(sz * low, sz * far);
  const int n = 160;
  const double texel = std::max({x1 - x0, z1 - z0, 1.0}) / (n - 1);
  const float window[4] = {float(x0), float(z0), float(texel), float(n)}, slant[4] = {float(base), float(sx), float(sz), 0};
  std::copy(window, window + 4, s.window), std::copy(slant, slant + 4, s.slant);
  s.light.resize(size_t(n) * n);
  for (int z = 0, i = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++i) {
      const float deep = shared::depth_towards_sun(air_, cells_.data(), lump_noise().data(), {float(x0 + x * texel), float(base), float(z0 + z * texel)});
      // What a cloud does not send back up still reaches the ground, spread out.
      s.light[size_t(i)] = 1 / (1 + .1125f * deep);
    }
  return s;
}

float Clouds::Shade::at(const float* p) const {
  const int n = int(window[3]);
  if (!n) return 1;
  const float up = std::max(0.f, slant[0] - p[1]);
  const float x = std::clamp((p[0] + slant[1] * up - window[0]) / window[2], 0.f, n - 1.001f), z = std::clamp((p[2] + slant[2] * up - window[1]) / window[2], 0.f, n - 1.001f);
  const int i = int(x), j = int(z);
  const float u = x - i, v = z - j;
  const float* a = &light[size_t(j) * n + i];
  return (a[0] * (1 - u) + a[1] * u) * (1 - v) + (a[n] * (1 - u) + a[n + 1] * u) * v;
}

}  // namespace tessera::render
