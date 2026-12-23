// What a person wears over close clothes: a knitted cap with hanging ears, a
// rucksack and its straps. Each takes its shape from the body under it.
#include "shell.hpp"

namespace tessera::body {

namespace {

constexpr double kTurn = 6.283185307179586;

// Rows of places, each row closed on itself, joined to a skin and closed at
// both ends. `hold` says what moves a place.
template <class C, class H>
void loft(Painter& out, const std::vector<std::vector<V3>>& rows, C colour, H hold, const Material& mat, bool first_end = true, bool last_end = true) {
  const size_t R = rows.size(), N = rows[0].size();
  std::vector<V3> n(R * N);
  std::vector<Tri> tris;
  std::vector<V3> at;
  for (const auto& r : rows) at.insert(at.end(), r.begin(), r.end());
  for (size_t r = 0; r + 1 < R; ++r)
    for (size_t k = 0; k < N; ++k) {
      const uint32_t a = uint32_t(r * N + k), b = uint32_t(r * N + (k + 1) % N), c = a + uint32_t(N), d = b + uint32_t(N);
      tris.push_back({a, c, b}), tris.push_back({b, c, d});
    }
  for (const auto& [r, on] : {std::pair<size_t, bool>{0, first_end}, {R - 1, last_end}}) {
    if (!on) continue;
    V3 middle{};
    for (const V3& p : rows[r]) middle = middle + p * (1.0 / double(N));
    const uint32_t m = uint32_t(at.size());
    at.push_back(middle), n.push_back({});
    for (size_t k = 0; k < N; ++k) {
      const uint32_t a = uint32_t(r * N + k), b = uint32_t(r * N + (k + 1) % N);
      if (r) tris.push_back({a, m, b});
      else tris.push_back({m, a, b});
    }
  }
  // Outwards, whichever way the rows run.
  double inside = 0;
  for (const Tri& t : tris) inside += dot(at[t[0]] - at[0], cross(at[t[1]] - at[0], at[t[2]] - at[0]));
  if (inside < 0)
    for (Tri& t : tris) std::swap(t[1], t[2]);
  for (const Tri& t : tris) {
    const V3 c = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
    for (uint32_t i : t) n[i] = n[i] + c;
  }
  const uint32_t first = uint32_t(out.m.positions.size() / 3);
  for (size_t i = 0; i < at.size(); ++i) {
    Point p;
    p.p = at[i];
    hold(p);
    out.vertex(p, at[i], unit(n[i]), colour(at[i], i / N, i % N), mat);
  }
  for (const Tri& t : tris) out.m.indices.insert(out.m.indices.end(), {first + t[0], first + t[1], first + t[2]});
}

double corner(double v, double k) { return std::copysign(std::pow(std::fabs(v), k), v); }

}  // namespace

void add_hat(Painter& out, const Design& d, const Human& h, double hair_lift, size_t hair_from, int level) {
  if (d.get("hat") < .5) return;
  const double s = h.scale, ears = d.get("hat_ears");
  const Colour wool = colour_of(d.color("hat"));
  const Material knit{.92f, 0, .6f, .1f};
  const uint8_t head = uint8_t(h.rig.find("head")), neck = uint8_t(h.rig.find("neck")), chest = uint8_t(h.rig.find("chest"));
  // The middle of the head, behind the eyes, and its size against the standard one.
  V3 middle{};
  double count = 0, size = 0;
  std::vector<const Point*> skull;
  for (const Point& p : h.points[size_t(std::min(level, 1))]) {
    if (p.rest.y < 1.535 || p.eye > .5 || p.arm > 0) continue;
    skull.push_back(&p);
    if (p.rest.y > 1.59 && p.rest.y < 1.64 && p.ear < .1) middle = middle + p.p, count += 1;
  }
  if (count == 0) return;
  middle = middle * (1 / count);
  for (const Point* p : skull)
    if (p->rest.y > 1.59 && p->rest.y < 1.64 && p->ear < .1) size += len(p->p - middle) / count;
  const double k = size / .088;  // of the head against the standard one
  const int around = level == 0 ? 56 : level == 1 ? 32 : 14, down = level == 0 ? 18 : level == 1 ? 10 : 5;
  const auto way = [](double round, double up) { return V3{std::sin(round) * std::cos(up), std::sin(up), std::cos(round) * std::cos(up)}; };
  // The rim: over the brow in front, under the ears at the side, on the nape behind.
  const auto rim = [](double round) {
    const double off = std::fabs(std::remainder(round, kTurn)) * 57.29578;
    return (22 - 54 * smooth(ramp(off, 38, 84)) + 3 * smooth(ramp(off, 120, 180))) / 57.29578;
  };
  // How far the head with its hair and ears reaches each way.
  std::vector<std::vector<double>> reach(size_t(down) + 1, std::vector<double>(size_t(around)));
  const double gap = hair_lift * 1.25 + .006 * s;
  const auto up_at = [&](int r, double round) { const double low = rim(round); return low + (kTurn / 4 - low) * (1 - double(r) / down) * .995; };
  for (int r = 0; r <= down; ++r)
    for (int c = 0; c < around; ++c) {
      const double round = c * kTurn / around;
      const V3 go = way(round, up_at(r, round));
      double most = 0;
      for (const Point* p : skull) {
        const V3 o = p->p - middle;
        const double along = dot(o, go), l = len(o);
        if (along > .955 * l) most = std::max(most, along);
      }
      reach[size_t(r)][size_t(c)] = most;
    }
  // Wool does not follow every bump.
  for (int round = 0; round < (level == 0 ? 5 : 2); ++round) {
    auto was = reach;
    for (int r = 0; r <= down; ++r)
      for (int c = 0; c < around; ++c) {
        const auto& row = was[size_t(r)];
        const double side = (row[size_t((c + 1) % around)] + row[size_t((c + around - 1) % around)]) / 2;
        const double line = r == 0 ? was[1][size_t(c)] : r == down ? was[size_t(r - 1)][size_t(c)] : (was[size_t(r - 1)][size_t(c)] + was[size_t(r + 1)][size_t(c)]) / 2;
        reach[size_t(r)][size_t(c)] = std::max(row[size_t(c)] - .002 * s, row[size_t(c)] * .4 + (side + line) * .3);
      }
  }
  // Hair that hangs out under it falls straight from the widest place; the rim goes round it.
  if (hair_lift > 0 && d.get("hair_length") > .12)
    for (int c = 0; c < around; ++c) {
      const double round = c * kTurn / around, behind = smooth(ramp(std::fabs(std::remainder(round, kTurn)), 1.2, 1.7));
      double wide = 0;
      for (int r = 0; r <= down; ++r) {
        const double up = up_at(r, round);
        double& v = reach[size_t(r)][size_t(c)];
        wide = std::max(wide, v * std::cos(up));
        if (up < 0) v = std::max(v, v + ((wide + .006 * s) / std::cos(up) - v) * behind);
      }
    }
  const auto place = [&](int r, int c, double more) {
    const double round = c * kTurn / around, up = up_at(r, round);
    // Loose at the crown; the turned-up rim is twice as thick.
    const double t = double(r) / down, slack = .014 * s * smooth(ramp(up, .7, 1.5)), band = .005 * s * smooth(ramp(t, .78, .83));
    const double rib = level == 0 ? .0011 * s * std::sin(c * kTurn / around * 28) * ramp(t, .1, .3) : 0;
    return middle + way(round, up) * (reach[size_t(r)][size_t(c)] + gap + slack + band + rib + more);
  };
  // The wool holds down the hair under it.
  for (size_t i = hair_from; i * 3 < out.m.positions.size(); ++i) {
    float* at = &out.m.positions[i * 3];
    const V3 o = V3{at[0], at[1], at[2]} - middle;
    const double l = len(o), round = std::atan2(o.x, o.z), up = std::asin(clamp(o.y / std::max(1e-9, l), -1, 1)), low = rim(round);
    if (up < low - .06) continue;
    const double r = clamp((1 - (up - low) / (kTurn / 4 - low)) * down, 0, down), c = (round < 0 ? round + kTurn : round) / kTurn * around;
    const size_t r0 = size_t(std::min(r, down - 1.0)), c0 = size_t(c) % size_t(around), c1 = (c0 + 1) % size_t(around);
    const double y = r - double(r0), x = c - std::floor(c);
    const double most = (reach[r0][c0] * (1 - x) + reach[r0][c1] * x) * (1 - y) + (reach[r0 + 1][c0] * (1 - x) + reach[r0 + 1][c1] * x) * y + gap - .004 * s;
    if (l <= most) continue;
    const V3 q = middle + o * (most / l);
    at[0] = float(q.x), at[1] = float(q.y), at[2] = float(q.z);
  }
  std::vector<std::vector<V3>> rows;
  for (int r = 0; r <= down; ++r) {
    rows.emplace_back();
    for (int c = 0; c < around; ++c) rows.back().push_back(place(r, c, 0));
  }
  for (double in : {.35, 1.0}) {  // the edge, turned in to the skin
    rows.emplace_back();
    for (int c = 0; c < around; ++c) rows.back().push_back(place(down, c, -(gap + .004 * s) * in) + V3{0, (in < 1 ? -.003 : .004) * s, 0});
  }
  const auto to_head = [&](Point& p) { p.joint = {head, 0, 0, 0}, p.weight = {1, 0, 0, 0}; };
  loft(out, rows, [&](V3 at, size_t r, size_t c) {
    const double fold = double(r) / down > .8 ? 1.14 : 1;
    return wool * ((c & 1 ? .9 : 1.04) * fold * (r > size_t(down) ? .5 : 1) * (1 + .25 * cloud(at * (60 / s))));
  }, to_head, knit, true, false);

  if (ears <= 0) return;
  // Long flat ears of the same wool that hang from the sides of the crown.
  const double nape = h.rig.bones[neck].head.y, long_ = (.10 + .24 * ears) * s * std::max(1.0, k * .95);
  const int steps = level == 0 ? 18 : level == 1 ? 9 : 5, ring = level == 0 ? 14 : level == 1 ? 8 : 5;
  for (int side : {-1, 1}) {
    // Out over the wool first, then straight down, clear of what is under it.
    const double round = side * 1.75;
    const V3 out_ = way(round, 0), over = way(round, .80);
    const auto wide_at = [&](V3 p) {  // how far the cap and the cheek stand out at that height
      double most = 0;
      for (const Point* q : skull)
        if (std::fabs(q->p.y - p.y) < .02 * s) most = std::max(most, dot(q->p - middle, out_));
      return most;
    };
    std::vector<V3> path;
    V3 at = middle + over * (size * .99 + gap - .004 * s), go = unit(out_ + V3{0, .15, 0});
    const double each = long_ / steps;
    for (int i = 0; i <= steps; ++i) {
      path.push_back(at);
      go = unit(go + V3{0, -1, 0} * (each / (.026 * s)));
      at = at + go * each;
      const double need = wide_at(at) + gap + .013 * s, has = dot(at - middle, out_);
      if (at.y > middle.y - .11 * s * k && has < need) at = at + out_ * (need - has);
    }
    for (int round_ = 0; round_ < steps / 2; ++round_)
      for (size_t i = 1; i + 1 < path.size(); ++i) path[i] = path[i] * .5 + (path[i - 1] + path[i + 1]) * .25;
    std::vector<std::vector<V3>> leaf;
    const V3 across = unit(cross(V3{0, 1, 0}, unit(out_ + V3{0, 0, .55})));  // turned a little to the front
    for (int i = 0; i <= steps; ++i) {
      const double t = double(i) / steps;
      const V3 run = unit(path[size_t(std::min(i + 1, steps))] - path[size_t(std::max(i - 1, 0))]), thick = unit(cross(run, across));
      const double w = .040 * s * k * (.55 + .45 * smooth(ramp(t, 0, .55))) * std::sqrt(std::max(.02, 1 - std::pow(ramp(t, .62, 1.0), 2.4))), b = .011 * s * k * (1 - .5 * ramp(t, .85, 1));
      leaf.emplace_back();
      for (int c = 0; c < ring; ++c) {
        const double a = c * kTurn / ring;
        leaf.back().push_back(path[size_t(i)] + across * (w * std::cos(a)) + thick * (b * corner(std::sin(a), .8)));
      }
    }
    loft(out, leaf, [&](V3 p, size_t, size_t) { return wool * (.92 * (1 + .3 * cloud(p * (60 / s)))); }, [&](Point& p) {
      const double low = smooth(ramp(nape + .06 * s - p.p.y, 0, .16 * s));  // rests on the shoulders, as long hair does
      p.joint = {head, neck, chest, 0}, p.weight = {float(1 - low), float(low * (1 - low)), float(low * low), 0};
    }, knit);
  }
}

void add_pack(Painter& out, const Design& d, const Human& h, const Shell& all, int level) {
  const double big = d.get("pack");
  if (big <= 0) return;
  const double s = h.scale;
  const Colour cloth = colour_of(d.color("pack")), trim = colour_of(d.color("pack_trim"));
  const Material canvas{.82f, 0, .15f, .2f};
  const uint8_t chest = uint8_t(h.rig.find("chest"));
  const auto to_chest = [&](Point& p) { p.joint = {chest, 0, 0, 0}, p.weight = {1, 0, 0, 0}; };

  // Heights on this body for heights on the standard one, and where its back is.
  std::vector<const Point*> trunk;
  for (const Point& p : h.points[size_t(std::min(level, 1))])
    if (p.arm < .1 && p.leg < .05 && p.rest.y > .9 && p.rest.y < 1.47 && std::fabs(p.rest.x) < .1 && p.n.z < -.2) trunk.push_back(&p);
  if (trunk.empty()) return;
  const auto of_back = [&](double y, auto what) {
    double sum = 0, all_ = 1e-12;
    for (const Point* p : trunk) {
      const double w = std::exp(-(p->rest.y - y) * (p->rest.y - y) / (2 * .018 * .018));
      sum += what(*p) * w, all_ += w;
    }
    return sum / all_;
  };
  const double top = 1.425, low = top - (.30 + .20 * big);
  const auto y_of = [&](double t) { return of_back(low + (top - low) * t, [](const Point& p) { return p.p.y; }); };
  // A pack is stiff: its back is straight and rests on what stands out farthest.
  const double y0 = y_of(0), y1 = y_of(1), z0 = of_back(low + .06, [](const Point& p) { return p.outer.z; }), z1 = of_back(top - .08, [](const Point& p) { return p.outer.z; });
  double off = 0;
  const auto back_at = [&](double y) { return z0 + (z1 - z0) * clamp((y - y0) / (y1 - y0), -.2, 1.3); };
  for (const Point* p : trunk)
    if (p->p.y > y0 && p->p.y < y1) off = std::max(off, back_at(p->p.y) - p->outer.z);
  const double tall = y1 - y0, wide = (.105 + .045 * big) * s, deep = (.09 + .10 * big) * s;
  const int around = level == 0 ? 36 : level == 1 ? 20 : 10;
  // One stuffed bag: `x, y, z` its middle at the back panel, sizes, and how square it is.
  const auto bag = [&](double x, double from, double to, auto half, auto thick, double z, Colour c, double square, double slump, int rows_) {
    std::vector<std::vector<V3>> rows;
    const int R = level == 0 ? rows_ : level == 1 ? std::max(5, rows_ / 2) : 4;
    for (int r = 0; r <= R; ++r) {
      // Rows close up towards both ends, where the stuffing rounds it off.
      const double t = .5 - .5 * std::cos(r * kTurn / 2 / R), end = std::pow(std::max(1e-3, 1 - std::pow(std::fabs(2 * t - 1), 5)), .5);
      const double y = from + (to - from) * t, w = half(t) * (.72 + .28 * end), b = thick(t) * (.62 + .38 * end);
      rows.emplace_back();
      for (int k = 0; k < around; ++k) {
        const double a = k * kTurn / around, cx = corner(std::cos(a), square), cz = corner(std::sin(a), square);
        V3 p{x + w * cx, y, back_at(y) - off + z - b * (.5 + .5 * cz)};
        const V3 q = p * (1 / s);
        const double crease = (noise3({q.x * 16, q.y * 26, q.z * 16}) - .5) * .7 + (noise3({q.x * 40, q.y * 52, q.z * 40}) - .5) * .3;
        const double free = ramp(.5 + .5 * cz, .05, .35);  // flat against the back
        p = p + V3{cx * .5, 0, -cz} * (crease * slump * s * free);
        p.y -= slump * s * .8 * free * (.5 + .5 * cz) * t;
        rows.back().push_back(p);
      }
    }
    loft(out, rows, [&](V3 p, size_t, size_t) { return c * (1 + .35 * cloud(p * (34 / s))); }, to_chest, canvas);
  };
  const auto flat = [](double v) { return [v](double) { return v; }; };
  bag(0, y0, y0 + tall * .97, [&](double t) { return wide * (.93 + .10 * std::sin(t * 3.1)); }, [&](double t) { return deep * (.98 - .22 * t * t); }, 0, cloth, .5, .013, 22);
  // The lid laps over the top, and what is under it pushes it up.
  bag(0, y0 + tall * .90, y0 + tall * 1.10, flat(wide * 1.05), [&](double t) { return deep * (.96 - .25 * t); }, .003 * s, cloth * .82, .55, .010, 12);
  bag(0, y0 + tall * .08, y0 + tall * .50, flat(wide * .74), flat(.062 * s), -deep * .90, trim, .55, .010, 14);
  bag(0, y0 + tall * .56, y0 + tall * .84, flat(wide * .66), flat(.036 * s), -deep * .84, cloth * 1.25, .55, .008, 10);
  for (int side : {-1, 1}) bag(side * wide * .99, y0 + tall * .06, y0 + tall * .54, flat(.030 * s), flat(deep * .62), -deep * .16, side < 0 ? trim * .9 : cloth * 1.3, .7, .008, 12);
  if (level > 1) return;

  // Straps: along a line over the shoulder, down the chest and back under the
  // arm, laid out on the standard body and drawn onto the skin.
  static const V3 line[] = {{.088, 1.375, -.095}, {.092, 1.43, -.055}, {.094, 1.455, -.005}, {.098, 1.425, .055}, {.108, 1.33, .10}, {.122, 1.23, .11}, {.142, 1.15, .07}, {.150, 1.10, .01}, {.135, 1.07, -.06}};
  std::vector<V3> marks;
  for (size_t i = 0; i + 1 < std::size(line); ++i)
    for (int k = 0; k < 8; ++k) {
      const V3 at = line[i] + (line[i + 1] - line[i]) * (k / 8.0);
      const Point* best = nullptr;
      double far = 1e9;
      for (const Point& p : h.points[0]) {
        const V3 o = p.rest - at;
        if (p.arm < .6 && dot(o, o) < far) far = dot(o, o), best = &p;
      }
      if (best) marks.push_back(at + best->n * dot(best->rest - at, best->n));  // onto the skin, not along it
    }
  for (size_t round = 0; round < 3; ++round)
    for (size_t i = 1; i + 1 < marks.size(); ++i) marks[i] = marks[i] * .5 + (marks[i - 1] + marks[i + 1]) * .25;
  const auto near = [&](const Point& p) {
    const V3 at{std::fabs(p.rest.x), p.rest.y, p.rest.z};
    double best = 1e9;
    for (size_t i = 0; i + 1 < marks.size(); ++i) {
      const V3 e = marks[i + 1] - marks[i], o = at - marks[i];
      const V3 q = o - e * clamp(dot(o, e) / std::max(1e-12, dot(e, e)), 0, 1);
      best = std::min(best, dot(q, q));
    }
    return .021 - std::sqrt(best);
  };
  Shell zone = cut(all, [](const Point& p) { return std::min({double(.62 - p.arm), p.rest.y - 1.0, 1.50 - p.rest.y}); });
  refine(zone, .009 * s, [&](const Point& p) { return near(p) > -.03; });
  const Shell strap = cut(zone, near);
  const auto over = [&](const Point& p) { return p.outer + p.n * (.0085 * s * std::pow(ramp(near(p), -.001, .006), .5) + .002 * s); };
  out.add(strap, over, [&](const Point& p, const V3&) { return cloth * ((near(p) < .0045 ? .6 : 1.1) * (1 + .3 * cloud(p.rest * 40))); }, canvas, true);
  out.hem(strap, over, [&](const Point& p) { return p.outer - p.n * (.001 * s); }, cloth * .5, canvas);
}

}  // namespace tessera::body
