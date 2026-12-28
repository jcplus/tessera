// Internal: skins of a body as shells that are cut along lines and painted, so
// that every edge of a colour is clean at any level of detail.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

#include "human.hpp"

namespace tessera::body {

inline double ramp(double x, double a, double b) { return std::clamp((x - a) / (b - a), 0.0, 1.0); }
inline double smooth(double x) { return x * x * (3 - 2 * x); }

// How far a place on the head lies above the hairline.
inline double hairline(const V3& r, double recede) {
  const double round = std::atan2(std::fabs(r.x), r.z - .012) * 57.29578;
  static const double at[] = {0, 28, 48, 62, 78, 96, 118, 150, 180}, line[] = {1.670, 1.671, 1.662, 1.632, 1.596, 1.590, 1.566, 1.545, 1.540};
  double y = line[8];
  for (int i = 1; i < 9; ++i)
    if (round < at[i]) {
      y = line[i - 1] + (line[i] - line[i - 1]) * (round - at[i - 1]) / (at[i] - at[i - 1]);
      break;
    }
  // Going bald from the brow and the crown.
  y += recede * .06 * (1 - ramp(round, 55, 85));
  double f = r.y - y;
  if (recede > 0) {
    const V3 top{0, 1.705, -.01};
    f = std::min(f, len(r - top) - .085 * recede);
  }
  return f;
}

struct Shell {
  std::vector<Point> p;
  std::vector<Tri> t;
};

void fit_scalp(Shell&, const Human&);

inline Point between_points(const Point& a, const Point& b, double t) {
  const auto mix = [&](V3 x, V3 y) { return x * (1 - t) + y * t; };
  const auto mixf = [&](float x, float y) { return float(x * (1 - t) + y * t); };
  Point o;
  o.p = mix(a.p, b.p), o.n = unit(mix(a.n, b.n)), o.rest = mix(a.rest, b.rest), o.outer = mix(a.outer, b.outer), o.inner = mix(a.inner, b.inner);
  o.arm = mixf(a.arm, b.arm), o.leg = mixf(a.leg, b.leg), o.eye = mixf(a.eye, b.eye), o.lip = mixf(a.lip, b.lip), o.ear = mixf(a.ear, b.ear);
  std::array<std::pair<float, uint8_t>, 8> w{};
  size_t n = 0;
  auto put = [&](uint8_t j, float x) {
    if (x <= 0) return;
    for (size_t i = 0; i < n; ++i)
      if (w[i].second == j) {
        w[i].first += x;
        return;
      }
    w[n++] = {x, j};
  };
  for (size_t k = 0; k < 4; ++k) put(a.joint[k], a.weight[k] * float(1 - t)), put(b.joint[k], b.weight[k] * float(t));
  std::sort(w.begin(), w.begin() + long(n), [](auto& x, auto& y) { return x.first > y.first; });
  float total = 0;
  for (size_t k = 0; k < 4; ++k) total += w[k].first;
  for (size_t k = 0; k < 4; ++k) o.joint[k] = w[k].second, o.weight[k] = w[k].first / total;
  // A place within a triangle of the skin has at most its three corners.
  size_t m = 0;
  for (const auto& [q, share] : {std::pair<const Point*, double>{&a, 1 - t}, {&b, t}})
    for (size_t k = 0; k < 3; ++k) {
      if (q->from[k] == kStill || q->share[k] * share <= 0) continue;
      size_t i = 0;
      while (i < m && o.from[i] != q->from[k]) ++i;
      if (i == 3) continue;
      if (i == m) o.from[m] = q->from[k], o.share[m++] = 0;
      o.share[i] += float(q->share[k] * share);
    }
  return o;
}

// The part of a shell where a field is above zero.
template <class F>
Shell cut(const Shell& s, F field) {
  std::vector<double> f;
  f.reserve(s.p.size());
  for (const Point& p : s.p) {
    double v = field(p);
    f.push_back(std::fabs(v) < 1e-6 ? 1e-6 : v);
  }
  Shell o;
  std::vector<uint32_t> at(s.p.size(), ~0u);
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> cuts;
  auto keep = [&](uint32_t i) {
    if (at[i] == ~0u) at[i] = uint32_t(o.p.size()), o.p.push_back(s.p[i]);
    return at[i];
  };
  auto edge = [&](uint32_t a, uint32_t b) {
    if (a > b) std::swap(a, b);
    auto [it, fresh] = cuts.try_emplace({a, b}, 0);
    if (fresh) it->second = uint32_t(o.p.size()), o.p.push_back(between_points(s.p[a], s.p[b], f[a] / (f[a] - f[b])));
    return it->second;
  };
  for (const Tri& t : s.t) {
    const int in = (f[t[0]] > 0) + (f[t[1]] > 0) + (f[t[2]] > 0);
    if (in == 0) continue;
    if (in == 3) {
      o.t.push_back({keep(t[0]), keep(t[1]), keep(t[2])});
      continue;
    }
    size_t k = 0;  // the corner that is alone
    while ((f[t[k]] > 0) != (in == 1)) ++k;
    const uint32_t a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3];
    if (in == 1) o.t.push_back({keep(a), edge(a, b), edge(a, c)});
    else {
      const uint32_t x = edge(a, b), y = edge(a, c), B = keep(b), C = keep(c);
      o.t.push_back({x, B, C}), o.t.push_back({x, C, y});
    }
  }
  return o;
}

// Splits edges longer than `step` where `in` says so, twice over at most.
template <class F>
void refine(Shell& s, double step, F in) {
  for (int round = 0; round < 3; ++round) {
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> mids;
    std::vector<uint8_t> inside;
    for (const Point& p : s.p) inside.push_back(in(p));
    auto mid = [&](uint32_t a, uint32_t b) -> uint32_t {
      if (!inside[a] || !inside[b] || len(s.p[a].p - s.p[b].p) < step) return ~0u;
      if (a > b) std::swap(a, b);
      auto [it, fresh] = mids.try_emplace({a, b}, 0);
      if (fresh) {
        Point m = between_points(s.p[a], s.p[b], .5);
        // On a curve through both ends, not on the straight line.
        const V3 d = s.p[b].p - s.p[a].p;
        m.p = m.p + (s.p[b].n * dot(d, s.p[b].n) - s.p[a].n * dot(d, s.p[a].n)) * .125;
        it->second = uint32_t(s.p.size()), s.p.push_back(m);
      }
      return it->second;
    };
    std::vector<Tri> out;
    for (const Tri& t : s.t) {
      const uint32_t m[3] = {mid(t[0], t[1]), mid(t[1], t[2]), mid(t[2], t[0])};
      const int n = (m[0] != ~0u) + (m[1] != ~0u) + (m[2] != ~0u);
      if (n == 0) out.push_back(t);
      else if (n == 3) out.push_back({t[0], m[0], m[2]}), out.push_back({m[0], t[1], m[1]}), out.push_back({m[2], m[1], t[2]}), out.push_back({m[0], m[1], m[2]});
      else if (n == 1) {
        size_t k = 0;
        while (m[k] == ~0u) ++k;
        const uint32_t a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3];
        out.push_back({a, m[k], c}), out.push_back({m[k], b, c});
      } else {
        size_t k = 0;  // the edge left whole
        while (m[k] != ~0u) ++k;
        const uint32_t a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3], x = m[(k + 1) % 3], y = m[(k + 2) % 3];
        out.push_back({a, b, x}), out.push_back({a, x, y}), out.push_back({y, x, c});
      }
    }
    const bool done = mids.empty();
    s.t = std::move(out);
    if (done) break;
  }
}

struct Colour {
  double r, g, b;
};
inline Colour colour_of(uint32_t c) {
  auto v = [&](int s) { return std::pow(((c >> s) & 255) / 255.0, 2.2); };
  return {v(16), v(8), v(0)};
}
inline Colour operator*(Colour c, double k) { return {c.r * k, c.g * k, c.b * k}; }
inline Colour mix(Colour a, Colour b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

inline double cloud(V3 p) { return noise3(p) * .6 + noise3(p * 2.3) * .4 - .5; }

struct Painter {
  Mesh m;
  std::shared_ptr<Skin> skin = std::make_shared<Skin>();
  std::vector<std::array<uint16_t, 3>> from;  // of each vertex, as in Point
  std::vector<std::array<float, 3>> share;

  uint32_t vertex(const Point& p, V3 at, V3 n, Colour c, const Material& mat) {
    from.push_back(p.from), share.push_back(p.share);
    m.positions.insert(m.positions.end(), {float(at.x), float(at.y), float(at.z)});
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    m.colors.insert(m.colors.end(), {float(c.r), float(c.g), float(c.b)});
    m.materials.insert(m.materials.end(), {mat.roughness, mat.metal, mat.sheen, mat.specular});
    for (size_t k = 0; k < 4; ++k) skin->joint_ids.push_back(p.joint[k]), skin->weights.push_back(p.weight[k]);
    return uint32_t(m.positions.size() / 3 - 1);
  }
  // `where` places a point; normals follow the shell so placed.
  template <class W, class C>
  void add(const Shell& s, W where, C colour, const Material& mat, bool own_normals) {
    std::vector<V3> at, n(s.p.size());
    for (const Point& p : s.p) at.push_back(where(p));
    if (own_normals) {
      for (const Tri& t : s.t) {
        const V3 c = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
        for (uint32_t i : t) n[i] = n[i] + c;
      }
      for (V3& v : n) v = unit(v);
    } else
      for (size_t i = 0; i < n.size(); ++i) n[i] = s.p[i].n;
    const uint32_t first = uint32_t(m.positions.size() / 3);
    for (size_t i = 0; i < s.p.size(); ++i) vertex(s.p[i], at[i], n[i], colour(s.p[i], n[i]), mat);
    for (const Tri& t : s.t) m.indices.insert(m.indices.end(), {first + t[0], first + t[1], first + t[2]});
  }
  // The turned-in edge of a garment: from its rim to the skin.
  template <class W, class T>
  void hem(const Shell& s, W where, T to, Colour c, const Material& mat) {
    std::map<std::pair<uint32_t, uint32_t>, int> seen;
    for (const Tri& t : s.t)
      for (size_t k = 0; k < 3; ++k) ++seen[{std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])}];
    for (const Tri& t : s.t)
      for (size_t k = 0; k < 3; ++k) {
        const uint32_t a = t[k], b = t[(k + 1) % 3];
        if (seen[{std::min(a, b), std::max(a, b)}] != 1) continue;
        const Point &A = s.p[a], &B = s.p[b];
        const V3 a0 = where(A), b0 = where(B), a1 = to(A), b1 = to(B);
        if (len(a1 - a0) + len(b1 - b0) < 1e-9) continue;  // both sides meet: no edge shows
        const V3 n = unit(cross(a1 - a0, b0 - a0));
        const uint32_t i = vertex(A, a0, n, c, mat), j = vertex(B, b0, n, c, mat), k2 = vertex(B, b1, n, c, mat), l = vertex(A, a1, n, c, mat);
        m.indices.insert(m.indices.end(), {i, l, k2, i, k2, j});
      }
  }
};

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

// A cap that covers the hair, which stands off the head by `hair_lift` metres
// under it and is painted from vertex `hair_from` on, and a rucksack with its straps. Nothing where the design has none.
void add_hat(Painter& out, const Design& d, const Human& h, double hair_lift, size_t hair_from, int level);
void add_pack(Painter& out, const Design& d, const Human& h, const Shell& all, int level);

// What gives clothes a past, on a body whose close clothes are cut already.
struct Mending {
  double patches = 0, soiled = 0;  // 0..1
  // How dirt lies on cloth and leather there: more of it low down, on elbows and knees.
  Colour soil(const Point& p, Colour c) const;
  // Pieces of other stuff sewn over a garment where it wears through, with their stitches. `cloth`: 0 what is worn above, 1 on the legs.
  void sew(Painter& out, const Shell& garment, const std::function<V3(const Point&)>& where, Colour near, int cloth, double s, const Material& mat, int level) const;
};
// Boots or shoes from the part of the skin that is in them, `where` it stands
// off the foot: cap, counter, tongue, laces through eyelets, welt, sole and heel.
void add_shoes(Painter& out, const Human& h, const Shell& feet, const std::function<V3(const Point&)>& where, Colour leather, double shaft, const Mending& mend, int level);

// Adds the teeth of someone of that age and their gums.
void grow_teeth(Painter& out, const Human& h, double age, int level);

}  // namespace tessera::body
