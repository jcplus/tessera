// Closed shapes that stand or move about in the world: what bodies collide
// with, what a ray meets and what the water parts at. One description for all.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {

// A unit quaternion.
struct Rotation {
  V3 v;
  double w = 1;
  V3 rotate(V3 p) const { return p + cross(v, p * w + cross(v, p)) * 2; }
  V3 inv_rotate(V3 p) const { return p + cross(v * -1, p * w + cross(v * -1, p)) * 2; }
  void advance(V3 omega, double dt);
};
// Rolled about +Z, then pitched nose up, then turned about the upright, as an Instance is.
Rotation turned(double yaw, double pitch, double roll);

struct HullFace {
  uint16_t a, b, c;
  V3 n;  // outward unit normal in local space
  double lo = 0, hi = 0;  // how far the hull reaches along it, behind and ahead of its middle
};

// A box, sphere, upright capsule or convex hull about p, turned by q.
struct Solid {
  enum class Shape { Box, Sphere, Capsule, Convex };
  Shape shape = Shape::Box;
  V3 p, half;  // sphere and capsule: x is the radius, y half the length between the ends
  Rotation q;
  std::vector<V3> hull;         // convex: vertices about p
  std::vector<HullFace> faces;  // convex: outward triangles

  double extent(V3 normal) const;  // reach from p along a unit vector; the other way it may be another
  V3 least() const;                // the corners of the box about it along the axes
  V3 most() const;
  double boundRadius() const;
};

// Closed convex hull of points with outward faces, its vertices about the
// centre of mass; returns the volume, 0 for flat or empty sets.
double build_hull(const std::vector<V3>& pts, std::vector<V3>& verts, std::vector<HullFace>& faces, V3& center, V3& half);
// The same, remembered: good until the next call.
struct Hull {
  std::vector<V3> of, verts;
  std::vector<HullFace> faces;
  V3 center, half;
  double volume = 0;
};
const Hull& hull_of(const std::vector<V3>& pts);
// Distance to where a ray enters, 0 from inside, infinite when it misses.
// `direction` is a unit vector; `normal` gets the surface there.
double ray(const Solid& s, V3 origin, V3 direction, V3* normal = nullptr);
// Moves a point that is within r of a solid, or in it, out by the shortest way; true when it had to.
bool leave(const Solid& s, V3& p, double r);
// Upright lines through a solid, made ready for many of them.
class Columns {
 public:
  explicit Columns(const Solid& s);
  // Where the one through (x, z) enters and leaves. `up` gets how much the
  // side it leaves by faces upwards, 1 for level.
  bool at(double x, double z, double& low, double& high, double* up = nullptr) const;

 private:
  const Solid& s_;
  // Flat sides: the height at which one stands over p, or for those that stand
  // upright how far within it that is, as a + b x + c z about p.
  struct Flat {
    double a, b, c, up;
  };
  std::vector<Flat> tops_, floors_, walls_;
};
// The planes of its faces; round shapes as they are drawn, in flat pieces.
struct Side {
  V3 n;
  double d = 0;  // dot(n, p) = d on the plane, less inside
};
std::vector<Side> planes(const Solid& s);

// A body of physics.bodies.
Solid solid_of(const Json& body);

// What stands on the ground and stops things.
struct Obstacle {
  Solid solid;
  bool stone = false;  // else part of a building
  int id = -1;         // index in settlement.sites or stone.instances, -1 for bare rock
};
std::vector<Obstacle> buildings(const Context& ctx);
// The same, but hollow only where one of the given stretches of land
// [x0, z0, x1, z1] comes near; every other building is as if it were closed.
std::vector<Obstacle> buildings(const Context& ctx, const std::vector<std::array<double, 4>>& about);
std::vector<Obstacle> boulders(const Context& ctx);
// The wings of every building as solid boxes with their roofs, rooms or not.
std::vector<Obstacle> footprints(const Context& ctx);
// Index in settlement.sites of the building whose footprint holds a point, or -1.
int indoors(const std::vector<Obstacle>& footprints, double x, double z);

// Who is out and about: people as upright capsules, lying ones level, animals
// as boxes about the trunk.
struct Living {
  Solid solid;
  bool animal = false;
  int id = -1;  // index in people.agents or fauna.animals
  V3 velocity;
};
std::vector<Living> persons(const Context& ctx);
std::vector<Living> animals(const Context& ctx);
// Aircraft as convex hulls about the whole craft, wheels left out; id as in flight.aircraft.
std::vector<Living> aircraft(const Context& ctx);

}  // namespace tessera
