// Air that moves: the wind with its gusts, and what bodies stir up as they go
// through it. For whatever is light enough to go with the air.
#pragma once

#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/gust.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {

class Draught {
 public:
  // The wind of weather.state; the air is still without one.
  explicit Draught(const Context& ctx);
  // One that moves: its middle, its speed, how far it reaches to the sides and
  // half its height. Slower than a few centimetres a second it stirs nothing.
  void add(V3 p, V3 v, double r, double tall, int id = 0);
  void people(const Context& ctx);  // all persons and animals that are about
  // The same air with only those movers that stir it within a box, two of them left out by id.
  Draught about(V3 lo, V3 hi, int but = 0, int nor = 0) const;
  bool stirred() const { return !movers_.empty(); }
  // m/s at a point: thrust aside before a mover, drawn along behind it, where
  // the wake widens and dies away within a dozen of its widths. Behind what
  // stands upright whirls come off to either side by turns.
  V3 at(V3 p) const { return wind(p) + wakes(p); }
  V3 wind(V3 p) const;
  V3 wakes(V3 p) const;

 private:
  struct Mover {
    V3 p, v, way;
    double speed, r, tall;
    int id;
  };
  static bool post(const Mover& m);
  static double reach_of(const Mover& m);
  std::vector<Mover> movers_;
  Gusts gusts_;
  V3 mean_;
};

}  // namespace tessera
