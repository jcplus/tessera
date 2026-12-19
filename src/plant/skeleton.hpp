// Internal: branch skeletons. Trees, shrubs and open conifers all grow the
// same way: stems are seeded, shoots chase free space inside a crown
// envelope, twigs thicken what carries them, and weight bends the boughs.
#pragma once

#include <vector>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::plant {

struct Node {
  V3 p;
  int parent = -1;
  bool closed = false;  // grows no further shoots
  bool hang = false;    // part of a hanging strand
  double r = 0;         // radius, set by thicken()
};

struct Skeleton {
  std::vector<Node> n;
  int add(V3 p, int parent, bool closed = false, bool hang = false);
  V3 dir(int i) const;                // direction from the parent
  std::vector<int> children() const;  // number of children per node
  std::vector<int> to_tip() const;    // steps to the nearest tip
};

// The space a crown may fill: an ellipsoid with a lumpy outline, or a set of
// separate pads.
struct Envelope {
  V3 centre, radius;
  double lump = .3, grain = 1;  // outline irregularity and its feature size
  double taper = 0;             // > 0 narrower towards the top, < 0 wider
  double flat = .35;            // flattening of the underside
  double shell = .45, core = .25;  // outer layer always filled, share of the rest
  double floor = 0;             // nothing below this height
  std::vector<std::pair<V3, double>> pads;
  double phase = 0;
  double reach(V3 p) const;  // 0 at the centre, 1 at the outline
};

struct Habit {
  double step = .2;                     // length of one growth step
  double sense = 3, kill = .5;          // how far shoots see free space, and when it is used up
  V3 tropism;                           // steady pull (light, gravity)
  double wobble = .3, kink = .05;       // wandering, and the chance of a sharp turn
  double fork_gap = 0;                  // shortest run between forks on a main limb
  int points = 1600, rounds = 220, limit = 4000;
};

V3 random_unit(Rng& r);
V3 turned(V3 dir, double angle, Rng& r);      // tilted by `angle` in a random direction
V3 rotated(V3 v, V3 axis, double angle);      // about a unit axis

// A stem of nodes from `base`, starting along `dir` and wandering; returns
// the node indices.
std::vector<int> stem(Skeleton& s, int from, V3 dir, double length, double step, double wander, V3 pull, bool closed, Rng& r);
void colonize(Skeleton& s, const Envelope& e, const Habit& h, Rng& r);
void sag(Skeleton& s, double amount, double floor);
void relax(Skeleton& s, int passes);
// Radii from the tips down: a limb carries the sum of its twigs, scaled so
// that the thickest stem has radius `base`.
void thicken(Skeleton& s, double tip, double base);

}  // namespace tessera::plant
