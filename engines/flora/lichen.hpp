// Moss and lichens on what stands in the world: channel flora.moss.
#pragma once

#include <vector>

#include "tessera/kernel.hpp"

namespace tessera {

struct Crown {
  double x, z, r;
};
Json lay_moss(Context& ctx, const std::vector<Crown>& crowns, const Json& a);
void grow_moss(Context& ctx, const std::vector<Crown>& crowns, double years);
void clear_moss(Context& ctx, const std::vector<Area>* cells);  // all of it without cells
Json moss_stats(const Context& ctx);

}  // namespace tessera
