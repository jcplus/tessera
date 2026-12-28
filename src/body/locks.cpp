#include "tessera/body/locks.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::body {
namespace {

constexpr double kPi = 3.14159265358979;

double soft(double lo, double hi, double x) {
  const double t = std::clamp((x - lo) / (hi - lo), 0., 1.);
  return t * t * (3 - 2 * t);
}
double chance(double a, double b = 0) {
  const double s = std::sin(a * 127.1 + b * 311.7 + 74.7) * 43758.5453;
  return s - std::floor(s);
}
Tint mix(Tint a, Tint b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Tint operator*(Tint a, double k) { return {a.r * k, a.g * k, a.b * k}; }

// Where the shine of one column of the face begins and ends. Its teeth are of
// many lengths, and here and there one is missing.
std::pair<double, double> teeth(const LockPaint& p, double u) {
  const double k = std::floor(u * 5.5 + 40), one = chance(k, p.seed), other = chance(k + 9, p.seed * 1.7);
  const double here = one < .13 || std::fabs(u) > .86 ? 0 : 1;
  return {p.ring - p.wide * (.30 + .30 * other) * here, p.ring + p.wide * (.22 + .62 * one * one) * here};
}

}  // namespace

void LockMesh::add(const LockMesh& o) {
  const uint32_t base = uint32_t(points.size());
  points.insert(points.end(), o.points.begin(), o.points.end());
  for (uint32_t i : o.tris) tris.push_back(base + i);
}

Tint painted(const LockPaint& p, double u, double v, V3 at) {
  const double h = dot(at, p.up);
  Tint c = h > p.half ? mix(p.middle, p.top, soft(p.half, p.from, h)) : mix(p.tip, p.middle, soft(p.to, p.half, h));
  // Fine strands run the whole way and only drift a little.
  const double x = (u + .06 * std::sin(v * 5 + p.seed)) * 4.5 + p.seed * 13, f = x - std::floor(x);
  c = c * (.955 + .09 * (chance(std::floor(x)) * (1 - f) + chance(std::floor(x) + 1) * f));
  // The next lock shades it in a wedge that opens towards the ends.
  const double reach = -1 + 2 * p.shade * (.10 + .62 * std::pow(v, 1.7)) * (.75 + .5 * chance(p.seed, 3));
  c = mix(c, Tint{c.r * .58, c.g * .47, c.b * .66}, (1 - soft(reach - .10, reach + .10, u)) * soft(.18, .45, v) * p.deep);
  if (p.ring >= 0) {
    const auto [a, b] = teeth(p, u);
    if (v > a && v < b) c = mix(c, p.shine, .80 * (1 - .35 * soft(p.ring, b, v)));
  }
  const double edge = u > .5 ? soft(.80, .97, u) : .8 * soft(.86, .99, -u);
  c = mix(c, p.ink, .88 * p.line * edge * (.30 * soft(.02, .10, v) + .70 * soft(.10, .55, v)));
  return c * p.dim;
}

LockMesh sweep(const LockFace& face, const std::function<double(double)>& thick, int rows, int across, const LockPaint& paint) {
  LockMesh m;
  const int back = std::max(2, across / 3), ring = across + back;
  const auto along = [&](double u, int j) {
    const double v = double(j) / rows;
    if (paint.ring < 0) return v;
    // Two rows close together at either end of a tooth: one within, one without.
    const auto [a, b] = teeth(paint, u);
    const int ja = std::max(1, int(paint.ring * rows) - 1), jb = ja + 4;
    if (jb + 2 >= rows || a < .02 || b > .9) return v;
    constexpr double e = .0015;
    const std::pair<double, double> knot[] = {{0, 0}, {ja, a - e}, {ja + 1, a + e}, {jb, std::max(b - e, a + e * 1.5)}, {jb + 1, std::max(b + e, a + e * 2)}, {rows, 1}};
    for (int k = 0; k < 5; ++k)
      if (j <= knot[k + 1].first) return knot[k].second + (knot[k + 1].second - knot[k].second) * (j - knot[k].first) / (knot[k + 1].first - knot[k].first);
    return 1.;
  };
  const auto width = [&](int k) {  // columns close together at the edges, for the ink
    const double x = -1 + 2. * k / (across - 1);
    return std::copysign(std::pow(std::fabs(x), .72), x);
  };
  for (int j = 0; j <= rows; ++j)
    for (int k = 0; k < ring; ++k) {
      const bool over = k < across;
      const double u = over ? width(k) : width(across - 1) - 2. * (k - across + 1) / (back + 1), v = along(over ? u : 0, j);
      const LockPoint p = face(u, v);
      const double d = 1e-3, w0 = std::max(0., v - d), w1 = std::min(1., v + d);
      const double deep = thick(v) * (1 - u * u);
      LockVertex q;
      q.at = p.at + p.out * (over ? deep : -.4 * deep), q.run = unit(face(u, w1).at - face(u, w0).at);
      const V3 side = unit(cross(q.run, p.out));
      q.out = unit(p.out * (over ? 1. : -1.) + side * (.7 * u)), q.u = u, q.v = v, q.over = over;
      q.color = painted(paint, u, v, q.at);
      if (!over) q.color = mix(q.color * .45, paint.ink, .35);
      m.points.push_back(q);
    }
  for (uint32_t j = 0; j < uint32_t(rows); ++j)
    for (uint32_t k = 0; k < uint32_t(ring); ++k) {
      const uint32_t a = j * uint32_t(ring) + k, b = j * uint32_t(ring) + (k + 1) % uint32_t(ring), r = uint32_t(ring);
      m.tris.insert(m.tris.end(), {a, a + r, b, b, a + r, b + r});
    }
  // Closed at the root and at the tip.
  for (uint32_t k = 1; k + 1 < uint32_t(ring); ++k) {
    const uint32_t e = uint32_t(rows * ring);
    m.tris.insert(m.tris.end(), {0, k, k + 1, e, e + k + 1, e + k});
  }
  return m;
}

double LockForm::turn(double a) const {
  const double c = std::cos(a), across = std::hypot(side * std::sin(a), (c > 0 ? front : back) * c);
  return kPi / 2 * std::sqrt((across * across + high * high) / 2);
}

LockPoint LockForm::at(double a, double along, double swing) const {
  const double s = std::sin(a), c = std::cos(a), deep = c > 0 ? front : back, wide = turn(a), q = std::min(along / wide, 1.) * kPi / 2;
  const auto place = [&](double az, double q1, double low) {
    const double m = low / fall, k = m <= 0 ? 1 : 1 + swing * flare * soft(0, .74, m) - tuck * std::pow(std::min(m, 1.2), 7);
    const double d = std::cos(az) > 0 ? front : back;
    return middle + V3{side * std::sin(q1) * std::sin(az) * k, high * std::cos(q1) - low, d * std::sin(q1) * std::cos(az) * k};
  };
  const double low = std::max(0., along - wide);
  LockPoint p{place(a, q, low), {}};
  if (low <= 0) p.out = unit(V3{std::sin(q) * s / side, std::cos(q) / high, std::sin(q) * c / deep});
  else {
    const double e = 1e-3 * fall;
    const V3 run = place(a, q, low + e) - place(a, q, std::max(0., low - e)), round = place(a + 1e-3, q, low) - place(a - 1e-3, q, low);
    p.out = unit(cross(run, round));
    if (dot(p.out, V3{s, 0, c}) < 0) p.out = p.out * -1;
  }
  return p;
}

const char* name_of(Section s) {
  constexpr const char* names[] = {"fringe", "temple", "top", "back", "nape"};
  return names[int(s)];
}

std::vector<Lock> lay_locks(const LockForm& form, const LockCut& cut) {
  std::vector<Lock> all;
  const double unit_ = form.high, full = .7 + .5 * cut.density;
  // Beside the face hair hangs straight, behind the ears it swings out; the
  // change is gradual, so that no lock cuts through its neighbour.
  const auto put = [&](Lock l) {
    l.id = int(all.size()), l.swing = soft(.55, 1.65, kPi - std::fabs(std::fmod(std::fabs(l.from), 2 * kPi) - kPi)), all.push_back(l);
  };
  // Roots do not meet in one point: each layer begins lower than the one over
  // it, and its locks lie before the gaps of that one.
  struct Row { Layer layer; int many; double root, spread, end, lift, wide; };
  const double open = 1.02;  // the azimuth where the fringe ends
  const Row rows[] = {{Layer::under, int(17 * full), .62, .10, .97, -.050, .86}, {Layer::middle, int(20 * full), .30, .16, .985, -.018, .70}, {Layer::outer, int(18 * full), .02, .05, 1, .012, .66}};
  for (const Row& r : rows)
    for (int i = 0; i < r.many; ++i) {
      const double seed = i + 40. * int(r.layer), pitch = 2 * (kPi - open) / r.many, stagger = r.layer == Layer::middle ? .5 : r.layer == Layer::under ? .25 : 0;
      Lock l;
      const double t = (i + .5 + stagger * .9) / r.many + (chance(seed) - .5) * .5 / r.many, a = open + 2 * (kPi - open) * std::min(t, 1 - .3 / r.many);
      const double rear = 1 - soft(.0, .9, kPi - std::fabs(a - kPi) - 1.2);  // 1 beside the face, 0 behind
      l.layer = r.layer, l.section = r.layer == Layer::under && rear < .5 ? Section::nape : r.root < .2 ? Section::top : Section::back;
      l.root = unit_ * (r.root + r.spread * chance(seed, 1)), l.end = cut.length * r.end * (1 - .05 * chance(seed, 2) - .02 * rear);
      // Behind, the ends run together towards the middle of the neck.
      l.from = a, l.to = a + (kPi - a) * .24 * (1 - .8 * rear) + (chance(seed, 4) - .5) * .10;
      l.wide = pitch * r.wide * (.80 + .55 * chance(seed, 5)), l.lift = unit_ * (r.lift + .010 * chance(seed, 6)), l.sway = (chance(seed, 7) - .5) * .12, l.point = r.layer == Layer::outer ? .9 + 1.2 * chance(seed, 8) : 2.4 + 2 * chance(seed, 8);
      l.bow = r.layer == Layer::outer ? unit_ * .05 * (chance(seed, 9) - .3) : 0;
      put(l);
    }
  // The fringe falls in groups, whose ends close up and leave notches.
  const double part = .12 * cut.part;
  const double groups[] = {-.86, -.50, -.21, .10, .40, .74};
  for (int layer = 0; layer < 3; ++layer) {
    const int many = int((layer == 0 ? 9 : layer == 1 ? 14 : 15) * full);
    for (int i = 0; i < many; ++i) {
      const double seed = 200. + 40 * layer + i, a = -open + 2 * open * (i + .5 + (layer == 1 ? .4 : 0) + (chance(seed) - .5) * .4) / many;
      double at = groups[0];
      for (double g : groups) if (std::fabs(g - a) < std::fabs(at - a)) at = g;
      Lock l;
      l.section = Section::fringe, l.layer = Layer(layer), l.from = a * .92 + part, l.to = a + (at - a) * (.20 + .22 * chance(seed, 1));
      l.root = unit_ * (layer == 2 ? .10 + .12 * chance(seed, 2) : .35 + .1 * chance(seed, 2));
      l.end = cut.fringe * (1 + .16 * soft(.55, 1, std::fabs(a)) - .05 * chance(seed, 3) - (layer == 0 ? .07 : 0));
      l.wide = 2 * open / many * (.56 + .24 * chance(seed, 4)) * (layer == 0 ? 1.25 : 1), l.lift = unit_ * (-.022 + .020 * layer + .006 * chance(seed, 5)), l.sway = (chance(seed, 6) - .5) * .07, l.point = 2.6 + 3 * chance(seed, 7);
      put(l);
    }
  }
  // Beside the face: long, pointed, one before the other.
  for (int s : {-1, 1})
    for (int i = 0; i < 4; ++i) {
      const double seed = 340. + i + (s > 0 ? 11 : 0);
      Lock l;
      l.section = Section::temple, l.layer = i < 3 ? Layer::outer : Layer::middle, l.from = s * (.80 + .13 * i), l.to = s * (.80 + .14 * i);
      l.root = unit_ * (.16 + .1 * chance(seed)), l.end = cut.temple * (.98 + .05 * i - .03 * chance(seed, 1)), l.wide = .14 + .02 * i, l.lift = unit_ * (.034 - .006 * i), l.sway = s * .06, l.point = 1.1;
      put(l);
    }
  // A few thin ones that left the rest.
  const int loose = int(4 + 16 * cut.density);
  for (int i = 0; i < loose; ++i) {
    const double seed = 400. + i, t = (i + chance(seed)) / loose;
    const bool front = i % 4 == 3;
    Lock l;
    l.layer = Layer::loose, l.section = front ? Section::fringe : Section::back, l.from = front ? -.8 + 1.6 * t : 1.25 + (2 * kPi - 2.5) * t, l.to = l.from + (chance(seed, 1) - .5) * (front ? .12 : .26);
    l.root = unit_ * (.4 + .5 * chance(seed, 2)), l.end = front ? cut.fringe * (.97 + .08 * chance(seed, 3)) : cut.length * (.90 + .08 * chance(seed, 3));
    l.wide = front ? .012 : .016 + .014 * chance(seed, 4), l.lift = unit_ * .034, l.sway = (chance(seed, 5) - .5) * .22, l.bow = front ? 0 : unit_ * (.06 + .16 * chance(seed, 6)), l.point = 1.1;
    put(l);
  }
  return all;
}

Lock cut_lock(const Lock& lock, double length) {
  Lock l = lock;
  if (length >= l.length()) return l;
  if (l.full <= 0) l.full = l.end;
  l.end = l.root + std::max(length, .02);
  return l;
}

LockMesh mesh_lock(const LockForm& form, const LockCut& cut, const Lock& l, int rows, int across) {
  const double whole = (l.full > 0 ? l.full : l.end) - l.root, share = l.length() / whole;
  const auto face = [&](double u, double v) {
    // The way is that of the lock before it was cut; only its tip is new.
    const double w = v * share, along = l.root + l.length() * v, wide = form.turn(l.from);
    const double go = soft(.15, 1, w), a = l.from + (l.to - l.from) * go + l.sway * std::sin(kPi * w) * w;
    const double narrow = std::pow(std::max(0., 1 - std::pow(v, 1 + 1.7 * l.point)), .85), begin = 1.25 - .25 * soft(.05, .35, along / wide);
    LockPoint p = form.at(a + u * l.wide * narrow * begin * (1 + .25 * soft(.5, 1.6, along / wide)), along, l.swing);
    // One edge lies on the next lock, the other under the one before.
    const double off = l.lift + form.high * .010 * u * std::min(1., 2 * l.wide / .3) + l.bow * std::sin(kPi * std::min(1., w * 1.02)) * soft(.35, .8, w);
    p.at = p.at + p.out * (off * soft(-.10, .45, along / wide) + form.high * (.004 * std::sin(l.id * 2.4) - .012) * (1 - soft(.0, .35, along / wide)));
    return p;
  };
  LockPaint paint = cut.paint;
  paint.seed = l.id * 1.37 + 1;
  // One ring round the head, a little uneven from lock to lock.
  const double ring = form.turn(l.from) * (.60 + .045 * std::sin(l.from * 7) + .05 * (chance(paint.seed, 21) - .5));
  paint.ring = l.layer == Layer::outer && l.wide > .05 ? (ring - l.root) / l.length() : -1, paint.wide = form.high * .24 / l.length();
  if (paint.ring < .06 || paint.ring > .8) paint.ring = -1;
  if (l.layer == Layer::under) paint.dim = .60, paint.line = .5;
  if (l.layer == Layer::middle) paint.dim = .86;
  if (l.layer == Layer::loose) paint.shade = 0, paint.line = .35;
  const double deep = form.high * (l.layer == Layer::loose ? .008 : .022);
  return sweep(face, [&](double v) { return deep * (.4 + .6 * soft(0, .3, v)) * std::sqrt(std::max(0., 1 - v * v)) + 1e-5; }, rows, across, paint);
}

LockMesh mesh_coat(const LockForm& form, const LockCut& cut) {
  LockMesh m;
  constexpr int kRound = 56, kDown = 16;
  LockPaint paint = cut.paint;
  const auto vertex = [&](double a, double t) {
    const double low = std::cos(a) > .45 ? .80 : 1.12;
    LockPoint p = form.at(a, std::max(1e-4, form.turn(a) * low * t));
    p.at = p.at - p.out * (form.high * (.022 + .063 * soft(.1, .6, t)));
    paint.seed = std::floor(a * 9);
    LockVertex v{p.at, p.out, unit(form.at(a, form.turn(a) * low * t + .001).at - form.at(a, form.turn(a) * low * t).at), a / kPi - 1, t, painted(paint, 0, t * .4, p.at), true};
    v.color = v.color * .62;
    return v;
  };
  m.points.push_back(vertex(0, 0)), m.points[0].at = form.middle + V3{0, form.high * .978, 0}, m.points[0].out = {0, 1, 0};
  for (int j = 1; j <= kDown; ++j)
    for (int i = 0; i < kRound; ++i) m.points.push_back(vertex(2 * kPi * i / kRound, double(j) / kDown));
  for (uint32_t i = 0; i < kRound; ++i) {
    const uint32_t n = (i + 1) % kRound;
    m.tris.insert(m.tris.end(), {0, 1 + i, 1 + n});
    for (uint32_t j = 0; j + 1 < kDown; ++j) {
      const uint32_t a = 1 + j * kRound + i, b = 1 + j * kRound + n;
      m.tris.insert(m.tris.end(), {a, a + kRound, b, b, a + kRound, b + kRound});
    }
  }
  return m;
}

}  // namespace tessera::body
