// Noises that repeat without a seam, for whatever is worked out on a square.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tessera {

// Noises on a square that meets itself at its sides; u and v run 0..1.
struct Loom {
  uint32_t seed;
  double dice(int x, int y, uint32_t k) const {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + (seed + k) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xffffff) / double(0x1000000);
  }
  static int wrap(int x, int n) { return ((x % n) + n) % n; }
  double lump(double u, double v, int nu, int nv, uint32_t k) const {
    const double x = u * nu, y = v * nv;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    double a = x - i, b = y - j;
    a = a * a * a * (a * (a * 6 - 15) + 10), b = b * b * b * (b * (b * 6 - 15) + 10);
    const int i0 = wrap(i, nu), i1 = wrap(i + 1, nu), j0 = wrap(j, nv), j1 = wrap(j + 1, nv);
    const double p = dice(i0, j0, k), q = dice(i1, j0, k), r = dice(i0, j1, k), s = dice(i1, j1, k);
    return (p + (q - p) * a) * (1 - b) + (r + (s - r) * a) * b;
  }
  double heap(double u, double v, int nu, int nv, int octaves, uint32_t k) const {
    double sum = 0, w = .5, all = 0;
    for (int o = 0; o < octaves; ++o, w *= .5) sum += w * lump(u, v, nu << o, nv << o, k + uint32_t(o) * 17), all += w;
    return sum / all;
  }
  // Distance to the nearest and the second of points strewn one to a cell, in cells.
  void cells(double u, double v, int n, uint32_t k, double& near, double& next, double& which) const {
    const double x = u * n, y = v * n;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    near = next = 9;
    for (int b = -1; b <= 1; ++b)
      for (int a = -1; a <= 1; ++a) {
        const int ci = wrap(i + a, n), cj = wrap(j + b, n);
        const double d = std::hypot(i + a + dice(ci, cj, k) - x, j + b + dice(ci, cj, k + 1) - y);
        if (d < near) next = near, near = d, which = dice(ci, cj, k + 2);
        else next = std::min(next, d);
      }
  }
};

}  // namespace tessera
