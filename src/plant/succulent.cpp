// Succulents: ribbed columns with arms (cacti), or rosettes of thick pointed
// leaves (agaves).
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kSucculent{"succulent",
                           {{"height", 3, .2, 15, "height in metres"},
                            {"girth", .1, .03, .5, "stem radius against the height"},
                            {"arms", 2, 0, 6, "side arms"},
                            {"arm_height", .45, .15, .8, "where the arms leave the stem, share of the height"},
                            {"ribs", 9, 0, 24, "ribs around the stem"},
                            {"rosette", 0, 0, 1, "1 a rosette of thick leaves instead of a column"},
                            {"leaves", 16, 5, 40, "rosette leaves"},
                            {"flowers", 0, 0, 1, "flowers on the tops"}},
                           {"stem", "flowers"},
                           {{"stem", 0x4f7d4a}, {"flowers", 0xf2d6a0}}};

Growth succulent(const Design& d, Rng& r) {
  const double H = d.get("height"), gr = d.get("girth") * H;
  Growth g;
  g.flex = 0;  // stiff
  if (d.get("rosette") >= .5) {
    const int n = int(std::lround(d.get("leaves")));
    for (int i = 0; i < n; ++i) {  // thick channelled leaves, the young ones upright
      double t = double(i) / n, az = i * kGolden, el = .3 + 1.05 * t;
      double length = H * (1.02 - .12 * t) * (.9 + .15 * r());
      V3 p = polar(az, 0) * (H * .05 * (1 - t));
      Ribbon l;
      l.region = "stem", l.fold = .55;
      const int k = 6;
      for (int s = 0; s <= k; ++s) {
        double u = double(s) / k;
        l.spine.push_back(p), l.width.push_back(H * .17 * (.62 + .6 * u - 1.22 * u * u * u) + H * .004);
        p = p + polar(az, el + .3 * u * (1 - t)) * (length / k);
      }
      g.ribbons.push_back(l);
    }
    return g;
  }
  const double ribs = d.get("ribs");
  auto column = [&](std::vector<V3> p, double radius) {
    Limb l;
    l.region = "stem", l.ribs = std::lround(ribs), l.rib_depth = .16, l.round_tip = true;
    for (size_t i = 0; i < p.size(); ++i) l.r.push_back(radius * (i ? 1 : .86));
    l.p = std::move(p);
    g.limbs.push_back(l);
  };
  const double foot = std::min(gr * .55, H * .2), head = std::max(foot * 1.2, H - gr);
  column({{0, -gr * .05, 0}, {0, foot, 0}, {0, (foot + head) / 2, 0}, {0, head, 0}}, gr);
  const int arms = int(std::lround(d.get("arms")));
  std::vector<V3> tops{{0, H, 0}};
  for (int i = 0; i < arms; ++i) {
    double az = i * kTau / std::max(1, arms) + r() * .7, y = H * d.get("arm_height") * (.85 + .35 * r()), ar = gr * .64;
    V3 dir = polar(az, 0);
    double rise = std::min(H - ar - y - gr * 2, H * (.18 + .15 * r()));
    std::vector<V3> p{dir * (gr * .5) + V3{0, y, 0}};
    for (double a : {.0, .5, 1.05, 1.5}) p.push_back(dir * (gr * (1.4 + 1.2 * std::sin(a))) + V3{0, y + gr * 1.2 * (1 - std::cos(a)), 0});
    p.push_back(p.back() + V3{0, std::max(gr * .5, rise), 0});
    tops.push_back(p.back() + V3{0, ar, 0});
    column(p, ar);
  }
  const double bloom = d.get("flowers");
  for (size_t t = 0; bloom > 0 && t < tops.size(); ++t)
    for (int k = 0; k < 5; ++k) {  // a ring of small flowers round each top
      V3 c = tops[t] + polar(k * kTau / 5 + r() * .4, 0) * (gr * .34) - V3{0, gr * .06, 0};
      for (int q = 0; q < 6; ++q) {
        Blade b;
        b.base = c, b.axis = polar(q * kTau / 6, .75), b.face = {0, 1, 0}, b.region = "flowers";
        b.length = gr * .3 * bloom, b.width = b.length * .5, b.tone = 1.05;
        g.blades.push_back(b);
      }
    }
  return g;
}

}  // namespace tessera::plant
