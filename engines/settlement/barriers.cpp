// What stops water: the walls of buildings with a sill at the door, ramparts,
// and the piers of bridges, laid on the edges between the cells of the ground.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {
namespace {

// A face that lies on the middle of a cell belongs to one side of it, and two
// pieces that meet there leave no slit.
constexpr double kSkin = 1e-4;

struct Wall {
  double x, z, c, s;      // middle; along its width (c, -s), along its depth (s, c)
  double half_w, half_d;
  double top;             // height that no water below passes
  double door = 0, gap = 0, sill = 0;  // middle and half width of an opening on the +depth side; 0 for none
};

// The part of a way from p to q that lies within, as shares of it.
bool within(const Wall& w, Vec2 p, Vec2 q, double& from, double& to) {
  const double pu = w.c * (p.x - w.x) - w.s * (p.z - w.z), pv = w.s * (p.x - w.x) + w.c * (p.z - w.z);
  const double qu = w.c * (q.x - w.x) - w.s * (q.z - w.z), qv = w.s * (q.x - w.x) + w.c * (q.z - w.z);
  from = 0, to = 1;
  auto cut = [&](double a, double b, double half) {
    if (std::fabs(b - a) < 1e-12) return std::fabs(a) < half;
    double t0 = (-half - a) / (b - a), t1 = (half - a) / (b - a);
    if (t0 > t1) std::swap(t0, t1);
    from = std::max(from, t0), to = std::min(to, t1);
    return true;
  };
  return cut(pu, qu, w.half_w) && cut(pv, qv, w.half_d) && to > from + 1e-9;
}

}  // namespace

void mark_solid(Context& ctx, const std::vector<Site>& sites, const std::vector<Bridge>& bridges) {
  const int n = ctx.n;
  std::vector<float> out;
  // Pieces of one group share their inside, where water runs freely.
  auto lay = [&](const std::vector<Wall>& walls) {
    double x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
    for (const Wall& w : walls) {
      const double r = std::hypot(w.half_w, w.half_d) + 1;
      x0 = std::min(x0, w.x - r), x1 = std::max(x1, w.x + r), z0 = std::min(z0, w.z - r), z1 = std::max(z1, w.z + r);
    }
    for (int j = std::max(0, int(std::floor(z0))); j <= std::min<double>(n - 1, z1); ++j)
      for (int i = std::max(0, int(std::floor(x0))); i <= std::min<double>(n - 1, x1); ++i)
        for (int way = 0; way < 2; ++way) {
          const int i2 = i + (way == 0), j2 = j + (way == 1);
          if (i2 >= n || j2 >= n) continue;
          const Vec2 p{double(i), double(j)}, q{double(i2), double(j2)};
          bool in_p = false, in_q = false, met = false;
          double top = -1e9;
          for (const Wall& w : walls) {
            double from, to;
            if (!within(w, p, q, from, to)) continue;
            in_p |= from <= 0, in_q |= to >= 1, met = true;
            double high = w.top;
            if (w.gap > 0 && (from <= 0) != (to >= 1)) {
              const double t = from <= 0 ? to : from, x = p.x + (q.x - p.x) * t - w.x, z = p.z + (q.z - p.z) * t - w.z;
              if (std::fabs(w.s * x + w.c * z - w.half_d) < 1e-6 && std::fabs(w.c * x - w.s * z - w.door) <= w.gap) high = w.sill;
            }
            top = std::max(top, high);
          }
          if (!met || (in_p && in_q)) continue;
          const float rise = float(top - std::max(ctx.height(i, j), ctx.height(i2, j2)));
          if (rise <= .02f) continue;
          if (out.empty()) out.assign(size_t(n) * n * 2, 0.f);
          float& to = out[(size_t(j) * n + i) * 2 + size_t(way)];
          to = std::max(to, rise);
        }
  };
  for (const Site& b : sites) {
    if (b.type == "dock" || b.type == "well") continue;  // stands on piles; stands alone
    const double c = std::cos(b.yaw), s = std::sin(b.yaw), y = ctx.height(b.x, b.z);
    std::vector<Wall> walls;
    auto wall = [&](double u, double v, double w, double d, double h) { walls.push_back({b.x + c * u + s * v, b.z - s * u + c * v, c, s, w / 2 + kSkin, d / 2 + kSkin, y + h}); };
    if (is_fort(b.type)) {
      if (b.type == "gate")
        for (int side : {-1, 1}) wall(side * b.w * .35, 0, b.w * .3, b.d, 3. * b.floors), lay(walls), walls.clear();
      else wall(0, 0, b.w, b.d, 3. * b.floors), lay(walls);
      continue;
    }
    const Kind& k = *kind_of(b.type);
    const Style& style = kStyles[std::max(0, style_index(b.style))];
    for (const Mass& m : masses_of(b)) {
      const Plan plan = plan_of(k, style, m.w, m.d, m.floors, m.primary);
      wall(m.cx, m.cz, m.w, m.d, plan.height);
      // Wide enough that at least one edge of the grid passes through.
      if (m.primary) walls.back().door = plan.door_u, walls.back().gap = std::max(k.door_w / 2, .75), walls.back().sill = y + floor_y(k, 0);
    }
    lay(walls);
  }
  for (const Bridge& br : bridges)
    for (const Pier& p : piers_of(br))
      if (p.half_along > .3)  // the water does not mind a post
        lay({{p.at.x, p.at.z, p.across.x, -p.across.z, p.half_across, p.half_along, 1e4}});
  if (out.empty()) {
    if (ctx.channels.erase("settlement.solid")) ctx.touch("settlement.solid");
    return;
  }
  Channel& to = ctx.channel("settlement.solid", 2);
  if (to.data == out) return;
  to.data = std::move(out);
  ctx.touch("settlement.solid");
}

}  // namespace tessera::settlement
