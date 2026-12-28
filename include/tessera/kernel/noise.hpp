// Smooth noise on a plane that is the same on every machine: slopes at the
// corners of a grid, blended so that neither the surface nor its slope breaks.
#pragma once

#include <cmath>
#include <cstdint>

namespace tessera {

inline uint32_t stir(uint32_t x) {
  x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
  return x ^ (x >> 16);
}
inline uint32_t cell_seed(int x, int z) { return stir(uint32_t(x) + stir(uint32_t(z) + 0x9e3779b9u)); }
// The next number, 0..1, of a cell's own row of them.
inline double draw_from(uint32_t& seed) { return double((seed = stir(seed + 0x9e3779b9u)) >> 8) / 16777216.; }

// About -1..1, hills and hollows some one unit apart.
inline double swells(double x, double z) {
  const double fx = std::floor(x), fz = std::floor(z), u = x - fx, v = z - fz;
  const auto blend = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
  double corner[4];
  for (int i = 0; i < 4; ++i) {
    uint32_t seed = cell_seed(int(fx) + (i & 1), int(fz) + (i >> 1));
    const double a = 6.283185307179586 * draw_from(seed);
    corner[i] = std::cos(a) * (u - (i & 1)) + std::sin(a) * (v - (i >> 1));
  }
  const double p = blend(u), q = blend(v);
  return 1.5 * ((corner[0] * (1 - p) + corner[1] * p) * (1 - q) + (corner[2] * (1 - p) + corner[3] * p) * q);
}
// The same at `count` sizes, each half as big and half as strong as the last.
inline double layers(double x, double z, int count) {
  double sum = 0, share = .5;
  for (int i = 0; i < count; ++i, share *= .5) {
    sum += share * swells(x, z);
    const double a = 1.62 * x - 1.18 * z + 17.3, b = 1.18 * x + 1.62 * z + 17.3;
    x = a, z = b;
  }
  return sum;
}

}  // namespace tessera
