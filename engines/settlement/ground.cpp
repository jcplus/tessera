// Ground checks and levelling under buildings.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {

// Style of the place from the climate band and the height above the sea.
std::string climate_style(const std::string& climate, double elevation) {
  if (climate == "equatorial" || climate == "tropical") return "tropical";
  if (climate == "desert") return "desert";
  if (climate == "subtropical" || climate == "mediterranean") return "mediterranean";
  if (climate == "temperate") return elevation > 500 ? "alpine" : "temperate";
  return "nordic";
}

std::string footprint_issue(const Ground& g, const Site& b, double tol) {
  const Context& ctx = *g.ctx;
  double low = 1e30, high = -1e30;
  int nu = int(std::ceil(b.w / .5)), nv = int(std::ceil(b.d / .5));
  for (int i = 0; i <= nu; ++i)
    for (int j = 0; j <= nv; ++j) {
      Vec2 p = local_point(b, -b.w / 2 + b.w * i / nu, -b.d / 2 + b.d * j / nv);
      if (std::min(p.x, p.z) < .5 || std::max(p.x, p.z) > ctx.n - 1.5) return "out_of_bounds";
      int k = ctx.index(p.x, p.z);
      if (!g.inside.empty() && !g.inside[k]) return "outside_area";
      if (g.dep && g.dep->data[k] > .04f) return "water";
      if (!g.reserved.empty() && g.reserved[k]) return "road";
      double y = g.h ? g.h->data[k] : 0;
      low = std::min(low, y), high = std::max(high, y);
    }
  if (high - low > tol) return "too_steep";
  return "";
}

void reserve(Ground& g, const Road& r, double pad) {
  for (const Area& a : fill_band(g.ctx->n, r.path, r.width / 2 + pad)) g.reserved[size_t(a.k)] = 1;
}

// A level platform under a building, blended into the land around it.
void level_site(Context& ctx, const Site& b, const std::vector<uint8_t>& keep) {
  Channel* hc = ctx.find("terrain.height");
  if (!hc) return;
  const Channel* dc = ctx.find("hydro.depth");
  const int n = ctx.n;
  double r = std::hypot(b.w, b.d) / 2 + 2.5, sum = 0;
  int count = 0;
  int x0 = std::max(0, int(b.x - r)), x1 = std::min(n - 1, int(b.x + r) + 1);
  int z0 = std::max(0, int(b.z - r)), z1 = std::min(n - 1, int(b.z + r) + 1);
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x)
      if (occupies(b, x, z)) sum += hc->data[size_t(z) * n + x], ++count;
  if (!count) return;
  double level = sum / count, c = std::cos(b.yaw), s = std::sin(b.yaw);
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x) {
      size_t k = size_t(z) * n + x;
      if ((!keep.empty() && keep[k]) || (dc && dc->data[k] > .05f)) continue;
      double u = std::fabs(c * (x - b.x) - s * (z - b.z)) - b.w / 2, v = std::fabs(s * (x - b.x) + c * (z - b.z)) - b.d / 2;
      double out = std::max({u, v, 0.0});
      if (out > 2) continue;
      double wgt = out <= .6 ? 1 : 1 - (out - .6) / 1.4;
      hc->data[k] += float((level - hc->data[k]) * wgt);
    }
  ctx.touch("terrain.height");
}

}  // namespace tessera::settlement
