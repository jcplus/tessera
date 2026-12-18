#pragma once
#include <manifold/manifold.h>

namespace tessera::settlement {
struct SolidParts {
  bool collision = false;
  std::vector<manifold::Manifold> pieces;
};
}  // namespace tessera::settlement
