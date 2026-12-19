// Broadleaf trees: a trunk, main limbs, and twigs that fill the crown's
// space; leaves on the outer shoots, hanging strands on weeping trees.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kBroadleaf{"broadleaf",
                           {{"height", 8, .5, 60, "height in metres"},
                            {"age", .5, 0, 1, "habit: 0 sapling, .5 grown, 1 ancient"},
                            {"trunk", .045, .01, .12, "trunk radius against the height"},
                            {"flare", .5, 0, 1.5, "root flare at the foot"},
                            {"bole", .3, .05, .7, "bare trunk below the crown, share of the height"},
                            {"crown_width", .85, .15, 1.8, "crown diameter against the height"},
                            {"crown_taper", .1, -.6, .9, "crown outline: above 0 narrower at the top, below 0 wider"},
                            {"branches", 6, 2, 16, "main limbs"},
                            {"spread", .55, 0, 1, "limb angle: 0 upright along a tall trunk, 1 level from a low fork"},
                            {"gnarl", .4, 0, 1, "0 straight limbs, 1 crooked"},
                            {"droop", 0, 0, 1, "hanging strands of leaves (weeping trees)"},
                            {"clumps", .5, 0, 1, "outline: 0 smooth, 1 broken into leaf masses"},
                            {"fullness", .8, .1, 1, "how densely the crown is leaved"},
                            {"leaf", .05, .015, .15, "leaf spray length against the height"},
                            {"leaf_aspect", .6, .12, 1, "leaf width against its length"},
                            {"marks", 0, 0, 1, "dark marks on the bark (birch)"},
                            {"flowers", 0, 0, 1, "share of the crown in blossom"},
                            {"deciduous", 1, 0, 1, "1 turns in autumn and is bare in winter"}},
                           {"bark", "leaves", "flowers", "berries"},
                           {{"bark", 0x5e4433}, {"leaves", 0x4e8a3a}, {"flowers", 0xf4c2cf}, {"berries", 0xa3262e}}};

Growth broadleaf(const Design& d, Rng& r) {
  const double H = d.get("height");
  // A sapling is slender, upright and sparse with few limbs; an ancient tree
  // is stout, wide and crooked with a thinning crown.
  const double young = std::max(0.0, 1 - 2 * d.get("age")), old = std::max(0.0, 2 * d.get("age") - 1);
  const double tr = d.get("trunk") * H * (1 - .45 * young) * (1 + .43 * old);
  const double bole = d.get("bole") * H * (1 - .3 * young), spread = d.get("spread") * (1 - .6 * young);
  const double CR = d.get("crown_width") * H / 2 * (1 - .42 * young) * (1 + .14 * old);
  const double gnarl = std::min(1.2, d.get("gnarl") * (1 - .3 * young) * (1 + .5 * old)), droop = d.get("droop");
  const double clumps = d.get("clumps"), full = d.get("fullness") * (1 - .2 * old) * (1 - .45 * young);
  const int limbs = std::max(2, int(std::lround(d.get("branches") * (1 - .42 * young))));
  const double ch = (H - bole) / 2;
  Growth g;
  Skeleton s;

  Envelope e;
  e.radius = {CR, ch, CR}, e.centre = {0, bole + ch, 0};
  e.taper = d.get("crown_taper"), e.flat = .35, e.floor = bole * .75;
  e.lump = .1 + .36 * clumps, e.grain = std::max(CR, ch) * (.75 - .25 * clumps), e.phase = r() * 50;

  // The trunk runs into the crown as far as the limbs leave it upright.
  Habit h;
  h.step = H * .02;
  const double leader = std::clamp(1.1 - 1.3 * spread, .1, .93), top = bole + leader * (H - bole);
  s.add({0, 0, 0}, -1, true);
  const double lean = .03 + .1 * gnarl;
  V3 away = polar(r() * kTau, 0);
  std::vector<int> trunk = stem(s, 0, unit(V3{0, 1, 0} + away * lean), top, h.step, .02 + .08 * gnarl, V3{0, 3, 0} - away * (lean * 2), true, r);
  s.n[size_t(trunk.back())].closed = false;
  const V3 head = s.n[size_t(trunk.back())].p;
  e.centre.x = head.x * .7, e.centre.z = head.z * .7;
  // Main limbs leave the trunk at the golden angle, the lower ones longer
  // and more level.
  const double el0 = 1.3 - 1.15 * spread, turn = r() * kTau, first = std::max(bole * .9, top - H * (.14 + .5 * leader));
  for (int i = 0; i < limbs; ++i) {
    double u = limbs > 1 ? double(i) / (limbs - 1) : 0, y = first + (top - first) * (.97 * u);
    size_t k = std::min(trunk.size() - 1, size_t(std::max(0.0, y / top * double(trunk.size()) - 1)));
    double az = turn + i * kGolden + (r() - .5) * .5, el = el0 + .3 * u + (r() - .5) * .25;
    double reach = std::min(CR, H * .5) * (.55 - .25 * u * leader) * (.8 + .4 * r());
    std::vector<int> limb = stem(s, trunk[k], polar(az, el), reach, h.step, .05 + .2 * gnarl, V3{0, .5 - .5 * spread, 0}, false, r);
    for (size_t j = 0; j + 1 < limb.size() / 2; ++j) s.n[size_t(limb[j])].closed = true;
  }

  h.sense = H * .22, h.kill = H * .038;
  h.tropism = {0, .05 + .45 * (1 - spread), 0};
  h.wobble = .12 + .5 * gnarl, h.kink = .02 + .12 * gnarl, h.fork_gap = H * (.06 + .16 * spread);
  h.points = int(700 + 1100 * full * (1 - .5 * young)), h.limit = 2600;
  colonize(s, e, h, r);
  sag(s, (.05 + .12 * spread) / H, bole * .5);
  relax(s, 2);
  thicken(s, H * .0016, tr);
  clothe(g, s, H, H * .0021, d.get("flare") * (1 - .6 * young) * (1 + .35 * old), d.get("marks"));

  // As many sprays as it takes to cover the crown's surface.
  Foliage f;
  f.size = d.get("leaf") * H * (1 + .5 * young), f.aspect = d.get("leaf_aspect");
  const double area = 4 * 3.1416 * std::pow((2 * std::pow(CR * ch, 1.6) + std::pow(CR, 3.2)) / 3, 1 / 1.6);
  const double want = 2.6 * full * area * (1 - .65 * droop) / (.5 * f.size * f.size * f.aspect);
  const double most = 5200;
  f.count = int(std::min(want, most));
  if (want > most) f.size *= std::pow(want / most, .4);
  f.reach = 3, f.lift = droop > .2 ? -.5 * droop : .3;
  f.strands = droop, f.low = H * .05, f.strand_length = H * .75 * droop;
  dress(g, s, f, H, r);
  g.soft = .72, g.flowers = d.get("flowers") * .95, g.sway_floor = bole;
  return g;
}

}  // namespace tessera::plant
