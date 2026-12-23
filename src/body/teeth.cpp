// Teeth: each a crown of its own along the arch of the jaw, by kind and by the
// age it comes in, and the gums they stand in.
#include <algorithm>
#include <cmath>

#include "human.hpp"
#include "shell.hpp"

namespace tessera::body {
namespace {

enum Kind { kIncisor, kCanine, kPremolar, kMolar };
struct Tooth {
  Kind kind;
  double tall, wide, deep;  // the crown, mm: neck to edge, along the arch, across it
};
// From the middle back. A place holds a milk tooth until the tooth that takes
// over comes in; the two molars at the back have none before them.
struct Place {
  Tooth grown;
  double comes;  // years
  Tooth milk;
};
constexpr Tooth kNone{kMolar, 0, 0, 0};
constexpr Place kPlaces[2][7] = {
    {{{kIncisor, 10.5, 8.5, 7}, 7.5, {kIncisor, 6, 6.5, 5}},
     {{kIncisor, 9, 6.5, 6}, 8.5, {kIncisor, 5.6, 5.1, 4}},
     {{kCanine, 10, 7.5, 8}, 11.5, {kCanine, 6.5, 7, 7}},
     {{kPremolar, 8.5, 7, 9}, 10.5, {kMolar, 5.1, 7.3, 8.5}},
     {{kPremolar, 8.5, 7, 9}, 11, {kMolar, 5.7, 8.2, 10}},
     {{kMolar, 7.5, 10, 11}, 6.5, kNone},
     {{kMolar, 7, 9, 11}, 12.5, kNone}},
    {{{kIncisor, 9, 5, 6}, 6.5, {kIncisor, 5, 4.2, 4}},
     {{kIncisor, 9.5, 5.5, 6.5}, 7.5, {kIncisor, 5.2, 4.1, 4}},
     {{kCanine, 11, 7, 7.5}, 9.5, {kCanine, 6, 5, 4.8}},
     {{kPremolar, 8.5, 7, 7.5}, 11, {kMolar, 6, 7.7, 7}},
     {{kPremolar, 8, 7, 8}, 11.5, {kMolar, 5.5, 9.9, 8.7}},
     {{kMolar, 7.5, 11, 10.5}, 6.5, kNone},
     {{kMolar, 7, 10.5, 10}, 12, kNone}}};

// Outline of a crown at some heights from the neck to the edge: its share of
// the full width and depth, and how far what it lost in depth was lost at the back.
struct Ring {
  double at, wide, deep, back;
};
constexpr Ring kRings[4][6] = {
    {{-.12, .74, .86, 0}, {.06, .80, .96, .1}, {.3, .92, .86, .45}, {.6, 1, .56, .8}, {.88, .99, .32, .78}, {1, .92, .20, .7}},
    {{-.12, .70, .88, 0}, {.06, .77, .98, .1}, {.3, .93, .95, .3}, {.58, 1, .70, .6}, {.82, .72, .42, .6}, {1, .26, .16, .5}},
    {{-.12, .70, .86, 0}, {.06, .76, .92, 0}, {.35, .94, 1, 0}, {.65, 1, .96, 0}, {.88, .90, .78, 0}, {1, .70, .56, 0}},
    {{-.12, .76, .86, 0}, {.06, .82, .92, 0}, {.35, .96, 1, 0}, {.65, 1, .97, 0}, {.88, .94, .84, 0}, {1, .80, .64, 0}}};

// The line of the teeth's edges, by the way along it from the middle.
struct Arch {
  std::vector<V3> at, up;  // `up`: from the gum to the edge
  std::vector<double> way;
  std::vector<size_t> node;
  std::vector<double> part;
  const std::vector<Point>* nodes = nullptr;

  Arch(const std::vector<Point>& line, const Human& h, double sign) : nodes(&line) {
    const size_t n = line.size();
    constexpr int kSteps = 10;
    auto node_at = [&](long i) { return line[size_t(std::clamp<long>(i, 0, long(n) - 1))].p; };
    for (size_t i = 0; i + 1 < n; ++i)
      for (int k = 0; k < kSteps + (i + 2 == n); ++k) {
        const double t = double(k) / kSteps, t2 = t * t, t3 = t2 * t;
        const V3 a = node_at(long(i) - 1), b = node_at(long(i)), c = node_at(long(i) + 1), d = node_at(long(i) + 2);
        at.push_back((b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * t2 + (b * 3 - a - c * 3 + d) * t3) * .5);
        up.push_back(unit(h.face[line[i].from[0]][1] * (1 - t) + h.face[line[i + 1].from[0]][1] * t) * sign);
        node.push_back(i), part.push_back(t);
      }
    way.push_back(0);
    for (size_t i = 1; i < at.size(); ++i) way.push_back(way.back() + len(at[i] - at[i - 1]));
    const double middle = way[(n / 2) * kSteps];
    for (double& w : way) w -= middle;
  }
  struct Spot {
    V3 at, along, out, up;
    Point goes;  // what moves it
  };
  Spot spot(double w) const {
    const size_t i = size_t(std::clamp<long>(std::upper_bound(way.begin(), way.end(), w) - way.begin() - 1, 0, long(way.size()) - 2));
    const double t = (w - way[i]) / (way[i + 1] - way[i]);
    Spot s;
    s.at = at[i] + (at[i + 1] - at[i]) * t;
    s.up = up[i];
    const size_t a = i > 2 ? i - 3 : 0, b = std::min(i + 4, at.size() - 1);
    s.along = at[b] - at[a];
    s.along = unit(s.along - s.up * dot(s.along, s.up));
    s.out = cross(s.along, s.up);
    const V3 back = at[at.size() / 2] - (at.front() + at.back()) * .5;  // towards the front teeth
    const V3 from = s.at - ((at.front() + at.back()) * .5 + back * .3);
    if (dot(s.out, from) < 0) s.out = s.out * -1;
    const double x = std::clamp(part[i] + t / 10, 0.0, 1.0);
    const Point &p = (*nodes)[node[i]], &q = (*nodes)[node[i] + 1];
    s.goes = p;
    s.goes.from = {p.from[0], q.from[0], kStill}, s.goes.share = {float(1 - x), float(x), 0};
    return s;
  }
};

// The skin round the mouth, shut and wide open, seen from the front: teeth and
// gums have to stay behind it.
class Lips {
 public:
  Lips(const Human& h, int level) : h_(h) {
    const auto& P = h.points[size_t(level)];
    const auto& frame = h.face[h.inner[1][h.inner[1].size() / 2].from[0]];
    side_ = unit(frame[0]), up_ = unit(frame[1]), front_ = unit(frame[2]);
    for (const FaceMove& f : face_moves())
      if (f.name == "jaw_open") jaw_ = &f;
    for (const Tri& t : h.tris[size_t(level)]) {
      if (std::any_of(t.begin(), t.end(), [&](uint32_t i) { const Point& p = P[i]; return p.eye > 0 || p.rest.y < 1.46 || p.rest.y > 1.57 || std::fabs(p.rest.x) > .05 || p.rest.z < .06; })) continue;
      for (size_t open = 0; open < 2; ++open) {
        std::array<V3, 3> c;
        for (size_t k = 0; k < 3; ++k) c[k] = seen(P[t[k]], P[t[k]].p, open);
        if ((c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x) > 1e-12) skin_[open].push_back(c);
      }
    }
  }
  // How far places have to go inwards, against `out`, until the skin covers them all.
  double inwards(const std::vector<Point>& points, V3 out) const {
    constexpr double kStep = .0004, kMost = .008;
    double by = 0;
    for (const Point& p : points)
      while (by < kMost && !covered(p, p.p - out * by)) by += kStep;
    return by;
  }

 private:
  V3 seen(const Point& p, V3 at, size_t open) const {
    if (open && jaw_)
      for (size_t k = 0; k < 3; ++k)
        if (const uint16_t i = p.from[k]; i != kStill) at = at + (h_.face[i][0] * jaw_->move[i].x + h_.face[i][1] * jaw_->move[i].y + h_.face[i][2] * jaw_->move[i].z) * double(p.share[k]);
    return {dot(at, side_), dot(at, up_), dot(at, front_)};
  }
  bool covered(const Point& p, V3 at) const {
    for (size_t open = 0; open < 2; ++open) {
      const V3 q = seen(p, at, open);
      double skin = -1e9;
      for (const auto& c : skin_[open]) {
        const double all = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x);
        const double u = ((q.x - c[0].x) * (c[2].y - c[0].y) - (q.y - c[0].y) * (c[2].x - c[0].x)) / all;
        const double v = ((c[1].x - c[0].x) * (q.y - c[0].y) - (c[1].y - c[0].y) * (q.x - c[0].x)) / all;
        if (u >= 0 && v >= 0 && u + v <= 1) skin = std::max(skin, c[0].z + (c[1].z - c[0].z) * u + (c[2].z - c[0].z) * v);
      }
      if (skin > -1e8 && q.z > skin - .0012) return false;
    }
    return true;
  }
  const Human& h_;
  const FaceMove* jaw_ = nullptr;
  V3 side_, up_, front_;
  std::array<std::vector<std::array<V3, 3>>, 2> skin_;
};

}  // namespace

void grow_teeth(Painter& out, const Human& h, double age, int level) {
  const Material enamel{.38f, 0, 0, .35f}, moist{.5f, 0, 0, .3f};
  double front = -1e9;
  for (const Point& p : h.inner[0]) front = std::max(front, p.p.z);
  // Little light gets in: it falls off behind the lips, and what faces the tongue is in the shade.
  auto lit = [&](V3 at, V3 n, V3 outward) {
    const double inside = std::clamp(.5 - 1.5 * dot(n, outward), 0.0, 1.0);
    return std::exp(-std::max(0.0, front - at.z) / .024) * (1 - .8 * inside);
  };
  const double worn = std::clamp((age - 25) / 55, 0.0, 1.0);
  const Colour edge = mix({.72, .61, .44}, {.58, .45, .26}, worn), neck = mix({.66, .52, .33}, {.50, .35, .18}, worn), gum{.48, .16, .14};

  const Lips lips(h, level);
  for (size_t jaw = 0; jaw < 2; ++jaw) {
    const Arch arch(h.inner[jaw], h, jaw ? 1 : -1);
    std::vector<Tooth> row;
    double all = 0;
    for (const Place& p : kPlaces[jaw]) {
      Tooth t = age >= p.comes ? p.grown : p.milk;
      // A new tooth comes out of the gum over some years.
      if (age >= p.comes) t.tall *= .62 + .38 * std::clamp((age - p.comes) / 4, 0.0, 1.0);
      if (t.wide > 0) row.push_back(t), all += t.wide * .001;
    }
    // A small jaw has smaller teeth.
    const double size = std::min(1.0, arch.way.back() * .97 / all) * .001;
    // The lower front teeth close behind the upper ones.
    const double behind = jaw ? 2.2 * size : 0;

    struct Stand {
      double at, half, tall, deep;
    };
    std::vector<Stand> stands;
    const int around = level == 0 ? 14 : 8;
    std::vector<size_t> rings = level == 0 ? std::vector<size_t>{0, 1, 2, 3, 4, 5} : std::vector<size_t>{0, 2, 3, 5};
    for (int side : {-1, 1}) {
      double way = 0;
      for (const Tooth& t : row) {
        const double w = t.wide * size, tall = t.tall * size, deep = t.deep * size;
        const double centre = (way + w / 2) * side;
        way += w;
        stands.push_back({centre, w / 2, tall, deep});
        const Arch::Spot s = arch.spot(centre);
        const bool turned = dot(cross(s.along, s.out), s.up) < 0;
        Shell crown;
        auto put = [&](V3 p) {
          Point q = s.goes;
          q.p = p;
          crown.p.push_back(q);
        };
        for (size_t r : rings) {
          const Ring& g = kRings[t.kind][r];
          const V3 c = s.at + s.up * ((g.at - 1) * tall) - s.out * (behind + deep / 2 - (1 - g.deep) * g.back * deep / 2);
          for (int k = 0; k < around; ++k) {
            const double a = 6.283185307 * k / around, x = std::cos(a), y = std::sin(a);
            auto square = [](double v) { return std::copysign(std::pow(std::fabs(v), .72), v); };
            // Cusps: one outside and one inside, or four at the corners.
            const double high = g.at > .8 ? (t.kind == kPremolar ? .10 * (y * y - .5) : t.kind == kMolar ? .10 * (4 * x * x * y * y - .5) : 0) : 0;
            put(c + s.along * (square(x) * g.wide * .485 * w) + s.out * (square(y) * g.deep * .5 * deep) + s.up * (high * tall));
          }
        }
        const uint32_t n = uint32_t(around);
        auto face = [&](uint32_t a, uint32_t b, uint32_t c) { crown.t.push_back(turned ? Tri{a, c, b} : Tri{a, b, c}); };
        for (uint32_t r = 0; r + 1 < rings.size(); ++r)
          for (uint32_t k = 0; k < n; ++k) {
            const uint32_t a = r * n + k, b = r * n + (k + 1) % n;
            face(a, b, b + n), face(a, b + n, a + n);
          }
        const Ring& last = kRings[t.kind][5];
        put(s.at - s.out * (behind + deep / 2 - (1 - last.deep) * last.back * deep / 2) - s.up * (t.kind >= kPremolar ? .14 * tall : -.01 * tall));
        for (uint32_t k = 0, r = uint32_t(rings.size() - 1) * n; k < n; ++k) face(r + k, r + (k + 1) % n, uint32_t(crown.p.size() - 1));
        const double in = lips.inwards(crown.p, s.out);
        for (Point& p : crown.p) p.p = p.p - s.out * in;
        out.add(crown, [](const Point& p) { return p.p; },
                [&](const Point& p, V3 normal) {
                  const double u = std::clamp(1 + dot(p.p - s.at, s.up) / tall, 0.0, 1.0);
                  return mix(neck, edge, std::sqrt(u)) * ((t.kind == kCanine ? .93 : 1) * lit(p.p, normal, s.out));
                },
                enamel, true);
      }
    }
    std::sort(stands.begin(), stands.end(), [](const Stand& a, const Stand& b) { return a.at < b.at; });

    // The gum: over the root on both sides, up to the neck of each tooth and a
    // little higher between two of them.
    std::vector<double> ways;
    const int cuts = level == 0 ? 6 : 3;
    const Stand first = stands.front(), final = stands.back();
    ways.push_back(std::max(arch.way.front(), first.at - first.half - .004));
    for (const Stand& s : stands)
      for (int k = 0; k < cuts; ++k) ways.push_back(s.at + s.half * (2.0 * k / cuts - 1));
    ways.push_back(final.at + final.half);
    ways.push_back(std::min(arch.way.back(), final.at + final.half + .004));
    Shell flesh;
    std::vector<V3> outward;
    constexpr uint32_t kAcross = 7;
    bool turned = false;
    size_t near = 0;
    for (double w : ways) {
      while (near + 1 < stands.size() && w > stands[near].at + stands[near].half + 1e-9) ++near;
      // Height and depth go over smoothly from tooth to tooth.
      const Stand& s = stands[near];
      const double x = std::clamp((w - s.at) / s.half, -1.0, 1.0);
      const size_t other = x < 0 ? (near ? near - 1 : near) : std::min(near + 1, stands.size() - 1);
      const double share = std::fabs(x) * .5;
      const double tall = s.tall + (stands[other].tall - s.tall) * share, deep = s.deep + (stands[other].deep - s.deep) * share;
      const double between = std::pow(std::fabs(x), 3) * .2 * tall;
      const Arch::Spot p = arch.spot(w);
      turned = dot(cross(p.along, p.out), p.up) < 0;
      const double mm = size;
      // Across: out from the arch, and up from the neck.
      const double shape[kAcross][2] = {{-2.5 * mm - .15 * deep, -3.2 * mm}, {-.2 * mm, -1.6 * mm}, {.35 * mm, -.4 * mm + between * .6}, {-.9 * mm - .06 * deep, between},
                                        {-deep + .9 * mm, between}, {-deep - .4 * mm, -.4 * mm + between * .6}, {-deep - .8 * mm, -4 * mm}};
      for (const auto& c : shape) {
        Point q = p.goes;
        q.p = p.at + p.out * (c[0] - behind) + p.up * (c[1] - tall);
        q.p = q.p - p.out * lips.inwards({q}, p.out);
        flesh.p.push_back(q), outward.push_back(p.out);
      }
    }
    for (uint32_t i = 0; i + 1 < ways.size(); ++i)
      for (uint32_t k = 0; k + 1 < kAcross; ++k) {
        const uint32_t a = i * kAcross + k, b = a + kAcross;
        auto face = [&](uint32_t x, uint32_t y, uint32_t z) { flesh.t.push_back(turned ? Tri{x, z, y} : Tri{x, y, z}); };
        face(a, b, b + 1), face(a, b + 1, a + 1);
      }
    const Point* start = flesh.p.data();
    out.add(flesh, [](const Point& p) { return p.p; }, [&](const Point& p, V3 normal) { return gum * lit(p.p, normal, outward[size_t(&p - start)]); }, moist, true);
  }
}

}  // namespace tessera::body
