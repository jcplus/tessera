// Shrubs: several woody stems from the ground whose twigs fill a low crown,
// optionally in flower or in fruit.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kShrub{"shrub",
                       {{"height", 1.6, .2, 6, "height in metres"},
                        {"width", 1.2, .3, 2.5, "width against the height"},
                        {"stems", 5, 1, 12, "stems from the ground"},
                        {"clumps", .5, 0, 1, "outline: 0 smooth, 1 broken into leaf masses"},
                        {"fullness", .8, .1, 1, "how densely it is leaved"},
                        {"leaf", .075, .03, .3, "leaf spray length against the height"},
                        {"leaf_aspect", .6, .12, 1, "leaf width against its length"},
                        {"flowers", 0, 0, 1, "share in flower"},
                        {"berries", 0, 0, .6, "share in fruit"},
                        {"deciduous", 1, 0, 1, "1 turns in autumn and is bare in winter"}},
                       {"bark", "leaves", "flowers", "berries"},
                       {{"bark", 0x5a4232}, {"leaves", 0x3f7a3c}, {"flowers", 0xf0e6f0}, {"berries", 0x9e1f2a}}};

Growth shrub(const Design& d, Rng& r) {
  const double H = d.get("height"), W = d.get("width") * H / 2, clumps = d.get("clumps"), full = d.get("fullness");
  Growth g;
  Skeleton s;
  Envelope e;
  e.centre = {0, H * .5, 0}, e.radius = {W, H * .5, W}, e.floor = H * .06;
  e.flat = 0, e.lump = .1 + .3 * clumps, e.grain = std::max(W, H * .5) * .7, e.phase = r() * 50;
  Habit h;
  const double size = std::max(H, W * 1.4);
  h.step = size * .035;
  const int n = int(std::lround(d.get("stems")));
  const double turn = r() * kTau;
  for (int i = 0; i < n; ++i) {
    double az = turn + i * kTau / n + (r() - .5) * .6, flat = W / (W + H * .5);
    int foot = s.add(polar(az, 0) * (W * .08 * r()) - V3{0, H * .02, 0}, -1, true);
    std::vector<int> st = stem(s, foot, polar(az, 1.45 - (n > 1 ? .9 : .2) * flat - .2 * r()), H * (.3 + .15 * r()), h.step, .16, V3{0, .4, 0}, true, r);
    for (size_t j = st.size() / 2; j < st.size(); ++j) s.n[size_t(st[j])].closed = false;
  }
  h.sense = size * .4, h.kill = size * .07, h.wobble = .4, h.kink = .08, h.tropism = {0, .15, 0};
  h.points = int(260 + 420 * full), h.limit = 1100;
  colonize(s, e, h, r);
  relax(s, 1);
  thicken(s, H * .004, H * .024);
  clothe(g, s, H, H * .0052, 0, 0);
  Foliage f;
  f.size = d.get("leaf") * H, f.aspect = d.get("leaf_aspect"), f.reach = 3, f.lift = .35, f.scatter = .7;
  const double area = 4 * 3.1416 * std::pow((2 * std::pow(W * H * .5, 1.6) + std::pow(W, 3.2)) / 3, 1 / 1.6);
  const double want = 2.4 * full * area / (.5 * f.size * f.size * f.aspect);
  f.count = int(std::min(want, 3000.0)), f.size *= std::pow(std::max(1.0, want / 3000), .4);
  dress(g, s, f, H, r);
  g.crown = {0, H * .3, 0};
  g.soft = .7, g.flowers = d.get("flowers") * .7, g.berries = d.get("berries") * .6;
  return g;
}

}  // namespace tessera::plant
