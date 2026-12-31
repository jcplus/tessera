// Branching gullies that run down a slope, found at any single point without
// solving the land around it: the same on a plane, on a globe and at the seam
// between two maps. Every finer set forks off the walls of the one before.
#pragma once

#include <cstdint>

#include "tessera/kernel/shape.hpp"

namespace tessera {

// Bumps about one unit apart in space, about -1..1, with how fast they change.
struct Knoll {
  double value = 0;
  V3 slope;
};
Knoll knolls(V3 p);

struct GullyForm {
  double size = 24;      // metres from one great gully to the next
  int sets = 5;          // each some half the size of the last
  double finest = 2.5;   // metres; smaller sets would not show and are left out
  double steep = .6;     // slope, rise per metre, from which gullies are at their full depth
  double gentle = 0;     // slope below which there are none
  double round = 1;      // 0 sharp crests and beds .. 1 worn ones
  uint32_t seed = 1;
};

// The bare land at a point: which way is up, the slope of the land along the
// ground (rise per metre, pointing uphill), and where between the valleys
// (-1) and the crests (1) around it the point stands.
struct Hillside {
  V3 at, up{0, 1, 0}, uphill;
  double stand = 0;
};

struct Gullied {
  double rise = 0;   // metres to add; gullies are cut and crests left, about 0 on the whole
  double crest = 0;  // 1 on the finest crests .. -1 in the finest beds
  double spur = 0;   // the same for the two greatest sets
};
Gullied gullied(const Hillside& land, const GullyForm& form);

}  // namespace tessera
