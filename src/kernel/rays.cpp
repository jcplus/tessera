#include "tessera/kernel/rays.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tessera {
namespace {
constexpr double kNone = std::numeric_limits<double>::infinity();
}  // namespace

void Bounds::add(V3 p) {
  lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
  hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}

Ray::Ray(V3 origin, V3 direction) : from(origin), way(unit(direction)) {
  auto over = [](double v) { return 1 / (std::fabs(v) > 1e-15 ? v : 1e-15); };
  inverse_ = {over(way.x), over(way.y), over(way.z)};
}

double Ray::enters(const Bounds& b) const {
  const double x0 = (b.lo.x - from.x) * inverse_.x, x1 = (b.hi.x - from.x) * inverse_.x;
  const double y0 = (b.lo.y - from.y) * inverse_.y, y1 = (b.hi.y - from.y) * inverse_.y;
  const double z0 = (b.lo.z - from.z) * inverse_.z, z1 = (b.hi.z - from.z) * inverse_.z;
  const double in = std::max({std::min(x0, x1), std::min(y0, y1), std::min(z0, z1), 0.}), out = std::min({std::max(x0, x1), std::max(y0, y1), std::max(z0, z1)});
  return in <= out + 1e-9 * (1 + std::fabs(out)) ? in : kNone;
}

double Ray::triangle(V3 a, V3 b, V3 c) const {
  const V3 u = b - a, v = c - a, p = cross(way, v);
  const double det = dot(u, p);
  if (std::fabs(det) < 1e-14) return kNone;
  const V3 s = from - a, q = cross(s, u);
  const double e = dot(s, p) / det, f = dot(way, q) / det, t = dot(v, q) / det;
  return e >= -1e-9 && f >= -1e-9 && e + f <= 1 + 1e-9 && t >= 0 ? t : kNone;
}

// ------------------------------------------------------------------- sheet

void Sheet::build() {
  levels_.clear();
  least_x_ = most_x_ = least_z_ = most_z_ = 0;
  if (nx < 2 || nz < 2) return;
  for (size_t k = 0; k < aside.size(); k += 2) {
    least_x_ = std::min(least_x_, aside[k]), most_x_ = std::max(most_x_, aside[k]);
    least_z_ = std::min(least_z_, aside[k + 1]), most_z_ = std::max(most_z_, aside[k + 1]);
  }
  Level low;
  low.w = (nx + kBlock - 2) / kBlock, low.h = (nz + kBlock - 2) / kBlock;
  low.box.resize(size_t(low.w) * low.h);
  for (int j = 0; j < nz; ++j)
    for (int i = 0; i < nx; ++i) {
      const V3 p = point(i, j);
      const int a = std::min(i / kBlock, low.w - 1), b = std::min(j / kBlock, low.h - 1);
      // Points on the line between two blocks belong to both.
      const int a0 = i % kBlock || !i ? a : i / kBlock - 1, b0 = j % kBlock || !j ? b : j / kBlock - 1;
      for (int v = b0; v <= b; ++v)
        for (int u = a0; u <= a; ++u) low.box[size_t(v) * low.w + u].add(p);
    }
  levels_.push_back(std::move(low));
  while (levels_.back().w > 1 || levels_.back().h > 1) {
    const Level& from = levels_.back();
    Level next;
    next.w = (from.w + 1) / 2, next.h = (from.h + 1) / 2;
    next.box.resize(size_t(next.w) * next.h);
    for (int j = 0; j < from.h; ++j)
      for (int i = 0; i < from.w; ++i) next.box[size_t(j / 2) * next.w + i / 2].add(from.box[size_t(j) * from.w + i]);
    levels_.push_back(std::move(next));
  }
}

void Sheet::search(const Ray& r, int level, int i, int j, double& best, V3* normal) const {
  if (!level) {
    for (int z = j * kBlock; z < std::min(nz - 1, (j + 1) * kBlock); ++z)
      for (int x = i * kBlock; x < std::min(nx - 1, (i + 1) * kBlock); ++x)
        cell(x, z, [&](V3 a, V3 b, V3 c) {
          const double t = r.triangle(a, b, c);
          if (!(t < best)) return;
          best = t;
          if (normal) *normal = unit(cross(b - a, c - a));
        });
    return;
  }
  const Level& below = levels_[size_t(level) - 1];
  struct {
    double t;
    int i, j;
  } next[4];
  int count = 0;
  for (int v = j * 2; v < std::min(below.h, j * 2 + 2); ++v)
    for (int u = i * 2; u < std::min(below.w, i * 2 + 2); ++u)
      if (const double t = r.enters(below.box[size_t(v) * below.w + u]); t < best) {
        int at = count++;
        for (; at > 0 && next[at - 1].t > t; --at) next[at] = next[at - 1];
        next[at] = {t, u, v};
      }
  for (int k = 0; k < count; ++k)
    if (next[k].t < best) search(r, level - 1, next[k].i, next[k].j, best, normal);
}

double Sheet::ray(const Ray& r, double far, V3* normal) const {
  double best = kNone;
  if (levels_.empty()) return best;
  best = std::nextafter(far, kNone);
  const double none = best;
  if (r.enters(levels_.back().box[0]) < best) search(r, int(levels_.size()) - 1, 0, 0, best, normal);
  if (best >= none) return kNone;
  if (normal && dot(*normal, r.way) > 0) *normal = *normal * -1;
  return best;
}

double Sheet::below(double x0, double z0, double x1, double z1) const {
  double most = -kNone;
  auto down = [&](auto&& self, int level, int i, int j) -> void {
    const Level& at = levels_[size_t(level)];
    const Bounds& b = at.box[size_t(j) * at.w + i];
    if (b.hi.y <= most || x1 < b.lo.x || x0 > b.hi.x || z1 < b.lo.z || z0 > b.hi.z) return;
    if (!level) {
      most = b.hi.y;
      return;
    }
    const Level& next = levels_[size_t(level) - 1];
    for (int v = j * 2; v < std::min(next.h, j * 2 + 2); ++v)
      for (int u = i * 2; u < std::min(next.w, i * 2 + 2); ++u) self(self, level - 1, u, v);
  };
  if (!levels_.empty()) down(down, int(levels_.size()) - 1, 0, 0);
  return most;
}

// -------------------------------------------------------------------- tree

void Tree::build(const std::vector<Bounds>& things) {
  nodes_.clear(), order_.resize(things.size());
  std::iota(order_.begin(), order_.end(), 0);
  if (things.empty()) return;
  auto mid = [&](int k, int axis) {
    const Bounds& b = things[size_t(k)];
    return axis == 0 ? b.lo.x + b.hi.x : axis == 1 ? b.lo.y + b.hi.y : b.lo.z + b.hi.z;
  };
  nodes_.push_back({});
  auto split = [&](auto&& self, size_t at, int first, int count) -> void {
    Bounds all, middles;
    for (int i = first; i < first + count; ++i) all.add(things[size_t(order_[size_t(i)])]), middles.add(V3{mid(order_[size_t(i)], 0), mid(order_[size_t(i)], 1), mid(order_[size_t(i)], 2)});
    nodes_[at].box = all;
    const V3 wide = middles.hi - middles.lo;
    if (count <= 4 || std::max({wide.x, wide.y, wide.z}) <= 0) {
      nodes_[at].first = first, nodes_[at].count = count;
      return;
    }
    const int axis = wide.x >= wide.y && wide.x >= wide.z ? 0 : wide.y >= wide.z ? 1 : 2, half = count / 2;
    std::nth_element(order_.begin() + first, order_.begin() + first + half, order_.begin() + first + count, [&](int a, int b) { return mid(a, axis) < mid(b, axis); });
    const size_t next = nodes_.size();
    nodes_[at].first = int(next);
    nodes_.resize(next + 2);
    self(self, next, first, half), self(self, next + 1, first + half, count - half);
  };
  split(split, 0, 0, int(things.size()));
}

double Tree::ray(const Ray& r, double far, int& which, const std::function<double(int)>& meet) const {
  which = -1;
  double best = far;
  if (nodes_.empty() || !(r.enters(nodes_[0].box) <= best)) return kNone;
  auto down = [&](auto&& self, int at) -> void {
    const Node& n = nodes_[size_t(at)];
    if (n.count) {
      for (int i = n.first; i < n.first + n.count; ++i) {
        const double t = meet(order_[size_t(i)]);
        if (t < best || (t <= best && which < 0)) best = t, which = order_[size_t(i)];
      }
      return;
    }
    const double a = r.enters(nodes_[size_t(n.first)].box), b = r.enters(nodes_[size_t(n.first) + 1].box);
    const int near = b < a;
    if (std::min(a, b) <= best) self(self, n.first + near);
    if (std::max(a, b) <= best) self(self, n.first + 1 - near);
  };
  down(down, 0);
  return which < 0 ? kNone : best;
}

}  // namespace tessera
