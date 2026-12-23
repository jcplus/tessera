// Bodies: living forms built from a few archetypes.
//
// Every creature is one of five archetypes: biped (people), equine (horses,
// donkeys, zebras), quadruped, winged and finned. An archetype has one standard skeleton, one standard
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
#include "tessera/kernel/shape.hpp"

namespace tessera::body {

// Archetypes biped, equine, quadruped, winged, finned; patterns none, stripes,
// spots, patches.
const Catalogue& catalogue();
inline Design preset(const std::string& id) { return catalogue().preset(id); }
inline Design read(const Json& j) { return catalogue().read(j); }
std::vector<std::string> clips(const std::string& type);

// How tall a biped stands, metres.
double stature(const Design& d);
// Girths and lengths of a biped, metres: what was asked for and what the body
// has, as {name: {want, got}}; without `want` where nothing was asked.
Json measures(const Design& d);

// How an equine body goes at a speed: which clip, how far it gets in one loop,
// how long each foot is down in it and when each comes down (left hind, right
// hind, left fore, right fore). Moved on by `stride` metres a loop, a foot
// that is down stays where it is. The stride grows with the speed.
struct Pace {
  std::string clip, gait;  // gait: idle, walk, trot, run or gallop
  double stride = 0, stance = 1;
  double strike[4] = {0, 0, 0, 0};
};
Pace pace_of(const Design& d, double speed);

// Where things sit on an equine body in the rest pose, metres.
struct Tack {
  V3 back, dock, brow;               // the seat, the root of the tail, between the ears
  std::vector<V3> crest, crest_out;  // from the withers to the poll, and which way is out
  double barrel, croup, neck;        // half widths
};
Tack tack(const Design& d);

// The catalogue with each archetype's motion clips.
Json describe_archetypes();

// One continuous mesh with the archetype's skeleton, skin weights and
// motion clips. Origin on the ground between the feet (biped, equine,
// quadruped, winged) or at the body centre (finned); faces +Z.
// `level` is how fine it is: 0 for a close look, 1 across a street, 2 in a
// crowd. Bipeds and equines have all three; the others look the same at each.
Mesh build(const Design& d, const std::string& name, int level = 0);
// Built once per design key and level and kept.
std::shared_ptr<const Mesh> cached(const Design& d, int level = 0);

}  // namespace tessera::body
