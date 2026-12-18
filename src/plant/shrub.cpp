// Shrubs: several woody stems from the ground with leaf masses along them,
// optionally in flower or in fruit.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kShrub{"shrub",
                       {{"height", 1.6, .3, 6, "height in metres"},
                        {"width", 1.2, .3, 2.5, "width against the height"},
                        {"stems", 5, 1, 12, "stems from the ground"},
                        {"clumps", .5, 0, 1, "leaf masses: 0 few and large, 1 many and small"},
                        {"flowers", 0, 0, 1, "share in flower"},
                        {"berries", 0, 0, .6, "share in fruit"},
                        {"deciduous", 1, 0, 1, "1 turns in autumn and is bare in winter"}},
                       {"bark", "leaves", "flowers", "berries"},
                       {{"bark", 0x5a4232}, {"leaves", 0x3f7a3c}, {"flowers", 0xf0e6f0}, {"berries", 0x9e1f2a}}};

Growth shrub(const Design& d, Rng& r) {
  const double H = d.get("height"), W = d.get("width") * H / 2, clumps = d.get("clumps");
  Growth g;
  const double rc = (W + H * .45) / 2 * (.62 - .28 * clumps);
  g.leaf_cell = std::max(rc / 2.4, H * .045), g.leaf_blend = rc * .6;
  g.wood_cell = std::max(H * .02, .02), g.wood_blend = H * .03;
  const int n = int(std::lround(d.get("stems")));
  std::vector<V3> ends;
  for (int i = 0; i < n; ++i) {
    double az = i * kTau / n + r() * .6, el = 1.05 + r() * .35;
    V3 end = polar(az, el) * (H * .6);
    end.x *= W / (H * .5), end.z *= W / (H * .5);
    g.wood.push_back(part({0, -.05, 0}, end, H * .03, H * .018, "bark"));
    ends.push_back(end);
  }
  const double lump = rc * .3, grain = rc * .5;
  for (const V3& e : ends) g.leaves.push_back(part(e, e + V3{0, rc * .3, 0}, rc, rc * .9, "leaves", lump, grain));
  int fill = int(4 + 10 * clumps);
  for (int i = 0; i < fill; ++i) {
    double az = r() * kTau, rad = std::sqrt(r()) * W * .7;
    V3 p{std::sin(az) * rad, std::max(rc * .75, H * (.15 + .45 * r())), std::cos(az) * rad};
    double s = rc * (.75 + .3 * r());
    g.leaves.push_back(part(p, p + V3{0, s * .2, 0}, s, s * .9, "leaves", lump, grain));
  }
  g.flowers = d.get("flowers") * .6, g.berries = d.get("berries") * .5;
  return g;
}

}  // namespace tessera::plant
