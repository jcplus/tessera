// Stand-ins for plants far away. A plant is drawn once from each of many
// sides, and what is seen of it from there - how much of it covers the place,
// how far out it lies, its colour and the way it faces - becomes one thin
// sheet of few triangles. From that side it looks as the plant does, at a
// tenth of its triangles; a mesh like any other, so every renderer has it.
#pragma once

#include <memory>

#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::plant {

constexpr int kSides = 12;  // sides across and along; kSides squared from the horizon to the zenith

// The side that is nearest to a direction from the plant to the eye, in the
// frame of the plant, and the direction of a side.
int side_of(V3 to_eye);
V3 way_of(int side);

// The sheet for one side of a mesh at rest; made once and kept.
std::shared_ptr<const Mesh> stand_in(const std::shared_ptr<const Mesh>& whole, int side);

}  // namespace tessera::plant
