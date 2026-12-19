// Square blocks over the sample grid: even stretches are drawn with a few
// large triangles, the rest at one metre. A block that meets smaller ones
// takes in their corners along its sides, so no gaps open between them.
#pragma once

#include <cstdint>
#include <vector>

namespace tessera {

struct Blocks {
  static constexpr uint8_t kInner = 255;
  int n = 0;
  std::vector<uint8_t> size;  // side of the block that starts at a cell, kInner inside it, 0 for none

  explicit Blocks(int samples) : n(samples), size(size_t(samples) * samples, 0) {}

  // Covers free cells with the largest blocks (sides are powers of two) that
  // even(x, z, side) accepts.
  template <class Even>
  void fill(int largest, Even&& even) {
    for (int s = largest; s >= 1; s /= 2)
      for (int z = 0; z + s < n; z += s)
        for (int x = 0; x + s < n; x += s) {
          bool open = true;
          for (int j = 0; j < s && open; ++j)
            for (int i = 0; i < s && open; ++i) open = !size[size_t(z + j) * n + x + i];
          if (!open || !even(x, z, s)) continue;
          for (int j = 0; j < s; ++j)
            for (int i = 0; i < s; ++i) size[size_t(z + j) * n + x + i] = kInner;
          size[size_t(z) * n + x] = uint8_t(s);
        }
  }
  template <class Visit>
  void each(Visit&& visit) const {
    for (int z = 0; z + 1 < n; ++z)
      for (int x = 0; x + 1 < n; ++x)
        if (int s = size[size_t(z) * n + x]; s && s != kInner) visit(x, z, s);
  }
  // Grid points that are corners of a block. With `fine_outside`, cells
  // without a block count as blocks of one metre.
  std::vector<uint8_t> corners(bool fine_outside) const {
    std::vector<uint8_t> c(size.size(), 0);
    auto mark = [&](int x, int z, int s) { c[size_t(z) * n + x] = c[size_t(z) * n + x + s] = c[size_t(z + s) * n + x] = c[size_t(z + s) * n + x + s] = 1; };
    each(mark);
    if (fine_outside)
      for (int z = 0; z + 1 < n; ++z)
        for (int x = 0; x + 1 < n; ++x)
          if (!size[size_t(z) * n + x]) mark(x, z, 1);
    return c;
  }
  // The triangles of every block, as grid points, facing up.
  template <class Visit>
  void triangles(const std::vector<uint8_t>& corner, Visit&& visit) const {
    std::vector<int> ring;
    each([&](int x, int z, int s) {
      const int a = z * n + x, b = a + s, c = a + s * n, d = c + s;
      ring.clear();
      auto side = [&](int from, int step) {
        for (int i = 0; i < s; ++i)
          if (!i || corner[size_t(from + i * step)]) ring.push_back(from + i * step);
      };
      side(a, n), side(c, 1), side(d, -n), side(b, -1);
      if (ring.size() == 4) return visit(a, c, b), visit(b, c, d);
      for (size_t i = 0; i < ring.size(); ++i) visit(a + s / 2 * (n + 1), ring[i], ring[(i + 1) % ring.size()]);
    });
  }
  // Whether f (of a grid point) runs straight between the corners of a block.
  template <class F>
  bool straight(int x, int z, int s, F&& f, double tolerance) const {
    const size_t a = size_t(z) * n + x;
    const double p = f(a), q = f(a + s), r = f(a + size_t(s) * n), t = f(a + size_t(s) * n + s);
    for (int j = 0; j <= s; ++j)
      for (int i = 0; i <= s; ++i) {
        double u = double(i) / s, v = double(j) / s, e = f(a + size_t(j) * n + i) - (p * (1 - u) + q * u) * (1 - v) - (r * (1 - u) + t * u) * v;
        if (e > tolerance || e < -tolerance) return false;
      }
    return true;
  }
};

}  // namespace tessera
