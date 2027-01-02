// The inside of a building: rooms by what it is used for, the ways between
// them, a stair, furniture, and where people sit, lie, stand and work. All of
// it follows from the size and kind of the building, in its own axes.
#pragma once

#include "settlement.hpp"

namespace tessera::settlement {

constexpr double kThick = .22, kPartition = .12, kSlab = .2;

struct Rect {
  double x0, z0, x1, z1;
  bool meets(const Rect& o, double pad = 0) const { return x0 < o.x1 + pad && o.x0 < x1 + pad && z0 < o.z1 + pad && o.z0 < z1 + pad; }
  bool holds(double x, double z) const { return x >= x0 && x <= x1 && z >= z0 && z <= z1; }
};
struct Room {
  std::string use;
  int wing, floor;
  Rect r;
  double y, high;
  bool raftered;  // open up to the roof
};
// A hole through a wall. A wall stands along x or along z; `at` is the middle
// of the hole along it, from..to where the wall lies across.
struct Gap {
  enum Kind { kWindow, kFront, kGlass, kInner };
  int kind, floor;
  bool along_x;
  double at, w, y, h, from, to;
  Rect ground() const { return along_x ? Rect{at - w / 2, from, at + w / 2, to} : Rect{from, at - w / 2, to, at + w / 2}; }
};
struct Piece {
  std::string what;
  int room;
  double x, y, z, yaw, w, d, h;  // w across, d from front to back; the front looks along yaw
  Rect ground() const;
};
struct Spot {
  std::string what;  // sit | lie | stand | work
  int room;
  double x, y, z, yaw;
  std::vector<P3> path;  // from in front of the door of the building
};
struct Stair {
  int from = -1;    // lowest floor, -1 without one
  int floors = 0;   // floors it joins
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0;
  int up = 1;       // +1 when it climbs towards +x
};
struct Interior {
  std::vector<Room> rooms;
  std::vector<Gap> gaps;
  std::vector<Piece> pieces;
  std::vector<Spot> spots;
  Stair stair;
  std::vector<std::array<double, 6>> solid;  // boxes that stop things: middle and half sizes
};
constexpr int kMostRooms = 300;
bool has_rooms(const Site& b);  // whether a building of its kind can have any
const Interior& interior_of(const Site& b);
int room_behind(const Interior& in, const Pane& p);  // the room a pane is a window of, -1 for none
Json to_json(const Interior& in);

// inside.cpp
// Walls, floors, stairs and furniture of the interior, with the facade about
// them; everything but the roof.
void hollow(Kit& kit, const Site& b, const Kind& k, const Style& s, const std::vector<Mass>& masses, const Interior& in);

}  // namespace tessera::settlement
