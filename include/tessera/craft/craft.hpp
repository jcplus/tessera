// Craft: aircraft and what they carry, built from a few archetypes.
//
// Every craft is a set of closed parts: hulls skinned over cross sections,
// wings skinned over aerofoils, bodies of revolution. Where parts meet, what
// lies inside another part is cut away, so only the outside is left.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::craft {

// Archetypes fighter, flying_wing and missile.
const Catalogue& catalogue();
inline Design preset(const std::string& id) { return catalogue().preset(id); }
inline Design read(const Json& j) { return catalogue().read(j); }
Json describe_archetypes();

// A place on a craft that something is fixed to or comes out of.
struct Mount {
  std::string name;  // nozzle, wingtip, launch, wheel (its lowest point)
  V3 at, way;        // metres; the direction in which things leave
  double radius = 0;
};

struct Model {
  Mesh mesh;  // nose towards +Z, up +Y, metres; the origin near the middle
  std::vector<Mount> mounts;
  V3 lo, hi;
};
Model build(const Design& d, const std::string& name);
std::shared_ptr<const Model> cached(const Design& d);

}  // namespace tessera::craft
