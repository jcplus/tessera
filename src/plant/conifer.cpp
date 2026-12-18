// Conifers: a straight stem with whorls of branches, needled sprays on each
// branch, tiers that close into a cone or a column.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kConifer{"conifer",
                         {{"height", 12, 1.5, 60, "height in metres"},
                          {"trunk", .03, .01, .08, "trunk radius at the base against the height"},
                          {"bole", .1, 0, .7, "bare stem below the crown, share of the height"},
                          {"width", .4, .1, .9, "crown diameter at its widest against the height"},
                          {"shape", 0, 0, 1, "0 cone, 1 column with a rounded top"},
                          {"tiers", 8, 3, 16, "whorls of branches"},
                          {"droop", .3, 0, 1, "branch tips bending down"},
                          {"layering", .5, 0, 1, "0 a closed crown, 1 clearly separated tiers"},
                          {"deciduous", 0, 0, 1, "1 needles turn in autumn and fall (larch)"}},
                         {"bark", "leaves", "cones"},
                         {{"bark", 0x5a3f30}, {"leaves", 0x2c5a3f}, {"cones", 0x7a5534}}};

Growth conifer(const Design& d, Rng& r) {
  const double H = d.get("height"), tr = d.get("trunk") * H, bole = d.get("bole") * H, R = d.get("width") * H / 2;
  const double shape = d.get("shape"), droop = d.get("droop"), layer = d.get("layering");
  const int n = int(std::lround(d.get("tiers")));
  Growth g;
  g.wood_cell = std::max(tr * .5, H * .01), g.wood_blend = tr * .6;
  const double span = (H - bole) * .94, tier = span / n;
  const double th = std::max(H * .008, tier * (.42 - .3 * layer));
  g.leaf_cell = std::clamp(th * 1.05, H * .012, R / 3.5), g.leaf_blend = th * (1.6 - layer);
  g.wood.push_back(part({0, -.3 * tr, 0}, {0, H * .04, 0}, tr * 1.5, tr, "bark"));
  g.wood.push_back(part({0, H * .04, 0}, {0, H * .97, 0}, tr, std::max(g.wood_cell * .6, tr * .12), "bark"));
  auto profile = [&](double t) {
    double cone = 1 - t, column = .75 * std::sqrt(std::max(0.0, 1 - std::pow(t, 6)));
    return std::max(.05, cone * (1 - shape) + column * shape);
  };
  const double lump = th * .45;
  for (int i = 0; i < n; ++i) {
    double t = (i + .5) / n, y = bole + t * span, rr = R * profile(t) * (.9 + .2 * r());
    int m = 6 + (rr > H * .1 ? 2 : 0);
    double turn = r() * kTau;
    for (int j = 0; j < m; ++j) {
      double az = turn + j * kTau / m + (r() - .5) * .4;
      V3 dir{std::sin(az), 0, std::cos(az)};
      V3 tip = V3{0, y + tier * .25, 0} + dir * rr + V3{0, -droop * rr * .55, 0};
      Part p = part({0, y + tier * .35, 0}, tip, th, th * .8, "leaves", lump, rr * .35);
      p.side = {std::cos(az), 0, -std::sin(az)}, p.aspect = std::max(1.5, rr * .5 / th);
      g.leaves.push_back(p);
    }
  }
  // A closed crown fills between the tiers; the leader tops it off.
  if (layer < .8) g.leaves.push_back(part({0, bole + tier * .5, 0}, {0, H * .95, 0}, R * profile(0) * (1 - layer) * .55, th, "leaves", lump, R * .3));
  g.leaves.push_back(part({0, H - tier * 1.2, 0}, {0, H, 0}, th * 1.4, th * .5, "leaves"));
  g.flex = .8;
  return g;
}

}  // namespace tessera::plant
