// Medusa archetype: bells that swim by closing and opening. A ribbed dome with
// a heavy rim, hollow below, and a core that hangs in the middle; the rim is
// carried by flaps all round. Origin at the middle of the rim, the crown up.
#include <algorithm>
#include <cmath>

#include "works.hpp"

namespace tessera::body {

namespace {

constexpr int kFlaps = 12;
constexpr double kHinge = .5;  // share of the radius at which the flaps begin

Rig medusa_rig(const Design& d) {
  Rig r;
  const double R = d.get("width") / 2, H = d.get("height") * R * 2;
  const int bell = r.add("bell", -1, {0, 0, 0});
  for (int i = 0; i < kFlaps; ++i) {
    const double a = i * kTau / kFlaps;
    r.add("flap" + std::to_string(i), bell, {R * kHinge * std::cos(a), H * .7, R * kHinge * std::sin(a)});
  }
  return r;
}

std::vector<ClipSpec> medusa_clips(const Design& d, const Rig&) {
  const double t = std::sqrt(d.get("width"));
  return {{"idle", 1.6 * t, 24}, {"stroke", 1.1 * t, 32}};
}

// Closes fast, opens slowly.
double closed(double p) {
  p -= std::floor(p);
  const double u = p < .32 ? p / .32 : (1 - p) / .68;
  return u * u * (3 - 2 * u);
}
double dome_of(const Design& d, double q) { return d.get("height") * d.get("width") * std::pow(std::cos(std::min(1., q) * kTau / 4), .75); }
Hold held(double R, V3 p, bool core) {
  const double a = std::atan2(p.z, p.x), q = std::hypot(p.x, p.z) / R, out = core ? 0 : clamp((q - kHinge * .8) / (1 - kHinge * .8), 0, 1), w = out * out * (3 - 2 * out);
  const double s = (a < 0 ? a + kTau : a) / kTau * kFlaps, u = s - std::floor(s);
  const int i = int(std::floor(s)) % kFlaps;
  return {{0, uint16_t(1 + i), uint16_t(1 + (i + 1) % kFlaps), 0}, {float(1 - w), float(w * (1 - u)), float(w * u), 0}};
}

Frame medusa_motion(const Design&, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  const double much = clip == "stroke" ? .42 : .12;
  for (int i = 0; i < kFlaps; ++i) {
    const double a = i * kTau / kFlaps;
    f.rot[size_t(i + 1)] = axis_angle({std::sin(a), 0, -std::cos(a)}, much * closed(p + .035 * std::sin(a * 2 + .7)) + .03 * std::sin(p * kTau + a * 3));
  }
  return f;
}

Mesh medusa_skin(const Design& d, int level) {
  const double R = d.get("width") / 2, H = d.get("height") * R * 2, thick = d.get("rim") * R;
  const int ribs = int(d.get("ribs")), cols = ribs * (level == 0 ? 6 : level == 1 ? 4 : 2), rings = level == 0 ? 40 : level == 1 ? 24 : 12;
  struct Ring { double r, y, rib, core, band; };
  std::vector<Ring> line;
  const auto dome = [&](double q) { return dome_of(d, q); };
  for (int j = 1; j <= rings; ++j) {
    const double q = double(j) / rings, hoop = std::pow(std::max(0., std::cos(q * kTau * 4)), 10);
    line.push_back({R * q, dome(q) + .012 * R * hoop, 1, 0, std::max(hoop, clamp((q - .88) * 9, 0, 1))});
  }
  line.push_back({R + thick * .6, -thick * .3, .6, 0, 1}), line.push_back({R + thick * .5, -thick, .4, 0, 1}), line.push_back({R - thick * .6, -thick * 1.1, .3, 0, 1});
  for (int j = rings * 7 / 8; j >= rings / 5; --j) {
    const double q = double(j) / rings;
    line.push_back({R * q, dome(q) * .93 - thick * .5, -.6, 0, .15});
  }
  // The core: a drop below the crown.
  const double c = d.get("core") * R, top = dome(.2) * .9 - thick * .5;
  const bool machine = d.get("works") > 0;  // then there is a generator instead
  for (int j = 1; j <= 8 && !machine; ++j) {
    const double b = j / 9. * kTau / 2;
    line.push_back({c * std::sin(b) + .001 * R, top - c * .9 * (1 - std::cos(b)), 0, 1, 0});
  }
  std::vector<V3> at;
  std::vector<uint32_t> tris;
  Mesh m;
  auto skin = std::make_shared<Skin>();
  const V3 film = colour(d, "base"), rib = colour(d, "accent"), core = colour(d, "core");
  const auto put = [&](V3 p, double lit, double inner, double a) {
    at.push_back(p);
    V3 col = film * (1 - lit) + rib * lit;
    col = col * (1 - inner) + core * inner;
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.colors.insert(m.colors.end(), {float(col.x), float(col.y), float(col.z)});
    const Hold h = held(R, {std::cos(a) * std::hypot(p.x, p.z), p.y, std::sin(a) * std::hypot(p.x, p.z)}, inner > 0);
    skin->joint_ids.insert(skin->joint_ids.end(), h.joint.begin(), h.joint.end()), skin->weights.insert(skin->weights.end(), h.weight.begin(), h.weight.end());
  };
  put({0, H, 0}, 1, 0, 0);
  for (const Ring& g : line)
    for (int i = 0; i < cols; ++i) {
      const double a = i * kTau / cols, ridge = std::pow(std::fabs(std::cos(a * ribs / 2)), 8), lift = g.rib * ridge * .02 * R * std::min(1., g.r / R * 3);
      put({(g.r + lift * .5) * std::cos(a), g.y + lift, (g.r + lift * .5) * std::sin(a)}, g.core > 0 ? 0 : std::max(ridge, g.band), g.core, a);
    }
  put({0, machine ? top : top - c * 1.8, 0}, 0, machine ? 0 : 1, 0);
  const int n = int(line.size());
  const auto id = [&](int j, int i) { return uint32_t(1 + j * cols + i % cols); };
  const uint32_t last = uint32_t(at.size() - 1);
  for (int i = 0; i < cols; ++i) {
    tris.insert(tris.end(), {0u, id(0, i + 1), id(0, i)});
    for (int j = 0; j + 1 < n; ++j) tris.insert(tris.end(), {id(j, i), id(j, i + 1), id(j + 1, i + 1), id(j, i), id(j + 1, i + 1), id(j + 1, i)});
    tris.insert(tris.end(), {last, id(n - 1, i), id(n - 1, i + 1)});
  }
  m.indices = tris;
  m.compute_normals();
  skin->joints = joints_of(medusa_rig(d));
  m.skin = skin;
  m.material = {.35f, 0, .3f, .6f};
  return m;
}

// What drives it: a generator under the crown, struts with a hinge that go out
// to a ring in the rim, and conduits along them that carry its light outwards.
Mesh medusa_works(const Design& d, int level) {
  Works w;
  if (!(d.get("works") > 0)) return {};
  const double R = d.get("width") / 2, thick = d.get("rim") * R, c = d.get("core") * R;
  w.hold = [R](V3 p) { return held(R, p, false); };
  const V3 iron{.050, .052, .052}, bone{.36, .36, .33}, light = colour(d, "core");
  const Material metal{.42f, .85f, 0, .5f}, shell{.55f, 0, .1f, .5f}, lamp{.6f, 0, 0, .3f};
  const int n = level == 0 ? 16 : level == 1 ? 9 : 5, struts = level == 2 ? 8 : 16, steps = level == 0 ? 28 : level == 1 ? 16 : 8;
  const auto under = [&](double q, double by) { return dome_of(d, q) * .93 - thick * .5 - by * R; };
  const auto spot = [&](double q, double a, double by) { return V3{R * q * std::cos(a), under(q, by), R * q * std::sin(a)}; };
  const auto even = [](double r) { return [r](double) { return r; }; };
  const double top = dome_of(d, .2) * .9 - thick * .5, y = top - c * .95;
  // The generator: a bulb in a cage between two turned caps, and a nozzle below.
  w.ball({0, y, 0}, {0, 1, 0}, c * .66, c * .80, n * 2, light, lamp, {1.5, 0, 0});
  w.turned({0, y, 0}, {0, 1, 0}, {{c * .20, c * 1.9}, {c * .34, c * 1.75}, {c * .34, c * 1.45}, {c * .62, c * 1.30}, {c * .74, c * 1.02}, {c * .66, c * .92}}, n * 2, iron, metal);
  w.turned({0, y, 0}, {0, 1, 0}, {{c * .66, -c * .92}, {c * .76, -c * 1.0}, {c * .70, -c * 1.22}, {c * .48, -c * 1.36}, {c * .52, -c * 1.52}, {c * .36, -c * 1.66}, {c * .40, -c * 1.80}, {c * .22, -c * 2.1}}, n * 2, iron, metal);
  w.turned({0, y, 0}, {0, 1, 0}, {{c * .545, -c * 1.39}, {c * .56, -c * 1.43}, {c * .545, -c * 1.47}}, n * 2, light, lamp, {1.2, .05, .05});
  for (int i = 0; i < 8; ++i) {
    const double a = (i + .5) * kTau / 8;
    std::vector<V3> way;
    for (int k = 0; k <= 8; ++k) { const double b = (k / 8. - .5) * kTau / 2 * .84; way.push_back({c * .86 * std::cos(b) * std::cos(a), y + c * 1.02 * std::sin(b), c * .86 * std::cos(b) * std::sin(a)}); }
    w.tube(way, [&](double t) { return c * (.035 + .02 * std::fabs(t - .5)); }, 6, bone, shell);
  }
  // Struts: an arch of bone, a conduit under it, posts between, a hinge.
  for (int i = 0; i < struts; ++i) {
    const double a = (i + .5) * kTau / struts, q0 = c * .74 / R, q1 = .965;
    std::vector<V3> arch, vein;
    for (int k = 0; k <= steps; ++k) {
      const double t = double(k) / steps, q = q0 + (q1 - q0) * t, deep = .034 * std::sin(std::min(1., t * 1.1 + .12) * 2.6) + .008;
      arch.push_back(spot(q, a, .010)), vein.push_back(spot(q, a, .010 + deep));
    }
    w.tube(arch, [&](double t) { return R * (.0085 - .0045 * t) * (1 + .35 * std::pow(std::fabs(std::cos(t * kTau * 3)), 12)); }, level == 0 ? 8 : 5, iron, metal);
    w.tube(vein, [&](double t) { return R * (.0050 - .0022 * t); }, level == 0 ? 7 : 4, light, lamp, {.9, .06, .92});
    if (level < 2) {
      for (int k = 2; k < steps; k += level == 0 ? 3 : 4) w.tube({arch[size_t(k)], vein[size_t(k)]}, even(R * .0022), 5, iron, metal, {}, false, false);
      const V3 at = spot(kHinge, a, .022), axis{-std::sin(a), 0, std::cos(a)};
      w.turned(at, axis, {{R * .010, -R * .022}, {R * .017, -R * .020}, {R * .017, -R * .006}, {R * .012, -R * .005}, {R * .012, R * .005}, {R * .017, R * .006}, {R * .017, R * .020}, {R * .010, R * .022}}, n, bone, shell);
    }
    // Where the light arrives: a bead on the ring in the rim.
    w.ball({R * std::cos(a), -thick * .9, R * std::sin(a)}, {0, 1, 0}, R * .0085, R * .012, level == 0 ? 10 : 6, light, lamp, {1.3, .96, .96});
  }
  const int round = level == 0 ? 192 : level == 1 ? 96 : 48;
  for (const auto& [q, by, r] : std::initializer_list<std::array<double, 3>>{{.30, .012, .0036}, {.66, .012, .0032}, {.88, .010, .0030}}) {
    std::vector<V3> way;
    for (int k = 0; k < round; ++k) way.push_back(spot(q, k * kTau / round, by));
    w.tube(way, even(R * r), level == 0 ? 6 : 4, iron, metal, {}, true);
  }
  std::vector<V3> hoop;
  for (int k = 0; k < round; ++k) { const double a = k * kTau / round; hoop.push_back({R * .985 * std::cos(a), -thick * .85, R * .985 * std::sin(a)}); }
  w.tube(hoop, [&](double t) { return R * (std::pow(std::fabs(std::cos(t * (round - 1.) / round * kTau * 8)), 30) > .3 ? .0088 : .0058); }, level == 0 ? 8 : 5, iron, metal, {}, true);
  return w.done(medusa_rig(d));
}

}  // namespace

const Kind& medusa_kind() {
  static const Kind k{{"medusa",
                       {{"width", .3, .01, 300, "across the bell, metres"},
                        {"height", .3, .1, 1, "height of the bell against its width"},
                        {"ribs", 24, 8, 48, "ribs from the crown to the rim, whole number"},
                        {"rim", .06, .01, .2, "thickness of the rim against the radius"},
                        {"core", .16, .02, .4, "size of the core against the radius"},
                        {"works", 0, 0, 1, "1 for one that is part machine: a generator under the crown, hinged struts and conduits that carry its light to the rim; 0 all flesh"}},
                       {"base", "accent", "core"},
                       {{"base", 0x8fa39a}, {"accent", 0xe9e6d2}, {"core", 0xffe7a0}}},
                      medusa_rig,
                      medusa_clips,
                      medusa_motion,
                      medusa_skin,
                      medusa_works};
  return k;
}

}  // namespace tessera::body
