// White water: where a moving front, a blocked stream or the tip of a wave
// draws air in, and how the foam drifts and fades after that.
#pragma once

#include <vector>

namespace tessera::hydro {

struct Pair {
  float x = 0, z = 0;  // the edge to the east and the edge to the south
};

// foam holds two values for each cell: foam on the surface, 0..1 and above
// where it lies thick, and the air still mixed into the water below.
// Returns false when there is none left.
bool whiten(int n, const float* ground, const float* depth, const Pair* flow, double gravity, double dt, std::vector<float>& foam);

}  // namespace tessera::hydro
