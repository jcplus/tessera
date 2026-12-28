// Snow on boughs: what they carry, how it weighs them down and how it slides
// off in a handful of falls.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "tessera/kernel/shape.hpp"
#include "tessera/plant/plant.hpp"

namespace tessera::plant {

constexpr int kFalls = 8;

struct Laden {
  // The plant and the snow on it, with one morph for each fall: 0 is that part
  // of the tree under its full load, 1 the bough free of it.
  std::shared_ptr<const Mesh> plant, snow;
  struct Load {
    V3 at;          // the root of the bough
    double way;     // where it points: about the upright, from +Z towards +X
    double length, load;
    int fall;
  };
  std::vector<Load> loads;
};
// Whether snow comes to lie on its boughs as a load of its own.
bool bears_snow(const Design& d);
std::shared_ptr<const Laden> laden(const Design& d, uint32_t variant, Form form = {});

// How much of its load is gone `since` seconds after a fall let go, and the
// moment at which it does, counted from the knock.
double fall_begins(int fall, uint32_t seed);
double slid(double since);

}  // namespace tessera::plant
