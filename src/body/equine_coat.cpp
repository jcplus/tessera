// What is seen of a horse: coat, hooves, eyes, mane and tail. Marks are lines
// across the standard horse; faces are cut along them.
#include <algorithm>
#include <cmath>

#include "equine.hpp"
#include "shell.hpp"

namespace tessera::body {

namespace {

// Places on the standard horse, metres.
constexpr double kEyeY = 1.782, kEyeZ = 1.352;

double bump(double x, double at, double wide) { return std::exp(-(x - at) * (x - at) / (wide * wide)); }

// How far a place is from the edge of a stripe, dark above zero, in shares of
// the way from one stripe to the next. Stripes stand on the trunk, turn over
// the croup, ring the legs and cross the neck and the face.
double stripes(const Point& p) {
  const V3& r = p.rest;
  const double legs = ramp(1.0 - r.y, 0, .16) * std::max(ramp(r.z, .42, .58), ramp(-r.z, .12, .28)), rump = ramp(-.12 - r.z, 0, .30) * (1 - legs);
  const V3 along = unit(V3{0, .78, .62});
  const double neck = ramp(r.z, .50, .80) * ramp(r.y, 1.0, 1.25);
  const double trunk = (r.z + .10 * (r.y - 1.2)) / .118;
  // Over the croup they lean until they lie level on the thigh.
  const double about = std::atan2(1.62 - r.y, -.05 - r.z);
  const double croup = -about * 5.6 + 3.0;
  const double column = dot(r - V3{0, 1.2, .62}, along) / .085 + 5.4;
  const double ring = -r.y / .072 + (r.z > 0 ? 18.9 : 9.2);  // in step with the trunk where they meet
  const double face = ramp(r.z, 1.12, 1.22) * ramp(r.y, 1.30, 1.4);
  double at = trunk + (croup - trunk) * smooth(rump);
  at += (column - at) * smooth(neck);
  at += (ring - at) * smooth(legs);
  at += (dot(r, unit(V3{0, -.35, .94})) / .058 - at) * smooth(face);
  at += .55 * (noise3(r * 3.1 + V3{7, 3, 1}) - .5) + .25 * (noise3(r * 9) - .5);
  double dark = std::sin(at * kTau) - .12;
  dark -= 2.2 * ramp(r.y, 1.02, .80) * ramp(.16 - std::fabs(r.x), 0, .12) * (1 - legs);  // the belly is plain
  return dark * .16;
}

}  // namespace

Mesh saddle_up(const Design& d, const Horse& h, int level) {
  const double s = h.size;
  Shell all{h.points[size_t(level)], h.tris[size_t(level)]};
  const Colour base = colour_of(d.color("base")), belly = colour_of(d.color("belly")), accent = colour_of(d.color("accent")), face = colour_of(d.color("face")),
               legs = colour_of(d.color("legs")), hoof = colour_of(d.color("hoof")), nose = colour_of(d.color("nose")), eyes = colour_of(d.color("eyes")), white = colour_of(d.color("white"));
  const bool dark_legs = d.colors.count("legs") && d.pattern != "stripes";
  const Material hair{.62f, 0, .45f, .35f}, horn{.45f, 0, 0, .5f}, wet{.08f, 0, 0, 1}, strand{.55f, 0, .1f, .4f};
  Painter out;
  const auto stay = [](const Point& p) { return p.p; };

  // The coronet slopes from the front of the hoof to the heel.
  auto in_hoof = [](const Point& p) {
    const double z0 = p.rest.z > 0 ? .60 : -.66;
    return .098 + .20 * (p.rest.z - z0 - .06) - p.rest.y;
  };
  auto eye_off = [](const Point& p) { return p.rest.z > 1.2 ? std::hypot((p.rest.y - kEyeY) * 1.25, p.rest.z - kEyeZ) - .021 : 1.; };
  const double socks = d.get("socks"), blaze = d.get("blaze");
  auto marked = [&](const Point& p) {
    const V3& r = p.rest;
    double m = -1;
    if (socks > 0) m = std::max(m, .10 + .42 * socks + .05 * (noise3(r * 9) - .5) - r.y);
    if (blaze > 0 && r.z > 1.15 && r.y > 1.32) m = std::max(m, .012 + .030 * blaze * (1 + .5 * bump(r.y, 1.84, .05)) + .012 * (noise3(r * 14) - .5) - std::fabs(r.x) - .5 * std::max(0.0, 1.46 - r.y) - .8 * std::max(0.0, r.y - 1.90));
    return m;
  };
  auto dark = [&](const Point& p) {
    const V3& r = p.rest;
    if (d.pattern == "stripes") return r.z > 1.42 + .25 * (1.45 - r.y) && r.y < 1.6 ? -.01 : stripes(p);
    if (d.pattern == "spots") return (noise3(r * 17) - .70) * .12;
    if (d.pattern == "patches") return (noise3(V3{r.x + (r.x > 0 ? 9 : 0), r.y, r.z} * 2.6) - .56) * .3;
    return -1.;
  };

  // The coat: lighter below, darker down the legs, the skin bare at the muzzle.
  auto coat = [&](bool deep) {
    return [&, deep](const Point& p, const V3& n) {
      const V3& r = p.rest;
      Colour c = deep ? accent : mix(base, face, ramp(r.z, 1.05, 1.25) * ramp(r.y, 1.2, 1.4));
      if (!deep) {
        c = mix(c, belly, .9 * p.arm * smooth(ramp(-n.y + .5 * (1.0 - r.y), .1, .75)));
        const double knee = r.z > 0 ? .52 : .66;
        if (dark_legs || d.pattern == "none") c = mix(c, dark_legs ? legs : legs * .22, smooth(ramp(knee + .10 - r.y, 0, .22)));
      }
      const double muzzle = smooth(ramp(r.z + .35 * (1.45 - r.y), 1.435, 1.52)) * ramp(1.62 - r.y, 0, .05);
      c = mix(c, nose, .88 * muzzle);
      if (r.y > 1.86 && r.z > 1.0 && std::fabs(r.x) > .03) c = c * (1 - .45 * ramp(n.z, .2, .8));  // inside the ears
      c = c * (1 - .35 * bump(std::hypot((r.y - kEyeY) * 1.2, r.z - kEyeZ), .021, .012) * ramp(std::fabs(r.x), .03, .05));
      return c * (1 + .10 * cloud(r * 7) + .06 * cloud(r * 40));
    };
  };
  const bool two = d.pattern != "none";
  if (two && level == 0) refine(all, .026 * s, [&](const Point& p) { return std::fabs(dark(p)) < .10; });
  const bool marks = socks > 0 || blaze > 0;
  // The pattern is cut first, through hooves and eyes too, so that every edge meets its like.
  for (int deep = 0; deep < (two ? 2 : 1); ++deep) {
    const Shell part = two ? cut(all, [&](const Point& p) { return deep ? dark(p) : -dark(p); }) : all;
    const Shell above = cut(part, [&](const Point& p) { return -in_hoof(p); }), rest = cut(above, eye_off);
    out.add(cut(above, [&](const Point& p) { return -eye_off(p); }), stay, [&](const Point&, const V3&) { return eyes; }, wet, false);
    out.add(cut(part, in_hoof), stay, [&](const Point& p, const V3& n) { return hoof * (n.y < -.6 ? .5 : 1 + .25 * std::sin(p.rest.y * 260)); }, horn, false);
    if (marks) out.add(cut(rest, marked), stay, [&](const Point& p, const V3&) { return mix(white, nose, .6 * ramp(p.rest.z, 1.53, 1.60)) * (1 + .06 * cloud(p.rest * 30)); }, hair, false);
    out.add(marks ? cut(rest, [&](const Point& p) { return -marked(p); }) : rest, stay, coat(deep), hair, false);
  }

  // Hair: ribbons that taper, laid out from their roots.
  auto roll_of = [](int i, int k) { const double v = std::sin((i * 11 + k) * 12.9898 + 2.3) * 43758.5453; return v - std::floor(v); };
  auto ribbon = [&](const std::vector<V3>& at, V3 up, double wide, Colour c, auto holds) {
    const uint32_t first = uint32_t(out.m.positions.size() / 3);
    for (size_t k = 0; k < at.size(); ++k) {
      const double along = double(k) / double(at.size() - 1), w = wide * .5 * std::pow(1 - along, .6) + .0008 * s;
      const V3 run = unit(at[std::min(k + 1, at.size() - 1)] - at[k ? k - 1 : 0]), side = unit(cross(up, run)), n = unit(cross(run, side));
      Point p;
      holds(p, along, at[k]);
      for (int e = -1; e <= 1; ++e) out.vertex(p, at[k] + side * (w * e) - n * (e ? w * .3 : 0), unit(n + side * (.6 * e)), c * ((.75 + .4 * along) * (e ? .85 : 1.05)), strand);
    }
    for (uint32_t k = 0; k + 1 < uint32_t(at.size()); ++k)
      for (uint32_t e = 0; e < 2; ++e) {
        const uint32_t a = first + k * 3 + e;
        out.m.indices.insert(out.m.indices.end(), {a, a + 1, a + 4, a, a + 4, a + 3, a, a + 4, a + 1, a, a + 3, a + 4});
      }
  };
  const double mane = d.get("mane"), tail = d.get("tail");
  const bool stands = d.get("mane_up") > .5;
  const size_t ridge = h.crest.size();
  if (mane > .01 && ridge > 2) {
    const int count = level == 0 ? 340 : level == 1 ? 90 : 26;
    const int j0 = h.rig.find("chest"), j1 = h.rig.find("neck"), j2 = h.rig.find("neck2"), j3 = h.rig.find("head");
    auto hold = [&](Point& p, double t) {  // the joint that carries the crest there
      const double a = t < .15 ? t / .15 * .5 + .5 : 1;
      if (t < .5) p.joint = {uint8_t(j1), uint8_t(j0), uint8_t(j2), 0}, p.weight = {float(a * (1 - t)), float(1 - a), float(a * t), 0};
      else p.joint = {uint8_t(j2), uint8_t(j1), uint8_t(j3), 0}, p.weight = {float(.5 + .5 * (.5 - std::fabs(t - .75)) * 0), float(1 - t), float(t - .5), 0};
      float total = 0;
      for (float w : p.weight) total += w;
      for (float& w : p.weight) w /= total;
    };
    for (int i = 0; i < count; ++i) {
      const double t = (i + roll_of(i, 0)) / count, x = t * double(ridge - 1);
      const size_t a = std::min(size_t(x), ridge - 2);
      const V3 root = h.crest[a] + (h.crest[a + 1] - h.crest[a]) * (x - double(a)), up = unit(h.crest_out[a] + (h.crest_out[a + 1] - h.crest_out[a]) * (x - double(a)));
      const V3 run = unit(h.crest[a + 1] - h.crest[a]);
      const double grows = std::min(1.0, .35 + 4 * std::min(t, 1 - t * .8));
      const double length = mane * grows * (stands ? .85 + .25 * roll_of(i, 1) : .55 + .65 * roll_of(i, 1)) * (stands ? 1 : s);
      const double tone = .6 + .8 * roll_of(i, 2), wide = h.neck * (level == 0 ? .21 : level == 1 ? .5 : 1.2);
      std::vector<V3> at;
      V3 facing;
      const Colour c = d.pattern == "stripes" && stands ? (std::sin(t * 60) > -.1 ? accent : base) : accent * tone;
      if (stands) {
        const V3 lean = unit(up + run * (.25 * (roll_of(i, 3) - .5) + .1) + V3{(roll_of(i, 4) - .5) * .35, 0, 0});
        for (int k = 0; k < 4; ++k) at.push_back(root - up * (.008 * s) + V3{(roll_of(i, 5) - .5) * .03 * s, 0, 0} + lean * (length * k / 3));
        facing = {1, 0, 0};
      } else {
        // Falls to the right, over the side of the neck; the first locks part.
        const double side = roll_of(i, 3) < .15 ? 1 : -1, slant = (roll_of(i, 7) - .35) * .5, wave = kTau * roll_of(i, 9);
        const V3 down = unit(V3{0, -1, 0} - run * (dot(V3{0, -1, 0}, run) * .55)), out_ = V3{side, 0, 0};
        const int steps = level == 0 ? 6 : 4;
        for (int k = 0; k <= steps; ++k) {
          const double go = double(k) / steps, l = length * go;
          const double off = h.neck * (.95 * std::min(1.0, std::sqrt(l / (h.neck * 1.7)))) + (.010 + .012 * roll_of(i, 5)) * s;
          at.push_back(root + up * (.012 * s * (1 - go) * (1 + roll_of(i, 6))) + out_ * (k ? off : 0) + down * (l * std::min(1.0, .55 + .6 * go)) - run * (slant * l * (1 - .4 * go) + .010 * s * std::sin(wave + 4 * go)) + V3{side * (roll_of(i, 10) - .5) * .02 * s * (1 - go), 0, 0});
        }
        facing = {side, .25, 0};
      }
      ribbon(at, facing, wide * (.7 + .6 * roll_of(i, 8)), c, [&](Point& p, double, V3) { hold(p, t); });
    }
    // Forelock, between the ears and over the brow.
    const V3 head = h.rig.bones[size_t(j3)].head;
    (void)head;
    for (int i = 0; !stands && i < count / 8; ++i) {
      std::vector<V3> at;
      const double x = (roll_of(i, 11) - .5) * .05 * s, length = .75 * mane * s * (.7 + .5 * roll_of(i, 12));
      for (int k = 0; k <= 4; ++k) at.push_back(h.brow + V3{x * (1 + .35 * k), (.012 + .020 * std::sin(M_PI * k / 5.)) * s - length * .66 * k / 4, (.004 + .030 * std::sin(M_PI * k / 5.)) * s + length * .66 * k / 4});
      ribbon(at, {0, .6, .8}, .018 * s * (level ? 2 : 1), accent * (.6 + .8 * roll_of(i, 13)), [&](Point& p, double, V3) { p.joint = {uint8_t(j3), 0, 0, 0}, p.weight = {1, 0, 0, 0}; });
    }
  }
  if (tail > .01) {
    const int t0 = h.rig.find("tail1"), hips = h.rig.find("pelvis");
    const double length = tail, tuft = d.get("tail_tuft");
    const V3 step[3] = {h.rig.bones[size_t(t0)].head, h.rig.bones[size_t(t0) + 1].head, h.rig.bones[size_t(t0) + 2].head};
    // The middle line: out from the dock, over and down.
    auto line = [&](double l) {
      // Turns down along an arc and then hangs a little away from the legs.
      const double round = .13 * s, a = std::min(l / round, 1.42), fall = std::max(0.0, l - 1.42 * round);
      return step[0] + V3{0, .006 * s - round * (1 - std::cos(a)) - .988 * fall, .040 * s - round * std::sin(a) - .15 * fall};
    };
    auto hold = [&](Point& p, double, V3 at) {
      const double x = clamp((step[0].y - at.y) / (.22 * s), 0, 2.2);
      const double a = clamp(1 - x, 0, 1), b = x < 1 ? x : clamp(2 - x, 0, 1), root = at.z > step[0].z + .01 * s ? .6 : 0;
      p.joint = {uint8_t(t0), uint8_t(t0 + 1), uint8_t(t0 + 2), uint8_t(hips)};
      p.weight = {float(a * (1 - root)), float(b * (1 - root)), float((1 - a - b) * (1 - root)), float(root)};
    };
    // The dock itself, a short cone of flesh and hair.
    const int around = level == 0 ? 10 : 6, rings = 9;
    const double dock = (tuft > .5 ? .55 : .34) * length;
    const uint32_t first = uint32_t(out.m.positions.size() / 3);
    for (int k = 0; k <= rings; ++k)
      for (int e = 0; e < around; ++e) {
        const double go = double(k) / rings, a = kTau * e / around, r = (.034 * (1 - go) + .010) * s;
        const V3 mid = line(dock * go), run = unit(line(dock * go + .01) - line(dock * go - .01 * (k > 0))), side{1, 0, 0}, up = unit(cross(side, run)) * -1;
        const V3 n = side * std::cos(a) + up * std::sin(a);
        Point p;
        hold(p, go, mid);
        out.vertex(p, mid + n * r, n, tuft > .5 ? mix(base, accent, .3 * go) : accent * .7, strand);
      }
    for (int k = 0; k < rings; ++k)
      for (int e = 0; e < around; ++e) {
        const uint32_t a = first + uint32_t(k * around + e), b2 = first + uint32_t(k * around + (e + 1) % around), c2 = a + uint32_t(around), e2 = b2 + uint32_t(around);
        const V3 pa{out.m.positions[a * 3], out.m.positions[a * 3 + 1], out.m.positions[a * 3 + 2]}, pb{out.m.positions[b2 * 3], out.m.positions[b2 * 3 + 1], out.m.positions[b2 * 3 + 2]},
            pc{out.m.positions[c2 * 3], out.m.positions[c2 * 3 + 1], out.m.positions[c2 * 3 + 2]}, na{out.m.normals[a * 3], out.m.normals[a * 3 + 1], out.m.normals[a * 3 + 2]};
        if (dot(cross(pb - pa, pc - pa), na) > 0) out.m.indices.insert(out.m.indices.end(), {a, b2, e2, a, e2, c2});
        else out.m.indices.insert(out.m.indices.end(), {a, e2, b2, a, c2, e2});
      }
    const int count = level == 0 ? 150 : level == 1 ? 50 : 16;
    for (int i = 0; i < count; ++i) {
      const double from = tuft > .5 ? dock * (.75 + .25 * roll_of(i, 21)) : dock * .95 * std::pow(roll_of(i, 21), 1.2);
      const double end = std::min(length * s * (tuft > .5 ? 1 : .80 + .25 * roll_of(i, 22)), h.dock.y * .97), a = kTau * roll_of(i, 23);
      const double full = (.036 + .050 * roll_of(i, 24)) * s * (tuft > .5 ? .6 : 1);
      std::vector<V3> at;
      const int steps = level == 0 ? 7 : 4;
      for (int k = 0; k <= steps; ++k) {
        const double go = double(k) / steps, l = from + (std::max(end, from + .1 * s) - from) * go, wide = full * std::sin(M_PI * std::min(1.0, .15 + .62 * go)) + .010 * s;
        at.push_back(line(l) + V3{std::cos(a) * wide, 0, std::sin(a) * wide * .8} + V3{.02 * s * std::sin(5 * go + i), 0, 0});
      }
      ribbon(at, {std::cos(a), 0, std::sin(a)}, (level == 0 ? .034 : level == 1 ? .06 : .10) * s * (.7 + .6 * roll_of(i, 25)), accent * (.6 + .8 * roll_of(i, 26)), hold);
    }
  }

  Mesh& m = out.m;
  for (const Bone& b : h.rig.bones) {
    Joint j;
    j.name = b.name, j.parent = b.parent;
    const V3 off = b.parent >= 0 ? b.head - h.rig.bones[size_t(b.parent)].head : b.head;
    j.offset[0] = float(off.x), j.offset[1] = float(off.y), j.offset[2] = float(off.z);
    out.skin->joints.push_back(j);
  }
  m.skin = out.skin;
  return std::move(out.m);
}

}  // namespace tessera::body
