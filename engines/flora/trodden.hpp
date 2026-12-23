// Where turf has been trodden down, by whom it still is, and how it rises again.
#pragma once

#include <array>
#include <map>
#include <unordered_map>
#include <utility>

#include "tessera/kernel.hpp"

namespace tessera {

class Trodden {
 public:
  static constexpr int kParts = 4;  // to a metre each way

  // How the turf of one part of a square metre lies.
  struct Lie {
    float down = 0;      // 0 upright .. 1 flat
    float x = 0, z = 0;  // the way it lies, of length 1 or less
  };

  // Lets the turf rise for `dt` seconds and presses it down under all that
  // moves or lies on it. Whether any is still rising to the eye.
  bool tick(const Context& ctx, double dt);
  // The parts of the square metre about a cell, row by row, or none where
  // nobody went.
  const std::array<Lie, kParts * kParts>* at(int cell) const;
  Json stats() const;
  void clear() { cells_.clear(), tracks_.clear(), seen_ = -1; }
  Json save() const;
  void load(const Json& s, int n);

 private:
  struct Cell {
    std::array<Lie, kParts * kParts> lie;            // as it is now
    std::array<float, kParts * kParts> bent{};       // what it keeps for hours, 0..1
    std::array<float, kParts * kParts> held{};       // seconds for which something still stands on it
  };
  void press(const Context& ctx, const Channel& turf, const Solid& solid, V3 from, double dt);

  std::unordered_map<int, Cell> cells_;
  std::map<std::pair<int, int>, V3> tracks_;  // where each was: 0 people, 1 animals, 2 bodies, 3 mounts
  double wait_ = 0, seen_ = -1;               // seconds to the next look at what lies still; game time of the last tick
};

}  // namespace tessera
