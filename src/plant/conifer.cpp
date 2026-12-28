// Conifers: a straight stem with whorls of boughs fringed with needle
// sprays, or (old pines) open limbs that carry flat pads of needles.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

const Archetype kConifer{"conifer",
                         {{"height", 12, .5, 90, "height in metres"},
                          {"age", .5, 0, 1, "habit: 0 sapling, .5 grown, 1 ancient"},
                          {"trunk", .025, .008, .08, "trunk radius at the base against the height"},
                          {"flare", .35, 0, 1.5, "root flare at the foot"},
                          {"bole", .1, 0, .8, "bare stem below the crown, share of the height"},
                          {"width", .4, .08, 1.2, "crown diameter at its widest against the height"},
                          {"shape", 0, 0, 1, "0 cone, 1 column with a rounded top and upswept boughs"},
                          {"tiers", 14, 3, 30, "whorls of boughs"},
                          {"boughs", 7, 3, 10, "boughs in a whorl"},
                          {"droop", .3, 0, 1, "boughs bending down, with hanging sprays"},
                          {"layering", .5, 0, 1, "0 a closed crown, 1 clearly separated tiers"},
                          {"pads", 0, 0, 1, "1 open crooked limbs with flat pads of needles instead of whorls"},
                          {"fullness", .8, .1, 1, "how densely the boughs are needled"},
                          {"deciduous", 0, 0, 1, "1 needles turn in autumn and fall (larch)"}},
                         {"bark", "leaves", "cones"},
                         {{"bark", 0x5a3f30}, {"leaves", 0x2c5a3f}, {"cones", 0x7a5534}}};

namespace {

Growth open_crown(const Design& d, double tr, double old, Rng& r) {
  const double H = d.get("height"), bole = d.get("bole") * H, R = d.get("width") * H / 2, full = d.get("fullness");
  Growth g;
  Skeleton s;
  Habit h;
  h.step = H * .02;
  const double top = H * .93;
  s.add({0, 0, 0}, -1, true);
  V3 away = polar(r() * kTau, 0);
  std::vector<int> trunk = stem(s, 0, unit(V3{0, 1, 0} + away * (.05 + .08 * old)), top, h.step, .06, V3{0, 3, 0} - away * .12, true, r);
  s.n[size_t(trunk.back())].closed = false;
  // Pads of needles at the ends of the limbs, the widest low in the crown.
  Envelope e;
  e.centre = {0, (bole + H) / 2, 0}, e.radius = {R, (H - bole) / 2, R}, e.floor = bole * .85;
  const int pads = int(std::lround(d.get("tiers")));
  const double turn = r() * kTau;
  for (int i = 0; i < pads; ++i) {
    double u = pads > 1 ? double(i) / (pads - 1) : 1, az = turn + i * kGolden + (r() - .5) * .5;
    double size = R * (.5 - .1 * u) * (.8 + .4 * r()), out = std::max(0.0, R * (1 - .85 * u * u) - size) * (.75 + .35 * r());
    double y = bole + (H - bole) * (.08 + .86 * u);
    V3 c = V3{0, y, 0} + polar(az, 0) * (i + 1 == pads ? 0 : out);
    V3 foot = s.n[size_t(trunk[std::min(trunk.size() - 1, size_t(std::max(0.0, (y - out * .35) / top * double(trunk.size()) - 1)))])].p;
    c.x += foot.x, c.z += foot.z;
    e.pads.push_back({c, size});
    if (i + 1 == pads) continue;
    size_t k = std::min(trunk.size() - 1, size_t(std::max(0.0, (y - out * .35) / top * double(trunk.size()) - 1)));
    V3 to = c - s.n[size_t(trunk[k])].p;
    std::vector<int> limb = stem(s, trunk[k], unit(to), std::max(h.step, len(to) * .8), h.step, .14, V3{0, .25, 0}, true, r);
    for (size_t j = limb.size() / 2; j < limb.size(); ++j) s.n[size_t(limb[j])].closed = false;
  }
  h.sense = H * .2, h.kill = H * .032, h.wobble = .4, h.kink = .12, h.points = int(500 + 700 * full), h.limit = 2400;
  h.tropism = {0, .08, 0};
  colonize(s, e, h, r);
  // Dead stubs below the crown.
  for (int i = 0; i < 7; ++i) {
    int k = trunk[size_t((.35 + .6 * r()) * bole / top * double(trunk.size()))];
    stem(s, k, polar(r() * kTau, r() * .5 - .2), H * (.012 + .022 * r()), h.step, .1, {}, true, r);
  }
  relax(s, 2);
  thicken(s, H * .0016, tr);
  clothe(g, s, H, H * .0021, d.get("flare"), 0);
  // Stubs carry no needles: only shoots inside the pads do.
  for (Node& n : s.n)
    if (n.p.y < bole * .97) n.hang = true;
  Foliage f;
  double area = 0;
  for (const auto& pad : e.pads) area += 5.2 * pad.second * pad.second;
  f.size = H * .046, f.aspect = .42, f.reach = 3, f.lift = .75, f.scatter = .7;
  const double want = 3.0 * full * area / (.5 * f.size * f.size * f.aspect);
  f.count = int(std::min(want, 3800.0)), f.size *= std::pow(std::max(1.0, want / 3800), .4);
  dress(g, s, f, H, r);
  return g;
}

}  // namespace

Growth conifer(const Design& d, Rng& r) {
  const double H = d.get("height"), young = std::max(0.0, 1 - 2 * d.get("age")), old = std::max(0.0, 2 * d.get("age") - 1);
  const double tr = d.get("trunk") * H * (1 - .35 * young) * (1 + .4 * old);
  if (d.get("pads") >= .5 && young < .5) {
    Growth g = open_crown(d, tr, old, r);
    g.soft = .68, g.flex = .7;
    return g;
  }
  const double bole = d.get("bole") * H * (1 - .8 * young), R = d.get("width") * H / 2 * (1 + .35 * young);
  const double shape = d.get("shape"), droop = d.get("droop"), layer = d.get("layering"), full = d.get("fullness") * (1 - .2 * old);
  const int tiers = std::max(3, int(std::lround(d.get("tiers") * (1 - .45 * young)))), boughs = int(std::lround(d.get("boughs")));
  const double swept = eased((shape - .45) / .4);  // columns hold their boughs up
  Growth g;
  g.crown = {0, bole + (H - bole) * .4, 0};
  const double bend = (r() - .5) * .03 * H, bend_z = (r() - .5) * .03 * H;
  auto axis = [&](double y) { return V3{bend * std::sin(y / H * 2.6), y, bend_z * std::sin(y / H * 2.1)}; };
  Limb trunk;
  trunk.flare = d.get("flare");
  for (int i = 0; i <= 12; ++i) {
    double t = i / 12.0;
    trunk.p.push_back(axis(H * .97 * t)), trunk.r.push_back(tr * (1 - .95 * std::pow(t, .85)));
  }
  g.limbs.push_back(trunk);
  const double span = H - bole, tier = span / (tiers + .6);
  double turn = r() * kTau;
  for (int i = 0; i < tiers; ++i) {
    turn += .7 + r() * .9;
    for (int j = 0; j < boughs; ++j) {
      // Tiers spread into each other unless they are kept apart.
      double y = bole + tier * (i + .35) + tier * (1 - layer) * (r() - .5) * 1.1, t = std::clamp((y - bole) / span, 0.0, 1.0);
      double cone = std::pow(1 - t, .92), column = .85 * std::sqrt(std::max(0.0, 1 - std::pow(t, 5))) * (.55 + .45 * std::min(1.0, t * 5));
      double rr = R * (cone * (1 - shape) + column * shape) * (.82 + .3 * r()) + H * .012;
      double az = turn + j * kTau / boughs + (r() - .5) * .5;
      // Low boughs sink, high ones rise; the ends turn up again.
      double el = .28 * t - droop * .75 * (1 - t) + .9 * swept * (.75 + .25 * t), curl = (.25 + .35 * droop) * (1 - swept);
      const double length = rr / std::max(.35, std::cos(el));
      const int m = std::clamp(int(std::lround(length / (H * .03))), 2, 6);
      Limb limb;
      V3 p = axis(y), dir;
      limb.p.push_back(p), limb.r.push_back(std::min(tr * .3, H * .0012 + rr * .022));
      const V3 root = p;
      const size_t first = g.blades.size();
      for (int k = 1; k <= m; ++k) {
        double u = double(k) / m, a = el - .3 * droop * u + curl * u * u;
        dir = polar(az + (r() - .5) * .12, a);
        p = p + dir * (length / m);
        p.y = std::max(p.y, H * .015);
        limb.p.push_back(p), limb.r.push_back(limb.r[0] * (1 - .85 * u));
        const V3 up = unit(V3{0, 1, 0} - dir * dir.y), side = cross(dir, up);
        auto spray = [&](V3 to, double long_, double wide, double tone) {
          Blade b;
          V3 q = random_unit(r);
          b.base = p - dir * (length / m * .6 * r()), b.axis = unit(to + q * .16);
          q = random_unit(r);
          b.face = unit(up + q * .45), b.length = long_ * (.85 + .35 * r()), b.width = wide, b.fold = -.12;
          b.axis.y = std::max(b.axis.y, (H * .004 - b.base.y) / b.length);
          b.cluster = root + (p - root) * .35 - V3{0, rr * .25, 0}, b.hold = y, b.tone = tone;
          g.blades.push_back(b);
        };
        const double reach = std::max(H * .022, length * (.2 + .46 * (1 - u))) * (.75 + .25 * full), wide = std::max(H * .013, std::min(reach * .55, length / m * 1.5)) * (.65 + .6 * full);
        for (int sd = -1; sd < 2; sd += 2) {
          spray(dir * .75 + side * (sd * (1 - .45 * swept)) - V3{0, .12 + .3 * droop, 0}, reach, wide, .94 + .12 * u);
          // Second-order sprays hang from drooping boughs, or stand on stiff ones.
          if (r() < full) spray(dir * .5 + side * (sd * .45) + V3{0, droop > .25 ? -.95 * droop : .45, 0}, reach * .62, wide * .8, .9);
        }
        spray(dir + up * .12, length / m * 1.5 + H * .008, wide, k == m ? 1.12 : 1);
      }
      g.boughs.push_back({g.limbs.size(), first, g.blades.size()});
      g.limbs.push_back(limb);
    }
  }
  // The leader: short sprays all round the top of the stem.
  const int crown = 22;
  for (int i = 0; i < crown; ++i) {
    double u = double(i) / crown;
    Blade b;
    b.base = axis(H * (.9 + .065 * u)), b.axis = polar(i * kGolden, .35 + .95 * u);
    b.face = {0, 1, 0}, b.length = (H * .97 + H * .03 - H * (.9 + .065 * u)) * (.55 + .3 * (1 - u)) + H * .008, b.width = b.length * .38;
    b.cluster = axis(H * .9), b.hold = H * .9, b.tone = 1.08;
    g.blades.push_back(b);
  }
  g.soft = .55, g.flex = .7;
  return g;
}

}  // namespace tessera::plant
