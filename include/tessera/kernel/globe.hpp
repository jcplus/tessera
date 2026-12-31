// Where a map lies on its planet, and places that belong to the planet and
// not to the map: whatever is drawn from them is the same on every map that
// covers them.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {

// Ways over the globe of the x and z of a map and of up.
struct Seat {
  V3 x, up, z;
  double radius = 6371000;  // metres
  static Seat at(double latitude, double longitude, double heading, double radius);
  // The point of the globe over which a map point lies, metres from the
  // middle of the map; the map is a plane that touches it there.
  V3 under(double dx, double dz) const;
  // Back again: metres from the middle of the map.
  Vec2 over(V3 way) const { return {dot(way, x) * radius, dot(way, z) * radius}; }
};

// The seat of the map on a planet that has land of its own.
std::optional<Seat> seat_of(const Context& ctx);

// A square metre of ground with a number of its own.
struct Spot {
  uint32_t id = 0;       // to draw chance from
  int k = 0;             // cell of the map
  double x = 0, z = 0;   // its middle, on the map
  double d = 0;          // metres inside the area
  double ex = 1, ez = 0; // the way in which it is told where in the spot something lies
  Vec2 place(double a, double b) const { return {x + a * ex - b * ez, z + a * ez + b * ex}; }
};

// The spots whose middles lie in an area: those of the globe, sorted by
// number, where the map has a seat on it, else the cells of the map.
std::vector<Spot> spots(int n, const std::vector<Area>& area, const std::optional<Seat>& seat);

}  // namespace tessera
