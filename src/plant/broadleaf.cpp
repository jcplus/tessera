// Broadleaf trees: a trunk that forks into limbs and twigs, with leaf masses
// at the ends of the branches. Hanging curtains for weeping trees.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kBroadleaf{"broadleaf",
                           {{"height", 8, 1.5, 40, "height in metres"},
                            {"trunk", .05, .015, .12, "trunk radius against the height"},
                            {"bole", .3, .05, .7, "bare trunk below the crown, share of the height"},
                            {"crown_width", .85, .2, 1.4, "crown diameter against the height"},
                            {"branches", 5, 2, 9, "main limbs from the fork"},
                            {"spread", .55, 0, 1, "limb angle: 0 upright, 1 level"},
                            {"droop", 0, 0, 1, "hanging curtains of leaves (weeping trees)"},
                            {"clumps", .5, 0, 1, "leaf masses: 0 few and large, 1 many and small"},
                            {"fullness", .8, .2, 1, "how much of the crown is filled with leaves"},
                            {"flowers", 0, 0, 1, "share of the crown in blossom"},
                            {"deciduous", 1, 0, 1, "1 turns in autumn and is bare in winter"}},
                           {"bark", "leaves", "flowers", "berries"},
                           {{"bark", 0x5e4433}, {"leaves", 0x4e8a3a}, {"flowers", 0xf4c2cf}, {"berries", 0xa3262e}}};

Growth broadleaf(const Design& d, Rng& r) {
  const double H = d.get("height"), tr = d.get("trunk") * H, bole = d.get("bole") * H;
  const double CR = d.get("crown_width") * H / 2, ch = (H - bole) / 2, spread = d.get("spread");
  const double clumps = d.get("clumps"), full = d.get("fullness"), droop = d.get("droop");
  Growth g;
  g.wood_cell = std::max(tr * .45, H * .012), g.wood_blend = tr * .7;
  const double rc = std::max(CR, ch) * (.62 - .3 * clumps) * (.75 + .25 * full);
  g.leaf_cell = std::max(rc / 2.6, H * .025), g.leaf_blend = rc * .28;
  const double thin = g.wood_cell * .6;
  // Trunk with a root flare and a slight bend up to the fork.
  V3 fork{(r() - .5) * tr * 1.5, bole + ch * (.15 + .25 * (1 - spread)), (r() - .5) * tr * 1.5};
  g.wood.push_back(part({0, -.3 * tr, 0}, {0, H * .04, 0}, tr * 1.3, tr, "bark"));
  g.wood.push_back(part({0, H * .05, 0}, fork, tr, tr * .82, "bark"));
  std::vector<V3> tips;
  const int nb = int(std::lround(d.get("branches")));
  const double el0 = 1.35 - 1.15 * spread;
  for (int i = 0; i < nb; ++i) {
    double az = i * kTau / nb + (r() - .5) * .8, el = el0 + (r() - .5) * .3;
    double reach = CR * (.55 + .25 * r()), rise = std::min(reach * std::tan(el), H - rc * .7 - fork.y);
    V3 end = fork + V3{std::sin(az) * reach, rise, std::cos(az) * reach};
    g.wood.push_back(part(fork, end, std::max(thin, tr * .55), std::max(thin, tr * .28), "bark"));
    for (int k = 0; k < 2; ++k) {
      double a2 = az + (k ? .55 : -.55) + (r() - .5) * .3, e2 = el + .35 + r() * .2;
      V3 tip = end + polar(a2, e2) * (CR * (.3 + .15 * r()));
      tip.y = std::min(tip.y, H - rc * .6);
      g.wood.push_back(part(end, tip, std::max(thin, tr * .26), thin, "bark"));
      tips.push_back(tip);
    }
    tips.push_back(end);
  }
  if (spread < .45) {  // central leader
    V3 top{fork.x * .5, H - rc * .8, fork.z * .5};
    g.wood.push_back(part(fork, top, tr * .7, std::max(thin, tr * .25), "bark"));
    tips.push_back(top);
  }
  // Leaf masses at the tips and through the crown.
  const double lump = rc * .32, grain = rc * .55;
  V3 centre{0, bole + ch, 0};
  for (const V3& t : tips) {
    double s = rc * (.8 + .35 * r()) * (1 - .5 * droop);
    g.leaves.push_back(part(t, t + V3{(r() - .5) * s * .4, s * .25, (r() - .5) * s * .4}, s, s * .85, "leaves", lump, grain));
  }
  int fill = int((2 + 12 * clumps * full) * (1 - .7 * droop));
  for (int i = 0; i < fill; ++i) {
    double az = r() * kTau, rad = std::sqrt(r()) * CR * .7, y = (r() * 2 - 1) * ch * .55;
    V3 p = centre + V3{std::sin(az) * rad, y, std::cos(az) * rad};
    double s = rc * (.7 + .3 * r());
    g.leaves.push_back(part(p, p + V3{0, s * .2, 0}, s, s * .9, "leaves", lump, grain));
  }
  if (droop > 0) {  // weeping: thin strands arch out over the crown's rim and fall
    const int strands = int(40 + 90 * droop);
    const double wide = std::max(.22, CR * .1);
    for (int i = 0; i < strands; ++i) {
      double az = i * 2.39996 + (r() - .5) * .3, rad = CR * (.55 + .4 * std::sqrt(r()));
      double y0 = centre.y + ch * .85 * std::sqrt(std::max(0.0, 1 - rad * rad / (CR * CR * 1.1)));
      double yb = y0 - droop * (y0 - H * (.06 + .1 * r())) * (.8 + .2 * r());
      V3 out{std::sin(az), 0, std::cos(az)};
      Ribbon s;
      s.up = out, s.fold = .35;
      for (int k = 6; k >= 0; --k) {  // bottom first: shading brightens up the strand
        double t = k / 6.0;
        s.spine.push_back(out * (rad + CR * .25 * (1 - std::pow(1 - t, 3))) + V3{0, y0 - (y0 - yb) * std::pow(t, 1.6), 0});
        s.width.push_back(wide * (1 - .55 * t));
      }
      g.ribbons.push_back(s);
    }
  }
  g.sway_floor = bole;
  g.flowers = d.get("flowers") * .9;
  return g;
}

}  // namespace tessera::plant
