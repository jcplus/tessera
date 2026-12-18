// Palms: a ringed stem, curved or straight, crowned by arching fronds.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kPalm{"palm",
                      {{"height", 9, 1.5, 30, "height in metres"},
                       {"trunk", .025, .01, .08, "stem radius against the height"},
                       {"curve", .3, 0, 1, "sideways bend of the stem"},
                       {"fronds", 12, 4, 30, "number of fronds"},
                       {"frond_length", .38, .1, .8, "frond length against the height"},
                       {"frond_width", .16, .05, .4, "frond width against its length"},
                       {"droop", .55, 0, 1, "0 fronds stand up, 1 they hang"},
                       {"rings", 1, 0, 3, "bark rings: 0 smooth, higher for more marked rings"}},
                      {"bark", "leaves"},
                      {{"bark", 0x7a654c}, {"leaves", 0x3f7f3a}}};

Growth palm(const Design& d, Rng& r) {
  const double H = d.get("height"), tr = d.get("trunk") * H, curve = d.get("curve");
  const double L = d.get("frond_length") * H, droop = d.get("droop");
  Growth g;
  g.wood_cell = std::max(tr * .4, H * .01), g.wood_blend = tr * .5;
  g.rings = d.get("rings") > 0 ? 1 / (tr * (3.2 - d.get("rings"))) : 0;
  const double lean = r() * kTau;
  const double stem = H - L * .25;
  V3 prev{0, -tr * .3, 0};
  const int segs = 8;
  for (int i = 1; i <= segs; ++i) {
    double t = double(i) / segs, off = curve * stem * .35 * t * t;
    V3 p{std::sin(lean) * off, stem * t, std::cos(lean) * off};
    double r0 = tr * (1.3 - .45 * (i - 1) / segs), r1 = tr * (1.3 - .45 * i / segs);
    g.wood.push_back(part(prev, p, r0, r1, "bark"));
    prev = p;
  }
  V3 top = prev;
  g.wood.push_back(part(top - V3{0, tr, 0}, top + V3{0, tr * 1.2, 0}, tr * 1.25, tr * .7, "bark"));
  const int n = int(std::lround(d.get("fronds")));
  const double fw = d.get("frond_width") * L;
  for (int i = 0; i < n; ++i) {
    double az = i * 2.39996 + (r() - .5) * .3, el = .95 - .5 * droop + (r() - .5) * .35 + (i % 3 == 0 ? .3 : 0);
    Ribbon f;
    f.fold = .45;
    V3 p = top + V3{0, tr * .8, 0};
    const int k = 12;
    for (int s = 0; s <= k; ++s) {
      double u = double(s) / k;
      f.spine.push_back(p);
      double w = fw * std::pow(std::sin(3.14159 * std::min(1.0, u * 1.08 + .02)), .7);
      f.width.push_back(s % 2 ? w * .62 : w);  // leaflets
      double a = el - droop * 2.1 * u * u - .4 * u;
      p = p + polar(az, a) * (L / k);
    }
    g.ribbons.push_back(f);
  }
  g.flex = 1.3, g.sway_floor = top.y * .85;
  return g;
}

}  // namespace tessera::plant
