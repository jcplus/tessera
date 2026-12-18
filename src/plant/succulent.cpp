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
    const double th = H * .045;
    g.wood_cell = th * .75, g.wood_blend = th * .8;
    for (int i = 0; i < n; ++i) {
      double t = double(i) / n, az = i * 2.39996, el = .25 + .9 * t;
      double len = H * (1.05 - .35 * t) * (.9 + .2 * r());
      V3 base{0, H * .06, 0}, tip = base + polar(az, el) * len;
      Part p = part(base, tip, th, th * .15, "stem");
      p.side = {std::cos(az), 0, -std::sin(az)}, p.aspect = 2.6;
      g.wood.push_back(p);
    }
    return g;
  }
  g.wood_cell = std::max(gr * .32, H * .012), g.wood_blend = gr * .4;
  g.ribs = d.get("ribs");
  g.wood.push_back(part({0, gr * .75, 0}, {0, std::max(gr * .8, H - gr), 0}, gr, gr * .96, "stem"));
  const int arms = int(std::lround(d.get("arms")));
  std::vector<V3> tops{{0, H - gr, 0}};
  for (int i = 0; i < arms; ++i) {
    double az = i * kTau / std::max(1, arms) + r() * .7, y = H * d.get("arm_height") * (.85 + .35 * r());
    V3 dir{std::sin(az), 0, std::cos(az)};
    V3 a{0, y, 0}, elbow = dir * (gr * 2.4) + V3{0, y + gr * .5, 0};
    V3 top = elbow + V3{0, std::min(H - gr - elbow.y, H * (.18 + .15 * r())), 0};
    g.wood.push_back(part(a, elbow, gr * .66, gr * .66, "stem"));
    g.wood.push_back(part(elbow, top, gr * .66, gr * .62, "stem"));
    tops.push_back(top);
  }
  if (d.get("flowers") > 0)
    for (const V3& t : tops)
      for (int k = 0; k < 3; ++k) {
        V3 p = t + polar(k * 2.1 + r(), .9) * (gr * .75);
        g.wood.push_back(part(p, p + V3{0, gr * .25 * d.get("flowers"), 0}, gr * .22, gr * .2, "flowers"));
      }
  return g;
}

}  // namespace tessera::plant
