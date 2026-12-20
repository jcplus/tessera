// Kinds of rock, shared by loose stones and rock faces.
#pragma once

#include <cstdint>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::rock {

// How a kind of rock parts and weathers.
struct Kind {
  const char* id;
  uint32_t color;
  double round;    // how readily edges turn round
  double bedding;  // depth of the soft beds between hard ones
  double pits;     // hollows dissolved out of the surface
  double grain;    // speckle
  double banding;  // how much lighter hard beds are than soft ones
  double rust;     // how far it turns from grey to rust
};
inline const Kind kKinds[] = {{"granite", 0x8d8a84, .14, 0, 0, .10, 0, .6}, {"sandstone", 0xa98a68, .04, .06, 0, .05, .13, 1.4}, {"limestone", 0xb0aa99, .06, .025, .10, .04, .06, .5}};

inline double fbm(V3 p, int octaves) {  // about -0.5..0.5
  double sum = 0, gain = .6;
  for (int i = 0; i < octaves; ++i) sum += gain * (noise3(p) - .5), p = p * 2.03 + V3{7.1, 3.7, 5.3}, gain *= .5;
  return sum;
}

}  // namespace tessera::rock
