// Bodies: living forms built from a few archetypes.
//
// Every creature is one of ten archetypes: biped (people), equine (horses,
// donkeys, zebras), quadruped, winged, finned, larva (grubs), medusa (bells
// that swim), cetacean (whales), roe (eggs in their silk) and hexapod (ants,
// beetles, crickets). An archetype has one standard skeleton, one standard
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

// Archetypes biped, equine, quadruped, winged, finned, larva, medusa, cetacean, roe,
// hexapod; patterns none, stripes,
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

// How an equine or hexapod body goes at a speed: which clip, how far it gets in one loop,
// how long each foot is down in it and when each comes down (left hind, right
// hind, left fore, right fore; with six legs the middle pair before the fore). Moved on by `stride` metres a loop, a foot
// that is down stays where it is. The stride grows with the speed.
struct Pace {
  std::string clip, gait;  // gait: idle, walk, trot, run or gallop; idle, creep, walk or run on six legs
  double stride = 0, stance = 1;
  double strike[6] = {0, 0, 0, 0, 0, 0};
};
Pace pace_of(const Design& d, double speed);

// Where things sit on an equine body in the rest pose, metres.
struct Tack {
  V3 back, dock, brow;               // the seat, the root of the tail, between the ears
  std::vector<V3> crest, crest_out;  // from the withers to the poll, and which way is out
  double barrel, croup, neck;        // half widths
};
Tack tack(const Design& d);

// Weights of the morphs that let swellings run along a larva, at a share 0..1
// of its clip, and of the lumps that push out here and there by a clock in
// seconds; empty for bodies without. strain: 0..1 how far it is drawn together,
// how far its mouth is open at the head, and at the other end.
std::vector<float> swell(const Design& d, double phase, double clock = 0, V3 strain = {});

// How a larva gets along at a share 0..1 of the clips crawl and roll: metres a
// second ahead, and radians a second over its side.
struct Travel {
  double ahead = 0, over = 0;
};
Travel travel(const Design& d, const std::string& clip, double phase);

// A film that something else has worked out: thickness in cells, `round` of them
// about the axis from its left over its back, `along` from the hind end to the head.
struct Film {
  int round = 0, along = 0;
  double full = 1;  // the thickness that looks full
  std::vector<float> deep;
  double at(double turn, double t) const;  // 0..1 of full; turn in radians, t -1..1
};

// Slime on a larva: laid on its mesh before that is bent, as thickness on the
// skin and as film 0..1. Keeps what does not change from one time to the next.
class Slime {
 public:
  // way: down, in the axes of the body; much 0..1: how far the sheet has come.
  void run(Mesh& m, const Design& d, int level, V3 way, double much, double clock, const Film* film = nullptr);

 private:
  V3 down_;
  std::vector<float> ahead_, lane_, low_;  // to the end of the sheet; the lanes; where beads are
};

// The catalogue with each archetype's motion clips.
Json describe_archetypes();

// One continuous mesh with the archetype's skeleton, skin weights and
// motion clips. Origin on the ground between the feet (biped, equine,
// quadruped, winged) or at the body centre (finned, larva, medusa, cetacean, roe); faces +Z.
// `level` is how fine it is: 0 for a close look, 1 across a street, 2 in a
// crowd. Bipeds, equines, larvae, medusae, cetaceans and roe have all three; the others look the same at each.
Mesh build(const Design& d, const std::string& name, int level = 0);
// Built once per design key and level and kept.
std::shared_ptr<const Mesh> cached(const Design& d, int level = 0);
// The machinery inside it on the same skeleton and clips, kept likewise; null
// for a body that is all flesh.
std::shared_ptr<const Mesh> works(const Design& d, int level = 0);

}  // namespace tessera::body
