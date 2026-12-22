#include <array>
#include <map>

#include "surf.hpp"

namespace tessera::hydro {
namespace {

// The arrays of a mesh that go with its vertices, made to grow and shrink alike.
struct Lists {
  std::vector<std::pair<std::vector<float>*, size_t>> all;
  explicit Lists(Mesh& m) {
    for (auto [list, wide] : {std::pair{&m.positions, 3}, {&m.normals, 3}, {&m.colors, 3}, {&m.film, 1}})
      if (!list->empty()) all.push_back({list, size_t(wide)});
  }
  uint32_t between(uint32_t a, uint32_t b, double t) {
    uint32_t at = 0;
    for (auto [list, wide] : all) {
      at = uint32_t(list->size() / wide);
      for (size_t c = 0; c < wide; ++c) {
        const double p = (*list)[a * wide + c], q = (*list)[b * wide + c];
        list->push_back(float(p + (q - p) * t));
      }
    }
    return at;
  }
};

}  // namespace

void part(Mesh& m, const std::vector<Solid>& bodies) {
  Lists lists(m);
  auto at = [&](uint32_t i) { return V3{m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; };
  bool changed = false;
  // Most of it lies clear of them all and stays as it is.
  std::vector<uint32_t> clear;
  {
    std::vector<uint32_t> near;
    std::vector<std::pair<V3, V3>> about;
    for (const Solid& s : bodies) about.push_back({s.least(), s.most()});
    clear.reserve(m.indices.size());
    for (size_t t = 0; t < m.indices.size(); t += 3) {
      const uint32_t* tri = &m.indices[t];
      const float *a = &m.positions[tri[0] * 3], *b = &m.positions[tri[1] * 3], *c = &m.positions[tri[2] * 3];
      const bool by = std::any_of(about.begin(), about.end(), [&](const auto& box) {
        return std::min({a[0], b[0], c[0]}) < box.second.x && std::max({a[0], b[0], c[0]}) > box.first.x && std::min({a[2], b[2], c[2]}) < box.second.z && std::max({a[2], b[2], c[2]}) > box.first.z;
      });
      auto& to = by ? near : clear;
      to.insert(to.end(), tri, tri + 3);
    }
    m.indices = std::move(near);
  }
  for (const Solid& s : bodies) {
    const V3 lo = s.least(), hi = s.most();
    std::vector<Side> sides;
    std::vector<uint32_t> kept;
    kept.reserve(m.indices.size());
    std::map<std::array<uint32_t, 3>, uint32_t> made;  // side and the ends of an edge -> the point where they meet
    for (size_t t = 0; t < m.indices.size(); t += 3) {
      const uint32_t* tri = &m.indices[t];
      const V3 a = at(tri[0]), b = at(tri[1]), c = at(tri[2]);
      auto apart = [](double p, double q, double r, double least, double most) { return std::max({p, q, r}) <= least || std::min({p, q, r}) >= most; };
      if (apart(a.x, b.x, c.x, lo.x, hi.x) || apart(a.z, b.z, c.z, lo.z, hi.z) || apart(a.y, b.y, c.y, lo.y, hi.y)) {
        kept.insert(kept.end(), tri, tri + 3);
        continue;
      }
      if (sides.empty()) sides = planes(s);
      // Side after side takes away what lies beyond it; what is left is within.
      std::vector<uint32_t> within(tri, tri + 3), next, beyond;
      std::vector<std::vector<uint32_t>> out;
      for (uint32_t k = 0; k < sides.size() && within.size() > 2; ++k) {
        next.clear(), beyond.clear();
        auto over = [&](uint32_t i) {
          const double v = dot(sides[k].n, at(i)) - sides[k].d;
          return std::fabs(v) < 1e-5 ? 0 : v;
        };
        for (size_t i = 0; i < within.size(); ++i) {
          const uint32_t p = within[i], q = within[(i + 1) % within.size()];
          const double u = over(p), v = over(q);
          if (u <= 0) next.push_back(p);
          if (u >= 0) beyond.push_back(p);
          if (u * v >= 0) continue;
          const uint32_t first = std::min(p, q), last = std::max(p, q);
          auto [it, fresh] = made.try_emplace({k, first, last}, 0);
          if (fresh) it->second = lists.between(first, last, first == p ? u / (u - v) : v / (v - u));
          next.push_back(it->second), beyond.push_back(it->second);
        }
        bool real = false;
        for (uint32_t i : beyond) real |= over(i) > 0;
        if (real && beyond.size() > 2) out.push_back(beyond);
        real = false;
        for (uint32_t i : next) real |= over(i) < 0;
        if (real) within = next;
        else within.clear();
      }
      if (within.size() < 3) {  // it only passes close by
        kept.insert(kept.end(), {m.indices[t], m.indices[t + 1], m.indices[t + 2]});
        continue;
      }
      changed = true;
      for (const auto& p : out)
        for (size_t i = 1; i + 1 < p.size(); ++i) kept.insert(kept.end(), {p[0], p[i], p[i + 1]});
    }
    m.indices = std::move(kept);
  }
  m.indices.insert(m.indices.end(), clear.begin(), clear.end());
  if (!changed) return;
  if (!m.ids.empty()) m.ids.resize(m.positions.size() / 3, kNewVertex);
  std::vector<uint32_t> place(m.positions.size() / 3, 0);
  for (uint32_t i : m.indices) place[i] = 1;
  uint32_t count = 0;
  for (size_t i = 0; i < place.size(); ++i) {
    if (!place[i]) continue;
    for (auto [list, wide] : lists.all) std::copy_n(list->begin() + long(i * wide), wide, list->begin() + long(count * wide));
    if (!m.ids.empty()) m.ids[count] = m.ids[i];
    place[i] = count++;
  }
  for (auto [list, wide] : lists.all) list->resize(count * wide);
  if (!m.ids.empty()) m.ids.resize(count);
  for (uint32_t& i : m.indices) i = place[i];
}

}  // namespace tessera::hydro
