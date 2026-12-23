#include "solid_parts.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::craft {
namespace {

struct Point {
  V3 at, normal;
};
using Polygon = std::vector<Point>;  // convex and flat

struct Box {
  V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
  void add(V3 p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  bool meets(const Box& b) const { return lo.x <= b.hi.x && b.lo.x <= hi.x && lo.y <= b.hi.y && b.lo.y <= hi.y && lo.z <= b.hi.z && b.lo.z <= hi.z; }
};

struct Triangle {
  V3 p[3], normal;
  Box box;
};

struct Body {
  std::vector<Triangle> tris;
  Box box;
  // Counts the walls that a slanting ray goes through.
  bool holds(V3 at) const {
    if (at.x < box.lo.x || at.x > box.hi.x || at.y < box.lo.y || at.y > box.hi.y || at.z < box.lo.z || at.z > box.hi.z) return false;
    const V3 way = unit({.5377, .7129, .4501});
    bool in = false;
    for (const Triangle& t : tris) {
      const V3 a = t.p[1] - t.p[0], b = t.p[2] - t.p[0], h = cross(way, b);
      const double det = dot(a, h);
      if (std::fabs(det) < 1e-14) continue;
      const V3 s = at - t.p[0], q = cross(s, a);
      const double u = dot(s, h) / det, v = dot(way, q) / det;
      if (u >= 0 && v >= 0 && u + v <= 1 && dot(b, q) / det > 0) in = !in;
    }
    return in;
  }
};

constexpr double kOn = 1e-8;  // metres from a plane that count as on it

// Where a flat convex outline crosses a plane, as a stretch along `along`.
template <class Get>
bool crossing(int n, Get at, V3 on, V3 normal, V3 along, double& from, double& to) {
  from = 1e18, to = -1e18;
  bool above = false, below = false;
  for (int i = 0; i < n; ++i) {
    const V3 p = at(i), q = at((i + 1) % n);
    const double a = dot(p - on, normal), b = dot(q - on, normal);
    above |= a > kOn, below |= a < -kOn;
    if ((a > 0) == (b > 0)) continue;
    const double s = dot(p + (q - p) * (a / (a - b)), along);
    from = std::min(from, s), to = std::max(to, s);
  }
  return above && below;
}

bool cuts(const Triangle& t, const Polygon& piece, V3 normal) {
  const V3 along = cross(normal, t.normal);
  if (len(along) < 1e-9) return false;
  double a, b, c, d;
  return crossing(int(piece.size()), [&](int i) { return piece[size_t(i)].at; }, t.p[0], t.normal, along, a, b) &&
         crossing(3, [&](int i) { return t.p[i]; }, piece[0].at, normal, along, c, d) && std::min(b, d) - std::max(a, c) > 1e-9;
}

void split(const Polygon& piece, V3 on, V3 normal, Polygon& front, Polygon& back) {
  for (size_t i = 0; i < piece.size(); ++i) {
    const Point &p = piece[i], &q = piece[(i + 1) % piece.size()];
    const double a = dot(p.at - on, normal), b = dot(q.at - on, normal);
    if (a >= -kOn) front.push_back(p);
    if (a <= kOn) back.push_back(p);
    if ((a > kOn && b < -kOn) || (a < -kOn && b > kOn)) {
      const double t = a / (a - b);
      const Point m{p.at + (q.at - p.at) * t, unit(p.normal + (q.normal - p.normal) * t)};
      front.push_back(m), back.push_back(m);
    }
  }
}

// What of a piece lies outside a body. One that is not cut stays whole.
void outside(const Polygon& whole, V3 normal, const Body& body, std::vector<Polygon>& out) {
  Box box;
  for (const Point& p : whole) box.add(p.at);
  std::vector<Polygon> pieces{whole};
  if (box.meets(body.box))
    for (const Triangle& t : body.tris) {
      if (!box.meets(t.box)) continue;
      std::vector<Polygon> next;
      for (Polygon& p : pieces) {
        if (!cuts(t, p, normal)) {
          next.push_back(std::move(p));
          continue;
        }
        Polygon front, back;
        split(p, t.p[0], t.normal, front, back);
        if (front.size() > 2) next.push_back(std::move(front));
        if (back.size() > 2) next.push_back(std::move(back));
      }
      pieces = std::move(next);
    }
  std::vector<Polygon> left;
  for (Polygon& p : pieces) {
    V3 mid;
    for (const Point& q : p) mid = mid + q.at;
    if (!body.holds(mid * (1.0 / double(p.size())))) left.push_back(std::move(p));
  }
  if (left.size() == pieces.size()) out.push_back(whole);
  else out.insert(out.end(), left.begin(), left.end());
}

}  // namespace

void Loft::add(Ring r, int region) {
  if (!rings.empty()) regions.push_back(region);
  rings.push_back(std::move(r));
}

void Loft::add(const std::vector<Ring>& list, int region) {
  for (const Ring& r : list) add(r, region);
}

Part Loft::part() const {
  Part out;
  const uint32_t n = uint32_t(rings[0].size()), last = uint32_t(rings.size() - 1) * n;
  for (const Ring& r : rings) out.shape.verts.insert(out.shape.verts.end(), r.begin(), r.end());
  auto put = [&](uint32_t a, uint32_t b, uint32_t c, int region) {
    out.shape.tris.insert(out.shape.tris.end(), {a, b, c});
    out.regions.push_back(region);
  };
  for (uint32_t k = 0; k + 1 < rings.size(); ++k)
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t a = k * n + i, b = k * n + (i + 1) % n;
      put(a, b, a + n, regions[k]), put(b, b + n, a + n, regions[k]);
    }
  for (uint32_t i = 1; i + 1 < n; ++i) put(0, i + 1, i, regions.front()), put(last, last + i, last + i + 1, regions.back());
  double volume = 0;
  auto& t = out.shape.tris;
  for (size_t i = 0; i < t.size(); i += 3) volume += dot(out.shape.verts[t[i]], cross(out.shape.verts[t[i + 1]], out.shape.verts[t[i + 2]]));
  if (volume < 0)
    for (size_t i = 0; i < t.size(); i += 3) std::swap(t[i], t[i + 1]);
  return out;
}

std::vector<Ring> eased(const std::vector<Ring>& rings, int steps) {
  std::vector<Ring> out;
  for (size_t k = 0; k + 1 < rings.size(); ++k)
    for (int s = 0; s < steps; ++s) {
      const double t = double(s) / steps, t2 = t * t, t3 = t2 * t;
      const Ring &a = rings[k ? k - 1 : 0], &b = rings[k], &c = rings[k + 1], &d = rings[std::min(rings.size() - 1, k + 2)];
      Ring r(b.size());
      for (size_t i = 0; i < b.size(); ++i)
        r[i] = b[i] * (2 * t3 - 3 * t2 + 1) + (c[i] - a[i]) * (.3 * (t3 - 2 * t2 + t)) + c[i] * (3 * t2 - 2 * t3) + (d[i] - b[i]) * (.3 * (t3 - t2));
      out.push_back(std::move(r));
    }
  out.push_back(rings.back());
  return out;
}

std::vector<Corner> joined(const std::vector<Part>& parts, double crease) {
  std::vector<Body> bodies(parts.size());
  for (size_t k = 0; k < parts.size(); ++k) {
    const Surface& s = parts[k].shape;
    for (size_t i = 0; i < s.tris.size(); i += 3) {
      Triangle t;
      for (int j = 0; j < 3; ++j) t.p[j] = s.verts[s.tris[i + size_t(j)]], t.box.add(t.p[j]), bodies[k].box.add(t.p[j]);
      const V3 across = cross(t.p[1] - t.p[0], t.p[2] - t.p[0]);
      if (len(across) < 1e-14) continue;
      t.normal = unit(across);
      bodies[k].tris.push_back(t);
    }
  }
  std::vector<Corner> out;
  for (size_t k = 0; k < parts.size(); ++k) {
    const Shaded look = shade(parts[k].shape, crease);
    for (size_t i = 0; i < look.tris.size(); i += 3) {
      Polygon whole;
      for (size_t j = 0; j < 3; ++j) {
        const uint32_t v = look.tris[i + j];
        whole.push_back({parts[k].shape.verts[look.source[v]], look.normals[v]});
      }
      const V3 across = cross(whole[1].at - whole[0].at, whole[2].at - whole[0].at);
      if (len(across) < 1e-12) continue;
      const V3 normal = unit(across);
      std::vector<Polygon> pieces{whole};
      for (size_t other = 0; other < parts.size() && !pieces.empty(); ++other) {
        if (other == k) continue;
        std::vector<Polygon> next;
        for (const Polygon& p : pieces) outside(p, normal, bodies[other], next);
        pieces = std::move(next);
      }
      for (const Polygon& p : pieces)
        for (size_t j = 1; j + 1 < p.size(); ++j) {
          if (len(cross(p[j].at - p[0].at, p[j + 1].at - p[0].at)) < 1e-10) continue;
          for (size_t c : {size_t(0), j, j + 1}) out.push_back({p[c].at, p[c].normal, parts[k].regions[i / 3]});
        }
    }
  }
  return out;
}

}  // namespace tessera::craft
