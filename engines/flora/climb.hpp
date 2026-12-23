// Ivy and creepers on walls and rock: record flora.climbers.
#pragma once

#include <vector>

#include "tessera/kernel.hpp"

namespace tessera {

Json plant_climbers(Context& ctx, const Json& a);
int grow_climbers(Context& ctx, double years);            // returns how many grew
int clear_climbers(Context& ctx, const std::vector<Area>* cells);  // all without cells; returns how many went
int burn_climbers(Context& ctx, double x, double z, double r);

}  // namespace tessera
