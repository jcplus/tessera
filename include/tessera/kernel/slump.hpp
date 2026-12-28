// What its own weight does to a soft thing: it spreads flat where it lies,
// hangs through between two ends that are held, and is drawn out and heavier
// below where it hangs by one. How much follows from its size, its weight and
// how firm it is; how much room it takes up stays the same.
#pragma once

#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera {

struct Slump {
  enum class How { Lies, Ends, Hangs };  // on a floor; held at both ends; held at its upper end or all along its side
  How how = How::Lies;
  V3 down{0, -1, 0};   // unit, in the axes of the shape
  V3 axis{0, 0, 1};    // unit, along its length
  double floor = 0;    // Lies: metres from the origin down to what bears it
  double share = 0;    // 0 stiff .. 1, from slump_share
};

// How far a thing gives: the pressure of its own weight, density (kg/m3) times
// 9.81 times its thickness (m), against its firmness (Pa), brought to 0..1.
double slump_share(double density, double thick, double firm);

// Moves the points of a shape, x y z after each other, as its weight does.
void slump(std::vector<float>& points, const Slump& s);

}  // namespace tessera
