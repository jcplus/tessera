// What stands in the light of lamps that stay where they are. About each lamp
// lies a table of directions by distances: how steeply its light has to rise,
// metres for each metre along the ground, to pass over all that stands nearer
// than a cell, and how far off in the cell that changes to what the next one
// holds. Below that, a point is in shadow; one look into the table tells.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::render {

class Lampshades {
 public:
  // Directions from +x to +z, and distances, evenly to where the light ends.
  static constexpr int kRound = 1024, kAlong = 128;
  static constexpr int kMost = 32;  // tables to a picture, for the lamps nearest to the eye
  static constexpr float kFree = -1e6f;  // nothing in the way
  using Table = std::shared_ptr<const std::vector<float>>;  // two values for each distance of each direction in turn

  // Whether a lamp stays where it is and lights what lies about it.
  static bool suits(const Lamp& l);
  // A table for each of the lamps, none for those that do not suit. Tables are
  // kept from one time to the next while nothing near their lamp has changed.
  std::vector<Table> of(const Scene& scene, const std::vector<Lamp>& lamps, const std::function<double(double, double)>& ground);

 private:
  std::map<uint64_t, Table> known_;
};

}  // namespace tessera::render
