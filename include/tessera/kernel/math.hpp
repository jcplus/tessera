// Small numeric helpers: 2D points, clamping, a portable random stream.
#pragma once

#include <cstdint>

namespace tessera {

struct Vec2 {
  double x = 0, z = 0;
};

// Small helpers shared by engines.
inline double clamp(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }
inline double eased(double v) {
  v = clamp(v, 0, 1);
  return v * v * (3 - 2 * v);
}
// Deterministic LCG; identical sequences across languages and platforms.
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed) {}
  double operator()() {
    s = 1664525u * s + 1013904223u;
    return s / 4294967296.0;
  }
};

}  // namespace tessera
