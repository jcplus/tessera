// Cetacean archetype: whales that are part machine. One net of skin goes from
// the back over the hem of a loose hide, through an open channel along the
// flank and up on to a pleated belly; the machinery lies in that channel.
// Length, girth, fins and how much of a calf it is make the kind. Along Z,
// the snout ahead, the back up, the middle of its length at the origin.
#include <algorithm>
#include <cmath>

#include "works.hpp"

namespace tessera::body {

namespace {

constexpr double kStock = .905;   // where the body ends and the joint of the flukes begins
constexpr double kShoulder = .315, kEye = .172, kHeart = .40;
constexpr double kStraps[] = {.425, .665, .80};
constexpr int kSpine = 8;         // joints of the back, from the head to the flukes

// A smooth line through values at given places.
template <size_t N>
double through(const std::array<double, N>& x, const std::array<double, N>& y, double t) {
  t = clamp(t, x[0], x[N - 1]);
  size_t i = 0;
  while (i + 2 < N && t > x[i + 1]) ++i;
  const auto slope = [&](size_t k) { return k == 0 ? (y[1] - y[0]) / (x[1] - x[0]) : k == N - 1 ? (y[k] - y[k - 1]) / (x[k] - x[k - 1]) : (y[k + 1] - y[k - 1]) / (x[k + 1] - x[k - 1]); };
  const double h = x[i + 1] - x[i], u = (t - x[i]) / h, v = u * u * (3 - 2 * u);
  return y[i] * (1 - v) + y[i + 1] * v + h * (slope(i) * u * (1 - u) * (1 - u) - slope(i + 1) * u * u * (1 - u));
}
constexpr std::array<double, 13> kAt{0, .03, .08, .15, .22, .30, .38, .46, .55, .65, .75, .84, .91};
constexpr std::array<double, 13> kUp{.05, .16, .29, .45, .62, .80, .90, .92, .86, .70, .50, .34, .26};
constexpr std::array<double, 13> kDown{.10, .32, .56, .82, 1.0, 1.10, 1.06, .98, .85, .65, .43, .28, .22};
constexpr std::array<double, 13> kWide{.09, .33, .55, .74, .88, 1.0, 1.02, .98, .87, .67, .43, .25, .17};
constexpr std::array<double, 13> kMid{-.04, -.02, 0, .02, .02, 0, -.01, 0, .02, .06, .12, .17, .20};
// The channel: how far round from the back its middle is, and half its width.
constexpr std::array<double, 13> kGap{1.62, 1.60, 1.55, 1.60, 1.80, 1.86, 1.84, 1.90, 2.02, 2.02, 1.92, 1.80, 1.75};
constexpr std::array<double, 13> kOpen{.03, .035, .06, .24, .33, .36, .29, .19, .29, .33, .19, .08, .06};

struct Body {
  const Design& d;
  double L = d.get("length"), R = d.get("girth") * L / 2, calf = d.get("calf"), loose = d.get("loose");
  double z(double s) const { return L * (.5 - s); }
  // On its outline, which knows nothing of channel or folds. a: round from the back.
  V3 round(double s, double a, double by = 0) const {
    const double head = 1 + calf * .20 * std::exp(-std::pow((s - .12) / .10, 2)), slim = 1 - calf * .10 * eased((s - .45) / .3);
    const double w = through(kAt, kWide, s) * head * slim * (1 + by), c = std::cos(a), h = (c > 0 ? through(kAt, kUp, s) : through(kAt, kDown, s)) * head * slim * (1 + by);
    return {R * w * std::sin(a), R * (through(kAt, kMid, s) + h * c), z(s)};
  }
  V3 out(double s, double a) const {
    const double e = 1e-3;
    const V3 n = cross(round(s, a + e) - round(s, a - e), round(std::min(s + e, .91), a) - round(std::max(s - e, 0.), a)), way = round(s, a, .1) - round(s, a);
    return unit(dot(n, way) < 0 ? n * -1. : n);
  }
  double gap(double s) const { return through(kAt, kGap, s); }
  double open(double s) const { return std::max(.02, through(kAt, kOpen, s)); }
  double strapped(double s) const {
    double k = 0;
    for (double at : kStraps) k = std::max(k, std::exp(-std::pow((s - at) / .012, 2)));
    return k;
  }
  // The edge of the hide hangs unevenly, and is drawn up under the straps.
  double hem(double s, double side) const {
    const double sag = (noise3({s * 17 + side * 9, 3.1, 7.7}) - .42) * .34 + (noise3({s * 47 + side * 5, 8.2, 1.4}) - .5) * .10;
    return gap(s) - open(s) + loose * sag * std::min(1., open(s) / .12) * (1 - strapped(s));
  }
  double lip(double s) const { return gap(s) + open(s); }
};

Rig cetacean_rig(const Design& d) {
  Rig r;
  const Body b{d};
  // The middle first; the head ahead of it, the tail behind.
  const auto on = [&](double s) { return V3{0, b.R * through(kAt, kMid, std::min(s, .91)), b.z(s)}; };
  const int mid = r.add("middle", -1, on(.42)), chest = r.add("chest", mid, on(.33));
  r.add("head", chest, on(.23));
  int at = mid;
  for (int i = 0; i < 4; ++i) at = r.add("tail" + std::to_string(i + 1), at, on(.52 + .105 * i));
  r.add("fluke", at, on(.925));
  for (double s : {1., -1.}) {
    const std::string side = s > 0 ? "_l" : "_r";
    V3 p = b.round(kShoulder, b.gap(kShoulder), -.06);
    p.x *= s;
    const double span = d.get("fins") * b.L;
    const V3 way = unit(V3{s * .62, -.50, -.60});
    const int fin = r.add("fin" + side, chest, p);
    r.add("fin_tip" + side, fin, p + way * (span * .45));
  }
  return r;
}

std::vector<ClipSpec> cetacean_clips(const Design& d, const Rig&) {
  // About one beat in three seconds at fourteen metres, longer with the root of the length.
  const double t = std::sqrt(d.get("length") / 14);
  return {{"idle", 9 * t, 48}, {"swim", 3.4 * t, 32}};
}

Frame cetacean_motion(const Design&, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  const double a = p * kTau, much = clip == "swim" ? 1 : .35;
  const auto set = [&](const char* name, Q q) { f.rot[size_t(r.find(name))] = q; };
  // A wave runs back through it and grows on its way to the flukes.
  set("chest", pitch(.020 * much * std::sin(a + .9))), set("head", pitch(.030 * much * std::sin(a + 1.3)));
  for (int i = 0; i < 4; ++i) set(("tail" + std::to_string(i + 1)).c_str(), pitch(much * (.030 + .030 * i) * std::sin(a - .5 * i)) * yaw(.012 * std::sin(a + i)));
  set("fluke", pitch(much * .26 * std::sin(a - 2.9)));
  for (double s : {1., -1.}) {
    const std::string side = s > 0 ? "_l" : "_r";
    set(("fin" + side).c_str(), roll(s * (.05 + .13 * much * std::sin(a - .4 + s * .3))) * pitch(.06 * std::sin(a + .7 * s)));
    set(("fin_tip" + side).c_str(), roll(s * .13 * much * std::sin(a - 1.2 + s * .3)));
  }
  return f;
}

// What moves a place on the body: the two joints of the back it lies between.
Hold on_back(double s) {
  // Middles of the lengths that each joint moves, from head to flukes.
  static constexpr double mid[kSpine] = {.12, .28, .44, .57, .675, .78, .88, .96};
  static constexpr uint16_t joint[kSpine] = {2, 1, 0, 3, 4, 5, 6, 7};
  int i = 0;
  while (i + 2 < kSpine && s > mid[i + 1]) ++i;
  const double u = clamp((s - mid[i]) / (mid[i + 1] - mid[i]), 0, 1), w = u * u * (3 - 2 * u);
  return {{joint[i], joint[i + 1], 0, 0}, {float(1 - w), float(w), 0, 0}};
}

// 1 on a ridge of noise, rounded so that no edge is sharper than the net of the skin.
double ridge(double n) { return 1.12 - std::sqrt((2 * n - 1) * (2 * n - 1) + .0144); }

const Material kHide{.82f, 0, .30f, .30f}, kBelly{.60f, 0, .10f, .45f}, kIron{.45f, .85f, 0, .5f}, kBone{.55f, 0, .10f, .5f}, kLamp{.6f, 0, 0, .3f};

// A fin from its root to its tip as sections about a middle line, the leading
// edge bone in lengths, the rest hide. chord: ahead and behind; both ends shut.
struct Leaf {
  std::function<V3(double)> line;
  std::function<double(double)> ahead, behind, thick;
  V3 fore, up;
  double bone = .3;  // share of the chord that is bone
  int lengths = 4;
};
void leaf(Works& w, const Leaf& f, int steps, int sides, V3 bone, V3 hide, V3 dark, double from = 0) {
  std::vector<std::vector<V3>> all;
  std::vector<std::vector<int>> what;
  const size_t first = w.m.positions.size() / 3;
  for (int j = 0; j <= steps; ++j) {
    const double t = from + (1 - from) * j / steps;
    const V3 mid = f.line(t);
    const double a = f.ahead(t), b = f.behind(t), h = f.thick(t), joint = f.lengths ? std::pow(std::fabs(std::cos(t * f.lengths * kTau / 2)), 26) : 0;
    for (int k = 0; k < sides; ++k) {
      // Round the section from the leading edge over the top and back below.
      const double q = double(k) / sides, c = q < .5 ? q * 2 : 2 - q * 2, x = c * c * (3 - 2 * c), s = q < .5 ? 1 : -1;
      const bool isbone = x < f.bone;
      double full = 1.35 * std::sqrt(x) * std::pow(1 - x, .8) + .02;
      full *= isbone ? 1.12 - .30 * joint : 1 - .10 * std::pow(std::fabs(std::sin((t * 9 + x * 3) * kTau / 2)), 3);
      const V3 p = mid + f.fore * (a - (a + b) * x + (isbone ? -.10 * a * joint : 0)) + f.up * (s * h * full);
      const double worn = noise3(p * (9 / (a + b + 1e-9)));
      const V3 col = isbone ? bone * (.75 + .4 * worn) * (1 - .75 * joint) + dark * (.75 * joint) : hide * (.7 + .5 * worn);
      w.put(p, f.up * s, col, isbone ? kBone : kHide, 0, 0);
    }
  }
  const auto id = [&](int j, int k) { return uint32_t(first + size_t(j * sides + k % sides)); };
  const auto face = [&](uint32_t a, uint32_t b, uint32_t c) {
    const auto at = [&](uint32_t i) { return V3{w.m.positions[i * 3], w.m.positions[i * 3 + 1], w.m.positions[i * 3 + 2]}; };
    const auto nn = [&](uint32_t i) { return V3{w.m.normals[i * 3], w.m.normals[i * 3 + 1], w.m.normals[i * 3 + 2]}; };
    if (dot(cross(at(b) - at(a), at(c) - at(a)), nn(a) + nn(b) + nn(c)) < 0) std::swap(b, c);
    w.m.indices.insert(w.m.indices.end(), {a, b, c});
  };
  // Wound by the way round, so that thin edges come out right too.
  const V3 run = f.line(1) - f.line(from);
  const bool turn = dot(cross(f.fore, f.up), run) > 0;
  for (int j = 0; j < steps; ++j)
    for (int k = 0; k < sides; ++k) {
      const uint32_t a = id(j, k), b = id(j, k + 1), c = id(j + 1, k + 1), e = id(j + 1, k);
      if (turn) w.m.indices.insert(w.m.indices.end(), {a, c, b, a, e, c});
      else w.m.indices.insert(w.m.indices.end(), {a, b, c, a, c, e});
    }
  for (int j : {0, steps})
    for (int k = 1; k < sides / 2; ++k) face(id(j, k), id(j, k + 1), id(j, sides - k)), k + 1 < sides / 2 ? face(id(j, k + 1), id(j, sides - k - 1), id(j, sides - k)) : void();
}

V3 fin_root(const Body& b, double s) {
  V3 p = b.round(kShoulder, b.gap(kShoulder), -.06);
  p.x *= s;
  return p;
}
Hold on_fin(const Body& b, double s, V3 p) {
  const V3 root = fin_root(b, s), way = unit(V3{s * .62, -.50, -.60});
  const double t = dot(p - root, way) / (b.d.get("fins") * b.L), u = eased((t - .30) / .30);
  const uint16_t fin = s > 0 ? 8 : 10;
  return {{fin, uint16_t(fin + 1), 0, 0}, {float(1 - u), float(u), 0, 0}};
}

Mesh cetacean_skin(const Design& d, int level) {
  const Body b{d};
  Works w;
  const int rows = level == 0 ? 260 : level == 1 ? 120 : 46, over = level == 0 ? 40 : level == 1 ? 18 : 8, across = level == 0 ? 8 : level == 1 ? 4 : 2, pleats = int(d.get("pleats") / 2), low = level == 0 ? pleats * 4 : level == 1 ? pleats * 2 : 7;
  const V3 hide = colour(d, "base"), belly = colour(d, "belly"), dark = colour(d, "accent"), rust{.16, .062, .024};
  // One half of a ring from the back to the keel: place round, how far in or out, what it is.
  enum What { Hide, Hem, Deep, Lip, Belly };
  struct Spot { double a, by; What what; };
  const auto half = [&](double s, double side) {
    std::vector<Spot> v;
    const double hem = b.hem(s, side), lip = b.lip(s), tight = b.strapped(s), ends = std::min(1., s / .05) * std::min(1., (kStock - s) / .03 + .2);
    const double deep = -.05 - .22 * std::min(1., b.open(s) / .16);
    for (int k = 0; k <= over; ++k) {
      const double a = hem * k / over, q = a / 3.14159;
      // Folds hang from the straps and from the ridge, deeper towards the hem.
      const double fold = ridge(noise3({s * 26 + q * 6, q * 5 + side * 4, 2.2})), fine = ridge(noise3({s * 70 - q * 9, q * 11 + side * 3, 5.1}));
      const double by = .045 + b.loose * (1 - .85 * tight) * ends * (.016 + .085 * q * 2) * (fold * fold * 1.5 + .45 * fine * fine - .45) - .028 * tight;
      // Knobs on the snout, a hump with a small fin on the back.
      const double knob = s < .16 && level < 2 ? .035 * std::pow(std::max(0., std::sin(s * kTau * 34)), 6) * std::exp(-std::pow((a - .55) / .12, 2)) : 0;
      const double back = .42 * std::exp(-std::pow((s - .66) / .022, 2)) * std::exp(-std::pow(a / .16, 2)) * (s > .66 ? .8 : 1);
      v.push_back({a, by * std::min(1., s / .02 + .3) + knob + back, Hide});
    }
    v.push_back({hem + .010, .020, Hem}), v.push_back({hem - .010, -.02, Hem});
    for (int k = 0; k <= across; ++k) v.push_back({hem + (lip - hem) * k / across, deep * (.75 + .25 * std::sin(3.14159 * k / across)), Deep});
    v.push_back({lip + .006, -.045, Lip}), v.push_back({lip - .004, .004, Lip});
    for (int k = 0; k <= low; ++k) {
      const double u = double(k) / low, a = lip + .02 + (3.14159265 - lip - .02) * u, on = eased((s - .02) / .05) * (1 - eased((s - .50) / .10));
      const double pleat = level < 2 ? std::pow(std::fabs(std::cos(u * pleats * 3.14159265)), 10) : 0;  // narrow furrows
      const double soft = (noise3({s * 14, u * 4 + side * 2, 9.3}) - .5) * .03;
      v.push_back({a, soft - .042 * on * pleat * (k ? 1 : .3), Belly});
    }
    return v;
  };
  const int N = int(half(.5, 1).size()), cols = 2 * N - 2;
  w.hold = [&](V3 p) { return on_back(.5 - p.z / b.L); };
  for (int j = 0; j <= rows; ++j) {
    const double t = double(j) / rows, s = .0015 + (kStock - .0015) * (t < .1 ? t * (t / .1 * .5 + .5) : t);
    const auto left = half(s, 1), right = half(s, -1);
    for (int k = 0; k < cols; ++k) {
      const bool l = k < N;
      const Spot& q = l ? left[size_t(k)] : right[size_t(cols - k)];
      V3 p = b.round(s, q.a, q.by);
      if (!l) p.x = -p.x;
      const V3 u = p * (1 / b.R);
      const double worn = noise3(u * 2.3 + V3{4, 1, 8}), fine = noise3(u * 9), drip = noise3({u.x * 7, u.y * 1.2, u.z * 7});
      V3 c = q.what == Hide ? hide * (.62 + .55 * worn + .22 * fine) : q.what == Hem ? hide * .35 : q.what == Deep ? dark * (.6 + .8 * fine) : belly * (.72 + .30 * worn + .10 * fine);
      if (q.what == Belly || q.what == Lip) {
        const double stain = clamp((drip - .48) * 2.4, 0, .7) + (q.by < -.02 ? .55 : 0), lipside = .5 * std::exp(-(q.a - b.lip(s)) * 9);
        c = c * (1 - std::min(.85, stain * .6 + lipside)) + dark * (stain * .3) + rust * (lipside * .5);
      }
      if (q.what == Hide) c = c * (1 - .35 * clamp((drip - .55) * 3, 0, 1)), c = c + V3{.10, .10, .095} * clamp((fine * worn - .42) * 4, 0, 1);
      if (q.what == Deep) c = c + rust * (.7 * clamp((worn - .5) * 3, 0, 1));
      w.put(p, {0, 1, 0}, c, q.what == Hide || q.what == Hem ? kHide : q.what == Deep ? Material{.6f, .7f, 0, .5f} : kBelly, 0, 0);
    }
  }
  const auto id = [&](int j, int k) { return uint32_t(j * cols + k % cols); };
  std::vector<uint32_t>& tri = w.m.indices;
  for (int j = 0; j < rows; ++j)
    for (int k = 0; k < cols; ++k) tri.insert(tri.end(), {id(j, k), id(j, k + 1), id(j + 1, k + 1), id(j, k), id(j + 1, k + 1), id(j + 1, k)});
  for (int j : {0, rows}) {
    const uint32_t c = w.put(b.round(j ? kStock : 0, 0, -1), {0, 0, j ? -1. : 1.}, dark, kIron, 0, 0);
    for (int k = 0; k < cols; ++k) j ? tri.insert(tri.end(), {c, id(j, k), id(j, k + 1)}) : tri.insert(tri.end(), {c, id(j, k + 1), id(j, k)});
  }
  // Its fins: a bone edge ahead in lengths, hide behind; the flukes in one.
  const double span = d.get("fins") * b.L;
  const int steps = level == 0 ? 40 : level == 1 ? 20 : 8, sides = level == 0 ? 28 : level == 1 ? 16 : 10;
  for (double s : {1., -1.}) {
    const V3 root = fin_root(b, s), way = unit(V3{s * .62, -.50, -.60});
    w.hold = [&b, s](V3 p) { return on_fin(b, s, p); };
    Leaf f;
    f.fore = unit(V3{s * .35, -.40, .85} - way * dot(V3{s * .35, -.40, .85}, way)), f.up = unit(cross(f.fore, way) * s);
    f.line = [=](double t) { return root + way * (span * t) - f.fore * (span * .10 * t * t); };
    f.ahead = [=](double t) { return span * .115 * std::pow(std::max(0., 1 - std::pow(t, 3.2)), .6) * (.62 + .38 * eased(t * 3)); };
    f.behind = [=](double t) { return span * (.05 + .125 * eased((t - .06) * 3)) * std::pow(std::max(0.002, 1 - std::pow(t, 2.2)), .8); };
    f.thick = [=](double t) { return span * (.040 - .030 * t) * std::pow(std::max(.02, 1 - std::pow(t, 6)), .5); };
    f.lengths = 5;
    leaf(w, f, steps, sides, belly, hide, dark, .09);
  }
  {
    const double wide = d.get("flukes") * b.L / 2, y = b.R * through(kAt, kMid, .91), z0 = b.z(.945);
    w.hold = [](V3) { return Hold{{7, 0, 0, 0}, {1, 0, 0, 0}}; };
    Leaf f;
    f.fore = {0, 0, 1}, f.up = {0, 1, 0};
    const auto out = [](double t) { return std::fabs(2 * t - 1); };
    f.line = [=](double t) { const double q = 2 * t - 1; return V3{wide * q, y, z0 - wide * .52 * std::pow(std::fabs(q), 1.35)}; };
    f.ahead = [=](double t) { return wide * .16 * std::pow(std::max(0.002, 1 - std::pow(out(t), 3)), .7); };
    f.behind = [=](double t) { const double q = out(t); return wide * (.20 + .20 * q) * std::pow(std::max(0.002, 1 - std::pow(q, 2.6)), .8) - wide * .06 * std::exp(-q * q * 200); };
    f.thick = [=](double t) { const double q = out(t); return wide * (.055 * std::exp(-q * q * 14) + .022 * (1 - q) + .003); };
    f.bone = .12, f.lengths = 0;
    leaf(w, f, steps * 2, sides, dark * 2.2 + hide * .3, hide * .45, dark);
  }
  Mesh m = w.done(cetacean_rig(d));
  m.compute_normals();
  m.charge.clear();  // the skin itself gives off nothing
  m.material = kHide;
  return m;
}

// Painted marks: a figure of bars on a grid five high and three wide.
constexpr uint16_t kFigures[10] = {0b111101101101111, 0b010110010010111, 0b111001111100111, 0b111001111001111, 0b101101111001001, 0b111100111001111, 0b111100111101111, 0b111001001001001, 0b111101111101111, 0b111101111001111};

Mesh cetacean_works(const Design& d, int level) {
  const Body b{d};
  Works w;
  if (!(d.get("works") > 0)) return {};
  const double L = b.L, R = b.R;
  const V3 iron{.055, .052, .048}, brass{.17, .085, .035}, bone = colour(d, "belly") * .8, light = colour(d, "light"), strap{.045, .038, .032}, paint{.42, .43, .42};
  const int sides = level == 0 ? 10 : level == 1 ? 6 : 4, steps = level == 0 ? 90 : level == 1 ? 44 : 18;
  const auto spine = [&](V3 p) { return on_back(.5 - p.z / L); };
  w.hold = spine;
  const auto far = [](double s) { return clamp(std::fabs(s - kHeart) / .52, .02, 1); };
  for (double side : {1., -1.}) {
    const auto in = [&](double s, double share, double deep) {
      V3 p = b.round(s, b.gap(s) + b.open(s) * share, deep);
      p.x *= side;
      return p;
    };
    // Mains in the channel, thick and thin, and two conduits that shine: one
    // goes from the heart to the head, one to the flukes.
    struct Main { double from, to, share, deep, thick, wave; int kind; };
    for (const Main& q : std::initializer_list<Main>{{.13, .87, -.42, -.13, .036, 3, 0}, {.17, .74, .50, -.14, .042, 5, 1}, {.20, .60, .05, -.17, .030, 7, 0}, {.24, .70, -.05, -.10, .014, 11, 1}, {.135, kHeart - .02, .14, -.120, .011, 4, 2}, {kHeart + .02, .895, .16, -.125, .012, 6, 2}, {.21, .72, -.20, -.085, .022, 4, 0}, {.23, .50, .80, -.09, .020, 5, 0}, {.50, .71, -.55, -.10, .016, 9, 0}, {.52, .70, .62, -.09, .012, 8, 1}}) {
      if (level == 2 && q.kind != 2 && q.thick < .03) continue;
      std::vector<V3> way;
      const int n = std::max(6, int(steps * (q.to - q.from)));
      for (int i = 0; i <= n; ++i) {
        const double s = q.from + (q.to - q.from) * i / n;
        way.push_back(in(s, q.share + .16 * std::sin(s * q.wave * 6 + q.share * 9), q.deep - .02 * std::sin(s * q.wave * 11)));
      }
      const int rings = int((q.to - q.from) * 70);
      const auto thick = [&](double t) { return R * q.thick * std::min(1., b.open(q.from + (q.to - q.from) * t) / .10 + .15) * (q.kind != 2 && level < 2 ? 1 + .28 * std::pow(std::fabs(std::cos(t * rings * 3.14159)), 14) : 1); };
      const Glow g = q.kind == 2 ? Glow{1.2, far(q.from), far(q.to)} : Glow{};
      w.tube(way, thick, sides, q.kind == 2 ? light : q.kind ? brass : iron, q.kind == 2 ? kLamp : kIron, g);
    }
    // Ribs across the channel: what the hide and the belly are hung from.
    if (level < 2)
      for (double s = .205; s < .74; s += level == 0 ? .0185 : .037) {
        if (std::fabs(s - kShoulder) < .035 || b.open(s) < .08) continue;
        std::vector<V3> way;
        for (int i = 0; i <= 6; ++i) way.push_back(in(s + .004 * std::sin(i * 1.1), -.95 + 1.9 * i / 6, -.055 - .05 * std::sin(i / 6. * 3.14159)));
        w.tube(way, [&](double t) { return R * (.013 + .010 * std::pow(2 * t - 1, 2)); }, std::max(4, sides - 3), iron * 1.3, kIron, {}, false, false);
      }
    // The heart: a row of chambers between the ribs that light up first.
    for (int i = 0; i < 3; ++i) {
      const double s = kHeart - .024 + .024 * i;
      V3 n = b.out(s, b.gap(s));
      n.x *= side;
      w.ball(in(s, 0, -.13), n, R * .060, R * .050, level == 0 ? 14 : 8, light, kLamp, {1.7, 0, .02});
      w.turned(in(s, 0, -.13), n, {{R * .064, -R * .02}, {R * .078, -R * .01}, {R * .078, R * .012}, {R * .064, R * .022}}, sides * 2, iron, kIron);
    }
    // The eye: rings in rings about a dark lens with a lit rim.
    {
      const double e = R * .088 * (1 + .55 * b.calf);
      V3 n = b.out(kEye, b.gap(kEye) - .06);
      n.x *= side;
      const V3 at = in(kEye, -.15, -.10);
      const int k = level == 0 ? 36 : level == 1 ? 18 : 10;
      w.turned(at, n, {{e * 1.30, 0}, {e * 1.42, e * .35}, {e * 1.42, e * .75}, {e * 1.24, e * .95}, {e * 1.10, e * .90}, {e * 1.06, e * .62}}, k, brass * .8, kIron, {}, false);
      w.turned(at, n, {{e * 1.06, e * .62}, {e * .98, e * .72}, {e * .82, e * .74}, {e * .78, e * .58}}, k, iron, kIron, {}, false);
      w.turned(at, n, {{e * .78, e * .58}, {e * .74, e * .62}, {e * .64, e * .62}}, k, light, kLamp, {1.0, far(kEye), far(kEye)}, false);
      w.turned(at, n, {{e * .64, e * .62}, {e * .58, e * .74}, {e * .40, e * .86}, {e * .16, e * .92}, {e * .01, e * .93}}, k, {.006, .007, .008}, {.08f, 0, 0, 1.f}, {}, false);
    }
    // The shoulder: a drum the fin turns on, rods to its first joint, a cowl of bone.
    {
      const V3 root = fin_root(b, side), way = unit(V3{side * .62, -.50, -.60});
      V3 n = b.out(kShoulder, b.gap(kShoulder));
      n.x *= side;
      const double q = R * .15, span = d.get("fins") * L;
      const V3 seat = root - n * (R * .08);
      w.turned(seat, n, {{q * 1.25, 0}, {q * 1.25, q * .35}, {q * 1.0, q * .5}, {q * .95, q * .8}, {q * .55, q * .95}, {q * .50, q * 1.1}, {q * .2, q * 1.15}}, sides * 3, iron * 1.2, kIron);
      w.hold = [&b, side](V3 p) { return on_fin(b, side, p); };
      const V3 fore = unit(V3{side * .35, -.40, .85} - way * dot(V3{side * .35, -.40, .85}, way)), up = unit(cross(fore, way) * side);
      for (double k : {-1., 0., 1.}) {
        const V3 from = root + fore * (k * q * .55) + up * (q * .1), to = root + way * (span * .13) + fore * (k * q * .42);
        w.tube({from, from * .6 + to * .4, from * .59 + to * .41, to}, [&](double t) { return q * (t < .5 ? .17 : .10); }, sides, k == 0 ? light : bone, k == 0 ? kLamp : kBone, k == 0 ? Glow{1.1, .20, .30} : Glow{});
      }
      // A vein of light along the bone of the fin, on its upper side.
      std::vector<V3> vein;
      for (int i = 0; i <= 14; ++i) { const double t = .12 + .74 * i / 14; vein.push_back(root + way * (span * t) - fore * (span * .10 * t * t) + fore * (span * .040 * (1 - t * .5)) + up * (span * (.046 - .032 * t))); }
      w.tube(vein, [&](double t) { return span * (.0046 - .003 * t); }, std::max(4, sides - 3), light, kLamp, {.8, .30, .95});
      w.hold = spine;
    }
    // Its number, stencilled on the hide: only the outer face, a hair above it.
    if (level < 2) {
      const int no = int(d.get("number"));
      const double high = .030, wide = .0062;  // of a figure in turns of the outline, of a cell in lengths
      const auto cell = [&](double s, double a, double ds, double da) {
        const int n = level == 0 ? 3 : 1;
        const size_t base = w.m.positions.size() / 3;
        for (int j = 0; j <= n; ++j)
          for (int i = 0; i <= n; ++i) {
            const double si = s + ds * i / n, ai = a + da * j / n, h = b.hem(si, side), qq = ai / 3.14159;
            const double fold = ridge(noise3({si * 26 + qq * 6, qq * 5 + side * 4, 2.2})), fine = ridge(noise3({si * 70 - qq * 9, qq * 11 + side * 3, 5.1}));
            const double by = .045 + b.loose * (.016 + .085 * qq * 2) * (fold * fold * 1.5 + .45 * fine * fine - .45);
            V3 p = b.round(si, std::min(ai, h), by + .006), nn = b.out(si, ai);
            p.x *= side, nn.x *= side;
            w.put(p, nn, paint * (.55 + .6 * noise3(p * (14 / R))), kHide, 0, 0);
          }
        for (int j = 0; j < n; ++j)
          for (int i = 0; i < n; ++i) {
            const uint32_t q = uint32_t(base) + uint32_t(j * (n + 1) + i), e = uint32_t(n + 1);
            if (side > 0) w.m.indices.insert(w.m.indices.end(), {q, q + 1, q + e, q + 1, q + e + 1, q + e});
            else w.m.indices.insert(w.m.indices.end(), {q, q + e, q + 1, q + 1, q + e, q + e + 1});
          }
      };
      const double top = .78, step = high * 3.14159 * .55;
      for (int f = 0; f < 2; ++f) {
        const uint16_t bits = kFigures[f ? no % 10 : no / 10 % 10];
        for (int r = 0; r < 5; ++r)
          for (int c = 0; c < 3; ++c) {
            if (!(bits >> (14 - r * 3 - c) & 1)) continue;
            // Read from outside: along the body from its left to its right.
            const double along = (f * 4 + c) * wide;
            cell(side > 0 ? .505 + along : .505 + 7 * wide - along - wide, top + r * step, wide, step);
          }
      }
      for (int i = 0; i < 9; ++i) { const double along = .505 + 8.2 * wide + (i % 3) * wide * .7; cell(along, top + (i / 3) * step * 1.7, wide * (.3 + .3 * ((i * 7) % 3 == 0)), step * (.5 + .5 * ((i * 5) % 2))); }
    }
  }
  // Straps right round it, over the channel: an outer face and two edges.
  for (double at : kStraps) {
    const int n = level == 0 ? 96 : level == 1 ? 48 : 20;
    const double wide = .0075, set = .045;
    const std::array<std::array<double, 2>, 4> line{{{-1, .004}, {-.92, set}, {.92, set}, {1, .004}}};
    const size_t base = w.m.positions.size() / 3;
    for (int i = 0; i < n; ++i)
      for (const auto& [u, by] : line) {
        double a = i * kTau / n;
        const double sd = a > 3.14159265 ? -1 : 1;
        a = a > 3.14159265 ? kTau - a : a;
        const double s = at + u * wide, slack = a > b.hem(s, sd) ? 0 : .02;
        V3 p = b.round(s, a, by + slack), nn = std::fabs(u) > .95 ? V3{0, 0, u > 0 ? -1. : 1.} : b.out(s, a);
        p.x *= sd, std::fabs(u) > .95 ? void() : void(nn.x *= sd);
        w.put(p, nn, strap * (.7 + .7 * noise3(p * (8 / R))), {.75f, 0, .1f, .4f}, 0, 0);
      }
    for (int i = 0; i < n; ++i)
      for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t p = uint32_t(base) + uint32_t(i) * 4 + k, q = uint32_t(base) + uint32_t((i + 1) % n) * 4 + k;
        w.m.indices.insert(w.m.indices.end(), {p, q, q + 1, p, q + 1, p + 1});
      }
    // A buckle on each flank.
    if (level < 2)
      for (double sd : {1., -1.}) {
        const double a = .92;
        V3 n1 = b.out(at, a), p = b.round(at, a, set + .025);
        n1.x *= sd, p.x *= sd;
        w.turned(p, n1, {{R * .050, 0}, {R * .050, R * .014}, {R * .036, R * .020}, {R * .012, R * .022}}, 6, iron * 2, kIron);
      }
  }
  // The joint of the flukes: collars that slide in one another, rams above and below.
  {
    const double y = R * through(kAt, kMid, .91), r = R * .20;
    w.hold = spine;
    const V3 at{0, y, b.z(kStock)};
    const double l = L * .040;
    w.turned(at, {0, 0, -1}, {{r * .95, 0}, {r * .95, l * .18}, {r * .78, l * .22}, {r * .78, l * .42}, {r * .90, l * .46}, {r * .90, l * .62}, {r * .66, l * .66}, {r * .60, l * 1.0}}, sides * 3, iron * 1.2, kIron, {}, false);
    w.turned(at, {0, 0, -1}, {{r * .80, l * .27}, {r * .84, l * .32}, {r * .80, l * .37}}, sides * 3, light, kLamp, {1.2, .97, .97}, false);
    for (double s : {1., -1.})
      w.tube({V3{s * r * .75, y + r * .55, b.z(kStock - .012)}, V3{s * r * .9, y + r * .42, b.z(kStock + .022)}, V3{s * r * .95, y + r * .40, b.z(kStock + .023)}, V3{s * r * 1.15, y + r * .16, b.z(kStock + .050)}}, [&](double t) { return r * (t < .5 ? .15 : .085); }, sides, bone, kBone);
  }
  return w.done(cetacean_rig(d));
}

}  // namespace

const Kind& cetacean_kind() {
  static const Kind k{{"cetacean",
                       {{"length", 300, 4, 400, "metres from the snout to the notch of the flukes"},
                        {"girth", .205, .12, .32, "greatest depth against the length"},
                        {"fins", .29, .12, .36, "length of a pectoral fin against the length"},
                        {"flukes", .31, .2, .4, "from tip to tip of the flukes against the length"},
                        {"pleats", 22, 12, 36, "furrows of the throat"},
                        {"loose", 1, 0, 1.5, "how loosely the hide hangs"},
                        {"calf", 0, 0, 1, "how much of a calf it is: head and eyes larger, slimmer behind"},
                        {"number", 3, 0, 99, "painted on its flanks"},
                        {"works", 1, 0, 1, "1 with the machinery in its channel, 0 without"}},
                       {"base", "belly", "accent", "light"},
                       {{"base", 0x39414f}, {"belly", 0xb4b4ac}, {"accent", 0x1a1714}, {"light", 0xffb968}}},
                      cetacean_rig,
                      cetacean_clips,
                      cetacean_motion,
                      cetacean_skin,
                      cetacean_works};
  return k;
}

}  // namespace tessera::body
