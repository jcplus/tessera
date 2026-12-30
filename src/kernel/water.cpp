#include "tessera/kernel/water.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera {

WaterSurface water_surface(const Context& ctx, const Bounds* part) {
  constexpr float kWet = .015f, kFilm = .1f;
  WaterSurface out;
  out.ctx_ = &ctx;
  const Channel *h = ctx.find("terrain.height"), *d = ctx.find("hydro.depth"), *s = ctx.find("hydro.surface");
  if (!d || ctx.n < 2) return out;
  if (s && s->comps != 4) s = nullptr;
  out.ground_ = h;
  const int n = ctx.n;
  int x0 = 0, z0 = 0, x1 = n - 1, z1 = n - 1;
  if (part) {
    // Shifted points come from a few cells off.
    const int reach = s ? 6 : 1;
    x0 = std::clamp(int(std::floor(part->lo.x)) - reach, 0, n - 2), x1 = std::clamp(int(std::ceil(part->hi.x)) + reach, x0 + 1, n - 1);
    z0 = std::clamp(int(std::floor(part->lo.z)) - reach, 0, n - 2), z1 = std::clamp(int(std::ceil(part->hi.z)) + reach, z0 + 1, n - 1);
  }
  Sheet& to = out.sheet;
  to.x0 = x0, to.z0 = z0, to.nx = x1 - x0 + 1, to.nz = z1 - z0 + 1;
  const std::vector<float>& deep = d->data;
  auto ground = [&](size_t k) { return h ? h->data[k] : 0.f; };
  to.y.resize(size_t(to.nx) * to.nz), to.drawn.resize(size_t(to.nx - 1) * (to.nz - 1));
  if (s) to.aside.resize(to.y.size() * 2);
  bool wet = false;
  for (int z = z0, at = 0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x, ++at) {
      const size_t k = size_t(z) * n + x;
      const float* wave = s ? s->cell(int(k)) : nullptr;
      double level = double(ground(k)) + deep[k] + (wave ? wave[1] : 0.f);
      bool supported = true;
      if (deep[k] < kFilm) {
        // Rain and swash leave thin films on high rock. Such a film cannot pull
        // the neighbouring sea triangle up the rock face. Carry the adjacent
        // wet surface under that rock instead; real run-up stays above its bed.
        static constexpr int kNext[6][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, -1}, {-1, 1}};
        constexpr double kMissing = -1e30;
        double wetLevel = kMissing, shallowLevel = kMissing;
        for (const auto& o : kNext) {
          const int i = x + o[0], j = z + o[1];
          if (i < 0 || j < 0 || i >= n || j >= n) continue;
          const size_t q = size_t(j) * n + i;
          if (deep[q] > kWet) {
            const double height = double(ground(q)) + deep[q] + (s ? s->cell(int(q))[1] : 0.f);
            double& support = deep[q] >= kFilm ? wetLevel : shallowLevel;
            support = std::max(support, height);
          }
        }
        if (wetLevel == kMissing && deep[k] < kWet) wetLevel = shallowLevel;
        if (wetLevel != kMissing && (deep[k] < kWet || level > wetLevel + kFilm)) {
          level = std::min(level, wetLevel);
          supported = false;
        }
      }
      wet |= deep[k] > kWet;
      // Valid films stand a little off the ground, which is drawn just as high.
      to.y[size_t(at)] = float(level + (supported ? .009 * clamp(1 - deep[k] / kFilm, 0, 1) : 0));
      if (wave && supported) {
        to.aside[size_t(at) * 2] = float(clamp(x + double(wave[0]), 0, n - 1) - x);
        to.aside[size_t(at) * 2 + 1] = float(clamp(z + double(wave[2]), 0, n - 1) - z);
      }
    }
  if (!wet) {
    to = Sheet();
    return out;
  }
  for (int z = z0, at = 0; z < z1; ++z)
    for (int x = x0; x < x1; ++x, ++at) {
      const size_t a = size_t(z) * n + x;
      const bool edge = deep[a + 1] > kWet || deep[a + size_t(n)] > kWet;
      to.drawn[size_t(at)] = uint8_t((edge || deep[a] > kWet) | (edge || deep[a + size_t(n) + 1] > kWet) << 1);
    }
  to.build();
  return out;
}

double WaterSurface::ground(double x, double z) const { return ground_ ? surface(ground_->data.data(), ctx_->n, x, z) : 0; }

WaterSurface::At WaterSurface::at(double x, double z) const {
  At out;
  if (!any() || x < 0 || z < 0 || x > ctx_->n - 1 || z > ctx_->n - 1) return out;
  const double floor = ground(x, z);
  double seen[8];
  sheet.over(x, z, [&](double y) {
    if (y <= floor || out.sheets == 8) return;
    for (int i = 0; i < out.sheets; ++i)
      if (std::fabs(seen[i] - y) < 1e-4) return;  // where two triangles meet
    seen[out.sheets++] = y;
    out.y = out.sheets == 1 ? y : std::max(out.y, y);
  });
  return out;
}

WaterSurface::At WaterSurface::past(double x, double z) const {
  const double most = ctx_ ? ctx_->n - 1 : 0;
  if (!any() || (x >= 0 && z >= 0 && x <= most && z <= most)) return at(x, z);
  x = clamp(x, 0, most), z = clamp(z, 0, most);
  if (ctx_->depth(x, z) <= .015) return {};
  // Crests and the wind may have shifted the last points off the border.
  for (double in = 0; in <= 6; in += 1)
    if (At here = at(clamp(x, in, most - in), clamp(z, in, most - in)); here.sheets) {
      here.sheets = 1;
      return here;
    }
  return {};
}

double WaterSurface::below(double x, double z, double reach) const {
  const double most = ctx_ ? ctx_->n - 1 : 0;
  if (x < 0 || z < 0 || x > most || z > most) x = clamp(x, 0, most), z = clamp(z, 0, most), reach = std::max(reach, 7.);
  return sheet.below(x - reach, z - reach, x + reach, z + reach);
}

double WaterSurface::ray(const Ray& r, double far, V3* normal) const {
  double from = 0;
  while (any()) {
    const Ray rest(r.at(from), r.way);
    const double t = sheet.ray(rest, far - from, normal);
    if (!(t <= far - from)) break;
    const V3 p = rest.at(t);
    if (p.y > ground(p.x, p.z)) return from + t;
    from += t + 1e-4;
  }
  return std::numeric_limits<double>::infinity();
}

}  // namespace tessera
