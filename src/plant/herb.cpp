// Herbs: a tuft of blades (grasses, reeds) or fronds (ferns), with flower
// heads or seed heads on stems.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kHerb{"herb",
                      {{"height", .6, .05, 4, "height in metres"},
                       {"blades", 14, 0, 40, "leaves from the base"},
                       {"blade_width", .05, .01, .3, "leaf width against the height"},
                       {"spread", .35, .05, 1.2, "width of the tuft against the height"},
                       {"curl", .35, 0, 1, "how far the leaves bend outwards"},
                       {"fern", 0, 0, 1, "1 leaves become divided fronds"},
                       {"flowers", 0, 0, 20, "flower heads on stems"},
                       {"flower_size", .1, .03, .4, "flower diameter against the height"},
                       {"heads", 0, 0, 24, "seed or flower spikes on stems (reeds, cereals, lavender)"},
                       {"head_size", .12, .03, .4, "spike length against the height"}},
                      {"leaves", "stems", "flowers", "centre", "heads"},
                      {{"leaves", 0x5c8f3e}, {"stems", 0x4f7f36}, {"flowers", 0xf2c6ec}, {"centre", 0xf0b12a}, {"heads", 0x8a5a32}}};

Growth herb(const Design& d, Rng& r) {
  const double H = d.get("height"), bw = d.get("blade_width") * H, spread = d.get("spread") * H;
  const double curl = d.get("curl"), fern = d.get("fern");
  Growth g;
  const int blades = int(std::lround(d.get("blades")));
  for (int i = 0; i < blades; ++i) {
    double az = i * 2.39996 + (r() - .5) * .5, el = 1.45 - curl * (fern > .5 ? .6 : .95) - r() * .2;
    const bool frond = fern > .5;
    Ribbon b;
    V3 p = polar(az, 0) * (spread * .15 * r());
    V3 dir = polar(az, el);
    const double len = H * (.65 + .35 * r()) * (frond ? 1.15 : 1), tone = .85 + .25 * r();
    const int k = frond ? 13 : 5;
    const V3 across = polar(az + kTau / 4, 0);
    for (int s = 0; s <= k; ++s) {
      double u = double(s) / k;
      b.spine.push_back(p);
      b.width.push_back(frond ? H * .018 * (1 - .8 * u) : bw * std::pow(1 - u, .7) + bw * .05);
      // A frond carries leaflets on both sides, longest below the middle.
      for (int side = -1; frond && s > 1 && side < 2; side += 2) {
        Blade l;
        l.base = p, l.axis = unit(across * side + dir * (.3 + .5 * u) - V3{0, .1, 0}), l.face = {0, 1, 0};
        l.length = H * .2 * std::pow(std::sin(3.14159 * std::min(1.0, u * .86 + .12)), .8) * (.9 + .2 * r());
        l.width = len / k * .95, l.fold = .08, l.hold = p.y, l.tone = tone * (.8 + .3 * u);
        g.blades.push_back(l);
      }
      p = p + dir * (len / k);
      dir = unit(dir + V3{0, -curl * .45 / k * (frond ? 3.4 : 3), 0});
    }
    b.fold = frond ? .2 : .5;
    g.ribbons.push_back(b);
  }
  auto stem = [&](double az, double rise, double lenf) {
    Ribbon s;
    s.region = "stems";
    V3 p = polar(az, 0) * (spread * .2 * r()), dir = polar(az, rise);
    double len = H * lenf;
    for (int k = 0; k <= 3; ++k) s.spine.push_back(p + dir * (len * k / 3)), s.width.push_back(std::max(H * .012, bw * .3));
    g.ribbons.push_back(s);
    return p + dir * len;
  };
  const int flowers = int(std::lround(d.get("flowers")));
  const double fs = d.get("flower_size") * H;
  for (int i = 0; i < flowers; ++i) {
    V3 c = stem(i * 2.39996 + r() * .4, 1.3 + r() * .2, .85 + .2 * r());
    V3 face = unit(polar(i * 2.39996, 0) * (.5 + .4 * r()) + V3{0, 1, 0});
    V3 a = unit(cross(face, V3{0, 0, 1})), b = cross(face, a);
    for (int p = 0; p < 5; ++p) {
      double ang = p * kTau / 5;
      V3 out = a * std::cos(ang) + b * std::sin(ang);
      Ribbon petal;
      petal.region = "flowers", petal.up = face;
      petal.spine = {c, c + out * (fs * .3), c + out * (fs * .5)};
      petal.width = {fs * .12, fs * .42, fs * .12};
      g.ribbons.push_back(petal);
    }
    Ribbon eye;
    eye.region = "centre", eye.up = a;
    eye.spine = {c - face * (fs * .02) - b * (fs * .1), c + face * (fs * .03) + b * (fs * .1)};
    eye.width = {fs * .2, fs * .2};
    g.ribbons.push_back(eye);
  }
  const int heads = int(std::lround(d.get("heads")));
  const double hs = d.get("head_size") * H;
  for (int i = 0; i < heads; ++i) {
    double az = i * 2.39996 + r() * .4;
    V3 c = stem(az, 1.35 + r() * .15, .8 + .25 * r() - d.get("head_size") * .5);
    for (int k = 0; k < 2; ++k) {  // two crossed blades make a spike from any side
      Ribbon h;
      h.region = "heads", h.up = k ? V3{1, 0, 0} : V3{0, 0, 1};
      h.spine = {c, c + V3{0, hs * .5, 0}, c + V3{0, hs, 0}};
      h.width = {hs * .18, hs * .26, hs * .06};
      g.ribbons.push_back(h);
    }
  }
  g.flex = 2.2;
  return g;
}

}  // namespace tessera::plant
