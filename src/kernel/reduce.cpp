// Simplification of closed surfaces by collapsing edges, cheapest first. The
// cost of a collapse is the squared distance of the new point to the planes
// of all faces merged into it, weighted by their areas.
#include <algorithm>
#include <array>
#include <functional>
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

void reduce(Surface& s, size_t triangles) {
  using Face = std::array<uint32_t, 3>;
  std::vector<Face> faces(s.tris.size() / 3);
  for (size_t f = 0; f < faces.size(); ++f) faces[f] = {s.tris[f * 3], s.tris[f * 3 + 1], s.tris[f * 3 + 2]};
  if (faces.size() <= triangles) return;
  std::vector<V3>& p = s.verts;
  std::vector<std::vector<uint32_t>> around(p.size());
  std::vector<Quadric> error(p.size());
  std::vector<int> age(p.size(), 0);
  std::vector<uint8_t> gone(faces.size(), 0);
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
    for (V3 to : {p[a], p[b], (p[a] + p[b]) * .5}) {
      // Short edges first where the surface is flat.
      const V3 along = p[a] - p[b];
      double cost = std::max(0.0, q.at(to)) + 1e-9 * dot(along, along);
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
  while (left > triangles && !queue.empty()) {
    const Collapse c = queue.top();
    queue.pop();
    if (around[c.a].empty() || around[c.b].empty() || c.age != age[c.a] + age[c.b]) continue;
    // The ends of an edge of a closed surface share exactly two neighbours.
    std::vector<uint32_t> na = neighbours(c.a), nb = neighbours(c.b), both;
    std::set_intersection(na.begin(), na.end(), nb.begin(), nb.end(), std::back_inserter(both));
    if (both.size() != 2 || left <= 4 || !holds(c.a, c.b, c.to) || !holds(c.b, c.a, c.to)) continue;
    p[c.a] = c.to;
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
    for (uint32_t v : neighbours(c.a)) offer(c.a, v);
  }
  std::vector<int> id(p.size(), -1);
  Surface out;
  for (size_t f = 0; f < faces.size(); ++f) {
    if (gone[f]) continue;
    for (uint32_t v : faces[f]) {
      if (id[v] < 0) id[v] = int(out.verts.size()), out.verts.push_back(p[v]);
      out.tris.push_back(uint32_t(id[v]));
    }
  }
  s = std::move(out);
}

}  // namespace tessera
