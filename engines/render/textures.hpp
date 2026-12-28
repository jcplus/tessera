// Surfaces that repeat without a seam, worked out from how the stuff is made:
// colour, height, slope, roughness and metal of each point of a square.
#pragma once

#include <string>
#include <vector>

#include "tessera/kernel/json.hpp"

namespace tessera::render {

constexpr int kTexel = 8;  // red, green, blue (linear), height 0..1, slope along u and v, roughness, metal
struct Texture {
  int size = 0;
  double span = 1;  // metres to a side
  double relief = 0;  // metres between height 0 and 1
  std::vector<float> data;
};
Texture texture(const std::string& kind, int size, uint32_t seed);  // throws on an unknown kind
// wear: rows of grime.wear, cells to a side of a square of span m.
Texture worn_texture(const std::string& kind, int size, uint32_t seed, const std::vector<float>& wear, int cells, double span);
Json describe_textures();

}  // namespace tessera::render
