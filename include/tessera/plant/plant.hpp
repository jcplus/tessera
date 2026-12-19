// Plants: vegetation built from a few archetypes.
//
// Every plant is one of six archetypes: broadleaf trees, conifers, palms,
// shrubs, herbs (grasses, flowers, reeds, ferns, cereals) and succulents
// (cacti, agaves). Each archetype has one standard growth algorithm; a
// species is a set of parameter values on it (height, trunk, crown width
// and shape, branching, droop, tiers, fronds, blades, flowers, ...).
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera::plant {

// Archetypes broadleaf, conifer, palm, shrub, herb, succulent.
const Catalogue& catalogue();
inline Design preset(const std::string& id) { return catalogue().preset(id); }
inline Design read(const Json& j) { return catalogue().read(j); }
Json describe_archetypes();
// Foliage that turns in autumn and is bare in winter.
bool seasonal(const Design& d);
// Whether the design grows from sapling to ancient tree (an `age` parameter).
bool ages(const Design& d);

// How a plant is drawn, apart from its design.
struct Form {
  // Share of leaves and twigs kept, 0..1. Fewer leaves are drawn larger, and
  // the leaves of a low detail are a subset of those of a higher one.
  double detail = 1;
  bool bare = false;    // without leaves (winter)
  bool autumn = false;  // leaves turned gold and red
};

// One mesh, base at the origin, +Y up, as tall as the design's height.
// Variants of one design differ in the random details of growth.
Mesh build(const Design& d, uint32_t variant, const std::string& name, Form form = {});
std::shared_ptr<const Mesh> cached(const Design& d, uint32_t variant, Form form = {});

}  // namespace tessera::plant
