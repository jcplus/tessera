// Cloud voxels: their shape, their light, the march and the shade they cast.
#include "clouds.hpp"
#include "tessera/kernel/shading.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace tessera::render {
namespace {

namespace laws {
using namespace shared;
#define constant const
#define device
#define CLOUD_MARCH(...) __VA_ARGS__
#include "march.inl"
#undef CLOUD_MARCH
#undef constant
#undef device
}  // namespace laws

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

// Rounded lumps in three sizes, stirred, repeating in all directions, as bytes.
const std::vector<uint32_t>& lump_noise() {
  static const std::vector<uint32_t> noise = [] {
    const int n = kNoise;
    std::vector<float> lumps(size_t(n) * n * n), stir(lumps.size()), v(lumps.size());
    auto cell = [n](int x, int y, int z) { return (size_t(y & (n - 1)) * n + size_t(z & (n - 1))) * n + size_t(x & (n - 1)); };
    for (int y = 0; y < n; ++y)
      for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x) {
          double sum = 0, part = .6;
          for (int cells = 4, o = 0; o < 3; ++o, cells *= 2, part *= .5) {
            const double k = double(cells) / n;
            sum += part * billow(x * k, y * k, z * k, cells, uint32_t(o + 1));
          }
          lumps[cell(x, y, z)] = float(sum);
          // Smooth in y as well: two sheets of noise, one fading into the next.
          double deep = 0;
          for (int cells = 6, o = 0; o < 2; ++o, cells *= 2) {
            const double up = double(y) / n * cells, f = eased(up - std::floor(up));
            const uint32_t at = uint32_t(up), next = (at + 1) % uint32_t(cells);
            auto sheet = [&](uint32_t k) { return swell(double(x) / n * cells, double(z) / n * cells, cells, cells, 500 + 40 * uint32_t(o) + k); };
            deep += (o ? .4 : .6) * (sheet(at) * (1 - f) + sheet(next) * f);
          }
          stir[cell(x, y, z)] = float(deep);
        }
    // The curl of a field has no sources: it folds the lumps like eddies
    // without squeezing them.
    float lo = 1e9f, hi = -1e9f;
    for (int y = 0; y < n; ++y)
      for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x) {
          auto a = [&](int i, int j, int k) { return double(stir[cell(x + i, y + j, z + k)]); };
          auto b = [&](int i, int j, int k) { return double(stir[cell(x + i + 23, y + j + 41, z + k + 11)]); };
          auto c = [&](int i, int j, int k) { return double(stir[cell(x + i + 47, y + j + 19, z + k + 37)]); };
          const double k = 11;
          const double qx = x + k * (c(0, 1, 0) - c(0, -1, 0) - b(0, 0, 1) + b(0, 0, -1)), qy = y + k * (a(0, 0, 1) - a(0, 0, -1) - c(1, 0, 0) + c(-1, 0, 0)),
                       qz = z + k * (b(1, 0, 0) - b(-1, 0, 0) - a(0, 1, 0) + a(0, -1, 0));
          const int i = int(std::floor(qx)), j = int(std::floor(qy)), l = int(std::floor(qz));
          double sum = 0;
          for (int e = 0; e < 8; ++e)
            sum += (e & 1 ? qx - i : 1 - qx + i) * (e & 2 ? qy - j : 1 - qy + j) * (e & 4 ? qz - l : 1 - qz + l) * lumps[cell(i + (e & 1), j + (e >> 1 & 1), l + (e >> 2))];
          const size_t at = cell(x, y, z);
          v[at] = float(sum), lo = std::min(lo, v[at]), hi = std::max(hi, v[at]);
        }
    std::vector<uint32_t> out(v.size());
    for (size_t i = 0; i < v.size(); ++i) out[i] = uint32_t(std::lround((v[i] - lo) / (hi - lo) * 255));
    return out;
  }();
  return noise;
}

}  // namespace

void Clouds::build(const std::string& type, double cover, uint32_t seed, double toward) {
  const CloudKind& kind = cloud_kind(type);
  const int n = kAcross;
  const std::vector<float> field = cloud_columns(kind, cover, seed, n);
  dense_.assign(size_t(n) * n * kUp, 0);
  const auto& noise = lump_noise();
  Air a = air_;
  a.grid[2] = kNoise;
  const double lump = kind.heaped ? kind.tile / std::round(kind.tile / (2.2 * air_.form[0])) : kind.tile / 6;
  const bool storm = type == "cumulonimbus", rainy = type == "nimbostratus", sheet = type == "stratus" || rainy;
  const double cell = kind.tile / n, wx = std::cos(toward), wz = std::sin(toward);
  auto at = [&](double x, double z) {
    const double i = std::floor(x), j = std::floor(z), u = x - i, w = z - j;
    auto wrap = [n](double k) { return size_t(((int(k) % n) + n) % n); };
    const size_t x0 = wrap(i), x1 = wrap(i + 1), z0 = wrap(j) * size_t(n), z1 = wrap(j + 1) * size_t(n);
    return (field[z0 + x0] * (1 - u) + field[z0 + x1] * u) * (1 - w) + (field[z1 + x0] * (1 - u) + field[z1 + x1] * u) * w;
  };
  // Where a tower reaches the layer that stops it, its ice spreads, farthest
  // down the wind: 1 over the tower .. 0 at the rim.
  std::vector<float> crown;
  const double most = std::max(.05, double(*std::max_element(field.begin(), field.end())));
  if (storm) {
    struct Reach {
      int x, z;
      float cost;
    };
    std::vector<Reach> reach;
    const int wide = int(11000 / cell);
    for (int j = -wide; j <= wide; ++j)
      for (int i = -wide; i <= wide; ++i) {
        const double along = (i * wx + j * wz) * cell, side = (j * wx - i * wz) * cell;
        const double far = std::hypot(along / (along > 0 ? 10400 : 3000), side / (3000 + .22 * std::max(0.0, along)));
        if (far < 1) reach.push_back({i, j, float(far)});
      }
    crown.assign(field.size(), 0);
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const float power = float(clamp((field[size_t(z) * n + x] / most - .55) / .3, 0, 1));
        if (power <= 0) continue;
        for (const Reach& r : reach) {
          float& to = crown[size_t((z + r.z + n) % n) * n + size_t((x + r.x + n) % n)];
          to = std::max(to, power - r.cost);
        }
      }
  }
  const int rough = std::max(8, int(kind.tile / 700)), fine = rough * 5 / 2;
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      const double u = (x + .5) / n, v = (z + .5) / n;
      const double over = field[size_t(z) * n + x], top_out = storm ? crown[size_t(z) * n + x] : 0;
      if (!storm && over <= -.12) continue;
      // The underside of cloud that rain falls from is uneven.
      const double uneven = storm || sheet ? .62 * swell(u * rough, v * rough, rough, rough, seed + 311) + .38 * swell(u * fine, v * fine, fine, fine, seed + 313) : 0;
      const double broad = sheet ? eased((swell(u * 9, v * 9, 9, 9, seed + 317) - .25) / .5) : 0, ragged = eased((uneven - .3) / .4);
      double fibre = 0;
      if (top_out > 0)
        for (int k = -3; k <= 3; ++k) fibre += swell(u * 50 + k * .6 * wx, v * 50 + k * .6 * wz, 50, 50, seed + 331) / 7;
      for (int y = 0; y < kUp; ++y) {
        const double h = (y + .5) / kUp;
        const float b = laws::lumps(a, noise.data(), {float(u * kind.tile / lump), float(h * air_.form[0] / lump), float(v * kind.tile / lump)});
        double d = 0;
        if (storm) {
          // The wind aloft is stronger: the tower leans. Its sides boil out
          // and in, in heaps of a few hundred metres and more.
          const float c = laws::lumps(a, noise.data(), {float(u * kind.tile / lump * 2 + .4), float(h * air_.form[0] / lump * 2 + .2), float(v * kind.tile / lump * 2 + .7)});
          const double heap = .45 * b + .55 * c - .5, lean = 2600 * h * h / cell, push = 1500 * heap / cell;
          const double s = at(x - lean * wx + push * (c - b), z - lean * wz + push) + heap * (.12 + .5 * h) * most + .45 * most * top_out * eased((h - .5) / .35);
          if (s > 0) {
            const double top = .12 + .8 * std::pow(std::min(1.0, s / (.7 * most)), .5) + heap * .34;
            d = std::min((top - h) / .16, (.93 - h) / .05 + .5) * std::min(1.0, s / (.18 * most));
            d = std::min(d, (h - .1 * (uneven - .3) * (1 - .6 * std::min(1.0, s / most))) / .05 + .3);
          }
          if (top_out > 0) {  // flat above, sloping up to the rim below, drawn out in fibres
            const double out = clamp(top_out + .9 * (fibre - .5) + .5 * heap, 0, 1), floor = .91 - .24 * std::pow(out, 1.4);
            d = std::max(d, std::min({1.0, (h - floor) / .07 + .2, (.92 + .03 * heap - h) / .03 + .5}) * (.12 + .88 * eased(out / .55)) * std::min(1.0, top_out / .08));
          }
        } else {
          const double s = over + (b - .5) * .2;
          if (s <= 0) continue;
          if (kind.heaped) {
            const double top = .16 + .84 * std::sqrt(std::min(1.0, s)) + (b - .55) * .5;
            d = (top - h) / .28 * std::min(1.0, s / .12);
          } else if (sheet) {
            // Thinner and thicker parts let more and less light through. Below
            // the base hang rags that the damp air under it has made.
            const double low = rainy ? .04 + .26 * uneven : .05 + .3 * uneven, high = .95 - .3 * broad;
            d = std::min((h - low) / .07 + .5, (high - h) / .1 + .5) * (.08 + .6 * broad * broad + .32 * ragged) * std::min(1.0, s / .12);
            if (h < low + .05) d = std::max(d, .75 * clamp((b - .62 + .5 * (uneven - .5) + .8 * (h - low)) / .12, 0, 1));
          } else {
            const double swollen = std::min(1.0, s / .3), middle = .45, half = .5 * std::sqrt(swollen) * (.7 + .6 * b);
            d = std::min(1.0, (half - std::fabs(h - middle)) / .12) * std::min(1.0, s / .12);
          }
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
  beams_.resize(layer), beams_mean_ = 0;
  for (size_t i = 0; i < layer; ++i) beams_[i] = std::exp(-.5f * sun[i]), beams_mean_ += beams_[i] / double(layer);
  auto byte = [](double v) { return uint32_t(std::lround(clamp(v, 0, 1) * 255)); };
  sent_.reset();
  cells_.resize(dense_.size());
  for (size_t i = 0; i < cells_.size(); ++i)
    cells_[i] = byte(dense_[i]) | byte(std::sqrt(sun[i] / 256)) << 8 | byte(std::sqrt(up[i] / 256)) << 16 | uint32_t(clear_[i]) << 24;
}

double Clouds::beam(double x, double y, double z) const {
  const int n = kAcross;
  const double up = std::max(0.0, air_.tile[3] - y), cell = air_.tile[2] / n;
  const double gx = (x + air_.sun[0] / air_.sun[1] * up - air_.tile[0]) / cell - .5, gz = (z + air_.sun[2] / air_.sun[1] * up - air_.tile[1]) / cell - .5;
  const double i = std::floor(gx), j = std::floor(gz), u = gx - i, v = gz - j;
  auto at = [n](double k) { return size_t(((int(std::fmod(k, n)) % n) + n) % n); };
  const size_t x0 = at(i), x1 = at(i + 1), z0 = at(j) * size_t(n), z1 = at(j + 1) * size_t(n);
  return (beams_[z0 + x0] * (1 - u) + beams_[z0 + x1] * u) * (1 - v) + (beams_[z1 + x0] * (1 - u) + beams_[z1 + x1] * u) * v - beams_mean_;
}

void Clouds::prepare(const Context& ctx, const float sun[3], const float sun_color[3], const float sky[3], const float ground[3]) {
  on_ = false;
  auto ws = ctx.records.find("weather.state");
  if (ws == ctx.records.end() || !ws->second.is_object()) return;
  const Json& c = ws->second.get("clouds");
  if (!c.is_object() || !c.flag("visible", true)) return;
  const double cover = cloud_cover(c.num("cover", 0));
  if (cover < .02) return;
  on_ = true;
  const std::string type = c.text("type", "");
  const CloudKind& kind = cloud_kind(type);
  const uint32_t seed = uint32_t(c.num("seed", 0));
  auto set = [](float to[4], double x, double y, double z, double w) { to[0] = float(x), to[1] = float(y), to[2] = float(z), to[3] = float(w); };
  // A sun near the horizon would shine through the whole tile.
  const double lift = std::max<double>(sun[1], .08), flat = std::sqrt(std::max(1e-9, (1 - lift * lift) / std::max(1e-9, double(sun[0]) * sun[0] + double(sun[2]) * sun[2])));
  const double level = sun[0] * sun[0] + sun[2] * sun[2] > 1e-9 ? flat : 0;
  set(air_.sun, sun[0] * level, level > 0 ? lift : 1, sun[2] * level, type == "cumulonimbus" ? .7 : 9);
  set(air_.sun_color, sun_color[0], sun_color[1], sun_color[2], 0), set(air_.sky, sky[0], sky[1], sky[2], 0), set(air_.ground, ground[0], ground[1], ground[2], 0);
  const Json &flash = ws->second.get("flash"), &top = flash.get("top");
  if (flash.is_object() && top.size() == 3) set(air_.flash, top[0].number(), top[1].number(), top[2].number(), .8 * flash.num("cloud", 0));
  else set(air_.flash, 0, 0, 0, 0);
  const Json& gone = c.get("offset");
  const double base = std::max(50.0, c.num("base", 1000)), thick = std::max(50.0, std::round(c.num("thickness", 500) / 50) * 50);
  set(air_.tile, gone.size() == 2 ? std::fmod(gone[0].number(), kind.tile) : 0, gone.size() == 2 ? std::fmod(gone[1].number(), kind.tile) : 0, kind.tile, base);
  set(air_.form, thick, kind.extinction, kind.erosion, kind.detail);
  set(air_.grid, kAcross, kUp, kNoise, 400);
  // Tall clouds stand out of the haze.
  set(air_.view, 1, 1, base * 10 + 4000 + 2 * std::max(0.0, thick - 3000), 0);
  const int turn = type == "cumulonimbus" ? int(std::lround(ws->second.num("wind_dir", 0) / (M_PI / 8))) : 0;  // which way storms lean
  const std::string shape = std::string(kind.name) + " " + std::to_string(cover) + " " + std::to_string(thick) + " " + std::to_string(seed) + " " + std::to_string(turn);
  const std::string lit = std::to_string(std::round(air_.sun[0] * 50)) + " " + std::to_string(std::round(air_.sun[2] * 50));
  if (shape != shape_) build(kind.name, cover, seed, turn * M_PI / 8), shape_ = shape, lit_.clear();
  if (lit != lit_) light(), lit_ = lit;
}

size_t Clouds::over(const View& v, const std::vector<float>& rgba, std::vector<float>& behind, bool use_gpu, bool reuse) const {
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

  // When reusing consecutive frames, reproject the previous cloud layer and
  // march a 2x2 checkerboard quarter of rays fresh each frame (plus disoccluded pixels).
  std::vector<float> seen(size_t(w) * h * 4, 0);
  std::vector<uint8_t> reused(size_t(w) * h, 0);
  const bool can_reuse = reuse && prev_w_ == w && prev_h_ == h && prev_lit_ == lit_ && prev_gpu_ == use_gpu &&
                         prev_seen_.size() == seen.size() && std::fabs(air.tile[3] - prev_air_.tile[3]) < 1.f;
  if (can_reuse) {
    frame_ = (frame_ + 1) & 3u;
    double c0[3] = {prev_air_.side[0], prev_air_.side[1], prev_air_.side[2]};
    double c1[3] = {prev_air_.rise[0], prev_air_.rise[1], prev_air_.rise[2]};
    double c2[3] = {prev_air_.look[0], prev_air_.look[1], prev_air_.look[2]};
    double m[9] = {c0[0], c1[0], c2[0], c0[1], c1[1], c2[1], c0[2], c1[2], c2[2]};
    double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (std::fabs(det) > 1e-9) {
      double inv[9] = {
          (m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
          (m[5] * m[6] - m[3] * m[8]) / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
          (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det,
      };
      const double y_mid = double(air.tile[3]) + .35 * double(air.form[0]);
      const double drift_x = double(air.tile[0]) - double(prev_air_.tile[0]);
      const double drift_z = double(air.tile[1]) - double(prev_air_.tile[1]);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          size_t idx = size_t(y) * w + x;
          if (!wanted[idx] || ((x & 1) + 2 * (y & 1)) == int(frame_)) continue;
          double u = (x + .5) / w * 2 - 1, vv = 1 - (y + .5) / h * 2;
          double dx = air.look[0] + u * air.side[0] + vv * air.rise[0];
          double dy = air.look[1] + u * air.side[1] + vv * air.rise[1];
          double dz = air.look[2] + u * air.side[2] + vv * air.rise[2];
          double dl = std::sqrt(dx * dx + dy * dy + dz * dz);
          if (dl < 1e-9) continue;
          dx /= dl, dy /= dl, dz /= dl;
          double t = dy > .015 ? (y_mid - air.eye[1]) / dy : 20000.0;
          if (t <= 0) t = 20000.0;
          double qx = air.eye[0] + dx * t - drift_x - prev_air_.eye[0];
          double qy = air.eye[1] + dy * t - prev_air_.eye[1];
          double qz = air.eye[2] + dz * t - drift_z - prev_air_.eye[2];
          double ax = inv[0] * qx + inv[1] * qy + inv[2] * qz;
          double ay = inv[3] * qx + inv[4] * qy + inv[5] * qz;
          double az = inv[6] * qx + inv[7] * qy + inv[8] * qz;
          if (az <= 1e-4) continue;
          double px = (ax / az * .5 + .5) * w - .5, py = (.5 - ay / az * .5) * h - .5;
          int x0 = int(std::floor(px)), y0 = int(std::floor(py));
          if (x0 < 0 || y0 < 0 || x0 + 1 >= w || y0 + 1 >= h) continue;
          size_t k00 = size_t(y0) * w + x0, k10 = k00 + 1, k01 = k00 + w, k11 = k01 + 1;
          if (!prev_valid_[k00] || !prev_valid_[k10] || !prev_valid_[k01] || !prev_valid_[k11]) continue;
          double fx = px - x0, fy = py - y0;
          for (int c = 0; c < 4; ++c) {
            double a0 = prev_seen_[k00 * 4 + c] * (1 - fx) + prev_seen_[k10 * 4 + c] * fx;
            double a1 = prev_seen_[k01 * 4 + c] * (1 - fx) + prev_seen_[k11 * 4 + c] * fx;
            seen[idx * 4 + c] = float(a0 * (1 - fy) + a1 * fy);
          }
          reused[idx] = 1;
        }
    }
  }

  // In blocks, so that rays worked on together look at the same cloud.
  std::vector<uint32_t> pixels;
  for (int by = 0; by < h; by += 16)
    for (int bx = 0; bx < w; bx += 16)
      for (int y = by; y < std::min(h, by + 16); ++y)
        for (int x = bx; x < std::min(w, bx + 16); ++x)
          if (wanted[size_t(y) * w + x] && !reused[size_t(y) * w + x]) pixels.push_back(uint32_t(y * w + x));

  const auto& noise = lump_noise();
  if (!pixels.empty()) {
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
        const auto c = laws::march(air, cells_.data(), noise.data(), p);
        float* to = &seen[size_t(p) * 4];
        to[0] = c.x, to[1] = c.y, to[2] = c.z, to[3] = c.w;
      }
    }
  }
  if (reuse) {
    prev_seen_ = seen;
    prev_valid_ = wanted;
    prev_air_ = air;
    prev_lit_ = lit_;
    prev_w_ = w, prev_h_ = h, prev_gpu_ = use_gpu;
  }
  if (pixels.empty() && !can_reuse) return 0;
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
      const float deep = laws::depth_towards_sun(air_, cells_.data(), lump_noise().data(), {float(x0 + x * texel), float(base), float(z0 + z * texel)});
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
