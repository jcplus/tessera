// Simplification of surfaces by collapsing edges, cheapest first. The
// cost of a collapse is the squared distance of the new point to the planes
// of all faces merged into it, weighted by their areas.
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <queue>

#include "tessera/kernel/shape.hpp"

namespace tessera {
namespace {

// Sum of squared distances to planes, as a symmetric 4x4 matrix.
struct Quadric {
  std::array<double, 10> q{};
  void plane(V3 n, double d, double w) {
    const double v[4] = {n.x, n.y, n.z, d};
    for (int i = 0, k = 0; i < 4; ++i)
      for (int j = i; j < 4; ++j) q[size_t(k++)] += v[i] * v[j] * w;
  }
  void add(const Quadric& o) {
    for (size_t k = 0; k < q.size(); ++k) q[k] += o.q[k];
  }
  double at(V3 p) const {
    const double v[4] = {p.x, p.y, p.z, 1};
    double sum = 0;
    for (int i = 0, k = 0; i < 4; ++i)
      for (int j = i; j < 4; ++j) sum += (i == j ? 1 : 2) * q[size_t(k++)] * v[i] * v[j];
    return sum;
  }
};

struct Collapse {
  double cost;
  uint32_t a, b;
  int age;  // of both ends together when the cost was found
  V3 to;
  bool operator>(const Collapse& o) const { return cost != o.cost ? cost > o.cost : a != o.a ? a > o.a : b > o.b; }
};

}  // namespace

void reduce(Surface& s, size_t triangles, std::vector<uint8_t>* border) {
  using Face = std::array<uint32_t, 3>;
  std::vector<Face> faces(s.tris.size() / 3);
  for (size_t f = 0; f < faces.size(); ++f) faces[f] = {s.tris[f * 3], s.tris[f * 3 + 1], s.tris[f * 3 + 2]};
  if (faces.size() <= triangles) return;
  std::vector<V3>& p = s.verts;
  std::vector<std::vector<uint32_t>> around(p.size());
  std::vector<Quadric> error(p.size());
  std::vector<int> age(p.size(), 0);
  std::vector<uint8_t> gone(faces.size(), 0);
  auto held = [&](uint32_t v) { return border ? (*border)[v] : uint8_t(kInside); };
  auto normal = [&](const Face& f) { return cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]); };
  for (uint32_t f = 0; f < faces.size(); ++f) {
    V3 n = normal(faces[f]);
    const double area = len(n);
    for (uint32_t v : faces[f]) {
      around[v].push_back(f);
      if (area > 0) error[v].plane(n * (1 / area), -dot(n, p[faces[f][0]]) / area, area);
    }
  }
  std::priority_queue<Collapse, std::vector<Collapse>, std::greater<>> queue;
  auto offer = [&](uint32_t a, uint32_t b) {
    if (a > b) std::swap(a, b);
    Quadric q = error[a];
    q.add(error[b]);
    Collapse best{1e300, a, b, age[a] + age[b], p[a]};
    const int ha = held(a), hb = held(b);
    const V3 ends[3] = {p[a], p[b], (p[a] + p[b]) * .5};
    for (int e = ha || hb ? (hb > ha) : 0; e < (ha || hb ? (hb > ha) + 1 : 3); ++e) {
      const V3 to = ends[e];
      // Short edges first where the surface is flat.
      const V3 along = p[a] - p[b];
      double cost = std::max(0.0, q.at(to)) + 1e-9 * dot(along, along);
      if (ha && hb) cost = len(along) - 1e6;  // points along the border go before all else
      if (cost < best.cost) best.cost = cost, best.to = to;
    }
    queue.push(best);
  };
  auto neighbours = [&](uint32_t v) {
    std::vector<uint32_t> out;
    for (uint32_t f : around[v])
      for (uint32_t u : faces[f])
        if (u != v) out.push_back(u);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  };
  for (const Face& f : faces)
    for (int i = 0; i < 3; ++i)
      if (f[size_t(i)] < f[size_t((i + 1) % 3)]) offer(f[size_t(i)], f[size_t((i + 1) % 3)]);
  // Whether the faces around v, without those that vanish, keep their side.
  auto holds = [&](uint32_t v, uint32_t other, V3 to) {
    for (uint32_t f : around[v]) {
      const Face& t = faces[f];
      if (t[0] == other || t[1] == other || t[2] == other) continue;
      V3 c[3];
      for (size_t i = 0; i < 3; ++i) c[i] = t[i] == v ? to : p[t[i]];
      V3 was = normal(t), now = cross(c[1] - c[0], c[2] - c[0]);
      if (dot(was, now) <= .25 * len(was) * len(now) || len(now) < 1e-12) return false;
    }
    return true;
  };
  size_t left = faces.size();
  bool last = false;  // only points along the border are left to remove
  while (true) {
    if (!last && (left <= triangles || queue.empty())) {
      // Their place is given by the neighbour across the border, so those
      // that were held back by the faces around them go now.
      last = true, queue = {};
      for (uint32_t v = 0; border && v < p.size(); ++v)
        if (held(v) == kSliding && !around[v].empty())
          for (uint32_t u : neighbours(v))
            if (held(u)) offer(v, u);
    }
    if (queue.empty()) break;
    const Collapse c = queue.top();
    queue.pop();
    if (around[c.a].empty() || around[c.b].empty() || c.age != age[c.a] + age[c.b]) continue;
    // The ends of an edge share exactly two neighbours, on the border one.
    const uint8_t ha = held(c.a), hb = held(c.b);
    if (ha == kPinned && hb == kPinned) continue;
    std::vector<uint32_t> na = neighbours(c.a), nb = neighbours(c.b), both;
    std::set_intersection(na.begin(), na.end(), nb.begin(), nb.end(), std::back_inserter(both));
    if (both.size() != (ha && hb ? 1u : 2u) || left <= 4 || (!last && (!holds(c.a, c.b, c.to) || !holds(c.b, c.a, c.to)))) continue;
    p[c.a] = c.to;
    if (border) (*border)[c.a] = std::max(ha, hb);
    error[c.a].add(error[c.b]);
    for (uint32_t f : around[c.b]) {
      Face& t = faces[f];
      if (t[0] == c.a || t[1] == c.a || t[2] == c.a) {
        gone[f] = 1, --left;
        for (uint32_t v : t)
          if (v != c.b) around[v].erase(std::find(around[v].begin(), around[v].end(), f));
        continue;
      }
      for (uint32_t& v : t)
        if (v == c.b) v = c.a;
      around[c.a].push_back(f);
    }
    around[c.b].clear();
    age[c.a] += age[c.b] + 1;
    for (uint32_t v : neighbours(c.a))
      if (!last || (held(v) && held(c.a))) offer(c.a, v);
  }
  std::vector<int> id(p.size(), -1);
  Surface out;
  std::vector<uint8_t> rim;
  for (size_t f = 0; f < faces.size(); ++f) {
    if (gone[f]) continue;
    for (uint32_t v : faces[f]) {
      if (id[v] < 0) id[v] = int(out.verts.size()), out.verts.push_back(p[v]), rim.push_back(held(v));
      out.tris.push_back(uint32_t(id[v]));
    }
  }
  s = std::move(out);
  if (border) *border = std::move(rim);
}

Shaded shade(const Surface& s, double crease) {
  const size_t count = s.tris.size() / 3;
  std::vector<V3> normal(count);
  std::vector<std::vector<uint32_t>> around(s.verts.size());
  for (size_t f = 0; f < count; ++f) {
    const uint32_t* t = &s.tris[f * 3];
    normal[f] = cross(s.verts[t[1]] - s.verts[t[0]], s.verts[t[2]] - s.verts[t[0]]);
    for (int i = 0; i < 3; ++i) around[t[i]].push_back(uint32_t(f));
  }
  Shaded out;
  std::map<std::array<int, 4>, uint32_t> made;
  for (size_t f = 0; f < count; ++f)
    for (size_t i = 0; i < 3; ++i) {
      const uint32_t v = s.tris[f * 3 + i];
      V3 sum;
      for (uint32_t g : around[v])
        if (dot(normal[f], normal[g]) >= crease * len(normal[f]) * len(normal[g])) sum = sum + normal[g];
      sum = unit(sum);
      auto [it, fresh] = made.emplace(std::array<int, 4>{int(v), int(std::lround(sum.x * 500)), int(std::lround(sum.y * 500)), int(std::lround(sum.z * 500))}, uint32_t(out.source.size()));
      out.tris.push_back(it->second);
      if (fresh) out.source.push_back(v), out.normals.push_back(sum);
    }
  return out;
}

}  // namespace tessera
