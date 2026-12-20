// Layers of rock at a point: depth before folding, faults, and beds in beds.
#include "strata.hpp"

#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera::rock {
namespace {

double wave(V3 p, double length, double salt) {  // -1..1
  return 2 * noise3({p.x / length + salt * 7.31, p.y / length + salt * 3.17, p.z / length + salt * 5.23}) - 1;
}
double step(double a, double b, double v) { return eased((v - a) / (b - a)); }
double chance(int64_t i, uint32_t salt) {
  uint32_t h = uint32_t(i) * 0x9e3779b1u ^ salt * 0x85ebca6bu;
  h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
  return h / 4294967296.0;
}
double thickness(double thick, int size) { return thick / std::pow(3.5, size); }

}  // namespace

Strata::Strata(uint32_t seed, V3 p, double thick) : thick_(thick) {
  const double o = (seed % 997) * 1.7;
  const V3 q = p + V3{o, 0, -o};
  // Wide folds, narrow ones, and ripples without which thin layers look ruled.
  const double depth = p.y + .06 * p.x - .04 * p.z + 3.2 * wave(q, 70, 1) + .75 * wave(q, 17, 2) + .16 * wave(q, 4, 3) + .04 * wave(q, 1.1, 4);
  // Two faults: lines where a noise is zero. The layers of either side fade
  // into each other over about a metre; pushed through the slip instead they
  // would crowd together.
  const double kSlip[2] = {1.9, .8}, kZone[2] = {.02, .035};
  double side[2];
  for (int i = 0; i < 2; ++i) side[i] = step(-kZone[i], kZone[i], wave({q.x, .35 * q.y, q.z}, i ? 37 : 83, 5 + i) - (i ? -.05 : .06));
  for (int k = 0; k < 4; ++k) {
    depth_[k] = depth + (k & 1 ? kSlip[0] : 0) + (k & 2 ? kSlip[1] : 0);
    share_[k] = (k & 1 ? side[0] : 1 - side[0]) * (k & 2 ? side[1] : 1 - side[1]);
  }
}

// `depth` is counted in beds. Each ends where it likes, so they are a fifth to
// nearly twice as thick as the mean.
Strata::Bed Strata::bed(double depth, uint32_t salt, double soft) {
  const double i = std::floor(depth);
  auto tone = [&](int64_t k) {  // few lie between hard and soft
    const double t = chance(k, salt + 1) * 2 - 1;
    return std::copysign(std::sqrt(std::fabs(t)), t);
  };
  const int64_t k = int64_t(i);
  const double end = .12 + .76 * chance(k, salt), f = depth - i, t = step(end - soft, end + soft, f);
  const double here = tone(k), above = tone(k + 1), below = end - f;
  return {here + (above - here) * t, chance(k, salt + 2) * (1 - t) + chance(k + 1, salt + 2) * t,
          clamp(.3 + (above - here) / 2, 0, 1) * step(.24, .03, below) * step(-soft, soft, below)};
}

double Strata::shown(double depth, int size) const {
  double show = 1;
  for (int j = 0; j < size; ++j) show *= .3 + .95 * bed(depth / thickness(thick_, j), 70 + 10 * uint32_t(j), .05).thin;
  return show;
}

double Strata::hard(int size) const {
  double sum = 0;
  for (int k = 0; k < 4; ++k)
    if (share_[k] > 0) sum += share_[k] * shown(depth_[k], size) * bed(depth_[k] / thickness(thick_, size), 70 + 10 * uint32_t(size), .05).hard;
  return sum;
}
double Strata::undercut(int size) const {
  double sum = 0;
  for (int k = 0; k < 4; ++k)
    if (share_[k] > 0) sum += share_[k] * shown(depth_[k], size) * bed(depth_[k] / thickness(thick_, size), 70 + 10 * uint32_t(size), .05).under;
  return sum;
}
double Strata::rust() const {
  double sum = 0;
  for (int k = 0; k < 4; ++k)
    if (share_[k] > 0) sum += share_[k] * bed(depth_[k] / thick_ + 7.3, 170, .08).hard;
  return sum;
}

}  // namespace tessera::rock
