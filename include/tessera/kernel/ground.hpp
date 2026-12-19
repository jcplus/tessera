// The ground as it is drawn, shared by the engines that draw parts of it.
#pragma once

#include <vector>

#include "tessera/kernel/context.hpp"

namespace tessera {

// Metres by which bare rock departs from the height field at every grid
// point (stone.face), 0 where roads and buildings stand. Empty without any.
std::vector<float> face_relief(const Context& ctx);
// Whether a cell is drawn as a rock face instead of plain ground.
inline bool is_face(const std::vector<float>& relief, int n, int x, int z) {
  if (relief.empty() || x < 0 || z < 0 || x + 1 >= n || z + 1 >= n) return false;
  const size_t k = size_t(z) * n + x;
  return relief[k] > 0 || relief[k + 1] > 0 || relief[k + n] > 0 || relief[k + n + 1] > 0;
}
// Every grid sample as a vertex with its normal and colour: soil, cover,
// sand, what roads shed, wet banks and snow. Steep ground looks barren unless
// `level` asks for the colours it would have lying flat. Needs terrain.height.
Mesh ground_mesh(const Context& ctx, bool level = false);

}  // namespace tessera
