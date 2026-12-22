// Bodies: living forms built from a few archetypes.
//
// Every creature is one of four archetypes: biped (people), quadruped,
// winged and finned. An archetype has one standard skeleton, one standard
// way to grow a continuous skinned mesh around it and one set of standard
// motion clips. A species or a person is a set of parameter values on that
// standard (body length, limb thickness, snout, ears, tail, wool, height,
// muscle, spine curve, ...), so the algorithms are refined once per
// archetype rather than once per creature.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera::body {

// Archetypes biped, quadruped, winged, finned; patterns none, stripes,
// spots, patches.
const Catalogue& catalogue();
inline Design preset(const std::string& id) { return catalogue().preset(id); }
inline Design read(const Json& j) { return catalogue().read(j); }
std::vector<std::string> clips(const std::string& type);

// The gallop of a quadruped of this height at the shoulders: metres in one
// loop, the share of it that each foot is down, and when in it each comes
// down: left hind, right hind, left fore, right fore.
inline double gallop_stride(double height) { return 3.1 * height; }
constexpr double kGallopStance = .25;
constexpr double kGallopStrike[4] = {0, .12, .30, .45};
// The catalogue with each archetype's motion clips.
Json describe_archetypes();

// One continuous mesh with the archetype's skeleton, skin weights and
// motion clips. Origin on the ground between the feet (biped, quadruped,
// winged) or at the body centre (finned); faces +Z.
Mesh build(const Design& d, const std::string& name);
// Built once per design key and kept.
std::shared_ptr<const Mesh> cached(const Design& d);

}  // namespace tessera::body
