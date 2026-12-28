// Roe archetype: eggs hung in their silk. A husk of crossing strands about
// each, open enough to see the yolk that shines in it, and long threads that
// run together where the bunch hangs. The place it hangs from is the origin.
#include <algorithm>
#include <cmath>

#include "works.hpp"

namespace tessera::body {

namespace {

struct Egg { V3 at; double r, high; V3 up; };
std::vector<Egg> eggs_of(const Design& d) {
  const int n = int(d.get("count"));
  const double l = d.get("length"), r = l * d.get("girth") / 2, drop = d.get("drop");
  std::vector<Egg> all;
  for (int i = 0; i < n; ++i) {
    const double a = i * 2.399963, size = 1 - .32 * noise3({i * 3.7, 1.5, 8.1}), out = n > 1 ? r * (.55 + .62 * std::sqrt(double(i))) * 1.25 : 0;
    const V3 at{out * std::cos(a), -drop - l * (.5 + .42 * noise3({i * 5.1, 4.4, .7}) * std::sqrt(double(i))), out * std::sin(a)};
    all.push_back({at, r * size, l / 2 * size, unit(at * -1. + V3{0, drop * .6, 0})});
  }
  return all;
}
Rig roe_rig(const Design& d) {
  Rig r;
  const int top = r.add("knot", -1, {0, 0, 0});
  int i = 0;
  for (const Egg& e : eggs_of(d)) (void)e, r.add("egg" + std::to_string(i++), top, {0, 0, 0});
  return r;
}
std::vector<ClipSpec> roe_clips(const Design& d, const Rig&) { return {{"idle", kTau * std::sqrt((d.get("drop") + d.get("length") / 2) / 9.81) * 3, 48}}; }
Frame roe_motion(const Design&, const Rig& r, const std::string&, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  // Each swings on its thread, three times in a round, a little by itself.
  for (size_t i = 1; i < r.bones.size(); ++i) f.rot[i] = pitch(.018 * std::sin(p * kTau * 3 + double(i) * .8)) * roll(.014 * std::sin(p * kTau * 2 + double(i) * 1.7));
  return f;
}
V3 on_egg(const Egg& e, double t, double a, double by = 1) {
  // t: 0 at the top .. 1 below; fuller below.
  const V3 side = unit(cross(e.up, {.3, .1, 1})), way = cross(e.up, side);
  const double b = t * 3.14159265, r = e.r * by * std::sin(b) * (1 - .14 * std::cos(b));
  return e.at + e.up * (e.high * by * std::cos(b)) + side * (r * std::cos(a)) + way * (r * std::sin(a));
}

Mesh roe_skin(const Design& d, int level) {
  Works w;
  const V3 silk = colour(d, "base");
  const Material dry{.8f, 0, .5f, .3f};
  const int strands = level == 0 ? 15 : level == 1 ? 10 : 6, steps = level == 0 ? 30 : level == 1 ? 16 : 8, sides = level == 0 ? 5 : 3;
  const double l = d.get("length");
  uint16_t joint = 1;
  for (const Egg& e : eggs_of(d)) {
    w.hold = [joint](V3) { return Hold{{joint, 0, 0, 0}, {1, 0, 0, 0}}; };
    for (int s : {1, -1})
      for (int i = 0; i < strands; ++i) {
        std::vector<V3> way;
        const double from = i * kTau / strands + .5 * noise3({i * 2.1 + joint, double(s), 3.3});
        for (int k = 0; k <= steps; ++k) {
          const double t = .015 + .97 * k / steps;
          way.push_back(on_egg(e, t, from + s * (2.1 * t + .35 * std::sin(t * 7 + i * 1.9)), 1.02 + .035 * noise3({t * 6, i * 1.3, s * 2.})));
        }
        // Thick where strands run together at the ends, thin across the middle.
        w.tube(way, [&](double t) { return l * (.0065 + .020 * std::pow(std::fabs(2 * t - 1), 5) + .006 * noise3({t * 9, i * 3.1, 1.})); }, sides, silk, dry);
      }
    // Threads up to the knot, and some that trail from below.
    for (int i = 0; i < (level == 2 ? 1 : 3); ++i) {
      const V3 from = on_egg(e, .03, i * 2.1);
      std::vector<V3> way;
      for (int k = 0; k <= 8; ++k) { const double t = k / 8.; way.push_back(from * (1 - t) + V3{.02 * l * std::sin(i * 2.), 0, .02 * l * std::cos(i * 2.)} * t + V3{std::sin(t * 6.3 + i), 0, std::cos(t * 5 + i)} * (l * .02 * t * (1 - t) * 4)); }
      w.tube(way, [&](double t) { return l * (.006 - .002 * t); }, 3, silk, dry);
    }
    for (int i = 0; i < (level == 2 ? 0 : 5); ++i) {
      const V3 from = on_egg(e, .93, i * 1.3);
      std::vector<V3> way;
      const double far = l * (.5 + 1.1 * noise3({i * 4.1, joint * 2.3, 6.}));
      for (int k = 0; k <= 8; ++k) { const double t = k / 8.; way.push_back(from + V3{.09 * l * std::sin(t * 5 + i * 2.) * t, -far * t, .09 * l * std::cos(t * 4 + i) * t}); }
      w.tube(way, [&](double t) { return l * (.0050 - .0042 * t); }, 3, silk, dry);
    }
    ++joint;
  }
  Mesh m = w.done(roe_rig(d));
  m.charge.clear(), m.material = dry;
  return m;
}

Mesh roe_works(const Design& d, int level) {
  Works w;
  const V3 yolk = colour(d, "core");
  uint16_t joint = 1;
  for (const Egg& e : eggs_of(d)) {
    w.hold = [joint](V3) { return Hold{{joint, 0, 0, 0}, {1, 0, 0, 0}}; };
    // The yolk, uneven, and threads that hold it to the husk.
    const int rows = level == 0 ? 16 : level == 1 ? 10 : 6, sides = level == 0 ? 22 : level == 1 ? 12 : 7;
    std::vector<std::vector<V3>> all;
    for (int j = 1; j < rows; ++j) {
      std::vector<V3> ring;
      for (int k = 0; k < sides; ++k) { const double t = double(j) / rows, a = k * kTau / sides; ring.push_back(on_egg(e, t, a, .60 + .10 * noise3({t * 5, std::cos(a) * 2 + joint, std::sin(a) * 2}))); }
      all.push_back(std::move(ring));
    }
    const double beat = .5 * noise3({joint * 7.7, 2., 2.});
    w.rings(all, yolk, {.4f, 0, 0, .5f}, {1.3, beat, beat + .15}, false, true);
    for (int i = 0; i < (level == 2 ? 0 : 9); ++i) {
      const double t = .2 + .6 * ((i * 5) % 9) / 9., a = i * 2.4;
      w.tube({on_egg(e, t, a, .62), on_egg(e, t, a + .1, 1.0)}, [&](double) { return d.get("length") * .005; }, 4, yolk * .6, {.5f, 0, 0, .4f}, {.7, beat + .2, beat + .4}, false, false);
    }
    ++joint;
  }
  return w.done(roe_rig(d));
}

}  // namespace

const Kind& roe_kind() {
  static const Kind k{{"roe",
                       {{"length", .9, .02, 40, "metres of the longest egg"},
                        {"girth", .74, .4, 1, "width against the length"},
                        {"count", 5, 1, 12, "eggs in the bunch"},
                        {"drop", 1.6, .05, 60, "metres of thread over the first"}},
                       {"base", "core"},
                       {{"base", 0xd9d6c8}, {"core", 0xff8a2c}}},
                      roe_rig,
                      roe_clips,
                      roe_motion,
                      roe_skin,
                      roe_works};
  return k;
}

}  // namespace tessera::body
