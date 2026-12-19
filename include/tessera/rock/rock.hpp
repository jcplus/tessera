// Stones: loose rock built from a few archetypes.
//
// Every stone is one of five archetypes: boulder, block, slab, shard, pebble.
// All are cut the same way: planes of weakness in the rock (joints and
// bedding) meet in a hull, then weather eats edges and soft beds, and
// transport by water rounds what is left. The kind of rock sets how it parts
// and what it looks like.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera::rock {

// Archetypes boulder, block, slab, shard, pebble; the pattern is the kind of
// rock: granite, sandstone or limestone.
const Catalogue& catalogue();
inline Design preset(const std::string& id) { return catalogue().preset(id); }
inline Design read(const Json& j) { return catalogue().read(j); }
Json describe_archetypes();

// One closed mesh, one metre long in X, centred on the origin. `wear` 0..1 is
// how far water has rounded it. `triangles` is the budget it is cut down to.
Mesh build(const Design& d, double wear, uint32_t variant, int triangles, const std::string& name);
std::shared_ptr<const Mesh> cached(const Design& d, double wear, uint32_t variant, int triangles);

}  // namespace tessera::rock
