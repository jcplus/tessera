// Finding what a straight line meets, without trying everything.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera {

struct Bounds {
  V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
  void add(V3 p);
  void add(const Bounds& b) { add(b.lo), add(b.hi); }
};

// A ray made ready for many tests against bounds.
struct Ray {
  V3 from, way;  // way is a unit vector
  Ray(V3 origin, V3 direction);
  V3 at(double t) const { return from + way * t; }
  // Distance at which it enters, infinite when it misses.
  double enters(const Bounds& b) const;
  double triangle(V3 a, V3 b, V3 c) const;  // from either side

 private:
  V3 inverse_;
};

// One surface over the sample grid: a point for each sample, two triangles for
// each cell, split as the ground is drawn. Points may be moved aside, so that
// the surface can lean over and lie above itself.
class Sheet {
 public:
  int x0 = 0, z0 = 0, nx = 0, nz = 0;  // the part of the grid it covers, in samples
  std::vector<float> y;                // for each point
  std::vector<float> aside;            // empty, or metres along x and along z for each point
  std::vector<uint8_t> drawn;          // for each cell: 1 its first triangle, 2 its second; empty for all
  void build();                        // after any change of the above
  V3 point(int i, int j) const {
    const size_t k = size_t(j) * nx + i;
    return aside.empty() ? V3{double(x0 + i), y[k], double(z0 + j)} : V3{x0 + i + double(aside[k * 2]), y[k], z0 + j + double(aside[k * 2 + 1])};
  }
  // Nearest meeting closer than `far`, infinite without one.
  double ray(const Ray& r, double far, V3* normal = nullptr) const;
  // Heights at which it passes over a point; there can be several.
  template <class F>
  void over(double x, double z, F&& found) const;
  // No point of it lies higher within a level rectangle; may be a little more
  // than the highest. -infinity where there is none.
  double below(double x0, double z0, double x1, double z1) const;

 private:
  static constexpr int kBlock = 4;  // cells along a side of the smallest box
  struct Level {
    int w = 0, h = 0;
    std::vector<Bounds> box;
  };
  std::vector<Level> levels_;  // finest first, each half as wide as the one before
  float least_x_ = 0, most_x_ = 0, least_z_ = 0, most_z_ = 0;  // of aside
  template <class F>
  void cell(int i, int j, F&& f) const;
  void search(const Ray& r, int level, int i, int j, double& best, V3* normal) const;
};

template <class F>
void Sheet::cell(int i, int j, F&& f) const {
  const int on = drawn.empty() ? 3 : drawn[size_t(j) * (nx - 1) + i];
  if (!on) return;
  const V3 b = point(i + 1, j), c = point(i, j + 1);
  if (on & 1) f(point(i, j), c, b);
  if (on & 2) f(b, c, point(i + 1, j + 1));
}

template <class F>
void Sheet::over(double x, double z, F&& found) const {
  if (nx < 2 || nz < 2) return;
  auto test = [&](V3 a, V3 b, V3 c) {
    const double bx = b.x - a.x, bz = b.z - a.z, cx = c.x - a.x, cz = c.z - a.z, px = x - a.x, pz = z - a.z, det = bx * cz - cx * bz;
    if (std::fabs(det) < 1e-12) return;
    const double over = 1 / det, u = (px * cz - cx * pz) * over, v = (bx * pz - px * bz) * over;
    if (u >= -1e-9 && v >= -1e-9 && u + v <= 1 + 1e-9) found(a.y + (b.y - a.y) * u + (c.y - a.y) * v);
  };
  if (aside.empty()) {
    const int i = std::min(int(std::max(0., x - x0)), nx - 2), j = std::min(int(std::max(0., z - z0)), nz - 2);
    return cell(i, j, test);
  }
  // Points stray only so far from their places, so that few blocks come into question.
  const Level& low = levels_[0];
  auto block = [](double at, int most) { return std::clamp(int(std::floor(at / kBlock)), 0, most - 1); };
  const int u0 = block(x - x0 - most_x_ - 1, low.w), u1 = block(x - x0 - least_x_ + 1, low.w);
  const int v0 = block(z - z0 - most_z_ - 1, low.h), v1 = block(z - z0 - least_z_ + 1, low.h);
  for (int v = v0; v <= v1; ++v)
    for (int u = u0; u <= u1; ++u) {
      const Bounds& b = low.box[size_t(v) * low.w + u];
      if (x < b.lo.x - 1e-9 || x > b.hi.x + 1e-9 || z < b.lo.z - 1e-9 || z > b.hi.z + 1e-9) continue;
      for (int j = v * kBlock; j < std::min(nz - 1, (v + 1) * kBlock); ++j)
        for (int i = u * kBlock; i < std::min(nx - 1, (u + 1) * kBlock); ++i) {
          // Both triangles lie to one side of it more often than not.
          const float* a = &aside[(size_t(j) * nx + i) * 2];
          const float* c = a + size_t(nx) * 2;
          const double px = x - x0 - i, pz = z - z0 - j;
          if (px < std::min(std::min(a[0], c[0]), std::min(a[2], c[2]) + 1) - 1e-6 || px > std::max(std::max(a[0], c[0]), std::max(a[2], c[2]) + 1) + 1e-6) continue;
          if (pz < std::min(std::min(a[1], a[3]), std::min(c[1], c[3]) + 1) - 1e-6 || pz > std::max(std::max(a[1], a[3]), std::max(c[1], c[3]) + 1) + 1e-6) continue;
          cell(i, j, test);
        }
    }
}

// Bounds of many things, halved again and again.
class Tree {
 public:
  void build(const std::vector<Bounds>& things);
  // `meet` tests one thing and returns the distance it is met at, or infinity.
  // Returns the nearest of these and the thing in `which`, -1 for none.
  double ray(const Ray& r, double far, int& which, const std::function<double(int)>& meet) const;

 private:
  struct Node {
    Bounds box;
    int first = 0, count = 0;  // of order_, or with count 0 the first of two nodes
  };
  std::vector<Node> nodes_;
  std::vector<int> order_;
};

}  // namespace tessera
