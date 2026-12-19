// Palms: a ringed stem, curved or straight, crowned by arching fronds whose
// leaflets stand on both sides of the midrib.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kPalm{"palm",
                      {{"height", 9, 1.5, 30, "height in metres"},
                       {"trunk", .025, .01, .08, "stem radius against the height"},
                       {"curve", .3, 0, 1, "sideways bend of the stem"},
                       {"fronds", 16, 4, 36, "number of fronds"},
                       {"frond_length", .38, .1, .8, "frond length against the height"},
                       {"frond_width", .5, .05, .8, "frond width against its length"},
                       {"droop", .55, 0, 1, "0 fronds stand up, 1 they hang"},
                       {"rings", 1, 0, 3, "bark rings: 0 smooth, higher for more marked rings"}},
                      {"bark", "leaves"},
                      {{"bark", 0x7a654c}, {"leaves", 0x3f7f3a}}};

Growth palm(const Design& d, Rng& r) {
  const double H = d.get("height"), tr = d.get("trunk") * H, curve = d.get("curve");
  const double L = d.get("frond_length") * H, droop = d.get("droop"), rings = d.get("rings");
  Growth g;
  const V3 lean = polar(r() * kTau, 0);
  const double rise = L * (.5 - .3 * droop), stem = H - rise;
  auto axis = [&](double t) { return lean * (curve * stem * .35 * t * t) + V3{0, stem * t, 0}; };
  Limb trunk;
  trunk.flare = .35;
  const int segs = std::clamp(int(stem / (tr * 2.4)), 8, 22);
  for (int i = 0; i <= segs; ++i) {  // each ring steps out over the one above it
    double t = double(i) / segs, w = tr * (1.05 - .35 * t);
    trunk.p.push_back(axis(t)), trunk.r.push_back(w * (1 + .035 * rings));
    if (rings > 0 && i < segs) trunk.p.push_back(axis(t + .22 / segs)), trunk.r.push_back(w * (1 - .035 * rings));
  }
  trunk.p.push_back(axis(1) + V3{0, tr * 1.1, 0}), trunk.r.push_back(tr * .5);
  g.limbs.push_back(trunk);
  const V3 top = axis(1);
  const int n = int(std::lround(d.get("fronds")));
  const double half = d.get("frond_width") * L * .5;
  for (int i = 0; i < n; ++i) {
    // Old fronds hang low, the young ones stand in the middle.
    const double age = 1 - (i + .5) / n, az = i * kGolden + (r() - .5) * .25;
    const double el = 1.25 - age * (.75 + .75 * droop) + (r() - .5) * .15, fall = droop * (1.1 + .9 * age) + .35;
    const double length = L * (.82 + .25 * r()) * (1 - .18 * (1 - age));
    Ribbon rib;
    rib.region = "leaves", rib.fold = .3;
    V3 p = top + V3{0, tr * .6, 0};
    const int k = 12;
    const V3 across = polar(az + kTau / 4, 0);
    for (int s = 0; s <= k; ++s) {
      const double u = double(s) / k;
      const V3 dir = polar(az, el - fall * u * u - .3 * u);
      rib.spine.push_back(p), rib.width.push_back(L * .022 * (1 - .8 * u));
      if (s > 0) {
        const double w = half * (.25 + std::pow(std::sin(3.14159 * std::min(1.0, .1 + u * .82)), .7)) * .9;
        for (int side = -1; side < 2; side += 2) {
          Blade b;
          b.base = p, b.axis = unit(across * side + dir * (.45 + .5 * u) - V3{0, .22 + .5 * droop * age + .12 * r(), 0});
          b.face = unit(V3{0, 1, 0} + dir * .2), b.length = w * (.9 + .2 * r()), b.width = std::max(length / k * .62, w * .12);
          b.fold = -.12, b.cluster = top, b.hold = top.y, b.tone = (.8 + .28 * (1 - age)) * (.92 + .16 * u);
          g.blades.push_back(b);
        }
      }
      p = p + dir * (length / k);
    }
    Blade tip;
    tip.base = rib.spine.back(), tip.axis = unit(rib.spine.back() - rib.spine[size_t(k) - 1]), tip.face = {0, 1, 0};
    tip.length = half * .55, tip.width = length / k * .6, tip.cluster = top, tip.hold = top.y;
    g.blades.push_back(tip), g.ribbons.push_back(rib);
  }
  g.crown = top - V3{0, L * .4, 0}, g.soft = .3;
  g.flex = 1.3, g.sway_floor = top.y * .95;
  return g;
}

}  // namespace tessera::plant
