// The ground as it is drawn: one point per grid sample, with its colour.
#include "tessera/kernel/ground.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/clip.hpp"

namespace tessera {

std::vector<float> face_relief(const Context& ctx) {
  const Channel* face = ctx.find("stone.face");
  if (!face || face->n != ctx.n || face->comps != 2) return {};
  const int n = ctx.n;
  std::vector<float> out(size_t(n) * n);
  for (size_t k = 0; k < out.size(); ++k) out[k] = std::max(0.f, face->data[k * 2]);
  if (const Channel* edge = ctx.find("settlement.edge"))
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const float* e = edge->cell(z * n + x);
        if (e[0] >= kBuried) out[size_t(z) * n + x] = 0;
        if (!e[1]) continue;
        for (int j = 0; j < 2; ++j)
          for (int i = 0; i < 2; ++i) out[size_t(std::min(n - 1, z + j)) * n + std::min(n - 1, x + i)] = 0;
      }
  return out;
}

Mesh ground_mesh(const Context& ctx, bool level) {
  const int n = ctx.n;
  const auto& h = ctx.find("terrain.height")->data;
  const Channel* cover = ctx.find("terrain.cover");
  const Channel* depth = ctx.find("hydro.depth");
  const Channel* snow = ctx.find("weather.snow");
  const Channel* spill = ctx.find("settlement.spill");  // earth and stones beside roads
  const Channel* sand = ctx.find("sand.depth");          // metres of loose sand
  const Channel* damp = ctx.find("sand.moisture");
  const Channel* wet = ctx.find("weather.wet");
  Mesh m;
  m.name = "terrain";
  m.positions.resize(size_t(n) * n * 3);
  m.colors.resize(m.positions.size());
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      int k = z * n + x;
      m.positions[k * 3] = float(x), m.positions[k * 3 + 1] = h[k], m.positions[k * 3 + 2] = float(z);
    }
  for (int z = 0; z + 1 < n; ++z)
    for (int x = 0; x + 1 < n; ++x) {
      uint32_t a = z * n + x, b = a + 1, c = a + n, d = c + 1;
      m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
    }
  m.compute_normals();
  for (int k = 0; k < n * n; ++k) {
    int x = k % n, z = k / n;
    double ny = m.normals[k * 3 + 1];
    double a = cover ? cover->cell(k)[3] : 0;
    double slope = level ? 0 : clamp((.94 - ny) * 2, 0, 1) * (1 - a);
    double bank = depth ? clamp(depth->data[k] * 6, 0, 1) : 0;
    double grain = .5 + .5 * std::sin(x * .74 + std::sin(z * .65) * 2) * std::cos(z * .41 - x * .23);
    double rgb[3] = {(151 + 18 * grain) / 255.0, (191 + 10 * grain) / 255.0, (87 - 8 * grain) / 255.0};
    // Sand darkens as its pores fill.
    static const double kSand[3] = {0xec / 255.0, 0xc7 / 255.0, 0x80 / 255.0};
    const double beach = sand ? clamp(sand->data[k] * 8, 0, 1) : 0, soaked = damp ? eased(damp->data[k]) : 0;
    double tint[3] = {1 - .10 * slope, 1 - .56 * slope - .2 * bank, 1 + .11 * slope};
    for (int j = 0; j < 3; ++j) {
      double c = rgb[j] * tint[j];
      if (cover) c = c * (1 - a) + cover->cell(k)[j] * a;
      if (wet) c *= 1 - .24 * wet->data[k];  // wet ground is darker
      if (beach > 0) c += (kSand[j] * (1 - .42 * soaked) - c) * beach;
      if (spill) c += (spill->cell(k)[j] - c) * spill->cell(k)[3];
      if (snow && snow->n == n) c += (.93 - c) * clamp(snow->data[k] * 25, 0, 1);
      m.colors[k * 3 + j] = float(std::pow(clamp(c, 0, 1), 2.2));
    }
  }
  return m;
}

}  // namespace tessera
