// Light in smoke and from flames, and the march that shows them.
#include "smoke.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "tessera/kernel/shading.hpp"

namespace tessera::render {
namespace {

#define FIELDS const float *k, const float *v, const float *s,
#define HERE k, v, s,
#define HELP static inline
namespace laws {
using namespace shared;
#define SMOKE_LAWS(...) __VA_ARGS__
#include "smoke.inl"
#undef SMOKE_LAWS
}  // namespace laws
#undef FIELDS
#undef HERE
#undef HELP

const std::string& metal() {
  static const std::string source = std::string(R"(
#include <metal_stdlib>
using namespace metal;
#define FIELDS constant float* k, device const float* v, device const float* s,
#define HELP static inline
)") +
#define SMOKE_LAWS(...) #__VA_ARGS__
#include "smoke.inl"
#undef SMOKE_LAWS
                                    R"(
kernel void march_smoke(uint id [[thread_position_in_grid]], constant float* k [[buffer(0)]], device const float* v [[buffer(1)]],
                        device const float* s [[buffer(2)]], device float4* out [[buffer(3)]]) {
  out[id] = seen_through(k, v, s, int(id));
}
)";
  return source;
}

constexpr float kSoot = .005f;  // 1/m for each kW/m3 that burns

// Sums the smoke from each cell towards a light, sheet after sheet away from
// it, each reading the sum of the sheet before where the ray comes from.
std::vector<float> towards(const Volume& v, const double light[3]) {
  int main = 0;
  for (int i = 1; i < 3; ++i)
    if (std::fabs(light[i]) > std::fabs(light[main])) main = i;
  const int a = (main + 1) % 3, b = (main + 2) % 3, step[3] = {1, v.n[0], v.n[0] * v.n[1]};
  const double da = light[a] / std::fabs(light[main]), db = light[b] / std::fabs(light[main]), path = v.cell * std::sqrt(1 + da * da + db * db) / 2;
  const bool up = light[main] > 0;
  std::vector<float> sum(v.cells.size() / 3, 0.f);
  for (int i = 0; i < v.n[main]; ++i) {
    const int at = up ? v.n[main] - 1 - i : i, before = up ? at + 1 : at - 1;
    for (int q = 0; q < v.n[b]; ++q)
      for (int p = 0; p < v.n[a]; ++p) {
        const int here = at * step[main] + q * step[b] + p * step[a];
        double s = v.cells[size_t(here) * 3] * path;
        if (i > 0) {
          const double x = p + da, y = q + db, fx = std::floor(x), fy = std::floor(y);
          for (int e = 0; e < 4; ++e) {
            const int m = int(fx) + (e & 1), n = int(fy) + (e >> 1);
            if (m < 0 || n < 0 || m >= v.n[a] || n >= v.n[b]) continue;
            const size_t from = size_t(before * step[main] + n * step[b] + m * step[a]);
            s += (e & 1 ? x - fx : 1 - x + fx) * (e >> 1 ? y - fy : 1 - y + fy) * (sum[from] + v.cells[from * 3] * path);
          }
        }
        sum[size_t(here)] = float(s);
      }
  }
  return sum;
}

}  // namespace

std::vector<const Volume*> Smoke::order(const std::vector<Volume>& volumes, const View& view) {
  std::vector<std::pair<double, const Volume*>> far;
  for (const Volume& v : volumes) {
    if (v.cells.size() != size_t(v.n[0]) * v.n[1] * v.n[2] * 3 || v.cells.empty()) continue;
    double d = 0;
    for (int i = 0; i < 3; ++i) d += (v.at[i] + v.n[i] * v.cell / 2 - view.eye[i]) * view.look[i];
    far.push_back({-d, &v});
  }
  std::stable_sort(far.begin(), far.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<const Volume*> out;
  for (const auto& f : far) out.push_back(f.second);
  return out;
}

// Pixels about the part of the box with anything in it.
std::vector<uint32_t> Smoke::covered(const Volume& v, const View& view) {
  int lo[3] = {v.n[0], v.n[1], v.n[2]}, hi[3] = {-1, -1, -1};
  for (int z = 0, c = 0; z < v.n[2]; ++z)
    for (int y = 0; y < v.n[1]; ++y)
      for (int x = 0; x < v.n[0]; ++x, c += 3) {
        if (v.cells[size_t(c)] < 1e-4f && v.cells[size_t(c) + 1] < .5f) continue;
        const int at[3] = {x, y, z};
        for (int i = 0; i < 3; ++i) lo[i] = std::min(lo[i], at[i] - 1), hi[i] = std::max(hi[i], at[i] + 2);
      }
  if (hi[0] < 0) return {};
  double sl = 0, rl = 0, x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
  for (int i = 0; i < 3; ++i) sl += view.side[i] * view.side[i], rl += view.rise[i] * view.rise[i];
  bool behind = false, before = false;
  for (int e = 0; e < 8; ++e) {
    double f = 0, r = 0, u = 0;
    for (int i = 0; i < 3; ++i) {
      const double d = v.at[i] + ((e >> i & 1) ? hi[i] : lo[i]) * v.cell - view.eye[i];
      f += d * view.look[i], r += d * view.side[i] / sl, u += d * view.rise[i] / rl;
    }
    if (f < .05) {
      behind = true;
      if (!view.parallel) continue;
    } else before = true;
    const double k = view.parallel ? 1 : 1 / f;
    x0 = std::min(x0, (r * k + 1) * view.w / 2), x1 = std::max(x1, (r * k + 1) * view.w / 2);
    y0 = std::min(y0, (1 - u * k) * view.h / 2), y1 = std::max(y1, (1 - u * k) * view.h / 2);
  }
  if (!before) return {};
  if (behind) x0 = y0 = 0, x1 = view.w, y1 = view.h;
  std::vector<uint32_t> out;
  const int left = int(clamp(x0 - 1, 0, view.w)), right = int(clamp(x1 + 2, 0, view.w)), top = int(clamp(y0 - 1, 0, view.h)), low = int(clamp(y1 + 2, 0, view.h));
  for (int y = top; y < low; ++y)
    for (int x = left; x < right; ++x) out.push_back(uint32_t(y) * uint32_t(view.w) + uint32_t(x));
  return out;
}

std::vector<float> Smoke::lighten(const Volume& v, const Lit& lit) {
  const size_t count = v.cells.size() / 3;
  std::vector<float> out(count * 8, 0.f);
  const double sun[3] = {lit.sun[0], lit.sun[1], lit.sun[2]}, above[4][3] = {{.5, 1, 0}, {-.5, 1, 0}, {0, 1, .5}, {0, 1, -.5}};
  const auto to_sun = towards(v, sun);
  std::vector<float> to_sky[4];
  for (int i = 0; i < 4; ++i) to_sky[i] = towards(v, above[i]);
  // The fire as one light, for the smoke above it.
  double power = 0, at[3] = {0, 0, 0};
  auto place = [&](size_t c, double p[3]) {
    const int i[3] = {int(c % size_t(v.n[0])), int(c / size_t(v.n[0]) % size_t(v.n[1])), int(c / (size_t(v.n[0]) * size_t(v.n[1])))};
    for (int k = 0; k < 3; ++k) p[k] = v.at[k] + (i[k] + .5) * v.cell;
  };
  double p[3];
  for (size_t c = 0; c < count; ++c) {
    const double kw = v.cells[c * 3 + 1] * v.cell * v.cell * v.cell;
    if (kw <= 0) continue;
    place(c, p), power += kw;
    for (int k = 0; k < 3; ++k) at[k] += kw * p[k];
  }
  if (power > 0)
    for (double& k : at) k /= power;
  // A flame thick with soot shines by its heat alone: how bright, as shown.
  const double full = 3 + 2.5 * (1 - lit.day);
  for (size_t c = 0; c < count; ++c) {
    float* to = &out[c * 8];
    const float dense = v.cells[c * 3], burns = v.cells[c * 3 + 1], warm = v.cells[c * 3 + 2];
    to[0] = dense;
    // Light scattered on and on gets deeper than the straight beam.
    to[1] = .72f * std::exp(-to_sun[c]) + .28f * std::exp(-.25f * to_sun[c]);
    float sky = 0;
    for (const auto& s : to_sky) sky += .25f * (.6f * std::exp(-s[c]) + .4f * std::exp(-.3f * s[c]));
    to[2] = sky;
    if (burns > 0) {
      const float share = burns / (burns + 60);  // smoke that still glows
      to[0] = dense * (1 - share), to[3] = kSoot * burns + dense * share;
      // Soot glows hotter than the mean of its cell. Red, green and blue of a
      // black body, against red at 1600 K.
      const double hot = 1380 + .5 * warm, red = std::exp(14388 / .61 * (1 / 1600.0 - 1 / hot));
      const double green = std::exp(14388 / .55 * (1 / 1600.0 - 1 / hot)) * .27, blue = std::exp(14388 / .465 * (1 / 1600.0 - 1 / hot)) * .034;
      to[4] = float(full * red * to[3]), to[5] = float(full * green * to[3]), to[6] = float(full * blue * to[3]);
    }
    if (power > 0 && dense > 0) {
      place(c, p);
      double far = 0;
      for (int k = 0; k < 3; ++k) far += (p[k] - at[k]) * (p[k] - at[k]);
      to[7] = float((1.02 - lit.day) * 2 * std::pow(power / 60, .4) / (4 * far / std::pow(power / 60, .4) + 4));
    }
  }
  return out;
}

size_t Smoke::draw(const Volume& v, const View& view, const Lit& lit, const Veil& veil, const Depth& depth, const std::vector<uint32_t>& pixels, std::vector<float>& picture, bool gpu) {
  float k[56] = {};
  for (int i = 0; i < 3; ++i) {
    k[i] = float(view.eye[i]), k[4 + i] = float(view.look[i]), k[8 + i] = float(view.side[i]), k[12 + i] = float(view.rise[i]);
    k[16 + i] = v.at[i], k[20 + i] = float(v.n[i]), k[24 + i] = lit.sun[i], k[28 + i] = lit.sun_color[i], k[32 + i] = .46f * lit.sky[i], k[36 + i] = .14f * lit.ground[i];
    k[44 + i] = veil.color[i], k[48 + i] = veil.share[i];
  }
  k[7] = view.parallel, k[11] = float(view.w), k[15] = float(view.h), k[19] = v.cell, k[23] = v.albedo, k[40] = 1, k[41] = .46f, k[42] = .14f, k[52] = v.risen, k[53] = kSoot * 150, k[54] = float(pixels.size());
  const auto cells = lighten(v, lit);
  std::vector<float> rays;
  for (uint32_t p : pixels) rays.insert(rays.end(), {float(p % uint32_t(view.w)), float(p / uint32_t(view.w)), depth[p]});
  auto lay = [&](size_t i, const float c[4]) {
    float* to = &picture[size_t(pixels[i]) * 3];
    for (int j = 0; j < 3; ++j) to[j] = to[j] * (1 - c[3]) + c[j];
  };
  if (gpu) {
    std::string err;
    static std::shared_ptr<gpu::Program> program;
    if (!program) program = gpu::compile(metal(), &err, "smoke");
    if (!program) throw Error(err);
    auto sent = [](const void* data, size_t bytes) {
      auto b = gpu::buffer(bytes);
      std::memcpy(b->data, data, bytes);
      return b;
    };
    auto params = sent(k, sizeof k), box = sent(cells.data(), cells.size() * 4), list = sent(rays.data(), rays.size() * 4), out = gpu::buffer(pixels.size() * 16);
    gpu::Batch batch;
    batch.dispatch(*program, "march_smoke", {params.get(), box.get(), list.get(), out.get()}, pixels.size());
    batch.run();
    for (size_t i = 0; i < pixels.size(); ++i) lay(i, static_cast<const float*>(out->data) + i * 4);
  } else {
    for (size_t i = 0; i < pixels.size(); ++i) {
      const auto c = laws::seen_through(k, cells.data(), rays.data(), int(i));
      const float four[4] = {c.x, c.y, c.z, c.w};
      lay(i, four);
    }
  }
  return pixels.size();
}

}  // namespace tessera::render
