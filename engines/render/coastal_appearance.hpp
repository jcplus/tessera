#pragma once

#include "around.hpp"

namespace tessera { struct Context; struct Mesh; }

namespace tessera::render {

// Packs the optical scene sampled from the kernel's water surface. Uses the
// chosen backend for the caustic prepass and retains linear irradiance.
bool coastal_appearance(const Context& ctx, const Mesh& water, Around& around, float metres_per_unit, bool device);
}
