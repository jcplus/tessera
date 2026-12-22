// Rock faces: steep ground drawn as one surface with ledges, cracks and
// overhangs instead of a stretched height field.
#pragma once

#include <cstdint>
#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera::rock {

// A height field with bare rock in it. Cells with relief at any corner are
// rock (see is_face); relief is how far, in metres, the rock may depart from
// the height field there. It has to be 0 where such cells meet plain ground.
struct Bluff {
  int n = 0;
  const float* height = nullptr;  // n x n, one metre apart
  std::vector<float> relief;      // n x n
  std::vector<uint8_t> rock;      // n x n: 0 granite, 1 sandstone, 2 limestone
  uint32_t seed = 1;
  V3 up{0, 1, 0};  // across the beds: the whole region's rock lies this way
};

// How far the rock stands back from its mean surface at a point, -1..1:
// beds and their soft seams, joints, hollows.
double recess(int rock, uint32_t seed, V3 p, V3 up = {0, 1, 0});
// Colour of bare rock at a point, in linear light.
void face_color(int rock, uint32_t seed, V3 p, double out[3], V3 up = {0, 1, 0});

// The surface of all rock cells. It is open where they meet plain ground and
// there follows the straight sides of the cells exactly.
Surface face_surface(const Bluff& b);

}  // namespace tessera::rock
