// Layers of rock: laid down level, each as thick as it happened to be, then
// folded and broken. Hard layers are light and stand out, soft ones are dark
// and lie back, so colour and shape come from the same numbers.
#pragma once

#include <cstdint>

#include "tessera/kernel/shape.hpp"

namespace tessera::rock {

constexpr int kBedSizes = 3;

// The layers at one point. `thick` is the mean of the thickest size in metres;
// every further size is 3.5 times thinner.
class Strata {
 public:
  Strata(uint32_t seed, V3 p, double thick);
  // -1 soft and dark .. 1 hard and light. Thin layers show in some of the
  // thick ones and hardly in others.
  double hard(int size) const;
  // 0..1: in the seam under a layer, most where a hard one rests on a soft one.
  double undercut(int size) const;
  // -1 grey .. 1 rusty; follows the thick layers.
  double rust() const;

 private:
  struct Bed {
    double hard, thin, under;
  };
  static Bed bed(double depth, uint32_t salt, double soft);
  double shown(double depth, int size) const;
  double thick_;
  double depth_[4], share_[4];  // the sides of two faults
};

}  // namespace tessera::rock
